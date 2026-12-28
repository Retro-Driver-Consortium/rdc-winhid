/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <string.h>

#define MAX_ROWS 64

struct setting {
    char registry[40];
    char core[40];
    int seen;
};

static int check(FILE *driver, FILE *tsv)
{
    struct setting rows[MAX_ROWS];
    char line[512], registry[40], core[40], type[16];
    unsigned count = 0, i;
    int in_table = 0;

    while (fgets(line, sizeof(line), tsv)) {
        if (line[0] == '#' || strncmp(line, "name\t", 5) == 0) continue;
        if (sscanf(line, "%39[^\t]\t%39[^\t]\t%15[^\t]", registry, core, type) != 3) return 0;
        if (!strcmp(type, "string") || !strcmp(registry, "TouchNative") ||
            !strcmp(registry, "TouchEnable")) continue;
        if (count == MAX_ROWS) return 0;
        strcpy(rows[count].registry, registry);
        strcpy(rows[count].core, core);
        rows[count++].seen = 0;
    }

    while (fgets(line, sizeof(line), driver)) {
        if (!in_table) {
            in_table = strstr(line, "g_Settings[] = {") != NULL;
            continue;
        }
        if (line[0] == '}') break;
        if (sscanf(line, " {\"%39[^\"]\", \"%39[^\"]\"},", registry, core) != 2) continue;
        for (i = 0; i < count && strcmp(registry, rows[i].registry); i++) {}
        if (i == count || rows[i].seen || strcmp(core, rows[i].core)) {
            fprintf(stderr, "Unexpected settings mapping for %s -> %s\n", registry, core);
            return 0;
        }
        rows[i].seen = 1;
    }
    if (!in_table || !count) return 0;
    for (i = 0; i < count; i++) {
        if (!rows[i].seen) {
            fprintf(stderr, "Missing settings mapping for %s\n", rows[i].registry);
            return 0;
        }
    }
    printf("RDCTOUCH settings map: %u entries match touch-settings.tsv\n", count);
    return 1;
}

int main(int argc, char **argv)
{
    FILE *driver, *tsv;
    int ok;
    if (argc != 3) return 1;
    driver = fopen(argv[1], "r");
    if (!driver) return 1;
    tsv = fopen(argv[2], "r");
    if (!tsv) {
        fclose(driver);
        return 1;
    }
    ok = check(driver, tsv);
    fclose(tsv);
    fclose(driver);
    return !ok;
}

