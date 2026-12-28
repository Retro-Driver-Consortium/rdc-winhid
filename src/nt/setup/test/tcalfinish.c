/* SPDX-License-Identifier: GPL-2.0-or-later */
#define real_lock unused_file_lock
#define real_unlock unused_file_unlock
#define real_calibration_target unused_file_target
#define real_calibration_read_port unused_file_read_port
#define real_calibration_image unused_file_image
#define real_calibration_public_image unused_file_public_image
#define real_calibration_publish unused_file_publish
#define real_calibration_child unused_file_child
#define real_calibration_receipts unused_file_receipts
#include "tportfile.c"
#undef real_lock
#undef real_unlock
#undef real_calibration_target
#undef real_calibration_read_port
#undef real_calibration_image
#undef real_calibration_public_image
#undef real_calibration_publish
#undef real_calibration_child
#undef real_calibration_receipts
#undef RegOpenKeyExA

#include "../calrecord.h"
#include "../setupui.h"
#include "../../../win32/calcli/calui_logic.h"

/* These ports replace the file fixture variants included above. */
enum setup_status real_lock(void *);
void real_unlock(void *);
int real_calibration_target(struct real_system *, char *);
void real_calibration_read_port(struct real_system *, struct setup_ports *, struct setup_apply_port *);
int real_calibration_image(struct real_system *, const struct setup_generation *, char *);
int real_calibration_public_image(struct real_system *, char *);
int real_calibration_publish(struct real_system *, unsigned long, int);
unsigned long real_calibration_child(struct real_system *, const struct setup_generation *,
                                     unsigned long, int *);

static const struct setup_apply_port *journal;
static struct setup_workspace child_work;
static unsigned long identity, control;
static int installed_lock, admission, errors;
static unsigned offered, claims, runs, published;
static unsigned char receipts[2][RDCH_RECEIPT_SIZE];
static unsigned receipt_length[2];
static const char client_image[] = "C:\\WIN\\RDCHID\\RDCHCFN.EXE";

static LONG WINAPI finish_open_key(HKEY key, LPCSTR path, DWORD reserved,
                                   REGSAM access, PHKEY out)
{
    if (key == HKEY_LOCAL_MACHINE && !reserved && access == KEY_QUERY_VALUE) {
        if (!lstrcmpA(path, "Software\\RDC\\WinHid"))
            *out = (HKEY)6;
        else if (!lstrcmpA(path, "SYSTEM\\Select"))
            *out = (HKEY)7;
        else if (!lstrcmpA(path, CAL_SETUP_HOSTED_STATUS))
            *out = (HKEY)8;
        else
            return fake_open_key(key, path, reserved, access, out);
        return ERROR_SUCCESS;
    }
    return fake_open_key(key, path, reserved, access, out);
}

static LONG WINAPI finish_read_value(HKEY key, LPCSTR name, LPDWORD reserved,
                                     LPDWORD type, LPBYTE value, LPDWORD size)
{
    if (key == (HKEY)5)
        return fake_witness_read(key, name, reserved, type, value, size);
    if (*size != sizeof(DWORD))
        return ERROR_INVALID_DATA;
    if (key == (HKEY)6 && !lstrcmpA(name, "InstallationIdentity"))
        *(DWORD *)value = identity;
    else if (key == (HKEY)7 && !lstrcmpA(name, "Current"))
        *(DWORD *)value = control;
    else if (key == (HKEY)8 && !lstrcmpA(name, "BootNonce"))
        *(DWORD *)value = 0x12345678UL;
    else
        return ERROR_FILE_NOT_FOUND;
    *type = REG_DWORD;
    return ERROR_SUCCESS;
}

#define RegOpenKeyExA finish_open_key
#define RegQueryValueExA finish_read_value
#define real_calrecord_console unused_console
#include "finish-record.h"
#undef real_calrecord_console

int real_calrecord_console(void)
{
    return 1;
}

