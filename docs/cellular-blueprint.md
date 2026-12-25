# Cellular / RIL Architecture Blueprint (`#18`, MSM8994)

This document captures the verified modem QMI topology, the Stage-1 through Stage-3 LineageOS 24.0 AIDL `IRadio` V4 HAL (`android.hardware.radio-service.cityman`), and the MSM8994 kernel data-plane (`IPA v2.0`) & voice audio (`Q6Voice`) readiness audit for the Microsoft Lumia 950 XL (`cityman`).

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

`hardware/interfaces/compatibility_matrices/compatibility_matrix.202604.xml` requires AIDL `android.hardware.radio.*` versions **3–5**. Our vendor HAL builds on AOSP `hardware/interfaces/radio/aidl/minradio/libminradio` (AIDL V4) and serves all seven interfaces: `IRadioConfig/default`, `IRadioModem/slot1`, `IRadioSim/slot1`, `IRadioNetwork/slot1`, `IRadioData/slot1`, `IRadioVoice/slot1`, and `IRadioMessaging/slot1`.

### Implemented Capabilities (Stage 1 + Stage 2 + Stage 3)
- **Zero-wakeup standby:** Watches `vendor.cityman.modem.ready` via Bionic `__system_property_wait` futex (`0%` CPU, zero wakeups when `persist.debug.cityman.modem=0`). The QMI indication reader thread is spawned only while connected (`modem=1`) and torn down via a wake pipe on disconnect.
- **DMS (`svc 2`):** Baseband revision (`0x0023`), private IMEI/SVN (`0x0025`, never logged), operating mode (`0x002D`/`0x002E` ↔ Airplane mode).
- **UIM (`svc 11`):**
  - Card & application status (`0x002F`) mapping Qualcomm empty-tray `cardState=2` cleanly to `STATE_ABSENT`.
  - Automatic & on-demand GW primary provisioning (`0x0038` Change Provisioning Session via `setUiccSubscription`).
  - Transparent EF reads (`0x0020` via `iccIoForApp` `READ BINARY 0xB0`), plus private in-memory EF_IMSI (`0x6F07`) and EF_ICCID (`0x2FE2`) decoding for `getImsiForApp()` and `getSimSlotsStatus()`.
- **NAS (`svc 3`):**
  - Serving system & PLMN (`0x0024`), automatic network registration (`0x0022`).
  - Full per-RAT signal metrics (`0x004F` Get Signal Info: LTE RSSI/RSRP/RSRQ/SNR, WCDMA RSSI/RSCP, GSM RSSI) with legacy `0x0020` fallback.
  - Full serving `CellIdentity` (`0x0043` Get Cell Location Info: LTE CI/PCI/TAC/EARFCN, WCDMA CID/LAC/PSC/UARFCN, GSM CID/LAC/ARFCN).
- **VOICE (`svc 9`, Stage 3 — IDL v2 decoded from `qcdsp28994.mbn`):**
  - Unsolicited `ALL_CALL_STATUS_IND` (`0x002E` -> `callStateChanged()` / `callRing()`), `GET_ALL_CALL_INFO` (`0x002F`), `DIAL_CALL` (`0x0020`, normal + emergency), `END_CALL` (`0x0021`), `ANSWER_CALL` (`0x0022`), `MANAGE_CALLS` (`0x0031`: hold/swap/conference/release/ECT), and DTMF (`0x0028`/`0x0029`/`0x002A`).
  - Privacy: dialed numbers and caller IDs are never written to `logcat`.
- **WMS (`svc 5`, Stage 3 — IDL v1 decoded from `qcdsp28994.mbn`):**
  - MT SMS transfer routing (`SET_EVENT_REPORT 0x0001` + `SET_ROUTES 0x0032` with 2-byte LE route count), unsolicited `EVENT_REPORT_IND` (`0x0001` -> `newSms()` / `newSmsOnSim()`), `SEND_ACK` (`0x0037` — note `0x0034` is `GET_SMSC_ADDRESS` on this MPSS!), `RAW_SEND` (`0x0020`), `GET`/`SET_SMSC_ADDRESS` (`0x0034`/`0x0035`), and SIM SMS `RAW_WRITE`/`DELETE` (`0x0021`/`0x0024`).
  - Privacy: SMS PDUs and SMSC addresses are never written to `logcat`.
