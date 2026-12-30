/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../rdchup.h"
#include "platid.h"

struct mock_registry {
    unsigned count;
    struct rdchup_node nodes[3];
    struct rdchup_text original, second;
    int export_count;
    struct rdchup_ps2_backup saved[3];
    char saved_text[3][4096];
};

static struct rdchup_input input;
static struct rdchup_plan plan;
static struct mock_registry registry;
static char platform[2048], clean[512], other[512], installed[2048];
static char original[1024], enumeration[1024];
static unsigned passed, failed;

#define CHECK(expr, label) do { \
    if (expr) passed++; \
    else { failed++; fprintf(stderr, "FAIL: %s\n", label); } \
} while (0)

#define REGRESSION(expr, label) do { \
    int regression_ok = (expr); \
    CHECK(regression_ok, label); \
    if (regression_ok) { printf("PASS: %s\n", label); fflush(stdout); } \
} while (0)

static int fixture(const char *dir, const char *name, char *buf, unsigned cap)
{
    char path[512];
    FILE *file;
    size_t n;
    int ok;

    if (strlen(dir) + strlen(name) + 2 > sizeof(path)) return 0;
    sprintf(path, "%s/%s", dir, name);
    file = fopen(path, "rb");
    if (!file) return 0;
    n = fread(buf, 1, cap - 1, file);
    ok = feof(file) && !ferror(file);
    fclose(file);
    buf[n] = 0;
    return ok;
}

static int get_node(void *context, unsigned index, struct rdchup_node *node)
{
    struct mock_registry *reg = context;
    if (index >= reg->count) return 0;
    *node = reg->nodes[index];
    return 1;
}

static int export_ps2(void *context, const struct rdchup_node *node,
                      struct rdchup_text *data)
{
    struct mock_registry *reg = context;
    reg->export_count++;
    *data = !strcmp(node->ps2_instance, reg->nodes[0].ps2_instance) ? reg->original : reg->second;
    return data->length ? 1 : 0;
}

static const struct rdchup_smbus_binding smbus_original = {
    "PCI\\SMBUS\\0000", RDCHUP_SMBUS_BOUND, "PLATDEV.INF", "PLAT.VXD"
};
static const struct rdchup_smbus_binding smbus_unbound_original = {
    "PCI\\SMBUS\\0000", RDCHUP_SMBUS_UNBOUND, NULL, NULL
};

static void own_smbus(unsigned index)
{
    struct rdchup_node *node = &registry.nodes[index];

    node->devloader = "RDCHID.VXD";
    node->smbus.state = RDCHUP_SMBUS_BOUND;
    node->smbus.inf = "RDCSMBD.INF";
    node->smbus.driver = node->devloader;
}

static void setup(const char *ini)
{
    memset(&input, 0, sizeof(input));
    memset(&registry, 0, sizeof(registry));
    input.system_ini = ini;
    input.win_ini = "";
    input.system_directory = "C:\\WINDOWS\\SYSTEM";
    input.registry.context = &registry;
    input.registry.node = get_node;
    input.registry.export_ps2 = export_ps2;
    registry.original.data = original;
    registry.original.length = strlen(original);
}

#define PS2_ID_A "BIOS\\*PNP0F13\\00"
#define PS2_ID_B "BIOS\\*PNP0F13\\01"
#define REG_HEADER "REGEDIT4\r\n\r\n"
#define PLATFORM_CLASS(id) \
    "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\" id "]\r\n" \
    "\"DevLoader\"=\"*vmouse\"\r\n\"DriverDesc\"=\"Standard PS/2 Port Mouse\"\r\n" \
    "\"InfPath\"=\"MSMOUSE.INF\"\r\n\"InfSection\"=\"StdPS2\"\r\n"
#define PLATFORM_ENUM_VALUES \
    "\"DeviceDesc\"=\"Standard PS/2 Port Mouse\"\r\n\"Mfg\"=\"(Standard mouse types)\"\r\n"
#define PLATFORM_ENUM(id) "[HKEY_LOCAL_MACHINE\\Enum\\" id "]\r\n" PLATFORM_ENUM_VALUES
#define ENUM_A "[HKEY_LOCAL_MACHINE\\Enum\\" PS2_ID_A "]\r\n\"Driver\"=\"Mouse\\\\0012\"\r\n"
#define ENUM_B "[HKEY_LOCAL_MACHINE\\Enum\\" PS2_ID_B "]\r\n\"Driver\"=\"Mouse\\\\0034\"\r\n"
#define CLASS_A "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012]\r\n" \
                "\"DevLoader\"=\"*vmouse\"\r\n\"Data\"=hex:00,01,\\\r\n  02,03\r\n"
#define CLASS_B "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0034]\r\n" \
                "\"DevLoader\"=\"Other.VXD\"\r\n"

static void reduced_platform_present(void)
{
    input.platform_present = 1;
    input.platform.high = PLAT_FIRST_REDUCED_FILE_VERSION >> 32;
    input.platform.low = PLAT_FIRST_REDUCED_FILE_VERSION & 0xffffffffUL;
}

static void load_platform(void)
{
    registry.count = 0;
    if (strstr(enumeration, "\"HardwareID\"=\"*PNP0F13\"") &&
        strstr(enumeration, "\"DevLoader\"=\"PLAT.VXD\"")) {
        registry.nodes[registry.count].kind = RDCHUP_PS2_MOUSE;
        registry.nodes[registry.count].ps2_instance = PS2_ID_A;
        registry.nodes[registry.count++].devloader = "PLAT.VXD";
    }
    if (strstr(enumeration, "\"CompatibleIDs\"=\"PCI\\\\CC_0C05\"")) {
        registry.nodes[registry.count].kind = RDCHUP_SMBUS;
        registry.nodes[registry.count].smbus = smbus_original;
        registry.nodes[registry.count++].devloader = "PLAT.VXD";
    }
    reduced_platform_present();
}

static const struct rdchup_ini_edit *edit(const char *section, const char *key)
{
    unsigned i;
    for (i = 0; i < plan.edit_count; i++)
        if (!strcmp(plan.edits[i].section, section) && !strcmp(plan.edits[i].key, key))
            return &plan.edits[i];
    return NULL;
}

static int text_is(struct rdchup_text text, const char *expected)
{
    return text.length == strlen(expected) &&
           (!text.length || (text.data && !memcmp(text.data, expected, text.length)));
}

static int edit_is(const char *section, const char *key, enum rdchup_ini_op op,
                   const char *expected)
{
    const struct rdchup_ini_edit *change = edit(section, key);
    return change && change->op == op && text_is(change->text, expected);
}

static int refuses_older_platform(void)
{
    static const struct rdchup_plan empty = { 0 };
    static const char message[] = "Remove the older platform input drivers first.";

    if (rdchup_install(&input, &plan) != RDCHUP_REFUSE_OLD_PLATFORM ||
        !plan.message || strcmp(plan.message, message))
        return 0;
    plan.message = NULL;
    return !memcmp(&plan, &empty, sizeof(plan)) && !registry.export_count;
}

static void platform_ps2_refusal(void)
{
    setup(platform);
    load_platform();
    REGRESSION(refuses_older_platform(),
               "platform_ps2_refusal: a disabled platform PS/2 binding blocks install");
    input.system_ini = other;
    REGRESSION(refuses_older_platform(),
               "platform_ps2_refusal: the binding also blocks a static install");
}

static void older_platform_gate(void)
{
    setup(platform);
    load_platform();
    registry.count = 1;
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = REG_HEADER CLASS_A ENUM_A;
    registry.original.length = strlen(registry.original.data);
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
               !edit("PLATDRV", "Options"),
               "older_platform_gate: the first reduced version permits install");
    registry.export_count = 0;

    input.system_ini = "[boot]\nmouse.drv= 'C:/WINDOWS/SYSTEM/PlAtMoU.DrV' \n";
    REGRESSION(refuses_older_platform(),
               "older_platform_gate: the platform mouse alone refuses install without edits");

    input.system_ini = clean;
    input.platform.high = (PLAT_FIRST_REDUCED_FILE_VERSION - 1) >> 32;
    input.platform.low = (PLAT_FIRST_REDUCED_FILE_VERSION - 1) & 0xffffffffUL;
    REGRESSION(refuses_older_platform(),
               "older_platform_gate: the preceding version alone refuses install without edits");
    input.system_ini = other;
    input.win_ini = NULL;
    REGRESSION(refuses_older_platform(),
               "older_platform_gate: the version refusal precedes the foreign mouse path");
}

static void mouse(void)
{
    setup(other);
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd && !plan.mouse_inf &&
          !plan.copy_system_files && !plan.smbus_inf &&
          !plan.edit_count && plan.message &&
          text_is(plan.message_mouse, "Other.Drv"), "leave a third-party mouse driver in place");

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].devloader = "*vmouse";
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.original.data = REG_HEADER CLASS_A ENUM_A;
    registry.original.length = strlen(registry.original.data);
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.mouse_inf &&
          plan.ps2_count == 1 && plan.ps2[0].save_pair &&
          text_is(plan.ps2[0].enum_section, ENUM_A) &&
          text_is(plan.ps2[0].class_section, CLASS_A) && registry.export_count == 1,
          "save original registry on clean installation");
    CHECK(edit_is("RDCHID", "OldMouse", RDCHUP_SET, " MOUSE.DRV") &&
          (!edit("386Enh", "mouse") || edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, msmouse.vxd")),
          "take over Windows' own mouse, keeping Windows' own mouse= line");
}

static void mouse_paths(void)
{
    setup("[boot]\nmouse.drv= C:\\WINDOWS\\SYSTEM\\MoUsE.DrV \t\n");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.mouse_inf &&
               plan.copy_system_files && edit_is("boot", "mouse.drv", RDCHUP_SET, "rdcmou.drv") &&
               edit_is("RDCHID", "OldMouse", RDCHUP_SET, " C:\\WINDOWS\\SYSTEM\\MoUsE.DrV \t"),
               "mouse_paths: install saves the exact Windows driver value");

    setup("[boot]\nmouse.drv=C: RdCmOu.DrV \n"
          "[boot.description]\nmouse.drv=User/PS/2 Pointing Device (RDC)\n"
          "[386Enh]\nmouse=C:*vmd\n"
          "[RDCHID]\nOldMouse= C:\\WINDOWS\\SYSTEM\\MoUsE.DrV \t\n"
          "OldMouseDesc=Standard PS/2 Port Mouse\nOld386Mouse=*vmouse, msmouse.vxd\n");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.mouse_inf &&
               plan.copy_system_files && !edit("boot", "mouse.drv") && !edit("RDCHID", "OldMouse"),
               "mouse_paths: reinstall recognizes the selected RDC driver path");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, " C:\\WINDOWS\\SYSTEM\\MoUsE.DrV \t") &&
               edit_is("RDCHID", "OldMouse", RDCHUP_DELETE, "") &&
               !edit("boot.description", "mouse.drv") && !edit("386Enh", "mouse"),
               "mouse_paths: uninstall restores the exact path and keeps later whole values");

    setup("[boot]\nmouse.drv=rdcmou.drv\n"
          "[RDCHID]\nOldMouse=C:\\WINDOWS\\SYSTEM\\ RDCMOU.DRV \nOld386Mouse=\n");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.edit_count,
               "mouse_paths: a padded RDC filename is invalid as an original backup");
}

static void ps2_nodes(const char *second_owner)
{
    setup(installed);
    registry.count = second_owner ? 2 : 1;
    registry.nodes[0].kind = registry.nodes[1].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].devloader = "rdchid.vXd";
    registry.nodes[1].devloader = second_owner;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[1].ps2_instance = PS2_ID_B;
}

static void ps2_backup(enum rdchup_backup_slot slot, const char *data, unsigned length)
{
    input.rdchps[slot].data = data;
    input.rdchps[slot].length = length;
}

static int ps2_restore_is(unsigned index, const char *instance, const char *enum_key,
                          const char *class_key)
{
    return index < plan.ps2_count && !strcmp(plan.ps2[index].instance, instance) &&
           text_is(plan.ps2[index].enum_section, enum_key) &&
           text_is(plan.ps2[index].class_section, class_key);
}

static void uninstall(void)
{
    static const char backup[] = REG_HEADER ENUM_A CLASS_A;

    ps2_nodes(NULL);
    ps2_backup(RDCHUP_BAK, backup, sizeof(backup) - 1);
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK, "uninstall");
    CHECK(plan.ps2_count == 1 && ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A),
          "restore from winhid backup");
    CHECK(edit_is("boot", "mouse.drv", RDCHUP_SET, "mouse.drv") &&
          edit_is("boot.description", "mouse.drv", RDCHUP_SET, "Standard PS/2 Port Mouse") &&
          edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, msmouse.vxd"),
          "restore all original SYSTEM.INI mouse entries");
    input.system_ini = "[boot]\nmouse.drv=Vendor.Drv\n[RDCHID]\nOldMouse=mouse.drv\n";
    registry.nodes[0].devloader = "VENDOR.VXD";
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && !plan.ps2_count &&
          !edit("boot", "mouse.drv"), "leave a later mouse driver in place");
}

static void ps2_rollback(void)
{
    static const char both[] = REG_HEADER ENUM_A CLASS_B
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012\\PLATPS]\r\n"
        "\"PlatBackup\"=\"real\"\r\n" ENUM_B CLASS_A;
    static const char first[] = REG_HEADER ENUM_A CLASS_A;
    static const char mixed_enum[] =
        "[hKeY_lOcAl_mAcHiNe\\eNuM\\bios\\*pnp0f13\\00]\r\n\"dRiVeR\"=\"mOuSe\\\\0012\"\r\n";
    static const char mixed_class[] =
        "[hkey_local_machine\\system\\CurrentControlSet\\services\\class\\mouse\\0012]\r\n"
        "\"DevLoader\"=\"*vmouse\"\r\n";
    static const char malformed[] = REG_HEADER ENUM_A CLASS_A
        "[HKEY_LOCAL_MACHINE\\Enum\\broken\r\n";
    static char large[128 * 1024];
    unsigned padding = sizeof(large) - (sizeof("\r\n" ENUM_A CLASS_A) - 1);

    ps2_nodes("Vendor.VXD");
    ps2_backup(RDCHUP_BAK, both, sizeof(both) - 1);
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == 1 &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A),
               "ps2_rollback: restore only the still-owned instance and its saved class key");
    registry.nodes[1].devloader = "RDCHID.VXD";
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == 2 &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A) &&
               ps2_restore_is(1, PS2_ID_B, ENUM_B, CLASS_B),
               "ps2_rollback: both owned instances get their own Enum and class sections");
    ps2_backup(RDCHUP_REG, first, sizeof(first) - 1);
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.ps2_count && !plan.remove_vxd_key && !plan.edit_count,
               "ps2_rollback: missing instance in the selected export blocks uninstall");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.install_vxd,
               "ps2_rollback: missing instance in the selected export blocks reinstall");
    registry.nodes[1].devloader = "Vendor.VXD";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.mouse_inf &&
          !plan.ps2_count,
          "ps2_rollback: reinstall leaves the vendor instance alone");

    ps2_nodes(NULL);
    ps2_backup(RDCHUP_REG, malformed, sizeof(malformed) - 1);
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.ps2_count && !plan.remove_vxd_key,
               "ps2_rollback: reject an unparsable REGEDIT4 export");
    ps2_backup(RDCHUP_REG, original, strlen(original));
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.ps2_count,
               "ps2_rollback: an Enum section without a saved Driver cannot select a class key");
    ps2_backup(RDCHUP_REG, REG_HEADER ENUM_A CLASS_B, sizeof(REG_HEADER ENUM_A CLASS_B) - 1);
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.ps2_count,
               "ps2_rollback: require the class key named by the saved Driver");

    strcpy(large, REG_HEADER);
    strcat(large, mixed_class);
    strcat(large, mixed_enum);
    ps2_backup(RDCHUP_REG, large, strlen(large));
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == 1 &&
               ps2_restore_is(0, PS2_ID_A, mixed_enum, mixed_class),
               "ps2_rollback: compare Enum, Driver and class names without case");

    /* One long comment precedes both sections. The export has no NUL. */
    memcpy(large, REG_HEADER ";", sizeof(REG_HEADER ";") - 1);
    memset(large + sizeof(REG_HEADER ";") - 1, 'x', padding - (sizeof(REG_HEADER ";") - 1));
    memcpy(large + padding, "\r\n" ENUM_A CLASS_A, sizeof("\r\n" ENUM_A CLASS_A) - 1);
    ps2_backup(RDCHUP_REG, large, sizeof(large));
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == 1 &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A),
               "ps2_rollback: find both sections late in a large length-delimited export");
}

