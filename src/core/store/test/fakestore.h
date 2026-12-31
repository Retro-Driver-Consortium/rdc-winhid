/* SPDX-License-Identifier: GPL-2.0-or-later */
#ifndef FAKESTORE_H
#define FAKESTORE_H

#include "rdchword.h"

#define FAKE_PATH_MAX 95
#define FAKE_ENTRIES 48
#define FAKE_CHAINS 32
/* Leave room for deliberately oversized store images. */
#define FAKE_DATA_MAX 65536UL

typedef enum {
    FAKE_OK, FAKE_MISSING, FAKE_EXISTS, FAKE_INVALID, FAKE_IO,
    FAKE_DENIED, FAKE_FULL, FAKE_INCOMPLETE, FAKE_CRASHED
} FakeResult;

typedef enum {
    FAKE_CUT, FAKE_PREFIX, FAKE_MIXED, FAKE_SHORT, FAKE_DROP,
    FAKE_DIR_TEAR, FAKE_DIR_LOSS, FAKE_PUBLISH_RENAME
} FakeFault;

typedef enum {
    FAKE_OP_CREATE, FAKE_OP_WRITE, FAKE_OP_FLUSH_DATA, FAKE_OP_CLOSE,
    FAKE_OP_RENAME, FAKE_OP_DELETE, FAKE_OP_MKDIR, FAKE_OP_READ,
    FAKE_OP_SIZE, FAKE_OP_COMPARE, FAKE_OP_NAMESPACE, FAKE_OP_LINK,
    FAKE_OP_REG_SET, FAKE_OP_REG_DELETE, FAKE_OP_REG_READ,
    FAKE_OP_REG_FLUSH
} FakeOperation;

typedef enum { FAKE_C, FAKE_B } FakeValue;

typedef struct {
    char path[FAKE_PATH_MAX + 1];
    int directory;
    unsigned chain;
} FakeEntry;

#define FAKE_CLUSTER_BYTES 256U
/* Holes need no clusters. Dense data past the inline prefix can fill
 * the pool before reaching the logical file size limit.
 */
#if UINT_MAX == 0xffffU
#define FAKE_CLUSTERS 64U
#else
/* Host sweeps can keep several full-sized journal images at once. */
#define FAKE_CLUSTERS 512U
#endif

typedef struct {
    int present;
    rdch_u32 length;
    /* The first cluster is inline for small records and fixture inspection.
     * Use the I/O or image accessors for complete files and presence checks.
     */
    rdch_u8 bytes[FAKE_CLUSTER_BYTES];
} FakeData;

typedef struct {
    unsigned owner, block;
    rdch_u8 bytes[FAKE_CLUSTER_BYTES];
} FakeCluster;

typedef struct {
    FakeEntry entry[FAKE_ENTRIES];
    FakeData chain[FAKE_CHAINS];
    FakeData value[2];
    unsigned clusters_used; /* no cluster from this one on was ever taken */
    FakeCluster cluster[FAKE_CLUSTERS];
} FakeImage;

/* Host fixtures should allocate stores and image snapshots statically.
 * The two images can be copied by value for fixture setup and inspection.
 */
typedef struct {
    FakeImage working, durable;
    rdch_u32 edges, cut, disk_left, fail_count;
    int armed, crashed, limited;
    /* Count read, size, compare, match and registry read as cut edges.
     * Disabled by fake_init and preserved across fake_restart.
     */
    int count_reads;
    FakeFault fault;
    FakeOperation fail_op;
    FakeResult failure;
    FakeEntry rename_from, rename_to;
} FakeStore;

void fake_init(FakeStore *store);
/* Restart from media and clear injection, disk budget and edge count. */
void fake_restart(FakeStore *store);
rdch_u32 fake_edges(const FakeStore *store);
/* Start counting at zero. Zero cuts immediately. Other cuts interrupt
 * the selected operation and all later I/O until restart. A plain cut
 * follows the edge, so a successful barrier at that edge persists.
 *
 * PREFIX persists half of the affected data, MIXED every other byte,
 * SHORT a quarter-length image. DROP loses the operation at the cut
 * (including an entire barrier if selected).
 * DIR_TEAR and DIR_LOSS publish respectively both or neither name at a
 * rename or at its following namespace barrier. PUBLISH_RENAME lets that
 * rename reach media by itself, including when a prior removal of its
 * destination has not been barriered. Registry values never tear.
 */
void fake_arm_cut(FakeStore *store, rdch_u32 edge, FakeFault fault);
/* One-shot failure on the nth subsequent call of this operation (1-based).
 * FAKE_DENIED models sharing denial. A failed barrier publishes nothing.
 */
void fake_fail(FakeStore *store, FakeOperation op, rdch_u32 occurrence,
               FakeResult result);
/* Budget for bytes accepted by subsequent file writes. */
void fake_disk_limit(FakeStore *store, rdch_u32 bytes);

FakeResult fake_create(FakeStore *store, const char *path);
FakeResult fake_mkdir(FakeStore *store, const char *path);
/* Fixture hook for a pair already sharing a chain. */
FakeResult fake_link(FakeStore *store, const char *from, const char *to);
FakeResult fake_write(FakeStore *store, const char *path, rdch_u32 offset,
                      const void *data, rdch_u32 length);
FakeResult fake_flush_data(FakeStore *store, const char *path);
/* Path-based I/O lets an adapter supply its own handle bookkeeping. */
FakeResult fake_close(FakeStore *store, const char *path);
FakeResult fake_rename(FakeStore *store, const char *from, const char *to);
FakeResult fake_delete(FakeStore *store, const char *path);
FakeResult fake_namespace(FakeStore *store);

FakeResult fake_read(FakeStore *store, const char *path, rdch_u32 offset,
                     void *data, rdch_u32 length);
FakeResult fake_size(FakeStore *store, const char *path, rdch_u32 *size);
FakeResult fake_compare(FakeStore *store, const char *left, const char *right,
                        int *equal);
FakeResult fake_matches(FakeStore *store, const char *path, const void *data,
                        rdch_u32 length, int *equal);
/* List immediate child basenames. Start cursor at zero, use "" for root.
 * A snapshot may be listed after a cut, but ordinary I/O requires restart.
 */
const FakeImage *fake_image(const FakeStore *store, int durable);
/* Snapshot inspection does not advance the cut counter. A name whose
 * chain was released returns FAKE_IO, as with live I/O.
 */
FakeResult fake_image_size(const FakeImage *image, const char *path,
                           rdch_u32 *size);
FakeResult fake_image_read(const FakeImage *image, const char *path,
                           rdch_u32 offset, void *data, rdch_u32 length);
FakeResult fake_list(const FakeImage *image, const char *dir,
                     unsigned *cursor, char name[FAKE_PATH_MAX + 1],
                     int *directory);

FakeResult fake_reg_set(FakeStore *store, FakeValue value, const void *data,
                        rdch_u32 length);
FakeResult fake_reg_delete(FakeStore *store, FakeValue value);
FakeResult fake_reg_read(FakeStore *store, FakeValue value, void *data,
                         rdch_u32 capacity, rdch_u32 *length);
FakeResult fake_reg_flush(FakeStore *store);

#endif
