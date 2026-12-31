/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What an install and an update leave of the pad's and the stick's values on
 * Windows 95, 98 and Me: Setup's writer of an INF's HKLM lines (s9xkit.c) over
 * the two INFs of RDCHID.VXD and a registry made here. tinfset RDCMOU.INF
 * RDCSMBD.INF. Windows' own SETUPX keeps values by the same flag. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "s9xeng.h"

#define KEY "Software\\RDC\\WinHid"
#define VALUES 128

static struct value { char key[96], name[48]; unsigned long type, size; unsigned char data[128]; } reg[VALUES];
static unsigned count, writes, checks, bad, blocks, logged;
static const char *unreadable;

static void check(int ok, const char *what)
{
    ++checks;
    if (!ok) {
        ++bad;
        printf("FAIL %s\n", what);
    }
}

static struct value *find(const char *key, const char *name)
{
    unsigned i;

    for (i = 0; i < count; i++)
        if (!stricmp(reg[i].key, key) && !stricmp(reg[i].name, name)) return reg + i;
    return NULL;
}

static int reg_get(void *ctx, enum s9x_root root, const char *key, const char *name, unsigned long *type,
                   unsigned char *data, unsigned long *size)
{
    struct value *v = find(key, name);
    unsigned long room = *size;

    (void)ctx;
    if (unreadable && !stricmp(name, unreadable)) return S9X_FAIL;
    if (root != S9X_HKLM || !v) return S9X_ABSENT;
    *type = v->type;
    *size = v->size;
    if (v->size > room) return S9X_SMALL;
    memcpy(data, v->data, v->size);
    return S9X_OK;
}

static int reg_set(void *ctx, const char *key, const char *name, unsigned long type, const unsigned char *data,
                   unsigned long size)
{
    struct value *v = find(key, name);

    (void)ctx;
    ++writes;
    if (!v) {
        if (count == VALUES || size > sizeof(v->data)) return S9X_FAIL;
        v = reg + count++;
        strcpy(v->key, key);
        strcpy(v->name, name);
    }
    v->type = type;
    v->size = size;
    memcpy(v->data, data, size);
    return S9X_OK;
}

static void log_line(void *ctx, const char *line) { (void)ctx; logged += strstr(line, unreadable ? unreadable : "?") != NULL; }
static void *get_block(void *ctx, unsigned long size) { (void)ctx; ++blocks; return malloc(size); }
static void free_block(void *ctx, void *block) { (void)ctx; if (block) --blocks; free(block); }

static const struct { const char *name; unsigned long value; } wanted[] = {
    { "TouchpadTap", 1 },
    { "TouchpadTapTime", 300 },
    { "TouchpadTapDrag", 1 },
    { "TouchpadDragLock", 0 },
    { "TouchpadScroll", 2 },
    { "TouchpadScrollSpeed", 100 },
    { "TouchpadEdgeScroll", 2 },
    { "TouchpadSpeed", 100 },
    { "TouchpadAccel", 1 },
    { "TouchpadSwipe", 1 },
    { "TouchpadPinch", 0 },
    { "TouchpadTwoFingerRight", 1 },
    { "TouchpadCornerRight", 1 },
    { "StickMiddleScroll", 1 },
    { "StickResetCheck", 1 },
    { "StickSensitivity", 0xFFFFFFFFUL },
    { "StickSpeed", 0xFFFFFFFFUL },
};
#define WANTED (sizeof(wanted) / sizeof(wanted[0]))

static int is_default(unsigned i)
{
    const struct value *v = find(KEY, wanted[i].name);

    return v && v->type == S9X_REG_BINARY && v->size == 4 && !memcmp(v->data, &wanted[i].value, 4);
}

static int all_default(void)
{
    unsigned i;

    for (i = 0; i < WANTED && is_default(i); i++) {}
    return i == WANTED;
}

