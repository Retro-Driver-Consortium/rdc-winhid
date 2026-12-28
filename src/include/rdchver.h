/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The product version of RDC WinHID: the only copy. Every program title,
 * Setup and version resource takes it from here, so a new version is an edit
 * of the one line below; scripts/check_names.py rejects a second copy.
 *
 * Plain macros for 16-bit and 32-bit C and for resource scripts:
 *   RDCH_PRODUCT_VERSION        string literals that C joins to a title before
 *                               them; a CAPTION line in a resource script does
 *                               not join them
 *   RDCH_PRODUCT_VERSION_PARTS  the four numbers, for FILEVERSION and
 *                               PRODUCTVERSION */
#ifndef RDCHVER_H
#define RDCHVER_H

#define RDCH_PRODUCT_VERSION_AS(form) form(0, 0, 1, 0)

#define RDCH_VERSION_TEXT(a, b, c, d) #a "." #b "." #c "." #d
#define RDCH_VERSION_PARTS(a, b, c, d) a, b, c, d
#define RDCH_PRODUCT_VERSION RDCH_PRODUCT_VERSION_AS(RDCH_VERSION_TEXT)
#define RDCH_PRODUCT_VERSION_PARTS RDCH_PRODUCT_VERSION_AS(RDCH_VERSION_PARTS)

#endif
