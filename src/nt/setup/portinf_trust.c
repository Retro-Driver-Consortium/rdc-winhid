/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "portinf_api.h"
#include "portinf_x86.h"
#include "realsys.h"
#include "setupreal.h"

/* Package inspection, catalog membership, trust and prompt evidence of
 * the nt-x86 INF port (record 0011, section 7.6.8 item 3). This
 * module only reads: the package files, the system catalog database and
 * the installing context's signing policy. Every SetupAPI, WinTrust and
 * CryptoAPI name is resolved at run time after the family, architecture
 * and route row checks; a missing export holds the caller before any
 * call is made. */

#define X86_PAYLOAD 8                   /* files one install section may copy */
#define X86_FILE 64                     /* package file name, NUL included */
#define X86_LINES 256                   /* lines read from one INF section */
#define X86_REGISTERED 8                /* registered catalogs naming one hash */
#define X86_CATALOG_LIMIT 0x100000UL    /* largest catalog read for its signer */

/* Public wintrust.h and mscat.h values. */
#define TRUST_UI_NONE 2UL
#define TRUST_REVOKE_NONE 0UL
#define TRUST_CHOICE_CATALOG 2UL
#define TRUST_STATE_IGNORE 0UL
#define TRUST_REVOCATION_CHECK_NONE 0x10UL
#define TRUST_CACHE_ONLY_URL_RETRIEVAL 0x1000UL
#define CATALOG_OPEN_EXISTING 4UL
#define UNTRUSTED_ROOT 0x800B0109UL     /* CERT_E_UNTRUSTEDROOT */
#define UNTRUSTED_CHAIN 0x800B010AUL    /* CERT_E_CHAINING */

typedef HINF (WINAPI *P_InfOpen)(PCSTR, PCSTR, DWORD, PUINT);
typedef VOID (WINAPI *P_InfClose)(HINF);
typedef BOOL (WINAPI *P_InfFirst)(HINF, PCSTR, PCSTR, PINFCONTEXT);
typedef BOOL (WINAPI *P_InfNext)(PINFCONTEXT, PINFCONTEXT);
typedef BOOL (WINAPI *P_InfField)(PINFCONTEXT, DWORD, PSTR, DWORD, PDWORD);
typedef BOOL (WINAPI *P_InfActual)(HINF, PCSTR, PSTR, DWORD, PDWORD, PSTR *);
typedef BOOL (WINAPI *P_CatHash)(HANDLE, DWORD *, BYTE *, DWORD);
typedef HANDLE (WINAPI *P_CatOpen)(LPWSTR, DWORD, DWORD, DWORD, DWORD);
typedef INF_CAT_MEMBER *(WINAPI *P_CatMember)(HANDLE, LPWSTR);
typedef BOOL (WINAPI *P_CatClose)(HANDLE);
typedef BOOL (WINAPI *P_CatAcquire)(HANDLE *, const GUID *, DWORD);
typedef BOOL (WINAPI *P_CatRelease)(HANDLE, DWORD);
typedef HANDLE (WINAPI *P_CatFind)(HANDLE, BYTE *, DWORD, DWORD, HANDLE *);
typedef BOOL (WINAPI *P_CatInfo)(HANDLE, INF_CATALOG_INFO *, DWORD);
typedef BOOL (WINAPI *P_CatDrop)(HANDLE, HANDLE, DWORD);
typedef LONG (WINAPI *P_Verify)(HWND, GUID *, LPVOID);
typedef BOOL (WINAPI *P_CertFree)(const void *);

struct trust_api {
    P_InfOpen open;
    P_InfClose close;
    P_InfFirst first;
    P_InfNext next;
    P_InfField field;
    P_InfActual actual;
    P_CatHash hash;
    P_CatOpen cat_open;
    P_CatMember member;
    P_CatClose cat_close;
    P_CatAcquire acquire;
    P_CatRelease release;
    P_CatFind find;
    P_CatInfo info;
    P_CatDrop drop;
    P_Verify verify;
    P_CertFree cert_free;
};

/* DRIVER_ACTION_VERIFY, also the driver catalog subsystem (softpub.h). */
static const GUID driver_action = {
    0xF750E6C3, 0x38EE, 0x11D1, { 0x85, 0xE5, 0x00, 0xC0, 0x4F, 0xC2, 0x95, 0xEE }
};
/* WINTRUST_ACTION_GENERIC_VERIFY_V2 (softpub.h). */
static const GUID generic_action = {
    0x00AAC56B, 0xCD44, 0x11D0, { 0x8C, 0xC2, 0x00, 0xC0, 0x4F, 0xC2, 0x95, 0xEE }
};
static const char whql_signer[] = "Microsoft Windows Hardware Compatibility Publisher";
static const char sha1_oid[] = "1.3.14.3.2.26";

