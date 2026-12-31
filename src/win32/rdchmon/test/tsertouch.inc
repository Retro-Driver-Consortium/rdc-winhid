/* SPDX-License-Identifier: GPL-2.0-or-later */
static HANDLE fixture_port = (HANDLE)11, fixture_claim = (HANDLE)12;
static DWORD open_error, read_error;
static unsigned opens, closes, restores, comm_read, set_timeouts, claim_releases;
static int setup_fail;
static BYTE packet[10];
static DWORD packet_size;
static BYTE *pending_bytes;
static int queue_read, read_ready, cancelled;
static DWORD look_stall;                /* behind the look at the driver's queue */
static INPUT input_events[128];
static unsigned input_count;

static DWORD fixture_lock(const char *name, HANDLE *claim)
{
    assert(!strcmp(name, "Global\\RdcHidSerialCOM7"));
    *claim = fixture_claim;
    return ERROR_SUCCESS;
}

static HANDLE fixture_open(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa,
                           DWORD creation, DWORD flags, HANDLE template)
{
    assert(!strcmp(name, "\\\\.\\COM7"));
    assert(access == (GENERIC_READ | GENERIC_WRITE) && share == 0);
    assert(!sa && creation == OPEN_EXISTING && flags == FILE_FLAG_OVERLAPPED && !template);
    ++opens;
    SetLastError(open_error);
    return open_error ? INVALID_HANDLE_VALUE : fixture_port;
}

static BOOL fixture_close(HANDLE handle)
{
    if (handle == fixture_port) ++closes;
    else if (handle != fixture_claim) return CloseHandle(handle);
    return TRUE;
}

static BOOL fixture_release(HANDLE handle)
{
    assert(handle == fixture_claim);
    ++claim_releases;
    return TRUE;
}

static BOOL fixture_get_dcb(HANDLE handle, DCB *dcb)
{
    assert(handle == fixture_port && dcb->DCBlength == sizeof *dcb);
    dcb->BaudRate = 1200;
    return TRUE;
}

static BOOL fixture_get_timeouts(HANDLE handle, COMMTIMEOUTS *timeouts)
{
    assert(handle == fixture_port);
    timeouts->ReadIntervalTimeout = 25;
    return TRUE;
}

static BOOL fixture_dcb(HANDLE handle, DCB *dcb)
{
    assert(handle == fixture_port);
    if (dcb->BaudRate == 1200) ++restores;
    else {
        assert(dcb->BaudRate == 9600 && dcb->ByteSize == 8 && dcb->fBinary &&
               dcb->Parity == NOPARITY && dcb->StopBits == ONESTOPBIT &&
               dcb->fDtrControl == DTR_CONTROL_ENABLE && dcb->fRtsControl == RTS_CONTROL_ENABLE);
    }
    return TRUE;
}

static BOOL fixture_timeouts(HANDLE handle, COMMTIMEOUTS *timeouts)
{
    assert(handle == fixture_port);
    if (timeouts->ReadIntervalTimeout == 25) return TRUE;
    ++set_timeouts;
    assert(timeouts->ReadIntervalTimeout == MAXDWORD && !timeouts->ReadTotalTimeoutConstant &&
           !timeouts->ReadTotalTimeoutMultiplier);
    SetLastError(ERROR_INVALID_PARAMETER);
    return !setup_fail;
}

static BOOL fixture_purge(HANDLE handle, DWORD flags)
{
    assert(handle == fixture_port && flags == PURGE_RXCLEAR);
    return TRUE;
}

static BOOL fixture_errors(HANDLE handle, DWORD *errors, COMSTAT *stats)
{
    assert(handle == fixture_port && stats);
    *errors = 0;
    stats->cbInQue = pending_bytes ? 0 : packet_size;
    clock_ahead += look_stall;
    look_stall = 0;
    return TRUE;
}

static BOOL fixture_reset(HANDLE event)
{
    assert(event == (HANDLE)13);
    return TRUE;
}

