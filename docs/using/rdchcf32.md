# Keyboards and Pointing Devices (RDC)

RDCHCF32 is the Win32 Devices page and troubleshooting client. Its title is
RDC WinHID Settings and the version. The window and the command line use the
same report and snapshot writers.
## From the window

1. Open RDCHCF32.EXE. The Devices page shows each input device on two
   lines: its name, as Windows has it, and whose driver it runs and how it
   does, as in "RDC WinHID driver, working" or "Windows driver, not working
   (problem 10)". A line says only what is known of that device: where the
   driver cannot be told it is left out, and "No driver" is said only where
   Windows says so. "Switched off" is our driver's input turned off by a
   setting. On Windows NT 3.1 to 3.51 no state is shown. Two devices of one
   name are numbered. A "Status" part appears only when there is something
   to know or do: a touch screen to calibrate, or a fault our driver reports
   that cannot be tied to one device of the list. The report has the
   detail: the detection evidence, refusal records and status values. On
   Windows NT 3.1 to 4.0 the list does not show a USB touch pad. Its
   settings are in the same window, under "Touch pad settings...".
2. To change DebugLevel, select the driver if there is a driver list,
   select 0 (off), 1 (normal) or 2 (diagnostic), then choose Set log level.
   RDCHID on Windows 95, 98 and Me applies the level immediately and saves
   it in the machine settings. On NT the registry change takes effect
   the next time the driver starts. The level list and Set log level
   are disabled for platps2, platsmb and plathidi, which use the legacy
   NT log scale. For winhid, level 2 fills the log quickly and adds
   report lines with packet bytes for PS/2 aux and SMBus pads. HID over
   I2C contributes setup and bus diagnostics only.
   The winhid log never records typed keys.
3. Choose File > View log... to read the start head and then the ring,
   oldest first. File > View log is available on Windows 95, 98 and Me and
   grey on other systems. Use Refresh to update the view. Save... reads the log
   again before writing it. The viewer, Save... and /log show the
   packet warning before the log when that answer is at level 2.
   When the driver answers at level 0 or 1,
   the viewer and log exports replace each run of pointer or touch
   packet lines with "Withheld below log level 2." This also applies
   to the log in a report or quick save and to /log output.
4. Choose File > Save Report... or press Ctrl+S. The report is one text
   file. Its last lines give any incomplete sections. It contains a
   driver's log once, in Drivers and logs. The client flushes System
   with the level from the driver's small header answer before it asks
   for the full log. Drivers and logs shows the level from the full
   answer and prints the packet warning there when that level is 2.
   Paths under known Windows folders keep only driver and system filenames. Paths directly under
   the program folder keep RDC and PLAT driver and system filenames and
   the client's own output names. In a quoted path, a known folder name
   ends at a slash or the closing quote. An unquoted tail is kept only
   when the end of the name is clear. Ambiguous tails and paths rooted on the
   current drive appear as `<path>` with either slash style. USB, USBSTOR
   and HID device IDs keep their hardware ID and generated instances.
   The Windows inventory shows the class driver reference when there
   is no service name. Copied text keeps references such as
   `Mouse\0000`, `HIDClass\0003` and
   `{4D36E96F-E325-11CE-BFC1-08002BE10318}\0000` for known setup classes.
   The reference uses a backslash and a four-digit index.
   Other instances, including numeric serials, and account SIDs appear
   as `<address or identifier>`. In copied text, fields such as disk
   serial numbers, machine identifiers, product keys and network names
   appear as `<private field>`. This includes twelve-digit hex MAC
   addresses under MAC, physical, node or network address labels.
   Network address fields containing host names are also withheld. Email
   addresses in copied text appear as `<address or identifier>`.
   FQDN, host, gateway, router, proxy, access point and dial-up phone
   fields are withheld, as are DNS, DHCP, WINS, logon, mail and time
   server fields, account and registration fields, and URL fields.
   This includes public URLs and indented continuations. Text deeper than a withheld
   field stays withheld, including text with a colon or equals sign.
   So does an indented line without either sign, and an empty line does
   not end the field. A recognized public field, a field at the same or
   lesser indentation, or a line that is not indented ends it. WLAN profile names and DNS
   lookup name fields also appear as `<private field>`, as do SSID,
   BSSID and Wi-Fi or wireless network name fields, including numbered
   labels. Host names in ping and traceroute output or beside bracketed
   IP addresses appear as `<address or identifier>`. After connection,
   contact, server, resolution, download, logon or join wording, the
   filter withholds quoted targets, addresses and tokens with a dot between
   name characters and at least one letter. It also withholds an unquoted
   single-label target of up to 63 letters, digits, hyphens or underscores.
   Articles and determiners such as the, a, an, this, that, your, its and
   no stay visible. A short list of public words, such as device, driver,
   controller, Windows and network, and recognized WinHid file and driver
   names also stay visible when they match the whole target. The same
   rule applies after server and joining wording. For example, server
   software and joining two paths stay visible. UNC paths appear as
   `<network path>`. For unquoted paths the filter can also withhold
   following words when the path could contain spaces.
   On NT the report looks up the version of the file configured in the
   service's ImagePath and shows its basename. If ImagePath is absent,
   it looks in the system drivers folder for the service name with the
   .sys extension.
   On NT the report warns about possible pointer and touch reports
   when a legacy service is configured at debug level 3 or higher.
