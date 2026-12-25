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
| **QRTR over SMD** | `AF_QIPCRTR` | `QMI_LOC` (`0x10`, v2), `QMI_DPM` (`0x2F`), `QMI_IPA` (`0x31`) | `android.hardware.gnss-service.cityman`, `/vendor/bin/cityman-ipa-init` (`tools/phone/ipa-qmi-test`) |
| **QMUX over SMD** | `/dev/wwan0qmi0` (`rpmsg_wwan_ctrl`) | `CTL` (`0`), `WDS` (`1`), `DMS` (`2`), `NAS` (`3`), `UIM` (`11`), `WMS` (`5`), `VOICE` (`9`), `WDA` (`26`), `DPM` (`47`) | `android.hardware.radio-service.cityman` (`IRadio` V4) |
| **APR over SMD** | `apr_audio_svc` (`remoteproc@fe200000`) | `MVM` (`0x09`), `CVS` (`0x0A`), `CVP` (`0x0B`) | `q6voice.ko` (`CS-Voice` FE DAI `00-03` + UCM2 `VoiceCall.conf`) |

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
  - QMAP v1 data format setup (`WDA 0x0020`: `link_protocol=2` Raw-IP, `ul_agg=5`/`dl_agg=5` QMAP v1, `dl_max_datagrams=32`, `dl_max_size=16384`, `ep_type=2` HSIC/EMBEDDED `iface_id=0`), `WDS Bind Mux Data Port` (`0x00A2`: `ep_type=2`, `iface_id=0`, `mux_id=1`), `WDS Start/Stop Network Interface` (`0x0020`/`0x0021`), and `WDS Get Runtime Settings` (`0x002D`: IPv4 address, gateway, subnet, DNS1/2, MTU) wired into `setupDataCall()` / `deactivateDataCall()`.
  - Directly configures `rmnet_ipa0` IPv4 address, netmask, MTU, and `IFF_UP` via `CAP_NET_ADMIN` netlink/ioctl (and flushes/brings down on deactivate), gracefully checking for `rmnet_ipa0` before WDS bring-up.

## 3. MSM8994 Packet Data-Plane (`IPA v2.0` QMAP v1) & Voice Audio (`Q6Voice` + Audio HAL `IN_CALL`) — Live Silicon Bring-Up

Decoded directly from W10M `qcipa8994.sys`, `qcadcm8994.sys`, `qcmbb8994.sys`, the 56.3 MB Hexagon MPSS ELF (`qcdsp28994.mbn`), `qcadsp8994.mbn`, ACPI (`dsdt.dsl`), and verified *Live* on MSM8994 silicon (`25 Dec 2026`):

