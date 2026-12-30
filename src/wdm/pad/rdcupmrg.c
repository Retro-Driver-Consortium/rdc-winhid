/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * See rdcupmrg.h. A pad keeps its number while it lives, a new pad takes the
 * lowest free one, so that plugging a pad never moves another; a pad past
 * the joysticks a program reaches moves into a freed one, as in the pad
 * image's own table (record 0037, section 4). Until a HID pad has been seen
 * the pad image's table is shown as it is.
 */
#include "rdcupmrg.h"

static XU32 Get32(const XU8 *p)
{
    return (XU32)p[0] | ((XU32)p[1] << 8) | ((XU32)p[2] << 16) | ((XU32)p[3] << 24);
}

int XpHidRead(const XU8 *bytes, XU32 got, XP_HID_PAD out[XP_HID_PADS])
{
    XU32 size, head, entry, payload, i, k, *to;
    const XU8 *p;

    if (!bytes || got < XP_HID_HEAD)
        return 0;
    size = Get32(bytes);
    head = Get32(bytes + 8);
    entry = Get32(bytes + 12);
    if (Get32(bytes + 4) != XP_HID_VERSION || head < XP_HID_HEAD || size < head ||
        size > XP_HID_TABLE_MAX || size > got || (head & 3) || (entry & 3) ||
        entry < XP_HID_ENTRY)
        return 0;
    /* By division: a product of the stated sizes could wrap. */
    payload = size - head;
    if (payload % entry || payload / entry < XP_HID_PADS)
        return 0;
    for (i = 0; i < XP_HID_PADS; i++) {
        p = bytes + head + i * entry;
        to = (XU32 *)&out[i];
        for (k = 0; k < sizeof(XP_HID_PAD) / 4; k++)
            to[k] = Get32(p + 4 * k);
        if (out[i].Present != 1)
            out[i].Present = 0;
    }
    return 1;
}

static void CopyJoy(XP_JOY *to, const XP_JOY *from)
{
    volatile XU32 *t = (volatile XU32 *)to;
    const XU32 *f = (const XU32 *)from;
    unsigned i;

    for (i = 0; i < sizeof(XP_JOY) / 4; i++)
        t[i] = f[i];
}

static void Show(XP_BR_PAD *to, XU32 present, XU32 vid, XU32 pid, const XP_JOY *joy)
{
    to->Present = present;
    to->Vid = vid;
    to->Pid = pid;
    CopyJoy(&to->Joy, joy);
}

static void SetId(XP_MERGE_ID *id, XU32 src, XU32 slot, XU32 vid, XU32 pid, XU32 serial)
{
    id->Src = src;
    id->Slot = slot;
    id->Vid = vid;
    id->Pid = pid;
    id->Serial = serial;
}

/* The pad image's pads have their IDs for their own: a HID entry with the
 * same ones is that pad a second time. */
static int Claimed(const XP_BRIDGE *old, const XP_HID_PAD *h)
{
    unsigned i;

    if (!old)
        return 0;
    for (i = 0; i < XP_BR_SLOTS; i++)
        if (old->Pad[i].Present && old->Pad[i].Vid == h->Vid && old->Pad[i].Pid == h->Pid)
            return 1;
    return 0;
}

static int Free(const XP_MERGE *m, int want)
{
    int i;

    if (want >= 0 && m->Id[want].Src == XP_MERGE_NONE)
        return want;
    for (i = 0; i < XP_MERGE_IDS; i++)
        if (m->Id[i].Src == XP_MERGE_NONE)
            return i;
    return -1;
}

static void Fill(XP_MERGE *m, unsigned shown, const XP_BRIDGE *old, const XP_HID_PAD *hid)
{
    unsigned i, k;

    for (i = 0; i < shown; i++) {
        if (m->Id[i].Src != XP_MERGE_NONE)
            continue;
        for (k = shown; k < XP_MERGE_IDS; k++)
            /* A pad of a table that did not come is not known to be there. */
            if ((m->Id[k].Src == XP_MERGE_PAD && old) || (m->Id[k].Src == XP_MERGE_HID && hid)) {
                SetId(&m->Id[i], m->Id[k].Src, m->Id[k].Slot, m->Id[k].Vid, m->Id[k].Pid,
                      m->Id[k].Serial);
                m->Id[k].Src = XP_MERGE_NONE;
                break;
            }
    }
}

