/* Run the PLATINST writer with the registry exports from platnext-98se-hd-r7. */
#include <stdio.h>
#include <string.h>
#include <direct.h>
#include "winfix.h"

static const char *enum_fixture, *class_fixture;

static int exists(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    fclose(file);
    return 1;
}

static int ps2_reserve(const char *path)
{
    FILE *file;
    if (exists(path)) return 0;
    file = fopen(path, "wb");
    return file && !fclose(file);
}

/* Substitute the fixture bytes for REGEDIT /E, selected by its requested key. */
static int ps2_export(const char *path, const char *key)
{
    const char *fixture;
    FILE *in, *out;
    char buffer[1024];
    size_t len;
    int ok;
    if (!strcmp(key, "HKEY_LOCAL_MACHINE\\Enum")) fixture = enum_fixture;
    else if (!strcmp(key, PS2_CLASS_KEY "Mouse\\0000")) fixture = class_fixture;
    else {
        printf("Have Disk: unexpected export key %s\n", key);
        return 0;
    }
    in = fopen(fixture, "rb");
    if (!in) return 0;
    out = fopen(path, "wb");
    if (!out) {
        fclose(in);
        return 0;
    }
    while ((len = fread(buffer, 1, sizeof(buffer), in)) != 0)
        if (fwrite(buffer, 1, len, out) != len) break;
    ok = feof(in) && !ferror(in) && !ferror(out);
    if (ok && fixture == enum_fixture)
        printf("Have Disk: Enum fixture %ld bytes\n", ftell(in));
    fclose(in);
    return !fclose(out) && ok;
}

#include "ps2pre.h"

/* The runner starts this test in the build output directory and passes absolute
   fixture paths. Run setup in a fresh directory for its fixed DOS filenames. */
unsigned have_disk_make_pre(const char *enum_path, const char *class_path,
                            char *text, unsigned capacity)
{
    const char *dir = "have-disk-test";
    FILE *pre;
    unsigned len = 0;
    if (mkdir(dir)) {
        puts("Have Disk: could not create a fresh writer directory");
        return 0;
    }
    if (!chdir(dir)) {
        enum_fixture = enum_path;
        class_fixture = class_path;
        if (ps2_make_pre()) {
            puts("Have Disk: PLATINST writer failed");
        } else if ((pre = fopen("PLATPS.PRE", "rb")) != NULL) {
            len = fread(text, 1, capacity, pre);
            if (!feof(pre) || ferror(pre)) len = 0;
            fclose(pre);
            remove("PLATPS.PRE");
        } else {
            puts("Have Disk: PLATINST did not publish a PRE");
        }
        if (chdir("..")) return 0;
    }
    if (rmdir(dir)) return 0;
    return len;
}