/* As 0.1.0.0 left it: its INFs wrote all the other lines. */
static void before(void)
{
    unsigned i;
    struct value *v;

    for (i = 0; i < WANTED; i++)
        if ((v = find(KEY, wanted[i].name)) != NULL) *v = reg[--count];
}

static char *text_of(const char *path)
{
    FILE *f = fopen(path, "rb");
    char *text = NULL;
    long n;

    if (f && !fseek(f, 0, SEEK_END) && (n = ftell(f)) > 0 && !fseek(f, 0, SEEK_SET) && (text = malloc(n + 1)) != NULL) {
        if (fread(text, 1, n, f) == (size_t)n) text[n] = 0;
        else { free(text); text = NULL; }
    }
    if (f) fclose(f);
    return text;
}

static void one(const struct s9x_sys *sys, const char *inf, const char *section)
{
    static struct value kept[VALUES];
    static const unsigned long other = 77;
    unsigned char text[100];
    unsigned i, all;

    count = 0;
    check(s9x_inf_addreg(sys, inf, section) == S9X_OK && all_default(), "a first install writes every default");
    all = count;
    writes = 0;
    check(s9x_inf_addreg(sys, inf, section) == S9X_OK && count == all, "a repair adds nothing");
    for (i = 0; i < WANTED; i++) check(is_default(i), wanted[i].name);

    before();
    check(count == all - WANTED, "0.1.0.0 had none of them");
    check(reg_set(NULL, KEY, "TouchTapSlop", S9X_REG_DWORD, (const unsigned char *)&other, 4) == S9X_OK, "a changed screen value");
    memcpy(kept, reg, sizeof(kept));
    check(s9x_inf_addreg(sys, inf, section) == S9X_OK && count == all && all_default(), "an update writes the missing ones");
    check(!memcmp(kept, reg, (all - WANTED - 2) * sizeof(reg[0])) && find(KEY, "TouchTapSlop")->data[0] == 77,
          "and leaves what was there");

    /* changed by the settings window (a number), by hand (a text), and one longer than Setup reads */
    before();
    memset(text, 'x', sizeof(text));
    for (i = 0; i < WANTED; i++) {
        if (i % 3 == 0) reg_set(NULL, KEY, wanted[i].name, S9X_REG_DWORD, (const unsigned char *)&other, 4);
        else if (i % 3 == 1) reg_set(NULL, KEY, wanted[i].name, S9X_REG_SZ, (const unsigned char *)"7", 2);
        else reg_set(NULL, KEY, wanted[i].name, S9X_REG_SZ, text, sizeof(text));
    }
    memcpy(kept, reg, sizeof(kept));
    check(s9x_inf_addreg(sys, inf, section) == S9X_OK && count == all, "an update over changed values");
    for (i = 0; i < WANTED; i++) {
        const struct value *v = find(KEY, wanted[i].name);

        check(!memcmp(v, kept + (v - reg), sizeof(*v)), wanted[i].name);
    }

    /* there, but the read fails: nothing is written over it, and the log names it */
    logged = 0;
    unreadable = "TouchpadSpeed";
    check(s9x_inf_addreg(sys, inf, section) == S9X_OK && logged == 1 && !memcmp(kept, reg, sizeof(kept)),
          "a value that cannot be read stays");
    unreadable = NULL;
}

int main(int argc, char **argv)
{
    static struct s9x_sys sys;
    char *mouse = argc == 3 ? text_of(argv[1]) : NULL, *smbus = argc == 3 ? text_of(argv[2]) : NULL;

    if (!mouse || !smbus) {
        puts("tinfset RDCMOU.INF RDCSMBD.INF");
        return 1;
    }
    sys.reg_get = reg_get;
    sys.reg_set = reg_set;
    sys.log = log_line;
    sys.alloc = get_block;
    sys.release = free_block;
    one(&sys, mouse, "RDC.Install");
    one(&sys, smbus, "RDC.Install");
    one(&sys, smbus, "RDC.StaticInstall");
    check(!blocks, "every block released");
    printf("tinfset: %u checks, %u failed\n", checks, bad);
    return bad != 0;
}
