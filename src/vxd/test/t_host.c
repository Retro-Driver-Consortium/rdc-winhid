/* t_host.c - host tests, built and run on the build machine (wcl386 -bt=nt).
   hidmouse.c against a mouse (wheel and AC Pan), a touch screen and a pen report
   descriptor; the option parser hostopt.c. */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "core.h"
#include "usb.h"
#include "hostopt.h"

/* ---- the core services, stubbed for the host test (memset and strncmp come from the
   library, whose 4-byte size parameters match core.h's u32) ---- */
struct wincb *cb;
static struct wincb cbstorage;
u32 dbg_level;

void *kmalloc(u32 size)
{
    void *p = malloc(size);
    if (p) memset(p, 0, size);
    return p;
}

void kfree(void *p)
{
    free(p);
}

void kprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static int last_abs, last_x, last_y, last_dz, last_dw, last_buttons;
static unsigned mouse_events;

void plat_mouse(int dx, int dy, int dz, int dw, int buttons)
{
    mouse_events++;
    last_abs = 0;
    last_x = dx; last_y = dy; last_dz = dz; last_dw = dw; last_buttons = buttons;
}

void plat_mouse_abs(int x, int y, int dz, int dw, int buttons)
{
    mouse_events++;
    last_abs = 1;
    last_x = x; last_y = y; last_dz = dz; last_dw = dw; last_buttons = buttons;
}

#include "hidmouse.c"
#include "hostopt.c"

static int fails, checks;

static void check(int ok, const char *what)
{
    checks++;
    if (ok) return;
    printf("FAIL: %s\n", what);
    fails++;
}

static void mouse_fields(int abs, int x, int y, int dz, int dw, int buttons, const char *dev)
{
    char what[64];
    sprintf(what, "%s: absolute flag", dev);
    check(last_abs == abs, what);
    sprintf(what, "%s: x", dev);
    check(last_x == x, what);
    sprintf(what, "%s: y", dev);
    check(last_y == y, what);
    sprintf(what, "%s: wheel (dz)", dev);
    check(last_dz == dz, what);
    sprintf(what, "%s: pan (dw)", dev);
    check(last_dw == dw, what);
    sprintf(what, "%s: buttons", dev);
    check(last_buttons == buttons, what);
}

