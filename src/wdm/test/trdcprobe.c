/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Drive the guest probe without a control device, real time or a window. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>

static HANDLE WINAPI OpenProbe(LPCSTR path, DWORD access, DWORD share,
                               LPSECURITY_ATTRIBUTES sa, DWORD creation,
                               DWORD flags, HANDLE template_file);
static BOOL WINAPI ProbeIoctl(HANDLE device, DWORD code, LPVOID in, DWORD in_bytes,
                             LPVOID out, DWORD out_bytes, LPDWORD used, LPOVERLAPPED overlapped);
static BOOL WINAPI CloseProbe(HANDLE device);
static BOOL WINAPI WriteProbe(HANDLE device, LPCVOID data, DWORD size, LPDWORD used,
                              LPOVERLAPPED overlapped);
static DWORD WINAPI ProbeTicks(void);
static VOID WINAPI AdvanceTicks(DWORD ms);

static BOOL WINAPI ProbeVersion(LPOSVERSIONINFOA os);
static int ProbePuts(const char *line);
static int ProbePrintf(const char *format, ...);

static LONG WINAPI OpenProbeKey(HKEY key, LPCSTR path, DWORD options, REGSAM access, PHKEY result);
static LONG WINAPI SetProbeValue(HKEY key, LPCSTR name, DWORD reserved, DWORD type,
                                 const BYTE *data, DWORD bytes);
static LONG WINAPI CloseProbeKey(HKEY key);
static LONG WINAPI QueryProbeValue(HKEY key, LPCSTR name, LPDWORD reserved,
                                   LPDWORD type, LPBYTE data, LPDWORD bytes);

#define RegOpenKeyExA OpenProbeKey
#define RegSetValueExA SetProbeValue
#define RegQueryValueExA QueryProbeValue
#define RegCloseKey CloseProbeKey
#define GetVersionExA ProbeVersion
#define puts ProbePuts
#define printf ProbePrintf
#define CreateFileA OpenProbe
#define DeviceIoControl ProbeIoctl
#define CloseHandle CloseProbe
#define WriteFile WriteProbe
#define GetTickCount ProbeTicks
#define Sleep AdvanceTicks
#define main ProbeMain
#ifndef RDCPROBE_SOURCE
#define RDCPROBE_SOURCE "guest/rdcprobe.c"
#endif
#include RDCPROBE_SOURCE
#undef main
#undef puts
#undef printf

#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static DWORD ticks;
static unsigned snapshot_scopes[2][2];
static DWORD unplug_at, retire_at, replug_at, unplug_error, replug_error;
static DWORD version_error = ERROR_FILE_NOT_FOUND, version_bytes, version_driver = RDCH_DRV_TOUCH;
static DWORD version_number = 0x100;
static DWORD version_caps = RDCHCAP_VALID | RDCHCAP_USB_TOUCH | RDCHCAP_GET_LOG |
    RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES | RDCHCAP_SET_LEVEL | RDCHCAP_TOUCH_FUNCTIONS |
        RDCHCAP_STATUS | RDCHCAP_GET_SNAPSHOT | RDCHCAP_SNAPSHOT_DETAIL | RDCHCAP_CALIB;
static unsigned version_samples, version_failures, fresh_versions, old_versions_after_fresh;
static int revive_old_version, invalid_fresh_version;
static unsigned failures, opens, closes, fresh_samples;
static int old_open, fresh_open, initial_opened, fresh_invalid, fresh_poll_error;
static int port_open, port_attempts, port_open_error, port_write_error, port_signals;
static unsigned samples;
static int contact, native, sparse, hint_seen;
static DWORD contact_first = 50, contact_last = 1000;
static unsigned held_ready, held_result, samples_at_ready, samples_at_result;
static int change_ids;
static int hold_samples, hold_mode, revive_after_fresh;
static struct tw_touch hold_packet;
static unsigned info_indices;
static int diag_level = 2, diag_gesture = 1, diag_state = RDCH_STATE_SERVED;
static DWORD diag_ids = 0x00051209UL;
static unsigned diag_lists, diag_marks, diag_logs, diag_sets;
static int hold_setting, hold_notice, hold_reloads;
static DWORD stored_hold, stored_hold_time;
static int level_fixture, keep_live_level, keep_read_level;
static DWORD diag_level_read = 2, level_access, stored_level = RDCH_UNKNOWN;
static char diag_ring[192];
static int bad_log_size;
static int full_refusal, unbounded_refusal, capture_refusal;
static char refusal_output[RDCH_RF_TEXT_SIZE + 8];
static size_t refusal_bytes;
static const char refusal_line[] =
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!?\n";
static unsigned seeded_requests;
static int leave_result, closed_wait;
static DWORD closed_transition, closed_error;

