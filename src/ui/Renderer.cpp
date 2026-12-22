#include "ui/Renderer.hpp"
#include "i18n/I18n.hpp"

#include <cstdio>

namespace ui {

namespace {

constexpr const char* kFontPathPrimary = "fs:/vol/content/font.ttf";
constexpr const char* kFontPathFallback = "/vol/content/font.ttf";
constexpr size_t kMaxCachedTextures = 320;

// Paleta sobria de reproductor de música (sin degradados ni bordes)
const SDL_Color kBg{18, 18, 18, 255};          // #121212
const SDL_Color kPanel{28, 28, 28, 255};       // #1C1C1C
const SDL_Color kSelected{37, 37, 37, 255};    // #252525
const SDL_Color kPlaceholder{38, 38, 38, 255}; // #262626
const SDL_Color kPillBg{42, 42, 42, 255};      // #2A2A2A
const SDL_Color kTrackBg{54, 54, 54, 255};     // #363636
const SDL_Color kText{242, 242, 242, 255};     // #F2F2F2 (blanco roto)
const SDL_Color kMuted{154, 154, 154, 255};    // #9A9A9A (gris secundario)
const SDL_Color kDimText{110, 110, 110, 255};  // #6E6E6E
const SDL_Color kAccent{255, 180, 84, 255};    // #FFB454 (único color de acento ámbar)

TTF_Font* openFontWithFallback(int ptsize) {
    TTF_Font* f = TTF_OpenFont(kFontPathPrimary, ptsize);
    if (!f) {
        f = TTF_OpenFont(kFontPathFallback, ptsize);
    }
    return f;
}

bool pointInRect(int x, int y, const SDL_Rect& r) {
    return x >= r.x && x < (r.x + r.w) && y >= r.y && y < (r.y + r.h);
}

} // namespace

Renderer::~Renderer() {
    shutdown();
}

bool Renderer::init(SDL_Renderer* sdlRenderer) {
    sdl_ = sdlRenderer;
    fontLarge_ = openFontWithFallback(28);
    fontMedium_ = openFontWithFallback(22);
    fontSmall_ = openFontWithFallback(17);
    return sdl_ != nullptr && fontLarge_ != nullptr && fontMedium_ != nullptr && fontSmall_ != nullptr;
}

void Renderer::shutdown() {
    clearTextCache();
    hitboxes_.clear();
    if (fontSmall_)  { TTF_CloseFont(fontSmall_);  fontSmall_ = nullptr; }
    if (fontMedium_) { TTF_CloseFont(fontMedium_); fontMedium_ = nullptr; }
    if (fontLarge_)  { TTF_CloseFont(fontLarge_);  fontLarge_ = nullptr; }
    sdl_ = nullptr;
}

void Renderer::addHitbox(int x, int y, int w, int h, HitResult res, bool modal) {
    if (w <= 0 || h <= 0) return;
    hitboxes_.push_back(Hitbox{SDL_Rect{x, y, w, h}, res, modal});
}

HitResult Renderer::hitTest(int x, int y) const {
    // Recorrer de atrás hacia delante (lo dibujado encima tiene prioridad).
    for (auto it = hitboxes_.rbegin(); it != hitboxes_.rend(); ++it) {
        if (modalActive_ && !it->modal) {
            continue;
        }
        if (pointInRect(x, y, it->rect)) {
            return it->result;
        }
    }
    if (modalActive_) {
        HitResult outside;
        outside.kind = HitKind::KeyboardOutside;
        return outside;
    }
    return HitResult{};
}

void Renderer::clearTextCache() {
    for (auto& kv : textCache_) {
        if (kv.second.texture) {
            SDL_DestroyTexture(kv.second.texture);
        }
    }
    textCache_.clear();
}

const Renderer::CachedText* Renderer::getCachedText(TTF_Font* font, const std::string& text, SDL_Color color) {
    if (!sdl_ || !font || text.empty()) {
        return nullptr;
    }

    char prefix[36];
    std::snprintf(prefix, sizeof(prefix), "%p_%02x%02x%02x_",
                  static_cast<void*>(font), color.r, color.g, color.b);
    std::string key = std::string(prefix) + text;

    auto it = textCache_.find(key);
    if (it != textCache_.end()) {
        return &it->second;
    }

    if (textCache_.size() >= kMaxCachedTextures) {
        clearTextCache();
    }

    SDL_Surface* surf = TTF_RenderUTF8_Blended(font, text.c_str(), color);
    if (!surf) {
        return nullptr;
    }

    SDL_Texture* tex = SDL_CreateTextureFromSurface(sdl_, surf);
    CachedText entry{tex, surf->w, surf->h};
    SDL_FreeSurface(surf);

    if (!tex) {
        return nullptr;
    }

    auto inserted = textCache_.emplace(std::move(key), entry);
    return &inserted.first->second;
}

void Renderer::drawText(TTF_Font* font, const std::string& text, int x, int y, SDL_Color color) {
    const CachedText* ct = getCachedText(font, text, color);
    if (!ct) return;
    SDL_Rect dst{x, y, ct->w, ct->h};
    SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
}

void Renderer::drawTextRight(TTF_Font* font, const std::string& text, int rightX, int y, SDL_Color color) {
    const CachedText* ct = getCachedText(font, text, color);
    if (!ct) return;
    SDL_Rect dst{rightX - ct->w, y, ct->w, ct->h};
    SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
}

void Renderer::drawTextCentered(TTF_Font* font, const std::string& text, int centerX, int centerY, SDL_Color color) {
    const CachedText* ct = getCachedText(font, text, color);
    if (!ct) return;
    SDL_Rect dst{centerX - ct->w / 2, centerY - ct->h / 2, ct->w, ct->h};
    SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
}

void Renderer::drawRect(int x, int y, int w, int h, SDL_Color color) {
    if (w <= 0 || h <= 0) return;
    SDL_SetRenderDrawColor(sdl_, color.r, color.g, color.b, color.a);
    SDL_Rect r{x, y, w, h};
    SDL_RenderFillRect(sdl_, &r);
}

int Renderer::drawButtonPill(int x, int y, const std::string& keyLabel) {
    const CachedText* ct = getCachedText(fontSmall_, keyLabel, kText);
    const int textW = ct ? ct->w : 14;
    const int pillW = (textW + 14 < 26) ? 26 : (textW + 14);
    const int pillH = 24;

    drawRect(x, y, pillW, pillH, kPillBg);
    if (ct) {
        SDL_Rect dst{x + (pillW - ct->w) / 2, y + (pillH - ct->h) / 2, ct->w, ct->h};
        SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
    }
    return x + pillW;
}

int Renderer::drawButtonHint(int x, int y, const std::string& keyLabel, const std::string& actionLabel,
                             Button tapButton, bool modal) {
    const int startX = x;
    int curX = drawButtonPill(x, y, keyLabel) + 8;
    const CachedText* ct = getCachedText(fontSmall_, actionLabel, kMuted);
    if (ct) {
        SDL_Rect dst{curX, y + (24 - ct->h) / 2, ct->w, ct->h};
        SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
        curX += ct->w;
    }
    if (tapButton != Button::None) {
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = tapButton;
        addHitbox(startX - 4, y - 6, (curX - startX) + 8, 36, hr, modal);
    }
    return curX + 22;
}

int Renderer::drawDualButtonHint(int x, int y, const std::string& leftKey, Button leftBtn,
                                 const std::string& rightKey, Button rightBtn, const std::string& actionLabel) {
    const int leftStart = x;
    int curX = drawButtonPill(x, y, leftKey);
    {
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = leftBtn;
        addHitbox(leftStart - 4, y - 6, (curX - leftStart) + 6, 36, hr, false);
    }
    curX += 4;
    const int rightStart = curX;
    curX = drawButtonPill(curX, y, rightKey) + 8;
    const CachedText* ct = getCachedText(fontSmall_, actionLabel, kMuted);
    if (ct) {
        SDL_Rect dst{curX, y + (24 - ct->h) / 2, ct->w, ct->h};
        SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
        curX += ct->w;
    }
    {
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = rightBtn;
        addHitbox(rightStart, y - 6, (curX - rightStart) + 4, 36, hr, false);
    }
    return curX + 22;
}

void Renderer::drawCoverOrPlaceholder(SDL_Texture* texture, int x, int y, int size, SDL_Color placeholderBg) {
    if (texture) {
        SDL_Rect dst{x, y, size, size};
        SDL_RenderCopy(sdl_, texture, nullptr, &dst);
        return;
    }

    drawRect(x, y, size, size, placeholderBg);
    const int inner = size / 3;
    const int ix = x + (size - inner) / 2;
    const int iy = y + (size - inner) / 2;
    drawRect(ix, iy, inner, inner, kTrackBg);
    const int hole = inner / 3;
    drawRect(x + (size - hole) / 2, y + (size - hole) / 2, hole, hole, placeholderBg);
}

std::string Renderer::truncateUtf8(const std::string& s, size_t maxChars) {
    if (maxChars < 4) return s;
    size_t chars = 0;
    size_t bytePos = 0;
    while (bytePos < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[bytePos]);
        size_t charLen = 1;
        if ((c & 0xE0U) == 0xC0U) charLen = 2;
        else if ((c & 0xF0U) == 0xE0U) charLen = 3;
        else if ((c & 0xF8U) == 0xF0U) charLen = 4;

        if (chars + 1 >= maxChars && (bytePos + charLen) < s.size()) {
            return s.substr(0, bytePos) + "...";
        }
        bytePos += charLen;
        ++chars;
    }
    return s;
}

