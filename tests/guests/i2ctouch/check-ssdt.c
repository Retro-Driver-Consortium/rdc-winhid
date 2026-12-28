/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "winusbnt.h"
#include "acpi.h"
#include "aml.h"
#include "gpio.h"

#define RSDP_ADDR 0xE0000
#define RSDT_ADDR 0xE1000
#define SSDT_ADDR 0xE2000
#define HEADER_SIZE 36

static UCHAR bios[0x20000];

static const char controller[] = "\\_SB.PCI0.SA8_";
static const char device_path[] = "_SB_.PCI0.SA8_.TCH0";
static UCHAR hid_uuid[] = {
    0xF7, 0xF6, 0xDF, 0x3C, 0x67, 0x42, 0x55, 0x45,
    0xAD, 0x05, 0xB3, 0x0A, 0x3D, 0x89, 0x38, 0xDE
};

void *OsMapMmio(UCHAR bus, ULONG phys, ULONG len)
{
    (void)bus;
    if (phys < RSDP_ADDR || phys - RSDP_ADDR >= sizeof(bios) ||
        len > sizeof(bios) - (phys - RSDP_ADDR))
        return NULL;
    return bios + (phys - RSDP_ADDR);
}

void OsUnmapMmio(void *va, ULONG len) { (void)va; (void)len; }
void *OsAlloc(ULONG size) { return calloc(1, size); }
void OsFree(void *ptr) { free(ptr); }
ULONG OsGetConfig(const char *name, ULONG def) { (void)name; return def; }
void UsbMemCpy(void *dst, const void *src, ULONG len) { memcpy(dst, src, len); }
void UsbMemSet(void *dst, int value, ULONG len) { memset(dst, value, len); }
int UsbMemCmp(const void *a, const void *b, ULONG len) { return memcmp(a, b, len); }
void UsbLog(ULONG level, const char *fmt, ...) { (void)level; (void)fmt; }

/* Evaluating the table should require no hardware I/O or delays. */
void OsStallUs(ULONG us) { (void)us; abort(); }
void OsSleepMs(ULONG ms) { (void)ms; abort(); }
ULONG OsTimeMs(void) { abort(); }
UCHAR OsIn8(ULONG port) { (void)port; abort(); }
USHORT OsIn16(ULONG port) { (void)port; abort(); }
ULONG OsIn32(ULONG port) { (void)port; abort(); }
void OsOut8(ULONG port, UCHAR val) { (void)port; (void)val; abort(); }
void OsOut16(ULONG port, USHORT val) { (void)port; (void)val; abort(); }
void OsOut32(ULONG port, ULONG val) { (void)port; (void)val; abort(); }
ULONG OsPciRead(UCHAR bus, UCHAR dev, UCHAR fn, ULONG off, int size)
{
    (void)bus; (void)dev; (void)fn; (void)off; (void)size;
    abort();
}

void OsPciWrite(UCHAR bus, UCHAR dev, UCHAR fn, ULONG off, ULONG val, int size)
{
    (void)bus; (void)dev; (void)fn; (void)off; (void)val; (void)size;
    abort();
}

BOOLEAN GpioResolvePin(const char *ctrl, ULONG pin, GPIO_PIN *out)
{
    (void)ctrl; (void)pin; (void)out;
    abort();
}

void GpioSet(GPIO_PIN *pin, BOOLEAN high) { (void)pin; (void)high; abort(); }
int GpioGet(GPIO_PIN *pin) { (void)pin; abort(); }
void GpioCloseAll(void) {}

static void put32(UCHAR *p, ULONG value)
{
    int i;
    for (i = 0; i < 4; i++)
        p[i] = (UCHAR)(value >> (i * 8));
}

static void checksum(UCHAR *p, size_t len, size_t offset)
{
    size_t i;

    for (i = 0; i < len; i++)
        if (i != offset)
            p[offset] = (UCHAR)(p[offset] - p[i]);
}

