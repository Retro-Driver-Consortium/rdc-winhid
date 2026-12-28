# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue entry point. Exit 0 pass, 1 fail, 3 needs a person,
# and 4 a rig fault or missing or invalid input.
param(
    [Parameter(Mandatory=$true, Position=0)]
    [ValidateSet('ptr-98se','ptr-me','ptr-95','ptr-98fe','levels-98se','levels-me',
                 'noirq-98se','noirq-me','noirq-95','coex-98se','cf32-98se','cf32-xp','cf32-nt4','smbxp')]
    [string]$Reading
)
$ErrorActionPreference = 'Stop'
$Started = Get-Date
$L = $PSScriptRoot.Replace('\', '/')
$Id = if ($env:GUESTQ_ID) { $env:GUESTQ_ID } else { "winhidvxd-$Reading-" + [guid]::NewGuid().ToString('N') }
if ($Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $Id.EndsWith('.')) {
    Write-Output "end winhidvxd $Reading exit 4 invalid GUESTQ_ID"
    exit 4
}
$LogDir = "$L/logs"
New-Item -ItemType Directory -Force -Path $LogDir | Out-Null
$Log = "$LogDir/$Id.log"
if (Test-Path -LiteralPath $Log) { $Log = "$LogDir/$Id-" + [guid]::NewGuid().ToString('N') + '.log' }
function Say([string]$Message) {
    Write-Output $Message
    Add-Content -LiteralPath $Log -Encoding ascii -Value $Message
}
function End([int]$Code) {
    Say ("end winhidvxd $Id $Reading exit $Code seconds " + [int]((Get-Date) - $Started).TotalSeconds)
    exit $Code
}
function FirstBase([string[]]$Candidates) {
    foreach ($candidate in $Candidates) {
        if (Test-Path -LiteralPath $candidate -PathType Leaf) { return $candidate }
    }
    return $Candidates[0]
}

Say "start winhidvxd $Id $Reading machine $env:GUESTQ_MACHINE"
try {
    if ($Reading -eq 'smbxp') { $Family = 'smb'; $GuestName = 'xp' }
    else { $Family, $GuestName = $Reading.Split('-', 2) }
    $Root = if ($env:GUESTQ_RROOT) {
        $env:GUESTQ_RROOT.TrimEnd([char]92, [char]47).Replace('\', '/')
    }
    $Site = $null
    if (-not $Root -and (-not $env:RDC_WINHID_VM -or -not $env:RDC_WINHID_BASES)) {
        $SitePath = "$L/site.json"
        if (Test-Path -LiteralPath $SitePath -PathType Leaf) {
            try {
                $Site = Get-Content -LiteralPath $SitePath -Raw | ConvertFrom-Json
            } catch {
                Say 'missing: usable site.json'
                End 4
            }
        }
    }
    $Vm = if ($env:RDC_WINHID_VM) { $env:RDC_WINHID_VM } elseif ($Root) { "$Root/vm" } else { $Site.vm }
    if (-not $Vm) { Say 'missing: RDC_WINHID_VM or GUESTQ_RROOT'; End 4 }
    $B = if ($env:RDC_WINHID_BASES) { $env:RDC_WINHID_BASES } elseif ($Root) { "$Root/bases" } else { $Site.bases }
    if (-not $B) { Say 'missing: RDC_WINHID_BASES or GUESTQ_RROOT'; End 4 }
    $Py = if ($env:RDC_WINHID_PYTHON) {
        $env:RDC_WINHID_PYTHON
    } elseif ($Root) {
        "$Root/tools/python/python.exe"
    } else {
        $Tool = Get-Command python.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
        if (-not $Tool) { Say 'missing: python.exe on PATH or RDC_WINHID_PYTHON'; End 4 }
        $Tool.Source
    }
    $Base = [Environment]::GetEnvironmentVariable("RDC_WINHID_BASE_$($GuestName.ToUpperInvariant())")
    if (-not $Base) {
        $Base = switch ($GuestName) {
            '95' {
                if ($Root) { "$B/dos-win95-osr2.img" } else {
                    FirstBase @("$Vm/win95/base/osr2/disk.img", "$B/dos-win95-osr2.img")
                }
            }
            '98fe' {
                if ($Root) { "$B/w98fe-pci.img" } else {
                    FirstBase @("$Vm/plats0/w98fe-plat.img", "$B/w98fe-pci.img")
                }
            }
            '98se' { "$B/w98se-nonusb.qcow2" }
            'me' {
                if ($Root) { "$B/winme-stock-base.qcow2" } else {
                    FirstBase @("$B/winme-stock-base.qcow2", "$Vm/winhidvxd/bases/winme-stock-base.qcow2")
                }
            }
            'xp' {
                if ($Root) { "$B/winxp-base.qcow2" } else {
                    FirstBase @("$Vm/hcdperf/bases/winxp-base.qcow2", "$B/winxp-base.qcow2")
                }
            }
            'nt4' { "$B/nt40-std-pic.img" }
        }
    }
    $Port = 47400
    # The queue's preflight sets GUESTQ_PORTBASE=0 for its dry run.
    if ($env:GUESTQ_PORTBASE -and -not ($env:GUESTQ_DRYRUN -eq '1' -and $env:GUESTQ_PORTBASE -eq '0') -and
        (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900 -or $Port -gt 65533)) {
        Say "invalid GUESTQ_PORTBASE $env:GUESTQ_PORTBASE"
        End 4
    }
    $QDir = if ($env:RDC_WINHID_QEMU_DIR) {
        $env:RDC_WINHID_QEMU_DIR
    } elseif (-not $env:RDC_WINHID_VM -and $Site.qemu) {
        $Site.qemu
    } else {
        if ($Family -eq 'smb') { "$Vm/qemu-models/smbxp/bin" } else { "$Vm/winhidvxd/qemu" }
    }
    $Qemu = "$QDir/qemu-system-x86_64.exe"
    $Runner = "$L/run_rdchid.py"
    $Pkg = "$L/pkg"
    # The queue can remove files under the stage while QEMU is reading the medium.
    $Runs = Join-Path (Split-Path -Parent $PSScriptRoot) 'runs'
    $Runs = $Runs.Replace([char]92, [char]47)
    $Work = "$Runs/$Id"
    $Shared = if ($GuestName -in '95','98fe') { "$L/rig95/guests" } else { "$L/rig/guests" }
    $PackageFiles = @('RDCSTAGE.EXE','RDCHCF32.EXE')
    if ($Family -eq 'smb') {
        $PackageFiles = @('rdcsmb.sys','RDCSMB.INF','RDCSMOU.INF','TDEVINST.EXE','E0CM.EXE','RDCSTAGE.EXE')
    }
    if ($GuestName -notin 'xp','nt4') { $PackageFiles += @('RDCHID.VXD','RDCMOU.DRV','RDCWHL.EXE') }
    if ($Family -eq 'coex') { $PackageFiles += @('PLAT.VXD','WIN4G.VXD','PLATDEV.INF') }
    $Need = @($Py, $Base, $Qemu, "$QDir/qemu-img.exe", "$QDir/pc-bios/bios-256k.bin",
              $Runner, "$L/judge.py", "$L/setupallow.h", "$L/RDLEG.BAT", "$L/RDEXEC.BAT",
              "$Shared/run_e0.py", "$Shared/qemuguest.py", "$Shared/screens.py", "$Shared/guest/E0SEND.BAT")
    if ($Family -eq 'smb') {
        $Need += @("$L/SMBXP.CMD", "$L/package-sha256.json", "$L/screen-templates/smbxp-restart.png")
    }
    if ($GuestName -eq 'xp') {
        $Need += @("$Shared/guest/E0SETUP.CMD", "$Shared/guest/E0POLL.CMD", "$Shared/guest/E0RUN.VBS")
    } elseif ($GuestName -eq 'nt4') {
        $Need += @("$L/nt4/E0SETUP4.CMD", "$L/nt4/E0POLL4.CMD", "$L/nt4/E0SETNT4.REG", "$L/nt4/RDCOFF.EXE")
    } else {
        $Need += @("$Shared/guest/E0SETUP.BAT", "$Shared/guest/E0SETUP.REG", "$Shared/guest/E0POLL.BAT")
    }
    if ($GuestName -in '95','98fe') {
        $Need += @("$L/rig95/plat9x_rig.py", "$L/rig95/wizard98.json", "$Shared/rig98/rig98_plan.py")
        if ($GuestName -eq '95') {
            $Need += @("$L/rig95/wizard95.json", "$L/rig95/ref95/desktop-95.png",
                       "$L/rig95/ref95/closing-e0poll.png", "$L/rig95/ref95/terminated-e0poll.png")
        } else {
            $Need += "$L/rig95/RDE9X.COM"
        }
    }
    $Need += @($PackageFiles | ForEach-Object { "$Pkg/$_" })
    Say "guest $GuestName port $Port base $Base package $Pkg"
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    foreach ($path in $Missing) { Say "missing: $path" }
    if (Test-Path -LiteralPath $Qemu -PathType Leaf) {
        $Digest = (Get-FileHash -Algorithm SHA256 -LiteralPath $Qemu).Hash.ToLowerInvariant()
        Say "qemu sha256 $Digest"
        $Expected = if ($Family -eq 'smb') {
            'e65aa65aa36567292e97846f45bf0d9137192c36e785ba987e898c4540027c15'
        } else {
            'd41f41b9445e3834b26e76e344e714a8cf44302ddab06fd8ca91a003b0e9f17c'
        }
        if ($Digest -ne $Expected) {
            Say 'the emulator executable differs from the selected build'
            End 4
        }
    }
    $StagedHashes = if ($Family -eq 'smb' -and -not $Missing) {
        Get-Content -LiteralPath "$L/package-sha256.json" -Raw | ConvertFrom-Json
    }
    foreach ($name in $PackageFiles) {
        if (Test-Path -LiteralPath "$Pkg/$name" -PathType Leaf) {
            $Digest = (Get-FileHash -Algorithm SHA256 -LiteralPath "$Pkg/$name").Hash.ToLowerInvariant()
            Say "$Digest $name"
            if ($Family -eq 'smb' -and -not $Missing -and $Digest -cne $StagedHashes.$name) {
                Say "package SHA-256 differs from the staged manifest: $name"
                End 4
            }
        }
    }
    if ($Missing.Count) { End 4 }
    $RunnerArgs = @('--leg',$Reading,'--base',$Base,'--package',$Pkg,
                    '--work',$Work,'--port',"$Port",'--qemu',$Qemu)
    if ($env:GUESTQ_DRYRUN -eq '1') {
        $ErrorActionPreference = 'Continue'
        if ($Family -eq 'smb') {
            # The runner checks the same phase plan here and in a live run.
            & $Py -I -B -u $Runner launch-check @RunnerArgs 2>&1 | ForEach-Object { Say "$_" }
        } else {
            # Load the runner's modules as a run would, so a missing table shows here.
            & $Py -I -B -c 'import sys; sys.path.insert(0, sys.argv[1]); import judge; import run_rdchid' $L 2>&1 | ForEach-Object { Say "$_" }
        }
        $Code = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        if ($Code -ne 0) { Say 'runner preflight failed'; End 4 }
        Say 'dry run ok'; End 0
    }
    if (Test-Path -LiteralPath $Work) { Say "run folder already exists: $Work"; End 4 }
    New-Item -ItemType Directory -Force -Path $Runs | Out-Null
    New-Item -ItemType Directory -Path $Work | Out-Null
    $env:TEMP = $Work
    $env:TMP = $Work
    $ErrorActionPreference = 'Continue'
    & $Py -I -B -u $Runner one @RunnerArgs 2>&1 | ForEach-Object { Say "$_" }
    $Code = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    Say "results $Work/$GuestName"
    if ($Code -in 0,3,4) { End $Code }
    End 1
} catch {
    Say "error: $_"
    End 1
}
