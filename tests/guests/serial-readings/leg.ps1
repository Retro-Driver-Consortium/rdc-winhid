# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory=$true,Position=0)][string]$Python,
    [Parameter(Mandatory=$true,Position=1)][string]$Qemu,
    [Parameter(Mandatory=$true,Position=2)][string]$Base,
    [Parameter(Mandatory=$true,Position=3)][string]$Shared,
    [Parameter(Mandatory=$true,Position=4)][string]$WorkRoot,
    [Parameter(Position=5)][ValidateSet('nt4','nt31','nt35','nt351')][string]$System = 'nt4'
)
$ErrorActionPreference = 'Stop'
$Start = Get-Date
$Code = 4
try {
    if ($env:GUESTQ_ID -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $env:GUESTQ_ID.EndsWith('.')) {
        throw 'A valid guest queue job ID is required'
    }
    $Package = Join-Path $PSScriptRoot 'pkg'
    $Runner = Join-Path $PSScriptRoot 'run_serial.py'
    $Work = Join-Path $WorkRoot $env:GUESTQ_ID
    if (Test-Path -LiteralPath $Work) { throw "Work already exists: $Work" }
    # NT 4.0 runs SPROBE.CMD with the registry files and RDCOFF.EXE; NT 3.x
    # runs SPROBE.EXE alone, which writes RDCTSER.INI and shuts down itself.
    if ($System -eq 'nt4') {
        $Names = 'RDCTSER.SYS','RDCTSER.INI','RDCTSER.REG','SPROBE.EXE','RDCOFF.EXE'
        $Scripts = "$PSScriptRoot/SPROBE.CMD", "$PSScriptRoot/SERIAL.REG"
    } else {
        $Names = 'RDCTSER.SYS','RDCTSER.INI','SPROBE.EXE'
        $Scripts = @()
    }
    $Files = $Names | ForEach-Object { Join-Path $Package $_ }
    $Need = @($Python, $Qemu, $Base, $Runner, "$Shared/run_e0.py", "$Shared/qemuguest.py",
              "$PSScriptRoot/serial_judge.py",
              (Join-Path (Split-Path $Qemu) 'qemu-img.exe')) + $Scripts + $Files
    foreach ($Path in $Need) {
        if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing $Path" }
    }
    if ($env:GUESTQ_DRYRUN -eq '1') {
        $Code = 0
    } else {
        $Port = 0
        if (-not [int]::TryParse($env:GUESTQ_PORTBASE, [ref]$Port) -or $Port -lt 5900 -or $Port -gt 65533) {
            throw 'A valid guest queue port block is required'
        }
        foreach ($Path in $Files) {
            Write-Output ((Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash + " $Path")
        }
        Write-Output "Reading output $Work ($System)"
        & $Python -I -B -u $Runner one --qemu $Qemu --base $Base --shared $Shared --package $Package --work $Work --port $Port --system $System
        $Code = $LASTEXITCODE
    }
} catch {
    Write-Output "Error $($_.Exception.Message)"
} finally {
    Write-Output ("exit $Code; end " + (Get-Date).ToString('HH:mm:ss') + "; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
}
exit $Code
