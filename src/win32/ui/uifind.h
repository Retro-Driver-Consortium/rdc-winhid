/* SPDX-License-Identifier: GPL-2.0-or-later */
/* From what the drivers say to the devices and stores of the window (record
 * 0049, section 5). Nothing is asked here: uireal.c fills the facts. */
#ifndef UIFIND_H
#define UIFIND_H
#include "uistore.h"
#include "rdchstat.h"
#include "rdchlive.h"
#include "../../vxd/vxdslot.h"

/* Who answers: the first seven are enum cal_source. */
enum ui_source_id {
    UF_VXD, UF_PS2, UF_SMB, UF_I2C, UF_TOUCH, UF_TSER, UF_SERIAL, UF_USBPAD, UF_GAMEPAD, UF_COUNT
};
/* RDCHID.VXD's Status and Live ids. */
#define UF_VXD_PS2 1
#define UF_VXD_SMBUS 2
#define UF_VXD_SERIAL (HID_STATUS_I2C_FIRST + HID_STATUS_I2C_SLOTS + 1)

struct ui_brief {               /* a Live row, without what moves */
    rdch_u32 id, generation, flags;
    WORD kind;
    WORD pad;                   /* a joystick's: 1 + the place of its keys in game_key, 0 not known */
};
struct ui_item_seen {           /* a line of List devices */
    rdch_u32 protocol, state, contacts, x_min, x_max, y_min, y_max, width, height;
    char model[UI_NAME];
};
#define UF_ITEMS 16
struct ui_source {
    int there;                  /* its control device answered */
    rdch_u32 caps;
    char release[24];           /* of its file, "" when not known */
    unsigned rows, lives, items;
    struct rdch_st_row row[RDCH_ST_MAX_ROWS];
    struct ui_brief live[RDCH_LV_MAX_ROWS];
    struct ui_item_seen item[UF_ITEMS];
};

#define UF_KEYS 32
struct ui_keys {                /* the class keys of one USB driver's devices */
    unsigned count;
    BYTE over[UF_KEYS];         /* the devnode's own key, after its driver key */
    char path[UF_KEYS][UI_PATH];
};
struct ui_facts {
    struct padset_system system;
    int helper;                 /* RDCHMON.EXE is here */
    int wheel;                  /* RDCWHL.EXE is */
    int foreign;                /* the person at the window is not this program's user */
    int native64;               /* a 64-bit Windows under this program */
    unsigned images;            /* UI_IMAGE_*: installed drivers of Windows NT */
    int usb_pad, usb_touch, game_pad;   /* installed; on 95 to 7 a device is there too */
    /* game_key: a pad that is here has its own key (over) behind its driver key */
    struct ui_keys pad_key, touch_key, game_key;
    struct ui_source source[UF_COUNT];
};

/* A new model and its places; the edits, the marks of what waits and the
 * drivers still to be asked come from before where the store is there again.
 * The stores are not loaded yet. */
void ui_arrange(struct ui_model *, struct ui_places *, const struct ui_facts *);
/* "Touch pad" and so on; UD_KINDS: "A device". */
const char *ui_kind_name(unsigned kind);
/* The service of Windows NT behind a source; "" for none. */
const char *ui_driver_service(unsigned source);
const char *ui_driver_file(unsigned source);
void ui_carry_over(struct ui_model *, const struct ui_model *before);
#endif
