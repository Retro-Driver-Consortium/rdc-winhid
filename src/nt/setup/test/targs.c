/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>
#include "setupargs.h"

static unsigned checks, failures;

#define CHECK(value) do { \
    ++checks; \
    if (!(value)) { \
        ++failures; \
        printf("FAIL line %u\n", (unsigned)__LINE__); \
    } \
} while (0)

static int parse(const char *line, struct setup_args *args)
{
    return setup_parse_args(line, SETUP_NT34, 1, args);
}

/* Record 0050, section 4. */
static void folders(void)
{
    static const char *const taken[][2] = {
        { "D:\\RDC", "D:\\RDC" }, { "d:\\Tools\\", "D:\\Tools" }, { "C:\\Program Files\\RDC WinHID", "C:\\Program Files\\RDC WinHID" },
        { "C:\\A.B\\C~1", "C:\\A.B\\C~1" }, { "C:\\com", "C:\\com" }, { "C:\\com0", "C:\\com0" }, { "C:\\com10", "C:\\com10" },
        { "C:\\console", "C:\\console" }, { "C:\\x.con", "C:\\x.con" }, { "C:\\.x", "C:\\.x" }
    };
    static const char *const refused[] = {
        "", "D", "D:", "D:\\", "D:\\\\", "D:RDC", "\\\\server\\share\\RDC", "\\\\?\\C:\\RDC", "RDC", "1:\\RDC", "D:/RDC",
        "D:\\RDC\\\\", "D:\\a\\\\b", "D:\\.", "D:\\..", "D:\\a\\..\\b", "D:\\a.", "D:\\a \\b", "D:\\a ", "D:\\ a",
        "D:\\a*", "D:\\a?", "D:\\a\"b", "D:\\a:b", "D:\\a<b", "D:\\a>b", "D:\\a|b", "D:\\a/b", "D:\\a,b", "D:\\a;b",
        "D:\\a=b", "D:\\a[b", "D:\\a]b", "D:\\a+b", "D:\\%a%", "D:\\a\tb", "D:\\a\x7f", "D:\\\xe4",
        "D:\\CON", "D:\\a\\nul.txt", "D:\\Prn\\b", "D:\\aux", "D:\\COM1", "D:\\lpt9.x", "D:\\clock$", "D:\\con .x"
    };
    struct setup_args a;
    char out[SETUP_FOLDER], text[200];
    unsigned i;

    for (i = 0; i < sizeof(taken) / sizeof(taken[0]); ++i)
        CHECK(setup_folder_text(taken[i][0], out) && !strcmp(out, taken[i][1]));
    for (i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i)
        if (setup_folder_text(refused[i], out) || out[0]) {
            printf("taken: %s\n", refused[i]);
            CHECK(0);
        }
    /* 80 characters, with or without the final backslash, and no more. */
    memset(text, 'x', sizeof(text));
    memcpy(text, "D:\\", 3);
    text[80] = 0;
    CHECK(setup_folder_text(text, out) && strlen(out) == 80);
    text[80] = '\\';
    text[81] = 0;
    CHECK(setup_folder_text(text, out) && strlen(out) == 80);
    text[80] = 'x';
    CHECK(!setup_folder_text(text, out));
    text[81] = 'x';
    text[199] = 0;
    CHECK(!setup_folder_text(text, out));

    CHECK(setup_folder_fits("D:\\EIGHTCHR.EXT\\A", 12, 0) && setup_folder_fits("D:\\EIGHTCHR", 12, 0));
    CHECK(!setup_folder_fits("D:\\NINECHARS", 12, 0) && !setup_folder_fits("D:\\A\\NINECHARS", 12, 0));
    CHECK(!setup_folder_fits("D:\\NINECHARS\\A", 12, 0) && !setup_folder_fits("D:\\NINECHARS.A", 12, 0));
    CHECK(!setup_folder_fits("D:\\A.LONG", 12, 0) && !setup_folder_fits("D:\\A.B.C", 12, 0) && !setup_folder_fits("D:\\.ABC", 12, 0));
    CHECK(setup_folder_fits("D:\\A.LONG.NAME", 255, 0) && !setup_folder_fits("D:\\A B", 255, 0) && setup_folder_fits("D:\\A B", 255, 1));
    CHECK(setup_folder_fits("D:\\123456789012345", 15, 0) && !setup_folder_fits("D:\\1234567890123456", 15, 0));

    CHECK(setup_folder_holds("C:\\WINNT", "c:\\winnt") && setup_folder_holds("C:\\WINNT", "C:\\winnt\\x"));
    CHECK(!setup_folder_holds("C:\\WINNT", "C:\\WINNT2") && !setup_folder_holds("C:\\WINNT", "C:\\WIN") &&
          !setup_folder_holds("C:\\WINNT", "D:\\WINNT"));

    CHECK(parse("setup /DIR=\"D:\\My Tools\\RDC\" /yes", &a) && !strcmp(a.folder, "D:\\My Tools\\RDC"));
    CHECK(parse("setup \"/dir=d:\\My Tools\" /list", &a) && !strcmp(a.folder, "D:\\My Tools"));
    CHECK(setup_parse_args("setup /Dir=D:\\RDC /upgrade", SETUP_NT_X86, 0, &a) && !strcmp(a.folder, "D:\\RDC"));
    CHECK(parse("setup /yes", &a) && !a.folder[0]);
    CHECK(!parse("setup /dir=", &a) && !parse("setup /dir=RDC", &a) && !parse("setup /dir=D:\\A /dir=D:\\B", &a));
    CHECK(!parse("setup /dir=D:\\A /uninstall", &a) && !parse("setup /recover /dir=D:\\A", &a) &&
          !parse("setup /shellitems /dir=D:\\A", &a));
    CHECK(!setup_parse_args("setup /restore /dir=D:\\A", SETUP_NT_X86, 0, &a));
    CHECK(!setup_parse_provider_args("setup /dir=D:\\A", SETUP_NT34, 1, 0, &a));
}

