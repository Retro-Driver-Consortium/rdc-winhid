/* SPDX-License-Identifier: GPL-2.0-or-later */
/* What the Setup window says for each code. All of it is Draft. */
#include "wizpage.h"

int wz_early_nt(void)
{
    DWORD version = GetVersion();

    return !(version & 0x80000000UL) && LOBYTE(LOWORD(version)) == 3;
}

const char *const wiz_controllers[] = {
    "auto", "elo", "mtouch", "penmount", "egalax", "elo6b", "elo4b", "elo3b", "penmount6000",
    "penmount3000"
};

unsigned wiz_controller_count(void)
{
    return sizeof(wiz_controllers) / sizeof(wiz_controllers[0]);
}

const char *wz_controller_name(unsigned which)
{
    static const char *const names[] = {
        "Find it by itself", "ELO SmartSet", "MicroTouch", "PenMount", "eGalax", "ELO, 6 bytes",
        "ELO, 4 bytes", "ELO, 3 bytes", "PenMount 6000", "PenMount 3000"
    };
    return which < sizeof(names) / sizeof(names[0]) ? names[which] : names[0];
}

const char *wz_device_name(int kind)
{
    static const char *const names[WK_KINDS] = {
        "Touch pad or mouse, PS/2", "Touch pad, SMBus", "Touch pad, touch screen or keyboard, I2C",
        "Game pad, USB", "Touch pad, USB", "Touch screen, USB", "USB touch panels and Wacom tablets",
        "Apple USB trackpads", "ELAN I2C touch screens", "Touch screen, serial"
    };
    return kind >= 0 && kind < WK_KINDS ? names[kind] : "";
}

const char *wz_device_use(const struct wiz_row *row)
{
    static const char *const uses[WK_KINDS] = {
        "Built-in pad or mouse: tapping, scrolling, gestures.",
        "The same built-in pad, but it can feel more fingers.",
        "Built into newer laptops and tablets.",
        "Xbox 360 pads and pads of the same kind.",
        "Tapping, scrolling and gestures.",
        "Touch, calibration and gestures.",
        "Some older USB touch panels and Wacom pen tablets.",
        "Tapping, scrolling and gestures.",
        "Touch, calibration and gestures.",
        "On a COM port: ELO, MicroTouch, PenMount, eGalax."
    };
    if (row->kind == WK_PS2 && row->keyboard) return "Built-in pad or mouse, and the PS/2 keyboard.";
    return row->kind < WK_KINDS ? uses[row->kind] : "";
}

const char *wz_reason(int reason)
{
    static const char *const texts[WR_REASONS] = {
        "",
        "Stays with the driver of its maker.",
        "Stays with the driver of Windows.",
        "Works with Windows. Tick this row yourself to use our driver.",
        "Installed. Only Remove everything takes it out.",
        "Not plugged in now. Its driver stays.",
        "Setup cannot look for it now. Tick it if you have one.",
        "Install rdc-winwdm and rdc-usb-windows first.",
        "Install rdc-winwdm first.",
        "Install rdc-usb-windows first.",
        "Install a newer rdc-winwdm first.",
        "Set up rdc-winwdm first: Details says how.",
        "SYSTEM.INI names the mouse driver of another maker.",
        "Does not work beside the USB supplement of Windows 95.",
        "A file for it is missing in this package.",
        "The I2C controller driver on this PC cannot be used.",
        "Not found: this PC has no I2C controller.",
        "Known after the first restart. Then run Setup again.",
        "Works as a plain mouse: an option of the driver says so.",
        "Windows does not run the keyboard with its own driver.",
        "Tick the I2C row first.",
        "Windows must be restarted for it.",
        "A newer driver file is in Windows already. It stays."
    };
    return reason > 0 && reason < WR_REASONS ? texts[reason] : "";
}

const char *wz_cause(int cause)
{
    static const char *const texts[WC_CAUSES] = {
        "", "it could not be installed.", "Windows refused access.", "Windows did not find it again.",
        "its driver did not start.", "you did not allow Windows to install it.",
        "Windows did not take the driver from Setup.", "Setup could not open or read the port.",
        "a file is in use.", "Windows did not finish it in time.", "no I2C controller was found.",
        "Windows' own joystick driver is missing. Have the Windows CD ready.",
        "no joystick is free. In Control Panel, Joystick, set one to None.",
        "rdc-winwdm could not be prepared.", "the disk could not be written.",
        "files of Windows are missing. Have the Windows CD ready.",
        "an earlier driver file could not be put back.", "it was changed by someone else.",
        "its driver package could not be used.", "a file could not be copied.",
        "the touch screen is not calibrated yet.", "Setup could not write its record.",
        "Program Manager did not take the menu items."
    };
    return cause > 0 && cause < WC_CAUSES ? texts[cause] : "";
}

const char *wz_folder_text(int code)
{
    switch (code) {
    case WD_HELD: return "This folder has files in it. Choose a new or an empty folder.";
    case WD_DISK: return "Choose a folder on a hard disk of this PC.";
    case WD_WINDOWS: return "Choose a folder outside the Windows folder.";
    case WD_LINK: return "Choose a folder that is not a link to another place.";
    case WD_NAME: return "This name does not work. Use letters, digits, - and _, for example D:\\TOOLS\\WINHID";
    case WD_SHORT: return "This disk takes only short names: up to 8 letters, or 8, a dot and 3 more. No spaces. Example: D:\\TOOLS\\WINHID";
    case WD_BLANK: return "This Windows needs a folder name without spaces.";
    case WD_LONG: return "The name is too long. At most 80 characters, disk included.";
    case WD_UNREAD: return "Setup cannot read this folder.";
    }
    return "";
}

