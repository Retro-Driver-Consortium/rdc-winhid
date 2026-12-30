/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * rdchdi_sys.c - the setup engine's calls of RDCHDI.EXE (record 0033
 * section 2), and nothing else. Read, not unit-tested: its proof is the
 * guest legs of record 0033 section 11.
 *
 * Every routine, structure, field and flag used here is one setupx.h (the
 * Windows 98 DDK's inc16\setupx.h) declares, each flag and field cited by
 * its documentation block. The way a devnode is taken out of the engine's
 * list and rebuilt with DiCreateDeviceInfo is the DDK's network sample's
 * (src\net\ipnew\ipmodem.cpp); the registry read is that of
 * src\net\ipnew\ipoption.cpp (SURegOpenKey and SURegQueryValueEx on
 * HKEY_LOCAL_MACHINE, no SURegInit). Every device action goes through
 * DiCallClassInstaller, with DI_NODI_DEFAULTACTION left clear so the
 * engine's default (DiSelectBestCompatDrv, DiInstallDevice,
 * DiRemoveDevice) runs when the class installer answers ERR_DI_DO_DEFAULT
 * or there is none (rdc-usb-windows design record 27 sections 5 and 9).
 * Never DI_FORCECOPY; DI_DONOTCALLCONFIGMG only for an install job whose
 * FLAGS line says nocm (rdc-usb-windows design record 0057; here for the USB
 * touch screens and touch pads of 98 and Me and the PS/2 and SMBus devices,
 * record 0033 sections 6.1 and 8), and
 * DI_NOFILECOPY only for a job whose FLAGS line says nocopy; never a
 * registry write of the helper's own: what is written is what the INF's
 * sections say, written by the engine.
 *
 * Runs once per start, on the one thread a Win16 task has. The engine's
 * dialogs are its own, owned by the hwnd Setup passed.
 */

#include <windows.h>
#include <setupx.h>
#include "rdchdi_sys.h"
#include "rdchdi_regstr.h"

#define DI_ENUM_MAX 32

/*
 * The SUReg routines return the kernel's registry codes ("use just like
 * those in kernel", setupx.h), 0 for success: ERROR_SUCCESS, which the
 * 98 windows.h defines only below WINVER 0x0400 and winerror.h otherwise.
 */
#define DI_REG_OK 0L

/*
 * One line to the result file, as soon as it is formatted (rdc-usb-windows
 * design record 27 section 4.2: written in order, the END line last). _lwrite
 * goes straight to MS-DOS's write, which Setup's own handle to the same file
 * sees at once on these systems; a short write marks the run bad, and the exit
 * code says so.
 */
void di_emit(DI_RUN *run, const char *line)
{
    UINT len = (UINT)lstrlen(line);
    if (run->file == HFILE_ERROR) {
        run->bad = 1;
        return;
    }
    if (_lwrite(run->file, line, len) != len) {
        run->bad = 1;
    }
}

static void di_call(DI_RUN *run, const char *routine, const char *arg,
                    RETERR err)
{
    di_emit(run, di_out_call(&run->out, routine, arg, (unsigned)err));
}

/*
 * The end of a job at a call that did not return OK: ERR_DI_USER_CANCEL, from
 * whichever call a Windows dialog was closed in, is cancelled (rdc-usb-windows
 * design record 27 section 5.4); anything else failed, with an ERROR line
 * first.
 */
static void di_fail(DI_RUN *run, RETERR err)
{
    if (err == ERR_DI_USER_CANCEL) {
        di_emit(run, di_out_result(&run->out, DI_V_CANCELLED, (unsigned)err));
        return;
    }
    di_emit(run, di_out_error(&run->out, di_err_name((unsigned)err),
                              (unsigned)err));
    di_emit(run, di_out_result(&run->out, DI_V_FAILED, (unsigned)err));
}

static void di_fail_self(DI_RUN *run, const char *name)
{
    di_emit(run, di_out_error(&run->out, name, 0));
    di_emit(run, di_out_result_text(&run->out, DI_V_FAILED, name));
}

