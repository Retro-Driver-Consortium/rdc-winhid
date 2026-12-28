/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include <devguid.h>
#include "privacy.h"
#include "setupallow.h"

static int lower(int c)
{
    return c >= 'a' && c <= 'z';
}

static int upper(int c)
{
    return c >= 'A' && c <= 'Z';
}

static int letter(int c)
{
    return lower(c) || upper(c);
}

static int digit(int c)
{
    return c >= '0' && c <= '9';
}

static int fold(int c)
{
    return upper(c) ? c + 'a' - 'A' : c;
}

/* Match a NUL-terminated word against a bounded span. */
static unsigned prefix(const char *p, unsigned n, const char *word)
{
    unsigned i;
    if (!word || !*word) return 0;
    for (i = 0; word[i]; ++i)
        if (i == n || fold(p[i]) != fold(word[i])) return 0;
    return i;
}

static unsigned length(const char *s)
{
    unsigned n = 0;
    while (s[n]) ++n;
    return n;
}

static int suffix(const char *p, unsigned n)
{
    static const char *const endings[] = {
        "hashes", "hash", "hex", "value", "material", "list"
    };
    unsigned i, k;
    if (n && fold(*p) == 's') { ++p; --n; }
    while (n && !letter(*p)) { ++p; --n; }
    if (!n) return 1;
    for (i = 0; i < sizeof(endings) / sizeof(endings[0]); ++i) {
        k = prefix(p, n, endings[i]);
        if (!k) continue;
        if (k < n && fold(p[k]) == 's') ++k;
        while (k < n && !letter(p[k])) ++k;
        if (k == n) return 1;
    }
    return 0;
}

int cf_secret(const char *name)
{
    static const char *const words[] = {
        "key", "password", "passwd", "passphrase", "pwd", "secret", "credential",
        "psk", "token", "license", "ssid", "pincode", "pin", "wpapsk"
    };
    unsigned i, j, k, end, n = length(name), caps = 1;

    if (n == 6 || n == 7) {
        if (prefix(name, n, "hotkey") && (n == 6 || fold(name[6]) == 's')) return 0;
    }
    if (n == 11 || n == 12) {
        if (prefix(name, n, "shortcutkey") &&
            (n == 11 || fold(name[11]) == 's')) return 0;
    }

    for (i = 0; i < n; ++i) {
        if (!i || !letter(name[i - 1]) ||
            (lower(name[i - 1]) && upper(name[i]))) {
            caps = 1;
            for (end = i; end < n && letter(name[end]); ++end) {
                if (end > i && lower(name[end - 1]) && upper(name[end])) break;
                if (!upper(name[end])) caps = 0;
            }
        } else if (!caps) {
            continue;
        }
        for (j = 0; j < sizeof(words) / sizeof(words[0]); ++j) {
            k = prefix(name + i, n - i, words[j]);
            if (k && suffix(name + i + k, n - i - k)) return 1;
        }
        if (prefix(name + i, n - i, "pin") && i + 3 < n && !letter(name[i + 3])) {
            for (k = i + 3; k < n && !letter(name[k]); ++k) {}
            if (prefix(name + k, n - k, "code") && suffix(name + k + 4, n - k - 4))
                return 1;
        }
    }
    return 0;
}

static int known_setting(const char *name, unsigned n)
{
    /* touch-settings.tsv, record 0001 sections 12 and 19.7, and the
       Windows driver options. Match a whole name before querying its data. */
    unsigned i;

    for (i = 0; n && i < sizeof(setup_settings) / sizeof(setup_settings[0]); ++i)
        if (prefix(name, n, setup_settings[i]) == n) return 1;
    return 0;
}

int cf_setting_value_name(struct cf_output *o, const char *name, unsigned n,
                          const struct cf_private_paths *paths)
{
    if (!known_setting(name, n)) return 0;
    cf_private_text(o, name, n, paths);
    cf_text(o, " = ");
    return 1;
}

static int xdigit(int c)
{
    c = fold(c);
    return digit(c) || (c >= 'a' && c <= 'f');
}

static int hex_group(const char *s, unsigned n)
{
    unsigned i;
    for (i = 0; i < n; ++i)
        if (!xdigit(s[i])) return 0;
    return 1;
}

static int boundary(int c)
{
    return !letter(c) && !digit(c) && c != '_' && c != '-';
}

struct text_page {
    UINT id;
    CPINFO info;
};

struct text_cursor {
    unsigned next;
    int boundary;
};

enum { PRIVATE_USER, PRIVATE_COMPUTER, PRIVATE_DOMAIN, PRIVATE_NAMES };
struct private_names {
    const char *name[PRIVATE_NAMES];
    unsigned ansi_len[PRIVATE_NAMES], oem_len[PRIVATE_NAMES];
    struct text_page ansi, oem;
};

static unsigned char_width(const struct text_page *page, const char *s, unsigned n)
{
    unsigned c = (unsigned char)*s, i, width;

    if (c < 128 || n < 2) return 1;
    if (page->id == CP_UTF8) {
        width = c >= 0xf0 && c <= 0xf4 ? 4 :
                c >= 0xe0 && c <= 0xef ? 3 : c >= 0xc2 && c <= 0xdf ? 2 : 1;
        if (width > n) return 1;
        for (i = 1; i < width && ((unsigned char)s[i] & 0xc0) == 0x80; ++i) {}
        return i == width ? width : 1;
    }
    for (i = 0; i < sizeof(page->info.LeadByte) && page->info.LeadByte[i]; i += 2)
        if (c >= page->info.LeadByte[i] && c <= page->info.LeadByte[i + 1]) return 2;
    return 1;
}

/* An identity read from the client fits in 255 ANSI bytes. */
static unsigned convert_name(UINT from, UINT to, const char *s, unsigned n,
                             char *out, unsigned capacity)
{
    WCHAR wide[256];
    int count = MultiByteToWideChar(from, 0, s, n, wide, sizeof(wide) / sizeof(wide[0]));
    if (!count) return 0;
    return WideCharToMultiByte(to, 0, wide, count, out, capacity, NULL, NULL);
}

static int compare_ansi(DWORD flags, const char *a, unsigned na,
                        const char *b, unsigned nb)
{
#ifdef CAL_NT31
    WCHAR wa[MAX_PATH], wb[MAX_PATH];
    int len_a = MultiByteToWideChar(CP_ACP, 0, a, na, wa, MAX_PATH);
    int len_b = MultiByteToWideChar(CP_ACP, 0, b, nb, wb, MAX_PATH);
    if (!len_a || !len_b) return 0;
    return CompareStringW(LOCALE_SYSTEM_DEFAULT, flags, wa, len_a, wb, len_b);
#else
    return CompareStringA(LOCALE_SYSTEM_DEFAULT, flags, a, na, b, nb);
#endif
}

static int name_boundary(const struct text_page *page, const char *s, unsigned width)
{
    char ansi[4];
    WORD type[4] = { 0 };
    unsigned i;

    if (width == 1 && (unsigned char)*s < 128) return boundary(*s);
    if (page->id != GetACP()) {
        width = convert_name(page->id, CP_ACP, s, width, ansi, sizeof(ansi));
        if (!width) return 0;
        s = ansi;
        if (width == 1 && (unsigned char)*s < 128) return *s != '?' && boundary(*s);
    }
#ifdef CAL_NT31
    {
        WCHAR wide[4];
        int count = MultiByteToWideChar(CP_ACP, 0, s, width, wide, 4);
        if (!count || !GetStringTypeW(CT_CTYPE1, wide, count, type)) return 0;
        width = (unsigned)count;
    }
#else
    if (!GetStringTypeExA(LOCALE_SYSTEM_DEFAULT, CT_CTYPE1, s, width, type)) return 0;
#endif
    for (i = 0; i < width; ++i)
        if (type[i] & (C1_ALPHA | C1_DIGIT)) return 0;
    return 1;
}

static void advance_cursor(struct text_cursor *cursor, const struct text_page *page,
                           const char *s, unsigned n, unsigned at)
{
    unsigned width;

    while (cursor->next < at) {
        width = char_width(page, s + cursor->next, n - cursor->next);
        cursor->boundary = name_boundary(page, s + cursor->next, width);
        cursor->next += width;
    }
}

static unsigned name_match(const struct private_names *names, int oem,
                           const char *s, unsigned n, unsigned *which)
{
    const struct text_page *page = oem ? &names->oem : &names->ansi;
    const unsigned *lengths = oem ? names->oem_len : names->ansi_len;
    char ansi[256];
    const char *text;
    unsigned i, k, end, count;

    for (i = 0; i < PRIVATE_NAMES; ++i) {
        k = lengths[i];
        if (!k || k > n) continue;
        for (end = 0; end < k; end += char_width(page, s + end, n - end)) {}
        if (end != k || (k < n && !name_boundary(page, s + k, char_width(page, s + k, n - k))))
            continue;
        text = s;
        count = k;
        if (oem) {
            count = convert_name(page->id, CP_ACP, s, k, ansi, sizeof(ansi));
            if (!count) continue;
            text = ansi;
        }
        if (compare_ansi(NORM_IGNORECASE, text, count, names->name[i], names->ansi_len[i]) == CSTR_EQUAL) {
            *which = i;
            return k;
        }
    }
    return 0;
}

static int mac_start(const char *s, unsigned at)
{
    unsigned end;

    if (!at) return 1;
    if (s[at - 1] != ':' && s[at - 1] != '.') return boundary(s[at - 1]);
    /* A colon or period can follow a label or join another hex group. */
    end = --at;
    while (at && xdigit(s[at - 1])) --at;
    return at == end || (at && !boundary(s[at - 1]));
}

static int mac_end(const char *s, unsigned n, unsigned end)
{
    if (end == n) return 1;
    if (s[end] != ':' && s[end] != '.') return boundary(s[end]);
    return end + 1 == n || boundary(s[end + 1]);
}

static unsigned ipv6(const char *s, unsigned n)
{
    unsigned end, colons = 0, dots = 0;
    int compressed = 0;

    for (end = 0; end < n; ++end) {
        if (s[end] == ':') {
            if (end && s[end - 1] == ':') compressed = 1;
            ++colons;
        } else if (s[end] == '.') ++dots;
        else if (!xdigit(s[end])) break;
    }
    if (!compressed && colons < 7 && (colons < 6 || dots < 3)) return 0;
    if (end < n && s[end] == '%') {
        ++end;
        while (end < n && (letter(s[end]) || digit(s[end]) ||
               s[end] == '-' || s[end] == '_' || s[end] == '.')) ++end;
    }
    while (s[end - 1] == '.') --end;
    return end;
}

static int guid_text(const char *s, unsigned n)
{
    return n >= 36 && s[8] == '-' && s[13] == '-' && s[18] == '-' &&
           s[23] == '-' && hex_group(s, 8) && hex_group(s + 9, 4) &&
           hex_group(s + 14, 4) && hex_group(s + 19, 4) && hex_group(s + 24, 12);
}

static unsigned address(const char *s, unsigned n, unsigned at)
{
    unsigned i, end;
    int sep;
    int token_start = !at || boundary(s[at - 1]);
    int mac_at_start = mac_start(s, at);

    s += at;
    n -= at;
    /* An IPv6 token can begin with six colon-separated MAC octets. */
    if (token_start && (end = ipv6(s, n)) != 0) return end;
    if (mac_at_start && n >= 17 && (s[2] == ':' || s[2] == '-')) {
        sep = s[2];
        for (i = 0; i < 8 && n >= 3 * i + 2; ++i) {
            if ((i && s[3 * i - 1] != sep) || !hex_group(s + 3 * i, 2)) break;
        }
        if (i >= 6 && mac_end(s, n, 3 * i - 1)) return 3 * i - 1;
    }
    if (mac_at_start && n >= 14 && s[4] == '.' && s[9] == '.' &&
        hex_group(s, 4) && hex_group(s + 5, 4) && hex_group(s + 10, 4) &&
        mac_end(s, n, 14)) return 14;
    if (guid_text(s, n)) return 36;
    return 0;
}

static int slash(int c)
{
    return c == '\\' || c == '/';
}

static unsigned ipv4(const char *s, unsigned n)
{
    unsigned at = 0, part, start, number;

    for (part = 0; part < 4; ++part) {
        if (part && (at == n || s[at++] != '.')) return 0;
        start = at;
        number = 0;
        while (at < n && digit(s[at])) {
            if (at - start == 3) return 0;
            number = number * 10 + (unsigned)(s[at++] - '0');
        }
        if (at == start || number > 255) return 0;
    }
    if (at < n && (!boundary(s[at]) ||
        (s[at] == '.' && at + 1 < n && (xdigit(s[at + 1]) || s[at + 1] == '.'))))
        return 0;
    return at;
}

