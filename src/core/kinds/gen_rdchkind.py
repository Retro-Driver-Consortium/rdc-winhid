# SPDX-License-Identifier: GPL-2.0-or-later
"""Write rdchkind_tab.h from rdchkind.tsv (record 0011 section 3.5).

    python gen_rdchkind.py           write the header
    python gen_rdchkind.py --check   fail when the header is stale
"""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
TSV = HERE / "rdchkind.tsv"
HEADER = HERE / "rdchkind_tab.h"
WHEN = ("always", "ps2-not-mouse", "no-pinch")


class TableError(Exception):
    pass


def ident(text):
    return text.upper().replace("-", "_")


def load(path=TSV):
    families, kinds, roles = [], [], []
    routes, needs, locks, excls = {}, [], [], []
    for number, raw in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        line = raw.rstrip("\r")
        if not line.strip() or line.startswith("#"):
            continue
        f = line.split("\t")
        where = f"{path.name}:{number}"
        tag = f[0]
        if tag == "family" and len(f) == 2:
            if f[1] in families:
                raise TableError(f"{where}: family {f[1]} twice")
            families.append(f[1])
        elif tag == "kind" and len(f) == 4:
            if f[2] not in ("device", "program"):
                raise TableError(f"{where}: kind class {f[2]}")
            if any(k[0] == f[1] for k in kinds):
                raise TableError(f"{where}: kind {f[1]} twice")
            kinds.append((f[1], f[2], f[3].split(",")))
        elif tag == "role" and len(f) == 4:
            if f[2] not in ("single", "shared", "follow") or f[3] not in ("fixed", "plug"):
                raise TableError(f"{where}: role flags {f[2]} {f[3]}")
            if any(r[0] == f[1] for r in roles):
                raise TableError(f"{where}: role {f[1]} twice")
            roles.append((f[1], f[2], f[3]))
        elif tag == "route" and len(f) == 4:
            key = (f[1], f[2])
            if key in routes:
                raise TableError(f"{where}: route {f[1]} {f[2]} twice")
            if f[3].startswith("absent:"):
                routes[key] = (None, f[3][7:])
            else:
                comps = f[3].split(",")
                if len(set(comps)) != len(comps) or "" in comps:
                    raise TableError(f"{where}: repeated or empty component")
                routes[key] = (comps, None)
        elif tag == "need" and len(f) == 4 and f[2].startswith("kind:"):
            needs.append((f[1], f[2][5:], f[3].split(","), where))
        elif tag == "lock" and len(f) == 5:
            locks.append((f[1], f[2], f[3], f[4], where))
        elif tag == "excl" and len(f) == 7:
            excls.append((f[1], f[2], f[3], f[4], f[5], f[6], where))
        else:
            raise TableError(f"{where}: malformed line")
    return check(families, kinds, roles, routes, needs, locks, excls)


