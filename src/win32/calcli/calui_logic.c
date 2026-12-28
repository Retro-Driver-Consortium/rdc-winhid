/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calui_logic.h"
#include "calibint.h"

static int space(char c)
{
    return c == ' ' || c == '\t';
}

static int token(const char **line, const char *option)
{
    const char *p = *line;
    unsigned char c;
    int quoted;

    while (space(*p)) ++p;
    quoted = *p == '"';
    if (quoted) ++p;
    while (*option) {
        c = (unsigned char)*p++;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c != (unsigned char)*option++) return 0;
    }
    if (quoted && *p++ != '"') return 0;
    if (*p && !space(*p)) return 0;
    while (space(*p)) ++p;
    *line = p;
    return 1;
}

int cal_run_modal(void *ctx, void (*enable)(void *, int), int (*start)(void *))
{
    int result;

    enable(ctx, 0);
    result = start(ctx);
    if (result != CAL_MODAL_PENDING) enable(ctx, 1);
    return result;
}

static int target(const char **line, struct cal_args *args)
{
    const char *p = *line, *start, *part;
    unsigned char drive;
    unsigned length;

    if (*p++ != '"') return 0;
    start = p;
    drive = (unsigned char)*p;
    if (!((drive >= 'A' && drive <= 'Z') || (drive >= 'a' && drive <= 'z')) ||
        *++p != ':' || *++p != '\\')
        return 0;
    part = ++p;
    for (; *p && *p != '"'; ++p) {
        if ((unsigned char)*p < 32 || *p == '/' || *p == ':' || *p == '*' ||
            *p == '?' || *p == '<' || *p == '>' || *p == '|')
            return 0;
        if (*p == '\\') {
            if (p == part || p[-1] == '.' || p[-1] == ' ') return 0;
            part = p + 1;
        }
        if (p - start >= 259) return 0;
    }
    if (*p != '"' || p == part || p[-1] == '.' || p[-1] == ' ') return 0;
    length = (unsigned)(p - start);
    ++p;
    if (*p && !space(*p)) return 0;
    while (space(*p)) ++p;
    args->target = start;
    args->target_length = length;
    *line = p;
    return 1;
}

static int attempt(const char **line, rdch_u32 *number)
{
    const char *p = *line;
    rdch_u32 value = 0;
    unsigned digit;

    if (*p < '1' || *p > '9') return 0;
    do {
        digit = (unsigned)(*p++ - '0');
        if (value > (0xffffffffUL - digit) / 10) return 0;
        value = value * 10 + digit;
    } while (*p >= '0' && *p <= '9');
    if (*p && !space(*p)) return 0;
    while (space(*p)) ++p;
    *number = value;
    *line = p;
    return 1;
}

static enum cal_route route(const char **line)
{
    if (token(line, "DOS")) return CAL_ROUTE_DOS;
    if (token(line, "WINREAL")) return CAL_ROUTE_WINREAL;
    if (token(line, "WINENH")) return CAL_ROUTE_WINENH;
    if (token(line, "WIN9X")) return CAL_ROUTE_WIN9X;
    if (token(line, "NT")) return CAL_ROUTE_NT;
    return CAL_ROUTE_NONE;
}

static struct cal_args parse_setup(const char *line, struct cal_args a)
{
    a.command = CAL_CMD_INVALID_SETUP;
    while (*line) {
        if (!a.target && token(&line, "/TARGET")) {
            if (!target(&line, &a)) return a;
        } else if (!a.route && token(&line, "/ROUTE")) {
            a.route = route(&line);
            if (a.route == CAL_ROUTE_NONE) return a;
        } else if (a.handoff == CAL_SETUP_RUN && !a.attempt &&
                   token(&line, "/ATTEMPT")) {
            if (!attempt(&line, &a.attempt)) return a;
        } else {
            return a;
        }
    }
    if (a.target && a.route && (a.handoff == CAL_SETUP_QUERY || a.attempt))
        a.command = CAL_CMD_CAPTURE;
    return a;
}

struct cal_args cal_parse(const char *line)
{
    struct cal_args a = {0};

    if (token(&line, "/CALIBRATE")) a.command = CAL_CMD_CAPTURE;
    else if (token(&line, "/REPAIR")) a.command = CAL_CMD_REPAIR;
    else if (token(&line, "/RESET")) a.command = CAL_CMD_RESET;
    else return a;

    if (a.command == CAL_CMD_CAPTURE && token(&line, "/SETUPQUERY")) {
        a.handoff = CAL_SETUP_QUERY;
        return parse_setup(line, a);
    }
    if (a.command == CAL_CMD_CAPTURE && token(&line, "/SETUPRUN")) {
        a.handoff = CAL_SETUP_RUN;
        return parse_setup(line, a);
    }
    if (a.command == CAL_CMD_CAPTURE && token(&line, "/FIRSTUSE")) {
        if (*line)
            a.command = CAL_CMD_INVALID_SETUP;
        else
            a.handoff = CAL_SETUP_FIRST_USE;
        return a;
    }
    while (*line) {
        if (token(&line, "/SETUPQUERY") || token(&line, "/SETUPRUN") ||
            token(&line, "/TARGET") || token(&line, "/ROUTE") ||
            token(&line, "/ATTEMPT")) {
            a.command = CAL_CMD_INVALID_SETUP;
            break;
        }
        if (!a.elevated && token(&line, "/ELEVATED")) a.elevated = 1;
        else if (a.command == CAL_CMD_CAPTURE && !a.setup && token(&line, "/SETUP"))
            a.setup = 1;
        else {
            a.command = CAL_CMD_USAGE;
            break;
        }
    }
    return a;
}

enum cal_key cal_key_from_vk(unsigned vk, int starting)
{
    if (vk == 27) return CAL_KEY_CANCEL;
    if (starting) return vk == 13 ? CAL_KEY_ACCEPT : CAL_KEY_NONE;
    if (vk == 'A') return CAL_KEY_ACCEPT;
    if (vk == 'R') return CAL_KEY_RETRY;
    return CAL_KEY_NONE;
}

unsigned cal_unit_to_pixel(rdch_u16 unit, unsigned extent)
{
    if (extent < 2 || extent > 65536UL) return 0;
    return rdch_cal_interpolate(unit, 0, (rdch_u16)(extent - 1));
}

rdch_u16 cal_pixel_to_unit(unsigned pixel, unsigned extent)
{
    rdch_u32 last;
    if (extent < 2 || extent > 65536UL) return 0;
    last = extent - 1;
    if (pixel >= last) return 65535U;
    return (rdch_u16)cal_clip(cal_extrapolate(0, 65535L, 0, (rdch_u16)last,
                                             (rdch_u16)pixel), 0, 65535U);
}

int cal_display_differs(unsigned w, unsigned h, unsigned rotation,
                        unsigned new_w, unsigned new_h, unsigned new_rotation)
{
    return w != new_w || h != new_h || rotation != new_rotation;
}

unsigned cal_prompt_top(unsigned height)
{
    return height / 2 + CAL_POINTER_REACH + 8;
}
