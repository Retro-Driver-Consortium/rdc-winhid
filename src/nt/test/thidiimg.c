/* Exercise the HID image lifecycle against a fake I2C provider. */
#include <stdio.h>
#include <string.h>
#include <stdarg.h>
#include <wchar.h>
#include "../ntdrv.h"
#include "../platimg.h"
#include "../i2cif.h"
#include "i2chid.h"
#include "rdchsetrd.h"

volatile ULONG RdcSetSerial;

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT, PUNICODE_STRING);
void RdcCtlInstall(PDRIVER_OBJECT Driver) { (void)Driver; }

static FILE_OBJECT ProviderFile, PlatformFile;
static BOOLEAN PlatNtPresent;
static unsigned Ports, PlatformRefs, InputPasses;
static const I2C_BUS *ClientBus;
static BOOLEAN ProviderReady, CanStart;
static int Opens, Starts, Closes, Stops, Notices, Checks, Failures;

static void Check(int ok, const char *what)
{
    Checks++;
    if (!ok) {
        printf("FAIL %s\n", what);
        Failures++;
    }
}

static KIRQL Irql;
static ULONG UsbLevelRaw;
ULONG UsbDebugLevel;
static ULONG WheelValue, ZoomStep, ClampLogs, RegistryCalls, Handles, Banners;
static BOOLEAN WheelPresent, ZoomStepPresent, HaveLevel, FailPorts, FailHost;
static ULONG BannerApplied, BannerRaw, PortFailures;
static WCHAR Service[] = L"\\Registry\\Machine\\System\\Services\\RDCHIDI";
static UNICODE_STRING Path = { sizeof(Service) - sizeof(WCHAR), sizeof(Service), Service };
static const WCHAR FallbackService[] = L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\RDCHIDI";
static BOOLEAN ExpectFallback;

KIRQL NTAPI KeGetCurrentIrql(void) { return Irql; }
/* The kernel header declares the two as imports. */
#pragma warning(disable: 4273)
#undef KeRaiseIrql
#undef KeLowerIrql
VOID NTAPI KeRaiseIrql(KIRQL To, PKIRQL Old) { *Old = Irql; Irql = To; }
VOID NTAPI KeLowerIrql(KIRQL To) { Irql = To; }

void UsbMemCpy(void *to, const void *from, ULONG length) { memcpy(to, from, length); }

VOID NTAPI RtlInitUnicodeString(PUNICODE_STRING target, PCWSTR source)
{
    target->Buffer = (PWSTR)source;
    target->Length = (USHORT)(wcslen(source) * sizeof(WCHAR));
    target->MaximumLength = target->Length + sizeof(WCHAR);
}

NTSTATUS NTAPI IoGetDeviceObjectPointer(PUNICODE_STRING name, ACCESS_MASK access,
                                         PFILE_OBJECT *file, PDEVICE_OBJECT *device)
{
    (void)access;
    Check(Irql == PASSIVE_LEVEL && wcscmp(name->Buffer, L"\\Device\\PlatNt") == 0,
          "HID probes the platform device at PASSIVE_LEVEL");
    if (!PlatNtPresent) return STATUS_OBJECT_NAME_NOT_FOUND;
    *file = &PlatformFile;
    *device = NULL;
    PlatformRefs++;
    return STATUS_SUCCESS;
}

static void DropPlatformReference(PVOID object)
{
    Check(object == &PlatformFile && PlatformRefs == 1, "HID releases the platform reference");
    PlatformRefs--;
}

PDRIVER_OBJECT NtRefDriver(const WCHAR *name, BOOLEAN *absent)
{ (void)name; (void)absent; return NULL; }

#define ObDereferenceObject DropPlatformReference
#include "rdcrefuse.c"
#undef ObDereferenceObject

