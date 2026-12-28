/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "inifmt.h"
#include "rdchcrc.h"
#include "recover.h"

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "line %d: %s\n", __LINE__, #x); return 1; \
} } while (0)
#define HEAD ";RDCHID-STORE=1\r\n"
#define END "[End]\r\n"
#define TUPLE "[Calibration COM1]\r\nProtocol=elo\r\nRawXMin=0\r\n" \
    "RawXMax=4095\r\nRawYMin=0\r\nRawYMax=4095\r\nTouchSwapXY=0\r\n" \
    "TouchInvertX=0\r\nTouchInvertY=0\r\n"
#define RANGE "TouchXMin=0\r\nTouchXMax=65535\r\nTouchYMin=0\r\nTouchYMax=65535\r\n"
#define LEGACY "[RDCHID]\r\n; keep\r\nSpeed = 1\r\n" TUPLE \
    "XMin=0\r\nXMax=65535\r\nYMin=0\r\nYMax=65535\r\nVerified=9600\r\n"

static char out[32769], saved[32769], large[32769];

static enum rdch_ini_result parse(struct rdch_ini *ini, const char *s)
{
    return rdch_ini_parse(ini, s, (rdch_u32)strlen(s));
}

static void recalc_seal(rdch_u8 *seal)
{
    rdch_u32 crc = rdch_crc32(0, seal, 72);
    unsigned int i;
    for (i = 0; i < 4; ++i)
        seal[72 + i] = (rdch_u8)(crc >> (8 * i));
}

static int seals(void)
{
    /* Mode zero, revision one, no serial credential. CRC is 5A817C73h. */
    static const char hex[] =
        "5244433101004000010040000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "0000000001000000737C815A";
    static const char digits[] = "0123456789ABCDEF";
    rdch_u8 record[64] = {1, 0, 64}, decoded[64], seal[76];
    struct rdch_ini ini;
    unsigned int i;

    record[60] = 1;
    CHECK(rdch_seal_encode(seal, record));
    for (i = 0; i < 76; ++i) {
        CHECK(hex[i * 2] == digits[seal[i] >> 4]);
        CHECK(hex[i * 2 + 1] == digits[seal[i] & 15]);
    }
    CHECK(rdch_seal_classify(decoded, seal, 76, 0) == RDCH_SEAL_VALID);
    memset(decoded, 0x5a, sizeof decoded);
    seal[72] ^= 1;
    CHECK(rdch_seal_classify(decoded, seal, 76, 0) == RDCH_SEAL_BAD_CRC);
    CHECK(decoded[0] == 0x5a && decoded[63] == 0x5a);
    seal[72] ^= 1;
    CHECK(rdch_seal_classify(decoded, seal, 75, 0) == RDCH_SEAL_BAD_FRAME);
    CHECK(rdch_seal_decode(decoded, seal, 76, 0));
    CHECK(memcmp(record, decoded, 64) == 0);
    CHECK(rdch_seal_decode(decoded, record, 64, 1));
    CHECK(!rdch_seal_decode(decoded, record, 64, 0));
    for (i = 0; i < 76; ++i) {
        seal[i] ^= 1;
        CHECK(!rdch_seal_decode(decoded, seal, 76, 0));
        seal[i] ^= 1;
    }
    seal[4] = 2;
    recalc_seal(seal);
    CHECK(!rdch_seal_decode(decoded, seal, 76, 0));
    seal[4] = 1;
    seal[6] = 63;
    recalc_seal(seal);
    CHECK(!rdch_seal_decode(decoded, seal, 76, 0));
    seal[6] = 64;
    seal[12] = 3;
    recalc_seal(seal);
    CHECK(rdch_seal_classify(decoded, seal, 76, 0) == RDCH_SEAL_BAD_RECORD);
    CHECK(!rdch_seal_decode(decoded, seal, 76, 0));
    seal[12] = 0;
    seal[68] = 0;
    recalc_seal(seal);
    CHECK(!rdch_seal_decode(decoded, seal, 76, 0));
    record[4] = 2;
    record[6] = 4;
    record[9] = 32;
    record[25] = 32;
    CHECK(rdch_seal_encode(seal, record));
    record[25] = 0;
    CHECK(!rdch_seal_encode(seal, record));
    record[25] = 32;
    record[13] = 127;
    CHECK(!rdch_seal_encode(seal, record));
    sprintf(out, HEAD "[Calibration USB_A%%2FB]\r\nTouchCalData=%s\r\n" END, hex);
    CHECK(parse(&ini, out) == RDCH_INI_CANONICAL);
    sprintf(out, "[Calibration USB_A%%2FB]\r\nTouchCalData=%.*s\r\n",
            128, hex + 16);
    CHECK(parse(&ini, out) == RDCH_INI_LEGACY);
    {
        struct rdch_ini_edit edit = {0};
        rdch_u32 len;
        CHECK(rdch_ini_build(&ini, &edit, saved, 32768, &len) == RDCH_INI_CANONICAL);
        saved[len] = 0;
        CHECK(strstr(saved, hex) != NULL);
    }
    sprintf(out, HEAD "[Calibration USB_A%%2FB]\r\nTouchCalData=%s\r\n" END, hex);
    *strstr(out, "%2F") = '?';
    CHECK(parse(&ini, out) == RDCH_INI_BINDING_DAMAGE);
    return 0;
}

