# SPDX-License-Identifier: GPL-2.0-or-later
# Guest queue entry of the 95 and 98-me Setup reading. Exit 0 pass, 1 a
# failed check or run, 4 a missing or unusable input.
param([Parameter(Mandatory=$true, Position=0)][ValidateSet('98se','me','95osr2','95rtm')][string]$Guest,
      [Parameter(Position=1)][string]$Until)
# "serial" in place of a boot: the serial touch screen reading (run_serial9x.py).
$ErrorActionPreference = 'Stop'
$Runner = 'run_setup9x'
if ($Until -eq 'serial') { $Runner = 'run_serial9x'; $Until = '' }
# The same with calibration between the installed start and the removal.
if ($Until -eq 'calser') { $Runner = 'run_calser9x'; $Until = '' }
$Start = Get-Date
$Code = 4
try {
    if ($env:GUESTQ_ID -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$') { throw 'A guest queue job ID is required' }
    $L = $PSScriptRoot.Replace('\', '/')
    $Root = if ($env:GUESTQ_RROOT) { $env:GUESTQ_RROOT.TrimEnd([char]92, [char]47).Replace('\', '/') }
    $Bases = if ($env:RDC_WINHID_BASES) { $env:RDC_WINHID_BASES } elseif ($Root) { "$Root/bases" }
    $Python = if ($env:RDC_WINHID_PYTHON) { $env:RDC_WINHID_PYTHON } elseif ($Root) { "$Root/tools/python/python.exe" }
    if (-not $Bases -or -not $Python) { throw 'missing: GUESTQ_RROOT, or RDC_WINHID_BASES and RDC_WINHID_PYTHON' }
    $Base = "$Bases/" + $(switch ($Guest) {
        '98se' { 'w98se-nonusb.qcow2' }
        'me' { 'winme-stock-base.qcow2' }
        '95osr2' { 'dos-win95-osr2.img' }
        '95rtm' { 'win95-rtm-first.img' }
    })
    $Qemu = "$L/qemu/qemu-system-x86_64.exe"
    $Folder = if ($Guest -like '95*') { '95' } else { '98-me' }
    $Need = @($Python, $Base, $Qemu, "$L/qemu/qemu-img.exe", "$L/qemu/pc-bios/bios-256k.bin", "$L/run_setup9x.py", "$L/$Runner.py", "$L/disk9x.py", "$L/fatcheck.py",
              "$L/judge.py", "$L/setupallow.h", "$L/run_rdchid.py", "$L/run_desktop_serial.py", "$L/run_serial.py",
              "$L/serial_judge.py", "$L/boot95/Boot.img", "$L/pkg/RDCSTAGE.EXE", "$L/rig/guests/run_e0.py")
    if ($Runner -eq 'run_calser9x') {
        $Need += @("$L/run_serial9x.py", "$L/calstep9x.py", "$L/pkg/KIT1/tools/RDCHCF32.EXE")
    }
    foreach ($Kit in 'KIT1','KIT2') {
        $Need += "$L/pkg/$Kit/SHA256.TXT"
        $Need += @('SETUP.EXE','RDCHDI.EXE','RDCHID.VXD','RDCMOU.DRV','RDCWHL.EXE' | ForEach-Object { "$L/pkg/$Kit/$Folder/$_" })
    }
    $Missing = @($Need | Where-Object { -not (Test-Path -LiteralPath $_ -PathType Leaf) })
    foreach ($Path in $Missing) { Write-Output "missing: $Path" }
    if ($Missing.Count) { exit 4 }
    foreach ($Name in 'RDCHID.VXD','RDCMOU.DRV','RDCWHL.EXE') {
        $Hash = @('KIT1','KIT2' | ForEach-Object { (Get-FileHash "$L/pkg/$_/$Folder/$Name").Hash })
        if ($Hash[0] -eq $Hash[1]) { throw "the two kits hold the same $Name" }
    }
    if ($env:GUESTQ_DRYRUN -eq '1') {
        & $Python -B -c 'import sys; sys.path[:0] = sys.argv[2:]; import importlib; importlib.import_module(sys.argv[1]); import run_e0, run_desktop_serial' $Runner $L "$L/rig/guests"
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
        Write-Output "guest $Guest base $Base results $Work"
        & $Python -B -u "$L/$Runner.py" one --guest $Guest --base $Base --package "$L/pkg" --shared "$L/rig/guests" `
            --work $Work --qemu $Qemu --port $Port --boot-floppy "$L/boot95/Boot.img" $(if ($Until -like 'repeat:*') { '--repeat'; $Until.Substring(7) } elseif ($Until) { '--until'; $Until })
        $Code = $LASTEXITCODE
        # -Include does nothing beside -LiteralPath, so the names are matched here.
        Get-ChildItem -LiteralPath $Work -Recurse -File |
            Where-Object { '.qcow2', '.keep', '.raw', '.ppm' -contains $_.Extension } | Remove-Item -Force
    }
} catch {
    Write-Output $_.Exception.Message
}
Write-Output ("exit $Code; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
exit $Code
