/* SPDX-License-Identifier: GPL-2.0-or-later */

static void public_result(int ok, const char *name)
{
    check(ok, name);
    if (ok) printf("PASS %s\n", name);
}

static void public_line(const char *name, const char *expected)
{
    int ok = !out.failed && strstr(output, expected) != NULL;
    if (!ok) printf("Expected [%s] in:\n%s\n", expected, output);
    public_result(ok, name);
}

static void test_copied_diagnostics(void)
{
    static const struct {
        const char *name, *input, *expected;
    } cases[] = {
        { "copied mouse class driver", "class driver: Mouse\\0000", "class driver: <private field>" },
        { "copied keyboard class driver", "Driver=\"kEyBoArD\\0001\"", "<private field>" },
        { "copied HID class driver", "Loaded HIDClass\\0003", "<private field>" },
        { "copied System class driver", "Class driver: (System\\0012)", "Class driver: <private field>" },
        { "copied setup driver key label",
          "dvi: Driver key: {4D36E96F-E325-11CE-BFC1-08002BE10318}\\0000", "<private field>" },
        { "copied setup class key label", "Class key = 'Mouse\\0000'", "Class <private field>" },
        { "non-class driver key value stays private", "Driver key: proprietary", "Driver <private field>" },
        { "class driver key with a private tail stays private",
          "Driver key: Mouse\\0000 private.txt", "Driver <private field>" },
        { "copied Net class driver", "Driver = Net\\0004", "Driver = <private field>" },
        { "copied NT class driver", "Class driver: {4D36E96F-E325-11CE-BFC1-08002BE10318}\\0000", "Class driver: <private field>" },
        { "copied NT class registry path",
          "HKLM\\System\\CurrentControlSet\\Control\\Class\\{4d36e96b-e325-11ce-bfc1-08002be10318}\\0001", "<private field>" },
        { "copied BIOS hardware ID", "BIOS\\*PNP0F13\\0000", NULL },
        { "copied PCI IDs", "PCI\\VEN_8086&DEV_7113&CC_0C05, PCI\\CC_0C05", NULL },
        { "copied NT HID hardware ID", "HID\\VID_046D&PID_C077\\7&2b9f0d2&0&0000", NULL },
        { "copied NT ACPI device ID", "ACPI\\PNP0C50\\4&28f1ab23&0", NULL },
        { "copied 9x Enum path", "Enum\\MOUSE\\PS2\\0000", "<private field>" },
        { "copied 9x legacy mouse ID", "MOUSE\\PS2\\0000", "<private field>" },
        { "copied NT Enum path",
          "HKLM\\SYSTEM\\CurrentControlSet\\Enum\\ACPI\\PNP0C50\\4&28f1ab23&0", NULL },
        { "copied ACPI namespace", "ACPI path: \\_SB.PCI0.I2C1.TPD0", "<private field>" },
        { "copied DevLoader and upper filter",
          "PCI controller - System - SMBus - DevLoader: *ntkern - upper filter: mouclass", "<private field>" },
        { "copied serial touch device line",
          "Serial Touchscreen - HIDClass - Serial touch screen - driver: rdctser - status: 0180200A", "<private field>" },
        { "copied serial touch evidence line",
          "Serial touch screen (RDCHID.VXD) - Not started - Why: the platform is absent", "<private field>" },
        { "copied serial mouse device line",
          "Microsoft Serial Mouse - Mouse - class driver: Mouse\\0000 - DevLoader: *vmouse", "<private field>" },
        { "copied serial mouse device line without a class key",
          "Microsoft Serial Mouse - Mouse - driver: sermouse - status: 0180200A", "<private field>" },
        { "copied serial port filter",
          "HID-compliant device - HIDClass - upper filter: SerialFilter - status: 0180200A", "<private field>" },
        { "copied Windows port mapping", "Windows port: PointerClass0 - driver: i8042prt", "<private field>" },
        { "copied NT service group", "i8042prt - Pointer Port - start type: 00000001 - service state: 00000004", "i8042prt <private field>" },
        { "copied native ACPI namespace", "ACPI path: \\_SB_.PCI0.I2C1.TPD0", "<private field>" },
        { "copied USB HID device ID without an instance", "USB\\VID_1234&PID_5678&REV_0100", NULL },
        { "copied serial enumerator ID", "SERENUM\\PNP0F01\\4&1a2b3c4d&0&0000", "<private field>" },
        { "copied 9x serial mouse ID", "MOUSE\\SERIAL\\0000", "<private field>" },
        { "copied 101/102-key keyboard description",
          "Standard 101/102-Key or Microsoft Natural PS/2 Keyboard", "<private field>" },
        { "copied PC/AT keyboard description", "PC/AT Enhanced PS/2 Keyboard (101/102-Key)", "<private field>" },
        { "keyboard-shaped relative path stays private", "PC/AT/private.txt", "<private field>" },
        { "copied driver service", "HID-compliant mouse - Mouse - USB HID - driver: mouhid", "<private field>" },
        { "copied NT file version", "File version: 5.1.0.42", "<private field>" },
        { "copied 9x version", "Version: 4.10.2222", NULL },
        { "copied snapshot heading", "PS/2 protocol state", "<private field>" },
        { "copied snapshot units", "X units/mm: 00000028", "<private field>" },
        { "unknown class name stays private", "Driver: Personal\\0000", "Driver: <private field>" },
        { "unknown class GUID stays private",
          "{80e841ca-1a01-4beb-b41f-1bd467c47c4d}\\0000", "<private field>" },
        { "standalone class GUID stays private",
          "{4d36e96f-e325-11ce-bfc1-08002be10318}", "{4d36e96f-e325-11ce-bfc1-08002be10318}" },
        { "short class index stays private", "Mouse\\000", "<private field>" },
        { "long class index stays private", "Mouse\\00001", "<private field>" },
        { "hex class index stays private", "Mouse\\000A", "<private field>" },
        { "wildcard class path stays private", "Mouse\\0000*private", "<private field>" },
        { "query-like class path stays private", "Mouse\\0000?private", "<private field>" },
        { "class-shaped filename stays private", "Mouse\\0000.txt", "<private field>" },
        { "class stream stays private", "Mouse\\0000:private", "<private field>" },
        { "known class followed by a separate private path",
          "Loaded Mouse\\0000 C:\\Private\\file.txt", "<private field>" },
        { "Proxy field stays private",
          "Proxy: relay.example.invalid:8080", "<private field>" },
        { "Proxy server field stays private",
          "Proxy server: relay.example.invalid", "<private field>" },
        { "HTTP proxy field stays private",
          "HTTP proxy: relay.example.invalid:8080", "<private field>" },
        { "HTTPS proxy field stays private",
          "HTTPS proxy: relay.example.invalid:8080", "<private field>" },
        { "SOCKS proxy field stays private",
          "SOCKS proxy: relay.example.invalid:1080", "<private field>" },
        { "Proxy address field stays private",
          "Proxy address: relay.example.invalid", "<private field>" },
        { "Proxy bypass field stays private",
          "Proxy bypass: local-only", "<private field>" },
        { "ProxyOverride field stays private",
          "ProxyOverride: local-only", "<private field>" },
        { "ProxyEnable field stays private",
          "ProxyEnable: 1", "<private field>" },
        { "ProxyExceptions field stays private",
          "ProxyExceptions: local-only", "<private field>" },
        { "PAC URL field stays private",
          "PAC URL: https://relay.example.invalid/proxy.pac", "<private field>" },
        { "AutoConfigURL field stays private",
          "AutoConfigURL: https://relay.example.invalid/proxy.pac", "<private field>" },
        { "Automatic configuration URL field stays private",
          "Automatic configuration URL: https://relay.example.invalid/proxy.pac", "<private field>" },
        { "Default gateway field stays private",
          "Default gateway: router.example.invalid", "<private field>" },
        { "Gateway address field stays private",
          "Gateway address: router.example.invalid", "<private field>" },
        { "Router field stays private",
          "Router: router.example.invalid", "<private field>" },
        { "DHCP server field stays private",
          "DHCP server: dhcp.example.invalid", "<private field>" },
        { "DHCP Server Address field stays private",
          "DHCP Server Address: dhcp.example.invalid", "<private field>" },
        { "DNS server field stays private",
          "DNS server: dns.example.invalid", "<private field>" },
        { "DNS servers field stays private",
          "DNS servers: dns.example.invalid", "<private field>" },
        { "DNS Server List field stays private",
          "DNS Server List: dns.example.invalid", "<private field>" },
        { "WINS server field stays private",
          "WINS server: wins.example.invalid", "<private field>" },
        { "Primary WINS Server field stays private",
          "Primary WINS Server: wins.example.invalid", "<private field>" },
        { "Domain controller field stays private",
          "Domain controller: dc.example.invalid", "<private field>" },
        { "Logon server field stays private",
          "Logon server: login.example.invalid", "<private field>" },
        { "Workgroup field stays private",
          "Workgroup: local-only", "<private field>" },
        { "RAS phone number field stays private",
          "RAS phone number: 555-0100", "<private field>" },
        { "Dial-up phone number field stays private",
          "Dial-up phone number: 555-0100", "<private field>" },
        { "Access point field stays private",
          "Access point: local-only", "<private field>" },
        { "Mail field stays private",
          "Mail: local-only", "<private field>" },
        { "Mail server field stays private",
          "Mail server: mail.example.invalid", "<private field>" },
        { "Email address field stays private",
          "Email address: local-only", "<private field>" },
        { "SMTP field stays private",
          "SMTP: local-only", "<private field>" },
        { "SMTP server field stays private",
          "SMTP server: smtp.example.invalid", "<private field>" },
        { "POP3 server field stays private",
          "POP3 server: pop.example.invalid", "<private field>" },
        { "IMAP server field stays private",
          "IMAP server: imap.example.invalid", "<private field>" },
        { "NTP server field stays private",
          "NTP server: ntp.example.invalid", "<private field>" },
        { "Time server field stays private",
          "Time server: ntp.example.invalid", "<private field>" },
        { "URL field stays private",
          "URL: https://portal.example.invalid/docs", "<private field>" },
        { "Support URL field stays private",
          "Support URL: https://www." "microsoft.com/", "<private field>" },
        { "Project URL field stays private",
          "Project URL: https://github." "com/Retro-Driver-Consortium/rdc-usb-dos",
          "<private field>" },
        { "User field stays private",
          "User: local-only", "<private field>" },
        { "Logon User Name field stays private",
          "Logon User Name: local-only", "<private field>" },
        { "User account field stays private",
          "User account: local-only", "<private field>" },
        { "Account field stays private",
          "Account: local-only", "<private field>" },
        { "Owner field stays private",
          "Owner: local-only", "<private field>" },
        { "Registered owner field stays private",
          "Registered owner: local-only", "<private field>" },
        { "Organization field stays private",
          "Organization: local-only", "<private field>" },
        { "Organisation field stays private",
          "Organisation: local-only", "<private field>" },
        { "Registered organisation field stays private",
          "Registered organisation: local-only", "<private field>" },
        { "License field stays private",
          "License: local-only", "<private field>" },
        { "Licence number field stays private",
          "Licence number: local-only", "<private field>" },
        { "Machine name field stays private",
          "Machine name: local-only", "<private field>" },
        { "Machine UUID field stays private",
          "Machine UUID: local-only", "<private field>" },
        { "NetBIOS name field stays private",
          "NetBIOS name: local-only", "<private field>" },
        { "Computer ID field stays private",
          "Computer ID: local-only", "<private field>" },
        { "Gateways field stays private",
          "Gateways: local-only", "<private field>" },
        { "Gateway list field stays private",
          "Gateway list: local-only", "<private field>" },
        { "Router address field stays private",
          "Router address: local-only", "<private field>" },
        { "DNS server address field stays private",
          "DNS server address: local-only", "<private field>" },
        { "Name server field stays private",
          "Name server: local-only", "<private field>" },
        { "DhcpNameServer field stays private",
          "DhcpNameServer: local-only", "<private field>" },
        { "WINS servers field stays private",
          "WINS servers: local-only", "<private field>" },
        { "WINS server address field stays private",
          "WINS server address: local-only", "<private field>" },
        { "Access point name field stays private",
          "Access point name: local-only", "<private field>" },
        { "Mail address field stays private",
          "Mail address: local-only", "<private field>" },
        { "Email field stays private",
          "Email: local-only", "<private field>" },
        { "POP3 field stays private",
          "POP3: local-only", "<private field>" },
        { "IMAP field stays private",
          "IMAP: local-only", "<private field>" },
        { "NTP field stays private",
          "NTP: local-only", "<private field>" },
        { "AutoConfigurationURL field stays private",
          "AutoConfigurationURL: https://relay.example.invalid/proxy.pac", "<private field>" },
        { "AutoProxyURL field stays private",
          "AutoProxyURL: https://relay.example.invalid/proxy.pac", "<private field>" },
        { "Registered to field stays private",
          "Registered to: local-only", "<private field>" },
        { "Website field stays private",
          "Website: https://relay.example.invalid/", "<private field>" },
        { "Home page field stays private",
          "Home page: https://relay.example.invalid/", "<private field>" },
        { "proxy assignment with punctuation stays private",
          "HTTP_Proxy = relay.example.invalid:8080", "<private field>" },
        { "proxy sentence stays private",
          "Proxy bypass is local-only", "<private field>" },
        { "indented private proxy continuations stay private",
          "Proxy bypass:\r\n  host = local-only\r\nVersion: 4.10.2222",
          "<private field>\r\n"
          "  <private field>\r\n"
          "Version: 4.10.2222" },
        { "class-like name in a DNS field stays private",
          "DNS domain: Mouse\\0000", "<private field>" },
        { "serial field in device prose stays private",
          "Microsoft Serial Mouse - Mouse - Disk Serial Number: private", "<private field>" },
        { "class path with suffix stays private", "Mouse\\0000\\private.txt", "<private field>" },
        { "class path with slash suffix stays private", "Mouse\\0000/private.txt", "<private field>" },
        { "absolute class-shaped path stays private", "C:\\Mouse\\0000", "<private field>" },
        { "class-like path with spaces stays private", "Private Mouse\\0000", "<private field>" },
        { "unquoted class-shaped filename with spaces stays private",
          "Mouse\\0000 private.txt", "<private field>" },
        { "quoted class-shaped filename with spaces stays private",
          "\"Mouse\\0000 private.txt\"", "<private field>" },
        { "private class-like field stays private", "Password: Mouse\\0000", "<private field>" },
        { "copied USB serial stays private", "Enum\\USB\\VID_046D&PID_C077\\UniqueSerial42",
          "<private field>" }
    };
    unsigned i;
    const char *expected;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        cf_private_setup_text(&out, cases[i].input, strlen(cases[i].input), NULL, 0);
        expected = cases[i].expected ? cases[i].expected : cases[i].input;
        ok = !out.failed && !strcmp(output, expected);
        if (!ok) printf("Copied [%s] produced [%s], expected [%s]\n",
                        cases[i].input, output, expected);
        public_result(ok, cases[i].name);
    }
}

