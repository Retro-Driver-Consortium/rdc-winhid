/*
 * Real relocation image entry and common host, with fake kernel and
 * hardware.
 */
#define TEST_BOOT_IMAGE
#include "tentry.c"

#include "../img_rel.c"

void UsbPciRelocateAll(void)
{
    Mark('G');
}

int __cdecl main(void)
{
    ULONG settings[] = { (ULONG)-1, 0, 1, 2, 3 };
    unsigned i;

    ServiceName = L"platrel";
    for (i = 0; i < sizeof(settings) / sizeof(settings[0]); i++) {
        RelocSetting = settings[i];
        Used = 0;
        Trace[0] = 0;
        Check(DriverEntry(&Driver, NULL) == STATUS_SUCCESS, "relocation image starts");
        Check(strcmp(Trace, RelocSetting == 2 ? "G" : "") == 0,
              "only explicit mode 2 moves BARs, with no worker or shutdown device");
    }
    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