static rdch_u32 initial_revision(const void *context,
                                 const struct rdch_ini_binding *binding)
{
    (void)context;
    return binding->com == 1 ? 7 : 0;
}

static int images(void)
{
    struct rdch_ini ini, changed;
    struct rdch_ini_binding binding, damaged;
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_span retained;
    rdch_u32 len;

    CHECK(parse(&ini, LEGACY) == RDCH_INI_LEGACY);
    CHECK(rdch_ini_next(&ini, 0, &binding) && binding.valid);
    CHECK(rdch_ini_applicable(&binding, 1, 9600));
    CHECK(!rdch_ini_applicable(&binding, 1, 19200));
    CHECK(!rdch_ini_applicable(&binding, 2, 9600));
    edit.key = "Speed";
    edit.value = "2";
    edit.initial_revision = initial_revision;
    edit.rebuild = 1;
    CHECK(rdch_ini_build(&ini, &edit, saved, 32768, &len) == RDCH_INI_CANONICAL);
    saved[len] = 0;
    CHECK(strstr(saved, "; keep\r\nSpeed=2\r\n") != NULL);
    CHECK(strstr(saved, TUPLE RANGE "Verified=9600\r\nTouchCalRevision=7\r\n"
                 "TouchCalCrc=64140ACE\r\n") != NULL);
    CHECK(parse(&ini, saved) == RDCH_INI_CANONICAL);
    retained.data = saved;
    retained.len = len;
    edit.retained = &retained;
    edit.retained_count = 1;
    edit.key = 0;
    CHECK(rdch_ini_build(&ini, &edit, out, 32768, &len) == RDCH_INI_CANONICAL);
    out[len] = 0;
    CHECK(strstr(out, ";RDCHID-REBUILD=2\r\n") != NULL);
    *strstr(out, "Speed=2") = 's';
    CHECK(parse(&changed, out) == RDCH_INI_CANONICAL);
    strcpy(out + len - (sizeof END - 1),
           "[Calibration USB_OTHER]\r\n"
           "TouchCalData=5244433101004000010040000000000000000000000000000000000000000000"
           "0000000000000000000000000000000000000000000000000000000000000000"
           "0000000001000000737C815A\r\n" END);
    CHECK(parse(&changed, out) == RDCH_INI_CANONICAL);
    strstr(out, "RawXMax=4095")[8] = '3';
    CHECK(parse(&changed, out) == RDCH_INI_BINDING_DAMAGE);
    CHECK(rdch_ini_next(&changed, 0, &damaged) && !damaged.valid);
    CHECK(rdch_ini_next(&changed, damaged.end, &damaged) && damaged.valid);
    CHECK(rdch_ini_next(&ini, 0, &binding) && binding.valid);
    edit.binding = &binding;
    CHECK(rdch_ini_build(&changed, &edit, large, 32768, &len) == RDCH_INI_CANONICAL);
    return 0;
}

