/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../host/touchhost.h"
#include "t4-qemu-stubs.h"
#ifndef T4_MODEL_SOURCE
#define T4_MODEL_SOURCE "../../../../nt/i2chid/test/qemu/i2c_hid_dev.c"
#endif
#include T4_MODEL_SOURCE

struct model {
    const char *name;
    const unsigned char *desc;
    unsigned len;
    int slots, range, pen;
};

#define MODEL(rd, slots, range, pen) { #rd, rd, sizeof(rd), slots, range, pen }
static const struct model models[] = {
    MODEL(rd_mtouch, 1, 4095, 0),
    MODEL(rd_mtouch_wide, 1, 32767, 0),
    MODEL(rd_mtouch_parallel, 5, 4095, 0),
    MODEL(rd_mtouch_parallel_wide, 5, 32767, 0),
    MODEL(rd_mpen, 1, 4095, 1),
    MODEL(rd_mpen_wide, 1, 32767, 1),
    MODEL(rd_mpen_parallel, 5, 4095, 1),
    MODEL(rd_mpen_parallel_wide, 5, 32767, 1)
};

static void sink(void *ctx, const struct touchhost_event *event)
{
    (void)ctx;
    (void)event;
}

static int field(const struct tw_field *f, int off, int size, int min, int max)
{
    return f->off == off && f->size == size && f->lmin == min && f->lmax == max;
}

static const char *check_model(void *state, const struct model *m,
                               const unsigned char *desc)
{
    static const unsigned char max_contacts[] = { 2, 5 };
    unsigned char mode[3] = { 0, 0, 0xcc };
    struct tw_hid hid;
    const struct tw_digi *d;
    int screen, mouse, pen, i;

    if (tw_hid_parse(&hid, desc, m->len) != 2 + m->pen)
        return "collection count";
    screen = tw_hid_find(&hid, TW_APP_TOUCHSCREEN);
    mouse = tw_hid_find(&hid, TW_APP_MOUSE);
    pen = tw_hid_find(&hid, TW_APP_PEN);
    if (screen < 0 || !tw_hid_is_touch(&hid)) return "Touch Screen collection";
    if (mouse < 0 || hid.d[mouse].repid != 4 || !hid.d[mouse].rel ||
        hid.d[mouse].inbits != 24 || hid.d[mouse].btn[0].off != 0 ||
        hid.d[mouse].btn[1].off != 1 || hid.d[mouse].btn[2].off != 2)
        return "relative mouse report";
    if ((pen >= 0) != m->pen) return "Pen collection";
    if (pen >= 0) {
        d = &hid.d[pen];
        if (d->repid != 5 || d->nslots != 1 || d->inbits != 56 ||
            !field(&d->s[0].tip, 0, 1, 0, 1) ||
            !field(&d->btn[0], 1, 1, 0, 1) ||
            !field(&d->s[0].range, 2, 1, 0, 1) ||
            !field(&d->s[0].x, 8, 16, 0, m->range) ||
            !field(&d->s[0].y, 24, 16, 0, m->range) ||
            !field(&d->s[0].press, 40, 16, 0, 1023))
            return "pen report layout";
    }
    d = &hid.d[screen];
    if (d->repid != 1 || d->nslots != m->slots) return "touch report slots";
    for (i = 0; i < m->slots; i++) {
        const struct tw_slot *s = &d->s[i];
        int bit = 48 * i;

        if (!field(&s->tip, bit, 1, 0, 1) ||
            !field(&s->conf, bit + 1, 1, 0, 1) ||
            !field(&s->id, bit + 8, 8, 0, 255))
            return "contact flags or identifier";
        if (!field(&s->x, bit + 16, 16, 0, m->range) ||
            !field(&s->y, bit + 32, 16, 0, m->range))
            return "touch axis layout";
    }
    if (!field(&d->scan, 48 * m->slots, 16, 0, 65535))
        return "Scan Time layout";
    if (!field(&d->count, 48 * m->slots + 16, 8, 0, 5))
        return "Contact Count layout";
    if (d->inbits != 48 * m->slots + 24) return "touch report length";
    if (hid.maxc_id != 2 || !field(&hid.maxc, 0, 8, 0, 5) ||
        tw_hid_feature_len(&hid, 2) != sizeof(max_contacts) ||
        tw_hid_maxc_value(&hid, max_contacts, sizeof(max_contacts)) != 5)
        return "Contact Count Maximum feature";
    i = TouchHostInit(state, desc, m->len, NULL, sink, NULL, mode, sizeof(mode), NULL);
    if (i > 0) TouchHostReset(state);
    if (i != 2 || mode[0] != 3 || mode[1] != 2 || mode[2] != 0xcc ||
        !field(&hid.mode, 0, 8, 0, 2))
        return "Input Mode feature";
    return NULL;
}

