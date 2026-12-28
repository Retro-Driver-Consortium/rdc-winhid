/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "portinf_api.h"
#include "realsys.h"

/* The SetupAPI names the modern Setup resolves on Windows 2000 to 7. The
 * resolver follows the pattern in USBWIN 1.3 pnpinst.c. */
int real_inf_family(const struct real_system *r)
{
    if (r->family == SETUP_NT_X86)
        return r->arch == ARCH_X86;
    return r->family == SETUP_NT_X64 && r->arch == ARCH_AMD64 &&
           (r->os_major > 5 || (r->os_major == 5 && r->os_minor >= 2));
}

int real_inf_api_load(const struct real_system *r, struct inf_api *a)
{
    enum inf_row row = inf_route_row(r->os_major, r->os_minor);
    if (!real_inf_family(r) || row == INF_ROW_COUNT)
        return 0;
    real_zero(a, sizeof(*a));
    a->copy = (P_CopyOEMInf)real_resolve("setupapi.dll", "SetupCopyOEMInfA", OS_OTHER);
    a->get_class = (P_GetClassDevs)real_resolve("setupapi.dll", "SetupDiGetClassDevsA", OS_OTHER);
    a->enum_device = (P_EnumDeviceInfo)real_resolve("setupapi.dll", "SetupDiEnumDeviceInfo", OS_OTHER);
    a->instance = (P_GetInstanceId)real_resolve("setupapi.dll", "SetupDiGetDeviceInstanceIdA", OS_OTHER);
    a->destroy = (P_DestroyList)real_resolve("setupapi.dll", "SetupDiDestroyDeviceInfoList", OS_OTHER);
    a->create = (P_CreateList)real_resolve("setupapi.dll", "SetupDiCreateDeviceInfoList", OS_OTHER);
    a->open = (P_OpenDevice)real_resolve("setupapi.dll", "SetupDiOpenDeviceInfoA", OS_OTHER);
    a->mode = (P_Mode)real_resolve("setupapi.dll", "SetupSetNonInteractiveMode", OS_OTHER);
    a->build = (P_BuildDrivers)real_resolve("setupapi.dll", "SetupDiBuildDriverInfoList", OS_OTHER);
    a->driver = (P_EnumDriver)real_resolve("setupapi.dll", "SetupDiEnumDriverInfoA", OS_OTHER);
    a->detail = (P_DriverDetail)real_resolve("setupapi.dll", "SetupDiGetDriverInfoDetailA", OS_OTHER);
    a->drop = (P_DestroyDrivers)real_resolve("setupapi.dll", "SetupDiDestroyDriverInfoList", OS_OTHER);
    a->get_params = (P_DevParams)real_resolve("setupapi.dll", "SetupDiGetDeviceInstallParamsA", OS_OTHER);
    a->set_params = (P_DevParams)real_resolve("setupapi.dll", "SetupDiSetDeviceInstallParamsA", OS_OTHER);
    if (row != INF_2000) {
        a->uninstall = (P_UninstallOEMInf)real_resolve("setupapi.dll", "SetupUninstallOEMInfA", OS_OTHER);
        if (!a->uninstall)
            return 0;
    }
    if (row >= INF_VISTA) {
        a->install = (P_Install)real_resolve("newdev.dll", "DiInstallDevice", OS_OTHER);
        a->selected = (P_SelectedDriver)real_resolve("setupapi.dll", "SetupDiGetSelectedDriverW",
                                                     OS_OTHER);
        if (!a->install || !a->selected)
            return 0;
    } else {
        a->select = (P_SelectDriver)real_resolve("setupapi.dll", "SetupDiSetSelectedDriverA", OS_OTHER);
        a->call = (P_CallClassInstaller)real_resolve("setupapi.dll", "SetupDiCallClassInstaller", OS_OTHER);
        if (!a->select || !a->call)
            return 0;
    }
    return a->copy && a->get_class && a->enum_device && a->instance && a->destroy &&
           a->create && a->open && (a->mode || row == INF_2000) && a->build &&
           a->driver && a->detail && a->drop && a->get_params && a->set_params;
}

/* Return nonzero when text has a NUL within its first limit bytes. */
int real_inf_terminated(const char *text, unsigned limit)
{
    unsigned i;
    for (i = 0; i < limit; ++i)
        if (!text[i])
            return 1;
    return 0;
}
