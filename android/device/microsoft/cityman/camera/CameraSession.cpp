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

    out->resize(cfg.streams.size());
    int bestYuvW = 0, bestYuvH = 0;
    bool hasVideoEncoder = false;
    for (size_t i = 0; i < cfg.streams.size(); i++) {
        const Stream& s = cfg.streams[i];
        HalStream& hs = (*out)[i];
        hs.id = s.id;
        hs.overrideDataSpace = s.dataSpace;
        hs.producerUsage = static_cast<BufferUsage>(static_cast<int64_t>(s.usage) |
                                                    static_cast<int64_t>(BufferUsage::CPU_WRITE_OFTEN) |
                                                    static_cast<int64_t>(BufferUsage::CAMERA_OUTPUT));
        hs.consumerUsage = static_cast<BufferUsage>(0);
        hs.maxBuffers = 4;

        Stream saved = s;
        switch (s.format) {
            case PixelFormat::BLOB:
            case PixelFormat::YCBCR_420_888:
            case PixelFormat::YV12:
                hs.overrideFormat = s.format;
                break;
            case PixelFormat::IMPLEMENTATION_DEFINED:
                hs.overrideFormat = PixelFormat::YCBCR_420_888;
                saved.format = PixelFormat::YCBCR_420_888;
                break;
            default:
                LOG(ERROR) << "unsupported stream format " << static_cast<int32_t>(s.format);
                return errStatus(Status::ILLEGAL_ARGUMENT);
        }
        if (saved.format != PixelFormat::BLOB &&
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

    mCamera.setPreferredPixSize(bestYuvW, bestYuvH, hasVideoEncoder);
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
            if (mPending.empty()) break;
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

void CameraSession::workerLoop() {
    for (;;) {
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
    camera_metadata_t* m = allocate_camera_metadata(48, 1024);
    auto add = [&](uint32_t tag, const void* data, size_t count) {
        add_camera_metadata_entry(m, tag, data, count);
    };

    const uint8_t aeMode = getU8Setting(reqSettings, ANDROID_CONTROL_AE_MODE, ANDROID_CONTROL_AE_MODE_ON);
    const uint8_t aeLock = getU8Setting(reqSettings, ANDROID_CONTROL_AE_LOCK, ANDROID_CONTROL_AE_LOCK_OFF);
    const int32_t aeComp = getI32Setting(reqSettings, ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, 0);
    const uint8_t aeState = (aeLock == ANDROID_CONTROL_AE_LOCK_ON)
                                    ? ANDROID_CONTROL_AE_STATE_LOCKED
                                    : mCamera.aeState();
    const uint8_t afMode = getU8Setting(reqSettings, ANDROID_CONTROL_AF_MODE,
                                        ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE);
    const uint8_t afState = mCamera.afState();
    const uint8_t awbMode = getU8Setting(reqSettings, ANDROID_CONTROL_AWB_MODE, ANDROID_CONTROL_AWB_MODE_AUTO);
    const uint8_t awbLock = getU8Setting(reqSettings, ANDROID_CONTROL_AWB_LOCK, ANDROID_CONTROL_AWB_LOCK_OFF);
    const uint8_t awbState = (awbLock == ANDROID_CONTROL_AWB_LOCK_ON)
                                     ? ANDROID_CONTROL_AWB_STATE_LOCKED
                                     : ANDROID_CONTROL_AWB_STATE_CONVERGED;
    const uint8_t ctrlMode = ANDROID_CONTROL_MODE_AUTO;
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
    add(ANDROID_CONTROL_MODE, &ctrlMode, 1);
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
    // Handle flash/torch requested by the capture request (including precapture flash).
    const uint8_t flashMode = getU8Setting(req.settings, ANDROID_FLASH_MODE, ANDROID_FLASH_MODE_OFF);
    const uint8_t aeMode = getU8Setting(req.settings, ANDROID_CONTROL_AE_MODE, ANDROID_CONTROL_AE_MODE_ON);
    const uint8_t precap = getU8Setting(req.settings, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER,
                                        ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE);
    const bool wantTorch =
            (flashMode == ANDROID_FLASH_MODE_TORCH || flashMode == ANDROID_FLASH_MODE_SINGLE ||
             (aeMode == ANDROID_CONTROL_AE_MODE_ON_AUTO_FLASH &&
              precap == ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_START));
    if (wantTorch != mTorchActive) {
        mProvider->setFlashHardware(wantTorch);
        mTorchActive = wantTorch;
    }

    const uint8_t* raw = nullptr;
    size_t rawBytes = 0;
    int64_t tsNs = 0;
    int bufIdx = mCamera.acquireFrame(&raw, &rawBytes, &tsNs, 2500);
    if (bufIdx < 0 || !raw) {
        LOG(ERROR) << "acquireFrame failed on frame " << req.frameNumber;
        failRequest(req);
        return;
    }

    // Update AE, AWB, and ROHM BU242xx AF/OIS from the live raw frame.
    const int32_t aeComp = getI32Setting(req.settings, ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, 0);
    const bool aeLock = (getU8Setting(req.settings, ANDROID_CONTROL_AE_LOCK,
                                      ANDROID_CONTROL_AE_LOCK_OFF) == ANDROID_CONTROL_AE_LOCK_ON);
    const bool awbLock = (getU8Setting(req.settings, ANDROID_CONTROL_AWB_LOCK,
                                       ANDROID_CONTROL_AWB_LOCK_OFF) == ANDROID_CONTROL_AWB_LOCK_ON);
    const MeteringRegion aeReg = getMeteringRegion(req.settings, ANDROID_CONTROL_AE_REGIONS);
    const uint8_t afMode = getU8Setting(req.settings, ANDROID_CONTROL_AF_MODE,
                                        ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE);
    const uint8_t afTrigger = getU8Setting(req.settings, ANDROID_CONTROL_AF_TRIGGER,
                                           ANDROID_CONTROL_AF_TRIGGER_IDLE);
    const float focusDist = getFloatSetting(req.settings, ANDROID_LENS_FOCUS_DISTANCE, 0.0f);
    const MeteringRegion afReg = getMeteringRegion(req.settings, ANDROID_CONTROL_AF_REGIONS);
    const bool oisOn =
            (getU8Setting(req.settings, ANDROID_LENS_OPTICAL_STABILIZATION_MODE,
                          ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON) ==
             ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON);
    int32_t minFps = 10;
    if (!req.settings.empty()) {
        const camera_metadata_t* rm =
                reinterpret_cast<const camera_metadata_t*>(req.settings.data());
        camera_metadata_ro_entry_t fe {};
        if (find_camera_metadata_ro_entry(rm, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &fe) == 0 &&
            fe.count >= 2) {
            minFps = fe.data.i32[0];
        }
    }
    mCamera.update3A(raw, rawBytes, aeComp, aeLock, awbLock, precap, aeReg, afMode, afTrigger,
                     focusDist, afReg, oisOn, minFps);

    // Send SHUTTER notify first (required by Camera3 spec).
    NotifyMsg shutterMsg;
    ShutterMsg sm;
    sm.frameNumber = req.frameNumber;
    sm.timestamp = tsNs;
    shutterMsg.set<NotifyMsg::Tag::shutter>(sm);
    mCallback->notify({shutterMsg});

    const uint8_t jpegQuality = getU8Setting(req.settings, ANDROID_JPEG_QUALITY, 95);
    const int32_t jpegOrient = getI32Setting(req.settings, ANDROID_JPEG_ORIENTATION, 0);
    const CropRect activeCrop = getCropRegion(req.settings);

    // Check whether any requested BLOB stream needs native 20 MP (5344x4016) capture.
    const int previewSrcW = mCamera.isHwIsp() ? mCamera.pixWidth() : Imx230Camera::kRawW;
    const int previewSrcH = mCamera.isHwIsp() ? mCamera.pixHeight() : Imx230Camera::kRawH;
    bool needFull20MP = false;
    {
        std::lock_guard<std::mutex> l(mLock);
        for (const auto& pb : req.buffers) {
            auto it = mStreams.find(pb.streamId);
            if (it != mStreams.end() && it->second.format == PixelFormat::BLOB &&
                (it->second.width > previewSrcW || it->second.height > previewSrcH)) {
                needFull20MP = true;
                break;
            }
        }
    }

    std::vector<uint8_t> fullResRaw;
    bool releasedEarly = false;
    if (needFull20MP) {
        // Fill any YCbCr preview buffer from the already-acquired preview frame first.
        for (auto& pb : req.buffers) {
            Stream stream {};
            {
                std::lock_guard<std::mutex> l(mLock);
                auto it = mStreams.find(pb.streamId);
                if (it != mStreams.end()) stream = it->second;
            }
            if (stream.format == PixelFormat::BLOB) continue;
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

        // If BU242xx CDAF is mid-sweep, finish locking (up to ~0.8 s) before switching to 20 MP.
        for (int waitF = 0; waitF < 25 && mCamera.isAfScanning(); waitF++) {
            const uint8_t* wf = nullptr;
            size_t wb = 0;
            int64_t wts = 0;
            int widx = mCamera.acquireFrame(&wf, &wb, &wts, 100);
            if (widx < 0 || !wf) break;
            mCamera.update3A(wf, wb, aeComp, aeLock, awbLock, precap, aeReg, afMode,
                             ANDROID_CONTROL_AF_TRIGGER_IDLE, focusDist, afReg, oisOn, minFps);
            mCamera.releaseFrame(widx);
        }

        if (!mCamera.captureFullResFrame(fullResRaw)) {
            LOG(WARNING) << "20 MP switch failed; falling back to next preview frame";
        }
    }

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

    const uint8_t flashState =
            mTorchActive ? ANDROID_FLASH_STATE_FIRED : ANDROID_FLASH_STATE_READY;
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