5. Choose File > Save Snapshot... and select a folder. The .S files are
   decoded, the .R files hold the corresponding raw answers, and
   NAME.SET holds the settings for that set. The client validates each
   answer and the payload of each known block before creating either
   file. The decoder skips unknown block types. The final character of
   an .S or .R extension is the device number in this save. The first
   part of the filename includes the month, day, hour, minute and a
   letter. The client preserves existing snapshot sets and their
   settings files, including when you save again in the same folder.
   If writing or flushing a new settings file fails, the client deletes it.
   The client checks that the answer identifies the listed device and
   that each known block belongs to that device's function. It skips unknown
   block types when decoding. For an I2C HID device the client records that
   its snapshot is unavailable in the settings file and saves the snapshots
   it can read.
6. Choose File > Quick save (report + snapshot) to collect both in a
   fresh subfolder of Reports beside the program, with RDCHSET.TXT
   for the settings and README.TXT listing the files.
   If the client cannot create the subfolder or finish writing any file
   there, it tries RDC WinHID Reports under your documents folder.
   On XP and later it also saves a stored ZIP beside the subfolder.
   If no file could be saved, the window says
   "The files could not be saved." The client tries to remove the subfolder
   it created if it is empty. Read the report before you share it.

## Touch pad and pointing stick settings

The Devices window has the button "Touch pad settings..." and the same
entry in the File menu when one of the winhid drivers serves a touch pad
or a pointing stick: PS/2, SMBus, I2C or a USB touch pad. The command
`RDCHCF32 /touchpad` opens the page at the touch pad; on a computer
without such a pad it opens the Devices window and says so in a message.
`/trackpoint` does the same for the pointing stick.

`RDCHCF32 /touchscreen` and `RDCHCF32 /pen` open the Devices window with
that device selected, and with a Calibrate button where a screen offers
calibration. The status icon's Touch screen and Pen entries use them.

1. "Settings for:" chooses the device. Only what its driver reads can be
   changed. All USB touch pads use the same settings. On Windows 95, 98
   and Me one set of values serves the PS/2, SMBus and I2C pads and
   pointing sticks, and drag lock, pinch to zoom and pointer acceleration
   are not offered there.
2. OK and Apply write only what you changed. "Restore defaults" sets the
   page to the defaults; choose OK or Apply to save them.
3. Changes take effect after you restart Windows. For a USB touch pad,
   plugging it in again is enough.
4. Pointer speed, scroll speed, Sensitivity and Speed are sliders; the
   value stands beside each. "Default" as a value means the pointing stick
   keeps its own, and the "Reset" button beside the slider sets that back.
   Only an IBM pointing stick has Speed.
5. Changing these settings needs administrator rights. On Windows Vista
   and 7, "Change as administrator..." starts the page again with them.

The values are those of [NT input settings](nt-settings.md) and
[The USB touch pad driver](usb-touch-pad.md). On Windows 95, 98 and Me
the values for PS/2, SMBus and I2C pads are under
`HKEY_LOCAL_MACHINE\Software\RDC\WinHid`.

## From a command prompt

