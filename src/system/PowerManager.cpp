#include "system/PowerManager.hpp"

#include <coreinit/energysaver.h>
#include <vpad/input.h>

namespace system_wiiu {

PowerManager::PowerManager() {
    uint32_t apd = 1;
    uint32_t dim = 1;
    if (IMIsAPDEnabled(&apd) == 0) {
        originalApdEnabled_ = (apd != 0);
    }
    if (IMIsDimEnabled(&dim) == 0) {
        originalDimEnabled_ = (dim != 0);
    }
    initialized_ = true;
}

PowerManager::~PowerManager() {
    restoreAll();
}

void PowerManager::setKeepAwake(bool enabled) {
    if (!initialized_ || keepAwake_ == enabled) {
        return;
    }

    if (enabled) {
        // Capturar estado actual justo antes de desactivar para restaurar fielmente.
        uint32_t apd = 1;
        uint32_t dim = 1;
        if (IMIsAPDEnabled(&apd) == 0) {
            originalApdEnabled_ = (apd != 0);
        }
        if (IMIsDimEnabled(&dim) == 0) {
            originalDimEnabled_ = (dim != 0);
        }

        IMDisableAPD();
        IMDisableDim();
        keepAwake_ = true;
    } else {
        if (originalApdEnabled_) {
            IMEnableAPD();
        }
        if (originalDimEnabled_) {
            IMEnableDim();
        }
        keepAwake_ = false;
    }
}

bool PowerManager::setGamePadScreenOff(bool off) {
    const VPADLcdMode target = off ? VPAD_LCD_OFF : VPAD_LCD_ON;
    if (VPADSetLcdMode(VPAD_CHAN_0, target) == 0) {
        gamePadScreenOff_ = off;
        return true;
    }
    return false;
}

bool PowerManager::toggleGamePadScreen() {
    return setGamePadScreenOff(!gamePadScreenOff_);
}

void PowerManager::onEnterBackground() {
    // Asegurar que la pantalla del GamePad esté encendida al abrir el menú HOME.
    restoreScreenOffOnForeground_ = gamePadScreenOff_;
    if (gamePadScreenOff_) {
        setGamePadScreenOff(false);
    }
}

void PowerManager::onEnterForeground() {
    if (restoreScreenOffOnForeground_) {
        setGamePadScreenOff(true);
        restoreScreenOffOnForeground_ = false;
    }
    if (keepAwake_) {
        IMDisableAPD();
        IMDisableDim();
    }
}

bool PowerManager::queryApdEnabled() const {
    uint32_t value = 0;
    if (IMIsAPDEnabled(&value) == 0) {
        return value != 0;
    }
    return false;
}

bool PowerManager::queryDimEnabled() const {
    uint32_t value = 0;
    if (IMIsDimEnabled(&value) == 0) {
        return value != 0;
    }
    return false;
}

void PowerManager::restoreAll() {
    if (gamePadScreenOff_) {
        VPADSetLcdMode(VPAD_CHAN_0, VPAD_LCD_ON);
        gamePadScreenOff_ = false;
    }
    restoreScreenOffOnForeground_ = false;

    if (keepAwake_) {
        setKeepAwake(false);
    }
}

} // namespace system_wiiu
