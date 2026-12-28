/* winfix.c - host tests for the Windows setup helpers. */
#include <direct.h>
#include <stdio.h>
#include <string.h>
#define WINFIX_TEST
#include "winfix.h"

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static int fail_temp_write, fail_temp_rename;

static int test_fputs(const char *s, FILE *f)
{
    return fail_temp_write ? EOF : fputs(s, f);
}

static int test_rename(const char *from, const char *to)
{
    if (fail_temp_rename && !strcmp(from, "winfix-ios-test\\IOS.$$$"))
        return -1;
    return rename(from, to);
}

#define fputs test_fputs
#define rename test_rename
#include "setupini.h"
#undef rename
#undef fputs

#define SAVESEC "PLATDRV"

static int no_ps2, disable_edits;

static void sys_install(TEXT *t, const char *unused)
{
    (void)unused;
    ini_set(t, "boot", "mouse.drv", "platmou.drv");
}

static void ps2_disable(TEXT *t, const char *unused)
{
    (void)t;
    (void)unused;
    disable_edits++;
}

#include "mouseini.h"

static int ini_value_is(TEXT *t, const char *sec, const char *key, const char *expected)
{
    char value[VMAX];
    return ini_find(t, sec, key, value) >= 0 && !strcmp(value, expected);
}

static void test_ios_safelist(void)
{
    TEXT *t = t_new();

    CHECK(!ios_safelist_remove(t), "leave a missing SafeList alone");
    t_ins(t, t->n, "[sAfElIsT]");
    t_ins(t, t->n, "  PLATDRV.Sys  ; obsolete entry");
    t_ins(t, t->n, "platdrv.sys");
    t_ins(t, t->n, "platdrv.sys.old");
    t_ins(t, t->n, "other.sys");
    t_ins(t, t->n, "; platdrv.sys");
    t_ins(t, t->n, "[Other]");
    t_ins(t, t->n, "platdrv.sys");
    CHECK(ios_safelist_remove(t) && t->n == 6 && !strcmp(t->l[0], "[sAfElIsT]") &&
          !strcmp(t->l[1], "platdrv.sys.old") && !strcmp(t->l[2], "other.sys") &&
          !strcmp(t->l[3], "; platdrv.sys") && !strcmp(t->l[4], "[Other]") &&
          !strcmp(t->l[5], "platdrv.sys"),
          "remove only exact PLATDRV.SYS entries from SafeList");
    CHECK(!ios_safelist_remove(t), "repeated cleanup leaves the file alone");
    t_free(t);
}

static int file_contains(const char *path, const char *expected)
{
    char text[128];
    FILE *f = fopen(path, "rb");
    size_t len;

    if (!f)
        return 0;
    len = fread(text, 1, sizeof(text), f);
    fclose(f);
    return len == strlen(expected) && !memcmp(text, expected, len);
}

static void test_ios_save(void)
{
    static const char dir[] = "winfix-ios-test";
    static const char path[] = "winfix-ios-test\\IOS.INI";
    static const char temp[] = "winfix-ios-test\\IOS.$$$";
    static const char prev[] = "winfix-ios-test\\IOS.~IN";
    static const char original[] = "[SafeList]\r\nplatdrv.sys\r\nother.sys\r\n";
    TEXT *t;
    FILE *f;
    int result = mkdir(dir);

    CHECK(!result, "create the IOS.INI test directory");
    if (result)
        return;
    f = fopen(path, "wb");
    CHECK(f != NULL, "create the original IOS.INI");
    if (f) {
        CHECK(fputs(original, f) != EOF, "write the original IOS.INI");
        CHECK(!fclose(f), "close the original IOS.INI");
    }
    t = t_new();
    t_ins(t, t->n, "[SafeList]");
    t_ins(t, t->n, "platdrv.sys");
    t_ins(t, t->n, "other.sys");
    CHECK(ios_safelist_remove(t), "prepare the SafeList edit");

    fail_temp_write = 1;
    f = fopen(temp, "wb");
    CHECK(f && t_write(t, f) == -1 && file_contains(path, original),
          "IOS.INI: failed temp write keeps the original");
    fail_temp_write = 0;

    f = fopen(temp, "wb");
    CHECK(f && !t_write(t, f), "write and close the temporary IOS.INI");
    fail_temp_rename = 1;
    CHECK(t_replace(path, temp, prev, 1) == -1 && file_contains(path, original),
          "IOS.INI: failed replacement restores the original");
    fail_temp_rename = 0;

    f = fopen(temp, "wb");
    CHECK(f && !t_write(t, f), "write and close temporary IOS.INI for retry");
    CHECK(!t_replace(path, temp, prev, 1) &&
          file_contains(path, "[SafeList]\r\nother.sys\r\n"),
          "IOS.INI: successful replacement publishes the SafeList edit");
    CHECK(!remove(path) && !rmdir(dir), "successful replacement leaves no temporary files");
    t_free(t);
}

