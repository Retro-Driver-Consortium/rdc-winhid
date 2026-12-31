/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Included by trdclife.c to share the USB and control device fixture. */
static UCHAR diag_buf[RDCH_LG_SIZE + RDCH_HEAD_SIZE + RDCH_VXD_RING_SIZE];
static UCHAR snapshot_data[RDCH_SN_MAX];
static ULONG_PTR snapshot_bytes;

static NTSTATUS ReadSnapshot(ULONG index, ULONG size)
{
    rdch_put32(snapshot_data, index);
    return Control(control_device, RDCHCTL_GET_SNAPSHOT, snapshot_data, 4, size, &snapshot_bytes);
}

static rdch_u32 found_block_length;

static const UCHAR *FindSnapshotBlock(const UCHAR *data, ULONG bytes, ULONG type)
{
    struct rdch_snapshot header;
    struct rdch_snapshot_block block;
    rdch_u32 offset = RDCH_SN_SIZE, needed;
    CHECK(rdch_snapshot_read(&header, data, bytes, &needed) == RDCH_READ_OK);
    CHECK(needed == bytes);
    while (offset < bytes) {
        CHECK(rdch_snapshot_next(&block, data, bytes, &offset) == RDCH_READ_OK);
        CHECK(rdch_sn_block_read(&block, block.type) == RDCH_READ_OK);
        if (block.type == type) {
            found_block_length = block.length;
            return block.data;
        }
    }
    return NULL;
}

static char head_text[RDCH_HEAD_SIZE + 1], ring_text[RDCH_VXD_RING_SIZE + 1];

static ULONG GetWord(unsigned offset)
{
    return rdch_get32(diag_buf + offset);
}

static ULONG_PTR ReadLog(ULONG bytes)
{
    ULONG_PTR used;
    CHECK(Control(control_device, RDCHCTL_GET_LOG, diag_buf, 0, bytes, &used) == STATUS_SUCCESS);
    CHECK(GetWord(RDCH_LG_MAGIC) == RDCH_LG_MAGIC_RHLG);
    CHECK(GetWord(RDCH_LG_VERSION) == RDCH_DIAG_VERSION);
    CHECK(GetWord(RDCH_LG_DRIVER) == RDCH_DRV_TOUCH);
    CHECK(GetWord(RDCH_LG_RING_SIZE) == RDCH_VXD_RING_SIZE);
    return used;
}

static void ReadText(void)
{
    ULONG_PTR used = ReadLog(sizeof(diag_buf));
    ULONG head = GetWord(RDCH_LG_HEAD_BYTES), ring = GetWord(RDCH_LG_RING_BYTES);
    CHECK(used == GetWord(RDCH_LG_BYTES) && used == RDCH_LG_SIZE + head + ring);
    CHECK(head <= RDCH_HEAD_SIZE && ring <= RDCH_VXD_RING_SIZE);
    CHECK(GetWord(RDCH_LG_HEAD_OFFSET) == (head ? RDCH_LG_SIZE : 0));
    CHECK(GetWord(RDCH_LG_RING_OFFSET) == (ring ? RDCH_LG_SIZE + head : 0));
    memcpy(head_text, diag_buf + RDCH_LG_SIZE, head);
    head_text[head] = 0;
    memcpy(ring_text, diag_buf + RDCH_LG_SIZE + head, ring);
    ring_text[ring] = 0;
}

static NTSTATUS SetLevel(ULONG value)
{
    ULONG_PTR used;
    rdch_put32(diag_buf, value);
    return Control(control_device, RDCHCTL_SET_LEVEL, diag_buf, 4, 0, &used);
}

static void DiagCodes(void)
{
    CHECK(RDCHCTL_GET_VERSION == RDCTCTL_CODE(0x800, FILE_ANY_ACCESS));
    CHECK(RDCHCTL_GET_DIAGNOSTICS == RDCTCTL_CODE(0x801, FILE_ANY_ACCESS));
    CHECK(RDCHCTL_GET_LOG == RDCTCTL_CODE(0x802, FILE_ANY_ACCESS));
    CHECK(RDCHCTL_LIST_DEVICES == RDCTCTL_CODE(0x803, FILE_ANY_ACCESS));
    CHECK(RDCHCTL_SET_LEVEL == RDCTCTL_CODE(0x804, FILE_WRITE_ACCESS));
    CHECK(RDCHCTL_GET_SNAPSHOT == RDCTCTL_CODE(0x805, FILE_ANY_ACCESS));
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_SIZE) == STATUS_SUCCESS);
    CHECK(snapshot_bytes == RDCH_SN_SIZE && rdch_get32(snapshot_data + 8) > RDCH_SN_SIZE);
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_DRIVER));
}

static void DiagVersion(BOOLEAN full)
{
    const ULONG caps = RDCHCAP_VALID | RDCHCAP_USB_TOUCH | RDCHCAP_GET_LOG |
        RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES | RDCHCAP_SET_LEVEL |
        RDCHCAP_TOUCH_FUNCTIONS | RDCHCAP_STATUS | RDCHCAP_LIVE | RDCHCAP_RELOAD | RDCHCAP_GET_SNAPSHOT | RDCHCAP_SNAPSHOT_DETAIL | RDCHCAP_CALIB;
    ULONG out, first = full ? 12 : 7, last = full ? 13 : 11;
    ULONG_PTR used;
    for (out = first; out <= last; out++) {
        memset(diag_buf, 0xA5, 16);
        if (out < 8) {
            CHECK(Control(control_device, RDCHCTL_GET_VERSION, diag_buf, 0, out, &used) ==
                  STATUS_BUFFER_TOO_SMALL && used == 0);
            CHECK(GetWord(0) == 0xA5A5A5A5UL && GetWord(4) == 0xA5A5A5A5UL);
            continue;
        }
        CHECK(Control(control_device, RDCHCTL_GET_VERSION, diag_buf, 0, out, &used) == STATUS_SUCCESS);
        CHECK(GetWord(0) == 0x0100 && GetWord(4) == caps);
        CHECK(used == (full ? 12 : 8));
        CHECK(GetWord(8) == (full ? RDCH_DRV_TOUCH : 0xA5A5A5A5UL));
        CHECK(GetWord(12) == 0xA5A5A5A5UL);
    }
}

static void DiagLevel(void)
{
    struct tw_cmd command;
    unsigned before;
    memset(&command, 0, sizeof(command));
    command.magic = TW_MAGIC;
    command.op = TWC_MARK;
    ReadText();
    CHECK(!head_text[0] && !ring_text[0] && debug_lines == 0);
    CHECK(SetLevel(3) == STATUS_INVALID_PARAMETER);
    debug_level = 2;
    CHECK(SetLevel(2) == STATUS_SUCCESS);
    Pnp(IRP_MN_START_DEVICE);
    before = debug_lines;
    debug_level = 0;
    CHECK(SetLevel(0) == STATUS_SUCCESS);
    CHECK(RunCommand(&extension, &command, FALSE) == STATUS_SUCCESS);
    debug_level = 1;
    CHECK(SetLevel(1) == STATUS_SUCCESS);
    CHECK(RunCommand(&extension, &command, FALSE) == STATUS_SUCCESS);
    CHECK(debug_lines == before);
    debug_level = 2;
    CHECK(SetLevel(2) == STATUS_SUCCESS);
    CHECK(RunCommand(&extension, &command, FALSE) == STATUS_SUCCESS);
    CHECK(debug_lines == before + 1);
    ReadText();
    CHECK(GetWord(RDCH_LG_LEVEL) == 2 && GetWord(RDCH_LG_LEVEL_READ) == 2);
    CHECK(strstr(head_text, "test window ready") && strstr(ring_text, "test window ready"));
    RunDpc();
    FinishRead(USBD_STATUS_SUCCESS);
    ReadText();
    CHECK(strstr(ring_text, "Device Mode 3: set") != NULL);
    CHECK(strstr(ring_text, "touch report ") != NULL);
    before = debug_lines;
    debug_level = 0;
    CHECK(SetLevel(0) == STATUS_SUCCESS);
    CHECK(RunCommand(&extension, &command, FALSE) == STATUS_SUCCESS);
    CHECK(debug_lines == before);
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagRegistryLevel(const char *name)
{
    ULONG requested = 0;
    NTSTATUS expected = STATUS_ACCESS_DENIED;
    if (!strcmp(name, "level-match")) {
        debug_level = requested = 2;
        expected = STATUS_SUCCESS;
    } else if (!strcmp(name, "level-mismatch")) {
        debug_level = 2;
    } else if (!strcmp(name, "level-missing")) {
        debug_level = RDCH_UNKNOWN;
    } else if (!strcmp(name, "level-unreadable")) {
        debug_level = 2;
        debug_query_status = STATUS_UNSUCCESSFUL;
    } else {
        debug_level = 3;
    }
    CHECK(SetLevel(requested) == expected);
    ReadLog(RDCH_LG_SIZE);
    CHECK(GetWord(RDCH_LG_LEVEL) == (expected == STATUS_SUCCESS ? requested : 1));
    CHECK(GetWord(RDCH_LG_LEVEL_READ) == (NT_SUCCESS(debug_query_status) ? debug_level : RDCH_UNKNOWN));
}

static void DiagDefault(void)
{
    Pnp(IRP_MN_START_DEVICE);
    ReadText();
    CHECK(GetWord(RDCH_LG_LEVEL) == 1 && GetWord(RDCH_LG_LEVEL_READ) == 3);
    CHECK(strstr(ring_text, "device added") && strstr(ring_text, "report descriptor"));
    CHECK(strstr(ring_text, "Device Mode 3: set") == NULL);
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagWrap(void)
{
    static char saved[sizeof(head_text)], expected[900 * 48];
    char line[20];
    ULONG_PTR used;
    ULONG i, needed;
    ULONG bytes = 0;
    memset(diag_buf, 0xA5, sizeof(diag_buf));
    CHECK(Control(control_device, RDCHCTL_GET_LOG, diag_buf, 0, RDCH_LG_SIZE - 1, &used) ==
          STATUS_BUFFER_TOO_SMALL);
    CHECK(used == 0);
    for (i = 0; i < sizeof(diag_buf); i++) CHECK(diag_buf[i] == 0xA5);
    CHECK(ReadLog(RDCH_LG_SIZE) == RDCH_LG_SIZE);
    needed = GetWord(RDCH_LG_BYTES);
    CHECK(needed > RDCH_LG_SIZE && diag_buf[RDCH_LG_SIZE] == 0xA5);
    CHECK(ReadLog(needed) == needed);
    debug_level = 2;
    CHECK(SetLevel(2) == STATUS_SUCCESS);

    for (i = 0; i < 140; i++) {
        sprintf(line, "wrap line %04lu", i);
        Log(RDCH_LEVEL_DIAG, &extension, line);
    }
    ReadText();
    CHECK((GetWord(RDCH_LG_FLAGS) & RDCH_LG_F_HEAD_FULL) && GetWord(RDCH_LG_HEAD_BYTES) > 1900);
    strcpy(saved, head_text);
    for (; i < 1040; i++) {
        sprintf(line, "wrap line %04lu", i);
        Log(RDCH_LEVEL_DIAG, &extension, line);
        bytes += sprintf(expected + bytes, "rdctouch: device %lu: %s\n", extension.DiagIndex, line);
    }
    ReadText();
    CHECK((GetWord(RDCH_LG_FLAGS) & RDCH_LG_F_FULL) && GetWord(RDCH_LG_RING_BYTES) == RDCH_VXD_RING_SIZE);
    CHECK(!strcmp(head_text, saved) && strstr(head_text, "minidriver registered"));
    CHECK(bytes > RDCH_VXD_RING_SIZE);
    CHECK(!memcmp(ring_text, expected + bytes - RDCH_VXD_RING_SIZE, RDCH_VXD_RING_SIZE));
}

static void GestureFrame(unsigned n, int x, int spacing, ULONG now)
{
    struct tw_frame frame;
    unsigned i;
    memset(&frame, 0, sizeof(frame));
    frame.app = TW_APP_TOUCHSCREEN;
    frame.n = (tw_u8)n;
    for (i = 0; i < n; i++) {
        frame.c[i].id = (tw_u16)(i + 1);
        frame.c[i].flags = TW_CF_TIP | TW_CF_RANGE;
        frame.c[i].x = (tw_u16)(x + (int)i * spacing);
        frame.c[i].y = 30000;
    }
    tw_engine_frame(&extension.Eng, &frame, now);
}

static int QueuedKeys(UCHAR modifiers, UCHAR key)
{
    ULONG i;
    for (i = extension.Qt; i != extension.Qh; i = (i + 1) % QLEN) {
        if (extension.Q[i].keys == modifiers && extension.Q[i].key == key) return 1;
    }
    return 0;
}

static int KeyNumber(const char *token)
{
    static const unsigned raw[] = {TW_K_TAB, TW_KEY_ALT, TW_KEY_CTRL};
    unsigned values[RTL_NUMBER_OF(raw) + 6], i;
    char *end;
    int base;
    memcpy(values, raw, sizeof(raw));
    values[3] = tw_key_usage(TW_K_TAB);
    values[4] = tw_key_scan(TW_K_TAB);
    values[5] = tw_key_vk(TW_K_TAB);
    values[6] = tw_mod_scan(TW_KEY_CTRL);
    values[7] = tw_mod_scan(TW_KEY_ALT);
    values[8] = TW_KEY_ALT | (TW_K_TAB << 8);
    for (base = 10; base <= 16; base += 6) {
        ULONG value = strtoul(token, &end, base);
        if (end == token || (*end && strcmp(end, "h"))) continue;
        for (i = 0; i < RTL_NUMBER_OF(values); i++)
            if (value == values[i]) return 1;
    }
    return 0;
}

static int PrivateText(char *text)
{
    char *line, *next, *payload;
    _strlwr(text);
    for (line = text; line && *line; line = next ? next + 1 : NULL) {
        next = strchr(line, '\n');
        if (next) *next = 0;
        payload = strstr(line, "device ");
        if (payload) payload = strchr(payload, ':');
        payload = payload ? payload + 2 : line;
        if (strstr(payload, "action") || strstr(payload, "ctrl") || strstr(payload, "tab") ||
            strstr(payload, "modifier") || strstr(payload, "key") || strstr(payload, "scan") ||
            strstr(payload, "alt+")) return 1;
        /* A bare byte dump has no field names. Coordinates and other
         * labelled fields can legitimately equal keyboard byte values. */
        if (*payload >= '0' && *payload <= '9') {
            char *word;
            for (word = strtok(payload, " ,:=()/[]"); word; word = strtok(NULL, " ,:=()/[]"))
                if (KeyNumber(word)) return 1;
        }
    }
    return 0;
}

static void DiagPrivacy(void)
{
    ULONG now = 100000;
    unsigned i;
    debug_level = 2;
    CHECK(SetLevel(2) == STATUS_SUCCESS);
    Pnp(IRP_MN_START_DEVICE);
    for (i = 0; i <= 10; i++, now += 15) GestureFrame(3, 10000 + i * 800, 3000, now);
    for (i = 0; i < 20; i++, now += 10) tw_engine_tick(&extension.Eng, now);
    CHECK(QueuedKeys(TW_KEY_ALT, TW_K_TAB));
    GestureFrame(0, 0, 0, now);
    for (i = 0; i <= 10; i++, now += 15) GestureFrame(2, 30000 - i * 400, 4000 + i * 800, now);
    CHECK(QueuedKeys(TW_KEY_CTRL, 0));
    ReadText();
    CHECK(strstr(head_text, "finger swipe") && strstr(ring_text, "finger swipe"));
    CHECK(strstr(head_text, "gesture: zoom") && strstr(ring_text, "gesture: zoom"));
    CHECK(!strstr(head_text, "keyboard reports: 1") && !strstr(ring_text, "keyboard reports: 1"));
    CHECK(!PrivateText(head_text) && !PrivateText(ring_text));
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagRefusal(unsigned reason)
{
    struct rdch_refusal record;
    ULONG_PTR used;
    bad_config = reason == RDCH_REASON_OTHER;
    bad_mode = reason == RDCH_REASON_DEVICE_MODE;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) ==
          (bad_config ? STATUS_DEVICE_CONFIGURATION_ERROR : STATUS_SUCCESS));
    CHECK(refusal_writes == (reason != 0));
    if (!reason) {
        Pnp(IRP_MN_STOP_DEVICE);
        return;
    }
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.id.driver == RDCH_DRV_TOUCH && record.id.function == RDCH_FN_USB_TOUCH);
    CHECK(record.reason == reason && record.hid_ids == 0x00051209UL && !record.id.pnp_hid[0]);
    if (bad_config) CHECK(record.detail == 1 && record.step == RDCH_STEP_OTHER);
    if (bad_mode) {
        CHECK(record.detail == 2 && record.step == RDCH_STEP_PROTOCOL && record.hid_version == 0x0111);
        CHECK((record.flags & RDCH_RF_F_FALLBACK) && record.wait_limit_ms == 4075);
        Pnp(IRP_MN_STOP_DEVICE);
    }
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_LG_SIZE + RDCH_RF_SIZE && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(!memcmp(diag_buf + RDCH_LG_SIZE, refusal_data, RDCH_RF_SIZE));
    bad_config = bad_mode = FALSE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 2);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.step == RDCH_STEP_CLEARED);
    Pnp(IRP_MN_STOP_DEVICE);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 2);
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagReader(void)
{
    struct rdch_refusal record;
    unsigned i;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    for (i = 0; i < READ_FAILURE_LIMIT; i++) {
        FinishRead(USBD_STATUS_STALL_PID);
        CHECK(!refusal_writes);
        if (i + 1 < READ_FAILURE_LIMIT) {
            RunDpc();
            SwitchToFiber(worker_fiber);
            RunDpc();
        }
    }
    CHECK(extension.ReadHalted);
    SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == 1);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.step == RDCH_STEP_OTHER && record.reason == RDCH_REASON_OTHER &&
          record.detail == 4 && record.status == (ULONG)STATUS_DEVICE_DATA_ERROR);
    Pnp(IRP_MN_STOP_DEVICE);
}

static void CheckCancelRetry(unsigned failures)
{
    CHECK(timed && !queued && !interrupt_irp);
    CHECK(extension.ReadFailures == failures && !extension.ReadGone && !extension.ReadHalted);
    CHECK(!extension.ResetNeeded && !extension.ResetRequested && !refusal_writes);
}

static void CheckGoneLog(ULONG status)
{
    char line[80];
    sprintf(line, "interrupt reader stopped: device gone (%lX)\n", status);
    ReadText();
    CHECK(GetWord(RDCH_LG_LEVEL) == 1 && strstr(ring_text, line));
    CHECK(!strstr(head_text, "reader halted") && !strstr(ring_text, "reader halted"));
}

static void DiagCancelRetry(USBD_STATUS usb)
{
    TEST_IRP read;
    UCHAR report[32];
    unsigned done;
    native_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    done = completed;
    FinishReadStatus(STATUS_CANCELLED, usb);
    CheckCancelRetry(1);
    CHECK(completed == done);
    RunDpc();
    CHECK(interrupt_irp && !extension.ResetRequested);
    FinishRead(USBD_STATUS_SUCCESS);
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS && read.irp.IoStatus.Information == 9);
    CHECK(completed == done + 1 && report[0] == 1 && report[1] == 2);
    CHECK(queued && !timed && !extension.ReadFailures && !refusal_writes);
    ReadText();
    CHECK(!strstr(ring_text, "interrupt reader stopped: device gone"));
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagCancelPower(void)
{
    TEST_IRP power;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    CHECK(!extension.Powered && !extension.ResetRequested);
    SwitchToFiber(worker_fiber);
    CHECK(extension.Powered && !extension.ReadFailures);
    CHECK(timed && !queued && !extension.ResetNeeded && !refusal_writes);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagCompletionDuringD3(const char *name)
{
    TEST_IRP power, read;
    UCHAR report[32];
    unsigned i;
    BOOLEAN success = !strcmp(name, "d3-read-success");
    BOOLEAN stall = !strcmp(name, "d3-read-stall");
    native_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        if (stall) FinishRead(USBD_STATUS_STALL_PID);
        else FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        RunDpc();
        if (stall) {
            SwitchToFiber(worker_fiber);
            RunDpc();
        }
    }
    CHECK(extension.ReadFailures == READ_FAILURE_LIMIT - 1 && interrupt_irp);
    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING && !extension.Powered);
    /* Leave no input to queue on the successful completion. */
    skip_frame = TRUE;
    if (success) FinishRead(USBD_STATUS_SUCCESS);
    else if (stall) FinishRead(USBD_STATUS_STALL_PID);
    else FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    CHECK(!queued && !timed && !interrupt_irp);
    if (success) CHECK(!extension.ReadFailures && !extension.ReadCancels);
    else {
        CHECK(extension.ReadHalted && !extension.ReadScheduled);
        CHECK(read.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED && IsListEmpty(&extension.Reads));
    }
    SwitchToFiber(worker_fiber);
    CHECK(power.irp.IoStatus.Status == STATUS_UNSUCCESSFUL && extension.Powered);
    if (success) CHECK(queued && !extension.ReadHalted);
    else {
        CHECK(extension.ReadHalted && !queued && !timed && !interrupt_irp);
        power_status = STATUS_SUCCESS;
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
        CHECK(!extension.ReadHalted && !extension.ReadFailures && !extension.ReadCancels);
    }
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagGestureTimer(void)
{
    TEST_IRP read;
    struct tw_frame up = {0};
    UCHAR report[32];
    unsigned done;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    FinishRead(USBD_STATUS_SUCCESS);
    RunDpc();
    CHECK(interrupt_irp && gesture_timed && extension.TimerOn);
    RunDpc();
    CHECK(gesture_timed && extension.TimerOn && tw_engine_busy(&extension.Eng));
    up.app = TW_APP_TOUCHPAD;
    tw_engine_frame(&extension.Eng, &up, NowMs());
    Drain(&extension);
    CHECK(extension.Outstanding == 3 && tw_engine_busy(&extension.Eng));
    while (extension.Qh != extension.Qt) {
        Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
        CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS);
    }
    CHECK(extension.LastPointer[0].buttons == TW_BTN_LEFT);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    done = completed;
    RunDpc();
    CHECK(gesture_timed && extension.TimerOn && tw_engine_busy(&extension.Eng));
    CHECK(completed == done && interrupt_irp);
    while (tw_engine_busy(&extension.Eng)) {
        CHECK(gesture_timed && ticks < 20);
        RunDpc();
    }
    CHECK(!gesture_timed && !extension.TimerOn && interrupt_irp);
    CHECK(completed == done + 1 && read.irp.IoStatus.Status == STATUS_SUCCESS &&
          extension.LastPointer[0].buttons == 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagCancelStop(void)
{
    unsigned i;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(selects == 1 && extension.OwnsConfig && !deselects);
    for (i = 0; i < READ_FAILURE_LIMIT; i++) {
        RunDpc();
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    }
    CHECK(extension.ReadHalted && !extension.ReadGone);
    CHECK(!interrupt_irp && !queued && !timed && !power_next);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(deselects == 1);
    CHECK(!extension.OwnsConfig && !allocs && !extension.Outstanding);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(deselects == 1);
}

static void DiagStopPower(BOOLEAN fail)
{
    TEST_IRP power;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(interrupt_irp && extension.OwnsConfig);
    defer_power = finish_power_on_wait = TRUE;
    power_status = fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING && !extension.Powered);
    SwitchToFiber(worker_fiber);
    CHECK(pending_power == &power.irp);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!pending_power && power_next == 1 && !extension.Outstanding);
    CHECK(deselects == (fail ? 1U : 0U));
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(deselects == (fail ? 1U : 0U) && !allocs);
}

static void DiagStopGone(void)
{
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(interrupt_irp && extension.OwnsConfig && extension.Powered && !extension.ReadGone);
    cancel_status = STATUS_DEVICE_NOT_CONNECTED;
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(cancellations == 1 && !interrupt_irp);
    CHECK(!deselects && extension.ReadGone);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!deselects && !allocs);
}

static void ReadReaderEvidence(void)
{
    ULONG_PTR used;
    CHECK(Control(control_device, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && used == RDCH_EV_SIZE);
}

static void CheckReaderEvidence(ULONG state, ULONG reason)
{
    ReadReaderEvidence();
    CHECK(GetWord(RDCH_EV_STATE) == state && GetWord(RDCH_EV_REASON) == reason);
}

static TEST_IRP pwr_first, pwr_second, pwr_third;

static void CheckRecoveryFeature(NTSTATUS expected)
{
    UCHAR feature[1 + sizeof(struct tw_info)] = {0};
    CHECK(FeatureReport(TW_REPID_INFO, TRUE, feature, sizeof(feature)) == expected);
}

static void CheckD0ReadIdle(void)
{
    CHECK(!interrupt_irp && !extension.RdIrp && extension.ReadIdle.Header.SignalState);
    CHECK(cancellations == 1);
}

static void PowerD0Running(void)
{
    RunDpc();
    CHECK(interrupt_irp && extension.InD0);
    trace_len = 0;
    trace[0] = 0;
    defer_power = TRUE;
    on_power_call = CheckD0ReadIdle;
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    CHECK(interrupt_irp && !pending_power && !extension.Powered);
    SwitchToFiber(worker_fiber);
    CHECK(pending_power == &pwr_first.irp && !interrupt_irp && strcmp(trace, "0") == 0);
    if (queued) RunDpc();
    KeSetEvent(&extension.Work, 0, FALSE);
    SwitchToFiber(worker_fiber);
    CHECK(!interrupt_irp && strcmp(trace, "0") == 0);
    FinishPower();
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(interrupt_irp && strcmp(trace, "0MSIP") == 0 && power_next == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void PowerD0D3(BOOLEAN halt, BOOLEAN fail)
{
    unsigned i;
    if (halt) {
        for (i = 0; i < READ_FAILURE_LIMIT; i++) {
            RunDpc();
            FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        }
        CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    }
    trace_len = 0;
    defer_power = TRUE;
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(pending_power == &pwr_first.irp);
    defer_power = FALSE;
    FinishPower();
    CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
    power_status = fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    CHECK(Power(&pwr_second, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(extension.ResetRequested || fail);
    if (!fail) {
        CHECK(!interrupt_irp);
        CHECK(strcmp(trace, "03") == 0);
        CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
        if (halt) CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
        power_status = STATUS_SUCCESS;
        CHECK(Power(&pwr_third, PowerDeviceD0) == STATUS_SUCCESS);
        CHECK(strcmp(trace, "030") == 0 && !interrupt_irp);
        CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
        SwitchToFiber(worker_fiber);
    }
    RunDpc();
    CHECK(strcmp(trace, fail ? "03MSIP" : "030MSIP") == 0);
    CHECK(power_next == (fail ? 2U : 3U));
    CheckRecoveryFeature(STATUS_SUCCESS);
    CheckReaderEvidence(RDCH_STATE_SERVED, 0);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(deselects == 1);
}

static void PowerAtMode(void)
{
    on_mode = NULL;
    CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&pwr_second, PowerDeviceD3) == STATUS_PENDING);
    CHECK(strcmp(trace, "0M") == 0);
}

static void PowerDuringRecovery(void)
{
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    on_mode = PowerAtMode;
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(strcmp(trace, "0MSI3P") == 0 && power_next == 2);
    CheckRecoveryFeature(STATUS_SUCCESS);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(deselects == 1);
}

static void PowerQueued(BOOLEAN d0)
{
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING);
    CHECK(Power(&pwr_second, d0 ? PowerDeviceD0 : PowerDeviceD3) == STATUS_PENDING);
    CHECK(!trace_len && !power_next);
    defer_power = TRUE;
    SwitchToFiber(worker_fiber);
    CHECK(strcmp(trace, "3") == 0 && pending_power == &pwr_first.irp);
    power_status = STATUS_UNSUCCESSFUL;
    defer_power = FALSE;
    FinishPower();
    CHECK(strcmp(trace, "3") == 0 && power_next == 1);
    CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
    power_status = STATUS_SUCCESS;
    SwitchToFiber(worker_fiber);
    if (d0) {
        RunDpc();
        CHECK(strcmp(trace, "30MSIP") == 0);
    } else CHECK(strcmp(trace, "33") == 0);
    CHECK(power_next == 2);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(deselects == (d0 ? 1U : 0U));
}

static void PowerBehindD0(void)
{
    defer_power = TRUE;
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(strcmp(trace, "0") == 0 && pending_power == &pwr_first.irp);
    CHECK(Power(&pwr_second, PowerDeviceD3) == STATUS_PENDING);
    defer_power = FALSE;
    FinishPower();
    CHECK(strcmp(trace, "0") == 0 && power_next == 1);
    SwitchToFiber(worker_fiber);
    CHECK(strcmp(trace, "03") == 0 && power_next == 2);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!deselects);
}

static void PowerAtStop(void)
{
    unsigned before = trace_len;
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING);
    CHECK(Power(&pwr_second, PowerDeviceD0) == STATUS_PENDING);
    CHECK(trace_len == before && !power_next);
}

static void PowerDuringStop(BOOLEAN during)
{
    RunDpc();
    trace_len = 0;
    if (during) on_config_release = PowerAtStop;
    else on_cancel = PowerAtStop;
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(strcmp(trace, "Xx30T") == 0 && power_next == 2 && deselects == 1);
}

static void PowerAfterStop(void)
{
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(strcmp(trace, "XxT") == 0);
    defer_power = TRUE;
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING);
    CHECK(pending_power == &pwr_first.irp && !power_next);
    defer_power = FALSE;
    CHECK(Power(&pwr_second, PowerDeviceD0) == STATUS_SUCCESS);
    CHECK(pending_power == &pwr_first.irp && power_next == 1);
    FinishPower();
    CHECK(strcmp(trace, "XxT30") == 0 && power_next == 2);
}

static void PowerAtRemove(void)
{
    queued_remove_power = &pwr_second.irp;
    CHECK(Power(&pwr_second, PowerDeviceD0) == STATUS_PENDING);
    CHECK(strcmp(trace, "3W") == 0 && !power_next);
}

static void PowerBelowPnp(UCHAR minor)
{
    defer_power = finish_power_on_wait = TRUE;
    CHECK(Power(&pwr_first, minor == IRP_MN_STOP_DEVICE ? PowerDeviceD0 : PowerDeviceD3)
          == STATUS_PENDING);
    if (minor == IRP_MN_STOP_DEVICE) SwitchToFiber(worker_fiber);
    if (minor == IRP_MN_REMOVE_DEVICE) on_power_wait = PowerAtRemove;
    Pnp(minor);
    CHECK(!pending_power && power_next == (minor == IRP_MN_REMOVE_DEVICE ? 2U : 1U));
    if (minor == IRP_MN_STOP_DEVICE) CHECK(strcmp(trace, "0WXxT") == 0 && deselects == 1);
    else if (minor == IRP_MN_START_DEVICE) {
        RunDpc();
        CHECK(strcmp(trace, "3WBMSIP") == 0 && !deselects);
    } else CHECK(strcmp(trace, "3W0U") == 0 && !deselects);
}

static void PowerAtStart(void)
{
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING);
    CHECK(!power_next && !extension.Work.Header.SignalState);
}

static void PowerDuringStart(BOOLEAN fail)
{
    if (fail) {
        on_mode = PowerAtStart;
        thread_status = STATUS_NO_MEMORY;
        CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == thread_status);
        CHECK(strcmp(trace, "BMSIXx3") == 0 && deselects == 1 && power_next == 1);
    } else {
        on_lower_start = PowerAtStart;
        Pnp(IRP_MN_START_DEVICE);
        CHECK(strcmp(trace, "BMSI") == 0 && !power_next);
        if (queued) RunDpc();
        CHECK(!interrupt_irp);
        SwitchToFiber(worker_fiber);
        CHECK(strcmp(trace, "BMSI3") == 0 && power_next == 1);
        Pnp(IRP_MN_STOP_DEVICE);
        CHECK(!deselects);
    }
}

static void PowerSurpriseQueued(void)
{
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING);
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    CHECK(strcmp(trace, "3V") == 0 && !deselects && power_next == 1);
    CHECK(terminated && !allocs);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void PowerAfterRemove(void)
{
    Pnp(IRP_MN_REMOVE_DEVICE);
    poison_on_power = TRUE;
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_SUCCESS);
    CHECK(strcmp(trace, "U3") == 0 && power_next == 1 && poisoned);
    CHECK(ExtensionInaccessible(FALSE) && ExtensionInaccessible(TRUE));
    RestoreExtension();
}

static void DiagPowerOrder(const char *name)
{
    if (strcmp(name, "below-start") && strcmp(name, "below-remove") &&
        strcmp(name, "during-start-ok") && strcmp(name, "during-start-fail") && strcmp(name, "after-remove"))
        Pnp(IRP_MN_START_DEVICE);
    trace_power = TRUE;
    trace_len = 0;
    if (!strcmp(name, "d0-d3-fail")) PowerD0D3(FALSE, TRUE);
    else if (!strcmp(name, "d0-running")) PowerD0Running();
    else if (!strcmp(name, "d0-d3-ok")) PowerD0D3(FALSE, FALSE);
    else if (!strcmp(name, "halt-d3-fail")) PowerD0D3(TRUE, TRUE);
    else if (!strcmp(name, "halt-d3-ok")) PowerD0D3(TRUE, FALSE);
    else if (!strcmp(name, "during-recovery")) PowerDuringRecovery();
    else if (!strcmp(name, "d3-d0")) PowerQueued(TRUE);
    else if (!strcmp(name, "d3-d3")) PowerQueued(FALSE);
    else if (!strcmp(name, "below-d0")) PowerBehindD0();
    else if (!strcmp(name, "stop-before-null")) PowerDuringStop(FALSE);
    else if (!strcmp(name, "stop-during-null")) PowerDuringStop(TRUE);
    else if (!strcmp(name, "after-stop")) PowerAfterStop();
    else if (!strcmp(name, "below-stop")) PowerBelowPnp(IRP_MN_STOP_DEVICE);
    else if (!strcmp(name, "below-start")) PowerBelowPnp(IRP_MN_START_DEVICE);
    else if (!strcmp(name, "below-remove")) PowerBelowPnp(IRP_MN_REMOVE_DEVICE);
    else if (!strcmp(name, "during-start-ok")) PowerDuringStart(FALSE);
    else if (!strcmp(name, "during-start-fail")) PowerDuringStart(TRUE);
    else if (!strcmp(name, "surprise-queued")) PowerSurpriseQueued();
    else if (!strcmp(name, "after-remove")) PowerAfterRemove();
    else CHECK(0);
}

