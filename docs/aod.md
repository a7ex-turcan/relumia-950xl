# Always-on display (#49)

Goal: an always-on display in LineageOS that uses the panel's own low-power mode, the way Windows 10 Mobile's Glance screen did, not just a dim full-power screen.

Status (22 Dec): Windows' Glance sequence is decoded, with its display-supply side. The panel driver has it as a switch, `lpm` (patch 0045), tested in the Linux shell (see [The panel driver's switch](#the-panel-drivers-switch-patch-0045)). In it the panel shows 8 colours at a dim level, with the LAB/IBB supplies off, and **draws about 40 mA (0.15 W) less than normal mode**, whatever the picture.

**Since 21 Dec evening LineageOS uses it** (see [In Android](#in-android-21-dec)). Screen off gives the always-on display: SystemUI's clock in the panel's low-power mode, which draws **~58 mA less than the same doze in normal mode** (A/B in one boot). **Since 22 Dec the panel stays lit through a system suspend in the mode** (patch 0046, [Through a suspend](#through-a-suspend-patch-0046-22-dec)), verified live in both the Linux shell and Android's `DOZE_SUSPEND` (kernel `#33`).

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

Bits `0x02` and `0x01` of `53` are reserved in MIPI DCS. On this panel they are Samsung's low-power mode: 8 colours at a fixed, dim luminance (*Live*, below).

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

`qcpmic8994.sys` (`HandlePmicIbbLabRequest`) turns the three requests into masked writes in PMI8994 SID 3. The IBB is at `0xdc00` and the LAB at `0xde00` (*Live*: types `0x20` and `0x24`). `SPARE_CTL` is secured: `A5` goes to `+0xD0` first.

| Request | Register | Normal | Glance |
|---|---|---|---|
| IBB short-circuit protection | IBB `SPARE_CTL` `0xdc60`, bits 5:0 | `0x00` | `0x01` |
| LAB short-circuit protection | LAB `SPARE_CTL` `0xde60`, bits 3:0 | `0x00` | `0x01` |
| IBB SWIRE control | IBB `ENABLE_CTL` `0xdc46`, bits 7:6 | `01`: SWIRE ready, the panel's SWIRE line switches the IBB | `00`: **the IBB off** |

So in Glance, Windows switches the panel's ELVSS supply off, and the LAB (ELVDD) follows it: the panel powers itself in its low-power mode. The boot state of this unit is Windows' normal state (*Live*). `tools/phone/kmod/labibb` makes these writes (`state=glance`, `state=normal`); the owner OK'd LAB/IBB writes on 21 Dec.

## Live results (21 Dec)

Tried by hand in the Linux shell (`docs/log.md`, 21 Dec 13:35). `tools/phone/kmod/dcs_send` sends DCS commands through the panel driver's own DSI devices and reads registers back:

```sh
insmod /tmp/t/dcs.ko cmds=30,02,00,05,ff/12/53,27 reads=0x0a,0x54   # partial rows 0x200-0x5ff, low-power bits
insmod /tmp/t/dcs.ko cmds=13/38/53,20                                # back to normal
```

Test image: colour bars and gray/R/G/B ramps.

| Mode | What the panel shows | `0A` |
|---|---|---|
| normal | the image | `9C` |
| partial (`12`, `30` + rows) | only the rows asked for; the rest black | `B4` |
| `53 26` | **8 colours** (each channel on/off at 50 %), at a fixed, dim luminance | `B4` (with partial) |
| `53 27` | the same, slightly dimmer | |
| `39` (idle) | **8 colours** at the normal brightness | `F4` (with partial) |

So the "lower-bit mode" exists on this panel twice: DCS idle mode and Samsung's low-power bits. Windows uses the second.

Screen power, as a change in the battery's charge current at a fixed 1200 mA input. The draw is the difference from normal; higher charge current means a lower draw:

| Black frame | Charge current | Draw vs normal |
|---|---|---|
| normal | +717 … +742 mA (5 runs) | – |
| `39` idle | +726 mA | the same |
| display off (`28`) | +737 mA | the same |
| `53 27` | +686 mA | ~40 mA more |
| `53 26` | +660, +688, +689 mA | **~30–60 mA more** |

- On this AMOLED, a black screen in normal mode costs no more than display off. (The low-power mode with Windows' supply switch draws less than both: [below](#the-panel-drivers-switch-patch-0045).)
- In command mode, msm sends a frame only when the content changes. Between minute updates the panel refreshes itself from its own memory.
- The low-power bits cost *more* with the display supply in its normal state.

With Windows' supply state as well (`docs/log.md`, 21 Dec 14:40). The input limit was pinned at 500 mA, so the numbers are lower than above:

- Windows' full entry on the test image: **both supplies report off, and the panel shows the partial band in 8 colours at its dim level.**
- Black frame: normal +30 … +39 mA; Glance `53 27` +29/+36; Glance `53 26` +34; `53 27` without the supply switch −19 mA. The supply switch removes the extra cost; on black there is nothing left to save.
- Clock-like image (6.4 % of the pixels lit, inside the partial band):

| Clock image | Charge current |
|---|---|
| normal, brightness `0x80` | +35 mA |
| normal, Windows' 10 % (`0x19`) | +44, +45, +44 mA |
| Glance `53 27` (low-power + partial + supplies off) | +43, +43 mA |
| Glance `53 26` | +47 mA |

In this run the low-power mode drew no measurably less than normal mode at Windows' Glance brightness. **The evening's runs with the panel driver did not reproduce that** (below): they found ~40 mA less, on black and on the clock image, at 500 mA and at 1200 mA input. The cause of the difference is not known. This run had the phone hot (46 °C after a warm reboot, the firmware's derated charger limits), the separate modules instead of the driver, and each module ran twice (#50).

## The panel driver's switch (patch 0045)

Patch 0045 adds a sysfs switch to the panel driver, on its DSI0 device:

```sh
echo 1 > /sys/bus/mipi-dsi/devices/fd998000.dsi.0/lpm   # low-power mode
echo 0 > /sys/bus/mipi-dsi/devices/fd998000.dsi.0/lpm   # normal mode
```

- **1:** Windows' Sergej entry without the partial area (the whole screen stays lit): `00`, `35 00`, `28`, the vendor writes, 20 ms, LAB/IBB to the Glance state, `51` brightness, `53 26` or `53 27`, `29`.
- **0:** Windows' exit, supplies first, then `53 20`, `51` brightness, `29`.
- **Brightness** writes in the mode send `51` and pick `53 26` from 128 up, `53 27` below, as Windows does.
- **While the panel is off**, a write only records the request, and the next prepare applies it. A suspend in doze turns the panel off and on (msm), and it comes back in the low-power mode. `lpm` shows the request.
- **Refused** on Duke (never tried) and without the PMIC (`ENODEV`). Without the supply switch, the mode costs more than normal mode.
- **The PMIC:** the DT property `microsoft,lab-ibb` is a phandle to PMI8994 SID 3 (`cityman-display.dtsi` labels `pmic@3` as `pmi8994_lsid1`). At probe the driver checks the LAB/IBB types (`0x24`/`0x20`) and Windows' normal state. If either check fails, it offers no mode.
- **Display off in the mode:** unprepare puts the supplies back before sleep in.

The EFIESP DTB does not have the property yet. Until it does, `lpm` answers `ENODEV`.

Live, 21 Dec evening (shell #120, the driver as a module, the property from an overlay; `docs/log.md`):

- The whole screen in 8 colours at the dim level; both supplies report off (`08` = `00`).
- **A frame written in the mode reaches the panel**, both halves.
- Brightness 200 and 128 give `53 26`; 127 and 25 give `53 27`.
- `lpm` 0 restores `0A` = `9C`, `54` = `20` and the boot LAB/IBB state.
- Display off (fb blank) in the mode: the supplies back to the panel's control. Display on: normal. (This was the first version, which dropped the request at display off. The request semantics came after it.)

Charge current at 1200 mA input, brightness 25, 30 s samples, alternated:

| | Normal | Low-power (supplies off) |
|---|---|---|
| Clock image | +768 … +780 mA (5 runs) | +807 … +811 mA (4 runs) |
| Clock image, Windows' partial band added | | +810 mA |
| Black frame | +772, +773 mA | +809 mA |
| Clock image at 500 mA input | +57, +62 mA | +97, +100 mA |

On the clock image, brightness 128 against 25 costs only 9 mA, and the image costs nothing over black. So the saving is not in the lit pixels: it is the panel's own baseline with its supplies running. **The mode takes about 40 mA (0.15 W) off whatever the screen shows.** In the morning probe, display off (`28`) drew the same as a black screen, so the mode also draws less than display off. Partial mode adds nothing.

With the SoC awake (the shell draws 0.4–0.5 A), 40 mA is under a tenth of the total. With the SoC asleep it would be most of what is left. So both pieces matter: the low-power mode, and keeping the panel on while the phone sleeps.

## In Android (21 Dec)

The pieces:

| Piece | Where | What it does |
|---|---|---|
| Patch 0045 | Android kernel #24 (`dd4839d4…`), on XBOOTLDR since 20:57 | The panel driver's `lpm` switch, with Windows' supply switch. A write while the panel is off is kept and applied at the next prepare. |
| `microsoft,lab-ibb` | EFIESP's DTB `5ed4cd93…` (`efiesp-cityman-k120-aod.bin`, written 20:37) | The panel's link to the LAB/IBB block. Android's kernel is kexec'd with the shell's DT, so it has to be in EFIESP. |
| drm_hwcomposer 0003 | `android/patches/external/drm_hwcomposer-upstream/` | With `vendor.hwc.drm.panel_lpm_path` set, the primary display supports doze and doze-suspend, and every power mode change ends with `1` (DOZE, DOZE_SUSPEND) or `0` written to the switch. The DRM side does not change. |
| drm_hwcomposer 0004 | same | `hwc3` lists `DisplayCapability::DOZE`. Without it SurfaceFlinger turns DOZE and DOZE_SUSPEND into ON, and 0003 never sees them. |
| Overlays | `CitymanFrameworksOverlay` (doze component, AOD available, doze brightness 0.1, the 830's decoupling), new `CitymanSystemUIOverlay` (`doze_display_state_supported`, `doze_suspend_display_state_supported`) | SystemUI's DozeService, the AOD. `doze_always_on` is unset, and the framework's default is on. |
| `vendor.prop`, `ueventd.cityman.rc` | device tree | The switch's path; `lpm` is `system graphics 0664` for the composer. |

Live, build `e2c5a051…` (21 Dec, 21:29–21:41; on the PC, so the `cityman-usb-host` wakelock keeps Android out of suspend):

- `input keyevent 26`: DozeService starts, the display goes DOZE, then DOZE_SUSPEND 4 s later. The composer writes `lpm` 1 at once. Supplies: IBB ENABLE_CTL `00`, IBB and LAB SPARE_CTL `01`, as in Windows' Glance. The clock is dim and in reduced colour, and it still moves on with the minutes in DOZE_SUSPEND.
- `KEYCODE_WAKEUP`: `lpm` 0, the supplies back (`40`, `00`, `00`), the lock screen in full colour.
- **A/B in doze, one boot** (`lpm` switched by hand as root between windows, battery current from the plain adb shell over 45 s, + = charging, 500 mA USB input):

  | `lpm` | Round 1 | Round 2 |
  |---|---|---|
  | 0 (normal mode) | −64 mA | −57 mA |
  | 1 (low-power mode) | −5 mA | 0 mA |

  So the mode takes ~58 mA off the doze. With the screen on and awake, the same phone drew ~−300 mA.
- Before patch 0004 (kernel #24 + build `4fc31cb5…`, 20:48): the same doze and AOD picture in full colour at −99 mA, with `lpm` 0 throughout.
- State check, as root: `bash tools/android/root.sh tools/android/root/aod-state.sh` (`lpm`, the display state, the three supply registers; read-only).

Live `DOZE_SUSPEND` + real `s2idle` suspend (22 Dec, Android kernel `#33`, `super` `ebe5c437…`, patch 0046 built in):

- With the phone in `DOZE_SUSPEND` (`lpm=1`, only the `cityman-usb-host` wakelock active), armed a +20 s PMIC RTC wakealarm and released `cityman-usb-host` over ADB.
- `PM: suspend entry (s2idle)` → `susp_ok=1` → `PM: suspend exit` (2 s later).
- **Zero** `"the panel did not stay lit, starting it again"` warnings from `panel-microsoft-cityman`: the panel stayed lit through `s2idle`.
- After resume (still in `DOZE_SUSPEND`): `lpm=1`, LAB/IBB still in Glance state (`dc46: 00`, `dc60: 01`, `de60: 01`), and `cityman-usb-heal` automatically re-enumerated USB/ADB.
- Full post-`s2idle` lifecycle verified: `KEYCODE_WAKEUP` → `lpm=0`, `mState=ON`, LAB/IBB restored to normal (`dc46: 40`, `dc60: 00`, `de60: 00`); `KEYCODE_POWER` → `lpm=1`, `mState=DOZE_SUSPEND`, LAB/IBB back to Glance (`00`, `01`, `01`).

## Through a suspend (patch 0046, 22 Dec)

msm's system suspend disables the CRTC from its `.prepare` callback (`drm_mode_config_helper_suspend`), which unprepares the panel, then turns the DSI hosts and MDSS off; resume (`.complete`) prepares it again. Patch 0046 makes the panel driver hold the panel through that:

- A PM notifier marks a system suspend (`PM_SUSPEND_PREPARE` to `PM_POST_SUSPEND`). An unprepare inside it, with the low-power mode on, sends nothing and leaves the supplies as they are: the panel is left lit, the links go off under it.
- The next prepare reads the panel's power mode (DCS `0A` on DSI1). Sleep out with display on: it sends nothing more (only the mode's exit, if normal mode was asked for meanwhile). Anything else, or a failed read: a warning (`the panel did not stay lit, starting it again`) and the full init.
- The module parameter `hold_test` (0644) holds through any display off in the mode (fb blank, runtime PM), to try it without a suspend.
- The backlight sends nothing while the panel is off (`ctx->on`), so the backlight core's suspend (brightness 0) does not reach the panel: msm's `.prepare` runs before every device's `.suspend`.

Live, shell #137 (the module from `out/aod/panel/hold/`, the panel in the mode, 500 mA USB input):

| Test | Result |
|---|---|
| `hold_test=1`, `fb0/blank` 1 | MDSS `runtime_status` suspended (DSI hosts, links and the MDSS GDSC off). The panel kept the console at 5 s and 60 s. Unblank: no warning, the panel found lit, no re-init. Blanked, the picture is dimmer: fb blank first sets the backlight to 0, and in the mode that picks the dimmer of the two levels. |
| 30 s s2idle (`suspend-test.sh`, RTC wake), fbcon bound | Black during the suspend, the console back after it, no warning. The cause is the console, not the panel: `pm_prepare_console()` switches to the empty suspend VT at suspend entry (the 68 ms gap after the sync, gone with fbcon unbound), fbcon draws it, and that black frame is the last one before the CRTC goes off. |
| 30 s s2idle, fbcon unbound (`vtcon1/bind` 0) | **The panel showed the picture through the whole suspend** and resume found it lit. The held picture looks somewhat dimmer than a driven one (the same in both tests). |

Android has no VT switch on the screen: SurfaceFlinger is the DRM master, so fbcon cannot put its frame on the panel. Verified live in Android `#33` on 22 Dec (see [In Android](#in-android-21-dec)): `s2idle` in `DOZE_SUSPEND` holds the panel lit with zero re-init warnings and preserves the LAB/IBB Glance state across suspend and resume.

**What a suspend saves (shell, measured with the fuel gauge's coulomb counter):** SRAM word `0x570` (qpnp-fg's `CC_CHARGE`) counts ~22 per mA·s (2^28 per ~3.4 Ah, the battery's nominal 3340 mAh), so it gives the mean battery current over any interval, a suspend included. It is read by a test build of the FG module (`sram_cc`, `out/fgcc/`), around the suspend by `suspend-test.sh`'s hook. With USB at 500 mA the battery charges, and less drawn by the phone shows as more charging:

| | Awake, panel in the mode | 30 s s2idle, panel held |
|---|---|---|
| Run 1 (fbcon bound) | +67 to +73 mA | +145 mA |
| Run 2 (fbcon unbound) | +92 to +98 mA | +140 mA |

So s2idle takes only ~45–80 mA off the shell's idle. Most of the idle draw stays in suspend (the bus clocks stay at their maximum, #41; what else stays on is not analysed). In Android a suspend in doze may save a similar amount on top of the mode's ~58 mA (not measured).

## Plan

1. ~~Decode Windows' Glance sequence.~~ Done 21 Dec.
2. ~~Live probe in the Linux shell.~~ Done 21 Dec: both 8-colour modes and partial mode work; the low-power bits cost power without the supply switch.
3. ~~Windows' supply state.~~ Done 21 Dec: the low-power mode runs with LAB/IBB off.
4. ~~Android AOD base: the 830's configuration plus a doze brightness around Windows' 10 %.~~ Done 21 Dec (doze brightness 0.1).
5. ~~The panel's low-power mode in Android's DOZE.~~ Done 21 Dec: drm_hwcomposer 0003 + 0004 drive patch 0045's `lpm`; ~58 mA saved in doze. Partial mode is not used: it saves nothing.
6. ~~DOZE_SUSPEND: the SoC asleep while the panel keeps showing the picture.~~ Done 22 Dec: patch 0046 holds the panel through `s2idle` in both the Linux shell and Android `#33` (`DOZE_SUSPEND`, zero re-init warnings, LAB/IBB `00/01/01` preserved across suspend, wake/doze lifecycle verified). In the shell, s2idle takes ~45–80 mA off idle on top of the mode's ~40–58 mA saving.
