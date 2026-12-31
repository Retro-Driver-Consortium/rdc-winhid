/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <ddeml.h>

static const char *group_reply;
static const char *groups = "RDC WinHID\r\n";
static DWORD attributes = FILE_ATTRIBUTE_ARCHIVE;
static const char *reply;
static DWORD reply_size;
static const char *fixture_reply[3];
static DWORD fixture_size[3];
static const char *const *script;
static unsigned commands;
static unsigned script_size;
static int scripting, wrong_peer, init_fails, wrong_account;
static UINT dde_error;
static const char *after_execute;
static const char *after_groups;
static const char *const *after_each;
static int reject_execute;
static unsigned deletes;
static int deleted, link_model, stage_exists, published_exists, appear_on_publish;
static char published_path[MAX_PATH];
static const char *folder_entry;
static int link_denied, final_unread, reset_at_request;
static jmp_buf reset;
/* A readable link of another program at one staged name, and the moment a
 * new one comes there. */
static char foreign_link[MAX_PATH];
static int foreign_on_create, foreign_loaded, foreign_lost, stage_blank, save_fails;
static UINT drive_kind = DRIVE_FIXED;
static char saved_link[MAX_PATH], saved_target[MAX_PATH], saved_args[MAX_PATH], saved_dir[MAX_PATH];
static unsigned saves, loads;

static const char *stack_marker;
static int off_stack;

static char asked_name[64];

static HSZ WINAPI fake_string(DWORD instance, LPCSTR name, int page)
{
    (void)instance;
    (void)page;
    lstrcpynA(asked_name, name, sizeof(asked_name));
    return (HSZ)(!lstrcmpA(name, "Groups") ? 1 : 2);
}

static BOOL WINAPI fake_free_string(DWORD instance, HSZ name)
{
    (void)instance;
    (void)name;
    return TRUE;
}

/* Requests after the script's last command that get no answer in time. */
static unsigned silent_reads;
static DWORD fake_now;

/* A small Program Manager: two groups, one of them shown, items added to the
 * shown one. It can ignore a ShowGroup, lose an AddItem or open a dialog. */
#define MODEL_ROWS 12
static int model, model_adds, model_busy_after;
static int group_unstored, group_deleted;
static int startup_stored;             /* the Startup group can be read */
static const char *model_ignores, *model_loses;
static int model_busy_on_show;
/* A dialog after the readback that follows this many adds; it closes. */
static int model_busy_between;
/* A command refused, and a helper removal that gets no answer. */
static const char *model_refuses;
static int model_busy_at_end, model_lost_answer, model_busy_on_end;
static const char *const model_names[2] = { "RDC WinHID", "Startup" };
static char model_item[2][MODEL_ROWS][64], model_row[2][MODEL_ROWS][600];
static unsigned model_count[2], model_shown, model_executes;
static char model_reply[MODEL_ROWS * 600 + 128];
static int progman_busy, busy_waits;

/* The index-th quoted argument of a command. */
static void argument(const char *p, unsigned index, char *out)
{
    unsigned n = 0, seen = 0;
    for (; *p; ++p) {
        if (*p != '"')
            continue;
        for (++p, n = 0; *p && *p != '"'; ++p)
            out[n++] = *p;
        out[n] = 0;
        if (seen++ == index || !*p)
            return;
    }
    out[0] = 0;
}

static unsigned model_group(const char *name)
{
    return !lstrcmpiA(name, model_names[1]);
}

static void model_add(unsigned g, const char *name, const char *command, const char *directory)
{
    lstrcpyA(model_item[g][model_count[g]], name);
    wsprintfA(model_row[g][model_count[g]], "\"%s\",\"%s\",%s,,0,0,0,0,0\r\n",
              name, command, directory);
    ++model_count[g];
}

static int model_has(unsigned g, const char *name)
{
    unsigned i, found = 0;
    for (i = 0; i < model_count[g]; ++i)
        found += !lstrcmpiA(model_item[g][i], name);
    return found;
}