static unsigned account_sid(const char *s, unsigned n)
{
    unsigned end, at;

    end = prefix(s, n, "S-1-5-21-");
    if (!end) end = prefix(s, n, "S-1-12-1-");
    if (!end || end == n || !digit(s[end])) return 0;
    do {
        for (at = end; at < n && digit(s[at]); ++at) {}
        end = at + 1;
    } while (end < n && s[at] == '-' && digit(s[end]));
    return at;
}

static int version_label(const char *s, unsigned at)
{
    unsigned start, end = at;

    while (end && (s[end - 1] == ' ' || s[end - 1] == '\t')) --end;
    if (end && (s[end - 1] == ':' || s[end - 1] == '=')) --end;
    while (end && (s[end - 1] == ' ' || s[end - 1] == '\t')) --end;
    for (start = end; start && letter(s[start - 1]); --start) {}
    if (start && !boundary(s[start - 1])) return 0;
    return (end - start == 1 && fold(s[start]) == 'v') ||
           (end - start == 7 && prefix(s + start, 7, "version"));
}

static const char *system_tail(const char *path, const struct text_page *page)
{
    const char *tail = path;
    unsigned at, n = length(path);
    for (at = 0; at < n; at += char_width(page, path + at, n - at))
        if (slash(path[at])) tail = path + at + 1;
    return tail;
}

static int alnum(int c)
{
    return letter(c) || digit(c);
}

static unsigned compact_prefix(const char *s, unsigned n, const char *name)
{
    unsigned i = 0;
    for (; *name; ++name) {
        while (i < n && !alnum(s[i])) ++i;
        if (i == n || fold(s[i]) != fold(*name)) return 0;
        ++i;
    }
    return i;
}

static int compact_is(const char *s, unsigned n, const char *name)
{
    unsigned i = compact_prefix(s, n, name);
    if (!i) return 0;
    while (i < n && !alnum(s[i])) ++i;
    return i == n;
}

static int field_word(const char *s, unsigned n, unsigned i)
{
    return !i || i == n || !alnum(s[i - 1]) || !alnum(s[i]) ||
           (upper(s[i]) && (lower(s[i - 1]) ||
            (upper(s[i - 1]) && i + 1 < n && lower(s[i + 1]))));
}

static int compact_mac_value(const char *s, unsigned n)
{
    while (n && (*s == ' ' || *s == '\t')) { ++s; --n; }
    if (n && (*s == '"' || *s == '\'')) { ++s; --n; }
    return n >= 12 && hex_group(s, 12) && mac_end(s, n, 12);
}

enum field_kind { PUBLIC_FIELD, PRIVATE_FIELD };

static unsigned skip_space(const char *s, unsigned n, unsigned at)
{
    while (at < n && (s[at] == ' ' || s[at] == '\t')) ++at;
    return at;
}

static int network_field_label(const char *s, unsigned n)
{
    static const char *const labels[] = {
        "name", "profile", "profilename", "wlanprofile", "wlanprofilename",
        "wirelessprofile", "wirelessprofilename", "alluserprofile",
        "currentuserprofile", "grouppolicyprofile"
    };
    static const char *const wireless_labels[] = {
        "ssid", "bssid", "essid", "wifinetwork", "wirelessnetwork", "wlannetwork",
        "wlanssid", "wifissid", "wirelessssid", "networkssid", "networkname",
        "wirelesslan", "networkprofile", "wifiname", "wlanname", "wirelessname"
    };
    unsigned i = skip_space(s, n, 0), end, j, at, suffix;
    int named, numbered;

    /* Setup prefixes can put a bracketed tag before a bare field label. */
    while (i < n && s[i] == '[') {
        for (end = i + 1; end < n && s[end] != ']'; ++end) {}
        if (end == n) break;
        i = skip_space(s, n, end + 1);
    }
    for (end = 0; end < sizeof(labels) / sizeof(labels[0]); ++end)
        if (compact_is(s + i, n - i, labels[end])) return 1;
    for (j = 0; j < sizeof(wireless_labels) / sizeof(wireless_labels[0]); ++j) {
        at = compact_prefix(s + i, n - i, wireless_labels[j]);
        if (!at) continue;
        at += i;
        named = numbered = 0;
        while (at < n) {
            if (!alnum(s[at])) ++at;
            else if (!numbered && digit(s[at])) {
                do { ++at; } while (at < n && digit(s[at]));
                numbered = 1;
            } else if (!named && (suffix = compact_prefix(s + at, n - at, "name")) != 0) {
                at += suffix;
                named = 1;
            } else break;
        }
        if (at == n) return 1;
    }
    return 0;
}

static int serial_description(const char *s, unsigned n)
{
    /* These descriptions occur before another inventory field. A serial
       number label elsewhere on the same line still needs checking. */
    static const char *const descriptions[] = {
        "serial mouse - Mouse - ", "serial touchscreen - HIDClass - ",
        "serial touch screen - driver", "serial touch screen (RDCHID.VXD) - ",
        "serialfilter - status"
    };
    unsigned i;

    for (i = 0; i < sizeof(descriptions) / sizeof(descriptions[0]); ++i)
        if (prefix(s, n, descriptions[i])) return 1;
    return 0;
}

static int public_serial_field(const char *s, unsigned n)
{
    static const char *const names[] = {
        "BackKeys", "ForwardKeys", "SerialTouch", "serialport", "serialportnumber",
        "serialportspeed", "serialportbaud", "serialportbaudrate", "serialbaud",
        "serialbaudrate", "serialportdatabits", "serialportstopbits", "serialportparity",
        "serialportflowcontrol", "serialportmode", "serialportirq", "serialportaddress",
        "serialportsettings", "seriallog"
    };
    unsigned i;

    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (compact_is(s, n, names[i])) return 1;
    return 0;
}

static enum field_kind field_name(const char *s, unsigned n, int assignment, int compact_mac)
{
    static const char *const private_parts[] = {
        "uuid", "machineguid", "systemguid", "computerguid", "biosguid",
        "hardwareguid", "guidofthemachine", "productid", "productkey", "license",
        "licence", "asset", "servicetag", "computername", "username", "domainname",
        "logondomain", "primarydomain", "userdomain", "userdnsdomain", "dnsdomain", "workgroupname",
        "wirelessnetwork", "networkname", "machineid", "hostname", "accountname",
        "registeredowner"
    };
    static const char *const private_ends[] = {
        "serialnumber", "biosserial", "serialnumberstring", "assettag", "domain",
        "logondomainname", "primarydomainname", "dnsdomainname", "workgroup",
        "macaddress", "ipaddress", "licencekey", "user", "computer", "physicaladdress",
        "ipv4address", "ipv6address", "dnssuffix", "dnssuffixsearchlist",
        "fqdn", "fullyqualifieddomainname", "host", "hostname", "hostnamestring",
        "server", "servers", "gateway", "gateways", "gatewayaddress", "gatewaylist",
        "router", "routeraddress", "dhcpserver", "dhcpserveraddress",
        "dnsserver", "dnsservers", "dnsserveraddress", "dnsserverlist", "nameserver",
        "dhcpnameserver", "winsserver", "winsservers", "winsserveraddress",
        "domaincontroller", "logonserver", "accesspoint", "accesspointname",
        "phonenumber", "mail", "mailserver", "mailaddress", "email", "emailaddress",
        "smtp", "pop3", "imap", "ntp", "timeserver",
        "url", "autoconfigurl", "autoconfigurationurl", "autoproxyurl", "pacurl",
        "website", "homepage", "account", "useraccount", "organization", "organisation",
        "registeredto", "machinename", "netbiosname", "computerid", "networkaddress"
    };
    static const char *const address_names[] = {
        "physicaladdress", "nodeaddress", "networkaddress"
    };
    char key[128];
    unsigned i, j, k, start = n >= sizeof(key) ? n - sizeof(key) + 1 : 0;
    int word;

    /* Known settings and the serial log notice are safe as whole labels. */
    if (public_serial_field(s, n)) return PUBLIC_FIELD;
    for (i = start; i < n; ++i) key[i - start] = s[i];
    key[n - start] = 0;
    if (cf_secret(key) || compact_is(s, n, "owner")) return PRIVATE_FIELD;

    if (assignment && (compact_is(s, n, "guid") || network_field_label(s, n)))
        return PRIVATE_FIELD;
    if (compact_mac && (compact_is(s, n, "physical") || compact_is(s, n, "node") ||
                       compact_is(s, n, "network"))) return PRIVATE_FIELD;
    for (i = 0; i < n; ++i) {
        if (!alnum(s[i])) continue;
        word = field_word(s, n, i);
        /* Windows combines Proxy with suffixes such as Server and Override. */
        if (word && compact_prefix(s + i, n - i, "proxy")) return PRIVATE_FIELD;
        if ((assignment ? compact_prefix(s + i, n - i, "serial") != 0 :
             word && compact_is(s + i, n - i, "serial")) &&
            (!word || !serial_description(s + i, n - i)))
            return PRIVATE_FIELD;
        /* Log prose also uses " is ". Keep the older suffix rule there. */
        for (j = 0; j < sizeof(private_parts) / sizeof(private_parts[0]); ++j) {
            if (assignment ? compact_prefix(s + i, n - i, private_parts[j]) != 0 :
                             word && compact_is(s + i, n - i, private_parts[j]))
                return PRIVATE_FIELD;
        }
        if (!word) continue;
        if (assignment) {
            k = compact_prefix(s + i, n - i, "macaddress");
            if (!k) k = compact_prefix(s + i, n - i, "mac");
            if (k && field_word(s, n, i + k)) return PRIVATE_FIELD;
            if (compact_mac) {
                for (j = 0; j < sizeof(address_names) / sizeof(address_names[0]); ++j) {
                    k = compact_prefix(s + i, n - i, address_names[j]);
                    if (k && field_word(s, n, i + k)) return PRIVATE_FIELD;
                }
            }
        }
        for (j = 0; j < sizeof(private_ends) / sizeof(private_ends[0]); ++j)
            if (compact_is(s + i, n - i, private_ends[j])) return PRIVATE_FIELD;
    }
    return PUBLIC_FIELD;
}

static unsigned public_numbered_key(const char *s, unsigned n, int quote);

static int setup_key_field(const char *label, unsigned n, const char *value, unsigned size)
{
    unsigned end;
    int quote = 0;

    if (!compact_is(label, n, "driverkey") && !compact_is(label, n, "classkey"))
        return 0;
    while (size && (*value == ' ' || *value == '\t')) { ++value; --size; }
    while (size && (value[size - 1] == ' ' || value[size - 1] == '\t')) --size;
    if (size && (*value == '"' || *value == '\'')) {
        quote = *value++;
        --size;
    }
    end = size ? public_numbered_key(value, size, quote) : 0;
    return end && end + (quote != 0) == size;
}

static enum field_kind private_field(const char *s, unsigned n)
{
    unsigned end, first = 0;
    int assignment;
    enum field_kind kind;

    for (end = 0; end < n; ++end) {
        assignment = s[end] == '=' || s[end] == ':';
        if (!assignment && !prefix(s + end, n - end, " is ")) continue;
        kind = field_name(s + first, end - first, assignment,
                          assignment && compact_mac_value(s + end + 1, n - end - 1));
        if (kind != PUBLIC_FIELD &&
            !(assignment && setup_key_field(s + first, end - first, s + end + 1, n - end - 1)))
            return kind;
        if (assignment) first = end + 1;
    }
    return PUBLIC_FIELD;
}

static int email_local(int c)
{
    return alnum(c) || (unsigned char)c >= 128 || c == '.' ||
           c == '!' || c == '#' || c == '$' || c == '%' || c == '&' ||
           c == '\'' || c == '*' || c == '+' || c == '-' || c == '/' ||
           c == '=' || c == '?' || c == '^' || c == '_' || c == '`' ||
           c == '{' || c == '|' || c == '}' || c == '~';
}

static int email_label(int c)
{
    return alnum(c) || (unsigned char)c >= 128;
}

static unsigned email_address(const char *s, unsigned n, const struct text_page *page)
{
    unsigned i = 0, begin;

    if (n && s[0] == '"') {
        for (i = 1; i < n && s[i] != '"'; i += char_width(page, s + i, n - i)) {
            if (s[i] == '\\' && i + 1 < n) ++i;
        }
        if (i == n) return 0;
        ++i;
    } else {
        while (i < n && email_local(s[i])) i += char_width(page, s + i, n - i);
    }
    if (!i || i == n || s[i] != '@') return 0;
    ++i;
    if (i == n) return 0;
    if (s[i] == '[') {
        /* Withhold the recipient and the whole literal, including an IPv6 tag. */
        begin = ++i;
        while (i < n && s[i] >= '!' && s[i] <= '~' &&
               s[i] != '[' && s[i] != ']' && s[i] != '\\') ++i;
        return i > begin && i < n && s[i] == ']' ? i + 1 : 0;
    }
    if (!email_label(s[i])) return 0;
    for (;;) {
        do {
            i += char_width(page, s + i, n - i);
        } while (i < n && (email_label(s[i]) || s[i] == '-'));
        /* A sentence-ending period is outside the address. */
        if (n - i < 2 || s[i] != '.' || !email_label(s[i + 1])) break;
        ++i;
    }
    return i;
}

