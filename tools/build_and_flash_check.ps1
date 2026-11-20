#requires -Version 5.1
<#
Offline only; uses compiled mock executables and an isolated copy of the real script.
No modules, real builds, real J-Link, or hardware access.
Run: powershell.exe -NoProfile -ExecutionPolicy Bypass -File F:\LS_SDK-1.1.0\SUTO_Firmware\tools\build_and_flash_check.ps1
#>
[CmdletBinding()]
param()
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
Import-Module (Join-Path $PSHOME 'Modules\Microsoft.PowerShell.Utility\Microsoft.PowerShell.Utility.psd1') -Force
$main = Join-Path (Split-Path $PSScriptRoot -Parent) 'build_and_flash.ps1'
$ota = Join-Path (Split-Path $PSScriptRoot -Parent) 'build_ota.ps1'
foreach ($file in @($main, $PSCommandPath, $ota)) {
    $tokens = $null
    $parseErrors = $null
    $null = [Management.Automation.Language.Parser]::ParseFile($file, [ref]$tokens, [ref]$parseErrors)
    if ($parseErrors.Count) { throw ($parseErrors | Out-String) }
    if ($file -ne $ota -and @([IO.File]::ReadAllBytes($file) | Where-Object { $_ -gt 127 }).Count) { throw "Not ASCII: $file" }
}
Write-Host "PASS 3/3 PowerShell $($PSVersionTable.PSVersion) parses; 2/2 ASCII checks."

function Assert-True {
    param([bool]$Condition, [string]$Message)
    if (-not $Condition) { throw $Message }
}
# Deterministic process-list/collision mocks, scoped to this check only.
function Get-Process {
    if ($env:SUTO_CHECK_CASE -eq 'build-only') { throw 'BuildOnly inspected debugger processes.' }
    if ($env:SUTO_CHECK_CASE -eq 'busy') { [pscustomobject]@{ ProcessName = 'JLinkExisting'; Id = 42 } }
    if ($env:SUTO_CHECK_CASE -like 'openocd-*') { [pscustomobject]@{ ProcessName = 'openocd'; Id = 43 } }
}
function Get-CimInstance {
    param([string]$ClassName, [string]$Filter)
    Assert-True ($ClassName -eq 'Win32_Process' -and $Filter -eq 'ProcessId = 43') 'Unexpected process lookup.'
    $commands = @{
        'openocd-other-probe' = 'openocd.exe -c "adapter serial AA:BB:CC:DD:EE:FF" -f board/esp32s3-builtin.cfg'
        'openocd-target-probe' = 'openocd.exe -c "adapter serial ' + $env:SUTO_CHECK_SERIAL + '"'
        'openocd-padded-target' = 'openocd.exe -c "adapter serial 000' + $env:SUTO_CHECK_SERIAL + '"'
        'openocd-unknown-probe' = 'openocd.exe -f interface/jlink.cfg'
        'openocd-no-commandline' = $null
        'openocd-multiple-serials' = 'openocd.exe -c "adapter serial other" -c "adapter serial ' + $env:SUTO_CHECK_SERIAL + '"'
        'openocd-serial-expression' = 'openocd.exe -c "adapter serial $probe"'
    }
    [pscustomobject]@{ CommandLine = $commands[$env:SUTO_CHECK_CASE] }
}
function New-Item {
    [CmdletBinding()]
    param([string]$Path, [string]$ItemType, [switch]$Force)
    if ($env:SUTO_CHECK_CASE -eq 'directory-collision' -and (Split-Path $Path -Leaf) -like 'build_flash_*') {
        $null = Microsoft.PowerShell.Management\New-Item -ItemType Directory -Path $Path
        [IO.File]::WriteAllText((Join-Path $Path 'result.json'), 'keep-existing-evidence')
        [IO.File]::WriteAllBytes((Join-Path $Path 'candidate_flash_512k.bin'), [byte[]]@(1, 2, 3))
    }
    Microsoft.PowerShell.Management\New-Item @PSBoundParameters
}

