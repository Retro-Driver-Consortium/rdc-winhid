# SPDX-License-Identifier: GPL-2.0-or-later
"""Planted faults for the device-kind choice suite (record 0011 section 3.5).

Each altered copy of the table, the resolver or the record must build and
make build.sh fail with the named check in its output. A copy that does
not compile, a fault whose text no longer applies and a failure of some
other check only all count as not caught. Table faults regenerate the
header unless the fault is the stale header itself. Run under WSL from the
repository root:

    python3 src/core/kinds/test/altered.py OUTDIR [NAME...]
"""
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[4]
TSV = "src/core/kinds/rdchkind.tsv"
RES = "src/core/kinds/rdchkind.c"
REC = "docs/design/0011-install-and-use.md"

# (name, file, old, new, regenerate the header, the check that must fail)
FAULTS = [
    ("pad-route-lost-on-95", TSV, "route\t95\tUSB_PAD\tgame-pads", "route\t95\tUSB_PAD\tabsent:WHY_PAD_95", True,
     "3.5.2 USB_PAD 95: record says a route"),
    ("touchpad-loses-i2c", TSV, "kind\tTOUCHPAD\tdevice\tPS2_POINTER,SMB_PAD,I2C_POINTER,",
     "kind\tTOUCHPAD\tdevice\tPS2_POINTER,SMB_PAD,", True,
     "3.5.1 TOUCHPAD: roles"),
    ("wheel-not-follow", TSV, "role\tWHEEL\tfollow\tplug", "role\tWHEEL\tshared\tplug", True,
     "FAIL 98se-wheel-follows "),
    ("ps2-not-single", TSV, "role\tPS2_POINTER\tsingle\tfixed", "role\tPS2_POINTER\tshared\tfixed", True,
     "FAIL single-filter-before-known "),
    ("i2c-plug", TSV, "role\tI2C_POINTER\tshared\tfixed", "role\tI2C_POINTER\tshared\tplug", True,
     "FAIL ps2-mouse-idle "),
    ("usb-touchpad-fixed", TSV, "role\tUSB_TOUCHPAD\tshared\tplug", "role\tUSB_TOUCHPAD\tshared\tfixed", True,
     "FAIL touchpad-plugged-later "),
    ("pad-policy-need-lost", TSV, "need\t98SE\tkind:TOUCHPAD\trdchmon,rdchmon-agent\n", "", True,
     "FAIL 98se-pad-policy-agent "),
    ("calibrate-lock-lost", TSV, "lock\t*\tkind:TOUCH\tSETTINGS\tLOCK_CALIBRATE\n", "", True,
     "FAIL touch-lock-overrides-drop-all "),
    ("usb-lock-lost", TSV, "lock\t98SE\trole:USB_PAD\tSETTINGS\tLOCK_USB_9X\n", "", True,
     "FAIL unmet-lock-blocks-route "),
    ("serial-without-agent", TSV,
     "route\tNT_X86\tSERIAL_TOUCH\trdctser,rdchmon,rdchmon-agent,machine-store",
     "route\tNT_X86\tSERIAL_TOUCH\trdctser", True,
     "3.5.2 SERIAL_TOUCH NT_X86: the record names rdchmon-agent"),
    ("exclusion-reader-wrong", TSV,
     "excl\tNT_X86\tTOUCHPAD\trdcps2\tps2-not-mouse\tRDCPS2:Ps2Touchpad=0\tsrc/nt/ps2/wdmps2.c",
     "excl\tNT_X86\tTOUCHPAD\trdcps2\tps2-not-mouse\tRDCPS2:Ps2Touchpad=0\tsrc/core/kinds/rdchkind.h", True,
     "rdchkind.h does not read RDCPS2:Ps2Touchpad=0"),
    ("exclusion-became-note", TSV,
     "excl\tNT_X86\tKEYBOARD\trdchidi\tno-pinch\tRDCHIDI:DisableKeyboard=1\tsrc/nt/wdm/wdmhidi.c",
     "excl\tNT_X86\tKEYBOARD\trdchidi\tno-pinch\t-\t-", True,
     "FAIL i2c-keyboard-exclusion "),
    ("component-drift", TSV, "route\tNT_X64\tUSB_PAD\trdcupad", "route\tNT_X64\tUSB_PAD\trdctouch", True,
     "3.5.2 USB_PAD NT_X64: the record does not name rdctouch"),
    ("component-lost", TSV, "route\tNT34\tI2C_DIGITIZER\trdchidi,i2c-bus", "route\tNT34\tI2C_DIGITIZER\trdchidi", True,
     "3.5.2 I2C_DIGITIZER NT34: the record names i2c-bus"),
    ("header-stale", TSV, "route\tDOS\tUSB_PAD\tabsent:WHY_PAD_DOS", "route\tDOS\tUSB_PAD\tabsent:WHY_X", False,
     "rdchkind_tab.h is stale"),
    ("record-drift", REC, "| SMB_PAD | RDCHID.VXD, mouse.drv, SMBus binding (RDCSMBD.INF) | as 95 | RDCSMB, RDCSMOU, RDCSKBD where qualified (X86_SMB, X86_SMOU) | RDCSMB | absent (no DOS SMBus route) |",
     "| SMB_PAD | RDCHID.VXD, mouse.drv, SMBus binding (RDCSMBD.INF) | as 95 | RDCSMB, RDCSMOU, RDCSKBD where qualified (X86_SMB, X86_SMOU) | RDCSMB | RDCHDRV.SYS |", False,
     "3.5.2 SMB_PAD DOS: record says a route"),
    ("declined-ignored", RES, "base | (detected & ~in->rec_declined)", "base | detected", False,
     "FAIL later-declined-stays "),
    ("all-beats-named", RES, "RK_ALL_KINDS & ~in->sw.drop : in->sw.add", "RK_ALL_KINDS : in->sw.add", False,
     "FAIL add-all-drop-named "),
    ("greyed-tickable", RES, "    ticks &= ~out->greyed;\n", "", False,
     "FAIL add-greyed-skipped "),
    ("held-removed", RES, "        request &= out->greyed & ~cleared;", "        request = 0;", False,
     "FAIL later-greyed-request "),
    ("pinch-ignored", RES, "        if (e->when == RK_WHEN_NO_PINCH && in->pinch_keyboard)\n            note = 1;\n", "", False,
     "FAIL i2c-pinch-keeps-keyboard "),
    ("notp-on-mouse", RES, "            role_detect(in, RK_R_PS2_POINTER, RK_K_MOUSE) == RK_FOUND)\n            continue;",
     "            role_detect(in, RK_R_PS2_POINTER, RK_K_MOUSE) == RK_FOUND)\n            note = 0;", False,
     "FAIL dos-mouse-no-notp "),
    ("evidence-ignored", RES, "(known ? known : cand) | stay;", "known | cand | stay;", False,
     "FAIL later-recorded-route-only "),
    ("fixed-preinstalled", RES, "            if ((RK_PLUG_ROLES & RK_BIT(r)) || in->detect[r] == RK_UNDETECTABLE)",
     "            if (1)", False,
     "FAIL touch-no-evidence-plug-routes "),
    ("locked-drop-allowed", RES, "            out->status = RK_LOCKED_DROP;\n        if (!(out->locked", "            (void)0;\n        if (!(out->locked", False,
     "FAIL drop-locked-refused "),
    ("retired-accepted", RES, "    static const char *const retired[] = { \"/usb\", \"/nousb\", \"/i2c\", \"/noi2c\" };",
     "    static const char *const retired[] = { \"/usb\" };", False,
     "FAIL switch-retired-noi2c "),
    ("empty-element", RES, "        if (!len)\n            return RK_E_EMPTY;\n", "", False,
     "FAIL switch-empty-element "),
    ("legacy-wheel-counts", RES, "        if (!(RK_FOLLOW_ROLES & RK_BIT(r)))\n            kinds |= rec_live",
     "        kinds |= rec_live", False,
     "FAIL legacy-wheel-alone "),
    ("legacy-unserved-kinds", RES, "kinds |= rec_live[r] & rk_role_kinds(r);", "kinds |= rec_live[r];", False,
     "FAIL legacy-keyboard-only "),
    ("exclusion-bit-global", RES, "            out->excl |= 1UL << (row - 1);", "            out->excl |= 1UL << (i & 31);", False,
     "FAIL ps2-pad-exclusion "),
    ("declined-kept-when-ticked", RES, "                        RK_DEVICE_KINDS & ~out->rec_kinds;", "                        RK_DEVICE_KINDS;", False,
     "FAIL later-add-undeclines "),
    ("ident-ignored", RES, "    return (in->maybe[role] & RK_BIT(k)) ? RK_POSSIBLE : RK_NOT_FOUND;", "    return d;", False,
     "FAIL 95-ident-pad "),
    ("single-other-ignored", RES, "            if (single_other(in, r, k))\n                continue;\n", "            (void)single_other;\n", False,
     "FAIL single-filter-before-known "),
    ("follow-counts-as-route", RES, "            if (!(rk_kind_role_masks[k] & RK_BIT(r)) || (RK_FOLLOW_ROLES & RK_BIT(r)))\n",
     "            if (!(rk_kind_role_masks[k] & RK_BIT(r)))\n", False,
     "FAIL follow-not-availability "),
    ("runtime-absent-silent", RES, "absent = in->why[r] ? in->why[r] : \"WHY_NO_PROGRAM\";", "absent = 0;", False,
     "FAIL runtime-absent-reason "),
    ("unmet-lock-bypassed", RES, "            blocked |= l->kind >= 0 ? rk_kind_role_masks[l->kind] : RK_BIT(l->role);\n", "", False,
     "FAIL unmet-lock-blocks-route "),
    ("sibling-hides-pending", RES, "                out->kind_pending[k] |= RK_BIT(r);",
     "                if (!(out->roles & rk_kind_role_masks[k])) out->kind_pending[k] |= RK_BIT(r);", False,
     "FAIL mixed-serial-usb-pending "),
    ("coupling-any-bus", RES, "                    (role_detect(in, r, e->kind) != RK_NOT_FOUND ||",
     "                    (RK_KIND_COUNT || role_detect(in, r, e->kind) != RK_NOT_FOUND ||", False,
     "FAIL coupling-per-route "),
    ("keep-roles-dropped", RES, "        if (in->keep_routes[r])\n", "        if (0)\n", False,
     "FAIL keep-shared-port "),
    ("keep-kind-excluded", RES, "| in->keep_routes[r]) & RK_BIT(e->kind)) ||", "| 0u) & RK_BIT(e->kind)) ||", False,
     "FAIL keep-kind-no-exclusion "),
    ("keep-need-dropped", RES, "            out->keep |= n->comps;\n", "            out->keep |= 0;\n", False,
     "FAIL keep-need "),
    ("held-kind-noted", RES, "    kept = ticks | out->missing | request;", "    kept = ticks;", False,
     "FAIL request-no-note "),
    ("held-driver-dropped", RES, "        out->routes[r] |= h;\n", "", False,
     "FAIL held-driver-kept "),
    ("possible-lost", RES, "? RK_POSSIBLE : RK_NOT_FOUND;", "? RK_NOT_FOUND : RK_NOT_FOUND;", False,
     "FAIL found-and-possible-on-one-role "),
    ("live-any-kind", RES, "(in->record && (in->rec_live[r] & RK_BIT(k))))", "(in->record && in->rec_live[r]))", False,
     "FAIL live-mouse-not-pad-evidence "),
    ("no-port-selectable", RES, "            if (st == RK_USABLE) {\n                int d", "            if (st == RK_USABLE || st == RK_NO_PORT) {\n                int d", False,
     "FAIL no-port-greyed "),
    ("missing-program-accepted", RES, "        if (!usable) {", "        if (out->greyed & RK_BIT(l->program)) {", False,
     "FAIL missing-program-blocks-route "),
    ("coupling-live-lost", RES, "(in->record && (in->rec_live[r] & RK_BIT(e->kind)))", "0", False,
     "FAIL coupling-live-route "),
    ("mask-publishes", RES, "in->upgrade || in->mask_roles ? base", "in->upgrade ? base", False,
     "FAIL mask-no-new-choice "),
    ("touch-reader-null", "src/core/i2chid/dos9x/i2c.c", "TouchHostEnabled(touch_config, NULL)",
     "TouchHostEnabled(NULL, NULL)", False, "i2c.c does not read WinHid:TouchEnable=0"),
    ("target-union-ignored", RES, "blocked | mask, kind_block, out->kind_roles);\n    if (in->target_count)\n", "blocked | mask, kind_block, out->kind_roles);\n    if (0)\n", False,
     "FAIL targets-pending "),
    ("targets-pending-lost", RES, "            out->kind_pending[k] |= in->targets[t].kind_pending[k];\n", "            ;\n", False, "FAIL targets-pending "),
    ("mask-program-assumed", RES, "            if (in->record && (in->rec_live[r] & RK_BIT(program)))", "            if (1)", False,
     "FAIL mask-program-not-installed "),
    ("mask-lock-ticks", RES, "        if (!frozen)\n            ticks |=", "        ticks |=", False,
     "FAIL mask-lock-not-recorded "),
    ("mask-installed-dropped", RES, "frozen ? owned(in, r, RK_ALL_KINDS) :", "frozen ? 0 :", False,
     "FAIL mask-program-installed-kept "),
    ("installed-package-dropped", RES, "    if (frozen)\n        out->keep |= in->installed;\n", "", False,
     "FAIL mask-installed-package-kept "),
    ("blocked-all-pending", RES, "? out->kind_roles[l->kind] :", "? rk_kind_role_masks[l->kind] :", False,
     "FAIL blocked-pending-planned-only "),
    ("blocked-falls-back", RES, "            blocked |= l->kind >= 0 ? rk_kind_role_masks[l->kind] :", "            blocked |= l->kind >= 0 ? out->kind_roles[l->kind] :", False,
     "FAIL blocked-no-fallback-route "),
    ("exclusion-always-served", RES, "        if (served_on(in, out, e))\n", "        if (served_on(in, out, e) || e->setting)\n", False,
     "FAIL ps2-pad-exclusion "),
    ("target-clear-lost", RES, " | (frozen ? 0 : in->cleared);\n", ";\n", False,
     "FAIL target-clear-not-held "),
    ("installed-route-dropped", RES, "(known ? known : cand) | stay;", "(known ? known : cand);\n        (void)stay;", False,
     "FAIL upgrade-keeps-package "),
    ("installed-route-any-kind", RES, "(in->rec_owned[r] & RK_BIT(k)))", "in->rec_owned[r])", False,
     "FAIL route-of-another-kind "),
    ("gone-port-locks", RES, "st == RK_NO_PORT ||\n", "0 ||\n", False,
     "FAIL gone-port-no-lock "),
    ("held-any-kind", RES, "    return owned(in, r, kinds);", "    return owned(in, r, RK_ALL_KINDS) ? kinds : 0;", False,
     "FAIL target-clear-not-held "),
    ("planned-hides-held", RES, "        hold = lock_held(in, l,", "        hold = !lock_planned(l, out) && lock_held(in, l,", False,
     "FAIL held-lock-keeps-request "),
    ("held-drop-accepted", RES, "                if (named_drop & RK_BIT(l->program))\n                    out->status", "                if (0)\n                    out->status", False,
     "FAIL held-route-refused-program "),
    ("held-route-unlocked", RES, "        if ((l->kind >= 0 || l->role == r) &&", "        if (l->role == -2 &&", False,
     "FAIL held-route-locks "),
    ("held-program-dropped", RES, "            if (rk_role_kinds(r) & programs)\n", "            if (0)\n", False,
     "FAIL held-route-keeps-program "),
    ("found-waits-unticked", RES, "(best >= RK_POSSIBLE || waits)", "(best >= RK_POSSIBLE || (waits && 0))", False,
     "FAIL found-waits-ticked "),
    ("held-lock-silent", RES, "                if (!out->why[l->program])\n                    out->why[l->program] = l->reason;\n                if (named_drop", "                if (named_drop", False,
     "FAIL held-lock-reason "),
    ("pending-other-device", RES, "~mask & RK_BIT(r)) && !single_other(in, r, k) &&", "~mask & RK_BIT(r)) &&", False,
     "FAIL pending-other-kind "),
    ("pending-by-role", RES, "        if (out->kind_pending[k])\n", "        if (out->pending & rk_kind_role_masks[k])\n", False,
     "FAIL pending-pad-not-mouse "),
    ("held-other-device", RES, "        if (single_other(in, r, k))\n            kinds &= ~RK_BIT(k);\n", "        ;\n", False,
     "FAIL held-not-other-kind "),
    ("target-hold-lost", RES, "        out->missing |= in->targets[t].missing;\n", "", False,
     "FAIL target-hold-reported "),
    ("hold-unreported", RES, "    out->missing |= work & active;\n", "    (void)work;\n", False,
     "FAIL hold-beside-planned-reported "),
    ("held-lock-request-lost", RES, "                if (!(out->greyed & RK_BIT(l->program)))\n                    ticks |= RK_BIT(l->program);", "                if (!(out->greyed & RK_BIT(l->program)))\n                    ticks |= 0;", False,
     "FAIL held-lock-keeps-request "),
    ("held-lock-greyed-lost", RES, "                    out->missing |= RK_BIT(l->program);\n", "                    out->missing |= 0;\n", False,
     "FAIL held-lock-greyed-request "),
    ("mask-greyed-reported", RES, "    request = base;\n", "    out->missing = base & out->greyed;\n    request = base;\n", False,
     "FAIL mask-greyed-no-work "),
    ("mask-removes-all", RES, "!ticks && !out->missing && !request && !frozen)", "!ticks && !out->missing)", False,
     "FAIL mask-all-off-no-removal "),
    ("empty-record-removes", RES, "        out->status = !base ? RK_NOTHING :", "        out->status = !in->record ? RK_NOTHING :", False,
     "FAIL empty-record-no-removal "),
    ("keep-kind-any-driver", RES, "        if ((rk_routes[in->family][r].comps & e->comps) &&\n            ((o->kind_roles", "        if (rk_routes[in->family][r].comps &&\n            ((o->kind_roles", False,
     "FAIL keep-i2c-pad-not-ps2 "),
    ("mask-hides-hold", RES, "        else if (!(mask & RK_BIT(r)))\n", "        else if (0)\n", False,
     "FAIL mask-other-hold-reported "),
    ("mask-gone-port-silent", RES, "            work |= h & ~planned;", "            work |= route_state(in, r) == RK_NO_PORT ? 0 : h & ~planned;", False,
     "FAIL mask-gone-port-reported "),
    ("still-used-silent", RES, "    out->still_used = others & ~out->rec_kinds & ~out->locked;", "    out->still_used = 0;", False,
     "FAIL still-used-reported "),
    ("retry-refuses-drop", RES, "    named_drop = frozen ? 0 : in->sw.drop &", "    named_drop = in->sw.drop &", False,
     "FAIL rule-retry-record "),
    ("mask-other-device-silent", RES, "            work |= h & ~planned;", "            work |= route_state(in, r) == RK_USABLE ? 0 : h & ~planned;", False,
     "FAIL mask-other-device-reported "),
    ("waiting-lock-lost", RES, "                out->locked |= RK_BIT(l->program);\n                if (!out->why", "                out->locked |= hold ? RK_BIT(l->program) : 0;\n                if (!out->why", False,
     "FAIL waiting-lock-stands "),
    ("target-lock-lost", RES, "        any |= in->targets[t].locked & RK_BIT(l->program);\n", "        any |= 0;\n", False,
     "FAIL targets-decide-locks "),
    ("target-wait-lost", RES, "        out->lock_waits |= in->targets[t].lock_waits;\n", "        out->lock_waits |= 0;\n", False,
     "FAIL targets-decide-locks "),
    ("readd-retires", RES, "        request |= owned(in, r, ticks);\n", "        request |= 0;\n", False,
     "FAIL target-readd-held "),
    ("refused-pair-dropped", RES, "st == RK_NO_PORT ||\n", "st == RK_NO_PORT || st == RK_REFUSED ||\n", False,
     "FAIL rule-pairs "),
    ("target-routes-lost", RES, "            out->routes[r] |= in->targets[t].routes[r];\n", "            out->routes[r] |= 0;\n", False,
     "FAIL target-rule-routes "),
    ("target-readd-lost", RES, "        request |= owned(in, r, ticks);\n", "        request |= owned(in, r, 0);\n", False,
     "FAIL target-rule-pairs "),
    ("skipped-add-recorded", RES, "!frozen && in->choice_given && !in->target_count; r++)", "!frozen; r++)", False,
     "FAIL skipped-add-not-recorded "),
    ("still-used-once", RES, "    out->still_used = others & ~out->rec_kinds &", "    out->still_used = others & cleared & ~out->rec_kinds &", False,
     "FAIL still-used-later-run "),
    ("unselected-lock-lost", RES, "        if (lock_elsewhere(in, l)) {", "        if (lock_elsewhere(in, l) && 0) {", False,
     "FAIL lock-on-unselected-target "),
    ("lock-tick-recorded", RES, "    out->rec_kinds = out->requested |", "    out->rec_kinds = ticks |", False,
     "FAIL lock-tick-not-recorded "),
    ("unselected-request-lost", RES, "request | (out->locked & base);", "request;", False,
     "FAIL lock-on-unselected-target-kept "),
    ("requested-has-locks", RES, "    out->requested = ticks;\n", "    out->requested = ticks | (ticks & RK_BIT(RK_K_TOUCH) ? RK_BIT(RK_K_SETTINGS) : 0);\n", False,
     "FAIL replay-lock-local "),
    ("target-lock-holds", RES, "                if (in->target_count)\n                    hold = 0;\n", "", False,
     "FAIL targets-lock-holds-nothing "),
    ("unselected-lock-unticked", RES, "ticks | (shown & ~out->greyed);", "ticks | (shown & 0);", False,
     "FAIL lock-on-unselected-target "),
    ("component-makes-pair", RES, "                out->keep |= in->installed & rk_routes[in->family][r].comps;\n            if (out->routes[r])", "                out->routes[r] |= rk_role_kinds(r) & programs;\n            if (out->routes[r])", False,
     "FAIL component-makes-no-pair "),
    ("targets-invent-wait", RES, "if (!in->target_count && (!hold ||", "if ((!hold ||", False,
     "FAIL targets-no-invented-wait "),
    ("mask-lock-silent", RES, "            if (frozen) {\n", "            if (frozen) {\n                continue;\n", False,
     "FAIL mask-lock-shown "),
    ("mask-left-out-locks", RES, "(l->kind >= 0 || l->role == r) && !(in->mask_roles & RK_BIT(r)))", "l->kind >= 0 || l->role == r)", False,
     "FAIL mask-left-out-no-lock "),
    ("pending-served-early", RES, "((o->kind_roles[e->kind] & RK_BIT(r)) ||", "(((o->kind_roles[e->kind] | o->kind_pending[e->kind]) & RK_BIT(r)) ||", False,
     "FAIL pending-keeps-exclusion "),
    ("live-touch-cut", RES, "(((o->routes[r] & in->rec_live[r]) |", "((0u |", False,
     "FAIL live-touch-stays-served "),
    ("idle-package-served", RES, "(((o->routes[r] & in->rec_live[r]) |", "((o->routes[r] |", False,
     "FAIL idle-package-not-served "),
    ("setting-reader-missed", TSV, "excl\t98SE\tTOUCH\ti2c-client,serial-touch\t", "excl\t98SE\tTOUCH\ti2c-client\t", True,
     "FAIL shared-setting-serves-serial "),
    ("lock-waits-lost", RES, "(!hold || !program_kept(in, l->program)))", "(!hold || (!program_kept(in, l->program) && 0)))", False,
     "FAIL held-lock-waits "),
    ("retry-changes-setting", RES, "        if (frozen && e->setting && reader_present(in, e)) {", "        if (frozen && e->setting && reader_present(in, e) && 0) {", False,
     "FAIL retry-leaves-setting "),
    ("component-proves-program", RES, "    for (r = 0; in->record && r < RK_ROLE_COUNT; r++)\n        if ((rk_kind_role_masks[program] & RK_BIT(r)) && (in->rec_live[r] & RK_BIT(program)))", "    for (r = 0; r < RK_ROLE_COUNT; r++)\n        if ((rk_kind_role_masks[program] & RK_BIT(r)) && (in->installed & rk_routes[in->family][r].comps))", False,
     "FAIL held-lock-component-no-proof "),
    ("serial-reader-null", "src/vxd/sertouch.c", "TouchHostEnabled(config_read, &key)", "TouchHostEnabled(NULL, &key)", False,
     "sertouch.c does not read WinHid:TouchEnable=0"),
    ("old-program-pair", RES, "    if (rk_role_kinds(r) & RK_PROGRAM_KINDS)\n        return in", "    if (0)\n        return in", False,
     "FAIL old-program-pair-dropped "),
    ("retry-adds-reader", RES, "        retry_blocks(in, kind_block);\n", "        if (0) retry_blocks(in, kind_block);\n", False,
     "FAIL retry-shared-setting-waits "),
    ("retry-reader-by-kind", RES, "owned(in, r, RK_ALL_KINDS))\n            return 1;", "owned(in, r, RK_BIT(e->kind)))\n            return 1;", False,
     "FAIL retry-other-kind-reader "),
    ("held-pair-excluded", RES, "((o->routes[r] & RK_BIT(e->kind)) &&\n", "(0 &&\n", False,
     "FAIL held-pair-no-notp "),
    ("dos-pair-discounted", RES, "(in->family == RK_F_DOS ||", "(0 ||", False,
     "FAIL held-and-waiting-no-notp "),
    ("menu-cannot-reverse", RES, "    cleared = (drop_mask & ~(in->choice_given ? in->choice : 0)) |", "    cleared = drop_mask |", False,
     "FAIL menu-reverses-drop "),
    ("menu-reversal-refused", RES, "in->sw.drop & ~(in->choice_given ? in->choice : 0);", "in->sw.drop;", False,
     "FAIL menu-reverses-locked-drop "),
    ("keyboard-route-on-dos", TSV, "route\tDOS\tI2C_KEYBOARD\tabsent:WHY_KBD_I2C", "route\tDOS\tI2C_KEYBOARD\trdchdrv,rdchi2c", True,
     "3.5.2 I2C_KEYBOARD DOS: record says absent"),
    ("keyboard-route-off-me", TSV, "route\tME\tI2C_KEYBOARD\tvxd,i2c-client,i2c-bus", "route\tME\tI2C_KEYBOARD\tabsent:WHY_KBD_I2C", True,
     "3.5.2 I2C_KEYBOARD ME: "),
    ("keyboard-other-reason", TSV, "route\tDOS\tI2C_KEYBOARD\tabsent:WHY_KBD_I2C", "route\tDOS\tI2C_KEYBOARD\tabsent:WHY_X", True,
     "FAIL keyboard-needs-windows "),
    ("component-lost-on-dos", TSV, "route\tDOS\tI2C_POINTER\trdchdrv,rdchi2c,plat-pair,win-binding,rdchid386", "route\tDOS\tI2C_POINTER\trdchdrv,rdchi2c,plat-pair,win-binding", True,
     "3.5.2 I2C_POINTER DOS: the record names rdchid386"),
    ("idle-by-role", RES, "        if ((ticks & RK_BIT(k)) && !out->kind_roles[k] &&",
     "        if ((ticks & RK_BIT(k)) && !(out->roles & rk_kind_role_masks[k]) &&", False, "FAIL idle-per-kind "),
    ("need-by-role", RES, "n->family == in->family && out->kind_roles[n->kind] &&",
     "n->family == in->family && (ticks & RK_BIT(n->kind)) &&\n            (out->roles & rk_kind_role_masks[n->kind]) &&", False,
     "FAIL need-per-kind "),
    ("held-need-lost", RES, "(others | held)", "(others | (held & 0))", False, "FAIL held-need-kept "),
    ("mask-takes-drop", RES, "    drop_mask = frozen ? 0 : in->sw.drop_all", "    drop_mask = in->sw.drop_all", False,
     "FAIL mask-no-new-choice "),
    ("mask-takes-choice", RES, "    if (in->choice_given && !frozen) {", "    if (in->choice_given) {", False,
     "FAIL mask-ignores-choice "),
    ("mask-pending", RES, "(rk_kind_role_masks[k] & ~mask & RK_BIT(r))", "(rk_kind_role_masks[k] & RK_BIT(r))", False,
     "FAIL mask-not-pending "),
    ("mask-planned", RES, "plan_roles(in, ticks, blocked | mask, ", "plan_roles(in, ticks, blocked, ", False,
     "FAIL mask-not-planned "),
    ("held-declined", RES, "~in->choice & ~out->greyed;", "~in->choice;", False,
     "FAIL greyed-add-not-declined "),
]


