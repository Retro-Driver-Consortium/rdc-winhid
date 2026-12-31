/* smbtp.c - touchpads on the SMBus of Intel chipsets (i801 host, 00:1F.3 / 00:1F.4) that are
   PS/2 touchpads too: the PS/2 driver (ps2tp.c) finds them and asks this one to take over.
     Synaptics InterTouch (address 2Ch): RMI4 over SMBus (rmi_smbus.c of Linux): the version
     byte at FDh switches the pad to SMBus, RMI addresses go through a table of 8 entries
     (address, byte count, write flag) written with block writes to 80h + n; the command code
     of a read or write is the entry's number. A write's entry carries its byte count too. The page description table names the
     functions: F01 (device control, interrupt status), F11 or F12 (2D sensor: fingers), F30 /
     F3A (buttons). The interrupt status is polled.
     ELAN (address 15h, elan_i2c_smbus.c): hello packet A7h (55h x5), enable 20h, absolute mode,
     the range A0h, the resolution A4h; reports by block read A8h (report 5Dh: buttons and up
     to five fingers). Read when the pad's Host Notify arrives (the host's slave status is
     polled), every 10 ms while none has been seen yet.
   Fingers and buttons go to the gesture engine of ptp.c. When the pad stops answering it is
   given back to PS/2 by the caller (smbtp_active() drops to 0). */
#include "usb.h"
#include "pciraw.h"
#include "hidtrace.h"
#include "vxdhost.h"
#ifdef PKG_HID
#include "vxddiag.h"
#include "ps2aux.h"
#endif

/* RDCHID names its SMBus lines as record 0007, 8.1 does; the move-check
 * build keeps its own text. */
#ifdef PKG_HID
#define SMB_LOG_TAG "smb: "
#else
#define SMB_LOG_TAG "smbtp: "
#endif

/* RDCHID.VXD takes the stick behind F03 (record 0027, section 10): the other
 * builds of this file have no application time to wait in, or no room. */
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE) && !defined(S4_STATIC)
#define SMB_F03 1
#ifdef HID_LIVE
#include "vxdlive.h"
static u8 live_z[16];               /* the last pressure of each finger */
#endif
#include "smbf03.h"
#endif

/* i801 registers */
#define HSTSTS      0x00
#define HSTCNT      0x02
#define HSTCMD      0x03
#define HSTADD      0x04
#define HSTDAT0     0x05
#define HSTDAT1     0x06
#define BLKDAT      0x07
#define AUXCTL      0x0D
#define SLVSTS      0x10
#define NTFADD      0x14

#define ST_BUSY     0x01
#define ST_INTR     0x02
#define ST_DEVERR   0x04
#define ST_BUSERR   0x08
#define ST_FAILED   0x10
#define ST_INUSE    0x40
#define ST_BYTEDONE 0x80
#define ST_CLEAR    (ST_BYTEDONE | ST_FAILED | ST_BUSERR | ST_DEVERR | ST_INTR)

#define CNT_BYTE    0x04
#define CNT_BDATA   0x08
#define CNT_BLOCK   0x14
#define CNT_START   0x40

#define T_SYN       1
#define T_ELAN      2

static u16 smb;                     /* I/O base, 0: no host */
static u32 smb_bdf;
static u8 kind, addr;
static struct ptp *pad;
static u32 errors, last_ms, nfy_ms;
#ifdef SMB_F03
static void f03_ask(void);
#endif
static int rmi_btn;             /* RMI button level, kept between polls */
static int rmi_resample;        /* the level is unknown since a reset: read it each poll */
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
static int recover_due;         /* the input event left the recovery to Appy */
/* A start is setting the pad up: no poll may put a transaction between its own.
   The recovery and the F03 set-up need no mark: they run in the Appy poll under
   the pointer lock, which the input event takes too. */
static volatile u8 starting;
#endif
#ifdef SMB_F03
static SMBF03 f03;
static int f03_contacts;        /* fingers in the last report */
static u32 f03_loc, f03_pci;     /* where the inventory row belongs */
static int f03_listed;
#endif
static u8 nfy_seen;
#ifdef PKG_HID
static int smb_diag_setup, smb_detected, f03_present;
static unsigned smb_diag_reason;
static u32 smb_diag_status, smb_diag_wait, smb_diag_limit;
#endif

/* RMI4 */
static struct { u16 addr; u8 cnt, wr; } map[8];
static int map_next;
static u16 f01_ctl, f01_data;
static int nirq;                    /* interrupt sources in all */
static u8 irq_bytes;
static u32 sensor_irq, button_irq, f01_irq;
static u8 is_f12;
static u16 sens_data;               /* address of the finger data */
static u16 sens_len;
static u16 f11_fstate;              /* F11: bytes of finger states before the positions */
static int nfingers;
static u16 btn_data;
static u8 btn_len, btn_mask[2], gpio_count;
static u8 btn_low;              /* pins that read pressed at the set-up: no buttons until they read released */
static u8 sensor_resync;        /* a status went unseen: read the device status and the sensor once */
static u8 pad_reset;            /* F01 says that the pad reset itself: the set-up is due */
/* Set-ups for such a reset since F01 last read configured. A pad that says it after
   each one is served as it is. */
#define PAD_RESETS 3
static u8 pad_resets;
static u8 pad_levels;           /* such a pad is served from its levels, read at every poll */
static u8 btn_bad;              /* the button levels cannot be read ... */
static u32 btn_bad_ms;          /* ... since then */
#define BTN_KEEP_MS 4000        /* a button that was down stays so for this long */
static u8 btn_unread;           /* a held host kept the buttons of a start from being read: tries left */
#ifdef SMB_F03
static u32 f03_bit;             /* F03's interrupt, also while the stick is off */
static u8 f03_again, f03_tries; /* a set-up that lost a transfer waits for another try */
static u32 f03_failed_ms;       /* when it ended */
static u32 f03_read_ms;         /* the last interrupt status that was read */
static u8 f03_owed;             /* the stick's buffers may hold bytes no interrupt tells of */
#endif
static u8 btn_one;              /* F3A: the pad has one button of its own, at any of GPIOs 0 to 2 */
static u8 btn_exist;            /* F3A: which of those GPIOs exist */
static u8 click_high;           /* F30 clickpad: GPIOs 3 to 5 that are its button */
static u8 click_unread;         /* tries left to read which it is */
static u8 f03_irq_on;           /* F01 has the stick's interrupt on since the pad's set-up */
/* Trackpoint buttons wired to the pad (record 0027, section 9): the PS/2 identify
   says so, and they are GPIOs 3 to 5 of F30 / F3A, as the NT decoder takes them. */
extern int ps2tp_stick_buttons(void);
extern int ps2tp_clickpad(void);
static u8 stick_wired, stick_map;   /* the identify's word; the GPIOs that are such buttons */
static u8 stick_unread;             /* tries left to read which they are */
static u16 gpio_query, gpio_ctl;
static u8 gpio_fn;
static s32 rmax_x, rmax_y;
static u32 rum_x, rum_y;            /* sensor size in micrometres, 0 unknown */

/* ELAN */
static s32 emax_x, emax_y;

/* ---------------------------------------------------------------- i801 host */

extern int plat_smbus_allowed(u32 bdf, u16 port);

/* The last RMI transfer that failed, for the log and the report: the register, where it
   failed and the host's status. A transaction sent to the pad sets pad_touched: from then
   on the pad may have left PS/2 (see smbtp_reached). */
#define RMI_AT_MAP      1       /* the mapping table entry */
#define RMI_AT_DATA     2       /* the data block */
#define RMI_AT_VERSION  3       /* the version byte at FDh */
static struct { u16 reg; u8 at, wr, status; } rmi_fail;
static u8 host_st;              /* the host status of the last transaction */
static u8 host_busy;            /* the poll under way met a host that another owner holds */
static u8 host_refused;         /* the last transfer has not run for that reason */
static u8 pad_touched, rmi_in_setup, rmi_poll_notes;

static void rmi_fail_log(void)
{
    if (!rmi_fail.at) return;
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "RMI4 %s of %04x failed at the %s, host status %02x\n",
            rmi_fail.wr ? "write" : "read", rmi_fail.reg,
            rmi_fail.at == RMI_AT_MAP ? "mapping entry" : rmi_fail.at == RMI_AT_DATA ? "data block" : "version byte",
            rmi_fail.status));
}

static void rmi_failed(u16 reg, u8 at, u8 wr)
{
    rmi_fail.reg = reg;
    rmi_fail.at = at;
    rmi_fail.wr = wr;
    rmi_fail.status = host_st;
#ifdef SMB_F03
    RmiF03Hush(&f03.Port);          /* the stick is asked nothing on a failing bus */
#endif
    if (rmi_in_setup) rmi_fail_log();
}

#ifdef PKG_HID
/* into the report's RMI4 queries: operation 3, the register, then where, write, status */
static void rmi_fail_report(void)
{
    u8 d[3];
    if (!rmi_fail.at) return;
    d[0] = rmi_fail.at;
    d[1] = rmi_fail.wr;
    d[2] = rmi_fail.status;
    hid_diag_query(HID_SMB_DIAG, 3, rmi_fail.reg, d, 3);
}
#endif

/* The host is the chipset's own, at 00:1f.3 or 00:1f.4, where the platform
   allows its ports. Nothing is searched for on it: the only address written is
   the one the PS/2 pad itself named (InterTouch 2Ch, ELAN 15h), and, as
   rmi_smbus.c does, a Synaptics pad gets its first write only after the version
   byte there read 2 or 3. */
