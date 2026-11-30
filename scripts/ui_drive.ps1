# Dev helper: drive the LiveAIO UI through UI Automation instead of raw clicks.
# Coordinates and z-order are irrelevant here, so this works from a background shell.
#   ui_drive.ps1 -Tree                       # dump the automation tree
#   ui_drive.ps1 -Invoke "打开"               # click the first button named 打开
#   ui_drive.ps1 -Invoke "打开" -Index 2      # click the third such button
#   ui_drive.ps1 -Window "设置" -Invoke "教程"
#   ui_drive.ps1 -ClickText "工具"            # click the widget that shows this text
#   ui_drive.ps1 -Steps "invoke:选择礼物","invoke:PK宝箱","invoke:推送"
param(
  [switch]$Tree,
  [string]$Invoke = "",
  [string]$ClickText = "",
  [string]$ClickAt = "",
  [string[]]$Steps = @(),
  [int]$Index = 0,
  [string]$Window = "",
  [long]$Handle = 0,
  [int]$Depth = 6,
  [int]$Delay = 900,
  [string]$Process = "LiveAIO"
)

Add-Type -AssemblyName UIAutomationClient
Add-Type -AssemblyName UIAutomationTypes
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Drive {
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool BringWindowToTop(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, IntPtr extra);

  // A background script has no foreground privilege; the synthetic ALT tap
  // makes Windows hand it over so the click reaches the window under test.
  public static void Focus(IntPtr h) {
    ShowWindow(h, 9);
    keybd_event(0x12, 0, 0, IntPtr.Zero);
    keybd_event(0x12, 0, 2, IntPtr.Zero);
    BringWindowToTop(h);
    SetForegroundWindow(h);
  }

  public static void Click(int x, int y) {
    SetCursorPos(x, y);
    System.Threading.Thread.Sleep(120);
    mouse_event(0x0002, 0, 0, 0, IntPtr.Zero);
    mouse_event(0x0004, 0, 0, 0, IntPtr.Zero);
  }
}
"@
[Drive]::SetProcessDPIAware() | Out-Null

$proc = @(Get-Process -Name $Process -ErrorAction SilentlyContinue) |
  Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $proc) { $proc = @(Get-Process -Name $Process -ErrorAction SilentlyContinue) | Select-Object -First 1 }
if (-not $proc) { throw "process not running: $Process" }
Write-Host "target pid: $($proc.Id)"

$root = [System.Windows.Automation.AutomationElement]::RootElement

function Get-Targets {
  $cond = New-Object System.Windows.Automation.PropertyCondition(
    [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $proc.Id)
  $found = @()
  foreach ($t in $root.FindAll([System.Windows.Automation.TreeScope]::Children, $cond)) {
    if ($Handle -ne 0 -and [long]$t.Current.NativeWindowHandle -ne $Handle) { continue }
    if ($Window -and $t.Current.Name -notlike "*$Window*") { continue }
    $found += $t
  }
  return $found
}

# Steps must see popups that only exist mid-sequence, so they search every
# top-level window of the process instead of the -Handle/-Window filter.
function Get-AllTargets {
  $cond = New-Object System.Windows.Automation.PropertyCondition(
    [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $proc.Id)
  return @($root.FindAll([System.Windows.Automation.TreeScope]::Children, $cond))
}

function Find-Elements($targets, $wanted) {
  # Substring match: combo boxes append a caret glyph to their label, and exact
  # names are hard to type from a console with a legacy code page.
  $out = @()
  foreach ($t in $targets) {
    foreach ($m in $t.FindAll([System.Windows.Automation.TreeScope]::Descendants,
                              [System.Windows.Automation.Condition]::TrueCondition)) {
      if ($m.Current.Name -like "*$wanted*") { $out += $m }
    }
  }
  return $out
}

function Invoke-Element($el, $label) {
  $pattern = $null
  if ($el.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$pattern)) {
    $pattern.Invoke(); Write-Host "invoked '$label'"; return
  }
  if ($el.TryGetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern, [ref]$pattern)) {
    $pattern.Select(); Write-Host "selected '$label'"; return
  }
  if ($el.TryGetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern, [ref]$pattern)) {
    $pattern.Expand(); Write-Host "expanded '$label'"; return
  }
  throw "element '$label' has no invokable pattern"
}

function Click-Element($targets, $el, $label) {
  $top = $targets | Where-Object { $_.Current.NativeWindowHandle -ne 0 } | Select-Object -First 1
  # Restore before reading geometry: a minimized window reports -32000 rects.
  [Drive]::Focus([IntPtr]$top.Current.NativeWindowHandle)
  Start-Sleep -Milliseconds 500
  $r = $el.Current.BoundingRectangle
  if ($r.X -lt -10000) { throw "target still offscreen: $($r.X),$($r.Y)" }
  $x = [int]($r.X + $r.Width / 2)
  $y = [int]($r.Y + $r.Height / 2)
  [Drive]::Click($x, $y)
  Write-Host "clicked '$label' at $x,$y"
}

