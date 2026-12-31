/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The NT calibration producer of record 0013: see calnt.h. */
#include "ntdrv.h"
#include "rdchctl.h"
#include "rdchctl_nt.h"
#include "rdchbind.h"
#include "calnt.h"

#ifdef USB_WDM
#define CAL_HANDLE OBJ_KERNEL_HANDLE
#else
#define CAL_HANDLE 0
#endif

static LIST_ENTRY Slots;
static void (*LockDelivery)(void);
static void (*UnlockDelivery)(void);
static rdch_u32 TokenSequence;

typedef struct {
    NTSTATUS Status;
    ULONG Type, Size;
    UCHAR Bytes[RDCH_SEAL_BYTES];
} CAL_VALUE;

typedef struct {
    NTSTATUS Open[4], NameStatus;
    BOOLEAN Conflict, Missing;
    CAL_VALUE Value[2];    /* canonical, backup */
} CAL_OBSERVATION;

/* The words of a capture request are little-endian and may be unaligned. */
static USHORT Get16(const UCHAR *p)
{
    return (USHORT)(p[0] | p[1] << 8);
}

static ULONG Get32(const UCHAR *p)
{
    return Get16(p) | (ULONG)Get16(p + 2) << 16;
}

static BOOLEAN SameBytes(const void *Left, const void *Right, ULONG Size)
{
    const UCHAR *a = Left, *b = Right;

    while (Size--)
        if (*a++ != *b++) return FALSE;
    return TRUE;
}

static NTSTATUS OpenKey(HANDLE Parent, PUNICODE_STRING Path, ACCESS_MASK Access, PHANDLE Key)
{
    OBJECT_ATTRIBUTES attributes;

    InitializeObjectAttributes(&attributes, Path, OBJ_CASE_INSENSITIVE | CAL_HANDLE, Parent, NULL);
    return ZwOpenKey(Key, Access, &attributes);
}

static NTSTATUS OpenSubKey(HANDLE Parent, PCWSTR Path, ACCESS_MASK Access, PHANDLE Key)
{
    UNICODE_STRING name;

    RtlInitUnicodeString(&name, Path);
    return OpenKey(Parent, &name, Access, Key);
}

static void ReadValue(HANDLE Key, PCWSTR Name, CAL_VALUE *Value)
{
    ULONG buffer[(FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + RDCH_SEAL_BYTES + 3) / 4];
    PKEY_VALUE_PARTIAL_INFORMATION info = (PKEY_VALUE_PARTIAL_INFORMATION)buffer;
    UNICODE_STRING name;
    ULONG used = 0;

    RtlInitUnicodeString(&name, Name);
    Value->Status = ZwQueryValueKey(Key, &name, KeyValuePartialInformation, info,
                                    sizeof(buffer), &used);
    if (!NT_SUCCESS(Value->Status)) {
        if (Value->Status == STATUS_BUFFER_TOO_SMALL || Value->Status == STATUS_BUFFER_OVERFLOW)
            Value->Size = used;
        return;
    }
    if (used > sizeof(buffer) || used < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
        info->DataLength > used - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
        info->DataLength > sizeof(Value->Bytes)) {
        Value->Status = STATUS_BUFFER_OVERFLOW;
        return;
    }
    Value->Type = info->Type;
    Value->Size = info->DataLength;
    RtlCopyMemory(Value->Bytes, info->Data, Value->Size);
}

