#include "audio/PlaybackQueue.hpp"
#include "audio/StreamPlayer.hpp"
#include "config/ServerStore.hpp"
#include "i18n/I18n.hpp"
#include "net/LyricsLoader.hpp"
#include "net/NetworkManager.hpp"
#include "net/SubsonicClient.hpp"
#include "system/PowerManager.hpp"
#include "ui/AppTypes.hpp"
#include "ui/CoverLoader.hpp"
#include "ui/Input.hpp"
#include "ui/OnScreenKeyboard.hpp"
#include "ui/Renderer.hpp"
#include "ui/SdlAudioOutput.hpp"

#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kAlbumsPageSize = 200;
constexpr int kRandomSongsBatch = 40;
constexpr int kCoverSizePx = 400;

enum class KeyboardTarget {
    None,
    Search,
    ServerName,
    ServerUrl,
    ServerUser,
    ServerPassword
};

std::string formatDuration(int seconds) {
    if (seconds <= 0) return "";
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d:%02d", seconds / 60, seconds % 60);
    return std::string(buf);
}

ui::ListEntry makeArtistEntry(const net::Artist& a) {
    ui::ListEntry e;
    e.kind = ui::EntryKind::Artist;
    e.primary = a.name;
    e.secondary = std::to_string(a.albumCount) +
                  (a.albumCount == 1 ? i18n::tr(" álbum", " album") : i18n::tr(" álbumes", " albums"));
    e.artist = a;
    return e;
}

ui::ListEntry makeAlbumEntry(const net::Album& al) {
    ui::ListEntry e;
    e.kind = ui::EntryKind::Album;
    e.primary = al.name;
    e.secondary = al.artist;
    if (al.year > 0) {
        e.secondary += " · " + std::to_string(al.year);
    }
    e.album = al;
    return e;
}

ui::ListEntry makeSongEntry(const net::Song& s) {
    ui::ListEntry e;
    e.kind = ui::EntryKind::Song;
    e.primary = s.title;
    e.secondary = s.starred ? ("★  " + s.artist) : s.artist;
    const std::string dur = formatDuration(s.durationSec);
    if (!dur.empty()) {
        if (!e.secondary.empty()) e.secondary += " · ";
        e.secondary += dur;
    }
    e.song = s;
    return e;
}

ui::ListEntry makePlaylistEntry(const net::Playlist& p) {
    ui::ListEntry e;
    e.kind = ui::EntryKind::Playlist;
    e.primary = p.name;
    e.secondary = std::to_string(p.songCount) +
                  (p.songCount == 1 ? i18n::tr(" canción", " song") : i18n::tr(" canciones", " songs"));
    e.playlist = p;
    return e;
}

ui::ListEntry makeActionEntry(ui::ActionId action, const std::string& label, const std::string& hint = "") {
    ui::ListEntry e;
    e.kind = ui::EntryKind::Action;
    e.action = action;
    e.primary = label;
    e.secondary = hint;
    return e;
}

char normalizedInitialChar(const std::string& text) {
    size_t i = 0;
    while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) {
        ++i;
    }
    if (i >= text.size()) return '#';

    const unsigned char c0 = static_cast<unsigned char>(text[i]);
    if (c0 < 0x80U) {
        if (std::isalpha(c0)) {
            return static_cast<char>(std::toupper(c0));
        }
        return '#';
    }
    if (c0 == 0xC3U && (i + 1) < text.size()) {
        const unsigned char c1 = static_cast<unsigned char>(text[i + 1]);
        if ((c1 >= 0x80U && c1 <= 0x86U) || (c1 >= 0xA0U && c1 <= 0xA6U)) return 'A';
        if ((c1 >= 0x88U && c1 <= 0x8BU) || (c1 >= 0xA8U && c1 <= 0xABU)) return 'E';
        if ((c1 >= 0x8CU && c1 <= 0x8FU) || (c1 >= 0xACU && c1 <= 0xAFU)) return 'I';
        if (c1 == 0x91U || c1 == 0xB1U) return 'N';
        if ((c1 >= 0x92U && c1 <= 0x96U) || (c1 >= 0xB2U && c1 <= 0xB6U)) return 'O';
        if ((c1 >= 0x99U && c1 <= 0x9CU) || (c1 >= 0xB9U && c1 <= 0xBCU)) return 'U';
    }
    return '#';
}

void clampSelectionAndScroll(ui::ViewLevel& lvl) {
    if (lvl.items.empty()) {
        lvl.selected = 0;
        lvl.scrollOffset = 0;
        return;
    }
    if (lvl.selected >= lvl.items.size()) {
        lvl.selected = lvl.items.size() - 1;
    }
    if (lvl.selected < lvl.scrollOffset) {
        lvl.scrollOffset = lvl.selected;
    } else if (lvl.selected >= lvl.scrollOffset + ui::Renderer::kVisibleListRows) {
        lvl.scrollOffset = lvl.selected - ui::Renderer::kVisibleListRows + 1;
    }
}

char jumpByInitialLetter(ui::ViewLevel& lvl, int dir) {
    if (lvl.items.empty()) return '\0';
    const size_t n = lvl.items.size();
    const char startLetter = normalizedInitialChar(lvl.items[lvl.selected].primary);

    size_t idx = lvl.selected;
    for (size_t step = 0; step < n; ++step) {
        idx = (dir > 0) ? ((idx + 1) % n) : ((idx + n - 1) % n);
        if (lvl.items[idx].kind == ui::EntryKind::Action) continue;
        const char letter = normalizedInitialChar(lvl.items[idx].primary);
        if (letter != startLetter) {
            if (dir < 0) {
                while (idx > 0 &&
                       lvl.items[idx - 1].kind != ui::EntryKind::Action &&
                       normalizedInitialChar(lvl.items[idx - 1].primary) == letter) {
                    --idx;
                }
            }
            lvl.selected = idx;
            clampSelectionAndScroll(lvl);
            return letter;
        }
    }
    return startLetter;
}

int nextBitrateValue(int current) {
    static constexpr int kBitrates[] = {128, 192, 256, 320, 0};
    for (size_t i = 0; i < 5; ++i) {
        if (kBitrates[i] == current) {
            return kBitrates[(i + 1) % 5];
        }
    }
    return 192;
}

i18n::Language detectSystemLanguage() {
    SDL_Locale* locales = SDL_GetPreferredLocales();
    if (!locales) {
        return i18n::Language::English;
    }
    i18n::Language detected = i18n::Language::English;
    if (locales[0].language && locales[0].language[0] == 'e' && locales[0].language[1] == 's') {
        detected = i18n::Language::Spanish;
    }
    SDL_free(locales);
    return detected;
}

struct AsyncTaskResult {
    bool ready = false;
    uint32_t seq = 0;
    ui::Tab targetTab = ui::Tab::Artists;
    bool pushLevel = false;
    bool appendAlbums = false;
    bool isConnect = false;
    bool isServerTest = false;

    bool ok = false;
    std::string error;
    std::string breadcrumb;
    std::vector<ui::ListEntry> items;
    int nextOffset = 0;

    config::ServerProfile profile;
    std::string serverLabel;
};

} // namespace