NTSTATUS NTAPI ZwOpenKey(PHANDLE key, ACCESS_MASK access, POBJECT_ATTRIBUTES attributes)
{
    (void)access;
    RegistryCalls++;
    Check(Irql == PASSIVE_LEVEL, "ZwOpenKey runs at PASSIVE_LEVEL");
    if (attributes->RootDirectory) {
        Check((BOOLEAN)(attributes->RootDirectory == (HANDLE)1 &&
                        !wcscmp(attributes->ObjectName->Buffer, L"Parameters")),
              "Parameters opened relative to the service");
        *key = (HANDLE)2;
    } else {
        PUNICODE_STRING path = attributes->ObjectName;

        if (ExpectFallback) {
            if (path->Length != sizeof(FallbackService) - sizeof(WCHAR) ||
                memcmp(path->Buffer, FallbackService, path->Length) != 0) {
                Check(FALSE, "open the host's fallback service key");
                return STATUS_OBJECT_NAME_NOT_FOUND;
            }
        } else {
            Check((BOOLEAN)(path == &Path), "use the entry RegistryPath");
        }
        *key = (HANDLE)1;
    }
    Handles++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE key, PUNICODE_STRING name,
                               KEY_VALUE_INFORMATION_CLASS info, PVOID data,
                               ULONG length, PULONG used)
{
    PKEY_VALUE_PARTIAL_INFORMATION value = data;
    ULONG actual;
    RegistryCalls++;
    Check(Irql == PASSIVE_LEVEL, "ZwQueryValueKey runs at PASSIVE_LEVEL");
    Check((BOOLEAN)(info == KeyValuePartialInformation &&
          length >= FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(actual)),
          "query has space for a DWORD");
    Check((BOOLEAN)(wcsncmp(name->Buffer, L"Stick", 5) != 0),
          "HIDI skips reserved stick settings");
    Check(wcscmp(name->Buffer, L"TouchNative") != 0,
          "legacy HIDI skips the WDM TouchNative setting");
    if (!wcscmp(name->Buffer, L"WheelMode") && key == (HANDLE)2 && WheelPresent)
        actual = WheelValue;
    else if (!wcscmp(name->Buffer, L"WheelMode") && key == (HANDLE)1)
        actual = 1;
    else if (!wcscmp(name->Buffer, L"TouchZoomStep") && ZoomStepPresent &&
             key == (ExpectFallback ? (HANDLE)1 : (HANDLE)2))
        actual = ZoomStep;
    else if (!wcscmp(name->Buffer, L"DebugLevel") && key == (HANDLE)2 && HaveLevel)
        actual = UsbLevelRaw;
    else
        return STATUS_OBJECT_NAME_NOT_FOUND;
    value->Type = REG_DWORD;
    value->DataLength = sizeof(actual);
    memcpy(value->Data, &actual, sizeof(actual));
    *used = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(actual);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE key)
{
    RegistryCalls++;
    Check(Irql == PASSIVE_LEVEL, "ZwClose runs at PASSIVE_LEVEL");
    Check((BOOLEAN)(key == (HANDLE)1 || key == (HANDLE)2), "close each opened key");
    Handles--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PlatDriverEntry(PDRIVER_OBJECT driver, PUNICODE_STRING path)
{
    ULONG calls = RegistryCalls;
    (void)path;
    Check(Handles == 0, "registry handles closed before the shared entry");
    Irql = DISPATCH_LEVEL;
    Check((BOOLEAN)(RdcGetConfig("WheelMode", 7) ==
                    (WheelPresent ? (WheelValue > 2 ? 2 : WheelValue) : 1)),
          "cache full before the shared entry");
    Check(RdcGetConfig("TouchpadPinch", 7) == 7, "missing entry uses caller default");
    Check(RdcGetConfig("TouchZoomStep", 7) == (ZoomStepPresent ? 2UL : 7UL),
          "cache clamps a value below the minimum");
    Check(RdcGetConfig("Smbus", 7) == 7, "host setting is outside winhid cache");
    RdcSetLoad(&Path, PlatImage.ServiceName);
    Check(RegistryCalls == calls, "lookups and elevated load never query registry");
    Irql = PASSIVE_LEVEL;
    if (FailHost) return STATUS_UNSUCCESSFUL;
    UsbDebugLevel = HaveLevel ? UsbLevelRaw : 2;
    PlatImage.Init(driver);
    /* A failed port creation has already been handled by the image's Init. */
    return STATUS_PENDING;
}

static void SettingsTest(void)
{
    const ULONG levels[] = { 0, 0, 1, 2, 99, 0xFFFFFFFFUL };
    const ULONG applied[] = { 1, 0, 1, 2, 2, 2 };
    ULONG i;
    WheelPresent = ZoomStepPresent = TRUE;
    WheelValue = 99;
    FailPorts = TRUE;
    for (i = 0; i < sizeof(levels) / sizeof(levels[0]); i++) {
        HaveLevel = (BOOLEAN)(i != 0);
        UsbLevelRaw = levels[i];
        Check(DriverEntry(NULL, &Path) == STATUS_SUCCESS,
              "successful shared entry stays successful when port creation fails");
        Check(UsbDebugLevel == 2 * applied[i], "DebugLevel mapping");
        Check(BannerApplied == applied[i] && BannerRaw == (HaveLevel ? UsbLevelRaw : 1),
              "banner has applied and as-read levels");
    }
    Check(PortFailures == 6 && Banners == 6, "image Init runs after the cache is filled");
    Check(ClampLogs == 2, "emit each range warning once");
    WheelPresent = ZoomStepPresent = FALSE;
    FailHost = TRUE;
    Check(DriverEntry(NULL, &Path) == STATUS_UNSUCCESSFUL && Banners == 6,
          "service fallback is cached and shared entry failure is returned");
    FailPorts = FALSE;
}

static void RegistryPathTest(void)
{
    UNICODE_STRING emptyPath = { 0 };
    WCHAR longName[256];
    ULONG calls, i;

    ExpectFallback = TRUE;
    WheelPresent = ZoomStepPresent = TRUE;
    WheelValue = 2;
    ZoomStep = 1;

    DriverEntry(NULL, NULL);
    Check(RdcGetConfig("WheelMode", 7) == 2 && RdcGetConfig("TouchZoomStep", 7) == 2,
          "NULL RegistryPath reads Parameters and the fallback service key");
    DriverEntry(NULL, &emptyPath);
    Check(RdcGetConfig("WheelMode", 7) == 2 && RdcGetConfig("TouchZoomStep", 7) == 2,
          "zero-length RegistryPath reads Parameters and the fallback service key");

    for (i = 0; i < sizeof(longName) / sizeof(longName[0]); i++) longName[i] = L'x';
    longName[i - 1] = 0;
    calls = RegistryCalls;
    RdcSetLoad(NULL, longName);
    Check(RegistryCalls == calls && RdcGetConfig("WheelMode", 7) == 7 &&
          RdcGetConfig("TouchZoomStep", 7) == 7, "over-long service name uses defaults");
    longName[i - 1] = L'x';
    RdcSetLoad(&emptyPath, longName);
    Check(RegistryCalls == calls && RdcGetConfig("WheelMode", 7) == 7 &&
          RdcGetConfig("TouchZoomStep", 7) == 7, "unterminated service name uses defaults");
}

BOOLEAN NtI2cOpen(I2C_BUS *bus, PFILE_OBJECT *file)
{
    Opens++;
    if (!ProviderReady) return FALSE;
    Check((BOOLEAN)(ClientBus == NULL), "no existing reference on open");
    ClientBus = bus;
    bus->Version = I2C_BUS_VERSION;
    *file = &ProviderFile;
    return TRUE;
}

void NtI2cClose(const I2C_BUS *bus, PFILE_OBJECT file)
{
    Check((BOOLEAN)(bus == ClientBus && file == &ProviderFile), "close the open provider");
    Closes++;
    ClientBus = NULL;
}

BOOLEAN I2cHidEnabled(void) { return TRUE; }

int I2cHidStart(const I2C_BUS *bus)
{
    Check((BOOLEAN)(bus == ClientBus && bus->Version == I2C_BUS_VERSION),
          "start uses the open provider");
    Starts++;
    return CanStart ? I2C_OK : I2C_NOT_READY;
}

void I2cHidStop(void)
{
    Check((BOOLEAN)(ClientBus != NULL), "stop the HID client before closing the provider");
    Stops++;
}

void UsbLog(ULONG level, const char *format, ...)
{
    va_list args;
    if (level == LOG_INFO && strstr(format, "plati2c interface unavailable")) Notices++;
    if (level == LOG_ERR && strstr(format, "outside")) ClampLogs++;
    if (level == LOG_ERR && strstr(format, "could not create input ports")) PortFailures++;
    if (level == LOG_ERR && strstr(format, "log level")) {
        Banners++;
        va_start(args, format);
        (void)va_arg(args, const char *);
        (void)va_arg(args, ULONG);
        (void)va_arg(args, ULONG);
        (void)va_arg(args, ULONG);
        (void)va_arg(args, ULONG);
        BannerApplied = va_arg(args, ULONG);
        BannerRaw = va_arg(args, ULONG);
        va_end(args);
    }
}

void NtInputRegisterOps(const NT_INPUT_OPS *ops) { (void)ops; }
NTSTATUS NtInputCreate(PDRIVER_OBJECT driver) { (void)driver; Ports++; return FailPorts ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS; }
NTSTATUS NtInputIoctl(PDEVICE_OBJECT device, PIRP irp)
{ (void)device; (void)irp; return STATUS_SUCCESS; }
void NtInputService(void) {}
void NtClockCheck(void) {}
void HidService(void) { InputPasses++; }
void HidTick(void) {}
void HidSetLeds(ULONG leds) { (void)leds; }
void HidSetTypematic(ULONG delay, ULONG rate) { (void)delay; (void)rate; }
BOOLEAN HidMouseHasWheel(void) { return FALSE; }
ULONG HidMouseButtons(void) { return 0; }
void I2cHidService(void) {}
void I2cHidClientSuspend(void) {}
void I2cHidClientResume(void) {}

int __cdecl main(void)
{
    SettingsTest();
    RegistryPathTest();
    PlatImage.Init(NULL);
    PlatImage.Service(TRUE);
    PlatImage.Service(FALSE);
    Check((BOOLEAN)(Opens == 3 && Starts == 0 && Notices == 1),
          "retry an absent provider and log its absence once");

    ProviderReady = TRUE;
    PlatImage.Service(FALSE);
    Check((BOOLEAN)(Starts == 1 && Closes == 1 && ClientBus == NULL),
          "failed start closes the provider");

    CanStart = TRUE;
    PlatImage.Service(FALSE);
    PlatImage.Service(FALSE);
    Check((BOOLEAN)(Opens == 5 && Starts == 2 && Closes == 1 && ClientBus != NULL),
          "successful retry retains exactly one provider reference");

    PlatImage.Shutdown();
    PlatImage.Shutdown();
    Check((BOOLEAN)(Stops == 1 && Closes == 2 && ClientBus == NULL),
          "shutdown stops the client and releases its reference once");

    {
        unsigned before = Ports, passes = InputPasses;
        PlatNtPresent = TRUE;
        PlatImage.Init(NULL);
        PlatImage.Service(TRUE);
        PlatImage.Service(FALSE);
        PlatImage.Poll();
        PlatImage.Shutdown();
        Check(Ports == before && InputPasses == passes && !PlatformRefs && Opens == 5,
              "platnt leaves legacy HID idle without creating ports or opening a provider");
    }

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
