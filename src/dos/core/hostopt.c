/* hostopt.c - the host's option table. The DEVICE= line tail of the DOS driver (winstor.asm
   copies it, upper cased, to the control block's option string and passes it through
   core_params.rsv[1]) is parsed into the control block bits; the VxD reads the same string
   from the registry Options value or the [PLATDRV] section of SYSTEM.INI (wired later).
   Options: /NOI2C /NOSMB /NOTP /NOPS2 /NOKBC /NORELOC /ALL4G /D /COM1 /S.
   /NOSTICKSCROLL is winhid's own and has no bit in the platform's words: a
   host asks hostopt_has for it on the string that carries its own options. */
#include "core.h"
#include "hostopt.h"

/* the token equals name, case-insensitive, exactly or followed by ':' (its value) */
static int opt_eq(const char *t, const char *name)
{
    while (*name) {
        u8 a = (u8)*t++, b = (u8)*name++;
        if (a >= 'a' && a <= 'z') a -= 0x20;
        if (a != b) return 0;
    }
    return *t == 0 || *t == ':';
}

#define OPT_TOKEN 24

/* the next option of the string without its switch character, cut to the
   buffer; the position after it, NULL at the end */
static const char *next_opt(const char *p, char *tok)
{
    int l = 0;
    while (*p == ' ' || *p == '\t' || *p == ',') p++;
    if (!*p) return NULL;
    if (*p == '/' || *p == '-') p++;
    while (*p && *p != ' ' && *p != '\t' && *p != ',' && l < OPT_TOKEN - 1)
        tok[l++] = *p++;
    tok[l] = 0;
    return p;
}

int hostopt_has(const char *s, const char *name)
{
    char tok[OPT_TOKEN];
    if (!s) return 0;
    while ((s = next_opt(s, tok)) != NULL)
        if (opt_eq(tok, name)) return 1;
    return 0;
}

#ifdef PKG_HID
void hostopt_parse_words(const char *s, u32 *opts, u16 *opts2)
#define HOST_OPTS (*opts)
#define HOST_OPTS2 (*opts2)
#else
void hostopt_parse(const char *s)
#define HOST_OPTS (cb->opts)
#define HOST_OPTS2 (cb->opts2)
#endif
{
    char tok[OPT_TOKEN];
    const char *p = s;
    if (!p) return;
    while ((p = next_opt(p, tok)) != NULL) {
        if (!tok[0]) continue;
#ifdef PKG_HID
        if (opt_eq(tok, "NOHIDI")) HOST_OPTS |= OPT_NOI2C;
#else
        if (opt_eq(tok, "NOI2C")) HOST_OPTS |= OPT_NOI2C;
#endif
        else if (opt_eq(tok, "NOSMB")) HOST_OPTS2 |= OPT2_NOSMB;
        else if (opt_eq(tok, "NOTP")) HOST_OPTS2 |= OPT2_NOTP;
        else if (opt_eq(tok, "NOPS2")) HOST_OPTS2 |= OPT2_NOPS2;
        else if (opt_eq(tok, "NOKBC")) HOST_OPTS |= OPT_NOKBC;
        else if (opt_eq(tok, "NORELOC")) HOST_OPTS2 |= OPT2_NORELOC;
        else if (opt_eq(tok, "ALL4G")) HOST_OPTS2 |= OPT2_ALL4G;
        else if (opt_eq(tok, "D")) HOST_OPTS |= OPT_DEBUG;
        else if (opt_eq(tok, "COM1")) HOST_OPTS |= OPT_COM1;
        else if (opt_eq(tok, "S")) HOST_OPTS |= OPT_SCREEN;
    }
}

#undef HOST_OPTS
#undef HOST_OPTS2

#ifdef PKG_HID
void hostopt_parse(const char *s)
{
    hostopt_parse_words(s, &cb->opts, &cb->opts2);
}
#endif
