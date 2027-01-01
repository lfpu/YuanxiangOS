# Pure environment transformations, shared by setup and removal.
function Get-YuanxiangOSEnvironment {
    param(
        [AllowNull()][string]$CurrentRoot,
        [AllowNull()][string]$CurrentPath,
        [Parameter(Mandatory=$true)][string]$InstallRoot,
        [ValidateSet('Install','Uninstall')][string]$Operation
    )
    $bin = Join-Path $InstallRoot 'bin'
    $paths = @($CurrentPath -split ';' | Where-Object { $_ -and $_ -ne $bin })
    if ($Operation -eq 'Install') {
        return @{ Root = $InstallRoot; Path = ((@($bin) + $paths) -join ';') }
    }
    if ($CurrentRoot -eq $InstallRoot) { $CurrentRoot = $null }
    return @{ Root = $CurrentRoot; Path = ($paths -join ';') }
}
