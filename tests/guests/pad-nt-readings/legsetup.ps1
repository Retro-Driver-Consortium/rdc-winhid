# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue wrapper of the NT game pad reading through Setup: legsetup.ps1 LEG nt31|nt35|nt351|nt40 (README.md).
# Test machine A or test machine B runs it (GUESTQ_RROOT); GUESTQ_DRYRUN=1 with local bases checks the inputs only.
param([Parameter(Mandatory=$true, Position=0)][string]$Leg,
      [Parameter(Mandatory=$true, Position=1)][ValidateSet('nt31', 'nt35', 'nt351', 'nt40', 'nt35-ntfs', 'nt351-ntfs', 'nt40-ntfs')][string]$System)
$ErrorActionPreference = 'Stop'
$Start = Get-Date
$Code = 4
try {
    $Id = $env:GUESTQ_ID
    if ($Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$') { throw 'Guest queue environment required' }
    $Dry = $env:GUESTQ_DRYRUN -eq '1'
    $Port = 0
    if ($env:GUESTQ_MACHINE -eq 'local') {
        if (-not $Dry) { throw 'This PC takes the input check only; real runs go to test machine A or test machine B' }
        $Root = "$(if ($env:RDC_SCRATCH) { $env:RDC_SCRATCH } else { 'C:/rdc-scratch' })/whgamepad"
        $Bases = @($(if ($env:RDC_VM_BASES) { $env:RDC_VM_BASES } else { "$(if ($env:RDC_VM) { $env:RDC_VM } else { 'C:/rdc-vm' })/extra/bases" }), "$(if ($env:RDC_VM) { $env:RDC_VM } else { 'C:/rdc-vm' })/bases")
        $Qemu = "$env:USERPROFILE/scoop/apps/qemu/current/qemu-system-x86_64.exe"
        $Python = (Get-Command python.exe -ErrorAction Stop).Source
    } else {
        if (-not $env:GUESTQ_RROOT) { throw 'Remote queue root required' }
        if (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900 -or $Port -gt 65530) {
            throw 'Invalid queue port block'
        }
        $Root = $env:GUESTQ_RROOT.TrimEnd('\', '/').Replace('\', '/')
        $Bases = "$Root/bases"
        $Qemu = "$Root/tools/qemu/qemu-system-x86_64.exe"
        $Python = "$Root/tools/python/python.exe"
        $env:PYTHONPATH = "$Root/tools/pylib"
    }
    $Work = "$Root/vm/whgamepad/$Id"
    $Arguments = @('-B', '-u', "$PSScriptRoot/run_padsetup.py", 'run', $Leg, $System, '--bases') + @($Bases) + @('--qemu', $Qemu,
                   '--python', $Python, '--work', $Work, '--port', "$Port")
    if ($Dry) { $Arguments += '--check' } else {
        if (Test-Path -LiteralPath $Work) { throw "Run directory already exists: $Work" }
        Write-Output "Reading output $Work"
    }
    & $Python @Arguments
    $Code = $LASTEXITCODE
} catch {
    Write-Output "NT game pad reading: $($_.Exception.Message)"
    $Code = 4
} finally {
    Write-Output ("NT game pad reading $System exit $Code; end " + (Get-Date).ToString('HH:mm:ss') +
                  "; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
}
exit $Code
