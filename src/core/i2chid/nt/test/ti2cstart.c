/* Real WDM controller and HID startup against the DesignWare FIFO fixture. */
#define PLAT_I2C_WDM
#define PLAT_HIDI_WDM
#ifndef MAXULONG
#define MAXULONG 0xFFFFFFFFUL
#endif
#define main LegacyPowerFixture
#include "ti2cpm.c"
#undef main

static void *MouseContext;
static int InitRequests;

static int MonitorEvaluate(I2C_TARGET *Target, I2C_METHOD Method, I2C_METHOD_RESULT *Result)
{
    if (Method == I2C_INI) InitRequests++;
    return I2cControllerBus.Evaluate(Target, Method, Result);
}

void HidExtSetMouseOutput(void *Handle, void (*Output)(void *, const USB_MOUSE_EVENT *), void *Context)
{
    chk(Handle == g_mouse && Output == WdmHidMouse, "HID mouse uses its own class delivery");
    MouseContext = Context;
}
void HidExtSetKbdOutput(void *Handle, void (*Output)(void *, const USB_KEY_EVENT *, ULONG), void *Context)
{ (void)Handle; (void)Output; (void)Context; }
void WdmHidMouse(void *Context, const USB_MOUSE_EVENT *Event) { (void)Context; (void)Event; }
void WdmHidKeyboard(void *Context, const USB_KEY_EVENT *Events, ULONG Count)
{ (void)Context; (void)Events; (void)Count; }

