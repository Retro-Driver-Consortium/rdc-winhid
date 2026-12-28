/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * rdchdi_core.h - the pure part of RDCHDI.EXE, the Windows 95, 98 and Me
 * device install helper of Setup (record 0033 section 2). It arrived from
 * rdc-usb-windows (its RDCUDI.EXE, src/installer/di), which took it from
 * xHCI98 3.6.0.0 (xhciinst/di); "rdc-usb-windows design record N" below is
 * that repository's record, whose section is where the rule was decided.
 *
 * C89 with no Windows header and no far pointer: Open Watcom's 16-bit
 * compiler builds it into the helper (large model, where every pointer is
 * far by default and an int is 16 bits), and wcl386 builds it into the
 * host suite test\t_rdchdi.c. Nothing here assumes an int wider than 16
 * bits; a value that may exceed 65535 is an unsigned long.
 *
 * What it holds: the command line and the job file, the result file's
 * lines (formatted one at a time into a caller's buffer, the system part
 * writing and flushing each before the next), the setup engine's error
 * names and the values the helper tests (read from the Windows 98 DDK's
 * setupx.h, which t_rdchdi.c checks against the header where it is
 * present), the editions it runs on, and the verdict rule.
 */

#ifndef RDCHDI_CORE_H
#define RDCHDI_CORE_H

/*
 * Lengths. A device id is at most cfgmgr32's MAX_DEVICE_ID_LEN (200); a path
 * at most 255 characters, the length of the one atom the engine keeps the
 * INF's path in (DEVICE_INFO.atDriverPath); a version string at most 31.
 */
#define DI_DEVID_MAX        200
#define DI_PATH_MAX         255
#define DI_VERSION_MAX      31
#define DI_SECTION_MAX      63
#define DI_CLASSID_MAX      63
#define DI_LINE_MAX         1024

/*
 * The job file: its path on the command line at most 80 characters, so the
 * command tail stays at 112 at most, under the 126 a 16-bit program is
 * given (rdc-usb-windows design record 27 section 4.1); the file itself at
 * most 2048 bytes.
 */
#define DI_JOBPATH_MAX      80
#define DI_JOBFILE_MAX      2048

#define DI_JOB_NONE         0
#define DI_JOB_INSTALL      1
#define DI_JOB_REMOVE       2
#define DI_JOB_PROBE        3
#define DI_JOB_SECTION      4   /* an INF install section with no device
                                   node (record 0033 section 2)          */
#define DI_JOB_INDEX        6

#define DI_FLAG_FORCE       0x0001
#define DI_FLAG_QUIET       0x0002
#define DI_FLAG_NOCOPY      0x0004  /* DI_NOFILECOPY */
#define DI_FLAG_NOCM        0x0008  /* DI_DONOTCALLCONFIGMG and DI_NEEDREBOOT:
                                       a Windows 95 devnode that already has a
                                       driver is not stopped, removed and
                                       re-added (rdc-usb-windows design record
                                       0057)                                 */

/*
 * What di_parse found, in the order it looks: the command line and the job
 * file's RESULT line first (with no usable result path nothing can be
 * reported, and the helper exits without a file), then the version
 * (compared before the rest of the job is read), then the job file whole.
 */
#define DI_PARSE_OK         0
#define DI_PARSE_NOFILE     1
#define DI_PARSE_VERSION    2
#define DI_PARSE_COMMAND    3

typedef struct _DI_CMD {
    int job;
    char version[DI_VERSION_MAX + 1];
    char result[DI_PATH_MAX + 1];
    unsigned long hwnd;
    char devid[DI_DEVID_MAX + 1];
    char inf[DI_PATH_MAX + 1];
    char section[DI_SECTION_MAX + 1];
    char classid[DI_CLASSID_MAX + 1];  /* the CLASSID line: the model's
                                          hardware id of the class route
                                          (rdc-usb-windows design record
                                          0257); "" none */
    unsigned flags;
    const char *why;
} DI_CMD;

int di_cmdline(const char *cmdline, char *version, unsigned vsize,
               char *jobpath, unsigned jsize);