static int damage_and_limits(void)
{
    static const char *const framing[] = {
        HEAD, HEAD HEAD END, HEAD "[end]\r\n", HEAD "[End]\n", HEAD END "\r\n",
        "[RDCHID\r\nX=1\r\n", "[RDCHID]\r\nbad\r\n",
        ";RDCHID-STORE=2\r\n" END, HEAD ";RDCHID-REBUILD=9\r\n" END
    };
    static const char *const damaged[] = {
        "[Calibration COM1]\r\nProtocol=elo\r\n",
        TUPLE RANGE "Verified=-1\r\n", TUPLE RANGE "Verified=4294967296\r\n",
        TUPLE RANGE "Verified=0\r\nverified=0\r\n",
        TUPLE RANGE "Verified=0\r\nTouchCalRevision=0\r\n",
        TUPLE RANGE "Verified=0\r\nTouchCalRevision=+1\r\n",
        TUPLE "TouchXMin=2\r\nTouchXMax=1\r\nTouchYMin=0\r\n"
              "TouchYMax=65535\r\nVerified=0\r\n",
        TUPLE "TouchXMin=bad\r\nXMin=0\r\nTouchXMax=65535\r\nTouchYMin=0\r\n"
              "TouchYMax=65535\r\nVerified=0\r\n",
        TUPLE RANGE "Verified=0\r\nTouchCalRevision=4294967296\r\n",
        "[Calibration COM2]\r\nProtocol=unknown\r\n" RANGE "Verified=0\r\n",
        TUPLE RANGE "Verified=0\r\nVerified=1\r\n",
        HEAD "[calibration COM1]\r\n" RANGE END,
        HEAD "[Calibration USB_VALID]\r\nTouchCalData=abcd\r\n" END,
        "[Calibration COM5]\r\nTouchCalData=00\r\n",
        "[Calibration USB__A]\r\nTouchCalData=00\r\n",
        TUPLE RANGE "Verified=0\r\n" TUPLE RANGE "Verified=0\r\n",
        "[Calibration USB_%41]\r\nTouchCalData=00\r\n",
        "[Calibration USB_%2f]\r\nTouchCalData=00\r\n",
        HEAD TUPLE RANGE "Verified=0\r\n" END
    };
    static const struct rdch_ini_span parts[] = {{"USB", 3}, {"a_\xff", 3}};
    struct rdch_ini ini;
    struct rdch_ini_edit edit = {0};
    unsigned int i;
    rdch_u32 len;

    for (i = 0; i < sizeof framing / sizeof framing[0]; ++i)
        CHECK(parse(&ini, framing[i]) == RDCH_INI_FRAMING_DAMAGE);
    for (i = 0; i < sizeof damaged / sizeof damaged[0]; ++i)
        CHECK(parse(&ini, damaged[i]) == RDCH_INI_BINDING_DAMAGE);
    CHECK(parse(&ini, "[RDCHID]\nX=1\n[End]") == RDCH_INI_LEGACY);
    CHECK(rdch_ini_id(out, 193, parts, 2));
    CHECK(strcmp(out, "USB_%61%5F%FF") == 0);
    CHECK(!rdch_ini_id(out, 13, parts, 2));
    memset(out, 'x', 256);
    out[0] = ';';
    strcpy(out + 255, "\r\n");
    CHECK(parse(&ini, out) == RDCH_INI_LEGACY);
    out[255] = 'x';
    strcpy(out + 256, "\r\n");
    CHECK(parse(&ini, out) == RDCH_INI_TOO_LARGE);
    sprintf(saved, HEAD "%s" END, out);
    CHECK(parse(&ini, saved) == RDCH_INI_TOO_LARGE);
    sprintf(saved, TUPLE "%.*s\r\n" RANGE "Verified=0\r\n", 64, out);
    CHECK(parse(&ini, saved) == RDCH_INI_TOO_LARGE);
    memset(large, ' ', sizeof large);
    for (i = 0; i < 32768U; i += 128) {
        large[i] = ';';
        large[i + 126] = '\r';
        large[i + 127] = '\n';
    }
    CHECK(rdch_ini_parse(&ini, large, 32768) == RDCH_INI_LEGACY);
    CHECK(rdch_ini_build(&ini, &edit, out, 32768, &len) == RDCH_INI_TOO_LARGE);
    return 0;
}