/* The binding key must be spelled exactly and have no case twin (7.4). */
static NTSTATUS FindSpelling(HANDLE Parent, PUNICODE_STRING Wanted, PBOOLEAN Conflict,
                             PBOOLEAN Missing)
{
    ULONG buffer[(FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + 255 * sizeof(WCHAR) + 3) / 4];
    PKEY_BASIC_INFORMATION info = (PKEY_BASIC_INFORMATION)buffer;
    UNICODE_STRING candidate;
    ULONG index, used;
    NTSTATUS status;
    BOOLEAN exact = FALSE, twin = FALSE;

    for (index = 0;; ++index) {
        status = ZwEnumerateKey(Parent, index, KeyBasicInformation, info, sizeof(buffer), &used);
        if (status == STATUS_NO_MORE_ENTRIES) break;
        if (!NT_SUCCESS(status)) return status;
        if (used > sizeof(buffer) || used < FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
            info->NameLength > used - FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
            info->NameLength % sizeof(WCHAR))
            return STATUS_DATA_ERROR;
        if (info->NameLength != Wanted->Length) continue;
        candidate.Length = candidate.MaximumLength = Wanted->Length;
        candidate.Buffer = info->Name;
        if (SameBytes(candidate.Buffer, Wanted->Buffer, Wanted->Length))
            exact = TRUE;
        else if (RtlEqualUnicodeString(Wanted, &candidate, TRUE))
            twin = TRUE;
    }
    *Conflict = twin;
    *Missing = !exact && !twin;
    return exact && !twin ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

/* The key that was opened, too: the name can change between the two. */
static NTSTATUS CheckName(HANDLE Key, PUNICODE_STRING Wanted, PBOOLEAN Conflict)
{
    ULONG buffer[(FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + 255 * sizeof(WCHAR) + 3) / 4];
    PKEY_BASIC_INFORMATION info = (PKEY_BASIC_INFORMATION)buffer;
    ULONG used = 0;
    NTSTATUS status = ZwQueryKey(Key, KeyBasicInformation, info, sizeof(buffer), &used);

    if (!NT_SUCCESS(status)) return status;
    if (used > sizeof(buffer) || used < FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) ||
        info->NameLength > used - FIELD_OFFSET(KEY_BASIC_INFORMATION, Name))
        return STATUS_DATA_ERROR;
    if (info->NameLength != Wanted->Length ||
        !SameBytes(info->Name, Wanted->Buffer, Wanted->Length))
        *Conflict = TRUE;
    return STATUS_SUCCESS;
}

/* Service key, Parameters, Calibration, binding. Passive level. */
static void Observe(const char *Id, CAL_OBSERVATION *Seen, BOOLEAN CanonicalOnly)
{
    WCHAR wide[RDCH_INI_ID_MAX + 1];
    UNICODE_STRING name;
    HANDLE root, parameters, calibration, binding;
    ULONG i;

    for (i = 0; Id[i]; ++i) wide[i] = (WCHAR)Id[i];
    wide[i] = 0;
    RtlInitUnicodeString(&name, wide);
    RtlZeroMemory(Seen, sizeof(*Seen));
    Seen->Value[0].Status = Seen->Value[1].Status = STATUS_OBJECT_NAME_NOT_FOUND;
    Seen->Open[0] = OpenKey(NULL, &NtRegistryPath, KEY_ENUMERATE_SUB_KEYS, &root);
    if (!NT_SUCCESS(Seen->Open[0])) return;
    Seen->Open[1] = OpenSubKey(root, L"Parameters", KEY_ENUMERATE_SUB_KEYS, &parameters);
    if (NT_SUCCESS(Seen->Open[1])) {
        Seen->Open[2] = OpenSubKey(parameters, L"Calibration", KEY_ENUMERATE_SUB_KEYS,
                                   &calibration);
        Seen->Missing = Seen->Open[2] == STATUS_OBJECT_NAME_NOT_FOUND;
        if (NT_SUCCESS(Seen->Open[2])) {
            Seen->Open[3] = FindSpelling(calibration, &name, &Seen->Conflict, &Seen->Missing);
            if (NT_SUCCESS(Seen->Open[3]))
                Seen->Open[3] = OpenKey(calibration, &name, KEY_QUERY_VALUE, &binding);
            if (NT_SUCCESS(Seen->Open[3])) {
                Seen->NameStatus = CheckName(binding, &name, &Seen->Conflict);
                if (NT_SUCCESS(Seen->NameStatus) && !Seen->Conflict) {
                    ReadValue(binding, L"TouchCalData", &Seen->Value[0]);
                    if (!CanonicalOnly)
                        ReadValue(binding, L"TouchCalBackup", &Seen->Value[1]);
                }
                ZwClose(binding);
            }
            ZwClose(calibration);
        }
        ZwClose(parameters);
    }
    ZwClose(root);
}

