/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_FAKEINF_H
#define RDC_FAKEINF_H
#include "../setupcore.h"

/* A fake PnP and SetupAPI world for the S5 host fixtures (record 0011,
 * section 7.6.8 item 8). fakeinf.c defines real_resolve and real_zero, so
 * a fixture links it instead of realsys.c, and every export of the item 7
 * table, the advapi32 registry readers and GetVersionExA resolve to fakes
 * over the one world below. The Inf directory, the private sources and
 * the SetupAPI text log are real files under root, so that kernel32 file
 * calls of the code under test see them. Catalogs, the driver store,
 * devices and registry values are in memory.
 *
 * Every fake API call and every subeffect inside one takes the next
 * ordinal. fault_at fails that ordinal: an API ordinal fails the call
 * before any effect, a subeffect ordinal stops the call after the earlier
 * subeffects. trace[] names each ordinal ("SetupCopyOEMInfA",
 * "SetupCopyOEMInfA:inf", ...), so a fixture can first run clean, read
 * the trace and then cut at every ordinal. Calls that cannot report a
 * failure (SetupSetNonInteractiveMode, SetupCloseInfFile, the CryptCAT
 * release and close calls and CertFreeCertificateContext) take an
 * ordinal but ignore a fault.
 * Modelled choices where Windows behaviour was not observed here: field 0
 * of a keyless INF line fails, phantom devnodes report their parent, and
 * the log section stamps are counters. */

#define FAKEINF_DEVICES 32
#define FAKEINF_CLASSES 8
#define FAKEINF_PUBLISHED 16
#define FAKEINF_CATALOGS 16
#define FAKEINF_MEMBERS 8
#define FAKEINF_TRACE 4096
#define FAKEINF_REBINDS 4
#define FAKEINF_IDS 512
#define FAKEINF_FILTERS 2048
#define FAKEINF_PATH 260
#define FAKEINF_NAME 64
#define FAKEINF_GUID 39
#define FAKEINF_HASH 41

/* Driver Signing class catalog subsystem, the CatRoot folder name. */
#define FAKEINF_CATROOT "{F750E6C3-38EE-11D1-85E5-00C04FC295EE}"
#define FAKEINF_WHQL_SIGNER "Microsoft Windows Hardware Compatibility Publisher"

/* WinVerifyTrust outcome of a catalog. The driver action accepts WHQL
 * only, with the signer name in the DRIVER_VER_INFO of the call; the
 * generic action accepts WHQL and PUBLISHER, and answers an untrusted
 * root for UNTRUSTED. UNSIGNED has no signature. With
 * wvt_certificate set, every signed catalog (WHQL, PUBLISHER, UNTRUSTED)
 * also returns a signer certificate the caller must free. */
enum fakeinf_trust { FAKEINF_UNSIGNED, FAKEINF_WHQL, FAKEINF_PUBLISHER, FAKEINF_UNTRUSTED };


struct fakeinf_device {
    int exists, present;
    char id[FAKEINF_PATH];
    unsigned parent;                    /* device index + 1, 0 for the root */
    char hardware[FAKEINF_IDS], compatible[FAKEINF_IDS]; /* REG_MULTI_SZ */
    unsigned hardware_len, compatible_len;
    char class_guid[FAKEINF_GUID];
    unsigned long status, problem;      /* CM_Get_DevNode_Status, when present */
    int status_fails;                   /* and that call fails for it */
    /* Driver key (DIREG_DRV). driver_key zero means no key. */
    int driver_key;
    int hardware_values;                /* its hardware key (DIREG_DEV) holds one */
    int driver_values;                  /* its driver key holds one that is not Windows' */
    int key_closed;                 /* n: the nth open from now is refused */
    char inf_path[FAKEINF_NAME], inf_section[FAKEINF_NAME];
    char matching_id[FAKEINF_PATH], driver_version[FAKEINF_NAME], provider[FAKEINF_NAME];
    char service[32];
    /* Instance UpperFilters and LowerFilters; len 0 is an absent value. */
    char upper[FAKEINF_FILTERS], lower[FAKEINF_FILTERS];
    unsigned upper_len, lower_len;
    unsigned installs, removals;        /* completed bind and DIF_REMOVE calls */
    int vetoes, leaving;                /* DIF_REMOVE waits for the restart; it was called */
    int bind_waits;                     /* its binds report DI_NEEDREBOOT */
    int bind_fails;                     /* its binds fail */
    char fails_from[32];                /* so do those from this INF */
    unsigned long config;               /* ConfigFlags; 0 is an absent value */
    char friendly[200], desc[200];      /* FriendlyName and DeviceDesc; "" is none */
};

struct fakeinf_class {
    char guid[FAKEINF_GUID];
    char upper[FAKEINF_FILTERS], lower[FAKEINF_FILTERS];
    unsigned upper_len, lower_len;
};

/* One oemN.inf of the Inf directory. pnf, catalog and store say whether
 * those identities exist. copies counts SetupCopyOEMInfA calls that
 * returned this name. original_inf and original_catalog are the source
 * names SetupQueryInfOriginalFileInformationA returns. */
struct fakeinf_published {
    int exists, pnf, catalog, store;
    char name[16];                      /* "oemN.inf" */
    char original_inf[FAKEINF_NAME], original_catalog[FAKEINF_NAME];
    char store_path[FAKEINF_PATH];
    char source[FAKEINF_PATH];          /* source path of the first copy */
    unsigned copies;
};

struct fakeinf_member {
    char tag[FAKEINF_HASH];             /* upper-case SHA-1 hex of the file */
    char file[FAKEINF_NAME];
};

