/* SPDX-License-Identifier: GPL-2.0-or-later */
/* tdevid.h - the instance id prefixes of the collection step (record 0002, section 22;
   record 0030, section 9 item 3), derived from the bound id. Header only, no C library, so
   that TDEVINST.EXE and the host tests share it.

   The bound id is a hardware id USB\VID_vvvv&PID_pppp[&REV_rrrr][&MI_nn] (record 0030,
   section 3.2) or a device instance id USB\VID_vvvv&PID_pppp[&MI_nn]\instance. The prefixes
   drop &REV_rrrr, which instance ids do not carry, and keep &MI_nn, so that the cleanup of
   one function never reaches the collections of a sibling function:
     HID collections   HID\VID_vvvv&PID_pppp&COL  or  HID\VID_vvvv&PID_pppp&MI_nn&COL
     USB devices       USB\VID_vvvv&PID_pppp\     or  USB\VID_vvvv&PID_pppp&MI_nn\
   The function form is what the HID class is expected to make for a function node, read in
   the guest batch of record 0030, section 11.2. */
#ifndef TDEVID_H
#define TDEVID_H

#define TDEV_PREFIX_MAX 64      /* the longest prefix and its NUL */

static int tdev_upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 32 : c;
}

static int tdev_hex(const char *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        int c = tdev_upper((unsigned char)s[i]);
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return 0;
    }
    return 1;
}

/* s begins with the upper-case text t, compared without regard to case */
static int tdev_is(const char *s, const char *t)
{
    for (; *t; s++, t++)
        if (tdev_upper((unsigned char)*s) != *t) return 0;
    return 1;
}

static void tdev_put(char *out, int *n, const char *s, int len)
{
    int i;
    for (i = 0; i < len; i++) out[(*n)++] = (char)tdev_upper((unsigned char)s[i]);
}

/* Fill hid and usb (each TDEV_PREFIX_MAX bytes) and *instance (the id names one device
   instance); 0 when id is not of the forms above, with both prefixes empty. */
static int tdev_prefixes(const char *id, char *hid, char *usb, int *instance)
{
    const char *p = id, *mi = 0;
    int h = 0, u = 0, rev = 0;
    hid[0] = usb[0] = 0;
    *instance = 0;
    if (!tdev_is(p, "USB\\VID_") || !tdev_hex(p + 8, 4) || !tdev_is(p + 12, "&PID_") ||
        !tdev_hex(p + 17, 4))
        return 0;
    p += 21;
    if (tdev_is(p, "&REV_")) {
        if (!tdev_hex(p + 5, 4)) return 0;
        rev = 1;
        p += 9;
    }
    if (tdev_is(p, "&MI_")) {
        if (!tdev_hex(p + 4, 2)) return 0;
        mi = p;
        p += 6;
    }
    if (*p == '\\') {
        /* an instance id: one more component, no REV, no further backslash */
        const char *q;
        if (rev || !p[1]) return 0;
        for (q = p + 1; *q; q++) if (*q == '\\') return 0;
        *instance = 1;
    } else if (*p) {
        return 0;
    }
    tdev_put(hid, &h, "HID\\", 4);
    tdev_put(hid, &h, id + 4, 17);
    if (mi) tdev_put(hid, &h, mi, 6);
    tdev_put(hid, &h, "&COL", 4);
    hid[h] = 0;
    tdev_put(usb, &u, id, 21);
    if (mi) tdev_put(usb, &u, mi, 6);
    usb[u++] = '\\';
    usb[u] = 0;
    return 1;
}

/* list holds the strings of a REG_MULTI_SZ in size bytes, whether or not it is closed; 1
   when one of them equals id without regard to case. An instance id does not show the
   revision, so this is what keeps a &REV_rrrr id to the nodes of that revision. */
static int tdev_has_id(const char *list, unsigned size, const char *id)
{
    unsigned at = 0, start, i;
    while (at < size && list[at]) {
        for (start = at; at < size && list[at]; at++) {}
        if (at == size) return 0;       /* an open last string names nothing */
        for (i = 0; id[i] && tdev_upper((unsigned char)list[start + i]) ==
                             tdev_upper((unsigned char)id[i]); i++) {}
        if (!id[i] && start + i == at) return 1;
        at++;
    }
    return 0;
}

#endif