std::string Renderer::formatTime(int seconds) {
    if (seconds < 0) seconds = 0;
    const int mins = seconds / 60;
    const int secs = seconds % 60;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", mins, secs);
    return std::string(buf);
}

std::string Renderer::maskString(const std::string& s) {
    size_t chars = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0U) != 0x80U) ++chars;
    }
    std::string out;
    out.reserve(chars * 3);
    for (size_t i = 0; i < chars; ++i) {
        out += "•";
    }
    return out;
}

void Renderer::render(const RenderModel& model) {
    hitboxes_.clear();
    modalActive_ = false;

    SDL_SetRenderDrawColor(sdl_, kBg.r, kBg.g, kBg.b, kBg.a);
    SDL_RenderClear(sdl_);

    renderTopBar(model);

    if (model.activeTab == Tab::NowPlaying) {
        renderNowPlayingView(model);
    } else if (model.activeTab == Tab::Settings) {
        renderSettingsView(model);
        renderBottomPlayerBar(model);
    } else {
        renderListView(model);
        renderBottomPlayerBar(model);
    }

    renderHelpStrip(model);

    if (model.deleteConfirm && model.deleteConfirm->open) {
        modalActive_ = true;
        renderDeleteConfirmModal(*model.deleteConfirm);
    }
    if (model.keyboard && model.keyboard->isOpen()) {
        modalActive_ = true;
        renderKeyboardModal(*model.keyboard);
    }

    SDL_RenderPresent(sdl_);
}