static unsigned bracket_address(const char *s, unsigned n)
{
    unsigned end;

    if (n < 3 || *s != '[') return 0;
    end = ipv4(s + 1, n - 1);
    if (!end) end = ipv6(s + 1, n - 1);
    return end && end + 1 < n && s[end + 1] == ']' ? end + 2 : 0;
}

static unsigned network_name(const char *s, unsigned n, unsigned *first,
                             const struct text_page *page)
{
    static const char *const phrases[] = { "Pinging", "Reply from", "Tracing route to" };
    unsigned i, end, begin = 0, after;
    int c, quote = 0, target;

    for (i = 0; i < sizeof(phrases) / sizeof(phrases[0]); ++i) {
        end = prefix(s, n, phrases[i]);
        if (end && (begin = skip_space(s, n, end)) > end) break;
        begin = 0;
    }
    if (begin == n) return 0;
    target = begin != 0;
    if (s[begin] == '"' || s[begin] == '\'') quote = s[begin++];
    end = begin + (target ? ipv6(s + begin, n - begin) : 0);
    if (end == begin) {
        for (; end < n; end += char_width(page, s + end, n - end)) {
            c = (unsigned char)s[end];
            if (!alnum(c) && c != '-' && c != '_' && c != '.' && c < 128) break;
        }
    }
    if (end == begin || (quote && (end == n || s[end] != quote))) return 0;
    after = skip_space(s, n, end + (quote != 0));
    if (!target) {
        i = bracket_address(s + after, n - after);
        if (!i || (after + i < n && slash(s[after + i]))) return 0;
    }
    *first = begin;
    return end;
}

static unsigned match_token(const char *s, unsigned n, const char *word)
{
    unsigned k = prefix(s, n, word);
    return k && (k == n || boundary(s[k])) ? k : 0;
}

static int path_delimiter(int c)
{
    /* A colon can introduce a private stream name. */
    return (unsigned char)c < 32 || c == '"' || c == '<' || c == '>' ||
           c == '|' || c == '?' || c == '*';
}

static int log_punctuation(int c)
{
    return c == ',' || c == ';' || c == ']' || c == ')' || c == '}';
}

static int path_end(int c)
{
    return c == ' ' || c == '\'' || path_delimiter(c) || log_punctuation(c);
}

static unsigned variable(const char *s, unsigned n)
{
    unsigned i;
    if (n < 3 || s[0] != '%' || (!letter(s[1]) && s[1] != '_')) return 0;
    for (i = 2; i < n; ++i) {
        if (s[i] == '%') return i + 1;
        if (!letter(s[i]) && !digit(s[i]) && s[i] != '_' &&
            s[i] != '(' && s[i] != ')') break;
    }
    return 0;
}

static int drive_start(const char *s, unsigned n)
{
    return n >= 2 && letter(s[0]) && s[1] == ':' && (n == 2 || s[2] != ':');
}

static int path_start(const char *s, unsigned n, unsigned at)
{
    if (s[at] == '"') return 1;
    if (at && !path_end(s[at - 1]) && s[at - 1] != '=' &&
        s[at - 1] != '(' && s[at - 1] != '[') return 0;
    return drive_start(s + at, n - at) || variable(s + at, n - at);
}

static unsigned tail_marker(const char *s, unsigned n, unsigned at,
                            const struct text_page *page)
{
    while (at < n && !slash(s[at]) && !path_start(s, n, at))
        at += char_width(page, s + at, n - at);
    return at;
}

static int unquoted_tail_end(const char *s, unsigned n, unsigned end,
                             const struct text_page *page)
{
    unsigned at;

    if (end == n || path_delimiter(s[end])) return 1;
    /* Punctuation such as a closing bracket is legal in a filename. */
    if (s[end] != ' ') return 0;
    at = tail_marker(s, n, end + 1, page);
    return at == n || !slash(s[at]);
}

static int closing_quote(const char *s, unsigned n, unsigned at, int quote)
{
    return s[at] == quote && (quote == '"' || at + 1 == n || path_end(s[at + 1]));
}

static int public_connection_target(const char *s, unsigned n)
{
    static const char *const words[] = {
        "the", "a", "an", "this", "that", "your", "its", "no",
        "device", "driver", "controller", "touch", "pad", "mouse", "bus", "port",
        "service", "registry", "Windows", "network", "internet", "hardware",
        "software", "keyboard", "dependencies", "two",
        "RDCHID", "RDCPS2", "RDCSMB", "RDCHIDI", "RDCHIDC", "RDCTOUCH", "RDCTSER",
        "PLATPS2", "PLATSMB", "PLATHIDI", "PLATPS2.SYS", "PLATSMB.SYS", "PLATHIDI.SYS",
        "RDCHCF32.EXE", "RDCMOU.DRV", "RDCWHL.EXE", "RDCMOU.INF", "RDCSMBD.INF"
    };
    unsigned i;

    if (!n) return 0;
    /* Do not exempt a public word that is only part of a private target. */
    for (i = 0; i < sizeof(words) / sizeof(words[0]); ++i)
        if (prefix(s, n, words[i]) == n) return 1;
    for (i = RDCH_DRV_DOS; i <= RDCH_DRV_TSER; ++i)
        if (prefix(s, n, cf_driver(i)) == n) return 1;
    return 0;
}

static unsigned connection_target(const char *s, unsigned n, unsigned *first,
                                  const struct text_page *page)
{
    static const char *const phrases[] = {
        "connecting to", "connected to", "connection to", "contacting", "server",
        "resolving", "resolved", "resolve", "lookup of", "looked up",
        "name resolution for", "ping", "downloading from", "logging on to", "joining"
    };
    unsigned i, end, begin, last, width, chars = 0;
    int c, quote, letters = 0, dot = 0, dotted = 0;

    for (i = 0; i < sizeof(phrases) / sizeof(phrases[0]); ++i) {
        end = prefix(s, n, phrases[i]);
        if (end && (begin = skip_space(s, n, end)) > end && begin < n) {
            *first = begin;
            quote = s[begin];
            if (quote == '"' || quote == '\'') {
                *first = ++begin;
                for (end = begin; end < n; end += char_width(page, s + end, n - end)) {
                    if (closing_quote(s, n, end, quote) ||
                        (s[end] == quote && end + 1 < n &&
                         (s[end + 1] == '.' || s[end + 1] == '!' || s[end + 1] == ':'))) break;
                }
                return end > begin ? end : 0;
            }
            if (bracket_address(s + begin, n - begin)) {
                *first = ++begin;
                for (end = begin; s[end] != ']'; ++end) {}
                return end;
            }
            /* UNC paths are handled by the path filter, including paths with spaces. */
            for (end = last = begin; end < n; end += width) {
                c = (unsigned char)s[end];
                width = char_width(page, s + end, n - end);
                if (c == '.') {
                    if (last > begin) dot = 1;
                    continue;
                }
                if (letter(c) || c >= 128) letters = 1;
                else if (!digit(c) && c != '-' && c != '_') break;
                if (dot) dotted = 1;
                last = end + width;
                ++chars;
            }
            if (dotted && (letters || ipv4(s + begin, last - begin) == last - begin))
                return public_connection_target(s + begin, last - begin) ? 0 : last;
            end = address(s + begin, n - begin, 0);
            if (end) return begin + end;
            if (dotted || !chars || chars > 63 || (last < n && slash(s[last])) ||
                public_connection_target(s + begin, last - begin)) return 0;
            /* A one-letter host with a port can look like a drive-relative path. */
            if (drive_start(s + begin, n - begin) && last + 1 < n) {
                for (end = last + 1; end < n && digit(s[end]); ++end) {}
                if (end == last + 1 || (end < n && !path_end(s[end]) &&
                    !(s[end] == '.' && (end + 1 == n || path_end(s[end + 1]))))) return 0;
            }
            return last;
        }
    }
    return 0;
}

static unsigned redacted_path_end(const char *s, unsigned n, unsigned at, int quote,
                                  const struct text_page *page)
{
    unsigned i, end = at, width;
    for (i = at; i < n; i += width) {
        if (quote ? closing_quote(s, n, i, quote) : path_start(s, n, i)) break;
        width = char_width(page, s + i, n - i);
        if (s[i] != ' ' && s[i] != '\t') end = i + width;
    }
    return !quote && i < n ? end : i;
}

static int acpi_namespace(const char *s, unsigned n, int quote,
                          const struct text_page *page)
{
    static const char *const roots[] = { "_SB", "_PR", "_TZ", "_GPE", "_SI" };
    unsigned i, end;

    /* ACPI root names can look like current-drive paths. Check the full
       namespace spelling before keeping the hardware location. */
    for (i = 0; i < sizeof(roots) / sizeof(roots[0]); ++i) {
        end = prefix(s + 1, n - 1, roots[i]);
        if (end) break;
    }
    if (i == sizeof(roots) / sizeof(roots[0])) return 0;
    ++end;
    if (end < n && s[end] == '_') ++end;
    while (end < n && s[end] == '.') {
        if (n - end < 5 || (!upper(s[end + 1]) && s[end + 1] != '_')) return 0;
        for (i = end + 2; i < end + 5; ++i)
            if (!upper(s[i]) && !digit(s[i]) && s[i] != '_') return 0;
        end += 5;
    }
    if (quote) return end == n || s[end] == quote;
    if (end + 1 < n && s[end] == ':' && s[end + 1] == ' ') ++end;
    return unquoted_tail_end(s, n, end, page);
}

static DWORD guid_hex(const char *s, unsigned n)
{
    DWORD value = 0;

    while (n--) {
        int c = fold(*s++);
        value = (value << 4) + (digit(c) ? c - '0' : c - 'a' + 10);
    }
    return value;
}

static int read_guid(const char *s, GUID *guid)
{
    unsigned i;

    if (s[0] != '{' || s[37] != '}' || !guid_text(s + 1, 36)) return 0;
    guid->Data1 = guid_hex(s + 1, 8);
    guid->Data2 = guid_hex(s + 10, 4);
    guid->Data3 = guid_hex(s + 15, 4);
    for (i = 0; i < 2; ++i) guid->Data4[i] = guid_hex(s + 20 + 2 * i, 2);
    for (; i < 8; ++i) guid->Data4[i] = guid_hex(s + 25 + 2 * (i - 2), 2);
    return 1;
}

static int same_guid(const GUID *a, const GUID *b)
{
    unsigned i;

    if (a->Data1 != b->Data1 || a->Data2 != b->Data2 || a->Data3 != b->Data3) return 0;
    for (i = 0; i < 8; ++i)
        if (a->Data4[i] != b->Data4[i]) return 0;
    return 1;
}

#define SETUP_CLASS(name) { #name, &GUID_DEVCLASS_##name }

