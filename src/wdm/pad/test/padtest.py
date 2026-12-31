# SPDX-License-Identifier: GPL-2.0-or-later
"""Build and run the game pad host, INF, simulator and mutation tests."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
from tempfile import mkdtemp

sys.dont_write_bytecode = True
import pefile

TEST = Path(__file__).resolve().parent
sys.path.insert(0, str(TEST.parent))
from build import (INF_NAMES, OUT, PAD, one_architecture, recover_and_sweep, SOURCES, compile_step, kit, msvc_paths,
                   output_dir, run, tool_env)

HOST = TEST / "host"
MODEL = re.compile(r"%([a-z0-9_]+)%\s*=\s*RDCUPAD\s*,\s*(USB\\RDCUPAD_360\s*,\s*)?(USB\\VID_[0-9a-f]{4}&PID_[0-9a-f]{4})",
                   re.IGNORECASE | re.ASCII)
X360C = """
045E:028E 046D:C242 0738:CB02 0738:4716 0738:4718 0738:4726
0738:4728 0738:4736 0738:4738 0738:A728 1BAD:F028 1BAD:F029 1BAD:F039
0F0D:000A 0F0D:000B 0F0D:000C 0F0D:000D 0F0D:000F 0F0D:0016 0F0D:0031
1BAD:F500 1BAD:F501 1BAD:F502 1BAD:F504 1BAD:F506
"""
MANIFEST = b"""<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity type="win32" name="RdcUsb.HostTest" version="1.0.0.0" processorArchitecture="*"/>
  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">
    <security>
      <requestedPrivileges>
        <requestedExecutionLevel level="asInvoker" uiAccess="false"/>
      </requestedPrivileges>
    </security>
  </trustInfo>
