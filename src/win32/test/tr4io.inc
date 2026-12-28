/* SPDX-License-Identifier: GPL-2.0-or-later */

static unsigned r4_waits, r4_submits, r4_cancels, r4_closes, r4_completions, r4_file_closes;
static int r4_signalled;
static OVERLAPPED *r4_pending_io;
static BYTE *r4_pending_bytes;

static HANDLE r4_fake_open(void *context, const char *name, DWORD access, DWORD sharing,
                           DWORD disposition, DWORD flags, DWORD *error)
{
    (void)context;
    (void)name;
    *error = ERROR_SUCCESS;
    check(access == GENERIC_WRITE && sharing == FILE_SHARE_WRITE &&
          disposition == OPEN_EXISTING && flags == FILE_FLAG_OVERLAPPED,
          "hub opens request overlapped I/O");
    return (HANDLE)1;
}

static HANDLE r4_fake_event(void *context)
{
    (void)context;
    return (HANDLE)2;
}

static BOOL r4_fake_submit(void *context, HANDLE file, DWORD code, void *in, DWORD in_size,
                           void *out, DWORD out_size, DWORD *got, OVERLAPPED *io, DWORD *error)
{
    (void)context;
    (void)got;
    ++r4_submits;
    check(file == (HANDLE)1 && code == CF_USB_DESCRIPTOR_FROM_CONNECTION &&
          in == out && in_size == 16 && out_size == 16 && io &&
          io->hEvent == (HANDLE)2 && ((BYTE *)in)[15] == 7,
          "overlapped request retains same-buffer input and output");
    r4_pending_io = io;
    r4_pending_bytes = in;
    *error = ERROR_IO_PENDING;
    return FALSE;
}

static DWORD r4_fake_wait(void *context, HANDLE event, DWORD time)
{
    (void)context;
    check(event == (HANDLE)2 && time == (r4_waits ? 0UL : 2000UL),
          "one deadline wait, later saves only poll");
    ++r4_waits;
    return r4_signalled ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

static BOOL r4_fake_complete(void *context, HANDLE file, OVERLAPPED *io, DWORD *got, DWORD *error)
{
    (void)context;
    (void)file;
    (void)io;
    (void)got;
    (void)error;
    ++r4_completions;
    return FALSE;
}

static void r4_fake_cancel(void *context, HANDLE file)
{
    (void)context;
    check(file == (HANDLE)1 && r4_waits == 1, "cancel on the issuing request");
    ++r4_cancels;
}

static void r4_fake_close(void *context, HANDLE file)
{
    (void)context;
    if (file == (HANDLE)1) {
        check(r4_cancels == 1 && !r4_signalled, "close the device without waiting to cancel");
        ++r4_file_closes;
        return;
    }
    check(file == (HANDLE)2 && r4_signalled, "pending event stays open until completion");
    ++r4_closes;
}

static void r4_fake_init(struct cf_readers *r)
{
    memset(r, 0, sizeof *r);
    r4_waits = r4_submits = r4_cancels = r4_closes = r4_completions = r4_file_closes = 0;
    r4_signalled = 0;
    r->io.open = r4_fake_open;
    r->io.event = r4_fake_event;
    r->io.submit = r4_fake_submit;
    r->io.wait = r4_fake_wait;
    r->io.complete = r4_fake_complete;
    r->io.cancel = r4_fake_cancel;
    r->io.close = r4_fake_close;
}

static void test_r4_deadline(void)
{
    struct cf_readers readers;
    struct cf_read_budget budget;
    struct cf_r4_pending pending;
    BYTE data[16] = {0};
    DWORD bytes, error;
    HANDLE file;
    r4_fake_init(&readers);
    memset(&budget, 0, sizeof budget);
    memset(&pending, 0, sizeof pending);
    data[15] = 7;
    file = cf_r4_open_usb(&readers, &budget, "private controller", &error);
    check(file == (HANDLE)1 && budget.calls == 1, "overlapped open charged");
    check(cf_r4_request(&readers, &budget, &pending, file,
                        CF_USB_DESCRIPTOR_FROM_CONNECTION, data, sizeof data,
                        data, sizeof data, 4, "report descriptor", &bytes, &error) == CF_R4_TIMEOUT &&
          r4_submits == 1 && r4_waits == 1 && r4_cancels == 1 && !r4_completions &&
          !r4_closes && r4_file_closes == 1, "pending request times out without a cancel wait");
    if (r4_pending_io && r4_pending_bytes)
        check(r4_pending_io->hEvent == (HANDLE)2 && r4_pending_bytes != data &&
              r4_pending_bytes[15] == 7, "pending request owns its storage");
    check(!cf_r4_poll(&pending) && r4_waits == 2 && !r4_closes &&
          pending.stage && pending.descriptor && !strcmp(pending.stage, "report descriptor"),
          "later save sees outstanding stage without reading");
    r4_signalled = 1;
    check(cf_r4_poll(&pending) && r4_waits == 3 && r4_closes == 1 && !pending.stage,
          "completed abandoned request is reclaimed");
}
