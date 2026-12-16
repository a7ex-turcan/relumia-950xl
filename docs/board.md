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

ACPI = live `PLAT` `DSDT`/`SSDT` (byte-identical to the stock FFU's, verified 15 Dec). Mainline = `msm8994-msft-lumia-octagon-cityman` in 6.12 (+ our overlays in `tools/linux/dts/`). Live = RAM-only 6.12 boot, 15 Dec (`docs/log.md`, issue #7; raw output in gitignored `dumps/audit/`).

| Bus | MMIO (ACPI) | ACPI device | Mainline node | Live (15 Dec) | Devices on bus |
|---|---|---|---|---|---|
| BLSP1/BLSP2 BAM DMA | — | — | `dma-controller@f9904000`, `@f9944000` | upstream **probe fails `-22`**: `msm8994.dtsi` says `qcom,bam-v1.7.0`, but this BAM has the **v1.4 register layout** (`BAM_REVISION` at `0x04` = `0x0083A417`, NUM_EES 4; `NUM_PIPES` at `0x3C` = 24; the v1.7 offsets read 0). With `qcom,bam-v1.4.0` (overlay) **both probe** (Live); DMA transfers not exercised yet | — |
| I2C1 (BLSP1 QUP1) | `0xF9923000` | `I2C1` QCOM240E | `i2c@f9923000` | **up in PIO mode** (overlay `cityman-blsp-pio`), `i2c-0`; lines idle OK | touch `0x4B` **answers** (RMI4 PDT readable, F34 at top); nothing else on the bus |
| I2C2 (BLSP1 QUP2) | `0xF9924000` | `I2C2` QCOM240E | `i2c@f9924000` | up (PIO), `i2c-1`; **SDA/SCL (TLMM 6/7) held low**: pull-up rail unpowered, nothing answers | audio amp `0x40` (ACPI `VISA` MSHW1019; DT `ti,tas2552`) |
| BLSP1 QUP5 | — (**not in ACPI**) | — | `i2c@f9927000` | **up (PIO)** after a devmem read/write test showed no XPU guard; pins TLMM 23/24 | **AK09912 `0x0C` (WIA `0x48`/`0x04`)**, **ZPA2326 `0x5C` (ID `0xB9`)**, `0x68` answers but `WHO_AM_I` = `0x00` (**not confirmed MPU6500**, which returns `0x70`). Powered from LVS2. Windows reaches them through `SEN1` (QCOM2495) / ADSP |
| I2C6 (BLSP1 QUP6) | `0xF9928000` | `I2C6` QCOM240E | `i2c@f9928000` | up (PIO), `i2c-2`; lines idle high, nothing answers | NFC `0x28` (PN547, NAK: needs VEN) |
| I2C7 (BLSP2 QUP1) | `0xF9963000` | `I2C7` QCOM240E | `i2c@f9963000` | up (PIO). Pull-ups on **LVS2** (ACPI PEP: I2C7 votes `LVS2_A`); with LVS2 off (upstream) the lines sit low and every transfer times out; with `vreg_lvs2a_1p8` always-on they idle high | **APDS-9930 `0x39` answers (ID `0x39`)** (ACPI `APS1` MSHW1016); `0x2C` (AD7147 in DT, not in ACPI) does not answer |
| IC11 (BLSP2 QUP5) | `0xF9967000` | `IC11` QCOM240E | `i2c@f9967000` | up (PIO), `i2c-4`; lines idle high. **`0x60` answers**; `0x6C` and `0x11` do not | **LPDDR buck FAN53526 at `0x60`** (ID1 `0x81`, ID2 `0x08`, 1.15625 V; the DT says `@6c`, 1.100 V). FM `0x11` (Si4705, held in reset by TLMM93). ACPI `EGP0` MSHW1008 at `0x6C` (unpowered; purpose unknown). ACPI `HDDP` MSHW1007 at `0x38/0x39/0x3D/0x3F/0x40` (SlimPort/DP bridge, unpowered) |
| SPI10 (BLSP2 QUP4) | `0xF9966000` | `SP10` QCOM240C | `spi@f9966000` | **up (PIO)**: `spi0.0` instantiated, no driver | UC120 = Lattice iCE5LP (ACPI `LICE` MSHW1006) |
| UART2 (BLSP1) | `0xF991E000` | `UAR2` QCOM2424 | `serial@f991e000` (ttyMSM0) | probed | debug UART |
| UART8 (BLSP2) | `0xF995E000` | `UAR8` QCOM2424 | `serial@f995e000` (serdev `serial0` since 16 Dec) | probed (PIO, `dmas` dropped) | Bluetooth (ACPI `BTH0` → `uart@UAR8`), works |
| SPMI (PMIC arbiter v2) | `0xFC4C0000` | `SPMI` QCOM2404 | `spmi@fc4cf000` | works: **216 peripherals** read across SIDs 0–3 (`dumps/audit/spmi-ids.txt`). **Reading SID 0 peripheral `0x00` resets the SoC**: start sweeps at `0x01`. SID 2 `0xF9`/`0xFA` return `transaction denied` | PM8994 (`PM01`, SIDs 0/1), PMI8994 (`PM02`, SIDs 2/3) |
| SLIMbus | `0xFE12F000`, `0xFE1AF000` | `SLM1`, `SLM2` | TBD | TBD | WCD9330 codec (Windows `qcslimbus8994`) |
| PCIe1 | PARF `0xFC528000`, DBI `0xF8800000`, PHY `0xFC52E000`, window `0xF8A00000` | `PCI0` PNP0A08 | `pcie@fc528000` + `phy@fc52e000` (`cityman-wifi.dtsi`, since 16 Dec) | **works** (16 Dec): PHY module (patch 0100), Gen1 x1 link, MSI = SPI 271 and legacy INTA = SPI 272 both verified | Wi-Fi QCA6174 `168c:003e` hw3.2 (ACPI `PCI0.RP1.ENDP`), Windows `qcwlan8994.sys` |
| CCI / CAMSS | `0xFDA0C000`, `0xFDA00000` | `CAMP` QCOM245E | TBD | TBD | rear (`CAMS`), front (`CAMF`), tertiary/iris (`CAMT`) sensors |
| SDC1 | `0xF9824900` | `SDC1` QCOM24BF | `mmc@f9824900` | **eMMC HS200 (192 MHz actual), 8-bit, 1.8 V, `HBG4a` 29.1 GiB, 40 GPT partitions** | eMMC |
| SDC2 | `0xF98A4900` | `SDC2` QCOM2466 | `mmc@f98a4900` | microSD UHS DDR50, 4-bit, 1.8 V; card detect PM8994 GPIO7 | microSD |
| USB3 (DWC3) | `0xF9200000` | `URS0` QCOM24B6 | `usb@f9200000` | **gadget at SuperSpeed** (QMP PHY patch 0502 + HD3SS460 lanes); USB 2.0 path dead on this unit | RNDIS `1D6B:0104` |
| USB2 HS controller | `0xF9A55000` | `UFN1` QCOM01C0 | TBD | TBD | second (HS-only) controller |

---|---|---|---|---|---|
| I2C1 (BLSP1 QUP1) | `0xF9923000` | `I2C1` QCOM240E | `i2c@f9923000` okay | probed (no BAM DMA: "tx channel not available") | touch `0x4B` (ACPI `TSC1` + DT `syna,rmi4-i2c`) |
| I2C2 (BLSP1 QUP2) | `0xF9924000` | `I2C2` QCOM240E | `i2c@f9924000` okay | probed | audio amp `0x40` (ACPI `AUDD`; DT `ti,tas2552`) |
| BLSP1 QUP5 | — (**not in ACPI**) | — | `i2c@f9927000` okay | probed | magnetometer `0x0C` (AK09912), barometer `0x5C` (ZPA2326), accel/gyro `0x68` (an InvenSense ICM-20x4x, not the DT's MPU6500). Windows reaches the sensors through `SEN1` (QCOM2495), not this bus |
| I2C6 (BLSP1 QUP6) | `0xF9928000` | `I2C6` QCOM240E | `i2c@f9928000` okay | probed | NFC `0x28` (PN547) |
| I2C7 (BLSP2 QUP1) | `0xF9963000` | `I2C7` QCOM240E | `i2c@f9963000` okay | probed | cap-touch side keys `0x2C` (AD7147), prox/ALS `0x39` (APDS9930) |
| IC11 (BLSP2 QUP5) | `0xF9967000` | `IC11` QCOM240E | `i2c@f9967000` okay | probed | FM `0x11` (ACPI `FMSL` + DT Si4705), regulator `0x6C` (FAN53526) |
| UART2 (BLSP1) | `0xF991E000` | `UAR2` QCOM2424 | `serial@f991e000` (ttyMSM0) | probed | debug UART |
| UART8 (BLSP2) | `0xF995E000` | `UAR8` QCOM2424 | `serial@f995e000` (ttyMSM1) | probed | Bluetooth (ACPI `BTH0` → `uart@UAR8`) |
| SPMI | `0xFC4C0000` | `SPMI` QCOM2404 | `spmi@fc4cf000` | works: PM8994 + PMI8994 regmaps readable, PMI GPIO 8–10 driven | PM8994 (`PM01`), PMI8994 (`PM02`) |
| SLIMbus | `0xFE12F000`, `0xFE1AF000` | `SLM1`, `SLM2` | TBD | TBD | WCD9330 codec (Windows `qcslimbus8994`) |
| PCIe1 | PARF `0xFC528000`, DBI `0xF8800000`, PHY `0xFC52E000`, window `0xF8A00000` | `PCI0` PNP0A08 | `pcie@fc528000` + `phy@fc52e000` (`cityman-wifi.dtsi`, since 16 Dec) | **works** (16 Dec): PHY module (patch 0100), Gen1 x1 link, MSI = SPI 271 and legacy INTA = SPI 272 both verified | Wi-Fi QCA6174 `168c:003e` hw3.2 (ACPI `PCI0.RP1.ENDP`), Windows `qcwlan8994.sys` |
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
| SoC | Qualcomm **MSM8994** (4× A57 + 4× A53) | `PEP0` QCOM2425 (power), `TREE` | `QCpep8994.sys`, `QcTree8994.sys` | `msm8994` | `qcom,msm8994` | **8 CPUs online** (`0-7`, PSCI 1.0). **cpufreq + thermal throttling work** (15 Dec, #19): own cluster clock driver (patch 0010, PLL0 VCO 1536 MHz and its /2, /4) with cpufreq-dt and schedutil, 384/768/1536 MHz per cluster at the downstream ceiling voltages on PM8994 S8 (A53) / S11 (A57); mainline TSENS with MSM8994 added (patch 0011, 16 sensors, fuse calibration) and 8 CPU zones (passive 80 °C, critical 110 °C). Full 8-core load holds at 80–85 °C (95 °C unthrottled). UEFI hands off A53 768 MHz / A57 384 MHz. **cpuidle works** (15 Dec): PSCI here is the EL2 hypervisor (HVC), whose CPU_SUSPEND offers core retention (`0x2`) and core power collapse with L2 on (`0x10003`) on Qualcomm's own SPM sequences; both are on for all 8 CPUs. No cluster/L2 level (the L2 and CCI SAWs are unconfigured). Watchdog `qcom_wdt` bound; the `panic=5` reboot came back into Linux on its own 3 times on 15 Dec |
| PMICs | PM8994 + PMI8994 | `PMIC` QCOM2455, `PM01`/`PM02` QCOM2458 | `qcpmic8994.sys`, `qcpmicgpio8994.sys`, `qcpmicapps8994.sys`, `qcspmi8994.sys` | `spmi-pmic-arb`, `qcom-spmi-*` | yes | **PM8994 v2.0 and PMI8994 v2.0** (REVID). 216 peripherals: PM8994 has 22 GPIOs, 8 MPPs, RTC, PON, VADC, clocks; PMI8994 has 10 GPIOs, 4 MPPs, SMBCHG, FG, haptics `0xC000`, RGB LED `0xD000`, flash `0xD300`, WLED `0xD800/0xD900`, IBB `0xDC00`, LAB `0xDE00` (SID 3). Late regulator cleanup switches off **PMI8994 S2** at ~32 s each boot |
| Charger | PMI8994 SMBCHG (**owner OK required before any write**) | `PMBT` QCOM2453 (IRQ map) | `qcbattmngr8994.sys`, `qcbattminiclass8994.sys` | none (by design) | no | SMBCHG peripherals present at SID 2 `0x1000`–`0x1600` (ID registers only). VBUS seen (USBIN_SRC_DET=1, APSD=SDP). This PC port charges only in W10M |
| Fuel gauge / battery ID | PMI8994 FG + BIF battery | `BIFA` MSHW1002 | `qcbifbattdrv8994.sys`, `QcBifBattAuth8994.sys`, `qcmipibif8994.sys`; profile `PLAT:/PROVISION/BATTERY.PROVISION` | none in mainline; ours: `qcom_pmi8994_fg` (patch 0203, read-only) | ours (`cityman-battery.dtsi`) | **works, read-only** (16 Dec, module): `power_supply` battery with capacity (`MONOTONIC_SOC` `0x4009`), voltage, OCV, current and temperature from FG SRAM via the memory interface (digital rev 2, conventional access; writes only `0x4440`–`0x4443`). The BCL monitor (`0x4254`/`0x4255`) is left on by the firmware and gives coarse V/I without writes. SMBCHG status read-only by the same driver: CDP port, input limit 500 mA (firmware), fast charge 2 A, float 4.35 V, term 100 mA |
| Display panel | 1440×2560 AMOLED, dual-DSI command mode | `DISP` MSHW1004 (TE TLMM10, reset TLMM78) | `oempanel.sys`, `ColorData.bin`; panel configs in UEFI `DisplayDxe` | `msm` MDP5 + bonded DSI (6G v1.3, 20nm PHY/PLL) | patches 0020–0022 | **works** (16 Dec, modules, `tools/display-up.sh`): the firmware's panels are "Sergej" (ID3 `0xDC`) and "Duke" (`0xDD`), 4 lanes per link at 829.875 Mbit/s, porches H 76/32/16 V 4/2/2, brightness over DCS `0x51`; UEFI runs both links from the DSI0 PLL (VCO 1659.75 MHz, byte 103.73 MHz, pixel 138.31 MHz) with split display (CTL0→LM0→INTF1, CTL1→LM1→INTF2, `SPLIT_DPL` `0x102`). Before msm: efifb 1080×1920 (UEFI GOP, scaled). **Power management:** TrustZone guards the MDSS registers, and a collapse of `MDSS_GDSC` resets that configuration. Until `scm_restore_sec_cfg(MDSS = 1, 0)` runs, with the AHB, AXI and MDP clocks on, any MDSS register access hangs the bus (patch 0024; verified live, see `tools/phone/kmod/mdss_probe`). MMPLL0's FSM takes 720–790 µs to come back after a vote drop (patch 0023) |
| GPU | Adreno 430 | `GPU0` QCOM246F (SMMU `MMU3` at `0xFDB10000`, GMEM in `OMEM`) | `qcdxkm8994.sys`, `qcdx11compiler8994.dll` (no separate microcode file); `qcsmmu8994.sys`, `qcocmem8994.sys` | `msm` + Mesa `freedreno` | `RBBM_HW_VERSION 0x00010011` (Live) | **works**: Mesa `FD430`, GL 3.1 / ES 3.1, GMEM rendering and `kmscube` on the panel (Live, 16 Dec); TZ-owned SMMU (ptbl + `restore_sec_cfg(18)`), OCMEM lock as a SiP call, #9 |
| Touch | Synaptics RMI4 **S3708AR** | `TSC1` MSHW1003, I2C1 `0x4B`, IRQ TLMM77, reset TLMM38 | `SynapticsTouch.sys`, `touch_power.sys` | `rmi4-i2c` | yes | **works** (15 Dec): **Synaptics S3708AR** (fw id 2097354) via `rmi4_i2c` F01+F12 (F34 flashing left out), IRQ TLMM77; touch test: corners and swipe match the portrait panel, 0–1440 × 0–2560, no axis swap. DT lacks `vdd`/`vio` supplies (runs on UEFI's LDO22) |
| Keys | power, vol ±, camera; cap-touch side keys | `BTNS` ACPI0011 | `MSGPIOWinPhone.sys`, `HidMessageBroker_*` | `pm8941-pwrkey`/`resin`, `gpio-keys`, `ad7147` | yes | **all five keys verified by a live press test** (15 Dec): power/vol−/vol+/camera focus/camera shutter, two-stage camera order correct. Needed `cityman-keys.dtsi` (stuck `KEY_VOLUMEUP` from boot, focus keycode, volume down missing, GPIO3/4/5 pull-ups) |
| Hall sensors | cover detection | — | `hall_kmd.sys` | `gpio-hall-sensor` | yes | **polarity fixed** (`cityman-keys.dtsi`): with no cover both read high and upstream reported closed; now pull-ups + `ACTIVE_LOW` (as ACPI `HALL` MSHW1015) and both report open. The closed state is not tested yet (needs a magnet) |
| Vibration / notification LED | PMI8994 haptics / LED | `HWN0` QCOM24A3, `HWN1` QCOM24A4 | `qchwnhaptics8994.sys`, `qchwnled8994.sys`, `mshwnclx.sys` | none for the PMI8994 haptics; ours: `qcom-pmi8994-haptics` (patch 0202, input force feedback) | ours (`cityman-haptics.dtsi`) | **vibration works** (16 Dec, module): ERM motor in direct mode, firmware config kept (VMAX 2088 mV, 5715 µs, 739 kHz), magnitude → 928–2088 mV; verified with the IMU. RGB LED (`0xD000`) present, no driver yet |
| Sensors | AK09912, ZPA2326, IMU at `0x68` (DT: MPU6500), APDS9930 | `SEN1` QCOM2495 (sensor class, no I2C in ACPI) | `wpsensorsclx.sys` | per-chip IIO drivers | yes | **all four read** (16 Dec, modules, `tools/phone/sensors-up.sh`): `ak8975`, `zpa2326` (polled; the DT interrupt never fires), `tsl2772`, and for the IMU our `inv_icm20x4x` (patch 0200): it is an ICM-20x4x (WHO_AM_I `0xab` at bank-0 register `0x00`; W10M's ADSP driver is InvenSense `dd_invn_ICM`), not an MPU6500 |
| NFC | PN547 (NCI) | `NFC1` "PN547" (SSDT): I2C6 `0x28`, IRQ TLMM 29, VEN TLMM 30; PEP D0: BBCLK2 pin-controlled + PM8994 GPIO10 input (CLK_REQ) | (in `MainOS` service stack) | `nxp-nci` (not `pn544-i2c`) + patch 0201 (optional clock) | yes (`cityman-nfc.dtsi`) | **works** (16 Dec, modules): `NFC_CMD_DEV_UP` OK, i.e. NCI reset + init answered, protocols `0x7e`; without the BB_CLK2 vote it ACKs writes but never answers |
| FM radio | Si4705 | `FMSL` QCOM24B1, IC11 `0x11`, IRQ TLMM9 | `qcfmsltransport8994.sys` | `si470x` | yes | `0x11` does not answer (reset TLMM93 held low) |
| Wi-Fi | **QCA6174 on PCIe1** | `PCI0` | `qcwlan8994.sys`; `qwlan30.bin` (`QCAWPM`), `bdwlan30.bin` | `ath10k_pci` (linux-firmware QCA6174 hw3.0 `firmware-6.bin`; board data = W10M `bdwlan30.bin` as `board.bin`, since the subsystem IDs are 0:0) | yes (`cityman-wifi.dtsi`) | **works** (16 Dec, modules, `tools/phone/wifi-up.sh`): firmware `WLAN.RM.4.4.1-00309`, scan finds 2.4 + 5 GHz networks (`tools/phone/wifiscan`); WLAN_EN = TLMM GPIO113, PERST# = GPIO35, WAKE# = GPIO37 |
| Bluetooth | QCA6174 BT over UART8 | `BTH0` QCOM24B2 → `UAR8` | `qcbtuart8994.sys`; `rampatch_tlv_3.0/3.2.tlv`, `nvm_tlv_3.0/3.2.bin` | `hci_uart` + `btqca` | yes (`qcom,qca6174-bt`) | **works** (16 Dec, modules): QCA product 0x8, SoC 0x44, ROM 3.2 (`0x00440302`), patch 0x111; W10M `rampatch_tlv_3.2.tlv` / `nvm_tlv_3.2.bin` loaded as `qca/rampatch_00440302.bin` / `qca/nvm_00440302.bin`; UART in PIO mode (`cityman-bt.dtsi`). LE scan and BR/EDR inquiry find nearby devices. The NVM's BD address is a generic placeholder, so the kernel keeps hci0 unconfigured until a public address is set (MGMT) |
| Audio | WCD9330 over SLIMbus + TAS2552 amp | `ADSP` QCOM242B, `SLM1`/`SLM2`, `AUDD` | `qcaud8994.sys`, `qcauddev8994.sys`, `qcslimbus8994.sys`; `qcadsp8994.mbn`, `qccpe8994.mbn`, 9 × `*_cal_8994.acdb` | `qcom_q6v5_pas` (ADSP), `wcd9335`-family? (verify), `tas2552` | partial | I2C2 lines held low (amp rail off) |
| Modem & GPS | MSM8994 MSS | `AMSS` QCOM242C, `PILC` QCOM2429, `RPEN` | `qcpil8994.sys`, `qcsubsys8994.sys`, `qcipa8994.sys`, `qcsmd8994.sys`; `qcdsp1v28994.mbn` (MBA), `qcdsp28994.mbn` (modem) | `qcom_q6v5_mss` | TBD | `MODEM_FS1/FS2/FSG/FSC` backed up (unit-unique) |
| Video codec | Venus | — | `qcvss8994.mbn` | `venus` | TBD | TBD |
| Cameras | rear 20 MP, front 5 MP, iris IR (tertiary) | `CAMP`, `CAMS`, `CAMF`, `CAMT`, `VFE0`, `JPGE` | `qccam*8994.sys` (core/ISP/platform/sensors/JPEG), `icaros_cam_esp*.sys` | `qcom-camss`, `i2c-qcom-cci` | gap | TBD |
| Camera flash | rear triple LED (+ tertiary/iris) | `FLHT` QCOM244C (PM02) | `qccamflash8994.sys`, `qccamflashtertiary8994.sys` | TBD | gap | flash LED peripheral present (PMI8994 SID 3 `0xD300`) |
| USB-C | DWC3 + HD3SS460 lane switch + UC120 (Lattice iCE5LP FPGA) | `URS0`, `UFN1` | `qcusbfnss8994.sys`, `QcUsbFnSsFilter8994.sys`, `QcXhciFilter8994.sys`, `typecmux.sys`, `ice5lp_2k.sys` | `dwc3-qcom` + our **0502 QMP USB3 PHY**; UC120 CC driver TBD | partial (+ our overlays) | **SuperSpeed gadget works**; HD3SS460 POL = PMI GPIO8 (high for current orientation), AMSEL = GPIO9 low, EN = GPIO10 high. UC120 on SPI10 (`spi0.0`, bus up, no driver) |
| eMMC | `HBG4a` 32 GB (29.1 GiB) | `SDC1` | `storufs`/`sdport` stack | `sdhci-msm` | yes | HS200 (200 MHz requested, 192 MHz actual), 8-bit, 1.8 V; read-only dump at 15.9 MB/s (phone-hash-bound) |
| microSD | slot | `SDC2` | — | `sdhci-msm` | yes | DDR50 30 GB card, FAT mount for logs |

---

## Upstream DT problems found live (15 Dec, issue #7)

Each one was seen on this phone (Live) and cross-checked against ACPI where possible. Our overlays in `tools/linux/dts/` work around them for bring-up; they are candidates for upstream fixes.

1. **BLSP BAM DMA engines never probe** (`msm8994.dtsi`): **wrong compatible**. They are declared `qcom,bam-v1.7.0`, but the hardware has the v1.4 register layout (Live: `BAM_REVISION` at `0x04` = `0x0083A417`, NUM_EES 4; `NUM_PIPES` at `0x3C` = 24; `0x1000`/`0x1008` read 0). Because a `bam_clk` is present, `bam_dma` reads `NUM_EES` from the v1.7 offset, gets 0, and returns `-EINVAL`. With `qcom,bam-v1.4.0` both BAMs probe (Live). Every QUP I2C/SPI node lists them in `dmas`, so **no I2C or SPI bus comes up at all** (endless `-EPROBE_DEFER`, "tx channel not available"). Workaround: `cityman-blsp-pio.dtsi` drops `dmas` (FIFO mode).
2. `blsp1_i2c5` (BLSP1 QUP5) points its `dmas` at `blsp2_dma` 20/21 (msm8994.dtsi); it belongs to `blsp1_dma`.
3. **LPDDR buck**: the octagon DT has `fan53526a@6c` fixed at 1.100 V. The chip answers at **`0x60`** (FAN53526, rev 08), and the firmware runs it at **1.15625 V**. With the address fixed, the built-in driver would cut the RAM rail by 56 mV. The `0x6C` address is a different ACPI device (`EGP0`). Kept disabled.
4. **Camera focus key** (PM8994 GPIO5) is mapped to `KEY_VOLUMEUP`, and `gpio-keys` has no pinctrl, so GPIO5 keeps a firmware pull-down, reads low, and the key is **held from boot** (endless volume-up). ACPI `BTNS` specifies pull-ups on GPIO3/4/5. Fixed in `cityman-keys.dtsi`.
5. **Volume down** (`pm8994_resin`) is filled in by the octagon dtsi but left `status = "disabled"`. Enabled in `cityman-keys.dtsi`.
6. **I2C7 pull-up rail LVS2 is never enabled** (nothing consumes `vreg_lvs2a_1p8` on the I2C7 side), so SDA/SCL sit low and every I2C7 transfer times out. ACPI PEP shows the I2C7 controller voting LVS2. Workaround: `regulator-always-on`.
7. **Hall sensors are inverted**: `GPIO_ACTIVE_HIGH` with no pull, while ACPI `HALL` puts both on pull-ups. With no cover on the phone both report closed (Live). Fixed in `cityman-keys.dtsi` (pull-up + `GPIO_ACTIVE_LOW`).
8. The pm8994/pmi8994 SPMI regulator nodes and the RPM-SMD regulators both register the same rails (two drivers able to drive one rail). Regulator late cleanup switches off PMI8994 S2 (GFX) at ~32 s.
9. Devices the DT declares that do not answer as declared: `invensense,mpu6500` at sensor-bus `0x68` (it answers, but `WHO_AM_I` = `0x00`, not `0x70`), and `adi,ad7147_captouch` at I2C7 `0x2c` (no answer with LVS2 on, and not in ACPI).

Not bugs, but traps on this unit: reading SPMI SID 0 peripheral `0x00` resets the SoC; the cityman DT has no `gpio-reserved-ranges`, yet reading all 146 TLMM pins is safe here.

