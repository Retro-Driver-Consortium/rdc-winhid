/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_WINSTORE_H
#define RDCH_WINSTORE_H

#include "winapi.h"
#include "storeio.h"
#include "storereg.h"
#include "receipt.h"

#define RDCH_WIN_PATH 260

struct rdch_winfile {
    const struct rdch_winapi *api;
    char directory[RDCH_WIN_PATH], volume_path[RDCH_WIN_PATH];
    unsigned prefix, drive, error, major;
    void *gat, *probe, *stage, *volume;
    int win9x, shared, qualified, captured;
    void *registry;
    struct rdch_reg_gate mutex;
};

/* Supply an absolute canonical path on a local drive, with no drive
 * substitutions or aliases. NT 5 and later resolve its mounted volume.
 * Registry is optional and needed only for paired file/registry writes. */
int rdch_winfile_init(struct rdch_winfile *, const struct rdch_winapi *,
                      const char *,
                      const struct rdch_winapi *registry);
extern const struct rdch_store_ops rdch_winfile_ops;
enum rdch_store_outcome rdch_winfile_apply_result(unsigned);

/* Pass the API table as the rdch_reg_ops context. path.key is relative to
 * HKLM or the full installed \Registry\Machine\... hosted RegistryPath. */
int rdch_winreg_os(const struct rdch_winapi *, struct rdch_reg_os *);
extern const struct rdch_reg_ops rdch_winreg_ops;
/* Derive the shared admission name from the validated install identity.
 * The caller supplies 35 bytes and then opens it with rdch_win_setup_mutex. */
int rdch_win_setup_name(const struct rdch_winapi *, rdch_u32 identity, char name[35]);

/* Under Setup admission, initialize the file context with RDCHID.INI in
 * the validated record directory. Receipt calls share the file barrier
 * implementation and require an idle context. */
extern const struct rdch_receipt_io rdch_winfile_receipts;
struct rdch_winreg_receipt {
    const struct rdch_winapi *api;
    struct rdch_reg_path path;
};
extern const struct rdch_receipt_io rdch_winreg_receipts;

#endif
