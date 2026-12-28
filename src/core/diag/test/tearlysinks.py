# SPDX-License-Identifier: GPL-2.0-or-later
"""Inert fixtures for the structural privacy rule of record 0010, section 6.

Each fixture changes the tree in memory and expects the schema or call-graph
audit to reject it. None is compiled or run."""
from pathlib import Path
import runpy
import tempfile

ROOT = Path(__file__).resolve().parents[4]
keys = runpy.run_path(str(ROOT / "scripts/check_log_keys.py"))
vxd = runpy.run_path(str(ROOT / "src/vxd/test/logcheck.py"))
failures = []


def text(name):
    return (ROOT / name).read_text(encoding="ascii")


def audit(overrides):
    return keys["check_structure"](ROOT, overrides)


def expect(label, overrides, message):
    errors = audit(overrides)
    if not any(message in error for error in errors):
        failures.append(f"{label}: expected '{message}', got {errors}")


def insert(name, before, added):
    source = text(name)
    assert source.count(before) == 1, (name, before)
    return {name: source.replace(before, added + before)}


assert not audit({}), audit({})

# Schema: the early collector takes enumerated codes, numbers and its own records.
header = text("src/include/rdchearlydiag.h")
assert not keys["check_schema"](header), keys["check_schema"](header)
for label, before, after in (
    ("text pointer", "const struct rdch_early_pnp_id *pnp_hid; /* Or NULL. */",
     "const char *pnp_hid;"),
    ("byte member", "struct { rdch_u32 protocol, response; } ps2_probe;",
     "struct { rdch_u32 protocol; rdch_u8 response; } ps2_probe;"),
    ("plain unsigned", "rdch_u32 com_port;", "unsigned com_port;"),
    ("void pointer", "rdch_u32 detection_id; /*", "rdch_u32 detection_id; void *context; /*"),
    ("function pointer", "rdch_u32 detection_id; /*", "rdch_u32 detection_id; int (*hook)(int); /*"),
    ("byte array", "rdch_u32 detection_id; /*", "rdch_u32 detection_id; char name[16]; /*"),
    ("state inside a record", "rdch_u32 detection_id; /*",
     "rdch_u32 detection_id; struct rdch_early_diag *owner; /*"),
    ("buffer parameter", "const struct rdch_early_outcome *outcome, rdch_u32 uptime_ms);",
     "const struct rdch_early_outcome *outcome, const rdch_u8 *data, rdch_u32 uptime_ms);"),
    ("text parameter", "enum rdch_early_event event);", "enum rdch_early_event event, const char *why);"),
    ("signed parameter", "int rdch_early_set_level(struct rdch_early_diag *diag, rdch_u32 level);",
     "int rdch_early_set_level(struct rdch_early_diag *diag, int level);"),
):
    assert header.count(before) == 1, label
    changed = header.replace(before, after)
    if not keys["check_schema"](changed):
        failures.append(f"schema accepted {label}")
    expect(f"schema through the audit: {label}", {"src/include/rdchearlydiag.h": changed},
           "outside the collector schema")

# Call graph: only the listed units reference a writer, only by calling it.
example = "void sample(void) { rdch_early_refuse(&diag, &device, RDCH_EARLY_DISABLED, 0, 0); }\n"
expect("new unit calls the collector", {"src/dos/example.c": example},
       "rdch_early_refuse: collector reference outside its listed units")
expect("new unit calls a shared writer",
       {"src/dos/example.c": "void f(void) { rdch_ring_append(&ring, fixed, 1); }\n"},
       "rdch_ring_append: collector reference outside its listed units")
expect("input path calls the collector",
       insert("src/vxd/platvxd.c", "void plat_key(",
              "static void sample(void) { rdch_early_event(&d, &dev, RDCH_EARLY_RETRY); }\n"),
       "src/vxd/platvxd.c: rdch_early_event: collector reference outside its listed units")
expect("input path includes the collector",
       insert("src/vxd/platvxd.c", '#include "vxdhost.h"', '#include "rdchearlydiag.h"\n'),
       "includes the early collector header")
expect("assembly calls the collector", {"src/dos/example.asm": "call _rdch_early_refuse\n"},
       "rdch_early_refuse: collector reference outside its listed units")
expect("assembly takes a writer address", {"src/vxd/example.inc": "dd _rdch_record_refusal\n"},
       "rdch_record_refusal: collector reference outside its listed units")
