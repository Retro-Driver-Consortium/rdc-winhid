/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "setupargs.h"

#define UPGRADE 1U
#define UNINSTALL 2U
#define PURGE 4U
#define USB 8U
#define NOUSB 16U
#define LIST 32U
#define YES 64U
#define UNATTENDED 128U
#define NOPAUSE 256U
#define LOG 512U
#define RECOVER 1024U
#define RESUME 2048U
#define VERIFY 4096U
#define SHELLITEMS 8192U
#define SERIAL 16384U
#define NOSERIAL 32768U
#define I2C 65536U
#define NOI2C 131072U
#define PAD 262144U
#define NOPAD 524288U
#define TPAD 1048576U
#define NOTPAD 2097152U
#define RESTORE 4194304U
#define UNTOUCH 8388608U
#define UNAPPLE 16777216U
#define UNELAN 33554432U
#define FOLDER 67108864U
#define CONTINUATION (RECOVER | RESUME | VERIFY)

static int space(char c)
{
    return c == ' ' || c == '\t';
}

/* A quote preceded by backslashes follows the Win32 C argument convention.
 * Reject an unclosed quote or a token too large for the destination. */
static int word(const char **line, char *out)
{
    const char *p = *line;
    unsigned n = 0, slash;
    int quoted = 0, literal_quote;
    char c;

    while (space(*p))
        ++p;
    if (!*p)
        return 0;
    while (*p && (quoted || !space(*p))) {
        slash = 0;
        while (*p == '\\') {
            ++slash;
            ++p;
        }
        literal_quote = *p == '"' && (slash & 1U);
        if (*p == '"')
            slash /= 2;
        if (slash >= SETUP_ROOT - n)
            return -1;
        while (slash--)
            out[n++] = '\\';
        if (!*p || (!quoted && space(*p)))
            break;
        c = *p++;
        if (c == '"' && !literal_quote) {
            quoted = !quoted;
            continue;
        }
        if (n == SETUP_ROOT - 1)
            return -1;
        out[n++] = c;
    }
    if (quoted)
        return -1;
    out[n] = 0;
    *line = p;
    return 1;
}

static int option_prefix(const char *s, const char *lower)
{
    for (; *lower; ++s, ++lower)
        if ((*s >= 'A' && *s <= 'Z' ? *s + ('a' - 'A') : *s) != *lower)
            return 0;
    return 1;
}

static int same_word(const char *a, const char *b)
{
    while (*a && *a == *b) {
        ++a;
        ++b;
    }
    return !*a && !*b;
}

