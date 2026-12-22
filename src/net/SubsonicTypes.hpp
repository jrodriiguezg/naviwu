#pragma once

#include <string>
#include <vector>

namespace net {

struct Artist {
    std::string id;
    std::string name;
    std::string coverArt;
    int albumCount = 0;
};

struct Album {
    std::string id;
    std::string name;
    std::string artist;
    std::string artistId;
    std::string coverArt;
    int songCount = 0;
    int durationSec = 0;
    int year = 0;
};

struct Song {
    std::string id;
    std::string title;
    std::string artist;
    std::string album;
    std::string albumId;
    std::string artistId;
    std::string coverArt;
    int durationSec = 0;
    int track = 0;
    int bitRate = 0;
    bool starred = false;
};

struct Playlist {
    std::string id;
    std::string name;
    std::string coverArt;
    int songCount = 0;
    int durationSec = 0;
};

struct ArtistListResult {
    bool ok = false;
    std::vector<Artist> artists;
    std::string error;
};

struct AlbumListResult {
    bool ok = false;
    std::vector<Album> albums;
    std::string error;
};

struct SongListResult {
    bool ok = false;
    std::vector<Song> songs;
    std::string error;
};

struct PlaylistListResult {
    bool ok = false;
    std::vector<Playlist> playlists;
    std::string error;
};

struct SearchResult {
    bool ok = false;
    std::vector<Artist> artists;
    std::vector<Album> albums;
    std::vector<Song> songs;
    std::string error;
};

struct ActionResult {
    bool ok = false;
    std::string error;
};

struct LyricLine {
    int startMs = -1; // >= 0 en letras sincronizadas (LRC), -1 en letras planas
    std::string text;
};

struct LyricsData {
    bool synced = false;
    std::vector<LyricLine> lines;
};

struct LyricsResult {
    bool ok = false;
    bool found = false;
    LyricsData lyrics;
    std::string error;
};

} // namespace net
