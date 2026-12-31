#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host test of rdcutpad.sys as a driver: sh build.sh [rounds] (WSL or Linux, gcc).
# RDCH_JOBS: how many altered copies are built and run at once.
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../out/host/usbpad-drv}
mkdir -p "$OUT"
S=../../../..

# build OUTFILE [FILE.C]: with the altered copy FILE.C in place of the driver's
build()
{
    files=
    for u in ../../rdcutpub.c ../../rdcutpmd.c ../../rdcutpos.c ../../rdcutpch.c ../../rdcutplv.c $S/core/wheel/rdchwheel.c; do
        if [ "${u##*/}" = "${2##*/}" ]; then files="$files $2"; else files="$files $u"; fi
    done
    gcc -std=gnu99 -O1 -g -Wall -Wno-unknown-pragmas -Wno-multichar -fshort-wchar -pthread $SAN \
        -DUSB_HARNESS -DRDC_WDM_PINCH -DPTP_LIVE -I$S/core/status -I. -I../.. -I../../../pad -I$S/core/usbpad -I$S/core/usbpad/test \
        -I$S/core/wheel -I$S/core/hid -I$S/core/hid/nt -I$S/core/engine/nt -I$S/nt -I$S/include -o "$1" tdrv.c \
        $files $S/core/usbpad/upad.c $S/core/usbpad/uapple.c $S/core/status/rdchlive.c $S/core/status/rdchreload.c \
        $S/core/touch/apple/tapple.c $S/core/engine/nt/ptp.c $S/core/hid/nt/hidparse.c $S/core/hid/hidwalk.c
}

SAN="-fsanitize=address,undefined"
build "$OUT/tdrv"
"$OUT/tdrv" "${1:-100}"
kexp()
{
    gcc -std=gnu99 -O1 -g -Wall -fshort-wchar $SAN -I. -I"$2" -I../.. -o "$1" tkexp.c
}
kexp "$OUT/tkexp" ../..
"$OUT/tkexp"