static unsigned option(char *s)
{
    static const char *const names[] = {
        "/upgrade", "/uninstall", "/purge", "/usb", "/nousb", "/list",
        "/yes", "/unattended", "/nopause", "/log", "/recover", "/resume", "/verify", "/shellitems",
        "/serial=", "/noserial", "/i2c", "/noi2c", "/gamepad", "/nogamepad",
        "/touchpad", "/notouchpad", "/restore", "/panels", "/apple", "/elan"
    };
    /* Their earlier names, still taken. */
    static const char *const old_names[] = { "/untried-touch", "/untried-apple", "/untried-elan" };
    unsigned i;
    char *p;

    for (p = s; *p; ++p)
        if (*p >= 'A' && *p <= 'Z')
            *p = (char)(*p + ('a' - 'A'));
    for (i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
        if (same_word(s, names[i]))
            return 1U << i;
    for (i = 0; i < sizeof(old_names) / sizeof(old_names[0]); ++i)
        if (same_word(s, old_names[i]))
            return UNTOUCH << i;
    return 0;
}

/* The driver idles on a word it does not know (twser.c lists the same
 * controllers, ParsePort in img_tser.c the order: baud, then controller). */
static int serial_word(const char *word, unsigned length, int last)
{
    /* The names of src/core/touch/core/twser.c, in its order. */
    static const char *const controllers[] = {
        "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
        "penmount3000"
    };
    unsigned i, k;
    if (word[0] >= '0' && word[0] <= '9') {
        int nonzero = 0;
        for (i = 0; i < length; ++i) {
            if (word[i] < '0' || word[i] > '9')
                return 0;
            nonzero |= word[i] != '0';
        }
        return !last && nonzero && length <= 9;
    }
    for (k = 0; k < sizeof(controllers) / sizeof(controllers[0]); ++k) {
        for (i = 0; i < length && controllers[k][i] &&
             (word[i] >= 'A' && word[i] <= 'Z' ? word[i] + ('a' - 'A') : word[i]) ==
             controllers[k][i]; ++i)
            ;
        if (i == length && !controllers[k][i])
            return 2;
    }
    return 0;
}

/* /serial=COMn[,baud][,controller] (record 0011 section 7.6.9): the
 * SerialTouch text "COMn [baud] [controller]", at most three words. A choice
 * too long for the request's field has "pm" for "penmount", which the planner
 * writes out again. */
int setup_serial_choice(const char *value, char *choice)
{
    static const char penmount[] = "penmount";
    char out[SETUP_SERIAL_CHOICE + sizeof(penmount)];
    unsigned n = 0, words = 1, i, k, whole;
    choice[0] = 0;
    if ((value[0] != 'C' && value[0] != 'c') || (value[1] != 'O' && value[1] != 'o') ||
        (value[2] != 'M' && value[2] != 'm') || value[3] < '1' || value[3] > '9')
        return 0;
    for (; *value; ++value) {
        char c = *value;
        if (n == sizeof(out) - 1)
            return 0;
        if (c == ',') {
            if (++words > 3 || !value[1] || value[1] == ',')
                return 0;
            c = ' ';
        } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')))
            return 0;
        else if (n < 3 && c >= 'a' && c <= 'z')
            c = (char)(c - ('a' - 'A'));
        out[n++] = c;
    }
    out[n] = 0;
    /* The port name is digits only after COM, and a baud comes first. */
    for (words = 0, n = 3; out[n]; ++words) {
        unsigned start = n;
        int kind;
        while (out[n] && out[n] != ' ')
            ++n;
        if (!words) {
            for (; start < n; ++start)
                if (out[start] < '0' || out[start] > '9')
                    return 0;
        } else {
            kind = serial_word(out + start, n - start, words == 2);
            if (!kind || (kind == 2 && out[n]))
                return 0;
        }
        if (out[n])
            ++n;
    }
    for (i = k = 0; i < n; ++i, ++k) {
        unsigned m = 0;
        if (n >= SETUP_SERIAL_CHOICE)
            while (penmount[m] && (out[i + m] | 32) == penmount[m])
                ++m;
        whole = m && !penmount[m];
        if (k + whole >= SETUP_SERIAL_CHOICE - 1) {
            choice[0] = 0;
            return 0;
        }
        if (whole) {
            choice[k++] = 'p';
            choice[k] = 'm';
            i += m - 1;
        } else
            choice[k] = out[i];
    }
    choice[k] = 0;
    return 1;
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

/* A name DOS keeps for a device, with or without an extension. */
static int device_name(const char *name, unsigned length)
{
    static const char *const devices[] = { "con", "prn", "aux", "nul", "com", "lpt", "clock$" };
    unsigned i, n;
    for (n = 0; n < length && name[n] != '.'; ++n)
        ;
    while (n && name[n - 1] == ' ')
        --n;
    for (i = 0; i < sizeof(devices) / sizeof(devices[0]); ++i) {
        unsigned k = 0;
        while (k < n && devices[i][k] && lower(name[k]) == devices[i][k])
            ++k;
        if (devices[i][k])
            continue;
        if (i == 4 || i == 5 ? n == k + 1 && name[k] >= '1' && name[k] <= '9' : n == k)
            return 1;
    }
    return 0;
}

enum setup_folder_code setup_folder_name(const char *text, char *folder)
{
    static const char barred[] = "\"*/:<>?|,;=[]+%";
    unsigned n, start = 3, i;

    folder[0] = 0;
    if (lower(text[0]) < 'a' || lower(text[0]) > 'z' || text[1] != ':' || text[2] != '\\')
        return FOLDER_NAME;
    for (n = 0; text[n]; ++n)
        ;
    if (n > 3 && text[n - 1] == '\\')
        --n;
    if (n > SETUP_FOLDER_LONGEST)
        return FOLDER_LONG;
    for (i = 3; i <= n; ++i) {
        if (i < n && text[i] != '\\') {
            const char *p;
            if (text[i] < 32 || text[i] > 126)
                return FOLDER_NAME;
            for (p = barred; *p; ++p)
                if (text[i] == *p)
                    return FOLDER_NAME;
            continue;
        }
        /* "." and ".." end with a dot too. */
        if (i == start || text[start] == ' ' || text[i - 1] == '.' || text[i - 1] == ' ' ||
            device_name(text + start, i - start))
            return FOLDER_NAME;
        start = i + 1;
    }
    for (i = 0; i < n; ++i)
        folder[i] = text[i];
    folder[n] = 0;
    if (folder[0] >= 'a')
        folder[0] = (char)(folder[0] - ('a' - 'A'));
    return FOLDER_TAKEN;
}

int setup_folder_text(const char *text, char *folder)
{
    return setup_folder_name(text, folder) == FOLDER_TAKEN;
}

/* Draft texts. */
const char *setup_folder_sentence(enum setup_folder_code code)
{
    static const char *const sentences[FOLDER_CODES] = {
        0,
        "This folder has files in it. Choose a new or an empty folder.",
        "Choose a folder on a hard disk of this PC.",
        "Choose a folder outside the Windows folder.",
        "Choose a folder that is not a link to another place.",
        "Setup cannot use this folder name. Use letters, digits, - and _.",
        "This disk takes only short names: 8 letters, a dot and 3 more, without spaces.",
        "Windows NT 3.1 to 3.51 needs a folder name without spaces.",
        "The folder name is too long. Use at most 80 characters.",
        "Setup cannot read this folder.",
        "Other users of this computer can change this folder.",
        "To install in another folder, remove RDC WinHID first.",
        "Setup cannot read the folder RDC WinHID is installed in. Connect that disk, or give the folder its old name.",
        "The folder RDC WinHID is installed in has another short name now."
    };
    return code > FOLDER_TAKEN && code < FOLDER_CODES ? sentences[code] : sentences[FOLDER_UNREAD * (code != FOLDER_TAKEN)];
}

int setup_folder_fits(const char *folder, unsigned long longest, int blanks)
{
    unsigned long name = 0, base = 0;
    int dots = 0;
    const char *p;

    for (p = folder + 3; ; ++p) {
        if (*p && *p != '\\') {
            if (*p == ' ' && !blanks)
                return 0;
            if (*p == '.') {
                ++dots;
                base = name;
            }
            ++name;
            continue;
        }
        /* 12: eight characters, a dot and three. */
        if (name > longest ||
            (longest <= 12 && (dots > 1 || (dots ? base == 0 || base > 8 || name - base > 4 : name > 8))))
            return 0;
        if (!*p)
            return 1;
        name = base = 0;
        dots = 0;
    }
}

int setup_folder_holds(const char *folder, const char *path)
{
    while (*folder)
        if (lower(*folder++) != lower(*path++))
            return 0;
    return !*path || *path == '\\';
}

static int parse(const char *line, enum setup_family family, int console,
                 int provider, int list_child, struct setup_args *a)
{
    char token[SETUP_ROOT];
    unsigned flags = 0, bit;
    int next, invalid = 0;

    a->console = console;
    a->nopause = a->usb = a->pad = a->touchpad = a->untried_touch = a->untried_apple = a->untried_elan = a->serial = a->i2c = a->recover = a->resume = a->verify = a->shellitems = a->retry = a->restore = 0;
    a->detached = 0;
    a->request.serial[0] = 0;
    a->log_path[0] = 0;
    a->folder[0] = 0;
    a->request.family = family;
    a->request.operation = SETUP_INSTALL;
    a->request.mode = SETUP_INTERACTIVE;
    a->request.selected = a->request.previous = 0;
    a->request.purge = a->request.log_requested = a->request.yes_requested = 0;
    if (family < SETUP_NT34 || family > SETUP_NT_X64 ||
        word(&line, token) != 1 || !token[0])
        return 0;

    while ((next = word(&line, token)) == 1) {
        bit = 0;
        if ((token[0] == '/') && (token[1] == 's' || token[1] == 'S') &&
            option_prefix(token, "/serial=")) {
            bit = setup_serial_choice(token + sizeof("/serial=") - 1, a->request.serial) ? SERIAL : 0;
            if (!bit)
                return 0;
        } else if (option_prefix(token, "/dir=")) {
            bit = FOLDER;
            if (!setup_folder_text(token + sizeof("/dir=") - 1, a->folder))
                return 0;
        } else
            bit = option(token);
        if (bit & (NOPAUSE | YES | UNATTENDED | LIST))
            a->nopause = 1;
        if (!bit || (flags & bit))
            invalid = 1;
        flags |= bit;
        if (bit == LOG &&
            (word(&line, a->log_path) != 1 || !a->log_path[0] || a->log_path[0] == '/'))
            return 0;
    }
    if (flags & SHELLITEMS) {
        if (invalid || next < 0 || (flags & ~(unsigned)(NOPAUSE | UNATTENDED)) != SHELLITEMS || provider ||
            family != SETUP_NT34)
            return 0;
        a->detached = (flags & NOPAUSE) != 0;
        a->retry = (flags & UNATTENDED) != 0;
        a->shellitems = 1;
        a->nopause = 1;
        return 1;
    }
    /* RDCHMON starts this one, on Windows 2000 to 7; it asks before it acts. */
    if ((flags & RESTORE) && (invalid || next < 0 || provider || console ||
                              (family != SETUP_NT_X86 && family != SETUP_NT_X64) || flags != RESTORE))
        return 0;
    if (invalid || next < 0 || (list_child && flags != LIST) ||
        (provider ? (flags & (USB | NOUSB | PURGE)) : (flags & (RESUME | VERIFY))) ||
        ((flags & CONTINUATION) && ((flags & CONTINUATION) &
                                   ((flags & CONTINUATION) - 1U))) || ((flags & UPGRADE) && (flags & UNINSTALL)) ||
        ((flags & YES) && (flags & UNATTENDED)) ||
        ((flags & CONTINUATION) && (flags & (UPGRADE | UNINSTALL | PURGE | USB | NOUSB |
                                           LIST | YES | UNATTENDED))) ||
        ((flags & USB) && (flags & NOUSB)) ||
        ((flags & FOLDER) && (provider || (flags & (UNINSTALL | CONTINUATION)))) ||
        ((flags & SERIAL) && (flags & NOSERIAL)) ||
        ((flags & I2C) && (flags & NOI2C)) ||
        ((flags & PAD) && (flags & NOPAD)) ||
        ((flags & TPAD) && (flags & NOTPAD)) ||
        ((flags & (I2C | NOI2C | PAD | NOPAD | TPAD | NOTPAD)) && (provider || family != SETUP_NT34)) ||
        ((flags & (UNTOUCH | UNAPPLE | UNELAN)) && (provider || family == SETUP_NT34 || (flags & (UNINSTALL | CONTINUATION)))) ||
        ((flags & UNINSTALL) && (flags & (USB | NOUSB | SERIAL | NOSERIAL | I2C | NOI2C |
                                          PAD | NOPAD | TPAD | NOTPAD))) ||
        (provider && (flags & (SERIAL | NOSERIAL))) ||
        ((flags & CONTINUATION) && (flags & (SERIAL | NOSERIAL | I2C | NOI2C | PAD | NOPAD | TPAD | NOTPAD))) ||
        ((flags & PURGE) && !(flags & (UNINSTALL | NOUSB | NOSERIAL | NOI2C | NOPAD | NOTPAD))) ||
        (!console && ((flags & NOPAUSE) ||
                      (!(flags & LIST) && (flags & (YES | UNATTENDED | LOG))))))
        return 0;

    a->recover = (flags & RECOVER) != 0;
    a->restore = (flags & RESTORE) != 0;
    a->resume = (flags & RESUME) != 0;
    a->verify = (flags & VERIFY) != 0;
    if (flags & UNINSTALL)
        a->request.operation = SETUP_UNINSTALL;
    else if (flags & UPGRADE)
        a->request.operation = SETUP_UPGRADE;
    a->usb = (flags & USB) ? 1 : ((flags & NOUSB) ? -1 : 0);
    a->serial = (flags & SERIAL) ? 1 : ((flags & NOSERIAL) ? -1 : 0);
    a->i2c = (flags & I2C) ? 1 : ((flags & NOI2C) ? -1 : 0);
    a->pad = (flags & PAD) ? 1 : ((flags & NOPAD) ? -1 : 0);
    a->touchpad = (flags & TPAD) ? 1 : ((flags & NOTPAD) ? -1 : 0);
    a->untried_touch = (flags & UNTOUCH) != 0;
    a->untried_apple = (flags & UNAPPLE) != 0;
    a->untried_elan = (flags & UNELAN) != 0;
    a->request.yes_requested = (flags & (YES | UNATTENDED)) != 0;
    if (flags & LIST) {
        a->request.mode = SETUP_PREVIEW;
        a->request.yes_requested = 0;
        a->log_path[0] = 0;
    } else if (a->request.yes_requested)
        a->request.mode = SETUP_UNATTENDED;
    a->request.log_requested = a->log_path[0] != 0;
    a->request.purge = (flags & PURGE) != 0;
    return 1;
}

int setup_parse_args(const char *line, enum setup_family family, int console,
                     struct setup_args *a)
{
    return parse(line, family, console, 0, 0, a);
}

int setup_parse_provider_args(const char *line, enum setup_family family, int console,
                              int list_child, struct setup_args *a)
{
    return parse(line, family, console, 1, list_child, a);
}

int setup_select(struct setup_args *a, unsigned previous, int recorded)
{
    struct setup_request *r = &a->request;

    r->previous = previous;
    if (r->operation == SETUP_UNINSTALL)
        return recorded;
    r->selected = recorded ? previous : CMP_PS2 | CMP_SMB | CMP_HIDI;
    if (a->usb > 0)
        r->selected |= CMP_HOSTED;
    if (a->usb < 0)
        r->selected &= ~CMP_HOSTED;
    if (a->serial > 0)
        r->selected |= CMP_SERIAL;
    if (a->serial < 0)
        r->selected &= ~CMP_SERIAL;
    if (a->i2c > 0)
        r->selected |= CMP_HIDI;
    if (a->i2c < 0)
        r->selected &= ~CMP_HIDI;
    if (a->pad > 0)
        r->selected |= CMP_PAD;
    if (a->pad < 0)
        r->selected &= ~CMP_PAD;
    if (a->touchpad > 0)
        r->selected |= CMP_TOUCHPAD;
    if (a->touchpad < 0)
        r->selected &= ~CMP_TOUCHPAD;
    return (recorded || r->operation != SETUP_UPGRADE) &&
           (!r->purge || ((previous & ~r->selected) != 0));
}

/* Without the window every part found is taken, also one that a window run
 * left unticked: an unattended run says what it leaves out with its switches,
 * and the record holds no parts that were left out. */
void setup_offer(struct setup_args *a, int recorded, unsigned missing, unsigned found)
{
    struct setup_request *r = &a->request;
    if (r->operation == SETUP_UNINSTALL)
        return;
    /* A hosted device the user left out on the command line stays out. */
    found &= ~((a->usb < 0 ? CMP_HOSTED : 0U) | (a->pad < 0 ? CMP_PAD : 0U) |
               (a->touchpad < 0 ? CMP_TOUCHPAD : 0U));
    if (!recorded)
        r->selected = (r->selected & ~(a->i2c > 0 ? missing & ~CMP_HIDI : missing)) |
                      (found & SETUP_HOSTED_COMPONENTS);
    else if (r->operation == SETUP_INSTALL)
        r->selected |= found;
}

void setup_window_ticks(struct setup_args *a, int recorded)
{
    struct setup_request *r = &a->request;
    r->selected &= (recorded ? r->previous : 0U) |
                   (a->usb > 0 ? CMP_HOSTED : 0U) | (a->serial > 0 ? CMP_SERIAL : 0U) |
                   (a->i2c > 0 ? CMP_HIDI : 0U) | (a->pad > 0 ? CMP_PAD : 0U) |
                   (a->touchpad > 0 ? CMP_TOUCHPAD : 0U);
}

unsigned setup_exit_code(enum setup_exit code)
{
    switch (code) {
    case EXIT_DONE: return 0;
    case EXIT_REFUSED: return 1;
    case EXIT_FAILED: return 2;
    case EXIT_RESTART: return 3;
    case EXIT_PENDING: return 4;
    case EXIT_OWNER: return 5;
    }
    return 2;
}
