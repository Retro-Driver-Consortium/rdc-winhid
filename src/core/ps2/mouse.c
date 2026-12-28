/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Relative PS/2 protocol and command transport, record 0012a D-PS-41
 * through D-PS-47. The direct and filter adapters supply controller I/O
 * while they own the route. Relative decode follows src/nt/ps2/ntps2.c.
 */
#include "mouse.h"

wh_s32 wh_ps2_send(const PS2PAD_IO *transaction, wh_u8 byte)
{
    return transaction->Send(transaction->Ctx, byte) ? WH_OK : WH_NACK;
}

wh_s32 wh_ps2_read(const PS2PAD_IO *transaction, wh_u32 budget, wh_u8 *byte)
{
    int value = transaction->Read(transaction->Ctx, budget);

    if (value < 0) return WH_TIMEOUT;
    *byte = (wh_u8)value;
    return WH_OK;
}

/* Only used on serialized recovery paths that can wait. Allow a second
   quiet window for a late status tail before expiring the transaction. */
void wh_ps2_settle_status(const PS2PAD_IO *Io, wh_u8 *missing)
{
    unsigned silent = 0;
    wh_u8 byte;

    while (*missing && silent < 2) {
        if (wh_ps2_read(Io, 50, &byte) == WH_OK) {
            (*missing)--;
            silent = 0;
        } else {
            silent++;
        }
    }
    *missing = 0;
}

wh_s32 wh_ps2_reset(const PS2PAD_IO *io, WH_PS2_RESET *result)
{
    wh_u8 byte;
    unsigned n;

    result->bat = result->id = WH_NOT_READY;
    result->device_id = 0;
    result->ack = wh_ps2_send(io, 0xFF);
    if (result->ack != WH_OK) return result->ack;

    result->bat = wh_ps2_read(io, 2500, &byte);
    if (result->bat == WH_OK && byte != 0xAA) result->bat = WH_INVALID;
    if (result->bat == WH_OK) {
        result->id = wh_ps2_read(io, 200, &byte);
        if (result->id == WH_OK) {
            if (byte == 0) {
                result->device_id = byte;
                return WH_OK;
            }
            result->id = WH_INVALID;
        }
    }

    /* Discard a bounded tail of the failed reset in its own transaction.
     * The caller must still stop setup if either reply failed. */
    for (n = 0; n < 2 && wh_ps2_read(io, 200, &byte) == WH_OK; n++) {
    }
    return result->bat == WH_OK ? result->id : result->bat;
}

#if !defined(PS2_DOS9X) || defined(PS2_DOS9X_TEST) || defined(PS2_DOS9X_VXD)
static int Cmd(const PS2PAD_IO *io, wh_u8 byte)
{
    return wh_ps2_send(io, byte) == WH_OK;
}

static int Arg(const PS2PAD_IO *io, wh_u8 command, wh_u8 value)
{
    return Cmd(io, command) && Cmd(io, value);
}

int Ps2MouseIdentify(const PS2PAD_IO *Io)
{
    wh_u8 id;

    if (!Cmd(Io, 0xF2) || wh_ps2_read(Io, 100, &id) != WH_OK) return -1;
    return id;
}

static int MouseKnock(const PS2PAD_IO *Io, UCHAR middle)
{
    if (!Arg(Io, 0xF3, 200) || !Arg(Io, 0xF3, middle) ||
        !Arg(Io, 0xF3, 80)) return -1;
    return Ps2MouseIdentify(Io);
}

wh_s32 wh_ps2_mouse_mode(const PS2PAD_IO *Io, wh_u8 goal, wh_u8 *id)
{
    int wheel, explorer;

    if (goal != 0 && goal != 3 && goal != 4 && goal != WH_PS2_MOUSE_PROBE)
        return WH_INVALID;
    if (goal == 0) {
        wheel = Ps2MouseIdentify(Io);
    } else {
        wheel = MouseKnock(Io, 100);
        if (wheel != 3 && wheel != 4) {
            if (!Cmd(Io, 0xF6)) return WH_NACK;
            wheel = MouseKnock(Io, 100);
            if (wheel != 3 && wheel != 4) wheel = Ps2MouseIdentify(Io);
        }
        if ((wheel == 3 || wheel == 4) && goal != 3) {
            explorer = MouseKnock(Io, 200);
            if (explorer != 4) explorer = Ps2MouseIdentify(Io);
            if (explorer != 3 && explorer != 4) {
                /* Failed Explorer negotiation does not prove the device
                 * stayed in wheel mode. Re-establish it from defaults. */
                if (!Cmd(Io, 0xF6)) return WH_NACK;
                explorer = MouseKnock(Io, 100);
                if (explorer != 3 && explorer != 4) explorer = Ps2MouseIdentify(Io);
            }
            wheel = explorer;
        }
    }
    if (wheel != 0 && wheel != 3 && wheel != 4) return WH_INVALID;
    *id = (wh_u8)wheel;
    return WH_OK;
}

