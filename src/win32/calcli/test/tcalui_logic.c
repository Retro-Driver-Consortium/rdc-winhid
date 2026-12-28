/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <assert.h>
#include <stdio.h>
#include "calflow.h"
#include "calui_logic.h"

static void pixels(void)
{
    static const struct {
        unsigned dpi, width, height, left, right, top, bottom;
    } fixtures[] = {
        {96,  800, 600, 100,  699, 75, 524},
        {120, 1000, 750, 125, 874, 94, 655},
        {144, 1200, 900, 150, 1049, 112, 787}
    };
    unsigned i, x;
    for (i = 0; i < sizeof fixtures / sizeof fixtures[0]; ++i) {
        assert(fixtures[i].width == fixtures[i].dpi * 800 / 96);
        assert(fixtures[i].height == fixtures[i].dpi * 600 / 96);
        assert(cal_unit_to_pixel(8192, fixtures[i].width) == fixtures[i].left);
        assert(cal_unit_to_pixel(57343, fixtures[i].width) == fixtures[i].right);
        assert(cal_unit_to_pixel(8192, fixtures[i].height) == fixtures[i].top);
        assert(cal_unit_to_pixel(57343, fixtures[i].height) == fixtures[i].bottom);
        for (x = 0; x < fixtures[i].width; ++x)
            assert(cal_unit_to_pixel(cal_pixel_to_unit(x, fixtures[i].width),
                                     fixtures[i].width) == x);
    }
    assert(cal_pixel_to_unit(65534, 65536UL) == 65534U);
    assert(cal_unit_to_pixel(65535U, 65536UL) == 65535U);
}

struct modal_fixture {
    int outcome;
    unsigned step;
    int enabled;
};

static void modal_enable(void *ctx, int enabled)
{
    struct modal_fixture *fixture = ctx;

    assert(fixture->step == (enabled ? 2U : 0U));
    assert(fixture->enabled != enabled);
    fixture->enabled = enabled;
    ++fixture->step;
}

static int modal_start(void *ctx)
{
    struct modal_fixture *fixture = ctx;

    assert(fixture->step == 1);
    assert(!fixture->enabled);
    ++fixture->step;
    return fixture->outcome;
}

static void modal_pairing(void)
{
    static const int outcomes[] = { CAL_DONE, CAL_CANCEL, CAL_FAIL, CAL_MODAL_PENDING };
    unsigned i;

    for (i = 0; i < sizeof outcomes / sizeof outcomes[0]; ++i) {
        struct modal_fixture fixture = {0};
        int result;

        fixture.outcome = outcomes[i];
        fixture.enabled = 1;
        result = cal_run_modal(&fixture, modal_enable, modal_start);
        assert(result == fixture.outcome);
        if (result == CAL_MODAL_PENDING) {
            assert(fixture.step == 2);
            assert(!fixture.enabled);
            modal_enable(&fixture, 1);
        }
        assert(fixture.step == 3);
        assert(fixture.enabled);
    }
}

