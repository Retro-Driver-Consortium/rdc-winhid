# SPDX-License-Identifier: GPL-2.0-or-later
"""Check RDCHCF32 wording against the design records."""
import ast
import re
from pathlib import Path


WIN32 = Path(__file__).resolve().parents[1]
DESIGN = WIN32.parents[1] / 'docs' / 'design'

# Scan every literal by default. Entries here are exact, including spaces.
FORMAT = {'', ' ', ' - ', ' -', '-', '.', ':', ': ', ', ', ' = ', ' / '}
ICONS = {'status-pad.ico', 'status-pad-inuse.ico', 'status-screen-inuse.ico', 'status-stick-inuse.ico',
         'status-stylus-inuse.ico', 'status-disabled.ico', 'status-fault.ico'}
EXCLUDED = {
    'instdir.h': {'Folder', r'Software\RDC\WinHid Setup'},
    'sertouch.c': {
        'user32.dll', 'kernel32.dll', 'SendInput', 'GetSystemMetrics', 'MulDiv',
        r'Global\RdcHidSerialCOM%u', r'\\.\COM%u', r'Software\RDC\WinHid',
    },
    'client.c': {
        # Registry and environment names, paths, entry points and switches.
        'Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\',
        'User Shell Folders', 'Shell Folders', 'Personal', 'My Documents',
        'DebugLevel', 'USERPROFILE', 'USERDOMAIN', r'\\.\RDCHID',
        'ADVAPI32.DLL', 'OpenSCManagerA', 'OpenServiceA', 'QueryServiceStatus',
        'CloseServiceHandle', '_cf_start',
        '/report', '/snapshot', '/quicksave', '/log', '/settings', '/?',
        '/touchpad', '/trackpoint', '/touchscreen', '/pen', '/padsettings',
    },
    'calsetup.h': {r'Software\RDC\WinHid\Serial\Parameters\Calibration'},
    'client.h': {r'Software\RDC\WinHid', r'System\CurrentControlSet\Services'},
    'facecolor.h': {'Button', 'Static'},
    'rdchcpl.c': {'"', r'\RDCHID', r'\RDCHID\RDCHCF32.EXE', r'\RDCHCF32.EXE',
                  r'\SETUP.EXE /uninstall', 'UninstallString', 'RdcHidControl',
                  r'Software\Microsoft\Windows\CurrentVersion\Uninstall\RDCWinHid'},
    'inventory.c': {
        # Registry names, class and bus identifiers, and API entry points.
        'Mouse', 'Keyboard', 'HIDClass', 'HID', 'hidi2c', 'rdchidi', 'rdchidc',
        'plathidi', 'rdcsmb', 'platsmb', 'i8042', 'rdcps2', 'platps2', 'rdctouch',
        'hidusb', 'hidusb.sys', 'rdctser', r'ACPI\PNP0C50', r'ACPI\ACPI0C50', 'ACPI\\', 'PNP0C50', 'ACPI0C50', '*PNP0F',
        r'ACPI\PNP0F', r'ACPI\PNP03', 'USB\\',
        'Port_#', '.Hub_#', 'ACPI(',
        'HardWareKey', 'Status', 'Problem', 'Class', 'DeviceDesc', 'Service',
        'HardwareID', 'CompatibleIDs', r'PCI\CC_0C05', 'Driver', r'\Class',
        'UpperFilters', 'DevLoader', 'ConfigFlags', 'NTMPDriver', '*ntkern', 'RDCTOUCH',
        'PointerPort', 'KeyboardPort', 'Group', 'Pointer Port', 'Keyboard Port',
        'Start', r'HARDWARE\DEVICEMAP', 'Enum', r'Config Manager\Enum',
        'SETUPAPI.DLL', 'CFGMGR32.DLL', 'SetupDiGetClassDevsA', 'SetupDiEnumDeviceInfo',
        'SetupDiGetDeviceRegistryPropertyA', 'SetupDiGetClassRegistryPropertyA',
        'SetupDiDestroyDeviceInfoList', 'CM_Get_DevNode_Status',
    },
    # Privacy match terms and settings value names.
    'privacy.c': set('''
        hashes hash hex value material list key password passwd passphrase pwd secret
        credential psk token license ssid pincode pin wpapsk hotkey shortcutkey code
        AutoScroll AutoScrollSpeed BackKeys Button1 Button2 Button3 Button4 Button5
        BootWaitMs ClockCheck DebugLevel DebugPort DisableKeyboard DisableMouse ForwardKeys
        Hotkey I2cHid I2cHidAml I2cHidGpio Invert NoPollTimer TimerResolution
        KeyboardLayout KeyboardNumLock KeyboardRepeatDelay KeyboardRepeatRate Lines
        MiddleButton MouseAccel MouseInvertWheel MouseSpeed MouseSwapButtons
        NoAutoScroll Options PciReloc Ps2 Ps2MouseRate Ps2MouseResolution Ps2Poll
        Ps2Touchpad ReportWheel SerialTouch Smbus SmbusTouchpad StickDragHyst StickDriftTime
        StickEnable StickExtDevice StickGain StickInertia StickJenks StickMiddleButton
        StickMiddleScroll StickMinDrag StickPressSelect StickReach StickSensitivity
        StickSkipBack StickSpeed StickThresh StickTwoHand StickUpThresh StickZTime
        Swipe3Left Swipe3Right Tap1 Tap2 Tap3 TouchDoubleTapSlop TouchDoubleTapSnap
        TouchDoubleTapTime TouchEnable TouchFeedback TouchFourFingerDown TouchFourFingerLeft
        TouchFourFingerRight TouchFourFingerTap TouchFourFingerUp TouchHold TouchHoldTime
        TouchHorizontalScroll TouchInvertX TouchInvertY TouchMultiFinger TouchNative
        TouchNativeAuto TouchNaturalScroll TouchpadAccel TouchpadCornerAction1
        TouchpadCornerAction2 TouchpadCornerAction3 TouchpadCornerAction4 TouchpadCornerRight TouchpadCornerTap
        TouchpadDisableTyping TouchpadDisableWithMouse TouchpadDragLock TouchpadEdgeScroll
        TouchpadEdgeTap TouchpadEnable TouchpadGestures TouchpadPalm TouchpadPinch
        TouchpadScroll TouchpadScrollCircular TouchpadScrollSpeed TouchpadSpeed
        TouchpadSwipe TouchpadTap TouchpadTapDrag TouchpadTapTime TouchpadTwoFingerRight TouchPenHold TouchPinchZoom
        TouchRotation TouchScrollStep TouchSwapXY TouchTapSlop TouchThreeFingerDown
        TouchThreeFingerLeft TouchThreeFingerRight TouchThreeFingerTap TouchThreeFingerUp
        TouchTwoFingerScroll TouchTwoFingerTap TouchTwoFingerTapTime TouchXMax TouchXMin
        TouchYMax TouchYMin TouchZoomCtrlHold TouchZoomStep TrayIcon WheelLines WheelMode
        WheelTarget XButtons version serial serialnumber biosserial uuid asset assettag
        productid productkey servicetag computername username domain workgroup wirelessnetwork
        networkname macaddress ipaddress licence licencekey machineid machineguid
        hostname user computer accountname registeredowner serialnumberstring physicaladdress ipv4address ipv6address
        fqdn fullyqualifieddomainname host hostnamestring server servers dnsserver dnsservers
        dhcpserver winsserver mailserver logonserver gateway gateways
        gatewayaddress gatewaylist router routeraddress dhcpserveraddress dnsserveraddress
        dnsserverlist nameserver dhcpnameserver winsservers winsserveraddress domaincontroller
        accesspoint accesspointname phonenumber mail mailaddress email emailaddress smtp pop3
        imap ntp timeserver url autoconfigurl autoconfigurationurl autoproxyurl pacurl proxy
        account useraccount owner organization organisation registeredto machinename netbiosname
        computerid website homepage
        domainname logondomain logondomainname primarydomain primarydomainname
        userdomain userdnsdomain dnsdomain dnsdomainname dnssuffix dnssuffixsearchlist workgroupname
        biosguid computerguid guid guidofthemachine hardwareguid systemguid
        mac network networkaddress node nodeaddress physical
        name profile profilename wlanprofile wlanprofilename wirelessprofile
        wirelessprofilename alluserprofile currentuserprofile grouppolicyprofile Pinging
        bssid essid wifinetwork wlannetwork wlanssid wifissid wirelessssid networkssid
        wirelesslan networkprofile wifiname wlanname wirelessname contacting resolving joining
        the a an this that your its no device driver controller touch pad mouse bus port
        service registry Windows network internet hardware software keyboard dependencies two
        RDCHID RDCPS2 RDCSMB RDCHIDI RDCHIDC RDCTOUCH RDCTSER
        PLATPS2 PLATSMB PLATHIDI PLATPS2.SYS PLATSMB.SYS PLATHIDI.SYS
        RDCHCF32.EXE RDCMOU.DRV RDCWHL.EXE RDCMOU.INF RDCSMBD.INF
        serialbaud serialbaudrate seriallog serialport serialportaddress serialportbaud
        serialportbaudrate serialportdatabits serialportflowcontrol serialportirq
        serialportmode serialportnumber serialportparity serialportsettings
        serialportspeed serialportstopbits
        SYSTEM SYSTEM32 DRIVERS INF OTHER IOSUBSYS VMM32 SYSBCKUP COMMAND CONFIG REPAIR
        HKLM HKCU HKCR HKU HKCC HKEY_LOCAL_MACHINE HKEY_CURRENT_USER
        HKEY_CLASSES_ROOT HKEY_USERS HKEY_CURRENT_CONFIG HKEY_DYN_DATA
        Enum CurrentControlSet ControlSet
        *PNP ACPI BIOS HID HTREE IDE ISAPNP PCI VEN_ CC_ PCMCIA ROOT SCSI SERENUM USB USBSTOR
        _SB _PR _TZ _GPE _SI
        copy copied copying file from install installed installing load loaded loading
        move moved moving open opened opening path read reading remove removed removing
        rename renamed renaming save saved saving to write writing wrote
        PS/2 I/O units/mm 95/98/ME 95/98 PC/AT 101/102-Key
        /report /snapshot /quicksave /log /settings /?
        /NOPS2 /NOSMB /NOTP /NOHIDI /NOKBC /D /COM1 /S /NOI2C /NORELOC /ALL4G
        S-1-5-21- S-1-12-1-
        ERROR_ACCESS_DENIED ERROR_ALREADY_EXISTS ERROR_BUFFER_OVERFLOW ERROR_FILE_EXISTS
        ERROR_FILE_NOT_FOUND ERROR_INSUFFICIENT_BUFFER ERROR_INVALID_DATA ERROR_INVALID_PARAMETER
        ERROR_MORE_DATA ERROR_NO_MORE_FILES ERROR_NO_MORE_ITEMS ERROR_NOT_FOUND
        ERROR_PATH_NOT_FOUND ERROR_SUCCESS CR_FAILURE CR_INVALID_DEVNODE CR_NO_SUCH_DEVNODE
        CR_SUCCESS REG_BINARY REG_DWORD REG_EXPAND_SZ REG_MULTI_SZ REG_SZ
    '''.split()) | {
        '\\', 'VXD', 'DRV', 'EXE', 'SYS', 'INF', '386', 'DLL', 'PDR', 'MPD',
        'CAT', 'PNF', 'COM', 'INI', 'RDC', 'PLAT', 'SET', 'LCK', 'REPORT.TXT',
        'README.TXT', 'RDCHID-LOG.TXT', 'options ', ' is ', ' -> ',
        'Reply from', 'Tracing route to', 'connecting to', 'connected to', 'connection to',
        'resolved', 'resolve', 'lookup of', 'looked up', 'name resolution for', 'ping',
        'downloading from', 'logging on to',
        r'\SystemRoot', '\\Registry\\Machine\\', '\\Registry\\User\\',
        'Display', 'MediumChanger', 'Mouse', '\\Class\\', '\\PS2\\', '\\Serial\\',
        'serial mouse - Mouse - ', 'serial touchscreen - HIDClass - ',
        'serial touch screen - driver', 'serial touch screen (RDCHID.VXD) - ',
        'serialfilter - status', 'driverkey', 'classkey',
        # Setup log token shapes, registry paths and filename checks.
        '!!!!????', '!!!????', '####-##-##', '##:##:##', '%SystemRoot%\\INF\\',
        '%SystemRoot%\\INF\\OTHER\\', '%SystemRoot%\\SYSTEM32\\',
        '%SystemRoot%\\SYSTEM32\\DRIVERS\\', '%SystemRoot%\\SYSTEM\\',
        '%SystemRoot%\\SYSTEM\\IOSUBSYS\\', '%SystemRoot%\\SYSTEM\\VMM32\\', '*PNP????',
        '0x', 'ACPI????', 'BUS_??&DEV_??&FUNC_??', 'CC_????', 'CC_??????', 'COL??',
        'Class', 'Config Manager\\Enum', 'DEV_????',
        'HKEY_DYN_DATA\\Config Manager\\Enum', 'LOG', 'MI_??', 'OEM', 'PID_????', 'PLAT',
        'PNP????', 'REG', 'REV_??', 'REV_????', 'SUBSYS_????????',
        'Software\\RDC\\WinHid', 'Software\\RDC\\WinHid\\Diagnostics',
        'System\\CurrentControlSet\\Enum', 'System\\CurrentControlSet\\Services', 'TXT',
        'VEN_????', 'VID_????', 'VxD', '\\LogConfig',
        # Public headings recognized in copied text.
        'BIOS version', 'Class GUID', 'Device name', 'Driver version', 'File',
        'File version', 'Hardware profile', 'Legacy file', 'Link status',
        'Setup summary', 'Stage', 'Status', 'Version',
    },
    'report.c': {
        'ENUM\\', '0123456789ABCDEF', '0123456789ABC', '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ',
        'RDCHSET.TXT', '.SET',
        # Packet line grammar emitted by vxddiag.c.
        'ps2: report ', 'smb: report ', 'i2c: report ', ' bytes:', '...',
    },
    'save.c': {
        '.LCK', '*.*', 'REPORT.TXT', 'RDCHSET.TXT', 'README.TXT', '.zip', '.TMP', '.tmp', '.zip.tmp',
        '%04u-%02u-%02u_%02u%02u%02u',
    },
    # The prefix of the file a save is written to beside its target.
    'savefile.c': {'rdc', 'KERNEL32.DLL', 'ReplaceFileA'},
    'montray.c': {'DllGetVersion'},
    'monstatus.c': {r'\\.\RDCHID', r'\\.\RdcTouch', '...'},
    'window.c': {
        # Class and API names, dialog patterns and paths.
        'RdcHidControl', 'RdcHidLog', '*.txt', '*.*', 'txt', 'SHELL32.DLL',
        'SHBrowseForFolderA', 'SHGetPathFromIDListA', 'SHGetMalloc',
        'RDCHSET.TXT', 'RDCHID-LOG.TXT', 'rdchcf32-report.txt',
        'EDIT', 'BUTTON', 'STATIC', 'LISTBOX', 'COMBOBOX',
        'Parameters', 'DebugLevel', 'COMCTL32.DLL', 'InitCommonControls',
    },
    'winreport.c': {
        'Config Manager\\Enum', 'Driver', 'Enum', 'Enum\\', 'HID\\', 'HardWareKey', 'USB\\',
        # Registry names, paths, API names and profile keys.
        'Refusal0', 'Overwritten', r'\Diagnostics', 'Diagnostics', 'Properties', 'Stick', 'StickMiddleScroll', 'Device', 'device',
        'HKLM\\', 'HKCU\\', 'Parameters', 'KERNEL32.DLL', 'GetSystemFirmwareTable', 'BuildID',
        'GetNativeSystemInfo', 'NTDLL.DLL', 'RtlGetVersion', r'HARDWARE\DESCRIPTION\System\BIOS',
        r'HARDWARE\DESCRIPTION\System', 'SystemManufacturer', 'SystemProductName',
        'BIOSVersion', 'SystemBiosVersion', 'DebugLevel', 'VERSION.DLL',
        'GetFileVersionInfoSizeA', 'GetFileVersionInfoA', 'VerQueryValueA', '\\',
        'Start', 'ImagePath', '.sys', 'drivers', r'\VxD\RDCHID', 'PLAT.VXD', 'rdchidi',
        'boot', 'mouse.drv', '386Enh', 'mouse', 'PLATDRV', 'Options', 'SYSTEM.INI',
        'BackKeys', 'ForwardKeys', 'NoAutoScroll', 'SerialTouch',
        'RDCHSETUP.LOG', '\\systemroot\\', '%systemroot%\\', 'system32\\', '\\??\\',
    },
}

