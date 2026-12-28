/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The build id SETUP.EXE gives RDCHDI.EXE as the first word of its command
   line. The helper compares it byte for byte with its own RDCH_BUILD, the
   stamp scripts/gen-build-id.py writes into buildid.h, so both must come
   from the same header: build9x.cmd generates it into the object folder
   and puts that folder on the include path. A host build of the Win32
   layer has no generated header and defines S9X_HOST_BUILD instead. */
#ifndef S9XBUILD_H
#define S9XBUILD_H

#ifdef S9X_HOST_BUILD
#define S9X_BUILD_ID "00000000"
#else
#include "buildid.h"
#define S9X_BUILD_ID RDCH_BUILD
#endif

#endif