/* The INF is file[0]; the payload follows in INF order. */
struct package_files {
    unsigned count;
    char file[X86_PAYLOAD + 1][X86_FILE];
    int declared;           /* the applicable CatalogFile names the row's catalog */
    int sys;                /* the row's SYS is a payload file */
    int installers;         /* a co-installer or class installer section exists */
};

struct exam {
    struct package_files files;
    BYTE inf_hash[20];
    WCHAR inf_tag[41];
    int catalog_open;       /* the declared catalog opened from the package */
    int members;            /* every file is an exact SHA-1 member */
    int verified;           /* this system accepts every member's signature */
    int registered;         /* every registered catalog naming the INF verifies */
    int sha1_signer;        /* the catalog's primary signature uses SHA-1 */
    int whql;               /* every accepted member named the WHQL signer */
};

static int load(const struct real_system *r, struct trust_api *a)
{
    real_zero(a, sizeof(*a));
    if (!r || !real_inf_family(r) ||
        inf_route_row(r->os_major, r->os_minor) == INF_ROW_COUNT)
        return 0;
    a->open = (P_InfOpen)real_resolve("setupapi.dll", "SetupOpenInfFileA", OS_OTHER);
    a->close = (P_InfClose)real_resolve("setupapi.dll", "SetupCloseInfFile", OS_OTHER);
    a->first = (P_InfFirst)real_resolve("setupapi.dll", "SetupFindFirstLineA", OS_OTHER);
    a->next = (P_InfNext)real_resolve("setupapi.dll", "SetupFindNextLine", OS_OTHER);
    a->field = (P_InfField)real_resolve("setupapi.dll", "SetupGetStringFieldA", OS_OTHER);
    a->actual = (P_InfActual)real_resolve("setupapi.dll", "SetupDiGetActualSectionToInstallA",
                                          OS_OTHER);
    a->hash = (P_CatHash)real_resolve("wintrust.dll", "CryptCATAdminCalcHashFromFileHandle",
                                      OS_OTHER);
    a->cat_open = (P_CatOpen)real_resolve("wintrust.dll", "CryptCATOpen", OS_OTHER);
    a->member = (P_CatMember)real_resolve("wintrust.dll", "CryptCATGetMemberInfo", OS_OTHER);
    a->cat_close = (P_CatClose)real_resolve("wintrust.dll", "CryptCATClose", OS_OTHER);
    a->acquire = (P_CatAcquire)real_resolve("wintrust.dll", "CryptCATAdminAcquireContext", OS_OTHER);
    a->release = (P_CatRelease)real_resolve("wintrust.dll", "CryptCATAdminReleaseContext", OS_OTHER);
    a->find = (P_CatFind)real_resolve("wintrust.dll", "CryptCATAdminEnumCatalogFromHash", OS_OTHER);
    a->info = (P_CatInfo)real_resolve("wintrust.dll", "CryptCATCatalogInfoFromContext", OS_OTHER);
    a->drop = (P_CatDrop)real_resolve("wintrust.dll", "CryptCATAdminReleaseCatalogContext",
                                      OS_OTHER);
    a->verify = (P_Verify)real_resolve("wintrust.dll", "WinVerifyTrust", OS_OTHER);
    a->cert_free = (P_CertFree)real_resolve("crypt32.dll", "CertFreeCertificateContext", OS_OTHER);
    return a->open && a->close && a->first && a->next && a->field && a->actual && a->hash &&
           a->cat_open && a->member && a->cat_close && a->acquire && a->release && a->find &&
           a->info && a->drop && a->verify && a->cert_free;
}

/* os_low and os_high are major * 256 + minor, both inclusive. */
static int applies(const struct real_system *r, const struct x86_package *p)
{
    unsigned long version = r->os_major * 256UL + r->os_minor;
    return p && version >= p->os_low && version <= p->os_high;
}

/* Size of an open file, 0xFFFFFFFF when unknown or 4 GB and more. */
static DWORD file_size(HANDLE h)
{
    BY_HANDLE_FILE_INFORMATION info;
    if (!GetFileInformationByHandle(h, &info) || info.nFileSizeHigh)
        return 0xFFFFFFFFUL;
    return info.nFileSizeLow;
}

static int join(char *out, const char *dir, const char *name)
{
    int d = lstrlenA(dir), n = lstrlenA(name);
    if (!d || !n || d + 1 + n >= SETUP_ROOT)
        return 0;
    lstrcpyA(out, dir);
    if (out[d - 1] != '\\')
        out[d++] = '\\';
    lstrcpyA(out + d, name);
    return 1;
}

static int wide(const char *text, WCHAR *out, int size)
{
    return MultiByteToWideChar(CP_ACP, 0, text, -1, out, size) > 0;
}

