/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: test/fakeinf.c portinf_trust.c portinf_api.c portinf_logic.c */
/* s5-tests: s5_catalog_hashes s5_catalog_pads s5_prompt_admission s5_effective_policy s5_trust_release s5_trust_missing_export */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include "../portinf_api.h"
#include "../portinf_x86.h"
#include "../setupreal.h"
#include "fakeinf.h"

/* Host fixtures of portinf_trust.c (record 0011, section 7.6.8 item 3):
 * package inspection, SHA-1 catalog membership, the driver action trust
 * check on the target, WHQL apart from publisher trust, prompt prediction,
 * the read-only signing policy, release of every handle and context on
 * every path, and the hold on a missing export. Each test builds its
 * package in a folder of a fresh fake world. */

static int errors;
static const char *current;
static char root[MAX_PATH], record[MAX_PATH], pkg[MAX_PATH];
static struct real_system r;
static struct x86_state s;
static const struct x86_package *active;
#define CHECK(e) do { if (!(e)) { ++errors; printf("%s FAIL %d\n", current, __LINE__); } } while (0)

static const struct x86_package rows[] = {
    { X86_PS2, CMP_PS2, "RDCPS2.INF", "rdcps2.cat", "rdcps2.sys", "RDCPS2.Mouse", NULL,
      X86_ROLE_COUNT, 0x500, 0xFFFF },
    { X86_PAD2, SETUP_CMP_PAD, "RDCUPAD2.INF", "rdcupad2.cat", "RDCUPAD.SYS", "RDCUPAD", NULL,
      X86_ROLE_COUNT, 0x500, 0x500 },
    { X86_PADX, SETUP_CMP_PAD, "RDCUPADX.INF", "rdcupadx.cat", "RDCUPAD.SYS", "RDCUPAD", NULL,
      X86_ROLE_COUNT, 0x501, 0xFFFF }
};
#define PS2 (&rows[0])
#define PAD2 (&rows[1])
#define PADX (&rows[2])

static const unsigned long systems[][2] = { { 5, 0 }, { 5, 1 }, { 5, 2 }, { 6, 0 }, { 6, 1 } };

/* The shipped RDCPS2.INF and pad INF shapes; %s are the catalog lines of
 * [Version], the CopyFiles list and extra sections. */
static const char ps2_inf[] =
    "; Fixture PS/2 package\r\n"
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=Mouse\r\n"
    "ClassGUID={4D36E96F-E325-11CE-BFC1-08002BE10318}\r\n"
    "Provider=%%Provider%%\r\n"
    "DriverVer=x,1.2.3.4\r\n"
    "%s"
    "\r\n"
    "[Manufacturer]\r\n"
    "%%Provider%%=RDC,NTamd64\r\n"
    "\r\n"
    "[RDC]\r\n"
    "%%PS2.Desc%%=RDCPS2.Mouse,*PNP0F13\r\n"
    "\r\n"
    "[RDCPS2.Mouse.NT]\r\n"
    "Include=msmouse.inf\r\n"
    "Needs=PS2_Inst\r\n"
    "CopyFiles=RDCPS2.Copy\r\n"
    "\r\n"
    "[RDCPS2.Mouse.NT.Services]\r\n"
    "Include=msmouse.inf\r\n"
    "Needs=PS2_Inst.Services\r\n"
    "AddService=RDCPS2,0,RDCPS2.Service\r\n"
    "\r\n"
    "[RDCPS2.Service]\r\n"
    "ServiceType=1\r\n"
    "StartType=3\r\n"
    "ErrorControl=1\r\n"
    "ServiceBinary=%%12%%\\rdcps2.sys\r\n"
    "\r\n"
    "[DestinationDirs]\r\n"
    "RDCPS2.Copy=12\r\n"
    "\r\n"
    "[RDCPS2.Copy]\r\n"
    "%s"
    "\r\n"
    "%s"
    "[Strings]\r\n"
    "Provider=\"Retro Driver Consortium\"\r\n"
    "PS2.Desc=\"PS/2 Pointing Device (RDC)\"\r\n";

