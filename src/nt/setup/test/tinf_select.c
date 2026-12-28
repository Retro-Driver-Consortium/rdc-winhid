/* SPDX-License-Identifier: GPL-2.0-or-later */
/* s5-link: test/fakeinf.c test/fakeinf_select.c portinf_select.c portinf_api.c portinf_logic.c */
/* s5-tests: s5_instance_restore s5_binding_snapshot s5_selectors_ps2 s5_selectors_smb s5_selectors_hidi s5_selectors_pad s5_select_unreadable s5_select_handles */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include "../portinf_api.h"
#include "../portinf_x86.h"
#include "../setupreal.h"
#include "fakeinf.h"

/* Host fixture of portinf_select.c (record 0011, section 7.6.8 item 3) over the fake PnP and SetupAPI world. Every test checks
 * that no device set, registry key or INF handle stays open. */

int fakesel_world(const char *, unsigned long, unsigned long, struct real_system *);
int fakesel_stock(const char *, int, const char *, int);
void fakesel_bad_property(unsigned, DWORD, int);
void fakesel_filter_value(DWORD, DWORD);
int x86_identity_match(const struct x86_instance *, const struct x86_instance *);

#define TRUNCATED 1
#define MISTYPED 2

static int errors;
static const char *current;
static char root[MAX_PATH], package[MAX_PATH];
static struct real_system r;
static struct x86_state st;
#define CHECK(e) do { if (!(e)) { ++errors; printf("%s FAIL %d\n", current, __LINE__); } } while (0)

#define MOUSE "{4D36E96F-E325-11CE-BFC1-08002BE10318}"
#define KEYBOARD "{4D36E96B-E325-11CE-BFC1-08002BE10318}"
#define SYSTEM "{4D36E97D-E325-11CE-BFC1-08002BE10318}"
#define HIDCLASS "{745A17A0-74D3-11D0-B6FE-00A0C90F57DA}"

/* The rows infsetup.c defines in production. */
const struct x86_package x86_packages[X86_ROLE_COUNT] = {
    { X86_PS2, CMP_PS2, "RDCPS2.INF", "rdcps2.cat", "rdcps2.sys", "RDCPS2.Mouse", NULL,
      X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_SMB, CMP_SMB, "RDCSMB.INF", "rdcsmb.cat", "rdcsmb.sys", "RDCSMB.Install", NULL,
      X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_SMOU, CMP_SMB, "RDCSMOU.INF", "rdcsmou.cat", "rdcsmb.sys", "RDCSMOU.Install",
      "RDCSMB\\Mouse", X86_SMB, 0x500, 0xffff },
    { X86_HIDI, CMP_HIDI, "RDCHIDI.INF", "rdchidi.cat", "rdchidi.sys", "RDCHIDI.Install",
      "PLATI2C\\HID", X86_ROLE_COUNT, 0x500, 0xffff },
    { X86_HIDK, CMP_HIDI, "RDCHIDK.INF", "rdchidk.cat", "rdchidi.sys", "RDCHIDK.Install",
      "RDCHIDI\\Keyboard", X86_HIDI, 0x500, 0xffff },
    { X86_HIDM, CMP_HIDI, "RDCHIDM.INF", "rdchidm.cat", "rdchidi.sys", "RDCHIDM.Install",
      "RDCHIDI\\Mouse", X86_HIDI, 0x500, 0xffff },
    { X86_PAD2, SETUP_CMP_PAD, "RDCUPAD2.INF", "rdcupad2.cat", "rdcupad.sys", "RDCUPAD", NULL,
      X86_ROLE_COUNT, 0x500, 0x500 },
    { X86_PADX, SETUP_CMP_PAD, "RDCUPADX.INF", "rdcupadx.cat", "rdcupad.sys", "RDCUPAD", NULL,
      X86_ROLE_COUNT, 0x501, 0xffff }
};

/* Devices of the base world. */
static int HAL, PCI, KBD, MOU, SMB, SMOU, I2C, HID, HK, HM, USBC, HUB;

static int closed(void)
{
    return !fakeinf.open_lists && !fakeinf.open_keys && !fakeinf.open_infs;
}

static void service(int device, const char *name)
{
    strcpy(fakeinf.device[device].service, name);
}

/* A Windows XP (or other row) system with a PS/2 mouse and keyboard, an
 * SMBus function with its mouse child, a platform I2C function with an
 * RDCHIDI parent and keyboard and mouse children, and a USB controller. */
