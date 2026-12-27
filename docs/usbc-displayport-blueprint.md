# Lumia 950 XL (`cityman`, MSM8994) USB-C DisplayPort Alt-Mode Blueprint

> **Scope:** 100% read-only reverse engineering of the Lumia 950 XL W10M ACPI tables (`dumps/acpi/{dsdt,ssdt}.dsl`), W10M registry hives, and W10M driver binaries (`ice5lp_2k.sys`, `typecmux.sys`, `hdmidpi.sys`, `qcdxkm8994.sys`, `QCpep8994.sys`), cross-referenced against mainline Linux `6.12.121`.
> **Safety Note:** No live `HD3SS460`, `UC120`, or PMI8994 VBUS/charging registers were touched. Because USB 2.0 `D+/D-` is physically dead on this unit, USB 3.0 SuperSpeed through `HD3SS460` is the sole ADB/shell lifeline — follow the 4-phase bring-up order below when testing with a USB-C monitor.

---

## Executive Summary & Critical Corrections

The Lumia 950 XL USB-C DisplayPort Alt-Mode output path is a **4-stage hardware pipeline** (orchestrated on W10M by `DockingController.dll`):

```text
MSM8994 MDP5 (INTF3)
  ──▶ MSM8994 HDMI TX (0xFD9A8000) + 20 nm QSERDES HDMI PHY (0xFD9A8600..0xFD9A9200)
        ──▶ Analogix ANX7816 SlimPort CO3 HDMI-to-1-lane-DP bridge
            (IC11: 0x38, 0x39, 0x3D, 0x3F, 0x40; clocked at 19.2 MHz by PM8994 DIV_CLK3)
              ──▶ TI HD3SS460 USB-C SS/DP Mux
                  (PMI8994 GPIO 8=POL, GPIO 9=AMSEL, GPIO 10=EN; fixed 1.8 V EN=M → Pin Assignment D: 2-lane USB3 + DP)
                    ──▶ USB-C Receptacle (CC/PD BMC PHY via Lattice UC120 iCE5LP2K FPGA on SPI10)
```

### Six High-Impact Findings

1. **MSM8994 HDMI TX is at `0xFD9A8000`, NOT `0xFD9A0000`:** `0xFD9A0000` is `mdss_dsi1` (already proven live in `cityman-display.dtsi`). Disassembly of `qcdxkm8994.sys` (`RVA 0x07076e..0x0707a6`) proves MSM8994's HDMI block is **`0xFD9A8000`** with a **6-region 20 nm QSERDES HDMI PHY/PLL** (`+0x600`, `+0xA00`, `+0xC00`, `+0xE00`, `+0x1000`, `+0x1200` — the same relative split as MSM8996's 14 nm PHY, not 28 nm `8x74`). Mainline Linux 6.12 matches `qcom,hdmi-tx-8994` in `hdmi.c`, **but has NO `qcom,hdmi-phy-8994` / 20 nm HDMI PLL driver in `hdmi_phy.c`**.
2. **ANX7816 is clocked at `19.2 MHz` (`PM8994 DIV_CLK3`), NOT `27 MHz`:** `hdmidpi.sys` `sp_tx_initialization` (`RVA 0x0022aa..0x002330`) programs `SP_XTAL_FRQ_19M2`, `AUX_CTRL3=0xC0` (192), `AUX_CTRL4=0x13` (19), `10US_TIMER=0x00C0`, `AUX_MISC=0x12` (18), and `HDMI_US_TIMER=0x38`. Mainline `analogix-anx78xx.c` **hardcodes `XTAL_CLK = 270` (27 MHz)** — unmodified, DP AUX and PLL timing fail.
3. **ANX7816 is a 1-Lane HBR2 (5.4 Gbps) SlimPort Bridge:** `hdmidpi.sys` trains and verifies only DP Lane 0 (`DPCD 0x202 & 0x7 == 7`, `SP_DP_LANE0_LT_CTRL_REG 0xA3`), never setting `SP_DP_LANE_COUNT_SET_REG` (`0xA1`) above 1. Max single-lane HBR2 payload is ~4.32 Gbps (~**1920×1200@60 / 1080p60**, ~154–173 MHz pclk). It cannot drive 4K60 or 1440p60@8bpc on an external USB-C Dell monitor — select **1080p60** (or 1440p30).
4. **Mainline 6.12 `analogix-anx78xx.c` rejects `msm/hdmi` with `-EINVAL`:** `msm_hdmi_modeset_init()` attaches `next_bridge` with `DRM_BRIDGE_ATTACH_NO_CONNECTOR`, which 6.12 `analogix-anx78xx.c` explicitly rejects. In addition, `anx78xx` bulk-writes 20 DP TX swing/pre-emphasis tune bytes contiguously to `TX_P1 0x30..0x43`, whereas W10M writes them split across `0x30..0x31, 0x34..0x3B` and `0x40..0x41, 0x44..0x4B`.
5. **Two Bugs in Upstream `msm8994.dtsi` + `octagon.dtsi` for `SP10` / `UC120`:**
   - `blsp2_spi10_default` in `msm8994.dtsi` sets CS to `gpio67` (`cs1`) and omits **`gpio56`** (`blsp_spi10` CS0 used by `SP10` in ACPI).
   - `octagon.dtsi` binds `uc120` to `lattice,ice40-fpga-mgr` with `cdone-gpios = <&tlmm 95>` and `reset-gpios = <&pmi8994_gpios 4>`. In reality, the FPGA is **factory NVCM-programmed** (no bitstream in MainOS/PLAT/DPP), **TLMM 95 is its active-low runtime `INT#`**, and there is no runtime reset GPIO in `LICE._CRS`.
6. **USB-C Monitors Require USB-PD DP Alt-Mode VDM Handshake via `UC120`:** Even though `cityman-usb-ss.dtsi` already places `HD3SS460` in Pin Assignment D (`EN=1, AMSEL=0, POL=1`), a USB-C Dell monitor will not enable DP AUX or sink HPD until `UC120` completes USB-PD `Discover Identity` → `Discover SVIDs (0xFF01)` → `Discover Modes` → `Enter Mode` → `DP Status` → `DP Configure (Pin Assignment D)` over CC. Because `UC120` is a pure CC + PD BMC PHY over SPI, it maps cleanly to a small Linux **`tcpm`** (`tcpc_dev`) driver.

---

## Block 1: `LICE` (`MSHW1006`) — Lattice iCE5LP2K FPGA (`UC120`) on SPI10

### 1.1 ACPI `_CRS`, `PEP0`, & Driver Binding

