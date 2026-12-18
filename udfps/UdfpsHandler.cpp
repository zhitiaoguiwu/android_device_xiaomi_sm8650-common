/*
 * Copyright (C) 2022 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "UdfpsHandler.xiaomi_sm8650"

#include <aidl/android/hardware/biometrics/fingerprint/BnFingerprint.h>
#include <android-base/logging.h>

#include <chrono>
#include <fstream>
#include <mutex>
#include <optional>
#include <thread>

#include "UdfpsHandler.h"

#define COMMAND_NIT 10
#define PARAM_NIT_FOD 1
#define PARAM_NIT_NONE 0

#define COMMAND_FOD_PRESS_STATUS 1
#define PARAM_FOD_PRESSED 1
#define PARAM_FOD_RELEASED 0

#define FOD_STATUS_PATH "/sys/class/touch/touch_dev/fod_press_status"
#define FOD_STATUS_OFF 0
#define FOD_STATUS_ON 1

#define DISP_PARAM_PATH "/sys/devices/virtual/mi_display/disp_feature/disp-DSI-0/disp_param"
#define DISP_PARAM_LOCAL_HBM_MODE "9"
#define DISP_PARAM_LOCAL_HBM_OFF "0"
#define DISP_PARAM_LOCAL_HBM_ON "1"

#define FINGERPRINT_ACQUIRED_VENDOR 7

using ::aidl::android::hardware::biometrics::fingerprint::AcquiredInfo;

namespace {

template <typename T>
static bool set(const std::string& path, const T& value) {
    std::ofstream file(path);
    file << value;
    file.close();
    return !file.fail();
}

#ifdef MANET_LHBM
constexpr auto kLocalHbmPollInterval = std::chrono::milliseconds(10);
constexpr auto kLocalHbmTimeout = std::chrono::milliseconds(400);
constexpr auto kLocalHbmSettleTime = std::chrono::milliseconds(20);

static bool isLocalHbmEnabled() {
    std::ifstream file(DISP_PARAM_PATH);
    std::string line;
    while (std::getline(file, line)) {
        if (line.find("local_hbm[09]") != std::string::npos) {
            return line.find(": 1") != std::string::npos;
        }
    }
    return false;
}
#endif

}  // anonymous namespace

class XiaomiSM8650UdfpsHander : public UdfpsHandler {
  public:
    void init(fingerprint_device_t* device) {
        mDevice = device;
    }

    void onFingerDown(uint32_t /*x*/, uint32_t /*y*/, float /*minor*/, float /*major*/) {
        LOG(INFO) << __func__;
        handlePress(Event::Down);
    }

    void onFingerUp() {
        LOG(INFO) << __func__;
        handlePress(Event::Up);
    }

    void onAcquired(int32_t result, int32_t vendorCode) {
        LOG(INFO) << __func__ << " result: " << result << " vendorCode: " << vendorCode;
        if (result != FINGERPRINT_ACQUIRED_VENDOR) {
            const bool good = static_cast<AcquiredInfo>(result) == AcquiredInfo::GOOD;
            handlePress(good ? Event::Good : Event::Feedback);
        } else if (vendorCode == 21 || vendorCode == 23) {
            // Both waiting notifications can occur during enrollment.
            handlePress(Event::Waiting);
        } else if (vendorCode == 44) {
            // Fingerprint scan failed.
            handlePress(Event::Failed);
        }
    }

    void cancel() {
        LOG(INFO) << __func__;
        handlePress(Event::Cancel);
    }

  private:
    fingerprint_device_t* mDevice;

    void setFodStatus(int value) {
        set(FOD_STATUS_PATH, value);
    }

    enum class Event { Down, Up, Feedback, Good, Failed, Cancel, Waiting };