static BOOL fixture_read(HANDLE handle, void *bytes, DWORD size, DWORD *n, OVERLAPPED *ov)
{
    assert(handle == fixture_port && ov->hEvent == (HANDLE)13 && size >= packet_size);
    ++comm_read;
    if (read_error) {
        SetLastError(read_error);
        return FALSE;
    }
    if (queue_read) {
        assert(!pending_bytes);
        pending_bytes = bytes;
        CopyMemory(bytes, packet, packet_size);
        SetLastError(ERROR_IO_PENDING);
        return FALSE;
    }
    CopyMemory(bytes, packet, packet_size);
    *n = packet_size;
    packet_size = 0;
    return TRUE;
}

static BOOL fixture_result(HANDLE handle, OVERLAPPED *ov, DWORD *n, BOOL wait)
{
    assert(handle == fixture_port && ov->hEvent == (HANDLE)13 && pending_bytes && (!wait || cancelled));
    if (cancelled) {
        /* what the driver had put into the buffer by then */
        cancelled = 0;
        ov->InternalHigh = packet_size;
        packet_size = 0;
        pending_bytes = NULL;
        SetLastError(ERROR_OPERATION_ABORTED);
        return FALSE;
    }
    if (!read_ready) {
        SetLastError(ERROR_IO_INCOMPLETE);
        return FALSE;
    }
    *n = packet_size;
    packet_size = 0;
    pending_bytes = NULL;
    return TRUE;
}

static BOOL WINAPI fixture_cancel(HANDLE handle)
{
    assert(handle == fixture_port && pending_bytes);
    cancelled = 1;
    return TRUE;
}

#define GetOverlappedResult fixture_result
#define CreateFileA fixture_open
#define CloseHandle fixture_close
#define ReleaseMutex fixture_release
#define GetCommState fixture_get_dcb
#define GetCommTimeouts fixture_get_timeouts
#define SetCommState fixture_dcb
#define SetCommTimeouts fixture_timeouts
#define PurgeComm fixture_purge
#define ClearCommError fixture_errors
#define ResetEvent fixture_reset
#define ReadFile fixture_read
#include "sertouch-under-test.inc"
#undef CreateFileA
#undef CloseHandle
#undef ReleaseMutex
#undef GetCommState
#undef GetCommTimeouts
#undef SetCommState
#undef SetCommTimeouts
#undef PurgeComm
#undef ClearCommError
#undef ResetEvent
#undef ReadFile
#undef GetOverlappedResult

static UINT WINAPI fixture_input(UINT count, LPINPUT inputs, int size)
{
    assert(count == 1 && size == sizeof *inputs && input_count < 128);
    input_events[input_count++] = *inputs;
    return count;
}

static int WINAPI fixture_metrics(int metric)
{
    switch (metric) {
    case SM_XVIRTUALSCREEN: return -1000;
    case SM_CXVIRTUALSCREEN: return 2000;
    case SM_CXSCREEN:
    case SM_CYSCREEN:
    case SM_CYVIRTUALSCREEN: return 1000;
    default: return 0;
    }
}

static enum port_result fixture_connect(struct serial_port *p, unsigned number, rdch_u32 rate)
{
    return ser_touch_open(p, number, rate, fixture_lock);
}

static void elo(unsigned x, int down, rdch_u32 now)
{
    unsigned i;
    BYTE sum = 0xaa;
    packet[0] = 'U';
    packet[1] = 'T';
    packet[2] = down ? 1 : 4;
    packet[3] = (BYTE)x;
    packet[4] = (BYTE)(x >> 8);
    packet[5] = 0;
    packet[6] = 8;
    packet[7] = 128;
    packet[8] = 0;
    for (i = 0; i < 9; ++i) sum += packet[i];
    packet[9] = sum;
    packet_size = sizeof packet;
    read_current(now, epoch);
    tw_engine_tick(&delivery, now);
}

static void elo4(unsigned x, unsigned y, rdch_u32 now)
{
    packet[0] = (BYTE)(0xC0 | ((x >> 6) & 0x3F));
    packet[1] = (BYTE)(0x80 | (x & 0x3F));
    packet[2] = (BYTE)(0x40 | ((y >> 6) & 0x3F));
    packet[3] = (BYTE)(y & 0x3F);
    packet_size = 4;
    read_current(now, epoch);
    tw_engine_tick(&delivery, now);
}

