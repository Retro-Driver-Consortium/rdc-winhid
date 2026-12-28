/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "calsetup.h"
#include "../store/winstore.h"

static const char *const values[] = { "TouchCalData", "TouchCalBackup" };

static int missing(LONG result)
{
    return result == ERROR_FILE_NOT_FOUND || result == ERROR_PATH_NOT_FOUND;
}

static int spelling(HKEY root, const char *binding)
{
    char name[256];
    DWORD index, size;
    LONG error;
    for (index = 0;; ++index) {
        size = sizeof(name);
        error = RegEnumKeyExA(root, index, name, &size, NULL, NULL, NULL, NULL);
        if (error == ERROR_NO_MORE_ITEMS)
            return 0;
        if (error != ERROR_SUCCESS)
            return -1;
        if (!lstrcmpiA(name, binding))
            return lstrcmpA(name, binding) ? -1 : 1;
    }
}

static LONG open_binding(const char *parent, const char *binding, unsigned view,
                         REGSAM rights, HKEY *key)
{
    HKEY root;
    int exact;
    LONG result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, parent, 0, KEY_READ | view, &root);
    if (result == ERROR_SUCCESS) {
        exact = spelling(root, binding);
        if (exact == 1) {
            result = RegOpenKeyExA(root, binding, 0, rights | view, key);
            if (missing(result)) {
                result = ERROR_INVALID_DATA;
            } else if (result == ERROR_SUCCESS && spelling(root, binding) != 1) {
                RegCloseKey(*key);
                result = ERROR_INVALID_DATA;
            }
        } else {
            result = exact ? ERROR_INVALID_DATA : ERROR_FILE_NOT_FOUND;
        }
        RegCloseKey(root);
    }
    return result;
}

static int ensure(void *context, const char *parent, const char *binding, unsigned view)
{
    HKEY root, key;
    DWORD created;
    int ok = 0, exact;
    (void)context;
    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, parent, 0, NULL, REG_OPTION_NON_VOLATILE,
                       KEY_READ | KEY_CREATE_SUB_KEY | view, NULL, &root, &created) != ERROR_SUCCESS)
        return 0;
    exact = spelling(root, binding);
    if (exact >= 0 &&
        RegCreateKeyExA(root, binding, 0, NULL, REG_OPTION_NON_VOLATILE,
                       KEY_READ | view, NULL, &key, &created) == ERROR_SUCCESS) {
        ok = (exact || created == REG_CREATED_NEW_KEY) &&
             spelling(root, binding) == 1 && RegFlushKey(key) == ERROR_SUCCESS &&
             RegFlushKey(root) == ERROR_SUCCESS;
        RegCloseKey(key);
    }
    RegCloseKey(root);
    return ok;
}

static int snapshot(void *context, const char *parent, const char *binding, unsigned view,
                    struct cal_setup_serial_value out[2])
{
    HKEY key;
    DWORD size, type, index;
    LONG result;
    char name[32];
    int ok = 1;

    (void)context;
    result = open_binding(parent, binding, view, KEY_READ, &key);
    if (result != ERROR_SUCCESS)
        return 0;
    size = sizeof(name);
    ok = RegEnumKeyExA(key, 0, name, &size, NULL, NULL, NULL, NULL) == ERROR_NO_MORE_ITEMS;
    for (index = 0; ok; ++index) {
        size = sizeof(name);
        result = RegEnumValueA(key, index, name, &size, NULL, NULL, NULL, NULL);
        if (result == ERROR_NO_MORE_ITEMS)
            break;
        ok = result == ERROR_SUCCESS &&
             (!lstrcmpA(name, values[0]) || !lstrcmpA(name, values[1]));
    }
    for (index = 0; ok && index < 2; ++index) {
        size = sizeof(out[index].bytes);
        type = 0;
        result = RegQueryValueExA(key, values[index], NULL, &type, out[index].bytes, &size);
        out[index].type = missing(result) ? 0 : type;
        out[index].size = missing(result) ? 0 : size;
        ok = missing(result) || (result == ERROR_SUCCESS && type == REG_BINARY &&
                                 size <= sizeof(out[index].bytes));
    }
    RegCloseKey(key);
    return ok;
}

