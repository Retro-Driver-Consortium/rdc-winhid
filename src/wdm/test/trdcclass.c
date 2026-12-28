/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Included by trdclife.c. A model of the HID class's continuous reads, used to
 * check that RDCTOUCH never makes the class recurse without bound
 * (docs/testing/rdctouch-98se-unplug.md).
 *
 * The three policies follow the class drivers of Windows 98 SE, Me and 98 first
 * edition as that note describes them:
 * - 98 SE: a read that completes with success or STATUS_DEVICE_NOT_CONNECTED is
 *   sent again from inside its completion, but only while the class is started.
 *   Other failures arm a one-second retry while the class is started.
 * - Me: success and STATUS_DEVICE_NOT_CONNECTED send again from inside the
 *   completion with no state check, only the cancellation count. Other failures
 *   arm the retry.
 * - 98 first edition: success sends again while started. Every failure arms the
 *   retry while started. A failure never sends again from inside the completion.
 * Before forwarding a removal (98 SE and Me), a stop (Me) or a power-down (both),
 * the class cancels every read it has outstanding and waits without a timeout.
 */
#define CLASS_98SE 1
#define CLASS_ME 2
#define CLASS_98FE 3
#define CLASS_STARTED 2
#define CLASS_STOPPING 4
#define CLASS_REMOVING 6
#define CLASS_DEPTH_CAP 16
#define CLASS_READS 2

typedef struct {
    TEST_IRP packet;
    UCHAR report[32];
    BOOLEAN out, cancelling, retry;
    NTSTATUS last;
    ULONG_PTR bytes;
    unsigned completions;
} CLASS_READ;

static CLASS_READ class_reads[CLASS_READS];
static int class_state;
static unsigned class_depth, class_max_depth, class_sends, class_flushes;
static BOOLEAN class_overflow;
/* What the reports say of the buttons of the absolute and the relative pointer:
 * every report with none, after one with some, counts as a release. */
static UCHAR class_buttons[2];
static unsigned class_presses[2], class_lifts[2];

/* The nesting count is the number of class sends on the stack at once. A
 * send past the cap is recorded, not made, so an unbounded cycle fails the
 * test instead of overflowing the host stack.
 */
static void ClassSend(CLASS_READ *r)
{
    if (class_policy != CLASS_ME && class_state != CLASS_STARTED) return;
    if (r->cancelling || r->out) return;
    if (class_depth >= CLASS_DEPTH_CAP) {
        class_overflow = TRUE;
        return;
    }
    class_depth++;
    if (class_depth > class_max_depth) class_max_depth = class_depth;
    class_sends++;
    r->out = TRUE;
    (void)Ioctl(&r->packet, IOCTL_HID_READ_REPORT, r->report, sizeof(r->report), 0);
    class_depth--;
}

/* Every report HID class got, for the native mode cases. */
static UCHAR class_log[96][12];
static unsigned class_bytes[96], class_logged;

static void ClassReadDone(PIRP irp)
{
    CLASS_READ *r = NULL;
    NTSTATUS st = irp->IoStatus.Status;
    unsigned i;
    for (i = 0; i < CLASS_READS; i++)
        if (irp == &class_reads[i].packet.irp) r = &class_reads[i];
    if (!r) return;
    CHECK(r->out);
    r->out = FALSE;
    r->completions++;
    r->last = st;
    r->bytes = irp->IoStatus.Information;
    if (r->cancelling) return;          /* The class's cancel wait is satisfied. */
    if (NT_SUCCESS(st)) {
        UCHAR id = r->report[0];
        if (r->bytes && class_logged < 96) {
            class_bytes[class_logged] = (unsigned)r->bytes;
            memcpy(class_log[class_logged++], r->report, 12);
        }
        if (r->bytes && (id == TOUCH_REPORT_ABSOLUTE || id == TOUCH_REPORT_RELATIVE)) {
            unsigned way = id == TOUCH_REPORT_RELATIVE;
            if (r->report[1] && !class_buttons[way]) class_presses[way]++;
            if (!r->report[1] && class_presses[way]) class_lifts[way]++;
            class_buttons[way] = r->report[1];
        }
        ClassSend(r);
        return;
    }
    if (st == STATUS_DEVICE_NOT_CONNECTED && class_policy != CLASS_98FE) {
        class_flushes++;
        ClassSend(r);
        return;
    }
    if (class_policy == CLASS_ME || class_state == CLASS_STARTED) r->retry = TRUE;
}

