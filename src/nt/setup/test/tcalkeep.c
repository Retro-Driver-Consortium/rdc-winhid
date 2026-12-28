/* SPDX-License-Identifier: GPL-2.0-or-later */
/* calkeep.c against a real registry key of this user, which stands for
 * HKEY_LOCAL_MACHINE. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "setupcore.h"
#include "calkeep.h"

#define BASE "Software\\rdc-winhid-calkeep-test"
#define SERVICES "SYSTEM\\CurrentControlSet\\Services\\"
#define STORE "SOFTWARE\\RDC WinHID calibration\\"
#define HOSTED SERVICES "WDMHOST\\Drivers\\RDCTOUCH\\Parameters"

static int cases, failures;
static HKEY root;

static void check(int ok, const char *what)
{
    ++cases;
    if (!ok) {
        ++failures;
        printf("FAIL %s\n", what);
    }
}

static void set(const char *path, const char *name, DWORD type, const void *data, DWORD length)
{
    HKEY key;
    DWORD made;
    if (RegCreateKeyExA(root, path, 0, "", 0, KEY_ALL_ACCESS, NULL, &key, &made) != ERROR_SUCCESS ||
        (name && RegSetValueExA(key, name, 0, type, data, length) != ERROR_SUCCESS)) {
        printf("FAIL cannot write %s\n", path);
        ++failures;
        return;
    }
    RegCloseKey(key);
}

static int exists(const char *path)
{
    HKEY key;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    RegCloseKey(key);
    return 1;
}

static int holds(const char *path, const char *name, DWORD type, const void *data, DWORD length)
{
    HKEY key;
    BYTE read[512];
    DWORD got = sizeof(read), kind;
    int ok;
    if (RegOpenKeyExA(root, path, 0, KEY_READ, &key) != ERROR_SUCCESS)
        return 0;
    ok = RegQueryValueExA(key, name, NULL, &kind, read, &got) == ERROR_SUCCESS && kind == type &&
         got == length && !memcmp(read, data, length);
    RegCloseKey(key);
    return ok;
}

/* The test's own tree only. */
static void wipe(HKEY parent, const char *path)
{
    HKEY key, child;
    char name[260];
    DWORD length;
    if (RegOpenKeyExA(parent, path, 0, KEY_ALL_ACCESS, &key) != ERROR_SUCCESS)
        return;
    for (;;) {
        length = sizeof(name);
        if (RegEnumKeyExA(key, 0, name, &length, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
            break;
        wipe(key, name);
        if (RegOpenKeyExA(key, name, 0, KEY_READ, &child) == ERROR_SUCCESS) {
            RegCloseKey(child);
            break;
        }
    }
    RegCloseKey(key);
    RegDeleteKeyA(parent, path);
}

int main(void)
{
    static const BYTE fit[40] = { 1, 2, 3 }, old[40] = { 9 };
    static const DWORD seven = 7;
    static const char id[] = "I2C:V2575:P0912:4A:C%5C_SB_.PCI0.PEG0.PEGP.I2C1.TPL1.ABCD.EFGH.IJKL."
                             "MNOP.QRST.UVWX.YZAB.CDEF.GHIJ";
    char ps2[400], hidi[400], hosted[400], stored[400], text[400];
    DWORD made;

    wipe(HKEY_CURRENT_USER, BASE);
    if (RegCreateKeyExA(HKEY_CURRENT_USER, BASE, 0, "", 0, KEY_ALL_ACCESS, NULL, &root,
                        &made) != ERROR_SUCCESS) {
        printf("FAIL cannot create the test key\n");
        return 1;
    }
    sprintf(ps2, "%sRDCPS2\\Parameters\\Calibration\\PS2:AUX", SERVICES);
    sprintf(hidi, "%sRDCHIDI\\Parameters\\Calibration\\%s", SERVICES, id);
    sprintf(hosted, "%s\\Calibration\\USB:056A:0090:I00", HOSTED);
    set(ps2, "TouchCalData", REG_BINARY, fit, sizeof(fit));
    set(hidi, "TouchCalData", REG_BINARY, fit, sizeof(fit));
    set(hidi, "TouchCalBackup", REG_BINARY, old, sizeof(old));
    set(hosted, "TouchCalData", REG_BINARY, fit, sizeof(fit));
    set(hosted, "TouchMinX", REG_DWORD, &seven, sizeof(seven));
    set(HOSTED, "LegacyConfigurationBinding", REG_SZ, "USB:1", 6);
    set(HOSTED, "Setting", REG_DWORD, &seven, sizeof(seven));
    set(HOSTED "\\CalibrationStatus", "Boot", REG_DWORD, &seven, sizeof(seven));
    set(SERVICES "RDCHIDI\\Parameters\\Other", "Value", REG_DWORD, &seven, sizeof(seven));

    check(calkeep_set_aside(root, CMP_HIDI | CMP_HOSTED) == 1, "the move succeeds");
    check(exists(ps2), "a driver that stays keeps its fits");
    check(!exists(SERVICES "RDCHIDI\\Parameters\\Calibration"), "the I2C fits are moved");
    check(!exists(HOSTED "\\Calibration"), "the hosted fits are moved");
    check(!exists(HOSTED "\\CalibrationStatus"), "the status goes");
    check(!holds(HOSTED, "LegacyConfigurationBinding", REG_SZ, "USB:1", 6), "the attribution is moved");
    check(holds(HOSTED, "Setting", REG_DWORD, &seven, sizeof(seven)), "a setting stays");
    check(exists(SERVICES "RDCHIDI\\Parameters\\Other"), "another subkey stays");
    sprintf(stored, "%sRDCHIDI\\Calibration\\%s", STORE, id);
    check(holds(stored, "TouchCalData", REG_BINARY, fit, sizeof(fit)) &&
          holds(stored, "TouchCalBackup", REG_BINARY, old, sizeof(old)), "a long I2C binding is kept");

    calkeep_put_back(root, CMP_HIDI | CMP_HOSTED, 0);
    check(holds(hidi, "TouchCalData", REG_BINARY, fit, sizeof(fit)) && exists(stored),
          "an unfinished change keeps the copy");
    calkeep_put_back(root, CMP_HIDI | CMP_HOSTED, 1);
    check(holds(hidi, "TouchCalData", REG_BINARY, fit, sizeof(fit)) &&
          holds(hidi, "TouchCalBackup", REG_BINARY, old, sizeof(old)), "the I2C fit returns");
    check(holds(hosted, "TouchCalData", REG_BINARY, fit, sizeof(fit)) &&
          holds(hosted, "TouchMinX", REG_DWORD, &seven, sizeof(seven)), "the hosted fit returns");
    check(holds(HOSTED, "LegacyConfigurationBinding", REG_SZ, "USB:1", 6), "the attribution returns");
    check(!exists(stored), "nothing is left aside");

    calkeep_set_aside(root, CMP_HIDI);
    set(hidi, "TouchCalData", REG_BINARY, old, sizeof(old));
    calkeep_put_back(root, CMP_HIDI, 1);
    check(holds(hidi, "TouchCalData", REG_BINARY, old, sizeof(old)), "a newer fit is not overwritten");

    {
        char deep[400];
        sprintf(deep, "%sRDCTSER\\Parameters\\Calibration\\SER:COM1\\a\\b\\c", SERVICES);
        set(deep, "TouchCalData", REG_BINARY, fit, sizeof(fit));
        check(calkeep_set_aside(root, CMP_SERIAL) == 0, "an incomplete copy is reported");
        check(holds(deep, "TouchCalData", REG_BINARY, fit, sizeof(fit)), "and its source stays");
        wipe(root, SERVICES "RDCTSER\\Parameters\\Calibration");
        wipe(root, STORE "RDCTSER");
        sprintf(deep, "%sRDCTSER\\Parameters\\Calibration\\SER:COM1", SERVICES);
        set(deep, "TouchCalData", REG_BINARY, fit, sizeof(fit));
        check(calkeep_set_aside(root, CMP_SERIAL) == 1 &&
              !exists(SERVICES "RDCTSER\\Parameters\\Calibration"), "the serial fits are moved");
        set(SERVICES "RDCTSER", "DeleteFlag", REG_DWORD, &seven, sizeof(seven));
        calkeep_put_back(root, CMP_SERIAL, 1);
        check(exists(STORE "RDCTSER\\Calibration"), "a service marked for deletion gets nothing");
        wipe(root, SERVICES "RDCTSER");
        set(SERVICES "RDCTSER\\Parameters", NULL, 0, NULL, 0);
        calkeep_put_back(root, CMP_SERIAL, 1);
        check(holds(deep, "TouchCalData", REG_BINARY, fit, sizeof(fit)), "the serial fit returns");
    }

    calkeep_set_aside(root, CMP_PS2);
    sprintf(text, "%sRDCPS2", SERVICES);
    wipe(root, text);
    check(!exists(text), "the service is gone");
    calkeep_put_back(root, CMP_PS2, 1);
    check(!exists(text), "no key of a removed service is created");
    set(text, NULL, 0, NULL, 0);
    calkeep_put_back(root, CMP_PS2, 1);
    check(!exists(SERVICES "RDCPS2\\Parameters"), "nothing is put back before Parameters is made");
    wipe(root, text);
    check(exists(STORE "RDCPS2\\Calibration\\PS2:AUX"), "the fit of a removed driver is kept");
    calkeep_purge(root, CMP_PS2);
    check(!exists(STORE "RDCPS2"), "purge drops the kept fit");

    RegCloseKey(root);
    wipe(HKEY_CURRENT_USER, BASE);
    printf("calibration set aside: %d cases, %d failures\n", cases, failures);
    return failures != 0;
}