# Registry names, entry points and wire-format fragments used by the report.
REPORT_INTERNAL = {
    'hiddump.c': {
        '  FE ',
    },
    'inventory.c': {
        'LocationInformation',
    },
    'rdchcf32.rc': {
        '040904B0',
        'StringFileInfo',
        'Translation',
        'VarFileInfo',
        'rdchcf32.manifest',
        'settings.ico', *ICONS,
    },
    'rptout.c': {
        '0123456789ABCDEF',
    },
    'winreport.c': {
        # Where Setup's log is looked for, and the headings its runs begin with.
        ':\\RDCHINST.LOG', 'RDCHINST.LOG', 'Temp\\RDCHINST.LOG', 'Temp\\RDCH00??.LOG', 'TMP', 'TEMP',
        'RDC WinHID Setup', '---- RDC WinHID Setup run ----', 'Start: switches ', '/verify', '/shellitems',
        '0123456789ABCDEF',
        '0x',
        'Build',
        'ExpandEnvironmentStringsA',
        'PLATHIDI.SYS',
        'PLATI2C.SYS',
        'PLATPS2.SYS',
        'PLATSMB.SYS',
        'RDCHIDC.SYS',
        'StringFileInfo',
        'VS_VERSION_INFO',
        'DevLoader',
        'GetCurrentProcess',
        'GetDriveTypeA',
        'GetPrivateProfileSectionA',
        'IsWow64Process',
        'NTMPDriver',
        '\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters\\Calibration',
        'Parameters\\Calibration',
        'StaticVxD',
        'System32\\drivers',
        'System\\CurrentControlSet\\Control\\Class',
        'TouchCalBackup',
        'TouchCalData',
        'Wow64DisableWow64FsRedirection',
        'Wow64RevertWow64FsRedirection',
        '\\Calibration',
        '\\Class',
        '\\Serial\\Parameters\\Calibration',
        '\\StringFileInfo\\',
        '\\StringFileInfo\\00000000\\Build',
        '\\VarFileInfo\\Translation',
        '\\\\.\\RDCHIDI',
        '\\\\.\\RDCPS2',
        '\\\\.\\RDCSMB',
        '\\\\.\\RDCTSER',
        '\\\\.\\RdcTouch',
        'device=',
        'drivers\\rdctouch.sys',
        'plat',
        'rdctser',
    },
}
REPORT_FORMAT = ['  ', '   ', '      ', '        ', ' (', ' .. ', ' > ', ' [', ' {', '(', ')', ') ', ') - ', '[', '] ', 'h', '{', '}']