- **WDA (`svc 26`) & WDS (`svc 1`):**
  - Raw-IP data format setup (`WDA 0x0020`), `WDS Start/Stop Network Interface` (`0x0020`/`0x0021`), and `WDS Get Runtime Settings` (`0x002D`: IPv4 address, gateway, subnet, DNS1/2, MTU) wired into `setupDataCall()` / `deactivateDataCall()`.
  - Safely checks for an active `rmnet_ipa0` or `rmnet0` netdev before attempting WDS bring-up so data requests degrade cleanly until IPA v2.0 is brought up.

## 3. MSM8994 Packet Data-Plane & Voice Audio Audit (Verified Ground Truth)

Audited across ACPI (`dsdt.dsl`), downstream `msm8994.dtsi`, W10M `qcipa8994.sys` / `qcmbb8994.sys`, the 56.3 MB Hexagon MPSS ELF (`qcdsp28994.mbn`), `qcadsp8994.mbn`, and mainline Linux `6.12.121`:

| Subsystem | MSM8994 / Linux 6.12 Ground Truth | Findings |
|---|---|---|
| **Packet Data (`IPA v2.0` vs `qcom_bam_dmux`)** | **`qcom_bam_dmux` does NOT exist on MSM8994; `IPA v2.0` is the sole path** | Verified 5 ways (`dsdt.dsl` `IPA`/`BAME`, downstream `qcom,ipa@fd4c0000`, `qcipa8994.sys`, `0` `bam_dmux`/`a2_bam` symbols in `qcdsp28994.mbn`): MSM8994 has **no APSS A2 BAM-DMUX** interface. Its packet engine is **IPA v2.0** at **`0xFD4C0000`** + **IPA BAM `0xFD4C4000`** (GIC SPI `301`/`300`, `qcom,ee = 2`, `clk_ipa_clk`, `QMI_DPM 0x2F` + `QMI_IPA 0x31`). Mainline Linux 6.12 `drivers/net/ipa/` only supports GSI-based IPA `v3.0+` (`qcom,msm8998-ipa`+), so mobile packet data (`rmnet_ipa0`) requires a dedicated Stage-4 BAM-based IPA v2.0 kernel driver. |
| **Voice Audio (`Q6Voice` CVD)** | **Out-of-tree `q6voice` patchset required** | `qcadsp8994.mbn` implements Qualcomm CVD (`MVM 0x0A`, `CVS 0x0B`, `CVP 0x0C` with V3 vocproc `0x00011371`) over SMD channel `apr_voice_svc`. Mainline Linux 6.12 `sound/soc/qcom/qdsp6/` has no `q6voice` driver; live voice audio needs the out-of-tree `q6voice` (`q6mvm`/`q6cvs`/`q6cvp`) patchset linking `CS-Voice` to `SLIMBUS_0_RX/TX` & `QUATERNARY_MI2S_RX`. |

### Next Steps (Stage 4 — Physical SIM + Kernel Data/Voice)
1. Insert a test SIM card to verify live `UIM` provisioning (`0x0038`), `EF_IMSI`/`EF_ICCID`, `NAS` LTE/UMTS registration, `QMI_VOICE` call signaling, and `QMI_WMS` SMS send/receive (all work over `/dev/wwan0qmi0` with zero IPA driver needed).
2. Port out-of-tree `q6voice` (`apr_voice_svc`) for in-call earpiece/speaker/mic audio routing on `qcadsp8994.mbn`.
3. Implement a minimal MSM8994 **IPA v2.0** (`0xFD4C0000` / BAM `0xFD4C4000`, EE 2 + `QMI_DPM`/`QMI_IPA`) netdev driver for `rmnet_ipa0` LTE packet data.
