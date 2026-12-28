#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# Host tests of src/core/touch/bind (record 0030, section 11.1).
set -e
cd "$(dirname "$0")"
OUT=${OUT:-../../../../../build/host-tbind}
mkdir -p "$OUT"
CFLAGS="-std=c89 -pedantic -Wall -Wextra -Werror -O2"

python3 ../gen_tbprof.py --check
echo "PASS tbprof.inc is current with touch-profiles.tsv"
python3 tgenprof.py "$OUT/gen"
# A generator that takes any range as covering a revision must fail the revision cases.
# The copy runs from $OUT, so it is given the folder of the generator it stands for.
sed "s|^BIND = .*|BIND = Path('$(cd .. && pwd)')|" ../gen_tbprof.py > "$OUT/gen_here.py"
sed 's/return any(lo <= rev <= hi for lo, hi in ranges)/return bool(ranges)/' "$OUT/gen_here.py" > "$OUT/gen_anyrev.py"
if cmp -s "$OUT/gen_here.py" "$OUT/gen_anyrev.py"; then
    echo "FAIL the anyrev mutation did not apply"
    exit 1
fi
status=0
python3 tgenprof.py "$OUT/gen-anyrev" "$OUT/gen_anyrev.py" > "$OUT/gen-anyrev.log" 2>&1 || status=$?
if [ "$status" -ne 1 ] || ! grep -Fq 'a revision covered for one class only' "$OUT/gen-anyrev.log" ||
   grep -Fq 'generator refused' "$OUT/gen-anyrev.log"; then
    cat "$OUT/gen-anyrev.log"
    echo "FAIL the anyrev mutation did not fail the revision coverage case"
    exit 1
fi
echo "PASS the anyrev mutation fails: a revision covered for one class only"
# The fixture table has no rows for the untried ids of the shipped list.
grep -v ' untried' ../../../../include/touch-ids.txt > "$OUT/tbfix-ids.txt"
python3 ../gen_tbprof.py --table tfixture.tsv --ids "$OUT/tbfix-ids.txt" --out "$OUT/tbfix.inc"

gcc $CFLAGS -I"$OUT" -o "$OUT/tbtest" tbtest.c ../tbind.c
"$OUT/tbtest"

# planted NAME SED-EXPRESSION EXPECTED-FAILING-CHECK: a sed-altered tbind.c must build and
# fail the named check.
planted()
{
    sed "$2" ../tbind.c > "$OUT/tbind_$1.c"
    if cmp -s ../tbind.c "$OUT/tbind_$1.c"; then
        echo "FAIL the $1 mutation did not apply"
        exit 1
    fi
    gcc $CFLAGS -I.. -I"$OUT" -o "$OUT/tbtest_$1" tbtest.c "$OUT/tbind_$1.c"
    status=0
    "$OUT/tbtest_$1" > "$OUT/tbtest-$1.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "$3" "$OUT/tbtest-$1.log"; then
        cat "$OUT/tbtest-$1.log"
        echo "FAIL the $1 mutation did not fail: $3"
        exit 1
    fi
    echo "PASS the $1 mutation fails: $3"
}

# A bcd range that outranks the interface scope.
planted precedence 's/(p->mi != TB_MI_ANY ? 4 : 0) + (p->bcd_any ? 0 : 2)/(p->mi != TB_MI_ANY ? 2 : 0) + (p->bcd_any ? 0 : 4)/' \
    'OV(TB_MI_WHOLE, 0x0105, 3), "whole")'
# A descriptor whose bLength runs past the end of what was read.
planted truncated 's/ || p\[0\] > len - off) return TB_SEL_DESC_LENGTH;/) return TB_SEL_DESC_LENGTH;/' \
    'sel(-1, TB_TRANSPORT_HID, &s) == TB_SEL_DESC_LENGTH'
# A "*" vendor row that takes a HID class interface.
planted vendorhid 's/cls == TB_CLASS_ANY ? f->cls == 3 :/cls == TB_CLASS_ANY ? 0 :/' \
    'sel(-1, TB_TRANSPORT_VENDOR, &s) == TB_SEL_CLASS'