int di_parse(const char *cmdline, const char *jobtext, const char *own_version,
             DI_CMD *cmd);

int di_path_ok(const char *path, int want_inf);
int di_devid_ok(const char *devid);
/* An INF section name as a SECTION line may give it: 1 to DI_SECTION_MAX
 * characters, none of the INF syntax's brackets, ';', '"' or '%', which
 * would make it another name than the one the INF holds. */
int di_section_ok(const char *section);

int di_enumerator(const char *devid, char *out, unsigned size);
int di_subkey_matches(const char *subkey, const char *devid);
int di_inf_dir(const char *inf, char *out, unsigned size);
int di_section_match(const char *requested, const char *actual);
/*
 * The class route's node (rdc-usb-windows design record 0257): 1 when a
 * node of the class list (DiBuildClassDrvList over the job's INF alone) is
 * the model the CLASSID line names: its hardware id that id, compared
 * without case, and its INF the job's (di_same_inf). A NULL or empty id is
 * no match.
 */
int di_class_node(const char *classid, const char *hwid,
                  const char *atom_text, const char *inf);
int di_same_inf(const char *atom_text, const char *inf);
const char *di_basename(const char *path);
/* 1 when the VersionNumber is one of the seven editions of record 0033
 * section 3.2. Which folder's Setup runs on which is Setup's check; the
 * helper ships in both folders and runs on all seven. */
int di_system_supported(const char *version_number);
/* 1 when the VersionNumber is one of Windows 95's (4.00.950, 4.00.1111,
 * 4.03.1212, 4.03.1214): its SETUPX.DLL defines no DIF_SELECTBESTCOMPATDRV
 * and its DRIVER_NODE no DriverDate (the Windows 95 DDK's inc16\setupx.h),
 * which the install job then does without (rdc-usb-windows design record
 * 0057, step 5). */
int di_system_95(const char *version_number);
int di_ieq(const char *a, const char *b);

/*
 * The setup engine's values the helper tests or writes, as setupx.h has them
 * (the Windows 98 DDK's inc16\setupx.h). t_rdchdi.c reads each again from
 * the header.
 */
#define DI_OK                       0
#define DI_ERR_DO_DEFAULT           506
#define DI_ERR_USER_CANCEL          507
#define DI_ERR_DONT_INSTALL         524
#define DI_FL_NEEDRESTART           0x00000080UL
#define DI_FL_NEEDREBOOT            0x00000100UL
#define DI_FL_ENUMSINGLEINF         0x00010000UL
#define DI_FL_CLASSINSTALLPARAMS    0x00100000UL
#define DI_FL_QUIETINSTALL          0x00800000UL
#define DI_DNF_OLDDRIVER            0x00000002UL
#define DI_DNF_CURRENT_DRIVER       0x00000100UL

/*
 * The section job's GenInstall flags: the Windows 95 DDK's
 * GENINSTALL_DO_ALL, every part of an install section the 95 engine
 * knows (files, INI, registry, INI to registry, CONFIG.SYS and
 * AUTOEXEC.BAT, log configurations). The 98 DDK's GENINSTALL_DO_ALL adds
 * REGSRCPATH, IME and PERUSER, which Windows 95 does not define; an
 * install section of this package uses none of them.
 */
#define DI_GEN_DO_FILES             0x0001U
#define DI_GEN_DO_INI               0x0002U
#define DI_GEN_DO_REG               0x0004U
#define DI_GEN_DO_INI2REG           0x0008U
#define DI_GEN_DO_CFGAUTO           0x0010U
#define DI_GEN_DO_LOGCONFIG         0x0020U
#define DI_GEN_DO_ALL_95            (DI_GEN_DO_FILES | DI_GEN_DO_INI | \
                                     DI_GEN_DO_REG | DI_GEN_DO_INI2REG | \
                                     DI_GEN_DO_CFGAUTO | DI_GEN_DO_LOGCONFIG)
/* DI_GEN_DO_ALL_95, less DI_GEN_DO_FILES when the section job's FLAGS
 * line says nocopy (rdchdi_core.c says why). */