static void world(unsigned long major, unsigned long minor)
{
    CHECK(fakesel_world(root, major, minor, &r));
    memset(&st, 0, sizeof(st));
    st.r = &r;
    fakeinf_class(MOUSE, "mouclass", "");
    fakeinf_class(KEYBOARD, "kbdclass", "");
    fakeinf_class(SYSTEM, "", "");
    fakeinf_class(HIDCLASS, "", "");
    HAL = fakeinf_device("ACPI_HAL\\PNP0C08\\0", -1, "ACPI_HAL\\PNP0C08|*PNP0C08", "", SYSTEM, 1);
    PCI = fakeinf_device("ACPI\\PNP0A03\\0", HAL, "ACPI\\PNP0A03|*PNP0A03", "", SYSTEM, 1);
    KBD = fakeinf_device("ACPI\\PNP0303\\4&1&0", PCI, "ACPI\\PNP0303|*PNP0303", "", KEYBOARD, 1);
    service(KBD, "i8042prt");
    fakeinf_driver_key(KBD, "keyboard.inf", "STANDARD_Inst", "*pnp0303", "5.1.2600.0", "Microsoft");
    MOU = fakeinf_device("ACPI\\PNP0F13\\4&1&0", PCI, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 1);
    service(MOU, "i8042prt");
    fakeinf_driver_key(MOU, "msmouse.inf", "PS2_Inst", "*pnp0f13", "5.1.2600.0", "Microsoft");
    SMB = fakeinf_device("PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&1&FB", PCI,
                         "PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02|PCI\\VEN_8086&DEV_24D3",
                         "PCI\\VEN_8086&DEV_24D3&CC_0C0500|PCI\\VEN_8086&DEV_24D3&CC_0C05|"
                         "PCI\\VEN_8086|PCI\\CC_0C0500|PCI\\CC_0C05", SYSTEM, 1);
    SMOU = fakeinf_device("RDCSMB\\MOUSE\\1", SMB, "RDCSMB\\Mouse", "", MOUSE, 1);
    I2C = fakeinf_device("PCI\\VEN_8086&DEV_9D61&SUBSYS_00000000&REV_21\\3&1&A8", PCI,
                         "PCI\\VEN_8086&DEV_9D61&SUBSYS_00000000&REV_21|PCI\\VEN_8086&DEV_9D61",
                         "PCI\\CC_118000|PCI\\CC_1180", SYSTEM, 1);
    HID = fakeinf_device("PLATI2C\\HID\\1", I2C, "PLATI2C\\HID", "", HIDCLASS, 1);
    HK = fakeinf_device("RDCHIDI\\KEYBOARD\\1", HID, "RDCHIDI\\Keyboard", "", KEYBOARD, 1);
    HM = fakeinf_device("RDCHIDI\\MOUSE\\1", HID, "RDCHIDI\\Mouse", "", MOUSE, 1);
    USBC = fakeinf_device("PCI\\VEN_8086&DEV_24C2&SUBSYS_00000000&REV_02\\3&1&E8", PCI,
                          "PCI\\VEN_8086&DEV_24C2", "PCI\\CC_0C0300|PCI\\CC_0C03", "", 1);
    HUB = fakeinf_device("USB\\ROOT_HUB\\4&1&0", USBC, "USB\\ROOT_HUB", "", "", 1);
}

static int pad(const char *id, const char *vid_pid, int present)
{
    char hardware[256];
    sprintf(hardware, "%s&REV_0100|%s", vid_pid, vid_pid);
    return fakeinf_device(id, HUB, hardware, "USB\\Class_FF", HIDCLASS, present);
}

/* --- identity ---------------------------------------------------------- */

