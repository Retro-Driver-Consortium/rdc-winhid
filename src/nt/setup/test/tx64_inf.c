/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: test/fakeinf.c test/fakeinf_select.c portinf_select.c portinf_trust.c portinf_api.c portinf_logic.c */
/* s5-tests: x64_inf_family x64_inf_models x64_inf_binding x64_inf_package */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include "../portinf_api.h"
#include "../portinf_x86.h"
#include "../setupreal.h"
#include "fakeinf.h"

/* The INF port on the x64 family (record 0011, section 7.6.8 item 10):
 * the family gate, and the NTamd64 models, install and catalog entries of
 * packages that carry the x86 ones beside them. */

int fakesel_world(const char *, unsigned long, unsigned long, struct real_system *);
int fakesel_stock(const char *, int, const char *, int);

static int errors;
static const char *current;
static char root[MAX_PATH], package[MAX_PATH];
static struct real_system r;
static struct x86_state st;
#define CHECK(e) do { if (!(e)) { ++errors; printf("%s FAIL %d\n", current, __LINE__); } } while (0)

#define MOUSE "{4D36E96F-E325-11CE-BFC1-08002BE10318}"
#define HIDCLASS "{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}"

const struct x86_package x86_packages[X86_ROLE_COUNT] = {
    { X86_PS2, CMP_PS2, "RDCPS2.INF", "rdcps2.cat", "rdcps2.sys", "RDCPS2.Mouse", NULL,
      X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_SMB, 0, NULL, NULL, NULL, NULL, NULL, X86_ROLE_COUNT, 1, 0 },
    { X86_SMOU, 0, NULL, NULL, NULL, NULL, NULL, X86_ROLE_COUNT, 1, 0 },
    { X86_HIDI, 0, NULL, NULL, NULL, NULL, NULL, X86_ROLE_COUNT, 1, 0 },
    { X86_HIDK, 0, NULL, NULL, NULL, NULL, NULL, X86_ROLE_COUNT, 1, 0 },
    { X86_HIDM, 0, NULL, NULL, NULL, NULL, NULL, X86_ROLE_COUNT, 1, 0 },
    { X86_PAD2, 0, NULL, NULL, NULL, NULL, NULL, X86_ROLE_COUNT, 1, 0 },
    { X86_PADX, SETUP_CMP_PAD, "RDCUPADX.INF", "rdcupadx.cat", "rdcupad.sys", "RDCUPAD", NULL,
      X86_ROLE_COUNT, 0x501, 0xffff }
};

static void world(unsigned long major, unsigned long minor, int amd64)
{
    CHECK(fakesel_world(root, major, minor, &r));
    CreateDirectoryA(package, NULL);
    if (amd64) {
        r.family = SETUP_NT_X64;
        r.arch = ARCH_AMD64;
        fakeinf.amd64 = 1;
    }
    strcpy(r.package_dir, package);
    memset(&st, 0, sizeof(st));
    st.r = &r;
    fakeinf_class(MOUSE, "mouclass", "");
    fakeinf_class(HIDCLASS, "", "");
}

static void x64_inf_family(void)
{
    static const struct {
        enum setup_family family;
        enum setup_arch arch;
        unsigned long major, minor;
        int served;
    } rows[] = {
        { SETUP_NT_X64, ARCH_AMD64, 5, 2, 1 }, { SETUP_NT_X64, ARCH_AMD64, 6, 0, 1 },
        { SETUP_NT_X64, ARCH_AMD64, 6, 1, 1 }, { SETUP_NT_X64, ARCH_AMD64, 5, 1, 0 },
        { SETUP_NT_X64, ARCH_X86, 5, 2, 0 }, { SETUP_NT_X86, ARCH_AMD64, 5, 2, 0 },
        { SETUP_NT_X64, ARCH_UNKNOWN, 6, 1, 0 }, { SETUP_NT34, ARCH_X86, 5, 1, 0 },
        { SETUP_NT_X86, ARCH_X86, 5, 1, 1 }, { SETUP_NT_X86, ARCH_X86, 5, 0, 1 }
    };
    struct inf_api api;
    unsigned i;
    for (i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        world(rows[i].major, rows[i].minor, 0);
        r.family = rows[i].family;
        r.arch = rows[i].arch;
        if (!real_inf_api_load(&r, &api) != !rows[i].served) {
            ++errors;
            printf("%s FAIL %d: row %u\n", current, __LINE__, i);
        }
    }
}

