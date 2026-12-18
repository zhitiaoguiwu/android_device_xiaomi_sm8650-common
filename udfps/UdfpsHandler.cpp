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
static void set(const std::string& path, const T& value) {
    std::ofstream file(path);
    file << value;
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
        setFingerDown(true);
    }

    void onFingerUp() {
        LOG(INFO) << __func__;
        setFingerDown(false);
    }

    void onAcquired(int32_t result, int32_t vendorCode) {
        LOG(INFO) << __func__ << " result: " << result << " vendorCode: " << vendorCode;
        if (result != FINGERPRINT_ACQUIRED_VENDOR) {
            setFingerDown(false);
            if (static_cast<AcquiredInfo>(result) == AcquiredInfo::GOOD) {
                setFodStatus(FOD_STATUS_OFF);
            }
        } else if (vendorCode == 21 || vendorCode == 23) {
            /*
             * vendorCode = 21 waiting for fingerprint authentication
             * vendorCode = 23 waiting for fingerprint enroll
             */
            setFodStatus(FOD_STATUS_ON);
        } else if (vendorCode == 44) {
            /*
             * vendorCode = 44 fingerprint scan failed
             */
            setFingerDown(false);
        }
    }

    void cancel() {
        LOG(INFO) << __func__;
        setFingerDown(false);
        setFodStatus(FOD_STATUS_OFF);
    }

  private:
    fingerprint_device_t* mDevice;

    void setFodStatus(int value) {
        set(FOD_STATUS_PATH, value);
    }

#ifdef MANET_LHBM
    // A press can arrive before the panel has resumed and accepted the first command.
    static void waitForLocalHbm() {
        const auto deadline = std::chrono::steady_clock::now() + kLocalHbmTimeout;
        while (!isLocalHbmEnabled() && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(kLocalHbmPollInterval);
            set(DISP_PARAM_PATH, DISP_PARAM_LOCAL_HBM_MODE " " DISP_PARAM_LOCAL_HBM_ON);
        }
        if (!isLocalHbmEnabled()) {
            LOG(WARNING) << "Local HBM did not become ready before capture";
        }
        std::this_thread::sleep_for(kLocalHbmSettleTime);
    }
#endif

    void setFingerDown(bool pressed) {
        mDevice->extCmd(mDevice, COMMAND_NIT, pressed ? PARAM_NIT_FOD : PARAM_NIT_NONE);

        set(DISP_PARAM_PATH,
            std::string(DISP_PARAM_LOCAL_HBM_MODE) + " " +
                    (pressed ? DISP_PARAM_LOCAL_HBM_ON : DISP_PARAM_LOCAL_HBM_OFF));

#ifdef MANET_LHBM
        if (pressed) {
            waitForLocalHbm();
        }
#else
        if (!pressed) {
            return;
        }
#endif
        mDevice->extCmd(mDevice, COMMAND_FOD_PRESS_STATUS,
                        pressed ? PARAM_FOD_PRESSED : PARAM_FOD_RELEASED);
    }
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
