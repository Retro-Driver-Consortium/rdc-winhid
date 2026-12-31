/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The 9x SETUP.EXE command line (record 0033 section 3.1, record 0011
   section 3.1): every switch, repeats, conflicts, /log's path, case. */
#include <stdio.h>
#include <string.h>
#include "../s9xargs.h"

static unsigned passed, failed;

#define CHECK(expr, label) do { \
    if (expr) passed++; \
    else { failed++; fprintf(stderr, "FAIL: %s\n", label); } \
} while (0)

static struct s9x_options opt;
static char log_buf[S9X_PATH];
static char bad[256];

static int parse(const char *tail)
{
    memset(&opt, 0x5a, sizeof opt);
    return s9x_parse_args(tail, &opt, log_buf, sizeof log_buf, bad,
                          sizeof bad);
}

static int no_kinds(void)
{
    return !opt.sw.seen_add && !opt.sw.seen_drop && !opt.sw.add &&
           !opt.sw.drop && !opt.sw.add_all && !opt.sw.drop_all;
}

/* Accepted, and nothing but the named member set. */
static int only(const char *tail, const int *member)
{
    if (parse(tail) != 0) {
        return 0;
    }
    return (opt.list == (member == &opt.list)) &&
           (opt.yes == (member == &opt.yes)) &&
           (opt.uninstall == (member == &opt.uninstall)) &&
           (opt.upgrade == (member == &opt.upgrade)) &&
           (opt.vxdonly == (member == &opt.vxdonly)) &&
           (opt.purge == (member == &opt.purge)) &&
           (opt.verify == (member == &opt.verify)) &&
           (opt.nopause == (member == &opt.nopause)) &&
           no_kinds() && opt.log_path == 0;
}

static int refused(const char *tail, const char *says)
{
    return parse(tail) == 1 && strstr(bad, says) != 0;
}

static void serial_switches(void)
{
    CHECK(parse("/serial=com2") == 0 && opt.serial == 1 && opt.noserial == 0 &&
          !strcmp(opt.serial_choice, "COM2"), "/serial=COMn");
    CHECK(parse("/SERIAL=COM3,19200,penmount") == 0 &&
          !strcmp(opt.serial_choice, "COM3 19200 penmount"), "/serial= with baud and controller");
    CHECK(parse("/serial=COM12,penmount6000") == 0 &&
          !strcmp(opt.serial_choice, "COM12 penmount6000"), "a long PenMount name is written out");
    CHECK(parse("/serial=COM2,999999999,penmount3000") == 0 &&
          !strcmp(opt.serial_choice, "COM2 999999999 penmount3000"), "the longest choice");
    CHECK(parse("/noserial") == 0 && opt.noserial == 1 && opt.serial == 0, "/noserial");
    CHECK(refused("/serial=", "is not known"), "/serial= with nothing");
    CHECK(refused("/serial=COM1234", "is not known"), "a port number of four digits");
    CHECK(refused("/serial=LPT1", "is not known"), "/serial= of no COM port");
    CHECK(refused("/serial=COM2,nosuch", "is not known"), "/serial= of an unknown controller");
    CHECK(refused("/serial=COM2,elo,9600", "is not known"), "a baud rate comes before the controller");
    CHECK(refused("/serial=COM1 /serial=COM2", "/serial= is given twice"), "/serial= twice");
    CHECK(refused("/serial=COM1 /noserial", "/serial= and /noserial"), "both");
    CHECK(refused("/noserial /uninstall", "/uninstall and /noserial"), "/noserial with /uninstall");
    CHECK(refused("/serial=COM1 /uninstall", "/uninstall and /serial="), "/serial= with /uninstall");
    CHECK(refused("/serial=COM1 /verify", "/verify and /serial="), "/serial= with /verify");
    CHECK(refused("/serial=COM1 /vxdonly", "/vxdonly and /serial="), "/serial= with /vxdonly");
    CHECK(refused("/serial=COM1 /DROP:TOUCH", "/serial= and /DROP:"), "/serial= with touch dropped");
    CHECK(parse("/noserial /DROP:TOUCH") == 0, "/noserial with touch dropped");
    CHECK(parse("/upgrade /serial=COM2 /yes") == 0, "/serial= with /upgrade");
}

