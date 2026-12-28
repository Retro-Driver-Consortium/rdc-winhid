/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../core/twcore.h"

#define MAX_SETTINGS 64
#define NAME_SIZE 40

static char names[MAX_SETTINGS][NAME_SIZE];
static int rows, checks, failures, line_number, header_seen;
static int core_seen[MAX_SETTINGS], excluded_seen[3];
static int serial_seen, serial_device_seen, enable_seen;
static const char *const excluded[] = {"TapTime", "PadSpeed", "DebugPort"};

#define CHECK(test) do { \
    checks++; \
    if (!(test)) { failures++; printf("FAIL settings line %d: %s\n", line_number, #test); } \
} while (0)

static int split(char *line, char **columns, int count)
{
    int i;

    for (i = 0; i < count; i++) {
        char *tab = strchr(line, '\t');

        columns[i] = line;
        if (i == count - 1)
            return *line && tab == NULL;
        if (tab == NULL || (tab == line && (count != 7 || i != 3)))
            return 0;
        *tab = '\0';
        line = tab + 1;
    }
    return 0;
}

static int number(const char *text, long *value)
{
    char *end;

    *value = strtol(text, &end, 10);
    return end != text && *end == '\0';
}

static int exclusion(const char *name)
{
    unsigned i;

    for (i = 0; i < sizeof(excluded) / sizeof(excluded[0]); i++) {
        if (!strcmp(name, excluded[i]))
            return (int)i;
    }
    return -1;
}

static void note(char *line)
{
    char *v[3];
    int index;

    if (strncmp(line, "# not carried", 13))
        return;
    if (!split(line, v, 3) || strcmp(v[0], "# not carried")) {
        CHECK(0);
        return;
    }
    index = exclusion(v[1]);
    CHECK(index >= 0);
    if (index >= 0)
        CHECK(++excluded_seen[index] == 1);
}

static long configured(struct tw_config *config, const char *name, long value)
{
    CHECK(tw_config_set(config, name, value));
    return tw_config_get(config, name);
}

static void bounds(const struct tw_config *defaults, const char *name, long min, long max)
{
    struct tw_config config = *defaults;
    long low, high;
    int angle;

    if (!strcmp(name, "HoldTime")) {
        CHECK(min == 200 && max == 5000);
        CHECK(configured(&config, name, 0) == min); /* The host handles off. */
        CHECK(configured(&config, name, min - 1) == min);
        CHECK(configured(&config, name, min) == min);
        CHECK(configured(&config, name, max) == max);
        CHECK(configured(&config, name, max + 1) == max);
    } else if (!strcmp(name, "Native")) {
        CHECK(min == 0 && max == 2);
        CHECK(configured(&config, name, 0) == 0);
        CHECK(configured(&config, name, 1) == 1);
        CHECK(configured(&config, name, 2) == 1);
    } else if (!strcmp(name, "Rotation")) {
        CHECK(min == 0 && max == 270);
        for (angle = 0; angle <= 270; angle += 90)
            CHECK(configured(&config, name, angle) == angle);
    } else {
        high = configured(&config, name, 65536L);
        low = configured(&config, name, -1);
        /* Boolean setters treat every nonzero input as true. */
        if (low == 1 && high == 1)
            low = configured(&config, name, 0);
        CHECK(min == low && max == high);
    }
}

static void row(char *line, const struct tw_config *defaults)
{
    char *v[7];
    long value, min, max;
    const char *suffix;
    int i;

    if (!split(line, v, 7) || rows == MAX_SETTINGS || strlen(v[0]) >= NAME_SIZE) {
        CHECK(0);
        return;
    }
    for (i = 0; i < rows; i++)
        CHECK(tw_stricmp(names[i], v[0]) != 0);
    strcpy(names[rows++], v[0]);

    if (!strcmp(v[0], "SerialTouch")) {
        CHECK(++serial_seen == 1);
        CHECK(!strcmp(v[1], "Serial") && !strcmp(v[2], "string") && !strcmp(v[3], "off"));
        CHECK(!strcmp(v[4], "-") && !strcmp(v[5], "-"));
        return;
    }
    if (!strcmp(v[0], "SerialDevice")) {
        CHECK(++serial_device_seen == 1);
        CHECK(!strcmp(v[1], "-") && !strcmp(v[2], "string") && !*v[3]);
        CHECK(!strcmp(v[4], "-") && !strcmp(v[5], "-"));
        return;
    }
    CHECK(!strcmp(v[2], "u32"));
    if (!strcmp(v[0], "TouchHoldTime")) {
        CHECK(!strcmp(v[4], "0 or 200"));
        min = 200;
    } else if (!number(v[4], &min)) {
        CHECK(0);
        return;
    }
    if (!number(v[3], &value) || !number(v[5], &max)) {
        CHECK(0);
        return;
    }
    CHECK(min <= value && value <= max);
    if (!strcmp(v[0], "TouchEnable")) {
        CHECK(++enable_seen == 1);
        CHECK(!strcmp(v[1], "-") && min == 0 && value == 1 && max == 1);
        return;
    }

    CHECK(exclusion(v[1]) < 0);
    for (i = 0; tw_config_names[i]; i++) {
        if (!strcmp(v[1], tw_config_names[i]))
            break;
    }
    CHECK(tw_config_names[i] != NULL);
    if (!tw_config_names[i])
        return;
    CHECK(++core_seen[i] == 1);
    CHECK(tw_config_get(defaults, v[1]) == value);
    bounds(defaults, v[1], min, max);
    suffix = !strcmp(v[1], "RightClickHold") ? "Hold" : v[1];
    CHECK(!strncmp(v[0], "Touch", 5) && !strcmp(v[0] + 5, suffix));
}

int main(int argc, char **argv)
{
    struct tw_config defaults;
    char line[512];
    FILE *f;
    int i;

    if (argc != 2 || (f = fopen(argv[1], "r")) == NULL) {
        fputs("Cannot open the touch settings table\n", stderr);
        return 1;
    }
    for (i = 0; tw_config_names[i]; i++) {
        if (i == MAX_SETTINGS) {
            fputs("Too many core settings for the host check\n", stderr);
            fclose(f);
            return 1;
        }
    }
    tw_config_default(&defaults);
    while (fgets(line, sizeof(line), f)) {
        size_t end = strcspn(line, "\r\n");

        line_number++;
        if (line[end] == '\0') {
            CHECK(0);
            break;
        }
        line[end] = '\0';
        if (line[0] == '#') {
            note(line);
        } else if (!header_seen) {
            CHECK(!strcmp(line, "name\ttouchwin_name\ttype\tdefault\tmin\tmax\tmeaning"));
            header_seen = 1;
        } else {
            row(line, &defaults);
        }
    }
    CHECK(!ferror(f));
    fclose(f);

    CHECK(header_seen && serial_seen == 1 && serial_device_seen == 1 && enable_seen == 1);
    for (i = 0; tw_config_names[i]; i++) {
        int x = exclusion(tw_config_names[i]);

        if (x < 0) {
            if (core_seen[i] != 1)
                printf("Missing or repeated mapping for %s\n", tw_config_names[i]);
            CHECK(core_seen[i] == 1);
        } else {
            CHECK(core_seen[i] == 0 && excluded_seen[x] == 1);
        }
    }
    for (i = 0; i < (int)(sizeof(excluded) / sizeof(excluded[0])); i++)
        CHECK(excluded_seen[i] == 1);
    printf("settings: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
