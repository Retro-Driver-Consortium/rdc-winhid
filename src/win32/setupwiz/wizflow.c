/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "wizflow.h"

#define TEMPLATE_SETFONT 0x40UL

int wizflow_enter(struct wizflow *f, int request, int question, int can_back)
{
    int advance = f->advance;

    f->advance = 0;
    f->request = request;
    f->question = question;
    f->can_back = can_back;
    switch (request) {
    case SETUPWIZ_CHOOSE:
        if (advance) {
            /* With nothing to agree to, the result says it all. */
            if (!question) {
                f->page = WIZ_PROGRESS;
                return SETUPWIZ_OK;
            }
            f->page = WIZ_SUMMARY;
        } else
            f->page = f->welcomed ? WIZ_DEVICES : WIZ_WELCOME;
        break;
    case SETUPWIZ_ASK:
        f->page = WIZ_SUMMARY;
        break;
    case SETUPWIZ_NOTE:
        f->page = WIZ_NOTE;
        break;
    default:
        f->page = WIZ_FINISH;
        break;
    }
    return SETUPWIZ_STAY;
}

int wizflow_next(struct wizflow *f, int changed)
{
    switch (f->page) {
    case WIZ_WELCOME:
        f->welcomed = 1;
        f->page = WIZ_DEVICES;
        return SETUPWIZ_STAY;
    case WIZ_DEVICES:
        if (changed) {
            f->advance = 1;
            f->page = WIZ_PROGRESS;
            return SETUPWIZ_CHANGE;
        }
        if (f->question) {
            f->page = WIZ_SUMMARY;
            return SETUPWIZ_STAY;
        }
        break;
    case WIZ_FINISH:
        return SETUPWIZ_OK;
    case WIZ_PROGRESS:
        return SETUPWIZ_STAY;
    }
    f->page = WIZ_PROGRESS;
    return SETUPWIZ_OK;
}

int wizflow_has_back(const struct wizflow *f)
{
    /* A question of its own has no Devices page in the window to go to. */
    return f->page == WIZ_DEVICES ||
           (f->page == WIZ_SUMMARY && (f->request == SETUPWIZ_CHOOSE || f->can_back));
}

int wizflow_back(struct wizflow *f)
{
    if (!wizflow_has_back(f))
        return SETUPWIZ_STAY;
    if (f->page == WIZ_DEVICES) {
        f->page = WIZ_WELCOME;
        return SETUPWIZ_STAY;
    }
    if (f->can_back) {
        /* The caller owns the Devices page's facts: it asks again. */
        f->page = WIZ_PROGRESS;
        return SETUPWIZ_BACK;
    }
    f->page = WIZ_DEVICES;
    return SETUPWIZ_STAY;
}

int wizflow_has_cancel(const struct wizflow *f)
{
    if (f->page == WIZ_WELCOME || f->page == WIZ_DEVICES)
        return 1;
    return f->page == WIZ_SUMMARY && f->question;
}

static int starts(const char *line, const char *prefix)
{
    while (*prefix)
        if (*line++ != *prefix++)
            return 0;
    return 1;
}

static const char *next_line(const char *line)
{
    while (*line && *line != '\n')
        ++line;
    return *line ? line + 1 : line;
}

/* The line under a device's name that is its code. */
static int is_code(const char *line)
{
    const char *below = next_line(line);

    return starts(line, "    ") && (starts(below, "    Present driver: ") ||
                                     starts(below, "    Not selected: ") ||
                                     starts(below, "    Another driver serves") ||
                                     starts(below, "    Windows itself serves"));
}

int wiz_summary_text(const char *plan, char *out, unsigned size)
{
    unsigned used = 0;
    const char *line, *after;

    if (!size)
        return 0;
    for (line = plan; *line; line = after) {
        after = next_line(line);
        if (starts(line, "    Present driver: ") || is_code(line))
            continue;
        while (line < after) {
            if (used + 1 >= size) {
                out[used] = 0;
                return 0;
            }
            out[used++] = *line++;
        }
    }
    out[used] = 0;
    return 1;
}

/* Where text ends with tail; NULL when it does not. */
static char *ending(char *text, const char *tail)
{
    unsigned n = 0, t = 0;

    while (text[n])
        ++n;
    while (tail[t])
        ++t;
    return n >= t && starts(text + n - t, tail) ? text + n - t : 0;
}