#define PROTOCOL(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "T4 protocol check failed at line %d: %s\n", __LINE__, #cond); \
        return 0; \
    } \
} while (0)

static void transfer(I2cHidDev *s, const uint8_t *out, unsigned nout,
                     uint8_t *in, unsigned nin)
{
    unsigned i;
    I2CSlave *bus = &s->parent_obj;

    if (nout) {
        hid_ev(bus, I2C_START_SEND);
        for (i = 0; i < nout; i++) hid_send(bus, out[i]);
    }
    if (nin) {
        hid_ev(bus, I2C_START_RECV);
        for (i = 0; i < nin; i++) in[i] = hid_recv(bus);
    }
    hid_ev(bus, I2C_FINISH);
}

static unsigned word(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static void protocol_mode(I2cHidDev *s, unsigned mode)
{
    uint8_t cmd[] = { 0, 4, 0x33, 3, 0, 5, 4, 0, 3, mode };
    transfer(s, cmd, sizeof(cmd), NULL, 0);
}

static void protocol_get(I2cHidDev *s, unsigned request, uint8_t *in, bool split)
{
    uint8_t cmd[] = { 0, 4, request, 2, 0, 5 };
    static const uint8_t data[] = { 0, 5 };
    if (split) {
        transfer(s, cmd, sizeof(cmd), NULL, 0);
        transfer(s, data, sizeof(data), in, REPMAX);
    } else {
        transfer(s, cmd, sizeof(cmd), in, REPMAX);
    }
}

static int check_protocol(const struct model *m)
{
    static const uint8_t physical[] = {
        0xa4, 0x65, 0x11, 0x55, 0x0e, 0x35, 0, 0x46, 0xb8, 0x0b,
        0x09, 0x30, 0x81, 0x02, 0x46, 0x08, 0x07, 0x09, 0x31, 0x81, 0x02, 0xb4
    };
    static const uint8_t desc_reg[] = { 0x20, 0 };
    static const uint8_t report_reg[] = { 0, 1 };
    static const uint8_t reset[] = { 0, 4, 0, 1 };
    static const uint8_t input_reg[] = { 0, 2 };
    uint8_t in[REPMAX], expected[REPMAX], descriptor[sizeof(rd_mpen_parallel_wide)];
    unsigned len = 2 + MT_REPORT_LEN(m->slots), reports, offset, axes = 0;
    I2cHidDev s;
    Error *error = NULL;
    int irq = 0;
    uint32_t *empty_poll = NULL;
    QemuInputEvent event;
    unsigned i;

    memset(&s, 0, sizeof(s));
    s.parent_obj.dev.realized = true;
    s.kind_str = m->pen ? "mpen" : "mtouch";
    s.mt_mode = m->slots == 1 ? "hybrid" : "parallel";
    s.mt_range = m->range;
    s.desc_reg = 0x20;
    for (i = 0; i < ARRAY_SIZE(hid_props); i++) {
        const Property *prop = &hid_props[i];

        if (prop->name && !strcmp(prop->name, "empty-poll")) {
            empty_poll = (uint32_t *)((char *)&s + prop->offset);
            *empty_poll = prop->default_value;
            break;
        }
    }
    PROTOCOL(empty_poll != NULL);
    stub_irq_out = NULL;
    hid_realize(DEVICE(&s), &error);
    PROTOCOL(!error && stub_irq_out != NULL);
    *stub_irq_out = &irq;

    transfer(&s, desc_reg, sizeof(desc_reg), in, 30);
    PROTOCOL(word(in) == 30 && word(in + 4) == m->len && word(in + 10) == len);
    PROTOCOL(word(in + 12) == 0 && word(in + 14) == 0);
    transfer(&s, report_reg, sizeof(report_reg), descriptor, m->len);
    PROTOCOL(!memcmp(descriptor, m->desc, m->len));
    for (offset = 0; offset + sizeof(physical) <= m->len; offset++)
        if (!memcmp(descriptor + offset, physical, sizeof(physical))) axes++;
    PROTOCOL(axes == (unsigned)(m->slots + m->pen));

    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0xffff && !irq);
    transfer(&s, reset, sizeof(reset), NULL, 0);
    PROTOCOL(irq && s.resets == 1);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0 && !irq);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0xffff && !irq);
    *empty_poll = 0;
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0 && !irq);
    transfer(&s, input_reg, sizeof(input_reg), in, len);
    PROTOCOL(word(in) == 0 && !irq);

    protocol_get(&s, 0x32, in, false);
    PROTOCOL(word(in) == 4 && in[2] == 2 && in[3] == 5);
    protocol_get(&s, 0x33, in, true);
    PROTOCOL(word(in) == 4 && in[2] == 3 && in[3] == 0);
    protocol_get(&s, 0x14, in, true);
    PROTOCOL(word(in) == 6 && in[2] == 4 && !in[3] && !irq);

    mt_set_frame(OBJECT(&s), "0:1:50:60;1:1:500:600", &error);
    mt_set_frame(OBJECT(&s), "0:1:60:80", &error);
    PROTOCOL(!error && irq);
    protocol_get(&s, 0x14, in, false);
    PROTOCOL(word(in) == 6 && in[2] == 4 && in[3] == 1 && in[4] == 10 && in[5] == 20);
    PROTOCOL(irq && s.reports == 0);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 6 && in[2] == 4 && in[4] == 0 && irq);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 6 && in[4] == 10 && !irq);

    protocol_mode(&s, 1);
    protocol_get(&s, 0x33, in, false);
    PROTOCOL(in[3] == 1);
    mt_set_frame(OBJECT(&s), "0:0:70:80;7:1:90:100;8:1:110:120", &error);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(!error && word(in) == len && in[2] == 1 && in[4] == 7 &&
             word(in + 5) == 90 && in[len - 1] == 1 && !irq);

    protocol_mode(&s, 2);
    mt_set_frame(OBJECT(&s), "0:1:50:60;1:1:500:600", &error);
    PROTOCOL(!error && irq);
    protocol_get(&s, 0x11, expected, true);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == len && in[2] == 1 && in[len - 1] == 2);
    if (m->slots == 1) {
        PROTOCOL(irq);
        transfer(&s, NULL, 0, in, len);
        PROTOCOL(in[4] == 1 && in[len - 1] == 0);
    }
    PROTOCOL(!memcmp(in, expected, len) && !irq);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0 && !irq && s.input_mode == 2);
    mt_set_frame(OBJECT(&s), "", &error);
    PROTOCOL(!error && irq);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == len && in[2] == 1 && in[len - 1] == 2);
    PROTOCOL(in[3] == 2 && in[4] == 0 && word(in + 5) == 50 && word(in + 7) == 60);
    if (m->slots == 1) {
        unsigned scan = word(in + len - 3);

        PROTOCOL(irq);
        transfer(&s, NULL, 0, in, len);
        PROTOCOL(word(in) == len && in[2] == 1 && in[len - 1] == 0 &&
                 word(in + len - 3) == scan);
    }
    offset = m->slots == 1 ? 3 : 9;
    PROTOCOL(in[offset] == 2 && in[offset + 1] == 1 &&
             word(in + offset + 2) == 500 && word(in + offset + 4) == 600 && !irq);
    mt_set_frame(OBJECT(&s), "", &error);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(!error && word(in) == len && in[2] == 1 &&
             in[3] == 0 && in[len - 1] == 0 && !irq);
    mt_set_frame(OBJECT(&s), "1:1:0:0;1:1:0:0", &error);
    PROTOCOL(error && !irq);
    error = NULL;

    mt_set_frame(OBJECT(&s), "p:1:1:1:100:200:768", &error);
    if (m->pen) {
        PROTOCOL(!error && irq);
        protocol_get(&s, 0x15, expected, false);
        transfer(&s, NULL, 0, in, len);
        PROTOCOL(word(in) == 10 && in[2] == 5 && in[3] == 7 &&
                 word(in + 4) == 100 && word(in + 6) == 200 && word(in + 8) == 768 &&
                 !memcmp(in, expected, 10) && !irq);
        mt_set_frame(OBJECT(&s), "p:0:0:0:100:200:1024", &error);
        PROTOCOL(error && !irq);
        error = NULL;
    } else {
        PROTOCOL(error && !irq);
        error = NULL;
    }

    event.type = INPUT_EVENT_KIND_ABS;
    event.abs.axis = INPUT_AXIS_X;
    event.abs.value = 32767;
    hid_event(DEVICE(&s), NULL, &event);
    event.type = INPUT_EVENT_KIND_BTN;
    event.btn.button = INPUT_BUTTON_LEFT;
    event.btn.down = true;
    hid_event(DEVICE(&s), NULL, &event);
    hid_sync(DEVICE(&s));
    transfer(&s, NULL, 0, in, len);
    if (m->pen) {
        PROTOCOL(in[2] == 5 && in[3] == 5 && word(in + 4) == (unsigned)m->range);
    } else {
        PROTOCOL(in[2] == 1 && (in[3] & 1) && word(in + 5) == (unsigned)m->range);
    }
    event.btn.down = false;
    hid_event(DEVICE(&s), NULL, &event);
    hid_sync(DEVICE(&s));
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(!irq && (m->pen ? in[2] == 5 && in[3] == 0 : in[len - 1] == 1 && !(in[3] & 1)));

    for (reports = 0; reports < QLEN; reports++) mt_set_frame(OBJECT(&s), "", &error);
    PROTOCOL(!error && irq);
    mt_set_frame(OBJECT(&s), "", &error);
    PROTOCOL(error && irq);
    transfer(&s, reset, sizeof(reset), NULL, 0);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0 && !irq);
    transfer(&s, NULL, 0, in, len);
    PROTOCOL(word(in) == 0 && !irq);
    return 1;
}

