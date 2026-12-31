/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Where a name of the plan or of the table of programs is (record 0050): below
 * the application directory for one that begins with RDCHID\\, wherever that
 * directory is, else below SystemRoot. */
#ifndef RDC_PROGDIR_H
#define RDC_PROGDIR_H
#include "setupreal.h"

static int real_target(const struct real_system *s, const char *name, char *path)
{
    static const char programs[] = "RDCHID\\";
    const char *root = s->system_root;
    unsigned i, n;

    for (i = 0; programs[i] && (programs[i] | 32) == (name[i] | 32); ++i)
        ;
    /* Not from a caller that has no application directory of its own. */
    if (!programs[i] && s->install_dir[0]) {
        root = s->install_dir;
        name += i;
    }
    n = (unsigned)lstrlenA(root);
    if (n < 3 || root[1] != ':' || root[2] != '\\' || n + (unsigned)lstrlenA(name) + 2 > SETUP_ROOT)
        return 0;
    lstrcpyA(path, root);
    if (path[n - 1] != '\\')
        lstrcatA(path, "\\");
    lstrcatA(path, name);
    return 1;
}
#endif