static void Decode(const CAL_VALUE *Value, int Canonical, struct rdch_cal_record *Record,
                   struct rdch_load_binding *Binding)
{
    enum rdch_bind_open status = RDCH_BIND_ERROR;

    if (NT_SUCCESS(Value->Status)) status = RDCH_BIND_OK;
    else if (Value->Status == STATUS_OBJECT_NAME_NOT_FOUND) status = RDCH_BIND_MISSING;
    else if (Value->Status == STATUS_BUFFER_TOO_SMALL || Value->Status == STATUS_BUFFER_OVERFLOW)
        status = RDCH_BIND_OVERSIZE;
    switch (rdch_bind_classify(status, Value->Type == REG_BINARY, Value->Size, Value->Bytes,
                               Canonical, NULL)) {
    case RDCH_BIND_A:
        Binding->value = RDCH_LOAD_ABSENT;
        break;
    case RDCH_BIND_V:
        if (rdch_cal_decode(Record, Value->Bytes, Value->Size, Canonical) == RDCH_SEAL_VALID) {
            Binding->value = RDCH_LOAD_VALID;
            Binding->record = Record;
            break;
        }
        /* fall through */
    case RDCH_BIND_D:
        Binding->value = RDCH_LOAD_DAMAGED;
        break;
    default:
        Binding->value = RDCH_LOAD_UNAVAILABLE;
        break;
    }
}

/* A complete fit the engine may apply, with a serial route's credential. */
static BOOLEAN FitValid(const NT_CAL *Cal)
{
    const struct rdch_cap *cap = &Cal->Cap;

    return (BOOLEAN)(cap->has_record && cap->installed.points == 4 &&
                     (!Cal->Protocol || (Cal->Baud && cap->installed.verified == Cal->Baud)));
}

static BOOLEAN SerialVerified(const NT_CAL *Cal)
{
    return (BOOLEAN)(!Cal->Protocol ||
                     (Cal->Baud && Cal->Cap.has_record && Cal->Cap.installed.verified == Cal->Baud));
}

static rdch_u32 Clock(void *Context)
{
    (void)Context;
    return (rdch_u32)OsTimeMs();
}

static int Authorized(void *Context, rdch_u32 Operation, const void *Owner)
{
    NT_CAL *cal = Context;

    (void)Operation; (void)Owner;
    /* A lease does not outlive the console session it began in. */
    if (cal && cal->Cap.lease.value && cal->Epoch != NtStatusConsoleEpoch(NULL))
        rdch_cap_cleanup(&cal->Cap, cal->Cap.lease.owner);
    return 1;
}

static int Allowed(void *Context, rdch_u32 Operation, unsigned Kind, unsigned Flags)
{
    NT_CAL *cal = Context;

    (void)Kind;
    if (Operation == RDCHCTL_CAL_BEGIN)
        return SerialVerified(cal) && (!cal->Ops->Ready || cal->Ops->Ready(cal->Context));
    if (Operation == RDCHCTL_CAL_SAVE && Flags == RDCH_CAP_VERIFY)
        return cal->Ops->Verify != NULL;
    return 1;
}

static int LocatorBusy(void *Context)
{
    NT_CAL *cal = Context;
    PLIST_ENTRY entry;

    if (cal->Ops->Busy && cal->Ops->Busy(cal->Context)) return 1;
    for (entry = Slots.Flink; entry != &Slots; entry = entry->Flink) {
        NT_CAL *peer = CONTAINING_RECORD(entry, NT_CAL, Link);

        if (peer == cal || !(peer->Cap.lease.value || peer->Cap.write.value)) continue;
        if (SameBytes(peer->Id, cal->Id, cal->Cap.route.binding_len + 1)) return 1;
    }
    return 0;
}

