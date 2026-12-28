/* SPDX-License-Identifier: GPL-2.0-or-later */

/* Drive the report readers without using host setup files or profile settings. */
static DWORD setup_error, profile_error, last_error;
static int truncate_profile, empty_profile;
static LONG start_key_error, start_error;
static DWORD start_type, start_size;
static DWORD first_log_level, later_log_level;
static int mock_nt_levels;
static unsigned test_log_reads, test_flushed_bytes, test_flushed_before_log;
static int test_fail_log;
static DWORD test_refusal_flags;
static int test_refusal_reply;
static unsigned report_file_opens;
static rdch_u32 test_i2c_reason;
static const char setup_file_token = 0;
static unsigned setup_opens;
static DWORD report_version;
static DWORD setup_size, setup_position;
static const char *setup_text;
static const char *setting_name, *setting_data;
static DWORD setting_type, setting_size;
static int setting_user, use_vxd_defaults;
static LONG serial_touch_error;

/* Both RDCMOU.INF and RDCSMBD.INF install these WinHid.Settings values. */
static const struct {
    const char *name;
    DWORD type, size;
    BYTE data[4];
} vxd_defaults[] = {
    { "Options", REG_SZ, 1, { 0 } },
    { "SerialTouch", REG_SZ, 1, { 0 } },
    { "DebugLevel", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "Ps2Poll", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchHoldTime", REG_BINARY, 4, { 0x84, 0x03, 0, 0 } },
    { "TouchTwoFingerTapTime", REG_BINARY, 4, { 0x5e, 0x01, 0, 0 } },
    { "TouchDoubleTapTime", REG_BINARY, 4, { 0xf4, 0x01, 0, 0 } },
    { "TouchTapSlop", REG_BINARY, 4, { 0xe8, 0x03, 0, 0 } },
    { "TouchDoubleTapSlop", REG_BINARY, 4, { 0xc4, 0x09, 0, 0 } },
    { "TouchScrollStep", REG_BINARY, 4, { 0x28, 0x0a, 0, 0 } },
    { "TouchZoomStep", REG_BINARY, 4, { 0x0f, 0, 0, 0 } },
    { "TouchRotation", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchSwapXY", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchInvertX", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchInvertY", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchXMin", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchXMax", REG_BINARY, 4, { 0xff, 0xff, 0, 0 } },
    { "TouchYMin", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchYMax", REG_BINARY, 4, { 0xff, 0xff, 0, 0 } },
    { "TouchHold", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchTwoFingerTap", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchTwoFingerScroll", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchPinchZoom", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchNaturalScroll", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchHorizontalScroll", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchDoubleTapSnap", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchPenHold", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchMultiFinger", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchThreeFingerTap", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
    { "TouchThreeFingerLeft", REG_BINARY, 4, { 0x03, 0, 0, 0 } },
    { "TouchThreeFingerRight", REG_BINARY, 4, { 0x02, 0, 0, 0 } },
    { "TouchThreeFingerUp", REG_BINARY, 4, { 0x04, 0, 0, 0 } },
    { "TouchThreeFingerDown", REG_BINARY, 4, { 0x05, 0, 0, 0 } },
    { "TouchFourFingerTap", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchFourFingerLeft", REG_BINARY, 4, { 0x06, 0, 0, 0 } },
    { "TouchFourFingerRight", REG_BINARY, 4, { 0x07, 0, 0, 0 } },
    { "TouchFourFingerUp", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchFourFingerDown", REG_BINARY, 4, { 0, 0, 0, 0 } },
    { "TouchZoomCtrlHold", REG_BINARY, 4, { 0xdc, 0x05, 0, 0 } },
    { "TouchEnable", REG_BINARY, 4, { 0x01, 0, 0, 0 } },
};
#define VXD_DEFAULTS_COUNT (sizeof(vxd_defaults) / sizeof(vxd_defaults[0]))
static int mock_driver_key;
static LONG mock_driver_key_error;
static const char *driver_image;
static int malformed_image;
static DWORD driver_image_type;
static char version_path[CF_PATH];
static int fixture_file_version;
static int fixture_report_output;
static const BYTE *fixture_smbios;
static unsigned fixture_smbios_size;
static unsigned fixture_smbios_read; /* what the second call returns, 0 for the size */
static int full_fixture, shuffled, wow_fixture, wow_disabled, wow_fail;
static int review_fixture, wow_bad_revert;
static unsigned review_sentinel;
static BYTE native_image[66176];
static DWORD native_image_size;
static void fixture_native_image(void);
static int ordinary_pe;
static unsigned native_image_at;
static int native_image_fixture;
static unsigned wow_opens, wow_reads, fixture_retry;
static BYTE control_id[9], image_id, calibration_root, calibration_key;
static BYTE touch_classes, touch_group, touch_key;
static int damaged_store, bad_terms_store, denied_store, serial_store, deny_other_store;
static int image9x_fixture, stale_image9x, ini_vxd_fixture;
static char image9x_touch[CF_PATH], image9x_vxd[CF_PATH];
static int serial_view_fixture, serial_view_opens, saved_touch_mismatch;
static int abort_step, report_deleted, report_exited;
static int export_case_active, second_live_touch, non_usb_touch, static_vxd_fixture, missing_primary_touch;
static int bare_touch, hosted_store, empty_capture, store_format;
static int shared_touch_class, hosted_store_opens, machine_store, machine_reads, obsolete_reads;
static BYTE machine_usb_key, machine_replacement_key;
static const char i2c_name_canary[] = "I2C_V04F3_P3022_2C_C%5CICAN";
static const char serial_name_canary[] = "SER_COM37_ELO";
static const char long_name_canary[] = "OVERLENGTH-CALIBRATION-CANARY";
static unsigned machine_enum_starts, machine_enums_at_open;
static int machine_usb_race, machine_usb_open, machine_usb_reads, machine_usb_closes;
static int backup_fixture, denied_touch_key, store_fixture;
static int class_properties_key;
static int changing_store, touch_unloaded, live_touch_capture, hash_path_fixture;
static char hashed_path[CF_PATH];
static unsigned store_reads;
static char second_touch_key;
static void fixture_i2c_refusal(struct rdch_refusal *, unsigned, rdch_u32);
static DWORD refused_fixture(BYTE *, DWORD);
static DWORD touch_refused_fixture(BYTE *, DWORD);
static BOOL WINAPI fixture_control(HANDLE, DWORD, LPVOID, DWORD, LPVOID, DWORD,
                                   LPDWORD, LPOVERLAPPED);
static void WINAPI fixture_clock(LPSYSTEMTIME time)
{
    memset(time, 0, sizeof *time);
}
static DWORD WINAPI fixture_ticks(void) { return 420000; }


static const char test_packet[] = "ps2: report 3 bytes: 01 02 03\r\n";
static const char test_log_warning[] =
    "The log level is 2: pointer and touch reports are in the log; this file leaves them out.\r\n";
static const BYTE start_bytes[] = { 0x00, 0x01, 0x02, 0x03, 0x04 };

static LONG WINAPI mock_start_open(HKEY parent, LPCSTR name, DWORD options,
                                   REGSAM access, PHKEY key)
{
    (void)options;
    if (machine_store && parent == HKEY_LOCAL_MACHINE &&
        !strcmp(name, CF_MACHINE_KEY "\\Calibration")) {
        ++machine_reads;
        *key = (HKEY)&calibration_root;
        return ERROR_SUCCESS;
    }
    if (machine_store && parent == (HKEY)&calibration_root &&
        !strcmp(name, "USB_1209_0005_I00_SBINDING-CANARY")) {
        if (machine_usb_race == 1) return ERROR_FILE_NOT_FOUND;
        ++machine_usb_open;
        machine_enums_at_open = machine_enum_starts;
        *key = machine_usb_race == 5 ? (HKEY)&machine_replacement_key : (HKEY)&machine_usb_key;
        return ERROR_SUCCESS;
    }
    if (machine_store && parent == (HKEY)&calibration_root &&
        (!strcmp(name, i2c_name_canary) || !strcmp(name, serial_name_canary))) {
        *key = (HKEY)&calibration_key;
        return ERROR_SUCCESS;
    }
    if (serial_view_fixture &&
        ((parent == HKEY_LOCAL_MACHINE &&
          !strcmp(name, CF_MACHINE_KEY "\\Serial\\Parameters\\Calibration")) ||
         (parent == (HKEY)&calibration_root &&
          !strcmp(name, "USB_1209_0005_I00_SBINDING-CANARY")))) {
        ++serial_view_opens;
        if (!(access & 0x100)) return ERROR_ACCESS_DENIED;
        *key = parent == HKEY_LOCAL_MACHINE ? (HKEY)&calibration_root : (HKEY)&calibration_key;
        return ERROR_SUCCESS;
    }
    if ((hosted_store == 1 && parent == HKEY_LOCAL_MACHINE &&
         !strcmp(name, CF_SERVICES "\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters\\Calibration")) ||
        (hosted_store == 2 && (parent == (HKEY)&second_touch_key || parent == (HKEY)&touch_key) &&
         !strcmp(name, "Parameters\\Calibration"))) {
        ++hosted_store_opens;
        *key = (HKEY)&calibration_root;
        return ERROR_SUCCESS;
    }
    if (image9x_fixture) {
        if (parent == HKEY_DYN_DATA && !strcmp(name, "Config Manager\\Enum")) *key = (HKEY)LIVE_ROOT;
        else if (parent == (HKEY)LIVE_ROOT && !strcmp(name, "00000001")) *key = (HKEY)LIVE_NODE;
        else if (parent == (HKEY)LIVE_ROOT && !strcmp(name, "00000002")) *key = (HKEY)0x532;
        else if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, "PCI\\VID_3333&PID_5555\\PRIVATE"))
            *key = (HKEY)ENUM_INSTANCE;
        else if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, "Enum\\PCI\\VID_3333&PID_5555\\PRIVATE"))
            *key = (HKEY)ENUM_INSTANCE;
        else if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, "Enum\\HID\\VID_3333&PID_5555\\PRIVATE"))
            *key = (HKEY)0x533;
        else if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, CF_SERVICES "\\Class\\HIDClass\\0001"))
            *key = (HKEY)&touch_key;
        else if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, "Enum\\USB\\VID_3333&PID_5555\\PRIVATE"))
            *key = (HKEY)ENUM_INSTANCE;
        else if (parent == HKEY_LOCAL_MACHINE && !strcmp(name, CF_SERVICES "\\Class\\HIDClass\\0002"))
            *key = (HKEY)&second_touch_key;
        else goto ordinary;
        return ERROR_SUCCESS;
    }
ordinary:
    if (full_fixture && parent == HKEY_LOCAL_MACHINE &&
        (!strcmp(name, "System\\CurrentControlSet\\Control\\Class") ||
         (image9x_fixture && !strcmp(name, CF_SERVICES "\\Class")))) {
        *key = (HKEY)&touch_classes;
        return ERROR_SUCCESS;
    }
    if (full_fixture && parent == (HKEY)&touch_classes && !strcmp(name, "HIDClass")) {
        *key = (HKEY)&touch_group;
        return ERROR_SUCCESS;
    }
    if (class_properties_key && parent == (HKEY)&touch_group && !strcmp(name, "Properties"))
        return ERROR_ACCESS_DENIED;
    if (full_fixture && parent == (HKEY)&touch_group && !strcmp(name, "0001")) {
        if (denied_touch_key) return ERROR_ACCESS_DENIED;
        *key = (HKEY)&touch_key;
        return ERROR_SUCCESS;
    }
    if (full_fixture && (review_fixture == 6 || image9x_fixture) && parent == (HKEY)&touch_group &&
        !strcmp(name, "0002")) {
        *key = (HKEY)&second_touch_key;
        return ERROR_SUCCESS;
    }
    if (full_fixture && parent == (HKEY)&calibration_root &&
        !strcmp(name, "USB_1209_0005_I00_SBINDING-CANARY")) {
        *key = (HKEY)&calibration_key;
        return ERROR_SUCCESS;
    }
    if (fixture_bios && parent == HKEY_LOCAL_MACHINE &&
        !strcmp(name, "HARDWARE\\DESCRIPTION\\System\\BIOS")) {
        *key = FIXTURE_BIOS_KEY;
        return ERROR_SUCCESS;
    }
    if (fixture_legacy_bios && parent == HKEY_LOCAL_MACHINE &&
        !strcmp(name, "HARDWARE\\DESCRIPTION\\System")) {
        *key = FIXTURE_LEGACY_BIOS_KEY;
        return ERROR_SUCCESS;
    }
    if (use_vxd_defaults && parent == HKEY_LOCAL_MACHINE && !strcmp(name, CF_MACHINE_KEY)) {
        *key = (HKEY)CLASS_KEY;
        return ERROR_SUCCESS;
    }
    if (setting_name && parent == (setting_user ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE) &&
        !strcmp(name, CF_MACHINE_KEY)) {
        *key = (HKEY)CLASS_KEY;
        return ERROR_SUCCESS;
    }
    if (parent != HKEY_LOCAL_MACHINE || strcmp(name, CF_SERVICES "\\VxD\\RDCHID"))
        return ERROR_FILE_NOT_FOUND;
    if (start_key_error != ERROR_SUCCESS) return start_key_error;
    *key = (HKEY)CLASS_KEY;
    return ERROR_SUCCESS;
}