static void test_mouse_ini(void)
{
    static const char original[] = "*VMOUSE , MSMOUSE.VXD";
    TEXT *t = t_new();

    t_ins(t, t->n, "[boot]");
    t_ins(t, t->n, "mouse.drv=mouse.drv");
    t_ins(t, t->n, "[386ENH]");
    t_ins(t, t->n, " Mouse = *VMOUSE , MSMOUSE.VXD ");

    no_ps2 = 1;
    w9x_mouse_install(t, NULL);
    no_ps2 = 0;
    CHECK(t->n == 4 && !strcmp(t->l[3], " Mouse = *VMOUSE , MSMOUSE.VXD ") &&
          ini_value_is(t, "boot", "mouse.drv", "mouse.drv") && disable_edits == 1,
          "/NOPS2 skips both mouse edits");

    w9x_mouse_install(t, NULL);
    CHECK(!strcmp(t->l[3], "mouse=*vmd") && ini_value_is(t, "boot", "mouse.drv", "platmou.drv"),
          "PS/2 install rewrites the mixed-case 386Enh key and edits the boot mouse");
    CHECK(ini_value_is(t, SAVESEC, "Old386Mouse", original),
          "save the trimmed 386Enh value with its original spelling");

    w9x_mouse_install(t, NULL);
    CHECK(ini_value_is(t, "386Enh", "mouse", "*vmd") &&
          ini_value_is(t, SAVESEC, "Old386Mouse", original),
          "reinstall keeps *vmd and the original backup");
    ini_set(t, "386Enh", "mouse", "*vmouse, MsMouse.VxD");
    w9x_mouse_install(t, NULL);
    CHECK(ini_value_is(t, "386Enh", "mouse", "*vmd") &&
          ini_value_is(t, SAVESEC, "Old386Mouse", original),
          "reinstall over MSMOUSE keeps the original backup");

    t_set(t, 3, " Mouse = *VMD ");
    vmouse_remove(t, NULL);
    CHECK(ini_value_is(t, "386Enh", "mouse", original),
          "uninstall restores the saved value through the mixed-case section and key");
    t_set(t, 3, " Mouse = *vmouse, MsMouse.VxD ");
    vmouse_remove(t, NULL);
    CHECK(!strcmp(t->l[3], " Mouse = *vmouse, MsMouse.VxD "),
          "uninstall leaves an existing MSMOUSE value alone even with a backup");
    t_free(t);
}

static void test_mouse_remove(void)
{
    static const struct {
        const char *boot, *mouse, *saved, *expected, *name;
    } cases[] = {
        { " Mouse.Drv = PLATMOU.DRV ", " Mouse = *VMD ", NULL,
          "mouse=*vmouse, msmouse.vxd", "active PS/2 route restores stock with no backup" },
        { "mouse.drv=platmou.drv", "mouse=*vendor", NULL,
          "mouse=*vendor", "leave an unsaved third-party value alone" },
        { "mouse.drv=mouse.drv", "mouse=*vmd", NULL,
          "mouse=*vmd", "leave *vmd alone without an active PS/2 route" },
        { "mouse.drv=platmou.drv", "mouse=*vmd, vendor.vxd", NULL,
          "mouse=*vmd, vendor.vxd", "fallback requires an exact *vmd value" },
        { "mouse.drv=platmou.drv", "mouse=*vmd", " Old386Mouse =   ",
          "mouse=*vmouse, msmouse.vxd", "active PS/2 route restores stock with an empty backup" },
        { "mouse.drv=mouse.drv", "mouse=*vmd", "Old386Mouse=",
          "mouse=*vmd", "an empty backup still requires an active PS/2 route" },
        { "mouse.drv=mouse.drv", "mouse=*vmd", " Old386MOUSE = *vendor ",
          "mouse=*vendor", "a saved value can be restored independently of the boot route" },
        { "mouse.drv=platmou.drv", NULL, NULL,
          NULL, "leave a missing 386Enh section absent without a backup" }
    };
    unsigned i;
    TEXT *t;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        t = t_new();
        t_ins(t, t->n, "[boot]");
        t_ins(t, t->n, cases[i].boot);
        if (cases[i].mouse) {
            t_ins(t, t->n, "[386ENH]");
            t_ins(t, t->n, cases[i].mouse);
        }
        if (cases[i].saved) {
            t_ins(t, t->n, "[platdrv]");
            t_ins(t, t->n, cases[i].saved);
        }
        vmouse_remove(t, NULL);
        CHECK(t->n == 2 + 2 * !!cases[i].mouse + 2 * !!cases[i].saved &&
              (!cases[i].expected || !strcmp(t->l[3], cases[i].expected)),
              "%s", cases[i].name);
        t_free(t);
    }

    t = t_new();
    vmouse_save(t);
    CHECK(!t->n, "install leaves a missing 386Enh section absent");
    t_ins(t, t->n, "[386Enh]");
    t_ins(t, t->n, "mouse=*vmouse");
    vmouse_save(t);
    CHECK(t->n == 2 && !strcmp(t->l[1], "mouse=*vmouse"),
          "install keeps a mouse value without MSMOUSE");
    t_free(t);
}

