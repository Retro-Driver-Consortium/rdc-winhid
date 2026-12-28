# SPDX-License-Identifier: GPL-2.0-or-later
# One Windows 95 game pad reading. Argument: 95rtm or 95osr2.
param([Parameter(Mandatory=$true, Position=0)][ValidateSet('95rtm','95osr2')][string]$Guest)
$ErrorActionPreference = 'Stop'
$Code = 4
try {
    if (-not $env:GUESTQ_RROOT) { throw 'Remote queue root required (GUESTQ_RROOT)' }
    $Root = $env:GUESTQ_RROOT
    $Python = "$Root\tools\python\python.exe"
    $Qemu = "$Root\tools\qemu\qemu-system-x86_64.exe"
    $Base = if ($Guest -eq '95rtm') { "$Root\bases\win95-rtm-first.img" } else { "$Root\bases\dos-win95-osr2.img" }
    $Need = @($Python, $Qemu, "$Root\tools\qemu\qemu-img.exe", $Base, "$PSScriptRoot\boot95\Boot.img", "$PSScriptRoot\run_pad95.py")
    $Need += @('rdcupad.vxd','joyprobe.exe','vjoyd.vxd','msjstick.drv','joy.cpl' | ForEach-Object { "$PSScriptRoot\pkg\$_" })
    $Need += @('qemuguest.py','run_desktop_serial.py','run_serial.py','serial_judge.py' | ForEach-Object { "$PSScriptRoot\shared\$_" })
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    foreach ($Path in $Missing) { Write-Output "missing: $Path" }
    if ($Missing.Count) { exit 4 }
    if ($env:GUESTQ_DRYRUN -eq '1') { Write-Output 'dry run ok'; exit 0 }
    $Work = Join-Path (Split-Path -Parent $PSScriptRoot) "runs\$env:GUESTQ_ID"
    if (Test-Path -LiteralPath $Work) { throw "Work already exists: $Work" }
    New-Item -ItemType Directory -Force -Path $Work | Out-Null
    $env:TEMP = $Work
    $env:TMP = $Work
    & $Python -B -u "$PSScriptRoot\run_pad95.py" --qemu $Qemu --base $Base --shared "$PSScriptRoot\shared" `
        --package "$PSScriptRoot\pkg" --work $Work\run --boot-floppy "$PSScriptRoot\boot95\Boot.img" --port $env:GUESTQ_PORTBASE
    $Code = $LASTEXITCODE
} catch {
    Write-Output $_.Exception.Message
} finally {
    Write-Output "exit $Code"
}
exit $Code