static LONG WINAPI mock_start_query(HKEY key, LPCSTR name, LPDWORD reserved,
                                    LPDWORD type, LPBYTE data, LPDWORD size)
{
    unsigned i;
    if (image9x_fixture) {
        const char *entry = NULL;
        if (key == (HKEY)LIVE_NODE && !strcmp(name, "HardWareKey"))
            entry = non_usb_touch ? "PCI\\VID_3333&PID_5555\\PRIVATE" : "USB\\VID_3333&PID_5555\\PRIVATE";
        if (key == (HKEY)0x532 && !strcmp(name, "HardWareKey")) entry = "HID\\VID_3333&PID_5555\\PRIVATE";
        if (key == (HKEY)0x533 && !strcmp(name, "Driver"))
            entry = shared_touch_class ? "HIDClass\\0002" : "HIDClass\\0001";
        if (key == (HKEY)CLASS_KEY && static_vxd_fixture && !strcmp(name, "StaticVxD"))
            entry = "A:\\WINNT\\registered\\rdchid.vxd";
        if (key == (HKEY)ENUM_INSTANCE && !strcmp(name, "Driver")) entry = "HIDClass\\0002";
        if (!strcmp(name, "NTMPDriver")) {
            if (key == (HKEY)&touch_key) entry = bare_touch ? "RDCTOUCH.SYS" : "A:\\WINNT\\stale\\rdctouch.sys";
            if (key == (HKEY)&second_touch_key) entry = bare_touch ? "RDCTOUCH.SYS" : "A:\\WINNT\\active\\rdctouch.sys";
        }
        if (!strcmp(name, "DevLoader")) {
            if (key == (HKEY)&touch_key) entry = "A:\\WINNT\\stale\\rdchid.vxd";
            if (!ini_vxd_fixture && key == (HKEY)&second_touch_key) entry = "A:\\WINNT\\active\\rdchid.vxd";
        }
        if (entry) {
            unsigned n = strlen(entry) + 1;
            if (*size < n) return ERROR_MORE_DATA;
            memcpy(data, entry, n);
            *size = n;
            *type = REG_SZ;
            return ERROR_SUCCESS;
        }
    }
    if (full_fixture && (key == (HKEY)&calibration_key || (key == (HKEY)&machine_usb_key || key == (HKEY)&machine_replacement_key))) {
        BYTE seal[76] = { 'R', 'D', 'C', '1', 1, 0, 64, 0, 1, 0, 64, 0 };
        int backup = !strcmp(name, "TouchCalBackup");
        int usb = (key == (HKEY)&machine_usb_key || key == (HKEY)&machine_replacement_key);
        if (usb) ++machine_usb_reads;
        if (strcmp(name, "TouchCalData") && (!(damaged_store || backup_fixture || usb) || !backup))
            return ERROR_FILE_NOT_FOUND;
        if (!backup && denied_store) return ERROR_ACCESS_DENIED;
        if (!backup && bad_terms_store) seal[12] = 3;
        if (backup && backup_fixture == 2) return ERROR_ACCESS_DENIED;
        if (backup && backup_fixture == 3) seal[12] = 3;
        if (*size < sizeof seal) return ERROR_MORE_DATA;
        rdch_put32(seal + 68, 0xBAD5EED1 + (changing_store ? store_reads++ : 0));
        rdch_put32(seal + 72, cf_crc_update(0xffffffffUL, seal, 72) ^ 0xffffffffUL);
        if ((damaged_store && !backup) || (backup && backup_fixture == 1)) seal[72] ^= 1;
        if (store_format == 1) seal[0] ^= 1;
        if (store_format == 2) {
            memcpy(data, seal + 8, 64);
            *size = 64;
        } else {
            memcpy(data, seal, sizeof seal);
            *size = sizeof seal;
        }
        *type = store_format == 3 ? REG_SZ : REG_BINARY;
        return ERROR_SUCCESS;
    }
    if (full_fixture && key == (HKEY)&control_id[RDCH_DRV_I2CHID] &&
        !strcmp(name, "RdcHidRefusedStart")) {
        *type = REG_BINARY;
        *size = refused_fixture(data, *size);
        return *size ? ERROR_SUCCESS : ERROR_MORE_DATA;
    }

    if (full_fixture && (!review_fixture || review_fixture == 6 || review_fixture == 8) &&
        key == (HKEY)&control_id[RDCH_DRV_I2CHID] &&
        !strcmp(name, "Refusal0")) {
        struct rdch_refusal record;
        if (*size < RDCH_RF_SIZE) return ERROR_MORE_DATA;
        fixture_i2c_refusal(&record, review_fixture == 6 ? 3999 : 4000, 0x1234);
        rdch_refusal_write(data, &record);
        *size = RDCH_RF_SIZE;
        *type = REG_BINARY;
        return ERROR_SUCCESS;
    }
    if (full_fixture && (key == (HKEY)&touch_key || key == (HKEY)&second_touch_key)) {
        if (!strcmp(name, "RdcHidRefusedStart")) {
            *type = REG_BINARY;
            if (empty_capture) { *size = 0; return ERROR_SUCCESS; }
            *size = touch_refused_fixture(data, *size);
            if (*size && review_fixture == 6)
                rdch_put32(data + RDCH_SN_SIZE + RDCH_SN_BLOCK_SIZE + RDCH_SN_REF_DETAIL,
                           key == (HKEY)&touch_key ? 0xFD010001UL : 0xFD020002UL);
            return *size ? ERROR_SUCCESS : ERROR_MORE_DATA;
        }
        if (!strcmp(name, "RdcHidRefusal")) {
            struct rdch_refusal record = {0};
            if (*size < RDCH_RF_SIZE) return ERROR_MORE_DATA;
            record.id.driver = RDCH_DRV_TOUCH;
            record.id.function = RDCH_FN_USB_TOUCH;
            record.reason = RDCH_REASON_HID_DESC_INVALID;
            record.step = 3;
            record.uptime_ms = 8000;
            record.hid_ids = saved_touch_mismatch ? 0x55553334UL : 0x55553333UL;
            if (review_fixture == 6)
                record.detail = key == (HKEY)&touch_key ? 0xAB010001UL : 0xAB020002UL;
            rdch_refusal_write(data, &record);
            *type = REG_BINARY;
            *size = RDCH_RF_SIZE;
            return ERROR_SUCCESS;
        }
        return ERROR_FILE_NOT_FOUND;
    }
    (void)reserved;
    if (key == (HKEY)CLASS_KEY && fixture_report_output && !app.vxd &&
        !strcmp(name, "Refusal0")) {
        struct rdch_refusal record = {0};
        if (*size < RDCH_RF_SIZE) return ERROR_MORE_DATA;
        record.id.driver = RDCH_DRV_I2CHID;
        record.id.function = RDCH_FN_I2CHID;
        record.id.bus_addr = 0x2c;
        record.step = RDCH_STEP_ACPI;
        record.reason = RDCH_REASON_PLATFORM_ABSENT;
        strcpy(record.id.pnp_hid, "ELAN0001");
        strcpy(record.pnp_cid, "PNP0C50");
        strcpy(record.id.acpi_path, "\\_SB_.PCI0.I2C1.TPD0");
        rdch_refusal_write(data, &record);
        *type = REG_BINARY;
        *size = RDCH_RF_SIZE;
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)CLASS_KEY && use_vxd_defaults) {
        for (i = 0; i < VXD_DEFAULTS_COUNT; ++i) {
            if (strcmp(name, vxd_defaults[i].name)) continue;
            if (serial_touch_error && !strcmp(name, "SerialTouch")) return serial_touch_error;
            *type = vxd_defaults[i].type;
            if (*size < vxd_defaults[i].size) return ERROR_MORE_DATA;
            *size = vxd_defaults[i].size;
            memcpy(data, vxd_defaults[i].data, *size);
            return ERROR_SUCCESS;
        }
        return ERROR_FILE_NOT_FOUND;
    }
    if (key == (HKEY)CLASS_KEY && setting_name && !strcmp(name, setting_name)) {
        *type = setting_type;
        if (*size < setting_size) {
            *size = setting_size;
            return ERROR_MORE_DATA;
        }
        memcpy(data, setting_data, setting_size);
        *size = setting_size;
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)CLASS_KEY && mock_nt_levels && !strcmp(name, "DebugLevel")) {
        rdch_put32(data, nt_test_level);
        *type = REG_DWORD;
        *size = 4;
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)CLASS_KEY && mock_driver_key && !strcmp(name, "ImagePath")) {
        if (!driver_image) return ERROR_FILE_NOT_FOUND;
        *type = driver_image_type;
        *size = strlen(driver_image) + 1;
        memcpy(data, driver_image, *size);
        if (malformed_image) {
            memcpy(data + *size, "tail", 5);
            *size += 5;
        }
        return ERROR_SUCCESS;
    }
    if (key != (HKEY)CLASS_KEY || strcmp(name, "Start")) return ERROR_FILE_NOT_FOUND;
    if (start_error != ERROR_SUCCESS) return start_error;
    *type = start_type;
    if (*size < start_size) {
        *size = start_size;
        return ERROR_MORE_DATA;
    }
    memcpy(data, start_bytes, start_size);
    *size = start_size;
    return ERROR_SUCCESS;
}

static void WINAPI mock_set_last_error(DWORD error)
{
    last_error = error;
}

static DWORD WINAPI mock_get_last_error(void)
{
    return last_error;
}

/* Keep the seeded log readable so a restored reader exercises the regression. */
HANDLE WINAPI mock_create_file(LPCSTR name, DWORD access, DWORD share,
                                     LPSECURITY_ATTRIBUTES security, DWORD creation,
                                     DWORD flags, HANDLE template_file)
{
    (void)access;
    (void)share;
    (void)security;
    (void)creation;
    (void)flags;
    (void)template_file;
    if (full_fixture && !strncmp(name, "\\\\.\\", 4)) {
        if (!stricmp(name + 4, "RDCPS2")) return &control_id[RDCH_DRV_PS2];
        if (!stricmp(name + 4, "RDCSMB")) return &control_id[RDCH_DRV_SMBUS];
        if (!stricmp(name + 4, "RDCHIDI")) return &control_id[RDCH_DRV_I2CHID];
        if (!touch_unloaded && !stricmp(name + 4, "RdcTouch")) return &control_id[RDCH_DRV_TOUCH];
        last_error = ERROR_FILE_NOT_FOUND;
        return INVALID_HANDLE_VALUE;
    }
    ordinary_pe = 0;
    if (hash_path_fixture) {
        strcpy(hashed_path, name);
        wow_reads = 0;
        return &image_id;
    }
    if (fixture_file_version && !wow_fixture && !native_image_fixture && !image9x_fixture &&
        !strncmp(name, "A:\\WINNT", 8)) {
        fixture_native_image();
        rdch_put32(native_image + 688, 0x00050001UL);
        rdch_put32(native_image + 692, 42);
        {
            BYTE *p = native_image + 640;
            unsigned i;
            for (i = 0; i + 16 <= 384; i += 2)
                if (rdch_get16(p + i) == '8' && rdch_get16(p + i + 2) == '7') {
                    unsigned j;
                    for (j = 0; j < 8; ++j) rdch_put16(p + i + 2 * j, "55667788"[j]);
                    break;
                }
        }
        ordinary_pe = 1;
        native_image_at = 0;
        return &image_id;
    }
    if (full_fixture && !strncmp(name, "A:\\WINNT", 8)) {
        if (image9x_fixture && (strstr(name, "rdctouch.sys") || strstr(name, "RDCTOUCH.SYS"))) strcpy(image9x_touch, name);
        if (image9x_fixture && strstr(name, "rdchid.vxd")) strcpy(image9x_vxd, name);
        stale_image9x = image9x_fixture && strstr(name, "\\stale\\") != NULL;
        wow_reads = 0;
        native_image_at = 0;
        return &image_id;
    }
    if (wow_fixture) {
        check(wow_disabled, "native image opened with redirection disabled");
        ++wow_opens;
        native_image_at = 0;
        return &image_id;
    }

    if (setup_error == ERROR_SUCCESS && !strcmp(name, "A:\\RDC\\RDCHSETUP.LOG")) {
        ++setup_opens;
        setup_position = 0;
        return (HANDLE)&setup_file_token;
    }
    mock_set_last_error(!strcmp(name, "A:\\RDC\\RDCHSETUP.LOG") ? setup_error : ERROR_INVALID_NAME);
    return INVALID_HANDLE_VALUE;
}

DWORD WINAPI mock_get_file_size(HANDLE file, LPDWORD high)
{
    check(file == (HANDLE)&setup_file_token, "setup file size uses the open handle");
    *high = 0;
    return setup_size;
}

DWORD WINAPI mock_set_file_pointer(HANDLE file, LONG offset, PLONG high,
                                          DWORD method)
{
    if (file == &image_id && (native_image_fixture || ordinary_pe) && high && !*high &&
        method == FILE_BEGIN && offset >= 0 && (DWORD)offset <= native_image_size) {
        native_image_at = offset;
        return offset;
    }
    if (file == &image_id) return 0xffffffffUL;
    check(file == (HANDLE)&setup_file_token && offset <= 0 &&
          (DWORD)-offset <= setup_size && !high && method == FILE_END,
          "setup seeks within the open log");
    setup_position = setup_size + offset;
    return setup_position;
}

