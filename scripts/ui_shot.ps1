# Dev helper for UI regression checks: list LiveAIO windows, click points, grab shots.
#   ui_shot.ps1 -List
#   ui_shot.ps1 -Out shot.png -Click "640,420" -Click "640,470"
#   ui_shot.ps1 -Out shot.png -Window "设置" -Pad 20
param(
  [string]$Out = "shot.png",
  [string[]]$Click = @(),
  [int]$Delay = 900,
  [string]$Window = "",
  [long]$Handle = 0,
  [int]$Pad = 0,
  [switch]$List,
  [string]$Process = "LiveAIO"
)

Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class Native {
  public delegate bool EnumProc(IntPtr h, IntPtr p);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr p);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  public struct RECT { public int Left, Top, Right, Bottom; }

  public static List<IntPtr> Windows(uint pid) {
    var found = new List<IntPtr>();
    EnumWindows((h, p) => {
      uint owner;
      GetWindowThreadProcessId(h, out owner);
      if (owner == pid && IsWindowVisible(h)) found.Add(h);
      return true;
    }, IntPtr.Zero);
    return found;
  }

  public static string Title(IntPtr h) {
    var sb = new StringBuilder(512);
    GetWindowTextW(h, sb, sb.Capacity);
    return sb.ToString();
  }
}
"@

# Without DPI awareness Windows virtualizes coordinates and PrintWindow only
# returns the top-left quarter of the window on a 200% display.
[Native]::SetProcessDPIAware() | Out-Null

# Several LiveAIO processes can coexist (tray host + pages-only debug run);
# pick the one that actually owns visible windows.
$candidates = @(Get-Process -Name $Process -ErrorAction SilentlyContinue)
if (-not $candidates) { throw "process not running: $Process" }
$proc = $candidates | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $proc) { $proc = $candidates | Select-Object -First 1 }
Write-Host "target pid: $($proc.Id)"

function Get-Windows {
  $items = @()
  foreach ($h in [Native]::Windows([uint32]$proc.Id)) {
    $r = New-Object Native+RECT
    [Native]::GetWindowRect($h, [ref]$r) | Out-Null
    $items += [pscustomobject]@{
      Handle = $h
      Title  = [Native]::Title($h)
      X      = $r.Left
      Y      = $r.Top
      W      = $r.Right - $r.Left
      H      = $r.Bottom - $r.Top
    }
  }
  # Keep titled windows even when minimized (rect is off-screen then).
  return $items | Where-Object { $_.Title -and ($_.W -gt 40) }
}

if ($List) {
  Get-Windows | Format-Table -AutoSize | Out-String | Write-Host
  return
}

# Several tool panels share the title "设置", so a handle beats a title match.
function Find-Window {
  if ($Handle -ne 0) { return Get-Windows | Where-Object { [long]$_.Handle -eq $Handle } | Select-Object -First 1 }
  $title = if ($Window) { $Window } else { "LiveAIO" }
  return Get-Windows | Where-Object { $_.Title -like "*$title*" } | Select-Object -First 1
}

# Clicks must land on the window under test, so focus it (not the shell) first.
$focus = Find-Window
if ($focus) {
  [Native]::ShowWindow($focus.Handle, 9) | Out-Null
  [Native]::BringWindowToTop($focus.Handle) | Out-Null
  [Native]::SetForegroundWindow($focus.Handle) | Out-Null
}
Start-Sleep -Milliseconds 400

foreach ($point in $Click) {
  $xy = $point -split ','
  [Native]::SetCursorPos([int]$xy[0], [int]$xy[1]) | Out-Null
  Start-Sleep -Milliseconds 150
  [Native]::mouse_event(0x0002, 0, 0, 0, [IntPtr]::Zero)
  [Native]::mouse_event(0x0004, 0, 0, 0, [IntPtr]::Zero)
  Start-Sleep -Milliseconds $Delay
}

$bounds = [System.Windows.Forms.SystemInformation]::VirtualScreen
if ($Window -or $Handle -ne 0) {
  $target = Find-Window
  if (-not $target) { throw "window not found: $Window$Handle" }
  [Native]::ShowWindow($target.Handle, 9) | Out-Null
  [Native]::BringWindowToTop($target.Handle) | Out-Null
  [Native]::SetForegroundWindow($target.Handle) | Out-Null
  Start-Sleep -Milliseconds 600
  $rr = New-Object Native+RECT
  [Native]::GetWindowRect($target.Handle, [ref]$rr) | Out-Null
  $target.X = $rr.Left
  $target.Y = $rr.Top
  $target.W = $rr.Right - $rr.Left
  $target.H = $rr.Bottom - $rr.Top

  # A background script cannot always take the foreground, so render the window
  # itself instead of the screen area it may not own.
  $bmp = New-Object System.Drawing.Bitmap $target.W, $target.H
  $gfx = [System.Drawing.Graphics]::FromImage($bmp)
  $hdc = $gfx.GetHdc()
  $ok = [Native]::PrintWindow($target.Handle, $hdc, 2)
  $gfx.ReleaseHdc($hdc)
  $gfx.Dispose()
  if ($ok) {
    $bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
    $bmp.Dispose()
    Write-Host "saved $Out ($($target.W)x$($target.H)) via PrintWindow"
    return
  }
  $bmp.Dispose()
  $bounds = New-Object System.Drawing.Rectangle (
    ($target.X - $Pad), ($target.Y - $Pad),
    ($target.W + 2 * $Pad), ($target.H + 2 * $Pad))
}

$bmp = New-Object System.Drawing.Bitmap $bounds.Width, $bounds.Height
$gfx = [System.Drawing.Graphics]::FromImage($bmp)
$gfx.CopyFromScreen($bounds.Location, [System.Drawing.Point]::Empty, $bounds.Size)
$bmp.Save($Out, [System.Drawing.Imaging.ImageFormat]::Png)
$gfx.Dispose()
$bmp.Dispose()
Write-Host "saved $Out ($($bounds.Width)x$($bounds.Height))"