static int host_find(void)
{
    static const u8 fns[2] = { 3, 4 };
    int i;
    for (i = 0; i < 2; i++) {
        struct pcidev p;
        u32 bar;
        u8 hc;
        if (pci_fill(&p, 0, 31, fns[i]) || p.vendor != 0x8086 || p.cls != 0x0C || p.sub != 0x05) continue;
        bar = pci_rd32(0, 31, fns[i], 0x20);
        if (!(bar & 1) || (bar & 0xFFFF0000UL) || !(bar & 0xFFE0) ||
            !plat_smbus_allowed(PCI_BDF(&p), (u16)(bar & 0xFFE0))) {
#ifdef PKG_HID
            hid_snap_smb_inventory(RDCH_SN_INV_SMB_CONTROLLER, PCI_BDF(&p),
                ((u32)p.device << 16) | p.vendor, 0xffffU, RDCH_SN_INV_NOT_TAKEN,
                RDCH_REASON_SMBUS_NO_HOST, NULL);
#endif
            continue;
        }
        hc = pci_rd8(0, 31, fns[i], 0x40);
#ifdef PKG_HID
        {
            struct rdch_evidence *ev = hid_diag_probe(HID_SMB_DIAG);
            ev->pci_loc = PCI_BDF(&p);
            ev->pci_id = ((u32)p.device << 16) | p.vendor;
            hid_diag_controller(HID_SMB_DIAG, 1, hc);
            hid_snap_smb_inventory(RDCH_SN_INV_SMB_CONTROLLER, ev->pci_loc, ev->pci_id,
                0xffffU, hc & 4 ? RDCH_SN_INV_NOT_TAKEN : RDCH_SN_INV_TAKEN,
                hc & 4 ? RDCH_REASON_SMBUS_NO_HOST : 0, NULL);
        }
#endif
        if (hc & 4) continue;                       /* I2C mode: not SMBus */
#ifdef S4_STATIC
        /* The static route uses firmware-enabled I/O and leaves PCI state alone. */
        if (!(hc & 1)) continue;
#else
        pci_enable(&p, 0, 1, 0);
        if (!(hc & 1)) pci_wr8(0, 31, fns[i], 0x40, (u8)(hc | 1));
#endif
        smb = (u16)(bar & 0xFFE0);
        smb_bdf = PCI_BDF(&p);
        HID_LOG_DEBUG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "SMBus host 00:1f.%u at %04x\n", fns[i], smb));
        return 0;
    }
    return -1;
}

/* the semaphore (reading the status sets INUSE) and an idle host; -1 when someone else has it */
static int host_get(void)
{
#ifndef S4_STATIC
    static int inuse_seen;          /* looks in a row that found it held */
    static u32 inuse_since;         /* when the first of them was */
#endif
    u8 st = inb((u16)(smb + HSTSTS));
    u32 t0;
    unsigned polls = 600;
    host_refused = 0;
    host_st = st;
    /* The semaphore is another owner's: fail. One found held at 50 looks in a
       row and for a whole second is taken for stale, left by firmware that
       never releases it; without that the pad stayed dead. */
#ifdef PKG_HID
    hid_diag_controller(HID_SMB_DIAG, 0, st);
#endif
#ifdef S4_STATIC
    if (st & ST_INUSE) return -1;
#else
    if (st & ST_INUSE) {
        if (!inuse_seen) inuse_since = plat_ms();
        if (inuse_seen < 50) ++inuse_seen;
        if (inuse_seen < 50 || plat_ms() - inuse_since < 1000) {
            host_busy = host_refused = 1;
#ifdef PKG_HID
            smb_diag_reason = RDCH_REASON_SMBUS_FIRMWARE;
            smb_diag_status = st;
#endif
            return -1;
        }
    }
    inuse_seen = 0;
#endif
    t0 = plat_ms();
    while ((host_st = inb((u16)(smb + HSTSTS))) & ST_BUSY) {
        /* VMM time can stand still with interrupts masked and no calibrated TSC:
           the count of polls ends the wait then. */
        if (plat_ms() - t0 > 5 || !--polls) {
            outb((u16)(smb + HSTSTS), ST_INUSE);
#ifdef PKG_HID
            smb_diag_wait += plat_ms() - t0;
            smb_diag_limit += 5;
#endif
            return -1;
        }
        plat_udelay(10);
    }
    outb((u16)(smb + HSTSTS), ST_CLEAR);
    return 0;
}

static void host_put(void)
{
    outb((u16)(smb + HSTSTS), (u8)(ST_CLEAR | ST_INUSE));
}

static int host_run(u8 cnt)
{
    u32 t0 = plat_ms();
    u8 st;
    unsigned polls = 3100;
    pad_touched = 1;
    outb((u16)(smb + HSTCNT), (u8)(cnt | CNT_START));
    for (;;) {
        st = inb((u16)(smb + HSTSTS));
        host_st = st;
#ifdef PKG_HID
        hid_diag_controller(HID_SMB_DIAG, 0, st);
#endif
        if (st & (ST_INTR | ST_DEVERR | ST_BUSERR | ST_FAILED)) break;
        if (plat_ms() - t0 > 30 || !--polls) {
            outb((u16)(smb + HSTCNT), 0x02);      /* kill */
            plat_udelay(100);
            outb((u16)(smb + HSTCNT), 0);
#ifdef PKG_HID
            smb_diag_wait += plat_ms() - t0;
            smb_diag_limit += 30;
            smb_diag_status = st;
#endif
            return -1;
        }
        plat_udelay(10);
    }
#ifdef PKG_HID
    if (st & (ST_DEVERR | ST_BUSERR | ST_FAILED)) {
        smb_diag_wait += plat_ms() - t0;
        smb_diag_limit += 30;
        smb_diag_status = st;
    }
#endif
    return (st & (ST_DEVERR | ST_BUSERR | ST_FAILED)) ? -1 : 0;
}

/* SMBus block read / write with the 32-byte buffer; the count read, -1 */
static int smb_block(u8 a, u8 c, u8 *buf, int len, int rd)
{
    int i, n = len;
#ifdef S4_STATIC
    u8 saved_aux;
#endif
    if (host_get()) return -1;
#ifdef S4_STATIC
    saved_aux = inb((u16)(smb + AUXCTL));
    outb((u16)(smb + AUXCTL), (u8)((saved_aux & ~1) | 2));
#else
    outb((u16)(smb + AUXCTL), (u8)((inb((u16)(smb + AUXCTL)) & ~1) | 2));      /* E32B, no PEC */
#endif
    outb((u16)(smb + HSTADD), (u8)((a << 1) | (rd ? 1 : 0)));
    outb((u16)(smb + HSTCMD), c);
    if (!rd) {
        outb((u16)(smb + HSTDAT0), (u8)len);
        (void)inb((u16)(smb + HSTCNT));            /* buffer index to 0 */
        for (i = 0; i < len; i++) outb((u16)(smb + BLKDAT), buf[i]);
    }
    if (host_run(CNT_BLOCK)) {
        n = -1;
    } else if (rd) {
        n = inb((u16)(smb + HSTDAT0));
        if (n < 1 || n > 32) {
            n = -1;
        } else {
            (void)inb((u16)(smb + HSTCNT));
            for (i = 0; i < n; i++) {
                u8 b = inb((u16)(smb + BLKDAT));
                if (i < len) buf[i] = b;
            }
        }
    }
#ifdef S4_STATIC
    outb((u16)(smb + AUXCTL), saved_aux);
#else
    outb((u16)(smb + AUXCTL), (u8)(inb((u16)(smb + AUXCTL)) & ~2));
#endif
    host_put();
#ifdef PKG_HID
    if (smb_diag_setup && kind == T_ELAN && rd && n > 0)
        hid_diag_query(HID_SMB_DIAG, 1, c, buf, n < len ? n : len);
#endif
    return n;
}

static int smb_read_byte(u8 a, u8 c)
{
    int v = -1;
    if (host_get()) return -1;
    outb((u16)(smb + HSTADD), (u8)((a << 1) | 1));
    outb((u16)(smb + HSTCMD), c);
    if (!host_run(CNT_BDATA)) v = inb((u16)(smb + HSTDAT0));
    host_put();
    return v;
}

static int smb_send_byte(u8 a, u8 c)
{
    int r;
    if (host_get()) return -1;
    outb((u16)(smb + HSTADD), (u8)(a << 1));
    outb((u16)(smb + HSTCMD), c);
    r = host_run(CNT_BYTE);
    host_put();
    return r;
}

/* A Host Notify of our address since the last look. The host holds one
   notification at a time, and this driver is the only one that answers it
   (the platform grants it the host): one from another address is cleared too,
   or it would keep the pad's own from being seen. The static route shares the
   host and leaves it. */
static int notified(void)
{
    u8 st = inb((u16)(smb + SLVSTS)), na;
    if (!(st & 1)) return 0;
    na = inb((u16)(smb + NTFADD));
#ifdef S4_STATIC
    /* Acknowledge only our own notification, and only while holding the
       host semaphore, so a foreign agent's pending notify stays intact. */
    if ((na >> 1) != addr || host_get()) return 0;
#endif
#ifdef PKG_HID
    hid_diag_controller(HID_SMB_DIAG, 2, ((u32)na << 8) | st);
#endif
    outb((u16)(smb + SLVSTS), 1);
#ifdef S4_STATIC
    host_put();
#endif
    return (na >> 1) == addr;
}

