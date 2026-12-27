/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-camera"

#include "CameraSession.h"
#include "Torch.h"

#include <aidl/android/hardware/camera/common/Status.h>
#include <aidl/android/hardware/camera/device/BufferStatus.h>
#include <aidl/android/hardware/camera/device/CameraBlob.h>
#include <aidl/android/hardware/camera/device/CameraBlobId.h>
#include <aidl/android/hardware/camera/device/CaptureResult.h>
#include <aidl/android/hardware/camera/device/ErrorCode.h>
#include <aidl/android/hardware/camera/device/ErrorMsg.h>
#include <aidl/android/hardware/camera/device/NotifyMsg.h>
#include <aidl/android/hardware/camera/device/ShutterMsg.h>
#include <aidl/android/hardware/camera/device/StreamBuffer.h>
#include <aidl/android/hardware/graphics/common/BufferUsage.h>
#include <aidl/android/hardware/graphics/common/PixelFormat.h>
#include <aidlcommonsupport/NativeHandle.h>
#include <android-base/logging.h>
#include <sync/sync.h>
#include <system/camera_metadata.h>
#include <ui/Rect.h>

#include <cstring>

namespace aidl::android::hardware::camera::provider::implementation {

using ::aidl::android::hardware::camera::common::Status;
using ::aidl::android::hardware::camera::device::BufferStatus;
using ::aidl::android::hardware::camera::device::CameraBlob;
using ::aidl::android::hardware::camera::device::CameraBlobId;
using ::aidl::android::hardware::camera::device::CaptureResult;
using ::aidl::android::hardware::camera::device::ErrorCode;
using ::aidl::android::hardware::camera::device::ErrorMsg;
using ::aidl::android::hardware::camera::device::NotifyMsg;
using ::aidl::android::hardware::camera::device::ShutterMsg;
using ::aidl::android::hardware::camera::device::StreamBuffer;
using ::aidl::android::hardware::graphics::common::BufferUsage;
using ::aidl::android::hardware::graphics::common::PixelFormat;

namespace {

constexpr size_t kFmqSizeBytes = 1 << 20;  // 1 MiB
constexpr int32_t kMaxJpegSize = 16 * 1024 * 1024;  // 16 MiB for full 20 MP (5344x4016) JPEGs

ndk::ScopedAStatus errStatus(Status s) {
    return ndk::ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(s));
}

std::vector<uint8_t> serializeMetadata(camera_metadata_t* m) {
    sort_camera_metadata(m);
    camera_metadata_t* compact = clone_camera_metadata(m);
    free_camera_metadata(m);
    if (!compact) return {};
    const uint8_t* p = reinterpret_cast<const uint8_t*>(compact);
    std::vector<uint8_t> out(p, p + get_camera_metadata_size(compact));
    free_camera_metadata(compact);
    return out;
}

uint8_t getU8Setting(const std::vector<uint8_t>& raw, uint32_t tag, uint8_t fallback) {
    if (raw.empty()) return fallback;
    const camera_metadata_t* m = reinterpret_cast<const camera_metadata_t*>(raw.data());
    camera_metadata_ro_entry_t e {};
    if (find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count > 0) {
        return e.data.u8[0];
    }
    return fallback;
}

int32_t getI32Setting(const std::vector<uint8_t>& raw, uint32_t tag, int32_t fallback) {
    if (raw.empty()) return fallback;
    const camera_metadata_t* m = reinterpret_cast<const camera_metadata_t*>(raw.data());
    camera_metadata_ro_entry_t e {};
    if (find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count > 0) {
        return e.data.i32[0];
    }
    return fallback;
}

int64_t getI64Setting(const std::vector<uint8_t>& raw, uint32_t tag, int64_t fallback) {
    if (raw.empty()) return fallback;
    const camera_metadata_t* m = reinterpret_cast<const camera_metadata_t*>(raw.data());
    camera_metadata_ro_entry_t e {};
    if (find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count > 0) {
        return e.data.i64[0];
    }
    return fallback;
}

float getFloatSetting(const std::vector<uint8_t>& raw, uint32_t tag, float fallback) {
    if (raw.empty()) return fallback;
    const camera_metadata_t* m = reinterpret_cast<const camera_metadata_t*>(raw.data());
    camera_metadata_ro_entry_t e {};
    if (find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count > 0) {
        return e.data.f[0];
    }
    return fallback;
}

CropRect getCropRegion(const std::vector<uint8_t>& raw) {
    CropRect r {0, 0, Imx230Camera::kFullW, Imx230Camera::kFullH};
    if (raw.empty()) return r;
    const camera_metadata_t* m = reinterpret_cast<const camera_metadata_t*>(raw.data());
    camera_metadata_ro_entry_t e {};
    if (find_camera_metadata_ro_entry(m, ANDROID_SCALER_CROP_REGION, &e) == 0 && e.count >= 4) {
        int32_t x = std::clamp(e.data.i32[0], 0, Imx230Camera::kFullW - 16);
        int32_t y = std::clamp(e.data.i32[1], 0, Imx230Camera::kFullH - 16);
        int32_t w = std::clamp(e.data.i32[2], 16, Imx230Camera::kFullW - x);
        int32_t h = std::clamp(e.data.i32[3], 16, Imx230Camera::kFullH - y);
        r = {x, y, w, h};
    }
    return r;
}

MeteringRegion getMeteringRegion(const std::vector<uint8_t>& raw, uint32_t tag) {
    MeteringRegion mr {};
    if (raw.empty()) return mr;
    const camera_metadata_t* m = reinterpret_cast<const camera_metadata_t*>(raw.data());
    camera_metadata_ro_entry_t e {};
    if (find_camera_metadata_ro_entry(m, tag, &e) == 0 && e.count >= 5) {
        mr.x0 = e.data.i32[0];
        mr.y0 = e.data.i32[1];
        mr.x1 = e.data.i32[2];
        mr.y1 = e.data.i32[3];
        mr.weight = e.data.i32[4];
    }
    return mr;
}

}  // namespace

CameraSession::CameraSession(TorchProvider* provider,
                             const std::shared_ptr<ICameraDeviceCallback>& callback)
    : mProvider(provider), mCallback(callback) {
    mRequestQueue = std::make_unique<MetadataQueue>(kFmqSizeBytes, false);
    mResultQueue = std::make_unique<MetadataQueue>(kFmqSizeBytes, false);
}

CameraSession::~CameraSession() {
    close();
}

void CameraSession::stopWorker() {
    {
        std::lock_guard<std::mutex> ql(mQueueLock);
        mWorkerStop = true;
        mFlushing = true;
    }
    mQueueCv.notify_all();
    if (mWorker.joinable()) {
        mWorker.join();
    }
    {
        std::lock_guard<std::mutex> ql(mQueueLock);
        while (!mPending.empty()) {
            auto req = std::move(mPending.front());
            mPending.pop_front();
            failRequest(req);
        }
        mWorkerStop = false;
        mFlushing = false;
    }
}

void CameraSession::clearBufferCacheLocked() {
    for (auto& [sid, map] : mBufferCache) {
        for (auto& [bid, handle] : map) {
            if (handle) mImporter.freeBuffer(handle);
        }
    }
    mBufferCache.clear();
}

