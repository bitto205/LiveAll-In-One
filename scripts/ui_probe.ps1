# Dev helper: sample window state over time to catch windows that minimize or
# vanish on their own.
#   ui_probe.ps1 -Seconds 10
param(
  [int]$Seconds = 10,
  [int]$IntervalMs = 1000,
  [string]$Process = "LiveAIO"
)

Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class Probe {
  public delegate bool EnumProc(IntPtr h, IntPtr p);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr p);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  public static List<IntPtr> All(uint pid) {
    var found = new List<IntPtr>();
    EnumWindows((h, p) => {
      uint owner; GetWindowThreadProcessId(h, out owner);
      if (owner == pid) found.Add(h);
      return true;
    }, IntPtr.Zero);
    return found;
  }
  public static string Title(IntPtr h) {
    var sb = new StringBuilder(256); GetWindowTextW(h, sb, sb.Capacity); return sb.ToString();
  }
}
"@
[Probe]::SetProcessDPIAware() | Out-Null

$proc = @(Get-Process -Name $Process -ErrorAction SilentlyContinue) | Select-Object -First 1
if (-not $proc) { throw "process not running: $Process" }

$end = (Get-Date).AddSeconds($Seconds)
while ((Get-Date) -lt $end) {
  $fg = [Probe]::GetForegroundWindow()
  $line = @()
  foreach ($h in [Probe]::All([uint32]$proc.Id)) {
    $t = [Probe]::Title($h)
    if (-not $t) { continue }
    $flags = ""
    if (-not [Probe]::IsWindowVisible($h)) { $flags += "hidden " }
    if ([Probe]::IsIconic($h)) { $flags += "iconic " }
    if ($h -eq $fg) { $flags += "foreground " }
    $line += ("{0}:{1}:{2}" -f $h, $t, $flags.Trim())
  }
  Write-Host ("{0} | {1}" -f (Get-Date -Format "HH:mm:ss.fff"), ($line -join " || "))
  Start-Sleep -Milliseconds $IntervalMs
}