static const char pad_inf[] =
    "; Fixture game pad package\r\n"
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=HIDClass\r\n"
    "ClassGuid={745a17a0-74d3-11d0-b6fe-00a0c90f57da}\r\n"
    "Provider=%%Provider%%\r\n"
    "DriverVer=x,1.2.3.4\r\n"
    "%s"
    "\r\n"
    "[Manufacturer]\r\n"
    "%%Provider%%=Models,NTx86.5.1,NTamd64.5.2\r\n"
    "\r\n"
    "[Models]\r\n"
    "%%Pad%%=RDCUPAD,USB\\VID_0079&PID_18D4\r\n"
    "\r\n"
    "[Models.NTx86.5.1]\r\n"
    "%%Pad%%=RDCUPAD,USB\\VID_366C&PID_0005\r\n"
    "\r\n"
    "[RDCUPAD.NT]\r\n"
    "Include=input.inf\r\n"
    "Needs=HID_Inst.NT\r\n"
    "CopyFiles=RDCUPAD.Copy\r\n"
    "AddReg=RDCUPAD.AddReg\r\n"
    "\r\n"
    "[RDCUPAD.Copy]\r\n"
    "%s"
    "\r\n"
    "[RDCUPAD.AddReg]\r\n"
    "HKR,,RdcUsbPadLayout,0x00010003,0\r\n"
    "\r\n"
    "[RDCUPAD.NT.Services]\r\n"
    "AddService=rdcupad,0x00000002,RDCUPAD.Service\r\n"
    "\r\n"
    "[RDCUPAD.Service]\r\n"
    "ServiceType=1\r\n"
    "StartType=3\r\n"
    "ErrorControl=1\r\n"
    "ServiceBinary=%%12%%\\rdcupad.sys\r\n"
    "\r\n"
    "%s"
    "[Strings]\r\n"
    "Provider=\"Retro Driver Consortium\"\r\n"
    "Pad=\"USB game pad (RDC)\"\r\n";

static void path(char *out, const char *dir, const char *name)
{
    sprintf(out, "%s\\%s", dir, name);
}

static int write_bytes(const char *name, const unsigned char *data, unsigned length)
{
    char p[MAX_PATH];
    HANDLE f;
    DWORD put = 0;
    BOOL ok;
    path(p, pkg, name);
    f = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return 0;
    ok = WriteFile(f, data, length, &put, NULL);
    CloseHandle(f);
    return ok && put == length;
}

static int write_text(const char *name, const char *text)
{
    return write_bytes(name, (const unsigned char *)text, (unsigned)strlen(text));
}

/* --- DER catalogs: PKCS #7 SignedData with one SignerInfo ------------- */

static unsigned tlv(unsigned char *out, unsigned char tag, const unsigned char *content,
                    unsigned length)
{
    unsigned n = 0;
    out[n++] = tag;
    if (length < 0x80) {
        out[n++] = (unsigned char)length;
    } else if (length < 0x100) {
        out[n++] = 0x81;
        out[n++] = (unsigned char)length;
    } else {
        out[n++] = 0x82;
        out[n++] = (unsigned char)(length >> 8);
        out[n++] = (unsigned char)length;
    }
    memmove(out + n, content, length);
    return n + length;
}

static unsigned algorithm(unsigned char *out, int sha1)
{
    static const unsigned char oid_sha1[] = { 0x06, 0x05, 0x2B, 0x0E, 0x03, 0x02, 0x1A, 0x05, 0x00 };
    static const unsigned char oid_sha256[] = { 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03,
                                                0x04, 0x02, 0x01, 0x05, 0x00 };
    return sha1 ? tlv(out, 0x30, oid_sha1, sizeof(oid_sha1)) :
                  tlv(out, 0x30, oid_sha256, sizeof(oid_sha256));
}

/* primary is the SignerInfo digest; listed the digestAlgorithms set. */
static unsigned catalog_der(unsigned char *out, int primary_sha1, int list_sha1, int list_sha256)
{
    static const unsigned char signed_oid[] = { 0x06, 0x09, 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D,
                                                0x01, 0x07, 0x02 };
    static const unsigned char ctl_oid[] = { 0x06, 0x09, 0x2B, 0x06, 0x01, 0x04, 0x01, 0x82,
                                             0x37, 0x0A, 0x01 };
    static const unsigned char version[] = { 0x02, 0x01, 0x01 };
    static const unsigned char issuer[] = { 0x30, 0x05, 0x30, 0x00, 0x02, 0x01, 0x01 };
    static const unsigned char tail[] = { 0x30, 0x00, 0x04, 0x00 };
    unsigned char set[64], signer[128], signers[160], body[512], data[600], outer[700];
    unsigned n = 0, m = 0, k;
    if (list_sha1)
        n += algorithm(set + n, 1);
    if (list_sha256)
        n += algorithm(set + n, 0);
    memcpy(signer, version, sizeof(version));
    m = sizeof(version);
    memcpy(signer + m, issuer, sizeof(issuer));
    m += sizeof(issuer);
    m += algorithm(signer + m, primary_sha1);
    memcpy(signer + m, tail, sizeof(tail));
    m += sizeof(tail);
    k = tlv(signers, 0x30, signer, m);
    memcpy(body, version, sizeof(version));
    m = sizeof(version);
    m += tlv(body + m, 0x31, set, n);
    m += tlv(body + m, 0x30, ctl_oid, sizeof(ctl_oid));
    body[m++] = 0xA0;
    body[m++] = 0x00;
    m += tlv(body + m, 0x31, signers, k);
    k = tlv(data, 0x30, body, m);
    memcpy(outer, signed_oid, sizeof(signed_oid));
    n = sizeof(signed_oid);
    n += tlv(outer + n, 0xA0, data, k);
    return tlv(out, 0x30, outer, n);
}