static int setup_class(const char *s, unsigned n)
{
    /* System-defined device setup classes from devguid.h and the WDK
       device setup class list. uuid.lib supplies the GUIDs as constants. */
    static const GUID display = { 0x4d36e968, 0xe325, 0x11ce,
        { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
    static const struct {
        const char *name;
        const GUID *guid;
    } classes[] = {
        SETUP_CLASS(1394), SETUP_CLASS(1394DEBUG), SETUP_CLASS(61883),
        SETUP_CLASS(ADAPTER), SETUP_CLASS(APMSUPPORT), SETUP_CLASS(AVC),
        SETUP_CLASS(BATTERY), SETUP_CLASS(BIOMETRIC), SETUP_CLASS(BLUETOOTH),
        SETUP_CLASS(CDROM), SETUP_CLASS(COMPUTER), SETUP_CLASS(DECODER),
        SETUP_CLASS(DISKDRIVE), { "Display", &display }, SETUP_CLASS(DOT4),
        SETUP_CLASS(DOT4PRINT), SETUP_CLASS(ENUM1394), SETUP_CLASS(FDC),
        SETUP_CLASS(FLOPPYDISK), SETUP_CLASS(GPS), SETUP_CLASS(HDC),
        { "HID", NULL }, SETUP_CLASS(HIDCLASS), SETUP_CLASS(IMAGE),
        SETUP_CLASS(INFINIBAND), SETUP_CLASS(INFRARED), SETUP_CLASS(KEYBOARD),
        SETUP_CLASS(LEGACYDRIVER), SETUP_CLASS(MEDIA),
        { "MediumChanger", &GUID_DEVCLASS_MEDIUM_CHANGER },
        SETUP_CLASS(MODEM), SETUP_CLASS(MONITOR), SETUP_CLASS(MOUSE),
        SETUP_CLASS(MTD), SETUP_CLASS(MULTIFUNCTION), SETUP_CLASS(MULTIPORTSERIAL),
        SETUP_CLASS(NET), SETUP_CLASS(NETCLIENT), SETUP_CLASS(NETSERVICE),
        SETUP_CLASS(NETTRANS), SETUP_CLASS(NODRIVER), SETUP_CLASS(PCMCIA),
        SETUP_CLASS(PNPPRINTERS), SETUP_CLASS(PORTS), SETUP_CLASS(PRINTER),
        SETUP_CLASS(PRINTERUPGRADE), SETUP_CLASS(PROCESSOR), SETUP_CLASS(SBP2),
        SETUP_CLASS(SCSIADAPTER), SETUP_CLASS(SECURITYACCELERATOR),
        SETUP_CLASS(SENSOR), SETUP_CLASS(SIDESHOW), SETUP_CLASS(SMARTCARDREADER),
        SETUP_CLASS(SOUND), SETUP_CLASS(SYSTEM), SETUP_CLASS(TAPEDRIVE),
        SETUP_CLASS(UNKNOWN), SETUP_CLASS(USB), SETUP_CLASS(VOLUME),
        SETUP_CLASS(VOLUMESNAPSHOT), SETUP_CLASS(WCEUSBS), SETUP_CLASS(WPD)
    };
    GUID guid;
    unsigned i;

    if (s[0] == '{') {
        if (n != 38 || !read_guid(s, &guid)) return 0;
        for (i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i)
            if (classes[i].guid && same_guid(&guid, classes[i].guid)) return 1;
    } else {
        for (i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i)
            if (prefix(s, n, classes[i].name) == n) return 1;
    }
    return 0;
}

#undef SETUP_CLASS

static unsigned numbered_key_end(const char *s, unsigned n, unsigned root)
{
    unsigned i;

    if (root + 5 > n || s[root] != '\\') return 0;
    for (i = root + 1; i < root + 5; ++i)
        if (!digit(s[i])) return 0;
    return i;
}

int cf_class_guid_reference(const char *s, unsigned n, const GUID *class_guid)
{
    GUID guid;

    /* SetupAPI identifies the installed class even for vendor-defined GUIDs. */
    return n == 43 && numbered_key_end(s, n, 38) &&
           read_guid(s, &guid) && same_guid(&guid, class_guid);
}

static unsigned public_numbered_key(const char *s, unsigned n, int quote)
{
    unsigned root, index, end, next;

    if (*s == '{') root = 38;
    else for (root = 0; root < n && alnum(s[root]); ++root) {}
    if (!root || root + 5 > n || s[root] != '\\') return 0;
    index = root;

    /* The 9x mouse enumerator also uses numbered PS/2 and serial instances. */
    if (prefix(s, root, "Mouse") == root) {
        if (prefix(s + root, n - root, "\\PS2\\")) index += 4;
        else if (prefix(s + root, n - root, "\\Serial\\")) index += 7;
    }
    end = numbered_key_end(s, n, index);
    if (!end) return 0;
    if (end != n) {
        if (quote) {
            if (!closing_quote(s, n, end, quote)) return 0;
        } else if (log_punctuation(s[end])) {
            if (end + 1 < n && s[end + 1] > ' ' && !log_punctuation(s[end + 1])) return 0;
        } else if (s[end] == ' ' || s[end] == '\t') {
            /* A filename can continue after a space. Require a separate
               token or one of the following fields from the inventory. */
            for (next = end; next < n && (s[next] == ' ' || s[next] == '\t'); ++next) {}
            if (next != n && !path_start(s, n, next) &&
                !prefix(s + end, n - end, " - upper filter: ") &&
                !prefix(s + end, n - end, " - status: ") &&
                !prefix(s + end, n - end, " - DevLoader: ") &&
                !prefix(s + end, n - end, " - DevLoader of the PS/2 mouse: ") &&
                !prefix(s + end, n - end, " - status unavailable")) return 0;
        } else {
            return 0;
        }
    }
    return setup_class(s, root) ? end : 0;
}

static unsigned match_folder(const char *s, unsigned n, const char *folder, int quote,
                             const struct text_page *page)
{
    unsigned i, j, width, size;

    if (!folder || !*folder) return 0;
    size = length(folder);
    for (i = 0; i < size; i += width) {
        width = char_width(page, folder + i, size - i);
        if (i == n || width != char_width(page, s + i, n - i)) return 0;
        if (width == 1) {
            if (fold(s[i]) != fold(folder[i]) && !(slash(s[i]) && slash(folder[i]))) return 0;
        } else {
            for (j = 0; j < width; ++j)
                if (s[i + j] != folder[i + j]) return 0;
        }
    }
    if (quote) return i < n && (slash(s[i]) || closing_quote(s, n, i, quote)) ? i : 0;
    return i == n || slash(s[i]) || path_end(s[i]) ? i : 0;
}

static int windows_folder(const char *s, unsigned n)
{
    static const char *const folders[] = {
        "SYSTEM", "SYSTEM32", "DRIVERS", "INF", "OTHER", "IOSUBSYS",
        "VMM32", "SYSBCKUP", "COMMAND", "CONFIG", "REPAIR"
    };
    unsigned i;
    for (i = 0; n && i < sizeof(folders) / sizeof(folders[0]); ++i)
        if (prefix(s, n, folders[i]) == n) return 1;
    return 0;
}

static unsigned file_extension(const char *s, unsigned n)
{
    unsigned i, dot = 0;
    if (n < 3 || n > 12) return 0;
    for (i = 0; i < n; ++i) {
        if (s[i] == '.') {
            if (dot || !i || i + 1 == n) return 0;
            dot = i;
        } else if (!letter(s[i]) && !digit(s[i]) &&
                   s[i] != '_' && s[i] != '-' && s[i] != '~') return 0;
    }
    return dot ? dot + 1 : 0;
}

static int system_file_extension(const char *s, unsigned n)
{
    static const char *const extensions[] = {
        "VXD", "DRV", "EXE", "SYS", "INF", "386", "DLL", "PDR", "MPD",
        "CAT", "PNF", "COM", "INI"
    };
    unsigned i;
    if (n != 3) return 0;
    for (i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i)
        if (prefix(s, n, extensions[i])) return 1;
    return 0;
}

static int client_output_name(const char *s, unsigned n)
{
    static const char *const filenames[] = {
        "RDCHSET.TXT", "REPORT.TXT", "README.TXT", "RDCHID-LOG.TXT", "rdchcf32-report.txt"
    };
    unsigned i, day, hour, minute;

    for (i = 0; i < sizeof(filenames) / sizeof(filenames[0]); ++i)
        if (prefix(s, n, filenames[i]) == n && n) return 1;

    /* Save Snapshot can put a generated set directly beside the program. */
    if ((n != 11 && n != 12) || s[8] != '.' || !letter(s[7]) ||
        !((s[0] >= '1' && s[0] <= '9') || (fold(s[0]) >= 'a' && fold(s[0]) <= 'c')))
        return 0;
    for (i = 1; i <= 6; ++i)
        if (!digit(s[i])) return 0;
    day = (s[1] - '0') * 10 + s[2] - '0';
    hour = (s[3] - '0') * 10 + s[4] - '0';
    minute = (s[5] - '0') * 10 + s[6] - '0';
    if (!day || day > 31 || hour > 23 || minute > 59) return 0;
    if (n == 12) return prefix(s + 9, 3, "SET") || prefix(s + 9, 3, "LCK");
    return (fold(s[9]) == 's' || fold(s[9]) == 'r') && (digit(s[10]) || letter(s[10]));
}

static int known_path_tail(const char *s, unsigned n, int quote, int program,
                           const struct text_page *page)
{
    unsigned first = 0, end, extension;
    for (end = 0; end < n; end += char_width(page, s + end, n - end)) {
        if (quote ? closing_quote(s, n, end, quote) : path_end(s[end])) break;
        if (slash(s[end])) {
            if (program || !windows_folder(s + first, end - first)) return 0;
            first = end + 1;
        }
    }
    if (!quote && !unquoted_tail_end(s, n, end, page)) return 0;
    s += first;
    n = end - first;
    if (program && client_output_name(s, n)) return 1;
    if (!program && windows_folder(s, n)) return 1;
    extension = file_extension(s, n);
    return extension && system_file_extension(s + extension, n - extension) &&
           (!program || prefix(s, n, "RDC") || prefix(s, n, "PLAT"));
}

static int registry_path(const char *s, unsigned root, unsigned n)
{
    static const char *const hives[] = {
        "HKLM", "HKCU", "HKCR", "HKU", "HKCC", "HKEY_LOCAL_MACHINE", "HKEY_CURRENT_USER",
        "HKEY_CLASSES_ROOT", "HKEY_USERS", "HKEY_CURRENT_CONFIG", "HKEY_DYN_DATA", "Enum"
    };
    unsigned i;
    for (i = 0; i < sizeof(hives) / sizeof(hives[0]); ++i)
        if (prefix(s, root, hives[i]) == root) return 1;
    if (root != 6 || !prefix(s, root, "System")) return 0;
    return match_token(s + root + 1, n - root - 1, "CurrentControlSet") ||
           prefix(s + root + 1, n - root - 1, "ControlSet");
}

static unsigned hardware_end(const char *s, unsigned root, unsigned n)
{
    unsigned end = root + 1;
    int storage = root == 7 && prefix(s, root, "USBSTOR");

    while (end < n && (letter(s[end]) || digit(s[end]) || s[end] == '_' ||
           s[end] == '-' || s[end] == '&' || s[end] == '*' || s[end] == '+' ||
           (storage && s[end] == '.'))) ++end;
    return end;
}

static int device_path(const char *s, unsigned root, unsigned n)
{
    static const char *const buses[] = {
        "ACPI", "BIOS", "HID", "HTREE", "IDE", "ISAPNP", "PCMCIA",
        "ROOT", "SCSI", "SERENUM", "USB", "USBSTOR"
    };
    unsigned i, end = hardware_end(s, root, n);

    if (prefix(s, root, "*PNP")) return 1;
    if (end == root + 1 || (end < n && !slash(s[end]) && !path_end(s[end]))) return 0;
    if (root == 3 && prefix(s, root, "PCI"))
        return prefix(s + root + 1, n - root - 1, "VEN_") ||
               prefix(s + root + 1, n - root - 1, "CC_");
    for (i = 0; i < sizeof(buses) / sizeof(buses[0]); ++i)
        if (prefix(s, root, buses[i]) == root) return 1;
    return 0;
}

static int generated_instance(const char *s, unsigned n)
{
    unsigned i, start, parts = 0;

    /* USBSTOR can append &0 to a serial. Require the generated form,
       including at least two ampersand-delimited hex components. */
    for (i = 0; i < n && digit(s[i]); ++i) {}
    if (!i || i > 4) return 0;
    while (i < n && s[i] == '&') {
        start = ++i;
        while (i < n && xdigit(s[i])) ++i;
        if (i == start) return 0;
        ++parts;
    }
    return i == n && parts >= 2;
}

static const char brackets[][2] = { { '(', ')' }, { '[', ']' }, { '{', '}' }, { '<', '>' } };

struct instance_context {
    unsigned depth[sizeof(brackets) / sizeof(brackets[0])];
    int quote;
};

static void track_instance_context(struct instance_context *context, const char *s,
                                   unsigned n, unsigned at, int word_start)
{
    unsigned i;
    int c = s[at];

    if (context->quote) {
        if (closing_quote(s, n, at, context->quote)) context->quote = 0;
    } else if (c == '"' || (c == '\'' && word_start)) {
        context->quote = c;
    } else {
        for (i = 0; i < sizeof(brackets) / sizeof(brackets[0]); ++i) {
            if (c == brackets[i][0]) ++context->depth[i];
            else if (c == brackets[i][1] && context->depth[i]) --context->depth[i];
        }
    }
}

static int instance_end(const char *s, unsigned n, unsigned at,
                        const struct instance_context *context)
{
    unsigned i;
    int c = s[at], next = at + 1 == n ? 0 : (unsigned char)s[at + 1];

    if (slash(c) || c == ' ' || (unsigned char)c < 32) return 1;
    if (c == ',' || c == ';') return next <= ' ';
    if (next > ' ' && !log_punctuation(next) && next != '"' && next != '\'' && next != '>')
        return 0;
    if (context->quote) return c == context->quote;
    for (i = 0; i < sizeof(brackets) / sizeof(brackets[0]); ++i)
        if (c == brackets[i][1] && context->depth[i]) return 1;
    return 0;
}

static unsigned private_instance(const char *s, unsigned n, unsigned *first,
                                 const struct instance_context *context,
                                 const struct text_page *page)
{
    unsigned root, at, end;

    root = prefix(s, n, "USBSTOR");
    if (!root) root = prefix(s, n, "USB");
    if (!root) root = prefix(s, n, "HID");
    if (!root || root == n || s[root] != '\\') return 0;
    at = hardware_end(s, root, n);
    if (at == root + 1 || at == n || s[at] != '\\') return 0;
    ++at;
    for (end = at; end < n && !instance_end(s, n, end, context);
         end += char_width(page, s + end, n - end)) {}
    if (end == at || generated_instance(s + at, end - at)) return 0;
    *first = at;
    return end - at;
}

static int path_lead_in(const char *s, unsigned n)
{
    static const char *const words[] = {
        "copy", "copied", "copying", "file", "from", "install", "installed", "installing",
        "load", "loaded", "loading", "move", "moved", "moving", "open", "opened", "opening",
        "path", "read", "reading", "remove", "removed", "removing", "rename", "renamed",
        "renaming", "save", "saved", "saving", "to", "write", "writing", "wrote"
    };
    unsigned i, end;
    for (end = 0; end < n && letter(s[end]); ++end) {}
    if (!end || end == n || (s[end] != ' ' && s[end] != '\t')) return 0;
    for (i = 0; i < sizeof(words) / sizeof(words[0]); ++i)
        if (prefix(s, end, words[i]) == end) return 1;
    return 0;
}

static unsigned slash_date(const char *s, unsigned n)
{
    unsigned part, start, end = 0, digits[3], value[3];

    for (part = 0; part < 3; ++part) {
        start = end;
        value[part] = 0;
        while (end < n && digit(s[end]) && end - start < 4)
            value[part] = value[part] * 10 + (unsigned)(s[end++] - '0');
        digits[part] = end - start;
        if (!digits[part]) return 0;
        if (part < 2 && (end == n || s[end++] != '/')) return 0;
    }
    if (end < n && !path_end(s[end])) return 0;
    if (digits[0] == 4 && digits[1] <= 2 && digits[2] <= 2 &&
        value[1] >= 1 && value[1] <= 12 && value[2] >= 1 && value[2] <= 31)
        return end;
    if (digits[0] <= 2 && digits[1] <= 2 && (digits[2] == 2 || digits[2] == 4) &&
        value[0] && value[1] && value[0] <= 31 && value[1] <= 31 &&
        (value[0] <= 12 || value[1] <= 12)) return end;
    return 0;
}

static int option_switch(const char *s, unsigned n)
{
    static const char *const switches[] = {
        "/report", "/snapshot", "/quicksave", "/log", "/settings", "/?",
        "/NOPS2", "/NOSMB", "/NOTP", "/NOHIDI", "/NOKBC", "/D", "/COM1", "/S",
        "/NOI2C", "/NORELOC", "/ALL4G"
    };
    unsigned end, i;
    for (i = 0; i < sizeof(switches) / sizeof(switches[0]); ++i) {
        end = prefix(s, n, switches[i]);
        if (end && (end == n || path_end(s[end]))) return 1;
    }
    return 0;
}

static unsigned log_slash_end(const char *s, unsigned n, unsigned word, unsigned at)
{
    static const char *const tokens[] = {
        "PS/2", "I/O", "units/mm", "95/98/ME", "95/98", "PC/AT", "101/102-Key"
    };
    unsigned i, end;

    for (i = 0; i < sizeof(tokens) / sizeof(tokens[0]); ++i) {
        end = prefix(s + word, n - word, tokens[i]);
        if (end && (word + end == n || s[word + end] == ':' || path_end(s[word + end])))
            return word + end;
    }
    end = slash_date(s + word, n - word);
    if (end) return word + end;
    /* platvxd.c prints the two option words as eight and four hex digits. */
    if (word >= 8 && at - word == 8 && n - at >= 5 &&
        prefix(s + word - 8, 8, "options ") &&
        hex_group(s + word, 8) && hex_group(s + at + 1, 4) &&
        (n == at + 5 || path_end(s[at + 5])))
        return at + 5;
    return 0;
}

static int relative_anchor(const char *s, unsigned at)
{
    int prev;
    if (!at) return 1;
    prev = s[at - 1];
    return prev == ' ' || prev == '\t' || prev == '=' || prev == '"' || prev == '\'' ||
           prev == '(' || prev == '[' || (prev == ':' && (at == 1 || !digit(s[at - 2])));
}

static unsigned relative_path(const char *s, unsigned n, unsigned at, int quote,
                              unsigned *next, const struct text_page *page)
{
    unsigned i, width, word = at, first = at, log_end;

    /* Keep the full first component of an unquoted path, including spaces.
       The last word before a slash can also be a device or registry root. */
    if (!relative_anchor(s, at) || slash(s[at]) || s[at] == ' ' || s[at] == '\t')
        return 0;
    while (first && (s[first - 1] == ' ' || s[first - 1] == '\t')) --first;
    if (!quote && (!first || s[first - 1] != '=') &&
        path_lead_in(s + at, n - at)) return 0;

    for (i = at; i < n; i += width) {
        width = char_width(page, s + i, n - i);
        if (width != 1) continue;
        if (slash(s[i])) {
            if (i == word) break;
            if (s[i] == '/' && (log_end = log_slash_end(s, n, word, i)) != 0) {
                *next = log_end;
                return 0;
            }
            *next = i + 1;
            if (s[i] == '\\' && i > word &&
                (registry_path(s + word, i - word, n - word) ||
                 device_path(s + word, i - word, n - word))) return 0;
            return i - at + 1;
        }
        if (s[i] == ' ' || s[i] == '(' || s[i] == '[' || s[i] == '{')
            word = i + 1;
        if (i != at && i == word &&
            (drive_start(s + i, n - i) || variable(s + i, n - i) ||
             (s[i] == '.' && i + 1 < n && (slash(s[i + 1]) ||
              (s[i + 1] == '.' && i + 2 < n && slash(s[i + 2])))))) break;
        if (s[i] == quote || s[i] == ':' || s[i] == '=' || path_delimiter(s[i])) {
            if (!(s[i] == '*' && i == word && prefix(s + i, n - i, "*PNP"))) break;
        }
        if (!quote && s[i] == '\'' && i == word) break;
    }
    *next = i;
    return 0;
}

static unsigned redact_address(struct cf_output *o, const char *s, unsigned n,
                               unsigned start, unsigned first, unsigned end,
                               const struct text_page *page)
{
    int quote = first && (s[first - 1] == '"' || s[first - 1] == '\'') ? s[first - 1] : 0;

    cf_bytes(o, s + start, first - start);
    if (end < n && slash(s[end])) {
        /* Keep spaces in the private path tail after an address-shaped component. */
        cf_text(o, "<path>");
        return redacted_path_end(s, n, end + 1, quote, page);
    }
    cf_text(o, "<address or identifier>");
    return end;
}

static void filter_line(struct cf_output *o, const char *s, unsigned n,
                        const struct cf_private_paths *p, const struct private_names *names,
                        int version)
{
    const char *replacement = NULL, *tail;
    unsigned i = 0, k, program_len, env, root, instance, start = 0, relative_next = 0;
    static const char *const name_marks[] = { "<user>", "<computer>", "<domain>" };
    struct instance_context context = { 0 };
    struct text_cursor ansi = { 0, 1 }, oem = { 0, 1 };
    unsigned which, other, oem_match, host, version_at = n;
    const struct text_page *page = &names->ansi;
    int remove_path, quote, hide_tail;
    enum { NO_FOLDER, PRIVATE_FOLDER, WINDOWS, PROGRAM } folder;
    const char *program = p ? p->program : NULL;

    /* A drive root does not identify files belonging to the program. */
    if (program && letter(program[0]) && program[1] == ':' &&
        slash(program[2]) && !program[3]) program = NULL;

    if (version) {
        version_at = 0;
        while (version_at < n && (s[version_at] == ' ' || s[version_at] == '\t')) ++version_at;
    }

    while (i < n && !o->failed) {
        advance_cursor(&ansi, &names->ansi, s, n, i);
        if (names->oem.id) advance_cursor(&oem, &names->oem, s, n, i);

        if (ansi.next == i && (!i || !email_local(s[i - 1]) || s[i] == '"') &&
            (k = email_address(s + i, n - i, page)) != 0) {
            i = redact_address(o, s, n, start, i, i + k, page);
            start = i;
            continue;
        }

        /* Enum and other registry paths can contain a device instance. */
        if (ansi.next == i && (relative_anchor(s, i) || s[i - 1] == '\\' || s[i - 1] == ':' ||
            s[i - 1] == '{' || s[i - 1] == '<' || log_punctuation(s[i - 1]))) {
            k = private_instance(s + i, n - i, &instance, &context, &names->ansi);
            if (k) {
                cf_bytes(o, s + start, i - start + instance);
                cf_text(o, "<address or identifier>");
                i += instance + k;
                start = i;
                continue;
            }
        }
        k = 0;
        remove_path = hide_tail = 0;
        folder = NO_FOLDER;
        tail = NULL;
        quote = i && (s[i - 1] == '"' || s[i - 1] == '\'') ? s[i - 1] : 0;
        if (ansi.next != i) goto match_names;
        if ((!names->oem.id || oem.next == i) &&
            (relative_anchor(s, i) || (s[i] == '{' && i >= 7 &&
                                      prefix(s + i - 7, 7, "\\Class\\")))) {
            k = public_numbered_key(s + i, n - i, quote);
            if (k) {
                i += k;
                continue;
            }
            if (!quote && (s[i] == '(' || s[i] == '[') && i + 1 < n) {
                int close = s[i] == '(' ? ')' : ']';
                k = public_numbered_key(s + i + 1, n - i - 1, close);
                if (k && i + 1 + k < n) {
                    i += k + 2;
                    continue;
                }
            }
        }
        if (ansi.boundary && (!i || s[i - 1] != '.') &&
            ((k = network_name(s + i, n - i, &host, page)) != 0 ||
             (k = connection_target(s + i, n - i, &host, page)) != 0)) {
            unsigned mail_end = host + email_address(s + i + host, n - i - host, page);
            /* A connection target can end at the at-sign in an address. */
            if (mail_end > k) k = mail_end;
            if (host && s[i + host - 1] == '[' && n - i - k > 1 &&
                s[i + k] == ']' && slash(s[i + k + 1])) {
                --host;
                ++k;
            }
            i = redact_address(o, s, n, start, i + host, i + k, page);
            start = i;
            continue;
        }
        if (!i || boundary(s[i - 1])) {
            env = variable(s + i, n - i);
            root = prefix(s + i, n - i, "\\SystemRoot");
            if (env && prefix(s + i, env, "%SystemRoot%") == env &&
                env < n - i && slash(s[i + env])) {
                k = env;
                replacement = "%SystemRoot%";
                folder = WINDOWS;
            } else if (root && root < n - i && slash(s[i + root])) {
                k = root;
                replacement = "%SystemRoot%";
                folder = WINDOWS;
            } else if (env && prefix(s + i, env, "%USERPROFILE%") == env) {
                k = env;
                replacement = "%USERPROFILE%";
                folder = PRIVATE_FOLDER;
            } else if (p && (k = match_folder(s + i, n - i, p->profile, quote, page)) != 0) {
                replacement = "%USERPROFILE%";
                folder = PRIVATE_FOLDER;
            } else if (p) {
                if ((k = match_folder(s + i, n - i, p->system, quote, page)) != 0) {
                    tail = system_tail(p->system, page);
                    if (!windows_folder(tail, length(tail))) tail = NULL;
                    replacement = tail ? "%SystemRoot%\\" : "%SystemRoot%";
                    folder = tail ? WINDOWS : PRIVATE_FOLDER;
                } else if ((k = match_folder(s + i, n - i, p->windows, quote, page)) != 0) {
                    replacement = "%SystemRoot%";
                    folder = WINDOWS;
                }
                program_len = match_folder(s + i, n - i, program, quote, page);
                if (program_len > k) {
                    replacement = "";
                    k = program_len;
                    tail = NULL;
                    folder = PROGRAM;
                }
            }
            if (folder != NO_FOLDER && k < n - i) {
                if (slash(s[i + k])) {
                    hide_tail = folder == PRIVATE_FOLDER ||
                        !known_path_tail(s + i + k + 1, n - i - k - 1, quote,
                                         folder == PROGRAM, page);
                    if (hide_tail) remove_path = 1;
                    else if (folder == PROGRAM) ++k;
                } else if (!quote && !unquoted_tail_end(s + i, n - i, k, page)) {
                    if (tail) replacement = "%SystemRoot%";
                    tail = NULL;
                    hide_tail = remove_path = 1;
                }
            }
            if (!k && env && env < n - i &&
                (slash(s[i + env]) || (!quote && !unquoted_tail_end(s + i, n - i, env, page)))) {
                k = env;
                remove_path = 1;
                replacement = "<path>";
            }
        }
        if (!k && i + 1 < n && slash(s[i]) && slash(s[i + 1])) {
            remove_path = 1;
            replacement = "<network path>";
        } else if (!k && i + 2 < n && drive_start(s + i, n - i) && slash(s[i + 2])) {
            remove_path = 1;
            replacement = "<path>";
        }
        if (!k && !remove_path && slash(s[i]) && relative_anchor(s, i) &&
            (s[i] == '/' ? !option_switch(s + i, n - i) :
             !(acpi_namespace(s + i, n - i, quote, page) ||
               prefix(s + i, n - i, "\\Registry\\Machine\\") ||
               prefix(s + i, n - i, "\\Registry\\User\\")))) {
            k = 1;
            remove_path = 1;
            replacement = "<path>";
        }
        if (!k && !remove_path && (k = account_sid(s + i, n - i)) != 0)
            replacement = "<address or identifier>";
        if (!k && !remove_path && (!i || !xdigit(s[i - 1])) && (xdigit(s[i]) || s[i] == ':')) {
            k = address(s, n, i);
            if (!k && digit(s[i]) && (!i || s[i - 1] != '.') && i != version_at &&
                !version_label(s, i))
                k = ipv4(s + i, n - i);
            if (k) replacement = "<address or identifier>";
        }
        if (!k && !remove_path && (!i || path_end(s[i - 1]) || s[i - 1] == '=') &&
            drive_start(s + i, n - i) && !prefix(s + i + 2, n - i - 2, " -> ") &&
            !unquoted_tail_end(s + i, n - i, 2, page)) {
            remove_path = 1;
            replacement = "<path>";
        }
        if (!k && !remove_path && i >= relative_next &&
            (k = relative_path(s, n, i, quote, &relative_next, &names->ansi)) != 0) {
            remove_path = 1;
            replacement = "<path>";
        }
match_names:
        if (!k && !remove_path) {
            if (ansi.next == i && ansi.boundary) k = name_match(names, 0, s + i, n - i, &which);
            if (names->oem.id && oem.next == i && oem.boundary) {
                oem_match = name_match(names, 1, s + i, n - i, &other);
                if (oem_match > k) {
                    k = oem_match;
                    which = other;
                }
            }
            if (k) replacement = name_marks[which];
        }
        if (remove_path)
            k = redacted_path_end(s + i, n - i, k ? k : 2, quote, page);
        if (!k && (unsigned char)s[i] < 32 && s[i] != '\t') {
            k = 1;
            replacement = "?";
        }
        if (k) {
            cf_bytes(o, s + start, i - start);
            cf_text(o, replacement);
            if (tail) cf_text(o, tail);
            if (hide_tail) {
                cf_bytes(o, "\\", 1);
                cf_text(o, "<path>");
            }
            i += k;
            start = i;
        } else {
            if (ansi.next == i) track_instance_context(&context, s, n, i, ansi.boundary);
            ++i;
        }
    }
    cf_bytes(o, s + start, i - start);
}

static int public_heading(const char *s, unsigned n)
{
    static const char *const labels[] = {
        "BIOS version", "Class GUID", "Device name", "Driver version", "File",
        "File version", "Hardware profile", "Legacy file", "Link status",
        "Setup summary", "Stage", "Status", "Version"
    };
    unsigned sep, end, i;

    for (sep = 0; sep < n && s[sep] != ':' && s[sep] != '='; ++sep) {}
    if (sep == n) return 0;
    for (end = sep; end && (s[end - 1] == ' ' || s[end - 1] == '\t'); --end) {}
    if (!end) return 0;
    if (known_setting(s, end) || public_serial_field(s, end) ||
        setup_key_field(s, end, s + sep + 1, n - sep - 1))
        return 1;
    for (i = 0; i < sizeof(labels) / sizeof(labels[0]); ++i)
        if (prefix(s, end, labels[i]) == end) return 1;
    return 0;
}

static int leading_continuation(const char *s, unsigned n)
{
    unsigned i, end;
    int dotted = 0;

    if (!n || (s[0] != ' ' && s[0] != '\t')) return 0;
    for (i = 1; i < n; ++i) {
        /* Colons in IPv6 addresses and server ports do not introduce fields. */
        if (boundary(s[i - 1]) && (end = ipv6(s + i, n - i)) != 0) {
            i += end - 1;
            dotted = 0;
        } else if (s[i] == ':') {
            if (!dotted && s[i - 1] != ']') return 0;
            for (end = i + 1; end < n && digit(s[end]); ++end) {}
            if (end == i + 1 || (end < n && s[end] != ' ' && s[end] != '\t' &&
                                s[end] != ',' && s[end] != ';')) return 0;
            i = end - 1;
            dotted = 0;
        } else if (s[i] == '=') return 0;
        else if (s[i] == '.') dotted = !boundary(s[i - 1]);
        else if (boundary(s[i])) dotted = 0;
    }
    return 1;
}

static void init_private_names(struct private_names *names, const struct cf_private_paths *p,
                               int allow_oem)
{
    unsigned i;

    names->ansi.id = GetACP();
    GetCPInfo(names->ansi.id, &names->ansi.info);
    if (allow_oem && GetOEMCP() != names->ansi.id) {
        names->oem.id = GetOEMCP();
        GetCPInfo(names->oem.id, &names->oem.info);
    }
    if (p) {
        names->name[PRIVATE_USER] = p->user;
        names->name[PRIVATE_COMPUTER] = p->computer;
        names->name[PRIVATE_DOMAIN] = p->domain;
        for (i = 0; i < PRIVATE_NAMES; ++i) {
            if (!names->name[i] || !*names->name[i]) continue;
            names->ansi_len[i] = length(names->name[i]);
            if (names->oem.id)
                names->oem_len[i] = convert_name(names->ansi.id, names->oem.id, names->name[i],
                                               names->ansi_len[i], NULL, 0);
        }
    }
}

static void private_text(struct cf_output *o, const char *text, unsigned n,
                         const struct cf_private_paths *p, int version)
{
    struct private_names names = { 0 };
    unsigned i, j, start = 0, indent, private_indent = 0;
    enum field_kind kind = PUBLIC_FIELD;
    int continued;

    init_private_names(&names, p, 0);
    while (start < n && !o->failed) {
        for (i = start; i < n && text[i] != '\r' && text[i] != '\n'; ++i) {}
        /* Compare columns so a tab can indent a value past a space-padded heading. */
        for (j = start, indent = 0; j < i; ++j) {
            if (text[j] == ' ') ++indent;
            else if (text[j] == '\t') indent += 8 - indent % 8;
            else break;
        }
        /* A folded value can contain a delimiter that looks like a label.
           An indented line without one can be a value at any depth. */
        continued = kind == PRIVATE_FIELD &&
                    (j == i || (indent > private_indent &&
                                !public_heading(text + j, i - j)) ||
                     leading_continuation(text + start, i - start));
        if (!continued) {
            kind = private_field(text + start, i - start);
            private_indent = indent;
        }
        /* An empty line does not end the field above it. */
        if (j == i) cf_bytes(o, text + start, i - start);
        else if (kind != PUBLIC_FIELD) cf_text(o, "<private field>");
        else filter_line(o, text + start, i - start, p, &names, version && !start);

        if (i == n) break;
        cf_text(o, "\r\n");
        if (text[i] == '\r' && i + 1 < n && text[i + 1] == '\n') ++i;
        start = i + 1;
    }
}

void cf_private_text(struct cf_output *o, const char *text, unsigned n,
                     const struct cf_private_paths *p)
{
    private_text(o, text, n, p, 0);
}

void cf_private_version_text(struct cf_output *o, const char *text, unsigned n,
                             const struct cf_private_paths *p)
{
    private_text(o, text, n, p, 1);
}

static int setup_equal(const char *s, unsigned n, const char *word)
{
    return n && prefix(s, n, word) == n;
}

static int setup_list(const char *s, unsigned n, const char *const *list, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if (setup_equal(s, n, list[i])) return 1;
    return 0;
}

#define SETUP_LIST(s, n, list) setup_list(s, n, list, sizeof(list) / sizeof((list)[0]))

static int setup_decimal(const char *s, unsigned n, unsigned max)
{
    unsigned i;
    if (!n || n > max) return 0;
    for (i = 0; i < n; ++i)
        if (!digit(s[i])) return 0;
    return 1;
}

static unsigned setup_number(const char *s, unsigned n)
{
    unsigned number = 0;
    while (n--) number = number * 10 + (unsigned)(*s++ - '0');
    return number;
}

static int setup_shape(const char *s, unsigned n, const char *shape)
{
    unsigned i;
    for (i = 0; i < n && shape[i]; ++i) {
        if (shape[i] == '#' ? !digit(s[i]) :
            shape[i] == '?' ? !xdigit(s[i]) :
            shape[i] == '!' ? !letter(s[i]) :
            fold(s[i]) != fold(shape[i])) return 0;
    }
    return i == n && !shape[i];
}

static int setup_version(const char *s, unsigned n, int slot)
{
    unsigned start = 0, end, count = 0;
    int large = 0;
    do {
        for (end = start; end < n && digit(s[end]); ++end) {}
        if (!setup_decimal(s + start, end - start, count ? 5 : 2)) return 0;
        if (setup_number(s + start, end - start) > 255) large = 1;
        ++count;
        if (end == n) return count >= 2 && (count < 4 || large || slot);
        start = end + 1;
    } while (count < 4 && s[end] == '.');
    return 0;
}

static int setup_date(const char *s, unsigned n)
{
    static const unsigned days[] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    unsigned year, month, day, limit;

    if (!setup_shape(s, n, "####-##-##")) return 0;
    year = setup_number(s, 4);
    month = setup_number(s + 5, 2);
    day = setup_number(s + 8, 2);
    if (!year || !month || month > 12 || !day) return 0;
    limit = days[month - 1];
    if (month == 2 && !(year % 4) && (year % 100 || !(year % 400))) ++limit;
    return day <= limit;
}

static unsigned setup_part(const char *s, unsigned n, int separator)
{
    unsigned i;
    for (i = 0; i < n && s[i] != separator; ++i) {}
    return i;
}

static int setup_instance(const char *s, unsigned n)
{
    unsigned start = 0, end, count = 0;

    if (setup_decimal(s, n, 4) || setup_shape(s, n, "BUS_??&DEV_??&FUNC_??"))
        return 1;
    for (;;) {
        end = start + setup_part(s + start, n - start, '&');
        if (count == 1) {
            if (end == start || end - start > 8 || !hex_group(s + start, end - start))
                return 0;
        } else if (!setup_decimal(s + start, end - start, 5)) return 0;
        ++count;
        if (end == n) return count == 3 || count == 4;
        if (count == 4) return 0;
        start = end + 1;
    }
}

static int setup_pnp(const char *s, unsigned n)
{
    return setup_shape(s, n, "PNP????") || setup_shape(s, n, "*PNP????") ||
           setup_shape(s, n, "ACPI????");
}

static int setup_device(const char *s, unsigned n)
{
    unsigned bus = setup_part(s, n, '\\'), id, at, end, seen = 0, next;
    int pci, acpi, usb;

    if (bus == n) return setup_pnp(s, n) || setup_instance(s, n);
    pci = setup_equal(s, bus, "PCI");
    usb = setup_equal(s, bus, "USB") || setup_equal(s, bus, "HID");
    acpi = setup_equal(s, bus, "ACPI");
    if (!pci && !usb && !acpi && !setup_equal(s, bus, "ROOT") &&
        !setup_equal(s, bus, "BIOS") && !setup_equal(s, bus, "ISAPNP")) return 0;
    s += bus + 1;
    n -= bus + 1;
    id = setup_part(s, n, '\\');
    if (id < n && !setup_instance(s + id + 1, n - id - 1)) return 0;
    if (!pci && !usb) {
        return setup_pnp(s, id) || (acpi &&
            (setup_shape(s, id, "!!!????") || setup_shape(s, id, "!!!!????")));
    }
    if (pci && (setup_shape(s, id, "CC_????") || setup_shape(s, id, "CC_??????"))) return 1;
    end = setup_part(s, id, '&');
    if (!setup_shape(s, end, pci ? "VEN_????" : "VID_????") || end == id) return 0;
    at = end + 1;
    end = at + setup_part(s + at, id - at, '&');
    if (!setup_shape(s + at, end - at, pci ? "DEV_????" : "PID_????")) return 0;
    while (end < id) {
        at = end + 1;
        end = at + setup_part(s + at, id - at, '&');
        if (pci) {
            if (setup_shape(s + at, end - at, "SUBSYS_????????")) next = 1;
            else if (setup_shape(s + at, end - at, "REV_??")) next = 2;
            else if (setup_shape(s + at, end - at, "CC_????") ||
                     setup_shape(s + at, end - at, "CC_??????")) next = 4;
            else return 0;
        } else {
            if (setup_shape(s + at, end - at, "REV_????")) next = 1;
            else if (setup_shape(s + at, end - at, "MI_??")) next = 2;
            else if (setup_shape(s + at, end - at, "COL??")) next = 4;
            else return 0;
        }
        if (seen & next) return 0;
        seen |= next;
    }
    return 1;
}

/* Keep the fixed setup status names in sync with judge.py. */
static int setup_status(const char *s, unsigned n)
{
    static const char *const names[] = {
        "ERROR_ACCESS_DENIED", "ERROR_ALREADY_EXISTS", "ERROR_BUFFER_OVERFLOW",
        "ERROR_FILE_EXISTS", "ERROR_FILE_NOT_FOUND", "ERROR_INSUFFICIENT_BUFFER",
        "ERROR_INVALID_DATA", "ERROR_INVALID_PARAMETER", "ERROR_MORE_DATA",
        "ERROR_NO_MORE_FILES", "ERROR_NO_MORE_ITEMS", "ERROR_NOT_FOUND",
        "ERROR_PATH_NOT_FOUND", "ERROR_SUCCESS", "CR_FAILURE",
        "CR_INVALID_DEVNODE", "CR_NO_SUCH_DEVNODE", "CR_SUCCESS",
        "REG_BINARY", "REG_DWORD", "REG_EXPAND_SZ",
        "REG_MULTI_SZ", "REG_SZ",
    };

    if (setup_decimal(s, n, 5) || SETUP_LIST(s, n, names)) return 1;
    if (n >= 3 && n <= 10 && prefix(s, n, "0x") && hex_group(s + 2, n - 2)) return 1;
    return n >= 2 && n <= 9 && digit(s[0]) && fold(s[n - 1]) == 'h' && hex_group(s, n - 1);
}

static int setup_file(const char *s, unsigned n, int system_path)
{
    static const char *const folders[] = {
        "%SystemRoot%\\", "%SystemRoot%\\SYSTEM\\", "%SystemRoot%\\SYSTEM32\\",
        "%SystemRoot%\\SYSTEM32\\DRIVERS\\", "%SystemRoot%\\SYSTEM\\IOSUBSYS\\",
        "%SystemRoot%\\SYSTEM\\VMM32\\", "%SystemRoot%\\INF\\", "%SystemRoot%\\INF\\OTHER\\"
    };
    unsigned i, base = 0, dot, k, digits = 0;
    int system_ext;

    for (i = 0; i < n; ++i)
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126) return 0;
    if (system_path) {
        for (i = 0; i < sizeof(folders) / sizeof(folders[0]); ++i) {
            k = prefix(s, n, folders[i]);
            if (k > base) base = k;
        }
        if (!base) return 0;
        s += base;
        n -= base;
    }
    dot = setup_part(s, n, '.');
    if (!dot || dot > (system_path ? 8U : 9U) || n != dot + 4) return 0;
    for (i = 0; i < dot; ++i) {
        if (!alnum(s[i]) && (!system_path || s[i] != '_')) return 0;
        digits = digit(s[i]) ? digits + 1 : 0;
        if (digits > 5) return 0;
    }
    /* A file extension must not let another token form pass as a filename. */
    if (system_path && (setup_status(s, dot) || setup_device(s, dot))) return 0;
    system_ext = system_file_extension(s + dot + 1, 3);
    if (system_path && system_ext) return 1;
    if ((dot <= 8 && prefix(s, dot, "RDC")) || prefix(s, dot, "PLAT"))
        return system_ext || setup_equal(s + dot + 1, 3, "REG") ||
               setup_equal(s + dot + 1, 3, "TXT") || setup_equal(s + dot + 1, 3, "LOG");
    return prefix(s, dot, "OEM") && setup_decimal(s + 3, dot - 3, 5) &&
           setup_equal(s + dot + 1, 3, "INF");
}

/* Strip a complete key component, including its following backslash. */
static unsigned setup_key_prefix(const char *s, unsigned n, const char *key)
{
    unsigned k = prefix(s, n, key);
    return k && k < n && s[k] == '\\' ? k + 1 : 0;
}

static int setup_enum(const char *s, unsigned n)
{
    unsigned suffix = length("\\LogConfig");

    if (n > suffix && setup_equal(s + n - suffix, suffix, "\\LogConfig")) n -= suffix;
    return setup_part(s, n, '\\') < n && setup_device(s, n);
}

static int setup_registry(const char *s, unsigned n)
{
    unsigned k, end;
    int dyn = 0;

    k = setup_key_prefix(s, n, "HKLM");
    if (!k) k = setup_key_prefix(s, n, "HKEY_LOCAL_MACHINE");
    if (!k) {
        k = setup_key_prefix(s, n, "HKEY_DYN_DATA");
        dyn = k != 0;
    }
    s += k;
    n -= k;
    if (dyn) {
        if (setup_equal(s, n, "Config Manager\\Enum")) return 1;
        k = setup_key_prefix(s, n, "Config Manager\\Enum");
        return k && setup_enum(s + k, n - k);
    }

    if (setup_equal(s, n, "Software\\RDC\\WinHid") ||
        setup_equal(s, n, "Software\\RDC\\WinHid\\Diagnostics")) return 1;
    if (setup_equal(s, n, "Enum") ||
        setup_equal(s, n, "System\\CurrentControlSet\\Enum")) return 1;
    k = setup_key_prefix(s, n, "Enum");
    if (!k) k = setup_key_prefix(s, n, "System\\CurrentControlSet\\Enum");
    if (k) return setup_enum(s + k, n - k);
    if (setup_equal(s, n, "System\\CurrentControlSet\\Services")) return 1;
    k = setup_key_prefix(s, n, "System\\CurrentControlSet\\Services");
    s += k;
    n -= k;

    end = setup_key_prefix(s, n, "Class");
    if (end) {
        unsigned part = setup_part(s + end, n - end, '\\') + end;
        if (part < n && SETUP_LIST(s + end, part - end, setup_classes) &&
            n - part == 5 && setup_decimal(s + part + 1, 4, 4)) return 1;
    }
    end = setup_key_prefix(s, n, "VxD");
    if (end) return setup_equal(s + end, n - end, "RDCHID") ||
                    setup_equal(s + end, n - end, "PLAT");
    if (!k) return 0;
    end = setup_part(s, n, '\\');
    return SETUP_LIST(s, end, setup_services) &&
           (end == n || setup_equal(s + end + 1, n - end - 1, "Diagnostics"));
}

static int setup_keep(const char *s, unsigned n, int version_slot)
{
    unsigned i;
    int has_slash = 0;

    if (!n || (n >= 2 && s[0] == '\\' && s[1] == '\\')) return 0;
    for (i = 0; i < n; ++i) {
        if ((unsigned char)s[i] < 32 || (unsigned char)s[i] > 126 ||
            s[i] == '@' || s[i] == '/') return 0;
        if (s[i] == '\\') has_slash = 1;
    }
    if (has_slash) return setup_registry(s, n) || (n <= 64 && setup_device(s, n));
    if (n > 64) return 0;
    if (SETUP_LIST(s, n, setup_classes) ||
        SETUP_LIST(s, n, setup_services) || SETUP_LIST(s, n, setup_config) ||
        SETUP_LIST(s, n, setup_inf_names) || known_setting(s, n)) return 1;
    if (setup_device(s, n) || setup_file(s, n, 0) || setup_status(s, n) ||
        setup_version(s, n, version_slot) || setup_date(s, n)) return 1;
    if (setup_shape(s, n, "##:##:##"))
        return setup_number(s, 2) < 24 && setup_number(s + 3, 2) < 60 &&
               setup_number(s + 6, 2) < 60;
    return 0;
}

static int setup_separator(const char *s, unsigned n, unsigned at)
{
    int c = s[at];
    if (c == '.' && (at + 1 == n || s[at + 1] != '.')) {
        if (at + 1 == n) return 1;
        c = s[at + 1];
    }
    return c == ' ' || c == '\t' || c == ':' || c == '=' || c == ',' ||
           c == ';' || c == '(' || c == ')' || c == '[' || c == ']' ||
           c == '"' || c == '\'';
}

static unsigned setup_mark(const char *s, unsigned n)
{
    unsigned i, j, k;
    for (i = 0; i < sizeof(setup_marks) / sizeof(setup_marks[0]); ++i) {
        k = length(setup_marks[i]);
        if (k > n || (k < n && !setup_separator(s, n, k))) continue;
        for (j = 0; j < k && s[j] == setup_marks[i][j]; ++j) {}
        if (j == k) return k;
    }
    return 0;
}

static unsigned setup_word(const char *s, unsigned n, const struct private_names *names)
{
    unsigned end, chain = 0, count = 0, colons = 0, k, width;

    if ((k = setup_mark(s, n)) != 0) return k;
    /* This registry name contains a literal space. */
    k = prefix(s, n, "HKEY_DYN_DATA\\Config Manager\\Enum");
    if (k && (k == n || s[k] == '\\' || setup_separator(s, n, k))) chain = k;
    else if (xdigit(*s)) {
        for (end = 0; end < n && xdigit(s[end]); ++end) {}
        while (end + 1 < n && (s[end] == ':' || s[end] == '-' || s[end] == '.') &&
               xdigit(s[end + 1])) {
            ++count;
            for (end += 2; end < n && xdigit(s[end]); ++end) {}
        }
        if (count >= 2) chain = end;
    }
    for (end = 0; end < n && (xdigit(s[end]) || s[end] == ':'); ++end)
        if (s[end] == ':') ++colons;
    if (colons >= 2 && end > chain &&
        (end == n || setup_separator(s, n, end))) chain = end;
    /* Keep recognizing scoped and IPv4-mapped addresses as one word. */
    if ((k = ipv6(s, n)) > chain) chain = k;
    for (end = chain; end < n && !setup_separator(s, n, end); end += width) {
        width = char_width(&names->ansi, s + end, n - end);
        if (names->oem.id && (k = char_width(&names->oem, s + end, n - end)) > width)
            width = k;
    }
    return end;
}

struct setup_paths {
    const char *folders[18];
    char short_paths[3][MAX_PATH];
    char long_paths[3][MAX_PATH];
    char oem_paths[9][MAX_PATH];
};

static int setup_long_folder(const char *folder, char *expanded, const struct text_page *page)
{
    WIN32_FIND_DATAA entry;
    HANDLE found;
    char path[MAX_PATH], saved;
    unsigned i, end, used, n = length(folder), count;

    if (n < 3 || n >= MAX_PATH || !drive_start(folder, n) || folder[2] != '\\') return 0;
    for (i = 0; i <= n; ++i) path[i] = folder[i];
    for (i = 0; i < 3; ++i) expanded[i] = folder[i];
    used = 3;
    /* The client can receive a short profile path. FindFirstFileA supplies
     * the long component names on the systems that predate GetLongPathName. */
    for (i = 3; i < n; i = end + 1) {
        for (end = i; end < n && path[end] != '\\'; end += char_width(page, path + end, n - end)) {}
        if (end == i) return 0;
        saved = path[end];
        path[end] = 0;
        found = FindFirstFileA(path, &entry);
        if (found == INVALID_HANDLE_VALUE) return 0;
        FindClose(found);
        path[end] = saved;
        count = length(entry.cFileName);
        if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            used + count + (end < n) >= MAX_PATH) return 0;
        for (i = 0; i < count; ++i) expanded[used++] = entry.cFileName[i];
        if (end < n - 1) expanded[used++] = '\\';
    }
    expanded[used] = 0;
    return 1;
}