static void feed(const void *bytes, unsigned n, rdch_u32 now)
{
    CopyMemory(packet, bytes, n);
    packet_size = n;
    read_current(now, epoch);
}

static void mtouch(int down, rdch_u32 now)
{
    BYTE bytes[5] = {0x80, 0x10, 0x20, 0x10, 0x20};
    if (down) bytes[0] = 0xC0;
    feed(bytes, sizeof bytes, now);
}

static void junk(unsigned n, rdch_u32 now)
{
    static const BYTE bytes[10] = {0x11, 0x13, 0x17, 0x19, 0x1D, 0x11, 0x13, 0x17, 0x19, 0x1D};
    unsigned step;
    for (; n; n -= step, now += 10) {
        step = n > sizeof bytes ? sizeof bytes : n;
        feed(bytes, step, now);
    }
}

/* the client's stream check Start, as the pipe takes it */
static void start_check(const void *owner)
{
    struct rdch_pipe_request r;
    rdch_u8 in[28], out[32];
    unsigned written = 0;

    mon_zero(in, sizeof in);
    rdch_put16(in, 1);
    rdch_put16(in + 2, 4);
    rdch_put32(in + 4, 1);
    rdch_put32(in + 8, generation);
    rdch_put16(in + 12, RDCH_ST_KIND_SCREEN);
    rdch_put16(in + 14, 1);
    r.operation = RDCHCTL_CAL_STREAM;
    r.length = sizeof in;
    r.capacity = sizeof out;
    assert(mon_serial_call(&r, owner, epoch, 1, 1, in, out, &written) == RDCH_CAP_OK);
    assert(written == sizeof out && !rdch_get16(out + 20) && rdch_get32(out + 16) == check.id);
    assert(mon_stream_running(&check));
}

static int moved_to(long low, long high)
{
    unsigned i, moves = 0;
    for (i = 0; i < input_count; ++i)
        if (input_events[i].mi.dwFlags & MOUSEEVENTF_MOVE) {
            if (input_events[i].mi.dx < low || input_events[i].mi.dx > high) return 0;
            ++moves;
        }
    return moves != 0;
}

/* SerialTouch without a controller (record 0013, 5.4 and 7.4) */
/* The one row, or 0 for a withheld answer. */
static int live_row(struct rdch_live_row *row, int allowed_now)
{
    static rdch_u8 bytes[RDCH_LV_HEADER_SIZE + RDCH_LV_ENTRY_SIZE];
    struct rdch_pipe_request r;
    struct rdch_live_head head;
    struct rdch_live_arm was = rdch_live;
    unsigned n = 0;

    r.operation = RDCHCTL_LIVE;
    r.length = 0;
    r.capacity = RDCH_LV_HEADER_SIZE - 1;
    assert(mon_serial_call(&r, NULL, epoch, allowed_now, 0, NULL, bytes, &n) == RDCH_CAP_SHORT && !n);
    assert(!memcmp(&was, &rdch_live, sizeof was));
    r.capacity = sizeof bytes;
    assert(r.capacity <= RDCH_SERIAL_MESSAGE - RDCH_SERIAL_REPLY);
    assert(mon_serial_call(&r, NULL, epoch, allowed_now, 0, NULL, bytes, &n) == RDCH_CAP_OK);
    assert(rdch_live_head(&head, bytes, n));
    if (head.flags & RDCH_LV_F_WITHHELD) return 0;
    assert(head.count == 1 && rdch_live_read(row, bytes, n, 0));
    assert(row->id == status.rows[0].id && row->generation == status.rows[0].generation &&
           row->kind == RDCH_LV_KIND_SCREEN);
    return 1;
}