static void legacy_ps2_setup(void)
{
    setup(platform);
    load_platform();
    registry.count = 1;
    registry.nodes[0].devloader = "*vmouse";
}

static int ps2_backup_error(void)
{
    return rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
           !plan.install_vxd && !plan.mouse_inf &&
           !plan.edit_count && !plan.ps2_count;
}

static char *ps2_write_driver(char *out, unsigned capacity, struct rdchup_text driver)
{
    static const char start[] = "\"Driver\"=\"", end[] = "\"\r\n";
    unsigned i;

    if (!driver.length) return out;
    if (2 * driver.length + sizeof(start) + sizeof(end) - 2 > capacity) return NULL;
    memcpy(out, start, sizeof(start) - 1);
    out += sizeof(start) - 1;
    for (i = 0; i < driver.length; i++) {
        if (driver.data[i] == '\\' || driver.data[i] == '"') *out++ = '\\';
        *out++ = driver.data[i];
    }
    memcpy(out, end, sizeof(end) - 1);
    return out + sizeof(end) - 1;
}

/* Apply the backup part of a plan as Setup would, before changing ownership. */
static int ps2_apply_legacy(enum rdchup_backup_slot slot)
{
    static const char *const names[] = { "RDCHPS.REG", "RDCHPS.BAK", "RDCHPS.PRE" };
    static char legacy_saved[4096];
    char saved[4096];
    struct rdchup_text file, driver;
    const char *line, *end, *next;
    char *out;
    unsigned i;
    size_t length, n = 0;

    if (!plan.ps2_backup_name) return 1;
    if (strcmp(plan.ps2_backup_name, names[slot])) return 0;

    file = input.rdchps[slot];
    line = file.data;
    end = line + file.length;
    while (line < end) {
        next = memchr(line, '\n', end - line);
        if (!next) return 0;
        length = (size_t)(next + 1 - line);
        if (length > sizeof(saved) - n) return 0;
        memcpy(saved + n, line, length);
        n += length;
        for (i = 0; i < plan.ps2_count; i++) {
            driver = plan.ps2[i].driver_to_save;
            if (plan.ps2[i].save_pair || !driver.length || plan.ps2[i].enum_section.data != line)
                continue;
            out = ps2_write_driver(saved + n, sizeof(saved) - n, driver);
            if (!out) return 0;
            n = (unsigned)(out - saved);
        }
        line = next + 1;
    }
    memcpy(legacy_saved, saved, n);
    ps2_backup(slot, legacy_saved, n);
    return 1;
}

static int ps2_apply_backup(enum rdchup_backup_slot slot)
{
    struct rdchup_ps2_backup *saved;
    struct rdchup_ps2_restore *entry;
    struct rdchup_ps2_subkey subkey;
    struct rdchup_text driver;
    char *out, *buffer;
    const char *line_end;
    unsigned i, j, heading, capacity, offset;

    if (!ps2_apply_legacy(slot)) return 0;
    for (i = 0; i < plan.ps2_count; i++) {
        entry = &plan.ps2[i];
        if (!entry->save_pair) continue;
        j = input.ps2_backup_count;
        if (j >= sizeof(registry.saved) / sizeof(registry.saved[0])) return 0;
        saved = &registry.saved[j];
        buffer = out = registry.saved_text[j];
        driver = entry->driver_to_save;
        capacity = sizeof(registry.saved_text[j]);
        if (sizeof(REG_HEADER) - 1 + entry->enum_section.length + entry->class_section.length >
            capacity) return 0;
        capacity -= sizeof(REG_HEADER) - 1 + entry->enum_section.length + entry->class_section.length;
        memcpy(out, REG_HEADER, sizeof(REG_HEADER) - 1);
        out += sizeof(REG_HEADER) - 1;
        line_end = memchr(entry->enum_section.data, '\n', entry->enum_section.length);
        if (!line_end) return 0;
        heading = (unsigned)(line_end + 1 - entry->enum_section.data);
        memcpy(out, entry->enum_section.data, heading);
        out += heading;
        out = ps2_write_driver(out, capacity, driver);
        if (!out) return 0;
        memcpy(out, entry->enum_section.data + heading, entry->enum_section.length - heading);
        out += entry->enum_section.length - heading;
        memcpy(out, entry->class_section.data, entry->class_section.length);
        out += entry->class_section.length;
        offset = 0;
        while (rdchup_ps2_next_subkey(entry, &offset, &subkey)) {
            if (subkey.section.length > sizeof(registry.saved_text[j]) - (out - buffer))
                return 0;
            memcpy(out, subkey.section.data, subkey.section.length);
            out += subkey.section.length;
        }
        saved->instance = entry->instance;
        saved->contents.data = buffer;
        saved->contents.length = (unsigned)(out - buffer);
        input.ps2_backup_count++;
        input.ps2_backup = registry.saved;
    }
    return 1;
}

static int ps2_install_uninstall(enum rdchup_backup_slot slot, unsigned count)
{
    unsigned i;

    if (rdchup_install(&input, &plan) != RDCHUP_OK || !plan.mouse_inf ||
        plan.ps2_count != count || !ps2_apply_backup(slot)) return 0;
    input.system_ini = installed;
    for (i = 0; i < count; i++) {
        registry.nodes[i].devloader = "RDCHID.VXD";
        registry.nodes[i].ps2_driver = "Mouse\\0099";
    }
    if (rdchup_install(&input, &plan) != RDCHUP_OK || plan.ps2_backup_name ||
        plan.ps2_count || plan.mouse_inf) return 0;
    return rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == count;
}

/* Model REGEDIT4 value merges with case-insensitive registry names. Keep
   the serialized value data so a continued hex value survives a round trip. */
#define MODEL_ENUM "HKEY_LOCAL_MACHINE\\Enum\\"
#define MODEL_CLASS "HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\"

struct model_value {
    char name[32], data[128];
};

struct model_key {
    char path[128];
    struct model_value values[16];
};

static struct model_key model_keys[16];

static int model_name_is(const char *a, const char *b)
{
    while (*a && tolower((unsigned char)*a) == tolower((unsigned char)*b)) {
        a++;
        b++;
    }
    return *a == *b;
}

static struct model_key *model_key(const char *path, int create)
{
    struct model_key *empty = NULL;
    unsigned i;

    for (i = 0; i < sizeof(model_keys) / sizeof(model_keys[0]); i++) {
        if (model_name_is(model_keys[i].path, path)) return &model_keys[i];
        if (!model_keys[i].path[0] && !empty) empty = &model_keys[i];
    }
    if (!create || !empty || strlen(path) >= sizeof(empty->path)) return NULL;
    strcpy(empty->path, path);
    return empty;
}

static void model_delete_tree(const char *root)
{
    unsigned i, j;
    const char *path;

    for (i = 0; i < sizeof(model_keys) / sizeof(model_keys[0]); i++) {
        path = model_keys[i].path;
        for (j = 0; root[j] && tolower((unsigned char)path[j]) == tolower((unsigned char)root[j]);
             j++) {}
        if (!root[j] && (!path[j] || path[j] == '\\'))
            memset(&model_keys[i], 0, sizeof(model_keys[i]));
    }
}

static const char *model_value(const struct model_key *key, const char *name)
{
    unsigned i;

    if (key)
        for (i = 0; i < sizeof(key->values) / sizeof(key->values[0]); i++)
            if (model_name_is(key->values[i].name, name)) return key->values[i].data;
    return NULL;
}

static int model_set(struct model_key *key, const char *name, const char *data)
{
    struct model_value *value, *empty = NULL;
    unsigned i;

    if (!key || !name[0]) return 0;
    for (i = 0; i < sizeof(key->values) / sizeof(key->values[0]); i++) {
        value = &key->values[i];
        if (!value->name[0] && !empty) empty = value;
        if (model_name_is(value->name, name)) break;
    }
    if (i == sizeof(key->values) / sizeof(key->values[0])) value = empty;
    if (!data) {
        if (value) value->name[0] = 0;
        return 1;
    }
    if (!value || strlen(name) >= sizeof(value->name) ||
        strlen(data) >= sizeof(value->data)) return 0;
    strcpy(value->name, name);
    strcpy(value->data, data);
    return 1;
}

static int model_import(struct rdchup_text section, const char *destination)
{
    struct model_key *key = NULL;
    const char *p = section.data, *end = p + section.length, *eol, *next, *quote;
    char path[128], name[32], data[128];
    unsigned n;

    while (p < end) {
        eol = memchr(p, '\n', end - p);
        if (!eol) return 0;
        next = eol + 1;
        if (eol > p && eol[-1] == '\r') eol--;
        while (p < eol && (*p == ' ' || *p == '\t')) p++;
        if (p == eol || *p == ';') {
            p = next;
            continue;
        }
        if (*p == '[' && eol[-1] == ']') {
            n = (unsigned)(eol - p - 2);
            if (n >= sizeof(path)) return 0;
            memcpy(path, p + 1, n);
            path[n] = 0;
            key = model_key(destination ? destination : path, 1);
            if (!key) return 0;
        } else {
            if (*p != '"') return 0;
            p++;
            quote = memchr(p, '"', eol - p);
            if (!quote || quote + 1 == eol || quote[1] != '=') return 0;
            n = (unsigned)(quote - p);
            if (n >= sizeof(name)) return 0;
            memcpy(name, p, n);
            name[n] = 0;
            p = quote + 2;
            while (eol > p && eol[-1] == '\\') {
                eol = memchr(next, '\n', end - next);
                if (!eol) return 0;
                next = eol + 1;
                if (eol[-1] == '\r') eol--;
            }
            n = (unsigned)(eol - p);
            if (n >= sizeof(data)) return 0;
            memcpy(data, p, n);
            data[n] = 0;
            if (!model_set(key, name, strcmp(data, "-") ? data : NULL)) return 0;
        }
        p = next;
    }
    return key != NULL;
}

/* Seed the binding metadata that Setup wrote while taking over a device. */
static int model_bind(const char *instance, unsigned slot)
{
    char path[128], driver[32];
    struct model_key *key;

    sprintf(path, MODEL_CLASS "Mouse\\%04u", slot);
    key = model_key(path, 1);
    if (!model_set(key, "DevLoader", "\"RDCHID.VXD\"") ||
        !model_set(key, "ProviderName", "\"RDC\"") ||
        !model_set(key, "DriverDesc", "\"RDC Mouse\"")) return 0;
    sprintf(path, MODEL_ENUM "%s", instance);
    sprintf(driver, "\"Mouse\\\\%04u\"", slot);
    key = model_key(path, 1);
    return model_set(key, "Driver", driver) &&
           model_set(key, "DeviceDesc", "\"RDC Mouse\"") &&
           model_set(key, "HardwareID", "\"*PNP0F13\"");
}

static struct model_key *model_class(const struct model_key *enumeration)
{
    const char *driver = model_value(enumeration, "Driver");
    char path[128], *out;

    if (!driver || strlen(driver) + sizeof(MODEL_CLASS) > sizeof(path) ||
        *driver++ != '"') return NULL;
    strcpy(path, MODEL_CLASS);
    out = path + strlen(path);
    while (*driver && *driver != '"') {
        if (*driver == '\\' && *++driver != '\\') return NULL;
        *out++ = *driver++;
    }
    *out = 0;
    return model_key(path, 0);
}

static int model_reserve_class(char destinations[][128])
{
    unsigned slot, i;
    char candidate[128];

    for (slot = 0; slot <= 9999; slot++) {
        sprintf(candidate, MODEL_CLASS "Mouse\\%04u", slot);
        if (model_key(candidate, 0)) continue;
        for (i = 0; i < plan.ps2_count; i++)
            if (model_name_is(candidate, destinations[i])) break;
        if (i == plan.ps2_count) return (int)slot;
    }
    return -1;
}

static int model_link_class(const char *instance, const char *driver)
{
    char path[128];

    sprintf(path, MODEL_ENUM "%s", instance);
    return model_set(model_key(path, 1), "Driver", driver);
}

static int model_subkey_path(char *path, size_t capacity, const char *parent,
                             const char *relative, size_t length)
{
    size_t prefix = strlen(parent);

    if (prefix + 2 > capacity || length > capacity - prefix - 2) return 0;
    memcpy(path, parent, prefix);
    path[prefix] = '\\';
    memcpy(path + prefix + 1, relative, length);
    path[prefix + 1 + length] = 0;
    return 1;
}