int main(int /*argc*/, char* /*argv*/[]) {
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "1");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        return 1;
    }
    if (TTF_Init() != 0) {
        SDL_Quit();
        return 1;
    }
    IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG);

    SDL_Window* window = SDL_CreateWindow(
        "NaviWU",
        SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
        ui::Renderer::kScreenWidth, ui::Renderer::kScreenHeight,
        SDL_WINDOW_SHOWN
    );
    if (!window) {
        IMG_Quit();
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    SDL_Renderer* sdlRenderer = SDL_CreateRenderer(
        window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if (!sdlRenderer) {
        SDL_DestroyWindow(window);
        IMG_Quit();
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    ui::Renderer renderer;
    if (!renderer.init(sdlRenderer)) {
        SDL_DestroyRenderer(sdlRenderer);
        SDL_DestroyWindow(window);
        IMG_Quit();
        TTF_Quit();
        SDL_Quit();
        return 1;
    }

    system_wiiu::PowerManager power;
    net::NetworkManager network;
    ui::SdlAudioOutput audioOutput;
    audio::StreamPlayer player(audioOutput);
    audio::PlaybackQueue queue;
    ui::CoverLoader coverLoader;
    net::LyricsLoader lyricsLoader;
    ui::Input input;
    input.openControllers();
    ui::OnScreenKeyboard keyboard;
    KeyboardTarget kbTarget = KeyboardTarget::None;

    config::ServerStoreData storeData;
    std::string storeLoadErr;
    config::ServerStore::loadOrImport(storeData, storeLoadErr);

    const i18n::Language systemLang = detectSystemLanguage();
    i18n::LanguagePref langPref = i18n::prefFromString(storeData.language);
    i18n::setLanguage(i18n::resolveLanguage(langPref, systemLang));

    std::unique_ptr<net::SubsonicClient> subsonic;
    bool connected = false;
    bool connecting = false;
    bool debugMode = false;
    std::string serverLabel;
    std::string connectionError;
    std::string lastSearchQuery;
    size_t upcomingSelected = 0;
    bool showLyricsPanel = false;
    bool currentSongStarred = false;
    size_t lyricsScrollOffset = 0;

    // Hilo independiente para marcar/desmarcar favoritas sin bloquear UI ni navegación.
    std::mutex starMutex;
    bool starResultReady = false;
    bool starResultOk = false;
    bool starResultValue = false;
    std::string starResultSongId;
    std::string starResultError;
    std::atomic<bool> starBusy{false};
    std::thread starThread;

    // Estado de Ajustes / Servidores
    ui::SettingsView settingsView = ui::SettingsView::Menu;
    int settingsMenuSelected = 0;
    int serverListSelected = 0;
    ui::ServerFormState serverForm;
    ui::DeleteConfirmState deleteConfirm;

    std::string toastMessage;
    Uint32 toastExpireMs = 0;
    auto showToast = [&](const std::string& msg, Uint32 durationMs = 2400) {
        toastMessage = msg;
        toastExpireMs = SDL_GetTicks() + durationMs;
    };

    std::string letterIndicator;
    Uint32 letterExpireMs = 0;
    auto showLetterIndicator = [&](char letter) {
        if (letter == '\0') return;
        letterIndicator.assign(1, letter);
        letterExpireMs = SDL_GetTicks() + 1100;
    };

    std::array<std::vector<ui::ViewLevel>, static_cast<size_t>(ui::Tab::Count)> tabStacks;

    auto resetBrowseCaches = [&]() {
        for (int i = 0; i < static_cast<int>(ui::Tab::Count); ++i) {
            tabStacks[static_cast<size_t>(i)].clear();
            ui::ViewLevel root;
            root.breadcrumb = ui::tabLabel(static_cast<ui::Tab>(i));
            tabStacks[static_cast<size_t>(i)].push_back(std::move(root));
        }
        auto& searchRoot = tabStacks[static_cast<size_t>(ui::Tab::Search)].back();
        searchRoot.loaded = true;
        searchRoot.items.push_back(
            makeActionEntry(ui::ActionId::OpenSearchKeyboard,
                            i18n::tr("Abrir teclado para buscar...", "Open keyboard to search..."),
                            i18n::tr("A o X", "A or X")));
        lastSearchQuery.clear();
    };
    resetBrowseCaches();

    ui::Tab activeTab = ui::Tab::Artists;

    auto currentStack = [&]() -> std::vector<ui::ViewLevel>& {
        return tabStacks[static_cast<size_t>(activeTab)];
    };
    auto currentLevel = [&]() -> ui::ViewLevel& {
        return currentStack().back();
    };

    std::mutex asyncMutex;
    AsyncTaskResult asyncResult;
    std::atomic<uint32_t> activeSeq{0};
    std::atomic<bool> asyncBusy{false};
    std::thread asyncThread;

    auto runAsync = [&](std::function<AsyncTaskResult(uint32_t)> job) {
        const uint32_t seq = activeSeq.fetch_add(1) + 1;
        if (asyncThread.joinable()) {
            asyncThread.join();
        }
        asyncBusy.store(true);
        asyncThread = std::thread([&, seq, job = std::move(job)]() {
            AsyncTaskResult res = job(seq);
            res.seq = seq;
            res.ready = true;
            {
                std::lock_guard<std::mutex> lock(asyncMutex);
                asyncResult = std::move(res);
            }
            asyncBusy.store(false);
        });
    };

    auto rebuildQueueView = [&]() {
        auto& qLvl = tabStacks[static_cast<size_t>(ui::Tab::Queue)].back();
        qLvl.loaded = true;
        qLvl.breadcrumb = queue.isShuffle()
            ? i18n::tr("Cola (Aleatorio)", "Queue (Shuffle)")
            : i18n::tr("Cola", "Queue");
        qLvl.items.clear();
        qLvl.items.reserve(queue.size());
        for (size_t i = 0; i < queue.size(); ++i) {
            const net::Song* s = queue.trackAtOrder(i);
            if (s) {
                qLvl.items.push_back(makeSongEntry(*s));
            }
        }
        clampSelectionAndScroll(qLvl);
    };

    auto playCurrentInQueue = [&]() {
        if (!subsonic) return;
        const net::Song* song = queue.current();
        if (!song) return;
        upcomingSelected = 0;
        lyricsScrollOffset = 0;
        currentSongStarred = song->starred;
        player.play(*song, subsonic->buildStreamUrl(song->id));

        if (!song->coverArt.empty()) {
            coverLoader.request(song->coverArt, subsonic->buildCoverArtUrl(song->coverArt, kCoverSizePx));
        } else {
            coverLoader.clear();
        }
        lyricsLoader.request(subsonic->profile(), *song);
        rebuildQueueView();
    };

    auto loadTabRoot = [&](ui::Tab tab) {
        if (!connected || !subsonic) return;
        const config::ServerProfile profCopy = subsonic->profile();

        if (tab == ui::Tab::Artists) {
            runAsync([profCopy](uint32_t) {
                AsyncTaskResult res;
                res.targetTab = ui::Tab::Artists;
                res.breadcrumb = i18n::tr("Artistas", "Artists");
                net::SubsonicClient cli(profCopy);
                const auto r = cli.getArtists();
                res.ok = r.ok;
                res.error = r.error;
                if (r.ok) {
                    res.items.reserve(r.artists.size());
                    for (const auto& a : r.artists) res.items.push_back(makeArtistEntry(a));
                }
                return res;
            });
        } else if (tab == ui::Tab::Albums) {
            runAsync([profCopy](uint32_t) {
                AsyncTaskResult res;
                res.targetTab = ui::Tab::Albums;
                res.breadcrumb = i18n::tr("Álbumes", "Albums");
                net::SubsonicClient cli(profCopy);
                const auto r = cli.getAlbumList("alphabeticalByName", kAlbumsPageSize, 0);
                res.ok = r.ok;
                res.error = r.error;
                if (r.ok) {
                    res.items.reserve(r.albums.size() + 1);
                    for (const auto& al : r.albums) res.items.push_back(makeAlbumEntry(al));
                    if (static_cast<int>(r.albums.size()) >= kAlbumsPageSize) {
                        res.nextOffset = kAlbumsPageSize;
                        res.items.push_back(makeActionEntry(ui::ActionId::LoadMoreAlbums,
                                                            i18n::tr("Cargar más álbumes...", "Load more albums..."), ""));
                    }
                }
                return res;
            });
        } else if (tab == ui::Tab::Songs) {
            runAsync([profCopy](uint32_t) {
                AsyncTaskResult res;
                res.targetTab = ui::Tab::Songs;
                res.breadcrumb = i18n::tr("Canciones", "Songs");
                net::SubsonicClient cli(profCopy);
                const auto r = cli.getRandomSongs(kRandomSongsBatch);
                res.ok = r.ok;
                res.error = r.error;
                if (r.ok) {
                    res.items.reserve(r.songs.size() + 1);
                    res.items.push_back(makeActionEntry(ui::ActionId::RefreshRandomSongs,
                                                        i18n::tr("Cargar otras canciones aleatorias...",
                                                                 "Load another random batch..."), ""));
                    for (const auto& s : r.songs) res.items.push_back(makeSongEntry(s));
                }
                return res;
            });
        } else if (tab == ui::Tab::Favorites) {
            runAsync([profCopy](uint32_t) {
                AsyncTaskResult res;
                res.targetTab = ui::Tab::Favorites;
                res.breadcrumb = i18n::tr("Favoritas", "Favorites");
                net::SubsonicClient cli(profCopy);
                const auto r = cli.getStarredSongs();
                res.ok = r.ok;
                res.error = r.error;
                if (r.ok) {
                    res.items.reserve(r.songs.size() + 1);
                    res.items.push_back(makeActionEntry(ui::ActionId::RefreshFavorites,
                                                        i18n::tr("Actualizar favoritas...", "Refresh favorites..."), ""));
                    for (const auto& s : r.songs) res.items.push_back(makeSongEntry(s));
                }
                return res;
            });
        } else if (tab == ui::Tab::Playlists) {
            runAsync([profCopy](uint32_t) {
                AsyncTaskResult res;
                res.targetTab = ui::Tab::Playlists;
                res.breadcrumb = "Playlists";
                net::SubsonicClient cli(profCopy);
                const auto r = cli.getPlaylists();
                res.ok = r.ok;
                res.error = r.error;
                if (r.ok) {
                    res.items.reserve(r.playlists.size() + 1);
                    res.items.push_back(makeActionEntry(ui::ActionId::RefreshPlaylists,
                                                        i18n::tr("Actualizar playlists...", "Refresh playlists..."), ""));
                    for (const auto& p : r.playlists) res.items.push_back(makePlaylistEntry(p));
                }
                return res;
            });
        } else if (tab == ui::Tab::Queue) {
            rebuildQueueView();
        }
    };

    auto startConnectActiveServer = [&]() {
        if (storeData.activeIndex < 0 ||
            storeData.activeIndex >= static_cast<int>(storeData.servers.size())) {
            connecting = false;
            connected = false;
            subsonic.reset();
            return;
        }
        const config::ServerProfile profCopy = storeData.servers[static_cast<size_t>(storeData.activeIndex)];
        connecting = true;
        connected = false;
        connectionError.clear();

        runAsync([&network, profCopy](uint32_t) {
            AsyncTaskResult res;
            res.isConnect = true;
            res.profile = profCopy;

            std::string netErr;
            if (!network.ensureConnected(netErr)) {
                res.ok = false;
                res.error = netErr;
                return res;
            }
            net::SubsonicClient cli(profCopy);
            const auto ping = cli.ping();
            if (!ping.ok) {
                res.ok = false;
                res.error = ping.error;
                return res;
            }
            res.ok = true;
            res.serverLabel = (ping.serverType.empty() ? std::string("Navidrome") : ping.serverType) +
                              (ping.serverVersion.empty() ? "" : (" " + ping.serverVersion));
            return res;
        });
    };

    // Cambia de servidor limpiando reproducción, cola, carátula y todas las cachés.
    auto activateServer = [&](int newIndex, bool navigateToLibrary) {
        player.stop();
        queue.clear();
        coverLoader.clear();
        lyricsLoader.clear();
        upcomingSelected = 0;
        lyricsScrollOffset = 0;
        currentSongStarred = false;
        activeSeq.fetch_add(1);
        resetBrowseCaches();
        rebuildQueueView();
        connected = false;
        connecting = false;
        serverLabel.clear();
        connectionError.clear();
        subsonic.reset();

        if (newIndex >= 0 && newIndex < static_cast<int>(storeData.servers.size())) {
            storeData.activeIndex = newIndex;
        } else {
            storeData.activeIndex = -1;
        }

        std::string saveErr;
        if (!config::ServerStore::save(storeData, saveErr)) {
            showToast(saveErr, 3000);
        }

        if (storeData.activeIndex >= 0) {
            if (navigateToLibrary) {
                activeTab = ui::Tab::Artists;
            }
            startConnectActiveServer();
        }
    };

    auto buildProfileFromForm = [&](config::ServerProfile& outProf, std::string& outErr) -> bool {
        outProf = config::ServerProfile{};
        outProf.name = serverForm.name;
        outProf.url = config::ServerStore::normalizeUrl(serverForm.url);
        outProf.user = serverForm.user;
        outProf.bitrate = serverForm.bitrate;

        if (serverForm.passwordChanged) {
            if (serverForm.plainPassword.empty()) {
                outErr = i18n::tr("Introduce la contraseña del usuario.",
                                  "Enter the user password.");
                return false;
            }
            config::ServerStore::setCredentials(outProf, serverForm.plainPassword);
        } else {
            outProf.salt = serverForm.existingSalt;
            outProf.token = serverForm.existingToken;
        }
        return config::ServerStore::validateProfile(outProf, outErr);
    };

    auto startTestFormConnection = [&]() {
        config::ServerProfile testProf;
        std::string valErr;
        if (!buildProfileFromForm(testProf, valErr)) {
            serverForm.testing = false;
            serverForm.testOk = false;
            serverForm.testStatus = valErr;
            return;
        }

        serverForm.testing = true;
        serverForm.testOk = false;
        serverForm.testStatus = i18n::trs("Probando conexión con ", "Testing connection to ") +
                                testProf.url + "...";

        runAsync([&network, testProf](uint32_t) {
            AsyncTaskResult res;
            res.isServerTest = true;
            std::string netErr;
            if (!network.ensureConnected(netErr)) {
                res.ok = false;
                res.error = netErr;
                return res;
            }
            net::SubsonicClient cli(testProf);
            const auto ping = cli.ping();
            if (!ping.ok) {
                res.ok = false;
                res.error = ping.error;
                return res;
            }
            res.ok = true;
            res.serverLabel = i18n::trs("Conexión correcta · ", "Connection OK · ") +
                (ping.serverType.empty() ? std::string("Subsonic") : ping.serverType) +
                (ping.serverVersion.empty() ? "" : (" " + ping.serverVersion)) +
                " (" + std::to_string(ping.latencyMs) + " ms)";
            return res;
        });
    };

    auto openServerFormForNew = [&]() {
        serverForm = ui::ServerFormState{};
        serverForm.editingIndex = -1;
        serverForm.url = "http://";
        serverForm.bitrate = 192;
        settingsView = ui::SettingsView::ServerForm;
    };

    auto openServerFormForEdit = [&](int index) {
        if (index < 0 || index >= static_cast<int>(storeData.servers.size())) return;
        const auto& s = storeData.servers[static_cast<size_t>(index)];
        serverForm = ui::ServerFormState{};
        serverForm.editingIndex = index;
        serverForm.name = s.name;
        serverForm.url = s.url;
        serverForm.user = s.user;
        serverForm.existingSalt = s.salt;
        serverForm.existingToken = s.token;
        serverForm.passwordChanged = false;
        serverForm.bitrate = s.bitrate;
        settingsView = ui::SettingsView::ServerForm;
    };

    auto startSearch = [&](const std::string& query) {
        if (!connected || !subsonic || query.empty()) return;
        lastSearchQuery = query;
        const config::ServerProfile profCopy = subsonic->profile();
        auto& stack = tabStacks[static_cast<size_t>(ui::Tab::Search)];
        if (stack.size() > 1) stack.resize(1);

        runAsync([profCopy, query](uint32_t) {
            AsyncTaskResult res;
            res.targetTab = ui::Tab::Search;
            res.breadcrumb = i18n::trs("Resultados para \"", "Results for \"") + query + "\"";
            net::SubsonicClient cli(profCopy);
            const auto sr = cli.search3(query, 20, 20, 40);
            res.ok = sr.ok;
            res.error = sr.error;
            if (sr.ok) {
                res.items.push_back(makeActionEntry(ui::ActionId::OpenSearchKeyboard,
                                                    i18n::tr("Nueva búsqueda...", "New search..."),
                                                    i18n::tr("A o X", "A or X")));
                for (const auto& a : sr.artists) res.items.push_back(makeArtistEntry(a));
                for (const auto& al : sr.albums) res.items.push_back(makeAlbumEntry(al));
                for (const auto& s : sr.songs) res.items.push_back(makeSongEntry(s));
            }
            return res;
        });
    };

    auto openArtist = [&](const net::Artist& artist) {
        if (!connected || !subsonic) return;
        const config::ServerProfile profCopy = subsonic->profile();
        const ui::Tab tab = activeTab;
        const std::string crumb = artist.name;
        runAsync([profCopy, artist, tab, crumb](uint32_t) {
            AsyncTaskResult res;
            res.targetTab = tab;
            res.pushLevel = true;
            res.breadcrumb = crumb;
            net::SubsonicClient cli(profCopy);
            const auto r = cli.getArtistAlbums(artist.id);
            res.ok = r.ok;
            res.error = r.error;
            if (r.ok) {
                res.items.reserve(r.albums.size());
                for (const auto& al : r.albums) res.items.push_back(makeAlbumEntry(al));
            }
            return res;
        });
    };

    auto openAlbum = [&](const net::Album& album) {
        if (!connected || !subsonic) return;
        const config::ServerProfile profCopy = subsonic->profile();
        const ui::Tab tab = activeTab;
        const std::string crumb = album.artist + "  ›  " + album.name;
        runAsync([profCopy, album, tab, crumb](uint32_t) {
            AsyncTaskResult res;
            res.targetTab = tab;
            res.pushLevel = true;
            res.breadcrumb = crumb;
            net::SubsonicClient cli(profCopy);
            const auto r = cli.getAlbumSongs(album.id);
            res.ok = r.ok;
            res.error = r.error;
            if (r.ok) {
                res.items.reserve(r.songs.size());
                for (const auto& s : r.songs) res.items.push_back(makeSongEntry(s));
            }
            return res;
        });
    };

    auto openPlaylist = [&](const net::Playlist& pl) {
        if (!connected || !subsonic) return;
        const config::ServerProfile profCopy = subsonic->profile();
        const ui::Tab tab = activeTab;
        const std::string crumb = pl.name;
        runAsync([profCopy, pl, tab, crumb](uint32_t) {
            AsyncTaskResult res;
            res.targetTab = tab;
            res.pushLevel = true;
            res.breadcrumb = crumb;
            net::SubsonicClient cli(profCopy);
            const auto r = cli.getPlaylistSongs(pl.id);
            res.ok = r.ok;
            res.error = r.error;
            if (r.ok) {
                res.items.reserve(r.songs.size());
                for (const auto& s : r.songs) res.items.push_back(makeSongEntry(s));
            }
            return res;
        });
    };

    auto loadMoreAlbums = [&](int offset) {
        if (!connected || !subsonic) return;
        const config::ServerProfile profCopy = subsonic->profile();
        runAsync([profCopy, offset](uint32_t) {
            AsyncTaskResult res;
            res.targetTab = ui::Tab::Albums;
            res.appendAlbums = true;
            net::SubsonicClient cli(profCopy);
            const auto r = cli.getAlbumList("alphabeticalByName", kAlbumsPageSize, offset);
            res.ok = r.ok;
            res.error = r.error;
            if (r.ok) {
                for (const auto& al : r.albums) res.items.push_back(makeAlbumEntry(al));
                if (static_cast<int>(r.albums.size()) >= kAlbumsPageSize) {
                    res.nextOffset = offset + kAlbumsPageSize;
                    res.items.push_back(makeActionEntry(ui::ActionId::LoadMoreAlbums,
                                                        i18n::tr("Cargar más álbumes...", "Load more albums..."), ""));
                }
            }
            return res;
        });
    };

    auto buildUpcomingList = [&]() {
        std::vector<ui::UpcomingTrack> list;
        if (queue.empty()) return list;
        const size_t start = queue.currentIndex() + 1;
        const size_t limit = std::min(queue.size(), start + 5);
        for (size_t i = start; i < limit; ++i) {
            const net::Song* s = queue.trackAtOrder(i);
            if (s) {
                list.push_back(ui::UpcomingTrack{i, *s});
            }
        }
        return list;
    };

    // Arranque: si no hay ningún servidor configurado, abrir directamente "Servidores".
    if (storeData.servers.empty() || storeData.activeIndex < 0) {
        activeTab = ui::Tab::Settings;
        settingsView = ui::SettingsView::ServersList;
        serverListSelected = 0;
        if (!storeLoadErr.empty()) {
            showToast(storeLoadErr, 3500);
        } else {
            showToast(i18n::tr("Añade un servidor Navidrome para empezar",
                               "Add a Navidrome server to get started"), 3500);
        }
    } else {
        if (storeData.importedFromIni) {
            showToast(i18n::tr("config.ini importado a servers.json",
                               "Imported config.ini into servers.json"), 3000);
        }
        startConnectActiveServer();
    }

    bool running = true;
    while (running) {
        const ui::InputEvents events = input.poll();

        if (events.quit) {
            running = false;
            break;
        }
        if (events.enteredBackground) {
            player.onEnterBackground();
            power.onEnterBackground();
        }
        if (events.enteredForeground) {
            power.onEnterForeground();
            player.onEnterForeground();
        }

        coverLoader.poll(sdlRenderer);

        // Consumir resultado asíncrono
        {
            AsyncTaskResult completed;
            bool hasCompleted = false;
            {
                std::lock_guard<std::mutex> lock(asyncMutex);
                if (asyncResult.ready) {
                    completed = std::move(asyncResult);
                    asyncResult = AsyncTaskResult{};
                    hasCompleted = true;
                }
            }
            if (hasCompleted && completed.seq == activeSeq.load()) {
                if (completed.isServerTest) {
                    serverForm.testing = false;
                    serverForm.testOk = completed.ok;
                    serverForm.testStatus = completed.ok ? completed.serverLabel : completed.error;
                } else if (completed.isConnect) {
                    connecting = false;
                    if (completed.ok) {
                        connected = true;
                        connectionError.clear();
                        serverLabel = completed.serverLabel;
                        subsonic = std::make_unique<net::SubsonicClient>(completed.profile);
                        if (activeTab != ui::Tab::Settings &&
                            activeTab != ui::Tab::NowPlaying &&
                            activeTab != ui::Tab::Queue &&
                            !currentLevel().loaded) {
                            loadTabRoot(activeTab);
                        }
                    } else {
                        connected = false;
                        connectionError = completed.error;
                    }
                } else {
                    auto& stack = tabStacks[static_cast<size_t>(completed.targetTab)];
                    if (completed.appendAlbums && !stack.empty()) {
                        auto& lvl = stack.back();
                        if (completed.ok) {
                            if (!lvl.items.empty() && lvl.items.back().action == ui::ActionId::LoadMoreAlbums) {
                                lvl.items.pop_back();
                            }
                            for (auto& it : completed.items) {
                                lvl.items.push_back(std::move(it));
                            }
                            lvl.nextOffset = completed.nextOffset;
                            clampSelectionAndScroll(lvl);
                        } else {
                            showToast(i18n::tr("Error cargando más álbumes", "Error loading more albums"));
                        }
                    } else if (completed.pushLevel) {
                        if (completed.ok) {
                            ui::ViewLevel next;
                            next.breadcrumb = completed.breadcrumb;
                            next.items = std::move(completed.items);
                            next.loaded = true;
                            stack.push_back(std::move(next));
                        } else {
                            showToast(completed.error, 3200);
                        }
                    } else if (!stack.empty()) {
                        auto& lvl = stack.back();
                        lvl.loaded = true;
                        if (!completed.breadcrumb.empty()) {
                            lvl.breadcrumb = completed.breadcrumb;
                        }
                        if (completed.ok) {
                            lvl.error.clear();
                            lvl.items = std::move(completed.items);
                            lvl.selected = 0;
                            lvl.scrollOffset = 0;
                            lvl.nextOffset = completed.nextOffset;
                        } else {
                            lvl.error = completed.error;
                        }
                    }
                }
            }
        }

        const Uint32 nowMs = SDL_GetTicks();
        if (!toastMessage.empty() && static_cast<int32_t>(nowMs - toastExpireMs) >= 0) {
            toastMessage.clear();
        }
        if (!letterIndicator.empty() && static_cast<int32_t>(nowMs - letterExpireMs) >= 0) {
            letterIndicator.clear();
        }

        const audio::PlayerSnapshot playerSnap = player.snapshot();
        const net::LyricsSnapshot lyricsSnap = lyricsLoader.snapshot();

        // Consumir resultado de marcar/desmarcar favorita.
        {
            std::lock_guard<std::mutex> lock(starMutex);
            if (starResultReady) {
                starResultReady = false;
                if (starResultOk) {
                    if (playerSnap.song.id == starResultSongId) {
                        currentSongStarred = starResultValue;
                    }
                    // Forzar refresco de la pestaña Favoritas la próxima vez que se abra.
                    tabStacks[static_cast<size_t>(ui::Tab::Favorites)].back().loaded = false;
                    showToast(starResultValue
                              ? i18n::tr("Añadida a favoritas ★", "Added to favorites ★")
                              : i18n::tr("Quitada de favoritas", "Removed from favorites"));
                } else {
                    if (playerSnap.song.id == starResultSongId) {
                        currentSongStarred = !starResultValue;
                    }
                    showToast(starResultError.empty()
                              ? i18n::tr("Error actualizando favorita", "Failed to update favorite")
                              : starResultError, 3000);
                }
            }
        }

        if (playerSnap.state == audio::PlayerState::Finished && queue.hasNext()) {
            queue.next();
            playCurrentInQueue();
        }

        power.setKeepAwake(player.isActivePlayback());

        auto upcoming = buildUpcomingList();
        if (!upcoming.empty() && upcomingSelected >= upcoming.size()) {
            upcomingSelected = upcoming.size() - 1;
        }

        const bool supportsLetterJump =
            (activeTab != ui::Tab::Settings && activeTab != ui::Tab::NowPlaying) &&
            (currentStack().size() == 1) &&
            (activeTab == ui::Tab::Artists || activeTab == ui::Tab::Albums || activeTab == ui::Tab::Playlists) &&
            (currentLevel().items.size() > ui::Renderer::kVisibleListRows);

        // Procesar arrastre táctil y toques sobre la pantalla del GamePad (si LCD está encendido).
        std::vector<ui::Button> frameButtons = events.pressed;
        if (!power.isGamePadScreenOff()) {
            // Arrastre vertical para desplazar listas o letras planas.
            if (events.touchScrollRows != 0 && !keyboard.isOpen() && !deleteConfirm.open) {
                if (activeTab == ui::Tab::NowPlaying && showLyricsPanel) {
                    if (lyricsSnap.status == net::LyricsStatus::Found &&
                        !lyricsSnap.data.synced &&
                        !lyricsSnap.data.lines.empty()) {
                        const int maxOff = (lyricsSnap.data.lines.size() > 5)
                            ? static_cast<int>(lyricsSnap.data.lines.size() - 5) : 0;
                        int nextOff = static_cast<int>(lyricsScrollOffset) + events.touchScrollRows;
                        if (nextOff < 0) nextOff = 0;
                        if (nextOff > maxOff) nextOff = maxOff;
                        lyricsScrollOffset = static_cast<size_t>(nextOff);
                    }
                } else if (activeTab != ui::Tab::Settings && activeTab != ui::Tab::NowPlaying) {
                    auto& lvl = currentLevel();
                    if (!lvl.items.empty()) {
                        const int maxScroll = (lvl.items.size() > ui::Renderer::kVisibleListRows)
                            ? static_cast<int>(lvl.items.size() - ui::Renderer::kVisibleListRows) : 0;
                        int nextScroll = static_cast<int>(lvl.scrollOffset) + events.touchScrollRows;
                        if (nextScroll < 0) nextScroll = 0;
                        if (nextScroll > maxScroll) nextScroll = maxScroll;
                        lvl.scrollOffset = static_cast<size_t>(nextScroll);
                        if (lvl.selected < lvl.scrollOffset) {
                            lvl.selected = lvl.scrollOffset;
                        } else if (lvl.selected >= lvl.scrollOffset + ui::Renderer::kVisibleListRows) {
                            lvl.selected = lvl.scrollOffset + ui::Renderer::kVisibleListRows - 1;
                        }
                    }
                }
            }

            // Toques limpios sobre hitboxes del último frame renderizado.
            for (const ui::TouchTap& tap : events.taps) {
                const ui::HitResult hit = renderer.hitTest(tap.x, tap.y);
                switch (hit.kind) {
                    case ui::HitKind::KeyboardKey: {
                        const ui::KeyboardAction act = keyboard.tapKey(hit.arg1, hit.arg2);
                        if (act == ui::KeyboardAction::Submitted) {
                            switch (kbTarget) {
                                case KeyboardTarget::Search:
                                    if (!keyboard.text().empty()) startSearch(keyboard.text());
                                    break;
                                case KeyboardTarget::ServerName:
                                    serverForm.name = keyboard.text();
                                    break;
                                case KeyboardTarget::ServerUrl:
                                    serverForm.url = keyboard.text();
                                    serverForm.testStatus.clear();
                                    break;
                                case KeyboardTarget::ServerUser:
                                    serverForm.user = keyboard.text();
                                    serverForm.testStatus.clear();
                                    break;
                                case KeyboardTarget::ServerPassword:
                                    serverForm.plainPassword = keyboard.text();
                                    serverForm.passwordChanged = true;
                                    serverForm.testStatus.clear();
                                    break;
                                default:
                                    break;
                            }
                            kbTarget = KeyboardTarget::None;
                        } else if (act == ui::KeyboardAction::Cancelled) {
                            kbTarget = KeyboardTarget::None;
                        }
                        break;
                    }
                    case ui::HitKind::KeyboardOutside:
                        if (keyboard.isOpen()) {
                            keyboard.close();
                            kbTarget = KeyboardTarget::None;
                        } else if (deleteConfirm.open) {
                            deleteConfirm.open = false;
                        }
                        break;
                    case ui::HitKind::ConfirmDeleteYes:
                        frameButtons.push_back(ui::Button::A);
                        break;
                    case ui::HitKind::ConfirmDeleteNo:
                        frameButtons.push_back(ui::Button::B);
                        break;
                    case ui::HitKind::SelectTab:
                        if (!(activeTab == ui::Tab::Settings && settingsView == ui::SettingsView::ServerForm)) {
                            activeTab = hit.tab;
                            letterIndicator.clear();
                            if (activeTab == ui::Tab::Queue) {
                                rebuildQueueView();
                            } else if (activeTab == ui::Tab::Settings) {
                                if (storeData.servers.empty()) {
                                    settingsView = ui::SettingsView::ServersList;
                                }
                            } else if (activeTab != ui::Tab::NowPlaying &&
                                       connected && !currentLevel().loaded && !asyncBusy.load()) {
                                loadTabRoot(activeTab);
                            }
                        }
                        break;
                    case ui::HitKind::OpenNowPlaying:
                        if (!(activeTab == ui::Tab::Settings && settingsView == ui::SettingsView::ServerForm)) {
                            activeTab = ui::Tab::NowPlaying;
                            letterIndicator.clear();
                        }
                        break;
                    case ui::HitKind::GoBack:
                        frameButtons.push_back(ui::Button::B);
                        break;
                    case ui::HitKind::ListRow: {
                        auto& lvl = currentLevel();
                        if (hit.arg1 >= 0 && static_cast<size_t>(hit.arg1) < lvl.items.size()) {
                            lvl.selected = static_cast<size_t>(hit.arg1);
                            clampSelectionAndScroll(lvl);
                            frameButtons.push_back(ui::Button::A);
                        }
                        break;
                    }
                    case ui::HitKind::UpcomingRow:
                        if (hit.arg1 >= 0 && static_cast<size_t>(hit.arg1) < upcoming.size()) {
                            upcomingSelected = static_cast<size_t>(hit.arg1);
                            frameButtons.push_back(ui::Button::A);
                        }
                        break;
                    case ui::HitKind::SettingsMenuRow:
                        settingsMenuSelected = hit.arg1;
                        frameButtons.push_back(ui::Button::A);
                        break;
                    case ui::HitKind::ServerListRow:
                        if (hit.arg1 == static_cast<int>(storeData.servers.size()) ||
                            hit.arg1 == serverListSelected) {
                            serverListSelected = hit.arg1;
                            frameButtons.push_back(ui::Button::A);
                        } else {
                            serverListSelected = hit.arg1;
                        }
                        break;
                    case ui::HitKind::ServerFormRow:
                        serverForm.selectedRow = hit.arg1;
                        frameButtons.push_back(ui::Button::A);
                        break;
                    case ui::HitKind::HelpButton:
                        if (hit.button != ui::Button::None) {
                            frameButtons.push_back(hit.button);
                        }
                        break;
                    default:
                        break;
                }
            }
        }

        for (ui::Button btn : frameButtons) {
            // 1) Teclado virtual abierto
            if (keyboard.isOpen()) {
                const ui::KeyboardAction act = keyboard.handleButton(btn);
                if (act == ui::KeyboardAction::Submitted) {
                    switch (kbTarget) {
                        case KeyboardTarget::Search:
                            if (!keyboard.text().empty()) startSearch(keyboard.text());
                            break;
                        case KeyboardTarget::ServerName:
                            serverForm.name = keyboard.text();
                            break;
                        case KeyboardTarget::ServerUrl:
                            serverForm.url = keyboard.text();
                            serverForm.testStatus.clear();
                            break;
                        case KeyboardTarget::ServerUser:
                            serverForm.user = keyboard.text();
                            serverForm.testStatus.clear();
                            break;
                        case KeyboardTarget::ServerPassword:
                            serverForm.plainPassword = keyboard.text();
                            serverForm.passwordChanged = true;
                            serverForm.testStatus.clear();
                            break;
                        default:
                            break;
                    }
                    kbTarget = KeyboardTarget::None;
                } else if (act == ui::KeyboardAction::Cancelled) {
                    kbTarget = KeyboardTarget::None;
                }
                continue;
            }

            // 2) Modal de confirmación de borrado de servidor
            if (deleteConfirm.open) {
                if (btn == ui::Button::B) {
                    deleteConfirm.open = false;
                } else if (btn == ui::Button::A) {
                    const int idx = deleteConfirm.serverIndex;
                    deleteConfirm.open = false;
                    if (idx >= 0 && idx < static_cast<int>(storeData.servers.size())) {
                        const bool deletedWasActive = (idx == storeData.activeIndex);
                        storeData.servers.erase(storeData.servers.begin() + idx);

                        if (storeData.servers.empty()) {
                            storeData.activeIndex = -1;
                        } else if (deletedWasActive) {
                            storeData.activeIndex = 0;
                        } else if (idx < storeData.activeIndex) {
                            --storeData.activeIndex;
                        }

                        if (serverListSelected > static_cast<int>(storeData.servers.size())) {
                            serverListSelected = static_cast<int>(storeData.servers.size());
                        }

                        if (deletedWasActive) {
                            activateServer(storeData.activeIndex, false);
                        } else {
                            std::string saveErr;
                            config::ServerStore::save(storeData, saveErr);
                        }
                        showToast(i18n::tr("Servidor borrado", "Server deleted"));
                    }
                }
                continue;
            }

            // 3) Controles globales
            if (btn == ui::Button::RightStick) {
                debugMode = !debugMode;
                showToast(debugMode ? i18n::tr("Depuración visible", "Debug visible")
                                    : i18n::tr("Depuración oculta", "Debug hidden"), 1500);
                continue;
            }
            if (btn == ui::Button::Plus) {
                power.toggleGamePadScreen();
                showToast(power.isGamePadScreenOff() ? i18n::tr("LCD apagado", "LCD off")
                                                     : i18n::tr("LCD encendido", "LCD on"), 1500);
                continue;
            }
            if (btn == ui::Button::Y) {
                if (playerSnap.state == audio::PlayerState::Error && !queue.empty()) {
                    playCurrentInQueue();
                    showToast(i18n::tr("Reintentando reproducción...", "Retrying playback..."));
                } else {
                    player.togglePause();
                }
                continue;
            }
            if (btn == ui::Button::L) {
                if (queue.hasPrev()) {
                    queue.prev();
                    playCurrentInQueue();
                } else if (!queue.empty()) {
                    playCurrentInQueue();
                }
                continue;
            }
            if (btn == ui::Button::R) {
                if (queue.hasNext()) {
                    queue.next();
                    playCurrentInQueue();
                }
                continue;
            }

            // En Ajustes -> Servidores, el botón '-' borra el servidor seleccionado; fuera de ahí alterna Aleatorio.
            const bool minusDeletesServer =
                (activeTab == ui::Tab::Settings && settingsView == ui::SettingsView::ServersList);
            if (btn == ui::Button::Minus && !minusDeletesServer) {
                queue.setShuffle(!queue.isShuffle());
                upcomingSelected = 0;
                rebuildQueueView();
                showToast(queue.isShuffle() ? i18n::tr("Aleatorio activado", "Shuffle on")
                                            : i18n::tr("Orden normal", "Shuffle off"), 1800);
                continue;
            }

            // Cambio de pestañas con ZL / ZR (salvo mientras editas un formulario de servidor)
            if ((btn == ui::Button::ZL || btn == ui::Button::ZR) &&
                !(activeTab == ui::Tab::Settings && settingsView == ui::SettingsView::ServerForm)) {
                const int count = static_cast<int>(ui::Tab::Count);
                int idx = static_cast<int>(activeTab);
                idx = (btn == ui::Button::ZL) ? ((idx - 1 + count) % count) : ((idx + 1) % count);
                activeTab = static_cast<ui::Tab>(idx);
                letterIndicator.clear();

                if (activeTab == ui::Tab::Queue) {
                    rebuildQueueView();
                } else if (activeTab == ui::Tab::Settings) {
                    if (storeData.servers.empty()) {
                        settingsView = ui::SettingsView::ServersList;
                    }
                } else if (activeTab != ui::Tab::NowPlaying &&
                           connected && !currentLevel().loaded && !asyncBusy.load()) {
                    loadTabRoot(activeTab);
                }
                continue;
            }

            // 4) Pestaña Ajustes / Servidores
            if (activeTab == ui::Tab::Settings) {
                if (settingsView == ui::SettingsView::Menu) {
                    if (btn == ui::Button::Up) {
                        settingsMenuSelected = (settingsMenuSelected + 3) % 4;
                    } else if (btn == ui::Button::Down) {
                        settingsMenuSelected = (settingsMenuSelected + 1) % 4;
                    } else if (btn == ui::Button::A || btn == ui::Button::Right || btn == ui::Button::Left) {
                        if (settingsMenuSelected == 0 && btn == ui::Button::A) {
                            settingsView = ui::SettingsView::ServersList;
                            serverListSelected = (storeData.activeIndex >= 0) ? storeData.activeIndex : 0;
                        } else if (settingsMenuSelected == 1 && storeData.activeIndex >= 0 &&
                                   storeData.activeIndex < static_cast<int>(storeData.servers.size())) {
                            auto& srv = storeData.servers[static_cast<size_t>(storeData.activeIndex)];
                            srv.bitrate = nextBitrateValue(srv.bitrate);
                            if (subsonic) {
                                subsonic = std::make_unique<net::SubsonicClient>(srv);
                            }
                            std::string saveErr;
                            config::ServerStore::save(storeData, saveErr);
                            showToast(srv.bitrate > 0
                                      ? (i18n::trs("Audio: ", "Audio: ") + std::to_string(srv.bitrate) + " kbps")
                                      : i18n::tr("Audio: calidad original", "Audio: original quality"));
                        } else if (settingsMenuSelected == 2) {
                            langPref = i18n::nextPref(langPref);
                            storeData.language = i18n::prefToString(langPref);
                            const i18n::Language resolved = i18n::resolveLanguage(langPref, systemLang);
                            i18n::setLanguage(resolved);
                            std::string saveErr;
                            config::ServerStore::save(storeData, saveErr);
                            // Actualizar textos locales de pestañas cargadas
                            for (int t = 0; t < static_cast<int>(ui::Tab::Count); ++t) {
                                auto& st = tabStacks[static_cast<size_t>(t)];
                                if (st.size() == 1 && static_cast<ui::Tab>(t) != ui::Tab::Search) {
                                    st.back().loaded = false;
                                }
                            }
                            auto& searchRoot = tabStacks[static_cast<size_t>(ui::Tab::Search)].front();
                            if (!searchRoot.items.empty() &&
                                searchRoot.items[0].action == ui::ActionId::OpenSearchKeyboard) {
                                searchRoot.items[0].primary =
                                    i18n::tr("Abrir teclado para buscar...", "Open keyboard to search...");
                                searchRoot.items[0].secondary = i18n::tr("A o X", "A or X");
                            }
                            rebuildQueueView();
                            showToast(i18n::prefDisplayName(langPref, resolved), 1800);
                        } else if (settingsMenuSelected == 3 && btn == ui::Button::A) {
                            debugMode = !debugMode;
                        }
                    }
                } else if (settingsView == ui::SettingsView::ServersList) {
                    const int totalRows = static_cast<int>(storeData.servers.size()) + 1;
                    if (btn == ui::Button::Up) {
                        serverListSelected = (serverListSelected - 1 + totalRows) % totalRows;
                    } else if (btn == ui::Button::Down) {
                        serverListSelected = (serverListSelected + 1) % totalRows;
                    } else if (btn == ui::Button::B) {
                        settingsView = ui::SettingsView::Menu;
                    } else if (btn == ui::Button::A) {
                        if (serverListSelected == static_cast<int>(storeData.servers.size())) {
                            openServerFormForNew();
                        } else if (serverListSelected >= 0 &&
                                   serverListSelected < static_cast<int>(storeData.servers.size())) {
                            if (serverListSelected != storeData.activeIndex || !connected) {
                                showToast(i18n::trs("Cambiando a ", "Switching to ") +
                                          storeData.servers[static_cast<size_t>(serverListSelected)].name);
                                activateServer(serverListSelected, true);
                            } else {
                                activeTab = ui::Tab::Artists;
                            }
                        }
                    } else if (btn == ui::Button::X) {
                        if (serverListSelected >= 0 &&
                            serverListSelected < static_cast<int>(storeData.servers.size())) {
                            openServerFormForEdit(serverListSelected);
                        }
                    } else if (btn == ui::Button::Minus) {
                        if (serverListSelected >= 0 &&
                            serverListSelected < static_cast<int>(storeData.servers.size())) {
                            const auto& s = storeData.servers[static_cast<size_t>(serverListSelected)];
                            deleteConfirm.open = true;
                            deleteConfirm.serverIndex = serverListSelected;
                            deleteConfirm.serverName = s.name;
                            deleteConfirm.serverUrl = s.url;
                        }
                    }
                } else if (settingsView == ui::SettingsView::ServerForm) {
                    const int totalFields = static_cast<int>(ui::ServerFormField::Count);
                    if (btn == ui::Button::Up) {
                        serverForm.selectedRow = (serverForm.selectedRow - 1 + totalFields) % totalFields;
                    } else if (btn == ui::Button::Down) {
                        serverForm.selectedRow = (serverForm.selectedRow + 1) % totalFields;
                    } else if (btn == ui::Button::B) {
                        if (!serverForm.testing) {
                            settingsView = ui::SettingsView::ServersList;
                        }
                    } else if (btn == ui::Button::A && !serverForm.testing) {
                        const auto field = static_cast<ui::ServerFormField>(serverForm.selectedRow);
                        if (field == ui::ServerFormField::Name) {
                            ui::KeyboardOptions opts;
                            opts.title = i18n::tr("Nombre del servidor", "Server name");
                            opts.confirmLabel = i18n::tr("Aceptar", "OK");
                            opts.initialText = serverForm.name;
                            opts.maxLength = 40;
                            kbTarget = KeyboardTarget::ServerName;
                            keyboard.open(opts);
                        } else if (field == ui::ServerFormField::Url) {
                            ui::KeyboardOptions opts;
                            opts.title = i18n::tr("URL del servidor", "Server URL");
                            opts.confirmLabel = i18n::tr("Aceptar", "OK");
                            opts.initialText = serverForm.url;
                            opts.showUrlShortcuts = true;
                            opts.maxLength = 128;
                            kbTarget = KeyboardTarget::ServerUrl;
                            keyboard.open(opts);
                        } else if (field == ui::ServerFormField::User) {
                            ui::KeyboardOptions opts;
                            opts.title = i18n::tr("Usuario", "Username");
                            opts.confirmLabel = i18n::tr("Aceptar", "OK");
                            opts.initialText = serverForm.user;
                            opts.maxLength = 64;
                            kbTarget = KeyboardTarget::ServerUser;
                            keyboard.open(opts);
                        } else if (field == ui::ServerFormField::Password) {
                            ui::KeyboardOptions opts;
                            opts.title = i18n::tr("Contraseña (oculta)", "Password (hidden)");
                            opts.confirmLabel = i18n::tr("Aceptar", "OK");
                            opts.initialText = serverForm.passwordChanged ? serverForm.plainPassword : "";
                            opts.masked = true;
                            opts.maxLength = 64;
                            kbTarget = KeyboardTarget::ServerPassword;
                            keyboard.open(opts);
                        } else if (field == ui::ServerFormField::TestConnection) {
                            startTestFormConnection();
                        } else if (field == ui::ServerFormField::Save) {
                            config::ServerProfile savedProf;
                            std::string valErr;
                            if (!buildProfileFromForm(savedProf, valErr)) {
                                serverForm.testOk = false;
                                serverForm.testStatus = valErr;
                            } else {
                                int savedIdx = -1;
                                const bool wasEmpty = storeData.servers.empty();
                                if (serverForm.editingIndex < 0) {
                                    storeData.servers.push_back(savedProf);
                                    savedIdx = static_cast<int>(storeData.servers.size()) - 1;
                                } else if (serverForm.editingIndex < static_cast<int>(storeData.servers.size())) {
                                    storeData.servers[static_cast<size_t>(serverForm.editingIndex)] = savedProf;
                                    savedIdx = serverForm.editingIndex;
                                }

                                // Borrar contraseña en claro de RAM en cuanto se haya generado salt+token.
                                serverForm.plainPassword.clear();

                                const bool shouldActivate = wasEmpty || (savedIdx == storeData.activeIndex);
                                serverListSelected = savedIdx;
                                settingsView = ui::SettingsView::ServersList;

                                if (shouldActivate) {
                                    showToast(i18n::tr("Servidor guardado y activado", "Server saved and activated"));
                                    activateServer(savedIdx, wasEmpty);
                                } else {
                                    std::string saveErr;
                                    if (config::ServerStore::save(storeData, saveErr)) {
                                        showToast(i18n::tr("Servidor guardado en la SD", "Server saved to SD card"));
                                    } else {
                                        showToast(saveErr, 3500);
                                    }
                                }
                            }
                        }
                    }
                }
                continue;
            }

            // 5) Pestaña "Sonando ahora"
            if (activeTab == ui::Tab::NowPlaying) {
                if (btn == ui::Button::B) {
                    showLyricsPanel = !showLyricsPanel;
                    lyricsScrollOffset = 0;
                } else if (btn == ui::Button::X && !playerSnap.song.id.empty() && subsonic && !starBusy.load()) {
                    const bool targetVal = !currentSongStarred;
                    const std::string songId = playerSnap.song.id;
                    const config::ServerProfile profCopy = subsonic->profile();
                    currentSongStarred = targetVal; // Feedback inmediato
                    if (starThread.joinable()) starThread.join();
                    starBusy.store(true);
                    starThread = std::thread([&, profCopy, songId, targetVal]() {
                        net::SubsonicClient cli(profCopy);
                        const auto res = cli.setStarred(songId, targetVal);
                        {
                            std::lock_guard<std::mutex> lock(starMutex);
                            starResultReady = true;
                            starResultOk = res.ok;
                            starResultValue = targetVal;
                            starResultSongId = songId;
                            starResultError = res.error;
                        }
                        starBusy.store(false);
                    });
                } else if (showLyricsPanel) {
                    if (lyricsSnap.status == net::LyricsStatus::Found &&
                        !lyricsSnap.data.synced &&
                        !lyricsSnap.data.lines.empty()) {
                        const size_t maxOffset = (lyricsSnap.data.lines.size() > 5)
                            ? (lyricsSnap.data.lines.size() - 5) : 0;
                        if (btn == ui::Button::Up && lyricsScrollOffset > 0) {
                            --lyricsScrollOffset;
                        } else if (btn == ui::Button::Down && lyricsScrollOffset < maxOffset) {
                            ++lyricsScrollOffset;
                        }
                    }
                } else if (!upcoming.empty()) {
                    if (btn == ui::Button::Up) {
                        upcomingSelected = (upcomingSelected == 0) ? (upcoming.size() - 1) : (upcomingSelected - 1);
                    } else if (btn == ui::Button::Down) {
                        upcomingSelected = (upcomingSelected + 1) % upcoming.size();
                    } else if (btn == ui::Button::A) {
                        queue.select(upcoming[upcomingSelected].queueOrderIndex);
                        playCurrentInQueue();
                    }
                }
                continue;
            }

            // 6) Si no hay servidor configurado, [A] lleva a Servidores
            if (storeData.activeIndex < 0) {
                if (btn == ui::Button::A) {
                    activeTab = ui::Tab::Settings;
                    settingsView = ui::SettingsView::ServersList;
                }
                continue;
            }

            if (!connected) {
                if (btn == ui::Button::A && !connecting) {
                    startConnectActiveServer();
                }
                continue;
            }

            auto& lvl = currentLevel();

            if (btn == ui::Button::Up && !lvl.items.empty()) {
                lvl.selected = (lvl.selected == 0) ? (lvl.items.size() - 1) : (lvl.selected - 1);
                clampSelectionAndScroll(lvl);
            } else if (btn == ui::Button::Down && !lvl.items.empty()) {
                lvl.selected = (lvl.selected + 1) % lvl.items.size();
                clampSelectionAndScroll(lvl);
            } else if ((btn == ui::Button::Left || btn == ui::Button::Right) && supportsLetterJump) {
                const char letter = jumpByInitialLetter(lvl, btn == ui::Button::Right ? 1 : -1);
                showLetterIndicator(letter);
            } else if (btn == ui::Button::PageUp && !lvl.items.empty()) {
                lvl.selected = (lvl.selected > ui::Renderer::kVisibleListRows)
                    ? (lvl.selected - ui::Renderer::kVisibleListRows) : 0;
                clampSelectionAndScroll(lvl);
            } else if (btn == ui::Button::PageDown && !lvl.items.empty()) {
                lvl.selected = std::min(lvl.items.size() - 1, lvl.selected + ui::Renderer::kVisibleListRows);
                clampSelectionAndScroll(lvl);
            } else if (btn == ui::Button::B) {
                if (currentStack().size() > 1) {
                    currentStack().pop_back();
                }
            } else if (btn == ui::Button::X) {
                if (!lvl.items.empty() && lvl.items[lvl.selected].kind == ui::EntryKind::Song &&
                    activeTab != ui::Tab::Queue) {
                    const bool wasEmpty = queue.empty();
                    const net::Song& song = lvl.items[lvl.selected].song;
                    queue.appendTrack(song);
                    rebuildQueueView();
                    showToast(i18n::trs("Añadida a la cola: ", "Added to queue: ") + song.title);
                    if (wasEmpty) {
                        playCurrentInQueue();
                    }
                } else if (activeTab == ui::Tab::Search) {
                    kbTarget = KeyboardTarget::Search;
                    keyboard.open(lastSearchQuery);
                }
            } else if (btn == ui::Button::A) {
                if (!lvl.error.empty() && !asyncBusy.load()) {
                    loadTabRoot(activeTab);
                    continue;
                }
                if (lvl.items.empty()) {
                    if (activeTab == ui::Tab::Search) {
                        kbTarget = KeyboardTarget::Search;
                        keyboard.open(lastSearchQuery);
                    }
                    continue;
                }

                const ui::ListEntry& entry = lvl.items[lvl.selected];
                switch (entry.kind) {
                    case ui::EntryKind::Artist:
                        if (!asyncBusy.load()) openArtist(entry.artist);
                        break;
                    case ui::EntryKind::Album:
                        if (!asyncBusy.load()) openAlbum(entry.album);
                        break;
                    case ui::EntryKind::Playlist:
                        if (!asyncBusy.load()) openPlaylist(entry.playlist);
                        break;
                    case ui::EntryKind::Song:
                        if (activeTab == ui::Tab::Queue) {
                            queue.select(lvl.selected);
                            playCurrentInQueue();
                        } else {
                            std::vector<net::Song> songs;
                            size_t startIdx = 0;
                            for (size_t i = 0; i < lvl.items.size(); ++i) {
                                if (lvl.items[i].kind == ui::EntryKind::Song) {
                                    if (i == lvl.selected) {
                                        startIdx = songs.size();
                                    }
                                    songs.push_back(lvl.items[i].song);
                                }
                            }
                            queue.setTracks(std::move(songs), startIdx);
                            playCurrentInQueue();
                        }
                        break;
                    case ui::EntryKind::Action:
                        if (entry.action == ui::ActionId::OpenSearchKeyboard) {
                            kbTarget = KeyboardTarget::Search;
                            keyboard.open(lastSearchQuery);
                        } else if (entry.action == ui::ActionId::RefreshRandomSongs && !asyncBusy.load()) {
                            loadTabRoot(ui::Tab::Songs);
                        } else if (entry.action == ui::ActionId::RefreshFavorites && !asyncBusy.load()) {
                            loadTabRoot(ui::Tab::Favorites);
                        } else if (entry.action == ui::ActionId::RefreshPlaylists && !asyncBusy.load()) {
                            loadTabRoot(ui::Tab::Playlists);
                        } else if (entry.action == ui::ActionId::LoadMoreAlbums && !asyncBusy.load()) {
                            loadMoreAlbums(lvl.nextOffset);
                        }
                        break;
                }
            }
        }

        upcoming = buildUpcomingList();
        if (!upcoming.empty() && upcomingSelected >= upcoming.size()) {
            upcomingSelected = upcoming.size() - 1;
        }

        ui::RenderModel model;
        model.activeTab = activeTab;
        model.connected = connected;
        model.connecting = connecting;
        model.loadingView = asyncBusy.load() && !connecting && !serverForm.testing;
        model.debugMode = debugMode;
        model.serverLabel = serverLabel;
        model.activeServerName = (storeData.activeIndex >= 0 &&
                                  storeData.activeIndex < static_cast<int>(storeData.servers.size()))
            ? storeData.servers[static_cast<size_t>(storeData.activeIndex)].name
            : "";
        model.activeBitrate = (storeData.activeIndex >= 0 &&
                               storeData.activeIndex < static_cast<int>(storeData.servers.size()))
            ? storeData.servers[static_cast<size_t>(storeData.activeIndex)].bitrate
            : 192;
        model.languageDisplay = i18n::prefDisplayName(langPref, i18n::currentLanguage());
        model.connectionError = connectionError;
        model.breadcrumb = currentLevel().breadcrumb;
        model.viewError = currentLevel().error;
        model.toastMessage = toastMessage;
        model.letterIndicator = letterIndicator;
        model.items = &currentLevel().items;
        model.selected = currentLevel().selected;
        model.scrollOffset = currentLevel().scrollOffset;
        model.canGoBack = currentStack().size() > 1;
        model.supportsLetterJump = supportsLetterJump;
        model.shuffleEnabled = queue.isShuffle();
        model.gamePadScreenOff = power.isGamePadScreenOff();
        model.queueSize = queue.size();
        model.queueIndex = queue.currentIndex();
        model.upcoming = std::move(upcoming);
        model.upcomingSelected = upcomingSelected;
        model.showLyricsPanel = showLyricsPanel;
        model.currentSongStarred = currentSongStarred;
        model.lyrics = lyricsSnap;
        model.lyricsScrollOffset = lyricsScrollOffset;
        model.settingsView = settingsView;
        model.settingsMenuSelected = settingsMenuSelected;
        model.servers = &storeData.servers;
        model.activeServerIndex = storeData.activeIndex;
        model.serverListSelected = serverListSelected;
        model.serverForm = &serverForm;
        model.deleteConfirm = &deleteConfirm;
        model.coverTexture = coverLoader.texture();
        model.player = playerSnap;
        model.keyboard = &keyboard;

        renderer.render(model);
    }

    player.stop();
    coverLoader.shutdown();
    lyricsLoader.shutdown();
    if (starThread.joinable()) {
        starThread.join();
    }
    if (asyncThread.joinable()) {
        asyncThread.join();
    }
    power.restoreAll();
    renderer.shutdown();

    SDL_DestroyRenderer(sdlRenderer);
    SDL_DestroyWindow(window);
    IMG_Quit();
    TTF_Quit();
    SDL_Quit();
    return 0;
}