/* Live data (record 0047), with the finger up and the route delivering. */
static void live_fixture(rdch_u32 now)
{
    struct rdch_live_row row;
    int need = need_notifications;
    static int owner;

    need_notifications = 0;
    armed_epoch = epoch;
    session_id = mon_pipe_console();
    assert(!rdch_live.on);
    elo(1000, 1, now);
    elo(1000, 0, now + 10);
    assert(!live_touch.screen_count.events);
    assert(!live_row(&row, 0) && !rdch_live.on);
    assert(live_row(&row, 1) && !(row.flags & RDCH_LV_S_DATA) && !row.contacts && row.max_contacts == 1);
    elo(1000, 1, now + 20);
    assert(touching && live_row(&row, 1) && row.contacts == 1 && row.touches == 1 && !row.lifts);
    assert((row.c[0].flags & RDCH_LV_C_TOUCH) && row.c[0].x == 16003 && row.c[0].screen_x == 8002);
    elo(1000, 0, now + 30);
    assert(live_row(&row, 1) && !row.contacts && row.touches == 1 && row.lifts == 1);
    tw_engine_tick(&delivery, now + 500);
    assert(live_row(&row, 1) && row.presses[0] == 1);
    /* a calibration has the screen */
    cap.lease.value = 9;
    cap.lease.owner = &owner;
    assert(live_row(&row, 1) && (row.flags & RDCH_LV_S_BUSY) && !row.touches);
    cap.lease.value = 0;
    cap.lease.owner = NULL;
    rdch_live.on = 0;
    need_notifications = need;
}