function Walk($el, $level) {
  if ($level -gt $Depth) { return }
  $pad = " " * ($level * 2)
  $c = $el.Current
  $r = $c.BoundingRectangle
  Write-Host ("{0}[{1}] '{2}' enabled={3} off={4} rect={5},{6} {7}x{8}" -f $pad, $c.ControlType.ProgrammaticName.Replace('ControlType.', ''), $c.Name, $c.IsEnabled, $c.IsOffscreen, [int]$r.X, [int]$r.Y, [int]$r.Width, [int]$r.Height)
  foreach ($k in $el.FindAll([System.Windows.Automation.TreeScope]::Children,
                             [System.Windows.Automation.Condition]::TrueCondition)) {
    Walk $k ($level + 1)
  }
}

if ($Tree) {
  $targets = Get-Targets
  if (-not $targets) { throw "no matching top-level window (window='$Window' handle=$Handle)" }
  foreach ($t in $targets) {
    Write-Host ("=== window '{0}' handle={1} ===" -f $t.Current.Name, $t.Current.NativeWindowHandle)
    Walk $t 0
  }
  return
}

if ($Steps) {
  # powershell -File passes "a","b" as one argument, so split it back here.
  if ($Steps.Count -eq 1) { $Steps = $Steps[0] -split ',' }
  foreach ($step in $Steps) {
    $parts = $step -split ':', 2
    $verb = $parts[0]
    $arg = if ($parts.Count -gt 1) { $parts[1] } else { "" }
    $idx = 0
    if ($arg -match '^(.*)#(\d+)$') { $arg = $Matches[1]; $idx = [int]$Matches[2] }
    switch ($verb) {
      "invoke" {
        # Plain labels share names with the widgets we want (a gift name shows up
        # both as a rule caption and as a picker entry), so keep only clickables.
        $els = @(Find-Elements (Get-AllTargets) $arg | Where-Object {
          $p = $null
          $_.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p) -or
          $_.TryGetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern, [ref]$p)
        })
        if ($els.Count -le $idx) { throw "step '$step': found $($els.Count) invokable matches" }
        Invoke-Element $els[$idx] $arg
      }
      "click" {
        $all = Get-AllTargets
        $els = Find-Elements $all $arg
        if ($els.Count -le $idx) { throw "step '$step': found $($els.Count) matches" }
        $el = $els[$idx]
        # Gift picker cells put the name on a child label; prefer the invokable ancestor.
        $walk = $el
        for ($i = 0; $i -lt 4 -and $walk; $i++) {
          $p = $null
          if ($walk.TryGetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern, [ref]$p)) {
            Invoke-Element $walk $arg
            $el = $null
            break
          }
          $walk = [System.Windows.Automation.TreeWalker]::ControlViewWalker.GetParent($walk)
        }
        if ($el) { Click-Element $all $el $arg }
      }
      "sleep" { Start-Sleep -Milliseconds ([int]$arg) }
      default { throw "unknown step verb: $verb" }
    }
    Start-Sleep -Milliseconds $Delay
  }
  return
}

$targets = Get-Targets
if (-not $targets) { throw "no matching top-level window (window='$Window' handle=$Handle)" }

if ($ClickAt) {
  # Screen-space fallback for widgets that expose neither a name nor a label,
  # e.g. the sidebar toggle once its text is animated away.
  $top = $targets | Where-Object { $_.Current.NativeWindowHandle -ne 0 } | Select-Object -First 1
  $xy = $ClickAt -split ','
  [Drive]::Focus([IntPtr]$top.Current.NativeWindowHandle)
  Start-Sleep -Milliseconds 500
  [Drive]::Click([int]$xy[0], [int]$xy[1])
  Start-Sleep -Milliseconds $Delay
  Write-Host "clicked at $ClickAt"
  return
}

if (-not $Invoke -and -not $ClickText) { throw "nothing to do: pass -Tree, -Invoke, -ClickText, -ClickAt or -Steps" }

$wanted = if ($Invoke) { $Invoke } else { $ClickText }
$els = Find-Elements $targets $wanted
if ($els.Count -le $Index) { throw "element '$wanted' #$Index not found (found $($els.Count))" }
$el = $els[$Index]

if ($ClickText) {
  # Nav buttons and route cards carry no accessible name, so drive them by the
  # label they contain: UI Automation still gives us exact screen geometry.
  Click-Element $targets $el "$wanted #$Index"
  Start-Sleep -Milliseconds $Delay
  return
}

Invoke-Element $el "$wanted #$Index"
