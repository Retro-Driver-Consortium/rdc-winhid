/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Record 0011 section 7.6.9: serial touch (RDCTSER) and hosted USB touch
 * (Drivers\RDCTOUCH) on NT 3.1 to 4.0. Included by tapply.c. */

static const struct setup_object tser_service = { OBJ_SERVICE, "RDCTSER", "" };
static const struct setup_object smb_service = { OBJ_SERVICE, "RDCSMB", "" };
static const struct setup_object tser_file = { OBJ_FILE, SETUP_TSER_IMAGE, "" };
static const struct setup_object tser_file_b = { OBJ_FILE, SETUP_TSER_IMAGE_B, "" };
static const struct setup_object touch_file = { OBJ_FILE, SETUP_TOUCH_IMAGE, "" };
static const struct setup_object touch_file_b = { OBJ_FILE, SETUP_TOUCH_IMAGE_B, "" };
static const struct setup_object touch_start = { OBJ_VALUE, SETUP_TOUCH_KEY, "Start" };
static const struct setup_object touch_path = { OBJ_VALUE, SETUP_TOUCH_KEY, "ImagePath" };
static const struct setup_object touch_hwids = { OBJ_VALUE, SETUP_TOUCH_KEY, "HardwareIds" };
static const struct setup_object touch_class = { OBJ_VALUE, SETUP_TOUCH_CLASS_KEY, "Class" };
static const struct setup_object pad_file = { OBJ_FILE, SETUP_PAD_IMAGE, "" };
static const struct setup_object pad_file_b = { OBJ_FILE, SETUP_PAD_IMAGE_B, "" };
static const struct setup_object pad_library = { OBJ_FILE, SETUP_PAD_LIBRARY, "" };
static const struct setup_object pad_library_b = { OBJ_FILE, SETUP_PAD_LIBRARY_B, "" };
static const struct setup_object pad_start = { OBJ_VALUE, SETUP_PAD_KEY, "Start" };
static const struct setup_object pad_path = { OBJ_VALUE, SETUP_PAD_KEY, "ImagePath" };
static const struct setup_object pad_joystick = { OBJ_VALUE, SETUP_DRIVERS32, "joystick" };
static const struct setup_object touch_item = {
    OBJ_SHELL, "Program Manager\\RDC WinHID", "Calibrate touch screen"
};
static const char tser_params[] = "Services\\RDCTSER\\Parameters";
static const char touch_params[] = SETUP_TOUCH_KEY "\\Parameters";
static unsigned touch_source_first;
#define TOUCH_ALL_HOSTED (TOUCH_HOSTED_ACTIVATION | TOUCH_PAD_ACTIVATION | TOUCH_TPAD_ACTIVATION)

static void touch_link(const char *com, const char *target, unsigned flags)
{
    struct setup_serial_link *l = &sys.serial_links[sys.serial_link_count++];
    strcpy(l->com, com);
    strcpy(l->target, target);
    l->flags = flags;
}

static void touch_device(const char *device, const char *com)
{
    struct setup_serial_device *d = &sys.serial_devices[sys.serial_device_count++];
    strcpy(d->device, device);
    strcpy(d->com, com);
}

/* Both generation names of a component resolve to the same package row. */
static void touch_sources(unsigned char serial, unsigned char hosted)
{
    static const char *const names[] = {
        SETUP_TSER_IMAGE, SETUP_TSER_IMAGE_B, SETUP_TOUCH_IMAGE, SETUP_TOUCH_IMAGE_B,
        SETUP_PAD_IMAGE, SETUP_PAD_IMAGE_B, SETUP_PAD_LIBRARY, SETUP_PAD_LIBRARY_B,
        SETUP_TPAD_IMAGE, SETUP_TPAD_IMAGE_B
    };
    unsigned i;
    touch_source_first = sys.source_count;
    for (i = 0; i < 10; ++i) {
        struct setup_entry *s = &source[touch_source_first + i];
        memset(s, 0, sizeof(*s));
        s->object.kind = OBJ_FILE;
        strcpy(s->object.name, names[i]);
        s->live = number(i < 2 ? serial : hosted);
        s->live.type = SETUP_BACKUP;
    }
    sys.source_count = touch_source_first + 10;
}

static void touch_rebuild(unsigned char serial, unsigned char hosted)
{
    unsigned i;
    for (i = 0; i < 10; ++i) {
        source[touch_source_first + i].live.bytes[0] = i < 2 ? serial : hosted;
    }
}

static void touch_arrange(unsigned selected)
{
    arrange();
    touch_sources(0x51, 0x61);
    sys.touch_route = 1;
    sys.touch_references_known = 1;
    sys.touch_qualified = TOUCH_ALL_HOSTED;
    sys.hosted_early = sys.hosted_ready = sys.hosted_claims_known = 1;
    /* The Mouclass row returns to its pre-install state on removal. */
    sys.class_restore_safe |= CMP_SERIAL | CMP_HOSTED | CMP_TOUCHPAD;
    sys.pointer_additional |= CMP_HOSTED | CMP_TOUCHPAD;
    sys.serial_known = 1;
    /* These versions prepare their boot token under the Setup lock. */
    ports.restart.prepare_boot = prepared_legacy_boot;
    touch_device("\\Device\\Serial0", "COM1");
    touch_device("\\Device\\Serial1", "COM2");
    touch_link("COM1", "\\Device\\Serial0", SERIAL_CONTROLLER);
    touch_link("COM2", "\\Device\\Serial1", SERIAL_CONTROLLER);
    req.selected = selected;
    strcpy(req.serial, "COM1");
    fake.input_ok = 1;
}

static struct setup_snapshot sz(const char *text)
{
    struct setup_snapshot s;
    memset(&s, 0, sizeof(s));
    s.presence = STATE_PRESENT;
    s.type = SETUP_SZ;
    s.length = (unsigned)strlen(text) + 1;
    memcpy(s.bytes, text, s.length);
    return s;
}

/* Another tool changed a value the recorded install holds. */
static void touch_edit(const char *key, const char *value, const struct setup_snapshot *now)
{
    unsigned i;
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, key) && !strcmp(live[i].object.value, value)) {
            live[i].live = *now;
            return;
        }
    CHECK(0);
}

/* A missing step reads as an empty one, so a planted fault fails a check
 * instead of the fixture. */
static const struct setup_step *got(enum setup_kind kind, const char *name, const char *value,
                                    unsigned from)
{
    static const struct setup_step none;
    const struct setup_step *s = find(kind, name, value, from);
    return s ? s : &none;
}

static unsigned step_index(enum setup_kind kind, const char *name, const char *value)
{
    const struct setup_step *s = find(kind, name, value, 0);
    return s ? s->id : 0;
}

static unsigned blocked_reason(unsigned component, enum setup_reason reason, int pending)
{
    unsigned i, n = 0;
    for (i = 0; i < plan.blocked_count; ++i)
        if (plan.blocked_targets[i].component == component &&
            plan.blocked_targets[i].reason == reason &&
            plan.blocked_targets[i].pending == pending)
            ++n;
    return n;
}

static int component_steps(unsigned component)
{
    unsigned i;
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].component & component)
            return 1;
    return 0;
}

static const char *selector_text(const struct setup_snapshot *s)
{
    unsigned at = 3, field;
    if (s->presence != STATE_PRESENT || s->type != SETUP_SERVICE_DATA)
        return "";
    for (field = 0; field < 2 && at < s->length; ++field)
        at += (unsigned)strlen((const char *)s->bytes + at) + 1;
    return at < s->length ? (const char *)s->bytes + at : "";
}

/* USER BAR: an enabled registration names a present image whose bytes a
 * package generation carries, at every durable step. */
static int touch_bootable(void)
{
    const struct setup_snapshot *config = durable_image(&fake, &tser_service);
    const struct setup_snapshot *start = durable_image(&fake, &touch_start);
    const struct setup_snapshot *path = durable_image(&fake, &touch_path);
    const struct setup_snapshot *image;
    if (config->presence == STATE_PRESENT && config->bytes[0] < 4) {
        const char *named = selector_text(config);
        image = durable_image(&fake, !strcmp(named, "System32\\drivers\\RDCTSERB.SYS") ?
                              &tser_file_b : &tser_file);
        if ((strcmp(named, "System32\\drivers\\RDCTSER.SYS") &&
             strcmp(named, "System32\\drivers\\RDCTSERB.SYS")) ||
            image->presence != STATE_PRESENT || image->type != SETUP_BACKUP)
            return 0;
    }
    {
        const struct setup_snapshot *on = durable_image(&fake, &pad_start);
        const struct setup_snapshot *name = durable_image(&fake, &pad_path);
        if (on->presence == STATE_PRESENT && on->bytes[0] < 4) {
            if (name->presence != STATE_PRESENT)
                return 0;
            image = durable_image(&fake, strstr((const char *)name->bytes, "RDCUPADB") ?
                                  &pad_file_b : &pad_file);
            if (image->presence != STATE_PRESENT || image->type != SETUP_BACKUP)
                return 0;
        }
    }
    if (start->presence == STATE_PRESENT && start->bytes[0] < 4) {
        if (path->presence != STATE_PRESENT)
            return 0;
        image = durable_image(&fake, strstr((const char *)path->bytes, "RDCTOUCB") ?
                              &touch_file_b : &touch_file);
        if (image->presence != STATE_PRESENT || image->type != SETUP_BACKUP)
            return 0;
    }
    return 1;
}

static struct setup_result touch_restarts(struct setup_result r)
{
    unsigned i;
    for (i = 0; i < 4 && r.restart; ++i) {
        CHECK(touch_bootable());
        ports.restart.request(&fake);
        r = next_run(SETUP_INTERACTIVE);
    }
    CHECK(!r.restart);
    return r;
}

/* A virus scanner holding a fresh file open is ordinary: whichever deletion
 * of the undo fails, the keyboard and pointer ports are back first. */