/* --- worlds ------------------------------------------------------------ */

static const char *default_catalog_line(const struct x86_package *p)
{
    static char line[96];
    sprintf(line, "CatalogFile = %s\r\n", p->catalog);
    return line;
}

static const char *default_copy(const struct x86_package *p)
{
    return p == PS2 ? "rdcps2.sys\r\n" : "rdcupad.sys\r\n";
}

static void write_inf(const struct x86_package *p, const char *version, const char *copy,
                      const char *extra)
{
    static char text[8192];
    sprintf(text, p == PS2 ? ps2_inf : pad_inf, version, copy, extra);
    CHECK(write_text(p->inf, text));
}

/* Replace the package's source catalog: its file and its fake record of
 * the INF and SYS members. */
static int sign(const struct x86_package *p, enum fakeinf_trust trust, int sha1_signature,
                int primary_sha1, int list_sha1, int list_sha256)
{
    unsigned char der[1024];
    char members[160];
    unsigned i;
    int c;
    for (i = 0; i < FAKEINF_CATALOGS; ++i)
        if (fakeinf.catalog[i].exists && !fakeinf.catalog[i].registered &&
            !_stricmp(fakeinf.catalog[i].name, p->catalog))
            fakeinf.catalog[i].exists = 0;
    CHECK(write_bytes(p->catalog, der, catalog_der(der, primary_sha1, list_sha1, list_sha256)));
    sprintf(members, "%s|%s", p->inf, p->sys);
    c = fakeinf_catalog_add(p->catalog, pkg, members, trust, sha1_signature);
    CHECK(c >= 0);
    if (c >= 0 && trust == FAKEINF_PUBLISHER)
        strcpy(fakeinf.catalog[c].signer, "Retro Driver Consortium");
    return c;
}

static void world(unsigned long major, unsigned long minor, const struct x86_package *p)
{
    char sys[MAX_PATH];
    CHECK(fakeinf_init(root, major, minor));
    CreateDirectoryA(record, NULL);
    path(sys, record, "INF");
    CreateDirectoryA(sys, NULL);
    CreateDirectoryA(pkg, NULL);
    write_inf(p, default_catalog_line(p), default_copy(p), "");
    path(sys, pkg, p->sys);
    CHECK(fakeinf_write_file(sys, p == PS2 ? "MZ fixture pointer driver" : "MZ fixture pad driver"));
    sign(p, FAKEINF_WHQL, 1, 1, 1, 0);
    memset(&r, 0, sizeof(r));
    r.family = SETUP_NT_X86;
    r.arch = ARCH_X86;
    r.os_major = major;
    r.os_minor = minor;
    strcpy(r.system_root, root);
    strcpy(r.record_dir, record);
    strcpy(r.package_dir, pkg);
    memset(&s, 0, sizeof(s));
    s.r = &r;
    active = p;
}

static int observe(struct inf_catalog *c, struct inf_admission *a)
{
    return x86_evidence(&s, active, pkg, c, a);
}

static int finish_install(void)
{
    struct inf_catalog c;
    struct inf_admission a;
    return !observe(&c, &a) || a.finish_install;
}

/* The package passes the inspection and the catalog gate of its row. */
static int accepted(const struct x86_package *p)
{
    struct inf_catalog c;
    struct inf_admission a;
    active = p;
    return observe(&c, &a) &&
           inf_catalog_accepted(inf_route_row(r.os_major, r.os_minor), &c);
}