static void test_mouse_long_values(void)
{
    char value[VMAX + 1];
    char mouse_line[VMAX + sizeof("mouse=")], saved_line[VMAX + sizeof("Old386Mouse=")];
    TEXT *t = t_new();

    memset(value, 'x', VMAX);
    value[VMAX] = '\0';
    sprintf(mouse_line, "mouse=%s", value);
    sprintf(saved_line, "Old386Mouse=%s", value);
    t_ins(t, t->n, "[boot]");
    t_ins(t, t->n, "mouse.drv=platmou.drv");
    t_ins(t, t->n, "[386Enh]");
    t_ins(t, t->n, mouse_line);
    vmouse_save(t);
    CHECK(t->n == 4 && !strcmp(t->l[3], mouse_line) &&
          ini_find(t, "386Enh", "mouse", NULL) == -2,
          "install leaves an oversized current value alone");

    t_ins(t, t->n, "[PLATDRV]");
    t_ins(t, t->n, "Old386Mouse=*vmouse, msmouse.vxd");
    vmouse_remove(t, NULL);
    CHECK(t->n == 6 && !strcmp(t->l[3], mouse_line),
          "uninstall leaves an oversized current value alone even with a backup");

    t_set(t, 5, saved_line);
    t_set(t, 3, "mouse=*vmouse, msmouse.vxd");
    vmouse_save(t);
    CHECK(t->n == 6 && !strcmp(t->l[3], "mouse=*vmd") && !strcmp(t->l[5], saved_line) &&
          ini_find(t, SAVESEC, "Old386Mouse", NULL) == -2,
          "install keeps an oversized saved value");
    vmouse_remove(t, NULL);
    CHECK(t->n == 6 && !strcmp(t->l[3], "mouse=*vmd") && !strcmp(t->l[5], saved_line),
          "an oversized backup does not trigger the stock fallback");
    t_free(t);
}

/* the mouse.drv comparison of winusb_present: the file name part, case-insensitive */
static int is_winmouse(const char *cur)
{
    return !stricmp(base(cur), "winmouse.drv");
}

static void test_base(void)
{
    CHECK(!strcmp(base("winmouse.drv"), "winmouse.drv"), "plain name");
    CHECK(!strcmp(base("C:\\WINDOWS\\SYSTEM\\WINMOUSE.DRV"), "WINMOUSE.DRV"), "path");
    CHECK(!strcmp(base("C:/WINDOWS/SYSTEM/WINMOUSE.DRV"), "WINMOUSE.DRV"), "forward slashes");
    CHECK(!strcmp(base("A:WINMOUSE.DRV"), "WINMOUSE.DRV"), "drive only");
    CHECK(!strcmp(base("C:\\WINDOWS\\SYSTEM\\"), ""), "trailing separator");
}

static void test_mouse_compare(void)
{
    CHECK(is_winmouse("winmouse.drv"), "lower case");
    CHECK(is_winmouse("WINMOUSE.DRV"), "upper case");
    CHECK(is_winmouse("C:\\WINDOWS\\SYSTEM\\WINMOUSE.DRV"), "upper case path");
    CHECK(is_winmouse("c:\\windows\\system\\winmouse.drv"), "lower case path");
    CHECK(!is_winmouse("platmou.drv"), "not winmouse");
    CHECK(!is_winmouse("C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV"), "not winmouse path");
}