/* ---------------------------------------------------------------- RMI4 over SMBus */

static int rmi_cmd(u16 ra, int cnt, int wr)
{
    int i;
    u8 e[4];
    for (i = 0; i < 8; i++)
        if (map[i].addr == ra && map[i].wr == (u8)wr && map[i].cnt == (u8)cnt) return i;
    i = map_next;
    map_next = (map_next + 1) & 7;
    e[0] = (u8)ra;
    e[1] = (u8)(ra >> 8);
    e[2] = (u8)cnt;                 /* rmi_smbus.c: reads and writes alike */
    e[3] = (u8)(wr ? 1 : 0);
    if (smb_block(addr, (u8)(0x80 + i), e, 4, 0) < 0) {
        map[i].addr = 0xFFFF;
        return -1;
    }
    map[i].addr = ra;
    map[i].cnt = (u8)cnt;
    map[i].wr = (u8)wr;
    return i;
}

/* What a set-up reads tells the same each time: one lost read does not cost the pad, or
   its buttons for the session. */
static int rmi_read_once(u16 ra, u8 *buf, int len);

static int rmi_read(u16 ra, u8 *buf, int len)
{
    int tries = rmi_in_setup ? 3 : 1;
    while (rmi_read_once(ra, buf, len))
        if (host_refused || !--tries) return -1;
    return 0;
}

static int rmi_read_once(u16 ra, u8 *buf, int len)
{
    while (len > 0) {
        int n = len > 32 ? 32 : len, c = rmi_cmd(ra, n, 0);
        if (c < 0) {
            rmi_failed(ra, RMI_AT_MAP, 0);
            return -1;
        }
        if (smb_block(addr, (u8)c, buf, n, 1) != n) {
            rmi_failed(ra, RMI_AT_DATA, 0);
            return -1;
        }
#ifdef PKG_HID
        if (smb_diag_setup) hid_diag_query(HID_SMB_DIAG, 2, ra, buf, n);
#endif
        ra = (u16)(ra + n);
        buf += n;
        len -= n;
    }
    return 0;
}

static int rmi_write(u16 ra, const u8 *buf, int len)
{
    int c;
    u8 t[32];
    if (len < 1 || len > 32) return -1;
    c = rmi_cmd(ra, len, 1);
    if (c < 0) {
        rmi_failed(ra, RMI_AT_MAP, 1);
        return -1;
    }
    memcpy(t, buf, (u32)len);
    if (smb_block(addr, (u8)c, t, len, 0) < 0) {
        rmi_failed(ra, RMI_AT_DATA, 1);
        return -1;
    }
    return 0;
}

/* RMI register descriptor (F12): the present registers' sizes and subpackets */
struct rdesc {
    int n;
    u8 reg[16];
    u16 size[16];
    u32 sub[16];
};

static int rmi_desc(u16 ra, struct rdesc *d)
{
    u8 ps, buf[35], st[96];
    int i, b, off = 0, po = 1, ss, map_off = 0, k;
    u8 present[256 / 8];
    memset(d, 0, sizeof(*d));
    memset(present, 0, sizeof(present));
    if (rmi_read(ra, &ps, 1) || ps < 1 || ps > 35) return -1;
    if (rmi_read((u16)(ra + 1), buf, ps)) return -1;
    if (buf[0] == 0) {
        if (ps < 3) return -1;
        po = 3;
        ss = buf[1] | (buf[2] << 8);
    } else {
        ss = buf[0];
    }
    if (ss > (int)sizeof(st)) ss = sizeof(st);
    for (i = po; i < ps; i++)
        for (b = 0; b < 8; b++, map_off++)
            if ((buf[i] & (1 << b)) && map_off < 256) present[map_off / 8] |= (u8)(1 << (map_off % 8));
    if (rmi_read((u16)(ra + 2), st, ss)) return -1;
    /* an entry that ends with the block is none, and neither is what is behind it */
    for (k = 0; k < 256 && d->n < 16; k++) {
        int rs;
        u32 sub = 0;
        if (!(present[k / 8] & (1 << (k % 8)))) continue;
        if (off >= ss) break;
        rs = st[off++];
        if (rs == 0) {
            if (off + 1 >= ss) break;
            rs = st[off] | (st[off + 1] << 8);
            off += 2;
            if (rs == 0) {
                if (off + 3 >= ss || st[off + 2] || st[off + 3]) break;     /* 64 KB or more */
                rs = (int)(st[off] | (st[off + 1] << 8) | ((u32)st[off + 2] << 16));
                off += 4;
            }
        }
        if (off >= ss) break;
        map_off = 0;
        while (off < ss) {
            for (b = 0; b < 7; b++, map_off++)
                if ((st[off] & (1 << b)) && map_off < 32) sub |= 1UL << map_off;
            if (!(st[off++] & 0x80)) break;
        }
        if (st[off - 1] & 0x80) break;
        d->reg[d->n] = (u8)k;
        d->size[d->n] = (u16)rs;
        d->sub[d->n] = sub;
        d->n++;
    }
    return 0;
}

/* byte offset of register 'reg' in a block read of the registers (the sizes of the present
   registers before it), its index in *idx (registers are addressed by index); -1 absent */
static int desc_off(const struct rdesc *d, int reg, int *idx)
{
    int i, off = 0;
    for (i = 0; i < d->n; i++) {
        if (d->reg[i] == reg) {
            if (idx) *idx = i;
            return off;
        }
        off += d->size[i];
    }
    return -1;
}

static int bitcount(u32 v)
{
    int n = 0;
    while (v) {
        n += (int)(v & 1);
        v >>= 1;
    }
    return n;
}

static int f12_setup(u16 qb, u16 cb_, u16 db)
{
    struct rdesc q, c, d;
    u8 q0, buf[32];
    int i, o, off;
    if (rmi_read(qb, &q0, 1) || !(q0 & 1)) return -1;
    if (rmi_desc((u16)(qb + 1), &q) || rmi_desc((u16)(qb + 4), &c) || rmi_desc((u16)(qb + 7), &d)) return -1;
    rmax_x = rmax_y = 0;
    rum_x = rum_y = 0;
    /* control 8, sensor tuning: maxima, electrode pitch (1/4096 mm), receivers / transmitters */
    if (desc_off(&c, 8, &i) >= 0 && c.size[i] >= 4 && (c.sub[i] & 1) &&
        !rmi_read((u16)(cb_ + i), buf, c.size[i] > 32 ? 32 : c.size[i])) {
        u32 px = 0, py = 0;
        rmax_x = buf[0] | (buf[1] << 8);
        rmax_y = buf[2] | (buf[3] << 8);
        o = 4;
        if ((c.sub[i] & 2) && o + 4 <= c.size[i] && o + 4 <= 32) {
            px = buf[o] | (buf[o + 1] << 8);
            py = buf[o + 2] | (buf[o + 3] << 8);
            o += 4;
        }
        if ((c.sub[i] & 4)) o += 4;
        if ((c.sub[i] & 8) && o + 2 <= c.size[i] && o + 2 <= 32) {
            rum_x = px * buf[o] * 1000UL >> 12;
            rum_y = py * buf[o + 1] * 1000UL >> 12;
        }
    }
    off = desc_off(&d, 1, &i);
    /* rmi_poll's buffer, and one finger at least */
    if (off < 0 || off > 96 - 8 || d.size[i] < 8) return -1;
    nfingers = bitcount(d.sub[i]);
    if (nfingers < 1) nfingers = 1;
    if (nfingers > 10) nfingers = 10;
    while (nfingers > 1 && (off + nfingers * 8 > 96 || nfingers * 8 > d.size[i])) nfingers--;
    sens_data = db;
    sens_len = (u16)(off + nfingers * 8);
    f11_fstate = (u16)off;                  /* F12: where data1 starts */
    is_f12 = 1;
    return rmax_x > 0 && rmax_y > 0 ? 0 : -1;
}

static int f11_setup(u16 qb, u16 cb_, u16 db)
{
    u8 q[6], c[4];
    if (rmi_read(qb, q, 6)) return -1;
    if (!(q[1] & 0x10)) return -1;          /* no absolute data */
    nfingers = (q[1] & 7) == 5 ? 10 : (q[1] & 7) + 1;
    if (rmi_read((u16)(cb_ + 6), c, 4)) return -1;
    rmax_x = c[0] | ((c[1] & 0x0F) << 8);
    rmax_y = c[2] | ((c[3] & 0x0F) << 8);
    f11_fstate = (u16)((nfingers + 3) / 4);
    sens_data = db;
    sens_len = (u16)(f11_fstate + 5 * nfingers);
    is_f12 = 0;
    return rmax_x > 0 && rmax_y > 0 ? 0 : -1;
}

/* Which of GPIOs 0 to 5 the button function lists as input buttons (nt/smbtp.c, RmiGpio);
   -1 when a read failed. */
