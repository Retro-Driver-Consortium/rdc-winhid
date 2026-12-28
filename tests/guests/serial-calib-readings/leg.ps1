# SPDX-License-Identifier: GPL-2.0-or-later
param(
    [Parameter(Mandatory=$true,Position=0)][string]$Python,
    [Parameter(Mandatory=$true,Position=1)][string]$Qemu,
    [Parameter(Mandatory=$true,Position=2)][string]$Base,
    [Parameter(Mandatory=$true,Position=3)][string]$Shared,
    [Parameter(Mandatory=$true,Position=4)][string]$WorkRoot,
    [Parameter(Mandatory=$true,Position=5)][ValidateSet('nt4','nt31','nt35','nt351')][string]$System,
    [Parameter(Mandatory=$true,Position=6)][ValidateSet('cal','auto','noframes')][string]$Mode
)
$ErrorActionPreference = 'Stop'
$Start = Get-Date
$Code = 4
try {
    if ($env:GUESTQ_ID -notmatch '^[A-Za-z0-9_-][A-Za-z0-9_.-]*$' -or $env:GUESTQ_ID.EndsWith('.')) {
        throw 'A valid guest queue job ID is required'
    }
    $Package = Join-Path $PSScriptRoot 'pkg'
    $Runner = Join-Path $PSScriptRoot 'run_serialcal.py'
    $Work = Join-Path $WorkRoot $env:GUESTQ_ID
    if (Test-Path -LiteralPath $Work) { throw "Work already exists: $Work" }
    $Client = if ($System -eq 'nt31' -or $System -eq 'nt35') { 'RDCHCFN.EXE' } else { 'RDCHCF32.EXE' }
    $Files = 'RDCTSER.SYS','RDCTSER.INI','SPROBE.EXE',$Client | ForEach-Object { Join-Path $Package $_ }
    $Need = @($Python, $Qemu, $Base, $Runner, "$Shared/run_e0.py", "$Shared/qemuguest.py",
              "$PSScriptRoot/calpanel.py", "$PSScriptRoot/../serial-readings/run_serial.py",
              "$PSScriptRoot/../serial-readings/serial_judge.py",
              (Join-Path (Split-Path $Qemu) 'qemu-img.exe')) + $Files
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
        Write-Output "Reading output $Work ($System $Mode)"
        & $Python -I -B -u $Runner --qemu $Qemu --base $Base --shared $Shared --package $Package --work $Work --port $Port --system $System --mode $Mode
        $Code = $LASTEXITCODE
    }
} catch {
    Write-Output "Error $($_.Exception.Message)"
} finally {
    Write-Output ("exit $Code; end " + (Get-Date).ToString('HH:mm:ss') + "; seconds " + [int]((Get-Date) - $Start).TotalSeconds)
}
exit $Code
