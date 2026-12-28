# SPDX-License-Identifier: GPL-2.0-or-later
# Queue entry point for the firmware and HID-over-I2C guest readings.
# Exit 0 reading ended, 1 incomplete, 4 missing input. GUESTQ_DRYRUN checks inputs.
param(
    [Parameter(Position=0)]
    [ValidateSet('fw','95','98fe','98se','me','2000','xp','nt4','98se-dbg','98se-1180','xp-1180')]
    [string]$Reading = 'fw'
)
$ErrorActionPreference = 'Stop'
$t0 = Get-Date
$L = $PSScriptRoot.Replace('\', '/')
$Id = if ($env:GUESTQ_ID) { $env:GUESTQ_ID } else { "winhidi2c-$Reading-" + $t0.ToString('HHmmss') }
if ($Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $Id.EndsWith('.')) {
    throw "Invalid GUESTQ_ID '$Id'"
}
New-Item -ItemType Directory -Force -Path "$L/logs" | Out-Null
$Log = "$L/logs/$Id.log"
function Say([string]$Message) {
    Write-Output $Message
    Add-Content -Encoding ascii -LiteralPath $Log -Value $Message
}
function End([int]$Code) {
    Say ("exit $Code; end " + (Get-Date).ToString('HH:mm:ss') + "; seconds " + [int]((Get-Date) - $t0).TotalSeconds)
    exit $Code
}
function FirstBase([string[]]$Candidates) {
    foreach ($candidate in $Candidates) {
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    return $Candidates[0]
}

$Early9x = $Reading -in '95', '98fe'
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
    if (-not $Vm -or ($Reading -ne 'fw' -and -not $Py)) {
        Say 'Set GUESTQ_RROOT or supply I2C_VM_ROOT and, for guest readings, I2C_PYTHON'
        End 4
    }
    $B = "$Vm/bases"
}
$Qemu = "$Vm/winhidi2c/qemu/qemu-system-x86_64.exe"
$Qimg = "$Vm/winhidi2c/qemu/qemu-img.exe"
$Ssdt = "$L/ssdt-i2chid.aml"
$E0cm = "$L/rig/bin/E0CM.EXE"
$I2CRunner = "$L/rig/i2c/run_i2c.py"
$Runner = $I2CRunner
$Out = "$L/results/$Id"
$Work = "$L/work/$Id"
$Need = @($Qemu, $Ssdt)
if ($Early9x) {
    $Need = @($Qemu)
    $Runner = "$L/rig95/run_i2c95.py"
    $E0cm = "$L/rig95/E0CM.EXE"
}
$GuestName = $Reading -replace '-(1180|dbg)$', ''
$Port = 47400

Say "start owner winhidi2c id $Id reading $Reading machine $env:GUESTQ_MACHINE"
try {
    if ($Reading -ne 'fw') {
        if ($env:GUESTQ_PORTBASE -and $env:GUESTQ_DRYRUN -ne '1') {
            $LastPort = if ($Early9x) { 65533 } else { 65534 }
            if (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900 -or $Port -gt $LastPort) {
                Say "invalid GUESTQ_PORTBASE $env:GUESTQ_PORTBASE"
                End 4
            }
        }
        $Base = switch ($GuestName) {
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
            '2000' { FirstBase @("$B/w2k-sp3.qcow2", "$B/win2k-clean.qcow2") }
            'xp'   { FirstBase @("$Vm/hcdperf/bases/winxp-base.qcow2", "$B/winxp-base.qcow2") }
            'nt4'  { "$B/nt40-std-pic.img" }
        }
        if ($Early9x) {
            $Pkg = if ($Reading.EndsWith("-dbg")) { "$L/pkg/9xd" } else { "$L/pkg/9x" }
            $GuestScript = "$L/rig95/ILEG95.BAT"
            $PackageFiles = @('PLAT.VXD','WIN4G.VXD','PLATDEV.INF','rdcprobe9x.exe')
            $Need += @($I2CRunner, "$L/rig/guests/rigcore/shake_ocr.ps1",
                       "$L/rig95/plat9x_rig.py", "$L/rig95/wizard95.json", "$L/rig95/wizard98.json",
                       "$L/rig95/guests/run_e0.py", "$L/rig95/guests/qemuguest.py",
                       "$L/rig95/guests/screens.py", "$L/rig95/guests/rig98/rig98_plan.py")
            $Need += @('E0SETUP.BAT','E0SETUP.REG','E0POLL.BAT','E0NAP.BAT','E0SEND.BAT' |
                       ForEach-Object { "$L/rig95/guests/guest/$_" })
            if ($GuestName -eq '98fe') {
                $Need += "$L/rig95/RDE9X.COM"
            } else {
                $Need += @('desktop-95.png','closing-e0poll.png','terminated-e0poll.png' |
                           ForEach-Object { "$L/rig95/ref95/$_" })
            }
        } elseif ($GuestName -in '98se', 'me') {
            $Pkg = if ($Reading.EndsWith("-dbg")) { "$L/pkg/9xd" } else { "$L/pkg/9x" }
            $GuestScript = "$L/rig/i2c/ILEG.BAT"
            $PackageFiles = @('PLAT.VXD','WIN4G.VXD','PLATDEV.INF','rdcprobe9x.exe',
                              'PLATMOU.DRV','PLATWHL.EXE','PLATMOU.INF')
            $Need += @("$L/rig/guests/rigcore/shake_ocr.ps1", "$L/rig/bin/IMOUSE.EXE")
        } elseif ($GuestName -eq 'nt4') {
            $Pkg = "$L/pkg/nt4"
            $GuestScript = "$L/rig/i2c/ILEG4.CMD"
            $PackageFiles = @('plati2c.sys','rdchidi.sys','PLATI2C.REG','RDCHIDI.REG','rdcprobe9x.exe')
            $Need += @("$L/rig/i2c/E0SETUP4.CMD", "$L/rig/i2c/E0SETNT4.REG",
                       "$L/rig/i2c/E0POLL4.CMD", "$L/rig/tools/RDCOFF.EXE", "$L/rig/tools/RDCWAIT.EXE")
        } else {
            $Pkg = "$L/pkg/nt5"
            $GuestScript = "$L/rig/i2c/ILEG.CMD"
            $PackageFiles = @('plati2c.sys','rdchidi.sys','PLATI2C.INF','RDCHIDI.INF','RDCHIDK.INF',
                              'RDCHIDM.INF','rdcprobe9x.exe','TDEVINST.EXE')
        }
        if (-not $Early9x) { $Need += "$L/rig/i2c/i2c_gestures.py" }
        $Need += @($Qimg, $Py, $Base)
        if ($GuestName -ne 'nt4') { $Need += $E0cm }
        $Need += @($Runner, $GuestScript, "$L/rig/guests/run_e0.py")
        $Need += @($PackageFiles | ForEach-Object { "$Pkg/$_" })
        Say "guest $GuestName port $Port base $Base package $Pkg"
    }
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    if ($Missing.Count) {
        foreach ($path in $Missing) { Say "missing: $path" }
        End 4
    }
    Say ("qemu sha256 " + (Get-FileHash -Algorithm SHA256 -LiteralPath $Qemu).Hash.ToLowerInvariant())
    if ($Reading -ne 'fw') {
        foreach ($name in $PackageFiles) {
            Say ((Get-FileHash -Algorithm SHA256 -LiteralPath "$Pkg/$name").Hash.ToLowerInvariant() + " $name")
        }
    }
    if ($env:GUESTQ_DRYRUN -eq '1') { Say 'dry run ok'; End 0 }
    if ((Test-Path -LiteralPath $Out) -or (Test-Path -LiteralPath $Work)) {
        Say "work or archive already exists for $Id"
        End 4
    }

    if ($Reading -eq 'fw') {
        New-Item -ItemType Directory -Path $Out -Force | Out-Null
        $FwArgs = @('-machine','q35,accel=tcg','-m','64M','-display','none','-serial','none','-monitor','none','-S',
                    '-device','dw-i2c-pci,id=i2c0,bus=pcie.0,addr=0x15',
                    '-device','i2c-hid,bus=i2c0.0,address=0x2c,kind=mtouch,desc-reg=0x20',
                    '-acpitable','file=ssdt-i2chid.aml')
        $Launch = @{
            FilePath = $Qemu
            ArgumentList = $FwArgs
            WorkingDirectory = $L
            WindowStyle = 'Hidden'
            PassThru = $true
            RedirectStandardError = "$Out/qemu.err"
            RedirectStandardOutput = "$Out/qemu.out"
        }
        $Proc = Start-Process @Launch
        try {
            if ($Proc.WaitForExit(6000)) {
                Say "qemu exited early, code $($Proc.ExitCode)"
                $detail = Get-Content -LiteralPath $Launch.RedirectStandardError -Raw
                if ($detail) { Say $detail }
                End 1
            }
        } finally {
            if (-not $Proc.HasExited) {
                Stop-Process -Id $Proc.Id -Force
                $Proc.WaitForExit()
            }
        }
        Say 'model accepted on q35 with the SSDT (stopped at reset, no guest OS)'
        End 0
    }

    $PythonArgs = @('-I','-B','-u',$Runner,'one','--guest',$GuestName,'--base',$Base,'--package',$Pkg)
    if ($GuestName -ne 'nt4' -and -not $Early9x) { $PythonArgs += @('--e0cm',$E0cm) }
    $PythonArgs += @('--work',$Work,'--port',"$Port",'--qemu',$Qemu,'--ssdt',$Ssdt)
    if ($Reading.EndsWith('-1180')) { $PythonArgs += @('--pci-class','0x1180','--dev-id','0x31ac') }
    Say ("command: $Py " + ($PythonArgs -join ' '))
    $ErrorActionPreference = 'Continue'
    & $Py @PythonArgs 2>&1 | ForEach-Object { Say "$_" }
    $Code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'

    New-Item -ItemType Directory -Path $Out -Force | Out-Null
    if (Test-Path -LiteralPath $Work -PathType Container) {
        $RunPath = (Resolve-Path -LiteralPath $Work).Path
        Get-ChildItem -LiteralPath $RunPath -Recurse -File |
            Where-Object { $_.Extension -notin '.qcow2','.img','.bin','.ppm','.iso' } |
            ForEach-Object {
                $Rel = $_.FullName.Substring($RunPath.Length).TrimStart([char]92, [char]47)
                $Dst = Join-Path $Out $Rel
                New-Item -ItemType Directory -Force -Path (Split-Path $Dst) | Out-Null
                Copy-Item -LiteralPath $_.FullName -Destination $Dst
            }
        $Workspace = (Resolve-Path -LiteralPath $L).Path.TrimEnd([char]92, [char]47)
        $Expected = Join-Path $Workspace "work/$Id"
        if ($RunPath -eq $Expected.Replace('/', '\') -and
            $RunPath.StartsWith($Workspace + '\', [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $RunPath -Recurse -Force
        }
        Say "archived to $Out"
    }
    if ($Code -eq 0) { End 0 } else { End 1 }
} catch {
    Say "error: $_"
    End 1
}