static void undo_held_deletions(void)
{
    static const struct setup_object stock = { OBJ_START, "i8042prt", "" };
    static const struct setup_object ps2 = { OBJ_SERVICE, "RDCPS2", "" };
    static const enum setup_status answers[] = { PORT_PENDING, PORT_FAILURE };
    struct setup_result r;
    unsigned a, n, i, hit = 1, total = 0;
    fixture = "undo with a deletion that fails";
    for (a = 0; a < 2; ++a)
        for (n = 1, hit = 1; hit && n < 32; ++n) {
            touch_arrange(CMP_PS2 | CMP_SERIAL | CMP_HOSTED);
            display();
            CHECK(plan.selected == (CMP_PS2 | CMP_SERIAL | CMP_HOSTED));
            CHECK(start().code == EXIT_RESTART);
            ports.restart.request(&fake);
            fake.input_ok = 0;
            fake.hold_nth = n;
            fake.hold_status = answers[a];
            r = next_run(SETUP_INTERACTIVE);
            for (i = 0; i < 4 && !fake.held_object.name[0] && r.restart; ++i) {
                ports.restart.request(&fake);
                r = next_run(SETUP_INTERACTIVE);
            }
            hit = fake.held_object.name[0] != 0;
            if (!hit)
                break;
            ++total;
            /* What a restart now would load. */
            CHECK(durable_image(&fake, &stock)->bytes[0] == 1);
            CHECK(durable_image(&fake, &ps2)->presence == STATE_ABSENT ||
                  durable_image(&fake, &ps2)->bytes[0] == 4);
            CHECK(durable_image(&fake, &tser_service)->presence == STATE_ABSENT ||
                  durable_image(&fake, &tser_service)->bytes[0] == 4);
            CHECK(durable_image(&fake, &touch_start)->presence == STATE_ABSENT ||
                  durable_image(&fake, &touch_start)->bytes[0] == 4);
            CHECK(r.code != EXIT_DONE);
            /* Released, a later run completes the undo. */
            fake.hold_nth = 0;
            ports.restart.request(&fake);
            r = next_run(SETUP_INTERACTIVE);
            for (i = 0; i < 4 && r.restart; ++i) {
                ports.restart.request(&fake);
                r = next_run(SETUP_INTERACTIVE);
            }
            CHECK(durable_image(&fake, &tser_service)->presence == STATE_ABSENT &&
                  durable_image(&fake, &ps2)->presence == STATE_ABSENT &&
                  durable_image(&fake, &touch_file)->presence == STATE_ABSENT &&
                  durable_image(&fake, &stock)->bytes[0] == 1);
            CHECK(r.undone && !r.restart);
            fake.input_ok = 1;
        }
    printf("undo with a deletion that fails: %u cases\n", total);
    CHECK(total >= 8);
    /* The replaced driver cannot be enabled again: ours stays enabled. */
    fixture = "undo with a stock driver somebody else changed";
    touch_arrange(CMP_PS2);
    display();
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.input_ok = 0;
    for (i = 0; i < fake.count; ++i)
        if (fake.slots[i].object.kind == stock.kind &&
            !strcmp(fake.slots[i].object.name, stock.name)) {
            fake.slots[i].live.bytes[0] = fake.slots[i].durable.bytes[0] = 3;
            break;
        }
    CHECK(i < fake.count);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && durable_image(&fake, &ps2)->bytes[0] == 1);
    fake.input_ok = 1;
}

static void serial_order(void)
{
    const struct setup_step *create, *enable, *boot = NULL;
    unsigned i;
    fixture = "serial install order";
    touch_arrange(CMP_SERIAL);
    sys.os = OS_NT40;
    display();
    CHECK(plan.selected == CMP_SERIAL && plan.result == EXIT_RESTART && !plan.blocked_count);
    create = find(OBJ_SERVICE, "RDCTSER", "", 0);
    enable = create ? find(OBJ_SERVICE, "RDCTSER", "", create->id) : NULL;
    CHECK(create && create->expected.presence == STATE_ABSENT && create->intended.bytes[0] == 4 &&
          !strcmp(selector_text(&create->intended), "System32\\drivers\\RDCTSER.SYS"));
    CHECK(enable && enable->intended.bytes[0] == 1 && enable->ownership &&
          !strcmp(selector_text(&enable->intended), "System32\\drivers\\RDCTSER.SYS"));
    if (!create || !enable)
        return;
    printf("TSER ");
    for (i = 0; i < enable->intended.length; ++i)
        printf("%02x", enable->intended.bytes[i]);
    putchar('\n');
    CHECK(step_index(OBJ_FILE, SETUP_TSER_IMAGE, "") &&
          step_index(OBJ_FILE, SETUP_TSER_IMAGE, "") < create->id);
    CHECK(step_index(OBJ_VALUE, tser_params, "MouseSpeed") > create->id &&
          step_index(OBJ_VALUE, tser_params, "SerialTouch") > step_index(OBJ_VALUE, tser_params, "MouseSpeed") &&
          step_index(OBJ_VALUE, tser_params, "SerialTouch") < enable->id);
    CHECK(!step_index(OBJ_FILE, SETUP_TSER_IMAGE_B, ""));
    for (i = 0; i < plan.count; ++i)
        if (plan.steps[i].action == STEP_RESTART && plan.steps[i].id > enable->id && !boot)
            boot = &plan.steps[i];
    CHECK(boot && (boot->component & CMP_SERIAL) && boot->serial_verify == VERIFY_RDC_SERIAL &&
          boot->inverse_serial_verify == VERIFY_RELEASED_SERIAL &&
          !strcmp(boot->serial_input.name, "\\Device\\Serial0") &&
          !strcmp(boot->serial_input.value, "COM1") && boot->inverse_after <= enable->id);
    CHECK(step_index(OBJ_VALUE, "Services\\Mouclass\\Parameters", "ConnectMultiplePorts") &&
          !step_index(OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts"));
    {
        const struct setup_step *touch = find(OBJ_VALUE, tser_params, "SerialTouch", 0);
        const struct setup_step *device = find(OBJ_VALUE, tser_params, "SerialDevice", 0);
        CHECK(touch && touch->intended.type == SETUP_SZ && !strcmp((const char *)touch->intended.bytes, "COM1"));
        CHECK(device && device->intended.type == SETUP_SZ && device->intended.length == 1);
    }
}

static int touch_install(unsigned selected);

static void serial_long_choice(void)
{
    const struct setup_step *choice;
    fixture = "serial choice longer than its field";
    touch_arrange(CMP_SERIAL);
    strcpy(req.serial, "COM1 38400 pm3000");
    display();
    choice = find(OBJ_VALUE, tser_params, "SerialTouch", 0);
    CHECK(choice && !strcmp((const char *)choice->intended.bytes, "COM1 38400 penmount3000"));
}

static void serial_keyboard_rule(void)
{
    struct setup_snapshot value;
    static const enum setup_os versions[] = { OS_NT31, OS_NT35, OS_NT351, OS_NT40 };
    const struct setup_step *keyboard;
    unsigned i;
    fixture = "serial DisableKeyboard per version";
    CHECK(setup_touch_qualified(OS_NT31) == TOUCH_ALL_HOSTED &&
          setup_touch_qualified(OS_NT35) == TOUCH_ALL_HOSTED &&
          setup_touch_qualified(OS_NT351) == TOUCH_ALL_HOSTED &&
          setup_touch_qualified(OS_NT40) == TOUCH_ALL_HOSTED && !setup_touch_qualified(OS_OTHER));
    for (i = 0; i < 4; ++i) {
        touch_arrange(CMP_SERIAL);
        sys.os = versions[i];
        sys.touch_qualified = setup_touch_qualified(versions[i]);
        display();
        keyboard = find(OBJ_VALUE, tser_params, "DisableKeyboard", 0);
        CHECK(keyboard && keyboard->intended.bytes[0] == 1 &&
              !step_index(OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts"));
        /* A reading flips the version: the keyboard port and its class row. */
        sys.touch_qualified |= TOUCH_SERIAL_KEYBOARD;
        display();
        keyboard = find(OBJ_VALUE, tser_params, "DisableKeyboard", 0);
        CHECK(keyboard && keyboard->intended.bytes[0] == (versions[i] == OS_NT31 ? 1 : 0));
        CHECK(!step_index(OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts") ==
              (versions[i] == OS_NT31));
    }
    /* A retained keyboard stream is not restored on an unproved version. */
    touch_arrange(CMP_SERIAL);
    sys.os = OS_NT31;
    entry(OBJ_VALUE, "Software\\RDC\\WinHid\\Retained\\RDCTSER", "DisableKeyboard",
          number(0))->flags = ENTRY_OWNED;
    live[sys.entry_count - 1].owners = CMP_SERIAL;
    display();
    keyboard = find(OBJ_VALUE, tser_params, "DisableKeyboard", 0);
    CHECK(keyboard && keyboard->intended.bytes[0] == 1 &&
          !step_index(OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts"));
    /* An existing keyboard stream on an unproved version holds the component. */
    CHECK(touch_install(CMP_SERIAL));
    fixture = "serial DisableKeyboard per version";
    req.operation = SETUP_UPGRADE;
    value = number(0);
    touch_edit(tser_params, "DisableKeyboard", &value);
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_CLASS, 0) == 1);
}

static void serial_port_checks(void)
{
    struct setup_snapshot value;
    fixture = "serial port checks";
    touch_arrange(CMP_SERIAL | CMP_SMB);
    sys.serial_links[0].flags |= SERIAL_DEBUGGER;
    display();
    CHECK(plan.selected == CMP_SMB && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1 &&
          !component_steps(CMP_SERIAL));
    /* The debugger reserves the effective port, not the chosen name. */
    CHECK(touch_install(CMP_SERIAL));
    fixture = "serial port checks";
    req.operation = SETUP_UPGRADE;
    sys.serial_links[1].flags |= SERIAL_DEBUGGER;
    value = sz("\\Device\\Serial1");
    touch_edit(tser_params, "SerialDevice", &value);
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1 &&
          !strcmp(plan.blocked_targets[0].object.value, "COM2"));
    sys.serial_links[1].flags &= ~SERIAL_DEBUGGER;
    sys.serial_links[0].flags |= SERIAL_DEBUGGER;
    display();
    CHECK(plan.selected == CMP_SERIAL);
    /* An unmappable SerialDevice. */
    value = sz("\\Device\\Serial7");
    touch_edit(tser_params, "SerialDevice", &value);
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1);
    /* Sermouse with a pointer on the port, then with an unknown controller. */
    touch_arrange(CMP_SERIAL);
    sys.sermouse_enabled = 1;
    sys.serial_links[0].flags |= SERIAL_POINTER;
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1);
    sys.serial_links[0].flags = 0;
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1);
    sys.serial_links[0].flags = SERIAL_CONTROLLER;
    display();
    CHECK(plan.selected == CMP_SERIAL);
    /* Two SERIALCOMM entries with one target, a missing link, no evidence. */
    touch_device("\\Device\\Serial0", "COM3");
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1);
    touch_arrange(CMP_SERIAL);
    strcpy(req.serial, "COM5 9600 auto");
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_SERIAL, 0) == 1);
    strcpy(req.serial, "COM2 9600 auto");
    display();
    CHECK(plan.selected == CMP_SERIAL &&
          !strcmp((const char *)got(OBJ_VALUE, tser_params, "SerialTouch", 0)->intended.bytes,
                  "COM2 9600 auto"));
    sys.serial_known = 0;
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_EVIDENCE, 0) == 1);
    /* An idle service names no port and needs no port evidence. */
    req.serial[0] = 0;
    display();
    CHECK(plan.selected == CMP_SERIAL && !find(OBJ_VALUE, tser_params, "SerialTouch", 0));
}