static void each_switch(void)
{
    CHECK(parse("") == 0 && opt.list == 0 && opt.yes == 0 &&
          no_kinds() && opt.log_path == 0 &&
          bad[0] == '\0', "no switch: everything off, no kind named");
    CHECK(only("/list", &opt.list), "/list");
    CHECK(only("/yes", &opt.yes), "/yes");
    CHECK(only("/unattended", &opt.yes), "/unattended is /yes");
    CHECK(only("/uninstall", &opt.uninstall), "/uninstall");
    CHECK(only("/upgrade", &opt.upgrade), "/upgrade");
    CHECK(only("/vxdonly", &opt.vxdonly), "/vxdonly");
    CHECK(parse("/Untried-Touch /yes") == 0 && opt.untried_touch == 1, "/untried-touch");
    CHECK(parse("/Panels /APPLE") == 0 && opt.untried_touch == 1 && opt.untried_apple == 1, "/panels, /apple");
    CHECK(refused("/panels /untried-touch", "/panels"), "/panels under both its names is a repeat");
    CHECK(parse("/DIR=d:\\RDC\\ /yes") == 0 && !strcmp(opt.folder, "D:\\RDC"), "/DIR=");
    CHECK(parse("/dir=\"C:\\Program Files\\RDC\"") == 0 && !strcmp(opt.folder, "C:\\Program Files\\RDC"), "/DIR= with a blank");
    CHECK(parse("\"/dir=C:\\My Tools\"") == 0 && !strcmp(opt.folder, "C:\\My Tools"), "/DIR= quoted as a whole");
    CHECK(parse("/yes") == 0 && !opt.folder[0], "no /DIR=, no folder");
    CHECK(refused("/dir=", "folder name"), "/DIR= with nothing");
    CHECK(refused("/dir=\\\\server\\x", "\\\\server\\x"), "/DIR= of a server, named");
    CHECK(refused("/dir=D:\\A /dir=D:\\B", "/DIR= is given twice"), "/DIR= twice");
    CHECK(refused("/dir=D:\\A /uninstall", "/uninstall and /DIR="), "/DIR= with /uninstall");
    CHECK(refused("/verify /dir=D:\\A", "/verify and /DIR="), "/DIR= with /verify");
    CHECK(parse("/yes") == 0 && opt.untried_touch == 0, "untried ids are off unless asked");
    CHECK(refused("/untried-touch /uninstall", "/uninstall and /panels"), "/untried-touch with /uninstall");
    CHECK(refused("/verify /untried-touch", "/verify and /panels"), "/untried-touch with /verify");
    CHECK(refused("/untried-touch /vxdonly", "/vxdonly and /panels"), "/untried-touch with /vxdonly");
    CHECK(only("/nopause", &opt.nopause), "/nopause");
    CHECK(only("/verify", &opt.verify), "/verify");
    CHECK(parse("/ADD:TOUCH,KEYBOARD") == 0 && opt.sw.seen_add &&
          opt.sw.add == (RK_BIT(RK_K_TOUCH) | RK_BIT(RK_K_KEYBOARD)) &&
          !opt.sw.seen_drop, "/ADD: with two kinds");
    CHECK(parse("/DROP:ALL /ADD:MOUSE") == 0 && opt.sw.drop_all &&
          opt.sw.add == RK_BIT(RK_K_MOUSE), "/DROP:ALL with a named kind");
    CHECK(parse("/uninstall /purge") == 0 && opt.uninstall == 1 &&
          opt.purge == 1, "/purge with /uninstall");
    CHECK(parse("/upgrade /DROP:TOUCH /purge") == 0 && opt.purge == 1 &&
          opt.sw.drop == RK_BIT(RK_K_TOUCH), "/purge with a kind left out");
    CHECK(parse("/log C:\\X.LOG") == 0 && opt.log_path == log_buf &&
          strcmp(log_buf, "C:\\X.LOG") == 0, "/log with a path");
    CHECK(parse("/yes /log \"C:\\My Logs\\setup.log\" /nopause") == 0 &&
          opt.log_path != 0 &&
          strcmp(opt.log_path, "C:\\My Logs\\setup.log") == 0 &&
          opt.yes == 1 && opt.nopause == 1, "/log with a quoted path");
    CHECK(parse("  /upgrade\t/add:mouse  /drop:touch  ") == 0 &&
          opt.upgrade == 1 && opt.sw.add == RK_BIT(RK_K_MOUSE) &&
          opt.sw.drop == RK_BIT(RK_K_TOUCH), "blanks and tabs between switches");
}

static void case_blind(void)
{
    CHECK(parse("/LIST /Uninstall") == 0 && opt.list == 1 &&
          opt.uninstall == 1, "upper and mixed case");
    CHECK(parse("/YeS /AdD:mOuSe /DROP:gamepad /NoPause /VxDOnly") == 0 &&
          opt.yes == 1 && opt.sw.add == RK_BIT(RK_K_MOUSE) &&
          opt.sw.drop == RK_BIT(RK_K_GAMEPAD) && opt.nopause == 1 &&
          opt.vxdonly == 1, "mixed case for every kind");
    CHECK(parse("/LOG c:\\a.log") == 0 && opt.log_path != 0,
          "/LOG in upper case");
    CHECK(parse("/UNATTENDED") == 0 && opt.yes == 1,
          "/UNATTENDED in upper case");
}