static void auto_fixture(DWORD start)
{
    const struct rdch_cal_point corners[] = {{4000,4000},{60000,4000},{4000,60000},{60000,60000}};
    const struct rdch_cal_point halved[] = {{2000,4000},{30000,4000},{2000,60000},{30000,60000}};
    struct rdch_cal_record record;
    rdch_u8 payload[RDCH_CAL_BYTES];
    rdch_u32 first;
    unsigned ignored, i;

    mon_zero(&record, sizeof record);
    record.protocol = TW_SER_ELO;
    record.verified = 9600;
    record.revision = 4;
    assert(rdch_cal_fit_affine(&record, corners, halved, 0, 0, &ignored) == RDCH_CAL_FIT_OK);
    assert(rdch_cal_encode(payload, sizeof payload, &record));
    assert(rdch_seal_encode(fake_fit, payload));
    fake_size = RDCH_SEAL_BYTES;
    fake_setting = "COM7";
    fake_binding = "SER_COM7_ELO";

    clear_route();
    reload(epoch);
    delivery_enabled = 1;
    assert(configured && automatic && !protocol && !binding[0] && !cap.has_record);
    assert(preferred == TW_SER_ELO);
    /* The three-packet path, as where two controllers have a stored fit. */
    preferred = 0;
    publish();
    assert(status.rows[0].fit_required && !status.rows[0].cal_valid);
    assert((status.rows[0].reason & RDCH_ST_R_SERIAL_STREAM_UNVERIFIED) &&
           !(status.rows[0].caps & (RDCH_ST_CAP_CAPTURE_READY | RDCH_ST_CAP_RESET)));
    /* it listens with no controller known and no fit */
    try_open(0, epoch, fixture_connect);
    assert(port == fixture_port && !temporary);
    publish();
    assert(status.rows[0].caps & RDCH_ST_CAP_CAPTURE_READY);

    first = generation;
    input_count = 0;
    junk(60, start);
    assert(!protocol && !binding[0] && generation == first);
    /* a gap between the packets of two taps does not start the detection again */
    elo(1000, 1, start + 1000);
    elo(1000, 0, start + 1400);
    assert(!protocol && !input_count);
    elo(1000, 1, start + 1800);
    assert(protocol == TW_SER_ELO && !strcmp(binding, "SER_COM7_ELO"));
    assert(generation == first && cap.installed.revision == 4 && verified());
    /* the touch in progress is not used */
    elo(1000, 1, start + 1810);
    assert(!touching && !input_count);
    elo(1000, 0, start + 1820);
    elo(1000, 1, start + 1830);
    assert(touching && moved_to(36000, 37500));
    elo(1000, 0, start + 1840);
    publish();
    assert(status.rows[0].cal_valid && !status.rows[0].reason);
    live_fixture(start + 1900);

    /* bad packets short of the limit, then a good one: still the same controller */
    junk(40, start + 3000);
    elo(1000, 0, start + 3100);
    junk(40, start + 3200);
    assert(protocol == TW_SER_ELO && generation == first);
    /* another controller on the port: what was held is let go, and the fit of
       the first is not its fit */
    tw_engine_tick(&delivery, start + 3400);
    /* (lifts first: the decoder's resynchronization after the junk) */
    for (i = 0; i < 4; ++i) elo(1000, 0, start + 3500 + i * 10);
    elo(1000, 1, start + 4000);
    elo(3000, 1, start + 4010);
    assert(sink.buttons == TW_BTN_LEFT);
    junk(60, start + 4020);
    assert(!protocol && !binding[0] && !cap.has_record && generation != first && !sink.buttons);
    for (i = 0; i < 3; ++i) mtouch(1, start + 5000 + i * 10);
    assert(protocol == TW_SER_MTOUCH && !strcmp(binding, "SER_COM7_MTOUCH"));
    assert(!cap.has_record && !verified() && port == fixture_port);
    input_count = 0;
    mtouch(0, start + 5100);
    mtouch(1, start + 5110);
    assert(!touching && !input_count);
    publish();
    assert(status.rows[0].caps & RDCH_ST_CAP_CAPTURE_READY);

    /* the stream check takes the listening port and ends with the detection */
    clear_route();
    fake_binding = NULL;
    reload(epoch);
    try_open(0, epoch, fixture_connect);
    need_notifications = 0;
    start_check(&record);
    /* what arrived before the port is opened anew is not the check's */
    for (i = 0; i < 3; ++i) elo(1000, 1, GetTickCount());
    assert(!protocol && mon_stream_running(&check));
    /* a read still outstanding is cancelled with the old handle */
    queue_read = 1;
    read_ready = 0;
    elo(1000, 1, GetTickCount());
    queue_read = 0;
    assert(pending);
    take_over_for_check();
    assert(!port && !pending && !pending_bytes);
    read_ready = 1;
    try_open(1, epoch, fixture_connect);
    assert(temporary && !protocol);
    elo(1000, 1, GetTickCount());
    elo(1000, 1, GetTickCount());
    assert(mon_stream_running(&check) && !binding[0]);
    elo(1000, 1, GetTickCount());
    assert(check.state == RDCH_STREAM_VERIFIED && protocol == TW_SER_ELO &&
           !strcmp(binding, "SER_COM7_ELO") && !check_base.size);
    /* a fit found meanwhile is not replaced by the check's record */
    cap.has_record = 1;
    cap.installed = record;
    assert(candidate(NULL, RDCH_CAP_VERIFY, &record, check.id, &record) == RDCH_CAP_REFUSED);
    /* The one controller with a stored fit: its first touching packet names
     * it and already moves the pointer through that fit. */
    clear_route();
    fake_binding = "SER_COM7_ELO";
    reload(epoch);
    delivery_enabled = 1;
    assert(preferred == TW_SER_ELO && !protocol && !binding[0]);
    try_open(0, epoch, fixture_connect);
    input_count = 0;
    elo(1000, 0, start + 7000);
    assert(!protocol && !input_count);
    elo(1000, 1, start + 7100);
    assert(!protocol && !input_count);
    elo(1000, 1, start + 7105);
    assert(protocol == TW_SER_ELO && !strcmp(binding, "SER_COM7_ELO") && verified());
    assert(touching && moved_to(36000, 37500));
    /* used once: the fit cached at the start is not installed again */
    assert(!preferred);
    elo(1000, 0, start + 7110);
    assert(!touching);

    clear_route();
    assert(!automatic && !preferred);
    fake_setting = NULL;
    fake_size = 0;
}

