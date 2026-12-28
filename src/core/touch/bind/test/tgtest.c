/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * tgtest.c - host tests of tgroup.c (record 0030, sections 7.2 and 11.1): the instance id forms,
 * forming, more than one partner, leaving, and the arbitration in both orders, with two model
 * members that keep a pointer button as the engines do.
 */
#include <stdio.h>
#include <string.h>
#include "../tgroup.h"

static int failures, group_failures;

#define CHECK(e) do { if (!(e)) { failures++; group_failures++; \
    printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #e); } } while (0)

static void begin(void)
{
    group_failures = 0;
}

static void end(const char *name)
{
    if (!group_failures) printf("PASS %s\n", name);
    else printf("FAIL %s\n", name);
}

static int parse(const char *text, struct tg_parent *p)
{
    tw_u16 id[64];
    unsigned i;
    /* No NUL within the count for a text of 64 characters or more. */
    for (i = 0; i < 64; i++) {
        id[i] = (tw_u8)text[i];
        if (!text[i]) break;
    }
    return tg_parent_of(id, i < 64 ? i + 1 : 64, p);
}

static void test_ids(void)
{
    static const char *const refused[] = {
        "", "0000", "303", "0001&01", "6&1A2B3C4D&0", "6&1A2B3C4D&0&", "6&1A2B3C4D&0&001",
        "6&1A2B3C4D&0&00010", "6&1A2B3C4D&0&0001&1", "6&1A2B3C4D5&0&0001", "&1A2B3C4D&0&0001",
        "6&&0&0001", "6&1A2B3C4D&0&000G", "SERIAL&0&0&0001", "6&1A2B3C4D&0&0001&BOT",
        "123456789&1&1&0001", "1&1&123456789&0001", "0000000000000000000000000000000000000000000000000000000000000000"
    };
    struct tg_parent a, b;
    tw_u16 cut[] = { '6', '&', '1', '&', '0', '&', '0', '0', '0', '1' };
    unsigned i;
    begin();
    CHECK(parse("6&1a2b3c4d&0&0000", &a) && !strcmp(a.text, "6&1A2B3C4D&0") && a.function == 0);
    CHECK(parse("6&1A2B3C4D&0&001f", &b) && !strcmp(a.text, b.text) && b.function == 0x1F);
    CHECK(parse("9&37C7554&0&0001", &a) && !strcmp(a.text, "9&37C7554&0") && a.function == 1);
    CHECK(parse("12345678&12345678&12345678&0001", &a) && !strcmp(a.text, "12345678&12345678&12345678"));
    for (i = 0; i < sizeof(refused) / sizeof(refused[0]); i++) {
        if (parse(refused[i], &a)) printf("  accepted: %s\n", refused[i]);
        CHECK(!parse(refused[i], &a));
    }
    CHECK(!tg_parent_of(cut, sizeof(cut) / sizeof(cut[0]), &a));
    CHECK(!tg_parent_of(cut, 0, &a));
    end("only an instance id with its parent's prefix names a parent");
}

/* ---------------------------------------------------------------- members */

static struct tg_member *list;

struct node {
    struct tg_member m;
    int button;                     /* what the member's queue last said */
};

/* The one pointer the system shows: the member whose button is down. */
static struct node *down;

static void node(struct node *n, const char *tag, int kind, const char *id)
{
    memset(n, 0, sizeof(*n));
    n->m.tag = tag;
    n->m.kind = (tw_u8)kind;
    CHECK(parse(id, &n->m.parent));
}

static void publish(struct node *n, int button)
{
    n->button = button;
    if (button) {
        CHECK(!down || down == n);  /* the last owner's release is out */
        down = n;
    } else if (down == n) down = NULL;
}

/* A frame as the driver serves it. Returns whether it was taken. */
static int frame(struct node *n, int active)
{
    if (!tg_frame(&n->m, active)) return 0;
    if (active || n->button) publish(n, active);
    if (!active) tg_release(list, &n->m);
    return 1;
}

/* A stop, a suspend or a removal: the reset releases, then the member leaves. */
static void leave(struct node *n)
{
    if (n->button) publish(n, 0);
    tg_leave(&list, &n->m);
}

#define PARENT_A "6&1A2B3C4D&0&"
#define PARENT_B "6&1A2B3C4E&0&"