static int wide_equal(const WCHAR *w, const char *text)
{
    while (*text && *w == (WCHAR)(unsigned char)*text) {
        ++w;
        ++text;
    }
    return !*text && !*w;
}

/* A SetupFindFirstLineA or SetupFindNextLine miss, not a failure. */
static int no_line(void)
{
    DWORD error = GetLastError();
    return error == ERROR_LINE_NOT_FOUND || error == ERROR_SECTION_NOT_FOUND;
}

static int field(const struct trust_api *a, INFCONTEXT *line, DWORD index, char *out, DWORD size)
{
    DWORD required = 0;
    return a->field(line, index, out, size, &required) && required && required <= size &&
           !out[required - 1];
}

/* 1 with the field, 0 past the last field of the line, -1 when the field
 * is there and cannot be read whole. */
static int optional_field(const struct trust_api *a, INFCONTEXT *line, DWORD index, char *out,
                          DWORD size)
{
    DWORD required = 0;
    if (a->field(line, index, out, size, &required))
        return required && required <= size && !out[required - 1] ? 1 : -1;
    return GetLastError() == ERROR_INVALID_PARAMETER ? 0 : -1;
}

/* A payload name is a plain file name of the package folder. */
static int add_file(struct package_files *f, const char *name)
{
    unsigned i;
    int n = lstrlenA(name);
    if (!n || n >= X86_FILE)
        return 0;
    for (i = 0; name[i]; ++i)
        if (name[i] == '\\' || name[i] == '/' || name[i] == ':' || name[i] == '%' ||
            (unsigned char)name[i] < ' ')
            return 0;
    for (i = 0; i < f->count; ++i)
        if (!lstrcmpiA(f->file[i], name))
            return 1;
    if (f->count == X86_PAYLOAD + 1)
        return 0;
    lstrcpyA(f->file[f->count++], name);
    return 1;
}

/* One CopyFiles list section: field 1 is the destination name and an
 * optional field 2 the source name in the package. */
static enum setup_status copy_list(const struct trust_api *a, HINF h, const char *section,
                                   struct package_files *f)
{
    INFCONTEXT line;
    char dest[X86_FILE], source[X86_FILE];
    unsigned n;
    int named;
    if (!a->first(h, section, NULL, &line))
        return no_line() ? PORT_CONFLICT : PORT_FAILURE;
    for (n = 0; n < X86_LINES; ++n) {
        if (!field(a, &line, 1, dest, sizeof(dest)))
            return PORT_CONFLICT;
        named = optional_field(a, &line, 2, source, sizeof(source));
        if (named < 0)
            return PORT_CONFLICT;
        if (!named || !source[0])
            lstrcpyA(source, dest);
        if (!add_file(f, source))
            return PORT_CONFLICT;
        if (!a->next(&line, &line))
            return no_line() ? PORT_OK : PORT_FAILURE;
    }
    return PORT_CONFLICT;
}

/* Every CopyFiles directive of an install section, "@file" or a list.
 * Needs sections come from the INFs that Include names, whose files are
 * the system's own; Needs without Include would name sections of this INF
 * that are not followed here, so it holds. */
static enum setup_status copy_files(const struct trust_api *a, HINF h, const char *section,
                                    struct package_files *f)
{
    INFCONTEXT line;
    char key[32], value[SETUP_ROOT];
    unsigned n;
    int more, include = 0, needs = 0;
    DWORD index;
    enum setup_status status;
    if (!a->first(h, section, NULL, &line))
        return no_line() ? PORT_CONFLICT : PORT_FAILURE;
    for (n = 0; n < X86_LINES; ++n) {
        /* Install section lines are directives; a keyless one is unknown. */
        if (!field(a, &line, 0, key, sizeof(key)))
            return PORT_CONFLICT;
        if (!lstrcmpiA(key, "Include")) {
            /* Only the stock INFs these packages build on, one per line. */
            if (!field(a, &line, 1, value, sizeof(value)) ||
                optional_field(a, &line, 2, value + sizeof(value) / 2, sizeof(value) / 2) ||
                (lstrcmpiA(value, "msmouse.inf") && lstrcmpiA(value, "keyboard.inf") &&
                 lstrcmpiA(value, "input.inf")))
                return PORT_CONFLICT;
            include = 1;
        }
        needs |= !lstrcmpiA(key, "Needs");
        more = !lstrcmpiA(key, "CopyFiles");
        for (index = 1; more; ++index) {
            more = optional_field(a, &line, index, value, sizeof(value));
            if (more < 0 || (!more && index == 1))
                return PORT_CONFLICT;
            if (!more)
                break;
            if (value[0] == '@')
                status = add_file(f, value + 1) ? PORT_OK : PORT_CONFLICT;
            else
                status = copy_list(a, h, value, f);
            if (status != PORT_OK)
                return status;
        }
        if (!a->next(&line, &line))
            return !no_line() ? PORT_FAILURE : needs && !include ? PORT_CONFLICT : PORT_OK;
    }
    return PORT_CONFLICT;
}