static void touch_foreign(void)
{
    struct setup_snapshot data;
    fixture = "touch foreign registrations";
    touch_arrange(CMP_SERIAL | CMP_HOSTED);
    memset(&data, 0, sizeof(data));
    data.presence = STATE_PRESENT;
    data.type = SETUP_SERVICE_DATA;
    data.bytes[0] = data.bytes[1] = data.bytes[2] = 1;
    memcpy(data.bytes + 3, "Serial Touch Screen (RDC)\0Pointer Port\0System32\\drivers\\RDCTSER.SYS\0\0", 69);
    data.length = 3 + 69;
    entry(OBJ_SERVICE, "RDCTSER", "", data);
    entry(OBJ_KEY, "Services\\RDCTOUCH", "", number(1));
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_OWNER, 0) == 1 &&
          blocked_reason(CMP_HOSTED, REASON_OWNER, 0) == 1 && !plan.count);
    /* A service key SCM does not list is not adopted, and an unread one is
     * not taken for an absent one. */
    fixture = "serial key without a service";
    touch_arrange(CMP_SERIAL | CMP_SMB);
    sys.serial_key = SERIAL_KEY_PRESENT;
    display();
    CHECK(plan.selected == CMP_SMB && blocked_reason(CMP_SERIAL, REASON_OWNER, 0) == 1 &&
          !strcmp(plan.blocked_targets[0].object.name, SETUP_TSER_KEY) &&
          !component_steps(CMP_SERIAL));
    sys.serial_key = SERIAL_KEY_UNREAD;
    display();
    CHECK(plan.selected == CMP_SMB && blocked_reason(CMP_SERIAL, REASON_EVIDENCE, 0) == 1);
    fixture = "touch foreign registrations";
    touch_arrange(CMP_HOSTED);
    entry(OBJ_KEY, SETUP_TOUCH_KEY, "", number(1));
    display();
    CHECK(!plan.selected && blocked_reason(CMP_HOSTED, REASON_OWNER, 0) == 1);
    /* Another host entry claims a shipped ID. */
    touch_arrange(CMP_HOSTED | CMP_SMB);
    sys.hosted_claim[0].kind = OBJ_KEY;
    strcpy(sys.hosted_claim[0].name, "Services\\WDMHOST\\Drivers\\OTHER");
    display();
    CHECK(plan.selected == CMP_SMB && blocked_reason(CMP_HOSTED, REASON_OWNER, 0) == 1 &&
          !strcmp(plan.blocked_targets[0].object.name, "Services\\WDMHOST\\Drivers\\OTHER"));
}

static void hosted_host_order(void)
{
    /* The host starts after the class drivers looked for their ports. */
    fixture = "hosted touch with a late host";
    touch_arrange(CMP_HOSTED | CMP_SERIAL);
    sys.hosted_early = 0;
    display();
    CHECK(plan.selected == CMP_SERIAL && blocked_reason(CMP_HOSTED, REASON_HOST_ORDER, 0) == 1 &&
          !component_steps(CMP_HOSTED));
    CHECK(setup_host_order_notice(&sys, &plan));
    /* The panel is there and nobody asked for its driver. */
    fixture = "hosted panel with a late host";
    touch_arrange(CMP_SERIAL);
    sys.hosted_early = 0;
    display();
    CHECK(!setup_host_order_notice(&sys, &plan));
    sys.hosted_found = CMP_HOSTED;
    display();
    CHECK(plan.selected == CMP_SERIAL && !plan.blocked_count && !component_steps(CMP_HOSTED) &&
          setup_host_order_notice(&sys, &plan));
    fixture = "hosted touch with an early host";
    touch_arrange(CMP_HOSTED);
    sys.hosted_found = CMP_HOSTED;
    display();
    CHECK(plan.selected == CMP_HOSTED && !setup_host_order_notice(&sys, &plan));
    fixture = "hosted device record";
    CHECK(setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056A#1A2B3C4D&1"));
    CHECK(setup_hosted_device(&sys, &setup_hosted[0], "usb#vid_0430&pid_056a#1"));
    CHECK(!setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056B#1"));
    CHECK(!setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056A"));
    CHECK(!setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056A&MI_00#1"));
    CHECK(!setup_hosted_device(&sys, &setup_hosted[0], "Pci.0.2.0"));
}

static void hosted_prerequisites(void)
{
    const struct setup_step *off, *on, *ids;
    fixture = "hosted prerequisites and binding";
    touch_arrange(CMP_HOSTED | CMP_SERIAL);
    sys.hosted_ready = 0;
    display();
    CHECK(plan.selected == CMP_SERIAL && blocked_reason(CMP_HOSTED, REASON_HOSTED, 0) == 1 &&
          !component_steps(CMP_HOSTED));
    /* A version without its keyboard and pointer reading: activation waits. */
    touch_arrange(CMP_HOSTED | CMP_SERIAL);
    sys.touch_qualified = 0;
    display();
    CHECK(plan.selected == CMP_SERIAL && blocked_reason(CMP_HOSTED, REASON_HOSTED, 1) == 1 &&
          !component_steps(CMP_HOSTED) && plan.result == EXIT_PENDING);
    touch_arrange(CMP_HOSTED);
    sys.os = OS_NT31;
    display();
    CHECK(plan.selected == CMP_HOSTED && !find(OBJ_SERVICE, "RDCTOUCH", "", 0));
    off = find(OBJ_VALUE, SETUP_TOUCH_KEY, "Start", 0);
    on = off ? find(OBJ_VALUE, SETUP_TOUCH_KEY, "Start", off->id) : NULL;
    ids = find(OBJ_VALUE, SETUP_TOUCH_KEY, "HardwareIds", 0);
    CHECK(off && off->intended.bytes[0] == 4 && on && on->intended.bytes[0] == 3 && on->ownership);
    if (!off || !on || !ids)
        return;
    CHECK(step_index(OBJ_FILE, SETUP_TOUCH_IMAGE, "") < off->id &&
          step_index(OBJ_VALUE, SETUP_TOUCH_KEY, "ImagePath") > off->id &&
          ids && ids->id < on->id && step_index(OBJ_VALUE, touch_params, "TouchNative") < on->id);
    /* Mouclass serves the host's pointer port only beside others. */
    CHECK(got(OBJ_VALUE, "Services\\Mouclass\\Parameters", "ConnectMultiplePorts", 0)->owners_after & CMP_HOSTED);
    CHECK(!(got(OBJ_VALUE, "Services\\Kbdclass\\Parameters", "ConnectMultiplePorts", 0)->owners_after & CMP_HOSTED));
    CHECK(ids && ids->intended.type == SETUP_MULTI_SZ &&
          !memcmp(ids->intended.bytes, "USB\\VID_0430&PID_056A\0\0", 23) &&
          ids->intended.length == 23);
    /* An early host loads the driver with the input drivers by its class. */
    CHECK(got(OBJ_VALUE, touch_class.name, "Class", 0)->ownership);
    CHECK(got(OBJ_VALUE, touch_class.name, "Class", 0)->intended.type == SETUP_SZ &&
          !strcmp((const char *)got(OBJ_VALUE, touch_class.name, "Class", 0)->intended.bytes, "HIDClass") &&
          step_index(OBJ_VALUE, touch_class.name, "Class") > off->id &&
          step_index(OBJ_VALUE, touch_class.name, "Class") < on->id);
    CHECK(!strcmp((const char *)got(OBJ_VALUE, SETUP_TOUCH_KEY, "ImagePath", 0)->intended.bytes,
                  "\\SystemRoot\\System32\\drivers\\RDCTOUCH.SYS"));
    CHECK(find(OBJ_VALUE, touch_params, "TouchNativeAuto", 0) &&
          got(OBJ_VALUE, touch_params, "TouchNative", 0)->intended.presence == STATE_PRESENT &&
          got(OBJ_VALUE, touch_params, "TouchNative", 0)->intended.bytes[0] == 0);
}

static int touch_install(unsigned selected)
{
    struct setup_result r;
    touch_arrange(selected);
    display();
    r = start();
    if (r.code != EXIT_RESTART)
        return 0;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    return r.code == EXIT_DONE && installed();
}

static void serial_lifecycle(void)
{
    struct setup_result r;
    struct setup_snapshot now;
    fixture = "serial lifecycle";
    CHECK(touch_install(CMP_SERIAL));
    CHECK(durable_image(&fake, &tser_file)->presence == STATE_PRESENT &&
          durable_image(&fake, &tser_file_b)->presence == STATE_ABSENT);
    CHECK(work.inventory.components == CMP_SERIAL);
    /* Repair with the same image changes nothing. */
    req.operation = SETUP_UPGRADE;
    req.serial[0] = 0;
    display();
    CHECK(!plan.count && plan.result == EXIT_DONE);
    /* Upgrade: the new image goes to the unselected name, the selector flips. */
    fixture = "serial generation flip";
    touch_rebuild(0x52, 0x61);
    display();
    CHECK(plan.selected == CMP_SERIAL && step_index(OBJ_FILE, SETUP_TSER_IMAGE_B, "") &&
          !step_index(OBJ_FILE, SETUP_TSER_IMAGE, ""));
    {
        const struct setup_step *flip = find(OBJ_SERVICE, "RDCTSER", "", 0);
        CHECK(flip && flip->ownership &&
              !strcmp(selector_text(&flip->intended), "System32\\drivers\\RDCTSERB.SYS") &&
              flip->id > step_index(OBJ_FILE, SETUP_TSER_IMAGE_B, ""));
    }
    r = start();
    CHECK(r.code == EXIT_RESTART && touch_bootable());
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    CHECK(!strcmp(selector_text(durable_image(&fake, &tser_service)),
                  "System32\\drivers\\RDCTSERB.SYS"));
    /* The old generation stays owned while a bootable set names it. */
    fixture = "serial generation retention";
    CHECK(durable_image(&fake, &tser_file)->presence == STATE_PRESENT);
    sys.touch_references = TOUCH_REF_TSER | TOUCH_REF_TSER_B;
    display();
    CHECK(!plan.count && plan.result == EXIT_DONE);
    sys.touch_references_known = 0;
    display();
    CHECK(!plan.count);
    sys.touch_references_known = 1;
    /* A second upgrade would stage into the referenced old name: held. */
    touch_rebuild(0x53, 0x61);
    display();
    CHECK(!plan.selected && blocked_reason(CMP_SERIAL, REASON_LOADED, 0) == 1 &&
          !component_steps(CMP_SERIAL));
    touch_rebuild(0x52, 0x61);
    /* Once no set names it, a rerun removes it. */
    sys.touch_references = TOUCH_REF_TSER_B;
    display();
    CHECK(step_index(OBJ_FILE, SETUP_TSER_IMAGE, "") &&
          got(OBJ_FILE, SETUP_TSER_IMAGE, "", 0)->intended.presence == STATE_ABSENT);
    r = start();
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &tser_file)->presence == STATE_ABSENT);
    CHECK(installed());
    /* Removal: Start 4, a restart, then the service and both generations. */
    fixture = "serial removal";
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    CHECK(plan.result == EXIT_RESTART);
    r = start();
    CHECK(r.code == EXIT_RESTART);
    CHECK(ports.services.configuration(&fake, &tser_service, &now) == PORT_OK &&
          now.bytes[0] == 4);
    /* LastKnownGood still names the live generation: the deletion waits. */
    touch_refs_live = TOUCH_REF_TSER_B;
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && durable_image(&fake, &tser_file_b)->presence == STATE_PRESENT);
    touch_refs_live = 0;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE);
    CHECK(durable_image(&fake, &tser_file_b)->presence == STATE_ABSENT &&
          durable_image(&fake, &tser_service)->presence == STATE_ABSENT);
}