static void s5_instance_restore(void)
{
    struct x86_instance saved, now, other;
    static const char chain[] = "PLATI2C\\HID\\1\0PCI\\VEN_8086&DEV_9D61&SUBSYS_00000000&REV_21\\3&1&A8\0"
                                "ACPI\\PNP0A03\\0\0ACPI_HAL\\PNP0C08\\0\0HTREE\\ROOT\\0\0";
    int twin, ghost, hid2;
    world(5, 1);
    twin = fakeinf_device("ACPI\\PNP0F13\\4&2&0", PCI, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 1);
    ghost = fakeinf_device("ACPI\\PNP0F13\\4&3&0", PCI, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 0);
    /* Same hardware ID on two instances: the exact ID decides, without case. */
    CHECK(x86_identity(&st, "ACPI\\PNP0F13\\4&1&0", &saved) == PORT_OK);
    CHECK(x86_identity(&st, "acpi\\pnp0f13\\4&2&0", &other) == PORT_OK);
    CHECK(!strcmp(other.id, "ACPI\\PNP0F13\\4&2&0") && other.presence == INF_PRESENT);
    CHECK(saved.hardware_len == other.hardware_len &&
          !memcmp(saved.hardware, other.hardware, saved.hardware_len));
    CHECK(!x86_identity_match(&saved, &other));
    CHECK(x86_identity(&st, "Acpi\\Pnp0f13\\4&1&0", &now) == PORT_OK && x86_identity_match(&saved, &now));
    CHECK(!strcmp(saved.class_guid, MOUSE) && saved.cm_status == 0xA && !saved.cm_problem);
    /* Mixed present and ghost: the ghost keeps its own identity. */
    CHECK(x86_identity(&st, "ACPI\\PNP0F13\\4&3&0", &other) == PORT_OK);
    CHECK(other.presence == INF_NONPRESENT && !x86_identity_match(&saved, &other));
    (void)twin;
    (void)ghost;
    /* An instance that is gone is a qualified absence. */
    CHECK(x86_identity(&st, "ROOT\\GONE\\0000", &other) == PORT_NO_CHANGE);
    CHECK(!strcmp(other.id, "ROOT\\GONE\\0000") && !other.hardware_len);
    /* The parent chain runs to the root devnode. */
    CHECK(x86_identity(&st, "RDCHIDI\\MOUSE\\1", &saved) == PORT_OK);
    CHECK(!memcmp(saved.parents, chain, sizeof(chain)));
    /* Swapped parent: same ID, same hardware ID, other function. */
    hid2 = fakeinf_device("PLATI2C\\HID\\2", I2C, "PLATI2C\\HID", "", HIDCLASS, 1);
    fakeinf.device[HM].parent = (unsigned)hid2 + 1;
    CHECK(x86_identity(&st, "RDCHIDI\\MOUSE\\1", &now) == PORT_OK);
    CHECK(!x86_identity_match(&saved, &now));
    fakeinf.device[HM].parent = (unsigned)HID + 1;
    CHECK(x86_identity(&st, "RDCHIDI\\MOUSE\\1", &now) == PORT_OK && x86_identity_match(&saved, &now));
    /* Swapped collection: the instance now reports the keyboard ID. */
    CHECK(x86_identity(&st, "RDCHIDI\\KEYBOARD\\1", &saved) == PORT_OK);
    memcpy(fakeinf.device[HK].hardware, "RDCHIDI\\Mouse\0", 15);
    fakeinf.device[HK].hardware_len = 15;
    CHECK(x86_identity(&st, "RDCHIDI\\KEYBOARD\\1", &now) == PORT_OK);
    CHECK(!x86_identity_match(&saved, &now));
    /* Saved present, now a ghost: not the same durable identity. */
    CHECK(x86_identity(&st, "ACPI\\PNP0F13\\4&1&0", &saved) == PORT_OK);
    fakeinf.device[MOU].present = 0;
    CHECK(x86_identity(&st, "ACPI\\PNP0F13\\4&1&0", &now) == PORT_OK);
    CHECK(now.presence == INF_NONPRESENT && !x86_identity_match(&saved, &now));
    CHECK(closed());
}

static void s5_binding_snapshot(void)
{
    struct x86_binding b;
    world(5, 1);
    fakeinf_device_filters(MOU, 1, "RDCPS2");
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_OK);
    CHECK(!strcmp(b.inf_path, "msmouse.inf") && !strcmp(b.section, "PS2_Inst"));
    CHECK(!strcmp(b.matching_id, "*pnp0f13") && !strcmp(b.provider, "Microsoft"));
    CHECK(b.version_high == 0x50001UL && b.version_low == (2600UL << 16));
    CHECK(!strcmp(b.service, "i8042prt") && !b.unbound);
    CHECK(b.upper_present && b.upper_len == 8 && !memcmp(b.upper, "RDCPS2\0", 8));
    CHECK(!b.lower_present && !b.lower_len);
    /* A function without a driver key is recorded unbound. */
    CHECK(x86_binding_read(&st, "PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&1&FB", &b) == PORT_OK);
    CHECK(b.unbound && !b.inf_path[0] && !b.service[0]);
    /* A service without a driver key is no unbound state. */
    service(SMB, "other");
    CHECK(x86_binding_read(&st, "PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&1&FB", &b) ==
          PORT_CONFLICT);
    service(SMB, "");
    /* The section and its decoration stay apart: the driver node of a
     * restore reports only the section. */
    fakeinf_driver_key(MOU, "oem7.inf", "RDCPS2.Mouse.NT", "*pnp0f13", "1.0.0.1", "RDC");
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_OK);
    CHECK(!strcmp(b.section, "RDCPS2.Mouse") && !strcmp(b.extension, ".NT"));
    fakeinf_driver_key(MOU, "msmouse.inf", "PS2_Inst", "*pnp0f13", "5.1.2600.0", "Microsoft");
    /* A filter value that is no string list is unreadable. */
    fakeinf.device[MOU].upper_len = 7;
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT);
    fakeinf.device[MOU].upper_len = 8;
    /* Malformed or missing driver values block. */
    fakeinf_driver_key(MOU, "msmouse.inf", "PS2_Inst", "*pnp0f13", "5.1.2600", "Microsoft");
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT && !b.inf_path[0]);
    fakeinf_driver_key(MOU, "msmouse.inf", "PS2_Inst", "*pnp0f13", "5.1.2600.0", "");
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT);
    fakeinf_driver_key(MOU, "..\\msmouse.inf", "PS2_Inst", "*pnp0f13", "5.1.2600.0", "Microsoft");
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT);
    CHECK(closed());
}

/* --- selectors --------------------------------------------------------- */

