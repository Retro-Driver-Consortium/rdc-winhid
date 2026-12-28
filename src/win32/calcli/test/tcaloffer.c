/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A driver's answers, as src/nt/test/tcontrol.c wrote them, through the
 * client's Status read and offer. */
#include <stdio.h>
#include <string.h>
#include "calstat.h"

static unsigned char version[64], status[RDCH_ST_MAX_BLOCK];
static unsigned version_size, status_size;

static int call(void *context, rdch_u32 operation, const rdch_u8 *in, unsigned size,
                rdch_u8 *out, unsigned capacity, unsigned *written)
{
    const unsigned char *answer = operation == RDCHCTL_GET_VERSION ? version : status;
    unsigned length = operation == RDCHCTL_GET_VERSION ? version_size : status_size;

    (void)context;
    (void)in;
    (void)size;
    if (length > capacity) return CAL_SHORT;
    memcpy(out, answer, length);
    *written = length;
    return CAL_OK;
}

void cal_device_link(struct cal_link *link, enum cal_source source, HANDLE *handle)
{
    (void)source;
    link->ctx = handle;
    link->call = call;
}

static int block(FILE *file, unsigned char *into, unsigned capacity, unsigned *size)
{
    return fread(size, sizeof(*size), 1, file) == 1 && *size <= capacity &&
           fread(into, 1, *size, file) == *size;
}

#define UNREAD 0xffffU

static unsigned offers(enum cal_source source)
{
    static struct cal_status answer;
    HANDLE handle = NULL;
    unsigned i, count = 0;

    if (!cal_status_read(&answer, source, &handle)) return UNREAD;
    for (i = 0; i < answer.count; ++i)
        if (cal_offered(&answer.rows[i])) ++count;
    return count;
}

int main(int argc, char **argv)
{
    FILE *file = argc == 2 ? fopen(argv[1], "rb") : NULL;

    if (!file || !block(file, version, sizeof(version), &version_size) ||
        !block(file, status, sizeof(status), &status_size) || status_size < 16) {
        puts("FAIL offer: no driver answers");
        return 1;
    }
    fclose(file);
    if (offers(CAL_I2C) != 1 || offers(CAL_TSER) != 1) {
        puts("FAIL offer: the driver's screen is not offered");
        return 1;
    }
    status[8] &= ~RDCH_ST_F_CAPTURE_ABI;
    if (offers(CAL_I2C) || offers(CAL_TSER)) {
        puts("FAIL offer: offered without the capture ABI");
        return 1;
    }
    puts("calibration offer passed");
    return 0;
}
