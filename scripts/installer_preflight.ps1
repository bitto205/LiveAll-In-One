# Installer/uninstaller safety gate. ASCII source for Windows PowerShell 5.1.
param([Parameter(Mandatory = $true)][string]$InstallDir)

$ErrorActionPreference = 'Stop'

function Test-PathUnderRoot([string]$Image, [string]$Root) {
    if (-not $Image -or -not $Root) { return $false }
    $base = [IO.Path]::GetFullPath($Root).TrimEnd('\') + '\'
    return [IO.Path]::GetFullPath($Image).StartsWith($base, [StringComparison]::OrdinalIgnoreCase)
}

function Get-CompanionRoots {
    $roots = @()
    $configPath = Join-Path $InstallDir 'config.json'
    if (Test-Path -LiteralPath $configPath) {
        $config = Get-Content -LiteralPath $configPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($config.companion_install_dir) { $roots += [string]$config.companion_install_dir }
    }
    # Catalog also covers installs with an absent/changed uninstall registry entry.
    $catalogPath = Join-Path $env:USERPROFILE '.liveaio/index_patch_catalog.json'
    if (Test-Path -LiteralPath $catalogPath) {
        $catalog = Get-Content -LiteralPath $catalogPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($catalog.index_path -match '^(.*)[\\/]resources[\\/]app[\\/]') {
            $roots += $Matches[1]
        }
    }
    foreach ($hive in @('HKLM:', 'HKCU:')) {
        foreach ($key in @('Software\Microsoft\Windows\CurrentVersion\Uninstall',
                            'Software\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall')) {
            $uninstallRoot = Join-Path $hive $key
            if (-not (Test-Path -LiteralPath $uninstallRoot)) { continue }
            foreach ($item in Get-ItemProperty -Path "$uninstallRoot\*" -ErrorAction Stop) {
                $companionName = -join ([char[]]@(0x76f4, 0x64ad, 0x4f34, 0x4fa3))
                if ($item.DisplayName -like "*$companionName*" -and $item.InstallLocation) {
                    $roots += [string]$item.InstallLocation
                }
            }
        }
    }
    return @($roots | Where-Object { $_ } | Select-Object -Unique)
}

function Get-LifecycleProcesses {
    # Query failure aborts installation rather than assuming all apps have exited.
    return @(Get-CimInstance Win32_Process -ErrorAction Stop)
}

function Get-CompanionProcesses([string[]]$Roots) {
    $companionName = -join ([char[]]@(0x76f4, 0x64ad, 0x4f34, 0x4fa3))
    foreach ($proc in Get-LifecycleProcesses) {
        $matchesRoot = $false
        foreach ($root in $Roots) {
            if (Test-PathUnderRoot $proc.ExecutablePath $root) { $matchesRoot = $true; break }
        }
        # Missing path on a known process is unsafe; do not silently skip it.
        if ($matchesRoot -or $proc.Name -like "*$companionName*.exe") { $proc }
        elseif (-not $proc.ExecutablePath -and $proc.Name -eq 'proxy_shell.exe') {
            throw "Cannot inspect proxy_shell PID $($proc.ProcessId). Close it before installing."
        }
    }
}

function Request-CoreShutdown([int]$Port = 19877) {
    $client = New-Object Net.Sockets.TcpClient
    try {
        $connecting = $client.ConnectAsync('127.0.0.1', $Port)
        if (-not $connecting.Wait(2000)) { throw 'Core connection timeout' }
        $stream = $client.GetStream()
        $stream.ReadTimeout = 5000
        $stream.WriteTimeout = 5000
        $reader = New-Object IO.StreamReader($stream)
        $ready = $null
        for ($i = 0; $i -lt 16; $i++) {
            $line = $reader.ReadLine()
            if (-not $line) { break }
            $packet = $line | ConvertFrom-Json
            if ($packet.op -eq 'ready') { $ready = $packet; break }
        }
        if (-not $ready) { throw 'Unexpected Core handshake' }
        $bytes = [Text.Encoding]::UTF8.GetBytes("{`"op`":`"shutdown`"}`n")
        $stream.Write($bytes, 0, $bytes.Length)
        $stream.Flush()
        # Ignore capabilities/status packets until the explicit shutdown ack.
        for ($i = 0; $i -lt 16; $i++) {
            $line = $reader.ReadLine()
            if (-not $line) { break }
            $reply = $line | ConvertFrom-Json
            if ($reply.op -eq 'ready' -and $reply.bye -eq $true) { return }
        }
        throw 'Core shutdown was not acknowledged'
    } finally { $client.Dispose() }
}

function Invoke-InstallerPreflight {
    $roots = @(Get-CompanionRoots)
    $companions = @(Get-CompanionProcesses $roots)
    if ($companions.Count -gt 0) {
        Write-Output 'Closing companion normally; keep its proxy alive until it has exited.'
        foreach ($item in $companions) {
            if ($item.Name -eq 'proxy_shell.exe') { continue }
            $proc = Get-Process -Id $item.ProcessId -ErrorAction SilentlyContinue
            if ($proc) { [void]$proc.CloseMainWindow() }
        }
        $deadline = [DateTime]::UtcNow.AddSeconds(30)
        do {
            $remaining = @(Get-CompanionProcesses $roots | Where-Object { $_.Name -ne 'proxy_shell.exe' })
            if ($remaining.Count -eq 0) { break }
            Start-Sleep -Milliseconds 250
        } while ([DateTime]::UtcNow -lt $deadline)
        if ($remaining.Count -gt 0) {
            throw 'Companion is still running (possibly minimized to tray). Exit it completely and retry. No files were replaced.'
        }
    }

    $apps = @(Get-LifecycleProcesses | Where-Object {
        (Test-PathUnderRoot $_.ExecutablePath $InstallDir) -and $_.Name -eq 'LiveAIO.exe'
    })
    $unknownApps = @(Get-LifecycleProcesses | Where-Object {
        -not $_.ExecutablePath -and $_.Name -eq 'LiveAIO.exe'
    })
    if ($unknownApps.Count -gt 0) { throw 'Cannot inspect LiveAIO process path. Exit it and retry.' }
    if ($apps.Count -gt 0) {
        Write-Output 'Requesting Core shutdown and waiting for disconnect/cleanup.'
        Request-CoreShutdown
    }
    $deadline = [DateTime]::UtcNow.AddSeconds(20)
    do {
        $apps = @(Get-LifecycleProcesses | Where-Object {
            (Test-PathUnderRoot $_.ExecutablePath $InstallDir) -and
            $_.Name -in @('LiveAIO.exe', 'proxy_shell.exe')
        })
        $shells = @(Get-CompanionProcesses $roots | Where-Object { $_.Name -eq 'proxy_shell.exe' })
        if ($apps.Count -eq 0 -and $shells.Count -eq 0) { break }
        Start-Sleep -Milliseconds 250
    } while ([DateTime]::UtcNow -lt $deadline)
    if ($apps.Count -gt 0 -or $shells.Count -gt 0) {
        throw 'LiveAIO/proxy is still running. Exit the apps completely and retry. Installation stopped safely.'
    }
    if (@(Get-CompanionProcesses $roots).Count -gt 0) {
        throw 'Companion restarted during cleanup. Exit it completely before retrying.'
    }
    Write-Output 'Lifecycle preflight complete; files may now be replaced.'
}

if ($MyInvocation.InvocationName -ne '.') {
    try { Invoke-InstallerPreflight; exit 0 }
    catch { Write-Output $_.Exception.Message; exit 1 }
}
