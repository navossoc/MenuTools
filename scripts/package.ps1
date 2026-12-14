# Builds the release files for GitHub in Release\dist:
#
#   menutools-setup-<version>.exe     the installer (Setup\setup.iss)
#   menutools-portable-<version>.zip  the executables and DLLs of the three architectures, in portable mode
#   SHA256SUMS.txt                    the hashes of both
#
# By default it rebuilds Release (x86, x64, ARM64) and compiles the installer first; -SkipBuild packages
# what is already in Release. The version comes from the executables (scripts\version.ps1 puts it there),
# so a release needs the tag X.Y.Z on HEAD and a clean tree; -AllowDev packages any other version.
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\package.ps1 [-SkipBuild] [-AllowDev]

param(
    [switch]$SkipBuild,
    [switch]$AllowDev
)

$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$release = Join-Path $repo "Release"
$dist = Join-Path $release "dist"

$binaries = @(
    "MenuTools_x86.exe", "MenuToolsHook_x86.dll",
    "MenuTools_x64.exe", "MenuToolsHook_x64.dll",
    "MenuTools_ARM64.exe", "MenuToolsHook_ARM64.dll"
)

function Find-Iscc {
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) {
        return $cmd.Source
    }
    $candidates = @(
        "$env:ProgramFiles\Inno Setup 7\ISCC.exe",
        "${env:ProgramFiles(x86)}\Inno Setup 7\ISCC.exe",
        "$env:LOCALAPPDATA\Programs\Inno Setup 7\ISCC.exe"
    )
    foreach ($path in $candidates) {
        if (Test-Path $path) {
            return $path
        }
    }
    throw "ISCC.exe (Inno Setup 7) not found"
}

if (-not $SkipBuild) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $repo "build.ps1") -Target rebuild -Config Release
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed (exit code $LASTEXITCODE)"
    }
}

# Every binary must come from the same build: the same version as MenuTools_x86.exe
$version = $null
foreach ($name in $binaries) {
    $path = Join-Path $release $name
    if (-not (Test-Path $path)) {
        throw "Missing $path"
    }
    $fileVersion = (Get-Item $path).VersionInfo.ProductVersion
    if ($null -eq $version) {
        $version = $fileVersion
    }
    elseif ($fileVersion -ne $version) {
        throw "$name is version $fileVersion, expected $version"
    }
}
if ($version -notmatch '^\d+\.\d+\.\d+$' -and -not $AllowDev) {
    throw "Version $version is not a release (tag X.Y.Z on HEAD and a clean tree); use -AllowDev to package it anyway"
}
# Same rule as setup.iss for a file name
$fileVersion = $version.Replace("*", "-dirty")
Write-Host "Packaging MenuTools $version"

if (-not $SkipBuild) {
    & (Find-Iscc) /Q (Join-Path $repo "Setup\setup.iss")
    if ($LASTEXITCODE -ne 0) {
        throw "ISCC failed (exit code $LASTEXITCODE)"
    }
}
$setup = Join-Path $release "menutools-setup-$fileVersion.exe"
if (-not (Test-Path $setup)) {
    throw "Missing $setup"
}
if ((Get-Item $setup).LastWriteTime -lt (Get-Item (Join-Path $release "MenuTools_x86.exe")).LastWriteTime) {
    throw "$setup is older than the executables; compile the installer again"
}

if (Test-Path $dist) {
    Remove-Item $dist -Recurse -Force
}
New-Item -ItemType Directory -Path $dist | Out-Null
Copy-Item $setup $dist

# Portable zip: a MenuTools folder with portable.txt, so the settings file stays next to the executables
# (MenuCommon\Settings.cpp). Entries are written one by one to get '/' separators on every PowerShell version.
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$zipPath = Join-Path $dist "menutools-portable-$fileVersion.zip"
$entries = [ordered]@{}
foreach ($name in $binaries) {
    $entries["MenuTools/$name"] = Join-Path $release $name
}
$entries["MenuTools/LICENSE.txt"] = Join-Path $repo "Setup\LICENSE.txt"
foreach ($file in Get-ChildItem (Join-Path $repo "Setup\icon") -File) {
    $entries["MenuTools/icon/$($file.Name)"] = $file.FullName
}

$zip = [System.IO.Compression.ZipFile]::Open($zipPath, [System.IO.Compression.ZipArchiveMode]::Create)
try {
    foreach ($entry in $entries.GetEnumerator()) {
        [System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $entry.Value, $entry.Key, [System.IO.Compression.CompressionLevel]::Optimal) | Out-Null
    }
    $flag = $zip.CreateEntry("MenuTools/portable.txt")
    $writer = New-Object System.IO.StreamWriter($flag.Open())
    try {
        $writer.WriteLine("This file makes MenuTools keep its settings (MenuTools.ini) in this folder.")
    }
    finally {
        $writer.Dispose()
    }
}
finally {
    $zip.Dispose()
}

# sha256sum format, checkable with "sha256sum -c SHA256SUMS.txt"
$sums = Get-ChildItem $dist -File | Where-Object { $_.Name -ne "SHA256SUMS.txt" } | Sort-Object Name | ForEach-Object {
    "{0}  {1}" -f (Get-FileHash $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant(), $_.Name
}
[System.IO.File]::WriteAllLines((Join-Path $dist "SHA256SUMS.txt"), [string[]]$sums)

Write-Host "Release files in ${dist}:"
$sums | ForEach-Object { Write-Host "  $_" }
