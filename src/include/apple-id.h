/* SPDX-License-Identifier: GPL-2.0-or-later */
/* apple-id.h - the Apple USB devices, for the Setup programs. */
#ifndef RDC_APPLE_ID_H
#define RDC_APPLE_ID_H

/* An interface of an Apple device: the untried trackpads (record 0032), which have a row
   and INFs of their own and are no part of any ordinary selection, whatever they show. */
static int rdc_apple_id(const char *instance)
{
    static const char prefix[] = "USB\\VID_05AC&PID_";
    unsigned i;
    for (i = 0; prefix[i]; ++i) {
        char c = instance[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if (c != prefix[i])
            return 0;
    }
    return 1;
}

#endif