</assembly>
"""

PORTABLE_MUTANTS = (
    ('y-sign', "a wired pad's Y not turned over", 'rdcupdxu.c',
     'pad->LY = Inv(Le16(data + 8));',
     'pad->LY = Le16(data + 8);'),
    ('short-packet', 'a short packet read past its end', 'rdcupdxu.c',
     'if (len < XUSB_MIN || data[0] != 0x00)',
     '(void)len;\r\n    if (data[0] != 0x00)'),
    ('no-pad-data', "a receiver's data taken with no pad in the slot", 'rdcupdxu.c',
     '    if (!pad->Present)\r\n        return ev;      /* Linux drops data while no input device exists */\r\n',
     ''),
    ('ack-seq', "the Guide acknowledgement without the pad's sequence number", 'rdcupdgi.c',
     'ack[2] = data[2];',
     ''),
    ('guide-lost', 'Guide let go by an input report', 'rdcupdgi.c',
     'b = (XU16)(pad->Buttons & XP_B_GUIDE);',
     'b = 0;'),
    ('xid-black-white', 'an original Xbox pad with Black and White exchanged', 'rdcupdid.c',
     'if (data[8]) b |= XP_B_RB;',
     'if (data[8]) b |= XP_B_LB;'),
    ('xid-short', 'a short original Xbox report read past its end', 'rdcupdid.c',
     'if (len < XID_LEN || data[0] != 0x00)',
     '(void)len;\r\n    if (data[0] != 0x00)'),
    ('xid-subclass', 'any class 0x58 interface taken for an original Xbox pad', 'rdcupdcf.c',
     'f->Class == 0x58 && f->SubClass == 0x42 &&',
     'f->Class == 0x58 &&'),
    ('ds3-cross', 'a DualShock 3 with cross and circle exchanged', 'rdcupds3.c',
     'if (k & 0x40) b |= XP_B_A;',
     'if (k & 0x40) b |= XP_B_B;'),
    ('ds3-rumble', 'a start report that runs a motor', 'rdcupds3.c',
     'out[1] = 0xFF;',
     'out[1] = 0xFF;\r\n    out[2] = 0xFF;'),
    ('hid-any', 'any HID interface taken for a pad', 'rdcupdcf.c',
     'return f->Class == 0x03 && XP_FAM_IS_HID(hidFam);',
     '(void)hidFam;\r\n    return f->Class == 0x03;'),
    ('hid-composite', 'a second interface taken with a pad known by its ids', 'rdcupdcf.c',
     'if (XP_FAM_IS_HID(hidFam) && out->NumInterfaces != 1)',
     'if (XP_FAM_IS_HID(hidFam) && out->NumInterfaces > XP_MAX_IF)'),
    ('ns-face', 'Switch face buttons taken by label, not place', 'rdcupdns.c',
     'if (k & 0x04) b |= XP_B_A;',
     'if (k & 0x04) b |= XP_B_B;'),
    ('ns-y-sign', "a Switch stick's Y not turned over", 'rdcupdns.c',
     'pad->LY = (XS16)~Stick12(y, &ns->Axis[1]);',
     'pad->LY = Stick12(y, &ns->Axis[1]);'),
    ('ns-magic', "a user calibration without its magic taken", 'rdcupdns.c',
     'if (data[31] == 0xB2 && data[32] == 0xA1)',
     'if (data[31] == 0xB2 || data[31] == 0)'),
    ('ns-no-resend', 'a lost Switch answer never asked for again', 'rdcupdns.c',
     'ns->Send |= NS_S_CMD;\r\n        return;',
     'return;'),
    ('ns-optional', 'a pad held back for good by an unanswered calibration read', 'rdcupdns.c',
     'case NS_FACTORY: Advance(ns, NS_USER, NS_S_CMD); break;',
     'case NS_FACTORY: ns->Send |= NS_S_CMD; break;'),
    ('ns-address', "another address's flash answer taken", 'rdcupdns.c',
     'data[17] == 0 && data[18] == 0 &&',
     ''),
    ('ns-keep-usb', 'the pad not told to stay on USB', 'rdcupdns.c',
     'NS_S_NOTIMEOUT | NS_S_FACTORY',
     'NS_S_FACTORY'),
    ('init-pid', "another pad's start packet sent", 'rdcupdgi.c',
     'if (p->Pid != 0 && p->Pid != pid)\r\n            continue;',
     '(void)pid;'),
    ('family', 'a pad given another family', 'rdcupddt.c',
     '{ 0x2DC8, 0x3106, XP_FAM_X360,',
     '{ 0x2DC8, 0x3106, XP_FAM_GIP,'),
    ('composite', 'a device with a standard-class function taken whole', 'rdcupdcf.c',
     '!IsHidPad(cur, hidFam))\r\n                out->AllVendor = 0;',
     '!IsHidPad(cur, hidFam))\r\n                out->AllVendor = 1;'),
    ('alternates', 'an alternate setting taken for an interface', 'rdcupdcf.c',
     'if (d[3] != 0) {',
     'if (d[3] == 99) {'),
    ('subset', 'the fallback selection listing every interface', 'rdcupdcf.c',
     'if (drivenOnly && !driven)\r\n            continue;',
     '(void)drivenOnly;\r\n        (void)driven;'),
    ('axis-range', 'a 16-bit axis that Windows 98 SE reads as signed', 'rdcupdrp.c',
     'Put(&b, 0x26); Put(&b, 0xFF); Put(&b, 0x7F);',
     'Put(&b, 0x26); Put(&b, 0xFF); Put(&b, 0xFF);'),
    ('axis-half', 'an axis value past its range', 'rdcupdrp.c',
     'v >>= 1;',
     ''),
    ('rx-on-9x', 'Rx and Ry on Windows 98 SE and ME', 'rdcupdrp.c',
     'Win9xUsages(usage, n);',
     'Win9xUsages(usage, 0);'),
    ('guide-off', 'a button counted that the options left out', 'rdcupdrp.c',
     'lay->NumButtons = 10 + (opt->GuideButton ? 1 : 0)',
     'lay->NumButtons = 11'),
)

FRONT_MUTANTS = (
    ('ds3-one-request', 'only the first feature report read from a DualShock 3', 'rdcupdub.c',
     'if (dev->CtlStep == 1) {',
     'if (dev->CtlStep == 0) {'),
    ('ds3-stop-chain', 'a DualShock 3 request sent on while stopping', 'rdcupdub.c',
     'if (dev->Family == XP_FAM_DS3 && !dev->Stopping && !dev->PoweredDown) {',
     'if (dev->Family == XP_FAM_DS3) {'),
    ('xid-guide', 'an original Xbox pad reporting a Guide button it has not', 'rdcupdub.c',
     'dev->Flags |= XP_F_NOGUIDE;',
     ';'),
    ('ns-no-handshake', 'the start not doing the Switch handshake', 'rdcupdub.c',
     'NsHandshake(dev, &dev->Chan[0]);',
     ';'),
    ('ns-streaming', 'a streaming Switch pad given too few reads to skip a step', 'rdcupdub.c',
     'turn < 128',
     'turn < 40'),
    ('ns-out-lost', 'a failed Switch start packet not sent again', 'rdcupdub.c',
     'for (k = 0; k < 3; k++)',
     'for (k = 0; k < 1; k++)'),
    ('ns-resume', 'a Switch pad not started again after D0', 'rdcupdub.c',
     'XpNsIdle(&ch->Ns);',
     ';'),
    ('ns-no-next', "the handshake not moved on from the input path", 'rdcupdub.c',
     'while ((n = XpNsNext(&ch->Ns, led)) != 0) {',
     'while ((n = 0) != 0) {'),
    ('ds3-no-led', 'the LED report never sent', 'rdcupdub.c',
     'sendLed = TRUE;',
     ';'),
    ('xid-not-parsed', 'an original Xbox report left undecoded', 'rdcupdub.c',
     'ev = XpXidParse(x->Buf, len, &ch->Pad);',
     'ev = 0;'),
    ('interrupt-input-bytes', 'the trace adds a packet dump to the length', 'rdcupdub.c',
     'XPT("in-len", x->Urb.Int.TransferBufferLength, 0, 0);',
     'XPT("in-len", x->Urb.Int.TransferBufferLength, 0, 0); XPTB("in", x->Buf, len > 24 ? 24 : len);'),
    ('power-not-drained', 'C1, a power-down sent with transfers in the USB stack', 'rdcupdmd.c',
     'return XpUsbPowerDown(dev, irp);',
     'dev->PoweredDown = TRUE;'),
    ('power-no-wait', 'C1, the wait left out', 'rdcupdub.c',
     'KeWaitForSingleObject(&dev->PowerIdle, Executive, KernelMode, FALSE, NULL);',
     ''),
    ('power-not-held', 'C1, the IRP sent before the last transfer ends', 'rdcupdub.c',
     'if (left <= (dev->Bias ? 1 : 0)) {',
     'if (1) {'),
    ('power-count', 'C1, a transfer taken for the bias while stopping', 'rdcupdub.c',
     '(dev->Bias ? 1 : 0)',
     '1'),
    ('lost-cancel', 'C1, a cancel lost before the transfer is set up', 'rdcupdub.c',
     '(x->Busy && (dev->Stopping',
     '(0 && (dev->Stopping'),
    ('start-unwind', 'C2, the configuration left selected', 'rdcupdub.c',
     '        if (dev->ConfigHandle) {',
     '        if (0) {'),
    ('deactivate-polls', 'C3, polling that goes on', 'rdcupdub.c',
     'CancelTransfers(dev, FALSE);',
     ''),
    ('deactivate-reads', 'C3, queued reads kept', 'rdcupdub.c',
     'XpFailReads(dev, STATUS_CANCELLED);',
     ''),
    ('activate', 'C3, polling not resumed', 'rdcupdmd.c',
     'XpUsbActivate(dev, TRUE);',
     ''),
    ('activate-early', 'C3, activated while the cancels are under way', 'rdcupdub.c',
     '(status != STATUS_CANCELLED || x->Cancelled)',
     '(status != STATUS_CANCELLED)'),
    ('cancel-ignored', "C3, another's cancel taken for the driver's own", 'rdcupdub.c',
     '(status != STATUS_CANCELLED || x->Cancelled)',
     '(1)'),
    ('first-edition-axes', 'five axes on Windows 98 First Edition', 'rdcupdmd.c',
     'dev->Options.FourAxes = dev->Options.Win9x && FirstEdition();',
     'dev->Options.FourAxes = 0;'),
    ('wdm-version-again', 'record 0021, Win9x taken from the WDM version again', 'rdcupdmd.c',
     'dev->Options.Win9x = RdcuPlatIsVmm() ? 1 : 0;',
     'dev->Options.Win9x = IoIsWdmVersionAvailable(1, 0x10) ? 0 : 1;'),
)

# The joystick bridge of record 0037, checked by rdcupbrt.c.
BRIDGE_MUTANTS = (
    ('br-usages', "the desktop usages kept, so 98 SE's mapping is lost", 'rdcupbrc.c',
     'o.Win9x = 1;', 'o.Win9x = 0;'),
    ('br-scale', 'an axis left at half range', 'rdcupbrc.c',
     'return (v * 65535UL) / 32767UL;', 'return v;'),
    ('br-pov', 'the hat in eighths, not degrees', 'rdcupbrc.c',
     'hat * 4500UL', 'hat * 1UL'),
    ('br-slot-kept', 'a removed pad still shown', 'rdcupbrc.c',
     'br->Pad[i].Present = 0;', ''),
    ('br-slot-full', 'a fifth pad taking the first slot', 'rdcupbrc.c',
     'if (i < 0)\r\n            return -1;', 'if (i < 0)\r\n            i = 0;'),
    ('br-empty-channel', "a receiver's empty channel given a slot", 'rdcupbrc.c',
     'if (!present) {', 'if (!present && SlotOf(keys, key) >= 0) {'),
    ('br-caps-size', 'JOYCAPS written past the size asked', 'rdcupjoy.c',
     'size < sizeof(caps) ? size : sizeof(caps)', 'sizeof(caps)'),
    ('br-absent', 'an empty slot answered as a pad', 'rdcupjoy.c',
     'return pad->Present != 0;', 'return TRUE;'),
    ('br-device', 'the device number off by one', 'rdcupjoy.c',
     'return GetPos((DWORD)id - 1,', 'return GetPos((DWORD)id & 1,'),
    ('br-buttons4', 'more than four buttons in JOYINFO', 'rdcupjoy.c',
     '(pad.Joy.Buttons & 0x0F)', 'pad.Joy.Buttons'),
    ('br-button-number', 'the count of buttons down as the button number', 'rdcupjoy.c',
     'if (b & 1)\r\n            break;', ''),
    ('br-pov4', 'a diagonal given to a program that asked for four directions', 'rdcupjoy.c',
     'b = b < 9000 || b > 27000 ? 0 : 18000;', ';'),
    ('br-third-pad', 'a third pad hidden behind an empty joystick', 'rdcupbrc.c',
     'XpBrRelease(br, keys, key);\r\n    XpBrFill(br, keys);', 'XpBrRelease(br, keys, key);'),
    ('br-shown-moves', 'a shown pad moved when a later one goes', 'rdcupbrc.c',
     'i < XP_BR_SHOWN; i++', 'i < XP_BR_SLOTS; i++'),
    ('hid-version', 'a HID table of another version read', 'rdcupmrg.c',
     'Get32(bytes + 4) != XP_HID_VERSION ||', ''),
    ('hid-head', 'a head larger than the table', 'rdcupmrg.c',
     '|| size < head ||', '||'),
    ('hid-max', 'a table past 2048 bytes read', 'rdcupmrg.c',
     'size > XP_HID_TABLE_MAX || ', ''),
    ('hid-got', 'a table read past the bytes given', 'rdcupmrg.c',
     'size > got || ', ''),
    ('hid-align', 'sizes that are not multiples of four taken', 'rdcupmrg.c',
     '(head & 3) || (entry & 3) ||', '0 ||'),
    ('hid-count', 'a table of fewer than four entries read', 'rdcupmrg.c',
     'payload / entry < XP_HID_PADS', 'payload / entry < XP_HID_PADS - 1'),
    ('hid-present', 'any nonzero Present taken for a pad', 'rdcupmrg.c',
     'if (out[i].Present != 1)', 'if (!out[i].Present)'),
    ('hid-passthrough', 'pads renumbered before any HID pad', 'rdcupmrg.c',
     'if (!m->Mixed) {', 'if (0) {'),
    ('hid-moves', 'a HID pad moved by a new Xbox pad', 'rdcupmrg.c',
     'n = Free(m, i);\r\n        if (n >= 0)', 'n = i;\r\n        if (n >= 0)'),
    ('hid-serial', 'a pad plugged anew taken for the old one', 'rdcupmrg.c',
     '&& hid[i].Serial == id->Serial)', ')'),
    ('hid-unknown', 'numbers lost when a table does not come', 'rdcupmrg.c',
     'if (hid) {\r\n                for', 'if (!hid)\r\n                gone[n] = 1;\r\n            else {\r\n                for'),
    ('hid-follow', "the driver's move not followed", 'rdcupmrg.c',
     'id->Slot = (XU32)i;\r\n                gone[n] = 0;', ''),
    ('hid-twice', 'a pad shown twice', 'rdcupmrg.c',
     'hidSeen[i] || Claimed(old, &hid[i]))', 'hidSeen[i])'),
    ('hid-fill', 'a waiting pad left waiting', 'rdcupmrg.c',
     'Fill(m, shown, old, hid);', ';'),
    ('hid-fill-late', 'a new pad taking the number a waiting one is owed', 'rdcupmrg.c',
     '    Fill(m, shown, old, hid);\r\n', ''),
    ('hid-fill-unknown', 'a pad of a table that did not come moved into a shown number', 'rdcupmrg.c',
     '(m->Id[k].Src == XP_MERGE_HID && hid))', 'm->Id[k].Src == XP_MERGE_HID)'),
    ('hid-pov', 'a hat claimed for a pad with none', 'rdcupjoy.c',
     'j->Axes & XP_JOY_HASPOV ?', '1 ?'),
)


# The attribute mark of record 0037, section 8.5, checked by rdcupdwt.c's bridge build.
MARK_MUTANTS = (
    ('mark-lost', 'the bridge image unmarked', 'rdcupdmd.c',
     'a->Reserved[0] = 0x4452;', ''),
    ('mark-other', 'another mark than the stand-in reads', 'rdcupdmd.c',
     'a->Reserved[1] = 0x5042;', 'a->Reserved[1] = 0x4250;'),
)


# The start's own thread on NT (record 0037, section 3), checked by rdcupbst.c.
START_MUTANTS = (
    ('start-no-thread', "a start on the caller's own stack", 'rdcupbrk.c',
     'return BrStart(device, irp);', ';'),
    ('start-thread-95', 'a thread where the stack is not short', 'rdcupbrk.c',
     's->MinorFunction == IRP_MN_START_DEVICE && RdcuPlatIsNt()',
     's->MinorFunction == IRP_MN_START_DEVICE'),
    ('start-thread-all', 'a thread for every Plug and Play request', 'rdcupbrk.c',
     's->MajorFunction == IRP_MJ_PNP && s->MinorFunction == IRP_MN_START_DEVICE',
     's->MajorFunction == IRP_MJ_PNP'),
    ('start-not-completed', 'a start with no thread left without an answer', 'rdcupbrk.c',
     'irp->IoStatus.Information = 0;\r\n        IoCompleteRequest(irp, IO_NO_INCREMENT);',
     ''),
    ('start-status', "the class driver's answer lost", 'rdcupbrk.c',
     'return start.Status;', 'return STATUS_SUCCESS;'),
    ('start-no-wait', "the start's own memory left while the thread uses it", 'rdcupbrk.c',
     'KeWaitForSingleObject(&start.Done, Executive, KernelMode, FALSE, NULL);', ''),
    ('live-withheld', 'live data on Terminal Server', 'rdcupbrk.c', '    if (BrWithhold) {', '    if (0) {'),
    ('live-absent', 'a row for an empty slot', 'rdcupbrk.c',
     'if (!table.Pad[i].Present)', 'if (0)'),
    ('live-axes', 'an axis the pad has not', 'rdcupbrk.c', '<< 2));', '<< 1));'),
    ('live-level', 'live data asked for at a raised level', 'rdcupbrk.c',
     'if (KeGetCurrentIrql() != PASSIVE_LEVEL) {', 'if (0) {'),
    ('live-level-apc', 'live data asked for at APC_LEVEL', 'rdcupbrk.c',
     'if (KeGetCurrentIrql() != PASSIVE_LEVEL) {', 'if (KeGetCurrentIrql() > PASSIVE_LEVEL + 1) {'),
    ('live-level-late', 'the level looked at after the pads were read', 'rdcupbrk.c',
     'if (KeGetCurrentIrql() != PASSIVE_LEVEL) {',
     'if (BrLive((UCHAR *)irp->AssociatedIrp.SystemBuffer, s->Parameters.DeviceIoControl.OutputBufferLength), '
     'KeGetCurrentIrql() != PASSIVE_LEVEL) {'),
    ('live-size', 'an answer in a buffer without room', 'rdcupbrk.c',
     'irp->IoStatus.Information ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL', 'STATUS_SUCCESS'),
    ('start-not-kept', 'a thread in an image that may be unloaded', 'rdcupbrk.c',
     'if (BrKept)\r\n        status', 'status'),
)


INF_MUTANTS = (
    ('inf-id-missing', 'rdcupad9.inf',
     '%GIP%=RDCUPAD,USB\\VID_366C&PID_0005\r\n',
     ''),
    ('inf-receiver-gone-2000', 'rdcupad2.inf',
     '%X360W%=RDCUPAD,USB\\VID_045E&PID_0719\r\n',
     ''),
    ('inf-xid-id-missing', 'rdcupadx.inf',
     '%XID%=RDCUPAD,USB\\VID_045E&PID_0289\r\n',
     ''),
    ('inf-x360c-id-missing', 'rdcupad9.inf',
     '%X360%=RDCUPAD,USB\\VID_045E&PID_028E\r\n',
     ''),
    ('inf-x360c-no-row', 'rdcupad2.inf',
     '%X360%=RDCUPAD,USB\\VID_0F0D&PID_000A\r\n',
     '%X360%=RDCUPAD,USB\\VID_0F0D&PID_000A\r\n%X360%=RDCUPAD,USB\\VID_0F0D&PID_000B\r\n'),
    ('inf-2000-inf-on-xp', 'rdcupad2.inf',
     '[Models.NTx86.5.1]\r\n',
     '[Models.NTx86.5.1]\r\n%X360%=RDCUPAD,USB\\VID_045E&PID_028E\r\n'),
    ('inf-2000-inf-undecorated-manufacturer', 'rdcupad2.inf',
     '%Provider%=Models,NTx86.5.1,NTamd64.5.2\r\n',
     '%Provider%=Models\r\n'),
    ('inf-xp-version-floor', 'rdcupadx.inf',
     '%Provider%=Models,NTx86,NTamd64\r\n',
     '%Provider%=Models,NTx86.6.0,NTamd64\r\n'),
    ('inf-360-pad-ahead-of-microsoft', 'rdcupadx.inf',
     '[Models.NTx86]\r\n%X360%=RDCUPAD,USB\\RDCUPAD_360,USB\\VID_0079&PID_18D4\r\n',
     '[Models.NTx86]\r\n%X360%=RDCUPAD,USB\\VID_0079&PID_18D4\r\n'),
)


def host_build(directory, front, optimization, replacement=None):
    """front: False the portable cores, True the USB front end, "marked" the same as the pad image
    with a bridge builds it, "bridge" and "start" record 0037's parts."""
    directory.mkdir(exist_ok=True)
    start = front == "start"
    bridge = front == "bridge"
    marked = front == "marked"
    front = front is True or marked
    name = "rdcupbst" if start else "rdcupbrt" if bridge else "rdcupdwt" if front else "rdcupdts"
    exe = directory / (name + ".exe")
    sources = [HOST / (name + ".c")]
    included = "rdcupbrk.c" if start else "rdcupjoy.c" if bridge else None
    if replacement and replacement.name == included:
        # The test includes this source: give it the altered one.
        altered = directory / (name + ".c")
        altered.write_bytes(sources[0].read_bytes().replace(
            f'"../../{included}"'.encode("ascii"), f'"{replacement.as_posix()}"'.encode("ascii")))
        sources = [altered]
    includes = [HOST / "padwdm", PAD, HOST, PAD.parents[1] / "include"] if front or start else [PAD, HOST]
    names = (("rdcupdmd", *SOURCES) if front else ("rdcupbrc", "rdcupmrg", *SOURCES) if bridge
             else ("rdcupbrc", "../../core/status/rdchlive", *SOURCES) if start else SOURCES)
    sources.extend(replacement if replacement and replacement.stem == stem
                   else PAD / (stem + ".c") for stem in names)
    if front:
        # The harness supplies the trace functions, so the wrapper performs no port I/O.
        usb = replacement if replacement and replacement.stem == "rdcupdub" else PAD / "rdcupdub.c"
        wrapper = directory / "pad-usb-trace.c"
        wrapper.write_bytes(f'#define XP_TRACE_E9\r\n#include "{usb.as_posix()}"\r\n'.encode("ascii"))
        platform = replacement if replacement and replacement.stem == "rdcuplat" else PAD / "rdcuplat.c"
        sources.extend((wrapper, platform))

    manifest = directory / "host-test.manifest"
    manifest.write_bytes(MANIFEST.replace(b"\n", b"\r\n"))
    rc = directory / "host-test.rc"
    rc.write_bytes(b'1 24 "host-test.manifest"\r\n')
    resource = directory / "host-test.res"
    if optimization:
        vc, common = msvc_paths()
        bin_dir = vc / "BIN"
        env = tool_env(directory, bin_dir, common,
                       includes=[vc / "Include"], libraries=[vc / "Lib"])
        compile_step([common / "RC.EXE", f"/i{directory}", f"/fo{resource}", rc], directory, env)
        obj = directory / "host-test-res.obj"
        compile_step([bin_dir / "CVTRES.EXE", "/nologo", "/machine:IX86",
                      f"/out:{obj}", resource], directory, env)
        warn = ["/W3", "/DRDCU_PLAT_HOST", *(["/DXP_WITH_BRIDGE"] if marked else [])] if front else ["/W3"] if bridge or start else ["/W4"]
        compile_step([bin_dir / "CL.EXE", "/nologo", "/WX", *warn, optimization,
                      *[f"/I{inc}" for inc in includes], f"/Fe{exe}", "/Fo.\\", *sources,
                      "/link", obj, *(["winmm.lib"] if bridge else [])],
                     directory, env, strict=True, retry=True)
    else:
        watcom = kit("WATCOM", "watcom")
        bin_dir = watcom / "binnt64"
        if not (bin_dir / "wcl386.exe").is_file():
            bin_dir = watcom / "binnt"
        env = tool_env(directory, bin_dir, includes=[watcom / "h", watcom / "h/nt"])
        env["WATCOM"] = str(watcom)
        compile_step([bin_dir / "wrc.exe", "-q", "-r", "-bt=nt", f"-i={directory}",
                      f"-fo={resource}", rc], directory, env)
        warn = ["-w3", "-dRDCU_PLAT_HOST", *(["-dXP_WITH_BRIDGE"] if marked else [])] if front else ["-w3"] if start else ["-wx"]
        compile_step([bin_dir / "wcl386.exe", "-zq", *warn, "-we", "-bt=nt",
                      *[f"-i={inc}" for inc in includes], f"-fe={exe}", "-fo=.\\",
                      *sources, resource, *(["winmm.lib"] if bridge else [])],
                     directory, env, strict=True)

    with pefile.PE(str(exe)) as pe:
        for kind in pe.DIRECTORY_ENTRY_RESOURCE.entries:
            if kind.id == 24:
                for entry in kind.directory.entries:
                    if entry.id == 1 and any(
                        b'level="asInvoker"' in pe.get_data(lang.data.struct.OffsetToData,
                                                           lang.data.struct.Size)
                        for lang in entry.directory.entries
                    ):
                        return exe, env
    raise ValueError(f"{exe}: missing asInvoker manifest")