static int rmi_stick_map(void)
{
    u8 q[2], dir, btn = 0xFF, exist = 0xFF, m = 0;
    int i, count, regs;
    u16 a;
    if (rmi_read(gpio_query, q, gpio_fn == 0x30 ? 2 : 1)) return -1;
    if (gpio_fn == 0x30 && !(q[0] & 0x08)) return 0;                /* no GPIOs */
    count = gpio_fn == 0x30 ? (q[1] & 0x1F) : (q[0] & 0x7F);
    regs = (count + 7) / 8;
    if (regs < 1 || regs > 4) return 0;
    if (gpio_fn == 0x30) {
        a = gpio_ctl;
        if (q[0] & 0x04) a = (u16)(a + regs);                       /* control 0: GPIO and LED */
        a++;                                                        /* control 1 */
        if (rmi_read(a, &dir, 1) || rmi_read((u16)(a + regs), &btn, 1)) return -1;
    } else {
        if (rmi_read((u16)(gpio_query + 1), &exist, 1) || rmi_read((u16)(gpio_ctl + 1), &dir, 1)) return -1;
    }
    for (i = 0; i < 6 && i < count; i++)
        if (!(dir & (1 << i)) && (btn & exist & (1 << i))) m |= (u8)(1 << i);
    return m;
}

/* A clickpad with no trackpoint buttons wired may have its one button on
   GPIOs 3 to 5 (nt/smbtp.c, RmiGpio): the first of those the list names as
   inputs is the click, and pins 0 to 2 are read as it is. */
static int rmi_click_wanted(void)
{
    return btn_len && gpio_fn == 0x30 && gpio_count > 3 && !stick_wired && ps2tp_clickpad();
}

/* A failed read leaves the click where it was, and is made again. */
static void rmi_click_map(void)
{
    int m = rmi_stick_map();
    if (m < 0) {
        if (!click_unread) click_unread = 20;
        else if (!host_refused) click_unread--;
        return;
    }
    click_unread = 0;
    click_high = m > 0 && !(m & 7) ? (u8)(m & -m) : 0;
}

/* The button function: how many GPIOs, and on F3A which of them exist. A GPIO count of
   zero leaves btn_len 0. */
static int rmi_btn_query(void)
{
    u8 q[2];
    int nb;
    if (rmi_read(gpio_query, q, 2)) return -1;
    nb = gpio_fn == 0x30 ? (q[1] & 0x1F) : (q[0] & 0x7F);
    if (nb > 16) nb = 16;
    gpio_count = (u8)nb;
    btn_len = (u8)((nb + 7) / 8);
    if (nb && gpio_fn == 0x3A) {        /* q[1]: the GPIOs that exist */
        u8 x = (u8)(q[1] & 7);
        btn_exist = x;
        btn_one = x && !(x & (x - 1));
    }
    return 0;
}

/* A button is a GPIO that exists and is an input (rmi_f3a.c): outputs beside
   the one button do not make a second. The levels still pick the pins
   that report: the host drives no F3A output, so none of them changes, and
   a narrower mask on a wrong direction bit would lose a button. */
static int rmi_btn_dir(void)
{
    u8 dir, x;
    if (!btn_len || gpio_fn != 0x3A || btn_one) return 0;
    if (rmi_read((u16)(gpio_ctl + 1), &dir, 1)) return -1;
    x = (u8)(btn_exist & ~dir);
    btn_one = x && !(x & (x - 1));
    return 0;
}

static int rmi_setup_pad(void);

static int rmi_setup(void)
{
    int r;
    host_busy = 0;
    rmi_in_setup = 1;
    rmi_fail.at = 0;
    r = rmi_setup_pad();
    rmi_in_setup = 0;
    return r;
}

/* The bound of a set-up's time, which the keyboard shares with it at a start:
   the page walk is at most 4 pages of 39 entries, each a mapping write and a
   read at most, every transfer ends within 5 ms of waiting for the host and
   30 ms of its own, by the clock or by the count of polls, and the third failed
   try of one ends the walk. There is no budget over the whole: a pad that answered
   every transfer near its limit would hold the keyboard for seconds. A total
   limit would give up on a slow pad that works, so there is none. */
static int rmi_setup_pad(void)
{
    int page, sensor = 0, i;
    u8 e[6], ctl, en[4];
    int v = smb_read_byte(addr, 0xFD);
    if (v < 0) {
        rmi_failed(0x00FD, RMI_AT_VERSION, 0);
        /* The host's device error, not our own time limit: the read was not
           acknowledged, so it switched nothing and the pad needs no reset.
           Any other end is unknown and keeps the reset. */
        if ((host_st & (ST_DEVERR | ST_BUSERR | ST_FAILED)) == ST_DEVERR) pad_touched = 0;
    }
#ifdef PKG_HID
    if (v >= 0) {
        u8 version = (u8)v;
        struct rdch_evidence *ev = hid_diag_probe(HID_SMB_DIAG);
        ev->protocol = RDCH_PROTOCOL_RMI4_SMBUS;
        ev->fw1 = (u32)v;
        strlcpy(ev->model, "Synaptics RMI4", sizeof(ev->model));
        if (smb_diag_setup) hid_diag_query(HID_SMB_DIAG, 1, 0xFD, &version, 1);
    }
#endif
    if (v < 1 || v > 2) {
        HID_LOG_DEBUG(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER SMB_LOG_TAG "an unknown RMI SMBus version\n"));
        return -1;
    }
#ifdef PKG_HID
    smb_detected = 1;
#endif
    for (i = 0; i < 8; i++) map[i].addr = 0xFFFF;
    map_next = 0;
    nirq = 0;
    f01_ctl = 0;
    sensor_irq = button_irq = f01_irq = 0;
    btn_len = 0;
    btn_one = 0;
    btn_unread = 0;
    f03_irq_on = 0;
    for (page = 0; page < 4; page++) {
        u16 base = (u16)(page << 8);
        int found = 0, a;
        for (a = 0xE9; a >= 0x05; a -= 6) {
            u32 bits;
            int cnt;
            if (rmi_read((u16)(base + a), e, 6)) return -1;
            if (e[5] == 0 || e[5] == 0xFF) break;
            found = 1;
            cnt = e[4] & 7;
            bits = cnt ? ((1UL << cnt) - 1) << nirq : 0;
            switch (e[5]) {
#ifdef PKG_HID
            case 0x03:
                f03_present = 1;
#ifdef SMB_F03
                SmbF03Found(&f03, (u16)(base + e[0]), (u16)(base + e[3]), bits);
                f03_bit = bits;
                f03_again = f03_tries = 0;
#ifdef WIN9X
                hid_status_stick_lost(HID_SMB_DIAG);    /* closed again until it is set up */
#endif
#endif
                break;
#endif
            case 0x01:
                f01_ctl = (u16)(base + e[2]);
                f01_data = (u16)(base + e[3]);
                f01_irq = bits;
                break;
            case 0x11:
                if (!sensor && !f11_setup((u16)(base + e[0]), (u16)(base + e[2]), (u16)(base + e[3]))) {
                    sensor = 0x11;
                    sensor_irq = bits;
                }
                if (!sensor && host_refused) return -1;
                break;
            case 0x12:
                if (!sensor && !f12_setup((u16)(base + e[0]), (u16)(base + e[2]), (u16)(base + e[3]))) {
                    sensor = 0x12;
                    sensor_irq = bits;
                }
                if (!sensor && host_refused) return -1;
                break;
            case 0x30:
            case 0x3A:
                if (!btn_len && !btn_unread) {
                    btn_data = (u16)(base + e[3]);
                    gpio_query = (u16)(base + e[0]);
                    gpio_ctl = (u16)(base + e[2]);
                    gpio_fn = e[5];
                    /* a failed read: no buttons; one that has not run: read later; a pad
                       that is set up again: those it had */
                    if (rmi_btn_query() && (host_refused || pad)) btn_unread = 20;
                    if (btn_len || btn_unread) button_irq = bits;
                }
                break;
            }
            nirq += cnt;
        }
        if (!found) break;
    }
    if (!f01_ctl || !sensor) {
#ifdef PKG_HID
        if (f01_ctl && !sensor) smb_diag_reason = RDCH_REASON_NO_SENSOR;
#endif
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "RMI4 pad without %s\n", f01_ctl ? "a 2D sensor" : "F01"));
        return -1;
    }
    irq_bytes = (u8)((nirq + 7) / 8);
    if (irq_bytes < 1) irq_bytes = 1;
    if (irq_bytes > 4) irq_bytes = 4;
    /* configured, normal operation; the interrupts of our functions enabled */
    if (rmi_read(f01_ctl, &ctl, 1)) return -1;
    ctl = (u8)((ctl & ~3) | 0x80 | 0x04);
    if (rmi_write(f01_ctl, &ctl, 1)) return -1;
    {
        u32 m = sensor_irq | button_irq | f01_irq;
        for (i = 0; i < irq_bytes; i++) en[i] = (u8)(m >> (8 * i));
        if (rmi_write((u16)(f01_ctl + 1), en, irq_bytes)) return -1;
    }
    /* A pin that reads pressed now is an unused GPIO or a button held down: the
       levels tell on every kind of button function. It counts from the first
       read that finds it released, so an unused one never does. */
    if (rmi_btn_dir() && (host_refused || pad)) btn_unread = 20;
    /* a pad that is set up again keeps its click until the map has been read */
    click_unread = 0;
    if (!pad || (btn_len && !rmi_click_wanted())) click_high = 0;
    if (rmi_click_wanted()) rmi_click_map();
    btn_mask[0] = btn_mask[1] = btn_low = 0;
    if (btn_len) {
        u8 b[2] = { 0xFF, 0xFF };
        if (!rmi_read(btn_data, b, btn_len)) {
            btn_mask[0] = (u8)(b[0] & (7 | click_high));
            btn_mask[1] = 0;
            btn_low = (u8)(~b[0] & (7 | click_high));
        } else {
            btn_low = (u8)(7 | click_high);     /* each one counts once it is seen released */
        }
    }
    {
        int m = stick_wired && btn_len ? rmi_stick_map() : 0;
        stick_map = m < 0 ? 0 : (u8)(m & 0x38);
        stick_unread = m < 0 ? 20 : 0;
    }
    /* What a held host kept from being read is not known to be absent. The set-up goes on
       with what it has, for the sensor works, and the buttons are read again from the next
       poll on; a pad set up again has those it had (poll_pad). */
    (void)rmi_read((u16)(f01_data + 1), en, irq_bytes);         /* clears the pending ones */
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "Synaptics RMI4 over SMBus v%d, F%02x, %d fingers, 0-%ld x 0-%ld, %d interrupt(s)%s\n", v + 1,
            sensor, nfingers, rmax_x, rmax_y, nirq, btn_len ? ", buttons" : ""));
    return 0;
}

