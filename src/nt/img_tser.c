/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rdctser.h"
#include "rdchset.h"
#ifndef RDCTSER_TEST
#include "platimg.h"
#include "rdchsetrd.h"
#include "rdchctl_nt.h"
#include "platver.h"
#endif
#include "rdchdiag.h"
#include "rdcrefuse.h"
#include "rdctctl.h"
#include "calnt.h"
#include "rdchbind.h"
#include "../core/status/rdchstat.h"
#include "../core/status/rdchreload.h"
#include "../core/touch/core/twlive.h"

static RDC_SERIAL_PORT Port;
static void *Engine;
static UCHAR Buttons;
static KEVENT StopLock, SerialGate;
static struct rdch_log_ring Ring;
static struct rdch_log_head Head;
static struct rdch_slots Refusals;
static struct rdch_once Once;
static ULONG LogTotal, Reason;
static BOOLEAN Configured, PortOpen, Recognized;
static int ActiveProtocol;
#ifndef RDCTSER_TEST
static const ULONG Version[] = { PLAT_FILE_VERSION };
#else
static const ULONG Version[] = { 0, 1, 0, 0 };
#endif
static PDEVICE_OBJECT ShutdownPort;
/* The one calibration slot and its stream check (record 0013, sections 5.4
 * and 7.4). SerialGate is their delivery lock. */
static NT_CAL Cal;
static struct mon_stream Check;
static rdch_u32 CheckId;
static NTSTATUS PortFailure;
static char Binding[RDCH_INI_ID_MAX + 1];
/* A touch in progress when its fit was looked up is not delivered. */
static BOOLEAN HoldTouch;
static ULONG LastPacket;
static BOOLEAN Synthetic;
static ULONG Releases;
/* AUTO: the controller whose fit is stored for this port, or TW_SER_AUTO. */
static int Preferred;

static BOOLEAN ReadValue(HANDLE Key, const WCHAR *Name, ULONG Type, void *Out, ULONG Size)
{
    struct {
        KEY_VALUE_PARTIAL_INFORMATION Value;
        WCHAR Space[64];
    } data;
    UNICODE_STRING name;
    ULONG length, used;
    NTSTATUS status;

    if (Key == NULL) return FALSE;
    RtlInitUnicodeString(&name, Name);
    status = ZwQueryValueKey(Key, &name, KeyValuePartialInformation, &data,
                             sizeof(data), &used);
    if (!NT_SUCCESS(status) || data.Value.Type != Type) return FALSE;
    length = data.Value.DataLength;
    if (used < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||
        length > used - FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data))
        return FALSE;
    if (Type == REG_SZ) {
        ULONG i;
        const WCHAR *value = (const WCHAR *)data.Value.Data;

        if (length < sizeof(WCHAR) || length % sizeof(WCHAR) || length > Size ||
            value[length / sizeof(WCHAR) - 1] != 0)
            return FALSE;
        for (i = 0; i + 1 < length / sizeof(WCHAR); i++) {
            if (!value[i]) return FALSE;
        }
    } else if (length != Size) return FALSE;
    RtlCopyMemory(Out, data.Value.Data, length);
    return TRUE;
}

static long TouchSetting(void *Context, const char *Name, long Default, int *Found)
{
    WCHAR wide[32];
    unsigned i;
    ULONG value;

    *Found = 0;
    if (!tw_stricmp(Name, "TouchNative") || !tw_stricmp(Name, "TouchFeedback"))
        return Default;
    for (i = 0; i + 1 < sizeof(wide) / sizeof(wide[0]) && Name[i]; i++)
        wide[i] = (WCHAR)Name[i];
    if (Name[i]) return Default;
    wide[i] = 0;
    if (!ReadValue((HANDLE)Context, wide, REG_DWORD, &value, sizeof(value)) ||
        value > 0x7FFFFFFFUL || (!tw_stricmp(Name, "TouchEnable") && value > 1))
        return Default;
    *Found = 1;
    return (long)value;
}

