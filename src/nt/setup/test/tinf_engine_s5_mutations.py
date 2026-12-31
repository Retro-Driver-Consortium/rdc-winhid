# SPDX-License-Identifier: GPL-2.0-or-later
"""Planted faults of the Setup engine for Windows 2000 to 7, for run_s5.py."""

F = "infsetup.c"
MUTATIONS = (
    # The firmware node of the ELAN panel is left to ask for a driver.
    (F, "        if (!elan_nodes(w, parent)) {", "        if (0) {", "setup_elan"),
    # The removal leaves the firmware node with the null driver.
    (F, "added < 0 || !elan_nodes_back(w))", "added < 0)", "setup_elan"),
    # A node that Windows has settled is changed and later forgotten.
    (F, "            !never_installed(w, found[i].id))\n", "            0)\n", "setup_elan"),
    # A rerun before the restart judges the ELAN controller as empty.
    (F, "    if ((loaded && !mark_unbooted(w)) ||\n", "    if (0 ||\n", "setup_elan"),
    # The ELAN screen is listed as a PS/2 device.
    (F, "    DEVICE_I2C\n};", "    DEVICE_PS2\n};", "setup_elan"),
    # The ELAN tick is only in the run's switch.
    (F, "(!w->elan || write_value(w, RECORD_KEY, ELAN_TICK,", "(1 || write_value(w, RECORD_KEY, ELAN_TICK,", "setup_cut_elan"),
    # The bus keeps the ELAN setting after the removal.
    (F, "        failed = !elan_restore(w);", "        failed = 0;", "setup_elan"),
    # The setting's old value is not kept.
    (F, "(!(had ? write_value(w, RECORD_KEY, ELAN_WAS,", "(!(had ? 1 || write_value(w, RECORD_KEY, ELAN_WAS,", "setup_elan"),
    # A tick is kept on a bus that is another installation's.
    (F, "    if (w->elan && !w->elan_recorded && !own_bus(w)) {", "    if (0) {", "setup_elan"),
    # A controller that had our driver for a moment loses its record.
    (F, "(t->had_ours && (t->role == X86_SMB || t->role == X86_I2C))", "0", "setup_fault_smbus"),
    # The same for an I2C controller alone.
    (F, "t->role == X86_SMB || t->role == X86_I2C))", "t->role == X86_SMB))", "setup_i2c_moment"),
    # A device that did not get the driver stays recorded as installed.
    (F, "        forget_failed(w);\n", "", "setup_child_refused"),
    # Another installation's bus is taken as chosen without a device of its own.
    (F, "            if (device_key(w, found[k].id, 0, path))\n", "            if (device_key(w, found[k].id, 0, path) || 1)\n", "setup_devices"),
    # A screen left to Windows in the window is not kept as left out.
    (F, "                leave(w, w->left[i].id, 1);", "                ;", "setup_devices"),
    # The record is not on disk before the first change.
    (F, "write_text(w, RECORD_KEY, \"State\", state) && flush_record(w);",
     "write_text(w, RECORD_KEY, \"State\", state);", "setup_cut_maker"),
    # The maker's filter stays beside ours.
    (F, "        if (!ours && !plain_mouse(w, t))\n            note(w, \"The present filters",
     "        if (0)\n            note(w, \"The present filters", "setup_maker"),
    # A repair takes the filter of our own driver out, so that a refused one loses the driver.
    (F, "        if (!ours && !plain_mouse(w, t))\n            note(w, \"The present filters",
     "        if (!plain_mouse(w, t))\n            note(w, \"The present filters", "setup_pages"),
    # A device Windows could not open is taken for an unplugged one.
    (F, "            if (GetLastError() != ERROR_NO_SUCH_DEVINST) {\n                /* It may",
     "            if (0) {\n                /* It may", "setup_pages"),
    # Only a driver of ours is chosen when it should go.
    (F, "if (from == FROM_OTHERS ? find_owned(w, base_name(detail.data.InfFileName)) != NULL :",
     "if (from == FROM_OTHERS ? find_owned(w, base_name(detail.data.InfFileName)) == NULL :", "setup_maker_gone"),
    # A recorded filter comes back without its service.
    (F, "SERVICES_KEY, was) &&\n                                  key_exists(w, path))))",
     "SERVICES_KEY, was) && 1)))", "setup_maker_gone"),
    # An unattended run replaces another maker's driver.
    (F, "    if (other && w->unattended) {", "    if (0) {", "setup_maker"),
    # The new driver is bound while the old image is loaded.
    (F, "        if (wait) {\n            later = 1;\n            continue;\n        }",
     "        if (wait)\n            later = 1;", "setup_loaded_image"),
    # An upgrade leaves the older published copy.
    (F, "    if (!failed && !later && scan_published(w))", "    if (0)", "setup_upgrade"),
    # An older package goes over a newer one.
    (F, "    if (newer_installed(w)) {", "    if (0) {", "setup_upgrade"),
    # The older platform input packages do not hold.
    (F, "    if (old_platform_input(w)) {", "    if (0) {", "setup_holds"),
    # A refused first installation leaves its service and record.
    (F, "!w->unsettled && back && scan_published(w) && take_out(w, ALL_ROLES) &&", "0 &&", "setup_declined"),
    # An absent filter value cannot be deleted, so the way back stops.
    (F, "(!used && !w->a.property(", "(used && !w->a.property(", "setup_install_remove"),
    # The class installer calls on Vista and 7 too.
    (F, "    if (w->a.inf.install) {\n        /* Windows", "    if (0) {\n        /* Windows", "setup_install_remove"),
    # Windows' question comes again after a no.
    (F, "error == ERROR_CANCELLED || error >> 16 == 0x800BUL ||", "", "setup_declined"),
    # The driver goes although Windows kept its package.
    (F, "    if (!ok || !add_bound(w, NULL, mask, &count) || count)", "    if (0)", "setup_fault"),
    # A damaged image goes over the running one.
    (F, "(bound_to_ours(w, &w->target[i]) && placed(w, w->target[i].role));\n"
     "    /* A repair after a HID device that showed nothing took the HID packages\n"
     "     * away again brings them back, which is no change to the mouse. */\n"
     "    same_mouse = settled;\n"
     "    /* The devices on another installation's controller are not listed yet. */\n"
     "    for (i = 0; i < X86_ROLE_COUNT; ++i)\n"
     "        if (w->wanted & (1U << i)) {\n"
     "            done = w->pack[i].published[0] && placed(w, (enum x86_role)i);",
     "bound_to_ours(w, &w->target[i]);\n"
     "    /* A repair after a HID device that showed nothing took the HID packages\n"
     "     * away again brings them back, which is no change to the mouse. */\n"
     "    same_mouse = settled;\n"
     "    /* The devices on another installation's controller are not listed yet. */\n"
     "    for (i = 0; i < X86_ROLE_COUNT; ++i)\n"
     "        if (w->wanted & (1U << i)) {\n"
     "            done = w->pack[i].published[0] != 0;", "setup_holds"),
    # An installation over a removal that waits for the restart.
    (F, "if (((w->wanted & (1U << i)) && waits_for_restart(", "if ((0 && waits_for_restart(",
     "setup_install_remove"),
    # A refused package goes on.
    (F, "        if (w->pack[i].prompt == INF_REFUSE) {", "        if (0) {", "setup_holds"),
    # A device that is right already is installed again.
    (F, "    if (!ours || repairs(w)) {\n        /* A mouse",
     "    if (1) {\n        /* A mouse", "setup_repeat"),
    # An INF whose bytes a power cut took is nobody's.
    (F, "blank_file(path) ? blank_role(", "0 ? blank_role(", "setup_blank"),
    # The record keeps the new name only.
    (F, "if (w->owned[i].role == role && !same(w->owned[i].name, w->pack[role].published)) {",
     "if (0) {", "setup_blank"),
    # The damaged INF stays when Windows refuses it.
    (F, "        if (!ok && blank && w->r->os_major > 5)", "        if (0)", "setup_blank"),
    (F, "        if (ok || !blank || w->r->os_major > 5)", "        if (1)", "setup_blank"),
    # An INF that lost its bytes before its name was recorded stays.
    (F, "        if (data.nFileSizeLow == size)", "        if (0)", "setup_cut_install"),
    # The image is replaced before Windows has its catalog.
    (F, "if (image_there(w, i) && !publish_all(w, i)) {", "if (0) {", "setup_cut_upgrade"),
    # An INF without its catalog counts as published.
    (F, "(w->settled || recorded_name(w, w->pack[role].published) == role))", "1)", "setup_cut_upgrade"),
    # A spoiled compiled INF stays.
    (F, "if (ok || try || !drop_compiled(w,", "if (1 || !drop_compiled(w,", "setup_compiled"),
    # A mouse without another driver is taken out of Windows.
    (F, "            report(w, \"Windows has no driver of its own for\", target_shown(w, t));\n            return 0;",
     "            return remove_device(w, t->id.id);", "setup_compiled"),
    # A copy that Windows refused counts as published.
    (F, "        note_error(w, \"SetupCopyOEMInf error\", error);\n        return 0;", "        note_error(w, \"SetupCopyOEMInf error\", error);",
     "setup_copy_fails"),
    # Windows asks about the keyboard's driver on the way back.
    (F, "                old = w->a.inf.mode(TRUE);", "                old = 0;", "setup_install_remove"),
    # And SetupAPI stays in that mode.
    (F, "                w->a.inf.mode(old);", "                ;", "setup_install_remove"),
    # The empty file of a cut is not named, or always.
    (F, "        if (!data.nFileSizeLow && !data.nFileSizeHigh &&", "        if (0 &&", "setup_empty"),
    (F, "    if ((w->state != STATE_INSTALLING && w->state != STATE_REMOVING) || !inf_path(", "    if (!inf_path(", "setup_empty"),
    # Vista's Test Mode, written with a slash, is not seen.
    (F, "(options[i - 1] == '/' && (i == 1 || options[i - 2] == ' '))", "0", "setup_trust"),
    # Test Mode is not asked for.
    (F, "    if (warn && !loads_ours(w)) {", "    if (0) {", "setup_trust"),
    # A mouse that is away keeps our filter.
    (F, "        gone(w, t->id.id))\n        return remove_device(", "        0)\n        return remove_device(", "setup_token_away"),
    # A removal after a cut installation leaves the maker's driver out.
    (F, "(w->state != STATE_INSTALLED && maker &&", "(w->state == STATE_REMOVING && maker &&", "setup_maker_cut"),
    # The driver goes while its INF waits for the next start.
    (F, "return delete_now(pnf) && delete_now(inf);", "return remove_file(w, pnf) && remove_file(w, inf);",
     "setup_inf_held"),
    # The record goes while the removal is not on disk yet. Two places flush
    # before that, so the flush itself is taken away.
    (F, "    error = w->a.flush(key);\n    w->a.close(key);\n    return error == ERROR_SUCCESS;\n}\n\n/* Delete a key",
     "    error = ERROR_SUCCESS;\n    w->a.close(key);\n    return error == ERROR_SUCCESS;\n}\n\n/* Delete a key", "setup_cut_remove"),
    # The SMBus side is offered for every mouse.
    (F, "&& !windows_inf(inf, was.provider) &&", "&& !stock_inf(inf) &&", "setup_smbus"),
    (F, "&& !windows_inf(inf, was.provider) &&", "&& 0 &&", "setup_maker_later"),
    (F, "same(provider, \"Microsoft\") &&\n           !((inf", "!((inf", "setup_maker_later"),
    (F, "applies(w, X86_SMB) && smbus_pad(&found) &&", "applies(w, X86_SMB) &&", "setup_smbus_none"),
    # A controller another driver works with is taken.
    (F, "(t->role == X86_SMB || t->role == X86_I2C) && in_use(t)", "0", "setup_smbus_none"),
    # The child is left to Windows, which asks about it.
    (F, "!bind_children(w, i, t->waits)", "0", "setup_smbus"),
    # A controller without a pad keeps our driver.
    (F, "        ok = give_back(w, &w->target[parent]);", "        ok = 1;", "setup_smbus_none"),
    # A function that had no driver is detected again.
    (F, "            if (null_driver(w, t, NULL)) {", "            if (0) {", "setup_smbus"),
    # A device's own children are left to Windows.
    (F, "if (!bind_children(w, (unsigned)(t - w->target), w->out->restart)) {", "if (0) {", "setup_i2c"),
    # Another installation's bus driver is replaced where it runs.
    (F, "t->shared = t->role == X86_I2C && in_use(t) && same(t->now.service, services[X86_I2C]);",
     "t->shared = 0;", "setup_i2c"),
    # And where it does not run yet.
    (F, "        if (w->others && (x86_binding_read(", "        if (0 && (x86_binding_read(", "setup_i2c_none"),
    # A controller the bus driver does not know is tried.
    ("portinf_select.c", "            return status == PORT_NO_CHANGE ? PORT_OK : status;\n    } else {",
     "            ;\n    } else {", "setup_i2c_none"),
    # A child in use until the restart counts as one that keeps our driver.
    (F, "(mask >> role) & 1U && !is_leaving(w, id, NULL);", "(mask >> role) & 1U;", "setup_i2c"),
    # And Windows refuses to give up its INF.
    (F, "is_leaving(w, NULL, name) ? FORCE_DELETE : 0", "0", "setup_i2c"),
    # Windows asks for a driver for the firmware's entry of the pad.
    (F, "        settle_firmware(w, parent, found);", "        ;", "setup_i2c"),
    # A package goes as soon as one device shows no child, before the next
    # device is looked at.
    (F, "        w->target[parent].empty = ok;",
     "        if (ok)\n            drop_role(w, parent);", "setup_i2c_hubs"),
    # A package goes although a controller was not looked at yet.
    (F, "w->target[i].role == x86_packages[role].parent && w->target[i].unseen", "0",
     "setup_i2c_hubs"),
    # A controller that Setup never got to looking at counts for nothing.
    (F, "w->target[parent].nothing = role == X86_HIDI;", "w->target[parent].nothing = 0;", "setup_i2c_hubs"),
    (F, "if (!t->ours && found_empty(w, t)) {", "if (!t->ours && !t->now.service[0] && found_empty(w, t)) {",
     "setup_i2c_hubs"),
    (F, "        !inf[0]) {                      /* a node", "        0) {                            /* a node",
     "setup_i2c_hubs"),
    (F, "if (!same_mouse && t->role == X86_PS2)", "if (!settled && t->role == X86_PS2)", "setup_i2c_hubs"),
    (F, "    t->unseen = 1;                      /* until", "    t->unseen = 0;                      /* until",
     "setup_i2c_hubs"),
    # A controller that got the bus driver after it ran is given back.
    (F, "        if (w->target[parent].late && !found_empty(w, &w->target[parent]))\n            w->again = 1;",
     "        ;", "setup_i2c_ctrls"),
    # A late controller found empty before is given back unseen.
    (F, "        if (w->again || t->late) {", "        if (w->again) {", "setup_i2c_ctrls"),
    # A controller found empty before is asked about at every repair.
    (F, "read_value(w, EMPTY_KEY, t->id.id, REG_DWORD, &seen, sizeof(seen), NULL) == 1",
     "read_value(w, EMPTY_KEY, t->id.id, REG_DWORD, &seen, sizeof(seen), NULL) == 7",
     "setup_i2c_ctrls"),
    # Windows' own restart hides that the late controller was not looked at.
    (F, "        if (late_controller(w, parent) && !found_empty(w, &w->target[parent]))\n            w->again = 1;\n        return 1;", "        return 1;",
     "setup_i2c_ctrls"),
    # The late controller is bound although its restart could not be marked.
    (F, "            done = mark_unbooted(w);", "            (void)mark_unbooted(w);", "setup_i2c_ctrls"),
    # The restart that has not happened yet is forgotten.
    (F, "key_exists(w, BOOT_MARK) || will_be_late(w, parent)", "will_be_late(w, parent)",
     "setup_i2c_ctrls"),
    # A critical device that cannot be read is passed over.
    (F, "            return 0;                   /* it may be one of ours */", "            { ++index; continue; }", "setup_listed"),
    # An ID that Windows lists as compatible only is not looked at.
    ("portinf_select.c", "(compatible && multi_has(", "(0 && multi_has(", "setup_i2c"),
    # The x64 packages of one driver have a catalog each, as on x86.
    ("portinf_trust.c", "amd64 && p->catalog64 ?", "0 ?", "setup_smbus"),
    # Another maker's touch driver is replaced without a question.
    (F, "(t->role != X86_PS2 && !touch_role(t->role)) || !t->readable ||", "t->role != X86_PS2 || !t->readable ||", "setup_untried_touch"),
    # The parts of a touch screen keep the drivers they had.
    (F, "int ok = remove_parts(w, id);", "int ok = 1;", "setup_cut_touch"),
    # The touch pads' INF names no device, so no compatible driver is there.
    (F, "t->role == X86_TPAD && from == FROM_OURS ? SPDIT_CLASSDRIVER :", "0 ? SPDIT_CLASSDRIVER :", "setup_touchpad"),
    # A touch pad stays with a driver that did not start.
    (F, "if (bound_to_ours(w, t) && (started = start_failed(w, t, given)) != 1)", "started = 0; if (bound_to_ours(w, t))", "setup_touchpad"),
    # Every HID device of a USB device is taken for a touch pad.
    ("portinf_select.c", "        !is_kind(p->kind, p->candidate.hardware, p->candidate.hardware_len) ||\n",
     "", "setup_touchpad"),
    # A touch screen that no INF names: from the wrong list, with a driver of
    # its maker on a collection, or taken from Windows unasked.
    (F, "                w->a.inf.drop(h, &d, list);\n                list = SPDIT_CLASSDRIVER;\n",
     "                w->a.inf.drop(h, &d, list);\n", "setup_screens"),
    ("portinf_select.c", "!makers_part(p->st, id)))))", "1))))", "setup_screens"),
    (F, "    if (!start_checked(w, t->role))\n", "    if (t->role != X86_TPAD)\n", "setup_screens"),
    (F, "    if (!start_checked(w, t->role))\n", "    if (!touch_role(t->role))\n", "setup_pads"),
    (F, "(role == X86_PS2 && only_windows_serves(w));", "0;", "setup_newer"),
    (F, "p != 39 && p != 48", "p != 39", "setup_given_back"),
    (F, "p == 14 || p == 21 || p == 38 :", "p == 21 || p == 38 :", "setup_given_back"),
    (F, "!p || p == 14 || p == 21 || p == 38 :", "p != 10 && p != 31 && p != 39 && p != 48 && p != 52 :", "setup_given_back"),
    (F, "w->unknown = 1;\n", ";\n", "setup_given_back"),
    (F, "if (from == FROM_RECORD && set && !w->lost)", "if (from == FROM_RECORD && set)", "setup_kept"),
    (F, "if (w->intent && write_text(w, w->intent, \"Choosing\", w->chosen))", "if (w->intent && write_text(w, w->intent, \"Chosen\", w->chosen))", "setup_kept"),
    (F, "if (!note_present(w, t->id.id, &before)) {", "if (0) {", "setup_kept"),
    (F, "if (!before.upper_present)\n                    take_filters", "if (!before.upper_present && !before.lower_present)\n                    take_filters", "setup_kept"),
    (F, "same(from, now->inf_path)) || write_text", "0 && same(from, now->inf_path)) || write_text", "setup_kept"),
    (F, "noted = !back && !tried && noted_present(w, t->id.id, t->now.inf_path, upper, lower);", "noted = 0;", "setup_kept"),
    (F, "take_filters(before.upper, &before.upper_present, &before.upper_len, upper);", ";", "setup_kept"),
    (F, "(t->ours || t->role != X86_PS2 || !holds_original(w, t->id.id))", "1", "setup_kept"),
    (F, "if (!recorded_filters(w, id, (int)lower, list) || list[0])", "if (0)", "setup_kept"),
    (F, "start_failed(w, t, given)) != 1)", "start_failed(w, t, 1)) != 1)", "setup_given_back"),
    (F, "trace(w, \"A Windows setting could not be read: \", name, NULL);", ";", "setup_given_back"),
    (F, "rebind = 1;\n", "rebind = 0;\n", "setup_given_back"),
    (F, "if (back || !there || !tried || same(t->now.inf_path, inf))", "if (1)", "setup_given_back"),
    (F, "same(t->now.inf_path, chosen)) ||", "0) ||", "setup_given_back"),
    (F, "if (!done && w->no_node)\n                there = 0;", ";", "setup_maker_gone"),
    (F, "if (t->recorded && composite_pad(w, t)) {", "if (0) {", "setup_given_back"),
    (F, "w->pack[X86_UELAN].digest[0] && !only_windows_serves(w))", "w->pack[X86_UELAN].digest[0])", "setup_newer"),
    (F, "        if (maker || native || (windows_serves(w) && !w->screens))\n            continue;", "        if (maker || native)\n            continue;", "setup_screens_windows"),
    (F, "        native = !maker && only_windows_serves(w);", "        native = 0;", "setup_screens_windows"),
    (F, "if (left_to_windows(t->role) && only_windows_serves(w)) {", "if (0) {", "setup_newer"),
    (F, "    w->keep = w->targets && !settled && w->r->arch == ARCH_AMD64 &&", "    w->keep = w->targets && !settled &&", "setup_test_mode"),
    (F, "    w->keep = w->targets && !settled &&", "    w->keep = w->targets &&", "setup_test_mode"),
    (F, "w->keep : any_driver_there(w);", "w->keep : 0;", "setup_test_mode"),
    (F, "    refused = settled ? NULL : refused_by_windows(w);", "    refused = NULL;", "setup_newer"),
    (F, "    w->targets = w->wanted = 0;\n", "    w->wanted = 0;\n", "setup_screens_windows"),
    # A touch pad's parts stay when its driver changes.
    (F, "role == X86_TPAD || role == X86_UTOUCH ||", "role == X86_UTOUCH ||", "setup_touchpad"),
    # An untried id is not taken with the screens Windows' driver serves.
    (F, "if (k < w->targets || rdc_untried_id(found[i].id) || rdc_apple_id(found[i].id))",
     "if (k < w->targets)", "setup_untried_touch"),
    (F, "        renew &= done;\n", "        renew = 0;\n", "setup_touch"),
    (F, "    if (renew && !renew_parts(w, t->id.id)) {\n        note(", "    if (0) {\n        note(", "setup_touch"),
    # A cut after the new driver and before the parts leaves the old ones.
    (F, "        if (calls[i] == DIF_INSTALLDEVICE && screen)\n            (void)remove_parts(w, screen);", "", "setup_cut_touch"),
    # A bind that was cut in the middle counts as Windows' own.
    (F, "        t->ours = 1;\n    /*", "        ;\n    /*", "setup_cut_touch"),
    # The device on another installation's controller is found anew.
    (F, "(w->others && t->role == X86_HIDI))) {", "0)) {", "setup_i2c"),
    # Its packages are not checked when nothing else is to do.
    (F, "            settled &= done;\n", "", "setup_i2c"),
    # A recorded controller that another driver runs by now is taken from it.
    (F, "        return !t->recorded;\n    return !t->now.unbound &&", "        return !t->recorded;\n    return !t->recorded && !t->now.unbound &&", "setup_i2c"),
    # The driver goes although another installation's device uses it.
    (F, "            keep_service(w, h, &d);", "            ;", "setup_i2c"),
    # A cut before the last removal of the parts is not made good.
    (F, "(w->state != STATE_INSTALLED || !bound_to_ours(w, t));", "!bound_to_ours(w, t);", "setup_cut_touch"),
    (F, "!t->readable || w->state == STATE_REMOVING);", "!t->readable);", "setup_cut_touch"),
    # A single part has no collection number.
    (F, "(part[lstrlenA(name)] == '\\\\' || ", "(", "setup_touch"),
    # The parts of another screen of the kind go too.
    (F, "starts(part, name) && starts(base_name(part), own) &&", "starts(part, name) &&", "setup_touch"),
    # Removed and not found again.
    (F, "        ok &= !w->a.reenumerate(node, 1);", "        ;", "setup_touch"),
    # The image of an x64 package is looked for beside its INF only.
    ("portinf_trust.c", "if (r->arch != ARCH_AMD64 ||", "if (1 ||", "setup_touch"),
    # An installation over programs that go at the next start.
    (F, "(!i && programs_wait(w))", "0", "setup_programs"),
    # A Start menu item that stays is not told.
    (F, "status != PORT_NO_CHANGE && status != PORT_CONFLICT) {", "status == PORT_OK) {", "setup_programs"),
    # The same INF of another installation is taken as ours.
    (F, "        w->others = others_bus(w);", "        w->others = 0;", "setup_i2c_same"),
    (F, "    if (found < 0)\n        found = record_digests(w, X86_I2C, list, NULL);\n    return found != 1;", "    return found != 1;", "setup_fault_i2c_1"),
    # A controller with nothing on it takes the packages of the other one.
    (F, "if ((w->target[i].role == role && !w->target[i].dropped) ||", "if ((0) ||", "setup_i2c_two"),
    # Windows gives the function our service again.
    (F, "        if (i == X86_ROLE_COUNT)\n            ++index;", "        if (1)\n            ++index;", "setup_smbus_none"),
    # The status program stays in the logon list.
    (F, 'ok &= delete_value(w, RUN_KEY, "RdcHidMon");', "", "setup_programs"),
    # The entry in Add or Remove Programs stays.
    (F, "return ok && delete_tree(w, REMOVE_KEY);", "return ok;", "setup_programs"),
    # The x64 worker is not kept for the removal.
    (F, "        if (programs[i].x64 && (programs[i].x64 > 0) != (w->r->arch == ARCH_AMD64))",
     "        if (programs[i].x64)", "setup_programs"),
    # Windows' copy of the driver is still in the cache when the device names it.
    (F, "DIF_INSTALLDEVICE && !flush_disk(w) && ours)", "DIF_INSTALLDEVICE && 0)", "setup_touch"),
    (F, "DIF_INSTALLDEVICE && !flush_disk(w) && ours)", "DIF_INSTALLDEVICE && (flush_disk(w), 0))", "setup_touch"),
    # Windows writes over a driver that another device names.
    (F, "w->state == STATE_INSTALLED || screen_runs_ours(w))) {", "w->state == STATE_INSTALLED)) {",
     "setup_touch"),
    # DIF_INSTALLDEVICE copies again, behind the flush.
    (F, "        params.Flags |= FLAG_NOFILECOPY;\n        if (w->a.inf.set_params",
     "        if (w->a.inf.set_params", "setup_touch"),
    # A bind that was not written out counts as done.
    (F, "    if (!flush_disk(w) || !flush_programs(w) || w->unwritten) {", "    if (0) {", "setup_touch"),
    # The node a removal left stays marked to be set up again.
    (F, "                forget_reinstall(w, &t);", "                (void)0;", "setup_i2c"),
    # The mark goes after any failure, or stays after XP's refusal.
    (F, "if (null_driver(w, &t, &code) || code == NULL_DRIVER_REFUSED)", "if (null_driver(w, &t, &code) || 1)", "setup_i2c"),
    (F, "if (null_driver(w, &t, &code) || code == NULL_DRIVER_REFUSED)", "if (null_driver(w, &t, &code))", "setup_i2c"),
    # A package that stays goes unsaid, and the inventory of a cut upgrade.
    (F, "        w->incomplete = 1;\n        return;", "        return;", "setup_i2c_none"),
    (F, "                w->incomplete = 1;\n                report(", "                report(", "setup_upgrade"),
    # The inventory changes before a 64-bit part that is in use, or the copy
    # that fits goes before the next start.
    (F, "        wait = w->pair_waits && same(", "        wait = 0 && same(", "setup_worker_pair"),
    (F, "ARCH_AMD64 && !w->pair_waits && real_target(", "ARCH_AMD64 && real_target(", "setup_worker_pair"),
    # An INF that the package lacks stops every driver, or its device goes
    # with nothing said.
    (F, "        if (inf) {\n            if (w->missing", "        if (0) {\n            if (w->missing", "setup_missing"),
    (F, "w->missing ? REASON_SOURCE : REASON_EVIDENCE", "REASON_EVIDENCE", "setup_missing"),
    # A driver that the user installed after ours is replaced without a
    # question, the one from before as well, or not after a cut.
    (F, "    if (t->recorded && w->state == STATE_INSTALLING && !t->changed)\n",
     "    if (t->recorded)\n", "setup_maker_later"),
    (F, "    if (t->recorded && w->state == STATE_INSTALLING &&", "    if (t->recorded &&", "setup_maker_later"),
    (F, "    if (t->recorded && w->state == STATE_INSTALLING &&", "    if (t->recorded && w->state == STATE_NONE &&", "setup_maker_later"),
    # A maker's filter beside ours goes without a question, or the question
    # comes again after a cut.
    (F, "        return others_filter(w, t, w->state == STATE_INSTALLING);", "        return 0;", "setup_maker_filter"),
    (F, "        return others_filter(w, t, w->state == STATE_INSTALLING);", "        return others_filter(w, t, 0);", "setup_maker_filter"),
    # It is not recorded, before the question's change or before a removal.
    (F, "t->recorded && t->ours ? record_filters(w, t) :", "t->recorded && t->ours ? 1 :", "setup_maker_filter"),
    (F, "|| !others_filter(w, t, 1) || record_filters(w, t);", "|| 1;", "setup_maker_filter"),
    # A child of the bus whose driver key cannot be read counts as unused.
    (F, "used = found < 0 ? -1 :", "used = found < 0 ? 0 :", "setup_i2c_used"),
    # A package folder without the INF of a USB driver reads as no device, and
    # the result line speaks of a file left alone.
    (F, "for (i = 0; i < X86_ROLE_COUNT && !w->missing; ++i)", "for (i = X86_ROLE_COUNT; i < X86_ROLE_COUNT; ++i)", "setup_missing"),
    (F, "            w->out->explained = 1;\n        }\n        finish(w, EXIT_REFUSED,", "        }\n        finish(w, EXIT_REFUSED,", "setup_missing"),
    # Two lists that Setup reads do not fit together, in the record or on the way back.
    (F, "#define FILTERS (2 * X86_FILTERS)", "#define FILTERS SETUP_DATA", "setup_maker_filters"),
    # An inventory that cannot be read is not kept for the old 64-bit part.
    (F, "(file_digest(to, have) ? !same(want, have) : GetFileAttributesA(to) != (DWORD)-1);",
     "file_digest(to, have) && !same(want, have);", "setup_worker_pair"),
    # The removal brings back the driver from before that one.
    (F, "if ((!t->recorded || (foreign(w, t) &&", "if ((!t->recorded || (0 && foreign(w, t) &&", "setup_maker_later"),
    (F, "        if (same(programs[i].to, NEXT_INVENTORY) && !inventory_changes(w, from))",
     "        if (same(programs[i].to, NEXT_INVENTORY))", "setup_worker_pair"),
    # Flags that cannot be read, or written, go unsaid.
    (F, "        if (error != ERROR_INVALID_DATA)", "        if (0)", "setup_i2c"),
    (F, "            note_error(w, \"Device flags error\", GetLastError());", "            ;", "setup_i2c"),
    # A failed removal still reports success and drops the record.
    (F, "    if (failed) {\n        finish(w, EXIT_FAILED, REASON_EVIDENCE);\n        return;\n    }\n"
     "    w->out->restart = 1;", "    w->out->restart = 1;", "setup_fault"),
    # The removal takes the bus from under another driver that uses it.
    (F, "    int used = w->others ? 0 : bus_used(w, given);", "    int used = 0;", "setup_i2c_used"),
    # A driver that Windows chooses when ours goes is not seen.
    (F, "            if (!j) {\n                count = w->targets;", "            if (0) {\n                count = w->targets;", "setup_i2c_left"),
    # A list of Windows' HID class with NULs behind its end is taken as damaged.
    ("portinf_select.c", "    while (status == PORT_OK && *length > 2 &&", "    while (0 && status == PORT_OK && *length > 2 &&", "setup_touchpad"),
    ("portinf_select.c", "    if (status == PORT_OK && !out[0] && (", "    if (0 && (", "setup_touchpad"),
    ("portinf_select.c", "(*length < 2 || (*length == 2 && !out[1]))", "1", "setup_touchpad"),
    # Another device's unreadable chain hides every pad.
    ("portinf_select.c", "    if (i == p->count)\n        return PORT_OK;\n    status = x86_identity(p->st, id, &p->candidate);",
     "    status = x86_identity(p->st, id, &p->candidate);\n    if (status == PORT_CONFLICT)\n        p->count = 0;\n    if (i >= p->count)\n        return PORT_OK;", "setup_touchpad"),
    # A driver installed since the record is replaced without a question, or lost.
    (F, "w->state == STATE_INSTALLING && !t->changed)", "w->state == STATE_INSTALLING)", "setup_touchpad"),
    (F, "if ((!t->recorded || (foreign(w, t) &&", "if ((!t->recorded || (0 && foreign(w, t) &&", "setup_touchpad"),
    # A maker's driver chosen by hand is not found again, or another model of its INF is taken.
    (F, "if (from == FROM_RECORD && ok != 2) {", "if (0) {", "setup_maker_gone"),
    (F, "if (from == FROM_RECORD && ok != 2) {", "if (from == FROM_RECORD && !ok) {", "setup_maker_gone"),
    # A later driver of the same INF passes for the recorded one.
    (F, "same(now->inf_path, inf) && same(now->section,", "same(now->inf_path, inf) || same(now->section,", "setup_touchpad"),
    # A pad the record knows is taken again whatever serves it now.
    (F, "        if (touch_role(t->role)) {\n            read_target", "        if (t->role == X86_TOUCH) {\n            read_target", "setup_touchpad"),
    # A maker's driver on a pad's collection, or one that cannot be read.
    ("portinf_select.c", "!= PORT_OK || begins(now.inf_path", "!= PORT_OK ? 0 : begins(now.inf_path", "setup_touchpad"),
    ("portinf_select.c", "!makers_part(p->st, id)))))", "1))))", "setup_touchpad"),
    # The parents of a pad behind five hubs do not fit.
    ("portinf_x86.h", "#define X86_CHAIN 1024", "#define X86_CHAIN 260", "setup_touchpad"),
    # A serial port with a debugger on it goes to the reader.
    (F, "!serial_debugger(w, com) && ", "", "setup_serial_refused"),
    # So does the port of a running serial mouse.
    (F, "!serial_mouse(w, com) && ", "", "setup_serial_refused"),
    # The value of before Setup does not come back.
    (F, "!write_text(w, SERIAL_STORE, \"SerialTouch\", prior)", "0", "setup_serial"),
    # The store changes before the record knows the value.
    (F, "           write_text(w, SERIAL_RECORD, \"Pending\", pending) &&\n", "", "setup_cut_serial"),
    # A cut change of port leaves the old value of Setup's behind.
    (F, "(live[0] && same(now, live))", "0", "setup_serial"),
    # A value of the user's set during a cut change is overwritten.
    (F, "(same(now, before) || same(now, after));", "1;", "setup_serial"),
    # A purge takes calibration that was never Setup's.
    (F, "read_value(w, SERIAL_RECORD, \"Owned\", REG_DWORD, &value, sizeof(value), NULL) == 1) {", "1) {",
     "setup_serial"),
    # A later run overwrites a value set by hand.
    (F, "w->serial_write = w->serial_replay = cut;", "w->serial_write = 1;", "setup_serial"),
    # A cut change is never completed.
    (F, "w->serial_write = w->serial_replay = cut;", "w->serial_write = w->serial_replay = 0;", "setup_serial"),
    # A purge takes the calibration of a screen set up before Setup.
    (F, "\"Keep\", REG_DWORD, &value, sizeof(value), NULL) == 0 &&", "\"Keep\", REG_DWORD, &value, sizeof(value), NULL) >= 0 &&", "setup_serial"),
    # A cut /noserial /purge goes on without the purge.
    (F, "w->serial_purge |= off == 2;", "", "setup_serial"),
    # A replay rewrites what may be replaced, so a value set by hand goes.
    (F, "    if (w->serial_replay)\n        return write_text(w, SERIAL_RECORD, \"Port\", w->serial);\n",
     "", "setup_serial"),
    # A cut removal leaves the choice without its port.
    (F, "!serial_leaving(w) || !serial_restore(w)", "!serial_restore(w)", "setup_cut_serial"),
    # A purge takes a calibration made between two choices.
    (F, "if (!had && (found ||", "if (0 && (found ||", "setup_serial"),
    # A removal notes a write to put back over a value the user changed.
    (F, "NULL) != 1 || !same(now, ours))\n        return 1;", "NULL) != 1)\n        return 1;", "setup_serial"),
    # A purge after /noserial takes a calibration made by hand since.
    (F, "    if (!write_value(w, SERIAL_RECORD, \"Keep\", REG_DWORD, &mark, sizeof(mark)))\n        return 0;\n    for",
     "    (void)mark;\n    for", "setup_serial"),
    # A port that left while Windows worked is written.
    (F, "    if (!serial_com(w->serial, com) || !serial_admit(w, com)) {\n        if (w->serial_ask > 0)",
     "    if (!serial_com(w->serial, com)) {\n        if (w->serial_ask > 0)", "setup_serial"),
    # A choice that waits for its port is reported as done.
    (F, "    if (w->serial_waits)", "    if (w->serial_waits && !w->out->restart)", "setup_serial"),
    # A purge takes the calibration of a screen set up by hand between runs.
    (F, "        if (!others && read_value(", "        if (read_value(", "setup_serial"),
    # A value set by hand before a new choice is deleted at the removal.
    (F, "    if (had && found && serial_foreign(w, now) &&", "    if (0 && serial_foreign(w, now) &&", "setup_serial"),
    # A cut run whose port is away is reported as done.
    (F, "(w->state != STATE_INSTALLED || (serial_stored(", "(w->state != STATE_INSTALLED && (serial_stored(",
     "setup_serial"),
    # A value deleted between two choices comes back at the removal.
    (F, "    if (had && !found && !delete_value(", "    if (0 && !delete_value(", "setup_serial"),
    # A change given up still claims its port.
    (F, "(found ? write_text(w, SERIAL_RECORD, \"Port\", text) :", "(found ? 1 :", "setup_serial"),
    # A choice whose write was cut before Port is not seen.
    (F, "    if (serial_pending(w, text, out))\n        return 1;\n", "    (void)text;\n", "setup_serial"),
    # A value set by hand during the driver work is overwritten.
    (F, "if (w->serial_replay && !serial_cut(w, text))", "if (0)", "setup_serial"),
    # A cut removal forgets that it was a purge.
    (F, "w->serial_purge = w->args->request.purge || (w->ui->view && w->ui->view->plan.purge) ||", "w->serial_purge =",
     "setup_serial"),
    # The window of a removal offers boxes again.
    (F, "agreed(w, \"Remove?\\r\\n\", 0)", "agreed(w, \"Remove?\\r\\n\", 1)", "setup_serial"),
    # Clearing the window's box changes nothing.
    (F, "w->serial_ask = had ? -1 : 0;", "w->serial_ask = 0;", "setup_serial_window"),
    # A serial screen gets no calibration item.
    (F, "(1U << X86_HIDI) | SERIAL_ITEM },", "(1U << X86_HIDI) },", "setup_serial"),
    # A cancelled change of port is applied by a later run.
    (F, "if (w->declined)\n            serial_back(w);", "if (w->declined)\n            ;", "setup_serial"),
    # The port is written before the reader is there.
    (F, "!install_programs(w) || !serial_apply(w)", "!serial_apply(w) || !install_programs(w)",
     "setup_serial"),
    # Cancelled after a device had its driver, and the result says nothing changed.
    (F, "w->declined && (w->bound || w->changed)", "0", "setup_declined"),
    # A choice refused during the run is applied by a later one.
    (F, "serial_back(w);\n            return 0;", "return 0;", "setup_serial"),
    # /restore gives back without asking.
    (F, "    if (!agreed(w, \"Give back?\\r\\n\", 0))\n        return;\n", "", "setup_pads"),
    # A device left out is bound all the same.
    (F, "if (!t->ours && (t->shared || !t->recorded || (again && parent_role(t->role))) &&", "if (0 &&", "setup_devices"),
    # A device nobody ticked is taken by a later unattended run.
    (F, "/* Kept with the record, so that an unattended run leaves it too. */\n            leave(w, t->id.id, 1);", "", "setup_devices"),
    # A later run forgets what was left out.
    (F, "!save_left(w) ||\n", "", "setup_devices"),
    # A device that only the record names is shown as installed.
    (F, "    if (!t->recorded || t->ours || !t->readable)\n", "    if (1)\n", "setup_tried"),
    # A first installation forgets a maker's driver that did not come back.
    (F, "back = w->state != STATE_NONE || makers_back(w);", "back = 1;", "setup_owed"),
    # A later removal does not try the maker's driver again.
    (F, "due || nulled || refused ||", "nulled || refused ||", "setup_owed"),
    # A refusal is not saved where it is met.
    (F, "    leave(w, id, 1);\n    if (save_left(w))\n        (void)flush_record(w);\n", "",
     "setup_refusals"),
    # The list is changed before its mark is on the disk.
    (F, " ||\n                      !flush_record(w))) ||", ")) ||", "setup_cut_recorded"),
    # A later unattended run installs a refused device that is recorded.
    (F, "/* A refused one waits, also where it is recorded already. */\n        if (w->unattended", "/* */\n        if (0 && w->unattended", "setup_refusals"),
    # A refusal is kept only after the driver from before is back.
    (F, "first: a cut while it goes back must not lose it. */\n    keep_refusal(w, t->id.id);\n", "first. */\n", "setup_refusals"),
    # After a refusal the maker's filter does not come back.
    (F, "before->upper_present ? (const char *)before->upper : \"\") &&", "\"\") &&", "setup_refusals"),
    # A panel disabled in a hardware profile loses its node.
    (F, "none = none && no_profile_key(w, id, driver);", ";", "setup_untried_keys"),
    # What was written into a panel's keys since the install goes with its node.
    (F, " &&\n                 holds_nothing(w, t->id.id, 1);", ";", "setup_untried_keys"),
    # The ELAN setting waits for the bus driver to run.
    (F, "(void)elan_setting(w, 0, &changed);", "changed = 0;", "setup_elan_once"),
    # A maker's screen can be ticked.
    (F, "if (w->left[i].maker)", "if (0)", "setup_devices"),
    # A driver bound while Setup asks is replaced.
    (F, "if (held) {", "if (0 && held) {", "setup_pads"),
    # A pad passed over stays in the record as installed.
    (F, '|| write_text(w, t->entry, "Instance", "-");', "|| t->entry[0] != 0;", "setup_pads"),
    # Its entry taken out of the numbering.
    (F, '|| write_text(w, t->entry, "Instance", "-");', "|| delete_tree(w, t->entry);", "setup_pads"),
    # One of ours that cannot be read at the change is installed over.
    (F, "return t->readable || (!t->ours && held_elsewhere(w, t));", "return 0;", "setup_pads"),
    # A maker's package on our service is taken.
    (F, "? PAD_RDC_PACKAGE : PAD_KEPT;", "? PAD_RDC_PACKAGE : PAD_TAKEN;", "setup_pads"),
    # rdc-usb-windows' own is left.
    (F, "? PAD_RDC_PACKAGE : PAD_KEPT;", "? PAD_KEPT : PAD_KEPT;", "setup_pads"),
    # Its binding is taken for one of ours that a stop cut short, and is never given back.
    (F, "!(earlier(w, t->id.id, was, &before) && same(before.provider, PAD_PROVIDER))", "1", "setup_pads"),
    # One that came since the plan is taken without its record.
    (F, "read_target(w, t);\n            /* What is recorded", "return 0;\n            /* What is recorded", "setup_pads"),
    # What was ours at the plan speaks for another maker's binding.
    (F, "(t->ours && same_driver(now, t->now.inf_path, &t->now))", "t->ours", "setup_pads"),
    # The driver file is copied before the pad is looked at again.
    (F, "w->pad_service_taken || foreign_sys(w, t->role) ? 1 : came_since(w, t);", "w->pad_service_taken || foreign_sys(w, t->role) ? 1 : 0;", "setup_pads"),
    # A maker's pad on our service gets our file.
    (F, "w->pad_service_taken = 1;", ";", "setup_pads"),
    # rdc-usb-windows' driver is installed with our file in its way.
    (F, "set_aside(w, t->role);\n", "0;\n", "setup_pads"),
    # Our file stays away when theirs did not come.
    (F, "else if (!w->a.move(aside, path, MOVE_REPLACE | MOVE_THROUGH)) {", "else if (0) {", "setup_pads"),
    # A driver that came after the plan is forgotten by a failed first installation.
    (F, "t->maker = 1;", ";", "setup_pads"),
    # A removal leaves an unreadable pad without a word.
    (F, "report(w, \"The present driver could not be read. The device stays as it is\",", "note(w, \"\",", "setup_pads"),
    # A maker's file under our driver's name is written over.
    (F, "w->pad_service_taken || foreign_sys(w, t->role) ? 1", "w->pad_service_taken ? 1", "setup_pads"),
    # An earlier file of ours is taken for a maker's.
    (F, "return at == 2 * (sizeof(name) - 1);", "return 0;", "setup_pads"),
    # The removal deletes a maker's file.
    (F, "if (foreign_sys(w, role)) {\n        note(w, \"Another driver uses it\", path);", "if (0) {\n        note(w, \"Another driver uses it\", path);", "setup_pads"),
    # A pad that was skipped is only in the log.
    (F, "report(w, \"Another driver uses it\", t->id.id);", "note(w, \"Another driver uses it\", t->id.id);", "setup_pads"),
    # A record from before rdc-usb-windows' driver came over ours stays.
    (F, "if (found == PAD_RDC_PACKAGE) {", "if (found == PAD_RDC_PACKAGE && !t->recorded) {", "setup_pads"),
    # One being bound at the removal, with no INF yet, is given back over.
    (F, "service[0] && !same(service, services[t->role]);", "0;", "setup_pads"),
    # A driver bound while the removal asks is given back over.
    (F, "read_target(w, &w->target[i]);\n                if (!w->target[i].ours", "if (!w->target[i].ours", "setup_pads"),
    # A game pad that another driver serves is taken from it.
    (F, "        return PAD_TAKEN;\n    return PAD_KEPT;", "        return PAD_TAKEN;\n    return PAD_TAKEN;", "setup_pads"),
    # A pad on Windows' plain HID driver is left there.
    (F, '(same(now->service, "HidUsb") && stock_inf(now->inf_path)))', "0)", "setup_pads"),
    # A maker's INF on that service is taken for Windows' own.
    (F, ' && stock_inf(now->inf_path)))', "))", "setup_pads"),
    # On 2000 a maker's driver stays.
    (F, "if (t->role == X86_PAD2 || (same", "if (0 || (same", "setup_pads"),
    # A stop while the other package installs leaves no pad driver.
    (F, " && w->a.move(aside, path, MOVE_DELAY) &&\n", " &&\n", "setup_pads"),
    # Our file comes back at the next start over the other package's.
    (F, "w->a.move(aside, path, MOVE_DELAY)", "w->a.move(aside, path, MOVE_REPLACE | MOVE_DELAY)", "setup_pads"),
    # What Windows is to move back is not on the disk before the move.
    (F, "        flush_system(w) &&\n        w->a.move(path", "        w->a.move(path", "setup_pads"),
    # A second run throws our file away that waits beside its name.
    (F, "if (GetFileAttributesA(path) == (DWORD)-1 || (Get", "if ((Get", "setup_pads"),
    # Somebody's file beside the driver is written over.
    (F, " || (GetFileAttributesA(aside) != (DWORD)-1 && !names_us(aside)))\n", ")\n", "setup_pads"),
    # A maker's driver that was never replaced is installed again before its filter returns.
    (F, "    if (!t->readable || t->ours || !same_driver(&t->now, before->inf_path, before) ||\n", "    if (1 ||\n", "setup_maker_later"),
    # The note of the filters goes before they are on the disk.
    (F, " &&\n           flush_system(w);             /* before", ";             /* before", "setup_maker_later"),
    # The filters go before it is looked whether the driver is still there.
    (F, "    note(w, \"Earlier driver\", before->inf_path);\n    /* Where", "    if (!plain_mouse(w, t))\n        return 0;\n    note(w, \"Earlier driver\", before->inf_path);\n    /* Where", "setup_maker_later"),
    # A change of a device row sets the port again.
    (F, "if (c.serial == serial && !lstrcmpA(c.serial_choice, offered))", "if (0)", "setup_serial_window"),
    # A screen ticked again stays left out.
    (F, "leave(w, row->instance, 0);", ";", "setup_devices"),
)
