# The Board: Hardware Matrix for Microsoft Lumia 950 XL (`cityman`)

One row per hardware block: chip, bus/address, pins/IRQ, Windows `PEP0` power votes, Windows 10 Mobile driver/firmware, Linux driver, upstream DT status, and live readings on **this** phone.

**Source-of-truth hierarchy (never mix guesses with measurements):**
- **Pre-arrival:** public specs/community docs only — treat as unverified until replaced.
- **ACPI:** decompiled `DSDT` / `SSDT` extracted from this phone's `PLAT` partition (`dumps/acpi/`, gitignored).
- **Windows:** `SYSTEM` / `SOFTWARE` registry hives and driver/firmware inventory from `MainOS` (`dumps/w10m/`, gitignored).
- **Live:** measured directly on this phone under mainline Linux (`docs/log.md`). **Only this column is proof from the phone itself.**

No proprietary Windows/Qualcomm/OEM binaries or device identifiers go into this file.

---

## Buses (Populate from ACPI `DSDT` + Live Linux)

| Bus | MMIO Base | Pins (SDA, SCL) | Upstream DT | Linux | Devices on Bus |
|---|---|---|---|---|---|
| I2C / BLSP | TBD | TBD | TBD | TBD | Populate from `DSDT` after Step 4 |
| SPMI | TBD | (none) | TBD | TBD | PM8994 + PMI8994 (verify SIDs from ACPI/DT) |
| CCI | TBD | TBD | TBD | TBD | Camera sensors, OIS/AF, flash IC (verify from ACPI) |
| SLIMbus | TBD | TBD | TBD | TBD | Audio codec (verify from ACPI) |

---

## Subsystems (Populate from ACPI + W10M Dump + Live Linux)

| Block | Chip | Bus / Addr | Pins, IRQ | Windows PEP0 Votes | Windows 10 Mobile Driver / FW | Linux Mainline Driver | Upstream DT | Live on This Phone |
|---|---|---|---|---|---|---|---|---|
| SoC | Qualcomm **MSM8994** (Snapdragon 810, 4× A57 + 4× A53, `arm64`) | — | — | — | — | `msm8994` | `qcom,msm8994` | TBD |
| Primary PMIC | Qualcomm **PM8994** (pre-arrival) | SPMI (TBD) | — | — | TBD | `spmi-pmic-arb`, `qcom_spmi-*` | TBD | TBD |
| Secondary PMIC | Qualcomm **PMI8994** (pre-arrival) | SPMI (TBD) | — | — | TBD | TBD | TBD | TBD |
| Charger | PMI8994 SMBCHG? (pre-arrival; **owner OK required before any write**) | SPMI (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Fuel gauge | PMI8994 FG? (pre-arrival) | SPMI (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Wireless charging | Qi receiver (TBD) | TBD | TBD | TBD | TBD | TBD | TBD | TBD |
| USB-C / role / PD | DWC3 + USB-C controller (TBD) | TBD | TBD | TBD | TBD | `dwc3-qcom` + TBD | TBD | TBD |
| Display panel | 5.7" 1440×2560 AMOLED (panel IC TBD) | MDSS / DSI | TBD | TBD | TBD | `simpledrm` → `msm` MDP5/DSI | TBD | TBD |
| GPU | Qualcomm **Adreno 430** (pre-arrival) | TBD | — | — | TBD | `msm` + Mesa `freedreno` (`a4xx`) | TBD | TBD |
| Touch | TBD (verify IC & startup delay) | I2C (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Keys | Power, Vol Up/Down, two-stage camera key | GPIOs / PMIC | TBD | TBD | TBD | `gpio-keys`, `pm8941-pwrkey` | TBD | TBD |
| Vibration / haptics | TBD (PMI8994 haptics?) | TBD | TBD | TBD | TBD | TBD | TBD | TBD |
| IMU (accel + gyro) | TBD | I2C / ADSP | TBD | TBD | TBD | TBD | TBD | TBD |
| Magnetometer | TBD | I2C (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Light + proximity | TBD | I2C (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Barometer / other sensors | TBD | TBD | TBD | TBD | TBD | TBD | TBD | TBD |
| NFC | TBD | I2C (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Wi-Fi & Bluetooth | QCA6174? (pre-arrival — verify PCIe/SDIO/WCNSS from ACPI) | TBD | TBD | TBD | TBD | `ath10k` / `hci_qca`? (verify) | TBD | TBD |
| Audio codec | WCD9330? (pre-arrival) | SLIMbus (TBD) | TBD | TBD | TBD | TBD | TBD | TBD |
| Rear camera (20 MP) | TBD (SMIA++ / PureView + OIS) | CSI / CCI | TBD | TBD | TBD | `i2c-qcom-cci`, `qcom-camss` | TBD | TBD |
| Front camera (5 MP) | TBD | CSI / CCI | TBD | TBD | TBD | TBD | TBD | TBD |
| Rear triple-LED flash | TBD (PMI8994 or discrete I2C — verify registry & ACPI!) | TBD | TBD | TBD | TBD | TBD | TBD | TBD |
| Iris scanner (IR cam + LED) | TBD | TBD | TBD | TBD | TBD | TBD | TBD | TBD |
| Modem & GPS | MSM8994 MSS | PIL / SMD | — | TBD | TBD | `qcom_q6v5_mss` | TBD | TBD |
| eMMC | 32 GB eMMC (vendor/part TBD) | SDC1 | — | TBD | — | `sdhci-msm` | TBD | TBD |
| microSD | microSD slot | SDC2 | TBD | TBD | — | `sdhci-msm` | TBD | TBD |