def check(families, kinds, roles, routes, needs, locks, excls):
    kind_names = [k[0] for k in kinds]
    role_names = [r[0] for r in roles]
    if len(kinds) > 16 or len(roles) > 16:
        raise TableError("more than 16 kinds or roles")
    seen_roles = set()
    for name, _, rs in kinds:
        for r in rs:
            if r not in role_names:
                raise TableError(f"kind {name}: unknown role {r}")
            seen_roles.add(r)
    for r in role_names:
        if r not in seen_roles:
            raise TableError(f"role {r} serves no kind")
    for name, cls, rs in kinds:
        if cls == "program" and (len(rs) != 1 or rs[0] != name):
            raise TableError(f"program {name} must have its own single role")
    comps = {}
    for fam in families:
        for r in role_names:
            if (fam, r) not in routes:
                raise TableError(f"route {fam} {r} missing")
        names = []
        for r in role_names:
            for c in routes[(fam, r)][0] or ():
                if c not in names:
                    names.append(c)
        comps[fam] = names
    for key in routes:
        if key[0] not in families or key[1] not in role_names:
            raise TableError(f"route {key[0]} {key[1]}: unknown family or role")
    for fam, kind, cs, where in needs:
        if fam not in families or kind not in kind_names:
            raise TableError(f"{where}: unknown family or kind")
        for c in cs:
            if c not in comps[fam]:
                comps[fam].append(c)
    for fam, cond, prog, reason, where in locks:
        if fam != "*" and fam not in families:
            raise TableError(f"{where}: unknown family")
        kind = cond[5:] if cond.startswith("kind:") else None
        role = cond[5:] if cond.startswith("role:") else None
        if (kind is None) == (role is None):
            raise TableError(f"{where}: lock condition {cond}")
        if kind is not None and kind not in kind_names:
            raise TableError(f"{where}: unknown kind {kind}")
        if role is not None and role not in role_names:
            raise TableError(f"{where}: unknown role {role}")
        if prog not in kind_names or dict((k[0], k[1]) for k in kinds)[prog] != "program":
            raise TableError(f"{where}: {prog} is not a program row")
    for fam, kind, comp, when, setting, reader, where in excls:
        if fam not in families or kind not in kind_names:
            raise TableError(f"{where}: unknown family or kind")
        for c in comp.split(","):
            if c not in comps[fam]:
                raise TableError(f"{where}: {c} is not a component of {fam}")
        if when not in WHEN:
            raise TableError(f"{where}: condition {when}")
        if (setting == "-") != (reader == "-"):
            raise TableError(f"{where}: a setting needs its reader and a note none")
    for fam in families:
        if len(comps[fam]) > 32:
            raise TableError(f"{fam}: more than 32 components")
        if sum(1 for e in excls if e[0] == fam) > 32:
            raise TableError(f"{fam}: more than 32 exclusion rows")
    for name, cls, rs in kinds:
        if cls == "device" and all(dict((x[0], x[1]) for x in roles)[r] == "follow" for r in rs):
            raise TableError(f"kind {name}: only follow roles")
    return dict(families=families, kinds=kinds, roles=roles, routes=routes,
                needs=needs, locks=locks, excls=excls, comps=comps)