static void DiagHaltEvidence(BOOLEAN gone)
{
    TEST_IRP power;
    ULONG_PTR used;
    unsigned i;
    Pnp(IRP_MN_START_DEVICE);
    CheckReaderEvidence(RDCH_STATE_SERVED, 0);
    for (i = 0; i < (gone ? 1U : READ_FAILURE_LIMIT); i++) {
        RunDpc();
        FinishReadStatus(gone ? STATUS_DEVICE_NOT_CONNECTED : STATUS_CANCELLED,
                         USBD_STATUS_SUCCESS);
    }
    CHECK(extension.ReadHalted && extension.ReadGone == gone);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(gone ? !extension.Powered : queued != NULL);
    CheckReaderEvidence(gone ? RDCH_STATE_STOPPED : RDCH_STATE_SERVED, 0);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 0);
    CHECK(!refusal_writes);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static TEST_IRP after_d0;
static UCHAR after_d0_report[32];
static BOOLEAN check_halt_features;

static void ResumeAtHalt(void)
{
    TEST_IRP power;
    /* Complete the queued D0 before the detached reads are completed. */
    defer_power = TRUE;
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(pending_power == &power.irp);
    defer_power = FALSE;
    FinishPower();
    CHECK(!extension.ReadHalted && extension.ResetRequested);
    if (check_halt_features) {
        UCHAR feature[1 + sizeof(((CTL_PACKET *)0)->data)] = {0};
        CHECK(FeatureReport(TW_REPID_INFO, TRUE, feature, 1 + sizeof(struct tw_info))
              == STATUS_DEVICE_NOT_READY);
        CHECK(FeatureReport(TW_REPID_TOUCH, TRUE, feature, 1 + sizeof(struct tw_touch))
              == STATUS_DEVICE_NOT_READY);
        CHECK(FeatureReport(TW_REPID_CMD, TRUE, feature, sizeof(feature))
              == STATUS_DEVICE_NOT_READY);
        CHECK(FeatureReport(TW_REPID_CMD, FALSE, feature, sizeof(feature))
              == STATUS_DEVICE_NOT_READY);
    }
    CHECK(Ioctl(&after_d0, IOCTL_HID_READ_REPORT, after_d0_report,
                sizeof(after_d0_report), 0) == STATUS_PENDING);
}

static void DiagReaderHaltD0(void)
{
    TEST_IRP first, second;
    UCHAR first_report[32], second_report[32];
    unsigned done, i;
    native_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&first, IOCTL_HID_READ_REPORT, first_report, sizeof(first_report), 0)
          == STATUS_PENDING);
    CHECK(Ioctl(&second, IOCTL_HID_READ_REPORT, second_report, sizeof(second_report), 0)
          == STATUS_PENDING);
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        FinishRead(USBD_STATUS_STALL_PID);
        RunDpc();
        SwitchToFiber(worker_fiber);
        RunDpc();
    }
    done = completed;
    /* Queue a report while HID delivery is closed, as it can be before D3. */
    {
        static const UCHAR queued_report[9] = {1, 0xA5};
        extension.Powered = FALSE;
        Input(&extension, queued_report, sizeof(queued_report));
        extension.Powered = TRUE;
    }
    after_reader_halt = ResumeAtHalt;
    FinishRead(USBD_STATUS_STALL_PID);
    CHECK(!after_reader_halt && power_next == 1);
    CHECK(first.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    CHECK(second.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    if (check_halt_features) done += 4;
    CHECK(completed == done + 2 && after_d0_report[0] == 0);
    CHECK(extension.Reads.Flink == &after_d0.irp.Tail.Overlay.ListEntry &&
          extension.Reads.Blink == &after_d0.irp.Tail.Overlay.ListEntry);
    SwitchToFiber(worker_fiber);
    CHECK(completed == done + 2);
    if (check_halt_features) {
        UCHAR feature[1 + sizeof(struct tw_info)];
        CHECK(FeatureReport(TW_REPID_INFO, TRUE, feature, sizeof(feature)) == STATUS_SUCCESS);
        done++;
    }
    RunDpc();
    FinishRead(USBD_STATUS_SUCCESS);
    CHECK(after_d0.irp.IoStatus.Status == STATUS_SUCCESS && after_d0.irp.IoStatus.Information == 9);
    CHECK(completed == done + 3 && IsListEmpty(&extension.Reads));
    CHECK(after_d0_report[0] == 1 && after_d0_report[1] == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagReaderHaltRelease(void)
{
    TEST_IRP read, keyboard, pointer;
    struct tw_out out;
    UCHAR report[32], key_up[32], button_up[32];
    unsigned i;
    Pnp(IRP_MN_START_DEVICE);
    memset(&out, 0, sizeof(out));
    out.flags = TW_OUT_REL;
    out.keys = TW_KEY_CTRL;
    out.buttons = 1;
    Emit(&extension, &out);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(extension.LastKeys == TW_KEY_CTRL);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(report[1] == 1);
    out.dx = 42;
    Emit(&extension, &out);
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        RunDpc();
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    }
    RunDpc();
    after_reader_halt = ResumeAtHalt;
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    CHECK(after_d0.irp.IoStatus.Information == 0);
    CHECK(Ioctl(&pointer, IOCTL_HID_READ_REPORT, button_up, sizeof(button_up), 0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(after_d0.irp.IoStatus.Status == STATUS_SUCCESS &&
          after_d0.irp.IoStatus.Information == TOUCH_KEYBOARD_BYTES);
    memcpy(key_up, after_d0_report, sizeof(key_up));
    CHECK(!key_up[1] && !key_up[3] && !extension.LastKeys);
    CHECK(pointer.irp.IoStatus.Status == STATUS_SUCCESS &&
          pointer.irp.IoStatus.Information == TOUCH_RELATIVE_BYTES);
    CHECK(!button_up[1] && !button_up[2]);
    CHECK(Ioctl(&keyboard, IOCTL_HID_READ_REPORT, key_up, sizeof(key_up), 0) == STATUS_PENDING);
    CHECK(keyboard.irp.IoStatus.Information == 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagUnplug(NTSTATUS status, USBD_STATUS usb)
{
    TEST_IRP read, second, power;
    UCHAR report[32], other_report[32];
    ULONG_PTR used;
    unsigned i, done;
    BOOLEAN canceled = usb == USBD_STATUS_CANCELED;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(Ioctl(&second, IOCTL_HID_READ_REPORT, other_report, sizeof(other_report), 0) == STATUS_PENDING);
    done = completed;
    if (canceled) {
        for (i = 1; i < READ_FAILURE_LIMIT; i++) {
            FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
            CheckCancelRetry(i);
            CHECK(completed == done);
            RunDpc();
        }
    }
    FinishReadStatus(status, usb);
    CHECK(completed == done + 2 && read.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    CHECK(second.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    CHECK(extension.ReadHalted && extension.Powered);
    CHECK(!interrupt_irp && !queued && !timed);
    CheckGoneLog(NT_SUCCESS(status) ? (ULONG)usb : (ULONG)status);
    if (canceled) {
        CHECK(extension.ReadFailures == READ_FAILURE_LIMIT && !extension.ReadGone);
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        CHECK(!extension.Powered);
        SwitchToFiber(worker_fiber);
        CHECK(extension.Powered && !extension.ReadHalted && !extension.ReadFailures);
        CHECK(queued && !timed && !extension.ResetNeeded);
    } else {
        CHECK(extension.ReadGone);
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
        CHECK(!extension.Powered && !extension.ResetRequested && !queued && !timed);
        Pnp(IRP_MN_STOP_DEVICE);
        CHECK(!deselects && !extension.OwnsConfig);
    }
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    CHECK(!refusal_writes);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_LG_SIZE && GetWord(RDCH_LG_REFUSALS) == 0);
    CHECK(!allocs && !cancellations);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagThreadFailure(NTSTATUS status)
{
    struct rdch_refusal record;
    thread_status = status;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == status);
    CHECK(!starts && !allocs && refusal_writes == 1);
    CHECK(refused_start_bytes && FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_REFUSED_START));
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.status == (ULONG)status);
    if (status == STATUS_INSUFFICIENT_RESOURCES) {
        CHECK(record.step == RDCH_STEP_SYSTEM && record.reason == RDCH_REASON_NO_MEMORY &&
              record.detail == 0);
    } else {
        CHECK(record.step == RDCH_STEP_OTHER && record.reason == RDCH_REASON_OTHER &&
              record.detail == 5);
        CHECK(!strcmp(record.text, "worker thread not created"));
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSnapshotCut(void)
{
    UCHAR report[137] = {1, 2, 3, 1};
    const UCHAR *block;
    contact_reports = long_capture_report = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.ReportLen == sizeof(report) && extension.ReadLen == 140);
    debug_level = RDCH_LEVEL_DIAG;
    CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
    RunDpc();
    CHECK(interrupt_irp);
    memcpy(extension.RdBuf, report, sizeof(report));
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(report);
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS);
    CHECK(block && rdch_get16(block + RDCH_SN_REPORT_LENGTH) == RDCH_SN_REPORT_MAX);
    CHECK(rdch_get16(block + RDCH_SN_REPORT_FLAGS) == RDCH_SN_REPORT_CUT);
    CHECK(!memcmp(block + RDCH_SN_REPORT_DATA, report, RDCH_SN_REPORT_MAX));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static const UCHAR *RefusedDescriptor(const UCHAR *capture, ULONG type)
{
    ULONG offset = (ULONG)(capture - refused_start) + RDCH_SN_REF_BLOCKS;
    struct rdch_snapshot_block block;
    while (offset < refused_start_bytes) {
        CHECK(rdch_snapshot_next(&block, refused_start, refused_start_bytes, &offset) ==
              RDCH_READ_OK);
        if (block.type == type) return block.data;
    }
    return NULL;
}

static void CheckRefusedCompletion(PIRP irp)
{
    CHECK(!NT_SUCCESS(irp->IoStatus.Status));
    CHECK(refused_start_bytes && FindSnapshotBlock(refused_start, refused_start_bytes,
                                                   RDCH_SN_REFUSED_START));
    on_complete = NULL;
}

static void CheckSurpriseSnapshot(void)
{
    if (!extension.SurpriseRemoved || !extension.Started) return;
    on_device_unlock = NULL;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_DEVICE_NOT_READY);
    CHECK(!snapshot_bytes);
}

static PVOID snapshot_remove_fiber;

static void RemoveDuringSnapshot(void)
{
    CHECK(level == PASSIVE_LEVEL);
    /* The probe releases the slot before registry I/O. Test the later
     * copy, where the control gate owns the snapshot buffer. */
    if (g_ControlGate.Header.SignalState) return;
    on_slot_unlock = NULL;
    snapshot_gate_wait = TRUE;
    SwitchToFiber(snapshot_remove_fiber);
    CHECK(snapshot_gate_blocked && !remove_done && extension.Started);
    snapshot_gate_wait = FALSE;
}

static void DiagSnapshotRundown(void)
{
    ULONG index;
    Pnp(IRP_MN_START_DEVICE);
    index = extension.DiagIndex;
    RunDpc();
    CHECK(interrupt_irp);
    snapshot_remove_fiber = CreateFiber(0, RemoveFiber, NULL);
    CHECK(snapshot_remove_fiber);
    on_slot_unlock = RemoveDuringSnapshot;
    CHECK(ReadSnapshot(index, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING));
    SwitchToFiber(snapshot_remove_fiber);
    if (!remove_done) {
        CHECK(terminated);
        SwitchToFiber(snapshot_remove_fiber);
    }
    CHECK(remove_done && IsListEmpty(&g_SnapshotDevices));
    DeleteFiber(snapshot_remove_fiber);
    snapshot_remove_fiber = NULL;
}

static void WriteSnapshotFixture(const char *Name)
{
    FILE *file = fopen(Name, "wb");
    CHECK(file);
    CHECK(fwrite(snapshot_data, 1, snapshot_bytes, file) == snapshot_bytes);
    CHECK(fclose(file) == 0);
}

static ULONG SnapshotDeliveries(void)
{
    const UCHAR *block;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_TRANSFER);
    CHECK(block);
    return rdch_get32(block + RDCH_SN_XFER_DELIVERED);
}

static const UCHAR *ReadTransferSnapshot(void)
{
    const UCHAR *block;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_TRANSFER);
    CHECK(block);
    return block;
}

static void DiagSnapshotReadFailures(void)
{
    const UCHAR *block;
    const UCHAR unknown[] = {99, 2, 3, 1, 0, 0, 0, 0, 0};

    contact_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    FinishReadStatus(STATUS_UNSUCCESSFUL, USBD_STATUS_SUCCESS);
    block = ReadTransferSnapshot();
    CHECK(rdch_get32(block + RDCH_SN_XFER_FAILURES) == 1);
    CHECK(rdch_get32(block + RDCH_SN_XFER_STATUS) == (ULONG)STATUS_UNSUCCESSFUL);
    RunDpc();
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    block = ReadTransferSnapshot();
    CHECK(rdch_get32(block + RDCH_SN_XFER_FAILURES) == 2);
    CHECK(rdch_get32(block + RDCH_SN_XFER_STATUS) == (ULONG)STATUS_CANCELLED);
    Input(&extension, unknown, sizeof(unknown));
    block = ReadTransferSnapshot();
    CHECK(rdch_get32(block + RDCH_SN_XFER_UNKNOWN_ID) == 1);
    CHECK(!rdch_get32(block + RDCH_SN_XFER_SHORT) && !rdch_get32(block + RDCH_SN_XFER_LONG));
    RunDpc();
    FinishReadStatus(STATUS_DEVICE_NOT_CONNECTED, USBD_STATUS_SUCCESS);
    CHECK(extension.ReadGone);
    /* Get snapshot no longer admits this device after the gone completion. */
    CHECK(extension.Transfers[RDCH_SN_XFER_FAILURES / 4] == 3);
    CHECK(extension.Transfers[RDCH_SN_XFER_STATUS / 4] == (ULONG)STATUS_DEVICE_NOT_CONNECTED);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static const UCHAR *ReadCapturedReports(void)
{
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    return FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS);
}

static void DiagSnapshotCapture(const char *name)
{
    UCHAR touch[] = {1, 2, 3, 1, 0, 0, 0, 0, 0};
    UCHAR pen[] = {2, 3, 4, 5};
    UCHAR keyboard[] = {4, 2, 3, 4, 5, 6, 7, 8, 9};
    const UCHAR *block;

    digitizer_pen = !strcmp(name, "snapshot-digitizer-pen");
    same_length_keyboard = !strcmp(name, "snapshot-excluded-id");
    native_mode = hybrid_reports = same_length_keyboard;
    contact_reports = !digitizer_pen && !same_length_keyboard;
    Pnp(IRP_MN_START_DEVICE);
    debug_level = RDCH_LEVEL_DIAG;
    CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
    if (digitizer_pen) {
        CHECK(extension.CaptureLength == sizeof(pen));
        Input(&extension, pen, sizeof(pen));
        block = ReadCapturedReports();
        CHECK(block && !memcmp(block + RDCH_SN_REPORT_DATA, pen, sizeof(pen)));
    } else if (same_length_keyboard) {
        CHECK(extension.Keyboard && extension.CaptureLength == sizeof(keyboard));
        CHECK(extension.ReportBits[REPORT_INPUT][keyboard[0]] == (sizeof(keyboard) - 1) * 8);
        Input(&extension, keyboard, sizeof(keyboard));
        CHECK(extension.CaptureCount == 0);
        CHECK(!ReadCapturedReports());
    } else {
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.CaptureCount == 1 && ReadCapturedReports());
        debug_level = RDCH_LEVEL_NORMAL;
        CHECK(SetLevel(RDCH_LEVEL_NORMAL) == STATUS_SUCCESS);
        debug_level = RDCH_LEVEL_DIAG;
        CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
        CHECK(!ReadCapturedReports());
        touch[1]++;
        Input(&extension, touch, sizeof(touch));
        block = ReadCapturedReports();
        CHECK(extension.CaptureCount == 1 && block &&
              !memcmp(block + RDCH_SN_REPORT_DATA, touch, sizeof(touch)));
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSnapshotOwner(void)
{
    CHECK(StartRefused(&extension, STATUS_UNSUCCESSFUL, TOUCH_DETAIL_CONFIG) == STATUS_UNSUCCESSFUL);
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START));
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!refused_start_bytes);
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSnapshotOwnerTwoDevices(void)
{
    static DEVICE_OBJECT second;
    static HID_DEVICE_EXTENSION second_hid;
    static DEVX other;
    static UCHAR capture[RDCH_SN_REFUSED_VALUE_MAX];
    const UCHAR *block;
    ULONG bytes;

    bad_config_body = TRUE;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    bad_config_body = FALSE;
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START);
    CHECK(block && rdch_get32(block + RDCH_SN_REF_DETAIL) == TOUCH_DETAIL_CONFIG);
    bytes = rdch_get32(block - 4);
    CHECK(bytes <= sizeof(capture));
    memcpy(capture, block, bytes);

    AddTestDeviceOnPdo(&second, &second_hid, &other, &second_pdo);
    CHECK(other.DiagIndex != extension.DiagIndex);
    PnpDevice(&second, IRP_MN_START_DEVICE);
    CHECK(other.Started && !extension.Started);
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    block = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START);
    CHECK(block && rdch_get32(block - 4) == bytes && !memcmp(block, capture, bytes));

    /* The fixture has one worker fiber. */
    PnpDevice(&second, IRP_MN_STOP_DEVICE);
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START));

    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Started);
    CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START));

    Pnp(IRP_MN_REMOVE_DEVICE);
    PnpDevice(&second, IRP_MN_REMOVE_DEVICE);
}

static void DiagSnapshotClearEmpty(void)
{
    refused_start_present = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!capture_writes);
    Pnp(IRP_MN_STOP_DEVICE);
    refused_start_present = FALSE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!capture_writes);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void CheckStartCalibration(unsigned state, BOOLEAN affine, BOOLEAN sealed)
{
    const UCHAR *cal;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    cal = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_CALIB);
    CHECK(cal && rdch_get32(cal + RDCH_SN_CAL_STORE_STATE) == state);
    CHECK(!rdch_get32(cal + RDCH_SN_CAL_REVISION) && !rdch_get32(cal + RDCH_SN_CAL_CRC));
    CHECK(rdch_get32(cal + RDCH_SN_CAL_MODE) == (affine ? 2U : 0U));
    CHECK(rdch_get32(cal + RDCH_SN_CAL_POINTS) == (affine ? 4U : 0U));
    CHECK(!!(rdch_get32(cal + RDCH_SN_CAL_FLAGS) & RDCH_SN_CAL_CRC_VALID) == sealed);
    if (affine) {
        static const rdch_i32 q[6] = {-8192, 0, 8192, 0, 8192, 0};
        unsigned i;
        CHECK(rdch_get32(cal + RDCH_SN_CAL_FLAGS) & RDCH_SN_CAL_VALID);
        for (i = 0; i < RTL_NUMBER_OF(q); ++i)
            CHECK(rdch_get32(cal + RDCH_SN_CAL_STORE_TERMS + 4 * i) == (rdch_u32)q[i]);
    } else if (calibration_start_case == CAL_START_RESET) {
        unsigned i;
        CHECK(!(rdch_get32(cal + RDCH_SN_CAL_FLAGS) & RDCH_SN_CAL_VALID));
        for (i = 0; i < RDCH_SN_CAL_TERMS_MAX; ++i)
            CHECK(!rdch_get32(cal + RDCH_SN_CAL_STORE_TERMS + 4 * i));
    }
    CHECK(!binding_handles);
}

static void CheckCalibrationDelivery(BOOLEAN affine)
{
    static const UCHAR touch[9] = {1, 40, 70, 1, 1};
    TEST_IRP read;
    UCHAR report[TOUCH_ABSOLUTE_BYTES];
    USHORT x = (USHORT)(40 * 65535UL / 255), y = (USHORT)(70 * 65535UL / 255);

    RunDpc();
    CHECK(interrupt_irp && extension.ReadLen >= sizeof(touch));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    memcpy(extension.RdBuf, touch, sizeof(touch));
    extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(touch);
    CompleteInterrupt(STATUS_SUCCESS, USBD_STATUS_SUCCESS);
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS &&
          read.irp.IoStatus.Information == sizeof(report));
    if (affine) x = 65535 - x;
    CHECK(rdch_get16(report + 2) == (x >> 1) && rdch_get16(report + 4) == (y >> 1));
}

static void StartWithCalibration(BOOLEAN affine, ULONG revision, BOOLEAN sealed)
{
    expected_affine = affine;
    expected_revision = revision;
    expected_sealed = sealed;
    saw_cal_start_io = saw_first_read = FALSE;
    checking_cal_start = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    checking_cal_start = FALSE;
    CHECK(extension.Started && saw_first_read && !binding_handles);
    CHECK(extension.FitRevision == revision && extension.Eng.fit_mode == (affine ? 2 : 0));
    CheckCalibrationDelivery(affine);
}

static unsigned capture_fixture_kind = RDCH_ST_KIND_SCREEN;

static ULONG CaptureCall(FILE_OBJECT *file, ULONG code, ULONG id,
                         ULONG generation, USHORT flags, ULONG token,
                         const struct rdch_cal_record *record, UCHAR *buf)
{
    ULONG_PTR used;
    ULONG in = record ? 88 : 24;
    memset(buf, 0, 224);
    rdch_put16(buf, 1);
    rdch_put16(buf + 2, (USHORT)(in - 24));
    rdch_put32(buf + 4, id);
    rdch_put32(buf + 8, generation);
    rdch_put16(buf + 12, (USHORT)capture_fixture_kind);
    rdch_put16(buf + 14, flags);
    rdch_put32(buf + 16, token);
    if (record) CHECK(rdch_cal_encode(buf + 24, RDCH_CAL_BYTES, record));
    CHECK(ControlOnFile(control_device, file, code, buf, in, 224, &used) == STATUS_SUCCESS);
    CHECK(used == 24U + rdch_get16(buf + 2));
    return rdch_get16(buf + 20);
}

static void CheckIdentityCapacity(FILE_OBJECT *file, ULONG capacity, unsigned store,
                                  const char *path)
{
    UCHAR buf[486], request[24];
    ULONG_PTR used;
    unsigned length = path ? (unsigned)strlen(path) : 0;

    memset(buf, 0xa5, sizeof(buf));
    memset(buf, 0, sizeof(request));
    rdch_put16(buf, 1);
    rdch_put32(buf + 4, extension.CaptureSlot);
    rdch_put32(buf + 8, extension.FillGeneration);
    rdch_put16(buf + 12, RDCH_ST_KIND_SCREEN);
    memcpy(request, buf, sizeof(request));
    CHECK(ControlOnFile(control_device, file, RDCHCTL_CAL_IDENTITY, buf, sizeof(request),
                        capacity, &used) ==
          (capacity < 224 ? STATUS_BUFFER_TOO_SMALL : STATUS_SUCCESS));
    if (capacity < 224) {
        CHECK(!used && !memcmp(buf, request, sizeof(request)) && buf[24] == 0xa5);
        return;
    }
    CHECK(used == (path ? 226U + length : 224U));
    CHECK(rdch_get16(buf) == 1 && used == 24U + rdch_get16(buf + 2));
    CHECK(!rdch_get16(buf + 20) && rdch_get16(buf + 26) == store);
    if (path) {
        CHECK(rdch_get16(buf + 224) == length);
        CHECK(!memcmp(buf + 226, path, length));
    }
    CHECK(buf[used] == 0xa5);
}

#ifndef RDCTOUCH_NT_CONTROL
static void CheckHosted95Status(BOOLEAN enabled, USHORT caps)
{
    UCHAR buf[40];
    ULONG_PTR used;

    CHECK(Control(control_device, RDCHCTL_STATUS, buf, 0, sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(used == sizeof(buf) && (rdch_get16(buf + 8) & RDCH_ST_F_CAPTURE_ABI));
    CHECK(rdch_get32(buf + 16) == extension.CaptureSlot &&
          rdch_get16(buf + 24) == RDCH_ST_KIND_SCREEN);
    CHECK(!!(rdch_get32(buf + 28) & RDCH_ST_S_ENABLED) == enabled);
    CHECK(rdch_get16(buf + 38) == caps);
}

static void CheckHosted95Capture(void)
{
    static const char path[] = HOST95_CLASSES "Touch\\0000\\Parameters";
    const USHORT caps = RDCH_ST_CAP_OPTIONAL_FIT | RDCH_ST_CAP_CAPTURE |
                        RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET;
    FILE_OBJECT file = {0};
    struct rdch_cal_record record = {0};
    UCHAR buf[224];
    ULONG slot = extension.CaptureSlot, generation = extension.FillGeneration, token;

    CHECK(g_Hosted95 && extension.CaptureNameVerified);
    CHECK(!strcmp(extension.CalibrationId, "USB_1209_0005_I00"));
    CHECK(!extension.FitRevision && !extension.Eng.fit_mode);
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    CheckIdentityCapacity(&file, 485, 4, path);
    CheckHosted95Status(TRUE, caps);

    record.mode = 2;
    record.points = 4;
    record.q[0] = -8192;
    record.q[2] = record.q[4] = 8192;
    record.rotation = RDCH_CAL_UNBOUND;
    record.revision = store_revision;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, slot, generation, 1, 0, NULL, buf) == 0);
    token = rdch_get32(buf + 16);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, slot, generation,
                      RDCH_CAP_SAVE_FIT, token, &record, buf) == 0);
    token = rdch_get32(buf + 24);
    /* The binding has not reached the observed registry. */
    CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, slot, generation, 0, token, NULL, buf) == 8);
    CHECK(!extension.FitRevision && !extension.Eng.fit_mode);

    CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, slot, generation, 1, 0, NULL, buf) == 0);
    token = rdch_get32(buf + 16);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, slot, generation,
                      RDCH_CAP_SAVE_FIT, token, &record, buf) == 0);
    token = rdch_get32(buf + 24);
    calibration_start_case = CAL_START_SEALED;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, slot, generation, 0, token, NULL, buf) == 0);
    CHECK(extension.FitRevision == store_revision && extension.Eng.fit_mode == 2 &&
          extension.FitSealVerified && !binding_handles);

    memset(&record, 0, sizeof(record));
    record.revision = store_revision + 1;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, slot, generation,
                      RDCH_CAP_RESET, 0, &record, buf) == 0);
    token = rdch_get32(buf + 24);
    calibration_start_case = CAL_START_RESET;
    ++store_revision;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, slot, generation, 0, token, NULL, buf) == 0);
    CHECK(extension.FitRevision == store_revision && !extension.Eng.fit_mode &&
          extension.FitSealVerified && !binding_handles);
    extension.Enabled = FALSE;
    CheckHosted95Status(FALSE, caps | RDCH_ST_CAP_CAPTURE_READY);
}

static void CheckHosted95Unbound(void)
{
    FILE_OBJECT file = {0};
    UCHAR buf[224];
    ULONG slot = extension.CaptureSlot, generation = extension.FillGeneration;

    CHECK(!extension.CaptureNameVerified);
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, slot, generation, 0, 0, NULL, buf) == 10);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, slot, generation, 1, 0, NULL, buf) == 10);
    CheckHosted95Status(TRUE, RDCH_ST_CAP_OPTIONAL_FIT);
}

static void CheckHosted95SecondIdentity(FILE_OBJECT *File, const DEVX *X)
{
    static const char path[] = HOST95_CLASSES "Touch\\0001\\Parameters";
    UCHAR buf[485] = {0};
    ULONG_PTR used;

    rdch_put16(buf, 1);
    rdch_put32(buf + 4, X->CaptureSlot);
    rdch_put32(buf + 8, X->FillGeneration);
    rdch_put16(buf + 12, RDCH_ST_KIND_SCREEN);
    CHECK(ControlOnFile(control_device, File, RDCHCTL_CAL_IDENTITY, buf, 24,
                        sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(!rdch_get16(buf + 20) && rdch_get16(buf + 26) == 4);
    CHECK(used == 225 + sizeof(path) && rdch_get16(buf + 224) == sizeof(path) - 1 &&
          !memcmp(buf + 226, path, sizeof(path) - 1));
}

static void RemoveDuringLevelRead(void)
{
    on_debug_read = NULL;
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void CheckHosted95RemoveDuringLevelRead(void)
{
    /* The remove arrives while the first Set level read still holds the device. */
    distinct_settings = TRUE;
    hosted95_second = FALSE;
    Pnp(IRP_MN_START_DEVICE);
    level_remove_probe = &extension;
    level_remove_waits = 0;
    on_debug_read = RemoveDuringLevelRead;
    (void)SetLevel(RDCH_LEVEL_OFF);
    on_debug_read = NULL;
    level_remove_probe = NULL;
    CHECK(level_remove_waits == 1);
}

static void CheckHosted95TwoDevices(void)
{
    static DEVICE_OBJECT second;
    static HID_DEVICE_EXTENSION second_hid;
    static DEVX other;
    FILE_OBJECT file = {0};
    struct rdch_cal_record record = {0};
    UCHAR buf[224];
    ULONG first_token, token, slot, generation, resolutions;
    PVOID first_worker;
    PKEVENT first_signal;
    PKDPC first_read;

    distinct_settings = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.FitRevision == store_revision && extension.Eng.fit_mode == 2);
    CHECK(extension.Cfg.scroll_step == 2400 && g_Head.level == RDCH_LEVEL_OFF);
    hosted95_snapshot = TRUE;
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    hosted95_snapshot = FALSE;

    /* Leave the first PDO running. Park its fiber and queued read while the
     * fixture's USB scheduler services the second PDO. */
    first_worker = worker_fiber;
    first_signal = worker_last_signal;
    first_read = queued;
    worker_fiber = NULL;
    queued = NULL;
    CHECK(!timed && !gesture_timed && !interrupt_irp);
    hosted95_other = &other;
    AddTestDeviceOnPdo(&second, &second_hid, &other, &second_pdo);
    hosted95_second = TRUE;
    calibration_start_case = CAL_START_95_ABSENT;
    PnpDevice(&second, IRP_MN_START_DEVICE);
    CHECK(extension.Started && other.Started);
    CHECK(other.Cfg.scroll_step == 3600 && g_Head.level == RDCH_LEVEL_DIAG);
    CHECK(extension.Cfg.scroll_step == 2400);
    CHECK(SetLevel(RDCH_LEVEL_OFF) == STATUS_SUCCESS);
    CHECK(g_Head.level == RDCH_LEVEL_OFF && g_Head.level_read == RDCH_LEVEL_OFF);
    CHECK(!other.FitRevision && other.CaptureNameVerified);
    CHECK(!strcmp(other.CalibrationId, extension.CalibrationId));

    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    slot = other.CaptureSlot;
    generation = other.FillGeneration;
    CheckHosted95SecondIdentity(&file, &other);

    CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, extension.CaptureSlot,
                      extension.FillGeneration, 1, 0, NULL, buf) == 0);
    first_token = rdch_get32(buf + 16);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, slot, generation, 1, 0, NULL, buf) == 0);
    token = rdch_get32(buf + 16);
    record.mode = 2;
    record.points = 4;
    record.q[0] = -8192;
    record.q[2] = record.q[4] = 8192;
    record.rotation = RDCH_CAL_UNBOUND;
    record.revision = ++store_revision;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, slot, generation,
                      RDCH_CAP_SAVE_FIT, token, &record, buf) == 0);
    token = rdch_get32(buf + 24);
    calibration_start_case = CAL_START_SEALED;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, slot, generation, 0, token, NULL, buf) == 0);
    CHECK(other.FitRevision == store_revision && other.FitSealVerified);
    CHECK(extension.FitRevision == store_revision - 1);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_END, extension.CaptureSlot,
                      extension.FillGeneration, 0, first_token, NULL, buf) == 0);

    resolutions = hosted95_bindings;
    PnpDevice(&second, IRP_MN_STOP_DEVICE);
    PnpDevice(&second, IRP_MN_START_DEVICE);
    CHECK(hosted95_bindings == resolutions + 1);
    CHECK(other.FitRevision == store_revision && other.FitSealVerified &&
          other.Eng.fit_mode == 2 && other.Cfg.scroll_step == 3600);
    CheckHosted95SecondIdentity(&file, &other);
    PnpDevice(&second, IRP_MN_REMOVE_DEVICE);
    CHECK(!worker_fiber && !queued && !binding_handles && settings_keys == settings_closes);
    worker_fiber = first_worker;
    thread_context = &extension;
    worker_end_event = &extension.WorkerEnded;
    worker_last_signal = first_signal;
    terminated = FALSE;
    queued = first_read;
    Pnp(IRP_MN_STOP_DEVICE);
}

#define IDENTITY_CANARY "CalPathPrivateQ7"
static const char identity_path[] =
    "System\\Services\\" IDENTITY_CANARY "\\Parameters";
static const WCHAR identity_canary_wide[] = L"CalPathPrivateQ7";

static void CheckIdentityPrivate(const UCHAR *buf, ULONG_PTR bytes)
{
    ULONG_PTR i;
    for (i = 0; i + sizeof(IDENTITY_CANARY) - 1 <= bytes; ++i)
        CHECK(memcmp(buf + i, IDENTITY_CANARY, sizeof(IDENTITY_CANARY) - 1) != 0);
    for (i = 0; i + sizeof(identity_canary_wide) - sizeof(WCHAR) <= bytes; ++i)
        CHECK(memcmp(buf + i, identity_canary_wide,
                     sizeof(identity_canary_wide) - sizeof(WCHAR)) != 0);
}

static void InitIdentityPath(unsigned test)
{
    static const WCHAR *const paths[] = {
        L"\\rEGISTRY\\mACHINE\\System\\Services\\CalPathPrivateQ7",
        L"\\Registry\\User\\System\\Services\\CalPathPrivateQ7",
        NULL,
        L"\\Registry\\Machine\\System\\Services\\CalPathPrivateQ7\\",
        L"\\Registry\\Machine\\System\\\\Services\\CalPathPrivateQ7",
        L"\\Registry\\Machine\\System\\Services\\CalPathPrivate\x00e9"
    };
    static WCHAR too_long[279];
    unsigned i;

    if (test == 31) {
        wcscpy(too_long, L"\\Registry\\Machine\\");
        for (i = (unsigned)wcslen(too_long); i < 267; ++i) too_long[i] = L'A';
        hosted_cal_path = too_long;
    } else {
        hosted_cal_path = paths[test - 29];
    }
}

static void CheckLongestIdentityPath(FILE_OBJECT *file)
{
    static const WCHAR prefix[] = L"\\Registry\\Machine\\";
    char parent[260];
    unsigned i, start = RTL_NUMBER_OF(prefix) - 1;

    /* Give the same producer a valid hosted NT Parameters path. */
    wcscpy(g_Parameters, prefix);
    memset(parent, 'A', 259);
    memcpy(parent + 248, "\\Parameters", sizeof("\\Parameters"));
    for (i = 0; i < sizeof(parent); ++i) g_Parameters[start + i] = parent[i];
    g_HostedNt = TRUE;
    SetHostedCalibrationPath(start + 259);
    StartCapture(&extension, NULL);
    CheckIdentityCapacity(file, 485, 4, parent);
}

static void CheckTrailingSeparatorPath(void)
{
    static const WCHAR path[] = L"\\Registry\\Machine\\System\\Services\\CalPathPrivateQ7\\";

    /* DriverEntry always appends Parameters, so give the producer the trailing separator. */
    wcscpy(g_Parameters, path);
    SetHostedCalibrationPath(RTL_NUMBER_OF(path) - 1);
    CHECK(g_HostedNt && !g_HostedCalPathLength);
}

