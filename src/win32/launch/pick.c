/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stddef.h>
#include "pick.h"

const char *launch_folder(enum launch_platform platform, unsigned major, unsigned minor,
                          enum launch_arch arch)
{
    if (platform == LAUNCH_9X) {
        if (major != 4)
            return NULL;
        if (minor == 0)
            return "95";
        return minor == 10 || minor == 90 ? "98-me" : NULL;
    }
    if (platform != LAUNCH_NT)
        return NULL;
    if (major == 3 || major == 4)
        return arch == LAUNCH_X86 ? "nt3-4" : NULL;
    /* Windows 2000 and every later one. */
    if (major < 5)
        return NULL;
    if (arch == LAUNCH_X86)
        return "nt-x86";
    /* 64-bit Windows starts with XP x64, 5.2. */
    return arch == LAUNCH_AMD64 && (major > 5 || minor >= 2) ? "nt-x64" : NULL;
}

/* An x86 or x64 program also runs on an ARM64 processor, where no driver of
   the package loads: only IsWow64Process2 names that processor. */
enum launch_arch launch_machine(unsigned machine, enum launch_arch seen)
{
    return machine == 0x014c || machine == 0x8664 ? seen : LAUNCH_ARCH_OTHER;
}

static int blank(char c)
{
    return c == ' ' || c == '\t';
}

/* As both Setups read their own name (s9x_args_tail): a quoted name ends at
   the closing quote, any other at the first blank. */
const char *launch_tail(const char *line)
{
    while (blank(*line))
        ++line;
    if (*line == '"') {
        for (++line; *line && *line != '"'; ++line)
            ;
        if (*line)
            ++line;
    } else {
        while (*line && !blank(*line))
            ++line;
    }
    return line;
}

/* The words as the NT Setup splits them (setupargs.c, word): quotes join,
   and of the backslashes before a quote every two are one, an odd one making
   the quote plain. A word too long for the buffer is no switch of ours.
   A quote left open sets *open: that Setup refuses such a line. */
static const char *next_word(const char *p, char *out, unsigned size, int *open)
{
    unsigned n = 0, slashes;
    int quoted = 0, cut = 0, plain;

    while (blank(*p))
        ++p;
    if (!*p)
        return NULL;
    while (*p && (quoted || !blank(*p))) {
        char c;
        for (slashes = 0; *p == '\\'; ++p)
            ++slashes;
        plain = *p == '"' && (slashes & 1U);
        if (*p == '"')
            slashes /= 2;
        for (; slashes; --slashes)
            if (n + 1 < size)
                out[n++] = '\\';
            else
                cut = 1;
        if (!*p || (!quoted && blank(*p)))
            break;
        c = *p++;
        if (c == '"' && !plain) {
            quoted = !quoted;
            continue;
        }
        if (c >= 'A' && c <= 'Z')
            c = (char)(c + ('a' - 'A'));
        if (n + 1 < size)
            out[n++] = c;
        else
            cut = 1;
    }
    out[cut ? 0 : n] = 0;
    if (quoted)
        *open = 1;
    return p;
}

int launch_unnamed(const char *line)
{
    const char *start;
    char word[16];
    int open = 0;

    /* A quote left open in the name takes the whole line with it. */
    next_word(line, word, sizeof(word), &open);
    if (open)
        return 1;
    while (blank(*line))
        ++line;
    for (start = line; line[0] == '"' && line[1] == '"'; line += 2)
        ;
    return line != start && (!*line || blank(*line));
}

static int same(const char *a, const char *b)
{
    while (*a && *a == *b)
        ++a, ++b;
    return *a == *b;
}

/* setupargs.c, parse(): without a console /nopause is refused always, and
   /yes, /unattended and /log unless /list is there too. The first word is
   the program's name as that Setup splits it: a switch written against the
   closing quote is part of it, and is not seen there either. */
int launch_console(const char *line)
{
    char word[16];
    int list = 0, quiet = 0, nopause = 0, logon = 0, open = 0;

    line = next_word(line, word, sizeof(word), &open);
    while (line && (line = next_word(line, word, sizeof(word), &open)) != NULL) {
        if (same(word, "/list"))
            list = 1;
        else if (same(word, "/nopause"))
            nopause = 1;
        else if (same(word, "/shellitems"))
            logon = 1;                  /* Setup's own run at logon, windowed */
        else if (same(word, "/yes") || same(word, "/unattended") || same(word, "/log"))
            quiet = 1;
    }
    return !open && !logon && (nopause || (quiet && !list));
}

static int add(char *out, unsigned size, unsigned *at, const char *text)
{
    for (; *text; ++text) {
        if (*at + 1 >= size)
            return 0;
        out[(*at)++] = *text;
    }
    out[*at] = 0;
    return 1;
}

/* The NT Setup's own first word may hold blanks behind a quote. */
const char *launch_tail_nt(const char *line)
{
    char word[16];
    int open = 0;
    const char *tail = next_word(line, word, sizeof(word), &open);

    return tail ? tail : "";
}

int launch_command(const char *directory, const char *folder, const char *image,
                   const char *tail, char *path, unsigned path_size,
                   char *out, unsigned out_size)
{
    unsigned at = 0, to = 0;

    if (!(add(path, path_size, &at, directory) && add(path, path_size, &at, folder) &&
          add(path, path_size, &at, "\\") && add(path, path_size, &at, image)))
        return 0;
    return add(out, out_size, &to, "\"") && add(out, out_size, &to, path) &&
           add(out, out_size, &to, "\"") && add(out, out_size, &to, tail) ? 1 : 2;
}