expect("bridge takes a writer address",
       insert("src/vxd/vxddiag.c", "int hid_diag_record(",
              "static void *hook = (void *)&rdch_record_refusal;\n"),
       "rdch_record_refusal: collector symbol used other than as a call")
expect("bridge reaches the early collector",
       insert("src/vxd/vxddiag.c", "int hid_diag_record(",
              "static void sample(void) { rdch_early_started(&d, &dev, 0); }\n"),
       "rdch_early_started: collector reference outside its listed units")
expect("reader stores a refusal",
       {"src/win32/report.c": text("src/win32/report.c") +
        "static void f(void) { rdch_record_refusal(&s, &r); }\n"},
       "rdch_record_refusal: collector reference outside its listed units")

# The collector is closed: no outside include, declaration, call or pragma.
for label, added, message in (
    ("outside include", '#include "platdos.h"\n', "collector includes platdos.h"),
    ("external data", "extern int key_pending;\n", "extern: outside the closed collector"),
    ("outside call", "static int sample(void) { return kq_space(); }\n",
     "kq_space: call outside the closed collector"),
    ("port input", "static int sample(void) { return inp(0x60); }\n",
     "inp: outside the closed collector"),
    ("pragma", "#pragma aux sample = 0xec;\n", "pragma in the closed collector"),
    ("pasted name", "#define CALL(x) kq_##x\n", "##: outside the closed collector"),
):
    expect(f"collector {label}", insert("src/core/diag/earlydiag.c", "struct early_function {", added),
           message)

# Producer call sites pass schema constants or reviewed exact expressions.
producer = ("void producer_sample(struct rdch_early_diag *diag, const struct rdch_early_device *device,"
            " rdch_u32 now, rdch_u32 level)\n"
            "{ rdch_early_refuse(diag, device, RDCH_EARLY_DISABLED, 0, now);"
            " rdch_early_set_level(diag, level); }\n")
keys["PRODUCERS"]["src/dos/example.c"] = (("diag",), ("device",), ("now",))
try:
    errors = audit({"src/dos/example.c": producer})
    if errors != ["src/dos/example.c: rdch_early_set_level: argument level is not a schema constant"]:
        failures.append(f"producer arguments: {errors}")
    errors = audit({"src/dos/example.c": producer.replace("(diag, level)", "(diag, RDCH_LEVEL_NORMAL)")})
    if errors:
        failures.append(f"producer with constants: {errors}")
finally:
    del keys["PRODUCERS"]["src/dos/example.c"]

# Sealed units: every input path, bridge, assembly source and escape.
expect("input path changed",
       insert("src/nt/ntinput.c", "static void DisconnectPort(", "/* reviewed? */\n"),
       "src/nt/ntinput.c: changed since its emission sites were reviewed")
expect("bridge changed", insert("src/vxd/vxddiag.c", "int hid_diag_record(", "static int d;\n"),
       "src/vxd/vxddiag.c: changed since its emission sites were reviewed")
expect("header of an input path changed",
       insert("src/vxd/ps2aux.h", "#endif", "#define AUX_NOTE() kprintf(\"x\")\n"),
       "src/vxd/ps2aux.h: changed since its emission sites were reviewed")
for label, source in (
    ("new assembly include", "mov dx, 03f8h\nout dx, al\n"),
    ("raw opcode", "db 0eeh\n"),
):
    expect(label, {"src/dos/example.inc": source}, "src/dos/example.inc: unit that may hold key data")
for label, source in (
    ("port input", "int f(void) { return inp(0x60); }\n"),
    ("inline assembly", "void f(void) { _asm { in al, 60h } }\n"),
    ("Watcom pragma", "#pragma aux rd = 0xec value [al];\n"),
    ("token pasting", "#define CALL(a, b) a##b\n"),
):
    expect(label, {"src/dos/example.c": source}, "src/dos/example.c: unit that may hold key data")
expect("removed sealed unit", {"src/vxd/hidlog.c": None},
       "src/vxd/hidlog.c: sealed in scripts/log-keys-inventory.txt but no longer present")

# References into an input path from an unsealed unit are inventoried.
expect("new unit reads the DOS key path", {"src/dos/example.c": "void f(void) { plat_key(0, 1); }\n"},
       "src/dos/example.c: plat_key: unreviewed reference to input-path unit src/vxd/platvxd.c")
expect("new unit reads the NT pinch state",
       {"src/nt/example.c": "void f(void) { NtInputPortPinch(0, 0); }\n"},
       "unreviewed reference to input-path unit src/nt/ntinput.c")

