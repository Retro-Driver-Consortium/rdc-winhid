/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The diagnostics and the touch host i2c.c links with, doing nothing. */
int hid_diag_i2c_refusal(struct rdch_refusal *r, u32 owner, i2c_handle bus, const char *path);
int hid_diag_i2c_bus_device(struct rdch_evidence *e, u32 owner, i2c_handle bus, const char *path);
int hid_diag_i2c_refusal(struct rdch_refusal *r, u32 owner, i2c_handle bus, const char *path)
{ (void)r; (void)owner; (void)bus; (void)path; return 0; }
int hid_diag_i2c_bus_device(struct rdch_evidence *e, u32 owner, i2c_handle bus, const char *path)
{ (void)e; (void)owner; (void)bus; (void)path; return 0; }
int hid_diag_i2c_publish_locked(struct rdch_evidence *e, u32 owner, u32 handle,
                                const char *path, struct rdch_i2c_publication *p)
{ (void)p; return hid_diag_i2c_bus_device(e, owner, handle, path); }
void hid_diag_i2c_firmware_detached(void);
struct hid_i2c_snapshot *hid_snap_i2c_new(const struct acpi_hidi2c *acpi,
    u32 owner, const char *path, unsigned address, unsigned reg, const u8 *hid,
    const u8 *report, unsigned declared, int status)
{
    (void)acpi; (void)owner; (void)path; (void)address; (void)reg;
    (void)hid; (void)report; (void)declared; (void)status;
    return NULL;
}

void hid_snap_i2c_bind(struct hid_i2c_snapshot *s, unsigned protocol, int report_id,
                       unsigned length, unsigned contacts, int fallback, int pen)
{
    (void)s; (void)protocol; (void)report_id; (void)length;
    (void)contacts; (void)fallback; (void)pen;
}
void hid_snap_i2c_refuse(struct hid_i2c_snapshot *s, unsigned step, unsigned reason,
                        u32 detail, u32 detail2)
{ (void)s; (void)step; (void)reason; (void)detail; (void)detail2; }
void hid_diag_i2c_finish(const struct rdch_evidence *e,
                         const struct rdch_i2c_publication *p)
{ (void)e; (void)p; }
struct hid_i2c_snapshot *hid_diag_i2c_stopped(int index)
{ (void)index; return NULL; }
void hid_snap_release(struct hid_i2c_snapshot *s) { (void)s; }
void hid_diag_i2c_firmware_detached(void) {}
void hid_diag_i2c_started(u32 owner, unsigned reason) { (void)owner; (void)reason; }
void hid_snap_controller(u32 owner, int claimed) { (void)owner; (void)claimed; }
void hid_snap_controllers_clear(void) {}
u32 hid_snap_i2c_pci(u32 owner) { (void)owner; return RDCH_UNKNOWN; }
void hid_snap_i2c_candidate(const struct acpi_hidi2c *a, const char *path,
                            u32 owner, unsigned addr, unsigned reg, unsigned reason)
{ (void)a; (void)path; (void)owner; (void)addr; (void)reg; (void)reason; }
void hid_snap_i2c_taken(const struct acpi_hidi2c *a, const char *path, u32 owner,
                        u32 pci, unsigned addr, unsigned reg, u32 irq)
{ (void)a; (void)path; (void)owner; (void)pci; (void)addr; (void)reg; (void)irq; }
void hid_snap_i2c_fallback(int index) { (void)index; }
void hid_snap_i2c_transfer(int index, const u8 *r, unsigned len, int status)
{ (void)index; (void)r; (void)len; (void)status; }
void hid_snap_i2c_touch_collection(int index, int pen) { (void)index; (void)pen; }
void hid_snap_i2c_deliver(int index, const u8 *r, unsigned len, int cal)
{ (void)index; (void)r; (void)len; (void)cal; }
int TouchHostEnabled(TOUCHHOST_READER reader, void *ctx)
{ (void)reader; (void)ctx; return 0; }
unsigned TouchHostSize(void) { return 0; }
void TouchHostLoadConfig(struct tw_config *cfg, TOUCHHOST_READER fn, void *ctx)
{ (void)cfg; (void)fn; (void)ctx; }
int TouchHostInit(void *state, const u8 *rd, int len, const struct tw_config *cfg,
                  TOUCHHOST_SINK sink, void *ctx, u8 *mode, int max, u8 *id)
{
    (void)state; (void)rd; (void)len; (void)cfg; (void)sink;
    (void)ctx; (void)mode; (void)max; (void)id;
    return 0;
}
int TouchHostReport(void *state, const u8 *rep, int len, tw_u32 now)
{ (void)state; (void)rep; (void)len; (void)now; return 0; }
void TouchHostTick(void *state, tw_u32 now) { (void)state; (void)now; }
void TouchHostReset(void *state) { (void)state; }
int TouchHostHasPen(const void *state) { (void)state; return 0; }
unsigned TouchHostScreenContacts(const void *state) { (void)state; return 0; }
int TouchHostReportId(const void *state, int screen)
{ (void)state; (void)screen; return -1; }
long vxd_touch_config(const char *name, long dflt, int *found)
{ (void)name; *found = 0; return dflt; }
int tw_stricmp(const char *a, const char *b)
{
    for (;;) {
        unsigned char x = (unsigned char)*a++;
        unsigned char y = (unsigned char)*b++;
        if (x >= 'A' && x <= 'Z') x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z') y += 'a' - 'A';
        if (x != y || !x) return x - y;
    }
}