static void Follow(XP_MERGE *m, unsigned shown, const XP_BRIDGE *old, const XP_HID_PAD *hid)
{
    int padSeen[XP_BR_SLOTS], hidSeen[XP_HID_PADS], gone[XP_MERGE_IDS];
    XP_MERGE_ID *id;
    int n, i;

    for (i = 0; i < XP_BR_SLOTS; i++)
        padSeen[i] = 0;
    for (i = 0; i < XP_HID_PADS; i++)
        hidSeen[i] = 0;
    for (n = 0; n < XP_MERGE_IDS; n++) {
        id = &m->Id[n];
        gone[n] = 0;
        if (id->Src == XP_MERGE_PAD && old) {
            i = (int)id->Slot;
            if (old->Pad[i].Present && !padSeen[i] && old->Pad[i].Vid == id->Vid &&
                old->Pad[i].Pid == id->Pid)
                padSeen[i] = 1;
            else
                gone[n] = 1;
        } else if (id->Src == XP_MERGE_HID) {
            if (hid) {
                for (i = 0; i < XP_HID_PADS; i++)
                    if (hid[i].Present && !hidSeen[i] && hid[i].Serial == id->Serial)
                        break;
                if (i < XP_HID_PADS) {
                    hidSeen[i] = 1;
                    id->Slot = (XU32)i;
                    gone[n] = Claimed(old, &hid[i]);
                } else {
                    gone[n] = 1;
                }
            }
        }
    }
    /* The pad image moves a pad no program reached into a slot that freed:
     * it is the same pad. */
    for (n = 0; n < XP_MERGE_IDS && old; n++) {
        id = &m->Id[n];
        if (!gone[n] || id->Src != XP_MERGE_PAD || id->Slot < XP_BR_SHOWN)
            continue;
        for (i = 0; i < XP_BR_SHOWN; i++)
            if (old->Pad[i].Present && !padSeen[i] && old->Pad[i].Vid == id->Vid &&
                old->Pad[i].Pid == id->Pid) {
                padSeen[i] = 1;
                id->Slot = (XU32)i;
                gone[n] = 0;
                break;
            }
    }
    for (n = 0; n < XP_MERGE_IDS; n++)
        if (gone[n])
            m->Id[n].Src = XP_MERGE_NONE;
    /* A freed number goes to a pad that waits, before any that is new. */
    Fill(m, shown, old, hid);

    for (i = 0; i < XP_BR_SLOTS && old; i++) {
        if (!old->Pad[i].Present || padSeen[i])
            continue;
        n = Free(m, i);
        if (n >= 0)
            SetId(&m->Id[n], XP_MERGE_PAD, (XU32)i, old->Pad[i].Vid, old->Pad[i].Pid, 0);
    }
    for (i = 0; i < XP_HID_PADS && hid; i++) {
        if (!hid[i].Present || hidSeen[i] || Claimed(old, &hid[i]))
            continue;
        n = Free(m, -1);
        if (n >= 0)
            SetId(&m->Id[n], XP_MERGE_HID, (XU32)i, hid[i].Vid, hid[i].Pid, hid[i].Serial);
    }
}

void XpMerge(XP_MERGE *m, const XP_BRIDGE *old, const XP_HID_PAD *hid,
             unsigned shown, XP_BRIDGE *out)
{
    const XP_MERGE_ID *id;
    unsigned i;

    for (i = 0; i < XP_HID_PADS && hid; i++)
        if (hid[i].Present)
            m->Mixed = 1;
    if (!m->Mixed) {
        for (i = 0; i < XP_BR_SLOTS && old; i++) {
            if (old->Pad[i].Present)
                SetId(&m->Id[i], XP_MERGE_PAD, i, old->Pad[i].Vid, old->Pad[i].Pid, 0);
            else
                m->Id[i].Src = XP_MERGE_NONE;
        }
    } else {
        Follow(m, shown, old, hid);
    }

    out->Size = sizeof(*out);
    out->Version = XP_BR_VERSION;
    for (i = 0; i < XP_BR_SLOTS; i++) {
        id = &m->Id[i];
        if (id->Src == XP_MERGE_PAD && old) {
            Show(&out->Pad[i], 1, id->Vid, id->Pid, &old->Pad[id->Slot].Joy);
            out->Pad[i].Joy.Axes |= XP_JOY_HASPOV;      /* the pad image's all have one */
        } else if (id->Src == XP_MERGE_HID && hid) {
            Show(&out->Pad[i], 1, id->Vid, id->Pid, &hid[id->Slot].Joy);
        } else {
            out->Pad[i].Present = 0;
        }
    }
}