def copy_tree(work):
    for sub in ("src/core/kinds",):
        shutil.copytree(ROOT / sub, work / sub, ignore=shutil.ignore_patterns("__pycache__"))
    (work / "docs/design").mkdir(parents=True)
    shutil.copy2(ROOT / REC, work / REC)
    shutil.copytree(ROOT / "src/core/touch/host", work / "src/core/touch/host",
                    ignore=shutil.ignore_patterns("__pycache__"))
    for line in (ROOT / TSV).read_text(encoding="ascii").splitlines():
        f = line.split("\t")
        if f[0] == "excl" and f[6] != "-":
            for reader in f[6].split(","):
                dst = work / reader
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(ROOT / reader, dst)


def main(argv):
    out = Path(argv[0])
    names = set(argv[1:])
    bad = run = 0
    for name, rel, old, new, regen, want in FAULTS:
        if names and name not in names:
            continue
        run += 1
        work = out / name
        if work.exists():
            shutil.rmtree(work)
        copy_tree(work)
        path = work / rel
        enc = "utf-8" if rel == REC else "latin-1"
        text = path.read_bytes().decode(enc).replace("\r\n", "\n")
        if text.count(old) != 1:
            print(f"{name}: the planted fault no longer applies")
            bad += 1
            shutil.rmtree(work)
            continue
        path.write_bytes(text.replace(old, new).encode(enc))
        if regen:
            r = subprocess.run([sys.executable, "-B", str(work / "src/core/kinds/gen_rdchkind.py")],
                               capture_output=True, text=True)
            if r.returncode != 0:
                print(f"{name}: NOT CAUGHT, the generator refuses it")
                bad += 1
                shutil.rmtree(work)
                continue
        r = subprocess.run(["sh", str(work / "src/core/kinds/test/build.sh")],
                           env={"PATH": "/usr/bin:/bin", "WATCOM": "/nonexistent"},
                           capture_output=True, text=True)
        caught = r.returncode != 0 and want in r.stdout
        print(f"{name}: {'caught by ' + want if caught else 'NOT CAUGHT'}")
        if not caught:
            print((r.stdout + r.stderr)[-1500:])
        bad += not caught
        shutil.rmtree(work)
    print(f"{run} planted faults, {bad} not caught")
    return 1 if bad or not run else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