def device_ids(exe, env):
    want = {}
    for family in ("X360", "X360W", "GIP", "XID", "DS3", "NSPRO", "X360C"):
        result = run([exe, "ids", family.lower()], exe.parent, env)
        if result.returncode:
            raise ValueError(f"{exe.name} ids {family.lower()} failed\n{result.stdout}")
        want[family] = [line.strip().upper() for line in result.stdout.splitlines() if line.strip()]
    return want


def inf_sections(data, name):
    if any(byte > 0x7e or (byte < 0x20 and byte not in (9, 10, 13)) for byte in data):
        raise ValueError(f"{name} is not plain ASCII")
    sections = {}
    section = None
    for line in data.decode("ascii").splitlines():
        line = line.strip()
        if not line or line.startswith(";"):
            continue
        if re.fullmatch(r"\[.+\]", line):
            section = line[1:-1].lower()
            if section in sections:
                raise ValueError(f"{name}: repeated section [{section}]")
            sections[section] = []
        elif section is not None:
            sections[section].append(line)
    return sections


def same_ids(got, expected, label):
    if sorted(got) != sorted(expected):
        missing = " ".join(sorted(set(expected) - set(got)))
        extra = " ".join(sorted(set(got) - set(expected)))
        raise ValueError(f"{label}: missing [{missing}] extra [{extra}]")