static const char models_inf[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=HIDClass\r\n"
    "Provider=\"RDC\"\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "\"RDC\"=Models%s\r\n"
    "\r\n"
    "[Models]\r\n"
    "\"Pad\"=RDCUPAD,USB\\VID_0001&PID_0001\r\n"
    "\r\n"
    "[Models.NT]\r\n"
    "\"Pad\"=RDCUPAD,USB\\VID_0001&PID_0001\r\n"
    "\r\n"
    "[Models.NTx86]\r\n"
    "\"Pad\"=RDCUPAD,USB\\VID_0001&PID_0001\r\n"
    "\r\n"
    "[Models.NTamd64]\r\n"
    "\"Pad\"=RDCUPAD,USB\\VID_0002&PID_0002\r\n"
    "\r\n"
    "[Models.NTamd64.6.1]\r\n"
    "\"Pad\"=RDCUPAD,USB\\VID_0003&PID_0003\r\n";

/* The vendor number of the one pad the models list selects, 0 when none
 * and -1 when the selection holds. */
static int chosen(const char *decorations)
{
    struct x86_instance pads[X86_PAD_LIMIT];
    char path[MAX_PATH], text[2048];
    unsigned n = 99;
    sprintf(text, models_inf, decorations);
    sprintf(path, "%s\\RDCUPADX.INF", package);
    CHECK(fakeinf_write_file(path, text));
    if (x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) != PORT_OK)
        return -1;
    CHECK(n <= 1);
    return n ? pads[0].id[11] - '0' : 0;
}

static void x64_inf_models(void)
{
    static const char *const ids[] = { "USB\\VID_0001&PID_0001", "USB\\VID_0002&PID_0002",
                                       "USB\\VID_0003&PID_0003" };
    char id[64];
    unsigned i, amd64;
    for (amd64 = 0; amd64 < 2; ++amd64) {
        world(5, 2, amd64);
        for (i = 0; i < 3; ++i) {
            sprintf(id, "%s\\S", ids[i]);
            fakeinf_device(id, -1, ids[i], "", HIDCLASS, 1);
        }
        CHECK(chosen(",NTx86,NTamd64") == (amd64 ? 2 : 1));
        CHECK(chosen(",NTamd64,NTamd64.6.1") == (amd64 ? 2 : 1));
        /* An x64 system never reads a section without its architecture. */
        CHECK(chosen("") == (amd64 ? -1 : 1));
        CHECK(chosen(",NT") == (amd64 ? -1 : 1));
        CHECK(chosen(",NTx86") == (amd64 ? -1 : 1));
        CHECK(chosen(",NTia64") == (amd64 ? -1 : 1));
        CHECK(chosen(",NTamd64x") == -1);
    }
    CHECK(chosen(",NTamd64,NTamd64.5.2.1") == -1);
    r.os_major = fakeinf.os_major = 6;
    r.os_minor = fakeinf.os_minor = 1;
    CHECK(chosen(",NTamd64,NTamd64.6.1") == 3);
    CHECK(!fakeinf.open_infs && !fakeinf.open_lists && !fakeinf.open_keys);
}

static void x64_inf_binding(void)
{
    struct x86_instance out;
    int mouse;
    world(5, 2, 1);
    mouse = fakeinf_device("ACPI\\PNP0F13\\4&1&0", -1, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 1);
    strcpy(fakeinf.device[mouse].service, "i8042prt");
    fakeinf_driver_key(mouse, "msmouse.inf", "PS2_Inst", "*pnp0f13", "5.2.3790.1830", "Microsoft");
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_OK);
    CHECK(!strcmp(out.id, "ACPI\\PNP0F13\\4&1&0"));
    CHECK(!fakeinf.open_infs && !fakeinf.open_lists && !fakeinf.open_keys);
}

