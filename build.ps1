param(
    [ValidateSet("all", "x86", "x64", "arm64", "clean", "rebuild")]
    [string]$Target = "all",

    [ValidateSet("Debug", "Release")]
    [string]$Config = "Release"
)

$ErrorActionPreference = "Stop"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    Write-Error "vswhere.exe not found. Please install Visual Studio 2022 with the Desktop development with C++ workload."
}

$vsPath = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    Write-Error "Visual Studio 2022 with VC++ tools not found."
}

$vsDevCmd = Join-Path $vsPath "Common7\Tools\VsDevCmd.bat"
if (-not (Test-Path $vsDevCmd)) {
    Write-Error "VsDevCmd.bat not found at $vsDevCmd"
}

# Run nmake from the repository root, whatever the current directory is
Push-Location $PSScriptRoot
try {
    $cmd = "`"$vsDevCmd`" -no_logo -arch=amd64 -host_arch=amd64 && nmake /nologo CONFIG=$Config $Target"
    & cmd.exe /c $cmd
    $exitCode = $LASTEXITCODE
}
finally {
    Pop-Location
}
exit $exitCode