/* PORT_OK when the section exists, PORT_NO_CHANGE when it does not. */
static enum setup_status section_exists(const struct trust_api *a, HINF h, const char *section)
{
    INFCONTEXT line;
    if (a->first(h, section, NULL, &line))
        return PORT_OK;
    return no_line() ? PORT_NO_CHANGE : PORT_FAILURE;
}

/* A co-installer or class installer can add finish-install actions and
 * prompts; the stock class installers these packages use do not, so
 * those sections hold the Vista row and unattended calls. Co-installer
 * files are payload too. */
static enum setup_status installers(const struct trust_api *a, HINF h, const char *section,
                                    int amd64, struct package_files *f)
{
    static const char *const classes[2][3] = {
        { "ClassInstall32.NTx86", "ClassInstall32.NT", "ClassInstall32" },
        { "ClassInstall32.NTamd64", "ClassInstall32.NT", "ClassInstall32" }
    };
    char name[SETUP_ROOT];
    unsigned i;
    enum setup_status status;
    if (lstrlenA(section) + sizeof(".CoInstallers") > sizeof(name))
        return PORT_CONFLICT;
    lstrcpyA(name, section);
    lstrcpyA(name + lstrlenA(name), ".CoInstallers");
    status = section_exists(a, h, name);
    if (status == PORT_OK) {
        f->installers = 1;
        status = copy_files(a, h, name, f);
    }
    for (i = 0; i < 3 && (status == PORT_OK || status == PORT_NO_CHANGE); ++i) {
        status = section_exists(a, h, classes[amd64][i]);
        if (status == PORT_OK)
            f->installers = 1;
    }
    return status == PORT_NO_CHANGE ? PORT_OK : status;
}

int x86_payload(const struct real_system *r, const char *dir, const char *name, char out[SETUP_ROOT])
{
    char folder[SETUP_ROOT];
    if (!join(out, dir, name))
        return 0;
    if (r->arch != ARCH_AMD64 || GetFileAttributesA(out) != (DWORD)-1)
        return 1;
    return join(folder, dir, "AMD64") && join(out, folder, name);
}

/* The nt-x64 packages of one driver share its catalog. */
static const char *catalog_name(const struct x86_package *p, int amd64)
{
    return amd64 && p->catalog64 ? p->catalog64 : p->catalog;
}

/* Read the applicable CatalogFile of [Version] and the payload of the
 * install section as Windows decorates it for the family. */
static enum setup_status read_package(const struct trust_api *a, const char *dir,
                                      const struct x86_package *p, int amd64,
                                      struct package_files *f)
{
    static const char *const keys[2][3] = {
        { "CatalogFile.NTx86", "CatalogFile.NT", "CatalogFile" },
        { "CatalogFile.NTamd64", "CatalogFile.NT", "CatalogFile" }
    };
    INFCONTEXT line;
    char path[SETUP_ROOT], text[SETUP_ROOT], section[SETUP_ROOT];
    unsigned i;
    DWORD required = 0;
    HINF h;
    enum setup_status status = PORT_FAILURE;
    real_zero(f, sizeof(*f));
    if (!add_file(f, p->inf) || !join(path, dir, p->inf))
        return PORT_CONFLICT;
    h = a->open(path, NULL, INF_STYLE_WIN4, NULL);
    if (h == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    for (i = 0; i < 3 && !a->first(h, "Version", keys[amd64][i], &line); ++i)
        if (!no_line())
            goto done;
    if (i < 3) {
        if (!field(a, &line, 1, text, sizeof(text)))
            goto done;
        f->declared = !lstrcmpiA(text, catalog_name(p, amd64));
    }
    if (!a->actual(h, p->section, section, sizeof(section), &required, NULL) || !required ||
        required > sizeof(section) || section[required - 1])
        goto done;
    status = copy_files(a, h, section, f);
    /* Interface sections can copy files of their own. */
    if (status == PORT_OK && ((unsigned)lstrlenA(section) + sizeof(".Interfaces") > sizeof(text)))
        status = PORT_CONFLICT;
    if (status == PORT_OK) {
        lstrcpyA(text, section);
        lstrcpyA(text + lstrlenA(text), ".Interfaces");
        status = section_exists(a, h, text);
        status = status == PORT_OK ? PORT_CONFLICT : status == PORT_NO_CHANGE ? PORT_OK : status;
    }
    if (status == PORT_OK)
        status = installers(a, h, section, amd64, f);
    for (i = 1; status == PORT_OK && i < f->count; ++i)
        if (!lstrcmpiA(f->file[i], p->sys))
            f->sys = 1;
done:
    a->close(h);
    return status;
}

static void hex_tag(const BYTE *hash, WCHAR tag[41])
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned i;
    for (i = 0; i < 20; ++i) {
        tag[2 * i] = (WCHAR)digits[hash[i] >> 4];
        tag[2 * i + 1] = (WCHAR)digits[hash[i] & 15];
    }
    tag[40] = 0;
}