# A read-back retry that re-sends the IN alone.
planted checkpair 's/is_out(steps\[j - 1\].kind)/is_out(steps[j].kind)/' \
    'f.pos == 5 && !f.wrong && f.waited == 20 && r.reply_step == 1'
# A disconnect retried as an ordinary failure.
planted goneretry 's/while (st != TB_IO_OK \&\& st != TB_IO_GONE \&\& /while (st != TB_IO_OK \&\& /' \
    'run(st, 3, TB_MODE_START, mode_gone, NS(mode_gone), &f, &r, &io) == TB_RUN_GONE'
# A function recovery that sends the device requests.
planted replay 's/if (s->replay == TB_REPLAY_WHOLE) return !function_mode(mode);/if (s->replay == TB_REPLAY_WHOLE) return 1;/' \
    'f.pos == 1 && !f.wrong && !f.waits && r.skipped_whole == 3'
# A reply handed to the capture before its CHECK passes.
planted earlycapture 's/} else if (checked_by(steps, n, i) < 0) {/} else if (checked_by(steps, n, i) < n) {/' \
    '!f.captures'
# A function start that sends the device requests.
planted functionstart 's/if (s->replay == TB_REPLAY_WHOLE) return !function_mode(mode);/if (s->replay == TB_REPLAY_WHOLE) return mode != TB_MODE_RECOVERY_FUNCTION;/' \
    'f.pos == 2 && !f.wrong && f.waited == 150 && r.skipped_whole == 3 && f.logs == 3'
# A device request accepted outside a whole step.
planted devicerecip 's/    if (recip == 0 \&\& s->replay != TB_REPLAY_WHOLE \&\&/    if (0 \&\& recip == 0 \&\& s->replay != TB_REPLAY_WHOLE \&\&/' \
    'run(bad, 1, TB_MODE_START_FUNCTION, none, 0, &f, &r, &io) == TB_RUN_BAD_STEP'
# Two CHECK lists of one IN accepted.
planted twochecks 's/            if (steps\[k\].kind == TB_STEP_CHECK) return 0;/            if (steps[k].kind == TB_STEP_N) return 0;/' \
    'TB_RUN_BAD_STEP && r.step == 3 &&'

# Pass-through (record 0030, section 6.1).
PASS_WITH="../../core/descbuild.c"
gcc $CFLAGS -fsanitize=address,undefined -fno-sanitize-recover=all -o "$OUT/tptest" tptest.c ../tpass.c $PASS_WITH
"$OUT/tptest"

# passfault NAME SED-EXPRESSION EXPECTED-FAILING-CHECK: planted() for tpass.c.
passfault()
{
    sed "$2" ../tpass.c > "$OUT/tpass_$1.c"
    if cmp -s ../tpass.c "$OUT/tpass_$1.c"; then
        echo "FAIL the $1 mutation did not apply"
        exit 1
    fi
    sed -i 's|"tpass.h"|"../tpass.h"|' "$OUT/tpass_$1.c"
    gcc $CFLAGS -I. -o "$OUT/tptest_$1" tptest.c "$OUT/tpass_$1.c" $PASS_WITH
    status=0
    "$OUT/tptest_$1" > "$OUT/tptest-$1.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "$3" "$OUT/tptest-$1.log"; then
        cat "$OUT/tptest-$1.log"
        echo "FAIL the $1 mutation did not fail: $3"
        exit 1
    fi
    echo "PASS the $1 mutation fails: $3"
}

# Report ID items copied with the device's id.
passfault sameid 's/if (it.type == GLOBAL \&\& it.tag == G_ID) {/if (0) {/' 'BUILD(composite, 1) == TP_OK'
# Global state from before the collection not written.
passfault inherited 's/        if (st->g\[tag\].set)/        if (0)/' 'BUILD(carried, 0) == TP_OK'
# The usage before the opening Collection item lost.
passfault opening 's/put_item(s, 0x08, opening_usage(a), 4);/;/' 'BUILD(composite, 1) == TP_OK'
# An id shared by two collections admitted.
passfault sharedid 's/ROLE_PASS)) shared = 1;/ROLE_PASS)) shared = 0;/' 'BUILD(same_type, 0) == TP_SHARED_ID'
# An id a served collection uses for another type admitted.
passfault servedid 's/ \&\& w->served\[id\]) shared = 1;/ \&\& w->served[id]) shared = 0;/' \
    'BUILD(other_type, 0) == TP_SHARED_ID'
