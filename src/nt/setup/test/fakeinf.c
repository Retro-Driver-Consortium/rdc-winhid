/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <ctype.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../portinf_api.h"
#include "../setupreal.h"
#include "../realsys.h"
#include "fakeinf.h"

/* Public SetupAPI, CfgMgr32 and WinTrust values the floor headers lack. */
#define FI_ERROR_INF_IN_USE 0xE000023DUL     /* ERROR_INF_IN_USE_BY_DEVICES */
#define FI_SUOI_FORCEDELETE 1UL
#define FI_CR_SUCCESS 0UL
#define FI_CR_FAILURE 0x13UL
#define FI_CR_NO_SUCH_DEVNODE 0x0DUL
#define FI_CR_BUFFER_SMALL 0x1AUL
#define FI_CR_INVALID_POINTER 0x03UL
#define FI_DN_DRIVER_LOADED 0x2UL
#define FI_DN_STARTED 0x8UL
#define FI_DN_HAS_PROBLEM 0x400UL
#define FI_PROB_NEED_RESTART 14UL
#define FI_TRUST_E_NOSIGNATURE 0x800B0100UL
#define FI_TRUST_E_SUBJECT_NOT_TRUSTED 0x800B0004UL
#define FI_TRUST_E_BAD_DIGEST 0x80096010UL
#define FI_CERT_E_UNTRUSTEDROOT 0x800B0109UL
#define FI_E_INVALIDARG 0x80070057UL
#define FI_WTD_UI_NONE 2UL
#define FI_WTD_CHOICE_CATALOG 2UL
#define FI_ADDREG_APPEND 0x00000008UL
#define FI_SVC_ASSOC 0x00000002UL

struct fakeinf_world fakeinf;

void real_zero(void *p, unsigned n)
{
    memset(p, 0, n);
}

/* --- ordinals, faults and rebinds ------------------------------------ */

static int take(const char *what)
{
    unsigned i, n = ++fakeinf.ordinal;
    if (fakeinf.traced < FAKEINF_TRACE)
        fakeinf.trace[fakeinf.traced++] = what;
    for (i = 0; i < FAKEINF_REBINDS; ++i) {
        struct fakeinf_rebind *b = &fakeinf.rebind[i];
        if (!b->fired && b->at == n && b->device < fakeinf.devices) {
            struct fakeinf_device *d = &fakeinf.device[b->device];
            b->fired = 1;
            d->driver_key = 1;
            strcpy(d->inf_path, b->inf_path);
            strcpy(d->inf_section, b->inf_section);
        }
    }
    if (fakeinf.hook)
        fakeinf.hook(n, what);
    if (fakeinf.fault_at && fakeinf.fault_at == n) {
        SetLastError(fakeinf.fault_error ? fakeinf.fault_error : ERROR_GEN_FAILURE);
        return 1;
    }
    return 0;
}

int fakeinf_take(const char *what)
{
    return take(what);
}

unsigned fakeinf_trace_find(const char *what, unsigned first)
{
    unsigned i;
    for (i = first ? first - 1 : 0; i < fakeinf.traced; ++i)
        if (!strcmp(fakeinf.trace[i], what))
            return i + 1;
    return 0;
}

/* --- small helpers ---------------------------------------------------- */

static int same(const char *a, const char *b)
{
    return !lstrcmpiA(a, b);
}

static int has_prefix(const char *text, const char *prefix)
{
    for (; *prefix; ++text, ++prefix)
        if (toupper((unsigned char)*text) != toupper((unsigned char)*prefix))
            return 0;
    return 1;
}

static const char *base_name(const char *path)
{
    const char *p, *name = path;
    for (p = path; *p; ++p)
        if (*p == '\\' || *p == '/' || *p == ':')
            name = p + 1;
    return name;
}

static int copy_out(const char *text, char *out, DWORD size, DWORD *required)
{
    DWORD need = (DWORD)strlen(text) + 1;
    if (required)
        *required = need;
    if (!out && !size)
        return 1;
    if (!out || size < need) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    memcpy(out, text, need);
    return 1;
}

/* '|'-separated text to REG_MULTI_SZ bytes; returns the length, 0 for "". */
static unsigned multi(const char *list, char *out, unsigned size)
{
    unsigned n = 0;
    const char *p;
    if (!list || !*list)
        return 0;
    for (p = list; *p && n + 2 < size; ++p)
        out[n++] = *p == '|' ? 0 : *p;
    out[n++] = 0;
    out[n++] = 0;
    return n;
}

static int multi_has(const char *ids, unsigned len, const char *id)
{
    unsigned i = 0;
    while (i < len && ids[i]) {
        if (same(ids + i, id))
            return 1;
        i += (unsigned)strlen(ids + i) + 1;
    }
    return 0;
}

static int read_bytes(const char *path, char *buffer, unsigned size, unsigned *length)
{
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f)
        return 0;
    n = fread(buffer, 1, size, f);
    *length = (unsigned)n;
    if (n == size && fgetc(f) != EOF) {
        fclose(f);
        return 0;
    }
    fclose(f);
    return 1;
}

int fakeinf_write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    if (fwrite(text, 1, strlen(text), f) != strlen(text)) {
        fclose(f);
        return 0;
    }
    return fclose(f) == 0;
}

static void join(char *out, const char *a, const char *b)
{
    sprintf(out, "%s\\%s", a, b);
}

static void wide_to_ansi(const WCHAR *w, char *out, unsigned size)
{
    unsigned i;
    for (i = 0; i + 1 < size && w && w[i]; ++i)
        out[i] = (char)w[i];
    out[i] = 0;
}

static void ansi_to_wide(const char *s, WCHAR *out, unsigned size)
{
    unsigned i;
    for (i = 0; i + 1 < size && s[i]; ++i)
        out[i] = (WCHAR)(unsigned char)s[i];
    out[i] = 0;
}

static void guid_text(const GUID *g, char out[FAKEINF_GUID])
{
    sprintf(out, "{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
            (unsigned long)g->Data1, g->Data2, g->Data3, g->Data4[0], g->Data4[1],
            g->Data4[2], g->Data4[3], g->Data4[4], g->Data4[5], g->Data4[6], g->Data4[7]);
}

static void guid_parse(const char *text, GUID *g)
{
    unsigned long d1 = 0;
    unsigned d2 = 0, d3 = 0, b[8], i;
    memset(g, 0, sizeof(*g));
    memset(b, 0, sizeof(b));
    if (sscanf(text, "{%8lx-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &d1, &d2, &d3,
               &b[0], &b[1], &b[2], &b[3], &b[4], &b[5], &b[6], &b[7]) != 11)
        return;
    g->Data1 = d1;
    g->Data2 = (unsigned short)d2;
    g->Data3 = (unsigned short)d3;
    for (i = 0; i < 8; ++i)
        g->Data4[i] = (unsigned char)b[i];
}

/* --- SHA-1 (FIPS 180-1) for catalog member tags ----------------------- */

struct sha1 {
    unsigned long h[5], bits_low, bits_high;
    unsigned char block[64];
    unsigned used;
};

#define ROL(x, n) ((((x) << (n)) | ((x) >> (32 - (n)))) & 0xFFFFFFFFUL)

static void sha1_block(struct sha1 *s)
{
    unsigned long w[80], a, b, c, d, e, t;
    unsigned i;
    for (i = 0; i < 16; ++i)
        w[i] = ((unsigned long)s->block[4 * i] << 24) | ((unsigned long)s->block[4 * i + 1] << 16) |
               ((unsigned long)s->block[4 * i + 2] << 8) | s->block[4 * i + 3];
    for (i = 16; i < 80; ++i)
        w[i] = ROL(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
    a = s->h[0]; b = s->h[1]; c = s->h[2]; d = s->h[3]; e = s->h[4];
    for (i = 0; i < 80; ++i) {
        if (i < 20)
            t = ((b & c) | (~b & d)) + 0x5A827999UL;
        else if (i < 40)
            t = (b ^ c ^ d) + 0x6ED9EBA1UL;
        else if (i < 60)
            t = ((b & c) | (b & d) | (c & d)) + 0x8F1BBCDCUL;
        else
            t = (b ^ c ^ d) + 0xCA62C1D6UL;
        t = (ROL(a, 5) + t + e + w[i]) & 0xFFFFFFFFUL;
        e = d; d = c; c = ROL(b, 30); b = a; a = t;
    }
    s->h[0] = (s->h[0] + a) & 0xFFFFFFFFUL;
    s->h[1] = (s->h[1] + b) & 0xFFFFFFFFUL;
    s->h[2] = (s->h[2] + c) & 0xFFFFFFFFUL;
    s->h[3] = (s->h[3] + d) & 0xFFFFFFFFUL;
    s->h[4] = (s->h[4] + e) & 0xFFFFFFFFUL;
}

static void sha1_init(struct sha1 *s)
{
    memset(s, 0, sizeof(*s));
    s->h[0] = 0x67452301UL; s->h[1] = 0xEFCDAB89UL; s->h[2] = 0x98BADCFEUL;
    s->h[3] = 0x10325476UL; s->h[4] = 0xC3D2E1F0UL;
}

static void sha1_add(struct sha1 *s, const unsigned char *p, unsigned long n)
{
    while (n--) {
        s->block[s->used++] = *p++;
        s->bits_low = (s->bits_low + 8) & 0xFFFFFFFFUL;
        if (!s->bits_low)
            ++s->bits_high;
        if (s->used == 64) {
            sha1_block(s);
            s->used = 0;
        }
    }
}

static void sha1_end(struct sha1 *s, unsigned char out[20])
{
    unsigned long low = s->bits_low, high = s->bits_high;
    unsigned char pad = 0x80, zero = 0, length[8];
    unsigned i;
    for (i = 0; i < 4; ++i) {
        length[i] = (unsigned char)(high >> (24 - 8 * i));
        length[4 + i] = (unsigned char)(low >> (24 - 8 * i));
    }
    sha1_add(s, &pad, 1);
    while (s->used != 56)
        sha1_add(s, &zero, 1);
    sha1_add(s, length, 8);
    for (i = 0; i < 20; ++i)
        out[i] = (unsigned char)(s->h[i / 4] >> (24 - 8 * (i % 4)));
}

static void hex(const unsigned char *digest, char out[FAKEINF_HASH])
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned i;
    for (i = 0; i < 20; ++i) {
        out[2 * i] = digits[digest[i] >> 4];
        out[2 * i + 1] = digits[digest[i] & 15];
    }
    out[40] = 0;
}

static int sha1_handle(HANDLE file, unsigned char digest[20])
{
    struct sha1 s;
    unsigned char buffer[4096];
    DWORD got;
    if (SetFilePointer(file, 0, NULL, FILE_BEGIN) == 0xFFFFFFFFUL)
        return 0;
    sha1_init(&s);
    do {
        if (!ReadFile(file, buffer, sizeof(buffer), &got, NULL))
            return 0;
        sha1_add(&s, buffer, got);
    } while (got);
    sha1_end(&s, digest);
    return 1;
}

int fakeinf_sha1_file(const char *path, char out[FAKEINF_HASH])
{
    unsigned char digest[20];
    HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    int ok;
    if (file == INVALID_HANDLE_VALUE)
        return 0;
    ok = sha1_handle(file, digest);
    CloseHandle(file);
    if (ok)
        hex(digest, out);
    return ok;
}

/* --- INF text model ----------------------------------------------------
 * Sections with repeated headers merge. A line is "key = f1, f2" or
 * "f1, f2"; field 0 is the key and fails on a keyless line. Quotes group,
 * a doubled quote inside quotes is literal, ';' outside quotes starts a
 * comment and %name% expands from [Strings] when a field is read. */

#define INF_BYTES 32768
#define INF_POOL 49152
#define INF_LINES 1024
#define INF_SECTIONS 128
#define INF_FIELDS 16
#define INF_DOCS 4

struct inf_line {
    unsigned section, next, fields;
    int has_key;
    unsigned field[INF_FIELDS];
};
struct inf_doc {
    int used;
    char path[FAKEINF_PATH];
    char pool[INF_POOL];
    unsigned pool_used, sections, lines;
    unsigned name[INF_SECTIONS], first[INF_SECTIONS], last[INF_SECTIONS];
    struct inf_line line[INF_LINES];
};
static struct inf_doc docs[INF_DOCS];
static char inf_text[INF_BYTES];

