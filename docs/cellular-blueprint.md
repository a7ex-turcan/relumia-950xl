# Cellular / RIL Architecture Blueprint (`#18`, MSM8994)

This document captures the verified modem QMI topology and the clean LineageOS 24.0 AIDL `IRadio` V4 bring-up path for the Microsoft Lumia 950 XL (`cityman`).

> [!IMPORTANT]
> **Hard safety & power gates:**
> - `MODEM_FS1` / `MODEM_FS2` / `MODEM_FSG` remain **read-only forever** (`cityman-rmtfs -o /dev/efs` operates strictly on RAM-only EFS images).
> - Modem boot stays **opt-in** (`persist.debug.cityman.modem=0` by default) until cellular RIL + modem idle power collapse are verified not to regress standby battery draw.

## 1. Verified Live Modem QMI Surfaces

When the Hexagon MSS DSP is booted in safe RAM-only EFS mode (`cityman-modem.sh start`), the kernel exposes two independent transport surfaces:

| Transport | Device / Socket | Live Verified Services | Primary Consumer |
|---|---|---|---|
| **QRTR over SMD** | `AF_QIPCRTR` | `QMI_LOC` (svc `16`, v2) | `android.hardware.gnss-service.cityman` (live GPS/GNSS) |
| **QMUX over SMD** | `/dev/wwan0qmi0` (`rpmsg_wwan_ctrl`) | `CTL` (`0`), `WDS` (`1`), `DMS` (`2`), `NAS` (`3`), `UIM` (`11`), `WMS` (`5`), `VOICE` (`9`), `DPM` (`47`) | Future Cellular `IRadio` HAL |

## 2. LineageOS 24.0 AIDL `IRadio` V4 Path (`libminradio`)

`hardware/interfaces/compatibility_matrices/compatibility_matrix.202604.xml` requires AIDL `android.hardware.radio.*` versions **3–5**.

AOSP ships **`hardware/interfaces/radio/aidl/minradio/libminradio`** (~2,306 LOC, AIDL V4), a minimal vendor-available C++ base implementation covering:
- `IRadioConfig`
- `IRadioModem` / `slot1`
- `IRadioSim` / `slot1`
- `IRadioNetwork` / `slot1`
- `IRadioData` / `slot1`

`RIL.java` gates `IRadioVoice` and `IRadioMessaging` on `android.hardware.telephony.calling.xml` and `android.hardware.telephony.messaging.xml`, so a phased bring-up is cleanly supported without stubbing voice/SMS up front.

### Required Bring-Up Stages
1. **Stage 1 — Safe Read-Only `IRadio` V4 Service (no RF transmit):**
   - Small build patch (~6 lines) dropping the incompatible `sanitize:` block from `hardware/interfaces/radio/aidl/minradio/libminradio/Android.bp`.
   - Thin QMUX client (`QmiQmuxClient`) talking directly to `/dev/wwan0qmi0` (allocating per-service CIDs via `QMI_CTL` `0x0022`).
   - Wire `DMS` (`GetDeviceRevId`, `GetDeviceIds`, `GetOperatingMode` / `SetOperatingMode` ↔ Airplane mode), `UIM` (`GetCardStatus` → clean `CARDSTATE_ABSENT` / `PRESENT`), and `NAS` (`GetSignalStrength`, `GetServingSystem`).
   - Report `RadioState::UNAVAILABLE` when `persist.debug.cityman.modem=0` so zero idle wakeups occur when the modem is off.
2. **Stage 2 — Packet Data (`WDS` + `IPA`/`BAM-DMUX`):**
   - Bring up `qcom-bam-dmux` netdev (`rmnet0`) on MSM8994 and wire `IRadioData` (`setupDataCall` / `deactivateDataCall`) via `QMI_WDS`.
3. **Stage 3 — Voice & SMS (`VOICE` + `WMS` + ADSP Q6Voice):**
   - Enable `android.hardware.telephony.{calling,messaging}.xml`, wire `IRadioVoice` / `IRadioMessaging`, and route ADSP Q6Voice PCM through WCD9330 earpiece/mic.