static void test_win4g_device(void)
{
    CHECK(!win4g_add_line(0, 0), "missing after copy: no device line");
    CHECK(win4g_add_line(1, 0), "file copied: add the device line");
    CHECK(win4g_remove_line("0", 0), "remove the line recorded as added");
    CHECK(win4g_add_line(1, 0) && !win4g_add_line(1, 1) &&
          !win4g_remove(1, 0), "preexisting file: add the line once and keep the file");
    CHECK(!win4g_add_line(1, 1) && !win4g_remove_line("1", 0),
          "preexisting user line: keep it on install and uninstall");
    CHECK(!win4g_remove_line(NULL, 0), "no line ownership record: keep a later user line");
    CHECK(!win4g_remove_line("0", 1), "other package installed: keep the line");
}

static void test_win4g_remove(void)
{
    CHECK(win4g_remove(0, 0), "added here, no other package: remove");
    CHECK(!win4g_remove(1, 0), "predated the install: keep");
    CHECK(!win4g_remove(0, 1), "other package installed: keep");
    CHECK(!win4g_remove(1, 1), "predated and other package: keep");
}

static void test_ps2_box_result(void)
{
    CHECK(ps2_box_result(0, 0, 0, 0) == PS2_BOX_NO_RESTORE,
          "DOS box without a VxD or backup can uninstall silently");
    CHECK(ps2_box_result(1, 0, 0, 0) == PS2_BOX_NO_RESTORE,
          "zero restore count without a backup can uninstall silently");
    CHECK(ps2_box_result(1, 0, 1, 0) == PS2_BOX_REFUSE &&
          ps2_box_result(0, 0, 1, 0) == PS2_BOX_REFUSE,
          "a backup with no confirmation blocks default uninstall");
    CHECK(ps2_box_result(1, 0xFFFD, 0, 0) == PS2_BOX_REFUSE &&
          ps2_box_result(1, 0xFFFE, 0, 0) == PS2_BOX_REFUSE,
          "failure and pending block default uninstall even without a backup");
    CHECK(ps2_box_result(1, 0xFFFF, 0, 0) == PS2_BOX_NO_RESTORE &&
          ps2_box_result(1, 0xFFFF, 0, 1) == PS2_BOX_NO_RESTORE,
          "the legacy VxD without a backup can uninstall silently with or without force");
    CHECK(ps2_box_result(1, 0xFFFF, 1, 0) == PS2_BOX_REFUSE &&
          ps2_box_result(1, 0xFFFF, 1, 1) == PS2_BOX_FORCE,
          "the legacy VxD requires the backup-preserving override");
    CHECK(ps2_box_result(1, 0, 1, 1) == PS2_BOX_FORCE &&
          ps2_box_result(0, 0, 1, 1) == PS2_BOX_FORCE &&
          ps2_box_result(1, 0xFFFD, 1, 1) == PS2_BOX_FORCE &&
          ps2_box_result(1, 0xFFFE, 1, 1) == PS2_BOX_FORCE,
          "force continues and retains backups for unconfirmed restores");
    CHECK(ps2_box_result(1, 2, 1, 0) == PS2_BOX_RESTORED &&
          ps2_box_result(1, 2, 1, 1) == PS2_BOX_RESTORED,
          "a confirmed restore uses normal cleanup");
    CHECK(ps2_box_result(1, PLAT_PS2_STAND_IN, 0, 0) == PS2_BOX_STAND_IN &&
          ps2_box_result(1, PLAT_PS2_STAND_IN, 1, 1) == PS2_BOX_STAND_IN,
          "a stand-in restore succeeds with a warning");
}