static int canonical_tuple_spelling(void)
{
    static const char good[] = HEAD TUPLE RANGE
        "Verified=9600\r\nTouchCalRevision=7\r\nTouchCalCrc=64140ACE\r\n" END;
    static const char *const from[] = {
        "Protocol=elo", "RawXMax=4095", "RawYMin=0", "TouchSwapXY=0",
        "TouchXMax=65535", "Verified=9600", "TouchCalRevision=7",
        "TouchCalCrc=64140ACE", "[Calibration COM1]"
    };
    static const char *const to[] = {
        "Protocol=ELO", "RawXMax=65536", "RawYMin=+0", "TouchSwapXY=2",
        "XMax=65535", "Verified=09600", "TouchCalRevision=0",
        "TouchCalCrc=64140ace", "[ Calibration COM1 ]"
    };
    struct rdch_ini ini;
    unsigned int i;
    const char *p;

    CHECK(parse(&ini, good) == RDCH_INI_CANONICAL);
    for (i = 0; i < sizeof from / sizeof from[0]; ++i) {
        p = strstr(good, from[i]);
        sprintf(out, "%.*s%s%s", (int)(p - good), good, to[i], p + strlen(from[i]));
        CHECK(parse(&ini, out) == RDCH_INI_BINDING_DAMAGE);
    }
    p = strstr(good, "Verified=");
    sprintf(out, "%.*s; inserted\r\n%s", (int)(p - good), good, p);
    CHECK(parse(&ini, out) == RDCH_INI_BINDING_DAMAGE);
    p = strstr(good, "RawYMin=");
    sprintf(out, "%.*sRawYMax=4095\r\nRawYMin=0\r\n%s",
            (int)(p - good), good, p + strlen("RawYMin=0\r\nRawYMax=4095\r\n"));
    CHECK(parse(&ini, out) == RDCH_INI_BINDING_DAMAGE);
    return 0;
}

static int exact_image_cap(void)
{
    struct rdch_ini ini;
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_binding binding;
    struct rdch_ini_section section;
    struct rdch_recover_observation observation = {0};
    struct rdch_recover_decision decision;
    rdch_u32 len;
    unsigned marked;
    rdch_u32 pos, remain;

    observation.entry = RDCH_OK;
    observation.file[RDCH_NEW] = RDCH_V;
    observation.file[RDCH_RDY] = RDCH_V;
    observation.file[RDCH_BAK] = RDCH_V;
    for (marked = 0; marked <= 1; ++marked) {
        pos = marked ? sizeof HEAD - 1 : 0;
        memcpy(large, HEAD, pos);
        while (pos + 256UL <= RDCH_INI_MAX - 128UL) {
            memset(large + pos, 'x', 256);
            large[pos] = ';';
            memcpy(large + pos + 254, "\r\n", 2);
            pos += 256;
        }
        remain = RDCH_INI_MAX - pos - (sizeof END - 1);
        memset(large + pos, 'x', remain + 1);
        large[pos] = ';';
        memcpy(large + RDCH_INI_MAX - (sizeof END + 1), "\r\n" END,
               sizeof END + 1);
        CHECK(rdch_ini_parse(&ini, large, RDCH_INI_MAX) ==
              (marked ? RDCH_INI_CANONICAL : RDCH_INI_LEGACY));
        if (marked) {
            CHECK(rdch_ini_build(&ini, &edit, out, RDCH_INI_MAX, &len) ==
                  RDCH_INI_CANONICAL);
            CHECK(len == RDCH_INI_MAX && memcmp(out, large, len) == 0);
        }
        /* Insert one byte inside the last comment, leaving exact framing. */
        memmove(large + pos + 2, large + pos + 1, RDCH_INI_MAX - pos - 1);
        CHECK(rdch_ini_parse(&ini, large, RDCH_INI_MAX + 1) == RDCH_INI_TOO_LARGE);
        CHECK(!rdch_ini_salvage_binding(&ini, 0, &binding));
        CHECK(!rdch_ini_salvage_section(&ini, 0, &section));
        len = 1;
        out[0] = '!';
        CHECK(rdch_ini_build(&ini, &edit, out, RDCH_INI_MAX, &len) == RDCH_INI_TOO_LARGE);
        CHECK(len == 0 && out[0] == '!');
        observation.file[RDCH_INI] = RDCH_L;
        decision = rdch_recover(&observation);
        CHECK(decision.row == 1 && decision.action == RDCH_TOO_LARGE);
    }
    return 0;
}

