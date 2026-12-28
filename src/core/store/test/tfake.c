/* SPDX-License-Identifier: GPL-2.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fakestore.h"

#define INI "RDCHID.INI"
#define NEW "RDCHID.NEW"
#define RDY "RDCHID.RDY"
#define BAK "RDCHID.BAK"
#define ARC "RDCHXAR/RDCHID.B00"
#define BATCH "RDCOLD/X0000000/RDCHID.B00"

static FakeStore store;

static void check(int ok, int line)
{
    if (!ok) {
        fprintf(stderr, "FAIL fake store at line %d\n", line);
        exit(EXIT_FAILURE);
    }
}
#define CHECK(expr) check((expr), __LINE__)

static void put(const char *name, const char *bytes)
{
    CHECK(fake_create(&store, name) == FAKE_OK);
    CHECK(fake_write(&store, name, 0, bytes, (rdch_u32)strlen(bytes)) ==
          FAKE_OK);
    CHECK(fake_flush_data(&store, name) == FAKE_OK);
    CHECK(fake_close(&store, name) == FAKE_OK);
}

static int exact(const char *name, const char *bytes)
{
    int equal;
    return fake_matches(&store, name, bytes, (rdch_u32)strlen(bytes),
                        &equal) == FAKE_OK && equal;
}

static int absent(const char *name)
{
    rdch_u32 size;
    return fake_size(&store, name, &size) == FAKE_MISSING;
}

static void images(void)
{
    rdch_u32 size;
    const FakeImage *image;
    unsigned cursor = 0;
    char name[FAKE_PATH_MAX + 1];
    int directory, equal;

    fake_init(&store);
    CHECK(fake_create(&store, "lower.ini") == FAKE_INVALID);
    CHECK(fake_create(&store, "LONGNAMES.INI") == FAKE_INVALID);
    CHECK(fake_create(&store, ARC) == FAKE_MISSING);
    put(NEW, "new");
    image = fake_image(&store, 1);
    CHECK(fake_list(image, "", &cursor, name, &directory) == FAKE_MISSING);
    fake_restart(&store);
    CHECK(absent(NEW));
    CHECK(fake_create(&store, NEW) == FAKE_OK);
    CHECK(fake_write(&store, NEW, 0, "new", 3) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(fake_size(&store, NEW, &size) == FAKE_OK && size == 0);
    CHECK(fake_delete(&store, NEW) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    put(NEW, "new");
    CHECK(fake_mkdir(&store, "RDCHXAR") == FAKE_OK);
    CHECK(fake_mkdir(&store, "RDCOLD") == FAKE_OK);
    CHECK(fake_mkdir(&store, "RDCOLD/X0000000") == FAKE_OK);
    CHECK(fake_rename(&store, NEW, ARC) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(exact(ARC, "new") && absent(NEW));
    cursor = 0;
    CHECK(fake_list(fake_image(&store, 1), "RDCHXAR", &cursor, name,
                    &directory) == FAKE_OK);
    CHECK(!directory && strcmp(name, "RDCHID.B00") == 0);
    CHECK(fake_list(fake_image(&store, 1), "RDCHXAR", &cursor, name,
                    &directory) == FAKE_MISSING);
    put(INI, "new");
    CHECK(fake_compare(&store, ARC, INI, &equal) == FAKE_OK && equal);
    CHECK(fake_rename(&store, ARC, INI) == FAKE_EXISTS);
    CHECK(fake_rename(&store, ARC, BATCH) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(exact(BATCH, "new") && exact(INI, "new") && absent(ARC));
    CHECK(fake_delete(&store, BATCH) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(exact(INI, "new"));
}

static void tears(void)
{
    unsigned fault;
    rdch_u32 size;

    for (fault = FAKE_DIR_TEAR; fault <= FAKE_DIR_LOSS; ++fault) {
        fake_init(&store);
        put(RDY, "old");
        CHECK(fake_mkdir(&store, "RDCHXAR") == FAKE_OK);
        CHECK(fake_namespace(&store) == FAKE_OK);
        fake_arm_cut(&store, 1, (FakeFault)fault);
        CHECK(fake_rename(&store, RDY, ARC) == FAKE_CRASHED);
        fake_restart(&store);
        if (fault == FAKE_DIR_LOSS) {
            CHECK(absent(RDY) && absent(ARC));
        } else {
            CHECK(exact(RDY, "old") && exact(ARC, "old"));
            put(INI, "fresh");
            CHECK(fake_namespace(&store) == FAKE_OK);
            CHECK(fake_delete(&store, ARC) == FAKE_OK);
            CHECK(fake_namespace(&store) == FAKE_OK);
            fake_restart(&store);
            CHECK(fake_size(&store, RDY, &size) == FAKE_IO);
            CHECK(exact(INI, "fresh"));
        }
    }

    fake_init(&store);
    put(INI, "old");
    put(BAK, "backup");
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_arm_cut(&store, 2, FAKE_PUBLISH_RENAME);
    CHECK(fake_delete(&store, BAK) == FAKE_OK);
    CHECK(fake_rename(&store, INI, BAK) == FAKE_CRASHED);
    fake_restart(&store);
    CHECK(absent(INI) && exact(BAK, "old"));

    fake_init(&store);
    put(RDY, "candidate");
    put(BAK, "backup");
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_arm_cut(&store, 2, FAKE_PUBLISH_RENAME);
    CHECK(fake_delete(&store, BAK) == FAKE_OK);
    CHECK(fake_rename(&store, RDY, INI) == FAKE_CRASHED);
    fake_restart(&store);
    CHECK(exact(BAK, "backup") && exact(INI, "candidate") && absent(RDY));

    fake_arm_cut(&store, 2, FAKE_DROP);
    CHECK(fake_delete(&store, BAK) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_CRASHED);
    fake_restart(&store);
    CHECK(exact(BAK, "backup"));
}

static void data_faults(void)
{
    unsigned fault;
    const char *expected[] = { "WXcd", "WbYd", "W" };
    rdch_u32 size;

    for (fault = FAKE_PREFIX; fault <= FAKE_SHORT; ++fault) {
        fake_init(&store);
        put(NEW, "abcd");
        CHECK(fake_namespace(&store) == FAKE_OK);
        fake_arm_cut(&store, 2, (FakeFault)fault);
        CHECK(fake_write(&store, NEW, 0, "WXYZ", 4) == FAKE_OK);
        CHECK(fake_flush_data(&store, NEW) == FAKE_CRASHED);
        fake_restart(&store);
        CHECK(exact(NEW, expected[fault - FAKE_PREFIX]));
    }

    fake_init(&store);
    CHECK(fake_create(&store, NEW) == FAKE_OK);
    fake_disk_limit(&store, 2);
    CHECK(fake_write(&store, NEW, 0, "abcd", 4) == FAKE_FULL);
    CHECK(fake_size(&store, NEW, &size) == FAKE_OK && size == 2);
    fake_fail(&store, FAKE_OP_FLUSH_DATA, 1, FAKE_IO);
    CHECK(fake_flush_data(&store, NEW) == FAKE_IO);
    CHECK(fake_flush_data(&store, NEW) == FAKE_OK);
    fake_fail(&store, FAKE_OP_CLOSE, 1, FAKE_IO);
    CHECK(fake_close(&store, NEW) == FAKE_IO && exact(NEW, "ab"));
    fake_fail(&store, FAKE_OP_RENAME, 1, FAKE_DENIED);
    CHECK(fake_rename(&store, NEW, INI) == FAKE_DENIED && absent(INI));
    fake_fail(&store, FAKE_OP_NAMESPACE, 1, FAKE_IO);
    CHECK(fake_namespace(&store) == FAKE_IO);
    fake_restart(&store);
    CHECK(absent(NEW));
}

static void read_and_retry(void)
{
    char bytes[4];
    int equal;

    fake_init(&store);
    put(NEW, "full");
    CHECK(fake_read(&store, NEW, 1, bytes, 3) == FAKE_OK &&
          memcmp(bytes, "ull", 3) == 0);
    CHECK(fake_read(&store, NEW, 1, bytes, 4) == FAKE_INCOMPLETE);
    fake_fail(&store, FAKE_OP_COMPARE, 1, FAKE_IO);
    CHECK(fake_matches(&store, NEW, "full", 4, &equal) == FAKE_IO);
    CHECK(exact(NEW, "full"));
    fake_fail(&store, FAKE_OP_CLOSE, 1, FAKE_IO);
    CHECK(fake_close(&store, NEW) == FAKE_IO && exact(NEW, "full"));
    CHECK(fake_namespace(&store) == FAKE_OK);

    fake_arm_cut(&store, 2, FAKE_DIR_TEAR);
    CHECK(fake_rename(&store, NEW, RDY) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_CRASHED);
    fake_restart(&store);
    CHECK(exact(NEW, "full") && exact(RDY, "full"));

    CHECK(fake_link(&store, RDY, INI) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_arm_cut(&store, 1, FAKE_PREFIX);
    CHECK(fake_write(&store, INI, 0, "abcd", 4) == FAKE_CRASHED);
    fake_restart(&store);
    CHECK(exact(NEW, "abll") && exact(RDY, "abll") && exact(INI, "abll"));
}

static void registry(void)
{
    char bytes[4];
    rdch_u32 size;

    fake_init(&store);
    CHECK(fake_reg_set(&store, FAKE_C, "old", 3) == FAKE_OK);
    CHECK(fake_reg_flush(&store) == FAKE_OK);
    fake_arm_cut(&store, 2, FAKE_MIXED);
    CHECK(fake_reg_set(&store, FAKE_B, "old", 3) == FAKE_OK);
    CHECK(fake_reg_set(&store, FAKE_C, "new", 3) == FAKE_CRASHED);
    fake_restart(&store);
    CHECK(fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &size) ==
          FAKE_OK && size == 3 && memcmp(bytes, "old", 3) == 0);
    CHECK(fake_reg_read(&store, FAKE_B, bytes, sizeof(bytes), &size) ==
          FAKE_MISSING);
    CHECK(fake_reg_set(&store, FAKE_B, "old", 3) == FAKE_OK);
    CHECK(fake_reg_flush(&store) == FAKE_OK);
    CHECK(fake_reg_set(&store, FAKE_C, "new", 3) == FAKE_OK);
    fake_fail(&store, FAKE_OP_REG_FLUSH, 1, FAKE_IO);
    CHECK(fake_reg_flush(&store) == FAKE_IO);
    fake_restart(&store);
    CHECK(fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &size) ==
          FAKE_OK && size == 3 && memcmp(bytes, "old", 3) == 0);
    CHECK(fake_reg_delete(&store, FAKE_C) == FAKE_OK);
    CHECK(fake_reg_flush(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &size) ==
          FAKE_MISSING);
    CHECK(fake_reg_read(&store, FAKE_B, bytes, sizeof(bytes), &size) ==
          FAKE_OK && size == 3 && memcmp(bytes, "old", 3) == 0);
}

static int publish(void)
{
    return fake_create(&store, NEW) == FAKE_OK &&
        fake_write(&store, NEW, 0, "new", 3) == FAKE_OK &&
        fake_flush_data(&store, NEW) == FAKE_OK &&
        fake_close(&store, NEW) == FAKE_OK &&
        fake_rename(&store, NEW, INI) == FAKE_OK &&
        fake_namespace(&store) == FAKE_OK;
}

static void sweep(void)
{
    rdch_u32 edge, total;

    fake_init(&store);
    CHECK(publish());
    total = fake_edges(&store);
    CHECK(total == 6);
    for (edge = 0; edge <= total; ++edge) {
        fake_init(&store);
        fake_arm_cut(&store, edge, FAKE_CUT);
        CHECK(!publish());
        CHECK(fake_edges(&store) == edge);
        fake_restart(&store);
        if (edge == total) {
            CHECK(exact(INI, "new"));
        } else {
            CHECK(absent(INI) && absent(NEW));
            CHECK(publish());
        }
        fake_restart(&store);
        CHECK(exact(INI, "new") && absent(NEW));
    }
}

static void read_edges(void)
{
    rdch_u32 size;
    char bytes[4];
    int equal;
    unsigned edge;
    FakeResult result;

    for (edge = 1; edge <= 6; ++edge) {
        fake_init(&store);
        put(INI, "old");
        put(BAK, "old");
        CHECK(fake_namespace(&store) == FAKE_OK);
        CHECK(fake_reg_set(&store, FAKE_C, "old", 3) == FAKE_OK);
        CHECK(fake_reg_flush(&store) == FAKE_OK);
        store.count_reads = 1;
        fake_arm_cut(&store, edge, FAKE_CUT);
        result = fake_size(&store, INI, &size);
        if (result == FAKE_OK)
            result = fake_read(&store, INI, 0, bytes, 3);
        if (result == FAKE_OK)
            result = fake_compare(&store, INI, BAK, &equal);
        if (result == FAKE_OK)
            result = fake_matches(&store, INI, "old", 3, &equal);
        if (result == FAKE_OK)
            result = fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &size);
        if (result == FAKE_OK) {
            result = fake_reg_read(&store, FAKE_B, bytes, sizeof(bytes), &size);
            CHECK(result == FAKE_CRASHED);
        }
        CHECK(result == FAKE_CRASHED && fake_edges(&store) == edge);
        CHECK(fake_size(&store, INI, &size) == FAKE_CRASHED);
        fake_restart(&store);
        CHECK(exact(INI, "old") && fake_edges(&store) == 1);
    }
}

static void model_size(void)
{
#if UINT_MAX == 0xffffU
    CHECK(sizeof(FakeStore) < 64000U);
#else
    CHECK(sizeof(FakeStore) < 300000UL);
#endif
}

static void stale_chain(void)
{
    rdch_u32 size;
    unsigned chain;

    fake_init(&store);
    put(INI, "old");
    chain = store.working.entry[0].chain;
    CHECK(fake_link(&store, INI, BAK) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    CHECK(fake_delete(&store, BAK) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(fake_size(&store, INI, &size) == FAKE_IO);
    CHECK(!store.working.chain[chain].present &&
          store.working.chain[chain].length == 0);
    put(NEW, "independent");
    CHECK(store.working.entry[1].chain != chain);
    CHECK(fake_image_size(fake_image(&store, 0), INI, &size) == FAKE_IO);
    CHECK(fake_image_read(fake_image(&store, 1), INI, 0, 0, 0) == FAKE_IO);
}

static void clusters(void)
{
    static FakeImage snapshot;
    static char data[3 * FAKE_CLUSTER_BYTES], bytes[sizeof(data)];
    static const char *const names[] = { INI, RDY, BAK };
    unsigned blocks = (unsigned)(FAKE_DATA_MAX / FAKE_CLUSTER_BYTES) - 1;
    rdch_u32 size;
    unsigned i, fault;
    int equal;

    for (i = 0; i < sizeof(data); ++i)
        data[i] = (char)('a' + i % 26);
    for (fault = FAKE_PREFIX; fault <= FAKE_SHORT; ++fault) {
        fake_init(&store);
        CHECK(fake_create(&store, NEW) == FAKE_OK);
        CHECK(fake_write(&store, NEW, 0, data, sizeof(data)) == FAKE_OK);
        CHECK(fake_flush_data(&store, NEW) == FAKE_OK);
        CHECK(fake_namespace(&store) == FAKE_OK);
        snapshot = store.durable;

        memset(bytes, 'Z', sizeof(bytes));
        CHECK(fake_write(&store, NEW, 0, bytes, sizeof(bytes)) == FAKE_OK);
        fake_arm_cut(&store, 1, (FakeFault)fault);
        CHECK(fake_flush_data(&store, NEW) == FAKE_CRASHED);
        fake_restart(&store);
        CHECK(fake_size(&store, NEW, &size) == FAKE_OK &&
              size == (fault == FAKE_SHORT ? sizeof(data) / 4 : sizeof(data)));
        CHECK(fake_read(&store, NEW, 0, bytes, size) == FAKE_OK);
        for (i = 0; i < size; ++i) {
            CHECK(bytes[i] == (fault == FAKE_SHORT ||
                              (fault == FAKE_PREFIX && i < sizeof(data) / 2) ||
                              (fault == FAKE_MIXED && !(i % 2)) ? 'Z' : data[i]));
        }
        CHECK(fake_image_read(&snapshot, NEW, 0, bytes, sizeof(bytes)) ==
              FAKE_OK && !memcmp(bytes, data, sizeof(bytes)));
    }

    fake_init(&store);
    CHECK(fake_create(&store, NEW) == FAKE_OK);
    CHECK(fake_write(&store, NEW, FAKE_DATA_MAX - 1, "x", 1) == FAKE_OK);
    CHECK(fake_flush_data(&store, NEW) == FAKE_OK);
    CHECK(fake_namespace(&store) == FAKE_OK);
    fake_restart(&store);
    CHECK(fake_size(&store, NEW, &size) == FAKE_OK && size == FAKE_DATA_MAX);
    CHECK(fake_read(&store, NEW, size - 2, bytes, 2) == FAKE_OK &&
          bytes[0] == 0 && bytes[1] == 'x');

    CHECK(fake_reg_set(&store, FAKE_C, data, sizeof(data)) == FAKE_OK);
    CHECK(fake_reg_flush(&store) == FAKE_OK);
    CHECK(fake_reg_delete(&store, FAKE_C) == FAKE_OK);
    fake_restart(&store);
    CHECK(fake_reg_read(&store, FAKE_C, bytes, sizeof(bytes), &size) ==
          FAKE_OK && size == sizeof(data) && !memcmp(bytes, data, size));

    CHECK(fake_create(&store, INI) == FAKE_OK);
    CHECK(fake_create(&store, RDY) == FAKE_OK);
    CHECK(fake_create(&store, BAK) == FAKE_OK);
    for (i = 0; i < FAKE_CLUSTERS - 3; ++i) {
        CHECK(fake_write(&store, names[i / blocks],
                         (rdch_u32)(i % blocks + 1) * FAKE_CLUSTER_BYTES,
                         data, FAKE_CLUSTER_BYTES) == FAKE_OK);
    }
    CHECK(fake_write(&store, BAK, (rdch_u32)10 * FAKE_CLUSTER_BYTES,
                     data, FAKE_CLUSTER_BYTES) == FAKE_FULL);
    CHECK(fake_delete(&store, INI) == FAKE_OK);
    CHECK(fake_write(&store, BAK, 0, data, sizeof(data)) == FAKE_OK);
    CHECK(fake_matches(&store, BAK, data, sizeof(data), &equal) == FAKE_OK &&
          equal);
}

int main(void)
{
    read_edges();
    model_size();
    stale_chain();
    clusters();
    images();
    tears();
    data_faults();
    read_and_retry();
    registry();
    sweep();
    puts("PASS fake store");
    return EXIT_SUCCESS;
}
