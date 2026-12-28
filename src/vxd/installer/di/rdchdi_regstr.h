/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHDI_REGSTR_H
#define RDCHDI_REGSTR_H

/* A registry string can omit its NUL. Append one only if it fits. */
static int di_reg_terminate(char *text, unsigned long bytes,
                            unsigned long cap)
{
    if (bytes < cap) {
        text[bytes] = '\0';
        return 1;
    }
    return cap != 0 && bytes == cap && text[bytes - 1] == '\0';
}

#endif
