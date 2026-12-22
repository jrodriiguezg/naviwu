#include "net/SubsonicClient.hpp"
#include "i18n/I18n.hpp"
#include "net/Md5.hpp"

#include <jansson.h>

namespace net {

namespace {

constexpr const char* kApiVersion = "1.16.1";
constexpr const char* kClientName = "NaviWU";

std::string jsonStr(json_t* obj, const char* key) {
    if (!json_is_object(obj)) return {};
    json_t* val = json_object_get(obj, key);
    if (json_is_string(val)) {
        return std::string(json_string_value(val));
    }
    return {};
}

int jsonInt(json_t* obj, const char* key, int fallback = 0) {
    if (!json_is_object(obj)) return fallback;
    json_t* val = json_object_get(obj, key);
    if (json_is_integer(val)) {
        return static_cast<int>(json_integer_value(val));
    }
    return fallback;
}

Artist parseArtist(json_t* obj) {
    Artist a;
    a.id = jsonStr(obj, "id");
    a.name = jsonStr(obj, "name");
    a.coverArt = jsonStr(obj, "coverArt");
    a.albumCount = jsonInt(obj, "albumCount", 0);
    if (a.name.empty()) a.name = "(Artista sin nombre)";
    return a;
}

Album parseAlbum(json_t* obj) {
    Album al;
    al.id = jsonStr(obj, "id");
    al.name = jsonStr(obj, "name");
    if (al.name.empty()) al.name = jsonStr(obj, "title");
    al.artist = jsonStr(obj, "artist");
    al.artistId = jsonStr(obj, "artistId");
    al.coverArt = jsonStr(obj, "coverArt");
    al.songCount = jsonInt(obj, "songCount", 0);
    al.durationSec = jsonInt(obj, "duration", 0);
    al.year = jsonInt(obj, "year", 0);
    if (al.name.empty()) al.name = "(Álbum sin título)";
    if (al.artist.empty()) al.artist = "(Artista desconocido)";
    return al;
}

Song parseSong(json_t* obj) {
    Song s;
    s.id = jsonStr(obj, "id");
    s.title = jsonStr(obj, "title");
    s.artist = jsonStr(obj, "artist");
    s.album = jsonStr(obj, "album");
    s.albumId = jsonStr(obj, "albumId");
    s.artistId = jsonStr(obj, "artistId");
    s.coverArt = jsonStr(obj, "coverArt");
    s.durationSec = jsonInt(obj, "duration", 0);
    s.track = jsonInt(obj, "track", 0);
    s.bitRate = jsonInt(obj, "bitRate", 0);
    s.starred = !jsonStr(obj, "starred").empty();
    if (s.title.empty()) s.title = "(Sin título)";
    if (s.artist.empty()) s.artist = "(Artista desconocido)";
    return s;
}

Playlist parsePlaylist(json_t* obj) {
    Playlist p;
    p.id = jsonStr(obj, "id");
    p.name = jsonStr(obj, "name");
    p.coverArt = jsonStr(obj, "coverArt");
    p.songCount = jsonInt(obj, "songCount", 0);
    p.durationSec = jsonInt(obj, "duration", 0);
    if (p.name.empty()) p.name = "(Playlist sin nombre)";
    return p;
}

void extractSubsonicError(json_t* subResp, int& outCode, std::string& outError) {
    json_t* errObj = json_object_get(subResp, "error");
    outCode = jsonInt(errObj, "code", 0);
    const std::string serverMsg = jsonStr(errObj, "message");
    outError = SubsonicClient::describeSubsonicError(outCode, serverMsg);
}

// Helper RAII para parsear y validar el sobre subsonic-response.
struct SubsonicJson {
    json_t* root = nullptr;
    json_t* subResp = nullptr;

    ~SubsonicJson() {
        if (root) json_decref(root);
    }

