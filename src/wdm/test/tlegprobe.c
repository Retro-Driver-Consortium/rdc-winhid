/* SPDX-License-Identifier: GPL-2.0-or-later */
/* Stand in for the guest probe without opening a device or window. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One window is pending until the batch emits its gesture or finishes. */
static const char Pending[] = "probe.pending";

static int complete(const char *scenario, const char *gesture, const char *path, int seen)
{
    int held = !strcmp(path, "logs\\CTL1.TXT");
    FILE *output;
    if (!seen && strcmp(scenario, "mark")) {
        FILE *trace = fopen("serial.log", "a");
        if (!trace) return 99;
        fprintf(trace, "probe missed %s\n", gesture);
        if (fclose(trace)) return 99;
    }

    output = fopen(path, "a");
    if (!output) return 99;
    if (held) {
        if (strcmp(scenario, "held-no-result"))
            fprintf(output, "RESULT rdcprobe ctl %s held\n",
                    !seen || !strncmp(scenario, "held-", 5) ? "FAIL" : "PASS");
    } else if (!seen) {
        fputs("timed out\n", output);
    } else if (strcmp(scenario, "hold-no-done") || !strstr(path, "holdon")) {
        fputs("done\n", output);
    }
    return fclose(output) ? 99 : 0;
}

static int advance(const char *scenario, const char *gesture)
{
    char expected[64], path[MAX_PATH];
    FILE *pending = fopen(Pending, "r");
    int fields;
    if (!pending) return 0;
    fields = fscanf(pending, "%63s %259s", expected, path);
    if (fclose(pending) || fields != 2) return 99;
    if (gesture && strcmp(gesture, expected)) return 0;
    if (remove(Pending)) return 99;
    return complete(scenario, expected, path, gesture != NULL);
}

static int arm(const char *scenario, const char *gesture, const char *path)
{
    FILE *pending;
    if (advance(scenario, NULL)) return 99;
    pending = fopen(Pending, "w");
    if (!pending) return 99;
    fprintf(pending, "%s %s\n", gesture, path);
    return fclose(pending) ? 99 : 0;
}

static int mark_running(const char *marker)
{
    FILE *file = fopen(marker, "w");
    return file && !fclose(file);
}

static int next_read(const char *path)
{
    int count = 0;
    FILE *file = fopen(path, "r");
    if (file) {
        fscanf(file, "%d", &count);
        fclose(file);
    }
    file = fopen(path, "w");
    if (!file) return 0;
    fprintf(file, "%d\n", ++count);
    if (fclose(file)) return 0;
    return count;
}

static int tree(const char *scenario, FILE *output)
{
    int plugged = GetFileAttributesA("replugged") != (DWORD)-1;
    int reading = next_read(plugged ? "replug-count" : "removal-count");
    if (!reading) return 99;
    fprintf(output, "5 | status=0180400A | problem=0 | USB\\ROOT_HUB\\0 | USB Root Hub\n");
    if (!plugged && strcmp(scenario, "removal-stuck") &&
        (strcmp(scenario, "removal-slow") || reading > 2)) return 0;
    if (strcmp(scenario, "tree-no-usb"))
        fprintf(output, "6 | status=0180400A | problem=0 | USB\\VID_1209&PID_0005\\TW0001 | USB Touch Device (RDC)\n");
    if (strcmp(scenario, "tree-missing")) {
        int col;
        for (col = 1; col <= 4; col++) {
            int problem = (col == 2 && !strcmp(scenario, "tree-problem")) ||
                          (col == 3 && (!strcmp(scenario, "child-stuck-problem") ||
                                        (!strcmp(scenario, "child-late") && reading < 3)));
            if ((col == 2 && !strcmp(scenario, "child-missing")) ||
                (col == 3 && reading == 1 && !strcmp(scenario, "child-late"))) continue;
            fprintf(output, "7 | status=0180400A | problem=%d | HID\\VID_1209&PID_0005&COL%02d\\%d | HID device\n",
                    problem ? 10 : 0, col, col);
        }
    }
    return plugged && !strcmp(scenario, "tree-fails");
}

