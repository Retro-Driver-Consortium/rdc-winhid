# SPDX-License-Identifier: GPL-2.0-or-later
"""Step A readings for Windows 95 OSR2 and Windows 98 First Edition."""

from pathlib import Path
import shutil
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import run_i2c95 as early
import run_stepa as step

GUESTS = ('95', '98fe')


class StepA95Reading(step.StepABehavior, early.I2C95Reading):
    def __init__(self, args):
        if args.fe:
            profiles = early.plat.run_e0.PROFILES
            profiles['98fe'] = dict(profiles['98se'], hw=early.plat.FE_HARDWARE,
                                    host_poweroff=True)
        args.base = args.base.resolve()
        super().__init__(args)

    def prepare(self):
        Path(self.shots).mkdir(parents=True)
        q = early.q
        fmt = q.image_format(self.qimg, self.a.base)
        q.new_overlay(self.qimg, self.a.base, fmt, self.disk)
        self.note(f'overlay {self.disk} over {self.a.base} ({fmt})')
        self.reset_traces = early.plat.supported_reset_traces(self.qemu)

        medium = Path(self.medium)
        package = medium / 'PKG'
        package.mkdir(parents=True)
        for name in step.PACKAGE:
            if name not in early.i2c.PACKAGES['9x']:
                continue
            staged = 'RDCPROBE.EXE' if name == 'rdcprobe9x.exe' else name
            shutil.copyfile(self.a.package / name, package / staged)
        shutil.copyfile(self.a.e0cm, medium / 'E0CM.EXE')
        for name in early.GUEST_SCRIPTS:
            shutil.copyfile(HERE / 'guests' / 'guest' / name, medium / name)
        gestures = ''.join(f'echo E0 WANT gesture {name}>COM1\nchoice /c:x /t:x,8 /n >NUL\n'
                           for name in early.i2c.GESTURES)
        script = (HERE / 'ILEG95.BAT').read_text(encoding='ascii')
        (medium / 'E0LEG.BAT').write_bytes(script.replace('@GESTURES@\n', gestures).encode('ascii'))
        if self.a.fe:
            shutil.copyfile(HERE / 'RDE9X.COM', medium / 'RDE9X.COM')
            setup = medium / 'E0SETUP.BAT'
            data = setup.read_bytes().replace(
                b'if not exist C:\\E0\\NUL',
                b'copy %1:\\RDE9X.COM %windir%\\RDE9X.COM >NUL\r\nif not exist C:\\E0\\NUL')
            setup.write_bytes(data)
        else:
            (medium / 'NOSHEX.FLG').touch()
        for batch in medium.glob('*.BAT'):
            self.convert_batch(batch)

    def convert_batch(self, batch):
        data = batch.read_bytes()
        batch.write_bytes(early.plat.crlf(early.plat.fe_e9x(data) if self.a.fe else data))

    def leg(self):
        # E0SETUP installs the poller. Its first run in b1 needs the Step A payload.
        medium = Path(self.medium)
        for name in step.PACKAGE:
            if name not in early.i2c.PACKAGES['9x']:
                shutil.copyfile(self.a.package / name, medium / 'PKG' / name)
        for source, name in ((HERE / 'ILEGA95.BAT', 'E0LEG.BAT'),
                             (step.HERE / 'ILEGA.BAT', 'E0STEP.BAT')):
            batch = medium / name
            shutil.copyfile(source, batch)
            self.convert_batch(batch)
        (medium / 'EARLY9X.FLG').touch()
        self.stage_stepa_files(medium)
        return super().leg()

    def qemu_args(self, tag):
        args = super().qemu_args(tag)
        if tag == 'setup' or tag.startswith('setup-'):
            return args
        args[args.index('-name') + 1] = 'stepa-' + self.a.guest
        if tag in ('b2u', 'b4'):
            args += ['-device', early.CONTROLLER, '-device', early.TOUCH]
        if self.a.rdcmouse and self.a.fe:
            # The named TCH0 inventory entry needs firmware ACPI in this variant.
            args[args.index('-machine') + 1] = 'pc'
        if early.TOUCH in args:
            if self.a.rdcmouse:
                args += ['-acpitable', f'file={self.a.ssdt}']
            args[args.index(early.TOUCH)] = early.TOUCH.replace('kind=mtouch', f'kind={self.model_kind}')
        return args

    def step_watcher(self):
        self.sent_wizard_actions = set()
        self.last_wizard_observation = None
        return early.screens.ModalWatcher(self.qmp, self.layout, '9x', self.shots, self.note)

    def step_look(self, watcher, number, phase_started):
        if number == 2:
            self.wizard_step(watcher)
        else:
            watcher.check_fatal_exception(watcher.capture())

    def step_timeout(self, number):
        return self.guest_wait(1500)

    def stop_step_boot(self, proc):
        self.stop_boot(proc)


if __name__ == '__main__':
    sys.exit(step.main(GUESTS, StepA95Reading, early=True, rig95=HERE))
