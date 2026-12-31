/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "s9xargs.h"
#include "setupargs.h"

enum {
    A_LIST, A_YES, A_UNINSTALL, A_UPGRADE, A_VXDONLY, A_PURGE, A_NOPAUSE,
    A_LOG, A_VERIFY, A_SERIAL, A_NOSERIAL, A_UNTRIED, A_APPLE, A_DIR, A_ADD, A_DROP, A_COUNT
};

struct a_switch {
    const char *name; /* lower case, without the slash */
    int id;
};

/* /unattended is /yes under another name (record 0011 section 3.1), so it
   shares /yes's id and the two together count as a repeat. */
static const struct a_switch a_switches[] = {
    { "list", A_LIST }, { "yes", A_YES }, { "unattended", A_YES },
    { "uninstall", A_UNINSTALL }, { "upgrade", A_UPGRADE },
    { "vxdonly", A_VXDONLY }, { "purge", A_PURGE },
    { "nopause", A_NOPAUSE }, { "log", A_LOG }, { "verify", A_VERIFY },
    { "noserial", A_NOSERIAL }, { "panels", A_UNTRIED },
    { "apple", A_APPLE },
    /* Their earlier names, still taken. */
    { "untried-touch", A_UNTRIED }, { "untried-apple", A_APPLE }
};

static const char *const a_names[A_COUNT] = {
    "/list", "/yes", "/uninstall", "/upgrade", "/vxdonly", "/purge",
    "/nopause", "/log", "/verify", "/serial=", "/noserial", "/panels",
    "/apple", "/DIR=",
    "/ADD:", "/DROP:"
};

/* Pairs refused together, checked in this order once every switch is read
   so that the sentence does not depend on the order they were typed in.
   Removal takes no choice of kinds and /verify only reads (record 0033
   section 7), so neither combines with one. */
static const unsigned char a_conflicts[][2] = {
    { A_UNINSTALL, A_UPGRADE }, { A_UNINSTALL, A_VXDONLY },
    { A_UNINSTALL, A_ADD }, { A_UNINSTALL, A_DROP },
    { A_VERIFY, A_UNINSTALL }, { A_VERIFY, A_UPGRADE },
    { A_VERIFY, A_VXDONLY }, { A_VERIFY, A_ADD }, { A_VERIFY, A_DROP },
    { A_VERIFY, A_PURGE }, { A_UNINSTALL, A_SERIAL },
    { A_UNINSTALL, A_NOSERIAL }, { A_VERIFY, A_SERIAL },
    { A_VERIFY, A_NOSERIAL }, { A_VXDONLY, A_SERIAL },
    { A_VXDONLY, A_NOSERIAL }, { A_SERIAL, A_NOSERIAL },
    { A_UNINSTALL, A_UNTRIED }, { A_VERIFY, A_UNTRIED }, { A_VXDONLY, A_UNTRIED },
    { A_UNINSTALL, A_APPLE }, { A_VERIFY, A_APPLE }, { A_VXDONLY, A_APPLE },
    { A_UNINSTALL, A_DIR }, { A_VERIFY, A_DIR }
};

/* The two Setups share the folder's rule. */
typedef char a_folder_size[S9X_FOLDER_SIZE == SETUP_FOLDER ? 1 : -1];

#define A_TOKEN 261 /* one path of S9X_PATH and its terminator, plus one */

