# Release layout host fixtures

Run `python -I scripts/test_package.py` from the repository root.
A Windows host run reported 63 tests, with 59 passed and 4
skipped because the host lacked file symlink privileges. The names and
settings checks both passed with no diagnostics. Draft staging and
verification accepted missing calibration and tray payloads when staged
with --allow-missing-draft. Release staging and verification refused
both missing payloads.

The settings fixtures checked the template's hanging indents in the NT,
wheel and screen sections. They checked the TouchFeedback default and
reader. RDCTOUCH loads this value into its touch engine configuration.
The 9x INFs seed SerialTouch, but RDCTSER.SYS is outside the release
layout, so the setting is inert and intentionally unlisted in SETTINGS.TXT.
The manifest fixture checked the nt-x86 rdchidi.cat tag alignment.

The layout holds no dos/ or win1-3/ folder (record 0046).

Both modern NT release folders require exactly one CatalogFile in
[Version] for every staged INF. The declaration names a non-empty
catalog in that folder, with a signed manifest row from the INF's build
package. The x86 and amd64 WDM builds stamp rdcps2.cat, rdcsmb.cat and
rdchidi.cat for their respective INF sets. The combined USB touch build
already declares rdctouch.cat and supplies a copy to each release folder.

The nt-x86 and nt-x64 catalogs are produced beside the stamped INFs
and signed by the maintainers at the release cut. Verify
signature validity and coverage. Each rdcsmb.cat must cover
RDCSKBD.INF even when staging omits that optional INF.

The release fixtures supply placeholder catalogs, build outputs and
approved wording. Both architectures exercise absent, misplaced,
duplicate and wrong CatalogFile declarations, missing and empty
catalogs, wrong manifest tags and wrong source directories. They also
exercise removal of both a catalog row and the corresponding declaration
with a matching inventory. Draft staging removes declarations when
their catalogs are absent, including those in optional keyboard INFs
when selected.

Release verification required a build directory and rejected a foreign
nt-x64/RDCPS2.SYS, an edited nt-x86/RDCHIDI.INF and an edited repository
INF after each replacement received a fresh inventory. It also rejected
a tracked repository INF change when the staged copy matched that change.
The Git fixture used the existing HEAD and index read-only with a fixture
working tree. A separate fixture exercised the diagnostic for missing Git.

SETTINGS.TXT used a package-folder index, retained VxD I2C touch settings
for 95, 98 and Me, and omitted SerialTouch, PciReloc and the reserved Stick
rows. The SMBus pinch note followed the presence of the keyboard-child
INF. The release check required approved template wording and compared
the regenerated settings reference byte for byte. The fixtures also
checked hyphen wrapping, whitespace collapse, the two-space SHA256.TXT
separator, the draft readme wrap, and the restored scripts README text.

The Setup catalog fixture staged the checked-in layout with modeled catalog
observations and the release entry hold enabled. Both modern NT release
folders staged and verified with their SETUP.EXE omitted, with and without
the images in the build tree. Verification rejected either image when
added with a matching inventory. Draft staging included both SETUP.EXE
images and omitted RDCHCMD.EXE. The fixture rejected a mutation that
restored release staging of the held images.

The general package suite reaches settings generation with the status
guide present. Generation stops at `Missing settings meaning for
ShowStatus` because the guide describes the setting in prose and the
generator reads settings tables. This condition predates the Setup
packaging changes.

## History

### Earlier host fixtures and mutation runs

An earlier Windows host run reported 51 tests in 51.695 seconds, with 47
passed and 4 skipped because the host lacked file symlink privileges.
The RDCTOUCH INF suite (`python -B src/wdm/test/tids.py`),
`python -B scripts/check_names.py` and `python -B scripts/check_settings.py`
passed. The INF and installer section of `src/nt/test/hosttest.py` ran
separately against the tracked SMBus PCI ID table and passed all 23
checks. The full compiler and platform host suite was not run.

An earlier Windows host run reported 51 tests in 35.661 seconds, with
47 passed and 4 skipped because the host lacked file symlink privileges.
Real Windows junction and simulated file-link metadata fixtures ran.

Run `python -I scripts/test_package.py` from the repository root. The
fixtures use the repository's installation text and an independent table
of source-to-destination mappings for every manifest row. Fixture binaries,
catalog bytes and release readme text stand in for release artifacts.
Swapping the x86 and amd64 RDCSMB SYS and INF sources caused the mapping
assertion to fail.

An earlier Windows host run reported 38 tests, 34 passed and 4 skipped.
File symlink creation returned Windows error 1314 (missing privilege).
The tests ran real Windows junctions using mklink /J for a source
directory, a staged directory and a redirected package root. The
linked-file verifier also ran with simulated symlink metadata.

The release check certifies the manifest for the first release. Its scope
is the root files, tools/, 95/, 98-me/ (VxD, I2C HID), nt3-4/, nt-x86/
and nt-x64/. The modern NT folders include RDCTOUCH.SYS. The 98/Me USB touch
payload, hosted WDM, RDCTSER.SYS, dos/ and win1-3/ are outside this scope.
The manifest lists the 14 draft rows that have no build producer. A
release fixture supplies those inputs and fixture catalogs to exercise the
manifest check.

