# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue entry for the Windows 9x PLAT 0.3.x and RDCHID Step A reading.
param(
    [Parameter(Position=0)]
    [ValidateSet('98se','me','stepa-98se','98se-rdcmouse','me-rdcmouse',
                 '95','98fe','95-rdcmouse','98fe-rdcmouse','98se-diag','me-diag','98se-trace','me-trace','98se-blocker','me-blocker',
                 '98se-ctl-idle','98se-ctl-dosbox','98se-ctl-heavy',
                 '95-upgrade','98fe-upgrade','98se-upgrade','me-upgrade')]
    [string]$Reading = '98se',
    [Parameter(Position=1)]
    [ValidateSet('whpx','tcg')]
    [string]$Accel
)
$ErrorActionPreference = 'Stop'
$L = $PSScriptRoot.Replace('\', '/')
$Root = if ($env:GUESTQ_RROOT) {
    $env:GUESTQ_RROOT.TrimEnd([char]92, [char]47).Replace('\', '/')
}
if ($Root) {
    $Vm = "$Root/vm"
    $B = "$Root/bases"
    $Py = "$Root/tools/python/python.exe"
} else {
    $Vm = $env:I2C_VM_ROOT
    $Py = $env:I2C_PYTHON
    if (-not $Vm -or -not $Py) {
        Write-Output 'Set GUESTQ_RROOT or supply I2C_VM_ROOT and I2C_PYTHON'
        exit 4
    }
    $B = "$Vm/bases"
}
$Qemu = "$Vm/winhidi2c/qemu/qemu-system-x86_64.exe"
$Qimg = "$Vm/winhidi2c/qemu/qemu-img.exe"
$RdcMouse = $Reading -like '*-rdcmouse'
$Upgrade = $Reading -like '*-upgrade'
$Blocker = $Reading -like '*-blocker'
$Control = if ($Reading -like '98se-ctl-*') { $Reading.Substring(9).ToLowerInvariant() }
$Trace = $Control -or $Blocker -or $Reading -like '*-trace'
if ($Accel) { $env:RDCU_QEMU_ACCEL = $Accel }
$Diag = $Trace -or $Reading -like '*-diag'
$Guest = $Reading.ToLowerInvariant() -replace '^stepa-|-(rdcmouse|upgrade|diag|trace|blocker|ctl-idle|ctl-dosbox|ctl-heavy)$', ''
$Early9x = $Guest -in '95','98fe'
$Base = switch ($Guest) {
    '95' {
        if ($Root) { "$B/dos-win95-osr2.img" } else { "$Vm/win95/base/osr2/disk.img" }
    }
    '98fe' {
        if ($Root) { "$B/w98fe-pci.img" } else { "$Vm/plats0/w98fe-plat.img" }
    }
    '98se' { "$B/w98se-nonusb.qcow2" }
    'me' {
        if ($env:I2C_ME_BASE) { $env:I2C_ME_BASE }
        else { "$B/winme-stock-base.qcow2" }
    }
}
$Ssdt = "$L/ssdt-i2chid.aml"
$Pkg = if ($Trace) { "$L/pkg/9xtrace" } else { "$L/pkg/9xd" }
$OldPkg = "$L/pkg/9xold"
$E0cm = "$L/rig/bin/E0CM.EXE"
$Runner = "$L/rig/i2c/run_stepa.py"
$GuestRig = "$L/rig/guests"
if ($Early9x) {
    $Runner = "$L/rig95/run_stepa95.py"
    $E0cm = "$L/rig95/E0CM.EXE"
    $GuestRig = "$L/rig95/guests"
}
$Port = 47400
$LastPort = if ($Early9x) { 65533 } else { 65534 }
if ($env:GUESTQ_PORTBASE -and $env:GUESTQ_DRYRUN -ne '1') {
    if (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900 -or $Port -gt $LastPort) {
        Write-Output "invalid GUESTQ_PORTBASE $env:GUESTQ_PORTBASE"
        exit 4
    }
}
$PackageFiles = @('PLAT.VXD','WIN4G.VXD','PLATDEV.INF','rdcprobe9x.exe',
                  'RDCHID.VXD','RDCMOU.DRV','RDCWHL.EXE','RDCHCF32.EXE','RDCSTAGE.EXE')
$Need = @($Qemu,$Qimg,$Base,$Py,$E0cm,$Runner,
          "$L/rig/i2c/run_stepa.py","$L/rig/i2c/run_i2c.py","$L/rig/i2c/i2c_gestures.py",
          "$L/rig/i2c/ILEGA.BAT","$L/rig/bin/STEPAUX.EXE",
          "$GuestRig/run_e0.py","$GuestRig/qemuguest.py","$GuestRig/screens.py",
          "$L/rig/guests/rigcore/shake_ocr.ps1")
$Need += @('E0SETUP.BAT','E0SETUP.REG','E0POLL.BAT','E0SEND.BAT','E0NAP.BAT' |
           ForEach-Object { "$GuestRig/guest/$_" })
if ($Early9x) {
    $Need += @("$L/rig95/run_i2c95.py","$L/rig95/plat9x_rig.py","$L/rig95/ILEGA95.BAT",
               "$L/rig95/ILEG95.BAT","$L/rig95/wizard95.json","$L/rig95/wizard98.json",
               "$GuestRig/rig98/rig98_plan.py")
    if ($Guest -eq '98fe') {
        $Need += "$L/rig95/RDE9X.COM"
    } else {
        $Need += @('desktop-95.png','closing-e0poll.png','terminated-e0poll.png' |
                   ForEach-Object { "$L/rig95/ref95/$_" })
    }
} else {
    $Need += "$L/rig/i2c/ILEG.BAT"
}
if (-not $Early9x -or $RdcMouse) { $Need += $Ssdt }
$Need += @($PackageFiles | ForEach-Object { "$Pkg/$_" })
$Block16 = "$L/pkg/block16/BLOCK16.EXE"
if ($Blocker) { $Need += $Block16 }
if ($Control -in 'idle','dosbox') { $Need += @("$L/rig/bin/IDLE.EXE", "$L/rig/i2c/IDLEBAT.BAT") }
if ($Upgrade) {
    $Need += @($PackageFiles | ForEach-Object { "$OldPkg/$_" })
}
$Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
if ($Missing.Count) {
    foreach ($Path in $Missing) { Write-Output "missing: $Path" }
    exit 4
}
$Packages = @($Pkg)
if ($Upgrade) { $Packages += $OldPkg }
foreach ($PackagePath in $Packages) {
    $Option = @(Select-String -LiteralPath "$PackagePath/PLATDEV.INF" -Pattern '^[ \t]*HKR,,Options,,"D"[ \t]*$')
    if ($Option.Count -ne 1) {
        Write-Output "debug option missing or duplicated in $PackagePath/PLATDEV.INF"
        exit 4
    }
}

$ErrorActionPreference = 'Continue'
& $Py -I -B $Runner --help | Out-Null
$HelpCode = $LASTEXITCODE
$ErrorActionPreference = 'Stop'
if ($HelpCode -ne 0) {
    Write-Output "staged runner --help failed (exit $HelpCode)"
    exit 4
}

Write-Output "reading $Reading guest $Guest port $Port base $Base package $Pkg"
if ($Upgrade) { Write-Output "old package $OldPkg" }
if ($Control) { Write-Output "control $Control" }
if ($env:RDCU_QEMU_ACCEL) { Write-Output "requested accelerator $env:RDCU_QEMU_ACCEL" }
Write-Output ("qemu sha256 " + (Get-FileHash -Algorithm SHA256 -LiteralPath $Qemu).Hash.ToLowerInvariant())
Get-ChildItem -LiteralPath $Pkg -File -Recurse -Force | Sort-Object FullName | ForEach-Object {
    $Relative = $_.FullName.Substring($Pkg.Length + 1).Replace('\', '/')
    Write-Output ((Get-FileHash -Algorithm SHA256 -LiteralPath $_.FullName).Hash.ToLowerInvariant() + " $Relative")
}
if ($env:GUESTQ_DRYRUN -eq '1') {
    Write-Output 'dry run ok'
    exit 0
}

$RunName = if ($Upgrade -or $Diag) { $Reading } else { $Guest }
$Id = if ($env:GUESTQ_ID) { $env:GUESTQ_ID } else { "stepa-$RunName-" + (Get-Date).ToString('yyyyMMdd-HHmmss') }
if ($Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $Id.EndsWith('.')) {
    throw "Invalid GUESTQ_ID '$Id'"
}
$Runs = "$L/runs"
$Work = "$Runs/work/$Id"
$Out = "$Runs/results/$Id"
# Validate each ancestor before creating or inspecting its children.
foreach ($Path in @($Runs, "$Runs/work", "$Runs/results")) {
    $Item = Get-Item -LiteralPath $Path -Force -ErrorAction SilentlyContinue
    if ($Item) {
        if (($Item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or -not $Item.PSIsContainer) {
            throw "Output parent must be a directory without a reparse point: $Path"
        }
    } else {
        [IO.Directory]::CreateDirectory($Path) | Out-Null
    }
}
if ((Test-Path -LiteralPath $Out) -or (Test-Path -LiteralPath $Work)) {
    throw "work or archive already exists for $Id"
}
$PythonArgs = @('-I','-B','-u',$Runner,'one','--guest',$Guest,'--base',$Base,'--package',$Pkg,
                '--work',$Work,'--port',"$Port",'--qemu',$Qemu)
if (-not $Early9x) { $PythonArgs += @('--e0cm',$E0cm) }
if (-not $Early9x -or $RdcMouse) { $PythonArgs += @('--ssdt',$Ssdt) }
if ($Upgrade) { $PythonArgs += @('--old-package',$OldPkg) }
if ($RdcMouse) { $PythonArgs += '--rdcmouse' }
if ($Blocker) { $PythonArgs += @('--block16',$Block16) }
if ($Control) { $PythonArgs += @('--control',$Control) }
if ($Trace) { $PythonArgs += '--trace' }
elseif ($Diag) { $PythonArgs += '--diag' }
$ErrorActionPreference = 'Continue'
& $Py @PythonArgs
$Code = $LASTEXITCODE
$ErrorActionPreference = 'Stop'

if (Test-Path -LiteralPath $Work -PathType Container) {
    $RunPath = (Resolve-Path -LiteralPath $Work).Path
    $ReadingPath = Join-Path $RunPath $Guest
    if (Test-Path -LiteralPath $ReadingPath -PathType Container) {
        Get-ChildItem -LiteralPath $ReadingPath -File -Recurse |
            Where-Object { $_.Extension -notin '.qcow2','.img','.bin','.ppm','.iso' } |
            ForEach-Object {
                $Dst = Join-Path $Out ($_.FullName.Substring($RunPath.Length + 1))
                New-Item -ItemType Directory -Force -Path (Split-Path $Dst) | Out-Null
                Copy-Item -LiteralPath $_.FullName -Destination $Dst
            }
        Write-Output "archived to $Out"
    }
}
Write-Output ("exit $Code; end " + (Get-Date).ToString("HH:mm:ss"))
exit $Code
