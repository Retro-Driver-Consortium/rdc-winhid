# SPDX-License-Identifier: GPL-2.0-or-later
"""Planted faults of portinf_select.c; each must fail its selector test."""
MUTATIONS = (
    # Walk: a failed enumeration read as the documented end.
    ("portinf_select.c",
     "status = GetLastError() == ERROR_NO_MORE_ITEMS ? PORT_OK : PORT_CONFLICT;",
     "status = PORT_OK;", "s5_select_handles"),
    # Identity: presence ignored when matching a saved instance.
    ("portinf_select.c",
     "if (!a->id[0] || !same(a->id, b->id) || a->presence != b->presence ||",
     "if (!a->id[0] || !same(a->id, b->id) ||", "s5_instance_restore"),
    # Identity: the parent chain ignored when matching.
    ("portinf_select.c",
     "        !same_chain(a->parents, b->parents))\n        return 0;",
     "        0)\n        return 0;", "s5_instance_restore"),
    # Binding: a missing ProviderName accepted.
    ("portinf_select.c",
     'status = read_key_text(a, key, "ProviderName", b->provider, sizeof(b->provider), 1);',
     'status = read_key_text(a, key, "ProviderName", b->provider, sizeof(b->provider), 0);',
     "s5_binding_snapshot"),
    # Binding: a service without a driver key read as unbound.
    ("portinf_select.c",
     "if (GetLastError() == ERROR_KEY_DOES_NOT_EXIST && !b->service[0])",
     "if (GetLastError() == ERROR_KEY_DOES_NOT_EXIST)", "s5_binding_snapshot"),
    # Filters: the list structure not checked.
    ("portinf_select.c",
     "    if (status == PORT_OK && !multi_valid((const char *)out, *length))\n"
     "        return PORT_CONFLICT;\n    if (status == PORT_NO_CHANGE)\n",
     "    if (status == PORT_NO_CHANGE)\n", "s5_binding_snapshot"),
    # Selection: a second match not ambiguous.
    ("portinf_select.c",
     "    if (++p->count > 1)\n        return PORT_CONFLICT;\n    copy_bytes(p->found,",
     "    if (p->count)\n        return PORT_OK;\n    p->count = 1;\n    copy_bytes(p->found,",
     "s5_selectors_smb"),
    # Selection: a ghost candidate selected.
    ("portinf_select.c",
     "    if (p->candidate.presence != INF_PRESENT || !role_match(p, &p->candidate))",
     "    if (!role_match(p, &p->candidate))", "s5_selectors_smb"),
    # Children: the parent role's selection not required.
    ("portinf_select.c",
     "((unsigned)pkg->parent >= X86_ROLE_COUNT || !(st->selected & (1u << pkg->parent)) ||",
     "((unsigned)pkg->parent >= X86_ROLE_COUNT ||", "s5_selectors_smb"),
    # I2C: the child accepted under any parent.
    ("portinf_select.c",
     "               i->parents[0] && same(i->parents, p->parent->id);",
     "               i->parents[0];", "s5_selectors_hidi"),
    # I2C: the passed parent not re-read.
    ("portinf_select.c",
     "        if (x86_identity(st, parent->id, &fresh) != PORT_OK || fresh.presence != INF_PRESENT ||\n"
     "            !x86_identity_match(parent, &fresh))",
     "        if (x86_identity(st, parent->id, &fresh) != PORT_OK)", "s5_selectors_hidi"),
    # Pads: Windows 2000 reads the decorated section too.
    ("portinf_select.c", "    if (os >= 0x501) {\n", "    if (os >= 0x500) {\n", "s5_selectors_pad"),
    # Pads: the role's system range not applied.
    ("portinf_select.c",
     "role != X86_UAPPLE) ||\n        !role_applies(st, role) || !load(st, &a))",
     "role != X86_UAPPLE) ||\n        !load(st, &a))", "s5_selectors_pad"),
    # Pads: the limit not enforced.
    ("portinf_select.c",
     "    if (status != PORT_OK || p->count == p->limit)\n        return PORT_CONFLICT;",
     "    if (status != PORT_OK)\n        return PORT_CONFLICT;", "s5_selectors_pad"),
    # Pads: incomparable decorations take the first.
    ("portinf_select.c", "    if (best == count ||", "    if (best == count)\n        best = 0;\n    if (", "s5_selectors_pad"),
    # Pads: an unreadable models field read as the end of the line.
    ("portinf_select.c",
     "    return GetLastError() == ERROR_INVALID_PARAMETER ? PORT_NO_CHANGE : PORT_CONFLICT;",
     "    return PORT_NO_CHANGE;", "s5_selectors_pad"),
    # Unreadable: a truncated property read as absent.
    ("portinf_select.c",
     "return GetLastError() == ERROR_INVALID_DATA ? PORT_NO_CHANGE : PORT_CONFLICT;",
     "return PORT_NO_CHANGE;", "s5_select_unreadable"),
    # Unreadable: a filter value that cannot be given read as absent, and an
    # empty one read as damaged.
    ("portinf_select.c", "return filter_damaged(a, h, d, property) ? PORT_CONFLICT : PORT_OK;",
     "return PORT_OK;", "s5_select_unreadable"),
    ("portinf_select.c", "(type != REG_MULTI_SZ || length > 2);", "1;", "s5_select_unreadable"),
    # Unreadable: a chain that misses the root accepted.
    ("portinf_select.c", "    return same(last, ROOT_DEVNODE) ? PORT_OK : PORT_CONFLICT;",
     "    return PORT_OK;", "s5_select_unreadable"),
    # Handles: the driver key left open.
    ("portinf_select.c",
     "            status = driver_values(&a, key, b);\n            a.close_key(key);",
     "            status = driver_values(&a, key, b);", "s5_select_handles"),
    # Handles: the package INF left open on a failure.
    ("portinf_select.c",
     "        status = walk(&a, 0, pad_visit, &p);\n    }\n",
     "        status = walk(&a, 0, pad_visit, &p);\n    }\n    if (status != PORT_OK)\n"
     "        return PORT_CONFLICT;\n", "s5_select_handles"),
    # A server's models section is taken for a workstation.
    ("portinf_select.c", " && (parts < 3 || part[2] == 1);", ";", "s5_selectors_pad"),
    # Identity: a list of parents past the length of one ID is no match.
    ("portinf_select.c", "if (i >= X86_CHAIN || j >= X86_CHAIN)", "if (i >= SETUP_ROOT || j >= SETUP_ROOT)",
     "s5_select_unreadable"),
    # Identity: only the first parents are compared.
    ("portinf_select.c", "if (i >= X86_CHAIN || j >= X86_CHAIN)\n            return 0;",
     "if (i >= SETUP_ROOT || j >= SETUP_ROOT)\n            return 1;", "s5_select_unreadable"),
)