unsigned di_section_gen_flags(unsigned flags);
/* VCPUIINFO.flags after the copy session: "as a result of a file being in
 * use at copy, reboot required" (setupx.h, both DDKs). */
#define DI_VCPUI_RENAMEREQUIRED     0x0004U

typedef struct _DI_ERRNAME {
    unsigned value;
    const char *name;
} DI_ERRNAME;

extern const DI_ERRNAME di_errnames[];
extern const unsigned di_errname_count;
const char *di_err_name(unsigned err);

/*
 * The verdict words. The probe does nothing but write its file; its
 * verdict, probed, says it ran to its end on a system it accepts.
 */
#define DI_V_INSTALLED          "installed"
#define DI_V_INSTALLED_RESTART  "installed-restart"
#define DI_V_REMOVED            "removed"
#define DI_V_REMOVED_RESTART    "removed-restart"
#define DI_V_CANCELLED          "cancelled"
#define DI_V_NO_MATCH           "no-match"
#define DI_V_NOT_PRESENT        "not-present"
#define DI_V_NOT_FOUND          "not-found"
#define DI_V_FAILED             "failed"
#define DI_V_REFUSED            "refused"
#define DI_V_PROBED             "probed"
#define DI_V_INDEXED            "indexed"

/*
 * The verdict of the last engine call of a job. For install and remove, 0
 * is done, with the restart flags the engine returned in DEVICE_INFO.Flags;
 * ERR_DI_USER_CANCEL is a Windows dialog the user closed; anything else
 * failed. For section, 0 is installed, with restart when flags carries
 * DI_FL_NEEDREBOOT (the copy session's rename-required, which the system
 * part turns into it), and anything else failed: the job has no device
 * dialog to cancel.
 */
const char *di_verdict(int job, unsigned err, unsigned long flags);

/*
 * The helper's own failures that are no engine error: the class
 * installer's choice left no selected driver, or one from another INF (with
 * DI_ENUMSINGLEINF neither can happen if the engine does what the flag's
 * block says, so each is reported, never worked around); and no atom for
 * the INF's path. Written as "failed <name> 0".
 */
#define DI_SELF_NOSELECT        "RDCHDI_NO_SELECTION"
#define DI_SELF_OTHERINF        "RDCHDI_OTHER_INF"
#define DI_SELF_NOATOM          "RDCHDI_NO_ATOM"

/*
 * The result file, one line at a time. di_out_* format the next line into
 * out->line (CRLF-terminated), count it and return it. A field that would
 * not fit is left out whole and out->overflow is set; the lengths above
 * keep every line well inside DI_LINE_MAX. di_out_end writes "END <n>", n
 * being the number of lines before it.
 */
typedef struct _DI_OUT {
    char line[DI_LINE_MAX];
    unsigned len;
    unsigned count;
    int overflow;
} DI_OUT;

void di_out_init(DI_OUT *out);
const char *di_out_header(DI_OUT *out, const char *version);
const char *di_out_job(DI_OUT *out, const DI_CMD *cmd);
const char *di_out_found(DI_OUT *out, int found);
const char *di_out_driver(DI_OUT *out, const char *inf_name,
                          const char *section, const char *description,
                          unsigned rank, unsigned dos_date);
const char *di_out_call(DI_OUT *out, const char *routine, const char *arg,
                        unsigned err);
const char *di_out_flags(DI_OUT *out, unsigned long flags);
const char *di_out_default(DI_OUT *out, const char *function);
const char *di_out_node(DI_OUT *out, unsigned long node_flags, int force);
const char *di_out_ids(DI_OUT *out, const char *value_name,
                       const char *value);
const char *di_out_error(DI_OUT *out, const char *name, unsigned err);
const char *di_out_result(DI_OUT *out, const char *verdict, unsigned err);
const char *di_out_result_text(DI_OUT *out, const char *verdict,
                               const char *detail);
const char *di_out_refused(DI_OUT *out, const char *reason,
                           const char *detail);
const char *di_out_end(DI_OUT *out);

#endif