static void test_ps2_export(void)
{
    static const char sample[] =
        "REGEDIT4\r\n\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\ROOT\\OTHER\\001]\r\n"
        "\"HardwareID\"=\"*PNP0F13\"\r\n"
        "\"Driver\"=\"Keyboard\\\\0007\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\ACPI\\SYN1234\\001]\r\n"
        "\"HardwareID\"=\"ACPI\\\\SYN1234\"\r\n"
        "\"CompatibleIDs\"=\"*PNP0F13,*PNP0F03\"\r\n"
        "\"DeviceDesc\"=\"Vendor PS/2 touchpad\"\r\n"
        "\"Mfg\"=\"Vendor corporation\"\r\n"
        "\"Driver\"=\"Mouse\\\\0007\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\MOUSE\\PS2\\0000]\r\n"
        "\"Driver\"=\"Mouse\\\\0008\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\MOUSE\\SERIAL\\0000]\r\n"
        "\"Driver\"=\"Mouse\\\\0008\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\ACPI\\ETD5610\\002]\r\n"
        "\"CompatibleIDs\"=hex(7):2a,50,4e,50,30,\\\r\n"
        "  46,31,33,00,00\r\n"
        "\"Driver\"=\"Mouse\\\\0009\"\r\n";
    static const char combined[] =
        "REGEDIT4\r\n\r\n"
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0007]\r\n"
        "\"DriverDesc\"=\"Vendor Driver\"\r\n"
        "\"DevLoader\"=\"*vmouse\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\ACPI\\SYN1234\\001]\r\n"
        "\"DeviceDesc\"=\"Vendor PS/2 touchpad\"\r\n";
    struct ps2_enum_mouse mouse;
    char damaged[sizeof(combined)];
    FILE *f = tmpfile();
    CHECK(f != NULL, "create a temporary Enum export");
    if (!f) return;
    fputs(sample, f);
    rewind(f);
    CHECK(ps2_enum_find(f, &mouse) == 1 && !strcmp(mouse.id, "ACPI\\SYN1234\\001") &&
          !strcmp(mouse.driver, "Mouse\\0007") && strstr(mouse.desc_line, "Vendor PS/2 touchpad"),
          "find the compatible PS/2 ID and its driver in the same Enum section");
    CHECK(ps2_pre_result(combined, &mouse) == PS2_PRE_SAVE, "accept a complete matched export");
    CHECK(strstr(mouse.mfg_line, "Vendor corporation") != NULL, "capture Enum manufacturer");
    strcpy(damaged, combined);
    *strstr(damaged, "DevLoader") = 'X';
    CHECK(ps2_pre_result(damaged, &mouse) == PS2_PRE_REFUSE, "require DevLoader");
    strcpy(damaged, combined);
    *strstr(damaged, "DriverDesc") = 'X';
    CHECK(ps2_pre_result(damaged, &mouse) == PS2_PRE_REFUSE, "require DriverDesc");
    strcpy(damaged, combined);
    damaged[sizeof(damaged) - 2] = 0;
    CHECK(ps2_pre_result(damaged, &mouse) == PS2_PRE_REFUSE, "refuse an incomplete final line");
    strcpy(damaged, combined);
    *strstr(damaged, "[HKEY_LOCAL_MACHINE\\Enum\\") = 0;
    CHECK(ps2_pre_result(damaged, &mouse) == PS2_PRE_REFUSE, "refuse an export missing the Enum section");
    strcpy(damaged, combined);
    *strstr(damaged, "Mouse\\0007") = 'X';
    CHECK(ps2_pre_result(damaged, &mouse) == PS2_PRE_REFUSE, "refuse an export for another driver");
    CHECK(ps2_pre_result("REGEDIT4\r\n"
                         "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0007]\r\n"
                         "\"DevLoader\"=\"plat.vxd\"\r\n"
                         "\"DriverDesc\"=\"PLAT mouse\"\r\n"
                         "[HKEY_LOCAL_MACHINE\\Enum\\ACPI\\SYN1234\\001]\r\n", &mouse) == PS2_PRE_ALREADY_PLAT,
          "an existing PLAT loader does not produce a PRE");
    CHECK(ps2_enum_find(f, &mouse) == 1 && !strcmp(mouse.id, "ACPI\\ETD5610\\002") &&
          !strcmp(mouse.driver, "Mouse\\0009") && ps2_enum_find(f, &mouse) == 0,
          "find a compatible ID in a continued multi-string");
    fclose(f);

}

static void test_ps2_no_mouse(void)
{
    static const char no_mouse[] =
        "REGEDIT4\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\USB\\MOUSE\\0000]\r\n"
        "\"HardwareID\"=\"USB mouse\"\r\n"
        "\"Driver\"=\"Mouse\\\\0000\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\BIOS\\*PNP0F13\\0000]\r\n"
        "\"HardwareID\"=\"*PNP0F13\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\ROOT\\UNKNOWN\\0000]\r\n"
        "\"HardwareID\"=\"*PNP0FFF\"\r\n"
        "\"Driver\"=\"Mouse\\\\0001\"\r\n";
    struct ps2_enum_mouse mouse;
    FILE *f = tmpfile();
    int found;
    CHECK(f != NULL, "create an export without an installed PS/2 mouse");
    if (!f) return;
    fputs(no_mouse, f);
    rewind(f);
    found = ps2_enum_find(f, &mouse);
    CHECK(ps2_make_pre_finish(found, 0, 0) == PS2_PRE_EMPTY,
          "no supported installed mouse succeeds without a PRE");
    CHECK(ps2_make_pre_finish(-1, 1, 0) == PS2_PRE_FAILED, "a failed scan stops publication");
    CHECK(ps2_make_pre_finish(0, 0, 1) == PS2_PRE_EXISTING,
          "an already adopted mouse needs no PRE publication");
    CHECK(ps2_make_pre_finish(0, 1, 1) == PS2_PRE_PUBLISH,
          "publish the mouse that was saved alongside an already adopted mouse");
    fclose(f);
}