# Wording from records 0007 and 0016. Keep exact fragments so that
# changing a label still requires a wording decision.
# Exact C literals checked against the wording in record 0016, section 12.
# Some are fragments of the complete formats recorded there.
RECORD16 = {
    'window.c': {
        'A quick save is running.', 'Quick-save key:', 'Off', 'Ctrl+Alt+F12', 'Ctrl+Shift+F12', 'Ctrl+Alt+F10', 'Ctrl+Alt+F9',
        'Saved to %s.',
    },
    'montray.c': {
        'Quick save (report + snapshot)', 'The report is saved in %s.',
        'The files could not be saved.',
        'Saved to %s.', ' Click to open the folder.',
        'A quick save is running.', 'Another program uses this key. Choose another in Settings.',
    },
    'findings.c': {
        'The report descriptor read failed.',
        ' bytes (',
        ' bytes.',
        ' bytes; ',
        ' bytes; input report',
        ' bytes; the interrupt IN endpoint carries ',
        ' bytes; the report descriptor block declares ',
        ' collections.',
        ' contact declared.',
        ' contacts declared.',
        ' contacts declared; the driver serves ',
        ' is ',
        ' is longer than 65535 bits.',
        ' is not known.',
        ' of ',
        ' packet) for input report',
        ' packets) for input report',
        ' transfers.',
        ' were declared.',
        ': one report takes ',
        'A main item outside any application collection at offset ',
        'A pen collection.',
        'After the cut, not judged.',
        'An item runs past the end at offset ',
        'Application limit at offset ',
        'Collection depth limit at offset ',
        'Collections not closed: ',
        'Dropped to fit the answer: the presented descriptor.',
        'Dropped to fit the answer: the reports.',
        'End Collection without Collection at offset ',
        'Field limit at offset ',
        'Findings',
        'Input report',
        'Invalid Report ID size at offset ',
        'Invalid or excessive local usages at offset ',
        'Invalid short item at offset ',
        'No Contact Count Maximum feature.',
        'No Device Mode feature.',
        'No In Range usage.',
        'Not judged: the active setting is not known.',
        'Not judged: the length of input report ',
        'Pop without Push at offset ',
        'Push depth limit at offset ',
        'Report ID 0 at offset ',
        'Report ID limit at offset ',
        'Reports with and without a Report ID.',
        'The HID descriptor declares ',
        'The driver ignored ',
        'The driver reads ',
        'The report descriptor is ',
        'Vendor collections: ',
        'HID over I2C bcdVersion is not 0100h.',
        'HID over I2C wHIDDescLength is not 30.',
    },
    'hiddump.c': {
        '      Logical ',
        '    Bit ',
        ' (last usage repeats ',
        ' (through ',
        ' Button ',
        ' bits, ',
        ' bytes',
        ' report ',
        ', Null',
        ', count ',
        ', exponent ',
        ', length ',
        ', physical ',
        ', size ',
        ', unit ',
        ', usage ',
        '..',
        ': more than 65535 bits',
        'Items',
        'Long item ',
        'Report',
        'Report table',
        'Reserved item',
        'Start',
        'Vendor ',
    },
    'rdchcf32.rc': {
        'Build',
    },
    'report.c': {
        'TrackPoint pass-through not opened',
        'Reports are not saved in this file.',
        ' bytes.',
        ' index ',
        ', bit offset ',
        ', bits ',
        'Baud: ',
        'Binding',
        'Buttons',
        'Bytes: ',
        'CRC not valid',
        'CRC valid',
        'Calibration in force',
        'Calibration store',
        'Class: ',
        'Command register: ',
        'Contact Count',
        'Contact id',
        'Contacts served: ',
        'Data bits: ',
        'Data register: ',
        'Declared length: ',
        'Descriptor read status: ',
        'Device ',
        'Device detail',
        'Features read at start',
        'Fit term: ',
        'Frames: ',
        'Framing errors: ',
        'HID descriptor',
        'HID descriptor register: ',
        'Height',
        'I2C',
        'Identity',
        'Ignored collections: ',
        'In Range',
        'Incomplete: the snapshot needs ',
        'Input register: ',
        'Interface: ',
        'Last failure status: ',
        'Length as read: ',
        'Length: ',
        'Long transfers: ',
        'Longest input report: ',
        'Longest transfer: ',
        'Maximum input length: ',
        'Maximum output length: ',
        'Mode: ',
        'Output register: ',
        'PID: ',
        'Parity: ',
        'Platform inventory',
        'Points: ',
        'Port base: ',
        'Port: ',
        'Presented descriptor',
        'Pressure',
        'Protocol state',
        'Read buffer: ',
        'Read failures: ',
        'Refused start',
        'Report descriptor',
        'Report descriptor length: ',
        'Report descriptor register: ',
        'Report ID: ',
        'Reports delivered: ',
        'Resynchronisations: ',
        'Rotation: ',
        'Scan Time',
        'Serial',
        'Short transfers: ',
        'Speed (kHz): ',
        'Stop bits: ',
        'Stream check: ',
        'Subclass: ',
        'Tip',
        'Transfers',
        'Transfers completed: ',
        'USB',
        'USB configuration descriptor',
        'USB descriptors',
        'USB device descriptor',
        'USB devices winhid does not serve',
        'USB route',
        'Unknown report IDs: ',
        'Unknown transport',
        'Usage page: ',
        'Usage: ',
        'VID: ',
        'Why: ',
        'Width',
        'X',
        'Y',
        '_CID: ',
        '_HID: ',
        'bcdDevice: ',
        'bcdVersion: ',
        'not kept by this driver',
        'not read on this system',
        'read now, not at start',
        # Awaiting approval: the profile sub-part (record 0016 section 12).
        'A test-only profile row.',
        'Controller firmware: ',
        'Decoder: ',
        'Device sends: ',
        'Failed acknowledgements: ',
        'Frames lost: ',
        'HID reports',
        'Interface class: ',
        'No profile row names this device; the default profile is used.',
        'Packets dropped: ',
        'Packets with a frame: ',
        'Profile',
        'Quirks: ',
        'Row interface class: ',
        'Row interface: ',
        'Source: ',
        'Start program: ',
        'Unknown',
        'Vendor packets',
        'Vendor packets on bulk pipes',
        'any',
        'unknown',
        'whole device',
    },
    'rptout.h': {
        'Cut at the size limit.',
    },
    'save.c': {
        ' bytes.',
        'Incomplete: the snapshot needs ',
    },
    'usbdump.c': {
        '  Descriptor type ',
        '  VID ',
        ', EP0 max packet ',
        ', PID ',
        ', alternate ',
        ', attributes ',
        ', bInterval ',
        ', bMaxPower ',
        ', bcdDevice ',
        ', class ',
        ', configurations ',
        ', country ',
        ', descriptors ',
        ', endpoints ',
        ', interfaces ',
        ', length ',
        ', manufacturer index ',
        ', product index ',
        ', protocol ',
        ', serial index ',
        ', string index ',
        ', subclass ',
        ', total length ',
        ', wDescriptorLength ',
        ', wMaxPacketSize ',
        ' bytes; wTotalLength declares ',
        'Bulk',
        'Control',
        'Descriptor type ',
        'Endpoint ',
        'HID descriptor, bcdHID ',
        'Interface ',
        'Interrupt',
        'Isochronous',
        'USB configuration ',
        'USB device, bcdUSB ',
        'Duplicate USB endpoint address in one interface setting.',
        'Duplicate USB interface and alternate setting.',
        'The configuration is ',
        'USB HID subordinate descriptor count does not match its length.',
        'USB endpoint appears before an interface.',
        'USB endpoint count does not match bNumEndpoints.',
        'USB interface association declares no interfaces.',
        'USB interface count does not match bNumInterfaces.',
    },
    'winreport.c': {
        ' CRC: ',
        ' log level: <unreadable>',
        'Serial touch store',
        'not valid',
        'unavailable',
        'Calibration comparison for device: ',
        'renamed driver file',
        'The saved calibration is not the one in use.',
        'damaged (check value)',
        'damaged (format)',
        'damaged value (type or size)',
        'invalid calibration',
        ' bytes',
        'ACPI input node',
        'Activity available',
        'Activity available to this caller.',
        'Activity unavailable',
        'Activity withheld.',
        'Backup calibration',
        'Fit from the backup calibration.',
        'Binding refused',
        'CRC not valid',
        'CRC valid',
        'Calibrating',
        'Calibration',
        'Calibration store could not be read.',
        'Calibration valid: ',
        'Saved calibration',
        'The saved and in-use calibrations could not be compared.',
        'The saved calibration could not be checked.',
        'The log level is 2: pointer and touch reports are in the log; this file leaves them out.',
        'File version: <unreadable>',
        'Refused start with no matching refusal record',
        'not read',
        'Capture',
        'Capture-ready with delivery off',
        'Device fault',
        'Devices listed: ',
        'ELAN found',
        'Enabled',
        'External mouse',
        'Fault or refused',
        'File build: ',
        'File build: <unreadable>',
        'File: RDCTOUCH.SYS',
        'Fit required: ',
        'Fit term: ',
        'Get diagnostics',
        'Get log',
        'Get snapshot',
        'HID descriptor register: ',
        'HID devices Windows serves',
        'I2C HID candidate',
        'I2C controllers claimed: ',
        'I2C controllers: ',
        'INI writer gate',
        'Identity',
        'Image flavour: ',
        'Kind: ',
        'List devices',
        'Manual off',
        'Manual pad toggle',
        'Mode: ',
        'Mouse capture',
        'Mouse wait',
        'Native',
        'No stored calibration.',
        'Optional fit',
        'Options word: ',
        'PS/2 keyboard',
        'Pad policy',
        'Pass-through device',
        'Pen in range',
        'Platform capabilities: ',
        'Platform interface: ',
        'Platform pairing: ',
        'Platform version: ',
        'Pointer and touch reports may be in the log.',
        'Pointer delivery',
        'Points: ',
        'Policy unavailable',
        'Present',
        'RDCHCF32.EXE',
        'RDCHCFN.EXE',
        'RDCHMON.EXE',
        'RDCTAPI.DLL',
        'RMI4 found',
        'RdcHidRefusedStart',
        'Reset',
        'Running build: ',
        'SHA-256: ',
        'SHA-256: <unreadable>',
        'SMBus address probed',
        'SMBus controller',
        'Save',
        'Serial stream unverified',
        'Serial touch',
        'Shared tuple',
        'Size: ',
        'Snapshot detail',
        'Speed (kHz): ',
        'Status',
        'Status could not be read.',
        'Status id: ',
        'Status table overflow.',
        'Status unavailable, error: ',
        'Status unavailable.',
        'Stream check',
        'Supported functions: ',
        "The keyboard's identity is not read on this system.",
        'Touch functions',
        'Touching',
        'USB touch',
        'Unknown inventory entry',
        'Unknown outcome',
        'Wheel wait',
        'Wheel zoom',
        '_CID count: ',
        '_CID: ',
        '_HID: ',
        'absent',
        'binding ',
        'USB binding',
        'I2C binding',
        'Serial binding',
        'unrecognized binding ',
        'RDCHID.VXD and RDCTOUCH.SYS',
        'Controller path: ',
        '_HID source: ',
        '_CID source: ',
        '_STA source: ',
        'literal',
        'returned',
        'method',
        'written',
        'evaluated',
        'not supplied',
        'not queried',
        'present',
        'invalid',
        'truncated',
        'ambiguous',
        'changed while read',
        'damaged',
        'no answer',
        'none',
        'not read on this system',
        'not taken',
        'not tried',
        'pad',
        'pen',
        'refusal',
        'screen',
        'taken',
        'the platform is not installed',
        'valid',
    },
}