static const char package_inf[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=Mouse\r\n"
    "Provider=\"RDC\"\r\n"
    "%s"
    "\r\n"
    "[Manufacturer]\r\n"
    "\"RDC\"=RDC,NTamd64\r\n"
    "\r\n"
    "[RDCPS2.Mouse.NT]\r\n"
    "CopyFiles=Other.Copy\r\n"
    "\r\n"
    "[RDCPS2.Mouse.NTamd64]\r\n"
    "CopyFiles=RDCPS2.Copy\r\n"
    "\r\n"
    "[Other.Copy]\r\n"
    "other.sys\r\n"
    "\r\n"
    "[RDCPS2.Copy]\r\n"
    "rdcps2.sys\r\n"
    "%s";

/* Inspect a package of these [Version] lines and extra sections, signed
 * for the INF and the driver file. */
static int inspected(const char *catalog, const char *extra, int *installers)
{
    struct inf_catalog c;
    struct inf_admission a;
    char path[MAX_PATH], text[2048];
    unsigned i;
    sprintf(text, package_inf, catalog, extra);
    sprintf(path, "%s\\RDCPS2.INF", package);
    CHECK(fakeinf_write_file(path, text));
    sprintf(path, "%s\\rdcps2.sys", package);
    CHECK(fakeinf_write_file(path, "MZ fixture"));
    sprintf(path, "%s\\rdcps2.cat", package);
    CHECK(fakeinf_write_file(path, "catalog"));
    for (i = 0; i < FAKEINF_CATALOGS; ++i)
        fakeinf.catalog[i].exists = 0;
    fakeinf_catalog_add("rdcps2.cat", package, "RDCPS2.INF|rdcps2.sys", FAKEINF_WHQL, 1);
    *installers = 1;
    if (!x86_evidence(&st, &x86_packages[X86_PS2], package, &c, &a))
        return 0;
    *installers = a.finish_install;
    return c.declaration && c.exact_catalog && c.exact_sha1_members;
}

static void x64_inf_package(void)
{
    static const char catalog[] = "CatalogFile=rdcps2.cat\r\n";
    int installers;
    world(6, 1, 1);
    CHECK(inspected(catalog, "", &installers) && !installers);
    CHECK(inspected("CatalogFile=other.cat\r\nCatalogFile.NTamd64=rdcps2.cat\r\n", "", &installers));
    CHECK(inspected("CatalogFile=rdcps2.cat\r\nCatalogFile.NTx86=other.cat\r\n", "", &installers));
    CHECK(!inspected("CatalogFile=rdcps2.cat\r\nCatalogFile.NTamd64=other.cat\r\n", "", &installers));
    inspected(catalog, "\r\n[ClassInstall32.NTamd64]\r\nAddReg=X\r\n", &installers);
    CHECK(installers);
    inspected(catalog, "\r\n[ClassInstall32.NTx86]\r\nAddReg=X\r\n", &installers);
    CHECK(!installers);
    CHECK(!fakeinf.open_infs);
}

static const struct {
    const char *name;
    void (*run)(void);
} tests[] = {
    { "x64_inf_family", x64_inf_family }, { "x64_inf_models", x64_inf_models },
    { "x64_inf_binding", x64_inf_binding }, { "x64_inf_package", x64_inf_package }
};

int main(int argc, char **argv)
{
    unsigned i;
    int total = 0;
    GetCurrentDirectoryA(MAX_PATH - 20, root);
    strcpy(package, root);
    strcat(root, "\\WINDOWS");
    strcat(package, "\\package");
    CreateDirectoryA(root, NULL);
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        current = tests[i].name;
        errors = 0;
        tests[i].run();
        if (!errors)
            printf("%s ok\n", current);
        total += errors;
    }
    return total != 0;
}