static void serial_rollback(void)
{
    struct setup_result r;
    fixture = "serial rollback";
    touch_arrange(CMP_SERIAL);
    display();
    CHECK(start().code == EXIT_RESTART);
    fake.wrong_serial_port = 1;
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && r.restart);
    fake.wrong_serial_port = 0;
    CHECK(touch_bootable());
    r = touch_restarts(r);
    CHECK(durable_image(&fake, &tser_service)->presence == STATE_ABSENT &&
          durable_image(&fake, &tser_file)->presence == STATE_ABSENT);
    /* An upgrade rollback restores the old selector before it removes the
     * staged generation. */
    fixture = "serial upgrade rollback";
    CHECK(touch_install(CMP_SERIAL));
    req.operation = SETUP_UPGRADE;
    req.serial[0] = 0;
    touch_rebuild(0x52, 0x61);
    display();
    CHECK(start().code == EXIT_RESTART);
    fake.wrong_serial_port = 1;
    ports.restart.request(&fake);
    /* A set still names the staged generation: its deletion waits. */
    touch_refs_live = TOUCH_REF_TSER_B;
    r = next_run(SETUP_INTERACTIVE);
    fake.wrong_serial_port = 0;
    CHECK(r.code == EXIT_FAILED && touch_bootable());
    r = touch_restarts(r);
    fixture = "serial upgrade rollback held deletion";
    CHECK(r.code == EXIT_PENDING && durable_image(&fake, &tser_file_b)->presence == STATE_PRESENT &&
          !strcmp(selector_text(durable_image(&fake, &tser_service)),
                  "System32\\drivers\\RDCTSER.SYS"));
    touch_refs_live = 0;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    fixture = "serial upgrade rollback";
    CHECK(!strcmp(selector_text(durable_image(&fake, &tser_service)),
                  "System32\\drivers\\RDCTSER.SYS") &&
          durable_image(&fake, &tser_service)->bytes[0] == 1 &&
          durable_image(&fake, &tser_file)->presence == STATE_PRESENT &&
          durable_image(&fake, &tser_file_b)->presence == STATE_ABSENT);
}

/* The PS/2 driver does not serve while RDCTSER runs: SCM holds the deletion
 * of a running service, so the ports must go back before it is tried. */
static void serial_beside_ps2(void)
{
    static const struct setup_object stock = { OBJ_START, "i8042prt", "" };
    static const struct setup_object ps2 = { OBJ_SERVICE, "RDCPS2", "" };
    struct setup_result r;
    fixture = "serial beside a PS/2 driver that does not serve";
    touch_arrange(CMP_PS2 | CMP_SERIAL);
    display();
    CHECK(plan.selected == (CMP_PS2 | CMP_SERIAL));
    CHECK(start().code == EXIT_RESTART);
    ports.restart.request(&fake);
    fake.input_ok = 0;
    fake.hold_delete = 1;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED && r.restart);
    CHECK(durable_image(&fake, &stock)->bytes[0] == 1 && durable_image(&fake, &ps2)->bytes[0] == 4 &&
          durable_image(&fake, &tser_service)->bytes[0] == 4);
    r = touch_restarts(r);
    CHECK(durable_image(&fake, &tser_service)->presence == STATE_ABSENT &&
          durable_image(&fake, &ps2)->presence == STATE_ABSENT &&
          durable_image(&fake, &stock)->bytes[0] == 1);
    fake.input_ok = 1;
}

/* SCM deletes the whole service key: foreign content under it holds the
 * removal before any change, and the deletion itself in both directions. */
static void serial_foreign_content(void)
{
    struct setup_result r;
    unsigned i;
    fixture = "serial foreign content";
    CHECK(touch_install(CMP_SERIAL));
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    sys.serial_key = SERIAL_KEY_PRESENT | SERIAL_KEY_FOREIGN;
    display();
    CHECK(blocked_reason(CMP_SERIAL, REASON_OWNER, 1) == 1 && !component_steps(CMP_SERIAL) &&
          plan.result == EXIT_PENDING);
    sys.serial_key = SERIAL_KEY_PRESENT;
    display();
    CHECK(!plan.blocked_count && plan.result == EXIT_RESTART);
    /* It appears only after the plan: the deletion waits, then completes. */
    CHECK(start().code == EXIT_RESTART);
    serial_key_foreign = 1;
    sys.serial_key = SERIAL_KEY_PRESENT | SERIAL_KEY_FOREIGN;
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && durable_image(&fake, &tser_service)->presence == STATE_PRESENT &&
          durable_image(&fake, &tser_service)->bytes[0] == 4 && touch_bootable());
    CHECK(!r.restart && r.reason == REASON_OWNER && r.retained &&
          !strcmp(r.retained->name, SETUP_TSER_KEY));
    fixture = "unread serial key named as unread";
    sys.serial_key = SERIAL_KEY_PRESENT | SERIAL_KEY_UNREAD;
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_PENDING && !r.restart && r.reason == REASON_EVIDENCE && !r.retained);
    fixture = "serial foreign content";
    sys.serial_key = SERIAL_KEY_PRESENT;
    serial_key_foreign = 0;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &tser_service)->presence == STATE_ABSENT);
    fixture = "serial foreign content rollback";
    touch_arrange(CMP_SERIAL);
    display();
    CHECK(start().code == EXIT_RESTART);
    fake.wrong_serial_port = serial_key_foreign = 1;
    ports.restart.request(&fake);
    r = next_run(SETUP_INTERACTIVE);
    fake.wrong_serial_port = 0;
    CHECK(r.code == EXIT_FAILED && r.restart);
    sys.serial_key = SERIAL_KEY_PRESENT | SERIAL_KEY_FOREIGN;
    r = touch_restarts(r);
    CHECK(r.code == EXIT_PENDING && durable_image(&fake, &tser_service)->presence == STATE_PRESENT &&
          durable_image(&fake, &tser_service)->bytes[0] == 4 && touch_bootable());
    CHECK(!r.restart && r.reason == REASON_OWNER && r.retained &&
          !strcmp(r.retained->name, SETUP_TSER_KEY));
    fixture = "serial key without a reading in a rollback";
    for (i = 0; i < 2; ++i) {
        sys.serial_key = i ? 0 : SERIAL_KEY_PRESENT | SERIAL_KEY_UNREAD;
        r = next_run(SETUP_INTERACTIVE);
        CHECK(r.code == EXIT_PENDING && !r.restart && r.reason == REASON_EVIDENCE && !r.retained);
    }
    fixture = "serial foreign content rollback";
    sys.serial_key = SERIAL_KEY_PRESENT;
    serial_key_foreign = 0;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(durable_image(&fake, &tser_service)->presence == STATE_ABSENT &&
          durable_image(&fake, &tser_file)->presence == STATE_ABSENT);
}

