/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The folder of an installation on 95, 98 and Me (record 0050): which one it
   is, whether another can be chosen, and the registry's word for it. Setup
   shows the name the user wrote and works with its 8.3 form. */
#include "s9xeng.h"
#include "setupargs.h"

#define FOLDER_VALUE "Folder"
#define SHORT_VALUE "Short"

int s9x_dir_set(struct s9x_eng *e, const char *dir)
{
    return s9x_copy(e->instdir, sizeof(e->instdir), dir) &&
           s9x_join(e->pkgdir, sizeof(e->pkgdir), e->instdir, "PKG") &&
           s9x_join(e->savedir, sizeof(e->savedir), e->instdir, "SAVE") &&
           s9x_join(e->recpath, sizeof(e->recpath), e->instdir, S9X_RECORD) &&
           s9x_join(e->lockpath, sizeof(e->lockpath), e->instdir, S9X_LOCK) &&
           (e->sys->at_folder ? (e->sys->at_folder(e->sys->ctx, e->instdir), 1) : 1);
}

/* Any generation of the record; whole: with something in it, as one that a
   power cut emptied says nothing of the other files. */
static int has_record_of(struct s9x_eng *e, const char *dir, int whole)
{
    static const char *const names[] = { S9X_RECORD, "RDCH9X.NEW", "RDCH9X.OLD" };
    char path[S9X_PATH];
    unsigned long size;
    unsigned i;
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++)
        if (s9x_join(path, sizeof(path), dir, names[i]) &&
            e->sys->file_size(e->sys->ctx, path, &size) == S9X_OK && (size || !whole))
            return 1;
    return 0;
}

static int has_record(struct s9x_eng *e, const char *dir)
{
    return has_record_of(e, dir, 0);
}

static int default_dir(const struct s9x_eng *e, char *out, unsigned size)
{
    return s9x_join(out, size, e->env->sysdrive, "RDCHID");
}

static int look(struct s9x_eng *e, const char *dir, unsigned long *longest)
{
    *longest = 255;
    return e->sys->look_folder ? e->sys->look_folder(e->sys->ctx, dir, longest) : S9X_LOOK_NONE;
}

/* The 8.3 form of a folder that is there; its own name where it is not. */
static int work_name(struct s9x_eng *e, const char *dir, char *out, unsigned size)
{
    int rc = e->sys->short_path ? e->sys->short_path(e->sys->ctx, dir, out, size) : S9X_ABSENT;
    return rc == S9X_OK || (rc == S9X_ABSENT && s9x_copy(out, size, dir));
}