static int all_released(void)
{
    char sys[MAX_PATH], moved[MAX_PATH];
    int files, ok;
    path(sys, pkg, active->sys);
    path(moved, pkg, "moved.tmp");
    /* No handle of the code under test is left open on a package file. */
    DeleteFileA(moved);
    files = MoveFileA(sys, moved) && MoveFileA(moved, sys);
    ok = files && !fakeinf.open_infs && !fakeinf.open_catalogs && !fakeinf.open_admins &&
         !fakeinf.open_catinfo && !fakeinf.open_certs && !fakeinf.open_keys;
    if (!ok)
        printf("%s: fault at %u left files %d, INF %u, catalog %u, admin %u, context %u, "
               "certificate %u, key %u\n", current, fakeinf.fault_at, !files, fakeinf.open_infs,
               fakeinf.open_catalogs, fakeinf.open_admins, fakeinf.open_catinfo, fakeinf.open_certs,
               fakeinf.open_keys);
    return ok;
}

/* A registered catalog (oem<n>.cat in the system database) naming the INF. */
static int register_catalog(const char *name, const char *oem, enum fakeinf_trust trust,
                            const char *inf)
{
    int c = fakeinf_catalog_add(name, pkg, inf, trust, 1);
    CHECK(c >= 0);
    if (c >= 0) {
        fakeinf.catalog[c].registered = 1;
        strcpy(fakeinf.catalog[c].oem_name, oem);
        strcpy(fakeinf.catalog[c].signer, "Other Publisher");
    }
    return c;
}

/* --- s5_catalog_hashes: the target half -------------------------------- */