/* The button level, or -1 when the read failed: bits 0 to 2 the pad's buttons, bits 3
   to 5 the trackpoint's left, right and middle. */
static int rmi_buttons(void)
{
    u8 b[2];
    int r = 0;
    if (!btn_len) return 0;
    if (rmi_read(btn_data, b, btn_len)) return -1;
#ifdef PKG_HID
    hid_diag_report(HID_SMB_DIAG, b, btn_len);
#endif
    /* released now: a button that was held through the set-up */
    btn_mask[0] |= (u8)(b[0] & btn_low);
    btn_low &= (u8)~b[0];
    /* active low */
    if ((btn_mask[0] & 1) && !(b[0] & 1)) r |= 1;
    if ((btn_mask[0] & 2) && !(b[0] & 2)) r |= 2;
    if ((btn_mask[0] & 4) && !(b[0] & 4)) r |= 4;
    if (r && btn_one) r = 1;        /* the first button there is, is the left one (rmi_f3a.c) */
    /* A clickpad has one button, at whichever GPIO (nt/smbtp.c, RmiGpio); F30 does not
       say which exist, so the identify's word is taken. */
    if (r && gpio_fn == 0x30 && ps2tp_clickpad()) r = 1;
    if (btn_mask[0] & click_high & ~b[0]) r |= 1;
    {
        int i, k = 0;
        for (i = 3; i < 6; i++)
            if (stick_map & (1 << i)) {
                if (!(b[0] & (1 << i))) r |= 8 << k;
                k++;
            }
    }
    return r;
}

/* The wired trackpoint buttons drive the pointer beside the pad's: with the stick's
   packets where RDCHID.VXD takes the stick (middle button scrolling), else as buttons. */
#ifdef SMB_F03
static void stick_keys(int keys)
{
    SmbF03Keys(&f03, keys);
}

/* a release waits until the stick's queued packets have been fed */
static void stick_settle(void)
{
    SmbF03Settle(&f03);
}
#else
static void (*keys_out)(int dx, int dy, int dz, int dw, int buttons);
static int keys_down, keys_pad;

static void keys_pad_out(int dx, int dy, int dz, int dw, int buttons)
{
    keys_pad = buttons;
    keys_out(dx, dy, dz, dw, buttons | keys_down);
}

static void stick_keys(int keys)
{
    if (keys == keys_down) return;
    keys_down = keys;
    keys_out(0, 0, 0, 0, keys_pad | keys);
}

static void stick_settle(void) { }
#endif

static int rmi_poll(void)
{
    u8 st[4], d[96];
    struct ptp_contact c[10];
    int n = 0, i;
    int btn = rmi_btn, level = 0, owed = 0, up = 0;
    u32 s;
    rmi_fail.at = 0;                /* what is logged is this poll's failure */
    if (rmi_read((u16)(f01_data + 1), st, irq_bytes)) {
        /* The read may have cleared what it did not tell: a reset, a release, the
           stick's bytes. What they are read from does not change by reading. */
        sensor_resync = 1;
        rmi_resample = 1;
#ifdef SMB_F03
        f03_owed = 1;
#endif
        return -1;
    }
    if (!pad) return -1;
#ifdef SMB_F03
    if (plat_ms() - f03_read_ms >= RMIF03_STALL_MS) RmiF03Stalled(&f03.Port);
    f03_read_ms = plat_ms();
#endif
    s = st[0] | ((u32)(irq_bytes > 1 ? st[1] : 0) << 8) | ((u32)(irq_bytes > 2 ? st[2] : 0) << 16);
#ifdef SMB_F03
    if (irq_bytes > 3) s |= (u32)st[3] << 24;       /* F03 may be listed that high */
    if (f03_owed || RmiF03Doubt(&f03.Port)) s |= f03.Irq;
#endif
    /* the F03 set-up's status reads, or a failed one, took whatever was pending:
       the sensor and the device status, a reset among it, until the sensor has been read */
    if (sensor_resync) s |= sensor_irq | f01_irq;
    if (s & f01_irq) {
        u8 ds;
        if (rmi_read(f01_data, &ds, 1)) {
            /* A reset may be what is pending: the data is read as ever, and
               the status again at the next poll. */
            sensor_resync = owed = 1;
            s |= sensor_irq;
        } else if (!(ds & 0x80)) {
            pad_resets = pad_levels = 0;
        } else if (pad_resets < PAD_RESETS) {   /* reset: unconfigured */
            pad_resets++;
            pad_reset = 1;
            return -1;
        } else {
            /* served as it is: its interrupts may be off, so the levels are read each time */
            sensor_resync = owed = pad_levels = 1;
            rmi_resample = 1;
            s |= sensor_irq;
#ifdef SMB_F03
            s |= f03.Irq;
#endif
        }
    }
#ifdef SMB_F03
    if (!(s & f03.Irq)) RmiF03Empty(&f03.Port);
#endif
    /* F01 status has consumed the button interrupt: the level is read
       again on each poll until a valid read is published. After a reset a
       held button raises no interrupt at all, so a level that differs
       from the published one is published like a change. */
    if (stick_unread) {             /* a read that failed at the start */
        int m = rmi_stick_map();
        if (m < 0) {
            if (!host_refused) stick_unread--;
        } else {
            stick_map = (u8)(m & 0x38);
            stick_unread = 0;
            rmi_resample = 1;
        }
    }
    if (click_unread) {             /* a clickpad's button likewise */
        rmi_click_map();
        if (!click_unread) {
            btn_low |= (u8)(click_high & ~btn_mask[0]);     /* counts once it is seen released */
            rmi_resample = 1;
        }
    }
    if (btn_unread) {               /* what a start could not ask, a held host in its way */
        if (rmi_btn_query() || rmi_btn_dir()) {
            if (!host_refused) btn_unread--;
        } else {
            btn_unread = 0;
            btn_mask[0] = btn_mask[1] = 0;
            btn_low = 7;            /* each one counts once it is seen released */
            if (stick_wired && btn_len) stick_unread = 20;
            if (rmi_click_wanted()) click_unread = 20;
            ptp_set_buttons(pad, !(ps2tp_clickpad() || btn_one));
            rmi_resample = 1;
        }
    }
    if (rmi_btn && !button_irq) rmi_resample = 1;       /* nothing tells of its release */
    if ((s & button_irq) || rmi_resample) {
        int r = rmi_buttons();
        rmi_resample = 1;
        if (r >= 0) {
            btn = r;
            level = 1;
            if (r != rmi_btn) s |= button_irq ? button_irq : sensor_irq;
            else if (!(s & button_irq)) rmi_resample = 0;      /* nothing new */
            btn_bad = 0;
        } else if (!btn_bad) {
            btn_bad = 1;
            btn_bad_ms = plat_ms();
        } else if (rmi_btn && plat_ms() - btn_bad_ms >= BTN_KEEP_MS) {
            /* A release may be what cannot be read. It goes out here, for the sensor may
               fail too, and is no middle click. */
            rmi_btn = btn = 0;
#ifdef SMB_F03
            if (f03.Keys & 4) f03.Scroll.Scrolled = 1;
#endif
            stick_keys(0);
            stick_settle();
            s |= button_irq | sensor_irq;       /* the button may have no interrupt */
            up = 1;
        }
    }
#ifdef SMB_F03
    if (f03.Present && ps2tp_noscroll_next) f03.NextNoScroll = (u8)(1 + ps2tp_no_scroll(0));
#endif
    /* the wired buttons as they read now, before the stick's packets move under them */
    if (level) {
        stick_keys(btn >> 3);
        /* published: a failed read later in this poll must not bring the old level back */
        rmi_btn = (rmi_btn & 7) | (btn & ~7);
    }
#ifdef SMB_F03
    if (s & f03.Irq) {
        u8 obs[RMIF03_QUEUE_MAX * RMIF03_OB_SIZE];
        wh_u16 at;
        u8 len = SmbF03Read(&f03, &at);
        /* F01 status is used up: the pad is served even when this read fails.
           A dead bus is counted at the pad's own reads. */
        f03_owed = 0;
        if (len && rmi_read(at, obs, len)) {
            f03_owed = 1;               /* it may have taken nothing */
            if (!host_refused) SmbF03Lost(&f03);
        } else if (len) {
            u8 told = f03.Port.Told;
            if (plat_ms() - f03_read_ms >= RMIF03_STALL_MS) RmiF03Stalled(&f03.Port);
            SmbF03Feed(&f03, obs, len);
            if (f03.Port.Told != told)
                HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "F03 stick asked, status %02x: %s\n",
                        (unsigned)f03.Port.Said, RmiF03ReplayPending(&f03.Port) ? "it was reset, set up again" :
                        f03.Port.Word.Off ? "not taken" : "reporting"));
        }
