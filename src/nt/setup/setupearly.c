/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Windows NT 3.1 to 4.0: the facts, the plan and the result as the codes of
 * the Setup window. Nothing here reads or changes the system. */
#include <windows.h>
#include "setupui.h"
#include "setupreal.h"

#define DEVICES_ALL ((unsigned)(CMP_PS2 | CMP_SMB | CMP_HIDI | CMP_SERIAL) | SETUP_HOSTED_COMPONENTS)

static void clear(void *data, unsigned size)
{
    BYTE *b = data;
    while (size--)
        *b++ = 0;
}

/* Why the USB rows are locked. */
static int hosted_code(const struct setup_system *f)
{
    if (setup_hosted_reason(f) == REASON_NONE)
        return WR_NONE;
    return !f->host_present ? WR_NEEDS_WINWDM : !f->host_class ? WR_WINWDM_OLD : WR_WINWDM_HOST;
}

static int blocked_code(const struct setup_system *f, unsigned component, enum setup_reason reason)
{
    switch (reason) {
    case REASON_LOADED:
    case REASON_PENDING: return WR_ELAN_RESTART;    /* "Windows must be restarted for it." */
    case REASON_PLATFORM_BUS: return WR_I2C_DRIVER;
    case REASON_CLASS: return component == CMP_PS2 ? WR_NOT_STOCK : WR_MAKER;
    case REASON_OWNER:
    case REASON_PLATFORM_PORT:
    case REASON_STAND_DOWN: return WR_MAKER;
    case REASON_HOSTED:
    case REASON_HOST_ORDER: return hosted_code(f);
    default: break;
    }
    if (component == CMP_PS2)
        return WR_NOT_STOCK;
    if (component == CMP_SMB && !f->smbus_asked)
        return WR_SMBUS_LATER;
    return component & SETUP_HOSTED_COMPONENTS ? hosted_code(f) : WR_NONE;
}

/* The parts a plan touches; a step that only notes a further owner changes
 * nothing. */
static unsigned touched(const struct setup_plan *p)
{
    unsigned i, all = 0;
    for (i = 0; i < p->count; ++i)
        if (p->steps[i].action != STEP_INVENTORY)
            all |= p->steps[i].component;
    return all;
}

/* The I2C devices stop with this plan: the platform's driver goes, and ours
 * begins only at the restart. */
static int i2c_stops(const struct setup_plan *p)
{
    unsigned i;
    for (i = 0; i < p->count; ++i) {
        const struct setup_step *s = &p->steps[i];
        if (s->action == STEP_WRITE && s->ownership && s->component == CMP_HIDI &&
            s->object.kind == OBJ_START && !lstrcmpiA(s->object.name, "plathidi") &&
            s->intended.presence == STATE_PRESENT && s->intended.type == SETUP_DWORD &&
            s->intended.length == 4 && s->intended.bytes[0] == 4 &&
            !s->intended.bytes[1] && !s->intended.bytes[2] && !s->intended.bytes[3])
            return 1;
    }
    return 0;
}

static enum setup_reason blocked_reason(const struct setup_plan *p, unsigned component)
{
    unsigned i;
    for (i = 0; i < p->blocked_count; ++i)
        if (p->blocked_targets[i].component & component)
            return p->blocked_targets[i].reason;
    return p->reason;
}