static void s5_catalog_hashes(void)
{
    struct inf_catalog c;
    struct inf_admission a;
    char sys[MAX_PATH], text[MAX_PATH];
    unsigned i;
    int k;
    for (i = 0; i < 5; ++i) {
        enum inf_row row = (enum inf_row)i;
        world(systems[i][0], systems[i][1], PS2);
        CHECK(accepted(PS2));
        CHECK(observe(&c, &a) && inf_catalog_accepted(row, &c) && c.verified_on == row);
        CHECK(c.declaration && c.exact_catalog && c.exact_sha1_members && c.sha1_signature);
        CHECK(fakeinf.wvt_driver_action && fakeinf.wvt_ui == 2 && fakeinf.wvt_revocation == 0 &&
              fakeinf.wvt_union == 2);
        CHECK(fakeinf.wvt_provflags == (i >= 3 ? 0x1010UL : 0x10UL));
        /* Both members and the registered-catalog lookup were checked. */
        CHECK(fakeinf_trace_find("CryptCATGetMemberInfo", 1) &&
              fakeinf_trace_find("CryptCATAdminEnumCatalogFromHash", 1));
        /* SHA-256-only members: no SHA-1 tag names the SYS. */
        for (k = 0; k < FAKEINF_CATALOGS; ++k)
            if (fakeinf.catalog[k].exists && !_stricmp(fakeinf.catalog[k].name, "rdcps2.cat"))
                strcpy(fakeinf.catalog[k].member[1].tag,
                       "0123456789ABCDEF0123456789ABCDEF01234567");
        CHECK(!accepted(PS2));
        CHECK(observe(&c, &a) && !c.exact_sha1_members && !inf_catalog_accepted(row, &c));
        /* SHA-256-only signature: rejected before 7 by the OS, on 7 by its signer. */
        sign(PS2, FAKEINF_WHQL, 0, 0, 0, 1);
        CHECK(observe(&c, &a) && !c.sha1_signature && !inf_catalog_accepted(row, &c));
        CHECK(c.signature_accepted == (row == INF_7));
        /* A dual signature with the SHA-1 signer first is accepted. */
        sign(PS2, FAKEINF_WHQL, 1, 1, 1, 1);
        CHECK(accepted(PS2));
        /* A SHA-256 primary signer is not made SHA-1 by the listed algorithms. */
        sign(PS2, FAKEINF_WHQL, 1, 0, 1, 1);
        CHECK(observe(&c, &a) && !c.sha1_signature && !inf_catalog_accepted(row, &c));
        /* An intact signature with an unknown root: the 5.x policy decides
         * alone, and 6.x x86 asks. */
        sign(PS2, FAKEINF_UNTRUSTED, 1, 1, 1, 0);
        CHECK(observe(&c, &a) && c.signature_accepted &&
              a.trusted_catalog && !a.whql && !a.trusted_publisher);
        /* A catalog the OS rejects. */
        sign(PS2, FAKEINF_UNSIGNED, 1, 1, 1, 0);
        CHECK(observe(&c, &a) && !c.signature_accepted && c.verified_on == INF_ROW_COUNT);
        /* A tampered member. */
        sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
        CHECK(accepted(PS2));
        path(sys, pkg, "rdcps2.sys");
        CHECK(fakeinf_write_file(sys, "MZ tampered pointer driver"));
        CHECK(!accepted(PS2));
        CHECK(observe(&c, &a) && !c.exact_sha1_members && !c.signature_accepted);
    }

    /* [Version] must name the row's catalog, with the x86 decoration first. */
    world(5, 1, PS2);
    write_inf(PS2, "", default_copy(PS2), "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));
    CHECK(observe(&c, &a) && !c.declaration && !c.exact_catalog && !inf_catalog_accepted(INF_XP, &c));
    write_inf(PS2, "CatalogFile=other.cat\r\n", default_copy(PS2), "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));
    write_inf(PS2, "CatalogFile=other.cat\r\nCatalogFile.NTx86=rdcps2.cat\r\n", default_copy(PS2), "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(accepted(PS2));
    write_inf(PS2, "CatalogFile=rdcps2.cat\r\nCatalogFile.NT=other.cat\r\n", default_copy(PS2), "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));

    /* The declared catalog is missing from the package. */
    world(5, 1, PS2);
    path(text, pkg, "rdcps2.cat");
    CHECK(DeleteFileA(text));
    for (k = 0; k < FAKEINF_CATALOGS; ++k)
        fakeinf.catalog[k].exists = 0;
    CHECK(!accepted(PS2));
    CHECK(observe(&c, &a) && c.declaration && !c.exact_catalog && !c.signature_accepted);

    /* The row's SYS must be payload, and every payload file a member. */
    world(5, 1, PS2);
    path(text, pkg, "other.sys");
    CHECK(fakeinf_write_file(text, "MZ other driver"));
    write_inf(PS2, default_catalog_line(PS2), "other.sys\r\n", "");
    k = sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    if (k >= 0)
        CHECK(fakeinf_sha1_file(text, fakeinf.catalog[k].member[1].tag));
    CHECK(!accepted(PS2));
    CHECK(observe(&c, &a) && !c.exact_sha1_members);
    write_inf(PS2, default_catalog_line(PS2), "rdcps2.sys\r\nother.sys\r\n", "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));
    CHECK(observe(&c, &a) && !c.exact_sha1_members && !c.signature_accepted);
    /* A source name in field 2 is the payload file the catalog must hold. */
    write_inf(PS2, default_catalog_line(PS2), "rdcps2.sys,other.sys\r\n", "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));

    /* An Include of anything but the stock INFs is not followed. */
    write_inf(PS2, default_catalog_line(PS2), default_copy(PS2),
              "[RDCPS2.Mouse.NT.CoInstallers]\r\nInclude=other.inf\r\nNeeds=X\r\n\r\n");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));
    /* A source name that cannot be read whole, a Needs section of this INF
     * and an interface section could all name files the walk would miss. */
    write_inf(PS2, default_catalog_line(PS2), "rdcps2.sys,"
              "a234567890123456789012345678901234567890123456789012345678901234567890.sys\r\n", "");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));
    write_inf(PS2, default_catalog_line(PS2), default_copy(PS2),
              "[RDCPS2.Mouse.NT.Interfaces]\r\nAddInterface={0},,X\r\n\r\n");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));
    write_inf(PS2, default_catalog_line(PS2), default_copy(PS2),
              "[RDCPS2.Mouse.NT.CoInstallers]\r\nNeeds=RDCPS2.More\r\n\r\n");
    sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
    CHECK(!accepted(PS2));

    /* The target half: every registered catalog naming the exact INF
     * must verify on this system, as Windows may pick any of them. */
    world(5, 1, PS2);
    register_catalog("foreign.cat", "oem7.cat", FAKEINF_UNSIGNED, "RDCPS2.INF");
    CHECK(observe(&c, &a) && c.exact_sha1_members && !c.signature_accepted && !a.trusted_catalog);
    world(5, 1, PS2);
    register_catalog("foreign.cat", "oem7.cat", FAKEINF_WHQL, "RDCPS2.INF");
    CHECK(accepted(PS2));
    /* A registered catalog of another package does not take part. */
    world(5, 1, PS2);
    register_catalog("foreign.cat", "oem7.cat", FAKEINF_UNSIGNED, "rdcps2.sys");
    CHECK(accepted(PS2));

}