/* I7: on release of Lock, every read in Reads has ReadCancel set, or its
 * ReadCancel has already been called (Irp->Cancel set) and is waiting for Lock.
 */
static void ClassCheckReads(void)
{
    PLIST_ENTRY le;
    if (!extension.Reads.Flink) return;
    for (le = extension.Reads.Flink; le != &extension.Reads; le = le->Flink) {
        PIRP irp = CONTAINING_RECORD(le, IRP, Tail.Overlay.ListEntry);
        CHECK(irp->CancelRoutine == ReadCancel || (irp->CancelRoutine == NULL && irp->Cancel));
    }
}

static BOOLEAN ClassQueued(PIRP irp)
{
    PLIST_ENTRY le;
    for (le = extension.Reads.Flink; le != &extension.Reads; le = le->Flink)
        if (CONTAINING_RECORD(le, IRP, Tail.Overlay.ListEntry) == irp) return TRUE;
    return FALSE;
}

static void ClassFireRetries(void)
{
    unsigned i;
    for (i = 0; i < CLASS_READS; i++) {
        if (!class_reads[i].retry) continue;
        class_reads[i].retry = FALSE;
        ClassSend(&class_reads[i]);
    }
}

/* Every class read is outstanding, queued in RDCTOUCH and cancellable. */
static void ClassCheckHeld(void)
{
    unsigned i;
    for (i = 0; i < CLASS_READS; i++) {
        CHECK(class_reads[i].out && class_reads[i].packet.irp.CancelRoutine == ReadCancel);
        CHECK(ClassQueued(&class_reads[i].packet.irp));
    }
}

static void ClassCheckBound(void)
{
    CHECK(!class_overflow);
    CHECK(class_max_depth <= 2);
}

/* The class cancels every outstanding read and waits without a timeout. A read
 * that cannot be cancelled would stop the system here.
 */
static void ClassCancelAll(void)
{
    unsigned i;
    for (i = 0; i < CLASS_READS; i++) {
        CLASS_READ *r = &class_reads[i];
        r->retry = FALSE;
        if (!r->out) continue;
        r->cancelling = TRUE;
        CHECK(r->packet.irp.CancelRoutine != NULL);
        CHECK(CancelIrp(&r->packet.irp));
    }
    for (i = 0; i < CLASS_READS; i++) {
        CLASS_READ *r = &class_reads[i];
        if (r->cancelling) CHECK(!r->out && r->last == STATUS_CANCELLED);
    }
}

static void ClassStart(int policy, BOOLEAN send)
{
    unsigned i;
    class_policy = policy;
    class_state = CLASS_STARTED;
    InitDriver();
    AddTestDevice(&fdo, &hid, &extension);
    Pnp(IRP_MN_START_DEVICE);
    RunDpc();
    CHECK(interrupt_irp && extension.Powered);
    if (!send) return;
    for (i = 0; i < CLASS_READS; i++) ClassSend(&class_reads[i]);
    ClassCheckHeld();
    ClassCheckBound();
}

static void ClassStop(void)
{
    class_state = CLASS_STOPPING;
    if (class_policy == CLASS_ME) ClassCancelAll();
    Pnp(IRP_MN_STOP_DEVICE);
    CHECK(!extension.Outstanding && extension.Idle.Header.SignalState);
}

static void ClassRemove(void)
{
    unsigned i;
    class_state = CLASS_REMOVING;
    if (class_policy != CLASS_98FE) ClassCancelAll();
    Pnp(IRP_MN_REMOVE_DEVICE);
    CHECK(!extension.Outstanding && extension.Idle.Header.SignalState);
    for (i = 0; i < CLASS_READS; i++) CHECK(!class_reads[i].out);
    ClassCheckBound();
}