static int model_restore_ps2(void)
{
    struct model_key *enums[RDCHUP_MAX_PS2], *classes[RDCHUP_MAX_PS2], *destination;
    const struct rdchup_ps2_restore *entry;
    struct rdchup_ps2_subkey subkey;
    const char *loader;
    char path[128], destinations[RDCHUP_MAX_PS2][128], driver[32];
    int slots[RDCHUP_MAX_PS2];
    unsigned i, j, offset;

    for (i = 0; i < plan.ps2_count; i++) {
        entry = &plan.ps2[i];
        slots[i] = -1;
        if (entry->class_key.length > sizeof(destinations[i]) - sizeof(MODEL_CLASS))
            return 0;
        memcpy(destinations[i], MODEL_CLASS, sizeof(MODEL_CLASS) - 1);
        memcpy(destinations[i] + sizeof(MODEL_CLASS) - 1, entry->class_key.data,
               entry->class_key.length);
        destinations[i][sizeof(MODEL_CLASS) - 1 + entry->class_key.length] = 0;
        sprintf(path, MODEL_ENUM "%s", plan.ps2[i].instance);
        enums[i] = model_key(path, 0);
        classes[i] = model_class(enums[i]);
        loader = model_value(classes[i], "DevLoader");
        if (!loader || !model_name_is(loader, "\"RDCHID.VXD\"")) return 0;
    }
    for (i = 0; i < plan.ps2_count; i++) {
        if (!plan.ps2[i].allocate_class) continue;
        slots[i] = model_reserve_class(destinations);
        if (slots[i] < 0) return 0;
        sprintf(destinations[i], MODEL_CLASS "Mouse\\%04u", (unsigned)slots[i]);
    }
    for (i = 0; i < plan.ps2_count; i++) {
        entry = &plan.ps2[i];
        if (!model_name_is(classes[i]->path, destinations[i]))
            for (j = 0; entry->deletes.class_values[j]; j++)
                if (!model_set(classes[i], entry->deletes.class_values[j], NULL)) return 0;
        for (j = 0; entry->deletes.enum_values[j]; j++)
            if (!model_set(enums[i], entry->deletes.enum_values[j], NULL)) return 0;
        if (entry->replace_enum_subkey) {
            if (!model_subkey_path(path, sizeof(path), enums[i]->path,
                                   entry->replace_enum_subkey,
                                   strlen(entry->replace_enum_subkey))) return 0;
            model_delete_tree(path);
        }
    }
    for (i = 0; i < plan.ps2_count; i++) {
        entry = &plan.ps2[i];
        destination = model_key(destinations[i], 0);
        if (destination)
            for (j = 0; entry->destination_class_values[j]; j++)
                if (!model_set(destination, entry->destination_class_values[j], NULL)) return 0;
        if (!model_import(entry->class_section, destinations[i]) ||
            !model_import(entry->enum_section, NULL)) return 0;
        offset = 0;
        while (rdchup_ps2_next_subkey(entry, &offset, &subkey)) {
            if (subkey.in_class &&
                !model_subkey_path(path, sizeof(path), destinations[i],
                                   subkey.relative.data, subkey.relative.length)) return 0;
            if (!model_import(subkey.section, subkey.in_class ? path : NULL)) return 0;
        }
        if (slots[i] >= 0) {
            sprintf(driver, "\"Mouse\\\\%04u\"", (unsigned)slots[i]);
            if (!model_set(enums[i], "Driver", driver)) return 0;
        }
    }
    return 1;
}

static int model_binding_is(const char *instance, const char *driver,
                            const char *name, const char *data)
{
    char path[128];
    const struct model_key *enumeration;
    const char *value;

    sprintf(path, MODEL_ENUM "%s", instance);
    enumeration = model_key(path, 0);
    value = model_value(enumeration, "Driver");
    if (!value || (driver && !model_name_is(value, driver))) return 0;
    value = model_value(model_class(enumeration), name);
    return value && !strcmp(value, data);
}


static void restore_displaced_class(void)
{
    static const char backup[] = REG_HEADER
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0000]\r\n"
        "\"DriverDesc\"=\"Original mouse\"\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\" PS2_ID_A "]\r\n\"Driver\"=\"Mouse\\\\0000\"\r\n";
    struct model_key *saved, *live;
    int ok;

    setup(installed);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].ps2_driver = "Mouse\\0008";
    registry.nodes[0].devloader = "RDCHID.VXD";
    ps2_backup(RDCHUP_REG, backup, sizeof(backup) - 1);
    memset(model_keys, 0, sizeof(model_keys));
    saved = model_key(MODEL_CLASS "Mouse\\0000", 1);
    ok = model_set(saved, "DevLoader", "\"STALE.VXD\"") &&
         model_set(saved, "Data", "hex:ff") && model_bind(PS2_ID_A, 8);
    live = model_key(MODEL_CLASS "Mouse\\0008", 0);
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               model_restore_ps2() &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0000\"", "DriverDesc", "\"Original mouse\"") &&
               !model_value(saved, "DevLoader") && !model_value(live, "DevLoader") &&
               model_binding_is(PS2_ID_A, NULL, "Data", "hex:ff"),
               "restore_displaced_class: clean omitted metadata on the saved class before import");
}

static void shared_ps2_classes(void)
{
    static const char first[] = REG_HEADER CLASS_A ENUM_A;
    static const char i2c_instance[] = "PCI\\I2C\\0000";
    struct model_key *foreign;
    int ok;

    ps2_nodes("VENDOR.VXD");
    registry.count = 3;
    registry.nodes[0].ps2_driver = "Mouse\\0099";
    registry.nodes[1].ps2_driver = "mOuSe\\0012";
    registry.nodes[2].kind = RDCHUP_OTHER;
    registry.nodes[2].class_driver = "MOUSE\\0099";
    ps2_backup(RDCHUP_REG, first, sizeof(first) - 1);
    memset(model_keys, 0, sizeof(model_keys));
    foreign = model_key(MODEL_CLASS "Mouse\\0012", 1);
    ok = model_set(foreign, "DevLoader", "\"VENDOR.VXD\"") &&
         model_set(foreign, "Data", "hex:ff") &&
         model_link_class(PS2_ID_B, "\"Mouse\\\\0012\"") &&
         model_bind(PS2_ID_A, 99) &&
         model_link_class(i2c_instance, "\"Mouse\\\\0099\"");
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.ps2_count == 1 && model_restore_ps2() &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0000\"", "Data", "hex:00,01,\\\r\n  02,03") &&
               model_binding_is(PS2_ID_B, "\"Mouse\\\\0012\"", "DevLoader", "\"VENDOR.VXD\"") &&
               model_binding_is(PS2_ID_B, NULL, "Data", "hex:ff") &&
               model_binding_is(i2c_instance, "\"Mouse\\\\0099\"", "ProviderName", "\"RDC\""),
               "shared_ps2_classes: uninstall preserves the foreign destination and shared live class");

    ps2_nodes("VENDOR.VXD");
    input.system_ini = clean;
    registry.nodes[0].devloader = "*vmouse";
    registry.nodes[0].ps2_driver = "Mouse\\0012";
    registry.nodes[1].ps2_driver = "mOuSe\\0012";
    registry.original.data = first;
    registry.original.length = sizeof(first) - 1;
    memset(model_keys, 0, sizeof(model_keys));
    foreign = model_key(MODEL_CLASS "Mouse\\0012", 1);
    ok = model_set(foreign, "DevLoader", "\"*vmouse\"") &&
         model_link_class(PS2_ID_A, "\"Mouse\\\\0012\"") &&
         model_link_class(PS2_ID_B, "\"Mouse\\\\0012\"");
    REGRESSION(ok && rdchup_install(&input, &plan) == RDCHUP_OK &&
               plan.mouse_inf && plan.ps2_count == 1 && plan.ps2[0].save_pair &&
               plan.ps2[0].allocate_class && model_bind(PS2_ID_A, 0) &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0000\"", "DevLoader", "\"RDCHID.VXD\"") &&
               model_binding_is(PS2_ID_B, "\"Mouse\\\\0012\"", "DevLoader", "\"*vmouse\""),
               "shared_ps2_classes: install binds to a fresh class and preserves the other device");
}

static void shared_smbus_class(void)
{
    static const char peer[] = "PCI\\I2C\\0000";
    static const struct rdchup_smbus_binding saved = {
        "PCI\\SMBUS\\0000", RDCHUP_SMBUS_BOUND, "VENDOR.INF", "VENDOR.VXD"
    };
    struct model_key *shared, *destination, *enumeration;
    const char *const *value;
    int ok;

    setup(clean);
    registry.count = 2;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    own_smbus(0);
    registry.nodes[0].smbus.instance = saved.instance;
    registry.nodes[0].class_driver = "System\\0034";
    registry.nodes[1].kind = RDCHUP_OTHER;
    registry.nodes[1].class_driver = "sYsTeM\\0034";
    input.smbus_backup = &saved;
    input.smbus_backup_count = 1;

    memset(model_keys, 0, sizeof(model_keys));
    shared = model_key(MODEL_CLASS "System\\0034", 1);
    ok = model_set(shared, "DevLoader", "\"RDCHID.VXD\"") &&
         model_set(shared, "DriverDesc", "\"Shared device\"") &&
         model_link_class(saved.instance, "\"System\\\\0034\"") &&
         model_link_class(peer, "\"System\\\\0034\"");
    ok = ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.smbus_count == 1;
    if (ok) {
        for (value = plan.smbus_delete[0].class_values; *value; value++)
            ok = model_set(shared, *value, NULL) && ok;
        enumeration = model_key(MODEL_ENUM "PCI\\SMBUS\\0000", 0);
        for (value = plan.smbus_delete[0].enum_values; *value; value++)
            ok = model_set(enumeration, *value, NULL) && ok;
        destination = plan.smbus_targets[0].allocate_class ?
                      model_key(MODEL_CLASS "System\\0000", 1) : shared;
        ok = ok && model_set(destination, "DevLoader", "\"VENDOR.VXD\"") &&
             model_link_class(saved.instance, plan.smbus_targets[0].allocate_class ?
                              "\"System\\\\0000\"" : "\"System\\\\0034\"");
    }
    REGRESSION(ok && model_binding_is(saved.instance, "\"System\\\\0000\"",
                                      "DevLoader", "\"VENDOR.VXD\"") &&
               model_binding_is(peer, "\"System\\\\0034\"", "DevLoader", "\"RDCHID.VXD\"") &&
               model_binding_is(peer, NULL, "DriverDesc", "\"Shared device\""),
               "shared_smbus_class: uninstall rebinds without changing the shared live class");

    registry.nodes[0].devloader = NULL;
    registry.nodes[0].smbus = smbus_unbound_original;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_inf &&
               !plan.smbus_count && plan.smbus_target_count == 1 &&
               !strcmp(plan.smbus_targets[0].instance, saved.instance) &&
               plan.smbus_targets[0].allocate_class,
               "shared_smbus_class: install rebind with a saved original requires a fresh class");
}

/* Apply the mouse values relevant to these round trips to a new INI snapshot. */
static int apply_mouse_ini(char *ini, unsigned capacity, const char *current_enh)
{
    const struct rdchup_ini_edit *boot = edit("boot", "mouse.drv");
    const struct rdchup_ini_edit *enh = edit("386Enh", "mouse");
    const struct rdchup_ini_edit *saved_boot = edit("RDCHID", "OldMouse");
    const struct rdchup_ini_edit *saved_enh = edit("RDCHID", "Old386Mouse");
    struct rdchup_text mouse;
    static const char format[] =
        "[boot]\nmouse.drv=%.*s\n[386Enh]\nmouse=%.*s\n"
        "[RDCHID]\nOldMouse=%.*s\nOld386Mouse=%.*s\n";

    if (!boot || !saved_boot || !saved_enh) return 0;
    if (enh) {
        mouse = enh->text;
    } else {
        mouse.data = current_enh;
        mouse.length = strlen(current_enh);
    }
    if (boot->text.length + mouse.length + saved_boot->text.length +
        saved_enh->text.length + sizeof(format) > capacity) return 0;
    sprintf(ini, format, (int)boot->text.length, boot->text.data,
            (int)mouse.length, mouse.data,
            (int)saved_boot->text.length, saved_boot->text.data,
            (int)saved_enh->text.length, saved_enh->text.data ? saved_enh->text.data : "");
    input.system_ini = ini;
    return 1;
}

static int pointer_files_are(const char *const *files, int with_vxd)
{
    return files && files[0] && !strcmp(files[0], "RDCMOU.DRV") &&
           files[1] && !strcmp(files[1], "RDCWHL.EXE") &&
           (with_vxd ? files[2] && !strcmp(files[2], "RDCHID.VXD") && !files[3] : !files[2]);
}

static void i2c_only_files(void)
{
    char system_ini[256], win_ini[256];
    int can_apply;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_OTHER;
    input.win_ini = "[windows]\nload=other.exe\n";
    can_apply = rdchup_install(&input, &plan) == RDCHUP_OK;
    REGRESSION(can_apply && plan.install_vxd && !plan.ps2_count && !plan.mouse_inf &&
               pointer_files_are(plan.copy_system_files, 0) && !plan.remove_system_files &&
               !registry.export_count &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, "rdcmou.drv") &&
               plan.set_win_load &&
               text_is(plan.win_load, "other.exe C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE"),
               "i2c_only_files: copy both pointer files before selecting them without PS/2");

    can_apply = can_apply && plan.set_win_load &&
                plan.win_load.length + sizeof("[windows]\nload=\n") <= sizeof(win_ini) &&
                apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    if (can_apply) {
        sprintf(win_ini, "[windows]\nload=%.*s\n",
                (int)plan.win_load.length, plan.win_load.data);
        input.win_ini = win_ini;
    }
    REGRESSION(can_apply && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               pointer_files_are(plan.remove_system_files, 1) && !plan.copy_system_files &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, " MOUSE.DRV") &&
               edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, msmouse.vxd") &&
               plan.set_win_load && text_is(plan.win_load, "other.exe"),
               "i2c_only_files: uninstall restores INI values and removes both pointer files");

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].devloader = "*vmouse";
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.original.data = REG_HEADER CLASS_A ENUM_A;
    registry.original.length = strlen(registry.original.data);
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.mouse_inf &&
               plan.ps2_count == 1 && !plan.copy_system_files,
               "i2c_only_files: PS/2 INF supplies the pointer files when binding a node");

    registry.nodes[0].devloader = "VENDOR.VXD";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.mouse_inf &&
               !plan.ps2_count && pointer_files_are(plan.copy_system_files, 0),
               "i2c_only_files: a foreign PS/2 node still needs the standalone copy");
}