def check_infs(infs, want):
    nt = ("rdcupad.nt", "rdcupad.nt.services", "rdcupad.service", "rdcupad.copy")
    legacy = ("rdcupad", "rdcupad.copy", "rdcupad.addreg")
    families = ("X360", "X360W", "GIP", "XID", "DS3", "NSPRO")
    profiles = (
        (("models",), families, legacy),
        (("models",), families, nt),
        (("models.ntx86", "models.ntamd64"), families, nt),
    )
    for name, (models, allowed, installs) in zip(INF_NAMES, profiles):
        sections = inf_sections(infs[name], name)
        for section in (*models, *installs):
            if section not in sections:
                raise ValueError(f"{name}: missing [{section}]")
        for section in models:
            label = f"{name} [{section}]"
            seen = set()
            found = {family: [] for family in allowed}
            for line in sections[section]:
                match = MODEL.fullmatch(line)
                if not match:
                    raise ValueError(f"{label}: unexpected line {line}")
                family, device = match.group(1).upper(), match.group(3).upper()
                # XP and later: the 360 pads are compatible ids alone, so Microsoft's driver ranks
                # ahead; every other line, and every line of the other INFs, names a hardware id.
                if bool(match.group(2)) != (name == "rdcupadx.inf" and family in ("X360", "X360W")):
                    raise ValueError(f"{label}: wrong form for {family} {device}")
                if family not in found:
                    raise ValueError(f"{label}: family {family} is not served here")
                if device in seen:
                    raise ValueError(f"{label}: {device} repeats")
                seen.add(device)
                found[family].append(device)
            for family in allowed:
                same_ids(found[family], want[family], f"{label} {family}")
        if name == "rdcupadx.inf":
            # No version floor: XP and every later system, both architectures.
            if sections.get("manufacturer") != ["%Provider%=Models,NTx86,NTamd64"]:
                raise ValueError(f"{name}: [Manufacturer] is not the form for XP and later")
            for arch, keep, other in (("x86", "ntx86", "ntamd64"), ("amd64", "ntamd64", "ntx86")):
                split = inf_sections(one_architecture(infs[name], arch), name)
                arch_tag = "NTx86" if arch == "x86" else "NTamd64"
                tags = ",".join((arch_tag, arch_tag + ".6.0", arch_tag + ".6.2"))
                if (any(section.startswith(f"models.{other}") for section in split) or
                        split["manufacturer"] != ["%Provider%=Models," + tags]):
                    raise ValueError(f"{name}: the {arch} folder's INF keeps the other architecture")
                if split[f"models.{keep}"] != sections[f"models.{keep}"]:
                    raise ValueError(f"{name}: the {arch} folder's INF lost models")
                # Vista and 7: of the 360 lines Microsoft's ids alone; Windows 8 and later: none.
                every = [MODEL.fullmatch(line) for line in sections[f"models.{keep}"]]
                for version, kept in ((".6.0", "USB\\VID_045E&"), (".6.2", None)):
                    want_lines = [m.group(0) for m in every if m.group(1).upper() not in ("X360", "X360W")
                                  or kept and m.group(3).upper().startswith(kept)
                                  and not m.group(3).upper().endswith("&PID_028F")]
                    if split.get(f"models.{keep}{version}") != want_lines:
                        raise ValueError(f"{name}: models{version} of {arch} are not as expected")
        if name == "rdcupad2.inf":
            # Only Windows 2000 reads [Models]; XP and later find these decorated ones, which serve nothing.
            for section in ("models.ntx86.5.1", "models.ntamd64.5.2"):
                if section not in sections:
                    raise ValueError(f"{name}: missing [{section}]")
                if sections[section]:
                    raise ValueError(f"{name} [{section}]: not empty, Windows XP or later would take it")
            if sections.get("manufacturer") != ["%Provider%=Models,NTx86.5.1,NTamd64.5.2"]:
                raise ValueError(f"{name}: [Manufacturer] is not the 2000-only form")
        if " ".join(sections.get("sourcedisksfiles", ())).lower() != "rdcupad.sys=1":
            raise ValueError(f"{name}: invalid SourceDisksFiles")

    x360c = [rf"USB\VID_{vid}&PID_{pid}" for vid, pid in
             (pair.split(":") for pair in X360C.split())]
    if len(set(x360c)) != 25:
        raise ValueError("expected 25 unique x360c IDs")
    same_ids(want["X360C"], x360c, "x360c list against rdcupddt.c")
    claimed = len(set(x360c).intersection(want["X360"]))
    if claimed != 19:
        raise ValueError(f"expected 19 claimed x360c IDs, found {claimed}")