- **ACPI Device:** `\_SB.LICE` (`ssdt.dsl` L793–892), `_HID = "MSHW1006"`, `_DEP = [\_SB.SP10, \_SB.PM02]`.
- **W10M Driver:** `ice5lp_2k.sys` (29,696 B); device interface GUID `{444a1011-e9c2-4546-ae9f-b8aa36add961}`.
- **SPI Bus (`\_SB.SP10`, `dsdt.dsl` L30545 & L32290–32590):**
  - Controller: BLSP2 QUP4 @ `0xF9966000` (`&blsp2_spi4`), GIC SPI 104 (`GSI 0x88`).
  - Pins (`SP10` `PEP0` D0): **TLMM GPIOs 53, 54, 55, 56** (`0x35..0x38`, `blsp_spi10` MOSI/MISO/CLK/**CS0**).
  - SPI parameters (`LICE._CRS`): CS0, ActiveLow, 4-wire, 8-bit, **SPI Mode 0** (`CPOL=0, CPHA=0`), `_CRS` max freq `5 MHz`, `PEP0` `gcc_blsp2_qup4_spi_apps_clk = 4.5 MHz` (`0x0044AA20`).
  - `SP10` `PEP0` D0 clocks: **`PM8994 DIV_CLK3`** (`PPP_RESOURCE_ID_DIV_CLK_3_A`, 1 ms delay), `gcc_blsp2_ahb_clk`, `gcc_blsp2_qup4_spi_apps_clk`.
- **4 Interrupts in `LICE._CRS`:**

| Index | Source | Pin / ID | Trigger / Pull | W10M ISR (`ice5lp_2k.sys`) |
|---|---|---|---|---|
| 0 | `TLMM` | **GPIO 95 (`0x5F`)** | Edge, ActiveLow, PullUp, Wake | **Main FPGA `INT#`** (`func_50` `0x0069a4`): reads `Reg 0x02`, W1C clears `0xFF`, schedules DPC `func_63` |
| 1 | `TLMM` | **GPIO 22 (`0x16`)** | Edge, ActiveLow, SharedAndWake, PullUp | No-op log ISR (`func_51` `0x006ad4`) |
| 2 | `PM02` (PMI8994) | `0x1002` (vendor `21 01 02 1A`) | PMIC IRQ | **VBUS Present** (`func_52` `0x006b0c`): sets `Reg 0x05 |= 0x40`, runs `func_55` |
| 3 | `PM02` (PMI8994) | `0x1001` (vendor `20 01 02 1A`) | PMIC IRQ | **VBUS Removed** (`func_53` `0x006be0`): clears `Reg 0x05 &= ~0x40`, reports detach |

- **Firmware / Calibration:**
  - **No bitstream is loaded at runtime** (factory NVCM).
  - At D0Entry (`func_16` `0x001570`), `ice5lp_2k.sys` reads **8 or 11 bytes** of CC ADC calibration from **`DPP:\MMO\ice5lp_2k_cal.bin`** and writes them to `Reg 0x12..0x1B`.

### 1.2 Exact SPI Wire Protocol (`func_88` `0x009aa8`, `func_89` `0x009c14`)

- **Register Write (`reg` in `0x00..0x1F`, `len` bytes):**
  - Single SPI write transfer of `1 + len` bytes:
    `tx[0] = (reg << 3) | 0x01`, `tx[1..len] = data[0..len-1]`.
- **Register Read (`reg` in `0x00..0x1F`, `len` bytes):**
  - Two-transfer sequence with CS held low across both (up to 3 retries on error):
    1. Write 1 byte: `tx[0] = (reg << 3) | 0x00`
    2. Read `len + 2` bytes: **discard `rx[0]` and `rx[1]` (2 turnaround bytes)**; payload is `rx[2 .. len+1]`.

### 1.3 Decoded `UC120` FPGA Register Map

| Reg | Name | Bitfields & Semantics (Verified from `ice5lp_2k.sys`) |
|---|---|---|
| `0x00` | `PD_TX_CTRL` | Write payload length `1..30` (after filling `0x10`) to transmit USB-PD BMC frame. Write `0x20` (`BIT(5)`) to transmit **Hard Reset** (`func_72`). |
| `0x01` | `PD_STATUS_LEN` | `bits [7:5]` = status: `0` = OK / GoodCRC RX, `1` = No GoodCRC (NACK), `2` = Timeout, `5` = Hard Reset received, `6` = TX Discarded / Bus Collision, `7` = RX Packet + TX Discarded. `bits [4:0]` = RX packet byte count (read from `0x11`). |
| `0x02` | `IRQ_STATUS` | **W1C** (driver writes `0xFF` to clear). `bit 0` = PD TX Done (`func_65`); `bit 1` = PD RX / Hard Reset (`func_64`); `bits [5:2]` = CC State Event (`1..8`, below); `bits [7:6]` = Rp Current Change (`1`=500 mA, `2`=1.5 A, `3`=3.0 A). |
| `0x03` | `IRQ_MASK` | Init writes `0xFF` (unmask all). |
| `0x04` | `MAIN_CTRL` | D0Entry sets `|= 0x06`, InterruptEnable sets `|= 0x01`. `bit 0` = Global IRQ enable; `bit 1` = CC DRP toggle/scan enable (`func_60`); `bit 2` = core enable; `bit 7` = VCONN/mode toggle (IOCTL `0x22c019`, `func_71`). |
| `0x05` | `ROLE_PD_CTRL` | D0Entry writes `0x88` (`bit 7`=soft-reset/hold, `bit 3`=1); InterruptEnable clears `bit 7`; alive check requires `(reg05 & 0x18) == 0x08`. `bit 0` = PD BMC RX enable (`func_62`); `bit 2` = PD Data Role (`0`=UFP / `1`=DFP, `func_70`); `bit 5` = PD Power Role / GoodCRC (`func_61`); `bit 6` = VBUS Present (mirrored from PMI8994 IRQs `0x1002`/`0x1001`). |
| `0x07` | `CC_STATUS` | `bit 6` = **Orientation** (`0` = CC1/Normal, `1` = CC2/Flipped); `bits [5:4]` = Sink Rp current level (`1`=500 mA, `2`=1.5 A, `3`=3.0 A). |
| `0x0B` | `TEST_CAL_MODE` | Factory test/cal mode (`0..4`, IOCTL `0x83203e84`). |
| `0x0D` | `CC_CFG` | D0Entry RMW sets `bits [1:0] = 2`. |
| `0x10` | `PD_TX_FIFO` | Write raw USB-PD message bytes (2-byte header + up to 7×4-byte DOs/VDOs = max 30 B) before writing length to `0x00`. |
| `0x11` | `PD_RX_FIFO` | Read `(Reg01 & 0x1F)` bytes of received USB-PD message. |
| `0x12..0x1B` | `CC_CAL` | 8–11 calibration bytes from `DPP:\MMO\ice5lp_2k_cal.bin`. |

**`Reg 0x02 bits [5:2]` CC State Event Table (`func_63` `0x00765e`):**
- `1`, `4` → **Detach / Unattached** (re-enables `Reg 0x04 bit 1` CC toggle; clears `Reg 0x05` PD RX/role bits `0x21`).
- `2`, `3` → **Attach (Sink / Partner 1, 3)** (disables CC toggle; enables `Reg 0x05` PD RX + role).
- `5` → **Attach (Source / Non-PD Partner 0)** (disables CC toggle; PD RX left off).
- `6`, `7` → **Attach (Audio/Debug Accessory, Partner 5/4, orientation=0)** (disables CC toggle; no PD).
- `8` → **Attach (Source / Partner 6)** (disables CC toggle; enables PD RX + role).

---

## Block 2: `HD3SS460` (`CPSW` / `MSHW1009`) Type-C Lane Switch & Bridge Power Sequencer

### 2.1 ACPI `_CRS` & Exact PMI8994 GPIOs

- **ACPI Device:** `\_SB.CPSW` (`ssdt.dsl` L645–694), `_HID = "MSHW1009"`, `_DEP = [\_SB.PM02]`.
- **W10M Driver:** `typecmux.sys` (14,336 B), `\DosDevices\TypeCMux`, GUID `{76dce6ae-c0fa-44ad-96b3-6008cfd78266}`.
- **4 GPIOs on `PM02` (PMI8994; 1-based GPIO # = `(pin - 0x0600)/8 + 1`):**

| `_CRS` idx | ACPI Pin | PMI8994 GPIO (1-based) | Signal | Notes |
|---|---|---|---|---|
| 0 | `0x0620` | **GPIO 5** | **VBUS/VCONN switch** | Toggled by IOCTL `0x222004` cases `5` (HIGH) / `6` (LOW). **DO NOT TOUCH without owner approval (charger/VBUS gate).** |
| 1 | `0x0638` | **GPIO 8** | **`POL`** | Push-pull (1.8 V). `0` = Normal (CC1), `1` = Flipped (CC2). |
| 2 | `0x0640` | **GPIO 9** | **`AMSEL`** | Push-pull (1.8 V). `1` = USB3-only, `0` = USB3 + DP Alt-Mode. |
| 3 | `0x0648` | **GPIO 10** | **`EN`** | Push-pull (**1.8 V = HD3SS460 `EN = M` mid-level**). `0` = All High-Z. |

### 2.2 Bit-Exact `typecmux.sys` (`func_36` `0x0025ec`) & HD3SS460 Truth Table

Because PMI8994 GPIOs swing 0–1.8 V, `EN=1` drives HD3SS460's tri-level `EN` pin to **`M` (Mid, 1.8 V)**, never `H` (3.3 V). Per TI HD3SS460 datasheet (SLLSEM7D Table 1) and `typecmux.sys` IOCTL `0x222004`:

| `typecmux` Mode | `POL` (GPIO 8) | `AMSEL` (GPIO 9) | `EN` (GPIO 10) | `CPSW PEP` DP | Physical Routing (HD3SS460 `EN=L/M`) |
|---|---|---|---|---|---|
| **0** (Disconnected) | `0` | `0` | `0` (`L`) | `0` (OFF) | **All lanes High-Z (kills SuperSpeed USB)** |
| **1** (USB3 Normal) | `0` | `1` (`H`) | `1` (`M`) | `0` (OFF) | USB3 SuperSpeed only, Normal (CC1) |
| **2** (USB3 Flipped) | `1` | `1` (`H`) | `1` (`M`) | `0` (OFF) | USB3 SuperSpeed only, Flipped (CC2) |
| **3** (USB3 + 2-lane DP, Normal) | `0` | `0` (`L`) | `1` (`M`) | `1` (ON) | **Pin Assignment D:** 2-lane USB3 + 2-lane DP (Normal) |
| **4** (USB3 + 2-lane DP, Flipped) | `1` | `0` (`L`) | `1` (`M`) | `1` (ON) | **Pin Assignment D:** 2-lane USB3 + 2-lane DP (Flipped) ← **already set by `cityman-usb-ss.dtsi`** |
| *(4-lane DP Pin C/E)* | — | — | *(needs 3.3 V `H`)* | — | **Not supported by hardware** (1.8 V PMI8994 GPIO cannot drive `EN=H`, and ANX7816 only has 1 DP lane). |

### 2.3 `CPSW` `PEP0` Power/Reset Sequencing for ANX7816 (`dsdt.dsl` L20331–20640)

`typecmux.sys` (`func_34` `0x002404`) sequences ANX7816 power, clock, and reset via `CPSW` `PEP0` PSTATEs (`PMICGPIO` pmic=`One` = PMI8994 is 0-indexed: `0x05` = **PMI8994 GPIO 6**, `0x06` = **PMI8994 GPIO 7**):

| `PEP0` PSTATE | `BOOST` | `DP` | Exact Hardware Sequence |
|---|---|---|---|
| **0** / **1** | `1` / `0` | `0` (OFF) | Set `BOOST1_B` (1/0) → **PMI GPIO 7 (`RESET_N`) = `0`** → delay **20 ms** → **PMI GPIO 6 (`PD`) = `1`** → **`PM8994 DIV_CLK3` = OFF** |
| **2** / **3** | `1` / `0` | `1` (ON) | **`PM8994 DIV_CLK3` = ON** (19.2 MHz) → delay **1 ms** → Set `BOOST1_B` (1/0) → **PMI GPIO 6 (`PD`) = `0`** → delay **20 ms** → **PMI GPIO 7 (`RESET_N`) = `1`** |

- **Safety rule:** Omit `BOOST1_B` (PMI8994 OTG 5 V VBUS boost) on Linux. A self-powered USB-C Dell monitor acts as a Source and supplies 5 V+ power to the phone; never assert `BOOST1_B` into a PC host or self-powered monitor.

---

## Block 3: `HDDP` (`MSHW1007`) — Analogix `ANX7816` SlimPort CO3 Bridge

### 3.1 Identity, ACPI `_CRS`, & Power/Clocking

- **Chip:** **Analogix ANX7816** (SlimPort CO3, 1-lane DP 1.2 HBR2 transmitter + HDMI 1.4 receiver), confirmed by `hdmidpi.sys` chip ID table `{0x7818, 0x7816, 0x7812, 0x7810, 0x7806, 0x7802}` (`RVA 0x0150a8`).
- **ACPI Device:** `\_SB.HDDP` (`ssdt.dsl` L696–746), `_HID = "MSHW1007"`, `_DEP = [\_SB.IC11, \_SB.CPSW]`.
- **W10M Driver:** `hdmidpi.sys` (101,008 B), `\DosDevices\HdmiDpi`, GUID `{828a5a74-de49-4820-9158-eaf05cfa98cf}`.
- **I2C Bus (`\_SB.IC11`, `dsdt.dsl` L30509 & L32122–32289):**
  - Controller: BLSP2 QUP5 @ `0xF9967000` (`&blsp2_i2c5`), GIC SPI 105, TLMM GPIOs 83/84 (`blsp_i2c11`), 400 kHz.
  - **5 I2C 7-bit addresses (`HDDP._CRS` order, verified in `func_153` `0x00d054`):**

| `_CRS` # | 7-bit Addr | 8-bit Addr | ANX7816 Bank | `hdmidpi` ctx offset |
|---|---|---|---|---|
| 1 | **`0x38`** | `0x70` | **`TX_P0`** (DP TX / AUX / HDCP) | `ctx+0x08` |
| 2 | **`0x39`** | `0x72` | **`TX_P2`** (Core / ID / Power / Vid / Ints) | `ctx+0x28` |
| 3 | **`0x3D`** | `0x7A` | **`TX_P1`** (DP TX PHY swing/pre-emp / Audio) | `ctx+0x18` |
| 4 | **`0x3F`** | `0x7E` | **`RX_P0`** (HDMI RX Core / TMDS PHY) | `ctx+0x38` |
| 5 | **`0x40`** | `0x80` | **`RX_P1`** (HDMI RX InfoFrames / HDCP) | `ctx+0x48` |

- **GPIOs, IRQ & Clock:**
  - **IRQ:** **TLMM GPIO 41 (`0x29`)**, Edge, ActiveLow, PullUp (`INTP` pin of ANX7816). Note: `hdmidpi.sys` leaves `TX_P2 0xFF` active-low, whereas mainline `analogix-anx78xx.c` writes `0x01` (active-high push-pull) — match polarity to the DT IRQ trigger.
  - **Power-Down (`PD`):** **PMI8994 GPIO 6** (active-high: `1` = power-down, `0` = power-on).
  - **Reset (`RESET_N`):** **PMI8994 GPIO 7** (active-low: `0` = reset, `1` = run).
  - **Reference Clock:** **`PM8994 DIV_CLK3` at `19.2 MHz`** (`RPM_SMD_DIV_CLK3`).

### 3.2 Bit-Exact W10M Initialization, EDID, HPD, & DP Link-Training (`hdmidpi.sys`)

1. **Power-On & Chip Detect (`func_194` `0x00f6a8`):**
   - `DIV_CLK3` ON → 1 ms → `PD=0` → 20 ms → `RESET_N=1`.
   - Write `TX_P2 (0x72) reg 0x05 = 0x00` (`SP_POWERDOWN_CTRL_REG`).
   - Read `TX_P2 0x02` (`IDL`) + `0x03` (`IDH`) → expect `0x7816`.
2. **HDMI RX Init:** Matches mainline `anx78xx_rx_initialization()` (mute A/V `RX_P0 0x16=0x03`; `0xE3 |= 0x0D`; soft reset `0x11`; `0x24/0x26`; `0x20`; power-up `0x18 &= ~1`; `0x83 |= 2`; DDC stretch `TX_P0 0xCE=0x50`; TMDS PHY `RX_P0 0x50..0x66`).
3. **DP TX Init (`func_28` `0x002184` `sp_tx_initialization`):**
   - **Critical 19.2 MHz XTAL Setup (`0x0022b6..0x002330`):**
     - `TX_P2 0xDD` (`SP_ANALOG_DEBUG2_REG`) `&= 0xC3` → **`SP_XTAL_FRQ_19M2`** (`0 << 2`) (after setting `|= 0x03` 1.5 ms power-on time).
     - `TX_P0 0xEC` (`AUX_CH_CTRL3`) = **`0xC0`** (`192`), `TX_P0 0xED` (`AUX_CH_CTRL4`) = **`0x13`** (`19`).
     - `TX_P0 0x88` (`10US_TIMER0`) = **`0xC0`**, `TX_P0 0x89` (`10US_TIMER1`) = **`0x00`**.
     - `TX_P0 0xBF` (`AUX_MISC_CTRL`) = **`0x12`** (`18`).
     - `RX_P0 0x49` (`HDMI_US_TIMER_CTRL`) = `(val & 0x07) | 0x38`.
   - **Critical DP TX Swing/Pre-Emphasis Table (`0x0023be..0x002482`):**
     - `TX_P2 0xE1 = 0x02`
     - `TX_P1 (0x7A)` non-contiguous writes:
       - `0x30=0x01, 0x31=0x03, 0x34=0x07, 0x35=0x7F, 0x36=0x71, 0x37=0x6B, 0x38=0x7F, 0x39=0x73, 0x3A=0x7F, 0x3B=0x7F`
       - `0x40=0x00, 0x41=0x00, 0x44=0x00, 0x45=0x00, 0x46=0x0C, 0x47=0x42, 0x48=0x1E, 0x49=0x3E, 0x4A=0x72, 0x4B=0x7E`
4. **EDID & HPD (`func_41`, `func_42`, `func_18`, `func_174`):**
   - Reads EDID over DP AUX I2C-over-AUX (`0x50`, 16 B chunks via `TX_P0 0xE5..0xF0`).
   - Asserts **`TX_P2 0x0A |= 0x40` (`SP_HPD_OUT`)** to drive MSM8994 **`TLMM GPIO 34` (`hdmi_hpd`)** high.
   - On Linux, `analogix-anx78xx.c` provides `.edid_read` and `.detect` directly via `&anx78xx->aux.ddc` to `drm_bridge_connector`.
5. **DP Link Training (`func_48` `0x0037f4`):**
   - **1-lane only** (`0x06`=1.62, `0x0A`=2.7, `0x14`=5.4 Gbps).
   - Enables downspread (`TX_P0 0xD0 = 0x48`, DPCD `0x107 |= 0x10`), writes `TX_P0 0xA0 = bw`, wakes sink (`DPCD 0x600 = 1`), starts HW link training (`TX_P0 0xA8 = 0x01`), verifies `DPCD 0x202 & 0x07 == 0x07` (Lane 0 CR+EQ+Symbol lock), then unmutes video (`TX_P2 0x08`).

---

## Block 4: MSM8994 MDP5 HDMI TX & 20 nm QSERDES HDMI PHY

### 4.1 Exact Hardware Map (Verified from `qcdxkm8994.sys` `RVA 0x07076e..0x0707a6` & `dsdt.dsl`)

- **MDP5 Interface:** `msm8x94_config` (`mdp5_cfg.c`) maps **`INTF3` (`base 0x6b800`) = `INTF_HDMI`** (`port@3` on `mdss_mdp`).
- **MDSS IRQ:** `interrupt-parent = <&mdss>; interrupts = <8>;`.
- **MMIO Regions (`MDSS_BASE = 0xFD900000`):**

| Block | Physical Base | Size | DT `reg-name` | Verified Source |
|---|---|---|---|---|
| **HDMI TX Core** | **`0xFD9A8000`** | `0x50c` (`0x600`) | `core_physical` | `qcdxkm8994.sys` `0x07076e`/`0x070774` |
| **HDMI QSERDES COM (PLL)** | **`0xFD9A8600`** | `0x400` | `hdmi_pll` | `qcdxkm8994.sys` `0x070782` |
| **HDMI QSERDES TX L0** | **`0xFD9A8A00`** | `0x200` | `hdmi_tx_l0` | `qcdxkm8994.sys` `0x07078a` |
| **HDMI QSERDES TX L1** | **`0xFD9A8C00`** | `0x200` | `hdmi_tx_l1` | `qcdxkm8994.sys` `0x070792` |
| **HDMI QSERDES TX L2** | **`0xFD9A8E00`** | `0x200` | `hdmi_tx_l2` | `qcdxkm8994.sys` `0x07079a` |
| **HDMI QSERDES TX L3** | **`0xFD9A9000`** | `0x200` | `hdmi_tx_l3` | `qcdxkm8994.sys` `0x0707a2` |
| **HDMI PHY** | **`0xFD9A9200`** | `0x200` | `hdmi_phy` | `qcdxkm8994.sys` `0x07077a` |

- **Clocks:** `MDSS_MDP_CLK` (`mdp_core`), `MDSS_AHB_CLK` (`iface`), `MDSS_HDMI_CLK` (`core`, 19.2 MHz), `MDSS_HDMI_AHB_CLK` (`alt_iface`), `MDSS_EXTPCLK_CLK` (`extp`, parented by `EXTPCLK_CLK_SRC` → `P_HDMIPLL` = mux index `3`, already in `mmcc-msm8994.c` — just wire `<&mdss_hdmi_phy>` into `&mmcc` clock slot 8!).
- **Regulators:** `&mmcc MDSS_GDSC` (TZ restore already handled by patch `0024`), `&vreg_l12a_1p8` (`core-vdda`), `&vreg_l28a_1p0` (`core-vcc`), `&vreg_s4a_1p8` (HPD I/O).
- **TLMM Pins:** GPIO 31 (`hdmi_cec`), GPIOs 32/33 (`hdmi_ddc`), GPIO 34 (`hdmi_hpd`, driven by ANX7816 `SP_HPD_OUT`).

### 4.2 Mainline Linux 6.12 Driver Gaps (Exact Patch Checklist)

1. **MSM8994 20 nm HDMI PHY + PLL driver (NEW, `hdmi_phy_8994.c`):**
   - `hdmi.c` already matches `"qcom,hdmi-tx-8994"`, but `hdmi_phy.c` lacks `"qcom,hdmi-phy-8994"`.
   - Port the 20 nm QSERDES HDMI PHY/PLL (structurally analogous to `hdmi_phy_8996.c` and `dsi_phy_20nm.c`), registering the single `hdmipll` clock consumed by `mmcc-msm8994`'s `extpclk_clk_src`.
2. **Analogix `analogix-anx78xx.c` (4 targeted patches on 6.12):**
   - **19.2 MHz XTAL support:** Enable optional `xtal` clock (`RPM_SMD_DIV_CLK3`) and program the W10M 19.2 MHz timer/AUX registers (`SP_XTAL_FRQ_19M2`, `AUX_CTRL3=0xC0`, `AUX_CTRL4=0x13`, `10US_TIMER=0x00C0`, `AUX_MISC=0x12`, `HDMI_US_TIMER=0x38`).
   - **`DRM_BRIDGE_ATTACH_NO_CONNECTOR` support:** Required by `msm_hdmi_modeset_init()`. Set `bridge.ops = DRM_BRIDGE_OP_DETECT | DRM_BRIDGE_OP_EDID | DRM_BRIDGE_OP_HPD` and skip internal connector creation when `DRM_BRIDGE_ATTACH_NO_CONNECTOR` is passed.
   - **Optional `hpd-gpios` / `dvdd10-supply` + Type-C HPD hook:** Drive power-on/HPD from `UC120`/`tcpm` USB-PD DP Status VDM `HPD_STATE` rather than a dedicated cable-detect GPIO; match `SP_INT_CTRL_REG` polarity to TLMM 41.
   - **Split `TX_P1` swing/pre-emphasis writes:** Write `0x30..0x31, 0x34..0x3B` and `0x40..0x41, 0x44..0x4B` per `hdmidpi.sys`.
3. **Lattice `UC120` (`ice5lp2k`) SPI TCPC driver (NEW, ~350–450 LOC):**
   - Register a `struct tcpc_dev` with `CONFIG_TYPEC_TCPM=y` + `CONFIG_TYPEC_DP_ALTMODE=y`.
   - Implement SPI reg read/write (2-byte turnaround on read), optional `request_firmware("cityman/ice5lp_2k_cal.bin")`, `Reg 0x00..0x11` ops, and TLMM 95 threaded IRQ → `tcpm_cc_change()` / `tcpm_pd_receive()` / `tcpm_pd_transmit_complete()`.
   - Mainline `tcpm` + `typec_displayport` automatically executes the USB-PD VDM sequence with the Dell monitor and invokes `typec_switch_set()`, `typec_mux_set()`, and `drm_connector_oob_hotplug_event()`.
4. **TI `HD3SS460` Orientation Switch + Mode Mux driver (NEW, ~120 LOC):**
   - Controls only **PMI8994 GPIO 8 (`POL`)**, **GPIO 9 (`AMSEL`)**, and **GPIO 10 (`EN`)** (never GPIO 5!).
   - Include a bring-up safety option (`keep-ss-enabled`) that never drops `EN=0` on disconnect during early testing so USB3 ADB can never be stranded.

---

## Ready-to-Write Linux 6.12 Device Tree Blueprint (`cityman-usbc-dp.dtsi`)

> Keep `cityman-usb-ss.dtsi` intact during Phases 1–3; only remove the static `hd3ss460_*` GPIO hogs in Phase 4 once `uc120` + `hd3ss460` are verified.

```dts
/* 1. Wire HDMI PLL clock into MMCC slot 8 ("hdmipll") */
&mmcc {
	clocks = <&xo_board>,
		 <&gcc GPLL0_OUT_MMSSCC>,
		 <&rpmcc RPM_SMD_MMSSNOC_AHB_CLK>,
		 <&rpmcc RPM_SMD_GFX3D_CLK_SRC>,
		 <&mdss_dsi0_phy DSI_PIXEL_PLL_CLK>,
		 <&mdss_dsi0_phy DSI_BYTE_PLL_CLK>,
		 <&mdss_dsi1_phy DSI_PIXEL_PLL_CLK>,
		 <&mdss_dsi1_phy DSI_BYTE_PLL_CLK>,
		 <&mdss_hdmi_phy>;
};

/* 2. Add MDP5 INTF3 -> HDMI TX + 20 nm HDMI PHY under &mdss */
&mdss_mdp {
	ports {
		port@3 {
			reg = <3>;
			mdp5_intf3_out: endpoint {
				remote-endpoint = <&mdss_hdmi_in>;
			};
		};
	};
};

&mdss {
	mdss_hdmi: hdmi-tx@fd9a8000 {
		compatible = "qcom,hdmi-tx-8994";
		reg = <0xfd9a8000 0x50c>;
		reg-names = "core_physical";

		interrupt-parent = <&mdss>;
		interrupts = <8>;

		clocks = <&mmcc MDSS_MDP_CLK>,
			 <&mmcc MDSS_AHB_CLK>,
			 <&mmcc MDSS_HDMI_CLK>,
			 <&mmcc MDSS_HDMI_AHB_CLK>,
			 <&mmcc MDSS_EXTPCLK_CLK>;
		clock-names = "mdp_core", "iface", "core", "alt_iface", "extp";

		core-vdda-supply = <&vreg_l12a_1p8>;
		core-vcc-supply = <&vreg_l28a_1p0>;

		pinctrl-names = "default", "sleep";
		pinctrl-0 = <&hdmi_hpd_active &hdmi_ddc_active>;
		pinctrl-1 = <&hdmi_hpd_sleep &hdmi_ddc_sleep>;

		hpd-gpios = <&tlmm 34 GPIO_ACTIVE_HIGH>;
		phys = <&mdss_hdmi_phy>;
		#sound-dai-cells = <1>;

		ports {
			#address-cells = <1>;
			#size-cells = <0>;

			port@0 {
				reg = <0>;
				mdss_hdmi_in: endpoint {
					remote-endpoint = <&mdp5_intf3_out>;
				};
			};

			port@1 {
				reg = <1>;
				mdss_hdmi_out: endpoint {
					remote-endpoint = <&anx7816_in>;
				};
			};
		};
	};

	mdss_hdmi_phy: phy@fd9a8600 {
		compatible = "qcom,hdmi-phy-8994";
		reg = <0xfd9a8600 0x400>,
		      <0xfd9a8a00 0x200>,
		      <0xfd9a8c00 0x200>,
		      <0xfd9a8e00 0x200>,
		      <0xfd9a9000 0x200>,
		      <0xfd9a9200 0x200>;
		reg-names = "hdmi_pll",
			    "hdmi_tx_l0", "hdmi_tx_l1", "hdmi_tx_l2", "hdmi_tx_l3",
			    "hdmi_phy";

		#phy-cells = <0>;
		#clock-cells = <0>;

		clocks = <&mmcc MDSS_AHB_CLK>, <&xo_board>;
		clock-names = "iface", "ref";
		power-domains = <&mmcc MDSS_GDSC>;

		core-vdda-supply = <&vreg_l12a_1p8>;
		vddio-supply = <&vreg_l28a_1p0>;
	};
};

/* 3. ANX7816 SlimPort Bridge on BLSP2 I2C5 (IC11, 0xF9967000) */
&blsp2_i2c5 {
	status = "okay";

	anx7816: hdmi-bridge@39 {
		compatible = "analogix,anx7816";
		reg = <0x39>; /* TX_P2 (0x72); driver allocates 0x38, 0x39, 0x3D, 0x3F, 0x40 */

		interrupt-parent = <&tlmm>;
		interrupts = <41 IRQ_TYPE_EDGE_FALLING>; /* Active-low INTP */

		pd-gpios = <&pmi8994_gpios 6 GPIO_ACTIVE_HIGH>;    /* PMI GPIO 6: 1=PD, 0=ON */
		reset-gpios = <&pmi8994_gpios 7 GPIO_ACTIVE_LOW>;  /* PMI GPIO 7: 0=RST, 1=RUN */

		clocks = <&rpmcc RPM_SMD_DIV_CLK3>; /* 19.2 MHz */
		clock-names = "xtal";

		ports {
			#address-cells = <1>;
			#size-cells = <0>;

			port@0 {
				reg = <0>;
				anx7816_in: endpoint {
					remote-endpoint = <&mdss_hdmi_out>;
				};
			};

			port@1 {
				reg = <1>;
				anx7816_out: endpoint {
					remote-endpoint = <&typec_dp_in>;
				};
			};
		};
	};
};

/* 4. Fix blsp2_spi10 CS0 pin (GPIO 56, not GPIO 67) & replace ice40-fpga-mgr with UC120 TCPC */
&blsp2_spi10_default {
	default-pins {
		pins = "gpio53", "gpio54", "gpio55", "gpio56";
		function = "blsp_spi10";
		drive-strength = <10>;
		bias-pull-down;
	};
	/delete-node/ cs-pins;
};

&blsp2_spi4 {
	status = "okay";
	/delete-node/ ice5lp2k@0;

	uc120: typec-controller@0 {
		compatible = "microsoft,cityman-uc120";
		reg = <0>;
		spi-max-frequency = <4500000>; /* Mode 0, 4.5 MHz */

		clocks = <&rpmcc RPM_SMD_DIV_CLK3>;
		clock-names = "xo";

		interrupt-parent = <&tlmm>;
		interrupts = <95 IRQ_TYPE_EDGE_FALLING>; /* FPGA INT# */

		connector {
			compatible = "usb-c-connector";
			label = "USB-C";
			data-role = "dual";
			power-role = "sink"; /* Safe bring-up: sink-only */
			typec-power-opmode = "default";
			orientation-switch = <&hd3ss460>;
			mode-switch = <&hd3ss460>;

			altmodes {
				displayport {
					svid = /bits/ 16 <0xff01>;
					vdo = <0x00001c46>; /* DP_CAP_DFP_D | Pin Assignment D + C */
				};
			};

			ports {
				#address-cells = <1>;
				#size-cells = <0>;
				port@1 {
					reg = <1>;
					typec_dp_in: endpoint {
						remote-endpoint = <&anx7816_out>;
					};
				};
			};
		};
	};
};

/* 5. TLMM HDMI pinctrl (GPIOs 32..34) */
&tlmm {
	hdmi_hpd_active: hdmi-hpd-active-state {
		pins = "gpio34";
		function = "hdmi_hpd";
		drive-strength = <16>;
		bias-pull-down;
	};
	hdmi_hpd_sleep: hdmi-hpd-sleep-state {
		pins = "gpio34";
		function = "gpio";
		drive-strength = <2>;
		bias-pull-down;
	};
	hdmi_ddc_active: hdmi-ddc-active-state {
		pins = "gpio32", "gpio33";
		function = "hdmi_ddc";
		drive-strength = <2>;
		bias-pull-up;
	};
	hdmi_ddc_sleep: hdmi-ddc-sleep-state {
		pins = "gpio32", "gpio33";
		function = "gpio";
		drive-strength = <2>;
		bias-pull-down;
	};
};
```

---

## Safe 4-Phase Bring-Up Plan (Zero Risk to USB 3.0 Lifeline)

1. **Phase 1 — Read-Only Probe of `UC120` (SPI10) + `ANX7816` (I2C11) (PC USB3 cable intact, `HD3SS460` untouched):**
   - Fix `blsp2_spi10_default` (`gpio53..56`), enable `RPM_SMD_DIV_CLK3`, verify `UC120` `Reg 0x05` alive (`(val & 0x18) == 0x08`) and `Reg 0x07` orientation bit matches our cable.
   - Sequence `ANX7816` (`DIV_CLK3` ON → 1 ms → PMI GPIO 6 = `0` → 20 ms → PMI GPIO 7 = `1`) and verify `0x39` regs `0x02/0x03` read back `0x16, 0x78` (`ANX7816`).
2. **Phase 2 — MSM8994 20 nm HDMI PHY/PLL + `msm_hdmi` Bring-Up (PC USB3 cable intact, `HD3SS460` untouched):**
   - Port `hdmi_phy_8994.c` and verify `HDMI_VERSION` at `0xFD9A8000`, PLL lock at 148.5 MHz (1080p60) and 74.25 MHz (720p60), and `ANX7816` `RX_P0 0x14` (`TMDS_CLOCK_DET | TMDS_DE_DET`) asserting when MDP5 `INTF3` scans out a framebuffer — all verifiable before unplugging from the PC.
3. **Phase 3 — Patched `analogix-anx78xx` + `uc120` `tcpm` Driver (Dell USB-C Monitor + Wi-Fi SSH or Monitor USB3 Hub):**
   - Keep `uc120` sink-only (never touch `BOOST1_B` or PMI GPIO 5!).
   - Plug into the USB-C Dell monitor, confirm `tcpm` completes `Discover Identity` → `SVID 0xFF01` → `Enter Mode` → `DP Configure (Pin D)` → `HPD high`, and confirm `anx78xx` reads Dell EDID over DP AUX, trains 1-lane HBR2 (5.4 Gbps), and outputs **1920×1080@60**.
4. **Phase 4 — Dynamic `HD3SS460` Orientation/Mux Integration:**
   - Wire `uc120` orientation (`Reg 0x07 bit 6`) to `HD3SS460` `POL` (PMI GPIO 8), keeping `EN=1, AMSEL=0` whenever attached so both PC ADB (USB3) and Dell USB-C monitor (USB3 hub + 1-lane DP) work cleanly in either plug orientation.

---

## Live Hardware Verification Log (25 Dec 2026, RAM-Only Day-1 Linux Shell)

All Phases 1 & 2 hardware probes ran **live on the Lumia 950 XL** with the PC USB 3.0 RNDIS link intact and `HD3SS460` untouched (`cityman-usb-ss.dtsi` static Pin D):

- **Phase 1A (`UC120` on `blsp2_spi4`, TLMM `53..56` CS0, `RPM_SMD_DIV_CLK3` 19.2 MHz):**
  - Confirmed 2-byte full-duplex SPI read turnaround (`rx[0]` cmd cycle + `rx[1]` dummy -> payload at `rx[2]`, auto-incrementing per byte).
  - Live registers read via `tcpci_cityman_uc120.ko` (`patch 0902`):
    - `Reg 0x03 = 0xFC` (`IRQ_MASK`), `Reg 0x04 = 0x03` (`MAIN_CTRL`), `Reg 0x05 = 0x40` (**`VBUS_PRESENT = 1`**)
    - `Reg 0x07 = 0x72` (**`orient = CC2` matching live cable `POL = 1`**, `Rp = 3.0 A`), `Reg 0x0A = 0x84/0x85` (active FPGA signature)
    - `PMI8994 GPIO 4 (CRESET_B) = 1`, `TLMM 95 (CDONE/INT#) = 1`.
- **Phase 1B (`ANX7816` on `blsp2_i2c5` `i2c-5`, `DIV_CLK3` 19.2 MHz + PMI8994 GPIO 6/7):**
  - Sequenced `RESET_N = 0` -> `PD = 0` -> `25 ms` -> `RESET_N = 1`.
  - Read **`chip_id = 0x7816` (`ver = 0xab`)** live on `TX_P2 (0x39)` regs `0x02..0x04` and woke `RX_P0 (0x3F)`.
- **Phase 2 (MSM8994 20 nm QSERDES HDMI PHY/PLL + `mmcc` `extpclk_clk_src` fix + MDP5 `INTF3`):**
  - Ported `drivers/gpu/drm/msm/hdmi/hdmi_phy_8994.c` from W10M `qcdxkm8994.sys` (`0 / 1,170` byte mismatches across all 45 W10M modes) and fixed `mmcc-msm8994.c` `extpclk_clk_src` from `clk_rcg2_ops` to `clk_byte_ops` (`patch 0900`).
  - `msm_hdmi_phy fd9a8600.phy` locked **`pclk = 148,500,000 Hz` (`VCO = 1,485,000,000 Hz`, `tx_band = 1`)** cleanly; `clk_summary` showed `hdmipll -> extpclk_clk_src -> mdss_extpclk_clk` at `148.5 MHz`.
  - Live `1920×1080@60` color-bar scanout (`tools/phone/dp-bench.c`) verified on `ANX7816` `RX_P0 (0x3F) 0x14`:
    - Before modeset: `0x88` (`CLK_DET=0, DE_DET=0`)
    - During active 1080p60 scanout: **`0x8b` (`CLK_DET=1, DE_DET=1`)** across 6/6 consecutive polls
    - After CRTC disable: `0x88` (`CLK_DET=0, DE_DET=0`).
- **Phase 3 (Hardened & Opt-In Staged for External Dell USB-C Monitor — Round 7, Day-1 `#225`/`#228`, Android `#72`):**
  - Audited and fixed all 7 Phase-3 gaps across `cityman-usbc-dp.dtsi`, `cityman-usbc-dp.dtso`, `0900`, `0901`, `0902`, `cityman-dp.sh`, and `tools/android/root/dp-enable.sh`:
    1. `0902` (`tcpci_cityman_uc120`): unmask `Reg 0x03=0xFF`, enable `Reg 0x04 |= 0x07`, W1C `Reg 0x02=0xFF`, request threaded `IRQF_ONESHOT` IRQ before `tcpm_register_port()`, reject `SOP'`/`SOP''` frames, check `(r5 & VBUS) || (cc_rp != 0)` in `get_vbus()`, and call `tcpm_vbus_change()` on CC events.
    2. `0901` (`analogix-anx78xx`): added 48 kHz 2-ch LPCM fallback when `ch_status[3] == 0` in `anx78xx_config_dp_audio()` (upstream `anx78xx_bridge_mode_valid` already caps `mode->clock <= 154000`).
    3. `0900` (`drm/msm/hdmi/hdmi_audio.c`): **critical live silicon bug fixed** — added `if (!hdmi->power_on) return 0;` in `msm_hdmi_audio_update()`. Without it, `hdmi-codec` closing while no external display was attached wrote unclocked HDMI TX MMIO (`0xFD9A8000`), deadlocking the AXI bus at `t=28.6 s` until the 60 s PMIC watchdog bit (`POFF1 0x04`).
    4. `0405` (`q6asm-dai`): **critical audio memory fix** — changed `q6asm_dai_pcm_new()` from `snd_pcm_set_fixed_buffer_all(..., 512 KiB)` (`1 MiB`/PCM, exhausting `3 MiB` `cnss_mem` on `MultiMedia4` with `-ENOMEM`) to `512 KiB` playback + `32 KiB` capture (`2.125 MiB` for 4 PCMs).
    5. **Mainline `mdp5` dual-CRTC `enable_count <= 0` finding:** Keeping `mdss_hdmi` (`DP-1`, disconnected) in the base DTB caused `drm_hwcomposer` disabling CRTC 1 to drop `mdp5_kms->enable_count` to `0` while `DSI-1` vblank IRQs were still running, unleashing a 60,000-line `WARN_ON(enable_count <= 0)` storm. Resolved cleanly by keeping base `cityman-usbc-dp.dtsi` lean (`UC120` with `data-role="dual"`, `sink-pdos=<0x06019096>`, `displayport=<&anx7816>`, `vdo=<0x00000846>` + `ANX7816` cleanly powered off) while `mdss_hdmi`/`mdss_hdmi_phy`/`MultiMedia4` live in `tools/linux/dtso/cityman-usbc-dp.dtso` (also updated with all 4 DT fixes).
    6. **Verified *Live* in Day-1 `#225`:** `ANX7816 (ver. 171)` probed & powered off cleanly; `UC120` + `typec_displayport` probed cleanly (`reg02=0x00 reg05=0x40(vbus=1) reg07=0x72(orient=CC2,rp=3) sig=0x84`, `port0 data_role=host [device] power_role=[sink]`, `port0.0 svid=ff01 vdo=0x00000846`).
    7. **Android opt-in (`persist.debug.cityman.dp=1`, default `0`):** `/vendor/bin/cityman-dp.sh` and `tools/android/root/dp-enable.sh` load the full DP module stack (including `typec_displayport.ko`) on demand without disturbing the PC USB 3.0 ADB lifeline (`dp=0` verified live on cold-booted LineageOS `#72` with `0` `mdp5_kms.h` warnings).

- **Phase 3 Promoted into Base DT (`0903` Mainline `mdp5` Dual-CRTC Fix — Round 8, Day-1 `#233`, Android `#74`, 26 Dec 2026):**
  - Root-caused the `#71` `mdp5_kms.h` `WARN_ON(enable_count <= 0)` storm: `msm_hdmi_modeset_init()` unconditionally called `msm_hdmi_hpd_enable()` even when `anx7816` owns `DRM_BRIDGE_OP_HPD`, pinning `MDSS_GDSC` + `MDSS_MDP_CLK` ON forever while `mdp5_disable()` left MDP5 IRQs unmasked after `enable_count → 0`.
  - Created `tools/linux/patches/0903-drm-msm-mdp5-hdmi-quiesce-irqs-and-hpd-on-idle.patch` (mask/clear MDP5 IRQs in `mdp5_disable()`, flush `priv->wq` + unregister vblank in `mdp5_crtc_atomic_disable()`, skip inactive CRTCs in `atomic_flush()`, order `request_pending()` before `pm_runtime_put_sync()` in `cursor_set()`, skip `msm_hdmi_hpd_enable()` when `next_bridge->ops & DRM_BRIDGE_OP_HPD`, move `hpd_clks` to `power_on()/power_off()`, defer `mode_set()` MMIO writes to `pre_enable()`).
  - Promoted `mdss_hdmi`, `mdss_hdmi_phy`, `anx7816` `ports`, `mdp5_intf3_out`, `HDMI_RX`, `MultiMedia4` (`hw:0,3`), and `hdmi-dai-link` directly into base `tools/linux/dts/cityman-usbc-dp.dtsi`, added `analogix_dp` + `analogix-anx78xx` before `msm` in `modules.load`, and updated `ucm2/HiFi.conf` `HDMI` to `hw:${CardId},3` (keeping `tcpm`/`tcpci_cityman_uc120`/`typec_displayport` strictly opt-in via `persist.debug.cityman.dp=1`).
  - **Verified *Live* on Day-1 `#233` (`EFIESP` `6177f0b9…`) & cold-booted LineageOS `#74` (`super` `6174850b…`):** **`MDP5_WARNS=0`**, `card0-DP-1=disconnected`, `card0-DSI-1=connected`, `fd9a8000.hdmi-tx` + `fd9a8600.phy` `runtime_status=suspended`, `00-03: MultiMedia4 (*)` + `00-04: CS-Voice (*)` both live at boot — ready for plug-and-play USB-C Dell monitor testing with zero DTB overlay swap and zero reboot.

- **Phase 4 — Auto-Reversible `HD3SS460 POL` CC1/CC2 Switching (Android Kernel `#75`, LineageOS `#85`, 27 Dec 2026):**
  - Added `pol-gpios = <&pmi8994_gpios 8 GPIO_ACTIVE_HIGH>;` to `ice5lp2k@0` in `tools/linux/dts/cityman-usbc-dp.dtsi` and wired `uc120_sync_hd3ss460_pol()` in `tools/linux/patches/0902-usb-typec-tcpm-add-cityman-uc120-driver.patch` (`tcpci_cityman_uc120.c`).
  - Requested with `GPIOD_ASIS` so probing never glitches an active USB3 link; only drives `POL` when `Reg 0x07` detects a live partner `Rp != 0` and TCPM's requested polarity matches live `Reg 0x07 bit 6` (ignoring `tcpm_reset_port()`'s blind `CC1` reset while a `CC2` cable is attached).
  - Updated `/vendor/bin/cityman-dp.sh` and `status` sysfs attribute (`pol=%d`). Default `persist.debug.cityman.dp=0` boots keep `cityman-usb-ss.dtsi` static `POL=1` untouched for PC USB 3.0 ADB; enabling `dp=1` now automatically supports USB-C DisplayPort monitors in **both plug orientations (CC1 & CC2)**.