    bool parse(const HttpResponse& resp, std::string& outError, int* outSubsonicCode = nullptr) {
        if (!resp.ok) {
            outError = resp.error;
            return false;
        }
        json_error_t jerr {};
        root = json_loads(resp.body.c_str(), 0, &jerr);
        if (!root) {
            outError = i18n::tr("La respuesta del servidor no es JSON Subsonic válido.",
                                "Server response is not valid Subsonic JSON.");
            return false;
        }
        subResp = json_object_get(root, "subsonic-response");
        if (!json_is_object(subResp)) {
            outError = i18n::tr("El servidor respondió JSON, pero no parece una API Subsonic/Navidrome.",
                                "Server returned JSON, but it does not look like a Subsonic/Navidrome API.");
            return false;
        }
        if (jsonStr(subResp, "status") != "ok") {
            int code = 0;
            extractSubsonicError(subResp, code, outError);
            if (outSubsonicCode) *outSubsonicCode = code;
            return false;
        }
        return true;
    }
};

void appendSongsFromArray(json_t* arr, std::vector<Song>& out) {
    if (!json_is_array(arr)) return;
    const size_t n = json_array_size(arr);
    out.reserve(out.size() + n);
    for (size_t i = 0; i < n; ++i) {
        json_t* item = json_array_get(arr, i);
        if (json_is_object(item)) {
            Song s = parseSong(item);
            if (!s.id.empty()) {
                out.push_back(std::move(s));
            }
        }
    }
}

void appendAlbumsFromArray(json_t* arr, std::vector<Album>& out) {
    if (!json_is_array(arr)) return;
    const size_t n = json_array_size(arr);
    out.reserve(out.size() + n);
    for (size_t i = 0; i < n; ++i) {
        json_t* item = json_array_get(arr, i);
        if (json_is_object(item)) {
            Album al = parseAlbum(item);
            if (!al.id.empty()) {
                out.push_back(std::move(al));
            }
        }
    }
}

void appendArtistsFromArray(json_t* arr, std::vector<Artist>& out) {
    if (!json_is_array(arr)) return;
    const size_t n = json_array_size(arr);
    out.reserve(out.size() + n);
    for (size_t i = 0; i < n; ++i) {
        json_t* item = json_array_get(arr, i);
        if (json_is_object(item)) {
            Artist a = parseArtist(item);
            if (!a.id.empty()) {
                out.push_back(std::move(a));
            }
        }
    }
}

} // namespace

SubsonicClient::SubsonicClient(const config::ServerProfile& profile) : profile_(profile) {}

std::string SubsonicClient::buildUrl(
    const std::string& endpoint,
    const std::vector<std::pair<std::string, std::string>>& params) const {
    std::string url = profile_.url + "/rest/" + endpoint +
                      "?u=" + HttpClient::urlEncode(profile_.user) +
                      "&t=" + profile_.token +
                      "&s=" + profile_.salt +
                      "&v=" + kApiVersion +
                      "&c=" + kClientName +
                      "&f=json";

    for (const auto& kv : params) {
        url += "&" + kv.first + "=" + HttpClient::urlEncode(kv.second);
    }
    return url;
}

std::string SubsonicClient::buildStreamUrl(const std::string& songId) const {
    std::vector<std::pair<std::string, std::string>> params = {
        {"id", songId},
        {"format", "mp3"}
    };
    if (profile_.bitrate > 0) {
        params.emplace_back("maxBitRate", std::to_string(profile_.bitrate));
    }
    return buildUrl("stream", params);
}

std::string SubsonicClient::buildCoverArtUrl(const std::string& coverArtId, int size) const {
    return buildUrl("getCoverArt", {
        {"id", coverArtId},
        {"size", std::to_string(size)}
    });
}

PingResult SubsonicClient::ping() const {
    PingResult out;
    const HttpResponse resp = http_.get(buildUrl("ping"), 5, 10);
    out.httpCode = resp.httpCode;
    out.latencyMs = resp.elapsedMs;

    SubsonicJson sj;
    if (!sj.parse(resp, out.error, &out.subsonicErrorCode)) {
        return out;
    }

    out.apiVersion = jsonStr(sj.subResp, "version");
    out.serverType = jsonStr(sj.subResp, "type");
    out.serverVersion = jsonStr(sj.subResp, "serverVersion");
    out.ok = true;
    return out;
}

ArtistListResult SubsonicClient::getArtists() const {
    ArtistListResult out;
    const HttpResponse resp = http_.get(buildUrl("getArtists"), 5, 15);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* artistsObj = json_object_get(sj.subResp, "artists");
    json_t* indexArr = json_is_object(artistsObj) ? json_object_get(artistsObj, "index") : nullptr;
    if (json_is_array(indexArr)) {
        const size_t idxCount = json_array_size(indexArr);
        for (size_t i = 0; i < idxCount; ++i) {
            json_t* idxObj = json_array_get(indexArr, i);
            if (json_is_object(idxObj)) {
                appendArtistsFromArray(json_object_get(idxObj, "artist"), out.artists);
            }
        }
    }

    out.ok = true;
    return out;
}

AlbumListResult SubsonicClient::getArtistAlbums(const std::string& artistId) const {
    AlbumListResult out;
    const HttpResponse resp = http_.get(buildUrl("getArtist", {{"id", artistId}}), 5, 12);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* artistObj = json_object_get(sj.subResp, "artist");
    if (json_is_object(artistObj)) {
        appendAlbumsFromArray(json_object_get(artistObj, "album"), out.albums);
    }

    out.ok = true;
    return out;
}

AlbumListResult SubsonicClient::getAlbumList(const std::string& type, int size, int offset) const {
    AlbumListResult out;
    const std::string url = buildUrl("getAlbumList2", {
        {"type", type},
        {"size", std::to_string(size)},
        {"offset", std::to_string(offset)}
    });
    const HttpResponse resp = http_.get(url, 5, 15);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* listObj = json_object_get(sj.subResp, "albumList2");
    if (json_is_object(listObj)) {
        appendAlbumsFromArray(json_object_get(listObj, "album"), out.albums);
    }

    out.ok = true;
    return out;
}

SongListResult SubsonicClient::getAlbumSongs(const std::string& albumId) const {
    SongListResult out;
    const HttpResponse resp = http_.get(buildUrl("getAlbum", {{"id", albumId}}), 5, 12);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* albumObj = json_object_get(sj.subResp, "album");
    if (json_is_object(albumObj)) {
        appendSongsFromArray(json_object_get(albumObj, "song"), out.songs);
    }

    out.ok = true;
    return out;
}

SongListResult SubsonicClient::getRandomSongs(int size) const {
    SongListResult out;
    const HttpResponse resp = http_.get(buildUrl("getRandomSongs", {{"size", std::to_string(size)}}), 5, 12);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* randomSongs = json_object_get(sj.subResp, "randomSongs");
    if (json_is_object(randomSongs)) {
        appendSongsFromArray(json_object_get(randomSongs, "song"), out.songs);
    }

    out.ok = true;
    return out;
}

SongListResult SubsonicClient::getStarredSongs() const {
    SongListResult out;
    const HttpResponse resp = http_.get(buildUrl("getStarred2"), 5, 15);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* starredObj = json_object_get(sj.subResp, "starred2");
    if (json_is_object(starredObj)) {
        appendSongsFromArray(json_object_get(starredObj, "song"), out.songs);
    }

    out.ok = true;
    return out;
}

ActionResult SubsonicClient::setStarred(const std::string& songId, bool starred) const {
    ActionResult out;
    const std::string endpoint = starred ? "star" : "unstar";
    const HttpResponse resp = http_.get(buildUrl(endpoint, {{"id", songId}}), 5, 10);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }
    out.ok = true;
    return out;
}

