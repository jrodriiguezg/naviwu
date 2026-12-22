# Third-Party Licenses & Notices

NaviWU is licensed under the **GNU General Public License v3.0** (see [LICENSE](LICENSE)).

Compiled binaries (`naviwu.wuhb`) statically link third-party libraries from devkitPro and bundle data assets in `romfs/`. All of them are compatible with GPLv3:

## Linked Libraries (devkitPro / Wii U)

| Library | License | Notes |
| --- | --- | --- |
| **wut** (Wii U Toolchain) | zlib License | Wii U system headers, runtime, and `wuhbtool` |
| **SDL2**, **SDL2_ttf**, **SDL2_image** | zlib License | Graphics, text, image decoding, input, and audio output |
| **libcurl** (`wiiu-curl`) | curl License (MIT-like) | HTTP/HTTPS client |
| **mbedTLS** (`wiiu-mbedtls`) | Apache-2.0 (or GPL-2.0-or-later) | TLS 1.2 cryptography (Apache-2.0 is GPLv3-compatible) |
| **libmpg123** (`ppc-mpg123`) | LGPL-2.1 | Incremental MP3 decoding (compatible with GPLv3; full source & Docker build scripts are provided in this repository) |
| **FreeType** (`ppc-freetype`) | FreeType License (FTL) / GPL-2.0 | Font rasterization (used under the GPLv3-compatible FTL option) |
| **Jansson** (`ppc-jansson`) | MIT License | JSON parsing and serialization |
| **HarfBuzz** (`ppc-harfbuzz`) | Old MIT License | Text shaping |
| **libpng** (`ppc-libpng`) | libpng License v2 | PNG decoding |
| **libwebp** (`ppc-libwebp`) | BSD-3-Clause | WebP decoding |
| **Brotli** (`ppc-brotli`) | MIT License | Compression |
| **bzip2** (`ppc-bzip2`) | bzip2 (BSD-like) | Compression |
| **zlib** (`ppc-zlib`) | zlib License | Compression |

### FreeType Attribution Notice (FTL)
> Portions of this software are copyright © The FreeType Project (www.freetype.org). All rights reserved.

## Bundled Assets (`romfs/`)

- **`romfs/font.ttf` — Inter Regular**
  - Copyright © The Inter Project Authors (https://rsms.me/inter/).
  - Licensed under the **SIL Open Font License 1.1 (OFL-1.1)**.
  - Bundled as a separate data file in `romfs/` (not linked into the executable); the font itself may not be sold standalone.
- **`romfs/cacert.pem` — Mozilla CA Certificate Bundle**
  - Extracted from Debian/Mozilla `ca-certificates`.
  - Licensed under the **Mozilla Public License 2.0 (MPL-2.0)** (compatible with GPLv3).

## Protocol & Artwork

- **Subsonic / OpenSubsonic API**: NaviWU is an independent HTTP/JSON client implementing the open Subsonic and OpenSubsonic REST API specifications. No proprietary code or assets from Navidrome or Subsonic are included.
- **Icons & Banner (`meta/`)**: Original minimalist geometric artwork created for NaviWU. No Nintendo, Wii U, or Navidrome logos or trademarks are used.
