/* PLATINST PRE writer. The caller supplies the installer file services. */
#ifndef PS2PRE_H
#define PS2PRE_H

/* The same bounded buffer validates the individual and combined exports. */
static char ps2_export_text[PS2_REG_MAX];

static int ps2_read_export(const char *path)
{
    FILE *file = fopen(path, "rb");
    size_t len;
    int valid;
    if (!file) return 0;
    len = fread(ps2_export_text, 1, sizeof(ps2_export_text) - 1, file);
    valid = feof(file) && !ferror(file) && len && ps2_export_text[len - 1] == '\n' &&
            !memchr(ps2_export_text, 0, len);
    fclose(file);
    ps2_export_text[len] = 0;
    return valid;
}

static int ps2_export_mouse(FILE *pre, const struct ps2_enum_mouse *mouse)
{
    char key[sizeof(PS2_CLASS_KEY) + sizeof(mouse->driver)];
    FILE *file;
    size_t len;
    long pos;
    int result;
    sprintf(key, "%s%s", PS2_CLASS_KEY, mouse->driver);
    file = fopen("PLATPC.$$$", "wb");
    if (!file || fclose(file) || !ps2_export("PLATPC.$$$", key)) return -1;
    file = fopen("PLATPC.$$$", "rb");
    if (!file) return -1;
    result = ps2_read_class_export(file, key, ps2_export_text, sizeof(ps2_export_text));
    fclose(file);
    if (!result) return -1;
    len = strlen(ps2_export_text);
    if (len + sizeof(PS2_ENUM_KEY) + strlen(mouse->id) +
        strlen(mouse->desc_line) + strlen(mouse->mfg_line) + 12 >= sizeof(ps2_export_text)) return -1;
    sprintf(ps2_export_text + len, "\r\n[%s%s]\r\n%s\r\n%s\r\n", PS2_ENUM_KEY, mouse->id,
            mouse->desc_line, mouse->mfg_line);
    result = ps2_pre_result(ps2_export_text, mouse);
    if (result != PS2_PRE_SAVE) return result;
    if (fputs(strchr(ps2_export_text, '\n') + 1, pre) == EOF) return -1;
    pos = ftell(pre);
    return pos >= 0 && pos < sizeof(ps2_export_text) - 1 ? PS2_PRE_SAVE : PS2_PRE_REFUSE;
}

static int ps2_make_pre(void)
{
    static struct ps2_enum_mouse mouse, exported_mice[PS2_BACKUP_NODES];
    FILE *enumeration = NULL, *pre = NULL;
    int result = -1, found, i, saved = 0, already = 0;
    enum ps2_pre_finish finish;
    if (exists("PLATPS.REG") || exists("PLATPS.BAK") || exists("PLATPS.PRE")) return 0;
    if (!ps2_reserve("PLATPE.$$$")) return -1;
    if (!ps2_reserve("PLATPC.$$$")) goto enum_temp;
    if (!ps2_reserve("PLATPP.$$$")) goto class_temp;
    if (!ps2_export("PLATPE.$$$", "HKEY_LOCAL_MACHINE\\Enum")) goto done;
    enumeration = fopen("PLATPE.$$$", "rb");
    pre = fopen("PLATPP.$$$", "wb");
    if (!enumeration || !pre || fputs("REGEDIT4\r\n", pre) == EOF) goto done;
    while ((found = ps2_enum_find(enumeration, &mouse)) > 0) {
        int exported = ps2_export_mouse(pre, &mouse);
        if (exported < 0) goto done;
        if (exported == PS2_PRE_ALREADY_PLAT) already++;
        else {
            if (saved == PS2_BACKUP_NODES) goto done;
            exported_mice[saved++] = mouse;
        }
    }
    finish = ps2_make_pre_finish(found, saved, already);
    if (finish == PS2_PRE_FAILED) goto done;
    result = fclose(pre);
    pre = NULL;
    if (!result && finish == PS2_PRE_PUBLISH) {
        result = -1;
        if (!ps2_read_export("PLATPP.$$$")) goto done;
        for (i = 0; i < saved; i++)
            if (ps2_pre_result(ps2_export_text, &exported_mice[i]) != PS2_PRE_SAVE) goto done;
        result = rename("PLATPP.$$$", "PLATPS.PRE");
    }
    if (!result && (finish == PS2_PRE_EXISTING || already))
        puts("  PS/2 mouse: a device already uses PLAT.VXD; its previous values cannot be exported.");
done:
    if (pre) fclose(pre);
    if (enumeration) fclose(enumeration);
    remove("PLATPP.$$$");
class_temp:
    remove("PLATPC.$$$");
enum_temp:
    remove("PLATPE.$$$");
    return result;
}

#endif