BOOL WINAPI mock_read_file(HANDLE file, LPVOID data, DWORD size,
                                  LPDWORD got, LPOVERLAPPED overlapped)
{
    DWORD i, text_size = setup_text ? strlen(setup_text) : 0;
    DWORD text_start = setup_size - text_size;

    (void)overlapped;
    if (file == &image_id) {
        check(!wow_disabled, "image read after restoring redirection");
        if (native_image_fixture || ordinary_pe) {
            *got = native_image_size - native_image_at;
            if (*got > size) *got = size;
            memcpy(data, native_image + native_image_at, *got);
            native_image_at += *got;
            return TRUE;
        }
        *got = wow_reads++ ? 0 : 3;
        if (*got) memcpy(data, stale_image9x ? "def" : "abc", 3);
        return TRUE;
    }
    check(file == (HANDLE)&setup_file_token && setup_position <= setup_size &&
          size <= setup_size - setup_position, "setup reads within the open log");
    for (i = 0; i < size; ++i, ++setup_position)
        ((char *)data)[i] = setup_position < text_start ? 'x' :
                            setup_text[setup_position - text_start];
    *got = size;
    return TRUE;
}

BOOL WINAPI mock_close_file(HANDLE file)
{
    if (file == (HANDLE)1 || file == &image_id || (full_fixture &&
        (file == &control_id[4] || file == &control_id[5] ||
         file == &control_id[6] || file == &control_id[7]))) return TRUE;
    check(file == (HANDLE)&setup_file_token, "setup closes the open handle");
    return TRUE;
}

static DWORD WINAPI mock_profile(LPCSTR section, LPCSTR key, LPCSTR fallback,
                                 LPSTR text, DWORD size, LPCSTR file)
{
    const char *value = !strcmp(key, "mouse.drv") ? "rdcmou.drv" :
                        !strcmp(key, "mouse") ? "*vmd" : "";
    (void)section;
    (void)fallback;
    (void)file;
    if (profile_error) {
        *text = 0;
        last_error = profile_error;
        return 0;
    }
    if (truncate_profile) return size - 1;
    if (empty_profile) value = "";
    strcpy(text, value);
    return strlen(text);
}

static LONG WINAPI mock_setting_enum(HKEY key, DWORD index, LPSTR name, LPDWORD len,
                                     LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    (void)reserved;
    (void)size;
    if (key == (HKEY)CLASS_KEY && use_vxd_defaults) {
        if (index >= VXD_DEFAULTS_COUNT) return ERROR_NO_MORE_ITEMS;
        check(!data, "settings enumerate names before requesting data");
        *len = strlen(vxd_defaults[index].name);
        strcpy(name, vxd_defaults[index].name);
        *type = vxd_defaults[index].type;
        return ERROR_SUCCESS;
    }
    if (!setting_name || key != (HKEY)CLASS_KEY || index) return ERROR_NO_MORE_ITEMS;
    check(!data, "settings enumerate names before requesting data");
    *len = strlen(setting_name);
    strcpy(name, setting_name);
    *type = setting_type;
    return ERROR_SUCCESS;
}

HMODULE WINAPI mock_report_library(LPCSTR name)
{
    check(!wow_disabled, "redirection restored before loading a library");
    hid_pnp_fixture = full_fixture && !review_fixture;
    if (!strcmp(name, "HID.DLL") || !strcmp(name, "SETUPAPI.DLL") ||
        !strcmp(name, "CFGMGR32.DLL")) return hid_load(name);
    if (!strcmp(name, "VERSION.DLL")) return (HMODULE)&setup_file_token;
    return LoadLibraryA(name);
}

BOOL WINAPI mock_report_free_library(HMODULE h)
{
    if ((unsigned)h >= 1 && (unsigned)h <= 3) return TRUE;
    return h == (HMODULE)&setup_file_token || FreeLibrary(h);
}

static DWORD WINAPI mock_version_size(LPCSTR name, LPDWORD dummy)
{
    (void)dummy;
    strcpy(version_path, name);
    return fixture_file_version ? sizeof(VS_FIXEDFILEINFO) : 0;
}

static BOOL WINAPI mock_version_info(LPCSTR name, DWORD handle, DWORD n, LPVOID buf)
{
    (void)name;
    (void)handle;
    if (!fixture_file_version || n < sizeof(VS_FIXEDFILEINFO)) return FALSE;
    memset(buf, 0, n);
    return TRUE;
}

static BOOL WINAPI mock_version_query(LPCVOID buf, LPCSTR part, LPVOID *value, PUINT n)
{
    static VS_FIXEDFILEINFO version;
    (void)buf;
    if (full_fixture && !strcmp(part, "\\VarFileInfo\\Translation")) {
        static const BYTE translation[] = { 9, 4, 0xb0, 4 };
        *value = (LPVOID)translation;
        *n = sizeof translation;
        return TRUE;
    }
    if (full_fixture && !strcmp(part, "\\StringFileInfo\\040904B0\\Build")) {
        *value = "55667788";
        *n = 9;
        return TRUE;
    }
    if (strcmp(part, "\\")) return FALSE;
    version.dwSignature = 0xfeef04bdUL;
    version.dwFileVersionMS = (5UL << 16) | 1;
    version.dwFileVersionLS = 42;
    *value = &version;
    *n = sizeof(version);
    return TRUE;
}

static UINT WINAPI mock_firmware(DWORD provider, DWORD id, PVOID buf, DWORD n)
{
    if (provider != 0x52534d42UL || id != 0) return 0;
    if (buf && n >= fixture_smbios_size) memcpy(buf, fixture_smbios, fixture_smbios_size);
    return buf && fixture_smbios_read ? fixture_smbios_read : fixture_smbios_size;
}

static HANDLE WINAPI mock_current(void) { return (HANDLE)1; }

static BOOL WINAPI mock_wow(HANDLE process, PBOOL yes)
{
    (void)process;
    *yes = wow_fixture != 0;
    return TRUE;
}

static BOOL WINAPI mock_disable(PVOID *previous)
{
    if (wow_fail) return FALSE;
    *previous = &image_id;
    wow_disabled = 1;
    return TRUE;
}

static BOOL WINAPI mock_revert(PVOID previous)
{
    check(previous == &image_id && wow_disabled, "redirection restored with original cookie");
    if (wow_bad_revert) return FALSE;
    wow_disabled = 0;
    return TRUE;
}

static DWORD WINAPI mock_expand_image(LPCSTR name, LPSTR out, DWORD cap)
{
    const char *tail = name;
    const char *root = "";
    DWORD n;
    if (!strnicmp(name, "%windir%", 8)) {
        root = "A:\\WINNT";
        tail = name + 8;
    } else if (!strnicmp(name, "%SystemRoot%", 12)) {
        root = "A:\\WINNT";
        tail = name + 12;
    }
    n = strlen(root) + strlen(tail) + 1;
    if (n <= cap) {
        strcpy(out, root);
        strcat(out, tail);
    }
    return n;
}

static UINT WINAPI mock_drive_type(LPCSTR root)
{
    if (root && (root[0] == 'U' || root[0] == 'u')) return DRIVE_UNKNOWN;
    return root && (root[0] == 'z' || root[0] == 'Z') ? DRIVE_REMOTE : DRIVE_FIXED;
}

static DWORD WINAPI mock_profile_section(LPCSTR section, LPSTR lines, DWORD cap, LPCSTR file)
{
    static const char entries[] = "device=A:\\WINNT\\active\\rdchid.vxd\0";
    if (ini_vxd_fixture && cap >= sizeof entries && !strcmp(section, "386Enh") &&
        !strcmp(file, "SYSTEM.INI")) {
        memcpy(lines, entries, sizeof entries);
        return sizeof entries - 1;
    }
    return 0;
}

static void WINAPI fixture_native_info(LPSYSTEM_INFO info)
{
    memset(info, 0, sizeof *info);
    info->wProcessorArchitecture = 9;
}

static BOOL WINAPI fixture_report_delete(LPCSTR name)
{
    if (abort_step && !strcmp(name, "ignored")) report_deleted = ++abort_step;
    return TRUE;
}

static void WINAPI fixture_report_exit(UINT code)
{
    if (abort_step && code == CF_FAILED) report_exited = ++abort_step;
}

static FARPROC WINAPI mock_report_proc(HMODULE h, LPCSTR name)
{
    if (!strcmp(name, "GetPrivateProfileSectionA")) return (FARPROC)mock_profile_section;
    if (!strcmp(name, "GetDriveTypeA")) return (FARPROC)mock_drive_type;
    if (!strcmp(name, "ExpandEnvironmentStringsA")) {
        return (FARPROC)mock_expand_image;
    }
    if (!strcmp(name, "IsWow64Process")) return (FARPROC)mock_wow;
    if (!strcmp(name, "GetCurrentProcess")) return (FARPROC)mock_current;
    if (!strcmp(name, "Wow64DisableWow64FsRedirection")) return (FARPROC)mock_disable;
    if (!strcmp(name, "Wow64RevertWow64FsRedirection")) return (FARPROC)mock_revert;
    if (serial_view_fixture && !strcmp(name, "GetNativeSystemInfo"))
        return (FARPROC)fixture_native_info;
    if (full_fixture && !strcmp(name, "GetNativeSystemInfo")) return NULL;
    if (fixture_smbios && !strcmp(name, "GetSystemFirmwareTable"))
        return (FARPROC)mock_firmware;
    if ((fixture_bios || full_fixture) && !strcmp(name, "GetSystemFirmwareTable")) return NULL;
    if ((unsigned)h >= 1 && (unsigned)h <= 3) return hid_resolve(h, name);
    if (h != (HMODULE)&setup_file_token) return GetProcAddress(h, name);
    if (!strcmp(name, "GetFileVersionInfoSizeA")) return (FARPROC)mock_version_size;
    if (!strcmp(name, "GetFileVersionInfoA")) return (FARPROC)mock_version_info;
    if (!strcmp(name, "VerQueryValueA")) return (FARPROC)mock_version_query;
    return NULL;
}

static int mock_driver_state;

static int mock_report_service_status(SC_HANDLE manager, const char *service, DWORD *state)
{
    if (mock_driver_state && !strcmp(service, "platps2")) {
        *state = SERVICE_RUNNING;
        return 1;
    }
    return cf_service_status(manager, service, state);
}

static LONG WINAPI mock_report_enum(HKEY key, DWORD index, LPSTR name, LPDWORD size,
                                    LPDWORD reserved, LPSTR cls, LPDWORD chars, PFILETIME time)
{
    if (key == (HKEY)LIVE_ROOT && second_live_touch && index == 1) {
        if (*size < 9) return ERROR_MORE_DATA;
        strcpy(name, "00000002");
        *size = 8;
        return ERROR_SUCCESS;
    }
    if (class_properties_key && key == (HKEY)&touch_group && index == 1) {
        strcpy(name, "Properties");
        *size = 10;
        return ERROR_SUCCESS;
    }
    if (full_fixture && (key == (HKEY)&touch_classes || key == (HKEY)&touch_group)) {
        if (index && !((review_fixture == 6 || image9x_fixture) && index == 1 && key == (HKEY)&touch_group))
            return ERROR_NO_MORE_ITEMS;
        strcpy(name, key == (HKEY)&touch_classes ? "HIDClass" : (index ^ (image9x_fixture == 2)) ? "0002" : "0001");
        *size = strlen(name);
        return ERROR_SUCCESS;
    }
    if (full_fixture && key == (HKEY)&calibration_root) {
        if (machine_store && !index) ++machine_enum_starts;
        if (machine_store && index == 1 && machine_usb_race == 4 && machine_enum_starts >= 2) {
            strcpy(name, "usb_1209_0005_I00_SBINDING-CANARY");
            *size = strlen(name);
            return ERROR_SUCCESS;
        }
        if (machine_usb_race == 6 && index == 1 && machine_usb_reads) {
            strcpy(name, "LATE-BINDING-CANARY");
            *size = lstrlenA(name);
            return ERROR_SUCCESS;
        }
        if (machine_usb_race && index) return ERROR_NO_MORE_ITEMS;
        if (machine_store && index == 1) {
            strcpy(name, "USB_04f3_2D4A_I00");
            *size = strlen(name);
            return ERROR_SUCCESS;
        }
        if (machine_store && index == 2) {
            strcpy(name, long_name_canary);
            return ERROR_MORE_DATA;
        }
        if (machine_store && (index == 3 || index == 4)) {
            strcpy(name, index == 3 ? i2c_name_canary : serial_name_canary);
            *size = strlen(name);
            return ERROR_SUCCESS;
        }
        if (index) return ERROR_NO_MORE_ITEMS;
        strcpy(name, (machine_usb_race == 2 && machine_enum_starts == 2) ||
               (machine_usb_race == 3 && machine_usb_reads) ?
               "usb_1209_0005_I00_SBINDING-CANARY" : "USB_1209_0005_I00_SBINDING-CANARY");
        *size = strlen(name);
        return ERROR_SUCCESS;
    }
    return mock_enum(key, index, name, size, reserved, cls, chars, time);
}

static DWORD WINAPI mock_report_attributes(LPCSTR name)
{
    if (image9x_fixture && !stricmp(name, "A:\\WINNT\\System32\\drivers\\RDCTOUCH.SYS")) {
        if (!missing_primary_touch) return FILE_ATTRIBUTE_NORMAL;
        mock_set_last_error(ERROR_FILE_NOT_FOUND);
        return INVALID_FILE_ATTRIBUTES;
    }
    if (review_fixture && !strcmp(name, "A:\\WINNT\\RDCHCF32.EXE")) return FILE_ATTRIBUTE_NORMAL;
    return GetFileAttributesA(name);
}

#define GetFileAttributesA mock_report_attributes
#define cf_service_status mock_report_service_status
#define RegEnumValueA mock_setting_enum
#define RegEnumKeyExA mock_report_enum
#define LoadLibraryA mock_report_library
#define FreeLibrary mock_report_free_library
#define GetProcAddress mock_report_proc
DWORD WINAPI mock_report_version(void)
{
    return report_version;
}

