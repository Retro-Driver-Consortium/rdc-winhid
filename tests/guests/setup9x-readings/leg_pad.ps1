# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue entry of the 98, 98 SE and Me game pad Setup reading (run_pad9x.py).
# Exit 0 pass, 1 a failed check or run, 4 a missing or unusable input.
param([Parameter(Mandatory, Position=0)][ValidateSet('98se','me','98fe')][string]$Guest,
      [Parameter(Position=1)][ValidateSet('','present','layout1')][string]$When = '')
$ErrorActionPreference = 'Stop'
$Start = Get-Date
$Code = 4
try {
    $L = $PSScriptRoot.Replace('\', '/')
    $Need = @("$L/run_pad9x.py", "$L/run_usbtouch9x.py", "$L/rdcupdem.py", "$L/judge.py", "$L/run_rdchid.py", "$L/rig/guests/run_e0.py",
              "$L/pkg/RDCSTAGE.EXE", "$L/pkg/JOYTEST.EXE", "$L/pkg/KIT1/SHA256.TXT")
    $Need += @('SETUP.EXE','RDCHDI.EXE','RDCUPAD.SYS','RDCUPAD9.INF' | ForEach-Object { "$L/pkg/KIT1/98-me/$_" })
    if ($Guest -eq '98fe') { $Need += "$L/pkg/RDE9.COM" }
    if ($env:GUESTQ_RROOT) {
        $Root = $env:GUESTQ_RROOT.TrimEnd([char]92, [char]47).Replace('\', '/')
        $Base = "$Root/bases/" + @{ 'me' = 'winme-stock-base.qcow2'; '98fe' = 'w98fe-pci.img'; '98se' = 'w98se-nonusb.qcow2' }[$Guest]
        $Cd = "$Root/bases/win98se-4.10.2222.iso"
        $Python = "$Root/tools/python/python.exe"
        $Qemu = "$Root/tools/qemu/qemu-system-x86_64.exe"
        $Need += @($Python, $Base, $Cd, $Qemu)
    }
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    foreach ($Path in $Missing) { Write-Output "missing: $Path" }
    if ($Missing.Count) { exit 4 }
    if ($env:GUESTQ_DRYRUN -eq '1') { Write-Output 'dry run ok'; exit 0 }
    if (-not $env:GUESTQ_RROOT -or $env:GUESTQ_ID -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$') { throw 'A guest queue job on a box is required' }
    $Work = (Split-Path -Parent $PSScriptRoot).Replace('\', '/') + "/runs/$env:GUESTQ_ID"
    if (Test-Path -LiteralPath $Work) { throw "Work already exists: $Work" }
    New-Item -ItemType Directory -Force -Path $Work | Out-Null
    $env:TEMP = $Work
    $env:TMP = $Work
    foreach ($F in 'SETUP.EXE','RDCUPAD.SYS','RDCUPAD9.INF') { Write-Output ((Get-FileHash "$L/pkg/KIT1/98-me/$F").Hash.ToLower() + " $F") }
    Write-Output "base $Base qemu $((Get-FileHash $Qemu).Hash.ToLower()) results $Work"
    $Arguments = @('-B', '-u', "$L/run_pad9x.py", 'one', '--base', $Base, '--package', "$L/pkg", '--shared', "$L/rig/guests",
                   '--work', $Work, '--cdrom', $Cd, '--qemu', $Qemu, '--port', $env:GUESTQ_PORTBASE, '--guest', $Guest)
    if ($When -eq 'present') { $Arguments += '--present' }
    if ($When -eq 'layout1') { $Arguments += @('--pad-layout', '1') }
    & $Python @Arguments
    $Code = $LASTEXITCODE
    # This run's own disks and scratch pictures; the logs stay.
    Get-ChildItem -LiteralPath $Work -Recurse -File |
        Where-Object { '.qcow2', '.ppm' -contains $_.Extension } | Remove-Item -Force
} catch {
    Write-Output $_.Exception.Message
}
Write-Output ("exit $Code; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
exit $Code