def cstr(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def header(t):
    fams, kinds, roles = t["families"], t["kinds"], t["roles"]
    kind_names = [k[0] for k in kinds]
    role_names = [r[0] for r in roles]
    o = ["/* SPDX-License-Identifier: GPL-2.0-or-later */",
         "/* Generated by gen_rdchkind.py from rdchkind.tsv. Do not edit. */",
         "#ifndef RDCHKIND_TAB_H", "#define RDCHKIND_TAB_H", ""]
    o.append("enum rk_family {")
    o += [f"    RK_F_{ident(f)}," for f in fams]
    o += ["    RK_FAMILY_COUNT", "};", "", "enum rk_kind {"]
    o += [f"    RK_K_{k}," for k in kind_names]
    o += ["    RK_KIND_COUNT", "};", "", "enum rk_role {"]
    o += [f"    RK_R_{r}," for r in role_names]
    o += ["    RK_ROLE_COUNT", "};", ""]
    dev = sum(1 << i for i, k in enumerate(kinds) if k[1] == "device")
    prog = sum(1 << i for i, k in enumerate(kinds) if k[1] == "program")
    single = sum(1 << i for i, r in enumerate(roles) if r[1] == "single")
    follow = sum(1 << i for i, r in enumerate(roles) if r[1] == "follow")
    plug = sum(1 << i for i, r in enumerate(roles) if r[2] == "plug")
    o += [f"#define RK_DEVICE_KINDS 0x{dev:X}u", f"#define RK_PROGRAM_KINDS 0x{prog:X}u",
          f"#define RK_SINGLE_ROLES 0x{single:X}u", f"#define RK_FOLLOW_ROLES 0x{follow:X}u",
          f"#define RK_PLUG_ROLES 0x{plug:X}u",
          "", "#ifdef RK_TABLES", ""]
    o.append("static const char *const rk_family_names[RK_FAMILY_COUNT] = {")
    o += [f"    {cstr(f)}," for f in fams] + ["};", ""]
    o.append("static const char *const rk_kind_tokens[RK_KIND_COUNT] = {")
    o += [f"    {cstr(k)}," for k in kind_names] + ["};", ""]
    o.append("static const char *const rk_role_names[RK_ROLE_COUNT] = {")
    o += [f"    {cstr(r)}," for r in role_names] + ["};", ""]
    o.append("static const unsigned rk_kind_role_masks[RK_KIND_COUNT] = {")
    for name, _, rs in kinds:
        m = sum(1 << role_names.index(r) for r in rs)
        o.append(f"    0x{m:X}u, /* {name} */")
    o += ["};", ""]
    for f in fams:
        o.append(f"static const char *const rk_comp_{ident(f).lower()}[] = {{")
        o += [f"    {cstr(c)}," for c in t["comps"][f]] + ["};"]
    o.append("static const char *const *const rk_comp_names[RK_FAMILY_COUNT] = {")
    o += [f"    rk_comp_{ident(f).lower()}," for f in fams] + ["};"]
    o.append("static const unsigned char rk_comp_counts[RK_FAMILY_COUNT] = {")
    o += [f"    {len(t['comps'][f])}," for f in fams] + ["};", ""]
    o.append("static const struct rk_route rk_routes[RK_FAMILY_COUNT][RK_ROLE_COUNT] = {")
    for f in fams:
        o.append("    {")
        for r in role_names:
            comps, why = t["routes"][(f, r)]
            if comps is None:
                o.append(f"        {{ 0x0UL, {cstr(why)} }}, /* {r} */")
            else:
                m = sum(1 << t["comps"][f].index(c) for c in comps)
                o.append(f"        {{ 0x{m:X}UL, 0 }}, /* {r} */")
        o.append("    },")
    o += ["};", ""]
    o.append("static const struct rk_need rk_needs[] = {")
    for f, k, cs, _ in t["needs"]:
        m = sum(1 << t["comps"][f].index(c) for c in cs)
        o.append(f"    {{ RK_F_{ident(f)}, RK_K_{k}, 0x{m:X}UL }},")
    o += ["    { RK_FAMILY_COUNT, 0, 0x0UL }", "};", ""]
    o.append("static const struct rk_lock rk_locks[] = {")
    for f, cond, p, reason, _ in t["locks"]:
        fam = "RK_FAMILY_COUNT" if f == "*" else f"RK_F_{ident(f)}"
        kind = f"RK_K_{cond[5:]}" if cond.startswith("kind:") else "-1"
        role = f"RK_R_{cond[5:]}" if cond.startswith("role:") else "-1"
        o.append(f"    {{ {fam}, {kind}, {role}, RK_K_{p}, {cstr(reason)} }},")
    o += ["    { -1, -1, -1, 0, 0 }", "};", ""]
    o.append("static const struct rk_excl rk_excls[] = {")
    for f, k, c, when, setting, reader, _ in t["excls"]:
        w = "RK_WHEN_" + ident(when)
        s = "0" if setting == "-" else cstr(setting)
        m = sum(1 << t["comps"][f].index(x) for x in c.split(","))
        o.append(f"    {{ RK_F_{ident(f)}, RK_K_{k}, 0x{m:X}UL, {w}, {s} }},")
    o += ["    { RK_FAMILY_COUNT, 0, 0, 0, 0 }", "};", "", "#endif", "", "#endif", ""]
    return "\n".join(o)


def main(argv):
    try:
        text = header(load())
    except TableError as e:
        print(f"rdchkind.tsv: {e}")
        return 1
    if argv[1:] == ["--check"]:
        current = HEADER.read_bytes().decode("ascii").replace("\r\n", "\n") \
            if HEADER.exists() else ""
        if current != text:
            print("rdchkind_tab.h is stale. Run src/core/kinds/gen_rdchkind.py.")
            return 1
        return 0
    if argv[1:]:
        print(__doc__)
        return 1
    HEADER.write_bytes(text.replace("\n", "\r\n").encode("ascii"))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