/* The member must carry a SHA-1 digest equal to the file's. */
static int exact_member(const INF_CAT_MEMBER *m, const BYTE *hash)
{
    const char *oid;
    unsigned i;
    if (!m || !m->indirect || !m->indirect->algorithm.oid || m->indirect->digest.size != 20 ||
        !m->indirect->digest.data)
        return 0;
    oid = m->indirect->algorithm.oid;
    for (i = 0; sha1_oid[i] && oid[i] == sha1_oid[i]; ++i)
        ;
    if (sha1_oid[i] || oid[i])
        return 0;
    for (i = 0; i < 20; ++i)
        if (m->indirect->digest.data[i] != hash[i])
            return 0;
    return 1;
}

/* WinVerifyTrust with one action against one catalog member: offline, no
 * UI, no revocation, cached retrieval only where the flag is supported
 * (Vista and later). The returned signer certificate is freed on every path. */
static LONG verify_action(const struct trust_api *a, const struct real_system *r,
                          const GUID *policy, LPCWSTR catalog, LPCWSTR tag, LPCWSTR member,
                          HANDLE file, WCHAR *signer)
{
    INF_TRUST_CATALOG c;
    INF_TRUST_DATA d;
    INF_DRIVER_VER_INFO v;
    GUID action = *policy;
    LONG result;
    unsigned i;
    signer[0] = 0;
    real_zero(&c, sizeof(c));
    real_zero(&d, sizeof(d));
    real_zero(&v, sizeof(v));
    c.size = sizeof(c);
    c.catalog = catalog;
    c.tag = tag;
    c.member = member;
    c.member_file = file;
    v.size = sizeof(v);
    d.size = sizeof(d);
    d.policy = policy == &driver_action ? &v : NULL;
    d.ui = TRUST_UI_NONE;
    d.revocation = TRUST_REVOKE_NONE;
    d.choice = TRUST_CHOICE_CATALOG;
    d.catalog = &c;
    d.state_action = TRUST_STATE_IGNORE;
    d.provider_flags = TRUST_REVOCATION_CHECK_NONE;
    if (inf_route_row(r->os_major, r->os_minor) >= INF_VISTA)
        d.provider_flags |= TRUST_CACHE_ONLY_URL_RETRIEVAL;
    result = a->verify((HWND)INVALID_HANDLE_VALUE, &action, &d);
    if (v.signer)
        a->cert_free(v.signer);
    if (result != 0 || policy != &driver_action)
        return result;
    for (i = 0; i < MAX_PATH && v.signed_by[i]; ++i)
        signer[i] = v.signed_by[i];
    if (i == MAX_PATH || !i) {
        signer[0] = 0;
        return -1;
    }
    signer[i] = 0;
    return 0;
}

static LONG trust_error;                /* of the last signature that was refused */

unsigned long x86_trust_error(void)
{
    return (unsigned long)trust_error;
}

/* The driver action accepts only the hardware compatibility signature on
 * 5.x, so a publisher's own signature is judged by the generic action.
 * On 5.x the policy alone decides what happens to such a package, and
 * Vista and 7 x86 ask, whether or not its root is known, so an intact
 * signature with an unknown root is accepted there. Vista and 7 x64 load
 * the driver only when the root is trusted. signer names the signer the
 * driver action reported and is empty for the generic one. */
static int verify(const struct trust_api *a, const struct real_system *r, LPCWSTR catalog,
                  LPCWSTR tag, LPCWSTR member, HANDLE file, WCHAR *signer)
{
    LONG result = verify_action(a, r, &driver_action, catalog, tag, member, file, signer);
    if (!result)
        return 1;
    signer[0] = 0;
    result = verify_action(a, r, &generic_action, catalog, tag, member, file, signer);
    if (result)
        trust_error = result;
    return !result || ((!REAL_INF_AMD64(r) || inf_route_row(r->os_major, r->os_minor) < INF_VISTA) &&
                       ((unsigned long)result == UNTRUSTED_ROOT ||
                        (unsigned long)result == UNTRUSTED_CHAIN));
}