#ifdef MANET_LHBM
    enum class Phase { Idle, Preparing, Capturing, Releasing };

    std::mutex mPressMutex;
    Phase mPhase = Phase::Idle;
    bool mDispatching = false;
    bool mPendingDown = false;
    std::optional<int> mPendingFod;

    bool preparing() {
        std::lock_guard<std::mutex> lock(mPressMutex);
        return mPhase == Phase::Preparing;
    }

    // A press can arrive before the panel has resumed and accepted the first command.
    void prepareLocalHbm() {
        mDevice->extCmd(mDevice, COMMAND_NIT, PARAM_NIT_FOD);
        if (!preparing()) return;
        set(DISP_PARAM_PATH, DISP_PARAM_LOCAL_HBM_MODE " " DISP_PARAM_LOCAL_HBM_ON);

        const auto deadline = std::chrono::steady_clock::now() + kLocalHbmTimeout;
        while (!isLocalHbmEnabled() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(kLocalHbmPollInterval);
            if (!preparing()) return;
            set(DISP_PARAM_PATH, DISP_PARAM_LOCAL_HBM_MODE " " DISP_PARAM_LOCAL_HBM_ON);
        }
        if (!preparing()) return;
        if (!isLocalHbmEnabled()) {
            LOG(WARNING) << "Local HBM did not become ready before capture";
        }
        std::this_thread::sleep_for(kLocalHbmSettleTime);
    }

    void releaseLocalHbm() {
        mDevice->extCmd(mDevice, COMMAND_NIT, PARAM_NIT_NONE);
        const auto off = DISP_PARAM_LOCAL_HBM_MODE " " DISP_PARAM_LOCAL_HBM_OFF;
        const bool written = set(DISP_PARAM_PATH, off);
        mDevice->extCmd(mDevice, COMMAND_FOD_PRESS_STATUS, PARAM_FOD_RELEASED);

        // Duplicate callbacks no longer retry an unsuccessful panel write.
        if (!written && !set(DISP_PARAM_PATH, off)) {
            LOG(ERROR) << "Failed to turn off local HBM after retry";
        }
    }

    void handlePress(Event event) {
        std::unique_lock<std::mutex> lock(mPressMutex);
        if (event == Event::Down) {
            if (mPhase == Phase::Preparing || mPhase == Phase::Capturing) return;
            mPendingDown = true;
        } else if (event == Event::Waiting) {
            // NIT_NONE can synchronously report 23. GOOD or cancel must
            // still clear the touch flag after the release completes.
            if (mPendingFod != FOD_STATUS_OFF) mPendingFod = FOD_STATUS_ON;
        } else {
            // Goodix can report the previous sample (e.g. TOO_FAST) while the
            // new press is still lighting the panel, before PRESS was sent.
            if (event == Event::Feedback && mPhase != Phase::Capturing) return;
            if (event == Event::Up || event == Event::Cancel) mPendingDown = false;
            if (event == Event::Good || event == Event::Cancel) mPendingFod = FOD_STATUS_OFF;
            if (mPhase == Phase::Preparing || mPhase == Phase::Capturing) {
                mPhase = Phase::Releasing;
            }
        }

        // extCmd can synchronously call onAcquired. Only one caller drives
        // the device, and callbacks can change the requested state meanwhile.
        if (mDispatching) return;
        mDispatching = true;
        for (;;) {
            if (mPhase == Phase::Releasing) {
                lock.unlock();
                releaseLocalHbm();
                lock.lock();
                mPhase = Phase::Idle;
            } else if (mPendingFod.has_value()) {
                const int status = *mPendingFod;
                mPendingFod.reset();
                lock.unlock();
                setFodStatus(status);
                lock.lock();
            } else if (mPendingDown) {
                mPendingDown = false;
                mPhase = Phase::Preparing;
                lock.unlock();
                prepareLocalHbm();
                lock.lock();
                if (mPhase != Phase::Preparing) continue;
                mPhase = Phase::Capturing;
                lock.unlock();
                mDevice->extCmd(mDevice, COMMAND_FOD_PRESS_STATUS, PARAM_FOD_PRESSED);
                lock.lock();
            } else {
                mDispatching = false;
                return;
            }
        }
    }
#else
    void handlePress(Event event) {
        if (event == Event::Waiting) {
            setFodStatus(FOD_STATUS_ON);
            return;
        }
        const bool pressed = event == Event::Down;
        mDevice->extCmd(mDevice, COMMAND_NIT, pressed ? PARAM_NIT_FOD : PARAM_NIT_NONE);

        set(DISP_PARAM_PATH,
            std::string(DISP_PARAM_LOCAL_HBM_MODE) + " " +
                    (pressed ? DISP_PARAM_LOCAL_HBM_ON : DISP_PARAM_LOCAL_HBM_OFF));

        if (pressed) {
            mDevice->extCmd(mDevice, COMMAND_FOD_PRESS_STATUS, PARAM_FOD_PRESSED);
        } else if (event == Event::Good || event == Event::Cancel) {
            setFodStatus(FOD_STATUS_OFF);
        }
    }
#endif
};

static UdfpsHandler* create() {
    return new XiaomiSM8650UdfpsHander();
}

static void destroy(UdfpsHandler* handler) {
    delete handler;
}

extern "C" UdfpsHandlerFactory UDFPS_HANDLER_FACTORY = {
        .create = create,
        .destroy = destroy,
};