static void unknown(void)
{
    CHECK(refused("/lst", "/lst is not known"), "a misspelt switch");
    CHECK(refused("/list extra", "extra is not known"), "a bare word");
    CHECK(refused("-list", "-list is not known"), "a dash is not a slash");
    CHECK(refused("/", "/ is not known"), "a lone slash");
    CHECK(refused("/list/yes", "is not known"), "two switches run together");
    CHECK(refused("\"/list\"", "is not known"), "a quoted switch is a word");
    CHECK(refused("/usb", "Use /ADD: or /DROP: with device kinds instead of /usb") &&
          refused("/NoUsb", "Use /ADD:") && refused("/i2c", "Use /ADD:") &&
          refused("/noi2c", "Use /ADD:"), "the retired switches say what to use");
    CHECK(refused("/ADD:MOUSE,TRACKBALL", "Unknown device kind: TRACKBALL"),
          "an unknown kind is named");
    CHECK(refused("/DROP:", "The device kind list is empty: /DROP:") &&
          refused("/ADD:MOUSE,", "list is empty"), "an empty list");
    CHECK(refused("\"/ADD:MOUSE\"", "is not known"), "a quoted choice is a word");
    CHECK(refused("/machine", "/machine is not known"),
          "slice F's /list /machine is not part of this slice");
    CHECK(refused("/dos", "/dos is not known"), "/dos is not a 9x switch");
    CHECK(refused("/s", "is not known"), "a prefix is not a switch");
    CHECK(refused("/yes /bogus", "/bogus") && opt.yes == 1,
          "refused after an accepted one");
}

static void repeats(void)
{
    CHECK(refused("/list /list", "/list is given twice"), "/list twice");
    CHECK(refused("/ADD:MOUSE /add:touch", "given twice: /add:touch"),
          "/ADD: twice, any case");
    CHECK(refused("/DROP:MOUSE,MOUSE", "given twice"), "a kind twice");
    CHECK(refused("/purge /uninstall /purge", "/purge is given twice"),
          "/purge twice");
    CHECK(refused("/log a.log /log b.log", "/log is given twice"),
          "/log twice");
    CHECK(refused("/yes /yes", "/yes is given twice"), "/yes twice");
    CHECK(refused("/unattended /unattended", "/unattended is given twice"),
          "/unattended twice");
    CHECK(refused("/yes /unattended", "the same; give only one"),
          "/yes with its synonym");
    CHECK(refused("/unattended /YES", "the same; give only one"),
          "the synonym first");
    CHECK(refused("/verify /verify", "/verify is given twice"),
          "/verify twice");
    CHECK(refused("/nopause /nopause", "/nopause is given twice"),
          "/nopause twice");
}

static void conflicts(void)
{
    CHECK(refused("/uninstall /upgrade",
                  "/uninstall and /upgrade cannot be used together"),
          "removal and upgrade");
    CHECK(refused("/upgrade /uninstall",
                  "/uninstall and /upgrade cannot be used together"),
          "the sentence does not depend on the order");
    CHECK(refused("/ADD:MOUSE /DROP:MOUSE", "both in /ADD: and in /DROP:"),
          "a kind on both sides");
    CHECK(refused("/ADD:ALL /DROP:ALL", "both in /ADD: and in /DROP:"),
          "ALL on both sides");
    CHECK(parse("/vxdonly /ADD:MOUSE") == 0,
          "/vxdonly with a choice: a first run takes it");
    CHECK(refused("/uninstall /vxdonly", "/uninstall and /vxdonly"),
          "removal takes no plan choice");
    CHECK(refused("/uninstall /ADD:MOUSE", "/uninstall and /ADD:"),
          "removal with /ADD:");
    CHECK(refused("/DROP:MOUSE /uninstall", "/uninstall and /DROP:"),
          "removal with /DROP:");
    CHECK(refused("/verify /uninstall", "/verify and /uninstall"),
          "verify with removal");
    CHECK(refused("/verify /upgrade", "/verify and /upgrade"),
          "verify with upgrade");
    CHECK(refused("/verify /vxdonly", "/verify and /vxdonly"),
          "verify with /vxdonly");
    CHECK(refused("/verify /ADD:MOUSE", "/verify and /ADD:"),
          "verify with /ADD:");
    CHECK(refused("/verify /DROP:MOUSE", "/verify and /DROP:"),
          "verify with /DROP:");
    CHECK(refused("/verify /purge", "/verify and /purge"),
          "verify with /purge");
    CHECK(refused("/purge", "/purge needs"), "/purge with nothing removed");
    CHECK(refused("/upgrade /ADD:TOUCH /purge", "/purge needs"),
          "/purge on an upgrade that removes nothing");
    CHECK(parse("/verify /yes /nopause /log v.log") == 0 && opt.verify == 1 &&
          opt.yes == 1, "verify unattended with a log");
}

