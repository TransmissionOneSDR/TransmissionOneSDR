# Measures what a running Transmission One uses: processor (whole app and busiest threads), graphics card and memory.
# It only reads; it never touches the app or the radio. Each run adds a block to "T1 measurement.txt" on the Desktop.
param(
    [string]$ProcessName = 'hl2_gui',
    [int]$Seconds = 60,
    [string]$Label = '',
    [string]$OutFile = (Join-Path ([Environment]::GetFolderPath('Desktop')) 'T1 measurement.txt')
)

$app = Get-Process -Name $ProcessName -ErrorAction SilentlyContinue | Sort-Object CPU -Descending | Select-Object -First 1
if (-not $app) { Write-Host "Transmission One is not running. Start it, connect to the radio, then run this again."; exit 1 }
if (-not $Label) { $Label = Read-Host "What is the app doing now? (for example: RX1 only, or RX1 and RX2)" }

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class ThreadNames {
    [DllImport("kernel32.dll")] static extern IntPtr OpenThread(uint access, bool inherit, uint id);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll")] static extern int GetThreadDescription(IntPtr h, out IntPtr text);
    [DllImport("kernel32.dll")] static extern IntPtr LocalFree(IntPtr p);
    public static string Get(int id) {
        IntPtr h = OpenThread(0x0800, false, (uint)id);   // query limited information
        if (h == IntPtr.Zero) return "";
        IntPtr p; string s = "";
        if (GetThreadDescription(h, out p) >= 0) { s = Marshal.PtrToStringUni(p); LocalFree(p); }
        CloseHandle(h);
        return s;
    }
}
'@

function Get-ThreadTimes {
    $times = @{}
    $app.Refresh()
    foreach ($t in $app.Threads) { try { $times[$t.Id] = $t.TotalProcessorTime.TotalSeconds } catch {} }
    $times
}

Write-Host "Measuring for $Seconds seconds. Leave the app alone while it runs..."
$cores = [Environment]::ProcessorCount
$before = Get-ThreadTimes
$app.Refresh(); $cpu0 = $app.TotalProcessorTime.TotalSeconds
$clock = [Diagnostics.Stopwatch]::StartNew()
$gpu = @(); $memory = @()
while ($clock.Elapsed.TotalSeconds -lt $Seconds) {
    Start-Sleep -Seconds 2
    $app.Refresh()
    if ($app.HasExited) { Write-Host "The app closed during the measurement."; exit 1 }
    $memory += $app.WorkingSet64 / 1MB
    # Graphics counters are per engine; this adds the app's own 3D engines. (Counter names are English-Windows names.)
    try {
        $samples = (Get-Counter "\GPU Engine(pid_$($app.Id)_*engtype_3D)\Utilization Percentage" -ErrorAction Stop).CounterSamples
        $gpu += ($samples | Measure-Object CookedValue -Sum).Sum
    } catch {}
}
$app.Refresh(); $cpu = $app.TotalProcessorTime.TotalSeconds - $cpu0
$after = Get-ThreadTimes
$wall = $clock.Elapsed.TotalSeconds

$threads = foreach ($id in $after.Keys) {
    $used = $after[$id] - $(if ($before.ContainsKey($id)) { $before[$id] } else { 0 })
    [pscustomobject]@{ Id = $id; Percent = 100 * $used / $wall; Name = [ThreadNames]::Get($id) }
}
$m = $memory | Measure-Object -Average -Maximum
$report = @(
    "==== $(Get-Date -Format 'yyyy-MM-dd HH:mm')  $Label"
    "program: $($app.Path)"
    "processor: {0:N1} % of one core  ({1:N1} % of the whole PC, {2} logical processors)" -f (100 * $cpu / $wall), (100 * $cpu / $wall / $cores), $cores
    "memory: {0:N0} MB average, {1:N0} MB highest" -f $m.Average, $m.Maximum
    $(if ($gpu.Count) { "graphics (3D): {0:N1} % average" -f ($gpu | Measure-Object -Average).Average } else { "graphics (3D): not available" })
    "busiest threads (% of one core):"
    $threads | Sort-Object Percent -Descending | Select-Object -First 10 | ForEach-Object { "  {0,6:N1}  id {1}  {2}" -f $_.Percent, $_.Id, $_.Name }
    ""
)
$report | Add-Content -Path $OutFile -Encoding UTF8
$report | ForEach-Object { Write-Host $_ }
Write-Host "Added to $OutFile"