/* The folder this run works in. 0: the registry cannot be read. */
int s9x_find_folder(struct s9x_eng *e)
{
    char was[S9X_PATH], def[S9X_PATH], now[S9X_PATH], shown[S9X_FOLDER_SIZE], own[S9X_FOLDER_SIZE];
    unsigned long longest;
    int rc;

    e->folder_bound = 0;
    e->folder_state = FOLDER_TAKEN;
    if (!default_dir(e, def, sizeof(def))) return 0;
    rc = s9x_reg_string(e->sys, S9X_FOLDER_KEY, FOLDER_VALUE, was, sizeof(was));
    if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
    if (rc != S9X_OK || !setup_folder_text(was, shown)) shown[0] = 0;
    /* A registry put back from a backup may know another folder, or none: the
       one Setup was started from, with its record, is it. */
    if (!s9x_ieq(e->env->kitdir, def) && has_record(e, e->env->kitdir) &&
        setup_folder_text(e->env->kitdir, own)) {
        if (!work_name(e, own, now, sizeof(now))) return 0;
        if (!shown[0] || !work_name(e, shown, was, sizeof(was)) || !s9x_ieq(was, now))
            s9x_copy(shown, sizeof(shown), own);
        else {
            rc = s9x_reg_string(e->sys, S9X_FOLDER_KEY, SHORT_VALUE, was, sizeof(was));
            if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
            if (rc == S9X_OK && !s9x_ieq(was, now)) {
                s9x_copy(e->folder_was, sizeof(e->folder_was), was);
                e->folder_state = FOLDER_RENAMED;
            }
        }
        s9x_copy(e->folder, sizeof(e->folder), shown);
        e->folder_bound = 1;
        return s9x_dir_set(e, now);
    }
    if (shown[0]) {
        switch (look(e, shown, &longest)) {
        case S9X_LOOK_HELD:
        case S9X_LOOK_EMPTIED:
            if (!work_name(e, shown, now, sizeof(now))) return 0;
            s9x_copy(e->folder, sizeof(e->folder), shown);
            e->folder_bound = 1;
            rc = s9x_reg_string(e->sys, S9X_FOLDER_KEY, SHORT_VALUE, was, sizeof(was));
            if (rc != S9X_OK && rc != S9X_ABSENT) return 0;
            /* The record names its files by the other form. */
            if (rc == S9X_OK && !s9x_ieq(was, now)) {
                s9x_copy(e->folder_was, sizeof(e->folder_was), was);
                e->folder_state = FOLDER_RENAMED;
            }
            return s9x_dir_set(e, now);
        case S9X_LOOK_NONE:
        case S9X_LOOK_EMPTY:
            break;
        default:
            /* Not there, or not to be read: the originals are in it. */
            s9x_copy(e->folder, sizeof(e->folder), shown);
            e->folder_bound = 1;
            e->folder_state = FOLDER_GONE;
            return s9x_dir_set(e, shown);
        }
    }

    if (has_record(e, def)) {
        s9x_copy(e->folder, sizeof(e->folder), def);
        e->folder_bound = 1;
        return s9x_dir_set(e, def);
    }
    /* A first installation: the choice, what an earlier try had, the default. */
    if (!e->folder_pick[0])
        s9x_copy(e->folder_pick, sizeof(e->folder_pick),
                 e->opt->folder[0] && setup_folder_text(e->opt->folder, own) ? own : shown[0] ? shown : def);
    s9x_copy(e->folder, sizeof(e->folder), e->folder_pick);
    /* The user names a folder with Setup's record that the registry does not
       know, as after a backup of it was put back: that installation is meant.
       On the page another one can still be named. */
    if (!work_name(e, e->folder, now, sizeof(now))) return 0;
    if (!s9x_ieq(e->folder, def) && has_record_of(e, now, 1) && s9x_folder_refusal(e) == FOLDER_TAKEN)
        e->folder_bound = e->opt->folder[0] && setup_folder_text(e->opt->folder, own) && s9x_ieq(own, e->folder) ? 1 : 2;
    return s9x_dir_set(e, now);
}

/* Whether Setup can install in the folder. */
enum setup_folder_code s9x_folder_refusal(struct s9x_eng *e)
{
    char def[S9X_PATH], now[S9X_PATH], own[S9X_FOLDER_SIZE];
    unsigned long longest;

    if (e->folder_state != FOLDER_TAKEN) return e->folder_state;
    if (e->folder_bound == 1) {
        if (!e->opt->folder[0] || !setup_folder_text(e->opt->folder, own) || s9x_ieq(own, e->folder))
            return FOLDER_TAKEN;
        return work_name(e, own, now, sizeof(now)) && s9x_ieq(now, e->instdir) ? FOLDER_TAKEN : FOLDER_MOVE;
    }
    if (default_dir(e, def, sizeof(def)) && s9x_ieq(e->folder, def)) return FOLDER_TAKEN;
    if (setup_folder_holds(e->env->windir, e->folder) || setup_folder_holds(e->env->sysdir, e->folder))
        return FOLDER_WINDOWS;
    switch (look(e, e->folder, &longest)) {
    case S9X_LOOK_NONE:
    case S9X_LOOK_EMPTY:
    case S9X_LOOK_EMPTIED:
        break;
    case S9X_LOOK_HELD:
        if (work_name(e, e->folder, now, sizeof(now)) && has_record_of(e, now, 1)) break;
        return FOLDER_HELD;
    case S9X_LOOK_NO_DISK:
        return FOLDER_NO_DISK;
    default:
        return FOLDER_UNREAD;
    }
    if (setup_folder_fits(e->folder, longest, 1)) return FOLDER_TAKEN;
    return longest <= 12 ? FOLDER_SHORT : FOLDER_NAME;
}

/* The folder of the page: taken, or why not; then the one before stays.
   Nothing is written. */