static void s5_selectors_ps2(void)
{
    struct x86_instance out;
    int usb, twin;
    world(5, 1);
    usb = pad("USB\\VID_046D&PID_C077\\5&1&1", "USB\\VID_046D&PID_C077", 1);
    service(usb, "mouhid");
    strcpy(fakeinf.device[usb].class_guid, MOUSE);
    fakeinf_device("ACPI\\PNP0F13\\4&9&0", PCI, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 0);
    service((int)fakeinf.devices - 1, "i8042prt");
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_OK);
    CHECK(!strcmp(out.id, "ACPI\\PNP0F13\\4&1&0") && out.presence == INF_PRESENT);
    CHECK((st.selected & (1u << X86_PS2)) && !strcmp(st.selection[X86_PS2].id, out.id));
    CHECK(x86_select(&st, X86_PS2, &out, &out) == PORT_CONFLICT && !(st.selected & 1u));
    /* The binding does not take part: any driver on the exact mouse is
     * read and answered for by the caller. */
    fakeinf_driver_key(MOU, "oem7.inf", "SynPS2.NT", "*pnp0f13", "1.0.0.1", "Synaptics");
    fakeinf_device_filters(MOU, 1, "SynTP");
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_OK);
    fakeinf_driver_key(MOU, NULL, NULL, NULL, NULL, NULL);
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_OK);
    /* Two present i8042prt mice are ambiguous. */
    twin = fakeinf_device("ACPI\\PNP0F13\\4&2&0", PCI, "ACPI\\PNP0F13|*PNP0F13", "", MOUSE, 1);
    service(twin, "i8042prt");
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_CONFLICT && !(st.selected & 1u));
    fakeinf.device[twin].present = 0;
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_OK);
    /* No i8042prt mouse at all is no selection. */
    fakeinf.device[MOU].present = 0;
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_CONFLICT);
    CHECK(closed());
}

static void s5_selectors_smb(void)
{
    struct x86_instance smb, out;
    int ghost, second;
    world(5, 1);
    ghost = fakeinf_device("PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&2&FB", PCI,
                           "PCI\\VEN_8086&DEV_24D3", "PCI\\CC_0C05", SYSTEM, 0);
    /* The child before its parent is selected holds. */
    CHECK(x86_identity(&st, "PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&1&FB", &smb) == PORT_OK);
    CHECK(x86_select(&st, X86_SMOU, &smb, &out) == PORT_CONFLICT);
    CHECK(x86_select(&st, X86_SMB, NULL, &smb) == PORT_OK);
    CHECK(!strcmp(smb.id, "PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&1&FB"));
    CHECK(x86_select(&st, X86_SMB, &smb, &out) == PORT_CONFLICT);
    /* A refused parent selection withdraws the earlier one. */
    CHECK(x86_select(&st, X86_SMOU, &smb, &out) == PORT_CONFLICT);
    CHECK(x86_select(&st, X86_SMB, NULL, &smb) == PORT_OK);
    CHECK(x86_select(&st, X86_SMOU, &smb, &out) == PORT_OK && !strcmp(out.id, "RDCSMB\\MOUSE\\1"));
    CHECK(st.selected == ((1u << X86_SMB) | (1u << X86_SMOU)));
    CHECK(x86_select(&st, X86_SMOU, NULL, &out) == PORT_CONFLICT);
    /* A mouse child of another function is not this one's. */
    fakeinf.device[SMOU].parent = (unsigned)ghost + 1;
    CHECK(x86_select(&st, X86_SMOU, &smb, &out) == PORT_CONFLICT);
    fakeinf.device[SMOU].parent = (unsigned)SMB + 1;
    /* A second present SMBus function is ambiguous; the generic class
     * ID alone qualifies a function. */
    second = fakeinf_device("PCI\\VEN_1022&DEV_780B\\3&1&A0", PCI, "PCI\\VEN_1022&DEV_780B",
                            "PCI\\CC_0C05", SYSTEM, 1);
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_CONFLICT && !(st.selected & (1u << X86_SMB)));
    fakeinf.device[SMB].present = 0;
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_OK && !strcmp(out.id, "PCI\\VEN_1022&DEV_780B\\3&1&A0"));
    fakeinf.device[second].present = 0;
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_CONFLICT);
    CHECK(closed());
}