static int store(void *context, const char *parent, const char *binding, unsigned view,
                 unsigned index, const struct cal_setup_serial_value *data)
{
    HKEY key;
    int ok;
    (void)context;
    if (open_binding(parent, binding, view, KEY_SET_VALUE, &key) != ERROR_SUCCESS)
        return 0;
    ok = RegSetValueExA(key, values[index], 0, data->type, data->bytes, data->size) == ERROR_SUCCESS &&
         RegFlushKey(key) == ERROR_SUCCESS;
    RegCloseKey(key);
    return ok;
}

static int remove_value(void *context, const char *parent, const char *binding, unsigned view,
                        unsigned index)
{
    HKEY key;
    LONG result;
    int ok;
    char name[256];
    DWORD at, size;

    (void)context;
    result = open_binding(parent, binding, view, KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    if (result != ERROR_SUCCESS)
        return missing(result);
    for (at = 0;; ++at) {
        size = sizeof(name);
        result = RegEnumValueA(key, at, name, &size, NULL, NULL, NULL, NULL);
        if (result != ERROR_SUCCESS || !lstrcmpiA(name, values[index]))
            break;
    }
    ok = result == ERROR_NO_MORE_ITEMS && RegFlushKey(key) == ERROR_SUCCESS;
    if (result == ERROR_SUCCESS && !lstrcmpA(name, values[index])) {
        DWORD left = 0;
        result = RegDeleteValueA(key, values[index]);
        ok = (result == ERROR_SUCCESS || missing(result)) && RegFlushKey(key) == ERROR_SUCCESS &&
             RegQueryValueExA(key, values[index], NULL, &size, NULL, &left) == ERROR_FILE_NOT_FOUND;
    }
    RegCloseKey(key);
    return ok;
}

static int remove_empty(void *context, const char *parent, const char *binding, unsigned view)
{
    typedef LONG (WINAPI *delete_key_ex)(HKEY, LPCSTR, REGSAM, DWORD);
    HKEY root, key;
    DWORD children, count, length, class_length, key_class, value_name, data, security;
    char class_name[64];
    FILETIME written;
    LONG result;
    int exact, ok = 0;
    delete_key_ex delete_ex = NULL;

    (void)context;
    if (view)
        delete_ex = (delete_key_ex)GetProcAddress(GetModuleHandleA("advapi32.dll"), "RegDeleteKeyExA");
    result = RegOpenKeyExA(HKEY_LOCAL_MACHINE, parent, 0, KEY_READ | KEY_WRITE | view, &root);
    if (result != ERROR_SUCCESS)
        return missing(result);
    exact = spelling(root, binding);
    if (exact == 1 && RegOpenKeyExA(root, binding, 0, KEY_READ | view, &key) == ERROR_SUCCESS) {
        /* NT 3.1 and 3.5 end a process that leaves out one of the results. */
        class_length = sizeof(class_name);
        if (RegQueryInfoKeyA(key, class_name, &class_length, NULL, &children, &length, &key_class,
                            &count, &value_name, &data, &security, &written) == ERROR_SUCCESS) {
            if (children || count)
                ok = 1;
            else if (!view || delete_ex) {
                result = view ? delete_ex(root, binding, view, 0) : RegDeleteKeyA(root, binding);
                ok = result == ERROR_SUCCESS && RegFlushKey(root) == ERROR_SUCCESS;
            }
        }
        RegCloseKey(key);
        if (ok && !children && !count)
            ok = spelling(root, binding) == 0;
    } else if (exact == 0) {
        ok = RegFlushKey(root) == ERROR_SUCCESS;
    }
    RegCloseKey(root);
    return ok;
}

static const char *inventory_path(unsigned retained)
{
    return retained ? CAL_SETUP_SERIAL_INVENTORY "\\Retained" :
                      CAL_SETUP_SERIAL_INVENTORY "\\Active";
}

static int inventory_value(HKEY key, DWORD index, char *name, DWORD capacity)
{
    DWORD type, value, size = sizeof(value);
    LONG result = RegEnumValueA(key, index, name, &capacity, NULL, &type, (BYTE *)&value, &size);
    if (result == ERROR_NO_MORE_ITEMS)
        return 0;
    return result == ERROR_SUCCESS && type == REG_DWORD && size == sizeof(value) && value == 1 ?
           1 : -1;
}

static int inventory_entry(HKEY key, const char *binding)
{
    char name[32];
    DWORD index;
    int result;
    for (index = 0;; ++index) {
        result = inventory_value(key, index, name, sizeof(name));
        if (result <= 0)
            return result;
        if (!lstrcmpiA(name, binding))
            return lstrcmpA(name, binding) ? -1 : 1;
    }
}

static int entry(void *context, unsigned retained, const char *binding, unsigned view)
{
    HKEY key;
    int found;
    LONG status;
    (void)context;
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, inventory_path(retained), 0,
                           KEY_QUERY_VALUE | view, &key);
    if (status != ERROR_SUCCESS)
        return missing(status) ? 0 : -1;
    found = inventory_entry(key, binding);
    RegCloseKey(key);
    return found;
}