static void hosted_late_apply(void)
{
    struct setup_result r;
    fixture = "other drivers beside a late host";
    touch_arrange(CMP_HOSTED | CMP_SERIAL | CMP_SMB);
    sys.hosted_early = 0;
    display();
    CHECK(plan.selected == (CMP_SERIAL | CMP_SMB) && plan.blocked == CMP_HOSTED);
    r = start();
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && r.restart);
    r = touch_restarts(r);
    CHECK(durable_image(&fake, &tser_service)->presence == STATE_PRESENT &&
          durable_image(&fake, &tser_service)->bytes[0] == 1 &&
          durable_image(&fake, &smb_service)->presence == STATE_PRESENT &&
          durable_image(&fake, &touch_start)->presence != STATE_PRESENT &&
          durable_image(&fake, &touch_file)->presence != STATE_PRESENT);
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_HOST_ORDER);
    /* An upgrade of the others keeps a driver that is already bound. */
    CHECK(touch_install(CMP_HOSTED | CMP_SERIAL));
    fixture = "other drivers beside a late host";
    req.operation = SETUP_UPGRADE;
    touch_rebuild(0x52, 0x62);
    sys.hosted_early = 0;
    display();
    CHECK(plan.blocked == CMP_HOSTED && plan.count && !component_steps(CMP_HOSTED));
    r = start();
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_PENDING && r.restart);
    r = touch_restarts(r);
    CHECK(durable_image(&fake, &touch_start)->bytes[0] == 3 &&
          !strcmp((const char *)durable_image(&fake, &touch_path)->bytes,
                  "\\SystemRoot\\System32\\drivers\\RDCTOUCH.SYS") &&
          durable_image(&fake, &touch_file)->bytes[0] == 0x61 &&
          durable_image(&fake, &tser_file_b)->presence == STATE_PRESENT &&
          r.code == EXIT_PENDING && r.reason == REASON_HOST_ORDER);
    /* The held driver alone keeps the calibration item, its component and
     * a complete removal. */
    CHECK(touch_install(CMP_HOSTED | CMP_SMB));
    fixture = "held hosted touch keeps its item";
    CHECK(state(&touch_item));
    req.operation = SETUP_UPGRADE;
    touch_rebuild(0x51, 0x62);
    source[1].live.bytes[0] ^= 1;
    sys.hosted_early = 0;
    display();
    CHECK(plan.blocked == CMP_HOSTED && plan.count &&
          !got(OBJ_SHELL, touch_item.name, touch_item.value, 0)->retirement);
    r = touch_restarts(start());
    CHECK(r.code == EXIT_PENDING && r.reason == REASON_HOST_ORDER && state(&touch_item));
    /* Setup's logon run relies on this: the blocked part does not keep the
     * change open. */
    CHECK(setup_closed(&work));
    CHECK(installed() && work.inventory.components == (CMP_HOSTED | CMP_SMB));
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    req.purge = 1;
    display();
    CHECK(!plan.blocked);
    r = touch_restarts(start());
    CHECK(r.code == EXIT_DONE && !state(&touch_item) && installed() && !work.inventory.components &&
          durable_image(&fake, &touch_start)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_file)->presence == STATE_ABSENT);
}

static struct setup_entry *class_reading(void)
{
    unsigned i;
    for (i = 0; i < sys.entry_count; ++i)
        if (!strcmp(live[i].object.name, touch_class.name) && !strcmp(live[i].object.value, "Class"))
            return &live[i];
    return NULL;
}

/* The class decides whether an early host loads the driver in time. */
static void hosted_class(void)
{
    struct setup_result r;
    struct setup_entry *e;
    unsigned i, k;
    fixture = "hosted class lost before the check boot";
    touch_arrange(CMP_HOSTED);
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART);
    for (i = 0; i < fake.count; ++i)
        if (!strcmp(fake.slots[i].object.name, touch_class.name) &&
            !strcmp(fake.slots[i].object.value, "Class"))
            fake.slots[i].live = fake.slots[i].durable = absent;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code != EXIT_DONE);
    /* An upgrade writes neither the class nor, as its own, the image it
     * names, and the check boot reads both. */
    for (k = 0; k < 2; ++k) {
        CHECK(touch_install(CMP_HOSTED));
        fixture = k ? "hosted image lost in an upgrade" : "hosted class lost in an upgrade";
        req.operation = SETUP_UPGRADE;
        touch_rebuild(0x51, 0x62);
        display();
        CHECK(plan.selected == CMP_HOSTED && !step_index(OBJ_VALUE, touch_class.name, "Class"));
        r = start();
        CHECK(r.code == EXIT_RESTART);
        for (i = 0; i < fake.count; ++i)
            if (k ? !strcmp(fake.slots[i].object.name, SETUP_TOUCH_IMAGE_B) :
                    !strcmp(fake.slots[i].object.name, touch_class.name) &&
                    !strcmp(fake.slots[i].object.value, "Class"))
                fake.slots[i].live = fake.slots[i].durable = absent;
        ports.restart.request(&fake);
        r = touch_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_FAILED && r.undone);
        CHECK(durable_image(&fake, &touch_file)->presence == STATE_PRESENT &&
              !strstr((const char *)durable_image(&fake, &touch_path)->bytes, "RDCTOUCB.SYS"));
    }
    fixture = "hosted class repaired";
    CHECK(touch_install(CMP_HOSTED));
    e = class_reading();
    CHECK(e != NULL);
    if (!e)
        return;
    e->live = absent;
    req.operation = SETUP_UPGRADE;
    display();
    CHECK(plan.count && plan.result == EXIT_RESTART && step_index(OBJ_VALUE, touch_class.name, "Class"));
    fixture = "hosted class changed by another program";
    CHECK(touch_install(CMP_HOSTED));
    e = class_reading();
    CHECK(e != NULL);
    if (!e)
        return;
    e->live.bytes[0] ^= 1;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    CHECK(blocked_reason(CMP_HOSTED, REASON_OWNER, 1) == 1 && !component_steps(CMP_HOSTED) &&
          !step_index(OBJ_VALUE, touch_class.name, "Class"));
}

static void hosted_lifecycle(void)
{
    struct setup_result r;
    fixture = "hosted lifecycle";
    CHECK(touch_install(CMP_HOSTED));
    CHECK(durable_image(&fake, &touch_start)->bytes[0] == 3 &&
          durable_image(&fake, &touch_hwids)->type == SETUP_MULTI_SZ);
    req.operation = SETUP_UPGRADE;
    touch_rebuild(0x51, 0x62);
    display();
    CHECK(step_index(OBJ_FILE, SETUP_TOUCH_IMAGE_B, "") &&
          got(OBJ_VALUE, SETUP_TOUCH_KEY, "ImagePath", 0)->ownership);
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    CHECK(strstr((const char *)durable_image(&fake, &touch_path)->bytes, "RDCTOUCB.SYS") != NULL &&
          durable_image(&fake, &touch_file)->presence == STATE_PRESENT);
    /* A changed binding with a flip is held until a separate run. */
    fixture = "hosted value change held";
    sys.touch_references = TOUCH_REF_TOUCH | TOUCH_REF_TOUCH_B;
    touch_rebuild(0x51, 0x63);
    {
        unsigned i;
        for (i = 0; i < sys.entry_count; ++i)
            if (!strcmp(live[i].object.name, touch_hwids.name) &&
                !strcmp(live[i].object.value, "HardwareIds"))
                live[i].live.bytes[0] ^= 1;
    }
    display();
    CHECK(!plan.selected && (blocked_reason(CMP_HOSTED, REASON_HOSTED, 0) +
                             blocked_reason(CMP_HOSTED, REASON_OWNER, 0)) == 1);
    CHECK(installed());
    touch_rebuild(0x51, 0x62);
    fixture = "hosted removal";
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    sys.touch_references = TOUCH_REF_TOUCH_B;
    display();
    CHECK(plan.result == EXIT_RESTART && step_index(OBJ_FILE, SETUP_TOUCH_IMAGE, "") &&
          step_index(OBJ_FILE, SETUP_TOUCH_IMAGE_B, ""));
    /* The entry's own values go before its Start. */
    {
        const struct setup_step *class_step = find(OBJ_VALUE, touch_class.name, "Class", 0);
        const struct setup_step *off = find(OBJ_VALUE, SETUP_TOUCH_KEY, "Start", 0);
        const struct setup_step *gone = off ? find(OBJ_VALUE, SETUP_TOUCH_KEY, "Start", off->id) : NULL;
        CHECK(class_step && gone && class_step->id < gone->id &&
              gone->intended.presence == STATE_ABSENT);
    }
    r = start();
    CHECK(r.code == EXIT_RESTART && durable_image(&fake, &touch_start)->bytes[0] == 4);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &touch_start)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_path)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_class)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_file)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_file_b)->presence == STATE_ABSENT);
}

/* A cut at each edge of every port call during install and during the
 * generation flip: every durable state boots a complete set, and a rerun
 * completes or reverses. */
static void touch_cuts(unsigned selected, int upgrade, unsigned *count)
{
    static unsigned n, limit;
    struct setup_result r;
    for (n = 1;; ++n) {
        if (upgrade) {
            if (!touch_install(selected)) {
                CHECK(0);
                return;
            }
            req.operation = SETUP_UPGRADE;
            req.serial[0] = 0;
            touch_rebuild(0x52, 0x62);
        } else
            touch_arrange(selected);
        display();
        events = 0;
        cut = n;
        if (!setjmp(power)) {
            r = start();
            if (cut) {
                limit = n;
                cut = 0;
                break;
            }
        }
        lose_power();
        /* A power cut is also a restart. */
        CHECK(touch_bootable());
        CHECK(ports.restart.request(&fake) == PORT_OK);
        r = touch_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_DONE || r.code == EXIT_FAILED);
        CHECK(touch_bootable());
        ++*count;
    }
    CHECK(limit > 10);
}

