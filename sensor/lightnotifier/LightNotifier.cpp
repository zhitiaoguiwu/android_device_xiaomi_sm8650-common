#include <android-base/properties.h>
#include <android/log.h>
#include <android/binder_ibinder.h>
#include <android/binder_manager.h>
#include <android/binder_parcel.h>
#include <android/binder_stability.h>
#include <android/binder_status.h>
#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

namespace {
constexpr char kDescriptor[] = "vendor.xiaomi.sensor.citsensorservice.ICitSensorService";
constexpr char kService[] = "vendor.xiaomi.sensor.citsensorservice.ICitSensorService/default";
constexpr char kFrame[] = "/sys/class/drm/card0/sde-crtc-0/retire_frame_event";
constexpr int64_t kInterval = 300;
constexpr int64_t kEchoWindow = 200;
constexpr char kDpms[] = "/sys/class/drm/card0-DSI-1/dpms";
constexpr char kTag[] = "LightNotifier";

struct Subscription {
    uint32_t flags, display, type;
};

struct Event {
    int32_t display;
    uint32_t type, length;
};

int64_t nowMs() {
    timespec value{};
    clock_gettime(CLOCK_MONOTONIC, &value);
    return int64_t(value.tv_sec) * 1000 + value.tv_nsec / 1000000;
}

int64_t readFrame(int fd) {
    char buffer[96]{};
    int64_t stamp = 0;
    if (lseek(fd, 0, SEEK_SET) < 0 || read(fd, buffer, sizeof(buffer) - 1) <= 0 ||
        sscanf(buffer, "RETIRE_FRAME_TIME=%" SCNd64, &stamp) != 1) {
        return -1;
    }
    return stamp;
}

bool capture() {
    static const AIBinder_Class* clazz = AIBinder_Class_define(
            kDescriptor, [](void* data) -> void* { return data; }, [](void*) {},
            [](AIBinder*, transaction_code_t, const AParcel*, AParcel*) -> binder_status_t {
                return STATUS_UNKNOWN_TRANSACTION;
            });
    AIBinder* service = AServiceManager_checkService(kService);
    if (!service) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "CIT service unavailable");
        return false;
    }
    AParcel* input = nullptr;
    AParcel* output = nullptr;
    AStatus* reply = nullptr;
    int32_t result = -1;
    binder_status_t status = STATUS_BAD_TYPE;
    if (clazz && AIBinder_associateClass(service, clazz)) {
        status = AIBinder_prepareTransaction(service, &input);
    }
    if (status == STATUS_OK) status = AParcel_writeInt32(input, 0);
    if (status == STATUS_OK) status = AParcel_writeInt32(input, 0);
    if (status == STATUS_OK) status = AParcel_writeBool(input, false);
    if (status == STATUS_OK) {
        status = AIBinder_transact(service, 9, &input, &output, FLAG_PRIVATE_VENDOR);
    }
    if (status == STATUS_OK) status = AParcel_readStatusHeader(output, &reply);
    if (status == STATUS_OK && reply && AStatus_isOk(reply)) {
        status = AParcel_readInt32(output, &result);
    }
    if (reply) AStatus_delete(reply);
    if (input) AParcel_delete(input);
    if (output) AParcel_delete(output);
    AIBinder_decStrong(service);
    if (status != STATUS_OK || result != 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "CIT failed: status=%d result=%d", status, result);
    }
    return status == STATUS_OK && result == 0;
}

struct Notifier {
    bool on = false;
    bool pending = false;
    bool awaitingEcho = false;
    int64_t echoStamp = 0;
    bool lateRetry = false;
    int64_t lastRequest = -kInterval;
    int64_t frameStamp = 0;

    void power(bool enabled) {
        if (enabled == on) return;
        on = enabled;
        pending = on;
        awaitingEcho = false;
        echoStamp = 0;
        lateRetry = false;
    }