static void ps2_install_backup(void)
{
    static const char single[] = REG_HEADER
        PLATFORM_CLASS("0012") "\r\n" PLATFORM_ENUM(PS2_ID_A);
    static const char multiple[] = "REGEDIT4\r\n"
        PLATFORM_CLASS("0012") "\r\n" PLATFORM_ENUM(PS2_ID_A) "\r\n"
        PLATFORM_CLASS("0034") "\r\n" PLATFORM_ENUM(PS2_ID_B);
    static const char enum_only[] = REG_HEADER PLATFORM_ENUM(PS2_ID_A);
    static const char class_only[] = REG_HEADER PLATFORM_CLASS("0012");

    legacy_ps2_setup();
    input.rdchps[RDCHUP_REG].data = enum_only;
    input.rdchps[RDCHUP_REG].length = sizeof(enum_only) - 1;
    REGRESSION(ps2_backup_error(), "ps2_install_backup: legacy export missing class blocks install");
    input.rdchps[RDCHUP_REG].data = class_only;
    input.rdchps[RDCHUP_REG].length = sizeof(class_only) - 1;
    REGRESSION(ps2_backup_error(), "ps2_install_backup: legacy export missing Enum blocks install");

    input.rdchps[RDCHUP_PRE].data = multiple;
    input.rdchps[RDCHUP_PRE].length = sizeof(multiple) - 1;
    input.rdchps[RDCHUP_REG].length = 0;
    REGRESSION(ps2_backup_error(), "ps2_install_backup: ambiguous legacy export blocks install");

    legacy_ps2_setup();
    input.rdchps[RDCHUP_REG].data = single;
    input.rdchps[RDCHUP_REG].length = sizeof(single) - 1;
    registry.count = 2;
    registry.nodes[1].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[1].ps2_instance = PS2_ID_B;
    registry.nodes[1].devloader = "*vmouse";
    REGRESSION(ps2_backup_error(), "ps2_install_backup: check every PS/2 instance being bound");
    registry.nodes[1].devloader = "Vendor.VXD";
    REGRESSION(ps2_install_uninstall(RDCHUP_REG, 1) &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A PLATFORM_ENUM_VALUES, PLATFORM_CLASS("0012") "\r\n"),
               "ps2_install_backup: unique legacy pair round trips with a foreign node present");

    legacy_ps2_setup();
    ps2_backup(RDCHUP_BAK, single, sizeof(single) - 1);
    REGRESSION(ps2_install_uninstall(RDCHUP_BAK, 1) &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A PLATFORM_ENUM_VALUES, PLATFORM_CLASS("0012") "\r\n"),
               "ps2_install_backup: existing RDCHPS pair without Driver round trips");

    legacy_ps2_setup();
    input.rdchps[RDCHUP_PRE].data = multiple;
    input.rdchps[RDCHUP_PRE].length = sizeof(multiple) - 1;
    registry.count = 2;
    registry.nodes[0].ps2_driver = "mOuSe\\0012";
    registry.nodes[1].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[1].ps2_instance = PS2_ID_B;
    registry.nodes[1].devloader = "*vmouse";
    registry.nodes[1].ps2_driver = "Mouse\\0077";
    REGRESSION(ps2_backup_error(), "ps2_install_backup: live Driver must name a saved class");
    registry.nodes[1].ps2_driver = "Mouse\\0034";
    REGRESSION(ps2_install_uninstall(RDCHUP_PRE, 2) &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A PLATFORM_ENUM_VALUES "\r\n", PLATFORM_CLASS("0012") "\r\n") &&
               ps2_restore_is(1, PS2_ID_B, ENUM_B PLATFORM_ENUM_VALUES, PLATFORM_CLASS("0034") "\r\n"),
               "ps2_install_backup: live Driver resolves multiple pairs through uninstall");

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = single;
    registry.original.length = sizeof(single) - 1;
    REGRESSION(ps2_backup_error(), "ps2_install_backup: fresh export must include Driver");
    registry.original.data = REG_HEADER CLASS_A ENUM_A;
    registry.original.length = strlen(registry.original.data);
    REGRESSION(ps2_install_uninstall(RDCHUP_PRE, 1) &&
               ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A),
               "ps2_install_backup: fresh export with Driver round trips");
}

static void invalid_mouse_backup(void)
{
    static const char *const cases[] = {
        "[boot]\nmouse.drv=rdcmou.drv\n",
        "[boot]\nmouse.drv=rdcmou.drv\n[RDCHID]\nOldMouse=mouse.drv\n",
        "[boot]\nmouse.drv=rdcmou.drv\n[RDCHID]\nOldMouse=rdcmou.drv\nOld386Mouse=\n",
        "[boot]\nmouse.drv=rdcmou.drv\n[RDCHID]\nOldMouse=\nOld386Mouse=\n",
        "[boot]\nmouse.drv=rdcmou.drv\n[RDCHID]\nOldMouse=invalid\nOld386Mouse=\n",
        "[boot]\nmouse.drv=rdcmou.drv\n[RDCHID]\nOldMouse=C:\\WINDOWS\\RDCMOU.DRV\nOld386Mouse=\n"
    };
    unsigned i;

    setup("[boot]\nmouse.drv= \"C:/WINDOWS/SYSTEM/RdCmOu.DrV\" \n");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.install_vxd && !plan.edit_count && !plan.copy_system_files,
               "invalid_mouse_backup: reinstall with RDCMOU.DRV requires OldMouse");

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        setup(cases[i]);
        CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
              !plan.remove_vxd_key && !plan.remove_system_files && !plan.edit_count,
              "require original mouse and 386Enh restore data");
    }
    setup("[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
          "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=*vmd\n");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          edit_is("386Enh", "mouse", RDCHUP_SET, "*vmd"),
          "on 95 Windows may already have used *vmd before a clean installation");
    input.hid_mouse = 1;
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, msmouse.vxd"),
          "a *vmd from before the installation is not put back beside Windows' own mouse driver");
    setup("[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmouse, msmouse.vxd\n"
          "[RDCHID]\nOldMouse=other.drv\nOld386Mouse=*vmd\n");
    input.hid_mouse = 1;
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          edit_is("386Enh", "mouse", RDCHUP_SET, "*vmd"),
          "beside another product's mouse driver it is");
    setup("[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
          "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=*vmouse, msmouse.vxd\n");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, msmouse.vxd"),
          "*vmd written over the line by Windows or an earlier build goes back to the original");
    setup("[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
          "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=\n");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          edit_is("386Enh", "mouse", RDCHUP_DELETE, ""),
          "*vmd over a line that was not there is taken out");
}

static int backup_error_both_ways(void);

static void smbus_platform_refusal(void)
{
    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    reduced_platform_present();
    registry.nodes[0].devloader = "pLaT.vXd";
    registry.nodes[0].smbus = smbus_original;
    REGRESSION(refuses_older_platform(),
               "smbus_platform_refusal: the platform SMBus binding blocks install");
    input.system_ini = other;
    REGRESSION(refuses_older_platform(),
               "smbus_platform_refusal: the binding also blocks a static install");
    input.system_ini = clean;
    registry.nodes[0].devloader = NULL;
    REGRESSION(refuses_older_platform(),
               "smbus_platform_refusal: the observed driver alone blocks install");
    input.smbus_backup = &smbus_unbound_original;
    input.smbus_backup_count = 1;
    REGRESSION(refuses_older_platform(),
               "smbus_platform_refusal: a saved original cannot authorize a rebind");

    registry.nodes[0].devloader = "RDCHID.VXD";
    REGRESSION(refuses_older_platform(),
               "smbus_platform_refusal: an RDCHID loader cannot mask the observed platform driver");
    registry.nodes[0].smbus.driver = "VENDOR.VXD";
    REGRESSION(backup_error_both_ways(),
               "smbus_platform_refusal: conflicting live owners fail even with a saved original");
    registry.nodes[0].smbus = smbus_unbound_original;
    REGRESSION(backup_error_both_ways(),
               "smbus_platform_refusal: an RDCHID loader conflicts with an unbound observation");
    registry.nodes[0].devloader = NULL;
    registry.nodes[0].smbus.state = RDCHUP_SMBUS_UNKNOWN;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.install_vxd && !plan.smbus_target_count,
               "smbus_platform_refusal: a saved original does not supply missing live facts");
    input.system_ini = other;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
               !plan.smbus_target_count,
               "smbus_platform_refusal: a static install needs no SMBus original");
    input.system_ini = clean;

    own_smbus(0);
    input.smbus_backup = &smbus_original;
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK &&
          !plan.smbus_count, "reinstall preserves the original SMBus binding");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.smbus_count == 1 &&
          plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
          !plan.smbus[0].inf && !plan.smbus[0].driver &&
          plan.smbus_delete[0].class_values[0] && plan.smbus_delete[0].enum_values[0],
          "clear the obsolete SMBus binding for redetection");
    CHECK(plan.remove_vxd_key &&
          !strcmp(plan.remove_vxd_key, "System\\CurrentControlSet\\Services\\VxD\\RDCHID"),
          "remove RDCHID static VxD registration on uninstall");
    CHECK(!plan.remove_settings_key, "keep WinHid settings by default");
    input.remove_settings = 1;
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.remove_settings_key &&
          !strcmp(plan.remove_settings_key, "Software\\RDC\\WinHid"),
          "remove WinHid settings when requested");
    input.smbus_backup_count = 0;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
               !plan.smbus_target_count && !plan.smbus_inf,
               "reinstall saves an unbound original without rebinding");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.remove_vxd_key &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND,
               "uninstall clears a reduced-platform binding with no original");
    input.platform_present = 0;
    REGRESSION(backup_error_both_ways(), "missing original without a reduced platform fails");
    registry.nodes[0].devloader = "VENDOR.VXD";
    registry.nodes[0].smbus.driver = registry.nodes[0].devloader;
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && !plan.smbus_count,
          "leave a later SMBus driver in place");
}

static void smbus_missing_instance(void)
{
    setup(clean);
    registry.count = 2;
    registry.nodes[0].kind = registry.nodes[1].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus = smbus_original;
    registry.nodes[1].smbus.instance = "PCI\\SMBUS\\0001";
    own_smbus(0);
    own_smbus(1);
    input.smbus_backup = &smbus_original;
    input.smbus_backup_count = 1;
    CHECK(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.install_vxd,
          "another SMBus instance's backup cannot authorize reinstall");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.remove_vxd_key,
          "another SMBus instance's backup cannot authorize removal");
}

static void smbus_unbound(void)
{
    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus.instance = smbus_original.instance;
    registry.nodes[0].smbus.state = RDCHUP_SMBUS_UNBOUND;
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_inf &&
          plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND,
          "record an explicitly unbound SMBus instance");
    input.smbus_backup = &smbus_unbound_original;
    input.smbus_backup_count = 1;
    own_smbus(0);
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.smbus_count,
          "reinstall accepts the saved unbound state for this instance");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.smbus_count == 1 &&
          plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
          !strcmp(plan.smbus[0].instance, smbus_original.instance),
          "plan to unbind the originally unbound SMBus instance");
}

/* Windows 98 binds a System-class SMBus controller with MACHINE.INF or a
   chipset INF and no DevLoader: it is bindable, and its INF is saved as
   the bound original and applied again on removal. */
static int deletes_value(const char *const *, const char *);

static void smbus_inf_only_original(void)
{
    struct rdchup_smbus_binding saved;
    int installed_binding;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].class_driver = "System\\0002";
    registry.nodes[0].smbus.instance = smbus_original.instance;
    registry.nodes[0].smbus.state = RDCHUP_SMBUS_BOUND;
    registry.nodes[0].smbus.inf = "MACHINE.INF";
    installed_binding = rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
                        plan.smbus_inf && !strcmp(plan.smbus_inf, "RDCSMBD.INF") &&
                        plan.smbus_target_count == 1 && plan.smbus_count == 1 &&
                        !strcmp(plan.smbus_targets[0].instance, smbus_original.instance) &&
                        plan.smbus[0].state == RDCHUP_SMBUS_BOUND &&
                        !strcmp(plan.smbus[0].inf, "MACHINE.INF") && !plan.smbus[0].driver;
    REGRESSION(installed_binding,
               "smbus_inf_only_original: an INF binding with no loader is saved and bound");
    saved = plan.smbus[0];
    input.smbus_backup = &saved;
    input.smbus_backup_count = 1;
    own_smbus(0);
    registry.nodes[0].class_driver = "System\\0002";
    REGRESSION(installed_binding && rdchup_install(&input, &plan) == RDCHUP_OK &&
               !plan.smbus_count && !plan.smbus_target_count,
               "smbus_inf_only_original: reinstall keeps the saved INF original");
    REGRESSION(installed_binding && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 1 && plan.smbus_target_count == 1 &&
               plan.smbus[0].state == RDCHUP_SMBUS_BOUND &&
               !strcmp(plan.smbus[0].inf, "MACHINE.INF") && !plan.smbus[0].driver &&
               deletes_value(plan.smbus_delete[0].class_values, "DevLoader") &&
               deletes_value(plan.smbus_delete[0].class_values, "InfPath") &&
               deletes_value(plan.smbus_delete[0].enum_values, "Driver"),
               "smbus_inf_only_original: uninstall clears RDCHID and applies the saved INF again");

    /* The INF must still be an original, and a loader still needs its name. */
    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus.instance = smbus_original.instance;
    registry.nodes[0].smbus.state = RDCHUP_SMBUS_BOUND;
    registry.nodes[0].smbus.inf = "RDCSMBD.INF";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.install_vxd,
               "smbus_inf_only_original: an RDCSMBD.INF binding with no loader is refused");
    registry.nodes[0].smbus.inf = "MACHINE.INF";
    registry.nodes[0].devloader = "VENDOR.VXD";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR && !plan.install_vxd,
               "smbus_inf_only_original: a loader not named in the binding is refused");
}

static void smbus_vendor_install(void)
{
    static const struct rdchup_smbus_binding vendor = {
        "PCI\\SMBUS\\0001", RDCHUP_SMBUS_BOUND, "VENDOR.INF", "VENDOR.VXD"
    };

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].devloader = vendor.driver;
    registry.nodes[0].smbus = vendor;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
               !plan.smbus_inf && !plan.smbus_id &&
               !plan.smbus_count && !plan.smbus_target_count,
               "smbus_vendor_install: vendor-only controller has no SMBus bind plan");

    registry.count = 2;
    registry.nodes[1].kind = RDCHUP_SMBUS;
    registry.nodes[1].smbus.instance = smbus_original.instance;
    registry.nodes[1].smbus.state = RDCHUP_SMBUS_UNBOUND;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_inf &&
               !strcmp(plan.smbus_inf, "RDCSMBD.INF") &&
               plan.smbus_count == 1 && plan.smbus_target_count == 1 &&
               !strcmp(plan.smbus_targets[0].instance, smbus_original.instance) &&
               !strcmp(plan.smbus[0].instance, smbus_original.instance) &&
               plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND,
               "smbus_vendor_install: vendor and unbound controllers bind only the unbound one");

    registry.nodes[0].smbus.state = RDCHUP_SMBUS_UNKNOWN;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_target_count == 1,
               "smbus_vendor_install: incomplete vendor backup data does not block install");
}

static void smbus_vendor_takeover(void)
{
    struct rdchup_smbus_binding saved;
    char system_ini[256];
    int installed_binding, reinstall_leaves_vendor, uninstall_leaves_vendor;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus = smbus_unbound_original;
    reduced_platform_present();
    installed_binding = rdchup_install(&input, &plan) == RDCHUP_OK &&
                        plan.smbus_target_count == 1 && plan.smbus_count == 1 &&
                        apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    saved = plan.smbus[0];
    input.smbus_backup = &saved;
    input.smbus_backup_count = 1;
    registry.nodes[0].devloader = "VENDOR.VXD";
    registry.nodes[0].smbus.state = RDCHUP_SMBUS_BOUND;
    registry.nodes[0].smbus.inf = "VENDOR.INF";
    registry.nodes[0].smbus.driver = registry.nodes[0].devloader;
    reinstall_leaves_vendor = rdchup_install(&input, &plan) == RDCHUP_OK &&
                             !plan.smbus_inf && !plan.smbus_target_count && !plan.smbus_count;
    uninstall_leaves_vendor = rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
                             !plan.smbus_target_count && !plan.smbus_count &&
                             plan.remove_smbus_backup;
    CHECK(uninstall_leaves_vendor, "uninstall leaves the later SMBus owner and retires the backup");
    REGRESSION(installed_binding && reinstall_leaves_vendor && uninstall_leaves_vendor,
               "smbus_vendor_takeover: reinstall and uninstall leave the later vendor driver");
}

static void diagnostics_cleanup(void)
{
    static const char diagnostics_key[] = "Software\\RDC\\WinHid\\Diagnostics";

    setup(clean);
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.remove_diagnostics_key &&
               !strcmp(plan.remove_diagnostics_key, diagnostics_key) && !plan.remove_settings_key,
               "diagnostics_cleanup: remove Diagnostics while keeping settings");
    input.remove_settings = 1;
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.remove_diagnostics_key &&
               !strcmp(plan.remove_diagnostics_key, diagnostics_key) && plan.remove_settings_key &&
               !strcmp(plan.remove_settings_key, "Software\\RDC\\WinHid"),
               "diagnostics_cleanup: plan both key removals when requested");
    input.system_ini = "[boot]\nmouse.drv=rdcmou.drv\n";
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
          !plan.remove_diagnostics_key && !plan.remove_settings_key &&
          !plan.remove_ps2_backups && !plan.remove_smbus_backup,
          "diagnostics_cleanup: backup failure clears key and snapshot removals");
}

