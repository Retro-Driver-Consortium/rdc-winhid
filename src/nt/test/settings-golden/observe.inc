/* SPDX-License-Identifier: GPL-2.0-or-later */
static const char *observe(const char *variant, const char *key, int slot)
{
    unsigned int i;
    Phase = "start";
    if (!strcmp(Name, "ConnectMultiplePorts")) {
        ClassParams(strcmp(Driver, "platsmb") != 0);
        if (!ClassWrite && Matched) strcpy(Observation, "1");
        Taken = Matched != 0;
        return "src/host/nt/ntinput.c:ClassParams";
    }
    if (!strcmp(Name, "Start")) {
        if (!strcmp(Driver, "platps2")) result(NtI8042prtActive());
        else {
            WCHAR peer[256];
            widen(peer, Path);
            result(NtServiceAbsentOrDisabled(peer));
            Phase = "first-service-with-host";
        }
        Taken = Matched != 0;
        return "src/host/nt/ntservice.c:ReadServiceStart";
    }
    if (!strncmp(key, "Enum\\", 5)) {
        WCHAR instance[256], id[128], service[64];
        ULONG count = 0;
        int ps2 = !strcmp(Driver, "platps2");
        EnumId = EnumIds[ps2 ? 0 : !strcmp(Driver, "platsmb") ? 1 : 2];
        widen(instance, Path);
        widen(id, EnumId);
        widen(service, Driver);
        WdmRoles[0].Id = id;
        WdmRoles[0].Kind = ps2 ? WDM_FILTER : WDM_BUS;
        PlatImage.ServiceName = service;
        if (NT_SUCCESS(MatchInstance(instance, &count))) result(count);
        Taken = Matched != 0;
        Phase = "runtime";
        if (!strcmp(Name, "UpperFilters")) return "src/host/nt/wdm/wdmids.c:CountFilter";
        if (!strcmp(Name, "Service")) return "src/host/nt/wdm/wdmids.c:CountService";
        return "src/host/nt/wdm/wdmids.c:MatchInstance";
    }
    for (i = 0; i < sizeof(decisions) / sizeof(decisions[0]); i++) {
        if (!strcmp(Driver, decisions[i].driver) && !strcmp(variant, decisions[i].variant) &&
            !strcmp(Name, decisions[i].name)) {
            Phase = decisions[i].phase;
            decisions[i].run();
            return decisions[i].site;
        }
    }
    return slot >= 0 ? "src/host/nt/ntos.c:ReadConfig" : "-";
}
