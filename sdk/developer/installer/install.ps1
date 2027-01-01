param(
    [string]$InstallBase = (Join-Path $env:LOCALAPPDATA 'YuanxiangOS/SDK'),
    [switch]$NoEnvironment,
    [switch]$InstallExtension
)
$ErrorActionPreference = 'Stop'
$source = $PSScriptRoot
$metadata = Get-Content (Join-Path $source 'sdk.json') -Raw | ConvertFrom-Json
if ($metadata.version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+(?:-[A-Za-z0-9.-]+)?$') { throw 'Invalid SDK version' }
$base = [IO.Path]::GetFullPath($InstallBase)
$destination = Join-Path $base $metadata.version
if (Test-Path $destination) { throw "SDK version already installed: $destination" }
$files = Get-Content (Join-Path $source 'distribution-files.json') -Raw | ConvertFrom-Json
New-Item -ItemType Directory -Force $base | Out-Null
$stage = Join-Path $base ('.install-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $stage | Out-Null
try {
    foreach ($entry in $files.PSObject.Properties) {
        $relative = $entry.Name
        if ([IO.Path]::IsPathRooted($relative) -or ($relative -split '[/\\]') -contains '..' -or $relative.Contains(':')) { throw 'Unsafe distribution path' }
        $from = Join-Path $source $relative
        $to = Join-Path $stage $relative
        if ((Get-FileHash $from -Algorithm SHA256).Hash -ne $entry.Value) { throw "Package integrity failure: $relative" }
        New-Item -ItemType Directory -Force (Split-Path $to -Parent) | Out-Null
        Copy-Item -LiteralPath $from -Destination $to
    }
    Copy-Item (Join-Path $source 'distribution-files.json') $stage
    $oldRoot = $env:YUANXIANGOS_SDK_ROOT
    try {
        $env:YUANXIANGOS_SDK_ROOT = $stage
        & (Join-Path $stage 'bin/yuanxiangos.exe') doctor
        if ($LASTEXITCODE -ne 0) { throw 'Installed SDK doctor failed' }
    } finally { $env:YUANXIANGOS_SDK_ROOT = $oldRoot }
    @{ product = 'YuanxiangOS Developer SDK'; version = $metadata.version; installRoot = $destination } | ConvertTo-Json | Set-Content (Join-Path $stage '.yuanxiangos-install.json') -Encoding UTF8
    Move-Item -LiteralPath $stage -Destination $destination
} finally {
    if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}
if (!$NoEnvironment) {
    . (Join-Path $destination 'environment.ps1')
    $next = Get-YuanxiangOSEnvironment -CurrentRoot ([Environment]::GetEnvironmentVariable('YUANXIANGOS_SDK_ROOT','User')) -CurrentPath ([Environment]::GetEnvironmentVariable('Path','User')) -InstallRoot $destination -Operation Install
    [Environment]::SetEnvironmentVariable('YUANXIANGOS_SDK_ROOT', $next.Root, 'User')
    [Environment]::SetEnvironmentVariable('Path', $next.Path, 'User')
}
if ($InstallExtension) {
    $code = Get-Command code.cmd -ErrorAction Stop
    & $code.Source --install-extension (Join-Path $destination 'extensions/yuanxiangos-developer-1.0.0.vsix')
    if ($LASTEXITCODE -ne 0) { Write-Warning 'SDK installed, but VS Code extension installation failed.' }
}
Write-Host "[PASS] YuanxiangOS SDK installed: $destination"
Write-Host 'Restart terminals and VS Code to pick up environment changes.'