static void DiagIdentityPath(unsigned test)
{
    FILE_OBJECT file = {0};
    unsigned length = sizeof(identity_path) - 1;
    ULONG_PTR used;

    screen_reports = contact_reports = TRUE;
    if (test == 29) {
        debug_level = RDCH_LEVEL_DIAG;
        CHECK(SetLevel(debug_level) == STATUS_SUCCESS);
    }
    if (test == 38) {
        char path[9];
        static const WCHAR root[] = L"\\Registry\\Machine\\12345678";
        CHECK(sizeof(CAL_SNAPSHOT) <= RDCH_INI_ID_MAX + 32);
        /* The backing array allows the altered build to write the NUL. */
        CHECK(!HostedCalibrationPath(root, RTL_NUMBER_OF(root) - 1, path, sizeof(path) - 1));
        CheckHosted95TwoDevices();
        CheckHosted95RemoveDuringLevelRead();
        return;
    }
    if (test == 35 || test >= 39) {
        hosted95_bad_link = test == 40;
        hosted95_parameters_missing = test == 41;
        Pnp(IRP_MN_START_DEVICE);
        if (test == 40) CHECK(!extension.Hosted95PathLength);
        if (test == 35) CheckHosted95Capture();
        else CheckHosted95Unbound();
        Pnp(IRP_MN_STOP_DEVICE);
        return;
    }
    Pnp(IRP_MN_START_DEVICE);
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    if (test == 29) {
        CheckIdentityCapacity(&file, 223, 4, NULL);
        CheckIdentityCapacity(&file, 224, 4, NULL);
        CheckIdentityCapacity(&file, 225 + length, 4, NULL);
        CheckIdentityCapacity(&file, 226 + length, 4, identity_path);
        CheckIdentityCapacity(&file, 485, 4, identity_path);
        used = ReadLog(sizeof(diag_buf));
        CheckIdentityPrivate(diag_buf, used);
        CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
        CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_CALIB));
        CheckIdentityPrivate(snapshot_data, snapshot_bytes);
        CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
        CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_DRIVER));
        CheckIdentityPrivate(snapshot_data, snapshot_bytes);
    } else if (test == 37) {
        CheckLongestIdentityPath(&file);
    } else if (test == 36) {
        CHECK(!extension.Capture.route.path && !extension.Capture.route.path_len);
        /* Give the core a valid path on the 9x machine store route. */
        extension.Capture.route.path = identity_path;
        extension.Capture.route.path_len = (unsigned short)length;
        CheckIdentityCapacity(&file, 485, 2, NULL);
    } else {
        CHECK(!extension.Capture.route.path && !extension.Capture.route.path_len);
        CheckIdentityCapacity(&file, 485, 4, NULL);
        if (test == 32) CheckTrailingSeparatorPath();
    }
    Pnp(IRP_MN_STOP_DEVICE);
}
#endif

#define PEN_RANGE  1
#define PEN_TIP    2
#define PEN_BARREL 4
#define PEN_ERASER 8

static void ReadAbsolute(UCHAR buttons, UCHAR report[TOUCH_ABSOLUTE_BYTES]);

#ifdef RDCTOUCH_NT_CONTROL
static BOOLEAN capture_retry_done;

static VOID NTAPI CaptureRetry(PVOID context)
{
    FILE_OBJECT *file = context;
    UCHAR buf[224];
    CHECK(CaptureCall(file, RDCHCTL_CAL_IDENTITY, 1, extension.FillGeneration,
                      0, 0, NULL, buf) == 0);
    capture_retry_done = TRUE;
    SwitchToFiber(main_fiber);
}

static void DiagConcurrentCaptureRetry(void)
{
    FILE_OBJECT file = {0};
    STATUS_READER reader = {0};
    PVOID capture, status;

    screen_reports = contact_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!session_callback && !session_registrations);
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    missing_session_export = FALSE;
    pause_session_registration = status_gate_waiters = TRUE;
    reader.device = control_device;
    capture = CreateFiber(0, CaptureRetry, &file);
    status = CreateFiber(0, StatusReader, &reader);
    CHECK(capture && status);
    SwitchToFiber(capture);
    CHECK(!capture_retry_done && session_registrations == 1);
    SwitchToFiber(status);
    CHECK(status_gate_waits == 1 && session_registrations == 1 && !reader.used);
    SwitchToFiber(capture);
    CHECK(capture_retry_done && session_callback);
    SwitchToFiber(status);
    CHECK(reader.status == STATUS_SUCCESS && reader.used && session_registrations == 1);
    DeleteFiber(capture);
    DeleteFiber(status);
    status_gate_waiters = FALSE;
    Pnp(IRP_MN_REMOVE_DEVICE);
    Unload(&driver);
    CHECK(session_unregistrations == 1);
}
#endif

static VOID NTAPI CaptureSurprise(PVOID context)
{
    (void)context;
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    SwitchToFiber(main_fiber);
}

static void DiagCapture(unsigned test)
{
    static DEVICE_OBJECT peer;
    static HID_DEVICE_EXTENSION peer_hid;
    static DEVX peer_x;
    static const UCHAR down[9] = {1, 40, 70, 1, 1}, up[9] = {1};
    struct rdch_cal_record record = {0};
    FILE_OBJECT file = {0};
    ULONG_PTR used;
    UCHAR buf[224];
    ULONG generation, token;
    TEST_IRP cleanup;
    PIRP irp;

    screen_reports = contact_reports = TRUE;
#ifdef RDCTOUCH_NT_CONTROL
    if (test == 20) {
        test_shared.NtMajorVersion = 6;
        test_shared.ActiveConsoleId = request_session = 1;
    }
#endif
    if (test == 7 || test == 12 || test == 20 || test == 21 || test == 23 || test == 27)
        hybrid_pen_reports = hybrid_reports = TRUE;
    if (test == 7 || test == 23 || test == 27) {
        debug_level = RDCH_LEVEL_DIAG;
        CHECK(SetLevel(debug_level) == STATUS_SUCCESS);
    }
    if (test == 5 || test == 6 || test == 8 || test == 11 || test >= 18)
        calibration_start_case = CAL_START_SEALED;
    Pnp(IRP_MN_START_DEVICE);
    generation = extension.FillGeneration;
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    CHECK(Control(control_device, RDCHCTL_STATUS, buf, 0, sizeof(buf), &used) == STATUS_SUCCESS);
    CHECK(used == (hybrid_reports ? 64U : 40U) && (rdch_get16(buf + 8) & RDCH_ST_F_CAPTURE_ABI));
    CHECK(rdch_get16(buf + 38) == (RDCH_ST_CAP_OPTIONAL_FIT |
         (test == 3 || test == 17 ? 0 : RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET)));
#ifdef RDCTOUCH_NT_CONTROL
    if (test == 0) CheckIdentityCapacity(&file, 485, 3, NULL);
#endif
    if (test == 27) {
        UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20, 1};
        UCHAR report[TOUCH_ABSOLUTE_BYTES];
        USHORT x;
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
        token = rdch_get32(buf + 16);
        Input(&extension, pen, sizeof(pen));
        ReadAbsolute(0, report);
        ReadAbsolute(TW_BTN_LEFT, report);
        x = rdch_get16(report + 2);
        ++pen[2];
        Input(&extension, pen, sizeof(pen));
        ReadAbsolute(TW_BTN_LEFT, report);
        CHECK(rdch_get16(report + 2) != x);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
        ReadText();
        CHECK(!strstr(head_text, "pointer x=") && !strstr(ring_text, "pointer x="));
        ++pen[2];
        Input(&extension, pen, sizeof(pen));
        ReadAbsolute(TW_BTN_LEFT, report);
        ReadText();
        CHECK(strstr(ring_text, "pointer x="));
    } else if (test == 7) {
        UCHAR first[] = {2, PEN_RANGE | PEN_TIP, 10, 20, 2};
        UCHAR next[] = {2, PEN_RANGE | PEN_TIP, 11, 21, 0};
        UCHAR report[TOUCH_ABSOLUTE_BYTES];
        int pen = tw_hid_collection(&extension.Hid, 2);
        CHECK(pen >= 0);
        Input(&extension, first, sizeof(first));
        Input(&extension, next, sizeof(next));
        ReadAbsolute(0, report);
        ReadAbsolute(TW_BTN_LEFT, report);
        Input(&extension, first, sizeof(first));
        CHECK(extension.Hid.partial[pen].got == 1);
        extension.Eng.px = 45678;
        extension.Eng.py = 54321;
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
        token = rdch_get32(buf + 16);
        CHECK(extension.GestureOwner == pen + 1 && extension.Hid.partial[pen].got == 1 &&
              extension.LastPointer[0].buttons == TW_BTN_LEFT && !extension.Releases);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
        CHECK(extension.GestureOwner == pen + 1 && extension.Hid.partial[pen].got == 1 &&
              extension.LastPointer[0].buttons == TW_BTN_LEFT && !extension.Releases);
        ReadText();
        CHECK(!strstr(head_text, "pointer x=45678 y=54321") &&
              !strstr(ring_text, "pointer x=45678 y=54321"));
        Input(&extension, next, sizeof(next));
        CHECK(!extension.Hid.partial[pen].got);
    } else if (test == 8 || test == 11 || test == 28) {
        const ULONG sequence = extension.FitSequence;
        LONG prior_q[6];
        memcpy(prior_q, extension.Eng.fit_q, sizeof(prior_q));
        record.mode = 2;
        record.points = 4;
        record.q[0] = -8192;
        record.q[2] = record.q[4] = 8192;
        record.rotation = RDCH_CAL_UNBOUND;
        record.revision = ++store_revision;
        if (test == 8) {
            FILE_OBJECT other = {0};
            unsigned reads = binding_values;
            CHECK(OpenControl(&other, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
            change_cal_readback = TRUE;
            CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation,
                              RDCH_CAP_REAPPLY, 0, &record, buf) == 8);
            CHECK(binding_values == reads + 1 && !extension.Capture.write.value);
            CHECK(CaptureCall(&other, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            CHECK(CaptureCall(&other, RDCHCTL_CAL_END, 1, generation, 0,
                              rdch_get32(buf + 16), NULL, buf) == 0);
            change_cal_readback = FALSE;
        }
        CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation,
                          RDCH_CAP_REAPPLY, 0, &record, buf) == 0);
        token = rdch_get32(buf + 24);
        if (test == 11) {
            surprise_on_cal_read = CreateFiber(0, CaptureSurprise, NULL);
            CHECK(surprise_on_cal_read);
            snapshot_gate_wait = TRUE;
        }
        reject_fit = test == 28;
        CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, 1, generation,
                          0, token, NULL, buf) == (test == 28 ? 8U : test == 11 ? 6U : 0U));
        reject_fit = FALSE;
        CHECK(!extension.Capture.write.value &&
              extension.FitRevision == store_revision - (test != 8));
        if (test == 8) {
            unsigned round;
            /* The finger was up, so the next touch works at once. One that is
               down while a fit goes in gives nothing until it lifts. */
            Input(&extension, down, sizeof(down));
            CHECK(extension.GestureOwner);
            for (round = 0; round < 2; round++) {
                record.revision = ++store_revision;
                CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation,
                                  RDCH_CAP_REAPPLY, 0, &record, buf) == 0);
                CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, 1, generation,
                                  0, rdch_get32(buf + 24), NULL, buf) == 0);
                CHECK(!extension.GestureOwner);
                Input(&extension, down, sizeof(down));
                CHECK(!extension.GestureOwner == !round);
                Input(&extension, up, sizeof(up));
            }
            /* The same after a capture that ends with the finger up. */
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
            Input(&extension, down, sizeof(down));
            Input(&extension, up, sizeof(up));
            CHECK(!extension.GestureOwner);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
            Input(&extension, down, sizeof(down));
            CHECK(extension.GestureOwner);
            /* As after a start, with no report since: the first touch is
             * the first sample. */
            Input(&extension, up, sizeof(up));
            extension.ToolUp = extension.ToolDown = 0;
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
            Input(&extension, down, sizeof(down));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation, 0, token, NULL, buf) == 0 &&
                  rdch_get16(buf + 24) == 1);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
            /* A contact the last capture left down is not the first sample. */
            Input(&extension, up, sizeof(up));
            extension.ToolUp = extension.ToolDown = 0;
            extension.WaitForUp = 1UL << tw_hid_collection(&extension.Hid, 1);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
            Input(&extension, down, sizeof(down));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation, 0, token, NULL, buf) == 0 &&
                  !rdch_get16(buf + 24));
            Input(&extension, up, sizeof(up));
            CHECK(!extension.WaitForUp);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
        }
        if (test == 28) {
            CHECK(!rdch_get32(buf + 16));
            CHECK(extension.FitSequence == sequence &&
                  !memcmp(extension.Eng.fit_q, prior_q, sizeof(prior_q)));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, 1, generation,
                              0, 0, NULL, buf) == 0);
            CHECK(rdch_get32(buf + 28) == store_revision - 1);
        }
        if (surprise_on_cal_read) {
            SwitchToFiber(surprise_on_cal_read);
            CHECK(extension.Stopping && !extension.Capture.write.value);
            DeleteFiber(surprise_on_cal_read);
            surprise_on_cal_read = NULL;
            snapshot_gate_wait = FALSE;
        }
    } else if (test == 9 || test == 10) {
        UCHAR invalid[9] = {1, 40, 70, 1, 0};
        int screen = tw_hid_collection(&extension.Hid, 1);
        CHECK(screen >= 0);
        extension.Hid.d[screen].s[0].conf = extension.Hid.d[screen].s[0].tip;
        extension.Hid.d[screen].s[0].conf.off += 8;
        Input(&extension, down, sizeof(down));
        token = 0;
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
        token = rdch_get32(buf + 16);
        if (test == 10)
            CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
        Input(&extension, invalid, sizeof(invalid));
        Input(&extension, down, sizeof(down));
        if (test == 9)
            CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation,
                              0, token, NULL, buf) == 0 && !rdch_get16(buf + 24));
        else
            CHECK(!extension.GestureOwner);
    } else if (test == 12) {
        const UCHAR prefix[] = {1, 40, 70, 1, 2, 0, 0, 0, 0};
        const UCHAR down_frame[] = {1, 40, 70, 1, 1, 0, 0, 0, 0};
        Input(&extension, prefix, sizeof(prefix));
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
        token = rdch_get32(buf + 16);
        Input(&extension, up, sizeof(up));
        Input(&extension, down_frame, sizeof(down_frame));
        CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation,
                          0, token, NULL, buf) == 0 && !rdch_get16(buf + 24));
    } else if (test == 26) {
        CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, 1, generation, 0, 0, NULL, buf) == 0);
        CHECK(rdch_get16(buf + 24) && !rdch_get32(buf + 28));
        extension.LastPointer[0].buttons = TW_BTN_LEFT;
        CHECK(!extension.PointerOwner[0]);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 10);
        CHECK(!extension.Capture.lease.value && extension.LastPointer[0].buttons == TW_BTN_LEFT);
        extension.LastPointer[0].buttons = 0;
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0,
                          rdch_get32(buf + 16), NULL, buf) == 0);
    } else if (test == 25) {
        char original;
        AddTestDevice(&peer, &peer_hid, &peer_x);
        peer_x.Hid = extension.Hid;
        peer_x.CaptureInputMask = extension.CaptureInputMask;
        memcpy(peer_x.CalibrationId, extension.CalibrationId, sizeof(peer_x.CalibrationId));
        peer_x.StatusKinds = extension.StatusKinds;
        peer_x.CaptureNameVerified = TRUE;
        peer_x.Started = peer_x.Powered = TRUE;
        peer_x.Stopping = FALSE;
        StartCapture(&peer_x, NULL);
        record.revision = store_revision + 1;
        CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation,
                          RDCH_CAP_RESET, 0, &record, buf) == 0);
        token = rdch_get32(buf + 24);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 2, peer_x.FillGeneration,
                          1, 0, NULL, buf) == 5);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 2, peer_x.FillGeneration,
                          RDCH_CAP_REPAIR, 0, &record, buf) == 5);
        original = peer_x.CalibrationId[0];
        peer_x.CalibrationId[0] = 'X';
        CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 2, peer_x.FillGeneration,
                          RDCH_CAP_RESET, 0, &record, buf) == 0);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 2, peer_x.FillGeneration,
                          0, rdch_get32(buf + 24), NULL, buf) == 0);
        CHECK(extension.Capture.write.value == token);
        peer_x.CalibrationId[0] = original;
        peer_x.Started = peer_x.Powered = FALSE;
        peer_x.Stopping = TRUE;
        PnpDevice(&peer, IRP_MN_REMOVE_DEVICE);
    } else if (test == 18 || test == 19 || test == 22 || test == 23) {
        const UCHAR pen_down[] = {2, PEN_RANGE | PEN_TIP, 10, 20, 1};
        const UCHAR pen_up[] = {2, PEN_RANGE, 10, 20, 1};
        UCHAR report[TOUCH_ABSOLUTE_BYTES];
        unsigned reads;
        const ULONG prior = store_revision;
        LONG prior_q[6];
        memcpy(prior_q, extension.Eng.fit_q, sizeof(prior_q));
        if (test != 23) CheckCalibrationDelivery(TRUE);
        record.mode = 2;
        record.points = 4;
        record.q[0] = -8192;
        record.q[2] = record.q[4] = 8192;
        record.rotation = RDCH_CAL_UNBOUND;
        record.revision = prior + 1;
        if (test == 23) {
            Input(&extension, pen_down, sizeof(pen_down));
            ReadAbsolute(0, report);
            ReadAbsolute(TW_BTN_LEFT, report);
            extension.Eng.px = 45678;
            extension.Eng.py = 54321;
            record.q[5] = 1024;
            change_cal_readback = TRUE;
        }
        CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation,
                          RDCH_CAP_REPAIR, 0, &record, buf) == 0);
        token = rdch_get32(buf + 24);
        ++store_revision;
        calibration_start_case = test == 18 ? CAL_START_BACKUP :
                                 test == 19 ? CAL_START_DAMAGED : CAL_START_SEALED;
        if (test == 22) {
            Pnp(IRP_MN_STOP_DEVICE);
            CHECK(!extension.Capture.write.value);
            Pnp(IRP_MN_START_DEVICE);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, 1, generation, 0, token, NULL, buf) == 6);
        } else {
            reads = binding_values;
            if (test == 23) {
                CTL_PACKET cmd;
                InitCommand(&cmd, TWC_RELOAD);
                CHECK(SendCommand(&cmd) == STATUS_SUCCESS);
                CHECK(binding_values == reads && extension.FitRevision == prior &&
                      !memcmp(extension.Eng.fit_q, prior_q, sizeof(prior_q)));
            }
            CHECK(CaptureCall(&file, RDCHCTL_CAL_APPLY, 1, generation, 0, token, NULL, buf) ==
                  (test == 23 ? 0U : 8U));
            CHECK(binding_values == reads + 1);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, 1, generation, 0, 0, NULL, buf) == 0);
            CHECK(rdch_get32(buf + 28) == (test == 23 ? store_revision : prior));
            if (test == 23) {
                CHECK(extension.Eng.fit_q[5] == 1024);
                ReadText();
                CHECK(!strstr(head_text, "pointer x=45678 y=54321") &&
                      !strstr(ring_text, "pointer x=45678 y=54321"));
                ReadAbsolute(0, report);
                Input(&extension, pen_down, sizeof(pen_down));
                CHECK(!extension.GestureOwner);
                Input(&extension, pen_up, sizeof(pen_up));
                Input(&extension, pen_down, sizeof(pen_down));
                CHECK(extension.GestureOwner);
            } else {
                CHECK(!memcmp(extension.Eng.fit_q, prior_q, sizeof(prior_q)));
            }
        }
    } else if (test == 20 || test == 21) {
        const UCHAR pen_down[] = {2, PEN_RANGE | PEN_TIP, 10, 20, 1};
        const UCHAR eraser[] = {2, PEN_RANGE | PEN_ERASER, 10, 20, 1};
        const UCHAR pen_up[] = {2, PEN_RANGE, 10, 20, 1};
        const UCHAR prefix[] = {1, 0, 0, 0, 2, 0, 0, 0, 0};
        const UCHAR screen_down[] = {1, 40, 70, 1, 1, 0, 0, 0, 0};
        if (test == 20) {
#ifdef RDCTOUCH_NT_CONTROL
            Input(&extension, prefix, sizeof(prefix));
            test_shared.ActiveConsoleId = request_session = 7;
            Input(&extension, up, sizeof(up));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
            Input(&extension, screen_down, sizeof(screen_down));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation,
                              0, token, NULL, buf) == 0 && !rdch_get16(buf + 24));
#else
            (void)prefix; (void)screen_down;
#endif
        } else {
            capture_fixture_kind = RDCH_ST_KIND_PEN;
            Input(&extension, pen_down, sizeof(pen_down));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 2, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
            Input(&extension, eraser, sizeof(eraser));
            Input(&extension, pen_down, sizeof(pen_down));
            CHECK(!extension.GestureOwner);
            Input(&extension, pen_up, sizeof(pen_up));
            Input(&extension, pen_down, sizeof(pen_down));
            CHECK(extension.GestureOwner);
        }
    } else if (test >= 13) {
        FILE_OBJECT other = {0};
        ULONG_PTR bytes;
        CHECK(OpenControl(&other, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
        if (test == 17) {
#ifndef RDCTOUCH_NT_CONTROL
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 10);
#endif
        } else if (test == 13) {
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
#ifdef RDCTOUCH_NT_CONTROL
            CHECK(CaptureCall(&other, RDCHCTL_CAL_READ, 1, generation,
                              0, token, NULL, buf) == 6);
            ++request_session;
            rdch_put16(buf + 20, 0);
            CHECK(ControlOnFile(control_device, &file, RDCHCTL_CAL_READ, buf, 24, 224,
                                &bytes) == STATUS_ACCESS_DENIED && !bytes);
            --request_session;
#else
            CHECK(CaptureCall(&other, RDCHCTL_CAL_READ, 1, generation,
                              0, token, NULL, buf) == 0);
#endif
            CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation, 0, token, NULL, buf) == 0);
            record.revision = 1;
            CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation, RDCH_CAP_RESET,
                              0, &record, buf) == 0);
            token = rdch_get32(buf + 24);
#ifdef RDCTOUCH_NT_CONTROL
            CHECK(CaptureCall(&other, RDCHCTL_CAL_APPLY, 1, generation,
                              0, token, NULL, buf) == 6);
            irp = InitIrp(&cleanup, TRUE);
            IoGetCurrentIrpStackLocation(irp)->MajorFunction = IRP_MJ_CLEANUP;
            IoGetCurrentIrpStackLocation(irp)->FileObject = &file;
            CHECK(driver.MajorFunction[IRP_MJ_CLEANUP](control_device, irp) == STATUS_SUCCESS);
            CHECK(!extension.Capture.write.value);
#else
            CHECK(CaptureCall(&other, RDCHCTL_CAL_END, 1, generation,
                              0, token, NULL, buf) == 0);
#endif
            CHECK(CaptureCall(&other, RDCHCTL_CAL_APPLY, 1, generation, 0, token, NULL, buf) == 6);
        } else if (test == 14) {
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation, 1, 0, NULL, buf) == 0);
            token = rdch_get32(buf + 16);
            CHECK(extension.TimerOn);
            ticks += 501;
            extension.Dpc.DeferredRoutine(&extension.Dpc, &extension, NULL, NULL);
            CHECK(!extension.Capture.lease.value);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation, 0, token, NULL, buf) == 7);
        } else if (test == 15) {
            memset(buf, 0, sizeof(buf));
            rdch_put16(buf, 1);
            rdch_put32(buf + 4, 1);
            rdch_put32(buf + 8, generation);
            rdch_put16(buf + 12, RDCH_ST_KIND_SCREEN);
            rdch_put16(buf + 14, 1);
            CHECK(ControlOnFile(control_device, &file, RDCHCTL_CAL_BEGIN, buf, 23, 224,
                                &bytes) == STATUS_INVALID_PARAMETER && !bytes);
            CHECK(ControlOnFile(control_device, &file, RDCHCTL_CAL_BEGIN, buf, 24, 39,
                                &bytes) == STATUS_BUFFER_TOO_SMALL && !bytes);
            buf[22] = 1;
            CHECK(ControlOnFile(control_device, &file, RDCHCTL_CAL_BEGIN, buf, 24, 224,
                                &bytes) == STATUS_INVALID_PARAMETER && !bytes);
            CHECK(!extension.Capture.lease.value);
        } else {
            record.revision = store_revision;
            CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation, RDCH_CAP_RESET,
                              0, &record, buf) == 0);
            token = rdch_get32(buf + 24);
            calibration_start_case = CAL_START_RESET;
#ifdef RDCTOUCH_NT_CONTROL
            CHECK(CaptureCall(&other, RDCHCTL_CAL_APPLY, 1, generation, 0, token, NULL, buf) == 6);
#else
            CHECK(CaptureCall(&other, RDCHCTL_CAL_APPLY, 1, generation, 0, token, NULL, buf) == 0);
#endif
        }
    } else if (test == 2) {
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation - 1,
                          1, 0, NULL, buf) == 6);
    } else if (test == 3) {
        CHECK(!extension.CalibrationId[0]);
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation,
                          1, 0, NULL, buf) == 10);
    } else {
        if (test == 5 || test == 6) CheckCalibrationDelivery(TRUE);
        if (test == 1) Input(&extension, down, sizeof(down));
        CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, generation,
                          1, 0, NULL, buf) == 0);
        token = rdch_get32(buf + 16);
        CHECK(token && rdch_get16(buf + 26) == 65535);
        CHECK(Control(control_device, RDCHCTL_STATUS, buf, 0, sizeof(buf), &used) == STATUS_SUCCESS);
        CHECK(used == 40 && (rdch_get32(buf + 28) & RDCH_ST_S_CALIBRATING) &&
              !(rdch_get32(buf + 28) & RDCH_ST_S_TOUCHING));
        CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_DEVICE_BUSY && !snapshot_bytes);
        CHECK(Control(control_device, RDCHCTL_GET_LOG, buf, 0, sizeof(buf), &used) ==
              STATUS_DEVICE_BUSY && !used);
        if (test == 1) {
            AddTestDevice(&peer, &peer_hid, &peer_x);
            /* The harness can run one device worker. Give the peer its
             * delivery state without starting another USB reader. */
            peer_x.Hid = extension.Hid;
            peer_x.CaptureInputMask = extension.CaptureInputMask;
            memcpy(peer_x.CalibrationId, extension.CalibrationId, sizeof(peer_x.CalibrationId));
            peer_x.StatusKinds = extension.StatusKinds;
            peer_x.Started = peer_x.Powered = TRUE;
            peer_x.Stopping = FALSE;
            {
                struct rdch_cal_record fit;
                BOOLEAN sealed;
                ReadStartCalibration(&peer_x, &fit, &sealed);
            }
            StartCapture(&peer_x, NULL);
            CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 2, peer_x.FillGeneration,
                              1, 0, NULL, buf) == 5);
            peer_x.Started = peer_x.Powered = FALSE;
            peer_x.Stopping = TRUE;
            PnpDevice(&peer, IRP_MN_REMOVE_DEVICE);
            Input(&extension, down, sizeof(down));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation,
                              0, token, NULL, buf) == 0 && !rdch_get16(buf + 24));
        }
        Input(&extension, up, sizeof(up));
        Input(&extension, down, sizeof(down));
        CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation,
                          0, token, NULL, buf) == 0 && rdch_get16(buf + 24) == 2);
        CHECK(rdch_get16(buf + 48) == 40 * 65535UL / 255 &&
              rdch_get16(buf + 50) == 70 * 65535UL / 255 &&
              rdch_get16(buf + 52) & RDCH_CAP_DOWN);
        if (test <= 1) {
#ifdef RDCTOUCH_NT_CONTROL
            if (test == 1) {
                irp = InitIrp(&cleanup, TRUE);
                IoGetCurrentIrpStackLocation(irp)->MajorFunction = IRP_MJ_CLEANUP;
                IoGetCurrentIrpStackLocation(irp)->FileObject = &file;
                CHECK(driver.MajorFunction[IRP_MJ_CLEANUP](control_device, irp) == STATUS_SUCCESS);
                CHECK(!file.FsContext);
                CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
                CHECK(CaptureCall(&file, RDCHCTL_CAL_READ, 1, generation,
                                  0, token, NULL, buf) == 6);
            } else
#else
            (void)cleanup;
            (void)irp;
#endif
                CHECK(CaptureCall(&file, RDCHCTL_CAL_END, 1, generation,
                                  0, token, NULL, buf) == 0);
            CHECK(!extension.GestureOwner);
            Input(&extension, down, sizeof(down));
            CHECK(!extension.GestureOwner);
            Input(&extension, up, sizeof(up));
            Input(&extension, down, sizeof(down));
            CHECK(extension.GestureOwner);
        } else {
            record.mode = 2;
            record.points = 4;
            record.q[0] = -8192;
            record.q[2] = record.q[4] = 8192;
            record.rotation = RDCH_CAL_UNBOUND;
            record.revision = store_revision + 1;
            CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, 1, generation,
                              0, token, &record, buf) == 0);
            token = rdch_get32(buf + 24);
            calibration_start_case = CAL_START_SEALED;
            ++store_revision;
            change_cal_readback = test == 5;
            if (test == 6) extension.ReadHalted = TRUE;
            {
                unsigned reads = binding_values;
                ULONG result = CaptureCall(&file, RDCHCTL_CAL_APPLY, 1, generation,
                                           0, token, NULL, buf);
                CHECK(result == (test == 5 ? 8U : test == 6 ? 9U : 0U));
                CHECK(binding_values == reads + 1 && !binding_handles);
            }
            CHECK(extension.FitRevision == (test == 4 ? record.revision : record.revision - 1));
            CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, 1, generation,
                              0, 0, NULL, buf) == 0);
            CHECK(rdch_get16(buf + 24) == strlen(extension.CalibrationId) &&
                  rdch_get32(buf + 28) == extension.FitRevision);
            extension.ReadHalted = FALSE;
            if (test == 5 || test == 6)
                CHECK(extension.Eng.fit_mode == 2 && extension.Eng.fit_q[0] == -8192 &&
                      extension.Eng.fit_q[5] == 0);
            if (test == 4) {
                Input(&extension, up, sizeof(up));
                CheckCalibrationDelivery(TRUE);
            }
            if (test == 6) {
                Pnp(IRP_MN_STOP_DEVICE);
                Pnp(IRP_MN_START_DEVICE);
                CHECK(extension.FitRevision == record.revision && extension.Eng.fit_mode == 2);
            }
        }
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

#ifndef RDCTOUCH_NT_CONTROL
static void DiagStartCalibration95(void)
{
    BOOLEAN affine = calibration_start_case == CAL_START_95_CANONICAL ||
                     calibration_start_case == CAL_START_95_BACKUP;
    BOOLEAN sealed = calibration_start_case == CAL_START_95_BACKUP;
    BOOLEAN reads_values = calibration_start_case != CAL_START_95_TWIN &&
                           calibration_start_case != CAL_START_95_ABSENT;
    unsigned state = calibration_start_case == CAL_START_95_CANONICAL ||
                     calibration_start_case == CAL_START_95_ABSENT ? 1 : 3;

    CHECK(g_Hosted95 && !g_HostedNt);
    screen_reports = TRUE;
    StartWithCalibration(affine, affine ? store_revision : 0, sealed);
    CHECK(start_spelling_lookups == (reads_values ? 2U : 1U));
    CHECK(binding_values == (reads_values ? 2U : 0U) && !binding_queries);
    CheckStartCalibration(state, affine, sealed);
    if (calibration_start_case == CAL_START_95_DUPLICATE)
        CHECK(!extension.CaptureNameVerified);
    Pnp(IRP_MN_STOP_DEVICE);
}

/* An invalid DevLoader leaves the host unknown and the valid 98/Me store unused. */
static void DiagStartLoaderUnknown(void)
{
    FILE_OBJECT file = {0};
    struct rdch_cal_record record = {0};
    UCHAR buf[224];
    ULONG_PTR used;
    ULONG slot, generation;

    CHECK(g_HostUnknown && !g_Hosted95 && !g_HostedNt && !g_CalibrationRoot);
    screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Started && !calibration_roots && !binding_values && !binding_handles);
    CHECK(!extension.CaptureNameVerified);
    CHECK(!extension.FitRevision && !extension.Eng.fit_mode);
    CHECK(!extension.Capture.route.binding && !extension.Capture.route.binding_len);
    slot = extension.CaptureSlot;
    generation = extension.FillGeneration;
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, slot, generation, 0, 0, NULL, buf) == 10);
    CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, slot, generation, 1, 0, NULL, buf) == 10);
    record.mode = 2;
    record.points = 4;
    record.q[0] = -8192;
    record.q[2] = record.q[4] = 8192;
    record.rotation = RDCH_CAL_UNBOUND;
    record.revision = store_revision + 1;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, slot, generation,
                      RDCH_CAP_SAVE_FIT, 1, &record, buf) == 10);
    memset(&record, 0, sizeof(record));
    record.revision = store_revision + 1;
    CHECK(CaptureCall(&file, RDCHCTL_CAL_SAVE, slot, generation,
                      RDCH_CAP_RESET, 0, &record, buf) == 10);
    CHECK(Control(control_device, RDCHCTL_STATUS, buf, 0, 40, &used) == STATUS_SUCCESS);
    CHECK(used == 40 && rdch_get32(buf + 16) == slot);
    CHECK(!(rdch_get16(buf + 38) & (RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_CAPTURE_READY |
                                    RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET)));
    CHECK(!calibration_roots && !binding_values);
    Pnp(IRP_MN_STOP_DEVICE);
}
#endif

