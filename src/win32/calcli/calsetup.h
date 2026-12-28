/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef RDCH_CALSETUP_H
#define RDCH_CALSETUP_H

#include "calflow.h"

/* Family Setup supplies the validated installation and holds installer
 * concurrency for the whole call. Admit is a nonblocking try. Load is
 * read-only and accepts only installed, verified progress. Checkpoint
 * succeeds after durable readback of both selectable slots. The same
 * state can be checkpointed again before retiring receipts after a cut.
 * Load supplies zero when no live calibration witness is available.
 * Query is read-only and shows no UI. Exit 5 triggers a fresh Load.
 * A missing witness releases interactive Query and unclaimed Accepted
 * steps to ordinary first use. Fold receipts before deferring Accepted.
 * Offer returns positive for Calibrate now, zero for Later, negative
 * for interruption. Launch waits for the verified installed client
 * outside admission. Return zero only when no child was created. A process exit
 * cannot confirm a Run outcome. */
struct cal_setup_ops {
    int (*admit)(void *);
    void (*leave)(void *);
    int (*load)(void *, struct cal_finish *, rdch_u32 *boot);
    int (*checkpoint)(void *, const struct cal_finish *);
    rdch_u32 (*query)(void *);
    int (*offer)(void *);
    int (*launch)(void *, rdch_u32 attempt);
    const struct rdch_receipt_io *receipt;
};

struct cal_setup_result {
    enum cal_exit outcome;
    unsigned confirmed, restart, notify;
};

/* Reserve under admission and persist before admitting the owner. The
 * caller preserves the previous installed disposition on reversal. */
int cal_setup_reserve(struct cal_finish *, rdch_u32 generation);
/* Resume, offer, issue a permit, run and retire. A confirmed restart
 * sets the installer's restart outcome. Other results leave the
 * verified install intact. Reload after any unconfirmed checkpoint. */
struct cal_setup_result cal_setup_continue(const struct cal_setup_ops *,
    void *family, void *receipts, int interactive);

/* Client-side family adapter. Load checks the original command's
 * canonical target, exact route, installed image and console authority.
 * Query calls Load and Observe without admission. Run reloads under
 * admission and publishes Claim before observing eligibility or starting
 * any session work. Run's Load must refuse unless the verified live
 * witness matches the issuing boot. Query's Load supplies zero when no
 * live witness is known.
 * Run returns after closing the session and store gate. Unavailability
 * can be retried only when Observe found it before Run was entered. */
struct cal_setup_client_ops {
    int (*admit)(void *);
    void (*leave)(void *);
    int (*load)(void *, struct cal_finish *, rdch_u32 *boot);
    enum cal_exit (*observe)(void *);
    enum cal_exit (*run)(void *);
    const struct rdch_receipt_io *receipt;
    void (*apply_or_recover)(void *);
};
enum cal_exit cal_setup_client(const struct cal_setup_client_ops *, void *family,
    void *receipts, int run, rdch_u32 attempt);

/* Client calls under admission following exact install, route and
 * generation validation. Only OK authorizes any session work. */
enum rdch_receipt_status cal_setup_claim(const struct rdch_receipt_io *,
    void *, const struct cal_finish *, rdch_u32 generation, rdch_u32 attempt,
    struct rdch_receipt_key *);

/* The family attests the owned locator and that the producer will stay
 * offline for the full store operation. */
enum cal_store_outcome cal_setup_migrate(struct cal_store *, int producer_offline);

#define CAL_SETUP_HOSTED_ROOT "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters"
#define CAL_SETUP_HOSTED_ATTRIBUTION "LegacyConfigurationBinding"
#define CAL_SETUP_HOSTED_STATUS "SYSTEM\\CurrentControlSet\\Services\\WDMHOST\\Drivers\\RDCTOUCH\\Parameters\\CalibrationStatus"
enum cal_query_store cal_setup_hosted_publication(rdch_u32 boot, rdch_u32 revision,
    const rdch_u8 *publication, unsigned bytes, unsigned saved_size);

#define CAL_SETUP_SERIAL_CALIBRATION "Software\\RDC\\WinHid\\Serial\\Parameters\\Calibration"