/* After the class has been told STATUS_DEVICE_NOT_CONNECTED once, the reads it
 * sends again, or sends from its retry, stay queued in RDCTOUCH.
 */
static void ClassAfterGoneNotice(void)
{
    unsigned i;
    ClassCheckBound();
    for (i = 0; i < CLASS_READS; i++)
        CHECK(class_reads[i].completions == 1 && class_reads[i].last == STATUS_DEVICE_NOT_CONNECTED);
    if (class_policy == CLASS_98FE) {
        for (i = 0; i < CLASS_READS; i++) CHECK(!class_reads[i].out && class_reads[i].retry);
        ClassFireRetries();
    } else CHECK(class_flushes == CLASS_READS);
    ClassCheckBound();
    ClassCheckHeld();
}

static void ClassDisconnect(void)
{
    FinishReadStatus(STATUS_DEVICE_NOT_CONNECTED, USBD_STATUS_SUCCESS);
    CHECK(extension.ReadGone && extension.ReadHalted && !interrupt_irp);
    ClassAfterGoneNotice();
}

/* Section 8 items 1 and 2: a disconnect seen by the interrupt read. */
static void ClassGone(void)
{
    ClassStart(class_policy, TRUE);
    ClassDisconnect();
    ClassRemove();
}

static void ClassHaltReader(void)
{
    unsigned i;
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        RunDpc();
    }
    FinishReadStatus(STATUS_SUCCESS, USBD_STATUS_CANCELED);
    CHECK(extension.ReadHalted && !extension.ReadGone && !interrupt_irp);
    ClassAfterGoneNotice();
}

/* Items 2 and 5: a halt after the cancellation limit, on a present device,
 * then a successful D0 delivers input to a held read.
 */