# HID item and usage names are specification terms.
HID_TERMS = {
    'AC Pan',
    'AC Scroll',
    'AC Scroll Down',
    'AC Scroll Up',
    'AC Zoom',
    'AC Zoom In',
    'AC Zoom Out',
    'Absolute',
    'Altitude',
    'Application',
    'Array, ',
    'Azimuth',
    'Barrel Pressure',
    'Barrel Switch',
    'Battery Strength',
    'Button',
    'Button Switch',
    'Byte Count',
    'Collection',
    'Confidence',
    'Constant, ',
    'Consumer',
    'Consumer Control',
    'Contact Count',
    'Contact Count Maximum',
    'Contact Identifier',
    'Counted Buffer',
    'D-pad Down',
    'D-pad Left',
    'D-pad Right',
    'D-pad Up',
    'Data Valid',
    'Data, ',
    'Delimiter',
    'Designator Index',
    'Designator Maximum',
    'Designator Minimum',
    'Device Identifier',
    'Device Mode',
    'Dial',
    'Digitizer',
    'Digitizers',
    'End Collection',
    'Eraser',
    'Feature',
    'Finger',
    'Game Pad',
    'Generic Desktop',
    'Hat Switch',
    'Height',
    'In Range',
    'Input',
    'Invert',
    'Joystick',
    'Keyboard',
    'Keyboard/Keypad',
    'Keypad',
    'Light Pen',
    'Logical',
    'Logical Maximum',
    'Logical Minimum',
    'Motion Wakeup',
    'Mouse',
    'Multi-axis Controller',
    'Named Array',
    'Numeric Key Pad',
    'Output',
    'Pad Type',
    'Pen',
    'Physical',
    'Physical Maximum',
    'Physical Minimum',
    'Pointer',
    'Pop',
    'Program Change Keys',
    'Puck',
    'Push',
    'Quality',
    'Relative',
    'Report Count',
    'Report ID',
    'Report Size',
    'Rx',
    'Ry',
    'Rz',
    'Scan Time',
    'Secondary Barrel Switch',
    'Secondary Tip Switch',
    'Select',
    'Slider',
    'String Index',
    'String Maximum',
    'String Minimum',
    'Stylus',
    'Surface Switch',
    'System App Menu',
    'System Cold Restart',
    'System Context Menu',
    'System Control',
    'System Main Menu',
    'System Menu Down',
    'System Menu Exit',
    'System Menu Help',
    'System Menu Left',
    'System Menu Right',
    'System Menu Select',
    'System Menu Up',
    'System Power Down',
    'System Sleep',
    'System Wake Up',
    'System Warm Restart',
    'Tablet Function Keys',
    'Tablet Pick',
    'Tap',
    'Tip Pressure',
    'Tip Switch',
    'Touch',
    'Touch Pad',
    'Touch Screen',
    'Transducer Index',
    'Twist',
    'Unit',
    'Unit Exponent',
    'Untouch',
    'Usage',
    'Usage Maximum',
    'Usage Minimum',
    'Usage Modifier',
    'Usage Page',
    'Usage Switch',
    'Variable, ',
    'Wheel',
    'Whiteboard',
    'Width',
    'X',
    'X Tilt',
    'Y',
    'Y Tilt',
    'Z',
}