#define RegOpenKeyExA mock_start_open
#define RegQueryValueExA mock_start_query
static LONG WINAPI mock_report_close(HKEY key)
{
    if ((key == (HKEY)&machine_usb_key || key == (HKEY)&machine_replacement_key)) ++machine_usb_closes;
    return mock_close(key);
}
#define RegCloseKey mock_report_close
#define GetVersion mock_report_version
#define CreateFileA mock_create_file
#define GetFileSize mock_get_file_size
#define SetFilePointer mock_set_file_pointer
#define ReadFile mock_read_file
#define CloseHandle mock_close_file
#define SetLastError mock_set_last_error
#define GetLastError mock_get_last_error
#define GetPrivateProfileStringA mock_profile
#define DeviceIoControl fixture_control
#define GetLocalTime fixture_clock
#define GetTickCount fixture_ticks
static int fixture_image_reg_text(HKEY key, const char *name, char *buf, DWORD len)
{
    DWORD type;
    if (image9x_fixture && (!strcmp(name, "NTMPDriver") || !strcmp(name, "StaticVxD")))
        return mock_start_query(key, name, NULL, &type, (BYTE *)buf, &len) == ERROR_SUCCESS;
    return cf_reg_text(key, name, buf, len);
}

static int save_ioctl(DWORD, const DWORD *, void *, DWORD, DWORD *);
#define cf_reg_text fixture_image_reg_text
#define cf_ioctl save_ioctl
#define ExitProcess fixture_report_exit
#define DeleteFileA fixture_report_delete
static HANDLE fixture_r4_open(void *context, const char *path, DWORD access, DWORD sharing,
                              DWORD disposition, DWORD flags, DWORD *error)
{
    if (access != GENERIC_WRITE) return hid_open(context, path, access, sharing, disposition, flags, error);
    if (usb_report_fixture) return usb_open(context, path, access, sharing, disposition, flags, error);
    *error = ERROR_FILE_NOT_FOUND;
    return INVALID_HANDLE_VALUE;
}

static void fixture_r4_close(void *context, HANDLE file)
{
    if (file == (HANDLE)200 || file == (HANDLE)300 || file == (HANDLE)400) usb_close(context, file);
    else hid_close(context, file);
}

static void fixture_r4_io(struct cf_readers *r, struct cf_win_io *win,
                          const struct cf_loader *loader, HMODULE kernel)
{
    cf_r4_win_io(r, win, loader, kernel);
    r->io.open = fixture_r4_open;
    if (usb_report_fixture) {
        r->io.event = usb_event;
        r->io.submit = usb_submit;
        r->io.close = fixture_r4_close;
        if (usb_mode == 7) {
            r->io.wait = usb_wait;
            r->io.cancel = usb_cancel;
        }
    } else r->io.close = hid_close;
    r->io.error = hid_last_error;
    hid_empty = !full_fixture || review_fixture;
    hid_reverse = shuffled == 1;
}
#include "calcli/calstat.h"
/* The serial reader's pipe: absent unless a fixture sets an error or a row. */
static DWORD serial_open_error;
static unsigned serial_closes, serial_open_checks;
static int serial_reads, serial_open;
static HANDLE fixture_cal_open(enum cal_source source, int write)
{
    if (source != CAL_SERIAL) return cal_device_open(source, write);
    if (serial_reads) {
        ++serial_open;
        return (HANDLE)500;
    }
    mock_set_last_error(serial_open_error ? serial_open_error : ERROR_FILE_NOT_FOUND);
    return INVALID_HANDLE_VALUE;
}
static void fixture_cal_close(enum cal_source source, HANDLE handle)
{
    if (source == CAL_SERIAL) {
        ++serial_closes;
        --serial_open;
    } else cal_device_close(source, handle);
}
static int fixture_cal_read(struct cal_status *status, enum cal_source source, HANDLE *handle)
{
    if (source != CAL_SERIAL || *handle != (HANDLE)500 || serial_reads < 0) return 0;
    memset(status, 0, sizeof *status);
    status->count = 1;
    status->rows[0].id = 1;
    status->rows[0].generation = 1;
    status->rows[0].kind = RDCH_ST_KIND_SCREEN;
    status->rows[0].state = RDCH_ST_S_PRESENT | RDCH_ST_S_ENABLED;
    return 1;
}
#define cal_device_open fixture_cal_open
#define cal_device_close fixture_cal_close
#define cal_status_read fixture_cal_read
#define cf_r4_win_io fixture_r4_io
#define GlobalAlloc inventory_alloc
#define GlobalFree inventory_free
#include "../winreport.c"
#undef cal_device_open
#undef cal_device_close
#undef cal_status_read
#undef GlobalFree
#undef GlobalAlloc
#undef cf_r4_win_io
#undef DeleteFileA
#undef ExitProcess
#undef cf_ioctl
#undef cf_reg_text
#undef DeviceIoControl
#undef GetLocalTime
#undef GetTickCount
#undef cf_service_status
#undef RegEnumValueA
#undef RegEnumKeyExA
#undef LoadLibraryA
#undef FreeLibrary
#undef GetProcAddress
#undef CreateFileA
#undef GetVersion
#undef GetFileSize
#undef SetFilePointer
#undef ReadFile
#undef CloseHandle
#undef RegCloseKey
#undef RegQueryValueExA
#undef RegOpenKeyExA
#undef SetLastError
#undef GetLastError
#undef GetPrivateProfileStringA
#undef GetFileAttributesA

const char *const cf_services[] = { "platps2", "platsmb", "plathidi", "rdcps2", "rdchidi", "rdctouch", "rdcsmb", NULL };

