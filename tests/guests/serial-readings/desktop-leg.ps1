# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory=$true, Position=0)]
    [ValidateSet('2000','xp','98se','98fe','me','95rtm','95osr2')][string]$Guest,
    [Parameter(Position=1)][ValidateSet('probe','stress')][string]$Mode = 'probe'
)
$ErrorActionPreference = 'Stop'
$Guest = $Guest.ToLowerInvariant()
$Start = Get-Date
function FirstBase([string[]]$Candidates) {
    foreach ($Candidate in $Candidates) {
        if (Test-Path -LiteralPath $Candidate -PathType Leaf) { return $Candidate }
    }
    return $Candidates[0]
}

$Code = 4
try {
    if ($env:GUESTQ_ID -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $env:GUESTQ_ID.EndsWith('.')) {
        throw 'A valid guest queue job ID is required'
    }
    $L = $PSScriptRoot.Replace('\', '/')
    $Root = if ($env:GUESTQ_RROOT) {
        $env:GUESTQ_RROOT.TrimEnd([char]92, [char]47).Replace('\', '/')
    }
    $Site = $null
    if (-not $Root -and (Test-Path -LiteralPath "$L/site.json" -PathType Leaf)) {
        $Site = Get-Content -LiteralPath "$L/site.json" -Raw | ConvertFrom-Json
    }
    $Vm = if ($env:RDC_WINHID_VM) { $env:RDC_WINHID_VM } elseif ($Root) { "$Root/vm" } else { $Site.vm }
    $Bases = if ($env:RDC_WINHID_BASES) { $env:RDC_WINHID_BASES } elseif ($Root) { "$Root/bases" } else { $Site.bases }
    if (-not $Vm) { throw 'missing: RDC_WINHID_VM, site.json vm or GUESTQ_RROOT' }
    if (-not $Bases) { throw 'missing: RDC_WINHID_BASES, site.json bases or GUESTQ_RROOT' }
    $Python = if ($env:RDC_WINHID_PYTHON) {
        $env:RDC_WINHID_PYTHON
    } elseif ($Root) {
        "$Root/tools/python/python.exe"
    } else {
        $Tool = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $Tool) { throw 'missing: python.exe on PATH or RDC_WINHID_PYTHON' }
        $Tool.Source
    }
    $QDir = if ($env:RDC_WINHID_QEMU_DIR) {
        $env:RDC_WINHID_QEMU_DIR
    } elseif (-not $env:RDC_WINHID_VM -and $Site.qemu) {
        $Site.qemu
    } else {
        "$Vm/winhidi2c/qemu"
    }
    $Qemu = "$QDir/qemu-system-x86_64.exe"
    $Base = [Environment]::GetEnvironmentVariable("RDC_WINHID_BASE_$($Guest.ToUpperInvariant())")
    if (-not $Base) {
        $Base = switch ($Guest) {
            '2000' { FirstBase @("$Bases/win2k-clean.qcow2", "$Bases/w2k-sp3.qcow2") }
            'xp' {
                if ($Root) { "$Bases/winxp-base.qcow2" } else {
                    FirstBase @("$Vm/hcdperf/bases/winxp-base.qcow2", "$Bases/winxp-base.qcow2")
                }
            }
            '98se' { "$Bases/w98se-nonusb.qcow2" }
            '98fe' { "$Bases/w98fe-base.img" }
            'me' { if ($Root) { "$Bases/winme-stock-base.qcow2" } else { "$Bases/winme-fat16-base.qcow2" } }
            '95rtm' {
                if ($Root) { "$Bases/win95-rtm-first.img" } else {
                    FirstBase @("$Bases/win95-rtm-first.img", "$Vm/win95/base/first/disk.img")
                }
            }
            '95osr2' {
                if ($Root) { "$Bases/dos-win95-osr2.img" } else {
                    FirstBase @("$Bases/dos-win95-osr2.img", "$Vm/win95/base/osr2/disk.img")
                }
            }
        }
    }
    $Shared = "$L/rig/guests"
    $W95 = $Guest -in '95rtm','95osr2','98fe'
    $Floppy = "$L/boot95/Boot.img"
    $Package = "$L/pkg"
    $Runner = "$L/run_desktop_serial.py"
    # The queue can replace the stage while QEMU is using the run directory.
    $Runs = Join-Path (Split-Path -Parent $PSScriptRoot) 'runs'
    $Work = Join-Path $Runs $env:GUESTQ_ID
    $Files = if ($Guest -in '2000','xp') { 'SDESK.EXE','RDCHMON.EXE' } else {
        'SDESK.EXE','RDCHID.VXD','RDCMOU.DRV','RDCWHL.EXE','RDCSTAGE.EXE'
    }
    if ($Mode -eq 'stress') {
        if ($Guest -in '2000','xp') { throw 'The port stress run is for Windows 95, 98 and Me' }
        $Files += 'PORTS.EXE'
    }
    $Files = $Files | ForEach-Object { Join-Path $Package $_ }
    $Helpers = if ($Guest -in '2000','xp') {
        'E0SETUP.CMD','E0POLL.CMD','E0RUN.VBS','E0SETNT.REG','E0OFF.VBS'
    } else {
        'E0SETUP.BAT','E0POLL.BAT','E0SETUP.REG'
    }
    $Need = @($Python, $Qemu, "$QDir/qemu-img.exe", "$QDir/pc-bios/bios-256k.bin",
              $Base, $Runner, "$L/run_serial.py", "$L/serial_judge.py", "$Shared/run_e0.py",
              "$Shared/qemuguest.py", "$Shared/screens.py", "$Shared/rig98/rig98_plan.py") + $Files
    $Need += @($Helpers | ForEach-Object { Join-Path "$Shared/guest" $_ })
    if ($W95) { $Need += $Floppy }
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    if (-not (Test-Path -LiteralPath "$Shared/screen-templates" -PathType Container)) {
        $Missing += "$Shared/screen-templates"
    }
    Write-Output "guest $Guest base $Base"
    foreach ($Path in $Missing) { Write-Output "missing: $Path" }
    if ($Missing.Count) { exit 4 }
    if ($env:GUESTQ_DRYRUN -eq '1') {
        & $Python -I -B -c 'import sys; sys.path[:0] = sys.argv[1:]; import run_desktop_serial, run_e0' $L $Shared
        if ($LASTEXITCODE -ne 0) { throw 'The runner or shared rig modules do not load' }
        if ($W95) {
            & $Python -B $Runner floppy $Floppy
            if ($LASTEXITCODE -ne 0) { throw 'The Windows 95 boot floppy does not verify' }
        }
        Write-Output 'dry run ok'
        $Code = 0
    } else {
        $Port = 0
        if (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900 -or $Port -gt 65533) {
            throw 'A valid guest queue port block is required'
        }
        if (Test-Path -LiteralPath $Work) { throw "Work already exists: $Work" }
        New-Item -ItemType Directory -Force -Path $Runs | Out-Null
        New-Item -ItemType Directory -Path $Work | Out-Null
        $env:TEMP = $Work
        $env:TMP = $Work
        foreach ($Path in $Files) {
            Write-Output ((Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash + " $Path")
        }
        Write-Output "Reading output $Work"
        $Extra = @(if ($W95) { '--boot-floppy', $Floppy })
        if ($Mode -eq 'stress') { $Extra += '--stress' }
        & $Python -B -u $Runner one --guest $Guest --qemu $Qemu --base $Base --shared $Shared --package $Package --work $Work --port $Port @Extra
        $Code = $LASTEXITCODE
    }
} catch {
    Write-Output $_.Exception.Message
} finally {
    Write-Output ("exit $Code; end " + (Get-Date).ToString('HH:mm:ss') + "; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
}
exit $Code