static void test_ps2_windows_selection(void)
{
    CHECK(ps2_preinstall_action(1, 1, "C:\\WIN98", "c:\\win98") == PS2_SETUP_EXPORT &&
          ps2_preinstall_action(1, 1, "C:\\WINME", "C:\\WIN98") == PS2_SETUP_SKIP &&
          ps2_preinstall_action(1, 1, "C:\\WIN98", NULL) == PS2_SETUP_SKIP,
          "only the running Windows gets an export");
    CHECK(ps2_preinstall_action(0, 1, "C:\\WIN98", NULL) == PS2_SETUP_DISABLED &&
          ps2_preinstall_action(1, 0, "C:\\WIN31", "C:\\WIN31") == PS2_SETUP_DISABLED,
          "setup disables export outside a 9x DOS-box mouse installation");
    CHECK(win9x_uninstall_allowed(1, 1, "C:\\WIN98", "c:\\win98") &&
          !win9x_uninstall_allowed(1, 1, "C:\\WINME", "C:\\WIN98"),
          "preflight refuses a DOS-box uninstall with a second 9x selection");
    CHECK(!win9x_uninstall_allowed(1, 1, "C:\\WIN98", NULL),
          "preflight refuses a DOS-box uninstall if the running 9x cannot be identified");
    CHECK(win9x_uninstall_allowed(0, 1, "C:\\WINME", NULL) &&
          win9x_uninstall_allowed(1, 0, "C:\\WIN31", "C:\\WIN98"),
          "MS-DOS mode and older Windows selections can proceed");
}

static const char *restored_windows;

static int restore_test_windows(const char *selected)
{
    restored_windows = selected;
    return strcmp(selected, "C:\\WIN98") ? -1 : 0;
}

static void test_ps2_uninstall_restore(void)
{
    CHECK(win9x_restore_ready(0, "C:\\WIN31", restore_test_windows) && !restored_windows,
          "older Windows can proceed without a PS/2 restore");
    CHECK(win9x_restore_ready(1, "C:\\WIN98", restore_test_windows) &&
          restored_windows && !strcmp(restored_windows, "C:\\WIN98"),
          "a selected 9x installation can proceed after a successful restore");
    CHECK(!win9x_restore_ready(1, "C:\\WINME", restore_test_windows) &&
          restored_windows && !strcmp(restored_windows, "C:\\WINME"),
          "a PS/2 restore refusal blocks uninstall file edits");
}

static void test_ps2_optional_export(void)
{
    static char text[1024];
    struct ps2_pre_values values;
    const char *key = PS2_CLASS_KEY "Mouse\\0000", *id = "BIOS\\*PNP0F13\\0000";
    FILE *f = tmpfile();
    int i;
    CHECK(f != NULL, "create a Mouse class export with optional vendor values");
    if (!f) return;
    fprintf(f, "REGEDIT4\n[%s]\n\"DevLoader\"=\"*vmouse\"\n\"DriverDesc\"=\"Vendor mouse\"\n"
               "\"MouseType\"=\"PS2\"\n\"ComInfo\"=hex:01,02\n\"ProviderName\"=\"", key);
    for (i = 0; i < PS2_REG_MAX; i++) fputc('x', f);
    fputs("\"\n", f);
    rewind(f);
    CHECK(ps2_read_class_export(f, key, text, sizeof(text)),
          "an oversized optional value does not exhaust the PRE buffer");
    strcat(text, "\n[" PS2_ENUM_KEY "BIOS\\*PNP0F13\\0000]\n\"Mfg\"=dword:00000001\n");
    CHECK(ps2_parse(text, "Mouse\\0000", id, 0, &values) &&
          values.skipped == ((1U << PS2_COM_INFO) | (1U << PS2_PROVIDER) | (1U << PS2_MFG)) &&
          (values.present & (1U << PS2_MOUSE_TYPE)) && !strcmp(values.value[PS2_MOUSE_TYPE], "PS2"),
          "binary and oversized optional values leave other values available");
    fclose(f);
}

