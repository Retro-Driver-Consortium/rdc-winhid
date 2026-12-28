# SPDX-License-Identifier: GPL-2.0-or-later
$ErrorActionPreference = 'Stop'

$Site = Get-Content -LiteralPath "$PSScriptRoot/site.json" -Raw | ConvertFrom-Json
$Machine = $env:GUESTQ_MACHINE
if ($Machine -eq 'local') {
    if ($env:GUESTQ_RROOT -or $env:GUESTQ_DRYRUN -ne '1') {
        throw 'Local guest dry runs are allowed only outside a remote queue session'
    }
} elseif ($Machine -ne 'box3' -or $env:GUESTQ_DRYRUN -eq '1') {
    throw 'A real run requires box3'
}

$MatchesForMachine = @($Site.machines.PSObject.Properties | Where-Object {
    $_.Value.queue_machine -eq $Machine
})
if ($MatchesForMachine.Count -ne 1) { throw 'Expected one site entry for the queue machine' }
$Config = $MatchesForMachine[0].Value
if ($Machine -eq 'box3') {
    if (-not $env:GUESTQ_RROOT -or
        $env:GUESTQ_RROOT.Replace('\','/').TrimEnd('/') -ne $Config.queue_root) {
        throw 'Queue root does not match site.json'
    }
    if (-not (Test-Path -LiteralPath $Config.pylib -PathType Container)) {
        throw 'Configured library directory is missing'
    }
}
if ($env:GUESTQ_OWNER -ne 'winhid-a2' -or $env:GUESTQ_ID -cnotmatch '^winhid-a2-lkg-nt40-r[0-9]+$') {
    throw 'Queue owner or ID does not match the reading'
}
$Python = $Config.python
if (-not (Test-Path -LiteralPath $Python -PathType Leaf)) { throw 'Configured interpreter is missing' }
$env:PYTHONPATH = $Config.pylib
$env:RDCU_QEMU_ACCEL = 'tcg'
$env:TEMP = $env:TMP = $env:TMPDIR = $PSScriptRoot
& $Python -B -u "$PSScriptRoot/guest.py"
exit $LASTEXITCODE