static void stored_word(unsigned char *p, unsigned value)
{
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static unsigned stored_text(unsigned char *out, unsigned at, const char *text)
{
    do {
        stored_word(out + at, (unsigned char)*text);
        at += 2;
    } while (*text++);
    return at;
}

static int stored_tags = 1;

static unsigned stored_tag(unsigned char *out, unsigned at, unsigned kind, int slot, const char *text)
{
    unsigned end;
    memset(out + at, 0, 12);
    stored_word(out + at, kind);
    stored_word(out + at + 4, (unsigned)slot);
    stored_word(out + at + 6, (unsigned)slot >> 16);
    if (!text)
        return at + 12;
    end = stored_text(out, at + 12, text);
    if (end & 3)
        stored_word(out + end, 0), end += 2;
    stored_word(out + at + 8, end - at);
    return end;
}

/* A group as NT 3.50 stores it: 16 slots from 0x38, the name at
 * 0x7c, then each item with the offsets of its name and command. */
static unsigned stored_group(const char *name, unsigned char *out)
{
    unsigned i, at, item, g = model_group(name);
    char command[600];
    memset(out, 0, 0x7c);
    memcpy(out, "PMUC", 4);
    stored_word(out + 0x24, 0x7c);
    stored_word(out + 0x30, 16);
    at = stored_text(out, 0x7c, name);
    for (i = 0; i < model_count[g] && i < 16; ++i) {
        item = (at + 3) & ~3U;
        memset(out + item, 0, 0x20);
        stored_word(out + 0x38 + 4 * i, item);
        argument(model_row[g][i], 1, command);
        /* NT 3.50 keeps a program of the system directory under the item's
         * working directory. */
        if (!strncmp(command, "C:\\WINNT\\SYSTEM32\\", 18)) {
            char moved[600];
            wsprintfA(moved, "C:\\WINNT\\RDCHID\\%s", command + 18);
            lstrcpyA(command, moved);
        }
        stored_word(out + item + 0x14, item + 0x20);
        at = stored_text(out, item + 0x20, model_item[g][i]);
        stored_word(out + item + 0x18, at);
        at = stored_text(out, at, command);
    }
    at = (at + 3) & ~3U;
    stored_word(out + 4, at);
    if (!stored_tags)
        return at;
    /* The tags: the group's own, one for each item, the last. */
    at = stored_tag(out, at, 0x8000, -1, "P");
    for (i = 0; i < model_count[g] && i < 16; ++i)
        at = stored_tag(out, at, 0x8101, (int)i, model_item[g][i]);
    return stored_tag(out, at, 0xffff, -1, NULL);
}

/* Whether each tag is the one of the item in its slot, and none is missing. */
static int tags_right(const unsigned char *data, unsigned size)
{
    unsigned at = data[4] | (data[5] << 8), i, seen = 0, slots = 0;
    for (i = 0; i < 16; ++i)
        slots |= (data[0x38 + 4 * i] || data[0x39 + 4 * i]) << i;
    while (at + 12 <= size && (data[at] | (data[at + 1] << 8)) != 0xffff) {
        unsigned slot = data[at + 4] | (data[at + 5] << 8), item, name;
        if (slot != 0xffff) {
            item = data[0x38 + 4 * slot] | (data[0x39 + 4 * slot] << 8);
            name = data[item + 0x14] | (data[item + 0x15] << 8);
            if (!item || (seen & (1U << slot)))
                return 0;
            seen |= 1U << slot;
            for (i = 0; data[name + i] || data[name + i + 1]; i += 2)
                if (data[name + i] != data[at + 12 + i])
                    return 0;
        }
        at += data[at + 8] | (data[at + 9] << 8);
    }
    return at + 12 == size && seen == slots;
}

static unsigned item_requests; /* Requests that write out a group's items. */
static DWORD fake_windows = 0x33033303UL; /* 3.51 */
static DWORD WINAPI fake_version(void) { return fake_windows; }

static HDDEDATA model_transaction(const char *bytes, UINT type)
{
    char first[600], name[64], directory[MAX_PATH];
    unsigned g, i;
    if (type != XTYP_EXECUTE) {
        item_requests += lstrcmpA(asked_name, "Groups") != 0;
        if (!lstrcmpA(asked_name, "Groups"))
            lstrcpyA(model_reply, "Startup\r\nRDC WinHID\r\n");
        else {
            g = model_group(asked_name);
            wsprintfA(model_reply, "\"%s\",G,%u,%u\r\n", model_names[g], model_count[g], g);
            for (i = 0; i < model_count[g]; ++i)
                lstrcatA(model_reply, model_row[g][i]);
        }
        reply = model_reply;
        if (model_busy_between && model_adds == model_busy_between &&
            lstrcmpA(asked_name, "Groups")) {
            model_busy_between = 0;
            progman_busy = 1;
            busy_waits = 3;
        }
        return (HDDEDATA)1;
    }
    ++model_executes;
    argument(bytes, 0, first);
    if (model_refuses && strstr(bytes, model_refuses)) {
        dde_error = DMLERR_NOTPROCESSED;
        return NULL;
    }
    if (model_busy_at_end && strstr(bytes, "[DeleteItem(\"RDC WinHID Setup")) {
        dde_error = DMLERR_EXECACKTIMEOUT;
        return NULL;
    }
    if (!strncmp(bytes, "[DeleteGroup", 12))
        ++group_deleted;
    if (!strncmp(bytes, "[ShowGroup", 10)) {
        if (!model_ignores || lstrcmpA(model_ignores, first))
            model_shown = model_group(first);
        if (model_busy_on_show)
            progman_busy = 1;
    } else if (!strncmp(bytes, "[AddItem", 8)) {
        argument(bytes, 1, name);
        argument(bytes, 2, directory);
        ++model_adds;
        if (!model_loses || lstrcmpA(model_loses, name))
            model_add(model_shown, name, first, directory);
        if (model_busy_after && model_adds == model_busy_after)
            progman_busy = 1;
    } else if (!strncmp(bytes, "[DeleteItem", 11) || !strncmp(bytes, "[ReplaceItem", 12)) {
        /* NT 3.50 refuses a name no item has. */
        for (i = 0; fake_windows == 0x32033203UL && i < model_count[model_shown] &&
             lstrcmpiA(model_item[model_shown][i], first); ++i)
            ;
        if (fake_windows == 0x32033203UL && i == model_count[model_shown]) {
            dde_error = DMLERR_NOTPROCESSED;
            return NULL;
        }
        for (i = 0; i < model_count[model_shown]; ++i)
            if (!lstrcmpiA(model_item[model_shown][i], first)) {
                for (--model_count[model_shown]; i < model_count[model_shown]; ++i) {
                    lstrcpyA(model_item[model_shown][i], model_item[model_shown][i + 1]);
                    lstrcpyA(model_row[model_shown][i], model_row[model_shown][i + 1]);
                }
                break;
            }
        /* A dialog that opens as the helper goes, and closes again. */
        if (model_busy_on_end && !lstrcmpA(first, "RDC WinHID Setup")) {
            progman_busy = 1;
            busy_waits = 1;
        }
        /* The delete lands, its answer does not come. */
        if (model_lost_answer && !lstrcmpA(first, "RDC WinHID Setup")) {
            dde_error = DMLERR_EXECACKTIMEOUT;
            return NULL;
        }
    }
    return (HDDEDATA)1;
}

static HDDEDATA WINAPI fake_transaction(LPBYTE bytes, DWORD length, HCONV conv,
                                        HSZ name, UINT format, UINT type,
                                        DWORD wait, LPDWORD result)
{
    (void)bytes; (void)length; (void)conv; (void)format;
    (void)type; (void)result;
    if (model)
        return model_transaction((const char *)bytes, type);
    if (type == XTYP_EXECUTE && scripting) {
        unsigned index = commands++;
        if (index >= script_size || strcmp((const char *)bytes, script[index])) {
            printf("Unexpected command: %s\n", bytes);
            return NULL;
        }
        if (after_each && after_each[index])
            group_reply = after_each[index];
        if (index + 1 == script_size) {
            if (after_execute)
                group_reply = after_execute;
            if (after_groups)
                groups = after_groups;
            if (reject_execute)
                return NULL;
        }
        return (HDDEDATA)1;
    }
    if (silent_reads && type == XTYP_REQUEST && scripting && commands == script_size) {
        /* No answer within the time the request was given. */
        --silent_reads;
        fake_now += wait;
        return NULL;
    }
    if (reset_at_request && type == XTYP_REQUEST) {
        reset_at_request = 0;
        longjmp(reset, 1);
    }
    reply = name == (HSZ)1 ? groups : group_reply;
    return reply ? (HDDEDATA)1 : NULL;
}

static DWORD WINAPI fake_data(HDDEDATA data, LPBYTE out, DWORD length, DWORD offset)
{
    DWORD size = reply_size ? reply_size : lstrlenA(reply) + 1;
    unsigned long address = (unsigned long)out;
    unsigned long stack = (unsigned long)stack_marker;
    unsigned i;
    (void)data; (void)offset;
    for (i = 0; i < 3; ++i)
        if (reply == fixture_reply[i])
            size = fixture_size[i];
    if (out && length >= size) {
        if (address + 32768 > stack && address < stack + 32768)
            off_stack = 0;
        memcpy(out, reply, size);
    }
    return size;
}

static BOOL WINAPI fake_free_data(HDDEDATA data)
{
    (void)data;
    return TRUE;
}

static DWORD WINAPI fake_attributes(LPCSTR path)
{
    if (!strncmp(path, "torn", 4))
        return GetFileAttributesA(path);
    if (link_model && strstr(path, ".lnk")) {
        if (link_denied && !strcmp(path + strlen(path) - 4, ".lnk")) {
            SetLastError(ERROR_ACCESS_DENIED);
            return (DWORD)-1;
        }
        if ((stage_exists && !strcmp(path, saved_link)) || !strcmp(path, foreign_link) ||
            (published_exists && !strcmp(path, published_path)))
            return FILE_ATTRIBUTE_ARCHIVE;
        SetLastError(ERROR_FILE_NOT_FOUND);
        return (DWORD)-1;
    }
    if (attributes == (DWORD)-1)
        SetLastError(ERROR_PATH_NOT_FOUND);
    return attributes;
}

static HWND WINAPI fake_window(LPCSTR name, LPCSTR title)
{
    (void)name; (void)title;
    return (HWND)1;
}

static BOOL WINAPI fake_delete(LPCSTR path)
{
    ++deletes;
    if (!strncmp(path, "torn", 4))
        return DeleteFileA(path);
    if (!strcmp(path, foreign_link)) {
        foreign_link[0] = 0;
        foreign_lost = 1;
        return TRUE;
    }
    if (stage_exists && !strcmp(path, saved_link)) {
        stage_exists = 0;
        return TRUE;
    }
    if (!published_exists || strcmp(path, published_path))
        return FALSE;
    published_exists = 0;
    deleted = 1;
    return TRUE;
}

/* A rename that does not replace; a link can appear at the name first. */
static BOOL WINAPI fake_move(LPCSTR from, LPCSTR to)
{
    if (appear_on_publish) {
        appear_on_publish = 0;
        published_exists = 1;
        strcpy(published_path, to);
    }
    if (published_exists && !strcmp(to, published_path)) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    if (!stage_exists || strcmp(from, saved_link)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return FALSE;
    }
    stage_exists = 0;
    published_exists = 1;
    strcpy(published_path, to);
    return TRUE;
}

/* A product folder listing: the dot entries, then folder_entry if set and
 * a staged link while there is one. */
static unsigned folder_index;

static BOOL WINAPI fake_find_next(HANDLE find, LPWIN32_FIND_DATAA entry)
{
    (void)find;
    if (folder_index == 0 || (folder_index == 1 && folder_entry)) {
        strcpy(entry->cFileName, folder_index ? folder_entry : "..");
        ++folder_index;
        return TRUE;
    }
    if (folder_index < 3 && link_model && stage_exists) {
        strcpy(entry->cFileName, strrchr(saved_link, '\\') + 1);
        folder_index = 3;
        return TRUE;
    }
    SetLastError(ERROR_NO_MORE_FILES);
    return FALSE;
}

static HANDLE WINAPI fake_find_first(LPCSTR pattern, LPWIN32_FIND_DATAA entry)
{
    (void)pattern;
    folder_index = 0;
    strcpy(entry->cFileName, ".");
    return (HANDLE)7;
}

static BOOL WINAPI fake_find_close(HANDLE find)
{
    return find == (HANDLE)7;
}

/* The stage is no real file. */
static BOOL stage_flushes = TRUE;

static HANDLE WINAPI fake_create(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES attributes_,
                                 DWORD how, DWORD flags, HANDLE template_)
{
    if (link_model && how != OPEN_EXISTING) {
        if (foreign_on_create) {
            foreign_on_create = 0;
            strcpy(foreign_link, path);
        }
        if (how == CREATE_NEW && (!strcmp(path, foreign_link) ||
                                  (stage_exists && !strcmp(path, saved_link)))) {
            SetLastError(ERROR_FILE_EXISTS);
            return INVALID_HANDLE_VALUE;
        }
        strcpy(saved_link, path);
        stage_exists = 1;
        return (HANDLE)9;
    }
    return stage_exists && !strcmp(path, saved_link) ? (HANDLE)9 :
           CreateFileA(path, access, share, attributes_, how, flags, template_);
}

static BOOL WINAPI fake_read(HANDLE h, LPVOID out, DWORD size, LPDWORD got, LPOVERLAPPED overlapped)
{
    if (h != (HANDLE)9)
        return ReadFile(h, out, size, got, overlapped);
    memset(out, !stage_blank, size);
    *got = stage_blank ? 0 : size;
    return TRUE;
}

static UINT WINAPI fake_drive(LPCSTR root)
{
    return root[0] == 'C' ? drive_kind : GetDriveTypeA(root);
}

static BOOL WINAPI fake_flush(HANDLE h)
{
    return h == (HANDLE)9 ? stage_flushes : FlushFileBuffers(h);
}

static BOOL WINAPI fake_close(HANDLE h)
{
    return h == (HANDLE)9 || h == (HANDLE)13 || CloseHandle(h);
}

/* The two Explorer folders of the NT 4.0 list. */
static unsigned stored_group(const char *name, unsigned char *out);

/* With a size, the stored value trails the live group: it is what it was when
 * it was taken, for that many sleeps (0: for ever). */
static unsigned char group_old[65536];
static unsigned group_old_size, group_old_waits;

static LONG WINAPI fake_reg_open(HKEY root, LPCSTR name, DWORD options, REGSAM access, PHKEY key)
{
    (void)options; (void)access;
    if (root == HKEY_CURRENT_USER) {
        if (startup_stored && !strcmp(name, "UNICODE Program Groups\\Startup")) {
            *key = (HKEY)14;
            return ERROR_SUCCESS;
        }
        if (group_unstored || strcmp(name, "UNICODE Program Groups\\RDC WinHID"))
            return ERROR_FILE_NOT_FOUND;
        *key = (HKEY)12;
        return ERROR_SUCCESS;
    }
    *key = (HKEY)11;
    return ERROR_SUCCESS;
}

/* The stored Startup group, once it was taken: what Program Manager wrote last. */
static unsigned char startup_old[65536], startup_kept[65536];
static unsigned startup_old_size;

static void product_group_write(const void *data, unsigned size);

static LONG WINAPI fake_reg_set(HKEY key, LPCSTR name, DWORD reserved, DWORD type,
                                const BYTE *data, DWORD size)
{
    (void)reserved;
    if (key == (HKEY)12 && !*name && group_old_size && size <= group_old_size) {
        product_group_write(data, size);
        group_old_size = size;
        return ERROR_SUCCESS;
    }
    if (key != (HKEY)14 || *name || type != REG_BINARY || size > sizeof(startup_old))
        return ERROR_ACCESS_DENIED;
    if (startup_old_size) {
        memcpy(startup_old, data, size);
        startup_old_size = size;
    }
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_reg_flush(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_reg_query(HKEY key, LPCSTR name, LPDWORD reserved, LPDWORD type,
                                  LPBYTE data, LPDWORD size)
{
    static const char *const folders[] = { "C:\\Common Programs", "C:\\Common Startup" };
    const char *folder = folders[!strcmp(name, "Common Startup")];
    (void)reserved;
    if (key == (HKEY)12) {
        *type = REG_BINARY;
        if (group_old_size) {
            memcpy(data, group_old, group_old_size);
            *size = group_old_size;
        } else {
            *size = stored_group("RDC WinHID", data);
        }
        return ERROR_SUCCESS;
    }
    if (key == (HKEY)14) {
        *type = REG_BINARY;
        if (startup_old_size) {
            memcpy(data, startup_old, startup_old_size);
            *size = startup_old_size;
        } else
            *size = stored_group("Startup", data);
        return ERROR_SUCCESS;
    }
    *type = REG_SZ;
    *size = strlen(folder) + 1;
    strcpy((char *)data, folder);
    return ERROR_SUCCESS;
}

static LONG WINAPI fake_reg_close(HKEY key)
{
    (void)key;
    return ERROR_SUCCESS;
}

#define RegOpenKeyExA fake_reg_open
#define RegQueryValueExA fake_reg_query
#define RegCloseKey fake_reg_close
#define RegSetValueExA fake_reg_set
#define RegFlushKey fake_reg_flush
#define CreateFileA fake_create
#define FlushFileBuffers fake_flush
#define ReadFile fake_read
#define GetDriveTypeA fake_drive
#define CloseHandle fake_close
#define FindWindowA fake_window
#define DeleteFileA fake_delete
#define MoveFileA fake_move
#define FindFirstFileA fake_find_first
#define FindNextFileA fake_find_next
#define FindClose fake_find_close
#define GetFileAttributesA fake_attributes
/* A clock that only Sleep moves, and a Program Manager window that a dialog
 * keeps disabled for a number of waits (0: for ever). */
static DWORD WINAPI fake_tick(void) { return fake_now; }
static VOID WINAPI fake_sleep(DWORD ms)
{
    fake_now += ms;
    if (busy_waits && !--busy_waits)
        progman_busy = 0;
    if (group_old_waits && !--group_old_waits)
        group_old_size = 0;
}
static BOOL WINAPI fake_enabled(HWND window) { (void)window; return !progman_busy; }
#define GetTickCount fake_tick
#define Sleep fake_sleep
#define IsWindowEnabled fake_enabled
#define GetVersion fake_version
/* The conversation itself has its own fixture (tprogdde.c). */
void *real_resolve(const char *module, const char *name, enum setup_os gate);
#define PROGDDE(name) real_resolve("user32.dll", name, OS_NT31)
#include "../portshell.c"

static unsigned failures;
#define CHECK(expr) do { \
    if (!(expr)) { \
        printf("FAIL line %d: %s\n", __LINE__, #expr); \
        ++failures; \
    } \
} while (0)

#define SHELL_CHECK(name, expr) do { \
    if (!(expr)) { \
        printf("FAIL: %s\n", name); \
        ++failures; \
    } \
} while (0)

static void captured_replies(void)
{
    static const char captured[] =
        "Startup\r\nGames\r\nAdministrative Tools\r\nAccessories\r\nMain\r\n\0\x13";
    char data[DDE_TEXT];
    struct dde d;
    zero(&d, sizeof(d));
    d.start = GetTickCount();
    d.string = fake_string;
    d.free_string = fake_free_string;
    d.transaction = fake_transaction;
    d.data = fake_data;
    d.free_data = fake_free_data;
    stack_marker = data;
    groups = captured;
    reply_size = sizeof(captured) - 1;
    SHELL_CHECK("first NUL", request(&d, "Groups", data));
    reply_size = sizeof(captured) - 3;
    SHELL_CHECK("missing NUL", !request(&d, "Groups", data));
    reply_size = 0;
    groups = "RDC WinHID\r\n";
}

static void read_holds(struct setup_object *item)
{
    static const char edited_item[] =
        "\"RDC WinHID\",\"C:\\RDC.GRP\",1\r\n"
        "\"Read Me\",\"C:\\WINNT\\RDCHID\\README.TXT\",\"C:\\Other\","
        "\"C:\\Icon.ico\",0,0,1,42,1\r\n";
    struct dde d;
    struct group_state state;
    struct setup_snapshot s;
    char marker;
    const char *group = group_name(item);

    zero(&d, sizeof(d));
    d.start = GetTickCount();
    d.string = fake_string;
    d.free_string = fake_free_string;
    d.transaction = fake_transaction;
    d.data = fake_data;
    d.free_data = fake_free_data;
    zero(&s, sizeof(s));
    s.presence = STATE_ABSENT;
    stack_marker = &marker;
    off_stack = 1;
    CHECK(menu_read(item, "C:\\Fixture\\Read Me.lnk", group, &s) == PORT_PENDING);
    group_reply = NULL;
    CHECK(dde_read(&d, item, group, &state, &s) == PORT_FAILURE);
    CHECK(off_stack);
    group_reply = edited_item;
    CHECK(dde_read(&d, item, group, &state, &s) == PORT_PENDING);
    CHECK(s.presence != STATE_PRESENT);
    group_reply = "\"RDC WinHID\",\"C:\\RDC.GRP\",0\r\n";
    zero(&s, sizeof(s));
    s.presence = STATE_ABSENT;
    CHECK(dde_read(&d, item, group, &state, &s) == PORT_OK);
    CHECK(state.present && s.presence == STATE_ABSENT);
    groups = "Other Group\r\n";
    CHECK(dde_read(&d, item, group, &state, &s) == PORT_OK);
    CHECK(!state.present && s.presence == STATE_ABSENT);
    attributes = (DWORD)-1;
    CHECK(menu_read(item, "C:\\Fixture\\Read Me.lnk", group, &s) == PORT_OK);
    CHECK(s.presence == STATE_ABSENT);
}

static UINT WINAPI fake_init(LPDWORD id, PFNCALLBACK callback, DWORD flags, DWORD reserved)
{
    (void)callback; (void)flags; (void)reserved;
    *id = 1;
    return init_fails ? DMLERR_SYS_ERROR : 0;
}

static BOOL WINAPI fake_uninit(DWORD id)
{
    return id == 1;
}

/* A Program Manager that answers no message. */
static int connect_hung, connects;

int progdde_timed_out(void)
{
    return connect_hung;
}

static HCONV WINAPI fake_connect(DWORD id, HSZ service, HSZ topic, PCONVCONTEXT ctx)
{
    (void)id; (void)ctx;
    ++connects;
    if (connect_hung) {
        fake_now += PROGDDE_CONNECT_WAIT;
        return NULL;
    }
    return service == topic ? (HCONV)1 : NULL;
}

static BOOL WINAPI fake_disconnect(HCONV conv)
{
    return conv == (HCONV)1;
}

static UINT WINAPI fake_info(HCONV conv, DWORD id, PCONVINFO info)
{
    (void)conv; (void)id;
    info->hwndPartner = (HWND)(wrong_peer ? 2 : 1);
    return sizeof(*info);
}

static DWORD WINAPI fake_owner(HWND window, LPDWORD pid)
{
    *pid = (DWORD)window;
    return 1;
}

static UINT WINAPI fake_error(DWORD id)
{
    (void)id;
    return dde_error;
}

static BOOL WINAPI fake_token(HANDLE token, TOKEN_INFORMATION_CLASS cls, LPVOID data,
                             DWORD capacity, PDWORD bytes)
{
    static BYTE sid[] = { 1, 1, 0, 0, 0, 0, 0, 5, 32, 0, 0, 0 };
    TOKEN_USER *user = data;
    (void)token; (void)cls; (void)capacity; (void)bytes;
    sid[8] = (BYTE)(wrong_account ? 33 : 32);
    user->User.Sid = sid;
    return TRUE;
}

static HRESULT WINAPI com_init(LPVOID unused)
{
    (void)unused;
    return S_OK;
}

static void WINAPI com_uninit(void)
{
}

static IShellLinkAVtbl link_methods;
static IPersistFileVtbl persist_methods;
static IShellLinkA fake_link = { &link_methods };
static IPersistFile fake_file = { &persist_methods };

static HRESULT WINAPI link_query(IShellLinkA *link, REFIID id, void **out)
{
    (void)link;
    if (memcmp(id, &shell_persist, sizeof(GUID)))
        return E_FAIL;
    *out = &fake_file;
    return S_OK;
}

static ULONG WINAPI link_release(IShellLinkA *link)
{
    (void)link;
    return 0;
}

static ULONG WINAPI persist_release(IPersistFile *file)
{
    (void)file;
    return 0;
}

static HRESULT WINAPI set_target(IShellLinkA *link, LPCSTR path)
{
    (void)link;
    strcpy(saved_target, path);
    return S_OK;
}

static HRESULT WINAPI set_args(IShellLinkA *link, LPCSTR args)
{
    (void)link;
    strcpy(saved_args, args);
    return S_OK;
}

static HRESULT WINAPI set_dir(IShellLinkA *link, LPCSTR dir)
{
    (void)link;
    strcpy(saved_dir, dir);
    return S_OK;
}

static HRESULT WINAPI get_target(IShellLinkA *link, LPSTR path, int cap,
                                 WIN32_FIND_DATAA *found, DWORD flags)
{
    (void)link; (void)cap; (void)found; (void)flags;
    strcpy(path, foreign_loaded ? "C:\\Other\\TOOL.EXE" : saved_target);
    return S_OK;
}

static HRESULT WINAPI get_args(IShellLinkA *link, LPSTR args, int cap)
{
    (void)link; (void)cap;
    strcpy(args, saved_args);
    return S_OK;
}

static HRESULT WINAPI get_dir(IShellLinkA *link, LPSTR dir, int cap)
{
    (void)link; (void)cap;
    strcpy(dir, saved_dir);
    return S_OK;
}

static HRESULT WINAPI persist_save(IPersistFile *file, LPCOLESTR wide, BOOL remember)
{
    (void)file; (void)remember;
    ++saves;
    if (save_fails)
        return E_FAIL;
    if (!WideCharToMultiByte(CP_ACP, 0, wide, -1, saved_link, MAX_PATH, NULL, NULL))
        return E_FAIL;
    stage_exists = 1;
    return S_OK;
}

static HRESULT WINAPI persist_load(IPersistFile *file, LPCOLESTR wide, DWORD mode)
{
    char path[MAX_PATH];
    (void)file; (void)mode;
    ++loads;
    if (!WideCharToMultiByte(CP_ACP, 0, wide, -1, path, MAX_PATH, NULL, NULL))
        return E_FAIL;
    foreign_loaded = !strcmp(path, foreign_link);
    if (foreign_loaded)
        return S_OK;
    if (final_unread && published_exists && !strcmp(path, published_path))
        return E_FAIL;
    return (stage_exists && !stage_blank && !strcmp(path, saved_link)) ||
           (published_exists && !strcmp(path, published_path)) ? S_OK : E_FAIL;
}

static HRESULT WINAPI com_create(REFCLSID cls, LPUNKNOWN outer, DWORD ctx, REFIID id, void **out)
{
    if (outer || ctx != CLSCTX_INPROC_SERVER || memcmp(cls, &shell_link_id, sizeof(GUID)) ||
        memcmp(id, &shell_link_a, sizeof(GUID)))
        return E_FAIL;
    *out = &fake_link;
    return S_OK;
}

static DWORD WINAPI fake_module_name(HMODULE module, LPSTR out, DWORD size)
{
    static const char image[] = "C:\\WINNT\\RDCHID\\SETUP.EXE";
    (void)module;
    if (size < sizeof(image))
        return 0;
    strcpy(out, image);
    return sizeof(image) - 1;
}

void *real_resolve(const char *module, const char *name, enum setup_os gate)
{
    (void)module; (void)gate;
#define API(export, fn) if (!strcmp(name, export)) return (void *)(fn)
    API("DdeInitializeA", fake_init);
    API("DdeUninitialize", fake_uninit);
    API("DdeCreateStringHandleA", fake_string);
    API("DdeFreeStringHandle", fake_free_string);
    API("DdeConnect", fake_connect);
    API("DdeDisconnect", fake_disconnect);
    API("DdeQueryConvInfo", fake_info);
    API("GetWindowThreadProcessId", fake_owner);
    API("DdeClientTransaction", fake_transaction);
    API("DdeGetData", fake_data);
    API("DdeFreeDataHandle", fake_free_data);
    API("DdeGetLastError", fake_error);
    API("GetTokenInformation", fake_token);
    API("CoInitialize", com_init);
    API("CoUninitialize", com_uninit);
    API("CoCreateInstance", com_create);
    API("MultiByteToWideChar", MultiByteToWideChar);
    API("GetModuleFileNameA", fake_module_name);
#undef API
    return NULL;
}

enum setup_status real_registry_read(void *ctx, const struct setup_object *o,
                                     struct setup_snapshot *s)
{
    (void)ctx;
    (void)o;
    (void)s;
    return PORT_FAILURE;
}

static struct shell_record recorded;
static int has_record;

static int record_write_fails;
/* The items that left the stored product group and Setup's list before it. */
static unsigned group_late;

static void product_group_write(const void *data, unsigned size)
{
    unsigned i, own, other, had = 0;
    for (i = SETTINGS; i < SETUP_SHELL_ITEMS; ++i)
        if (stored_items(&recorded.items[i], &own, &other, 0) > 0 && own)
            had |= 1U << i;
    memcpy(group_old, data, size);
    for (i = SETTINGS; i < SETUP_SHELL_ITEMS; ++i)
        if ((had & (1U << i)) && stored_items(&recorded.items[i], &own, &other, 0) >= 0 && !own &&
            !(recorded.created & (1UL << i)))
            ++group_late;
}

enum setup_status real_shell_record(struct real_system *r, void *data, unsigned size, int op)
{
    (void)r;
    if (size != sizeof(recorded))
        return PORT_FAILURE;
    if (op > 0 && record_write_fails)
        return PORT_FAILURE;
    if (op > 0) {
        recorded = *(struct shell_record *)data;
        has_record = 1;
    } else if (op < 0)
        has_record = 0;
    else if (!has_record)
        return PORT_NO_CHANGE;
    else
        *(struct shell_record *)data = recorded;
    return PORT_OK;
}

static enum setup_status lock_status = PORT_FAILURE;
static unsigned unlocks;

enum setup_status real_lock(void *ctx)
{
    (void)ctx;
    return lock_status;
}

void real_unlock(void *ctx)
{
    (void)ctx;
    ++unlocks;
}

static void commands_are(const char *const *expected, unsigned count,
                         const char *reply_after, const char *groups_after, int reject)
{
    script = expected;
    script_size = count;
    scripting = 1;
    commands = 0;
    after_execute = reply_after;
    after_groups = groups_after;
    reject_execute = reject;
}

static void dde_writer(void)
{
    /* Personal probe group and original item from the NT 3.1 reading. */
    static const char empty[] = "\"RDC PROBE\",RDC PROBE,0,1\r\n\0\0";
    static const char original[] =
        "\"RDC PROBE\",RDC PROBE,1,1\r\n"
        "\"RDC ORIGINAL\",\"C:\\winnt\\SYSTEM32\\NOTEPAD.EXE\","
        "C:\\winnt\\SYSTEM32,,21,0,0,0,0\r\n\0\0";
    static const char *const create[] = {
        "[CreateGroup(\"RDC PROBE\",\"C:\\WINNT\\RDCHID\\RDCWHID.GRP\",0)]"
    };
    static const char *const add_one[] = {
        "[ShowGroup(\"RDC PROBE\",1,0)]",
        "[AddItem(\"C:\\winnt\\SYSTEM32\\NOTEPAD.EXE\",\"RDC ORIGINAL\",,,,,\"C:\\WINNT\\RDCHID\")]"
    };
    static const char *const delete_one[] = {
        "[ShowGroup(\"RDC PROBE\",1,0)]", "[DeleteItem(\"RDC ORIGINAL\")]"
    };
    static const char *const delete_group[] = { "[DeleteGroup(\"RDC PROBE\",0)]" };
    const char *path = "C:\\WINNT\\RDCHID\\RDCWHID.GRP";
    char identity[MAX_PATH];
    struct shell_item item;
    struct dde d;
    int created;
    enum setup_status status;

    fixture_reply[0] = empty;
    fixture_size[0] = sizeof(empty) - 1;
    fixture_reply[1] = original;
    fixture_size[1] = sizeof(original) - 1;
    init_fails = 1;
    CHECK(!dde_open(&d)); /* DDE initialization failure */
    init_fails = 0;
    wrong_peer = 1;
    SHELL_CHECK("peer proof", !dde_open(&d));
    wrong_peer = 0;
    CHECK(dde_open(&d));
    zero(&item, sizeof(item));
    strcpy(item.group, "RDC PROBE");
    groups = "Startup\r\n";
    commands_are(create, 1, empty, "RDC PROBE\r\n", 0);
    identity[0] = 0;
    status = dde_simple(&d, &item, path, identity, 0, &created);
    SHELL_CHECK("personal create", status == PORT_OK && created && commands == 1 &&
                !strcmp(identity, "RDC PROBE"));
    SHELL_CHECK("group collision", dde_simple(&d, &item, path, identity, 0, &created) == PORT_CONFLICT && !created && commands == 1);
    group_reply = "\"RDC PROBE\",RDC PROBE,0,1,1\r\n";
    strcpy(item.name, "RDC ORIGINAL");
    SHELL_CHECK("common scope rejected", dde_simple(&d, &item, path, identity, 0, &created) == PORT_CONFLICT &&
                commands == 1);
    group_reply = empty;
    strcpy(item.target, "C:\\winnt\\SYSTEM32\\NOTEPAD.EXE");
    strcpy(item.directory, "C:\\WINNT\\RDCHID");
    commands_are(add_one, 2, original, NULL, 0);
    SHELL_CHECK("scoped add", dde_simple(&d, &item, path, identity, 0, &created) == PORT_OK && created && commands == 2);
    SHELL_CHECK("item collision", dde_simple(&d, &item, path, identity, 0, &created) == PORT_CONFLICT && !created && commands == 2);
    item.name[0] = 0;
    SHELL_CHECK("nonempty group", dde_simple(&d, &item, path, identity, 1, &created) == PORT_PENDING && commands == 2);
    strcpy(item.name, "RDC ORIGINAL");
    dde_error = DMLERR_NOTPROCESSED;
    commands_are(delete_one, 2, NULL, NULL, 1);
    SHELL_CHECK("rejected delete still present", dde_simple(&d, &item, path, identity, 1, &created) == PORT_FAILURE && commands == 2);
    commands_are(delete_one, 2, empty, NULL, 1);
    SHELL_CHECK("rejected delete confirmed absent", dde_simple(&d, &item, path, identity, 1, &created) == PORT_OK && commands == 2);
    SHELL_CHECK("absent delete omitted", dde_simple(&d, &item, path, identity, 1, &created) == PORT_NO_CHANGE && commands == 2);
    commands_are(add_one, 2, NULL, NULL, 1);
    SHELL_CHECK("rejected add not success", dde_simple(&d, &item, path, identity, 0, &created) == PORT_FAILURE && !created);
    dde_error = DMLERR_EXECACKTIMEOUT;
    commands_are(add_one, 2, NULL, NULL, 1);
    SHELL_CHECK("timed-out add stays listed", dde_simple(&d, &item, path, identity, 0, &created) == PORT_FAILURE &&
                created == 1 && commands == 2);
    dde_error = DMLERR_NOTPROCESSED;
    item.name[0] = 0;
    /* A group under the product name with another backing field is not the
     * created group: it is kept, delisted and reported. */
    strcpy(identity, "RDC PROBE OLD");
    commands_are(NULL, 0, NULL, NULL, 0);
    SHELL_CHECK("replaced group kept", dde_simple(&d, &item, path, identity, 1, &created) == PORT_CONFLICT &&
                created < 0 && !commands);
    strcpy(identity, "RDC PROBE");
    commands_are(delete_group, 1, NULL, "Startup\r\n", 0);
    SHELL_CHECK("empty group removal", dde_simple(&d, &item, path, identity, 1, &created) == PORT_OK && commands == 1);
    scripting = 0;
    dde_close(&d);
}

static void work_flow(struct real_system *r)
{
    /* Startup from the NT 3.51 reading, including its byte past the NUL. */
    static const char empty[] = "\"Startup\",Startup,0,7,0\r\n\0\r";
    static const char with_helper[] =
        "\"Startup\",Startup,1,7,0\r\n"
        "\"RDC WinHID Setup\",\"C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems\","
        "C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n";
    static const char *const add_helper[] = {
        "[ShowGroup(\"Startup\",1,0)]",
        "[AddItem(\"C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems\","
        "\"RDC WinHID Setup\",,,,,\"C:\\WINNT\\RDCHID\")]"
    };
    static const char *const cleanup[] = {
        "[ShowGroup(\"Startup\",1,0)]", "[DeleteItem(\"RDC WinHID Setup\")]"
    };
    fixture_reply[2] = empty;
    fixture_size[2] = sizeof(empty) - 1;
    r->os = OS_NT351;
    r->shell = SHELL_PROGRAM_MANAGER;
    strcpy(r->system_root, "C:\\WINNT");
    groups = "Startup\r\n";
    group_reply = empty;
    init_fails = 1;
    SHELL_CHECK("initialization failure leaves work", shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_FAILURE && has_record &&
          recorded.pending && !recorded.created);
    init_fails = 0;
    commands_are(add_helper, 2, with_helper, NULL, 0);
    SHELL_CHECK("schedule even with monitor disabled", shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_PENDING && commands == 2 &&
          recorded.created == (1UL << HELPER));
    /* A helper run whose Program Manager conversation cannot open keeps the
     * work pending for the next logon. */
    init_fails = 1;
    SHELL_CHECK("helper run without DDE keeps pending", shell_work(r, RUN_SHELL, 0, 0, 7) == PORT_FAILURE &&
                recorded.pending && recorded.created == (1UL << HELPER) && commands == 2);
    init_fails = 0;
    /* An abandoned Setup lock needs record inspection first. */
    lock_status = PORT_PENDING;
    unlocks = 0;
    SHELL_CHECK("abandoned lock leaves the helper", real_shell_helper(r) == PORT_PENDING && unlocks == 1 &&
                commands == 2 && recorded.pending && recorded.created == (1UL << HELPER));
    /* A dialog of Program Manager's: the wait lasts until it is closed,
     * two minutes at most; NT 4.0 has no such helper. */
    progman_busy = 1;
    busy_waits = 3;
    fake_now = 0;
    SHELL_CHECK("the helper waits for Program Manager's dialog",
                real_shell_wait(r) && fake_now == 6000);
    progman_busy = 1;
    busy_waits = 0;
    fake_now = 0;
    SHELL_CHECK("a dialog left open is left for the next logon",
                !real_shell_wait(r) && fake_now == 120000 && commands == 2);
    r->os = OS_NT40;
    fake_now = 0;
    CHECK(real_shell_wait(r) && !fake_now);
    r->os = OS_NT351;
    progman_busy = 0;
    lock_status = PORT_FAILURE;
    wrong_account = 1;
    SHELL_CHECK("foreign helper account", shell_work(r, RUN_SHELL, 0, 0, 7) == PORT_PENDING && recorded.pending &&
          commands == 2);
    SHELL_CHECK("cancel before foreign deletion", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_PENDING && !recorded.pending &&
          commands == 2);
    wrong_account = 0;
    commands_are(cleanup, 2, empty, NULL, 0);
    SHELL_CHECK("cancelled helper only removes itself", shell_work(r, RUN_SHELL, 0, 0, 7) == PORT_OK && commands == 2 &&
          !recorded.created);
    SHELL_CHECK("retire empty record", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && !has_record);
    /* A reverse of the plan that created the list removes its helper and
     * the list. A later plan's reverse leaves an earlier install's items. */
    group_reply = empty;
    commands_are(add_helper, 2, with_helper, NULL, 0);
    CHECK(shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_PENDING && recorded.added == (1UL << HELPER));
    commands_are(cleanup, 2, empty, NULL, 0);
    SHELL_CHECK("reverse removes the created list", shell_work(r, REVERSE_SHELL, 0, 0, 7) == PORT_OK &&
                commands == 2 && !has_record);
    /* The power went when Program Manager had the helper and the list not. */
    commands_are(add_helper, 2, with_helper, NULL, 0);
    CHECK(shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_PENDING);
    recorded.created = recorded.added = 0;
    commands_are(cleanup, 2, empty, NULL, 0);
    SHELL_CHECK("reverse takes a helper that was not listed yet",
                shell_work(r, REVERSE_SHELL, 0, 0, 7) == PORT_OK && commands == 2 && !has_record);
    commands_are(add_helper, 2, with_helper, NULL, 0);
    CHECK(shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_PENDING);
    recorded.created = recorded.added = 0;
    group_reply = empty;
    commands_are(NULL, 0, NULL, NULL, 0);
    SHELL_CHECK("reverse without that helper ends all the same",
                shell_work(r, REVERSE_SHELL, 0, 0, 7) == PORT_OK && !commands && !has_record);
    commands_are(add_helper, 2, with_helper, NULL, 0);
    CHECK(shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_PENDING);
    commands_are(NULL, 0, NULL, NULL, 0);
    SHELL_CHECK("later reverse keeps earlier items",
                shell_work(r, SCHEDULE_SHELL, 0, 0, 8) == PORT_PENDING && !commands &&
                shell_work(r, REVERSE_SHELL, 0, 0, 8) == PORT_OK && !commands && has_record &&
                recorded.pending && recorded.created == (1UL << HELPER));
    SHELL_CHECK("reverse of another plan changes nothing",
                shell_work(r, REVERSE_SHELL, 0, 0, 9) == PORT_NO_CHANGE && !commands && has_record);
    commands_are(cleanup, 2, empty, NULL, 0);
    CHECK(shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && commands == 2 && !has_record);
    init_fails = 1;
    CHECK(shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_FAILURE && has_record && recorded.pending);
    init_fails = 0;
    groups = "Startup\r\nRDC WinHID (Common)\r\n";
    group_reply = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    commands_are(NULL, 0, NULL, NULL, 0);
    /* A reset at the first question to Program Manager. */
    reset_at_request = 1;
    if (!setjmp(reset))
        (void)shell_work(r, RUN_SHELL, 0, 0, 7);
    SHELL_CHECK("reset during the attempts leaves the work",
                !reset_at_request && has_record && recorded.pending);
    reset_at_request = 0;
    CHECK(shell_work(r, RUN_SHELL, 0, 0, 7) == PORT_CONFLICT && !commands &&
          !recorded.pending && !recorded.created);
    CHECK(shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && !has_record);
    init_fails = 1;
    CHECK(shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_FAILURE && has_record && recorded.pending &&
          !recorded.created);
    init_fails = 0;
    wrong_account = 1;
    SHELL_CHECK("empty list erased in another account",
                shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && !has_record);
    wrong_account = 0;
    /* A damaged list or one for another route names nothing to delete. */
    CHECK(shell_work_list(r, &recorded, 0, 0, 7));
    recorded.format = 7;
    has_record = 1;
    SHELL_CHECK("damaged list does not hold removal",
                shell_work(r, SCHEDULE_SHELL, 0, 0, 7) == PORT_FAILURE && has_record &&
                shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_CONFLICT && !has_record);
    scripting = 0;
}

/* The Uninstall item stays for a retry until the other items are gone and
 * the product group holds nothing else, then goes before the group. */
static void uninstall_last(struct real_system *r, struct shell_record *list)
{
    static const char all[] =
        "\"RDC WinHID\",RDC WinHID,3,1,0\r\n"
        "\"Read Me\",\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n"
        "\"Uninstall RDC WinHID\",\"C:\\WINNT\\RDCHID\\SETUP.EXE /uninstall\","
        "C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n"
        "\"Foreign note\",\"C:\\NOTEPAD.EXE\",C:\\,,0,0,0,0,0\r\n";
    static const char rest[] =
        "\"RDC WinHID\",RDC WinHID,2,1,0\r\n"
        "\"Uninstall RDC WinHID\",\"C:\\WINNT\\RDCHID\\SETUP.EXE /uninstall\","
        "C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n"
        "\"Foreign note\",\"C:\\NOTEPAD.EXE\",C:\\,,0,0,0,0,0\r\n";
    static const char only[] =
        "\"RDC WinHID\",RDC WinHID,1,1,0\r\n"
        "\"Uninstall RDC WinHID\",\"C:\\WINNT\\RDCHID\\SETUP.EXE /uninstall\","
        "C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n";
    static const char empty[] = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    static const char *const remove_readme[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]", "[DeleteItem(\"Read Me\")]"
    };
    static const char *const finish[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]", "[DeleteItem(\"Uninstall RDC WinHID\")]",
        "[DeleteGroup(\"RDC WinHID\",0)]"
    };
    static const char *const after_finish[] = { NULL, empty, NULL };
    const DWORD listed = (1UL << PRODUCT) | (1UL << README) | (1UL << REMOVE);
    list->created = listed;
    CHECK(real_shell_record(r, list, sizeof(*list), 1) == PORT_OK);
    groups = "Startup\r\nRDC WinHID\r\n";
    group_reply = all;
    dde_error = DMLERR_NOTPROCESSED;
    commands_are(remove_readme, 2, NULL, NULL, 1);
    SHELL_CHECK("failed removal keeps the uninstall item", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_FAILURE &&
                commands == 2 && recorded.created == listed);
    commands_are(remove_readme, 2, rest, NULL, 0);
    SHELL_CHECK("uninstall item kept while the group holds others",
                shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_PENDING && commands == 2 &&
                recorded.created == ((1UL << PRODUCT) | (1UL << REMOVE)) &&
                r->shell_status[REMOVE] == PORT_PENDING);
    group_reply = only;
    commands_are(finish, 3, NULL, "Startup\r\n", 0);
    after_each = after_finish;
    SHELL_CHECK("uninstall item then group", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK &&
                commands == 3 && !has_record);
    after_each = NULL;
}

/* Items per device type follow the planner's items: created when the plan
 * names them, and on a type change the NT 3.x helper is scheduled so the
 * next logon adds or removes them. */
static void device_items(struct real_system *r)
{
    static const char with_pad[] =
        "\"RDC WinHID\",RDC WinHID,1,1,0\r\n"
        "\"Touchpad settings\",\"C:\\WINNT\\RDCHID\\RDCHCF32.EXE /touchpad\","
        "C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n";
    static const char empty[] = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    static const char *const add_pad[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]",
        "[AddItem(\"C:\\WINNT\\RDCHID\\RDCHCF32.EXE /touchpad\",\"Touchpad settings\","
        ",,,,\"C:\\WINNT\\RDCHID\")]"
    };
    static const char *const remove_pad[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]", "[DeleteItem(\"Touchpad settings\")]"
    };
    struct setup_step steps[2];
    struct setup_plan plan;
    struct shell_record list;
    struct dde d;
    zero(steps, sizeof(steps));
    zero(&plan, sizeof(plan));
    steps[0].object.kind = steps[1].object.kind = OBJ_SHELL;
    strcpy(steps[0].object.name, "Program Manager\\RDC WinHID");
    strcpy(steps[0].object.value, "Read Me");
    strcpy(steps[1].object.name, "Program Manager\\RDC WinHID");
    strcpy(steps[1].object.value, "Touchpad settings");
    plan.steps = steps;
    plan.count = 2;
    has_record = 0;
    init_fails = 1;
    SHELL_CHECK("device item from the plan",
                simple_shell_step(r, &plan, SHELL_LIST_CREATE, 9) == PORT_FAILURE && has_record &&
                (recorded.wanted & (1UL << TOUCHPAD)) && !(recorded.wanted & (1UL << CALIBRATE)));
    init_fails = 0;
    has_record = 0;
    CHECK(shell_work_list(r, &list, 0, 1UL << TOUCHPAD, 7));
    list.pending = 0;
    list.created = list.wanted & ~(1UL << TOUCHPAD);
    strcpy(list.group, "RDC WinHID");
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    CHECK(dde_open(&d));
    groups = "Startup\r\nRDC WinHID\r\n";
    group_reply = empty;
    commands_are(add_pad, 2, with_pad, NULL, 0);
    SHELL_CHECK("touchpad item command", shell_change(r, &list, &d, TOUCHPAD, 0) == PORT_OK &&
                commands == 2 && (recorded.created & (1UL << TOUCHPAD)));
    dde_close(&d);
    /* An upgrade without the SMBus pad: the helper is scheduled again. */
    list = recorded;
    list.created |= 1UL << HELPER;
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    commands_are(NULL, 0, NULL, NULL, 0);
    SHELL_CHECK("device type change schedules the helper",
                shell_work(r, SCHEDULE_SHELL, 0, 0, 8) == PORT_PENDING && !commands &&
                recorded.pending && !(recorded.wanted & (1UL << TOUCHPAD)) &&
                (recorded.created & (1UL << TOUCHPAD)));
    list = recorded;
    CHECK(dde_open(&d));
    group_reply = with_pad;
    commands_are(remove_pad, 2, empty, NULL, 0);
    SHELL_CHECK("item of a gone device type removed", retire_unwanted(r, &list, &d) == PORT_OK &&
                commands == 2 && !(recorded.created & (1UL << TOUCHPAD)));
    dde_close(&d);
    has_record = 0;
    scripting = 0;
}

/* The later-NT shortcut route names the device items by their commands. */
static void device_commands(struct real_system *r)
{
    struct setup_object pad = { OBJ_SHELL, "Start Menu\\RDC WinHID", "Touchpad settings" };
    struct setup_object screen = { OBJ_SHELL, "Start Menu\\RDC WinHID", "Calibrate touch screen" };
    struct setup_snapshot s, roundtrip;
    char target[MAX_PATH], args[MAX_PATH];
    SHELL_CHECK("device item commands",
                group_name(&pad) && group_name(&screen) &&
                snapshot(&s, SETUP_COMMAND, "RDCHCF32.EXE /touchpad") &&
                physical_command(r, &pad, &s, target, args) && !strcmp(args, "/touchpad") &&
                !strcmp(target, "C:\\WINNT\\RDCHID\\RDCHCF32.EXE") &&
                logical_command(r, &pad, target, args, &roundtrip) && same_command(&s, &roundtrip) &&
                !physical_command(r, &screen, &s, target, args) &&
                snapshot(&s, SETUP_COMMAND, "RDCHCF32.EXE /calibrate") &&
                physical_command(r, &screen, &s, target, args) && !strcmp(args, "/calibrate"));
}

/* An unacknowledged create stays unsettled in the session that sent it; a
 * later session's readback settles it as present or absent. */
static void settled_creates(struct real_system *r)
{
    static const char empty[] = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    static const char landed[] =
        "\"RDC WinHID\",RDC WinHID,1,1,0\r\n"
        "\"Read Me\",\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n";
    static const char *const add_readme[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]",
        "[AddItem(\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",\"Read Me\",,,,,\"C:\\WINNT\\RDCHID\")]"
    };
    static const char *const remove_group[] = { "[DeleteGroup(\"RDC WinHID\",0)]" };
    struct setup_object readme = { OBJ_SHELL, "Program Manager\\RDC WinHID", "Read Me" };
    struct shell_record list;
    struct dde d;
    unsigned pass;
    for (pass = 0; pass < 2; ++pass) {
        CHECK(shell_work_list(r, &list, 0, 0, 7));
        list.pending = 0;
        list.created = 1UL << PRODUCT;
        strcpy(list.group, "RDC WinHID");
        CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
        sent_unsettled = 0;
        CHECK(dde_open(&d));
        groups = "Startup\r\nRDC WinHID\r\n";
        group_reply = empty;
        dde_error = DMLERR_EXECACKTIMEOUT;
        commands_are(add_readme, 2, NULL, NULL, 1);
        SHELL_CHECK("unacknowledged create unsettled",
                    shell_change(r, &list, &d, README, 0) == PORT_FAILURE && commands == 2 &&
                    (recorded.created & (1UL << README)) && (recorded.unsettled & (1UL << README)));
        dde_close(&d);
        dde_error = DMLERR_NOTPROCESSED;
        SHELL_CHECK("settle waits for an unacknowledged create",
                    shell_settle(r, &readme) == PORT_PENDING);
        commands_are(NULL, 0, NULL, NULL, 0);
        SHELL_CHECK("absent read in the sending session keeps the entry",
                    shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_PENDING && !commands &&
                    (recorded.created & (1UL << README)) && has_record);
        /* A later session: the earlier conversation has ended. */
        sent_unsettled = 0;
        if (!pass) {
            commands_are(remove_group, 1, NULL, "Startup\r\n", 0);
            SHELL_CHECK("later session settles an absent create",
                        shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && commands == 1 && !has_record);
        } else {
            list = recorded;
            group_reply = landed;
            CHECK(dde_open(&d));
            SHELL_CHECK("later readback settles a landed create",
                        settle_listed(r, &list, &d) == PORT_OK && !recorded.unsettled &&
                        (recorded.created & (1UL << README)) &&
                        shell_settle(r, &readme) == PORT_OK);
            dde_close(&d);
            has_record = 0;
        }
    }
    scripting = 0;
}

static void recorded_removal(struct real_system *r)
{
    static const char foreign[] =
        "\"RDC WinHID\",RDC WinHID,1,1,0\r\n"
        "\"Foreign note\",\"C:\\NOTEPAD.EXE\",C:\\,,0,0,0,0,0\r\n";
    static const char two_items[] =
        "\"RDC WinHID\",RDC WinHID,2,1,0\r\n"
        "\"Read Me\",\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n"
        "\"Foreign note\",\"C:\\NOTEPAD.EXE\",C:\\,,0,0,0,0,0\r\n";
    static const char replaced[] =
        "\"RDC WinHID\",RDC WinHID,1,1,0\r\n"
        "\"Read Me\",\"C:\\NOTEPAD.EXE\",C:\\,,0,0,0,0,0\r\n";
    static const char *const show_only[] = { "[ShowGroup(\"RDC WinHID\",1,0)]" };
    static const char *const add_readme[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]",
        "[AddItem(\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",\"Read Me\",,,,,\"C:\\WINNT\\RDCHID\")]"
    };
    static const char *const remove_readme[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]", "[DeleteItem(\"Read Me\")]"
    };
    static const char *const remove_group[] = { "[DeleteGroup(\"RDC WinHID\",0)]" };
    struct shell_record list;
    struct dde d;
    CHECK(shell_work_list(r, &list, 0, 0, 7));
    list.pending = 0;
    list.created = 1UL << PRODUCT;
    strcpy(list.group, "RDC WinHID");
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    CHECK(dde_open(&d));
    groups = "Startup\r\nRDC WinHID\r\n";
    group_reply = foreign;
    dde_error = DMLERR_NOTPROCESSED;
    commands_are(add_readme, 2, NULL, NULL, 1);
    SHELL_CHECK("partial failure leaves successful creations", shell_change(r, &list, &d, README, 0) == PORT_FAILURE && commands == 2 &&
          recorded.created == (1UL << PRODUCT));
    commands_are(add_readme, 2, two_items, NULL, 0);
    SHELL_CHECK("record successful item", shell_change(r, &list, &d, README, 0) == PORT_OK && commands == 2 &&
          recorded.created == ((1UL << PRODUCT) | (1UL << README)));
    dde_close(&d);
    commands_are(remove_readme, 2, foreign, NULL, 0);
    SHELL_CHECK("remove only recorded items", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_PENDING && has_record && commands == 2 &&
          recorded.created == (1UL << PRODUCT));
    group_reply = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    commands_are(remove_group, 1, NULL, "Startup\r\n", 0);
    SHELL_CHECK("retry removes empty product group only", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && commands == 1 &&
          !has_record);
    /* A same-name item with another command is the user's: kept, reported, delisted. */
    list.created = 1UL << README;
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    groups = "Startup\r\nRDC WinHID\r\n";
    group_reply = replaced;
    commands_are(show_only, 1, NULL, NULL, 0);
    SHELL_CHECK("replaced item kept", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_CONFLICT && commands == 1 &&
                !has_record && r->shell_status[README] == PORT_CONFLICT);
    /* A removal readback that cannot be established keeps the list. */
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    groups = "Startup\r\nRDC WinHID\r\nRDC WinHID (Common)\r\n";
    commands_are(NULL, 0, NULL, NULL, 0);
    SHELL_CHECK("unestablished removal holds the list", shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_FAILURE &&
                !commands && has_record && recorded.created == (1UL << README));
    groups = "Startup\r\nRDC WinHID\r\n";
    group_reply = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    CHECK(shell_work(r, REMOVE_SHELL, 0, 0, 7) == PORT_OK && !has_record);
    /* An upgrade over an installed list adds nothing, so its reverse keeps
     * every item the earlier install created. */
    list.created = list.added = (1UL << PRODUCT) | (1UL << README);
    list.transaction = 7;
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    commands_are(NULL, 0, NULL, NULL, 0);
    SHELL_CHECK("reverse keeps an earlier install's items",
                shell_work(r, SCHEDULE_SHELL, 0, 0, 8) == PORT_NO_CHANGE && !commands &&
                recorded.transaction == 8 && !recorded.added);
    SHELL_CHECK("reverse removes only added items",
                shell_work(r, REVERSE_SHELL, 0, 0, 8) == PORT_OK && !commands && has_record &&
                recorded.created == ((1UL << PRODUCT) | (1UL << README)));
    list.added = 0;
    uninstall_last(r, &list);
    scripting = 0;
}

static void explorer_links(struct real_system *r)
{
    struct real_system r4 = *r;
    struct shell_record list;
    struct setup_object uninstall = { OBJ_SHELL, "Start Menu\\RDC WinHID", "Uninstall RDC WinHID" };
    static const char *const paths[] = {
        "C:\\Common Programs\\RDC WinHID\\Uninstall RDC WinHID.lnk",
        "C:\\Common Startup\\RDCHMON.lnk"
    };
    struct shell_item item;
    unsigned i;
    int created;
    link_model = 1;
    attributes = FILE_ATTRIBUTE_ARCHIVE;
    zero(&item, sizeof(item));
    link_methods.QueryInterface = link_query;
    link_methods.Release = link_release;
    link_methods.SetPath = set_target;
    link_methods.SetArguments = set_args;
    link_methods.SetWorkingDirectory = set_dir;
    link_methods.GetPath = get_target;
    link_methods.GetArguments = get_args;
    link_methods.GetWorkingDirectory = get_dir;
    persist_methods.Release = persist_release;
    persist_methods.Save = persist_save;
    persist_methods.Load = persist_load;
    strcpy(item.directory, "C:\\WIN NT\\RDCHID");
    for (i = 0; i < 2; ++i) {
        strcpy(item.name, i ? "RDCHMON" : "Uninstall RDC WinHID");
        strcpy(item.target, i ? "C:\\WIN NT\\RDCHID\\RDCHMON.EXE" : "C:\\WIN NT\\RDCHID\\SETUP.EXE");
        strcpy(item.args, i ? "" : "/uninstall");
        SHELL_CHECK("link save and reload", menu_simple(&item, paths[i], 0, &created) == PORT_OK && created &&
              saves == i + 1 && loads == 3 * i + 2 && !strcmp(item.target, saved_target) &&
              !strcmp(item.args, saved_args) && !strcmp(item.directory, saved_dir) &&
              published_exists && !strcmp(published_path, paths[i]) && !stage_exists &&
              !strncmp(saved_link, paths[i], strlen(paths[i])) && strcmp(saved_link, paths[i]));
        deleted = 0;
        SHELL_CHECK("link collision", menu_simple(&item, paths[i], 0, &created) == PORT_CONFLICT && !created &&
              saves == i + 1);
        SHELL_CHECK("link delete", menu_simple(&item, paths[i], 1, &created) == PORT_OK &&
              deletes == i + 1 && deleted);
    }
    stage_flushes = FALSE;
    i = deletes;
    SHELL_CHECK("link not on the disk", menu_simple(&item, paths[1], 0, &created) == PORT_FAILURE &&
          !created && !published_exists && !stage_exists);
    stage_flushes = TRUE;
    deletes = i;
    CHECK(menu_simple(&item, paths[1], 0, &created) == PORT_OK && created);
    deleted = 0;
    strcpy(saved_target, "C:\\Other\\RDCHMON.EXE");
    SHELL_CHECK("replaced link kept", menu_simple(&item, paths[1], 1, &created) == PORT_CONFLICT &&
                created < 0 && deletes == 2 && !deleted);
    /* A same-name link that appears after the absence check is kept; the
     * staged link is dropped. */
    strcpy(saved_target, item.target);
    published_exists = 0;
    appear_on_publish = 1;
    SHELL_CHECK("link appearing before publication kept",
                menu_simple(&item, paths[1], 0, &created) == PORT_CONFLICT && !created &&
                published_exists && !stage_exists && !deleted);
    /* A stage an interrupted run left is replaced when it is ours. */
    published_exists = 0;
    stage_exists = 1;
    SHELL_CHECK("leftover stage replaced", menu_simple(&item, paths[1], 0, &created) == PORT_OK &&
                created && published_exists && !stage_exists);
    /* A staged link of the item is dropped before its removal counts. */
    stage_exists = 1;
    deleted = 0;
    SHELL_CHECK("removal drops a staged link", menu_simple(&item, paths[1], 1, &created) == PORT_OK &&
                !stage_exists && deleted);
    /* A cut before the save leaves the staged name with nothing in it. */
    stage_blank = 1;
    strcpy(saved_link, paths[1]);
    strcat(saved_link, ".new");
    stage_exists = 1;
    CHECK(menu_simple(&item, paths[1], 1, &created) == PORT_NO_CHANGE);
    SHELL_CHECK("blank stage dropped", !stage_exists);
    stage_blank = 0;
    /* A link of another program at the first staged name, also one that comes
     * at the last moment, stays and does not keep the item away. */
    for (i = 0; i < 2; ++i) {
        foreign_link[0] = 0;
        foreign_on_create = i;
        if (!i) {
            strcpy(foreign_link, paths[1]);
            strcat(foreign_link, ".new");
        }
        SHELL_CHECK(i ? "late link at the staged name kept" : "link at the staged name kept",
                    menu_simple(&item, paths[1], 0, &created) == PORT_OK && created &&
                    foreign_link[0] && !foreign_lost && published_exists && !stage_exists);
        CHECK(menu_simple(&item, paths[1], 1, &created) == PORT_OK && foreign_link[0] &&
              !foreign_lost && !published_exists);
    }
    foreign_link[0] = 0;
    save_fails = 1;
    SHELL_CHECK("failed save leaves no stage",
                menu_simple(&item, paths[1], 0, &created) == PORT_FAILURE && !created && !stage_exists);
    save_fails = 0;
    /* The NT 4.0 list settles an item only once no staged link remains. */
    r4.os = OS_NT40;
    r4.os_major = 4;
    strcpy(item.name, "Uninstall RDC WinHID");
    strcpy(item.target, "C:\\WIN NT\\RDCHID\\SETUP.EXE");
    strcpy(item.args, "/uninstall");
    CHECK(menu_simple(&item, paths[0], 0, &created) == PORT_OK && created);
    strcpy(r4.install_dir, "C:\\WIN NT\\RDCHID");
    CHECK(shell_work_list(&r4, &list, 0, 0, 7));
    list.created = (1UL << PRODUCT) | (1UL << REMOVE);
    strcpy(list.paths[PRODUCT], "C:\\Common Programs\\RDC WinHID");
    strcpy(list.paths[REMOVE], paths[0]);
    CHECK(real_shell_record(&r4, &list, sizeof(list), 1) == PORT_OK);
    strcpy(saved_target, list.items[REMOVE].target);
    strcpy(saved_args, list.items[REMOVE].args);
    strcpy(saved_dir, list.items[REMOVE].directory);
    stage_exists = 1;
    SHELL_CHECK("settle waits for a staged link", shell_settle(&r4, &uninstall) == PORT_PENDING);
    stage_exists = 0;
    CHECK(shell_settle(&r4, &uninstall) == PORT_OK);
    link_denied = 1;
    SHELL_CHECK("unreadable published link waits", shell_settle(&r4, &uninstall) == PORT_PENDING);
    link_denied = 0;
    /* The staged Uninstall link beside the published one is not content of
     * the folder, and a foreign file under that name is. */
    r4.shell = SHELL_START_MENU;
    attributes = (DWORD)-1;
    folder_entry = "Uninstall RDC WinHID.lnk";
    stage_exists = 1;
    strcpy(saved_target, "C:\\Other\\SETUP.EXE");
    CHECK(shell_work(&r4, REMOVE_SHELL, 0, 0, 7) == PORT_PENDING && stage_exists &&
          published_exists && has_record);
    strcpy(saved_target, list.items[REMOVE].target);
    drive_kind = DRIVE_REMOTE;
    SHELL_CHECK("stage on a replaced drive kept",
                shell_work(&r4, REMOVE_SHELL, 0, 0, 7) == PORT_PENDING && stage_exists &&
                published_exists && has_record);
    drive_kind = DRIVE_FIXED;
    SHELL_CHECK("staged uninstall link does not hold its folder",
                shell_work(&r4, REMOVE_SHELL, 0, 0, 7) == PORT_OK && !stage_exists &&
                !published_exists && !has_record);
    /* A published link whose readback failed and that then went away. */
    for (i = 0; i < 2; ++i) {
        CHECK(shell_work_list(&r4, &list, 0, 0, 7));
        final_unread = 1;
        CHECK(shell_change(&r4, &list, NULL, REMOVE, 0) == PORT_FAILURE && published_exists &&
              (recorded.created & (1UL << REMOVE)));
        SHELL_CHECK("unread link is not left unsettled", !recorded.unsettled);
        final_unread = published_exists = 0;
        if (i)                          /* as an earlier Setup recorded it */
            recorded.unsettled = 1UL << REMOVE;
        SHELL_CHECK(i ? "recorded unread link can go" : "vanished unread link ends its entry",
                    shell_settle(&r4, &uninstall) == PORT_OK &&
                    shell_work(&r4, REMOVE_SHELL, 0, 0, 7) == PORT_OK && !has_record);
        has_record = 0;
    }
    folder_entry = NULL;
    attributes = FILE_ATTRIBUTE_ARCHIVE;
    has_record = 0;
    link_model = 0;
}

/* The NT 4.0 product folder holds only the Uninstall link, or more. */
static void folder_contents(void)
{
    folder_entry = NULL;
    CHECK(!folder_held("C:\\Common Programs\\RDC WinHID", ""));
    folder_entry = "Uninstall RDC WinHID.lnk";
    SHELL_CHECK("folder with only the uninstall link",
                !folder_held("C:\\Common Programs\\RDC WinHID",
                             "C:\\Common Programs\\RDC WinHID\\Uninstall RDC WinHID.lnk"));
    folder_entry = "Notes.txt";
    SHELL_CHECK("folder with a user file is held",
                folder_held("C:\\Common Programs\\RDC WinHID",
                            "C:\\Common Programs\\RDC WinHID\\Uninstall RDC WinHID.lnk"));
    folder_entry = NULL;
}

/* What a power cut leaves of a link, and a link. */
static void blank_links(void)
{
    static const struct {
        const char *data;
        unsigned length;
        int blank;
    } files[] = { { "", 0, 1 }, { "\0\0\0\0\0\0\0\0", 8, 1 }, { "L\0\0\0\1\24\2\0", 8, 0 },
                  { "\0\0\0\0data", 8, 0 } };
    unsigned i;
    FILE *file;
    for (i = 0; i < 4; ++i) {
        file = fopen("blank.lnk", "wb");
        CHECK(file && fwrite(files[i].data, 1, files[i].length, file) == files[i].length);
        if (file)
            fclose(file);
        SHELL_CHECK("blank link", blank_link("blank.lnk") == files[i].blank);
    }
    remove("blank.lnk");
    CHECK(!blank_link("blank.lnk"));
}

/* What a cut leaves at the staged names goes; a file that is no link and does
 * not load stays. */
static void torn_stages(void)
{
    static const struct {
        const char *name, *data;
        unsigned length;
        int stays;
    } files[] = { { "torn.lnk.new", "L\0\0\0\1\24\2\0half", 12, 0 },
                  { "torn.lnk.ne1", "a note of the user", 18, 1 },
                  { "torn.lnk.ne2", "\0\0\0\0\0\0\0\0", 8, 0 } };
    static struct shell_item item;
    unsigned i;
    FILE *file;
    memset(&item, 0, sizeof(item));
    for (i = 0; i < 3; ++i) {
        file = fopen(files[i].name, "wb");
        CHECK(file && fwrite(files[i].data, 1, files[i].length, file) == files[i].length);
        if (file)
            fclose(file);
    }
    drop_torn_stages(&item, "torn.lnk");
    for (i = 0; i < 3; ++i) {
        SHELL_CHECK(files[i].stays ? "foreign file at a staged name kept" : "torn stage dropped",
                    (GetFileAttributesA(files[i].name) != (DWORD)-1) == files[i].stays);
        remove(files[i].name);
    }
}

/* Only NT 4.0 has a continuation that finishes by itself. */
static void continuations(void)
{
    static struct real_system s;
    static struct setup_apply_port port;
    unsigned i;
    for (i = OS_NT31; i <= OS_NT40; ++i) {
        s.os = (enum setup_os)i;
        port.trigger_unattended = -1;
        real_fill_trigger(&s, &port);
        SHELL_CHECK("continuation of an unattended NT 4.0 run",
                    port.trigger == shell_trigger && port.trigger_unattended == (i == OS_NT40));
    }
}

/* Program Manager answers late: the item is read again until it shows. */
static void late_answers(struct real_system *r)
{
    static const char empty[] = "\"RDC WinHID\",RDC WinHID,0,1,0\r\n";
    static const char landed[] =
        "\"RDC WinHID\",RDC WinHID,1,1,0\r\n"
        "\"Read Me\",\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",C:\\WINNT\\RDCHID,,0,0,0,0,0\r\n";
    static const char *const add_readme[] = {
        "[ShowGroup(\"RDC WinHID\",1,0)]",
        "[AddItem(\"C:\\WINNT\\SYSTEM32\\NOTEPAD.EXE "
        "C:\\WINNT\\RDCHID\\README.TXT\",\"Read Me\",,,,,\"C:\\WINNT\\RDCHID\")]"
    };
    struct shell_record list;
    struct dde d;
    unsigned pass;
    for (pass = 0; pass < 3; ++pass) {
        CHECK(shell_work_list(r, &list, 0, 0, 7));
        list.pending = 0;
        list.created = 1UL << PRODUCT;
        strcpy(list.group, "RDC WinHID");
        CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
        sent_unsettled = 0;
        CHECK(dde_open(&d));
        groups = "Startup\r\nRDC WinHID\r\n";
        group_reply = empty;
        /* 0: acknowledged and read late; 1: unacknowledged, then there;
         * 2: never answers. */
        dde_error = DMLERR_EXECACKTIMEOUT;
        commands_are(add_readme, 2, landed, NULL, pass == 1);
        silent_reads = pass < 2 ? DDE_READS - 1 : 100;
        if (pass < 2)
            SHELL_CHECK("a late answer still shows the item",
                        shell_change(r, &list, &d, README, 0) == PORT_OK && commands == 2 &&
                        (recorded.created & (1UL << README)) && !recorded.unsettled &&
                        !silent_reads);
        else
            SHELL_CHECK("no answer at all ends the readback",
                        shell_change(r, &list, &d, README, 0) == PORT_FAILURE &&
                        silent_reads == 100 - DDE_READS);
        silent_reads = 0;
        dde_close(&d);
        has_record = 0;
    }
    scripting = 0;
}
/* The logon after a restart, with everything still to be made. */
static void model_start(struct real_system *r)
{
    struct shell_record list;
    CHECK(shell_work_list(r, &list, 1, 0, 7));
    list.created = (1UL << PRODUCT) | (1UL << HELPER);
    list.added = list.created;
    strcpy(list.group, "G");
    CHECK(real_shell_record(r, &list, sizeof(list), 1) == PORT_OK);
    model_count[0] = model_count[1] = model_shown = model_executes = 0;
    model_adds = model_busy_after = model_busy_on_show = model_busy_between = 0;
    model_busy_at_end = model_lost_answer = model_busy_on_end = 0;
    model_refuses = NULL;
    model_ignores = model_loses = NULL;
    model_add(1, shell_names[HELPER], "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems", r->install_dir);
    progman_busy = busy_waits = 0;
}

static enum setup_status model_logon(struct real_system *r)
{
    sent_unsettled = 0;
    fake_now = 0;
    return real_shell_helper(r);
}

/* The undo of a first installation whose helper Setup's list does not name:
 * what stays of the items of its name, or 9 where the log does not tell of
 * one that is left, or a run that is cut off would not look again. */
static int model_unlisted(struct real_system *r, const char *first, const char *second,
                          enum setup_status noted)
{
    model_start(r);
    recorded.created = recorded.added = 0;
    recorded.pending = 1;
    model_count[1] = 0;
    if (first)
        model_add(1, shell_names[HELPER], first, r->install_dir);
    if (second)
        model_add(1, shell_names[HELPER], second, r->install_dir);
    sent_unsettled = 0;
    CHECK(shell_work(r, REVERSE_SHELL, 1, 0, 7) == PORT_OK && !has_record);
    if (noted == PORT_NO_CHANGE ? (r->shell_seen & (1U << HELPER)) != 0 :
        !(r->shell_seen & (1U << HELPER)) || r->shell_status[HELPER] != noted)
        return 9;
    if (noted != PORT_OK && !recorded.pending)
        return 9;
    return model_has(1, shell_names[HELPER]);
}

/* Every item once in its own group, the helper gone and nothing pending. */
static int model_finished(void)
{
    return model_has(0, shell_names[SETTINGS]) == 1 && model_has(0, shell_names[README]) == 1 &&
           model_has(0, shell_names[REMOVE]) == 1 && model_has(1, shell_names[MONITOR]) == 1 &&
           !model_has(0, shell_names[MONITOR]) && !model_has(1, shell_names[HELPER]) &&
           !recorded.pending && !recorded.unsettled;
}

static int model_kept(void)
{
    return model_has(1, shell_names[HELPER]) == 1 && recorded.pending &&
           (recorded.created & (1UL << HELPER));
}

/* A dialog of Program Manager's, and items that are not there when read back:
 * the run says it has finished only with every item read from its group. */
static void deferred_runs(struct real_system *r)
{
    model = 1;
    lock_status = PORT_OK;

    model_start(r);
    progman_busy = 1;
    busy_waits = 15;
    SHELL_CHECK("dialog closed after 30 seconds",
                model_logon(r) == PORT_OK && fake_now == 30000 && model_finished());

    model_start(r);
    progman_busy = 1;
    busy_waits = 75;
    SHELL_CHECK("dialog open for 150 seconds changes nothing",
                model_logon(r) == PORT_DEFERRED && !model_executes && model_kept() &&
                !model_count[0] && model_count[1] == 1);
    progman_busy = busy_waits = 0;
    SHELL_CHECK("the logon after it finishes", model_logon(r) == PORT_OK && model_finished());

    model_start(r);
    progman_busy = 1;
    SHELL_CHECK("dialog never closed",
                model_logon(r) == PORT_DEFERRED && model_logon(r) == PORT_DEFERRED &&
                !model_executes && model_kept());

    model_start(r);
    model_busy_after = 1;
    SHELL_CHECK("dialog opened between two items",
                model_logon(r) == PORT_DEFERRED && model_adds == 1 && model_kept() &&
                !model_has(1, shell_names[MONITOR]) && !model_has(0, shell_names[MONITOR]));
    progman_busy = model_busy_after = 0;
    SHELL_CHECK("the logon after that dialog finishes",
                model_logon(r) == PORT_OK && model_finished());

    model_start(r);
    model_busy_between = 1;
    SHELL_CHECK("a dialog between two items is waited out",
                model_logon(r) == PORT_OK && fake_now == 6000 && model_finished());

    model_start(r);
    model_ignores = "Startup";
    SHELL_CHECK("item in a wrong active group is not finished",
                model_logon(r) == PORT_FAILURE && !model_has(1, shell_names[MONITOR]) &&
                model_kept() && (recorded.unsettled & (1UL << MONITOR)));
    model_ignores = NULL;
    SHELL_CHECK("the next logon puts it into Startup",
                model_has(0, shell_names[MONITOR]) == 1 && model_logon(r) == PORT_CONFLICT &&
                model_has(1, shell_names[MONITOR]) == 1 && !recorded.pending);
    SHELL_CHECK("the copy in the other group is told, not deleted",
                model_has(0, shell_names[MONITOR]) == 1);

    model_start(r);
    model_busy_on_show = 1;
    SHELL_CHECK("dialog opened after the group was shown",
                model_logon(r) == PORT_DEFERRED && !model_adds && model_kept());
    progman_busy = model_busy_on_show = 0;
    CHECK(model_logon(r) == PORT_OK && model_finished());

    model_start(r);
    model_refuses = "[AddItem";
    model_busy_at_end = 1;
    SHELL_CHECK("a refused item is told although the helper's removal waits",
                model_logon(r) == PORT_FAILURE && !recorded.pending);
    model_refuses = NULL;
    model_busy_at_end = 0;

    model_start(r);
    model_busy_at_end = 1;
    SHELL_CHECK("work stays until the helper is gone",
                model_logon(r) == PORT_DEFERRED && model_kept());
    model_busy_at_end = 0;
    model_count[0] = 0;
    SHELL_CHECK("and the items are read again before the end",
                model_logon(r) == PORT_DEFERRED && model_kept() && model_logon(r) == PORT_OK &&
                model_finished());

    model_start(r);
    model_lost_answer = 1;
    SHELL_CHECK("a helper removed without an answer is read back",
                model_logon(r) == PORT_OK && model_finished());

    model_start(r);
    model_busy_on_end = 1;
    SHELL_CHECK("a dialog as the helper goes does not leave the work",
                model_logon(r) == PORT_OK && model_finished());

    model_start(r);
    model_add(0, shell_names[README], "a.exe", r->install_dir);
    model_add(0, shell_names[README], "b.exe", r->install_dir);
    recorded.created |= 1UL << README;
    recorded.unsettled |= 1UL << README;
    SHELL_CHECK("two rows of one name are told, not waited for",
                model_logon(r) == PORT_FAILURE && recorded.pending);

    model_start(r);
    recorded.created |= 1UL << README;
    recorded.unsettled |= 1UL << README;
    record_write_fails = 1;
    SHELL_CHECK("a list that cannot be saved is told",
                model_logon(r) == PORT_FAILURE && recorded.pending);
    record_write_fails = 0;

    /* The list says made; the group does not have it. */
    model_start(r);
    recorded.created |= 1UL << README;
    SHELL_CHECK("an item recorded as made is read before the end",
                model_logon(r) == PORT_DEFERRED && model_kept() &&
                !(recorded.created & (1UL << README)));
    SHELL_CHECK("and made at the next logon", model_logon(r) == PORT_OK && model_finished());

    model_start(r);
    model_loses = "RDCHMON";
    SHELL_CHECK("an item missing again at the next logon is not finished",
                model_logon(r) == PORT_DEFERRED && model_logon(r) == PORT_FAILURE &&
                model_kept() && !model_has(1, shell_names[MONITOR]));
    model_loses = NULL;
    SHELL_CHECK("finished once it is read from Startup",
                model_logon(r) == PORT_OK && model_finished());

    model = 0;
    has_record = 0;
    lock_status = PORT_FAILURE;
}

/* NT 3.50: no request for a group's items on any path; adds replace a row
 * of the same name, and the group is left at removal. */
static void unread_groups(struct real_system *r)
{
    struct setup_object item = { OBJ_SHELL, "Program Manager\\RDC WinHID", "Read Me" };
    struct setup_snapshot s;
    model = 1;
    lock_status = PORT_OK;
    fake_windows = 0x32033203UL;
    r->os = OS_NT35;
    item_requests = 0;

    model_start(r);
    SHELL_CHECK("NT 3.50: the logon run asks for no group",
                model_logon(r) == PORT_OK && model_finished() && !item_requests);

    model_start(r);
    model_add(0, shell_names[README], "old.exe", r->install_dir);
    SHELL_CHECK("NT 3.50: a person's item of the same name stays",
                model_logon(r) == PORT_OK && model_has(0, shell_names[README]) == 2 &&
                !item_requests);

    /* A person's group of the product's name, with a Read Me of their own. */
    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_add(0, shell_names[README], "old.exe", r->install_dir);
    CHECK(model_logon(r) == PORT_OK);
    SHELL_CHECK("NT 3.50: removal from a person's group keeps their item",
                recorded.group[0] == '?' && shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK &&
                model_has(0, shell_names[README]) == 2 && !model_has(0, shell_names[REMOVE]) &&
                !model_has(0, shell_names[SETTINGS]) && !item_requests);

    model_start(r);
    model_refuses = "[AddItem";
    SHELL_CHECK("NT 3.50: a refused item is told",
                model_logon(r) == PORT_FAILURE && !item_requests);
    model_refuses = NULL;

    model_start(r);
    recorded.created |= 1UL << README;
    recorded.unsettled |= 1UL << README;
    model_add(0, shell_names[README], "x.exe", r->install_dir);
    sent_unsettled = 0;
    SHELL_CHECK("NT 3.50: an unanswered create is made again",
                model_logon(r) == PORT_OK && model_has(0, shell_names[README]) == 2 &&
                !item_requests);

    model_start(r);
    model_refuses = "[DeleteItem(\"RDC WinHID Setup";
    SHELL_CHECK("NT 3.50: a refused removal of the helper is kept and tried again",
                model_logon(r) == PORT_FAILURE && (recorded.created & (1UL << HELPER)) &&
                !item_requests);
    model_refuses = NULL;
    SHELL_CHECK("NT 3.50: and removed at the next logon",
                model_logon(r) == PORT_OK && !model_has(1, shell_names[HELPER]));

    model_start(r);
    recorded.created |= 1UL << README;
    recorded.unsettled |= 1UL << README;
    model_refuses = "[AddItem";
    sent_unsettled = 0;
    SHELL_CHECK("NT 3.50: a refused resend keeps the item listed",
                model_logon(r) != PORT_OK && (recorded.created & (1UL << README)) &&
                !item_requests);
    model_refuses = NULL;

    model_start(r);
    model_busy_on_end = 1;
    SHELL_CHECK("NT 3.50: a dialog between two removals is waited out",
                model_logon(r) == PORT_OK && !model_has(1, shell_names[HELPER]) &&
                !(recorded.created & (1UL << HELPER)) && !item_requests);
    model_busy_on_end = 0;

    /* Another Setup run before that logon leaves it to be sent. */
    model_start(r);
    recorded.created |= 1UL << README;
    recorded.added |= 1UL << README;
    recorded.unsettled |= 1UL << README;
    sent_unsettled = 0;
    (void)shell_work(r, SCHEDULE_SHELL, 1, 0, 7);
    SHELL_CHECK("NT 3.50: a run that schedules keeps an unanswered item to be sent",
                (recorded.unsettled & (1UL << README)) && model_logon(r) == PORT_OK &&
                model_has(0, shell_names[README]) == 1 && !item_requests);

    /* An unanswered create that never landed. */
    model_start(r);
    model_count[0] = model_count[1] = 0;
    recorded.created = recorded.added = recorded.unsettled = 1UL << HELPER;
    sent_unsettled = 0;
    SHELL_CHECK("NT 3.50: an unanswered helper is sent again when scheduled",
                shell_work(r, SCHEDULE_SHELL, 1, 0, 7) == PORT_PENDING &&
                model_has(1, shell_names[HELPER]) == 1 && !item_requests);

    model_start(r);
    model_add(1, shell_names[HELPER], "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems", r->install_dir);
    model_add(1, shell_names[HELPER], "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems", r->install_dir);
    SHELL_CHECK("NT 3.50: every copy of the helper goes",
                model_logon(r) == PORT_OK && !model_has(1, shell_names[HELPER]) && !item_requests);

    model_start(r);
    model_count[1] = 0;
    model_refuses = "[AddItem";
    SHELL_CHECK("NT 3.50: a refused resend keeps the helper listed",
                real_shell_finish_later(r) != PORT_OK && (recorded.created & (1UL << HELPER)));
    model_refuses = NULL;
    SHELL_CHECK("NT 3.50: a listed helper is sent again before a restart",
                real_shell_finish_later(r) == PORT_OK && model_has(1, shell_names[HELPER]) == 1 &&
                !item_requests);

    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    group_deleted = 0;
    /* The model always lists the group: it is marked as one found there. */
    recorded.group[0] = '-';
    SHELL_CHECK("NT 3.50: removal deletes the items and asks for no group",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !item_requests &&
                !model_has(0, shell_names[README]) && !model_has(0, shell_names[REMOVE]) &&
                !model_has(0, shell_names[SETTINGS]) && !model_has(1, shell_names[MONITOR]) &&
                !has_record);
    SHELL_CHECK("NT 3.50: the group Setup made stays, empty in the registry too", !group_deleted);

    /* An earlier removal left the group: it is found there, and marked so. */
    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    group_deleted = 0;
    SHELL_CHECK("NT 3.50: Setup's Read Me goes from a group found there",
                recorded.group[0] == '?' && shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK &&
                !model_has(0, shell_names[README]) && !group_deleted);

    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    model_add(0, "Mine", "mine.exe", r->install_dir);
    CHECK(model_logon(r) == PORT_OK);
    group_deleted = 0;
    recorded.group[0] = '-';
    SHELL_CHECK("NT 3.50: a group with a person's item stays",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !group_deleted &&
                !model_has(0, shell_names[README]) && model_has(0, "Mine") == 1);

    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    model_add(0, shell_names[README], "old.exe", r->install_dir);
    group_old_size = stored_group("RDC WinHID", group_old);
    {
        struct shell_item readme = recorded.items[README];
        unsigned own, other;
        group_deleted = 0;
        recorded.group[0] = '-';
        SHELL_CHECK("NT 3.50: a person's Read Me in Setup's group stays",
                    shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !group_deleted &&
                    model_has(0, shell_names[README]) == 2);
        SHELL_CHECK("NT 3.50: what stays in the group stays in the stored one",
                    stored_items(&readme, &own, &other, 0) > 0 && own == 1 && other == 1);
    }
    group_old_size = 0;

    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    group_deleted = 0;
    recorded.group[0] = '-';
    group_unstored = 1;
    SHELL_CHECK("NT 3.50: a group that cannot be read keeps Read Me and stays",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !group_deleted &&
                model_has(0, shell_names[README]) == 1);
    group_unstored = 0;

    /* The stored value trails the live group. */
    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    group_old_size = stored_group("RDC WinHID", group_old);
    model_add(0, shell_names[README], "old.exe", r->install_dir);
    group_deleted = 0;
    recorded.group[0] = '-';
    SHELL_CHECK("NT 3.50: a person's Read Me not stored yet is not taken by the repeat",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !group_deleted &&
                model_has(0, shell_names[README]) == 1);
    group_old_size = 0;

    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    {
        unsigned i = 0;
        char command[600], directory[MAX_PATH];
        while (i < model_count[0] && lstrcmpA(model_item[0][i], shell_names[README]))
            ++i;
        CHECK(i < model_count[0]);
        argument(model_row[0][i], 1, command);
        argument(model_row[0][i], 2, directory);
        model_add(0, shell_names[README], command, directory);
    }
    group_deleted = 0;
    recorded.group[0] = '-';
    SHELL_CHECK("NT 3.50: both stored copies of Setup's Read Me go",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !group_deleted &&
                !model_has(0, shell_names[README]));

    model_start(r);
    recorded.created = recorded.added = 1UL << HELPER;
    model_count[0] = 0;
    CHECK(model_logon(r) == PORT_OK);
    group_old_size = stored_group("RDC WinHID", group_old);
    group_deleted = 0;
    recorded.group[0] = '-';
    SHELL_CHECK("NT 3.50: a group still stored as before its deletes stays",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !group_deleted &&
                !has_record && !model_has(0, shell_names[README]));
    group_old_size = 0;

    /* A group left with Setup's Read Me, then installed over: the rows of
     * the first logon are still in the group. */
    model_start(r);
    CHECK(model_logon(r) == PORT_OK);
    {
        unsigned rows = model_count[0];
        model_start(r);
        model_count[0] = rows;
    }
    SHELL_CHECK("NT 3.50: a reinstallation adds no second Read Me",
                model_logon(r) == PORT_OK && model_has(0, shell_names[README]) == 1);
    /* The stored value can trail a delete: another item is sent all the same. */
    SHELL_CHECK("NT 3.50: a stored item other than Read Me is sent",
                model_has(0, shell_names[SETTINGS]) == 2);
    SHELL_CHECK("NT 3.50: the facts read asks for no group",
                shell_read(r, &item, &s) == PORT_OK && s.presence == STATE_ABSENT &&
                !item_requests);

    /* A power cut after the first logon: Program Manager had not stored that
     * the helper was deleted, and its entry is gone. */
    {
        static const DWORD systems[] = { 0x32033203UL, 0x33033303UL };
        DWORD windows = fake_windows;
        unsigned at, os = r->os;
        for (at = 0; at < 2; ++at) {
            fake_windows = systems[at];
            r->os = at ? OS_NT351 : OS_NT35;
            startup_stored = 1;
            model_start(r);
            CHECK(model_logon(r) == PORT_OK && !model_has(1, shell_names[HELPER]));
            model_add(1, shell_names[HELPER], "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems", r->install_dir);
            SHELL_CHECK("a helper that a power cut brought back goes at its next run",
                        model_logon(r) == PORT_OK && !model_has(1, shell_names[HELPER]) &&
                        !(recorded.created & (1UL << HELPER)) && model_has(1, shell_names[MONITOR]) == 1);
            model_add(1, shell_names[HELPER], "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems", r->install_dir);
            recorded.group[0] = '-';
            SHELL_CHECK("a removal takes a helper that a power cut brought back",
                        shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !model_has(1, shell_names[HELPER]) &&
                        !has_record);
            /* The power goes after the removal: what is stored by then. */
            {
                struct shell_record list;
                unsigned own, other, kept;
                model_start(r);
                CHECK(model_logon(r) == PORT_OK);
                CHECK(shell_work_list(r, &list, 1, 0, 7));
                model_add(1, shell_names[HELPER], "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems", r->install_dir);
                model_add(1, "Mine", "OTHER.EXE", r->install_dir);
                model_add(1, shell_names[MONITOR], "D:\\TOOLS\\WRAP.EXE C:\\WINNT\\RDCHID\\RDCHMON.EXE", "D:\\TOOLS");
                startup_old_size = stored_group("Startup", startup_old);
                --model_count[1];
                CHECK(stored_items(&list.items[MONITOR], &own, &other, 0) == 4 && own == 2);
                CHECK(stored_items(&list.items[HELPER], &own, &other, 0) == 4 && own == 1);
                if (!at) {
                    model_add(0, "Mine", "OTHER.EXE", r->install_dir);
                    group_old_size = stored_group("RDC WinHID", group_old);
                    group_late = 0;
                    CHECK(stored_items(&list.items[SETTINGS], &own, &other, 0) == 4 && own == 1);
                }
                recorded.group[0] = '-';
                CHECK(shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK);
                if (!at) {
                    SHELL_CHECK("NT 3.50: a removal leaves none of its items in the stored product group",
                                stored_items(&list.items[SETTINGS], &own, &other, 0) == 1 && !own && !other &&
                                stored_items(&list.items[README], &own, &other, 0) == 1 && !own && !other &&
                                stored_items(&list.items[REMOVE], &own, &other, 0) == 1 && !own && !other);
                    SHELL_CHECK("NT 3.50: an item leaves the stored group before Setup's list", !group_late);
                    group_old_size = 0;
                }
                SHELL_CHECK("an item that leaves the stored group takes its tags along, and no other's",
                            tags_right(startup_old, startup_old_size));
                SHELL_CHECK("a removal leaves none of its items in the stored Startup group",
                            stored_items(&list.items[HELPER], &own, &other, 0) == 2 && !own && !other &&
                            stored_items(&list.items[MONITOR], &own, &other, 0) == 2 && own < 2 && !other);
                SHELL_CHECK("a removal leaves a person's item for another copy of the program",
                            own == 1);
                /* One that Setup did not list is not looked for. */
                model_start(r);
                CHECK(model_logon(r) == PORT_OK);
                stored_tags = 0;
                startup_old_size = stored_group("Startup", startup_old);
                stored_tags = 1;
                recorded.created &= ~(1UL << MONITOR);
                recorded.added &= ~(1UL << MONITOR);
                recorded.group[0] = '-';
                CHECK(shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK);
                SHELL_CHECK("a removal leaves an item in the stored Startup group that is not listed",
                            stored_items(&list.items[MONITOR], &own, &other, 0) == 1 && own == 1);
                /* Tags that are not understood: the group is not written. */
                model_start(r);
                CHECK(model_logon(r) == PORT_OK);
                startup_old_size = stored_group("Startup", startup_old) - 12;
                kept = startup_old_size;
                memcpy(startup_kept, startup_old, kept);
                recorded.group[0] = '-';
                CHECK(shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK);
                SHELL_CHECK("a stored group with tags that are not understood is left alone",
                            startup_old_size == kept && !memcmp(startup_kept, startup_old, kept));
                startup_old_size = 0;
            }
            model_start(r);
            CHECK(model_logon(r) == PORT_OK);
            model_add(1, shell_names[HELPER], "OTHER.EXE", r->install_dir);
            SHELL_CHECK("a person's item of the helper's name stays",
                        model_logon(r) == PORT_NO_CHANGE && model_has(1, shell_names[HELPER]) == 1);
            {
                static const char ours_there[] = "C:\\WINNT\\RDCHID\\SETUP.EXE /shellitems";
                static const char elsewhere[] = "D:\\TOOLS\\SETUP.EXE /shellitems";
                SHELL_CHECK("an undo takes a helper that the list does not name",
                            !model_unlisted(r, ours_there, NULL, PORT_OK));
                SHELL_CHECK("an undo without such a helper ends",
                            !model_unlisted(r, NULL, NULL, PORT_NO_CHANGE));
                SHELL_CHECK("an undo leaves a person's item of the helper's name",
                            model_unlisted(r, elsewhere, NULL, PORT_CONFLICT) == 1);
                SHELL_CHECK("an undo leaves both items of the helper's name where one is a person's",
                            model_unlisted(r, ours_there, elsewhere, PORT_CONFLICT) == 2 &&
                            model_unlisted(r, elsewhere, ours_there, PORT_CONFLICT) == 2);
                if (at)
                    init_fails = 1;
                else
                    startup_stored = 0;
                SHELL_CHECK("an undo leaves an item whose command it cannot read",
                            model_unlisted(r, ours_there, NULL, PORT_FAILURE) == 1);
                init_fails = 0;
            }
            startup_stored = 0;
        }
        fake_windows = windows;
        r->os = os;
    }

    /* A window that answers nothing: the run ends in time and connects to
     * nothing itself; its work waits for the next logon. */
    {
        struct dde d;
        int tried;
        model_start(r);
        connect_hung = 1;
        connects = 0;
        SHELL_CHECK("a Program Manager that does not answer is asked once",
                    !dde_open(&d) && connects == 1 && shell_unreachable);
        tried = connects;
        SHELL_CHECK("and is not tried again in this run", !dde_open(&d) && connects == tried);
        shell_unreachable = 0;
        SHELL_CHECK("the logon run waits for the next logon when it cannot connect",
                    model_logon(r) == PORT_DEFERRED && recorded.pending);
        shell_unreachable = 0;
        SHELL_CHECK("a run that schedules reports its items as not made",
                    shell_work(r, SCHEDULE_SHELL, 1, 0, 7) == PORT_FAILURE &&
                    has_record);
        shell_unreachable = 0;
        connect_hung = 0;
        SHELL_CHECK("and the next logon makes them", model_logon(r) == PORT_OK && connects);
    }

    /* A second run repairs the items of an installation that is complete. */
    {
        DWORD windows = fake_windows;
        unsigned at;
        fake_windows = 0x33033303UL;
        r->os = OS_NT351;
        model_start(r);
        model_refuses = "[AddItem";
        CHECK(model_logon(r) == PORT_FAILURE && !recorded.pending);
        SHELL_CHECK("a repair that is refused says so", real_shell_repair(r) == PORT_FAILURE && !recorded.pending);
        model_refuses = NULL;
        SHELL_CHECK("a repair makes the items that failed", real_shell_repair(r) == PORT_OK && model_finished());
        at = model_executes;
        SHELL_CHECK("a repair of items in order sends nothing",
                    real_shell_repair(r) == PORT_NO_CHANGE && model_executes == at);
        for (at = 0; at < model_count[0] && strcmp(model_item[0][at], shell_names[SETTINGS]); ++at)
            ;
        lstrcpyA(model_item[0][at], "Gone");
        strstr(model_row[0][at], "RDC WinHID Settings")[0] = 'x';
        SHELL_CHECK("a repair makes an item that is gone",
                    real_shell_repair(r) == PORT_OK && model_has(0, shell_names[SETTINGS]) == 1);
        for (at = 0; at < model_count[0] && strcmp(model_item[0][at], shell_names[REMOVE]); ++at)
            ;
        lstrcpyA(model_item[0][model_count[0]], model_item[0][at]);
        lstrcpyA(model_row[0][model_count[0]++], model_row[0][at]);
        model_refuses = "[DeleteItem";
        SHELL_CHECK("a double that stays is told", real_shell_repair(r) == PORT_FAILURE &&
                    model_has(0, shell_names[REMOVE]) == 2);
        model_refuses = NULL;
        (void)real_shell_repair(r);
        SHELL_CHECK("a repair takes one of two away", model_has(0, shell_names[REMOVE]) == 1);
        lstrcpyA(model_item[0][model_count[0]], shell_names[REMOVE]);
        for (at = 0; at < model_count[0] && strcmp(model_item[0][at], shell_names[REMOVE]); ++at)
            ;
        lstrcpyA(model_row[0][model_count[0]++], model_row[0][at]);
        model_add(0, shell_names[REMOVE], "mine.exe", r->install_dir);
        (void)real_shell_repair(r);
        SHELL_CHECK("a repair keeps another item of the name", model_has(0, shell_names[REMOVE]) == 3);
        progman_busy = 1;
        SHELL_CHECK("a repair beside an open dialog is not in order", real_shell_repair(r) == PORT_FAILURE);
        progman_busy = 0;
        model_start(r);
        SHELL_CHECK("a repair leaves waiting work to the logon",
                    real_shell_repair(r) == PORT_NO_CHANGE && !model_adds && recorded.pending);
        /* The list was lost, the group and an item are there. */
        model_start(r);
        recorded.created &= ~(1UL << PRODUCT);
        recorded.added = recorded.created;
        CHECK(model_logon(r) == PORT_OK && model_finished() && !(recorded.created & (1UL << PRODUCT)));
        SHELL_CHECK("a group that is there takes the items, and stays",
                    shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !has_record && !model_count[0]);
        model_start(r);
        CHECK(model_logon(r) == PORT_OK);
        recorded.created &= ~(1UL << SETTINGS);
        recorded.added = recorded.created;
        SHELL_CHECK("an item of Setup's own is listed again, not doubled",
                    real_shell_repair(r) == PORT_OK && model_finished() &&
                    (recorded.created & (1UL << SETTINGS)));
        fake_windows = windows;
        r->os = OS_NT35;
    }

    /* Upgraded to 3.51 later: the record names no backing for the group. */
    model_start(r);
    CHECK(model_logon(r) == PORT_OK);
    strcpy(recorded.group, "-");
    fake_windows = 0x33033303UL;
    r->os = OS_NT351;
    SHELL_CHECK("a group recorded on NT 3.50 stays without a conflict",
                shell_work(r, REMOVE_SHELL, 1, 0, 7) == PORT_OK && !has_record);
    model = 0;
    has_record = 0;
    lock_status = PORT_FAILURE;
}

int main(void)
{
    struct real_system r;
    struct setup_snapshot s, roundtrip;
    struct setup_object item = { OBJ_SHELL, "Start Menu\\RDC WinHID", "Read Me" };
    struct setup_object boot = { OBJ_SHELL, "Program Manager\\Startup", "RDC WinHID" };
    char target[MAX_PATH], args[MAX_PATH], cmd[SETUP_DATA], parsed[32], long_text[SETUP_DATA + 1];
    const char *rest;
    unsigned i;

    /* What failed is read even when a mutant crashes later. */
    setvbuf(stdout, NULL, _IONBF, 0);
    zero(&r, sizeof(r));
    lstrcpyA(r.install_dir, "C:\\WINNT\\RDCHID");
    if (!group_name(&item) || !group_name(&boot))
        return 1;
    lstrcpyA(item.name, "Start Menu\\..\\Desktop");
    if (group_name(&item))
        return 2;
    lstrcpyA(item.name, "Start Menu\\RDC WinHID");
    if (local_path("\\\\server\\file") || local_path("C:\\RDCHID\\..\\file") ||
        local_path("C:\\RDCHID\\file:stream") || local_path("C:\\RDCHID\\file.") ||
        local_path("C:\\RDCHID\\\\file") || !local_path("C:\\Program Files\\SETUP.EXE"))
        return 3;
    if (!snapshot(&s, SETUP_COMMAND, "README.TXT") || s.length != 11 ||
        !physical_command(&r, &item, &s, target, args) ||
        lstrcmpA(target, "C:\\WINNT\\RDCHID\\README.TXT") || *args ||
        !logical_command(&r, &item, target, args, &roundtrip) ||
        !same_command(&s, &roundtrip))
        return 4;
    if (logical_command(&r, &item, "C:\\Elsewhere\\README.TXT", "", &s))
        return 5;
    if (!make_command(cmd, sizeof(cmd), "C:\\Rescue Tools\\SETUP.EXE", "/uninstall") ||
        !snapshot(&s, SETUP_COMMAND, cmd) ||
        !physical_command(&r, &boot, &s, target, args) ||
        lstrcmpA(target, "C:\\Rescue Tools\\SETUP.EXE") || lstrcmpA(args, "/uninstall"))
        return 6;
    for (i = 0; i < sizeof(long_text) - 1; ++i)
        long_text[i] = 'A';
    long_text[i] = 0;
    if (snapshot(&s, SETUP_COMMAND, long_text))
        return 7;
    rest = column("\"Name, with comma\",next", parsed, sizeof(parsed));
    if (!rest || lstrcmpA(parsed, "Name, with comma") || lstrcmpA(rest, "next") ||
        column("\"unfinished", parsed, sizeof(parsed)))
        return 8;
    {
        /* Item writes make no shell request, so nothing can publish later. */
        struct setup_object folder = item;
        folder.value[0] = 0;
        CHECK(shell_settle(&r, &item) == PORT_OK && shell_settle(&r, &boot) == PORT_OK);
        CHECK(shell_settle(&r, &folder) == PORT_CONFLICT);
    }
    captured_replies();
    read_holds(&item);
    dde_writer();
    work_flow(&r);
    recorded_removal(&r);
    device_items(&r);
    settled_creates(&r);
    late_answers(&r);
    deferred_runs(&r);
    unread_groups(&r);
    device_commands(&r);
    explorer_links(&r);
    folder_contents();
    blank_links();
    torn_stages();
    continuations();
    printf("Shell helper failures: %u\n", failures);
    return failures != 0;
}