# Display complete record 0016 wording for messages assembled from literals.
RECORD16_TEMPLATES = {
    'winreport.c': {
        'The running driver is build <running_build>; the file is build <file_build>. Restart to use the file.': (
            'The running driver is build ', '; the file is build ', '. Restart to use the file.',
        ),
    },
}

TOKEN = re.compile(
    r'(?P<skip>^[ \t]*#[ \t]*include\b[^\n]*|/\*.*?\*/|//[^\n]*|\s+)'
    r'|(?P<string>"(?:\\.|[^"\\])*")'
    r"""|\'(?:\\.|[^\'\\])*\'|\S""",
    re.M | re.S,
)



R4_INTERNAL = {
    'usbview.c': {'RDCTOUCH', 'HidUsb', 'rdcuxhci', 'rdcuehci', r'USB\Class_', r'USB\ROOT_HUB',
                  '\\\\.\\', '\\\\.\\HCD0'},
    'inventory.c': {
        'USB', 'HID', 'HID.DLL', 'HidD_GetHidGuid', 'HidD_GetAttributes',
        'HidD_GetPreparsedData', 'HidD_FreePreparsedData', 'HidP_GetCaps',
        'HidP_GetLinkCollectionNodes', 'HidP_GetValueCaps', 'HidP_GetButtonCaps',
        'SetupDiEnumDeviceInterfaces', 'SetupDiGetDeviceInterfaceDetailA',
        'SetupDiCreateDeviceInfoList', 'SetupDiOpenDeviceInfoA',
        'CM_Get_Parent', 'CM_Get_Child', 'CM_Get_Sibling', 'CM_Get_Device_IDA', 'CM_Get_DevNode_Registry_PropertyA',
        'CreateEventA', 'WaitForSingleObject', 'GetOverlappedResult', 'CancelIo',
        r'USB\VID_', r'HID\VID_', r'USB\ROOT_HUB', r'PCI\VEN_', '&DEV_', '&PID_', 'MI_', 'REV_',
    },
    'hidclass.c': {'RDCTOUCH', 'RDCHIDI'},
    'winreport.c': {'USB', 'HID', 'RDCTOUCH', 'RDCHIDI', 'Device index: %lu', 'Driver device index: %lu'},
}

R4_TEMPLATES = {
    'usbview.c': {
        'VID: <vendor_id>': ('VID: ',),
        'PID: <product_id>': ('PID: ',),
        'bcdDevice: <value>': ('bcdDevice: ',),
        'Declared length: <value>': ('Declared length: ',),
        'Length as read: <value>': ('Length as read: ',),
        'USB request stage: <stage>': ('USB request stage: ',),
        'USB controller alias: HCD<n>': ('USB controller alias: HCD',),
        'USB connection status: <status>': ('USB connection status: ',),
        'Descriptor read status: <value>': ('Descriptor read status: ',),
        'Descriptor read status: absent': ('absent',),
        'Descriptor read status: short': ('short',),
        'Descriptor read status: stalled': ('stalled',),
        'Interface: <value>': ('Interface: ',),
        'Port path: <path>': ('Port path: ',),
        '<n> (usage unknown)': (' (usage unknown)',),
        '<n> other HID collections (usage pages <list>).': (' other HID collections (usage pages ', ').'),
        'see Device <device_number>': ('see Device ',),
    },
    'hidclass.c': {
        'Hardware ID: <id>': ('Hardware ID: ',),
        'HID VID: <four hex digits>h': ('HID VID: ',),
        'HID PID: <four hex digits>h': ('HID PID: ',),
        'HID version: <four hex digits>h': ('HID version: ',),
        'Usage page: <value>': ('Usage page: ',),
        'Usage: <value>': ('Usage: ',),
        'Input report length: <n> bytes': ('Input report length: ', ' bytes'),
        'Output report length: <n> bytes': ('Output report length: ',),
        'Feature report length: <n> bytes': ('Feature report length: ',),
        'Link collections: <n>': ('Link collections: ',),
        'Link collection <n>: parent <n>, type <n>, usage page <page>h, usage <usage>h':
            ('Link collection ', ': parent ', ', type ', ', usage page ', ', usage '),
        '<type> value capabilities: <n>': (' value capabilities: ',),
        '<type> button capabilities: <n>': (' button capabilities: ',),
        '<type> value capabilities: unavailable': ('unavailable',),
        '  Report <id>h, link <n>, usage page <page>h, usages <first>h..<last>h':
            ('  Report ', ', link ', ', usages '),
        '    Bit size <size>, count <count>': ('    Bit size ', ', count '),
        '      Logical <logical_min>..<logical_max>, physical <physical_min>..<physical_max>, unit <unit>h, exponent <exponent>':
            ('      Logical ', '..', ', physical ', ', unit ', ', exponent '),
        '<n> (usage unknown)': (' (usage unknown)',),
        '<n> other HID collections (usage pages <list>).': (' other HID collections (usage pages ', ').'),
        'see Device <device_number>': ('see Device ',),
    },
    'report.c': {
        'Port path: <path>': ('Port path: ',),
        'Parent hub: Root hub': ('Parent hub: ', 'Root hub'),
        'Host controller: <pci_id>': ('Host controller: ',),
        'Controller service: <service>': ('Controller service: ',),
        'Windows USB location: <location>': ('Windows USB location: ',),
        'USB speed: <speed>': ('USB speed: ',),
    },
    'winreport.c': {
        'USB request stage: <stage>': ('USB request stage: ',),
        'USB connection status: <status>': ('USB connection status: timed out',),
    },
}