static void audit_copied_output(const char *name)
{
    char original[sizeof(output)];
    char *line, *end;
    int ok = !out.failed;

    strcpy(original, output);
    for (line = original; *line; line = end) {
        unsigned length;

        end = strchr(line, '\n');
        if (!end) end = line + strlen(line);
        else ++end;
        length = (unsigned)(end - line);
        /* Setup's own log in the drive's root is named as it is. */
        if (!strncmp(line, "File: A:\\RDCHINST.LOG\r\n", length) && length == 23) continue;
        reset();
        cf_private_text(&out, line, length, NULL);
        if (out.failed || used != length || memcmp(output, line, used)) {
            printf("%s changed [%.*s] to [%s]\n", name, (int)length, line, output);
            ok = 0;
        }
    }
    public_result(ok, name);
}

static void test_copied_snapshots(void)
{
    static const rdch_u8 id[4] = { 3, 0, 0, 0 };
    static const rdch_u8 query[] = { 1, 2, 0x10, 0, 0xaa, 0xbb };
    static const rdch_u8 registers[12] = { 0x14, 0, 0, 0, 0x10 };
    static const rdch_u8 state[40] = { 4, 0, 0, 0, 1 };
    static const rdch_u8 packets[] = { 3, 8, 1, 0 };
    static const struct rdch_snapshot_block ps2[] = {
        { RDCH_SN_PS2_ID, sizeof(id), id },
        { RDCH_SN_PS2_QUERY, sizeof(query), query },
        { RDCH_SN_PS2_8042, sizeof(registers), registers },
        { RDCH_SN_PS2_STATE, sizeof(state), state },
        { RDCH_SN_PS2_PACKETS, sizeof(packets), packets },
    };
    static const struct rdch_snapshot_block rmi[] = {
        { RDCH_SN_SMB_HOST, sizeof(registers), registers },
        { RDCH_SN_SMB_RMI, sizeof(query), query },
        { RDCH_SN_SMB_REPORTS, sizeof(packets), packets },
    };
    static const struct rdch_snapshot_block elan[] = {
        { RDCH_SN_SMB_ELAN, sizeof(query), query }
    };
    static const struct {
        rdch_u32 function, flags;
        const struct rdch_snapshot_block *blocks;
        unsigned count;
        const char *line, *name;
    } cases[] = {
        { RDCH_FN_PS2, RDCH_SN_F_QUERY_DROPPED, ps2, sizeof(ps2) / sizeof(ps2[0]),
          "X units/mm: 00000000\r\n", "9x decoded PS/2 snapshot copied lines" },
        { RDCH_FN_SMBUS, 0, rmi, sizeof(rmi) / sizeof(rmi[0]),
          "SMBus RMI4 queries\r\n", "9x decoded SMBus RMI4 snapshot copied lines" },
        { RDCH_FN_SMBUS, 0, elan, sizeof(elan) / sizeof(elan[0]),
          "SMBus ELAN queries\r\n", "9x decoded SMBus ELAN snapshot copied lines" }
    };
    struct rdch_snapshot snap = {0};
    rdch_u8 bytes[256];
    unsigned i, n;
    int ok;

    snap.driver = RDCH_DRV_VXD;
    snap.level = RDCH_LEVEL_DIAG;
    pair_test = capture_settings = 1;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        snap.function = cases[i].function;
        snap.flags = cases[i].flags;
        n = rdch_snapshot_write(bytes, sizeof(bytes), &snap, cases[i].blocks, cases[i].count);
        reset();
        ok = n && export_snapshot_pair("A:\\RDC", "A010000A", 0, cases[i].function, 0, bytes, n, NULL, CF_EXPORT_ORDINARY) &&
             strstr(output, cases[i].line);
        check(ok, cases[i].name);
        if (snap.function == RDCH_FN_PS2) {
            struct rdch_snapshot_block block;
            rdch_u32 offset = RDCH_SN_SIZE;
            int reserved = 0;

            while (offset < n && rdch_snapshot_next(&block, bytes, n, &offset) == RDCH_READ_OK)
                if (block.type == RDCH_SN_PS2_8042)
                    reserved = rdch_get32(block.data) == RDCH_UNKNOWN;
            check(ok && !reserved && !strstr(output, "8042 command byte"),
                  "earlier snapshot leaves its source untouched and omits the command byte label");
        }
        if (ok) audit_copied_output(cases[i].name);
    }
    pair_test = capture_settings = 0;
}

