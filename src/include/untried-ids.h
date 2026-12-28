/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The ids tagged "untried" in touch-ids.txt, for the Setup programs: such a device is taken
 * only when the user asks, whatever its HID parts show. src/wdm/check_ids.py keeps the two
 * the same. */
#ifndef RDC_UNTRIED_IDS_H
#define RDC_UNTRIED_IDS_H

static const char *const rdc_untried_ids[] = {
    "USB\\VID_0403&PID_F9E9",
    "USB\\VID_04E7&PID_0020",
    "USB\\VID_056A&PID_0010",
    "USB\\VID_056A&PID_0011",
    "USB\\VID_056A&PID_0012",
    "USB\\VID_056A&PID_0013",
    "USB\\VID_056A&PID_0014",
    "USB\\VID_056A&PID_0015",
    "USB\\VID_056A&PID_0016",
    "USB\\VID_056A&PID_0017",
    "USB\\VID_056A&PID_0018",
    "USB\\VID_056A&PID_0019",
    "USB\\VID_056A&PID_0060",
    "USB\\VID_056A&PID_0061",
    "USB\\VID_056A&PID_0062",
    "USB\\VID_056A&PID_0063",
    "USB\\VID_056A&PID_0064",
    "USB\\VID_056A&PID_0065",
    "USB\\VID_056A&PID_0069",
    "USB\\VID_056A&PID_006A",
    "USB\\VID_056A&PID_006B",
    "USB\\VID_056A&PID_0090",
    "USB\\VID_056A&PID_0097",
    "USB\\VID_056A&PID_00D4",
    "USB\\VID_056A&PID_00D5",
    "USB\\VID_056A&PID_00EC",
    "USB\\VID_056A&PID_00EF",
    "USB\\VID_056A&PID_012C",
    "USB\\VID_056A&PID_0300",
    "USB\\VID_056A&PID_0301",
    "USB\\VID_056A&PID_037A",
    "USB\\VID_056A&PID_037B",
    "USB\\VID_056A&PID_6004",
    "USB\\VID_0596&PID_0001",
    "USB\\VID_0637&PID_0001",
    "USB\\VID_0664&PID_0306",
    "USB\\VID_0664&PID_0309",
    "USB\\VID_08F2&PID_007F",
    "USB\\VID_08F2&PID_00CE",
    "USB\\VID_08F2&PID_00F4",
    "USB\\VID_0AFA&PID_03E8",
    "USB\\VID_0DFC&PID_0001",
    "USB\\VID_0EEF&PID_0001",
    "USB\\VID_0EEF&PID_0002",
    "USB\\VID_0F92&PID_0001",
    "USB\\VID_134C&PID_0001",
    "USB\\VID_134C&PID_0002",
    "USB\\VID_134C&PID_0003",
    "USB\\VID_134C&PID_0004",
    "USB\\VID_1391&PID_1000",
    "USB\\VID_14C8&PID_0003",
    "USB\\VID_16E3&PID_F9E9",
    "USB\\VID_1AC7&PID_0001",
    "USB\\VID_255E&PID_0001",
    "USB\\VID_3823&PID_0001",
    "USB\\VID_3823&PID_0002",
    "USB\\VID_595A&PID_0001",
    "USB\\VID_6615&PID_0001",
    "USB\\VID_6615&PID_0012",
    "USB\\VID_7374&PID_0001",
};

/* Is instance, "USB\VID_xxxx&PID_yyyy\..." or its interface node, one of them? */
static int rdc_untried_id(const char *instance)
{
    unsigned i, k;
    for (i = 0; i < sizeof(rdc_untried_ids) / sizeof(rdc_untried_ids[0]); ++i) {
        const char *id = rdc_untried_ids[i];
        for (k = 0; id[k]; ++k) {
            char a = instance[k], b = id[k];
            if (a >= 'a' && a <= 'z') a = (char)(a - 'a' + 'A');
            if (a != b) break;
        }
        if (!id[k] && (instance[k] == '\\' || instance[k] == '&' || !instance[k]))
            return 1;
    }
    return 0;
}

#endif
