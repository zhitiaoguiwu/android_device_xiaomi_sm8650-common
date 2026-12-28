/*
 * Copyright (C) 2021 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <aidl/android/hardware/power/BnPower.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <cstdint>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define COMMON_DATA_CMD 0
#define SELECT_TOUCH_ID 3

#define SET_CUR_VALUE 0
#define TOUCH_DOUBLETAP_MODE 14
#define TOUCH_MAGIC 'T'
#define TOUCH_DEV_PATH "/dev/xiaomi-touch"
#define TOUCH_ID 0
#define CMD_DATA_BUF_SIZE 128

namespace {
struct common_data_t {
    int8_t touch_id = TOUCH_ID;
    uint8_t cmd = SET_CUR_VALUE;
    uint16_t mode;
    uint16_t data_len;
    uint16_t reserved = 0;
    int32_t data_buf[CMD_DATA_BUF_SIZE];
};
}

#ifdef MANET_TOUCH_ABI
static_assert(sizeof(common_data_t) == 520);
#define TOUCH_DATA_LEN 1
#define XIAOMI_IOC_COMMON_DATA _IOWR(TOUCH_MAGIC, COMMON_DATA_CMD, common_data_t)
#define XIAOMI_IOC_SELECT_TOUCH_ID _IOW(TOUCH_MAGIC, SELECT_TOUCH_ID, int)
#else
#define TOUCH_DATA_LEN CMD_DATA_BUF_SIZE
#define XIAOMI_IOC_COMMON_DATA _IOW(TOUCH_MAGIC, COMMON_DATA_CMD, common_data_t)
#define XIAOMI_IOC_SELECT_TOUCH_ID _IOW(TOUCH_MAGIC, SELECT_TOUCH_ID, unsigned long)
#endif

namespace aidl::google::hardware::power::impl::pixel {

using ::aidl::android::hardware::power::Mode;

static bool lightNotifierEnabled() {
    static const bool enabled = ::android::base::GetBoolProperty(
            "ro.vendor.lightnotifier.enabled", false);
    return enabled;
}

bool isDeviceSpecificModeSupported(Mode type, bool* _aidl_return) {
    switch (type) {
        case Mode::INTERACTIVE:
        case Mode::DOUBLE_TAP_TO_WAKE:
            *_aidl_return = true;
            return true;
        default:
            return false;
    }
}

bool setDeviceSpecificMode(Mode type, bool enabled) {
    switch (type) {
        case Mode::INTERACTIVE: {
            if (lightNotifierEnabled() &&
                !::android::base::SetProperty("vendor.lightnotifier.interactive", enabled ? "1" : "0")) {
                LOG(ERROR) << "Failed to publish LightNotifier interactive state";
            }
            return false;
        }
        case Mode::DOUBLE_TAP_TO_WAKE: {
            int fd = open(TOUCH_DEV_PATH, O_RDWR | O_CLOEXEC);
            if (fd < 0) {
                return false;
            }

            common_data_t data = {
                .mode = TOUCH_DOUBLETAP_MODE,
                .data_len = TOUCH_DATA_LEN,
                .data_buf = {enabled ? 1 : 0},
            };
            // Select touch id in this fd first
            const bool success = ioctl(fd, XIAOMI_IOC_SELECT_TOUCH_ID, TOUCH_ID) >= 0 &&
                                 ioctl(fd, XIAOMI_IOC_COMMON_DATA, &data) >= 0;
            close(fd);
            return success;
        }
        default:
            return false;
    }
}

}  // namespace aidl::google::hardware::power::impl::pixel