static int Enter(void *Context, unsigned Kind)
{
    NT_CAL *cal = Context;

    cal->Ops->Release(cal->Context, Kind);
    return rdch_cap_feed_enter(&cal->Feed, Kind);
}

static void Leave(void *Context, unsigned Kind)
{
    NT_CAL *cal = Context;

    rdch_cap_feed_leave(&cal->Feed, Kind);
    cal->Ops->Release(cal->Context, Kind);
}

/* The canonical record of an authorized Apply or re-Apply, read back from
 * the store. */
static BOOLEAN ReadBack(const NT_CAL *Cal, UCHAR *Record)
{
    CAL_OBSERVATION *seen = OsAlloc(sizeof(*seen));
    BOOLEAN read = TRUE;
    ULONG i;

    if (seen == NULL) return FALSE;
    Observe(Cal->Id, seen, TRUE);
    for (i = 0; i < 4; ++i)
        if (!NT_SUCCESS(seen->Open[i])) read = FALSE;
    if (seen->Conflict || !NT_SUCCESS(seen->NameStatus) || !NT_SUCCESS(seen->Value[0].Status) || seen->Value[0].Type != REG_BINARY)
        read = FALSE;
    if (read)
        read = (BOOLEAN)(rdch_seal_decode(Record, seen->Value[0].Bytes, seen->Value[0].Size, 1) != 0);
    OsFree(seen);
    return read;
}

static enum rdch_cap_result Candidate(void *Context, unsigned Flags, const void *Owner,
                                      rdch_u32 Token, const struct rdch_cal_record *Record)
{
    NT_CAL *cal = Context;
    UCHAR encoded[RDCH_CAL_BYTES], stored[RDCH_CAL_BYTES];

    if (cal->Protocol) {
        if (Record->mode == 4 || Record->protocol != cal->Protocol ||
            (Record->verified && Record->verified != cal->Baud) ||
            (Record->points && !Record->verified))
            return RDCH_CAP_INVALID;
        if (Flags == RDCH_CAP_SAVE_FIT && !SerialVerified(cal)) return RDCH_CAP_REFUSED;
    } else if (Record->mode != 0 && Record->mode != 2) {
        return RDCH_CAP_INVALID;
    }
    if (Flags == RDCH_CAP_REAPPLY &&
        (!ReadBack(cal, stored) || !rdch_cal_encode(encoded, sizeof(encoded), Record) ||
         !SameBytes(encoded, stored, sizeof(encoded))))
        return RDCH_CAP_INVALID;
    if (Flags == RDCH_CAP_VERIFY)
        return cal->Ops->Verify(cal->Context, Owner, Token, Record);
    return RDCH_CAP_OK;
}

static enum rdch_cap_result Confirm(void *Context, const void *Owner,
                                    const rdch_u8 *Expected, rdch_u8 *Actual)
{
    NT_CAL *cal = Context;
    UCHAR stored[RDCH_CAL_BYTES];

    (void)Owner;
    if (!ReadBack(cal, stored) || !SameBytes(Expected, stored, RDCH_CAL_BYTES))
        return RDCH_CAP_INVALID;
    RtlCopyMemory(Actual, stored, RDCH_CAL_BYTES);
    return RDCH_CAP_OK;
}

static const struct rdch_cap_host Host = {
    Clock, Authorized, Allowed, LocatorBusy, Enter, Leave, Candidate, Confirm
};

void NtCalInit(void (*Lock)(void), void (*Unlock)(void))
{
    LockDelivery = Lock;
    UnlockDelivery = Unlock;
    InitializeListHead(&Slots);
}

