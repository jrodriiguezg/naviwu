#pragma once

#include "audio/StreamPlayer.hpp"
#include "config/ServerStore.hpp"
#include "i18n/I18n.hpp"
#include "net/LyricsLoader.hpp"
#include "net/SubsonicTypes.hpp"
#include "ui/OnScreenKeyboard.hpp"

#include <SDL.h>
#include <cstddef>
#include <string>
#include <vector>

namespace ui {

enum class Tab {
    NowPlaying = 0,
    Artists,
    Albums,
    Songs,
    Favorites,
    Playlists,
    Search,
    Queue,
    Settings,
    Count
};

enum class EntryKind {
    Artist,
    Album,
    Song,
    Playlist,
    Action
};

enum class ActionId {
    None,
    OpenSearchKeyboard,
    RefreshRandomSongs,
    RefreshFavorites,
    RefreshPlaylists,
    LoadMoreAlbums,
    RetryCurrentView,
    ReconnectServer
};

struct ListEntry {
    EntryKind kind = EntryKind::Action;
    ActionId action = ActionId::None;
    std::string primary;
    std::string secondary;
    net::Artist artist;
    net::Album album;
    net::Song song;
    net::Playlist playlist;
};

struct ViewLevel {
    std::string breadcrumb;
    std::vector<ListEntry> items;
    size_t selected = 0;
    size_t scrollOffset = 0;
    bool loaded = false;
    std::string error;
    int nextOffset = 0;
};

struct UpcomingTrack {
    size_t queueOrderIndex = 0;
    net::Song song;
};

enum class SettingsView {
    Menu = 0,
    ServersList,
    ServerForm
};

enum class ServerFormField {
    Name = 0,
    Url,
    User,
    Password,
    TestConnection,
    Save,
    Count
};

struct ServerFormState {
    int editingIndex = -1; // -1 = nuevo servidor, >= 0 = editando índice existente
    std::string name;
    std::string url;
    std::string user;
    std::string plainPassword; // Solo en RAM mientras se edita; nunca se guarda en claro
    std::string existingSalt;
    std::string existingToken;
    bool passwordChanged = false;
    int bitrate = 192;

    int selectedRow = 0;
    bool testing = false;
    bool testOk = false;
    std::string testStatus;
};

struct DeleteConfirmState {
    bool open = false;
    int serverIndex = -1;
    std::string serverName;
    std::string serverUrl;
};

struct RenderModel {
    Tab activeTab = Tab::Artists;
    bool connected = false;
    bool connecting = false;
    bool loadingView = false;
    bool debugMode = false;
    std::string serverLabel;
    std::string activeServerName;
    std::string connectionError;
    std::string breadcrumb;
    std::string viewError;
    std::string toastMessage;
    std::string letterIndicator;

    const std::vector<ListEntry>* items = nullptr;
    size_t selected = 0;
    size_t scrollOffset = 0;
    bool canGoBack = false;
    bool supportsLetterJump = false;

    bool shuffleEnabled = false;
    bool gamePadScreenOff = false;
    size_t queueSize = 0;
    size_t queueIndex = 0;

    std::vector<UpcomingTrack> upcoming;
    size_t upcomingSelected = 0;

    // Letras y favorita en "Sonando ahora"
    bool showLyricsPanel = false;
    bool currentSongStarred = false;
    net::LyricsSnapshot lyrics;
    size_t lyricsScrollOffset = 0;

    // Estado de Ajustes / Servidores
    SettingsView settingsView = SettingsView::Menu;
    int settingsMenuSelected = 0;
    int activeBitrate = 192;
    std::string languageDisplay;
    const std::vector<config::ServerProfile>* servers = nullptr;
    int activeServerIndex = -1;
    int serverListSelected = 0;
    const ServerFormState* serverForm = nullptr;
    const DeleteConfirmState* deleteConfirm = nullptr;

    SDL_Texture* coverTexture = nullptr;
    audio::PlayerSnapshot player;
    const OnScreenKeyboard* keyboard = nullptr;
};

inline const char* tabLabel(Tab tab) {
    switch (tab) {
        case Tab::NowPlaying: return i18n::tr("Sonando", "Playing");
        case Tab::Artists:    return i18n::tr("Artistas", "Artists");
        case Tab::Albums:     return i18n::tr("Álbumes", "Albums");
        case Tab::Songs:      return i18n::tr("Canciones", "Songs");
        case Tab::Favorites:  return i18n::tr("Favoritas", "Favorites");
        case Tab::Playlists:  return "Playlists";
        case Tab::Search:     return i18n::tr("Buscar", "Search");
        case Tab::Queue:      return i18n::tr("Cola", "Queue");
        case Tab::Settings:   return i18n::tr("Ajustes", "Settings");
        default:              return "";
    }
}

} // namespace ui