static void quoted_ini(void)
{
    setup("[boot]\nmouse.drv= \t\" C:/WINDOWS/SYSTEM/mouse.drv \" \t\n"
          "[boot.description]\nmouse.drv= \t'Windows Mouse' \t\n"
          "[386Enh]\nmouse= \t'*vmouse' \t\n");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.copy_system_files &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, "rdcmou.drv") &&
               edit_is("RDCHID", "OldMouse", RDCHUP_SET, " \t\" C:/WINDOWS/SYSTEM/mouse.drv \" \t") &&
               edit_is("RDCHID", "OldMouseDesc", RDCHUP_SET, " \t'Windows Mouse' \t") &&
               edit_is("RDCHID", "Old386Mouse", RDCHUP_SET, " \t'*vmouse' \t"),
               "quoted_ini: install recognizes quoted mouse.drv and saves original values");

    setup("[boot]\nmouse.drv=\"rdcmou.drv\"\n"
          "[boot.description]\nmouse.drv= ' PS/2 Pointing Device (RDC) '\n"
          "[386Enh]\nmouse= \" *vmouse, msmouse.vxd \"\n"
          "[RDCHID]\nOldMouse= \t\" C:/WINDOWS/SYSTEM/mouse.drv \" \t\n"
          "OldMouseDesc= \t'Windows Mouse' \t\nOld386Mouse= \t'*vmouse' \t\n");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.copy_system_files &&
               !edit("boot", "mouse.drv") && !edit("boot.description", "mouse.drv") &&
               !edit("386Enh", "mouse"),
               "quoted_ini: reinstall recognizes all three quoted RDC mouse values");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.remove_system_files &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, " \t\" C:/WINDOWS/SYSTEM/mouse.drv \" \t") &&
               edit_is("boot.description", "mouse.drv", RDCHUP_SET, " \t'Windows Mouse' \t") &&
               edit_is("386Enh", "mouse", RDCHUP_SET, " \t'*vmouse' \t"),
               "quoted_ini: uninstall restores original text before removing the quoted RDC driver");

    setup("[boot]\nmouse.drv=\"rdcmou.drv\"\n");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.remove_system_files,
               "quoted_ini: uninstall without originals keeps the quoted RDC driver");

    setup(clean);
    input.win_ini = "[windows]\nload=keep.exe\nrun='RDCWHL'";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK &&
               !plan.set_win_load && !plan.set_win_run,
               "quoted_ini: install recognizes the quoted wheel entry in run");
    input.win_ini = "[windows]\nload=\" C:/WINDOWS/SYSTEM/RdCwHl.ExE \",keep.exe\n"
                    "run='RDCWHL' \"D:/Long Folder/RDCWHL.EXE\"";
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.set_win_load && text_is(plan.win_load, "keep.exe") &&
               plan.set_win_run && text_is(plan.win_run, "\"D:/Long Folder/RDCWHL.EXE\""),
               "quoted_ini: uninstall removes quoted wheel entries and keeps quoted foreign paths");

    setup("[boot]\nmouse.drv=\"mouse.drv'\n");
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.copy_system_files,
          "quoted_ini: unmatched quotes do not identify the Windows driver");
    setup("[boot]\nmouse.drv='rdcmou.drv'\n[RDCHID]\nOldMouse='mouse.drv'\n"
          "Old386Mouse='C:/Long Folder/RDCHID.VXD'\n");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.remove_system_files,
               "quoted_ini: reject an owned file in a quoted saved mouse list");
}

static void wheel_extensions(void)
{
    setup(clean);
    input.win_ini = "[windows]\nload=RDCWHL.BAT\nrun=D:RdCwHl.ExE.old\n";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
               text_is(plan.win_load, "RDCWHL.BAT C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE"),
               "wheel_extensions: install appends EXE alongside other RDCWHL extensions");
    input.win_ini = "[windows]\nload=RDCWHL.BAT C:/WINDOWS/SYSTEM/RdCwHl.ExE\n";
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
               text_is(plan.win_load, "RDCWHL.BAT"),
               "wheel_extensions: uninstall keeps RDCWHL.BAT");

}

static void wheel_startup(void)
{
    static const char wheel[] = "C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE";
    static char long_ini[1060];
    const char *key = "[windows]\nload=";

    setup(clean);
    input.win_ini = "[windows]\nload=\n";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
          text_is(plan.win_load, wheel), "wheel: fresh install appends the helper");

    setup(installed);
    input.win_ini = "[windows]\nload=other.exe,\tC:\\WINDOWS\\SYSTEM\\RdCwHl.ExE\n";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.copy_system_files &&
          !plan.set_win_load, "wheel: reinstall does not duplicate load entry");
    input.win_ini = "[windows]\nload=other.exe\nrun=C:/WINDOWS/SYSTEM/RDCWHL\n";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.copy_system_files &&
          !plan.set_win_load, "wheel: reinstall recognizes the helper in run");

    setup(clean);
    input.win_ini = "[windows]\nLOAD=one.exe,  two.exe\tthree.exe\nrun=unrelated.exe\n";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
          text_is(plan.win_load, "one.exe,  two.exe\tthree.exe C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE"),
          "wheel: keep other programs, order and separators");

    setup(other);
    input.win_ini = "[windows]\nload=PLATWHL.exe\n";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && !plan.mouse_inf &&
          !plan.set_win_load, "wheel: foreign mouse leaves startup alone");

    setup(installed);
    input.win_ini = "[windows]\nload=C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE\n";
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
          text_is(plan.win_load, ""), "wheel: uninstall removes the only entry");
    input.win_ini = "[windows]\nload=first.exe,\tC:/WINDOWS/SYSTEM/rdcwhl.exe new.exe,rdcwhl\n";
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
          text_is(plan.win_load, "first.exe,\tnew.exe"), "wheel: uninstall preserves later edits");

    setup(clean);
    input.win_ini = "[windows]\nrun=other.exe\n";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
          text_is(plan.win_load, wheel), "wheel: create missing load line");
    input.win_ini = "[desktop]\nload=other.exe\n";
    input.system_directory = "C:\\WINDOWS\\SYSTEM\\";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
          text_is(plan.win_load, wheel), "wheel: create missing windows section");

    input.win_ini = NULL;
    CHECK(rdchup_install(&input, &plan) == RDCHUP_READ_ERROR && !plan.set_win_load &&
          !plan.install_vxd && !plan.edit_count, "wheel: unreadable WIN.INI blocks install");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_READ_ERROR && !plan.set_win_load &&
          !plan.remove_vxd_key && !plan.edit_count, "wheel: unreadable WIN.INI blocks uninstall");
    input.win_ini = "[windows]\nload=keep.exe\n";
    input.system_directory = "C:\\Program Files\\SYSTEM";
    input.win_ini = "[windows]\nload=keep.exe\nrun=\"C:\\Program Files\\SYSTEM\\RDCWHL.EXE\"\n";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
               !plan.set_win_load && !plan.set_win_run,
               "wheel_spaced_system: reuse quoted run entry");
    input.win_ini = "[windows]\nload=keep.exe\n";
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && plan.install_vxd &&
               plan.set_win_load && text_is(plan.win_load, "keep.exe RDCWHL.EXE"),
               "wheel_spaced_system: append a bare executable name");

    strcpy(long_ini, key);
    memset(long_ini + strlen(key), 'x', 1010);
    long_ini[strlen(key) + 1010] = 0;
    input.win_ini = long_ini;
    input.system_directory = "C:\\WINDOWS\\SYSTEM";
    CHECK(rdchup_install(&input, &plan) == RDCHUP_READ_ERROR && !plan.set_win_load &&
          !plan.mouse_inf && !plan.install_vxd && !plan.edit_count,
          "wheel: append overflow leaves an empty error plan");
    memset(long_ini + strlen(key), 'x', 1024);
    strcpy(long_ini + strlen(key) + 1024, " RDCWHL.EXE");
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_READ_ERROR && !plan.set_win_load &&
          !plan.remove_vxd_key, "wheel: oversized remaining list blocks uninstall");
}

static void wheel_run_roundtrip(void)
{
    static const char startup[] =
        "[windows]\nload=one.exe, C:/WINDOWS/SYSTEM/RDCWHL.EXE two.exe\n"
        "run=first.exe,\tC:/Windows/SYSTEM/rdcwhl.exe D:/Tools/RDCWHL.exe"
        " new.exe,rdcwhl RDCWHL.BAT\n";
    char system_ini[256];
    int can_apply;

    setup(clean);
    input.win_ini = startup;
    input.system_directory = "C:\\WINDOWS\\SYSTEM\\";
    can_apply = rdchup_install(&input, &plan) == RDCHUP_OK &&
                !plan.set_win_load && !plan.set_win_run &&
                apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    REGRESSION(can_apply && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.set_win_load && text_is(plan.win_load, "one.exe, two.exe") &&
               plan.set_win_run &&
               text_is(plan.win_run, "first.exe,\tD:/Tools/RDCWHL.exe new.exe,RDCWHL.BAT"),
               "wheel_run_roundtrip: uninstall filters both startup lists independently");

    setup(clean);
    input.win_ini = "[windows]\nload=other.exe\nrun=RDCWHL.EXE\n";
    can_apply = rdchup_install(&input, &plan) == RDCHUP_OK &&
                !plan.set_win_load && !plan.set_win_run &&
                apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    REGRESSION(can_apply && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               !plan.set_win_load && plan.set_win_run && text_is(plan.win_run, ""),
               "wheel_run_roundtrip: install reuses run and uninstall empties it");
}

static void wheel_other_copy_roundtrip(void)
{
    static const char run[] = "other.exe D:/Tools/RDCWHL \\RDCWHL.exe C:RDCWHL.EXE";
    char system_ini[256];
    char win_ini[sizeof(plan.win_load_buffer) + sizeof(run) +
                 sizeof("[windows]\nload=\nrun=\n") - 2];
    int can_apply;

    setup(clean);
    sprintf(win_ini, "[windows]\nload=D:/Tools/RDCWHL.EXE\nrun=%s\n", run);
    input.win_ini = win_ini;
    can_apply = rdchup_install(&input, &plan) == RDCHUP_OK && plan.set_win_load &&
                text_is(plan.win_load,
                        "D:/Tools/RDCWHL.EXE C:\\WINDOWS\\SYSTEM\\RDCWHL.EXE") &&
                !plan.set_win_run &&
                apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    if (can_apply)
        sprintf(win_ini, "[windows]\nload=%s\nrun=%s\n", plan.win_load_buffer, run);
    REGRESSION(can_apply && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.set_win_load && text_is(plan.win_load, "D:/Tools/RDCWHL.EXE") &&
               !plan.set_win_run,
               "wheel_other_copy_roundtrip: only the system copy counts as installed");
}

static void wheel_run_overflow(void)
{
    static const char prefix[] = "[windows]\nload=RDCWHL.EXE\nrun=";
    char win_ini[1100];

    setup(installed);
    strcpy(win_ini, prefix);
    memset(win_ini + sizeof(prefix) - 1, 'x', 1024);
    strcpy(win_ini + sizeof(prefix) - 1 + 1024, " RDCWHL.EXE\n");
    input.win_ini = win_ini;
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_READ_ERROR &&
               !plan.set_win_load && !plan.set_win_run && !plan.remove_system_files,
               "wheel_run_overflow: oversized rewritten run clears the uninstall plan");

    win_ini[sizeof(prefix) - 1 + 1024] = '\0';
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          plan.set_win_load && !plan.set_win_run, "wheel_run_overflow: untouched run needs no buffer");
}

static int static_vxd_only(const char *mouse_driver)
{
    static const char message[] =
        "The mouse driver in SYSTEM.INI (%s) is not Windows' own; "
        "it was left as it is, and the RDC mouse driver was not installed.";

    return plan.install_vxd && plan.message && !strcmp(plan.message, message) &&
           text_is(plan.message_mouse, mouse_driver) &&
           !plan.mouse_inf && !plan.smbus_inf && !plan.smbus_id &&
           !plan.ps2_count && !plan.smbus_count && !plan.copy_system_files &&
           !plan.edit_count && !plan.ps2_backup_name &&
           !plan.set_win_load && !plan.set_win_run && !registry.export_count;
}

static int removes_static_vxd(void)
{
    const char *const *file;

    if (!plan.remove_vxd_key ||
        strcmp(plan.remove_vxd_key, "System\\CurrentControlSet\\Services\\VxD\\RDCHID"))
        return 0;
    for (file = plan.remove_system_files; file && *file; file++)
        if (!strcmp(*file, "RDCHID.VXD")) return 1;
    return 0;
}

static void static_vxd_roundtrip(void)
{
    setup(other);
    registry.count = 2;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].devloader = "*vmouse";
    registry.nodes[1].kind = RDCHUP_SMBUS;
    registry.nodes[1].smbus.instance = smbus_original.instance;
    registry.nodes[1].smbus.state = RDCHUP_SMBUS_UNBOUND;
    input.win_ini = "[windows]\nload=other.exe\nrun=vendor.exe\n";

    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && static_vxd_only("Other.Drv") &&
               rdchup_uninstall(&input, &plan) == RDCHUP_OK && removes_static_vxd() &&
               !plan.edit_count && !plan.ps2_count && !plan.smbus_count &&
               !plan.set_win_load && !plan.set_win_run,
               "static_vxd_roundtrip: clean VxD-only install and uninstall leave pointer state alone");
}

static void setup_foreign_platform(void)
{
    static char foreign[sizeof(platform)];
    char *driver;

    strcpy(foreign, platform);
    driver = strstr(foreign, "mouse.drv=mouse.drv");
    if (driver) driver[sizeof("mouse.drv=") - 1] = 'X';
    setup(foreign);
    load_platform();
    registry.nodes[0].devloader = "*vmouse";
    registry.nodes[1].devloader = NULL;
    registry.nodes[1].smbus = smbus_unbound_original;
    registry.original.data = REG_HEADER CLASS_A ENUM_A;
    registry.original.length = strlen(registry.original.data);
    input.win_ini = "[windows]\nload=PLATWHL.exe\n";
}

static void static_vxd_platform_roundtrip(void)
{
    setup_foreign_platform();

    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_OK && static_vxd_only("Xouse.drv") &&
               rdchup_uninstall(&input, &plan) == RDCHUP_OK && removes_static_vxd() &&
               !plan.edit_count && !plan.ps2_count && !plan.smbus_count && !plan.set_win_load,
               "static_vxd_platform_roundtrip: preserve platform bindings, switches and startup");
}