static DWORD setup_short_path(const char *p, char *out)
{
#ifdef CAL_NT31
    typedef DWORD (WINAPI *short_path_fn)(LPCSTR, LPSTR, DWORD);
    HMODULE kernel = GetModuleHandleA("KERNEL32.DLL");
    short_path_fn get_short = (short_path_fn)GetProcAddress(kernel, "GetShortPathNameA");
    return get_short ? get_short(p, out, MAX_PATH) : 0;
#else
    return GetShortPathNameA(p, out, MAX_PATH);
#endif
}

static void setup_paths_init(struct setup_paths *paths, const struct cf_private_paths *p,
                             const struct private_names *names)
{
    unsigned i, count;
    const char *folder;

    paths->folders[0] = p ? p->system : NULL;
    paths->folders[1] = p ? p->windows : NULL;
    paths->folders[2] = p ? p->profile : NULL;
    for (i = 0; i < 3; ++i) {
        paths->folders[3 + i] = paths->folders[6 + i] = NULL;
        folder = paths->folders[i];
        if (!folder || !*folder) continue;
        count = setup_short_path(folder, paths->short_paths[i]);
        if (count && count < MAX_PATH && !setup_equal(paths->short_paths[i], count, folder))
            paths->folders[3 + i] = paths->short_paths[i];
        if (setup_long_folder(folder, paths->long_paths[i], &names->ansi) &&
            !setup_equal(paths->long_paths[i], length(paths->long_paths[i]), folder))
            paths->folders[6 + i] = paths->long_paths[i];
    }
    for (i = 0; i < 9; ++i) {
        paths->folders[9 + i] = NULL;
        folder = paths->folders[i];
        if (!names->oem.id || !folder || !*folder) continue;
        count = convert_name(names->ansi.id, names->oem.id, folder,
                             length(folder), paths->oem_paths[i], MAX_PATH - 1);
        if (count && !setup_equal(paths->oem_paths[i], count, folder)) {
            paths->oem_paths[i][count] = 0;
            paths->folders[9 + i] = paths->oem_paths[i];
        }
    }
}