LyricsResult SubsonicClient::getLyrics(const Song& song) const {
    LyricsResult out;

    // 1) Intentar OpenSubsonic getLyricsBySongId (soporta letras sincronizadas y planas).
    if (!song.id.empty()) {
        const HttpResponse resp = http_.get(buildUrl("getLyricsBySongId", {{"id", song.id}}), 5, 10);
        SubsonicJson sj;
        std::string err;
        if (sj.parse(resp, err)) {
            json_t* listObj = json_object_get(sj.subResp, "lyricsList");
            json_t* arr = json_is_object(listObj) ? json_object_get(listObj, "structuredLyrics") : nullptr;
            if (json_is_array(arr) && json_array_size(arr) > 0) {
                // Elegir preferentemente la primera entrada sincronizada; si no, la primera con líneas.
                json_t* chosen = nullptr;
                const size_t count = json_array_size(arr);
                for (size_t i = 0; i < count; ++i) {
                    json_t* item = json_array_get(arr, i);
                    if (!json_is_object(item)) continue;
                    json_t* linesArr = json_object_get(item, "line");
                    if (!json_is_array(linesArr) || json_array_size(linesArr) == 0) continue;
                    const bool isSynced = json_is_true(json_object_get(item, "synced"));
                    if (!chosen || isSynced) {
                        chosen = item;
                        if (isSynced) break;
                    }
                }

                if (chosen) {
                    out.lyrics.synced = json_is_true(json_object_get(chosen, "synced"));
                    json_t* linesArr = json_object_get(chosen, "line");
                    const size_t n = json_array_size(linesArr);
                    out.lyrics.lines.reserve(n);
                    for (size_t i = 0; i < n; ++i) {
                        json_t* lineObj = json_array_get(linesArr, i);
                        if (!json_is_object(lineObj)) continue;
                        LyricLine ln;
                        ln.text = jsonStr(lineObj, "value");
                        json_t* startVal = json_object_get(lineObj, "start");
                        if (json_is_integer(startVal)) {
                            ln.startMs = static_cast<int>(json_integer_value(startVal));
                        }
                        if (!ln.text.empty() || ln.startMs >= 0) {
                            out.lyrics.lines.push_back(std::move(ln));
                        }
                    }
                    if (!out.lyrics.lines.empty()) {
                        out.ok = true;
                        out.found = true;
                        return out;
                    }
                }
            }
        }
    }

    // 2) Fallback clásico Subsonic: /rest/getLyrics?artist=...&title=...
    if (!song.artist.empty() || !song.title.empty()) {
        const HttpResponse resp = http_.get(
            buildUrl("getLyrics", {{"artist", song.artist}, {"title", song.title}}), 5, 10);
        SubsonicJson sj;
        if (!sj.parse(resp, out.error)) {
            return out;
        }
        json_t* lyricsObj = json_object_get(sj.subResp, "lyrics");
        const std::string raw = jsonStr(lyricsObj, "value");
        if (!raw.empty()) {
            out.lyrics.synced = false;
            size_t start = 0;
            while (start <= raw.size()) {
                size_t nl = raw.find('\n', start);
                if (nl == std::string::npos) nl = raw.size();
                std::string line = raw.substr(start, nl - start);
                if (!line.empty() && line.back() == '\r') {
                    line.pop_back();
                }
                if (!line.empty()) {
                    out.lyrics.lines.push_back(LyricLine{-1, std::move(line)});
                }
                if (nl == raw.size()) break;
                start = nl + 1;
            }
            out.ok = true;
            out.found = !out.lyrics.lines.empty();
            return out;
        }
    }

    out.ok = true;
    out.found = false;
    return out;
}