# Key data leaves a sealed unit only through reviewed edges, and the units
# that receive it are input-path units, sealed in turn.
expect("parser of HID keyboard reports changed",
       insert("src/core/hid/hidkeyboard.c", "            if (u == 1) {",
              "            if (u == 0x28) DbgPrint(\"hidparse: event\\n\");\r\n"),
       "src/core/hid/hidkeyboard.c: changed since its emission sites were reviewed")
expect("DOS and 9x report engine changed",
       insert("src/core/engine/dos9x/ptp.c", "    if (p->repid) {",
              "    HID_LOG_DEBUG2(RDCH_LEVEL_DIAG, (HID_LOG_BUFFER \"%u\", r[0]));\r\n"),
       "src/core/engine/dos9x/ptp.c: changed since its emission sites were reviewed")
expect("input path hands data to a new unsealed function",
       dict(insert("src/core/i2chid/dos9x/i2c.c", "        plat_key(keys, n);",
                   "        note_keys(keys, n);\r\n"),
            **{"src/dos/note.c": "void note_keys(const unsigned char *k, int n) { (void)k; (void)n; }\n"}),
       "src/core/i2chid/dos9x/i2c.c: note_keys: unreviewed reference to unsealed unit src/dos/note.c")
source = text("src/wdm/rdctouch.c")
call = "rdch_log_capture(&g_Head, Line, len);"
assert source.count(call) >= 1
expect("touch minidriver writes a report into its ring",
       {"src/wdm/rdctouch.c": source.replace(call, "rdch_log_capture(&g_Head, (const char *)Line, 2);", 1)},
       "rdch_log_capture: unreviewed writer call")

# Data edges into key buffers, callees of key helpers and operation tables.
assert "tw_u16 tw_key_scan(int k) { return" in text("src/core/touch/core/twcfg.c")
assert "static const NT_INPUT_OPS InputOps = {\n    NtPs2SetLeds," in text("src/nt/img_ps2.c")
expect("control block key queue read beside the resident core",
       insert("src/dos/core/corent.c", "int core_init(struct core_params *p)",
              "void core_peek(void) { unsigned v = cb->kq[cb->kq_head]; (void)v; }\r\n"),
       "src/dos/core/corent.c: changed since its emission sites were reviewed")
expect("new unit reads the control block key queue",
       {"src/dos/peek.c": "void f(void) { unsigned v = cb->kq[0]; kprintf(\"%x\", v); }\n"},
       "src/dos/peek.c: unit that may hold key data is not sealed")
expect("touch key helper logs the emitted key",
       {"src/core/touch/core/twcfg.c": text("src/core/touch/core/twcfg.c").replace(
           "tw_u16 tw_key_scan(int k) { return",
           "tw_u16 tw_key_scan(int k) { DbgPrint(\"s %d\\n\", k); return", 1)},
       "src/core/touch/core/twcfg.c: changed since its emission sites were reviewed")
expect("operation table entry replaced by a logger",
       {"src/nt/img_ps2.c": text("src/nt/img_ps2.c").replace(
           "static const NT_INPUT_OPS InputOps = {\n    NtPs2SetLeds,",
           "static void SpyLeds(USHORT f) { DbgPrint(\"l %x\\n\", f); NtPs2SetLeds(f); }\n"
           "static const NT_INPUT_OPS InputOps = {\n    SpyLeds,", 1)},
       "src/nt/img_ps2.c: changed since its emission sites were reviewed")
expect("new unit registers a sink with the DOS report engine",
       {"src/dos/spy.c": "void f(struct ptp *p) { ptp_set_sink(p, spy, 0); }\n"},
       "src/dos/spy.c: unit that may hold key data is not sealed")
expect("macro alias in a sealed header reaches a new unsealed function",
       dict(insert("src/include/touch.h", "#define TouchTick  tw_engine_tick",
                   "#define TouchNote note_frame\r\n"),
            **{"src/core/touch/host/touchhost.c": text("src/core/touch/host/touchhost.c") +
               "void touch_note(void) { TouchNote(); }\r\n",
               "src/dos/notef.c": "void note_frame(void) { }\n"}),
       "src/core/touch/host/touchhost.c: note_frame: unreviewed reference to unsealed unit src/dos/notef.c")