static unsigned pool_add(struct inf_doc *d, const char *text, unsigned length)
{
    unsigned at = d->pool_used;
    if (at + length + 1 > INF_POOL)
        return 0;
    memcpy(d->pool + at, text, length);
    d->pool[at + length] = 0;
    d->pool_used += length + 1;
    return at;
}

static int section_index(const struct inf_doc *d, const char *name)
{
    unsigned i;
    for (i = 0; i < d->sections; ++i)
        if (same(d->pool + d->name[i], name))
            return (int)i;
    return -1;
}

static int parse_line(struct inf_doc *d, unsigned section, const char *p, const char *end)
{
    char field[512];
    unsigned n = 0, count = 0;
    int quoted = 0, key = 0, any = 0;
    struct inf_line *line;
    if (d->lines == INF_LINES)
        return 0;
    line = &d->line[d->lines];
    memset(line, 0, sizeof(*line));
    line->section = section;
    line->next = (unsigned)-1;
    line->field[0] = pool_add(d, "", 0);
    count = 1;
    for (;; ++p) {
        int stop = p == end || (!quoted && *p == ';');
        if (stop || (!quoted && (*p == ',' || (*p == '=' && !key && count == 1)))) {
            while (n && !quoted && (field[n - 1] == ' ' || field[n - 1] == '\t'))
                --n;
            if (!stop && *p == '=') {
                line->field[0] = pool_add(d, field, n);
                key = 1;
            } else {
                if (count == INF_FIELDS)
                    return 0;
                line->field[count++] = pool_add(d, field, n);
            }
            n = 0;
            any = 0;
            if (stop)
                break;
            continue;
        }
        if (*p == '"') {
            if (quoted && p + 1 < end && p[1] == '"') {
                ++p;
            } else {
                quoted = !quoted;
                any = 1;
                continue;
            }
        }
        if (!any && !quoted && (*p == ' ' || *p == '\t'))
            continue;
        any = 1;
        if (n + 1 >= sizeof(field))
            return 0;
        field[n++] = *p;
    }
    line->has_key = key;
    line->fields = count;
    if (d->first[section] == (unsigned)-1)
        d->first[section] = d->lines;
    else
        d->line[d->last[section]].next = d->lines;
    d->last[section] = d->lines;
    ++d->lines;
    return 1;
}

static int inf_load(struct inf_doc *d, const char *path)
{
    unsigned length, i = 0, start, end;
    int section = -1;
    memset(d, 0, sizeof(*d));
    if (!read_bytes(path, inf_text, sizeof(inf_text), &length))
        return 0;
    strncpy(d->path, path, sizeof(d->path) - 1);
    d->pool_used = 1;
    while (i < length) {
        start = i;
        while (i < length && inf_text[i] != '\n')
            ++i;
        end = i;
        ++i;
        if (end > start && inf_text[end - 1] == '\r')
            --end;
        while (start < end && (inf_text[start] == ' ' || inf_text[start] == '\t'))
            ++start;
        if (start == end || inf_text[start] == ';')
            continue;
        if (inf_text[start] == '[') {
            unsigned close = start + 1;
            char name[128];
            while (close < end && inf_text[close] != ']')
                ++close;
            if (close == end || close - start - 1 >= sizeof(name))
                return 0;
            memcpy(name, inf_text + start + 1, close - start - 1);
            name[close - start - 1] = 0;
            section = section_index(d, name);
            if (section < 0) {
                if (d->sections == INF_SECTIONS)
                    return 0;
                section = (int)d->sections++;
                d->name[section] = pool_add(d, name, (unsigned)strlen(name));
                d->first[section] = d->last[section] = (unsigned)-1;
            }
            continue;
        }
        if (section >= 0 && !parse_line(d, (unsigned)section, inf_text + start, inf_text + end))
            return 0;
    }
    d->used = 1;
    return 1;
}

static const char *raw_field(const struct inf_doc *d, unsigned line, unsigned index)
{
    const struct inf_line *l = &d->line[line];
    if (index >= l->fields || (!index && !l->has_key))
        return NULL;
    return d->pool + l->field[index];
}

static int string_value(const struct inf_doc *d, const char *name, char *out, unsigned size)
{
    int s = section_index(d, "Strings");
    unsigned l;
    if (s < 0)
        return 0;
    for (l = d->first[s]; l != (unsigned)-1; l = d->line[l].next)
        if (d->line[l].has_key && same(raw_field(d, l, 0), name) && d->line[l].fields > 1) {
            strncpy(out, raw_field(d, l, 1), size - 1);
            out[size - 1] = 0;
            return 1;
        }
    return 0;
}

static void expand(const struct inf_doc *d, const char *in, char *out, unsigned size)
{
    unsigned n = 0;
    while (*in && n + 1 < size) {
        const char *close = *in == '%' ? strchr(in + 1, '%') : NULL;
        if (close) {
            char name[128], value[512];
            unsigned length = (unsigned)(close - in - 1), i;
            if (!length) {
                out[n++] = '%';
                in = close + 1;
                continue;
            }
            if (length < sizeof(name)) {
                memcpy(name, in + 1, length);
                name[length] = 0;
                if (string_value(d, name, value, sizeof(value))) {
                    for (i = 0; value[i] && n + 1 < size; ++i)
                        out[n++] = value[i];
                    in = close + 1;
                    continue;
                }
            }
        }
        out[n++] = *in++;
    }
    out[n] = 0;
}

static int field(const struct inf_doc *d, unsigned line, unsigned index, char *out, unsigned size)
{
    const char *raw = raw_field(d, line, index);
    if (!raw)
        return 0;
    expand(d, raw, out, size);
    return 1;
}

static int find_key(const struct inf_doc *d, const char *section, const char *key)
{
    int s = section_index(d, section);
    unsigned l;
    char name[128];
    if (s < 0)
        return -1;
    for (l = d->first[s]; l != (unsigned)-1; l = d->line[l].next)
        if (!key || (d->line[l].has_key && field(d, l, 0, name, sizeof(name)) && same(name, key)))
            return (int)l;
    return -1;
}

/* SetupDiGetActualSectionToInstall order. */
static int actual_section(const struct inf_doc *d, const char *section, char *out, unsigned size,
                          const char **extension)
{
    const char *decorations[3];
    char name[256];
    unsigned i;
    decorations[0] = fakeinf.amd64 ? ".NTamd64" : ".NTx86";
    decorations[1] = ".NT";
    decorations[2] = "";
    for (i = 0; i < 3; ++i) {
        if (strlen(section) + strlen(decorations[i]) >= sizeof(name))
            return 0;
        sprintf(name, "%s%s", section, decorations[i]);
        if (section_index(d, name) >= 0 || i == 2) {
            if (strlen(name) + 1 > size)
                return 0;
            strcpy(out, name);
            if (extension)
                *extension = *decorations[i] ? out + strlen(section) : NULL;
            return 1;
        }
    }
    return 0;
}

static struct inf_doc *doc_handle(HINF h)
{
    unsigned i = (unsigned)((DWORD)h - 0x200);
    return i < INF_DOCS && docs[i].used ? &docs[i] : NULL;
}

/* --- devices, lists and driver nodes --------------------------------- */

#define LISTS 8
#define NODES 4

struct node {
    char inf[FAKEINF_PATH], section[FAKEINF_NAME], matched[FAKEINF_PATH];
    char ids[FAKEINF_IDS];
    unsigned hardware_len, ids_len;     /* first ID with its NUL; all IDs */
    char provider[LINE_LEN], description[LINE_LEN], manufacturer[LINE_LEN];
    DWORD low, high;
};
struct element {
    unsigned device;
    SP_DEVINSTALL_PARAMS_A params;
    unsigned nodes, selected;           /* selected is index + 1 */
    int built, remove_set, no_driver;
    DWORD type;                         /* of the built list */
    struct node node[NODES];
};
struct list {
    int used;
    unsigned count;
    struct element element[FAKEINF_DEVICES];
};
static struct list lists[LISTS];

static struct list *list_handle(HDEVINFO h)
{
    unsigned i = (unsigned)((DWORD)h - 0x100);
    return i < LISTS && lists[i].used ? &lists[i] : NULL;
}

static HDEVINFO new_list(void)
{
    unsigned i;
    for (i = 0; i < LISTS; ++i)
        if (!lists[i].used) {
            memset(&lists[i], 0, sizeof(lists[i]));
            lists[i].used = 1;
            ++fakeinf.open_lists;
            return (HDEVINFO)(DWORD)(0x100 + i);
        }
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return INVALID_HANDLE_VALUE;
}

static void fill_data(const struct list *l, unsigned slot, PSP_DEVINFO_DATA d)
{
    const struct fakeinf_device *dev = &fakeinf.device[l->element[slot].device];
    guid_parse(dev->class_guid, &d->ClassGuid);
    d->DevInst = l->element[slot].device + 1;
    d->Reserved = slot + 1;
}

static struct element *element_of(HDEVINFO h, PSP_DEVINFO_DATA d)
{
    struct list *l = list_handle(h);
    if (!l || !d || d->cbSize != sizeof(*d) || !d->Reserved || d->Reserved > l->count ||
        l->element[d->Reserved - 1].device + 1 != d->DevInst) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return &l->element[d->Reserved - 1];
}

static int add_element(struct list *l, unsigned device)
{
    struct element *e;
    unsigned i;
    for (i = 0; i < l->count; ++i)
        if (l->element[i].device == device)
            return (int)i;
    if (l->count == FAKEINF_DEVICES)
        return -1;
    e = &l->element[l->count];
    memset(e, 0, sizeof(*e));
    e->device = device;
    e->params.cbSize = sizeof(e->params);
    return (int)l->count++;
}

static struct fakeinf_device *devinst(DWORD d)
{
    return d && d <= fakeinf.devices && fakeinf.device[d - 1].exists ? &fakeinf.device[d - 1] : NULL;
}

static int find_device(const char *id)
{
    unsigned i;
    for (i = 0; i < fakeinf.devices; ++i)
        if (fakeinf.device[i].exists && same(fakeinf.device[i].id, id))
            return (int)i;
    return -1;
}

static void version_parse(const char *text, DWORD *high, DWORD *low)
{
    unsigned a = 0, b = 0, c = 0, d = 0;
    const char *comma = strchr(text, ',');
    sscanf(comma ? comma + 1 : text, "%u.%u.%u.%u", &a, &b, &c, &d);
    *high = ((DWORD)a << 16) | (b & 0xFFFF);
    *low = ((DWORD)c << 16) | (d & 0xFFFF);
}

/* Add the compatible nodes of one INF for a device, or with every all of
 * them, as the list of the class has them. */