static int mark(void *context, unsigned retained, const char *binding, unsigned view, int present)
{
    HKEY key;
    DWORD value = 1, created;
    LONG status;
    int found, ok = 0;
    (void)context;

    if (RegCreateKeyExA(HKEY_LOCAL_MACHINE, inventory_path(retained), 0, NULL,
                        REG_OPTION_NON_VOLATILE, KEY_QUERY_VALUE | KEY_SET_VALUE | view,
                        NULL, &key, &created) != ERROR_SUCCESS)
        return 0;
    found = inventory_entry(key, binding);
    if (found >= 0) {
        status = ERROR_SUCCESS;
        if (present && !found)
            status = RegSetValueExA(key, binding, 0, REG_DWORD, (BYTE *)&value, sizeof(value));
        else if (!present && found)
            status = RegDeleteValueA(key, binding);
        ok = status == ERROR_SUCCESS && RegFlushKey(key) == ERROR_SUCCESS &&
             inventory_entry(key, binding) == present;
    }
    RegCloseKey(key);
    return ok;
}

static int next(void *context, unsigned retained, unsigned view, unsigned index,
                char *name, unsigned capacity)
{
    HKEY key;
    int found;
    LONG status;
    (void)context;
    status = RegOpenKeyExA(HKEY_LOCAL_MACHINE, inventory_path(retained), 0,
                           KEY_QUERY_VALUE | view, &key);
    if (status != ERROR_SUCCESS)
        return missing(status) ? 0 : -1;
    found = inventory_value(key, index, name, capacity);
    RegCloseKey(key);
    return found;
}

static int exists(void *context, const char *parent, const char *binding, unsigned view)
{
    HKEY key;
    LONG status;
    (void)context;
    status = open_binding(parent, binding, view, KEY_READ, &key);
    if (status != ERROR_SUCCESS)
        return missing(status) ? 0 : -1;
    RegCloseKey(key);
    return 1;
}

int cal_setup_serial_win32(enum cal_setup_serial_action action, const char *setting)
{
    static const struct cal_setup_serial_registry_ops registry = {
        ensure, snapshot, store, remove_value, remove_empty
    };
    static const struct cal_setup_serial_inventory_ops ops = {
        entry, mark, next, exists, &registry
    };
    struct rdch_reg_gate gate;
    struct rdch_reg_os os;
    int result;

    if (!rdch_winreg_os(&rdch_winapi_real, &os) || os.win9x || os.major < 5 ||
        rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)&rdch_winapi_real, &os) != RDCH_REG_CURRENT)
        return 0;
    result = cal_setup_serial_inventory(&ops, NULL, action, setting, rdch_winapi_real.native64());
    rdch_reg_release(&gate);
    return result;
}