static BOOLEAN ParsePort(WCHAR *Text, RDC_SERIAL_PORT *Settings)
{
    static const WCHAR prefix[] = L"\\DosDevices\\COM";
    unsigned n = sizeof(prefix) / sizeof(prefix[0]) - 1;
    WCHAR *p = Text;
    BOOLEAN haveBaud = FALSE, haveProtocol = FALSE;

    while (*p == ' ' || *p == '\t') p++;
    if ((p[0] | 32) != 'c' || (p[1] | 32) != 'o' || (p[2] | 32) != 'm' ||
        p[3] < '1' || p[3] > '9') return FALSE;
    p += 3;
    Settings->Number = 0;
    RtlCopyMemory(Settings->Path, prefix, sizeof(prefix));
    while (*p >= '0' && *p <= '9') {
        ULONG digit = (ULONG)(*p - '0');

        if (n == sizeof(Settings->Path) / sizeof(Settings->Path[0]) - 1) return FALSE;

        if (Settings->Number > (MAXULONG - digit) / 10) return FALSE;
        Settings->Number = Settings->Number * 10 + digit;
        Settings->Path[n++] = *p++;
    }
    Settings->Path[n] = 0;
    Settings->Protocol = TW_SER_AUTO;
    Settings->Baud = 0;
    while (*p) {
        if (*p != ' ' && *p != '\t') return FALSE;
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (*p >= '0' && *p <= '9' && !haveBaud && !haveProtocol) {
            do {
                ULONG digit = (ULONG)(*p++ - '0');

                if (Settings->Baud > (MAXULONG - digit) / 10) return FALSE;
                Settings->Baud = Settings->Baud * 10 + digit;
            } while (*p >= '0' && *p <= '9');
            if (!Settings->Baud) return FALSE;
            haveBaud = TRUE;
        } else if (!haveProtocol) {
            char protocol[16];
            unsigned i = 0;

            while (*p && *p != ' ' && *p != '\t') {
                if (*p > 127 || i == sizeof(protocol) - 1) return FALSE;
                protocol[i++] = (char)*p++;
            }
            protocol[i] = 0;
            Settings->Protocol = tw_ser_proto(protocol);
            if (Settings->Protocol < 0) return FALSE;
            haveProtocol = TRUE;
        } else return FALSE;
    }
    if (!haveBaud) Settings->Baud = tw_ser_baud(Settings->Protocol);
    return TRUE;
}

/* The port settings as they were at the start, for record 0048. */
static WCHAR PortText[64], PortPath[64];

static void ReadPort(HANDLE Key, WCHAR Text[64], WCHAR Path[64])
{
    static const WCHAR off[] = L"off";

    if (!ReadValue(Key, L"SerialTouch", REG_SZ, Text, 64 * sizeof(WCHAR))) RtlCopyMemory(Text, off, sizeof(off));
    if (!ReadValue(Key, L"SerialDevice", REG_SZ, Path, 64 * sizeof(WCHAR))) Path[0] = 0;
}

static BOOLEAN SameText(const WCHAR *A, const WCHAR *B)
{
    while (*A && *A == *B) {
        A++;
        B++;
    }
    return (BOOLEAN)(*A == *B);
}

static BOOLEAN LoadSettings(PUNICODE_STRING RegistryPath, struct tw_config *Config)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;
    HANDLE service, key;
    WCHAR text[64], path[64] = {0};
    BOOLEAN enabled;

    InitializeObjectAttributes(&attributes, RegistryPath, OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&service, KEY_READ, &attributes))) return FALSE;
    RtlInitUnicodeString(&name, L"Parameters");
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, service, NULL);
    enabled = NT_SUCCESS(ZwOpenKey(&key, KEY_QUERY_VALUE, &attributes));
    ZwClose(service);
    if (!enabled) {
        ReadPort(NULL, PortText, PortPath);
        return FALSE;
    }
    ReadPort(key, PortText, PortPath);

    enabled = TouchHostEnabled(TouchSetting, key) &&
              ReadValue(key, L"SerialTouch", REG_SZ, text, sizeof(text)) &&
              ParsePort(text, &Port);
    if (enabled) {
        if (ReadValue(key, L"SerialDevice", REG_SZ, path, sizeof(path)) && path[0]) {
            enabled = path[0] == '\\';
            if (enabled) RtlCopyMemory(Port.Path, path, sizeof(path));
        }
        TouchHostLoadConfig(Config, TouchSetting, key);
    }
    ZwClose(key);
    return enabled;
}

static ULONG DriverVersion(void)
{
    return (Version[0] << 24) | (Version[1] << 16) | (Version[2] << 8) | Version[3];
}

void RdcSerialLock(void)
{
    KeWaitForSingleObject(&SerialGate, Executive, KernelMode, FALSE, NULL);
}

void RdcSerialUnlock(void)
{
    KeSetEvent(&SerialGate, IO_NO_INCREMENT, FALSE);
}

static void TserLog(ULONG Level, const char *Line)
{
    ULONG n = 0;

    if (!rdch_log_allows(&Head, Level)) return;
    while (Line[n]) n++;
    rdch_log_capture(&Head, Line, n);
    rdch_ring_append(&Ring, Line, n);
    if (LogTotal > MAXULONG - 1 - n) LogTotal = MAXULONG - 1;
    else LogTotal += n;
    OsLogStr(Line);
}

/* The controller answered at the port settings, by a saved check. */
static BOOLEAN StreamVerified(void)
{
    const struct rdch_cal_record *record = &Cal.Cap.installed;

    return (BOOLEAN)(Cal.Protocol && Cal.Cap.has_record && record->mode != 4 &&
                     record->protocol == Cal.Protocol && record->verified == Cal.Baud);
}

static BOOLEAN PortInUse(NTSTATUS Status)
{
    return Status == STATUS_ACCESS_DENIED || Status == STATUS_SHARING_VIOLATION ||
           Status == STATUS_DEVICE_BUSY;
}

/* A port that is not open cannot answer a check. */
static void CalCheckNoPort(void)
{
    if (PortInUse(PortFailure)) mon_stream_port_busy(&Check, OsTimeMs());
    else mon_stream_cancel(&Check, OsTimeMs());
}