static void DiagStartCalibration(void)
{
    BOOLEAN affine = (calibration_start_case >= CAL_START_CANONICAL &&
                      calibration_start_case <= CAL_START_DAMAGED) ||
                     calibration_start_case == CAL_START_SEALED ||
                     calibration_start_case == CAL_START_HOSTED_NT;
    BOOLEAN saved = affine || calibration_start_case == CAL_START_RESET;
    BOOLEAN sealed = saved && calibration_start_case != CAL_START_CANONICAL;
    unsigned state = calibration_start_case == CAL_START_TRANSIENT ? 2 :
                     calibration_start_case == CAL_START_BACKUP ||
                     calibration_start_case == CAL_START_DAMAGED ||
                     calibration_start_case == CAL_START_UNREADABLE ? 3 : 1;

#ifndef RDCTOUCH_NT_CONTROL
    if (BindingHost95()) {
        DiagStartCalibration95();
        return;
    }
    if (calibration_start_case >= CAL_START_LOADER_UNREAD) {
        DiagStartLoaderUnknown();
        return;
    }
    if (calibration_start_case == CAL_START_9X_DUPLICATE) {
        screen_reports = TRUE;
        StartWithCalibration(FALSE, 0, FALSE);
        CHECK(!binding_values && !extension.CaptureNameVerified);
        Pnp(IRP_MN_STOP_DEVICE);
        return;
    }
#endif
    screen_reports = TRUE;
    transient_cal_read_fails = calibration_start_case == CAL_START_TRANSIENT;
    StartWithCalibration(affine, saved ? store_revision : 0, sealed);
    transient_cal_read_fails = FALSE;
    CHECK(binding_values >= 2);
    CheckStartCalibration(state, affine, sealed);
    if (calibration_start_case == CAL_START_TRANSIENT) {
        tw_u16 x = 1234, y = 2345;
        CHECK(!extension.FitRevision && !extension.Eng.fit_mode);
        tw_cal_map(&extension.Eng, &x, &y);
        CHECK(x == 1234 && y == 2345);
        CheckStartCalibration(2, FALSE, FALSE);
        Pnp(IRP_MN_STOP_DEVICE);
        StartWithCalibration(TRUE, store_revision, TRUE);
        CheckStartCalibration(1, TRUE, TRUE);
    } else if (saved) {
        if (state == 1) {
            ++store_revision;
            CheckStartCalibration(2, affine, sealed);
        }
        Pnp(IRP_MN_STOP_DEVICE);
        CHECK(!extension.FitRevision && !extension.FitSealVerified);
        calibration_start_case = CAL_START_NONE;
        StartWithCalibration(FALSE, 0, FALSE);
        CheckStartCalibration(1, FALSE, FALSE);
    }
    Pnp(IRP_MN_STOP_DEVICE);
}

static void DiagSnapshotReview(const char *name)
{
    static UCHAR large_report[RDCH_SN_REPORT_DESC_MAX];
    const UCHAR *b;
    ULONG i, old_bytes;
    UCHAR *old_report;
    CTL_PACKET cmd;
    TEST_IRP read;
    UCHAR report[9];
    BOOLEAN clear_idle = !strcmp(name, "snapshot-clear-idle");
    BOOLEAN clear_stop = !strcmp(name, "snapshot-clear-stop");
    UCHAR touch[] = {1, 2, 3, 1, 0, 0, 0, 0, 0};

    if (!strcmp(name, "snapshot-cut-failed")) {
        const UCHAR *persisted, *live;
        short_large_descriptor = TRUE;
        CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_DATA_ERROR);
        b = FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_REFUSED_START);
        CHECK(b && !FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_TRANSFER));
        persisted = b;
        b = RefusedDescriptor(b, RDCH_SN_REPORT_DESC);
        CHECK(b && rdch_get32(b - 4) == RDCH_SN_DESC_DATA + RDCH_SN_REPORT_DESC_MAX);
        CHECK(rdch_get32(b + RDCH_SN_DESC_DECLARED) == 5000);
        CHECK(rdch_get32(b + RDCH_SN_DESC_STATUS) == (ULONG)STATUS_DEVICE_DATA_ERROR);
        CHECK(rdch_get32(b + RDCH_SN_DESC_FLAGS) == (RDCH_SN_DESC_CUT | RDCH_SN_DESC_FAILED));
        CHECK(!extension.CaptureLength && !extension.TransferSafe);
        CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
        live = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START);
        CHECK(live && rdch_get32(live - 4) == rdch_get32(persisted - 4) &&
              !memcmp(live, persisted, rdch_get32(persisted - 4)));
    } else if (!strcmp(name, "snapshot-bad-device") || !strcmp(name, "snapshot-bad-config")) {
        bad_device_type = !strcmp(name, "snapshot-bad-device");
        bad_config_body = !bad_device_type;
        CHECK(!NT_SUCCESS(PnpStatus(&fdo, IRP_MN_START_DEVICE)));
        b = FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_REFUSED_START);
        CHECK(b && rdch_get32(b + RDCH_SN_REF_DETAIL) == TOUCH_DETAIL_CONFIG);
        {
            const UCHAR *id = RefusedDescriptor(b, RDCH_SN_IDENTITY);
            CHECK(id);
            id += RDCH_SN_ID_ROUTE_DATA;
            CHECK(id[RDCH_SN_ID_USB_INTERFACE] == RDCH_SN_USB_UNKNOWN);
            CHECK(id[RDCH_SN_ID_USB_CLASS] == RDCH_SN_USB_UNKNOWN);
            CHECK(id[RDCH_SN_ID_USB_SUBCLASS] == RDCH_SN_USB_UNKNOWN);
            CHECK(id[RDCH_SN_ID_USB_PROTOCOL] == RDCH_SN_USB_UNKNOWN);
        }
        CHECK(!!RefusedDescriptor(b, RDCH_SN_USB_DEVICE) == bad_config_body);
        b = RefusedDescriptor(b, RDCH_SN_USB_CONFIG);
        if (bad_config_body)
            CHECK(b && !memcmp(b + RDCH_SN_CFG_DATA, config_descriptor, sizeof(extension.ConfigHead)));
        else CHECK(!b);
        CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
        CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START));
    } else if (!strcmp(name, "snapshot-clear-open") || !strcmp(name, "snapshot-clear-query") ||
               !strcmp(name, "snapshot-clear-write") || clear_idle || clear_stop ||
               !strncmp(name, "snapshot-completion", 19)) {
        if (!strncmp(name, "snapshot-completion", 19)) on_complete = CheckRefusedCompletion;
        if (on_complete) {
            refused_start_present = FALSE;
            refused_start_bytes = 0;
            thread_status = STATUS_UNSUCCESSFUL;
            capture_open_failures = !strcmp(name, "snapshot-completion-open");
            capture_save_failures = !strcmp(name, "snapshot-completion-write");
            CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL);
            CHECK(!on_complete);
        } else {
            CHECK(StartRefused(&extension, STATUS_UNSUCCESSFUL, TOUCH_DETAIL_CONFIG) == STATUS_UNSUCCESSFUL);
            capture_open_failures = !strcmp(name, "snapshot-clear-open");
            capture_query_failures = !strcmp(name, "snapshot-clear-query");
            capture_clear_failures = clear_idle ? 2 : clear_stop ? 4 :
                !strcmp(name, "snapshot-clear-write");
            Pnp(IRP_MN_START_DEVICE);
            if (clear_stop) {
                SwitchToFiber(worker_fiber);
                SwitchToFiber(worker_fiber);
                SwitchToFiber(worker_fiber);
                CHECK(!capture_clear_failures && capture_retry_timeouts == 2);
                CHECK(refused_start_bytes != 0);
                Pnp(IRP_MN_STOP_DEVICE);
            } else {
                RunDpc();
                if (extension.Work.Header.SignalState) SwitchToFiber(worker_fiber);
                if (clear_idle) {
                    CHECK(interrupt_irp && !extension.Work.Header.SignalState);
                    SwitchToFiber(worker_fiber);
                    CHECK(capture_retry_timeouts == 1);
                }
            }
            CHECK(refused_start_bytes == 0);
#ifdef RDCTOUCH_NT_CONTROL
            CHECK(capture_queries == 0 && !refused_start_present);
#else
            CHECK(refused_start_present);
#endif
        }
    } else {
        mixed_feature = !strcmp(name, "snapshot-feature");
        mixed_input = !strcmp(name, "snapshot-mixed-id");
        wrong_max_id = !strcmp(name, "snapshot-wrong-id");
        one_bit_count = !strcmp(name, "snapshot-one-bit");
        split_config_value = !strcmp(name, "snapshot-config-value");
        stall_max_feature = one_bit_count || !strcmp(name, "snapshot-hybrid");
        many_fingers = !strcmp(name, "snapshot-clipped") || !strcmp(name, "snapshot-unclipped");
        hybrid_reports = mixed_input;
        contact_reports = !mixed_feature && !wrong_max_id;
        screen_reports = many_fingers || stall_max_feature;
        native_mode = mixed_input || !strcmp(name, "snapshot-delivery") ||
            !strcmp(name, "snapshot-overflow") || !strcmp(name, "snapshot-unclipped") ||
            !strcmp(name, "snapshot-handoff") || !strcmp(name, "snapshot-eviction");
        report_high_speed = !strcmp(name, "snapshot-high-speed");
        if (binding_case == 11 || BindingIad() || binding_case == BIND_NEW_LIFETIME)
            screen_reports = TRUE;
        if (binding_case == BIND_ENUM_FAILED || binding_case == BIND_QUERY_CHURN ||
            binding_case == 6) screen_reports = TRUE;
        if (binding_case == 19) native_mode = TRUE;
        Pnp(IRP_MN_START_DEVICE);
        CHECK(!speed_references);
        if (mixed_input) {
            const UCHAR shared[] = {1,2,3,1,0,0,0,0,0,0xA7};
            debug_level = RDCH_LEVEL_DIAG;
            CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
            Input(&extension, shared, sizeof(shared));
            CHECK(extension.CaptureCount == 0);
        }
        if (binding_case) {
            static const unsigned states[] = {0, 1, 1, 2, 3, 3, 3, 3, 0, 0,
                                              2, 0, 0, 0, 0, 2, 2, 0, 2,
                                              0, 0, 2, 0, 3, 2, 0, 0,
                                              0, 0, 0, 0, 0, 3, 3, 2, 0, 0,
                                              2, 2, 2, 0, 3, 0, 0, 0, 3, 0, 0, 2,
                                              0, 0, 2, 0, 0, 0, 0, 0, 0, 2, 0, 3, 3, 3, 0,
                                              0, 2, 2, 0, 1, 3, 3, 3,
                                              3, 3, 3, 1, 3, 3, 3, 3,
                                              3, 3, 2};
            unsigned pools = allocs;
            CHECK(binding_case < RTL_NUMBER_OF(states));
            if (binding_case == BIND_HOST_SAME) {
                CAL_SNAPSHOT fit;
                struct rdch_bind_observation state;
                CaptureCalibration(g_Control, extension.DiagIndex, &fit);
                /* Saved-fit publication is deferred. Supply its revision to the comparison. */
                fit.Revision = 1;
                CompareCalibration(&fit, &state);
                state.unchanged = TRUE;
                CHECK(state.canonical == RDCH_BIND_V && state.canonical_revision == fit.Revision);
                CHECK(rdch_bind_state(&state) == states[binding_case]);
            } else {
                const UCHAR *cal;
                CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
                cal = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_CALIB);
                CHECK(cal && rdch_get32(cal + RDCH_SN_CAL_STORE_STATE) == states[binding_case]);
                CHECK(!rdch_get32(cal + RDCH_SN_CAL_REVISION) && !rdch_get32(cal + RDCH_SN_CAL_CRC));
            }
            CHECK(allocs == pools && !binding_handles);
            if (binding_case >= BIND_URB_ERROR && binding_case <= BIND_CANCELLED_URB)
                CHECK(string_reads == 2 && !calibration_roots);
            if (binding_case == BIND_SUBSTITUTED || binding_case == BIND_QUERY_FAILED)
                CHECK(binding_queries == 2 && !binding_values);
            if (binding_case == BIND_ENUM_FAILED || binding_case == BIND_QUERY_CHURN ||
                binding_case == 6) {
                FILE_OBJECT file = {0};
                UCHAR buf[224];
                ULONG_PTR used;
                CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
                CHECK(CaptureCall(&file, RDCHCTL_CAL_BEGIN, 1, extension.FillGeneration,
                                  1, 0, NULL, buf) == 10);
                CHECK(CaptureCall(&file, RDCHCTL_CAL_IDENTITY, 1, extension.FillGeneration,
                                  0, 0, NULL, buf) == 10);
                CHECK(Control(control_device, RDCHCTL_STATUS, buf, 0, sizeof(buf), &used) == STATUS_SUCCESS);
                CHECK(used == 40 && rdch_get16(buf + 38) == RDCH_ST_CAP_OPTIONAL_FIT);
            }
            if (binding_case == BIND_QUERY_CHURN)
                CHECK(binding_queries == 4 && binding_values == 2);
            if (binding_case == BIND_FIRST_LANGUAGE) CHECK(string_reads == 2 && binding_values == 4);
            if (binding_case == BIND_NO_LANGUAGE || binding_case == BIND_RETRY_NO_LANGUAGE)
                CHECK(!extension.CalibrationId[0] && !serial_reads && !calibration_roots &&
                      string_reads == (binding_case == BIND_NO_LANGUAGE ? 1U : 3U));
            if (binding_case == BIND_SHORT_LANGUAGE)
                CHECK(string_reads == 2 && !serial_reads && binding_values == 4);
            if (binding_case == BIND_NEW_LIFETIME)
                CHECK(calibration_roots == 2 && binding_values == 4);
            if (binding_case == BIND_LATE_STRING)
                CHECK(string_reads == 2 && sync_cancelled && sync_completed && !calibration_roots);
            if (binding_case == BIND_SETTLES) CHECK(calibration_reads == 3 && binding_values == 6);
            if (binding_case == BIND_UNREADABLE_BACKUP || binding_case == BIND_HOSTED_NT)
                CHECK(calibration_roots == 2 && binding_values == 4);
            if (binding_case == BIND_NO_POOL || binding_case == BIND_NO_IRP)
                CHECK(!string_reads && !calibration_roots && !fail_pool_request && !fail_irp_request);
            if (binding_case == BIND_ENUM_FAILED)
                CHECK(binding_enumerations == 3 && !binding_values);
            if ((binding_case >= BIND_CASE_PAIR && binding_case <= BIND_HOST_EXACT_FIRST) ||
                binding_case == BIND_HOST_NT_EXACT_FIRST) {
                CHECK(calibration_reads == 2 && !binding_queries && !binding_values);
                CHECK(binding_enumerations == (binding_case == BIND_NO_MATCH ? 4U : 6U));
            }
            if (binding_case == BIND_CANCELLED_IRP || binding_case == BIND_DENIED_STALL ||
                binding_case == BIND_PENDING_URB)
                CHECK(string_reads == 2 && !calibration_roots);
            if (binding_case == BIND_HOST_STALL) CHECK(string_reads == 3 && binding_values == 4);
            if (binding_case == 8) CHECK(calibration_reads == 3);
            if (binding_case == 9) CHECK(calibration_reads == 2);
            if (binding_case == 17) CHECK(string_reads == 4 && !calibration_roots);
            if (binding_case == 19) CHECK(string_reads == 2 && !calibration_roots);
            if (binding_case == 20) CHECK(string_reads == 3 && !calibration_roots);
            if (binding_case == 25 || binding_case == 26) CHECK(string_reads == 4 && !calibration_roots);
            if (binding_case == 21) CHECK(!string_reads);
            if (BindingIad()) CHECK(extension.Iface == 4 && extension.Started);
            if (binding_case == 22)
                CHECK(!extension.CalibrationId[0] && !string_reads && !calibration_roots);
            if (binding_case == BIND_IAD_NONE || binding_case == BIND_IAD_SINGLE)
                CHECK(!strcmp(extension.CalibrationId, "USB_1209_0005_I04_SOK"));
            if (binding_case == BIND_ALLOC_LATE || binding_case == BIND_NO_URB)
                CHECK(!string_reads && !binding_alloc_late && !fail_pool_request);
            if (binding_case == BIND_INLINE_LATE) {
                CHECK(string_reads == 2 && !calibration_roots && !sync_cancelled);
                late_string_page = VirtualAlloc(NULL, 255, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
                CHECK(late_string_page != NULL);
                CHECK(FetchString(&extension, 3, 0x0409, late_string_page, 255,
                                  KeQueryInterruptTime() + 5000000, FALSE) == STRING_TRANSIENT);
                CHECK(VirtualFree(late_string_page, 0, MEM_RELEASE));
                late_string_page = NULL;
                CHECK(!sync_cancelled && allocs == pools);
            }

            if (binding_case >= BIND_ROOT_DENIED && binding_case <= BIND_KEY_DENIED) {
                CHECK(calibration_roots == 2 && !binding_values && !binding_queries);
                CHECK(calibration_reads == (binding_case == BIND_KEY_DENIED ? 2U : 0U));
            }
            if (binding_case == BIND_BRIDGE_NT || binding_case == BIND_BRIDGE_95 ||
                binding_case == BIND_REAL_STALL_NT_HOST || binding_case == BIND_REAL_STALL_95)
                CHECK(string_reads == 2 && !extension.CalibrationId[0] && !calibration_roots);
            if (binding_case == BIND_REAL_STALL)
                CHECK(string_reads == 3 && !strcmp(extension.CalibrationId, "USB_1209_0005_I00"));
#ifndef RDCTOUCH_NT_CONTROL
            if (BindingNtkern()) {
                CHECK(g_DeviceParameters && !g_Hosted95 && !g_HostedNt);
                CHECK(calibration_roots == 2 && binding_values == 4 && !binding_queries);
                CHECK(binding_enumerations == (binding_case == BIND_9X_LATE_TWIN ? 10U :
                      binding_case == BIND_9X_REMOVED ? 6U : 8U));
            }
            if (BindingHost95() && extension.CalibrationId[0]) {
                CHECK(calibration_roots == 2 && !binding_queries);
                if (binding_case == BIND_HOST_LATE_EXACT_FIRST ||
                    binding_case == BIND_HOST_LATE_TWIN_FIRST)
                    CHECK(binding_enumerations == 10 && binding_values == 4);
                else if (binding_case == BIND_HOST_INITIAL_CASE)
                    CHECK(binding_enumerations == 4 && !binding_values);
                else if (binding_case == BIND_HOST_REMOVED || binding_case == BIND_HOST_ENUM_ERROR)
                    CHECK(binding_enumerations == 6 && binding_values == 4);
                else if (binding_case != BIND_HOST_EXACT_FIRST)
                    CHECK(binding_enumerations == 8 && binding_values == 4);
            }
#endif
            if (binding_case >= 11 && binding_case <= 14)
                CHECK(!calibration_roots && string_reads == binding_case - 10);
            if (binding_case == 11 || BindingIad() || binding_case == BIND_NEW_LIFETIME) {
                struct tw_config ordinary;
                USHORT x, y;
                touch[1] = 40;
                touch[2] = 70;
                x = (USHORT)(touch[1] * 65535UL / 255);
                y = (USHORT)(touch[2] * 65535UL / 255);
                tw_config_default(&ordinary);
                tw_config_set(&ordinary, "XMin", 1000);
                tw_config_set(&ordinary, "XMax", 60000);
                tw_config_set(&ordinary, "InvertX", 1);
                tw_cal_orient(&ordinary, &x, &y);
                tw_cal_scale(&ordinary, &x, &y);
                Input(&extension, touch, sizeof(touch));
                Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
                CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS &&
                      read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES);
                CHECK(rdch_get16(report + 2) == (x >> 1) && rdch_get16(report + 4) == (y >> 1));
            }
        }
        if (!strcmp(name, "snapshot-surprise")) {
            CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
            on_device_unlock = CheckSurpriseSnapshot;
            Pnp(IRP_MN_SURPRISE_REMOVAL);
            CHECK(!on_device_unlock);
        }
        if (!strcmp(name, "snapshot-rotation")) {
            registry_rotation = 90;
            reversed_fit = TRUE;
            InitCommand(&cmd, TWC_RELOAD);
            CHECK(SendCommand(&cmd) == STATUS_SUCCESS);
            InitControl(&cmd);
            CHECK(Control(control_device, IOCTL_RDCTCTL_GETCFG, &cmd, sizeof(cmd.hdr),
                          sizeof(cmd.hdr) + sizeof(cmd.data.cmd), NULL) == STATUS_SUCCESS);
            CHECK(cmd.data.cmd.cfg.rotate == 1);
        }
        if (!strcmp(name, "snapshot-delivery")) {
            registry_touch_enable = 0;
            InitCommand(&cmd, TWC_RELOAD);
            CHECK(SendCommand(&cmd) == STATUS_SUCCESS && !extension.Enabled);
            Input(&extension, touch, sizeof(touch));
        }
        if (stall_max_feature && !one_bit_count) {
            UCHAR packet[] = {1, 1, 2, 3, 5};
            ULONG frames = extension.Eng.st.frames;
            Input(&extension, packet, sizeof(packet));
            CHECK(extension.Eng.st.frames == frames);
            packet[4] = 0;
            for (i = 1; i < 5; i++) {
                packet[2]++;
                Input(&extension, packet, sizeof(packet));
            }
            CHECK(extension.Eng.st.frames == frames + 1);
            CHECK(SnapshotDeliveries() == 5);
            packet[4] = 5;
            Input(&extension, packet, sizeof(packet));
            packet[4] = 1;
            Input(&extension, packet, sizeof(packet) - 1);
            CHECK(SnapshotDeliveries() == 5);
            Input(&extension, packet, sizeof(packet));
            CHECK(SnapshotDeliveries() == 6);
            extension.Enabled = FALSE;
            Input(&extension, packet, sizeof(packet));
            CHECK(SnapshotDeliveries() == 6);
        }
        if (!strcmp(name, "snapshot-handoff")) {
            Input(&extension, touch, sizeof(touch));
            CHECK(extension.Qh != extension.Qt && SnapshotDeliveries() == 0);
            Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report) - 1, 0);
            CHECK(read.irp.IoStatus.Status == STATUS_BUFFER_TOO_SMALL);
            CHECK(extension.Qh != extension.Qt && SnapshotDeliveries() == 0);
            Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
            CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS && !memcmp(report, touch, sizeof(touch)));
            CHECK(extension.Qh == extension.Qt && SnapshotDeliveries() == 1);
        }
        if (!strcmp(name, "snapshot-eviction")) {
            for (i = 0; i < QLEN; i++) {
                touch[1] = (UCHAR)i;
                Input(&extension, touch, sizeof(touch));
            }
            CHECK((extension.Qh + 1) % QLEN == extension.Qt);
            CHECK(extension.NativeQ[extension.Qt * extension.ReportLen + 1] == 1);
            CHECK(SnapshotDeliveries() == 0);
            Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0);
            CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS && report[1] == 1);
            CHECK(SnapshotDeliveries() == 1);
        }
        if (!strcmp(name, "snapshot-overflow")) {
            for (i = 0; i < QLEN - 1; i++)
                Input(&extension, touch, sizeof(touch));
            CHECK((extension.Qh + 1) % QLEN == extension.Qt);
            /* Model a full FIFO holding the release for an admitted contact. */
            i = tw_hid_collection(&extension.Hid, touch[0]);
            CHECK(i < TW_MAXDIGI);
            extension.NativeDown = 1UL << i;
            for (i = extension.Qt; i != extension.Qh; i = (i + 1) % QLEN) {
                extension.NativeEntry[i].Empty = TRUE;
                extension.NativeEntry[i].Frame = 1;
            }
            i = extension.Qh;
            Input(&extension, touch, sizeof(touch));
            CHECK(extension.Qh == i);
        }
        if (!strcmp(name, "snapshot-large")) {
            memcpy(large_report, extension.Rd, extension.ReportBytes);
            i = extension.ReportBytes;
            if (i & 1) {
                large_report[i++] = 0x06;
                large_report[i++] = 0x0D;
                large_report[i++] = 0;
            }
            for (; i < sizeof(large_report); i += 2) {
                large_report[i] = 0x05;
                large_report[i + 1] = 0x0D;
            }
            old_report = extension.Rd;
            old_bytes = extension.ReportBytes;
            extension.Rd = large_report;
            extension.RdLen = extension.ReportBytes = sizeof(large_report);
            CHECK(ReadSnapshot(extension.DiagIndex, 4096) == STATUS_SUCCESS);
            CHECK(snapshot_bytes == RDCH_SN_SIZE && rdch_get32(snapshot_data + 8) > 4096);
            WriteSnapshotFixture("snapshot-header.bin");
            {
                struct rdch_snapshot header;
                rdch_u32 needed;
                CHECK(rdch_snapshot_read(&header, snapshot_data, (ULONG)snapshot_bytes,
                                         &needed) == RDCH_READ_INVALID);
            }
            CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
            CHECK(snapshot_bytes > 4096);
            CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REPORT_DESC));
            extension.Rd = old_report;
            extension.RdLen = extension.ReportBytes = old_bytes;
            CHECK(ReadSnapshot(extension.DiagIndex, 4096) == STATUS_SUCCESS);
            CHECK(snapshot_bytes > RDCH_SN_SIZE && snapshot_bytes <= 4096);
            WriteSnapshotFixture("snapshot-complete.bin");
        }
        if (extension.SurpriseRemoved) {
            CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_NO_SUCH_DEVICE);
        } else {
            CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
            if (mixed_input) {
                CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS));
                CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_TRANSFER));
            }
            if (mixed_feature) {
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_FEATURES);
                CHECK(extension.Maxc == 2 && b && b[RDCH_SN_FEAT_LENGTH] == 0);
                CHECK(rdch_get32(b - 4) == RDCH_SN_FEAT_DATA);
                CHECK(rdch_get16(b + RDCH_SN_FEAT_USAGE) == 0x55 &&
                      rdch_get32(b + RDCH_SN_FEAT_STATUS) == STATUS_SUCCESS);
            }
            if (wrong_max_id) {
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_FEATURES);
                CHECK(!extension.Maxc && b && b[RDCH_SN_FEAT_LENGTH] == 0);
                CHECK(rdch_get32(b - 4) == RDCH_SN_FEAT_DATA);
                CHECK(rdch_get32(b + RDCH_SN_FEAT_STATUS) == STATUS_DEVICE_DATA_ERROR);
            }
            if (stall_max_feature) {
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_FEATURES);
                CHECK(b && b[RDCH_SN_FEAT_LENGTH] == 0 &&
                      !NT_SUCCESS(rdch_get32(b + RDCH_SN_FEAT_STATUS)));
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING);
                CHECK(b && rdch_get32(b + RDCH_SN_BIND_CONTACTS) == RDCH_UNKNOWN);
                CHECK(rdch_get32(b + RDCH_SN_BIND_SERVED) == (one_bit_count ? 1 : TW_MAXSLOTS));
            }
            if (split_config_value) {
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_IDENTITY);
                CHECK(b && b[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_CONFIG] == 2);
            }
            if (many_fingers) {
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING);
                CHECK(b && rdch_get32(b + RDCH_SN_BIND_CONTACTS) == 12);
                CHECK(rdch_get32(b + RDCH_SN_BIND_SERVED) == (native_mode ? 12 : TW_MAXSLOTS));
            }
            if (!strcmp(name, "snapshot-speed") || report_high_speed) {
                unsigned speed = 0xFF;
#ifdef RDCTOUCH_NT_CONTROL
                if (report_high_speed) speed = 2;
#endif
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_IDENTITY);
                CHECK(b && b[RDCH_SN_ID_ROUTE_DATA + RDCH_SN_ID_USB_SPEED] == speed);
            }
            if (!strcmp(name, "snapshot-rotation")) {
                USHORT x = 1000, y = 0;
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_CALIB);
                CHECK(b && rdch_get32(b + RDCH_SN_CAL_ROTATION) == cmd.data.cmd.cfg.rotate);
                CHECK(found_block_length == RDCH_SN_CAL_STORE_SIZE);
                CHECK(!rdch_get32(b + RDCH_SN_CAL_REVISION) && !rdch_get32(b + RDCH_SN_CAL_CRC));
                CHECK(rdch_get32(b + RDCH_SN_CAL_STORE_STATE) == RDCH_SN_CAL_STORE_SAME);
                CHECK(rdch_get32(b + RDCH_SN_CAL_STORE_TERMS) == 60000 &&
                      rdch_get32(b + RDCH_SN_CAL_STORE_TERMS + 4) == 1000 &&
                      rdch_get32(b + RDCH_SN_CAL_STORE_TERMS + 8) == cmd.data.cmd.cfg.ymin &&
                      rdch_get32(b + RDCH_SN_CAL_STORE_TERMS + 12) == cmd.data.cmd.cfg.ymax &&
                      !rdch_get32(b + RDCH_SN_CAL_STORE_TERMS + 16));
                tw_cal_scale(&extension.Eng.cfg, &x, &y);
                CHECK(x == 65535);
                CHECK(rdch_get32(b + RDCH_SN_CAL_FLAGS) & RDCH_SN_CAL_VALID);
            }
            if (!strcmp(name, "snapshot-delivery") || !strcmp(name, "snapshot-overflow")) {
                b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_TRANSFER);
                CHECK(b && rdch_get32(b + RDCH_SN_XFER_DELIVERED) ==
                      0);
            }
        }
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
    if (binding_case == BIND_NO_URB) CHECK(!allocs);
}

static void DiagSnapshotRefusals(void)
{
    static const ULONG details[] = {0, 1, 2, 3, 5, 6};
    static UCHAR queried[RDCH_SN_REFUSED_VALUE_MAX + sizeof(KEY_VALUE_PARTIAL_INFORMATION)];
    PKEY_VALUE_PARTIAL_INFORMATION value = (PKEY_VALUE_PARTIAL_INFORMATION)queried;
    UNICODE_STRING name;
    ULONG i, got;
    const UCHAR *b;
    struct rdch_snapshot header;
    rdch_u32 needed;
    struct rdch_refusal record;
    ticks += 17;
    advance_refusal_clock = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(details); i++) {
        CHECK(StartRefused(&extension, STATUS_UNSUCCESSFUL, details[i]) == STATUS_UNSUCCESSFUL);
        b = FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_REFUSED_START);
        CHECK(b && rdch_get32(b + RDCH_SN_REF_DETAIL) == details[i]);
        CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
        CHECK(rdch_get32(b + RDCH_SN_REF_UPTIME) == record.uptime_ms);
        CHECK(ReadSnapshot(RDCH_SN_SCOPE_DRIVER, RDCH_SN_MAX) == STATUS_SUCCESS);
        CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_REFUSED_START));
    }
    advance_refusal_clock = FALSE;
    b = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_DRIVER);
    CHECK(b && rdch_get32(b + RDCH_SN_DRV_UPTIME) == NowMs());
    fail_request = sync_requests + 3;
    fail_usb = USBD_STATUS_STALL_PID;
    CHECK(!NT_SUCCESS(PnpStatus(&fdo, IRP_MN_START_DEVICE)));
    b = FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_REFUSED_START);
    CHECK(b && rdch_get32(b + RDCH_SN_REF_DETAIL) == TOUCH_DETAIL_CONFIG);
    CHECK(RefusedDescriptor(b, RDCH_SN_USB_DEVICE));
    b = RefusedDescriptor(b, RDCH_SN_USB_CONFIG);
    CHECK(b && rdch_get32(b + RDCH_SN_CFG_DECLARED) == sizeof(config_descriptor));
    CHECK(!memcmp(b + RDCH_SN_CFG_DATA, config_descriptor, sizeof(extension.ConfigHead)));

    thread_status = STATUS_UNSUCCESSFUL;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL);
    b = FindSnapshotBlock(refused_start, refused_start_bytes, RDCH_SN_REFUSED_START);
    CHECK(b && rdch_get32(b + RDCH_SN_REF_DETAIL) == TOUCH_DETAIL_WORKER);
    CHECK(RefusedDescriptor(b, RDCH_SN_USB_DEVICE));
    CHECK(RefusedDescriptor(b, RDCH_SN_USB_CONFIG));
    CHECK(RefusedDescriptor(b, RDCH_SN_REPORT_DESC));
    Pnp(IRP_MN_REMOVE_DEVICE);
    driver.DriverUnload(&driver);
    RtlInitUnicodeString(&name, L"RdcHidRefusedStart");
    CHECK(QueryValue(&refusal_key, &name, KeyValuePartialInformation, queried, sizeof(queried),
                     &got) == STATUS_SUCCESS);
    CHECK(value->Type == REG_BINARY);
    CHECK(rdch_snapshot_read(&header, value->Data, value->DataLength, &needed) == RDCH_READ_OK);
    CHECK(header.flags == RDCH_SN_F_REFUSED);
    CHECK(FindSnapshotBlock(value->Data, value->DataLength, RDCH_SN_REFUSED_START));

    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    thread_status = STATUS_SUCCESS;
    Pnp(IRP_MN_START_DEVICE);
#ifdef RDCTOUCH_NT_CONTROL
    CHECK(QueryValue(&refusal_key, &name, KeyValuePartialInformation, queried, sizeof(queried),
                     &got) == STATUS_OBJECT_NAME_NOT_FOUND);
#else
    CHECK(QueryValue(&refusal_key, &name, KeyValuePartialInformation, queried, sizeof(queried),
                     &got) == STATUS_SUCCESS && value->DataLength == 0);