static int a_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static char a_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static int a_same(const char *a, const char *b)
{
    while (*a != '\0' && a_lower(*a) == *b) {
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

/* s starts with the lower case text lower, in any case. */
static int a_prefix(const char *s, const char *lower)
{
    while (*lower != '\0' && a_lower(*s) == *lower) {
        s++;
        lower++;
    }
    return *lower == '\0';
}

/* Appends text to out within size; out stays terminated. */
static void a_cat(char *out, unsigned size, const char *text)
{
    unsigned n = 0;

    if (size == 0) {
        return;
    }
    while (n < size && out[n] != '\0') {
        n++;
    }
    if (n == size) {
        out[size - 1] = '\0';
        return;
    }
    while (*text != '\0' && n + 1 < size) {
        out[n++] = *text++;
    }
    out[n] = '\0';
}

static void a_say(char *out, unsigned size, const char *a, const char *b,
                  const char *c, const char *d, const char *e)
{
    if (size == 0) {
        return;
    }
    out[0] = '\0';
    a_cat(out, size, a);
    a_cat(out, size, b);
    a_cat(out, size, c);
    a_cat(out, size, d);
    a_cat(out, size, e);
}

/* The next word of p into tok, with Windows' plain quoting: a quote opens
   or closes a quoted run and is dropped, so "C:\My Logs\x.log" is one
   word. Returns 1 with a word, 0 at the end, -1 when the word does not fit
   (*quoted says whether any quote was met, so an empty "" is a word). */
static int a_word(const char **p, char *tok, unsigned size, int *quoted)
{
    const char *s = *p;
    unsigned n = 0;
    int in_quote = 0;
    int too_long = 0;

    *quoted = 0;
    while (a_blank(*s)) {
        s++;
    }
    if (*s == '\0') {
        *p = s;
        return 0;
    }
    while (*s != '\0' && (in_quote || !a_blank(*s))) {
        if (*s == '"') {
            in_quote = !in_quote;
            *quoted = 1;
        } else if (n + 1 < size) {
            tok[n++] = *s;
        } else {
            too_long = 1;
        }
        s++;
    }
    tok[n] = '\0';
    *p = s;
    return too_long ? -1 : 1;
}

/* The text after /serial= as SerialTouch holds it, by the NT Setup's own
   rules (src/nt/setup/setupargs.c). Its short form of a long PenMount
   name, "pm", is written out again. 0 when it is refused. */
int s9x_serial_text(const char *value, char *out, unsigned size)
{
    char choice[SETUP_SERIAL_CHOICE];
    unsigned i, n = 0;

    if (size == 0 || !setup_serial_choice(value, choice)) {
        return 0;
    }
    /* COM1 to COM999. */
    for (i = 3; choice[i] >= '0' && choice[i] <= '9'; i++) {
        if (i >= 6) {
            return 0;
        }
    }
    for (i = 0; choice[i] != '\0'; i++) {
        const char *add = 0;

        if (choice[i] == 'p' && choice[i + 1] == 'm') {
            add = "penmount";
            i++;
        }
        do {
            if (n + 1 >= size) {
                return 0;
            }
            out[n++] = add != 0 ? *add++ : choice[i];
        } while (add != 0 && *add != '\0');
    }
    out[n] = '\0';
    return 1;
}

/* What is wrong with a switch the shared parser knows. */
static void a_kinds(int error, const struct rk_switches *sw, const char *tok,
                    char *bad, unsigned bad_size)
{
    char name[32];
    unsigned n;

    switch (error) {
    case RK_E_RETIRED:
        a_say(bad, bad_size, "Use /ADD: or /DROP: with device kinds instead "
              "of ", tok, "", "", "");
        break;
    case RK_E_UNKNOWN_KIND:
        for (n = 0; n + 1 < sizeof name && n < sw->bad_len; n++) {
            name[n] = sw->bad[n];
        }
        name[n] = '\0';
        a_say(bad, bad_size, "Unknown device kind: ", name, "", "", "");
        break;
    case RK_E_EMPTY:
        a_say(bad, bad_size, "The device kind list is empty: ", tok, "", "",
              "");
        break;
    default:
        a_say(bad, bad_size, "A switch or device kind is given twice: ", tok,
              "", "", "");
        break;
    }
}

const char *s9x_args_tail(const char *cmdline)
{
    const char *p = cmdline;

    if (p == 0) {
        return "";
    }
    while (a_blank(*p)) {
        p++;
    }
    if (*p == '"') {
        p++;
        while (*p != '\0' && *p != '"') {
            p++;
        }
        /* As Windows reads its own program name: the closing quote ends
           the name even with no blank after it. */
        if (*p == '"') {
            p++;
        }
    } else {
        while (*p != '\0' && !a_blank(*p)) {
            p++;
        }
    }
    while (a_blank(*p)) {
        p++;
    }
    return p;
}

int s9x_parse_args(const char *tail, struct s9x_options *opt,
                   char *log_buf, unsigned log_size,
                   char *bad, unsigned bad_size)
{
    char tok[A_TOKEN];
    char first_yes[16];
    unsigned long seen = 0;
    static const struct rk_switches none = { 0 };
    const char *p = tail != 0 ? tail : "";
    unsigned i;
    int got;
    int quoted;

    opt->list = opt->yes = opt->uninstall = opt->upgrade = 0;
    opt->vxdonly = opt->purge = opt->verify = opt->nopause = 0;
    opt->sw = none;
    opt->log_path = 0;
    opt->serial = opt->noserial = opt->untried_touch = opt->untried_apple = 0;
    opt->serial_choice[0] = opt->folder[0] = '\0';
    if (log_size != 0) {
        log_buf[0] = '\0';
    }
    if (bad_size != 0) {
        bad[0] = '\0';
    }
    first_yes[0] = '\0';
    for (;;) {
        int id = -1;

        got = a_word(&p, tok, sizeof tok, &quoted);
        if (got == 0) {
            break;
        }
        if (got < 0) {
            a_say(bad, bad_size, "An argument is longer than Setup accepts.",
                  "", "", "", "");
            return 1;
        }
        if (tok[0] == '/' && !quoted) {
            for (i = 0; i < sizeof a_switches / sizeof a_switches[0]; i++) {
                if (a_same(tok + 1, a_switches[i].name)) {
                    id = a_switches[i].id;
                    break;
                }
            }
        }
        if (id < 0 && tok[0] == '/' && !quoted && a_prefix(tok + 1, "serial=") &&
            s9x_serial_text(tok + 8, opt->serial_choice,
                            sizeof opt->serial_choice)) {
            id = A_SERIAL;
        }
        /* In quotation marks as a whole, or the folder alone. */
        if (id < 0 && a_prefix(tok, "/dir=")) {
            char folder[S9X_FOLDER_SIZE];

            enum setup_folder_code code = setup_folder_name(tok + 5, folder);

            if (code != FOLDER_TAKEN) {
                a_say(bad, bad_size, setup_folder_sentence(code), "\r\nFolder: ", tok + 5, "", "");
                return 1;
            }
            if (opt->folder[0] == '\0') {
                a_cat(opt->folder, sizeof opt->folder, folder);
            }
            id = A_DIR;
        }
        if (id < 0 && tok[0] == '/' && !quoted) {
            got = rk_parse_switch(&opt->sw, tok);
            if (got == RK_SW_OK) {
                continue;
            }
            if (got != RK_SW_NOT_OURS) {
                a_kinds(got, &opt->sw, tok, bad, bad_size);
                return 1;
            }
        }
        if (id < 0) {
            a_say(bad, bad_size, "The switch ", tok, " is not known.", "", "");
            return 1;
        }
        if (seen & (1UL << id)) {
            if (id == A_YES && !a_same(tok + 1, first_yes)) {
                a_say(bad, bad_size, "The switches /yes and /unattended are "
                      "the same; give only one.", "", "", "", "");
            } else {
                a_say(bad, bad_size, "The switch ",
                      id == A_YES && first_yes[0] == 'u' ? "/unattended" :
                      a_names[id], " is given twice.", "", "");
            }
            return 1;
        }
        seen |= 1UL << id;
        switch (id) {
        case A_LIST: opt->list = 1; break;
        case A_YES:
            opt->yes = 1;
            first_yes[0] = '\0';
            a_cat(first_yes, sizeof first_yes, a_same(tok + 1, "yes") ?
                  "yes" : "unattended");
            break;
        case A_UNINSTALL: opt->uninstall = 1; break;
        case A_UPGRADE: opt->upgrade = 1; break;
        case A_VXDONLY: opt->vxdonly = 1; break;
        case A_PURGE: opt->purge = 1; break;
        case A_NOPAUSE: opt->nopause = 1; break;
        case A_VERIFY: opt->verify = 1; break;
        case A_SERIAL: opt->serial = 1; break;
        case A_DIR: break;
        case A_NOSERIAL: opt->noserial = 1; break;
        case A_UNTRIED: opt->untried_touch = 1; break;
        case A_APPLE: opt->untried_apple = 1; break;
        case A_LOG:
            /* The path is the next word; a switch there means it was left
               out, since no Windows path starts with a slash. */
            got = a_word(&p, tok, sizeof tok, &quoted);
            if (got < 0) {
                a_say(bad, bad_size, "The path after /log is longer than "
                      "Setup accepts.", "", "", "", "");
                return 1;
            }
            if (got == 0 || tok[0] == '\0' || (tok[0] == '/' && !quoted)) {
                a_say(bad, bad_size, "The switch /log needs a path.", "", "",
                      "", "");
                return 1;
            }
            i = 0;
            while (tok[i] != '\0') {
                i++;
            }
            if (i >= log_size || i >= S9X_PATH) {
                a_say(bad, bad_size, "The path after /log is longer than "
                      "Setup accepts.", "", "", "", "");
                return 1;
            }
            for (i = 0; tok[i] != '\0'; i++) {
                log_buf[i] = tok[i];
            }
            log_buf[i] = '\0';
            opt->log_path = log_buf;
            break;
        }
    }
    if (rk_switches_finish(&opt->sw) != RK_SW_OK) {
        a_say(bad, bad_size, "A device kind is both in /ADD: and in /DROP:.",
              "", "", "", "");
        return 1;
    }
    if (opt->serial == 1 && (opt->sw.drop & RK_BIT(RK_K_TOUCH))) {
        a_say(bad, bad_size, "The switches ", "/serial=", " and ", "/DROP:",
              " cannot be used together.");
        return 1;
    }
    seen |= (opt->sw.seen_add ? 1UL << A_ADD : 0UL) |
            (opt->sw.seen_drop ? 1UL << A_DROP : 0UL);
    for (i = 0; i < sizeof a_conflicts / sizeof a_conflicts[0]; i++) {
        unsigned long pair = (1UL << a_conflicts[i][0]) |
                             (1UL << a_conflicts[i][1]);

        if ((seen & pair) == pair) {
            a_say(bad, bad_size, "The switches ", a_names[a_conflicts[i][0]],
                  " and ", a_names[a_conflicts[i][1]],
                  " cannot be used together.");
            return 1;
        }
    }
    /* /purge goes with a removal, of everything or of the parts the kinds
       left out no longer need (record 0011 section 3.5.8). */
    if (opt->purge && !opt->uninstall && !opt->sw.seen_drop) {
        a_say(bad, bad_size, "The switch /purge needs /uninstall or "
              "/DROP:.", "", "", "", "");
        return 1;
    }
    if (opt->list) {
        opt->yes = 0;
        opt->log_path = 0;
    }
    return 0;
}
