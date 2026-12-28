/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdarg.h>
#include "fixture.h"
#include "hidwalk.h"
#include "usb.h"
#ifdef PKG_HID
#include "hidlog.h"
#endif

char dos_i2c_trace[256];
u32 dbg_level = 1;

void *kmalloc(u32 size) { return malloc(size); }
void kfree(void *ptr) { free(ptr); }

#ifndef DOS_I2C_REDIRECT
void kprintf(const char *fmt, ...)
{
    va_list args;

    va_start(args, fmt);
    fputs("log ", stdout);
    vprintf(fmt, args);
    va_end(args);
}
#endif

int ksnprintf(char *buf, u32 len, const char *fmt, ...)
{
    int n;
    va_list args;

    va_start(args, fmt);
    n = vsnprintf(buf, len, fmt, args);
    va_end(args);
#ifdef DOS_I2C_REDIRECT
    printf("probe-log %s", buf);
#endif
    return n;
}

#ifdef PKG_HID
const struct rdch_log_head *hid_log_head(void) { return NULL; }

int rdch_log_allows(const struct rdch_log_head *head, rdch_u32 level)
{
    (void)head;
    return level <= RDCH_LEVEL_NORMAL;
}

void hid_log_emit(const char *line, int length)
{
    printf("package-log %.*s", length, line);
}
#endif

static unsigned pointer_events;

void plat_mouse(int x, int y, int wheel, int pan, int buttons)
{
    pointer_events++;
    printf("relative %d %d %d %d %d\n", x, y, wheel, pan, buttons);
}

void plat_mouse_abs(int x, int y, int wheel, int pan, int buttons)
{
    pointer_events++;
    printf("absolute %d %d %d %d %d\n", x, y, wheel, pan, buttons);
}

void hid_mouse_set_sink(struct hiddev *h, void (*sink)(void *, int, int, int, int, int, int), void *ctx);
int hid_mouse_fallback_id(const struct hiddev *h);
void hid_mouse_use_fallback(struct hiddev *h);

static void record_sink(void *ctx, int abs, int x, int y, int wheel, int pan, int buttons)
{
    (void)ctx;
    printf("sink %d %d %d %d %d %d\n", abs, x, y, wheel, pan, buttons);
}

int main(void)
{
    char op;
    unsigned len, level;
    struct hiddev *dev;

    /* Set the debug level before setup can emit any log lines. */
    if (scanf(" %c", &op) != 1) return 2;
    if (op == '!') {
        if (scanf("%u", &level) != 1) return 2;
        dbg_level = level;
    } else if (ungetc(op, stdin) == EOF) {
        return 2;
    }
    len = ReadBytes(Descriptor, sizeof(Descriptor));
    dev = hid_mouse_new(Descriptor, len);

    printf("new %d\n", dev != NULL);
    while (scanf(" %c", &op) == 1) {
        static unsigned char padded[4097];
        unsigned zeros;

        switch (op) {
        case 'r':
            len = ReadBytes(Report, sizeof(Report));
            Bytes("report", Report, len);
            if (dev) hid_mouse_input(dev, Report, len);
            break;
        case 'p':
            /* Keep the boundary trace readable with the zero prefix elided. */
            if (scanf("%u", &zeros) != 1 || zeros > sizeof(padded)) return 2;
            HidFill(padded, 0, zeros);
            len = ReadBytes(padded + zeros, sizeof(padded) - zeros);
            printf("zero prefix %u\n", zeros);
            Bytes("report suffix", padded + zeros, len);
            if (dev) hid_mouse_input(dev, padded, zeros + len);
            break;
        case 's':
            if (dev) hid_mouse_set_sink(dev, record_sink, NULL);
            break;
        case 'd':
            if (scanf("%u", &zeros) != 1) return 2;
            if (pointer_events != zeros) {
                fprintf(stderr, "pointer events: got %u, expected %u\n", pointer_events, zeros);
                return 2;
            }
            break;
        case 'a':
            if (!dev) break;
#ifdef PKG_HID
            printf("report id %d\n", hid_mouse_report_id(dev));
#endif
            printf("fallback id %d\n", hid_mouse_fallback_id(dev));
            break;
        case 'm':
            if (dev) hid_mouse_use_fallback(dev);
            break;
        default:
            return 2;
        }
    }
    hid_mouse_free(dev);
    puts("free");
    return 0;
}