/*
 * The devnode's entry in the engine's list of an enumerator's devices
 * (rdc-usb-windows design record 27 section 5.1, DIGCF_PRESENT |
 * DIGCF_ALLCLASSES for an install; section 9, DIGCF_ALLCLASSES alone for a
 * removal, so an entry that is not present is found by its registry entry):
 * the one whose szRegSubkey is Enum\<device id>, compared without case.
 */
static LPDEVICE_INFO di_find(LPDEVICE_INFO list, const char *devid)
{
    LPDEVICE_INFO e;
    for (e = list; e != NULL; e = e->lpNextDi) {
        if (di_subkey_matches(e->szRegSubkey, devid)) {
            return e;
        }
    }
    return NULL;
}

static RETERR di_list(DI_RUN *run, const DI_CMD *cmd, HWND hwnd,
                      int present, LPLPDEVICE_INFO list)
{
    char enumerator[DI_ENUM_MAX];
    RETERR err;
    *list = NULL;
    if (!di_enumerator(cmd->devid, enumerator, sizeof enumerator)) {
        return ERR_DI_INVALID_DEVICE_ID;
    }
    err = DiGetClassDevsEx(list, NULL, enumerator, hwnd,
                           present ? (DIGCF_PRESENT | DIGCF_ALLCLASSES)
                                   : DIGCF_ALLCLASSES);
    di_call(run, "DiGetClassDevsEx",
            present ? "DIGCF_PRESENT|DIGCF_ALLCLASSES" : "DIGCF_ALLCLASSES",
            err);
    return err;
}

/*
 * The ids the devnode's Enum key carries, for a no-match (rdc-usb-windows
 * design record 27 section 5.2: the disagreement with Setup's own match is
 * reported, with the ids the helper read). Read, never written.
 */
static void di_ids(DI_RUN *run, LPDEVICE_INFO lpdi)
{
    static const char *const names[2] = { "HardwareID", "CompatibleIDs" };
    HKEY hk;
    int i;
    if (SURegOpenKey(lpdi->hRegKey, lpdi->szRegSubkey, &hk) != DI_REG_OK) {
        di_emit(run, di_out_ids(&run->out, "unreadable", ""));
        return;
    }
    for (i = 0; i < 2; i++) {
        static char value[512];
        DWORD size = sizeof value;
        value[0] = '\0';
        if (SURegQueryValueEx(hk, names[i], NULL, NULL, value, &size) !=
            DI_REG_OK || !di_reg_terminate(value, size, sizeof value)) {
            value[0] = '\0';
        }
        di_emit(run, di_out_ids(&run->out, names[i], value));
    }
    SURegCloseKey(hk);
}

/*
 * rdc-usb-windows design record 27 section 5: the devnode found among the
 * present devices, its DEVICE_INFO rebuilt with the INF's class, the
 * compatible list built from this INF alone, the choice left to the class
 * installer, the copy source pointed at the INF's directory for the install
 * and put back after.
 */
