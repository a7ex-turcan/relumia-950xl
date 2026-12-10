# Copy files out of the Windows 10 Mobile MainOS (NTFS) partition of a full-flash backup, read-only.
#
#   pwsh -NoProfile -File tools\windows\extract-mainos.ps1 `
#       -Image backups\cityman-emmc-full.img `
#       -MainOsLba <StartLba> -MainOsSectors <SectorCount> `
#       -Out dumps\w10m\files `
#       Windows\System32\config\SYSTEM Windows\System32\config\SOFTWARE
#
# Uses the DiscUtils assemblies shipped with WPinternals (default: vendor\wpinternals).
# Extracted files are Microsoft/Qualcomm/OEM binaries and registry hives: they stay in dumps\ (gitignored),
# never committed to the repository.
[CmdletBinding(PositionalBinding = $false)]
param(
    [Parameter(Mandatory = $true)][string]$Image,
    [Parameter(Mandatory = $true)][long]$MainOsLba,
    [Parameter(Mandatory = $true)][long]$MainOsSectors,
    [string]$Out = "$PSScriptRoot\..\..\dumps\w10m\files",
    [string]$DiscUtilsDir = "$PSScriptRoot\..\..\vendor\wpinternals",
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Paths
)
$ErrorActionPreference = "Stop"
$dll = Resolve-Path $DiscUtilsDir
foreach ($a in "DiscUtils.Streams", "DiscUtils.Core", "DiscUtils.Ntfs") {
    [Reflection.Assembly]::LoadFrom("$dll\$a.dll") | Out-Null
}
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$fs = [IO.File]::Open((Resolve-Path $Image), [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
try {
    $part = New-Object DiscUtils.Streams.SubStream($fs, ($MainOsLba * 512), ($MainOsSectors * 512))
    $ntfs = New-Object DiscUtils.Ntfs.NtfsFileSystem($part)
    foreach ($p in $Paths) {
        if (-not $ntfs.FileExists($p)) { Write-Host "missing: $p"; continue }
        $dst = Join-Path $Out ([IO.Path]::GetFileName($p))
        $src = $ntfs.OpenFile($p, [IO.FileMode]::Open, [IO.FileAccess]::Read)
        $dstStream = [IO.File]::Create($dst)
        try { $src.CopyTo($dstStream) } finally { $dstStream.Close(); $src.Close() }
        Write-Host "$p -> $dst ($((Get-Item $dst).Length) bytes)"
    }
} finally {
    $fs.Close()
}