ndk::ScopedAStatus CameraSession::close() {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return ndk::ScopedAStatus::ok();
    mClosed = true;

    stopWorker();
    mCamera.stop();
    clearBufferCacheLocked();
    mStreams.clear();

    if (mTorchActive) {
        mProvider->setFlashHardware(false);
        mTorchActive = false;
    }
    mProvider->onCameraClosed();
    LOG(INFO) << "camera session closed";
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::getCaptureRequestMetadataQueue(
        MQDescriptor<int8_t, SynchronizedReadWrite>* out) {
    *out = mRequestQueue->dupeDesc();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::getCaptureResultMetadataQueue(
        MQDescriptor<int8_t, SynchronizedReadWrite>* out) {
    *out = mResultQueue->dupeDesc();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::constructDefaultRequestSettings(RequestTemplate type,
                                                                  CameraMetadata* out) {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return errStatus(Status::INTERNAL_ERROR);

    uint8_t intent = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW;
    switch (type) {
        case RequestTemplate::PREVIEW:
            intent = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW;
            break;
        case RequestTemplate::STILL_CAPTURE:
            intent = ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE;
            break;
        case RequestTemplate::VIDEO_RECORD:
            intent = ANDROID_CONTROL_CAPTURE_INTENT_VIDEO_RECORD;
            break;
        case RequestTemplate::VIDEO_SNAPSHOT:
            intent = ANDROID_CONTROL_CAPTURE_INTENT_VIDEO_SNAPSHOT;
            break;
        case RequestTemplate::ZERO_SHUTTER_LAG:
            intent = ANDROID_CONTROL_CAPTURE_INTENT_ZERO_SHUTTER_LAG;
            break;
        case RequestTemplate::MANUAL:
            intent = ANDROID_CONTROL_CAPTURE_INTENT_MANUAL;
            break;
        default:
            return errStatus(Status::ILLEGAL_ARGUMENT);
    }

    camera_metadata_t* m = allocate_camera_metadata(48, 1024);
    auto add = [&](uint32_t tag, const void* data, size_t count) {
        add_camera_metadata_entry(m, tag, data, count);
    };

    const uint8_t ctrlMode = ANDROID_CONTROL_MODE_AUTO;
    const uint8_t aeMode = ANDROID_CONTROL_AE_MODE_ON;
    const uint8_t aeAntibanding = ANDROID_CONTROL_AE_ANTIBANDING_MODE_AUTO;
    const int32_t aeComp = 0;
    const uint8_t aeLock = ANDROID_CONTROL_AE_LOCK_OFF;
    const int32_t fpsRange[] = {
            (type == RequestTemplate::VIDEO_RECORD || type == RequestTemplate::VIDEO_SNAPSHOT) ? 15 : 10,
            30,
    };
    const uint8_t aePrecap = ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE;
    const uint8_t afMode =
            (type == RequestTemplate::VIDEO_RECORD || type == RequestTemplate::VIDEO_SNAPSHOT)
                    ? ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO
                    : ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE;
    const uint8_t afTrigger = ANDROID_CONTROL_AF_TRIGGER_IDLE;
    const float focusDist = 0.0f;
    const uint8_t oisMode = ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON;
    const uint8_t awbMode = ANDROID_CONTROL_AWB_MODE_AUTO;
    const uint8_t awbLock = ANDROID_CONTROL_AWB_LOCK_OFF;
    const uint8_t effectMode = ANDROID_CONTROL_EFFECT_MODE_OFF;
    const uint8_t sceneMode = ANDROID_CONTROL_SCENE_MODE_DISABLED;
    const uint8_t stabMode = ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF;
    const uint8_t flashMode = ANDROID_FLASH_MODE_OFF;
    const uint8_t jpegQuality = 95;
    const uint8_t thumbQuality = 85;
    const int32_t thumbSize[] = {0, 0};
    const int32_t jpegOrient = 0;
    const int32_t cropRegion[] = {0, 0, Imx230Camera::kFullW, Imx230Camera::kFullH};
    const int32_t defaultRegion[] = {0, 0, 0, 0, 0};
    const uint8_t faceMode = ANDROID_STATISTICS_FACE_DETECT_MODE_OFF;
    const uint8_t noiseMode = ANDROID_NOISE_REDUCTION_MODE_FAST;
    const uint8_t abMode = ANDROID_COLOR_CORRECTION_ABERRATION_MODE_FAST;

    add(ANDROID_CONTROL_CAPTURE_INTENT, &intent, 1);
    add(ANDROID_CONTROL_MODE, &ctrlMode, 1);
    add(ANDROID_CONTROL_AE_MODE, &aeMode, 1);
    add(ANDROID_CONTROL_AE_ANTIBANDING_MODE, &aeAntibanding, 1);
    add(ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, &aeComp, 1);
    add(ANDROID_CONTROL_AE_LOCK, &aeLock, 1);
    add(ANDROID_CONTROL_AE_REGIONS, defaultRegion, 5);
    add(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, fpsRange, 2);
    add(ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER, &aePrecap, 1);
    add(ANDROID_CONTROL_AF_MODE, &afMode, 1);
    add(ANDROID_CONTROL_AF_REGIONS, defaultRegion, 5);
    add(ANDROID_CONTROL_AF_TRIGGER, &afTrigger, 1);
    add(ANDROID_LENS_FOCUS_DISTANCE, &focusDist, 1);
    add(ANDROID_LENS_OPTICAL_STABILIZATION_MODE, &oisMode, 1);
    add(ANDROID_CONTROL_AWB_MODE, &awbMode, 1);
    add(ANDROID_CONTROL_AWB_LOCK, &awbLock, 1);
    add(ANDROID_CONTROL_EFFECT_MODE, &effectMode, 1);
    add(ANDROID_CONTROL_SCENE_MODE, &sceneMode, 1);
    add(ANDROID_CONTROL_VIDEO_STABILIZATION_MODE, &stabMode, 1);
    add(ANDROID_FLASH_MODE, &flashMode, 1);
    add(ANDROID_JPEG_QUALITY, &jpegQuality, 1);
    add(ANDROID_JPEG_THUMBNAIL_QUALITY, &thumbQuality, 1);
    add(ANDROID_JPEG_THUMBNAIL_SIZE, thumbSize, 2);
    add(ANDROID_JPEG_ORIENTATION, &jpegOrient, 1);
    add(ANDROID_SCALER_CROP_REGION, cropRegion, 4);
    add(ANDROID_STATISTICS_FACE_DETECT_MODE, &faceMode, 1);
    add(ANDROID_NOISE_REDUCTION_MODE, &noiseMode, 1);
    add(ANDROID_COLOR_CORRECTION_ABERRATION_MODE, &abMode, 1);

    out->metadata = serializeMetadata(m);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::configureStreams(const StreamConfiguration& cfg,
                                                   std::vector<HalStream>* out) {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return errStatus(Status::INTERNAL_ERROR);
    if (cfg.streams.empty()) return errStatus(Status::ILLEGAL_ARGUMENT);

    stopWorker();
    mCamera.stop();
    clearBufferCacheLocked();
    mStreams.clear();
    mLastSettings.clear();
    mDmabufLayoutChecked = false;
    mDmabufLayoutOk = false;
    mDmabufCheckedStreamId = -1;

    out->resize(cfg.streams.size());
    int bestYuvW = 0, bestYuvH = 0;
    bool hasVideoEncoder = false;
    for (size_t i = 0; i < cfg.streams.size(); i++) {
        const Stream& s = cfg.streams[i];
        HalStream& hs = (*out)[i];
        hs.id = s.id;
        hs.overrideDataSpace = s.dataSpace;
        hs.producerUsage = static_cast<BufferUsage>(
                static_cast<int64_t>(s.usage) |
                static_cast<int64_t>(BufferUsage::CPU_WRITE_OFTEN) |
                (s.format == PixelFormat::RAW16
                         ? 0
                         : static_cast<int64_t>(BufferUsage::CAMERA_OUTPUT)));
        hs.consumerUsage = static_cast<BufferUsage>(0);
        hs.maxBuffers = 4;

        Stream saved = s;
        switch (s.format) {
            case PixelFormat::BLOB:
            case PixelFormat::RAW16:
            case PixelFormat::YCBCR_420_888:
            case PixelFormat::YV12:
                hs.overrideFormat = s.format;
                if (s.format == PixelFormat::RAW16) hs.maxBuffers = 2;
                break;
            case PixelFormat::IMPLEMENTATION_DEFINED:
                hs.overrideFormat = PixelFormat::YCBCR_420_888;
                saved.format = PixelFormat::YCBCR_420_888;
                break;
            default:
                LOG(ERROR) << "unsupported stream format " << static_cast<int32_t>(s.format);
                return errStatus(Status::ILLEGAL_ARGUMENT);
        }
        if (saved.format != PixelFormat::BLOB && saved.format != PixelFormat::RAW16 &&
            static_cast<int64_t>(saved.width) * saved.height >
                    static_cast<int64_t>(bestYuvW) * bestYuvH) {
            bestYuvW = saved.width;
            bestYuvH = saved.height;
        }
        if ((static_cast<int64_t>(s.usage) & static_cast<int64_t>(BufferUsage::VIDEO_ENCODER)) != 0) {
            hasVideoEncoder = true;
        }
        mStreams[s.id] = saved;
        LOG(INFO) << "configured stream " << s.id << ": " << s.width << "x" << s.height
                  << " fmt=0x" << std::hex << static_cast<int32_t>(hs.overrideFormat) << std::dec;
    }

    bool wantHighSpeed60 =
            (cfg.operationMode ==
             ::aidl::android::hardware::camera::device::StreamConfigurationMode::CONSTRAINED_HIGH_SPEED_MODE);
    if (!wantHighSpeed60 && !cfg.sessionParams.metadata.empty()) {
        const camera_metadata_t* sm =
                reinterpret_cast<const camera_metadata_t*>(cfg.sessionParams.metadata.data());
        camera_metadata_ro_entry_t fe {};
        if (find_camera_metadata_ro_entry(sm, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &fe) == 0 &&
            fe.count >= 2 && fe.data.i32[1] >= 50) {
            wantHighSpeed60 = true;
        }
    }
    mCamera.setPreferredPixSize(bestYuvW, bestYuvH, hasVideoEncoder, wantHighSpeed60);
    if (!mCamera.start()) {
        LOG(ERROR) << "failed to start IMX230 V4L2 pipeline";
        return errStatus(Status::INTERNAL_ERROR);
    }

    mWorkerStop = false;
    mFlushing = false;
    mWorker = std::thread(&CameraSession::workerLoop, this);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::isReconfigurationRequired(const CameraMetadata&,
                                                            const CameraMetadata&, bool* out) {
    *out = false;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::processCaptureRequest(
        const std::vector<CaptureRequest>& requests,
        const std::vector<BufferCache>& cachesToRemove, int32_t* out) {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return errStatus(Status::INTERNAL_ERROR);

    for (const auto& c : cachesToRemove) {
        auto sit = mBufferCache.find(c.streamId);
        if (sit != mBufferCache.end()) {
            auto bit = sit->second.find(c.bufferId);
            if (bit != sit->second.end()) {
                mCamera.invalidateDmabufId(c.bufferId);
                if (bit->second) mImporter.freeBuffer(bit->second);
                sit->second.erase(bit);
            }
        }
    }

    int32_t submitted = 0;
    for (const auto& req : requests) {
        std::vector<uint8_t> settings;
        if (req.fmqSettingsSize > 0) {
            settings.resize(static_cast<size_t>(req.fmqSettingsSize));
            if (!mRequestQueue->read(reinterpret_cast<int8_t*>(settings.data()),
                                     static_cast<size_t>(req.fmqSettingsSize))) {
                LOG(ERROR) << "failed to read request metadata from FMQ";
                settings.clear();
            }
        } else if (!req.settings.metadata.empty()) {
            settings = req.settings.metadata;
        }
        if (!settings.empty()) {
            mLastSettings = settings;
        } else {
            settings = mLastSettings;
        }

        PendingRequest preq;
        preq.frameNumber = req.frameNumber;
        preq.settings = std::move(settings);

        for (const auto& sb : req.outputBuffers) {
            if (mStreams.find(sb.streamId) == mStreams.end()) {
                LOG(ERROR) << "unknown streamId " << sb.streamId;
                return errStatus(Status::ILLEGAL_ARGUMENT);
            }

            buffer_handle_t handle = nullptr;
            auto& cache = mBufferCache[sb.streamId];
            auto it = cache.find(sb.bufferId);
            if (it != cache.end()) {
                handle = it->second;
            } else {
                native_handle_t* nh = ::android::makeFromAidl(sb.buffer);
                if (!nh) {
                    LOG(ERROR) << "missing buffer handle for stream " << sb.streamId
                               << " bufferId " << sb.bufferId;
                    return errStatus(Status::ILLEGAL_ARGUMENT);
                }
                buffer_handle_t imported = nh;
                bool ok = mImporter.importBuffer(imported);
                native_handle_delete(nh);
                if (!ok || !imported) {
                    LOG(ERROR) << "importBuffer failed for stream " << sb.streamId;
                    return errStatus(Status::INTERNAL_ERROR);
                }
                cache[sb.bufferId] = imported;
                handle = imported;
            }

            int fenceFd = -1;
            native_handle_t* fh = ::android::makeFromAidl(sb.acquireFence);
            if (fh) {
                mImporter.importFence(fh, fenceFd);
                native_handle_delete(fh);
            }

            PendingBuffer pb;
            pb.streamId = sb.streamId;
            pb.bufferId = sb.bufferId;
            pb.handle = handle;
            pb.acquireFence = fenceFd;
            preq.buffers.push_back(pb);
        }

        bool hasBlob = false;
        int bestDmabufIdx = -1;
        bool bestIsEncoder = false;
        const int pixW = mCamera.pixWidth();
        const int pixH = mCamera.pixHeight();
        for (size_t i = 0; i < preq.buffers.size(); i++) {
            const auto& pb = preq.buffers[i];
            auto sit = mStreams.find(pb.streamId);
            if (sit == mStreams.end()) continue;
            if (sit->second.format == PixelFormat::BLOB ||
                sit->second.format == PixelFormat::RAW16) {
                hasBlob = true;
                break;
            }
            if (sit->second.width == pixW && sit->second.height == pixH && pb.handle &&
                pb.handle->numFds >= 1 && pb.handle->data[0] >= 0) {
                const bool isEnc = (static_cast<int64_t>(sit->second.usage) &
                                    static_cast<int64_t>(BufferUsage::VIDEO_ENCODER)) != 0;
                if (bestDmabufIdx < 0 || (isEnc && !bestIsEncoder)) {
                    bestDmabufIdx = static_cast<int>(i);
                    bestIsEncoder = isEnc;
                }
            }
        }
        // Use direct zero-copy DMABUF whenever there is a single target stream (both 1280x960
        // Photo preview and single-stream 1920x1080 Video) or when the target stream is not
        // write-combining VIDEO_ENCODER. For dual-stream 1080p VIDEO_ENCODER + 1280x960 preview,
        // staging through cacheable scratch DMABUF avoids ~44 ms/frame uncached WC readback while
        // still writing to the encoder buffer at full WC burst speed (~1.5 ms).
        if (!hasBlob && bestDmabufIdx >= 0 && (preq.buffers.size() == 1 || !bestIsEncoder)) {
            const CropRect cr = getCropRegion(preq.settings);
            if (cr.x == 0 && cr.y == 0 && cr.w == Imx230Camera::kFullW &&
                cr.h == Imx230Camera::kFullH) {
                preq.dmabufEligible = true;
                preq.dmabufIdx = bestDmabufIdx;
            }
        }

        {
            std::lock_guard<std::mutex> ql(mQueueLock);
            mPending.push_back(std::move(preq));
        }
        mQueueCv.notify_one();
        submitted++;
    }

    *out = submitted;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::flush() {
    std::lock_guard<std::mutex> l(mLock);
    if (mClosed) return errStatus(Status::INTERNAL_ERROR);
    {
        std::lock_guard<std::mutex> ql(mQueueLock);
        mFlushing = true;
    }
    mQueueCv.notify_all();
    // Wait until worker drains pending queue.
    for (int i = 0; i < 200; i++) {
        {
            std::lock_guard<std::mutex> ql(mQueueLock);
            if (mPending.empty() && mInFlightDmabuf == 0) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    {
        std::lock_guard<std::mutex> ql(mQueueLock);
        mFlushing = false;
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::signalStreamFlush(const std::vector<int32_t>&, int32_t) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CameraSession::switchToOffline(const std::vector<int32_t>&,
                                                  CameraOfflineSessionInfo*,
                                                  std::shared_ptr<ICameraOfflineSession>* out) {
    *out = nullptr;
    return errStatus(Status::ILLEGAL_ARGUMENT);
}

ndk::ScopedAStatus CameraSession::repeatingRequestEnd(int32_t, const std::vector<int32_t>&) {
    return ndk::ScopedAStatus::ok();
}

void CameraSession::updateFlashFromSettings(const std::vector<uint8_t>& settings,
                                            bool isStillCapture) {
    const uint8_t flashMode = getU8Setting(settings, ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
    const uint8_t aeMode = getU8Setting(settings, ANDROID_CONTROL_AE_MODE, ANDROID_CONTROL_AE_MODE_ON);
    const uint8_t precap = getU8Setting(settings, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER,
                                        ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE);
    const bool flashRequired =
            (aeMode == ANDROID_CONTROL_AE_MODE_ON_ALWAYS_FLASH ||
             (aeMode == ANDROID_CONTROL_AE_MODE_ON_AUTO_FLASH && mCamera.iso() >= 600));

    if (precap == ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_CANCEL) {
        mFlashArmedForStill = false;
        mFlashArmedFrames = 0;
    } else if (precap == ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_START && flashRequired) {
        mFlashArmedForStill = true;
        mFlashArmedFrames = 90;  // ~3 s timeout if app never submits still capture
    } else if (isStillCapture && flashRequired) {
        mFlashArmedForStill = true;
        mFlashArmedFrames = 10;
    } else if (mFlashArmedForStill && !isStillCapture) {
        if (--mFlashArmedFrames <= 0) mFlashArmedForStill = false;
    }

    const bool wantTorch =
            (flashMode == ANDROID_FLASH_MODE_TORCH || flashMode == ANDROID_FLASH_MODE_SINGLE ||
             mFlashArmedForStill);
    if (wantTorch != mTorchActive) {
        mProvider->setFlashHardware(wantTorch);
        mTorchActive = wantTorch;
    }
}

void CameraSession::run3AFromBuffer(const uint8_t* frame, size_t bytes,
                                    const std::vector<uint8_t>& settings) {
    const uint8_t precap = getU8Setting(settings, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER,
                                        ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE);
    const int32_t aeComp = getI32Setting(settings, ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, 0);
    const bool aeLock = (getU8Setting(settings, ANDROID_CONTROL_AE_LOCK,
                                      ANDROID_CONTROL_AE_LOCK_OFF) == ANDROID_CONTROL_AE_LOCK_ON);
    const bool awbLock = (getU8Setting(settings, ANDROID_CONTROL_AWB_LOCK,
                                       ANDROID_CONTROL_AWB_LOCK_OFF) == ANDROID_CONTROL_AWB_LOCK_ON);
    const MeteringRegion aeReg = getMeteringRegion(settings, ANDROID_CONTROL_AE_REGIONS);
    const uint8_t afMode = getU8Setting(settings, ANDROID_CONTROL_AF_MODE,
                                        ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE);
    const uint8_t afTrigger = getU8Setting(settings, ANDROID_CONTROL_AF_TRIGGER,
                                           ANDROID_CONTROL_AF_TRIGGER_IDLE);
    const float focusDist = getFloatSetting(settings, ANDROID_LENS_FOCUS_DISTANCE, 0.0f);
    const MeteringRegion afReg = getMeteringRegion(settings, ANDROID_CONTROL_AF_REGIONS);
    const bool oisOn =
            (getU8Setting(settings, ANDROID_LENS_OPTICAL_STABILIZATION_MODE,
                          ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON) ==
             ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON);
    int32_t minFps = 10;
    if (!settings.empty()) {
        const camera_metadata_t* rm = reinterpret_cast<const camera_metadata_t*>(settings.data());
        camera_metadata_ro_entry_t fe {};
        if (find_camera_metadata_ro_entry(rm, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &fe) == 0 &&
            fe.count >= 2) {
            minFps = fe.data.i32[0];
        }
    }
    const uint8_t aeMode = getU8Setting(settings, ANDROID_CONTROL_AE_MODE,
                                        ANDROID_CONTROL_AE_MODE_ON);
    const int32_t manualIso = getI32Setting(settings, ANDROID_SENSOR_SENSITIVITY, 0);
    const int64_t manualExpNs = getI64Setting(settings, ANDROID_SENSOR_EXPOSURE_TIME, 0);
    const uint8_t awbMode = getU8Setting(settings, ANDROID_CONTROL_AWB_MODE,
                                         ANDROID_CONTROL_AWB_MODE_AUTO);
    mCamera.update3A(frame, bytes, aeComp, aeLock, awbLock, precap, aeReg, afMode, afTrigger,
                     focusDist, afReg, oisOn, minFps, aeMode, manualIso, manualExpNs, awbMode);
}

bool CameraSession::isDmabufPreviewReq(const PendingRequest& req, int* outPreviewIdx) const {
    if (!mCamera.isDmabuf() || !req.dmabufEligible || req.dmabufIdx < 0 ||
        req.dmabufIdx >= static_cast<int>(req.buffers.size())) {
        return false;
    }
    if (outPreviewIdx) *outPreviewIdx = req.dmabufIdx;
    return true;
}

bool CameraSession::verifyDmabufLayout(int32_t streamId, buffer_handle_t handle, int w, int h) {
    if (mDmabufLayoutChecked && mDmabufCheckedStreamId == streamId) return mDmabufLayoutOk;
    mDmabufLayoutChecked = true;
    mDmabufCheckedStreamId = streamId;
    ::android::Rect rect(w, h);
    const uint64_t cpuRead = static_cast<uint64_t>(BufferUsage::CPU_READ_OFTEN);
    android_ycbcr ycbcr = mImporter.lockYCbCr(handle, cpuRead, rect);
    if (ycbcr.y && ycbcr.cb && ycbcr.cr) {
        const auto* yPtr = static_cast<const uint8_t*>(ycbcr.y);
        const auto* cbPtr = static_cast<const uint8_t*>(ycbcr.cb);
        const auto* crPtr = static_cast<const uint8_t*>(ycbcr.cr);
        const size_t uvOff = (cbPtr >= yPtr) ? static_cast<size_t>(cbPtr - yPtr) : 0;
        const bool compatNv12 =
                (ycbcr.ystride >= static_cast<size_t>(w) && (ycbcr.ystride % 8) == 0 &&
                 ycbcr.cstride == ycbcr.ystride && ycbcr.chroma_step == 2 &&
                 crPtr == cbPtr + 1 && uvOff >= ycbcr.ystride * static_cast<size_t>(h));
        int rf = mImporter.unlock(handle);
        if (rf >= 0) mImporter.closeFence(rf);

        if (compatNv12 &&
            (ycbcr.ystride != static_cast<size_t>(mCamera.pixYStride()) ||
             uvOff != mCamera.pixUvOff())) {
            mDmabufLayoutOk = mCamera.reconfigurePixDmabufLayout(ycbcr.ystride, uvOff);
        } else {
            mDmabufLayoutOk = compatNv12;
        }
        LOG(INFO) << "gralloc " << w << "x" << h << " layout check: yStride=" << ycbcr.ystride
                  << " cStride=" << ycbcr.cstride << " cStep=" << ycbcr.chroma_step
                  << " uvOff=" << uvOff
                  << " zeroCopy=" << (mDmabufLayoutOk ? "YES" : "NO");
    } else {
        mDmabufLayoutOk = false;
    }
    return mDmabufLayoutOk;
}

void CameraSession::completeDmabufReq(InFlightDmabuf& inf, int64_t tsNs) {
    const uint8_t afTrigger = getU8Setting(inf.req.settings, ANDROID_CONTROL_AF_TRIGGER,
                                           ANDROID_CONTROL_AF_TRIGGER_IDLE);
    const int pixW = mCamera.pixWidth();
    const int pixH = mCamera.pixHeight();
    const bool hasSiblings = inf.req.buffers.size() > 1;
    const bool need3A = mCamera.need3AUpdate(afTrigger);
    auto& pb = inf.req.buffers[inf.previewIdx];

    std::vector<BufferStatus> bufStatus(inf.req.buffers.size(), BufferStatus::ERROR);
    bufStatus[inf.previewIdx] = BufferStatus::OK;

    if ((need3A || hasSiblings) && pb.handle) {
        ::android::Rect rect(pixW, pixH);
        const uint64_t cpuRead = static_cast<uint64_t>(BufferUsage::CPU_READ_OFTEN);
        android_ycbcr srcYcbcr = mImporter.lockYCbCr(pb.handle, cpuRead, rect);
        if (srcYcbcr.y) {
            const auto* nv12Src = static_cast<const uint8_t*>(srcYcbcr.y);
            const size_t nv12Bytes =
                    mCamera.pixUvOff() + static_cast<size_t>(mCamera.pixYStride()) * (pixH / 2);
            if (need3A) {
                run3AFromBuffer(nv12Src, nv12Bytes, inf.req.settings);
            } else {
                mCamera.noteSkipped3AFrame();
            }
            if (hasSiblings) {
                const CropRect activeCrop = getCropRegion(inf.req.settings);
                const uint64_t cpuWrite = static_cast<uint64_t>(BufferUsage::CPU_WRITE_OFTEN);
                for (size_t i = 0; i < inf.req.buffers.size(); i++) {
                    if (static_cast<int>(i) == inf.previewIdx) continue;
                    auto& sib = inf.req.buffers[i];
                    if (sib.acquireFence >= 0) {
                        sync_wait(sib.acquireFence, 1000);
                        mImporter.closeFence(sib.acquireFence);
                        sib.acquireFence = -1;
                    }
                    Stream stream {};
                    {
                        std::lock_guard<std::mutex> l(mLock);
                        auto it = mStreams.find(sib.streamId);
                        if (it != mStreams.end()) stream = it->second;
                    }
                    if (stream.width > 0 && stream.height > 0 && sib.handle) {
                        ::android::Rect drect(stream.width, stream.height);
                        android_ycbcr dst = mImporter.lockYCbCr(sib.handle, cpuWrite, drect);
                        if (dst.y && dst.cb && dst.cr) {
                            mCamera.renderToYCbCr(nv12Src, dst, stream.width, stream.height,
                                                  activeCrop);
                            int drf = mImporter.unlock(sib.handle);
                            if (drf >= 0) mImporter.closeFence(drf);
                            bufStatus[i] = BufferStatus::OK;
                        }
                    }
                }
            }
            int rf = mImporter.unlock(pb.handle);
            if (rf >= 0) mImporter.closeFence(rf);
        } else {
            mCamera.noteSkipped3AFrame();
        }
    } else {
        mCamera.noteSkipped3AFrame();
    }

    NotifyMsg shutterMsg;
    ShutterMsg sm;
    sm.frameNumber = inf.req.frameNumber;
    sm.timestamp = tsNs;
    shutterMsg.set<NotifyMsg::Tag::shutter>(sm);
    mCallback->notify({shutterMsg});

    CaptureResult res;
    res.frameNumber = inf.req.frameNumber;
    res.inputBuffer.streamId = -1;
    res.partialResult = 1;
    for (size_t i = 0; i < inf.req.buffers.size(); i++) {
        StreamBuffer outBuf;
        outBuf.streamId = inf.req.buffers[i].streamId;
        outBuf.bufferId = inf.req.buffers[i].bufferId;
        outBuf.status = bufStatus[i];
        res.outputBuffers.push_back(std::move(outBuf));
    }

    const uint8_t flashState =
            mTorchActive ? ANDROID_FLASH_STATE_FIRED : ANDROID_FLASH_STATE_READY;
    std::vector<uint8_t> resMeta = buildResultMetadata(inf.req.settings, tsNs, flashState);
    {
        std::lock_guard<std::mutex> rl(mResultQueueLock);
        if (!resMeta.empty() &&
            mResultQueue->write(reinterpret_cast<const int8_t*>(resMeta.data()), resMeta.size())) {
            res.fmqResultSize = static_cast<int64_t>(resMeta.size());
        } else {
            res.fmqResultSize = 0;
            res.result.metadata = std::move(resMeta);
        }
        std::vector<CaptureResult> results;
        results.push_back(std::move(res));
        mCallback->processCaptureResult(results);
    }
}

void CameraSession::drainDmabufInFlight(std::deque<InFlightDmabuf>& inFlight) {
    while (!inFlight.empty()) {
        while (!inFlight.empty() && inFlight.front().dequeued) {
            completeDmabufReq(inFlight.front(), inFlight.front().tsNs);
            inFlight.pop_front();
        }
        if (inFlight.empty()) return;
        mCamera.ensureMinDmabufQueued();
        int64_t tsNs = 0;
        int slot = mCamera.dequeueDmabuf(&tsNs, 1500);
        if (slot < 0) {
            while (!inFlight.empty()) {
                failRequest(inFlight.front().req);
                inFlight.pop_front();
            }
            return;
        }
        if (slot < Imx230Camera::kNumScratchDmabufs) continue;
        // Mark matching in-flight slot ready, but ONLY emit notifyShutter/result in strict
        // monotonic FIFO frame order from the front of the queue (Camera3 requires strict
        // shutter ordering; completing a later frame ahead of an earlier one triggers fatal
        // Camera3-Device error 4).
        for (auto& inf : inFlight) {
            if (inf.slot == slot && !inf.dequeued) {
                inf.dequeued = true;
                inf.tsNs = tsNs;
                break;
            }
        }
        while (!inFlight.empty() && inFlight.front().dequeued) {
            completeDmabufReq(inFlight.front(), inFlight.front().tsNs);
            inFlight.pop_front();
        }
    }
}

void CameraSession::workerLoop() {
    std::deque<InFlightDmabuf> inFlight;
    for (;;) {
        // 1. Pipeline up to 3 compatible zero-copy DMABUF preview requests straight into VFE 4.6
        // (Ping + Pong + 1 pending so VFE never drops a frame at 31.71 fps sensor rate).
        if (mCamera.isDmabuf()) {
            while (inFlight.size() < 3) {
                PendingRequest cand;
                bool haveCand = false;
                bool stopping = false;
                {
                    std::unique_lock<std::mutex> ql(mQueueLock);
                    if (inFlight.empty()) {
                        mQueueCv.wait(ql, [this] { return mWorkerStop || !mPending.empty(); });
                    } else if (inFlight.size() == 1 && mPending.empty() && !mFlushing &&
                               !mWorkerStop) {
                        // Brief 2 ms wait so Aperture's next preview request fills the 2nd ping-pong slot.
                        mQueueCv.wait_for(ql, std::chrono::milliseconds(2),
                                          [this] { return mWorkerStop || mFlushing || !mPending.empty(); });
                    }
                    stopping = mFlushing || mWorkerStop;
                    if (!stopping && !mPending.empty()) {
                        int pidx = -1;
                        if (isDmabufPreviewReq(mPending.front(), &pidx)) {
                            cand = std::move(mPending.front());
                            mPending.pop_front();
                            haveCand = true;
                        }
                    }
                }
                if (stopping || !haveCand) break;

                const int pidx = cand.dmabufIdx;
                auto& pb = cand.buffers[pidx];
                if (pb.acquireFence >= 0) {
                    sync_wait(pb.acquireFence, 1000);
                    mImporter.closeFence(pb.acquireFence);
                    pb.acquireFence = -1;
                }
                if ((!mDmabufLayoutChecked || mDmabufCheckedStreamId != pb.streamId) &&
                    !inFlight.empty()) {
                    drainDmabufInFlight(inFlight);
                }
                if (mCamera.pixWidth() * 9 == mCamera.pixHeight() * 16 && !cand.settings.empty()) {
                    const camera_metadata_t* rm =
                            reinterpret_cast<const camera_metadata_t*>(cand.settings.data());
                    camera_metadata_ro_entry_t fe {};
                    if (find_camera_metadata_ro_entry(rm, ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
                                                      &fe) == 0 &&
                        fe.count >= 2) {
                        const bool want60 = (fe.data.i32[1] >= 50);
                        if (want60 != mCamera.isHighSpeed60()) {
                            drainDmabufInFlight(inFlight);
                            mCamera.setHighSpeed60(want60);
                        }
                    }
                }
                if (!verifyDmabufLayout(pb.streamId, pb.handle, mCamera.pixWidth(),
                                        mCamera.pixHeight())) {
                    drainDmabufInFlight(inFlight);
                    mCamera.switchDmabufToMmap();
                    processOne(cand);
                    break;
                }
                updateFlashFromSettings(cand.settings);
                // If this bufferId is already in-flight in the VFE ring, drain first so two
                // pending requests never alias the same DMABUF slot.
                for (const auto& existing : inFlight) {
                    if (existing.previewIdx >= 0 &&
                        existing.req.buffers[existing.previewIdx].bufferId == pb.bufferId) {
                        drainDmabufInFlight(inFlight);
                        break;
                    }
                }
                int slot = mCamera.queueDmabuf(pb.bufferId, pb.handle->data[0]);
                if (slot < 0) {
                    drainDmabufInFlight(inFlight);
                    mCamera.switchDmabufToMmap();
                    processOne(cand);
                    break;
                }
                InFlightDmabuf inf;
                inf.req = std::move(cand);
                inf.slot = slot;
                inf.previewIdx = pidx;
                inFlight.push_back(std::move(inf));
                {
                    std::lock_guard<std::mutex> ql(mQueueLock);
                    mInFlightDmabuf = inFlight.size();
                }
            }

            if (!inFlight.empty()) {
                mCamera.ensureMinDmabufQueued();
                int64_t tsNs = 0;
                int slot = mCamera.dequeueDmabuf(&tsNs, 2500);
                if (slot < 0) {
                    LOG(ERROR) << "dequeueDmabuf failed; failing in-flight preview";
                    while (!inFlight.empty()) {
                        failRequest(inFlight.front().req);
                        inFlight.pop_front();
                    }
                } else if (slot >= Imx230Camera::kNumScratchDmabufs) {
                    for (auto& inf : inFlight) {
                        if (inf.slot == slot && !inf.dequeued) {
                            inf.dequeued = true;
                            inf.tsNs = tsNs;
                            break;
                        }
                    }
                    while (!inFlight.empty() && inFlight.front().dequeued) {
                        completeDmabufReq(inFlight.front(), inFlight.front().tsNs);
                        inFlight.pop_front();
                    }
                }
                {
                    std::lock_guard<std::mutex> ql(mQueueLock);
                    mInFlightDmabuf = inFlight.size();
                }
                // Check if next queued request is non-DMABUF (e.g. 20 MP capture or zoom) or flushing.
                bool needNonDmabuf = false;
                {
                    std::lock_guard<std::mutex> ql(mQueueLock);
                    if (mFlushing || mWorkerStop) {
                        needNonDmabuf = true;
                    } else if (!mPending.empty()) {
                        int pidx = -1;
                        if (!isDmabufPreviewReq(mPending.front(), &pidx)) {
                            needNonDmabuf = true;
                        }
                    }
                }
                if (!needNonDmabuf) continue;
                drainDmabufInFlight(inFlight);
                {
                    std::lock_guard<std::mutex> ql(mQueueLock);
                    mInFlightDmabuf = inFlight.size();
                }
            }
        }

        PendingRequest req;
        bool shouldFail = false;
        {
            std::unique_lock<std::mutex> ql(mQueueLock);
            mQueueCv.wait(ql, [this] { return mWorkerStop || !mPending.empty(); });
            if (mPending.empty()) {
                if (mWorkerStop) break;
                continue;
            }
            req = std::move(mPending.front());
            mPending.pop_front();
            shouldFail = mFlushing || mWorkerStop;
        }
        if (shouldFail) {
            failRequest(req);
        } else {
            processOne(req);
        }
    }
}

void CameraSession::failRequest(PendingRequest& req) {
    NotifyMsg errMsg;
    ErrorMsg em;
    em.frameNumber = req.frameNumber;
    em.errorStreamId = -1;
    em.errorCode = ErrorCode::ERROR_REQUEST;
    errMsg.set<NotifyMsg::Tag::error>(em);
    mCallback->notify({errMsg});

    CaptureResult res;
    res.frameNumber = req.frameNumber;
    res.inputBuffer.streamId = -1;
    res.partialResult = 0;
    for (const auto& pb : req.buffers) {
        StreamBuffer sb;
        sb.streamId = pb.streamId;
        sb.bufferId = pb.bufferId;
        sb.status = BufferStatus::ERROR;
        if (pb.acquireFence >= 0) {
            native_handle_t* nh = native_handle_create(1, 0);
            nh->data[0] = pb.acquireFence;
            sb.releaseFence = ::android::dupToAidl(nh);
            native_handle_delete(nh);
            mImporter.closeFence(pb.acquireFence);
        }
        res.outputBuffers.push_back(std::move(sb));
    }
    std::vector<CaptureResult> results;
    results.push_back(std::move(res));
    mCallback->processCaptureResult(results);
}

std::vector<uint8_t> CameraSession::buildResultMetadata(const std::vector<uint8_t>& reqSettings,
                                                        int64_t timestampNs,
                                                        uint8_t flashState) const {
    camera_metadata_t* m = allocate_camera_metadata(64, 2048);
    auto add = [&](uint32_t tag, const void* data, size_t count) {
        add_camera_metadata_entry(m, tag, data, count);
    };

    const uint8_t aeMode = getU8Setting(reqSettings, ANDROID_CONTROL_AE_MODE, ANDROID_CONTROL_AE_MODE_ON);
    const uint8_t aeLock = getU8Setting(reqSettings, ANDROID_CONTROL_AE_LOCK, ANDROID_CONTROL_AE_LOCK_OFF);
    const int32_t aeComp = getI32Setting(reqSettings, ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, 0);
    uint8_t aeState = (aeLock == ANDROID_CONTROL_AE_LOCK_ON)
                              ? ANDROID_CONTROL_AE_STATE_LOCKED
                              : mCamera.aeState();
    if (aeLock != ANDROID_CONTROL_AE_LOCK_ON && !mTorchActive &&
        aeMode == ANDROID_CONTROL_AE_MODE_ON_AUTO_FLASH &&
        aeState == ANDROID_CONTROL_AE_STATE_CONVERGED && mCamera.iso() >= 600) {
        aeState = ANDROID_CONTROL_AE_STATE_FLASH_REQUIRED;
    }
    const uint8_t afMode = getU8Setting(reqSettings, ANDROID_CONTROL_AF_MODE,
                                        ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE);
    const uint8_t afState = mCamera.afState();
    const uint8_t awbMode = getU8Setting(reqSettings, ANDROID_CONTROL_AWB_MODE, ANDROID_CONTROL_AWB_MODE_AUTO);
    const uint8_t awbLock = getU8Setting(reqSettings, ANDROID_CONTROL_AWB_LOCK, ANDROID_CONTROL_AWB_LOCK_OFF);
    const uint8_t awbState = (awbLock == ANDROID_CONTROL_AWB_LOCK_ON)
                                     ? ANDROID_CONTROL_AWB_STATE_LOCKED
                                     : ANDROID_CONTROL_AWB_STATE_CONVERGED;
    const uint8_t sceneMode = getU8Setting(reqSettings, ANDROID_CONTROL_SCENE_MODE,
                                           ANDROID_CONTROL_SCENE_MODE_DISABLED);
    const uint8_t ctrlMode = (sceneMode == ANDROID_CONTROL_SCENE_MODE_HDR)
                                     ? ANDROID_CONTROL_MODE_USE_SCENE_MODE
                                     : ANDROID_CONTROL_MODE_AUTO;
    const uint8_t flashMode = getU8Setting(reqSettings, ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
    const uint8_t lensState = mCamera.lensState();
    const float focusDist = mCamera.focusDistanceDiopters();
    const uint8_t oisMode = mCamera.oisEnabled() ? ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON
                                                 : ANDROID_LENS_OPTICAL_STABILIZATION_MODE_OFF;
    const float focalLen = 4.5f;
    const float aperture = 1.9f;
    const int64_t expNs = mCamera.exposureNs();
    const int32_t iso = mCamera.iso();
    int32_t fpsRange[2] = {10, 30};
    if (!reqSettings.empty()) {
        const camera_metadata_t* rm = reinterpret_cast<const camera_metadata_t*>(reqSettings.data());
        camera_metadata_ro_entry_t fe {};
        if (find_camera_metadata_ro_entry(rm, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &fe) == 0 &&
            fe.count >= 2) {
            fpsRange[0] = fe.data.i32[0];
            fpsRange[1] = fe.data.i32[1];
        }
    }
    const CropRect cr = getCropRegion(reqSettings);
    const int32_t cropRegion[] = {cr.x, cr.y, cr.w, cr.h};
    const MeteringRegion aeReg = getMeteringRegion(reqSettings, ANDROID_CONTROL_AE_REGIONS);
    const int32_t aeRegArr[] = {aeReg.x0, aeReg.y0, aeReg.x1, aeReg.y1, aeReg.weight};
    const MeteringRegion afReg = getMeteringRegion(reqSettings, ANDROID_CONTROL_AF_REGIONS);
    const int32_t afRegArr[] = {afReg.x0, afReg.y0, afReg.x1, afReg.y1, afReg.weight};
    const uint8_t jpegQuality = getU8Setting(reqSettings, ANDROID_JPEG_QUALITY, 95);
    const int32_t jpegOrient = getI32Setting(reqSettings, ANDROID_JPEG_ORIENTATION, 0);
    const int32_t thumbSize[] = {0, 0};
    const uint8_t pipelineDepth = 2;

    add(ANDROID_SENSOR_TIMESTAMP, &timestampNs, 1);
    add(ANDROID_SENSOR_EXPOSURE_TIME, &expNs, 1);
    add(ANDROID_SENSOR_SENSITIVITY, &iso, 1);
    const int32_t postRawBoost = 100;
    add(ANDROID_CONTROL_POST_RAW_SENSITIVITY_BOOST, &postRawBoost, 1);
    const float dynBlack[4] = {64.0f, 64.0f, 64.0f, 64.0f};
    const int32_t dynWhite = 1023;
    const camera_metadata_rational_t neutral[3] = {
            {10000, std::max(1000, static_cast<int32_t>(mCamera.rGain() * 10000.0f + 0.5f))},
            {10000, 10000},
            {10000, std::max(1000, static_cast<int32_t>(mCamera.bGain() * 10000.0f + 0.5f))},
    };
    const double isoScale = static_cast<double>(std::max(100, iso)) / 100.0;
    const double sNoise = 1.8e-4 * isoScale;
    const double oNoise = 2.0e-6 * isoScale * isoScale;
    const double noiseProfile[8] = {sNoise, oNoise, sNoise, oNoise, sNoise, oNoise, sNoise, oNoise};
    add(ANDROID_SENSOR_DYNAMIC_BLACK_LEVEL, dynBlack, 4);
    add(ANDROID_SENSOR_DYNAMIC_WHITE_LEVEL, &dynWhite, 1);
    add(ANDROID_SENSOR_NEUTRAL_COLOR_POINT, neutral, 3);
    add(ANDROID_SENSOR_NOISE_PROFILE, noiseProfile, 8);
    add(ANDROID_CONTROL_MODE, &ctrlMode, 1);
    add(ANDROID_CONTROL_SCENE_MODE, &sceneMode, 1);
    add(ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, &aeComp, 1);
    add(ANDROID_CONTROL_AE_LOCK, &aeLock, 1);
    add(ANDROID_CONTROL_AE_MODE, &aeMode, 1);
    add(ANDROID_CONTROL_AE_REGIONS, aeRegArr, 5);
    add(ANDROID_CONTROL_AE_STATE, &aeState, 1);
    add(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, fpsRange, 2);
    add(ANDROID_CONTROL_AF_MODE, &afMode, 1);
    add(ANDROID_CONTROL_AF_REGIONS, afRegArr, 5);
    add(ANDROID_CONTROL_AF_STATE, &afState, 1);
    add(ANDROID_CONTROL_AWB_LOCK, &awbLock, 1);
    add(ANDROID_CONTROL_AWB_MODE, &awbMode, 1);
    add(ANDROID_CONTROL_AWB_STATE, &awbState, 1);
    add(ANDROID_FLASH_MODE, &flashMode, 1);
    add(ANDROID_FLASH_STATE, &flashState, 1);
    add(ANDROID_LENS_STATE, &lensState, 1);
    add(ANDROID_LENS_FOCUS_DISTANCE, &focusDist, 1);
    add(ANDROID_LENS_OPTICAL_STABILIZATION_MODE, &oisMode, 1);
    add(ANDROID_LENS_FOCAL_LENGTH, &focalLen, 1);
    add(ANDROID_LENS_APERTURE, &aperture, 1);
    add(ANDROID_SCALER_CROP_REGION, cropRegion, 4);
    add(ANDROID_JPEG_QUALITY, &jpegQuality, 1);
    add(ANDROID_JPEG_ORIENTATION, &jpegOrient, 1);
    add(ANDROID_JPEG_THUMBNAIL_SIZE, thumbSize, 2);
    add(ANDROID_REQUEST_PIPELINE_DEPTH, &pipelineDepth, 1);

    return serializeMetadata(m);
}

void CameraSession::processOne(PendingRequest& req) {
    // Check whether any requested BLOB stream needs native 20 MP (5344x4016) capture.
    const int previewSrcW = mCamera.isHwIsp() ? mCamera.pixWidth() : Imx230Camera::kRawW;
    const int previewSrcH = mCamera.isHwIsp() ? mCamera.pixHeight() : Imx230Camera::kRawH;
    bool hasBlobStream = false;
    bool needFull20MP = false;
    {
        std::lock_guard<std::mutex> l(mLock);
        for (const auto& pb : req.buffers) {
            auto it = mStreams.find(pb.streamId);
            if (it != mStreams.end()) {
                if (it->second.format == PixelFormat::BLOB) {
                    hasBlobStream = true;
                    if (it->second.width > previewSrcW || it->second.height > previewSrcH) {
                        needFull20MP = true;
                    }
                } else if (it->second.format == PixelFormat::RAW16) {
                    hasBlobStream = true;
                    needFull20MP = true;
                }
            }
        }
    }

    // Handle flash/torch requested by the capture request (including ALWAYS/AUTO flash still).
    const bool wasTorchActive = mTorchActive;
    updateFlashFromSettings(req.settings, hasBlobStream);
    const bool flashJustFired = mTorchActive && !wasTorchActive && hasBlobStream;
    const bool firedFlashThisStill = mTorchActive && hasBlobStream;

    // If running in DMABUF mode and this is NOT a 20 MP capture (e.g. dual-stream WC
    // VIDEO_ENCODER + viewfinder preview, digital zoom, or video snapshot), switch cleanly
    // to cached V4L2_MEMORY_MMAP so CPU reads never stall on write-combining encoder buffers.
    if (mCamera.isDmabuf() && !needFull20MP) {
        mCamera.switchDmabufToMmap();
    }

    const uint8_t* raw = nullptr;
    size_t rawBytes = 0;
    int64_t tsNs = 0;
    int bufIdx = -1;
    std::vector<uint8_t> fullResRaw;
    bool releasedEarly = false;

    const uint8_t reqSceneMode = getU8Setting(req.settings, ANDROID_CONTROL_SCENE_MODE,
                                              ANDROID_CONTROL_SCENE_MODE_DISABLED);
    const bool wantHdrStill = (reqSceneMode == ANDROID_CONTROL_SCENE_MODE_HDR);

    if (mCamera.isDmabuf() && needFull20MP) {
        // Zero-copy DMABUF path for a 20 MP still capture: fill any accompanying 1280x960 preview
        // buffer directly via VFE DMABUF first, finish any active CDAF sweep on scratch buffers,
        // then switch to native 20 MP RDI0.
        for (auto& pb : req.buffers) {
            Stream stream {};
            {
                std::lock_guard<std::mutex> l(mLock);
                auto it = mStreams.find(pb.streamId);
                if (it != mStreams.end()) stream = it->second;
            }
            if (stream.format == PixelFormat::BLOB || stream.format == PixelFormat::RAW16) continue;
            if (pb.acquireFence >= 0) {
                sync_wait(pb.acquireFence, 1000);
                mImporter.closeFence(pb.acquireFence);
                pb.acquireFence = -1;
            }
            if (pb.handle && pb.handle->numFds >= 1 && pb.handle->data[0] >= 0 &&
                stream.width == Imx230Camera::kPixW && stream.height == Imx230Camera::kPixH &&
                verifyDmabufLayout(pb.streamId, pb.handle, stream.width, stream.height)) {
                int slot = mCamera.queueDmabuf(pb.bufferId, pb.handle->data[0]);
                if (slot >= 0) {
                    mCamera.ensureMinDmabufQueued();
                    for (int tries = 0; tries < 6; tries++) {
                        int dq = mCamera.dequeueDmabuf(&tsNs, 1500);
                        if (dq < 0) break;
                        if (dq == slot) break;
                    }
                }
            }
        }
        if (tsNs == 0) {
            mCamera.ensureMinDmabufQueued();
            mCamera.dequeueDmabuf(&tsNs, 1000);
        }
        releasedEarly = true;

        // Send SHUTTER notify immediately.
        NotifyMsg shutterMsg;
        ShutterMsg sm;
        sm.frameNumber = req.frameNumber;
        sm.timestamp = tsNs;
        shutterMsg.set<NotifyMsg::Tag::shutter>(sm);
        mCallback->notify({shutterMsg});

        // Finish active BU242xx CDAF sweep or flash-lit AE settling on scratch DMABUFs before 20 MP.
        const int settleTarget = flashJustFired ? 6 : 0;
        for (int waitF = 0; waitF < 25 && (mCamera.isAfScanning() || waitF < settleTarget);
             waitF++) {
            mCamera.ensureMinDmabufQueued();
            int64_t wts = 0;
            int dq = mCamera.dequeueDmabuf(&wts, 100);
            if (dq < 0) break;
            const uint8_t* sp = mCamera.scratchDmabufPtr(dq);
            if (sp) {
                run3AFromBuffer(sp,
                                static_cast<size_t>(mCamera.pixWidth()) * mCamera.pixHeight() * 3 / 2,
                                req.settings);
            }
        }

        if (!mCamera.captureFullResFrame(fullResRaw, wantHdrStill)) {
            LOG(WARNING) << "20 MP switch failed in DMABUF mode";
        }
        if (mFlashArmedForStill) {
            const uint8_t fm =
                    getU8Setting(req.settings, ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
            mFlashArmedForStill = false;
            mFlashArmedFrames = 0;
            if (fm != ANDROID_FLASH_MODE_TORCH && mTorchActive) {
                mProvider->setFlashHardware(false);
                mTorchActive = false;
            }
        }
    } else {
        bufIdx = mCamera.acquireFrame(&raw, &rawBytes, &tsNs, 2500);
        if (bufIdx < 0 || !raw) {
            LOG(ERROR) << "acquireFrame failed on frame " << req.frameNumber;
            failRequest(req);
            return;
        }

        run3AFromBuffer(raw, rawBytes, req.settings);

        // Send SHUTTER notify first (required by Camera3 spec).
        NotifyMsg shutterMsg;
        ShutterMsg sm;
        sm.frameNumber = req.frameNumber;
        sm.timestamp = tsNs;
        shutterMsg.set<NotifyMsg::Tag::shutter>(sm);
        mCallback->notify({shutterMsg});

        const CropRect activeCrop = getCropRegion(req.settings);
        if (needFull20MP) {
            for (auto& pb : req.buffers) {
                Stream stream {};
                {
                    std::lock_guard<std::mutex> l(mLock);
                    auto it = mStreams.find(pb.streamId);
                    if (it != mStreams.end()) stream = it->second;
                }
                if (stream.format == PixelFormat::BLOB || stream.format == PixelFormat::RAW16) continue;
                if (pb.acquireFence >= 0) {
                    sync_wait(pb.acquireFence, 1000);
                    mImporter.closeFence(pb.acquireFence);
                    pb.acquireFence = -1;
                }
                if (stream.width > 0 && stream.height > 0 && pb.handle) {
                    ::android::Rect rect(stream.width, stream.height);
                    const uint64_t cpuWrite = static_cast<uint64_t>(BufferUsage::CPU_WRITE_OFTEN);
                    android_ycbcr ycbcr = mImporter.lockYCbCr(pb.handle, cpuWrite, rect);
                    if (ycbcr.y && ycbcr.cb && ycbcr.cr) {
                        mCamera.renderToYCbCr(raw, ycbcr, stream.width, stream.height, activeCrop);
                        int rf = mImporter.unlock(pb.handle);
                        if (rf >= 0) mImporter.closeFence(rf);
                    }
                }
            }
            mCamera.releaseFrame(bufIdx);
            releasedEarly = true;

            for (int waitF = 0; waitF < 25 && mCamera.isAfScanning(); waitF++) {
                const uint8_t* wf = nullptr;
                size_t wb = 0;
                int64_t wts = 0;
                int widx = mCamera.acquireFrame(&wf, &wb, &wts, 100);
                if (widx < 0 || !wf) break;
                run3AFromBuffer(wf, wb, req.settings);
                mCamera.releaseFrame(widx);
            }

            if (!mCamera.captureFullResFrame(fullResRaw, wantHdrStill)) {
                LOG(WARNING) << "20 MP switch failed; falling back to next preview frame";
            }
        }
    }

    const uint8_t jpegQuality = getU8Setting(req.settings, ANDROID_JPEG_QUALITY, 95);
    const int32_t jpegOrient = getI32Setting(req.settings, ANDROID_JPEG_ORIENTATION, 0);
    const CropRect activeCrop = getCropRegion(req.settings);

    CaptureResult res;
    res.frameNumber = req.frameNumber;
    res.inputBuffer.streamId = -1;
    res.partialResult = 1;

    for (auto& pb : req.buffers) {
        if (pb.acquireFence >= 0) {
            sync_wait(pb.acquireFence, 1000);
            mImporter.closeFence(pb.acquireFence);
            pb.acquireFence = -1;
        }

        StreamBuffer outBuf;
        outBuf.streamId = pb.streamId;
        outBuf.bufferId = pb.bufferId;
        outBuf.status = BufferStatus::ERROR;

        Stream stream {};
        {
            std::lock_guard<std::mutex> l(mLock);
            auto it = mStreams.find(pb.streamId);
            if (it != mStreams.end()) stream = it->second;
        }

        if (stream.width > 0 && stream.height > 0 && pb.handle) {
            if (stream.format == PixelFormat::BLOB) {
                const size_t blobSize =
                        stream.bufferSize > 0 ? static_cast<size_t>(stream.bufferSize)
                                              : static_cast<size_t>(kMaxJpegSize);
                buffer_handle_t h = pb.handle;
                const uint64_t cpuWrite = static_cast<uint64_t>(BufferUsage::CPU_WRITE_OFTEN);
                void* ptr = mImporter.lock(h, cpuWrite, blobSize);
                if (ptr && blobSize > sizeof(CameraBlob)) {
                    uint8_t* dst = static_cast<uint8_t*>(ptr);
                    size_t maxJpeg = blobSize - sizeof(CameraBlob);
                    size_t jpegBytes = 0;
                    int jpgSrcW = previewSrcW;
                    int jpgSrcH = previewSrcH;
                    if (!fullResRaw.empty()) {
                        jpgSrcW = Imx230Camera::kFullW;
                        jpgSrcH = Imx230Camera::kFullH;
                        jpegBytes = mCamera.renderToJpeg(fullResRaw.data(), jpgSrcW, jpgSrcH,
                                                         stream.width, stream.height, jpegQuality,
                                                         jpegOrient, activeCrop, dst, maxJpeg);
                    } else if (!releasedEarly && raw) {
                        if (mCamera.isHwIsp()) {
                            jpegBytes = mCamera.renderNv12ToJpeg(raw, Imx230Camera::kPixW,
                                                                 Imx230Camera::kPixH, stream.width,
                                                                 stream.height, jpegQuality,
                                                                 jpegOrient, activeCrop, dst,
                                                                 maxJpeg);
                        } else {
                            jpegBytes = mCamera.renderToJpeg(raw, Imx230Camera::kRawW,
                                                             Imx230Camera::kRawH, stream.width,
                                                             stream.height, jpegQuality, jpegOrient,
                                                             activeCrop, dst, maxJpeg);
                        }
                    }
                    if (jpegBytes > 0) {
                        CameraBlob blob;
                        blob.blobId = CameraBlobId::JPEG;
                        blob.blobSizeBytes = static_cast<int32_t>(jpegBytes);
                        memcpy(dst + blobSize - sizeof(CameraBlob), &blob, sizeof(CameraBlob));
                        outBuf.status = BufferStatus::OK;
                        LOG(INFO) << "captured JPEG " << stream.width << "x" << stream.height
                                  << " from " << jpgSrcW << "x" << jpgSrcH << " (" << jpegBytes
                                  << " B, orient=" << jpegOrient << ")";
                    }
                    int relFence = mImporter.unlock(h);
                    if (relFence >= 0) {
                        native_handle_t* nh = native_handle_create(1, 0);
                        nh->data[0] = relFence;
                        outBuf.releaseFence = ::android::dupToAidl(nh);
                        native_handle_delete(nh);
                        mImporter.closeFence(relFence);
                    }
                } else {
                    LOG(ERROR) << "lock BLOB failed for stream " << pb.streamId;
                }
            } else if (stream.format == PixelFormat::RAW16) {
                ::android::Rect rect(stream.width, stream.height);
                buffer_handle_t h = pb.handle;
                const uint64_t cpuWrite = static_cast<uint64_t>(BufferUsage::CPU_WRITE_OFTEN);
                void* ptr = mImporter.lock(h, cpuWrite, rect);
                if (ptr && !fullResRaw.empty() && stream.width == Imx230Camera::kFullW &&
                    stream.height == Imx230Camera::kFullH) {
                    uint32_t strideBytes = 0;
                    if (mImporter.getMonoPlanarStrideBytes(h, &strideBytes) != 0 ||
                        strideBytes < static_cast<uint32_t>(stream.width) * 2) {
                        strideBytes = static_cast<uint32_t>(stream.width) * 2;
                    }
                    mCamera.unpackRaw12ToRaw16(fullResRaw.data(), stream.width, stream.height,
                                               static_cast<uint8_t*>(ptr), strideBytes);
                    outBuf.status = BufferStatus::OK;
                    LOG(INFO) << "captured RAW16 DNG buffer " << stream.width << "x"
                              << stream.height << " (stride=" << strideBytes << " B)";
                } else {
                    LOG(ERROR) << "RAW16 lock or capture failed for stream " << pb.streamId;
                }
                if (ptr) {
                    int relFence = mImporter.unlock(h);
                    if (relFence >= 0) {
                        native_handle_t* nh = native_handle_create(1, 0);
                        nh->data[0] = relFence;
                        outBuf.releaseFence = ::android::dupToAidl(nh);
                        native_handle_delete(nh);
                        mImporter.closeFence(relFence);
                    }
                }
            } else if (releasedEarly) {
                outBuf.status = BufferStatus::OK;
            } else {
                ::android::Rect rect(stream.width, stream.height);
                buffer_handle_t h = pb.handle;
                const uint64_t cpuWrite = static_cast<uint64_t>(BufferUsage::CPU_WRITE_OFTEN);
                android_ycbcr ycbcr = mImporter.lockYCbCr(h, cpuWrite, rect);
                if (ycbcr.y && ycbcr.cb && ycbcr.cr) {
                    mCamera.renderToYCbCr(raw, ycbcr, stream.width, stream.height, activeCrop);
                    outBuf.status = BufferStatus::OK;
                    int relFence = mImporter.unlock(h);
                    if (relFence >= 0) {
                        native_handle_t* nh = native_handle_create(1, 0);
                        nh->data[0] = relFence;
                        outBuf.releaseFence = ::android::dupToAidl(nh);
                        native_handle_delete(nh);
                        mImporter.closeFence(relFence);
                    }
                } else {
                    LOG(ERROR) << "lockYCbCr failed for stream " << pb.streamId;
                }
            }
        }
        res.outputBuffers.push_back(std::move(outBuf));
    }

    if (!releasedEarly) {
        mCamera.releaseFrame(bufIdx);
    }

    if (hasBlobStream && mFlashArmedForStill) {
        const uint8_t fm =
                getU8Setting(req.settings, ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
        mFlashArmedForStill = false;
        mFlashArmedFrames = 0;
        if (fm != ANDROID_FLASH_MODE_TORCH && mTorchActive) {
            mProvider->setFlashHardware(false);
            mTorchActive = false;
        }
    }

    const uint8_t flashState = (mTorchActive || firedFlashThisStill)
                                       ? ANDROID_FLASH_STATE_FIRED
                                       : ANDROID_FLASH_STATE_READY;
    std::vector<uint8_t> resMeta = buildResultMetadata(req.settings, tsNs, flashState);

    {
        std::lock_guard<std::mutex> rl(mResultQueueLock);
        if (!resMeta.empty() &&
            mResultQueue->write(reinterpret_cast<const int8_t*>(resMeta.data()), resMeta.size())) {
            res.fmqResultSize = static_cast<int64_t>(resMeta.size());
        } else {
            res.fmqResultSize = 0;
            res.result.metadata = std::move(resMeta);
        }
        std::vector<CaptureResult> results;
        results.push_back(std::move(res));
        mCallback->processCaptureResult(results);
    }
}

}  // namespace aidl::android::hardware::camera::provider::implementation
