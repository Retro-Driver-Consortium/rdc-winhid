/* hostopt.h - the host's option table (hostopt.c) */
#ifndef HOSTOPT_H
#define HOSTOPT_H

void hostopt_parse(const char *s);              /* an option string into the control block bits */
int hostopt_has(const char *s, const char *name);   /* whether the string names an option without a bit */

#ifdef PKG_HID
void hostopt_parse_words(const char *s, u32 *opts, u16 *opts2);
#endif

#endif