# Altered copies of the files: each must build and fail.
. "$S/../scripts/side-by-side.sh"
alter()
{
    side alter_one "$@"
}
alter_one()
{
    n=$SIDE
    f=$1
    d=../..
    [ "$f" = rdchwheel.c ] && d=$S/core/wheel
    own=$OUT/alt$n
    mkdir -p "$own"
    sed "$2" "$d/$f" > "$own/$f"
    if cmp -s "$d/$f" "$own/$f"; then echo "FAIL alteration $n did not apply: $2"; exit 1; fi
    build "$own/tdrv_alt" "$own/$f"
    timeout 300 "$own/tdrv_alt" "${3:-40}" first > "$OUT/alt$n.log" 2>&1 || true
    # a copy that is only too slow is not one that was caught
    if ! grep -q '^FAIL \|ERROR: AddressSanitizer\|runtime error:' "$OUT/alt$n.log"; then
        echo "FAIL alteration $n passed: $2"
        exit 1
    fi
    rm -r "$own"
}
side_start "$OUT" "${RDCH_JOBS:-4}"
alter rdcutpub.c 's/} else if (x->Submitting) {/} else if (0) {/'
alter rdcutpub.c 's/if (!x->Busy \&\& Reading(dev) \&\& !dev->Retry)/if (0)/'
alter rdcutpub.c 's/if (++dev->Errors < UT_ERROR_LIMIT)/if (0)/'
alter rdcutpub.c 's/dev->Errors = UT_ERROR_LIMIT;/WakeLocked(dev, TRUE);/'
alter rdcutpub.c 's/    } else if (!dev->Asleep \&\& !dev->Stopping) {/    } else if (0) {/'
alter rdcutpub.c 's/^            upad_release(dev->Pad);/            ;/'
alter rdcutpub.c 's/    WaitIdle(dev, \&dev->HeldIdle);/    ;/'
alter rdcutpub.c 's/if (dev->Present \&\& !Asleep(dev))/if (dev->Present)/'
alter rdcutpub.c 's/    } else if (!dev->Asleep \&\& !dev->Stopping) {/    } else if (!dev->Stopping) {/'
alter rdcutpub.c 's/        dev->Asleep = TRUE;/        ;/'
alter rdcutpub.c 's/        if (cancel)/        if (cancel \&\& !dev->In.Irp->Cancel)/'
alter rdcutpub.c 's/^            dev->ModeTries = NT_SUCCESS(Program(dev, TRUE)).*/            dev->ModeTries = 0;/'
alter rdcutpub.c 's/^    Release(dev);.*$/    ;/'
alter rdcutpub.c 's/^    JoinWorker(dev);.*$/    ;/'
alter rdcutpub.c 's/    if (UtOnNt()) {/    {/'
alter rdcutpub.c 's/    dev->Pad->Gap = .*/    ;/'
alter rdcutpub.c 's/    for (left = 4 .*/    for (left = 0; left; left--) {/'
alter rdcutpub.c 's/dev->Silent || dev->Stopping || dev->PowerIrp/dev->Silent || dev->PowerIrp/'
alter rdcutpub.c 's/dev->Silent || dev->Stopping || dev->PowerIrp/dev->Silent || dev->Stopping/'
alter rdcutpub.c 's/        dev->Recovering = TRUE;/        ;/'
alter rdcutpub.c 's/^        dev->Silent = TRUE;/        ;/'
alter rdcutpub.c 's/(BOOLEAN)(waited != STATUS_TIMEOUT)/TRUE/'
alter rdcutpub.c 's/(BOOLEAN)(woken || !work)/woken/'
alter rdcutpub.c 's/(BOOLEAN)(woken || !work)/(BOOLEAN)!work/'
alter rdcutpub.c 's/(BOOLEAN)(woken || resume)/resume/'
alter rdcutpub.c 's/(BOOLEAN)(dev->Reports == reports)/FALSE/'
alter rdcutpub.c 's/(BOOLEAN)(dev->Reports == reports)/TRUE/'
alter rdcutpub.c 's/(BOOLEAN)!again/FALSE/'
alter rdcutpub.c 's/        if (dev->Unheard) {/        if (0) {/'
alter rdcutpub.c 's/(BOOLEAN)(again \&\& !dev->Gone)/TRUE/'
alter rdcutpub.c 's/        if (Reading(dev)) { .*/        if (Open(dev)) {/'
alter rdcutpub.c 's/usb != USBD_STATUS_STALL_PID \&\& //'
alter rdcutpub.c 's/        gone = GoneLocked(dev);/        ;/'
alter rdcutpub.c 's/^    upad_release(dev->Pad);\r*$/    ;/'
alter rdcutpub.c 's/(BOOLEAN)(Open(dev) \&\& !dev->Gone)/Open(dev)/'
alter rdcutpmd.c 's/        UtArmTimerLocked(dev);.*/        ;/'
alter rdcutpub.c 's/        if (other)/        if (0)/'
alter rdcutpub.c 's/            other \&= UPAD_OTHER_KEYBOARD;/            ;/'
alter rdcutpmd.c 's/        if (IoSetCancelRoutine(irp, NULL) != NULL)/        if (IoSetCancelRoutine(irp, NULL), 1)/'
alter rdcutpmd.c 's/        UtUsbResume(dev);/        ;/'
alter rdcutpmd.c 's/        UtWheelPad(dev, FALSE);/        ;/'
alter rdcutpmd.c 's/ \&\& !dev->Started) {/) {/'
alter rdcutpub.c 's/            UtWheelGateLocked(dev);/            ;/'
alter rdcutpmd.c 's/    status = PsCreateSystemThread(.*StartThread, .*/    status = STATUS_SUCCESS; thread = NULL; start.Status = ClassPnp(device, irp); KeSetEvent(\&start.Done, 0, FALSE);/'
alter rdcutpmd.c 's/    if (NT_SUCCESS(status) \&\& UtHostedNt()) {/    if (NT_SUCCESS(status) \&\& UtOnNt()) {/'
alter rdcutpmd.c 's/    if (NT_SUCCESS(status) \&\& UtHostedNt()) {/    if (0) {/'
alter rdcutpmd.c 's/^    status = HidRegisterMinidriver(\&reg);/& if (!UtOnNt()) driver->DriverUnload = NULL;/'
alter rdcutpub.c 's/        status = UtKeepImage();/        status = STATUS_SUCCESS;/'
alter rdcutpub.c 's/^    if (!UtOnNt()) {/    {/'
alter rdcutpch.c 's/    if (!Keep) {/    {/'
alter rdcutpch.c 's/    if (!device || device != Device)/    if (!UtWheelDevice(device))/'
alter rdcutpch.c 's/        report\[7\] = 0;/        ;/'
alter rdcutpch.c 's/((UT_DEV \*)context)->WheelAwake \&\& //'
alter rdcutpch.c 's/    if (started ? !Device : !dev->WheelOn)/    if (0)/'
alter rdcutpch.c 's/    if (taken \& RDCH_WHEEL_HORIZONTAL)/    if (taken)/'
alter rdcutpmd.c 's/        UtWheelTake(dev, .*/        ;/'
alter rdcutpch.c 's/        report\[6\] = 0;/        ;/'
alter rdchwheel.c 's/pack >= L.3./pack >= L\x270\x27/'
alter rdcutpch.c 's/ \&\& UtHosted())/)/'
alter rdcutpch.c 's/        PoStartNextPowerIrp(irp);/        ;/'
alter rdcutpch.c 's/UtOnNt() ? 0 : 1000/0/'
alter rdchwheel.c 's/    return IoSetCancelRoutine(irp, NULL) != NULL ? irp : NULL;/    IoSetCancelRoutine(irp, NULL); return irp;/'
alter rdchwheel.c 's/    if (Q.Wait == Irp)/    if (0)/'
alter rdchwheel.c 's/    if (Q.Awake == 0) {/    {/'
alter rdchwheel.c 's/        if (left > 0)/        if (0)/'
alter rdchwheel.c 's/                Q.Owner = owner;/                ;/'
alter rdchwheel.c 's/                Q.Room = room;/                ;/'
alter rdchwheel.c 's/    Q.Vertical = 0;/    ForgetLocked();/'
alter rdchwheel.c 's/ || (Q.Room >= 2 \&\& Q.Horizontal) || (Q.Room >= 3 \&\& Q.Zoom)/ || Q.Horizontal || Q.Zoom/'
alter rdchwheel.c 's/        if (irp != NULL \&\& DetentsLocked())/        if (irp == NULL) ForgetLocked(); else if (DetentsLocked())/'
alter rdchwheel.c 's/        if (Q.Room >= 2) {/        {/'
alter rdchwheel.c 's/    if (Q.Owner == File) {/    if (Q.Owner) {/'
alter rdchwheel.c 's/    File->FsContext2 = (PVOID)\&Q;/    ;/'
alter rdchwheel.c 's/NowMs() - Q.AnsweredMs >= IDLE_MS/0/'
alter rdchwheel.c 's/    owned = (BOOLEAN)(OwnedLocked() \&\& Q.Room >= 3);/    owned = OwnedLocked();/'
alter rdchwheel.c 's/    } else if (Q.Devices == 0) {/    } else if (0) {/'
alter rdcutpmd.c 's/        if (!ChildOpen(FALSE))/        if (1)/'
alter rdcutpmd.c 's/    for (; dev->Polls < UT_CLOSE_POLLS; dev->Polls++) {/    for (dev->Polls = 0; dev->Polls < UT_CLOSE_POLLS; dev->Polls++) {/'
alter rdcutpmd.c '/case IRP_MN_SURPRISE_REMOVAL:/,+2s/        WaitClosed(dev);/        ;/'
alter rdcutpmd.c '/case IRP_MN_REMOVE_DEVICE:/,+5s/        WaitClosed(dev);/        ;/'
alter rdcutpmd.c '/case IRP_MN_SURPRISE_REMOVAL:/,+2{s/        StopPad(dev, FALSE);/        WaitClosed(dev);/;t;s/        WaitClosed(dev);/        StopPad(dev, FALSE);/}'
alter rdcutpmd.c 's/    if (!own \&\& file \&\& !NT_SUCCESS(status))/    if (0)/'
alter rdcutpmd.c '/^static NTSTATUS UtClose/,+8s/        Note(file, NULL);/        ;/'
alter rdcutpmd.c 's/        (void)ChildOpen(TRUE);/        ;/'
alter rdcutpmd.c 's/            Opens\[i\] = NULL;/            ;/'
alter rdcutpmd.c 's/        if (Opens\[i\] == was) {/        if (Opens[i]) {/'
alter rdcutpmd.c 's/        if (Pads != 1)/        if (0)/'
alter rdcutpmd.c 's/        CountPad(-1);/        ;/'
alter rdcutpub.c 's/        return FamilyProgram(dev, start ? UFAM_START : UFAM_STOP);/        (void)0;/'
alter rdcutpub.c 's/                dev->Family->input(dev->Pad, dev->FamState, x->Buf, len);/                upad_input(dev->Pad, x->Buf, len);/'
alter rdcutpub.c 's/            s.wIndex = dev->Interface;/            ;/'
alter rdcutpub.c 's/        return OpenFamily(dev, family, rdesc);/        (void)0;/'
alter rdcutpub.c 's/        replyLen = ok \&\& !stalled .*/        replyLen = 0;/'
alter rdcutpub.c 's/tries++ < UT_BACK_TRIES)/tries++ < 1)/'
alter rdcutpub.c 's/                upad_family_mouse(dev->Pad, desc, got);/                ;/'
alter rdcutplv.c 's/    if (device->DeviceType != LV_TYPE)/    if (0)/'
alter rdcutplv.c 's/    if (gestures)\r*$/    if (0)/'
alter rdcutplv.c 's/    if (pinch)\r*$/    if (0)/'
alter rdcutplv.c 's/    UtWheelMode();/    ;/'
alter rdcutpos.c 's/    ++RdcSetSerial;.*/    ;/'
alter rdcutpos.c 's/                whole = FALSE;/                ;/'
alter rdcutpos.c '/^    st = IoOpenDeviceRegistryKey/,+6s/        ZwClose(key);/        ;/'
alter rdcutpos.c 's/    if (found) {/    if (1) {/'
alter rdcutplv.c 's/ \&\& AtConsole() + 1 != rdch_live.epoch/ \&\& 0/'
alter rdcutplv.c 's/KeGetCurrentIrql() != PASSIVE_LEVEL/0/'
alter rdcutplv.c 's/    if (device != Device) {/    if (0) {/'
alter rdcutplv.c 's/    if (Console(irp, \&epoch)) {/    rdch_live_ask(\&rdch_live, OsTimeMs(), 1); &/'
alter rdcutplv.c 's/Console(irp, \&after) \&\& after == epoch/1/'
alter rdcutplv.c 's/(BOOLEAN)(session == console)/TRUE/'
alter rdcutplv.c 's/    if (console == 0xFFFFFFFFUL)/    if (0)/'
alter rdcutplv.c 's/        return (BOOLEAN)!Withhold;/        return TRUE;/'
alter rdcutplv.c 's/ \&\& !NT_SUCCESS(UtKeepImage())/ \&\& 0/'
alter rdcutplv.c 's/n = Names++;/n = Names;/'
alter rdcutplv.c 's/dev->Started \&\& !dev->Stopping \&\& dev->Pad/dev->Pad/'
alter rdcutplv.c 's/            List\[i\] = NULL;\r*$/            ;/'
alter rdcutplv.c 's/!dev->PoweredDown \&\& !dev->Inactive/!dev->PoweredDown/'
alter rdcutpmd.c 's/        UtLiveRemoved(dev);/        ;/'
alter rdcutpub.c 's/            upad_live_input(dev->Pad);/            ;/'
alter_kexp()
{
    n=$SIDE
    own=$OUT/alt$n
    mkdir -p "$own"
    sed "$1" ../../rdckexp.h > "$own/rdckexp.h"
    if cmp -s ../../rdckexp.h "$own/rdckexp.h"; then echo "FAIL alteration $n did not apply: $1"; exit 1; fi
    kexp "$own/tkexp_alt" "$own"
    "$own/tkexp_alt" > "$OUT/alt$n.log" 2>&1 || true
    # a copy that could not run is not one that was caught
    if ! grep -q '^FAIL \|ERROR: AddressSanitizer\|runtime error:' "$OUT/alt$n.log"; then
        echo "FAIL alteration $n passed: $1"
        exit 1
    fi
    rm -r "$own"
}
for k in 's/(entry >= at/(0/' 's/if (which >= count) return NULL;/;/' 's/down >= size ||/0 ||/' 's/ || n \* 4 > size - names//' \
    's/count \* 4 > size - functions || //' 's/ || n \* 2 > size - ordinals//' \
    's/KexpLong(header) == 0x00004550/1/' 's/at < 0x40 || at > 0x800/0/'; do
    side alter_kexp "$k"
done
side_end
echo "PASS $side_n altered copies each failed"
