# Invoke only when a timing run is explicitly started. Does not launch or stop apps.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][int]$TargetProcessId,
    [Parameter(Mandatory)][string]$OutputCsv,
    [ValidateRange(50, 2000)][int]$IntervalMs = 100,
    [ValidateRange(1, 3600)][int]$MaxSeconds = 600
)
$ErrorActionPreference = 'Stop'
$workspace = Split-Path $PSScriptRoot -Parent
$release = [IO.Path]::GetFullPath((Join-Path $workspace 'x64\Release'))
$allowed = Join-Path $release 'self-test-data\gui-timing-prep'
$output = [IO.Path]::GetFullPath($OutputCsv)
if (!$output.StartsWith($allowed + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) { throw 'Output must be under Release/self-test-data/gui-timing-prep.' }
if (Test-Path -LiteralPath $output) { throw 'Output already exists; use a new sample file.' }
$target = Get-Process -Id $TargetProcessId
if (!$target.Path.StartsWith($release + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase) -or $target.ProcessName -notlike 'KuniVRCPhotEditor_v*') { throw 'Target is not a Release test application.' }
$started = $target.StartTime.ToUniversalTime()
$logical = [Environment]::ProcessorCount
$writer = [IO.StreamWriter]::new($output, $false, [Text.UTF8Encoding]::new($false))
$clock = [Diagnostics.Stopwatch]::StartNew()
$previousCpu = $null; $previousMs = $null
$culture = [Globalization.CultureInfo]::InvariantCulture
try {
    $writer.WriteLine('utc,elapsed_ms,pid,cpu_total_seconds,cpu_normalized_pct,ws_bytes,private_bytes,handles,threads')
    while ($clock.Elapsed.TotalSeconds -lt $MaxSeconds) {
        try { $target.Refresh(); if ($target.HasExited -or $target.StartTime.ToUniversalTime() -ne $started) { break }; $cpu = $target.TotalProcessorTime.TotalSeconds; $ms = $clock.Elapsed.TotalMilliseconds; $ws = $target.WorkingSet64; $private = $target.PrivateMemorySize64; $handles = $target.HandleCount; $threads = $target.Threads.Count } catch { break }
        $pct = ''
        if ($null -ne $previousCpu -and $ms -gt $previousMs) { $pct = ((($cpu - $previousCpu) * 100000) / (($ms - $previousMs) * $logical)).ToString('F4', $culture) }
        $writer.WriteLine(([DateTime]::UtcNow.ToString('o'), $ms.ToString('F3', $culture), $TargetProcessId, $cpu.ToString('F6', $culture), $pct, $ws, $private, $handles, $threads) -join ',')
        $writer.Flush(); $previousCpu = $cpu; $previousMs = $ms
        Start-Sleep -Milliseconds $IntervalMs
    }
} finally { $writer.Dispose(); $target.Dispose() }