static int setup_zip_read(void *context, unsigned member, rdch_u32 offset,
                          void *data, unsigned count)
{
    if (member) return 0;
    memcpy(data, (const char *)context + offset, count);
    return 1;
}

#define RUN_HEAD "---- RDC WinHID Setup run ----\r\n"

/* The report's Setup log section is exactly expected, and it is the last. */
static int setup_section(const char *report, const char *expected)
{
    const char *at = strstr(report, "\r\nSetup log\r\n");
    const char *end = at ? strstr(at, "\r\n\r\nEnd of the report.\r\n") : NULL;
    int ok = end && (unsigned)(end + 2 - (at + 13)) == strlen(expected) &&
             !memcmp(at + 13, expected, strlen(expected));

    if (!ok) printf("Setup log section: [%.400s]\n", at ? at : "");
    return ok;
}

static void setup_report(const char *text, unsigned size, DWORD error)
{
    setup_text = text;
    setup_size = size;
    setup_error = error;
    reset();
    cf_save_report("fixture.txt", "Command line", CREATE_ALWAYS);
}

static void test_setup_saves(const char *family)
{
    static const char log[] =
        RUN_HEAD "Start: an earlier run\r\n"
        RUN_HEAD "Start: switches /yes\r\n"
        "Step: installed for PrivateSetupAccount on PrivateSetupBox\r\n"
        RUN_HEAD "Start: switches /verify /nopause\r\n" "Result: checked\r\n";
    static const char held[] =
        "File: A:\\RDCHINST.LOG\r\n" RUN_HEAD "Start: switches /yes\r\n"
        "Step: installed for <user> on <computer>\r\n"
        RUN_HEAD "Start: switches /verify /nopause\r\n" "Result: checked\r\n";
    static const char nt_log[] = "RDC WinHID Setup\r\nResult 0\r\n"
        "RDC WinHID Setup\r\n---- RDC WinHID Setup run ----\r\nResult 1\r\n";
    static const char newest[] = "\r\n" RUN_HEAD "Result: the newest line\r\n";
    struct cf_zip_entry entry = { "REPORT.TXT", 0, 0, 0 };
    const unsigned member_at = 30 + sizeof("REPORT.TXT") - 1;
    struct cf_private_paths private_paths = app.privacy;
    char folder[CF_PATH], windows[CF_PATH], test[96];
    const char *old_text = setup_text;
    DWORD old_size = setup_size, old_error = setup_error;
    int ok;

    strcpy(windows, app.windows);
    strcpy(app.windows, "A:\\WINNT");
    app.privacy.user = "PrivateSetupAccount";
    app.privacy.computer = "PrivateSetupBox";

    setup_report(log, sizeof(log) - 1, ERROR_SUCCESS);
    sprintf(test, "%s report holds the last Setup run, masked, and names the file", family);
    public_result(setup_section(output, held), test);

    reset();
    quick_real_report = 1;
    cf_quicksave(folder);
    quick_real_report = 0;
    sprintf(test, "%s Quick save REPORT.TXT holds the Setup log", family);
    public_result(folder[0] && setup_section(quick_report_text, held), test);

    entry.size = quick_report_size;
    if (app.vxd) {
        /* 9x Quick save writes a folder. Exercise the ZIP writer with its report. */
        reset();
        cf_zip(&out, &entry, 1, 0x00210000UL, setup_zip_read, quick_report_text);
    }
    ok = used > member_at + entry.size && !memcmp(output + member_at, quick_report_text, entry.size);
    sprintf(test, "ZIP of %s REPORT.TXT holds the Setup log", family);
    if (ok) output[member_at + entry.size] = 0;
    public_result(ok && setup_section(output + member_at, held), test);

    setup_report(log, 0, ERROR_FILE_NOT_FOUND);
    sprintf(test, "%s report says there is no Setup log", family);
    public_result(setup_section(output, "No setup log.\r\n") &&
                  !strstr(strstr(output, "End of the report."), "Setup log"), test);

    setup_report(log, sizeof(log) - 1, ERROR_ACCESS_DENIED);
    sprintf(test, "%s report names a Setup log it may not read and does not count it", family);
    public_result(setup_section(output, "File: A:\\RDCHINST.LOG\r\nSetup log unavailable.\r\n") &&
                  !strstr(strstr(output, "End of the report."), "Setup log"), test);

    setup_report("\r\nthe tail of somebody's file\r\n", 300000UL, ERROR_SUCCESS);
    sprintf(test, "%s report takes nothing from a long file that Setup did not begin", family);
    public_result(setup_section(output, "File: A:\\RDCHINST.LOG\r\nNo setup log.\r\n"), test);

    setup_report(newest, 300000UL, ERROR_SUCCESS);
    sprintf(test, "%s report keeps the newest lines of a long Setup log", family);
    public_result(setup_section(output, "File: A:\\RDCHINST.LOG\r\n" RUN_HEAD
                                "Result: the newest line\r\n"), test);

    if (!app.vxd) {
        setup_temp = 1;
        setup_report(nt_log, sizeof(nt_log) - 1, ERROR_SUCCESS);
        public_result(setup_section(output, "File: A:\\RDCHINST.LOG\r\n"
                                    "RDC WinHID Setup\r\n---- RDC WinHID Setup run ----\r\nResult 1\r\n"
                                    "File: %SystemRoot%\\Temp\\RDCHINST.LOG\r\n"
                                    "RDC WinHID Setup\r\n---- RDC WinHID Setup run ----\r\nResult 1\r\n"),
                      "NT report holds the last run of each Setup log, the newest last");
        setup_temp = 0;
    }

    app.privacy = private_paths;
    strcpy(app.windows, windows);
    setup_text = old_text;
    setup_size = old_size;
    setup_error = old_error;
}

