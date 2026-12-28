/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "serialwire.h"

int rdch_pipe_request(struct rdch_pipe_request *r, const rdch_u8 *p, unsigned n)
{
    if (n < RDCH_SERIAL_REQUEST || n > RDCH_SERIAL_MESSAGE) return 0;
    r->operation = rdch_get32(p);
    r->length = rdch_get16(p + 4);
    r->capacity = rdch_get16(p + 6);
    return r->length == n - RDCH_SERIAL_REQUEST &&
           r->capacity <= RDCH_SERIAL_MESSAGE - RDCH_SERIAL_REPLY;
}

int rdch_pipe_reply(const rdch_u8 *p, unsigned n, unsigned capacity,
                    unsigned *result, unsigned *written)
{
    if (n < RDCH_SERIAL_REPLY || n > RDCH_SERIAL_MESSAGE) return 0;
    *result = rdch_get16(p);
    *written = rdch_get16(p + 2);
    return *result <= 4 && (!*result || !*written) &&
           *written == n - RDCH_SERIAL_REPLY && *written <= capacity;
}

enum rdch_pipe_connection rdch_pipe_connection(int cross_session, int authorized, int framed)
{
    if (cross_session) return RDCH_PIPE_DROP;
    return authorized && framed ? RDCH_PIPE_KEEP : RDCH_PIPE_ONE_SHOT;
}

int rdch_pipe_activity(int known, rdch_u32 client, rdch_u32 active)
{
    return known && active != (rdch_u32)0xffffffffUL && client == active;
}

int rdch_pipe_authority(int known, rdch_u32 client, rdch_u32 active, int admin)
{
    return admin && rdch_pipe_activity(known, client, active);
}

int rdch_pipe_server(int supported, int known, rdch_u32 server, rdch_u32 active)
{
    return !supported || rdch_pipe_activity(known, server, active);
}

static int fold(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static const char *skip(const char *p)
{
    while (*p == ' ' || *p == '\t') ++p;
    return p;
}

static rdch_u32 decimal(const char **p, rdch_u32 limit)
{
    rdch_u32 value = 0;
    while (**p >= '0' && **p <= '9' && value <= limit)
        value = value * 10 + (unsigned)(*(*p)++ - '0');
    return value <= limit ? value : 0;
}

int rdch_serial_parse(const char *p, unsigned *port, unsigned *protocol, rdch_u32 *baud)
{
    /* the TW_SER_* names and default rates of twser.c */
    static const char *const names[] = {
        "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
        "penmount3000"
    };
    static const rdch_u32 rates[] = {9600, 9600, 9600, 19200, 9600, 9600, 9600, 9600, 19200, 38400};
    unsigned i;
    rdch_u32 index, rate = 0;

    p = skip(p);
    if (fold(*p++) != 'c' || fold(*p++) != 'o' || fold(*p++) != 'm') return 0;
    index = decimal(&p, 256);
    if (!index || (*p && *p != ' ' && *p != '\t')) return 0;
    p = skip(p);
    if (*p >= '0' && *p <= '9') {
        rate = decimal(&p, 115200);
        if (!rate || (*p && *p != ' ' && *p != '\t')) return 0;
        p = skip(p);
    }
    for (i = 0; i < sizeof names / sizeof names[0]; ++i) {
        const char *a = p, *b = names[i];
        while (*b && fold(*a) == *b) { ++a; ++b; }
        /* "auto" is entry 0, and an omitted controller means the same */
        if (!*p || (!*b && !*skip(a))) {
            *port = (unsigned)index;
            *protocol = i;
            *baud = rate ? rate : rates[i];
            return 1;
        }
    }
    return 0;
}