#include "finish-parent.h"

enum setup_status real_lock(void *context)
{
    (void)context;
    if (installed_lock)
        return PORT_FAILURE;
    if (journal->lock(journal->context) != PORT_OK)
        return PORT_FAILURE;
    installed_lock = 1;
    return PORT_OK;
}

void real_unlock(void *context)
{
    (void)context;
    errors |= !installed_lock || admission;
    installed_lock = 0;
    journal->unlock(journal->context);
}

int real_calibration_target(struct real_system *r, char *path)
{
    (void)r;
    lstrcpyA(path, client_image);
    return 1;
}

void real_calibration_read_port(struct real_system *r, struct setup_ports *ports,
                                struct setup_apply_port *apply)
{
    *ports = *journal->targets;
    *apply = *journal;
    apply->context = r;
    apply->targets = ports;
}

int real_calibration_image(struct real_system *r, const struct setup_generation *g, char *path)
{
    return g->identity == identity && real_calibration_target(r, path);
}

int real_calibration_public_image(struct real_system *r, char *path)
{
    (void)r;
    return !lstrcmpA(path, client_image);
}

int real_calibration_publish(struct real_system *r, unsigned long owner, int allowed)
{
    (void)r;
    errors |= !installed_lock || !admission || owner != identity;
    published = allowed ? 2 : 1;
    return 1;
}

void real_setup_migrate(struct real_calrecord *record)
{
    (void)record;
    errors = 1;
}

int setup_ui_calibration(void)
{
    errors |= !installed_lock || !admission;
    ++offered;
    return 1;
}

void setup_ui_calibration_result(const char *message)
{
    (void)message;
    errors |= installed_lock || admission;
}

static int native32(void)
{
    return 0;
}

static void release_admission(void *mutex)
{
    errors |= !admission || mutex != (HANDLE)9;
    admission = 0;
}

static int version(int *win9x, unsigned *major)
{
    *win9x = 0;
    *major = witness_protected ? 5 : 4;
    return 1;
}

static unsigned product_options_missing(const char *path, rdch_u32 access, void **key)
{
    (void)path;
    (void)access;
    (void)key;
    return RDCH_WIN_NOT_FOUND;
}

const struct rdch_winapi rdch_winapi_real = {
    NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL,
    version, native32, product_options_missing, NULL, NULL, NULL, NULL, NULL,
    NULL, NULL, NULL, release_admission, NULL
};

int rdch_win_setup_mutex(const char *name, int nt, void **out)
{
    (void)name;
    if (!nt || admission)
        return 0;
    admission = 1;
    *out = (HANDLE)9;
    return 1;
}

static enum rdch_receipt_read read_receipt(void *ctx, unsigned slot, rdch_u8 *bytes,
                                           unsigned *size)
{
    (void)ctx;
    errors |= !admission;
    *size = receipt_length[slot];
    CopyMemory(bytes, receipts[slot], *size);
    return *size ? RDCH_RECEIPT_PRESENT : RDCH_RECEIPT_MISSING;
}

static int write_receipt(void *ctx, unsigned slot, const rdch_u8 *bytes, unsigned size)
{
    (void)ctx;
    errors |= !admission;
    ++claims;
    CopyMemory(receipts[slot], bytes, size);
    receipt_length[slot] = size;
    return 1;
}

static int flush_receipt(void *ctx, unsigned slot)
{
    (void)ctx;
    (void)slot;
    return admission;
}

static int delete_receipt(void *ctx, unsigned slot)
{
    (void)ctx;
    errors |= !admission;
    receipt_length[slot] = 0;
    return 1;
}

const struct rdch_receipt_io real_calibration_receipts = {
    read_receipt, write_receipt, flush_receipt, delete_receipt
};

struct setup_command {
    struct real_calrecord record;
    struct real_system system;
    struct cal_args args;
    char image[SETUP_ROOT];
};