/* The port is gone: no check can finish and no capture can see a touch. */
static void CalPortLost(void)
{
    CalCheckNoPort();
    /* A finished result must not be saved for a port that has gone. */
    if (Check.state == RDCH_STREAM_VERIFIED || Check.state == RDCH_STREAM_NO_FRAMES)
        mon_stream_forget(&Check);
    if (Cal.Cap.lease.value) rdch_cap_cleanup(&Cal.Cap, Cal.Cap.lease.owner);
    if (Cal.Cap.write.value) rdch_cap_cleanup(&Cal.Cap, Cal.Cap.write.owner);
}

ULONG RdcSerialReleases(void)
{
    return Releases;
}

void RdcSerialSynthetic(BOOLEAN Set)
{
    Synthetic = Set;
}

void RdcSerialByte(int Decoded, ULONG Now)
{
    /* The clock as it is: a binding loaded since Now can have taken long. */
    LastPacket = OsTimeMs();
    mon_stream_frame(&Check, Decoded, Now);
}

void RdcSerialBroken(ULONG Now)
{
    mon_stream_frame(&Check, -1, Now);
    if (Cal.Cap.lease.value) rdch_cap_sample(&Cal.Cap, 0, 0, RDCH_CAP_DISCONTINUITY);
}

void RdcSerialTick(ULONG Now)
{
    /* Its lift may have been one of the packets the detection used. */
    if (HoldTouch && Now - LastPacket >= 250) HoldTouch = FALSE;
    mon_stream_tick(&Check, Now);
    NtCalTick();
}

static void CalRelease(void *Context, unsigned Kind)
{
    (void)Context;
    (void)Kind;
    ++Releases;
    TouchHostRelease(Engine);
}

static BOOLEAN CalFit(void *Context, const struct rdch_cal_record *Record)
{
    (void)Context;
    return (BOOLEAN)(TouchHostSetFit(Engine, Record) != 0);
}

static int CalGate(void *Context, const struct tw_frame *Frame)
{
    int held;

    (void)Context;
    held = NtCalFrame(&Cal, Frame, Synthetic);
    if (HoldTouch) {
        if (!Frame->n) HoldTouch = FALSE;
        return 1;
    }
    return held;
}

static BOOLEAN CalBusy(void *Context)
{
    (void)Context;
    mon_stream_tick(&Check, OsTimeMs());
    return (BOOLEAN)(mon_stream_running(&Check) != 0);
}

/* A closed handle takes its check with it. */
static void CalCleanup(void *Context, const void *Owner)
{
    (void)Context;
    if (Check.owner == Owner) mon_stream_forget(&Check);
}

/* A port that is not open shows a capture no touch. */
static BOOLEAN CalReady(void *Context)
{
    (void)Context;
    return PortOpen;
}

/* Save with flag 2: the record stores what the check of this owner found. */
static enum rdch_cap_result CalVerify(void *Context, const void *Owner, rdch_u32 Token,
                                      const struct rdch_cal_record *Record)
{
    (void)Context;
    mon_stream_tick(&Check, OsTimeMs());
    if (Check.owner != Owner || Check.id != Token) return RDCH_CAP_STALE;
    if (Check.state != RDCH_STREAM_VERIFIED && Check.state != RDCH_STREAM_NO_FRAMES)
        return RDCH_CAP_REFUSED;
    if (Record->points ||
        Record->verified != (Check.state == RDCH_STREAM_VERIFIED ? Cal.Baud : 0))
        return RDCH_CAP_INVALID;
    mon_stream_forget(&Check);
    return RDCH_CAP_OK;
}