wh_s32 wh_ps2_mouse_parameters(const PS2PAD_IO *Io, wh_u8 rate, wh_u8 resolution)
{
    if (rate < 10 || rate > 200 || resolution > 3) return WH_INVALID;
    if (!Arg(Io, 0xF3, rate) || !Arg(Io, 0xE8, resolution) ||
        !Cmd(Io, 0xE6) || !Cmd(Io, 0xF4)) return WH_NACK;
    return WH_OK;
}

wh_s32 Ps2MouseApply(const PS2PAD_IO *Io,
                     wh_ps2_relative_parameters parameters, void *host)
{
    wh_u8 rate = 100, resolution = 2;
    wh_s32 status = parameters(host, &rate, &resolution);

    if (status == WH_ABSENT) {
        rate = 100;
        resolution = 2;
    } else if (status != WH_OK) {
        return status;
    }
    return wh_ps2_mouse_parameters(Io, rate, resolution);
}
#endif

#if !defined(PS2_DOS9X) || defined(PS2_DOS9X_TEST) || defined(PS2_DOS9X_VXD) || defined(RDCH_DOS_RESIDENT)
/* The DOS resident frames a TrackPoint alone on the port with these. */
#define MOUSE_GAP_MS 40
#define MOUSE_BAT_QUIET_MS 300

wh_s32 wh_ps2_reset_notice(WH_PS2_MOUSE_RX *rx, wh_u32 now, wh_u8 reason)
{
    (void)reason;
    rx->last_ms = now;
    rx->count = rx->bat_candidate = 0;
    return WH_OK;
}

wh_s32 wh_ps2_mouse_tick(WH_PS2_MOUSE_RX *rx, wh_u32 now)
{
    if (rx->count && now - rx->last_ms > MOUSE_GAP_MS) {
        int reset = rx->bat_candidate && rx->count == 2 && rx->bytes[1] == 0;

        rx->count = rx->bat_candidate = 0;
        if (reset) return WH_NOT_READY;
        rx->errors++;
    }
    return WH_IDLE;
}

wh_s32 wh_ps2_mouse_frame(WH_PS2_MOUSE_RX *rx, wh_u32 now, wh_u8 id,
                         wh_u8 byte)
{
    wh_u32 quiet = now - rx->last_ms;

    if (wh_ps2_mouse_tick(rx, now) == WH_NOT_READY) return WH_NOT_READY;
    rx->last_ms = now;
    if (rx->count == 0) {
        if (!(byte & 0x08)) {
            rx->errors++;
            return WH_INVALID;
        }
        /* AA is also a legal overflow header. Allow the packet to finish
         * before treating an isolated AA 00 after idle as BAT and ID. */
        rx->bat_candidate = (wh_u8)(byte == 0xAA && quiet > MOUSE_BAT_QUIET_MS);
    }
    rx->bytes[rx->count++] = byte;
    if (rx->count < (id ? 4 : 3)) return WH_IDLE;
    rx->count = rx->bat_candidate = 0;
    return WH_OK;
}

/* Sign, overflow and Explorer extensions follow record 0012a D-PS-46. */
void Ps2MouseDecode(wh_u8 id, const wh_u8 *packet, wh_u8 previous,
                    WH_PS2_RELATIVE *event)
{
    wh_u8 header = packet[0];
    wh_u8 ext;

    event->x = header & 0x40 ? 0 : packet[1] - ((header & 0x10) ? 256 : 0);
    event->y = header & 0x80 ? 0 : ((header & 0x20) ? 256 : 0) - packet[2];
    event->buttons = (wh_u8)(header & 0x07);
    event->wheel = event->pan = 0;
    if (id == 4) {
        ext = packet[3];
        switch (ext & 0xC0) {
        case 0x80:
            event->wheel = (wh_s16)((ext & 0x20) - (ext & 0x1F));
            event->buttons |= (wh_u8)(previous & 0x18);
            break;
        case 0x40:
            event->pan = (wh_s16)((ext & 0x20) - (ext & 0x1F));
            event->buttons |= (wh_u8)(previous & 0x18);
            break;
        default:
            event->wheel = (wh_s16)((ext & 0x08) - (ext & 0x07));
            event->buttons |= (wh_u8)((ext & 0x30) >> 1);
            break;
        }
    } else if (id == 3) {
        ext = packet[3];
        event->wheel = (wh_s16)((ext & 0x80 ? 256 : 0) - ext);
    }
}
#endif

