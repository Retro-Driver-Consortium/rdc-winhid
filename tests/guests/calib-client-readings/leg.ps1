# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory=$true, Position=0)]
    [ValidateSet('98se','xp')]
    [string]$GuestName
)
$ErrorActionPreference = 'Stop'
try {
    $Id = $env:GUESTQ_ID
    if ($env:GUESTQ_MACHINE -notin @('local', 'remote', 'box3') -or
        $Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $Id.EndsWith('.')) {
        throw 'Guest queue environment required'
    }
    $Dry = $env:GUESTQ_DRYRUN -eq '1'
    $Port = 0
    if (-not $Dry -and (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or
                        $Port -lt 5900 -or $Port -gt 65533)) {
        throw 'Invalid queue port block'
    }
    $Base = if ($GuestName -eq '98se') { 'w98se-nonusb.qcow2' } else { 'winxp-base.qcow2' }
    if ($env:GUESTQ_MACHINE -eq 'local') {
        $Vm = "$(if ($env:RDC_VM) { $env:RDC_VM } else { 'C:/rdc-vm' })"
        $Scratch = "$(if ($env:RDC_SCRATCH) { $env:RDC_SCRATCH } else { 'C:/rdc-scratch' })"
        $Python = (Get-Command python.exe -ErrorAction Stop).Source
        $Bases = "$Vm/bases"
        $Cdrom = "$Vm/9x/media/win98se-4.10.2222.iso"
    } else {
        if (-not $env:GUESTQ_RROOT) { throw 'Remote queue root required' }
        $Root = $env:GUESTQ_RROOT.TrimEnd('\', '/').Replace('\', '/')
        $Vm = "$Root/vm"
        $Scratch = "$Root/scratch"
        $Python = "$Root/tools/python/python.exe"
        $env:PYTHONPATH = "$Root/tools/pylib"
        $Bases = "$Root/bases"
        $Cdrom = "$Root/bases/win98se-4.10.2222.iso"
    }
    $Work = "$Vm/winhidcalib2/$Id"
    $Qemu = "$Vm/mtouchmodel/run2/qemu-system-x86_64.exe"
    $Arguments = @('-B', '-u', "$PSScriptRoot/run_legs.py", '--guest', $GuestName,
                   '--work', $Work, '--base', "$Bases/$Base", '--qemu', $Qemu, '--port', "$Port")
    if ($GuestName -eq '98se') { $Arguments += @('--cdrom', $Cdrom) }
    if ($Dry) {
        $Arguments += '--check'
    } else {
        if (Test-Path -LiteralPath $Work) { throw "Run directory already exists: $Work" }
        $RunTemp = "$Scratch/winhidcalib2/tmp/$Id"
        New-Item -ItemType Directory -Path $RunTemp | Out-Null
        $env:TEMP = $env:TMP = $env:TMPDIR = $RunTemp
    }
    $env:RDCU_QEMU_ACCEL = 'tcg'
    $env:T3_DIAG = '0'
    & $Python @Arguments
    exit $LASTEXITCODE
} catch {
    Write-Output "calibration client rig: $_"
    exit 4
}
