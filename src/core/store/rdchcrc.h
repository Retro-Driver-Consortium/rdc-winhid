/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCHCRC_H
#define RDCHCRC_H

#include "rdchword.h"

/* Start with zero, then pass the returned CRC to continue. */
rdch_u32 rdch_crc32(rdch_u32 crc, const void *data, rdch_u32 len);

#endif