static int same_signer(const WCHAR *a, const WCHAR *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

/* SHA-1 member hashes, membership and, with trust, the driver action of
 * every file against the package catalog. */
static enum setup_status members(const struct trust_api *a, const struct real_system *r,
                                 const char *dir, const struct x86_package *p, int trust,
                                 struct exam *e)
{
    char path[SETUP_ROOT];
    WCHAR catalog[SETUP_ROOT], member[SETUP_ROOT], tag[41], signer[MAX_PATH], first[MAX_PATH];
    BYTE hash[20];
    DWORD length;
    HANDLE cat, file;
    unsigned i, b;
    int named = 0;
    enum setup_status status = PORT_OK;
    if (!join(path, dir, catalog_name(p, r->arch == ARCH_AMD64)) || !wide(path, catalog, SETUP_ROOT))
        return PORT_CONFLICT;
    cat = a->cat_open(catalog, CATALOG_OPEN_EXISTING, 0, 0, 0);
    if (cat == INVALID_HANDLE_VALUE || !cat)
        return PORT_OK;
    e->catalog_open = 1;
    e->members = 1;
    e->verified = trust;
    e->whql = trust;
    first[0] = 0;
    for (i = 0; i < e->files.count && status == PORT_OK; ++i) {
        if (!x86_payload(r, dir, e->files.file[i], path) || !wide(path, member, SETUP_ROOT)) {
            status = PORT_CONFLICT;
            break;
        }
        file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, NULL);
        if (file == INVALID_HANDLE_VALUE) {
            status = PORT_FAILURE;
            break;
        }
        length = sizeof(hash);
        if (!a->hash(file, &length, hash, 0) || length != sizeof(hash)) {
            CloseHandle(file);
            status = PORT_FAILURE;
            break;
        }
        hex_tag(hash, tag);
        if (!i) {
            for (b = 0; b < 20; ++b)
                e->inf_hash[b] = hash[b];
            for (b = 0; b <= 40; ++b)
                e->inf_tag[b] = tag[b];
        }
        if (!exact_member(a->member(cat, tag), hash)) {
            e->members = 0;
            e->verified = 0;
        } else if (trust && e->verified) {
            if (!verify(a, r, catalog, tag, member, file, signer) ||
                (named && !same_signer(first, signer))) {
                e->verified = 0;
            } else {
                if (!named)
                    for (b = 0; b < MAX_PATH && (first[b] = signer[b]) != 0; ++b)
                        ;
                named = 1;
                if (!wide_equal(signer, whql_signer))
                    e->whql = 0;
            }
        }
        CloseHandle(file);
    }
    a->cat_close(cat);
    if (!e->verified)
        e->whql = 0;
    return status;
}

/* Windows checks a staged file against any registered catalog that names
 * its hash, so each registered catalog naming the exact INF must verify
 * on this system too. The call consumes the previous context it is
 * handed, so only a context it returned is released here. The end of
 * the list reads ERROR_NOT_FOUND; any other error holds. */
static enum setup_status registered(const struct trust_api *a, const struct real_system *r,
                                    const char *dir, const struct x86_package *p, struct exam *e)
{
    INF_CATALOG_INFO info;
    GUID subsystem = driver_action;
    HANDLE admin = NULL, context = NULL, previous;
    char path[SETUP_ROOT];
    WCHAR member[SETUP_ROOT], signer[MAX_PATH];
    unsigned n;
    enum setup_status status = PORT_FAILURE;
    if (!join(path, dir, p->inf) || !wide(path, member, SETUP_ROOT))
        return PORT_CONFLICT;
    if (!a->acquire(&admin, &subsystem, 0) || !admin)
        return PORT_FAILURE;
    e->registered = 1;
    for (n = 0;; ++n) {
        previous = context;
        context = a->find(admin, e->inf_hash, sizeof(e->inf_hash), 0, previous ? &previous : NULL);
        if (!context) {
            status = GetLastError() == ERROR_NOT_FOUND ? PORT_OK : PORT_FAILURE;
            break;
        }
        if (n == X86_REGISTERED) {
            status = PORT_CONFLICT;
            break;
        }
        real_zero(&info, sizeof(info));
        info.size = sizeof(info);
        if (!a->info(context, &info, 0) || !info.file[0] || info.file[MAX_PATH - 1])
            break;
        if (!verify(a, r, info.file, e->inf_tag, member, NULL, signer))
            e->registered = 0;
    }
    if (context)
        a->drop(admin, context, 0);
    a->release(admin, 0);
    if (status != PORT_OK)
        e->registered = 0;
    return status;
}

/* --- PKCS #7 SignedData (RFC 2315 sections 7 and 9.1), DER only ------- */

static int der(const BYTE *p, unsigned long end, unsigned long *at, BYTE tag,
               unsigned long *start, unsigned long *length)
{
    unsigned long i = *at, n;
    unsigned count;
    if (i >= end || end - i < 2 || p[i] != tag)
        return 0;
    n = p[i + 1];
    i += 2;
    if (n & 0x80) {
        count = (unsigned)(n & 0x7F);
        if (!count || count > 4 || end - i < count)
            return 0;
        for (n = 0; count; --count)
            n = (n << 8) | p[i++];
    }
    if (n > end - i)
        return 0;
    *start = i;
    *length = n;
    *at = i + n;
    return 1;
}

