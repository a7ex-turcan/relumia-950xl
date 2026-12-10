# Patched WPinternals 3.0 (Built From Source for Spec-B Unlock)

## Reuse First (On This PC)

A working, patched **WPinternals 3.0 (`3.0-preview4.1`)** desktop binary is **already built on this PC** from our sibling Lumia 830 workspace (`../relumia/vendor/wpinternals-3.0-build/WPinternals.exe`). Copy that folder into `vendor/wpinternals-3.0-build/` (gitignored) instead of redoing the build from scratch — it also ships the `DiscUtils.*.dll` assemblies used by `tools/windows/extract-mainos.ps1`.

> **Note on patch 4 below:** Patch 4 (`AllocateAsyncBuffersOnPhone = true`) fixed an MSM8926-specific hang during flashing-profile brute-force. On the **Lumia 950 XL (MSM8994, native Windows 10 Mobile)**, WPinternals 3.0 uses its Spec-B `LumiaUnlockUEFI` path (and typically does not need a separate donor FFU because the phone already runs W10M). Try the existing patched binary first; if MSM8994 behaves differently on `AllocateAsyncBuffersOnPhone`, you already have the exact source recipe below to toggle patch 4 cleanly.

---

## Why WPinternals 3.0 Instead of 2.9.2

WPinternals **2.9.2** (the newest release with a prebuilt binary) frequently fails or hangs on **Spec-B** bootloaders (`No flashing profile found` / `Error 0x1003: Hash mismatch`). WPinternals **3.0 Preview 4** explicitly fixes Spec-B Lumia unlocking, but ships **no prebuilt desktop `.exe`** on GitHub and includes a prerelease expiry date + interactive NDA/keypress gates that block CLI automation.

---

## Reproducible Build From Source (MIT License)

- Upstream repo: `github.com/ReneLergner/WPinternals`, tag **`3.0-preview4.1`** (`1cc7a5cee4eeaac95c4f16931961a62eb61f4cb7`).
- Clone into gitignored `vendor/`:
  ```powershell
  git clone --depth 1 --branch 3.0-preview4.1 --recurse-submodules `
    https://github.com/ReneLergner/WPinternals.git vendor/wpinternals-src
  ```
- Publish only the desktop project (requires .NET 8 SDK, already installed on this PC; no UWP tooling needed):
  ```powershell
  dotnet publish vendor/wpinternals-src/WPinternals/WPinternals.csproj -c Release `
    -o vendor/wpinternals-3.0-build
  ```

### Applied Source Patches

1. **`WPinternals/Config/Registration.cs`** — extend prerelease `ExpirationDate` from `2025-06-21` to `2099-12-31`.
2. **`WPinternals/Views/StartupWindow.xaml.cs`** — bypass prerelease NDA/registration gate (`if (true)`) so CLI runs non-interactively.
3. **`WPinternals/CommandLine.cs`** — remove interactive `Console.ReadKey()` in `CloseConsole`.
4. **`WPinternals/ViewModels/LumiaV2UnlockBootViewModel.cs` (scanner loop)** — keep `AllocateAsyncBuffersOnPhone = true` instead of toggling it off on even attempts, and log `(GapFill, AssumeImgInGap, AsyncBuf)` per attempt (needed on MSM8926; verify behavior on MSM8994 if flashing-profile scan runs).
5. **`WPinternals/ViewModels/LumiaV2UnlockBootViewModel.cs` (`AsyncFlash` init)** — add brief settle delays (`350 ms` before `StartAsyncFlash()`, `250 ms` before `EndAsyncFlash()`) plus a 5-try retry wrapper to survive transient `NOKXFFE` WinUSB pipe hiccups on AMD xHCI host controllers.
6. **`WPinternals/ViewModels/PhoneNotifierViewModel.cs` & `WPinternals/Models/MassStorage.cs` (dual-Lumia coexistence isolation)** — strictly pin arrival/removal matching to Microsoft **`VID_045E`** (`PID_0A00`, `PID_0A01&MI_04`, `PID_0A02`) and guard Mass Storage matching to `Size > 20 GB`, completely ignoring any co-attached Nokia Lumia 830 (`VID_0421`, 16 GB eMMC).
7. **`WPinternals/HelperClasses/LogFile.cs` & `WPinternals/Config/WPinternalsConfig.cs` (separate log/config)** — write to `C:\ProgramData\WPInternals\WPInternals-950xl.log` and `WPInternals-950xl.config` so there is zero lock or repository collision with the sibling Lumia 830 workspace.
8. **`WPinternals/Models/Lumia/UEFI/Flash/LumiaFlashAppPhoneInfo.cs` & `WPinternals/CommandLine.cs` (`-ShowPhoneInfo`, `-ContinueBoot`, `-UnlockBootloaderNoMSC`)** — log non-identifying Normal-mode fields (`Operator`, `ManufacturerModelName`, `ProductCode`, `SwVersion`, `HwVersion`) plus FlashApp `PlatformID`, `EmmcSizeInSectors`, and `SdCardSizeInSectors`; add `-ContinueBoot` (`NOKA`) and `-UnlockBootloaderNoMSC` (`SkipMassStorage: true`, completing Spec-B `UEFI_BS_NV` + `EFIESP` split unlock cleanly without invoking Microsoft's UEFI `SBMSM` Mass Storage Mode, which fails USB descriptor enumeration on AMD USB 3.10 xHCI ports).
9. **`WPinternals/ViewModels/LumiaUnlockBootloaderViewModel.cs`** — log Mass Storage manual-reset instructions with `LogType.FileAndConsole` so CLI logs stay complete.

---

## Running It Safely

- Isolated config/log live at `C:\ProgramData\WPInternals\WPInternals-950xl.config` and `C:\ProgramData\WPInternals\WPInternals-950xl.log` (never collides with sibling `WPInternals.log`/`WPInternals.config`).
- Always run **elevated** (ask owner for UAC approval) via `Start-Process -Verb RunAs -Wait` without redirecting stdout/stderr (WPinternals allocates its own console and can hang on redirected pipes).
- **Read progress and results from `C:\ProgramData\WPInternals\WPInternals-950xl.log`.**
- **Never auto-kill an active flash/unlock write.**
- Verify unlock afterward with `-ShowPhoneInfo` (`UEFI Secure Boot: Disabled`).