/* RDCHCTL_CAL_STREAM: start (1), read the result (2) or cancel (3). */
static NTSTATUS CalStream(void *Context, NT_CAL *Slot, const void *Owner, UCHAR *Buffer,
                          ULONG In, ULONG Out, ULONG *Used)
{
    unsigned command, size, result = RDCH_CAP_OK;
    rdch_u32 token, now;

    (void)Context;
    *Used = 0;
    if (Buffer == NULL || In < 24) return STATUS_INVALID_PARAMETER;
    command = rdch_get16(Buffer + 14);
    token = rdch_get32(Buffer + 16);
    if (command < 1 || command > 3 || In != (command == 1 ? 28U : 24U) ||
        rdch_get16(Buffer) != 1 || rdch_get16(Buffer + 2) != In - 24 ||
        rdch_get16(Buffer + 12) != RDCH_ST_KIND_SCREEN || rdch_get32(Buffer + 20) ||
        (command == 1 ? token != 0 : token == 0))
        return STATUS_INVALID_PARAMETER;
    size = command == 3 ? 24 : 32;
    if (Out < size) return STATUS_BUFFER_TOO_SMALL;
    now = OsTimeMs();
    mon_stream_tick(&Check, now);
    rdch_cap_tick(&Slot->Cap);
    if (rdch_get32(Buffer + 4) != Slot->Cap.route.id ||
        rdch_get32(Buffer + 8) != Slot->Cap.route.generation) {
        result = RDCH_CAP_STALE;
    } else if (command == 1) {
        if (Slot->Cap.lease.value || Slot->Cap.write.value || mon_stream_running(&Check) ||
            (Check.id && Check.owner != Owner))
            result = RDCH_CAP_BUSY;
        /* With auto the check also finds the controller, before any binding. */
        else if ((!Slot->Cap.route.binding_len && Port.Protocol != TW_SER_AUTO) ||
                 StreamVerified() || CheckId == (rdch_u32)0xffffffffUL)
            result = RDCH_CAP_REFUSED;
        else if (rdch_get32(Buffer + 24) != Slot->Cap.installed.revision)
            result = RDCH_CAP_STALE;
        else {
            token = ++CheckId;
            mon_stream_start(&Check, Owner, token, now);
            /* Packets received before the check are no evidence for it. */
            ++Releases;
            if (!PortOpen) CalCheckNoPort();
        }
    } else if (Check.id != token || Check.owner != Owner) {
        result = RDCH_CAP_STALE;
    } else if (command == 3) {
        mon_stream_cancel(&Check, now);
    }
    if (result) size = 24;
    rdch_put16(Buffer + 2, (rdch_u16)(size - 24));
    rdch_put32(Buffer + 16, result ? 0 : token);
    rdch_put16(Buffer + 20, (rdch_u16)result);
    if (size == 32) {
        rdch_put32(Buffer + 24, command == 1 ? RDCH_STREAM_MS : Check.state);
        rdch_put32(Buffer + 28, 0);
    }
    *Used = size;
    return STATUS_SUCCESS;
}

static const NT_CAL_OPS CalOps = {
    CalRelease, CalFit, CalVerify, CalBusy, CalStream, CalCleanup, CalReady
};

/* Gate held. Binds the slot to a controller (TW_SER_AUTO: none yet) and
 * puts that binding's fit in force. A serial route delivers only through a
 * fit (record 0013, section 6). Id and generation stay: it is the same port. */
static void CalBind(int Protocol)
{
    NT_CAL_START start;

    /* A result found before this binding cannot be saved under it. */
    if (!mon_stream_running(&Check)) mon_stream_forget(&Check);
    NtCalStop(&Cal);
    RtlZeroMemory(&start, sizeof(start));
    start.Id = start.Generation = 1;
    start.Kinds = 1U << RDCH_ST_KIND_SCREEN;
    if (Protocol != TW_SER_AUTO &&
        rdch_bind_serial(Binding, sizeof(Binding), Port.Number,
                         (enum rdch_bind_protocol)(Protocol - 1)))
        start.Binding = Binding;
    start.Protocol = (ULONG)Protocol;
    start.Baud = Port.Baud;
    start.Required = TRUE;
    NtCalStart(&Cal, &CalOps, NULL, &start);
}

BOOLEAN RdcSerialLost(void)
{
    if (Cal.Cap.lease.value || Cal.Cap.write.value) return FALSE;
    TouchHostRelease(Engine);
    Preferred = TW_SER_AUTO;
    CalBind(TW_SER_AUTO);
    ActiveProtocol = TW_SER_AUTO;
    Recognized = HoldTouch = FALSE;
    return TRUE;
}

/* Before the port is read: binding the slot is how the fit is looked up. */
static int CalHasFit(void *Context, int Protocol)
{
    struct rdch_st_row row;

    (void)Context;
    CalBind(Protocol);
    RtlZeroMemory(&row, sizeof(row));
    row.kind = RDCH_ST_KIND_SCREEN;
    NtCalRow(&Cal, &row);
    return row.cal_valid;
}

static void CalStart(void)
{
    TouchHostSetGate(Engine, CalGate, NULL);
    NtCalInit(RdcSerialLock, RdcSerialUnlock);
    RdcSerialLock();
    Preferred = Port.Protocol == TW_SER_AUTO ? tw_ser_remembered(CalHasFit, NULL) : TW_SER_AUTO;
    CalBind(Port.Protocol);
    RdcSerialUnlock();
}

int RdcSerialPreferred(void)
{
    return Preferred;
}

static void SerialIdentity(struct rdch_identity *Id)
{
    RtlZeroMemory(Id, sizeof(*Id));
    Id->driver = RDCH_DRV_TSER;
    Id->function = RDCH_FN_SERIAL_TOUCH;
    Id->pci_loc = Id->bus_addr = RDCH_UNKNOWN;
    UsbFormat(Id->pnp_hid, sizeof(Id->pnp_hid), "COM%u", Port.Number);
}