static void static_vxd_to_full_roundtrip(void)
{
    struct rdchup_smbus_binding saved;
    int can_apply;

    setup_foreign_platform();
    can_apply = rdchup_install(&input, &plan) == RDCHUP_OK && static_vxd_only("Xouse.drv");

    /* The stock mouse allows the full install on the reduced platform. */
    input.system_ini = platform;
    can_apply = can_apply && rdchup_install(&input, &plan) == RDCHUP_OK &&
                plan.install_vxd && plan.mouse_inf && plan.ps2_count == 1 &&
                plan.smbus_inf && plan.smbus_count == 1 &&
                edit_is("RDCHID", "OldMouse", RDCHUP_SET, "mouse.drv") &&
                edit_is("boot", "mouse.drv", RDCHUP_SET, "rdcmou.drv") &&
                ps2_apply_backup(RDCHUP_REG);
    if (can_apply) {
        saved = plan.smbus[0];
        input.smbus_backup = &saved;
        input.smbus_backup_count = 1;
        input.system_ini = installed;
        registry.nodes[0].devloader = "RDCHID.VXD";
        own_smbus(1);
        can_apply = rdchup_uninstall(&input, &plan) == RDCHUP_OK && removes_static_vxd() &&
                    ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A) && plan.smbus_count == 1 &&
                    plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
                    edit_is("boot", "mouse.drv", RDCHUP_SET, "mouse.drv") &&
                    !edit("PLATDRV", "Options");
    }
    REGRESSION(can_apply,
               "static_vxd_to_full_roundtrip: later full install saves and restores the originals");
}

static void static_vxd_reinstall_roundtrip(void)
{
    static const char ini[] =
        "[boot]\nmouse.drv=Other.Drv\n"
        "[PLATDRV]\nOptions=/D /NOPS2 /NOKBC /NOSMB\n"
        "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=*vmouse, msmouse.vxd\n";
    static const char backup[] = REG_HEADER ENUM_A CLASS_A;
    int reinstall;

    setup(ini);
    load_platform();
    registry.nodes[0].devloader = "RDCHID.VXD";
    own_smbus(1);
    input.smbus_backup = &smbus_original;
    input.smbus_backup_count = 1;
    ps2_backup(RDCHUP_REG, backup, sizeof(backup) - 1);

    reinstall = rdchup_install(&input, &plan) == RDCHUP_OK && static_vxd_only("Other.Drv");
    REGRESSION(reinstall && rdchup_uninstall(&input, &plan) == RDCHUP_OK && removes_static_vxd() &&
               plan.ps2_count == 1 && ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A) &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND && !edit("boot", "mouse.drv") &&
               !edit("PLATDRV", "Options"),
               "static_vxd_reinstall_roundtrip: keep prior backups for uninstall with a foreign mouse");
}

static void ps2_backup_lifetime(void)
{
    static const char first[] = REG_HEADER CLASS_A ENUM_A;
    static const char second[] = REG_HEADER CLASS_B
        "[HKEY_LOCAL_MACHINE\\Enum\\" PS2_ID_A "]\r\n\"Driver\"=\"Mouse\\\\0034\"\r\n";
    const char *const *files;
    char system_ini[256];
    int can_apply;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = first;
    registry.original.length = sizeof(first) - 1;
    can_apply = rdchup_install(&input, &plan) == RDCHUP_OK && plan.mouse_inf &&
                ps2_apply_backup(RDCHUP_PRE) &&
                apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    registry.nodes[0].devloader = "RDCHID.VXD";
    can_apply = can_apply && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
                ps2_restore_is(0, PS2_ID_A, ENUM_A, CLASS_A);
    files = plan.remove_ps2_backups;
    if (can_apply && files && files[0] && !strcmp(files[0], "RDCHPS.REG") &&
        files[1] && !strcmp(files[1], "RDCHPS.BAK") &&
        files[2] && !strcmp(files[2], "RDCHPS.PRE") && !files[3]) {
        memset(input.rdchps, 0, sizeof(input.rdchps));
        input.ps2_backup_count = 0;
    }
    input.system_ini = clean;
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = second;
    registry.original.length = sizeof(second) - 1;
    REGRESSION(can_apply && rdchup_install(&input, &plan) == RDCHUP_OK && plan.ps2_count == 1 &&
               plan.ps2[0].save_pair && text_is(plan.ps2[0].class_section, CLASS_B) &&
               registry.export_count == 2,
               "ps2_backup_lifetime: a new install saves the new original after uninstall");
}

static void late_ps2_roundtrip(void)
{
    static const char first[] = REG_HEADER CLASS_A ENUM_A;
    static const char identical[] = REG_HEADER
        "[hkey_local_machine\\system\\currentcontrolset\\services\\class\\mOuSe\\0012]\r\n"
        "; The class name and whitespace can differ between exports.\r\n"
        "\"DevLoader\"=\"*vmouse\"\r\n\"Data\"=hex:00,01,\\\r\n  02,03\r\n\r\n"
        "[HKEY_LOCAL_MACHINE\\Enum\\" PS2_ID_B "]\r\n\"Driver\"=\"mOuSe\\\\0012\"\r\n";
    static const char class_second[] =
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012]\r\n"
        "\"DevLoader\"=\"*vmouse\"\r\n\"Data\"=hex:04\r\n";
    static const char enum_second[] =
        "[HKEY_LOCAL_MACHINE\\Enum\\" PS2_ID_B "]\r\n\"Driver\"=\"Mouse\\\\0012\"\r\n";
    char second[512];
    char system_ini[256];
    int ok;

    setup(clean);
    ok = rdchup_install(&input, &plan) == RDCHUP_OK && !plan.mouse_inf &&
         !registry.export_count &&
         apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");

    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = first;
    registry.original.length = sizeof(first) - 1;
    ok = ok && rdchup_install(&input, &plan) == RDCHUP_OK && plan.mouse_inf &&
         plan.ps2_count == 1 && registry.export_count == 1 &&
         !edit("RDCHID", "OldMouse") && !edit("RDCHID", "Old386Mouse") &&
         ps2_apply_backup(RDCHUP_PRE);
    registry.nodes[0].devloader = "RDCHID.VXD";
    memset(model_keys, 0, sizeof(model_keys));
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.ps2_count == 1 && model_bind(PS2_ID_A, 12) && model_restore_ps2() &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0012\"", "Data", "hex:00,01,\\\r\n  02,03") &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, " MOUSE.DRV") &&
               edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, msmouse.vxd"),
               "late_ps2_roundtrip: none then one restores the original INI and PS/2 pair");

    /* A later devnode can reuse the original class key of an earlier one. */
    sprintf(second, "%s%s%s", REG_HEADER, class_second, enum_second);

    /* Seed a successful first install with an earlier installer backup. */
    ps2_nodes("*vmouse");
    ps2_backup(RDCHUP_BAK, first, sizeof(first) - 1);
    registry.second.data = second;
    registry.second.length = strlen(second);
    ok = rdchup_install(&input, &plan) == RDCHUP_OK && plan.mouse_inf &&
         plan.ps2_count == 1 && plan.ps2[0].save_pair &&
         !strcmp(plan.ps2[0].instance, PS2_ID_B) && registry.export_count == 1 &&
         !edit("RDCHID", "OldMouse") && !edit("RDCHID", "Old386Mouse") &&
         ps2_apply_backup(RDCHUP_BAK);
    registry.nodes[1].devloader = "RDCHID.VXD";
    ok = ok && rdchup_install(&input, &plan) == RDCHUP_OK && registry.export_count == 1;
    memset(model_keys, 0, sizeof(model_keys));
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == 2 &&
               model_bind(PS2_ID_A, 12) && model_bind(PS2_ID_B, 99) &&
               model_set(model_key(MODEL_CLASS "Mouse\\0000", 1), "Data", "hex:ff") &&
               model_restore_ps2() &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0012\"", "Data", "hex:00,01,\\\r\n  02,03") &&
               model_binding_is(PS2_ID_B, "\"Mouse\\\\0001\"", "Data", "hex:04") &&
               !strcmp(model_value(model_key(MODEL_CLASS "Mouse\\0000", 0), "Data"), "hex:ff"),
               "late_ps2_roundtrip: reused class key restores both devices' original settings");

    memset(model_keys, 0, sizeof(model_keys));
    registry.nodes[0].ps2_driver = "Mouse\\0099";
    registry.nodes[1].ps2_driver = "Mouse\\0012";
    registry.saved[0].contents.data = identical;
    registry.saved[0].contents.length = sizeof(identical) - 1;
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.ps2_count == 2 &&
               model_bind(PS2_ID_A, 99) && model_bind(PS2_ID_B, 12) &&
               model_restore_ps2() &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0000\"", "Data", "hex:00,01,\\\r\n  02,03") &&
               model_binding_is(PS2_ID_B, "\"Mouse\\\\0012\"", "Data", "hex:00,01,\\\r\n  02,03"),
               "late_ps2_roundtrip: a later live owner keeps its saved class even with identical values");

    ps2_nodes("RDCHID.VXD");
    ps2_backup(RDCHUP_BAK, first, sizeof(first) - 1);
    registry.second.data = second;
    registry.second.length = strlen(second);
    REGRESSION(ps2_backup_error() && !registry.export_count,
               "late_ps2_roundtrip: an owned instance without a saved pair cannot be exported");

    ps2_nodes(NULL);
    ps2_backup(RDCHUP_BAK, REG_HEADER CLASS_A PLATFORM_ENUM(PS2_ID_A),
               sizeof(REG_HEADER CLASS_A PLATFORM_ENUM(PS2_ID_A)) - 1);
    REGRESSION(ps2_backup_error() && !registry.export_count,
               "late_ps2_roundtrip: an owned instance requires a saved Driver");
}

static void late_smbus_roundtrip(void)
{
    static const struct rdchup_smbus_binding second = {
        "PCI\\SMBUS\\0001", RDCHUP_SMBUS_UNBOUND, NULL, NULL
    };
    struct rdchup_smbus_binding saved[2];
    char system_ini[256];
    int ok;

    setup(clean);
    ok = rdchup_install(&input, &plan) == RDCHUP_OK && !plan.smbus_count &&
         !plan.smbus_inf &&
         apply_mouse_ini(system_ini, sizeof(system_ini), "*vmouse, msmouse.vxd");
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus = smbus_unbound_original;
    reduced_platform_present();
    ok = ok && rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_inf &&
         plan.smbus_count == 1 &&
         !edit("RDCHID", "OldMouse") && !edit("RDCHID", "Old386Mouse");
    saved[0] = plan.smbus[0];
    input.smbus_backup = saved;
    input.smbus_backup_count = 1;
    own_smbus(0);
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
               edit_is("boot", "mouse.drv", RDCHUP_SET, " MOUSE.DRV"),
               "late_smbus_roundtrip: none then one restores the original binding and INI");

    registry.count = 2;
    registry.nodes[1].kind = RDCHUP_SMBUS;
    registry.nodes[1].smbus = second;
    own_smbus(1);
    input.platform_present = 0;
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.smbus_count && !plan.install_vxd,
               "late_smbus_roundtrip: an owned instance requires a saved binding");
    reduced_platform_present();
    registry.nodes[1].devloader = NULL;
    registry.nodes[1].smbus = second;
    ok = ok && rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_inf &&
         plan.smbus_count == 1 && !strcmp(plan.smbus[0].instance, second.instance) &&
         plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND;
    saved[1] = plan.smbus[0];
    input.smbus_backup_count = 2;
    own_smbus(1);
    ok = ok && rdchup_install(&input, &plan) == RDCHUP_OK && !plan.smbus_count;
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 2 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
               !strcmp(plan.smbus[1].instance, second.instance) &&
               plan.smbus[1].state == RDCHUP_SMBUS_UNBOUND,
               "late_smbus_roundtrip: one then two preserves both unbound originals");
}

static void late_platform_ps2_refusal(void)
{
    static const char first[] = REG_HEADER CLASS_A ENUM_A;

    ps2_nodes("pLaT.VxD");
    reduced_platform_present();
    ps2_backup(RDCHUP_BAK, first, sizeof(first) - 1);
    REGRESSION(refuses_older_platform(),
               "late_platform_ps2_refusal: a late platform binding blocks reinstall");
}

static void smbus_backup_lifetime(void)
{
    int restored;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus = smbus_original;
    own_smbus(0);
    reduced_platform_present();
    input.smbus_backup = &smbus_original;
    input.smbus_backup_count = 1;

    restored = rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 1 && plan.remove_smbus_backup &&
               plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND;
    if (restored) {
        input.smbus_backup = NULL;
        input.smbus_backup_count = 0;
    }

    registry.nodes[0].devloader = NULL;
    registry.nodes[0].smbus = smbus_unbound_original;
    REGRESSION(restored && rdchup_install(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
               !strcmp(plan.smbus[0].instance, smbus_original.instance),
               "smbus_backup_lifetime: a new install saves the new binding after uninstall");
}


static int backup_error_both_ways(void)
{
    int refused = rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
                  !plan.install_vxd && !plan.smbus_count && !plan.ps2_count &&
                  !plan.set_win_load && !plan.edit_count;
    return (rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
            !plan.remove_system_files && !plan.remove_vxd_key &&
            !plan.smbus_count && !plan.ps2_count && !plan.edit_count) && refused;
}

static void unsafe_original_roundtrip(void)
{
    static const char self_class[] = REG_HEADER
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012]\r\n"
        "\"dEvLoAdEr\"=\"C:\\\\Windows\\\\SYSTEM\\\\RdChId.VxD\"\r\n" ENUM_A;
    static const char platform_class[] = REG_HEADER
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012]\r\n"
        "\"DevLoader\"=\"PLAT.VXD\"\r\n" ENUM_A;
    static const char saved_mouse[] =
        "[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
        "[RDCHID]\nOldMouse=C:/WINDOWS/SYSTEM/RDCMOU.DRV\nOld386Mouse=*vmouse\n";
    static const char saved_wheel[] =
        "[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
        "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=*vmouse, C:/WINDOWS/SYSTEM/rDcWhL\n";
    static const char quoted_wheel[] =
        "[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
        "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=*vmouse, \"C:/Long Folder/rDcWhL.EXE\"\n";
    static const char platform_wheel[] =
        "[boot]\nmouse.drv=rdcmou.drv\n[386Enh]\nmouse=*vmd\n"
        "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=*vmouse, PLATWHL.EXE\n";
    struct rdchup_smbus_binding saved;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus = smbus_original;
    reduced_platform_present();
    saved = smbus_original;
    input.smbus_backup = &saved;
    input.smbus_backup_count = 1;
    own_smbus(0);
    input.system_ini = installed;
    input.platform_present = 0;
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK && plan.smbus_count == 1 &&
               plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND,
               "unsafe_original_roundtrip: clear the obsolete binding with no platform installed");
    saved.inf = "C:/WINDOWS/INF/rDcSmBd.InF";
    saved.driver = "VENDOR.VXD";
    REGRESSION(backup_error_both_ways(),
               "unsafe_original_roundtrip: refuse a saved RDCSMBD.INF on install and uninstall");
    saved.inf = "VENDOR.INF";
    saved.driver = "C:\\WINDOWS\\SYSTEM\\RdChId.VxD";
    REGRESSION(backup_error_both_ways(),
               "unsafe_original_roundtrip: refuse a saved RDCHID.VXD SMBus loader");

    setup(installed);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].devloader = "RDCHID.VXD";
    ps2_backup(RDCHUP_PRE, self_class, sizeof(self_class) - 1);
    REGRESSION(backup_error_both_ways(),
               "unsafe_original_roundtrip: refuse a saved RDCHID.VXD PS/2 loader");
    ps2_backup(RDCHUP_PRE, platform_class, sizeof(platform_class) - 1);
    reduced_platform_present();
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK,
          "unsafe_original_roundtrip: allow a saved PS/2 loader when platform is present");
    input.platform_present = 0;
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.remove_system_files && !plan.ps2_count,
               "unsafe_original_roundtrip: refuse PS/2 restore to missing platform");

    setup(saved_mouse);
    CHECK(backup_error_both_ways(), "unsafe_original_roundtrip: refuse saved RDCMOU.DRV");
    setup(saved_wheel);
    REGRESSION(backup_error_both_ways(),
               "unsafe_original_roundtrip: refuse saved RDCWHL in the 386Enh mouse list");
    setup(quoted_wheel);
    REGRESSION(backup_error_both_ways(),
               "unsafe_original_roundtrip: refuse a quoted saved RDCWHL path");
    setup("[boot]\nmouse.drv=mouse.drv\n[386Enh]\nmouse=*vmouse, RDCHID.VXD\n");
    REGRESSION(rdchup_install(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.install_vxd && !plan.edit_count,
               "unsafe_original_roundtrip: refuse to save a live RDCHID.VXD mouse entry");
    setup(platform_wheel);
    reduced_platform_present();
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
          edit_is("386Enh", "mouse", RDCHUP_SET, "*vmouse, PLATWHL.EXE"),
          "unsafe_original_roundtrip: a wheel reference can be restored with platform installed");
    input.platform_present = 0;
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_BACKUP_ERROR &&
               !plan.remove_system_files && !plan.edit_count,
               "unsafe_original_roundtrip: refuse saved wheel reference to missing platform");
}

