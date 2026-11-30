# F5 preLaunch → 唯一构建脚本（Soft：无 Qt 不挡调试）
$ErrorActionPreference = "Continue"
& (Join-Path $PSScriptRoot "..\build\build.ps1") -Soft

# A leftover LiveAIO that still holds Local\LiveAIO-launcher but is not
# accepting TCP will make the debugger print "already running" and then fail
# to send ui.show. Stop those processes so this F5 can own the mutex.
$root = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
Get-CimInstance Win32_Process -ErrorAction SilentlyContinue |
  Where-Object {
    $_.Name -match '^(LiveAIO|main)\.exe$' -and
    $_.CommandLine -like "*$root*"
  } |
  ForEach-Object {
    Write-Host "prelaunch: stop leftover $($_.Name) pid $($_.ProcessId)"
    Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue
  }

exit 0
