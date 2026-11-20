#requires -Version 5.1
<#
Build + flash a fresh 512K image:
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File F:\LS_SDK-1.1.0\SUTO_Firmware\build_and_flash.ps1
Build + existing fw tests only (no J-Link installation/probe needed):
  powershell.exe -NoProfile -ExecutionPolicy Bypass -File F:\LS_SDK-1.1.0\SUTO_Firmware\build_and_flash.ps1 -BuildOnly
Overrides: -Serial <probe-serial> -Speed 1000 -JLinkPath "C:\Program Files\SEGGER\JLink\JLink.exe"
Uses the official scons build (SConstruct) with the official GCC 10.2.1 toolchain.
Flash = [0x18000000,0x18080000): 524288 bytes, including fresh TinyFS/OTA data.
Each run keeps separate logs under build/flash-logs. Startup is requested
only after full readback validation.
A verified flash/start request is NOT an LCD/button/BLE functional test.
This file is ASCII so Windows PowerShell 5.1 needs no encoding configuration.
#>
[CmdletBinding()]
param(
    [switch]$BuildOnly,
    [ValidatePattern('^[0-9]+$')][string]$Serial = '88882023',
    [ValidateRange(1, 50000)][int]$Speed = 1000,
    [ValidateNotNullOrEmpty()][string]$JLinkPath = 'C:\Program Files\SEGGER\JLink\JLink.exe'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
# Use this PowerShell's built-in commands even when PSModulePath came from PowerShell 7.
Import-Module (Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1') -Force
$runDir = $null
$stage = 'prepare'
$result = [ordered]@{
    startedUtc = [DateTime]::UtcNow.ToString('o'); status = 'running'; stage = $stage
    buildOnly = [bool]$BuildOnly; serial = $Serial; speedKHz = $Speed
    candidateSource = $null; files = @(); imageVerified = $false
    startupRequested = $false; error = $null
}

function Invoke-LoggedNative {
    param([string]$Name, [string]$Exe, [string[]]$Arguments,
          [string]$WorkingDirectory, [int]$TimeoutSeconds, [string[]]$Commands)
    $recordPath = Join-Path $runDir "$Name.json"
    $record = [ordered]@{
        executable = $Exe; arguments = $Arguments; workingDirectory = $WorkingDirectory
        startedUtc = [DateTime]::UtcNow.ToString('o'); timeoutSeconds = $TimeoutSeconds
        exitCode = $null; timedOut = $false; error = $null
    }
    $start = @{
        FilePath = $Exe; ArgumentList = $Arguments; WorkingDirectory = $WorkingDirectory
        WindowStyle = 'Hidden'; PassThru = $true
        RedirectStandardOutput = Join-Path $runDir "$Name.stdout.log"
        RedirectStandardError = Join-Path $runDir "$Name.stderr.log"
    }
    if ($Commands) {
        $inputPath = Join-Path $runDir "$Name.commands.jlink"
        [IO.File]::WriteAllLines($inputPath, $Commands, [Text.Encoding]::ASCII)
        $start.RedirectStandardInput = $inputPath
    }
    $record | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $recordPath -Encoding UTF8
    Write-Host "[$Name] $Exe $($Arguments -join ' ')"
    $process = $null
    try {
        $process = Start-Process @start
        $null = $process.Handle
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            $record.timedOut = $true
            $process.Kill()
            $null = $process.WaitForExit(5000)
            throw "$Name timed out; stopped this process. No retry."
        }
        $record.exitCode = $process.ExitCode
        Get-Content -LiteralPath $start.RedirectStandardOutput -Encoding UTF8 | ForEach-Object { Write-Host $_ }
        Get-Content -LiteralPath $start.RedirectStandardError -Encoding UTF8 | ForEach-Object { Write-Host $_ }
        if ($null -eq $record.exitCode -or $record.exitCode -ne 0) {
            throw "$Name failed (exit $($record.exitCode))."
        }
    }
    catch {
        $record.error = $_.Exception.Message
        throw
    }
    finally {
        $record['finishedUtc'] = [DateTime]::UtcNow.ToString('o')
        $record | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $recordPath -Encoding UTF8
        if ($null -ne $process) { $process.Dispose() }
    }
}

function Assert-ProbeIdle {
    $busy = @(Get-Process | Where-Object {
        if ($_.ProcessName -notmatch '^(JLink|JFlash|JRun|JScope|Ozone|openocd|ST-LINK|pyocd|probe-rs|arm-none-eabi-gdb|UV4|IarIdePm|cspybat|CrossWorks)') {
            return $false
        }
        # Only exempt OpenOCD when it explicitly selects a different probe.
        if ($_.ProcessName -eq 'openocd') {
            $process = Get-CimInstance Win32_Process -Filter "ProcessId = $($_.Id)"
            if ($null -ne $process) {
                $selections = [regex]::Matches([string]$process.CommandLine,
                    '(?i)(?:^|\s)-c\s+"adapter\s+serial\s+([^"]*)"(?=\s|$)')
                if ($selections.Count -eq 1) {
                    $selectedSerial = $selections[0].Groups[1].Value
                    if ($selectedSerial -match '^[A-Za-z0-9:_-]+$' -and
                        $selectedSerial.TrimStart('0') -ne $Serial.TrimStart('0')) { return $false }
                }
            }
        }
        return $true
    })
    if ($busy.Count) {
        throw "Debugger already running: $(($busy | ForEach-Object { '{0}({1})' -f $_.ProcessName, $_.Id }) -join ', '). Close it first."
    }
}

function Invoke-JLink {
    param([string]$Name, [string]$Device, [string[]]$Commands, [int]$TimeoutSeconds)
    Assert-ProbeIdle
    Invoke-LoggedNative -Name $Name -Exe $JLinkPath -WorkingDirectory $runDir -TimeoutSeconds $TimeoutSeconds `
        -Arguments @('-SelectEmuBySN', $Serial, '-Device', $Device, '-If', 'SWD', '-Speed', "$Speed",
                     '-AutoConnect', '1', '-NoGui', '1', '-ExitOnError', '1') -Commands $Commands
}

function Read-Flash {
    param([string]$Path)
    [byte[]]$data = [IO.File]::ReadAllBytes($Path)
    if ($data.Length -ne 0x80000) { throw "$Path must be exactly 524288 bytes (got $($data.Length))." }
    $allZero = $true
    $allFF = $true
    foreach ($value in $data) {
        if ($value -ne 0) { $allZero = $false }
        if ($value -ne 255) { $allFF = $false }
        if (-not $allZero -and -not $allFF) { break }
    }
    if ($allZero -or $allFF) { throw "$Path is entirely 00 or FF; stopping." }
    return ,$data
}

function Assert-Bytes {
    param([byte[]]$Expected, [byte[]]$Actual, [int]$Offset, [int]$Count, [string]$Label)
    for ($i = $Offset; $i -lt $Offset + $Count; $i++) {
        if ($Expected[$i] -ne $Actual[$i]) { throw ('{0}: mismatch at flash offset 0x{1:X}.' -f $Label, $i) }
    }
}

function Write-NewImage {
    param([string]$Path, [byte[]]$Bytes)
    $stream = [IO.File]::Open($Path, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
    try { $stream.Write($Bytes, 0, $Bytes.Length) }
    finally { $stream.Dispose() }
}

function Image-Record {
    param([string]$Path)
    return [ordered]@{ path = $Path; bytes = (Get-Item -LiteralPath $Path).Length
                      sha256 = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash }
}

try {
    $logs = Join-Path $PSScriptRoot 'build\flash-logs'
    $null = New-Item -ItemType Directory -Path $logs -Force
    $newDir = Join-Path $logs ('build_flash_{0}_{1}' -f (Get-Date -Format 'yyyyMMdd_HHmmss_fff'), [Guid]::NewGuid().ToString('N'))
    # No -Force here: an existing run directory must never be reused.
    $null = New-Item -ItemType Directory -Path $newDir
    $runDir = $newDir
    Write-Host "Logs: $runDir"
    if ($BuildOnly) { Write-Host 'BuildOnly: build and fw tests; no hardware access.' }
    else {
        Write-Host "WILL FLASH fresh 512K [0x18000000,0x18080000), then request startup. Probe $Serial, SWD $Speed kHz."
        # Check before rebuilding as well as before each hardware session.
        Assert-ProbeIdle
    }

    $stage = 'build'
    $scons = Join-Path $PSScriptRoot '.venv\Scripts\scons.exe'
    # Official scons build: tools are located by name on PATH (sdk/tools/arm-gcc.py).
    # .venv\Scripts provides python (intelhex) for the SDK post-processing scripts.
    $env:PATH = (Join-Path $PSScriptRoot 'toolchain\gcc-arm-none-eabi-10-2020-q4-major\bin') + ';' + (Join-Path $PSScriptRoot '.venv\Scripts') + ';' + $env:PATH
    $env:PYTHONUTF8 = '1'
    # Build all release artifacts from fresh objects.
    Invoke-LoggedNative '01-clean' $scons @('-c', 'fw') $PSScriptRoot 300
    Invoke-LoggedNative '02-build' $scons @('fw') $PSScriptRoot 900
    # Keep the compiler output with the build artifacts.
    Copy-Item -LiteralPath (Join-Path $runDir '02-build.stdout.log') -Destination (Join-Path $PSScriptRoot 'build\scons.log') -Force
    $stage = 'fw-tests'
    Invoke-LoggedNative '03-tests' $scons @('fw-test') $PSScriptRoot 300
    if ($BuildOnly) {
        $result.status = 'built-and-tested'
        Write-Host 'Build and fw tests passed. No J-Link invocation.'
        return
    }

    $stage = 'flash-preflight'
    $JLinkPath = (Resolve-Path -LiteralPath $JLinkPath).ProviderPath
    if (-not (Test-Path -LiteralPath $JLinkPath -PathType Leaf)) { throw 'JLinkPath must be an executable file.' }
    $devices = Join-Path $env:APPDATA 'SEGGER\JlinkDevices'
    foreach ($name in @('LinkedSemi.xml', 'LinkedSemi\LE501X.jlinkscript', 'LinkedSemi\le501x_flash_algo.elf')) {
        $path = Join-Path $devices $name
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Official LE501X loader is missing: $path" }
    }
    $result.candidateSource = Join-Path $PSScriptRoot 'build\le501x\suto_40c_flash_512k.bin'
    $candidate = Read-Flash $result.candidateSource
    for ($i = 0x7C000; $i -lt $candidate.Length; $i++) {
        if ($candidate[$i] -ne 255) { throw 'TinyFS and OTA Settings must be erased in the fresh image.' }
    }
    $candidatePath = Join-Path $runDir 'candidate_flash_512k.bin'
    Write-NewImage $candidatePath $candidate
    $candidateRecord = Image-Record $candidatePath
    $result.files += $candidateRecord
    # Persist image hashes and provenance before the first write attempt.
    $result.stage = 'flash'
    $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $runDir 'result.json') -Encoding UTF8

    $stage = 'flash'
    # IWDG survives SYSRESETREQ; stop it while halted for the full-image compare/program.
    # Application startup reinitializes it through HAL_IWDG_Init.
    Invoke-JLink '04-flash' 'LE501X' @(
        'h', 'w4 0x40021C08, 0', 'loadbin "candidate_flash_512k.bin", 0x18000000',
        'verifybin "candidate_flash_512k.bin", 0x18000000',
        'savebin "post_flash_512k.bin", 0x18000000, 0x80000', 'exit'
    ) 300
    $stage = 'readback'
    $readbackPath = Join-Path $runDir 'post_flash_512k.bin'
    $readback = Read-Flash $readbackPath
    $readbackRecord = Image-Record $readbackPath
    $result.files += $readbackRecord
    if ($readbackRecord.sha256 -ne $candidateRecord.sha256) { throw 'Full readback SHA256 mismatch; startup will not be requested.' }
    Assert-Bytes $candidate $readback 0 0x80000 'Full readback byte comparison'
    $result.imageVerified = $true
    Write-Host 'Full image verification passed: all 524288 bytes.'

    $stage = 'startup'
    $result.startupRequested = $true
    Invoke-JLink '05-startup' 'LE501X' @('r', 'g', 'exit') 30
    $result.status = 'verified-and-start-requested'
    Write-Host 'Flash/readback verified; reset/run commands completed. LCD/button/BLE functionality was NOT tested.'
}
catch {
    $result.status = 'failed'
    $result.error = $_.Exception.Message
    Write-Host "STOPPED at $stage. No automatic retry/rollback. Evidence: $runDir"
    throw
}
finally {
    if ($null -ne $runDir) {
        $result.stage = $stage
        $result['finishedUtc'] = [DateTime]::UtcNow.ToString('o')
        $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $runDir 'result.json') -Encoding UTF8
    }
}
