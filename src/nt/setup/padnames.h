/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDC_PADNAMES_H
#define RDC_PADNAMES_H

/* The PS/2 IDs of the pads whose SMBus side RDCSMB drives without a
 * setting: IntertouchIds of src/core/smbus/nt/smbtpdec.c, in its order.
 * test/run_s5.py compares the two. */
#define PAD_NAMES \
    "LEN0017", "LEN0018", "LEN0019", "LEN0023", "LEN002A", "LEN002B", "LEN002C", "LEN002D", \
    "LEN002E", "LEN0033", "LEN0034", "LEN0035", "LEN0036", "LEN0037", "LEN0038", "LEN0039", \
    "LEN0041", "LEN0042", "LEN0045", "LEN0047", "LEN2000", "LEN2001", "LEN2002", "LEN2003", \
    "LEN2004", "LEN2005", "LEN2006", "LEN2007", "LEN2008", "LEN2009", "LEN200A", "LEN200B", \
    "DLL0597", "DLL060d", "LEN0048", "LEN0046", "LEN0049", "LEN004a", "LEN005b", "LEN005e", \
    "LEN006c", "LEN007a", "LEN0071", "LEN0072", "LEN0073", "LEN0091", "LEN0092", "LEN0093", \
    "LEN0096", "LEN0097", "LEN0099", "LEN009b", "LEN0402", "LEN040f", "LEN0411", "LEN200f", \
    "LEN2044", "LEN2054", "LEN2055", "LEN2058", "LEN205b", "LEN2068", "SYN1221", "SYN3003", \
    "SYN3015", "SYN3052", "SYN3221", "SYN323d", "SYN3257", "TOS01f6", "TOS0213"

#endif