void Renderer::renderTopBar(const RenderModel& model) {
    // Fila 1 (y = 22): exclusivamente pestañas ZL .. tabs .. ZR (sin nada que pueda solaparse).
    int curX = 40;
    const int tabY = 22;

    const int zlEnd = drawButtonPill(curX, tabY + 2, "ZL");
    {
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = Button::ZL;
        addHitbox(curX - 6, tabY - 8, (zlEnd - curX) + 12, 42, hr);
    }
    curX = zlEnd + 18;

    for (int i = 0; i < static_cast<int>(Tab::Count); ++i) {
        const Tab t = static_cast<Tab>(i);
        const bool active = (t == model.activeTab);
        std::string label = tabLabel(t);
        if (t == Tab::Queue && model.queueSize > 0) {
            label += "·" + std::to_string(model.queueSize);
        }

        const CachedText* ct = getCachedText(fontMedium_, label, active ? kText : kMuted);
        if (ct) {
            SDL_Rect dst{curX, tabY, ct->w, ct->h};
            SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
            if (active) {
                drawRect(curX, tabY + ct->h + 5, ct->w, 3, kAccent);
            }
            HitResult hr;
            hr.kind = HitKind::SelectTab;
            hr.tab = t;
            addHitbox(curX - 8, tabY - 8, ct->w + 16, 44, hr);
            curX += ct->w + 22;
        }
    }

    const int zrStart = curX - 4;
    const int zrEnd = drawButtonPill(zrStart, tabY + 2, "ZR");
    {
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = Button::ZR;
        addHitbox(zrStart - 6, tabY - 8, (zrEnd - zrStart) + 12, 42, hr);
    }

    // Fila 2 (y = 72): miga de pan / botón Atrás a la izquierda, y toast/depuración a la derecha.
    // Así la línea de depuración nunca se solapa con las pestañas.
    const int subY = 72;
    std::string leftCrumb;
    bool crumbCanGoBack = false;

    if (model.activeTab == Tab::Settings) {
        if (model.settingsView == SettingsView::ServersList) {
            leftCrumb = i18n::tr("← Ajustes  ›  Servidores", "← Settings  ›  Servers");
            crumbCanGoBack = true;
        } else if (model.settingsView == SettingsView::ServerForm && model.serverForm) {
            leftCrumb = (model.serverForm->editingIndex < 0)
                ? i18n::tr("← Servidores  ›  Añadir servidor", "← Servers  ›  Add server")
                : i18n::tr("← Servidores  ›  Editar servidor", "← Servers  ›  Edit server");
            crumbCanGoBack = true;
        }
    } else if (model.activeTab != Tab::NowPlaying && (model.canGoBack || model.activeTab == Tab::Search)) {
        if (!model.breadcrumb.empty()) {
            leftCrumb = model.canGoBack ? ("← " + model.breadcrumb) : model.breadcrumb;
            crumbCanGoBack = model.canGoBack;
        }
    }

    if (!leftCrumb.empty()) {
        const size_t maxCrumbChars = (model.debugMode || !model.toastMessage.empty()) ? 44 : 76;
        const std::string txt = truncateUtf8(leftCrumb, maxCrumbChars);
        const CachedText* ct = getCachedText(fontSmall_, txt, crumbCanGoBack ? kText : kMuted);
        if (ct) {
            SDL_Rect dst{48, subY, ct->w, ct->h};
            SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
            if (crumbCanGoBack) {
                HitResult hr;
                hr.kind = HitKind::GoBack;
                addHitbox(40, subY - 6, ct->w + 24, 34, hr);
            }
        }
    }

    if (!model.toastMessage.empty()) {
        drawTextRight(fontSmall_, truncateUtf8(model.toastMessage, 40), kScreenWidth - 48, subY, kAccent);
    } else if (model.debugMode) {
        char dbg[112];
        std::snprintf(dbg, sizeof(dbg), "%s · Buf %.1fs (%d%%) · Und %u",
                      model.serverLabel.empty() ? "Offline" : model.serverLabel.c_str(),
                      static_cast<double>(model.player.bufferedMs) / 1000.0,
                      model.player.bufferPercent,
                      model.player.underrunCount);
        drawTextRight(fontSmall_, dbg, kScreenWidth - 48, subY, kDimText);
    } else if (model.gamePadScreenOff) {
        drawTextRight(fontSmall_, i18n::tr("LCD apagado", "LCD off"), kScreenWidth - 48, subY, kMuted);
    }
}

void Renderer::renderListView(const RenderModel& model) {
    const int listX = 48;
    const int listY = 108;
    const int listW = kScreenWidth - 96;
    const int rowH = 52;
    const int listH = static_cast<int>(kVisibleListRows) * rowH;

    if (model.activeServerIndex < 0) {
        drawText(fontLarge_, i18n::tr("No hay ningún servidor configurado", "No server configured"),
                 listX, listY + 48, kText);
        drawText(fontMedium_, i18n::tr("Toca aquí o pulsa A para configurar un servidor.",
                                       "Tap here or press A to add a server."),
                 listX, listY + 98, kMuted);
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = Button::A;
        addHitbox(listX, listY + 40, listW, 120, hr);
        return;
    }

    if (!model.connected && !model.connecting && !model.connectionError.empty()) {
        drawText(fontLarge_, i18n::tr("No se pudo conectar con el servidor", "Could not connect to server"),
                 listX, listY + 48, kText);
        drawText(fontMedium_, truncateUtf8(model.connectionError, 76), listX, listY + 98, kMuted);
        drawText(fontSmall_, i18n::tr("Toca aquí o pulsa A para reintentar (o ve a Ajustes).",
                                      "Tap here or press A to retry (or open Settings)."),
                 listX, listY + 148, kAccent);
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = Button::A;
        addHitbox(listX, listY + 40, listW, 150, hr);
        return;
    }

    if (model.connecting || model.loadingView) {
        drawText(fontMedium_,
                 model.connecting ? i18n::tr("Conectando...", "Connecting...")
                                  : i18n::tr("Cargando...", "Loading..."),
                 listX, listY + 48, kMuted);
        return;
    }

    if (!model.viewError.empty()) {
        drawText(fontLarge_, i18n::tr("Error al cargar", "Failed to load"), listX, listY + 48, kText);
        drawText(fontMedium_, truncateUtf8(model.viewError, 76), listX, listY + 98, kMuted);
        drawText(fontSmall_, i18n::tr("Toca aquí o pulsa A para reintentar.",
                                      "Tap here or press A to retry."),
                 listX, listY + 148, kAccent);
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = Button::A;
        addHitbox(listX, listY + 40, listW, 150, hr);
        return;
    }

    if (!model.items || model.items->empty()) {
        const std::string emptyMsg = (model.activeTab == Tab::Queue)
            ? i18n::tr("La cola está vacía.", "Queue is empty.")
            : i18n::tr("No hay elementos para mostrar.", "Nothing to display.");
        drawText(fontMedium_, emptyMsg, listX, listY + 48, kMuted);
        return;
    }

    const auto& items = *model.items;
    const size_t total = items.size();
    const size_t start = model.scrollOffset;
    const size_t end = (start + kVisibleListRows < total) ? (start + kVisibleListRows) : total;

    for (size_t idx = start; idx < end; ++idx) {
        const size_t row = idx - start;
        const int y = listY + static_cast<int>(row) * rowH;
        const bool isSelected = (idx == model.selected);
        const ListEntry& item = items[idx];

        if (isSelected) {
            drawRect(listX, y + 2, listW, rowH - 4, kSelected);
            drawRect(listX, y + 2, 4, rowH - 4, kAccent);
        }

        HitResult hr;
        hr.kind = HitKind::ListRow;
        hr.arg1 = static_cast<int>(idx);
        addHitbox(listX, y, listW, rowH, hr);

        const bool isNowPlayingInQueue =
            (model.activeTab == Tab::Queue && idx == model.queueIndex &&
             model.player.state != audio::PlayerState::Stopped);

        SDL_Color primaryColor = kText;
        if (isNowPlayingInQueue || item.kind == EntryKind::Action) {
            primaryColor = kAccent;
        }

        const CachedText* primaryCt = getCachedText(fontMedium_, truncateUtf8(item.primary, 52), primaryColor);
        if (primaryCt) {
            SDL_Rect dst{listX + 22, y + (rowH - primaryCt->h) / 2, primaryCt->w, primaryCt->h};
            SDL_RenderCopy(sdl_, primaryCt->texture, nullptr, &dst);
        }

        if (!item.secondary.empty()) {
            const CachedText* secCt = getCachedText(fontSmall_, truncateUtf8(item.secondary, 34), kMuted);
            if (secCt) {
                SDL_Rect dst{listX + listW - 22 - secCt->w, y + (rowH - secCt->h) / 2, secCt->w, secCt->h};
                SDL_RenderCopy(sdl_, secCt->texture, nullptr, &dst);
            }
        }
    }

    if (total > kVisibleListRows) {
        const int trackX = kScreenWidth - 26;
        const int trackY = listY + 6;
        const int trackH = listH - 12;
        drawRect(trackX, trackY, 3, trackH, kPanel);

        int thumbH = static_cast<int>((trackH * kVisibleListRows) / total);
        if (thumbH < 28) thumbH = 28;
        const int maxScroll = static_cast<int>(total - kVisibleListRows);
        const int thumbY = trackY + static_cast<int>(((trackH - thumbH) * static_cast<int>(start)) / maxScroll);
        drawRect(trackX, thumbY, 3, thumbH, kAccent);
    }

    if (!model.letterIndicator.empty()) {
        const int boxSize = 68;
        const int bx = kScreenWidth - 128;
        const int by = listY + (listH - boxSize) / 2;
        drawRect(bx, by, boxSize, boxSize, kPanel);
        drawRect(bx, by + boxSize - 3, boxSize, 3, kAccent);
        drawTextCentered(fontLarge_, model.letterIndicator, bx + boxSize / 2, by + boxSize / 2, kAccent);
    }
}