static void ClassHalt(void)
{
    TEST_IRP power;
    unsigned i, delivered = 0;
    native_mode = TRUE;                 /* Each frame becomes one report. */
    ClassStart(class_policy, TRUE);
    ClassHaltReader();
    CHECK(Power(&power, PowerDeviceD0) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(extension.Powered && !extension.ReadHalted && queued);
    RunDpc();
    FinishRead(USBD_STATUS_SUCCESS);
    for (i = 0; i < CLASS_READS; i++)
        if (class_reads[i].last == STATUS_SUCCESS && class_reads[i].bytes) delivered++;
    CHECK(delivered >= 1);
    ClassCheckBound();
    ClassRemove();
}

/* The class waits for cancellation before D3 on 98 SE and Me. 98 first
 * edition keeps the reads from its retry timer outstanding across both states.
 */
static void ClassDxHeld(BOOLEAN gone)
{
    TEST_IRP down, up;
    unsigned i, before;
    BOOLEAN cancel = class_policy != CLASS_98FE;
    native_mode = TRUE;
    ClassStart(class_policy, TRUE);
    if (gone) ClassDisconnect();
    else ClassHaltReader();
    CHECK(extension.Outstanding == 1 + CLASS_READS);

    if (cancel) {
        ClassCancelAll();
        /* Start owns the remaining reference until Stop. */
        CHECK(extension.Outstanding == 1 && !extension.Idle.Header.SignalState);
        CHECK(IsListEmpty(&extension.Reads));
    }

    before = power_calls;
    CHECK(Power(&down, PowerDeviceD3) == STATUS_PENDING && power_calls == before);
    SwitchToFiber(worker_fiber);
    CHECK(power_calls == before + 1 && down.irp.IoStatus.Status == STATUS_SUCCESS);
    CHECK(!extension.InD0 && !extension.Powered && !interrupt_irp);
    CHECK(extension.ReadHalted && extension.ReadGone == gone);
    CHECK(extension.Outstanding == 1 + (cancel ? 0 : CLASS_READS));
    if (!cancel) ClassCheckHeld();

    CHECK(Power(&up, PowerDeviceD0) == STATUS_SUCCESS && power_calls == before + 2);
    CHECK(extension.InD0 && extension.ReadGone == gone);
    CHECK(extension.Outstanding == 1 + (cancel ? 0 : CLASS_READS));
    CHECK(extension.ReadHalted == gone && extension.Powered == !gone);
    for (i = 0; i < CLASS_READS; i++) {
        CLASS_READ *r = &class_reads[i];
        CHECK(r->completions == (cancel ? 2 : 1));
        if (cancel) {
            CHECK(r->last == STATUS_CANCELLED);
            r->cancelling = FALSE;
            ClassSend(r);
            CHECK(r->completions == 2);
        }
    }
    ClassCheckHeld();
    CHECK(extension.Outstanding == 1 + CLASS_READS);

    if (gone) {
        CHECK(!queued && !interrupt_irp);
        Drain(&extension);
        for (i = 0; i < CLASS_READS; i++)
            CHECK(class_reads[i].completions == (cancel ? 2 : 1));
    } else {
        CLASS_READ *r = &class_reads[0];
        SwitchToFiber(worker_fiber);
        CHECK(queued);
        RunDpc();
        before = r->completions;
        FinishRead(USBD_STATUS_SUCCESS);
        CHECK(r->completions == before + 1 && r->last == STATUS_SUCCESS && r->bytes);
    }
    ClassCheckHeld();
    ClassRemove();
}

/* Item 2: a synchronous request finds the device gone. */
static void ClassSyncGone(void)
{
    TEST_IRP request;
    UCHAR text[32];
    ClassStart(class_policy, TRUE);
    disconnect_function = URB_FUNCTION_GET_DESCRIPTOR_FROM_DEVICE;
    disconnect_nt = STATUS_DEVICE_NOT_CONNECTED;
    CHECK(Ioctl(&request, IOCTL_HID_GET_STRING, text, sizeof(text),
                0x04090000UL | HID_STRING_ID_IPRODUCT) == STATUS_DEVICE_NOT_CONNECTED);
    disconnect_function = 0;
    CHECK(extension.ReadGone && extension.ReadHalted);
    ClassAfterGoneNotice();
    ClassRemove();
}

/* Item 3: held reads, then a stop. 98 SE and 98 first edition forward the stop
 * without cancelling, so Stop completes each held read once. Me cancels first.
 */
static void ClassStopHeld(void)
{
    unsigned i;
    ClassStart(class_policy, TRUE);
    ClassDisconnect();
    ClassStop();
    for (i = 0; i < CLASS_READS; i++) {
        CHECK(!class_reads[i].out && class_reads[i].completions == 2);
        CHECK(class_reads[i].last == (class_policy == CLASS_ME ? STATUS_CANCELLED : STATUS_DEVICE_NOT_CONNECTED));
    }
    ClassCheckBound();
    ClassRemove();
}

/* Item 4: the class cancels one held read. */
static void ClassCancelHeld(void)
{
    CLASS_READ *r = &class_reads[0];
    LONG before;
    ClassStart(class_policy, TRUE);
    ClassDisconnect();
    before = extension.Outstanding;
    r->cancelling = TRUE;
    CHECK(CancelIrp(&r->packet.irp));
    CHECK(!r->out && r->completions == 2 && r->last == STATUS_CANCELLED);
    CHECK(extension.Outstanding == before - 1 && !ClassQueued(&r->packet.irp));
    /* IoCancelIrp of a completed read finds no cancel routine and does nothing. */
    CHECK(r->packet.irp.CancelRoutine == NULL);
    CHECK(class_reads[1].out && ClassQueued(&class_reads[1].packet.irp));
    ClassRemove();
}

/* Item 2: a burst of queued reports delivered to a class that sends again
 * from each completion.
 */
/* A finger holds both pointers' buttons while the reads fail to their limit: each
 * gets one release, to the reads the class sends again, and none after that. With
 * down, the power goes down before 98 first edition's retry has read anything.
 */
static void ClassHaltHeld(BOOLEAN down)
{
    TEST_IRP off, on;
    struct tw_out out;
    unsigned i;
    ClassStart(class_policy, TRUE);
    memset(&out, 0, sizeof(out));
    out.flags = TW_OUT_ABS;
    out.x = out.y = 300;
    out.buttons = TW_BTN_LEFT;
    Emit(&extension, &out);
    out.flags = TW_OUT_REL;
    Emit(&extension, &out);
    Drain(&extension);
    CHECK(class_buttons[0] && class_buttons[1]);
    ClassCheckHeld();
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        RunDpc();
    }
    FinishReadStatus(STATUS_SUCCESS, USBD_STATUS_CANCELED);
    CHECK(extension.ReadHalted && !extension.ReadGone && !interrupt_irp);
    if (down) {
        if (class_policy != CLASS_98FE) ClassCancelAll();
        CHECK(Power(&off, PowerDeviceD3) == STATUS_PENDING);
        SwitchToFiber(worker_fiber);
        CHECK(!extension.Powered);
        /* 98 first edition's retry reads while the power is down: nothing goes out yet. */
        if (class_policy == CLASS_98FE) {
            ClassFireRetries();
            ClassCheckHeld();
            CHECK(extension.Releases && !class_lifts[0] && !class_lifts[1]);
        }
        if (class_policy != CLASS_98FE) {
            for (i = 0; i < CLASS_READS; i++) class_reads[i].cancelling = FALSE;
        }
        (void)Power(&on, PowerDeviceD0);
        SwitchToFiber(worker_fiber);
        RunDpc();
        if (class_policy != CLASS_98FE) for (i = 0; i < CLASS_READS; i++) ClassSend(&class_reads[i]);
    }
    ClassFireRetries();
    for (i = 0; i < 2; i++) CHECK(class_presses[i] == 1 && class_lifts[i] == 1 && !class_buttons[i]);
    CHECK(!extension.Releases);
    ClassCheckBound();
    ClassCheckHeld();
    ClassRemove();
    for (i = 0; i < 2; i++) CHECK(class_presses[i] == 1 && class_lifts[i] == 1);
}

