# cityman Hardware Map — ACPI (DSDT) vs mainline 6.12 device tree

**Purpose:** a bring-up cross-reference for the Lumia 950 XL (`cityman`, MSM8994): what the board's own firmware ACPI says each peripheral is and how it's wired, set against what mainline Linux 6.12 already describes — so we know what's already supported and what still needs work.

**Sources (both board-generic for `cityman`; no unit-unique data):**
- Stock FFU ACPI, extracted offline from `firmware/RM1116_1078.0053.10586…FFU` → `dumps/ffu-extract/PLAT.bin` (gitignored). Tables carved to `dumps/ffu-extract/acpi/DSDT.aml` (184851 B, OEM `QCOMM/MSM8994`, checksum-valid) + `SSDT.aml`. Disassembled with `iasl -d` (ACPICA 20250404, run in the Docker builder: `docker run --rm -v <acpi dir>:/acpi relumia-950xl-builder iasl -d /acpi/DSDT.aml`) → `DSDT.dsl` (50083 lines). The `.aml`/`.dsl` are OEM firmware artifacts and stay in gitignored `dumps/`.
- Mainline `linux-6.12.121` (`vendor/linux-src/…tar.xz`): `arch/arm64/boot/dts/qcom/msm8994-msft-lumia-octagon{,-cityman}.dtsi/.dts` (BSD-3, by K. Dybcio & G. Monce). The `cityman.dts` is a thin wrapper; `octagon.dtsi` holds the nodes.

GPIO controllers in the ACPI map: **`GIO0` = SoC TLMM** (`&tlmm` pin numbers), **`PM01`/`PM02` = PMIC (PM8994/PMI8994) GPIO/MPP** (encoded pin+block). The encoding fits `pin = (SPMI peripheral address >> 8) * 8 + interrupt bit` for every pin we could check: `0x690` → `0xd200` = PM8994 GPIO19 (BT_EN, the octagon DT's `enable-gpios`), `0x658` → `0xcb00` = GPIO12 (the TAS2552's enable), `0x40`/`0x41` → PON `0x0800` bits 0/1 (KPDPWR/RESIN). The PEP's `PMICGPIO` packages instead number GPIOs from 0 (`0x12` = GPIO19). ACPI I2C controller `I2Cn` ↔ mainline `&blsp*_i2c*`.

## Peripheral support matrix