void setup_early_plan(const struct setup_system *f, const struct setup_plan *p, const struct real_system *r,
                      const char *serial, int inverse)
{
    struct wiz_plan *w = &setup_view.plan;
    struct wiz_item *n;
    int remove = p->request.operation == SETUP_UNINSTALL, undo = setup_view.task == WT_UNDO, what;
    unsigned was = p->request.previous & DEVICES_ALL, change = touched(p), wanted, bit, purge = w->purge;

    clear(w, sizeof(*w));
    w->purge = (BYTE)(remove && (purge || p->request.purge));
    setup_ui_copy(w->from, setup_view.state.version, sizeof(w->from));
    setup_ui_copy(w->to, RDCH_PRODUCT_VERSION, sizeof(w->to));
    setup_ui_copy(w->folder, r->install_dir, sizeof(w->folder));
    setup_view.hosted_reason = hosted_code(f);
    /* A driver whose file waits for the restart is asked for, not selected. */
    wanted = remove ? 0 : (p->selected | p->request.selected) & DEVICES_ALL;
    for (bit = 1; bit <= CMP_TOUCHPAD; bit <<= 1) {
        if (!(bit & DEVICES_ALL))
            continue;
        if ((p->blocked & bit) && !undo)
            what = WP_NOT;
        else if (change & bit)
            what = wanted & bit ? was & bit ? WP_AGAIN : WP_INSTALL : WP_REMOVE;
        else if (was & wanted & bit)
            what = WP_STAYS;
        else
            continue;
        if (undo && what != WP_STAYS)
            what = what == WP_INSTALL ? WP_REMOVE : what == WP_REMOVE ? WP_INSTALL : WP_AGAIN;
        n = setup_view_item(w->item, &w->items, &w->omitted, what, WH_DEVICE, setup_view_component(bit));
        if (!n)
            break;
        if (what == WP_NOT)
            n->cause = (BYTE)blocked_code(f, bit, blocked_reason(p, bit));
        if (bit == CMP_SERIAL && serial)
            setup_ui_copy(n->text, serial, sizeof(n->text));
    }
    /* The programs go with the last driver. */
    if (change & CMP_COMMON) {
        what = !wanted ? WP_REMOVE : was ? WP_AGAIN : WP_INSTALL;
        if (undo)
            what = what == WP_INSTALL ? WP_REMOVE : what == WP_REMOVE ? WP_INSTALL : WP_AGAIN;
        setup_view_item(w->item, &w->items, &w->omitted, what, WH_PROGRAMS, 0);
    } else if (was && wanted)
        setup_view_item(w->item, &w->items, &w->omitted, WP_STAYS, WH_PROGRAMS, 0);
    if (!undo && (wanted || was)) {
        n = setup_view_item(w->item, &w->items, &w->omitted, !wanted ? WP_REMOVE : was ? WP_STAYS : WP_INSTALL,
                            WH_FOLDER, 0);
        if (n)
            setup_ui_copy(n->text, r->install_dir, sizeof(n->text));
    }
    w->nothing = (BYTE)(!p->count && !p->blocked_count && p->reason == REASON_NONE && !remove && !undo &&
                        setup_view.task != WT_FINISH);
    if (w->nothing)
        return;
    if (p->restart)
        w->notes |= WN_RESTART;
    if (p->restart && (change & (CMP_PS2 | CMP_SMB | CMP_HIDI)))
        w->notes |= WN_SILENT;
    if (undo) {
        if (inverse)
            w->notes |= WN_ASK_SPARE;
        return;
    }
    if (remove) {
        if (f->host_note)
            w->notes |= WN_HOST_BACK;
        return;
    }
    if (f->host_fix && (p->selected & SETUP_HOSTED_COMPONENTS)) {
        setup_view_item(w->item, &w->items, &w->omitted, WP_INSTALL, WH_HOST, 0);
        w->notes |= WN_HOST_SET;
    }
    if (change & wanted & ~was & CMP_TOUCHPAD)
        w->notes |= WN_LATER_PAD;
    if (change & wanted & ~was & CMP_HOSTED)
        w->notes |= WN_LATER_SCREEN;
    if (i2c_stops(p)) {
        w->notes |= WN_ASK_SPARE;
        if (p->consent & ~(unsigned)CMP_HIDI)
            w->notes |= WN_ASK_MAKER;
    } else if (p->consent)
        w->notes |= WN_ASK_MAKER;
    if (wanted && real_folder_exposed(r))
        w->notes |= WN_SHARED;
}

/* p: the recorded change where one was cut, else the plan of what is asked
 * for now. version: of the installed Setup, empty when it could not be read. */