static int build_nodes(struct element *e, const char *path, int every)
{
    static struct inf_doc d;
    const struct fakeinf_device *dev = &fakeinf.device[e->device];
    char provider[LINE_LEN], version[64], models[128], decorated[160], text[512];
    int s, m;
    unsigned l, k, f;
    FILE *compiled;
    if (!inf_load(&d, path))
        return 0;
    /* A compiled copy with wrong content hides every driver of its INF. */
    sprintf(text, "%.*s.pnf", (int)strlen(path) - 4, path);
    compiled = fopen(text, "rb");
    if (compiled) {
        k = (unsigned)fread(text, 1, 3, compiled);
        fclose(compiled);
        if (k == 3 && !memcmp(text, "BAD", 3))
            return 1;
        if (k == 3 && !memcmp(text, "ERR", 3))
            return 0;
    }
    provider[0] = version[0] = 0;
    if ((s = find_key(&d, "Version", "Provider")) >= 0)
        field(&d, (unsigned)s, 1, provider, sizeof(provider));
    if ((s = find_key(&d, "Version", "DriverVer")) >= 0) {
        char date[64], number[64];
        field(&d, (unsigned)s, 1, date, sizeof(date));
        number[0] = 0;
        field(&d, (unsigned)s, 2, number, sizeof(number));
        strcpy(version, number);
    }
    m = section_index(&d, "Manufacturer");
    if (m < 0)
        return 1;
    for (l = d.first[m]; l != (unsigned)-1; l = d.line[l].next) {
        char manufacturer[LINE_LEN];
        int x86 = 0, versioned = 0;
        manufacturer[0] = 0;
        field(&d, l, 0, manufacturer, sizeof(manufacturer));
        if (!field(&d, l, 1, models, sizeof(models)))
            continue;
        for (f = 2; f < d.line[l].fields; ++f) {
            field(&d, l, f, text, sizeof(text));
            /* A section for this very version comes before the plain ones. */
            {
                char exact[32];
                sprintf(exact, "%s.%lu.%lu", fakeinf.amd64 ? "NTamd64" : "NTx86", fakeinf.os_major,
                        fakeinf.os_minor);
                if (same(text, exact))
                    versioned = 1;
                /* The same for a workstation. */
                strcat(exact, ".1");
                if (same(text, exact))
                    versioned = 2;
            }
            if (same(text, "NTx86") && (fakeinf.os_major > 5 || fakeinf.os_minor >= 1))
                x86 = 1;
        }
        sprintf(decorated, fakeinf.amd64 ? "%s.NTamd64" : x86 ? "%s.NTx86" : "%s", models);
        if (versioned)
            sprintf(decorated + strlen(decorated), versioned == 2 ? ".%lu.%lu.1" : ".%lu.%lu",
                    fakeinf.os_major, fakeinf.os_minor);
        s = section_index(&d, decorated);
        if (s < 0)
            continue;
        for (k = d.first[s]; k != (unsigned)-1; k = d.line[k].next) {
            struct node *n;
            char id[FAKEINF_PATH];
            const char *matched = NULL;
            unsigned at = 0, i;
            if (d.line[k].fields < 3 || e->nodes == NODES)
                continue;
            n = &e->node[e->nodes];
            memset(n, 0, sizeof(*n));
            for (i = 2; i < d.line[k].fields; ++i) {
                field(&d, k, i, id, sizeof(id));
                if (at + strlen(id) + 2 > sizeof(n->ids))
                    break;
                strcpy(n->ids + at, id);
                at += (unsigned)strlen(id) + 1;
                if (i == 2)
                    n->hardware_len = at;
            }
            n->ids[at++] = 0;
            n->ids_len = at;
            /* Device hardware IDs rank before compatible IDs. */
            for (i = 0; !matched && i < dev->hardware_len && dev->hardware[i];
                 i += (unsigned)strlen(dev->hardware + i) + 1)
                if (multi_has(n->ids, n->ids_len, dev->hardware + i))
                    matched = dev->hardware + i;
            for (i = 0; !matched && i < dev->compatible_len && dev->compatible[i];
                 i += (unsigned)strlen(dev->compatible + i) + 1)
                if (multi_has(n->ids, n->ids_len, dev->compatible + i))
                    matched = dev->compatible + i;
            if (!matched && every)
                matched = n->ids;
            if (!matched)
                continue;
            strncpy(n->inf, path, sizeof(n->inf) - 1);
            field(&d, k, 1, n->section, sizeof(n->section));
            strcpy(n->matched, matched);
            field(&d, k, 0, n->description, sizeof(n->description));
            strcpy(n->provider, provider);
            strcpy(n->manufacturer, manufacturer);
            version_parse(version, &n->high, &n->low);
            ++e->nodes;
        }
    }
    return 1;
}

/* Merge one AddReg filter line into a REG_MULTI_SZ value. */
static void filter_line(const struct inf_doc *d, unsigned line, char *value, unsigned *length)
{
    char flags[32], item[FAKEINF_NAME];
    unsigned long bits;
    unsigned f;
    flags[0] = 0;
    field(d, line, 4, flags, sizeof(flags));
    bits = strtoul(flags, NULL, 0);
    if (!(bits & FI_ADDREG_APPEND))
        *length = 0;
    for (f = 5; f < d->line[line].fields; ++f) {
        field(d, line, f, item, sizeof(item));
        if (multi_has(value, *length, item))
            continue;
        if (!*length)
            *length = 1;
        if (*length + strlen(item) + 1 > FAKEINF_FILTERS)
            return;
        strcpy(value + *length - 1, item);
        *length += (unsigned)strlen(item) + 1;
        value[*length - 1] = 0;
    }
}

/* Bind the selected node: driver key, function service and HW filters,
 * each a subeffect. Returns zero with the error set on a fault. */
static int bind_node(struct element *e, const struct node *n, int *restart)
{
    static struct inf_doc d;
    struct fakeinf_device *dev = &fakeinf.device[e->device];
    char actual[FAKEINF_NAME], name[FAKEINF_NAME + 16], text[FAKEINF_NAME];
    int line;
    if (dev->bind_fails ||
        (dev->fails_from[0] && strlen(n->inf) >= strlen(dev->fails_from) &&
         !_stricmp(n->inf + strlen(n->inf) - strlen(dev->fails_from), dev->fails_from))) {
        SetLastError(ERROR_GEN_FAILURE);
        return 0;
    }
    if (!inf_load(&d, n->inf) || !actual_section(&d, n->section, actual, sizeof(actual), NULL)) {
        SetLastError(ERROR_GENERAL_SYNTAX);
        return 0;
    }
    if (take("bind:driverkey"))
        return 0;
    dev->driver_key = 1;
    strncpy(dev->inf_path, base_name(n->inf), sizeof(dev->inf_path) - 1);
    strcpy(dev->inf_section, actual);
    strcpy(dev->matching_id, n->matched);
    sprintf(dev->driver_version, "%lu.%lu.%lu.%lu", (unsigned long)(n->high >> 16),
            (unsigned long)(n->high & 0xFFFF), (unsigned long)(n->low >> 16),
            (unsigned long)(n->low & 0xFFFF));
    strcpy(dev->provider, n->provider);
    if (take("bind:service"))
        return 0;
    sprintf(name, "%s.Services", actual);
    for (line = find_key(&d, name, "AddService"); line >= 0;
         line = (int)d.line[line].next) {
        char flags[32];
        if (!d.line[line].has_key || !field(&d, (unsigned)line, 0, text, sizeof(text)) ||
            !same(text, "AddService"))
            continue;
        flags[0] = 0;
        field(&d, (unsigned)line, 2, flags, sizeof(flags));
        if (strtoul(flags, NULL, 0) & FI_SVC_ASSOC) {
            field(&d, (unsigned)line, 1, dev->service, sizeof(dev->service));
            break;
        }
    }
    if (take("bind:filters"))
        return 0;
    /* Windows drops both instance filter values before the INF writes. */
    dev->upper_len = dev->lower_len = 0;
    sprintf(name, "%s.HW", actual);
    for (line = find_key(&d, name, "AddReg"); line >= 0; line = (int)d.line[line].next) {
        unsigned f;
        if (!d.line[line].has_key || !field(&d, (unsigned)line, 0, text, sizeof(text)) ||
            !same(text, "AddReg"))
            continue;
        for (f = 1; f < d.line[line].fields; ++f) {
            char reg[FAKEINF_NAME];
            int r;
            field(&d, (unsigned)line, f, reg, sizeof(reg));
            for (r = find_key(&d, reg, NULL); r >= 0; r = (int)d.line[r].next) {
                char root[16], value[32];
                root[0] = value[0] = 0;
                field(&d, (unsigned)r, 1, root, sizeof(root));
                field(&d, (unsigned)r, 3, value, sizeof(value));
                if (!same(root, "HKR"))
                    continue;
                if (same(value, "UpperFilters"))
                    filter_line(&d, (unsigned)r, dev->upper, &dev->upper_len);
                else if (same(value, "LowerFilters"))
                    filter_line(&d, (unsigned)r, dev->lower, &dev->lower_len);
            }
        }
    }
    *restart = fakeinf.install_restart;
    if (dev->present) {
        dev->status = *restart ? FI_DN_HAS_PROBLEM : FI_DN_DRIVER_LOADED | FI_DN_STARTED;
        dev->problem = *restart ? FI_PROB_NEED_RESTART : 0;
    }
    ++dev->installs;
    return 1;
}

void fakeinf_process_gone(void)
{
    memset(lists, 0, sizeof(lists));
    memset(docs, 0, sizeof(docs));
    fakeinf.open_lists = fakeinf.open_keys = fakeinf.open_infs = fakeinf.open_catalogs = 0;
    fakeinf.open_admins = fakeinf.open_catinfo = fakeinf.open_certs = 0;
    fakeinf.quiet = 0;
}

/* --- world setup ------------------------------------------------------ */

static void remove_matching(const char *dir, const char *pattern)
{
    WIN32_FIND_DATAA data;
    char path[FAKEINF_PATH];
    HANDLE find;
    join(path, dir, pattern);
    find = FindFirstFileA(path, &data);
    if (find == INVALID_HANDLE_VALUE)
        return;
    do {
        join(path, dir, data.cFileName);
        DeleteFileA(path);
    } while (FindNextFileA(find, &data));
    FindClose(find);
}

int fakeinf_init(const char *root, unsigned long major, unsigned long minor)
{
    char path[FAKEINF_PATH];
    if (strlen(root) + 40 >= FAKEINF_PATH)
        return 0;
    memset(&fakeinf, 0, sizeof(fakeinf));
    memset(lists, 0, sizeof(lists));
    memset(docs, 0, sizeof(docs));
    strcpy(fakeinf.root, root);
    fakeinf.os_major = major;
    fakeinf.os_minor = minor;
    fakeinf.policy_machine = fakeinf.policy_user = fakeinf.policy_group = -1;
    join(path, root, "Inf");
    CreateDirectoryA(path, NULL);
    remove_matching(path, "oem*.*");
    remove_matching(path, "setupapi.dev.log");
    join(path, root, "System32");
    CreateDirectoryA(path, NULL);
    join(path, root, "setupapi.log");
    DeleteFileA(path);
    return fakeinf_device("HTREE\\ROOT\\0", -2, "", "", "", 1) == 0;
}

unsigned fakeinf_multi(const char *list, char *out, unsigned size)
{
    return multi(list, out, size);
}

int fakeinf_device(const char *id, int parent, const char *hardware, const char *compatible,
                   const char *class_guid, int present)
{
    struct fakeinf_device *d;
    if (fakeinf.devices == FAKEINF_DEVICES || strlen(id) >= FAKEINF_PATH ||
        strlen(class_guid) >= FAKEINF_GUID || parent >= (int)fakeinf.devices)
        return -1;
    d = &fakeinf.device[fakeinf.devices];
    memset(d, 0, sizeof(*d));
    d->exists = 1;
    d->present = present;
    strcpy(d->id, id);
    d->parent = parent == -2 ? 0 : parent < 0 ? 1 : (unsigned)parent + 1;
    d->hardware_len = multi(hardware, d->hardware, sizeof(d->hardware));
    d->compatible_len = multi(compatible, d->compatible, sizeof(d->compatible));
    strcpy(d->class_guid, class_guid);
    d->status = present ? FI_DN_DRIVER_LOADED | FI_DN_STARTED : 0;
    return (int)fakeinf.devices++;
}

void fakeinf_driver_key(unsigned device, const char *inf, const char *section,
                        const char *matching, const char *version, const char *provider)
{
    struct fakeinf_device *d = &fakeinf.device[device];
    d->driver_key = inf != NULL;
    d->inf_path[0] = d->inf_section[0] = d->matching_id[0] = 0;
    d->driver_version[0] = d->provider[0] = 0;
    if (!inf)
        return;
    strncpy(d->inf_path, inf, sizeof(d->inf_path) - 1);
    strncpy(d->inf_section, section ? section : "", sizeof(d->inf_section) - 1);
    strncpy(d->matching_id, matching ? matching : "", sizeof(d->matching_id) - 1);
    strncpy(d->driver_version, version ? version : "", sizeof(d->driver_version) - 1);
    strncpy(d->provider, provider ? provider : "", sizeof(d->provider) - 1);
}

void fakeinf_device_filters(unsigned device, int upper, const char *list)
{
    struct fakeinf_device *d = &fakeinf.device[device];
    if (upper)
        d->upper_len = multi(list, d->upper, sizeof(d->upper));
    else
        d->lower_len = multi(list, d->lower, sizeof(d->lower));
}

int fakeinf_class(const char *guid, const char *upper, const char *lower)
{
    struct fakeinf_class *c;
    if (fakeinf.classes == FAKEINF_CLASSES || strlen(guid) >= FAKEINF_GUID)
        return -1;
    c = &fakeinf.klass[fakeinf.classes];
    memset(c, 0, sizeof(*c));
    strcpy(c->guid, guid);
    c->upper_len = multi(upper, c->upper, sizeof(c->upper));
    c->lower_len = multi(lower, c->lower, sizeof(c->lower));
    return (int)fakeinf.classes++;
}