static void Load(NT_CAL *Cal, struct rdch_cap_route *Route)
{
    CAL_OBSERVATION *seen = OsAlloc(sizeof(*seen));
    struct rdch_load_context context = {0};
    struct rdch_load_binding canonical = {0}, backup = {0};
    struct rdch_cal_record c, b;
    struct rdch_load_decision decision;
    BOOLEAN opened = TRUE;
    ULONG i;

    if (seen == NULL) {
        Route->binding = NULL;
        Route->binding_len = 0;
        rdch_cap_start(&Cal->Cap, Route, NULL);
        return;
    }
    Observe(Cal->Id, seen, FALSE);
    for (i = 0; i < 4; ++i)
        if (!NT_SUCCESS(seen->Open[i])) opened = FALSE;
    if (!opened || seen->Conflict || !NT_SUCCESS(seen->NameStatus)) {
        /* Capture is offered only for a store that is readable or has no
         * record yet. */
        if (seen->Conflict || !NT_SUCCESS(seen->NameStatus) || !seen->Missing) {
            Route->binding = NULL;
            Route->binding_len = 0;
        }
        rdch_cap_start(&Cal->Cap, Route, NULL);
        OsFree(seen);
        return;
    }
    Decode(&seen->Value[0], 1, &c, &canonical);
    Decode(&seen->Value[1], 0, &b, &backup);
    context.kind = Route->kinds & (1U << RDCH_ST_KIND_SCREEN) ?
                   RDCH_ST_KIND_SCREEN : RDCH_ST_KIND_PEN;
    context.protocol = Cal->Protocol;
    context.verified_baud = Cal->Baud;
    context.required_fit = Cal->Required;
    context.delivery = RDCH_LOAD_START;
    context.source = RDCH_LOAD_REGISTRY_PAIR;
    decision = rdch_load_decide(&context, &canonical, &backup);
    rdch_cap_start(&Cal->Cap, Route, decision.record);
    OsFree(seen);
}

void NtCalStart(NT_CAL *Cal, const NT_CAL_OPS *Ops, void *Context, const NT_CAL_START *Start)
{
    struct rdch_cap_route route = {0};
    ULONG length = 0;

    Cal->Ops = Ops;
    Cal->Context = Context;
    Cal->Protocol = Start->Protocol;
    Cal->Baud = Start->Baud;
    Cal->Required = Start->Required;
    Cal->Feed.down = Cal->Feed.hold = 0;
    if (Start->Binding)
        while (length < RDCH_INI_ID_MAX && Start->Binding[length]) ++length;
    RtlCopyMemory(Cal->Id, Start->Binding, length);
    Cal->Id[length] = 0;

    route.id = Start->Id;
    route.generation = Start->Generation;
    route.kinds = Start->Kinds;
    route.bind_owner = TRUE;
    route.bounds[1] = route.bounds[3] = 65535;
    route.store = 3;
    if (length) {
        route.binding = Cal->Id;
        route.binding_len = (rdch_u16)length;
    }
    rdch_cap_init(&Cal->Cap, &Host, Cal, &TokenSequence);
    if (length) Load(Cal, &route);
    else rdch_cap_start(&Cal->Cap, &route, NULL);
    Cal->Ops->Fit(Cal->Context, FitValid(Cal) ? &Cal->Cap.installed : NULL);
    if (!Cal->Linked) {
        InsertTailList(&Slots, &Cal->Link);
        Cal->Linked = TRUE;
    }
}

void NtCalHeld(NT_CAL *Cal, unsigned Down)
{
    if (!Cal->Linked) return;
    Cal->Feed.down = Down;
    if (!Down || !FitValid(Cal)) return;
    /* The fit loaded under a touch: it is released and must lift before it
     * moves the new mapping. */
    rdch_cap_feed_leave(&Cal->Feed, 0);
    Cal->Ops->Release(Cal->Context, 0);
}

void NtCalStop(NT_CAL *Cal)
{
    if (!Cal->Linked) return;
    rdch_cap_stop(&Cal->Cap);
    RemoveEntryList(&Cal->Link);
    Cal->Linked = FALSE;
}