static void list_wins(void)
{
    CHECK(parse("/list /yes") == 0 && opt.list == 1 && opt.yes == 0,
          "/list wins over /yes");
    CHECK(parse("/unattended /list") == 0 && opt.list == 1 && opt.yes == 0,
          "/list wins over /unattended, in either order");
    CHECK(parse("/list /log C:\\X.LOG") == 0 && opt.list == 1 &&
          opt.log_path == 0, "/list writes no log");
    CHECK(refused("/list /log", "/log needs a path"),
          "/log is still checked under /list");
    CHECK(parse("/list /uninstall") == 0 && opt.list == 1 &&
          opt.uninstall == 1, "/list previews a removal");
    CHECK(parse("/list /upgrade /vxdonly /DROP:TOUCH /purge") == 0 &&
          opt.list == 1 && opt.vxdonly == 1 && opt.purge == 1,
          "/list previews a VxD-only upgrade");
    CHECK(parse("/verify /nopause") == 0 && opt.verify == 1 && opt.nopause == 1,
          "/verify with /nopause, the check of the first start");
    CHECK(parse("/list /verify") == 0 && opt.list == 1 && opt.verify == 1,
          "/list with /verify");
    CHECK(refused("/list /yes /yes", "/yes is given twice"),
          "a repeat under /list is still refused");
    CHECK(refused("/list /ADD:ALL /DROP:ALL", "both in /ADD:"),
          "a conflict under /list is still refused");
}

static void log_path(void)
{
    char big[400];
    char *p;
    struct s9x_options small;
    char tiny[8];

    CHECK(refused("/log", "/log needs a path"), "/log at the end");
    CHECK(refused("/log /yes", "/log needs a path"), "/log before a switch");
    CHECK(refused("/log \"\"", "/log needs a path"), "/log with an empty path");
    CHECK(parse("/log \"/odd\"") == 0 && strcmp(log_buf, "/odd") == 0,
          "a quoted path may start with a slash");
    memset(big, 'a', sizeof big);
    big[0] = '/'; big[1] = 'l'; big[2] = 'o'; big[3] = 'g'; big[4] = ' ';
    big[5 + S9X_PATH] = '\0';
    CHECK(refused(big, "longer than Setup accepts"), "a path too long");
    big[5 + S9X_PATH - 1] = '\0';
    CHECK(parse(big) == 0 && strlen(log_buf) == S9X_PATH - 1,
          "the longest path that fits");
    CHECK(s9x_parse_args("/log abcdefgh", &small, tiny, sizeof tiny, bad,
                         sizeof bad) == 1 &&
          strstr(bad, "longer") != 0, "the caller's smaller buffer is kept");
    p = big;
    memset(big, 'b', sizeof big);
    big[0] = '/';
    big[sizeof big - 1] = '\0';
    CHECK(refused(p, "longer than Setup accepts"), "a switch word too long");
}

static void tail(void)
{
    CHECK(strcmp(s9x_args_tail("SETUP.EXE /list"), "/list") == 0,
          "plain program name");
    CHECK(strcmp(s9x_args_tail("\"C:\\My Kit\\95\\SETUP.EXE\" /yes /nopause"),
                 "/yes /nopause") == 0, "quoted program name with a blank");
    CHECK(strcmp(s9x_args_tail("C:\\RDCHID\\SETUP.EXE"), "") == 0,
          "no switches");
    CHECK(strcmp(s9x_args_tail("  SETUP   /list"), "/list") == 0,
          "blanks before and after the name");
    CHECK(strcmp(s9x_args_tail("\"SETUP.EXE\"/list"), "/list") == 0,
          "a switch right after the closing quote");
    CHECK(strcmp(s9x_args_tail(0), "") == 0, "no command line");
}

int main(void)
{
    each_switch();
    serial_switches();
    case_blind();
    unknown();
    repeats();
    conflicts();
    list_wins();
    log_path();
    tail();
    printf("9x Setup switches: %u passed, %u failed\n", passed, failed);
    return failed != 0;
}
