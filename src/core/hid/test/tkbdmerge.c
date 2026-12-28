/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Both keyboards interleaved, read as the stream VKD ends up with.
   With -DNO_MERGE the sources go to the stream as they came: the old state. */
#include <stdio.h>
#include <string.h>
#include "../kbdmerge.h"

static struct kbd_merge m;
static unsigned char out[128], held[32];
static unsigned n, fails, checks, extended;

static void take(unsigned char c)
{
    unsigned key;
    out[n++] = c;
    if (c == 0xe0) { extended = 1; return; }
    key = (c & 0x7fU) + (extended ? 128U : 0U);
    extended = 0;
    if ((key & 127) == 0x2a && key >= 128) return;
    if (c & 0x80) held[key >> 3] &= (unsigned char)~(1U << (key & 7));
    else held[key >> 3] |= (unsigned char)(1U << (key & 7));
}

static void ps2(const char *bytes, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; i++) {
        unsigned char c = (unsigned char)bytes[i];
#ifdef NO_MERGE
        take(c);
#else
        int r = kbm_ps2(&m, c);
        if (r != KBM_DROP) take(r == KBM_PASS ? c : (unsigned char)r);
#endif
    }
}

/* Returns 0 when the key has to wait. */
static int i2c(const char *bytes, unsigned count)
{
    const unsigned char *sc = (const unsigned char *)bytes;
    unsigned i;
#ifndef NO_MERGE
    if (kbm_blocked(&m)) return 0;
    if (!kbm_i2c(&m, sc, count)) return 1;
#endif
    for (i = 0; i < count; i++) take(sc[i]);
    return 1;
}

#define DOWN(k) ((held[(k) >> 3] >> ((k) & 7)) & 1)
#define CHECK(c, name) (++checks, (c) ? 0 : (++fails, printf("FAIL %s\n", name)))

static void fresh(unsigned keyboards)
{
    memset(&m, 0, sizeof m);
    memset(held, 0, sizeof held);
    m.keyboards = (unsigned char)keyboards;
    n = extended = 0;
}

int main(void)
{
    int sent;

    fresh(1);
    ps2("\x2a", 1); i2c("\x2a", 1); i2c("\xaa", 1);
    CHECK(DOWN(0x2a), "Shift held on PS/2 survives its release on I2C");
    ps2("\xaa", 1);
    CHECK(!DOWN(0x2a), "and goes up when PS/2 lets go");

    fresh(1);
    i2c("\x2a", 1); ps2("\x2a", 1); ps2("\xaa", 1);
    CHECK(DOWN(0x2a), "Shift held on I2C survives its release on PS/2");
    i2c("\xaa", 1);
    CHECK(!DOWN(0x2a), "and goes up when I2C lets go");

    fresh(1);
    i2c("\xe0\x1d", 2); ps2("\xe0\x1d", 2); ps2("\xe0\x9d", 2);
    CHECK(DOWN(128 + 0x1d), "right Ctrl held on I2C survives the PS/2 release");
    CHECK(n >= 2 && out[n - 2] == 0xe0 && out[n - 1] == 0xaa, "which reaches VKD as a fake shift release");

    fresh(1);
    ps2("\xe0", 1);
    sent = i2c("\x1e", 1);
    CHECK(!sent && n == 1, "no I2C byte between E0 and its code");
    ps2("\x48", 1);
    CHECK(i2c("\x1e", 1) && out[1] == 0x48, "the I2C key follows the whole sequence");

    fresh(1);
    ps2("\xe1", 1);
    CHECK(!i2c("\x1e", 1), "nor after E1");
    ps2("\x1d", 1);
    CHECK(!i2c("\x1e", 1), "nor inside the E1 sequence");
    ps2("\x45", 1);
    CHECK(i2c("\x1e", 1), "after it");

    /* Ctrl+Alt+Del with the keys from either keyboard. */
    fresh(1);
    ps2("\x1d", 1); i2c("\x38", 1); i2c("\xe0\x53", 2);
    CHECK(DOWN(0x1d) && DOWN(0x38) && DOWN(128 + 0x53), "Ctrl from PS/2, Alt and Del from I2C");
    fresh(1);
    i2c("\x1d", 1); ps2("\x38", 1); ps2("\xe0\x53", 2);
    CHECK(DOWN(0x1d) && DOWN(0x38) && DOWN(128 + 0x53), "Ctrl from I2C, Alt and Del from PS/2");

    /* A removed I2C keyboard: its held keys are released, the PS/2 ones stay. */
    fresh(1);
    ps2("\x38", 1); i2c("\x38", 1); i2c("\x1e", 1);
    i2c("\x9e", 1); i2c("\xb8", 1);
    m.keyboards = 0;
    CHECK(!DOWN(0x1e) && DOWN(0x38), "removal releases the I2C keys alone");
    ps2("\xb8", 1);
    CHECK(!DOWN(0x38), "PS/2 releases as ever");

    /* No I2C keyboard: the PS/2 bytes pass as they are and nothing waits. */
    fresh(0);
    ps2("\x2a\xe0\x2a\xe0\x48\xe0\xc8\xe0\xaa\xaa\xe1\x1d\x45\xe1\x9d\xc5\xff\x00\x1e\x9e", 20);
    CHECK(n == 20 && !memcmp(out, "\x2a\xe0\x2a\xe0\x48\xe0\xc8\xe0\xaa\xaa\xe1\x1d\x45\xe1\x9d\xc5\xff\x00\x1e\x9e", 20),
          "with no I2C keyboard nothing changes");
    ps2("\xe0", 1);
    CHECK(!kbm_blocked(&m), "and nothing is held back");

    printf("%u checks, %u failed\n", checks, fails);
    return fails != 0;
}