static int sha1_algorithm(const BYTE *p, unsigned long end, unsigned long *at)
{
    static const BYTE sha1[] = { 0x2B, 0x0E, 0x03, 0x02, 0x1A };
    unsigned long s, n, inner;
    unsigned i;
    if (!der(p, end, at, 0x30, &s, &n))
        return -1;
    inner = s;
    if (!der(p, s + n, &inner, 0x06, &s, &n))
        return -1;
    if (n != sizeof(sha1))
        return 0;
    for (i = 0; i < sizeof(sha1); ++i)
        if (p[s + i] != sha1[i])
            return 0;
    return 1;
}

/* The primary SignerInfo's digestAlgorithm is the signature the 5.x rows
 * verify; a nested signature in an unauthenticated attribute does not
 * change it. SHA-1 must also be among the SignedData digestAlgorithms. */
static int sha1_signer(const BYTE *p, unsigned long size)
{
    static const BYTE signed_data[] = { 0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x07, 0x02 };
    unsigned long at = 0, end, s, n, set;
    unsigned i;
    int listed = 0, found;
    if (!der(p, size, &at, 0x30, &s, &n))
        return 0;
    at = s;
    end = s + n;
    if (!der(p, end, &at, 0x06, &s, &n) || n != sizeof(signed_data))
        return 0;
    for (i = 0; i < sizeof(signed_data); ++i)
        if (p[s + i] != signed_data[i])
            return 0;
    if (!der(p, end, &at, 0xA0, &s, &n))
        return 0;
    at = s;
    end = s + n;
    if (!der(p, end, &at, 0x30, &s, &n))
        return 0;
    at = s;
    end = s + n;
    if (!der(p, end, &at, 0x02, &s, &n) || !der(p, end, &at, 0x31, &s, &n))
        return 0;
    for (set = s; set < s + n;) {
        found = sha1_algorithm(p, s + n, &set);
        if (found < 0)
            return 0;
        listed |= found;
    }
    if (!listed || !der(p, end, &at, 0x30, &s, &n))
        return 0;
    if (at < end && p[at] == 0xA0 && !der(p, end, &at, 0xA0, &s, &n))
        return 0;
    if (at < end && p[at] == 0xA1 && !der(p, end, &at, 0xA1, &s, &n))
        return 0;
    if (!der(p, end, &at, 0x31, &s, &n))
        return 0;
    at = s;
    end = s + n;
    if (!der(p, end, &at, 0x30, &s, &n))
        return 0;
    at = s;
    end = s + n;
    if (!der(p, end, &at, 0x02, &s, &n) ||
        (!der(p, end, &at, 0x30, &s, &n) && !der(p, end, &at, 0x80, &s, &n)))
        return 0;
    return sha1_algorithm(p, end, &at) == 1;
}

static enum setup_status catalog_signer(const char *dir, const char *name, int *sha1)
{
    char path[SETUP_ROOT];
    HANDLE file;
    DWORD size, got = 0;
    BYTE *data;
    BOOL read;
    *sha1 = 0;
    if (!join(path, dir, name))
        return PORT_CONFLICT;
    file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return PORT_FAILURE;
    size = file_size(file);
    if (size == 0xFFFFFFFFUL || !size || size > X86_CATALOG_LIMIT) {
        CloseHandle(file);
        return size == 0xFFFFFFFFUL ? PORT_FAILURE : PORT_CONFLICT;
    }
    data = (BYTE *)VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!data) {
        CloseHandle(file);
        return PORT_FAILURE;
    }
    read = ReadFile(file, data, size, &got, NULL);
    CloseHandle(file);
    if (read && got == size)
        *sha1 = sha1_signer(data, size);
    VirtualFree(data, 0, MEM_RELEASE);
    return read && got == size ? PORT_OK : PORT_FAILURE;
}

/* Everything the inspection and admission need from one package. */
static enum setup_status examine(const struct x86_state *s, const struct x86_package *p,
                                 const char *dir, int trust, struct exam *e)
{
    struct trust_api a;
    enum setup_status status;
    real_zero(e, sizeof(*e));
    if (!s || !s->r || !p || !dir || !dir[0] || !real_inf_terminated(dir, SETUP_ROOT) ||
        !load(s->r, &a) || !applies(s->r, p))
        return PORT_CONFLICT;
    status = read_package(&a, dir, p, REAL_INF_AMD64(s->r), &e->files);
    if (status == PORT_OK)
        status = members(&a, s->r, dir, p, trust, e);
    if (status == PORT_OK && trust && e->catalog_open)
        status = catalog_signer(dir, catalog_name(p, s->r->arch == ARCH_AMD64), &e->sha1_signer);
    if (status == PORT_OK && trust && e->members)
        status = registered(&a, s->r, dir, p, e);
    return status;
}

