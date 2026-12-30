param(
    [ValidateSet('Debug', 'Release')][string]$Configuration = 'Debug',
    [switch]$Photos
)

$ErrorActionPreference = 'Stop'
$repository = Split-Path -Parent $PSScriptRoot
$versionHeader = Get-Content -Raw -LiteralPath (Join-Path $repository 'Src/AppVersion.h')
if ($versionHeader -notmatch '(?m)^#define KUNI_VERSION_TEXT L"([0-9.]+)"') {
    throw 'Cannot determine the test executable version.'
}
$binaryDirectory = Join-Path $repository "x64/$Configuration"
$suffix = if ($Configuration -eq 'Release') { '-tests' } else { '' }
$executable = Join-Path $binaryDirectory "KuniVRCPhotEditor_v$($Matches[1])$suffix.exe"
if (!(Test-Path -LiteralPath $executable -PathType Leaf)) {
    throw "Test executable is missing. Run build.cmd $Configuration TestBuild first."
}
$testData = [IO.Path]::GetFullPath((Join-Path $binaryDirectory 'self-test-data'))
$directory = New-Item -ItemType Directory -Force -Path $testData
if ($directory.Attributes -band [IO.FileAttributes]::ReparsePoint) {
    throw 'The test data directory is redirected.'
}
$invocation = Join-Path $testData "verify-$([Guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $invocation | Out-Null

function Invoke-Test([string]$option, [string]$detailLog) {
    $token = [Guid]::NewGuid().ToString('N')
    $stdout = Join-Path $invocation "$token.out"
    $stderr = Join-Path $invocation "$token.err"
    $process = Start-Process -FilePath $executable -ArgumentList $option -Wait -PassThru `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $reported = [IO.File]::ReadAllText($stdout, [Text.Encoding]::UTF8).Trim()
    if (!$reported -or ![IO.Path]::IsPathRooted($reported)) {
        $diagnostic = [IO.File]::ReadAllText($stderr, [Text.Encoding]::UTF8)
        throw "$option did not report a test run (exit $($process.ExitCode)). $diagnostic"
    }
    $run = [IO.Path]::GetFullPath($reported)
    if ((Split-Path -Parent $run) -ine $testData -or (Split-Path -Leaf $run) -notmatch '^r-[0-9]+-[0-9]+$') {
        throw "$option returned an invalid test directory: $run"
    }
    Write-Host "$option  $run"
    if ($detailLog) {
        Get-Content -LiteralPath (Join-Path $run $detailLog) -Encoding UTF8
    }
    $status = @(Get-Content -LiteralPath (Join-Path $run 'test-result.txt') -Encoding UTF8)
    $status | Write-Output
    if ($process.ExitCode -eq 3 -and $status[-1] -eq 'SKIP') { return }
    if ($process.ExitCode -ne 0 -or $status[-1] -ne 'PASS') {
        throw "$option failed (exit $($process.ExitCode))."
    }
}

Invoke-Test '--mylist-test' 'mylist-result.txt'
Invoke-Test '--mylist-ui-test' 'mylist-ui-result.txt'
Invoke-Test '--thumbnail-cache-test' 'thumbnail-cache-result.txt'
Invoke-Test '--cache-exchange-test' 'cache-exchange-result.txt'
Invoke-Test '--cache-exchange-ui-test' 'cache-exchange-ui-result.txt'
Invoke-Test '--self-test' 'result.txt'
Invoke-Test '--ui-test' 'ui-result.txt'
for ($attempt = 0; $attempt -lt 3; $attempt++) {
    Invoke-Test '--shutdown-test'
}
if ($Photos) {
    Invoke-Test '--photos-test' 'photos-result.txt'
}
