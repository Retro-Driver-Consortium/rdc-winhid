/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "rdchbind.h"

static char id[193];
static void check(const char *name, enum rdch_bind_family family)
{
    assert(rdch_bind_parse(name, strlen(name)) == family);
}
static void usb(const rdch_u16 *serial, unsigned count, const char *name)
{
    assert(rdch_bind_usb(id, sizeof id, 0x0430, 0x056a, 0, serial, count));
    assert(!strcmp(id, name));
    check(id, RDCH_BIND_USB);
}

static void boundaries(void)
{
    static const rdch_u16 serial[] = {'O', 'K'};
    unsigned i;
    char guard[196];
    char *out = guard + 1;
    unsigned len;

    for (i = 0; i < 3; ++i) {
        int fit, short_result;
        memset(guard, '!', sizeof guard);
        if (i == 0) {
            len = sizeof "USB_0430_056A_I00_SOK" - 1;
            fit = rdch_bind_usb(out, len + 1, 0x0430, 0x056a, 0, serial, 2);
        } else if (i == 1) {
            len = sizeof "I2C_V04F3_P3022_2C_C%5CPCI0" - 1;
            fit = rdch_bind_i2c(out, len + 1, 0x04f3, 0x3022, 0x2c, 0, "\\PCI0", 5);
        } else {
            len = sizeof "SER_COM3_ELO" - 1;
            fit = rdch_bind_serial(out, len + 1, 3, RDCH_BIND_ELO);
        }
        assert(fit && strlen(out) == len && guard[0] == '!' && out[len + 1] == '!');
        memset(guard, '!', sizeof guard);
        if (i == 0) short_result = rdch_bind_usb(out, len, 0x0430, 0x056a, 0, serial, 2);
        else if (i == 1)
            short_result = rdch_bind_i2c(out, len, 0x04f3, 0x3022, 0x2c, 0, "\\PCI0", 5);
        else short_result = rdch_bind_serial(out, len, 3, RDCH_BIND_ELO);
        assert(!short_result && !out[0] && guard[0] == '!' && out[len] == '!');
    }
    /* The prefix is 20 bytes. Fifty-six escaped and four plain characters give an exact 192-byte name. */
    {
        char edge[60];
        edge[0] = '\\';
        for (i = 1; i < sizeof edge; ++i) edge[i] = i % 5 == 0 ? '.' : '_';
        memcpy(edge + 56, "ABCD", 4);
        assert(rdch_bind_i2c(out, 193, 0, 0, 8, 0, edge, sizeof edge));
        assert(strlen(out) == 192);
        check(out, RDCH_BIND_I2C);
        memcpy(out + 191, "%5F", 4);
        assert(rdch_bind_parse(out, 194) == RDCH_BIND_UNKNOWN);
        edge[59] = '_';
        assert(!rdch_bind_i2c(out, sizeof guard - 1, 0, 0, 8, 0, edge, sizeof edge) && !out[0]);
    }
}

