# The Board: Hardware Matrix for Microsoft Lumia 950 XL (`cityman`)

One row per hardware block: chip, bus/address, pins/IRQ, Windows `PEP0` power votes, Windows 10 Mobile driver/firmware, Linux driver, upstream DT status, and live readings on **this** phone.

**Source-of-truth hierarchy (never mix guesses with measurements):**
- **Pre-arrival:** public specs/community docs only — treat as unverified until replaced.
- **ACPI:** decompiled `DSDT` / `SSDT` extracted from this phone's `PLAT` partition (`dumps/acpi/`, gitignored).
- **Windows:** `SYSTEM` / `SOFTWARE` registry hives and driver/firmware inventory from `MainOS` (`dumps/w10m/`, gitignored).
- **Live:** measured directly on this phone under mainline Linux (`docs/log.md`). **Only this column is proof from the phone itself.**

No proprietary Windows/Qualcomm/OEM binaries or device identifiers go into this file.

---

## Buses

ACPI = live `PLAT` `DSDT` (byte-identical to the stock FFU's, verified 15 Dec). Mainline = `msm8994-msft-lumia-octagon-cityman` in 6.12 (+ our overlays). Live = RAM-only 6.12 boot, 15 Dec.

| Bus | MMIO (ACPI) | ACPI device | Mainline node | Live (15 Dec) | Devices on bus |
|---|---|---|---|---|---|
| I2C1 (BLSP1 QUP1) | `0xF9923000` | `I2C1` QCOM240E | `i2c@f9923000` okay | probed (no BAM DMA: "tx channel not available") | touch `0x4B` (ACPI `TSC1` + DT `syna,rmi4-i2c`) |
| I2C2 (BLSP1 QUP2) | `0xF9924000` | `I2C2` QCOM240E | `i2c@f9924000` okay | probed | audio amp `0x40` (ACPI `AUDD`; DT `ti,tas2552`) |
| BLSP1 QUP5 | — (**not in ACPI**) | — | `i2c@f9927000` okay | probed | magnetometer `0x0C` (AK09912), barometer `0x5C` (ZPA2326), accel/gyro `0x68` (MPU6500). Windows reaches the sensors through `SEN1` (QCOM2495), not this bus |
| I2C6 (BLSP1 QUP6) | `0xF9928000` | `I2C6` QCOM240E | `i2c@f9928000` okay | probed | NFC `0x28` (PN547) |
| I2C7 (BLSP2 QUP1) | `0xF9963000` | `I2C7` QCOM240E | `i2c@f9963000` okay | probed | cap-touch side keys `0x2C` (AD7147), prox/ALS `0x39` (APDS9930) |
| IC11 (BLSP2 QUP5) | `0xF9967000` | `IC11` QCOM240E | `i2c@f9967000` okay | probed | FM `0x11` (ACPI `FMSL` + DT Si4705), regulator `0x6C` (FAN53526) |
| UART2 (BLSP1) | `0xF991E000` | `UAR2` QCOM2424 | `serial@f991e000` (ttyMSM0) | probed | debug UART |
| UART8 (BLSP2) | `0xF995E000` | `UAR8` QCOM2424 | `serial@f995e000` (ttyMSM1) | probed | Bluetooth (ACPI `BTH0` → `uart@UAR8`) |
| SPMI | `0xFC4C0000` | `SPMI` QCOM2404 | `spmi@fc4cf000` | works: PM8994 + PMI8994 regmaps readable, PMI GPIO 8–10 driven | PM8994 (`PM01`), PMI8994 (`PM02`) |
| SLIMbus | `0xFE12F000`, `0xFE1AF000` | `SLM1`, `SLM2` | TBD | TBD | WCD9330 codec (Windows `qcslimbus8994`) |
| PCIe | `0xF8A00000` | `PCI0` PNP0A08 | TBD | TBD | **Wi-Fi QCA6174 is on PCIe** (ACPI), Windows `qcwlan8994.sys` |
| CCI / CAMSS | `0xFDA0C000`, `0xFDA00000` | `CAMP` QCOM245E | TBD | TBD | rear (`CAMS`), front (`CAMF`), tertiary/iris (`CAMT`) sensors |
| SDC1 | `0xF9824900` | `SDC1` QCOM24BF | `mmc@f9824900` | **eMMC HS200, `HBG4a` 29.1 GiB, 40 GPT partitions** | eMMC |
| SDC2 | `0xF98A4900` | `SDC2` QCOM2466 | `mmc@f98a4900` | microSD UHS DDR50 | microSD |
| USB3 (DWC3) | `0xF9200000` | `URS0` QCOM24B6 | `usb@f9200000` | **gadget at SuperSpeed** (QMP PHY patch 0502 + HD3SS460 lanes); USB 2.0 path dead on this unit | RNDIS `1D6B:0104` |
| USB2 HS controller | `0xF9A55000` | `UFN1` QCOM01C0 | TBD | TBD | second (HS-only) controller |

---

## Subsystems

**Windows** column: driver files present in the live `MainOS` (build 15254) and firmware extracted to `dumps/w10m/firmware/` (gitignored, never committed).

| Block | Chip | ACPI | Windows 10 Mobile driver / firmware | Linux mainline driver | Upstream DT | Live on this phone |
|---|---|---|---|---|---|---|
| SoC | Qualcomm **MSM8994** (4× A57 + 4× A53) | `PEP0` QCOM2425 (power), `TREE` | `QCpep8994.sys`, `QcTree8994.sys` | `msm8994` | `qcom,msm8994` | **8 CPUs online** (`0-7`), no cpufreq yet (single-thread SHA-256 ~16 MB/s) |
| PMICs | PM8994 + PMI8994 | `PMIC` QCOM2455, `PM01`/`PM02` QCOM2458 | `qcpmic8994.sys`, `qcpmicgpio8994.sys`, `qcpmicapps8994.sys`, `qcspmi8994.sys` | `spmi-pmic-arb`, `qcom-spmi-*` | yes | regmaps readable (debugfs) |
| Charger | PMI8994 SMBCHG (**owner OK required before any write**) | `PMBT` QCOM2453 (IRQ map) | `qcbattmngr8994.sys`, `qcbattminiclass8994.sys` | none (by design) | no | VBUS seen (USBIN_SRC_DET=1, APSD=SDP); this PC port charges only in W10M |
| Fuel gauge / battery ID | PMI8994 FG + BIF battery | `BIFA` MSHW1002 | `qcbifbattdrv8994.sys`, `QcBifBattAuth8994.sys`, `qcmipibif8994.sys`; profile `PLAT:/PROVISION/BATTERY.PROVISION` | TBD (read-only first) | no | TBD |
| Display panel | 1440×2560 AMOLED | `DISP` MSHW1004 (TE TLMM10, reset TLMM78) | `oempanel.sys`, `ColorData.bin` | `simpledrm`/efifb → `msm` MDP5/DSI | **gap** | efifb 1080×1920 console (UEFI GOP) |
| GPU | Adreno 430 | `GPU0` QCOM246F | `qcdxkm8994.sys`, `qcdx11compiler8994.dll` (no separate microcode file) | `msm` + Mesa `freedreno` | TBD | TBD |
| Touch | Synaptics RMI4 | `TSC1` MSHW1003, I2C1 `0x4B`, IRQ TLMM77, reset TLMM38 | `SynapticsTouch.sys`, `touch_power.sys` | `rmi4-i2c` | yes | TBD |
| Keys | power, vol ±, camera; cap-touch side keys | `BTNS` ACPI0011 | `MSGPIOWinPhone.sys`, `HidMessageBroker_*` | `pm8941-pwrkey`/`resin`, `gpio-keys`, `ad7147` | yes | TBD |
| Hall sensors | cover detection | — | `hall_kmd.sys` | `gpio-hall-sensor` | yes | TBD |
| Vibration / notification LED | PMI8994 haptics / LED | `HWN0` QCOM24A3, `HWN1` QCOM24A4 | `qchwnhaptics8994.sys`, `qchwnled8994.sys`, `mshwnclx.sys` | TBD | gap | TBD |
| Sensors | AK09912, ZPA2326, MPU6500, APDS9930 | `SEN1` QCOM2495 (sensor class, no I2C in ACPI) | `wpsensorsclx.sys` | per-chip IIO drivers | yes | TBD |
| NFC | PN547 | — | (in `MainOS` service stack) | `pn544-i2c` | yes | TBD |
| FM radio | Si4705 | `FMSL` QCOM24B1, IC11 `0x11`, IRQ TLMM9 | `qcfmsltransport8994.sys` | `si470x` | yes | TBD |
| Wi-Fi | **QCA6174 on PCIe** | `PCI0` | `qcwlan8994.sys`; `qwlan30.bin` (`QCAWPM`), `bdwlan30.bin` | `ath10k_pci` (needs linux-firmware QCA6174 hw3.0 + this unit's board data) | TBD | TBD |
| Bluetooth | QCA6174 BT over UART8 | `BTH0` QCOM24B2 → `UAR8` | `qcbtuart8994.sys`; `rampatch_tlv_3.0/3.2.tlv`, `nvm_tlv_3.0/3.2.bin` | `hci_uart` + `btqca` | yes (`qcom,qca6174-bt`) | TBD |
| Audio | WCD9330 over SLIMbus + TAS2552 amp | `ADSP` QCOM242B, `SLM1`/`SLM2`, `AUDD` | `qcaud8994.sys`, `qcauddev8994.sys`, `qcslimbus8994.sys`; `qcadsp8994.mbn`, `qccpe8994.mbn`, 9 × `*_cal_8994.acdb` | `qcom_q6v5_pas` (ADSP), `wcd9335`-family? (verify), `tas2552` | partial | TBD |
| Modem & GPS | MSM8994 MSS | `AMSS` QCOM242C, `PILC` QCOM2429, `RPEN` | `qcpil8994.sys`, `qcsubsys8994.sys`, `qcipa8994.sys`, `qcsmd8994.sys`; `qcdsp1v28994.mbn` (MBA), `qcdsp28994.mbn` (modem) | `qcom_q6v5_mss` | TBD | `MODEM_FS1/FS2/FSG/FSC` backed up (unit-unique) |
| Video codec | Venus | — | `qcvss8994.mbn` | `venus` | TBD | TBD |
| Cameras | rear 20 MP, front 5 MP, iris IR (tertiary) | `CAMP`, `CAMS`, `CAMF`, `CAMT`, `VFE0`, `JPGE` | `qccam*8994.sys` (core/ISP/platform/sensors/JPEG), `icaros_cam_esp*.sys` | `qcom-camss`, `i2c-qcom-cci` | gap | TBD |
| Camera flash | rear triple LED (+ tertiary/iris) | `FLHT` QCOM244C (PM02) | `qccamflash8994.sys`, `qccamflashtertiary8994.sys` | TBD | gap | TBD |
| USB-C | DWC3 + HD3SS460 lane switch + UC120 (Lattice iCE5LP FPGA) | `URS0`, `UFN1` | `qcusbfnss8994.sys`, `QcUsbFnSsFilter8994.sys`, `QcXhciFilter8994.sys`, `typecmux.sys`, `ice5lp_2k.sys` | `dwc3-qcom` + our **0502 QMP USB3 PHY**; UC120 CC driver TBD | partial (+ our overlays) | **SuperSpeed gadget works**; HD3SS460 POL = PMI GPIO8 (high for current orientation), AMSEL = GPIO9 low, EN = GPIO10 high |
| eMMC | `HBG4a` 32 GB (29.1 GiB) | `SDC1` | `storufs`/`sdport` stack | `sdhci-msm` | yes | HS200, read-only dump at 15.9 MB/s (phone-hash-bound) |
| microSD | slot | `SDC2` | — | `sdhci-msm` | yes | DDR50 30 GB card, FAT mount for logs |