Draft staging allowed missing draft files with the explicit flag and
removed INF catalog declarations when their catalogs were absent. Release staging and verification rejected missing draft and
signed rows. Both staged RDCTOUCH.SYS files matched the combined
package copies with separate compiler outputs present. The byte
comparison rejected a mismapped SYS at staging and replacements for both
architectures with freshly computed inventories when the checker was
given the build directory. The release fixture preserved the stamped
INFs and included all signed catalog rows. Removing each catalog blocked
release staging. Empty catalogs, missing or misplaced declarations, and
malformed DriverVer values were rejected with freshly computed
inventories. A separate VxD INF mutation tested a catalog declared in
[Version] without a signed manifest row. Modern NT DriverVer values must
use MM/DD/YYYY,a.b.c.d.

The amd64 WDM build stamped rdcps2.cat into RDCPS2.INF, rdcsmb.cat into
RDCSMB.INF, RDCSMOU.INF and RDCSKBD.INF, and rdchidi.cat into RDCHIDI.INF,
RDCHIDK.INF and RDCHIDM.INF. Each group installs or uses the same driver
binary. The combined USB touch package declares rdctouch.cat. The host
fixtures checked the amd64 and x86 WDM stamp output against these names
and the source INF bytes.

The nt-x86 and nt-x64 catalogs are produced beside the stamped INFs
and signed by the maintainers at the release cut. Verify
signature validity and coverage. Release staging and verification
require each declared catalog to be a non-empty file in the INF's
folder. The focused NT host checks passed for INF models, services and
installer defaults, including the service name mutations.

Release checks rejected the draft readme, a missing release template and
replacements for readme.txt and SETTINGS.TXT with freshly computed
inventories. A change to the touch settings TSV in the checkout selected
by --repo-root also caused rejection. The maintainer-authored release
template is pending.

Release staging omitted both optional RDCSKBD.INF rows by default with
both inputs present. Passing --include-optional RDCSKBD.INF staged both
copies. Draft staging included available copies by default and omitted
both when given --exclude-optional RDCSKBD.INF.

The tests rejected manifest traversal, a traversal row in SHA256.TXT,
redirected paths, and a missing draft readme template. Settings checks
covered the WIN.INI [WinWheel] defaults and meanings, including the Lines
fallback, the VxD and live USB log levels, USB touch live reload and the
descriptor limit, the RDCSKBD child for SMBus pinch, and RDCHMON for
pre-Vista I2C touch-screen horizontal scroll. They also covered the
three- and four-finger action legend, TouchNativeAuto, storage and
reader images. The generated text used ASCII and CRLF with no line
longer than 79 columns.

Repeated staging from identical inputs produced identical inventories.
Removing required files, adding files or an empty directory, changing
a hashed byte, and dropping or reordering an inventory row each caused
rejection. Text mutations were rejected with freshly computed inventories.
This measures repeat staging of identical inputs. The INF build stamp
can change between separate builds.

Six separate mutations failed their targeted tests. They switched the
stamp architecture, allowed a missing declaration in a signed package,
allowed declarations outside [Version], accepted missing or empty
declared catalogs, or retained a missing catalog declaration in draft
staging.

In a prior isolated fixture run, the targeted assertions failed when
fourteen mutations were applied separately. These mutations removed
or bypassed the draft gate, signed gate, release INF check, manifest path
validation, inventory comparison for traversal rows, source containment,
source junction rejection, linked-file rejection, staged junction
rejection, package-root redirection check, template requirement, Options
entry, TouchNativeAuto entry or expected keyboard INF name.

This run used host fixtures. It used no driver build, catalog signing,
signature validation or guest job.

### Earlier release input and catalog regressions

The Windows host run of the isolated packaging suite completed 53 tests
in 66.040 seconds, with 49 passed and four skipped. The skips required
file symlink privileges. The names and settings checks both passed
without output.

Release verification rejected decorated CatalogFile declarations on both
architectures, including declarations naming an existing catalog.
The release fixtures changed both the staged and build INF bytes and
recomputed the inventory. Draft staging stripped decorated declarations
whose catalogs were absent. The WDM build fixture ran build_image with
the toolchain and map checks stubbed and checked all seven stamped INFs
for each architecture.

Release verification rejected dirty inputs even when the regenerated
reference and inventory matched the staged files. The fixture also
rejected an untracked settings document. The fixture supplied committed
wording and tool bytes in memory and used the repository HEAD and index
read-only for the remaining inputs. The wording gate passed with the
repository settings template in approved form.

Targeted tests failed when each of these changes was applied separately:
ignoring decorated declarations in release verification, leaving them in
drafts, omitting a TSV from the Git check, bypassing HEAD membership,
restoring TouchFeedback to SETTINGS.TXT, omitting the normal build stamp
on either architecture, and removing either historical README paragraph.
The settings audit found a functional reader for TouchNative in the USB
driver. On I2C, RDCHIDI always translates input as documented.