static void serial_fixture(void)
{
    struct serial_port test_port;
    struct ser_touch_retry expired;
    struct tw_out key;
    const struct rdch_cal_point corners[] = {{4000,4000},{60000,4000},{4000,60000},{60000,60000}};
    unsigned ignored, i, down = 0, up_count = 0;
    DWORD start = GetTickCount();

    mon_zero(&test_port, sizeof test_port);
    open_error = ERROR_SHARING_VIOLATION;
    assert(fixture_connect(&test_port, 7, 9600) == PORT_BUSY);
    assert(test_port.error == open_error && !test_port.handle && !closes && claim_releases == 1);
    open_error = 0;
    setup_fail = 1;
    assert(fixture_connect(&test_port, 7, 9600) == PORT_FAILED);
    assert(test_port.error == ERROR_INVALID_PARAMETER && closes == 1 && restores == 1);
    assert(set_timeouts == 1 && claim_releases == 2);
    setup_fail = 0;

    mon_zero(&expired, sizeof expired);
    ser_touch_failed(&expired, 0xfffffff0UL, 7, ERROR_FILE_NOT_FOUND);
    assert(expired.reason == 55 && expired.detail == 7 && expired.attempts == 1);
    assert(!ser_touch_due(&expired, 0xfffffff0UL + (DWORD)1999));
    assert(ser_touch_due(&expired, 0xfffffff0UL + (DWORD)2000));
    assert(!ser_touch_due(&expired, 0xfffffff0UL + (DWORD)60000));
    assert(!expired.flags && expired.waited == 60000 && expired.error == ERROR_FILE_NOT_FOUND);

    InitializeCriticalSection(&lock);
    EnterCriticalSection(&lock);
    configured = available = delivery_enabled = 1;
    session_blocked = 0;
    armed_epoch = epoch;
    session_id = mon_pipe_console();
    reading.hEvent = (HANDLE)13;
    index = 7;
    protocol = TW_SER_ELO;
    baud = 9600;
    cap.has_record = 1;
    cap.installed.protocol = protocol;
    cap.installed.verified = baud;
    cap.installed.revision = 1;
    assert(rdch_cal_fit_affine(&cap.installed, corners, corners, 0, 0, &ignored) == RDCH_CAL_FIT_OK);
    sink.send = fixture_input;
    sink.metrics = fixture_metrics;
    sink.scale = MulDiv;
    cancel_io = fixture_cancel;
    tw_config_default(&delivery_config);
    release_output();
    try_open(0, epoch, fixture_connect);
    assert(port == fixture_port);
    queue_read = 1;
    elo(1000, 0, start);
    queue_read = 0;
    /* The device may transfer bytes before either pending result. */
    assert(pending && pending_bytes && !memcmp(pending_bytes, packet, packet_size));
    read_current(start + 1, epoch);
    assert(pending && !memcmp(pending_bytes, packet, packet_size));
    read_ready = 1;
    read_current(start + 2, epoch);
    assert(!pending && last_frame == start + 2);
    elo(1000, 1, start + 10);
    elo(1000, 0, start + 60);
    tw_engine_tick(&delivery, start + 160);
    for (i = 0; i < input_count; ++i) {
        DWORD flags = input_events[i].mi.dwFlags;
        assert(input_events[i].type == INPUT_MOUSE);
        if (flags & MOUSEEVENTF_LEFTDOWN) ++down;
        if (flags & MOUSEEVENTF_LEFTUP) ++up_count;
        if (flags & MOUSEEVENTF_MOVE) {
            assert(flags & MOUSEEVENTF_VIRTUALDESK);
            assert(input_events[i].mi.dx > 40000 && input_events[i].mi.dx < 42000);
        }
    }
    assert(down == 1 && up_count == 1 && delivery.st.taps == 1);
    elo(1000, 1, start + 1000);
    elo(1500, 1, start + 1010);
    assert(delivery.st.drags == 1 && sink.buttons == TW_BTN_LEFT);

    read_error = ERROR_DEVICE_NOT_CONNECTED;
    read_current(start + 1020, epoch);
    assert(!port && !sink.buttons && closes == 2);
    assert(retry_port.reason == 55 && retry_port.error == read_error);
    assert(!ser_touch_due(&retry_port, start + 3019));
    assert(ser_touch_due(&retry_port, start + 3020));
    read_error = 0;
    try_open(0, epoch, fixture_connect);
    assert(port == fixture_port);
    elo(1000, 1, start + 3030);
    assert(!retry_port.reason);
    assert(!touching);
    elo(1000, 0, start + 3040);
    elo(1000, 1, start + 3050);
    assert(touching && comm_read == 9 && opens == 4);

    read_error = ERROR_DEVICE_NOT_CONNECTED;
    read_current(start + 3060, epoch);
    assert(!port);
    for (i = 2000; i < 60000; i += 2000) {
        assert(ser_touch_due(&retry_port, start + 3060 + i));
        try_open(0, epoch, fixture_connect);
        assert(port == fixture_port);
        read_current(start + 3060 + i, epoch);
        assert(!port);
    }
    assert(!ser_touch_due(&retry_port, start + 63060));
    read_error = 0;

    mon_zero(&key, sizeof key);
    input_count = 0;
    key.keys = TW_KEY_CTRL;
    key.key = TW_K_LEFT;
    emit(&sink, &key);
    mon_zero(&key, sizeof key);
    emit(&sink, &key);
    assert(input_count == 4 && input_events[0].type == INPUT_KEYBOARD);
    assert(input_events[0].ki.wScan == 0x1d && !input_events[0].ki.wVk);
    assert(input_events[1].ki.wScan == 0x4b);
    assert(input_events[1].ki.dwFlags == (KEYEVENTF_EXTENDEDKEY | KEYEVENTF_SCANCODE));
    assert(input_events[2].ki.dwFlags ==
           (KEYEVENTF_EXTENDEDKEY | KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP));
    assert(input_events[3].ki.dwFlags == (KEYEVENTF_SCANCODE | KEYEVENTF_KEYUP));

    /* ELO 4-byte packets report no lift: the agent delivers the idle lift as a lift, not a
       discontinuity, so delivery starts and each touch ends */
    protocol = TW_SER_ELO4B;
    cap.installed.protocol = protocol;
    try_open(0, epoch, fixture_connect);
    assert(port == fixture_port && decoder.proto == TW_SER_ELO4B);
    elo4(2000, 2000, start + 70000);
    assert(!touching && !up && decoder.down);
    read_current(start + 70300, epoch);
    assert(!up && decoder.down);
    read_current(start + 70340, epoch);
    assert(up && !decoder.down && !resync && !touching);
    elo4(2000, 2000, start + 70400);
    assert(touching);
    read_current(start + 70700, epoch);
    read_current(start + 70740, epoch);
    tw_engine_tick(&delivery, start + 70800);
    assert(!touching && up && !resync && !sink.buttons && port == fixture_port);
    /* A late poll finds the drag's reports waiting, in the queue or in the outstanding read:
       they come first, and the silence counts from them. */
    elo4(2000, 2000, start + 71000);
    assert(touching && decoder.down);
    input_count = 0;
    read_current(start + 71270, epoch);
    elo4(2010, 2000, start + 71300);
    assert(touching && decoder.down && !resync);
    queue_read = 1;
    read_ready = 0;
    elo4(2020, 2000, start + 71400);
    assert(pending && touching);
    read_ready = 1;
    read_current(start + 71700, epoch);
    assert(!pending && touching && decoder.down && !resync);
    for (i = 0; i < input_count; ++i)
        assert(input_events[i].type == INPUT_MOUSE && !(input_events[i].mi.dwFlags & MOUSEEVENTF_LEFTUP));
    /* the same with the read completing just after the late poll asked */
    read_ready = 0;
    elo4(2030, 2000, start + 71710);
    assert(pending && touching);
    read_current(start + 71720, epoch);
    input_count = 0;
    read_current(start + 72000, epoch);
    assert(pending && touching && decoder.down);
    read_ready = 1;
    read_current(start + 72010, epoch);
    assert(!pending && touching && decoder.down && !resync);
    /* a second stall behind a quiet poll */
    read_ready = 0;
    elo4(2040, 2000, start + 72020);
    read_current(start + 72265, epoch);
    read_current(start + 72600, epoch);
    assert(pending && touching && decoder.down);
    read_ready = 1;
    read_current(start + 72610, epoch);
    assert(!pending && touching && decoder.down && !resync);
    /* the read of the poll that would lift ends with a report */
    read_ready = 0;
    elo4(2050, 2000, start + 72620);
    assert(pending);
    mon_zero(pending_bytes, packet_size);
    ignored = packet_size;
    packet_size = 0;
    read_current(start + 72870, epoch);
    assert(pending && quiet && touching);
    CopyMemory(pending_bytes, packet, ignored);
    packet_size = ignored;
    read_current(start + 72900, epoch);
    assert(!pending && touching && decoder.down && !resync && last_frame == start + 72900);
    /* or a report has reached the driver's queue only */
    queue_read = 0;
    read_current(start + 73150, epoch);
    assert(quiet && touching);
    elo4(2060, 2000, start + 73180);
    assert(packet_size && touching && decoder.down);
    read_current(start + 73190, epoch);
    assert(touching && decoder.down && last_frame == start + 73190);
    /* a report between the quiet polls starts the silence anew */
    read_current(start + 73440, epoch);
    assert(quiet);
    elo4(2065, 2000, start + 73450);
    read_current(start + 73480, epoch);
    assert(touching && decoder.down && !quiet);
    /* a stall inside the poll that would lift, or together with the gap before it */
    for (i = 0; i < 2; ++i) {
        start += 1000;
        elo4(2060, 2000, start + 73190);
        read_current(start + 73440, epoch);
        assert(quiet && touching);
        look_stall = i ? 60 : 100;
        read_current(start + (i ? 73490 : 73470), epoch);
        assert(!look_stall && touching && decoder.down && !quiet);
        elo4(2065, 2000, start + 73600);
        assert(touching && decoder.down && !resync && last_frame == start + 73600);
    }
    start += 1000;
    elo4(2060, 2000, start + 73190);
    assert(touching && decoder.down);
    /* the bytes behind a stall reach the driver after the first polls */
    read_current(start + 73440, epoch);
    read_current(start + 73600, epoch);
    read_current(start + 73610, epoch);
    assert(touching && decoder.down);
    elo4(2070, 2000, start + 73620);
    assert(touching && decoder.down && !resync);
    for (i = 0; i < input_count; ++i)
        assert(input_events[i].type == INPUT_MOUSE && !(input_events[i].mi.dwFlags & MOUSEEVENTF_LEFTUP));
    /* a read that stays outstanding does not hold the lift */
    queue_read = 1;
    read_current(start + 73630, epoch);
    assert(pending);
    read_current(start + 73880, epoch);
    assert(touching);
    read_current(start + 73910, epoch);
    assert(!pending && !touching && !decoder.down && port == fixture_port);
    queue_read = 0;
    elo4(2070, 2000, start + 73920);
    assert(touching);
    start += 2300;
    read_current(start + 71900, epoch);
    assert(touching);
    /* half a report does not hold the lift */
    packet[0] = 0xC0;
    packet_size = 1;
    read_current(start + 71910, epoch);
    assert(touching && decoder.n == 1);
    read_current(start + 72100, epoch);
    read_current(start + 72140, epoch);
    assert(touching);
    read_current(start + 72200, epoch);
    read_current(start + 72240, epoch);
    assert(!touching && !decoder.down && !decoder.n && !sink.buttons && port == fixture_port);
    close_port();
    auto_fixture(start + 80000);
    LeaveCriticalSection(&lock);
    DeleteCriticalSection(&lock);
    puts("PASS serial open, setup, retry expiry, calibrated tap and drag, loss and reopen, scan codes");
}

