# NaviWU

> [English](README.md) | [Español](README.es.md)

Lightweight **Navidrome / Subsonic** music client for **Nintendo Wii U (Aroma)** written in C++17 with devkitPro (`devkitPPC` + `wut`), SDL2, `libcurl`, and `libmpg123`.

## Screenshots

| Playing — Up Next | Playing — Synced Lyrics |
| :---: | :---: |
| ![Playing screen with cover art and Up next queue](docs/screenshots/playing-up-next.jpg) | ![Playing screen with synchronized LRC lyrics](docs/screenshots/playing-lyrics.jpg) |
| **Library & Favorites** | **Touch On-Screen Keyboard** |
| ![Favorites song list with bottom player bar](docs/screenshots/favorites-list.jpg) | ![Touch and controller on-screen keyboard for Search](docs/screenshots/search-keyboard.jpg) |
| **Settings (Servers, Quality, Language, Debug)** | **In-App Server Setup** |
| ![Settings screen with audio quality and language options](docs/screenshots/settings.jpg) | ![Add server form with Test connection and Save](docs/screenshots/add-server.jpg) |

## Features

- **Background MP3 streaming**: requests `/rest/stream?format=mp3&maxBitRate=...` with incremental decoding (`libmpg123`) and a lock-free PCM ring buffer on a dedicated thread—starts playing immediately without downloading the full song first.
- **In-app multi-server management**: `Settings → Servers` lets you list, add, edit, delete (with confirmation), switch active server, and test connection before saving.
  - Stores only Subsonic `salt` + `token` (`md5(password + salt)`) in `sd:/wiiu/apps/naviwu/servers.json`—never plaintext passwords.
  - Automatically imports an existing `config.ini` on first launch.
- **Verified HTTPS for public servers**: bundles Mozilla's root CA store (`romfs/cacert.pem`) with full TLS verification enabled (`CURLOPT_SSL_VERIFYPEER` & `CURLOPT_SSL_VERIFYHOST`).
- **Full library browsing**: **Artists**, **Albums** (paginated), **Songs**, synced **Favorites** (`getStarred2`, `star`, `unstar`), **Playlists** (with live refresh), **Search** (`search3`), and **Queue** with shuffle.
- **"Playing" screen**: 400 px cover art fetched asynchronously, interactive **Up next** list, and **Lyrics** (synced LRC and plain text via OpenSubsonic `getLyricsBySongId` / `getLyrics`).
- **Controller & GamePad touch UI**: clean dark high-contrast UI designed for TV and GamePad, full touch on-screen keyboard (uppercase, symbols, `http://` / `https://` shortcuts, hidden password input), and jump-by-initial-letter in long lists.
- **Bilingual (English & Spanish)**: automatically detects the Wii U system language (`Auto`) and lets you switch anytime in `Settings → Language`.
- **Wii U integration**: turn off the GamePad LCD while music keeps playing (`VPADSetLcdMode`), automatically prevent auto power-down/screen dimming during playback (`IMDisableAPD` / `IMDisableDim`) and restore on exit, plus clean HOME Menu suspend/resume.

## Controls

| Button / Touch | Action |
| --- | --- |
| `ZL` / `ZR` (or tap tab) | Switch tab (`Playing`, `Artists`, `Albums`, `Songs`, `Favorites`, `Playlists`, `Search`, `Queue`, `Settings`) |
| `D-Pad` / Left Stick / Drag | Scroll lists |
| `←` / `→` (long lists) | Jump by initial letter |
| Right Stick (up/down) | Page up / down |
| `A` (or tap item) | Open / play / select |
| `B` (or tap `← ...`) | Go back / toggle **Lyrics** and **Up next** in `Playing` |
| `X` | Add track to queue / toggle favorite `★` in `Playing` / edit server |
| `Y` | Global Play / Pause (and retry after network error) |
| `L` / `R` | Previous / next track |
| `−` (Minus) | Toggle shuffle (or delete server in `Servers`) |
| `+` (Plus) | Toggle GamePad screen off / on |
| Click Right Stick | Show / hide debug line |
| `HOME` | HOME Menu (clean pause/resume) and exit |

## Building with Docker

No local devkitPro installation required—just Docker:

```bash
# 1. Build the builder image (based on ghcr.io/wiiu-env/devkitppc)
docker build -t naviwu-builder .

# 2. Compile naviwu.wuhb
docker run --rm -u $(id -u):$(id -g) -v "$PWD:/project" -w /project naviwu-builder make

# Clean build artifacts
docker run --rm -u $(id -u):$(id -g) -v "$PWD:/project" -w /project naviwu-builder make clean
```

The compiled bundle is written to `naviwu.wuhb` in the project root.

## Installing on Wii U (Aroma)

1. Copy `naviwu.wuhb` to your SD card:
   ```text
   sd:/wiiu/apps/naviwu/naviwu.wuhb
   ```
2. Launch **NaviWU** from the Wii U Menu.
3. If no server is configured yet, **Servers** opens automatically so you can add one on the console (optionally, you can also copy `config.ini.example` to `sd:/wiiu/apps/naviwu/config.ini` for automatic first-run import).

### HTTPS requirements on Wii U
- Make sure your Wii U system date and time are accurate so certificate validation succeeds.
- `wiiu-mbedtls` (2.28.8) uses **TLS 1.2**, so your server or reverse proxy (Caddy, Nginx, Traefik, Cloudflare, etc.) must allow TLS 1.2 with a publicly trusted CA certificate.

## Architecture

Configuration, networking, MP3 decoding, ring buffer, playback queue, i18n, and power management are completely decoupled from SDL2:

```text
src/
├── config/   # Config (.ini import) and ServerStore (servers.json with salt + token)
├── i18n/     # English & Spanish localization (auto Wii U locale + manual override)
├── net/      # NetworkManager (nn::ac), HttpClient (libcurl + TLS), Md5, SubsonicClient, LyricsLoader
├── audio/    # IAudioOutput, RingBuffer (SPSC lock-free), Mp3Decoder (libmpg123), PlaybackQueue, StreamPlayer
├── system/   # PowerManager (APD/Dim + GamePad LCD)
└── ui/       # SdlAudioOutput, Input (buttons + touch), OnScreenKeyboard, CoverLoader, Renderer
```

## Bundled Assets

- `romfs/font.ttf`: **Inter Regular** (SIL Open Font License 1.1).
- `romfs/cacert.pem`: Mozilla root CA bundle (MPL-2.0).
- `meta/icon.png` / `meta/banner.png`: Original minimalist artwork for Aroma and Homebrew App Store.

## License

NaviWU is licensed under the **GNU General Public License v3.0** — see [LICENSE](LICENSE) for details.
Third-party libraries and bundled asset notices are listed in [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
