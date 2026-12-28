/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef CF_REPORTSTORE_H
#define CF_REPORTSTORE_H
#define RDCH_SEAL_BYTES 76
#define RDCH_CAL_BYTES 64
#define RDCH_INI_ID_MAX 192
int cf_store_classify(unsigned char *, const unsigned char *, unsigned long, int);
enum cf_seal_health {
    CF_SEAL_BAD_FRAME, CF_SEAL_BAD_CRC, CF_SEAL_BAD_RECORD, CF_SEAL_VALID
};
#endif
