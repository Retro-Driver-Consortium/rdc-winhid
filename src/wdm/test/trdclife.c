/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "../../include/rdchctl.h"
#include "../../include/rdchdiag.h"
#include "../../core/status/rdchstat.h"
#include <ntifs.h>
#include <hidport.h>
#include <usbdi.h>
#include <usbdlib.h>

/* Idle protects the extension on its own pages after the final release
 * from ReadDone, ReadDpc and TimerDpc. PowerDone is checked after it
 * signals PowerClear and releases Lock.
 */

/* Fibers let the actual worker wait and terminate on a separate stack while
 * the fixture controls exactly when the lower stack and DPC run.
 */
DECLSPEC_IMPORT PVOID NTAPI ConvertThreadToFiber(PVOID);
DECLSPEC_IMPORT PVOID NTAPI CreateFiber(SIZE_T, VOID (NTAPI *)(PVOID), PVOID);
DECLSPEC_IMPORT VOID NTAPI SwitchToFiber(PVOID);
DECLSPEC_IMPORT VOID NTAPI DeleteFiber(PVOID);
DECLSPEC_IMPORT PVOID NTAPI VirtualAlloc(PVOID, SIZE_T, ULONG, ULONG);
DECLSPEC_IMPORT LONG NTAPI VirtualProtect(PVOID, SIZE_T, ULONG, PULONG);
DECLSPEC_IMPORT LONG NTAPI VirtualFree(PVOID, SIZE_T, ULONG);

static void check(int ok, const char *condition, int line)
{
    if (!ok) {
        printf("FAIL line %d: %s\nRESULT trdclife FAIL\n", line, condition);
        exit(1);
    }
}

#define CHECK(expr) check(!!(expr), #expr, __LINE__)

static PVOID main_fiber, worker_fiber;
static PVOID thread_context;
static VOID (NTAPI *thread_start)(PVOID);
static BOOLEAN terminated, poisoned, poison_idle;
static LONG refs;
#ifndef RDCTOUCH_NT_CONTROL
static PKEVENT worker_end_event, worker_last_signal;
static BOOLEAN worker_pause_due, finish_worker_before_wait;
#endif
static KIRQL level;
static PKDPC queued, timed, gesture_timed;
static ULONG ticks, retry_tick;
static ULONG tick_increment = 100000UL;
static KIRQL cancel_lock;
static PIRP interrupt_irp;
static unsigned allocs, starts, joins, selects, deselects, power_next, cancellations;
static unsigned worker_closes;
static NTSTATUS power_status, thread_status, cancel_status = STATUS_CANCELLED;
static BOOLEAN defer_power;
static BOOLEAN completion_available, completion_fails;
static unsigned completion_lookups, completion_reads, completion_power, completion_refs;
static unsigned completion_sync_pnp, completion_sync_usb;
static PIO_COMPLETION_ROUTINE fail_completion;
static unsigned failed_registrations;
static BOOLEAN fail_usb_completion;
static unsigned lower_calls, power_calls, plain_completions;
static USHORT disconnect_function;
static void (*on_sync_disconnect)(void), (*on_submission_wait)(void);
static BOOLEAN fail_read_alloc, short_feature;
static NTSTATUS debug_query_status, debug_query_result;
static unsigned debug_queries;
static PIRP defer_gate_power;
static NTSTATUS disconnect_nt;
static USBD_STATUS disconnect_usb;
static BOOLEAN suspend_read_done, read_done_suspended, last_release_raised;
static void (*on_idle_wait)(void);
static NTSTATUS config_open_status;
static PCWSTR config_fail_value;
static unsigned config_fail_after, config_fail_seen;
static void (*on_config_query)(void);
static unsigned config_query_failures, config_later_successes;
static void (*on_reset)(void);
static BOOLEAN bad_reset;
static NTSTATUS lower_start_status;
static unsigned sync_requests, fail_irp_request, fail_pool_request;
static SIZE_T fail_pool_size;
static unsigned skip_pool_matches;
static BOOLEAN two_pipes, check_page_limit;
static DEVICE_OBJECT second_pdo;
static unsigned settings_keys, settings_closes;
static BOOLEAN distinct_settings, hosted_95;
static ULONG device_levels[] = {RDCH_LEVEL_OFF, RDCH_LEVEL_DIAG};
static int software_keys[2], parameter_keys[2];
static PVOID last_pool;
static BOOLEAN check_urb_copy, check_descriptor_buffer, physical_descriptor;
static USBD_STATUS cancel_usb = USBD_STATUS_SUCCESS;
static void (*on_power_call)(void), (*on_scroll_read)(void);
static PVOID reload_fiber;
static BOOLEAN reload_waiting;
static BOOLEAN delay_sync, sync_cancelled, sync_completed;
enum {
    BIND_URB_ERROR = 27, BIND_URB_SHORT, BIND_REMOVED_STALL, BIND_DELETED_STALL,
    BIND_CANCELLED_URB, BIND_SUBSTITUTED, BIND_QUERY_FAILED, BIND_FIRST_LANGUAGE,
    BIND_NO_LANGUAGE, BIND_LATE_STRING, BIND_SETTLES, BIND_UNREADABLE_BACKUP,
    BIND_HOSTED_NT, BIND_NO_POOL, BIND_ENUM_FAILED, BIND_CANCELLED_IRP, BIND_NO_IRP,
    BIND_QUERY_CHURN, BIND_HOST_CASE, BIND_DENIED_STALL,
    BIND_PENDING_URB, BIND_HOST_STALL,
    BIND_BRIDGE_NT, BIND_BRIDGE_95, BIND_REAL_STALL, BIND_REAL_STALL_NT_HOST,
    BIND_REAL_STALL_95, BIND_ALLOC_LATE, BIND_INLINE_LATE, BIND_IAD_OVERLAP,
    BIND_IAD_REVERSED, BIND_IAD_NONE, BIND_NO_URB, BIND_ROOT_DENIED,
    BIND_PARAMETERS_DENIED, BIND_KEY_DENIED, BIND_IAD_INVALID,
    BIND_RETRY_NO_LANGUAGE, BIND_SHORT_LANGUAGE, BIND_IAD_SINGLE, BIND_NEW_LIFETIME,
    BIND_HOST_SAME, BIND_HOST_INITIAL_CASE, BIND_HOST_REMOVED, BIND_HOST_ENUM_ERROR,
    BIND_CASE_PAIR, BIND_EXACT_FIRST, BIND_TWIN_FIRST, BIND_NO_MATCH,
    BIND_HOST_EXACT_FIRST, BIND_HOST_LATE_EXACT_FIRST, BIND_HOST_LATE_TWIN_FIRST,
    BIND_HOST_NT_EXACT_FIRST, BIND_9X_LATE_TWIN, BIND_9X_REMOVED, BIND_9X_EXACT
};
enum {
    CAL_START_NONE = 1, CAL_START_CANONICAL, CAL_START_BACKUP,
    CAL_START_DAMAGED, CAL_START_RESET, CAL_START_UNREADABLE,
    CAL_START_SEALED, CAL_START_HOSTED_NT, CAL_START_TRANSIENT,
    CAL_START_95_CANONICAL, CAL_START_95_BACKUP, CAL_START_95_TWIN,
    CAL_START_95_LATE_TWIN, CAL_START_95_VANISHED, CAL_START_95_ABSENT,
    CAL_START_95_DUPLICATE, CAL_START_ODD_PATH, CAL_START_9X_DUPLICATE,
    CAL_START_LOADER_UNREAD, CAL_START_LOADER_EMPTY, CAL_START_LOADER_SHORT,
    CAL_START_LOADER_OTHER, CAL_START_LOADER_SUFFIX, CAL_START_LOADER_TYPE,
    CAL_START_LOADER_ODD, CAL_START_LOADER_LONG, CAL_START_LOADER_TRUNCATED,
    CAL_START_LOADER_HEADER, CAL_START_LOADER_OVERSIZED_RESULT
};
static PVOID surprise_on_cal_read;
static unsigned calibration_start_case, store_revision = 17;
static unsigned start_spelling_lookups;
#ifndef RDCTOUCH_NT_CONTROL
#define HOST95_CLASSES_WIDE L"System\\CurrentControlSet\\Services\\Class\\"
#define HOST95_CLASSES "System\\CurrentControlSet\\Services\\Class\\"
static BOOLEAN hosted95_second, hosted95_bad_link, hosted95_parameters_missing;
static BOOLEAN hosted95_snapshot;
static unsigned hosted95_bindings;
#endif
static BOOLEAN checking_cal_start, saw_cal_start_io, saw_first_read, change_cal_readback;
static BOOLEAN expected_affine, expected_sealed, transient_cal_read_fails, hosted_cal_start;
static BOOLEAN locked_fit_sealed;
static ULONG expected_revision, locked_revision;
static unsigned locked_fit_mode;
static void CheckStartRegistry(void);
static void CheckFirstRead(PKDPC dpc);
static unsigned binding_case, string_reads, serial_reads, calibration_reads, calibration_roots;
static void Pnp(UCHAR minor);
static BOOLEAN BindingSnapshotActive(void);
#ifndef RDCTOUCH_NT_CONTROL
static BOOLEAN Hosted95GateOpen(void);
#endif
static unsigned binding_handles, binding_values, binding_queries, binding_enumerations;
static BOOLEAN delay_select, binding_alloc_late;
static UCHAR *late_string_page;
static int BindingHost95(void)
{
    return (hosted_95 && calibration_start_case) ||
           (calibration_start_case >= CAL_START_95_CANONICAL &&
            calibration_start_case <= CAL_START_95_DUPLICATE) ||
           binding_case == 24 || binding_case == BIND_HOST_CASE ||
           binding_case == BIND_BRIDGE_95 || binding_case == BIND_REAL_STALL_95 ||
           (binding_case >= BIND_HOST_SAME && binding_case <= BIND_HOST_ENUM_ERROR) ||
           (binding_case >= BIND_HOST_EXACT_FIRST && binding_case <= BIND_HOST_LATE_TWIN_FIRST);
}
static int BindingHostNt(void)
{
    return hosted_cal_start || binding_case == BIND_HOSTED_NT || binding_case == BIND_BRIDGE_NT ||
           binding_case == BIND_REAL_STALL_NT_HOST || binding_case == BIND_PARAMETERS_DENIED ||
#ifndef RDCTOUCH_NT_CONTROL
           /* The opened-name fixtures exercise the NT query on both builds. */
           binding_case == BIND_SUBSTITUTED || binding_case == BIND_QUERY_FAILED ||
           binding_case == BIND_QUERY_CHURN ||
#endif
           binding_case == BIND_HOST_NT_EXACT_FIRST;
}
static int BindingNtkern(void)
{
    return binding_case >= BIND_9X_LATE_TWIN && binding_case <= BIND_9X_EXACT;
}
static int BindingBare(void)
{
    return calibration_start_case || binding_case == 15 || binding_case == 16 || binding_case == 21 ||
           binding_case == BIND_NO_LANGUAGE || binding_case == BIND_RETRY_NO_LANGUAGE ||
           binding_case == BIND_SHORT_LANGUAGE || binding_case == BIND_DENIED_STALL ||
           binding_case == BIND_HOST_STALL || binding_case == BIND_BRIDGE_NT ||
           binding_case == BIND_BRIDGE_95 || binding_case == BIND_REAL_STALL ||
           binding_case == BIND_REAL_STALL_NT_HOST || binding_case == BIND_REAL_STALL_95;
}
static int BindingIad(void)
{
    return binding_case == 22 || (binding_case >= BIND_IAD_OVERLAP &&
           binding_case <= BIND_IAD_NONE) || binding_case == BIND_IAD_INVALID ||
           binding_case == BIND_IAD_SINGLE;
}
static const WCHAR w4_path[] =
    L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCTOUCH";
static PCWSTR hosted_cal_path = w4_path;
static char bind_root, bind_parameters, bind_calibration, bind_key;
static PIRP sync_irp;
static PURB sync_urb;
static PVOID sync_buffer;
static struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST sync_request;
static const UCHAR sync_pattern[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
static unsigned sync_allocs;
static PIRP pending_power;
static BOOLEAN check_refusal_gate, check_refusal_buffer;
static PKEVENT refusal_gate;
static PVOID refusal_query;
static char trace[100];
static unsigned trace_len;
static BOOLEAN mouse_reports;
static BOOLEAN native_mode, bad_config, bad_mode, contact_reports, hybrid_reports, screen_reports;
static ULONG debug_level = RDCH_UNKNOWN;
static unsigned refusal_open_failures;
static unsigned refusal_writes, refusal_write_failures, refusal_query_failures, debug_lines;
static unsigned halt_logs;
static void (*on_refusal_open)(void), (*on_refusal_write)(void), (*on_debug_read)(void);
static void *level_remove_probe;
static ULONG level_remove_waits;
static UCHAR refused_start[RDCH_SN_REFUSED_VALUE_MAX];
static ULONG refused_start_bytes;
static BOOLEAN refused_start_present;
static UCHAR refusal_data[RDCH_RF_SIZE];
static int refusal_key;
static ULONG native_type = REG_DWORD, native_length = sizeof(ULONG);
static DRIVER_OBJECT driver;
static unsigned driver_refs, driver_derefs, plain_returns;
static void (*after_read_allocate)(void);
static DRIVER_EXTENSION driver_extension;
static DEVICE_OBJECT control_objects[2], anchor_object;
static unsigned anchor_creates, anchor_deletes, hid_registrations;
static unsigned anchor_creates_at_registration, device_creates_at_registration;
static PDEVICE_OBJECT devices_at_registration;
static NTSTATUS anchor_create_status, hid_register_status;
static PDEVICE_OBJECT control_device, held_control;
static WCHAR control_names[RTL_NUMBER_OF(control_objects)][32];
static unsigned device_creates, device_deletes, link_creates, link_deletes;
static BOOLEAN fail_device, fail_link, link_present, omit_class_cleanup;
static BOOLEAN test_routing;
static BOOLEAN fail_security_open, fail_security_set, security_set;
static unsigned security_opens, security_closes, access_checks, privilege_frees;
static PSECURITY_SUBJECT_CONTEXT locked_subject;
static SECURITY_DESCRIPTOR *descriptor;
static PRIVILEGE_SET privilege;
static int admin_token, system_token;
static ULONG control_characteristics, registry_scroll_step, registry_rotation;
static BOOLEAN reversed_fit;
static unsigned class_calls, completed, power_next_at_completion;
static UCHAR class_major;
static PDEVICE_OBJECT class_device;
static PIRP class_irp, last_completed;
static unsigned control_failure_logs, slots_full_logs;
static PVOID remove_fiber;
static BOOLEAN removal_started, remove_waiting, remove_done;
static void StartRemoval(void);
static void (*after_reader_halt)(void);
static void (*on_cancel)(void), (*on_config_release)(void), (*on_mode)(void);
static void (*after_unlocked)(void), (*after_lookup)(void);
static LONG lookup_outstanding;
static void (*on_allocate_read)(void), (*on_mode_wait)(void), (*on_diag_lock)(void);
static BOOLEAN check_pnp_status, skip_frame, diag_replug_waiting;
static ULONG registry_touch_enable = 1;
static void (*on_lower_start)(void), (*on_power_wait)(void);
static BOOLEAN trace_power, finish_power_on_wait, poison_on_power;
static PIRP queued_remove_power;
static PIRP next_power_irps[8];

static void PowerNext(PIRP irp)
{
    if (trace_power) {
        unsigned i;
        CHECK(power_next < sizeof(next_power_irps) / sizeof(next_power_irps[0]));
        for (i = 0; i < power_next; i++) CHECK(next_power_irps[i] != irp);
        next_power_irps[power_next] = irp;
    }
    power_next++;
}

static PVOID Pool(POOL_TYPE type, SIZE_T bytes);
static void FreePool(PVOID p);
static PIRP AllocateIrp(CCHAR stack, BOOLEAN quota);
static BOOLEAN CancelIrp(PIRP irp);
static NTSTATUS CallDriver(PDEVICE_OBJECT d, PIRP irp);
static NTSTATUS CallPower(PDEVICE_OBJECT d, PIRP irp);
static LONG Signal(PKEVENT event, KPRIORITY increment, BOOLEAN wait);
static NTSTATUS Wait(PVOID object, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                     BOOLEAN alert, PLARGE_INTEGER timeout);
static void RunDpc(void);
static void Lock(PKSPIN_LOCK lock, PKIRQL old);
static void UnlockSpin(PKSPIN_LOCK lock, KIRQL old);
static NTSTATUS CreateThreadStub(PHANDLE handle, ULONG access, POBJECT_ATTRIBUTES attrs,
    HANDLE process, PCLIENT_ID id, PKSTART_ROUTINE start, PVOID context);
static NTSTATUS QueryValue(HANDLE key, PUNICODE_STRING name, KEY_VALUE_INFORMATION_CLASS kind,
                           PVOID data, ULONG len, PULONG used);

static void Clear(PKEVENT event) { event->Header.SignalState = 0; }
static void InitEvent(PKEVENT event, EVENT_TYPE type, BOOLEAN state)
{
    RtlZeroMemory(event, sizeof(*event));
    event->Header.Type = (UCHAR)type;
    event->Header.SignalState = state;
}
static void InitDpc(PKDPC dpc, PKDEFERRED_ROUTINE routine, PVOID context)
{
    dpc->DeferredRoutine = routine;
    dpc->DeferredContext = context;
}
static BOOLEAN QueueDpc(PKDPC dpc, PVOID a, PVOID b)
{
    CHECK(a == NULL && b == NULL);
    CheckFirstRead(dpc);
    if (queued == dpc) return FALSE;
    CHECK(!queued);
    queued = dpc;
    return TRUE;
}
static BOOLEAN SetTimer(PKTIMER timer, LARGE_INTEGER due, PKDPC dpc);
static BOOLEAN CancelTimer(PKTIMER timer)
{
    if (!timer->Dpc) return FALSE;
    if (timed == timer->Dpc) timed = NULL;
    if (gesture_timed == timer->Dpc) gesture_timed = NULL;
    timer->Dpc = NULL;
    return TRUE;
}
static PDRIVER_CANCEL SetCancel(PIRP irp, PDRIVER_CANCEL next)
{
    PDRIVER_CANCEL old = irp->CancelRoutine;
    irp->CancelRoutine = next;
    return old;
}
static VOID NTAPI WorkerFiber(PVOID context)
{
    thread_start(context);
    CHECK(0);
}
static void Terminate(NTSTATUS status)
{
#ifdef RDCTOUCH_NT_CONTROL
    CHECK(status == STATUS_SUCCESS && refs == 1);
#else
    CHECK(status == STATUS_SUCCESS && refs == 0);
    CHECK(worker_end_event && worker_last_signal == worker_end_event);
    CHECK(worker_end_event->Header.SignalState);
#endif
    terminated = TRUE;
    SwitchToFiber(main_fiber);
    CHECK(0);
}
static void Reference(PVOID thread)
{
    if (thread == &driver) {
        CHECK(level <= DISPATCH_LEVEL);
        driver_refs++;
        return;
    }
#ifndef RDCTOUCH_NT_CONTROL
    CHECK(0 && "legacy worker referenced a thread object");
#endif
    CHECK(thread == worker_fiber && refs == 0);
    refs++;
}
static void Dereference(PVOID thread)
{
    if (thread == &driver) {
        driver_derefs++;
        return;
    }
#ifndef RDCTOUCH_NT_CONTROL
    CHECK(0 && "legacy Stop dereferenced a thread object");
#endif
    CHECK(thread == worker_fiber && terminated && refs == 1);
    refs--;
    DeleteFiber(worker_fiber);
    worker_fiber = NULL;
}
static NTSTATUS Property(PDEVICE_OBJECT d, DEVICE_REGISTRY_PROPERTY prop,
                         ULONG len, PVOID data, PULONG used)
{
    static const WCHAR ids[] = L"USB\\VID_1209&PID_0005\0";
#ifndef RDCTOUCH_NT_CONTROL
    if (prop == DevicePropertyDriverKeyName) {
        PCWSTR link = hosted95_bad_link ? L"Touch\\Nested\\0000" :
                      d == &second_pdo ? L"Touch\\0001" : L"Touch\\0000";
        CHECK(level == PASSIVE_LEVEL && d && hosted_95);
        CHECK(data == (WCHAR *)last_pool + sizeof(L"\\Registry\\Machine\\"
              HOST95_CLASSES_WIDE) / sizeof(WCHAR) - 1);
        ++hosted95_bindings;
        *used = ((ULONG)wcslen(link) + 1) * sizeof(WCHAR);
        CHECK(len >= *used);
        memcpy(data, link, *used);
        return STATUS_SUCCESS;
    }
#endif
    CHECK(d && prop == DevicePropertyHardwareID && len >= sizeof(ids));
    RtlCopyMemory(data, ids, sizeof(ids));
    *used = sizeof(ids);
    return STATUS_SUCCESS;
}
static void Unicode(PUNICODE_STRING s, PCWSTR text)
{
    s->Length = (USHORT)(wcslen(text) * sizeof(WCHAR));
    s->MaximumLength = s->Length + sizeof(WCHAR);
    s->Buffer = (PWSTR)text;
}

#undef KeAcquireSpinLock
#undef KeReleaseSpinLock
#undef KeGetCurrentThread
#undef KeQueryTickCount
#undef KeInitializeSpinLock
#undef KeInitializeTimer
#undef InterlockedIncrement
#undef InterlockedDecrement
#ifdef RDCTOUCH_NT_CONTROL
#include <usbbusif.h>
#endif

#undef IoCallDriver
#undef IoCompleteRequest
#undef IoSetCancelRoutine
#undef ObReferenceObject
#undef ObDereferenceObject
#define KeAcquireSpinLock Lock
#define KeReleaseSpinLock UnlockSpin
#define KeGetCurrentIrql() level
#ifdef RDCTOUCH_NT_CONTROL
#define KeGetCurrentThread() worker_fiber
#else
#define KeGetCurrentThread() (CHECK(0 && "legacy worker queried its thread object"), worker_fiber)
#endif
#define KeQueryTickCount(t) ((t)->QuadPart = ticks)
#define KeQueryTimeIncrement() tick_increment
#define KeInitializeSpinLock(lock) (*(lock) = 0)
#define KeInitializeTimer(timer) RtlZeroMemory((timer), sizeof(*(timer)))
#define KeInitializeDpc InitDpc
#define KeInitializeEvent InitEvent
#define KeClearEvent Clear
#define KeSetEvent Signal
#define KeWaitForSingleObject Wait
#define KeInsertQueueDpc QueueDpc
#define KeSetTimer SetTimer
#define KeCancelTimer CancelTimer
#define InterlockedIncrement(p) (++*(p))
#define InterlockedDecrement(p) (--*(p))
#define IoAllocateIrp AllocateIrp
#define IoFreeIrp FreePool
#define IoCancelIrp CancelIrp
static KIRQL AcquireCancelLock(void)
{
    CHECK(!cancel_lock);
    cancel_lock = level + 1;
    level = DISPATCH_LEVEL;
    return cancel_lock - 1;
}

static void ReleaseCancelLock(KIRQL old)
{
    CHECK(cancel_lock == old + 1 && level == DISPATCH_LEVEL);
    cancel_lock = 0;
    level = old;
}

#define IoReleaseCancelSpinLock ReleaseCancelLock
#define IoGetDeviceProperty Property
/* The version number that Windows 98 writes at installation. */
static BOOLEAN first_edition, millennium;
static unsigned version_queries, version_open;
static int version_key;
#define IoCallDriver CallDriver
/* A HID class model (trdcclass.c) sees its own reads complete and may send
 * again from inside the completion, as the Windows 98 SE and Me classes do.
 */
static int class_policy;
static void (*on_complete)(PIRP);
static void (*on_device_unlock)(void);
static void (*on_slot_unlock)(void);
static BOOLEAN snapshot_gate_wait, snapshot_gate_blocked;
static unsigned capture_save_failures, capture_retry_timeouts;
static BOOLEAN wrong_max_id, stall_max_feature;
static unsigned capture_open_failures, capture_query_failures, capture_clear_failures;
static unsigned capture_queries, capture_writes, speed_references;
static BOOLEAN advance_refusal_clock;
static BOOLEAN report_high_speed;
static BOOLEAN bad_device_type, bad_config_body, mixed_feature, mixed_input, many_fingers;
static void ClassReadDone(PIRP irp);
static void ClassCheckReads(void);
static void CompleteIrp(PIRP irp)
{
    last_completed = irp;
    power_next_at_completion = power_next;
    completed++;
    if (on_complete) on_complete(irp);
    if (class_policy) ClassReadDone(irp);
}
#define IoCompleteRequest(irp, bump) ((void)(bump), CompleteIrp(irp))
#define IoSetCancelRoutine SetCancel
#define PsCreateSystemThread CreateThreadStub
#define PsTerminateSystemThread Terminate
#define ObReferenceObject Reference
#define ObDereferenceObject Dereference
#define PoCallDriver CallPower
#define PoStartNextPowerIrp PowerNext
#define ExAllocatePool Pool
#undef ExFreePool
#define ExFreePool FreePool
#define RtlInitUnicodeString Unicode
#ifndef RDCTOUCH_NT_CONTROL
static BOOLEAN hosted_terminal_suite;
static char product_options;
static unsigned product_reads;
#endif
static NTSTATUS OpenConfig(PHANDLE key, ACCESS_MASK access, POBJECT_ATTRIBUTES attrs)
{
    /* Most binding fixtures exercise snapshot races after start. */
    BOOLEAN observe_start = binding_case == 6 || binding_case == BIND_ENUM_FAILED ||
                            binding_case == BIND_QUERY_CHURN;
    if (!wcscmp(attrs->ObjectName->Buffer, L"\\Registry\\Machine\\Software\\Microsoft\\Windows\\CurrentVersion")) {
        CHECK(access == KEY_QUERY_VALUE && level == PASSIVE_LEVEL);
        version_queries++;
        version_open++;
        *key = &version_key;
        return STATUS_SUCCESS;
    }
    if ((calibration_start_case || (binding_case && (observe_start || BindingSnapshotActive()))) &&
        (access == KEY_ENUMERATE_SUB_KEYS || attrs->RootDirectory == &bind_calibration)) {
        CHECK(level == PASSIVE_LEVEL);
#ifndef RDCTOUCH_NT_CONTROL
        if (hosted95_snapshot) CHECK(!Hosted95GateOpen());
#endif
        CheckStartRegistry();
        if (!wcscmp(attrs->ObjectName->Buffer, L"Calibration")) {
#ifdef RDCTOUCH_NT_CONTROL
            CHECK(attrs->RootDirectory == &bind_parameters);
#else
            CHECK(attrs->RootDirectory == ((BindingHost95() || BindingHostNt()) ? &bind_parameters : &bind_root));
#endif
            CHECK(access == KEY_ENUMERATE_SUB_KEYS);
            if (binding_case == 1) return STATUS_OBJECT_NAME_NOT_FOUND;
            if (binding_case == 7) return STATUS_ACCESS_DENIED;
            ++calibration_reads;
            start_spelling_lookups = 0;
            *key = &bind_calibration;
        } else if (attrs->RootDirectory == &bind_calibration) {
            CHECK(binding_case != 6 && access == KEY_QUERY_VALUE);
            CHECK(!wcscmp(attrs->ObjectName->Buffer, BindingBare() ? L"USB_1209_0005_I00" :
                          binding_case == 22 || binding_case == BIND_IAD_OVERLAP || binding_case == BIND_IAD_INVALID ?
                          L"USB_1209_0005_I03_SOK" : BindingIad() ? L"USB_1209_0005_I04_SOK" :
                          L"USB_1209_0005_I00_SOK"));
            if (binding_case == BIND_KEY_DENIED) return STATUS_ACCESS_DENIED;
            *key = &bind_key;
        } else if (attrs->RootDirectory == &bind_root) {
            CHECK(!wcscmp(attrs->ObjectName->Buffer, L"Parameters") && access == KEY_ENUMERATE_SUB_KEYS);
#ifndef RDCTOUCH_NT_CONTROL
            if (hosted95_parameters_missing) return STATUS_OBJECT_NAME_NOT_FOUND;
#endif
            if (binding_case == BIND_PARAMETERS_DENIED) return STATUS_ACCESS_DENIED;
            *key = &bind_parameters;
        } else {
#ifndef RDCTOUCH_NT_CONTROL
            if (BindingHostNt())
                CHECK(!wcscmp(attrs->ObjectName->Buffer, hosted_cal_path));
            else if (BindingHost95())
                CHECK(!wcscmp(attrs->ObjectName->Buffer, hosted95_bad_link ?
                    L"\\Registry\\Machine\\" HOST95_CLASSES_WIDE L"Touch\\Nested\\0000" :
                    hosted95_second ?
                    L"\\Registry\\Machine\\" HOST95_CLASSES_WIDE L"Touch\\0001" :
                    L"\\Registry\\Machine\\" HOST95_CLASSES_WIDE L"Touch\\0000"));
            else
                CHECK(!wcscmp(attrs->ObjectName->Buffer, L"\\Registry\\Machine\\Software\\RDC\\WinHid"));
#else
            CHECK(!wcscmp(attrs->ObjectName->Buffer, BindingHostNt() ? hosted_cal_path :
                          L"\\Registry\\Machine\\System\\Services\\RDCTOUCH"));
#endif
            ++calibration_roots;
            if (binding_case == BIND_ROOT_DENIED) return STATUS_ACCESS_DENIED;
            *key = &bind_root;
        }
        ++binding_handles;
        return STATUS_SUCCESS;
    }
    if (access == KEY_ENUMERATE_SUB_KEYS) return STATUS_OBJECT_NAME_NOT_FOUND;
    CHECK(access == KEY_QUERY_VALUE);
#ifndef RDCTOUCH_NT_CONTROL
    CHECK(!(attrs->Attributes & 0x200));
    if (!wcscmp(attrs->ObjectName->Buffer, L"\\Registry\\Machine\\System\\CurrentControlSet\\Control\\ProductOptions")) {

        *key = &product_options;
        return STATUS_SUCCESS;
    }
#endif
    if (!NT_SUCCESS(config_open_status)) return config_open_status;
#ifndef RDCTOUCH_NT_CONTROL
    if (hosted_95) {
        PCWSTR path = attrs->ObjectName->Buffer;
        if (!attrs->RootDirectory &&
            (!wcscmp(path, L"\\Registry\\Machine\\" HOST95_CLASSES_WIDE L"Touch\\0000") ||
             !wcscmp(path, L"\\Registry\\Machine\\" HOST95_CLASSES_WIDE L"Touch\\0001") ||
             (hosted95_bad_link && !wcscmp(path, L"\\Registry\\Machine\\"
                                          HOST95_CLASSES_WIDE L"Touch\\Nested\\0000")))) {
            unsigned index = path[wcslen(path) - 1] == L'1';
            ++settings_keys;
            *key = &software_keys[index];
            return STATUS_SUCCESS;
        }
        if (!attrs->RootDirectory &&
            !wcscmp(path, HOST95_CLASSES_WIDE L"Touch\\0000\\Parameters")) {
            ++settings_keys;
            *key = &parameter_keys[0];
            return STATUS_SUCCESS;
        }
        if (attrs->RootDirectory && hosted95_parameters_missing)
            return STATUS_OBJECT_NAME_NOT_FOUND;
    }
#endif
    if ((distinct_settings || hosted_95) && attrs->RootDirectory) {
        unsigned index = attrs->RootDirectory == &software_keys[1];
        CHECK(attrs->RootDirectory == &software_keys[index]);
        CHECK(!wcscmp(attrs->ObjectName->Buffer, L"Parameters"));
        *key = &parameter_keys[index];
        settings_keys++;
    } else *key = attrs;
    return STATUS_SUCCESS;
}

static PVOID FindSystemRoutine(PUNICODE_STRING name);
#define MmGetSystemRoutineAddress FindSystemRoutine
static NTSTATUS EnumerateBinding(HANDLE, ULONG, KEY_INFORMATION_CLASS, PVOID, ULONG, PULONG);
#define ZwEnumerateKey EnumerateBinding
static NTSTATUS QueryBinding(HANDLE, KEY_INFORMATION_CLASS, PVOID, ULONG, PULONG);
#define ZwQueryKey QueryBinding
static BOOLEAN EqualUnicode(const UNICODE_STRING *a, const UNICODE_STRING *b, BOOLEAN fold)
{
    if (a->Length != b->Length) return FALSE;
    if (fold) return !_wcsnicmp(a->Buffer, b->Buffer, a->Length / sizeof(WCHAR));
    return !memcmp(a->Buffer, b->Buffer, a->Length);
}
#define RtlEqualUnicodeString EqualUnicode
#define KeQueryInterruptTime() (ticks * (ULONGLONG)tick_increment)
#define ZwOpenKey OpenConfig
#define ZwQueryValueKey QueryValue
static NTSTATUS OpenDeviceKey(PDEVICE_OBJECT device, ULONG type, ACCESS_MASK access,
                              PHANDLE key)
{
    CHECK(level == PASSIVE_LEVEL && device != NULL && type == PLUGPLAY_REGKEY_DRIVER);
    if (capture_open_failures && (access & KEY_SET_VALUE) &&
        (access == KEY_SET_VALUE || refusal_writes >= 2)) {
        capture_open_failures--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (access == KEY_SET_VALUE) {
        *key = &refusal_key;
        return STATUS_SUCCESS;
    }
    CHECK(access & KEY_QUERY_VALUE);
    if (check_refusal_gate) CHECK(refusal_gate && !refusal_gate->Header.SignalState);
    if (on_refusal_open) on_refusal_open();
    if (refusal_open_failures) {
        refusal_open_failures--;
        return STATUS_ACCESS_DENIED;
    }
    if (distinct_settings && access == KEY_QUERY_VALUE) {
        *key = &software_keys[device == &second_pdo];
        settings_keys++;
    } else *key = &refusal_key;
    return STATUS_SUCCESS;
}

static NTSTATUS SetValue(HANDLE key, PUNICODE_STRING name, ULONG title,
                         ULONG kind, PVOID data, ULONG size)
{
    CHECK(level == PASSIVE_LEVEL && key == &refusal_key && title == 0);
    CHECK(kind == REG_BINARY);
    if (!wcscmp(name->Buffer, L"RdcHidRefusedStart")) {
        capture_writes++;
        if (!size && capture_clear_failures) {
            capture_clear_failures--;
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        if (size && capture_save_failures) {
            capture_save_failures--;
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        CHECK(size <= sizeof(refused_start));
        memcpy(refused_start, data, size);
        refused_start_bytes = size;
        refused_start_present = TRUE;
        return STATUS_SUCCESS;
    }
    CHECK(!wcscmp(name->Buffer, L"RdcHidRefusal"));
    CHECK(size == sizeof(refusal_data));
    if (advance_refusal_clock) ticks++;
    if (check_refusal_buffer) CHECK(data == refusal_query);
    if (refusal_write_failures) {
        refusal_write_failures--;
        return STATUS_ACCESS_DENIED;
    }
    if (on_refusal_write) on_refusal_write();
    memcpy(refusal_data, data, size);
    refusal_writes++;
    return STATUS_SUCCESS;
}

#define IoOpenDeviceRegistryKey OpenDeviceKey
#define ZwSetValueKey SetValue

static __inline NTSTATUS NTAPI DeleteValue(HANDLE key, PUNICODE_STRING name)
{
    CHECK(level == PASSIVE_LEVEL && key == &refusal_key);
    CHECK(!wcscmp(name->Buffer, L"RdcHidRefusedStart"));
    if (capture_clear_failures) {
        capture_clear_failures--;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    refused_start_bytes = 0;
    refused_start_present = FALSE;
    return STATUS_SUCCESS;
}
#define ZwDeleteValueKey DeleteValue
static void TestLog(const char *format, ...)
{
    char line[256];
    va_list args;
    va_start(args, format);
    _vsnprintf(line, sizeof(line) - 1, format, args);
    va_end(args);
    line[sizeof(line) - 1] = 0;
    format = line;
    debug_lines++;
    if (strstr(line, "interrupt reader halted")) halt_logs++;
    if (!strcmp(format, "rdctouch: control device creation failed\n")) control_failure_logs++;
    if (!strcmp(format, "rdctouch: control device slots full\n")) slots_full_logs++;
}
#define DbgPrint TestLog
#include "../../include/rdctctl.h"

static NTSTATUS ClassDispatch(PDEVICE_OBJECT d, PIRP irp, UCHAR major)
{
    CHECK(d == class_device && irp == class_irp);
    CHECK(major == class_major && IoGetCurrentIrpStackLocation(irp)->MajorFunction == major);
    CHECK(irp->IoStatus.Status == STATUS_PENDING && irp->IoStatus.Information == 123);
    class_calls++;
    return STATUS_PENDING;
}

static NTSTATUS NTAPI ClassCreate(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_CREATE);
}
static NTSTATUS NTAPI ClassClose(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_CLOSE);
}
static NTSTATUS NTAPI ClassCleanup(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_CLEANUP);
}
static NTSTATUS NTAPI ClassControl(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_DEVICE_CONTROL);
}

static NTSTATUS NTAPI ClassRead(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_READ);
}
static NTSTATUS NTAPI ClassWrite(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_WRITE);
}
static NTSTATUS NTAPI ClassPnp(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_PNP);
}
static NTSTATUS NTAPI ClassPower(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_POWER);
}
static NTSTATUS NTAPI ClassInternal(PDEVICE_OBJECT d, PIRP irp)
{
    return ClassDispatch(d, irp, IRP_MJ_INTERNAL_DEVICE_CONTROL);
}

