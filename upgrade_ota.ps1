#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Address,
    [string]$Package = (Join-Path $PSScriptRoot 'build\le501x\suto_40c.ota.zip'),
    [switch]$Scan
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$clientArgs = @((Join-Path $PSScriptRoot 'tools\ota_upgrade.py'))
if ($Scan -or -not $Address) { $clientArgs += '--scan' }
else { $clientArgs += @('--address', $Address, '--package', $Package) }
& $python @clientArgs
if ($LASTEXITCODE -ne 0) { throw 'OTA command failed.' }
