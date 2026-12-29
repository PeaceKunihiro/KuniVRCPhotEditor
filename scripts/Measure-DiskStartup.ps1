[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Fixture,
    [ValidateRange(3, 12)][int]$Repeats = 5,
    [string]$PreparedRun
)

$ErrorActionPreference = 'Stop'
$release = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..\x64\Release'))
$testRoot = Join-Path $release 'self-test-data'
$fixturePath = (Resolve-Path -LiteralPath $Fixture).Path
$fixtureRoot = Split-Path -Parent $fixturePath
if (!$fixtureRoot.StartsWith($testRoot + '\startup-timing-', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Use a fixture under Release/self-test-data/startup-timing-*.'
}
$manifest = Get-Content -LiteralPath $fixturePath -Raw | ConvertFrom-Json
$run = if($PreparedRun) { (Resolve-Path -LiteralPath $PreparedRun).Path }
    else { Join-Path $fixtureRoot ('run-' + (Get-Date -Format 'yyyyMMdd-HHmmssfff')) }
if ((Split-Path -Parent $run) -ne $fixtureRoot -or (Split-Path -Leaf $run) -notlike 'run-*' -or
    (Test-Path -LiteralPath (Join-Path $run 'samples.csv'))) { throw 'Use an unused startup timing run under the fixture.' }
$cache = Join-Path $run 'Data\ThumbnailDiskCache'
$photos = Join-Path $run 'photos'
$checkpoints = Join-Path $run 'checkpoints'
if(!$PreparedRun) { New-Item -ItemType Directory -Path $cache, $photos, $checkpoints | Out-Null }
$inputPhotos = @(Get-ChildItem -LiteralPath $manifest.photos -File |
    Where-Object { $_.Extension -match '^\.(png|jpe?g|webp)$' -and $_.Name -notlike 'AB_*' } |
    Sort-Object Name | Select-Object -First 96)
if ($inputPhotos.Count -ne 96) { throw 'The fixture requires 96 test photos.' }
if(!$PreparedRun) {
    foreach ($item in $inputPhotos) { [IO.File]::Copy($item.FullName, (Join-Path $photos $item.Name)) }
}
$ambient = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($item in (Get-ChildItem -LiteralPath (Join-Path $fixtureRoot 'seed-cache') -File -Filter 'k12-*.dtc')) {
    if(!$PreparedRun) { [IO.File]::Copy($item.FullName, (Join-Path $cache $item.Name)) }
    [void]$ambient.Add($item.Name)
}

$versions = '0.34.2', '0.34.3'
$exe = @{}; $offsets = @{}
Add-Type -Path (Join-Path $PSScriptRoot 'DiskStartupProbe.cs')
foreach ($version in $versions) {
    $name = "KuniVRCPhotEditor_v$version.exe"
    $binary = Join-Path $release $name
    $offsets[$version] = [DiskStartupProbe]::GetOffsets($binary)
    $exe[$version] = Join-Path $run $name
    if(!$PreparedRun) { Copy-Item -LiteralPath $binary -Destination $exe[$version] }
}

$settingsFile = Join-Path $run 'Data\settings.json'
$settings = [ordered]@{
    version=4; updateAttemptUtc=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds();
    lastFolder=$photos; saveFolderHistory=$true; sideView='none'; shellCollapsed=$true
    diskCache=$true; diskCacheMiB=1024; bookmarkCache=$true; bookmarks=@($photos)
    windowWidth=1280; windowHeight=720; thumbnailWidth=128; autoThumbnails=$false
    thumbnailCacheMB=200; performanceMode=0; mdbEnabled=$false; showBackupImages=$false
    folderRefreshEnabled=$false; residentMode=$false; residentOcr=$false; observationAuto=$false
}
function Write-Settings { $settings | ConvertTo-Json | Set-Content -LiteralPath $settingsFile -Encoding utf8 }
Write-Settings

$seeded = @(Get-ChildItem -LiteralPath $cache -File -Filter 'k12-*.dtc' | Where-Object { !$ambient.Contains($_.Name) })
if ($seeded.Count -lt $inputPhotos.Count) {
    $seed = Start-Process -FilePath $exe['0.34.2'] -WorkingDirectory $run -PassThru
    try {
        $deadline = [DateTime]::UtcNow.AddSeconds(90)
        do {
            Start-Sleep -Milliseconds 500
            if ($seed.HasExited) { throw "The thumbnail seed process exited ($($seed.ExitCode))." }
            $seeded = @(Get-ChildItem -LiteralPath $cache -File -Filter 'k12-*.dtc' | Where-Object { !$ambient.Contains($_.Name) })
        } while ($seeded.Count -lt $inputPhotos.Count -and [DateTime]::UtcNow -lt $deadline)
        if ($seeded.Count -ne $inputPhotos.Count) { throw "Only $($seeded.Count) of $($inputPhotos.Count) photo thumbnails were created." }
    } finally {
        if (!$seed.HasExited) {
            [DiskStartupProbe]::CloseWindow('0.34.2', $seed.Id)
            if (!$seed.WaitForExit(15000)) {
                $seed.Kill()
                $seed.WaitForExit(5000) | Out-Null
                if ($seeded.Count -ne $inputPhotos.Count) { throw 'The isolated seed process stopped before all files were cached.' }
            }
        }
    }
}
$settings.bookmarkCache = $false
$settings.bookmarks = @()
Write-Settings

# Prepare the reusable index and warm the OS cache through the same release seen in the comparison.
[void][DiskStartupProbe]::Run($exe['0.34.3'], '0.34.3', $offsets['0.34.3'], $inputPhotos.Count)
$index = Join-Path $cache 'entries.idx'
$clean = Join-Path $checkpoints 'valid.idx'
Copy-Item -LiteralPath $index -Destination $clean
$seedTimestamps = @{}
foreach ($item in $seeded) { $seedTimestamps[$item.Name] = [IO.File]::GetLastWriteTimeUtc((Join-Path $cache $item.Name)) }

function Run-Case([string]$Case, [int]$Repeat, [int]$Order) {
    $version = if ($Case -eq 'previous') { '0.34.2' } else { '0.34.3' }
    foreach ($name in $seedTimestamps.Keys) {
        $entry = Join-Path $cache $name
        if ([IO.File]::GetLastWriteTimeUtc($entry) -ne $seedTimestamps[$name]) {
            [IO.File]::SetLastWriteTimeUtc($entry,$seedTimestamps[$name])
        }
    }
    if (Test-Path -LiteralPath $index) {
        Move-Item -LiteralPath $index -Destination (Join-Path $checkpoints ("before-$Repeat-$Order-" + [Guid]::NewGuid() + '.idx'))
    }
    if ($Case -eq 'indexed') { Copy-Item -LiteralPath $clean -Destination $index }
    if ($Case -eq 'corrupt') { [IO.File]::WriteAllBytes($index, [byte[]](75,80,69,73,1,0,0,0)) }
    Write-Settings
    $result = [DiskStartupProbe]::Run($exe[$version], $version, $offsets[$version], $inputPhotos.Count)
    [pscustomobject][ordered]@{
        Case=$Case; Version=$version; Repeat=$Repeat; Order=$Order; PID=$result.Pid; Visible=$result.Visible
        WindowMs=[math]::Round($result.WindowMs,1); FirstVisibleMs=[math]::Round($result.FirstVisibleMs,1)
        ViewportCompleteMs=[math]::Round($result.ViewportCompleteMs,1); IndexReadyMs=[math]::Round($result.IndexReadyMs,1)
        CpuMs=[math]::Round($result.CpuMs,1); PeakWorkingSetMiB=[math]::Round($result.PeakWorkingSet/1MB,2)
        PeakPrivateSampleMiB=[math]::Round($result.PeakPrivateSample/1MB,2)
        LogicalReads=$result.ReadOperations; LogicalReadMiB=[math]::Round($result.ReadBytes/1MB,3)
        ClosedNormally=$result.ClosedNormally
    }
}

$csv = Join-Path $run 'samples.csv'
$cases = @('previous', 'indexed', 'no-index')
for ($repeat=1; $repeat -le $Repeats; $repeat++) {
    for ($pos=0; $pos -lt $cases.Count; $pos++) {
        $case = $cases[($pos + $repeat - 1) % $cases.Count]
        $sample = Run-Case $case $repeat ($pos+1)
        $sample | Export-Csv -LiteralPath $csv -Append
        $sample | Write-Output
    }
}
$sample = Run-Case 'corrupt' 1 4
$sample | Export-Csv -LiteralPath $csv -Append
if ((Get-Item -LiteralPath $index).Length -le 8) { throw 'The corrupt index was not rebuilt.' }
$diskEntries = Get-ChildItem -LiteralPath $cache -File -Filter 'k12-*.dtc' | Measure-Object -Property Length -Sum
[ordered]@{
    run=$run; machine=$env:COMPUTERNAME; measuredUtc=[DateTime]::UtcNow.ToString('o'); photos=$inputPhotos.Count
    source=$manifest.photos; sourceBytes=($inputPhotos | Measure-Object Length -Sum).Sum
    cacheEntries=$diskEntries.Count; cacheBytes=$diskEntries.Sum; indexBytes=(Get-Item -LiteralPath $clean).Length
    photoCacheEntries=$seeded.Count; ambientCacheEntries=$ambient.Count; cacheLimitMiB=1024
    osFileCache='Warm repeated runs; no system cache flush'; logicalProcessors=[Environment]::ProcessorCount
    repetitions=$Repeats; samples=$csv
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'run.json') -Encoding utf8
Write-Output $csv
