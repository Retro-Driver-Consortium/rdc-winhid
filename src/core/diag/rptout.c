/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "rptout.h"

static const char cut_note[] = RDCH_OUT_CUT_NOTE;

void rdch_out_init(struct rdch_out *o, rdch_out_writer write, void *context,
                   rdch_u32 cap)
{
    o->write = write;
    o->context = context;
    o->cap = cap;
    o->used = 0;
    o->column = 0;
    o->cut = 0;
    o->after_cr = 0;
}

static void emit(struct rdch_out *o, const char *p, unsigned n)
{
    /* Reserve room to end the current line and write the cut notice. */
    if (o->cap - o->used < n + sizeof cut_note + 1) {
        if (o->column && o->cap - o->used >= sizeof cut_note + 1) {
            o->write(o->context, "\r\n", 2);
            o->used += 2;
        }
        if (o->cap - o->used >= sizeof cut_note - 1) {
            o->write(o->context, cut_note, sizeof cut_note - 1);
            o->used += sizeof cut_note - 1;
        }
        o->column = 0;
        o->cut = 1;
    } else {
        o->write(o->context, p, n);
        o->used += n;
    }
}

void rdch_out_bytes(struct rdch_out *o, const char RDCH_FARDATA *s, unsigned n)
{
    char line[RDCH_OUT_LINE];
    unsigned run;
    if (!o) return;
    while (n && !o->cut) {
        if (*s == '\n' && o->after_cr) {
            o->after_cr = 0;
            ++s;
            --n;
            continue;
        }
        if (*s == '\r' || *s == '\n') {
            o->after_cr = *s++ == '\r';
            --n;
            emit(o, "\r\n", 2);
            o->column = 0;
        } else {
            o->after_cr = 0;
            if (o->column == RDCH_OUT_LINE) {
                emit(o, "\r\n", 2);
                o->column = 0;
            }
            if (o->cut) break;
            run = 0;
            while (n && o->column + run < RDCH_OUT_LINE && *s != '\r' && *s != '\n') {
                unsigned char byte = (unsigned char)*s++;
                --n;
                line[run++] = (char)(byte == '\t' ? ' ' :
                    byte >= 32 && byte <= 126 ? byte : '?');
            }
            emit(o, line, run);
            if (!o->cut) o->column += run;
        }
    }
}

void rdch_out_text(struct rdch_out *o, const char RDCH_FARDATA *s)
{
    unsigned n = 0;
    while (s[n]) ++n;
    rdch_out_bytes(o, s, n);
}

void rdch_out_number(struct rdch_out *o, rdch_u32 n)
{
    char s[11];
    unsigned i = sizeof s - 1;
    s[i] = 0;
    do {
        s[--i] = (char)('0' + n % 10);
        n /= 10;
    } while (n);
    rdch_out_text(o, s + i);
}

void rdch_out_hex(struct rdch_out *o, rdch_u32 n, unsigned width)
{
    static const char digits[] = "0123456789ABCDEF";
    char s[9];
    if (width > 8) width = 8;
    s[width] = 0;
    while (width) {
        s[--width] = digits[n & 15];
        n >>= 4;
    }
    rdch_out_text(o, s);
}

void rdch_out_dump(struct rdch_out *o, const rdch_u8 *p, unsigned n,
                   unsigned offset)
{
    unsigned i;
    for (i = 0; i < n; ++i) {
        if (!(i % 16)) {
            rdch_out_hex(o, (rdch_u32)offset + i, 4);
            rdch_out_text(o, " ");
        }
        rdch_out_text(o, " ");
        rdch_out_hex(o, p[i], 2);
        if (i % 16 == 15 || i + 1 == n) rdch_out_text(o, "\r\n");
    }
}