static DWORD WINAPI fake_module_name(HMODULE module, LPSTR path, DWORD size)
{
    (void)module;
    if (size < sizeof(client_image))
        return 0;
    lstrcpyA(path, client_image);
    return sizeof(client_image) - 1;
}

#define GetModuleFileNameA fake_module_name
#include "finish-load.h"
#undef GetModuleFileNameA

static int client_admit(void *context)
{
    struct setup_command *c = context;
    return real_calrecord_admit(&c->record);
}

static void client_leave(void *context)
{
    struct setup_command *c = context;
    real_calrecord_leave(&c->record);
}

static enum cal_exit client_observe(void *context)
{
    (void)context;
    return CAL_DONE;
}

static enum cal_exit client_run(void *context)
{
    (void)context;
    errors |= !admission;
    ++runs;
    return CAL_DONE;
}

unsigned long real_calibration_child(struct real_system *r, const struct setup_generation *g,
                                     unsigned long attempt, int *started)
{
    static const struct cal_setup_client_ops ops = {
        client_admit, client_leave, setup_command_load, client_observe, client_run,
        &real_calibration_receipts, NULL
    };
    static struct setup_command child;
    struct cal_finish step;
    rdch_u32 boot;
    DWORD live = witness_data;

    errors |= g->identity != identity || !installed_lock;
    if (!attempt)
        return CAL_DONE;
    errors |= admission;
    *started = 1;
    child.system = *r;
    child.args.handoff = CAL_SETUP_RUN;
    if (!real_calrecord_open(&child.record, &child.system, &child_work) ||
        !setup_command_load(&child, &step, &boot) || boot != live ||
        boot == 0x12345678UL) {
        errors = 1;
        return CAL_FAIL;
    }

    /* Run reopens the record under admission after the preliminary Load. */
    witness_data ^= 0x80000000UL;
    errors |= cal_setup_client(&ops, &child, r, 1, attempt) != CAL_UNAVAILABLE_EXIT;
    witness_has_value = 0;
    errors |= cal_setup_client(&ops, &child, r, 1, attempt) != CAL_UNAVAILABLE_EXIT;
    errors |= claims != 0 || runs != 0;
    witness_has_value = 1;
    witness_data = live;
    return cal_setup_client(&ops, &child, r, 1, attempt);
}

int calibration_finish_fixture(const struct setup_apply_port *apply,
                               struct setup_workspace *work, int modern)
{
    struct real_system r;
    const struct setup_progress *progress;
    unsigned long old_generation = work->progress[work->active].calibration.generation;

    real_zero(&r, sizeof(r));
    r.os_major = modern ? 5 : 4;
    r.os = modern ? OS_OTHER : OS_NT40;
    r.family = modern ? SETUP_NT_X86 : SETUP_NT34;
    r.arch = ARCH_X86;
    lstrcpyA(r.system_root, work->facts.root);
    identity = work->inventory.identity;
    control = work->inventory.control_set;
    journal = apply;
    witness_fixture = 1;
    witness_exists = witness_has_value = 0;
    witness_protected = modern != 0;
    witness_blocked = modern == 1;
    errors = offered = claims = runs = published = 0;
    if (real_setup_finish(&r, work, SETUP_INSTALL, 1))
        return 0;
    progress = &work->progress[work->active];
    if (modern == 1)
        return !errors && !offered && !claims && !runs && published == 2 &&
               progress->calibration.generation > old_generation &&
               progress->calibration.scope == CMP_SERIAL &&
               progress->calibration.ordinary_first_use;
    /* The HIDI Run consumes its permit. The following serial offer is a
     * separate attempt, so check the HIDI counters before advancing it. */
    return !errors && offered == 1 && claims == 2 && runs == 1 &&
           published == (modern ? 2U : 0U) &&
           progress->calibration.stage == CAL_FINISH_COMPLETE &&
           progress->calibration.outcome == CAL_DONE;
}