void setup_early_state(const struct setup_system *f, const struct setup_plan *p, const struct setup_devices *rows,
                       const struct real_system *r, const char *version, enum setup_cut cut)
{
    struct wiz_state *s = &setup_view.state;
    unsigned installed = (cut ? touched(p) : f->recorded_components) & DEVICES_ALL, bit, i;
    int removal = p->request.operation == SETUP_UNINSTALL;

    clear(s, sizeof(*s));
    setup_ui_copy(s->version, version, sizeof(s->version));
    setup_ui_copy(s->package, RDCH_PRODUCT_VERSION, sizeof(s->package));
    setup_ui_copy(s->folder, r->install_dir, sizeof(s->folder));
    for (bit = 1; bit <= CMP_TOUCHPAD; bit <<= 1)
        if (installed & bit)
            setup_view_item(s->item, &s->items, NULL, cut ? 2 : 0, WH_DEVICE, setup_view_component(bit));
    for (i = 0; i < rows->count; ++i) {
        const struct setup_device_row *row = &rows->row[i];
        bit = setup_kind_component[row->kind];
        if (!row->found || (f->recorded_components & bit) ||
            ((bit & SETUP_HOSTED_COMPONENTS) && setup_hosted_reason(f) != REASON_NONE))
            continue;
        ++s->found;
        if (!cut && f->record_present)
            setup_view_item(s->item, &s->items, NULL, 1, WH_DEVICE, setup_view_kind(row->kind));
    }
    s->was = (BYTE)(cut == CUT_UNDO ? WW_CUT_UNDO : cut ? removal ? WW_CUT_REMOVE : WW_CUT_INSTALL :
                    !f->record_present ? WW_NOTHING :
                    version[0] ? lstrcmpA(version, RDCH_PRODUCT_VERSION) ? WW_OLDER : WW_SAME :
                    touched(p) & f->recorded_components ? WW_OLDER : WW_SAME);
    s->task = (BYTE)(cut == CUT_UNDO ? WT_UNDO : cut ? removal ? WT_REMOVE : WT_FINISH :
                     removal ? WT_REMOVE : !f->record_present ? WT_INSTALL :
                     s->was == WW_OLDER ? WT_UPDATE : WT_CHANGE);
}

/* What is left of a change that did not end well, for the last page. */
void setup_early_result(const struct setup_result *r)
{
    struct wiz_result *w = &setup_view.result;
    int remove = setup_view.task == WT_REMOVE;
    unsigned bit, i;

    for (bit = 1; bit <= CMP_TOUCHPAD; bit <<= 1) {
        enum setup_reason reason = r->reason;
        int shell = 0, cause, found = 0, waits = 0, kept = 0;
        struct wiz_item *n;
        if (!(r->unresolved & bit & (DEVICES_ALL | CMP_COMMON)))
            continue;
        for (i = 0; r->targets && i < r->target_count && !found; ++i)
            if ((r->targets[i].component & bit) && r->targets[i].reason != REASON_NONE) {
                /* What the restart brings by itself did not fail. */
                if (r->code == EXIT_RESTART && r->targets[i].status == PORT_PENDING) {
                    waits |= r->targets[i].shell_item ? 2 : 1;
                    continue;
                }
                /* A key with settings in it stays after a removal. */
                if (r->code == EXIT_DONE && remove && r->targets[i].status == PORT_CONFLICT &&
                    r->targets[i].reason == REASON_RECOVERY) {
                    kept = 1;
                    continue;
                }
                reason = r->targets[i].reason;
                shell = r->targets[i].shell_item != NULL;
                found = 1;
            }
        if (kept && !found)
            continue;
        /* The restart itself is a step not done yet, without a reason. */
        if (r->code == EXIT_RESTART && r->target_count && !found) {
            if (!setup_view.rerun)
                continue;
            /* Left for the next run: only items not taken have a cause. */
            shell = !remove && waits == 2;
            reason = REASON_NONE;
        }
        cause = shell || (bit == CMP_COMMON && !r->target_count) ? WC_PROGRAM_MANAGER :
                reason == REASON_NONE && r->code == EXIT_RESTART ? WC_NONE :
                reason == REASON_LOADED || reason == REASON_PENDING ? WC_IN_USE :
                reason == REASON_ACCESS ? WC_ACCESS :
                reason == REASON_OWNER || reason == REASON_STALE || reason == REASON_EVIDENCE ? WC_CHANGED :
                reason == REASON_RECORD ? WC_RECORD :
                reason == REASON_SERIAL ? WC_PORT : reason == REASON_HOST_TOOL ? WC_HOST : WC_FAILED;
        n = setup_view_item(w->item, &w->items, &w->omitted, remove ? WI_LEFT : WI_NOT,
                            bit == CMP_COMMON ? WH_PROGRAMS : WH_DEVICE,
                            bit == CMP_COMMON ? 0 : setup_view_component(bit));
        if (n)
            n->cause = (BYTE)cause;
    }
}

/* What a step of the plan is to the user. */
int setup_early_step(const struct setup_step *s, int remove)
{
    if (s->object.kind == OBJ_SHELL)
        return remove ? WZ_FILES : WZ_PROGRAMS;
    if (s->object.kind == OBJ_FILE)
        return remove ? WZ_FILES : WZ_COPY;
    return remove ? WZ_BACK : s->component == CMP_COMMON ? WZ_PROGRAMS : WZ_DRIVERS;
}