1. On Windows 95, 98 and Me and on Windows XP, use START /W to wait
   for the GUI-subsystem program and receive its exit code. On Windows NT 4.0,
   START /W waits but does not pass on the client's exit code. To get that
   code, use a program that starts the client, waits for it to exit and reads
   the exit code from the process. The switches perform one action and leave
   the Devices window closed.

       start /w RDCHCF32 /report report.txt
       start /w RDCHCF32 /snapshot "C:\Reports"
       start /w RDCHCF32 /quicksave
       start /w RDCHCF32 /log rdchid-log.txt
       start /w RDCHCF32 /settings rdchset.txt
       start /w RDCHCF32 /?

2. Use /snapshot without a folder to try the folder containing the
   program first, then the documents folder. With /log or /settings
   and no filename, a redirected file or pipe receives the output.
   Without redirection the output appears in a message box.
   The settings listing, report and snapshot settings files mark a value
   the reader rejects because of its type or size as
   `<unsupported value type>`. A rejected value leaves the reader's
   normal fallback in effect. RDCHID's Options uses REG_SZ. Its numeric
   settings accept REG_DWORD and four-byte REG_BINARY. The documented
   NT service settings use REG_DWORD. The per-user helper settings
   BackKeys, ForwardKeys and NoAutoScroll use REG_SZ. On Windows 95, 98
   and Me the listing displays the stored SerialTouch value, which starts
   as an empty string. If the client cannot read the stored value, it displays
   SerialTouch as `<unreadable>` and marks the settings incomplete.
3. In a batch file on Windows 95, 98, Me and XP, test the result from
   highest to lowest, immediately after START returns.

       start /w RDCHCF32 /report report.txt
       if errorlevel 3 goto incomplete
       if errorlevel 2 goto failed
       if errorlevel 1 goto refused

   Exit 0 means done, 1 means refused with nothing written, 2 means
   failed and 3 means done with parts missing. Quick save returns 2 when
   no file was saved and 3 when at least one file was saved with parts
   missing.

## What each system can read

1. On Windows 95, 98 and Me the client reads the Windows Enum tree,
   looks up live device status and problem codes, and asks RDCHID for
   evidence, refusals, logs and snapshots. A refusal can show as
   current even when its device is absent from the list. Older RDCHID
   versions identify current refusals by matching them to listed devices.
   The Windows view includes SMBus controllers and shows their
   DevLoader when one is registered. An unreadable Windows device value
   or class driver key named by a device makes the Devices section
   incomplete. A missing device value is omitted or uses the available
   fallback.
   When the static RDCHID key exists, a missing or unreadable Start
   value appears as `Start type: <unreadable>` and makes the driver
   section incomplete. With no static key, the report shows Windows
   device initialization as the start type.
   If RDCHID is absent, the report can still include the Windows view
   and saved settings and refusals. The 32-bit client cannot determine
   whether the DOS USB driver was resident at Windows startup.
2. On Windows 2000 through 7 it reads the Windows devices through the
   device installation APIs. On NT 3.51 and 4.0 it uses the Pointer
   Port and Keyboard Port service groups and HARDWARE\DEVICEMAP.
   On NT, what a driver does not offer of logs, live evidence and snapshots
   says "Not read on this version of the driver." in the report and at
   Save Snapshot. Refusals and
   settings come from the registry. NT 3.51 uses a plain list box without
   common controls.
3. If RDCHCF32 cannot start on NT 3.1 or 3.5, open REGEDT32, select
   HKEY_LOCAL_MACHINE, then go to
   SYSTEM\CurrentControlSet\Services. Select the affected driver's
   Diagnostics key and use Registry > Save Key to save that key to
   a file. Repeat for each affected driver. Use the same steps with
   Parameters to save its settings.
4. Firmware details depend on the SMBIOS API or Windows' BIOS inventory
   being present. The report names the missing section when neither
   provides the required fields. The Setup log section holds what the last Setup run that you started, and
   Setup's own runs after it, wrote to each of its logs (`RDCHINST.LOG`, and on Windows NT `RDCH00nn.LOG`), with
   the names masked as in the rest of the report, and says which file each
   part is from. With no log it says
   "No setup log.". On Windows NT only administrators may read the log;
   for others the section says "Setup log unavailable.". Neither counts
   as a missing part. Files with missing data still get an end
   marker and an Incomplete line when the writer can finish the report.