BOOLEAN NtCalFrame(NT_CAL *Cal, const struct tw_frame *Frame, BOOLEAN Broken)
{
    if (!Cal->Linked) return FALSE;
    Authorized(Cal, 0, NULL);
    if (rdch_cap_feed_frame(&Cal->Feed, &Cal->Cap, Frame, Broken)) return TRUE;
    return (BOOLEAN)(Cal->Required && !FitValid(Cal));
}

void NtCalRow(NT_CAL *Cal, struct rdch_st_row *Row)
{
    if (!Cal->Linked) return;
    /* A status read can be the first call after a console handoff: the old
     * session's capture is not published to the new one. */
    Authorized(Cal, 0, NULL);
    Row->fit_required = (rdch_u8)Cal->Required;
    Row->cal_valid = (rdch_u8)FitValid(Cal);
    if (!Cal->Required) Row->caps |= RDCH_ST_CAP_OPTIONAL_FIT;
    if (Cal->Cap.route.binding_len) {
        Row->caps |= RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET;
        if (Cal->Required && !FitValid(Cal)) Row->caps |= RDCH_ST_CAP_CAPTURE_READY;
    }
    if (Cal->Cap.lease.value) {
        Row->state |= RDCH_ST_S_CALIBRATING;
        /* Activity is withheld from the diverted collection only. */
        if (Cal->Cap.lease.kind == Row->kind)
            Row->state &= ~(RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE);
        Row->reason |= RDCH_ST_R_CAPTURE;
    }
}

void NtCalTick(void)
{
    PLIST_ENTRY entry;

    if (!LockDelivery) return;
    for (entry = Slots.Flink; entry != &Slots; entry = entry->Flink) {
        NT_CAL *cal = CONTAINING_RECORD(entry, NT_CAL, Link);

        Authorized(cal, 0, NULL);
        rdch_cap_tick(&cal->Cap);
    }
}

/* Delivery lock held. */
static NT_CAL *FindSlot(ULONG Id)
{
    PLIST_ENTRY entry;

    for (entry = Slots.Flink; entry != &Slots; entry = entry->Flink) {
        NT_CAL *cal = CONTAINING_RECORD(entry, NT_CAL, Link);

        if (cal->Cap.route.id == Id) return cal;
    }
    return NULL;
}

/* A stream check request for no slot is answered like one for an old
 * generation (section 5.4). */
static NTSTATUS StaleStream(UCHAR *Buffer, ULONG In, ULONG Out, ULONG *Used)
{
    ULONG command;

    if (!Buffer || In < 24) return STATUS_INVALID_PARAMETER;
    command = Get16(Buffer + 14);
    if (command < 1 || command > 3 || In != (command == 1 ? 28UL : 24UL) ||
        Get16(Buffer) != 1 || Get16(Buffer + 2) != In - 24 ||
        Get16(Buffer + 12) != RDCH_ST_KIND_SCREEN || Get32(Buffer + 20) ||
        (command == 1 ? Get32(Buffer + 16) != 0 : Get32(Buffer + 16) == 0))
        return STATUS_INVALID_PARAMETER;
    if (Out < (command == 3 ? 24UL : 32UL)) return STATUS_BUFFER_TOO_SMALL;
    Buffer[2] = Buffer[3] = 0;
    RtlZeroMemory(Buffer + 16, 8);
    Buffer[20] = RDCH_CAP_STALE;
    *Used = 24;
    return STATUS_SUCCESS;
}

static BOOLEAN Reloading;       /* delivery lock held */

BOOLEAN NtCalReload(BOOLEAN Begins)
{
    PLIST_ENTRY entry;
    BOOLEAN clear = TRUE;

    if (!LockDelivery) return TRUE;
    LockDelivery();
    for (entry = Slots.Flink; Begins && entry != &Slots; entry = entry->Flink)
        if (CONTAINING_RECORD(entry, NT_CAL, Link)->Cap.lease.value) clear = FALSE;
    Reloading = (BOOLEAN)(Begins && clear);
    UnlockDelivery();
    return clear;
}

