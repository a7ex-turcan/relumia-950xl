# Always-on display (#49)

Goal: an always-on display in LineageOS that uses the panel's own low-power mode, the way Windows 10 Mobile's Glance screen did, not just a dim full-power screen.

Status (21 Dec): Windows' Glance sequence is decoded, with its display-supply side, and all of it works by hand in the Linux shell (see [Live results](#live-results-21-dec)). The panel has two 8-colour modes and partial mode, and its low-power mode runs with the LAB/IBB supplies off. At Windows' Glance brightness it draws no measurably less than normal mode.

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

- On this AMOLED, a black screen in normal mode costs no more than display off. An always-on display can use normal mode: it pays only for the lit pixels, plus whatever keeps the SoC awake.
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

**At Windows' Glance brightness the low-power mode draws no measurably less than normal mode (within ~3 mA, about 10 mW).** The whole phone draws about 0.4–0.5 A in the shell with the display on. So the panel's mode is not what decides an always-on display's battery life. What decides it is whether the SoC can sleep while the panel keeps showing the picture from its own memory, which command mode makes possible.

## Plan

1. ~~Decode Windows' Glance sequence.~~ Done 21 Dec.
2. ~~Live probe in the Linux shell.~~ Done 21 Dec: both 8-colour modes and partial mode work; the low-power bits cost power without the supply switch.
3. ~~Windows' supply state.~~ Done 21 Dec: the low-power mode runs with LAB/IBB off and then costs the same as normal mode at 10 %.
4. Android AOD base: the 830's configuration plus a doze brightness around Windows' 10 %. Doze can suspend the phone, so test only with the owner present (CLAUDE.md, #36).
5. The panel's low-power mode in Android's DOZE: Windows' Glance look (8 colours, dim, supplies off).
   - **drm_hwcomposer:** its DRM backend reports no doze support (`SupportsDoze()` false), and even with it, doze only means "display active": nothing reaches the kernel (`external/drm_hwcomposer`, checked 21 Dec). It needs to report doze for msm and tell the kernel on DOZE / DOZE_SUSPEND.
   - **The panel driver:** a low-power switch (a sysfs knob or a DRM property) that sends Windows' entry and exit sequences and sets LAB/IBB through SID 3's regmap.
   - Partial mode only if Android's AOD content allows it: the clock moves around against burn-in.
6. **DOZE_SUSPEND: the SoC asleep while the panel keeps showing the picture.** This is the battery win, not step 5. In command mode the panel refreshes from its own memory, and in its low-power mode it powers itself. Today msm's suspend disables the CRTC and the panel driver sends display off and sleep in. The panel must stay on through a system suspend while MDSS powers down, and come back without a re-init.