/* Native mode: the device's own reports go to HID class. A touch frame of one or
 * two contacts (hybrid, one in each report) and a pen report, as sent and as the
 * release of a halted reader has to repeat them: the tips and the pen's range off.
 */
static const UCHAR native_one[2][9] = {{1, 10, 20, 1, 1}, {1, 10, 20, 0, 1}};
static const UCHAR native_first[2][9] = {{1, 10, 20, 1, 2}, {1, 10, 20, 0, 2}};
static const UCHAR native_second[2][9] = {{1, 30, 40, 1, 0}, {1, 30, 40, 0, 0}};
static const UCHAR native_pen[2][4] = {{2, PEN_RANGE | PEN_TIP, 50, 60}, {2, 0, 50, 60}};

static void ClassHaltNow(void)
{
    unsigned i;
    for (i = 1; i < READ_FAILURE_LIMIT; i++) {
        FinishReadStatus(STATUS_CANCELLED, USBD_STATUS_SUCCESS);
        RunDpc();
    }
    FinishReadStatus(STATUS_SUCCESS, USBD_STATUS_CANCELED);
    CHECK(extension.ReadHalted && !extension.ReadGone && !interrupt_irp);
}

static void ClassLogged(unsigned at, const UCHAR *report, unsigned bytes)
{
    CHECK(class_logged > at && class_bytes[at] == bytes && !memcmp(class_log[at], report, bytes));
}

static void ClassNativeStart(void)
{
    native_mode = hybrid_reports = TRUE;
    ClassStart(class_policy, TRUE);
    CHECK(extension.Native);
}

static void ClassHaltNativeOne(void)
{
    ClassNativeStart();
    Input(&extension, native_one[0], 9);
    CHECK(class_logged == 1);
    ClassHaltNow();
    ClassFireRetries();
    ClassLogged(1, native_one[1], 9);
    CHECK(class_logged == 2);
    ClassCheckBound();
    ClassCheckHeld();
    ClassRemove();
    CHECK(class_logged == 2);
}