static void test_forming(void)
{
    struct node pen, touch, pen2, touch2, other;
    begin();
    list = NULL;
    node(&pen, "tab1", TG_PEN, PARENT_A "0000");
    node(&touch, "tab1", TG_TOUCH, PARENT_A "0001");
    CHECK(tg_join(&list, &pen.m) == TG_ALONE && !pen.m.partner);
    CHECK(tg_join(&list, &touch.m) == TG_FORMED);
    CHECK(pen.m.partner == &touch.m && touch.m.partner == &pen.m);
    CHECK(tg_join(&list, &pen.m) == TG_FORMED && list == &touch.m && !pen.m.next);
    end("a pen and a touch function of one parent form a group");

    begin();
    node(&pen2, "tab1", TG_PEN, PARENT_B "0000");
    node(&touch2, "tab1", TG_TOUCH, PARENT_B "0001");
    CHECK(tg_join(&list, &touch2.m) == TG_ALONE && !touch2.m.partner);
    CHECK(tg_join(&list, &pen2.m) == TG_FORMED);
    CHECK(pen2.m.partner == &touch2.m && pen.m.partner == &touch.m);
    end("two identical tablets form two groups and none across them");

    begin();
    node(&other, "tab2", TG_TOUCH, PARENT_A "0002");
    CHECK(tg_join(&list, &other.m) == TG_ALONE && !other.m.partner && pen.m.partner == &touch.m);
    tg_leave(&list, &other.m);
    node(&other, "tab1", TG_TOUCH, PARENT_A "0002");
    CHECK(tg_join(&list, &other.m) == TG_MANY);
    CHECK(!pen.m.partner && !touch.m.partner && !other.m.partner && pen2.m.partner);
    tg_leave(&list, &other.m);
    CHECK(pen.m.partner == &touch.m && touch.m.partner == &pen.m);
    end("another tag stays out, and two touch functions leave each member alone");

    begin();
    tg_leave(&list, &touch.m);
    CHECK(!pen.m.partner && !touch.m.partner && !touch.m.joined);
    tg_leave(&list, &touch.m);
    node(&other, "tab1", TG_PEN, PARENT_A "0001");
    CHECK(tg_join(&list, &other.m) == TG_ALONE && !other.m.partner);
    tg_leave(&list, &other.m);
    node(&other, "tab1", TG_TOUCH, PARENT_A "0000");
    CHECK(tg_join(&list, &other.m) == TG_MANY && !pen.m.partner);
    tg_leave(&list, &other.m);
    tg_leave(&list, &pen.m);
    tg_leave(&list, &pen2.m);
    tg_leave(&list, &touch2.m);
    CHECK(!list);
    end("members leave, two pens form nothing, and one function number is not two functions");
}

static void test_arbitration(void)
{
    struct node pen, touch;
    int i;
    list = NULL;
    down = NULL;
    node(&pen, "tab1", TG_PEN, PARENT_A "0000");
    node(&touch, "tab1", TG_TOUCH, PARENT_A "0001");
    tg_join(&list, &pen.m);
    tg_join(&list, &touch.m);

    begin();
    CHECK(frame(&pen, 1));
    CHECK(!frame(&touch, 1) && !frame(&touch, 0) && !frame(&touch, 1) && !touch.button);
    CHECK(frame(&pen, 1) && frame(&pen, 0) && !pen.button);
    CHECK(frame(&touch, 1) && touch.button);
    end("the pen first: touch waits for the pen's release");

    begin();
    CHECK(!frame(&pen, 1));
    /* A stationary contact sends nothing, however long. */
    for (i = 0; i < 1000; i++) CHECK(!frame(&pen, 1));
    CHECK(frame(&touch, 0) && !touch.button);
    CHECK(!frame(&touch, 0));                           /* nothing owned, nothing to say */
    CHECK(frame(&pen, 1) && pen.button);
    end("touch first: the pen waits, without a time limit, for the last contact's lift");

    /* The pen's expiry: its release, then the owner. */
    begin();
    publish(&pen, 0);
    CHECK(tg_release(list, &pen.m) == TG_ALONE);
    CHECK(frame(&touch, 1));
    CHECK(!frame(&pen, 1));
    end("an expired pen gives way to touch");

    begin();
    leave(&touch);
    CHECK(frame(&pen, 1));
    CHECK(tg_join(&list, &touch.m) == TG_FORMED && !frame(&touch, 1));
    leave(&pen);
    CHECK(!pen.m.joined && !pen.m.owns);
    CHECK(frame(&touch, 1) && frame(&touch, 0) && frame(&touch, 0));
    end("a member that leaves gives up the pointer, and the other runs alone");

    /* Both are in a gesture when they become partners: each keeps its own to the release. */
    begin();
    down = NULL;
    tg_leave(&list, &touch.m);
    node(&pen, "tab1", TG_PEN, PARENT_A "0000");
    node(&touch, "tab1", TG_TOUCH, PARENT_A "0001");
    tg_join(&list, &pen.m);
    CHECK(tg_frame(&pen.m, 1));
    CHECK(tg_join(&list, &touch.m) == TG_FORMED);
    CHECK(!tg_frame(&touch.m, 1) && tg_frame(&pen.m, 0));
    CHECK(tg_release(list, &pen.m) == TG_ALONE);
    CHECK(tg_frame(&touch.m, 1));
    {
        struct node third;
        node(&third, "tab1", TG_TOUCH, PARENT_A "0002");
        CHECK(tg_join(&list, &third.m) == TG_MANY);
        CHECK(tg_frame(&pen.m, 1) && tg_frame(&touch.m, 1));
        tg_leave(&list, &third.m);
        CHECK(pen.m.owns && touch.m.owns);
        /* A group never has two owners: they stay alone until one of them releases. */
        CHECK(!pen.m.partner && !touch.m.partner);
        CHECK(tg_join(&list, &pen.m) == TG_WAITS);
        CHECK(tg_frame(&pen.m, 0) && tg_frame(&touch.m, 1));
        CHECK(tg_release(list, &pen.m) == TG_FORMED && pen.m.partner == &touch.m);
        CHECK(!tg_frame(&pen.m, 1) && tg_frame(&touch.m, 0));
        CHECK(tg_release(list, &touch.m) == TG_ALONE && pen.m.partner);
        CHECK(tg_frame(&pen.m, 1) && !tg_frame(&touch.m, 1));
    }
    end("members that become partners inside a gesture keep it to its release");
}

int main(void)
{
    test_ids();
    test_forming();
    test_arbitration();
    printf("%d failures\n", failures);
    return failures != 0;
}