/* --- game pads (record 0011 item 9.8) ---------------------------------- */

static void s5_catalog_pads(void)
{
    struct inf_catalog c;
    struct inf_admission a;
    unsigned i;
    /* RDCUPAD2 is Windows 2000 only. */
    world(5, 0, PAD2);
    CHECK(accepted(PAD2));
    CHECK(accepted(PAD2));
    CHECK(x86_plan_prompt(&s, PAD2, 0) == INF_QUIET && !finish_install());
    for (i = 1; i < 5; ++i) {
        world(systems[i][0], systems[i][1], PAD2);
        CHECK(!accepted(PAD2));
        CHECK(!observe(&c, &a) && !c.signature_accepted && !a.trusted_catalog);
        CHECK(x86_plan_prompt(&s, PAD2, 0) == INF_REFUSE && finish_install());
        CHECK(!fakeinf.wvt_calls);
    }
    /* RDCUPADX is XP and later. */
    world(5, 0, PADX);
    CHECK(!accepted(PADX));
    CHECK(x86_plan_prompt(&s, PADX, 0) == INF_REFUSE);
    for (i = 1; i < 5; ++i) {
        world(systems[i][0], systems[i][1], PADX);
        CHECK(accepted(PADX));
        CHECK(accepted(PADX));
        CHECK(x86_plan_prompt(&s, PADX, 0) == INF_QUIET);
        /* Without its CatalogFile line the pad package is refused. */
        write_inf(PADX, "", default_copy(PADX), "");
        sign(PADX, FAKEINF_WHQL, 1, 1, 1, 0);
        CHECK(!accepted(PADX));
        CHECK(observe(&c, &a) && !c.declaration && x86_plan_prompt(&s, PADX, 0) == INF_REFUSE);
    }
    /* A tampered RDCUPAD.SYS fails membership. */
    world(5, 1, PADX);
    {
        char sys[MAX_PATH];
        path(sys, pkg, "rdcupad.sys");
        CHECK(fakeinf_write_file(sys, "MZ altered pad driver"));
    }
    CHECK(!accepted(PADX));
    CHECK(observe(&c, &a) && !c.exact_sha1_members);
}

/* --- s5_prompt_admission ----------------------------------------------- */

static void s5_prompt_admission(void)
{
    struct inf_catalog c;
    struct inf_admission a;
    unsigned i;
    for (i = 0; i < 5; ++i) {
        enum inf_row row = (enum inf_row)i;
        int modern = row >= INF_VISTA;
        world(systems[i][0], systems[i][1], PS2);
        /* WHQL: quiet interactively on every row. */
        CHECK(observe(&c, &a) && a.whql && a.trusted_catalog && !a.inbox);
        CHECK(a.trusted_publisher == modern && !a.publisher_prompt && a.quiet_path && !a.finish_install);
        CHECK(x86_plan_prompt(&s, PS2, 0) == INF_QUIET);
        /* No prompt to answer, so an unattended run goes on too. */
        CHECK(a.cancel_path && x86_plan_prompt(&s, PS2, 1) == INF_QUIET);
        /* Another accepted signer is not WHQL and not an enrolled publisher. */
        sign(PS2, FAKEINF_PUBLISHER, 1, 1, 1, 0);
        CHECK(observe(&c, &a) && !a.whql && a.trusted_catalog && !a.trusted_publisher &&
              a.publisher_prompt == modern && inf_catalog_accepted(row, &c));
        CHECK(x86_plan_prompt(&s, PS2, 0) == (modern ? INF_PUBLISHER_PROMPT : INF_WARN_PROMPT));
        CHECK(x86_plan_prompt(&s, PS2, 1) == INF_REFUSE);
        fakeinf.policy_machine = 2;
        CHECK(x86_plan_prompt(&s, PS2, 0) == (modern ? INF_PUBLISHER_PROMPT : INF_REFUSE));
        fakeinf.policy_machine = 0;
        CHECK(x86_plan_prompt(&s, PS2, 0) == (modern ? INF_PUBLISHER_PROMPT : INF_QUIET));
        fakeinf.policy_machine = -1;
        /* An unknown root prompts by policy on 5.x and always on 6.x. */
        sign(PS2, FAKEINF_UNTRUSTED, 1, 1, 1, 0);
        CHECK(x86_plan_prompt(&s, PS2, 0) == (modern ? INF_PUBLISHER_PROMPT : INF_WARN_PROMPT));
        CHECK(x86_plan_prompt(&s, PS2, 1) == INF_REFUSE);
        /* A catalog the OS rejects never prompts. */
        sign(PS2, FAKEINF_UNSIGNED, 1, 1, 1, 0);
        CHECK(x86_plan_prompt(&s, PS2, 0) == INF_REFUSE);
        /* A co-installer: finish-install actions hold Vista. */
        write_inf(PS2, default_catalog_line(PS2), default_copy(PS2),
                  "[RDCPS2.Mouse.NT.CoInstallers]\r\nCopyFiles=RDCPS2.Copy\r\n\r\n");
        sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
        CHECK(finish_install());
        CHECK(observe(&c, &a) && a.finish_install && !a.quiet_path);
        if (row == INF_VISTA)
            CHECK(x86_plan_prompt(&s, PS2, 0) == INF_REFUSE);
        write_inf(PS2, default_catalog_line(PS2), default_copy(PS2),
                  "[ClassInstall32.NT]\r\nAddReg=RDCPS2.Class\r\n\r\n");
        sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
        CHECK(finish_install() && observe(&c, &a) && a.finish_install);
        write_inf(PS2, default_catalog_line(PS2), default_copy(PS2), "");
        sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
        CHECK(!finish_install());
    }

}

