<#
.SYNOPSIS
    Runs a command (usually one of the tools/windows/*.sh scripts) in an MSYS2 UCRT64 shell,
    in the current folder. Without a command it opens an interactive UCRT64 shell here.

.DESCRIPTION
    MSYS2 is taken from MSYS2_ROOT, or C:\msys64. The shell gets the minimal MSYS2 PATH
    (MSYS2_PATH_TYPE=minimal), so CMake, compilers and Qt from Windows (Visual Studio, Craft) are
    not picked up by accident. Run it from the C-Play folder:

        tools\windows\ucrt64.ps1 tools/windows/install-deps.sh
        tools\windows\ucrt64.ps1 tools/windows/build-mpv.sh
        tools\windows\ucrt64.ps1 tools/windows/setup-vcpkg.sh
        tools\windows\ucrt64.ps1 tools/windows/build.sh
        tools\windows\ucrt64.ps1 tools/windows/run.sh
        tools\windows\ucrt64.ps1                      (interactive shell)
#>
$ErrorActionPreference = 'Stop'

$root = if ($env:MSYS2_ROOT) { $env:MSYS2_ROOT } else { 'C:\msys64' }
$bash = Join-Path $root 'usr\bin\bash.exe'
if (-not (Test-Path $bash)) {
    throw "MSYS2 not found in $root. Install it with tools\windows\install-msys2.ps1, or set MSYS2_ROOT."
}

$command = @($args)
if ($command.Count -gt 0 -and $command[0] -match '\.sh$') {
    $command[0] = $command[0] -replace '\\', '/'
}

$saved = @{ MSYSTEM = $env:MSYSTEM; CHERE_INVOKING = $env:CHERE_INVOKING; MSYS2_PATH_TYPE = $env:MSYS2_PATH_TYPE }
try {
    $env:MSYSTEM = 'UCRT64'
    $env:CHERE_INVOKING = '1'
    $env:MSYS2_PATH_TYPE = 'minimal'
    if ($command.Count -eq 0) {
        & $bash -l
    } else {
        # bash -c '<script>' <$0> <$1>...: the command and its arguments are passed through unchanged.
        & $bash -lc '"$@"' ucrt64 @command
    }
    $code = $LASTEXITCODE
} finally {
    foreach ($name in $saved.Keys) {
        if ($null -eq $saved[$name]) { Remove-Item "env:$name" -ErrorAction SilentlyContinue }
        else { Set-Item "env:$name" $saved[$name] }
    }
}
exit $code
