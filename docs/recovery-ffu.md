# Recovering the Lumia 950 XL From a Soft-Brick (Stock FFU / EDL)

Keep this runbook updated with the exact verified stock FFU filename, size, SHA-256 prefix, and emergency loader filenames as soon as Step 2 of [docs/day1-bringup.md](day1-bringup.md) is complete.

---

## Verified Recovery Files (in `firmware/`, gitignored)

| File | Variant | Size (bytes) | SHA-256 (prefix) | Status |
|---|---|---|---|---|
| Stock FFU (`TBD.ffu`) | `RM-xxxx` | TBD | TBD | Populate in Step 2 |
| Emergency `.ede` loader | `MSM8994` | TBD | TBD | Populate in Step 2 |
| Emergency `.edp` loader | `RM-xxxx` | TBD | TBD | Populate in Step 2 |

---

## Hard Safety Rules for Recovery Flashing

1. **Use a rear motherboard USB 2.0 port** (avoid unpowered hubs or flaky front-panel USB 3.0 ports).
2. **Never auto-kill an active FFU flash.** Always launch the flash cleanly (elevated with owner UAC approval) and let it run to completion (`Rebooting phone` / `FFU flashed successfully`). Killing a flash mid-write can force the phone into Emergency Download Mode (EDL / QDLoader 9008).
3. **Read progress from `C:\ProgramData\WPInternals\WPInternals.log`** when running WPinternals from CLI (avoid capturing stdout/stderr pipes that can hang console progress bars).
4. **Verify battery charge** before flashing if possible (or leave on a reliable USB port / wall charger beforehand).

---

## Soft-Brick Recovery Path (FlashApp / BootManager Still Alive)

Symptoms: phone bootloops, hangs on the red flash screen, or fails to boot after a bad `EFIESP` / partition edit, while USB still enumerates in Flash/Bootloader mode.

1. Put the phone into Flash mode (or connect while on the red flash-wait screen) and confirm `WPinternals.exe -ShowPhoneInfo` reports `Mode: Flash`.
2. Flash the verified stock FFU (elevated, **detached / no auto-kill**):
   ```powershell
   WPinternals.exe -FlashFFU "firmware\<stock-ffu-name>.ffu"
   ```
3. Wait for the progress bar on the phone's red screen to finish and the log to report `FFU flashed successfully`.
4. Note: a full FFU flash restores stock Windows 10 Mobile and re-locks UEFI Secure Boot (clearing custom `EFIESP` / Android partitions). Re-unlocking afterward reuses the verified cached flashing profile.

---

## Emergency Download Recovery Path (QDLoader 9008 / Black Screen)

If the phone enumerates only as **Qualcomm HS-USB QDLoader 9008** (no display, no FlashApp):
1. Restore the bootloader first using `thor2` with the verified MSM8994 `.ede` / `.edp` emergency loaders:
   ```powershell
   thor2 -mode emergency -hexfile "firmware\emergency\<loader>.ede" -edfile "firmware\emergency\<loader>.edp"
   ```
   *(Note: on Lumia emergency recovery, `FFU_PARSING_ERROR` after payload transfer typically indicates the emergency bootloader payload succeeded and the phone is ready to reboot to the red flash screen.)*
2. Once the red Nokia/Microsoft flash screen appears, flash the stock FFU:
   ```powershell
   thor2 -mode uefiflash -ffufile "firmware\<stock-ffu-name>.ffu" -do_full_nvi_update -do_factory_reset
   ```
3. Document the entire recovery sequence and outcome in [docs/log.md](log.md).
