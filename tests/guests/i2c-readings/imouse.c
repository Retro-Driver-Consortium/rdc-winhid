/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Stage and read back the PS/2 mouse binding on Windows 98 SE and Me. */
#include <windows.h>
#include <stdio.h>
#include <string.h>

/* the PS/2 mouse devnode: ROOT on the 98 SE base, ACPI on the Me base */
static const char *const nodes[] = { "ROOT\\*PNP0F0E\\0000", "ACPI\\*PNP0F13\\0", "BIOS\\*PNP0F13\\0000" };
static const char *node = "PS/2 mouse";
static const char loader[] = "PLAT.VXD";
static const char mouse_drv[] = "platmou.drv";
static const char enh_mouse[] = "*vmd";

static const struct {
    const char *name;
    const char *value;
} addreg[] = {
    { "DevLoader", loader },
    { "Options", "" },
    { "DriverDesc", "PLAT PLAT PS/2 mouse" }
};

static const struct {
    const char *section;
    const char *name;
    const char *value;
} updateinis[] = {
    { "boot", "mouse.drv", mouse_drv },
    { "boot.description", "mouse.drv", "PLAT PS/2 mouse with wheel" },
    { "386Enh", "mouse", enh_mouse }
};

static int read_string(HKEY key, const char *name, char *value, DWORD size)
{
    DWORD type, length = size;
    return RegQueryValueExA(key, name, NULL, &type, (BYTE *)value, &length) == ERROR_SUCCESS &&
           type == REG_SZ && length > 0 && length <= size && value[length - 1] == '\0';
}

static int open_mouse(HKEY *key, REGSAM access)
{
    char path[128], driver[32];
    HKEY instance;
    int ok = 0, i;

    for (i = 0; !ok && i < (int)(sizeof(nodes) / sizeof(nodes[0])); i++) {
        sprintf(path, "Enum\\%s", nodes[i]);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, KEY_QUERY_VALUE, &instance) != ERROR_SUCCESS)
            continue;
        ok = read_string(instance, "Driver", driver, sizeof(driver)) && strlen(driver) == 10 &&
             !_strnicmp(driver, "Mouse\\", 6) && strspn(driver + 6, "0123456789") == 4;
        RegCloseKey(instance);
        if (ok) node = nodes[i];
    }
    if (!ok) return 0;

    printf("%s Driver=%s\n", node, driver);
    sprintf(path, "System\\CurrentControlSet\\Services\\Class\\%s", driver);
    return RegOpenKeyExA(HKEY_LOCAL_MACHINE, path, 0, access, key) == ERROR_SUCCESS;
}

static int stage(HKEY key, const char *ini)
{
    unsigned i;

    /* PLATMOU.INF writes these to the selected mouse's software key. */
    for (i = 0; i < sizeof(addreg) / sizeof(addreg[0]); i++) {
        const char *value = addreg[i].value;
        if (RegSetValueExA(key, addreg[i].name, 0, REG_SZ, (const BYTE *)value,
                           (DWORD)strlen(value) + 1) != ERROR_SUCCESS) {
            printf("Cannot write %s\n", addreg[i].name);
            return 0;
        }
    }
    for (i = 0; i < sizeof(updateinis) / sizeof(updateinis[0]); i++) {
        if (!WritePrivateProfileStringA(updateinis[i].section, updateinis[i].name,
                                        updateinis[i].value, ini)) {
            printf("Cannot write SYSTEM.INI [%s] %s\n", updateinis[i].section, updateinis[i].name);
            return 0;
        }
    }
    return 1;
}

static int status(HKEY key, const char *ini)
{
    char boot[256], enh[256], devloader[256];

    GetPrivateProfileStringA("boot", "mouse.drv", "<missing>", boot, sizeof(boot), ini);
    GetPrivateProfileStringA("386Enh", "mouse", "<missing>", enh, sizeof(enh), ini);
    if (key == NULL || !read_string(key, "DevLoader", devloader, sizeof(devloader)))
        strcpy(devloader, "<missing>");
    printf("SYSTEM.INI [boot] mouse.drv=%s\n", boot);
    printf("SYSTEM.INI [386Enh] mouse=%s\n", enh);
    printf("%s DevLoader=%s\n", node, devloader);
    return !_stricmp(boot, mouse_drv) && !_stricmp(enh, enh_mouse) &&
           !_stricmp(devloader, loader);
}

int main(int argc, char **argv)
{
    char ini[MAX_PATH];
    UINT len;
    HKEY key;
    int installing, ok;

    if (argc != 2 || (strcmp(argv[1], "stage") && strcmp(argv[1], "status")))
        return 1;
    installing = !strcmp(argv[1], "stage");
    len = GetWindowsDirectoryA(ini, sizeof(ini));
    if (!len || len + sizeof("\\SYSTEM.INI") > sizeof(ini)) {
        puts("Cannot find SYSTEM.INI");
        return 1;
    }
    strcat(ini, "\\SYSTEM.INI");

    if (!open_mouse(&key, KEY_QUERY_VALUE | (installing ? KEY_SET_VALUE : 0))) {
        printf("Cannot open the driver key for %s\n", node);
        status(NULL, ini);
        return 1;
    }
    ok = (!installing || stage(key, ini)) && status(key, ini);
    RegCloseKey(key);
    return ok ? 0 : 1;
}
