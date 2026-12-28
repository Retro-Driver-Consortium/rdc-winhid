/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "calstat.h"

int cal_status_decode(struct cal_status *status, const rdch_u8 *bytes, unsigned size)
{
    struct rdch_st_reply reply;
    unsigned i;

    status->count = status->unknown = 0;
    if (!rdch_st_decode(&reply, bytes, size))
        return 0;
    for (i = 0; i < reply.count; ++i)
        status->rows[i] = reply.rows[i];
    for (i = 0; i < reply.unknown; ++i) {
        status->unknown_id[i] = reply.unknown_id[i];
        status->unknown_kind[i] = reply.unknown_kind[i];
    }
    status->count = reply.count;
    status->unknown = reply.unknown;
    status->flags = reply.flags;
    return 1;
}

int cal_status_read(struct cal_status *status, enum cal_source source, HANDLE *handle)
{
    struct cal_link link;
    rdch_u8 version[12], bytes[RDCH_ST_MAX_BLOCK];
    unsigned got;

    rdch_u32 caps;

    cal_device_link(&link, source, handle);
    /* Serial Status is a single transaction for read-only clients. Its
       version and capture ABI are carried in the Status header. */
    caps = RDCHCAP_VALID | RDCHCAP_STATUS | RDCHCAP_CALIB | RDCHCAP_STREAM_CHECK;
    if (source != CAL_SERIAL) {
        if (link.call(link.ctx, RDCHCTL_GET_VERSION, NULL, 0, version, sizeof version, &got) != CAL_OK ||
            (got != 8 && got != sizeof version)) return 0;
        caps = rdch_get32(version + 4);
    }
    if ((caps & (RDCHCAP_VALID | RDCHCAP_STATUS)) != (RDCHCAP_VALID | RDCHCAP_STATUS) ||
        link.call(link.ctx, RDCHCTL_STATUS, NULL, 0, bytes, sizeof bytes, &got) != CAL_OK ||
        !cal_status_decode(status, bytes, got)) return 0;
    if (!(status->flags & RDCH_ST_F_CAPTURE_ABI) || !(caps & RDCHCAP_CALIB) ||
        (source == CAL_SERIAL && !(caps & RDCHCAP_STREAM_CHECK))) {
        unsigned i;
        for (i = 0; i < status->count; ++i)
            status->rows[i].caps &= ~(RDCH_ST_CAP_CAPTURE | RDCH_ST_CAP_SAVE | RDCH_ST_CAP_RESET);
    }
    return 1;
}

int cal_offered(const struct rdch_st_row *r)
{
    return (r->kind == RDCH_ST_KIND_SCREEN || r->kind == RDCH_ST_KIND_PEN) &&
           (r->state & RDCH_ST_S_PRESENT) && !(r->state & RDCH_ST_S_NATIVE) &&
           (r->caps & RDCH_ST_CAP_CAPTURE);
}

int cal_needed(const struct rdch_st_row *r, const struct rdch_cal_record *fit,
               unsigned rotation)
{
    return (r->state & RDCH_ST_S_PRESENT) &&
           ((r->fit_required && !r->cal_valid) ||
            (cal_offered(r) && fit && rdch_cal_rotation_mismatch(fit, rotation)));
}