static int ProbePrintf(const char *format, ...)
{
    va_list args;
    int result;
    va_start(args, format);
    if (!strcmp(format, "RESULT rdcprobe ctl %s %s\n") && held_ready) {
        held_result++;
        samples_at_result = samples;
    }
    if (full_refusal && !strcmp(format, "%s\n")) {
        const char *value = va_arg(args, const char *);
        /* Keep the unsafe copy from reading past the test field. */
        unbounded_refusal = memchr(value, 0, RDCH_RF_TEXT_SIZE) == NULL;
        result = printf("%.*s\n", (int)RDCH_RF_TEXT_SIZE, value);
    } else if (capture_refusal) {
        size_t space = sizeof(refusal_output) - refusal_bytes;
        result = _vsnprintf(refusal_output + refusal_bytes, space, format, args);
        refusal_bytes += result >= 0 && (size_t)result < space ? (size_t)result : space;
    } else {
        result = vprintf(format, args);
        if (full_refusal && !strncmp(format, "refusal driver=", 15)) capture_refusal = 1;
    }
    va_end(args);
    return result;
}

static BOOL WINAPI ProbeVersion(LPOSVERSIONINFOA os)
{
    os->dwPlatformId = (level_fixture || hold_setting) ? VER_PLATFORM_WIN32_NT : VER_PLATFORM_WIN32_WINDOWS;
    return TRUE;
}

static LONG WINAPI OpenProbeKey(HKEY key, LPCSTR path, DWORD options, REGSAM access, PHKEY result)
{
    if ((!level_fixture && !hold_setting) || key != HKEY_LOCAL_MACHINE || options ||
        (access != KEY_SET_VALUE && (!hold_setting || access != (KEY_SET_VALUE | KEY_QUERY_VALUE))) ||
        strcmp(path, "SYSTEM\\CurrentControlSet\\Services\\RDCTOUCH\\Parameters"))
        return ERROR_ACCESS_DENIED;
    *result = (HKEY)1;
    return ERROR_SUCCESS;
}

static LONG WINAPI SetProbeValue(HKEY key, LPCSTR name, DWORD reserved, DWORD type,
                                 const BYTE *data, DWORD bytes)
{
    if (key != (HKEY)1 || reserved || type != REG_DWORD || bytes != 4)
        return ERROR_ACCESS_DENIED;
    if (hold_setting && !strcmp(name, "TouchHold")) stored_hold = rdch_get32(data);
    else if (!strcmp(name, "DebugLevel")) stored_level = rdch_get32(data);
    else return ERROR_ACCESS_DENIED;
    return ERROR_SUCCESS;
}

static LONG WINAPI QueryProbeValue(HKEY key, LPCSTR name, LPDWORD reserved,
                                   LPDWORD type, LPBYTE data, LPDWORD bytes)
{
    if (!hold_setting || key != (HKEY)1 || strcmp(name, "TouchHoldTime") ||
        reserved || *bytes != sizeof(stored_hold_time)) return ERROR_ACCESS_DENIED;
    *type = REG_DWORD;
    rdch_put32(data, stored_hold_time);
    return ERROR_SUCCESS;
}

static LONG WINAPI CloseProbeKey(HKEY key)
{
    return key == (HKEY)1 ? ERROR_SUCCESS : ERROR_INVALID_HANDLE;
}

static int ProbePuts(const char *line)
{
    if (strstr(line, "<RegistryPath>\\Parameters") && strstr(line, "Windows 98")) hint_seen++;
    if (!strcmp(line, "TouchHoldTime is zero and switches off press-and-hold.")) hold_notice++;
    if (!strcmp(line, "ready")) {
        held_ready++;
        samples_at_ready = samples;
    }
    return puts(line);
}

static HANDLE WINAPI OpenProbe(LPCSTR path, DWORD access, DWORD share,
                               LPSECURITY_ATTRIBUTES sa, DWORD creation,
                               DWORD flags, HANDLE template_file)
{
    if (level_fixture) level_access = access;
    (void)share;
    (void)sa;
    (void)creation;
    (void)flags;
    (void)template_file;
    if (!strcmp(path, "COM1")) {
        port_attempts++;
        if (access != GENERIC_WRITE || share || creation != OPEN_EXISTING || port_open_error) {
            SetLastError(ERROR_ACCESS_DENIED);
            return INVALID_HANDLE_VALUE;
        }
        port_open = 1;
        return (HANDLE)3;
    }
    opens++;
    if (strcmp(path, "\\\\.\\RdcTouch")) return INVALID_HANDLE_VALUE;
    if ((closed_wait == 1 && ticks >= closed_transition) ||
        (closed_wait == 2 && ticks < closed_transition)) {
        SetLastError(closed_error);
        return INVALID_HANDLE_VALUE;
    }
    if (closed_wait) {
        old_open = 1;
        return (HANDLE)1;
    }
    if (!initial_opened) {
        initial_opened = old_open = 1;
        return (HANDLE)1;
    }
    if (!old_open || ticks < replug_at) return INVALID_HANDLE_VALUE;
    fresh_open = 1;
    return (HANDLE)2;
}

static void CopyProbeRing(char *out, rdch_u32 bytes, rdch_u32 *written)
{
    memcpy(out, diag_ring, bytes);
    *written = bytes;
}

