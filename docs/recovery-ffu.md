# Recovering the Lumia 950 XL From a Soft-Brick (Stock FFU / EDL)

Keep this runbook updated with the exact verified stock FFU filename, size, SHA-256 prefix, and emergency loader filenames as soon as Step 2 of [docs/day1-bringup.md](day1-bringup.md) is complete.

---

## Verified Recovery Files (in `firmware/`, gitignored)

| File | Variant | Size (bytes) | SHA-256 (prefix) | Status |
|---|---|---|---|---|
| `firmware/RM1116_1078.0053.10586.13169.15169.034DAE_retail_prod_signed.ffu` | `RM-1116` (`059X523` `VAR EURO A6 CV BLACK`) | `3,130,261,504` | `8429a6db51bd…` | Verified on disk (10 Dec 2026) |
| `firmware/emergency/MPRG8994_fh.ede` | `MSM8994` (`RM-1116`) | `283,688` | `8732f78f1bec…` | Verified on disk (10 Dec 2026) |
| `firmware/emergency/RM1116_fh.edp` | `RM-1116` | `4,979,200` | `b09e371f84a5…` | Verified on disk (10 Dec 2026) |

---

## Hard Safety Rules for Recovery Flashing

1. **Use a rear motherboard USB-C port (`AMD USB 3.10`, USB-C-to-USB-C cable) or rear USB 2.0 port** (avoid unpowered hubs and front-panel USB 3.20 ports, which drop BootManager handoffs; note that FlashApp/`LumiaV3CustomFlash` works reliably on rear USB-C, while Microsoft's 2015 UEFI `SBMSM` Mass Storage Mode fails descriptor requests on AMD USB 3.10).
2. **Use our `VID_045E`-pinned WPinternals 3.0** (`vendor/wpinternals-3.0-build/WPinternals.exe`) so any co-attached Nokia Lumia (`VID_0421`) is never touched.
3. **Never auto-kill an active FFU flash.** Always launch the flash cleanly (elevated with owner UAC approval) and let it run to completion (`Rebooting phone` / `FFU flashed successfully`). Killing a flash mid-write can force the phone into Emergency Download Mode (EDL / QDLoader 9008).
4. **Read progress from `C:\ProgramData\WPInternals\WPInternals-950xl.log`** when running WPinternals from CLI (avoid capturing stdout/stderr pipes that can hang console progress bars).
5. **Verify battery charge** before flashing if possible (or leave on a reliable USB port / wall charger beforehand).

---

## Soft-Brick Recovery Path (FlashApp / BootManager Still Alive)

Symptoms: phone bootloops, hangs on the red flash screen, or fails to boot after a bad `EFIESP` / partition edit, while USB still enumerates in Flash/Bootloader mode (`VID_045E&PID_0A02`).

1. Put the phone into Flash mode (or connect while on the red flash-wait screen) and confirm `vendor\wpinternals-3.0-build\WPinternals.exe -ShowPhoneInfo` reports `Mode: Flash` on `VID_045E&PID_0A02`.
2. Flash the verified stock FFU (elevated, **detached / no auto-kill**):
   ```powershell
   vendor\wpinternals-3.0-build\WPinternals.exe -FlashFFU "firmware\RM1116_1078.0053.10586.13169.15169.034DAE_retail_prod_signed.ffu"
   ```
3. Wait for the progress bar on the phone's red screen to finish and `WPInternals-950xl.log` to report `FFU flashed successfully`.
4. Note: a full FFU flash restores stock Windows 10 Mobile and re-locks UEFI Secure Boot (clearing custom `EFIESP` / Android partitions). Re-unlocking afterward reuses the verified cached flashing profile.

---

## Emergency Download Recovery Path (QDLoader 9008 / Black Screen)

If the phone enumerates only as **Qualcomm HS-USB QDLoader 9008** (no display, no FlashApp):
1. Restore the bootloader first using WPinternals 3.0 EDL recovery (or `thor2` if installed) with the verified MSM8994 `.ede` / `.edp` emergency loaders:
   ```powershell
   thor2 -mode emergency -hexfile "firmware\emergency\MPRG8994_fh.ede" -edfile "firmware\emergency\RM1116_fh.edp"
   ```
   *(Note: on Lumia emergency recovery, `FFU_PARSING_ERROR` after payload transfer typically indicates the emergency bootloader payload succeeded and the phone is ready to reboot to the red flash screen.)*
2. Once the red Nokia/Microsoft flash screen appears, flash the stock FFU:
   ```powershell
   vendor\wpinternals-3.0-build\WPinternals.exe -FlashFFU "firmware\RM1116_1078.0053.10586.13169.15169.034DAE_retail_prod_signed.ffu"
   ```
3. Document the entire recovery sequence and outcome in [docs/log.md](log.md).