def literals(source):
    parts = []
    line = 0
    for token in TOKEN.finditer(source + '\n;'):
        if token.lastgroup == 'skip':
            continue
        if token.lastgroup == 'string':
            if not parts:
                line = source.count('\n', 0, token.start()) + 1
            parts.append(ast.literal_eval(token[0]))
        elif parts:
            # Dialog filters include NUL-separated entries and menu accelerators
            # follow a tab. Each visible line or entry has its own record wording.
            for entry in re.split(r'[\r\n\0\t]+', ''.join(parts)):
                yield entry, line
            parts.clear()


def section(record, number):
    return re.search(
        rf'^## {number}\. [^\n]*\n(.*?)(?=^## |\Z)', record, re.M | re.S
    )[1]


def documented():
    record1 = (DESIGN / '0001-scope-layout-and-move.md').read_text(encoding='ascii')
    record6 = (DESIGN / '0006-troubleshooting-info-and-logging.md').read_text(encoding='ascii')
    record7 = (DESIGN / '0007-rdchid-vxd.md').read_text(encoding='ascii')
    wording = set(re.findall(r'\x60([^\x60\n]+)\x60', section(record6, 12) + section(record7, 12)))
    # Record 0001 decision 26 gives the approved settings program name.
    wording.update(re.findall(
        r'^26\. \*\*Setup and the settings client \(maintainers\):\*\*[^\n]*?'
        r'The settings client is the standalone program "([^"\n]+)"', record1, re.M))
    # Record 0006 section 12 incorporates the reason short names in section 4.4.
    reasons = section(record6, 4).split('### 4.4 ', 1)[1].split('\n### ', 1)[0]
    wording.update(re.findall(r'^\| \d+ \| \d+ \| ([^|]+) \|', reasons, re.M))
    # Record 0007 section 7 gives the short text for every reason 11 case.
    wording.discard("the platform's I2C interface is too old")
    wording.update(re.findall(r'Its draft short text is "([^"\n]+)"', section(record7, 7)))
    return wording