static struct fakeinf_catalog *new_catalog(void)
{
    unsigned i;
    for (i = 0; i < FAKEINF_CATALOGS; ++i)
        if (!fakeinf.catalog[i].exists) {
            memset(&fakeinf.catalog[i], 0, sizeof(fakeinf.catalog[i]));
            fakeinf.catalog[i].exists = 1;
            return &fakeinf.catalog[i];
        }
    return NULL;
}

int fakeinf_catalog_add(const char *name, const char *dir, const char *members,
                        enum fakeinf_trust trust, int sha1_signature)
{
    struct fakeinf_catalog *c = new_catalog();
    const char *p = members;
    if (!c || strlen(name) >= FAKEINF_NAME)
        return -1;
    strcpy(c->name, name);
    c->trust = trust;
    c->sha1_signature = sha1_signature;
    while (p && *p && c->members < FAKEINF_MEMBERS) {
        struct fakeinf_member *m = &c->member[c->members];
        char item[FAKEINF_NAME + FAKEINF_HASH + 2], path[FAKEINF_PATH], *eq;
        unsigned n = 0;
        while (*p && *p != '|' && n + 1 < sizeof(item))
            item[n++] = *p++;
        item[n] = 0;
        if (*p == '|')
            ++p;
        eq = strchr(item, '=');
        if (eq) {
            *eq = 0;
            strncpy(m->tag, eq + 1, sizeof(m->tag) - 1);
        } else {
            join(path, dir, item);
            if (!fakeinf_sha1_file(path, m->tag))
                return -1;
        }
        strncpy(m->file, item, sizeof(m->file) - 1);
        ++c->members;
    }
    return (int)(c - fakeinf.catalog);
}

struct fakeinf_published *fakeinf_find_published(const char *name)
{
    unsigned i;
    for (i = 0; i < FAKEINF_PUBLISHED; ++i)
        if (fakeinf.published[i].exists && same(fakeinf.published[i].name, name))
            return &fakeinf.published[i];
    return NULL;
}

unsigned fakeinf_references(const char *oem)
{
    unsigned i, n = 0;
    for (i = 0; i < fakeinf.devices; ++i)
        if (fakeinf.device[i].exists && (fakeinf.device[i].driver_key || fakeinf.device[i].leaving) &&
            same(fakeinf.device[i].inf_path, oem))
            ++n;
    return n;
}

void fakeinf_boot(void)
{
    unsigned i;
    for (i = 0; i < fakeinf.devices; ++i) {
        struct fakeinf_device *d = &fakeinf.device[i];
        if (d->leaving)
            d->exists = d->driver_key = d->leaving = 0;
        if (d->exists && d->present && d->problem == FI_PROB_NEED_RESTART) {
            d->problem = 0;
            d->status = FI_DN_DRIVER_LOADED | FI_DN_STARTED;
        }
    }
}

/* --- setupapi.dll ----------------------------------------------------- */

static char copy_buffer[INF_BYTES], existing_buffer[INF_BYTES];

/* Windows takes the catalog beside the INF. */
static void register_from(struct fakeinf_published *pub, unsigned n)
{
    unsigned c;
    for (c = 0; c < FAKEINF_CATALOGS; ++c) {
        struct fakeinf_catalog *src = &fakeinf.catalog[c];
        if (src->exists && !src->registered && same(src->name, pub->original_catalog)) {
            struct fakeinf_catalog *reg = new_catalog();
            if (reg) {
                *reg = *src;
                reg->registered = 1;
                sprintf(reg->oem_name, "oem%u.cat", n);
                pub->catalog = 1;
            }
            break;
        }
    }
}

