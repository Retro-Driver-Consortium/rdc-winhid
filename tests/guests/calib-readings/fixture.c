/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include "calib.h"
#include "rdchbind.h"

int main(void)
{
    static const rdch_u16 serial[] = {'T', 'W', '0', '0', '0', '1'};
    static const struct rdch_cal_point source[] = {
        {0, 0}, {65535U, 0}, {0, 65535U}, {65535U, 65535U}
    };
    static const struct rdch_cal_point target[] = {
        {65535U, 0}, {0, 0}, {65535U, 65535U}, {0, 65535U}
    };
    struct rdch_cal_record fit = {0}, decoded;
    struct rdch_cal_point point;
    char id[RDCH_INI_ID_MAX + 1];
    rdch_u8 seal[RDCH_SEAL_BYTES];
    unsigned i, retry;

    fit.rotation = RDCH_CAL_UNBOUND;
    fit.revision = 7;
    if (!rdch_bind_usb(id, sizeof id, 0x1209, 5, 0, serial, sizeof serial / sizeof serial[0]) ||
        rdch_cal_fit_affine(&fit, source, target, 0, 0, &retry) != RDCH_CAL_FIT_OK ||
        !rdch_cal_encode(seal, sizeof seal, &fit) ||
        rdch_cal_decode(&decoded, seal, sizeof seal, 0) != RDCH_SEAL_VALID ||
        !rdch_cal_apply(&decoded, source[0], &point) || point.x != 65535U || point.y != 0 ||
        !rdch_cal_apply(&decoded, source[3], &point) || point.x != 0 || point.y != 65535U)
        return 1;
    puts(id);
    for (i = 0; i < sizeof seal; ++i)
        printf("%02x", (unsigned)seal[i]);
    puts("");
    return 0;
}