int main(void)
{
    int controller, count, candidates, before, sleeps;
    BOOLEAN fallback, keyboard, mouse;
    I2C_TARGET *target;
    I2C_TARGET_INFO info;
    I2C_BUS monitored = I2cControllerBus;
    UCHAR address, data;
    UCHAR descriptor[sizeof(g_desc)];
    UCHAR report[16] = { 0 };
    char context;

    g_cmd = 2;
    g_ini_available = 1;
    monitored.Evaluate = MonitorEvaluate;
    g_bar = 0x90000004UL;
    chk(I2cControllerAssign(0x90000000, (UCHAR *)g_dw, 0x80, MAXULONG, 0, 1, 133) < 0 &&
        g_mmio == 0, "short START range cannot touch DesignWare or LPSS registers");
    chk(I2cControllerAssign(0x90000000, (UCHAR *)g_dw, 0x804, MAXULONG, 0, 1, 133) < 0 &&
        g_mmio == 0 && g_dw[0x804 / 4] == 0, "LPSS reset register must fit in its START range");
    g_bad_type = 1;
    chk(I2cControllerAssign(0x90000000, (UCHAR *)g_dw, sizeof(g_dw),
                            MAXULONG, 0, 0, 133) < 0 && NCtrl == 0,
        "wrong component signature leaves an unknown function alone");
    g_bad_type = 0;
    controller = I2cControllerAssign(0x90000000, (UCHAR *)g_dw, sizeof(g_dw), MAXULONG, 0, 1, 133);
    chk(controller == 0 && g_dw[0x804 / 4] == 3 && g_pci_writes == 0,
        "assigned DesignWare page starts without PCI configuration writes");
    if (controller < 0) return 1;
    before = g_mmio;
    chk(I2cControllerAssign(0x90000000, (UCHAR *)g_dw, sizeof(g_dw), MAXULONG, 0, 1, 133) < 0 &&
        g_mmio == before, "overlapping START ranges are rejected before controller I/O");
    I2cControllerSetAcpiPresent(TRUE);
    strcpy(Ctrls[0]->ControllerPath, "I2C0");
    NCand = 4;
    Cands[0].Addr = 0x2C;
    Cands[0].FromAml = Cands[0].FromAcpi = 1;
    Cands[0].Regs[0] = 1;
    Cands[0].NRegs = 1;
    strcpy(Cands[0].CtrlPath, "I2C0");
    strcpy(Cands[0].Path, "TPD0");
    Cands[1] = Cands[0];
    Cands[2] = Cands[0];
    strcpy(Cands[2].CtrlPath, "I2C1");
    Cands[3] = Cands[0];
    Cands[3].Addr = 0x2D;
    I2cControllerInit();
    chk(I2cControllerBus.Inventory(&count, &candidates, &fallback) == I2C_OK &&
        count == 1 && candidates == 4 && !fallback, "WDM inventory prohibits blind address scans");
    chk(I2cControllerChild(0, 0, &address) && address == 0x2C &&
        !I2cControllerChild(0, 1, &address) && !I2cControllerChild(0, 2, &address) &&
        I2cControllerChild(0, 3, &address) && address == 0x2D,
        "only unique and routed firmware targets become PDOs");
    NCand = 3;
    chk(I2cControllerBus.Open(0, I2C_FALLBACK, 0x2C, &target, &info) == I2C_NO_TARGET,
        "the WDM bus refuses fallback even when requested by a client");
    before = g_mmio;
    g_hidi_mode = 0;
    I2cHidConnect(&monitored, 0, 0, &context);
    I2cHidConnect(&monitored, 0, 0, &context);
    chk(NHid == 0 && I2cHidCount == 0 && g_mmio == before,
        "I2cHid 0 starts no client and never touches the bus");
    chk(g_mode_logs == 1, "disabled HID logs once at level 1");
    if (NHid != 0) I2cHidDisconnect(&context, TRUE);
    g_hidi_mode = 1;
    I2cControllerDeviceOff(0, TRUE);
    before = g_mmio;
    chk(I2cHidConnect(&monitored, 0, 0, &context) == I2C_NOT_READY &&
        g_mmio == before && NHid == 0, "HID late connect is deferred before touching sleeping hardware");
    I2cControllerDeviceOn(0);
    Cands[0].HasInt = Cands[0].HasRst = TRUE;
    g_gpio_refused = TRUE;
    g_hidi_mode = 2;
    chk(I2cHidConnect(&monitored, 0, 0, &context) == I2C_OK && NHid == 1 &&
        g_hid_desc_reads == 1 && !g_second_desc_reads && MouseContext == &context,
        "I2cHid 2 starts the routed WDM target and binds its own output");
    if (NHid != 1) return 1;
    before = g_mmio;
    I2cHidService();
    chk(!Hids[0]->Target->IntReady && !Hids[0]->Target->RstReady &&
        g_mmio > before && !g_gpio_calls,
        "refused GPIO still lets the HID poll for input without driving reset");
    I2cHidCapabilities(&context, &keyboard, &mouse);
    chk(!keyboard && mouse, "HID collection reporting follows the actual descriptor");
    Hids[0]->TouchOn = 1;
    I2cHidCapabilities(&context, &keyboard, &mouse);
    chk(keyboard && mouse, "a translating touch screen also advertises a keyboard child");
    Hids[0]->TouchOn = 0;
    chk(I2cControllerBus.Evaluate(Hids[0]->Target, I2C_INI, NULL) == I2C_NO_TARGET &&
        g_ini_calls == 0 && InitRequests == 0 && g_ctrl_power_calls == 0,
        "WDM leaves controller power and _INI to the system");
    UsbMemCpy(descriptor, g_desc, sizeof(descriptor));
    descriptor[4] = descriptor[5] = 0;
    chk(!DescOk(descriptor), "HID refuses an empty report descriptor");
    descriptor[5] = 32;
    chk(DescOk(descriptor), "HID accepts a report descriptor of exactly 8192 bytes");
    descriptor[4] = 1;
    chk(!DescOk(descriptor), "HID refuses a report descriptor longer than 8192 bytes");
    before = g_hid_report;
    report[0] = sizeof(report) + 1;
    Report(Hids[0], report, sizeof(report));
    chk(g_hid_report == before && Hids[0]->Errors == 1,
        "oversize input report is rejected before dispatch");

    sleeps = g_sleep_commands;
    I2cHidDeviceSleep(&context);
    chk(g_device_power_offs == 1 && g_sleep_commands == sleeps + 1 &&
        g_sleep_at_ps3 == g_sleep_commands && I2cHidCount == 0 && BusReferences == 1,
        "HID sends SET_POWER sleep before _PS3 and retains its bus reference");
    before = g_mmio;
    I2cHidService();
    chk(g_mmio == before, "suspended HID service never accesses the bus");
    I2cControllerDeviceOff(0, TRUE);
    chk(g_ctrl_power_offs == 0 && Ctrls[0]->Regs == (UCHAR *)g_dw,
        "controller D3 leaves AML to the system and retains the assigned mapping");
    I2cHidDeviceWake(&context);
    chk(Hids[0]->ResumePending && I2cHidCount == 0, "HID wake retries until its controller is ready");
    I2cControllerDeviceOn(0);
    I2cHidService();
    chk(!Hids[0]->ResumePending && I2cHidCount == 1 && g_ctrl_power_calls == 0,
        "ready controller lets the worker restore HID input without controller AML");
    sleeps = g_sleep_commands;
    Cands[0].FromAml = FALSE;
    I2cHidDeviceSleep(&context);
    chk(g_sleep_commands == sleeps + 1 && g_device_power_offs == 1,
        "raw ACPI HID sends SET_POWER sleep without private _PS3");
    g_dw_dead = TRUE;
    I2cHidDeviceWake(&context);
    chk(Hids[0]->Suspended && !Hids[0]->ResumePending && I2cHidCount == 0,
        "failed HID wake returns the target to suspended");
    g_dw_dead = FALSE;
    Cands[0].FromAml = TRUE;
    I2cHidDeviceWake(&context);
    chk(I2cHidCount == 1 && !Hids[0]->Suspended, "a later wake can restart a failed HID");

    I2cControllerSetAcpiPresent(FALSE);
    before = g_ctrl_power_calls;
    chk(I2cControllerBus.Open(0, 0, 0x2C, &target, &info) == I2C_OK &&
        g_ctrl_power_calls == before + 1 && !g_ini_calls,
        "WDM without acpi.sys runs companion _PS0 at target open");
    if (target != NULL) I2cControllerBus.Close(target);
    before = g_ctrl_power_calls;
    I2cControllerDeviceOff(0, TRUE);
    chk(g_ctrl_power_offs == 1, "WDM without acpi.sys runs companion _PS3 on D3");
    g_ctrl_off = TRUE;
    g_power_step = 0;
    I2cControllerDeviceOn(0);
    chk(g_ctrl_power_calls == before + 1 && !g_ctrl_off && Ctrls[0]->Ready &&
        !g_unpowered_mmio, "WDM without acpi.sys runs companion _PS0 before D0 MMIO");

    I2cControllerDeviceOff(0, FALSE);
    before = g_mmio;
    I2cControllerDeviceOn(0);
    chk(Ctrls[0]->Regs == NULL && !Ctrls[0]->Ready && g_mmio == before,
        "stop clears the mapped pointer so a late D0 cannot re-enable transfers");
    chk(I2cControllerBus.Read(Hids[0]->Target, FALSE, &data, 1) == I2C_NOT_READY &&
        g_mmio == before, "surprise removal revokes access for existing targets");
    I2cHidDisconnect(&context, FALSE);
    chk(BusReferences == 0 && NHid == 0 && g_mmio == before, "HID removal releases the target without hardware access");
    I2cControllerShutdown();
    printf("ti2cstart: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
