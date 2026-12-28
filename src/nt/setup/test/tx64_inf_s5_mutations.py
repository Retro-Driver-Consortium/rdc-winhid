# SPDX-License-Identifier: GPL-2.0-or-later
"""Planted faults of the x64 rows of the INF port, for run_s5.py."""

N = "portinf_api.c"
S = "portinf_select.c"
T = "portinf_trust.c"
MUTATIONS = (
    (N, "return r->family == SETUP_NT_X64 && r->arch == ARCH_AMD64 &&", "return r->family == SETUP_NT_X64 &&",
     "x64_inf_family"),
    (N, "(r->os_major > 5 || (r->os_major == 5 && r->os_minor >= 2));", "r->os_major >= 5;", "x64_inf_family"),
    (N, "        return r->arch == ARCH_X86;", "        return 1;", "x64_inf_family"),
    (S, "    return !other && out->version <= os &&", "    return out->version <= os &&", "x64_inf_models"),
    (S, "return !amd64 && put_text(out, size, base) ?", "return put_text(out, size, base) ?", "x64_inf_models"),
    (S, "            if (!amd64)\n                return 0;\n", "", "x64_inf_models"),
    (T, "\"Version\", keys[amd64][i], &line)", "\"Version\", keys[0][i], &line)", "x64_inf_package"),
    (T, "section_exists(a, h, classes[amd64][i]);", "section_exists(a, h, classes[0][i]);", "x64_inf_package"),
)
