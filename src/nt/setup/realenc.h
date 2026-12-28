/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_REALENC_H
#define RDC_REALENC_H
#include "setupcore.h"

struct real_service_data {
    unsigned start, type, error;
    const char *display, *group, *image, *dependencies;
};

static unsigned real_text_length(const char *text, unsigned capacity)
{
    unsigned n = 0;
    while (n < capacity && text[n])
        ++n;
    return n;
}

static void real_snapshot_clear(struct setup_snapshot *snapshot)
{
    static const struct setup_snapshot empty = { STATE_UNKNOWN, 0, 0, { 0 } };
    *snapshot = empty;
}

static void real_encode_dword(struct setup_snapshot *snapshot, unsigned long value)
{
    unsigned i;
    real_snapshot_clear(snapshot);
    snapshot->presence = STATE_PRESENT;
    snapshot->type = SETUP_DWORD;
    snapshot->length = 4;
    for (i = 0; i < 4; ++i)
        snapshot->bytes[i] = (unsigned char)(value >> (i * 8));
}

static int real_encode_field(struct setup_snapshot *snapshot, const char *field)
{
    unsigned space = SETUP_DATA - snapshot->length;
    unsigned n = real_text_length(field, space);
    unsigned i;
    if (n == space)
        return 0;
    for (i = 0; i <= n; ++i)
        snapshot->bytes[snapshot->length++] = (unsigned char)field[i];
    return 1;
}

static int real_encode_service(struct setup_snapshot *snapshot,
                               const struct real_service_data *data)
{
    const char *dependency = data->dependencies;
    real_snapshot_clear(snapshot);
    if (data->start > 4 || data->type > 255 || data->error > 3)
        return 0;
    snapshot->length = 3;
    snapshot->bytes[0] = (unsigned char)data->start;
    snapshot->bytes[1] = (unsigned char)data->type;
    snapshot->bytes[2] = (unsigned char)data->error;
    if (!real_encode_field(snapshot, data->display) ||
        !real_encode_field(snapshot, data->group) ||
        !real_encode_field(snapshot, data->image))
        return 0;
    if (dependency && *dependency) {
        while (*dependency) {
            unsigned offset = snapshot->length;
            if (!real_encode_field(snapshot, dependency))
                return 0;
            dependency += snapshot->length - offset;
        }
    } else if (!real_encode_field(snapshot, "")) {
        return 0;
    }
    if (!real_encode_field(snapshot, ""))
        return 0;
    snapshot->presence = STATE_PRESENT;
    snapshot->type = SETUP_SERVICE_DATA;
    return 1;
}

static const char *real_decode_field(const struct setup_snapshot *snapshot,
                                     unsigned *offset)
{
    const char *field = (const char *)snapshot->bytes + *offset;
    unsigned room = snapshot->length - *offset;
    unsigned n = real_text_length(field, room);
    if (n == room)
        return 0;
    *offset += n + 1;
    return field;
}

static int real_decode_service(const struct setup_snapshot *snapshot,
                               struct real_service_data *data)
{
    unsigned offset = 3;
    const char *field;
    if (snapshot->presence != STATE_PRESENT ||
        snapshot->type != SETUP_SERVICE_DATA ||
        snapshot->length < 8 || snapshot->length > SETUP_DATA)
        return 0;
    data->start = snapshot->bytes[0];
    data->type = snapshot->bytes[1];
    data->error = snapshot->bytes[2];
    data->display = real_decode_field(snapshot, &offset);
    data->group = real_decode_field(snapshot, &offset);
    data->image = real_decode_field(snapshot, &offset);
    if (!data->display || !data->group || !data->image ||
        data->start > 4 || data->error > 3)
        return 0;
    data->dependencies = (const char *)snapshot->bytes + offset;
    if (snapshot->length - offset < 2)
        return 0;
    field = real_decode_field(snapshot, &offset);
    while (field && *field)
        field = real_decode_field(snapshot, &offset);
    if (field == data->dependencies)
        field = real_decode_field(snapshot, &offset);
    return field && !*field && offset == snapshot->length;
}
#endif