/* The same after the first restart: the run that checks the boot, retires
 * what no set names and closes the journal. */
static void touch_check_cuts(unsigned selected, int upgrade, unsigned *count)
{
    struct setup_result r;
    unsigned n;
    for (n = 1; n < 1000; ++n) {
        if (upgrade) {
            if (!touch_install(selected)) {
                CHECK(0);
                return;
            }
            req.operation = SETUP_UPGRADE;
            req.serial[0] = 0;
            touch_rebuild(0x52, 0x62);
        } else
            touch_arrange(selected);
        display();
        CHECK(start().code == EXIT_RESTART);
        CHECK(ports.restart.request(&fake) == PORT_OK);
        events = 0;
        cut = n;
        if (!setjmp(power)) {
            next_run(SETUP_INTERACTIVE);
            if (cut) {
                cut = 0;
                break;
            }
        }
        lose_power();
        CHECK(touch_bootable());
        CHECK(ports.restart.request(&fake) == PORT_OK);
        r = touch_restarts(next_run(SETUP_INTERACTIVE));
        /* The new set stays, or all of it goes: never a part. */
        CHECK(touch_bootable());
        if (r.code == EXIT_DONE)
            CHECK(installed() && work.inventory.components == selected);
        else
            CHECK(r.code == EXIT_FAILED && r.undone &&
                  work.inventory.components == (upgrade ? selected : 0));
        ++*count;
    }
    CHECK(n > 4 && n < 1000);
}

static void touch_rules(void)
{
    struct setup_touch_set sets[4];
    unsigned i, k;
    int known = 1;
    fixture = "touch all-set reference rule";
    memset(sets, 0, sizeof(sets));
    for (i = 0; i < 4; ++i) {
        for (k = 0; k < 1 + SETUP_HOSTED_COUNT; ++k)
            sets[i].start[k].presence = sets[i].path[k].presence = STATE_ABSENT;
    }
    CHECK(!setup_touch_references(sets, 4, &known) && known);
    /* Current names B disabled; LastKnownGood still names A enabled. */
    sets[0].start[0] = number(4);
    sets[0].path[0] = sz("System32\\drivers\\RDCTSERB.SYS");
    sets[2].start[0] = number(1);
    sets[2].path[0] = sz("System32\\drivers\\RDCTSER.SYS");
    sets[3].start[1] = number(3);
    sets[3].path[1] = sz("\\SystemRoot\\System32\\drivers\\rdctoucb.sys");
    CHECK(setup_touch_references(sets, 4, &known) == (TOUCH_REF_TSER | TOUCH_REF_TOUCH_B) && known);
    sets[3].start[2] = number(3);
    sets[3].path[2] = sz("\\SystemRoot\\System32\\drivers\\rdcupadb.sys");
    CHECK(setup_touch_references(sets, 4, &known) ==
          (TOUCH_REF_TSER | TOUCH_REF_TOUCH_B | TOUCH_REF_PAD_B) && known);
    sets[1].path[1].presence = STATE_UNKNOWN;
    setup_touch_references(sets, 4, &known);
    CHECK(!known);
    fixture = "touch shipped ID claim";
    CHECK(!setup_hosted[0].lists(&sys, "ROOT\\OTHER"));
    CHECK(setup_hosted[0].lists(&sys, "usb\\vid_0430&pid_056a"));
    CHECK(!setup_hosted[0].lists(&sys, "USB\\VID_0430&PID_056A&MI_00") && !setup_hosted[0].lists(&sys, "USB\\VID_0430"));
    CHECK(!setup_hosted[0].lists(&sys, "USB\\VID_1209&PID_0005"));
}

/* The loader picked the failed set, which lacks the new registration:
 * that is the inverse side, and the rerun reverses from the journal. */
static void touch_last_known_good(const struct setup_object *lost, unsigned selected)
{
    struct setup_result r;
    touch_arrange(selected);
    display();
    CHECK(start().code == EXIT_RESTART);
    fake.next_control_set = fake.control_set + 1;
    fake.lkg_object = *lost;
    fake.lkg_value = absent;
    ports.restart.request(&fake);
    CHECK(durable_image(&fake, lost)->presence == STATE_ABSENT && touch_bootable());
    r = next_run(SETUP_INTERACTIVE);
    CHECK(r.code == EXIT_FAILED || r.code == EXIT_DONE);
    r = touch_restarts(r);
    CHECK(touch_bootable() && setup_inspect(&apply, &work, &resume.displayed).code == EXIT_DONE &&
          !resume.displayed.sequence);
    CHECK(durable_image(&fake, &tser_file)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_file)->presence == STATE_ABSENT);
}

/* Record 0037: the game pad's row of the hosted table. */
static void pad_binding(void)
{
    const struct setup_step *off, *on, *ids, *joystick;
    fixture = "game pad binding";
    touch_arrange(CMP_PAD);
    sys.os = OS_NT31;
    display();
    CHECK(plan.selected == CMP_PAD && !find(OBJ_SERVICE, "RDCUPAD", "", 0));
    off = find(OBJ_VALUE, SETUP_PAD_KEY, "Start", 0);
    on = off ? find(OBJ_VALUE, SETUP_PAD_KEY, "Start", off->id) : NULL;
    ids = find(OBJ_VALUE, SETUP_PAD_KEY, "HardwareIds", 0);
    joystick = find(OBJ_VALUE, SETUP_DRIVERS32, "joystick", 0);
    CHECK(off && off->intended.bytes[0] == 4 && on && on->intended.bytes[0] == 3 && on->ownership);
    CHECK(ids && ids->intended.type == SETUP_ID_LIST && ids->intended.length == 32);
    CHECK(joystick && joystick->intended.type == SETUP_SZ &&
          !strcmp((const char *)joystick->intended.bytes, "rdcupjoy.dll"));
    if (!off || !on || !ids || !joystick)
        return;
    CHECK(step_index(OBJ_FILE, SETUP_PAD_IMAGE, "") < off->id && ids->id < on->id &&
          step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") &&
          step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") < joystick->id && joystick->id < on->id);
    CHECK(step_index(OBJ_VALUE, SETUP_PAD_KEY "\\AddReg\\USB#VID_054C&PID_0268", "Class") &&
          step_index(OBJ_VALUE, SETUP_PAD_KEY "\\AddReg\\USB#VID_057E&PID_2009", "Class"));
    CHECK(got(OBJ_VALUE, SETUP_PAD_KEY "\\Parameters", "RdcUsbPadTopUsage", 0)->intended.bytes[0] == 5);
    /* It makes no pointer or keyboard port. */
    CHECK(!step_index(OBJ_VALUE, "Services\\Mouclass\\Parameters", "ConnectMultiplePorts"));
    CHECK(setup_hosted[1].lists(&sys, "usb\\vid_045e&pid_0289") && setup_hosted[1].lists(&sys, "USB\\VID_057E&PID_2009") &&
          !setup_hosted[1].lists(&sys, "USB\\VID_0430&PID_056A") && !setup_hosted[1].lists(&sys, "USB\\VID_045E"));
    CHECK(setup_hosted_device(&sys, &setup_hosted[1], "USB#VID_045E&PID_0289#1"));
    fixture = "game pad foreign joystick driver";
    touch_arrange(CMP_PAD | CMP_HOSTED);
    entry(OBJ_VALUE, SETUP_DRIVERS32, "joystick", sz("vendor.dll"));
    display();
    CHECK(plan.selected == CMP_HOSTED && blocked_reason(CMP_PAD, REASON_OWNER, 0) == 1 &&
          !component_steps(CMP_PAD) && !strcmp(plan.blocked_targets[0].object.value, "joystick"));
    /* A RDCUPJOY.DLL that no record names is not Setup's, whatever is in it. */
    fixture = "game pad foreign library";
    touch_arrange(CMP_PAD | CMP_HOSTED);
    entry(OBJ_FILE, SETUP_PAD_LIBRARY, "", source[touch_source_first + 6].live);
    display();
    CHECK(plan.selected == CMP_HOSTED && blocked_reason(CMP_PAD, REASON_OWNER, 0) == 1 &&
          !component_steps(CMP_PAD));
    fixture = "game pad claimed by another driver";
    touch_arrange(CMP_PAD | CMP_HOSTED);
    sys.hosted_claim[1].kind = OBJ_KEY;
    strcpy(sys.hosted_claim[1].name, "Services\\WDMHOST\\Drivers\\OTHER");
    display();
    CHECK(plan.selected == CMP_HOSTED && blocked_reason(CMP_PAD, REASON_OWNER, 0) == 1);
}

static void host_repair(void)
{
    fixture = "driver host Setup can prepare";
    touch_arrange(CMP_PAD | CMP_HOSTED);
    sys.hosted_early = sys.hosted_ready = 0;
    sys.host_class = 1;
    sys.host_fix = HOST_REGISTER | HOST_EARLY;
    display();
    CHECK(plan.selected == (CMP_PAD | CMP_HOSTED) && setup_host_order_notice(&sys, &plan) == HOST_NOTICE_NONE);
    /* The stand-in comes from rdc-usb-windows, not from this command. */
    sys.host_class = 0;
    display();
    CHECK(!plan.selected && blocked_reason(CMP_PAD, REASON_HOSTED, 0) == 1 &&
          setup_host_order_notice(&sys, &plan) == HOST_NOTICE_USB);
    /* The kit cannot register the host from its installed folder. */
    fixture = "driver host the user has to register";
    touch_arrange(CMP_PAD);
    sys.hosted_early = sys.hosted_ready = 0;
    sys.host_class = sys.host_kit = 1;
    display();
    CHECK(!plan.selected && setup_host_order_notice(&sys, &plan) == HOST_NOTICE_REGISTER);
    sys.host_kit = 0;
    CHECK(setup_host_order_notice(&sys, &plan) == HOST_NOTICE_KIT);
    sys.host_kit = sys.host_present = 1;
    CHECK(setup_host_order_notice(&sys, &plan) == HOST_NOTICE_KIT);
}

/* A program that Windows starts at the logon holds the library while the
 * list names it: the name goes before the restart, the file after it. */
static int library_free(void)
{
    unsigned i;
    for (i = 0; i < plan.count && plan.steps[i].action != STEP_RESTART; ++i)
        ;
    return i < plan.count && step_index(OBJ_VALUE, SETUP_DRIVERS32, "joystick") &&
           step_index(OBJ_VALUE, SETUP_DRIVERS32, "joystick") <= i &&
           step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") > i + 1;
}

static void pad_lifecycle(void)
{
    struct setup_result r;
    fixture = "game pad lifecycle";
    touch_arrange(CMP_PAD);
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    CHECK(durable_image(&fake, &pad_start)->bytes[0] == 3 &&
          durable_image(&fake, &pad_library)->presence == STATE_PRESENT &&
          durable_image(&fake, &pad_joystick)->presence == STATE_PRESENT);
    req.operation = SETUP_UPGRADE;
    touch_rebuild(0x51, 0x62);
    display();
    CHECK(step_index(OBJ_FILE, SETUP_PAD_IMAGE_B, "") && step_index(OBJ_FILE, SETUP_PAD_LIBRARY_B, "") &&
          !step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") &&
          !step_index(OBJ_VALUE, SETUP_PAD_KEY, "HardwareIds"));
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    CHECK(strstr((const char *)durable_image(&fake, &pad_path)->bytes, "RDCUPADB.SYS") != NULL &&
          durable_image(&fake, &pad_library_b)->bytes[0] == 0x62 &&
          durable_image(&fake, &pad_library)->bytes[0] == 0x61 &&
          !strcmp((const char *)durable_image(&fake, &pad_joystick)->bytes, "rdcupjob.dll"));
    /* The next one goes back to the first name; the same file changes none. */
    fixture = "game pad library back to its first name";
    display();
    CHECK(!step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") &&
          !step_index(OBJ_FILE, SETUP_PAD_LIBRARY_B, "") &&
          !step_index(OBJ_VALUE, SETUP_DRIVERS32, "joystick"));
    source[touch_source_first + 6].live.bytes[0] = 0x63;
    source[touch_source_first + 7].live.bytes[0] = 0x63;
    display();
    CHECK(step_index(OBJ_FILE, SETUP_PAD_LIBRARY, "") &&
          !step_index(OBJ_FILE, SETUP_PAD_LIBRARY_B, ""));
    /* The DLL alone: the turn of the line asks for the restart. */
    CHECK(plan.restart);
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed() &&
          durable_image(&fake, &pad_library)->bytes[0] == 0x63 &&
          !strcmp((const char *)durable_image(&fake, &pad_joystick)->bytes, "rdcupjoy.dll"));
    fixture = "game pad removal";
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    CHECK(library_free());
    r = start();
    CHECK(r.code == EXIT_RESTART && durable_image(&fake, &pad_start)->bytes[0] == 4 &&
          durable_image(&fake, &pad_joystick)->presence == STATE_ABSENT);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &pad_start)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_joystick)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_library)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_library_b)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_file)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_file_b)->presence == STATE_ABSENT);
    /* The user takes the removal back before it is through. */
    fixture = "game pad removal taken back";
    CHECK(touch_install(CMP_PAD));
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART && durable_image(&fake, &pad_joystick)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_library)->presence == STATE_PRESENT);
    resume.cancel = 1;
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    resume.cancel = 0;
    CHECK(r.code == EXIT_FAILED && r.reason == REASON_RECOVERY && durable_image(&fake, &pad_start)->bytes[0] == 3 &&
          durable_image(&fake, &pad_joystick)->presence == STATE_PRESENT &&
          !strcmp((const char *)durable_image(&fake, &pad_joystick)->bytes, "rdcupjoy.dll") &&
          durable_image(&fake, &pad_library)->presence == STATE_PRESENT &&
          durable_image(&fake, &pad_file)->presence == STATE_PRESENT);
    /* One hosted driver goes, the other stays. */
    fixture = "game pad removed beside touch";
    CHECK(touch_install(CMP_PAD | CMP_HOSTED));
    req.operation = SETUP_INSTALL;
    req.selected = CMP_HOSTED;
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &pad_start)->presence == STATE_ABSENT &&
          durable_image(&fake, &pad_joystick)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_start)->bytes[0] == 3 &&
          durable_image(&fake, &touch_file)->presence == STATE_PRESENT);
}

