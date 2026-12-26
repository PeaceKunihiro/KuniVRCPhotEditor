[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$workspace = Split-Path $PSScriptRoot -Parent
$release = Join-Path $workspace 'x64\Release'
$run = Join-Path $release ('self-test-data\gui-timing-prep\' + (Get-Date -Format 'yyyyMMdd-HHmmssfff'))
if (Test-Path -LiteralPath $run) { throw 'Preparation directory already exists.' }
New-Item -ItemType Directory -Path $run | Out-Null
$versions = '0.31.0', '0.31.1'
$executables = foreach ($version in $versions) {
    $exe = Join-Path $release "KuniVRCPhotEditor_v$version.exe"
    if (!(Test-Path -LiteralPath $exe)) { throw "Missing executable: $exe" }
    $item = Get-Item -LiteralPath $exe
    [pscustomobject]@{ version = $version; path = $exe; fileVersion = $item.VersionInfo.FileVersion; bytes = $item.Length; sha256 = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash }
}
$cpu = @(); $os = $null; $inventoryWarnings = @()
try { $cpu = @(Get-CimInstance Win32_Processor | Select-Object Name, NumberOfCores, NumberOfLogicalProcessors) } catch { $inventoryWarnings += $_.Exception.Message }
try { $os = Get-CimInstance Win32_OperatingSystem | Select-Object Caption, Version, BuildNumber, TotalVisibleMemorySize } catch { }
$datasets = @(
    [pscustomobject]@{ id = 'synthetic414'; path = (Join-Path $workspace 'x64\Debug\self-test-data\splitter-204421578\photos'); expectedCount = 414; expectedBytes = $null },
    [pscustomobject]@{ id = 'historical823'; path = 'E:\GPT_WORKS\kVRCpeテスト用\2611'; expectedCount = 823; expectedBytes = 5076283627 }
)
$inventory = foreach ($data in $datasets) {
    $files = @()
    if (Test-Path -LiteralPath $data.path) {
        $files = @(Get-ChildItem -LiteralPath $data.path -File | Where-Object { $_.Extension -match '^\.(png|jpg|jpeg|webp)$' } | Sort-Object Name)
    }
    if ($files.Count) { $files | Select-Object Name, Length, LastWriteTimeUtc | Export-Csv -LiteralPath (Join-Path $run ($data.id + '-files.csv')) -Encoding UTF8 }
    $bytes = ($files | Measure-Object -Property Length -Sum).Sum
    [pscustomobject]@{ id = $data.id; path = $data.path; count = $files.Count; bytes = $bytes; expectedCount = $data.expectedCount; expectedBytes = $data.expectedBytes; countMatches = ($files.Count -eq $data.expectedCount); bytesMatch = ($null -eq $data.expectedBytes -or $bytes -eq $data.expectedBytes); contentHashesCollected = $false }
}
[ordered]@{ status = 'PREPARED_NOT_EXECUTED'; preparedUtc = [DateTime]::UtcNow.ToString('o'); machine = $env:COMPUTERNAME; powershell = $PSVersionTable.PSVersion.ToString(); cpu = $cpu; os = $os; logicalProcessorsVisibleToProcess = [Environment]::ProcessorCount; osFallback = [Environment]::OSVersion.VersionString; inventoryWarnings = @($inventoryWarnings); executables = @($executables); datasets = @($inventory); note = 'No application launch, build, cache reset or timing test performed. Input image contents were not hashed.' } |
    ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $run 'manifest.json') -Encoding UTF8
Copy-Item -LiteralPath (Join-Path $workspace 'Documents\GUI_TIMING_CASES.csv') -Destination (Join-Path $run 'cases.csv')
'case_id,version,repeat,order,state,input_start_utc,input_end_utc,visual_first_utc,visual_complete_utc,internal_ms,observed_upper_ms,max_trail_ms,cpu_seconds,ws_sample_peak_mib,private_sample_peak_mib,cache_state,geometry,dpi,evidence,status,notes' |
    Set-Content -LiteralPath (Join-Path $run 'results.csv') -Encoding UTF8
'case_id,version,repeat,utc,event,evidence,notes' | Set-Content -LiteralPath (Join-Path $run 'events.csv') -Encoding UTF8
Write-Output $run