int main(void)
{
    static const char *const invalid[] = {
        "", "\"\" /yes", "setup /unknown", "setup /vxdonly", "setup /DOS",
        "setup /nodos", "setup /upgrade /uninstall", "setup /usb /nousb",
        "setup /uninstall /usb", "setup /uninstall /nousb", "setup /purge",
        "setup /upgrade /purge", "setup /log", "setup /log /yes",
        "setup /log \"\"", "setup /log \"x", "setup /yes /YES",
        "setup /log a /log b", "setup \"/list extra\"",
        "setup /yes /unattended", "setup /unattended /yes"
    };
    unsigned i;
    struct setup_args a;
    char long_path[300];

    for (i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i)
        CHECK(!parse(invalid[i], &a));
    CHECK(setup_parse_args("setup /SHELLITEMS", SETUP_NT34, 0, &a) &&
          a.shellitems && a.nopause && !a.console);
    CHECK(!a.detached && parse("setup /shellitems /nopause", &a) && a.shellitems && a.detached);
    CHECK(parse("setup /shellitems /nopause /unattended", &a) && a.retry && a.detached);
    CHECK(parse("setup /shellitems", &a) && !a.retry);
    CHECK(!parse("setup /shellitems /uninstall", &a));
    CHECK(!parse("setup /shellitems /SHELLITEMS", &a));
    CHECK(!setup_parse_args("setup /shellitems", SETUP_NT_X86, 0, &a));
    CHECK(setup_parse_args("setup /restore", SETUP_NT_X86, 0, &a) && a.restore &&
          a.request.mode == SETUP_INTERACTIVE && a.request.operation == SETUP_INSTALL);
    CHECK(setup_parse_args("setup /restore", SETUP_NT_X64, 0, &a) && a.restore);
    CHECK(!setup_parse_args("setup /restore", SETUP_NT34, 0, &a));
    CHECK(!setup_parse_args("setup /restore /unattended", SETUP_NT_X86, 0, &a));
    CHECK(!setup_parse_args("setup /restore /uninstall", SETUP_NT_X86, 0, &a));
    CHECK(!setup_parse_provider_args("setup /shellitems", SETUP_NT34, 0, 0, &a));
    CHECK(!parse("setup /unknown /unattended", &a) && a.console && a.nopause);
    CHECK(!setup_parse_args("setup /nopause", SETUP_NT34, 0, &a) && !a.console);
    CHECK(!setup_parse_args("setup /yes", SETUP_NT34, 0, &a));
    CHECK(!setup_parse_args("setup /log file", SETUP_NT34, 0, &a));
    CHECK(setup_parse_args("setup /list /yes /log file", SETUP_NT34, 0, &a));
    CHECK(!a.console && !a.request.log_requested && a.request.mode == SETUP_PREVIEW);

    CHECK(parse("\"C:\\Package Folder\\SETUP.EXE\"\t/UpGrAdE /USB /YeS /LoG \"C:\\Logs\\setup log.txt\"", &a));
    CHECK(a.request.operation == SETUP_UPGRADE && a.request.mode == SETUP_UNATTENDED);
    CHECK(a.console && a.nopause && a.request.yes_requested && a.request.log_requested);
    CHECK(a.usb == 1 && !strcmp(a.log_path, "C:\\Logs\\setup log.txt"));
    CHECK(!setup_select(&a, 0, 0));
    CHECK(setup_select(&a, CMP_SMB, 1));
    CHECK(a.request.selected == (CMP_SMB | CMP_HOSTED) && a.request.previous == CMP_SMB);

    CHECK(parse("setup /uninstall /purge /unattended /list /log file", &a));
    CHECK(a.request.operation == SETUP_UNINSTALL && a.request.mode == SETUP_PREVIEW);
    CHECK(a.request.purge && a.console && a.nopause);
    CHECK(!a.request.yes_requested && !a.request.log_requested && !a.log_path[0]);
    CHECK(setup_select(&a, CMP_HIDI, 1));
    CHECK(a.request.selected == 0 && a.request.previous == CMP_HIDI);

    CHECK(parse("setup /upgrade /nousb /purge /nopause", &a));
    CHECK(a.console && a.nopause && a.request.mode == SETUP_INTERACTIVE);
    CHECK(!setup_select(&a, CMP_SMB, 1));
    CHECK(setup_select(&a, CMP_SMB | CMP_HOSTED, 1) && a.request.selected == CMP_SMB);

    CHECK(parse("setup", &a));
    CHECK(a.console && !a.nopause);
    CHECK(setup_parse_args("setup", SETUP_NT34, 0, &a));
    CHECK(!a.console && !a.nopause && a.request.mode == SETUP_INTERACTIVE);
    CHECK(setup_select(&a, 0, 0) && a.request.selected == (CMP_PS2 | CMP_SMB | CMP_HIDI));
    setup_offer(&a, 0, CMP_SMB | CMP_HIDI, 0);
    CHECK(a.request.selected == CMP_PS2);
    CHECK(setup_select(&a, CMP_PS2, 1));
    setup_offer(&a, 1, CMP_HIDI, CMP_SMB);
    CHECK(a.request.selected == (CMP_PS2 | CMP_SMB) && a.request.previous == CMP_PS2);
    CHECK(setup_select(&a, CMP_HIDI | CMP_HOSTED, 1));
    setup_offer(&a, 1, CMP_HIDI, 0);
    CHECK(a.request.selected == (CMP_HIDI | CMP_HOSTED));

    /* The Devices page starts with the installed parts and the named ones. */
    CHECK(setup_parse_args("setup", SETUP_NT34, 0, &a) && setup_select(&a, 0, 0));
    setup_offer(&a, 0, 0, CMP_PAD);
    setup_window_ticks(&a, 0);
    CHECK(a.request.selected == 0);
    CHECK(setup_select(&a, CMP_PS2, 1));
    setup_offer(&a, 1, 0, CMP_SMB | CMP_PAD);
    setup_window_ticks(&a, 1);
    CHECK(a.request.selected == CMP_PS2);
    CHECK(setup_parse_args("setup /serial=COM1", SETUP_NT34, 0, &a) && setup_select(&a, 0, 0));
    setup_window_ticks(&a, 0);
    CHECK(a.request.selected == CMP_SERIAL);

    /* Record 0019 section 4: the I2C drivers come only when asked for. */
    CHECK(parse("setup /I2C /unattended", &a) && a.i2c == 1 && setup_select(&a, 0, 0));
    setup_offer(&a, 0, CMP_SMB | CMP_HIDI, 0);
    CHECK(a.request.selected == (CMP_PS2 | CMP_HIDI));
    CHECK(setup_select(&a, CMP_PS2, 1) && a.request.selected == (CMP_PS2 | CMP_HIDI));
    CHECK(parse("setup /noi2c /purge", &a) && a.i2c == -1 && setup_select(&a, CMP_PS2 | CMP_HIDI, 1) &&
          a.request.selected == CMP_PS2);
    CHECK(!parse("setup /i2c /noi2c", &a) && !parse("setup /i2c /uninstall", &a) &&
          !parse("setup /recover /i2c", &a) && !setup_parse_args("setup /i2c", SETUP_NT_X86, 1, &a) &&
          !setup_parse_provider_args("setup /i2c", SETUP_NT34, 1, 0, &a));

    /* Game pads come with /gamepad or when one is found, unless left out. */
    CHECK(parse("setup /GamePad", &a) && a.pad == 1 && setup_select(&a, 0, 0) &&
          (a.request.selected & CMP_PAD));
    CHECK(parse("setup /nogamepad /purge", &a) && a.pad == -1 &&
          setup_select(&a, CMP_PS2 | CMP_PAD, 1) && a.request.selected == CMP_PS2);
    setup_offer(&a, 1, 0, CMP_PAD | CMP_HOSTED);
    CHECK(a.request.selected == (CMP_PS2 | CMP_HOSTED));
    CHECK(parse("setup", &a) && setup_select(&a, 0, 0));
    setup_offer(&a, 0, CMP_SMB | CMP_HIDI, CMP_PAD);
    CHECK(a.request.selected == (CMP_PS2 | CMP_PAD));
    CHECK(parse("setup /touchpad", &a) && a.touchpad == 1 && setup_select(&a, 0, 0) &&
          (a.request.selected & CMP_TOUCHPAD) && !(a.request.selected & CMP_PAD));
    CHECK(parse("setup /notouchpad /purge", &a) && a.touchpad == -1 &&
          setup_select(&a, CMP_PS2 | CMP_TOUCHPAD, 1) && a.request.selected == CMP_PS2);
    CHECK(!parse("setup /touchpad /notouchpad", &a) && !parse("setup /touchpad /uninstall", &a));
    CHECK(!parse("setup /gamepad /nogamepad", &a) && !parse("setup /gamepad /uninstall", &a) &&
          !setup_parse_args("setup /gamepad", SETUP_NT_X86, 1, &a));

    CHECK(parse("setup /log \"C:\\folder\\\\\" /nopause", &a));
    CHECK(a.console && a.nopause && a.request.mode == SETUP_INTERACTIVE);
    CHECK(!strcmp(a.log_path, "C:\\folder\\"));
    CHECK(parse("setup /log \"file\\\"name\"", &a));
    CHECK(!strcmp(a.log_path, "file\"name"));
    strcpy(long_path, "setup /log ");
    memset(long_path + 11, 'a', 259);
    long_path[270] = 0;
    CHECK(parse(long_path, &a));
    long_path[270] = 'a';
    long_path[271] = 0;
    CHECK(!parse(long_path, &a));

    CHECK(setup_exit_code(EXIT_DONE) == 0 && setup_exit_code(EXIT_REFUSED) == 1);
    CHECK(setup_exit_code(EXIT_FAILED) == 2 && setup_exit_code(EXIT_RESTART) == 3);
    CHECK(setup_exit_code(EXIT_PENDING) == 4 && setup_exit_code(EXIT_OWNER) == 5);
    /* Record 0011 section 7.6.9: an explicit serial touch port. */
    CHECK(parse("setup /Serial=com2,9600,elo", &a) && a.serial == 1 &&
          !strcmp(a.request.serial, "COM2 9600 elo"));
    CHECK(setup_select(&a, CMP_SMB, 1) && a.request.selected == (CMP_SMB | CMP_SERIAL));
    CHECK(parse("setup /serial=COM1", &a) && !strcmp(a.request.serial, "COM1"));
    CHECK(parse("setup /upgrade /noserial /purge", &a) && a.serial == -1 && !a.request.serial[0]);
    CHECK(setup_select(&a, CMP_SMB | CMP_SERIAL, 1) && a.request.selected == CMP_SMB);
    CHECK(!parse("setup /serial=", &a) && !parse("setup /serial=LPT1", &a));
    CHECK(!parse("setup /serial=COM1,,auto", &a) && !parse("setup /serial=COM1,1,2,3", &a));
    /* Words the driver would idle on: an unknown controller, a zero or
     * oversized baud, a baud after the controller, text after the number. */
    CHECK(parse("setup /serial=COM1,PenMount", &a) && !strcmp(a.request.serial, "COM1 PenMount"));
    CHECK(parse("setup /serial=COM10,38400,penmount6000", &a) &&
          !strcmp(a.request.serial, "COM10 38400 pm6000"));
    CHECK(parse("setup /serial=COM1,9600,penmount6000", &a) &&
          !strcmp(a.request.serial, "COM1 9600 penmount6000"));
    CHECK(parse("setup /serial=com100,999999999,PenMount3000", &a) &&
          !strcmp(a.request.serial, "COM100 999999999 pm3000"));
    CHECK(parse("setup /serial=COM1,19200", &a) && parse("setup /serial=COM10,1200,auto", &a));
    CHECK(!parse("setup /serial=COM1,foo", &a) && !parse("setup /serial=COM1,9600,foo", &a));
    CHECK(!parse("setup /serial=COM1,0", &a) && !parse("setup /serial=COM1,00,elo", &a));
    CHECK(!parse("setup /serial=COM1,elo,9600", &a) && !parse("setup /serial=COM1,9600,1200", &a));
    CHECK(!parse("setup /serial=COM1,elo,elo", &a) && !parse("setup /serial=COM1,9600000000", &a));
    CHECK(!parse("setup /serial=COM1x", &a) && !parse("setup /serial=COM1,el", &a));
    CHECK(!parse("setup /serial=COM1 /noserial", &a) && !parse("setup /uninstall /serial=COM1", &a));
    CHECK(!parse("setup /resume /serial=COM1", &a) && !parse("setup /serial=COM1;x", &a));
    CHECK(!setup_parse_provider_args("setup /serial=COM1", SETUP_NT34, 1, 0, &a));
    CHECK(parse("setup /recover", &a) && a.recover);
    CHECK(!parse("setup /recover /list", &a));
    CHECK(!parse("setup /recover /yes", &a));
    folders();
    printf("%u argument checks, %u failures\n", checks, failures);
    return failures != 0;
}
