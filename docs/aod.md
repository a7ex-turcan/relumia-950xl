# Always-on display (#49)

Goal: an always-on display in LineageOS that uses the panel's own low-power mode, the way Windows 10 Mobile's Glance screen did, not just a dim full-power screen.

Status (21 Dec): Windows' Glance sequence is decoded (below). Nothing has been tried on the phone yet.

## What Android needs (from the Lumia 830)

The 830 got AOD working with configuration only (`../relumia`, commit `8f6e671`):

- A framework overlay: `config_dozeComponent` = `com.android.systemui/com.android.systemui.doze.DozeService`, `config_dozeAlwaysOnDisplayAvailable` true, `config_screenBrightnessDoze`, and `config_powerDecoupleInteractiveModeFromDisplay` and `config_powerDecoupleAutoSuspendModeFromDisplay` true.
- A SystemUI overlay: `doze_display_state_supported` and `doze_suspend_display_state_supported` true.
- `settings put secure doze_always_on 1`.

drm_hwcomposer has no doze mode, so SurfaceFlinger treats DOZE as ON: the panel stays at full power and only the content gets dim. The 830 has an LCD, so that was the end of it. This phone has an AMOLED, where black pixels draw nothing and the panel has its own low-power modes.

## The panel

- Samsung AMOLED, 1440×2560, dual-DSI command mode. It reports ID `fe 87 dc` (*Live*, patch 0021). Windows' driver reads the bytes as vendor `0xfe` = Samsung and panel `0xdc` = "Sergej" (*Windows*).
- "Duke" (`0xdd`) is the other Samsung panel this driver knows. Its sequence differs (below).
- Windows' driver: `oempanel.sys` ("Nokia Panel Driver" 14.29.4.581, service `MmoPanel`, ACPI `\_SB.DISP` `MSHW1004`), from the W10M 10.0.15254 image. It stays in `dumps/w10m/files/`.
- Its registry settings (`SYSTEM\ControlSet001\Services\MmoPanel\Parameters\Settings`) include `LIGHT_GlanceBrightness_Pct = 10`.

## Windows' Glance sequence (*Windows*)

How the sequences were found:

- `tools/windows/re/pexref.py` finds the driver's functions and the strings they use.
- `tools/windows/re/oempanel-seq.py` runs the driver's own sequence builders in Unicorn, after the driver's own `InitDisplayProperties` has filled in Sergej's properties, and prints the DSI records they emit.
- The builders: `ScreenSaverEntryStart` → `0x22fa4`, `ScreenSaverExitStart` → `0x23830`.
- Check: the display-on builder emulated this way gives the UEFI panel XML's init (sleep out, `F0`/`F2`/`BD`/`F0`), with two differences: Windows sends `F2 63 41 C3` where the XML has `F2 63`, and it adds `B4 01`, `B0 03`, `B2 10 10 10`.

### Entry, Sergej

Arguments: the first and last row of the band to light (here `0x300`–`0x4ff`, as an example) and a 16-bit brightness.

| Record | Meaning |
|---|---|
| `00` | DCS NOP |
| `35 00` | tearing effect on |
| `28` | display off |
| `F0 5A 5A` | Samsung: unlock the level-2 registers |
| `F2 63 41 C3`, `BD 11 01 02 16 02 16` | the same two vendor writes as the display-on sequence |
| `F0 A5 A5` | lock them again |
| delay 20 ms | |
| `2A 00 00 00 00`, `2B 00 00 00 00` | a 1×1 window |
| custom `FC` | Qualcomm pseudo-command: leave DSI low-power mode |
| `12` | partial mode on |
| `30 03 00 04 FF` | partial area: rows `0x300`–`0x4ff`; the panel shows only these rows |
| `2A 00 00 05 9F`, `2B 00 00 09 FF` | the full 1440×2560 window |
| custom `F0` | Qualcomm pseudo-command: send one frame |
| PMIC `54` | the display supply's Glance state (below) |
| `51 xx` | brightness: the high byte of the 16-bit level (`FF` at full, `19` at Windows' 10 %) |
| `53 26`, or `53 27` below half brightness | write control display: `0x20` BCTRL + `0x04` BL + `0x02`, and `0x01` when dim |
| `29` | display on |

Bits `0x02` and `0x01` of `53` are reserved in MIPI DCS. On this panel they must be Samsung's low-power (AOD) switch, since nothing else in the sequence changes the mode; `0x01` probably selects its lower-power level. That is a hypothesis for the live probe to test.

Windows does **not** use the 8-colour idle mode (`39`) on Sergej. The builder sends `39` only when a panel property (offset `0x84`) is 1. Sergej's is 3; Duke's sequence has the `39`.

### Exit, Sergej (and Duke)

| Record | Meaning |
|---|---|
| PMIC `2A` | the display supply's normal state |
| `00` | NOP |
| delay 1 ms | |
| `51 00` | brightness 0 |
| `53 04` | BL only: low-power bits and BCTRL off |
| delay 5 ms | |
| `13` | normal mode (partial mode off) |
| `38` | idle mode off |

Windows' normal display-on path then sets the brightness again (`53 20`, `51 xx`).

### Duke, for comparison

Duke's entry has `F0 5A 5A`, `B0 02`, `F2 01 A4`, `F0 A5 A5`, then the same window and frame steps. It sends **`39` (idle mode)** before `12`/`30`, and ends with `53 24` (no low-power bit).

### The display supply (PMIC records)

A PMIC record carries a `PmSetPmicConfig` bit mask for the PMI8994's LAB/IBB, the AMOLED's supplies. The bits come in pairs; setting both bits of a pair is an assert.

| Bits | Meaning | Normal `0x2a` | Glance `0x54` |
|---|---|---|---|
| `0x02` / `0x04` | IBB SWIRE control on / off | on | off |
| `0x10` / `0x08` | IBB short-circuit protection on / off | off | on |
| `0x40` / `0x20` | LAB short-circuit protection on / off | off | on |

During Glance, Windows stops the IBB (ELVSS) from following the panel's SWIRE pulses, which probably keeps the voltage fixed while the panel is in its low-power mode. These are PMIC writes: they need the owner's OK, and the first live probe goes without them.

## Plan

1. ~~Decode Windows' Glance sequence.~~ Done 21 Dec.
2. Live probe in the Linux shell: send the entry and exit sequences by hand (a small module through the panel driver's DSI devices), check the panel with the camera, and measure the battery current against the normal screen at the same brightness.
3. Android AOD base: the 830's configuration plus a doze brightness around Windows' 10 %. Doze can suspend the phone, so test only with the owner present (CLAUDE.md, #36).
4. Hook the panel's low-power mode into Android's DOZE state: a panel driver path, plus drm_hwcomposer or a vendor service to switch it.
