#pragma once

#include "ui/AppTypes.hpp"
#include "ui/Input.hpp"

#include <SDL.h>
#include <SDL_ttf.h>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ui {

enum class HitKind {
    None,
    SelectTab,
    GoBack,
    OpenNowPlaying,
    ListRow,         // arg1 = índice absoluto en items
    UpcomingRow,     // arg1 = índice en upcoming (0..4)
    SettingsMenuRow, // arg1 = índice de fila en Ajustes (0..2)
    ServerListRow,   // arg1 = índice absoluto en Servidores
    ServerFormRow,   // arg1 = índice de campo en formulario (0..5)
    HelpButton,      // button = botón lógico a disparar
    KeyboardKey,     // arg1 = row, arg2 = col
    KeyboardOutside,
    ConfirmDeleteYes,
    ConfirmDeleteNo
};

struct HitResult {
    HitKind kind = HitKind::None;
    Tab tab = Tab::Artists;
    Button button = Button::None;
    int arg1 = 0;
    int arg2 = 0;
};

// Capa visual sobria para NaviWU (solo rectángulos, texto cacheado e imagen de carátula actual).
// Paleta: fondo #121212, paneles #1C1C1C, texto #F2F2F2, secundario #9A9A9A, acento único #FFB454.
class Renderer {
public:
    Renderer() = default;
    ~Renderer();

    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    bool init(SDL_Renderer* sdlRenderer);
    void shutdown();

    void render(const RenderModel& model);

    // Resuelve qué elemento visual corresponde a un toque en coordenadas lógicas 1280x720.
    HitResult hitTest(int x, int y) const;

    static constexpr int kScreenWidth = 1280;
    static constexpr int kScreenHeight = 720;
    static constexpr size_t kVisibleListRows = 8;

private:
    struct CachedText {
        SDL_Texture* texture = nullptr;
        int w = 0;
        int h = 0;
    };

    struct Hitbox {
        SDL_Rect rect{0, 0, 0, 0};
        HitResult result;
        bool modal = false;
    };

    void addHitbox(int x, int y, int w, int h, HitResult res, bool modal = false);

    const CachedText* getCachedText(TTF_Font* font, const std::string& text, SDL_Color color);
    void clearTextCache();

    void drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color);
    void drawTextRight(TTF_Font* font, const std::string& text, int rightX, int y, SDL_Color color);
    void drawTextCentered(TTF_Font* font, const std::string& text, int centerX, int centerY, SDL_Color color);
    void drawRect(int x, int y, int w, int h, SDL_Color color);
    int drawButtonPill(int x, int y, const std::string& keyLabel);
    int drawButtonHint(int x, int y, const std::string& keyLabel, const std::string& actionLabel,
                       Button tapButton = Button::None, bool modal = false);
    int drawDualButtonHint(int x, int y, const std::string& leftKey, Button leftBtn,
                           const std::string& rightKey, Button rightBtn, const std::string& actionLabel);
    void drawCoverOrPlaceholder(SDL_Texture* texture, int x, int y, int size, SDL_Color placeholderBg);

    void renderTopBar(const RenderModel& model);
    void renderListView(const RenderModel& model);
    void renderNowPlayingView(const RenderModel& model);
    void renderSettingsView(const RenderModel& model);
    void renderServersList(const RenderModel& model);
    void renderServerForm(const RenderModel& model);
    void renderBottomPlayerBar(const RenderModel& model);
    void renderHelpStrip(const RenderModel& model);
    void renderDeleteConfirmModal(const DeleteConfirmState& confirm);
    void renderKeyboardModal(const OnScreenKeyboard& kb);

    static std::string truncateUtf8(const std::string& s, size_t maxChars);
    static std::string formatTime(int seconds);
    static std::string maskString(const std::string& s);

    SDL_Renderer* sdl_ = nullptr;
    TTF_Font* fontLarge_ = nullptr;  // 28 px
    TTF_Font* fontMedium_ = nullptr; // 22 px
    TTF_Font* fontSmall_ = nullptr;  // 17 px

    std::unordered_map<std::string, CachedText> textCache_;
    std::vector<Hitbox> hitboxes_;
    bool modalActive_ = false;
};

} // namespace ui
