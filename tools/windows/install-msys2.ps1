<#
.SYNOPSIS
    Installs MSYS2 (if it is not there yet) and brings it up to date.

.DESCRIPTION
    Downloads the official MSYS2 base archive from github.com/msys2/msys2-installer, unpacks it to
    -Msys2Root and runs the first-time setup and a full update. An existing installation is only
    updated. Afterwards, install C-Play's dependencies with:

        tools\windows\ucrt64.ps1 tools/windows/install-deps.sh

    Set MSYS2_ROOT (or pass -Msys2Root to every script) when MSYS2 is not in C:\msys64.

.EXAMPLE
    tools\windows\install-msys2.ps1
.EXAMPLE
    tools\windows\install-msys2.ps1 -Msys2Root D:\msys64
#>
param(
    [string]$Msys2Root = $(if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' })
)
$ErrorActionPreference = 'Stop'

$Msys2Root = [System.IO.Path]::GetFullPath($Msys2Root)
$bash = Join-Path $Msys2Root 'usr\bin\bash.exe'

if (-not (Test-Path $bash)) {
    if ((Test-Path $Msys2Root) -and (Get-ChildItem $Msys2Root -Force | Select-Object -First 1)) {
        throw "$Msys2Root exists but has no MSYS2 in it (usr\bin\bash.exe); pick another -Msys2Root"
    }
    $url = 'https://github.com/msys2/msys2-installer/releases/download/nightly-x86_64/msys2-base-x86_64-latest.sfx.exe'
    $tmp = Join-Path ([System.IO.Path]::GetTempPath()) ("msys2-install-" + [guid]::NewGuid())
    New-Item -ItemType Directory -Path $tmp | Out-Null
    try {
        $sfx = Join-Path $tmp 'msys2-base.sfx.exe'
        Write-Host "Downloading $url"
        Invoke-WebRequest -Uri $url -OutFile $sfx -UseBasicParsing
        # The self-extracting archive always unpacks into <dir>\msys64.
        Write-Host "Unpacking MSYS2"
        & $sfx -y "-o$tmp" | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "Unpacking MSYS2 failed ($LASTEXITCODE)" }
        $parent = Split-Path $Msys2Root -Parent
        if ($parent) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
        if (Test-Path $Msys2Root) { Remove-Item $Msys2Root -Force }   # empty folder, checked above
        Move-Item (Join-Path $tmp 'msys64') $Msys2Root
    } finally {
        Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
    }
    Write-Host "MSYS2 installed in $Msys2Root"
}

$saved = @{ MSYSTEM = $env:MSYSTEM; CHERE_INVOKING = $env:CHERE_INVOKING; MSYS2_PATH_TYPE = $env:MSYS2_PATH_TYPE }
try {
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    $env:MSYS2_PATH_TYPE = 'minimal'
    # The first login shell creates the home folder and the pacman keyring.
    & $bash -lc 'true'
    # A core update (msys2-runtime, pacman) ends pacman early, so update twice: the second round
    # updates everything else. Running shells of this MSYS2 should be closed first.
    foreach ($round in 1, 2) {
        Write-Host "Updating MSYS2 (round $round of 2)"
        & $bash -lc 'pacman -Syuu --noconfirm'
        if ($LASTEXITCODE -ne 0) { throw "pacman -Syuu failed ($LASTEXITCODE)" }
    }
} finally {
    foreach ($name in $saved.Keys) {
        if ($null -eq $saved[$name]) { Remove-Item "env:$name" -ErrorAction SilentlyContinue }
        else { Set-Item "env:$name" $saved[$name] }
    }
}

if ($Msys2Root -ne 'C:\msys64' -and $env:MSYS2_ROOT -ne $Msys2Root) {
    Write-Host "MSYS2 is not in C:\msys64: set MSYS2_ROOT=$Msys2Root for tools\windows\ucrt64.ps1"
}
Write-Host "Done. Next: tools\windows\ucrt64.ps1 tools/windows/install-deps.sh"