static unsigned setup_folder(const char *s, unsigned n, const char *folder,
                             const struct text_page *page)
{
    char ansi_text[MAX_PATH], ansi_folder[MAX_PATH];
    unsigned size, i, text_size, folder_size;

    if (!folder || !*folder) return 0;
    size = length(folder);
    if (size > n) return 0;
    if (match_folder(s, size, folder, 0, page)) return size;
    for (i = 0; i < size && (unsigned char)folder[i] < 128; ++i) {}
    if (i == size) return 0;
    if (page->id != GetACP()) {
        text_size = convert_name(page->id, CP_ACP, s, size, ansi_text, MAX_PATH);
        folder_size = convert_name(page->id, CP_ACP, folder, size, ansi_folder, MAX_PATH);
        if (!text_size || !folder_size) return 0;
        s = ansi_text;
        folder = ansi_folder;
    } else {
        text_size = folder_size = size;
    }
    return compare_ansi(NORM_IGNORECASE | SORT_STRINGSORT, s, text_size, folder, folder_size) == CSTR_EQUAL ? size : 0;
}

static unsigned setup_path_end(const char *s, unsigned n, unsigned start, int quote,
                               const struct private_names *names)
{
    unsigned i, width, k, end = start;
    for (i = start; i < n; i += width) {
        width = char_width(&names->ansi, s + i, n - i);
        if (names->oem.id && (k = char_width(&names->oem, s + i, n - i)) > width)
            width = k;
        if (width == 1 && (quote ? closing_quote(s, n, i, quote) :
            s[i] == '=' || s[i] == ',' || s[i] == ';' || s[i] == ')' ||
            (s[i] == '.' && setup_separator(s, n, i)))) break;
        if (s[i] != ' ' && s[i] != '\t') end = i + width;
    }
    return quote ? i : end;
}