enum setup_folder_code s9x_folder_choose(struct s9x_eng *e, const char *text)
{
    char own[S9X_FOLDER_SIZE], now[S9X_PATH], before[S9X_FOLDER_SIZE], dir[S9X_PATH];
    enum setup_folder_code code = setup_folder_name(text, own);

    if (code != FOLDER_TAKEN) return code;
    if (e->folder_bound == 1)
        return s9x_ieq(own, e->folder) || (work_name(e, own, now, sizeof(now)) && s9x_ieq(now, e->instdir))
                   ? FOLDER_TAKEN : FOLDER_MOVE;
    s9x_copy(before, sizeof(before), e->folder);
    s9x_copy(dir, sizeof(dir), e->instdir);
    s9x_copy(e->folder, sizeof(e->folder), own);
    code = s9x_folder_refusal(e);
    if (code == FOLDER_TAKEN && (!work_name(e, own, now, sizeof(now)) || !s9x_dir_set(e, now)))
        code = FOLDER_UNREAD;
    if (code == FOLDER_TAKEN) {
        s9x_copy(e->folder_pick, sizeof(e->folder_pick), own);
        return code;
    }
    s9x_copy(e->folder, sizeof(e->folder), before);
    s9x_dir_set(e, dir);
    return code;
}

int s9x_folder_default(const struct s9x_eng *e, char *out, unsigned size)
{
    return default_dir(e, out, size);
}

/* The sentence, and the folder it is about. */
void s9x_folder_say(const struct s9x_eng *e, enum setup_folder_code code, char *out, unsigned size)
{
    const char *dir = code == FOLDER_RENAMED ? e->folder_was :
                      code == FOLDER_MOVE || code == FOLDER_GONE || !e->opt->folder[0] ? e->folder : e->opt->folder;
    s9x_copy(out, size, setup_folder_sentence(code));
    s9x_copy(out + s9x_len(out), (unsigned)(size - s9x_len(out)), "\r\nFolder: ");
    s9x_copy(out + s9x_len(out), (unsigned)(size - s9x_len(out)), dir);
}

const char *s9x_folder_shown(const struct s9x_eng *e, int *fixed)
{
    *fixed = e->folder_bound == 1;
    return e->folder;
}

/* The folder is made: from here on its 8.3 form is the path. */
int s9x_folder_made(struct s9x_eng *e)
{
    char now[S9X_PATH];
    return !s9x_folder_other(e) || (work_name(e, e->instdir, now, sizeof(now)) && s9x_dir_set(e, now));
}

/* 1 where the plan has to name the folder. */
int s9x_folder_other(const struct s9x_eng *e)
{
    char def[S9X_PATH];
    return default_dir(e, def, sizeof(def)) && !s9x_ieq(e->folder, def);
}

/* Under the lock, before the first file: where the installation is. */
int s9x_folder_note(struct s9x_eng *e)
{
    int rc;
    if (!s9x_folder_other(e)) {
        rc = e->sys->reg_delete_tree(e->sys->ctx, S9X_FOLDER_KEY);
        return rc == S9X_OK || rc == S9X_ABSENT;
    }
    return s9x_reg_set_string(e->sys, S9X_FOLDER_KEY, SHORT_VALUE, e->instdir) == S9X_OK &&
           s9x_reg_set_string(e->sys, S9X_FOLDER_KEY, FOLDER_VALUE, e->folder) == S9X_OK;
}

/* The last write of a removal. */
int s9x_folder_forget(struct s9x_eng *e)
{
    char name[S9X_PATH];
    unsigned char data[4];
    unsigned long type = 0, size = sizeof(data);
    int rc = e->sys->reg_delete_tree(e->sys->ctx, S9X_FOLDER_KEY);

    if (rc == S9X_ABSENT) return 1;
    if (rc != S9X_OK) return 0;
    if (e->sys->reg_subkey(e->sys->ctx, S9X_HKLM, "Software\\RDC", 0, name, sizeof(name)) == S9X_ABSENT &&
        e->sys->reg_value_at(e->sys->ctx, S9X_HKLM, "Software\\RDC", 0, name, sizeof(name), &type, data,
                             &size) == S9X_ABSENT)
        rc = e->sys->reg_delete_tree(e->sys->ctx, "Software\\RDC");
    return rc == S9X_OK || rc == S9X_ABSENT;
}
