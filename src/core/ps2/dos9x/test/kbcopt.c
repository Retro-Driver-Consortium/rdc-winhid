/* SPDX-License-Identifier: GPL-2.0-or-later */
/* kbc.c with kbc_no_capture set, on a small model of the 8042: no keyboard byte
   read, no 20h, no write of the command byte.  Run by run-kbcopt.sh. */
#include <stdio.h>
#include "usb.h"

static int key = -1;            /* a keyboard byte waiting in the output buffer */
static int reply = -1;          /* the device's byte waiting */
static int command, keys_read, fails;
static int busy;                /* the input buffer stays full */
static char writes[512];
static int nw;

u8 inb(u16 port)
{
    int v;
    if (port == 0x64) return (u8)((key >= 0 ? 0x01 : reply >= 0 ? 0x21 : 0) | (busy ? 0x02 : 0));
    if (key >= 0) { v = key; key = -1; keys_read++; return (u8)v; }
    v = reply; reply = -1;
    return (u8)v;
}

void outb(u16 port, u8 v)
{
    nw += sprintf(writes + nw, "%X:%02X ", port, v);
    if (port == 0x64) {
        command = v;
        if (v == 0x20) reply = -1;
        return;
    }
    if (command == 0xD4) reply = 0xFA;
    command = 0;
}

void plat_udelay(u32 us) { (void)us; }
u32 irq_save(void) { return 0; }
void irq_restore(u32 flags) { (void)flags; }
int (*kbc_aux_frame_pending)(void);
void dos_aux_drop_frame(void) {}
#define CHECK(c, m) do { if (!(c)) { printf("FAIL %s [%s]\n", m, writes); fails++; } } while (0)

#include "kbc.c"

static void clear(void) { nw = 0; writes[0] = 0; key = reply = -1; keys_read = busy = 0; }

int main(void)
{
    u8 ccb = 0;

    kbc_no_capture = 1;
    kbc_host_ccb = 0x47;
    clear();
    CHECK(kbc_begin(&ccb) == 0 && ccb == 0x47, "begin takes the host's command byte");
    CHECK(!strcmp(writes, "64:AD 64:A8 "), "begin: keyboard off and aux on, nothing else");
    CHECK(aux_cmd(0xF4) == 0, "a device command is answered");
    clear();
    kbc_end(ccb, 1);
    CHECK(!strcmp(writes, "64:AE "), "end: keyboard on, no command byte written");
    CHECK(!kbc_command_active() && !kbc_cleanup_owed(), "nothing owed");

    clear();
    key = 0x2A;
    CHECK(kbc_begin(&ccb) == KBC_FAILED, "a waiting key refuses the transaction");
    CHECK(key == 0x2A && !keys_read, "the key is left to its interrupt");
    CHECK(!strcmp(writes, "64:AD 64:AE "), "refused: keyboard off and on again");
    CHECK(!kbc_command_active() && !kbc_cleanup_owed(), "refused: nothing owed");

    clear();
    CHECK(kbc_begin(&ccb) == 0, "begin again");
    key = 0xAA;
    CHECK(aux_cmd(0xF4) != 0, "no answer can be read past a key");
    CHECK(key == 0xAA && !keys_read, "still not read");
    CHECK(kbc_read(0, 5) < 0 && !keys_read, "no keyboard byte on request either");
    kbc_end(ccb, 0);
    CHECK(!keys_read && !strstr(writes, "64:60") && !strstr(writes, "64:D2") && !strstr(writes, "64:20"),
          "no replay, no command byte read or written");

    clear();
    CHECK(kbc_write(0x60, 0x00) == 0 && !nw, "a command byte write makes no access");
    CHECK(kbc_write(0xD3, 0x5A) == 0 && nw, "another command with data is written");

    /* an AEh the controller does not take stays owed, and is made again */
    clear();
    CHECK(kbc_begin(&ccb) == 0, "begin before a stall");
    busy = 1;
    kbc_end(ccb, 0);
    CHECK(kbc_cleanup_owed() && !strstr(writes, "64:AE"), "the keyboard is still owed");
    busy = 0;
    CHECK(kbc_retry_rollback() == 0 && strstr(writes, "64:AE") && !kbc_cleanup_owed(), "owed AEh made");

    /* a controller that does not take ADh: refused at once */
    clear();
    busy = 1;
    CHECK(kbc_begin(&ccb) != 0 && !keys_read, "ADh not taken refuses");
    busy = 0;
    (void)kbc_retry_rollback();

    /* aux off at the start stays off after a restore */
    clear();
    kbc_host_ccb = 0x65;
    CHECK(kbc_begin(&ccb) == 0 && ccb == 0x65, "begin with aux off");
    clear();
    kbc_restore_ccb(ccb);
    CHECK(!strcmp(writes, "64:A7 64:AE "), "restore: aux off again, no command byte");

    /* an aux interrupt the command byte lacks is not reported as given */
    CHECK(kbc_begin(&ccb) == 0, "begin without the aux interrupt");
    CHECK(kbc_end_checked(ccb, 1) != 0, "enable refused");
    kbc_restore_ccb(ccb);
    CHECK(!kbc_command_active(), "closed");

    kbc_no_capture = 0;
    clear();
    (void)kbc_begin(&ccb);
    CHECK(strstr(writes, "64:20") != 0, "option off: the command byte is read");

    printf(fails ? "kbcopt: %d failed\n" : "kbcopt: PASS\n", fails);
    return fails != 0;
}