#define SETTINGS "[RDCHID]\r\n; keep exactly\r\nSpeed = 2\r\n\r\n"
#define SEALED_COM TUPLE RANGE \
    "Verified=9600\r\nTouchCalRevision=7\r\nTouchCalCrc=64140ACE\r\n"

static int salvage(void)
{
    static const char *const damaged[] = {
        HEAD SETTINGS SEALED_COM,
        HEAD SETTINGS "[Broken]\r\nmissing equals\r\n" SEALED_COM END
    };
    struct rdch_ini ini;
    struct rdch_ini base;
    struct rdch_ini_binding binding;
    struct rdch_ini_section section;
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_replacements set = {0};
    unsigned i;
    rdch_u32 len;

    for (i = 0; i < sizeof damaged / sizeof damaged[0]; ++i) {
        CHECK(parse(&ini, damaged[i]) == RDCH_INI_FRAMING_DAMAGE);
        CHECK(!rdch_ini_next(&ini, 0, &binding));
        CHECK(rdch_ini_salvage_binding(&ini, 0, &binding));
        CHECK(binding.identified && binding.valid && binding.sealed && binding.com == 1);
        CHECK(rdch_ini_applicable(&binding, 1, 9600));
        set.bindings = &binding;
        set.count = 1;
        set.restamp_all = 1;
        edit.rebuild = 1;
        CHECK(!rdch_ini_salvage_binding(&ini, binding.end, &binding));
        CHECK(rdch_ini_salvage_section(&ini, 0, &section) && section.intact);
        CHECK(section.name.len == 6 && memcmp(section.name.data, "RDCHID", 6) == 0);
        CHECK(section.end - section.start == sizeof SETTINGS - 1);
        CHECK(memcmp(ini.bytes.data + section.start, SETTINGS, sizeof SETTINGS - 1) == 0);
        CHECK(rdch_ini_parse(&base, ini.bytes.data + section.start,
                             section.end - section.start) == RDCH_INI_LEGACY);
        binding.record[60] = 8;
        CHECK(rdch_ini_build_set(&base, &edit, &set, out, RDCH_INI_MAX, &len) ==
              RDCH_INI_CANONICAL);
        CHECK(rdch_ini_parse(&base, out, len) == RDCH_INI_CANONICAL);
        CHECK(rdch_ini_next(&base, 0, &binding) && binding.record[60] == 8);
        CHECK(rdch_ini_applicable(&binding, 1, 9600));
        if (i) {
            CHECK(rdch_ini_salvage_section(&ini, section.end, &section));
            CHECK(!section.intact);
        }
        CHECK(!rdch_ini_salvage_section(&ini, section.end, &section));
        CHECK(rdch_ini_build(&ini, &edit, out, RDCH_INI_MAX, &len) ==
              RDCH_INI_FRAMING_DAMAGE);
    }
    CHECK(parse(&ini, HEAD SETTINGS "[rdchid]\r\nSpeed=3\r\n"
                "[Calibration USB_BAD]\r\nTouchCalData=00\r\n"
                "[Calibration USB_BAD]\r\nTouchCalData=00\r\n") ==
          RDCH_INI_FRAMING_DAMAGE);
    CHECK(rdch_ini_salvage_section(&ini, 0, &section) && !section.intact);
    CHECK(rdch_ini_salvage_section(&ini, section.end, &section) && !section.intact);
    CHECK(rdch_ini_salvage_binding(&ini, 0, &binding));
    CHECK(binding.identified && !binding.valid);
    CHECK(rdch_ini_salvage_binding(&ini, binding.end, &binding));
    CHECK(binding.identified && !binding.valid);
    strcpy(saved, HEAD SETTINGS SEALED_COM);
    strcat(saved, SEALED_COM);
    CHECK(parse(&ini, saved) == RDCH_INI_FRAMING_DAMAGE);
    CHECK(rdch_ini_salvage_binding(&ini, 0, &binding) && binding.identified && !binding.valid);
    CHECK(rdch_ini_salvage_binding(&ini, binding.end, &binding) && !binding.valid);
    CHECK(parse(&ini, HEAD "[Broken]\r\nX=1\r\nx=2\r\n"
                "[Truncated]\r\nY=1") == RDCH_INI_FRAMING_DAMAGE);
    CHECK(rdch_ini_salvage_section(&ini, 0, &section) && !section.intact);
    CHECK(rdch_ini_salvage_section(&ini, section.end, &section) && !section.intact);
    CHECK(parse(&ini, ";RDCHID-STORE=2\r\n" LEGACY) == RDCH_INI_FRAMING_DAMAGE);
    CHECK(rdch_ini_salvage_binding(&ini, 0, &binding));
    CHECK(binding.identified && !binding.valid && !binding.sealed);
    return 0;
}