void RdcSerialRefused(NTSTATUS Status, ULONG Waited)
{
    static const char text[] = "serial touch port could not be opened, configured or read";
    struct rdch_refusal record;

    RtlZeroMemory(&record, sizeof(record));
    SerialIdentity(&record.id);
    record.driver_ver = DriverVersion();
    record.uptime_ms = OsTimeMs();
    record.step = RDCH_STEP_IDENTIFY;
    record.reason = RDCH_REASON_SERIAL_NO_ANSWER;
    record.status = (ULONG)Status;
    record.detail = Port.Number;
    record.waited_ms = Waited;
    record.irq_line = record.acpi_sta = RDCH_UNKNOWN;
    RtlCopyMemory(record.text, text, sizeof(text));

    RdcSerialLock();
    Reason = record.reason;
    PortFailure = Status;
    CalPortLost();
    rdch_record_refusal(&Refusals, &record);
    RdcRefusalFlush(&Refusals);
    if (rdch_first_reason(&Once, &record.id, record.reason))
        TserLog(1, "tser: serial touch port could not be opened, configured or read\n");
    RdcSerialUnlock();
}

void RdcSerialOpened(void)
{
    RdcSerialLock();
    PortOpen = TRUE;
    PortFailure = STATUS_SUCCESS;
    TserLog(1, "tser: serial port configured\n");
    RdcSerialUnlock();
}

void RdcSerialDiscovered(int Protocol)
{
    struct rdch_identity id;

    SerialIdentity(&id);
    if (rdch_record_started(&Refusals, &Once, &id, DriverVersion(), OsTimeMs()))
        RdcRefusalFlush(&Refusals);
    Reason = 0;
    Recognized = TRUE;
    ActiveProtocol = Protocol;
    if (Port.Protocol == TW_SER_AUTO && Protocol != TW_SER_AUTO) {
        /* The touch that was detected gives no pointer movement. */
        CalBind(Protocol);
        /* The controller found before is named by its first touching
         * packet, which already goes through its fit. */
        HoldTouch = (BOOLEAN)(Protocol != Preferred);
        LastPacket = OsTimeMs();
    }
    TserLog(1, "tser: serial touch recognized\n");
}

void RdcSerialFrameLogged(void)
{
    TserLog(2, "tser: accepted touch frame\n");
}

void RdcSerialClosed(void)
{
    PortOpen = Recognized = FALSE;
    CalPortLost();
    RdcRefusalFlush(&Refusals);
}

static void CopyRing(char *Out, rdch_u32 Max, rdch_u32 *Used)
{
    *Used = rdch_ring_copy(&Ring, Out, Max);
}

static NTSTATUS OpenParameters(HANDLE *Key)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES attributes;

    RtlInitUnicodeString(&name, L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCTSER\\Parameters");
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwOpenKey(Key, KEY_QUERY_VALUE, &attributes);
}

static NTSTATUS ReloadTouch(void)
{
    struct tw_config config;
    HANDLE key;
    NTSTATUS status = OpenParameters(&key);

    if (!NT_SUCCESS(status)) return status;
    TouchHostLoadConfig(&config, TouchSetting, key);
    ZwClose(key);
    TouchHostConfigure(Engine, &config);
    return STATUS_SUCCESS;
}

/* Record 0048. The port and the controller are opened once. */
void NtReload(struct rdch_reload *R)
{
    WCHAR text[64], path[64];
    HANDLE key;

    RdcSerialLock();
    Head.level = RdcLogLevel();
    if (!NT_SUCCESS(OpenParameters(&key))) key = NULL;
    ReadPort(key, text, path);
    if (key != NULL) ZwClose(key);
    if (!SameText(text, PortText)) rdch_reload_wait(R, RDC_SET_SerialTouch, 0, RDCH_RL_WAIT_RESTART);
    if (!SameText(path, PortPath)) rdch_reload_wait(R, RDC_SET_SerialDevice, 0, RDCH_RL_WAIT_RESTART);
    if (key != NULL && Configured && Engine != NULL && R->changed) {
        /* What the touch holds goes up first. */
        TouchHostRelease(Engine);
        (void)ReloadTouch();
    }
    RdcSerialUnlock();
}