/* --- admission evidence ----------------------------------------------- */

/* Fill the catalog and admission evidence; zero when it is incomplete.
 * WHQL stays apart from publisher trust: on 5.x only WHQL counts as
 * signed, and on 6.x a WHQL signer is a trusted publisher while any
 * other accepted signer is predicted to prompt, because the enrolled
 * publisher store is not read here. An unattended run goes on only when no
 * prompt is predicted, and from XP on SetupAPI's non-interactive mode
 * fails one that comes anyway. */
int x86_evidence(const struct x86_state *s, const struct x86_package *p, const char *dir,
                 struct inf_catalog *catalog, struct inf_admission *admission)
{
    struct exam e;
    enum inf_row row;
    int accepted;
    real_zero(catalog, sizeof(*catalog));
    real_zero(admission, sizeof(*admission));
    catalog->verified_on = INF_ROW_COUNT;
    if (examine(s, p, dir, 1, &e) != PORT_OK)
        return 0;
    row = inf_route_row(s->r->os_major, s->r->os_minor);
    accepted = e.verified && e.registered;
    catalog->declaration = e.files.declared;
    catalog->exact_catalog = e.files.declared && e.catalog_open;
    catalog->exact_sha1_members = catalog->exact_catalog && e.members && e.files.sys;
    catalog->sha1_signature = e.sha1_signer;
    catalog->signature_accepted = accepted;
    if (accepted)
        catalog->verified_on = row;
    admission->whql = accepted && e.whql;
    admission->trusted_catalog = accepted;
    admission->trusted_publisher = row >= INF_VISTA && admission->whql;
    admission->publisher_prompt = row >= INF_VISTA && accepted && !admission->trusted_publisher;
    admission->finish_install = e.files.installers;
    admission->quiet_path = !e.files.installers;
    admission->cancel_path = 1;
    admission->inbox = 0;
    return 1;
}

/* The 5.x installing context's driver signing policy, read only: HKLM
 * and HKCU Driver Signing Policy and the user Group Policy
 * BehaviorOnFailedVerify. */
static enum inf_policy policy_value(P_OpenPolicy open, P_QueryValue query, P_CloseKey close,
                                    HKEY root, const char *path, const char *name, DWORD expected)
{
    HKEY key;
    DWORD type, value = 0, bytes = sizeof(value);
    LONG result = open(root, path, 0, KEY_QUERY_VALUE, &key);
    if (result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND)
        return INF_ABSENT;
    if (result != ERROR_SUCCESS)
        return INF_UNREADABLE;
    result = query(key, name, NULL, &type, (LPBYTE)&value, &bytes);
    if (close(key) != ERROR_SUCCESS)
        return INF_UNREADABLE;
    if (result == ERROR_FILE_NOT_FOUND)
        return INF_ABSENT;
    if (result != ERROR_SUCCESS || type != expected || value > 2 ||
        bytes != (expected == REG_BINARY ? 1 : sizeof(value)))
        return INF_UNREADABLE;
    return (enum inf_policy)(INF_IGNORE + value);
}

static int signing_policy(enum inf_policy *policy)
{
    static const char signing[] = "Software\\Microsoft\\Driver Signing";
    static const char policies[] = "Software\\Policies\\Microsoft\\Windows NT\\Driver Signing";
    P_OpenPolicy open = (P_OpenPolicy)real_resolve("advapi32.dll", "RegOpenKeyExA", OS_OTHER);
    P_QueryValue query = (P_QueryValue)real_resolve("advapi32.dll", "RegQueryValueExA", OS_OTHER);
    P_CloseKey close = (P_CloseKey)real_resolve("advapi32.dll", "RegCloseKey", OS_OTHER);
    if (!open || !query || !close)
        return 0;
    *policy = inf_effective_policy(
        policy_value(open, query, close, HKEY_LOCAL_MACHINE, signing, "Policy", REG_BINARY),
        policy_value(open, query, close, HKEY_CURRENT_USER, signing, "Policy", REG_DWORD),
        policy_value(open, query, close, HKEY_CURRENT_USER, policies, "BehaviorOnFailedVerify",
                     REG_DWORD));
    return 1;
}

enum inf_prompt x86_plan_prompt(struct x86_state *s, const struct x86_package *p, int unattended)
{
    struct inf_catalog catalog;
    struct inf_admission admission;
    enum inf_policy policy = INF_ABSENT;
    enum inf_row row;
    if (!s || !s->r || !p || !x86_evidence(s, p, s->r->package_dir, &catalog, &admission))
        return INF_REFUSE;
    row = inf_route_row(s->r->os_major, s->r->os_minor);
    if (row < INF_VISTA && !signing_policy(&policy))
        return INF_REFUSE;
    return inf_predict_prompt(row, policy, unattended, &catalog, &admission);
}