static void test_ps2_import(void)
{
    static const char restore_start[] =
        "REGEDIT4\r\n\r\n[" PS2_CLASS_KEY "Mouse\\0000]\r\n"
        "\"PlatAdoptPending\"=\"2\"\r\n\"DevLoader\"=\"*vmouse\"\r\n";
    static const char cleanup_end[] = "\"PlatAdoptPending\"=\"\"\r\n";
    static const char backup[] =
        "REGEDIT4\n"
        "[" PS2_CLASS_KEY "Mouse\\0000]\n"
        "\"DevLoader\"=\"*vmouse\"\n"
        "\"DriverDesc\"=\"Standard PS/2 Port Mouse\"\n"
        "\"PlatOldDevLoader\"=\"original\"\n"
        "\"Options\"=-\n"
        "[" PS2_CLASS_KEY "Mouse\\0000" PS2_BACKUP_META "]\n"
        "\"PlatBackup\"=\"stand-in\"\n"
        "[" PS2_ENUM_KEY "BIOS\\*PNP0F13\\0000]\n"
        "\"DeviceDesc\"=-\n";
    char text[4096];
    FILE *in = tmpfile(), *out = tmpfile(), *cleanup = tmpfile();
    int stand_in;
    size_t len;
    CHECK(in && out && cleanup, "create the backup, restore and cleanup files");
    if (in && out && cleanup) {
        fputs(backup, in);
        rewind(in);
        CHECK(ps2_prepare_import(in, out, cleanup, &stand_in) && stand_in,
              "real-mode import recognizes the stand-in value");
        rewind(out);
        len = fread(text, 1, sizeof(text) - 1, out);
        text[len] = 0;
        CHECK(!strncmp(text, restore_start, sizeof(restore_start) - 1),
              "real-mode restore marks cleanup pending before replacing the loader");
        CHECK(!strstr(text, ";PLAT:") && !strstr(text, PS2_BACKUP_META "]") &&
              !strstr(text, "\"=-") && strstr(text, "\"Options\"=\"\"") &&
              strstr(text, "\"DeviceDesc\"=\"Standard PS/2 Port Mouse\""),
              "import uses strings and strips the backup annotation");
        CHECK(!strstr(text, "\"PlatBackup") && !strstr(text, "\"PlatOld"),
              "restore data excludes backup bookkeeping");
        CHECK(!strstr(text, "\"MouseDriver\"") && !strstr(text, "\"Mfg\""),
              "real-mode import leaves omitted optional values untouched");
        rewind(cleanup);
        len = fread(text, 1, sizeof(text) - 1, cleanup);
        text[len] = 0;
        CHECK(!strstr(text, "original") && strstr(text, "\"PlatOldDevLoader\"=\"\"") &&
              strstr(text, "\"PlatBackup\"=\"\"") && strstr(text, "\"PlatBackupWritten\"=\"\"") &&
              strstr(text, "\"PlatOldMissing\"=\"\"") && strstr(text, "\"PlatHadOptions\"=\"\""),
              "real-mode import clears the old backup fields");
        CHECK(len >= sizeof(cleanup_end) - 1 &&
              !strcmp(text + len - (sizeof(cleanup_end) - 1), cleanup_end),
              "real-mode cleanup empties the adoption marker last");
    }
    if (cleanup) fclose(cleanup);
    if (out) fclose(out);
    if (in) fclose(in);
}

static void test_ps2_stale_pre(void)
{
    FILE *classes = tmpfile(), *enumeration = tmpfile();
    CHECK(classes && enumeration, "create the scoped exports for stale PRE detection");
    if (classes && enumeration) {
        fputs("REGEDIT4\n"
              "[" PS2_CLASS_KEY "Mouse\\0000]\n\"DevLoader\"=\"PLAT.VXD\"\n"
              "[" PS2_CLASS_KEY "Mouse\\0001]\n\"DevLoader\"=\"*vmouse\"\n"
              "[" PS2_CLASS_KEY "System\\0000]\n\"DevLoader\"=\"PLAT.VXD\"\n", classes);
        fputs("REGEDIT4\n"
              "[" PS2_ENUM_KEY "BIOS\\*PNP0F13\\0000]\n\"Driver\"=\"Mouse\\\\0001\"\n"
              "[" PS2_ENUM_KEY "PCI\\VEN_ABCD&DEV_0001\\0000]\n"
              "\"Driver\"=\"System\\\\0000\"\n", enumeration);
        rewind(classes);
        rewind(enumeration);
        CHECK(ps2_pre_is_stale(classes, enumeration),
              "unreferenced Mouse and referenced System PLAT keys do not keep the PRE");
        fseek(enumeration, 0, SEEK_END);
        fputs("[" PS2_ENUM_KEY, enumeration);
        rewind(classes);
        rewind(enumeration);
        CHECK(!ps2_pre_is_stale(classes, enumeration), "a truncated export cannot prove the PRE stale");
        fseek(enumeration, 0, SEEK_END);
        fputs("BIOS\\*PNP0F03\\0000]\n\"Driver\"=\"Mouse\\\\0000\"\n", enumeration);
        rewind(classes);
        rewind(enumeration);
        CHECK(!ps2_pre_is_stale(classes, enumeration), "a referenced Mouse PLAT key keeps the PRE");
    }
    if (enumeration) fclose(enumeration);
    if (classes) fclose(classes);
}