# Record 0013 section 11, including the wording it inherits from 0002.
CALIBRATION = {
    'Serial Touch Screen (RDC)',  # Record 0002 Q5 (device name).
    'Calibrate', 'Needs calibration', 'Diagnostics', 'About',
    'Error or refused', 'No touch device', 'Not ready', 'Pad active',
    'Pad disabled', 'Pen in range', 'Some sources unavailable', 'Touch ready',
    'Touching', 'Unavailable', 'In use by another session', 'Choose a touch screen', 'Choose finger or pen', 'Access denied',
    'Calibration save could not be confirmed.',
    'Press Enter to start.', 'Lift, then touch the next target',
    'Calibration cannot use this video mode.',
    'The display changed. Start calibration again.', 'The touch screen was disconnected.',
    'Calibration could not be saved.', 'Calibration could not be reset.',
    'Calibration reset.', 'Nothing to repair.', 'No touch screen was found.',
    'Another program changed the calibration. Run calibration again?',
    'This touch screen needs its calibration to work. Calibrate it again instead.',
    'Calibration store busy. Try again.', 'Calibration restored from backup.',
    'Calibration store still busy. Close the program using the calibration store or restart Windows and try again.',
    'Calibration timed out. The old settings are kept.',
    'Calibration store unavailable. Restart Windows and try again.', 'Apply saved calibration',
    'Calibration store damaged. Run RDCHCF32 /REPAIR.',
    'Calibration store damaged. Run the matching Setup and choose Repair.',
    'Restart the computer',
    'Calibration store still busy. Close the program using the calibration store or restart the computer and try again.',
    'Calibration store damaged. Run RDCHCFN /REPAIR.', 'Restart Windows',
    'Touch and hold the target until it moves. Press Esc to cancel.', 'Calibration saved.',
    'Check the result: draw on the screen, then choose Accept or Retry.',
    'Calibration is unavailable for this touch screen.',
    'Calibration is unavailable for this touch screen. If Windows reads it as a touch screen, calibrate it in '
    'Control Panel, Tablet PC Settings.',
}
CALIBRATION_DRAFTS = {
    'Calibration complete.', 'Calibration skipped.', 'Calibration cancelled.',
    'Calibration could not be completed. Use Calibrate in Settings.',
    'Open Settings to check the saved calibration.',
    'Open Settings to apply saved calibration or repair the calibration store.',
}
CALIBRATION |= {
    'Calibration store unavailable. Restart the computer and try again.',
    'Calibration store unavailable.',
    'The touch screen is busy. Try again.',
    'Calibration is active on the selected screen. Some other screens did not receive the saved calibration.',
    'This calibration is shared with another device of the same model.',
    '/CALIBRATE [/ELEVATED] [/SETUP]', '/REPAIR', '/RESET',
    'Accept (A) / Retry (R)', 'Retry (R) or cancel (Esc).',
    'This screen will stop working as a pointer. Continue?',
    'Calibration was saved. Apply saved calibration to use it.',
    'Another program changed the calibration.',
    'Calibration could not be applied.',
    'Touch and move on the screen to check the serial stream.', 'No valid frames.',
    'The serial port is in use. Try again.',
}
CALIBRATION.update({
    'This touch screen needs calibrating before it can be used.', 'Calibrate now', 'Later',
})  # Record 0002 section 15.4
# Record 0013 section 14.10, per-type entry points (Draft until approved),
# with the report's stick token and unknown-kind line of section 14.2.
# Window titles: RDC WinHID, the program, then the version from rdchver.h.
TITLES = {'RDC WinHID Driver log ', 'RDC WinHID Calibration ', 'RDC WinHID Monitor ', 'RDC WinHID Settings '}
PERTYPE_DRAFTS = {
    'Touch pad', 'TrackPoint', 'Touch screen', 'Pen', 'Type: ', 'stick', 'Kind: unknown ',
    'No touch pad found.', 'No TrackPoint found.', 'No touch screen found.', 'No pen found.',
    'There are no settings to change for this touch pad.',
    'There are no settings to change for this TrackPoint.', '&Calibrate',
    'Usage: RDCHCF32 [/touchpad | /trackpoint | /touchscreen | /pen | /calibrate | /report file | /snapshot [folder] | /quicksave | /log [file] | /settings [file]]',
}
# The start of the status icon's one-line tooltip.
TITLES.add('RDC WinHID: ')
# The title of a quick save's notice (record 0013, 14.11).
TITLES.add('RDC WinHID')
# Record 0013 section 4: the status icon's choice, in Settings and in the menu.
STATUS_DRAFTS = {
    '&Show the status icon when Windows starts',
    'Show the status icon when Windows starts',
}
# Record 0009 section 8.
START_CHECK = {
    'Windows could not start the RDC WinHID driver for this device. '
    'Run Setup again. If the device still does not work, remove RDC WinHID: '
    'the device then goes back to Windows.',
    # The question the same box ends with; Yes starts SETUP /restore.
    '\n\nGive this device back to Windows now?',
    'Give this device back to Windows now?',
}
# The hosted device lines: the names Setup shows.
HOSTED_NAMES = {'USB game pad', 'USB touch screen'}
# The settings window's texts outside src/win32/ui (record 0049, a draft until
# approved); the others are in ui-strings.txt.
WINDOW_DRAFTS = {
    'The old direction of the touch screen is back, because nobody said that the new one was right.',
    'The old direction of the touch screen could not be put back.',
}
CALIBRATION_INTERNAL = {
    'calserialreg.c': {'TouchCalData', 'TouchCalBackup', 'advapi32.dll', 'RegDeleteKeyExA',
                       r'\Active', r'\Retained'},
    'calsetup.h': {r'Software\RDC\WinHid\Retained\Serial\Calibration',
                   r'Software\RDC\WinHid\Serial\CalibrationInventory',
                   r'SYSTEM\CurrentControlSet\Services\WDMHOST\Drivers\RDCTOUCH\Parameters',
                   r'SYSTEM\CurrentControlSet\Services\WDMHOST\Drivers\RDCTOUCH\Parameters\CalibrationStatus',
                   'LegacyConfigurationBinding'},
    'setupcal.c': {r'Software\RDC\WinHid', 'InstallationIdentity'},
    'startwin.c': {'\n\n', r'Software\RdcHidMonStart', r'Global\RDCNTSetup', r'SYSTEM\Setup',
                   'SystemSetupInProgress', 'OOBEInProgress', 'setupapi.dll', 'cfgmgr32.dll',
                   'kernel32.dll', 'SetupDiGetClassDevsA', 'SetupDiEnumDeviceInfo',
                   'SetupDiGetDeviceRegistryPropertyA', 'SetupDiGetDeviceInstanceIdA',
                   'SetupDiDestroyDeviceInfoList', 'CM_Get_DevNode_Status', 'OutputDebugStringA',
                   'shell32.dll', 'ShellExecuteA', 'runas', '/restore', r'RDCHID\SETUP.EXE', r'\SETUP.EXE',
                   # Debug output only.
                   'message shown', 'message already shown in this logon',
                   'message not shown or closed again', '%08lX%08lX ',
                   'no longer failing, no message', 'status not readable, no message',
                   'Setup or Windows installation running, no message', 'no driver failed to start',
                   'RDCHMON start check: %s, %s, code %lu', 'RDCHMON start check: %s'},
    'monfirst.c': {'"%s" /CALIBRATE /FIRSTUSE'},
    'callink.c': {r'\\.\RDCHID', r'\\.\RDCPS2', r'\\.\RDCSMB',
                  r'\\.\RDCHIDI', r'\\.\RdcTouch', r'\\.\RDCTSER',
                  r'\\.\WDMKIT', 'RdcTouch'},
    'client.c': {'/DIAGNOSTICS'},
    'montray.c': {'\\REPORT.TXT', '\\r\\nIncomplete: ',
                  'SYSTEM\\CurrentControlSet\\Services\\rdcps2',
                  'SYSTEM\\CurrentControlSet\\Services\\rdcsmb',
                  'SYSTEM\\CurrentControlSet\\Services\\rdchidi',
                  'SYSTEM\\CurrentControlSet\\Services\\rdctouch',
                  'SYSTEM\\CurrentControlSet\\Services\\rdctser',
                  r'\\.\RDCPS2', r'\\.\RDCSMB', r'\\.\RDCHIDI', r'\\.\RdcTouch', r'\\.\RDCTSER',
                  r'\\.\WDMKIT', 'RdcTouch',
                  'RDCHCF32.EXE', 'RDCHCFN.EXE', 'RDCHCF32.EXE /quicksave', 'NUL', '/CALIBRATE', '/CALIBRATE /ELEVATED', '/DIAGNOSTICS',
                  '/touchpad', '/trackpoint', '/touchscreen', '/pen', 'open', '...', 'EnableBalloonTips',
                  r'Software\Microsoft\Windows\CurrentVersion\Explorer\Advanced',
                  'runas', '/STATUS', 'shell32.dll', 'Shell_NotifyIconA', 'ShellExecuteA',
                  'TaskbarCreated', 'RdcHidMonShowStatus', 'RdcHidStatus', 'STATIC',
                  r'Software\RDC\WinHid', 'ShowStatus'},
    'calpipe.c': {'kernel32.dll', 'GetNamedPipeServerSessionId', 'WTSGetActiveConsoleSessionId',
                  'CancelIo', 'PeekNamedPipe'},
    'calmain.c': {
        'RDCHID.VXD', 'RDCPS2', 'RDCSMB', 'RDCHIDI', 'RDCTOUCH.SYS', 'RDCTSER',
        r'\Calibration', r'\rdctouch\Parameters',
        r'\rdchidi\Parameters', r'\rdctser\Parameters', 'Calibration',
        'TouchCalData', 'TouchCalBackup', 'SerialTouch', 'TouchCalHold', 'TouchCalTimeout',
        'Publication', '\\', r'Software\RDC\WinHid\Serial\Parameters',
        'elo', 'mtouch', 'penmount', 'egalax', 'SHELL32.DLL', 'ShellExecuteExA', 'runas', 'STATIC',
        '/REPAIR /ELEVATED', '/RESET /ELEVATED', '/CALIBRATE /ELEVATED /SETUP',
        '/CALIBRATE /ELEVATED', '%s %lu (%s)', 'pen', 'screen',
    },
    'calflow.c': {r'SYSTEM\CurrentControlSet\Services\WDMHOST\Drivers\RDCTOUCH\Parameters'},
    'calui.c': {'RdcHidCalibration', 'USER32.DLL', 'SetProcessDPIAware', 'EnumDisplaySettingsA',
                'RegisterHotKey', 'UnregisterHotKey'},
    'calstore.c': {'COM', '\\Calibration\\', '\\Registry\\Machine\\'},
    'calui_logic.c': {
        '/CALIBRATE', '/REPAIR', '/RESET', '/ELEVATED', '/SETUP',
        # Internal invocation grammar from record 0013 section 9.1.
        '/SETUPQUERY', '/SETUPRUN', '/FIRSTUSE', '/TARGET', '/ROUTE', '/ATTEMPT',
        'DOS', 'WINREAL', 'WINENH', 'WIN9X', 'NT',
    },
    'rdchcfn.rc': {'rdchcfn.manifest', 'settings.ico', *ICONS, 'StringFileInfo', '040904B0', 'Build',
                   'VarFileInfo', 'Translation'},
    'window.c': {'/CALIBRATE', 'COMDLG32.DLL', 'GetSaveFileNameA', 'USER32.DLL',
                 '"%s"', 'RDCHMON.EXE', '/padsettings %u.%u.%lu', 'NOTEPAD.EXE %s', 'SHELL32.DLL',
                 'ShellExecuteExA', 'runas', 'README.TXT', 'SETTINGS.TXT'},
    'privacy.c': {'KERNEL32.DLL', 'GetShortPathNameA'},
    'padmodel.c': {'NOSTICKSCROLL'},
    'hosted.c': {r'\\.\RdcUsbPad', r'\\.\RdcTouch', 'RDCUPAD', 'RDCTOUCH', ' - driver: '},
}


