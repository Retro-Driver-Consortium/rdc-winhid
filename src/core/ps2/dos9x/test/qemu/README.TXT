src/tests/qemu - QEMU test helpers of WINUSB

synpad.c - a Synaptics PS/2 TouchPad for QEMU (the HP Mini 5103's: firmware 7.4, model 1,
two buttons of its own below the pad, no ClickPad; GitHub issue #8). It answers the
identify, the "sliced" queries, the mode byte, the advanced gesture mode, Reset / Set
Defaults (they clear only the Absolute bit of the mode byte), sends absolute packets with W
at 40 / 80 packets a second while the finger touches and one second after it lifts, and in
relative mode 3-byte packets with the firmware's tap and tap-and-drag gestures. Bytes go out
one per millisecond, only when the 8042 took the previous one. The device is opt-in: QEMU's
PS/2 mouse is unchanged without it.

Adding it to QEMU 8.2 (the source tree, then rebuild with ninja -C build qemu-system-i386):

  1. copy synpad.c to hw/input/synpad.c
  2. hw/input/meson.build: add 'synpad.c' to the CONFIG_PS2 line:
       system_ss.add(when: 'CONFIG_PS2', if_true: files('ps2.c', 'synpad.c'))
  3. the aux port hook (if the tree does not have it yet):
     include/hw/input/ps2.h, at the end before the #endif:
       extern int (*ps2_mouse_write_hook)(PS2MouseState *s, int val);
     hw/input/ps2.c, before ps2_write_mouse() and as its first statements:
       int (*ps2_mouse_write_hook)(PS2MouseState *s, int val);

       void ps2_write_mouse(PS2MouseState *s, int val)
       {
           PS2State *ps2 = PS2_DEVICE(s);

           if (ps2_mouse_write_hook && ps2_mouse_write_hook(s, val)) {
               return;
           }
           ...

Using it:

  qemu-system-i386 ... -device synpad,id=tp [,clickpad=on] [,imps=on] [,trace=on]
  QMP: qom-set /machine/peripheral/tp touch "500:400"      finger at x, y (per mille)
       qom-set /machine/peripheral/tp touch "500:400 b=1"  ... and the left button
       qom-set /machine/peripheral/tp touch "b=2"          the right button, no finger
       qom-set /machine/peripheral/tp touch ""             nothing
       qom-get /machine/peripheral/tp mode                 the mode byte (C1h: absolute,
                                                           80 packets/s, W)
  Further options: z=, w=, f= (pressure, width, fingers) in the touch string; the
  properties ident, model, caps, ext, ext0c give other Synaptics pads.

alpspad.c and alpspad_core.h - an ALPS v2 PS/2 touch pad and DualPoint stick for QEMU.
The default is the Dell Latitude D800 (E7 63 03 C8). It starts as a 3-byte mouse and
answers E6/E7/EC identification, the pass-through and hardware tap mode commands, and
the absolute-mode knock. In native mode the pad sends 6-byte frames at 40 packets/s
while touched, with a frame for release or a button change. The stick sends relative
motion in DualPoint frames, or in bare or embedded PS/2 frames on interleaved models.
Bytes go out one per millisecond, only when the 8042 took the previous one.

Adding it to QEMU 8.2: copy alpspad.c and alpspad_core.h to hw/input/, add 'alpspad.c'
to the CONFIG_PS2 line in hw/input/meson.build, and use the aux port hook above. Use
one test pad on the aux port. Without a test pad QEMU uses its usual PS/2 mouse.

Using it:

  qemu-system-i386 ... -device alpspad,id=ap[,model=63:03:c8][,trace=on][,pass-bytes=off]
  QMP: qom-set /machine/peripheral/ap touch "500:400"       finger at x, y (per mille)
       qom-set /machine/peripheral/ap touch "500:400 b=1"   ... and the left button
       qom-set /machine/peripheral/ap touch "b=2"           the right button, no finger
       qom-set /machine/peripheral/ap touch ""              release finger and buttons
       qom-set /machine/peripheral/ap touch "stick=-8:9 b=1"
                                                            stick motion and left button
       qom-get /machine/peripheral/ap mode                 0 relative, 1 absolute

  On the D800 model, send "stick=-8:9 b=1" then "500:400 b=0" to press in a
  stick frame and release in a pad frame. Send "500:400 b=1" then
  "stick=8:-9 b=0" for the reverse. These are values for the touch property.

  x and y grow to the right and down. Stick deltas are counts, with the same signs.
  Specify z= for pressure (default 60) and b= for the button mask (1 left, 2 right,
  4 middle). Back and forward are 8 and 16 on the FW_BK models. The four-button model
  uses 8/16/32/64 for its directional keys (32 shares the middle button's bit).
  Use wheel=-7 through wheel=8 on the wheel model. trace=on logs commands, arguments
  and transmitted bytes. pass-bytes=off suppresses the optional three bytes after
  a pass-through switch.

  model= accepts any E7 ID from the v2 table in alpspad_core.h. Examples are
  22:02:14 (Latitude D600), 73:02:0a (plain v2), 62:02:14 (interleaved DualPoint),
  63:02:3c (wheel), 63:02:50 / 63:02:28 (FW_BK_1 / FW_BK_2), and 73:02:50
  (four-button). The v1 ID 33:02:0a and v6 ID 73:00:14 stay in relative mode.
  model=ps2 gives a plain mouse without an ALPS identification signature.
  The EC reply 88 07 90 is a placeholder. E7 supplies the model signature.

  The NT host test talpsmodel.c drives this same core through Ps2PadDetect and
  feeds its packets into Ps2PadByte and Ps2PadTick. Run src/nt/test/hosttest.py.

w3tp.py - the touchpad test with synpad (see its header): DOS with CTMOUSE (tptest.c) and
Windows 3.1 / WfW 3.11 386 Enhanced Mode (tptestw.c): pointer, both buttons alone and with a
resting finger, a tap, typing while the finger moves.

  QEMU=<qemu with synpad> CTMOUSE=<CTMOUSE.EXE> python3 src/tests/qemu/w3tp.py dos [options]
  QEMU=... python3 src/tests/qemu/w3tp.py win [options]
  QEMU=... CTMOUSE=... python3 src/tests/qemu/w3tp.py nodrv      (no WINUSB: the model)

w3msc.py, drvchk.c, drvlist.c, mkparts.py - USB disks in DOS and Windows 3.x (MANUAL.md,
"Tests"). tusbxfer.sh, wait25.asm - the generic transfer interface. uredir.py - USB devices
QEMU lacks, through usb-redir.

dev-uac.c, dev-uacx.c - USB audio and MIDI test devices for QEMU 8.2 (the USB audio tests,
uatest.py). dev-uac.c is "usb-uac" of src/nt/test/qemu/winusbnt-qemu-test.patch with the
options the format, feedback and MIDI input tests need: pfmt= / cfmt= (the playback /
capture alternate setting in s8 u8 s16 s24 s24in32 s32 float alaw mulaw), fbfmt=1|2
(10.14 / 16.16 feedback whatever the speed), ifbusage=on (UAC2 implicit feedback data
endpoint, with implicit=on), midiin=on (a MIDI IN jack and bulk IN endpoint sending a test
sequence every 2 s), and for the mixer quirk tests (uatest.py mx*): vid= / pid= (the ids of
the device the quirk is for), mixlog=on (vendor requests and class requests to units the
model lacks are accepted and logged as "uac: vendor ..." / "uac: class ..."), fcp=on (a
Focusrite Control interface: the Scarlett2 protocol of Linux mixer_scarlett2.c with its
configuration memory, logged as "uac: scarlett2 ..."), s2hw=on (its line outputs on the
front panel knob). dev-uacx.c is "usb-uacx": kind=badd (USB Audio 3.0 BADD generic I/O,
bits=24, mono=on), kind=uac3 (full USB Audio 3.0: UAC3 descriptors, cluster descriptors
through HIGH_CAPABILITY_DESCRIPTOR, power domain), and devices of the Linux quirk table:
kind=ua100 (Roland UA-100: vendor specific fixed endpoints, 4-channel playback, MIDI on
fixed endpoints, no product string), kind=yamaha (UX256: Yamaha vendor MIDI), kind=midisport
(M-Audio MidiSport 1x1: the Midiman protocol), kind=roland (an unknown Roland device:
autodetection by the F1 descriptor), kind=multi (class USB MIDI 1.0 with two cables each way:
a MIDI device per cable), kind=midi2 (USB MIDI 2.0: UMP on alternate setting 1, group terminal
blocks, endpoint / function block discovery and stream configuration; m2only=on: the MIDI
2.0 protocol only, nofb=on: a UMP 1.0 device without discovery). The comment at the top of
each file lists everything.

dev-uavnd.c is "usb-uavnd": the devices of the vendor sub-drivers of Linux sound/usb, each
answering the requests and speaking the packet layout of its Linux driver: kind=hiface (bulk
S32 with swapped halves), podxt / toneport / podx3 / variax (Line 6), caiaq (Native Instruments
Audio 4 DJ, align=0|2|3 the data alignment), ua101 (Edirol UA-101), us122l, us144mk2 (Tascam;
the feedback byte and the bit-plane bulk capture), usx2y (Tascam US-122: cold with EZ-USB
firmware, then the DSP images), 6fire (TerraTec DMX 6Fire USB: the three firmware stages with a
reconnection after each), bcd2000 (Behringer). The firmware the tests use is random data in
the right formats (uatest.py gen_fw); the model counts what arrives. See its header.

Adding them to QEMU 8.2 (the source tree, then ninja -C build qemu-system-i386):

  1. copy dev-uac.c, dev-uacx.c and dev-uavnd.c to hw/usb/
  2. hw/usb/meson.build, the CONFIG_USB_AUDIO line:
       system_ss.add(when: 'CONFIG_USB_AUDIO', if_true: files('dev-audio.c', 'dev-uac.c', 'dev-uacx.c',
                                                            'dev-uavnd.c'))

Using them:

  qemu-system-i386 ... -audiodev wav,id=snd0,path=out.wav -device qemu-xhci,id=hc
      -device usb-uac,bus=hc.0,uac=2,hs=on,pfmt=s24,midi=on,midiin=on,debug=1,audiodev=snd0
      -device usb-uacx,bus=hc.0,kind=ua100,debug=1,audiodev=snd0
      -device usb-uavnd,bus=hc.0,kind=caiaq,align=2,debug=1,audiodev=snd0

uatest.py - the USB audio / MIDI tests in DOS (AUDTEST /USB) and Windows 3.1 386 Enhanced
Mode (uatestw.c: waveOut, midiOut, midiIn through WINSOUND.DRV), see its header:

  QEMU=<qemu with the models> python3 src/tests/qemu/uatest.py --bin <build>/bin/DOS CASE ...
  python3 src/tests/qemu/uatest.py --list

wavan.py - the WAV tone analyser (a copy of WINAUDIO's src/nt/tools/wavan.py).