static unsigned setup_identity(const char *s, unsigned n, const struct private_names *names,
                               unsigned *which)
{
    unsigned k, other, oem;
    k = name_match(names, 0, s, n, which);
    if (names->oem.id && (oem = name_match(names, 1, s, n, &other)) > k) {
        *which = other;
        k = oem;
    }
    return k;
}

static int setup_embedded_name(const char *s, unsigned n, const struct private_names *names)
{
    unsigned i, which;

    for (i = 1; i < n; ++i)
        if (boundary(s[i - 1]) && setup_identity(s + i, n - i, names, &which)) return 1;
    return 0;
}

static int setup_blank(int c)
{
    return c == ' ' || c == '\t';
}

static int setup_path_punctuation(int c)
{
    return c == ':' || c == ',' || c == ';';
}

static unsigned setup_path_root(const char *s, unsigned n,
                                const struct private_names *names,
                                const struct setup_paths *paths, unsigned *path)
{
    unsigned i, k, root;

    root = prefix(s, n, setup_variables[0]);
    *path = 1;
    if (root) return root;
    root = prefix(s, n, setup_variables[1]);
    *path = 2;
    if (root) return root;
    for (i = 0; i < 18; ++i) {
        k = setup_folder(s, n, paths->folders[i],
                         i < 9 ? &names->ansi : &names->oem);
        if (k > root) {
            root = k;
            *path = i % 3;
        }
    }
    return root;
}