static void s5_selectors_hidi(void)
{
    struct x86_instance bus, hidi, out, stale;
    int other_bus, other_hid, hid2;
    world(5, 1);
    other_bus = fakeinf_device("PCI\\VEN_8086&DEV_9D60\\3&1&A9", PCI, "PCI\\VEN_8086&DEV_9D60",
                               "PCI\\CC_118000", SYSTEM, 1);
    other_hid = fakeinf_device("PLATI2C\\HID\\7", other_bus, "PLATI2C\\HID", "", HIDCLASS, 1);
    CHECK(x86_identity(&st, "PCI\\VEN_8086&DEV_9D61&SUBSYS_00000000&REV_21\\3&1&A8", &bus) == PORT_OK);
    CHECK(x86_select(&st, X86_HIDI, NULL, &hidi) == PORT_CONFLICT);
    CHECK(x86_select(&st, X86_HIDI, &bus, &hidi) == PORT_OK && !strcmp(hidi.id, "PLATI2C\\HID\\1"));
    CHECK(x86_select(&st, X86_HIDK, &hidi, &out) == PORT_OK && !strcmp(out.id, "RDCHIDI\\KEYBOARD\\1"));
    CHECK(x86_select(&st, X86_HIDM, &hidi, &out) == PORT_OK && !strcmp(out.id, "RDCHIDI\\MOUSE\\1"));
    /* A stale or unverified parent holds the child. */
    stale = hidi;
    stale.hardware[0] = 'p';
    CHECK(x86_select(&st, X86_HIDM, &stale, &out) == PORT_CONFLICT);
    stale = bus;
    stale.parents[0] = 'X';
    CHECK(x86_select(&st, X86_HIDI, &stale, &out) == PORT_CONFLICT);
    CHECK(x86_select(&st, X86_HIDI, &bus, &hidi) == PORT_OK);
    /* Swapped parent: the mouse child under another function. */
    fakeinf.device[HM].parent = (unsigned)other_hid + 1;
    CHECK(x86_select(&st, X86_HIDM, &hidi, &out) == PORT_CONFLICT && !(st.selected & (1u << X86_HIDM)));
    fakeinf.device[HM].parent = (unsigned)HID + 1;
    /* Two PLATI2C\HID under the verified parent are ambiguous. */
    hid2 = fakeinf_device("PLATI2C\\HID\\2", I2C, "PLATI2C\\HID", "", HIDCLASS, 1);
    CHECK(x86_select(&st, X86_HIDI, &bus, &out) == PORT_CONFLICT);
    fakeinf.device[hid2].present = 0;
    CHECK(x86_select(&st, X86_HIDI, &bus, &out) == PORT_OK);
    /* A parent that is gone holds. */
    fakeinf.device[I2C].present = 0;
    CHECK(x86_select(&st, X86_HIDI, &bus, &out) == PORT_CONFLICT);
    CHECK(closed());
}