void Renderer::renderSettingsView(const RenderModel& model) {
    if (model.settingsView == SettingsView::ServersList) {
        renderServersList(model);
        return;
    }
    if (model.settingsView == SettingsView::ServerForm) {
        renderServerForm(model);
        return;
    }

    const int listX = 48;
    const int listY = 108;
    const int listW = kScreenWidth - 96;
    const int rowH = 56;

    const std::string bitrateStr = (model.activeBitrate > 0)
        ? (std::to_string(model.activeBitrate) + " kbps (MP3)")
        : i18n::tr("Original (sin límite)", "Original (no limit)");
    const std::string activeSrv = model.activeServerName.empty()
        ? i18n::tr("Sin configurar", "Not configured") : model.activeServerName;

    struct Row { std::string left; std::string right; };
    const Row rows[4] = {
        {i18n::tr("Servidores", "Servers"), activeSrv},
        {i18n::tr("Calidad de audio", "Audio quality"), bitrateStr},
        {i18n::tr("Idioma", "Language"), model.languageDisplay},
        {i18n::tr("Modo depuración", "Debug mode"),
         model.debugMode ? i18n::tr("Visible", "Visible") : i18n::tr("Oculto", "Hidden")}
    };

    for (int i = 0; i < 4; ++i) {
        const int y = listY + i * rowH;
        const bool sel = (i == model.settingsMenuSelected);
        if (sel) {
            drawRect(listX, y + 2, listW, rowH - 4, kSelected);
            drawRect(listX, y + 2, 4, rowH - 4, kAccent);
        }

        HitResult hr;
        hr.kind = HitKind::SettingsMenuRow;
        hr.arg1 = i;
        addHitbox(listX, y, listW, rowH, hr);

        const CachedText* lct = getCachedText(fontMedium_, rows[i].left, kText);
        if (lct) {
            SDL_Rect dst{listX + 22, y + (rowH - lct->h) / 2, lct->w, lct->h};
            SDL_RenderCopy(sdl_, lct->texture, nullptr, &dst);
        }
        const CachedText* rct = getCachedText(fontSmall_, rows[i].right,
                                              (i == 0 && model.activeServerIndex >= 0) ? kAccent : kMuted);
        if (rct) {
            SDL_Rect dst{listX + listW - 22 - rct->w, y + (rowH - rct->h) / 2, rct->w, rct->h};
            SDL_RenderCopy(sdl_, rct->texture, nullptr, &dst);
        }
    }
}

void Renderer::renderServersList(const RenderModel& model) {
    const int listX = 48;
    const int listY = 108;
    const int listW = kScreenWidth - 96;
    const int rowH = 52;

    const size_t serverCount = model.servers ? model.servers->size() : 0;
    const size_t totalRows = serverCount + 1;

    if (serverCount == 0) {
        drawText(fontMedium_, i18n::tr("No hay servidores guardados todavía.", "No servers saved yet."),
                 listX, listY + 14, kMuted);
        const int btnY = listY + 66;
        drawRect(listX, btnY, listW, rowH, kSelected);
        drawRect(listX, btnY, 4, rowH, kAccent);
        HitResult hr;
        hr.kind = HitKind::ServerListRow;
        hr.arg1 = 0;
        addHitbox(listX, btnY, listW, rowH, hr);

        const CachedText* ct = getCachedText(fontMedium_, i18n::tr("Añadir servidor...", "Add server..."), kAccent);
        if (ct) {
            SDL_Rect dst{listX + 22, btnY + (rowH - ct->h) / 2, ct->w, ct->h};
            SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
        }
        return;
    }

    size_t start = 0;
    if (model.serverListSelected >= static_cast<int>(kVisibleListRows)) {
        start = static_cast<size_t>(model.serverListSelected) - kVisibleListRows + 1;
    }
    const size_t end = (start + kVisibleListRows < totalRows) ? (start + kVisibleListRows) : totalRows;

    for (size_t idx = start; idx < end; ++idx) {
        const size_t row = idx - start;
        const int y = listY + static_cast<int>(row) * rowH;
        const bool sel = (static_cast<int>(idx) == model.serverListSelected);

        if (sel) {
            drawRect(listX, y + 2, listW, rowH - 4, kSelected);
            drawRect(listX, y + 2, 4, rowH - 4, kAccent);
        }

        HitResult hr;
        hr.kind = HitKind::ServerListRow;
        hr.arg1 = static_cast<int>(idx);
        addHitbox(listX, y, listW, rowH, hr);

        if (idx < serverCount) {
            const auto& srv = (*model.servers)[idx];
            const bool isActive = (static_cast<int>(idx) == model.activeServerIndex);

            const CachedText* nameCt = getCachedText(fontMedium_, truncateUtf8(srv.name, 36),
                                                     isActive ? kAccent : kText);
            if (nameCt) {
                SDL_Rect dst{listX + 22, y + (rowH - nameCt->h) / 2, nameCt->w, nameCt->h};
                SDL_RenderCopy(sdl_, nameCt->texture, nullptr, &dst);
            }

            std::string right = truncateUtf8(srv.url, 38) + "  ·  " + truncateUtf8(srv.user, 16);
            if (isActive) {
                right += i18n::tr("  ·  Activo", "  ·  Active");
            }
            const CachedText* rightCt = getCachedText(fontSmall_, right, isActive ? kText : kMuted);
            if (rightCt) {
                SDL_Rect dst{listX + listW - 22 - rightCt->w, y + (rowH - rightCt->h) / 2, rightCt->w, rightCt->h};
                SDL_RenderCopy(sdl_, rightCt->texture, nullptr, &dst);
            }
        } else {
            const CachedText* addCt = getCachedText(fontMedium_,
                                                    i18n::tr("Añadir servidor...", "Add server..."), kAccent);
            if (addCt) {
                SDL_Rect dst{listX + 22, y + (rowH - addCt->h) / 2, addCt->w, addCt->h};
                SDL_RenderCopy(sdl_, addCt->texture, nullptr, &dst);
            }
        }
    }
}

