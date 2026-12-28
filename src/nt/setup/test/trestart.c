/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "../restartlogic.h"
#include <string.h>

int main(void)
{
    struct setup_snapshot a = { STATE_PRESENT, SETUP_BACKUP, 2, { 1, 2 } };
    struct setup_snapshot b = a;

    if (strcmp(basename_of("C:\\Windows\\RDCHID/RDCHMON.EXE"), "RDCHMON.EXE") ||
        strcmp(basename_of("RDCHMON.EXE"), "RDCHMON.EXE") ||
        *basename_of("C:\\Windows\\"))
        return 1;
    if (!same_image(&a, &b))
        return 2;
    b.bytes[1] = 3;
    if (same_image(&a, &b))
        return 3;
    b = a;
    b.type = SETUP_COMMAND;
    if (same_image(&a, &b))
        return 4;
    b = a;
    b.presence = STATE_ABSENT;
    if (same_image(&a, &b))
        return 5;
    a.length = b.length = SETUP_DATA + 1;
    b.presence = STATE_PRESENT;
    return same_image(&a, &b) ? 6 : 0;
}