#if !defined(PS2_DOS9X) || defined(PS2_DOS9X_TEST) || defined(PS2_DOS9X_VXD)
BOOLEAN Ps2MouseReadParameters(const PS2PAD_IO *io, wh_u8 *rate, wh_u8 *resolution)
{
    wh_u8 status, res, sample;

    if (!Cmd(io, 0xE9) || wh_ps2_read(io, 100, &status) != WH_OK ||
        wh_ps2_read(io, 100, &res) != WH_OK ||
        wh_ps2_read(io, 100, &sample) != WH_OK) return FALSE;
    /* Restore applies 1:1 scaling and enables streaming. */
    if ((status & 0x70) != 0x20 || res > 3 || sample < 10 || sample > 200) return FALSE;
    *rate = sample;
    *resolution = res;
    return TRUE;
}

wh_s32 Ps2MouseSetup(const PS2PAD_IO *io, wh_u8 goal,
                     wh_ps2_relative_parameters parameters, void *host, wh_u8 *id)
{
    wh_u8 mode;
    wh_s32 status = wh_ps2_mouse_mode(io, goal, &mode);

    if (status != WH_OK) return status;
    /* An existing controller owner still frames packets in its saved mode. */
    if (goal != WH_PS2_MOUSE_PROBE && mode != goal) return WH_UNSUPPORTED;
    status = Ps2MouseApply(io, parameters, host);
    if (status == WH_OK) *id = mode;
    return status;
}

#endif

wh_s32 wh_emit_pointer(PS2PAD *sink, wh_s32 x, wh_s32 y,
                       wh_s32 wheel, wh_s32 pan, wh_u8 buttons)
{
    if (!sink || !sink->Out) return WH_NO_TARGET;
    sink->Out(sink->OutCtx, buttons, x, y, (SHORT)wheel, (SHORT)pan);
    return WH_OK;
}

#if !defined(PS2_DOS9X) || defined(PS2_DOS9X_TEST) || defined(PS2_DOS9X_VXD)
wh_s32 Ps2MouseFeed(PS2_MOUSE *mouse, wh_u32 now, wh_u8 byte, PS2PAD *sink)
{
    WH_PS2_RELATIVE event;
    wh_s32 status = wh_ps2_mouse_frame(&mouse->rx, now, mouse->id, byte);

    if (status != WH_OK) return status;
    Ps2MouseDecode(mouse->id, mouse->rx.bytes, mouse->buttons, &event);
    mouse->buttons = event.buttons;
    return wh_emit_pointer(sink, event.x, event.y, event.wheel, event.pan, event.buttons);
}

#endif

#ifndef PS2_DOS9X
BOOLEAN Ps2MouseEvent(UCHAR *Prev, UCHAR Buttons, LONG Dx, LONG Dy, SHORT Wheel, SHORT Pan, USB_MOUSE_EVENT *E)
{
    static const USHORT down[5] = { UMOU_LEFT_DOWN, UMOU_RIGHT_DOWN, UMOU_MIDDLE_DOWN, UMOU_B4_DOWN, UMOU_B5_DOWN };
    UCHAR diff = (UCHAR)((Buttons ^ *Prev) & 0x1F);
    int i;

    E->ButtonFlags = 0;
    E->Absolute = E->Pad = 0;
    for (i = 0; i < 5; i++) {
        if (diff & (1 << i)) {
            E->ButtonFlags |= (Buttons & (1 << i)) ? down[i] : (USHORT)(down[i] << 1);
        }
    }
    *Prev = (UCHAR)(Buttons & 0x1F);
    E->X = Dx;
    E->Y = Dy;
    E->Wheel = Wheel;
    E->Pan = Pan;
    if (Wheel) E->ButtonFlags |= UMOU_WHEEL;
    return (BOOLEAN)(E->ButtonFlags || Dx || Dy || Pan);
}
#endif