void Renderer::renderServerForm(const RenderModel& model) {
    if (!model.serverForm) return;
    const ServerFormState& f = *model.serverForm;

    const int listX = 48;
    const int listY = 108;
    const int listW = kScreenWidth - 96;
    const int rowH = 54;

    std::string passDisplay;
    if (f.passwordChanged) {
        passDisplay = f.plainPassword.empty() ? i18n::tr("(obligatorio)", "(required)") : maskString(f.plainPassword);
    } else if (!f.existingToken.empty()) {
        passDisplay = i18n::tr("••••••••  (guardada)", "••••••••  (saved)");
    } else {
        passDisplay = i18n::tr("(obligatorio)", "(required)");
    }

    struct FieldRow {
        std::string label;
        std::string value;
        bool isAction;
    };

    const FieldRow rows[6] = {
        {i18n::tr("Nombre", "Name"),           f.name.empty() ? i18n::tr("(obligatorio)", "(required)") : f.name, false},
        {"URL",                                f.url.empty() ? "http://192.168.1.100:4533" : f.url, false},
        {i18n::tr("Usuario", "Username"),      f.user.empty() ? i18n::tr("(obligatorio)", "(required)") : f.user, false},
        {i18n::tr("Contraseña", "Password"),   passDisplay, false},
        {f.testing ? i18n::tr("Probando conexión...", "Testing connection...")
                   : i18n::tr("Probar conexión", "Test connection"), "", true},
        {i18n::tr("Guardar servidor", "Save server"), "", true}
    };

    for (int i = 0; i < 6; ++i) {
        const int y = listY + i * rowH + (i >= 4 ? 12 : 0);
        const bool sel = (i == f.selectedRow);

        if (sel) {
            drawRect(listX, y + 2, listW, rowH - 4, kSelected);
            drawRect(listX, y + 2, 4, rowH - 4, kAccent);
        }

        HitResult hr;
        hr.kind = HitKind::ServerFormRow;
        hr.arg1 = i;
        addHitbox(listX, y, listW, rowH, hr);

        const SDL_Color labelColor = rows[i].isAction ? kAccent : kText;
        const CachedText* lct = getCachedText(fontMedium_, rows[i].label, labelColor);
        if (lct) {
            SDL_Rect dst{listX + 22, y + (rowH - lct->h) / 2, lct->w, lct->h};
            SDL_RenderCopy(sdl_, lct->texture, nullptr, &dst);
        }

        if (!rows[i].value.empty()) {
            const bool isPlaceholder =
                (i == 0 && f.name.empty()) ||
                (i == 1 && f.url.empty()) ||
                (i == 2 && f.user.empty()) ||
                (i == 3 && !f.passwordChanged && f.existingToken.empty());
            const CachedText* vct = getCachedText(fontSmall_, truncateUtf8(rows[i].value, 54),
                                                  isPlaceholder ? kDimText : kMuted);
            if (vct) {
                SDL_Rect dst{listX + listW - 22 - vct->w, y + (rowH - vct->h) / 2, vct->w, vct->h};
                SDL_RenderCopy(sdl_, vct->texture, nullptr, &dst);
            }
        }
    }

    if (!f.testStatus.empty()) {
        const int statusY = listY + 6 * rowH + 28;
        drawText(fontSmall_, truncateUtf8(f.testStatus, 94), listX + 22, statusY,
                 f.testOk ? kText : kAccent);
    }
}