static const char pad2_head[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=HIDClass\r\n"
    "Provider=%Provider%\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Provider%=Models,";
static const char pad2_tail[] =
    "\r\n"
    "\r\n"
    "[Models]\r\n"
    "%X360%=RDCUPAD,USB\\VID_045E&PID_028E\r\n"
    "%GIP%=RDCUPAD,USB\\VID_045E&PID_02D1\r\n"
    "\r\n"
    "[Models.NTx86.5.1]\r\n"
    "\r\n"
    "[Models.NTamd64.5.2]\r\n"
    "\r\n"
    "[RDCUPAD.NT]\r\n"
    "Include=input.inf\r\n"
    "Needs=HID_Inst.NT\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Provider=\"RDC\"\r\n"
    "X360=\"Xbox 360 pad (RDC)\"\r\n"
    "GIP=\"Xbox One pad (RDC)\"\r\n";

static const char padx_head[] =
    "[Version]\r\n"
    "Signature=\"$Windows NT$\"\r\n"
    "Class=HIDClass\r\n"
    "Provider=%Provider%\r\n"
    "\r\n"
    "[Manufacturer]\r\n"
    "%Provider%=Models,";
static const char padx_tail[] =
    "\r\n"
    "[Models.NTamd64]\r\n"
    "%GIP%=RDCUPAD,USB\\VID_045E&PID_028E\r\n"
    "\r\n"
    "[Models.NT.5.1]\r\n"
    "%GIP%=RDCUPAD,USB\\VID_045E&PID_028E\r\n"
    "\r\n"
    "[Models.NTx86.5.1]\r\n"
    "%GIP%=RDCUPAD,USB\\VID_045E&PID_0B00\r\n"
    "\r\n"
    "[Strings]\r\n"
    "Provider=\"RDC\"\r\n"
    "GIP=\"Xbox One pad (RDC)\"\r\n";

/* RDCUPAD2.INF with the given decorations. */
static void write_pad2(const char *decorations)
{
    char path[MAX_PATH], text[4096];
    sprintf(text, "%s%s%s", pad2_head, decorations, pad2_tail);
    sprintf(path, "%s\\RDCUPAD2.INF", package);
    CHECK(fakeinf_write_file(path, text));
}

/* RDCUPADX.INF with the given decorations and [Models.NTx86] lines. */
static void write_padx(const char *decorations, const char *lines)
{
    char path[MAX_PATH], text[4096];
    sprintf(text, "%s%s\r\n\r\n[Models.NTx86]\r\n%s%s", padx_head, decorations, lines, padx_tail);
    sprintf(path, "%s\\RDCUPADX.INF", package);
    CHECK(fakeinf_write_file(path, text));
}

static const char padx_lines[] =
    "%GIP%=RDCUPAD,USB\\VID_045E&PID_02D1\r\n"
    "%GIP%=RDCUPAD,usb\\vid_045e&pid_0b12,USB\\Class_58\r\n";

static int has_pad(const struct x86_instance *pads, unsigned n, const char *id)
{
    unsigned i;
    for (i = 0; i < n; ++i)
        if (!strcmp(pads[i].id, id))
            return 1;
    return 0;
}

static void s5_selectors_pad(void)
{
    struct x86_instance pads[X86_PAD_LIMIT];
    char id[64];
    unsigned n = 99, i, faults = 0;
    world(5, 1);
    write_pad2("NTx86.5.1,NTamd64.5.2");
    write_padx("NTx86,NTamd64", padx_lines);
    /* No pad present is success with none. */
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && !n);
    pad("USB\\VID_045E&PID_02D1\\SER1", "USB\\VID_045E&PID_02D1", 1);
    pad("USB\\VID_045E&PID_028E\\SER2", "USB\\VID_045E&PID_028E", 1);
    pad("USB\\VID_045E&PID_0B12\\SER3", "USB\\VID_045E&PID_0B12", 1);
    pad("USB\\VID_045E&PID_02D1\\SER4", "USB\\VID_045E&PID_02D1", 0);
    /* XP reads Models.NTx86 of RDCUPADX.INF: the 360 pad and the ghost
     * are not selected, an ID differing only in case is. */
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && n == 2);
    CHECK(has_pad(pads, n, "USB\\VID_045E&PID_02D1\\SER1") && has_pad(pads, n, "USB\\VID_045E&PID_0B12\\SER3"));
    CHECK(st.pad_count == 2 && !strcmp(st.pads[0].id, pads[0].id) && !st.selected);
    CHECK(x86_select_pads(&st, X86_PAD2, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT && !n);
    CHECK(!st.pad_count);
    /* Windows 2000 reads the undecorated [Models] of RDCUPAD2.INF. */
    r.os_minor = 0;
    fakeinf.os_minor = 0;
    CHECK(x86_select_pads(&st, X86_PAD2, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && n == 2);
    CHECK(has_pad(pads, n, "USB\\VID_045E&PID_02D1\\SER1") && has_pad(pads, n, "USB\\VID_045E&PID_028E\\SER2"));
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    /* It ignores a decoration that later systems would apply. */
    write_pad2("NTx86");
    CHECK(x86_select_pads(&st, X86_PAD2, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && n == 2);
    write_pad2("NTx86.5.1,NTamd64.5.2");
    r.os_minor = 1;
    fakeinf.os_minor = 1;
    /* The role's system range decides, not only what its INF lists. */
    write_pad2("NTamd64.5.2");
    CHECK(x86_select_pads(&st, X86_PAD2, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    write_pad2("NTx86.5.1,NTamd64.5.2");
    /* A decoration at least as specific as every other wins; incomparable
     * best decorations hold. */
    write_padx("NTx86.5.1,NTx86,NTamd64", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && !n);
    write_padx("NTx86,NT.5.1", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    write_padx("NTx86,NTx86", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    write_padx("NTx86.5.1.1.2", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    /* A server's section is not for a workstation. */
    write_padx("NTx86,NTx86.5.1.3", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && n == 2);
    /* The workstation's wins, and its models section is missing here. */
    write_padx("NTx86,NTx86.5.1.1", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    write_padx("NTamd64", padx_lines);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    /* Unreadable models lines hold. */
    write_padx("NTx86,NTamd64", "%GIP%=RDCUPAD\r\n");
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    write_padx("NTx86,NTamd64", "%GIP%=OTHER,USB\\VID_045E&PID_02D1\r\n");
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    write_padx("NTx86,NTamd64", padx_lines);
    fakeinf.ordinal = fakeinf.traced = 0;
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && n == 2);
    /* A failure of any single field read holds. */
    for (i = 0; (i = fakeinf_trace_find("SetupGetStringFieldA", i + 1)) != 0;) {
        fakeinf.fault_at = i;
        fakeinf.fault_error = ERROR_GEN_FAILURE;
        fakeinf.ordinal = fakeinf.traced = 0;
        CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT && !n);
        fakeinf.fault_at = 0;
        fakeinf.ordinal = fakeinf.traced = 0;
        CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK && n == 2);
        ++faults;
    }
    CHECK(faults > 6);
    fakeinf.fault_at = 0;
    CHECK(x86_select_pads(&st, X86_PADX, "", pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT);
    /* More pads than the limit hold the component. */
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, 1, &n) == PORT_CONFLICT && !n);
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT + 1, &n) == PORT_CONFLICT);
    for (i = 0; i < X86_PAD_LIMIT - 1; ++i) {
        sprintf(id, "USB\\VID_045E&PID_02D1\\PAD%u", i);
        pad(id, "USB\\VID_045E&PID_02D1", 1);
    }
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_CONFLICT && !n);
    fakeinf.device[fakeinf.devices - 1].present = 0;
    CHECK(x86_select_pads(&st, X86_PADX, package, pads, X86_PAD_LIMIT, &n) == PORT_OK);
    CHECK(n == X86_PAD_LIMIT && st.pad_count == X86_PAD_LIMIT);
    CHECK(closed());
}

static void s5_select_unreadable(void)
{
    struct x86_instance out, again;
    struct x86_binding b;
    int deep, i;
    char id[128];
    /* Truncated or mistyped ID lists block the instance and the role. */
    world(5, 1);
    fakesel_bad_property((unsigned)SMB, SPDRP_COMPATIBLEIDS, TRUNCATED);
    CHECK(x86_identity(&st, "PCI\\VEN_8086&DEV_24D3&SUBSYS_00000000&REV_02\\3&1&FB", &out) == PORT_CONFLICT);
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_CONFLICT && !out.id[0]);
    world(5, 1);
    fakesel_bad_property((unsigned)SMB, SPDRP_HARDWAREID, MISTYPED);
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_CONFLICT);
    /* An unreadable class on any device could be the PS/2 mouse. */
    world(5, 1);
    fakesel_bad_property((unsigned)USBC, SPDRP_CLASSGUID, TRUNCATED);
    CHECK(x86_select(&st, X86_PS2, NULL, &out) == PORT_CONFLICT);
    world(5, 1);
    fakesel_bad_property((unsigned)MOU, SPDRP_SERVICE, MISTYPED);
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT);
    /* A filter list well over one driver's is read whole; one longer than
     * Setup holds is truncated evidence. */
    world(5, 1);
    {
        static char many[1600];
        many[0] = 0;
        for (i = 0; i < 20; ++i)
            sprintf(many + strlen(many), "%sfilterdriver%02d", i ? "|" : "", i);
        fakeinf_device_filters(MOU, 1, many);
        CHECK(fakeinf.device[MOU].upper_len > SETUP_DATA);
        CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_OK &&
              b.upper_len == fakeinf.device[MOU].upper_len);
        for (i = 20; i < 80; ++i)
            sprintf(many + strlen(many), "|filterdriver%02d", i);
        fakeinf_device_filters(MOU, 1, many);
        CHECK(fakeinf.device[MOU].upper_len > X86_FILTERS);
        CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT);
    }
    /* A filter value that is there and that SetupAPI cannot give is not an
     * absent one, and an empty list is. */
    world(5, 1);
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_OK && !b.upper_present);
    fakesel_filter_value(REG_MULTI_SZ, 2);
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_OK && !b.upper_present);
    fakesel_filter_value(REG_MULTI_SZ, 9);
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT);
    fakesel_filter_value(REG_BINARY, 1);
    CHECK(x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &b) == PORT_CONFLICT && closed());
    /* A parent chain longer than the identity holds. */
    world(5, 1);
    deep = HM;
    for (i = 0; i < 12; ++i) {
        sprintf(id, "RDCHIDI\\DEEP_CHAIN_LEVEL_%02d\\0000", i);
        deep = fakeinf_device(id, deep, "RDCHIDI\\Deep", "", MOUSE, 1);
    }
    /* Room for a device behind five hubs, which has a dozen parents. */
    CHECK(x86_identity(&st, id, &out) == PORT_OK);
    /* And the same device is known again by all of them. */
    CHECK(x86_identity(&st, id, &again) == PORT_OK && x86_identity_match(&out, &again));
    for (deep = 0; deep < X86_CHAIN - 1 && (again.parents[deep + 1] || again.parents[deep]); ++deep)
        ;
    CHECK(deep > SETUP_ROOT);
    if (deep <= SETUP_ROOT)
        return;                                 /* nothing was read */
    again.parents[deep - 1] ^= 1;
    CHECK(!x86_identity_match(&out, &again));
    world(5, 1);
    deep = HM;
    for (i = 0; i < 12; ++i) {
        sprintf(id, "RDCHIDI\\DEEP_CHAIN_LEVEL_%02d_%070d\\0000", i, 0);
        deep = fakeinf_device(id, deep, "RDCHIDI\\Deep", "", MOUSE, 1);
    }
    CHECK(11 * (strlen(id) + 1) > X86_CHAIN);
    CHECK(x86_identity(&st, id, &out) == PORT_CONFLICT);
    /* A chain that does not reach the root devnode is unresolved. */
    world(5, 1);
    fakeinf.device[0].id[0] = 'X';
    CHECK(x86_identity(&st, "RDCHIDI\\MOUSE\\1", &out) == PORT_CONFLICT);
    /* An unresolved candidate presence holds the role. */
    world(5, 1);
    fakeinf.fault_at = 0;
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_OK);
    fakeinf.fault_at = fakeinf_trace_find("CM_Get_DevNode_Status", 0);
    fakeinf.ordinal = fakeinf.traced = 0;
    CHECK(x86_select(&st, X86_SMB, NULL, &out) == PORT_CONFLICT);
    CHECK(closed());
}