static int service(const char *scenario)
{
    int reading = next_read("service-count");
    if (!reading) return 99;
    if (!strcmp(scenario, "unloaded") ||
        (!strcmp(scenario, "late-unload") && reading > 1))
        puts("        STATE              : 1  STOPPED");
    else {
        puts("        STATE              : 4  RUNNING");
        if (reading == 6 && !strcmp(scenario, "late-unload-after-samples") &&
            !mark_running("six-running")) return 99;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *scenario = getenv("TLEG_SCENARIO");
    FILE *trace;
    int i;
    int launched;
    if (!scenario || argc < 2) return 99;
    if (!strcmp(argv[1], "advance"))
        return advance(scenario, argc == 3 ? argv[2] : NULL);
    launched = !strcmp(argv[1], "launch");
    if (launched) {
        argv++;
        argc--;
    }
    if (!strcmp(argv[1], "tree")) return tree(scenario, stdout);
    if (!strcmp(argv[1], "runwait")) {
        FILE *output;
        int rc;
        if (argc != 6 || strcmp(argv[5], "tree")) return 99;
        output = fopen(argv[3], "w");
        if (!output) return 99;
        if ((!strcmp(scenario, "replug-timeout") && strstr(argv[3], "TREE5.TXT")) ||
            (!strcmp(scenario, "removal-timeout") && strstr(argv[3], "TREE4.TXT"))) {
            puts("runwait timeout");
            rc = 124;
        } else {
            rc = tree(scenario, output);
        }
        return fclose(output) ? 99 : rc;
    }
    if (!strcmp(argv[1], "sc")) return service(scenario);

    trace = fopen("serial.log", "a");
    if (!trace) return 99;
    fputs("probe", trace);
    for (i = 1; i < argc; i++) fprintf(trace, " %s", argv[i]);
    if (fputc('\n', trace) == EOF || fclose(trace) != 0) return 99;
    if (!strcmp(argv[1], "level") && !strcmp(argv[2], "2"))
        return !strcmp(scenario, "level2");
    if (!strcmp(argv[1], "level") && !strcmp(argv[2], "1"))
        return !strcmp(scenario, "level1");
    if (!strcmp(argv[1], "ctlheld")) {
        const char *path = "logs\\CTL1.TXT";
        if (!strcmp(scenario, "held-not-ready")) {
            puts("RESULT rdcprobe ctl FAIL held");
            return 1;
        }
        puts("ready");
        if (fflush(stdout)) return 99;
        if (launched) return arm(scenario, "press-and-hold", path);
        /* A direct call cannot receive a gesture while the batch is blocked.
         * Write the result through stdout, which the batch already redirected. */
        trace = fopen("serial.log", "a");
        if (!trace) return 99;
        fputs("probe missed press-and-hold\n", trace);
        if (fclose(trace)) return 99;
        if (strcmp(scenario, "held-no-result")) puts("RESULT rdcprobe ctl FAIL held");
        return 1;
    }
    if (!strcmp(argv[1], "loadmark")) {
        int after = GetFileAttributesA("replugged") != (DWORD)-1;
        if (after && !strcmp(scenario, "loadmark-missing")) {
            puts("loadmark no device");
            return 1;
        }
        if (after && (!strcmp(scenario, "fresh-load") ||
                      (!strcmp(scenario, "late-unload-after-samples") &&
                       GetFileAttributesA("six-running") != (DWORD)-1))) {
            puts("loadmark 0");
        } else {
            printf("loadmark %d\n", after ? 3 : 2);
        }
        return 0;
    }
    if (!strcmp(argv[1], "ctlpresent"))
        return !strcmp(scenario, "closed-already-absent");
    if (!strcmp(argv[1], "ctlwaitgone"))
        return !strcmp(scenario, "unplug-ignored");
    if (!strcmp(argv[1], "ctl")) {
        if (!mark_running("replugged")) return 99;
        return !strcmp(scenario, "replug-ctl-fails");
    }
    if (!strcmp(argv[1], "diag"))
        return !strcmp(scenario, argc == 5 ? "mark" : "diag");
    if (!strcmp(argv[1], "test") || !strcmp(argv[1], "testhold")) {
        FILE *events;
        const char *gesture = "tap";
        int hold = !strcmp(argv[1], "testhold");
        int off = strstr(argv[2], "holdoff") != NULL;
        /* Leave any old log intact when the new window fails to start. */
        if ((!hold && (!strcmp(scenario, "not-ready") || !strcmp(scenario, "old-ready"))) ||
            (hold && off && !strcmp(scenario, "hold-no-start"))) return 0;
        if (hold) gesture = "press-and-hold";
        else if (strstr(argv[2], "events-pen")) gesture = "pen-hover-and-tap";
        else if (strstr(argv[2], "events-diag")) gesture = "pinch-out";
        events = fopen(argv[2], "w");
        if (!events) return 99;
        fputs("ready\n", events);
        if (fclose(events)) return 99;
        if (launched) return arm(scenario, gesture, argv[2]);
        return complete(scenario, gesture, argv[2], 0) ? 99 : 1;
    }
    if (!strcmp(argv[1], "checkhold")) {
        FILE *events = fopen(argv[2], "r");
        char line[64];
        int done = 0;
        if (!events) return 1;
        while (fgets(line, sizeof(line), events)) done = !strcmp(line, "done\n");
        fclose(events);
        return !done;
    }
    return 0;
}