static void setup_arguments(void)
{
    struct cal_args a;
    static const char *const invalid[] = {
        "/CALIBRATE /SETUPQUERY",
        "/CALIBRATE /SETUPQUERY /SETUPRUN /TARGET \"C:\\Record\" /ROUTE NT",
        "/CALIBRATE /SETUPQUERY /TARGET \"C:\\Record\" /ROUTE NT /ATTEMPT 1",
        "/CALIBRATE /SETUPRUN /TARGET \"C:\\Record\" /ROUTE NT",
        "/CALIBRATE /SETUPRUN /TARGET \"C:\\Record\" /ROUTE NT /ATTEMPT 0",
        "/CALIBRATE /SETUPRUN /TARGET \"C:\\Record\" /ROUTE NT /ATTEMPT 4294967296",
        "/CALIBRATE /SETUPRUN /TARGET \"C:\\Record\" /ROUTE NT /ATTEMPT 01",
        "/CALIBRATE /SETUPQUERY /TARGET \"C:Record\" /ROUTE NT",
        "/CALIBRATE /SETUPQUERY /TARGET \"C:\\..\\Record\" /ROUTE NT",
        "/CALIBRATE /SETUPQUERY /TARGET \"C:\\Record\" /ROUTE NT /ROUTE NT",
        "/CALIBRATE /SETUPQUERY /TARGET \"C:\\Record\" /ROUTE NT /ELEVATED",
        "/CALIBRATE /SETUPQUERY /TARGET \"C:\\Record\" /ROUTE OTHER"
    };
    unsigned i;

    a = cal_parse("/CALIBRATE /SETUPQUERY /TARGET \"C:\\Windows Root\\RDCHID\\Record\" /ROUTE NT");
    assert(a.command == CAL_CMD_CAPTURE && a.handoff == CAL_SETUP_QUERY);
    assert(a.route == CAL_ROUTE_NT && !a.attempt);
    a = cal_parse("/CALIBRATE /SETUPRUN /ROUTE WIN9X /ATTEMPT 4294967295 /TARGET \"C:\\Record\"");
    assert(a.command == CAL_CMD_CAPTURE && a.handoff == CAL_SETUP_RUN);
    assert(a.route == CAL_ROUTE_WIN9X && a.attempt == 0xffffffffUL);
    for (i = 0; i < sizeof invalid / sizeof invalid[0]; ++i)
        assert(cal_parse(invalid[i]).command == CAL_CMD_INVALID_SETUP);
}

int main(void)
{
    struct cal_args a = cal_parse(" /cAlIbRaTe\t /setup /ELEVATED  ");
    struct rdch_cal_record r = {0};

    pixels();
    setup_arguments();
    modal_pairing();
    assert(a.command == CAL_CMD_CAPTURE && a.setup && a.elevated);
    assert(cal_parse("/report output.txt").command == CAL_CMD_NONE);
    assert(cal_parse("/calibratex").command == CAL_CMD_NONE);
    assert(cal_parse("/calibrate /setup /setup").command == CAL_CMD_USAGE);
    assert(cal_parse("/calibrate junk").command == CAL_CMD_USAGE);
    assert(cal_parse("/reset").command == CAL_CMD_RESET);
    assert(cal_parse("\"/RESET\"").command == CAL_CMD_RESET);
    assert(cal_parse("/repair /ELEVATED").command == CAL_CMD_REPAIR);
    assert(cal_parse("/reset /setup").command == CAL_CMD_USAGE);
    assert(cal_key_from_vk(13, 1) == CAL_KEY_ACCEPT);
    assert(cal_key_from_vk('A', 0) == CAL_KEY_ACCEPT);
    assert(cal_key_from_vk('A', 1) == CAL_KEY_NONE);
    assert(cal_key_from_vk('R', 0) == CAL_KEY_RETRY);
    assert(cal_key_from_vk(27, 1) == CAL_KEY_CANCEL);
    assert(!cal_display_differs(800, 600, 0, 800, 600, 0));
    assert(cal_display_differs(800, 600, 0, 640, 600, 0));
    assert(cal_display_differs(800, 600, 0, 800, 480, 0));
    assert(cal_display_differs(800, 600, 0, 800, 600, 180));
    r.mode = 2;
    r.rotation = 90;
    assert(!rdch_cal_rotation_mismatch(&r, 90));
    assert(rdch_cal_rotation_mismatch(&r, 270));
    assert(!rdch_cal_rotation_mismatch(&r, RDCH_CAL_UNBOUND));
    r.rotation = RDCH_CAL_UNBOUND;
    assert(!rdch_cal_rotation_mismatch(&r, 90));
    {
        /* The instruction line keeps clear of the pointer at the centre and
           of all four targets on every screen from 640x480 on. */
        unsigned height;
        for (height = 480; height <= 4320; ++height) {
            unsigned top = cal_prompt_top(height), end = top + CAL_PROMPT_HEIGHT;
            unsigned upper = cal_unit_to_pixel(8192U, height);
            unsigned lower = cal_unit_to_pixel(57343U, height);
            assert(top > height / 2 + CAL_POINTER_REACH);
            assert(top > upper + CAL_TARGET_ARM + 2);
            assert(end < lower - CAL_TARGET_ARM - 2);
        }
    }
    puts("calibration UI logic passed");
    return 0;
}