/* --- handle closure under every fault --------------------------------- */

struct reading {
    enum setup_status status[7];
    struct x86_instance instance[4];
    struct x86_binding binding;
    unsigned pads;
};

static void operations(struct reading *o, unsigned fault)
{
    struct x86_instance bus;
    memset(o, 0, sizeof(*o));
    world(5, 1);
    pad("USB\\VID_045E&PID_02D1\\SER1", "USB\\VID_045E&PID_02D1", 1);
    fakeinf_device_filters(KBD, 1, "filter");
    fakeinf.fault_at = fault;
    o->status[0] = x86_select(&st, X86_PS2, NULL, &o->instance[0]);
    o->status[1] = x86_select(&st, X86_SMB, NULL, &o->instance[1]);
    o->status[2] = x86_select(&st, X86_SMOU, &o->instance[1], &o->instance[2]);
    o->status[3] = x86_identity(&st, "PCI\\VEN_8086&DEV_9D61&SUBSYS_00000000&REV_21\\3&1&A8", &bus);
    o->status[4] = x86_select(&st, X86_HIDI, &bus, &o->instance[3]);
    o->status[5] = x86_binding_read(&st, "ACPI\\PNP0F13\\4&1&0", &o->binding);
    o->status[6] = x86_select_pads(&st, X86_PADX, package, st.pads, X86_PAD_LIMIT, &o->pads);
    fakeinf.fault_at = 0;
}

