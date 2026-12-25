# Cellular / RIL Architecture Blueprint (`#18`, MSM8994)

This document captures the verified modem QMI topology, the Stage-1 & Stage-2 LineageOS 24.0 AIDL `IRadio` V4 HAL (`android.hardware.radio-service.cityman`), and the MSM8994 kernel data-plane (`IPA v2.5` vs `BAM-DMUX`) readiness audit for the Microsoft Lumia 950 XL (`cityman`).

> [!IMPORTANT]
> **Hard safety & power gates:**
> - `MODEM_FS1` / `MODEM_FS2` / `MODEM_FSG` remain **read-only forever** (`cityman-rmtfs -o /dev/efs` operates strictly on RAM-only EFS images).
> - Modem boot stays **opt-in** (`persist.debug.cityman.modem=0` by default) until cellular RIL + modem idle power collapse are verified not to regress standby battery draw.
> - **Strict privacy:** IMEI, IMSI, and ICCID are kept strictly in RAM and handed only to Android `TelephonyManager` over Binder — they are **never** logged to `logcat`, `dmesg`, or any file.

## 1. Verified Live Modem QMI Surfaces

When the Hexagon MSS DSP is booted in safe RAM-only EFS mode (`cityman-modem.sh start`), the kernel exposes two independent transport surfaces:

| Transport | Device / Socket | Live Verified Services | Primary Consumer |
|---|---|---|---|
| **QRTR over SMD** | `AF_QIPCRTR` | `QMI_LOC` (svc `16`, v2) | `android.hardware.gnss-service.cityman` (live GPS/GNSS) |
| **QMUX over SMD** | `/dev/wwan0qmi0` (`rpmsg_wwan_ctrl`) | `CTL` (`0`), `WDS` (`1`), `DMS` (`2`), `NAS` (`3`), `UIM` (`11`), `WMS` (`5`), `VOICE` (`9`), `WDA` (`26`), `DPM` (`47`) | `android.hardware.radio-service.cityman` (`IRadio` V4) |

## 2. LineageOS 24.0 AIDL `IRadio` V4 HAL (`android/device/microsoft/cityman/radio/`)

`hardware/interfaces/compatibility_matrices/compatibility_matrix.202604.xml` requires AIDL `android.hardware.radio.*` versions **3–5**. Our vendor HAL builds on AOSP `hardware/interfaces/radio/aidl/minradio/libminradio` (AIDL V4) and serves `IRadioConfig`, `IRadioModem`, `IRadioSim`, `IRadioNetwork`, and `IRadioData` over `slot1`.

### Implemented Capabilities (Stage 1 + Stage 2)
- **Zero-wakeup standby:** Watches `vendor.cityman.modem.ready` via Bionic `__system_property_wait` futex (`0%` CPU, zero wakeups when `persist.debug.cityman.modem=0`).
- **DMS (`svc 2`):** Baseband revision (`0x0023`), private IMEI/SVN (`0x0025`, never logged), operating mode (`0x002D`/`0x002E` ↔ Airplane mode).
- **UIM (`svc 11`):**
  - Card & application status (`0x002F`) mapping Qualcomm empty-tray `cardState=2` cleanly to `STATE_ABSENT`.
  - Automatic & on-demand GW primary provisioning (`0x0038` Change Provisioning Session via `setUiccSubscription`).
  - Transparent EF reads (`0x0020` via `iccIOForApp` `READ BINARY 0xB0`), plus private in-memory EF_IMSI (`0x6F07`) and EF_ICCID (`0x2FE2`) decoding for `getImsiForApp()` and `getSimSlotsStatus()`.
- **NAS (`svc 3`):**
  - Serving system & PLMN (`0x0024`), automatic network registration (`0x0022`).
  - Full per-RAT signal metrics (`0x004F` Get Signal Info: LTE RSSI/RSRP/RSRQ/SNR, WCDMA RSSI/RSCP, GSM RSSI) with legacy `0x0020` fallback.
  - Full serving `CellIdentity` (`0x0043` Get Cell Location Info: LTE CI/PCI/TAC/EARFCN, WCDMA CID/LAC/PSC/UARFCN, GSM CID/LAC/ARFCN).
- **WDA (`svc 26`) & WDS (`svc 1`):**
  - Raw-IP data format setup (`WDA 0x0020`), `WDS Start/Stop Network Interface` (`0x0020`/`0x0021`), and `WDS Get Runtime Settings` (`0x002D`: IPv4 address, gateway, subnet, DNS1/2, MTU) wired into `setupDataCall()` / `deactivateDataCall()`.
  - Safely checks for an active `rmnet_ipa0` or `rmnet0` netdev before attempting WDS bring-up so data requests degrade cleanly when no SIM or data-plane netdev is attached.

## 3. MSM8994 Packet Data-Plane Audit (`IPA v2.5` vs `BAM-DMUX`)

Audited against our mainline Linux `6.12.74` tree:

| Driver in Linux 6.12 | MSM8994 Compatibility | Findings |
|---|---|---|
| **`drivers/net/ipa/` (`qcom-ipa`)** | **Not supported upstream** | Mainline `drivers/net/ipa/data/` only ships GSI-based IPA **v3.1+** (`ipa_data-v3.1.c` .. `v5.5.c`, SDM845/MSM8998+). MSM8994 silicon uses **IPA v2.5** (`0x07940000`, BAM/SPS-based without GSI hardware), which has no upstream `ipa_data-v2.5.c` or BAM transport layer in mainline Linux 6.12. |
| **`drivers/net/wwan/qcom_bam_dmux.c`** | **Upstream driver present (`qcom,bam-dmux`)** | Mainline Linux 6.12 includes `qcom_bam_dmux.c` (SMD/BAM-based `rmnet0..7` netdevs, used on MSM8974/MSM8916/MSM8994 legacy modems when WDS binds over BAM-DMUX channels rather than IPA). Requires matching MSM8994 `bam-dmux` DT node (`qcom,bam-dmux`, `A2` BAM `0x04044000`, SMSM/SMP2P handshake) and verifying whether W10M Lumia 950 XL modem firmware routes `WDS` over IPA v2.5 (`rmnet_ipa0`) exclusively or also exposes BAM-DMUX endpoints. |

### Next Steps (Stage 3 — Requires Physical SIM Card)
1. Insert a test SIM card to verify live `UIM` provisioning (`0x0038`), `EF_IMSI`/`EF_ICCID` reads, `NAS` LTE/UMTS registration, and `CellIdentity` reporting in Settings.
2. Probe `QMI_DPM` (`svc 47`, Open Port) / `qcom_bam_dmux` against the live Hexagon MSS with a SIM to determine whether `WDS` binds to `BAM-DMUX` (`rmnet0`) or strictly requires an IPA v2.5 backport (`rmnet_ipa0`).
3. Enable `android.hardware.telephony.{calling,messaging}.xml`, wire `IRadioVoice` (`QMI_VOICE`) + `IRadioMessaging` (`QMI_WMS`), and connect ADSP Q6Voice PCM to WCD9330 earpiece/mic.