static void test_wininit(void)
{
    static const char deletion[] = "NUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV";
    static const char replacement[] = "C:\\WINDOWS\\PLAT.VXD=C:\\WINDOWS\\PLAT.~VX";
    static const struct {
        const char *original, *entry, *expected, *description;
    } cases[] = {
        { "", deletion, "[rename]\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n",
          "creates a rename section in an empty file" },
        { "[other]\r\nvalue=1\r\n", deletion,
          "[other]\r\nvalue=1\r\n[rename]\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n",
          "adds a missing rename section" },
        { "[ReNaMe]\r\nNUL=C:\\OLD.DRV\r\n[other]\r\nvalue=1\r\n", deletion,
          "[ReNaMe]\r\nNUL=C:\\OLD.DRV\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n"
          "[other]\r\nvalue=1\r\n",
          "inserts before the next section and preserves CRLF" },
        { "[rename]\r\nNUL=C:\\OLD.DRV", replacement,
          "[rename]\r\nNUL=C:\\OLD.DRV\r\nC:\\WINDOWS\\PLAT.VXD=C:\\WINDOWS\\PLAT.~VX\r\n",
          "separates a replacement from the unterminated last line" },
        { "[rename]\r\nnul=c:\\windows\\system\\platmou.drv", deletion,
          "[rename]\r\nnul=c:\\windows\\system\\platmou.drv",
          "keeps an existing deletion without changing any bytes" },
        { "[rename]\r\n[other]\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n", deletion,
          "[rename]\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n"
          "[other]\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n",
          "ignores a duplicate in an unrelated section" },
        { "[rename]\r\n\x1A", deletion, "[rename]\r\nNUL=C:\\WINDOWS\\SYSTEM\\PLATMOU.DRV\r\n\x1A",
          "inserts before the DOS end-of-file marker" }
    };
    char text[192];
    size_t i, len;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        len = strlen(cases[i].original);
        memcpy(text, cases[i].original, len);
        len = wininit_add_rename(text, len, sizeof(text), cases[i].entry);
        CHECK(len == strlen(cases[i].expected) && !memcmp(text, cases[i].expected, len),
              "WININIT.INI %s", cases[i].description);
    }
}

static void test_win9x_defer_delete(void)
{
    CHECK(win9x_defer_delete(1, -1, 5), "locked 9x file may report access denied");
    CHECK(win9x_defer_delete(1, -1, 32), "9x sharing violation defers deletion");
    CHECK(win9x_defer_delete(1, -1, 33), "9x lock violation defers deletion");
    CHECK(win9x_defer_delete(1, -1, 83), "9x INT 24h FAIL defers deletion");
    CHECK(!win9x_defer_delete(1, -1, 3), "9x path error does not defer deletion");
    CHECK(!win9x_defer_delete(0, -1, 5), "real-mode DOS does not schedule deletion");
    CHECK(!win9x_defer_delete(1, 0, 5), "deleted 9x file is not scheduled again");
    CHECK(!win9x_defer_delete(1, 1, 5), "absent 9x file is not scheduled");
}

int main(void)
{
    test_base();
    test_mouse_compare();
    test_ios_safelist();
    test_ios_save();
    test_mouse_ini();
    test_mouse_remove();
    test_mouse_long_values();
    test_win4g_device();
    test_win4g_remove();
    test_win9x_defer_delete();
    test_wininit();
    test_ps2_box_result();
    test_ps2_export();
    test_ps2_no_mouse();
    test_ps2_windows_selection();
    test_ps2_uninstall_restore();
    test_ps2_optional_export();
    test_ps2_import();
    test_ps2_stale_pre();
    printf("winfix: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