/* A capture takes the first touch of a screen that has sent nothing yet, and
 * not one of a finger that is down. */
static void first_touch(void)
{
    decoder.down = 0;
    seen = 0;
    assert(enter(NULL, RDCH_ST_KIND_SCREEN));
    decoder.down = 1;
    assert(!enter(NULL, RDCH_ST_KIND_SCREEN));
    /* A capture ends with the finger down: the next one waits for a frame. */
    leave(NULL, RDCH_ST_KIND_SCREEN);
    assert(!decoder.down && !enter(NULL, RDCH_ST_KIND_SCREEN));
    held_over = 0;
    assert(enter(NULL, RDCH_ST_KIND_SCREEN));
    /* A controller whose silence is its lift is not remembered. */
    decoder.proto = TW_SER_ELO4B;
    decoder.down = 1;
    leave(NULL, RDCH_ST_KIND_SCREEN);
    assert(enter(NULL, RDCH_ST_KIND_SCREEN));
    /* A line error keeps a finger down; a closed port knows nothing. */
    decoder.down = 1;
    temporary = 0;
    discontinuity(0);
    resync = 0;
    assert(!decoder.down && !enter(NULL, RDCH_ST_KIND_SCREEN));
    close_port();
    assert(enter(NULL, RDCH_ST_KIND_SCREEN));
}