PlaylistListResult SubsonicClient::getPlaylists() const {
    PlaylistListResult out;
    const HttpResponse resp = http_.get(buildUrl("getPlaylists"), 5, 12);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* playlistsObj = json_object_get(sj.subResp, "playlists");
    json_t* arr = json_is_object(playlistsObj) ? json_object_get(playlistsObj, "playlist") : nullptr;
    if (json_is_array(arr)) {
        const size_t n = json_array_size(arr);
        out.playlists.reserve(n);
        for (size_t i = 0; i < n; ++i) {
            json_t* item = json_array_get(arr, i);
            if (json_is_object(item)) {
                Playlist p = parsePlaylist(item);
                if (!p.id.empty()) {
                    out.playlists.push_back(std::move(p));
                }
            }
        }
    }

    out.ok = true;
    return out;
}

SongListResult SubsonicClient::getPlaylistSongs(const std::string& playlistId) const {
    SongListResult out;
    const HttpResponse resp = http_.get(buildUrl("getPlaylist", {{"id", playlistId}}), 5, 12);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* playlistObj = json_object_get(sj.subResp, "playlist");
    if (json_is_object(playlistObj)) {
        appendSongsFromArray(json_object_get(playlistObj, "entry"), out.songs);
    }

    out.ok = true;
    return out;
}

SearchResult SubsonicClient::search3(const std::string& query,
                                     int artistCount,
                                     int albumCount,
                                     int songCount) const {
    SearchResult out;
    const std::string url = buildUrl("search3", {
        {"query", query},
        {"artistCount", std::to_string(artistCount)},
        {"albumCount", std::to_string(albumCount)},
        {"songCount", std::to_string(songCount)}
    });
    const HttpResponse resp = http_.get(url, 5, 15);
    SubsonicJson sj;
    if (!sj.parse(resp, out.error)) {
        return out;
    }

    json_t* resObj = json_object_get(sj.subResp, "searchResult3");
    if (json_is_object(resObj)) {
        appendArtistsFromArray(json_object_get(resObj, "artist"), out.artists);
        appendAlbumsFromArray(json_object_get(resObj, "album"), out.albums);
        appendSongsFromArray(json_object_get(resObj, "song"), out.songs);
    }

    out.ok = true;
    return out;
}

std::string SubsonicClient::describeSubsonicError(int code, const std::string& serverMessage) {
    switch (code) {
        case 10: return i18n::tr("Error Subsonic (10): falta un parámetro obligatorio.",
                                 "Subsonic error (10): missing required parameter.");
        case 20: return i18n::tr("Error Subsonic (20): versión de cliente incompatible.",
                                 "Subsonic error (20): incompatible client protocol version.");
        case 30: return i18n::tr("Error Subsonic (30): versión de servidor incompatible.",
                                 "Subsonic error (30): incompatible server protocol version.");
        case 40: return i18n::tr("Credenciales incorrectas (código 40): revisa usuario y contraseña.",
                                 "Wrong username or password (code 40).");
        case 41: return i18n::tr("Error Subsonic (41): el servidor no soporta autenticación por token.",
                                 "Subsonic error (41): token authentication not supported.");
        case 50: return i18n::tr("Error Subsonic (50): usuario sin permisos para esta operación.",
                                 "Subsonic error (50): user is not authorized for this operation.");
        case 70: return i18n::tr("Error Subsonic (70): elemento solicitado no encontrado.",
                                 "Subsonic error (70): requested item was not found.");
        default: {
            std::string msg = i18n::trs("Error Subsonic (", "Subsonic error (") + std::to_string(code) + ")";
            if (!serverMessage.empty()) {
                msg += ": " + serverMessage;
            }
            return msg;
        }
    }
}

} // namespace net