#if defined(PKG_HID) && defined(WIN9X)
        if (SmbF03Due(&f03)) hid_status_stick_lost(HID_SMB_DIAG);   /* it reset: listed again once set up */
#endif
    }
#endif
    stick_settle();
#if defined(PKG_HID) && defined(WIN9X) && defined(SMB_F03)
    /* the stick's own row of Status, apart from the pad's */
    if (SmbF03Activity(&f03)) hid_status_stick_activity(HID_SMB_DIAG);
#endif
    if (!(s & (sensor_irq | button_irq))) return 0;
    if (sens_len > sizeof(d) || rmi_read(sens_data, d, sens_len)) {
        sensor_resync = 1;              /* a finger's release may be in it */
        if (up) ptp_contacts(pad, NULL, 0, 0);
        return -1;
    }
#ifdef PKG_HID
    hid_diag_report(HID_SMB_DIAG, d, sens_len);
#endif
    for (i = 0; i < nfingers; i++) {
        s32 x, y;
        if (is_f12) {
            const u8 *o = d + f11_fstate + i * 8;
            if (o[0] != 1 && o[0] != 4 && o[0] != 6) continue;       /* finger, unclassified, glove */
            x = o[1] | (o[2] << 8);
            y = o[3] | (o[4] << 8);
#ifdef HID_LIVE
            live_z[i] = o[5];
#endif
        } else {
            const u8 *o = d + f11_fstate + i * 5;
            int stt = (d[i / 4] >> (2 * (i % 4))) & 3;
            if (stt != 1 && stt != 2) continue;
            x = ((s32)o[0] << 4) | (o[2] & 0x0F);
            y = ((s32)o[1] << 4) | (o[2] >> 4);
#ifdef HID_LIVE
            live_z[i] = o[4];
#endif
        }
        c[n].id = (u8)i;
        c[n].x = x > rmax_x ? rmax_x : x;
        c[n].y = y > rmax_y ? 0 : rmax_y - y;       /* InterTouch pads count Y upwards */
        n++;
    }
#if defined(PKG_HID) && defined(WIN9X)
    hid_status_pad_activity(HID_SMB_DIAG, n != 0);
#endif
#ifdef SMB_F03
    f03_contacts = n;
#endif
    if (!owed) sensor_resync = 0;
    stick_keys(btn >> 3);
    ptp_contacts(pad, c, n, btn & 7);
    if (level) {
        rmi_btn = btn;
        rmi_resample = btn_bad;
    }
    return 0;
}

#ifdef SMB_F03
/* ------------------------------------------------- the stick behind F03 */

static void f03_wait(void *ctx, wh_u32 ms);

/* A transfer that failed because another owner holds the host has not run and is made
   again: given up on, it could leave the stick inside a command, which silences it until
   Windows starts again. host_get takes the host over after a second. */
static unsigned f03_looks;      /* 150 for a whole set-up */
static int f03_held(void)
{
    if (!host_refused || ++f03_looks > 150) return 0;
    f03_wait(NULL, 10);
    return 1;
}

static int f03_read(void *ctx, wh_u16 address, wh_u8 *buffer, wh_u8 length)
{
    (void)ctx;
    while (rmi_read(address, buffer, length))
        if (!f03_held()) return -1;
    return 0;
}

static int f03_write(void *ctx, wh_u16 address, wh_u8 byte)
{
    (void)ctx;
    while (rmi_write(address, &byte, 1))
        if (!f03_held()) return -1;
    return 0;
}

/* application time: a busy wait, with interrupts on, so the clock the
   set-up's budgets are measured with runs; the count of spins ends a wait on
   one that does not */
static void f03_wait(void *ctx, wh_u32 ms)
{
    u32 t0 = plat_ms();
    unsigned spins = 0;

    (void)ctx;
    while (plat_ms() - t0 < ms && ++spins < 2000000u) (void)inb((u16)(smb + HSTSTS + 1));
}

static wh_u32 f03_now(void *ctx)
{
    (void)ctx;
    return plat_ms();
}

/* The set-up is owed and no finger is down: the pad pauses for it. */
static int f03_ready(void)
{
    if (f03_contacts || pad_reset) return 0;            /* the pad's own set-up comes first */
    return SmbF03Due(&f03) || (f03_again && !errors && plat_ms() - f03_failed_ms >= RMIF03_AGAIN_MS);
}

/* F01's interrupt enable with or without F03's bit */
static int f03_listen(void *ctx, int on)
{
    u32 m = sensor_irq | button_irq | f01_irq | (on ? f03.Irq : 0);
    u8 en[4];
    int i;

    (void)ctx;
    for (i = 0; i < irq_bytes; i++) en[i] = (u8)(m >> (8 * i));
    /* A set-up behind a reset of the stick: the interrupt is on since this
       pad's set-up, and a second write could only cost the stick. */
    if (on && f03_irq_on) return 0;
    f03_irq_on = 0;
    while (rmi_write((u16)(f01_ctl + 1), en, irq_bytes))
        if (!f03_held()) return -1;
    f03_irq_on = (u8)(on != 0);
    return 0;
}

static int f03_attend(void *ctx, wh_u32 *bits)
{
    u8 st[4] = { 0, 0, 0, 0 };

    (void)ctx;
    /* This read takes what is pending, also when the stick then fails: the pad
       poll reads its data again. */
    sensor_resync = 1;
    rmi_resample = 1;
    if (f03_read(ctx, (wh_u16)(f01_data + 1), st, irq_bytes)) return -1;
    *bits = st[0] | ((u32)st[1] << 8) | ((u32)st[2] << 16) | ((u32)st[3] << 24);
    return 0;
}

/* One byte to a stick that has been silent since bytes of it were lost, behind a poll
   that went through whole: two transfers at most, which the input event may make. */
static void f03_ask(void)
{
    static const u8 ask = RMIF03_ASK_BYTE;

    if (((sensor_resync || rmi_resample) && !pad_levels) || f03_owed || !SmbF03Ask(&f03)) return;
    if (rmi_write(f03.Data, &ask, 1)) {
        if (host_refused) RmiF03Unasked(&f03.Port);
        else rmi_fail_log();
    }
    if (f03.Port.Missed == RMIF03_ASK_TRIES)
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "F03 stick asked %u times without an answer\n",
                (unsigned)RMIF03_ASK_TRIES));
}

static void f03_setup(void)
{
    static RMIF03_BUS bus;
    u32 irq;

    bus.Read = f03_read;
    bus.Write = f03_write;
    bus.Wait = f03_wait;
    bus.Now = f03_now;
    bus.Listen = f03_listen;
    bus.Attend = f03_attend;
    f03.NextNoScroll = (u8)(1 + ps2tp_no_scroll(0));
    if (!(f03.Held & 4)) {              /* a hold keeps its way to the release */
        f03.NoScroll = (u8)(f03.NextNoScroll - 1);
        f03.NextNoScroll = 0;
    }
    f03.Irq = f03_bit;
    f03_again = 0;
    f03_looks = 0;
    irq = SmbF03Setup(&f03, &bus);
    f03_read_ms = plat_ms();            /* the set-up has just read the buffers */
    /* A stick streams only behind f03_listen, which put its interrupt on: a
       second write could only cost a working stick. What came with Enable's ACK
       goes out now. */
    if (irq) SmbF03Feed(&f03, 0, 0);
    f03.Irq = irq ? f03.Irq : 0;
    if (irq) {
        f03_tries = 0;
    } else if (RmiF03Again(&f03.Port) && f03_tries < RMIF03_AGAIN_TRIES) {
        f03_tries++;
        f03_again = 1;
        f03_failed_ms = plat_ms();
    }
    SmbF03Refresh(&f03);                /* a held wired button, as the stick now stands */
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "F03 stick %s, TrackPoint variant %02x, reason %u\n",
            irq ? "streaming" : "off", (unsigned)f03.Stick.Variant, (unsigned)f03.Port.Reason));
    /* what tells the next failure apart */
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "F03 step %u sent %lu seen %lu flagged %lu stray %lu "
            "first %02x %02x %02x %02x F01 %lx\n", (unsigned)f03.Port.Step, f03.Port.Sent, f03.Port.Seen,
            f03.Port.WireErrors, f03.Port.Stray, f03.Port.First[0], f03.Port.First[1], f03.Port.First[2],
            f03.Port.First[3], f03.Port.Status));
#if defined(PKG_HID) && defined(WIN9X)
    /* its row beside the pad's: not after a set-up that failed, nor while a reset seen
       in what that set-up drained is still to be answered */
    if (irq && !SmbF03Due(&f03)) hid_status_stick_found(HID_SMB_DIAG);
    else hid_status_stick_lost(HID_SMB_DIAG);
#endif
    if (!f03_listed) {
        f03_listed = 1;
        hid_snap_smb_inventory(RDCH_SN_INV_PASSTHROUGH, f03_loc, f03_pci, addr,
                               irq ? RDCH_SN_INV_TAKEN : RDCH_SN_INV_NOT_TAKEN,
                               irq ? 0 : RDCH_REASON_SMBUS_F03_NOT_OPEN, NULL);
    }
}

