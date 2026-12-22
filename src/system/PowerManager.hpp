#pragma once

#include <cstdint>

namespace system_wiiu {

// Gestiona el estado de ahorro de energía (APD / Dim) y la pantalla del GamePad (LCD).
// Independiente de SDL2 para poder reutilizarse fuera de la capa gráfica.
class PowerManager {
public:
    PowerManager();
    ~PowerManager();

    PowerManager(const PowerManager&) = delete;
    PowerManager& operator=(const PowerManager&) = delete;

    // Evita apagado automático (APD) y atenuación de pantalla (Dim) durante la reproducción.
    // Restaura los valores originales al desactivar o destruir el objeto.
    void setKeepAwake(bool enabled);
    bool isKeepAwake() const { return keepAwake_; }

    // Apaga o enciende la pantalla LCD del GamePad manteniendo activos los botones y el audio.
    bool setGamePadScreenOff(bool off);
    bool toggleGamePadScreen();
    bool isGamePadScreenOff() const { return gamePadScreenOff_; }

    // Debe llamarse al entrar al menú HOME / suspender la app para no dejar la pantalla apagada.
    void onEnterBackground();
    void onEnterForeground();

    // Consulta el estado actual reportado por Cafe OS (útil para diagnóstico).
    bool queryApdEnabled() const;
    bool queryDimEnabled() const;

    void restoreAll();

private:
    bool initialized_ = false;
    bool keepAwake_ = false;
    bool originalApdEnabled_ = true;
    bool originalDimEnabled_ = true;

    bool gamePadScreenOff_ = false;
    bool restoreScreenOffOnForeground_ = false;
};

} // namespace system_wiiu
