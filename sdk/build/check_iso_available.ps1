param(
    [Parameter(Mandatory=$true)][string]$IsoPath
)

$ErrorActionPreference = 'Stop'
$path = [System.IO.Path]::GetFullPath($IsoPath)
if (-not (Test-Path -LiteralPath $path)) {
    exit 0
}

try {
    $stream = [System.IO.File]::Open($path, [System.IO.FileMode]::Open, [System.IO.FileAccess]::ReadWrite, [System.IO.FileShare]::None)
    $stream.Dispose()
    Write-Host '[PASS] ISO destination is available.'
    exit 0
} catch {
    Write-Host '[ERROR] The destination ISO is locked or not writable.'
    Write-Host $path
    Write-Host '[INFO] Close the virtual machine using this ISO or release the file lock before rebuilding.'
    $vbox = Join-Path $env:ProgramFiles 'Oracle/VirtualBox/VBoxManage.exe'
    if (Test-Path -LiteralPath $vbox) {
        Write-Host '[INFO] Running VirtualBox machines:'
        & $vbox list runningvms
    }
    Write-Host '[INFO] Existing ISO preserved. No virtual machines have been stopped.'
    exit 1
}