static void f03_pad_out(int dx, int dy, int dz, int dw, int buttons)
{
    SmbF03Pad(&f03, dx, dy, dz, dw, buttons);
}
#endif

/* ---------------------------------------------------------------- ELAN over SMBus */

static s32 elan_res(u8 v)
{
    return ((s32)(s8)v * 10 + 790) * 10 / 254;
}

static int elan_setup(s32 *xres, s32 *yres)
{
    u8 b[32], m[4];
    int i;
    if (smb_block(addr, 0xA7, b, 32, 1) != 5) return -1;
    for (i = 0; i < 5; i++)
        if (b[i] != 0x55) return -1;
#ifdef PKG_HID
    smb_detected = 1;
#endif
#ifdef PKG_HID
    {
        struct rdch_evidence *ev = hid_diag_probe(HID_SMB_DIAG);
        ev->protocol = RDCH_PROTOCOL_ELAN_SMBUS;
        strlcpy(ev->model, "ELAN over SMBus", sizeof(ev->model));
    }
#endif
    if (smb_send_byte(addr, 0x20)) return -1;                   /* enable */
    m[0] = 0x00; m[1] = 0x07; m[2] = 0x00; m[3] = 0x01;         /* absolute mode */
    if (smb_block(addr, 0x00, m, 4, 0) < 0) return -1;
    if (smb_block(addr, 0xA0, b, 32, 1) < 3) return -1;
    emax_x = ((b[0] & 0x0F) << 8) | b[1];
    emax_y = ((b[0] & 0xF0) << 4) | b[2];
    *xres = *yres = 0;
    if (smb_block(addr, 0xA4, b, 32, 1) >= 2) {
        *xres = elan_res((u8)(b[1] & 0x0F));
        *yres = elan_res((u8)(b[1] >> 4));
    }
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "ELAN over SMBus, 0-%ld x 0-%ld, %ld x %ld units/mm\n", emax_x, emax_y, *xres, *yres));
    return emax_x > 0 && emax_y > 0 ? 0 : -1;
}

static int elan_poll(void)
{
    u8 r[32];
    struct ptp_contact c[5];
    const u8 *f;
    int i, n = 0, len = smb_block(addr, 0xA8, r, 32, 1);
    if (len < 0) return -1;
    if (len < 3 || r[0] != 0x5D) return 0;
#ifdef PKG_HID
    hid_diag_report(HID_SMB_DIAG, r, len);
#endif
    f = r + 2;
    for (i = 0; i < 5 && f + 3 <= r + len; i++) {
        if (!(r[1] & (1 << (3 + i)))) continue;
        c[n].id = (u8)i;
        c[n].x = ((f[0] & 0xF0) << 4) | f[1];
        c[n].y = emax_y - (((f[0] & 0x0F) << 8) | f[2]);
#ifdef HID_LIVE
        live_z[i] = f + 5 <= r + len ? f[4] : 0;
#endif
        n++;
        f += 5;
    }
#if defined(PKG_HID) && defined(WIN9X)
    hid_status_pad_activity(HID_SMB_DIAG, n != 0);
#endif
    ptp_contacts(pad, c, n, (r[1] & 1) | (r[1] & 2) | (r[1] & 4));
    return 0;
}

/* ---------------------------------------------------------------- interface */

void smbtp_stop(void)
{
    struct ptp *old;
    int was_kind;
#ifdef PKG_HID
    int was_active;
#endif
    /* Close the poll first: the 9x input event can run between any two
       steps of a stop and must find no pad before it is freed. */
    u32 f = irq_save();
    old = pad;
    was_kind = kind;
    pad = NULL;
    kind = 0;
    rmi_btn = 0;                    /* a new session starts with no button */
    rmi_resample = 0;
    sensor_resync = pad_reset = pad_resets = pad_levels = btn_unread = btn_bad = click_high = click_unread = 0;
#ifdef SMB_F03
    f03_owed = f03_again = f03_tries = 0;
#endif
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    recover_due = 0;
    starting = 0;
#endif
    smb = 0;
    smb_bdf = 0;
    irq_restore(f);
#ifdef PKG_HID
    was_active = old != NULL;
#ifdef WIN9X
    hid_status_pad_stop(HID_SMB_DIAG);
#endif
    if (was_kind) hid_diag_stop(HID_SMB_DIAG);
#else
    (void)was_kind;
#endif
    if (old) ptp_free(old);
#ifdef PKG_HID
    if (was_active) vxd_release_aux_buttons();
#endif
}

int smbtp_start(int k, u8 a, void (*out)(int dx, int dy, int dz, int dw, int buttons))
{
    s32 xres = 0, yres = 0;
    int r;
    smbtp_stop();
    pad_touched = 0;
    rmi_fail.at = 0;
    rmi_poll_notes = 0;
#ifdef PKG_HID
    hid_diag_begin(HID_SMB_DIAG, RDCH_UNKNOWN);
    hid_diag_probe(HID_SMB_DIAG)->bus_addr = a;
    smb_diag_reason = RDCH_REASON_SMBUS_NO_ANSWER;
    smb_detected = f03_present = 0;
    smb_diag_status = smb_diag_wait = smb_diag_limit = 0;
#endif
    if (host_find()) {
#ifdef PKG_HID
        struct rdch_evidence *ev = hid_diag_probe(HID_SMB_DIAG);
        hid_snap_smb_inventory(RDCH_SN_INV_SMB_ADDRESS, ev->pci_loc, ev->pci_id, a,
                               RDCH_SN_INV_NOT_TRIED, RDCH_REASON_SMBUS_NO_HOST, NULL);
        hid_diag_refuse(HID_SMB_DIAG, RDCH_STEP_HANDOFF, RDCH_REASON_SMBUS_NO_HOST,
                        0, 0, 0, 0, 0, 0);
#endif
        HID_LOG_DEBUG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "no SMBus host\n"));
        return -1;
    }
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    starting = 1;
#endif
    kind = (u8)k;
    addr = a;
    errors = 0;
    nfy_seen = 0;
#ifndef S4_STATIC
    (void)notified();
#endif
#ifdef PKG_HID
    smb_diag_setup = 1;
#endif
    if (k == T_SYN) {
#ifdef SMB_F03
        f03_contacts = 0;
        SmbF03Reset(&f03, out);
        f03.Port.Word.Off = ps2tp_noask;
        out = f03_pad_out;              /* the stick's buttons join the pad's */
#else
        keys_out = out;
        keys_down = keys_pad = 0;
        out = keys_pad_out;
#endif
        stick_wired = (u8)ps2tp_stick_buttons();
        /* synaptics.c gives the pad 30 ms before the version read (reset_delay_ms) */
        plat_udelay(30000);
        r = rmi_setup();
        if (!r) pad = ptp_new_abs(0, rmax_x, 0, rmax_y, rum_x, rum_y, out);
    } else {
        r = elan_setup(&xres, &yres);
        if (!r) pad = ptp_new_abs(0, emax_x, 0, emax_y, xres ? (u32)(emax_x * 1000L / xres) : 0,
                                  yres ? (u32)(emax_y * 1000L / yres) : 0, out);
    }
#ifdef PKG_HID
    smb_diag_setup = 0;
    {
        struct rdch_evidence *ev = hid_diag_probe(HID_SMB_DIAG);
        unsigned reason = r ? smb_diag_reason : !pad ? RDCH_REASON_NO_MEMORY : 0;
        unsigned outcome = k == T_SYN ? RDCH_SN_INV_RMI4 : RDCH_SN_INV_ELAN;
        hid_snap_smb_inventory(RDCH_SN_INV_SMB_ADDRESS, ev->pci_loc, ev->pci_id, a,
                               smb_detected ? outcome : RDCH_SN_INV_NO_ANSWER, reason, NULL);
#ifdef SMB_F03
        f03_loc = ev->pci_loc;
        f03_pci = ev->pci_id;
        f03_listed = 0;
        if (f03_present && (r || !pad))     /* else the set-up records it */
#else
        if (f03_present)
#endif
            hid_snap_smb_inventory(RDCH_SN_INV_PASSTHROUGH, ev->pci_loc, ev->pci_id, a,
                                   RDCH_SN_INV_NOT_TAKEN,
                                   RDCH_REASON_SMBUS_F03_NOT_OPEN, NULL);
    }
    if (r || !pad) {
        unsigned reason = r ? smb_diag_reason : RDCH_REASON_NO_MEMORY;
        unsigned step = reason == RDCH_REASON_NO_MEMORY ? RDCH_STEP_SYSTEM :
                        reason == RDCH_REASON_NO_SENSOR ? RDCH_STEP_IDENTIFY : RDCH_STEP_HANDOFF;
        u32 detail = reason == RDCH_REASON_SMBUS_NO_ANSWER ? a :
                     reason == RDCH_REASON_SMBUS_FIRMWARE ? smb_diag_status : 0;
        rmi_fail_report();
        hid_diag_refuse(HID_SMB_DIAG, step, reason, smb_diag_status, detail, 0,
                        RDCH_RF_F_FALLBACK, smb_diag_wait, smb_diag_limit);
        hid_diag_publish(HID_SMB_DIAG, RDCH_STATE_DECLINED);
    } else {
        struct rdch_evidence *ev = hid_diag_probe(HID_SMB_DIAG);
        ev->route = RDCH_ROUTE_PS2_TO_SMBUS;
        ev->companion = RDCH_FN_PS2;
        ev->contacts = k == T_SYN ? nfingers : 5;
        ev->caps = RDCH_CAP_MULTITOUCH;
        ev->x_max = k == T_SYN ? rmax_x : emax_x;
        ev->y_max = k == T_SYN ? rmax_y : emax_y;
        ev->x_res = k == T_SYN ? (rum_x ? rmax_x * 1000UL / rum_x : 0) : xres;
        ev->y_res = k == T_SYN ? (rum_y ? rmax_y * 1000UL / rum_y : 0) : yres;
        ev->width = k == T_SYN ? rum_x / 100 : xres ? emax_x * 10 / xres : 0;
        ev->height = k == T_SYN ? rum_y / 100 : yres ? emax_y * 10 / yres : 0;
        if (!ev->width || !ev->height) ev->caps |= RDCH_CAP_ASSUMED_SIZE;
        ev->buttons = k == T_SYN ? (btn_len || btn_unread ? 3 : 0) : 3;
#ifdef WIN9X
        hid_status_pad_start(HID_SMB_DIAG);
#endif
        hid_diag_publish(HID_SMB_DIAG, RDCH_STATE_SERVED);
    }