static NTSTATUS TouchIoctl(ULONG Code, UCHAR *Buffer, ULONG In, ULONG Out, PULONG Used)
{
    struct rdctctl_header *header = (struct rdctctl_header *)Buffer;
    ULONG bytes = sizeof(*header);
    const TOUCH_STATE *engine;
    struct tw_cmd cmd;

    if (In < bytes || Out < bytes) return STATUS_BUFFER_TOO_SMALL;
    if (header->size != bytes || header->version != RDCTCTL_VERSION)
        return STATUS_INVALID_PARAMETER;
    if (header->index != 0 || !Configured) return STATUS_NO_SUCH_DEVICE;
    if (!PortOpen) return STATUS_DEVICE_NOT_READY;
    engine = TouchHostEngine(Engine);
    /* A capture's touches are not for other readers (record 0013, section 5.3). */
    if (Cal.Cap.lease.value && (Code == RDCHCTL_TOUCH_810 || Code == RDCHCTL_TOUCH_812))
        return STATUS_DEVICE_BUSY;
    if (Code == RDCHCTL_TOUCH_810) {
        struct tw_info *info = (struct tw_info *)(header + 1);

        bytes += sizeof(*info);
        if (Out < bytes) return STATUS_BUFFER_TOO_SMALL;
        tw_info_fill(info, engine);
        info->ndev = 1;
        info->flags |= TWI_SERIAL | TWI_USBWIN;
        info->app = TW_APP_TOUCHSCREEN;
        info->maxc = 1;
        info->pid = (tw_u16)ActiveProtocol;
    } else if (Code == RDCHCTL_TOUCH_812) {
        struct tw_touch *touch = (struct tw_touch *)(header + 1);

        bytes += sizeof(*touch);
        if (Out < bytes) return STATUS_BUFFER_TOO_SMALL;
        tw_touch_fill(touch, engine, OsTimeMs());
        touch->flags |= TWI_SERIAL;
    } else {
        if (In < bytes + sizeof(cmd)) return STATUS_BUFFER_TOO_SMALL;
        RtlCopyMemory(&cmd, header + 1, sizeof(cmd));
        if (cmd.magic != TW_MAGIC) return STATUS_INVALID_PARAMETER;
        switch (cmd.op) {
        case TWC_GETCFG:
            bytes += sizeof(cmd);
            if (Out < bytes) return STATUS_BUFFER_TOO_SMALL;
            cmd.cfg = engine->cfg;
            RtlCopyMemory(header + 1, &cmd, sizeof(cmd));
            break;
        case TWC_SETCFG:
            TouchHostConfigure(Engine, &cmd.cfg);
            break;
        case TWC_RELOAD: {
            NTSTATUS status = ReloadTouch();

            if (!NT_SUCCESS(status)) return status;
            break;
        }
        case TWC_MARK:
            TserLog(1, "tser: touch control marker\n");
            break;
        default:
            return STATUS_NOT_SUPPORTED;
        }
    }
    header->result = 0;
    *Used = bytes;
    return STATUS_SUCCESS;
}