void di_sys_install(DI_RUN *run, const DI_CMD *cmd, HWND hwnd)
{
    static char cls[MAX_CLASS_NAME_LEN];
    static char infname[DI_PATH_MAX + 1];
    static char dir[MAX_PATH_LEN];
    static char oldpath[MAX_PATH_LEN];
    LPDEVICE_INFO list = NULL;
    LPDEVICE_INFO lpdi = NULL;
    LPDEVICE_INFO e;
    LPDRIVER_NODE dn;
    ATOM atom = 0;
    int ldd_saved = 0;
    int classRoute = 0;
    unsigned long flags;
    RETERR err;

    err = di_list(run, cmd, hwnd, 1, &list);
    if (err != OK) {
        di_fail(run, err);
        goto cleanup;
    }
    e = di_find(list, cmd->devid);
    di_emit(run, di_out_found(&run->out, e != NULL));
    if (e == NULL) {
        di_emit(run, di_out_result(&run->out, DI_V_NOT_PRESENT, 0));
        goto cleanup;
    }

    /*
     * The INF's class, not the devnode's (rdc-usb-windows design record 27
     * section 5.1): a devnode with no driver yet has its enumerator's
     * class, often none or Unknown, and the network sample passes the class
     * of what it installs (ipndi.cpp).
     */
    cls[0] = '\0';
    err = DiGetINFClass((LPSTR)cmd->inf, INFTYPE_TEXT, cls, sizeof cls);
    di_call(run, "DiGetINFClass", cls[0] != '\0' ? cls : "-", err);
    if (err != OK) {
        di_fail(run, err);
        goto cleanup;
    }
    err = DiCreateDeviceInfo(&lpdi, e->szDescription, e->dnDevnode,
                             e->hRegKey, e->szRegSubkey, cls, hwnd);
    di_call(run, "DiCreateDeviceInfo", NULL, err);
    if (err != OK) {
        lpdi = NULL;
        di_fail(run, err);
        goto cleanup;
    }
    DiDestroyDeviceInfoList(list);
    list = NULL;

    /*
     * DI_ENUMSINGLEINF: "Set if DiBuildCompatDrvList and DiBuildClassDrvList
     * should only search the INF file specified by atDriverPath" (the
     * DEVICE_INFO block), so no other INF's driver is chosen.
     * DI_QUIETINSTALL with the quiet flag: "Set if device install API should
     * be as silent as possible using default choices wherever possible".
     */
    atom = GlobalAddAtom(cmd->inf);
    if (atom == 0) {
        di_fail_self(run, DI_SELF_NOATOM);
        goto cleanup;
    }
    lpdi->atDriverPath = atom;
    lpdi->hwndParent = hwnd;
    lpdi->Flags |= DI_ENUMSINGLEINF;
    if (cmd->flags & DI_FLAG_QUIET) {
        lpdi->Flags |= DI_QUIETINSTALL;
    }
    /*
     * DI_NOFILECOPY: "Set if DiInstallDevice should skip file copying" (the
     * DEVICE_INFO block). Setup asks for it for a later device of an INF an
     * earlier job of the same run installed (rdc-usb-windows design record 27
     * section 6): its files are in place, and setupx, one instance for every
     * process, otherwise looks for them a second time at the Windows source
     * and asks for the driver's disk.
     */
    if (cmd->flags & DI_FLAG_NOCOPY) {
        lpdi->Flags |= DI_NOFILECOPY;
    }

    err = DiBuildCompatDrvList(lpdi);
    di_call(run, "DiBuildCompatDrvList", NULL, err);
    if (err != OK) {
        di_fail(run, err);
        goto cleanup;
    }
    if (lpdi->lpCompatDrvList == NULL && cmd->classid[0] != '\0') {
        /*
         * The class route (rdc-usb-windows design record 0257): on Windows 95
         * a devnode can carry ids no model of the INF matches (there, a PCI
         * function whose enumerator gives no class-code id the INF's
         * models use), and Setup, knowing which model it wants, names it
         * in the CLASSID line. The class list of this INF alone
         * (DI_ENUMSINGLEINF holds for DiBuildClassDrvList too, the
         * DEVICE_INFO block) is built and the node whose hardware id is
         * that model's taken; the rest of the install is the compatible
         * route's. On 98 and Me Setup names a model for a touch pad alone,
         * whose INF lists no device (record 0034 section 4); without the
         * line an empty list stays no-match.
         */
        err = DiBuildClassDrvList(lpdi);
        di_call(run, "DiBuildClassDrvList", cmd->classid, err);
        if (err != OK) {
            di_fail(run, err);
            goto cleanup;
        }
        for (dn = lpdi->lpClassDrvList; dn != NULL; dn = dn->lpNextDN) {
            infname[0] = '\0';
            GlobalGetAtomName(dn->atInfFileName, infname, sizeof infname);
            if (di_class_node(cmd->classid, dn->lpszHardwareID, infname,
                              cmd->inf)) {
                break;
            }
        }
        if (dn == NULL) {
            di_ids(run, lpdi);
            di_emit(run, di_out_result(&run->out, DI_V_NO_MATCH, 0));
            goto cleanup;
        }
        lpdi->lpSelectedDriver = dn;
        classRoute = 1;
    } else if (lpdi->lpCompatDrvList == NULL) {
        di_ids(run, lpdi);
        di_emit(run, di_out_result(&run->out, DI_V_NO_MATCH, 0));
        goto cleanup;
    }

    /*
     * Windows 95's setupx.h (its DDK's inc16\setupx.h) defines no
     * DIF_SELECTBESTCOMPATDRV (0x0017 first appears in the 98 DDK's): it is
     * not sent there, and the node is chosen as below, as if the dispatcher
     * had answered ERR_DI_DO_DEFAULT (rdc-usb-windows design record 0057, step
     * 5). An explicit section selects directly from DiBuildCompatDrvList on
     * either system. No match ends the job before the selected driver is read
     * or the class installer is called.
     */
    if (classRoute) {
        err = OK;
    } else if (cmd->section[0] != '\0') {
        LPDRIVER_NODE node;

        for (node = lpdi->lpCompatDrvList; node != NULL; node = node->lpNextDN) {
            if (di_section_match(cmd->section, node->lpszSectionName)) {
                infname[0] = '\0';
                GlobalGetAtomName(node->atInfFileName, infname, sizeof infname);
                if (di_same_inf(infname, cmd->inf)) {
                    break;
                }
            }
        }
        if (node == NULL) {
            di_ids(run, lpdi);
            di_emit(run, di_out_result(&run->out, DI_V_NO_MATCH, 0));
            goto cleanup;
        }
        lpdi->lpSelectedDriver = node;
        err = OK;
    } else if (run->win95) {
        err = ERR_DI_DO_DEFAULT;
    } else {
        err = DiCallClassInstaller(DIF_SELECTBESTCOMPATDRV, lpdi);
        di_call(run, "DiCallClassInstaller", "DIF_SELECTBESTCOMPATDRV", err);
    }
    /*
     * On 98 SE the dispatcher answers ERR_DI_DO_DEFAULT for this function with
     * DI_NODI_DEFAULTACTION clear, and selects nothing (a reading of
     * rdc-usb-windows design record 27 section 5.2): it performs no default of
     * its own for DIF_SELECTBESTCOMPATDRV. The helper then takes the node of
     * the best rank (the lowest number; "Ranks go from 0 to n, where 0 is the
     * most compatible", the DRIVER_NODE block), the first of equals, as the
     * DDK's network sample selects from lpCompatDrvList itself.
     */
    if (err == ERR_DI_DO_DEFAULT) {
        LPDRIVER_NODE best = NULL;
        LPDRIVER_NODE node;
        for (node = lpdi->lpCompatDrvList; node != NULL; node = node->lpNextDN) {
            if (best == NULL || node->Rank < best->Rank) {
                best = node;
            }
        }
        lpdi->lpSelectedDriver = best;
        di_emit(run, di_out_default(&run->out, "DIF_SELECTBESTCOMPATDRV"));
        err = OK;
    }
    if (err != OK) {
        di_fail(run, err);
        goto cleanup;
    }
    dn = lpdi->lpSelectedDriver;
    if (dn == NULL) {
        di_fail_self(run, DI_SELF_NOSELECT);
        goto cleanup;
    }
    infname[0] = '\0';
    GlobalGetAtomName(dn->atInfFileName, infname, sizeof infname);
    /*
     * DriverDate is the last but two field of the 98 DDK's DRIVER_NODE,
     * which Windows 95's ends before (its lpszCompatIDs is the last): not
     * read there, the line's date written as none.
     */
    di_emit(run, di_out_driver(&run->out, infname,
                               dn->lpszSectionName != NULL ? dn->lpszSectionName : "",
                               dn->lpszDescription != NULL ? dn->lpszDescription : "",
                               dn->Rank, run->win95 ? 0U : dn->DriverDate));
    /*
     * The node's own flags, DNF_OLDDRIVER and DNF_CURRENT_DRIVER among them
     * (the DRIVER_NODE block). The helper installs the chosen node whatever
     * they say: an install, an update or, with force, a reinstall is Setup's
     * decision (rdc-usb-windows design record 23 section 5.4), and whether the
     * engine itself declines a same-version install (ERR_DI_DONT_INSTALL) is a
     * guest reading (rdc-usb-windows design record 27 section 5.2).
     */
    di_emit(run, di_out_node(&run->out, dn->Flags,
                             (cmd->flags & DI_FLAG_FORCE) != 0));
    if (!di_same_inf(infname, cmd->inf)) {
        di_fail_self(run, DI_SELF_OTHERINF);
        goto cleanup;
    }

    /*
     * LDID_SRCPATH, the "source of installation" (setupx.h's logical disk
     * ids), set to the INF's directory for the install and restored after
     * (rdc-usb-windows design record 27 section 5.3); a path that cannot be
     * saved is not changed.
     */
    if (di_inf_dir(cmd->inf, dir, sizeof dir)) {
        oldpath[0] = '\0';
        err = CtlGetLddPath(LDID_SRCPATH, oldpath);
        di_call(run, "CtlGetLddPath", oldpath[0] != '\0' ? oldpath : "-", err);
        if (err == OK) {
            err = CtlSetLddPath(LDID_SRCPATH, dir);
            di_call(run, "CtlSetLddPath", dir, err);
            ldd_saved = 1;
        }
    }

    /*
     * Both the Windows 95 and 98 DDK inc16\setupx.h define
     * DI_DONOTCALLCONFIGMG (0x00020000) and DI_NEEDREBOOT (0x00000100). Setup
     * may ask for it on Windows 95 for a devnode that already has a driver:
     * without it, DiInstallDevice stops, removes and re-adds the devnode, and
     * Windows 95 may then give it other resources than the ones it had (for a
     * PCI function, a memory range inside system memory, rdc-usb-windows
     * design record 0057). The new driver takes over at the restart
     * DI_NEEDREBOOT asks for, with the resources it had.
     */
    if (cmd->flags & DI_FLAG_NOCM) {
        lpdi->Flags |= DI_DONOTCALLCONFIGMG | DI_NEEDREBOOT;
    }

    err = DiCallClassInstaller(DIF_INSTALLDEVICE, lpdi);
    di_call(run, "DiCallClassInstaller", "DIF_INSTALLDEVICE", err);
    flags = (unsigned long)lpdi->Flags;
    di_emit(run, di_out_flags(&run->out, flags));
    if (ldd_saved) {
        RETERR back = CtlSetLddPath(LDID_SRCPATH, oldpath);
        di_call(run, "CtlSetLddPath", oldpath[0] != '\0' ? oldpath : "-", back);
    }
    if (err != OK && err != ERR_DI_USER_CANCEL) {
        di_fail(run, err);
    } else {
        di_emit(run, di_out_result(&run->out,
                                   di_verdict(DI_JOB_INSTALL, (unsigned)err, flags),
                                   (unsigned)err));
    }

cleanup:
    if (lpdi != NULL) {
        DiDestroyDeviceInfoList(lpdi);
    }
    if (list != NULL) {
        DiDestroyDeviceInfoList(list);
    }
    if (atom != 0) {
        GlobalDeleteAtom(atom);
    }
}

