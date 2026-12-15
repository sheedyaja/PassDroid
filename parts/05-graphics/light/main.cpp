// SPDX-License-Identifier: GPL-3.0-or-later
// One light, the display backlight: Android's 0-255 goes to /sys/class/backlight/backlight/brightness (0-max).
#include <aidl/android/hardware/light/BnLights.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/strings.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <string>
#include <vector>

using namespace aidl::android::hardware::light;

namespace {
const std::string kDir = "/sys/class/backlight/backlight/";

class Lights : public BnLights {
  public:
    Lights() {
        std::string s;
        if (!android::base::ReadFileToString(kDir + "max_brightness", &s) ||
            !android::base::ParseInt(android::base::Trim(s), &max_, 1, 65535)) {
            LOG(ERROR) << "cannot read max_brightness, assuming " << max_;
        }
    }

    ndk::ScopedAStatus setLightState(int id, const HwLightState& state) override {
        if (id != 0) return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
        const uint32_t c = static_cast<uint32_t>(state.color);
        const uint32_t level =
                (77 * ((c >> 16) & 0xff) + 150 * ((c >> 8) & 0xff) + 29 * (c & 0xff)) >> 8;
        // Rounded; any level above 0 keeps the screen readable (1 % at least).
        int v = static_cast<int>((level * max_ + 127) / 255);
        if (level > 0 && v < max_ / 100) v = max_ / 100;
        if (!android::base::WriteStringToFile(std::to_string(v), kDir + "brightness")) {
            PLOG(ERROR) << "cannot set brightness";
            return ndk::ScopedAStatus::fromServiceSpecificError(errno ? errno : EIO);
        }
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getLights(std::vector<HwLight>* lights) override {
        HwLight l;
        l.id = 0;
        l.ordinal = 0;
        l.type = LightType::BACKLIGHT;
        lights->push_back(l);
        return ndk::ScopedAStatus::ok();
    }

  private:
    int max_ = 4095;
};
}  // namespace

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    auto lights = ndk::SharedRefBase::make<Lights>();
    const std::string instance = std::string(Lights::descriptor) + "/default";
    CHECK(AServiceManager_addService(lights->asBinder().get(), instance.c_str()) == STATUS_OK);
    ABinderProcess_joinThreadPool();
    return 1;
}
