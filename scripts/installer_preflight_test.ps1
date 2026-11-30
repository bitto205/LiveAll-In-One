# Isolated lifecycle fixtures: never enumerate or close real applications.
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot/installer_preflight.ps1" -InstallDir 'D:\Fixture\LiveAIO'

function Assert-True($Value, [string]$Message) {
    if (-not $Value) { throw $Message }
}

Assert-True (Test-PathUnderRoot 'D:\Fixture\LiveAIO\LiveAIO.exe' $InstallDir) 'Own app must match'
Assert-True (-not (Test-PathUnderRoot 'D:\Fixture\LiveAIO-old\LiveAIO.exe' $InstallDir)) 'Sibling path must not match'
Assert-True (-not (Test-PathUnderRoot '' $InstallDir)) 'Unknown executable must not match'

$script:stage = 0
$script:events = @()
$script:scenario = 'normal'
function Get-CompanionRoots { return @('D:\Fixture\Companion') }
function Get-LifecycleProcesses {
    if ($script:scenario -eq 'query-error') { throw 'fixture-query-error' }
    if ($script:stage -lt 1) {
        [pscustomobject]@{ Name = 'Companion.exe'; ExecutablePath = 'D:\Fixture\Companion\Companion.exe'; ProcessId = 101 }
    }
    if ($script:stage -lt 2) {
        [pscustomobject]@{ Name = 'proxy_shell.exe'; ExecutablePath = 'D:\Fixture\Companion\resources\app\proxy_shell.exe'; ProcessId = 102 }
        [pscustomobject]@{ Name = 'LiveAIO.exe'; ExecutablePath = 'D:\Fixture\LiveAIO\LiveAIO.exe'; ProcessId = 103 }
    }
    # An unrelated LiveAIO instance must never be closed by path matching.
    [pscustomobject]@{ Name = 'LiveAIO.exe'; ExecutablePath = 'D:\OtherApp\LiveAIO.exe'; ProcessId = 104 }
}
function Get-Process {
    param($Id, $ErrorAction)
    if ($Id -ne 101) { throw 'Attempted to close proxy before companion' }
    $fake = New-Object PSObject
    $fake | Add-Member ScriptMethod CloseMainWindow {
        $script:events += 'close-companion'
        if ($script:scenario -ne 'tray') { $script:stage = 1 }
        return $true
    }
    return $fake
}
function Request-CoreShutdown {
    if ($script:stage -ne 1) { throw 'Core stopped before companion exited' }
    $script:events += 'shutdown-core'
    $script:stage = 2
}
function Start-Sleep {
    param($Milliseconds)
    # Simulate a user who leaves the companion minimized to tray, without
    # spending 30 seconds in a fixture. No shutdown may run while it remains.
    if ($script:scenario -eq 'tray') { throw 'fixture-still-running' }
}

Invoke-InstallerPreflight
Assert-True (($script:events -join ',') -eq 'close-companion,shutdown-core') 'Wrong shutdown order'
$script:events = @()
Invoke-InstallerPreflight
Assert-True ($script:events.Count -eq 0) 'Repeated preflight must be idempotent'

$script:scenario = 'tray'
$script:stage = 0
$script:events = @()
$blocked = $false
try { Invoke-InstallerPreflight } catch { $blocked = $_.Exception.Message -eq 'fixture-still-running' }
Assert-True $blocked 'Still-running companion must block installation'
Assert-True (($script:events -join ',') -eq 'close-companion') 'Proxy/Core stopped while companion was alive'

$script:scenario = 'query-error'
$blocked = $false
try { Invoke-InstallerPreflight } catch { $blocked = $_.Exception.Message -eq 'fixture-query-error' }
Assert-True $blocked 'Process inspection failure must block installation'
Write-Output 'Installer lifecycle fixtures passed.'