void Renderer::renderNowPlayingView(const RenderModel& model) {
    const auto& p = model.player;

    const int coverSize = 320;
    const int coverX = 64;
    const int coverY = 132;
    drawCoverOrPlaceholder(model.coverTexture, coverX, coverY, coverSize, kPanel);

    const int infoX = 432;
    const int infoW = kScreenWidth - infoX - 64;

    if (p.song.id.empty()) {
        drawText(fontLarge_, i18n::tr("Nada en reproducción", "Nothing playing"), infoX, 168, kText);
        drawText(fontMedium_, i18n::tr("Elige un artista, álbum o canción para empezar.",
                                       "Pick an artist, album, or song to start."),
                 infoX, 214, kMuted);
        return;
    }

    drawText(fontLarge_, truncateUtf8(p.song.title, 34), infoX, 132, kText);
    drawTextRight(fontLarge_, model.currentSongStarred ? "★" : "☆",
                  infoX + infoW, 132, model.currentSongStarred ? kAccent : kDimText);
    {
        // Tocar la estrella alterna favorita directamente
        HitResult hr;
        hr.kind = HitKind::HelpButton;
        hr.button = Button::X;
        addHitbox(infoX + infoW - 44, 122, 52, 48, hr);
    }

    drawText(fontMedium_, truncateUtf8(p.song.artist, 48), infoX, 174, kMuted);
    if (!p.song.album.empty()) {
        drawText(fontSmall_, truncateUtf8(p.song.album, 62), infoX, 208, kDimText);
    }

    const int barY = 256;
    drawRect(infoX, barY, infoW, 4, kTrackBg);
    if (p.song.durationSec > 0) {
        float ratio = static_cast<float>(p.elapsedSec) / static_cast<float>(p.song.durationSec);
        if (ratio < 0.0f) ratio = 0.0f;
        if (ratio > 1.0f) ratio = 1.0f;
        drawRect(infoX, barY, static_cast<int>(infoW * ratio), 4, kAccent);
    }

    drawText(fontSmall_, formatTime(p.elapsedSec), infoX, barY + 14, kMuted);
    drawTextRight(fontSmall_, formatTime(p.song.durationSec), infoX + infoW, barY + 14, kMuted);

    if (p.state == audio::PlayerState::Error && !p.error.empty()) {
        drawText(fontSmall_, truncateUtf8(p.error, 72), infoX, barY + 46, kAccent);
    } else {
        std::string status = audio::StreamPlayer::stateName(p.state);
        if (model.shuffleEnabled) {
            status += i18n::tr(" · Aleatorio", " · Shuffle");
        }
        drawText(fontSmall_, status, infoX, barY + 46,
                 p.state == audio::PlayerState::Playing ? kAccent : kMuted);
    }

    const int lowerHeaderY = 346;

    if (model.showLyricsPanel) {
        std::string hdr = i18n::tr("Letras", "Lyrics");
        if (model.lyrics.status == net::LyricsStatus::Found && model.lyrics.data.synced) {
            hdr += i18n::tr(" · Sincronizadas", " · Synced");
        }
        drawText(fontSmall_, hdr, infoX, lowerHeaderY, kMuted);

        const int contentY = lowerHeaderY + 36;
        if (model.lyrics.status == net::LyricsStatus::Loading) {
            drawText(fontMedium_, i18n::tr("Buscando letras...", "Searching lyrics..."),
                     infoX, contentY + 24, kMuted);
            return;
        }
        if (model.lyrics.status == net::LyricsStatus::Error) {
            drawText(fontSmall_, truncateUtf8(model.lyrics.error, 74), infoX, contentY + 24, kMuted);
            return;
        }
        if (model.lyrics.status != net::LyricsStatus::Found || model.lyrics.data.lines.empty()) {
            drawText(fontMedium_, i18n::tr("No hay letras disponibles para esta canción.",
                                           "No lyrics available for this song."),
                     infoX, contentY + 24, kDimText);
            return;
        }

        const auto& lines = model.lyrics.data.lines;
        const size_t totalLines = lines.size();
        const size_t visibleLines = 5;
        const int lineH = 50;

        size_t activeIdx = 0;
        size_t startIdx = 0;

        if (model.lyrics.data.synced) {
            for (size_t i = 0; i < totalLines; ++i) {
                if (lines[i].startMs >= 0 && lines[i].startMs <= p.elapsedMs) {
                    activeIdx = i;
                } else if (lines[i].startMs > p.elapsedMs) {
                    break;
                }
            }
            if (activeIdx > 1) {
                startIdx = activeIdx - 1;
            }
            if (startIdx + visibleLines > totalLines && totalLines > visibleLines) {
                startIdx = totalLines - visibleLines;
            }
        } else {
            startIdx = model.lyricsScrollOffset;
            if (startIdx >= totalLines) startIdx = totalLines - 1;
        }

        const size_t endIdx = (startIdx + visibleLines < totalLines) ? (startIdx + visibleLines) : totalLines;
        for (size_t i = startIdx; i < endIdx; ++i) {
            const int y = contentY + static_cast<int>(i - startIdx) * lineH;
            const bool isCurrent = model.lyrics.data.synced && (i == activeIdx);
            if (isCurrent) {
                drawRect(infoX, y + 2, infoW, lineH - 4, kSelected);
                drawRect(infoX, y + 2, 4, lineH - 4, kAccent);
            }
            const std::string& txt = lines[i].text.empty() ? "· · ·" : lines[i].text;
            const SDL_Color col = isCurrent ? kText : (model.lyrics.data.synced ? kMuted : kText);
            const CachedText* ct = getCachedText(isCurrent ? fontMedium_ : fontSmall_,
                                                 truncateUtf8(txt, isCurrent ? 50 : 64), col);
            if (ct) {
                SDL_Rect dst{infoX + 18, y + (lineH - ct->h) / 2, ct->w, ct->h};
                SDL_RenderCopy(sdl_, ct->texture, nullptr, &dst);
            }
        }
        return;
    }

    drawText(fontSmall_, i18n::tr("A continuación", "Up next"), infoX, lowerHeaderY, kMuted);

    if (model.upcoming.empty()) {
        drawText(fontSmall_, i18n::tr("No hay más canciones en la cola.", "No upcoming tracks in queue."),
                 infoX, lowerHeaderY + 38, kDimText);
        return;
    }

    const int rowH = 48;
    const int listStartY = lowerHeaderY + 34;
    const size_t maxShown = model.upcoming.size() < 5 ? model.upcoming.size() : 5;

    for (size_t i = 0; i < maxShown; ++i) {
        const int y = listStartY + static_cast<int>(i) * rowH;
        const bool selected = (i == model.upcomingSelected);
        const net::Song& s = model.upcoming[i].song;

        if (selected) {
            drawRect(infoX, y + 2, infoW, rowH - 4, kSelected);
            drawRect(infoX, y + 2, 4, rowH - 4, kAccent);
        }

        HitResult hr;
        hr.kind = HitKind::UpcomingRow;
        hr.arg1 = static_cast<int>(i);
        addHitbox(infoX, y, infoW, rowH, hr);

        const std::string line = truncateUtf8(s.title, 34) + "  ·  " + truncateUtf8(s.artist, 22);
        const CachedText* lineCt = getCachedText(fontSmall_, line, selected ? kText : kMuted);
        if (lineCt) {
            SDL_Rect dst{infoX + 18, y + (rowH - lineCt->h) / 2, lineCt->w, lineCt->h};
            SDL_RenderCopy(sdl_, lineCt->texture, nullptr, &dst);
        }

        if (s.durationSec > 0) {
            const CachedText* durCt = getCachedText(fontSmall_, formatTime(s.durationSec), kDimText);
            if (durCt) {
                SDL_Rect dst{infoX + infoW - 16 - durCt->w, y + (rowH - durCt->h) / 2, durCt->w, durCt->h};
                SDL_RenderCopy(sdl_, durCt->texture, nullptr, &dst);
            }
        }
    }
}