NTSTATUS NtCalIoctl(PIRP Irp, PIO_STACK_LOCATION Stack)
{
    static struct rdch_cap absent = { &Host };
    static const NTSTATUS transport[] = {
        STATUS_SUCCESS, STATUS_INVALID_DEVICE_REQUEST, STATUS_INVALID_PARAMETER,
        STATUS_BUFFER_TOO_SMALL, STATUS_ACCESS_DENIED
    };
    ULONG code = Stack->Parameters.DeviceIoControl.IoControlCode;
    ULONG in = Stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG out = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    UCHAR *buffer = Irp->AssociatedIrp.SystemBuffer;
    const void *owner = Stack->FileObject;
    struct rdch_cal_record previous;
    struct rdch_cap *cap;
    NT_CAL *cal;
    ULONG console, epoch;
    unsigned used = 0;
    enum rdch_cap_result result;
    NTSTATUS status;
    int had = 0;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (!LockDelivery) return STATUS_INVALID_DEVICE_REQUEST;
    epoch = NtStatusConsoleEpoch(&console);
    if (!owner || !NtStatusCallerActive(Irp, console)) return STATUS_ACCESS_DENIED;

    LockDelivery();
    /* The console can change while this waits for the lock. */
    if (epoch != NtStatusConsoleEpoch(NULL)) {
        UnlockDelivery();
        return STATUS_ACCESS_DENIED;
    }
    if (code == RDCHCTL_CAL_BEGIN && Reloading) {
        UnlockDelivery();
        return STATUS_DEVICE_BUSY;
    }
    cal = buffer && in >= 24 ? FindSlot(Get32(buffer + 4)) : NULL;
    if (code == RDCHCTL_CAL_STREAM) {
        ULONG bytes = 0;

        if (cal)
            status = cal->Ops->Stream ?
                cal->Ops->Stream(cal->Context, cal, owner, buffer, in, out, &bytes) :
                STATUS_INVALID_DEVICE_REQUEST;
        else
            status = StaleStream(buffer, in, out, &bytes);
        UnlockDelivery();
        Irp->IoStatus.Information = bytes;
        return status;
    }
    cap = cal ? &cal->Cap : &absent;
    if (cal) {
        if (code == RDCHCTL_CAL_APPLY) {
            previous = cap->installed;
            had = cap->has_record;
        }
    }
    result = rdch_cap_call(cap, code, owner, buffer, in, buffer, out, &used);
    if (cal) {
        if (result == RDCH_CAP_OK && used >= 24 && Get16(buffer + 20) == RDCH_CAP_OK) {
            if (code == RDCHCTL_CAL_BEGIN) {
                cal->Epoch = epoch;
            } else if (code == RDCHCTL_CAL_APPLY &&
                       !cal->Ops->Fit(cal->Context, FitValid(cal) ? &cap->installed : NULL)) {
                cap->installed = previous;
                cap->has_record = had;
                RtlZeroMemory(buffer + 16, 4);
                buffer[20] = RDCH_CAP_INVALID;
                buffer[21] = 0;
            }
        }
    }
    UnlockDelivery();
    Irp->IoStatus.Information = used;
    return transport[result];
}

void NtCalCleanup(PFILE_OBJECT File)
{
    PLIST_ENTRY entry;

    if (!LockDelivery || !File) return;
    LockDelivery();
    for (entry = Slots.Flink; entry != &Slots; entry = entry->Flink) {
        NT_CAL *cal = CONTAINING_RECORD(entry, NT_CAL, Link);

        rdch_cap_cleanup(&cal->Cap, File);
        if (cal->Ops->Cleanup) cal->Ops->Cleanup(cal->Context, File);
    }
    UnlockDelivery();
}