void cf_zero(void *p, unsigned n) { memset(p, 0, n); }
int cf_ioctl(DWORD code, const DWORD *in, void *outbuf, DWORD size, DWORD *got)
{
    BYTE *bytes = outbuf;
    unsigned n = sizeof(test_packet) - 1;
    DWORD level;
    (void)in;
    if (test_refusal_reply && code == RDCHCTL_LIST_DEVICES) {
        struct rdch_evidence ev = {0};
        if (size < RDCH_EV_SIZE) return 0;
        ev.function = RDCH_FN_PS2;
        ev.reason = test_i2c_reason ? test_i2c_reason : RDCH_REASON_INTERRUPT_CONNECT;
        if (test_refusal_reply == 2) {
            ev.route = RDCH_ROUTE_PLATFORM_I2C;
            ev.caps = 0x0123;
            ev.buttons = 3;
            ev.aux_lost_edges = 12;
            strcpy(ev.model, "Example Pad");
            strcpy(ev.pnp_id, "ABC0001");
            if (fixture_report_output) {
                strcpy(ev.model, "Precision Touchpad");
                strcpy(ev.pnp_id, "ACPI\\PNP0C50");
                strcpy(ev.acpi_path, "\\_SB.PCI0.I2C1.TPD0");
            }
        }
        rdch_evidence_write(bytes, &ev);
        *got = RDCH_EV_SIZE;
        return 1;
    }
    if (test_refusal_reply && code == RDCHCTL_GET_DIAGNOSTICS) {
        struct rdch_refusal record = {0};
        *got = RDCH_LG_SIZE + 2 * RDCH_RF_SIZE;
        if (size < *got) return 0;
        memset(bytes, 0, *got);
        rdch_put32(bytes, RDCH_LG_MAGIC_RHLG);
        rdch_put32(bytes + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
        rdch_put32(bytes + RDCH_LG_BYTES, *got);
        rdch_put32(bytes + RDCH_LG_DRIVER, RDCH_DRV_VXD);
        rdch_put32(bytes + RDCH_LG_FLAGS, test_refusal_flags);
        rdch_put32(bytes + RDCH_LG_REFUSALS, 2);
        record.id.driver = RDCH_DRV_VXD;
        record.id.function = RDCH_FN_PS2;
        record.step = RDCH_STEP_SYSTEM;
        record.reason = RDCH_REASON_INTERRUPT_CONNECT;
        rdch_refusal_write(bytes + RDCH_LG_SIZE, &record);
        record.id.function = RDCH_FN_I2CHID;
        record.step = RDCH_STEP_PLATFORM;
        if (fixture_report_output) {
            strcpy(record.id.pnp_hid, "ELAN0001");
            strcpy(record.pnp_cid, "PNP0C50");
            strcpy(record.id.acpi_path, "\\_SB_.PCI0.I2C1.TPD0");
        }
        record.reason = test_i2c_reason ? test_i2c_reason : RDCH_REASON_PLATFORM_ABSENT;
        rdch_refusal_write(bytes + RDCH_LG_SIZE + RDCH_RF_SIZE, &record);
        return 1;
    }
    if (code == RDCHCTL_GET_LOG && size == RDCH_LG_SIZE) {
        memset(bytes, 0, size);
        rdch_put32(bytes + RDCH_LG_MAGIC, RDCH_LG_MAGIC_RHLG);
        rdch_put32(bytes + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
        rdch_put32(bytes + RDCH_LG_BYTES, size + n);
        rdch_put32(bytes + RDCH_LG_DRIVER, RDCH_DRV_VXD);
        rdch_put32(bytes + RDCH_LG_LEVEL, test_log_reads++ ? later_log_level : first_log_level);
        *got = size;
        return 1;
    }
    if (code != RDCHCTL_GET_LOG || size < RDCH_LG_SIZE + n) return 0;
    test_flushed_before_log = test_flushed_bytes;
    level = test_log_reads++ ? later_log_level : first_log_level;
    if (test_fail_log) return 0;
    *got = RDCH_LG_SIZE + n;
    memset(bytes, 0, *got);
    rdch_put32(bytes, RDCH_LG_MAGIC_RHLG);
    rdch_put32(bytes + RDCH_LG_VERSION, RDCH_DIAG_VERSION);
    rdch_put32(bytes + RDCH_LG_BYTES, *got);
    rdch_put32(bytes + RDCH_LG_DRIVER, RDCH_DRV_VXD);
    rdch_put32(bytes + RDCH_LG_LEVEL, level);
    rdch_put32(bytes + RDCH_LG_RING_OFFSET, RDCH_LG_SIZE);
    rdch_put32(bytes + RDCH_LG_RING_BYTES, n);
    memcpy(bytes + RDCH_LG_SIZE, test_packet, n);
    return 1;
}
int cf_level(DWORD *level)
{
    if (!app.vxd || !(app.caps & RDCHCAP_GET_LOG)) return 0;
    *level = test_log_reads++ ? later_log_level : first_log_level;
    return 1;
}
int cf_service_key(const char *service, const char *subkey, HKEY *key)
{
    if (machine_store && subkey && !strcmp(subkey, "Parameters\\Calibration") &&
        !strcmp(service, "rdctouch")) ++obsolete_reads;
    if (deny_other_store && subkey && !strcmp(subkey, "Parameters\\Calibration") &&
        !strcmp(service, "rdchidi")) return ERROR_ACCESS_DENIED;
    if (full_fixture && subkey && !strcmp(subkey, "Parameters\\Calibration") &&
        ((!hosted_store && !serial_view_fixture && !serial_store && !strcmp(service, "rdchidi")) || (serial_store && !strcmp(service, "rdctser")))) {
        *key = (HKEY)&calibration_root;
        return ERROR_SUCCESS;
    }
    if (full_fixture && subkey && !strcmp(subkey, "Diagnostics") &&
        !strcmp(service, "rdchidi")) {
        *key = (HKEY)&control_id[RDCH_DRV_I2CHID];
        return ERROR_SUCCESS;
    }
    if (full_fixture && !subkey && (!strcmp(service, "rdcps2") || !strcmp(service, "rdchidi") ||
                                   !strcmp(service, "rdctouch") || !strcmp(service, "rdcsmb"))) {
        *key = (HKEY)CLASS_KEY;
        return ERROR_SUCCESS;
    }
    if (fixture_report_output && subkey && !strcmp(subkey, "Diagnostics") &&
        !strcmp(service, "plathidi")) {
        *key = (HKEY)CLASS_KEY;
        return ERROR_SUCCESS;
    }
    if (strcmp(service, "platps2") && (setting_name || mock_driver_key))
        return ERROR_FILE_NOT_FOUND;
    if (mock_driver_key && !subkey && mock_driver_key_error != ERROR_SUCCESS)
        return mock_driver_key_error;
    if (!(mock_driver_key && !subkey) &&
        (!(mock_nt_levels || (setting_name && !setting_user)) || !subkey || strcmp(subkey, "Parameters")))
        return ERROR_FILE_NOT_FOUND;
    *key = (HKEY)CLASS_KEY;
    return ERROR_SUCCESS;
}
HANDLE cf_output_file(const char *name, DWORD creation)
{
    (void)name;
    (void)creation;
    ++report_file_opens;
    return fixture_report_output ? (HANDLE)1 : INVALID_HANDLE_VALUE;
}
int cf_file_write(void *p, const void *s, unsigned n) { return collect(p, s, n); }
int cf_file_flush(void *p)
{
    (void)p;
    test_flushed_bytes = used;
    return 1;
}
int cf_finish(HANDLE file, int result) { (void)file; return result; }

static void test_vxd_start_type(void)
{
    static const struct {
        const char *name, *line;
        LONG key_result, read_result;
        DWORD type, size;
        int complete;
    } cases[] = {
        { "VxD Start reads the one-byte INF value", "Start type: 0\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_BINARY, 1, 1 },
        { "VxD Start reads two little-endian bytes", "Start type: 256\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_BINARY, 2, 1 },
        { "VxD Start reads three little-endian bytes", "Start type: 131328\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_BINARY, 3, 1 },
        { "VxD Start reads four little-endian bytes", "Start type: 50462976\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_BINARY, 4, 1 },
        { "VxD Start reads a REG_DWORD", "Start type: 50462976\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_DWORD, 4, 1 },
        { "VxD Start reports malformed data as unreadable", "Start type: <unreadable>\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_DWORD, 3, 0 },
        { "VxD Start reports oversized data as unreadable", "Start type: <unreadable>\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_BINARY, 5, 0 },
        { "VxD Start reports empty data as unreadable", "Start type: <unreadable>\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_BINARY, 0, 0 },
        { "VxD Start reports unsupported data as unreadable", "Start type: <unreadable>\r\n",
          ERROR_SUCCESS, ERROR_SUCCESS, REG_SZ, 4, 0 },
        { "VxD Start reports a denied read as unreadable", "Start type: <unreadable>\r\n",
          ERROR_SUCCESS, ERROR_ACCESS_DENIED, 0, 0, 0 },
        { "VxD Start reports a missing value as unreadable", "Start type: <unreadable>\r\n",
          ERROR_SUCCESS, ERROR_FILE_NOT_FOUND, 0, 0, 0 },
        { "VxD Start identifies an absent static key", "Start type: Windows device initialization\r\n",
          ERROR_FILE_NOT_FOUND, ERROR_SUCCESS, 0, 0, 1 },
        { "VxD Start reports a denied key as unreadable", "Start type: <unreadable>\r\n",
          ERROR_ACCESS_DENIED, ERROR_SUCCESS, 0, 0, 0 }
    };
    struct report_context ctx;
    int result, ok;
    unsigned i;

    memset(&ctx, 0, sizeof(ctx));
    app.vxd = 1;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        reset();
        start_key_error = cases[i].key_result;
        start_error = cases[i].read_result;
        start_type = cases[i].type;
        start_size = cases[i].size;
        result = drivers(&out, &ctx);
        ok = result == cases[i].complete && !out.failed && strstr(output, "File: RDCHID.VXD\r\n");
        if (cases[i].line) ok = ok && strstr(output, cases[i].line);
        else ok = ok && !strstr(output, "Start type: ");
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

static void test_system_inventory(void)
{
    static const BYTE partial[] = {
        0, 2, 1, 0, 29, 0, 0, 0,
        0, 6, 0, 0, 0, 2, 'F', 'W', 0, 0,
        1, 6, 0, 0, 1, 2, 'M', 'a', 'k', 'e', 'r', 0, 0,
        127, 4, 0, 0, 0, 0
    };
    static const BYTE empty[] = {
        0, 2, 1, 0, 22, 0, 0, 0,
        0, 6, 0, 0, 0, 1, 0, 0,
        1, 6, 0, 0, 1, 1, 0, 0,
        127, 4, 0, 0, 0, 0
    };
    /* A header that claims more than the table holds, then chains: a
     * structure of no length, strings with no end, a header cut short, and an
     * end marker without its two zero bytes, which is harmless. */
    static const BYTE oversize[] = { 0, 2, 1, 0, 200, 0, 0, 0, 127, 4, 0, 0, 0, 0 };
    static const BYTE no_length[] = { 0, 2, 1, 0, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    static const BYTE no_end[] = { 0, 2, 1, 0, 6, 0, 0, 0, 0, 4, 0, 0, 'a', 'b' };
    static const BYTE cut_header[] = { 0, 2, 1, 0, 8, 0, 0, 0, 0, 4, 0, 0, 0, 0, 1, 6 };
    static const BYTE bare_marker[] = { 0, 2, 1, 0, 4, 0, 0, 0, 127, 4, 0, 0 };
    struct report_context ctx = {0};
    int ok;

    app.vxd = 0;
    ctx.origin = "Command line";
    fixture_smbios = partial;
    fixture_smbios_size = sizeof(partial);
    fixture_bios = "";
    fixture_legacy_bios = "1.2.3.4";
    reset();
    ok = system_part(&out, &ctx) && strstr(output, "Computer maker: Maker\r\n") &&
         strstr(output, "Windows BIOS inventory, computer model: Example Laptop\r\n") &&
         strstr(output, "Windows BIOS inventory, BIOS version: 1.2.3.4\r\n") &&
         !strstr(output, "Windows BIOS inventory, computer maker:");
    check(ok, "System falls back per field for unresolved SMBIOS indices");
    if (ok) puts("PASS System falls back per field for unresolved SMBIOS indices");

    fixture_smbios = empty;
    fixture_smbios_size = sizeof(empty);
    fixture_legacy_bios = "";
    reset();
    ok = system_part(&out, &ctx) &&
         strstr(output, "Windows BIOS inventory, computer maker: Example Computer\r\n") &&
         strstr(output, "Windows BIOS inventory, computer model: Example Laptop\r\n") &&
         !strstr(output, "BIOS version: ") &&
         strstr(output, "SMBIOS maker, model or BIOS version could not be read.\r\n");
    check(ok, "a BIOS version that neither SMBIOS nor the registry has is not a failed read");
    if (ok) puts("PASS a BIOS version that neither SMBIOS nor the registry has is not a failed read");

    {
        /* A configured log level, so that only the BIOS values decide. */
        use_vxd_defaults = 1;
        app.vxd = 1;
        reset();
        ok = system_part(&out, &ctx) &&
             strstr(output, "SMBIOS maker, model or BIOS version could not be read.\r\n");
        check(ok, "Windows 9x counts no SMBIOS strings its registry lacks as a failed read");
        if (!ok) puts(output);
        fixture_bios_denied = 1;
        reset();
        check(!system_part(&out, &ctx), "Windows 9x counts a refused BIOS value as a failed read");
        fixture_bios_denied = 2;
        fixture_legacy_bios = "1.2.3.4";
        reset();
        check(!system_part(&out, &ctx) && strstr(output, "BIOS version: 1.2.3.4"),
              "Windows 9x counts a refused value the fallback stands in for");
        app.vxd = 0;
        reset();
        check(!system_part(&out, &ctx), "NT counts a refused value the fallback stands in for");
        fixture_legacy_bios = "";
        fixture_bios_denied = 0;
        use_vxd_defaults = 0;
        app.vxd = 0;
    }

    /* The registry has every value, so only the table decides. */
    fixture_bios = "1.2.3.4";
    fixture_smbios = partial;
    fixture_smbios_size = 4;
    reset();
    check(!system_part(&out, &ctx), "a firmware table shorter than its header is a failed read");
    fixture_smbios_size = 1024 * 1024 + 1;
    reset();
    check(!system_part(&out, &ctx), "an impossibly large firmware table is a failed read");
    fixture_smbios_size = sizeof(partial);
    fixture_smbios_read = sizeof(partial) - 1;
    reset();
    check(!system_part(&out, &ctx), "a firmware table of another size when read is a failed read");
    fixture_smbios_read = 0;
    fixture_smbios = oversize;
    fixture_smbios_size = sizeof(oversize);
    reset();
    check(!system_part(&out, &ctx), "a firmware table longer than its buffer is a failed read");

    fixture_smbios = no_length;
    fixture_smbios_size = sizeof(no_length);
    reset();
    check(system_part(&out, &ctx), "a broken structure chain the registry makes good is complete");
    fixture_bios = NULL;
    reset();
    check(!system_part(&out, &ctx), "a structure of no length that leaves values missing is a failed read");
    fixture_smbios = no_end;
    fixture_smbios_size = sizeof(no_end);
    reset();
    check(!system_part(&out, &ctx), "unended strings that leave values missing are a failed read");
    fixture_smbios = cut_header;
    fixture_smbios_size = sizeof(cut_header);
    reset();
    check(!system_part(&out, &ctx), "a structure header cut short that leaves values missing is a failed read");
    fixture_smbios = bare_marker;
    fixture_smbios_size = sizeof(bare_marker);
    reset();
    check(system_part(&out, &ctx), "an end marker without its zero bytes is no failed read");

    fixture_smbios = NULL;
    fixture_bios = fixture_legacy_bios = NULL;
}

/* Calibrate beside the selected entry: from the rows the page lists, by the
 * first entry of each kind, on the capture chooser's terms. */
static void test_devices_capture(void)
{
    static struct cal_status status;
    unsigned screen = 1U << RDCH_ST_KIND_SCREEN, pen = 1U << RDCH_ST_KIND_PEN;

    memset(&status, 0, sizeof status);
    status.count = 3;
    status.rows[0].kind = RDCH_ST_KIND_PEN;
    status.rows[0].state = RDCH_ST_S_PRESENT;
    status.rows[0].caps = RDCH_ST_CAP_SAVE;
    status.rows[1] = status.rows[0];
    status.rows[1].kind = RDCH_ST_KIND_SCREEN;
    status.rows[1].caps = RDCH_ST_CAP_SAVE | RDCH_ST_CAP_CAPTURE;
    status.rows[2] = status.rows[1];
    status.rows[2].kind = RDCH_ST_KIND_PEN;

    cf_devices_capture = kinds_listed = 0;
    source_captures = 1;
    reset();
    status_rows(&out, &status, CAL_SMB, 1);
    check(cf_devices_capture == screen && !(cf_devices_capture & pen),
          "only the first entry of a kind decides its Calibrate button");

    cf_devices_capture = kinds_listed = 0;
    source_captures = 0;
    reset();
    status_rows(&out, &status, CAL_SMB, 1);
    check(!cf_devices_capture, "a driver without capture gives no Calibrate button");

    cf_devices_capture = kinds_listed = 0;
    source_captures = 1;
    status.rows[1].state |= RDCH_ST_S_NATIVE;
    reset();
    status_rows(&out, &status, CAL_SMB, 1);
    check(!cf_devices_capture, "a screen Windows calibrates itself has no Calibrate button");
    cf_devices_capture = kinds_listed = 0;
}

/* NT's pad drivers keep no log; a driver that is there and does not answer is
 * another matter. */
static void test_nt_without_log(void)
{
    struct report_context ctx;
    int ok;

    memset(&ctx, 0, sizeof(ctx));
    app.vxd = 0;
    ctx.source[1].error = ERROR_FILE_NOT_FOUND;
    reset();
    ok = report_logs(&out, &ctx) && strstr(output, CF_UNAVAILABLE);
    check(ok, "drivers that keep no log are not a failed read");
    if (ok) puts("PASS drivers that keep no log are not a failed read");
    ctx.source[4].error = ERROR_ACCESS_DENIED;
    reset();
    ok = !report_logs(&out, &ctx);
    ctx.source[2].caps = RDCHCAP_VALID | RDCHCAP_GET_LOG;
    ctx.source[2].handle = INVALID_HANDLE_VALUE;
    ctx.source[2].driver = RDCH_DRV_VXD;
    ctx.source[4].error = 0;
    reset();
    ok = ok && report_logs(&out, &ctx);
    ctx.source[4].error = ERROR_ACCESS_DENIED;
    reset();
    ok = ok && !report_logs(&out, &ctx);
    check(ok, "a driver that cannot be opened leaves the logs incomplete");
    if (ok) puts("PASS a driver that cannot be opened leaves the logs incomplete");
}

static void test_nt_log_levels(void)
{
    static const char winhid_warning[] = "The log level is 2: pointer and touch reports are in the log.";
    static const char legacy_warning[] = "Pointer and touch reports may be in the log.";
    struct report_context ctx;
    unsigned i;
    int ok;

    memset(&ctx, 0, sizeof(ctx));
    ctx.origin = "Save Report";
    app.vxd = 0;
    mock_nt_levels = 1;
    nt_test_level = 2;
    reset();
    system_part(&out, &ctx);
    ok = !out.failed && strstr(output, "platps2 log level: 2\r\n"
                                       "platsmb log level: 2\r\n"
                                       "plathidi log level: 2\r\n") &&
         strstr(output, "RDCPS2.SYS log level: 2\r\n") &&
         strstr(output, legacy_warning) && !strstr(output, winhid_warning);
    check(ok, "NT legacy info level has no packet warning");
    if (ok) puts("PASS NT legacy info level has no packet warning");

    ok = 1;
    for (nt_test_level = 3; nt_test_level <= 4; ++nt_test_level) {
        const char *warning;
        reset();
        system_part(&out, &ctx);
        warning = output;
        for (i = 0; i < 3 && warning; ++i) {
            warning = strstr(warning, legacy_warning);
            if (warning) warning += sizeof(legacy_warning) - 1;
        }
        if (out.failed || !warning || strstr(warning, legacy_warning) ||
            strstr(output, winhid_warning)) ok = 0;
    }
    check(ok, "NT legacy debug and trace levels warn about packets");
    if (ok) puts("PASS NT legacy debug and trace levels warn about packets");
    setting_name = "DebugLevel";
    setting_data = "\3\0\0";
    setting_type = REG_BINARY;
    setting_size = 4;
    reset();
    system_part(&out, &ctx);
    ok = !out.failed && strstr(output, "platps2 log level: <unreadable>") &&
         !strstr(output, legacy_warning);
    check(ok, "NT report header rejects binary DebugLevel");
    if (ok) puts("PASS NT report header rejects binary DebugLevel");
    setting_name = NULL;
    mock_nt_levels = 0;
}

static void test_log_report_level(void)
{
    static const char normal[] = "RDCHID.VXD log level: 1\r\n";
    static const char diag[] = "RDCHID.VXD log level: 2\r\n";
    struct report_context ctx;
    const char *system_level, *driver_section, *settings, *log_level, *warning, *packet;
    const char *devices, *system_warning;
    unsigned i;
    int ok, result;
    static const struct {
        DWORD header, log;
        const char *name;
    } cases[] = {
        { RDCH_LEVEL_NORMAL, RDCH_LEVEL_DIAG, "report warns and withholds packets after level rises" },
        { RDCH_LEVEL_DIAG, RDCH_LEVEL_NORMAL, "report warns in System after level falls" },
        { RDCH_LEVEL_DIAG, RDCH_LEVEL_DIAG, "report warns in both sections at level 2" },
        { RDCH_LEVEL_NORMAL, RDCH_LEVEL_NORMAL, "report omits both warnings at level 1" }
    };

    app.vxd = 1;
    app.caps = RDCHCAP_GET_LOG;
    first_log_level = later_log_level = RDCH_LEVEL_NORMAL;
    test_log_reads = test_flushed_bytes = test_flushed_before_log = 0;
    test_fail_log = 1;
    memset(&ctx, 0, sizeof(ctx));
    ctx.origin = "Save Report";
    reset();
    result = cf_report(&out, read_part, cf_file_flush, &ctx);
    test_fail_log = 0;
    system_level = strstr(output, normal);
    driver_section = strstr(output, "Drivers and logs\r\n");
    ok = result == CF_INCOMPLETE && !out.failed && test_log_reads == 2 &&
         system_level && driver_section && system_level < driver_section &&
         test_flushed_before_log >= (unsigned)(system_level - output) + sizeof(normal) - 1 &&
         test_flushed_before_log == (unsigned)(driver_section - output) &&
         strstr(driver_section, CF_UNAVAILABLE) && strstr(output, "End of the report.");
    check(ok, "report flushes earlier sections before a failing full log read");
    if (ok) puts("PASS report flushes earlier sections before a failing full log read");

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        first_log_level = cases[i].header;
        later_log_level = cases[i].log;
        test_log_reads = test_flushed_bytes = test_flushed_before_log = 0;
        memset(&ctx, 0, sizeof(ctx));
        ctx.origin = "Save Report";
        reset();
        cf_report(&out, read_part, cf_file_flush, &ctx);
        system_level = strstr(output, cases[i].header == RDCH_LEVEL_NORMAL ? normal : diag);
        driver_section = strstr(output, "Drivers and logs\r\n");
        log_level = driver_section ?
                    strstr(driver_section, cases[i].log == RDCH_LEVEL_NORMAL ? normal : diag) : NULL;
        warning = log_level ? strstr(log_level, test_log_warning) : NULL;
        packet = strstr(output, test_packet);
        settings = strstr(output, "Settings\r\n");
        ok = !out.failed && test_log_reads == 2 &&
             system_level && driver_section && system_level < driver_section && log_level &&
             settings && log_level < settings;
        devices = strstr(output, "Devices\r\n");
        system_warning = strstr(output, test_log_warning);
        ok = ok && devices && system_level < devices;
        if (cases[i].header == RDCH_LEVEL_DIAG)
            ok = ok && system_warning == system_level + sizeof(diag) - 1 &&
                 test_flushed_before_log >= (unsigned)(system_warning - output) +
                                            sizeof(test_log_warning) - 1;
        else
            ok = ok && (!system_warning || system_warning == warning);
        if (cases[i].log == RDCH_LEVEL_DIAG)
            ok = ok && warning == log_level + sizeof(diag) - 1 &&
                 !packet && strstr(warning, "Withheld below log level 2.");
        else
            ok = ok && !warning && !packet && strstr(log_level, "Withheld below log level 2.");
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
    app.caps = 0;
}

static int refusal_order(const char *first, const char *second)
{
    const char *a = strstr(output, first), *b = strstr(output, second);
    return a && b && a < b;
}

static void test_refusal_origin(void)
{
    static const char earlier[] = " (from an earlier start)";
    static const char current[] = " (current start)";
    struct report_context ctx = {0};
    int ok;

    app.vxd = 1;
    app.caps = RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES;
    test_refusal_reply = 1;
    test_refusal_flags = 0x210; /* Origin valid, second refusal current. */
    reset();
    ok = cf_read_refusals(&out) && refusal_order(earlier, current);
    check(ok, "Devices uses explicit refusal origin without a matching device");
    if (ok) puts("PASS Devices uses explicit refusal origin without a matching device");
    reset();
    read_part(&ctx, CF_READ_DEVICES, &out);
    reset();
    ok = read_part(&ctx, CF_READ_REFUSALS, &out) && refusal_order(earlier, current);
    check(ok, "report uses explicit refusal origin without a matching device");
    if (ok) puts("PASS report uses explicit refusal origin without a matching device");
    test_refusal_flags = 0x200;
    reset();
    check(cf_read_refusals(&out) && refusal_order(current, earlier),
          "old diagnostics answer uses device matching");
    test_refusal_reply = 0;
    app.caps = 0;
}

static void test_setup_tail_continuations(void)
{
    static const char log[] =
        "DNS Suffix Search List: one.test\r\n"
        "   two.test\r\n"
        "\tthree.test\r\n"
        "   more detail\r\n"
        "   Stage: completed\r\n"
        "   kept detail\r\n"
        "Domain: ";
    static const struct {
        const char *name;
        unsigned cut;
        const char *expected;
    } cases[] = {
        { "setup tail withholds continuations after a cut inside the DNS heading",
          sizeof("DNS Suffix ") - 1,
          "   <private field>\r\n"
          "\t<private field>\r\n"
          "   <private field>\r\n"
          "   <private field>\r\n"
          "   <private field>\r\n"
          "<private field>" },
        { "setup tail withholds continuations after a cut between DNS names",
          sizeof("DNS Suffix Search List: one.test\r\n   two.test") - 1,
          "\t<private field>\r\n"
          "   <private field>\r\n"
          "   <private field>\r\n"
          "   <private field>\r\n"
          "<private field>" }
    };
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        char input[96];
        const char *tail = strstr(log + cases[i].cut, "\r\n") + 2;

        strcpy(input, tail);
        strcat(input, "private.example");
        reset();
        cf_private_setup_text(&out, input, strlen(input), NULL, 1);
        ok = !out.failed && !strcmp(output, cases[i].expected);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

static void test_setup_tail_folded_delimiters(void)
{
    char input[120];
    static const struct { const char *name, *tail, *expected; } cases[] = {
        { "setup tail withholds a folded colon value and unlisted prose",
          "    synthetic:value\r\n    Stage: completed\r\n    kept detail\r\nDomain: ",
          "    <private field>\r\n"
          "    <private field>\r\n"
          "    <private field>\r\n"
          "<private field>" },
        { "setup tail withholds a folded equals value across an empty line",
          "\r\n\tsynthetic=value\r\nsetup complete\r\n    kept detail\r\nDomain: ",
          "\r\n"
          "\t<private field>\r\n"
          "<private field>\r\n"
          "    <private field>\r\n"
          "<private field>" },
        { "setup tail filters a leading indented field",
          "    Driver version: 1.2.3.4\r\n    kept detail\r\nDomain: ",
          "    Driver version: <private field>\r\n"
          "    <private field>\r\n"
          "<private field>" }
    };
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        strcpy(input, cases[i].tail);
        strcat(input, "private.example");
        reset();
        cf_private_setup_text(&out, input, strlen(input), NULL, 1);
        ok = !out.failed && !strcmp(output, cases[i].expected);
        check(ok, cases[i].name);
        if (ok) printf("PASS %s\n", cases[i].name);
    }
}

static void test_setup_oem_names(void)
{
    char name[16], mixed[16], oem[16], input[64];
    int ok;

    if (!private_name_fixture(name, mixed, oem) ||
        (unsigned char)oem[4] < 128 || !strcmp(mixed, oem)) {
        puts("SKIP OEM setup names require distinct ANSI and OEM representations");
        return;
    }
    app.privacy.user = name;
    sprintf(input, "[%s] [%s]\r\n", mixed, oem);
    reset();
    cf_private_setup_text(&out, input, strlen(input), &app.privacy, 0);
    ok = !out.failed && !strcmp(output, "[<user>] [<user>]\r\n");
    check(ok, "setup log withholds ANSI and OEM spellings of private names");
    if (ok) puts("PASS setup log withholds ANSI and OEM spellings of private names");
    app.privacy.user = NULL;
}

static void test_windows_report(void)
{
    test_setup_tail_continuations();
    test_setup_tail_folded_delimiters();
    test_setup_oem_names();
    app.vxd = 1;
    strcpy(app.program, "A:\\RDC");
    profile_error = ERROR_SUCCESS;
    reset();
    check(coexistence(&out) && strstr(output, "SYSTEM.INI mouse.drv: rdcmou.drv\r\n") &&
          strstr(output, "SYSTEM.INI mouse: *vmd\r\n") &&
          !strstr(output, "SYSTEM.INI PLATDRV options: ") &&
          strstr(output, "DOS USB driver presence could not be read.\r\n"),
          "9x coexistence says the DOS USB driver is not read and counts no failure");
    profile_error = ERROR_FILE_NOT_FOUND;
    reset();
    coexistence(&out);
    check(strstr(output, "No SYSTEM.INI coexistence entries found.\r\n") &&
          !strstr(output, "SYSTEM.INI could not be read."),
          "9x coexistence takes a missing profile entry as absent");
    profile_error = ERROR_SUCCESS;
    empty_profile = 1;
    reset();
    check(coexistence(&out) && strstr(output, "No SYSTEM.INI coexistence entries found.\r\n"),
          "9x coexistence reports absent profile entries");
    empty_profile = 0;
    profile_error = ERROR_ACCESS_DENIED;
    reset();
    check(!coexistence(&out) && strstr(output, "SYSTEM.INI could not be read.\r\n"),
          "9x coexistence reports a profile read failure");
    profile_error = ERROR_SUCCESS;
    truncate_profile = 1;
    reset();
    check(!coexistence(&out) && strstr(output, "SYSTEM.INI could not be read.\r\n"),
          "9x coexistence rejects a truncated profile value");
    truncate_profile = 0;
}

static void test_settings_types(void)
{
    enum { NT_SETTINGS, VXD_SETTINGS, USER_SETTINGS };
    static const struct {
        const char *name, *data, *line, *test;
        DWORD type, size;
        int store;
    } cases[] = {
        { "Ps2Poll", "1", "Ps2Poll = <unsupported value type>\r\n",
          "RDCHID rejects Ps2Poll REG_SZ in settings and report", REG_SZ, 2, VXD_SETTINGS },
        { "Options", "\1\0\0", "Options = <unsupported value type>\r\n",
          "RDCHID rejects Options REG_DWORD", REG_DWORD, 4, VXD_SETTINGS },
        { "Options", "/NOPS2", "Options = /NOPS2\r\n",
          "RDCHID accepts Options REG_SZ", REG_SZ, 7, VXD_SETTINGS },
        { "Options", "/NOPS2", "Options = <unsupported value type>\r\n",
          "RDCHID rejects Options REG_EXPAND_SZ", REG_EXPAND_SZ, 7, VXD_SETTINGS },
        { "Ps2Poll", "\1\0\0", "Ps2Poll = 1\r\n",
          "RDCHID accepts four-byte binary settings", REG_BINARY, 4, VXD_SETTINGS },
        { "TouchpadTap", "\1\0", "TouchpadTap = <unsupported value type>\r\n",
          "RDCHID rejects short binary touch settings", REG_BINARY, 3, VXD_SETTINGS },
        { "Ps2MouseRate", "\144\0\0", "Ps2MouseRate = <unsupported value type>\r\n",
          "platform NT rejects binary PS/2 settings", REG_BINARY, 4, NT_SETTINGS },
        { "Ps2MouseRate", "\144\0\0", "Ps2MouseRate = 100\r\n",
          "platform NT accepts DWORD PS/2 settings", REG_DWORD, 4, NT_SETTINGS },
        { "DebugPort", "0", "DebugPort = <unsupported value type>\r\n",
          "platform NT marks wrong-type DebugPort", REG_SZ, 2, NT_SETTINGS },
        { "BackKeys", "Alt+Left", "BackKeys = Alt+Left\r\n",
          "user settings accept BackKeys REG_SZ", REG_SZ, 9, USER_SETTINGS },
        { "ForwardKeys", "Alt+Right", "ForwardKeys = Alt+Right\r\n",
          "user settings accept ForwardKeys REG_SZ", REG_SZ, 10, USER_SETTINGS },
        { "NoAutoScroll", "APP.EXE", "NoAutoScroll = APP.EXE\r\n",
          "user settings accept NoAutoScroll REG_SZ", REG_SZ, 8, USER_SETTINGS },
        { "BackKeys", "\1\0\0", "BackKeys = <unsupported value type>\r\n",
          "user settings reject BackKeys REG_DWORD", REG_DWORD, 4, USER_SETTINGS }
    };
    struct report_context ctx = {0};
    unsigned i;
    int ok;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        app.vxd = cases[i].store == VXD_SETTINGS;
        setting_user = cases[i].store == USER_SETTINGS;
        setting_name = cases[i].name;
        setting_data = cases[i].data;
        setting_type = cases[i].type;
        setting_size = cases[i].size;
        reset();
        cf_read_settings(&out);
        ok = !out.failed && strstr(output, cases[i].line) != NULL;
        if (!ok) printf("Settings read [%s], expected [%s]\n", output, cases[i].line);
        reset();
        read_part(&ctx, CF_READ_SETTINGS, &out);
        ok = ok && !out.failed && strstr(output, cases[i].line) != NULL;
        check(ok, cases[i].test);
        if (ok) printf("PASS %s\n", cases[i].test);
    }
    setting_user = 0;
    setting_name = "StickSpeed";
    setting_size = 4;
    for (i = 0; i < 2; ++i) {
        app.vxd = i;
        setting_type = i ? REG_BINARY : REG_DWORD;
        setting_data = "\377\377\377\377";
        reset();
        cf_read_settings(&out);
        ok = !out.failed && !strstr(output, "StickSpeed");
        setting_data = "\144\0\0";
        reset();
        cf_read_settings(&out);
        ok = ok && !out.failed && strstr(output, "StickSpeed = 100\r\n");
        check(ok, "an unset pointing stick setting is left out, a set one is written");
        if (ok) puts("PASS an unset pointing stick setting is left out, a set one is written");
    }
    setting_name = NULL;
}

static void test_driver_image_paths(void)
{
    static const struct { const char *input, *path, *line, *test; DWORD type; } cases[] = {
        { "\\SystemRoot\\custom\\rdcps2.sys", "A:\\WINNT\\custom\\rdcps2.sys",
          "File: rdcps2.sys\r\n", "NT resolves native SystemRoot ImagePath", REG_SZ },
        { "%windir%\\custom\\RDCHIDI.SYS", "A:\\WINNT\\custom\\RDCHIDI.SYS",
          "File: RDCHIDI.SYS\r\n", "NT expands windir ImagePath", REG_EXPAND_SZ },
        { "custom\\RDCHIDI.SYS", "A:\\WINNT\\custom\\RDCHIDI.SYS",
          "File: RDCHIDI.SYS\r\n", "NT resolves other Windows-relative ImagePath", REG_SZ },
        { "Z:\\Windows\\RDCHIDI.SYS", "", "File: <unreadable>\r\n",
          "NT skips a mapped remote ImagePath", REG_SZ },
        { "C:\\Private Folder\\PRIVATE-USB-SERIAL.sys", "C:\\Private Folder\\PRIVATE-USB-SERIAL.sys",
          "File: renamed driver file\r\n",
          "NT withholds a private ImagePath basename", REG_SZ },
        { "System32\\custom\\rdcps2.sys", "A:\\WINNT\\System32\\custom\\rdcps2.sys",
          "File: rdcps2.sys\r\n", "NT resolves Windows-relative ImagePath", REG_SZ },
        { "\\??\\C:\\Private Folder\\rdcps2.sys", "C:\\Private Folder\\rdcps2.sys",
          "File: rdcps2.sys\r\n", "NT resolves DOS-device ImagePath", REG_SZ },
        { "\"%SystemRoot%\\custom\\rdcps2.sys\"", "A:\\WINNT\\custom\\rdcps2.sys",
          "File: rdcps2.sys\r\n", "NT resolves quoted expandable ImagePath", REG_EXPAND_SZ },
        { "C:/Private Folder/rdcps2.sys", "C:/Private Folder/rdcps2.sys",
          "File: rdcps2.sys\r\n", "NT uses configured absolute ImagePath", REG_SZ },
        { NULL, "A:\\WINNT\\System32\\drivers\\platps2.sys",
          "File: platps2.sys\r\n", "NT uses default only for absent ImagePath", 0 },
        { "C:\\Private Folder\\rdcps2.sys:PersonalStream", "", "File: <unreadable>\r\n",
          "NT skips an ImagePath alternate stream", REG_SZ },
        { "\"C:\\Private Folder\\rdcps2.sys\" user-info", "", "File: <unreadable>\r\n",
          "NT skips an ImagePath with trailing command text", REG_SZ },
        { "\\??\\custom\\RDCHIDI.SYS", "", "File: <unreadable>\r\n",
          "NT rejects a relative DOS-device ImagePath", REG_SZ },
        { "U:\\Windows\\RDCHIDI.SYS", "", "File: <unreadable>\r\n",
          "NT rejects an unknown image drive", REG_SZ },
        { "C:\\Private|Folder\\RDCHIDI.SYS", "", "File: <unreadable>\r\n",
          "NT rejects a pipe in ImagePath", REG_SZ },
        { "C:\\Private<Folder\\RDCHIDI.SYS", "", "File: <unreadable>\r\n",
          "NT rejects a less-than sign in ImagePath", REG_SZ },
        { "C:\\Private>Folder\\RDCHIDI.SYS", "", "File: <unreadable>\r\n",
          "NT rejects a greater-than sign in ImagePath", REG_SZ },
        { "C:\\Private Folder\\touch-oem.sys", "C:\\Private Folder\\touch-oem.sys",
          "File: renamed driver file\r\n", "NT hashes a renamed local service image", REG_SZ },
        { "bad", "", "File: <unreadable>\r\n",
          "NT skips version for a wrong-type ImagePath", REG_MULTI_SZ }
    };
    unsigned i;
    int ok;

    app.vxd = 0;
    mock_driver_key = hash_path_fixture = 1;
    strcpy(app.windows, "A:\\WINNT");
    strcpy(app.system, "A:\\WINNT\\System32");
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        driver_image = cases[i].input;
        driver_image_type = cases[i].type;
        version_path[0] = hashed_path[0] = 0;
        reset();
        driver_service_image(&out, "platps2", NULL, 1, NULL);
        ok = !out.failed && !version_path[0] &&
             !strcmp(hashed_path, cases[i].path) &&
             strstr(output, cases[i].path[0] ? "SHA-256: BA7816BF" : "SHA-256: <unreadable>") &&
             strstr(output, cases[i].line) && !strstr(output, "Private Folder") &&
             !strstr(output, "WINNT") && !strstr(output, "SystemRoot");
        if (!ok) printf("Version lookup [%s], report [%s]\n", version_path, output);
        check(ok, cases[i].test);
        if (ok) printf("PASS %s\n", cases[i].test);
    }
    driver_image = "C:\\RDCHIDI.SYS";
    driver_image_type = REG_SZ;
    malformed_image = 1;
    version_path[0] = hashed_path[0] = 0;
    reset();
    driver_service_image(&out, "platps2", NULL, 1, NULL);
    check(!version_path[0] && !hashed_path[0] && strstr(output, "File: <unreadable>"),
          "NT refuses an ImagePath with embedded NUL");
    malformed_image = 0;
    mock_driver_key = hash_path_fixture = 0;
    app.windows[0] = app.system[0] = 0;
}

static void test_nt_driver_fields(void)
{
    static const struct {
        LONG key_error, start_error;
        int version, state;
        const char *lines, *name;
    } cases[] = {
        { ERROR_ACCESS_DENIED, ERROR_SUCCESS, 1, 1,
          "Start type: <unreadable>\r\nFile: <unreadable>\r\nFile version: <unreadable>\r\n"
          "Service state: 4\r\n",
          "NT driver section shows unreadable fields when the service key cannot be read" },
        { ERROR_SUCCESS, ERROR_ACCESS_DENIED, 1, 1,
          "Start type: <unreadable>\r\nFile: platps2.sys\r\nFile version: 5.1.0.42\r\nFile build: 55667788\r\n"
          "Service state: 4\r\n",
          "NT driver section shows unreadable Start and is incomplete" },
        { ERROR_SUCCESS, ERROR_SUCCESS, 0, 1,
          "Start type: 50462976\r\nFile: platps2.sys\r\nFile version: <unreadable>\r\n"
          "Service state: 4\r\n",
          "NT driver section shows missing file version and is incomplete" },
        { ERROR_SUCCESS, ERROR_SUCCESS, 1, 0,
          "Start type: 50462976\r\nFile: platps2.sys\r\nFile version: 5.1.0.42\r\nFile build: 55667788\r\n"
          "Service state could not be read.\r\n",
          "NT driver section shows unreadable service state and is incomplete" },
        { ERROR_SUCCESS, ERROR_SUCCESS, 1, 1,
          "Start type: 50462976\r\nFile: platps2.sys\r\nFile version: 5.1.0.42\r\nFile build: 55667788\r\n"
          "Service state: 4\r\n",
          "NT driver section is complete when all fields are read" }
    };
    struct report_context ctx = {0};
    unsigned i;
    int ok;

    app.vxd = 0;
    mock_driver_key = 1;
    driver_image = NULL;
    strcpy(app.windows, "A:\\WINNT");
    strcpy(app.system, "A:\\WINNT\\System32");
    start_type = REG_DWORD;
    start_size = 4;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        mock_driver_key_error = cases[i].key_error;
        start_error = cases[i].start_error;
        fixture_file_version = cases[i].version;
        mock_driver_state = cases[i].state;
        reset();
        ok = read_part(&ctx, CF_READ_DRIVERS, &out) ==
             (mock_driver_key_error == ERROR_SUCCESS && start_error == ERROR_SUCCESS &&
              fixture_file_version && mock_driver_state);
        ok = ok && strstr(output, cases[i].lines) != NULL;
        check(ok && !out.failed, cases[i].name);
        if (ok && !out.failed) printf("PASS %s\n", cases[i].name);
    }
    mock_driver_key_error = start_error = ERROR_SUCCESS;
    mock_driver_key = fixture_file_version = mock_driver_state = 0;
    app.system[0] = app.windows[0] = 0;
}

static void test_i2c_interface_reason(void)
{
    static const char why[] = "Why: the platform's I2C interface cannot be read";
    struct report_context ctx = {0};
    int devices_ok, ok;

    app.vxd = 1;
    app.caps = RDCHCAP_GET_DIAGNOSTICS | RDCHCAP_LIST_DEVICES;
    test_refusal_reply = 1;
    test_i2c_reason = RDCH_REASON_PLATFORM_TOO_OLD;
    reset();
    devices_ok = read_part(&ctx, CF_READ_DEVICES, &out) && strstr(output, why);
    reset();
    ok = read_part(&ctx, CF_READ_REFUSALS, &out) && strstr(output, why) && devices_ok;
    check(ok, "Devices and refusal report use the reason 11 wording");
    if (ok) puts("PASS Devices and refusal report use the reason 11 wording");
    test_i2c_reason = 0;
    test_refusal_reply = 0;
    app.caps = 0;
    app.vxd = 0;
}

static void test_devices_page_evidence(void)
{
    struct report_context report = {0};
    char page[sizeof(output)];
    int ok;

    app.vxd = 1;
    app.caps = RDCHCAP_LIST_DEVICES;
    test_refusal_reply = 2;
    reset();
    cf_read_devices(&out);
    strcpy(page, output);
    reset();
    read_part(&report, CF_READ_DEVICES, &out);
    ok = !out.failed && report.device_count == 1 &&
         strstr(output, "Model: Example Pad\r\n") &&
         strstr(output, "PNP id: ABC0001\r\n") &&
         strstr(output, "Route: ") && strstr(output, "Capabilities: ") &&
         strstr(output, "Buttons: 3\r\n") &&
         strstr(output, "Recovered PS/2 aux bytes: 12\r\n") &&
         !strncmp(page, output, strlen(page)) && strstr(output, "Status\r\n");
    check(ok, "Devices page shows the same detection evidence as the report");
    if (ok) puts("PASS Devices page shows the same detection evidence as the report");
    test_refusal_reply = 0;
    app.caps = 0;
    app.vxd = 0;
}

static unsigned touch9x_me, touch9x_mode;
static const char touch9x_usb[] = "USB\\VID_1209&PID_0005\\TW0001-0000:00:03.0-1";
/* Modes 4 to 6 put a USB interface node between the second collection
 * and the RDCTOUCH parent: in mode 4 its class key names hidusb.sys, in
 * mode 5 its class key cannot be opened, and in mode 6 its class key
 * opens under *ntkern with no NTMPDriver value. */
static const char touch9x_mi[] = "USB\\VID_1209&PID_0005&MI_01\\0000";
static const char *const touch9x_ids[][3] = {
    {"HID\\VID_1209&PID_0005\\0000USB&VID_1209&PID_0005&TW0001-0000:00:03.0-1",
     "HID\\VID_1209&PID_0005\\0001USB&VID_1209&PID_0005&TW0001-0000:00:03.0-1",
     "HID\\VID_1209&PID_0005\\0002USB&VID_1209&PID_0005&TW0001-0000:00:03.0-1"},
    {"HID\\VID_1209&PID_0005&COL01\\0000USB&VID_1209&PID_0005&TW0001-0000:00:03.0-1",
     "HID\\VID_1209&PID_0005&COL02\\0001USB&VID_1209&PID_0005&TW0001-0000:00:03.0-1",
     "HID\\VID_1209&PID_0005&COL03\\0002USB&VID_1209&PID_0005&TW0001-0000:00:03.0-1"}
};
static const char *const touch9x_keys[][3] = {
    {"HID\\0001", "HID\\0002", "Mouse\\0001"},
    {"HIDClass\\0001", "HIDClass\\0002", "Mouse\\0001"}
};

static ULONG WINAPI touch9x_id(ULONG node, PCHAR id, ULONG cap, ULONG flags)
{
    check(cap == CF_PNP_BUFFER && !flags, "bounded legacy instance read");
    if (node > 4 || (node == 4 && touch9x_mode < 4)) return 0x0d;
    strcpy(id, node == 4 ? touch9x_mi : node == 3 ? touch9x_usb : touch9x_ids[touch9x_me][node]);
    return 0;
}

static ULONG WINAPI touch9x_parent(PULONG parent, ULONG node, ULONG flags)
{
    check(!flags, "legacy parent lookup uses default flags");
    if (touch9x_mode >= 4 && (node == 1 || node == 4)) {
        *parent = node == 1 ? 4 : 3;
        return 0;
    }
    if (node >= 3) return 0x0d;
    *parent = 3;
    return 0;
}

static ULONG WINAPI touch9x_status(PULONG status, PULONG problem, ULONG node, ULONG flags)
{
    if (node > 4 || flags) return 0x0d;
    *status = 0x19886aceUL;
    *problem = 0;
    return 0;
}

static ULONG WINAPI touch9x_cm_property(ULONG node, ULONG property, PULONG type,
                                       void *data, PULONG size, ULONG flags)
{
    const char *value;
    ULONG n;
    if (node > 4 || flags) return 0x0d;
    if (property != 10) return 0x25;
    /* Each table row covers nodes 0 to 2; the interface cases are chosen
     * before the table is indexed. */
    if (touch9x_mode >= 4 && node == 4)
        value = touch9x_mode == 4 ? touch9x_keys[touch9x_me][1] :
                touch9x_mode == 6 ? (touch9x_me ? "HIDClass\\0003" : "HID\\0003") :
                touch9x_me ? "HIDClass\\0004" : "HID\\0004";
    else if (touch9x_mode >= 4 && node == 1) value = "HID\\0009";
    else if (node == 3) value = fixture_driver;
    else if (node < 3) value = touch9x_keys[touch9x_me][node];
    else return 0x0d;
    n = strlen(value) + 1;
    if (*size < n) return 0x1a;
    memcpy(data, value, n);
    *size = n;
    *type = REG_SZ;
    return 0;
}

static BOOL WINAPI touch9x_property(HDEVINFO set, PSP_DEVINFO_DATA node, DWORD property,
                                    PDWORD type, PBYTE data, DWORD cap, PDWORD size)
{
    static const char model[] = "USB\\VID_1209&PID_0005&REV_0100,USB\\VID_1209&PID_0005";
    (void)set;
    if (property == SPDRP_HARDWAREID && node->DevInst == 3 && cap >= sizeof model) {
        *type = REG_SZ;
        *size = sizeof model;
        memcpy(data, model, *size);
        return TRUE;
    }
    hid_error = ERROR_INVALID_DATA;
    return FALSE;
}

static BOOL WINAPI touch9x_interface(HDEVINFO set, PSP_DEVINFO_DATA node, const GUID *guid,
                                     DWORD index, PSP_DEVICE_INTERFACE_DATA iface)
{
    if (index < 3) return hid_interface(set, node, guid, index, iface);
    hid_error = ERROR_NO_MORE_ITEMS;
    return FALSE;
}

static BOOLEAN WINAPI touch9x_attributes(HANDLE file, CF_HIDD_ATTRIBUTES *attr)
{
    hid_attributes(file, attr);
    attr->VendorID = 0x1209;
    attr->ProductID = 0x0005;
    return TRUE;
}

static LONG WINAPI touch9x_caps(CF_HID_PREPARSED data, CF_HIDP_CAPS *caps)
{
    static const USHORT lengths[] = {8, 9, 6};
    unsigned i = (unsigned)data - 1;
    caps->UsagePage = 1;
    caps->Usage = i == 1 ? 6 : 2;
    caps->InputReportByteLength = lengths[i];
    return CF_HIDP_SUCCESS;
}

static void test_touch9x_ownership(void)
{
    static struct cf_hid_fact facts[CF_HID_LIMIT];
    static struct report_context ctx;
    struct cf_pnp_node physical = {0};
    struct report_device *device = &ctx.detail[0];
    unsigned count, i, mode;
    const char *link;

    physical.data.DevInst = 3;
    /* Every block allocated through the inventory hooks is counted, so a
     * case that leaves its ancestry cache allocated is reported. */
    inventory_fail_at = (unsigned)-1;
    for (touch9x_me = 0; touch9x_me < 2; ++touch9x_me) for (mode = 0; mode < 7; ++mode) {
        check(!ctx.pnp_index.ancestry, "the previous legacy ownership case released its ancestry cache");
        memset(&ctx, 0, sizeof ctx);
        inventory_allocations = inventory_live = 0;
        touch9x_mode = mode;
        /* Modes 3 and 4: the second collection, or its USB interface,
         * names hidusb.sys under the RDCTOUCH parent. Mode 5: the class
         * key of that interface cannot be read. Mode 6: that interface
         * names no minidriver, so its collection inherits RDCTOUCH. */
        fixture_hidusb = mode >= 3;
        fixture_driver = touch9x_me ? "HIDClass\\0000" : "HID\\0000";
        fixture_touch_stack = mode == 1 ? 2 : 1;
        app.vxd = 1;
        ctx.detail_count = 1;
        ctx.source[0].driver = RDCH_DRV_TOUCH;
        device->item.route = RDCH_ROUTE_USB;
        device->item.state = RDCH_STATE_SERVED;
        device->address[0] = 0x1209;
        device->address[1] = 0x0005;
        /* With the interface number unknown, a collection below the
         * interface node of modes 4 to 6 is a candidate for the entry. */
        if (mode >= 4) device->address[2] = RDCH_UNKNOWN;
        device->revision = 0x0100;
        device->usage_known = 1;
        device->usage_page = 0x0d;
        device->usage = 4;
        device->tied = mode == 2;
        ctx.pnp_index.nodes = &physical;
        ctx.pnp_index.count = ctx.pnp_index.complete = 1;
        ctx.pnp_index.set[0] = (HDEVINFO)8;
        ctx.readers.index = &ctx.pnp_index;
        ctx.readers.pnp.devices = hid_devices;
        ctx.readers.pnp.next_interface = touch9x_interface;
        ctx.readers.pnp.detail = hid_detail;
        ctx.readers.pnp.property = touch9x_property;
        ctx.readers.pnp.destroy = hid_destroy;
        ctx.readers.pnp.parent = touch9x_parent;
        ctx.readers.pnp.id = touch9x_id;
        ctx.readers.pnp.status = touch9x_status;
        ctx.readers.pnp.cm_property = touch9x_cm_property;
        ctx.readers.hid.guid = hid_get_guid;
        ctx.readers.hid.attributes = touch9x_attributes;
        ctx.readers.hid.preparsed = hid_preparsed;
        ctx.readers.hid.free_preparsed = hid_free;
        ctx.readers.hid.caps = touch9x_caps;
        ctx.readers.hid.links = hid_links;
        ctx.readers.hid.values = hid_values;
        ctx.readers.hid.buttons = hid_buttons;
        ctx.readers.io.open = hid_open;
        ctx.readers.io.close = hid_close;
        ctx.readers.io.error = hid_last_error;
        hid_mode = hid_reverse = hid_pnp_fixture = hid_opened = hid_freed = hid_closed = 0;

        report_usb_routes(&ctx);
        check(device->node_known == (mode != 1) && (!device->node_known || device->node == 3),
              "legacy USB device links through its verified class key");
        reset();
        cf_hid_report(&out, &ctx.readers, &ctx.budget, facts, &count, report_hid_owner, &ctx);
        check(count == 3 && !strstr(output, "TW0001") &&
              hid_opened == 3 && hid_freed == 3 && hid_closed == 3,
              "legacy collection enumeration and private instance handling");
        for (i = 0; i < count; ++i)
            check(facts[i].physical_known && facts[i].physical == 3 &&
                  facts[i].legacy_touch_parent == (mode != 1 && !(mode >= 3 && mode <= 5 && i == 1)) &&
                  (mode < 4 || i != 1 || facts[i].interface_known),
                  "legacy collection inherits only a verified RDC parent binding");
        link = strstr(output, "see Device 0");
        if (mode == 0)
            check(link && strstr(link + 1, "see Device 0") && !strstr(output, "HID VID: 1209"),
                  "legacy translated collections link without publishing Windows HID capabilities");
        else if (mode == 6)
            check(link && strstr(link + 1, "see Device 0") && !strstr(output, "HID VID: 1209") &&
                  device->node_known && device->node == 3,
                  "an interface class key under *ntkern with no NTMPDriver passes the RDCTOUCH parent binding to its collection");
        else if (mode == 1)
            check(!link && strstr(output, "HID VID: 1209h"),
                  "a Windows minidriver parent leaves its collections with Windows");
        else if (mode == 2)
            check(!link && !strstr(output, "HID VID: 1209") &&
                  strstr(output, "The matching Device entry could not be identified."),
                  "a tied legacy device withholds the ordinal and duplicate capabilities");
        else {
            const char *second = link ? strstr(link + 1, "see Device 0") : NULL;
            check(second && !strstr(second + 1, "see Device 0") && strstr(output, "HID VID: 1209h") &&
                  device->node_known && device->node == 3,
                  mode == 5 ? "an unread interface class key below an RDCTOUCH parent gives its collection no inherited link" :
                  "an explicit hidusb.sys binding below an RDCTOUCH parent keeps its collection with Windows");
        }
        /* The index node is borrowed; only the ancestry cache is owned. */
        check(ctx.pnp_index.ancestry != NULL, "legacy ownership case fills the ancestry cache");
        if (ctx.pnp_index.ancestry) inventory_free(ctx.pnp_index.ancestry);
        ctx.pnp_index.ancestry = NULL;
        check(inventory_allocations && !inventory_live,
              "legacy ownership case frees every block it allocated");
    }
    inventory_fail_at = inventory_allocations = inventory_live = 0;
    fixture_touch_stack = fixture_hidusb = 0;
    touch9x_mode = 0;
    fixture_driver = NULL;
}

static void test_report_stack_cases(void)
{
    struct report_context ctx = {0};
    unsigned count = 1, shown = 0;
    struct touch_refusals touch;
    struct cf_pnp_node node;

    touch.out = &out;
    touch.report = &ctx;
    touch.shown = &shown;

    app.vxd = 1;
    app.caps = 0;
    ctx.readers.pnp.devices = mock_pnp_open;
    ctx.readers.pnp.node = mock_pnp_next;
    ctx.readers.pnp.destroy = mock_pnp_close;
    ctx.readers.io.error = hid_last_error;
    report_usb_routes(&ctx);
    check(!ctx.pnp_index.nodes && !ctx.budget.calls,
          "Devices skips building the PnP index without served USB");
    app.os.dwMajorVersion = 4;
    app.os.dwMinorVersion = 10;
    app.os.dwBuildNumber = 2222;
    ctx.r4_ready = 1;
    reset();
    read_part(&ctx, CF_READ_OTHER_USB, &out);
    check(ctx.pnp_index.nodes && ctx.budget.calls,
          "USB inventory acquires the PnP index when it needs it");
    cf_r4_free_index(&ctx.pnp_index, &ctx.readers);

    ctx.detail_count = 1;
    ctx.detail[0].item.route = RDCH_ROUTE_USB;
    ctx.detail[0].item.state = RDCH_STATE_SERVED;
    ctx.source[0].driver = RDCH_DRV_TOUCH;
    ctx.pnp_index.nodes = &node;
    ctx.pnp_index.complete = 1;
    ctx.readers.pnp.property = mock_pnp_property;
    inventory_fail_at = 1;
    inventory_allocations = inventory_live = 0;
    report_usb_routes(&ctx);
    check(inventory_allocations == 1 && !inventory_live && !ctx.detail[0].node_known,
          "USB route allocation failure leaves the row unjoined");
    cf_zero(&ctx, sizeof ctx);

    inventory_fail_at = 1;
    inventory_allocations = inventory_live = report_file_opens = 0;
    check(cf_export_report("ignored", "", CREATE_NEW, NULL, NULL, CF_EXPORT_ORDINARY) ==
          CF_FAILED && !report_file_opens && inventory_allocations == 1 && !inventory_live,
          "Report context allocation failure leaves the destination unopened");
    inventory_allocations = 0;
    check(!cf_visit_details(NULL, NULL, &count, CF_EXPORT_ORDINARY) && !count &&
          inventory_allocations == 1 && !inventory_live,
          "Details context allocation failure leaves no rows");
    inventory_allocations = 0;
    reset();
    check(!cf_read_devices(&out) && !used && inventory_allocations == 1 && !inventory_live,
          "Devices context allocation failure releases scratch");
    inventory_allocations = 0;
    reset();
    check(!cf_read_refusals(&out) && inventory_allocations == 1 && !inventory_live,
          "Refusals context allocation failure releases scratch");
    inventory_fail_at = 2;
    inventory_allocations = 0;
    app.caps = RDCHCAP_LIST_DEVICES;
    reset();
    check(!cf_read_refusals(&out) && inventory_allocations == 2 && !inventory_live,
          "Refusals list allocation failure releases its context");
    inventory_fail_at = 1;
    inventory_allocations = 0;
    check(!collect_devices(&ctx) && !ctx.detail_count && inventory_allocations == 1 && !inventory_live,
          "Device collection allocation failure leaves no partial rows");
    close_sources(&ctx);
    inventory_allocations = 0;
    app.vxd = 0;
    app.os.dwMajorVersion = 3;
    reset();
    check(!read_devices(&out, NULL) && inventory_allocations == 1 && !inventory_live,
          "Devices list allocation failure releases scratch");
    inventory_allocations = 0;
    check(!registry_refusals(&out, (HKEY)CLASS_KEY, cf_refusal, &shown, NULL, 0) &&
          inventory_allocations == 1 && !inventory_live,
          "Registry refusal scratch allocation failure leaves no rows");
    inventory_allocations = 0;
    check(!touch_refusal_key(&touch, (HKEY)CLASS_KEY) &&
          inventory_allocations == 1 && !inventory_live,
          "USB refusal scratch allocation failure leaves no rows");
    inventory_allocations = 0;
    check(!settings_values(&out, (HKEY)CLASS_KEY, &shown, 1) &&
          inventory_allocations == 1 && !inventory_live,
          "Settings scratch allocation failure leaves no rows");
    inventory_allocations = 0;
    wow_reads = 0;
    check(!image_hash(&out, &image_id) && inventory_allocations == 1 && !inventory_live,
          "Image hash allocation failure produces no digest");
    inventory_fail_at = 0;
    app.caps = 0;
    app.vxd = 0;
    app.os.dwMajorVersion = 5;
}

#include "treportdetail.inc"
