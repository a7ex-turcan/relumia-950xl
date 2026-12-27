/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * AIDL ICameraDeviceSession V1 implementation backed by Imx230Camera (#16).
 */
#pragma once

#include "Imx230Camera.h"

#include <HandleImporter.h>
#include <aidl/android/hardware/camera/device/BnCameraDeviceSession.h>
#include <aidl/android/hardware/camera/device/ICameraDeviceCallback.h>
#include <fmq/AidlMessageQueue.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace aidl::android::hardware::camera::provider::implementation {

class TorchProvider;

using ::aidl::android::hardware::camera::device::BnCameraDeviceSession;
using ::aidl::android::hardware::camera::device::BufferCache;
using ::aidl::android::hardware::camera::device::CameraMetadata;
using ::aidl::android::hardware::camera::device::CameraOfflineSessionInfo;
using ::aidl::android::hardware::camera::device::CaptureRequest;
using ::aidl::android::hardware::camera::device::HalStream;
using ::aidl::android::hardware::camera::device::ICameraDeviceCallback;
using ::aidl::android::hardware::camera::device::ICameraOfflineSession;
using ::aidl::android::hardware::camera::device::RequestTemplate;
using ::aidl::android::hardware::camera::device::Stream;
using ::aidl::android::hardware::camera::device::StreamConfiguration;
using ::aidl::android::hardware::common::fmq::MQDescriptor;
using ::aidl::android::hardware::common::fmq::SynchronizedReadWrite;
using ::android::AidlMessageQueue;
using ::android::hardware::camera::common::helper::HandleImporter;

class CameraSession : public BnCameraDeviceSession {
  public:
    CameraSession(TorchProvider* provider,
                  const std::shared_ptr<ICameraDeviceCallback>& callback);
    ~CameraSession() override;

    ndk::ScopedAStatus close() override;
    ndk::ScopedAStatus configureStreams(const StreamConfiguration& requestedConfiguration,
                                        std::vector<HalStream>* out) override;
    ndk::ScopedAStatus constructDefaultRequestSettings(RequestTemplate type,
                                                       CameraMetadata* out) override;
    ndk::ScopedAStatus flush() override;
    ndk::ScopedAStatus getCaptureRequestMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* out) override;
    ndk::ScopedAStatus getCaptureResultMetadataQueue(
            MQDescriptor<int8_t, SynchronizedReadWrite>* out) override;
    ndk::ScopedAStatus isReconfigurationRequired(const CameraMetadata& oldSessionParams,
                                                 const CameraMetadata& newSessionParams,
                                                 bool* out) override;
    ndk::ScopedAStatus processCaptureRequest(const std::vector<CaptureRequest>& requests,
                                             const std::vector<BufferCache>& cachesToRemove,
                                             int32_t* out) override;
    ndk::ScopedAStatus signalStreamFlush(const std::vector<int32_t>& streamIds,
                                         int32_t streamConfigCounter) override;
    ndk::ScopedAStatus switchToOffline(const std::vector<int32_t>& streamsToKeep,
                                       CameraOfflineSessionInfo* outInfo,
                                       std::shared_ptr<ICameraOfflineSession>* out) override;
    ndk::ScopedAStatus repeatingRequestEnd(int32_t frameNumber,
                                           const std::vector<int32_t>& streamIds) override;

  private:
    struct PendingBuffer {
        int32_t streamId = -1;
        int64_t bufferId = 0;
        buffer_handle_t handle = nullptr;
        int acquireFence = -1;
    };

    struct PendingRequest {
        int32_t frameNumber = 0;
        std::vector<uint8_t> settings;
        std::vector<PendingBuffer> buffers;
        bool dmabufEligible = false;
        int dmabufIdx = -1;
    };

    struct InFlightDmabuf {
        PendingRequest req;
        int slot = -1;
        int previewIdx = -1;
        bool dequeued = false;
        int64_t tsNs = 0;
    };

    void workerLoop();
    void processOne(PendingRequest& req);
    bool isDmabufPreviewReq(const PendingRequest& req, int* outPreviewIdx) const;
    bool verifyDmabufLayout(int32_t streamId, buffer_handle_t handle, int w, int h);
    void completeDmabufReq(InFlightDmabuf& inf, int64_t tsNs);
    void drainDmabufInFlight(std::deque<InFlightDmabuf>& inFlight);
    void updateFlashFromSettings(const std::vector<uint8_t>& settings, bool isStillCapture = false);
    void run3AFromBuffer(const uint8_t* frame, size_t bytes,
                         const std::vector<uint8_t>& settings);
    void failRequest(PendingRequest& req);
    void clearBufferCacheLocked();
    std::vector<uint8_t> buildResultMetadata(const std::vector<uint8_t>& reqSettings,
                                             int64_t timestampNs, uint8_t flashState) const;
    void stopWorker();

    TorchProvider* mProvider;
    std::shared_ptr<ICameraDeviceCallback> mCallback;
    HandleImporter mImporter;
    Imx230Camera mCamera;

    using MetadataQueue = AidlMessageQueue<int8_t, SynchronizedReadWrite>;
    std::unique_ptr<MetadataQueue> mRequestQueue;
    std::unique_ptr<MetadataQueue> mResultQueue;
    std::mutex mResultQueueLock;

    std::mutex mLock;
    bool mClosed = false;
    std::unordered_map<int32_t, Stream> mStreams;
    std::unordered_map<int32_t, std::unordered_map<int64_t, buffer_handle_t>> mBufferCache;
    std::vector<uint8_t> mLastSettings;
    bool mTorchActive = false;
    bool mFlashArmedForStill = false;
    int mFlashArmedFrames = 0;
    bool mDmabufLayoutChecked = false;
    bool mDmabufLayoutOk = false;
    int32_t mDmabufCheckedStreamId = -1;

    // Worker queue
    std::mutex mQueueLock;
    std::condition_variable mQueueCv;
    std::deque<PendingRequest> mPending;
    bool mWorkerStop = false;
    bool mFlushing = false;
    size_t mInFlightDmabuf = 0;
    std::thread mWorker;
};

}  // namespace aidl::android::hardware::camera::provider::implementation