const char *wz_programs(void)
{
    return wz_early_nt() ? "RDC WinHID Settings, and the status window" :
                           "RDC WinHID Settings, and the icon beside the clock";
}

void wz_stop_say(int code, struct wz_stop_text *t)
{
    static const struct wz_stop_text texts[WX_CODES] = {
        { "Setup needs administrator rights",
          "Windows lets only an administrator install drivers. You are logged on as an ordinary user.",
          { "Log off and log on as an administrator.", "Run Setup again." } },
        { "This Windows is not supported",
          "RDC WinHID is for Windows 95, 98 and Me, for Windows NT 3.1 to 4.0, and for Windows 2000 to 7 on Intel and AMD processors.",
          { "Use the drivers that came with this Windows." } },
        { "This is the Setup for another Windows",
          "This SETUP.EXE is for %s. You have %s.",
          { "Run SETUP.EXE in the top folder of the package. It starts the right one." } },
        { "Windows must be restarted first",
          "An earlier change to these files ends when Windows restarts.",
          { "Restart Windows.", "Run Setup again." } },
        { "The package is not complete",
          "A file of RDC WinHID is missing or damaged. Its name is in the log.",
          { "Extract the whole package again, with all its folders.", "Run SETUP.EXE in its top folder." } },
        { "Windows does not load these drivers",
          "64-bit Windows loads drivers of small groups like ours only in Test Mode. Test Mode is off now.",
          { "Turn Test Mode on. The file readme.txt says how.", "Restart Windows.", "Run Setup again." } },
        { "Windows does not trust the signature",
          "Windows does not know who signed these drivers.",
          { "Add the certificate of this package. The file readme.txt says how.", "Run Setup again." } },
        { "Windows does not load these drivers",
          "Secure Boot is on. It protects Windows against changed startup files, and with it Windows does not load these drivers.",
          { "Turn Secure Boot off in the BIOS or UEFI settings only if you accept that. If BitLocker protects this PC, have its recovery key ready first.",
            "Run Setup again." } },
        { "Windows does not load these drivers",
          "Memory integrity is on. It protects Windows against harmful drivers, and with it Windows does not load these drivers.",
          { "Turn it off only if you accept that: Windows Security, Device security, Core isolation.",
            "Restart Windows.", "Run Setup again." } },
        { "RDC WinHID is in use",
          "The RDC WinHID status program is still running, perhaps for another user who is logged on.",
          { "Close RDC WinHID Settings and the status program, for every user.", "Choose Try again." } },
        { "Another RDC program is at work",
          "Another RDC WinHID Setup is open, or the settings window is just saving.",
          { "Finish or close it.", "Choose Try again." } },
        { "A newer version is installed",
          "RDC WinHID %s is on this PC. This package is older: %s.",
          { "Keep the newer version. Then there is nothing to do.", "Or remove it first, then run this Setup again." } },
        { "RDC WinHID is not installed",
          "Setup found nothing that it could remove or check.",
          { "To install RDC WinHID, run SETUP.EXE of the package." } },
        { "Older input drivers are in the way",
          "An older package of RDC installed drivers for the same devices.",
          { "Remove the older platform input drivers.", "Restart Windows.", "Run Setup again." } },
        { "Another driver is in the way",
          "Another driver or program has this device or this setting.",
          { "Remove that driver, or run Setup again and leave the device out." } },
        { "Setup cannot bring the old driver back",
          "What Setup kept of the driver for %s is missing or damaged. A change now could leave the device without a driver.",
          { "Leave RDC WinHID installed.", "Send us the log." } },
        { "Setup cannot read this Windows",
          "Setup could not read the settings or the drivers of this Windows.",
          { "Restart Windows and run Setup again.", "If it happens again, send us the log." } },
        { "These options do not fit", "", { 0 } },
        { "The folder of RDC WinHID cannot be read",
          "RDC WinHID is installed in %s. Setup cannot read this folder.",
          { "Connect that disk, or give the folder its old name.", "Run Setup again." } },
        { "RDC WinHID is in another folder",
          "RDC WinHID is installed in %s. An installation cannot be moved.",
          { "To install in another folder, remove RDC WinHID first." } },
        { "This folder cannot be used", "%s", { "Run Setup again with another folder." } },
        { "RDC WinHID is in use",
          "The status program did not let go of its keys.",
          { "Restart Windows.", "Run Setup again." } },
        { "Another RDC WinHID Setup is open",
          "Two Setups cannot work at the same time.",
          { "Finish or close the other one.", "Choose Try again." } },
        { "This PC keeps changing",
          "Each time Setup had made its list, something on this PC was different, for example a device came or went.",
          { "Wait until Windows is done with new devices. Then choose Try again." } },
        { "Setup cannot go on", "", { 0 } }
    };
    *t = texts[code >= 0 && code < WX_CODES ? code : WX_TEXT];
}

const char *wz_say(struct wz_page *page, const char *form, const char *a, const char *b)
{
    unsigned at = page->used;
    const char *in = a;

    if (at + 2 >= WZ_POOL) {
        page->overflow = 1;
        return "";
    }
    while (*form && page->used + 2 < WZ_POOL) {
        if (form[0] == '%' && form[1] == 's') {
            for (; in && *in && page->used + 2 < WZ_POOL; ++in) page->pool[page->used++] = *in;
            in = b;
            form += 2;
        } else
            page->pool[page->used++] = *form++;
    }
    if (*form) page->overflow = 1;
    page->pool[page->used++] = 0;
    return page->pool + at;
}
