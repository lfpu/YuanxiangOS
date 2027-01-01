$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../installer/environment.ps1')
$old = 'C:\SDK\0.9.0'
$new = 'C:\SDK\1.0.0-dev'
$oldBin = Join-Path $old 'bin'
$newBin = Join-Path $new 'bin'
$original = "C:\Tools;$oldBin;C:\Other"
$result = Get-YuanxiangOSEnvironment -CurrentRoot $old -CurrentPath $original -InstallRoot $new -Operation Install
if ($result.Root -ne $new -or $result.Path -ne "$newBin;$original") { throw 'Install environment mismatch' }
$again = Get-YuanxiangOSEnvironment -CurrentRoot $result.Root -CurrentPath $result.Path -InstallRoot $new -Operation Install
if ($again.Path -ne $result.Path) { throw 'Duplicate PATH entry' }
$removeOld = Get-YuanxiangOSEnvironment -CurrentRoot $new -CurrentPath $result.Path -InstallRoot $old -Operation Uninstall
if ($removeOld.Root -ne $new -or ($removeOld.Path -split ';') -contains $oldBin -or ($removeOld.Path -split ';') -notcontains $newBin) { throw 'Removing inactive SDK changed active SDK' }
$removeNew = Get-YuanxiangOSEnvironment -CurrentRoot $new -CurrentPath $result.Path -InstallRoot $new -Operation Uninstall
if ($removeNew.Root -or $removeNew.Path -ne $original) { throw 'Active SDK removal did not preserve existing PATH' }
$empty = Get-YuanxiangOSEnvironment -CurrentPath '' -InstallRoot $new -Operation Install
if ($empty.Path -ne $newBin) { throw 'Empty PATH handling failed' }
Write-Host '[PASS] Environment transformations 5/5: version selection, duplicate prevention, inactive removal, active removal and empty PATH'