enum cal_setup_serial_action {
    CAL_SETUP_SERIAL_PROVISION, CAL_SETUP_SERIAL_RETAIN, CAL_SETUP_SERIAL_PURGE
};

/* Under the family installation lock and registry store gate. Enumerate
 * immediate children of the exact Calibration parent in the selected
 * view. next returns 1 with a terminated name, 0 at end, or -1 on error.
 * owned returns 1 for an exact durable inventory match, 0 for foreign,
 * or -1 if ownership cannot be established.
 * edit checks ownership and spelling again and verifies the effect.
 * Retain exports each owned subtree durably. Purge deletes backup
 * before canonical and removes only the now-empty owned descendant. */
struct cal_setup_serial_ops {
    int (*next)(void *, const char *parent, unsigned view, unsigned index,
                char *name, unsigned capacity);
    int (*owned)(void *, const char *);
    int (*edit)(void *, enum cal_setup_serial_action, const char *parent,
                const char *binding, unsigned view);
};

int cal_setup_serial_binding(const char *setting, char *name, unsigned capacity,
                             struct cal_store_port *);
/* The setting names a serial screen with the controller on auto. */
int cal_setup_serial_auto(const char *setting);
/* The port of a producer's serial binding under this setting, which names
 * the same controller or auto. */
int cal_setup_serial_port_of(const char *setting, const char *binding, struct cal_store_port *);
int cal_setup_serial(const struct cal_setup_serial_ops *, void *,
    enum cal_setup_serial_action, const char *setting, int native64);
int cal_setup_serial_purge_retained(const struct cal_setup_serial_ops *, void *, int native64);

/* The registry adapter validates exact spelling on open and create.
 * snapshot reads all owned values and rejects additional values/subkeys
 * for export. ensure creates an empty binding or opens an exact one. */
struct cal_setup_serial_value {
    rdch_u32 type, size;
    rdch_u8 bytes[RDCH_SEAL_BYTES];
};
struct cal_setup_serial_registry_ops {
    int (*ensure)(void *, const char *, const char *, unsigned);
    int (*snapshot)(void *, const char *, const char *, unsigned,
                    struct cal_setup_serial_value [2]);
    int (*store)(void *, const char *, const char *, unsigned, unsigned,
                 const struct cal_setup_serial_value *);
    int (*remove)(void *, const char *, const char *, unsigned, unsigned);
    int (*remove_empty)(void *, const char *, const char *, unsigned);
};

#define CAL_SETUP_SERIAL_RETAINED "Software\\RDC\\WinHid\\Retained\\Serial\\Calibration"

int cal_setup_serial_edit(const struct cal_setup_serial_registry_ops *, void *,
    enum cal_setup_serial_action, const char *, const char *, unsigned);

#define CAL_SETUP_SERIAL_INVENTORY "Software\\RDC\\WinHid\\Serial\\CalibrationInventory"

/* All operations run under the installer lock and the registry store gate.
 * Entry reads return 0/1 or -1 on uncertainty. Writes are durable. */
struct cal_setup_serial_inventory_ops {
    int (*entry)(void *, unsigned retained, const char *, unsigned view);
    int (*mark)(void *, unsigned retained, const char *, unsigned view, int present);
    int (*next)(void *, unsigned retained, unsigned view, unsigned index, char *, unsigned);
    int (*exists)(void *, const char *parent, const char *binding, unsigned view);
    const struct cal_setup_serial_registry_ops *registry;
};
int cal_setup_serial_inventory(const struct cal_setup_serial_inventory_ops *, void *,
    enum cal_setup_serial_action, const char *setting, int native64);
int cal_setup_serial_win32(enum cal_setup_serial_action, const char *setting);

/* Legacy reader supplies 0xffffffff for a missing DWORD, matching
 * RDCTOUCH's reader. Store these as mode 0 settings, outside the
 * TouchCalData seal, only for the first binding of the qualified census.
 * already_owned covers an existing configuration or sealed fit. */
struct cal_setup_touch_settings {
    rdch_u32 rotation, swap, invert_x, invert_y, x_min, x_max, y_min, y_max;
};

int cal_setup_touch_configuration(const struct cal_setup_touch_settings *legacy,
    unsigned binding_index, int already_owned, struct cal_setup_touch_settings *out);

#endif