def simulator(output, required):
    bin_dir = kit("WINDDK71DIR", "WinDDK71") / "bin/x86/amd64"
    compiler = bin_dir / "cl.exe"
    if not compiler.is_file():
        print("SKIP simulator: WDK 7.1 not found (set WINDDK71DIR)")
        return not required
    directory = output / "sim"
    directory.mkdir()
    env = tool_env(directory, bin_dir)
    objects = []
    for name in SOURCES:
        obj = directory / (name + ".obj")
        compile_step([compiler, "/nologo", "/c", "/O2", "/W3", "/WX", "/GS-", "/Zl",
                      f"/Fo{obj}", PAD / (name + ".c")], directory, env, strict=True)
        objects.append(obj)
    exports = ("XpX360Parse", "XpX360wParse", "XpXidParse", "XpDs3Parse", "XpDs3Out", "XpNsReset", "XpNsStart", "XpNsNext", "XpNsParse", "XpParseConfigFor", "XpGipParse", "XpGipNextInit",
               "XpParseConfig", "XpX360Led", "XpX360wLed", "XpX360wPresence",
               "XpLedForPlayer", "XpFindDevice", "XpPadReset")
    dll = directory / "rdcupdco.dll"
    compile_step([bin_dir / "link.exe", "/nologo", "/WX", "/DLL", "/NOENTRY",
                  "/NODEFAULTLIB", "/MACHINE:X64", f"/OUT:{dll}",
                  *[f"/EXPORT:{name}" for name in exports], *objects],
                 directory, env, strict=True)
    env["RDCUPAD_DLL"] = str(dll)
    result = run([sys.executable, "-I", "-B", TEST / "sim/rdcupdsm.py"], directory, env)
    print(result.stdout.rstrip())
    return result.returncode == 0 and bool(re.search(r"^OK", result.stdout, re.M))