# Awaiting approval: the plain words of the window's Devices list.
DEVICE_LIST_DRAFTS = {
    'Pointing device', 'Keyboard', 'RDC WinHID driver', 'Windows driver', 'Other driver',
    'No driver', 'SMBus touch pad', 'I2C HID touch pad', 'I2C HID mouse', 'I2C HID keyboard',
    'I2C HID touch screen', 'I2C HID pen', 'working', 'not working', 'switched off',
    'not working (problem %u)', 'Device', 'A device', ': needs calibration', ': not working',
    ': switched off', ': refused by the driver', 'refused by the driver', 'needs calibration',
    '%s could not be opened.',
}
# Registry names, driver names and layout of the same list.
DEVICE_LIST_INTERNAL = {
    'HIDClass', 'Mouse', 'ProviderName', 'FriendlyName', 'Microsoft', 'Retro Driver Consortium',
    r'SYSTEM\CurrentControlSet\Control\Class', '.sys', '.vxd', ', ',
    'rdchid', 'plat', 'rdcupad', 'rdcutpad', 'plati2c',
    '*vkd', '*vmouse', '*ntkern', '*ios', '*configmg', '*vcomm', '*pci', '*acpi',
    'vcomm.vxd', 'ntkern.vxd', 'mmdevldr.vxd', 'ios.vxd', 'serenum.vxd', 'isapnp.vxd', 'bios.vxd',
    'hidusb.sys', 'usbhub.sys', 'uhcd.sys', 'openhci.sys',
    'busmouse', 'i8042prt', 'inport', 'kbdclass', 'mouclass', 'sermouse',
    ' (%u)', '     ',
}


def window_texts():
    """The settings window's own list, which must be neither short nor long."""
    listed = {}
    part = None
    for line in (WIN32 / 'test' / 'ui-strings.txt').read_text(encoding='ascii').splitlines():
        if line.startswith('['):
            part = line
        elif line and not line.startswith('#'):
            listed[ast.literal_eval(line)] = part
    found = {}
    for path in sorted((WIN32 / 'ui').glob('*.[ch]')):
        if path.name == 'uidemo.c':     # not shipped
            continue
        for label, line in literals(path.read_text(encoding='ascii')):
            found.setdefault(label, f'{path.name}:{line}')
    for label in sorted(found.keys() - listed.keys()):
        print(f'{found[label]}: not in ui-strings.txt: {label!r}')
    for label in sorted(listed.keys() - found.keys()):
        print(f'ui-strings.txt: nowhere in src/win32/ui: {label!r}')
    if found.keys() != listed.keys():
        raise SystemExit(1)
    shown = sum(part == '[shown]' for part in listed.values())
    print(f'Settings window: {shown} texts, {len(listed) - shown} names listed')


def missing_icons():
    """Pictures the page of the status icon draws that a program does not carry."""
    pages = (WIN32 / 'ui' / 'uipages.c').read_text(encoding='ascii')
    drawn = re.search(r'BYTE icons\[\] = \{([^}]*)\}', pages).group(1)
    return [f'{name}: no icon {number}, which ui/uipages.c draws'
            for name in ('rdchcf32.rc', 'rdchcfn.rc', 'ui/uidemo.rc')
            for number in re.findall(r'\d+', drawn)
            if not re.search(rf'(?m)^{number} ICON ', (WIN32 / name).read_text(encoding='ascii'))]


def main():
    lost = missing_icons()
    if lost:
        print('\n'.join(lost))
        return 1
    window_texts()
    known = DEVICE_LIST_DRAFTS | documented() | CALIBRATION | CALIBRATION_DRAFTS | PERTYPE_DRAFTS | TITLES | START_CHECK | STATUS_DRAFTS | WINDOW_DRAFTS | HOSTED_NAMES
    record = section((DESIGN / '0016-device-report.md').read_text(encoding='ascii'), 12)
    r4_words = set(re.findall(r'\x60([^\x60\n]+)\x60', record))
    for template_map in R4_TEMPLATES.values():
        undocumented = template_map.keys() - r4_words
        if undocumented:
            raise SystemExit(f'Unlisted R4 formats: {sorted(undocumented)}')
    missing = {}
    checked = set()
    record16 = set()
    core = WIN32.parent / 'core' / 'diag'
    report_sources = ('rptout.c', 'rptout.h', 'snapblk.c', 'snapexport.c', 'hiddump.c',
                      'usbdump.c', 'findings.c')
    sources = [*WIN32.glob('*.c'), *WIN32.glob('*.h'), WIN32 / 'rdchcf32.rc', WIN32 / 'rdchcfn.rc',
               *(WIN32 / 'calcli').glob('*.c'), *(WIN32 / 'calcli').glob('*.h'),
               WIN32 / 'rdchmon' / 'montray.c', WIN32 / 'rdchmon' / 'monstatus.c', WIN32 / 'rdchmon' / 'startwin.c', WIN32.parent / 'nt' / 'setup' / 'setupcal.c',
               *(core / name for name in report_sources)]
    for path in sorted(sources):
        excluded = (FORMAT | set(REPORT_FORMAT) | EXCLUDED.get(path.name, set()) |
                    REPORT_INTERNAL.get(path.name, set()))
        excluded |= CALIBRATION_INTERNAL.get(path.name, set())
        excluded |= R4_INTERNAL.get(path.name, set())
        if path.name in ('winreport.c', 'inventory.c', 'hosted.c'):
            excluded |= DEVICE_LIST_INTERNAL
        if path.name == 'hiddump.c':
            excluded |= HID_TERMS
        source = path.read_text(encoding='ascii')
        vocabulary_lines = set()
        if path.name == 'setupallow.h':
            # Only comparison operands are excluded. Emitted marks, variables
            # and fixed message text still go through the wording check.
            for array in ('classes', 'services', 'config', 'inf_names', 'settings'):
                table = re.search(rf'\bsetup_{array}\[\]\s*=\s*\{{(.*?)\}};',
                                  source, re.S)
                # Class GUIDs contain braces in strings, never a closing brace
                # followed by a semicolon.
                first = source.count('\n', 0, table.start(1)) + 1
                last = source.count('\n', 0, table.end(1)) + 1
                vocabulary_lines.update(range(first, last + 1))
        templates = {
            fragment: wording
            for wording, fragments in RECORD16_TEMPLATES.get(path.name, {}).items()
            for fragment in fragments
        }
        if path.name in R4_TEMPLATES:
            templates.update({
                fragment: wording
                for wording, fragments in R4_TEMPLATES[path.name].items()
                for fragment in fragments
            })
        for label, line in literals(source):
            if line in vocabulary_lines:
                continue
            if label in excluded:
                continue
            if label in known:
                checked.add(label)
            elif label in templates:
                record16.add(templates[label])
            elif (label in RECORD16.get(path.name, set()) or
                  path.name in R4_TEMPLATES and label in r4_words or
                  path.name == 'hidclass.c' and label in {'Input', 'Output', 'Feature'} and
                  all(f'`{name}`' in record for name in ('Input', 'Output', 'Feature'))):
                record16.add(label)
            else:
                missing.setdefault(label, []).append(f'{path.name}:{line}')
    print(f'RDCHCF32 record 0016 wording: {len(record16)} matched entries (section 12)')
    for label, locations in sorted(missing.items()):
        print(f'{", ".join(locations)}: unlisted RDCHCF32 string {label!r}')
    if missing:
        print(f'RDCHCF32 strings: {len(missing)} unlisted of {len(checked)}')
        return 1
    print(f'RDCHCF32 strings: {len(checked)} listed')
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