    bool drainPower(int fd) {
        unsigned char buffer[4096];
        for (;;) {
            ssize_t bytes = read(fd, buffer, sizeof(buffer));
            if (bytes < 0 && errno == EINTR) continue;
            if (bytes < 0) return errno == EAGAIN;
            if (!bytes) return false;
            size_t remaining = static_cast<size_t>(bytes);
            while (remaining) {
                Event event{};
                if (remaining < sizeof(event)) return false;
                auto* data = buffer + bytes - remaining;
                memcpy(&event, data, sizeof(event));
                if (event.length <= sizeof(event) || event.length > remaining) return false;
                if (event.display == 0 && event.type == 0) power(data[sizeof(event)] == 0);
                remaining -= event.length;
            }
        }
    }

    void frame(int64_t stamp) {
        if (stamp == frameStamp) return;
        frameStamp = stamp;
        const int64_t age = nowMs() - lastRequest;
        if (echoStamp && stamp > echoStamp && stamp - echoStamp <= 12000000) {
            echoStamp = 0;
            return;
        }
        echoStamp = 0;
        if (awaitingEcho) {
            awaitingEcho = false;
            if (age >= 30 && age <= kEchoWindow) {
                echoStamp = stamp;
                return;
            }
            if (age > kEchoWindow && age <= 2 * kInterval) {
                echoStamp = stamp;
                if (lateRetry) {
                    lateRetry = false;
                    return;
                }
                lateRetry = true;
                pending = true;
                return;
            }
        }
        lateRetry = false;
        pending = true;
    }
};
}

int main() {
    const int powerFd = open("/dev/mi_display/disp_feature", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    Subscription power{};
    if (powerFd < 0 || ioctl(powerFd, _IOW('D', 0x07, Subscription), &power) < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Power subscription: %s", strerror(errno));
        return 1;
    }
    const int frameFd = open(kFrame, O_RDONLY | O_CLOEXEC);
    Notifier notifier;
    if (frameFd < 0 || (notifier.frameStamp = readFrame(frameFd)) < 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Cannot read %s", kFrame);
        return 1;
    }
    const int dpmsFd = open(kDpms, O_RDONLY | O_CLOEXEC);
    char state[32]{};
    if (dpmsFd < 0 || read(dpmsFd, state, sizeof(state) - 1) <= 0) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Cannot read %s", kDpms);
        return 1;
    }
    close(dpmsFd);
    notifier.power(!strcmp(state, "On\n") || !strcmp(state, "On"));
    if (!notifier.drainPower(powerFd)) return 1;
    for (;;) {
        const bool listen = notifier.on && !notifier.pending;
        pollfd events[] = {{powerFd, POLLIN, 0}, {listen ? frameFd : -1, POLLPRI, 0}};
        int timeout = -1;
        if (notifier.pending) {
            const int64_t wait = notifier.lastRequest + kInterval - nowMs();
            timeout = wait > 0 ? static_cast<int>(wait) : 0;
        }
        if (poll(events, 2, timeout) < 0) {
            if (errno == EINTR) continue;
            __android_log_print(ANDROID_LOG_ERROR, kTag, "poll: %s", strerror(errno));
            return 1;
        }
        if ((events[0].revents & (POLLHUP | POLLERR | POLLNVAL)) ||
            (events[1].revents & (POLLHUP | POLLNVAL)) ||
            ((events[0].revents & POLLIN) && !notifier.drainPower(powerFd))) {
            __android_log_print(ANDROID_LOG_ERROR, kTag, "Display event source failed");
            return 1;
        }
        if (!notifier.on) continue;
        if (events[1].revents & (POLLPRI | POLLERR)) {
            const int64_t stamp = readFrame(frameFd);
            if (stamp < 0) return 1;
            notifier.frame(stamp);
        }
        if (!notifier.pending || nowMs() - notifier.lastRequest < kInterval) continue;
        if (!notifier.drainPower(powerFd)) return 1;
        if (!notifier.on) continue;
        if (!android::base::GetBoolProperty("vendor.lightnotifier.interactive", false)) return 0;
        notifier.frameStamp = readFrame(frameFd);
        if (notifier.frameStamp < 0) return 1;
        notifier.pending = false;
        notifier.echoStamp = 0;
        notifier.lastRequest = nowMs();
        if (!capture()) return 1;
        notifier.awaitingEcho = true;
    }
}