# A Pop of state pushed outside the collection admitted.
passfault outsidepop 's/if (it.type == GLOBAL \&\& it.tag == G_POP \&\& a->sp < base) return TP_PUSH_POP;//' \
    'BUILD(pop_and_push, 0) == TP_PUSH_POP'
# A Push left open at the end admitted.
passfault openpush 's/if (!a->depth \&\& a->sp != base) return TP_PUSH_POP;//' 'BUILD(open_push, 0) == TP_PUSH_POP'
# The bit position left out of the check.
passfault bitoffset 's/    return x->off == y->off;/    return 1;/' \
    'altered(generated_len + 28, 2) == TP_MISMATCH'
# The unit and physical range left as the last passed collection had them.
passfault noreset 's/0x35, 0, 0x45, 0, 0x55, 0, 0x65, 0 /0x35, 0 /' 'BUILD(composite, 1) == TP_OK'
# The lengths of another report type.
passfault wrongtype 's/tw_u16 bits = w->a.bits\[t\]\[id\];/tw_u16 bits = w->a.bits[TP_INPUT][id];/' \
    'map.bytes[TP_OUTPUT][4] == 2'
# The limit not held.
passfault room 's/if (st == TP_OK \&\& s.len > cap) st = TP_ROOM;//' 'len - 1, &map, &work) == TP_ROOM'
# A mouse passed on a device whose mode feature gives it to the engine.
passfault modemouse 's/return mode ? ROLE_SERVED : ROLE_PASS;/return mode ? ROLE_PASS : ROLE_PASS;/' 'BUILD(mouse, 1) == TP_NONE'
# A vendor collection passed.
passfault vendorpage 's/    return 0;                                   \/\* vendor.*/    return (usage >> 16) >= 0xFF00UL ? ROLE_PASS : 0;/' \
    'BUILD(alone, 0) == TP_NONE'
# The oldest entry dropped although it is the last of its id.
passfault oldest 's/if (j < q->count \&\& join(q, map, i, j, way)) return;/if (j < q->count \&\& (take(q, 0), way < ROOM_WAYS || join(q, map, i, j, way))) return;/' 'r && r[0] == 5'
# The newest entry dropped.
passfault newest 's/if (j < q->count \&\& join(q, map, i, j, way)) return;/if (j < q->count \&\& (take(q, q->count - 1), way < ROOM_WAYS || join(q, map, i, j, way))) return;/' 'r && r[1] == 0'
# A relative report replaced by a later one.
passfault replaced 's/    if (map->unsummed\[id\]) {/    if (1) {/' \
    'x == 1000 && y == -1000'
# Buttons left out of what two joined reports must share.
passfault samestate 's/if (way == MERGE_SAME \&\& /if (0 \&\& /' 'q.count != 0'
# An unsigned maximum read as a signed one.
passfault signedmax 's/    if (lo >= 0 \&\& w->s.g\[G_LMAX\].raw) {/    if (lo >= 0 \&\& hi > 0) {/' 'map.rel[0].hi == 255'
# A sum not held to the range.
passfault nocut 's/^        if (b <= r->hi \&\& a <= r->hi - b) return a + b;/        return a + b;/' \
    'r[4] == at[k].sum && r[1] == at[k].low'
# A full-width unsigned field held to the signed range.
passfault signedtop 's/^        if (top > w->s.g\[G_LMAX\].raw) top = /        top \&= 0x7FFFFFFFUL; if (top > w->s.g[G_LMAX].raw) top = /' \
    'r[4] == at[k].sum && r[1] == at[k].low'