int main(void)
{
    struct hiddev *h;
    /* mouse: buttons 1-5, X/Y relative, wheel, AC Pan */
    static const u8 mouse_rd[] = {
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x05,0x09, 0x19,0x01, 0x29,0x05, 0x15,0x00, 0x25,0x01, 0x95,0x05, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x03, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x09,0x38, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x03, 0x81,0x06,
        0x05,0x0C, 0x0A,0x38,0x02, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x01, 0x81,0x06,
        0xC0
    };
    static const u8 mouse_rep[] = { 0x09, 0xFB, 0x0A, 0xFF, 0x02 };
    /* mouse after an earlier collection that shares its report id: the fields still land in
       the right report bytes (the joystick collection's input occupies the first byte) */
    static const u8 mouse2_rd[] = {
        0x85,0x05,
        0x05,0x01, 0x09,0x04, 0xA1,0x01,
        0x09,0x30, 0x15,0x00, 0x25,0xFF, 0x75,0x08, 0x95,0x01, 0x81,0x02,
        0xC0,
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x05, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02, 0x81,0x06,
        0xC0
    };
    static const u8 implicit_mouse_rd[] = {
        0x05,0x01, 0x19,0x02, 0xA1,0x01,
        0x09,0x30, 0x09,0x31, 0x75,0x08, 0x95,0x02, 0x81,0x06, 0xC0
    };
    static const u8 mouse2_rep[] = { 0x05, 0xAA, 0x05, 0xFB, 0x02 };
    /* mouse after an earlier collection sharing its report id, the id redeclared before the
       mouse collection: the fields still start after the joystick byte, not over it */
    static const u8 mouse2b_rd[] = {
        0x85,0x05,
        0x05,0x01, 0x09,0x04, 0xA1,0x01,
        0x09,0x30, 0x15,0x00, 0x25,0xFF, 0x75,0x08, 0x95,0x01, 0x81,0x02,
        0xC0,
        0x85,0x05,
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x05, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02, 0x81,0x06,
        0xC0
    };
    static const u8 mouse2b_rep[] = { 0x05, 0xAA, 0x05, 0xFB, 0x02 };
    /* mouse with a Push/Pop around a temporary 16-bit field: X/Y use the Report Size, Count
       and logical limits Pop restores, not the temporary ones */
    static const u8 mouse3_rd[] = {
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x05, 0x81,0x01,
        0x05,0x01, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02,
        0xA4,
        0x05,0x06, 0x09,0x20, 0x15,0x00, 0x25,0xFF, 0x75,0x10, 0x95,0x01, 0x81,0x02,
        0xB4,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x81,0x06,
        0xC0
    };
    static const u8 mouse3_rep[] = { 0x05, 0xAA, 0xBB, 0xFB, 0x02 };
    /* mouse with a Push/Pop around a temporary report id: X/Y land in the id Pop restores */
    static const u8 mouse4_rd[] = {
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x85,0x01,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x05, 0x81,0x01,
        0x05,0x01, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02,
        0xA4,
        0x85,0x02,
        0x05,0x06, 0x09,0x20, 0x15,0x00, 0x25,0xFF, 0x75,0x10, 0x95,0x01, 0x81,0x02,
        0xB4,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x81,0x06,
        0xC0
    };
    static const u8 mouse4_rep[] = { 0x01, 0x05, 0xFB, 0x02 };
    /* mouse with a feature report on another id between its fields: the axes after it still
       land in the mouse report */
    static const u8 mouse5_rd[] = {
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x85,0x01,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x05, 0x81,0x01,
        0x85,0x02,
        0x05,0x06, 0x09,0x20, 0x15,0x00, 0x25,0xFF, 0x75,0x08, 0x95,0x01, 0xB1,0x02,
        0x85,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02, 0x81,0x06,
        0xC0
    };
    static const u8 mouse5_rep[] = { 0x01, 0x05, 0xFB, 0x02 };
    /* mouse whose first input on id 1 is constant padding, its buttons and axes on id 2: the
       report id comes from the first field with a usage */
    static const u8 mouse6_rd[] = {
        0x05,0x01, 0x09,0x02, 0xA1,0x01,
        0x85,0x01, 0x95,0x01, 0x75,0x08, 0x81,0x01,
        0x85,0x02,
        0x05,0x09, 0x19,0x01, 0x29,0x03, 0x15,0x00, 0x25,0x01, 0x95,0x03, 0x75,0x01, 0x81,0x02,
        0x95,0x01, 0x75,0x05, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x81, 0x25,0x7F, 0x75,0x08, 0x95,0x02, 0x81,0x06,
        0xC0
    };
    static const u8 mouse6_rep[] = { 0x02, 0x05, 0xFB, 0x02 };
    /* touch screen: tip switch, absolute X/Y */
    static const u8 touch_rd[] = {
        0x05,0x0D, 0x09,0x04, 0xA1,0x01,
        0x09,0x42, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01, 0x81,0x02,
        0x75,0x07, 0x95,0x01, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x00, 0x26,0xFF,0x7F, 0x75,0x10, 0x95,0x02, 0x81,0x02,
        0xC0
    };
    static const u8 touch_rep[] = { 0x01, 0x00, 0x00, 0xFF, 0x7F };
    /* pen: tip switch, barrel, absolute X/Y */
    static const u8 pen_rd[] = {
        0x05,0x0D, 0x09,0x02, 0xA1,0x01,
        0x09,0x42, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01, 0x81,0x02,
        0x09,0x44, 0x75,0x01, 0x95,0x01, 0x81,0x02,
        0x75,0x06, 0x95,0x01, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x00, 0x26,0xFF,0x7F, 0x75,0x10, 0x95,0x02, 0x81,0x02,
        0xC0
    };
    static const u8 pen_rep[] = { 0x03, 0xFF, 0x7F, 0x00, 0x00 };
    /* pen: tip switch, barrel and eraser (both button 2), absolute X/Y */
    static const u8 pen2_rd[] = {
        0x05,0x0D, 0x09,0x02, 0xA1,0x01,
        0x09,0x42, 0x15,0x00, 0x25,0x01, 0x75,0x01, 0x95,0x01, 0x81,0x02,
        0x09,0x44, 0x75,0x01, 0x95,0x01, 0x81,0x02,
        0x09,0x45, 0x75,0x01, 0x95,0x01, 0x81,0x02,
        0x75,0x05, 0x95,0x01, 0x81,0x01,
        0x05,0x01, 0x09,0x30, 0x09,0x31, 0x15,0x00, 0x26,0xFF,0x7F, 0x75,0x10, 0x95,0x02, 0x81,0x02,
        0xC0
    };
    static const u8 pen2_rep[] = { 0x03, 0xFF, 0x7F, 0x00, 0x00 };
    static const u8 pen2_eraser_rep[] = { 0x05, 0xFF, 0x7F, 0x00, 0x00 };
    static const u8 pen2_both_rep[] = { 0x07, 0xFF, 0x7F, 0x00, 0x00 };

    fails = 0;

    h = hid_mouse_new(mouse_rd, (int)sizeof(mouse_rd));
    check(h != NULL, "mouse: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse_rep, sizeof(mouse_rep));
        mouse_fields(0, -5, 10, -1, 2, 0x09, "mouse");
        hid_mouse_release_buttons(h);
        mouse_fields(0, 0, 0, 0, 0, 0, "mouse release without a sink");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(implicit_mouse_rd, (int)sizeof(implicit_mouse_rd));
    check(h == NULL, "mouse application needs an explicit Usage");
    if (h) hid_mouse_free(h);

    h = hid_mouse_new(mouse2_rd, (int)sizeof(mouse2_rd));
    check(h != NULL, "mouse after an earlier collection: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse2_rep, sizeof(mouse2_rep));
        mouse_fields(0, -5, 2, 0, 0, 0x05, "mouse, earlier collection");
        hid_mouse_input(h, mouse2_rep, sizeof(mouse2_rep) - 1);
        mouse_fields(0, -5, 0, 0, 0, 0x05, "mouse, missing Y with poison byte");
        mouse_events = 0;
        hid_mouse_input(h, mouse2_rep, 0);
        check(mouse_events == 0, "empty numbered report emits no mouse event");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(mouse2b_rd, (int)sizeof(mouse2b_rd));
    check(h != NULL, "mouse, shared id redeclared: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse2b_rep, sizeof(mouse2b_rep));
        mouse_fields(0, -5, 2, 0, 0, 0x05, "mouse, shared id redeclared");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(mouse3_rd, (int)sizeof(mouse3_rd));
    check(h != NULL, "mouse with Push/Pop: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse3_rep, sizeof(mouse3_rep));
        mouse_fields(0, -5, 2, 0, 0, 0x05, "mouse, Push/Pop");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(mouse4_rd, (int)sizeof(mouse4_rd));
    check(h != NULL, "mouse with Push/Pop around a report id: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse4_rep, sizeof(mouse4_rep));
        mouse_fields(0, -5, 2, 0, 0, 0x05, "mouse, Push/Pop report id");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(mouse6_rd, (int)sizeof(mouse6_rd));
    check(h != NULL, "mouse with constant padding on another id first: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse6_rep, sizeof(mouse6_rep));
        mouse_fields(0, -5, 2, 0, 0, 0x05, "mouse, padding on another id first");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(mouse5_rd, (int)sizeof(mouse5_rd));
    check(h != NULL, "mouse with a feature report on another id: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, mouse5_rep, sizeof(mouse5_rep));
        mouse_fields(0, -5, 2, 0, 0, 0x05, "mouse, feature on another id");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(touch_rd, (int)sizeof(touch_rd));
    check(h != NULL, "touch screen: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, touch_rep, sizeof(touch_rep));
        mouse_fields(1, 0, 65535, 0, 0, 0x01, "touch screen");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(pen_rd, (int)sizeof(pen_rd));
    check(h != NULL, "pen: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, pen_rep, sizeof(pen_rep));
        mouse_fields(1, 65535, 0, 0, 0, 0x03, "pen");
        hid_mouse_free(h);
    }

    h = hid_mouse_new(pen2_rd, (int)sizeof(pen2_rd));
    check(h != NULL, "pen with barrel and eraser: hid_mouse_new");
    if (h) {
        hid_mouse_input(h, pen2_rep, sizeof(pen2_rep));
        mouse_fields(1, 65535, 0, 0, 0, 0x03, "pen, barrel");
        hid_mouse_input(h, pen2_eraser_rep, sizeof(pen2_eraser_rep));
        mouse_fields(1, 65535, 0, 0, 0, 0x03, "pen, eraser");
        hid_mouse_input(h, pen2_both_rep, sizeof(pen2_both_rep));
        mouse_fields(1, 65535, 0, 0, 0, 0x03, "pen, barrel and eraser");
        hid_mouse_free(h);
    }

    /* ---- the option parser ---- */
    cb = &cbstorage;
    memset(&cbstorage, 0, sizeof(cbstorage));
    hostopt_parse("/NOI2C /NOTP /NOSMB /NOPS2 /NOKBC /NORELOC /ALL4G /D /COM1 /S");
    check((cb->opts & OPT_NOI2C) != 0, "NOI2C sets OPT_NOI2C");
    check((cb->opts & OPT_NOKBC) != 0, "NOKBC sets OPT_NOKBC");
    check((cb->opts & OPT_DEBUG) != 0, "D sets OPT_DEBUG");
    check((cb->opts & OPT_COM1) != 0, "COM1 sets OPT_COM1");
    check((cb->opts & OPT_SCREEN) != 0, "S sets OPT_SCREEN");
    check((cb->opts2 & OPT2_NOTP) != 0, "NOTP sets OPT2_NOTP");
    check((cb->opts2 & OPT2_NOSMB) != 0, "NOSMB sets OPT2_NOSMB");
    check((cb->opts2 & OPT2_NOPS2) != 0, "NOPS2 sets OPT2_NOPS2");
    check((cb->opts2 & OPT2_NORELOC) != 0, "NORELOC sets OPT2_NORELOC");
    check((cb->opts2 & OPT2_ALL4G) != 0, "ALL4G sets OPT2_ALL4G");

    /* pre-set bits (the WINUSB coexistence check) survive the parse */
    memset(&cbstorage, 0, sizeof(cbstorage));
    cb->opts = OPT_NOI2C;
    hostopt_parse("/NOTP");
    check((cb->opts & OPT_NOI2C) != 0, "parse keeps the pre-set OPT_NOI2C");
    check((cb->opts2 & OPT2_NOTP) != 0, "NOTP sets OPT2_NOTP");

    /* Unrecognized tokens leave options alone and do not stop parsing. */
    memset(&cbstorage, 0, sizeof(cbstorage));
    hostopt_parse("/UNKNOWN:7 /NOTP");
    check(!cb->opts && cb->opts2 == OPT2_NOTP, "unknown option is ignored");

    /* winhid's own switch has no bit; a host asks for it by name */
    memset(&cbstorage, 0, sizeof(cbstorage));
    hostopt_parse("/NOSTICKSCROLL");
    check(!cb->opts && !cb->opts2, "NOSTICKSCROLL sets no platform bit");
    check(hostopt_has("/NOSTICKSCROLL", "NOSTICKSCROLL"), "NOSTICKSCROLL alone is found");
    check(hostopt_has("/D /COM1,-nostickscroll\t/S", "NOSTICKSCROLL"), "NOSTICKSCROLL is found among others");
    check(!hostopt_has("/NOSTICKSCROLLS /NOSTICKSCROL /NOSTICK", "NOSTICKSCROLL"), "similar words are not the switch");
    check(!hostopt_has("", "NOSTICKSCROLL") && !hostopt_has(NULL, "NOSTICKSCROLL"), "no options, no switch");

    if (fails) {
        printf("%d of %d check(s) failed\n", fails, checks);
        return 1;
    }
    printf("t_host: all %d checks passed\n", checks);
    return 0;
}
