# Copy the Linux diagnostics that tools/linux/initramfs/init writes to the 950 XL's
# microSD card (relumia/ folder, SDLOG=1) to this PC, while the phone runs Windows 10
# Mobile and shows up as a portable device (MTP):
#
#   pwsh -NoProfile -File tools/windows/pull-sd-logs.ps1 [-Dest dumps/sd-logs]
#
# Uses the Windows Shell's view of portable devices: no driver, no admin prompt.
# Only Microsoft-VID (vid_045e) devices are opened: the co-attached Nokia Lumia 830
# (VID_0421) belongs to another project's agents and must never be touched. Device
# paths and the phone's friendly name hold identifiers and are never printed.
# Read-only on the phone: files are copied, never moved or deleted.
param([string]$Dest = (Join-Path $PSScriptRoot '..\..\dumps\sd-logs'))

$shell = New-Object -ComObject Shell.Application
$devs = @($shell.Namespace(17).Items() | Where-Object { $_.Path -match '(?i)vid_045e' })
if (-not $devs) { 'no 950 XL (VID_045E) portable device: is the phone connected, and its Windows running?'; exit 1 }
New-Item -ItemType Directory -Force $Dest | Out-Null
$destPath = (Resolve-Path $Dest).Path
$destFolder = $shell.Namespace($destPath)

$copied = 0
foreach ($dev in $devs) {
    foreach ($storage in @($dev.GetFolder.Items())) {
        if (-not $storage.IsFolder) { continue }
        $rel = @($storage.GetFolder.Items() | Where-Object { $_.IsFolder -and $_.Name -eq 'relumia' })
        if (-not $rel) { "storage '$($storage.Name)': no relumia/ folder"; continue }
        $files = @($rel[0].GetFolder.Items() | Where-Object { -not $_.IsFolder })
        "storage '$($storage.Name)': relumia/ has $($files.Count) file(s)"
        foreach ($f in $files) {
            $destFolder.CopyHere($f, 4 + 16 + 1024)   # no progress UI, yes to all, no error UI
            # CopyHere returns at once; wait until the copy shows up and its size settles.
            $t = Get-Date; $last = -1
            while (((Get-Date) - $t).TotalSeconds -lt 60) {
                Start-Sleep -Milliseconds 500
                $new = Get-ChildItem $destPath -File | Where-Object { $_.Name -like "$($f.Name)*" } | Sort-Object LastWriteTime | Select-Object -Last 1
                if ($new -and $new.Length -gt 0 -and $new.Length -eq $last) { break }
                $last = if ($new) { $new.Length } else { -1 }
            }
            if ($new) { "  copied $($new.Name) ($($new.Length) bytes)"; $copied++ } else { "  FAILED to copy $($f.Name)" }
        }
    }
}
"$copied file(s) in $destPath"
