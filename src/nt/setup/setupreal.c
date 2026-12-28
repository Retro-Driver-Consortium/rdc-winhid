/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <windows.h>
#include "realsys.h"
#include "setupreal.h"

enum setup_status real_legacy_effects(void *ctx, const struct setup_step *step,
                                        int inverse, struct setup_affected *set)
{
    const struct real_system *r = ctx;
    if (step->object.kind == OBJ_START)
        return PORT_OK;
    /* The whole effect is the service entry that SCM reads back. */
    if (step->object.kind == OBJ_SERVICE)
        return r->family == SETUP_NT34 &&
               ((step->component == CMP_PS2 && !lstrcmpiA(step->object.name, "RDCPS2")) ||
                (step->component == CMP_SMB && !lstrcmpiA(step->object.name, "RDCSMB")) ||
                (step->component == CMP_HIDI && (!lstrcmpiA(step->object.name, "RDCHIDI") ||
                                                 !lstrcmpiA(step->object.name, SETUP_BUS_NAME))) ||
                (step->component == CMP_SERIAL && !lstrcmpiA(step->object.name, "RDCTSER"))) ?
               PORT_OK : PORT_CONFLICT;
    if (step->object.kind == OBJ_FILE) {
        if (r->legacy_hidi_exact && step->component == CMP_HIDI && !step->object.value[0] &&
            !lstrcmpiA(step->object.name, SETUP_HIDI_IMAGE) && r->fact_legacy_hidi)
            return r->fact_legacy_hidi(ctx, step, inverse);
        return r->fact_file_effects ? r->fact_file_effects(ctx, step) : PORT_PENDING;
    }
    if (step->object.kind != OBJ_VALUE || !r->fact_registry_value)
        return PORT_CONFLICT;
    return r->fact_registry_value(ctx, step, inverse, set);
}

int real_ports(struct real_system *s, struct setup_ports *ports,
               struct setup_apply_port *apply)
{
    real_zero(ports, sizeof(*ports));
    real_zero(apply, sizeof(*apply));
    if (s->family == SETUP_NT34)
        apply->calibration_scope = CMP_HIDI | CMP_SERIAL | CMP_HOSTED;
    else if (s->family == SETUP_NT_X86 || s->family == SETUP_NT_X64)
        apply->calibration_scope = CMP_HIDI | CMP_SERIAL;
    if (s->family != SETUP_NT34)
        return REASON_UNQUALIFIED;
    /* RDCHIDI is registered through SCM like the other two drivers. The
     * typed registry route serves a takeover from plathidi, which an
     * installation with the platform's old input drivers does not get. */
    s->legacy_hidi_exact = s->family == SETUP_NT34 && s->fact_legacy_hidi;
    ports->context = s;
    apply->context = s;
    apply->targets = ports;
    apply->lock = real_lock;
    apply->unlock = real_unlock;

    real_fill_registry(s, &ports->registry);
    real_fill_host(s);
    if (s->fact_registry_backups)
        real_registry_backups(s, s->fact_registry_backups);
    real_fill_services(s, &ports->services);
    real_fill_files(s, &ports->files);
    real_fill_stores(s, apply);
    real_fill_shell(s, &ports->shell);
    real_fill_trigger(s, apply);
    real_fill_restart(s, &ports->restart);
    real_fill_agent(s, ports);
    if (!s->fact_effects) {
        s->fact_effects = real_legacy_effects;
        s->fact_exact_routes |= (1U << OBJ_VALUE) | (1U << OBJ_START);
        if (s->family == SETUP_NT34)
            s->fact_exact_routes |= 1U << OBJ_SERVICE;
    }
    real_fill_apply_core(s, apply, ports);
    return 0;
}