# A reset's own reports given way.
passfault notkept 's/    q->kept = q->count;//' 'r && r[0] == map.up[id] && !r[1]'
# A descriptor refused for its relative fields.
passfault relfields 's/        map->unsummed\[map->up\[w->s.g\[G_ID\].raw\]\] = 1;/        map->ids = 255;/; s/    if (st == TP_OK \&\& s.len > cap) st = TP_ROOM;/    if (st == TP_OK \&\& (s.len > cap || map->ids == 255)) st = TP_ROOM;/' \
    'BUILD(wheels, 0) == TP_OK'
# More input ids admitted than one reset can release.
passfault inputids 's/return inputs > TP_QLEN ? TP_IDS : TP_OK;/return inputs > 250 ? TP_IDS : TP_OK;/' 'admitted == TP_QLEN'
# An all-zero report queued where zero names a control.
passfault zerokey 's/ \&\& !w->zero_key\[id\] \&\&/ \&\&/' '!map.release[4]'

# Groups (record 0030, section 7.2).
gcc $CFLAGS -fsanitize=address,undefined -fno-sanitize-recover=all -o "$OUT/tgtest" tgtest.c ../tgroup.c
"$OUT/tgtest"

# groupfault NAME SED-EXPRESSION EXPECTED-FAILING-CHECK: planted() for tgroup.c.
groupfault()
{
    sed "$2" ../tgroup.c > "$OUT/tgroup_$1.c"
    if cmp -s ../tgroup.c "$OUT/tgroup_$1.c"; then
        echo "FAIL the $1 mutation did not apply"
        exit 1
    fi
    sed -i 's|"tgroup.h"|"../tgroup.h"|' "$OUT/tgroup_$1.c"
    gcc $CFLAGS -I. -o "$OUT/tgtest_$1" tgtest.c "$OUT/tgroup_$1.c"
    status=0
    "$OUT/tgtest_$1" > "$OUT/tgtest-$1.log" 2>&1 || status=$?
    if [ "$status" -ne 1 ] || ! grep -Fq "$3" "$OUT/tgtest-$1.log"; then
        cat "$OUT/tgtest-$1.log"
        echo "FAIL the $1 mutation did not fail: $3"
        exit 1
    fi
    echo "PASS the $1 mutation fails: $3"
}

# An id without the parent's prefix taken as evidence.
groupfault bareid 's/if (field != 3 || digits != 4) {/if (digits != 4) {/' '!parse(refused[i], &a)'
# The parent left out: the same function numbers under two parents.
groupfault noparent 's/ \&\& same_text(a->parent.text, b->parent.text);/;/' '== TG_ALONE && !touch2.m.partner'
# The tag left out.
groupfault notag 's/return same_text(a->tag, b->tag) \&\& /return /' 'pen.m.partner == &touch.m'
# Two candidates: the last one taken.
groupfault firstpartner 's/if (pens > 1 || touches > 1 || /if (/' 'tg_join(&list, &other.m) == TG_MANY'
# Ownership taken from its owner.
groupfault steal 's/if (m->partner \&\& (m->partner->owns || !active)) return 0;/if (m->partner \&\& !active) return 0;/' \
    '!frame(&touch, 1) && !frame(&touch, 0)'
# A member that leaves keeps the pointer.
groupfault keepowner 's/m->joined = m->owns = 0;/m->joined = 0;/' '!pen.m.joined && !pen.m.owns'
# A partner found in the middle of a gesture loses the release.
groupfault midgesture 's/        p->partner = NULL;/        p->partner = NULL; p->owns = 0;/' \
    'pen.m.owns && touch.m.owns'
# Two members in a gesture of their own paired at once.
groupfault twoowners 's/    if (pen->owns \&\& touch->owns) return TG_WAITS;//' '!pen.m.partner && !touch.m.partner'
# The pairing that waits forgotten at the release.
groupfault nolatepair 's/    return pair(list, m) == TG_FORMED ? TG_FORMED : TG_ALONE;/    return list ? TG_ALONE : TG_ALONE;/' \
    'tg_release(list, &pen.m) == TG_FORMED'
echo "PASS bind host tests"