static int check_mutations(void *state)
{
    static const struct {
        const char *name, *failure;
        unsigned char bytes[8];
        unsigned len, offset;
        unsigned char replacement[3];
        unsigned replace_len;
    } cases[] = {
        { "wrong Input Mode report ID", "Input Mode feature",
          { 0x09, 0x0e, 0xa1, 0x01, 0x85, 0x03 }, 6, 5, { 0x06 }, 1 },
        { "wrong X usage", "collection count",
          { 0x09, 0x30, 0x81, 0x02, 0x46, 0x08, 0x07, 0x09 }, 8, 1, { 0x31 }, 1 },
        { "wrong Contact Count size", "Contact Count layout",
          { 0x09, 0x54, 0x75, 0x08, 0x95, 0x01, 0x81, 0x02 }, 8, 3, { 0x07 }, 1 }
    };
    unsigned char desc[sizeof(rd_mtouch)];
    unsigned i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        const char *failure;
        unsigned off;

        memcpy(desc, rd_mtouch, sizeof(desc));
        for (off = 0; off + cases[i].len <= sizeof(desc); off++)
            if (!memcmp(desc + off, cases[i].bytes, cases[i].len)) break;
        if (off + cases[i].len > sizeof(desc)) {
            fprintf(stderr, "T4 model: mutation target missing for %s\n", cases[i].name);
            return 0;
        }
        memcpy(desc + off + cases[i].offset, cases[i].replacement, cases[i].replace_len);
        failure = check_model(state, &models[0], desc);
        if (!failure || strcmp(failure, cases[i].failure)) {
            fprintf(stderr, "T4 model: %s yielded %s\n", cases[i].name,
                    failure ? failure : "a passing descriptor");
            return 0;
        }
        printf("T4 model: rejected %s\n", cases[i].name);
    }
    return 1;
}

int main(void)
{
    void *state = malloc(TouchHostSize());
    unsigned i;
    int ok;

    if (!state) return 1;
    for (i = 0; i < sizeof(models) / sizeof(models[0]); i++) {
        const char *failure = check_model(state, &models[i], models[i].desc);

        if (failure) {
            fprintf(stderr, "T4 model: %s failed %s\n", models[i].name, failure);
            free(state);
            return 1;
        }
        if (!check_protocol(&models[i])) {
            free(state);
            return 1;
        }
    }
    ok = check_mutations(state);
    free(state);
    if (!ok) return 1;
    printf("T4 model: %u descriptors and stub-QEMU I2C protocol fixtures passed\n", i);
    return 0;
}