static BOOL WINAPI f_SetupCopyOEMInfA(PCSTR source, PCSTR location, DWORD media, DWORD style,
                                      PSTR dest, DWORD size, PDWORD required, PSTR *component)
{
    struct fakeinf_published *pub = NULL;
    char path[FAKEINF_PATH], name[16], catalog[FAKEINF_NAME];
    unsigned length, other, i, n;
    static struct inf_doc d;
    int line;
    (void)location;
    (void)media;
    if (take("SetupCopyOEMInfA"))
        return FALSE;
    if (fakeinf.copy_fails) {
        SetLastError(ERROR_WRITE_FAULT);
        return FALSE;
    }
    if (!source || !read_bytes(source, copy_buffer, sizeof(copy_buffer), &length)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    for (i = 0; i < FAKEINF_PUBLISHED; ++i) {
        struct fakeinf_published *p = &fakeinf.published[i];
        sprintf(path, "%s\\Inf\\%s", fakeinf.root, p->name);
        if (p->exists && read_bytes(path, existing_buffer, sizeof(existing_buffer), &other) &&
            other == length && !memcmp(existing_buffer, copy_buffer, length)) {
            pub = p;
            break;
        }
    }
    if (pub) {
        sprintf(path, "%s\\Inf\\%s", fakeinf.root, pub->name);
        if (dest && size)
            copy_out(path, dest, size, required);
        if (style & SP_COPY_NOOVERWRITE) {
            SetLastError(ERROR_FILE_EXISTS);
            return FALSE;
        }
        if (!copy_out(path, dest, size, required))
            return FALSE;
        if (take("SetupCopyOEMInfA:end"))
            return FALSE;
        ++pub->copies;
        if (!pub->catalog)
            register_from(pub, (unsigned)atoi(pub->name + 3));
        if (component)
            *component = dest ? dest + strlen(fakeinf.root) + 5 : NULL;
        return TRUE;
    }
    for (n = fakeinf.next_oem;; ++n) {
        sprintf(name, "oem%u.inf", n);
        sprintf(path, "%s\\Inf\\%s", fakeinf.root, name);
        if (!fakeinf_find_published(name) && GetFileAttributesA(path) == 0xFFFFFFFFUL)
            break;
    }
    for (i = 0; i < FAKEINF_PUBLISHED && fakeinf.published[i].exists; ++i)
        ;
    if (i == FAKEINF_PUBLISHED) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (!copy_out(path, dest, size, required))
        return FALSE;
    catalog[0] = 0;
    if (inf_load(&d, source) && (line = find_key(&d, "Version", "CatalogFile")) >= 0)
        field(&d, (unsigned)line, 1, catalog, sizeof(catalog));
    if (take("SetupCopyOEMInfA:inf"))
        return FALSE;
    pub = &fakeinf.published[i];
    memset(pub, 0, sizeof(*pub));
    pub->exists = 1;
    strcpy(pub->name, name);
    strncpy(pub->original_inf, base_name(source), sizeof(pub->original_inf) - 1);
    strcpy(pub->original_catalog, catalog);
    strncpy(pub->source, source, sizeof(pub->source) - 1);
    pub->copies = 1;
    {
        FILE *f = fopen(path, "wb");
        if (f) {
            fwrite(copy_buffer, 1, length, f);
            fclose(f);
        }
    }
    if (take("SetupCopyOEMInfA:pnf"))
        return FALSE;
    path[strlen(path) - 3] = 'p';
    fakeinf_write_file(path, "PNF");
    path[strlen(path) - 3] = 'i';
    pub->pnf = 1;
    if (catalog[0]) {
        if (take("SetupCopyOEMInfA:catalog"))
            return FALSE;
        register_from(pub, n);
    }
    if (fakeinf.os_major >= 6) {
        if (take("SetupCopyOEMInfA:store"))
            return FALSE;
        sprintf(pub->store_path, "%s\\System32\\DriverStore\\FileRepository\\%s_x86_%u\\%s",
                fakeinf.root, pub->original_inf, n, pub->original_inf);
        pub->store = 1;
    }
    if (take("SetupCopyOEMInfA:end"))
        return FALSE;
    if (component)
        *component = dest ? dest + strlen(fakeinf.root) + 5 : NULL;
    return TRUE;
}

static BOOL WINAPI f_SetupUninstallOEMInfA(PCSTR name, DWORD flags, PVOID reserved)
{
    struct fakeinf_published *pub;
    char path[FAKEINF_PATH];
    unsigned c;
    if (take("SetupUninstallOEMInfA"))
        return FALSE;
    pub = name ? fakeinf_find_published(name) : NULL;
    if (fakeinf.uninstall_refuses && !(flags & FI_SUOI_FORCEDELETE)) {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (reserved || !pub) {
        SetLastError(reserved ? ERROR_INVALID_PARAMETER : ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    if (fakeinf_references(name) && !(flags & FI_SUOI_FORCEDELETE)) {
        SetLastError(FI_ERROR_INF_IN_USE);
        return FALSE;
    }
    if (take("SetupUninstallOEMInfA:inf"))
        return FALSE;
    sprintf(path, "%s\\Inf\\%s", fakeinf.root, pub->name);
    DeleteFileA(path);
    if (take("SetupUninstallOEMInfA:pnf"))
        return FALSE;
    path[strlen(path) - 3] = 'p';
    DeleteFileA(path);
    pub->pnf = 0;
    if (pub->catalog) {
        if (take("SetupUninstallOEMInfA:catalog"))
            return FALSE;
        for (c = 0; c < FAKEINF_CATALOGS; ++c) {
            struct fakeinf_catalog *k = &fakeinf.catalog[c];
            char oem[16];
            sprintf(oem, "%.*s.cat", (int)(strlen(pub->name) - 4), pub->name);
            if (k->exists && k->registered && same(k->oem_name, oem))
                k->exists = 0;
        }
        pub->catalog = 0;
    }
    if (pub->store) {
        if (take("SetupUninstallOEMInfA:store"))
            return FALSE;
        pub->store = 0;
    }
    pub->exists = 0;
    return TRUE;
}

static HDEVINFO WINAPI f_SetupDiGetClassDevsA(const GUID *guid, PCSTR enumerator, HWND parent,
                                             DWORD flags)
{
    HDEVINFO h;
    struct list *l;
    char text[FAKEINF_GUID];
    unsigned i;
    (void)parent;
    if (take("SetupDiGetClassDevsA"))
        return INVALID_HANDLE_VALUE;
    if (enumerator || (!(flags & DIGCF_ALLCLASSES) && !guid)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    h = new_list();
    if (h == INVALID_HANDLE_VALUE)
        return h;
    l = list_handle(h);
    text[0] = 0;
    if (!(flags & DIGCF_ALLCLASSES))
        guid_text(guid, text);
    for (i = 0; i < fakeinf.devices; ++i) {
        const struct fakeinf_device *d = &fakeinf.device[i];
        if (!d->exists || ((flags & DIGCF_PRESENT) && !d->present) ||
            (text[0] && !same(text, d->class_guid)))
            continue;
        add_element(l, i);
    }
    return h;
}

static BOOL WINAPI f_SetupDiEnumDeviceInfo(HDEVINFO h, DWORD index, PSP_DEVINFO_DATA d)
{
    struct list *l = list_handle(h);
    if (take("SetupDiEnumDeviceInfo"))
        return FALSE;
    if (!l || !d || d->cbSize != sizeof(*d)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (index >= l->count) {
        SetLastError(ERROR_NO_MORE_ITEMS);
        return FALSE;
    }
    fill_data(l, index, d);
    return TRUE;
}

static BOOL WINAPI f_SetupDiGetDeviceInstanceIdA(HDEVINFO h, PSP_DEVINFO_DATA d, PSTR id,
                                                 DWORD size, PDWORD required)
{
    struct element *e;
    if (take("SetupDiGetDeviceInstanceIdA"))
        return FALSE;
    e = element_of(h, d);
    return e && copy_out(fakeinf.device[e->device].id, id, size, required);
}

static HDEVINFO WINAPI f_SetupDiCreateDeviceInfoList(const GUID *guid, HWND parent)
{
    (void)guid;
    (void)parent;
    if (take("SetupDiCreateDeviceInfoList"))
        return INVALID_HANDLE_VALUE;
    return new_list();
}

static BOOL WINAPI f_SetupDiOpenDeviceInfoA(HDEVINFO h, PCSTR id, HWND parent, DWORD flags,
                                            PSP_DEVINFO_DATA d)
{
    struct list *l = list_handle(h);
    int device, slot;
    (void)parent;
    (void)flags;
    if (take("SetupDiOpenDeviceInfoA"))
        return FALSE;
    if (!l || !id || (d && d->cbSize != sizeof(*d))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    device = find_device(id);
    if (device < 0) {
        SetLastError(ERROR_NO_SUCH_DEVINST);
        return FALSE;
    }
    slot = add_element(l, (unsigned)device);
    if (slot < 0) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return FALSE;
    }
    if (d)
        fill_data(l, (unsigned)slot, d);
    return TRUE;
}

static BOOL WINAPI f_SetupDiDestroyDeviceInfoList(HDEVINFO h)
{
    struct list *l = list_handle(h);
    if (take("SetupDiDestroyDeviceInfoList"))
        return FALSE;
    if (!l) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    l->used = 0;
    --fakeinf.open_lists;
    return TRUE;
}

static BOOL WINAPI f_SetupDiGetDeviceRegistryPropertyA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD property,
                                                       PDWORD type, PBYTE buffer, DWORD size,
                                                       PDWORD required)
{
    struct element *e;
    const struct fakeinf_device *dev;
    const char *bytes = NULL;
    DWORD length = 0, kind = REG_SZ;
    if (take("SetupDiGetDeviceRegistryPropertyA"))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    dev = &fakeinf.device[e->device];
    switch (property) {
    case SPDRP_HARDWAREID:
        bytes = dev->hardware; length = dev->hardware_len; kind = REG_MULTI_SZ; break;
    case SPDRP_COMPATIBLEIDS:
        bytes = dev->compatible; length = dev->compatible_len; kind = REG_MULTI_SZ; break;
    case SPDRP_UPPERFILTERS:
        bytes = dev->upper; length = dev->upper_len; kind = REG_MULTI_SZ; break;
    case SPDRP_LOWERFILTERS:
        bytes = dev->lower; length = dev->lower_len; kind = REG_MULTI_SZ; break;
    case SPDRP_CLASSGUID:
        bytes = dev->class_guid; length = dev->class_guid[0] ? (DWORD)strlen(bytes) + 1 : 0; break;
    case SPDRP_SERVICE:
        bytes = dev->service; length = dev->service[0] ? (DWORD)strlen(bytes) + 1 : 0; break;
    case SPDRP_FRIENDLYNAME:
        bytes = dev->friendly; length = dev->friendly[0] ? (DWORD)strlen(bytes) + 1 : 0; break;
    case SPDRP_DEVICEDESC:
        bytes = dev->desc; length = dev->desc[0] ? (DWORD)strlen(bytes) + 1 : 0; break;
    case SPDRP_CONFIGFLAGS:
        bytes = (const char *)&dev->config; length = dev->config ? sizeof(dev->config) : 0; kind = REG_DWORD; break;
    case SPDRP_DRIVER:                  /* the driver key's place under Class */
        bytes = "{745a17a0-74d3-11d0-b6fe-00a0c90f57da}\\0000";
        length = dev->driver_key ? (DWORD)strlen(bytes) + 1 : 0; break;
    default:
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!length) {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    if (type)
        *type = kind;
    if (required)
        *required = length;
    if (!buffer || size < length) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(buffer, bytes, length);
    return TRUE;
}

static BOOL WINAPI f_SetupDiSetDeviceRegistryPropertyA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD property,
                                                       const BYTE *buffer, DWORD size)
{
    struct element *e;
    struct fakeinf_device *dev;
    char *value;
    unsigned *length;
    if (take("SetupDiSetDeviceRegistryPropertyA"))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    dev = &fakeinf.device[e->device];
    if (property == SPDRP_CONFIGFLAGS && size == sizeof(dev->config)) {
        memcpy(&dev->config, buffer, size);
        return TRUE;
    }
    if (property == SPDRP_UPPERFILTERS) {
        value = dev->upper; length = &dev->upper_len;
    } else if (property == SPDRP_LOWERFILTERS) {
        value = dev->lower; length = &dev->lower_len;
    } else {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!buffer || !size) {
        /* As read on XP SP3: no value, nothing to delete. */
        if (!*length) {
            SetLastError(ERROR_INVALID_DATA);
            return FALSE;
        }
        *length = 0;
        return TRUE;
    }
    if (size > FAKEINF_FILTERS || size < 2 || buffer[size - 1] || buffer[size - 2]) {
        SetLastError(ERROR_INVALID_DATA);
        return FALSE;
    }
    memcpy(value, buffer, size);
    *length = size;
    return TRUE;
}

static HKEY WINAPI f_SetupDiOpenDevRegKey(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD scope, DWORD profile,
                                          DWORD kind, REGSAM access)
{
    struct element *e;
    (void)access;
    if (take("SetupDiOpenDevRegKey"))
        return (HKEY)INVALID_HANDLE_VALUE;
    e = element_of(h, d);
    if (!e)
        return (HKEY)INVALID_HANDLE_VALUE;
    if (scope == DICS_FLAG_GLOBAL && !profile && kind == DIREG_DEV) {
        if (!fakeinf.device[e->device].hardware_values) {
            SetLastError(ERROR_KEY_DOES_NOT_EXIST);
            return (HKEY)INVALID_HANDLE_VALUE;
        }
        ++fakeinf.open_keys;
        return (HKEY)(DWORD)(0x1800 + e->device);
    }
    if (scope != DICS_FLAG_GLOBAL || profile || kind != DIREG_DRV) {
        SetLastError(ERROR_INVALID_FLAGS);
        return (HKEY)INVALID_HANDLE_VALUE;
    }
    if (!fakeinf.device[e->device].driver_key) {
        SetLastError(ERROR_KEY_DOES_NOT_EXIST);
        return (HKEY)INVALID_HANDLE_VALUE;
    }
    if (fakeinf.device[e->device].key_closed && !--fakeinf.device[e->device].key_closed) {
        SetLastError(ERROR_ACCESS_DENIED);
        return (HKEY)INVALID_HANDLE_VALUE;
    }
    ++fakeinf.open_keys;
    return (HKEY)(DWORD)(0x1000 + e->device);
}

static BOOL WINAPI f_SetupDiBuildDriverInfoList(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD type)
{
    struct element *e;
    if (take("SetupDiBuildDriverInfoList"))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    /* The list of the class is only asked for one INF. */
    if ((type != SPDIT_COMPATDRIVER &&
         (type != SPDIT_CLASSDRIVER || !(e->params.Flags & DI_ENUMSINGLEINF))) ||
        ((e->params.Flags & DI_ENUMSINGLEINF) && !e->params.DriverPath[0])) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    e->nodes = 0;
    if (!(e->params.Flags & DI_ENUMSINGLEINF)) {
        WIN32_FIND_DATAA data;
        char dir[FAKEINF_PATH], path[FAKEINF_PATH];
        HANDLE find;
        join(dir, fakeinf.root, "Inf");
        join(path, dir, "*.inf");
        find = FindFirstFileA(path, &data);
        if (find != INVALID_HANDLE_VALUE) {
            do {
                join(path, dir, data.cFileName);
                build_nodes(e, path, 0);
            } while (FindNextFileA(find, &data));
            FindClose(find);
        }
    } else if (!build_nodes(e, e->params.DriverPath, type == SPDIT_CLASSDRIVER)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    e->built = 1;
    e->type = type;
    return TRUE;
}

static BOOL WINAPI f_SetupDiEnumDriverInfoA(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD type, DWORD index,
                                            INF_DRIVER_NODE *out)
{
    struct element *e;
    const struct node *n;
    if (take("SetupDiEnumDriverInfoA"))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    if ((e->built && type != e->type) || !out || out->size != sizeof(*out)) {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!e->built || index >= e->nodes) {
        SetLastError(ERROR_NO_MORE_ITEMS);
        return FALSE;
    }
    n = &e->node[index];
    memset(out, 0, sizeof(*out));
    out->size = sizeof(*out);
    out->type = type;
    out->reserved = index + 1;
    strcpy(out->description, n->description);
    strcpy(out->manufacturer, n->manufacturer);
    strcpy(out->provider, n->provider);
    out->version_low = n->low;
    out->version_high = n->high;
    return TRUE;
}

static struct node *node_of(struct element *e, const INF_DRIVER_NODE *in)
{
    if (!in || !in->reserved || in->reserved > e->nodes) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return &e->node[in->reserved - 1];
}

/* The first node of an INF ranks best; all INFs rank alike. */
static BOOL WINAPI f_SetupDiGetDriverInstallParamsA(HDEVINFO h, PSP_DEVINFO_DATA d,
                                                    INF_DRIVER_NODE *in, PSP_DRVINSTALL_PARAMS out)
{
    struct element *e;
    if (take("SetupDiGetDriverInstallParamsA"))
        return FALSE;
    e = element_of(h, d);
    if (!e || !node_of(e, in) || !out || out->cbSize != sizeof(*out))
        return FALSE;
    out->Rank = in->reserved;
    return TRUE;
}

static BOOL WINAPI f_SetupDiGetDriverInfoDetailA(HDEVINFO h, PSP_DEVINFO_DATA d, INF_DRIVER_NODE *in,
                                                 PSP_DRVINFO_DETAIL_DATA_A detail, DWORD size,
                                                 PDWORD required)
{
    struct element *e;
    const struct node *n;
    DWORD fixed = FIELD_OFFSET(SP_DRVINFO_DETAIL_DATA_A, HardwareID), need;
    if (take("SetupDiGetDriverInfoDetailA"))
        return FALSE;
    e = element_of(h, d);
    if (!e || !(n = node_of(e, in)))
        return FALSE;
    need = fixed + (n->ids_len > n->hardware_len ? n->ids_len : n->hardware_len);
    if (required)
        *required = need;
    if (!detail || detail->cbSize != sizeof(*detail) || size < fixed) {
        SetLastError(detail ? ERROR_INVALID_USER_BUFFER : ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    detail->CompatIDsOffset = n->ids_len > n->hardware_len + 1 ? n->hardware_len : 0;
    detail->CompatIDsLength = n->ids_len > n->hardware_len + 1 ? n->ids_len - n->hardware_len : 0;
    strcpy(detail->SectionName, n->section);
    strcpy(detail->InfFileName, n->inf);
    strcpy(detail->DrvDescription, n->description);
    if (size < need) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    memcpy(detail->HardwareID, n->ids, need - fixed);
    return TRUE;
}

static BOOL WINAPI f_SetupDiDestroyDriverInfoList(HDEVINFO h, PSP_DEVINFO_DATA d, DWORD type)
{
    struct element *e;
    (void)type;
    if (take("SetupDiDestroyDriverInfoList"))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    e->built = 0;
    e->nodes = 0;
    e->selected = 0;
    return TRUE;
}

static BOOL WINAPI f_SetupDiGetDeviceInstallParamsA(HDEVINFO h, PSP_DEVINFO_DATA d,
                                                    PSP_DEVINSTALL_PARAMS_A params)
{
    struct element *e;
    if (take("SetupDiGetDeviceInstallParamsA"))
        return FALSE;
    e = element_of(h, d);
    if (!e || !params || params->cbSize != sizeof(*params)) {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    *params = e->params;
    return TRUE;
}

static BOOL WINAPI f_SetupDiSetDeviceInstallParamsA(HDEVINFO h, PSP_DEVINFO_DATA d,
                                                    PSP_DEVINSTALL_PARAMS_A params)
{
    struct element *e;
    if (take("SetupDiSetDeviceInstallParamsA"))
        return FALSE;
    e = element_of(h, d);
    if (!e || !params || params->cbSize != sizeof(*params)) {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    e->params = *params;
    return TRUE;
}

static BOOL WINAPI f_SetupDiSetSelectedDriverA(HDEVINFO h, PSP_DEVINFO_DATA d, INF_DRIVER_NODE *in)
{
    struct element *e;
    if (take("SetupDiSetSelectedDriverA"))
        return FALSE;
    e = element_of(h, d);
    if (e && !in) {
        e->selected = 0;
        e->no_driver = 1;
        return TRUE;
    }
    if (!e || !node_of(e, in))
        return FALSE;
    e->selected = in->reserved;
    e->no_driver = 0;
    return TRUE;
}

static BOOL WINAPI f_SetupDiSetClassInstallParamsA(HDEVINFO h, PSP_DEVINFO_DATA d,
                                                   PSP_CLASSINSTALL_HEADER header, DWORD size)
{
    struct element *e;
    const SP_REMOVEDEVICE_PARAMS *remove = (const SP_REMOVEDEVICE_PARAMS *)header;
    if (take("SetupDiSetClassInstallParamsA"))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    if (!header) {
        e->remove_set = 0;
        return TRUE;
    }
    if (header->cbSize != sizeof(*header) || header->InstallFunction != DIF_REMOVE ||
        size != sizeof(*remove) || remove->Scope != DI_REMOVEDEVICE_GLOBAL) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    e->remove_set = 1;
    return TRUE;
}

/* The device keeps its place and loses its driver key and service. */
static BOOL no_driver(struct fakeinf_device *dev)
{
    if (take("bind:none"))
        return FALSE;
    dev->driver_key = 0;
    dev->service[0] = 0;
    dev->upper_len = dev->lower_len = 0;
    ++dev->installs;
    return TRUE;
}

static const char *dif_name(DI_FUNCTION dif)
{
    switch (dif) {
    case 0x18: return "DIF_ALLOW_INSTALL";
    case 0x15: return "DIF_INSTALLDEVICEFILES";
    case 0x22: return "DIF_REGISTER_COINSTALLERS";
    case 0x20: return "DIF_INSTALLINTERFACES";
    case DIF_INSTALLDEVICE: return "DIF_INSTALLDEVICE";
    case DIF_REMOVE: return "DIF_REMOVE";
    default: return "DIF_OTHER";
    }
}

static BOOL WINAPI f_SetupDiCallClassInstaller(DI_FUNCTION dif, HDEVINFO h, PSP_DEVINFO_DATA d)
{
    struct element *e;
    struct fakeinf_device *dev;
    int restart = 0;
    if (take(dif_name(dif)))
        return FALSE;
    e = element_of(h, d);
    if (!e)
        return FALSE;
    dev = &fakeinf.device[e->device];
    switch (dif) {
    case 0x18: case 0x15: case 0x22: case 0x20:
        if (!e->selected) {
            SetLastError(ERROR_NO_DRIVER_SELECTED);
            return FALSE;
        }
        if (dif == 0x18 && same(base_name(e->node[e->selected - 1].inf), "msmouse.inf") &&
            fakeinf.os_major == 5 && fakeinf.os_minor && !fakeinf.quiet)    /* DI_QUIETINSTALL alone does not stop it on XP SP3 */
            ++fakeinf.port_question;
        return TRUE;
    case DIF_INSTALLDEVICE:
        if (!e->selected && e->no_driver)
            return no_driver(dev);
        if (!e->selected) {
            SetLastError(ERROR_NO_DRIVER_SELECTED);
            return FALSE;
        }
        if (!(e->params.Flags & DI_NOFILECOPY))
            ++fakeinf.late_copies;
        if (!bind_node(e, &e->node[e->selected - 1], &restart))
            return FALSE;
        if (restart || fakeinf.device[e->device].bind_waits)
            e->params.Flags |= DI_NEEDREBOOT;
        return TRUE;
    case DIF_REMOVE:
        if (!e->remove_set) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if (take("DIF_REMOVE:device"))
            return FALSE;
        /* As read on XP SP3 and 7 SP1 x86 for a keyboard and a pointer. */
        dev->leaving = dev->vetoes && dev->present;
        dev->exists = dev->leaving;
        if (!dev->leaving || fakeinf.os_major > 5)
            dev->driver_key = 0;
        ++dev->removals;
        if (fakeinf.install_restart || dev->leaving)
            e->params.Flags |= DI_NEEDREBOOT;
        return TRUE;
    default:
        SetLastError(ERROR_DI_DO_DEFAULT);
        return FALSE;
    }
}

static HINF WINAPI f_SetupOpenInfFileA(PCSTR name, PCSTR klass, DWORD style, PUINT line)
{
    unsigned i;
    if (line)
        *line = 0;
    if (take("SetupOpenInfFileA"))
        return INVALID_HANDLE_VALUE;
    if (!name || !(style & INF_STYLE_WIN4)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    for (i = 0; i < INF_DOCS && docs[i].used; ++i)
        ;
    if (i == INF_DOCS) {
        SetLastError(ERROR_NOT_ENOUGH_MEMORY);
        return INVALID_HANDLE_VALUE;
    }
    if (!inf_load(&docs[i], name)) {
        docs[i].used = 0;
        SetLastError(GetFileAttributesA(name) == 0xFFFFFFFFUL ? ERROR_FILE_NOT_FOUND :
                     ERROR_GENERAL_SYNTAX);
        return INVALID_HANDLE_VALUE;
    }
    if (klass) {
        char text[64];
        int l = find_key(&docs[i], "Version", "Class");
        if (l < 0 || !field(&docs[i], (unsigned)l, 1, text, sizeof(text)) || !same(text, klass)) {
            docs[i].used = 0;
            SetLastError(ERROR_CLASS_MISMATCH);
            return INVALID_HANDLE_VALUE;
        }
    }
    ++fakeinf.open_infs;
    return (HINF)(DWORD)(0x200 + i);
}

static VOID WINAPI f_SetupCloseInfFile(HINF h)
{
    struct inf_doc *d = doc_handle(h);
    take("SetupCloseInfFile");
    if (d) {
        d->used = 0;
        --fakeinf.open_infs;
    }
}

static BOOL WINAPI f_SetupFindFirstLineA(HINF h, PCSTR section, PCSTR key, PINFCONTEXT context)
{
    struct inf_doc *d = doc_handle(h);
    int l;
    if (take("SetupFindFirstLineA"))
        return FALSE;
    if (!d || !section || !context) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    l = find_key(d, section, key);
    if (l < 0) {
        SetLastError(ERROR_LINE_NOT_FOUND);
        return FALSE;
    }
    context->Inf = context->CurrentInf = h;
    context->Section = d->line[l].section;
    context->Line = (UINT)l;
    return TRUE;
}

static BOOL WINAPI f_SetupFindNextLine(PINFCONTEXT in, PINFCONTEXT out)
{
    struct inf_doc *d;
    unsigned next;
    if (take("SetupFindNextLine"))
        return FALSE;
    d = in ? doc_handle(in->Inf) : NULL;
    if (!d || !out || in->Line >= d->lines) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    next = d->line[in->Line].next;
    if (next == (unsigned)-1) {
        SetLastError(ERROR_LINE_NOT_FOUND);
        return FALSE;
    }
    *out = *in;
    out->Line = next;
    return TRUE;
}

static BOOL WINAPI f_SetupGetStringFieldA(PINFCONTEXT context, DWORD index, PSTR out, DWORD size,
                                          PDWORD required)
{
    struct inf_doc *d;
    char text[1024];
    if (take("SetupGetStringFieldA"))
        return FALSE;
    d = context ? doc_handle(context->Inf) : NULL;
    if (!d || context->Line >= d->lines || !field(d, context->Line, index, text, sizeof(text))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return copy_out(text, out, size, required);
}

static BOOL WINAPI f_SetupDiGetActualSectionToInstallA(HINF h, PCSTR section, PSTR out, DWORD size,
                                                       PDWORD required, PSTR *extension)
{
    struct inf_doc *d = doc_handle(h);
    char actual[256];
    const char *ext = NULL;
    if (take("SetupDiGetActualSectionToInstallA"))
        return FALSE;
    if (!d || !section || !actual_section(d, section, actual, sizeof(actual), &ext)) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!copy_out(actual, out, size, required))
        return FALSE;
    if (extension)
        *extension = ext && out ? out + (ext - actual) : NULL;
    return TRUE;
}

static BOOL WINAPI f_SetupSetNonInteractiveMode(BOOL state)
{
    BOOL old = fakeinf.quiet;
    take("SetupSetNonInteractiveMode");
    fakeinf.quiet = state;
    return old;
}

/* --- newdev.dll ------------------------------------------------------- */

static BOOL WINAPI f_SetupDiGetSelectedDriverW(HDEVINFO h, PSP_DEVINFO_DATA d, INF_DRIVER_NODE_W *out)
{
    struct element *e;
    if (take("SetupDiGetSelectedDriverW"))
        return FALSE;
    e = element_of(h, d);
    if (!e || !out || out->size != sizeof(*out)) {
        SetLastError(ERROR_INVALID_USER_BUFFER);
        return FALSE;
    }
    if (!e->selected) {
        SetLastError(0xE0000203UL);     /* ERROR_NO_DRIVER_SELECTED */
        return FALSE;
    }
    out->type = e->type;
    out->reserved = e->selected;
    return TRUE;
}

static BOOL WINAPI f_DiInstallDevice(HWND parent, HDEVINFO h, PSP_DEVINFO_DATA d, INF_DRIVER_NODE_W *in,
                                     DWORD flags, PBOOL reboot)
{
    struct element *e;
    struct node *n;
    int restart = 0;
    (void)parent;
    if (reboot)
        *reboot = FALSE;
    if (take("DiInstallDevice"))
        return FALSE;
    e = element_of(h, d);
    if (e && !in && (flags & 4))
        return no_driver(&fakeinf.device[e->device]);
    if (!e || !in || in->size != sizeof(*in) || !in->reserved || in->reserved > e->nodes) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    n = &e->node[in->reserved - 1];
    if (!bind_node(e, n, &restart))
        return FALSE;
    if (reboot)
        *reboot = restart || fakeinf.device[e->device].bind_waits;
    return TRUE;
}

/* --- cfgmgr32.dll ----------------------------------------------------- */

static DWORD WINAPI f_CM_Get_DevNode_Status(PULONG status, PULONG problem, DWORD dev, ULONG flags)
{
    const struct fakeinf_device *d;
    if (take("CM_Get_DevNode_Status"))
        return FI_CR_FAILURE;
    if (!status || !problem || flags)
        return FI_CR_INVALID_POINTER;
    d = devinst(dev);
    if (!d || !d->present)
        return FI_CR_NO_SUCH_DEVNODE;
    if (d->status_fails)
        return FI_CR_FAILURE;
    *status = d->status;
    *problem = d->problem;
    return FI_CR_SUCCESS;
}

/* Phantom devnodes report their parent too; that is the modelled choice. */
static DWORD WINAPI f_CM_Locate_DevNodeA(PDWORD dev, PSTR id, ULONG flags)
{
    unsigned i;
    if (take("CM_Locate_DevNodeA") || flags)
        return 5;
    *dev = 1;
    if (!id)
        return 0;
    for (i = 0; i < fakeinf.devices; ++i)
        if (fakeinf.device[i].exists && fakeinf.device[i].present && same(fakeinf.device[i].id, id)) {
            *dev = i + 1;
            return 0;
        }
    return FI_CR_NO_SUCH_DEVNODE;
}

/* Every present device that was removed is found again, without a driver. */
static DWORD WINAPI f_CM_Reenumerate_DevNode(DWORD dev, ULONG flags)
{
    unsigned i;
    (void)flags;
    if (take("CM_Reenumerate_DevNode") || !devinst(dev))
        return 5;
    if (dev != 1) {
        if (fakeinf.enumerated)
            fakeinf.enumerated(dev - 1);
        return 0;
    }
    for (i = 1; i < fakeinf.devices; ++i)
        if (!fakeinf.device[i].exists && fakeinf.device[i].present)
            fakeinf.device[i].exists = 1;
    return 0;
}

static DWORD WINAPI f_CMP_WaitNoPendingInstallEvents(DWORD milliseconds)
{
    (void)milliseconds;
    return take("CMP_WaitNoPendingInstallEvents") ? WAIT_TIMEOUT : 0;
}

static DWORD WINAPI f_CM_Get_Parent(PDWORD parent, DWORD dev, ULONG flags)
{
    const struct fakeinf_device *d;
    if (take("CM_Get_Parent"))
        return FI_CR_FAILURE;
    if (!parent || flags)
        return FI_CR_INVALID_POINTER;
    d = devinst(dev);
    if (!d || !d->parent)
        return FI_CR_NO_SUCH_DEVNODE;
    *parent = d->parent;
    return FI_CR_SUCCESS;
}

/* A buffer one byte short of the NUL gets the ID without it, as the
 * documented CM_Get_Device_ID behaviour. */
static DWORD WINAPI f_CM_Get_Device_IDA(DWORD dev, PSTR buffer, ULONG length, ULONG flags)
{
    const struct fakeinf_device *d;
    ULONG n;
    if (take("CM_Get_Device_IDA"))
        return FI_CR_FAILURE;
    if (!buffer || flags)
        return FI_CR_INVALID_POINTER;
    d = devinst(dev);
    if (!d)
        return FI_CR_NO_SUCH_DEVNODE;
    n = (ULONG)strlen(d->id);
    if (length < n)
        return FI_CR_BUFFER_SMALL;
    memcpy(buffer, d->id, n);
    if (length > n)
        buffer[n] = 0;
    return FI_CR_SUCCESS;
}

/* --- wintrust.dll ----------------------------------------------------- */

/* The structure layouts are the public ones of portinf_api.h. */

static const GUID driver_action = {
    0xF750E6C3, 0x38EE, 0x11D1, { 0x85, 0xE5, 0x00, 0xC0, 0x4F, 0xC2, 0x95, 0xEE }
};
static char sha1_oid[] = "1.3.14.3.2.26";
static WCHAR member_tag[FAKEINF_HASH], member_file[FAKEINF_NAME];
static BYTE member_digest[20];
static INF_INDIRECT member_indirect;
static INF_CAT_MEMBER member_info;
/* The signer certificate WinVerifyTrust returns when wvt_certificate is set. */
static const char certificate[] = "signer certificate";

static struct fakeinf_catalog *catalog_named(const char *name)
{
    unsigned i;
    for (i = 0; i < FAKEINF_CATALOGS; ++i) {
        struct fakeinf_catalog *c = &fakeinf.catalog[i];
        if (c->exists && (c->registered ? same(c->oem_name, name) : same(c->name, name)))
            return c;
    }
    return NULL;
}

static BOOL WINAPI f_CryptCATAdminAcquireContext(HANDLE *admin, const GUID *subsystem, DWORD flags)
{
    if (take("CryptCATAdminAcquireContext"))
        return FALSE;
    if (!admin || flags || (subsystem && memcmp(subsystem, &driver_action, sizeof(GUID)))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    ++fakeinf.open_admins;
    *admin = (HANDLE)0x300;
    return TRUE;
}

static BOOL WINAPI f_CryptCATAdminReleaseContext(HANDLE admin, DWORD flags)
{
    take("CryptCATAdminReleaseContext");
    if (admin != (HANDLE)0x300 || flags) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    --fakeinf.open_admins;
    return TRUE;
}

static BOOL WINAPI f_CryptCATAdminCalcHashFromFileHandle(HANDLE file, DWORD *length, BYTE *hash,
                                                         DWORD flags)
{
    if (take("CryptCATAdminCalcHashFromFileHandle"))
        return FALSE;
    if (!length || flags) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (!hash || *length < 20) {
        *length = 20;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    if (!sha1_handle(file, hash)) {
        SetLastError(ERROR_READ_FAULT);
        return FALSE;
    }
    *length = 20;
    return TRUE;
}

/* A releasing enumeration: a previous context passed in is released,
 * also when the call fails, as the call's documentation says it frees
 * it. */
static HANDLE WINAPI f_CryptCATAdminEnumCatalogFromHash(HANDLE admin, BYTE *hash, DWORD length,
                                                        DWORD flags, HANDLE *previous)
{
    char tag[FAKEINF_HASH];
    unsigned i = 0, m;
    if (previous && *previous) {
        i = (unsigned)((DWORD)*previous - 0x400) + 1;
        --fakeinf.open_catinfo;
        *previous = NULL;
    }
    if (take("CryptCATAdminEnumCatalogFromHash"))
        return NULL;
    if (admin != (HANDLE)0x300 || !hash || length != 20 || flags) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    hex(hash, tag);
    for (; i < FAKEINF_CATALOGS; ++i) {
        const struct fakeinf_catalog *c = &fakeinf.catalog[i];
        if (!c->exists || !c->registered)
            continue;
        for (m = 0; m < c->members; ++m)
            if (same(c->member[m].tag, tag)) {
                ++fakeinf.open_catinfo;
                return (HANDLE)(DWORD)(0x400 + i);
            }
    }
    SetLastError(ERROR_NOT_FOUND);
    return NULL;
}

static BOOL WINAPI f_CryptCATCatalogInfoFromContext(HANDLE info, INF_CATALOG_INFO *out, DWORD flags)
{
    unsigned i = (unsigned)((DWORD)info - 0x400);
    char path[FAKEINF_PATH];
    if (take("CryptCATCatalogInfoFromContext"))
        return FALSE;
    if (i >= FAKEINF_CATALOGS || !fakeinf.catalog[i].exists || !out || out->size != sizeof(*out) ||
        flags) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    sprintf(path, "%s\\System32\\CatRoot\\%s\\%s", fakeinf.root, FAKEINF_CATROOT,
            fakeinf.catalog[i].oem_name);
    ansi_to_wide(path, out->file, MAX_PATH);
    return TRUE;
}

static BOOL WINAPI f_CryptCATAdminReleaseCatalogContext(HANDLE admin, HANDLE info, DWORD flags)
{
    take("CryptCATAdminReleaseCatalogContext");
    if (admin != (HANDLE)0x300 || !info || flags) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    --fakeinf.open_catinfo;
    return TRUE;
}

static HANDLE WINAPI f_CryptCATOpen(LPWSTR path, DWORD flags, DWORD provider, DWORD version,
                                    DWORD encoding)
{
    char name[FAKEINF_PATH];
    struct fakeinf_catalog *c;
    (void)flags;
    (void)provider;
    (void)version;
    (void)encoding;
    if (take("CryptCATOpen"))
        return INVALID_HANDLE_VALUE;
    wide_to_ansi(path, name, sizeof(name));
    c = catalog_named(base_name(name));
    if (!c) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    ++fakeinf.open_catalogs;
    return (HANDLE)(DWORD)(0x500 + (c - fakeinf.catalog));
}

static INF_CAT_MEMBER *WINAPI f_CryptCATGetMemberInfo(HANDLE catalog, LPWSTR tag)
{
    unsigned i = (unsigned)((DWORD)catalog - 0x500), m, b;
    char text[FAKEINF_HASH + 8];
    const struct fakeinf_catalog *c;
    if (take("CryptCATGetMemberInfo"))
        return NULL;
    if (i >= FAKEINF_CATALOGS || !fakeinf.catalog[i].exists || !tag) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    c = &fakeinf.catalog[i];
    wide_to_ansi(tag, text, sizeof(text));
    for (m = 0; m < c->members; ++m) {
        if (!same(c->member[m].tag, text))
            continue;
        ansi_to_wide(c->member[m].tag, member_tag, FAKEINF_HASH);
        ansi_to_wide(c->member[m].file, member_file, FAKEINF_NAME);
        for (b = 0; b < 20; ++b) {
            unsigned value = 0;
            sscanf(c->member[m].tag + 2 * b, "%2x", &value);
            member_digest[b] = (BYTE)value;
        }
        memset(&member_indirect, 0, sizeof(member_indirect));
        member_indirect.algorithm.oid = sha1_oid;
        member_indirect.digest.size = 20;
        member_indirect.digest.data = member_digest;
        memset(&member_info, 0, sizeof(member_info));
        member_info.size = sizeof(member_info);
        member_info.tag = member_tag;
        member_info.file = member_file;
        member_info.indirect = &member_indirect;
        return &member_info;
    }
    SetLastError(ERROR_NOT_FOUND);
    return NULL;
}

static BOOL WINAPI f_CryptCATClose(HANDLE catalog)
{
    unsigned i = (unsigned)((DWORD)catalog - 0x500);
    take("CryptCATClose");
    if (i >= FAKEINF_CATALOGS) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    --fakeinf.open_catalogs;
    return TRUE;
}

/* A signed catalog under the driver action names its signer in the
 * DRIVER_VER_INFO; with wvt_certificate set it also returns the signer
 * certificate, counted in open_certs until it is freed. */
static void report_signer(const INF_TRUST_DATA *w, const struct fakeinf_catalog *c)
{
    INF_DRIVER_VER_INFO *v = w->policy;
    if (!fakeinf.wvt_driver_action || !v || v->size < FIELD_OFFSET(INF_DRIVER_VER_INFO, signer))
        return;
    ansi_to_wide(c->trust == FAKEINF_WHQL ? FAKEINF_WHQL_SIGNER : c->signer, v->signed_by, MAX_PATH);
    if (v->size < FIELD_OFFSET(INF_DRIVER_VER_INFO, low))
        return;
    v->signer = NULL;
    if (fakeinf.wvt_certificate) {
        v->signer = certificate;
        ++fakeinf.open_certs;
    }
}

/* Rows below Windows 7 accept only the SHA-1 signature of a catalog. */
static LONG WINAPI f_WinVerifyTrust(HWND window, GUID *action, LPVOID data)
{
    INF_TRUST_DATA *w = data;
    const struct fakeinf_catalog *c;
    char path[FAKEINF_PATH], tag[FAKEINF_HASH + 8], actual[FAKEINF_HASH];
    unsigned m;
    (void)window;
    if (take("WinVerifyTrust"))
        return (LONG)(fakeinf.fault_error ? fakeinf.fault_error : FI_E_INVALIDARG);
    ++fakeinf.wvt_calls;
    if (!w || !action || w->size < FIELD_OFFSET(INF_TRUST_DATA, url) || !w->catalog)
        return (LONG)FI_E_INVALIDARG;
    fakeinf.wvt_driver_action = !memcmp(action, &driver_action, sizeof(GUID));
    fakeinf.wvt_ui = w->ui;
    fakeinf.wvt_union = w->choice;
    fakeinf.wvt_revocation = w->revocation;
    fakeinf.wvt_provflags = w->size >= sizeof(INF_TRUST_DATA) ? w->provider_flags : 0;
    if (w->choice != FI_WTD_CHOICE_CATALOG)
        return (LONG)FI_E_INVALIDARG;
    wide_to_ansi(w->catalog->catalog, path, sizeof(path));
    c = catalog_named(base_name(path));
    wide_to_ansi(w->catalog->tag, tag, sizeof(tag));
    if (!c)
        return (LONG)FI_TRUST_E_NOSIGNATURE;
    for (m = 0; m < c->members && !same(c->member[m].tag, tag); ++m)
        ;
    if (m == c->members)
        return (LONG)FI_TRUST_E_NOSIGNATURE;
    wide_to_ansi(w->catalog->member, path, sizeof(path));
    if (!fakeinf_sha1_file(path, actual) || !same(actual, tag))
        return (LONG)FI_TRUST_E_BAD_DIGEST;
    if (c->trust == FAKEINF_UNSIGNED ||
        (!c->sha1_signature && (fakeinf.os_major < 6 || (fakeinf.os_major == 6 && !fakeinf.os_minor))))
        return (LONG)FI_TRUST_E_NOSIGNATURE;
    report_signer(w, c);
    if (fakeinf.wvt_driver_action && c->trust != FAKEINF_WHQL)
        return (LONG)FI_TRUST_E_SUBJECT_NOT_TRUSTED;
    return c->trust == FAKEINF_UNTRUSTED ? (LONG)FI_CERT_E_UNTRUSTEDROOT : 0;
}

/* The certificate is the one report_signer handed out; NULL is allowed,
 * as in crypt32. */
static BOOL WINAPI f_CertFreeCertificateContext(const void *context)
{
    take("CertFreeCertificateContext");
    if (!context)
        return TRUE;
    if (context != certificate || !fakeinf.open_certs) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    --fakeinf.open_certs;
    return TRUE;
}

/* --- advapi32.dll and kernel32.dll readers ---------------------------- */

static const char signing[] = "Software\\Microsoft\\Driver Signing";
static const char policies[] = "Software\\Policies\\Microsoft\\Windows NT\\Driver Signing";

static LONG WINAPI f_RegOpenKeyExA(HKEY root, LPCSTR path, DWORD options, REGSAM access, PHKEY key)
{
    unsigned which;
    fakeinf.reg_access |= (unsigned long)access;
    if (take("RegOpenKeyExA"))
        return (LONG)(fakeinf.fault_error ? fakeinf.fault_error : ERROR_ACCESS_DENIED);
    if (!path || !key || options)
        return ERROR_INVALID_PARAMETER;
    if (root == HKEY_LOCAL_MACHINE && same(path, signing))
        which = 0;
    else if (root == HKEY_CURRENT_USER && same(path, signing))
        which = 1;
    else if (root == HKEY_CURRENT_USER && same(path, policies))
        which = 2;
    else
        return ERROR_FILE_NOT_FOUND;
    ++fakeinf.open_keys;
    *key = (HKEY)(DWORD)(0x3000 + which);
    return ERROR_SUCCESS;
}

static LONG reply(DWORD kind, const void *bytes, DWORD length, LPDWORD type, LPBYTE data, LPDWORD size)
{
    if (type)
        *type = kind;
    if (!size)
        return data ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
    if (!data) {
        *size = length;
        return ERROR_SUCCESS;
    }
    if (*size < length) {
        *size = length;
        return ERROR_MORE_DATA;
    }
    memcpy(data, bytes, length);
    *size = length;
    return ERROR_SUCCESS;
}

static LONG WINAPI f_RegQueryValueExA(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type,
                                      LPBYTE data, LPDWORD size)
{
    DWORD k = (DWORD)key;
    if (take("RegQueryValueExA"))
        return (LONG)(fakeinf.fault_error ? fakeinf.fault_error : ERROR_ACCESS_DENIED);
    if (reserved || !name)
        return ERROR_INVALID_PARAMETER;
    if (k >= 0x3000 && k < 0x3003) {
        long value = k == 0x3000 ? fakeinf.policy_machine :
                     k == 0x3001 ? fakeinf.policy_user : fakeinf.policy_group;
        DWORD dword = (DWORD)value;
        BYTE byte = (BYTE)value;
        if (!same(name, k == 0x3002 ? "BehaviorOnFailedVerify" : "Policy") || value < 0)
            return ERROR_FILE_NOT_FOUND;
        return k == 0x3000 ? reply(REG_BINARY, &byte, 1, type, data, size) :
               reply(REG_DWORD, &dword, 4, type, data, size);
    }
    if (k >= 0x1000 && k < 0x1000 + FAKEINF_DEVICES) {
        const struct fakeinf_device *d = &fakeinf.device[k - 0x1000];
        char base[FAKEINF_NAME];
        const char *text, *mark = NULL, *at;
        /* The section and its decoration are two values. */
        for (at = d->inf_section; *at; ++at)
            if (*at == '.' && (at[1] == 'N' || at[1] == 'n') && (at[2] == 'T' || at[2] == 't'))
                mark = at;
        strcpy(base, d->inf_section);
        if (mark)
            base[mark - d->inf_section] = 0;
        text = same(name, "InfPath") ? d->inf_path :
                           same(name, "InfSection") ? base :
                           same(name, "InfSectionExt") ? (mark ? mark : "") :
                           same(name, "MatchingDeviceId") ? d->matching_id :
                           same(name, "DriverVersion") ? d->driver_version :
                           same(name, "ProviderName") ? d->provider : NULL;
        if (!text || !*text || !d->driver_key)
            return ERROR_FILE_NOT_FOUND;
        return reply(REG_SZ, text, (DWORD)strlen(text) + 1, type, data, size);
    }
    if (k >= 0x2000 && k < 0x2000 + FAKEINF_CLASSES) {
        const struct fakeinf_class *c = &fakeinf.klass[k - 0x2000];
        int upper = same(name, "UpperFilters");
        if ((!upper && !same(name, "LowerFilters")) || !(upper ? c->upper_len : c->lower_len))
            return ERROR_FILE_NOT_FOUND;
        return reply(REG_MULTI_SZ, upper ? c->upper : c->lower,
                     upper ? c->upper_len : c->lower_len, type, data, size);
    }
    return ERROR_INVALID_HANDLE;
}

static LONG WINAPI f_RegCloseKey(HKEY key)
{
    DWORD k = (DWORD)key;
    take("RegCloseKey");
    if ((k >= 0x1000 && k < 0x1000 + FAKEINF_DEVICES) || (k >= 0x1800 && k < 0x1800 + FAKEINF_DEVICES) ||
        (k >= 0x2000 && k < 0x2000 + FAKEINF_CLASSES) ||
        (k >= 0x3000 && k < 0x3003)) {
        --fakeinf.open_keys;
        return ERROR_SUCCESS;
    }
    return ERROR_INVALID_HANDLE;
}

static BOOL WINAPI f_GetVersionExA(LPOSVERSIONINFOA info)
{
    if (take("GetVersionExA"))
        return FALSE;
    if (!info || (info->dwOSVersionInfoSize != sizeof(OSVERSIONINFOA) &&
                  info->dwOSVersionInfoSize != sizeof(OSVERSIONINFOEXA))) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return FALSE;
    }
    info->dwMajorVersion = fakeinf.os_major;
    info->dwMinorVersion = fakeinf.os_minor;
    info->dwBuildNumber = 0;
    info->dwPlatformId = VER_PLATFORM_WIN32_NT;
    info->szCSDVersion[0] = 0;
    if (info->dwOSVersionInfoSize == sizeof(OSVERSIONINFOEXA))
        ((OSVERSIONINFOEXA *)info)->wServicePackMajor = (WORD)fakeinf.service_pack;
    return TRUE;
}

/* --- resolver --------------------------------------------------------- */

struct export {
    const char *dll, *name;
    void *fn;
};
static const struct export exports[] = {
    { "setupapi.dll", "SetupCopyOEMInfA", (void *)f_SetupCopyOEMInfA },
    { "setupapi.dll", "SetupDiGetClassDevsA", (void *)f_SetupDiGetClassDevsA },
    { "setupapi.dll", "SetupDiEnumDeviceInfo", (void *)f_SetupDiEnumDeviceInfo },
    { "setupapi.dll", "SetupDiGetDeviceInstanceIdA", (void *)f_SetupDiGetDeviceInstanceIdA },
    { "setupapi.dll", "SetupDiCreateDeviceInfoList", (void *)f_SetupDiCreateDeviceInfoList },
    { "setupapi.dll", "SetupDiOpenDeviceInfoA", (void *)f_SetupDiOpenDeviceInfoA },
    { "setupapi.dll", "SetupDiDestroyDeviceInfoList", (void *)f_SetupDiDestroyDeviceInfoList },
    { "setupapi.dll", "SetupDiGetDeviceRegistryPropertyA", (void *)f_SetupDiGetDeviceRegistryPropertyA },
    { "setupapi.dll", "SetupDiSetDeviceRegistryPropertyA", (void *)f_SetupDiSetDeviceRegistryPropertyA },
    { "setupapi.dll", "SetupDiOpenDevRegKey", (void *)f_SetupDiOpenDevRegKey },
    { "setupapi.dll", "SetupDiBuildDriverInfoList", (void *)f_SetupDiBuildDriverInfoList },
    { "setupapi.dll", "SetupDiEnumDriverInfoA", (void *)f_SetupDiEnumDriverInfoA },
    { "setupapi.dll", "SetupDiGetDriverInfoDetailA", (void *)f_SetupDiGetDriverInfoDetailA },
    { "setupapi.dll", "SetupDiDestroyDriverInfoList", (void *)f_SetupDiDestroyDriverInfoList },
    { "setupapi.dll", "SetupDiGetDeviceInstallParamsA", (void *)f_SetupDiGetDeviceInstallParamsA },
    { "setupapi.dll", "SetupDiSetDeviceInstallParamsA", (void *)f_SetupDiSetDeviceInstallParamsA },
    { "setupapi.dll", "SetupDiSetSelectedDriverA", (void *)f_SetupDiSetSelectedDriverA },
    { "setupapi.dll", "SetupDiSetClassInstallParamsA", (void *)f_SetupDiSetClassInstallParamsA },
    { "setupapi.dll", "SetupDiCallClassInstaller", (void *)f_SetupDiCallClassInstaller },
    { "setupapi.dll", "SetupOpenInfFileA", (void *)f_SetupOpenInfFileA },
    { "setupapi.dll", "SetupCloseInfFile", (void *)f_SetupCloseInfFile },
    { "setupapi.dll", "SetupFindFirstLineA", (void *)f_SetupFindFirstLineA },
    { "setupapi.dll", "SetupFindNextLine", (void *)f_SetupFindNextLine },
    { "setupapi.dll", "SetupGetStringFieldA", (void *)f_SetupGetStringFieldA },
    { "setupapi.dll", "SetupDiGetActualSectionToInstallA", (void *)f_SetupDiGetActualSectionToInstallA },
    { "setupapi.dll", "SetupSetNonInteractiveMode", (void *)f_SetupSetNonInteractiveMode },
    { "setupapi.dll", "SetupUninstallOEMInfA", (void *)f_SetupUninstallOEMInfA },
    { "cfgmgr32.dll", "CM_Get_DevNode_Status", (void *)f_CM_Get_DevNode_Status },
    { "setupapi.dll", "SetupDiGetDriverInstallParamsA", (void *)f_SetupDiGetDriverInstallParamsA },
    { "setupapi.dll", "CMP_WaitNoPendingInstallEvents", (void *)f_CMP_WaitNoPendingInstallEvents },
    { "cfgmgr32.dll", "CM_Locate_DevNodeA", (void *)f_CM_Locate_DevNodeA },
    { "cfgmgr32.dll", "CM_Reenumerate_DevNode", (void *)f_CM_Reenumerate_DevNode },
    { "cfgmgr32.dll", "CM_Get_Parent", (void *)f_CM_Get_Parent },
    { "cfgmgr32.dll", "CM_Get_Device_IDA", (void *)f_CM_Get_Device_IDA },
    { "wintrust.dll", "WinVerifyTrust", (void *)f_WinVerifyTrust },
    { "wintrust.dll", "CryptCATAdminAcquireContext", (void *)f_CryptCATAdminAcquireContext },
    { "wintrust.dll", "CryptCATAdminCalcHashFromFileHandle",
      (void *)f_CryptCATAdminCalcHashFromFileHandle },
    { "wintrust.dll", "CryptCATAdminEnumCatalogFromHash", (void *)f_CryptCATAdminEnumCatalogFromHash },
    { "wintrust.dll", "CryptCATCatalogInfoFromContext", (void *)f_CryptCATCatalogInfoFromContext },
    { "wintrust.dll", "CryptCATAdminReleaseCatalogContext",
      (void *)f_CryptCATAdminReleaseCatalogContext },
    { "wintrust.dll", "CryptCATAdminReleaseContext", (void *)f_CryptCATAdminReleaseContext },
    { "wintrust.dll", "CryptCATOpen", (void *)f_CryptCATOpen },
    { "wintrust.dll", "CryptCATGetMemberInfo", (void *)f_CryptCATGetMemberInfo },
    { "wintrust.dll", "CryptCATClose", (void *)f_CryptCATClose },
    { "crypt32.dll", "CertFreeCertificateContext", (void *)f_CertFreeCertificateContext },
    { "newdev.dll", "DiInstallDevice", (void *)f_DiInstallDevice },
    { "setupapi.dll", "SetupDiGetSelectedDriverW", (void *)f_SetupDiGetSelectedDriverW },
    { "advapi32.dll", "RegOpenKeyExA", (void *)f_RegOpenKeyExA },
    { "advapi32.dll", "RegQueryValueExA", (void *)f_RegQueryValueExA },
    { "advapi32.dll", "RegCloseKey", (void *)f_RegCloseKey },
    { "kernel32.dll", "GetVersionExA", (void *)f_GetVersionExA }
};

/* Exports absent from the running row resolve to NULL, as GetProcAddress. */
static int exported(const char *name)
{
    unsigned long v = fakeinf.os_major * 100 + fakeinf.os_minor;
    if (!strcmp(name, "SetupUninstallOEMInfA") || !strcmp(name, "SetupSetNonInteractiveMode"))
        return v >= 501;
    if (!strcmp(name, "DiInstallDevice"))
        return v >= 600;
    return 1;
}

void *real_resolve(const char *module, const char *name, enum setup_os min_os)
{
    unsigned i;
    (void)min_os;
    if (fakeinf.resolve) {
        void *fn = fakeinf.resolve(module, name);
        if (fn)
            return fn;
    }
    if (fakeinf.missing && !strcmp(fakeinf.missing, name))
        return NULL;
    for (i = 0; i < sizeof(exports) / sizeof(exports[0]); ++i)
        if (!strcmp(exports[i].name, name)) {
            if (!same(exports[i].dll, module)) {
                printf("fakeinf: %s requested from %s\n", name, module);
                return NULL;
            }
            return exported(name) ? exports[i].fn : NULL;
        }
    printf("fakeinf: no fake for %s!%s\n", module, name);
    return NULL;
}
