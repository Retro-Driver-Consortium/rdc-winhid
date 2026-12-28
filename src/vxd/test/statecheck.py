"""Check VMM state dynalink and Windows 3.x poll recovery wiring."""
import re
from pathlib import Path

vxd = Path(__file__).resolve().parents[1]
asm = (vxd / "vxdent.asm").read_text(encoding="ascii")
guard = re.compile(
    r"_vmm_get_system_init_state:\s+pushfd\s+pop eax\s+test eax, 200h"
    r"\s+jnz _vmm_init_state\s+mov eax, -2[^\n]*\n\s+ret\b"
)
if not guard.search(asm) or asm.count("VMMCALL SVC_VMM_GetSystemInitState") != 1:
    raise SystemExit("init state: expected one dynalink behind the IF guard")

legacy_call = "return version > 0x400 ? vmm_get_system_init_state() : vmm_init_state();"
legacy_calls = []
for path in sorted(vxd.glob("*")):
    if path.suffix not in (".c", ".h", ".asm"):
        continue
    for line in path.read_text(encoding="ascii").splitlines():
        line = line.strip()
        if re.search(r"\bvmm_init_state\s*\(\s*\)", line):
            legacy_calls.append((path.name, line))
        if "_vmm_init_state" in line and (path.name != "vxdent.asm" or line not in (
                "jnz _vmm_init_state", "global _vmm_init_state", "_vmm_init_state:")):
            raise SystemExit(f"{path.name}: unexpected raw init state reference: {line}")
if legacy_calls != [("platvxd.c", legacy_call)]:
    raise SystemExit(f"init state: unexpected unguarded call sites: {legacy_calls}")

print("Init state wiring: 98/Me uses the IF guard and the legacy call is version-gated")

platvxd = (vxd / "platvxd.c").read_text(encoding="ascii")
timer_recovery = platvxd.split("static int recover_poll_timer(int can_suspend)\n{", 1)[1].split("\n}", 1)[0]
if not re.search(r"#else\s+\(void\)can_suspend;\s+if \(i2c_busy\) return 0;\s+#endif\s+"
                 r"#ifdef PKG_HID\s+mark_poll_suspended\(\);\s+poll_transition = 1;\s+#else\s+"
                 r"started = 0;\s+poll_suspended = poll_transition = 1;\s+#endif",
                 timer_recovery):
    raise SystemExit("Windows 3.x poll: timer recovery must defer suspension while I2C is busy")

poll_event = platvxd.split("void __cdecl vxd_event(", 1)[1].split("\n}", 1)[0]
v86_api = platvxd.split("void __cdecl vxd_v86api(", 1)[1].split("\n}", 1)[0]
if not re.search(r"core_poll\(\);\s+recover_after_poll\(\);", poll_event):
    raise SystemExit("Windows 3.x poll: event poll must run the recovery epilogue")
if not re.search(r"case 2:.*?core_poll\(\);.*?vmm_end_crit\(\);.*?if \(fn == 2\) recover_after_poll\(\);",
                 v86_api, re.S):
    raise SystemExit("Windows 3.x poll: V86 poll must run the recovery epilogue after leaving VMM critical")
print("Windows 3.x poll wiring: timer guard and both recovery paths are present")

root = vxd.parents[1]
inventory_text = 'no HID over I2C device in the platform inventory'
source = (root / 'src/core/i2chid/dos9x/i2c-client.inc').read_text(encoding='ascii')
record = (root / 'docs/design/0007-rdchid-vxd.md').read_text(encoding='ascii')
strings = record.split('## 12. User-visible strings', 1)[1].split('\n## 13.', 1)[0]
site = f'"{inventory_text}"' in source
if not site or f'`i2c: {inventory_text}`' not in strings:
    raise SystemExit('I2C inventory: the empty inventory message needs its record 0007 entry')
print('I2C inventory: the empty inventory message has its record 0007 entry')