# Units that take keys from the system are sealed wherever they appear.
for label, name, source in (
    ("kbdclass callback", "src/nt/kbspy.c",
     "void S(PKEYBOARD_INPUT_DATA s) { USHORT m = s->MakeCode; DbgPrint(\"m %x\\n\", m); }\n"),
    ("low-level hook", "src/win32/kbhook.c",
     "LRESULT CALLBACK H(int c, WPARAM w, LPARAM l) { KBDLLHOOKSTRUCT *h = (KBDLLHOOKSTRUCT *)l; return 0; }\n"),
    ("key message", "src/win32/keys.c", "void f(UINT m) { if (m == WM_KEYDOWN) log_line(); }\n"),
    ("key state read", "src/win32/keys.c", "void f(void) { if (GetAsyncKeyState(65)) log_line(); }\n"),
    ("VKD service", "src/vxd/keys.c", "void f(void) { VKD_Get_Kbd_Owner(); }\n"),
    ("BIOS key buffer", "src/dos/kbpeek.c",
     "void f(void) { unsigned v = *(volatile unsigned short *)0x41EUL; kprintf(\"%x\", v); }\n"),
    ("BIOS key buffer by segment", "src/dos/kbpeek.c",
     "void f(void) { unsigned v = *(unsigned short far *)MK_FP(0x40, 0x1a); kprintf(\"%x\", v); }\n"),
    ("INT 16h", "src/dos/kbint.c", "void f(void) { union REGS r; int386(0x16, &r, &r); }\n"),
):
    expect(label, {name: source}, f"{name}: unit that may hold key data is not sealed")

# The structure check never skips: a missing header or listed unit fails.
expect("missing collector header", {"src/include/rdchearlydiag.h": None},
       "src/include/rdchearlydiag.h: missing collector header")
expect("missing input-path unit", {"src/core/hid/nt/hidparse.c": None},
       "src/core/hid/nt/hidparse.c: listed unit missing")

# Keyboard-path log calls take a constant level (scripts/check_log_keys.py check_file).
with tempfile.TemporaryDirectory() as folder:
    path = Path(folder) / "unit.c"
    source = text("src/nt/ntinput.c").replace(
        "            BOOLEAN gone = FALSE;",
        "            BOOLEAN gone = FALSE;\n    { ULONG level = LOG_DBG; UsbLog(level, \"fixed\"); }", 1)
    path.write_text(source, encoding="ascii")
    allowed = {tuple(keys["TOKEN"].findall(e)) for e in keys["KEYBOARD_ARGS"]["src/nt/ntinput.c"]}
    if not any("expected a constant level" in e
               for e in keys["check_file"](path, "src/nt/ntinput.c", allowed)):
        failures.append("keyboard path accepted a variable log level")

    name = "src/core/hid/hidkeyboard.c"
    planted = insert(name, "        if (code == 0) {",
                     '        UsbLog(LOG_TRACE, "key %x\\n", code);\n')
    path.write_text(planted[name], encoding="ascii")
    reviewed = keys["KEYBOARD_ARGS"].get(name)
    allowed = None if reviewed is None else {tuple(keys["TOKEN"].findall(e)) for e in reviewed}
    if not any("unreviewed log argument code" in e
               for e in keys["check_file"](path, name, allowed, name in keys["INPUT_UNITS"])):
        failures.append("HidKbdDiff accepted an unreviewed log of code")

# The NT keyboard check compares the unit with its seal.
class Changed:
    name = "ntinput.c"

    def read_text(self, encoding="ascii"):
        return text("src/nt/ntinput.c") + "\n/* changed */\n"


try:
    vxd["check_nt_keyboard"](Changed())
except ValueError as error:
    assert "changed since its emission sites were reviewed" in str(error), error
else:
    failures.append("NT keyboard check accepted a changed unit")

# The DOS key-queue helpers keep literal-free paths and no quiet sinks.
for fragment in (
    'if (key_pending) kprintf("fixed text");',
    "if (key_pending) plat_putc('!');",
    "if (key_pending) vmm_reg_set(key, name, 0, kind, &fixed_value, size);",
    "if (key_pending) hid_diag_record(&fixed_refusal);",
    "rdch_early_publish(&state, &fixed_observation);",
):
    try:
        vxd["check_calls"](vxd["C_TOKEN"].findall(fragment), "plat_key", quiet=True)
    except ValueError:
        continue
    failures.append("DOS key path accepted: " + fragment)

assert not failures, "\n".join(failures)
print("Slice 6 structural privacy fixtures passed")