ERRORS = (OSError, ValueError, struct.error, pefile.PEFormatError, subprocess.SubprocessError)


def source_mutant(output, front, mutant):
    name, rule, file, old, new = mutant
    directory = output / ("mutant-" + name)
    directory.mkdir()
    try:
        content = (PAD / file).read_bytes()
        fragment = old.encode("ascii")
        first = content.find(fragment)
        if first < 0 or content.find(fragment, first + 1) >= 0:
            raise ValueError(f"expected one fragment in {file}")
        replacement = directory / file
        replacement.write_bytes(content.replace(fragment, new.encode("ascii"), 1))
        exe, env = host_build(directory, front, "/Od", replacement)
        result = run([exe], directory, env)
        match = re.search(r"^FAIL .*:\d+: .*", result.stdout, re.M)
        # Status 1 is the fixture's own failure; a fault is no reading, whatever
        # it had printed before.
        if result.returncode != 1 or not match:
            raise ValueError(f"NOT CAUGHT (exit {result.returncode})\n{result.stdout.rstrip()}")
        return True, f"mutant {name} ({rule}): caught, {match[0]}"
    except ERRORS as error:
        return False, f"mutant {name} ({rule}): {error}"


def check_mutants(output, jobs, infs, want):
    cases = [(False, case) for case in PORTABLE_MUTANTS]
    cases.extend((True, case) for case in FRONT_MUTANTS)
    cases.extend(("bridge", case) for case in BRIDGE_MUTANTS)
    cases.extend(("marked", case) for case in MARK_MUTANTS)
    cases.extend(("start", case) for case in START_MUTANTS)
    caught = 0
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(source_mutant, output, front, case) for front, case in cases]
        for future in futures:
            ok, message = future.result()
            print(message)
            caught += ok
    print(f"mutants: {caught} of {len(cases)} caught")

    inf_caught = 0
    for name, file, old, new in INF_MUTANTS:
        altered = infs.copy()
        fragment = old.encode("ascii")
        # The XP INF has the same line in both architecture sections.
        expected = 2 if name in ("inf-360-pad-on-xp", "inf-xid-id-missing") else 1
        if altered[file].count(fragment) != expected:
            print(f"mutant {name}: its fragment is not in {file} {expected} time(s)")
            continue
        altered[file] = altered[file].replace(fragment, new.encode("ascii"))
        try:
            check_infs(altered, want)
        except ValueError as error:
            inf_caught += 1
            print(f"mutant {name}: caught, {error}")
        else:
            print(f"mutant {name}: NOT CAUGHT")
    print(f"altered INFs: {inf_caught} of {len(INF_MUTANTS)} caught")
    return caught == len(cases) and inf_caught == len(INF_MUTANTS)