static void ClassHaltNativeMany(void)
{
    ClassNativeStart();
    Input(&extension, native_first[0], 9);
    Input(&extension, native_second[0], 9);
    Input(&extension, native_pen[0], 4);
    CHECK(class_logged == 3);
    ClassHaltNow();
    ClassFireRetries();
    ClassLogged(3, native_first[1], 9);
    ClassLogged(4, native_second[1], 9);
    ClassLogged(5, native_pen[1], 4);
    CHECK(class_logged == 6);
    ClassCheckBound();
    ClassCheckHeld();
    ClassRemove();
    CHECK(class_logged == 6);
}

/* The power goes down and up again after the halt, before 98 first edition's
 * retry: the release goes out once, in D0, and the reader works as before.
 */
static void ClassHaltNativeAgain(void)
{
    TEST_IRP off, on;
    unsigned i;
    ClassNativeStart();
    Input(&extension, native_one[0], 9);
    ClassHaltNow();
    if (class_policy != CLASS_98FE) ClassCancelAll();
    CHECK(Power(&off, PowerDeviceD3) == STATUS_PENDING);
    SwitchToFiber(worker_fiber);
    CHECK(!extension.Powered);
    if (class_policy == CLASS_98FE) {
        ClassFireRetries();
        CHECK(class_logged == 1);
    } else {
        for (i = 0; i < CLASS_READS; i++) class_reads[i].cancelling = FALSE;
    }
    (void)Power(&on, PowerDeviceD0);
    SwitchToFiber(worker_fiber);
    RunDpc();
    if (class_policy != CLASS_98FE) for (i = 0; i < CLASS_READS; i++) ClassSend(&class_reads[i]);
    ClassFireRetries();
    ClassLogged(1, native_one[1], 9);
    CHECK(class_logged == 2 && extension.Powered && interrupt_irp);
    Input(&extension, native_one[0], 9);
    Input(&extension, native_one[1], 9);
    ClassLogged(2, native_one[0], 9);
    ClassLogged(3, native_one[1], 9);
    CHECK(class_logged == 4);
    /* A second halt releases what is down then, and nothing that is up. */
    Input(&extension, native_one[0], 9);
    ClassHaltNow();
    ClassFireRetries();
    ClassLogged(5, native_one[1], 9);
    CHECK(class_logged == 6);
    ClassCheckBound();
    ClassRemove();
    CHECK(class_logged == 6);
}

/* A device that is gone takes its contacts with it. */
static void ClassHaltNativeUnplug(void)
{
    ClassNativeStart();
    Input(&extension, native_one[0], 9);
    FinishReadStatus(STATUS_DEVICE_NOT_CONNECTED, USBD_STATUS_SUCCESS);
    CHECK(extension.ReadGone && extension.ReadHalted && !interrupt_irp);
    ClassFireRetries();
    CHECK(class_logged == 1);
    ClassRemove();
    CHECK(class_logged == 1);
}

static void ClassHaltNativeLifted(void)
{
    ClassNativeStart();
    Input(&extension, native_one[0], 9);
    Input(&extension, native_one[1], 9);
    Input(&extension, native_pen[0], 4);
    Input(&extension, native_pen[1], 4);
    CHECK(class_logged == 4);
    ClassHaltNow();
    ClassFireRetries();
    CHECK(class_logged == 4);
    ClassCheckHeld();
    ClassRemove();
    CHECK(class_logged == 4);
}

/* A frame of which only the first report came: the contact it names is down. */
static void ClassHaltNativePartial(void)
{
    ClassNativeStart();
    Input(&extension, native_first[0], 9);
    ClassHaltNow();
    ClassFireRetries();
    ClassLogged(1, native_one[1], 9);
    CHECK(class_logged == 2);
    ClassRemove();
    CHECK(class_logged == 2);
}

/* Two down, then the first report of the next frame: both are released. */
static void ClassHaltNativeTorn(void)
{
    static const UCHAR moved[9] = {1, 50, 60, 1, 2}, released[9] = {1, 50, 60, 0, 2};
    ClassNativeStart();
    Input(&extension, native_first[0], 9);
    Input(&extension, native_second[0], 9);
    Input(&extension, moved, 9);
    CHECK(class_logged == 3);
    ClassHaltNow();
    ClassFireRetries();
    ClassLogged(3, released, 9);
    ClassLogged(4, native_second[1], 9);
    CHECK(class_logged == 5);
    ClassRemove();
    CHECK(class_logged == 5);
}