/* rdc-winwdm is removed first, and its key takes Setup's entries with it. */
static void host_removed_first(void)
{
    static const char host[] = "Services\\WDMHOST";
    struct setup_result r;
    unsigned again, i;
    for (again = 0; again < 2; ++again) {
        fixture = "driver host removed before Setup's drivers";
        CHECK(touch_install(CMP_PAD | CMP_HOSTED));
        for (i = 0; i < fake.count; ++i)
            if (!strncmp(fake.slots[i].object.name, host, sizeof(host) - 1))
                fake.slots[i].live = fake.slots[i].durable = absent;
        for (i = 0; i < sys.entry_count; ++i)
            if (!strncmp(live[i].object.name, host, sizeof(host) - 1))
                live[i].live = absent;
        if (again) {
            /* rdc-winwdm is back: a repeat binds the drivers again. */
            req.operation = SETUP_UPGRADE;
            display();
            r = start();
            CHECK(r.code == EXIT_RESTART);
            r = touch_restarts(next_run(SETUP_INTERACTIVE));
            CHECK(r.code == EXIT_DONE && installed() &&
                  durable_image(&fake, &pad_start)->bytes[0] == 3 &&
                  durable_image(&fake, &touch_start)->bytes[0] == 3);
        }
        req.operation = SETUP_UNINSTALL;
        req.selected = 0;
        sys.source_ok = 0;
        display();
        CHECK(!plan.blocked_count && library_free());
        r = start();
        if (r.code == EXIT_RESTART)
            r = touch_restarts(next_run(SETUP_INTERACTIVE));
        CHECK(r.code == EXIT_DONE && durable_image(&fake, &pad_file)->presence == STATE_ABSENT &&
              durable_image(&fake, &touch_file)->presence == STATE_ABSENT &&
              durable_image(&fake, &pad_library)->presence == STATE_ABSENT &&
              durable_image(&fake, &pad_joystick)->presence == STATE_ABSENT);
    }
}

/* Record 0034: the touch pad's row. Its IDs are the pads' that were found. */
static void touchpad_found(const char *ids, unsigned length)
{
    memset(&sys.touchpad_ids, 0, sizeof(sys.touchpad_ids));
    sys.touchpad_ids.presence = STATE_PRESENT;
    sys.touchpad_ids.type = SETUP_MULTI_SZ;
    sys.touchpad_ids.length = length;
    memcpy(sys.touchpad_ids.bytes, ids, length);
}

static const char one_pad[] = "USB\\VID_1234&PID_ABCD&MI_01\0";
static const char two_pads[] = "USB\\VID_1234&PID_ABCD&MI_01\0USB\\VID_1234&PID_00FF\0";
#define TPAD_CLASS SETUP_TPAD_KEY "\\AddReg\\USB#VID_1234&PID_ABCD&MI_01"
#define TPAD_CLASS_2 SETUP_TPAD_KEY "\\AddReg\\USB#VID_1234&PID_00FF"

static void touchpad_binding(void)
{
    const struct setup_step *off, *on, *ids, *wheel;
    fixture = "touch pad not found";
    touch_arrange(CMP_TOUCHPAD | CMP_PAD);
    sys.touchpad_ids.presence = STATE_ABSENT;
    display();
    CHECK(plan.selected == CMP_PAD && blocked_reason(CMP_TOUCHPAD, REASON_NO_TOUCHPAD, 0) == 1 &&
          !component_steps(CMP_TOUCHPAD));
    fixture = "touch pad binding";
    touch_arrange(CMP_TOUCHPAD);
    sys.os = OS_NT31;
    touchpad_found(two_pads, sizeof(two_pads));
    display();
    CHECK(plan.selected == CMP_TOUCHPAD && !find(OBJ_SERVICE, "RDCUTPAD", "", 0));
    off = find(OBJ_VALUE, SETUP_TPAD_KEY, "Start", 0);
    on = off ? find(OBJ_VALUE, SETUP_TPAD_KEY, "Start", off->id) : NULL;
    ids = find(OBJ_VALUE, SETUP_TPAD_KEY, "HardwareIds", 0);
    wheel = find(OBJ_VALUE, SETUP_TPAD_KEY "\\Parameters", "HostedWheel", 0);
    CHECK(off && off->intended.bytes[0] == 4 && on && on->intended.bytes[0] == 3 && on->ownership);
    CHECK(ids && ids->intended.type == SETUP_MULTI_SZ && ids->intended.length == sizeof(two_pads) &&
          !memcmp(ids->intended.bytes, two_pads, sizeof(two_pads)));
    CHECK(wheel && wheel->intended.bytes[0] == 1);
    if (!off || !on || !ids)
        return;
    CHECK(step_index(OBJ_FILE, SETUP_TPAD_IMAGE, "") < off->id && ids->id < on->id &&
          step_index(OBJ_VALUE, TPAD_CLASS, "Class") && step_index(OBJ_VALUE, TPAD_CLASS, "Class") < on->id &&
          step_index(OBJ_VALUE, TPAD_CLASS_2, "Class") && step_index(OBJ_VALUE, TPAD_CLASS_2, "Class") < on->id);
    CHECK(setup_hosted_device(&sys, &setup_hosted[2], "USB#VID_1234&PID_00FF#1") &&
          setup_hosted_device(&sys, &setup_hosted[2], "usb#vid_1234&pid_abcd&mi_01#5") &&
          !setup_hosted_device(&sys, &setup_hosted[2], "USB#VID_1234&PID_ABCD&MI_00#5") &&
          !setup_hosted_device(&sys, &setup_hosted[2], "USB#VID_0430&PID_056A#1"));
    fixture = "touch pad claimed by another driver";
    touch_arrange(CMP_TOUCHPAD | CMP_PAD);
    touchpad_found(one_pad, sizeof(one_pad));
    sys.hosted_claim[2].kind = OBJ_KEY;
    strcpy(sys.hosted_claim[2].name, "Services\\WDMHOST\\Drivers\\OTHER");
    display();
    CHECK(plan.selected == CMP_PAD && blocked_reason(CMP_TOUCHPAD, REASON_OWNER, 0) == 1);
}