/* Calls whose failure Windows does not report to the caller. */
static int unreported(const char *what)
{
    return !strcmp(what, "SetupCloseInfFile") || !strcmp(what, "RegCloseKey") ||
           !strcmp(what, "SetupDiDestroyDeviceInfoList");
}

/* The calls of the second look at a filter value that SetupAPI did not give:
 * the instance ID and the open of the device's key, call k of the clean run.
 * When one of them fails, SetupAPI's answer stands: a conflict instead would
 * have a rerun or a removal take out the lists that were read. */
static int second_look(const char *const *calls, unsigned n, unsigned k)
{
    if (!strcmp(calls[k - 1], "SetupDiGetDeviceInstanceIdA"))
        return k < n && !strcmp(calls[k], "RegOpenKeyExA");
    return k > 1 && !strcmp(calls[k - 1], "RegOpenKeyExA") &&
           !strcmp(calls[k - 2], "SetupDiGetDeviceInstanceIdA");
}

static void s5_select_handles(void)
{
    static struct reading clean, cut;
    static const char *calls[FAKEINF_TRACE];
    unsigned total, traced, k, i, held;
    const char *what;
    write_pad2("NTx86.5.1,NTamd64.5.2");
    write_padx("NTx86,NTamd64", padx_lines);
    operations(&clean, 0);
    total = fakeinf.ordinal;
    for (i = 0; i < 7; ++i)
        CHECK(clean.status[i] == PORT_OK);
    CHECK(clean.pads == 1 && closed() && total > 100 && total <= FAKEINF_TRACE);
    traced = fakeinf.traced;
    for (i = 0; i < traced; ++i)
        calls[i] = fakeinf.trace[i];
    for (k = 1; k <= total; ++k) {
        operations(&cut, k);
        what = k <= fakeinf.traced && fakeinf.trace[k - 1] ? fakeinf.trace[k - 1] : "";
        if (strcmp(what, "SetupDiDestroyDeviceInfoList"))
            CHECK(closed());
        for (i = 0, held = 0; i < 7; ++i) {
            CHECK(cut.status[i] == PORT_OK || cut.status[i] == PORT_CONFLICT);
            held += cut.status[i] != PORT_OK;
        }
        /* Every reported failure holds an operation, but one of the second
         * look; a cut either holds the operation or reads exactly what the
         * clean run read. */
        CHECK(held || unreported(what) || (k <= traced && second_look(calls, traced, k)));
        if (cut.status[0] == PORT_OK)
            CHECK(!memcmp(&cut.instance[0], &clean.instance[0], sizeof(cut.instance[0])));
        if (cut.status[2] == PORT_OK)
            CHECK(!memcmp(&cut.instance[2], &clean.instance[2], sizeof(cut.instance[2])));
        if (cut.status[4] == PORT_OK)
            CHECK(!memcmp(&cut.instance[3], &clean.instance[3], sizeof(cut.instance[3])));
        if (cut.status[5] == PORT_OK)
            CHECK(!memcmp(&cut.binding, &clean.binding, sizeof(cut.binding)));
        if (cut.status[6] == PORT_OK)
            CHECK(cut.pads == clean.pads);
        if (errors)
            break;
    }
}

static const struct {
    const char *name;
    void (*run)(void);
} tests[] = {
    { "s5_instance_restore", s5_instance_restore },
    { "s5_binding_snapshot", s5_binding_snapshot },
    { "s5_selectors_ps2", s5_selectors_ps2 },
    { "s5_selectors_smb", s5_selectors_smb },
    { "s5_selectors_hidi", s5_selectors_hidi },
    { "s5_selectors_pad", s5_selectors_pad },
    { "s5_select_unreadable", s5_select_unreadable },
    { "s5_select_handles", s5_select_handles }
};

int main(int argc, char **argv)
{
    unsigned i, ran = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!GetCurrentDirectoryA(sizeof(root) - 64, root))
        return 2;
    strcat(root, "\\world");
    CreateDirectoryA(root, NULL);
    sprintf(package, "%s\\nt-x86", root);
    CreateDirectoryA(package, NULL);
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); ++i) {
        int before = errors;
        if (argc > 1 && strcmp(argv[1], tests[i].name))
            continue;
        current = tests[i].name;
        tests[i].run();
        ++ran;
        if (errors == before)
            printf("%s ok\n", tests[i].name);
    }
    if (!ran) {
        printf("no test named %s\n", argc > 1 ? argv[1] : "");
        return 2;
    }
    return errors != 0;
}
