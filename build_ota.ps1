#requires -Version 5.1
[CmdletBinding()]
param([string]$RecoveryVersion = 'auto')
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$python = Join-Path $PSScriptRoot '.venv\Scripts\python.exe'
$scons = Join-Path $PSScriptRoot '.venv\Scripts\scons.exe'
$toolchainBin = Join-Path $PSScriptRoot 'toolchain\gcc-arm-none-eabi-10-2020-q4-major\bin'
Push-Location $PSScriptRoot
try {
    & $python -c 'import ecdsa, cryptography, bleak, intelhex'
    if ($LASTEXITCODE -ne 0) { throw 'Install dependencies: .venv\Scripts\python.exe -m pip install -r requirements.txt' }
    & $python tools/ota_package.py check-key
    if ($LASTEXITCODE -ne 0) { throw 'OTA key check failed.' }
    # 官方 scons 构建：使用项目 toolchain 目录（arm-gcc.py 按命令名在 PATH 里找）；
    # SDK 后处理脚本用命令名 python，需要 .venv\Scripts 提供带 intelhex 的解释器。
    $env:PATH = "$toolchainBin;$(Join-Path $PSScriptRoot '.venv\Scripts');$env:PATH"
    $env:PYTHONUTF8 = '1'
    & $scons -c fw "recovery_version=$RecoveryVersion" | Out-Null    # 发布前清理构建产物
    if ($LASTEXITCODE -ne 0) { throw 'Clean failed.' }
    New-Item -ItemType Directory -Path (Join-Path $PSScriptRoot 'build') -Force | Out-Null
    & $scons fw "recovery_version=$RecoveryVersion" 2>&1 | Tee-Object -FilePath build\scons.log
    if ($LASTEXITCODE -ne 0) { throw 'Build failed.' }
    # fw-test 验证签名、分区、两份 Recovery 与未修改的官方 SBL。
    & $scons fw-test "recovery_version=$RecoveryVersion"
    if ($LASTEXITCODE -ne 0) { throw 'Firmware tests failed.' }
    & $python tools/ota_tools_check.py
    if ($LASTEXITCODE -ne 0) { throw 'OTA script tests failed.' }
}
finally { Pop-Location }