/*
 * The removal (rdc-usb-windows design record 27 section 9): the entry found
 * among every entry of the enumerator, present or not, rebuilt with its own
 * class (there is no INF), and removed globally through the class
 * installer, the engine's DiRemoveDevice the default. REMOVEDEVICE_PARAMS
 * is attached through lpClassInstallParams with DI_CLASSINSTALLPARAMS
 * ("Set if the lpClassInstallParams field points to a class install
 * parameter block") and detached again before the DEVICE_INFO is
 * destroyed, since it lives on this stack.
 */
void di_sys_remove(DI_RUN *run, const DI_CMD *cmd, HWND hwnd)
{
    REMOVEDEVICE_PARAMS rdp;
    LPDEVICE_INFO list = NULL;
    LPDEVICE_INFO lpdi = NULL;
    LPDEVICE_INFO e;
    unsigned long flags;
    RETERR err;

    err = di_list(run, cmd, hwnd, 0, &list);
    if (err != OK) {
        di_fail(run, err);
        goto cleanup;
    }
    e = di_find(list, cmd->devid);
    di_emit(run, di_out_found(&run->out, e != NULL));
    if (e == NULL) {
        di_emit(run, di_out_result(&run->out, DI_V_NOT_FOUND, 0));
        goto cleanup;
    }
    err = DiCreateDeviceInfo(&lpdi, e->szDescription, e->dnDevnode,
                             e->hRegKey, e->szRegSubkey,
                             e->szClassName[0] != '\0' ? e->szClassName : NULL,
                             hwnd);
    di_call(run, "DiCreateDeviceInfo",
            e->szClassName[0] != '\0' ? e->szClassName : "-", err);
    if (err != OK) {
        lpdi = NULL;
        di_fail(run, err);
        goto cleanup;
    }
    DiDestroyDeviceInfoList(list);
    list = NULL;

    rdp.cbSize = sizeof rdp;
    rdp.dwFlags = DI_REMOVEDEVICE_GLOBAL;
    rdp.dwConfigID = 0;
    lpdi->hwndParent = hwnd;
    lpdi->lpClassInstallParams = (LPARAM)(LPREMOVEDEVICE_PARAMS)&rdp;
    lpdi->Flags |= DI_CLASSINSTALLPARAMS;

    err = DiCallClassInstaller(DIF_REMOVE, lpdi);
    di_call(run, "DiCallClassInstaller", "DIF_REMOVE", err);
    flags = (unsigned long)lpdi->Flags;
    di_emit(run, di_out_flags(&run->out, flags));
    lpdi->Flags &= ~DI_CLASSINSTALLPARAMS;
    lpdi->lpClassInstallParams = 0;
    if (err != OK && err != ERR_DI_USER_CANCEL) {
        di_fail(run, err);
    } else {
        di_emit(run, di_out_result(&run->out,
                                   di_verdict(DI_JOB_REMOVE, (unsigned)err, flags),
                                   (unsigned)err));
    }

cleanup:
    if (lpdi != NULL) {
        DiDestroyDeviceInfoList(lpdi);
    }
    if (list != NULL) {
        DiDestroyDeviceInfoList(list);
    }
}

