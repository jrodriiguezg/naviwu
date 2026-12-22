#pragma once

#include "config/ServerStore.hpp"
#include "net/HttpClient.hpp"
#include "net/SubsonicTypes.hpp"

#include <string>
#include <utility>
#include <vector>

namespace net {

struct PingResult {
    bool ok = false;
    long httpCode = 0;
    long latencyMs = 0;
    int subsonicErrorCode = 0;
    std::string apiVersion;
    std::string serverType;
    std::string serverVersion;
    std::string error;
};

class SubsonicClient {
public:
    explicit SubsonicClient(const config::ServerProfile& profile);

    PingResult ping() const;

    ArtistListResult getArtists() const;
    AlbumListResult getArtistAlbums(const std::string& artistId) const;
    AlbumListResult getAlbumList(const std::string& type = "alphabeticalByName",
                                 int size = 200,
                                 int offset = 0) const;
    SongListResult getAlbumSongs(const std::string& albumId) const;
    SongListResult getRandomSongs(int size = 30) const;
    SongListResult getStarredSongs() const;
    ActionResult setStarred(const std::string& songId, bool starred) const;
    LyricsResult getLyrics(const Song& song) const;
    PlaylistListResult getPlaylists() const;
    SongListResult getPlaylistSongs(const std::string& playlistId) const;
    SearchResult search3(const std::string& query,
                         int artistCount = 20,
                         int albumCount = 20,
                         int songCount = 40) const;

    // Construye una URL autenticada para cualquier endpoint de /rest/<endpoint>.
    std::string buildUrl(const std::string& endpoint,
                         const std::vector<std::pair<std::string, std::string>>& params = {}) const;

    // URL lista para streaming transcodificado en servidor (format=mp3&maxBitRate=...).
    std::string buildStreamUrl(const std::string& songId) const;

    // URL de carátula en baja resolución (Paso 5).
    std::string buildCoverArtUrl(const std::string& coverArtId, int size = 128) const;

    const config::ServerProfile& profile() const { return profile_; }

    static std::string describeSubsonicError(int code, const std::string& serverMessage);

private:
    config::ServerProfile profile_;
    HttpClient http_;
};

} // namespace net