def check_recover(scratch):
    """The sweep of abandoned build folders: a lone earlier folder comes back; one that cannot is kept."""
    root = scratch / "recover"
    for part in ("restore", "locked"):
        (root / part / ".x86-old-1").mkdir(parents=True)
        (root / part / ".x86-old-1" / "rdcupad.sys").write_bytes(b"old")
        (root / part / ".x86-new-2").mkdir()
        (root / part / ".tools-old-3").mkdir()
    recover_and_sweep(root / "restore", ["x86"])
    if (root / "restore" / "x86" / "rdcupad.sys").read_bytes() != b"old" or list((root / "restore").glob(".*")):
        raise ValueError("recover: the earlier folder was not put back, or abandoned ones were left")
    with open(root / "locked" / ".x86-old-1" / "rdcupad.sys", "rb"):
        kept = recover_and_sweep(root / "locked", ["x86"])
    folder = root / "locked" / ".x86-old-1"
    if folder not in kept or not (folder / "rdcupad.sys").exists() or (root / "locked" / "x86").exists():
        raise ValueError("recover: a folder that could not be restored was swept away")
    if (root / "locked" / ".x86-new-2").exists() or (root / "locked" / ".tools-old-3").exists():
        raise ValueError("recover: other abandoned folders were not swept")
    print("recover: a lone earlier folder is restored, one that cannot be is kept out of the sweep")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=OUT / "host/pad-test")
    parser.add_argument("--no-mutants", action="store_true")
    parser.add_argument("--require-sim", action="store_true")
    parser.add_argument("--jobs", type=int, default=max(1, min(4, (os.cpu_count() or 1) // 2)))
    args = parser.parse_args()
    if args.jobs < 1:
        parser.error("--jobs must be positive")
    try:
        output = Path(mkdtemp(prefix="run-", dir=output_dir(args.out)))
        print(f"padtest output: {output}", flush=True)
        ids_runner = None
        passed = True
        for front in (False, True, "marked", "bridge", "start"):
            for compiler, optimization in (("msvc6", "/Od"), ("msvc6", "/O2"), ("ow2", "")):
                name = "rdcupbst" if front == "start" else "rdcupbrt" if front == "bridge" else "rdcupdwt" if front else "rdcupdts"
                label = f"{name} {compiler} {optimization}".rstrip() + (" bridge image" if front == "marked" else "")
                directory = output / (name + ("-marked" if front == "marked" else "") + "-" + compiler
                                      + optimization.lstrip("/"))
                try:
                    exe, env = host_build(directory, front, optimization)
                    result = run([exe], directory, env)
                    if result.returncode or not re.search(r"^PASS: \d+ checks, 0 failures$",
                                                          result.stdout, re.M):
                        raise ValueError(f"exit {result.returncode}\n{result.stdout.rstrip()}")
                    print(f"{label}: {result.stdout.strip()}")
                    if front is False and optimization:
                        ids_runner = exe, env
                except ERRORS as error:
                    passed = False
                    print(f"{label}: FAIL {error}", file=sys.stderr)
        if ids_runner is not None:
            try:
                want = device_ids(*ids_runner)
                infs = {name: (PAD / name).read_bytes() for name in INF_NAMES}
                check_infs(infs, want)
                print("PASS INF check: all model sections match the device table, "
                      "25 x360c IDs, 19 claimed")
            except ERRORS as error:
                passed = False
                print(f"INF check: FAIL {error}", file=sys.stderr)
        try:
            check_recover(output)
        except ERRORS as error:
            passed = False
            print(f"recover: FAIL {error}", file=sys.stderr)
        if not simulator(output, args.require_sim):
            passed = False
            print("simulator: FAIL", file=sys.stderr)
        if not args.no_mutants and passed:
            passed = check_mutants(output, args.jobs, infs, want)
        return 0 if passed else 1
    except ERRORS as error:
        parser.exit(1, f"padtest.py: {error}\n")


if __name__ == "__main__":
    sys.exit(main())