/*
 * The section job (record 0033 section 2): an INF install section run with
 * no device node, as RUNDLL setupx.dll,InstallHinfSection runs one, by the
 * same calls DiInstallDevice makes around the driver node's section
 * ("install a device by GenInstalling the install section", the 98 DDK's
 * DiInstallDevice page; DI_NOVCP, "Don't do vcpOpen/vcpClose", setupx.h):
 * the INF opened with IpOpen, a copy session opened with VcpOpen and the
 * engine's own callback vcpUICallbackProc (the VCPUIINFO block: "have
 * vcpUICallbackProc as the callback for vcpOpen with an appropriately
 * filled in VCPUIINFO structure"), the section run with GenInstall and the
 * Windows 95 DDK's GENINSTALL_DO_ALL, the session closed with VCPFL_ALL
 * (VCPFL_ABANDON after a failed GenInstall, so nothing of a half-read
 * section is copied), the INF closed. The copy source is the INF's
 * directory for the run, as the install job sets it, and is put back
 * after. A file in use at the copy sets VCPUI_RENAMEREQUIRED ("reboot
 * required"), and the verdict is installed-restart.
 *
 * With FLAGS nocopy the section runs without GENINSTALL_DO_FILES
 * (di_section_gen_flags): nothing is queued, and the copy session is
 * still opened and closed so the calls and their trace stay the same in
 * both forms.
 *
 * No progress gauge is asked for (VCPUI_CREATEPROGRESS clear): the helper
 * shows no window of its own, and a disk prompt, should a source file be
 * missing, is the engine's, owned by Setup's window.
 */