| Subsystem | MSM8994 / Linux 6.12 Ground Truth | Live Silicon Status |
|---|---|---|
| **Packet Data (`IPA v2.0` QMAP v1, patch `0507`, promoted `cityman-ipa.dtsi`, `cityman-ipa-init`)** | **`qcom_bam_dmux` does NOT exist on MSM8994; `IPA v2.0` is the sole path.** Core MMIO is at **`0xFD4E0000`** (`IPA_REG_BASE_OFST_v2_0 = +0x20000` from `0xFD4C0000`; mapping `<0xfd4e0000 0x9000>` structurally walls off `0xFD4C0000..3FFF` and uC `0xFD4F0000..FFFF`). IPA BAM is `qcom,bam-v1.4.0` at `0xFD4C4000` (GIC SPI `300`, `qcom,ee = 2`, `qcom,controlled-remotely`; EE 0 is TZ-protected; `bam_clk` omitted in base `cityman-ipa.dtsi` so idle `gcc_ipa_clk` stays `0/0` when `modem=0`). Pipes: `3` (CMD), `2` (STATUS), `4` (WWAN TX, 64-slot DMA ring prepending 4-byte QMAP v1 `mux_id=1` header + 4-byte zero pad), `5` (WWAN RX, 64-slot 16 KiB DMA ring + NAPI demux stripping QMAP v1 headers and dispatching `ETH_P_IP`/`ETH_P_IPV6`). Cortex-M3 uC FW is embedded in `qcdsp28994.mbn` (`@0x2087b80`) and loaded by MPSS (zero AP FW load / zero TZ SCM calls). | **Verified *Live* (Day-1 `#225` + Cold-Booted LineageOS `#72`):** Idle `gcc_ipa_clk prep=0 en=0` before load; passed **3× consecutive `insmod → ip link set rmnet_ipa0 up → down → rmmod` cycles** returning `ipa_clk=0/0` every time (`version=0x0a030300`, `cmd=dma2chan3 status=dma2chan2 tx=dma2chan4 rx=dma2chan5`). In LineageOS `#72`, `persist.debug.cityman.modem=1` auto-loaded `qcom_ipa_v2`, registered `rmnet_ipa0` (`ARPHRD_RAWIP`), and ran `/vendor/bin/cityman-ipa-init`: **`IPA v2.0 ready: ipa_init rc=0 res=0 err=0x0000 dest_ep=8 comm_ep=8 dpm_open rc=0 res=0 err=0x0000`**, and `modem=0` cleanly removed `rmnet_ipa0` and unloaded `qcom_ipa_v2`. |
| **Voice Audio (`Q6Voice` CVD `0410` + Mainline Audio HAL `IN_CALL` `0001`, `VoiceCall.conf`)** | APPS ↔ ADSP voice CVD runs over the **existing `apr_audio_svc` SMD channel** (`apr_voice_svc` is MODEM ↔ ADSP only) with `MVM (0x09)`, `CVS (0x0A)`, and `CVP (0x0B)`. Exact `qcadcm8994.sys` opcodes: `MVM` `CREATE_PASSIVE_CONTROL_SESSION (0x000110FF)` `"default modem voice"`, `SET_POLICY_DUAL_CONTROL (0x00011327)`, `ATTACH_VOCPROC (0x0001123E)`, `START/STOP_VOICE (0x00011190/0x00011192)`; `CVS` `0x00011140`, `MUTE_V2 (0x0001138B)`; `CVP` `CREATE_FULL_CONTROL_SESSION_V2 (0x000112BF)` (`net=0x00010037`, `prof=0x00010F7C`), `SET_DEVICE_V2 (0x000112C6)`, `ENABLE/DISABLE (0x000100C6/0x000110E1)`, `SET_NUM_STEPS/SET_STEP (0x00011033/0x000110EE)`; common `DESTROY_SESSION (0x0001003C)`. Patch `0410` tracks `open_substreams` refcount cleanly across playback+capture opens. Android's mainline Audio HAL (`android/patches/hardware/mainline/common/0001-audio-mainline-q6voice-in-call.patch`) implements `AudioMode::IN_CALL`, `ITelephony`, `IN_TELEPHONY_RX`/`OUT_TELEPHONY_TX` ports, and `VoiceCallController` switching UCM2 `HiFi ↔ VoiceCall` (`hw:0,3` `CS-Voice`), holding hostless playback+capture PCMs, and driving `Voice RX Volume` & `Voice TX Mute`. | **Verified *Live* (Cold-Booted LineageOS `#72`):** `q6mvm`, `q6cvs`, `q6cvp` bound on `apr_audio_svc`; `CS-Voice` registered as PCM `00-03` on card `0` (`Lumia 950 XL`, `HDMI` cleanly separated at `hw:0,4`); `dumpsys android.hardware.audio.core.IModule/default` reports **`VoiceCall: available=yes active=no pcm=hw:0,3 rx=Earpiece tx=Mic vol=0 mute=0`**; `AudioPolicyService` enumerates both **`Telephony Rx` (`AUDIO_DEVICE_IN_TELEPHONY_RX`)** and **`Telephony Tx` (`AUDIO_DEVICE_OUT_TELEPHONY_TX`)**; ADSP `selftest` passed full passive voice session lifecycle (`PASS mvm=0x0020 cvs=0x0047 cvp=0x0040`). |

### Remaining Step (Physical SIM Test)
1. Insert a physical SIM card and set `persist.debug.cityman.modem=1` to verify live `UIM` provisioning (`0x0038`), `EF_IMSI`/`EF_ICCID`, `NAS` LTE/UMTS registration, live `QMI_VOICE` call + Audio HAL `IN_CALL` → `q6voice` voice audio path, `QMI_WMS` SMS send/receive, and live `rmnet_ipa0` QMAP v1 packet data throughput over an active PDP context.