/* A catalog, keyed by its file name. A source catalog is found by
 * CryptCATOpen on any path ending in its name. registered is nonzero when
 * it is in the system catalog database, under oem_name on 5.x. */
struct fakeinf_catalog {
    int exists, registered;
    char name[FAKEINF_NAME], oem_name[16];
    enum fakeinf_trust trust;
    int sha1_signature;                 /* the signature 5.x accepts */
    char signer[FAKEINF_NAME];          /* publisher name for FAKEINF_PUBLISHER */
    unsigned members;
    struct fakeinf_member member[FAKEINF_MEMBERS];
};

/* Asynchronous Windows rebind: when ordinal at is taken, device (index)
 * gets the given InfPath and InfSection, as if PnP had rebound it. */
struct fakeinf_rebind {
    unsigned at, device;
    char inf_path[FAKEINF_NAME], inf_section[FAKEINF_NAME];
    int fired;
};

struct fakeinf_world {
    char root[FAKEINF_PATH];            /* SystemRoot of the fake installation */
    unsigned long os_major, os_minor, service_pack;
    int amd64;              /* an x64 system: NTamd64 sections */
    unsigned devices, classes;
    struct fakeinf_device device[FAKEINF_DEVICES];
    struct fakeinf_class klass[FAKEINF_CLASSES];
    struct fakeinf_published published[FAKEINF_PUBLISHED];
    struct fakeinf_catalog catalog[FAKEINF_CATALOGS];
    unsigned next_oem;                  /* lowest OEM number considered */
    /* Driver signing policy inputs; -1 is an absent value. */
    long policy_machine, policy_user, policy_group;
    int quiet;                          /* SetupSetNonInteractiveMode state */
    int install_restart;                /* binds report DI_NEEDREBOOT */
    /* Faults and the trace. */
    unsigned ordinal, fault_at;
    unsigned long fault_error;
    int late_copies;                    /* DIF_INSTALLDEVICE that copies the files */
    int port_question;                  /* Windows asked about the keyboard's driver */
    int copy_fails;                     /* SetupCopyOEMInf fails, and not for trust */
    int uninstall_refuses;              /* SetupUninstallOEMInf wants to be forced */
    unsigned traced;
    const char *trace[FAKEINF_TRACE];
    const char *missing;                /* export name that resolves to NULL */
    struct fakeinf_rebind rebind[FAKEINF_REBINDS];
    void (*hook)(unsigned ordinal, const char *what);
    void (*enumerated)(unsigned device); /* CM_Reenumerate_DevNode of one device */
    /* Names the fixture resolves itself, before the fakes. */
    void *(*resolve)(const char *module, const char *name);
    /* Open handles, for leak checks. */
    unsigned open_lists, open_keys, open_infs, open_catalogs, open_admins, open_catinfo;
    int wvt_certificate;                /* WinVerifyTrust returns signer certificates */
    unsigned open_certs;                /* returned and not yet freed */
    unsigned long reg_access;           /* every REGSAM RegOpenKeyExA was given, ORed */
    /* The last WinVerifyTrust call. */
    unsigned wvt_calls;
    unsigned long wvt_ui, wvt_union, wvt_provflags, wvt_revocation;
    int wvt_driver_action;
};
extern struct fakeinf_world fakeinf;

/* Clear the world, create root\Inf and root\System32 under the existing
 * directory root, and add the root devnode HTREE\ROOT\0 as device 0.
 * Returns zero on failure. */
int fakeinf_init(const char *root, unsigned long major, unsigned long minor);
/* Add a device; parent is a device index or -1 for the root devnode.
 * hardware and compatible are '|'-separated lists ("" for none). Returns
 * the device index or -1. */
/* A list "A|B" as REG_MULTI_SZ bytes; their number. */
unsigned fakeinf_multi(const char *list, char *out, unsigned size);
int fakeinf_device(const char *id, int parent, const char *hardware, const char *compatible,
                   const char *class_guid, int present);
/* Set the device's driver key; NULL inf removes it. */
void fakeinf_driver_key(unsigned device, const char *inf, const char *section,
                        const char *matching, const char *version, const char *provider);
/* Set a '|'-separated filter list on a device or class; NULL deletes it. */
void fakeinf_device_filters(unsigned device, int upper, const char *list);
int fakeinf_class(const char *guid, const char *upper, const char *lower);
/* Add a catalog with members "file=TAG|file=TAG"; a member written as
 * "file" alone takes the SHA-1 of dir\file. Returns the index or -1. */
int fakeinf_catalog_add(const char *name, const char *dir, const char *members,
                        enum fakeinf_trust trust, int sha1_signature);
/* Upper-case SHA-1 hex of a file; zero when it cannot be read. */
int fakeinf_sha1_file(const char *path, char hex[FAKEINF_HASH]);
/* Write a file (creating or replacing it). Returns zero on failure. */
int fakeinf_write_file(const char *path, const char *text);
/* Published entry for "oemN.inf", or NULL. */
struct fakeinf_published *fakeinf_find_published(const char *name);
/* Devices, present or not, whose driver key names the OEM INF. */
unsigned fakeinf_references(const char *oem);
/* Take the next ordinal for a call a fixture fakes itself; nonzero is the
 * injected fault. */
int fakeinf_take(const char *what);
/* The process died: drop its open lists, INFs and handle counts. */
void fakeinf_process_gone(void);
/* Complete every pending restart: problem 14 devices start. */
void fakeinf_boot(void);
/* Ordinal of the first trace entry equal to what, from first; 0 if none. */
unsigned fakeinf_trace_find(const char *what, unsigned first);
#endif