void Renderer::renderBottomPlayerBar(const RenderModel& model) {
    const int barY = 544;
    const int barH = 132;
    drawRect(0, barY, kScreenWidth, barH, kPanel);

    // Tocar la barra inferior abre "Sonando ahora".
    {
        HitResult hr;
        hr.kind = HitKind::OpenNowPlaying;
        addHitbox(0, barY, kScreenWidth, barH, hr);
    }

    const int coverSize = 96;
    const int coverX = 48;
    const int coverY = barY + (barH - coverSize) / 2;
    drawCoverOrPlaceholder(model.coverTexture, coverX, coverY, coverSize, kPlaceholder);

    const int textX = coverX + coverSize + 24;
    const int rightMargin = kScreenWidth - 48;
    const int progW = rightMargin - textX;

    const auto& p = model.player;
    if (p.song.id.empty()) {
        drawText(fontMedium_, i18n::tr("Nada en reproducción", "Nothing playing"), textX, barY + 42, kMuted);
        drawText(fontSmall_, i18n::tr("Selecciona una canción para comenzar.", "Select a song to start playing."),
                 textX, barY + 74, kDimText);
        return;
    }

    drawText(fontLarge_, truncateUtf8(p.song.title, 44), textX, barY + 14, kText);

    std::string subLine = p.song.artist;
    if (!p.song.album.empty()) {
        subLine += " · " + p.song.album;
    }
    drawText(fontMedium_, truncateUtf8(subLine, 60), textX, barY + 50, kMuted);

    const int progY = barY + 88;
    drawRect(textX, progY, progW, 4, kTrackBg);
    if (p.song.durationSec > 0) {
        float ratio = static_cast<float>(p.elapsedSec) / static_cast<float>(p.song.durationSec);
        if (ratio < 0.0f) ratio = 0.0f;
        if (ratio > 1.0f) ratio = 1.0f;
        drawRect(textX, progY, static_cast<int>(progW * ratio), 4, kAccent);
    }

    std::string leftMeta = formatTime(p.elapsedSec);
    if (p.state == audio::PlayerState::Paused) {
        leftMeta += i18n::tr("   ·   En pausa", "   ·   Paused");
    } else if (p.state == audio::PlayerState::Buffering || p.state == audio::PlayerState::Connecting) {
        leftMeta += i18n::tr("   ·   Cargando...", "   ·   Buffering...");
    } else if (p.state == audio::PlayerState::Error) {
        leftMeta += i18n::tr("   ·   Error de red (pulsa Y)", "   ·   Network error (press Y)");
    }
    if (model.shuffleEnabled) {
        leftMeta += i18n::tr("   ·   Aleatorio", "   ·   Shuffle");
    }

    drawText(fontSmall_, leftMeta, textX, progY + 10,
             p.state == audio::PlayerState::Error ? kAccent : kMuted);
    drawTextRight(fontSmall_, formatTime(p.song.durationSec), rightMargin, progY + 10, kMuted);
}

void Renderer::renderHelpStrip(const RenderModel& model) {
    const int stripY = 676;
    drawRect(0, stripY, kScreenWidth, kScreenHeight - stripY, kBg);

    int x = 48;
    const int y = stripY + 10;

    if (model.activeTab == Tab::Settings) {
        if (model.settingsView == SettingsView::Menu) {
            x = drawButtonHint(x, y, "A", i18n::tr("Abrir / Cambiar", "Open / Change"), Button::A);
            x = drawButtonHint(x, y, "Y",
                               model.player.state == audio::PlayerState::Paused
                                   ? i18n::tr("Reanudar", "Resume")
                                   : i18n::tr("Pausa", "Pause"),
                               Button::Y);
            drawButtonHint(x, y, "+", "LCD", Button::Plus);
        } else if (model.settingsView == SettingsView::ServersList) {
            const size_t serverCount = model.servers ? model.servers->size() : 0;
            const bool onServer = (model.serverListSelected >= 0 &&
                                   static_cast<size_t>(model.serverListSelected) < serverCount);
            x = drawButtonHint(x, y, "A",
                               onServer ? i18n::tr("Activar", "Activate") : i18n::tr("Añadir", "Add"),
                               Button::A);
            if (onServer) {
                x = drawButtonHint(x, y, "X", i18n::tr("Editar", "Edit"), Button::X);
                x = drawButtonHint(x, y, "-", i18n::tr("Borrar", "Delete"), Button::Minus);
            }
            drawButtonHint(x, y, "B", i18n::tr("Atrás", "Back"), Button::B);
        } else if (model.settingsView == SettingsView::ServerForm) {
            x = drawButtonHint(x, y, "A", i18n::tr("Editar / Ejecutar", "Edit / Run"), Button::A);
            drawButtonHint(x, y, "B", i18n::tr("Cancelar", "Cancel"), Button::B);
        }
        return;
    }

    if (model.activeTab == Tab::NowPlaying) {
        if (model.showLyricsPanel) {
            if (model.lyrics.status == net::LyricsStatus::Found && !model.lyrics.data.synced) {
                x = drawDualButtonHint(x, y, "↑", Button::Up, "↓", Button::Down,
                                       i18n::tr("Desplazar", "Scroll"));
            }
            x = drawButtonHint(x, y, "B", i18n::tr("A continuación", "Up next"), Button::B);
        } else {
            if (!model.upcoming.empty()) {
                x = drawDualButtonHint(x, y, "↑", Button::Up, "↓", Button::Down,
                                       i18n::tr("Siguiente", "Up next"));
                x = drawButtonHint(x, y, "A", i18n::tr("Saltar", "Play"), Button::A);
            }
            x = drawButtonHint(x, y, "B", i18n::tr("Letras", "Lyrics"), Button::B);
        }
        if (!model.player.song.id.empty()) {
            x = drawButtonHint(x, y, "X",
                               model.currentSongStarred
                                   ? i18n::tr("Quitar ★", "Unstar ★")
                                   : i18n::tr("Favorita", "Favorite"),
                               Button::X);
        }
        x = drawButtonHint(x, y, "Y",
                           model.player.state == audio::PlayerState::Paused
                               ? i18n::tr("Reanudar", "Resume")
                               : i18n::tr("Pausa", "Pause"),
                           Button::Y);
        x = drawDualButtonHint(x, y, "L", Button::L, "R", Button::R, i18n::tr("Pista", "Track"));
        x = drawButtonHint(x, y, "-", i18n::tr("Aleat.", "Shuffle"), Button::Minus);
        drawButtonHint(x, y, "+", "LCD", Button::Plus);
        return;
    }

    const bool hasItems = (model.items && !model.items->empty());
    const bool selectedIsSong = hasItems && (model.items->at(model.selected).kind == EntryKind::Song);

    if (model.activeTab == Tab::Queue) {
        if (hasItems) x = drawButtonHint(x, y, "A", i18n::tr("Saltar", "Play"), Button::A);
    } else if (model.activeTab == Tab::Search) {
        if (hasItems) x = drawButtonHint(x, y, "A",
                                         selectedIsSong ? i18n::tr("Reproducir", "Play")
                                                        : i18n::tr("Abrir", "Open"),
                                         Button::A);
        x = drawButtonHint(x, y, "X",
                           selectedIsSong ? i18n::tr("A la cola", "Queue")
                                          : i18n::tr("Teclado", "Keyboard"),
                           Button::X);
        if (model.canGoBack) x = drawButtonHint(x, y, "B", i18n::tr("Atrás", "Back"), Button::B);
    } else {
        if (hasItems) x = drawButtonHint(x, y, "A",
                                         selectedIsSong ? i18n::tr("Reproducir", "Play")
                                                        : i18n::tr("Abrir", "Open"),
                                         Button::A);
        if (model.canGoBack) x = drawButtonHint(x, y, "B", i18n::tr("Atrás", "Back"), Button::B);
        if (selectedIsSong) x = drawButtonHint(x, y, "X", i18n::tr("A la cola", "Queue"), Button::X);
        if (model.supportsLetterJump) x = drawDualButtonHint(x, y, "←", Button::Left, "→", Button::Right,
                                                             i18n::tr("Letra", "Letter"));
    }

    x = drawButtonHint(x, y, "Y",
                       model.player.state == audio::PlayerState::Paused
                           ? i18n::tr("Reanudar", "Resume")
                           : i18n::tr("Pausa", "Pause"),
                       Button::Y);
    x = drawDualButtonHint(x, y, "L", Button::L, "R", Button::R, i18n::tr("Pista", "Track"));
    x = drawButtonHint(x, y, "-", i18n::tr("Aleat.", "Shuffle"), Button::Minus);
    drawButtonHint(x, y, "+", "LCD", Button::Plus);
}

