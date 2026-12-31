/* SPDX-License-Identifier: GPL-2.0-or-later */
/* A registry and a WIN.INI held in memory, for tui.c and tureal.c. */
static int failures, checks;

static void check(int ok, const char *what)
{
    ++checks;
    if (!ok) {
        ++failures;
        printf("FAIL: %s\n", what);
    }
}

/* ---- the registry ---- */
#define KEYS 64
#define VALUES 256
#define NONE 0xfeedfaceUL
static struct { unsigned root; char path[UI_PATH]; } keys[KEYS];
static struct value {
    unsigned key;
    char name[40];
    DWORD type, size;
    BYTE data[1100];
} values[VALUES];
static struct { char name[24], text[1024]; } ini[16];
static unsigned key_count, value_count, ini_count, writes;
static int denied, fail_at;
static const char *denied_path;
static const char *unreadable;          /* a value that gives a read fault */

static void clear(void)
{
    key_count = value_count = ini_count = writes = 0;
    denied = fail_at = 0;
    denied_path = unreadable = NULL;
}

static int key_find(unsigned root, const char *path)
{
    unsigned i;

    for (i = 0; i < key_count; ++i)
        if (keys[i].root == root && !lstrcmpiA(keys[i].path, path)) return (int)i;
    return -1;
}

static unsigned key_add(unsigned root, const char *path)
{
    int i = key_find(root, path);

    if (i >= 0) return (unsigned)i;
    keys[key_count].root = root;
    strcpy(keys[key_count].path, path);
    return key_count++;
}

static struct value *value_find(unsigned key, const char *name)
{
    unsigned i;

    for (i = 0; i < value_count; ++i)
        if (values[i].key == key && !lstrcmpiA(values[i].name, name)) return &values[i];
    return NULL;
}

static void put(unsigned root, const char *path, const char *name, DWORD type, const void *data,
                DWORD size)
{
    unsigned key = key_add(root, path);
    struct value *v = value_find(key, name);

    if (!v) v = &values[value_count++];
    v->key = key;
    strcpy(v->name, name);
    v->type = type;
    v->size = size;
    memcpy(v->data, data, size);
}

static void put_number(unsigned root, const char *path, const char *name, DWORD number)
{
    put(root, path, name, REG_DWORD, &number, 4);
}

static void put_text(unsigned root, const char *path, const char *name, const char *text)
{
    put(root, path, name, REG_SZ, text, (DWORD)strlen(text) + 1);
}

static struct value *named(unsigned root, const char *path, const char *name)
{
    int key = key_find(root, path);

    return key < 0 ? NULL : value_find((unsigned)key, name);
}

static DWORD stored(unsigned root, const char *path, const char *name)
{
    struct value *v = named(root, path, name);
    DWORD number;

    if (!v) return NONE;
    memcpy(&number, v->data, 4);
    return number;
}

static DWORD stored_type(unsigned root, const char *path, const char *name)
{
    struct value *v = named(root, path, name);

    return v ? v->type : 0;
}

static const char *stored_text(unsigned root, const char *path, const char *name)
{
    struct value *v = named(root, path, name);

    return v ? (const char *)v->data : "(none)";
}

static LONG fake_open(void *context, unsigned root, const char *path, REGSAM access, int create,
                      HKEY *key)
{
    int i = key_find(root, path);

    (void)context;
    if (i < 0 && !create) return ERROR_FILE_NOT_FOUND;
    if ((denied || (denied_path && !lstrcmpiA(denied_path, path))) && root != UR_USER &&
        access & (KEY_SET_VALUE | KEY_CREATE_SUB_KEY)) return ERROR_ACCESS_DENIED;
    if (i < 0) i = (int)key_add(root, path);
    *key = (HKEY)(i + 1);
    return ERROR_SUCCESS;
}

static void fake_close(void *context, HKEY key)
{
    (void)context;
    (void)key;
}

static LONG fake_query(void *context, HKEY key, const char *name, DWORD *type, BYTE *data,
                       DWORD *size)
{
    struct value *v = value_find((unsigned)key - 1, name);

    (void)context;
    if (unreadable && !lstrcmpiA(unreadable, name)) return ERROR_READ_FAULT;
    if (!v) return ERROR_FILE_NOT_FOUND;
    *type = v->type;
    if (*size < v->size) {
        *size = v->size;
        return ERROR_MORE_DATA;
    }
    *size = v->size;
    memcpy(data, v->data, v->size);
    return ERROR_SUCCESS;
}

static LONG fake_set(void *context, HKEY key, const char *name, DWORD type, const BYTE *data,
                     DWORD size)
{
    unsigned at = (unsigned)key - 1;

    (void)context;
    if (fail_at && !--fail_at) return ERROR_WRITE_FAULT;
    ++writes;
    put(keys[at].root, keys[at].path, name, type, data, size);
    return ERROR_SUCCESS;
}

static LONG fake_remove(void *context, HKEY key, const char *name)
{
    struct value *v = value_find((unsigned)key - 1, name);

    (void)context;
    if (!v) return ERROR_FILE_NOT_FOUND;
    if (fail_at && !--fail_at) return ERROR_WRITE_FAULT;
    ++writes;
    *v = values[--value_count];
    return ERROR_SUCCESS;
}

static void put_ini(const char *name, const char *text)
{
    unsigned i;

    for (i = 0; i < ini_count && lstrcmpiA(ini[i].name, name); ++i) {}
    if (i == ini_count) ++ini_count;
    strcpy(ini[i].name, name);
    strcpy(ini[i].text, text);
}

static const char *get_ini(const char *name)
{
    unsigned i;

    for (i = 0; i < ini_count; ++i)
        if (!lstrcmpiA(ini[i].name, name)) return ini[i].text;
    return NULL;
}

static void fake_ini_read(void *context, const char *name, const char *missing, char *out,
                          unsigned size)
{
    const char *text = get_ini(name);

    (void)context;
    lstrcpynA(out, text ? text : missing, (int)size);
}

static int fake_ini_write(void *context, const char *name, const char *text)
{
    (void)context;
    if (fail_at && !--fail_at) return 0;
    ++writes;
    put_ini(name, text);
    return 1;
}

static const struct ui_registry fake = {
    NULL, fake_open, fake_close, fake_query, fake_set, fake_remove, fake_ini_read, fake_ini_write
};