static size_t load_firmware(const char *filename)
{
    UCHAR *rsdp = bios;
    UCHAR *rsdt = bios + (RSDT_ADDR - RSDP_ADDR);
    UCHAR *ssdt = bios + (SSDT_ADDR - RSDP_ADDR);
    size_t capacity = sizeof(bios) - (SSDT_ADDR - RSDP_ADDR);
    FILE *file = fopen(filename, "rb");
    size_t len;
    int failed;

    if (!file)
        return 0;
    len = fread(ssdt, 1, capacity, file);
    failed = ferror(file) || !feof(file);
    fclose(file);
    if (failed || len < HEADER_SIZE || memcmp(ssdt, "SSDT", 4) ||
        GET32(ssdt + 4) != len)
        return 0;

    /* Enter through AcpiInit's BIOS scan and let it check the SSDT checksum. */
    memcpy(rsdp, "RSD PTR ", 8);
    put32(rsdp + 16, RSDT_ADDR);
    checksum(rsdp, 20, 8);
    memcpy(rsdt, "RSDT", 4);
    put32(rsdt + 4, HEADER_SIZE + 4);
    rsdt[8] = 1;
    put32(rsdt + HEADER_SIZE, SSDT_ADDR);
    checksum(rsdt, HEADER_SIZE + 4, 9);
    return len;
}

static int match_device(const char *path, const char *hid, const char *cid, void *ctx)
{
    int *matches = ctx;
    (void)cid;
    if (!strcmp(path, device_path) && !strcmp(hid, "PNP0C50"))
        ++*matches;
    return TRUE;
}

static int check_dsm(ULONG function, UCHAR expected_kind, ULONG expected_value)
{
    AML_VAL args[4] = {0};
    AML_VAL out;
    int match;

    args[0].Kind = AMLV_BUF;
    args[0].Buf = hid_uuid;
    args[0].Len = sizeof(hid_uuid);
    AmlSetInt(&args[1], 1);
    AmlSetInt(&args[2], function);
    args[3].Kind = AMLV_PKG;
    if (AmlEvalMethod(device_path, "_DSM", args, 4, &out) != AML_OK)
        return 0;
    match = out.Kind == expected_kind &&
            (expected_kind == AMLV_INT ? out.Int == expected_value :
             out.Len == 1 && out.Buf[0] == expected_value);
    AmlFree(&out);
    return match;
}

static int reject(int status, const char *reason)
{
    fprintf(stderr, "%s\n", reason);
    return status;
}

int main(int argc, char **argv)
{
    size_t len;
    const ACPI_TABLE *table;
    int matches = 0;
    AML_CRS crs;

    if (argc != 2 || !(len = load_firmware(argv[1])))
        return reject(1, "Expected one complete SSDT file");
    if (AcpiInit() != 1 || !(table = AcpiTable(0)) || table->Len != len ||
        table->Sig != ACPI_SIG('S', 'S', 'D', 'T'))
        return reject(2, "ACPI reader rejected the SSDT");
    AmlForEachDevice(match_device, &matches);
    if (matches != 1)
        return reject(3, "AML reader did not find TCH0 with _HID PNP0C50");
    if (!AmlStaticCrs(device_path, &crs) || crs.NI2c != 1 ||
        crs.I2c[0].BadSource || crs.I2c[0].Addr != 0x2C ||
        crs.I2c[0].Speed != 400000 || strcmp(crs.I2c[0].Ctrl, controller) ||
        crs.NGpio)
        return reject(4, "AML reader did not find the expected _CRS resource");
    if (!check_dsm(1, AMLV_INT, 0x20) || !check_dsm(0, AMLV_BUF, 3) ||
        !check_dsm(2, AMLV_BUF, 0))
        return reject(5, "AML reader did not get the expected _DSM results");
    printf("TCH0: PNP0C50, I2C 0x%02x at %lu Hz on %s, descriptor register 0x0020\n",
           crs.I2c[0].Addr, crs.I2c[0].Speed, crs.I2c[0].Ctrl);
    return 0;
}