static int holds(const char *text, const char *part)
{
    for (; *text; ++text)
        if (starts(text, part))
            return 1;
    return 0;
}

int wizflow_takes_front(int page)
{
    return page == WIZ_FINISH || page == WIZ_NOTE;
}

int wiz_install_question(char *plan)
{
    char *end = ending(plan, "Install?\r\n");

    if (!end && (holds(plan, "Setup will install") || holds(plan, "programs to install:")) &&
        !holds(plan, "This removes") && !holds(plan, "will remove:"))
        end = ending(plan, "Continue?\r\n");
    /* The 95/98/Me plan of an installation asks no question of its own. */
    if (!end)
        return holds(plan, "programs to install:") && !holds(plan, "This removes") &&
               !holds(plan, "will remove:") && !holds(plan, "  Remove") &&
               !holds(plan, "  Restore") &&
               /* A port line without its driver is the old port coming back. */
               (!holds(plan, "  Serial touch screen: ") || holds(plan, "Driver for serial touch screens")) &&
               !holds(plan, "Continue?");
    *end = 0;
    return 1;
}

unsigned wiz_rows_fit(const int *height, unsigned count, unsigned top, int room)
{
    unsigned n = 0;
    int used = 0;

    while (top + n < count && used + height[top + n] <= room)
        used += height[top + n++];
    return n;
}

unsigned wiz_rows_top(const int *height, unsigned count, unsigned top, unsigned focus, int room)
{
    if (focus >= count)
        return top;
    if (focus < top)
        return focus;
    while (top < focus && focus >= top + wiz_rows_fit(height, count, top, room))
        ++top;
    return top;
}

int wiz_crlf(const char *text, char *out, unsigned size)
{
    unsigned used = 0;
    char before = 0;

    if (!size)
        return 0;
    for (; *text; before = *text++) {
        if (used + 2 >= size) {
            out[used] = 0;
            return 0;
        }
        if (*text == '\n' && before != '\r')
            out[used++] = '\r';
        out[used++] = *text;
    }
    out[used] = 0;
    return 1;
}

static unsigned word_at(const unsigned char *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

/* Past a menu, class or title field: empty, a number, or a string. 0 when it
 * runs out of the template. */
static unsigned past(const unsigned char *in, unsigned at, unsigned length)
{
    if (at + 2 > length)
        return 0;
    if (word_at(in + at) == 0xFFFFU)
        return at + 4 <= length ? at + 4 : 0;
    while (at + 2 <= length) {
        at += 2;
        if (!word_at(in + at - 2))
            return at;
    }
    return 0;
}

unsigned wiz_template(const unsigned char *in, unsigned length, unsigned char *out,
                      unsigned size, const char *face, unsigned points,
                      unsigned long style)
{
    unsigned head, items, at, i;
    unsigned long old;

    /* style, extended style, count, four numbers */
    if (length < 18 || word_at(in + 2) == 0xFFFFU)
        return 0;
    old = word_at(in) | (unsigned long)word_at(in + 2) << 16;
    head = past(in, 18, length);
    head = head ? past(in, head, length) : 0;
    head = head ? past(in, head, length) : 0;
    if (!head)
        return 0;
    items = head;
    if (old & TEMPLATE_SETFONT) {
        if (head + 2 > length)
            return 0;
        items = past(in, head + 2, length);
        if (!items)
            return 0;
    }
    items = (items + 3) & ~3U;
    if (items > length)
        return 0;
    for (i = 0; face[i]; ++i)
        ;
    at = (head + 2 + 2 * (i + 1) + 3) & ~3U;
    if (at + (length - items) > size || at > size)
        return 0;
    for (i = 0; i < head; ++i)
        out[i] = in[i];
    old |= style | TEMPLATE_SETFONT;
    for (i = 0; i < 4; ++i)
        out[i] = (unsigned char)(old >> (8 * i));
    out[head] = (unsigned char)points;
    out[head + 1] = 0;
    i = head + 2;
    do {
        out[i++] = (unsigned char)*face;
        out[i++] = 0;
    } while (*face++);
    while (i < at)
        out[i++] = 0;
    while (items < length)
        out[i++] = in[items++];
    return i;
}