int main(void)
{
    static const rdch_u16 sample[] = {'A','B','1','2','a'};
    static const rdch_u16 clone[] = {'1','2','3','4','5','6'};
    static const rdch_u16 bad_pair[] = {0xd800, 0xe000};
    static const rdch_u16 pair[] = {0xd83d,0xde00};
    static const rdch_u16 bad[] = {0, 0x1f, 0x7f, 0x9f, 0xfdd0, 0xfffe, 0xd800, 0xdc00};
    static const rdch_u16 repeated_bmp[] = {0xe9, 0xe9};
    static const rdch_u16 repeated_pair[] = {0xd83d, 0xde00, 0xd83d, 0xde00};
    static const rdch_u16 repeated[] = {'0','0'};
    static const char bare[] = "USB_0430_056A_I00";
    static const char path[] = "\\_SB_.PCI0.I2C1";
    static const char *const malformed[] = {
        "USB_0430_056a_I00", "USB_0430_056A_I00_S%41", "USB_0430_056A_I00_S%6a",
        "USB_0430_056A_I00_S%00", "USB_0430_056A_I00_S%ED%A0%80",
        "USB_0430_056A_I00_S%C0%AF", "USB_0430_056A_I00_SAA",
        "USB_0430_056A_I00_", "USB_0430_056A_I00_S", "USB_0430_056A_i00",
        "I2C_V04F3_P3022_07_C%5CPCI0", "I2C_V04F3_P3022_78_C%5CPCI0",
        "I2C_V04F3_P3022_08_CPCI0", "I2C_V04F3_P3022_08_C%5C0CI0",
        "I2C_V04F3_P3022_08_C%5CPCI0%2E", "SER_COM01_ELO",
        "SER_COM0_ELO", "SER_COM257_ELO", "SER_COM3_elo"
    };
    rdch_u16 serial[174];
    char long_id[194];
    unsigned i, c, b;
    rdch_u8 record[RDCH_CAL_BYTES] = {1, 0, RDCH_CAL_BYTES};
    rdch_u8 seal[RDCH_SEAL_BYTES];
    rdch_u32 revision;
    struct rdch_bind_observation o = {0};

    check("USB_04F3_2D4A_I00", RDCH_BIND_USB);
    usb(sample, 5, "USB_0430_056A_I00_SAB12%61");
    usb(clone, 6, "USB_0430_056A_I00_S123456");
    usb(pair, 2, "USB_0430_056A_I00_S%F0%9F%98%80");
    usb(bad_pair, 2, bare);
    assert(rdch_bind_parse("USB_0430_056A_I00_Sx", 17) == RDCH_BIND_USB);
    assert(rdch_bind_parse("USB_0430_056A_I00_Sx", 18) == RDCH_BIND_UNKNOWN);
    assert(rdch_bind_parse("USB_0430_056A_I00_Sx", 19) == RDCH_BIND_UNKNOWN);
    usb(NULL, 0, bare);
    usb(repeated, 2, bare);
    usb(repeated_bmp, 2, bare);
    usb(repeated_pair, 4, bare);
    check("USB_0430_056A_I00_S%C3%A9%C3%A9", RDCH_BIND_UNKNOWN);
    check("USB_0430_056A_I00_S%F0%9F%98%80%F0%9F%98%80", RDCH_BIND_UNKNOWN);
    boundaries();
    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) usb(bad + i, 1, bare);
    for (i = 0; i < 174; ++i) serial[i] = i % 2 ? 'A' : 'B';
    for (i = 172; i <= 173; ++i) {
        assert(rdch_bind_usb(id, sizeof id, 0, 0, 4, serial, i));
        assert(strlen(id) == 19 + i && id[16] == '4');
        check(id, RDCH_BIND_USB);
    }
    strcpy(long_id, id);
    strcat(long_id, "A");
    check(long_id, RDCH_BIND_UNKNOWN);
    usb(serial, 174, bare);
    assert(rdch_bind_i2c(id, sizeof id, 0x04f3, 0x3022, 0x2c, 0, path, strlen(path)));
    assert(!strcmp(id, "I2C_V04F3_P3022_2C_C%5C%5FSB%5F%2EPCI0%2EI2C1"));
    check(id, RDCH_BIND_I2C);
    for (i = 7; i <= 8; ++i)
        assert(rdch_bind_i2c(id, sizeof id, 0, 0, i, 0, path, strlen(path)) == (i == 8));
    for (i = 0x77; i <= 0x78; ++i)
        assert(rdch_bind_i2c(id, sizeof id, 0, 0, i, 0, path, strlen(path)) == (i == 0x77));
    assert(!rdch_bind_i2c(id, sizeof id, 0, 0, 8, 1, path, strlen(path)) && !id[0]);
    /* The controller path exactly as each platform image's own tests give it,
     * and unpadded: one ID. src/vxd/test/build.sh checks the strings against
     * the pinned platform. */
    {
        static const char *const given[] = {
            "_SB_.PCI0.I2C1",       /* PLAT.VXD (i2cif_test.c), plati2c.sys (tlogical.inc) */
            "\\_SB_.PCI0.I2C1",     /* a rooted reply (ti2cown.c) */
            "_SB.PCI0.I2C1", "\\_SB.PCI0.I2C1"
        };
        for (i = 0; i < sizeof given / sizeof given[0]; ++i) {
            assert(rdch_bind_i2c(id, sizeof id, 0x04f3, 0x3022, 0x2c, 0, given[i],
                                 (unsigned)strlen(given[i])));
            assert(!strcmp(id, "I2C_V04F3_P3022_2C_C%5C%5FSB%5F%2EPCI0%2EI2C1"));
        }
    }
    {
        static const char *const refused[] = {
            "", "\\", "PCI0.", ".PCI0", "PCI0..I2C1", "PCI00", "pci0", "0CI0", "^PCI0", "\\\\PCI0"
        };
        for (i = 0; i < sizeof refused / sizeof refused[0]; ++i)
            assert(!rdch_bind_i2c(id, sizeof id, 0, 0, 8, 0, refused[i],
                                  (unsigned)strlen(refused[i])) && !id[0]);
    }
    assert(rdch_bind_serial(id, sizeof id, 3, RDCH_BIND_ELO));
    assert(!strcmp(id, "SER_COM3_ELO"));
    assert(rdch_bind_serial(id, sizeof id, 256, RDCH_BIND_PENMOUNT3000));
    assert(!strcmp(id, "SER_COM256_PENMOUNT3000"));
    assert(!rdch_bind_serial(id, sizeof id, 1, (enum rdch_bind_protocol)(RDCH_BIND_PENMOUNT3000 + 1)));
    for (i = RDCH_BIND_ELO; i <= RDCH_BIND_PENMOUNT3000; ++i) {
        assert(rdch_bind_serial(id, sizeof id, 1, i)); check(id, RDCH_BIND_SERIAL);
        assert(rdch_bind_serial(id, sizeof id, 256, i)); check(id, RDCH_BIND_SERIAL);
    }
    assert(!rdch_bind_serial(id, sizeof id, 0, RDCH_BIND_ELO) && !id[0]);
    assert(!rdch_bind_serial(id, sizeof id, 257, RDCH_BIND_ELO) && !id[0]);
    for (i = 0; i < sizeof malformed / sizeof malformed[0]; ++i)
        check(malformed[i], RDCH_BIND_UNKNOWN);

    record[60] = 7;
    assert(rdch_seal_encode(seal, record));
    assert(rdch_bind_classify(RDCH_BIND_OK, 1, sizeof record, record, 1, &revision) == RDCH_BIND_V);
    assert(revision == 7);
    assert(rdch_bind_classify(RDCH_BIND_OK, 1, sizeof record, record, 0, &revision) == RDCH_BIND_D);
    assert(!revision);
    assert(rdch_bind_classify(RDCH_BIND_OK, 1, sizeof seal, seal, 0, &revision) == RDCH_BIND_V);
    assert(revision == 7);
    assert(rdch_bind_classify(RDCH_BIND_OK, 0, sizeof seal, seal, 1, 0) == RDCH_BIND_D);
    assert(rdch_bind_classify(RDCH_BIND_OK, 1, sizeof seal + 1, seal, 1, 0) == RDCH_BIND_D);
    assert(rdch_bind_classify(RDCH_BIND_OVERSIZE, 0, 0, 0, 1, 0) == RDCH_BIND_D);
    assert(rdch_bind_classify(RDCH_BIND_MISSING, 0, 0, 0, 1, 0) == RDCH_BIND_A);
    assert(rdch_bind_classify(RDCH_BIND_ERROR, 0, 0, 0, 1, 0) == RDCH_BIND_U);
    assert(!rdch_bind_state(&o));
    o.bound = o.settled = o.unchanged = 1;
    o.route = RDCH_BIND_ROUTE_PARAMETERS;
    for (c = RDCH_BIND_A; c <= RDCH_BIND_U; ++c)
        for (b = RDCH_BIND_A; b <= RDCH_BIND_U; ++b) {
            o.canonical = c;
            o.backup = b;
            assert(rdch_bind_state(&o) == (c == RDCH_BIND_V ||
                (c == RDCH_BIND_A && b == RDCH_BIND_A) ? 1U : 3U));
        }
    o.canonical = RDCH_BIND_V;
    o.canonical_revision = 1;
    assert(rdch_bind_state(&o) == 2);
    o.revision = 1;
    assert(rdch_bind_state(&o) == 1);
    o.conflict = 1;
    assert(rdch_bind_state(&o) == 3);
    o.conflict = 0;
    for (i = 0; i < 4; ++i) {
        o.open[i] = RDCH_BIND_MISSING;
        assert(rdch_bind_state(&o) == 2);
        o.open[i] = RDCH_BIND_ERROR;
        assert(rdch_bind_state(&o) == 3);
        o.open[i] = RDCH_BIND_OK;
    }
    o.route = RDCH_BIND_ROUTE_DIRECT;
    o.open[1] = RDCH_BIND_ERROR;
    assert(rdch_bind_state(&o) == 1);
    o.route = RDCH_BIND_ROUTE_NONE;
    assert(!rdch_bind_state(&o));
    o.route = RDCH_BIND_ROUTE_DIRECT;
    o.settled = 0;
    assert(!rdch_bind_state(&o));
    o.settled = 1;
    o.unchanged = 0;
    assert(!rdch_bind_state(&o));
    puts("Binding identity and store state checks passed");
    return 0;
}
