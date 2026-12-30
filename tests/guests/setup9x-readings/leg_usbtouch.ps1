# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue entry of the 98, 98 SE and Me USB touch Setup readings (run_usbtouch9x.py).
# Exit 0 pass, 1 a failed check or run, 4 a missing or unusable input.
param([Parameter(Position=0)][ValidateSet('touch','mouse','ps2')][string]$Variant = 'touch',
      [Parameter(Position=1)][ValidateSet('98se','me','98fe')][string]$Guest = '98se',
      [Parameter(Position=2)][ValidateSet('','standby','control','unlisted','restarts','restartcontrol','quick','quickcontrol','removals','norestore','nowheel','removalcontrol','vmd','vmdwindows','vmdother','vmdgone','vmdupdate','vmddevice','vmdloader')][string]$Extra = '')
$ErrorActionPreference = 'Stop'
$Start = Get-Date
$Code = 4
try {
    if ($env:GUESTQ_ID -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$') { throw 'A guest queue job ID is required' }
    $L = $PSScriptRoot.Replace('\', '/')
    $Root = if ($env:GUESTQ_RROOT) { $env:GUESTQ_RROOT.TrimEnd([char]92, [char]47).Replace('\', '/') }
    $Bases = if ($env:RDC_WINHID_BASES) { $env:RDC_WINHID_BASES } elseif ($Root) { "$Root/bases" }
    $Python = if ($env:RDC_WINHID_PYTHON) { $env:RDC_WINHID_PYTHON } elseif ($Root) { "$Root/tools/python/python.exe" }
    $QemuDir = if ($env:RDC_WINHID_QEMU) { $env:RDC_WINHID_QEMU } elseif ($Root) { "$Root/tools/qemu" }
    if (-not $Bases -or -not $Python -or -not $QemuDir) { throw 'missing: GUESTQ_RROOT, or RDC_WINHID_BASES, RDC_WINHID_PYTHON and RDC_WINHID_QEMU' }
    $Base = "$Bases/" + $(if ($Guest -eq 'me') { 'winme-stock-base.qcow2' } elseif ($Guest -eq '98fe') { 'w98fe-pci.img' } else { 'w98se-nonusb.qcow2' })
    $Cd = "$Bases/win98se-4.10.2222.iso"
    $Qemu = "$QemuDir/qemu-system-x86_64.exe"
    $Need = @($Python, $Base, $Cd, $Qemu, "$QemuDir/qemu-img.exe", "$L/run_usbtouch9x.py", "$L/cff3emu.py", "$L/vxdlist9x.py", "$L/judge.py",
              "$L/run_rdchid.py", "$L/pkg/RDCSTAGE.EXE", "$L/rig/guests/run_e0.py", "$L/pkg/KIT1/SHA256.TXT")
    $Need += @('SETUP.EXE','RDCHDI.EXE','RDCTOUCH.SYS','RDCTCH9X.INF' | ForEach-Object { "$L/pkg/KIT1/98-me/$_" })
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    foreach ($Path in $Missing) { Write-Output "missing: $Path" }
    if ($Missing.Count) { exit 4 }
    if ($env:GUESTQ_DRYRUN -eq '1') {
        & $Python -B -c 'import sys; sys.path[:0] = sys.argv[1:]; import run_usbtouch9x, run_e0' $L "$L/rig/guests"
        if ($LASTEXITCODE -ne 0) { throw 'The runner or the shared rig does not load' }
        Write-Output 'dry run ok'
        $Code = 0
    } else {
        $Port = 0
        if (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900) { throw 'A guest queue port block is required' }
        $Work = (Split-Path -Parent $PSScriptRoot).Replace('\', '/') + "/runs/$env:GUESTQ_ID"
        if (Test-Path -LiteralPath $Work) { throw "Work already exists: $Work" }
        New-Item -ItemType Directory -Force -Path $Work | Out-Null
        $env:TEMP = $Work
        $env:TMP = $Work
        foreach ($F in 'SETUP.EXE','RDCTOUCH.SYS','RDCTCH9X.INF') { Write-Output ((Get-FileHash "$L/pkg/KIT1/98-me/$F").Hash.ToLower() + " $F") }
        Write-Output 'usb-windows: none installed, rdc-winwdm: none installed; this leg uses the USB drivers of Windows itself (released: usb-windows 0.2.2.0, rdc-winwdm 1.8)'
        Write-Output "base $Base qemu $((Get-FileHash $Qemu).Hash.ToLower()) results $Work"
        & $Python -B -u "$L/run_usbtouch9x.py" one --base $Base --package "$L/pkg" --shared "$L/rig/guests" `
            --work $Work --cdrom $Cd --qemu $Qemu --port $Port --guest $Guest $(if ($Variant -ne 'touch') { '--mouse' }) $(if ($Variant -eq 'ps2') { '--ps2only' }) $(if ($Extra -eq 'standby' -or ($Extra -ne '' -and $Extra -notin 'unlisted','restarts','restartcontrol','quick','quickcontrol','removals','norestore','nowheel','removalcontrol','vmd','vmdwindows','vmdother','vmdgone','vmdupdate','vmddevice','vmdloader' -and $Variant -ne 'touch')) { '--standby' }) $(if ($Extra -in 'removals','norestore','nowheel','removalcontrol') { '--removals' }) $(if ($Extra -eq 'nowheel') { '--nowheel' }) $(if ($Extra -eq 'norestore') { '--norestore' }) $(if ($Extra -in 'control', 'restartcontrol', 'quickcontrol', 'removalcontrol') { '--control' }) $(if ($Extra -like 'restart*') { '--restarts' }) $(if ($Extra -like 'quick*') { '--quick' }) $(if ($Extra -eq 'unlisted') { '--unlisted' }) $(if ($Extra -like 'vmd*') { '--vmd'; if ($Extra -eq 'vmd') { 'setup' } else { $Extra.Substring(3) } })
        $Code = $LASTEXITCODE
        Get-ChildItem -LiteralPath $Work -Recurse -File |
            Where-Object { '.qcow2', '.ppm' -contains $_.Extension } | Remove-Item -Force
    }
} catch {
    Write-Output $_.Exception.Message
}
Write-Output ("exit $Code; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
exit $Code
