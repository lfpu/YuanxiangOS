param([Parameter(Mandatory=$true)][string]$Distribution)
$ErrorActionPreference = 'Stop'
$source = (Resolve-Path $Distribution).Path
$metadata = Get-Content (Join-Path $source 'sdk.json') -Raw | ConvertFrom-Json
$work = Join-Path ([IO.Path]::GetTempPath()) ('YuanxiangOS Install Test ' + [Guid]::NewGuid().ToString('N'))
$base = Join-Path $work 'SDK'
$installed = Join-Path $base $metadata.version
$otherVersion = Join-Path $base '0.9.0-test'
$projects = Join-Path $work 'Projects'
New-Item -ItemType Directory -Force $otherVersion,$projects | Out-Null
Set-Content (Join-Path $otherVersion 'preserve.txt') 'older SDK'
Set-Content (Join-Path $projects 'preserve.txt') 'user project'
$oldRoot = $env:YUANXIANGOS_SDK_ROOT
$oldPath = $env:Path
$userRoot = [Environment]::GetEnvironmentVariable('YUANXIANGOS_SDK_ROOT','User')
$userPath = [Environment]::GetEnvironmentVariable('Path','User')
try {
    & (Join-Path $source 'install.ps1') -InstallBase $base -NoEnvironment
    $env:YUANXIANGOS_SDK_ROOT = $installed
    $cli = Join-Path $installed 'bin/yuanxiangos.exe'
    $env:Path = "$env:SystemRoot/System32;$env:SystemRoot"
    & $cli doctor
    if ($LASTEXITCODE -ne 0) { throw 'Installed SDK doctor failed' }
    Push-Location $projects
    try {
        & $cli new InstalledSmoke --type cli --id 13001
        if ($LASTEXITCODE -ne 0) { throw 'Installed SDK new failed' }
        Push-Location InstalledSmoke
        try {
            & $cli build --release
            if ($LASTEXITCODE -ne 0) { throw 'Installed SDK build failed' }
            if (!(Test-Path '.yuanxiangos-build/Release/applications/InstalledSmoke.xap')) { throw 'Application missing' }
        } finally { Pop-Location }
    } finally { Pop-Location }
    $duplicateRejected = $false
    try { & (Join-Path $source 'install.ps1') -InstallBase $base -NoEnvironment } catch { $duplicateRejected = $true }
    if (!$duplicateRejected) { throw 'Duplicate installation accepted' }
    Set-Content (Join-Path $installed 'user-added.txt') 'preserve this file'
    & (Join-Path $installed 'uninstall.ps1') -NoEnvironment
    if (Test-Path $cli) { throw 'SDK executable not removed' }
    foreach ($file in @((Join-Path $installed 'user-added.txt'),(Join-Path $otherVersion 'preserve.txt'),(Join-Path $projects 'preserve.txt'),(Join-Path $projects 'InstalledSmoke/src/main.cpp'))) {
        if (!(Test-Path $file)) { throw "Unexpected deletion: $file" }
    }
    if ([Environment]::GetEnvironmentVariable('YUANXIANGOS_SDK_ROOT','User') -ne $userRoot -or [Environment]::GetEnvironmentVariable('Path','User') -ne $userPath) { throw 'User environment changed during isolated acceptance' }
    Write-Host '[PASS] Installation, relocated native build, duplicate rejection, uninstall, project preservation and version isolation'
    Write-Host "Acceptance directory: $work"
} finally {
    $env:YUANXIANGOS_SDK_ROOT = $oldRoot
    $env:Path = $oldPath
}
