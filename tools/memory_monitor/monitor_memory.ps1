# Samples the memory, handles, threads and GDI/USER objects of Transmission One SDR (hl2_gui, plus its web-engine helper
# processes) at a fixed interval and appends them to a CSV, so a slow leak shows up as a line that keeps climbing.
#
# Start it, then use the app normally (connected, HUDs open, spots arriving, captions on) for a few hours:
#   powershell -ExecutionPolicy Bypass -File tools\memory_monitor\monitor_memory.ps1
#   powershell -ExecutionPolicy Bypass -File tools\memory_monitor\monitor_memory.ps1 -IntervalSeconds 30 -Hours 8
# Summarise a finished (or running) log:
#   powershell -ExecutionPolicy Bypass -File tools\memory_monitor\monitor_memory.ps1 -Summarise memory_log.csv
#
# Waits for the app if it is not running yet, and stops when it closes (or after -Hours). Reads only; touches nothing in the app.
param(
    [int]$IntervalSeconds = 60,
    [double]$Hours = 0,                       # 0 = until the app closes
    [string]$ProcessName = 'hl2_gui',
    [string]$OutFile = '',
    [string]$Summarise = ''
)

[System.Threading.Thread]::CurrentThread.CurrentCulture = [System.Globalization.CultureInfo]::InvariantCulture   # dots and no thousands separators in the CSV

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class GuiRes {
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr hProcess, uint flags);
}
'@

function Summarise-Log([string]$path) {
    $rows = Import-Csv $path
    if (-not $rows -or $rows.Count -lt 3) { Write-Host 'Not enough samples yet (need at least 3).'; return }
    # Only the main process; the web-engine helpers are summed into the totals columns.
    $t0 = [datetime]$rows[0].Time
    $hours = (([datetime]$rows[-1].Time) - $t0).TotalHours
    Write-Host ("Samples: {0}   Span: {1:N2} h" -f $rows.Count, $hours)
    foreach ($col in 'PrivateMB', 'WorkingSetMB', 'Handles', 'Threads', 'GdiObjects', 'UserObjects', 'TotalPrivateMB') {
        $xs = @(); $ys = @()
        foreach ($r in $rows) { $xs += (([datetime]$r.Time) - $t0).TotalHours; $ys += [double]$r.$col }
        $n = $xs.Count; $mx = ($xs | Measure-Object -Average).Average; $my = ($ys | Measure-Object -Average).Average
        $sxx = 0.0; $sxy = 0.0
        for ($i = 0; $i -lt $n; $i++) { $sxx += ($xs[$i] - $mx) * ($xs[$i] - $mx); $sxy += ($xs[$i] - $mx) * ($ys[$i] - $my) }
        $slope = if ($sxx -gt 0) { $sxy / $sxx } else { 0 }
        # The second half against the first half: a leak keeps rising, a cache levels off.
        $half = [int]($n / 2)
        $first = ($ys[0..($half - 1)] | Measure-Object -Average).Average
        $second = ($ys[$half..($n - 1)] | Measure-Object -Average).Average
        Write-Host ("{0,-15} start {1,10:N1}   end {2,10:N1}   max {3,10:N1}   trend {4,9:N2}/h   2nd half vs 1st {5,8:N1}" -f $col, $ys[0], $ys[-1], ($ys | Measure-Object -Maximum).Maximum, $slope, ($second - $first))
    }
    Write-Host ''
    Write-Host 'Reading it: a steady positive trend that is still there in the second half (private memory, handles, GDI/user objects) is a leak.'
    Write-Host 'A rise that flattens out is a cache filling. Compare like with like: the same windows open, the same activity.'
}

if ($Summarise) { Summarise-Log $Summarise; return }

if (-not $OutFile) { $OutFile = Join-Path (Get-Location) ("memory_log_{0}.csv" -f (Get-Date -Format 'yyyyMMdd_HHmmss')) }
$stop = if ($Hours -gt 0) { (Get-Date).AddHours($Hours) } else { [datetime]::MaxValue }

Write-Host "Waiting for $ProcessName ... (log: $OutFile)"
while (-not (Get-Process -Name $ProcessName -ErrorAction SilentlyContinue)) { Start-Sleep -Seconds 2; if ((Get-Date) -gt $stop) { return } }

'Time,Pid,PrivateMB,WorkingSetMB,Handles,Threads,GdiObjects,UserObjects,TotalPrivateMB,HelperProcesses' | Out-File $OutFile -Encoding ascii
Write-Host "Sampling every $IntervalSeconds s. Ctrl+C to stop."

while ((Get-Date) -lt $stop) {
    $main = Get-Process -Name $ProcessName -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $main) { Write-Host 'The app closed - stopping.'; break }
    $helpers = @(Get-Process -Name 'QtWebEngineProcess' -ErrorAction SilentlyContinue)   # the web maps' Chromium helpers
    $total = $main.PrivateMemorySize64
    foreach ($h in $helpers) { $total += $h.PrivateMemorySize64 }
    $gdi = [GuiRes]::GetGuiResources($main.Handle, 0)
    $usr = [GuiRes]::GetGuiResources($main.Handle, 1)
    $line = '{0},{1},{2:F1},{3:F1},{4},{5},{6},{7},{8:F1},{9}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $main.Id,
        ($main.PrivateMemorySize64 / 1MB), ($main.WorkingSet64 / 1MB), $main.HandleCount, $main.Threads.Count, $gdi, $usr, ($total / 1MB), $helpers.Count
    $line | Out-File $OutFile -Append -Encoding ascii
    Start-Sleep -Seconds $IntervalSeconds
}
Write-Host "Done. Summarise with: -Summarise `"$OutFile`""
