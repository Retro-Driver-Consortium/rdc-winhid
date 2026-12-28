# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue wrapper of the hosted NT touch reading:
# leg.ps1 nt31|nt35|nt351|nt40 rig-group|hostctl-boot|as-installed (README.md, "The host's start")
# GUESTQ_MACHINE local, box3 or remote; GUESTQ_ID the job; GUESTQ_PORTBASE
# the port block (QMP on the first port); GUESTQ_DRYRUN=1 checks the inputs only.
param(
    [Parameter(Mandatory=$true, Position=0)][ValidateSet('nt31', 'nt35', 'nt351', 'nt40')][string]$System,
    [Parameter(Mandatory=$true, Position=1)][ValidateSet('rig-group', 'hostctl-boot', 'as-installed')][string]$HostOrder
)
$ErrorActionPreference = 'Stop'
$Start = Get-Date
$Code = 4
try {
    $Id = $env:GUESTQ_ID
    if ($env:GUESTQ_MACHINE -notin @('local', 'box3', 'remote') -or
        $Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $Id.EndsWith('.')) {
        throw 'Guest queue environment required (local, box3 or remote)'
    }
    $Dry = $env:GUESTQ_DRYRUN -eq '1'
    if ($env:GUESTQ_MACHINE -eq 'local' -and -not $Dry) {
        throw 'This PC takes the input check only; real runs go to test machine A or test machine B'
    }
    $Port = 0
    if (-not $Dry -and (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or
                        $Port -lt 5900 -or $Port -gt 65533)) {
        throw 'Invalid queue port block'
    }
    if ($env:GUESTQ_MACHINE -eq 'local') {
        $Vm = "$(if ($env:RDC_VM) { $env:RDC_VM } else { 'C:/rdc-vm' })"
        $Bases = @($(if ($env:RDC_VM_BASES) { $env:RDC_VM_BASES } else { "$Vm/extra/bases" }), "$Vm/bases")
        $Python = (Get-Command python.exe -ErrorAction Stop).Source
    } else {
        if (-not $env:GUESTQ_RROOT) { throw 'Remote queue root required' }
        $Root = $env:GUESTQ_RROOT.TrimEnd('\', '/').Replace('\', '/')
        $Vm = "$Root/vm"
        $Bases = @("$Root/bases")
        $Python = "$Root/tools/python/python.exe"
        $env:PYTHONPATH = "$Root/tools/pylib"
    }
    $Work = "$Vm/whtouchnt/$Id"
    $Arguments = @('-B', '-u', "$PSScriptRoot/run_legs.py", 'run', $System, '--host-order', $HostOrder, '--bases') + $Bases +
                 @('--qemu', "$Vm/mtouchmodel/run2/qemu-system-x86_64.exe", '--work', $Work, '--port', "$Port")
    if ($Dry) {
        $Arguments += '--check'
    } else {
        if (Test-Path -LiteralPath $Work) { throw "Run directory already exists: $Work" }
        $Tmp = "$Vm/whtouchnt/tmp-$Id"
        New-Item -ItemType Directory -Force -Path $Tmp | Out-Null
        $env:TEMP = $env:TMP = $env:TMPDIR = $Tmp
        Write-Output "Reading output $Work"
    }
    & $Python @Arguments
    $Code = $LASTEXITCODE
} catch {
    Write-Output "hosted NT touch reading: $($_.Exception.Message)"
    $Code = 4
} finally {
    Write-Output ("hosted NT touch reading $System $HostOrder exit $Code; end " + (Get-Date).ToString('HH:mm:ss') +
                  "; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
}
exit $Code
