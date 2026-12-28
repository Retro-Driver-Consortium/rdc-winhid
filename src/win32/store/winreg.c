/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "winstore.h"

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
}

static int prefix(const char *text, const char *head)
{
    while (*head)
        if (lower(*text++) != lower(*head++))
            return 0;
    return 1;
}

static int terminal_server(const struct rdch_winapi *api)
{
    static const char product[] = "SYSTEM\\CurrentControlSet\\Control\\ProductOptions";
    static const char terminal[] = "Terminal Server";
    void *key;
    char suites[512];
    rdch_u32 type, len = sizeof(suites), i, first;
    unsigned err, closed;
    int found = 0;

    err = api->open_key(product, RDCH_WIN_QUERY, &key);
    if (err)
        return err == RDCH_WIN_NOT_FOUND || err == RDCH_WIN_PATH_NOT_FOUND ?
               0 : -1;
    err = api->query_value(key, "ProductSuite", &type, suites, &len);
    closed = api->close_key(key);
    if (closed)
        return -1;
    if (err)
        return err == RDCH_WIN_NOT_FOUND ? 0 : -1;
    if (type != RDCH_WIN_MULTI || len > sizeof(suites))
        return -1;
    if (!len)
        return 0;
    if (len < 2 || suites[len - 1] || suites[len - 2])
        return -1;
    if (len == 2)
        return 0;
    i = 0;
    while (i < len - 1) {
        first = i;
        while (suites[i])
            ++i;
        if (i == first)
            return -1;
        if (i - first == sizeof(terminal) - 1 && prefix(suites + first, terminal))
            found = 1;
        ++i;
    }
    return found;
}

int rdch_winreg_os(const struct rdch_winapi *api, struct rdch_reg_os *os)
{
    if (!api->version(&os->win9x, &os->major))
        return 0;
    os->terminal_server = !os->win9x && os->major == 4 ?
                          terminal_server(api) : 0;
    return 1;
}

int rdch_win_setup_name(const struct rdch_winapi *api, rdch_u32 identity, char name[35])
{
    static const char global[] = "Global\\";
    static const char base[] = "RdcHidCalSetup_";
    static const char hex[] = "0123456789ABCDEF";
    struct rdch_reg_os os;
    unsigned i, n = 0;

    if (!identity || !rdch_winreg_os(api, &os) || os.terminal_server < 0)
        return 0;
    if (!os.win9x && (os.major >= 5 || os.terminal_server == 1))
        for (i = 0; global[i]; ++i)
            name[n++] = global[i];
    for (i = 0; base[i]; ++i)
        name[n++] = base[i];
    for (i = 0; i < 8; ++i)
        name[n++] = hex[(identity >> (28 - 4 * i)) & 15];
    name[n] = 0;
    return 1;
}

static unsigned open_key(const struct rdch_winapi *api,
    const struct rdch_reg_path *path, rdch_u32 access, void **handle)
{
    static const char machine[] = "\\Registry\\Machine\\";
    static const char hklm[] = "HKLM\\";
    const char *key = path->key;

    if (!key || !*key)
        return RDCH_WIN_DENIED;
    if (prefix(key, machine))
        key += sizeof(machine) - 1;
    else if (prefix(key, hklm))
        key += sizeof(hklm) - 1;
    if (!*key || *key == '\\')
        return RDCH_WIN_DENIED;
    if (path->view != RDCH_REG_DEFAULT) {
        if (path->view != RDCH_REG_NATIVE64 || path->route != RDCH_REG_SERIAL ||
            !api->native64())
            return RDCH_WIN_DENIED;
        access |= RDCH_REG_NATIVE64;
    }
    return api->open_key(key, access, handle);
}

static const char *value_name(enum rdch_reg_value value)
{
    return value == RDCH_REG_BACKUP ? "TouchCalBackup" : "TouchCalData";
}

static enum rdch_reg_io read_value(void *context, const struct rdch_reg_path *path,
    enum rdch_reg_value value, rdch_u8 *buf, rdch_u32 capacity, rdch_u32 *len)
{
    const struct rdch_winapi *api = context;
    void *key;
    rdch_u32 type;
    unsigned err;

    if (open_key(api, path, RDCH_WIN_QUERY, &key))
        return RDCH_REG_IO_ERROR;
    *len = capacity;
    err = api->query_value(key, value_name(value), &type, buf, len);
    if (api->close_key(key))
        return RDCH_REG_IO_ERROR;
    if (err == RDCH_WIN_NOT_FOUND)
        return RDCH_REG_MISSING;
    if (err == RDCH_WIN_MORE_DATA)
        return RDCH_REG_BAD;
    if (err)
        return RDCH_REG_IO_ERROR;
    return type == RDCH_WIN_BINARY && *len <= capacity ? RDCH_REG_OK : RDCH_REG_BAD;
}

static enum rdch_reg_io set_value(void *context, const struct rdch_reg_path *path,
    enum rdch_reg_value value, const rdch_u8 *buf, rdch_u32 len)
{
    const struct rdch_winapi *api = context;
    void *key;
    unsigned err, closed;

    if (open_key(api, path, RDCH_WIN_SET, &key))
        return RDCH_REG_IO_ERROR;
    err = api->set_value(key, value_name(value), RDCH_WIN_BINARY, buf, len);
    closed = api->close_key(key);
    return err || closed ? RDCH_REG_IO_ERROR : RDCH_REG_OK;
}

