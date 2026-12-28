/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "calrecord.h"
#include "setupui.h"

static rdch_u32 query(void *context)
{
    struct real_calrecord *c = context;
    return real_calibration_child(c->system, &c->work->inventory, 0, NULL);
}

static int launch(void *context, rdch_u32 attempt)
{
    struct real_calrecord *c = context;
    int started;
    real_calibration_child(c->system, &c->work->inventory, attempt, &started);
    return started;
}

static int offer(void *context)
{
    (void)context;
    return setup_ui_calibration();
}

int real_setup_calibration_reserve(struct setup_calibration *reservation, unsigned long generation)
{
    struct cal_finish step = {0};
    if (!cal_setup_reserve(&step, generation))
        return 0;
    reservation->generation = step.generation;
    reservation->stage = step.stage;
    return 1;
}

enum setup_status real_setup_calibration_lock(struct real_system *r, int enter)
{
    static const struct setup_object object = {
        OBJ_VALUE, "Software\\RDC\\WinHid", "InstallationIdentity"
    };
    struct setup_snapshot identity;
    enum setup_status status;
    char name[35];

    if (!enter) {
        if (r->calibration_mutex) {
            rdch_winapi_real.release(r->calibration_mutex);
            CloseHandle(r->calibration_mutex);
            r->calibration_mutex = NULL;
        }
        return PORT_OK;
    }
    if (r->request && r->request->mode == SETUP_PREVIEW)
        return PORT_OK;
    status = real_registry_read(r, &object, &identity);
    if (status == PORT_NO_CHANGE || (status == PORT_OK && identity.presence == STATE_ABSENT))
        return PORT_OK;
    if (status != PORT_OK || identity.presence != STATE_PRESENT ||
        identity.type != SETUP_DWORD || identity.length != 4 ||
        !rdch_win_setup_name(&rdch_winapi_real, rdch_get32(identity.bytes), name))
        return PORT_FAILURE;
    return rdch_win_setup_mutex(name, 1, &r->calibration_mutex) ? PORT_OK : PORT_CONFLICT;
}

enum setup_status real_setup_calibration_store_lock(int enter)
{
    static struct rdch_reg_gate gate;
    struct rdch_reg_os os;

    if (!enter) {
        rdch_reg_release(&gate);
        return PORT_OK;
    }
    if (gate.owned)
        return PORT_OK;
    if (!rdch_winreg_os(&rdch_winapi_real, &os) ||
        rdch_reg_acquire(&gate, &rdch_winreg_ops, (void *)&rdch_winapi_real, &os) != RDCH_REG_CURRENT)
        return PORT_CONFLICT;
    return PORT_OK;
}

int real_setup_invalidate_calibration(void *context)
{
    struct real_system *r = context;
    return r->os_major < 5 || real_calibration_publish(r, 0, 0);
}

void real_setup_migrate(struct real_calrecord *);

static void show_outcome(enum cal_exit outcome)
{
    const char *message;

    switch (outcome) {
    case CAL_DONE: message = "Calibration complete."; break;
    case CAL_SKIP: message = "Calibration skipped."; break;
    case CAL_CANCEL: message = "Calibration cancelled."; break;
    case CAL_FAIL:
        message = "Calibration could not be completed. Use Calibrate in Settings.";
        break;
    case CAL_RESTART: message = "Open Settings to check the saved calibration."; break;
    case CAL_QUERY_APPLY_OR_RECOVER:
        message = "Open Settings to apply saved calibration or repair the calibration store.";
        break;
    default: return;
    }
    setup_ui_calibration_result(message);
}

int real_setup_finish(struct real_system *r, struct setup_workspace *work, enum setup_operation operation, int interactive)
{
    static const struct cal_setup_ops ops = {
        real_calrecord_admit, real_calrecord_leave, real_calrecord_load,
        real_calrecord_checkpoint, query, offer, launch, &real_calibration_receipts
    };
    struct cal_setup_result result = { CAL_UNAVAILABLE_EXIT, 0, 0, 0 };
    struct real_calrecord record;
    struct cal_finish step;
    rdch_u32 boot;
    char image[SETUP_ROOT];
    enum cal_exit notifications[SETUP_CALIBRATION_LIMIT];
    unsigned notices = 0, i;
    int advanced, restart = 0;
    enum setup_status lock = real_lock(r);

    if (lock == PORT_PENDING)
        real_unlock(r);
    if (lock != PORT_OK)
        return 0;
    if (real_calrecord_open(&record, r, work)) {
        if (real_calrecord_load(&record, &step, &boot)) {
            if (operation == SETUP_UPGRADE)
                real_setup_migrate(&record);
            if (step.generation && (!interactive || real_calrecord_console())) {
                do {
                    if (interactive && step.generation)
                        real_calrecord_boot(&record, 1);
                    result = cal_setup_continue(&ops, &record, r, interactive);
                    restart = result.confirmed && result.restart;
                    if (interactive && result.confirmed && result.notify && !restart)
                        notifications[notices++] = result.outcome;
                    if (!result.confirmed || restart || notices == SETUP_CALIBRATION_LIMIT ||
                        !real_calrecord_admit(&record))
                        break;
                    advanced = setup_calibration_advance(&record.apply, work, &record.stamp);
                    real_calrecord_leave(&record);
                    if (!advanced)
                        break;
                    result.confirmed = 0;
                } while (real_calrecord_load(&record, &step, &boot));
            }
            if (r->os_major >= 5 && real_calrecord_admit(&record)) {
                if (real_calrecord_load(&record, &step, &boot))
                    real_calibration_publish(r, record.identity,
                        setup_calibration_first_use(work) &&
                        real_calibration_image(r, &work->inventory, image) &&
                        real_calibration_public_image(r, image));
                real_calrecord_leave(&record);
            }
        }
    }
    real_unlock(r);
    for (i = 0; i < notices; ++i)
        show_outcome(notifications[i]);
    return restart;
}
