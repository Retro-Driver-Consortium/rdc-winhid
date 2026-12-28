# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory=$true, Position=0)]
    [ValidateSet('nt40')]
    [string]$GuestName
)
$ErrorActionPreference = 'Stop'
try {
    $Id = $env:GUESTQ_ID
    if ($env:GUESTQ_MACHINE -notin @('local', 'remote', 'box3') -or
        $Id -notmatch '^winhidcalib2-setup-nt40-r[1-9][0-9]*$') {
        throw 'Guest queue environment required'
    }
    $Dry = $env:GUESTQ_DRYRUN -eq '1'
    $Port = 0
    if (-not $Dry -and (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or
                        $Port -lt 5900 -or $Port -gt 65534)) {
        throw 'Invalid queue port block'
    }
    if ($env:GUESTQ_MACHINE -eq 'local') {
        $Vm = "$(if ($env:RDC_VM) { $env:RDC_VM } else { 'C:/rdc-vm' })"
        $Scratch = "$(if ($env:RDC_SCRATCH) { $env:RDC_SCRATCH } else { 'C:/rdc-scratch' })"
        $Bases = "$Vm/bases"
        $Python = (Get-Command python.exe -ErrorAction Stop).Source
    } else {
        if (-not $env:GUESTQ_RROOT) { throw 'Remote queue root required' }
        $Root = $env:GUESTQ_RROOT.TrimEnd('\', '/').Replace('\', '/')
        $Vm = "$Root/vm"
        $Scratch = "$Root/scratch"
        $Bases = "$Root/bases"
        $Python = "$Root/tools/python/python.exe"
    }
    $Work = "$Vm/winhidcalib2/$Id"
    $Qemu = "$Vm/winhidi2c/qemu/qemu-system-x86_64.exe"
    $Arguments = @('-I', '-B', '-u', "$PSScriptRoot/run_setup.py", '--work', $Work,
                   '--base', "$Bases/nt40-std-pic.img", '--qemu', $Qemu, '--port', "$Port")
    if ($Dry) {
        $Arguments += '--check'
    } else {
        $RunTemp = "$Scratch/winhidcalib2/tmp/$Id"
        New-Item -ItemType Directory -Path $RunTemp | Out-Null
        $env:TEMP = $env:TMP = $env:TMPDIR = $RunTemp
    }
    $env:RDCU_QEMU_ACCEL = 'tcg'
    & $Python @Arguments
    exit $LASTEXITCODE
} catch {
    Write-Output "calibration Setup rig: $_"
    exit 4
}
