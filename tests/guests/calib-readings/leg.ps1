# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory=$true, Position=0)]
    [ValidateSet('98se','me')]
    [string]$GuestName
)
$ErrorActionPreference = 'Stop'
$Started = Get-Date
$ExitCode = 4
$Log = $null
function Say([string]$Message) {
    Write-Output $Message
    if ($Log) { Add-Content -LiteralPath $Log -Encoding ascii -Value $Message }
}
try {
    $Remote = $env:GUESTQ_RROOT
    $Id = $env:GUESTQ_ID
    $Dry = $env:GUESTQ_DRYRUN -eq '1'
    if (-not $Remote -or $env:GUESTQ_MACHINE -ne 'box3') {
        throw 'Queue environment of test machine A required'
    }
    if ($Id -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $Id.EndsWith('.')) {
        throw 'Invalid GUESTQ_ID'
    }
    $Port = 0
    if (-not $Dry -and (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or
                       $Port -lt 5900 -or $Port -gt 65534)) {
        throw 'Invalid GUESTQ_PORTBASE'
    }
    $Root = $Remote.TrimEnd('\', '/').Replace('\', '/')
    $Qemu = "$Root/vm/mtouchmodel/run2/qemu-system-x86_64.exe"
    $Base = if ($GuestName -eq '98se') { "$Root/bases/w98se-nonusb.qcow2" }
            else { "$Root/bases/winme-stock-base.qcow2" }
    $Work = "$Root/vm/winhidcalib/$Id"
    $Py = "$Root/tools/python/python.exe"
    $Arguments = @('-B', '-u', "$PSScriptRoot/run_calib.py", '--guest', $GuestName,
                   '--work', $Work, '--base', $Base, '--qemu', $Qemu, '--port', "$Port")
    if ($GuestName -eq '98se') { $Arguments += @('--cdrom', "$Root/bases/win98se-4.10.2222.iso") }
    if ($Dry) {
        $Arguments += '--check'
    } else {
        if (Test-Path -LiteralPath $Work) { throw "Run directory already exists: $Work" }
        $RunTemp = "$Root/scratch/winhidcalib/tmp/$Id"
        New-Item -ItemType Directory -Path $RunTemp | Out-Null
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $Work) | Out-Null
        $Log = "$RunTemp/leg.log"
        $env:TEMP = $RunTemp
        $env:TMP = $RunTemp
        $env:TMPDIR = $RunTemp
    }
    $env:RDCU_QEMU_ACCEL = 'tcg'
    $env:PYTHONPATH = "$Root/tools/pylib"
    $env:T3_DIAG = '0'
    Say "guest $GuestName port $Port base $Base results $Work"
    $ErrorActionPreference = 'Continue'
    & $Py @Arguments 2>&1 | ForEach-Object { Say "$_" }
    $ExitCode = $LASTEXITCODE
} catch {
    Say "error: $_"
}
Say ("winhidcalib $GuestName exit $ExitCode end " +
              (Get-Date).ToString('HH:mm:ss') + " seconds " +
              [int]((Get-Date) - $Started).TotalSeconds)
exit $ExitCode