void di_sys_section(DI_RUN *run, const DI_CMD *cmd, HWND hwnd)
{
    static char dir[MAX_PATH_LEN];
    static char oldpath[MAX_PATH_LEN];
    VCPUIINFO ui;
    HINF hinf = NULL;
    int opened = 0;
    int ldd_saved = 0;
    unsigned long restart = 0UL;
    RETERR err;
    RETERR closed;

    if (di_inf_dir(cmd->inf, dir, sizeof dir)) {
        oldpath[0] = '\0';
        err = CtlGetLddPath(LDID_SRCPATH, oldpath);
        di_call(run, "CtlGetLddPath", oldpath[0] != '\0' ? oldpath : "-", err);
        if (err == OK) {
            err = CtlSetLddPath(LDID_SRCPATH, dir);
            di_call(run, "CtlSetLddPath", dir, err);
            ldd_saved = 1;
        }
    }

    err = IpOpen(cmd->inf, &hinf);
    di_call(run, "IpOpen", di_basename(cmd->inf), err);
    if (err != OK) {
        hinf = NULL;
        goto done;
    }
    opened = 1;

    ui.flags = 0;
    ui.hwndParent = hwnd;
    ui.hwndProgress = NULL;
    ui.idPGauge = 0;
    ui.lpfnStatCallback = NULL;
    ui.lUserData = 0;
    ui.ldidCurrent = 0;
    err = VcpOpen(vcpUICallbackProc, (LPARAM)(LPVCPUIINFO)&ui);
    di_call(run, "VcpOpen", NULL, err);
    if (err != OK) {
        goto done;
    }
    err = GenInstall(hinf, cmd->section, (WORD)di_section_gen_flags(cmd->flags));
    di_call(run, "GenInstall", cmd->section, err);
    closed = VcpClose(err == OK ? VCPFL_ALL : VCPFL_ABANDON, NULL);
    di_call(run, "VcpClose", err == OK ? "VCPFL_ALL" : "VCPFL_ABANDON", closed);
    if (err == OK) {
        err = closed;
    }
    if ((ui.flags & DI_VCPUI_RENAMEREQUIRED) != 0) {
        restart = DI_FL_NEEDREBOOT;
    }

done:
    if (opened) {
        RETERR shut = IpClose(hinf);
        di_call(run, "IpClose", NULL, shut);
    }
    if (ldd_saved) {
        RETERR back = CtlSetLddPath(LDID_SRCPATH, oldpath);
        di_call(run, "CtlSetLddPath", oldpath[0] != '\0' ? oldpath : "-", back);
    }
    if (err != OK) {
        di_emit(run, di_out_error(&run->out, di_err_name((unsigned)err),
                                  (unsigned)err));
    }
    di_emit(run, di_out_result(&run->out,
                               di_verdict(DI_JOB_SECTION, (unsigned)err, restart),
                               (unsigned)err));
}

/*
 * HKLM\Software\Microsoft\Windows\CurrentVersion's VersionNumber, the
 * build string each edition's setup writes there (di_system_supported
 * holds the seven of record 0033 section 3.2). Read, never written.
 */
int di_sys_version_number(char *out, unsigned size)
{
    HKEY hk;
    DWORD cb = (DWORD)size;
    DWORD rc;
    out[0] = '\0';
    if (SURegOpenKey(HKEY_LOCAL_MACHINE,
                     "Software\\Microsoft\\Windows\\CurrentVersion",
                     &hk) != DI_REG_OK) {
        return 0;
    }
    rc = SURegQueryValueEx(hk, "VersionNumber", NULL, NULL, out, &cb);
    SURegCloseKey(hk);
    if (rc != DI_REG_OK || !di_reg_terminate(out, cb, size)) {
        out[0] = '\0';
        return 0;
    }
    return 1;
}