/* A frame of forty contacts, one in each report. */
static void ClassHaltNativeForty(void)
{
    UCHAR report[9];
    unsigned i;
    ClassNativeStart();
    for (i = 0; i < 40; i++) {
        memset(report, 0, sizeof(report));
        report[0] = 1;
        report[1] = report[2] = (UCHAR)(i + 1);
        report[3] = 1;
        report[4] = (UCHAR)(i ? 0 : 40);
        Input(&extension, report, sizeof(report));
    }
    CHECK(class_logged == 40);
    ClassHaltNow();
    ClassFireRetries();
    CHECK(class_logged == 80);
    for (i = 0; i < 40; i++) {
        report[0] = 1;
        report[1] = report[2] = (UCHAR)(i + 1);
        report[3] = 0;
        report[4] = (UCHAR)(i ? 0 : 40);
        ClassLogged(40 + i, report, sizeof(report));
    }
    ClassRemove();
    CHECK(class_logged == 80);
}

static void ClassBurst(void)
{
    struct tw_out out;
    unsigned i, total = 0;
    ClassStart(class_policy, FALSE);
    memset(&out, 0, sizeof(out));
    out.flags = TW_OUT_REL;
    for (i = 0; i < 32; i++) {
        out.dx = (signed char)(i + 1);
        Emit(&extension, &out);
    }
    for (i = 0; i < CLASS_READS; i++) ClassSend(&class_reads[i]);
    ClassCheckBound();
    for (i = 0; i < CLASS_READS; i++) total += class_reads[i].completions;
    CHECK(total >= 32 && extension.Qh == extension.Qt && !extension.ReportPending);
    ClassCheckHeld();
    ClassRemove();
}

static int TestClass(const char *name)
{
    static const struct {
        const char *prefix;
        int policy;
    } policies[] = {{"98se-", CLASS_98SE}, {"me-", CLASS_ME}, {"98fe-", CLASS_98FE}};
    const char *test = NULL;
    unsigned i;
    for (i = 0; i < sizeof(policies) / sizeof(policies[0]); i++) {
        size_t n = strlen(policies[i].prefix);
        if (!strncmp(name, policies[i].prefix, n)) {
            class_policy = policies[i].policy;
            test = name + n;
        }
    }
    CHECK(test != NULL);
    if (!strcmp(test, "gone")) ClassGone();
    else if (!strcmp(test, "halt")) ClassHalt();
    else if (!strcmp(test, "halt-held")) ClassHaltHeld(FALSE);
    else if (!strcmp(test, "halt-held-dx")) ClassHaltHeld(TRUE);
    else if (!strcmp(test, "halt-native-one")) ClassHaltNativeOne();
    else if (!strcmp(test, "halt-native-many")) ClassHaltNativeMany();
    else if (!strcmp(test, "halt-native-again")) ClassHaltNativeAgain();
    else if (!strcmp(test, "halt-native-unplug")) ClassHaltNativeUnplug();
    else if (!strcmp(test, "halt-native-lifted")) ClassHaltNativeLifted();
    else if (!strcmp(test, "halt-native-partial")) ClassHaltNativePartial();
    else if (!strcmp(test, "halt-native-torn")) ClassHaltNativeTorn();
    else if (!strcmp(test, "halt-native-forty")) ClassHaltNativeForty();
    else if (!strcmp(test, "dx-held")) ClassDxHeld(TRUE);
    else if (!strcmp(test, "dx-held-halt")) ClassDxHeld(FALSE);
    else if (!strcmp(test, "sync-gone")) ClassSyncGone();
    else if (!strcmp(test, "stop-held")) ClassStopHeld();
    else if (!strcmp(test, "cancel-held")) ClassCancelHeld();
    else if (!strcmp(test, "burst")) ClassBurst();
    else CHECK(0);
    printf("RESULT trdcclass %s PASS\n", name);
    return 0;
}