NTSTATUS RdcSerialIoctl(ULONG Code, UCHAR *Buffer, ULONG In, ULONG Out, PULONG Used)
{
    NTSTATUS status = STATUS_SUCCESS;

    *Used = 0;
    if (KeGetCurrentIrql() != PASSIVE_LEVEL) return STATUS_INVALID_DEVICE_STATE;
    if (!Buffer && (In || Out)) return STATUS_INVALID_PARAMETER;

    RdcSerialLock();
    switch (Code) {
    case RDCHCTL_GET_DIAGNOSTICS:
    case RDCHCTL_GET_LOG: {
        struct rdch_log_info info;

        info.driver = RDCH_DRV_TSER;
        info.driver_ver = DriverVersion();
        info.uptime_ms = OsTimeMs();
        info.flags = RDCH_LG_F_DEBUG_COPY;
        info.ring_size = sizeof(Ring.text);
        info.ring_bytes = Ring.bytes;
        info.ring_total = LogTotal;
        if (Code == RDCHCTL_GET_LOG)
            *Used = rdch_log_answer(Buffer, Out, &Head, &info, CopyRing);
        else {
            info.flags |= RDCH_LG_F_ORIGIN;
            *Used = rdch_diagnostics_answer(Buffer, Out, &Head, &info, &Refusals);
        }
        if (!*Used) status = STATUS_BUFFER_TOO_SMALL;
        break;
    }
    case RDCHCTL_LIST_DEVICES:
        if (Configured) {
            struct rdch_evidence entry;

            if (Out < RDCH_EV_SIZE) {
                status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            RtlZeroMemory(&entry, sizeof(entry));
            entry.function = RDCH_FN_SERIAL_TOUCH;
            entry.protocol = RDCH_PROTOCOL_SERIAL_TOUCH;
            entry.route = RDCH_ROUTE_SERIAL;
            entry.state = Reason ? RDCH_STATE_DECLINED :
                          Recognized ? RDCH_STATE_SERVED : RDCH_STATE_STOPPED;
            entry.reason = Reason;
            entry.contacts = 1;
            entry.x_max = entry.y_max = 65535;
            entry.pci_loc = entry.bus_addr = entry.irq_line = entry.acpi_sta = RDCH_UNKNOWN;
            rdch_evidence_write(Buffer, &entry);
            *Used = RDCH_EV_SIZE;
        }
        break;
    case RDCHCTL_SET_LEVEL:
        if (In < sizeof(ULONG)) status = STATUS_BUFFER_TOO_SMALL;
        else if (!rdch_log_set_level(&Head, rdch_get32(Buffer))) status = STATUS_INVALID_PARAMETER;
        else RdcSetLevel(Head.level);
        break;
    case RDCHCTL_TOUCH_810:
    case RDCHCTL_TOUCH_811:
    case RDCHCTL_TOUCH_812:
        status = TouchIoctl(Code, Buffer, In, Out, Used);
        break;
    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }
    RdcSerialUnlock();
    return status;
}

static struct tw_live LiveTouch;

static void Seen(void *Context, const struct tw_frame *Frame)
{
    (void)Context;
    if (!RDCH_LIVE_ON(&rdch_live)) return;
    tw_live_tool(&LiveTouch, Frame->app, Frame->n);
    tw_live_frame(&LiveTouch, Frame, OsTimeMs());
}

ULONG NtStatusRows(struct rdch_st_row *Rows, ULONG Max)
{
    struct rdch_st_row row = { 1, 1, RDCH_ST_KIND_SCREEN, 0, 0, 0, 0, 0 };
    ULONG count = 0;

    if (!Max) return 0;
    RdcSerialLock();
    if (Configured) {
        row.state = RDCH_ST_S_PRESENT;
        if (Recognized) {
            row.state |= RDCH_ST_S_ENABLED | RDCH_ST_S_ACTIVITY_AVAILABLE;
            if (TouchHostActivity(Engine) & TOUCHHOST_FINGER_DOWN)
                row.state |= RDCH_ST_S_TOUCHING;
        } else {
            row.reason = RDCH_ST_R_ACTIVITY_UNAVAILABLE;
            if (Reason) {
                row.state |= RDCH_ST_S_FAULT_OR_REFUSED;
                row.reason |= RDCH_ST_R_DEVICE_FAULT;
            }
        }
        NtCalRow(&Cal, &row);
        if (!StreamVerified()) row.reason |= RDCH_ST_R_SERIAL_STREAM_UNVERIFIED;
        /* A named controller is checked before capture. With auto the
         * client has no setting to tell that from, so it is offered here. */
        if (Port.Protocol == TW_SER_AUTO && !row.cal_valid)
            row.caps |= RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE |
                        RDCH_ST_CAP_CAPTURE_READY;
        else if (!StreamVerified())
            row.caps &= (rdch_u16)~RDCH_ST_CAP_CAPTURE_READY;
        if (!PortOpen) row.caps &= (rdch_u16)~RDCH_ST_CAP_CAPTURE_READY;
        if (!row.cal_valid)
            row.state &= ~(RDCH_ST_S_ENABLED | RDCH_ST_S_TOUCHING);
        if (CalBusy(NULL)) {
            row.state |= RDCH_ST_S_CALIBRATING;
            row.reason |= RDCH_ST_R_CAPTURE;
        }
        Rows[0] = row;
        count = 1;
    }
    RdcSerialUnlock();
    return count;
}

ULONG NtLiveRows(struct rdch_live_row *Rows, ULONG Max)
{
    struct rdch_st_row st;

    /* The caller's gate keeps the row's answer and this one together. */
    if (!Max || !NtStatusRows(&st, 1)) return 0;
    rdch_live_row(Rows, st.id, st.generation, st.kind, (st.state & RDCH_ST_S_ENABLED) != 0);
    if (st.state & RDCH_ST_S_CALIBRATING) {
        Rows->flags |= RDCH_LV_S_BUSY;
        return 1;
    }
    RdcSerialLock();
    if (Recognized) {
        Rows->max_contacts = 1;
        tw_live_row(Rows, &LiveTouch, OsTimeMs(), (st.state & RDCH_ST_S_TOUCHING) != 0,
                    TouchHostEngine(Engine), NULL);
    }
    RdcSerialUnlock();
    return 1;
}

static void Emit(void *Context, const struct touchhost_event *Event)
{
    (void)Context;
    if (Event->kind == TOUCHHOST_POINTER) {
        USB_MOUSE_EVENT mouse = {0};
        UCHAR buttons = Event->data.pointer.buttons;
        unsigned i;

        if (RDCH_LIVE_ON(&rdch_live))
            rdch_live_pointer(&rdch_live, tw_live_sent(&LiveTouch), OsTimeMs(), buttons, 0, 0, Event->data.pointer.wheel,
                              Event->data.pointer.hwheel);

        for (i = 0; i < 5; i++) {
            UCHAR bit = (UCHAR)(1 << i);

            if ((Buttons ^ buttons) & bit)
                mouse.ButtonFlags |= (USHORT)(1 << (2 * i + ((buttons & bit) ? 0 : 1)));
        }
        Buttons = buttons;
        mouse.Absolute = TRUE;
        mouse.X = Event->data.pointer.x;
        mouse.Y = Event->data.pointer.y;
        mouse.Wheel = Event->data.pointer.wheel;
        mouse.Pan = Event->data.pointer.hwheel;
        if (mouse.Wheel) mouse.ButtonFlags |= UMOU_WHEEL;
        OsMouseInput(&mouse);
    } else if (Event->kind == TOUCHHOST_KEY) {
        USB_KEY_EVENT key;

        key.MakeCode = (USHORT)(Event->data.key.scan & 0xFF);
        key.Flags = Event->data.key.make ? UKEY_MAKE : UKEY_BREAK;
        if (Event->data.key.scan & TOUCHHOST_SCAN_E0) key.Flags |= UKEY_E0;
        OsKbdInput(&key, 1);
    }
}

#define SERIAL_STOP_MS 5000

static void Stop(BOOLEAN Shutdown)
{
    LARGE_INTEGER wait;
    ULONG began = OsTimeMs(), elapsed;
    BOOLEAN joined;

    wait.QuadPart = -(LONGLONG)SERIAL_STOP_MS * 10000;
    if (KeWaitForSingleObject(&StopLock, Executive, KernelMode, FALSE,
                              Shutdown ? &wait : NULL) != STATUS_SUCCESS) {
        OsLogStr("tser: serial shutdown join timed out\n");
        return;
    }
    elapsed = OsTimeMs() - began;
    joined = RdcSerialStop(elapsed < SERIAL_STOP_MS ? SERIAL_STOP_MS - elapsed : 0);
    if (!joined) {
        /* The reader may still own SerialGate. Use the host log directly. */
        if (Shutdown) OsLogStr("tser: serial shutdown join timed out\n");
        else {
            OsLogStr("tser: serial unload waiting for rundown\n");
            /* DriverUnload returns VOID. Keep the callback active and the
             * image resident until neither system thread can execute it. */
            RdcSerialDrain();
            joined = TRUE;
        }
    }
    if (joined) {
        RdcSerialLock();
        RdcRefusalFlush(&Refusals);
        RdcSerialUnlock();
    }
    KeSetEvent(&StopLock, IO_NO_INCREMENT, FALSE);
}

static NTSTATUS NTAPI Dispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    UCHAR major = IoGetCurrentIrpStackLocation(Irp)->MajorFunction;

    if (major == IRP_MJ_DEVICE_CONTROL || major == IRP_MJ_INTERNAL_DEVICE_CONTROL)
        return NtInputIoctl(Device, Irp);
    if (major == IRP_MJ_SHUTDOWN) Stop(TRUE);
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static VOID NTAPI Unload(PDRIVER_OBJECT Driver)
{
    (void)Driver;
    Stop(FALSE);
    if (Cal.Linked) {
        RdcSerialLock();
        NtCalStop(&Cal);
        RdcSerialUnlock();
    }
    if (ShutdownPort != NULL) {
        IoUnregisterShutdownNotification(ShutdownPort);
        ShutdownPort = NULL;
    }
    RdcCtlRemove();
    NtSerialDeletePorts();
    if (Engine != NULL) {
        OsFree(Engine);
        Engine = NULL;
    }
    OsFree(NtRegistryPath.Buffer);
    RtlZeroMemory(&NtRegistryPath, sizeof(NtRegistryPath));
}

static BOOLEAN HasWheel(void)
{
    return TRUE;
}

static const NT_INPUT_OPS InputOps = {
    NULL, NULL, NULL, NULL, NULL, NULL, HasWheel, NULL
};

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT Driver, PUNICODE_STRING RegistryPath)
{
    struct tw_config config;
    NTSTATUS status;

    KeInitializeEvent(&StopLock, SynchronizationEvent, TRUE);
    KeInitializeEvent(&SerialGate, SynchronizationEvent, TRUE);
    Driver->DriverUnload = Unload;
    Configured = LoadSettings(RegistryPath, &config);
    ActiveProtocol = Port.Protocol;
    PortOpen = Recognized = FALSE;
    Reason = LogTotal = 0;
    PortFailure = STATUS_SUCCESS;
    CheckId = 0;
    HoldTouch = Synthetic = FALSE;
    mon_stream_forget(&Check);
    RtlZeroMemory(&Cal, sizeof(Cal));
    RtlZeroMemory(&Refusals, sizeof(Refusals));
    RtlZeroMemory(&Once, sizeof(Once));
    RdcRefusalLoad(&Refusals);

    RdcSetLoad(RegistryPath, L"RDCTSER");
    NtOsInit(RegistryPath, L"RDCTSER");
    NtKernelInit(Driver);
    rdch_log_init(&Head, RdcLevelRead());
    rdch_ring_init(&Ring);
    RdcSetLevel(Head.level);
    TserLog(1, "tser: serial touch settings loaded\n");
    Driver->MajorFunction[IRP_MJ_CREATE] = Dispatch;
    Driver->MajorFunction[IRP_MJ_CLOSE] = Dispatch;
    Driver->MajorFunction[IRP_MJ_CLEANUP] = Dispatch;
    Driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = Dispatch;
    Driver->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = Dispatch;
    Driver->MajorFunction[IRP_MJ_SHUTDOWN] = Dispatch;
    if (!Configured) {
        RdcCtlInstall(Driver);
        return STATUS_SUCCESS;
    }
    Engine = OsAlloc(TouchHostSize());
    if (Engine == NULL) {
        Unload(Driver);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    TouchHostInitFrames(Engine, &config, Emit, NULL);
    TouchHostSetSeen(Engine, Seen, NULL);
    CalStart();
    NtInputRegisterOps(&InputOps);
    /* Legacy class drivers open the numbered stock port names published here. */
    status = NtInputCreate(Driver);
    if (NT_SUCCESS(status) && Driver->DeviceObject != NULL) {
        KeWaitForSingleObject(&StopLock, Executive, KernelMode, FALSE, NULL);
        status = IoRegisterShutdownNotification(Driver->DeviceObject);
        if (NT_SUCCESS(status)) {
            ShutdownPort = Driver->DeviceObject;
            status = RdcSerialStart(&Port, Engine);
        }
        KeSetEvent(&StopLock, IO_NO_INCREMENT, FALSE);
    }
    if (!NT_SUCCESS(status)) Unload(Driver);
    else RdcCtlInstall(Driver);
    return status;
}