static unsigned setup_drive_piece(const char *s, unsigned n,
                                  const struct private_names *names,
                                  const struct setup_paths *paths, char *result)
{
    unsigned i, j, k, width, start = n, root = 0, path = 0, close = n;
    unsigned end, used = 0, word, punctuation = 0;
    int quote = 0, opening = s[0] == '"' || s[0] == '\'';
    const char *variable, *tail;

    result[0] = 0;
    for (i = 0; i < n; i += width) {
        width = char_width(&names->ansi, s + i, n - i);
        if (names->oem.id && (k = char_width(&names->oem, s + i, n - i)) > width)
            width = k;
        if (width != 1) continue;
        if (!quote && setup_blank(s[i])) break;
        /* A whole mark can contain blanks inside this piece. */
        if ((!i || setup_separator(s, n, i - 1)) && (k = setup_mark(s + i, n - i)) != 0) {
            width = k;
            continue;
        }
        if (quote && s[i] == quote &&
            (quote == '"' || i + 1 == n || setup_separator(s, n, i + 1))) {
            if (opening && close == n) close = i;
            quote = 0;
        } else if (!quote && (s[i] == '"' || s[i] == '\'') &&
                   (!i || setup_separator(s, n, i - 1))) {
            quote = s[i];
        } else if (start == n &&
                   ((n - i >= 3 && drive_start(s + i, n - i) && slash(s[i + 2])) ||
                    prefix(s + i, n - i, setup_variables[0]) ||
                    prefix(s + i, n - i, setup_variables[1]))) {
            start = i;
            root = setup_path_root(s + i, n - i, names, paths, &path);
            if (root) width = root;
        }
    }
    if (start == n) return 0;
    end = i;
    if (!root || start != (unsigned)opening) return end;
    if (opening) {
        if (close == n) return end;
        if (end == close + 2 && setup_path_punctuation(s[close + 1]))
            punctuation = close + 1;
        else if (end != close + 1) return end;
        i = close;
    }
    if (i > start + root && setup_path_punctuation(s[i - 1])) {
        if (punctuation) return end;
        punctuation = --i;
    }

    j = start + root;
    /* A bare unquoted folder can continue after a blank. */
    if (j == i && !opening && !punctuation && skip_space(s, n, end) != n)
        return end;

    variable = setup_variables[path == 2];
    if (opening) result[used++] = s[0];
    word = used;
    while (*variable) result[used++] = *variable++;
    if (j < i && !path && s[j] == '\\') {
        tail = system_tail(paths->folders[6] ? paths->folders[6] : paths->folders[0],
                           &names->ansi);
        if (!setup_equal(tail, length(tail), "SYSTEM") &&
            !setup_equal(tail, length(tail), "SYSTEM32")) goto hide;
        result[used++] = '\\';
        while (*tail) result[used++] = *tail++;
    }
    if (j < i) {
        if (i - j > 64 || s[j] != '\\') goto hide;
        while (j < i) result[used++] = s[j++];
        if (used - word > 64 || !setup_file(result + word, used - word, 1) ||
            setup_embedded_name(result + word, used - word, names)) goto hide;
    }
    if (punctuation && (!opening || punctuation < close)) result[used++] = s[punctuation];
    if (opening) {
        result[used++] = s[close];
        if (punctuation > close) result[used++] = s[punctuation];
    }
    result[used] = 0;
    return end;

hide:
    result[0] = 0;
    return end;
}

static unsigned setup_token(const char *s, unsigned n, int quote, int version_slot,
                            const struct private_names *names, const char **replacement)
{
    unsigned k, which, end;

    *replacement = NULL;
    k = setup_mark(s, n);
    if (k) {
        *replacement = s;
        return k;
    }
    if (n >= 2 && s[0] == '\\' && s[1] == '\\') {
        *replacement = setup_marks[4];
        return setup_path_end(s, n, 2, quote, names);
    }
    k = setup_identity(s, n, names, &which);
    if (k && (k == n || setup_separator(s, n, k))) {
        *replacement = setup_marks[which];
        return k;
    }
    if (*s != ':' && setup_separator(s, n, 0)) return 0;
    end = setup_word(s, n, names);
    if (!k && setup_keep(s, end, version_slot) && !setup_embedded_name(s, end, names))
        *replacement = s;
    return end;
}

static int setup_message_match(struct cf_output *out, const char *s, unsigned n,
                               const char *pattern, const struct private_names *names,
                               const struct setup_paths *paths)
{
    unsigned at = 0, count;
    int quote;
    char normalized[96];
    const char *replacement;

    while (*pattern) {
        if (pattern[0] != '%' || (pattern[1] != 's' && pattern[1] != 'v')) {
            if (at == n || fold(s[at]) != fold(*pattern++)) return 0;
            if (out) cf_bytes(out, s + at, 1);
            ++at;
            continue;
        }
        if (at == n || (at && !setup_separator(s, n, at - 1))) return 0;
        quote = at && (s[at - 1] == '"' || s[at - 1] == '\'') ? s[at - 1] : 0;
        count = setup_drive_piece(s + at, n - at, names, paths, normalized);
        if (count) replacement = *normalized ? normalized : NULL;
        else count = setup_token(s + at, n - at, quote, pattern[1] == 'v',
                                 names, &replacement);
        if (!count) return 0;
        if (out) {
            if (!replacement) {
                cf_text(out, "<private field>");
                return 1;
            }
            cf_bytes(out, replacement, replacement == s + at ? count : length(replacement));
        }
        /* The filter can end a previously matched message at this slot. */
        if (at + count == n && replacement == s + at &&
            setup_equal(s + at, count, "<private field>"))
            return 1;
        at += count;
        pattern += 2;
    }
    return at == n;
}

/* A path, registry name or mark can consume blanks before cutting. */
static unsigned setup_piece(struct cf_output *out, const char *s, unsigned n,
                            const struct private_names *names, const struct setup_paths *paths)
{
    unsigned at = 0, k;
    char normalized[96];
    const char *replacement;
    int quote = 0;

    k = setup_drive_piece(s, n, names, paths, normalized);
    if (k) {
        if (!*normalized) return 0;
        if (out) cf_text(out, normalized);
        return k;
    }
    while (at < n && (quote || !setup_blank(s[at]))) {
        k = setup_token(s + at, n - at, quote && at && s[at - 1] == quote ? quote : 0,
                        0, names, &replacement);
        if (!k) {
            if (s[at] == quote && closing_quote(s, n, at, quote)) quote = 0;
            else if (!quote && (s[at] == '"' || s[at] == '\'') &&
                     (!at || setup_separator(s, n, at - 1))) quote = s[at];
            if (out) cf_bytes(out, s + at, 1);
            ++at;
            continue;
        }
        if (!replacement) return 0;
        if (out)
            cf_bytes(out, replacement, replacement == s + at ? k : length(replacement));
        at += k;
    }
    return at;
}

static void setup_line(struct cf_output *out, const char *s, unsigned n,
                       const struct private_names *names, const struct setup_paths *paths)
{
    unsigned at = 0, from = 0, k, i;

    for (i = 0; setup_messages[i]; ++i)
        if (setup_message_match(NULL, s, n, setup_messages[i], names, paths)) {
            setup_message_match(out, s, n, setup_messages[i], names, paths);
            return;
        }

    while (at < n && !out->failed) {
        while (at < n && (s[at] == ' ' || s[at] == '\t')) ++at;
        if (at == n) break;
        /* A private word late in the piece can withhold its allowed prefix. */
        k = setup_piece(NULL, s + at, n - at, names, paths);
        cf_bytes(out, s + from, at - from);
        if (!k) {
            cf_text(out, "<private field>");
            return;
        }
        setup_piece(out, s + at, n - at, names, paths);
        at += k;
        from = at;
    }
    cf_bytes(out, s + from, n - from);
}

void cf_private_setup_text(struct cf_output *o, const char *text, unsigned n,
                           const struct cf_private_paths *p, int clipped)
{
    struct private_names names = { 0 };
    struct setup_paths paths;
    unsigned i, start = 0;

    /* The caller has discarded the partial line at the cut. */
    (void)clipped;
    init_private_names(&names, p, 1);
    setup_paths_init(&paths, p, &names);
    while (start < n && !o->failed) {
        for (i = start; i < n && text[i] != '\r' && text[i] != '\n'; ++i) {}
        setup_line(o, text + start, i - start, &names, &paths);
        if (i == n) break;
        cf_text(o, "\r\n");
        if (text[i] == '\r' && i + 1 < n && text[i + 1] == '\n') ++i;
        start = i + 1;
    }
}