#endif
    if (r || !pad) {
        HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "%s pad at %02x does not answer on SMBus, stays on PS/2\n", k == T_SYN ? "Synaptics" : "ELAN",
                a));
        smbtp_stop();
        return -1;
    }
    /* The engine takes a pad for a clickpad unless it is told: the PS/2 identify
       that handed the pad over says which it is, and a pad with one button of
       its own is one too (rmi_f3a.c). The recovery keeps the engine, and so
       what it was told. */
    ptp_set_buttons(pad, !(ps2tp_clickpad() || (k == T_SYN && btn_one)));
#ifdef S4_STATIC
    /* A stale notification is cleared only once the pad is identified. */
    (void)notified();
#endif
    last_ms = nfy_ms = plat_ms();
    /* a wired button already down raises no interrupt: read the level once */
    if (k == T_SYN && stick_map) rmi_resample = 1;
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    starting = 0;
#endif
    return 0;
}

/* A vanished or stopped PCI owner must never be touched by the next poll. */
void smbtp_retire_owner(u32 bdf)
{
    if (smb && smb_bdf == bdf) smbtp_stop();
}

int smbtp_active(void)
{
    return kind != 0;
}

/* The last smbtp_start put a transaction to the pad: the version read at FDh switches a
   Synaptics pad to SMBus, so a pad left on PS/2 after a failure needs a reset first. */
int smbtp_reached(void)
{
    return pad_touched;
}

#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
#define POLL_RETURN return 0
#else
#define POLL_RETURN return
#endif
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
/* The 9x input event polls with port I/O and bounded waits only. When the
   pad stops answering, the setup retry, the stop and the diagnostics run
   from the Appy poll (record 0025). */
static int poll_pad(int event);

void smbtp_poll_event(void)
{
#ifdef SMB_F03
    if (kind == T_SYN && f03_ready()) return;       /* the pad waits for application time */
#endif
    if (kind && !starting && !recover_due) poll_pad(1);
}

/* The event left the pad's recovery to application time. */
int smbtp_appy_wanted(void)
{
#ifdef SMB_F03
    if (kind == T_SYN && f03_ready()) return 1;
#endif
    return recover_due;
}

void smbtp_poll(void)
{
    if (starting) return;
#ifdef SMB_F03
    if (kind == T_SYN && !recover_due && f03_ready()) {
        f03_setup();
        return;
    }
#endif
    if (kind) poll_pad(0);
}

static int poll_pad(int event)
#else
/* every 10 ms or so (core poll); ELAN at its Host Notify once one was seen */
void smbtp_poll(void)
#endif
{
    u32 now;
    int r;
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    if (recover_due) {
        if (event) return 0;
        recover_due = 0;
        goto recover;
    }
#else
    if (!kind) return;
#endif
    now = plat_ms();
    if (notified()) {
        nfy_seen = 1;
        nfy_ms = now;
    } else if (kind == T_ELAN && nfy_seen && now - nfy_ms < 100) {
        POLL_RETURN;
    } else if (now - last_ms < 8) {
        POLL_RETURN;
    }
    last_ms = now;
    host_busy = 0;
    /* a pad that is to be set up again is not polled first */
    r = pad_reset ? -1 : kind == T_SYN ? rmi_poll() : elan_poll();
    if (r == 0) {
        errors = 0;
#ifdef SMB_F03
        if (kind == T_SYN) f03_ask();
#endif
        POLL_RETURN;
    }
    /* the first failure of a run of them, a few times a session */
    if (!errors && kind == T_SYN && rmi_poll_notes < 4) {
        rmi_poll_notes++;
        rmi_fail_log();
    }
    /* A host another owner holds says nothing of the pad. host_get ends this wait: it
       takes a semaphore over that stays held for a second. */
    if (host_busy) POLL_RETURN;
    if (++errors < 20 && !pad_reset) POLL_RETURN;
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    if (event) {
        recover_due = 1;
        return 0;
    }
recover:
#endif
    /* the pad went back to PS/2 (a reset): one try to bring it back, then give up */
    host_busy = 0;
    if (kind == T_SYN) {
        /* Setup takes buttons that read pressed for unused GPIOs; a button
           held across the reset keeps the mask this pad had. */
        u8 mask0 = btn_mask[0], mask1 = btn_mask[1], map0 = stick_map, low0 = btn_low,
           unread0 = btn_unread,
           len0 = btn_len, one0 = btn_one, exist0 = btn_exist, mapu0 = stick_unread,
           clicku0 = click_unread;
        if (!rmi_setup()) {
            int r;
            if (btn_unread && !unread0) {   /* the same pad: its buttons are what they were */
                btn_unread = 0;
                if (!btn_len) {                 /* without the query no map was read */
                    stick_map = map0;
                    stick_unread = mapu0;
                    click_unread = clicku0;
                }
                btn_len = len0;
                btn_one = one0;
                btn_exist = exist0;
            }
            if (unread0) {              /* the start had not read them */
                ptp_set_buttons(pad, !(ps2tp_clickpad() || btn_one));
            } else {
                btn_mask[0] = mask0;
                btn_mask[1] = mask1;
                btn_low = (u8)(low0 | (click_high & ~mask0));   /* one found only now */
            }
            if (stick_unread && map0) {     /* the read now failed: as this pad had it */
                stick_map = map0;
                stick_unread = 0;
            }
            errors = 0;
            pad_reset = 0;
            sensor_resync = 1;              /* does F01 read configured now? */
            /* Keep the last raw level until a read succeeds. The engine
               keeps a held clickpad button mapped as it was at the press. */
            r = rmi_buttons();
            rmi_resample = r < 0;
            if (r >= 0) rmi_btn = r;
            if (pad) {
                ptp_reset_touch(pad);
#ifdef SMB_F03
                f03_contacts = 0;       /* no finger left that could hold the set-up back */
#endif
#if defined(PKG_HID) && defined(WIN9X)
                /* The reset ended any contact, so Status no longer shows one. */
                hid_status_pad_activity(HID_SMB_DIAG, 0);
#endif
                stick_keys(rmi_btn >> 3);
                stick_settle();
                ptp_contacts(pad, NULL, 0, rmi_btn & 7);
            }
            POLL_RETURN;
        }
        if (host_refused) {             /* that try told nothing either: again at the next poll */
            btn_len = len0;             /* for the next try, which may not read them either */
            btn_one = one0;
            btn_exist = exist0;
            btn_unread = unread0;
            pad_reset = 1;
            POLL_RETURN;
        }
    }
#ifdef PKG_HID
    rmi_fail_report();
    hid_diag_refuse(HID_SMB_DIAG, RDCH_STEP_HANDOFF, RDCH_REASON_SMBUS_NO_ANSWER,
                    smb_diag_status, addr, 0, RDCH_RF_F_FALLBACK, smb_diag_wait, smb_diag_limit);
    hid_diag_publish(HID_SMB_DIAG, RDCH_STATE_DECLINED);
#endif
    HID_LOG(RDCH_LEVEL_NORMAL, (HID_LOG_BUFFER SMB_LOG_TAG "the pad stopped answering on SMBus\n"));
    smbtp_stop();
#if defined(PKG_HID) && defined(WIN9X) && !defined(RDCH_DOS_MODULE)
    return 0;
#endif
}

#ifdef HID_LIVE
/* Record 0048: a change of middle-button scrolling waits for its button. */
int smbtp_stick_held(void)
{
    return (f03.Held & 4) != 0;
}

void smbtp_live(struct rdch_live_row *row, int active, rdch_u32 now)
{
    unsigned i;

    if (row->kind == RDCH_LV_KIND_STICK) {
        rdch_live_fill(row, &rdch_live, &SmbF03Live, now);
        row->hw_buttons = f03.Held;
        row->flags |= RDCH_LV_S_HW_BUTTONS;
        if (f03.Stick.Variant == TP_VARIANT_IBM) row->flags |= RDCH_LV_S_IBM_STICK;
        return;
    }
    if (!pad) return;
    ptp_live(pad, row, active, now);
    row->flags |= RDCH_LV_S_PRESSURE;
    row->pressure_max = 255;
    for (i = 0; i < row->contacts; i++) row->c[i].pressure = live_z[row->c[i].id & 15];
}
#endif
