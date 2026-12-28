/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../core/store/inifmt.h"
enum {
    STORE_SEAL_BYTES = RDCH_SEAL_BYTES,
    STORE_CAL_BYTES = RDCH_CAL_BYTES,
    STORE_ID_MAX = RDCH_INI_ID_MAX
};
#undef RDCH_SEAL_BYTES
#undef RDCH_CAL_BYTES
#undef RDCH_INI_ID_MAX
#include "reportstore.h"

typedef char check_store_sizes[STORE_SEAL_BYTES == RDCH_SEAL_BYTES &&
    STORE_CAL_BYTES == RDCH_CAL_BYTES && STORE_ID_MAX == RDCH_INI_ID_MAX ? 1 : -1];
typedef char check_store_outcomes[(int)CF_SEAL_BAD_FRAME == (int)RDCH_SEAL_BAD_FRAME &&
    (int)CF_SEAL_BAD_CRC == (int)RDCH_SEAL_BAD_CRC &&
    (int)CF_SEAL_BAD_RECORD == (int)RDCH_SEAL_BAD_RECORD &&
    (int)CF_SEAL_VALID == (int)RDCH_SEAL_VALID ? 1 : -1];

/* The store and diagnostic headers select their 32-bit types independently. */
int cf_store_classify(unsigned char *out, const unsigned char *bytes, unsigned long size, int legacy)
{
    return rdch_seal_classify(out, bytes, size, legacy);
}