$temp = Join-Path ([IO.Path]::GetTempPath()) ('suto-flash-check-' + [Guid]::NewGuid().ToString('N'))
$bin = Join-Path $temp 'Program Files\Mock\bin'
$null = [IO.Directory]::CreateDirectory($bin)
$savedEnvironment = @{}
foreach ($name in @('PATH', 'APPDATA', 'SUTO_CHECK_ROOT', 'SUTO_CHECK_CASE', 'SUTO_CHECK_SERIAL', 'SUTO_CHECK_SPEED')) {
    $savedEnvironment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
$allPassed = $false
try {
    # A real child process exercises exit codes, redirected stdin/stdout/stderr,
    # working directories, and exact command sequences without loading J-Link.
    $mockSource = @'
using System;
using System.IO;
using System.Linq;
class MockNative {
    static int Main(string[] args) {
        try {
            string root = Environment.GetEnvironmentVariable("SUTO_CHECK_ROOT");
            string mode = Environment.GetEnvironmentVariable("SUTO_CHECK_CASE");
            string name = Path.GetFileNameWithoutExtension(Environment.GetCommandLineArgs()[0]);
            string cwd = Directory.GetCurrentDirectory();
            File.AppendAllText(Path.Combine(root, "calls.log"), name + "|" + String.Join(" ", args) + "|" + cwd + "\n");
            Console.WriteLine("Offline mock " + name);
            Console.Error.WriteLine("Offline mock stderr captured.");
            if (name == "scons") {
                if (cwd != root) throw new Exception("Wrong build cwd");
                if (args.SequenceEqual(new[] { "-c", "fw" })) return 0;
                if (args.SequenceEqual(new[] { "fw" })) return mode == "build-fail" ? 18 : 0;
                if (args.SequenceEqual(new[] { "fw-test" })) return mode == "tests-fail" ? 19 : 0;
                throw new Exception("Unexpected scons arguments");
            }
            if (name != "mockprobe") throw new Exception("Unexpected executable");
            if (!cwd.StartsWith(Path.Combine(root, "build", "flash-logs") + Path.DirectorySeparatorChar))
                throw new Exception("Probe not in isolated run directory");
            string[] commands = Console.In.ReadToEnd().Split(new[] { '\r', '\n' }, StringSplitOptions.RemoveEmptyEntries);
            bool flash = commands[0] == "h";
            string[] expectedArgs = { "-SelectEmuBySN", Environment.GetEnvironmentVariable("SUTO_CHECK_SERIAL"),
                "-Device", "LE501X", "-If", "SWD", "-Speed", Environment.GetEnvironmentVariable("SUTO_CHECK_SPEED"),
                "-AutoConnect", "1", "-NoGui", "1", "-ExitOnError", "1" };
            if (!args.SequenceEqual(expectedArgs)) throw new Exception("Wrong probe arguments");
            string[] expectedCommands = flash ? new[] {
                "h", "w4 0x40021C08, 0", "loadbin \"candidate_flash_512k.bin\", 0x18000000", "verifybin \"candidate_flash_512k.bin\", 0x18000000",
                "savebin \"post_flash_512k.bin\", 0x18000000, 0x80000", "exit"
            } : new[] { "r", "g", "exit" };
            if (!commands.SequenceEqual(expectedCommands)) throw new Exception("Unexpected J-Link commands");
            if (flash) {
                if (mode == "flash-fail") return 23;
                byte[] image = File.ReadAllBytes("candidate_flash_512k.bin");
                if (image.Length != 524288) throw new Exception("Wrong full image size");
                if (image.Skip(0x7C000).Any(value => value != 255)) throw new Exception("Persistent data is not fresh");
                File.WriteAllBytes(Path.Combine(root, "board.bin"), image);
                if (mode == "readback-mismatch") image[0x7C000] ^= 1;
                if (mode == "readback-short") Array.Resize(ref image, image.Length - 1);
                File.WriteAllBytes("post_flash_512k.bin", image);
            } else {
                if (!File.Exists("post_flash_512k.bin")) throw new Exception("Startup before readback");
                if (mode == "startup-fail") return 24;
            }
            return 0;
        } catch (Exception e) { Console.Error.WriteLine(e); return 99; }
    }
}
'@
    # Compile the same .NET Framework mock for both Windows PowerShell and pwsh.
    & (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') -NoProfile -NonInteractive -Command {
        param($assembly, $source)
        $ErrorActionPreference = 'Stop'
        $ProgressPreference = 'SilentlyContinue'
        Add-Type -OutputAssembly $assembly -OutputType ConsoleApplication -TypeDefinition $source
    } -args (Join-Path $bin 'mockprobe.exe'), $mockSource
    if ($LASTEXITCODE -ne 0) { throw "Mock compilation failed (exit $LASTEXITCODE)." }
    # The real script invokes .venv\Scripts\scons.exe inside the isolated project copy;
    # each fixture gets the same compiled mock under that name. Real build tools are never used.
    Write-Host 'PASS scons/probe mocks compiled; real build tools and J-Link are not touched.'
    $cases = @(
        @{ Name = 'success'; Calls = 5; Stage = 'startup'; Error = '' },
        @{ Name = 'build-only'; Calls = 3; Stage = 'fw-tests'; Error = '' },
        @{ Name = 'build-fail'; Calls = 2; Stage = 'build'; Error = 'exit 18' },
        @{ Name = 'tests-fail'; Calls = 3; Stage = 'fw-tests'; Error = 'exit 19' },
        @{ Name = 'candidate-short'; Calls = 3; Stage = 'flash-preflight'; Error = 'exactly 524288' },
        @{ Name = 'candidate-zero'; Calls = 3; Stage = 'flash-preflight'; Error = 'entirely 00 or FF' },
        @{ Name = 'candidate-ff'; Calls = 3; Stage = 'flash-preflight'; Error = 'entirely 00 or FF' },
        @{ Name = 'candidate-stale'; Calls = 3; Stage = 'flash-preflight'; Error = 'must be erased' },
        @{ Name = 'flash-fail'; Calls = 4; Stage = 'flash'; Error = 'exit 23' },
        @{ Name = 'readback-mismatch'; Calls = 4; Stage = 'readback'; Error = 'Full readback SHA256 mismatch' },
        @{ Name = 'readback-short'; Calls = 4; Stage = 'readback'; Error = 'exactly 524288' },
        @{ Name = 'startup-fail'; Calls = 5; Stage = 'startup'; Error = 'exit 24' },
        @{ Name = 'busy'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'openocd-other-probe'; Calls = 5; Stage = 'startup'; Error = '' },
        @{ Name = 'openocd-target-probe'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'openocd-padded-target'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'openocd-unknown-probe'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'openocd-no-commandline'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'openocd-multiple-serials'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'openocd-serial-expression'; Calls = 0; Stage = 'prepare'; Error = 'Debugger already running' },
        @{ Name = 'missing-loader'; Calls = 3; Stage = 'flash-preflight'; Error = 'Official LE501X loader is missing' },
        @{ Name = 'directory-collision'; Calls = 0; Stage = ''; Error = 'collision' }
    )
    $passed = 0
    foreach ($case in $cases) {
        $project = Join-Path $temp ($case.Name + ' project')
        $null = [IO.Directory]::CreateDirectory((Join-Path $project 'build\le501x'))
        $null = [IO.Directory]::CreateDirectory((Join-Path $project '.venv\Scripts'))
        Copy-Item -LiteralPath (Join-Path $bin 'mockprobe.exe') -Destination (Join-Path $project '.venv\Scripts\scons.exe')
        $scriptCopy = Join-Path $project 'build_and_flash.ps1'
        Copy-Item -LiteralPath $main -Destination $scriptCopy
        $env:SUTO_CHECK_ROOT = $project
        $env:SUTO_CHECK_CASE = $case.Name
        $env:SUTO_CHECK_SERIAL = '88882023'
        $env:SUTO_CHECK_SPEED = '1000'
        $env:APPDATA = Join-Path $project 'roaming'
        if ($case.Name -notin @('missing-loader', 'build-only')) {
            $loaderDir = Join-Path $env:APPDATA 'SEGGER\JlinkDevices'
            $null = [IO.Directory]::CreateDirectory((Join-Path $loaderDir 'LinkedSemi'))
            foreach ($name in @('LinkedSemi.xml', 'LinkedSemi\LE501X.jlinkscript', 'LinkedSemi\le501x_flash_algo.elf')) {
                [IO.File]::WriteAllText((Join-Path $loaderDir $name), 'offline mock; not a real loader')
            }
        }
        [byte[]]$original = New-Object byte[] 0x80000
        for ($i = 0; $i -lt $original.Length; $i++) { $original[$i] = [byte]($i % 251) }
        [byte[]]$candidate = $original.Clone()
        for ($i = 0x34000; $i -lt 0x7C000; $i++) { $candidate[$i] = 165 }
        $candidate[0] = $candidate[0] -bxor 1
        for ($i = 0x7C000; $i -lt $candidate.Length; $i++) { $candidate[$i] = 255 }
        if ($case.Name -eq 'candidate-short') { $candidate = $candidate[0..($candidate.Length - 2)] }
        if ($case.Name -eq 'candidate-zero') { [Array]::Clear($candidate, 0, $candidate.Length) }
        if ($case.Name -eq 'candidate-ff') { for ($i = 0; $i -lt $candidate.Length; $i++) { $candidate[$i] = 255 } }
        if ($case.Name -eq 'candidate-stale') { $candidate[0x7C000] = 0 }
        [IO.File]::WriteAllBytes((Join-Path $project 'board.bin'), $original)
        $candidatePath = Join-Path $project 'build\le501x\suto_40c_flash_512k.bin'
        [IO.File]::WriteAllBytes($candidatePath, $candidate)
        $candidateHash = (Get-FileHash -LiteralPath $candidatePath).Hash
        $options = @{ JLinkPath = Join-Path $bin 'mockprobe.exe' }
        if ($case.Name -eq 'success') {
            $options.Serial = '42'
            $options.Speed = 2000
            $env:SUTO_CHECK_SERIAL = $options.Serial
            $env:SUTO_CHECK_SPEED = '2000'
        }
        if ($case.Name -eq 'build-only') {
            $options.BuildOnly = $true
            $options.JLinkPath = Join-Path $temp 'does-not-exist.exe'
        }
        $failure = ''
        $callerCwd = (Get-Location).Path
        $console = Join-Path $project 'console.log'
        try { & $scriptCopy @options 6>$console }
        catch { $failure = $_.Exception.Message }
        Assert-True ((Get-Location).Path -eq $callerCwd) 'Caller cwd changed.'
        $calls = @()
        if (Test-Path -LiteralPath (Join-Path $project 'calls.log')) { $calls = @(Get-Content -LiteralPath (Join-Path $project 'calls.log')) }
        Assert-True ($calls.Count -eq $case.Calls) "$($case.Name): expected $($case.Calls) native calls, got $($calls.Count); $failure"
        $dirs = @(Get-ChildItem -LiteralPath (Join-Path $project 'build/flash-logs') -Directory -Filter 'build_flash_*')
        Assert-True ($dirs.Count -eq 1) 'Expected exactly one claimed/new run directory.'
        $run = $dirs[0].FullName
        if ($case.Name -eq 'directory-collision') {
            Assert-True ($failure -ne '') 'Directory collision did not stop.'
            Assert-True ([IO.File]::ReadAllText((Join-Path $run 'result.json')) -eq 'keep-existing-evidence') 'Existing evidence overwritten.'
            Assert-True ([Convert]::ToBase64String([IO.File]::ReadAllBytes((Join-Path $run 'candidate_flash_512k.bin'))) -eq 'AQID') 'Existing image overwritten.'
        }
        else {
            if ($case.Error) { Assert-True ($failure.Contains($case.Error)) "$($case.Name): wrong failure: $failure" }
            else { Assert-True ($failure -eq '') "$($case.Name): unexpected failure: $failure" }
            $result = Get-Content -Raw -LiteralPath (Join-Path $run 'result.json') | ConvertFrom-Json
            Assert-True ($result.stage -eq $case.Stage) "$($case.Name): wrong terminal stage."
            Assert-True (($result.status -eq 'failed') -eq [bool]$case.Error) 'Wrong result status.'
            if ($case.Name -notin @('success', 'openocd-other-probe', 'startup-fail')) {
                Assert-True (-not $result.startupRequested) 'Startup requested after a failed prerequisite.'
                Assert-True (-not (Test-Path -LiteralPath (Join-Path $run '05-startup.json'))) 'Startup process attempted after failure.'
            }
            foreach ($log in @(Get-ChildItem -LiteralPath $run -File -Filter '0*.json')) {
                $native = Get-Content -Raw -LiteralPath $log.FullName | ConvertFrom-Json
                if ($log.BaseName -match '^0[123]-') {
                    Assert-True ($native.executable -eq (Join-Path $project '.venv\Scripts\scons.exe')) 'Expected the project-local scons executable.'
                }
                Assert-True ($null -ne $native.exitCode -and -not $native.timedOut) 'Native exit code missing.'
                Assert-True (Test-Path -LiteralPath (Join-Path $run ($log.BaseName + '.stdout.log'))) 'Missing stdout log.'
                Assert-True (Test-Path -LiteralPath (Join-Path $run ($log.BaseName + '.stderr.log'))) 'Missing stderr log.'
            }
            if ($case.Name -in @('success', 'openocd-other-probe')) {
                Assert-True ($result.imageVerified -and $result.startupRequested) 'Missing verification/startup status.'
                $flashedHash = (Get-FileHash -LiteralPath (Join-Path $project 'board.bin')).Hash
                Assert-True ($flashedHash -eq $candidateHash) 'Full board contents do not match the fresh image.'
                Assert-True ((Get-FileHash -LiteralPath (Join-Path $run 'post_flash_512k.bin')).Hash -eq $candidateHash) 'Wrong readback contents.'
                Assert-True ((Get-Item -LiteralPath (Join-Path $run 'candidate_flash_512k.bin')).Length -eq 524288) 'Wrong full image size.'
                # A second successful invocation must claim a new directory and leave ALL first-run files unchanged.
                $before = @(Get-ChildItem -LiteralPath $run -File | Get-FileHash)
                & $scriptCopy @options 6>$null
                Assert-True (@(Get-ChildItem -LiteralPath (Join-Path $project 'build/flash-logs') -Directory).Count -eq 2) 'Run directory reused.'
                foreach ($item in $before) { Assert-True ((Get-FileHash -LiteralPath $item.Path).Hash -eq $item.Hash) 'Prior run evidence changed.' }
            }
        }
        Assert-True ((Get-FileHash -LiteralPath $candidatePath).Hash -eq $candidateHash) 'Build candidate modified.'
        $passed++
        Write-Host "PASS $($case.Name)"
    }
    $allPassed = $true
    Write-Host "PASS $passed/$($cases.Count) offline scenarios + 3/3 PowerShell $($PSVersionTable.PSVersion) parses; success includes a second run/no-overwrite check."
}
finally {
    foreach ($name in $savedEnvironment.Keys) { [Environment]::SetEnvironmentVariable($name, $savedEnvironment[$name], 'Process') }
    if ($allPassed) {
        $resolvedTemp = (Resolve-Path -LiteralPath $temp).ProviderPath
        $tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\') + '\'
        if (-not $resolvedTemp.StartsWith($tempRoot, [StringComparison]::OrdinalIgnoreCase) -or
            (Split-Path $resolvedTemp -Leaf) -notlike 'suto-flash-check-*') { throw 'Unexpected fixture cleanup path.' }
        Remove-Item -LiteralPath $resolvedTemp -Recurse -Force
    }
    else { Write-Host "Offline fixtures retained for diagnosis: $temp" }
}