/* The numbered resource value models RDCMOU.INF's hardwired IRQ 12. */
static int model_bind_mouse_inf(const char *instance, unsigned slot)
{
    char path[128];

    sprintf(path, MODEL_ENUM "%s\\LogConfig", instance);
    return model_bind(instance, slot) &&
           model_set(model_key(path, 1), "0", "hex:0c");
}

static int model_value_is(const char *path, const char *name, const char *expected)
{
    const char *value = model_value(model_key(path, 0), name);
    return value && !strcmp(value, expected);
}

#define ENUM_LOG_A MODEL_ENUM PS2_ID_A "\\LogConfig"
#define ENUM_LOG_B MODEL_ENUM PS2_ID_B "\\LogConfig"

static void ps2_subkey_roundtrip(void)
{
    static const char resources[] = REG_HEADER
        "[HKEY_LOCAL_MACHINE\\Enum\\BIOS\\*PNP0F13\\00\\lOgCoNfIg]\r\n"
        "\"1\"=hex:03,\\" "\r\n  05\r\n"
        CLASS_B
        "[" MODEL_ENUM PS2_ID_A "\\Device Parameters\\Empty]\r\n"
        "[" ENUM_LOG_A "\\Vendor]\r\n\"Flags\"=dword:00000002\r\n"
        ENUM_A
        "[" MODEL_CLASS "Mouse\\0012\\Settings\\Profiles]\r\n\"Data\"=hex(7):00,00\r\n"
        "[" ENUM_LOG_B "]\r\n\"0\"=hex:09\r\n"
        "[" MODEL_CLASS "Mouse\\00120\\Settings]\r\n\"Peer\"=\"ignore\"\r\n"
        "[" MODEL_CLASS "Mouse\\0012\\Settings]\r\n"
        CLASS_A
        "[invalid beyond end\r\n";
    static const char legacy[] = REG_HEADER
        "[" MODEL_ENUM "BIOS\\*PNP0F13]\r\n"
        PLATFORM_ENUM(PS2_ID_A)
        "[" ENUM_LOG_A "]\r\n\"1\"=hex:03\r\n"
        CLASS_A;
    static const char no_resources[] = REG_HEADER ENUM_A CLASS_A;
    int ok;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].ps2_driver = "Mouse\\0012";
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = resources;
    registry.original.length = sizeof(resources) - sizeof("[invalid beyond end\r\n");
    ok = rdchup_install(&input, &plan) == RDCHUP_OK && plan.mouse_inf &&
         plan.ps2_count == 1 && plan.ps2[0].save_pair && ps2_apply_backup(RDCHUP_PRE);
    input.system_ini = installed;
    registry.nodes[0].devloader = "RDCHID.VXD";
    registry.count = 2;
    registry.nodes[1].kind = RDCHUP_OTHER;
    registry.nodes[1].class_driver = "Mouse\\0012";
    memset(model_keys, 0, sizeof(model_keys));
    ok = ok && model_bind_mouse_inf(PS2_ID_A, 12) &&
         model_set(model_key(MODEL_CLASS "Mouse\\0012\\Settings", 1), "Live", "hex:ff") &&
         model_value_is(ENUM_LOG_A, "0", "hex:0c") &&
         rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
         plan.ps2_count == 1 && plan.ps2[0].allocate_class && model_restore_ps2();
    REGRESSION(ok && model_value_is(ENUM_LOG_A, "1", "hex:03,\\" "\r\n  05") &&
               !model_value(model_key(ENUM_LOG_A, 0), "0"),
               "ps2_subkey_roundtrip: restore original resources and remove INF IRQ 12");
    REGRESSION(ok && model_key(MODEL_ENUM PS2_ID_A "\\Device Parameters\\Empty", 0) &&
               model_value_is(ENUM_LOG_A "\\Vendor", "Flags", "dword:00000002") &&
               !model_key(ENUM_LOG_B, 0) &&
               model_value_is(MODEL_CLASS "Mouse\\0000\\Settings\\Profiles", "Data", "hex(7):00,00") &&
               model_key(MODEL_CLASS "Mouse\\0000\\Settings", 0) &&
               model_value_is(MODEL_CLASS "Mouse\\0012\\Settings", "Live", "hex:ff") &&
               !model_key(MODEL_CLASS "Mouse\\00120\\Settings", 0),
               "ps2_subkey_roundtrip: restore nested and empty keys only for the selected pair");

    ps2_nodes(NULL);
    registry.nodes[0].ps2_driver = "Mouse\\0012";
    ps2_backup(RDCHUP_REG, no_resources, sizeof(no_resources) - 1);
    memset(model_keys, 0, sizeof(model_keys));
    REGRESSION(model_bind_mouse_inf(PS2_ID_A, 12) &&
               model_set(model_key(ENUM_LOG_B, 1), "0", "hex:09") &&
               model_set(model_key(ENUM_LOG_A "Extra", 1), "0", "hex:0a") &&
               model_set(model_key(MODEL_CLASS "Mouse\\0012\\LogConfig", 1), "0", "hex:0b") &&
               rdchup_uninstall(&input, &plan) == RDCHUP_OK && model_restore_ps2() &&
               !model_key(ENUM_LOG_A, 0) && model_value_is(ENUM_LOG_B, "0", "hex:09") &&
               model_value_is(ENUM_LOG_A "Extra", "0", "hex:0a") &&
               model_value_is(MODEL_CLASS "Mouse\\0012\\LogConfig", "0", "hex:0b"),
               "ps2_subkey_roundtrip: delete only the INF-created Enum LogConfig tree");

    legacy_ps2_setup();
    ps2_backup(RDCHUP_PRE, legacy, sizeof(legacy) - 1);
    ok = ps2_install_uninstall(RDCHUP_PRE, 1);
    memset(model_keys, 0, sizeof(model_keys));
    REGRESSION(ok && model_bind_mouse_inf(PS2_ID_A, 99) && model_restore_ps2() &&
               model_value_is(ENUM_LOG_A, "1", "hex:03") &&
               !model_value(model_key(ENUM_LOG_A, 0), "0"),
               "ps2_subkey_roundtrip: use a legacy pair with children and no saved Driver");
}

static int deletes_value(const char *const *values, const char *name)
{
    while (*values) {
        if (!strcmp(*values++, name)) return 1;
    }
    return 0;
}

static void restore_deletes_roundtrip(void)
{
    static const char class_key[] =
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012]\r\n"
        "\"dRiVeRdEsC\"=\"Original mouse\"\r\n"
        "\"InfPath\"=\"MSMOUSE.INF\"\r\n";
    static const char backup[] = REG_HEADER
        "[HKEY_LOCAL_MACHINE\\System\\CurrentControlSet\\Services\\Class\\Mouse\\0012]\r\n"
        "\"dRiVeRdEsC\"=\"Original mouse\"\r\n"
        "\"InfPath\"=\"MSMOUSE.INF\"\r\n" ENUM_A "\"mFg\"=\"Original maker\"\r\n";
    static const char enum_key[] = ENUM_A "\"mFg\"=\"Original maker\"\r\n";
    const struct rdchup_registry_deletes *deletes;
    struct rdchup_smbus_binding saved;
    int ok;

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
    registry.nodes[0].ps2_instance = PS2_ID_A;
    registry.nodes[0].devloader = "*vmouse";
    registry.original.data = backup;
    registry.original.length = sizeof(backup) - 1;
    ok = ps2_install_uninstall(RDCHUP_PRE, 1);
    memset(model_keys, 0, sizeof(model_keys));
    REGRESSION(ok && model_bind(PS2_ID_A, 12) && model_restore_ps2() &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0012\"", "DriverDesc", "\"Original mouse\"") &&
               !model_value(model_key(MODEL_CLASS "Mouse\\0012", 0), "DevLoader") &&
               !model_value(model_key(MODEL_ENUM PS2_ID_A, 0), "DeviceDesc") &&
               model_value(model_key(MODEL_ENUM PS2_ID_A, 0), "HardwareID"),
               "restore_deletes_roundtrip: applying the PS/2 restore clears only the stale metadata");
    deletes = &plan.ps2[0].deletes;
    /* A merge import leaves the installed values wherever the backup is
       silent. Check the deletions together with the actual merge input. */
    REGRESSION(ok && ps2_restore_is(0, PS2_ID_A, enum_key, class_key) &&
               deletes_value(deletes->class_values, "DevLoader") &&
               deletes_value(deletes->class_values, "InfSection") &&
               deletes_value(deletes->class_values, "ProviderName") &&
               deletes_value(deletes->class_values, "DriverDate") &&
               deletes_value(deletes->class_values, "MatchingDeviceId") &&
               !deletes_value(deletes->class_values, "DriverDesc") &&
               !deletes_value(deletes->class_values, "InfPath") &&
               deletes_value(deletes->enum_values, "DeviceDesc") &&
               deletes_value(deletes->enum_values, "Class") &&
               deletes_value(deletes->enum_values, "ClassGUID") &&
               !deletes_value(deletes->enum_values, "Driver") &&
               !deletes_value(deletes->enum_values, "Mfg") &&
               !deletes_value(deletes->enum_values, "HardwareID"),
               "restore_deletes_roundtrip: PS/2 removes only binding values missing from the export");

    setup(clean);
    registry.count = 1;
    registry.nodes[0].kind = RDCHUP_SMBUS;
    registry.nodes[0].smbus.instance = smbus_original.instance;
    registry.nodes[0].smbus.state = RDCHUP_SMBUS_UNBOUND;
    ok = rdchup_install(&input, &plan) == RDCHUP_OK && plan.smbus_count == 1;
    saved = plan.smbus[0];
    own_smbus(0);
    input.smbus_backup = &saved;
    input.smbus_backup_count = 1;
    deletes = &plan.smbus_delete[0];
    REGRESSION(ok && rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_UNBOUND &&
               deletes_value(deletes->class_values, "DevLoader") &&
               deletes_value(deletes->class_values, "DriverDesc") &&
               deletes_value(deletes->class_values, "InfPath") &&
               deletes_value(deletes->class_values, "InfSection") &&
               deletes_value(deletes->class_values, "ProviderName") &&
               deletes_value(deletes->class_values, "DriverDate") &&
               deletes_value(deletes->class_values, "MatchingDeviceId") &&
               deletes_value(deletes->enum_values, "Driver") &&
               deletes_value(deletes->enum_values, "DeviceDesc") &&
               deletes_value(deletes->enum_values, "Mfg") &&
               deletes_value(deletes->enum_values, "Class") &&
               deletes_value(deletes->enum_values, "ClassGUID") &&
               !deletes_value(deletes->enum_values, "HardwareID"),
               "restore_deletes_roundtrip: SMBus unbound restore clears the install values");

    saved.state = RDCHUP_SMBUS_BOUND;
    saved.inf = "VENDOR.INF";
    saved.driver = "VENDOR.VXD";
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               plan.smbus_count == 1 && plan.smbus[0].state == RDCHUP_SMBUS_BOUND &&
               !strcmp(plan.smbus[0].inf, saved.inf) && !strcmp(plan.smbus[0].driver, saved.driver) &&
               deletes_value(deletes->class_values, "DriverDesc") &&
               deletes_value(deletes->enum_values, "Driver"),
               "restore_deletes_roundtrip: SMBus bound restore clears stale values before rebinding");
    registry.nodes[0].devloader = "VENDOR.VXD";
    registry.nodes[0].smbus.driver = registry.nodes[0].devloader;
    CHECK(rdchup_uninstall(&input, &plan) == RDCHUP_OK && !plan.smbus_count &&
          !deletes->class_values[0] && !deletes->enum_values[0],
          "restore_deletes_roundtrip: a later owner leaves no cleanup plan");
}


/* Apply edits to snapshots so each planner call reads the previous result. */
struct sequence_state {
    char system_ini[2048], win_ini[2048];
    char ps2_class[32];
    struct rdchup_smbus_binding saved_smbus;
    int static_vxd, pointer_files;
};

static struct sequence_state sequence;

#define SEQUENCE_SMBUS "PCI\\SMBUS\\0000"
#define SEQUENCE_SMBUS_CLASS "System\\0001"
#define SEQUENCE_SMBUS_DRIVER "\"System\\\\0001\""

static int sequence_smbus_bind(const char *inf, const char *loader)
{
    struct model_key *key = model_key(MODEL_CLASS SEQUENCE_SMBUS_CLASS, 1);
    char inf_value[32], loader_value[32];

    sprintf(inf_value, "\"%s\"", inf);
    sprintf(loader_value, "\"%s\"", loader);
    return model_set(key, "InfPath", inf_value) && model_set(key, "DevLoader", loader_value) &&
           model_link_class(SEQUENCE_SMBUS, SEQUENCE_SMBUS_DRIVER);
}

static int sequence_smbus_restore(void)
{
    struct model_key *enumeration = model_key(MODEL_ENUM SEQUENCE_SMBUS, 0);
    struct model_key *key = model_class(enumeration);
    const char *const *value;
    const struct rdchup_smbus_binding *saved = &plan.smbus[0];

    if (plan.smbus_count != 1 || plan.smbus_targets[0].allocate_class ||
        strcmp(saved->instance, SEQUENCE_SMBUS) || saved->state != RDCHUP_SMBUS_BOUND)
        return 0;
    for (value = plan.smbus_delete[0].class_values; *value; value++)
        if (!model_set(key, *value, NULL)) return 0;
    for (value = plan.smbus_delete[0].enum_values; *value; value++)
        if (!model_set(enumeration, *value, NULL)) return 0;
    registry.nodes[1].devloader = saved->driver;
    return sequence_smbus_bind(saved->inf, saved->driver);
}