/* The touch screen's row: the shipped ID, then those of the screens found. */
static void screens_found(void)
{
    static const char found[] = "USB\\VID_1234&PID_ABCD&MI_01\0usb\\vid_0430&pid_056a\0USB\\VID_1234&PID_00FF\0";
    static const char want[] = "USB\\VID_0430&PID_056A\0USB\\VID_1234&PID_ABCD&MI_01\0USB\\VID_1234&PID_00FF\0";
    static const struct setup_object ids_of = { OBJ_VALUE, SETUP_TOUCH_KEY, "HardwareIds" };
    static const struct setup_object class_of = { OBJ_VALUE, SETUP_TOUCH_KEY "\\AddReg\\USB#VID_1234&PID_00FF", "Class" };
    struct setup_result r;
    fixture = "touch screen found";
    touch_arrange(CMP_HOSTED);
    memset(&sys.screen_ids, 0, sizeof(sys.screen_ids));
    sys.screen_ids.presence = STATE_PRESENT;
    sys.screen_ids.type = SETUP_MULTI_SZ;
    sys.screen_ids.length = sizeof(found);
    memcpy(sys.screen_ids.bytes, found, sizeof(found));
    display();
    CHECK(setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_1234&PID_00FF#1") &&
          setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_0430&PID_056A#1") &&
          !setup_hosted_device(&sys, &setup_hosted[0], "USB#VID_1234&PID_00FE#1"));
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    /* One more screen while the image changes: with the next run. */
    fixture = "another touch screen with an upgrade";
    memcpy(sys.screen_ids.bytes + sizeof(found) - 1, "USB\\VID_1234&PID_7777\0", 23);
    sys.screen_ids.length = sizeof(found) + 22;
    req.operation = SETUP_UPGRADE;
    touch_rebuild(0x51, 0x62);
    display();
    CHECK(step_index(OBJ_FILE, SETUP_TOUCH_IMAGE_B, "") && !step_index(OBJ_VALUE, SETUP_TOUCH_KEY, "HardwareIds"));
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed() && durable_image(&fake, &ids_of)->length == sizeof(want) &&
          !memcmp(durable_image(&fake, &ids_of)->bytes, want, sizeof(want)) &&
          durable_image(&fake, &class_of)->presence == STATE_PRESENT &&
          durable_image(&fake, &touch_class)->presence == STATE_PRESENT);
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &ids_of)->presence == STATE_ABSENT &&
          durable_image(&fake, &class_of)->presence == STATE_ABSENT &&
          durable_image(&fake, &touch_class)->presence == STATE_ABSENT);
    memset(&sys.screen_ids, 0, sizeof(sys.screen_ids));
}

static void touchpad_lifecycle(void)
{
    static const struct setup_object start_value_of = { OBJ_VALUE, SETUP_TPAD_KEY, "Start" };
    static const struct setup_object ids_of = { OBJ_VALUE, SETUP_TPAD_KEY, "HardwareIds" };
    static const struct setup_object class_of = { OBJ_VALUE, TPAD_CLASS, "Class" };
    static const struct setup_object second_of = { OBJ_VALUE, TPAD_CLASS_2, "Class" };
    static const struct setup_object image_of[2] = { { OBJ_FILE, SETUP_TPAD_IMAGE, "" },
                                                     { OBJ_FILE, SETUP_TPAD_IMAGE_B, "" } };
    struct setup_result r;
    unsigned i;
    fixture = "touch pad lifecycle";
    touch_arrange(CMP_TOUCHPAD);
    touchpad_found(one_pad, sizeof(one_pad));
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed() && durable_image(&fake, &start_value_of)->bytes[0] == 3 &&
          durable_image(&fake, &class_of)->presence == STATE_PRESENT);
    /* A second pad waits while the image changes, and comes with the next run. */
    fixture = "touch pad upgrade and a second pad";
    req.operation = SETUP_UPGRADE;
    touch_rebuild(0x51, 0x62);
    touchpad_found(two_pads, sizeof(two_pads));
    display();
    CHECK(step_index(OBJ_FILE, SETUP_TPAD_IMAGE_B, "") && !step_index(OBJ_VALUE, SETUP_TPAD_KEY, "HardwareIds") &&
          !step_index(OBJ_VALUE, TPAD_CLASS_2, "Class"));
    r = start();
    CHECK(r.code == EXIT_RESTART);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    req.operation = SETUP_INSTALL;
    display();
    CHECK(step_index(OBJ_VALUE, SETUP_TPAD_KEY, "HardwareIds"));
    r = start();
    r = touch_restarts(r.code == EXIT_RESTART ? next_run(SETUP_INTERACTIVE) : r);
    CHECK(r.code == EXIT_DONE && installed() && durable_image(&fake, &ids_of)->length == sizeof(two_pads) &&
          durable_image(&fake, &second_of)->presence == STATE_PRESENT);
    fixture = "touch pad removal";
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    r = start();
    CHECK(r.code == EXIT_RESTART && durable_image(&fake, &start_value_of)->bytes[0] == 4);
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &start_value_of)->presence == STATE_ABSENT &&
          durable_image(&fake, &ids_of)->presence == STATE_ABSENT &&
          durable_image(&fake, &class_of)->presence == STATE_ABSENT &&
          durable_image(&fake, &second_of)->presence == STATE_ABSENT &&
          durable_image(&fake, &image_of[0])->presence == STATE_ABSENT &&
          durable_image(&fake, &image_of[1])->presence == STATE_ABSENT);
    /* The IDs are gone with rdc-winwdm's key, and nothing of Setup stays. */
    fixture = "driver host removed before the touch pad driver";
    touch_arrange(CMP_TOUCHPAD);
    touchpad_found(one_pad, sizeof(one_pad));
    display();
    r = start();
    r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && installed());
    for (i = 0; i < fake.count; ++i)
        if (!strncmp(fake.slots[i].object.name, "Services\\WDMHOST", 16))
            fake.slots[i].live = fake.slots[i].durable = absent;
    for (i = 0; i < sys.entry_count; ++i)
        if (!strncmp(live[i].object.name, "Services\\WDMHOST", 16))
            live[i].live = absent;
    memset(&sys.touchpad_ids, 0, sizeof(sys.touchpad_ids));
    sys.touchpad_ids.presence = STATE_ABSENT;
    req.operation = SETUP_UNINSTALL;
    req.selected = 0;
    sys.source_ok = 0;
    display();
    CHECK(!plan.blocked_count);
    r = start();
    if (r.code == EXIT_RESTART)
        r = touch_restarts(next_run(SETUP_INTERACTIVE));
    CHECK(r.code == EXIT_DONE && durable_image(&fake, &image_of[0])->presence == STATE_ABSENT);
}

static void legacy_touch(void)
{
    unsigned pad_cuts = 0, pad_flips = 0;
    unsigned serial_cuts = 0, hosted_cuts = 0, flip_cuts = 0, check_cuts = 0;
    touch_rules();
    serial_order();
    serial_keyboard_rule();
    serial_long_choice();
    serial_port_checks();
    touch_foreign();
    hosted_host_order();
    hosted_prerequisites();
    serial_lifecycle();
    serial_rollback();
    serial_beside_ps2();
    undo_held_deletions();
    serial_foreign_content();
    hosted_late_apply();
    hosted_class();
    hosted_lifecycle();
    pad_binding();
    host_repair();
    pad_lifecycle();
    host_removed_first();
    touchpad_binding();
    touchpad_lifecycle();
    screens_found();
    fixture = "game pad last known good";
    touch_last_known_good(&pad_start, CMP_PAD);
    fixture = "game pad install cuts";
    touch_cuts(CMP_PAD, 0, &pad_cuts);
    fixture = "game pad upgrade cuts";
    touch_cuts(CMP_PAD, 1, &pad_flips);
    printf("%u game pad install, %u game pad upgrade power cuts\n", pad_cuts, pad_flips);
    fixture = "serial last known good";
    touch_last_known_good(&tser_service, CMP_SERIAL);
    fixture = "hosted last known good";
    touch_last_known_good(&touch_start, CMP_HOSTED);
    fixture = "serial install cuts";
    touch_cuts(CMP_SERIAL, 0, &serial_cuts);
    fixture = "hosted install cuts";
    touch_cuts(CMP_HOSTED, 0, &hosted_cuts);
    fixture = "generation flip cuts";
    touch_cuts(CMP_SERIAL | CMP_HOSTED, 1, &flip_cuts);
    fixture = "serial check boot cuts";
    touch_check_cuts(CMP_SERIAL, 0, &check_cuts);
    fixture = "hosted check boot cuts";
    touch_check_cuts(CMP_HOSTED, 0, &check_cuts);
    fixture = "flip check boot cuts";
    touch_check_cuts(CMP_SERIAL | CMP_HOSTED, 1, &check_cuts);
    printf("%u serial install, %u hosted install, %u flip, %u check boot power cuts\n",
           serial_cuts, hosted_cuts, flip_cuts, check_cuts);
}
