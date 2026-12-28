/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCTCTL_H
#define RDCTCTL_H

#include "../core/touch/core/twproto.h"
#include "rdchctl.h"

#define RDCTCTL_TYPE     0x8D42UL
#define RDCTCTL_VERSION  1
#define RDCTCTL_SLOTS    8

/* CTL_CODE with METHOD_BUFFERED. Access 0 is ANY, 2 is WRITE. */
#define RDCTCTL_CODE(function, access) \
    ((RDCTCTL_TYPE << 16) | ((access) << 14) | ((function) << 2))
/* The function codes are rdchctl.h's (record 0007, section 8.4), shared
 * with RDCHID.VXD's serial touch module. */
#define IOCTL_RDCTCTL_INFO     RDCHCTL_TOUCH_810
#define IOCTL_RDCTCTL_COMMAND  RDCHCTL_TOUCH_811
#define IOCTL_RDCTCTL_CONTACTS RDCHCTL_TOUCH_812
#define IOCTL_RDCTCTL_GETCFG   RDCHCTL_TOUCH_813

struct rdctctl_header {
    tw_u32 size, version, index, result;
};

#endif