void Renderer::renderDeleteConfirmModal(const DeleteConfirmState& confirm) {
    SDL_SetRenderDrawBlendMode(sdl_, SDL_BLENDMODE_BLEND);
    drawRect(0, 0, kScreenWidth, kScreenHeight, SDL_Color{10, 10, 10, 220});
    SDL_SetRenderDrawBlendMode(sdl_, SDL_BLENDMODE_NONE);

    const int w = 680;
    const int h = 230;
    const int x = (kScreenWidth - w) / 2;
    const int y = (kScreenHeight - h) / 2;

    drawRect(x, y, w, h, kPanel);
    drawRect(x, y, w, 3, kAccent);

    drawText(fontLarge_, i18n::tr("¿Borrar este servidor?", "Delete this server?"), x + 36, y + 32, kText);
    drawText(fontMedium_, truncateUtf8(confirm.serverName, 44), x + 36, y + 82, kAccent);
    drawText(fontSmall_, truncateUtf8(confirm.serverUrl, 58), x + 36, y + 118, kMuted);

    // Botones táctiles amplios para confirmar o cancelar
    const int btnY = y + h - 62;
    drawRect(x + 36, btnY, 190, 42, kAccent);
    drawTextCentered(fontSmall_, i18n::tr("A  Sí, borrar", "A  Yes, delete"), x + 36 + 95, btnY + 21, kBg);
    {
        HitResult hr;
        hr.kind = HitKind::ConfirmDeleteYes;
        addHitbox(x + 36, btnY, 190, 42, hr, true);
    }

    drawRect(x + 246, btnY, 170, 42, kSelected);
    drawTextCentered(fontSmall_, i18n::tr("B  Cancelar", "B  Cancel"), x + 246 + 85, btnY + 21, kText);
    {
        HitResult hr;
        hr.kind = HitKind::ConfirmDeleteNo;
        addHitbox(x + 246, btnY, 170, 42, hr, true);
    }
}

void Renderer::renderKeyboardModal(const OnScreenKeyboard& kb) {
    SDL_SetRenderDrawBlendMode(sdl_, SDL_BLENDMODE_BLEND);
    drawRect(0, 0, kScreenWidth, kScreenHeight, SDL_Color{10, 10, 10, 225});
    SDL_SetRenderDrawBlendMode(sdl_, SDL_BLENDMODE_NONE);

    const int modalX = 110;
    const int modalY = 86;
    const int modalW = 1060;
    const int modalH = 548;

    drawRect(modalX, modalY, modalW, modalH, kPanel);

    // Evitar que tocar el fondo interno del modal cierre el teclado por accidente.
    {
        HitResult inside;
        inside.kind = HitKind::None;
        addHitbox(modalX, modalY, modalW, modalH, inside, true);
    }

    drawText(fontLarge_, kb.title(), modalX + 36, modalY + 22, kText);
    drawTextRight(fontSmall_, i18n::trs("Modo: ", "Mode: ") + kb.modeLabel(),
                  modalX + modalW - 36, modalY + 30, kAccent);

    const int boxX = modalX + 36;
    const int boxY = modalY + 70;
    const int boxW = modalW - 72;
    const int boxH = 52;
    drawRect(boxX, boxY, boxW, boxH, kBg);
    drawRect(boxX, boxY + boxH - 2, boxW, 2, kAccent);

    const std::string visible = kb.displayText() + "_";
    drawText(fontLarge_, truncateUtf8(visible, 54), boxX + 16, boxY + 9, kText);

    const int gridX = modalX + 36;
    const int gridY = modalY + 144;
    const int gridW = modalW - 72;
    const int keyH = 56;
    const int gap = 8;

    for (int r = 0; r < kb.rowCount(); ++r) {
        const auto keys = kb.rowKeys(r);
        const int cols = static_cast<int>(keys.size());
        const int keyW = (gridW - gap * (cols - 1)) / cols;
        const int y = gridY + r * (keyH + gap);

        for (int c = 0; c < cols; ++c) {
            const int x = gridX + c * (keyW + gap);
            const bool focused = (r == kb.row() && c == kb.col());
            const bool isPrimaryAction = (r == 4 && c == cols - 1);

            SDL_Color bg = kBg;
            SDL_Color fg = kText;
            if (focused) {
                bg = kAccent;
                fg = kBg;
            } else if (isPrimaryAction) {
                bg = kSelected;
                fg = kAccent;
            }

            drawRect(x, y, keyW, keyH, bg);
            TTF_Font* keyFont = (keys[static_cast<size_t>(c)].size() > 5) ? fontSmall_ : fontMedium_;
            drawTextCentered(keyFont, keys[static_cast<size_t>(c)], x + keyW / 2, y + keyH / 2, fg);

            HitResult hr;
            hr.kind = HitKind::KeyboardKey;
            hr.arg1 = r;
            hr.arg2 = c;
            addHitbox(x, y, keyW, keyH, hr, true);
        }
    }

    int hx = modalX + 36;
    const int hy = modalY + modalH - 42;
    hx = drawButtonHint(hx, hy, "A", i18n::tr("Escribir", "Type"), Button::None, true);
    hx = drawButtonHint(hx, hy, "L", i18n::tr("Mayús", "Shift"), Button::L, true);
    hx = drawButtonHint(hx, hy, "R", i18n::tr("Símbolos", "Symbols"), Button::R, true);
    hx = drawButtonHint(hx, hy, "Y", i18n::tr("Borrar", "Del"), Button::Y, true);
    hx = drawButtonHint(hx, hy, "+", i18n::tr("Aceptar", "OK"), Button::Plus, true);
    drawButtonHint(hx, hy, "B", i18n::tr("Cancelar", "Cancel"), Button::B, true);
}

} // namespace ui