/* --- s5_effective_policy: read only ------------------------------------ */

static void s5_effective_policy(void)
{
    static const struct {
        long machine, user, group;
        enum inf_prompt expected;
    } cases[] = {
        { -1, -1, -1, INF_WARN_PROMPT },    /* absent: Warn */
        { 0, -1, -1, INF_QUIET },
        { -1, 0, -1, INF_QUIET },
        { -1, -1, 0, INF_QUIET },
        { 0, 2, -1, INF_REFUSE },           /* the most restrictive wins */
        { 1, -1, 0, INF_WARN_PROMPT },
        { 0, 0, 2, INF_REFUSE },
        { 0, 7, 0, INF_WARN_PROMPT },       /* unreadable counts as Warn */
        { 7, 0, 0, INF_WARN_PROMPT },
        { 0, 0, 7, INF_WARN_PROMPT },
        { 2, 1, 0, INF_REFUSE }
    };
    unsigned i, j;
    for (j = 0; j < 3; ++j)
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            world(systems[j][0], systems[j][1], PS2);
            sign(PS2, FAKEINF_PUBLISHER, 1, 1, 1, 0);
            fakeinf.policy_machine = cases[i].machine;
            fakeinf.policy_user = cases[i].user;
            fakeinf.policy_group = cases[i].group;
            CHECK(x86_plan_prompt(&s, PS2, 0) == cases[i].expected);
            /* WHQL is signed whatever the policy says. */
            sign(PS2, FAKEINF_WHQL, 1, 1, 1, 0);
            CHECK(x86_plan_prompt(&s, PS2, 0) == INF_QUIET);
            /* Zero policy writes: query access only, values unchanged. */
            CHECK(fakeinf.reg_access == KEY_QUERY_VALUE && !fakeinf.open_keys);
            CHECK(fakeinf.policy_machine == cases[i].machine && fakeinf.policy_user == cases[i].user &&
                  fakeinf.policy_group == cases[i].group);
            CHECK(fakeinf_trace_find("RegOpenKeyExA", 1) && fakeinf_trace_find("RegQueryValueExA", 1));
        }
    /* A failed policy read holds; 6.x reads no policy. */
    world(5, 1, PS2);
    sign(PS2, FAKEINF_PUBLISHER, 1, 1, 1, 0);
    fakeinf.missing = "RegQueryValueExA";
    CHECK(x86_plan_prompt(&s, PS2, 0) == INF_REFUSE);
    for (j = 3; j < 5; ++j) {
        world(systems[j][0], systems[j][1], PS2);
        fakeinf.policy_machine = 2;
        CHECK(x86_plan_prompt(&s, PS2, 0) == INF_QUIET);
        CHECK(!fakeinf_trace_find("RegOpenKeyExA", 1) && !fakeinf.reg_access);
    }
}

/* --- s5_trust_release: every handle and context on every path ---------- */