static NTSTATUS RegisterHid(PHID_MINIDRIVER_REGISTRATION reg)
{
    PDRIVER_OBJECT drv = reg->DriverObject;
    CHECK(drv == &driver);
    hid_registrations++;
    anchor_creates_at_registration = anchor_creates;
    device_creates_at_registration = device_creates;
    devices_at_registration = drv->DeviceObject;
    if (!NT_SUCCESS(hid_register_status)) return hid_register_status;
    drv->MajorFunction[IRP_MJ_CREATE] = ClassCreate;
    drv->MajorFunction[IRP_MJ_CLOSE] = ClassClose;
    if (!omit_class_cleanup) drv->MajorFunction[IRP_MJ_CLEANUP] = ClassCleanup;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = ClassControl;
    if (test_routing) {
        drv->MajorFunction[IRP_MJ_READ] = ClassRead;
        drv->MajorFunction[IRP_MJ_WRITE] = ClassWrite;
        drv->MajorFunction[IRP_MJ_PNP] = ClassPnp;
        drv->MajorFunction[IRP_MJ_POWER] = ClassPower;
        drv->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = ClassInternal;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI TestCreateDevice(PDRIVER_OBJECT drv, ULONG bytes, PUNICODE_STRING name,
    DEVICE_TYPE type, ULONG characteristics, BOOLEAN exclusive, PDEVICE_OBJECT *device)
{
    PDEVICE_OBJECT d;
    CHECK(level == PASSIVE_LEVEL && drv == &driver && !exclusive);
    if (!name) {
        anchor_creates++;
        CHECK(!bytes && type == FILE_DEVICE_UNKNOWN &&
              characteristics == FILE_DEVICE_SECURE_OPEN);
        if (!NT_SUCCESS(anchor_create_status)) return anchor_create_status;
        anchor_object.DeviceType = type;
        anchor_object.Flags = DO_DEVICE_INITIALIZING;
        anchor_object.NextDevice = drv->DeviceObject;
        *device = drv->DeviceObject = &anchor_object;
        return STATUS_SUCCESS;
    }
    CHECK(!wcsncmp(name->Buffer, L"\\Device\\RdcTouch", 16));
    CHECK(name->Length < sizeof(control_names[0]));
    if (held_control && !wcscmp(name->Buffer, control_names[held_control - control_objects]))
        return STATUS_OBJECT_NAME_COLLISION;
    CHECK(type == RDCTCTL_TYPE && !control_device);
    (void)bytes;
    control_characteristics = characteristics;
    d = &control_objects[device_creates++ % 2];
    if (fail_device) return STATUS_INSUFFICIENT_RESOURCES;
    if (d == held_control) d = &control_objects[1 - (d - control_objects)];
    wcscpy(control_names[d - control_objects], name->Buffer);
    security_set = FALSE;
    d->DeviceType = type;
    d->Flags = DO_DEVICE_INITIALIZING;
    d->NextDevice = drv->DeviceObject;
    *device = control_device = drv->DeviceObject = d;
    return STATUS_SUCCESS;
}

VOID NTAPI TestDeleteDevice(PDEVICE_OBJECT device)
{
    PDEVICE_OBJECT *link = &driver.DeviceObject;
    CHECK(level == PASSIVE_LEVEL);
    while (*link && *link != device) link = &(*link)->NextDevice;
    CHECK(*link == device);
    *link = device->NextDevice;
    if (device == &anchor_object) {
        anchor_deletes++;
        return;
    }
    CHECK(control_device == device && !link_present);
    control_device = NULL;
    device_deletes++;
}

NTSTATUS NTAPI TestCreateLink(PUNICODE_STRING link, PUNICODE_STRING name)
{
    CHECK(level == PASSIVE_LEVEL && control_device && !link_present);
    CHECK(wcscmp(link->Buffer, L"\\DosDevices\\RdcTouch") == 0);
    CHECK(!wcscmp(name->Buffer, control_names[control_device - control_objects]));
    link_creates++;
    if (fail_link) return STATUS_OBJECT_NAME_COLLISION;
    link_present = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI TestDeleteLink(PUNICODE_STRING link)
{
    CHECK(level == PASSIVE_LEVEL && control_device && link_present);
    CHECK(wcscmp(link->Buffer, L"\\DosDevices\\RdcTouch") == 0);
    link_present = FALSE;
    link_deletes++;
    return STATUS_SUCCESS;
}

static BOOLEAN FixedSid(PSID sid, UCHAR authority, UCHAR count, ULONG first, ULONG second)
{
    const SID *id = sid;
    static const UCHAR zeros[5] = {0};
    return id && id->Revision == SID_REVISION && id->SubAuthorityCount == count &&
           !memcmp(id->IdentifierAuthority.Value, zeros, sizeof(zeros)) &&
           id->IdentifierAuthority.Value[5] == authority &&
           id->SubAuthority[0] == first && (count == 1 || id->SubAuthority[1] == second);
}

static NTSTATUS CreateSecurity(PSECURITY_DESCRIPTOR sd, ULONG revision)
{
    CHECK(revision == SECURITY_DESCRIPTOR_REVISION);
    descriptor = sd;
    memset(descriptor, 0, sizeof(*descriptor));
    descriptor->Revision = (UCHAR)revision;
    return STATUS_SUCCESS;
}

static NTSTATUS CreateAcl(PACL acl, ULONG bytes, ULONG revision)
{
    CHECK(revision == ACL_REVISION && bytes >= sizeof(*acl));
    memset(acl, 0, bytes);
    acl->AclRevision = (UCHAR)revision;
    acl->AclSize = (USHORT)bytes;
    return STATUS_SUCCESS;
}

static NTSTATUS AddAce(PACL acl, ULONG revision, ACCESS_MASK mask, PSID sid)
{
    UCHAR *end = (UCHAR *)acl + sizeof(*acl);
    ACCESS_ALLOWED_ACE *ace;
    ULONG i, sid_bytes, ace_bytes;
    CHECK(revision == ACL_REVISION && ((SID *)sid)->SubAuthorityCount <= 2);
    sid_bytes = FIELD_OFFSET(SID, SubAuthority) + ((SID *)sid)->SubAuthorityCount * sizeof(ULONG);
    ace_bytes = FIELD_OFFSET(ACCESS_ALLOWED_ACE, SidStart) + sid_bytes;
    for (i = 0; i < acl->AceCount; i++) end += ((ACE_HEADER *)end)->AceSize;
    CHECK(end + ace_bytes <= (UCHAR *)acl + acl->AclSize);
    ace = (ACCESS_ALLOWED_ACE *)end;
    ace->Header.AceType = ACCESS_ALLOWED_ACE_TYPE;
    ace->Header.AceSize = (USHORT)ace_bytes;
    ace->Mask = mask;
    memcpy(&ace->SidStart, sid, sid_bytes);
    acl->AceCount++;
    return STATUS_SUCCESS;
}

static NTSTATUS SetOwner(PSECURITY_DESCRIPTOR sd, PSID owner, BOOLEAN defaulted)
{
    CHECK(sd == descriptor && !defaulted);
    descriptor->Owner = owner;
    return STATUS_SUCCESS;
}

static NTSTATUS SetGroup(PSECURITY_DESCRIPTOR sd, PSID group, BOOLEAN defaulted)
{
    CHECK(sd == descriptor && !defaulted);
    descriptor->Group = group;
    return STATUS_SUCCESS;
}

static NTSTATUS SetDacl(PSECURITY_DESCRIPTOR sd, BOOLEAN present, PACL acl, BOOLEAN defaulted)
{
    CHECK(sd == descriptor && present && !defaulted);
    descriptor->Control |= SE_DACL_PRESENT;
    descriptor->Dacl = acl;
    return STATUS_SUCCESS;
}

static NTSTATUS OpenControlObject(PVOID object, ULONG attrs, PACCESS_STATE state, ACCESS_MASK access,
                                  POBJECT_TYPE type, KPROCESSOR_MODE mode, PHANDLE handle)
{
    CHECK(level == PASSIVE_LEVEL && object == control_device &&
          (control_device->Flags & DO_DEVICE_INITIALIZING));
    CHECK(attrs == OBJ_KERNEL_HANDLE && !state && access == WRITE_DAC && !type && mode == KernelMode);
    if (fail_security_open) return STATUS_ACCESS_DENIED;
    security_opens++;
    *handle = &security_opens;
    return STATUS_SUCCESS;
}

static NTSTATUS SetSecurity(HANDLE handle, SECURITY_INFORMATION info, PSECURITY_DESCRIPTOR sd)
{
    CHECK(level == PASSIVE_LEVEL && handle == &security_opens && info == DACL_SECURITY_INFORMATION);
    CHECK(security_opens == security_closes + 1 && sd == descriptor && !link_present);
    if (fail_security_set) return STATUS_ACCESS_DENIED;
    security_set = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS CloseHandle(HANDLE handle)
{
    ULONG_PTR number = (ULONG_PTR)handle;
    if (handle == &version_key) {
        CHECK(version_open);
        --version_open;
        return STATUS_SUCCESS;
    }
    if (handle == &bind_root || handle == &bind_parameters ||
        handle == &bind_calibration || handle == &bind_key) {
        CheckStartRegistry();
        CHECK(binding_handles && level == PASSIVE_LEVEL);
        --binding_handles;
    }
    if (number && number <= starts) {
        CHECK(number == starts && worker_closes + 1 == starts);
        worker_closes++;
        return STATUS_SUCCESS;
    }
    if (handle == &software_keys[0] || handle == &software_keys[1] ||
        handle == &parameter_keys[0] || handle == &parameter_keys[1])
        settings_closes++;
    if (handle == &security_opens) {
        CHECK(security_opens == security_closes + 1 && !link_present);
        security_closes++;
    }
    return STATUS_SUCCESS;
}

static VOID MapGenericMask(PACCESS_MASK mask, PGENERIC_MAPPING mapping)
{
    CHECK(mapping->GenericRead == FILE_GENERIC_READ && mapping->GenericWrite == FILE_GENERIC_WRITE &&
          mapping->GenericExecute == FILE_GENERIC_EXECUTE && mapping->GenericAll == FILE_ALL_ACCESS);
    if (*mask & GENERIC_READ) *mask |= mapping->GenericRead;
    if (*mask & GENERIC_WRITE) *mask |= mapping->GenericWrite;
    if (*mask & GENERIC_EXECUTE) *mask |= mapping->GenericExecute;
    if (*mask & GENERIC_ALL) *mask |= mapping->GenericAll;
    *mask &= ~(GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL);
}

static VOID LockSubject(PSECURITY_SUBJECT_CONTEXT subject)
{
    CHECK(!locked_subject);
    locked_subject = subject;
}

static VOID UnlockSubject(PSECURITY_SUBJECT_CONTEXT subject)
{
    CHECK(locked_subject == subject);
    locked_subject = NULL;
}

static BOOLEAN CheckAccess(PSECURITY_DESCRIPTOR sd, PSECURITY_SUBJECT_CONTEXT subject, BOOLEAN locked,
                           ACCESS_MASK desired, ACCESS_MASK previous, PPRIVILEGE_SET *privileges,
                           PGENERIC_MAPPING mapping, KPROCESSOR_MODE mode, PACCESS_MASK granted,
                           PNTSTATUS status)
{
    ACCESS_MASK mask = subject->PrimaryToken ? FILE_ALL_ACCESS : FILE_GENERIC_READ;
    CHECK(sd == descriptor && subject == locked_subject && locked && !previous && mode == UserMode);
    CHECK(!(desired & (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL)));
    CHECK(mapping->GenericAll == FILE_ALL_ACCESS);
    access_checks++;
    *privileges = &privilege;
    *granted = (desired & MAXIMUM_ALLOWED) ? mask : (desired & mask);
    *status = (desired & ~(mask | MAXIMUM_ALLOWED)) ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;
    return NT_SUCCESS(*status);
}

static VOID FreePrivileges(PPRIVILEGE_SET privileges)
{
    CHECK(privileges == &privilege && !locked_subject);
    privilege_frees++;
}

#define RtlCreateSecurityDescriptor CreateSecurity
#define RtlCreateAcl CreateAcl
#define RtlAddAccessAllowedAce AddAce
#define RtlSetOwnerSecurityDescriptor SetOwner
#define RtlSetGroupSecurityDescriptor SetGroup
#define RtlSetDaclSecurityDescriptor SetDacl
#define ObOpenObjectByPointer OpenControlObject
#define ZwSetSecurityObject SetSecurity
#define ZwClose CloseHandle
#define RtlMapGenericMask MapGenericMask
#define SeLockSubjectContext LockSubject
#define SeUnlockSubjectContext UnlockSubject
#define SeAccessCheck CheckAccess
#define SeFreePrivileges FreePrivileges
#define HidRegisterMinidriver RegisterHid
#define IoCreateDevice TestCreateDevice
#define IoDeleteDevice TestDeleteDevice
#define IoCreateSymbolicLink TestCreateLink
#define IoDeleteSymbolicLink TestDeleteLink
static KAFFINITY ActiveProcessors(void);
static void SetAffinity(KAFFINITY mask);
static void RevertAffinity(void);
#define KeQueryActiveProcessors ActiveProcessors
#define KeSetSystemAffinityThread SetAffinity
#define KeRevertToUserAffinityThread RevertAffinity
static void RegisterPlain(PIRP irp, PIO_COMPLETION_ROUTINE routine, PVOID context,
                          BOOLEAN success, BOOLEAN error, BOOLEAN cancel)
{
    plain_completions++;
    IoSetCompletionRoutine(irp, routine, context, success, error, cancel);
}

#undef IoSetCompletionRoutine
#define IoSetCompletionRoutine RegisterPlain
#ifndef RDCTOUCH_SOURCE
#define RDCTOUCH_SOURCE "../rdctouch.c"
#endif
#ifdef RDCTOUCH_NT_CONTROL
static KUSER_SHARED_DATA test_shared;
static ULONG request_session;
static BOOLEAN pause_status_sample, status_gate_waiters, change_status_console;
static unsigned status_gate_waits;
static NTSTATUS request_session_status;
static NTSTATUS TestRequestSession(PIRP irp, PULONG session)
{
    CHECK(irp && level == PASSIVE_LEVEL);
    *session = request_session;
    return request_session_status;
}
#undef SharedUserData
#define SharedUserData (&test_shared)
#define IoGetRequestorSessionId TestRequestSession
#endif
#include "twcore.h"
static BOOLEAN reject_fit;
static int TestSetFit(struct tw_engine *engine, const struct rdch_cal_record *record)
{
    return reject_fit ? 0 : tw_cal_set_fit(engine, record);
}
#define tw_cal_set_fit TestSetFit
#ifndef RDCTOUCH_NT_CONTROL
static void TestCopyMemory(void *target, const void *source, size_t bytes);
#undef RtlCopyMemory
#define RtlCopyMemory TestCopyMemory
#endif
#include RDCTOUCH_SOURCE
#include "twheel.h"
#undef tw_cal_set_fit
#undef IoSetCompletionRoutine

static DEVX *extension_pages;
#define extension (*extension_pages)

#ifndef RDCTOUCH_NT_CONTROL
static DEVX *hosted95_other;

/* RDCHID.VXD's HID_Screen_Touch (record 0040): what is asked, and the answer
   a case sets for a report. */
static BOOLEAN s95_present, s95_refuses_open;
static unsigned long s95_answer = HID_SCREEN_OK;
static unsigned s95_queries, s95_opens, s95_closes, s95_reports, s95_releases;
static ULONG s95_last_id, s95_open_id;
static struct hid_screen_call s95_last;

int RdcScreen95Present(void)
{
    CHECK(level == PASSIVE_LEVEL);
    s95_queries++;
    return s95_present;
}

unsigned long RdcScreen95Call(struct hid_screen_call *request)
{
    CHECK(s95_present && request->size == sizeof(*request) && request->version == HID_SCREEN_ABI);
    if (request->op == HID_SCREEN_OPEN) {
        if (s95_refuses_open) return HID_SCREEN_REFUSED;
        CHECK(!s95_open_id);
        s95_opens++;
        request->source = s95_open_id = ++s95_last_id;
        return HID_SCREEN_OK;
    }
    CHECK(s95_open_id && request->source == s95_open_id);
    if (request->op == HID_SCREEN_RELEASE) {
        s95_releases++;
        return HID_SCREEN_OK;
    }
    if (request->op == HID_SCREEN_CLOSE) {
        s95_closes++;
        s95_open_id = 0;
        return HID_SCREEN_OK;
    }
    CHECK(request->op == HID_SCREEN_REPORT);
    s95_reports++;
    s95_last = *request;
    return s95_answer;
}

static BOOLEAN Hosted95GateOpen(void)
{
    return !!g_ControlGate.Header.SignalState;
}

static void TestCopyMemory(void *target, const void *source, size_t bytes)
{
    if (extension_pages && (target == extension.Hosted95Root || target == extension.Hosted95Path))
        CHECK(extension.Lock && level == DISPATCH_LEVEL);
    if (hosted95_other && (target == hosted95_other->Hosted95Root ||
                           target == hosted95_other->Hosted95Path))
        CHECK(hosted95_other->Lock && level == DISPATCH_LEVEL);
    memcpy(target, source, bytes);
}
#endif

static BOOLEAN SetTimer(PKTIMER timer, LARGE_INTEGER due, PKDPC dpc)
{
    CHECK(due.QuadPart < 0 && !timer->Dpc);
    timer->Dpc = dpc;
    if (timer != &extension.Timer) {
        CheckFirstRead(dpc);
        CHECK(due.QuadPart >= -1000000 && !timed);
        retry_tick = ticks + (ULONG)((-due.QuadPart + tick_increment - 1) / tick_increment);
        timed = dpc;
    } else {
        CHECK(due.QuadPart == -(LONGLONG)tick_increment && !gesture_timed);
        gesture_timed = dpc;
    }
    return FALSE;
}

static void ProtectExtension(void)
{
    ULONG old;
    CHECK(!poisoned);
    CHECK(VirtualProtect(extension_pages, sizeof(extension), PAGE_NOACCESS, &old));
    poisoned = TRUE;
}

static void RestoreExtension(void)
{
    ULONG old;
    CHECK(poisoned);
    CHECK(VirtualProtect(extension_pages, sizeof(extension), PAGE_READWRITE, &old));
    poisoned = FALSE;
}
/* Check both forms of access without letting the fixture fault escape. */
static BOOLEAN ExtensionInaccessible(BOOLEAN write)
{
    volatile UCHAR *byte = (volatile UCHAR *)&extension;
    __try {
        if (write) *byte = 0;
        else if (*byte) return FALSE;
    } __except (GetExceptionCode() == STATUS_ACCESS_VIOLATION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        return TRUE;
    }
    return FALSE;
}

static DEVX *save_power_clear;
static DEVICE_OBJECT fdo, lower;
static HID_DEVICE_EXTENSION hid;
static void Record(char code)
{
    CHECK(trace_len + 1 < sizeof(trace));
    trace[trace_len++] = code;
    trace[trace_len] = 0;
}

static KAFFINITY affinity, visited;
static BOOLEAN test_affinity;

static KAFFINITY ActiveProcessors(void)
{
    if (test_affinity) {
        CHECK(level == PASSIVE_LEVEL && !extension.Outstanding && !extension.PowerBelow);
        CHECK(!extension.Lock && extension.Removed && joins == 1);
        CHECK(extension.Idle.Header.SignalState && extension.PowerClear.Header.SignalState);
        Record('Q');
    }
    return 0x85;
}

static void SetAffinity(KAFFINITY mask)
{
    if (test_affinity) {
        CHECK(level == PASSIVE_LEVEL && mask && !(mask & (mask - 1)));
        CHECK(!(visited & mask) && !affinity);
        visited |= mask;
        affinity = mask;
        Record(mask == 1 ? '0' : mask == 4 ? '2' : mask == 128 ? '7' : '?');
    }
}

static void RevertAffinity(void)
{
    if (test_affinity) {
        CHECK(level == PASSIVE_LEVEL && affinity);
        affinity = 0;
        Record('R');
    }
}

static PVOID Pool(POOL_TYPE type, SIZE_T bytes)
{
    PVOID p;
    CHECK(type == NonPagedPool);
    if (fail_pool_request == sync_requests + 1 && bytes == fail_pool_size) {
        if (!skip_pool_matches) {
            fail_pool_request = 0;
            return NULL;
        }
        skip_pool_matches--;
    }
    if (binding_alloc_late && bytes == sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST)) {
        binding_alloc_late = FALSE;
        ticks += 5000000UL / tick_increment;
    }
    p = last_pool = malloc(bytes);
    CHECK(p != NULL);
    memset(p, 0xa5, bytes);
    allocs++;
    return p;
}

static void FreePool(PVOID p)
{
    CHECK(p != NULL && allocs != 0);
    if (p == sync_irp || p == sync_buffer || p == sync_urb) CHECK(sync_completed);
    allocs--;
    free(p);
}

typedef struct {
    IRP irp;
    IO_STACK_LOCATION stack[2];
} TEST_IRP;

static PIRP InitIrp(TEST_IRP *packet, BOOLEAN dispatched)
{
    RtlZeroMemory(packet, sizeof(*packet));
    packet->irp.CurrentLocation = dispatched ? 2 : 3;
    packet->irp.Tail.Overlay.CurrentStackLocation = &packet->stack[dispatched ? 1 : 2];
    return &packet->irp;
}

static PIRP AllocateIrp(CCHAR stack, BOOLEAN quota)
{
    BOOLEAN fail = level == DISPATCH_LEVEL && fail_read_alloc;
    CHECK(stack == 2 && !quota);
    if (level == DISPATCH_LEVEL && on_allocate_read) {
        if (extension.Lock) {
            after_read_allocate = on_allocate_read;
            on_allocate_read = NULL;
        } else on_allocate_read();
    }
    if (fail) return NULL;
    if (level == PASSIVE_LEVEL && fail_irp_request == sync_requests + 1) {
        fail_irp_request = 0;
        return NULL;
    }
    return InitIrp(Pool(NonPagedPool, sizeof(TEST_IRP)), FALSE);
}

typedef struct {
    PDEVICE_OBJECT device;
    PIO_COMPLETION_ROUTINE routine;
    PVOID context;
} TEST_COMPLETION;

static NTSTATUS NTAPI CompleteExtended(PDEVICE_OBJECT d, PIRP irp, PVOID context)
{
    TEST_COMPLETION *completion = context;
    NTSTATUS status = completion->routine(d, irp, completion->context);
    CHECK(completion_refs && completion->device == &fdo);
    completion_refs--;
    free(completion);
    return status;
}

static NTSTATUS NTAPI RegisterExtended(PDEVICE_OBJECT device, PIRP irp,
    PIO_COMPLETION_ROUTINE routine, PVOID context, BOOLEAN success, BOOLEAN error, BOOLEAN cancel)
{
    TEST_COMPLETION *completion;
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    CHECK(device == &fdo && success && error && cancel && level <= DISPATCH_LEVEL);
    if (routine == ReadDone) completion_reads++;
    if (routine == PowerDone) completion_power++;
    if (routine == SyncDone || routine == SubmitDone) {
        if (sp->MajorFunction != IRP_MJ_PNP) completion_sync_usb++;
        else if (sp->MinorFunction == IRP_MN_START_DEVICE) completion_sync_pnp++;
    }
    if (completion_fails || (routine == fail_completion &&
        (!fail_usb_completion || sp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL))) {
        fail_completion = NULL;
        failed_registrations++;
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    completion = malloc(sizeof(*completion));
    CHECK(completion);
    completion->device = device;
    completion->routine = routine;
    completion->context = context;
    completion_refs++;
    {
        PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
        sp->CompletionRoutine = CompleteExtended;
        sp->Context = completion;
        sp->Control = (success ? SL_INVOKE_ON_SUCCESS : 0) |
            (error ? SL_INVOKE_ON_ERROR : 0) | (cancel ? SL_INVOKE_ON_CANCEL : 0);
    }
    return STATUS_SUCCESS;
}

#ifdef RDCTOUCH_NT_CONTROL
static RDC_SESSION_CALLBACK session_callback;
static unsigned session_unregistrations, session_registrations;
static BOOLEAN pause_session_registration;
static BOOLEAN missing_session_export, fail_session_registration;
static BOOLEAN callback_held, unload_finished;
static PVOID callback_fiber, unload_fiber;

static NTSTATUS NTAPI RegisterSession(ULONG Class, RDC_SESSION_CALLBACK Callback,
                                      PVOID Request, ULONG Size, PVOID Registration)
{
    const RDC_SESSION_NOTIFICATION *n = Request;

    CHECK(!Class && Size == sizeof(*n) && n->Size == Size && !n->Flags &&
          n->IoObject == &driver && n->EventMask == 0x0c && !n->Context);
    if (fail_session_registration) return STATUS_UNSUCCESSFUL;
    ++session_registrations;
    if (pause_session_registration) {
        pause_session_registration = FALSE;
        SwitchToFiber(main_fiber);
    }
    session_callback = Callback;
    *(PVOID *)Registration = &driver;
    return STATUS_SUCCESS;
}

static VOID NTAPI UnregisterSession(PVOID Registration)
{
    CHECK(Registration == &driver);
    session_callback = NULL;
    ++session_unregistrations;
    if (callback_held) SwitchToFiber(main_fiber);
    CHECK(!callback_held);
}

static NTSTATUS NTAPI QuerySession(ULONG Class, PVOID Session, PVOID Buffer, ULONG Size)
{
    RDC_SESSION_INFORMATION *info = Buffer;
    CHECK(!Class && Session == &test_shared && Size == sizeof(*info));
    CHECK(!g_ConsoleLock);
    if (callback_held) SwitchToFiber(main_fiber);
    CHECK(!g_ConsoleLock);
    info->SessionId = test_shared.ActiveConsoleId;
    info->LocalSession = TRUE;
    return STATUS_SUCCESS;
}
#endif

static PVOID FindSystemRoutine(PUNICODE_STRING name)
{
#ifdef RDCTOUCH_NT_CONTROL
    if (!wcscmp(name->Buffer, L"IoRegisterContainerNotification")) return (PVOID)RegisterSession;
    if (!wcscmp(name->Buffer, L"IoUnregisterContainerNotification")) return (PVOID)UnregisterSession;
    if (!wcscmp(name->Buffer, L"IoGetContainerInformation")) return missing_session_export ? NULL : (PVOID)QuerySession;
#endif
    CHECK(level == PASSIVE_LEVEL && !wcscmp(name->Buffer, L"IoSetCompletionRoutineEx"));
    completion_lookups++;
    return completion_available ? (PVOID)RegisterExtended : NULL;
}

static void CompleteLower(PDEVICE_OBJECT d, PIRP irp, NTSTATUS status)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    irp->IoStatus.Status = status;
    irp->PendingReturned = (sp->Control & SL_PENDING_RETURNED) != 0;
    if (sp->CompletionRoutine) {
        PIO_STACK_LOCATION current = IoGetCurrentIrpStackLocation(irp);
        PIO_COMPLETION_ROUTINE routine = sp->CompletionRoutine;
        if (routine != CompleteExtended) plain_returns++;
        if (routine(d, irp, sp->Context) != STATUS_MORE_PROCESSING_REQUIRED)
            irp->PendingReturned = (current->Control & SL_PENDING_RETURNED) != 0;
    }
}

static BOOLEAN CancelIrp(PIRP irp)
{
    if (irp == sync_irp && !sync_completed) {
        CHECK(!sync_cancelled && allocs == sync_allocs);
        sync_cancelled = TRUE;
        return FALSE;
    }
    if (irp->CancelRoutine) {
        PDRIVER_CANCEL cancel = SetCancel(irp, NULL);
        KIRQL old = AcquireCancelLock();
        irp->CancelIrql = old;
        irp->Cancel = TRUE;
        cancel(&fdo, irp);
        CHECK(level == old);
        return TRUE;
    }
    CHECK(irp == interrupt_irp);
    extension.RdUrb.UrbHeader.Status = cancel_usb;
    interrupt_irp = NULL;
    cancellations++;
    if (on_cancel) on_cancel();
    CompleteLower(&lower, irp, cancel_status);
    return TRUE;
}

/* Four byte endpoint and a nine byte numbered input including its ID.
 * Mode and selective reporting have separate Feature reports.
 */
static const UCHAR report_descriptor[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 1, 0x85, 1,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x15, 0, 0x26, 0xFF, 0, 0x75, 8, 0x95, 2, 0x81, 2,
    0x95, 0, 0x81, 1, 0x75, 0, 0x95, 6, 0x81, 1, 0x75, 8, 0x81, 1,
    0x05, 0x0D, 0x09, 0x52, 0x85, 2, 0x95, 1, 0xB1, 2,
    0x09, 0x57, 0x85, 3, 0xB1, 2,
    0x09, 0x55, 0x85, 5, 0xB1, 2, 0xC0
};
static const UCHAR contact_descriptor[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 1, 0x85, 1,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x15, 0, 0x26, 0xFF, 0, 0x75, 8, 0x95, 2, 0x81, 2,
    0x05, 0x0D, 0x09, 0x42, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2,
    0x75, 7, 0x81, 1, 0x75, 8, 0x81, 1, 0x75, 8, 0x95, 4, 0x81, 1,
    0xC0
};
static const UCHAR hybrid_descriptor[] = {
    0x05, 0x0D, 0x09, 0x05, 0xA1, 1, 0x85, 1,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x15, 0, 0x26, 0xFF, 0, 0x75, 8, 0x95, 2, 0x81, 2,
    0x05, 0x0D, 0x09, 0x42, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2,
    0x75, 7, 0x81, 1, 0x09, 0x54, 0x25, 2, 0x75, 8, 0x81, 2, 0x95, 4, 0x81, 1,
    0xC0,
    0x05, 0x0D, 0x09, 0x02, 0xA1, 1, 0x85, 2,
    0x09, 0x32, 0x09, 0x42, 0x09, 0x44, 0x09, 0x45,
    0x15, 0, 0x25, 1, 0x75, 1, 0x95, 4, 0x81, 2,
    0x95, 1, 0x75, 4, 0x81, 1, 0x05, 1, 0x09, 0x30, 0x09, 0x31,
    0x25, 127, 0x75, 8, 0x95, 2, 0x81, 2, 0xC0,
    0x05, 1, 0x09, 6, 0xA1, 1, 0x85, 4,
    0x05, 7, 0x19, 0, 0x29, 127, 0x75, 8, 0x95, 1, 0x81, 0, 0xC0
};
static BOOLEAN hybrid_pen_reports, digitizer_pen, same_length_keyboard;
static const UCHAR pen_contact_count[] = {
    0x05, 0x0D, 0x09, 0x54, 0x25, 3, 0x95, 1, 0x81, 2
};
static const UCHAR mouse_descriptor[] = {
    0x05, 1, 0x09, 2, 0xA1, 1, 0x85, 3,
    0x05, 9, 0x09, 1, 0x15, 0, 0x25, 1, 0x75, 8, 0x95, 1, 0x81, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x09, 0x38,
    0x15, 0x81, 0x25, 127, 0x95, 3, 0x81, 6, 0xC0,
    0x05, 1, 0x09, 2, 0xA1, 1, 0x85, 5,
    0x05, 9, 0x09, 1, 0x15, 0, 0x25, 1, 0x75, 8, 0x95, 1, 0x81, 2,
    0x05, 1, 0x09, 0x30, 0x09, 0x31, 0x26, 255, 0, 0x95, 2, 0x81, 2,
    0x09, 0x38, 0x15, 0x81, 0x25, 127, 0x95, 1, 0x81, 6, 0xC0,
    /* The mode feature that makes these the device's mouse mode (record 0030, section 6). */
    0x05, 0x0D, 0x09, 0x0E, 0xA1, 1, 0x85, 2,
    0x09, 0x52, 0x15, 0, 0x25, 10, 0x75, 8, 0x95, 1, 0xB1, 2, 0xC0
};
static const UCHAR config_descriptor[] = {
    9, 2, 34, 0, 1, 1, 0, 0x80, 1,
    9, 4, 0, 0, 1, 3, 0, 0, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(report_descriptor), 0,
    7, 5, 0x81, 3, 4, 0, 1
};
static const UCHAR physical_config_descriptor[] = {
    9, 2, 37, 0, 1, 1, 0, 0x80, 1,
    9, 4, 0, 0, 1, 3, 0, 0, 0,
    12, 0x21, 0x11, 1, 0, 2, 0x22, sizeof(report_descriptor), 0, 0x23, 3, 0,
    7, 5, 0x81, 3, 4, 0, 1
};
static const UCHAR two_pipe_descriptor[] = {
    9, 2, 41, 0, 1, 1, 0, 0x80, 1,
    9, 4, 0, 0, 2, 3, 0, 0, 0,
    9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(report_descriptor), 0,
    7, 5, 0x02, 3, 8, 0, 1,
    7, 5, 0x81, 3, 4, 0, 1
};
static const UCHAR device_descriptor[] = {
    18, 1, 0, 2, 0, 0, 0, 8, 9, 0x12, 5, 0, 0, 1, 1, 2, 3, 1
};
static const UCHAR string_descriptor[] = {6, 3, 'O', 0, 'K', 0};
static const UCHAR languages[] = {8, 3, 0, 0, 0x11, 4, 9, 4};

static const UCHAR first_languages[] = {8, 3, 0, 0, 0x11, 4, 7, 4};
static const UCHAR no_languages[] = {4, 3, 0, 0};
static const UCHAR short_languages[] = {2, 3};

static BOOLEAN long_capture_report, one_bit_count, split_config_value, short_large_descriptor;

static void Descriptor(PURB urb)
{
    struct _URB_CONTROL_DESCRIPTOR_REQUEST *req = &urb->UrbControlDescriptorRequest;
    const UCHAR *data;
    ULONG bytes;
    const UCHAR *report = hybrid_reports ? hybrid_descriptor :
        contact_reports ? contact_descriptor : report_descriptor;
    ULONG report_bytes = hybrid_reports ? sizeof(hybrid_descriptor) :
        contact_reports ? sizeof(contact_descriptor) : sizeof(report_descriptor);
    ULONG pen_end = sizeof(hybrid_descriptor) - 22; /* Before the pen End Collection. */
    if (digitizer_pen) {
        /* Reuse just the pen application from the composite descriptor. */
        report = hybrid_descriptor + 54;
        report_bytes = pen_end + 1 - (ULONG)(report - hybrid_descriptor);
        CHECK(report[1] == 0x0D && report[3] == 2);
    }
    switch (req->DescriptorType) {
    case USB_DEVICE_DESCRIPTOR_TYPE:
        data = device_descriptor;
        bytes = sizeof(device_descriptor);
        break;
    case USB_CONFIGURATION_DESCRIPTOR_TYPE:
        data = physical_descriptor ? physical_config_descriptor :
            two_pipes ? two_pipe_descriptor : config_descriptor;
        bytes = data[2];
        break;
    case HID_REPORT_DESCRIPTOR_TYPE:
        data = report;
        bytes = report_bytes;
        break;
    case USB_STRING_DESCRIPTOR_TYPE:
        CHECK(req->Index ? req->Index == (binding_case ? 3 : 2) && req->LanguageId ==
                           (binding_case == BIND_FIRST_LANGUAGE ? 0x0411 : 0x0409) :
                           req->LanguageId == 0);
        data = req->Index ? string_descriptor : languages;
        bytes = req->Index ? sizeof(string_descriptor) : sizeof(languages);
        ++string_reads;
        if (req->Index) ++serial_reads;
        if (!req->Index && binding_case == BIND_FIRST_LANGUAGE) data = first_languages;
        if (!req->Index && (binding_case == BIND_NO_LANGUAGE ||
                            binding_case == BIND_RETRY_NO_LANGUAGE)) {
            if (binding_case == BIND_RETRY_NO_LANGUAGE && string_reads == 1) {
                urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
                req->TransferBufferLength = 0;
                return;
            }
            CHECK(req->TransferBufferLength ==
                  (string_reads == 1 ? 255U : string_reads == 2 ? 2U : sizeof(no_languages)));
            data = no_languages;
            bytes = sizeof(no_languages);
        }
        if (!req->Index && binding_case == BIND_SHORT_LANGUAGE) {
            data = short_languages;
            bytes = sizeof(short_languages);
        }
        if (req->Index && binding_case == BIND_URB_ERROR)
            urb->UrbHeader.Status = USBD_STATUS_DEV_NOT_RESPONDING;
        if (req->Index && binding_case == BIND_CANCELLED_URB)
            urb->UrbHeader.Status = 0x00010000L;
        if (req->Index && binding_case == BIND_PENDING_URB)
            urb->UrbHeader.Status = USBD_STATUS_PENDING;
        if (binding_case == BIND_URB_SHORT && req->Index) {
            urb->UrbHeader.Status = USBD_STATUS_DEV_NOT_RESPONDING;
            req->TransferBufferLength = 0;
            return;
        }
        if (binding_case == 20 || binding_case == 25 || binding_case == 26) {
            if (string_reads == 2) {
                urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
                req->TransferBufferLength = 0;
                return;
            }
            if (string_reads == 3) {
                CHECK(req->TransferBufferLength == 2);
                if (binding_case == 20) {
                    urb->UrbHeader.Status = USBD_STATUS_DEV_NOT_RESPONDING;
                    req->TransferBufferLength = 0;
                    return;
                }
                ticks += (3000000UL + tick_increment - 1) / tick_increment;
            }
            if (string_reads == 4) {
                CHECK(req->TransferBufferLength == sizeof(string_descriptor));
                if (binding_case == 26) {
                    urb->UrbHeader.Status = USBD_STATUS_DEV_NOT_RESPONDING;
                    req->TransferBufferLength = 0;
                    return;
                }
                /* Each request succeeds within 500 ms, but the pair does not. */
                ticks += (2100000UL + tick_increment - 1) / tick_increment;
            }
        }
        if (binding_case >= 10 && binding_case <= 17) {
            unsigned attempt = string_reads;
            CHECK(req->TransferBufferLength == (attempt == 2 ? 2 :
                  attempt == 3 ? sizeof(languages) : 255));
            if (binding_case == 10 + attempt && attempt <= 4) {
                urb->UrbHeader.Status = USBD_STATUS_DEV_NOT_RESPONDING;
                req->TransferBufferLength = 0;
                return;
            }
            if (attempt == 1) {
                urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
                req->TransferBufferLength = 0;
                return;
            }
            if ((binding_case == 15 && attempt == 2) ||
                (binding_case == 16 && attempt == 3)) {
                ((UCHAR *)req->TransferBuffer)[0] = 3;
                ((UCHAR *)req->TransferBuffer)[1] = 3;
                req->TransferBufferLength = 2;
                return;
            }
            if (binding_case == 17 && attempt == 4)
                ticks += (5000000UL + tick_increment - 1) / tick_increment;
        }
        break;
    default:
        CHECK(0);
        return;
    }
    if (mixed_feature) report_bytes += 11;
    if (many_fingers) report_bytes = 8 + 12 * 31 + 1;
    if (stall_max_feature) report_bytes = 8 + 31 + 18 + 1 + (one_bit_count ? 2 : 0);
    if (short_large_descriptor) report_bytes = 5000;
    if (bytes > req->TransferBufferLength) bytes = req->TransferBufferLength;
    RtlCopyMemory(req->TransferBuffer, data, bytes);
    if (bad_device_type && req->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE)
        ((UCHAR *)req->TransferBuffer)[1] = 2;
    if (mixed_feature && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        static const UCHAR vendor[] = {0x06,0,0xFF,0x09,1,0x75,8,0x95,1,0xB1,2};
        UCHAR *out = req->TransferBuffer;
        CHECK(out[bytes - 1] == 0xC0 && report_bytes <= req->TransferBufferLength);
        memcpy(out + bytes - 1, vendor, sizeof(vendor));
        bytes = report_bytes;
        out[bytes - 1] = 0xC0;
    }
    if (mixed_input && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE)
        ((UCHAR *)req->TransferBuffer)[bytes - 14] = 1;
    if ((many_fingers || stall_max_feature) && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        static const UCHAR finger[] = {
            0x05,0x0D,0x09,0x22,0xA1,2,0x09,0x42,0x15,0,0x25,1,
            0x75,8,0x95,1,0x81,2,0x05,1,0x09,0x30,0x09,0x31,
            0x25,127,0x95,2,0x81,2,0xC0
        };
        UCHAR *out = req->TransferBuffer;
        unsigned i;
        CHECK(sizeof(finger) == 31 && report_bytes == req->TransferBufferLength);
        memcpy(out, contact_descriptor, 8);
        for (i = 0; i < (many_fingers ? 12U : 1U); i++)
            memcpy(out + 8 + i * sizeof(finger), finger, sizeof(finger));
        if (stall_max_feature) {
            static const UCHAR counts[] = {
                0x05,0x0D,0x09,0x54,0x25,5,0x95,1,0x81,2,
                0x85,5,0x09,0x55,0x25,5,0xB1,2
            };
            UCHAR *count = out + 8 + sizeof(finger);
            if (one_bit_count) {
                memcpy(count, counts, 6);
                count[5] = 1;
                count[6] = 0x75;
                count[7] = 1;
                count += 2;
                memcpy(count + 6, counts + 6, sizeof(counts) - 6);
            } else memcpy(count, counts, sizeof(counts));
        }
        bytes = report_bytes;
        out[bytes - 1] = 0xC0;
    }
    if (digitizer_pen && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE)
        ((UCHAR *)req->TransferBuffer)[3] = 1; /* Digitizer application. */
    if (same_length_keyboard && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        UCHAR *out = req->TransferBuffer;
        CHECK(hybrid_reports && out[bytes - 4] == 1);
        out[bytes - 4] = 8; /* Eight keyboard bytes plus report ID, like the touch report. */
    }
    if (hybrid_pen_reports && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        UCHAR *out = req->TransferBuffer;
        CHECK(hybrid_reports && out[pen_end] == 0xC0 &&
              bytes + sizeof(pen_contact_count) <= req->TransferBufferLength);
        memmove(out + pen_end + sizeof(pen_contact_count), out + pen_end, bytes - pen_end);
        memcpy(out + pen_end, pen_contact_count, sizeof(pen_contact_count));
        bytes += sizeof(pen_contact_count);
    }
    if (mouse_reports && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        ULONG extra = req->TransferBufferLength - bytes;
        if (extra > sizeof(mouse_descriptor)) extra = sizeof(mouse_descriptor);
        RtlCopyMemory((UCHAR *)req->TransferBuffer + bytes, mouse_descriptor, extra);
        bytes += extra;
    }
    if (long_capture_report && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        UCHAR *out = req->TransferBuffer;
        CHECK(contact_reports && bytes == sizeof(contact_descriptor));
        CHECK(out[bytes - 5] == 0x95 && out[bytes - 4] == 4);
        out[bytes - 4] += 128; /* Extend the final constant padding field. */
    }
    if (req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE && screen_reports && bytes > 3)
        ((UCHAR *)req->TransferBuffer)[3] = 4; /* Touch Screen usage */
    if (req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE) {
        if (bad_config) ((PUSB_CONFIGURATION_DESCRIPTOR)req->TransferBuffer)->bNumInterfaces = 2;
        if (bytes > 25) {
            ULONG length = report_bytes + (mouse_reports ? sizeof(mouse_descriptor) : 0) +
                (hybrid_pen_reports ? sizeof(pen_contact_count) : 0);
            UCHAR *out = req->TransferBuffer;
            out[25] = (UCHAR)length;
            out[26] = (UCHAR)(length >> 8);
            if (bad_config_body) out[9] = 1;
            if (split_config_value) out[5] = 2;
        }
    }
    if (short_large_descriptor && req->DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
        CHECK(req->TransferBufferLength == 5000);
        memset((UCHAR *)req->TransferBuffer + bytes, 0, 4500 - bytes);
        bytes = 4500;
    }
    if (req->DescriptorType == USB_CONFIGURATION_DESCRIPTOR_TYPE && BindingIad()) {
        static const UCHAR iad[] = {8, 11, 3, 2, 3, 0, 0, 0, 8, 11, 4, 2, 3, 0, 0, 0};
        unsigned extra = binding_case == BIND_IAD_NONE || binding_case == 22 ||
                         binding_case == BIND_IAD_SINGLE ? 8 : sizeof(iad);
        UCHAR *out = req->TransferBuffer;
        out[2] += extra;
        if (bytes > 9) {
            CHECK(req->TransferBufferLength == bytes + extra);
            memmove(out + 9 + extra, out + 9, bytes - 9);
            memcpy(out + 9, iad, extra);
            if (binding_case == BIND_IAD_REVERSED) {
                out[11] = 4;
                out[19] = 3;
            }
            if (binding_case == BIND_IAD_NONE) out[11] = 6;
            if (binding_case == BIND_IAD_SINGLE) {
                out[11] = 4;
                out[12] = 1;
            }
            if (binding_case == BIND_IAD_INVALID) out[19] = 255;
            out[9 + extra + 2] = 4;
            bytes += extra;
        }
    }
    if (req->DescriptorType == USB_DEVICE_DESCRIPTOR_TYPE && (!binding_case || binding_case == 21))
        ((PUSB_DEVICE_DESCRIPTOR)req->TransferBuffer)->iSerialNumber = 0;
    req->TransferBufferLength = bytes;
}

static NTSTATUS HoldSync(PIRP irp, PURB urb)
{
    CHECK(!sync_irp);
    sync_irp = irp;
    sync_urb = urb;
    sync_allocs = allocs;
    IoGetNextIrpStackLocation(irp)->Control |= SL_PENDING_RETURNED;
    return STATUS_PENDING;
}

static unsigned fail_request;
static USHORT failed_function, failed_value;
static UCHAR failed_command;
static USBD_STATUS failed_usb;
static USBD_STATUS fail_usb;

#ifdef RDCTOUCH_NT_CONTROL
static BOOLEAN USB_BUSIFFN HighSpeed(PVOID context)
{
    CHECK(context == &speed_references && speed_references == 1);
    return TRUE;
}

static void NTAPI SpeedDereference(PVOID context)
{
    CHECK(context == &speed_references && speed_references == 1);
    speed_references--;
}
#endif

static NTSTATUS CallDriver(PDEVICE_OBJECT d, PIRP irp)
{
    PIO_STACK_LOCATION sp = IoGetNextIrpStackLocation(irp);
    lower_calls++;
#ifdef RDCTOUCH_NT_CONTROL
    if (sp->MajorFunction == IRP_MJ_PNP && sp->MinorFunction == IRP_MN_QUERY_INTERFACE) {
        USB_BUS_INTERFACE_USBDI_V1 *bus =
            (USB_BUS_INTERFACE_USBDI_V1 *)sp->Parameters.QueryInterface.Interface;
        NTSTATUS st = STATUS_NOT_SUPPORTED;
        static const GUID usbdi = {0xb1a96a13, 0x3de0, 0x4574,
            {0x9b, 0x01, 0xc0, 0x8f, 0xea, 0xb3, 0x18, 0xd6}};
        CHECK(!memcmp(sp->Parameters.QueryInterface.InterfaceType, &usbdi, sizeof(usbdi)) &&
              sp->Parameters.QueryInterface.Version == 1 &&
              sp->Parameters.QueryInterface.Size == sizeof(*bus));
        if (report_high_speed) {
            bus->Size = sizeof(*bus);
            bus->Version = 1;
            bus->BusContext = &speed_references;
            bus->InterfaceDereference = SpeedDereference;
            bus->IsDeviceHighSpeed = HighSpeed;
            speed_references++;
            st = STATUS_SUCCESS;
        }
        CompleteLower(d, irp, st);
        return st;
    }
#endif
    if (sp->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL) {
        PURB urb = sp->Parameters.Others.Argument1;
        if (check_urb_copy && urb->UrbHeader.Function != URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER)
            CHECK(urb == last_pool && urb != extension.Sel);
        urb->UrbHeader.Status = USBD_STATUS_SUCCESS;
        if (urb->UrbHeader.Function != URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER &&
            ++sync_requests == fail_request) {
            failed_function = urb->UrbHeader.Function;
            if (failed_function == URB_FUNCTION_CLASS_INTERFACE) {
                failed_command = urb->UrbControlVendorClassRequest.Request;
                failed_value = urb->UrbControlVendorClassRequest.Value;
            }
            urb->UrbHeader.Status = failed_usb = fail_usb;
            CompleteLower(d, irp, STATUS_SUCCESS);
            return STATUS_SUCCESS;
        }
        if (disconnect_function && disconnect_function == urb->UrbHeader.Function) {
            if (on_sync_disconnect) on_sync_disconnect();
            urb->UrbHeader.Status = disconnect_usb;
            CompleteLower(d, irp, disconnect_nt);
            return disconnect_nt;
        }
        switch (urb->UrbHeader.Function) {
        case URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE:
        case URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE:
            if (check_descriptor_buffer) {
                PVOID data = urb->UrbControlDescriptorRequest.TransferBuffer;
                CHECK(data == extension.Cd || data == extension.Rd ||
                      ((ULONG_PTR)data >= (ULONG_PTR)&extension &&
                       (ULONG_PTR)data < (ULONG_PTR)(&extension + 1)));
            }
            Descriptor(urb);
            if (urb->UrbControlDescriptorRequest.DescriptorType == HID_REPORT_DESCRIPTOR_TYPE) {
                if (binding_case == BIND_NO_POOL) {
                    fail_pool_size = 255;
                    fail_pool_request = sync_requests + 1;
                }
                if (binding_case == BIND_ALLOC_LATE) binding_alloc_late = TRUE;
                if (binding_case == BIND_NO_URB) {
                    fail_pool_size = sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST);
                    fail_pool_request = sync_requests + 1;
                }
                if (binding_case == BIND_NO_IRP) fail_irp_request = sync_requests + 1;
            }
            if (urb->UrbControlDescriptorRequest.DescriptorType == USB_STRING_DESCRIPTOR_TYPE &&
                urb->UrbControlDescriptorRequest.Index) {
                NTSTATUS status = STATUS_SUCCESS;
                if (binding_case == BIND_LATE_STRING) return HoldSync(irp, urb);
                if (binding_case == BIND_REMOVED_STALL) status = STATUS_NO_SUCH_DEVICE;
                if (binding_case == BIND_DELETED_STALL) status = STATUS_DELETE_PENDING;
                if (binding_case == BIND_CANCELLED_IRP) status = STATUS_CANCELLED;
                if (binding_case == BIND_DENIED_STALL) status = STATUS_ACCESS_DENIED;
                if (binding_case == BIND_HOST_STALL) status = STATUS_IO_DEVICE_ERROR;
                /* A real STALL and UC_ERR_IO reach the same whole-device host pair. */
                if (binding_case >= BIND_BRIDGE_NT && binding_case <= BIND_REAL_STALL_95)
                    status = STATUS_UNSUCCESSFUL;
                if (binding_case == BIND_INLINE_LATE) {
                    ULONG old;
                    ticks += 5000000UL / tick_increment;
                    if (late_string_page)
                        CHECK(VirtualProtect(late_string_page, 255, PAGE_NOACCESS, &old));
                }
                if (status != STATUS_SUCCESS) {
                    urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
                    CompleteLower(d, irp, status);
                    return status;
                }
            }
            break;
        case URB_FUNCTION_SELECT_CONFIGURATION:
            CHECK(level == PASSIVE_LEVEL);
            if (urb->UrbSelectConfiguration.ConfigurationDescriptor) {
                PUSBD_INTERFACE_INFORMATION info = &urb->UrbSelectConfiguration.Interface;
                unsigned count = two_pipes ? 2 : 1;
                unsigned i;
                CHECK(urb->UrbHeader.Length == GET_SELECT_CONFIGURATION_REQUEST_SIZE(1, count));
                CHECK(urb->UrbSelectConfiguration.ConfigurationDescriptor->bConfigurationValue ==
                      (split_config_value ? 2 : config_descriptor[5]));
                CHECK(info->Length == GET_USBD_INTERFACE_SIZE(count) && info->NumberOfPipes == count);
                CHECK(FIELD_OFFSET(struct _URB_SELECT_CONFIGURATION, Interface) +
                      info->Length == urb->UrbHeader.Length);
                CHECK(info->InterfaceNumber == (BindingIad() ? 4 : config_descriptor[11]) && !info->AlternateSetting);
                CHECK(!info->InterfaceHandle && !urb->UrbSelectConfiguration.ConfigurationHandle);
                for (i = 0; i < count; i++) {
                    PUSBD_PIPE_INFORMATION pipe = &info->Pipes[i];
                    CHECK(!pipe->PipeHandle && !pipe->PipeFlags && !pipe->MaximumPacketSize &&
                          !pipe->EndpointAddress && !pipe->Interval && !pipe->PipeType);
                    if (check_page_limit) CHECK(pipe->MaximumTransferSize == 4096);
                    pipe->PipeHandle = i == count - 1 ? (PVOID)&interrupt_irp : (PVOID)&selects;
                    pipe->PipeType = UsbdPipeTypeInterrupt;
                    pipe->MaximumPacketSize = i == count - 1 ? 4 : 8;
                    pipe->EndpointAddress = i == count - 1 ? 0x81 : 0x02;
                }
                selects++;
                urb->UrbSelectConfiguration.ConfigurationHandle = &selects;
                info->InterfaceHandle = &sync_requests;
                if (delay_select) return HoldSync(irp, urb);
            } else {
                deselects++;
                if (trace_power) Record('X');
                if (on_config_release) on_config_release();
                if (trace_power) Record('x');
            }
            break;
        case URB_FUNCTION_CLASS_INTERFACE: {
            struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *req = &urb->UrbControlVendorClassRequest;
            CHECK(level == PASSIVE_LEVEL);
            if (delay_sync) {
                CHECK(!sync_irp && req->TransferBufferLength == 9);
                sync_buffer = req->TransferBuffer;
                sync_request = *req;
                memcpy(sync_buffer, sync_pattern, sizeof(sync_pattern));
                return HoldSync(irp, urb);
            }
            if (req->Request == 0x09 && req->Value == 0x0302) {
                if (short_feature) {
                    CHECK(req->TransferBufferLength == 2);
                    req->TransferBufferLength--;
                }
                Record('M');
                if (on_mode) on_mode();
                if (bad_mode) urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
            }
            else if (req->Request == 0x09 && req->Value == 0x0303) Record('S');
            else if (req->Request == 0x0A && req->Value == 0) Record('I');
            else if (req->Request == 0x01 && req->Value == 0x0305) {
                CHECK(req->TransferBufferLength == (mixed_feature ? 3U : 2U));
                if (mixed_feature) ((UCHAR *)req->TransferBuffer)[2] = 0xA7;
                if (stall_max_feature) urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
                ((UCHAR *)req->TransferBuffer)[0] = wrong_max_id ? 6 : 5;
                ((UCHAR *)req->TransferBuffer)[1] = 2;
            }
            else {
                CHECK(req->Request == 0x01 && req->Value == 0x0101);
                CHECK(req->TransferBufferLength == 9);
                RtlZeroMemory(req->TransferBuffer, 9);
                *(UCHAR *)req->TransferBuffer = 1;
            }
            break;
        }
        case URB_FUNCTION_RESET_PIPE:
            CHECK(level == PASSIVE_LEVEL && !interrupt_irp);
            Record('R');
            if (on_reset) on_reset();
            if (bad_reset) urb->UrbHeader.Status = USBD_STATUS_STALL_PID;
            break;
        case URB_FUNCTION_BULK_OR_INTERRUPT_TRANSFER:
            CHECK(level == DISPATCH_LEVEL && !interrupt_irp);
            CHECK(urb->UrbBulkOrInterruptTransfer.TransferBufferLength ==
                  (long_capture_report ? 140U : 12U));
            CHECK(urb->UrbBulkOrInterruptTransfer.PipeHandle == &interrupt_irp);
            Record('P');
            interrupt_irp = irp;
            return STATUS_PENDING;
        default:
            CHECK(0);
        }
    }
    if (sp->MajorFunction == IRP_MJ_PNP && sp->MinorFunction == IRP_MN_START_DEVICE &&
        !NT_SUCCESS(lower_start_status)) {
        CompleteLower(d, irp, lower_start_status);
        return lower_start_status;
    }
    if (check_pnp_status && sp->MajorFunction == IRP_MJ_PNP &&
        (sp->MinorFunction == IRP_MN_STOP_DEVICE || sp->MinorFunction == IRP_MN_SURPRISE_REMOVAL ||
         sp->MinorFunction == IRP_MN_REMOVE_DEVICE))
        CHECK(irp->IoStatus.Status == STATUS_SUCCESS);
    if (trace_power && sp->MajorFunction == IRP_MJ_PNP) {
        switch (sp->MinorFunction) {
        case IRP_MN_START_DEVICE:
            Record('B');
            if (on_lower_start) on_lower_start();
            if (!NT_SUCCESS(lower_start_status)) {
                CompleteLower(d, irp, lower_start_status);
                return lower_start_status;
            }
            break;
        case IRP_MN_STOP_DEVICE: Record('T'); break;
        case IRP_MN_SURPRISE_REMOVAL: Record('V'); break;
        case IRP_MN_REMOVE_DEVICE: Record('U'); break;
        }
    }
    CompleteLower(d, irp, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

static void FinishPower(void)
{
    PIRP irp = pending_power;
    CHECK(irp);
    pending_power = NULL;
    level = DISPATCH_LEVEL;
    CompleteLower(&lower, irp, power_status);
    CHECK(level == DISPATCH_LEVEL);
    level = PASSIVE_LEVEL;
}

static NTSTATUS CallPower(PDEVICE_OBJECT d, PIRP irp)
{
    DEVICE_POWER_STATE state = IoGetNextIrpStackLocation(irp)->Parameters.Power.State.DeviceState;
    power_calls++;
    if (on_power_call) on_power_call();
    CHECK(!interrupt_irp);
    Record(trace_power ? (state == PowerDeviceD0 ? '0' : '3') : 'D');
    if (irp == queued_remove_power) {
        CHECK(irp->CurrentLocation == 2 &&
              (IoGetCurrentIrpStackLocation(irp)->Control & SL_PENDING_RETURNED));
        CHECK(!IoGetNextIrpStackLocation(irp)->CompletionRoutine);
    }
    if (poison_on_power) {
        CHECK(!IoGetNextIrpStackLocation(irp)->CompletionRoutine);
        ProtectExtension();
    }
    if (defer_power || irp == defer_gate_power) {
        CHECK(!pending_power);
        pending_power = irp;
        IoGetNextIrpStackLocation(irp)->Control |= SL_PENDING_RETURNED;
        return STATUS_PENDING;
    }
    CompleteLower(d, irp, power_status);
    return power_status;
}

static LONG Signal(PKEVENT event, KPRIORITY increment, BOOLEAN wait)
{
    LONG old = event->Header.SignalState;
    CHECK(!increment && !wait);
    event->Header.SignalState = 1;
#ifndef RDCTOUCH_NT_CONTROL
    if (worker_fiber)
        worker_last_signal = event;
#endif
    if (event == &extension.PowerClear)
        CHECK(extension.Lock && !extension.PowerBelow);
    if (event == &extension.Idle) {
        CHECK(!extension.Lock && !extension.Outstanding && extension.Stopping);
        last_release_raised = level == DISPATCH_LEVEL;
        if (suspend_read_done && level == PASSIVE_LEVEL) {
            read_done_suspended = TRUE;
            SwitchToFiber(main_fiber);
        }
        if (poison_idle) ProtectExtension();
    }
    return old;
}

static void Lock(PKSPIN_LOCK lock, PKIRQL old)
{
    if (remove_fiber && !removal_started && level == PASSIVE_LEVEL &&
        lock == &extension.Lock) StartRemoval();
    if (lock == &g_DiagLock && on_diag_lock) {
        if (g_SlotLock) diag_replug_waiting = TRUE;
        else on_diag_lock();
    }
    if (lock == &g_SlotLock) CHECK(!g_DiagLock);
    if (checking_cal_start && saw_cal_start_io && lock == &extension.Lock)
        CHECK(extension.FitRevision == locked_revision &&
              extension.Eng.fit_mode == locked_fit_mode &&
              extension.FitSealVerified == locked_fit_sealed);
    CHECK(!poisoned && !*lock);
    *old = level;
    level = DISPATCH_LEVEL;
    *lock = *old + 1;
}

/* Drain lets the lock go without leaving DISPATCH_LEVEL, and goes back to where
   it came from with the last release. */
static KIRQL stayed_from;
static PKSPIN_LOCK stayed;

static void UnlockSpin(PKSPIN_LOCK lock, KIRQL old)
{
    CHECK(!poisoned && *lock && level == DISPATCH_LEVEL);
    if (*lock != (KSPIN_LOCK)old + 1) {
        if (old == DISPATCH_LEVEL) {
            CHECK(!stayed && lock == &extension.Lock && extension.Draining);
            stayed_from = (KIRQL)(*lock - 1);
            stayed = lock;
        } else {
            CHECK(stayed == lock && old == stayed_from && !extension.Draining);
            stayed = NULL;
        }
    }
    if (checking_cal_start && saw_cal_start_io && lock == &extension.Lock) {
        locked_revision = extension.FitRevision;
        locked_fit_mode = extension.Eng.fit_mode;
        locked_fit_sealed = extension.FitSealVerified;
        if (locked_revision || locked_fit_mode || locked_fit_sealed) {
            CHECK(locked_revision == expected_revision &&
                  locked_fit_mode == (expected_affine ? 2 : 0) &&
                  locked_fit_sealed == expected_sealed);
        }
    }
    *lock = 0;
    level = old;
    if (on_device_unlock && lock == &extension.Lock) on_device_unlock();
    if (on_slot_unlock && lock == &g_SlotLock) on_slot_unlock();
    if (class_policy && lock == &extension.Lock) ClassCheckReads();
#ifdef RDCTOUCH_NT_CONTROL
    if (change_status_console && lock == &g_SlotLock && !g_ControlGate.Header.SignalState) {
        change_status_console = FALSE;
        ++test_shared.ActiveConsoleId;
    }
    if (pause_status_sample && lock == &g_SlotLock && !g_ControlGate.Header.SignalState) {
        pause_status_sample = FALSE;
        SwitchToFiber(main_fiber);
    }
#endif
#ifndef RDCTOUCH_NT_CONTROL
    if (finish_worker_before_wait && lock == &extension.Lock &&
        extension.Stopping && extension.Work.Header.SignalState) {
        /* Run the woken worker as soon as Stop releases the lock. */
        finish_worker_before_wait = FALSE;
        CHECK(worker_fiber && !terminated && !extension.WorkerEnded.Header.SignalState);
        SwitchToFiber(worker_fiber);
        CHECK(terminated && extension.WorkerEnded.Header.SignalState);
    }
#endif
    if (lock == &extension.Lock && after_read_allocate) {
        void (*resume)(void) = after_read_allocate;
        after_read_allocate = NULL;
        level = PASSIVE_LEVEL;
        resume();
        level = old;
    }
    if ((lock == &extension.Lock || lock == &g_SlotLock) &&
        after_unlocked && extension.Stopping && !g_SlotLock && !extension.Lock) {
        void (*check_slots)(void) = after_unlocked;
        after_unlocked = NULL;
        check_slots();
    }
    if (lock == &g_SlotLock && after_lookup && extension.Outstanding == lookup_outstanding + 1) {
        void (*halt)(void) = after_lookup;
        after_lookup = NULL;
        halt();
    }
    if (lock == &g_SlotLock && diag_replug_waiting) {
        diag_replug_waiting = FALSE;
        on_diag_lock();
    }
    if (lock == &extension.Lock && after_reader_halt && extension.ReadHalted) {
        void (*resume)(void) = after_reader_halt;
        after_reader_halt = NULL;
        /* Run the competing power completion and HID dispatch on a second CPU. */
        level = PASSIVE_LEVEL;
        resume();
        level = old;
    }
    if (lock == &extension.Lock && save_power_clear && !extension.PowerBelow) {
        CHECK(extension.PowerClear.Header.SignalState && !extension.Outstanding);
        *save_power_clear = extension;
        ProtectExtension();
    }
}

static void RunDpc(void)
{
    PKDPC dpc = queued ? queued : timed ? timed : gesture_timed;
    DEVX *x;
    CHECK(dpc && level == PASSIVE_LEVEL);
    x = dpc->DeferredContext;
    if (queued) queued = NULL;
    else if (timed) {
        if (ticks < retry_tick) ticks = retry_tick;
        timed = NULL;
        x->RetryTimer.Dpc = NULL;
    } else {
        gesture_timed = NULL;
        x->Timer.Dpc = NULL;
        ticks++;
    }
    level = DISPATCH_LEVEL;
    dpc->DeferredRoutine(dpc, dpc->DeferredContext, NULL, NULL);
    CHECK(level == DISPATCH_LEVEL);
    level = PASSIVE_LEVEL;
}

static NTSTATUS Wait(PVOID object, KWAIT_REASON reason, KPROCESSOR_MODE mode,
                     BOOLEAN alert, PLARGE_INTEGER timeout)
{
    PKEVENT event = object;
    CHECK(reason == Executive && mode == KernelMode && !alert && level == PASSIVE_LEVEL);
    if (object == worker_fiber) {
#ifndef RDCTOUCH_NT_CONTROL
        CHECK(0 && "legacy Stop waited on a thread object");
#endif
        CHECK(!timeout && refs == 1);
        if (!terminated) SwitchToFiber(worker_fiber);
        CHECK(terminated);
        joins++;
        return STATUS_SUCCESS;
    }
#ifndef RDCTOUCH_NT_CONTROL
    if (worker_pause_due) {
        CHECK(((DEVX *)thread_context)->Worker);
        CHECK(timeout && timeout->QuadPart == -100000);
        CHECK(event != worker_end_event && event->Header.Type == NotificationEvent);
        CHECK(!event->Header.SignalState);
        worker_pause_due = FALSE;
        return STATUS_TIMEOUT;
    }
    if (worker_fiber && event == worker_end_event) {
        CHECK(((DEVX *)thread_context)->Stopping);
        CHECK(!timeout && event->Header.Type == NotificationEvent);
        CHECK(!!event->Header.SignalState == !!terminated);
        if (!terminated) SwitchToFiber(worker_fiber);
        CHECK(terminated && event->Header.SignalState);
        DeleteFiber(worker_fiber);
        worker_fiber = NULL;
        worker_pause_due = TRUE;
        joins++;
        return STATUS_SUCCESS;
    }
#endif
#ifndef RDCTOUCH_NT_CONTROL
    if (level_remove_probe && event == &((DEVX *)level_remove_probe)->LevelReadIdle) {
        /* A removal that arrives while a level read holds the device must wait for it. */
        CHECK(!event->Header.SignalState);
        level_remove_waits++;
        /* The reader finishes while the removal waits and releases its gate. */
        g_DebugLevelGate.Header.SignalState = 1;
        event->Header.SignalState = 1;
        return STATUS_SUCCESS;
    }
#endif
    if (!event->Header.SignalState) {
        DEVX *active = thread_context;
        if (snapshot_gate_wait && event == &g_ControlGate) {
            snapshot_gate_blocked = TRUE;
            SwitchToFiber(main_fiber);
        } else
#ifdef RDCTOUCH_NT_CONTROL
        if (status_gate_waiters && event == &g_ControlGate) {
            ++status_gate_waits;
            SwitchToFiber(main_fiber);
        } else
#endif
        if (active && event == &active->Work) {
            SwitchToFiber(main_fiber);
            if (timeout && !event->Header.SignalState) {
                CHECK(timeout->QuadPart < 0);
                ticks += (ULONG)((-timeout->QuadPart + tick_increment - 1) / tick_increment);
                capture_retry_timeouts++;
                return STATUS_TIMEOUT;
            }
        }
        else if (active && event == &active->WorkerReady) SwitchToFiber(worker_fiber);
        else if (active && event == &active->Submitted && on_submission_wait) on_submission_wait();
        else if (active && active != &extension && event == &active->Idle) RunDpc();
        else if (timeout) {
            if (timeout->QuadPart == -750000 && on_mode_wait) on_mode_wait();
            if (sync_irp && !sync_completed) {
                CHECK(!sync_cancelled && timeout->QuadPart ==
                      (delay_sync ? -20000000 : delay_select ? -30000000 : -5000000));
                ticks += (ULONG)((-timeout->QuadPart + tick_increment - 1) / tick_increment);
            }
            return STATUS_TIMEOUT;
        } else if (sync_irp && sync_cancelled && !sync_completed) {
            CHECK(allocs == sync_allocs);
            if (delay_sync) {
                struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST *req = &sync_urb->UrbControlVendorClassRequest;
                CHECK(req->TransferBuffer == sync_buffer);
                CHECK(!memcmp(req, &sync_request, sizeof(sync_request)));
                CHECK(!memcmp(sync_buffer, sync_pattern, sizeof(sync_pattern)));
                memset(sync_buffer, 0x69, sizeof(sync_pattern));
            }
            if (delay_select) {
                CHECK(sync_urb->UrbSelectConfiguration.ConfigurationDescriptor != NULL);
                CHECK(sync_urb->UrbSelectConfiguration.ConfigurationHandle == &selects);
                delay_select = FALSE;
            }
            sync_completed = TRUE;
            CompleteLower(&lower, sync_irp, STATUS_SUCCESS);
        } else if (reload_fiber && event->Header.Type == SynchronizationEvent) {
            reload_waiting = TRUE;
            SwitchToFiber(main_fiber);
        }
        else if (event == &extension.Idle && remove_fiber) {
            CHECK(!remove_waiting);
            remove_waiting = TRUE;
            SwitchToFiber(main_fiber);
        } else {
            if (event == &extension.Idle && (queued || timed || gesture_timed)) RunDpc();
            if (event == &extension.Idle && !event->Header.SignalState && on_idle_wait) on_idle_wait();
            if (!event->Header.SignalState && finish_power_on_wait) {
                CHECK(!timeout && pending_power && extension.Stopping);
                if (trace_power) Record('W');
                if (on_power_wait) on_power_wait();
                defer_power = finish_power_on_wait = FALSE;
                FinishPower();
            }
        }
    }
    CHECK(event->Header.SignalState);
    if (event->Header.Type == SynchronizationEvent) {
        Clear(event);
        if (check_refusal_gate && !refusal_gate) refusal_gate = event;
    }
    return STATUS_SUCCESS;
}

static NTSTATUS CreateThreadStub(PHANDLE handle, ULONG access, POBJECT_ATTRIBUTES attrs,
    HANDLE process, PCLIENT_ID id, PKSTART_ROUTINE start, PVOID context)
{
    CHECK(!worker_fiber && !process && !id);
#ifndef RDCTOUCH_NT_CONTROL
    /* Windows 98 SE refused object attributes (C00000F1) and then
     * SYNCHRONIZE as the access (C00000F0).
     */
    CHECK(attrs == NULL);
    CHECK(access == THREAD_ALL_ACCESS);
#else
    CHECK(attrs != NULL);
    CHECK(access == SYNCHRONIZE);
#endif
    if (!NT_SUCCESS(thread_status)) return thread_status;
    terminated = FALSE;
#ifndef RDCTOUCH_NT_CONTROL
    CHECK(!worker_pause_due);
    worker_end_event = &((DEVX *)context)->WorkerEnded;
    CHECK(!worker_end_event->Header.SignalState);
    worker_last_signal = NULL;
#endif
    thread_context = context;
    thread_start = start;
    worker_fiber = CreateFiber(0, WorkerFiber, thread_context);
    CHECK(worker_fiber != NULL);
    /* Numbered handles stay distinct even if CreateFiber reuses an address. */
    *handle = (HANDLE)(ULONG_PTR)++starts;
    return STATUS_SUCCESS;
}

#include "calib.h"

static BOOLEAN BindingSnapshotActive(void)
{
    return extension.Started && !extension.Stopping;
}

static void CheckStartRegistry(void)
{
    if (!checking_cal_start) return;
    CHECK(level == PASSIVE_LEVEL && !extension.Lock && !g_SlotLock && !g_DiagLock);
    CHECK(!extension.Started && !extension.Powered && !extension.ReadScheduled &&
          !interrupt_irp && !saw_first_read);
    if (!saw_cal_start_io) {
        CHECK(!extension.FitRevision && !extension.Eng.fit_mode && !extension.FitSealVerified);
        locked_revision = 0;
        locked_fit_mode = 0;
        locked_fit_sealed = FALSE;
        saw_cal_start_io = TRUE;
    }
}

static void CheckFirstRead(PKDPC dpc)
{
    if (!checking_cal_start || dpc != &extension.ReadDpc || saw_first_read) return;
    CHECK(saw_cal_start_io && !binding_handles && extension.Lock);
    CHECK(extension.FitRevision == expected_revision);
    CHECK(extension.FitSealVerified == expected_sealed);
    CHECK(extension.Eng.fit_mode == (expected_affine ? 2 : 0));
    if (expected_affine) {
        CHECK(extension.Eng.fit_q[0] == -8192 && extension.Eng.fit_q[1] == 0 &&
              extension.Eng.fit_q[2] == 8192 && extension.Eng.fit_q[3] == 0 &&
              extension.Eng.fit_q[4] == 8192 && extension.Eng.fit_q[5] == 0);
    }
    saw_first_read = TRUE;
}

static NTSTATUS EnumerateBinding(HANDLE key, ULONG index, KEY_INFORMATION_CLASS kind,
                                 PVOID buffer, ULONG size, PULONG used)
{
    PKEY_BASIC_INFORMATION info = buffer;
    WCHAR name[] = L"USB_1209_0005_I00_SOK";
    BOOLEAN after_reads = (BindingHost95() && binding_handles == 4) ||
                          (BindingNtkern() && binding_handles == 3);
    BOOLEAN exact_first = binding_case == BIND_EXACT_FIRST ||
        binding_case == BIND_HOST_EXACT_FIRST || binding_case == BIND_HOST_NT_EXACT_FIRST ||
        (after_reads && (binding_case == BIND_HOST_LATE_EXACT_FIRST ||
                         binding_case == BIND_9X_LATE_TWIN));
    BOOLEAN twin_first = binding_case == BIND_TWIN_FIRST ||
        (after_reads && binding_case == BIND_HOST_LATE_TWIN_FIRST);
    BOOLEAN case_pair = binding_case == BIND_CASE_PAIR;
    BOOLEAN duplicate = calibration_start_case == CAL_START_9X_DUPLICATE;
    CHECK(level == PASSIVE_LEVEL && key == &bind_calibration && kind == KeyBasicInformation);
    CheckStartRegistry();
    ++binding_enumerations;
    if (BindingHost95() && calibration_start_case) {
        if (!index) ++start_spelling_lookups;
        duplicate = calibration_start_case == CAL_START_95_DUPLICATE &&
                    start_spelling_lookups == 2;
        if (calibration_start_case == CAL_START_95_ABSENT ||
            (calibration_start_case == CAL_START_95_VANISHED && start_spelling_lookups == 2))
            return STATUS_NO_MORE_ENTRIES;
        exact_first = calibration_start_case == CAL_START_95_TWIN ||
                      (calibration_start_case == CAL_START_95_LATE_TWIN && start_spelling_lookups == 2);
    }
    if (after_reads && !calibration_start_case)
        CHECK(binding_values == 2 * calibration_reads);
    if (binding_case == BIND_ENUM_FAILED ||
        (binding_case == BIND_HOST_ENUM_ERROR && binding_handles == 4))
        return STATUS_ACCESS_DENIED;
    if (index >= (exact_first || twin_first || case_pair || duplicate ? 2UL : 1UL) || binding_case == 2 ||
        (after_reads && (binding_case == BIND_HOST_REMOVED || binding_case == BIND_9X_REMOVED)))
        return STATUS_NO_MORE_ENTRIES;
    if (binding_case == 6 || binding_case == BIND_HOST_INITIAL_CASE ||
        (binding_case == BIND_HOST_CASE && binding_handles == 4))
        name[0] = L'u';
    if ((exact_first && index == 1) || (twin_first && index == 0) ||
        (case_pair && index == 0))
        name[0] = L'u';
    if (case_pair && index == 1) name[1] = L's';
    if (binding_case == BIND_NO_MATCH) name[12] = L'6';
    if (BindingBare()) name[17] = 0;
    if (BindingIad()) name[16] = binding_case == 22 || binding_case == BIND_IAD_OVERLAP ||
                                 binding_case == BIND_IAD_INVALID ? L'3' : L'4';
    info->NameLength = (ULONG)wcslen(name) * sizeof(WCHAR);
    *used = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + info->NameLength;
    CHECK(*used <= size);
    memcpy(info->Name, name, info->NameLength);
    return STATUS_SUCCESS;
}

static NTSTATUS QueryBinding(HANDLE key, KEY_INFORMATION_CLASS kind,
                             PVOID buffer, ULONG size, PULONG used)
{
    PKEY_BASIC_INFORMATION info = buffer;
    WCHAR name[] = L"USB_1209_0005_I00_SOK";
    CHECK(level == PASSIVE_LEVEL && key == &bind_key && kind == KeyBasicInformation);
    CheckStartRegistry();
    ++binding_queries;
    if (binding_case == BIND_QUERY_FAILED) return STATUS_INVALID_INFO_CLASS;
    if (binding_case == BIND_QUERY_CHURN && binding_queries != 3) return STATUS_ACCESS_DENIED;
    /* On the NTKERN route this echoes the name checked by OpenConfig. */
    if (binding_case == BIND_SUBSTITUTED) name[0] = L'u';
    if (BindingBare()) name[17] = 0;
    if (BindingIad()) name[16] = binding_case == 22 || binding_case == BIND_IAD_OVERLAP ||
                                 binding_case == BIND_IAD_INVALID ? L'3' : L'4';
    info->NameLength = (ULONG)wcslen(name) * sizeof(WCHAR);
    *used = FIELD_OFFSET(KEY_BASIC_INFORMATION, Name) + info->NameLength;
    CHECK(*used <= size);
    memcpy(info->Name, name, info->NameLength);
    return STATUS_SUCCESS;
}

static NTSTATUS QueryValue(HANDLE key, PUNICODE_STRING name, KEY_VALUE_INFORMATION_CLASS kind,
                           PVOID data, ULONG len, PULONG used)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = data;
    UCHAR native_data[5] = {0};
    CHECK(key && kind == KeyValuePartialInformation && len >= sizeof(*value));
    if (key == &version_key) {
        const WCHAR *number = millennium ? L"4.90.3000" : first_edition ? L"4.10.1998" : L"4.10.2222";
        CHECK(version_open && !wcscmp(name->Buffer, L"VersionNumber") && level == PASSIVE_LEVEL);
        value->Type = REG_SZ;
        value->DataLength = 10 * sizeof(WCHAR);
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + value->DataLength;
        CHECK(*used <= len);
        memcpy(value->Data, number, value->DataLength);
        return STATUS_SUCCESS;
    }
    if (key == &bind_key && calibration_start_case) {
        BOOLEAN canonical = !wcscmp(name->Buffer, L"TouchCalData");
        struct rdch_cal_record record = {0};
        CHECK(level == PASSIVE_LEVEL && (canonical || !wcscmp(name->Buffer, L"TouchCalBackup")));
        CheckStartRegistry();
        ++binding_values;
        if (canonical && (calibration_start_case == CAL_START_UNREADABLE ||
                          (calibration_start_case == CAL_START_TRANSIENT &&
                           transient_cal_read_fails)))
            return STATUS_ACCESS_DENIED;
        if (calibration_start_case == CAL_START_NONE ||
            (canonical && (calibration_start_case == CAL_START_BACKUP ||
                           calibration_start_case == CAL_START_95_BACKUP)) ||
            (!canonical && (calibration_start_case == CAL_START_CANONICAL ||
                            calibration_start_case == CAL_START_95_CANONICAL ||
                            calibration_start_case == CAL_START_95_LATE_TWIN ||
                            calibration_start_case == CAL_START_95_VANISHED ||
                            calibration_start_case == CAL_START_95_DUPLICATE ||
                            calibration_start_case == CAL_START_9X_DUPLICATE ||
                            calibration_start_case == CAL_START_RESET ||
                            calibration_start_case == CAL_START_HOSTED_NT ||
                            calibration_start_case == CAL_START_TRANSIENT)))
            return STATUS_OBJECT_NAME_NOT_FOUND;
        record.revision = store_revision;
        if (calibration_start_case != CAL_START_RESET) {
            record.mode = 2;
            record.points = 4;
            record.q[0] = -8192;
            record.q[2] = record.q[4] = 8192;
            record.rotation = RDCH_CAL_UNBOUND;
        }
        if (canonical && surprise_on_cal_read) {
            SwitchToFiber(surprise_on_cal_read);
            CHECK(snapshot_gate_blocked && extension.SurpriseRemoved);
        }
        if (canonical && change_cal_readback) record.q[5] = 1024;
        if (!canonical && calibration_start_case == CAL_START_SEALED) {
            ++record.revision;
            record.q[0] = 8192;
            record.q[2] = 0;
        }
        value->Type = REG_BINARY;
        value->DataLength = canonical && (calibration_start_case == CAL_START_CANONICAL ||
                            calibration_start_case == CAL_START_95_CANONICAL ||
                            calibration_start_case == CAL_START_DAMAGED) ?
                            RDCH_CAL_BYTES : RDCH_SEAL_BYTES;
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + value->DataLength;
        CHECK(*used <= len && rdch_cal_encode(value->Data, value->DataLength, &record));
        if (canonical && calibration_start_case == CAL_START_DAMAGED) value->Data[0] = 0xff;
        return STATUS_SUCCESS;
    }
    if (key == &bind_key) {
        BOOLEAN canonical = !wcscmp(name->Buffer, L"TouchCalData");
        CHECK(level == PASSIVE_LEVEL && (canonical || !wcscmp(name->Buffer, L"TouchCalBackup")));
        ++binding_values;
        if (binding_case == BIND_UNREADABLE_BACKUP && !canonical) return STATUS_ACCESS_DENIED;
        if ((canonical && binding_case == 5) || (!canonical && binding_case != 5 && binding_case != 23))
            return STATUS_OBJECT_NAME_NOT_FOUND;
        value->DataLength = 64;
        value->Type = REG_BINARY;
        memset(value->Data, 0, 64);
        rdch_put16(value->Data, 1);
        rdch_put16(value->Data + 2, 64);
        rdch_put32(value->Data + 60, binding_case == 8 ? calibration_reads :
                  binding_case == BIND_SETTLES && calibration_reads == 1 ? 2 : 1);
        if (binding_case == 4) value->Data[0] = 0xff;
        if (binding_case == 5) {
            UCHAR record[RDCH_CAL_BYTES];
            memcpy(record, value->Data, sizeof(record));
            CHECK(rdch_seal_encode(value->Data, record));
            value->DataLength = RDCH_SEAL_BYTES;
        }
        if (binding_case == 9) ++extension.FitSequence;
        if (binding_case == BIND_NEW_LIFETIME && binding_values == 1) {
            ULONG generation = extension.FillGeneration, sequence = extension.FitSequence;
            ULONG index = extension.DiagIndex;
            char id[sizeof(extension.CalibrationId)];
            memcpy(id, extension.CalibrationId, sizeof(id));
            Pnp(IRP_MN_STOP_DEVICE);
            Pnp(IRP_MN_START_DEVICE);
            CHECK(extension.Started && extension.FillGeneration != generation &&
                  extension.DiagIndex == index &&
                  !memcmp(id, extension.CalibrationId, sizeof(id)));
            /* Isolate the lifetime check from the fit publication check. */
            extension.FitSequence = sequence;
        }
        if (binding_case == 23 && !canonical) return STATUS_KEY_DELETED;
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 64;
        return STATUS_SUCCESS;
    }
#ifndef RDCTOUCH_NT_CONTROL
    if (key == &product_options) {
        static const WCHAR terminal[] = L"Enterprise\0Terminal Server\0";
        static const WCHAR empty[] = L"";
        const WCHAR *suite = hosted_terminal_suite ? terminal : empty;
        ULONG size = hosted_terminal_suite ? sizeof(terminal) : sizeof(empty);
        if (hosted_terminal_suite) ++product_reads;
        CHECK(!wcscmp(name->Buffer, L"ProductSuite"));
        value->Type = REG_MULTI_SZ;
        value->DataLength = size;
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + size;
        CHECK(len >= *used);
        memcpy(value->Data, suite, size);
        return STATUS_SUCCESS;
    }
#endif
    if (!wcscmp(name->Buffer, L"DevLoader")) {
        /* Both names have the same length; 98 and Me load WDM drivers by NTKERN. */
        static const WCHAR hosted[] = L"*WDMKIT", native[] = L"*ntkern";
        const WCHAR *loader = hosted_95 ? hosted : native;
        ULONG size = sizeof(hosted);

        value->Type = REG_SZ;
        switch (calibration_start_case) {
        case CAL_START_LOADER_UNREAD: return STATUS_ACCESS_DENIED;
        case CAL_START_LOADER_EMPTY: size = 0; break;
        case CAL_START_LOADER_SHORT: loader = L"*w"; size = 2 * sizeof(WCHAR); break;
        case CAL_START_LOADER_OTHER: loader = L"*other1"; break;
        case CAL_START_LOADER_SUFFIX: loader = L"*WDMKITx"; break;
        case CAL_START_LOADER_TYPE: value->Type = REG_BINARY; break;
        case CAL_START_LOADER_ODD: --size; break;
        case CAL_START_LOADER_LONG: loader = L"*ntkern\0"; size += sizeof(WCHAR); break;
        case CAL_START_NONE:
        case CAL_START_95_CANONICAL: size -= sizeof(WCHAR); break;
        }
        value->DataLength = size;
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + size;
        CHECK(len >= *used);
        memcpy(value->Data, loader, size);
        if (calibration_start_case == CAL_START_LOADER_TRUNCATED) --*used;
        if (calibration_start_case == CAL_START_LOADER_HEADER)
            *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) - 1;
        if (calibration_start_case == CAL_START_LOADER_OVERSIZED_RESULT)
            *used = len + 1;
        return STATUS_SUCCESS;
    }
    if (key == &refusal_key && !wcscmp(name->Buffer, L"RdcHidRefusedStart")) {
        capture_queries++;
        if (capture_query_failures) {
            capture_query_failures--;
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        if (!refused_start_present) return STATUS_OBJECT_NAME_NOT_FOUND;
        *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + refused_start_bytes;
        if (len < *used) return STATUS_BUFFER_OVERFLOW;
        value->Type = REG_BINARY;
        value->DataLength = refused_start_bytes;
        memcpy(value->Data, refused_start, refused_start_bytes);
        return STATUS_SUCCESS;
    }
    if (key == &refusal_key) {
        if (check_refusal_buffer) refusal_query = data;
        CHECK(!wcscmp(name->Buffer, L"RdcHidRefusal"));
        if (refusal_query_failures) {
            refusal_query_failures--;
            return STATUS_ACCESS_DENIED;
        }
        if (!refusal_writes) return STATUS_OBJECT_NAME_NOT_FOUND;
        CHECK(len >= FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(refusal_data));
        value->Type = REG_BINARY;
        value->DataLength = sizeof(refusal_data);
        memcpy(value->Data, refusal_data, sizeof(refusal_data));
    } else {
        if (on_config_query) {
            void (*call)(void) = on_config_query;
            on_config_query = NULL;
            call();
        }
        if (config_fail_value && !wcscmp(name->Buffer, config_fail_value) && config_fail_seen++ >= config_fail_after) {
            config_query_failures++;
            return STATUS_ACCESS_DENIED;
        }
        value->Type = REG_DWORD;
        value->DataLength = sizeof(ULONG);
        if (!wcscmp(name->Buffer, L"TouchNative")) {
            CHECK(native_length <= sizeof(native_data));
            *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + native_length;
            if (len < *used) return STATUS_BUFFER_OVERFLOW;
            value->Type = native_type;
            value->DataLength = native_length;
            native_data[0] = native_mode ? 1 : 2;
            memcpy(value->Data, native_data, native_length);
            if (config_query_failures) config_later_successes++;
            return STATUS_SUCCESS;
        }
        else if (!wcscmp(name->Buffer, L"TouchEnable")) {
            *(PULONG)value->Data = registry_touch_enable;
        }
        else if (distinct_settings && !wcscmp(name->Buffer, L"TouchScrollStep")) {
            *(PULONG)value->Data = key == &parameter_keys[1] ? 3600 : 2400;
        }
        else if ((binding_case == 11 || BindingIad() || binding_case == BIND_NEW_LIFETIME) && !wcscmp(name->Buffer, L"TouchXMin")) {
            *(PULONG)value->Data = 1000;
        }
        else if ((binding_case == 11 || BindingIad() || binding_case == BIND_NEW_LIFETIME) && !wcscmp(name->Buffer, L"TouchXMax")) {
            *(PULONG)value->Data = 60000;
        }
        else if ((binding_case == 11 || BindingIad() || binding_case == BIND_NEW_LIFETIME) && !wcscmp(name->Buffer, L"TouchInvertX")) {
            *(PULONG)value->Data = 1;
        }
        else if (reversed_fit && !wcscmp(name->Buffer, L"TouchXMin")) {
            *(PULONG)value->Data = 60000;
        }
        else if (reversed_fit && !wcscmp(name->Buffer, L"TouchXMax")) {
            *(PULONG)value->Data = 1000;
        }
        else if (registry_rotation && !wcscmp(name->Buffer, L"TouchRotation")) {
            *(PULONG)value->Data = registry_rotation;
            value->DataLength = sizeof(ULONG);
        }
        else if (registry_scroll_step && !wcscmp(name->Buffer, L"TouchScrollStep")) {
            *(PULONG)value->Data = registry_scroll_step;
            if (on_scroll_read) on_scroll_read();
        }
        else if (distinct_settings && !wcscmp(name->Buffer, L"DebugLevel") &&
                 (key == &parameter_keys[0] || key == &parameter_keys[1])) {
            *(PULONG)value->Data = device_levels[key == &parameter_keys[1]];
            if (on_debug_read) on_debug_read();
        }
        else if (!wcscmp(name->Buffer, L"DebugLevel")) {
            debug_queries++;
            debug_query_result = debug_query_status;
            if (NT_SUCCESS(debug_query_result) && debug_level == RDCH_UNKNOWN)
                debug_query_result = STATUS_OBJECT_NAME_NOT_FOUND;
            if (!NT_SUCCESS(debug_query_result)) return debug_query_result;
            *(PULONG)value->Data = debug_level;
            if (on_debug_read) on_debug_read();
        }
        else return STATUS_OBJECT_NAME_NOT_FOUND;
        if (config_query_failures) config_later_successes++;
    }
    *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + value->DataLength;
    return STATUS_SUCCESS;
}

static void TestRegistrySettings(void)
{
    HANDLE key = &native_mode;
    ULONG length, dword;

    dword = RegDword(key, L"TouchNative", 42, NULL);
    CHECK(dword == 2);
    native_type = REG_BINARY;
    CHECK(RegDword(key, L"TouchNative", 42, NULL) == dword);
    for (length = 0; length <= 5; length++) {
        if (length == sizeof(ULONG)) continue;
        native_length = length;
        CHECK(RegDword(key, L"TouchNative", 42, NULL) == 42);
    }
    native_type = REG_DWORD;
    native_length = sizeof(ULONG);
}

static NTSTATUS PnpStatus(PDEVICE_OBJECT device, UCHAR minor)
{
    TEST_IRP packet;
    NTSTATUS status;
    PIRP irp = InitIrp(&packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_PNP;
    sp->MinorFunction = minor;
    if (check_pnp_status) irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    status = DispatchPnp(device, irp);
    CHECK(worker_closes == starts);
    return status;
}

static void PnpDevice(PDEVICE_OBJECT device, UCHAR minor)
{
    CHECK(PnpStatus(device, minor) == STATUS_SUCCESS);
}

static void Pnp(UCHAR minor)
{
    PnpDevice(&fdo, minor);
}

static NTSTATUS Power(TEST_IRP *packet, DEVICE_POWER_STATE state)
{
    PIRP irp = InitIrp(packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    sp->MajorFunction = IRP_MJ_POWER;
    sp->MinorFunction = IRP_MN_SET_POWER;
    sp->Parameters.Power.Type = DevicePowerState;
    sp->Parameters.Power.State.DeviceState = state;
    return DispatchPower(&fdo, irp);
}

static NTSTATUS Ioctl(TEST_IRP *packet, ULONG code, PVOID data, ULONG len, ULONG_PTR arg)
{
    PIRP irp = InitIrp(packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    sp->Parameters.DeviceIoControl.IoControlCode = code;
    sp->Parameters.DeviceIoControl.InputBufferLength = len;
    sp->Parameters.DeviceIoControl.OutputBufferLength = len;
    sp->Parameters.DeviceIoControl.Type3InputBuffer = (PVOID)arg;
    irp->UserBuffer = data;
    return DispatchIoctl(&fdo, irp);
}

static void CompleteInterrupt(NTSTATUS status, USBD_STATUS usb)
{
    PIRP irp = interrupt_irp;
    CHECK(irp != NULL);
    interrupt_irp = NULL;
    extension.RdUrb.UrbHeader.Status = usb;
    level = suspend_read_done ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    CompleteLower(&lower, irp, status);
    level = PASSIVE_LEVEL;
}

static void FinishReadStatus(NTSTATUS status, USBD_STATUS usb)
{
    CHECK(interrupt_irp != NULL);
    extension.RdBuf[0] = skip_frame ? 0 : 1;
    extension.RdBuf[1] = 2;
    extension.RdBuf[2] = 3;
    extension.RdBuf[11] = 0xCC;
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = 9;
    CompleteInterrupt(status, usb);
}

static void FinishRead(USBD_STATUS usb)
{
    FinishReadStatus(STATUS_SUCCESS, usb);
}

static NTSTATUS EnterDriver(PCWSTR registry_path)
{
    UNICODE_STRING path;
    RtlInitUnicodeString(&path, registry_path);
    (void)FindSystemRoutine;
    driver.DriverExtension = &driver_extension;
    return DriverEntry(&driver, &path);
}

static void InitDriverPath(PCWSTR registry_path)
{
    CHECK(EnterDriver(registry_path) == STATUS_SUCCESS);
}

static void InitDriver(void)
{
    InitDriverPath(L"\\Registry\\Machine\\System\\Services\\RDCTOUCH");
}

static void AddTestDeviceOnPdo(PDEVICE_OBJECT device, HID_DEVICE_EXTENSION *h, DEVX *x,
                              PDEVICE_OBJECT pdo)
{
    h->MiniDeviceExtension = x;
    h->NextDeviceObject = &lower;
    h->PhysicalDeviceObject = pdo;
    device->DeviceExtension = h;
    device->DeviceType = FILE_DEVICE_UNKNOWN;
    CHECK(driver_extension.AddDevice(&driver, device) == STATUS_SUCCESS);
}

static void AddTestDevice(PDEVICE_OBJECT device, HID_DEVICE_EXTENSION *h, DEVX *x)
{
    AddTestDeviceOnPdo(device, h, x, &lower);
}

typedef struct {
    struct rdctctl_header hdr;
    union {
        struct tw_info info;
        struct tw_cmd cmd;
        struct tw_touch contacts;
    } data;
} CTL_PACKET;

#define CONTROL_RESULT_SEED 0xA5A5A5A5UL

static void InitControl(CTL_PACKET *buf)
{
    memset(buf, 0, sizeof(*buf));
    buf->hdr.size = sizeof(buf->hdr);
    buf->hdr.version = RDCTCTL_VERSION;
    buf->hdr.result = CONTROL_RESULT_SEED;
}

static NTSTATUS OpenControlState(PFILE_OBJECT file, PACCESS_TOKEN token, BOOLEAN has_state,
                                 ACCESS_MASK original, ACCESS_MASK desired,
                                 KPROCESSOR_MODE mode, UCHAR flags)
{
    TEST_IRP packet;
    ACCESS_STATE state = {0};
    IO_SECURITY_CONTEXT context = {0};
    PIRP irp = InitIrp(&packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    unsigned before = completed;
    NTSTATUS st;

    state.SubjectSecurityContext.PrimaryToken = token;
    state.OriginalDesiredAccess = original;
    state.RemainingDesiredAccess = desired;
    context.AccessState = has_state ? &state : NULL;
    context.DesiredAccess = desired;
    irp->RequestorMode = mode;
    sp->MajorFunction = IRP_MJ_CREATE;
    sp->Flags = flags;
    sp->FileObject = file;
    sp->Parameters.Create.SecurityContext = &context;
    st = driver.MajorFunction[IRP_MJ_CREATE](control_device, irp);
    CHECK(completed == before + 1 && last_completed == irp && irp->IoStatus.Status == st);
    CHECK(!irp->IoStatus.Information && !locked_subject && privilege_frees == access_checks);
    return st;
}

static NTSTATUS OpenControlAccess(PFILE_OBJECT file, PACCESS_TOKEN token,
                                  ACCESS_MASK original, ACCESS_MASK desired,
                                  KPROCESSOR_MODE mode, UCHAR flags)
{
    return OpenControlState(file, token, TRUE, original, desired, mode, flags);
}

static NTSTATUS OpenControl(PFILE_OBJECT file, PACCESS_TOKEN token, ACCESS_MASK desired,
                            KPROCESSOR_MODE mode, UCHAR flags)
{
    return OpenControlAccess(file, token, desired, desired, mode, flags);
}

static void ControlOriginalAccess(const char *name)
{
    FILE_OBJECT file = {0};
    BOOLEAN admin = strstr(name, "-admin") != NULL;
    BOOLEAN kernel = strstr(name, "-kernel") != NULL;
    ACCESS_MASK original = strstr(name, "-max") ? MAXIMUM_ALLOWED :
        strstr(name, "-generic") ? GENERIC_READ | GENERIC_WRITE : FILE_WRITE_DATA;
    ACCESS_MASK rest = strstr(name, "-rest") ? FILE_READ_DATA : 0;
    BOOLEAN grant = admin || kernel;
    NTSTATUS expected = !grant && original != MAXIMUM_ALLOWED ? STATUS_ACCESS_DENIED : STATUS_SUCCESS;

    CHECK(OpenControlAccess(&file, admin ? &admin_token : NULL, original, rest,
                            kernel ? KernelMode : UserMode, 0) == expected);
    CHECK((file.FsContext != NULL) == grant);
}

static NTSTATUS ControlOnFile(PDEVICE_OBJECT device, PFILE_OBJECT file, ULONG code, void *buf,
                              ULONG in, ULONG out, ULONG_PTR *used)
{
    TEST_IRP packet;
    PIRP irp = InitIrp(&packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    unsigned before = completed;
    NTSTATUS st;
    struct rdctctl_header *header = NULL;
    if (in >= sizeof(*header) && (code == IOCTL_RDCTCTL_INFO || code == IOCTL_RDCTCTL_CONTACTS ||
                                  code == IOCTL_RDCTCTL_GETCFG || code == IOCTL_RDCTCTL_COMMAND)) {
        header = buf;
        header->result = CONTROL_RESULT_SEED;
    }
    CHECK(device != NULL);
    sp->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    sp->FileObject = file;
    sp->Parameters.DeviceIoControl.IoControlCode = code;
    sp->Parameters.DeviceIoControl.InputBufferLength = in;
    sp->Parameters.DeviceIoControl.OutputBufferLength = out;
    irp->AssociatedIrp.SystemBuffer = buf;
    st = driver.MajorFunction[IRP_MJ_DEVICE_CONTROL](device, irp);
    CHECK(completed > before && last_completed == irp && irp->IoStatus.Status == st);
    CHECK(irp->IoStatus.Information <= out);
    if (header && NT_SUCCESS(st)) CHECK(header->result == 0);
    if (used) *used = irp->IoStatus.Information;
    return st;
}

static NTSTATUS Control(PDEVICE_OBJECT device, ULONG code, void *buf,
                        ULONG in, ULONG out, ULONG_PTR *used)
{
    FILE_OBJECT file = {0};

    if (code == RDCHCTL_SET_LEVEL || code == RDCHCTL_RELOAD || code == IOCTL_RDCTCTL_COMMAND)
        CHECK(device == control_device &&
              OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    return ControlOnFile(device, &file, code, buf, in, out, used);
}

static void ControlLifetime(void)
{
    static DEVICE_OBJECT other[RDCTCTL_SLOTS];
    static HID_DEVICE_EXTENSION other_hid[RDCTCTL_SLOTS];
    static DEVX other_x[RDCTCTL_SLOTS];
    CTL_PACKET buf;
    PDEVICE_OBJECT old;
    unsigned i;
    CHECK(device_creates == 1 && link_creates == 1 && link_present);
    CHECK(control_device && !(control_device->Flags & DO_DEVICE_INITIALIZING));
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        AddTestDevice(&other[i], &other_hid[i], &other_x[i]);
        other_x[i].Stopping = FALSE;
        other_x[i].Powered = TRUE;
        other_x[i].Dd.idProduct = (USHORT)(i + 1);
        HoldRequest(&other_x[i]);
    }
    CHECK(slots_full_logs == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(device_creates == 1 && link_present && !link_deletes && !device_deletes);
    InitControl(&buf);
    CHECK(Control(control_device, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                  sizeof(buf), NULL) == STATUS_SUCCESS);
    CHECK(buf.data.info.ndev == RDCTCTL_SLOTS - 1 && buf.data.info.pid == 1);
    buf.hdr.index = RDCTCTL_SLOTS - 1;
    CHECK(Control(control_device, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                  sizeof(buf), NULL) == STATUS_NO_SUCH_DEVICE);
    for (i = 0; i < RDCTCTL_SLOTS; i++) PnpDevice(&other[i], IRP_MN_REMOVE_DEVICE);
    CHECK(device_deletes == 1 && link_deletes == 1 && !link_present && !control_device);
    old = &control_objects[0];
    AddTestDevice(&fdo, &hid, &extension);
    CHECK(device_creates == 2 && link_creates == 2 && link_present);
    InitControl(&buf);
    CHECK(Control(old, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr), sizeof(buf),
                  NULL) == STATUS_NO_SUCH_DEVICE);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(device_deletes == 2 && link_deletes == 2);
}

static void CheckClassRouting(PDEVICE_OBJECT device, UCHAR mj)
{
    TEST_IRP packet;
    PIRP irp = InitIrp(&packet, TRUE);
    NTSTATUS st;
    unsigned before = completed, calls = class_calls, next = power_next;
    IoGetCurrentIrpStackLocation(irp)->MajorFunction = mj;
    irp->IoStatus.Status = STATUS_PENDING;
    irp->IoStatus.Information = 123;
    class_device = device;
    class_irp = irp;
    class_major = mj;
    CHECK(driver.MajorFunction[mj] != NULL);
    st = driver.MajorFunction[mj](device, irp);
    if (mj == IRP_MJ_CLEANUP && omit_class_cleanup) {
        CHECK(st == STATUS_INVALID_DEVICE_REQUEST && completed == before + 1);
        CHECK(last_completed == irp && irp->IoStatus.Status == st);
        CHECK(class_calls == calls && irp->IoStatus.Information == 0);
    } else {
        CHECK(st == STATUS_PENDING && class_calls == calls + 1 && completed == before);
    }
    CHECK(power_next == next);
}

static void ControlRouting(void)
{
    static const struct {
        UCHAR major;
        NTSTATUS status;
    } cases[] = {
        {IRP_MJ_CREATE, STATUS_SUCCESS},
        {IRP_MJ_CLOSE, STATUS_SUCCESS},
        {IRP_MJ_CLEANUP, STATUS_SUCCESS},
        {IRP_MJ_DEVICE_CONTROL, STATUS_INVALID_DEVICE_REQUEST},
        {IRP_MJ_READ, STATUS_INVALID_DEVICE_REQUEST},
        {IRP_MJ_WRITE, STATUS_INVALID_DEVICE_REQUEST},
        {IRP_MJ_PNP, STATUS_NOT_SUPPORTED},
        {IRP_MJ_POWER, STATUS_NOT_SUPPORTED},
        {IRP_MJ_INTERNAL_DEVICE_CONTROL, STATUS_INVALID_DEVICE_REQUEST}
    };
    DEVICE_OBJECT port = {0};
    FILE_OBJECT file = {0};
    IO_SECURITY_CONTEXT context = {0};
    unsigned i;
    port.DeviceType = FILE_DEVICE_8042_PORT;
    CHECK(control_device != NULL);
    for (i = 0; i < RTL_NUMBER_OF(cases); i++) {
        TEST_IRP packet;
        PIRP irp = InitIrp(&packet, TRUE);
        UCHAR mj = cases[i].major;
        unsigned before, calls, next = power_next;
        NTSTATUS st;
        CheckClassRouting(&fdo, mj);
        CheckClassRouting(&port, mj);
        before = completed;
        calls = class_calls;
        IoGetCurrentIrpStackLocation(irp)->MajorFunction = mj;
        if (mj == IRP_MJ_CREATE) {
            irp->RequestorMode = KernelMode;
            IoGetCurrentIrpStackLocation(irp)->FileObject = &file;
            IoGetCurrentIrpStackLocation(irp)->Parameters.Create.SecurityContext = &context;
        }
        irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
        class_device = &fdo;
        st = driver.MajorFunction[mj](control_device, irp);
        CHECK(st == cases[i].status && irp->IoStatus.Status == st);
        CHECK(class_calls == calls && completed == before + 1 && last_completed == irp);
        CHECK(!irp->IoStatus.Information);
        CHECK(power_next == next + (mj == IRP_MJ_POWER));
        CHECK(power_next_at_completion == power_next);
    }
    for (i = 0; i <= IRP_MJ_MAXIMUM_FUNCTION; i++) {
        CHECK(driver.MajorFunction[i] == driver.MajorFunction[IRP_MJ_CREATE]);
    }
}

static void ControlOpen(void)
{
    FILE_OBJECT file = {0};
    NTSTATUS st;

    CHECK(OpenControl(&file, NULL, GENERIC_READ, KernelMode, 0) == STATUS_SUCCESS);
    RtlInitUnicodeString(&file.FileName, L"\\subname");
    st = OpenControl(&file, NULL, GENERIC_READ, UserMode, 0);
    CHECK(st == STATUS_OBJECT_NAME_NOT_FOUND);
    CHECK(!access_checks && !class_calls);
}

static NTSTATUS FeatureReport(UCHAR id, BOOLEAN get, UCHAR *report, ULONG length)
{
    TEST_IRP packet;
    HID_XFER_PACKET transfer;
    NTSTATUS st;
    transfer.reportBuffer = report;
    transfer.reportBufferLen = length;
    transfer.reportId = id;
    st = Ioctl(&packet, get ? IOCTL_HID_GET_FEATURE : IOCTL_HID_SET_FEATURE,
               &transfer, sizeof(transfer), 0);
    if (get && NT_SUCCESS(st)) CHECK(packet.irp.IoStatus.Information == length && report[0] == id);
    return st;
}

static void ControlParity(void)
{
    static DEVICE_OBJECT other;
    static HID_DEVICE_EXTENSION other_hid;
    static DEVX other_x;
    struct tw_info vendor_info;
    CTL_PACKET buf;
    ULONG_PTR used;
    UCHAR report[1 + sizeof(buf.data)];
    Pnp(IRP_MN_START_DEVICE);
    InitControl(&buf);
    CHECK(Control(control_device, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                  sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(!buf.hdr.result && used == sizeof(buf.hdr) + sizeof(buf.data.info));
    CHECK(FeatureReport(TW_REPID_INFO, TRUE, report, 1 + sizeof(buf.data.info)) == STATUS_SUCCESS);
    CHECK(!memcmp(&buf.data.info, report + 1, sizeof(buf.data.info)));
    CHECK(buf.data.info.vid == 0x1209 && buf.data.info.pid == 5 && buf.data.info.flags & TWI_DEVICE);
    AddTestDevice(&other, &other_hid, &other_x);
    CHECK(Control(control_device, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                  sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(FeatureReport(TW_REPID_INFO, TRUE, report, 1 + sizeof(vendor_info)) == STATUS_SUCCESS);
    memcpy(&vendor_info, report + 1, sizeof(vendor_info));
    CHECK(buf.data.info.ndev == 2 && vendor_info.ndev == 1);
    vendor_info.ndev = buf.data.info.ndev;
    CHECK(!memcmp(&buf.data.info, &vendor_info, sizeof(vendor_info)));
    PnpDevice(&other, IRP_MN_REMOVE_DEVICE);

    extension.Eng.t[0].used = 1;
    extension.Eng.t[0].id = 5;
    extension.Eng.t[0].x = 135;
    CHECK(Control(control_device, IOCTL_RDCTCTL_CONTACTS, &buf, sizeof(buf.hdr),
                  sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(!buf.hdr.result && used == sizeof(buf.hdr) + sizeof(buf.data.contacts));
    CHECK(FeatureReport(TW_REPID_TOUCH, TRUE, report, 1 + sizeof(buf.data.contacts)) == STATUS_SUCCESS);
    CHECK(!memcmp(&buf.data.contacts, report + 1, sizeof(buf.data.contacts)));
    CHECK(buf.data.contacts.n == 1 && buf.data.contacts.p[0].id == 5 &&
          buf.data.contacts.p[0].x == 135);

    memset(&buf.data.cmd, 0, sizeof(buf.data.cmd));
    buf.data.cmd.magic = TW_MAGIC;
    buf.data.cmd.op = TWC_GETCFG;
    CHECK(Control(control_device, IOCTL_RDCTCTL_COMMAND, &buf,
                  sizeof(buf.hdr) + sizeof(buf.data.cmd), sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(!buf.hdr.result && used == sizeof(buf.hdr) + sizeof(buf.data.cmd));
    CHECK(FeatureReport(TW_REPID_CMD, TRUE, report, 1 + sizeof(buf.data.cmd)) == STATUS_SUCCESS);
    CHECK(!memcmp(&buf.data.cmd, report + 1, sizeof(buf.data.cmd)));

    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void ControlGetConfig(void)
{
    CTL_PACKET buf;
    UCHAR report[1 + sizeof(struct tw_cmd)];
    ULONG_PTR used;
    Pnp(IRP_MN_START_DEVICE);
    InitControl(&buf);
    CHECK(Control(control_device, IOCTL_RDCTCTL_GETCFG, &buf, sizeof(buf.hdr),
                  sizeof(buf.hdr) + sizeof(buf.data.cmd), &used) == STATUS_SUCCESS);
    CHECK(!buf.hdr.result && used == sizeof(buf.hdr) + sizeof(buf.data.cmd));
    CHECK(buf.data.cmd.magic == TW_MAGIC && buf.data.cmd.op == TWC_GETCFG);
    CHECK(FeatureReport(TW_REPID_CMD, TRUE, report, sizeof(report)) == STATUS_SUCCESS);
    CHECK(!memcmp(&buf.data.cmd, report + 1, sizeof(buf.data.cmd)));
    CHECK(Control(control_device, IOCTL_RDCTCTL_GETCFG, &buf, sizeof(buf.hdr),
                  (ULONG)used - 1, NULL) == STATUS_BUFFER_TOO_SMALL);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void InitCommand(CTL_PACKET *buf, UCHAR op)
{
    InitControl(buf);
    buf->data.cmd.magic = TW_MAGIC;
    buf->data.cmd.op = op;
}

static NTSTATUS SendCommand(CTL_PACKET *buf)
{
    return Control(control_device, IOCTL_RDCTCTL_COMMAND, buf,
                   sizeof(buf->hdr) + sizeof(buf->data.cmd), sizeof(buf->hdr), NULL);
}

static void ControlDenied(UCHAR op, BOOLEAN feature)
{
    CTL_PACKET buf;
    UCHAR report[1 + sizeof(struct tw_cmd)];
    struct tw_config before;
    Pnp(IRP_MN_START_DEVICE);
    before = extension.Eng.cfg;
    InitCommand(&buf, op);
    buf.data.cmd.cfg = before;
    buf.data.cmd.cfg.tap_ms++;
    if (feature) {
        report[0] = TW_REPID_CMD;
        memcpy(report + 1, &buf.data.cmd, sizeof(buf.data.cmd));
        CHECK(FeatureReport(TW_REPID_CMD, FALSE, report, sizeof(report)) == STATUS_ACCESS_DENIED);
    } else {
        CHECK(SendCommand(&buf) == STATUS_ACCESS_DENIED);
        CHECK(buf.hdr.result == CONTROL_RESULT_SEED);
    }
    CHECK(!memcmp(&before, &extension.Eng.cfg, sizeof(before)));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void ControlOpcode(BOOLEAN feature)
{
    CTL_PACKET buf;
    UCHAR report[1 + sizeof(struct tw_cmd)] = {TW_REPID_CMD};
    struct tw_config before;
    static const UCHAR refused[] = {0xFF, TWC_CALIB_ON, TWC_CALIB_OFF};
    unsigned logs, i;
    NTSTATUS st;
    Pnp(IRP_MN_START_DEVICE);
    before = extension.Eng.cfg;
    logs = debug_lines;
    for (i = 0; i < RTL_NUMBER_OF(refused); ++i) {
        InitCommand(&buf, refused[i]);
        memcpy(report + 1, &buf.data.cmd, sizeof(buf.data.cmd));
        st = feature ? FeatureReport(TW_REPID_CMD, FALSE, report, sizeof(report)) : SendCommand(&buf);
        CHECK(st == STATUS_NOT_SUPPORTED && debug_lines == logs);
    }
    CHECK(!memcmp(&before, &extension.Eng.cfg, sizeof(before)));
    InitCommand(&buf, TWC_MARK);
    memcpy(report + 1, &buf.data.cmd, sizeof(buf.data.cmd));
    st = feature ? FeatureReport(TW_REPID_CMD, FALSE, report, sizeof(report)) : SendCommand(&buf);
    CHECK(st == STATUS_SUCCESS && debug_lines == logs + 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void ControlCommands(void)
{
    CTL_PACKET buf;
    Pnp(IRP_MN_START_DEVICE);
    registry_scroll_step = extension.Eng.cfg.scroll_step + 1;
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CHECK(extension.Eng.cfg.scroll_step == registry_scroll_step);
    InitCommand(&buf, TWC_CALIB_ON);
    CHECK(SendCommand(&buf) == STATUS_NOT_SUPPORTED);
    InitCommand(&buf, TWC_CALIB_OFF);
    CHECK(SendCommand(&buf) == STATUS_NOT_SUPPORTED);
    InitCommand(&buf, TWC_MARK);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void ControlRefusals(void)
{
    static const struct {
        ULONG code, in, out, size, version, index, op;
        NTSTATUS status;
    } cases[] = {
        {IOCTL_RDCTCTL_INFO, 16, sizeof(CTL_PACKET), 15, 1, 0, 0, STATUS_INVALID_PARAMETER},
        {IOCTL_RDCTCTL_INFO, 16, sizeof(CTL_PACKET), 16, 2, 0, 0, STATUS_INVALID_PARAMETER},
        {IOCTL_RDCTCTL_INFO, 15, sizeof(CTL_PACKET), 16, 1, 0, 0, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_RDCTCTL_INFO, 16, 16 + sizeof(struct tw_info) - 1, 16, 1, 0, 0, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_RDCTCTL_CONTACTS, 16, 16 + sizeof(struct tw_touch) - 1, 16, 1, 0, 0, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_RDCTCTL_COMMAND, 16 + sizeof(struct tw_cmd) - 1, 16, 16, 1, 0, TWC_SETCFG, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_RDCTCTL_COMMAND, 16 + sizeof(struct tw_cmd), 15, 16, 1, 0, TWC_SETCFG, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_RDCTCTL_COMMAND, 16 + sizeof(struct tw_cmd), 16, 16, 1, 0, TWC_GETCFG, STATUS_BUFFER_TOO_SMALL},
        {IOCTL_RDCTCTL_COMMAND, 16 + sizeof(struct tw_cmd), 16, 16, 1, 1, TWC_SETCFG, STATUS_NO_SUCH_DEVICE},
        {IOCTL_RDCTCTL_COMMAND, 16 + sizeof(struct tw_cmd), 16, 16, 1, 0, TWC_SETCFG, STATUS_ACCESS_DENIED},
        {IOCTL_RDCTCTL_COMMAND, 16 + sizeof(struct tw_cmd), 16, 16, 1, 0, TWC_LOG, STATUS_ACCESS_DENIED}
    };
    struct tw_config cfg;
    CTL_PACKET buf, before;
    ULONG_PTR used;
    unsigned i;
    Pnp(IRP_MN_START_DEVICE);
    cfg = extension.Eng.cfg;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        InitControl(&buf);
        buf.hdr.size = cases[i].size;
        buf.hdr.version = cases[i].version;
        buf.hdr.index = cases[i].index;
        buf.data.cmd.magic = TW_MAGIC;
        buf.data.cmd.op = (UCHAR)cases[i].op;
        buf.hdr.result = CONTROL_RESULT_SEED;
        before = buf;
        CHECK(Control(control_device, cases[i].code, &buf, cases[i].in, cases[i].out,
                      &used) == cases[i].status);
        CHECK(!memcmp(&buf, &before, sizeof(buf)) && used == 0);
        CHECK(!memcmp(&cfg, &extension.Eng.cfg, sizeof(cfg)));
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static VOID NTAPI RemoveFiber(PVOID context)
{
    (void)context;
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    Pnp(IRP_MN_REMOVE_DEVICE);
    remove_done = TRUE;
    SwitchToFiber(main_fiber);
    CHECK(0);
}

static void StartRemoval(void)
{
    CTL_PACKET buf;
    removal_started = TRUE;
    SwitchToFiber(remove_fiber);
    CHECK(remove_waiting && !remove_done && extension.Outstanding == 1 && link_present);
    InitControl(&buf);
    CHECK(Control(control_device, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                  sizeof(buf), NULL) == STATUS_NO_SUCH_DEVICE);
}

static void ControlRundown(void)
{
    CTL_PACKET buf, before;
    ULONG_PTR used;
    extension.Stopping = FALSE;
    extension.Powered = TRUE;
    HoldRequest(&extension);
    remove_fiber = CreateFiber(0, RemoveFiber, NULL);
    CHECK(remove_fiber != NULL);
    InitControl(&buf);
    before = buf;
    CHECK(Control(control_device, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                  sizeof(buf), &used) == STATUS_DEVICE_NOT_READY);
    CHECK(!used && !memcmp(&buf, &before, sizeof(buf)));
    CHECK(remove_waiting && !remove_done && !extension.Outstanding);
    SwitchToFiber(remove_fiber);
    CHECK(remove_done && !link_present && !control_device);
    DeleteFiber(remove_fiber);
}

static void ControlFailure(void)
{
    DEVICE_OBJECT other = {0};
    HID_DEVICE_EXTENSION other_hid;
    DEVX other_x;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(starts == 1 && extension.Powered && !extension.Stopping);
    CHECK(device_creates == 1 && !control_device && !link_present);
    CHECK(link_creates == (unsigned)fail_link && device_deletes == 1U - fail_device);
    AddTestDevice(&other, &other_hid, &other_x);
    CHECK(device_creates == 2 && !control_device && !link_present);
    CHECK(link_creates == (fail_link ? 2U : 0U) && device_deletes == 2U * !fail_device);
    CHECK(security_opens == security_closes);
    if (fail_security_open) CHECK(!security_opens);
    if (fail_security_set) CHECK(security_opens == 2);
    CHECK(control_failure_logs == 1);
    PnpDevice(&other, IRP_MN_REMOVE_DEVICE);
    fail_device = fail_link = fail_security_open = fail_security_set = FALSE;
    AddTestDevice(&other, &other_hid, &other_x);
    CHECK(device_creates == 3 && control_device && link_present);
    CHECK(control_failure_logs == 1);
    PnpDevice(&other, IRP_MN_REMOVE_DEVICE);
    CHECK(control_device && link_present && !link_deletes);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(link_deletes == 1 && !allocs && !control_device);

    fail_link = TRUE;
    AddTestDevice(&fdo, &hid, &extension);
    CHECK(device_creates == 4 && !control_device && !link_present);
    CHECK(control_failure_logs == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void ControlDescriptor(void)
{
    const ACCESS_ALLOWED_ACE *ace;

    CHECK(security_set && security_opens == 1 && security_closes == 1 && link_present);
    CHECK(FixedSid(descriptor->Owner, 5, 1, 18, 0));
    CHECK(FixedSid(descriptor->Group, 5, 2, 32, 544));
    CHECK(descriptor->Control == SE_DACL_PRESENT && descriptor->Dacl->AceCount == 3);
    ace = (const ACCESS_ALLOWED_ACE *)(descriptor->Dacl + 1);
    CHECK(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && ace->Mask == FILE_GENERIC_READ &&
          FixedSid((PSID)&ace->SidStart, 1, 1, 0, 0));
    ace = (const ACCESS_ALLOWED_ACE *)((const UCHAR *)ace + ace->Header.AceSize);
    CHECK(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && ace->Mask == FILE_ALL_ACCESS &&
          FixedSid((PSID)&ace->SidStart, 5, 2, 32, 544));
    ace = (const ACCESS_ALLOWED_ACE *)((const UCHAR *)ace + ace->Header.AceSize);
    CHECK(ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE && ace->Mask == FILE_ALL_ACCESS &&
          FixedSid((PSID)&ace->SidStart, 5, 1, 18, 0));
}

static void ControlCreateAccess(const char *name)
{
    FILE_OBJECT file = {0};
    ACCESS_MASK desired = GENERIC_WRITE;
    KPROCESSOR_MODE mode = UserMode;
    UCHAR flags = 0;

    if (!strcmp(name, "kernel-write") || !strcmp(name, "kernel-max") ||
        !strncmp(name, "forced-", 7))
        mode = KernelMode;
    if (strstr(name, "-max")) desired = MAXIMUM_ALLOWED;
    if (!strncmp(name, "forced-", 7)) flags = SL_FORCE_ACCESS_CHECK;
    if (!strcmp(name, "deny-write") || !strcmp(name, "forced-write")) {
        CHECK(OpenControl(&file, NULL, desired, mode, flags) == STATUS_ACCESS_DENIED);
        CHECK(!file.FsContext && access_checks == 1);
    } else {
        CHECK(OpenControl(&file, NULL, desired, mode, flags) == STATUS_SUCCESS);
        if (flags) {
            CHECK(!file.FsContext && access_checks == 1);
        } else {
            CHECK(file.FsContext && !access_checks);
        }
    }
}

#ifdef RDCTOUCH_NT_CONTROL
typedef struct {
    PDEVICE_OBJECT device;
    UCHAR block[RDCH_ST_MAX_BLOCK];
    ULONG_PTR used;
    NTSTATUS status;
} STATUS_READER;

static VOID NTAPI StatusReader(PVOID context)
{
    STATUS_READER *reader = context;
    reader->status = Control(reader->device, RDCHCTL_STATUS, reader->block, 0,
                             sizeof(reader->block), &reader->used);
    SwitchToFiber(main_fiber);
}

#endif

#include "trdcdiag.c"
#include "trdcclass.c"

static UCHAR status_block[RDCH_ST_MAX_BLOCK];

static ULONG ReadStatus(USHORT rows)
{
    ULONG_PTR used;
    memset(status_block, 0xA5, sizeof(status_block));
    CHECK(Control(control_device, RDCHCTL_STATUS, status_block, 4,
                  sizeof(status_block), &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_ST_HEADER_SIZE + rows * RDCH_ST_ENTRY_SIZE);
    CHECK(rdch_get16(status_block) == RDCH_ST_VERSION);
    CHECK(rdch_get16(status_block + 2) == RDCH_ST_HEADER_SIZE);
    CHECK(rdch_get16(status_block + 4) == used);
    CHECK(rdch_get16(status_block + 6) == RDCH_ST_ENTRY_SIZE);
    CHECK(rdch_get16(status_block + 10) == rows);
    CHECK((rdch_get16(status_block + 8) & ~RDCH_ST_F_WITHHELD) == (RDCH_ST_F_STATUS | RDCH_ST_F_CAPTURE_ABI));
    CHECK(rdch_get32(status_block + 12));
    CHECK(status_block[used] == 0xA5);
    CHECK(level == PASSIVE_LEVEL && !g_SlotLock);
    return rdch_get32(status_block + 12);
}

static const UCHAR *StatusRow(unsigned index, ULONG id, USHORT kind, ULONG state, ULONG reason)
{
    const UCHAR *row = status_block + RDCH_ST_HEADER_SIZE + index * RDCH_ST_ENTRY_SIZE;
    CHECK(rdch_get32(row) == id && rdch_get32(row + 4));
    CHECK(rdch_get16(row + 8) == kind && !rdch_get16(row + 10));
    CHECK(rdch_get32(row + 12) == state);
    CHECK(rdch_get32(row + 16) == reason);
    CHECK(!rdch_get16(row + 20));
    CHECK(!(rdch_get16(row + 22) & ~(RDCH_ST_CAP_OPTIONAL_FIT | RDCH_ST_CAP_CAPTURE |
                                    RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET |
                                    RDCH_ST_CAP_CAPTURE_READY)));
    return row;
}

static UCHAR live_block[RDCH_LV_MAX_BLOCK];
static struct rdch_live_head live_head;
static struct rdch_live_row live_row[2];

/* The rows of an allowed answer; 0 for a withheld one. */
static unsigned ReadLive(void)
{
    ULONG_PTR used;
    unsigned i;
    memset(live_block, 0xA5, sizeof(live_block));
    memset(live_row, 0, sizeof(live_row));
    CHECK(Control(control_device, RDCHCTL_LIVE, live_block, 0, sizeof(live_block), &used) == STATUS_SUCCESS);
    CHECK(rdch_live_head(&live_head, live_block, (rdch_u32)used));
    CHECK(live_block[used] == 0xA5 && level == PASSIVE_LEVEL && !g_SlotLock && g_ControlGate.Header.SignalState);
    for (i = 0; i < live_head.count && i < 2; i++)
        CHECK(rdch_live_read(&live_row[i], live_block, (rdch_u32)used, i));
    return live_head.count;
}

/* Record 0047 for a panel with a pen. */
static void TestLive(void)
{
    const UCHAR finger[9] = {1, 100, 20, 1, 1}, lift[9] = {1};
    const UCHAR tip[] = {2, PEN_RANGE | PEN_TIP, 10, 20}, pen[] = {2, PEN_RANGE, 10, 20}, away[] = {2, 0, 10, 20};
    ULONG_PTR used;
    ULONG period, revision;
    int native;

#ifdef RDCTOUCH_NT_CONTROL
    test_shared.NtMajorVersion = 5;
    test_shared.NtMinorVersion = 1;
    test_shared.ActiveConsoleId = request_session = 7;
#endif
    InitDriver();
    screen_reports = hybrid_reports = TRUE;
    for (native = 0; native < 2; native++) {
        ticks += 100000000;
        native_mode = (BOOLEAN)native;
        AddTestDevice(&fdo, &hid, &extension);
        Pnp(IRP_MN_START_DEVICE);
        CHECK(Control(control_device, RDCHCTL_LIVE, live_block, 0, RDCH_LV_HEADER_SIZE - 1, &used) == STATUS_BUFFER_TOO_SMALL && !used);
        CHECK(!rdch_live.on || native);
        rdch_live.on = 0;
        Input(&extension, finger, sizeof(finger));
        Input(&extension, lift, sizeof(lift));
        CHECK(!extension.LiveTouch.screen.app && !extension.LiveTouch.screen_count.events);
#ifdef RDCTOUCH_NT_CONTROL
        request_session = 3;
        CHECK(!ReadLive() && (live_head.flags & RDCH_LV_F_WITHHELD) && !rdch_live.on);
        request_session = 7;
#endif
        CHECK(ReadLive() == 2 && live_head.period);
        period = live_head.period;
        CHECK(live_row[0].kind == RDCH_LV_KIND_SCREEN && live_row[1].kind == RDCH_LV_KIND_PEN && live_row[0].id == 1 && live_row[1].id == 1);
        CHECK(!(live_row[0].flags & RDCH_LV_S_DATA) && !live_row[0].contacts && !live_row[0].touches);
        CHECK(!(live_row[0].flags & RDCH_LV_S_NATIVE) == !native);
        ReadStatus(2);
        revision = ReadStatus(2);
        Input(&extension, finger, sizeof(finger));
        CHECK(ReadLive() == 2 && live_head.period == period);
        CHECK(live_row[0].contacts == 1 && live_row[0].touches == 1 && !live_row[0].lifts && (live_row[0].c[0].flags & RDCH_LV_C_TOUCH));
        CHECK(!live_row[1].contacts && !live_row[1].touches);
        CHECK(live_row[0].id == rdch_get32(status_block + RDCH_ST_HEADER_SIZE) &&
              live_row[0].generation == rdch_get32(status_block + RDCH_ST_HEADER_SIZE + 4));
        Input(&extension, lift, sizeof(lift));
        CHECK(ReadLive() == 2 && !live_row[0].contacts && live_row[0].touches == 1 && live_row[0].lifts == 1);
        CHECK(ReadStatus(2) == revision);
        /* A tap between two reads, and a pen that comes near without a touch. */
        Input(&extension, finger, sizeof(finger));
        Input(&extension, lift, sizeof(lift));
        Input(&extension, pen, sizeof(pen));
        CHECK(ReadLive() == 2 && live_row[0].touches == 2 && live_row[0].lifts == 2);
        CHECK(live_row[1].contacts == 1 && !live_row[1].c[0].flags && !live_row[1].touches);
        Input(&extension, tip, sizeof(tip));
        CHECK(ReadLive() == 2 && live_row[1].contacts == 1 && live_row[1].c[0].flags == RDCH_LV_C_TOUCH && live_row[1].touches == 1);
        Input(&extension, away, sizeof(away));
        CHECK(ReadLive() == 2 && !live_row[1].contacts && live_row[1].lifts == 1);
        CHECK(native || (live_row[0].sent_buttons == 0 && live_row[0].presses[0]));
        /* The program has gone: the next report ends it. */
        ticks += 1000 * 10000;
        Input(&extension, finger, sizeof(finger));
        CHECK(!rdch_live.on);
        CHECK(ReadLive() == 2 && live_head.period != period && !live_row[0].touches);
        /* It is touched, but no report came since: no place is told. */
        CHECK(!live_row[0].contacts && !(live_row[0].flags & RDCH_LV_S_CONTACTS));
        Input(&extension, lift, sizeof(lift));
#ifdef RDCTOUCH_NT_CONTROL
        period = live_head.period;
        test_shared.ActiveConsoleId = request_session = 8;
        Input(&extension, finger, sizeof(finger));
        CHECK(ReadLive() == 2 && live_head.period != period && !live_row[0].touches);
        Input(&extension, lift, sizeof(lift));
        change_status_console = TRUE;
        CHECK(!ReadLive() && !change_status_console && (live_head.flags & RDCH_LV_F_WITHHELD));
        test_shared.ActiveConsoleId = request_session = 7;
#endif
        if (!native) {
            ReadLive();
            extension.Capture.lease.value = 5;
            extension.Capture.renewed = extension.Capture.lease.stamp = extension.Capture.host->clock(extension.Capture.context);
            extension.CaptureEpochOwner = ConsoleEpoch(NULL);
            CHECK(ReadLive() == 2 && (live_row[0].flags & RDCH_LV_S_BUSY) && !(live_row[0].flags & RDCH_LV_S_CONTACTS));
            extension.Capture.lease.value = 0;
        }
        Pnp(IRP_MN_REMOVE_DEVICE);
    }
    native_mode = hybrid_reports = FALSE;
}

/* Record 0048. The answer's names, joined. */
static struct rdch_reload_head reload_head;
static char reload_names[256];

static void ReadReload(void)
{
    static UCHAR block[RDCH_RL_MAX_BLOCK];
    char name[RDCH_RL_NAME_SIZE];
    ULONG_PTR used;
    unsigned i;

    CHECK(Control(control_device, RDCHCTL_RELOAD, block, 0, sizeof(block), &used) == STATUS_SUCCESS);
    CHECK(rdch_reload_head(&reload_head, block, (rdch_u32)used));
    reload_names[0] = 0;
    for (i = 0; i < reload_head.waiting; i++) {
        CHECK(rdch_reload_read(name, block, (rdch_u32)used, i) == RDCH_RL_WAIT_DEVICE);
        strcat(reload_names, name);
    }
}

static NTSTATUS AskCalibration(void)
{
    UCHAR request[88] = {0};
    FILE_OBJECT file = {0};
    ULONG_PTR used;

    rdch_put16(request, 1);
    rdch_put32(request + 4, 1);
    rdch_put16(request + 12, RDCH_ST_KIND_SCREEN);
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    return ControlOnFile(control_device, &file, RDCHCTL_CAL_BEGIN, request, 24, sizeof(request), &used);
}

static NTSTATUS calibration_meanwhile;
static void CalibrationMeanwhile(void)
{
    calibration_meanwhile = AskCalibration();
}

static void FirstLeaves(void)
{
    RemoveEntryList(&extension.SnapshotLink);
}

static void TestReload(void)
{
    static DEVX other;
    const UCHAR finger[9] = {1, 100, 20, 1, 1}, lift[9] = {1};
    UCHAR small[RDCH_RL_HEADER_SIZE];
    ULONG_PTR used;
    ULONG step;

#ifdef RDCTOUCH_NT_CONTROL
    test_shared.NtMajorVersion = 5;
    test_shared.NtMinorVersion = 1;
    test_shared.ActiveConsoleId = request_session = 7;
#endif
    InitDriver();
    screen_reports = hybrid_reports = TRUE;
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    ReadReload();
    CHECK(!reload_head.changed && !reload_head.waiting && reload_head.groups == (RDCH_RL_G_TOUCH | RDCH_RL_G_DIRECTION | RDCH_RL_G_START));
    step = extension.Eng.cfg.scroll_step;
    /* a held finger stays while its settings do */
    Input(&extension, finger, sizeof(finger));
    CHECK(tw_engine_busy(&extension.Eng));
    ReadReload();
    CHECK(!reload_head.changed && tw_engine_busy(&extension.Eng));
    registry_scroll_step = step + 1;
    registry_rotation = 90;
    ReadReload();
    CHECK(reload_head.changed == 2 && !reload_head.waiting && extension.Eng.cfg.scroll_step == step + 1);
    CHECK(!tw_engine_busy(&extension.Eng) && !extension.Eng.buttons);
    Input(&extension, lift, sizeof(lift));
    ReadReload();
    CHECK(!reload_head.changed);
    registry_touch_enable = 0;
    ReadReload();
    CHECK(reload_head.changed == 1 && !extension.Enabled);
    registry_touch_enable = 1;
    ReadReload();
    CHECK(reload_head.changed == 1 && extension.Enabled);
    /* the descriptor was presented already: named until the old value is back */
    native_mode = TRUE;
    ReadReload();
    CHECK(!reload_head.changed && !strcmp(reload_names, "TouchNative") && reload_head.device == RDCH_RL_G_TOUCH && !extension.Native);
    ReadReload();
    CHECK(!strcmp(reload_names, "TouchNative"));
    native_mode = FALSE;
    ReadReload();
    CHECK(!reload_head.waiting && !reload_head.device);
    debug_level = 2;
    ReadReload();
    CHECK(reload_head.changed == 1 && g_Head.level == 2);
    debug_level = RDCH_UNKNOWN;
    ReadReload();
    CHECK(reload_head.changed == 1 && g_Head.level == RDCH_LEVEL_NORMAL);
    /* a value that cannot be read: nothing changes */
    config_fail_value = L"TouchRotation";
    registry_scroll_step = step + 2;
    CHECK(Control(control_device, RDCHCTL_RELOAD, small, 0, sizeof(small), &used) == STATUS_ACCESS_DENIED && !used);
    CHECK(extension.Eng.cfg.scroll_step == step + 1);
    config_fail_value = NULL;
    CHECK(Control(control_device, RDCHCTL_RELOAD, small, 4, sizeof(small), &used) == STATUS_INVALID_PARAMETER && !used);
    CHECK(Control(control_device, RDCHCTL_RELOAD, small, 0, sizeof(small) - 1, &used) == STATUS_BUFFER_TOO_SMALL && !used);
    extension.Capture.lease.value = 5;
    CHECK(Control(control_device, RDCHCTL_RELOAD, small, 0, sizeof(small), &used) == STATUS_DEVICE_BUSY && !used);
    extension.Capture.lease.value = 0;
    CHECK(extension.Eng.cfg.scroll_step == step + 1);
    /* a device that sleeps takes them all the same */
    extension.Powered = FALSE;
    registry_scroll_step = step;
    ReadReload();
    CHECK(reload_head.changed == 1 && extension.Eng.cfg.scroll_step == step);
    extension.Powered = TRUE;
    /* no calibration begins until every device has its settings */
    on_config_query = CalibrationMeanwhile;
    calibration_meanwhile = STATUS_SUCCESS;
    registry_scroll_step = step + 1;
    ReadReload();
    CHECK(calibration_meanwhile == STATUS_DEVICE_BUSY && !on_config_query && !extension.Capture.lease.value);
    CHECK(AskCalibration() != STATUS_DEVICE_BUSY);
    /* A second device, here a copy without a slot: its values cannot be read, and
     * the first keeps its own. Taking them reads nothing again. */
    other = extension;
    other.CaptureSlot = 0;
    InitializeListHead(&other.Reads);
    InitializeListHead(&other.PowerQueue);
    InsertTailList(&g_SnapshotDevices, &other.SnapshotLink);
    config_fail_value = L"TouchRotation";
    config_fail_after = 1;
    config_fail_seen = 0;
    registry_scroll_step = step + 2;
    CHECK(Control(control_device, RDCHCTL_RELOAD, small, 0, sizeof(small), &used) == STATUS_ACCESS_DENIED && !used);
    CHECK(config_fail_seen == 2 && extension.Eng.cfg.scroll_step == step + 1 && other.Eng.cfg.scroll_step == step + 1);
    config_fail_after = 100;
    config_fail_seen = 0;
    ReadReload();
    CHECK(config_fail_seen == 2 && extension.Eng.cfg.scroll_step == step + 2 && other.Eng.cfg.scroll_step == step + 2);
    /* The first device is gone while the second one's values are read: it is still found. */
    on_config_query = FirstLeaves;
    registry_scroll_step = step + 1;
    ReadReload();
    CHECK(!on_config_query && extension.Eng.cfg.scroll_step == step + 2 && other.Eng.cfg.scroll_step == step + 1);
    InsertTailList(&g_SnapshotDevices, &extension.SnapshotLink);
    config_fail_value = NULL;
    config_fail_after = 0;
    RemoveEntryList(&other.SnapshotLink);
    ReadReload();
    CHECK(extension.Eng.cfg.scroll_step == step + 1);
#ifdef RDCTOUCH_NT_CONTROL
    {
        FILE_OBJECT file = {0};
        CHECK(ControlOnFile(control_device, &file, RDCHCTL_RELOAD, small, 0, sizeof(small), &used) == STATUS_ACCESS_DENIED && !used);
    }
#endif
    CHECK(level == PASSIVE_LEVEL && !g_SlotLock);
    Pnp(IRP_MN_REMOVE_DEVICE);
    registry_scroll_step = registry_rotation = 0;
}

#ifdef RDCTOUCH_NT_CONTROL
static VOID NTAPI StatusRemove(PVOID context)
{
    (void)context;
    Pnp(IRP_MN_REMOVE_DEVICE);
    SwitchToFiber(main_fiber);
}

static void StatusDuringRemoval(void)
{
    STATUS_READER first = {0}, second = {0};
    PVOID a, b, removal;

    first.device = second.device = control_device;
    a = CreateFiber(0, StatusReader, &first);
    b = CreateFiber(0, StatusReader, &second);
    removal = CreateFiber(0, StatusRemove, NULL);
    CHECK(a && b && removal);
    if (!a || !b || !removal) return;

    pause_status_sample = status_gate_waiters = TRUE;
    SwitchToFiber(a);
    CHECK(!pause_status_sample && !g_ControlGate.Header.SignalState && !first.used);
    SwitchToFiber(b);
    SwitchToFiber(removal);
    CHECK(status_gate_waits == 2 && !first.used && !second.used);
    SwitchToFiber(a);
    CHECK(first.status == STATUS_SUCCESS && first.used == 64);
    SwitchToFiber(removal);
    if (g_Control) {
        /* The worker's termination stub returns to the main fiber. */
        CHECK(terminated);
        SwitchToFiber(removal);
    }
    CHECK(!g_Control && !control_device);
    SwitchToFiber(b);
    CHECK(second.status == STATUS_NO_SUCH_DEVICE && !second.used);
    status_gate_waiters = FALSE;
    DeleteFiber(a);
    DeleteFiber(b);
    DeleteFiber(removal);
}
#endif

#ifdef RDCTOUCH_NT_CONTROL
static VOID NTAPI HeldSessionCallback(PVOID Context)
{
    (void)Context;
    callback_held = TRUE;
    session_callback(&test_shared, &driver, RDC_SESSION_DISCONNECTED, NULL, NULL, 0);
    callback_held = FALSE;
    SwitchToFiber(main_fiber);
}

static VOID NTAPI UnloadDuringCallback(PVOID Context)
{
    Unload(Context);
    unload_finished = TRUE;
    SwitchToFiber(main_fiber);
}
#endif

static void TestStatus(void)
{
    static DEVICE_OBJECT other[RDCTCTL_SLOTS];
    static HID_DEVICE_EXTENSION other_hid[RDCTCTL_SLOTS];
    static DEVX other_x[RDCTCTL_SLOTS];
    const ULONG ready = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED;
    const ULONG activity = RDCH_ST_S_ACTIVITY_AVAILABLE, ready_reason = 0;
#ifdef RDCTOUCH_NT_CONTROL
    struct rdch_st_row producer[2];
    const UCHAR first[9] = {1, 100, 20, 1, 2};
    const UCHAR continuation[9] = {1};
    const UCHAR pen_up[] = {2, 0, 10, 20};
#endif
    const ULONG unavailable = RDCH_ST_R_ACTIVITY_UNAVAILABLE;
    const UCHAR finger[9] = {1, 100, 20, 1, 1};
    const UCHAR pen[] = {2, PEN_RANGE, 10, 20};
    ULONG_PTR used;
    ULONG generation, filled, revision;
    PDEVICE_OBJECT old;
    unsigned i;

#ifdef RDCTOUCH_NT_CONTROL
    ULONG withheld;
    test_shared.NtMajorVersion = 6;
    test_shared.NtMinorVersion = 1;
    test_shared.ActiveConsoleId = 7;
#endif

    CHECK(RDCHCTL_STATUS == 0x8D422050UL);
#ifdef RDCTOUCH_NT_CONTROL
    missing_session_export = TRUE;
#endif
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
#ifdef RDCTOUCH_NT_CONTROL
    request_session = test_shared.ActiveConsoleId;
    ReadStatus(1);
    CHECK(rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD);
    missing_session_export = FALSE;
    fail_session_registration = TRUE;
    ReadStatus(1);
    CHECK(rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD);
    fail_session_registration = FALSE;
    ReadStatus(1);
    CHECK(session_callback != NULL);
    test_shared.NtMajorVersion = 5;
    test_shared.NtMinorVersion = 0;
#endif
    CHECK(Control(control_device, RDCHCTL_GET_VERSION, status_block, 0,
                  sizeof(status_block), &used) == STATUS_SUCCESS);
    CHECK(rdch_get32(status_block + 4) & RDCHCAP_STATUS);
    CHECK(Control(control_device, RDCHCTL_GET_SNAPSHOT, status_block, 0,
                  sizeof(status_block), &used) == STATUS_BUFFER_TOO_SMALL);
    screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    revision = ReadStatus(1);
    generation = rdch_get32(StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity, ready_reason) + 4);
    memset(status_block, 0xA5, sizeof(status_block));
    CHECK(Control(control_device, RDCHCTL_STATUS, status_block, 0, 0, &used) ==
          STATUS_BUFFER_TOO_SMALL);
    CHECK(!used && status_block[0] == 0xA5);
    CHECK(Control(control_device, RDCHCTL_STATUS, status_block, 0, 15, &used) ==
          STATUS_BUFFER_TOO_SMALL);
    CHECK(!used && status_block[0] == 0xA5 && level == PASSIVE_LEVEL &&
          !g_SlotLock && !extension.Lock);
    CHECK(Control(control_device, RDCHCTL_STATUS, status_block, 0, 16, &used) == STATUS_SUCCESS);
    CHECK(used == 16 && rdch_get16(status_block + 4) == 40 &&
          rdch_get32(status_block + 12) == revision && status_block[used] == 0xA5);
    CHECK(Control(control_device, RDCHCTL_STATUS, status_block, 0, 39, &used) == STATUS_SUCCESS);
    CHECK(used == 16 && status_block[used] == 0xA5);
    CHECK(Control(control_device, RDCHCTL_STATUS, status_block, 0, 40, &used) == STATUS_SUCCESS);
    CHECK(used == 40 && status_block[used] == 0xA5);
    CHECK(ReadStatus(1) == revision);
#ifdef RDCTOUCH_NT_CONTROL
    request_session = 7;
    withheld = ReadStatus(1);
    CHECK(rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD);
    request_session = 0;
#endif
    Input(&extension, finger, sizeof(finger));
    CHECK(ReadStatus(1) != revision);
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity | RDCH_ST_S_TOUCHING, 0);
#ifdef RDCTOUCH_NT_CONTROL
    CHECK(ReadStatus(1) != withheld);
    request_session = 7;
    CHECK(ReadStatus(1) == withheld);
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity, ready_reason);
    test_shared.NtMinorVersion = 1;
    ReadStatus(1);
    CHECK(!(rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD));
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity, 0);
    Input(&extension, finger, sizeof(finger));
    ReadStatus(1);
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity | RDCH_ST_S_TOUCHING, 0);
#endif
    Pnp(IRP_MN_STOP_DEVICE);
    ReadStatus(1);
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT, unavailable);

    hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    ReadStatus(2);
    CHECK(rdch_get32(StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity, ready_reason) + 4) != generation);
    generation = rdch_get32(status_block + RDCH_ST_HEADER_SIZE + 4);
    CHECK(rdch_get32(StatusRow(1, 1, RDCH_ST_KIND_PEN, ready | activity, ready_reason) + 4) == generation);
    Input(&extension, pen, sizeof(pen));
    ReadStatus(2);
    StatusRow(1, 1, RDCH_ST_KIND_PEN, ready | activity |
              (activity ? RDCH_ST_S_PEN_IN_RANGE : 0), ready_reason);
#ifdef RDCTOUCH_NT_CONTROL
    request_session_status = STATUS_UNSUCCESSFUL;
    ReadStatus(2);
    CHECK(rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD);
    StatusRow(1, 1, RDCH_ST_KIND_PEN, ready | activity, 0);
    request_session_status = STATUS_SUCCESS;
    test_shared.ActiveConsoleId = request_session = 8;
    ReadStatus(2);
    CHECK(!(rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD));
    StatusRow(1, 1, RDCH_ST_KIND_PEN, ready | activity, ready_reason);
    Input(&extension, pen, sizeof(pen));
    ReadStatus(2);
    StatusRow(1, 1, RDCH_ST_KIND_PEN, ready | activity |
              (activity ? RDCH_ST_S_PEN_IN_RANGE : 0), ready_reason);
    change_status_console = TRUE;
    ReadStatus(2);
    CHECK(!change_status_console && (rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD));
    StatusRow(1, 1, RDCH_ST_KIND_PEN, ready | activity, 0);
    request_session = test_shared.ActiveConsoleId;
    Input(&extension, pen_up, sizeof(pen_up));
    Input(&extension, first, sizeof(first));
    ++test_shared.ActiveConsoleId;
    Input(&extension, continuation, sizeof(continuation));
    CHECK(extension.ActivityEpoch == 0);
    CHECK(StatusRows(&extension, 1, ConsoleEpoch(NULL), producer) == 2 &&
          !(producer[0].state & RDCH_ST_S_TOUCHING));
#endif
    extension.HaltStatus = STATUS_UNSUCCESSFUL;
    ReadStatus(2);
    StatusRow(1, 1, RDCH_ST_KIND_PEN,
              RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED | RDCH_ST_S_FAULT_OR_REFUSED,
              unavailable | RDCH_ST_R_DEVICE_FAULT);
    extension.HaltStatus = STATUS_SUCCESS;
    extension.ReadHalted = TRUE;
    ReadStatus(2);
    StatusRow(1, 1, RDCH_ST_KIND_PEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
              unavailable | RDCH_ST_R_DEVICE_FAULT);
    old = control_device;
#ifdef RDCTOUCH_NT_CONTROL
    StatusDuringRemoval();
#else
    Pnp(IRP_MN_REMOVE_DEVICE);
#endif

    AddTestDevice(&fdo, &hid, &extension);
    CHECK(Control(old, RDCHCTL_STATUS, status_block, 0, sizeof(status_block), &used) ==
          STATUS_NO_SUCH_DEVICE);
    CHECK(!used && !g_SlotLock && level == PASSIVE_LEVEL);
    ReadStatus(1);
    filled = rdch_get32(StatusRow(0, 1, RDCH_ST_KIND_REFUSAL, RDCH_ST_S_PRESENT, unavailable) + 4);
    CHECK(filled != generation);
    hybrid_reports = TRUE;
    native_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    {
        const ULONG native = ready | activity | RDCH_ST_S_NATIVE;
        const UCHAR lift[9] = {1};
        const UCHAR tip[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
        const UCHAR away[] = {2, 0, 10, 20};
#ifdef RDCTOUCH_NT_CONTROL
        RDC_SESSION_CONNECT connect = {0};
        test_shared.NtMajorVersion = 6;
        connect.SessionId = request_session = test_shared.ActiveConsoleId;
        connect.LocalSession = TRUE;
#endif
        ReadStatus(2);
        CHECK(rdch_get32(StatusRow(0, 1, RDCH_ST_KIND_SCREEN, native, 0) + 4) != filled);
        Input(&extension, finger, sizeof(finger));
        Input(&extension, tip, sizeof(tip));
        ReadStatus(2);
        StatusRow(0, 1, RDCH_ST_KIND_SCREEN, native | RDCH_ST_S_TOUCHING, 0);
        StatusRow(1, 1, RDCH_ST_KIND_PEN, native | RDCH_ST_S_TOUCHING | RDCH_ST_S_PEN_IN_RANGE, 0);
#ifdef RDCTOUCH_NT_CONTROL
        if (session_callback) {
            session_callback(&test_shared, &driver, RDC_SESSION_DISCONNECTED, NULL, NULL, 0);
            session_callback(&test_shared, &driver, RDC_SESSION_CONNECTED, NULL, &connect, sizeof(connect));
        }
        ReadStatus(2);
        StatusRow(0, 1, RDCH_ST_KIND_SCREEN, native, 0);
        StatusRow(1, 1, RDCH_ST_KIND_PEN, native, 0);
        Input(&extension, first, sizeof(first));
        if (session_callback)
            session_callback(&test_shared, &driver, RDC_SESSION_CONNECTED, NULL, &connect, sizeof(connect));
        Input(&extension, continuation, sizeof(continuation));
        ReadStatus(2);
        StatusRow(0, 1, RDCH_ST_KIND_SCREEN, native, 0);
        Input(&extension, finger, sizeof(finger));
        Input(&extension, tip, sizeof(tip));
#endif
        Input(&extension, lift, sizeof(lift));
        Input(&extension, pen, sizeof(pen));
        ReadStatus(2);
        StatusRow(0, 1, RDCH_ST_KIND_SCREEN, native, 0);
        StatusRow(1, 1, RDCH_ST_KIND_PEN, native | RDCH_ST_S_PEN_IN_RANGE, 0);
        Input(&extension, away, sizeof(away));
        ReadStatus(2);
        StatusRow(1, 1, RDCH_ST_KIND_PEN, native, 0);
#ifdef RDCTOUCH_NT_CONTROL
        callback_fiber = CreateFiber(0, HeldSessionCallback, NULL);
        unload_fiber = CreateFiber(0, UnloadDuringCallback, &driver);
        CHECK(callback_fiber && unload_fiber);
        SwitchToFiber(callback_fiber);
        CHECK(callback_held && !unload_finished);
        SwitchToFiber(unload_fiber);
        CHECK(callback_held && !unload_finished && session_unregistrations == 1);
        SwitchToFiber(callback_fiber);
        CHECK(!callback_held && !unload_finished);
        SwitchToFiber(unload_fiber);
        CHECK(unload_finished && !session_callback && session_unregistrations == 1);
        DeleteFiber(callback_fiber);
        DeleteFiber(unload_fiber);
#endif
    }
    hybrid_reports = FALSE;
    Pnp(IRP_MN_STOP_DEVICE);
    ReadStatus(2);
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_NATIVE, unavailable);
    StatusRow(1, 1, RDCH_ST_KIND_PEN, RDCH_ST_S_PRESENT | RDCH_ST_S_NATIVE, unavailable);
    Pnp(IRP_MN_START_DEVICE);
    Pnp(IRP_MN_STOP_DEVICE);
    native_mode = FALSE;
    for (i = 0; i < RDCTCTL_SLOTS; i++) {
        AddTestDevice(&other[i], &other_hid[i], &other_x[i]);
        registry_touch_enable = i != 1;
        PnpDevice(&other[i], IRP_MN_START_DEVICE);
        if (!i) {
            ReadStatus(2);
            StatusRow(0, 1, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_NATIVE, unavailable);
            StatusRow(1, 2, RDCH_ST_KIND_SCREEN, ready | activity, ready_reason);
        }
        PnpDevice(&other[i], IRP_MN_STOP_DEVICE);
    }
    ReadStatus(RDCTCTL_SLOTS);
    for (i = 1; i < RDCTCTL_SLOTS; i++)
        if (i == 2)
            StatusRow(i, i + 1, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
                      unavailable | RDCH_ST_R_MANUAL_OFF | RDCH_ST_R_BINDING_REFUSED);
        else
            StatusRow(i, i + 1, RDCH_ST_KIND_SCREEN, RDCH_ST_S_PRESENT, unavailable);
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    ReadStatus(RDCTCTL_SLOTS - 1);
    CHECK(rdch_get32(status_block + RDCH_ST_HEADER_SIZE) == 2);
    for (i = 0; i < RDCTCTL_SLOTS - 1; i++) PnpDevice(&other[i], IRP_MN_REMOVE_DEVICE);
    ReadStatus(0);
    Pnp(IRP_MN_REMOVE_DEVICE);
    PnpDevice(&other[RDCTCTL_SLOTS - 1], IRP_MN_REMOVE_DEVICE);
#ifndef RDCTOUCH_NT_CONTROL
    hosted_terminal_suite = TRUE;
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, finger, sizeof(finger));
    ReadStatus(1);
    CHECK((rdch_get16(status_block + 8) & RDCH_ST_F_WITHHELD) && product_reads == 1);
    StatusRow(0, 1, RDCH_ST_KIND_SCREEN, ready | activity, 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
#endif
    CHECK(!allocs);
}

/* Every open shape against both functions that need the write mark. */
#ifdef RDCTOUCH_NT_CONTROL
static void ControlAccessMatrix(void)
{
    static const struct {
        ACCESS_MASK original, desired;
        BOOLEAN write;                  /* the caller asked for write by name */
        BOOLEAN mark;                   /* a caller with full access gets the mark */
    } shape[] = {
        { FILE_WRITE_DATA, FILE_WRITE_DATA, TRUE, TRUE },
        { FILE_WRITE_DATA, 0, TRUE, TRUE },
        { FILE_READ_DATA | FILE_WRITE_DATA, FILE_READ_DATA, TRUE, TRUE },
        { GENERIC_WRITE, GENERIC_WRITE, TRUE, TRUE },
        { GENERIC_WRITE, 0, TRUE, TRUE },
        { GENERIC_READ | GENERIC_WRITE, FILE_READ_DATA, TRUE, TRUE },
        { GENERIC_ALL, GENERIC_ALL, TRUE, TRUE },
        { GENERIC_ALL, 0, TRUE, TRUE },
        { MAXIMUM_ALLOWED, MAXIMUM_ALLOWED, FALSE, TRUE },
        { MAXIMUM_ALLOWED, 0, FALSE, TRUE },
        { GENERIC_READ, GENERIC_READ, FALSE, FALSE },
        { GENERIC_READ, 0, FALSE, FALSE }
    };
    enum { ADMIN, USER, KERNEL, FORCED_ADMIN, FORCED_USER,
           USER_NO_STATE, FORCED_NO_STATE, KERNEL_NO_STATE, CALLERS };
    unsigned caller, i, rows = 0;

    debug_level = 1;            /* Set level accepts the stored level only. */
    Pnp(IRP_MN_START_DEVICE);
    for (caller = 0; caller < CALLERS; caller++) {
        BOOLEAN forced = caller == FORCED_ADMIN || caller == FORCED_USER || caller == FORCED_NO_STATE;
        BOOLEAN kernel = forced || caller == KERNEL || caller == KERNEL_NO_STATE;
        BOOLEAN state = caller != USER_NO_STATE && caller != FORCED_NO_STATE && caller != KERNEL_NO_STATE;
        BOOLEAN full = caller == ADMIN || caller == FORCED_ADMIN || caller == KERNEL || caller == KERNEL_NO_STATE;
        for (i = 0; i < sizeof(shape) / sizeof(shape[0]); i++, rows++) {
            /* A mark left in the file object must not survive the create. */
            FILE_OBJECT file = {0};
            CTL_PACKET cmd;
            ULONG_PTR used;
            NTSTATUS expected = STATUS_SUCCESS, served;
            BOOLEAN mark = full && shape[i].mark;
            file.FsContext = (PVOID)&g_WriteOpen;
            if (caller == USER_NO_STATE || caller == FORCED_NO_STATE) expected = STATUS_ACCESS_DENIED;
            else if (!full && shape[i].write) expected = STATUS_ACCESS_DENIED;
            /* Only here does the remaining access decide. */
            if (caller == KERNEL_NO_STATE)
                mark = (shape[i].desired & (FILE_WRITE_DATA | GENERIC_WRITE | GENERIC_ALL | MAXIMUM_ALLOWED)) != 0;
            CHECK(OpenControlState(&file, caller == ADMIN || caller == FORCED_ADMIN ||
                                   caller == FORCED_NO_STATE || caller == USER_NO_STATE ? &admin_token : NULL,
                                   state, shape[i].original, shape[i].desired,
                                   kernel ? KernelMode : UserMode,
                                   (UCHAR)(forced ? SL_FORCE_ACCESS_CHECK : 0)) == expected);
            CHECK((file.FsContext == (PVOID)&g_WriteOpen) == mark && (mark || !file.FsContext));
            served = mark ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
            rdch_put32(diag_buf, 1);
            CHECK(ControlOnFile(control_device, &file, RDCHCTL_SET_LEVEL, diag_buf, 4, 0, &used) == served);
            InitCommand(&cmd, TWC_MARK);
            CHECK(ControlOnFile(control_device, &file, IOCTL_RDCTCTL_COMMAND, &cmd,
                                sizeof(cmd.hdr) + sizeof(cmd.data.cmd), sizeof(cmd.hdr), NULL) == served);
        }
    }
    printf("access matrix: %u opens\n", rows);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

#endif

static void CancelQueuedRead(BOOLEAN drain)
{
    TEST_IRP read;
    UCHAR report[32];
    struct tw_out out = {0};
    PDRIVER_CANCEL cancel;
    LIST_ENTRY disconnected;
    ULONG before;
    KIRQL old;

    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    before = completed;
    CHECK(extension.Outstanding == 3);
    /* Cancellation claims the IRP before it can take the device lock. */
    cancel = IoSetCancelRoutine(&read.irp, NULL);
    CHECK(cancel == ReadCancel);
    read.irp.Cancel = TRUE;
    read.irp.CancelIrql = PASSIVE_LEVEL;
    if (drain) {
        Emit(&extension, &out);
        Drain(&extension);
        CHECK(extension.Qh != extension.Qt);
    } else {
        InitializeListHead(&disconnected);
        KeAcquireSpinLock(&extension.Lock, &old);
        TakeReads(&extension, &disconnected);
        KeReleaseSpinLock(&extension.Lock, old);
        CompleteDisconnectedReads(&extension, &disconnected);
    }
    CHECK(IsListEmpty(&extension.Reads) && completed == before && extension.Outstanding == 3);
    read.irp.CancelIrql = AcquireCancelLock();
    cancel(&fdo, &read.irp);
    CHECK(completed == before + 1 && last_completed == &read.irp);
    CHECK(read.irp.IoStatus.Status == STATUS_CANCELLED && !read.irp.IoStatus.Information);
    CHECK(extension.Outstanding == 2 && IsListEmpty(&extension.Reads));
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!extension.Outstanding && extension.Idle.Header.SignalState);
}

static PIRP idle_cancel_irp;

static void CancelDuringIdleWait(void)
{
    unsigned before = completed;
    on_idle_wait = NULL;
    CHECK(level == PASSIVE_LEVEL && extension.Outstanding == 1);
    idle_cancel_irp->CancelIrql = AcquireCancelLock();
    ReadCancel(&fdo, idle_cancel_irp);
    CHECK(completed == before + 1 && last_completed == idle_cancel_irp);
    CHECK(idle_cancel_irp->IoStatus.Status == STATUS_CANCELLED);
    /* Only the IRQL change and the return may follow the final release. */
    CHECK(extension.Idle.Header.SignalState && last_release_raised);
    CHECK(level == PASSIVE_LEVEL && !g_DiagLock);
}

static void CancelLastRelease(void)
{
    TEST_IRP read;
    UCHAR report[32];

    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(IoSetCancelRoutine(&read.irp, NULL) == ReadCancel);
    read.irp.Cancel = TRUE;
    read.irp.CancelIrql = PASSIVE_LEVEL;
    idle_cancel_irp = &read.irp;
    on_idle_wait = CancelDuringIdleWait;
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!on_idle_wait && !extension.Outstanding);
}

static int TestControl(const char *name)
{
    CHECK(sizeof(struct rdctctl_header) == 16 && RDCTCTL_VERSION == 1);
    CHECK(IOCTL_RDCTCTL_INFO == 0x8D422040UL && IOCTL_RDCTCTL_COMMAND == 0x8D42A044UL &&
          IOCTL_RDCTCTL_CONTACTS == 0x8D422048UL && IOCTL_RDCTCTL_GETCFG == 0x8D42204CUL);
    omit_class_cleanup = !strcmp(name, "missing");
    test_routing = !strcmp(name, "routing") || omit_class_cleanup;
    fail_device = !strcmp(name, "no-device");
    fail_link = !strcmp(name, "no-link");
    if (!strcmp(name, "unknown-command") || !strcmp(name, "unknown-feature")) debug_level = 2;
    fail_security_open = !strcmp(name, "no-security-open");
    fail_security_set = !strcmp(name, "no-security-set");
    /* The pre-security driver does not call these stubs. */
    (void)CreateSecurity;
    (void)CreateAcl;
    (void)AddAce;
    (void)SetOwner;
    (void)SetGroup;
    (void)SetDacl;
    (void)OpenControlObject;
    (void)SetSecurity;
    (void)MapGenericMask;
    (void)LockSubject;
    (void)UnlockSubject;
    (void)CheckAccess;
    (void)FreePrivileges;
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    if (!strcmp(name, "cancel-drain")) CancelQueuedRead(TRUE);
    else if (!strcmp(name, "cancel-take")) CancelQueuedRead(FALSE);
    else if (!strcmp(name, "cancel-last-release")) CancelLastRelease();
    else if (!strcmp(name, "lifetime")) ControlLifetime();
    else if (test_routing) ControlRouting();
    else if (!strcmp(name, "secure-open")) CHECK(control_characteristics & FILE_DEVICE_SECURE_OPEN);
    else if (!strcmp(name, "open-subname")) ControlOpen();
    else if (!strcmp(name, "get-config")) ControlGetConfig();
    else if (!strcmp(name, "deny-setcfg")) ControlDenied(TWC_SETCFG, FALSE);
    else if (!strcmp(name, "deny-log")) ControlDenied(TWC_LOG, FALSE);
    else if (!strcmp(name, "deny-feature-setcfg")) ControlDenied(TWC_SETCFG, TRUE);
    else if (!strcmp(name, "deny-feature-log")) ControlDenied(TWC_LOG, TRUE);
    else if (!strcmp(name, "commands")) ControlCommands();
    else if (!strcmp(name, "contacts-after-halt")) ControlAfterHalt(FALSE);
    else if (!strcmp(name, "command-after-halt")) ControlAfterHalt(TRUE);
    else if (!strcmp(name, "unknown-command")) ControlOpcode(FALSE);
    else if (!strcmp(name, "unknown-feature")) ControlOpcode(TRUE);
    else if (!strcmp(name, "parity")) ControlParity();
    else if (!strcmp(name, "refusals")) ControlRefusals();
    else if (!strcmp(name, "rundown")) ControlRundown();
    else if (!strcmp(name, "descriptor")) ControlDescriptor();
#ifdef RDCTOUCH_NT_CONTROL
    else if (!strcmp(name, "access-matrix")) ControlAccessMatrix();
#endif
    else if (!strncmp(name, "original-", 9)) ControlOriginalAccess(name);
    else if (!strcmp(name, "deny-write") || !strncmp(name, "kernel-", 7) ||
             !strncmp(name, "forced-", 7)) ControlCreateAccess(name);
    else if (fail_device || fail_link || fail_security_open || fail_security_set) ControlFailure();
    else CHECK(0);
    printf("RESULT trdcctl %s PASS\n", name);
    return 0;
}

static void TestDeviceParameters(const char *name)
{
    static DEVX other;
    static DEVICE_OBJECT second;
    static HID_DEVICE_EXTENSION second_hid;
    BOOLEAN hosted_nt = !strcmp(name, "hosted-settings");
    hosted_95 = !strcmp(name, "hosted-95-settings");
    distinct_settings = TRUE;
    if (hosted_nt) InitDriver();
#ifndef RDCTOUCH_NT_CONTROL
    else if (hosted_95) InitDriverPath(HOST95_CLASSES_WIDE L"Touch\\0000");
#endif
    else InitDriverPath(L"System\\CurrentControlSet\\Services\\Class\\HID\\0001");
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Cfg.scroll_step == 2400);
    Pnp(IRP_MN_STOP_DEVICE);

    AddTestDeviceOnPdo(&second, &second_hid, &other, &second_pdo);
    PnpDevice(&second, IRP_MN_START_DEVICE);
    CHECK(other.Cfg.scroll_step == (hosted_nt ? 2400 : 3600));
    CHECK(settings_keys == settings_closes);
    CHECK(hosted_nt ? settings_keys == 0 : settings_keys >= 4);
    PnpDevice(&second, IRP_MN_STOP_DEVICE);
    PnpDevice(&second, IRP_MN_REMOVE_DEVICE);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}

#ifndef RDCTOUCH_NT_CONTROL
static struct tw_out *Emitted(tw_u8 keys, int wheel, int hwheel)
{
    struct tw_out out;
    ULONG slot = extension.Qh;
    RtlZeroMemory(&out, sizeof(out));
    out.flags = TW_OUT_REL;
    out.keys = keys;
    out.wheel = (tw_s16)wheel;
    out.hwheel = (tw_s16)hwheel;
    Emit(&extension, &out);
    return &extension.Q[slot];
}

static void PendRead(TEST_IRP *read, UCHAR *report)
{
    RtlZeroMemory(report, TOUCH_ABSOLUTE_BYTES);
    (void)Ioctl(read, IOCTL_HID_READ_REPORT, report, TOUCH_ABSOLUTE_BYTES, 0);
}

static BOOLEAN AtRest(const UCHAR *report)
{
    return report[0] == 3 && !report[1] && !report[2] && !report[3] && !report[4] && !report[5];
}

/* What MOUHID and others ask of the absolute collection. */
static DEVICE_OBJECT mouse_pdo;
static PVOID mouse_ext[16];
static FILE_OBJECT mouse_file, raw_file, more_files[MOUSE_READERS];
static ULONG mouse_entries = 11;
static NTSTATUS mouse_status;
static UCHAR mouse_major;
static void (*during_read)(void);

static NTSTATUS NTAPI MouseClass(PDEVICE_OBJECT d, PIRP irp)
{
    CHECK(d == &mouse_pdo && IoGetCurrentIrpStackLocation(irp)->MajorFunction == mouse_major);
    CHECK(!extension.Lock && level == PASSIVE_LEVEL);
    if (during_read) during_read();
    return mouse_status;
}

static void MouseCall(UCHAR major, PFILE_OBJECT file, ULONG length, NTSTATUS status)
{
    TEST_IRP packet;
    PDRIVER_DISPATCH before = g_ClassDispatch[major];
    PIO_STACK_LOCATION sp = &packet.stack[1];
    RtlZeroMemory(&packet, sizeof(packet));
    packet.irp.Tail.Overlay.CurrentStackLocation = sp;
    sp->MajorFunction = mouse_major = major;
    sp->FileObject = file;
    sp->Parameters.Read.Length = length;
    mouse_pdo.DeviceType = FILE_DEVICE_UNKNOWN;
    mouse_pdo.DeviceExtension = mouse_ext;
    mouse_pdo.Size = (USHORT)(sizeof(mouse_pdo) + mouse_entries * sizeof(PVOID));
    mouse_status = status;
    g_ClassDispatch[major] = MouseClass;
    CHECK(DispatchControl(&mouse_pdo, &packet.irp) == status);
    g_ClassDispatch[major] = before;
}

static void MouseReads(PFILE_OBJECT file, ULONG length, NTSTATUS status)
{
    mouse_ext[10] = extension.ClassExt;
    MouseCall(IRP_MJ_READ, file, length, status);
}

static void TouchDuringRead(void)
{
    struct tw_out touch;
    during_read = NULL;
    RtlZeroMemory(&touch, sizeof(touch));
    touch.flags = TW_OUT_ABS;
    touch.x = touch.y = 300;
    Emit(&extension, &touch);
    Drain(&extension);
}

static void AtDispatch(PIRP irp)
{
    (void)irp;
    if (extension.Draining && g_DeviceParameters && !g_HostUnknown) CHECK(level == DISPATCH_LEVEL);
}

/* VMOUSE keeps the event of the last absolute report, so two reports at rest
   follow a touch, but not at once, and none while a button is held or without a
   read of HID. */
static void TestRestAfterTouch(BOOLEAN after)
{
    UCHAR report[TOUCH_ABSOLUTE_BYTES];
    struct tw_out touch;
    TEST_IRP read;
    int way, n;

    for (n = 0; n < 4 && gesture_timed; n++) RunDpc();
    CHECK(!gesture_timed && extension.Qh == extension.Qt && !on_complete);
    on_complete = AtDispatch;
    for (way = 0; way < 4; way++) {
        extension.GestureOwner = 1;
        RtlZeroMemory(&touch, sizeof(touch));
        touch.flags = TW_OUT_ABS;
        touch.x = touch.y = 300;
        touch.buttons = TW_BTN_LEFT;
        Emit(&extension, &touch);
        PendRead(&read, report);
        CHECK(report[0] == 1 && report[1] == TW_BTN_LEFT);
        if (extension.ReportPending) PendRead(&read, report);
        PendRead(&read, report);
        MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        CHECK(!report[0] && !gesture_timed);            /* held */
        if (way == 1) ResetReports(&extension, FALSE);  /* the engine lets go in silence */
        else if (way == 2) ResetCaptureCollection(&extension, 0);
        else {
            touch.buttons = 0;
            Emit(&extension, &touch);
        }
        CHECK((extension.Releases == RELEASE_ABS) == (way == 1 || way == 2));
        if (extension.Releases) extension.PositionRest = 0;     /* paid under the finger; owed again now */
        Drain(&extension);
        CHECK(report[0] == 1 && !report[1]);
        if (extension.ReportPending) PendRead(&read, report);
        CHECK(!gesture_timed);                          /* nobody reads */
        for (n = 0; n < 2; n++) {
            if (n && way == 1) {        /* the tick comes while HID does not read */
                RunDpc();
                CHECK(extension.Qh == extension.Qt && extension.PositionRest == 1);
                (void)Ioctl(&read, IOCTL_HID_READ_REPORT, report, 2, 0);
                CHECK(read.irp.IoStatus.Status == STATUS_BUFFER_TOO_SMALL);
                CHECK(extension.Qh == extension.Qt && !extension.ReportPending && extension.PositionRest == 1);
                PendRead(&read, report);
                CHECK(AtRest(report) && gesture_timed);
                break;
            }
            PendRead(&read, report);
            CHECK(!report[0] && (gesture_timed != NULL) == (after && n));
            if (!after) break;
            if (n) RunDpc();
            else {          /* first the release must be with VMOUSE */
                if (!way) MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_SUCCESS);
                MouseReads(&mouse_file, TOUCH_RELATIVE_BYTES, STATUS_PENDING);
                MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_SUCCESS);  /* it held one more */
                mouse_entries = 10;             /* the FDO's address lies past the end */
                MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
                mouse_entries = 11;
                if (way == 3)       /* another reader has taken all, MOUHID has not */
                    MouseReads(&raw_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
                MouseCall(IRP_MJ_CLOSE, &raw_file, 0, STATUS_SUCCESS);
                mouse_ext[10] = &mouse_pdo;
                MouseCall(IRP_MJ_READ, &mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);  /* another device's */
                if (way == 2) {     /* HID got one while the read was on its way */
                    during_read = TouchDuringRead;
                    MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
                    CHECK(report[0] == 1 && !report[1]);
                    if (extension.ReportPending) PendRead(&read, report);
                    PendRead(&read, report);
                }
                CHECK(!report[0] && !gesture_timed && extension.Qh == extension.Qt);
                MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
            }
            CHECK(AtRest(report));
            CHECK(gesture_timed);       /* no other one before a tick */
        }
        if (after) {
            RunDpc();
            PendRead(&read, report);
        }
        CHECK(!report[0] && !gesture_timed && !extension.PositionRest);
        /* the read that waits takes the first report of the next round */
        Emit(&extension, &touch);
        Drain(&extension);
        CHECK(report[0]);
        extension.PositionRest = 0;
        extension.ReportPending = FALSE;
        for (n = 0; n < 4 && gesture_timed; n++) RunDpc();
        CHECK(!gesture_timed);
    }
    extension.GestureOwner = 0;
    on_complete = NULL;
    if (after) {
        /* The first goes out at once when the one that held it back closes, and
           the second waits for one that comes in between. */
        extension.GestureOwner = 1;
        Emit(&extension, &touch);
        PendRead(&read, report);
        if (extension.ReportPending) PendRead(&read, report);
        PendRead(&read, report);
        MouseReads(&raw_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        MouseCall(IRP_MJ_CLOSE, &raw_file, 0, STATUS_SUCCESS);
        MouseReads(&more_files[0], TOUCH_ABSOLUTE_BYTES, STATUS_SUCCESS);     /* in its place */
        MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        CHECK(!report[0]);
        MouseCall(IRP_MJ_CLOSE, &more_files[0], 0, STATUS_SUCCESS);
        CHECK(AtRest(report));
        PendRead(&read, report);
        MouseReads(&raw_file, TOUCH_ABSOLUTE_BYTES, STATUS_SUCCESS);
        RunDpc();
        CHECK(!report[0] && extension.PositionRest == 1);
        MouseReads(&raw_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        CHECK(AtRest(report) && !extension.PositionRest);
        RunDpc();
        MouseCall(IRP_MJ_CLOSE, &raw_file, 0, STATUS_SUCCESS);
        extension.GestureOwner = 0;
        /* One reader more than there is room for: nothing is sure again. */
        for (n = 0; n < MOUSE_READERS; n++) MouseReads(&more_files[n], TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        CHECK(extension.ReadersFull && !AllTaken(&extension));
        for (n = 0; n < MOUSE_READERS; n++) MouseCall(IRP_MJ_CLOSE, &more_files[n], 0, STATUS_SUCCESS);
        MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        CHECK(!AllTaken(&extension));
        MouseCall(IRP_MJ_CLOSE, &mouse_file, 0, STATUS_SUCCESS);
        extension.ReadersFull = FALSE;
        CHECK(!AllTaken(&extension));           /* nobody reads */
        extension.TouchCount = 0;
        CHECK(AllTaken(&extension));            /* and nothing was given */
        extension.ReadersFull = TRUE;
        CHECK(!AllTaken(&extension));
        extension.ReadersFull = FALSE;
    }
    for (n = 0; n < MOUSE_READERS; n++) CHECK(!extension.Reader[n].File);
}

/* The descriptor HID gets: the built one, on Me with the relative collection
   out of the mouse class unless the device itself moves relatively. */
static void CheckUp(const DEVX *X, int unclaimed)
{
    UCHAR want[512];
    unsigned n = TouchBuildDescriptor(want, sizeof(want)), i, differ = 0, at = 0;

    /* the built descriptor and the vendor collection, nothing shorter */
    CHECK(n && X->Up && X->VendorUp && X->UpLen == n + sizeof(g_Vendor));
    CHECK(!memcmp(X->Up + n, g_Vendor, sizeof(g_Vendor)));
    for (i = 0; i < n; i++)
        if (X->Up[i] != want[i]) { differ++; at = i; }
    CHECK(differ == (unsigned)unclaimed);
    if (unclaimed && differ == 1)
        CHECK(at >= 3 && at + 4 < n && want[at] == 0x02 && !X->Up[at] && X->Up[at - 1] == 0x09 &&
              X->Up[at + 3] == 0x85 && X->Up[at + 4] == TOUCH_REPORT_RELATIVE);
}

static void CheckMouseCollections(DEVX *X, BOOLEAN me)
{
    /* a screen alone, then with a pen, a touch pad, a relative mouse and an
       absolute one beside it */
    static const int apps[] = { 0, TW_APP_PEN, TW_APP_TOUCHPAD, TW_APP_MOUSE, TW_APP_MOUSE };
    static const int moves[] = { 0, 0, 0, 1, 0 };
    static const int relative[] = { 0, 0, 1, 1, 0 };
    struct tw_hid saved = X->Hid;
    int i;

    for (i = 0; i < 5; i++) {
        X->Hid = saved;
        X->Hid.ndigi = apps[i] ? 2 : 1;
        X->Hid.d[0].app = TW_APP_TOUCHSCREEN;
        X->Hid.d[0].rel = 0;
        X->Hid.d[1].app = (tw_u8)apps[i];
        X->Hid.d[1].rel = (tw_u8)moves[i];
        ExFreePool(X->Up);
        X->Up = NULL;
        CHECK(NT_SUCCESS(BuildUp(X)));
        CheckUp(X, me && !relative[i]);
    }
    X->Hid = saved;
    ExFreePool(X->Up);
    X->Up = NULL;
    CHECK(NT_SUCCESS(BuildUp(X)));
}

/* What the HID mouse path of each host gets for a right and a middle button
   and for a wheel step: 98 and 98 SE have a form of their own. */
static void ScreenQueue(tw_u8 flags, int x, int y, tw_u8 buttons, int wheel, tw_u8 keys)
{
    struct tw_out *out = &extension.Q[extension.Qh];
    RtlZeroMemory(out, sizeof(*out));
    out->flags = flags;
    out->x = (tw_u16)x;
    out->y = (tw_u16)y;
    out->dx = (short)(flags == TW_OUT_REL ? x : 0);
    out->dy = (short)(flags == TW_OUT_REL ? y : 0);
    out->buttons = buttons;
    out->wheel = (short)wheel;
    out->keys = keys;
    extension.ReportOwner[extension.Qh] = 0;
    extension.Qh = (extension.Qh + 1) % QLEN;
}

static BOOLEAN ScreenSaw(unsigned long absolute, long x, long y, unsigned long buttons)
{
    return s95_last.absolute == absolute && s95_last.x == x && s95_last.y == y &&
           s95_last.buttons == buttons;
}

/* Windows 95 (record 0040): with RDCHID.VXD there the HID class is given no
   pointer collection, and every pointer report goes to the VxD. */
static void TestScreen95(const char *name)
{
    UCHAR report[TOUCH_KEYBOARD_BYTES];
    TEST_IRP read, power;
    unsigned keyboard = TouchBuildKeyboardDescriptor(NULL, 0);
    BOOLEAN absent = !strcmp(name, "screen-95-absent"), refused = !strcmp(name, "screen-95-refused");
    BOOLEAN other = !strcmp(name, "screen-95-other-host");

    hosted_95 = !other;
    s95_present = !absent;
    s95_refuses_open = refused;
    if (other) InitDriverPath(L"System\\CurrentControlSet\\Services\\Class\\HID\\0001");
    else InitDriverPath(HOST95_CLASSES_WIDE L"Touch\\0000");
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    if (absent || refused || other) {
        CHECK(!extension.ScreenRoute && !s95_opens && !s95_reports);
        CHECK(!other || !s95_queries);
        CHECK(extension.UpLen > TouchBuildDescriptor(NULL, 0) - 1);
        Pnp(IRP_MN_STOP_DEVICE);
        Pnp(IRP_MN_REMOVE_DEVICE);
        CHECK(!allocs && !s95_closes);
        return;
    }
    CHECK(extension.ScreenRoute && s95_opens == 1 && s95_open_id);
    CHECK(extension.UpLen == keyboard || extension.UpLen == keyboard + sizeof(g_Vendor));

    /* No read of HID's is needed for a pointer report. */
    ScreenQueue(TW_OUT_ABS, 200, 400, TW_BTN_LEFT, -2, 0);
    Drain(&extension);
    CHECK(s95_reports == 1 && ScreenSaw(1, 200, 400, TW_BTN_LEFT) && s95_last.dz == -2);
    CHECK(extension.Qh == extension.Qt && !extension.ReportPending &&
          extension.LastPointer[0].buttons == TW_BTN_LEFT);

    /* Every report carries the whole button level. */
    ScreenQueue(TW_OUT_REL, 3, -4, TW_BTN_LEFT | TW_BTN_RIGHT, 0, 0);
    Drain(&extension);
    CHECK(s95_reports == 2 && ScreenSaw(0, 3, -4, TW_BTN_LEFT | TW_BTN_RIGHT));

    /* Busy: nothing is taken and a tick later it is asked again. */
    s95_answer = HID_SCREEN_BUSY;
    ScreenQueue(TW_OUT_ABS, 500, 600, 0, 0, 0);
    ScreenQueue(TW_OUT_ABS, 700, 800, TW_BTN_LEFT, 0, 0);
    Drain(&extension);
    CHECK(s95_reports == 3 && extension.ReportPending && gesture_timed &&
          !extension.LastPointer[0].buttons &&
          extension.LastPointer[1].buttons == (TW_BTN_LEFT | TW_BTN_RIGHT));
    s95_answer = HID_SCREEN_OK;
    RunDpc();
    CHECK(s95_reports == 5 && ScreenSaw(1, 700, 800, TW_BTN_LEFT) &&
          !extension.LastPointer[1].buttons &&
          !extension.ReportPending && extension.Qh == extension.Qt);

    /* A key goes through HID first, then its pointer report to the VxD. */
    ScreenQueue(TW_OUT_ABS, 900, 1000, TW_BTN_LEFT, 0, TW_KEY_CTRL);
    Drain(&extension);
    CHECK(s95_reports == 5);
    (void)Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
    CHECK(read.irp.IoStatus.Information == TOUCH_KEYBOARD_BYTES && report[0] == TOUCH_REPORT_KEYBOARD);
    CHECK(s95_reports == 6 && ScreenSaw(1, 900, 1000, TW_BTN_LEFT));

    /* A relative report holds the button, and one release ends it. */
    ScreenQueue(TW_OUT_REL, 1, 1, TW_BTN_LEFT, 0, TW_KEY_CTRL);
    Drain(&extension);
    extension.Releases = RELEASE_REL;
    Drain(&extension);
    CHECK(s95_reports == 8 && ScreenSaw(0, 0, 0, 0) && !extension.Releases &&
          !extension.LastPointer[0].buttons && !extension.LastPointer[1].buttons);

    /* A full queue behind a busy VxD drops moves, not button changes. */
    s95_answer = HID_SCREEN_BUSY;
    ScreenQueue(TW_OUT_ABS, 1, 1, TW_BTN_LEFT, 0, TW_KEY_CTRL);
    Drain(&extension);
    ScreenQueue(TW_OUT_ABS, 2, 2, 0, 0, TW_KEY_CTRL);
    {
        struct tw_out move;
        unsigned i, slot, releases = 0;
        RtlZeroMemory(&move, sizeof(move));
        move.flags = TW_OUT_ABS;
        move.keys = TW_KEY_CTRL;
        for (i = 0; i < 3 * QLEN; i++) {
            move.x = (tw_u16)(10 + i);
            slot = ReserveReport(&extension);
            extension.ReportOwner[slot] = 0;
            extension.Q[slot] = move;
        }
        for (i = extension.Qt; i != extension.Qh; i = (i + 1) % QLEN)
            releases += extension.Q[i].x == 2 && !extension.Q[i].buttons;
        CHECK(releases == 1 && extension.Q[extension.Qt].x == 2);
    }
    extension.Qh = extension.Qt = 0;
    extension.ReportPending = FALSE;
    s95_answer = HID_SCREEN_OK;
    while (gesture_timed) RunDpc();

    /* Refused: dropped, and nothing is owed for it. */
    s95_answer = HID_SCREEN_REFUSED;
    ScreenQueue(TW_OUT_ABS, 10, 20, TW_BTN_LEFT, 0, TW_KEY_CTRL);
    Drain(&extension);
    CHECK(s95_reports == 10 && !extension.LastPointer[0].buttons && !extension.ReportPending &&
          extension.Qh == extension.Qt);
    s95_answer = HID_SCREEN_OK;

    /* Power down releases at once, however full the VxD's queue is. */
    (void)Power(&power, PowerDeviceD3);
    CHECK(s95_releases == 1 && !s95_closes && s95_opens == 1 && s95_open_id &&
          !extension.LastPointer[0].buttons && !extension.LastPointer[1].buttons);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(s95_closes == 1 && !s95_open_id);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && s95_closes == 1);
}

static void TestPointerHost(const char *name)
{
    BOOLEAN first = !strcmp(name, "pointer-98fe"), nt = !strcmp(name, "pointer-hosted-nt");
    BOOLEAN own = first || !strcmp(name, "pointer-98se");
    UCHAR report[TOUCH_ABSOLUTE_BYTES];
    struct tw_out *out;
    TEST_IRP read;
    int rest;

    hosted_95 = !strcmp(name, "pointer-hosted-95");
    first_edition = strcmp(name, "pointer-98se") != 0;
    millennium = !strcmp(name, "pointer-me");
    if (nt) InitDriver();
    else if (hosted_95) InitDriverPath(HOST95_CLASSES_WIDE L"Touch\\0000");
    else InitDriverPath(L"System\\CurrentControlSet\\Services\\Class\\HID\\0001");
    CHECK(version_queries == (unsigned)(!nt && !hosted_95) && !version_open && g_Windows98 == (first ? 1 : own ? 2 : 0));
    CHECK(g_WindowsMe == (BOOLEAN)!strcmp(name, "pointer-me"));
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CheckMouseCollections(&extension, g_WindowsMe);
    out = &extension.Q[extension.Qh];
    RtlZeroMemory(out, sizeof(*out));
    out->flags = TW_OUT_ABS;
    out->x = 200;
    out->y = 400;
    out->buttons = TW_BTN_LEFT | TW_BTN_RIGHT;
    out->wheel = -2;
    extension.ReportOwner[extension.Qh] = 0;
    extension.Qh = (extension.Qh + 1) % QLEN;
    (void)Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
    CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES && report[0] == 1);
    CHECK(report[1] == (TW_BTN_LEFT | (first ? TW_BTN_MIDDLE : TW_BTN_RIGHT)));
    CHECK(report[2] == 100 && report[4] == 200 && report[6] == (own ? 0 : 0xFE));
    CHECK(extension.LastPointer[0].buttons == (TW_BTN_LEFT | TW_BTN_RIGHT));
    CHECK(extension.ReportPending == own);
    if (own) {
        (void)Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
        CHECK(read.irp.IoStatus.Information == TOUCH_RELATIVE_BYTES && report[0] == 3 && !report[1]);
        CHECK(!extension.ReportPending);
    }
    CHECK(extension.Qh == extension.Qt);
    /* A scroll: the pointer stays, and on 98 and 98 SE each step is one
       relative report with no absolute one ahead of it. */
    {
        struct tw_out step;
        ULONG at;
        RtlZeroMemory(&step, sizeof(step));
        step.flags = TW_OUT_ABS;
        step.x = 200;
        step.y = 400;
        step.wheel = 1;
        /* nothing placed yet: the place goes first, whatever the engine holds */
        extension.Placed = FALSE;
        extension.LastEmitted.x = 200;
        extension.LastEmitted.y = 400;
        at = extension.Qh;
        Emit(&extension, &step);
        CHECK(!(extension.Q[at].flags & TW_OUT_REL));
        at = extension.Qh;
        Emit(&extension, &step);
        CHECK(!(extension.Q[at].flags & TW_OUT_REL) == !own);
        step.x = 210;           /* a new place goes as before */
        at = extension.Qh;
        Emit(&extension, &step);
        CHECK(!(extension.Q[at].flags & TW_OUT_REL));
        {   /* after a relative move the place is unsure */
            struct tw_out moved = step;
            moved.flags = TW_OUT_REL;
            moved.dx = 3;
            moved.wheel = 0;
            Emit(&extension, &moved);
            at = extension.Qh;
            Emit(&extension, &step);
            CHECK(!(extension.Q[at].flags & TW_OUT_REL));
        }
        {   /* a still change of keys goes the same way; a press or a
             * release does not */
            struct tw_out held = step;
            held.wheel = 0;
            held.keys = TW_KEY_CTRL;
            at = extension.Qh;
            Emit(&extension, &held);
            CHECK(!(extension.Q[at].flags & TW_OUT_REL) == !own);
            held.keys = 0;
            at = extension.Qh;
            Emit(&extension, &held);
            CHECK(!(extension.Q[at].flags & TW_OUT_REL) == !own);
            held.buttons = TW_BTN_LEFT;
            held.wheel = 1;
            at = extension.Qh;
            Emit(&extension, &held);
            CHECK(!(extension.Q[at].flags & TW_OUT_REL));
            held.buttons = 0;
            at = extension.Qh;
            Emit(&extension, &held);
            CHECK(!(extension.Q[at].flags & TW_OUT_REL));
        }
        /* a full queue loses the report with the place: the step behind it
           takes the pointer there again */
        extension.Qh = extension.Qt = 0;
        step.x = 220;
        Emit(&extension, &step);
        CHECK(!(extension.Q[0].flags & TW_OUT_REL));
        for (at = 0; at < QLEN - 1; at++) Emit(&extension, &step);
        CHECK(extension.Qt == 1 && !(extension.Q[1].flags & TW_OUT_REL));
        CHECK(!(extension.Q[2].flags & TW_OUT_REL) == !own);
        /* the step that came in is still one relative report: the place is queued */
        CHECK(!(extension.Q[(extension.Qh + QLEN - 1) % QLEN].flags & TW_OUT_REL) == !own);
        /* a move while a wheel step's report at rest is owed: that one first */
        extension.Qh = extension.Qt = 0;
        extension.WheelRest = 2;
        extension.Eng.state = TWS_IDLE;
        step.wheel = 0;
        step.x = 230;
        Emit(&extension, &step);
        CHECK(extension.Qh == 2 && (extension.Q[0].flags & TW_OUT_REL) && !extension.Q[0].wheel &&
              !(extension.Q[1].flags & TW_OUT_REL) && extension.Q[1].x == 230);
        extension.Qh = extension.Qt = 0;
        extension.WheelRest = extension.PositionRest = 0;
    }
    /* VMOUSE repeats the last wheel step, so two reports at rest follow it,
       the first with the next tick in which nothing else goes out. */
    out = Emitted(0, 1, 0);
    CHECK(out->wheel == 1);
    CHECK((extension.Qh + QLEN - extension.Qt) % QLEN == 1);
    RtlZeroMemory(report, sizeof(report));
    (void)Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
    CHECK(report[0] == 3 && report[4] == 1);
    while (gesture_timed) RunDpc();
    CHECK(extension.WheelRest == (own ? 2 : 0) && extension.Qh == extension.Qt);    /* nobody reads */
    if (own) {
        for (rest = 0; rest < 2; rest++) {
            PendRead(&read, report);
            if (!rest) {        /* a finger's report went before the wheel */
                MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
                CHECK(!report[0] && !gesture_timed);        /* it still holds the button */
                extension.LastPointer[0].buttons = 0;
                extension.Eng.state = TWS_SCROLL;   /* between the steps of a scroll: none */
                Drain(&extension);
                CHECK(!report[0]);
                extension.Eng.state = TWS_ZOOM;     /* nor between those of a pinch */
                CHECK(!RestNow(&extension));
                /* the pinch is over though the fingers are not: the wheel's
                   report at rest goes, ahead of the next absolute report */
                extension.Eng.state = TWS_WAIT;
                extension.WheelRest = 2;
                extension.PositionRest = 0;
                CHECK(RestNow(&extension));
                extension.WheelRest = 0;
                extension.PositionRest = 2;
                CHECK(!RestNow(&extension));
                extension.Eng.state = TWS_IDLE;
                Drain(&extension);
            } else {
                CHECK(!report[0] && gesture_timed);
                RunDpc();
            }
            CHECK(AtRest(report) && gesture_timed);
        }
        /* What went to HID before a step pays nothing of what the step owes. */
        while (gesture_timed) RunDpc();
        for (rest = 0; rest < 3; rest++) {
            struct tw_out more;
            RtlZeroMemory(&more, sizeof(more));
            more.flags = TW_OUT_REL;
            more.dx = 1;
            more.wheel = (short)(rest == 2);
            Emit(&extension, &more);
        }
        for (rest = 0; rest < 3; rest++) {
            PendRead(&read, report);
            CHECK(report[0] == 3 && report[4] == (rest == 2));
        }
        CHECK(extension.WheelRest == 2);
        while (gesture_timed) RunDpc();
        /* A release that is owed goes first; no report at rest behind it
           presses the button again. One of the finger must be through MOUHID
           before the next. */
        extension.LastPointer[1].buttons = 1;
        extension.Releases = RELEASE_ABS | RELEASE_REL;
        extension.LastEmitted.keys = TW_KEY_CTRL;       /* a pinch, whose release went out */
        extension.WheelRest = 3;        /* the release of the other pointer pays one */
        PendRead(&read, report);
        CHECK(report[0] == 1 && !report[1]);
        PendRead(&read, report);
        CHECK(report[0] == 3 && !report[1] && !extension.Releases);
        PendRead(&read, report);
        CHECK(!report[0] && extension.WheelRest == 2);
        while (gesture_timed) RunDpc();
        CHECK(!report[0]);
        MouseReads(&mouse_file, TOUCH_ABSOLUTE_BYTES, STATUS_PENDING);
        CHECK(AtRest(report));
        PendRead(&read, report);
        CHECK(!report[0] && gesture_timed);
        RunDpc();
        CHECK(AtRest(report) && !extension.WheelRest);
        while (gesture_timed) RunDpc();
    }
    TestRestAfterTouch(!nt && !hosted_95);
    /* a report reset leaves no place */
    extension.Placed = TRUE;
    ResetReports(&extension, FALSE);
    CHECK(!extension.Placed);
    Pnp(IRP_MN_STOP_DEVICE);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}
static NTSTATUS ControlFile(UCHAR major, PFILE_OBJECT file, ULONG code, PVOID buffer, ULONG length)
{
    static TEST_IRP packet;
    PIRP irp = InitIrp(&packet, TRUE);
    PIO_STACK_LOCATION sp = IoGetCurrentIrpStackLocation(irp);
    sp->MajorFunction = major;
    sp->FileObject = file;
    sp->Parameters.DeviceIoControl.IoControlCode = code;
    sp->Parameters.DeviceIoControl.OutputBufferLength = length;
    irp->AssociatedIrp.SystemBuffer = buffer;
    return driver.MajorFunction[major](control_device, irp);
}

/* Where rdc-winwdm hosts the driver, a reader of the control device gets the
   wheel; without one, and on 98 SE always, it stays in the reports. */
static void TestWheelHost(const char *name)
{
    BOOLEAN nt = !strcmp(name, "wheel-hosted-nt"), on = strcmp(name, "wheel-98se") != 0;
    FILE_OBJECT file = {0};
    ULONG answer[3];
    struct tw_out *out;
    TEST_IRP power;

    hosted_95 = !strcmp(name, "wheel-hosted-95");
    if (nt) InitDriver();
    else if (hosted_95) InitDriverPath(HOST95_CLASSES_WIDE L"Touch\\0000");
    else InitDriverPath(L"System\\CurrentControlSet\\Services\\Class\\HID\\0001");
    CHECK(wheel_inits == 1 && wheel_longest == (hosted_95 ? 1000UL : 0UL));
    AddTestDevice(&fdo, &hid, &extension);
    CHECK(!wheel_devices && !wheel_awake);
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(wheel_devices == on && wheel_awake == on);
    CHECK(ControlFile(IRP_MJ_DEVICE_CONTROL, &file, RDCHCTL_GET_VERSION, answer, sizeof(answer)) == STATUS_SUCCESS);
    CHECK(!(answer[1] & RDCH_WHEEL_CAPS) == !on);
    /* Nobody reads: the reports keep it. */
    out = Emitted(0, 2, -1);
    CHECK(out->wheel == 2 && out->hwheel == -1);
    out = Emitted(TW_KEY_CTRL, 1, 0);
    CHECK(out->wheel == 1);
    wheel_reader = TRUE;
    out = Emitted(0, 2, -1);
    CHECK(out->wheel == (on ? 0 : 2) && out->hwheel == (on ? 0 : -1));
    CHECK(wheel_vertical == (on ? 2 : 0) && wheel_horizontal == (on ? -1 : 0));
    out = Emitted(TW_KEY_CTRL, -1, 0);
    CHECK(out->wheel == (on ? 0 : -1) && out->keys == TW_KEY_CTRL && wheel_zoom == (on ? -1 : 0));
    CHECK(wheel_vertical == (on ? 2 : 0));
    wheel_delivered = 0;
    Drain(&extension);
    CHECK(!wheel_delivered == !on);
    if (on) {
        PDRIVER_UNLOAD unload = driver.DriverUnload;
        CHECK(unload != NULL);
        CHECK(ControlFile(IRP_MJ_DEVICE_CONTROL, &file, RDCHCTL_WHEEL_WAIT, answer, sizeof(answer)) == STATUS_PENDING);
        CHECK(wheel_waits == 1 && !driver.DriverUnload);
        driver.DriverUnload = unload;
        CHECK(ControlFile(IRP_MJ_CLEANUP, &file, 0, NULL, 0) == STATUS_SUCCESS && wheel_cleanups == 1);
        /* The class of NT 4.0 SP3 gives programs the vertical wheel itself. */
        wheel_native = TRUE;
        CHECK(ControlFile(IRP_MJ_CREATE, &file, 0, NULL, 0) == STATUS_SUCCESS);
        wheel_vertical = wheel_horizontal = 0;
        out = Emitted(0, 3, 1);
        CHECK(out->wheel == (nt ? 3 : 0) && !out->hwheel);
        CHECK(wheel_vertical == (nt ? 0 : 3) && wheel_horizontal == 1);
    } else {
        CHECK(ControlFile(IRP_MJ_DEVICE_CONTROL, &file, RDCHCTL_WHEEL_WAIT, answer, sizeof(answer)) ==
              STATUS_INVALID_DEVICE_REQUEST && !wheel_waits);
    }
    extension.Qh = extension.Qt = 0;
    wheel_delivered = 0;
    (void)Power(&power, PowerDeviceD3);
    CHECK(!wheel_awake && wheel_devices == on && !wheel_delivered == !on);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!wheel_devices && !wheel_awake);
}
#endif

static void TestDeviceDebug(const char *name)
{
    static DEVX other;
    static DEVICE_OBJECT second;
    static HID_DEVICE_EXTENSION second_hid;
    unsigned lines;
    distinct_settings = TRUE;
    InitDriverPath(L"System\\CurrentControlSet\\Services\\Class\\HID\\0001");
    AddTestDevice(&fdo, &hid, &extension);
    if (!strcmp(name, "device-debug-empty")) {
        KIRQL irql;
        /* Model the interval between unlisting the last device and deleting control. */
        KeAcquireSpinLock(&g_SlotLock, &irql);
        UnlistDevice(&extension);
        KeReleaseSpinLock(&g_SlotLock, irql);
        CHECK(SetLevel(RDCH_LEVEL_NORMAL) == STATUS_ACCESS_DENIED);
        CHECK(g_Head.level == RDCH_LEVEL_NORMAL && g_Head.level_read == RDCH_UNKNOWN);
        CHECK(!settings_keys);
    } else {
        Pnp(IRP_MN_START_DEVICE);
        CHECK(g_Head.level == RDCH_LEVEL_OFF && g_Head.level_read == RDCH_LEVEL_OFF);
        if (!strcmp(name, "device-debug-halted")) {
            extension.ReadHalted = TRUE;
            CHECK(!ReaderReady(&extension));
            device_levels[0] = RDCH_LEVEL_NORMAL;
            CHECK(SetLevel(RDCH_LEVEL_NORMAL) == STATUS_SUCCESS);
            CHECK(g_Head.level == RDCH_LEVEL_NORMAL && g_Head.level_read == RDCH_LEVEL_NORMAL);
        } else {
            Pnp(IRP_MN_STOP_DEVICE);
            AddTestDeviceOnPdo(&second, &second_hid, &other, &second_pdo);
            PnpDevice(&second, IRP_MN_START_DEVICE);
            CHECK(g_Head.level == RDCH_LEVEL_DIAG && g_Head.level_read == RDCH_LEVEL_DIAG);
            CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_ACCESS_DENIED);
            CHECK(g_Head.level == RDCH_LEVEL_DIAG && g_Head.level_read == RDCH_LEVEL_OFF);
            lines = debug_lines;
            Log(RDCH_LEVEL_DIAG, &extension, "first device");
            CHECK(debug_lines == lines + 1);
            CHECK(SetLevel(RDCH_LEVEL_OFF) == STATUS_SUCCESS);
            Log(RDCH_LEVEL_DIAG, &other, "second device");
            CHECK(debug_lines == lines + 1);
            PnpDevice(&second, IRP_MN_REMOVE_DEVICE);
        }
    }
    CHECK(settings_keys == settings_closes);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}

static void TestSelectPipes(int allocation)
{
    two_pipes = TRUE;
    check_page_limit = !allocation;
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    if (allocation) {
        fail_pool_request = 4;
        fail_pool_size = GET_SELECT_CONFIGURATION_REQUEST_SIZE(1, 2);
        skip_pool_matches = allocation == 2;
        CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_INSUFFICIENT_RESOURCES);
        ReadStatus(1);
        StatusRow(0, 1, RDCH_ST_KIND_REFUSAL, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
                  RDCH_ST_R_DEVICE_FAULT | RDCH_ST_R_ACTIVITY_UNAVAILABLE);
        CHECK(!fail_pool_request && !skip_pool_matches && !allocs && !selects &&
              !extension.Cd && !extension.Sel && !extension.Outstanding);
    }
    fail_request = sync_requests + 1;
    fail_usb = USBD_STATUS_STALL_PID;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_DATA_ERROR);
    ReadStatus(1);
    StatusRow(0, 1, RDCH_ST_KIND_REFUSAL, RDCH_ST_S_PRESENT | RDCH_ST_S_FAULT_OR_REFUSED,
              RDCH_ST_R_DEVICE_FAULT | RDCH_ST_R_ACTIVITY_UNAVAILABLE);
    fail_request = 0;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.In == &interrupt_irp && extension.InMax == 4);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !interrupt_irp && selects == 1 && deselects == 1);
}

#ifndef RDCTOUCH_NT_CONTROL
static void TestWorkerEndedEarly(void)
{
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    finish_worker_before_wait = TRUE;
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!finish_worker_before_wait && joins == 1);
    CHECK(!worker_pause_due && !extension.Worker);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}
#endif

static void CheckAnchorDispatch(UCHAR major)
{
    TEST_IRP packet;
    PIRP irp = InitIrp(&packet, TRUE);
    unsigned before = completed, calls = class_calls, next = power_next;

    IoGetCurrentIrpStackLocation(irp)->MajorFunction = major;
    irp->IoStatus.Status = STATUS_PENDING;
    irp->IoStatus.Information = 123;
    class_device = &anchor_object;
    class_irp = irp;
    class_major = major;
    CHECK(driver.MajorFunction[major] != NULL);
    CHECK(driver.MajorFunction[major](&anchor_object, irp) == STATUS_INVALID_DEVICE_REQUEST);
    CHECK(class_calls == calls && completed == before + 1 && last_completed == irp);
    CHECK(irp->IoStatus.Status == STATUS_INVALID_DEVICE_REQUEST && !irp->IoStatus.Information);
    CHECK(power_next == next + (major == IRP_MJ_POWER));
    CHECK(power_next_at_completion == power_next);
}

#ifdef RDCTOUCH_NT_CONTROL
static void TestAnchor(const char *name)
{
    static DEVICE_OBJECT other;
    static HID_DEVICE_EXTENSION other_hid;
    static DEVX other_x;
    const WCHAR path[] = L"\\Registry\\Machine\\System\\Services\\RDCTOUCH";

    if (!strcmp(name, "anchor-create-failure")) {
        anchor_create_status = STATUS_INSUFFICIENT_RESOURCES;
        CHECK(EnterDriver(path) == anchor_create_status);
        CHECK(anchor_creates == 1 && !hid_registrations && !anchor_deletes && !driver.DeviceObject);
        return;
    }
    if (!strcmp(name, "anchor-register-failure")) {
        hid_register_status = STATUS_UNSUCCESSFUL;
        CHECK(EnterDriver(path) == hid_register_status);
        CHECK(anchor_deletes == 1 && !driver.DeviceObject);
        CHECK(hid_registrations == 1 && anchor_creates_at_registration == 1);
        return;
    }

    test_routing = TRUE;
    InitDriver();
    if (!strcmp(name, "anchor-entry")) {
        CHECK(hid_registrations == 1 && anchor_creates_at_registration == 1);
        CHECK(!device_creates_at_registration && !device_creates);
        CHECK(devices_at_registration == &anchor_object && driver.DeviceObject == &anchor_object);
        CHECK(!anchor_object.NextDevice && !(anchor_object.Flags & DO_DEVICE_INITIALIZING));
    } else if (!strcmp(name, "anchor-remove")) {
        AddTestDevice(&fdo, &hid, &extension);
        AddTestDevice(&other, &other_hid, &other_x);
        CHECK(control_device && driver.DeviceObject == control_device);
        Pnp(IRP_MN_REMOVE_DEVICE);
        PnpDevice(&other, IRP_MN_REMOVE_DEVICE);
        CHECK(device_deletes == 1 && !control_device && !link_present);
        CHECK(!anchor_deletes && driver.DeviceObject == &anchor_object && !anchor_object.NextDevice);
    } else {
        CHECK(!strcmp(name, "anchor-dispatch"));
        CheckAnchorDispatch(IRP_MJ_DEVICE_CONTROL);
        CheckAnchorDispatch(IRP_MJ_CREATE);
        CheckAnchorDispatch(IRP_MJ_POWER);
    }
}
#else
/* The 9x image keeps itself loaded on 95, 98 and Me with a device of its own, and makes none
   under rdc-winwdm's host on NT. */
static void TestKeep9x(const char *name)
{
    static const WCHAR native[] = L"System\\CurrentControlSet\\Services\\Class\\HID\\0001";

    if (!strcmp(name, "nt")) {
        InitDriver();
        CHECK(hid_registrations == 1 && !anchor_creates && !driver.DeviceObject);
        return;
    }
    if (!strcmp(name, "create-failure")) {
        anchor_create_status = STATUS_INSUFFICIENT_RESOURCES;
        CHECK(EnterDriver(native) == anchor_create_status);
        CHECK(anchor_creates == 1 && !hid_registrations && !anchor_deletes && !driver.DeviceObject);
        return;
    }
    if (!strcmp(name, "register-failure")) {
        hid_register_status = STATUS_UNSUCCESSFUL;
        CHECK(EnterDriver(native) == hid_register_status);
        CHECK(anchor_creates == 1 && anchor_deletes == 1 && !driver.DeviceObject);
        return;
    }
    test_routing = TRUE;
    hosted_95 = !strcmp(name, "95");
    if (hosted_95) InitDriverPath(HOST95_CLASSES_WIDE L"Touch\\0000");
    else InitDriverPath(native);
    CHECK(anchor_creates == 1 && hid_registrations == 1 && anchor_creates_at_registration == 1);
    CHECK(devices_at_registration == &anchor_object && !(anchor_object.Flags & DO_DEVICE_INITIALIZING));
    if (!strcmp(name, "remove")) {
        AddTestDevice(&fdo, &hid, &extension);
        Pnp(IRP_MN_REMOVE_DEVICE);
        CHECK(!anchor_deletes && driver.DeviceObject == &anchor_object && !anchor_object.NextDevice);
    } else if (!strcmp(name, "dispatch")) {
        CheckAnchorDispatch(IRP_MJ_DEVICE_CONTROL);
        CheckAnchorDispatch(IRP_MJ_CREATE);
        CheckAnchorDispatch(IRP_MJ_POWER);
    } else CHECK(!strcmp(name, "98") || !strcmp(name, "95"));
}
#endif

/* A power-down with the tip down releases at once, not after the pen's wait. */
static void TestTranslatedPenHeldSuspend(void)
{
    const UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    UCHAR down[TOUCH_ABSOLUTE_BYTES], up[TOUCH_ABSOLUTE_BYTES];
    TEST_IRP power, release;

    AddTestDevice(&fdo, &hid, &extension);
    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    Input(&extension, pen, sizeof(pen));
    ReadAbsolute(0, down);
    ReadAbsolute(TW_BTN_LEFT, down);
    Input(&extension, pen, sizeof(pen));
    CHECK(extension.PenOwnerRepeats);
    CHECK(Ioctl(&release, IOCTL_HID_READ_REPORT, up, sizeof(up), 0) == STATUS_PENDING);
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(!extension.Powered);
    CHECK(!extension.Eng.buttons && !extension.PenOwnerInRange && !extension.GestureOwner);
    /* HID gets the release then, or at the latest when the power is back: no wait for the pen. */
    if (last_completed != &release.irp) {
        CHECK(extension.Releases);
        CHECK(Power(&power, PowerDeviceD0) == STATUS_SUCCESS);
        SwitchToFiber(worker_fiber);
        RunDpc();
    }
    CHECK(last_completed == &release.irp && release.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(up[0] == 1 && !up[1]);
    Pnp(IRP_MN_REMOVE_DEVICE);
    screen_reports = FALSE;
}

static void TestTranslatedPenStall(BOOLEAN rearm)
{
    const UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    TEST_IRP release;
    UCHAR down[TOUCH_ABSOLUTE_BYTES], up[TOUCH_ABSOLUTE_BYTES];
    UCHAR finger[TOUCH_ABSOLUTE_BYTES];

    AddTestDevice(&fdo, &hid, &extension);
    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    memcpy(extension.RdBuf, pen, sizeof(pen));
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(pen);
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    ReadAbsolute(0, down);
    ReadAbsolute(TW_BTN_LEFT, down);
    Input(&extension, pen, sizeof(pen));
    CHECK(extension.PenOwnerRepeats);

    CHECK(Ioctl(&release, IOCTL_HID_READ_REPORT, up, sizeof(up), 0) == STATUS_PENDING);
    RunDpc();
    trace_len = 0;
    FinishRead(USBD_STATUS_STALL_PID);
    RunDpc();
    CHECK(extension.ResetRequested);
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(!extension.ResetRequested && trace[0] == 'R' && interrupt_irp);
    if (!rearm) CheckRawContact(FALSE);

    CHECK(last_completed == &release.irp);
    CHECK(release.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(release.irp.IoStatus.Information == sizeof(up) && up[0] == 1 && !up[1]);
    CHECK(!memcmp(up + 2, down + 2, 4));
    if (rearm) {
        Input(&extension, pen, sizeof(pen));
        CHECK(extension.PenOwnerInRange && !extension.PenOwnerRepeats);
        Pnp(IRP_MN_REMOVE_DEVICE);
        screen_reports = FALSE;
        return;
    }

    memcpy(extension.RdBuf, touch, sizeof(touch));
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(touch);
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    ReadAbsolute(0, finger);
    CHECK(memcmp(finger + 2, up + 2, 4));
    CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
    screen_reports = FALSE;
}

static void TestInputCollections(void)
{
    static const struct {
        UCHAR down;
    } cases[] = {
        {0}, {PEN_TIP},
        {PEN_TIP | PEN_BARREL}, {PEN_ERASER}
    };
    unsigned i;

    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedIdlePen(FALSE);
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedIdlePen(TRUE);
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenPriority(FALSE, FALSE);
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenPriority(TRUE, FALSE);
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenPriority(FALSE, TRUE);
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenTipExit();
    puts("translated-pen-held-gaps");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenHeldGaps();
    puts("translated-pen-hover-gap");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenHoverGap();
    puts("translated-penhold-silence");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenHoldSilence(FALSE);
    puts("translated-penhold-vanish");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenHoldSilence(TRUE);
    puts("translated-pen-held-removal");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenHeldRemoval();
    puts("translated-pen-timeout-input");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenTimeout(FALSE);
    puts("translated-pen-timeout-tick");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenTimeout(TRUE);
    puts("translated-hybrid-pen-timeout");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedHybridPenTimeout();
    puts("translated-pen-timeout-hover");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenTimeoutHover();
    puts("translated-pen-silent-tip");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenSilence(PEN_SILENT_TIP);
    puts("translated-pen-silent-hover");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenSilence(PEN_SILENT_HOVER);
    puts("translated-pen-new-episode");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenSilence(PEN_NEW_EPISODE);
    puts("translated-pen-hover-after-tip");
    AddTestDevice(&fdo, &hid, &extension);
    DiagTranslatedPenSilence(PEN_HOVER_AFTER_TIP);
    screen_reports = FALSE;
    puts("native-calibration-stall");
    AddTestDevice(&fdo, &hid, &extension);
    DiagNativeLegacyCalibration();
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        AddTestDevice(&fdo, &hid, &extension);
        DiagNativePenSuppression(cases[i].down);
    }
    AddTestDevice(&fdo, &hid, &extension);
    DiagNativeDescriptorEntries();
}

static int RunTests(int argc, char **argv)
{
    TEST_IRP power, read, control;
    HID_XFER_PACKET transfer;
    UCHAR report[12];
    static const UCHAR empty[sizeof(report)] = {0};

    (void)ActiveProcessors;
    (void)SetAffinity;
    (void)RevertAffinity;
    main_fiber = ConvertThreadToFiber(NULL);
    CHECK(main_fiber != NULL);
    lower.StackSize = 2;
    if (argc == 2 && !strncmp(argv[1], "diag-", 5)) return TestDiag(argv[1] + 5);
    if (argc == 2 && !strncmp(argv[1], "class-", 6)) return TestClass(argv[1] + 6);
    if (argc == 2 && !strncmp(argv[1], "t3-", 3)) {
        const char *name = argv[1] + 3;
        if (!strcmp(name, "two-device") ||
            !strcmp(name, "hosted-settings") || !strcmp(name, "hosted-95-settings"))
            TestDeviceParameters(name);
        else if (!strcmp(name, "device-debug") || !strcmp(name, "device-debug-halted") ||
                 !strcmp(name, "device-debug-empty")) TestDeviceDebug(name);
        else if (!strcmp(name, "translated-pen-stall") ||
                 !strcmp(name, "translated-pen-stall-rearm")) {
            InitDriver();
            TestTranslatedPenStall(!strcmp(name, "translated-pen-stall-rearm"));
        }
        else if (!strcmp(name, "translated-pen-held-suspend")) {
            InitDriver();
            TestTranslatedPenHeldSuspend();
        }
        else if (!strcmp(name, "status")) TestStatus();
        else if (!strcmp(name, "live")) TestLive();
        else if (!strcmp(name, "reload")) TestReload();
        else if (!strcmp(name, "two-pipes")) TestSelectPipes(0);
        else if (!strcmp(name, "start-alloc-select")) TestSelectPipes(1);
        else if (!strcmp(name, "start-alloc-copy")) TestSelectPipes(2);
#ifdef RDCTOUCH_NT_CONTROL
        else if (!strncmp(name, "anchor-", 7)) TestAnchor(name);
#else
        else if (!strncmp(name, "keep-", 5)) TestKeep9x(name + 5);
        else if (!strcmp(name, "worker-ended-early")) TestWorkerEndedEarly();
        else if (!strncmp(name, "pointer-", 8)) TestPointerHost(name);
        else if (!strncmp(name, "screen-95", 9)) TestScreen95(name);
        else if (!strncmp(name, "wheel-", 6)) TestWheelHost(name);
#endif
        else CHECK(0);
        printf("RESULT trdclife %s PASS\n", name);
        return 0;
    }
    if (argc == 2 && strcmp(argv[1], "frame-missing")) return TestControl(argv[1]);
    skip_frame = argc == 2;
    TestRegistrySettings();
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    CHECK(extension.Stopping && extension.Idle.Header.SignalState);
    Pnp(IRP_MN_START_DEVICE);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(starts == 1 && selects == 1 && extension.Outstanding == 2);
    CHECK(extension.ReadLen == 12 && extension.ReportLen == 9);
    CHECK(strcmp(trace, "MSI") == 0);
    RunDpc();
    CHECK(interrupt_irp && extension.Outstanding == 2);
    FinishRead(USBD_STATUS_SUCCESS);
    CHECK(queued && extension.Hid.ndigi == 1);
    CHECK(extension.Eng.st.frames == 1);
    CHECK(extension.Eng.t[0].used && extension.Eng.t[0].id == 0 &&
          extension.Eng.t[0].x == 514 && extension.Eng.t[0].y == 771);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!allocs && joins == 1 && deselects == 1 && !extension.Outstanding);

    native_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(starts == 2 && selects == 2);
    RunDpc();
    memcpy(report, empty, sizeof(report));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    FinishRead(USBD_STATUS_SUCCESS);
    CHECK(read.irp.IoStatus.Information == 9 && report[0] == 1 && report[1] == 2);
    CHECK(report[11] == 0);
    transfer.reportBuffer = report;
    transfer.reportBufferLen = sizeof(report);
    transfer.reportId = 1;
    CHECK(Ioctl(&control, IOCTL_HID_GET_INPUT_REPORT, &transfer, sizeof(transfer), 0) == STATUS_SUCCESS);
    CHECK(control.irp.IoStatus.Information == 9);
    CHECK(Ioctl(&control, IOCTL_HID_GET_STRING, report, sizeof(report),
                0x04090000UL | HID_STRING_ID_IPRODUCT) == STATUS_SUCCESS);
    CHECK(control.irp.IoStatus.Information == 6 && memcmp(report, "O\0K\0\0\0", 6) == 0);
    CHECK(Ioctl(&control, IOCTL_HID_GET_INDEXED_STRING, report, 4, 0x04090002UL) == STATUS_BUFFER_TOO_SMALL);
    CHECK(Ioctl(&control, IOCTL_HID_GET_INDEXED_STRING, report, sizeof(report), 0x04090002UL) == STATUS_SUCCESS);

    RunDpc();
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING && interrupt_irp);
    SwitchToFiber(worker_fiber);
    CHECK(!extension.Powered && !interrupt_irp && cancellations == 1 && power_next == 1);
    trace_len = 0;
    CHECK(Power(&power, PowerDeviceD0) == STATUS_SUCCESS);
    CHECK(extension.Powered && extension.ResetRequested && strcmp(trace, "D") == 0);
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(strcmp(trace, "DMSIP") == 0 && power_next == 2);

    trace_len = 0;
    FinishRead(USBD_STATUS_STALL_PID);
    RunDpc();
    CHECK(extension.ResetRequested);
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(strcmp(trace, "RMSIP") == 0);

    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(extension.Powered && queued && power_next == 3);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    CHECK(read.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    CHECK(!allocs && joins == 2 && deselects == 1 && !extension.Outstanding);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!refs && deselects == 1 && extension.Idle.Header.SignalState);

    /* Each callback below holds the last reference after Stop dropped the
     * admission reference. Setting Idle protects the extension, so a
     * later lock or field access fails the run.
     */
    {
        PIRP irp = AllocateIrp(2, FALSE);
        extension.Outstanding = 1;
        Clear(&extension.Idle);
        extension.RdUrb.UrbHeader.Status = USBD_STATUS_CANCELED;
        irp->IoStatus.Status = STATUS_CANCELLED;
        poison_idle = TRUE;
        level = DISPATCH_LEVEL;
        CHECK(ReadDone(&fdo, irp, &extension) == STATUS_MORE_PROCESSING_REQUIRED);
        level = PASSIVE_LEVEL;
        CHECK(poisoned && !allocs);
    }
    RestoreExtension();
    poison_idle = FALSE;
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_REMOVE_DEVICE);
    extension.Outstanding = 1;
    Clear(&extension.Idle);
    extension.TimerOn = TRUE;
    poison_idle = TRUE;
    level = DISPATCH_LEVEL;
    extension.Dpc.DeferredRoutine(&extension.Dpc, &extension, NULL, NULL);
    level = PASSIVE_LEVEL;
    CHECK(poisoned);
    RestoreExtension();
    poison_idle = FALSE;
    AddTestDevice(&fdo, &hid, &extension);
    {
        DEVX saved;
        defer_power = TRUE;
        power_status = STATUS_SUCCESS;
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        CHECK(!extension.Outstanding && extension.PowerBelow == 1 &&
              !extension.PowerClear.Header.SignalState && power_next == 3);
        save_power_clear = &saved;
        FinishPower();
        CHECK(poisoned && power_next == 4 && saved.InD0);
        save_power_clear = NULL;
        RestoreExtension();
        extension = saved;
        defer_power = FALSE;
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_REMOVE_DEVICE);

    /* Model a DPC still queued when Stop drops its admission reference. */
    extension.Stopping = FALSE;
    ScheduleRead(&extension, FALSE);
    CHECK(!queued); /* Powered is false, so the reader cannot re-arm. */
    extension.Powered = TRUE;
    ScheduleRead(&extension, FALSE);
    extension.Stopping = TRUE;
    extension.Powered = FALSE;
    poison_idle = TRUE;
    RunDpc();
    CHECK(poisoned);
    CHECK(ExtensionInaccessible(FALSE) && ExtensionInaccessible(TRUE));
    RestoreExtension();

    poison_idle = FALSE;
    puts("translated-pen-stall");
    TestTranslatedPenStall(FALSE);
    puts("translated-pen-held-suspend");
    TestTranslatedPenHeldSuspend();
    puts("translated-pen-stall-rearm");
    TestTranslatedPenStall(TRUE);
    TestInputCollections();
    puts("RESULT trdclife PASS");
    return 0;
}

int __cdecl main(int argc, char **argv)
{
    int result;
    extension_pages = VirtualAlloc(NULL, sizeof(extension), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(extension_pages != NULL);
    __try {
        result = RunTests(argc, argv);
    } __except (poisoned && GetExceptionCode() == STATUS_ACCESS_VIOLATION ?
                EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
        puts("FAIL access after extension protection");
        result = 1;
    }
    if (poisoned) RestoreExtension();
    CHECK(VirtualFree(extension_pages, 0, MEM_RELEASE));
    return result;
}