static enum rdch_reg_io remove_value(void *context,
    const struct rdch_reg_path *path, enum rdch_reg_value value)
{
    const struct rdch_winapi *api = context;
    void *key;
    unsigned err;

    if (open_key(api, path, RDCH_WIN_SET, &key))
        return RDCH_REG_IO_ERROR;
    err = api->delete_value(key, value_name(value));
    if (api->close_key(key))
        return RDCH_REG_IO_ERROR;
    if (err == RDCH_WIN_NOT_FOUND)
        return RDCH_REG_MISSING;
    return err ? RDCH_REG_IO_ERROR : RDCH_REG_OK;
}

static enum rdch_reg_io flush(void *context, const struct rdch_reg_path *path)
{
    const struct rdch_winapi *api = context;
    void *key;
    unsigned err, closed;

    err = open_key(api, path, RDCH_WIN_QUERY, &key);
    if (err == RDCH_WIN_NOT_FOUND || err == RDCH_WIN_PATH_NOT_FOUND)
        return RDCH_REG_MISSING;
    if (err)
        return RDCH_REG_IO_ERROR;
    err = api->flush_key(key);
    closed = api->close_key(key);
    return err || closed ? RDCH_REG_IO_ERROR : RDCH_REG_OK;
}

static int open_mutex(void *context, const char *name, int nt, void **handle)
{
    const struct rdch_winapi *api = context;
    void *h;

    *handle = 0;
    if (api->open_mutex(name, nt, &h))
        return 0;
    if (nt && !api->validate_mutex(h)) {
        api->close(h);
        return 0;
    }
    *handle = h;
    return 1;
}

static enum rdch_reg_wait wait_mutex(void *context, void *handle, unsigned ms)
{
    const struct rdch_winapi *api = context;

    if (ms)
        return RDCH_REG_WAIT_ERROR;
    switch (api->wait(handle, ms)) {
    case 0: return RDCH_REG_OWNED;
    case RDCH_WIN_WAIT_ABANDONED: return RDCH_REG_ABANDONED;
    case RDCH_WIN_WAIT_TIMEOUT: return RDCH_REG_HELD;
    default: return RDCH_REG_WAIT_ERROR;
    }
}

static void release(void *context, void *handle)
{
    const struct rdch_winapi *api = context;

    api->release(handle);
}

static void close_mutex(void *context, void *handle)
{
    const struct rdch_winapi *api = context;

    api->close(handle);
}

const struct rdch_reg_ops rdch_winreg_ops = {
    read_value, set_value, remove_value, flush, open_mutex, wait_mutex,
    release, close_mutex
};

static const char *slot_name(unsigned slot)
{
    return slot ? RDCH_RECEIPT_SLOT1 : RDCH_RECEIPT_SLOT0;
}

static enum rdch_receipt_read receipt_read(void *context, unsigned slot,
                                          rdch_u8 *buf, unsigned *len)
{
    struct rdch_winreg_receipt *r = context;
    const char *name = slot_name(slot);
    rdch_u8 extended[256], *data = buf;
    void *key;
    rdch_u32 type, capacity = RDCH_RECEIPT_SIZE, size = capacity;
    unsigned err, i;

    if (open_key(r->api, &r->path, RDCH_WIN_QUERY, &key))
        return RDCH_RECEIPT_UNREADABLE;
    err = r->api->query_value(key, name, &type, data, &size);
    /* Overflow leaves the prefix undefined, but it may name a newer schema. */
    if (err == RDCH_WIN_MORE_DATA) {
        data = extended;
        capacity = sizeof(extended);
        size = capacity;
        err = r->api->query_value(key, name, &type, data, &size);
    }
    if (r->api->close_key(key))
        return RDCH_RECEIPT_UNREADABLE;
    if (err == RDCH_WIN_NOT_FOUND)
        return RDCH_RECEIPT_MISSING;
    if (err || type != RDCH_WIN_BINARY || size > capacity)
        return RDCH_RECEIPT_UNREADABLE;
    if (data == extended)
        for (i = 0; i < RDCH_RECEIPT_SIZE && i < size; ++i)
            buf[i] = extended[i];
    *len = (unsigned)size;
    return RDCH_RECEIPT_PRESENT;
}

static int receipt_write(void *context, unsigned slot, const rdch_u8 *buf,
                         unsigned len)
{
    struct rdch_winreg_receipt *r = context;
    void *key;
    unsigned err, closed;

    if (open_key(r->api, &r->path, RDCH_WIN_SET, &key))
        return 0;
    err = r->api->set_value(key, slot_name(slot), RDCH_WIN_BINARY, buf, len);
    closed = r->api->close_key(key);
    return !err && !closed;
}

static int receipt_flush(void *context, unsigned slot)
{
    struct rdch_winreg_receipt *r = context;

    (void)slot;
    return flush((void *)r->api, &r->path) == RDCH_REG_OK;
}

static int receipt_delete(void *context, unsigned slot)
{
    struct rdch_winreg_receipt *r = context;
    void *key;
    unsigned err, closed;

    if (open_key(r->api, &r->path, RDCH_WIN_SET, &key))
        return 0;
    err = r->api->delete_value(key, slot_name(slot));
    closed = r->api->close_key(key);
    return (!err || err == RDCH_WIN_NOT_FOUND) && !closed;
}

const struct rdch_receipt_io rdch_winreg_receipts = {
    receipt_read, receipt_write, receipt_flush, receipt_delete
};
