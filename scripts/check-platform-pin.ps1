# SPDX-License-Identifier: GPL-2.0-or-later
param([string]$PlatformDir = $env:PLATFORMDIR)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$checker = Join-Path $root 'src/nt/platform_paths.py'
$argsForChecker = @()
if ($PlatformDir) {
    $argsForChecker += @('-PlatformDir', $PlatformDir)
}
& python -B $checker @argsForChecker
exit $LASTEXITCODE
