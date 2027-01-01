param([switch]$NoEnvironment)
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath($PSScriptRoot)
$marker = Join-Path $root '.yuanxiangos-install.json'
if (!(Test-Path $marker -PathType Leaf)) { throw 'Not an installed YuanxiangOS SDK directory' }
$metadata = Get-Content $marker -Raw | ConvertFrom-Json
if ($metadata.product -ne 'YuanxiangOS Developer SDK' -or $metadata.installRoot -ne $root) { throw 'Invalid SDK installation marker' }
if ((Get-Item -LiteralPath $root).Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Refusing linked installation directory' }
. (Join-Path $root 'environment.ps1')
$manifest = Get-Content (Join-Path $root 'distribution-files.json') -Raw | ConvertFrom-Json
foreach ($entry in $manifest.PSObject.Properties) {
    $relative = $entry.Name
    if ([IO.Path]::IsPathRooted($relative) -or ($relative -split '[/\\]') -contains '..' -or $relative.Contains(':')) { throw 'Unsafe installation path' }
    $file = Join-Path $root $relative
    if (Test-Path $file -PathType Leaf) {
        if ((Get-FileHash $file -Algorithm SHA256).Hash -ne $entry.Value) { Write-Warning "Preserving modified file: $file"; continue }
        Remove-Item -LiteralPath $file -Force
    }
}
Remove-Item -LiteralPath (Join-Path $root 'distribution-files.json'), $marker -Force
Get-ChildItem -LiteralPath $root -Directory -Recurse | Sort-Object { $_.FullName.Length } -Descending | ForEach-Object { if (!(Get-ChildItem -LiteralPath $_.FullName -Force)) { Remove-Item -LiteralPath $_.FullName -Force } }
if (!$NoEnvironment) {
    $selected = [Environment]::GetEnvironmentVariable('YUANXIANGOS_SDK_ROOT','User')
    $next = Get-YuanxiangOSEnvironment -CurrentRoot $selected -CurrentPath ([Environment]::GetEnvironmentVariable('Path','User')) -InstallRoot $root -Operation Uninstall
    if ($selected -eq $root) { [Environment]::SetEnvironmentVariable('YUANXIANGOS_SDK_ROOT', $null, 'User') }
    [Environment]::SetEnvironmentVariable('Path', $next.Path, 'User')
}
if (!(Get-ChildItem -LiteralPath $root -Force)) { Set-Location (Split-Path $root -Parent); Remove-Item -LiteralPath $root -Force }
Write-Host '[PASS] SDK uninstall completed. Other SDK versions, projects and VS Code extensions preserved.'