static void sweep(unsigned long major, unsigned long minor, int which)
{
    struct inf_catalog c;
    struct inf_admission a;
    unsigned n = 0, k;
    for (k = 0;; ++k) {
        world(major, minor, PS2);
        fakeinf.wvt_certificate = 1;
        register_catalog("foreign.cat", "oem7.cat", FAKEINF_WHQL, "RDCPS2.INF");
        register_catalog("second.cat", "oem8.cat", FAKEINF_UNTRUSTED, "RDCPS2.INF");
        fakeinf.ordinal = fakeinf.traced = 0;
        fakeinf.fault_at = k;
        if (which == 0)
            observe(&c, &a);
        else
            x86_plan_prompt(&s, PS2, 0);
        CHECK(all_released());
        if (!k) {
            n = fakeinf.ordinal;
            CHECK(n > 0);
            if (!n)
                break;
            if (which == 0) {
                /* Four signed verifications by the driver action, each
                 * certificate freed, and one by the generic action. */
                CHECK(fakeinf.wvt_calls == 5 && c.signature_accepted);
                CHECK(fakeinf_trace_find("CertFreeCertificateContext", 1) &&
                      fakeinf_trace_find("CryptCATAdminReleaseContext", 1));
            }
        } else if (k == n) {
            break;
        }
    }
}

static void s5_trust_release(void)
{
    struct inf_catalog c;
    struct inf_admission a;
    unsigned which, i;
    for (i = 1; i < 5; i += 3)
        for (which = 0; which < 2; ++which)
            sweep(systems[i][0], systems[i][1], which);
    /* An early end of the enumeration releases the open context. */
    world(5, 1, PS2);
    for (i = 0; i < 9; ++i) {
        char oem[16];
        sprintf(oem, "oem%u.cat", 20 + i);
        register_catalog("many.cat", oem, FAKEINF_WHQL, "RDCPS2.INF");
    }
    CHECK(!observe(&c, &a) && all_released());
}

/* --- s5_trust_missing_export ------------------------------------------- */

static void s5_trust_missing_export(void)
{
    static const char *const names[] = {
        "SetupOpenInfFileA", "SetupCloseInfFile", "SetupFindFirstLineA", "SetupFindNextLine",
        "SetupGetStringFieldA", "SetupDiGetActualSectionToInstallA",
        "CryptCATAdminCalcHashFromFileHandle", "CryptCATOpen", "CryptCATGetMemberInfo",
        "CryptCATClose", "CryptCATAdminAcquireContext", "CryptCATAdminReleaseContext",
        "CryptCATAdminEnumCatalogFromHash", "CryptCATCatalogInfoFromContext",
        "CryptCATAdminReleaseCatalogContext", "WinVerifyTrust", "CertFreeCertificateContext"
    };
    struct inf_catalog c;
    struct inf_admission a;
    unsigned i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
        world(6, 0, PS2);
        fakeinf.missing = names[i];
        fakeinf.ordinal = 0;
        CHECK(!accepted(PS2));
        CHECK(!observe(&c, &a) && !c.signature_accepted && !a.trusted_catalog);
        CHECK(x86_plan_prompt(&s, PS2, 0) == INF_REFUSE && finish_install());
        CHECK(!fakeinf.ordinal);
    }
    /* The family, architecture and route row gate every resolution. */
    world(5, 1, PS2);
    fakeinf.ordinal = 0;
    r.arch = ARCH_AMD64;
    CHECK(!accepted(PS2) && !observe(&c, &a));
    r.arch = ARCH_X86;
    r.family = SETUP_NT_X64;
    CHECK(x86_plan_prompt(&s, PS2, 0) == INF_REFUSE && finish_install());
    r.family = SETUP_NT_X86;
    r.os_major = 4;
    CHECK(!accepted(PS2));
    CHECK(!fakeinf.ordinal);
}

struct test {
    const char *name;
    void (*run)(void);
};
static const struct test tests[] = {
    { "s5_catalog_hashes", s5_catalog_hashes },
    { "s5_catalog_pads", s5_catalog_pads },
    { "s5_prompt_admission", s5_prompt_admission },
    { "s5_effective_policy", s5_effective_policy },
    { "s5_trust_release", s5_trust_release },
    { "s5_trust_missing_export", s5_trust_missing_export }
};

int main(int argc, char **argv)
{
    unsigned i, ran = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!GetCurrentDirectoryA(sizeof(root) - 64, root))
        return 2;
    strcat(root, "\\world");
    CreateDirectoryA(root, NULL);
    path(record, root, "Record");
    path(pkg, record, "INF\\1");
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        int before = errors;
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        current = tests[i].name;
        tests[i].run();
        ++ran;
        if (errors == before)
            printf("%s ok\n", tests[i].name);
    }
    if (!ran) {
        printf("no test named %s\n", argc > 1 ? argv[1] : "");
        return 2;
    }
    return errors != 0;
}