static BOOL WINAPI ProbeIoctl(HANDLE device, DWORD code, LPVOID in, DWORD in_bytes,
                             LPVOID out, DWORD out_bytes, LPDWORD used, LPOVERLAPPED overlapped)
{
    CONTROL_PACKET *packet = out;
    if (code == RDCHCTL_GET_SNAPSHOT) {
        struct rdch_snapshot header = {RDCH_DRV_TOUCH, 0, 0, 0, 0};
        struct rdch_snapshot_block block;
        const UCHAR payload[] = {0};
        unsigned scope, full;
        CHECK((device == (HANDLE)1 && old_open) || (device == (HANDLE)2 && fresh_open));
        CHECK(in && in_bytes == 4 && out && !overlapped);
        header.index = rdch_get32(in);
        scope = header.index == RDCH_SN_SCOPE_DRIVER;
        CHECK(scope || header.index == 3);
        full = out_bytes != RDCH_SN_SIZE;
        CHECK(!full || out_bytes >= RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + sizeof(payload));
        snapshot_scopes[scope][full]++;
        header.function = scope ? 0 : RDCH_FN_USB_TOUCH;
        block.type = scope ? RDCH_SN_DRIVER : RDCH_SN_BINDING;
        block.data = payload;
        block.length = sizeof(payload);
        *used = rdch_snapshot_write(out, out_bytes, &header, &block, 1);
        return TRUE;
    }
    if (code == RDCHCTL_GET_VERSION) {
        if (!old_open || !out || overlapped) return FALSE;
        if (device == (HANDLE)2) {
            if (!fresh_open) return FALSE;
            fresh_versions++;
        } else if (device != (HANDLE)1) return FALSE;
        else if (fresh_open) old_versions_after_fresh++;
        if (out_bytes < 8) {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        if (device == (HANDLE)1 && ticks >= retire_at && !(fresh_open && revive_old_version)) {
            version_failures++;
            SetLastError(version_error);
            return FALSE;
        }
        version_samples++;
        rdch_put32(out, device == (HANDLE)2 && invalid_fresh_version ? 0x0101 : version_number);
        rdch_put32((UCHAR *)out + 4, version_caps);
        *used = 8;
        if (out_bytes >= 12 && version_bytes != 8) {
            rdch_put32((UCHAR *)out + 8, version_driver);
            *used = 12;
        }
        return TRUE;
    }
    if (code == RDCHCTL_SET_LEVEL && level_fixture) {
        DWORD requested;
        if (device != (HANDLE)1 || !old_open || !in || in_bytes < 4 || overlapped) return FALSE;
        if (!(level_access & GENERIC_WRITE)) {
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        requested = rdch_get32(in);
        if (requested > RDCH_LEVEL_MAX) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        diag_sets++;
        if (!keep_read_level) diag_level_read = stored_level;
        if (requested != stored_level) {
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
        if (!keep_live_level) diag_level = (int)stored_level;
        *used = 0;
        return TRUE;
    }
    if (code == RDCHCTL_GET_LOG || code == RDCHCTL_GET_DIAGNOSTICS) {
        const char *line = diag_gesture == 1 ? "rdctouch: device 3: test window ready\n"
                                               "rdctouch: device 3: gesture: tap 20,20\n" :
                           diag_gesture == 2 ? "rdctouch: device 3: gesture: tap 20,20\n"
                                               "rdctouch: device 3: test window ready\n" :
                                               "rdctouch: device 3: test window ready\n"
                                               "rdctouch: device 3: device added\n";
        struct rdch_log_head head;
        struct rdch_log_info info = {0};

        if (device != (HANDLE)1 || !old_open || !out || overlapped) return FALSE;
        if (out_bytes < RDCH_LG_SIZE) {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        rdch_log_init(&head, diag_level_read);
        rdch_log_set_level(&head, diag_level);
        info.driver = RDCH_DRV_TOUCH;
        info.driver_ver = 0x01000000UL;
        info.uptime_ms = ticks;
        info.flags = RDCH_LG_F_DEBUG_COPY;
        info.ring_size = RDCH_VXD_RING_SIZE;
        info.ring_total = RDCH_UNKNOWN;
        strcpy(diag_ring, line);
        if (diag_marks && diag_level == 2)
            strcat(diag_ring, "rdctouch: device 3: test window ready\n");
        info.ring_bytes = (rdch_u32)strlen(diag_ring);
        rdch_log_capture(&head, diag_ring, info.ring_bytes);
        if (code == RDCHCTL_GET_LOG) {
            diag_logs++;
            *used = rdch_log_answer(out, out_bytes, &head, &info, CopyProbeRing);
            if (bad_log_size)
                rdch_put32((UCHAR *)out + RDCH_LG_BYTES, out_bytes == RDCH_LG_SIZE ?
                           RDCH_LG_SIZE - 1 : *used + 1);
        } else {
            struct rdch_slots slots = {0};
            if (full_refusal) {
                struct rdch_refusal refusal = {0};
                refusal.id.driver = RDCH_DRV_TOUCH;
                refusal.id.function = RDCH_FN_USB_TOUCH;
                refusal.driver_ver = info.driver_ver;
                memcpy(refusal.text, refusal_line, sizeof(refusal.text));
                rdch_record_refusal(&slots, &refusal);
            }
            *used = rdch_diagnostics_answer(out, out_bytes, &head, &info, &slots);
        }
        return TRUE;
    }
    if (code == RDCHCTL_LIST_DEVICES) {
        struct rdch_evidence entry = {0};
        if (!out || overlapped ||
            !((device == (HANDLE)1 && old_open) || (device == (HANDLE)2 && fresh_open))) return FALSE;
        if (out_bytes < RDCH_EV_SIZE) {
            SetLastError(ERROR_INSUFFICIENT_BUFFER);
            return FALSE;
        }
        entry.index = 3;
        entry.function = RDCH_FN_USB_TOUCH;
        entry.protocol = RDCH_PROTOCOL_USB_TOUCH;
        entry.route = RDCH_ROUTE_USB;
        entry.state = diag_state;
        entry.fw1 = diag_ids;
        entry.fw2 = entry.fw3 = RDCH_UNKNOWN;
        entry.pci_loc = entry.bus_addr = entry.irq_line = entry.acpi_sta = RDCH_UNKNOWN;
        rdch_evidence_write(out, &entry);
        *used = RDCH_EV_SIZE;
        diag_lists++;
        return TRUE;
    }
    if (in != out || in_bytes < sizeof(packet->hdr) || out_bytes < sizeof(packet->hdr) ||
        !packet || overlapped || packet->hdr.size != sizeof(packet->hdr) ||
        packet->hdr.version != RDCTCTL_VERSION)
        return FALSE;
    if (code == IOCTL_RDCTCTL_COMMAND) {
        if (device != (HANDLE)1 || !old_open || in_bytes != sizeof(packet->hdr) + sizeof(packet->data.cmd) ||
            out_bytes != sizeof(packet->hdr) || packet->hdr.index != 0 ||
            packet->data.cmd.magic != TW_MAGIC ||
            (packet->data.cmd.op != TWC_MARK && !(hold_setting && packet->data.cmd.op == TWC_RELOAD)))
            return FALSE;
        *used = out_bytes;
        if (packet->data.cmd.op == TWC_RELOAD) hold_reloads++;
        else diag_marks++;
        if (packet->hdr.result) seeded_requests++;
        if (!leave_result) packet->hdr.result = 0;
        return TRUE;
    }
    if (in_bytes != sizeof(packet->hdr)) return FALSE;
    if (device == (HANDLE)2) {
        if (!old_open || !fresh_open || fresh_poll_error) {
            SetLastError(ERROR_ACCESS_DENIED);
            return FALSE;
        }
    } else if (device != (HANDLE)1 || !old_open) return FALSE;
    if (device == (HANDLE)1 && unplug_error && ticks >= unplug_at) {
        DWORD error = ticks >= replug_at ? replug_error : unplug_error;
        if (revive_after_fresh && fresh_samples) error = ERROR_SUCCESS;
        if (error) {
            failures++;
            SetLastError(error);
            return FALSE;
        }
    }
    if (sparse) {
        if (code == IOCTL_RDCTCTL_INFO) info_indices |= 1U << packet->hdr.index;
        if (packet->hdr.index != 1) {
            SetLastError(packet->hdr.index == 0 ? ERROR_NOT_READY : ERROR_FILE_NOT_FOUND);
            return FALSE;
        }
    }
    if (!sparse && packet->hdr.index != 0) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if (code == IOCTL_RDCTCTL_INFO && out_bytes == sizeof(packet->hdr) + sizeof(packet->data.info)) {
        static const struct tw_engine engine = {0};
        tw_info_fill(&packet->data.info, &engine);
        packet->data.info.ndev = sparse ? 2 : 1;
        packet->data.info.vid = (USHORT)diag_ids;
        packet->data.info.pid = (USHORT)(diag_ids >> 16);
        packet->data.info.flags = TWI_DEVICE | (native ? TWI_NATIVE : 0);
    } else if (code == IOCTL_RDCTCTL_GETCFG && (hold_samples || hold_setting) &&
               out_bytes == sizeof(packet->hdr) + sizeof(packet->data.cmd)) {
        ZeroMemory(&packet->data.cmd, sizeof(packet->data.cmd));
        packet->data.cmd.magic = TW_MAGIC;
        packet->data.cmd.op = TWC_GETCFG;
        packet->data.cmd.cfg.flags = (hold_setting ? stored_hold && stored_hold_time : hold_mode)
            ? TWF_HOLD : 0;
        packet->data.cmd.cfg.hold_ms = 900;
    } else if (code == IOCTL_RDCTCTL_CONTACTS &&
               out_bytes == sizeof(packet->hdr) + sizeof(packet->data.contacts)) {
        ZeroMemory(&packet->data.contacts, sizeof(packet->data.contacts));
        packet->data.contacts.magic = TW_MAGIC;
        packet->data.contacts.time = ticks;
        if (contact && ticks >= contact_first && ticks < contact_last) {
            packet->data.contacts.n = 1;
            packet->data.contacts.p[0].flags = TWT_DOWN;
            packet->data.contacts.p[0].id = (UCHAR)(change_ids ? ticks / 50 : 7);
        }
        if (hold_samples) packet->data.contacts = hold_packet;
        packet->data.contacts.flags = TWI_DEVICE | (native ? TWI_NATIVE : 0);
        if (device == (HANDLE)2) {
            if (fresh_invalid) packet->data.contacts.magic = 0;
            fresh_samples++;
        } else samples++;
    } else {
        return FALSE;
    }
    *used = out_bytes;
    if (packet->hdr.result) seeded_requests++;
    if (!leave_result) packet->hdr.result = 0;
    return TRUE;
}

static BOOL WINAPI CloseProbe(HANDLE device)
{
    if (device == (HANDLE)3) {
        port_open = 0;
        return TRUE;
    }
    closes++;
    if (device == (HANDLE)2) fresh_open = 0;
    else if (device == (HANDLE)1) old_open = initial_opened = 0;
    else return FALSE;
    return TRUE;
}

static BOOL WINAPI WriteProbe(HANDLE device, LPCVOID data, DWORD size, LPDWORD used,
                              LPOVERLAPPED overlapped)
{
    const char *signal = port_signals ? "E0 WANT plug mtouch\r\n" : "E0 WANT unplug mtouch\r\n";
    if (device != (HANDLE)3 || !port_open || !old_open || !samples || overlapped ||
        (port_signals && (!failures || ticks < retire_at)) ||
        size != strlen(signal) || memcmp(data, signal, size))
        return FALSE;
    if (++port_signals == port_write_error) return FALSE;
    *used = size;
    return TRUE;
}

static DWORD WINAPI ProbeTicks(void)
{
    return ticks;
}

static VOID WINAPI AdvanceTicks(DWORD ms)
{
    ticks += ms;
}

static int TestPoll(void)
{
    char *argv[] = {"rdcprobe", "ctlheld", "1", NULL};
    contact = 1;
    CHECK(ProbeMain(3, argv) == 0 && samples != 0);
    native = 1;
    samples = 0;
    CHECK(ProbeMain(3, argv) == 1 && samples == 0);
    native = 0;
    contact = 0;
    samples = 0;
    CHECK(ProbeMain(3, argv) == 1 && samples != 0);
    argv[1] = "ctl";
    samples = 0;
    CHECK(ProbeMain(3, argv) == 0 && samples != 0);
    return 0;
}

static int TestSparsePoll(void)
{
    char *argv[] = {"rdcprobe", "ctlheld", "1", NULL};
    sparse = contact = 1;
    CHECK(ProbeMain(3, argv) == 0 && samples == 20 && info_indices == 7);
    CHECK(held_ready == 1 && samples_at_ready == 1 && held_result == 1 && samples_at_result == 20);
    argv[1] = "ctl";
    CHECK(ProbeMain(3, argv) == 0 && samples == 40);
    return 0;
}

static int TestHeld(const char *name)
{
    char *argv[] = {"rdcprobe", "ctlheld", "1", NULL};
    contact = strcmp(name, "held-no-gesture") != 0;
    if (!strcmp(name, "held-early")) {
        contact_first = 0;
        contact_last = 50;
    } else if (!strcmp(name, "held-already-down")) contact_first = 0;
    else if (!strcmp(name, "held-momentary")) contact_last = 150;
    else if (!strcmp(name, "held-changing-id")) change_ids = 1;
    CHECK(ProbeMain(3, argv) == 1);
    CHECK(held_ready == 1 && samples_at_ready == 1 && held_result == 1 && samples_at_result == 20 && samples == 20);
    return 0;
}

static int TestHint(void)
{
    char *argv[] = {"rdcprobe", "ctlset", "TouchHold", "0", NULL};
    CHECK(ProbeMain(4, argv) == 1 && hint_seen == 1);
    return 0;
}

static int TestHoldSetting(const char *name)
{
    char *argv[] = {"rdcprobe", "ctlset", "TouchHold", "1", NULL};
    hold_setting = 1;
    if (!strcmp(name, "hold-setting-nonzero")) stored_hold_time = 900;
    CHECK(ProbeMain(4, argv) == 0 && stored_hold == 1 && hold_reloads == 1);
    CHECK(hold_notice == (stored_hold_time == 0));
    return 0;
}

static int TestReplug(const char *name)
{
    char *argv[] = {"rdcprobe", "ctlreplug", "1", NULL};

    retire_at = unplug_at = 100;
    replug_at = 500;
    unplug_error = ERROR_DEVICE_NOT_CONNECTED;
    replug_error = ERROR_FILE_NOT_FOUND;
    if (!strcmp(name, "replug")) {
        CHECK(ProbeMain(3, argv) == 0 && samples == 2 && failures && fresh_samples == 1);
        CHECK(opens > 1 && closes == 2 && !old_open && !fresh_open);
        CHECK(fresh_versions == 1 && old_versions_after_fresh == 1);
        CHECK(snapshot_scopes[0][0] == 2 && snapshot_scopes[0][1] == 2 &&
              snapshot_scopes[1][0] == 2 && snapshot_scopes[1][1] == 2);
        return 0;
    }
    if (!strcmp(name, "replug-no-unplug")) unplug_error = 0;
    else if (!strcmp(name, "replug-no-old-poll")) unplug_at = 0;
    else if (!strcmp(name, "replug-wrong-error")) unplug_error = ERROR_ACCESS_DENIED;
    else if (!strcmp(name, "replug-not-ready")) unplug_error = replug_error = ERROR_NOT_READY;
    else if (!strcmp(name, "replug-revived-old")) replug_error = ERROR_SUCCESS;
    else if (!strcmp(name, "replug-revived-after-fresh")) revive_after_fresh = 1;
    else if (!strcmp(name, "replug-version-revived")) revive_old_version = 1;
    else if (!strcmp(name, "replug-fresh-version-invalid")) invalid_fresh_version = 1;
    else if (!strcmp(name, "replug-no-fresh")) replug_at = 2000;
    else if (!strcmp(name, "replug-fresh-error")) fresh_poll_error = 1;
    else if (!strcmp(name, "replug-fresh-invalid")) fresh_invalid = 1;
    else CHECK(0);
    CHECK(ProbeMain(3, argv) == 1 && !old_open && !fresh_open);
    return 0;
}

static int TestReplugPort(const char *name)
{
    char *argv[] = {"rdcprobe", "ctlreplug", "1", "COM1", NULL};
    int delayed = !strcmp(name, "replug-port-delayed-retire");
    int never = !strcmp(name, "replug-port-no-retire");
    int expected = strcmp(name, "replug-port") != 0 && !delayed;
    int initial = !strcmp(name, "replug-version-initial");
    int short_reply = !strcmp(name, "replug-version-short");
    int wrong_driver = !strcmp(name, "replug-version-driver");
    int wrong_error = !strcmp(name, "replug-version-error");
    int wrong_version = !strcmp(name, "replug-version-number");
    int wrong_caps = !strcmp(name, "replug-version-caps");
    int invalid_caps = !strcmp(name, "replug-version-no-valid");
    retire_at = initial ? 0 : never ? 2000 : delayed ? 300 : 100;
    if (short_reply) version_bytes = 8;
    if (wrong_driver) version_driver = 0;
    if (wrong_version) version_number++;
    if (wrong_caps) version_caps ^= RDCHCAP_LIST_DEVICES;
    if (invalid_caps) version_caps ^= RDCHCAP_VALID;
    if (wrong_error) version_error = ERROR_ACCESS_DENIED;
    unplug_at = 100;
    replug_at = 500;
    unplug_error = ERROR_DEVICE_NOT_CONNECTED;
    replug_error = ERROR_FILE_NOT_FOUND;
    port_open_error = !strcmp(name, "replug-port-open-error");
    if (!strcmp(name, "replug-port-unplug-error")) port_write_error = 1;
    if (!strcmp(name, "replug-port-plug-error")) port_write_error = 2;
    CHECK(ProbeMain(4, argv) == expected && !port_open && !old_open && !fresh_open);
    CHECK(port_attempts == 1);
    CHECK(port_signals == ((port_open_error || initial || short_reply || wrong_driver ||
                            wrong_version || wrong_caps || invalid_caps) ? 0 :
                           port_write_error == 1 || never || wrong_error ? 1 : 2));
    if (!expected) CHECK(version_samples && version_failures);
    if (delayed) CHECK(version_samples && version_failures);
    if (never) CHECK(version_samples && !version_failures && ticks == 1000);
    CHECK(expected ? !fresh_samples : fresh_samples == 1 && closes == 2);
    return 0;
}

static int TestHold(void)
{
    static const char *const events[] = {
        "10 WM_LBUTTONDOWN 20 20\n40 WM_LBUTTONUP 20 20\n",
        "ready\n910 hold-duration 900 900\n910 WM_LBUTTONDOWN 20 20\n940 WM_LBUTTONUP 20 20\ndone\n",
        "10 WM_RBUTTONDOWN 20 20\n40 WM_RBUTTONUP 20 20\n",
        "10 WM_RBUTTONUP 20 20\n40 WM_RBUTTONDOWN 20 20\n",
        "10 WM_RBUTTONDOWN 20 20\n",
        "10 WM_RBUTTONDOWN 20 20\n40 WM_RBUTTONUP 20 20\n50 WM_LBUTTONDOWN 20 20\n",
        "909 hold-duration 899 900\n909 WM_LBUTTONDOWN 20 20\n939 WM_LBUTTONUP 20 20\n",
        "910 hold-duration 900 900\n960 WM_LBUTTONDOWN 20 20\n990 WM_LBUTTONUP 20 20\n",
        "910 hold-duration 900 900\n910 WM_RBUTTONDOWN 20 20\n940 WM_RBUTTONUP 20 20\n",
        "909 hold-duration 899 900\n909 WM_RBUTTONDOWN 20 20\n939 WM_RBUTTONUP 20 20\n",
        "910 hold-duration 900 900\n960 WM_RBUTTONDOWN 20 20\n990 WM_RBUTTONUP 20 20\n"
    };
    char *argv[] = {"rdcprobe", "checkhold", "trdcprobe-hold.log", NULL, NULL};
    unsigned i;
    for (i = 0; i < sizeof(events) / sizeof(events[0]); i++) {
        FILE *log = fopen(argv[2], "w");
        CHECK(log != NULL);
        fputs("0 WM_MOUSEMOVE 20 20\n", log);
        fputs(events[i], log);
        CHECK(fclose(log) == 0);
        argv[3] = i < 2 || i == 6 || i == 7 ? "left" : "right";
        CHECK(ProbeMain(4, argv) == (i == 1 || i == 8 ? 0 : 1));
        argv[3] = i < 2 || i == 6 || i == 7 ? "right" : "left";
        CHECK(ProbeMain(4, argv) == 1);
    }
    return 0;
}

static void HoldSample(DWORD ms, UCHAR state, UCHAR event, USHORT sequence)
{
    ticks = hold_packet.time = ms;
    hold_packet.state = state;
    hold_packet.ev = event;
    hold_packet.evseq = sequence;
    hold_packet.evn = 1;
    hold_packet.n = state != TWS_IDLE;
    test_window(NULL, WM_TIMER, 0, 0);
}

static int TestHoldSamples(const char *name)
{
    const char *path = "trdcprobe-samples.log";
    int short_trial = !strcmp(name, "hold-sampled-short");
    hold_samples = 1;
    hold_mode = strcmp(name, "hold-sampled-left") != 0;
    hold_packet.magic = TW_MAGIC;
    hold_packet.p[0].id = 7;
    hold_packet.p[0].flags = TWT_DOWN;
    hold_device = open_hold_device();
    CHECK(hold_device != INVALID_HANDLE_VALUE);
    test_ms = 2000;
    test_log = fopen(path, "w");
    CHECK(test_log != NULL);
    HoldSample(10, TWS_PEND, 0, 0);
    if (!short_trial) HoldSample(500, TWS_PEND, 0, 0);
    HoldSample(short_trial ? 20 : 960, (UCHAR)(hold_mode ? TWS_HELD : TWS_PEND),
               (UCHAR)(hold_mode ? TWE_HELD : 0), (USHORT)hold_mode);
    HoldSample(short_trial ? 30 : 1000, TWS_IDLE, (UCHAR)(hold_mode ? TWE_RCLICK : TWE_TAP),
               (USHORT)(hold_mode ? 2 : 1));
    test_window(NULL, hold_mode ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, 0, 0);
    ticks += 10;
    test_window(NULL, hold_mode ? WM_RBUTTONUP : WM_LBUTTONUP, 0, 0);
    CHECK(fclose(test_log) == 0);
    CHECK(CloseProbe(hold_device));
    CHECK(check_hold(path, hold_mode) == short_trial);
    return 0;
}

static int TestDiagnostics(const char *name)
{
    char *argv[] = {"rdcprobe", "diag", "1209", "0005", NULL};
    int expected = strcmp(name, "diag-served") != 0 && strcmp(name, "diag-fallback") != 0;
    int result;
    bad_log_size = !strcmp(name, "diag-bad-size");
    if (!strcmp(name, "diag-wrong-level")) diag_level = 1;
    if (!strcmp(name, "diag-no-gesture")) diag_gesture = 0;
    if (!strcmp(name, "diag-stale-gesture")) diag_gesture = 2;
    if (!strcmp(name, "diag-stopped")) diag_state = RDCH_STATE_STOPPED;
    if (!strcmp(name, "diag-fallback")) diag_state = RDCH_STATE_FALLBACK;
    if (!strcmp(name, "diag-wrong-device")) diag_ids = 0x00061209UL;
    result = ProbeMain(4, argv);
    CHECK(result == expected && opens == 1 && closes == 1);
    if (diag_level == 2) CHECK(diag_lists == (unsigned)!bad_log_size);
    return 0;
}

static int TestDiagMark(const char *name)
{
    char *argv[] = {"rdcprobe", "diag", "mark", "1209", "0005", NULL};
    int wrong = !strcmp(name, "diag-mark-wrong-device");
    int suppressed = !strcmp(name, "diag-mark-suppressed");
    if (wrong) diag_ids = 0x00061209UL;
    if (suppressed) diag_level = 1;
    CHECK(ProbeMain(5, argv) == (wrong || suppressed) && opens == 1 && closes == 1);
    CHECK(diag_marks == (unsigned)!wrong);
    if (!wrong) CHECK(diag_logs == 2);
    return 0;
}

static int TestRefusalFullText(void)
{
    char *argv[] = {"rdcprobe", "diag", NULL};
    full_refusal = 1;
    CHECK(ProbeMain(2, argv) == 0 && opens == 1 && closes == 1);
    CHECK(!unbounded_refusal);
    CHECK(refusal_bytes == RDCH_RF_TEXT_SIZE + 1);
    CHECK(!memcmp(refusal_output, refusal_line, RDCH_RF_TEXT_SIZE + 1));
    return 0;
}

static int TestClosedWait(const char *name)
{
    char *gone[] = {"rdcprobe", "ctlwaitgone", "1", NULL};
    char *fresh[] = {"rdcprobe", "ctl", "1", "1", NULL};
    int ignored = !strcmp(name, "closed-unplug-ignored");
    int denied = !strcmp(name, "closed-unplug-denied");
    closed_wait = !strcmp(name, "closed-replug") ? 2 : 1;
    closed_transition = ignored ? 2000 : denied ? 0 : 150;
    closed_error = denied ? ERROR_ACCESS_DENIED : ERROR_FILE_NOT_FOUND;
    if (closed_wait == 2) {
        CHECK(ProbeMain(4, fresh) == 0 && samples && opens > 1 && closes == 1);
    } else {
        CHECK(ProbeMain(3, gone) == (ignored || denied));
        if (denied) CHECK(opens == 1 && !closes);
        else if (ignored) CHECK(ticks >= 1000 && opens == closes);
        else CHECK(ticks >= closed_transition && opens == closes + 1);
    }
    return 0;
}

static int TestControlPresent(const char *name)
{
    char *argv[] = {"rdcprobe", "ctlpresent", NULL};
    int absent = !strcmp(name, "closed-present-absent");
    int malformed = !strcmp(name, "closed-present-malformed");
    if (absent) {
        closed_wait = 1;
        closed_error = ERROR_FILE_NOT_FOUND;
    }
    if (malformed) version_bytes = 8;
    retire_at = 1000;
    CHECK(ProbeMain(2, argv) == (absent || malformed));
    CHECK(opens == 1 && closes == (unsigned)!absent && version_samples == (unsigned)!absent);
    CHECK(!old_open && !fresh_open);
    return 0;
}

static int TestLevel(const char *name)
{
    char *argv[] = {"rdcprobe", "level", "1", NULL};
    level_fixture = 1;
    keep_live_level = !strcmp(name, "level-stale-live");
    keep_read_level = !strcmp(name, "level-stale-read");
    bad_log_size = !strcmp(name, "level-bad-size");
    CHECK(ProbeMain(3, argv) == (keep_live_level || keep_read_level || bad_log_size));
    CHECK(opens == 1 && closes == 1 && diag_sets == 1 && diag_logs == 1);
    return 0;
}

static int TestControlResult(void)
{
    char *argv[] = {"rdcprobe", "ctl", "1", NULL};
    leave_result = 1;
    CHECK(ProbeMain(3, argv) == 1 && seeded_requests == 1 && !samples);
    return 0;
}

int main(int argc, char **argv)
{
    static const struct {
        const char *name;
        int (*test)(const char *name);
    } cases[] = {
        {"replug", TestReplug},
        {"replug-no-unplug", TestReplug},
        {"replug-no-old-poll", TestReplug},
        {"replug-wrong-error", TestReplug},
        {"replug-not-ready", TestReplug},
        {"replug-revived-old", TestReplug},
        {"replug-revived-after-fresh", TestReplug},
        {"replug-version-revived", TestReplug},
        {"replug-fresh-version-invalid", TestReplug},
        {"replug-no-fresh", TestReplug},
        {"replug-fresh-error", TestReplug},
        {"replug-fresh-invalid", TestReplug},
        {"replug-port", TestReplugPort},
        {"replug-port-open-error", TestReplugPort},
        {"replug-port-unplug-error", TestReplugPort},
        {"replug-port-plug-error", TestReplugPort},
        {"replug-port-delayed-retire", TestReplugPort},
        {"replug-port-no-retire", TestReplugPort},
        {"replug-version-initial", TestReplugPort},
        {"replug-version-short", TestReplugPort},
        {"replug-version-driver", TestReplugPort},
        {"replug-version-error", TestReplugPort},
        {"replug-version-number", TestReplugPort},
        {"replug-version-caps", TestReplugPort},
        {"replug-version-no-valid", TestReplugPort},
        {"held-early", TestHeld},
        {"held-already-down", TestHeld},
        {"held-no-gesture", TestHeld},
        {"held-momentary", TestHeld},
        {"held-changing-id", TestHeld},
        {"hold-sampled-left", TestHoldSamples},
        {"hold-sampled-right", TestHoldSamples},
        {"hold-sampled-short", TestHoldSamples},
        {"diag-served", TestDiagnostics},
        {"diag-fallback", TestDiagnostics},
        {"diag-wrong-level", TestDiagnostics},
        {"diag-bad-size", TestDiagnostics},
        {"diag-no-gesture", TestDiagnostics},
        {"diag-stale-gesture", TestDiagnostics},
        {"diag-stopped", TestDiagnostics},
        {"diag-wrong-device", TestDiagnostics},
        {"diag-mark", TestDiagMark},
        {"diag-mark-wrong-device", TestDiagMark},
        {"diag-mark-suppressed", TestDiagMark},
        {"closed-unplug", TestClosedWait},
        {"closed-unplug-ignored", TestClosedWait},
        {"closed-unplug-denied", TestClosedWait},
        {"closed-replug", TestClosedWait},
        {"closed-present", TestControlPresent},
        {"closed-present-absent", TestControlPresent},
        {"closed-present-malformed", TestControlPresent},
        {"level-verified", TestLevel},
        {"level-stale-live", TestLevel},
        {"level-stale-read", TestLevel},
        {"level-bad-size", TestLevel},
    };
    unsigned i;
    int result;
    CHECK(argc == 2);
    if (!strcmp(argv[1], "poll")) result = TestPoll();
    else if (!strcmp(argv[1], "sparse-poll")) result = TestSparsePoll();
    else if (!strcmp(argv[1], "hint")) result = TestHint();
    else if (!strcmp(argv[1], "hold-setting-zero") || !strcmp(argv[1], "hold-setting-nonzero"))
        result = TestHoldSetting(argv[1]);
    else if (!strcmp(argv[1], "hold")) result = TestHold();
    else if (!strcmp(argv[1], "refusal-full-text")) result = TestRefusalFullText();
    else if (!strcmp(argv[1], "control-result")) result = TestControlResult();
    else {
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
            if (!strcmp(argv[1], cases[i].name)) break;
        if (i == sizeof(cases) / sizeof(cases[0])) return 1;
        result = cases[i].test(argv[1]);
    }
    if (!result) printf("RESULT trdcprobe %s PASS\n", argv[1]);
    return result;
}
