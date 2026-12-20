/*
 * Copyright (C) 2022 The LineageOS Project
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "UdfpsHandler.malachite"

#include <aidl/android/hardware/biometrics/fingerprint/BnFingerprint.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>
#include <android/looper.h>
#include <android/sensor.h>

#include <poll.h>
#include <sys/ioctl.h>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <fstream>
#include <mutex>
#include <thread>

#include "UdfpsHandler.h"
#include "mi_disp.h"
#include "xiaomi_touch.h"

#define COMMAND_NIT 10
#define TARGET_BRIGHTNESS_OFF 0
#define TARGET_BRIGHTNESS_1000NIT 1
#define TARGET_BRIGHTNESS_110NIT 6

#define LOW_BRIGHTNESS_THRESHHOLD 100

#define COMMAND_FOD_PRESS_STATUS 1
#define PARAM_FOD_PRESSED 1
#define PARAM_FOD_RELEASED 0

#define FOD_STATUS_OFF 0
#define FOD_STATUS_ON 1

#define TOUCH_DEV_PATH "/dev/xiaomi-touch"
#define TOUCH_ID 0
#define TOUCH_MAGIC 'T'
#define TOUCH_IOC_SET_CUR_VALUE _IO(TOUCH_MAGIC, SET_CUR_VALUE)
#define TOUCH_IOC_GET_CUR_VALUE _IO(TOUCH_MAGIC, GET_CUR_VALUE)

#define DISP_FEATURE_PATH "/dev/mi_display/disp_feature"

#define FOD_PRESS_STATUS_PATH "/sys/class/touch/touch_dev/fod_press_status"

#define BRIGHTNESS_CLONE_PATH \
    "/sys/devices/virtual/mi_display/disp_feature/disp-DSI-0/brightness_clone"

// Low light unlock, as stock's fingerprint HAL (libmifpext FodEngineCore::
// shouldLowBrightnessUnlock): the spot is lit at 110 nits when the ambient light is at
// most the lux threshold and, with the screen on, brightness_clone is at most the
// brightness threshold. persist.vendor.sys.fp.expolevel 0x88 marks the sensor as able to
// capture at low brightness (MIUI's GXZW_LOWLIGHT_SENSOR).
#define LOWLIGHT_EXPOLEVEL 0x88
// Settings > Security > Fingerprint > Low light unlock, off by default.
#define LOWLIGHT_SWITCH_PROP "persist.sys.malachite.fp_lowlight"
#define LIGHT_SENSOR_RATE_US 200000

// The panel mode, as the DRM driver set it last (30 in AOD, see config_dozeRefreshRate).
#define DYNAMIC_FPS_PATH "/sys/devices/virtual/mi_display/disp_feature/disp-DSI-0/dynamic_fps"
// The panels' AOD mode. It runs the panel in its idle mode, and the kernel's spot-ready
// delay assumes 120 Hz frames, so the spot must not be lit in it.
#define AOD_FPS 30
// Lighting the spot in AOD and with the screen off waits for SystemUI's press (its
// UDFPS refresh rate request takes the panel out of the AOD mode) and for a mode other
// than AOD_FPS that has held this long, but never longer than the limits.
#define AOD_EXIT_STABLE_MS 30
#define AOD_EXIT_FRAMEWORK_WAIT_MS 400
#define AOD_EXIT_MAX_WAIT_MS 600
#define AOD_EXIT_POLL_MS 5

using ::aidl::android::hardware::biometrics::fingerprint::AcquiredInfo;

namespace {

static bool readBool(int fd) {
    char c;
    int rc;

    rc = lseek(fd, 0, SEEK_SET);
    if (rc) {
        LOG(ERROR) << "failed to seek fd, err: " << rc;
        return false;
    }

    rc = read(fd, &c, sizeof(char));
    if (rc != 1) {
        LOG(ERROR) << "failed to read bool from fd, err: " << rc;
        return false;
    }

    return c != '0';
}

static disp_event_resp* parseDispEvent(int fd) {
    static char event_data[1024] = {0};
    ssize_t size = read(fd, event_data, sizeof(event_data));

    if (size < 0) {
        LOG(ERROR) << "read fod event failed";
        return nullptr;
    }
    // FOD events carry one payload byte after the header; without it data[0]
    // would be left over from the previous event.
    if (size < sizeof(struct disp_event) + 1) {
        LOG(ERROR) << "Invalid event size " << size << ", expect at least "
                   << sizeof(struct disp_event) + 1;
        return nullptr;
    }

    return (struct disp_event_resp*)&event_data[0];
}

// AOD brightness. At 30 Hz the panel ignores the backlight: it shows AOD at its high level
// (DBV 242, 60 nit) unless the AOD level is set, as HyperOS does (low 5 nit, high 60 nit).
// SystemUI picks the AOD backlight from the AOD light sensor: 2 (dark) or 16 (bright) of
// 255, which is far below or far above this on every backlight scale up to 16383.
#define AOD_HIGH_BACKLIGHT_MIN 100
#define AOD_FPS 30

static int readDynamicFps() {
    std::string content;
    if (!android::base::ReadFileToString(DYNAMIC_FPS_PATH, &content)) {
        return -1;
    }
    return atoi(content.c_str());
}

static void aodBrightnessLoop() {
    android::base::unique_fd fd(open(DISP_FEATURE_PATH, O_RDWR));
    if (fd < 0) {
        LOG(ERROR) << "AOD brightness: failed to open " << DISP_FEATURE_PATH;
        return;
    }
    for (__u32 type : {(__u32)MI_DISP_EVENT_POWER, (__u32)MI_DISP_EVENT_BACKLIGHT}) {
        disp_event_req req;
        req.base.flag = 0;
        req.base.disp_id = MI_DISP_PRIMARY;
        req.type = type;
        ioctl(fd.get(), MI_DISP_IOCTL_REGISTER_EVENT, &req);
    }

    int power = -1;
    int backlight = -1;
    int applied = -1;
    int retries = 0;
    struct pollfd pfd = {.fd = fd.get(), .events = POLLIN, .revents = 0};
    while (true) {
        bool doze = power == MI_DISP_POWER_LP1 || power == MI_DISP_POWER_LP2;
        // The panel switches to 30 Hz shortly after it enters doze and nothing reports
        // it, so check again for a few seconds.
        int rc = poll(&pfd, 1, doze && applied < 0 && retries > 0 ? 200 : -1);
        if (rc < 0) {
            continue;
        }
        if (rc > 0) {
            char buf[256];
            ssize_t size = read(fd.get(), buf, sizeof(buf));
            if (size < (ssize_t)(sizeof(disp_event) + sizeof(int))) {
                continue;
            }
            disp_event_resp* ev = (disp_event_resp*)buf;
            int value;
            memcpy(&value, ev->data, sizeof(value));
            if (ev->base.type == MI_DISP_EVENT_POWER) {
                power = value;
                applied = -1;
                retries = 25;
            } else if (ev->base.type == MI_DISP_EVENT_BACKLIGHT) {
                backlight = value;
            }
        } else if (retries > 0) {
            retries--;
        }

        if (power != MI_DISP_POWER_LP1 && power != MI_DISP_POWER_LP2) {
            continue;
        }
        if (readDynamicFps() != AOD_FPS) {
            continue;
        }
        int want = backlight >= AOD_HIGH_BACKLIGHT_MIN ? DOZE_BRIGHTNESS_HBM : DOZE_BRIGHTNESS_LBM;
        if (want == applied) {
            continue;
        }
        disp_doze_brightness_req req;
        req.base.flag = 0;
        req.base.disp_id = MI_DISP_PRIMARY;
        req.doze_brightness = want;
        if (ioctl(fd.get(), MI_DISP_IOCTL_SET_DOZE_BRIGHTNESS, &req) < 0) {
            PLOG(ERROR) << "AOD brightness: failed to set " << want;
            retries = 0;
            continue;
        }
        LOG(INFO) << "AOD brightness " << (want == DOZE_BRIGHTNESS_HBM ? "high" : "low")
                  << " (backlight " << backlight << ")";
        applied = want;
    }
}

}  // anonymous namespace

class XiaomiMalachiteUdfpsHandler : public UdfpsHandler {
  public:
    void init(fingerprint_device_t* device) {
        mDevice = device;
        // The panel's 30 Hz AOD mode ignores the backlight and runs at its AOD high
        // level unless it is told which AOD level to use, as stock does.
        std::thread([]() { aodBrightnessLoop(); }).detach();
        touch_fd_ = android::base::unique_fd(open(TOUCH_DEV_PATH, O_RDWR));
        disp_fd_ = android::base::unique_fd(open(DISP_FEATURE_PATH, O_RDWR));

        std::string fpVendor = android::base::GetProperty("persist.vendor.sys.fp.vendor", "none");
        LOG(DEBUG) << __func__ << "fingerprint vendor is: " << fpVendor;
        isFpcFod = fpVendor == "fpc_fod";

        lowLightSupported_ =
                android::base::GetIntProperty("persist.vendor.sys.fp.expolevel", 0) ==
                LOWLIGHT_EXPOLEVEL;
        lowLightLux_ = android::base::GetIntProperty(
                "ro.hardware.fp.fod.lowlight.lux.threshold", -1);
        lowLightBrightness_ = android::base::GetIntProperty(
                "ro.hardware.fp.fod.lowlight.brightness.threshold", -1);
        if (lowLightSupported_ && lowLightLux_ >= 0 && lowLightBrightness_ >= 0) {
            // The sensor service runs in system_server, which starts after this HAL:
            // connecting blocks until it is up, so do it on its own thread.
            std::thread([this]() { lightSensorLoop(); }).detach();
        }

        // Thread to notify fingeprint hwmodule about fod presses
        std::thread([this]() {
            int fd = open(FOD_PRESS_STATUS_PATH, O_RDONLY);
            if (fd < 0) {
                LOG(ERROR) << "failed to open " << FOD_PRESS_STATUS_PATH << " , err: " << fd;
                return;
            }

            struct pollfd fodPressStatusPoll = {
                    .fd = fd,
                    .events = POLLERR | POLLPRI,
                    .revents = 0,
            };

            while (true) {
                int rc = poll(&fodPressStatusPoll, 1, -1);
                if (rc < 0) {
                    LOG(ERROR) << "failed to poll " << FOD_PRESS_STATUS_PATH << ", err: " << rc;
                    continue;
                }
                bool pressed = readBool(fd);
                if (pressed) {
                    onPress(true);
                } else {
                    onTouchRelease();
                }
            }
        }).detach();

        // Thread to listen for fod ui changes
        std::thread([this]() {
            int fd = open(DISP_FEATURE_PATH, O_RDWR);
            if (fd < 0) {
                LOG(ERROR) << "failed to open " << DISP_FEATURE_PATH << " , err: " << fd;
                return;
            }

            // Register for FOD events
            disp_event_req req;
            req.base.flag = 0;
            req.base.disp_id = MI_DISP_PRIMARY;
            req.type = MI_DISP_EVENT_FOD;
            ioctl(fd, MI_DISP_IOCTL_REGISTER_EVENT, &req);

            struct pollfd dispEventPoll = {
                    .fd = fd,
                    .events = POLLIN,
                    .revents = 0,
            };

            while (true) {
                int rc = poll(&dispEventPoll, 1, -1);
                if (rc < 0) {
                    LOG(ERROR) << "failed to poll " << DISP_FEATURE_PATH << ", err: " << rc;
                    continue;
                }

                struct disp_event_resp* response = parseDispEvent(fd);
                if (response == nullptr) {
                    continue;
                }

                if (response->base.type != MI_DISP_EVENT_FOD) {
                    LOG(ERROR) << "unexpected display event: " << response->base.type;
                    continue;
                }

                int value = response->data[0];
                LOG(DEBUG) << "received data: " << std::bitset<8>(value);

                bool localHbmUiReady = value & LOCAL_HBM_UI_READY;
                bool requestLowBrightnessCapture = value & FOD_LOW_BRIGHTNESS_CAPTURE;

                mDevice->extCmd(mDevice, COMMAND_NIT,
                                localHbmUiReady
                                        ? (requestLowBrightnessCapture ? TARGET_BRIGHTNESS_110NIT
                                                                       : TARGET_BRIGHTNESS_1000NIT)
                                        : TARGET_BRIGHTNESS_OFF);
            }
        }).detach();
    }

    void onFingerDown(uint32_t x, uint32_t y, float /*minor*/, float /*major*/) {
        LOG(DEBUG) << __func__ << "x: " << x << ", y: " << y;

        {
            std::lock_guard<std::mutex> lock(fodLock_);
            // SystemUI's finger-down can arrive after the match it belongs to has
            // finished (10 ms after a screen-off unlock). Its finger-up is then dropped,
            // so arming FOD for it left the white spot lit until the screen turned off.
            if (!operationActive_) {
                LOG(INFO) << "FOD press ignored (no operation)";
                return;
            }
        }

        /*
         * On fpc_fod devices, the waiting for finger message is not reliably sent...
         * The finger down message is only reliably sent when the screen is turned off, so enable
         * fod_status better late than never.
         */
        if (isFpcFod) {
            setFodStatus(FOD_STATUS_ON);
        }

        // Ensure touchscreen is aware of the press state, ideally this is not needed
        setFingerDown(true);

        // In apps the touch IC reports no FOD press, so the panel's spot never lit and
        // the sensor never captured. SystemUI's press drives both, like the touch IC's.
        onPress(false);
    }

    void onFingerUp() {
        LOG(DEBUG) << __func__;
        // Ensure touchscreen is aware of the press state, ideally this is not needed
        setFingerDown(false);
        onFrameworkRelease();
    }

    void onAcquired(int32_t result, int32_t vendorCode) {
        LOG(DEBUG) << __func__ << " result: " << result << " vendorCode: " << vendorCode;
        switch (static_cast<AcquiredInfo>(result)) {
            case AcquiredInfo::GOOD:
            case AcquiredInfo::PARTIAL:
            case AcquiredInfo::INSUFFICIENT:
            case AcquiredInfo::SENSOR_DIRTY:
            case AcquiredInfo::TOO_SLOW:
            case AcquiredInfo::TOO_FAST:
            case AcquiredInfo::TOO_DARK:
            case AcquiredInfo::TOO_BRIGHT:
            case AcquiredInfo::IMMOBILE:
            case AcquiredInfo::LIFT_TOO_SOON:
                // Request to disable HBM already, even if the finger is still pressed
                setFodStatus(FOD_STATUS_OFF);
        }

        /* vendorCode for goodix_fod devices:
         * 21: waiting for finger
         * 22: finger down
         * 23: finger up
         * On fpc_fod devices, the waiting for finger message is not reliably sent...
         * The finger down message is only reliably sent when the screen is turned off, so enable
         * fod_status better late than never.
         */
        if (!isFpcFod && vendorCode == 21) {
            setFodStatus(FOD_STATUS_ON);
        } else if (isFpcFod && vendorCode == 22) {
            setFodStatus(FOD_STATUS_ON);
        }
    }

    void onAuthenticationStarted() {
        LOG(DEBUG) << __func__;
        {
            std::lock_guard<std::mutex> lock(fodLock_);
            operationActive_ = true;
            lowLightFailed_ = false;
        }
        setLightSensor(true);
        // goodix sends "waiting for finger" (21) only after a finished match, not after
        // a cancelled one, so an app prompt after a PIN or face unlock never armed FOD.
        if (!isFpcFod) {
            setFodStatus(FOD_STATUS_ON);
        }
    }

    void onEnrollmentStarted() {
        LOG(DEBUG) << __func__;
        std::lock_guard<std::mutex> lock(fodLock_);
        operationActive_ = true;
        // Enrollment always uses the full brightness spot.
        lowLightFailed_ = true;
    }

    void onAuthenticationFailed() {
        LOG(DEBUG) << __func__;
        std::lock_guard<std::mutex> lock(fodLock_);
        // As stock: after a failed match at low brightness, the next presses of this
        // operation use the full brightness spot.
        if (lowLightUsed_) {
            LOG(INFO) << "Low light match failed, using full brightness";
        }
        lowLightFailed_ = true;
    }

    void cancel() {
        LOG(DEBUG) << __func__;
        {
            std::lock_guard<std::mutex> lock(fodLock_);
            operationActive_ = false;
        }
        setFodStatus(FOD_STATUS_OFF);
        setLightSensor(false);
    }

    void onOperationFinished() {
        LOG(DEBUG) << __func__;
        // The last enrollment sample has no GOOD acquired message, so nothing else turns
        // the spot off here. SystemUI's release no longer reaches us once the client has
        // finished: a finger kept down would leave the spot lit after it lifts, and the
        // stale press would swallow the next one.
        setFodStatus(FOD_STATUS_OFF);
        bool wasDown;
        {
            std::lock_guard<std::mutex> lock(fodLock_);
            wasDown = framePressed_ || touchPressed_;
            framePressed_ = false;
            touchPressed_ = false;
            lightPending_ = false;
            operationActive_ = false;
        }
        setLightSensor(false);
        if (wasDown) {
            // This runs on the HAL's callback thread, extCmd() must not be called from it.
            std::thread([this]() { notifyReleased("operation finished"); }).detach();
        }
    }

    void setIgnoreDisplayTouches(bool ignore) {
        LOG(DEBUG) << __func__ << " ignore: " << ignore;
        std::lock_guard<std::mutex> lock(fodLock_);
        ignoreTouches_ = ignore;
        applyTouchFodLocked();
    }

    void onDisplayOffChanged(bool off) {
        LOG(DEBUG) << __func__ << " off: " << off;
        std::lock_guard<std::mutex> lock(fodLock_);
        displayOff_ = off;
        applyTouchFodLocked();
    }

    void onKeyguardOperationChanged(bool keyguard) {
        LOG(DEBUG) << __func__ << " keyguard: " << keyguard;
        std::lock_guard<std::mutex> lock(fodLock_);
        keyguardOp_ = keyguard;
        applyTouchFodLocked();
    }

  private:
    fingerprint_device_t* mDevice;
    android::base::unique_fd touch_fd_;
    android::base::unique_fd disp_fd_;
    bool isFpcFod;

    // Guards the FOD state and the local HBM requests, so a press handled by the
    // fod_press_status thread cannot turn the spot back on after FOD was switched off.
    std::mutex fodLock_;
    // FOD as requested by the HAL and the framework's finger events.
    bool fodRequested_ = false;
    // FOD as set in the touch IC: off while SystemUI ignores display touches.
    bool fodEnabled_ = false;
    // SystemUI hides the UDFPS overlay but the HAL keeps authenticating, e.g. under
    // the secure camera on the lockscreen. The touch IC would still turn presses on
    // the sensor area (the shutter button) into fingerprint captures.
    bool ignoreTouches_ = false;
    // With the screen off or in AOD SystemUI also stops handling touches, but
    // screen-off unlock needs the touch IC's FOD detection.
    bool displayOff_ = false;
    // The ignore state outlives the overlay that sent it: the lockscreen overlay's
    // "ignore" on removal can arrive after BiometricPrompt's overlay asked for
    // touches, which left FOD off in apps. Only the keyguard needs ignoring.
    bool keyguardOp_ = false;
    // A finger on the sensor as reported by the touch IC (fod_press_status) and by
    // SystemUI. On the lockscreen both report the same press; the sensor is told once.
    bool touchPressed_ = false;
    bool framePressed_ = false;
    std::chrono::steady_clock::time_point touchPressedAt_;
    // An authentication or enrollment is running: from its start until it finishes or
    // is cancelled. SystemUI's finger events only count while one is.
    bool operationActive_ = false;

    // Low light unlock (see LOWLIGHT_EXPOLEVEL).
    bool lowLightSupported_ = false;
    int lowLightLux_ = -1;
    int lowLightBrightness_ = -1;
    // A match of this operation failed, or it is an enrollment: use full brightness.
    bool lowLightFailed_ = false;
    // The spot that is lit now is the low brightness one.
    bool lowLightUsed_ = false;
    // The last ambient light reading, negative until the first one arrives.
    std::atomic<float> lux_{-1.0f};
    std::mutex sensorLock_;
    ASensorEventQueue* sensorQueue_ = nullptr;
    const ASensor* lightSensor_ = nullptr;
    bool sensorWanted_ = false;
    bool sensorEnabled_ = false;

    // A thread waits to light the spot until the panel has left the AOD mode.
    bool lightPending_ = false;

    static int readDynamicFps() {
        std::string content;
        int fps;
        if (!android::base::ReadFileToString(DYNAMIC_FPS_PATH, &content) ||
            !android::base::ParseInt(android::base::Trim(content), &fps)) {
            return -1;
        }
        return fps;
    }

    // Called with fodLock_ held. In AOD and with the screen off, light the spot only once
    // the panel runs a normal mode again, as stock: MIUI's SurfaceFlinger raises the rate
    // to fod_monitor_default_fps (120) on a FOD press and the panel driver waits for
    // dynamic_fps to leave 30 before it lights the spot. Here SystemUI's press asks for
    // the UDFPS refresh rate, which outranks the doze vote. When the screen turns on for a
    // screen-off press, the doze vote switches to the AOD mode first; a spot lit then is
    // put out by that switch and the sensor captures without it.
    void lightSpotAfterAodLocked() {
        if (lightPending_) {
            return;
        }
        lightPending_ = true;
        std::thread([this]() {
            using namespace std::chrono;
            const auto start = steady_clock::now();
            auto stableSince = start;
            int lastFps = readDynamicFps();
            while (true) {
                std::this_thread::sleep_for(milliseconds(AOD_EXIT_POLL_MS));
                int fps = readDynamicFps();
                const auto now = steady_clock::now();
                if (fps != lastFps) {
                    lastFps = fps;
                    stableSince = now;
                }
                std::lock_guard<std::mutex> lock(fodLock_);
                if (!lightPending_) {
                    return;
                }
                if ((!framePressed_ && !touchPressed_) || !fodEnabled_) {
                    lightPending_ = false;
                    return;
                }
                bool framework = framePressed_ ||
                                 now - start >= milliseconds(AOD_EXIT_FRAMEWORK_WAIT_MS);
                bool modeReady = fps != AOD_FPS &&
                                 now - stableSince >= milliseconds(AOD_EXIT_STABLE_MS);
                bool timedOut = now - start >= milliseconds(AOD_EXIT_MAX_WAIT_MS);
                if ((framework && modeReady) || timedOut) {
                    lightPending_ = false;
                    LOG(INFO) << "Lighting the spot after "
                              << duration_cast<milliseconds>(now - start).count()
                              << " ms at " << fps << " Hz"
                              << (framework && modeReady ? "" : " (timed out)");
                    setLocalHbm(true);
                    return;
                }
            }
        }).detach();
    }

    void onPress(bool fromTouch) {
        {
            std::lock_guard<std::mutex> lock(fodLock_);
            // The touch driver can still report a press after FOD was switched off,
            // e.g. a finger sliding over the sensor right after a successful match.
            // Its release is then never reported, so the white spot would stay lit
            // until the screen turns off. Only act on presses while FOD is armed.
            if (!fodEnabled_) {
                return;
            }
            // SystemUI always reports the release. The touch IC can lose it (see above),
            // so only its recent press means this finger was already reported.
            auto now = std::chrono::steady_clock::now();
            bool reported;
            if (fromTouch) {
                reported = framePressed_;
                touchPressed_ = true;
                touchPressedAt_ = now;
            } else {
                reported = touchPressed_ && now - touchPressedAt_ < std::chrono::seconds(1);
                framePressed_ = true;
            }
            if (displayOff_) {
                lightSpotAfterAodLocked();
            } else {
                setLocalHbm(true);
            }
            if (reported) {
                return;
            }
        }
        LOG(INFO) << "FOD pressed (" << (fromTouch ? "touch" : "framework") << ")";
        // Outside the lock: the HAL may call back into onAcquired().
        mDevice->extCmd(mDevice, COMMAND_FOD_PRESS_STATUS, PARAM_FOD_PRESSED);
    }

    void onTouchRelease() {
        {
            std::lock_guard<std::mutex> lock(fodLock_);
            if (!touchPressed_) {
                return;
            }
            touchPressed_ = false;
            lightPending_ = false;
            // In AOD and with the screen off SystemUI's press comes from the AOD interrupt
            // sensor, which has no release: SystemUI sends one only from a 1 s timeout or
            // an acquired message, and only while its overlay is still the same. A stale
            // framework press then kept every later touch release from turning the spot
            // off, until the phone was locked again. There the touch IC is the only real
            // finger, so its release ends the press.
            if (framePressed_ && !displayOff_) {
                return;
            }
            framePressed_ = false;
            setLocalHbm(false);
        }
        notifyReleased("touch");
    }

    void onFrameworkRelease() {
        {
            std::lock_guard<std::mutex> lock(fodLock_);
            // The finger is off the sensor, whatever the touch IC still reports.
            bool wasDown = framePressed_ || touchPressed_;
            framePressed_ = false;
            touchPressed_ = false;
            lightPending_ = false;
            if (!wasDown) {
                return;
            }
            setLocalHbm(false);
        }
        notifyReleased("framework");
    }

    void notifyReleased(const char* source) {
        LOG(INFO) << "FOD released (" << source << ")";
        mDevice->extCmd(mDevice, COMMAND_FOD_PRESS_STATUS, PARAM_FOD_RELEASED);
    }

    // Called with fodLock_ held.
    bool isLowLightLocked() {
        if (!lowLightSupported_ || lowLightFailed_ ||
            !android::base::GetBoolProperty(LOWLIGHT_SWITCH_PROP, false)) {
            return false;
        }
        float lux = lux_.load();
        if (lux < 0 || lux > lowLightLux_) {
            return false;
        }
        // Screen off or AOD: the panel does not do the 110 nit capture there. With the
        // switch on, screen-off unlock with AOD off failed every time in the dark and
        // worked with it off. Use the full brightness spot until that capture works.
        if (displayOff_) {
            return false;
        }
        std::string content;
        int brightness;
        if (!android::base::ReadFileToString(BRIGHTNESS_CLONE_PATH, &content) ||
            !android::base::ParseInt(android::base::Trim(content), &brightness)) {
            return false;
        }
        return brightness <= lowLightBrightness_;
    }

    void setLocalHbm(bool on) {
        disp_local_hbm_req req;
        req.base.flag = 0;
        req.base.disp_id = MI_DISP_PRIMARY;
        if (on) {
            lowLightUsed_ = isLowLightLocked();
            req.local_hbm_value = lowLightUsed_ ? LHBM_TARGET_BRIGHTNESS_WHITE_110NIT
                                                : LHBM_TARGET_BRIGHTNESS_WHITE_1000NIT;
        } else {
            lowLightUsed_ = false;
            req.local_hbm_value = LHBM_TARGET_BRIGHTNESS_OFF_FINGER_UP;
        }
        ioctl(disp_fd_.get(), MI_DISP_IOCTL_SET_LOCAL_HBM, &req);
    }

    // The light sensor runs only while an authentication runs, so the last reading is
    // current when the finger lands.
    void setLightSensor(bool on) {
        std::lock_guard<std::mutex> lock(sensorLock_);
        sensorWanted_ = on;
        applyLightSensorLocked();
    }

    void applyLightSensorLocked() {
        if (sensorQueue_ == nullptr || sensorWanted_ == sensorEnabled_) {
            return;
        }
        if (sensorWanted_) {
            if (ASensorEventQueue_registerSensor(sensorQueue_, lightSensor_,
                                                 LIGHT_SENSOR_RATE_US, 0) < 0) {
                LOG(ERROR) << "failed to enable the light sensor";
                return;
            }
        } else {
            ASensorEventQueue_disableSensor(sensorQueue_, lightSensor_);
            // A reading from before is no longer current.
            lux_ = -1.0f;
        }
        sensorEnabled_ = sensorWanted_;
    }

    static int onLightEvents(int /*fd*/, int /*events*/, void* data) {
        auto* self = static_cast<XiaomiMalachiteUdfpsHandler*>(data);
        ASensorEvent event;
        while (ASensorEventQueue_getEvents(self->sensorQueue_, &event, 1) > 0) {
            if (event.type == ASENSOR_TYPE_LIGHT) {
                self->lux_ = event.light;
            }
        }
        return 1;  // keep receiving
    }

    void lightSensorLoop() {
        ASensorManager* manager = ASensorManager_getInstanceForPackage("");
        const ASensor* sensor =
                manager ? ASensorManager_getDefaultSensor(manager, ASENSOR_TYPE_LIGHT) : nullptr;
        if (sensor == nullptr) {
            LOG(ERROR) << "no light sensor, low light unlock disabled";
            return;
        }
        ALooper* looper = ALooper_prepare(0);
        ASensorEventQueue* queue =
                ASensorManager_createEventQueue(manager, looper, 0, onLightEvents, this);
        if (queue == nullptr) {
            LOG(ERROR) << "failed to create a sensor queue, low light unlock disabled";
            return;
        }
        {
            std::lock_guard<std::mutex> lock(sensorLock_);
            lightSensor_ = sensor;
            sensorQueue_ = queue;
            // An authentication may have started before the sensor service was up.
            applyLightSensorLocked();
        }
        LOG(INFO) << "low light unlock ready (lux <= " << lowLightLux_ << ", brightness <= "
                  << lowLightBrightness_ << ")";
        while (true) {
            ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
        }
    }

    void applyTouchFodLocked() {
        bool on = fodRequested_ && (!(ignoreTouches_ && keyguardOp_) || displayOff_);
        fodEnabled_ = on;
        if (!on) {
            lightPending_ = false;
            setLocalHbm(false);
        }
        int buf[MAX_BUF_SIZE] = {TOUCH_ID, Touch_Fod_Enable, on ? 1 : 0};
        ioctl(touch_fd_.get(), TOUCH_IOC_SET_CUR_VALUE, &buf);
    }

    void setTouchFod(bool on) {
        std::lock_guard<std::mutex> lock(fodLock_);
        fodRequested_ = on;
        applyTouchFodLocked();
    }

    void setFodStatus(int value) { setTouchFod(value == FOD_STATUS_ON); }

    void setFingerDown(bool pressed) { setTouchFod(pressed); }
};

static UdfpsHandler* create() {
    return new XiaomiMalachiteUdfpsHandler();
}

static void destroy(UdfpsHandler* handler) {
    delete handler;
}

extern "C" UdfpsHandlerFactory UDFPS_HANDLER_FACTORY = {
        .create = create,
        .destroy = destroy,
};
