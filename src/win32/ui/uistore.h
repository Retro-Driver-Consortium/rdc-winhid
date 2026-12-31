/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Where each store of the settings window is kept, and how it is read and
 * written (record 0049, section 5). */
#ifndef UISTORE_H
#define UISTORE_H
#include "uimodel.h"

enum ui_root { UR_MACHINE, UR_MACHINE64, UR_USER };

/* The registry and WIN.INI, as the host test replaces them. */
struct ui_registry {
    void *context;
    LONG (*open)(void *, unsigned root, const char *path, REGSAM access, int create, HKEY *key);
    void (*close)(void *, HKEY);
    LONG (*query)(void *, HKEY, const char *name, DWORD *type, BYTE *data, DWORD *size);
    LONG (*set)(void *, HKEY, const char *name, DWORD type, const BYTE *data, DWORD size);
    LONG (*remove)(void *, HKEY, const char *name);
    /* [WinWheel] of WIN.INI. */
    void (*ini_read)(void *, const char *name, const char *missing, char *out, unsigned size);
    int (*ini_write)(void *, const char *name, const char *text);
};
extern const struct ui_registry ui_windows_registry;

/* The driver whose key it is, for a setting that only some of them have. */
#define UI_IMAGE_PS2 1
#define UI_IMAGE_SMB 2
#define UI_IMAGE_HIDI 4
#define UI_IMAGE_TSER 8
#define UI_IMAGE_REST 0x10      /* no driver of these: the program's machine key */
#define UI_IMAGE_ALL 0xff

#define UK_BINARY 1             /* its reader takes four bytes of REG_BINARY too */
#define UK_SERVICE 2            /* ...\Parameters; a missing value may stand one key above */
#define UK_OVER 4               /* its values win over those of the key before it */
#define UK_CREATE 8             /* it is made when it is missing */

#define UI_PATH 260
#define UI_KEYS 96
struct ui_key {
    BYTE root, image, flags;
    char path[UI_PATH];
};
struct ui_places {
    struct ui_key key[UI_KEYS];
    BYTE first[UI_STORES], count[UI_STORES];
    unsigned used;
    int full;                   /* a key found no room: it is not written */
};

/* The next key of the newest store. */
void ui_place_store(struct ui_places *, unsigned store);
int ui_place_key(struct ui_places *, unsigned store, unsigned root, unsigned image, unsigned flags,
                 const char *path);
int ui_place_has(const struct ui_places *, unsigned store, const char *path);
/* The Parameters key of a driver of Windows NT. */
void ui_place_service(struct ui_places *, unsigned store, const char *service, unsigned image,
                      unsigned flags);

/* The names of a serial setting: "COM2 9600 elo". 0: not one the drivers take. */
int ui_serial_read(const char *text, DWORD *port, DWORD *controller, DWORD *baud);
void ui_serial_write(char *out, DWORD port, DWORD controller, DWORD baud);

void ui_store_load(const struct ui_registry *, const struct ui_places *, struct ui_model *,
                   struct ui_store *);
/* Sets store->writable. */
void ui_store_access(const struct ui_registry *, const struct ui_places *, struct ui_model *,
                     struct ui_store *);
LONG ui_store_save(const struct ui_registry *, const struct ui_places *, struct ui_model *,
                   struct ui_store *, unsigned field);
/* The direction's old values, kept beside them until the question is
 * answered: written, or forgotten. */
int ui_store_trial(const struct ui_registry *, const struct ui_places *, struct ui_model *,
                   struct ui_store *, int keep);
/* Puts old values back that a question never answered left: 0 none was
 * there, 1 they are back, -1 one could not be written and stays noted. */
/* 0: no direction is noted; 1: one is; 2: and a key has a mixture. */
int ui_store_noted(const struct ui_registry *, const struct ui_places *, struct ui_model *, struct ui_store *);
int ui_store_recover(const struct ui_registry *, const struct ui_places *, struct ui_model *,
                     struct ui_store *);
#endif