static int model_ini_edit(char *ini, unsigned capacity, const char *section, const char *key,
                          enum rdchup_ini_op op, struct rdchup_text value)
{
    char line[2048], name[64], *p, *start = NULL, *end = NULL, *next, *n, *last;
    unsigned len, used = 0;
    int inside = 0;

    for (p = ini; *p; p = next) {
        next = strchr(p, '\n');
        next = next ? next + 1 : p + strlen(p);
        n = p + strspn(p, " \t");
        if (*n == '[') {
            if (inside) break;
            last = memchr(n, ']', next - n);
            if (!last) continue;
            n++;
        } else {
            if (!inside || *n == ';') continue;
            last = memchr(n, '=', next - n);
            if (!last) continue;
            while (last > n && isspace((unsigned char)last[-1])) last--;
        }
        len = (unsigned)(last - n);
        if (len >= sizeof(name)) return 0;
        memcpy(name, n, len);
        name[len] = 0;
        if (!inside) {
            inside = model_name_is(name, section);
        } else if (model_name_is(name, key)) {
            start = p;
            end = next;
            break;
        }
    }
    if (!start) {
        if (op == RDCHUP_DELETE) return 1;
        start = end = p;
        if (p > ini && p[-1] != '\n') line[used++] = '\n';
        if (!inside) used += (unsigned)sprintf(line + used, "[%s]\n", section);
    }
    if (op == RDCHUP_SET) {
        if (start != end) {
            len = (unsigned)(strchr(start, '=') + 1 - start);
            if (len >= sizeof(line) - used) return 0;
            memcpy(line + used, start, len);
            used += len;
        } else {
            used += (unsigned)sprintf(line + used, "%s=", key);
        }
    }
    if (op != RDCHUP_DELETE) {
        if (value.length >= sizeof(line) - used) return 0;
        if (value.length) memcpy(line + used, value.data, value.length);
        used += value.length;
        line[used++] = '\n';
    }
    if ((unsigned)(start - ini) + used + strlen(end) >= capacity) return 0;
    memmove(start + used, end, strlen(end) + 1);
    memcpy(start, line, used);
    return 1;
}

static int sequence_ini(int write_win_ini)
{
    const struct rdchup_ini_edit *e;
    unsigned i;

    for (i = 0; i < plan.edit_count; i++) {
        e = &plan.edits[i];
        if (!model_ini_edit(sequence.system_ini, sizeof(sequence.system_ini),
                            e->section, e->key, e->op, e->text)) return 0;
    }
    if (!write_win_ini) return 1;
    return ((!plan.set_win_load && !plan.delete_win_load) ||
            model_ini_edit(sequence.win_ini, sizeof(sequence.win_ini), "windows", "load",
                           plan.delete_win_load ? RDCHUP_DELETE : RDCHUP_SET, plan.win_load)) &&
           (!plan.set_win_run ||
            model_ini_edit(sequence.win_ini, sizeof(sequence.win_ini),
                           "windows", "run", RDCHUP_SET, plan.win_run));
}

static int sequence_begin(int upgrade)
{
    static const char windows_pair[] = REG_HEADER CLASS_A ENUM_A;
    static const struct rdchup_text first_class = { CLASS_A, sizeof(CLASS_A) - 1 };
    static const struct rdchup_text first_enum = { ENUM_A, sizeof(ENUM_A) - 1 };
    const char *in;
    char *out;

    memset(&sequence, 0, sizeof(sequence));
    memset(model_keys, 0, sizeof(model_keys));
    in = upgrade ? platform : clean;
    for (out = sequence.system_ini; *in; in++)
        if (*in != '\r') *out++ = *in;
    strcpy(sequence.win_ini, upgrade ?
           "[windows]\nload=keep.exe PLATWHL.EXE\nrun=other.exe\n" :
           "[windows]\nrun=other.exe\n");
    setup(sequence.system_ini);
    input.win_ini = sequence.win_ini;
    if (upgrade) {
        load_platform();
        registry.nodes[0].devloader = "*vmouse";
        registry.original.data = windows_pair;
        registry.original.length = sizeof(windows_pair) - 1;
        registry.nodes[1].class_driver = SEQUENCE_SMBUS_CLASS;
        if (!sequence_smbus_bind(smbus_original.inf, smbus_original.driver) ||
            !model_set(model_key(MODEL_ENUM SEQUENCE_SMBUS, 0),
                       "CompatibleIDs", "\"PCI\\\\CC_0C05\"")) return 0;
    } else {
        registry.count = 1;
        registry.nodes[0].kind = RDCHUP_PS2_MOUSE;
        registry.nodes[0].ps2_instance = PS2_ID_A;
        registry.nodes[0].devloader = "*vmouse";
        registry.original.data = windows_pair;
        registry.original.length = sizeof(windows_pair) - 1;
    }
    strcpy(sequence.ps2_class, "Mouse\\0012");
    registry.nodes[0].ps2_driver = sequence.ps2_class;
    return model_import(first_class, NULL) && model_import(first_enum, NULL) &&
           model_set(model_key(MODEL_ENUM PS2_ID_A, 0), "HardwareID", "\"*PNP0F13\"");
}

static int sequence_apply(int installing, int stop_after_system_ini)
{
    struct model_key *key;
    struct rdchup_node *node = &registry.nodes[0];
    unsigned slot, i;
    char before[sizeof(sequence.system_ini)];

    /* Plan views can borrow from the previous INI snapshot. */
    strcpy(before, sequence.system_ini);
    input.system_ini = before;
    if ((installing ? rdchup_install(&input, &plan) : rdchup_uninstall(&input, &plan)) !=
        RDCHUP_OK) {
        input.system_ini = sequence.system_ini;
        return 0;
    }
    input.system_ini = sequence.system_ini;
    if (installing) {
        if (!ps2_apply_backup(RDCHUP_REG)) return 0;
        if (plan.smbus_count) {
            sequence.saved_smbus = plan.smbus[0];
            input.smbus_backup = &sequence.saved_smbus;
            input.smbus_backup_count = 1;
        }
    }
    if (!sequence_ini(!stop_after_system_ini)) return 0;
    if (stop_after_system_ini) return 1;
    if (installing) {
        for (i = 0; i < plan.ps2_count && plan.mouse_inf; i++) {
            key = model_class(model_key(MODEL_ENUM PS2_ID_A, 0));
            slot = plan.ps2[i].allocate_class ? 8 :
                   (unsigned)atoi(key->path + strlen(key->path) - 4);
            if (!model_bind(plan.ps2[i].instance, slot)) return 0;
            sprintf(sequence.ps2_class, "Mouse\\%04u", slot);
            node->devloader = "RDCHID.VXD";
        }
        if (plan.smbus_target_count) {
            if (plan.smbus_target_count != 1 || plan.smbus_targets[0].allocate_class ||
                strcmp(plan.smbus_targets[0].instance, SEQUENCE_SMBUS) ||
                !sequence_smbus_bind(plan.smbus_inf, "RDCHID.VXD") ||
                !model_set(model_key(MODEL_CLASS SEQUENCE_SMBUS_CLASS, 0),
                           "DriverDesc", "\"RDC SMBus\"")) return 0;
            registry.nodes[1].devloader = "RDCHID.VXD";
        }
        if (plan.install_vxd) sequence.static_vxd = 1;
        if (plan.mouse_inf || plan.copy_system_files) sequence.pointer_files = 1;
    } else {
        if (plan.ps2_count) {
            if (!model_restore_ps2()) return 0;
            node->devloader = "*vmouse";
            key = model_class(model_key(MODEL_ENUM PS2_ID_A, 0));
            strcpy(sequence.ps2_class, key->path + strlen(MODEL_CLASS));
        }
        if (plan.smbus_count && !sequence_smbus_restore()) return 0;
        if (plan.remove_ps2_backups) {
            memset(input.rdchps, 0, sizeof(input.rdchps));
            input.ps2_backup_count = 0;
        }
        if (plan.remove_smbus_backup) input.smbus_backup_count = 0;
        if (plan.remove_vxd_key) sequence.static_vxd = 0;
        if (plan.remove_system_files) sequence.pointer_files = 0;
    }
    return 1;
}

static void legacy_description_roundtrip(void)
{
    static const char ini[] =
        "[boot]\nmouse.drv=rdcmou.drv\n"
        "[boot.description]\nmouse.drv=PS/2 Pointing Device (RDC)\n"
        "[386Enh]\nmouse=*vmd\n"
        "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=\n";

    setup(ini);
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               !edit("boot.description", "mouse.drv"),
               "legacy_description_roundtrip: a missing backup leaves the description alone");

    setup("[boot]\nmouse.drv=rdcmou.drv\n"
                       "[boot.description]\nmouse.drv=PS/2 Pointing Device (RDC)\n"
                       "[386Enh]\nmouse=*vmd\n"
                       "[RDCHID]\nOldMouse=mouse.drv\nOld386Mouse=\nOldMouseDesc=\n");
    REGRESSION(rdchup_uninstall(&input, &plan) == RDCHUP_OK &&
               edit_is("boot.description", "mouse.drv", RDCHUP_DELETE, ""),
               "legacy_description_roundtrip: an empty backup removes the description");
}

static void plan_sequences(void)
{
    static struct model_key after[sizeof(model_keys) / sizeof(model_keys[0])];
    char after_system[sizeof(sequence.system_ini)], after_win[sizeof(sequence.win_ini)];
    struct model_key *key;
    int ok;

    REGRESSION(sequence_begin(0) && sequence_apply(1, 0) && sequence_apply(0, 0) &&
               strstr(sequence.system_ini, "MoUse.DrV = MOUSE.DRV\n") &&
               strstr(sequence.system_ini, "mouse=*vmouse, msmouse.vxd\n") &&
               !strstr(sequence.system_ini, "OldMouse") &&
               !strstr(sequence.system_ini, "PS/2 Pointing Device (RDC)") &&
               !strcmp(sequence.win_ini, "[windows]\nrun=other.exe\n") &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0012\"", "DevLoader", "\"*vmouse\"") &&
               model_binding_is(PS2_ID_A, NULL, "Data", "hex:00,01,\\\r\n  02,03") &&
               model_value(model_key(MODEL_ENUM PS2_ID_A, 0), "HardwareID") &&
               !model_value(model_key(MODEL_CLASS "Mouse\\0012", 0), "ProviderName") &&
               !sequence.static_vxd && !sequence.pointer_files && !input.ps2_backup_count,
               "plan_sequences: install then uninstall restores the original INI and binding");

    ok = sequence_begin(0) && sequence_apply(1, 0);
    key = model_class(model_key(MODEL_ENUM PS2_ID_A, 0));
    ok = ok && model_set(key, "DriverDesc", "\"User description\"");
    strcpy(after_system, sequence.system_ini);
    strcpy(after_win, sequence.win_ini);
    REGRESSION(ok && sequence_apply(1, 0) &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0012\"", "DriverDesc", "\"User description\"") &&
               !strcmp(sequence.system_ini, after_system) && !strcmp(sequence.win_ini, after_win) &&
               input.ps2_backup_count == 1 && registry.export_count == 1 &&
               sequence.static_vxd && sequence.pointer_files,
               "plan_sequences: install twice preserves the already installed binding and INI");

    ok = sequence_begin(0) && sequence_apply(1, 0) && sequence_apply(0, 0);
    memcpy(after, model_keys, sizeof(after));
    strcpy(after_system, sequence.system_ini);
    strcpy(after_win, sequence.win_ini);
    REGRESSION(ok && sequence_apply(0, 0) && !memcmp(after, model_keys, sizeof(after)) &&
               !strcmp(sequence.system_ini, after_system) && !strcmp(sequence.win_ini, after_win) &&
               !sequence.static_vxd && !sequence.pointer_files && !input.ps2_backup_count,
               "plan_sequences: uninstall twice leaves the first restored state alone");

    ok = sequence_begin(1);
    memcpy(after, model_keys, sizeof(after));
    strcpy(after_system, sequence.system_ini);
    strcpy(after_win, sequence.win_ini);
    REGRESSION(ok && refuses_older_platform() &&
               !memcmp(after, model_keys, sizeof(after)) &&
               !strcmp(sequence.system_ini, after_system) && !strcmp(sequence.win_ini, after_win) &&
               !sequence.static_vxd && !sequence.pointer_files && !input.smbus_backup_count,
               "plan_sequences: a platform SMBus binding refuses the whole install");

    ok = sequence_begin(0) && sequence_apply(1, 0);
    strcpy(after_system, sequence.system_ini);
    strcpy(after_win, sequence.win_ini);
    REGRESSION(ok && sequence_begin(0) && sequence_apply(1, 1) && sequence_apply(1, 0) &&
               !strcmp(sequence.system_ini, after_system) && !strcmp(sequence.win_ini, after_win) &&
               model_binding_is(PS2_ID_A, "\"Mouse\\\\0012\"", "DevLoader", "\"RDCHID.VXD\"") &&
               registry.export_count == 1 && input.ps2_backup_count == 1 &&
               sequence.static_vxd && sequence.pointer_files,
               "plan_sequences: interrupted install then retry completes wheel setup");
}

int main(int argc, char **argv)
{
    const char *dir = argc == 2 ? argv[1] : ".";
    if (!fixture(dir, "platform.ini", platform, sizeof(platform)) ||
        !fixture(dir, "clean.ini", clean, sizeof(clean)) ||
        !fixture(dir, "other.ini", other, sizeof(other)) ||
        !fixture(dir, "installed.ini", installed, sizeof(installed)) ||
        !fixture(dir, "original.reg", original, sizeof(original)) ||
        !fixture(dir, "platform.reg", enumeration, sizeof(enumeration))) {
        fputs("Cannot load RDCHID installer fixtures\n", stderr);
        return 1;
    }
    platform_ps2_refusal();
    older_platform_gate();
    mouse();
    mouse_paths();
    shared_ps2_classes();
    restore_displaced_class();
    shared_smbus_class();
    uninstall();
    ps2_rollback();
    ps2_install_backup();
    i2c_only_files();
    smbus_platform_refusal();
    smbus_missing_instance();
    smbus_unbound();
    smbus_inf_only_original();
    smbus_vendor_install();
    smbus_vendor_takeover();
    invalid_mouse_backup();
    wheel_startup();
    quoted_ini();
    wheel_extensions();
    diagnostics_cleanup();
    wheel_run_roundtrip();
    wheel_other_copy_roundtrip();
    wheel_run_overflow();
    static_vxd_roundtrip();
    static_vxd_platform_roundtrip();
    static_vxd_to_full_roundtrip();
    static_vxd_reinstall_roundtrip();
    ps2_backup_lifetime();
    late_ps2_roundtrip();
    late_smbus_roundtrip();
    late_platform_ps2_refusal();
    smbus_backup_lifetime();
    unsafe_original_roundtrip();
    restore_deletes_roundtrip();
    ps2_subkey_roundtrip();
    legacy_description_roundtrip();
    plan_sequences();
    printf("RDCHID installer: %u passed, %u failed\n", passed, failed);
    return failed != 0;
}