#endif
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRefusalClearRetry(void)
{
    TEST_IRP power;
    struct rdch_refusal record;
    ULONG_PTR used;
    bad_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 1);
    bad_mode = FALSE;
    refusal_write_failures = 1;
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(!refusal_write_failures && refusal_writes == 1);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 0);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.step == RDCH_STEP_PROTOCOL);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == 2);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.step == RDCH_STEP_CLEARED);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRefusalReplug(void)
{
    static DEVICE_OBJECT keeper, replacement;
    static HID_DEVICE_EXTENSION keeper_hid, replacement_hid;
    static DEVX keeper_x, replacement_x;
    struct rdch_refusal record;
    ULONG_PTR used;
    ULONG removed_refusals;
    unsigned i;
    BOOLEAN listed = FALSE;
    PDEVICE_OBJECT control = control_device;
    AddTestDevice(&keeper, &keeper_hid, &keeper_x);
    bad_config = TRUE;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_CONFIGURATION_ERROR);
    CHECK(refusal_writes == 1);
    CHECK(Control(control, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(control_device == control && link_present && refusal_writes == 1);
    CHECK(Control(control, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS);
    removed_refusals = GetWord(RDCH_LG_REFUSALS);
    bad_config = FALSE;
    AddTestDevice(&replacement, &replacement_hid, &replacement_x);
    CHECK(replacement_x.DiagIndex != extension.DiagIndex);
    PnpDevice(&replacement, IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 2);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.step == RDCH_STEP_CLEARED);
    CHECK(Control(control, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS);
    CHECK(GetWord(RDCH_LG_REFUSALS) == 0 && used == RDCH_LG_SIZE);
    CHECK(removed_refusals == 0);
    PnpDevice(&replacement, IRP_MN_REMOVE_DEVICE);
    for (i = 0; i <= RDCH_EV_MAX; i++) {
        AddTestDevice(&replacement, &replacement_hid, &replacement_x);
        PnpDevice(&replacement, IRP_MN_START_DEVICE);
        if (i < RDCH_EV_MAX) PnpDevice(&replacement, IRP_MN_REMOVE_DEVICE);
    }
    CHECK(Control(control, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS);
    for (i = 0; i < used; i += RDCH_EV_SIZE) {
        if (GetWord(i + RDCH_EV_INDEX) == replacement_x.DiagIndex &&
            GetWord(i + RDCH_EV_STATE) == RDCH_STATE_SERVED) listed = TRUE;
    }
    CHECK(listed);
    PnpDevice(&replacement, IRP_MN_REMOVE_DEVICE);
    PnpDevice(&keeper, IRP_MN_REMOVE_DEVICE);
}

static void DiagDevices(void)
{
    static DEVICE_OBJECT other;
    static HID_DEVICE_EXTENSION other_hid;
    static DEVX other_x;
    ULONG_PTR used;
    struct rdch_evidence evidence;
    AddTestDevice(&other, &other_hid, &other_x);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(Control(control_device, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && used == 2 * RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&evidence, diag_buf + RDCH_EV_SIZE, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(evidence.index == 1 && evidence.state == RDCH_STATE_STOPPED &&
          evidence.fw1 == RDCH_UNKNOWN && evidence.fw2 == RDCH_UNKNOWN &&
          evidence.fw3 == RDCH_UNKNOWN);
    CHECK(rdch_evidence_read(&evidence, diag_buf, (rdch_u32)used) == RDCH_READ_OK);
    CHECK(evidence.index == 0 && evidence.function == RDCH_FN_USB_TOUCH);
    CHECK(evidence.route == RDCH_ROUTE_USB && evidence.protocol == RDCH_PROTOCOL_USB_TOUCH);
    CHECK(evidence.state == RDCH_STATE_SERVED && evidence.reason == 0);
    CHECK(evidence.fw1 == 0x00051209UL && evidence.fw2 == 0x0100 &&
          evidence.fw3 == sizeof(report_descriptor));
    CHECK(strstr(evidence.model, "1209:0005") != NULL);
    Pnp(IRP_MN_STOP_DEVICE);
    PnpDevice(&other, IRP_MN_START_DEVICE);
    CHECK(Control(control_device, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && used == 2 * RDCH_EV_SIZE);
    CHECK(rdch_evidence_read(&evidence, diag_buf, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(evidence.index == 0 && evidence.state == RDCH_STATE_STOPPED);
    CHECK(rdch_evidence_read(&evidence, diag_buf + RDCH_EV_SIZE, RDCH_EV_SIZE) == RDCH_READ_OK);
    CHECK(evidence.index == 1 && evidence.state == RDCH_STATE_SERVED);
    PnpDevice(&other, IRP_MN_STOP_DEVICE);
}

static void DiagReadAccess(BOOLEAN command)
{
    FILE_OBJECT file = {0};
    CTL_PACKET buf, before;
    ULONG_PTR used;
    static const ULONG diag_codes[] = {
        RDCHCTL_GET_VERSION, RDCHCTL_GET_DIAGNOSTICS, RDCHCTL_GET_LOG, RDCHCTL_LIST_DEVICES
    };
    static const ULONG touch_codes[] = {
        IOCTL_RDCTCTL_INFO, IOCTL_RDCTCTL_CONTACTS, IOCTL_RDCTCTL_GETCFG
    };
    unsigned i;

    CHECK(OpenControl(&file, NULL, GENERIC_READ, UserMode, 0) == STATUS_SUCCESS);
    CHECK(!file.FsContext);
    Pnp(IRP_MN_START_DEVICE);
    debug_level = 2;
    rdch_put32(diag_buf, debug_level);
    if (command) {
        InitCommand(&buf, TWC_CALIB_ON);
        before = buf;
        CHECK(ControlOnFile(control_device, &file, IOCTL_RDCTCTL_COMMAND, &buf,
                            sizeof(buf.hdr) + sizeof(buf.data.cmd), sizeof(buf), &used)
              == STATUS_ACCESS_DENIED);
        CHECK(!used && !memcmp(&buf, &before, sizeof(buf)));
    } else {
        CHECK(ControlOnFile(control_device, &file, RDCHCTL_SET_LEVEL, diag_buf, 4, 0, &used)
              == STATUS_ACCESS_DENIED);
        CHECK(!used && g_Head.level != debug_level);
    }
    CHECK(access_checks == 1);
    for (i = 0; i < RTL_NUMBER_OF(diag_codes); i++)
        CHECK(ControlOnFile(control_device, &file, diag_codes[i], diag_buf, 0, sizeof(diag_buf), &used)
              == STATUS_SUCCESS && used);
    for (i = 0; i < RTL_NUMBER_OF(touch_codes); i++) {
        InitControl(&buf);
        CHECK(ControlOnFile(control_device, &file, touch_codes[i], &buf, sizeof(buf.hdr), sizeof(buf), &used)
              == STATUS_SUCCESS && used > sizeof(buf.hdr));
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagWriteAccess(PACCESS_TOKEN token)
{
    FILE_OBJECT file = {0};
    CTL_PACKET buf;
    ULONG_PTR used;

    CHECK(OpenControl(&file, token, GENERIC_READ | GENERIC_WRITE, UserMode, 0) == STATUS_SUCCESS);
    CHECK(file.FsContext && access_checks == 1);
    debug_level = 2;
    rdch_put32(diag_buf, debug_level);
    CHECK(ControlOnFile(control_device, &file, RDCHCTL_SET_LEVEL, diag_buf, 4, 0, &used)
          == STATUS_SUCCESS && !used && g_Head.level == debug_level);
    Pnp(IRP_MN_START_DEVICE);
    InitCommand(&buf, TWC_CALIB_ON);
    CHECK(ControlOnFile(control_device, &file, IOCTL_RDCTCTL_COMMAND, &buf,
                        sizeof(buf.hdr) + sizeof(buf.data.cmd), sizeof(buf), &used)
          == STATUS_NOT_SUPPORTED && !used);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void FeatureDuringPipeRecovery(void)
{
    CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
}

static void DiagClosedStall(BOOLEAN canceling, BOOLEAN late)
{
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    trace_power = TRUE;
    trace_len = 0;
    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING);
    if (canceling) cancel_usb = USBD_STATUS_STALL_PID;
    else FinishRead(USBD_STATUS_STALL_PID);
    CHECK(extension.ReadFailures == (canceling ? 0 : 1));
    if (late) ticks += 216000000UL; /* 25 days, past half the range of a 32-bit ms count. */
    CheckRecoveryFeature(STATUS_DEVICE_NOT_READY);
    on_mode = FeatureDuringPipeRecovery;
    SwitchToFiber(worker_fiber);
    CHECK(pwr_first.irp.IoStatus.Status == STATUS_UNSUCCESSFUL);
    CHECK(cancellations == (canceling ? 1U : 0U) &&
          extension.ReadFailures == (canceling ? 0 : 1));
    if (!canceling) {
        CHECK(!strcmp(trace, "3") && (late ? queued && !timed : timed && !queued));
        RunDpc();
        CHECK(extension.ResetRequested && !interrupt_irp);
        SwitchToFiber(worker_fiber);
    }
    on_mode = NULL;
    RunDpc();
    CHECK(!strcmp(trace, "3RMSIP"));
    CheckRecoveryFeature(STATUS_SUCCESS);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagD0Stall(void)
{
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    trace_power = TRUE;
    trace_len = 0;
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    cancel_usb = USBD_STATUS_STALL_PID;
    on_mode = FeatureDuringPipeRecovery;
    SwitchToFiber(worker_fiber);
    on_mode = NULL;
    RunDpc();
    CHECK(!strcmp(trace, "0RMSIP") && cancellations == 1);
    CheckRecoveryFeature(STATUS_SUCCESS);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void PowerInsideCall(void)
{
    on_power_call = NULL;
    Power(&pwr_second, PowerDeviceD0);
}

static void DiagGateFifo(UCHAR minor)
{
    NTSTATUS expected = STATUS_SUCCESS;
    trace_power = TRUE;
    if (minor == IRP_MN_START_DEVICE) {
        on_lower_start = PowerAtStart;
        thread_status = expected = STATUS_NO_MEMORY;
    } else {
        Pnp(IRP_MN_START_DEVICE);
        on_config_release = PowerAtStart;
    }
    trace_len = 0;
    defer_gate_power = &pwr_first.irp;
    on_power_call = PowerInsideCall;
    CHECK(PnpStatus(&fdo, minor) == expected);
    CHECK(!strcmp(trace, minor == IRP_MN_START_DEVICE ? "BMSIXx30" :
                  minor == IRP_MN_STOP_DEVICE ? "Xx30T" : "Xx30U"));
    CHECK(pending_power == &pwr_first.irp && power_next == (minor == IRP_MN_REMOVE_DEVICE ? 2U : 1U));
    CHECK(pwr_second.irp.IoStatus.Status == STATUS_SUCCESS && !extension.ConfigBusy);
    FinishPower();
    CHECK(power_next == 2);
}

static void HaltAndRecover(void)
{
    unsigned i;
    for (i = 0; i < READ_FAILURE_LIMIT; i++) {
        RunDpc();
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    }
    CHECK(extension.ReadHalted);
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
}

static void DiagCollectionReleases(const char *name)
{
    TEST_IRP read;
    struct tw_out out = {0};
    UCHAR report[32];
    unsigned i;
    UCHAR abs_id, rel_id;
    Pnp(IRP_MN_START_DEVICE);
    out.keys = TW_KEY_CTRL;
    out.buttons = 1;
    Emit(&extension, &out);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(extension.LastKeys == TW_KEY_CTRL);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES && report[1] == 1);
    abs_id = report[0];
    out.flags = TW_OUT_REL;
    out.dx = 42;
    Emit(&extension, &out);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_RELATIVE_BYTES && report[1] == 1 && report[2] == 42);
    rel_id = report[0];
    CHECK(abs_id != rel_id);
    HaltAndRecover();
    if (!strcmp(name, "release-overflow"))
        for (i = 0; i <= QLEN; i++) Emit(&extension, &out);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_KEYBOARD_BYTES && !report[1] && !report[3]);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES && report[0] == abs_id && !report[1]);
    if (!strcmp(name, "release-overflow-twice")) {
        HaltAndRecover();
        for (i = 0; i <= QLEN; i++) Emit(&extension, &out);
    }
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_RELATIVE_BYTES && report[0] == rel_id &&
          !report[1] && !report[2]);
    CHECK(!extension.LastKeys);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    if (strcmp(name, "release-collections"))
        CHECK(read.irp.IoStatus.Information == TOUCH_KEYBOARD_BYTES && report[1]);
    else CHECK(!read.irp.IoStatus.Information);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRepeatedStart(void)
{
    UCHAR saved_refusal[RDCH_RF_SIZE], saved_evidence[RDCH_EV_SIZE];
    ULONG_PTR used;
    bad_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 1);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    memcpy(saved_refusal, refusal_data, sizeof(saved_refusal));
    CHECK(Control(control_device, RDCHCTL_LIST_DEVICES, saved_evidence, 0,
                  sizeof(saved_evidence), &used) == STATUS_SUCCESS && used == sizeof(saved_evidence));
    lower_start_status = STATUS_UNSUCCESSFUL;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == lower_start_status);
    CHECK(refusal_writes == 1 && !memcmp(saved_refusal, refusal_data, sizeof(saved_refusal)));
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(!memcmp(saved_refusal, diag_buf + RDCH_LG_SIZE, sizeof(saved_refusal)));
    CHECK(Control(control_device, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && used == sizeof(saved_evidence));
    CHECK(!memcmp(saved_evidence, diag_buf, sizeof(saved_evidence)));
    RunDpc();
    CHECK(interrupt_irp && starts == 1);
    FinishRead(USBD_STATUS_SUCCESS);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagFirstStartFails(void)
{
    struct rdch_refusal record;
    lower_start_status = STATUS_UNSUCCESSFUL;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == lower_start_status);
    CHECK(refusal_writes == 1);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.reason == RDCH_REASON_LOWER_START);
    {
        const UCHAR *capture = FindSnapshotBlock(refused_start, refused_start_bytes,
                                                RDCH_SN_REFUSED_START);
        CHECK(capture && rdch_get32(capture + RDCH_SN_REF_REASON) == RDCH_REASON_LOWER_START);
        CHECK(!RefusedDescriptor(capture, RDCH_SN_USB_DEVICE));
    }
    CheckReaderEvidence(RDCH_STATE_DECLINED, RDCH_REASON_LOWER_START);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSyncDelay(void)
{
    UCHAR data[9] = {0};
    NTSTATUS st;
    unsigned i;
    delay_sync = TRUE;
    CHECK(ClassReq(&extension, TRUE, 0x01, 0x0101, data, sizeof(data), &st) == sizeof(data));
    CHECK(sync_cancelled && sync_completed && st == STATUS_SUCCESS && !allocs);
    for (i = 0; i < sizeof(data); i++) CHECK(data[i] == 0x69);
    delay_sync = FALSE;
    sync_irp = NULL;
    sync_buffer = NULL;
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSelectDelay(void)
{
    delay_select = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(sync_cancelled && sync_completed && selects == 1 && extension.OwnsConfig);
    sync_irp = NULL;
    sync_urb = NULL;
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(deselects == 1 && !allocs);
}

static void DiagPowerPending(void)
{
    Pnp(IRP_MN_START_DEVICE);
    /* Start from D3 so this still checks pending propagation on a direct D0. */
    CHECK(Power(&pwr_third, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    defer_power = TRUE;
    CHECK(Power(&pwr_first, PowerDeviceD0) == STATUS_PENDING);
    CHECK(pending_power == &pwr_first.irp && !(pwr_first.stack[1].Control & SL_PENDING_RETURNED));
    FinishPower();
    CHECK(pwr_first.irp.PendingReturned && (pwr_first.stack[1].Control & SL_PENDING_RETURNED));
    CHECK(power_next == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagControlReplug(void)
{
    static DEVICE_OBJECT replacement;
    static HID_DEVICE_EXTENSION new_hid;
    static DEVX new_ext;
    CTL_PACKET buf;
    FILE_OBJECT old_file = {0}, new_file = {0};
    ULONG_PTR used;
    CHECK(OpenControl(&old_file, NULL, GENERIC_READ, KernelMode, 0) == STATUS_SUCCESS);
    held_control = control_device;
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!control_device && !link_present);
    AddTestDevice(&replacement, &new_hid, &new_ext);
    CHECK(control_device && control_device != held_control && link_present);
    CHECK(!wcscmp(control_names[held_control - control_objects], L"\\Device\\RdcTouch0"));
    CHECK(!wcscmp(control_names[control_device - control_objects], L"\\Device\\RdcTouch1"));
    PnpDevice(&replacement, IRP_MN_START_DEVICE);
    CHECK(OpenControl(&new_file, NULL, GENERIC_READ, KernelMode, 0) == STATUS_SUCCESS);
    InitControl(&buf);
    CHECK(ControlOnFile(control_device, &new_file, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                        sizeof(buf.hdr) + sizeof(buf.data.info), &used) == STATUS_SUCCESS);
    CHECK(buf.data.info.magic == TW_MAGIC && buf.data.info.ndev == 1);
    CHECK(ControlOnFile(held_control, &old_file, IOCTL_RDCTCTL_INFO, &buf, sizeof(buf.hdr),
                        sizeof(buf.hdr) + sizeof(buf.data.info), &used) == STATUS_NO_SUCH_DEVICE);
    CHECK(!used);
    {
        TEST_IRP close;
        PIRP irp = InitIrp(&close, TRUE);
        IoGetCurrentIrpStackLocation(irp)->MajorFunction = IRP_MJ_CLOSE;
        IoGetCurrentIrpStackLocation(irp)->FileObject = &old_file;
        CHECK(driver.MajorFunction[IRP_MJ_CLOSE](held_control, irp) == STATUS_SUCCESS);
    }
    held_control = NULL;
    PnpDevice(&replacement, IRP_MN_REMOVE_DEVICE);
}

static BOOLEAN reload_done;

static VOID NTAPI ReloadFiber(PVOID context)
{
    struct tw_cmd cmd = {0};
    UCHAR report[1 + sizeof(cmd)] = {TW_REPID_CMD};
    (void)context;
    cmd.magic = TW_MAGIC;
    cmd.op = TWC_RELOAD;
    memcpy(report + 1, &cmd, sizeof(cmd));
    CHECK(FeatureReport(TW_REPID_CMD, FALSE, report, sizeof(report)) == STATUS_SUCCESS);
    reload_done = TRUE;
    SwitchToFiber(main_fiber);
}

static void NewerReload(void)
{
    on_scroll_read = NULL;
    registry_scroll_step++;
    SwitchToFiber(reload_fiber);
}

static void DiagReloadOrder(void)
{
    CTL_PACKET buf;
    FILE_OBJECT file = {0};
    UCHAR report[1 + sizeof(struct tw_cmd)] = {TW_REPID_CMD};
    ULONG older;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(OpenControl(&file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    InitCommand(&buf, TWC_RELOAD);
    memcpy(report + 1, &buf.data.cmd, sizeof(buf.data.cmd));
    level = DISPATCH_LEVEL;
    CHECK(ControlOnFile(control_device, &file, IOCTL_RDCTCTL_COMMAND, &buf,
                        sizeof(buf.hdr) + sizeof(buf.data.cmd), sizeof(buf.hdr), NULL) ==
          STATUS_INVALID_DEVICE_STATE);
    CHECK(FeatureReport(TW_REPID_CMD, FALSE, report, sizeof(report)) == STATUS_INVALID_DEVICE_STATE);
    level = PASSIVE_LEVEL;
    older = registry_scroll_step = extension.Eng.cfg.scroll_step + 1;
    reload_fiber = CreateFiber(0, ReloadFiber, NULL);
    CHECK(reload_fiber);
    on_scroll_read = NewerReload;
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    if (!reload_done) {
        CHECK(reload_waiting && extension.Eng.cfg.scroll_step == older);
        SwitchToFiber(reload_fiber);
    }
    CHECK(reload_done && extension.Eng.cfg.scroll_step == registry_scroll_step);
    DeleteFiber(reload_fiber);
    reload_fiber = NULL;
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void PauseRecovery(void)
{
    on_mode = on_mode_wait = NULL;
    SwitchToFiber(main_fiber);
}

static void DiagStopRecovery(BOOLEAN surprise, BOOLEAN retry)
{
    TEST_IRP power;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    extension.ResetNeeded = TRUE;
    bad_mode = retry;
    if (retry) on_mode_wait = PauseRecovery;
    else on_mode = PauseRecovery;
    trace_len = 0;
    SwitchToFiber(worker_fiber);
    CHECK(!strcmp(trace, "DRM"));
    Pnp(surprise ? IRP_MN_SURPRISE_REMOVAL : IRP_MN_STOP_DEVICE);
    CHECK(!strcmp(trace, "DRM") && !refusal_writes && extension.ResetNeeded &&
          extension.ResetRequested && !allocs);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void PauseRefusal(void)
{
    on_refusal_open = NULL;
    SwitchToFiber(main_fiber);
}

static void CheckCompletedRecovery(void)
{
    struct rdch_refusal record;
    on_config_release = NULL;
    CHECK(joins == 1 && refusal_writes == 1);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK &&
          record.reason == RDCH_REASON_DEVICE_MODE);
}

static void DiagStopAfterRecovery(void)
{
    TEST_IRP power;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    bad_mode = TRUE;
    on_refusal_open = PauseRefusal;
    SwitchToFiber(worker_fiber);
    CHECK(!on_refusal_open && !refusal_writes);
    on_config_release = CheckCompletedRecovery;
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!on_config_release);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static VOID NTAPI FinishPassiveRead(PVOID context)
{
    (void)context;
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    read_done_suspended = FALSE;
    SwitchToFiber(main_fiber);
}

static void CheckCompletionReference(void)
{
    CHECK(driver_refs == 1 && !driver_derefs);
    driver.DriverUnload(&driver);
    CHECK(driver_refs == 1 && !driver_derefs);
}

static void DiagCompletion(const char *name)
{
    TEST_IRP power;
    PVOID fiber = NULL;
    BOOLEAN pinned = completion_available && strcmp(name, "completion-failed") != 0;
    Pnp(IRP_MN_START_DEVICE);
    completion_fails = !strcmp(name, "completion-failed");
    RunDpc();
    if (completion_fails) {
        CHECK(interrupt_irp && !timed && !extension.ReadFailures);
        CHECK(completion_reads == 1 && !completion_refs && driver_refs == 1);
        CHECK(plain_completions == 1 && !plain_returns);
        trace_power = TRUE;
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING && !completion_power);
        SwitchToFiber(worker_fiber);
        CHECK(completion_power == 1 && power_calls == 1);
        CHECK(power.irp.IoStatus.Status == STATUS_SUCCESS);
        CHECK(completion_sync_pnp == 1 && completion_sync_usb);
        CHECK(plain_returns == plain_completions && plain_returns >= 2);
        completion_fails = FALSE;
        RunDpc();
        CHECK(interrupt_irp && completion_reads == 2 && completion_refs == 1);
        ReadText();
        {
            const char *message = "rdctouch: completion registration refused; driver image retained\n";
            const char *line = strstr(ring_text, message);
            CHECK(line && !strstr(line + 1, message));
        }
        Pnp(IRP_MN_REMOVE_DEVICE);
        CHECK(!completion_refs && !interrupt_irp);
        CheckCompletionReference();
        return;
    }
    CHECK(interrupt_irp);
    trace_power = TRUE;
    if (!strcmp(name, "completion-passive")) {
        CHECK((fiber = CreateFiber(0, FinishPassiveRead, NULL)) != NULL);
        extension.Stopping = TRUE;
        ReleaseRequest(&extension);
        suspend_read_done = TRUE;
        SwitchToFiber(fiber);
        CHECK(read_done_suspended && !extension.Outstanding && completion_refs == 1);
        Pnp(IRP_MN_REMOVE_DEVICE);
        CHECK(completion_refs == 1);
        /* Remove needed the extension while the callback was suspended. */
        ProtectExtension();
        SwitchToFiber(fiber);
        RestoreExtension();
        CHECK(!read_done_suspended && !completion_refs);
        DeleteFiber(fiber);
    } else {
        CHECK(completion_lookups == 1);
        CHECK(completion_reads == (unsigned)completion_available);
        CHECK(completion_sync_pnp == (unsigned)completion_available);
        CHECK((completion_sync_usb != 0) == completion_available);
        CHECK(completion_refs == (unsigned)pinned);
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
        CHECK(completion_power == (unsigned)completion_available && !completion_refs);
        Pnp(IRP_MN_REMOVE_DEVICE);
        CHECK(!completion_refs && !interrupt_irp);
    }
}

static BOOLEAN reopen_on_alloc;

static void CloseDuringReadAllocation(void)
{
    on_allocate_read = NULL;
    /* The competing dispatch runs on another CPU. */
    level = PASSIVE_LEVEL;
    CHECK(Power(&pwr_first, PowerDeviceD3) == STATUS_PENDING && !extension.Powered);
    if (reopen_on_alloc) {
        SwitchToFiber(worker_fiber);
        CHECK(extension.Powered && timed && !queued && !interrupt_irp);
    }
    level = DISPATCH_LEVEL;
}

static void DiagD3ReadAllocation(BOOLEAN reopen)
{
    const char *post;

    Pnp(IRP_MN_START_DEVICE);
    power_status = STATUS_UNSUCCESSFUL;
    reopen_on_alloc = reopen;
    fail_read_alloc = TRUE;
    on_allocate_read = CloseDuringReadAllocation;
    RunDpc();
    fail_read_alloc = FALSE;
    CHECK(extension.ReadFailures == 1 && extension.ReadRetryOwed);
    CHECK(timed && !queued && !interrupt_irp && !strchr(trace, 'P'));
    if (!reopen) SwitchToFiber(worker_fiber);
    CHECK(pwr_first.irp.IoStatus.Status == STATUS_UNSUCCESSFUL && extension.Powered);
    CHECK(timed && extension.ReadScheduled && extension.ReadTimed && !queued && !interrupt_irp);
    /* Start holds one reference and the timer holds the other. */
    CHECK(extension.ReadRetryOwed && !strchr(trace, 'P') && extension.Outstanding == 2);
    RunDpc();
    post = strchr(trace, 'P');
    CHECK(interrupt_irp && post && !strchr(post + 1, 'P'));
    CHECK(!extension.ReadScheduled && !extension.ReadTimed && extension.Outstanding == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static USBD_STATUS allocation_status;

static void StallDuringAllocation(void)
{
    KIRQL irql;
    on_allocate_read = NULL;
    level = PASSIVE_LEVEL;
    KeAcquireSpinLock(&extension.Lock, &irql);
    ScheduleRead(&extension, FALSE);
    KeReleaseSpinLock(&extension.Lock, irql);
    if (queued) RunDpc();
    if (interrupt_irp) FinishRead(allocation_status);
    level = DISPATCH_LEVEL;
}

static void CompeteWithFailedAllocation(void)
{
    KIRQL irql;
    on_allocate_read = NULL;
    level = PASSIVE_LEVEL;
    fail_read_alloc = FALSE;
    KeAcquireSpinLock(&extension.Lock, &irql);
    ScheduleRead(&extension, FALSE);
    KeReleaseSpinLock(&extension.Lock, irql);
    if (queued) RunDpc();
    level = DISPATCH_LEVEL;
}

static void DiagFailedAllocation(void)
{
    Pnp(IRP_MN_START_DEVICE);
    fail_read_alloc = TRUE;
    on_allocate_read = CompeteWithFailedAllocation;
    RunDpc();
    CHECK(!strchr(trace, 'P') && !interrupt_irp && extension.ReadFailures == 1);
    CHECK(!queued && timed && !after_read_allocate && !fail_read_alloc);
    RunDpc();
    CHECK(interrupt_irp && !timed && !queued);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRecoveryOwesDelay(void)
{
    TEST_IRP d3, d0;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(queued && !timed);
    CHECK(Power(&d3, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    extension.ResetNeeded = TRUE;
    fail_request = sync_requests + 1;
    fail_usb = USBD_STATUS_STALL_PID;
    CHECK(Power(&d0, PowerDeviceD0) == STATUS_SUCCESS);
    SwitchToFiber(worker_fiber);
    CHECK(queued && !timed && extension.ReadRetryOwed && extension.ReadFailures == 1);
    RunDpc();
    CHECK(timed && !queued && !interrupt_irp && extension.ReadRetryOwed);
    RunDpc();
    CHECK(extension.ResetRequested && !interrupt_irp);
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRetryDeadline(BOOLEAN d0)
{
    TEST_IRP power;
    ULONG start;
    unsigned requests;

    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    ticks = 429496725UL; /* The deadline crosses the NowMs wrap. */
    start = ticks;
    FinishRead(USBD_STATUS_STALL_PID);
    CHECK(timed && retry_tick == start + 10 && !queued);
    ticks += 4;
    trace_len = 0;
    trace[0] = 0;
    if (d0) bad_reset = TRUE;
    else power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&power, d0 ? PowerDeviceD0 : PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(power.irp.IoStatus.Status == (d0 ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL));
    CHECK(!extension.ResetRequested && timed && !interrupt_irp && !queued);
    CHECK(!!strchr(trace, 'R') == d0);
    requests = sync_requests;
    bad_reset = FALSE;
    if (d0) {
        RunDpc();
        CHECK(ticks == start + 10 && retry_tick == start + 14 && timed);
        CHECK(!extension.ResetRequested && !interrupt_irp && !queued);
    }
    CHECK(sync_requests == requests);
    RunDpc();
    CHECK(ticks == start + (d0 ? 14 : 10) && extension.ResetRequested);
    CHECK(!timed && !interrupt_irp && extension.Outstanding == 1);
    trace_len = 0;
    trace[0] = 0;
    SwitchToFiber(worker_fiber);
    RunDpc();
    CHECK(!strcmp(trace, "RMSIP") && interrupt_irp && extension.Outstanding == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagDelayedPost(BOOLEAN cancel)
{
    allocation_status = cancel ? USBD_STATUS_CANCELED : USBD_STATUS_STALL_PID;
    Pnp(IRP_MN_START_DEVICE);
    /* A competing scheduler and completion meet the posting DPC. */
    on_allocate_read = StallDuringAllocation;
    RunDpc();
    if (interrupt_irp) FinishRead(allocation_status);
    CHECK(!interrupt_irp && timed && extension.ResetNeeded == !cancel);
    RunDpc();
    if (!cancel) {
        CHECK(extension.ResetRequested);
        SwitchToFiber(worker_fiber);
        RunDpc();
    }
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static DEVICE_OBJECT diag_replacement;
static HID_DEVICE_EXTENSION diag_replacement_hid;
static DEVX diag_replacement_x;

static void ReplaceDiagnosticControl(void)
{
    on_diag_lock = on_debug_read = NULL;
    Pnp(IRP_MN_REMOVE_DEVICE);
    AddTestDevice(&diag_replacement, &diag_replacement_hid, &diag_replacement_x);
    PnpDevice(&diag_replacement, IRP_MN_START_DEVICE);
}

static void DiagLevelReplug(void)
{
    FILE_OBJECT old_file = {0};
    ULONG_PTR used;
    ULONG old_level = g_Head.level;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(OpenControl(&old_file, NULL, GENERIC_WRITE, KernelMode, 0) == STATUS_SUCCESS);
    held_control = control_device;
    debug_level = 2;
    rdch_put32(diag_buf, debug_level);
    on_debug_read = ReplaceDiagnosticControl;
    CHECK(ControlOnFile(held_control, &old_file, RDCHCTL_SET_LEVEL, diag_buf, 4, 0,
                        &used) == STATUS_NO_SUCH_DEVICE);
    CHECK(control_device != held_control && g_Head.level == old_level);
    PnpDevice(&diag_replacement, IRP_MN_REMOVE_DEVICE);
}

static void DiagListReplug(void)
{
    ULONG_PTR used;
    FILE_OBJECT old_file = {0};
    Pnp(IRP_MN_START_DEVICE);
    CHECK(OpenControl(&old_file, NULL, GENERIC_READ, KernelMode, 0) == STATUS_SUCCESS);
    held_control = control_device;
    on_diag_lock = ReplaceDiagnosticControl;
    CHECK(ControlOnFile(held_control, &old_file, RDCHCTL_LIST_DEVICES, diag_buf, 0,
                        sizeof(diag_buf), &used) == STATUS_SUCCESS);
    CHECK(used == RDCH_EV_SIZE && GetWord(RDCH_EV_INDEX) == extension.DiagIndex);
    CHECK(!on_diag_lock && control_device != held_control);
    CHECK(ControlOnFile(held_control, &old_file, RDCHCTL_LIST_DEVICES, diag_buf, 0,
                        sizeof(diag_buf), &used) == STATUS_NO_SUCH_DEVICE && !used);
    CHECK(Control(control_device, RDCHCTL_LIST_DEVICES, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && used == RDCH_EV_SIZE &&
          GetWord(RDCH_EV_INDEX) == diag_replacement_x.DiagIndex);
    CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_NO_SUCH_DEVICE);
    CHECK(!snapshot_bytes);
    used = diag_replacement_x.FillGeneration;
    CHECK(ReadSnapshot(diag_replacement_x.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
    CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING));
    CHECK(diag_replacement_x.FillGeneration == used);
    PnpDevice(&diag_replacement, IRP_MN_REMOVE_DEVICE);
}

static void DiagPnpStatus(UCHAR minor)
{
    Pnp(IRP_MN_START_DEVICE);
    check_pnp_status = TRUE;
    Pnp(minor);
    if (minor != IRP_MN_REMOVE_DEVICE) Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSetting(const char *name)
{
    CTL_PACKET buf;
    TEST_IRP power;
    struct rdch_refusal record;
    ULONG_PTR used;
    registry_touch_enable = !strcmp(name, "setting-reload");
    Pnp(IRP_MN_START_DEVICE);
    if (!strcmp(name, "setting-reload")) {
        CheckReaderEvidence(RDCH_STATE_SERVED, 0);
        registry_touch_enable = 0;
        InitCommand(&buf, TWC_RELOAD);
        CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    } else if (!strcmp(name, "setting-recovery")) {
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
    }
    CheckReaderEvidence(RDCH_STATE_DECLINED, RDCH_REASON_SETTING);
    CHECK(!extension.Enabled && refusal_writes == 1);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(record.step == RDCH_STEP_SETTING && record.reason == RDCH_REASON_SETTING &&
          record.detail == 29 && !record.detail2 && record.attempt == 1);
    CHECK(record.value_count == 1 && record.values[0].code == 29 && !record.values[0].value);
    CHECK(!strcmp(record.text, "switched off by a setting"));
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(!memcmp(diag_buf + RDCH_LG_SIZE, refusal_data, sizeof(refusal_data)));
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS && refusal_writes == 1);
    registry_touch_enable = 1;
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CheckReaderEvidence(RDCH_STATE_SERVED, 0);
    CHECK(refusal_writes == 2 &&
          rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK &&
          record.step == RDCH_STEP_CLEARED);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && !GetWord(RDCH_LG_REFUSALS));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRefusalSeed(void)
{
    TEST_IRP power;
    struct rdch_refusal record = {0};
    ULONG_PTR used;
    record.id.driver = RDCH_DRV_TOUCH;
    record.id.function = RDCH_FN_USB_TOUCH;
    record.step = RDCH_STEP_PROTOCOL;
    record.reason = RDCH_REASON_DEVICE_MODE;
    record.attempt = 5;
    rdch_refusal_write(refusal_data, &record);
    refusal_writes = refusal_query_failures = 1;
    bad_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!refusal_query_failures && refusal_writes == 1 &&
          rdch_get32(refusal_data + RDCH_RF_ATTEMPT) == 5);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(GetWord(RDCH_LG_SIZE + RDCH_RF_ATTEMPT) == 1);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == 2 && rdch_get32(refusal_data + RDCH_RF_ATTEMPT) == 7);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(GetWord(RDCH_LG_SIZE + RDCH_RF_ATTEMPT) == 7);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRefusalAttempts(void)
{
    TEST_IRP power;
    struct rdch_refusal record;
    ULONG_PTR used;
    bad_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 1);
    refusal_write_failures = 1;
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(!refusal_write_failures && refusal_writes == 1);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(GetWord(RDCH_LG_SIZE + RDCH_RF_ATTEMPT) == 2);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == 2);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK &&
          record.attempt == 3);
    bad_mode = FALSE;
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    bad_mode = TRUE;
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK &&
          record.attempt == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRemoveAffinity(void)
{
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    trace_len = 0;
    trace_power = test_affinity = TRUE;
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(visited == 0x85 && !affinity);
    CHECK(!strcmp(trace, "XxQ0R2R7RU"));
}

static void DiagPowerContact(BOOLEAN fail)
{
    TEST_IRP power, read;
    struct tw_out out = {0};
    struct tw_frame frame;
    UCHAR report[32], fragment[9] = {1, 2, 3, 1, 2};
    ULONG i;
    BOOLEAN right = FALSE;

    hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    extension.Eng.cfg.flags |= TWF_HOLD;
    out.buttons = TW_BTN_LEFT;
    Emit(&extension, &out);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(report[1] == TW_BTN_LEFT);
    GestureFrame(1, 30000, 0, NowMs());
    CHECK(!tw_hid_input(&extension.Hid, fragment, sizeof(fragment), &frame));
    power_status = fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(extension.InD0 == fail);
    ticks += 600;
    power_status = STATUS_SUCCESS;
    CHECK(Power(&power, PowerDeviceD0) == (fail ? STATUS_PENDING : STATUS_SUCCESS));
    SwitchToFiber(worker_fiber);
    CHECK(extension.Eng.st.holds == (fail ? 1U : 0U));
    fragment[4] = 0;
    CHECK(tw_hid_input(&extension.Hid, fragment, sizeof(fragment), &frame));
    CHECK(frame.n == (fail ? 2 : 1));
    if (!fail) CHECK(extension.Qh == extension.Qt && extension.Releases == RELEASE_ABS);
    GestureFrame(0, 30000, 0, NowMs());
    for (i = extension.Qt; i != extension.Qh; i = (i + 1) % QLEN)
        if (extension.Q[i].buttons & TW_BTN_RIGHT) right = TRUE;
    CHECK(right == fail);
    if (!fail) {
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES && !report[1]);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagPowerLift(BOOLEAN fail)
{
    TEST_IRP power, read;
    struct tw_out out = {0};
    UCHAR report[32];
    static const UCHAR down[9] = {1, 2, 3, 1};
    static const UCHAR up[9] = {1, 2, 3, 0};

    contact_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    extension.Eng.cfg.flags |= TWF_HOLD;
    out.buttons = TW_BTN_LEFT;
    Emit(&extension, &out);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(report[1] == TW_BTN_LEFT);
    Input(&extension, down, sizeof(down));
    CHECK(extension.Eng.t[0].used);
    power_status = fail ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING && !extension.Powered && extension.InD0);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    {
        PIRP irp = interrupt_irp;
        CHECK(irp != NULL);
        interrupt_irp = NULL;
        memcpy(extension.RdBuf, up, sizeof(up));
        extension.RdUrb.UrbBulkOrInterruptTransfer.TransferBufferLength = sizeof(up);
        extension.RdUrb.UrbHeader.Status = USBD_STATUS_SUCCESS;
        level = DISPATCH_LEVEL;
        CompleteLower(&lower, irp, STATUS_SUCCESS);
        level = PASSIVE_LEVEL;
    }
    CHECK(!read.irp.IoStatus.Information && !IsListEmpty(&extension.Reads));
    CHECK(!extension.Eng.t[0].used && extension.Eng.st.frames == 2);
    SwitchToFiber(worker_fiber);
    CHECK(extension.InD0 == fail);
    if (fail) {
        CHECK(extension.Powered);
        ticks += extension.Eng.cfg.hold_ms / 10 + 1;
        CHECK(gesture_timed);
        while (queued || timed) RunDpc();
        RunDpc();
        CHECK(!extension.Eng.st.holds);
        while (extension.Qh != extension.Qt || extension.ReportPending) {
            CHECK(!read.irp.IoStatus.Information || !(report[1] & TW_BTN_RIGHT));
            CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
            CHECK(read.irp.IoStatus.Information && !(report[1] & TW_BTN_RIGHT));
        }
        CHECK(!read.irp.IoStatus.Information || !(report[1] & TW_BTN_RIGHT));
    } else {
        CHECK(!extension.Powered && extension.Qh == extension.Qt && extension.Releases == RELEASE_ABS);
        power_status = STATUS_SUCCESS;
        CHECK(Power(&power, PowerDeviceD0) == STATUS_SUCCESS);
        SwitchToFiber(worker_fiber);
        CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES && !report[1]);
        CHECK(!(extension.Releases || extension.ReportPending) && extension.Qh == extension.Qt);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void CheckUnlisted(void)
{
    DEVX *found = NULL;
    UCHAR count = 0;
    CHECK(ControlLookup(control_device, 0, &found, &count) == STATUS_NO_SUCH_DEVICE);
    CHECK(!count && !found);
}

static void DiagUnlist(BOOLEAN surprise)
{
    Pnp(IRP_MN_START_DEVICE);
    after_unlocked = CheckUnlisted;
    Pnp(surprise ? IRP_MN_SURPRISE_REMOVAL : IRP_MN_REMOVE_DEVICE);
    CHECK(!after_unlocked);
    if (surprise) Pnp(IRP_MN_REMOVE_DEVICE);
}

static void CheckNativeReport(const UCHAR *input, ULONG bytes, BOOLEAN forward)
{
    TEST_IRP read;
    UCHAR report[32];
    unsigned before = completed;

    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    Input(&extension, input, bytes);
    if (forward) {
        CHECK(completed == before + 1 && read.irp.IoStatus.Information == bytes);
        CHECK(!memcmp(report, input, bytes));
    } else {
        PDRIVER_CANCEL cancel;
        CHECK(completed == before);
        cancel = IoSetCancelRoutine(&read.irp, NULL);
        CHECK(cancel == ReadCancel);
        read.irp.Cancel = TRUE;
        read.irp.CancelIrql = AcquireCancelLock();
        cancel(&fdo, &read.irp);
        CHECK(level == PASSIVE_LEVEL && completed == before + 1);
    }
}

static void DiagTranslatedIdlePen(BOOLEAN hold)
{
    UCHAR touch[9] = {1, 20, 20, 1, 1};
    const UCHAR idle_pen[] = {2, 0, 10, 20};

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.Eng.state == TWS_PEND);
    if (hold) {
        ticks += (extension.Eng.cfg.hold_ms + 9) / 10;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.Eng.state == TWS_HELD);
    } else {
        touch[1] = 100;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.Eng.state == TWS_DRAG && extension.Eng.buttons == TW_BTN_LEFT);
    }
    Input(&extension, idle_pen, sizeof(idle_pen));
    if (hold)
        CHECK(extension.Eng.state == TWS_HELD);
    else
        CHECK(extension.Eng.state == TWS_DRAG && extension.Eng.buttons == TW_BTN_LEFT);
    touch[3] = touch[4] = 0;
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.Eng.state == TWS_IDLE);
    CHECK(extension.Eng.buttons == (hold ? TW_BTN_RIGHT : 0));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagTranslatedMouseHandoff(void)
{
    TEST_IRP read;
    UCHAR report[32], mouse[] = {3, 1, 0, 0, 0};
    UCHAR touch[9] = {1, 20, 20, 1, 1};

    contact_reports = screen_reports = mouse_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, mouse, sizeof(mouse));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_RELATIVE_BYTES &&
          report[0] == 3 && report[1] == TW_BTN_LEFT);
    Input(&extension, touch, sizeof(touch));
    touch[1] = 100;
    Input(&extension, touch, sizeof(touch));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_RELATIVE_BYTES &&
          report[0] == 3 && report[1] == 0);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES &&
          report[0] == 1 && report[1] == 0);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES &&
          report[0] == 1 && report[1] == TW_BTN_LEFT);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagTranslatedStationaryMouse(void)
{
    UCHAR mouse[] = {5, 1, 10, 20, 0};
    UCHAR touch[9] = {1, 20, 20, 1, 1};
    struct tw_engine before;
    int owner;

    contact_reports = screen_reports = mouse_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, mouse, sizeof(mouse));
    CHECK(extension.Eng.buttons == TW_BTN_LEFT);
    mouse[1] = 0;
    Input(&extension, mouse, sizeof(mouse));
    CHECK(!extension.Eng.buttons);
    Input(&extension, touch, sizeof(touch));
    touch[1] = 100;
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.Eng.state == TWS_DRAG && extension.Eng.buttons == TW_BTN_LEFT);
    memcpy(&before, &extension.Eng, sizeof(before));
    owner = extension.GestureOwner;
    Input(&extension, mouse, sizeof(mouse));
    CHECK(!memcmp(&before, &extension.Eng, sizeof(before)));
    CHECK(extension.GestureOwner == owner);
    mouse[2]++;
    Input(&extension, mouse, sizeof(mouse));
    CHECK(extension.GestureOwner != owner && extension.Eng.state == TWS_IDLE);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void ReadAbsolute(UCHAR buttons, UCHAR report[TOUCH_ABSOLUTE_BYTES])
{
    TEST_IRP read;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, TOUCH_ABSOLUTE_BYTES, 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(read.irp.IoStatus.Information == TOUCH_ABSOLUTE_BYTES && report[0] == 1);
    CHECK(report[1] == buttons);
}

static void DiagTranslatedPenPriority(BOOLEAN hold, BOOLEAN leave)
{
    UCHAR touch[9] = {1, 20, 20, 1, 1};
    UCHAR pen[] = {2, PEN_RANGE, 10, 20};
    UCHAR finger[TOUCH_ABSOLUTE_BYTES], report[TOUCH_ABSOLUTE_BYTES];
    int pen_owner, i;
    ULONG frames;

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.Eng.state == TWS_PEND);
    ReadAbsolute(0, finger);
    if (hold) {
        ticks += (extension.Eng.cfg.hold_ms + 9) / 10;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.Eng.state == TWS_HELD);
    } else {
        touch[1] = 100;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.Eng.state == TWS_DRAG && extension.Eng.buttons == TW_BTN_LEFT);
        ReadAbsolute(TW_BTN_LEFT, finger);
        ReadAbsolute(TW_BTN_LEFT, finger);
    }

    Input(&extension, pen, sizeof(pen));
    if (!hold) {
        ReadAbsolute(0, report);
        CHECK(!memcmp(report + 2, finger + 2, 4));
    }
    ReadAbsolute(0, report);
    CHECK(memcmp(report + 2, finger + 2, 4));
    /* A held finger has not clicked yet. The handoff discards its track. */
    CHECK(extension.Eng.p0 == -1);
    pen_owner = extension.GestureOwner;
    CHECK(pen_owner == tw_hid_collection(&extension.Hid, pen[0]) + 1);
    CHECK(extension.Eng.state == TWS_PEN && !extension.Eng.buttons);
    for (i = 0; i < 2; i++) {
        frames = extension.Eng.st.frames;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.GestureOwner == pen_owner);
        CHECK(extension.Eng.state == TWS_PEN && extension.Eng.st.frames == frames);
        Input(&extension, pen, sizeof(pen));
        CHECK(extension.GestureOwner == pen_owner && extension.Eng.st.frames == frames + 1);
    }
    if (leave) {
        pen[1] = 0;
        Input(&extension, pen, sizeof(pen));
        CHECK(extension.Eng.state == TWS_IDLE);
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
        CHECK(extension.Eng.state == TWS_PEND && !extension.Eng.buttons);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagTranslatedPenTipExit(void)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    UCHAR down[TOUCH_ABSOLUTE_BYTES], report[TOUCH_ABSOLUTE_BYTES];

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, pen, sizeof(pen));
    ReadAbsolute(0, down);
    ReadAbsolute(TW_BTN_LEFT, down);

    pen[1] = 0;
    Input(&extension, pen, sizeof(pen));
    Input(&extension, touch, sizeof(touch));
    ReadAbsolute(0, report);
    CHECK(!memcmp(report + 2, down + 2, 4));
    ReadAbsolute(0, report);
    CHECK(memcmp(report + 2, down + 2, 4));
    CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
    CHECK(extension.Eng.state == TWS_PEND);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void CheckRawContact(BOOLEAN down)
{
    struct tw_info info;

    CHECK(FillInfo(&extension, &info, 1) == STATUS_SUCCESS);
    CHECK(info.rawdown == down);
}

static void DiagTranslatedPenTimeout(BOOLEAN tick)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    UCHAR down[TOUCH_ABSOLUTE_BYTES], report[TOUCH_ABSOLUTE_BYTES];

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    tick_increment = 10000UL;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    Input(&extension, pen, sizeof(pen));
    ReadAbsolute(0, down);
    ReadAbsolute(TW_BTN_LEFT, down);
    CheckRawContact(TRUE);

    ticks++;
    pen[2]++;
    Input(&extension, pen, sizeof(pen));
    ReadAbsolute(TW_BTN_LEFT, down);
    ticks += 200;
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.PenOwnerInRange && extension.Eng.buttons == TW_BTN_LEFT);

    Input(&extension, pen, sizeof(pen));
    CHECK(extension.PenOwnerRepeats);
    ticks += 50;
    pen[2]++;
    Input(&extension, pen, sizeof(pen));
    ReadAbsolute(TW_BTN_LEFT, down);
    if (tick) {
        ticks += 1998;
        CHECK(!queued && !timed && gesture_timed);
        RunDpc();
        CHECK(extension.PenOwnerInRange && extension.Eng.buttons == TW_BTN_LEFT);
        RunDpc();
        CHECK(!extension.PenOwnerInRange && !extension.Eng.buttons);
        CheckRawContact(FALSE);
    } else {
        ticks += 1999;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.PenOwnerInRange && extension.Eng.buttons == TW_BTN_LEFT);
        ticks++;
    }
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
    ReadAbsolute(0, report);
    CHECK(!memcmp(report + 2, down + 2, 4));
    ReadAbsolute(0, report);
    CHECK(memcmp(report + 2, down + 2, 4));
    CHECK(extension.Eng.state == TWS_PEND);
    Pnp(IRP_MN_REMOVE_DEVICE);
    tick_increment = 100000UL;
}

static void DiagTranslatedHybridPenTimeout(void)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    UCHAR first[] = {2, PEN_RANGE | PEN_TIP, 10, 20, 3};
    const UCHAR next[] = {2, PEN_RANGE | PEN_TIP, 11, 21, 0};
    UCHAR last[] = {2, PEN_RANGE | PEN_TIP, 11, 21, 0};
    UCHAR down[TOUCH_ABSOLUTE_BYTES], report[TOUCH_ABSOLUTE_BYTES];
    int i, owner;

    native_mode = FALSE;
    hybrid_pen_reports = hybrid_reports = screen_reports = TRUE;
    tick_increment = 10000UL;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    owner = tw_hid_collection(&extension.Hid, first[0]) + 1;
    CHECK(owner > 0 && extension.Hid.d[owner - 1].count.off >= 0);

    for (i = 0; i < 4; i++) {
        Input(&extension, first, sizeof(first));
        Input(&extension, next, sizeof(next));
        CHECK(extension.Eng.st.frames == (tw_u32)i);
        Input(&extension, last, sizeof(last));
        CHECK(extension.Eng.st.frames == (tw_u32)(i + 1));
        CHECK(extension.GestureOwner == owner && extension.Eng.buttons == TW_BTN_LEFT);
        CHECK(extension.PenOwnerRepeats == (i == 3));
        if (!i) {
            ReadAbsolute(0, down);
            first[2]++; /* The last two reports alone cannot prove a repeat. */
        }
        if (i < 2) ReadAbsolute(TW_BTN_LEFT, down);
        if (i == 1) last[2]++; /* Only the final continuation changes in the next frame. */
    }

    ticks += 1999;
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.GestureOwner == owner && extension.Eng.buttons == TW_BTN_LEFT);
    ticks++;
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
    ReadAbsolute(0, report);
    CHECK(!memcmp(report + 2, down + 2, 4));
    ReadAbsolute(0, report);
    CHECK(memcmp(report + 2, down + 2, 4));
    CHECK(extension.Eng.state == TWS_PEND);
    Pnp(IRP_MN_REMOVE_DEVICE);
    hybrid_pen_reports = FALSE;
    tick_increment = 100000UL;
}

static void DiagTranslatedPenTimeoutHover(void)
{
    const UCHAR pen[] = {2, PEN_RANGE, 10, 20};

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    tick_increment = 10000UL;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    extension.Eng.cfg.flags |= TWF_PENHOLD;
    CHECK(!queued && !timed && !gesture_timed && !extension.TimerOn);
    Input(&extension, pen, sizeof(pen));
    CHECK(extension.GestureOwner && extension.PenOwnerInRange);
    CHECK(!tw_engine_busy(&extension.Eng));
    Input(&extension, pen, sizeof(pen));
    CHECK(gesture_timed && extension.TimerOn);

    ticks += 198;
    RunDpc();
    CHECK(extension.GestureOwner && extension.PenOwnerInRange);
    CHECK(!tw_engine_busy(&extension.Eng));
    CHECK(gesture_timed && extension.TimerOn);
    RunDpc();
    CHECK(!extension.GestureOwner && !extension.PenOwnerInRange);
    CHECK(!gesture_timed && !extension.TimerOn);
    Pnp(IRP_MN_REMOVE_DEVICE);
    tick_increment = 100000UL;
}

enum PenSilenceCase {
    PEN_SILENT_TIP, PEN_SILENT_HOVER, PEN_NEW_EPISODE, PEN_HOVER_AFTER_TIP
};

static void DiagTranslatedPenSilence(enum PenSilenceCase test)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    UCHAR buttons;
    int owner;

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    if (test == PEN_SILENT_HOVER) {
        /* Pen hold keeps hover from making the engine busy. */
        extension.Eng.cfg.flags |= TWF_PENHOLD;
        pen[1] = PEN_RANGE;
    }
    Input(&extension, pen, sizeof(pen));
    owner = extension.GestureOwner;
    CHECK(owner == tw_hid_collection(&extension.Hid, pen[0]) + 1);

    ticks++;
    if (test == PEN_SILENT_TIP || test == PEN_SILENT_HOVER) pen[2]++;
    Input(&extension, pen, sizeof(pen));
    if (test == PEN_SILENT_HOVER) {
        CHECK(!tw_engine_busy(&extension.Eng));
        CHECK(!extension.TimerOn);
    }
    if (test == PEN_NEW_EPISODE) {
        pen[1] = 0;
        Input(&extension, pen, sizeof(pen));
        CHECK(!extension.PenOwnerInRange);
        pen[1] = PEN_RANGE | PEN_TIP;
        Input(&extension, pen, sizeof(pen));
    } else if (test == PEN_HOVER_AFTER_TIP) {
        pen[1] = PEN_RANGE;
        Input(&extension, pen, sizeof(pen));
    }

    buttons = (pen[1] & PEN_TIP) ? TW_BTN_LEFT : 0;
    CHECK(extension.Eng.buttons == buttons);
    /* Three seconds: longer than either wait. */
    ticks += 300;
    if (gesture_timed) RunDpc();
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.GestureOwner == owner && extension.PenOwnerInRange);
    CHECK(extension.Eng.buttons == buttons);
    CheckRawContact(buttons != 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

/* A held tip rides over late reads: the system can be late to take the next
 * report, and only 2000 ms of silence say that the pen is gone. */
static void DiagTranslatedPenHeldGaps(void)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    const UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    static const ULONG gaps[] = {150, 250, 900, 1900};
    UCHAR down[TOUCH_ABSOLUTE_BYTES], up[TOUCH_ABSOLUTE_BYTES];
    TEST_IRP release;
    unsigned i;
    int owner;

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    tick_increment = 10000UL;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    Input(&extension, pen, sizeof(pen));
    ReadAbsolute(0, down);
    ReadAbsolute(TW_BTN_LEFT, down);
    Input(&extension, pen, sizeof(pen));
    CHECK(extension.PenOwnerRepeats);
    owner = extension.GestureOwner;
    CHECK(Ioctl(&release, IOCTL_HID_READ_REPORT, up, sizeof(up), 0) == STATUS_PENDING);
    for (i = 0; i < sizeof(gaps) / sizeof(gaps[0]); i++) {
        /* The next report of the pen itself. */
        ticks += gaps[i];
        Input(&extension, pen, sizeof(pen));
        CHECK(last_completed != &release.irp && extension.Eng.buttons == TW_BTN_LEFT);
        /* A finger in the gap does not take the pointer. */
        ticks += gaps[i];
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.GestureOwner == owner && extension.Eng.buttons == TW_BTN_LEFT);
        CHECK(last_completed != &release.irp);
        Input(&extension, pen, sizeof(pen));
    }
    /* The pen vanished with its tip down: the finger takes over, no button stays. */
    ticks += 2100;
    Input(&extension, touch, sizeof(touch));
    CHECK(last_completed == &release.irp && up[0] == 1 && !up[1]);
    CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
    CHECK(!extension.PenOwnerInRange && !extension.Eng.buttons);
    Pnp(IRP_MN_REMOVE_DEVICE);
    tick_increment = 100000UL;
}

/* A hovering pen still goes after 200 ms. */
static void DiagTranslatedPenHoverGap(void)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    const UCHAR pen[] = {2, PEN_RANGE, 10, 20};

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    tick_increment = 10000UL;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    Input(&extension, pen, sizeof(pen));
    Input(&extension, pen, sizeof(pen));
    CHECK(extension.PenOwnerRepeats);
    ticks += 250;
    Input(&extension, touch, sizeof(touch));
    CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
    tick_increment = 100000UL;
}

/* Press and hold with a pen that reports only changes: silence means unchanged, so a lift
 * after 1000 ms is the right click. A pen that vanishes instead gives no click. */
static void DiagTranslatedPenHoldSilence(BOOLEAN vanish)
{
    const UCHAR touch[9] = {1, 100, 20, 1, 1};
    UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    UCHAR report[TOUCH_ABSOLUTE_BYTES];
    TEST_IRP read[8];             /* one each: the read that waits stays in the driver */
    int i;

    native_mode = FALSE;
    hybrid_reports = screen_reports = TRUE;
    tick_increment = 10000UL;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    extension.Eng.cfg.flags |= TWF_PENHOLD;
    Input(&extension, pen, sizeof(pen));
    Input(&extension, pen, sizeof(pen));
    CHECK(extension.PenOwnerRepeats && !extension.Eng.buttons);
    ticks += 1000;
    RunDpc();
    CHECK(extension.PenOwnerInRange && extension.Eng.state == TWS_HELD);
    if (vanish) {
        ticks += 1100;
        Input(&extension, touch, sizeof(touch));
        CHECK(extension.GestureOwner == tw_hid_collection(&extension.Hid, touch[0]) + 1);
        CHECK(!extension.Eng.buttons);
        /* Nothing that was queued for HID presses a button. */
        for (i = 0; i < 8; i++) {
            CHECK(Ioctl(&read[i], IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
            if (last_completed != &read[i].irp) break;
            CHECK(!report[1]);
        }
        CHECK(i && i < 8);
    } else {
        pen[1] = PEN_RANGE;
        Input(&extension, pen, sizeof(pen));
        CHECK(extension.Eng.buttons == TW_BTN_RIGHT);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
    tick_increment = 100000UL;
}

/* Unplugging with the tip down ends the contact at once, not after the wait. */
static void DiagTranslatedPenHeldRemoval(void)
{
    const UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};
    UCHAR down[TOUCH_ABSOLUTE_BYTES], up[TOUCH_ABSOLUTE_BYTES];
    TEST_IRP release;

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
    Pnp(IRP_MN_SURPRISE_REMOVAL);
    CHECK(last_completed == &release.irp);
    CHECK(!NT_SUCCESS(release.irp.IoStatus.Status) || (up[0] == 1 && !up[1]));
    CHECK(!gesture_timed);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeLegacyCalibration(void)
{
    CTL_PACKET cmd;
    const UCHAR pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20};

    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    InitCommand(&cmd, TWC_CALIB_ON);
    CHECK(SendCommand(&cmd) == STATUS_NOT_SUPPORTED);
    InitCommand(&cmd, TWC_CALIB_OFF);
    CHECK(SendCommand(&cmd) == STATUS_NOT_SUPPORTED);
    CheckNativeReport(pen, sizeof(pen), TRUE);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativePenSuppression(UCHAR down)
{
    CTL_PACKET cmd;
    UCHAR pen[] = {2, PEN_RANGE, 10, 20};

    native_mode = hybrid_reports = TRUE;
    registry_touch_enable = 1;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(pen, sizeof(pen), TRUE);
    if (down) {
        pen[1] |= down;
        CheckNativeReport(pen, sizeof(pen), TRUE);
    }
    registry_touch_enable = 0;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS);
    CHECK(!extension.Enabled);
    /* A release can leave proximity or another switch asserted. */
    if (down & PEN_TIP) {
        pen[1] &= ~PEN_TIP;
        CheckNativeReport(pen, sizeof(pen), TRUE);
    }
    if (down & (PEN_BARREL | PEN_ERASER)) {
        pen[1] = PEN_RANGE;
        CheckNativeReport(pen, sizeof(pen), TRUE);
    }
    pen[1] = PEN_RANGE | PEN_TIP;
    CheckNativeReport(pen, sizeof(pen), FALSE);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativePenReleaseOverflow(void)
{
    CTL_PACKET cmd;
    TEST_IRP read;
    UCHAR report[32], pen[] = {2, PEN_RANGE | PEN_TIP, 10, 20}, key[] = {4, 5};
    unsigned i;

    native_mode = hybrid_reports = TRUE;
    registry_touch_enable = 1;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(pen, sizeof(pen), TRUE);
    CHECK(extension.NativeDown);
    registry_touch_enable = 0;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS && !extension.Enabled);
    pen[1] = PEN_RANGE;
    Input(&extension, pen, sizeof(pen));
    for (i = 0; i < QLEN; i++) Input(&extension, key, sizeof(key));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == sizeof(pen) && !memcmp(report, pen, sizeof(pen)));
    CHECK(!extension.NativeDown);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeDescriptorEntries(void)
{
    TEST_IRP control;
    UCHAR descriptor[12], report[256];
    ULONG bytes, before;

    native_mode = physical_descriptor = TRUE;
    hybrid_reports = FALSE;
    Pnp(IRP_MN_START_DEVICE);
    memset(descriptor, 0xCC, sizeof(descriptor));
    CHECK(Ioctl(&control, IOCTL_HID_GET_DEVICE_DESCRIPTOR, descriptor,
                sizeof(descriptor), 0) == STATUS_SUCCESS);
    CHECK(descriptor[5] == 1 && descriptor[0] == 6 + 3 * descriptor[5]);
    CHECK(control.irp.IoStatus.Information == descriptor[0] && descriptor[9] == 0xCC);
    CHECK(descriptor[6] == HID_REPORT_DESCRIPTOR_TYPE);
    bytes = descriptor[7] | ((ULONG)descriptor[8] << 8);
    CHECK(bytes <= sizeof(report) && bytes >= sizeof(report_descriptor));
    CHECK(Ioctl(&control, IOCTL_HID_GET_REPORT_DESCRIPTOR, report,
                bytes, 0) == STATUS_SUCCESS);
    CHECK(control.irp.IoStatus.Information == bytes);
    CHECK(!memcmp(report, report_descriptor, sizeof(report_descriptor)));
    before = lower_calls;
    CHECK(Ioctl(&control, IOCTL_GET_PHYSICAL_DESCRIPTOR, descriptor,
                sizeof(descriptor), 0) == STATUS_NOT_SUPPORTED);
    CHECK(!control.irp.IoStatus.Information && lower_calls == before);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeCollections(const char *name)
{
    CTL_PACKET cmd;
    UCHAR touch[9] = {1, 2, 3, 1, 0};
    UCHAR pen[] = {2, 0, 10, 20};
    UCHAR key[] = {4, 5};
    BOOLEAN interleaved = (BOOLEAN)!strcmp(name, "native-interleaved");
    BOOLEAN queued_key = (BOOLEAN)!strcmp(name, "native-keyboard-queued");
    BOOLEAN keyboard = (BOOLEAN)(queued_key || !strcmp(name, "native-keyboard"));
    BOOLEAN both = (BOOLEAN)!strcmp(name, "native-both-down");

    native_mode = contact_reports = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    if (keyboard) {
        const UCHAR *binding;
        debug_level = RDCH_LEVEL_DIAG;
        CHECK(SetLevel(RDCH_LEVEL_DIAG) == STATUS_SUCCESS);
        CheckNativeReport(touch, sizeof(touch), TRUE);
        CHECK(ReadSnapshot(extension.DiagIndex, RDCH_SN_MAX) == STATUS_SUCCESS);
        binding = FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_BINDING);
        CHECK(binding && (rdch_get32(binding + RDCH_SN_BIND_FLAGS) & RDCH_SN_BIND_KEYBOARD));
        CHECK(!FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_TRANSFER));
        CHECK(FindSnapshotBlock(snapshot_data, (ULONG)snapshot_bytes, RDCH_SN_HID_REPORTS));
        CHECK(extension.CaptureCount == 1);
        CheckNativeReport(key, sizeof(key), TRUE);
        CHECK(extension.CaptureCount == 1);
        key[1] = 0;
        if (queued_key) Input(&extension, key, sizeof(key));
    } else {
        touch[4] = interleaved ? 2 : 1;
        CheckNativeReport(touch, sizeof(touch), TRUE);
        pen[1] = both ? PEN_RANGE | PEN_TIP : 0;
        CheckNativeReport(pen, sizeof(pen), TRUE);
    }
    registry_touch_enable = 0;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS && !extension.Enabled);
    if (queued_key) {
        TEST_IRP read;
        UCHAR report[32];
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        CHECK(read.irp.IoStatus.Information == sizeof(key) && !memcmp(report, key, sizeof(key)));
    } else if (keyboard) {
        CheckNativeReport(key, sizeof(key), TRUE);
    } else {
        if (!interleaved) CheckNativeReport(pen, sizeof(pen), both);
        touch[3] = touch[4] = 0;
        CheckNativeReport(touch, sizeof(touch), TRUE);
        if (interleaved) {
            touch[1]++;
            CheckNativeReport(touch, sizeof(touch), TRUE);
        }
        touch[3] = 1;
        CheckNativeReport(touch, sizeof(touch), FALSE);
        pen[1] = 0;
        if (both) CheckNativeReport(pen, sizeof(pen), TRUE);
        CheckNativeReport(pen, sizeof(pen), FALSE);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeSuppression(const char *name)
{
    TEST_IRP read;
    CTL_PACKET cmd;
    UCHAR report[32];
    UCHAR input[9] = {1, 2, 3, 1, 0};
    BOOLEAN hybrid = (BOOLEAN)!strcmp(name, "native-hybrid");
    BOOLEAN idle = (BOOLEAN)!strcmp(name, "native-idle");
    BOOLEAN calibrate = (BOOLEAN)!strcmp(name, "native-calibrate");
    unsigned before;

    native_mode = contact_reports = TRUE;
    hybrid_reports = hybrid;
    Pnp(IRP_MN_START_DEVICE);
    input[4] = hybrid ? 2 : 0;
    if (!idle) {
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        Input(&extension, input, sizeof(input));
        CHECK(read.irp.IoStatus.Information == sizeof(input) && report[3] == 1);
    }
    if (calibrate) {
        InitCommand(&cmd, TWC_CALIB_ON);
        CHECK(SendCommand(&cmd) == STATUS_NOT_SUPPORTED);
    }
    registry_touch_enable = 0;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS);
    CHECK(!extension.Enabled);
    if (!idle) {
        input[1]++;
        input[4] = 0;
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        Input(&extension, input, sizeof(input));
        CHECK(read.irp.IoStatus.Information == sizeof(input) && report[1] == input[1]);
        input[3] = 0;
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        Input(&extension, input, sizeof(input));
        CHECK(read.irp.IoStatus.Information == sizeof(input) && report[3] == 0);
    }
    before = completed;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    input[3] = 1;
    Input(&extension, input, sizeof(input));
    CHECK(completed == before);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeQueuedSuppression(const char *name)
{
    CTL_PACKET cmd;
    TEST_IRP read;
    UCHAR report[32], down[9] = {1, 2, 3, 1, 1}, up[9] = {1, 2, 3, 0, 0};
    UCHAR key[2] = {4, 5};
    BOOLEAN owed = (BOOLEAN)!strcmp(name, "native-queued-release");
    unsigned before;

    native_mode = contact_reports = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    if (owed) CheckNativeReport(down, sizeof(down), TRUE);
    else Input(&extension, down, sizeof(down));

    if (!strcmp(name, "native-queued-calibrate")) {
        InitCommand(&cmd, TWC_CALIB_OFF);
        CHECK(SendCommand(&cmd) == STATUS_NOT_SUPPORTED);
    }
    registry_touch_enable = 0;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS);
    Input(&extension, up, sizeof(up));
    Input(&extension, key, sizeof(key));
    if (owed) {
        Input(&extension, down, sizeof(down));
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        CHECK(read.irp.IoStatus.Information == sizeof(up) && !memcmp(report, up, sizeof(up)));
    }

    registry_touch_enable = 1;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == sizeof(key) && !memcmp(report, key, sizeof(key)));
    before = completed;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(completed == before);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRefusalLevel(void)
{
    unsigned before = debug_lines;

    CHECK(SetLevel(0) == STATUS_SUCCESS);
    LogRefusal(&extension, 1, STATUS_UNSUCCESSFUL, "refusal fixture");
    CHECK(debug_lines == before);
    debug_level = 1;
    CHECK(SetLevel(1) == STATUS_SUCCESS);
    LogRefusal(&extension, 1, STATUS_UNSUCCESSFUL, "refusal fixture");
    LogRefusal(&extension, 1, STATUS_UNSUCCESSFUL, "refusal fixture");
    ReadText();
    CHECK(debug_lines == before + 1 && strstr(ring_text, "refusal fixture"));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static TEST_IRP reset_power;

static void CheckHaltBeforePower(void)
{
    on_power_call = NULL;
    CHECK(extension.ReadHalted && extension.ReadFailures == 3);
}

static void FailPowerDuringReset(void)
{
    on_reset = on_mode = NULL;
    if (!bad_mode) on_power_call = CheckHaltBeforePower;
    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&reset_power, PowerDeviceD3) == STATUS_PENDING);
    CHECK(!extension.Powered);
}

static void DiagRecoveryFailure(BOOLEAN program)
{
    TEST_IRP read;
    UCHAR report[32];
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    if (program) {
        FinishRead(USBD_STATUS_CANCELED);
        RunDpc();
        FinishRead(USBD_STATUS_STALL_PID);
        CHECK(extension.ReadFailures == 2);
        bad_mode = TRUE;
        on_mode = FailPowerDuringReset;
    } else {
        FinishRead(USBD_STATUS_STALL_PID);
        RunDpc();
        bad_reset = TRUE;
        SwitchToFiber(worker_fiber);
        CHECK(extension.ReadFailures == 2 && timed);
        on_reset = FailPowerDuringReset;
    }
    RunDpc();
    SwitchToFiber(worker_fiber);
    CHECK(extension.Powered);
    if (program) {
        /* Device Mode fallback still serves input, so the third failure has not happened. */
        CHECK(!extension.ReadHalted && extension.ReadFailures == 2);
        CheckReaderEvidence(RDCH_STATE_FALLBACK, RDCH_REASON_DEVICE_MODE);
        RunDpc();
        FinishRead(USBD_STATUS_SUCCESS);
        CHECK(!extension.ReadFailures);
    } else {
        CHECK(extension.ReadHalted && extension.ReadFailures == 3);
        CHECK(read.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void QueueD3DuringReset(void)
{
    on_reset = NULL;
    CHECK(Power(&reset_power, PowerDeviceD3) == STATUS_PENDING);
    CHECK(!extension.Powered);
}

static void DiagResetD3Retry(BOOLEAN succeeds)
{
    TEST_IRP d0;
    unsigned requests, reset_at;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    FinishRead(USBD_STATUS_STALL_PID);
    RunDpc();
    requests = sync_requests;
    power_status = succeeds ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
    defer_power = bad_reset = TRUE;
    on_reset = QueueD3DuringReset;
    SwitchToFiber(worker_fiber);
    CHECK(pending_power == &reset_power.irp && !extension.Powered);
    CHECK(sync_requests == requests + 1 && extension.ReadFailures == 2);
    CHECK(!timed && !queued && !interrupt_irp);
    bad_reset = defer_power = FALSE;
    FinishPower();
    if (succeeds) {
        CHECK(!extension.Powered && extension.ReadRetryOwed && !timed && !queued);
        CHECK(Power(&d0, PowerDeviceD0) == STATUS_SUCCESS);
        CHECK(extension.ResetRequested && !timed);
    } else {
        CHECK(extension.Powered && timed && !queued && !extension.ResetRequested);
        CHECK(!extension.Work.Header.SignalState && sync_requests == requests + 1 && !interrupt_irp);
        RunDpc();
        CHECK(extension.ResetRequested && !interrupt_irp);
    }
    reset_at = trace_len;
    SwitchToFiber(worker_fiber);
    CHECK(trace[reset_at] == 'R' && !extension.ResetNeeded);
    CHECK(!extension.ReadRetryOwed && queued && !timed && !interrupt_irp);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagMixedFailures(const char *name)
{
    TEST_IRP read;
    UCHAR report[32];
    unsigned i;
    BOOLEAN all = (BOOLEAN)!strcmp(name, "mixed-all-cancel");
    BOOLEAN last = (BOOLEAN)!strcmp(name, "mixed-last-cancel");
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    for (i = 0; i < 3; i++) {
        BOOLEAN cancel = (BOOLEAN)(all || (last ? i == 2 : i != 2));
        FinishRead(cancel ? USBD_STATUS_CANCELED : USBD_STATUS_STALL_PID);
        if (i == 2) break;
        RunDpc();
        if (!cancel) {
            SwitchToFiber(worker_fiber);
            RunDpc();
        }
    }
    CHECK(extension.ReadHalted && read.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    if (!all) SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == (all ? 0U : 1U));
    if (!all) {
        CHECK(rdch_get32(refusal_data + RDCH_RF_REASON) == RDCH_REASON_OTHER);
        CHECK(rdch_get32(refusal_data + RDCH_RF_DETAIL) == TOUCH_DETAIL_READER_HALTED);
    }
    CheckReaderEvidence(RDCH_STATE_STOPPED, all ? 0 : RDCH_REASON_OTHER);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagClosedRetry(void)
{
    TEST_IRP power;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    CHECK(!timed && !queued && extension.ReadCancels == 1);
    SwitchToFiber(worker_fiber);
    CHECK(extension.Powered && timed && !queued);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void StallBeforeHalt(void)
{
    unsigned i;
    RunDpc();
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        FinishRead(USBD_STATUS_STALL_PID);
        RunDpc();
        SwitchToFiber(worker_fiber);
        RunDpc();
    }
}

static void FinalStall(void)
{
    FinishRead(USBD_STATUS_STALL_PID);
    CHECK(extension.ReadHalted);
}

static void ControlAfterHalt(BOOLEAN command)
{
    CTL_PACKET buf, before;
    ULONG_PTR used;
    ULONG in = sizeof(buf.hdr), out = sizeof(buf.hdr) + sizeof(buf.data.contacts);
    ULONG code = IOCTL_RDCTCTL_CONTACTS;

    Pnp(IRP_MN_START_DEVICE);
    StallBeforeHalt();
    InitControl(&buf);
    if (command) {
        InitCommand(&buf, TWC_MARK);
        code = IOCTL_RDCTCTL_COMMAND;
        in += sizeof(buf.data.cmd);
        out = sizeof(buf.hdr);
    }
    before = buf;
    lookup_outstanding = extension.Outstanding;
    after_lookup = FinalStall;
    CHECK(Control(control_device, code, &buf, in, out, &used) == STATUS_DEVICE_NOT_READY);
    CHECK(!after_lookup && extension.ReadHalted);
    CHECK(!used && !memcmp(&buf, &before, sizeof(buf)));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagHaltLog(BOOLEAN restart)
{
    TEST_IRP d0;
    Pnp(IRP_MN_START_DEVICE);
    StallBeforeHalt();
    FinalStall();
    SwitchToFiber(worker_fiber);
    CHECK(halt_logs == 1 && extension.ReadHalted);
    if (restart) {
        Pnp(IRP_MN_STOP_DEVICE);
        bad_mode = TRUE;
        Pnp(IRP_MN_START_DEVICE);
        CHECK(!extension.ModeSet);
    } else {
        CHECK(Power(&d0, PowerDeviceD0) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
    }
    StallBeforeHalt();
    FinalStall();
    SwitchToFiber(worker_fiber);
    CHECK(halt_logs == (restart ? 2U : 1U));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagReloadHalt(BOOLEAN feature)
{
    CTL_PACKET buf;
    UCHAR report[1 + sizeof(struct tw_cmd)];
    ULONG scroll;
    NTSTATUS st;

    Pnp(IRP_MN_START_DEVICE);
    scroll = extension.Eng.cfg.scroll_step;
    registry_scroll_step = scroll + 10;
    registry_touch_enable = 0;
    StallBeforeHalt();
    on_scroll_read = FinalStall;
    InitCommand(&buf, TWC_RELOAD);
    if (feature) {
        report[0] = TW_REPID_CMD;
        memcpy(report + 1, &buf.data.cmd, sizeof(buf.data.cmd));
        st = FeatureReport(TW_REPID_CMD, FALSE, report, sizeof(report));
    } else st = SendCommand(&buf);
    on_scroll_read = NULL;
    CHECK(st == STATUS_DEVICE_NOT_READY);
    CHECK(extension.Enabled && extension.Eng.cfg.scroll_step == scroll);
    CHECK(extension.ReloadGate.Header.SignalState && extension.RefusalGate.Header.SignalState);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void CheckSettingRecord(void)
{
    ULONG_PTR used;
    CHECK(refusal_writes == 1 && rdch_get32(refusal_data + RDCH_RF_REASON) == RDCH_REASON_SETTING);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(!memcmp(diag_buf + RDCH_LG_SIZE, refusal_data, sizeof(refusal_data)));
}

static void DiagReloadUnreadable(PCWSTR value, unsigned later)
{
    CTL_PACKET buf, before;
    struct tw_config config;
    ULONG head, tail;
    registry_touch_enable = 0;
    Pnp(IRP_MN_START_DEVICE);
    config = extension.Eng.cfg;
    extension.Qh = 1;
    head = extension.Qh;
    tail = extension.Qt;
    registry_touch_enable = 1;
    registry_scroll_step = config.scroll_step + 10;
    if (!value) config_open_status = STATUS_ACCESS_DENIED;
    config_fail_value = value;
    InitCommand(&buf, TWC_RELOAD);
    before = buf;
    CHECK(SendCommand(&buf) == STATUS_ACCESS_DENIED);
    CHECK(config_query_failures == (value ? 1U : 0U) && config_later_successes == later);
    CHECK(!memcmp(&buf, &before, sizeof(buf)) && !extension.Enabled);
    CHECK(!memcmp(&extension.Eng.cfg, &config, sizeof(config)));
    CHECK(extension.Qh == head && extension.Qt == tail);
    CHECK(extension.ReloadGate.Header.SignalState && extension.RefusalGate.Header.SignalState);
    CheckReaderEvidence(RDCH_STATE_DECLINED, RDCH_REASON_SETTING);
    CheckSettingRecord();
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRefusalAfterClear(void)
{
    CTL_PACKET buf;
    struct rdch_refusal record = {0};
    record.id.driver = RDCH_DRV_TOUCH;
    record.id.function = RDCH_FN_USB_TOUCH;
    record.step = RDCH_STEP_PROTOCOL;
    record.reason = RDCH_REASON_DEVICE_MODE;
    record.attempt = 5;
    rdch_refusal_write(refusal_data, &record);
    refusal_writes = refusal_query_failures = 1;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!refusal_query_failures && refusal_writes == 1);
    CHECK(rdch_get32(refusal_data + RDCH_RF_ATTEMPT) == 5);
    registry_touch_enable = 0;
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS && refusal_writes == 2);
    CHECK(rdch_get32(refusal_data + RDCH_RF_ATTEMPT) == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSettingHalt(void)
{
    CTL_PACKET buf;
    TEST_IRP power;
    registry_touch_enable = 0;
    Pnp(IRP_MN_START_DEVICE);
    CheckSettingRecord();
    StallBeforeHalt();
    FinalStall();
    SwitchToFiber(worker_fiber);
    CheckReaderEvidence(RDCH_STATE_STOPPED, RDCH_REASON_OTHER);
    ReadText();
    CHECK(strstr(head_text, "interrupt reader halted") || strstr(ring_text, "interrupt reader halted"));
    CheckSettingRecord();
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CheckReaderEvidence(RDCH_STATE_DECLINED, RDCH_REASON_SETTING);
    CheckSettingRecord();
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CheckSettingRecord();
    registry_touch_enable = 1;
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CHECK(refusal_writes == 2 && rdch_get32(refusal_data + RDCH_RF_STEP) == RDCH_STEP_CLEARED);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSettingRestart(void)
{
    CTL_PACKET buf;
    TEST_IRP power;
    ULONG first;
    registry_touch_enable = 0;
    Pnp(IRP_MN_START_DEVICE);
    CheckSettingRecord();
    first = rdch_get32(refusal_data + RDCH_RF_UPTIME_MS);
    ticks += 17;
    Pnp(IRP_MN_STOP_DEVICE);
    Pnp(IRP_MN_START_DEVICE);
    CHECK(refusal_writes == 2 && rdch_get32(refusal_data + RDCH_RF_ATTEMPT) == 2);
    CHECK(rdch_get32(refusal_data + RDCH_RF_UPTIME_MS) > first);
    CHECK(rdch_get32(refusal_data + RDCH_RF_REASON) == RDCH_REASON_SETTING);
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS && refusal_writes == 2);
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(refusal_writes == 2);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSettingRetry(const char *name)
{
    CTL_PACKET buf;
    TEST_IRP power;
    ULONG_PTR used;
    if (!strcmp(name, "setting-retry-open")) refusal_open_failures = 1;
    else if (!strcmp(name, "setting-retry-query")) refusal_query_failures = 1;
    else refusal_write_failures = 1;
    registry_touch_enable = 0;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(!refusal_writes && !refusal_open_failures && !refusal_query_failures && !refusal_write_failures);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(GetWord(RDCH_LG_SIZE + RDCH_RF_ATTEMPT) == 1);
    InitCommand(&buf, TWC_RELOAD);
    if (!strcmp(name, "setting-retry-open")) {
        Pnp(IRP_MN_STOP_DEVICE);
        Pnp(IRP_MN_START_DEVICE);
    } else if (!strcmp(name, "setting-retry-query")) {
        CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
    } else CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CheckSettingRecord();
    CHECK(rdch_get32(refusal_data + RDCH_RF_ATTEMPT) == 1);
    CHECK(SendCommand(&buf) == STATUS_SUCCESS && refusal_writes == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagSettingFallback(void)
{
    CTL_PACKET buf;
    struct rdch_refusal first, setting, restored;
    ULONG_PTR used;
    bad_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(rdch_refusal_read(&first, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(first.reason == RDCH_REASON_DEVICE_MODE && first.wait_limit_ms);
    InitCommand(&buf, TWC_RELOAD);
    registry_touch_enable = 0;
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CHECK(rdch_refusal_read(&setting, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(setting.reason == RDCH_REASON_SETTING);
    registry_touch_enable = 1;
    CHECK(SendCommand(&buf) == STATUS_SUCCESS);
    CheckReaderEvidence(RDCH_STATE_FALLBACK, RDCH_REASON_DEVICE_MODE);
    CHECK(rdch_refusal_read(&restored, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
    CHECK(restored.reason == RDCH_REASON_DEVICE_MODE && restored.step == first.step &&
          restored.status == first.status && restored.waited_ms == first.waited_ms &&
          restored.wait_limit_ms == first.wait_limit_ms && restored.attempt == setting.attempt);
    CHECK(Control(control_device, RDCHCTL_GET_DIAGNOSTICS, diag_buf, 0, sizeof(diag_buf),
                  &used) == STATUS_SUCCESS && GetWord(RDCH_LG_REFUSALS) == 1);
    CHECK(!memcmp(diag_buf + RDCH_LG_SIZE, refusal_data, sizeof(refusal_data)));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void FailNextCompletion(PIO_COMPLETION_ROUTINE routine, BOOLEAN usb)
{
    fail_completion = routine;
    fail_usb_completion = usb;
}

static void DiagNativeFeatureRegistration(void)
{
    UCHAR report[2] = {2, 0};
    ULONG before;

    native_mode = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Native);
    extension.ReportBits[REPORT_FEATURE][2] = 8;
    before = lower_calls;
    short_feature = TRUE;
    CHECK(FeatureReport(2, FALSE, report, sizeof(report)) == STATUS_DEVICE_DATA_ERROR);
    CHECK(lower_calls == before + 1);
    short_feature = FALSE;
    FailNextCompletion(SyncDone, TRUE);
    CHECK(FeatureReport(2, FALSE, report, sizeof(report)) == STATUS_SUCCESS);
    CHECK(lower_calls == before + 2 && failed_registrations == 1 && plain_returns == 1);
    CHECK(!extension.Submitting && !completion_refs);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
    CheckCompletionReference();
}

static void DiagSyncRegistration(const char *name)
{
    ULONG before = lower_calls, done = completed;
    BOOLEAN start = !strcmp(name, "completion-start");
    if (start || !strcmp(name, "completion-sync-start")) {
        FailNextCompletion(SyncDone, !start);
        CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_SUCCESS);
        CHECK(lower_calls > before + 1 && completed == done + 1);
        CHECK(!extension.ConfigBusy && !completion_refs);
        CheckReaderEvidence(RDCH_STATE_SERVED, 0);
    } else {
        Pnp(IRP_MN_START_DEVICE);
        before = lower_calls;
        FailNextCompletion(SyncDone, TRUE);
        if (!strcmp(name, "completion-sync-stop")) {
            Pnp(IRP_MN_STOP_DEVICE);
            CHECK(lower_calls == before + 2 && deselects == 1 && !allocs);
            Pnp(IRP_MN_START_DEVICE);
        } else {
            RunDpc();
            FinishRead(USBD_STATUS_STALL_PID);
            before = lower_calls;
            RunDpc();
            SwitchToFiber(worker_fiber);
            CHECK(lower_calls > before && extension.ReadFailures == 1 && queued);
            RunDpc();
            CHECK(interrupt_irp);
        }
    }
    CHECK(failed_registrations == 1 && plain_completions == 1 && plain_returns == 1);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs && !completion_refs);
    CheckCompletionReference();
}

static TEST_IRP registration_power;
static void QueueRegistrationPower(void)
{
    CHECK(Power(&registration_power, PowerDeviceD3) == STATUS_PENDING);
}

static void QueueAtFailedStart(void)
{
    QueueRegistrationPower();
    lower_start_status = STATUS_UNSUCCESSFUL;
}

static void DiagPowerRegistration(const char *name)
{
    BOOLEAN direct = !strcmp(name, "completion-power-direct");
    BOOLEAN stopped = !strcmp(name, "completion-power-stopped");
    BOOLEAN stopping = !strcmp(name, "completion-power-stopping");
    BOOLEAN start_owner = !strcmp(name, "completion-power-start-owner");
    BOOLEAN stop_owner = !strcmp(name, "completion-power-stop-owner");
    BOOLEAN repeat = !strcmp(name, "completion-power-repeat");
    BOOLEAN pending = !(direct || stopped);
    BOOLEAN d0 = direct || repeat;
    unsigned calls, next, done;
    TEST_IRP earlier;
    Pnp(IRP_MN_START_DEVICE);
    if (direct) {
        CHECK(Power(&earlier, PowerDeviceD3) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
        CHECK(!extension.InD0);
    } else if (stopped || start_owner) {
        Pnp(IRP_MN_STOP_DEVICE);
    } else if (stopping) {
        RunDpc();
        CHECK(interrupt_irp);
    }
    calls = power_calls;
    next = power_next;
    done = completed;
    FailNextCompletion(PowerDone, FALSE);
    if (start_owner) {
        on_lower_start = QueueAtFailedStart;
        trace_power = TRUE;
        CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_UNSUCCESSFUL);
        on_lower_start = NULL;
    } else if (stop_owner || stopping) {
        if (stopping) on_cancel = QueueRegistrationPower;
        else on_config_release = QueueRegistrationPower;
        Pnp(IRP_MN_STOP_DEVICE);
        on_cancel = on_config_release = NULL;
    } else {
        if (direct) level = DISPATCH_LEVEL;
        CHECK(Power(&registration_power, d0 ? PowerDeviceD0 : PowerDeviceD3) ==
              (pending ? STATUS_PENDING : STATUS_SUCCESS));
        level = PASSIVE_LEVEL;
        if (pending) SwitchToFiber(worker_fiber);
    }
    CHECK(power_calls == calls + 1 && power_next == next + 1);
    CHECK(completed == done + start_owner);
    CHECK(failed_registrations == 1 && plain_completions == 1 && plain_returns == 1);
    CHECK(registration_power.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(((registration_power.stack[1].Control & SL_PENDING_RETURNED) != 0) == pending);
    CHECK(!extension.PowerBelow && extension.PowerClear.Header.SignalState &&
          IsListEmpty(&extension.PowerQueue) && extension.InD0 == d0 && !extension.ConfigBusy);
    if (direct) {
        CHECK(extension.Powered && extension.ResetRequested);
        SwitchToFiber(worker_fiber);
        RunDpc();
        CHECK(interrupt_irp);
    }
    lower_start_status = STATUS_SUCCESS;
    Pnp(IRP_MN_REMOVE_DEVICE);
    CheckCompletionReference();
}

static void DiagLegacyCancel(const char *name)
{
    USBD_STATUS usb = strstr(name, "canceling") ? 0x00020000UL :
        strstr(name, "modern") ? 0xC0010000UL : 0x00010000UL;
    unsigned i;
    if (strstr(name, "-sync")) {
        URB urb;
        RtlZeroMemory(&urb, sizeof(urb));
        urb.UrbHeader.Length = sizeof(urb.UrbPipeRequest);
        urb.UrbHeader.Function = URB_FUNCTION_RESET_PIPE;
        fail_request = 1;
        fail_usb = usb;
        CHECK(SubmitSync(&extension, &urb, 2000, FALSE) == STATUS_DEVICE_DATA_ERROR);
    } else {
        Pnp(IRP_MN_START_DEVICE);
        for (i = 0; i < 3; i++) {
            RunDpc();
            FinishReadStatus(STATUS_SUCCESS, usb);
        }
        CHECK(extension.ReadHalted && extension.ReadCancels == 3);
        CHECK(extension.Eng.st.frames == 0 && !extension.ResetNeeded && !queued && !timed);
        Pnp(IRP_MN_REMOVE_DEVICE);
    }
}

static void DiagSyncStorage(BOOLEAN buffer)
{
    check_urb_copy = !buffer;
    check_descriptor_buffer = buffer;
    Pnp(IRP_MN_START_DEVICE);
    CHECK(extension.Sel && extension.Sel->UrbSelectConfiguration.ConfigurationDescriptor == extension.Cd);
    CHECK(extension.Sel->UrbSelectConfiguration.ConfigurationHandle == &selects);
    CHECK(extension.Sel->UrbSelectConfiguration.Interface.InterfaceHandle == &sync_requests);
    CHECK(extension.In == &interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}

static void DiagSyncLength(void)
{
    URB urb;
    UCHAR *buffer = Pool(NonPagedPool, sizeof(device_descriptor) + 1);
    RtlZeroMemory(&urb, sizeof(urb));
    UsbBuildGetDescriptorRequest(&urb, sizeof(urb.UrbControlDescriptorRequest),
                                 USB_DEVICE_DESCRIPTOR_TYPE, 0, 0, buffer, NULL,
                                 sizeof(device_descriptor) + 1, NULL);
    CHECK(SubmitSync(&extension, &urb, 2000, FALSE) == STATUS_SUCCESS);
    CHECK(urb.UrbControlDescriptorRequest.TransferBufferLength == sizeof(device_descriptor));
    FreePool(buffer);
    CHECK(!allocs);
}

static void DiagStartAlloc(unsigned request, BOOLEAN retry)
{
    unsigned before, before_release, sent, released, live;
    NTSTATUS expected;
    UCHAR contacts;
    if (retry) {
        fail_request = request - 1;
        fail_usb = USBD_STATUS_STALL_PID;
    }
    fail_irp_request = request;
    expected = PnpStatus(&fdo, IRP_MN_START_DEVICE);
    CHECK(!fail_irp_request && (!retry || !extension.ModeSet));
    CHECK(expected == (request <= 5 ? STATUS_INSUFFICIENT_RESOURCES : STATUS_SUCCESS));
    sent = sync_requests;
    released = deselects;
    live = allocs;
    contacts = extension.Maxc;
    if (NT_SUCCESS(expected)) Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!allocs);

    before = sync_requests;
    before_release = deselects;
    if (retry) fail_request = before + request - 1;
    fail_pool_request = before + request;
    fail_pool_size = request == 4 ? sizeof(struct _URB_SELECT_CONFIGURATION) :
        request <= 5 ? sizeof(struct _URB_CONTROL_DESCRIPTOR_REQUEST) :
        sizeof(struct _URB_CONTROL_VENDOR_OR_CLASS_REQUEST);
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == expected);
    CHECK(!fail_pool_request && sync_requests - before == sent);
    CHECK(deselects - before_release == released);
    CHECK(allocs == live && extension.Maxc == contacts && (!retry || !extension.ModeSet));
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!allocs);
}

static void CheckOptionalStall(unsigned request)
{
    CHECK(failed_usb == USBD_STATUS_STALL_PID && failed_function == URB_FUNCTION_CLASS_INTERFACE);
    CHECK(failed_command == (request == 7 ? 0x09 : request == 8 ? 0x0A : 0x01));
    CHECK(failed_value == (request == 7 ? 0x0303 : request == 8 ? 0 : 0x0305));
}

static void DiagStartRequest(const char *name)
{
    BOOLEAN recovery = strstr(name, "recovery") != NULL;
    BOOLEAN stall = strstr(name, "stall") != NULL;
    unsigned request = (unsigned)atoi(strrchr(name, '-') + 1);
    fail_usb = stall ? USBD_STATUS_STALL_PID : USBD_STATUS_DEVICE_GONE;
    if (recovery) {
        BOOLEAN fallback;
        Pnp(IRP_MN_START_DEVICE);
        bad_mode = strstr(name, "retry") != NULL;
        if (stall) {
            RunDpc();
            CHECK(interrupt_irp);
            FinishRead(USBD_STATUS_STALL_PID);
            RunDpc();
            fail_request = sync_requests + 1 + request;  /* Pipe reset precedes programming. */
            SwitchToFiber(worker_fiber);
            CheckOptionalStall(request + 5);
            CHECK(!extension.ResetNeeded && !extension.ResetRequested && !extension.ReadHalted);
            CHECK(queued || timed);
            RunDpc();
            CHECK(interrupt_irp);
        } else {
            fail_request = sync_requests + request;
            CHECK(ProgramInput(&extension, TRUE, &fallback) == STATUS_DEVICE_NOT_CONNECTED);
            CHECK(extension.ReadGone && sync_requests == fail_request);
        }
    } else {
        bad_mode = strstr(name, "retry") != NULL;
        fail_request = request;
        CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) ==
              (stall ? STATUS_SUCCESS : STATUS_DEVICE_NOT_CONNECTED));
        if (!stall) {
            struct rdch_refusal record;
            CHECK(!extension.Started && !extension.Worker && !allocs && !deselects);
            CHECK(sync_requests == fail_request);
            CheckReaderEvidence(RDCH_STATE_DECLINED, RDCH_REASON_OTHER);
            CHECK(refusal_writes == 1 &&
                  rdch_refusal_read(&record, refusal_data, sizeof(refusal_data)) == RDCH_READ_OK);
            CHECK(record.status == (ULONG)STATUS_DEVICE_NOT_CONNECTED);
            CHECK(record.detail == (request <= 4 ? 1U : request == 5 ? 2U : 6U));
            CHECK(!strcmp(record.text, request <= 4 ? "the device's configuration failed" :
                          request == 5 ? "report descriptor unreadable or invalid" :
                          "device disconnected during input setup"));
        } else {
            CheckOptionalStall(request);
            CHECK(extension.Started && extension.Maxc == (request == 9 ? 0 : 2));
        }
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeFrameOverflow(void)
{
    TEST_IRP read;
    UCHAR report[32], first[9] = {1, 2, 3, 1, 2};
    UCHAR second[9] = {1, 5, 3, 1, 0}, down[9] = {1, 2, 3, 1, 1};
    UCHAR key[2] = {4, 0};
    unsigned i, keys = 0, packets = 0;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(down, sizeof(down), TRUE);
    Input(&extension, first, sizeof(first));
    for (i = 0; i < QLEN - 2; i++) {
        key[1] = (UCHAR)i;
        Input(&extension, key, sizeof(key));
    }
    Input(&extension, second, sizeof(second));
    while (extension.Qt != extension.Qh) {
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        if (report[0] == 4) CHECK(report[1] == keys++);
        else {
            CHECK(packets < 2 && !memcmp(report, packets ? second : first, sizeof(first)));
            packets++;
        }
    }
    CHECK(keys == QLEN - 2 && (packets == 0 || packets == 2));
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void SetTouchEnabled(BOOLEAN enabled)
{
    CTL_PACKET cmd;
    registry_touch_enable = enabled;
    InitCommand(&cmd, TWC_RELOAD);
    CHECK(SendCommand(&cmd) == STATUS_SUCCESS && extension.Enabled == enabled);
}

static void DiagNativeSuppressedContinuation(void)
{
    UCHAR first[9] = {1, 2, 3, 1, 2}, second[9] = {1, 5, 3, 1, 0};
    UCHAR key[2] = {4, 5};
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, first, sizeof(first));
    SetTouchEnabled(FALSE);
    Input(&extension, second, sizeof(second));
    SetTouchEnabled(TRUE);
    Input(&extension, key, sizeof(key));
    CHECK(extension.Qh == (extension.Qt + 1) % QLEN);
    CHECK(extension.NativeEntry[extension.Qt].Collection < 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativePendingDown(void)
{
    TEST_IRP read;
    UCHAR report[32], first[9] = {1, 2, 3, 0, 2}, second[9] = {1, 5, 3, 1, 0};
    UCHAR up[9] = {1, 0, 0, 0, 2}, key[2] = {4, 5};
    unsigned i, lifts = 0;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(first, sizeof(first), TRUE);
    CHECK(!extension.NativeDown && extension.NativeHid.partial[0].expect);
    Input(&extension, second, sizeof(second));
    Input(&extension, up, sizeof(up));
    for (i = 0; i < QLEN; i++) Input(&extension, key, sizeof(key));
    up[4] = 0;
    Input(&extension, up, sizeof(up));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(!memcmp(report, second, sizeof(second)) && extension.NativeDown);
    while (extension.Qt != extension.Qh) {
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        if (report[0] == 1) {
            CHECK(!report[3] && report[4] == (lifts ? 0 : 2));
            lifts++;
        }
    }
    CHECK(lifts == 2 && !extension.NativeDown);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static ULONG NativeRandom(ULONG *seed)
{
    *seed = *seed * 1664525UL + 1013904223UL;
    return *seed >> 16;
}

static void NativeRandomRead(unsigned *left, UCHAR *number, unsigned *seen, unsigned *down)
{
    TEST_IRP read;
    UCHAR report[32];
    unsigned done;
    ULONG_PTR bytes;
    if (extension.Qt == extension.Qh) return;
    done = completed;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    if (completed == done) {
        CHECK(CancelIrp(&read.irp));
        CHECK(completed == done + 1 && last_completed == &read.irp);
        CHECK(read.irp.IoStatus.Status == STATUS_CANCELLED && !read.irp.IoStatus.Information);
        return;
    }
    CHECK(completed == done + 1 && last_completed == &read.irp);
    CHECK(read.irp.IoStatus.Status == STATUS_SUCCESS);
    bytes = read.irp.IoStatus.Information;
    CHECK(bytes == 9 || bytes == 4 || bytes == 2);
    if (report[0] == 1) {
        CHECK(bytes == 9);
        if (report[4]) {
            CHECK(!*left && report[4] == 2);
            *left = 1;
            *number = report[1];
        } else if (*left) {
            CHECK(report[1] == *number);
            *left = 0;
        } else CHECK(report[1] == 0);
        if (report[3]) *down |= 1;
        else if (!*left) *down &= ~1U;
        if (*down & 1) *seen |= 1;
    } else if (report[0] == 2) {
        CHECK(bytes == 4);
        if (report[1]) {
            *seen |= 2;
            *down |= 2;
        } else *down &= ~2U;
    } else CHECK(bytes == 2 && report[0] == 4);
}

static void DiagNativeRandomPending(void)
{
    TEST_IRP read;
    UCHAR key[2] = {4, 5}, report[32];
    unsigned done;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    Input(&extension, key, sizeof(key));
    CHECK(extension.Qt != extension.Qh);
    extension.Powered = FALSE;
    done = completed;
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(completed == done);
    CHECK(CancelIrp(&read.irp));
    CHECK(completed == done + 1 && last_completed == &read.irp && IsListEmpty(&extension.Reads));
    CHECK(read.irp.IoStatus.Status == STATUS_CANCELLED && !read.irp.IoStatus.Information);
    extension.Powered = TRUE;
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeRandom(void)
{
    ULONG seed = 0x17385AUL;
    UCHAR touch[9] = {1, 0, 3, 1, 2}, pen[4] = {2, PEN_RANGE | PEN_TIP, 2, 3}, key[2] = {4, 5};
    unsigned i, j, left = 0, seen = 0, down = 0;
    UCHAR number = 0;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    for (i = 0; i < 300; i++) {
        touch[1] = (UCHAR)(i % 255 + 1);
        touch[3] = 1;
        touch[4] = 2;
        Input(&extension, touch, sizeof(touch));
        if (NativeRandom(&seed) % 2) pen[1] ^= PEN_RANGE | PEN_TIP;
        Input(&extension, pen, sizeof(pen));
        for (j = NativeRandom(&seed) % 75; j; j--)
            Input(&extension, key, sizeof(key));
        for (j = NativeRandom(&seed) % 5; j; j--)
            NativeRandomRead(&left, &number, &seen, &down);
        touch[4] = 0;
        Input(&extension, touch, sizeof(touch));
        if (NativeRandom(&seed) % 3 == 0) {
            touch[1] = touch[3] = 0;
            Input(&extension, touch, sizeof(touch));
        }
        for (j = NativeRandom(&seed) % 65; j; j--)
            NativeRandomRead(&left, &number, &seen, &down);
    }
    touch[1] = touch[3] = touch[4] = pen[1] = 0;
    Input(&extension, touch, sizeof(touch));
    Input(&extension, pen, sizeof(pen));
    for (i = 0; i < QLEN; i++) Input(&extension, key, sizeof(key));
    while (extension.Qt != extension.Qh) NativeRandomRead(&left, &number, &seen, &down);
    CHECK(seen == 3 && !left && !down && !extension.NativeDown);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagClaimedSuccess(void)
{
    TEST_IRP power;
    unsigned i;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    for (i = 0; i < 2; i++) {
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        RunDpc();
    }
    CHECK(extension.ReadFailures == 2 && extension.ReadCancels == 2);
    cancel_status = STATUS_SUCCESS;
    power_status = STATUS_UNSUCCESSFUL;
    CHECK(Power(&power, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(cancellations == 1 && extension.Powered && !extension.CancelIrp);
    RunDpc();
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    CheckCancelRetry(1);
    RunDpc();
    CHECK(interrupt_irp);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeOverflow(const char *name)
{
    CTL_PACKET cmd;
    TEST_IRP read;
    UCHAR report[32], down[9] = {1, 2, 3, 1, 1}, up[9] = {1, 5, 3, 0, 0};
    UCHAR key[2] = {4, 5};
    BOOLEAN hybrid = !strcmp(name, "native-overflow-hybrid");
    BOOLEAN enabled = !strcmp(name, "native-overflow-enabled");
    unsigned i;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(down, sizeof(down), TRUE);
    if (!enabled) {
        registry_touch_enable = 0;
        InitCommand(&cmd, TWC_RELOAD);
        CHECK(SendCommand(&cmd) == STATUS_SUCCESS && !extension.Enabled);
    }
    if (hybrid) up[4] = 2;
    Input(&extension, up, sizeof(up));
    for (i = 0; i < QLEN + 2; i++) Input(&extension, key, sizeof(key));
    if (hybrid) {
        up[4] = 0;
        up[1]++;
        Input(&extension, up, sizeof(up));
        for (i = 0; i < QLEN; i++) Input(&extension, key, sizeof(key));
    }
    if (!enabled) {
        Input(&extension, down, sizeof(down));
        key[1]++;
        Input(&extension, key, sizeof(key));
    }
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == sizeof(up) && report[0] == 1 && !report[3] &&
          report[4] == (hybrid ? 2 : 0));
    if (hybrid) {
        for (i = 0; i < QLEN && extension.NativeDown; i++) {
            CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
            if (report[0] == 1) CHECK(!memcmp(report, up, sizeof(up)));
        }
    }
    CHECK(!extension.NativeDown);
    while (extension.Qt != extension.Qh) {
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        CHECK(read.irp.IoStatus.Information == sizeof(key) && report[0] == key[0]);
    }
    if (!enabled) CHECK(report[1] == key[1]);
    CheckNativeReport(down, sizeof(down), enabled);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeDeliveredFrame(void)
{
    TEST_IRP read;
    UCHAR report[32], first[9] = {1, 2, 3, 1, 2};
    UCHAR second[9] = {1, 5, 3, 1, 0}, up[9] = {1, 0, 0, 0, 0};
    UCHAR key[2] = {4, 5};
    unsigned i;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(first, sizeof(first), TRUE);
    CHECK(extension.NativeDown && extension.NativeHid.partial[0].expect);
    Input(&extension, second, sizeof(second));
    CHECK(!extension.Hid.partial[0].expect && extension.NativeHid.partial[0].expect);
    Input(&extension, up, sizeof(up));
    for (i = 0; i < QLEN - 2; i++) Input(&extension, key, sizeof(key));
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == sizeof(second) && !memcmp(report, second, sizeof(second)));
    CHECK(!extension.NativeHid.partial[0].expect && extension.NativeDown);
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    CHECK(read.irp.IoStatus.Information == sizeof(up) && !memcmp(report, up, sizeof(up)));
    CHECK(!extension.NativeDown);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagNativeFullFrame(void)
{
    TEST_IRP read;
    UCHAR report[32], input[9] = {1, 2, 3, 1, 1};
    unsigned i;
    native_mode = hybrid_reports = TRUE;
    Pnp(IRP_MN_START_DEVICE);
    CheckNativeReport(input, sizeof(input), TRUE);
    input[3] = 0;
    input[4] = QLEN;
    for (i = 0; i < QLEN; i++) {
        input[1] = (UCHAR)i;
        Input(&extension, input, sizeof(input));
        input[4] = 0;
    }
    for (i = 1; i < QLEN; i++) {
        CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
        CHECK(read.irp.IoStatus.Information == sizeof(input) && report[1] == i);
    }
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagRecoveryGone(const char *name)
{
    BOOLEAN mode = strstr(name, "-mode-") != NULL;
    BOOLEAN usb = strstr(name, "-usb") != NULL;
    TEST_IRP read;
    UCHAR report[32];
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
    RunDpc();
    CHECK(Ioctl(&read, IOCTL_HID_READ_REPORT, report, sizeof(report), 0) == STATUS_PENDING);
    FinishRead(USBD_STATUS_STALL_PID);
    CHECK(extension.ReadFailures == 2);
    disconnect_function = mode ? URB_FUNCTION_CLASS_INTERFACE : URB_FUNCTION_RESET_PIPE;
    disconnect_nt = usb ? STATUS_SUCCESS : STATUS_NO_SUCH_DEVICE;
    disconnect_usb = usb ? USBD_STATUS_DEVICE_GONE : USBD_STATUS_SUCCESS;
    RunDpc();
    SwitchToFiber(worker_fiber);
    CHECK(extension.ReadGone && extension.ReadHalted && extension.ReadFailures == 2);
    CHECK(!queued && !timed && !interrupt_irp && !refusal_writes);
    CHECK(read.irp.IoStatus.Status == STATUS_DEVICE_NOT_CONNECTED);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    CheckGoneLog(usb ? USBD_STATUS_DEVICE_GONE : STATUS_NO_SUCH_DEVICE);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!deselects);
}

static PVOID usb_fiber;
static NTSTATUS gone_status;

static void PauseSyncDisconnect(void)
{
    on_sync_disconnect = NULL;
    CHECK(extension.InD0 && extension.Submitting && !interrupt_irp);
    SwitchToFiber(main_fiber);
}

static void FinishStoppingSync(void)
{
    on_submission_wait = NULL;
    CHECK(extension.Stopping && extension.InD0 && extension.Submitting && !deselects);
    SwitchToFiber(usb_fiber);
    CHECK(!extension.Submitting);
}

static VOID NTAPI SyncGoneRequest(PVOID context)
{
    TEST_IRP request;
    HID_XFER_PACKET transfer;
    UCHAR report[32] = {1};
    if (context) {
        transfer.reportBuffer = report;
        transfer.reportBufferLen = sizeof(report);
        transfer.reportId = 1;
        gone_status = Ioctl(&request, IOCTL_HID_SET_OUTPUT_REPORT, &transfer, sizeof(transfer), 0);
    } else {
        gone_status = Ioctl(&request, IOCTL_HID_GET_STRING, report, sizeof(report),
                            0x04090000UL | HID_STRING_ID_IPRODUCT);
    }
    SwitchToFiber(worker_fiber);
    CHECK(0);
}

static void DiagSyncGone(BOOLEAN output)
{
    native_mode = output;
    Pnp(IRP_MN_START_DEVICE);
    fail_read_alloc = TRUE;
    RunDpc();
    fail_read_alloc = FALSE;
    CHECK(timed && !interrupt_irp && extension.InD0);
    if (output) extension.ReportBits[REPORT_OUTPUT][1] = 8;
    usb_fiber = CreateFiber(0, SyncGoneRequest, output ? &extension : NULL);
    CHECK(usb_fiber != NULL);
    on_sync_disconnect = PauseSyncDisconnect;
    on_submission_wait = FinishStoppingSync;
    disconnect_nt = STATUS_NO_SUCH_DEVICE;
    disconnect_function = output ? URB_FUNCTION_CLASS_INTERFACE : URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    SwitchToFiber(usb_fiber);
    CHECK(!on_sync_disconnect && extension.Submitting && !extension.Stopping);
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!on_submission_wait && !deselects && extension.ReadGone);
    DeleteFiber(usb_fiber);
    CHECK(gone_status == STATUS_DEVICE_NOT_CONNECTED);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    CheckGoneLog(STATUS_NO_SUCH_DEVICE);
    CHECK(!refusal_writes);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static PVOID halt_gone_resume;

static void PauseHaltString(void)
{
    on_sync_disconnect = NULL;
    CHECK(extension.Submitting && interrupt_irp && !extension.ReadGone);
    SwitchToFiber(main_fiber);
}

static VOID NTAPI HaltStringRequest(PVOID context)
{
    TEST_IRP request;
    UCHAR report[32];
    (void)context;
    gone_status = Ioctl(&request, IOCTL_HID_GET_STRING, report, sizeof(report),
                        0x04090000UL | HID_STRING_ID_IPRODUCT);
    SwitchToFiber(halt_gone_resume);
    CHECK(0);
}

static void FinishHaltString(void)
{
    CHECK(extension.ReadHalted && !extension.ReadGone && !refusal_writes);
    SwitchToFiber(usb_fiber);
    CHECK(gone_status == STATUS_DEVICE_NOT_CONNECTED && extension.ReadGone);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
}

static void FinishHaltStringDuringRefusal(void)
{
    on_refusal_write = NULL;
    FinishHaltString();
}

static void DiagHaltStringGone(BOOLEAN during)
{
    ULONG halt_state, halt_reason;

    Pnp(IRP_MN_START_DEVICE);
    StallBeforeHalt();
    usb_fiber = CreateFiber(0, HaltStringRequest, NULL);
    CHECK(usb_fiber != NULL);
    on_sync_disconnect = PauseHaltString;
    disconnect_nt = STATUS_NO_SUCH_DEVICE;
    disconnect_function = URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    SwitchToFiber(usb_fiber);
    CHECK(!on_sync_disconnect && extension.Submitting);
    FinalStall();
    ReadReaderEvidence();
    halt_state = GetWord(RDCH_EV_STATE);
    CHECK(!refusal_writes);
    halt_reason = GetWord(RDCH_EV_REASON);
    halt_gone_resume = during ? worker_fiber : main_fiber;
    if (during) on_refusal_write = FinishHaltStringDuringRefusal;
    else FinishHaltString();
    SwitchToFiber(worker_fiber);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    CHECK(halt_state == RDCH_STATE_STOPPED && halt_reason == RDCH_REASON_OTHER);
    CHECK(!on_refusal_write && refusal_writes == 1);
    CHECK(rdch_get32(refusal_data + RDCH_RF_REASON) == RDCH_REASON_OTHER &&
          rdch_get32(refusal_data + RDCH_RF_DETAIL) == TOUCH_DETAIL_READER_HALTED);
    ReadText();
    CHECK(strstr(ring_text, "interrupt reader stopped: device gone (C000000E)"));
    CHECK(strstr(ring_text, "interrupt reader halted"));
    DeleteFiber(usb_fiber);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!deselects && !allocs);
}

static void GoneDuringReload(void)
{
    FinishRead(USBD_STATUS_DEVICE_GONE);
    CHECK(extension.ReadGone);
}

static void DiagReloadGone(void)
{
    CTL_PACKET buf;
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    registry_touch_enable = 0;
    registry_scroll_step = extension.Eng.cfg.scroll_step + 10;
    on_scroll_read = GoneDuringReload;
    InitCommand(&buf, TWC_RELOAD);
    CHECK(SendCommand(&buf) == STATUS_DEVICE_NOT_READY);
    CHECK(extension.ReadGone && extension.Enabled && !refusal_writes);
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagStartGone(void)
{
    disconnect_function = URB_FUNCTION_GET_DESCRIPTOR_FROM_INTERFACE;
    disconnect_usb = USBD_STATUS_DEVICE_GONE;
    CHECK(PnpStatus(&fdo, IRP_MN_START_DEVICE) == STATUS_DEVICE_NOT_CONNECTED);
    CheckReaderEvidence(RDCH_STATE_DECLINED, RDCH_REASON_OTHER);
    CHECK(rdch_get32(refusal_data + RDCH_RF_REASON) == RDCH_REASON_OTHER);
    CHECK(!extension.ConfigBusy && !extension.Worker && !deselects);
    disconnect_function = 0;
    Pnp(IRP_MN_START_DEVICE);
    CheckReaderEvidence(RDCH_STATE_SERVED, 0);
    Pnp(IRP_MN_REMOVE_DEVICE);
}

static void DiagFound(void)
{
    CheckReaderEvidence(RDCH_STATE_STOPPED, 0);
    CHECK(GetWord(RDCH_EV_INDEX) == extension.DiagIndex &&
          GetWord(RDCH_EV_PROTOCOL) == RDCH_PROTOCOL_USB_TOUCH &&
          GetWord(RDCH_EV_ROUTE) == RDCH_ROUTE_USB && GetWord(RDCH_EV_FW1) == RDCH_UNKNOWN);
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!g_Evidence.count);
}

static int TestDiag(const char *name)
{
    BOOLEAN boot_level = !strcmp(name, "boot-level-missing") || !strcmp(name, "boot-level-denied");
    BOOLEAN registry_level = !strcmp(name, "level-match") || !strcmp(name, "level-mismatch") ||
        !strcmp(name, "level-missing") || !strcmp(name, "level-unreadable") ||
        !strcmp(name, "level-out-of-range");
    BOOLEAN completion_read = !strcmp(name, "completion-present") ||
        !strcmp(name, "completion-missing") ||
        !strcmp(name, "completion-failed") ||
        !strcmp(name, "completion-passive");
    BOOLEAN completion_sync = !strcmp(name, "completion-start") ||
        !strcmp(name, "completion-sync-start") ||
        !strcmp(name, "completion-sync-stop") ||
        !strcmp(name, "completion-sync-recovery");
    BOOLEAN completion_power = !strcmp(name, "completion-power-direct") ||
        !strcmp(name, "completion-power-queued") ||
        !strcmp(name, "completion-power-repeat") ||
        !strcmp(name, "completion-power-stopped") ||
        !strcmp(name, "completion-power-stopping") ||
        !strcmp(name, "completion-power-start-owner") ||
        !strcmp(name, "completion-power-stop-owner");
    BOOLEAN completion_feature = !strcmp(name, "completion-native-feature");

    if (!strcmp(name, "snapshot-cal-start-17")) {
        WCHAR buffer[] = L"X";
        UNICODE_STRING path;

        RtlInitUnicodeString(&path, buffer);
        path.Length = 1;
        driver.DriverExtension = &driver_extension;
        CHECK(!NT_SUCCESS(DriverEntry(&driver, &path)));
        return 0;
    }

    if (!strcmp(name, "level") || !strcmp(name, "refusal-level")) debug_level = 0;
    if (!strcmp(name, "default")) debug_level = 3;
    if (registry_level) debug_level = 1;
    if (!strcmp(name, "boot-level-denied")) {
        debug_level = 2;
        debug_query_status = STATUS_ACCESS_DENIED;
    }
    if (completion_read || completion_sync || completion_power || completion_feature) {
        completion_available = (BOOLEAN)(strcmp(name, "completion-missing") != 0);
    }
    /* Keep the stubs linked when building against the S1 driver. */
    (void)OpenDeviceKey;
    (void)SetValue;
    (void)QueryBinding;
    if (!strcmp(name, "snapshot-refusals")) ticks = 100;
    if (!strncmp(name, "snapshot-cal-capture-", 21)) {
        calibration_start_case = CAL_START_NONE;
        if (atoi(name + 21) == 3) binding_case = BIND_NO_LANGUAGE;
        if (atoi(name + 21) == 26) binding_case = 2;
#ifdef RDCTOUCH_NT_CONTROL
        if (atoi(name + 21) == 24) {
            test_shared.NtMajorVersion = 6;
            test_shared.NtMinorVersion = 1;
            test_shared.ActiveConsoleId = request_session = 7;
            missing_session_export = TRUE;
        }
#endif
#ifndef RDCTOUCH_NT_CONTROL
        {
            unsigned test = (unsigned)atoi(name + 21);
            if (test == 16 || test == 17 || (test >= 29 && test <= 34)) {
                hosted_cal_start = TRUE;
                hosted_terminal_suite = test == 17;
                if (test >= 29) InitIdentityPath(test);
            }
            if (test == 35 || test == 40 || test == 41) calibration_start_case = CAL_START_95_ABSENT;
            if (test == 38) calibration_start_case = CAL_START_95_CANONICAL;
            if (test == 39) calibration_start_case = CAL_START_95_TWIN;
        }
#endif
    }
    if (!strncmp(name, "snapshot-cal-start-", 19)) {
        calibration_start_case = atoi(name + 19);
        hosted_cal_start = calibration_start_case == CAL_START_HOSTED_NT;
    }
    if (!strncmp(name, "snapshot-binding", 16))
        binding_case = name[16] ? atoi(name + 17) : 1;
#ifndef RDCTOUCH_NT_CONTROL
    if (BindingHost95()) {
        hosted_95 = TRUE;
        InitDriverPath(HOST95_CLASSES_WIDE L"Touch\\0000");
    } else if (BindingHostNt()) InitDriverPath(hosted_cal_path);
    else if (binding_case || calibration_start_case) InitDriverPath(L"System\\Services\\RDCTOUCH");
    else
#endif
        if (BindingHostNt()) InitDriverPath(w4_path);
        else InitDriver();
#ifndef RDCTOUCH_NT_CONTROL
    if (calibration_start_case == CAL_START_NONE && !binding_case && !hosted_95)
        CHECK(!g_HostUnknown && g_CalibrationRoot);
#endif
    AddTestDevice(&fdo, &hid, &extension);
    if (boot_level) {
        CHECK(debug_queries == 1);
        CHECK(debug_query_result == (!strcmp(name, "boot-level-denied") ?
              STATUS_ACCESS_DENIED : STATUS_OBJECT_NAME_NOT_FOUND));
        ReadLog(RDCH_LG_SIZE);
        CHECK(GetWord(RDCH_LG_LEVEL) == 1 && GetWord(RDCH_LG_LEVEL_READ) == 0xFFFFFFFFUL);
    }
    else if (!strcmp(name, "urb-cancel-read") ||
             !strcmp(name, "urb-cancel-sync") ||
             !strcmp(name, "urb-canceling-read") ||
             !strcmp(name, "urb-canceling-sync") ||
             !strcmp(name, "urb-cancel-modern-read") ||
             !strcmp(name, "urb-cancel-modern-sync")) DiagLegacyCancel(name);
    else if (!strcmp(name, "start-request-gone-1") ||
             !strcmp(name, "start-request-gone-2") ||
             !strcmp(name, "start-request-gone-3") ||
             !strcmp(name, "start-request-gone-4") ||
             !strcmp(name, "start-request-gone-5") ||
             !strcmp(name, "start-request-gone-6") ||
             !strcmp(name, "start-request-gone-7") ||
             !strcmp(name, "start-request-gone-8") ||
             !strcmp(name, "start-request-gone-9") ||
             !strcmp(name, "start-request-retry-7") ||
             !strcmp(name, "start-request-stall-7") ||
             !strcmp(name, "start-request-stall-8") ||
             !strcmp(name, "start-request-stall-9") ||
             !strcmp(name, "start-request-recovery-gone-1") ||
             !strcmp(name, "start-request-recovery-gone-2") ||
             !strcmp(name, "start-request-recovery-gone-3") ||
             !strcmp(name, "start-request-recovery-gone-retry-2") ||
             !strcmp(name, "start-request-recovery-stall-2") ||
             !strcmp(name, "start-request-recovery-stall-3")) DiagStartRequest(name);
    else if (!strcmp(name, "translated-mouse-handoff")) DiagTranslatedMouseHandoff();
    else if (!strcmp(name, "translated-stationary-mouse")) DiagTranslatedStationaryMouse();
    else if (!strcmp(name, "native-pen-release-overflow")) DiagNativePenReleaseOverflow();
    else if (!strcmp(name, "translated-idle-pen-drag")) DiagTranslatedIdlePen(FALSE);
    else if (!strcmp(name, "translated-idle-pen-hold")) DiagTranslatedIdlePen(TRUE);
    else if (!strcmp(name, "translated-hover-pen-drag")) DiagTranslatedPenPriority(FALSE, FALSE);
    else if (!strcmp(name, "translated-hover-pen-hold")) DiagTranslatedPenPriority(TRUE, FALSE);
    else if (!strcmp(name, "translated-pen-leaves-range")) DiagTranslatedPenPriority(FALSE, TRUE);
    else if (!strcmp(name, "translated-pen-tip-exit")) DiagTranslatedPenTipExit();
    else if (!strcmp(name, "translated-pen-held-gaps")) DiagTranslatedPenHeldGaps();
    else if (!strcmp(name, "translated-pen-hover-gap")) DiagTranslatedPenHoverGap();
    else if (!strcmp(name, "translated-penhold-silence")) DiagTranslatedPenHoldSilence(FALSE);
    else if (!strcmp(name, "translated-penhold-vanish")) DiagTranslatedPenHoldSilence(TRUE);
    else if (!strcmp(name, "translated-pen-held-removal")) DiagTranslatedPenHeldRemoval();
    else if (!strcmp(name, "translated-pen-timeout-input")) DiagTranslatedPenTimeout(FALSE);
    else if (!strcmp(name, "translated-pen-timeout-tick")) DiagTranslatedPenTimeout(TRUE);
    else if (!strcmp(name, "translated-hybrid-pen-timeout")) DiagTranslatedHybridPenTimeout();
    else if (!strcmp(name, "translated-pen-timeout-hover")) DiagTranslatedPenTimeoutHover();
    else if (!strcmp(name, "translated-pen-silent-tip")) DiagTranslatedPenSilence(PEN_SILENT_TIP);
    else if (!strcmp(name, "translated-pen-silent-hover")) DiagTranslatedPenSilence(PEN_SILENT_HOVER);
    else if (!strcmp(name, "translated-pen-new-episode")) DiagTranslatedPenSilence(PEN_NEW_EPISODE);
    else if (!strcmp(name, "translated-pen-hover-after-tip")) DiagTranslatedPenSilence(PEN_HOVER_AFTER_TIP);
    else if (!strcmp(name, "native-calibration-stall")) DiagNativeLegacyCalibration();
    else if (!strcmp(name, "native-pen-hover-disabled")) DiagNativePenSuppression(0);
    else if (!strcmp(name, "native-pen-hover-calib")) DiagNativeLegacyCalibration();
    else if (!strcmp(name, "native-pen-tip-release")) DiagNativePenSuppression(PEN_TIP);
    else if (!strcmp(name, "native-pen-barrel-release")) DiagNativePenSuppression(PEN_TIP | PEN_BARREL);
    else if (!strcmp(name, "native-pen-eraser-release")) DiagNativePenSuppression(PEN_ERASER);
    else if (!strcmp(name, "native-descriptor-entries")) DiagNativeDescriptorEntries();
    else if (!strcmp(name, "native-frame-overflow")) DiagNativeFrameOverflow();
    else if (!strcmp(name, "native-suppressed-continuation")) DiagNativeSuppressedContinuation();
    else if (!strcmp(name, "native-pending-down")) DiagNativePendingDown();
    else if (!strcmp(name, "native-random")) DiagNativeRandom();
    else if (!strcmp(name, "native-random-pending")) DiagNativeRandomPending();
    else if (!strcmp(name, "remove-affinity")) DiagRemoveAffinity();
    else if (!strcmp(name, "power-lift-fail")) DiagPowerLift(TRUE);
    else if (!strcmp(name, "power-lift-ok")) DiagPowerLift(FALSE);
    else if (!strcmp(name, "unlist-remove")) DiagUnlist(FALSE);
    else if (!strcmp(name, "unlist-surprise")) DiagUnlist(TRUE);
    else if (!strcmp(name, "native-interleaved") || !strcmp(name, "native-keyboard") ||
             !strcmp(name, "native-keyboard-queued") || !strcmp(name, "native-both-down") ||
             !strcmp(name, "native-idle-pen"))
        DiagNativeCollections(name);
    else if (!strcmp(name, "native-delivered-frame")) DiagNativeDeliveredFrame();
    else if (!strcmp(name, "native-full-frame")) DiagNativeFullFrame();
    else if (!strcmp(name, "native-overflow-disabled") ||
             !strcmp(name, "native-overflow-hybrid") ||
             !strcmp(name, "native-overflow-enabled")) DiagNativeOverflow(name);
    else if (!strcmp(name, "native-queued-disable") ||
             !strcmp(name, "native-queued-calibrate") ||
             !strcmp(name, "native-queued-release")) DiagNativeQueuedSuppression(name);
    else if (!strcmp(name, "native-disable") ||
             !strcmp(name, "native-calibrate") ||
             !strcmp(name, "native-idle") ||
             !strcmp(name, "native-hybrid")) DiagNativeSuppression(name);
    else if (!strcmp(name, "refusal-level")) DiagRefusalLevel();
    else if (!strcmp(name, "power-contact-ok")) DiagPowerContact(FALSE);
    else if (!strcmp(name, "power-contact-fail")) DiagPowerContact(TRUE);
    else if (!strcmp(name, "closed-retry")) DiagClosedRetry();
    else if (!strcmp(name, "reload-halt-control")) DiagReloadHalt(FALSE);
    else if (!strcmp(name, "reload-halt-feature")) DiagReloadHalt(TRUE);
    else if (!strcmp(name, "setting-halt")) DiagSettingHalt();
    else if (!strcmp(name, "setting-restart")) DiagSettingRestart();
    else if (!strcmp(name, "setting-retry-open") ||
             !strcmp(name, "setting-retry-query") ||
             !strcmp(name, "setting-retry-write")) DiagSettingRetry(name);
    else if (!strcmp(name, "setting-fallback")) DiagSettingFallback();
    else if (!strcmp(name, "codes")) DiagCodes();
    else if (!strcmp(name, "snapshot-refusals")) DiagSnapshotRefusals();
    else if (!strcmp(name, "snapshot-cut")) DiagSnapshotCut();
    else if (!strcmp(name, "snapshot-rundown")) DiagSnapshotRundown();
    else if (!strcmp(name, "snapshot-read-failures")) DiagSnapshotReadFailures();
    else if (!strcmp(name, "snapshot-clear-empty")) DiagSnapshotClearEmpty();
    else if (!strcmp(name, "snapshot-owner")) DiagSnapshotOwner();
    else if (!strcmp(name, "snapshot-owner-two-devices")) DiagSnapshotOwnerTwoDevices();
    else if (!strcmp(name, "snapshot-digitizer-pen") || !strcmp(name, "snapshot-excluded-id") ||
             !strcmp(name, "snapshot-epoch")) DiagSnapshotCapture(name);
    else if (!strncmp(name, "snapshot-cal-capture-", 21)) {
#ifdef RDCTOUCH_NT_CONTROL
        if (atoi(name + 21) == 24) DiagConcurrentCaptureRetry();
        else
#else
        if (atoi(name + 21) >= 29) DiagIdentityPath((unsigned)atoi(name + 21));
        else
#endif
        DiagCapture((unsigned)atoi(name + 21));
    }
    else if (calibration_start_case) DiagStartCalibration();
    else if (!strncmp(name, "snapshot-", 9)) DiagSnapshotReview(name);
    else if (!strcmp(name, "version-short")) DiagVersion(FALSE);
    else if (!strcmp(name, "version-full")) DiagVersion(TRUE);
    else if (!strcmp(name, "level")) DiagLevel();
    else if (!strcmp(name, "read-set-level")) DiagReadAccess(FALSE);
    else if (!strcmp(name, "read-command")) DiagReadAccess(TRUE);
    else if (!strcmp(name, "admin-write")) DiagWriteAccess(&admin_token);
    else if (!strcmp(name, "system-write")) DiagWriteAccess(&system_token);
    else if (registry_level)
        DiagRegistryLevel(name);
    else if (!strcmp(name, "default")) DiagDefault();
    else if (!strcmp(name, "wrap")) DiagWrap();
    else if (!strcmp(name, "privacy")) DiagPrivacy();
    else if (!strcmp(name, "bad-config")) DiagRefusal(RDCH_REASON_OTHER);
    else if (!strcmp(name, "bad-mode")) DiagRefusal(RDCH_REASON_DEVICE_MODE);
    else if (!strcmp(name, "clean-start")) DiagRefusal(0);
    else if (!strcmp(name, "devices")) DiagDevices();
    else if (!strcmp(name, "reader")) DiagReader();
    else if (!strcmp(name, "unplug-urb")) DiagUnplug(STATUS_SUCCESS, USBD_STATUS_DEVICE_GONE);
    else if (!strcmp(name, "unplug-disconnected"))
        DiagUnplug(STATUS_DEVICE_NOT_CONNECTED, USBD_STATUS_SUCCESS);
    else if (!strcmp(name, "unplug-no-device"))
        DiagUnplug(STATUS_NO_SUCH_DEVICE, USBD_STATUS_SUCCESS);
    else if (!strcmp(name, "unplug-delete")) DiagUnplug(STATUS_DELETE_PENDING, USBD_STATUS_SUCCESS);
    else if (!strcmp(name, "unplug-cancelled")) DiagUnplug(STATUS_SUCCESS, USBD_STATUS_CANCELED);
    else if (!strcmp(name, "cancel-retry")) DiagCancelRetry(USBD_STATUS_SUCCESS);
    else if (!strcmp(name, "cancel-stall-foreign")) DiagCancelRetry(USBD_STATUS_STALL_PID);
    else if (!strcmp(name, "cancel-power")) DiagCancelPower();
    else if (!strcmp(name, "cancel-stop")) DiagCancelStop();
    else if (!strcmp(name, "d3-read-allocation")) DiagD3ReadAllocation(FALSE);
    else if (!strcmp(name, "d3-read-allocation-reopen")) DiagD3ReadAllocation(TRUE);
    else if (!strcmp(name, "d3-read-cancel") ||
             !strcmp(name, "d3-read-stall") ||
             !strcmp(name, "d3-read-success")) DiagCompletionDuringD3(name);
    else if (!strcmp(name, "gesture-timer")) DiagGestureTimer();
    else if (!strcmp(name, "reader-halt-d0") || !strcmp(name, "reader-halt-features")) {
        check_halt_features = !strcmp(name, "reader-halt-features");
        DiagReaderHaltD0();
    }
    else if (!strcmp(name, "reader-halt-release")) DiagReaderHaltRelease();
    else if (!strcmp(name, "stop-power-fail")) DiagStopPower(TRUE);
    else if (!strcmp(name, "stop-power-ok")) DiagStopPower(FALSE);
    else if (!strcmp(name, "stop-gone")) DiagStopGone();
    else if (!strcmp(name, "closed-stall")) DiagClosedStall(FALSE, FALSE);
    else if (!strcmp(name, "closed-stall-late")) DiagClosedStall(FALSE, TRUE);
    else if (!strcmp(name, "closed-stall-cancel")) DiagClosedStall(TRUE, FALSE);
    else if (!strcmp(name, "closed-stall-d0")) DiagD0Stall();
    else if (!strcmp(name, "retry-deadline-d3")) DiagRetryDeadline(FALSE);
    else if (!strcmp(name, "retry-deadline-d0")) DiagRetryDeadline(TRUE);
    else if (!strcmp(name, "gate-fifo-stop")) DiagGateFifo(IRP_MN_STOP_DEVICE);
    else if (!strcmp(name, "gate-fifo-start")) DiagGateFifo(IRP_MN_START_DEVICE);
    else if (!strcmp(name, "gate-fifo-remove")) DiagGateFifo(IRP_MN_REMOVE_DEVICE);
    else if (!strcmp(name, "release-collections") ||
             !strcmp(name, "release-overflow") ||
             !strcmp(name, "release-overflow-twice")) DiagCollectionReleases(name);
    else if (!strcmp(name, "repeated-start")) DiagRepeatedStart();
    else if (!strcmp(name, "first-start-fails")) DiagFirstStartFails();
    else if (!strcmp(name, "sync-delay")) DiagSyncDelay();
    else if (!strcmp(name, "select-delay")) DiagSelectDelay();
    else if (!strcmp(name, "sync-storage")) DiagSyncStorage(FALSE);
    else if (!strcmp(name, "sync-descriptor-buffer")) DiagSyncStorage(TRUE);
    else if (!strcmp(name, "sync-length")) DiagSyncLength();
    else if (strlen(name) == 13 && !memcmp(name, "start-alloc-", 12) &&
             name[12] >= '1' && name[12] <= '9') DiagStartAlloc(name[12] - '0', FALSE);
    else if (!strcmp(name, "start-alloc-retry")) DiagStartAlloc(7, TRUE);
    else if (!strcmp(name, "power-pending")) DiagPowerPending();
    else if (!strcmp(name, "control-replug")) DiagControlReplug();
    else if (!strcmp(name, "reload-order")) DiagReloadOrder();
    else if (!strcmp(name, "stop-recovery-stop-wait") ||
             !strcmp(name, "stop-recovery-surprise-wait") ||
             !strcmp(name, "stop-recovery-stop-between") ||
             !strcmp(name, "stop-recovery-surprise-between"))
        DiagStopRecovery(strstr(name, "surprise") != NULL, strstr(name, "wait") != NULL);
    else if (!strcmp(name, "delayed-post")) DiagDelayedPost(FALSE);
    else if (!strcmp(name, "allocation-competitor")) DiagFailedAllocation();
    else if (!strcmp(name, "recovery-owes-delay")) DiagRecoveryOwesDelay();
    else if (!strcmp(name, "delayed-post-cancel")) DiagDelayedPost(TRUE);
    else if (completion_sync)
        DiagSyncRegistration(name);
    else if (completion_power) DiagPowerRegistration(name);
    else if (completion_feature) DiagNativeFeatureRegistration();
    else if (completion_read) DiagCompletion(name);
    else if (!strcmp(name, "d3-claimed-success")) DiagClaimedSuccess();
    else if (!strcmp(name, "recovery-gone-reset-nt") ||
             !strcmp(name, "recovery-gone-reset-usb") ||
             !strcmp(name, "recovery-gone-mode-nt") ||
             !strcmp(name, "recovery-gone-mode-usb")) DiagRecoveryGone(name);
    else if (!strcmp(name, "sync-gone-string")) DiagSyncGone(FALSE);
    else if (!strcmp(name, "sync-gone-output")) DiagSyncGone(TRUE);
    else if (!strcmp(name, "halt-gone-before-refusal")) DiagHaltStringGone(FALSE);
    else if (!strcmp(name, "halt-gone-during-refusal")) DiagHaltStringGone(TRUE);
    else if (!strcmp(name, "reload-gone")) DiagReloadGone();
    else if (!strcmp(name, "start-gone")) DiagStartGone();
    else if (!strcmp(name, "found")) DiagFound();
    else if (!strcmp(name, "mixed-last-cancel") ||
             !strcmp(name, "mixed-last-stall") ||
             !strcmp(name, "mixed-all-cancel")) DiagMixedFailures(name);
    else if (!strcmp(name, "reset-d3-fail")) DiagRecoveryFailure(FALSE);
    else if (!strcmp(name, "program-d3-fallback")) DiagRecoveryFailure(TRUE);
    else if (!strcmp(name, "reload-open-fail")) DiagReloadUnreadable(NULL, 0);
    else if (!strcmp(name, "reload-query-fail")) DiagReloadUnreadable(L"TouchEnable", 0);
    else if (!strcmp(name, "reload-query-first")) DiagReloadUnreadable(L"TouchHoldTime", 3);
    else if (!strcmp(name, "reload-query-middle")) DiagReloadUnreadable(L"TouchHold", 2);
    else if (!strcmp(name, "reset-d3-retry")) DiagResetD3Retry(FALSE);
    else if (!strcmp(name, "reset-d3-resume")) DiagResetD3Retry(TRUE);
    else if (!strcmp(name, "halt-log-restart")) DiagHaltLog(TRUE);
    else if (!strcmp(name, "halt-log-same-start")) DiagHaltLog(FALSE);
    else if (!strcmp(name, "refusal-after-clear")) DiagRefusalAfterClear();
    else if (!strcmp(name, "list-replug")) DiagListReplug();
    else if (!strcmp(name, "level-replug")) DiagLevelReplug();
    else if (!strcmp(name, "stop-after-recovery")) DiagStopAfterRecovery();
    else if (!strcmp(name, "pnp-stop")) DiagPnpStatus(IRP_MN_STOP_DEVICE);
    else if (!strcmp(name, "pnp-surprise")) DiagPnpStatus(IRP_MN_SURPRISE_REMOVAL);
    else if (!strcmp(name, "pnp-remove")) DiagPnpStatus(IRP_MN_REMOVE_DEVICE);
    else if (!strcmp(name, "setting-start") ||
             !strcmp(name, "setting-reload") ||
             !strcmp(name, "setting-recovery")) DiagSetting(name);
    else if (!strcmp(name, "refusal-attempts")) DiagRefusalAttempts();
    else if (!strcmp(name, "refusal-seed")) DiagRefusalSeed();
    else if (!strcmp(name, "power-d0-d3-fail") ||
             !strcmp(name, "power-d0-running") ||
             !strcmp(name, "power-d0-d3-ok") ||
             !strcmp(name, "power-halt-d3-fail") ||
             !strcmp(name, "power-halt-d3-ok") ||
             !strcmp(name, "power-during-recovery") ||
             !strcmp(name, "power-d3-d0") ||
             !strcmp(name, "power-d3-d3") ||
             !strcmp(name, "power-below-d0") ||
             !strcmp(name, "power-stop-before-null") ||
             !strcmp(name, "power-stop-during-null") ||
             !strcmp(name, "power-after-stop") ||
             !strcmp(name, "power-below-stop") ||
             !strcmp(name, "power-below-start") ||
             !strcmp(name, "power-below-remove") ||
             !strcmp(name, "power-during-start-ok") ||
             !strcmp(name, "power-during-start-fail") ||
             !strcmp(name, "power-surprise-queued") ||
             !strcmp(name, "power-after-remove")) DiagPowerOrder(name + 6);
    else if (!strcmp(name, "halt-evidence-cancel")) DiagHaltEvidence(FALSE);
    else if (!strcmp(name, "halt-evidence-gone")) DiagHaltEvidence(TRUE);
    else if (!strcmp(name, "refusal-clear-retry")) DiagRefusalClearRetry();
    else if (!strcmp(name, "refusal-replug")) DiagRefusalReplug();
    else if (!strcmp(name, "thread-failure")) DiagThreadFailure(STATUS_UNSUCCESSFUL);
    else if (!strcmp(name, "thread-no-memory")) DiagThreadFailure(STATUS_NO_MEMORY);
    else if (!strcmp(name, "thread-no-resources")) DiagThreadFailure(STATUS_INSUFFICIENT_RESOURCES);
    else if (!strcmp(name, "refusal-gate")) {
        check_refusal_gate = TRUE;
        DiagRefusal(RDCH_REASON_OTHER);
        CHECK(refusal_gate && refusal_gate->Header.SignalState);
    } else if (!strcmp(name, "refusal-buffer")) {
        check_refusal_buffer = TRUE;
        DiagRefusal(RDCH_REASON_OTHER);
    } else return 1;
    printf("RESULT trdcdiag %s PASS\n", name);
    return 0;
}