static int replacement_set(void)
{
    static const char usb[] =
        "[Calibration USB_OTHER]\r\n"
        "TouchCalData=5244433101004000010040000000000000000000000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "0000000001000000737C815A\r\n";
    struct rdch_ini source, damaged, checked;
    struct rdch_ini_binding original[2], replacements[2], read;
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_replacements set = {0};
    rdch_u32 len;

    set.bindings = replacements;
    set.count = 1;
    sprintf(saved, HEAD SETTINGS SEALED_COM "%s" END, usb);
    CHECK(parse(&source, saved) == RDCH_INI_CANONICAL);
    CHECK(rdch_ini_next(&source, 0, &original[0]) && original[0].sealed);
    CHECK(rdch_ini_next(&source, original[0].end, &original[1]) && original[1].sealed);
    replacements[0] = original[1];
    replacements[1] = original[0];
    replacements[0].record[60] = 2;
    replacements[1].record[60] = 8;
    sprintf(large, HEAD SETTINGS "[Calibration COM1]x\r\nSpeed=9\r\n%s%s" END,
            strchr(SEALED_COM, '\n') + 1, usb);
    CHECK(parse(&damaged, large) == RDCH_INI_BINDING_DAMAGE);
    CHECK(rdch_ini_next(&damaged, 0, &read) && read.identified &&
          read.com == 1 && !read.valid);
    CHECK(!rdch_ini_applicable(&read, 1, 9600));
    CHECK(rdch_ini_next(&damaged, read.end, &read) && read.valid && read.sealed);
    CHECK(read.end - read.start == sizeof usb - 1);
    CHECK(memcmp(large + read.start, usb, sizeof usb - 1) == 0);
    CHECK(!rdch_ini_next(&damaged, read.end, &read));
    edit.key = "Speed";
    edit.value = "3";
    set.bindings = &replacements[1];
    CHECK(rdch_ini_build_set(&damaged, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_CANONICAL);
    out[len] = 0;
    CHECK(strstr(out, "Speed=3\r\n") && strstr(out, usb));
    CHECK(!strstr(out, "[Calibration COM1]x") && !strstr(out, "Speed=9"));
    CHECK(rdch_ini_parse(&checked, out, len) == RDCH_INI_CANONICAL);
    CHECK(rdch_ini_next(&checked, 0, &read) && read.valid && read.record[60] == 8);
    sprintf(large, HEAD SETTINGS "[Calibration COM1\r\n%s%s" END,
            strchr(SEALED_COM, '\n') + 1, usb);
    CHECK(parse(&damaged, large) == RDCH_INI_FRAMING_DAMAGE);
    CHECK(!rdch_ini_next(&damaged, 0, &read));
    set.bindings = replacements;
    edit.key = 0;

    strcpy(large, saved);
    strstr(large, "RawXMax=4095")[8] = '3';
    strstr(large, "TouchCalData=5")[13] = '0';
    CHECK(parse(&damaged, large) == RDCH_INI_BINDING_DAMAGE);
    CHECK(rdch_ini_next(&damaged, 0, &read) && !read.valid);
    CHECK(rdch_ini_next(&damaged, read.end, &read) && !read.valid);
    edit.rebuild = 1;
    CHECK(rdch_ini_build_set(&damaged, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_BINDING_DAMAGE && len == 0);
    set.count = 2;
    CHECK(rdch_ini_build_set(&damaged, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_CANONICAL);
    CHECK(rdch_ini_parse(&checked, out, len) == RDCH_INI_CANONICAL);
    CHECK(memcmp(out + sizeof HEAD - 1 + sizeof ";RDCHID-REBUILD=1\r\n" - 1,
                 SETTINGS, sizeof SETTINGS - 1) == 0);
    CHECK(rdch_ini_next(&checked, 0, &read) && read.record[60] == 8);
    CHECK(rdch_ini_next(&checked, read.end, &read) && read.record[60] == 2);
    CHECK(!rdch_ini_next(&checked, read.end, &read));
    set.restamp_all = 1;
    set.count = 1;
    CHECK(rdch_ini_build_set(&source, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_BINDING_DAMAGE);
    set.count = 2;
    CHECK(rdch_ini_build_set(&source, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_CANONICAL);
    CHECK(rdch_ini_parse(&checked, out, len) == RDCH_INI_CANONICAL);
    CHECK(rdch_ini_next(&checked, 0, &read) && read.record[60] == 8);
    CHECK(rdch_ini_next(&checked, read.end, &read) && read.record[60] == 2);
    replacements[1] = replacements[0];
    set.restamp_all = 0;
    CHECK(rdch_ini_build_set(&source, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_BINDING_DAMAGE);
    set.restamp_all = 1;
    CHECK(parse(&source, SETTINGS) == RDCH_INI_LEGACY);
    replacements[1] = original[0];
    replacements[1].record[60] = 8;
    CHECK(rdch_ini_build_set(&source, &edit, &set, out, RDCH_INI_MAX, &len) ==
          RDCH_INI_CANONICAL);
    CHECK(rdch_ini_parse(&checked, out, len) == RDCH_INI_CANONICAL);
    CHECK(rdch_ini_next(&checked, 0, &read) && read.record[60] == 2);
    CHECK(rdch_ini_next(&checked, read.end, &read) && read.record[60] == 8);
    CHECK(!rdch_ini_next(&checked, read.end, &read));
    return 0;
}

static int blank_and_rebuild(void)
{
    static const char blank[] =
        "[Calibration COM4]\r\nProtocol=penmount\r\nRawXMin=0\r\n"
        "RawXMax=0\r\nRawYMin=0\r\nRawYMax=0\r\nTouchSwapXY=0\r\n"
        "TouchInvertX=0\r\nTouchInvertY=0\r\n" RANGE;
    struct rdch_ini ini;
    struct rdch_ini_binding binding;
    struct rdch_ini_edit edit = {0};
    struct rdch_ini_span retained[8];
    char images[8][80];
    rdch_u32 len;
    unsigned int i;

    sprintf(saved, "%sVerified=0\r\n", blank);
    CHECK(parse(&ini, saved) == RDCH_INI_LEGACY);
    CHECK(rdch_ini_next(&ini, 0, &binding) && binding.record[6] == 0);
    CHECK(!rdch_ini_applicable(&binding, 3, 19200));
    sprintf(saved, "%sVerified=19200\r\n", blank);
    CHECK(parse(&ini, saved) == RDCH_INI_LEGACY);
    CHECK(rdch_ini_next(&ini, 0, &binding) && binding.record[6] == 0);
    CHECK(rdch_ini_applicable(&binding, 3, 19200));
    CHECK(parse(&ini, "") == RDCH_INI_LEGACY);
    edit.rebuild = 1;
    edit.retained = retained;
    for (i = 0; i < 8; ++i) {
        sprintf(images[i], HEAD ";RDCHID-REBUILD=%u\r\n" END, i + 1);
        retained[i].data = images[i];
        retained[i].len = (rdch_u32)strlen(images[i]);
    }
    edit.retained_count = 7;
    CHECK(rdch_ini_build(&ini, &edit, out, 32768, &len) == RDCH_INI_CANONICAL);
    CHECK(len == retained[7].len && memcmp(out, images[7], len) == 0);
    edit.retained_count = 8;
    CHECK(rdch_ini_build(&ini, &edit, out, 32768, &len) == RDCH_INI_UNAVAILABLE);
    CHECK(rdch_ini_build(&ini, &edit, out, 1, &len) == RDCH_INI_UNAVAILABLE);
    edit.rebuild = 0;
    edit.key = "X";
    memset(saved, 'v', 255);
    saved[255] = 0;
    edit.value = saved;
    CHECK(rdch_ini_build(&ini, &edit, out, 32768, &len) == RDCH_INI_TOO_LARGE);
    return 0;
}

/* the legacy ELO and the PenMount 6000 / 3000 protocols of twser.c (TW_SER_ELO6B 5 to
   TW_SER_PM3000 9) are stored and read back by name */
static int newer_protocols(void)
{
    static const char *const names[] = {
        "elo6b", "elo4b", "elo3b", "penmount6000", "penmount3000"
    };
    struct rdch_ini ini;
    struct rdch_ini_binding binding;
    unsigned int i;

    for (i = 0; i < 5; ++i) {
        sprintf(saved, "[Calibration COM2]\r\nProtocol=%s\r\nRawXMin=0\r\n"
            "RawXMax=4095\r\nRawYMin=0\r\nRawYMax=4095\r\nTouchSwapXY=0\r\n"
            "TouchInvertX=0\r\nTouchInvertY=0\r\n" RANGE "Verified=38400\r\n", names[i]);
        CHECK(parse(&ini, saved) == RDCH_INI_LEGACY);
        CHECK(rdch_ini_next(&ini, 0, &binding));
        CHECK(binding.record[50] == 5 + i && binding.record[51] == 0);
        CHECK(rdch_ini_applicable(&binding, 5 + i, 38400));
        CHECK(!rdch_ini_applicable(&binding, 4 + i, 38400));
    }
    sprintf(saved, "[Calibration COM2]\r\nProtocol=penmount3001\r\nRawXMin=0\r\n"
        "RawXMax=4095\r\nRawYMin=0\r\nRawYMax=4095\r\nTouchSwapXY=0\r\n"
        "TouchInvertX=0\r\nTouchInvertY=0\r\n" RANGE "Verified=38400\r\n");
    CHECK(parse(&ini, saved) == RDCH_INI_BINDING_DAMAGE);
    return 0;
}

int main(void)
{
    rdch_u32 seen[3] = {0xfffffffeUL, 0xffffffffUL, 0}, next;
    int failed;

    CHECK(rdch_revision_compare(1, 0xffffffffUL) == 1);
    CHECK(rdch_revision_compare(0x80000001UL, 1) == 2);
    CHECK(rdch_revision_next(seen, 3, 0, &next) && next == 1);
    seen[0] = 1;
    seen[1] = 0x80000000UL;
    CHECK(!rdch_revision_next(seen, 3, 0, &next));
    seen[1] = 0x60000000UL;
    seen[2] = 0xc0000000UL;
    CHECK(!rdch_revision_next(seen, 3, 0, &next));
    failed = exact_image_cap();
    failed |= salvage();
    failed |= replacement_set();
    if (failed || seals() || images() || damage_and_limits() ||
        canonical_tuple_spelling() || blank_and_rebuild() || newer_protocols())
        return 1;
    puts("INI format checks passed");
    return 0;
}