/* What General: Devices of the settings window gets of a device. */
static void collect_viewed(void *context, const struct cf_viewed *v)
{
    (void)context;
    cf_text(&out, v->said ? v->said : v->name);
    cf_text(&out, "\r\n");
}

static void test_public_outputs(void)
{
    static const char *const classes[] = { "Mouse", "Keyboard", "HIDClass", "System" };
    static const char *const refs[] = { "Mouse\\0000", "Keyboard\\0001", "HIDClass\\0003", "System\\0012" };
    static const char *const descriptions[] = {
        "Standard PS/2 Port Mouse", "Standard 101/102-Key or Microsoft Natural PS/2 Keyboard",
        "HID-compliant mouse", "PCI SMBus Controller"
    };
    static const char *const names[] = {
        "9x Mouse inventory class driver", "9x Keyboard inventory class driver",
        "9x HIDClass inventory class driver", "9x System inventory class driver"
    };
    static const char seeded_setup[] =
        "PrivateSetupName PrivateSetupValue\r\n"
        "PrivateSetupFolder PrivateSetupAccount\r\n"
        "12:34:56 setup: opened PCI\\VEN_1234&DEV_5678\r\n";
    unsigned i, finished;
    char expected[96], note[CF_PATH];

    test_copied_diagnostics();
    app.vxd = 1;
    app.os.dwMajorVersion = 4;
    app.os.dwMinorVersion = 10;
    app.os.dwBuildNumber = 2222;
    live_mode = LIVE_PRESENT;
    class_loader = "*ntkern";
    compatible_ids = "PCI\\VEN_8086&DEV_7113,PCI\\CC_0C05";
    compatible_size = strlen(compatible_ids) + 1;
    compatible_type = REG_SZ;
    for (i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i) {
        fixture_class = classes[i];
        fixture_driver = refs[i];
        device_desc = descriptions[i];
        system_device = i == 3;
        reset();
        cf_windows_devices(&out);
        sprintf(expected, " - class driver: %s - upper filter: mouclass - upper filter: moufilter", refs[i]);
        public_line(names[i], expected);
    }
    public_line("9x SMBus controller DevLoader", " - DevLoader: *ntkern\r\n");
    fixture_class = classes[1];
    fixture_driver = refs[1];
    device_desc = descriptions[1];
    system_device = 0;
    reset();
    cf_windows_devices(&out);
    public_line("9x keyboard inventory description", descriptions[1]);

    fixture_class = classes[0];
    fixture_driver = refs[0];
    device_desc = descriptions[0];
    system_device = 0;
    reset();
    app.caps = RDCHCAP_LIST_DEVICES | RDCHCAP_GET_DIAGNOSTICS;
    test_refusal_reply = 2;
    fixture_report_output = 1;
    cf_view_list(collect_viewed, NULL);
    public_result(used && !strstr(output, "class driver") &&
                  !strstr(output, "DevLoader") && !strstr(output, "ACPI path") &&
                  !strstr(output, "PNP id"), "9x Devices page shows names and plain words alone");
    audit_copied_output("9x Devices page copied lines");

    strcpy(app.program, "A:\\RDC");
    fixture_bios = "4.0.0.1 192.0.2.1";
    setup_error = ERROR_SUCCESS;
    report_version = 0x80000a04UL;
    setup_text = seeded_setup;
    setup_size = sizeof(seeded_setup) - 1;
    setting_name = "Options";
    setting_data = "/NOPS2 /NOHIDI /COM1";
    setting_type = REG_SZ;
    setting_size = strlen(setting_data) + 1;
    app.caps |= RDCHCAP_GET_LOG;
    first_log_level = later_log_level = RDCH_LEVEL_NORMAL;
    start_key_error = ERROR_FILE_NOT_FOUND;
    reset();
    cf_save_report("fixture.txt", "Command line", CREATE_ALWAYS);
    public_line("9x report inventory class driver", " - class driver: Mouse\\0000 - upper filter: mouclass");
    public_line("9x report dotted BIOS version and private trailing address",
                "BIOS version: 4.0.0.1 <address or identifier>\r\n");
    public_line("9x report options", "Options = /NOPS2 /NOHIDI /COM1\r\n");
    public_line("9x report refusal PNP ids", "PNP HID: ELAN0001\r\nPNP CID: PNP0C50\r\n");
    audit_copied_output("9x report copied lines");
    test_setup_saves("9x");
    report_version = 0;

    reset();
    command("/settings");
    public_line("9x /settings options", "Options = /NOPS2 /NOHIDI /COM1\r\n");
    audit_copied_output("9x /settings copied lines");

    reset();
    capture_settings = 1;
    snapshot_settings("A:\\RDC", "A010000A", 1, 0, NULL);
    public_line("9x snapshot sidecar options", "Options = /NOPS2 /NOHIDI /COM1\r\n");
    audit_copied_output("9x snapshot sidecar copied lines");

    test_copied_snapshots();

    app.vxd = 0;
    app.os.dwMajorVersion = 5;
    app.os.dwMinorVersion = 1;
    app.os.dwBuildNumber = 2600;
    app.caps = 0;
    test_refusal_reply = 0;
    system_device = 0;
    fixture_class = fixture_driver = class_loader = compatible_ids = device_desc = NULL;
    fixture_nt = 1;
    reset();
    cf_view_list(collect_viewed, NULL);
    sprintf(expected, " - class driver: %s - status: ", nt_driver);
    public_result(used && !strstr(output, "status: ") &&
                  !strstr(output, "upper filter") && !strstr(output, nt_driver),
                  "NT Devices page shows names and plain words alone");
    audit_copied_output("NT Devices page copied lines");

    fixture_bios = "1.2.3.4";
    setting_name = "Ps2MouseRate";
    setting_data = "\144\0\0";
    setting_type = REG_DWORD;
    setting_size = 4;
    mock_driver_key = fixture_file_version = 1;
    driver_image = "System32\\drivers\\platps2.sys";
    driver_image_type = REG_SZ;
    strcpy(app.windows, "A:\\WINNT");
    strcpy(app.system, "A:\\WINNT\\System32");
    reset();
    cf_save_report("fixture.txt", "Command line", CREATE_ALWAYS);
    public_line("NT report inventory class driver", expected);
    public_line("NT report dotted BIOS version", "BIOS version: 1.2.3.4\r\n");
    public_line("NT report file version", "File version: 5.1.0.42\r\n");
    public_line("NT report DWORD setting", "Ps2MouseRate = 100\r\n");
    public_line("NT report refusal ACPI path", "ACPI path: \\_SB_.PCI0.I2C1.TPD0\r\n");
    audit_copied_output("NT report copied lines");
    test_setup_saves("NT");

    reset();
    command("/settings");
    public_line("NT /settings DWORD", "Ps2MouseRate = 100\r\n");
    audit_copied_output("NT /settings copied lines");

    reset();
    capture_settings = 1;
    finished = 0;
    public_result(export_snapshots("A:\\RDC", &finished, note, sizeof(note), CF_EXPORT_ORDINARY) == CF_INCOMPLETE &&
                  finished == 1 && strstr(output, CF_UNAVAILABLE),
                  "NT snapshots report unavailable and save settings");
    public_line("NT snapshot settings sidecar DWORD", "Ps2MouseRate = 100\r\n");
    audit_copied_output("NT snapshot sidecar copied lines");

    app.windows[0] = app.system[0] = 0;
    setting_name = setup_text = fixture_bios = driver_image = NULL;
    setup_size = 0;
    capture_settings = mock_driver_key = fixture_file_version = fixture_report_output = 0;

    fixture_nt = 2;
    reset();
    cf_windows_devices(&out);
    sprintf(expected, " - class driver: %s - status: ", nt_custom_driver);
    public_line("NT inventory keeps the device's installed custom class GUID", expected);

    fixture_nt = 3;
    reset();
    cf_windows_devices(&out);
    public_line("NT inventory withholds an unrelated unknown GUID", " - class driver: <path> - status: ");
    fixture_nt = 0;

    app.os.dwMajorVersion = 4;
    fixture_nt_ports = 1;
    reset();
    cf_view_list(collect_viewed, NULL);
    public_result(strstr(output, "Pointing device") && !strstr(output, "start type") &&
                  !strstr(output, "Windows port"), "NT 4 Devices page names the pointing device");
    audit_copied_output("NT 4 Devices page copied lines");
    fixture_nt_ports = 0;
}