| Function | ACPI device (HID) | Wiring (ACPI) | Mainline 6.12 node | State |
|---|---|---|---|---|
| **Touchscreen** | `TSC1` (MSHW1003) | I2C1 @ **0x4B**, IRQ TLMM **77**, reset TLMM **38** | `rmi4-i2c-dev@4b` `syna,rmi4-i2c`, irq 77, 1440×2560 | ✅ present, **matches ACPI exactly** |
| **Display panel (DSI/MDSS)** | `DISP` (MSHW1004), `MON0` | TE TLMM **10**, reset TLMM **78** | *(none)* | ❌ **GAP — top priority** (no display = blind boot) |
| **Audio amp** | `AUDD` | I2C2 @ 0x40, GPIO GIO0 0x44/0x48, PM01 0x658 | `tas2553@40` `ti,tas2552` | ✅ present |
| **Magnetometer** | *(sensor)* | — | `ak09912@c` `asahi-kasei,ak09912` | ✅ present, **reads** (Live 16 Dec, `ak8975`) |
| **Accel/gyro** | *(sensor)* | — | `mpu6050@68` `invensense,mpu6500` | ⚠️ **wrong part:** WHO_AM_I 0xab at bank-0 reg 0x00, an InvenSense ICM-20x4x; ours: `invensense,icm20x4x` (`cityman-sensors.dtsi`, patch 0200), **reads** (Live 16 Dec) |
| **Barometer** | *(sensor)* | — | `zpa2326@5c` `murata,zpa2326` | ✅ present, **reads** (Live 16 Dec); its DT interrupt (TLMM 74) never fires, so ours polls |
| **Prox/ALS** | *(sensor)* | — | `qpdst900@39` `avago,apds9930` | ✅ present, probes and reads (`tsl2772`, Live 16 Dec; ALS not yet checked under light) |
| **Cap buttons** | `BTNS` (ACPI0011) | PMIC PM01 pins (0x40/0x41 vol) | `sideinteraction@2c` `adi,ad7147_captouch` + `gpio-keys` | ✅ present |
| **NFC** | `NFC1` "PN547" (SSDT) | I2C6 0x28, IRQ TLMM 29, VEN TLMM 30; clock BB_CLK2 pin-controlled via PM8994 GPIO10 (CLK_REQ) | `pn547@28` `nxp,pn544-i2c` (wrong: HCI driver) | ✅ **works** with ours: `nxp,nxp-nci-i2c` + `RPM_SMD_BB_CLK2_PIN` (`cityman-nfc.dtsi`, patch 0201); NCI init OK (Live 16 Dec) |
| **FM radio** | `FMSL` (QCOM24B1) | IC11 @ **0x11**, IRQ GIO0 9 | `si4705@11` `silabs,si470x` | ✅ present, **matches ACPI** |
| **USB-C PD PHY** | *(uc120)* | SPI (blsp2_spi4) | `uc120@0` `lattice,ice40-fpga-mgr` + "USB Face Up" | ✅ present (Lattice iCE40 FPGA mux) |
| **Bluetooth** | `BTH0` (QCOM24B2) | PM01 0x690 (= PM8994 GPIO19, BT_EN) | `qca6174_bt` `qcom,qca6174-bt` | ✅ present, **works** (Live 16 Dec) |
| **Wi-Fi** | `PCI0.RP1.ENDP` (PCIe1) | TLMM GPIO113 (WLAN_EN), GPIO35 (PERST#), GPIO37 (WAKE#); LDO30 + PM8994 GPIO9 (DV1) | `pcie@fc528000` + `ath10k_pci` (our `cityman-wifi.dtsi`) | ✅ **works** (Live 16 Dec: scan) |
| **Power/Vol-down keys** | `BTNS` | PMIC | `pm8941-pwrkey` + `pm8941-resin` | ✅ present |
| **Hall sensors** | — | — | `gpio-hall-sensor` (front/back) | ✅ present |
| **Charger / fuel-gauge** | `PMBT` (QCOM2453) | big PMI8994 PM02 IRQ block | *(none)* | ❌ **GAP — by design** (leave to W10M; hard gate, see CLAUDE.md) |
| **Camera** | `CAMP` (QCOM245E) | many GIO0 pins + PM02 0x508 | *(none)* | ❌ gap (low priority) |
| **Camera flash/torch** | `FLHT` (QCOM244C) | PM02 0xE9F/0xE9E | *(none)* | ❌ gap (low priority) |
| **Vibrator (HW notif)** | `HWN1` (QCOM24A4) | PM02 0xE00 | *(none)* | ❌ gap (low priority) |
| **On-board companion** | `BIFA` (MSHW1002), `PRTC`/`PEP0` | I2C bus `ABD` 0x01/0x02 | *(n/a)* | board battery/RTC interface |

DSDT total: 128 `Device()` objects; most are `QCOM24xx` SoC blocks (clocks/QUP/SMD/etc.) covered by `msm8994.dtsi`.

## Bring-up priorities (from the gap analysis)

1. **P0 — Display (DSI panel).** The one true blocker for a usable device. Need the panel compatible + MDSS/DSI host for cityman's 5.7" 1440×2560 AMOLED. ACPI `DISP`: TE=TLMM10, reset=TLMM78. Check community panel drivers (mainline4lumia / Konrad Dybcio); may need a `msm8994` MDSS enable in the base dtsi too.
2. **P1 — USB gadget.** `dwc3` lives in base `msm8994.dtsi` (not the overlay); confirm it's `okay` in peripheral/OTG so the RNDIS gadget in `tools/linux/initramfs/init` enumerates. UC120 Type-C PHY is already described.
3. **Later / gated — Charger.** Deliberately absent. Do **not** add/enable a PMI8994 charger/fuel-gauge driver without explicit owner approval (charger-safety hard gate); W10M stays the safe charging path. ACPI `PMBT` holds the IRQ map for when that work is approved.
4. **Test-when-bootable.** Touch, sensors, NFC, FM, BT, buttons, hall, USB-C — already described; validate live once a RAM-only boot works.
5. **Low priority — camera/flash/vibrator.** Gaps; defer.

## Validation notes

- Touch (`0x4B`/IRQ77) and FM (`0x11`) independently match between the firmware ACPI and mainline DTS → high confidence in the mainline peripheral descriptions.
- The display gap is the key reason a first RAM-only boot will be "blind" (serial/RNDIS only) until a panel node exists — plan to bring up over USB RNDIS (`172.16.43.1:23`) first, display second.
