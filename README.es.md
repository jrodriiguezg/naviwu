# NaviWU

> [English](README.md) | [Español](README.es.md)

Cliente ligero de **Navidrome / Subsonic** para **Nintendo Wii U (Aroma)** escrito en C++17 con devkitPro (`devkitPPC` + `wut`), SDL2, `libcurl` y `libmpg123`.

## Capturas

| Sonando ahora — A continuación | Sonando ahora — Letras sincronizadas |
| :---: | :---: |
| ![Pantalla Sonando con carátula y lista A continuación](docs/screenshots/playing-up-next.jpg) | ![Pantalla Sonando con letras sincronizadas LRC](docs/screenshots/playing-lyrics.jpg) |
| **Biblioteca y Favoritas** | **Teclado táctil en pantalla** |
| ![Lista de Favoritas con barra de reproducción inferior](docs/screenshots/favorites-list.jpg) | ![Teclado virtual táctil para búsquedas y servidores](docs/screenshots/search-keyboard.jpg) |
| **Ajustes (Servidores, Calidad, Idioma, Depuración)** | **Alta de servidor desde la consola** |
| ![Pantalla de Ajustes con calidad de audio e idioma](docs/screenshots/settings.jpg) | ![Formulario de añadir servidor con Probar conexión](docs/screenshots/add-server.jpg) |

## Características

- **Streaming MP3 en segundo plano**: pide `/rest/stream?format=mp3&maxBitRate=...` con decodificación incremental (`libmpg123`) y buffer circular PCM lock-free en un hilo aparte, sin descargar la canción entera antes de sonar.
- **Gestión de múltiples servidores desde la consola**: pantalla `Ajustes → Servidores` para listar, añadir, editar, borrar (con confirmación), elegir activo y probar conexión antes de guardar.
  - Guarda únicamente `salt` + `token` (`md5(contraseña + salt)`) en `sd:/wiiu/apps/naviwu/servers.json`, nunca la contraseña en claro.
  - Importación automática desde `config.ini` en el primer arranque si existe.
- **HTTPS verificado para servidores públicos**: incluye almacén de certificados raíz Mozilla (`romfs/cacert.pem`) con verificación TLS activa (`CURLOPT_SSL_VERIFYPEER` y `CURLOPT_SSL_VERIFYHOST`).
- **Biblioteca completa**: navegación por **Artistas**, **Álbumes** (con paginación), **Canciones**, **Favoritas** sincronizadas (`getStarred2`, `star`, `unstar`), **Playlists** (con refresco en vivo), **Búsqueda** (`search3`) y **Cola** con modo aleatorio.
- **Pantalla "Sonando ahora"**: carátula a 400 px descargada en segundo plano, lista interactiva **"A continuación"** y **letras de canciones** (sincronizadas LRC y planas vía `getLyricsBySongId` / `getLyrics`).
- **Control con botones y táctil en el GamePad**: interfaz sobria de alto contraste pensada para TV y GamePad, teclado virtual táctil completo (mayúsculas, símbolos, atajos `http://` y `https://`, contraseña oculta) y salto por letra inicial en listas largas.
- **Multiidioma (Español e Inglés)**: detecta automáticamente el idioma de la Wii U (`Auto`) y permite cambiarlo en cualquier momento desde `Ajustes → Idioma`.
- **Integración Wii U**: apagado de pantalla del GamePad mientras suena la música (`VPADSetLcdMode`), bloqueo automático de ahorro de energía/atenuación durante la reproducción (`IMDisableAPD` / `IMDisableDim`) restaurado al salir, y manejo limpio del menú HOME.

## Controles principales

| Botón / Táctil | Acción |
| --- | --- |
| `ZL` / `ZR` (o tocar pestaña) | Cambiar de pestaña (`Sonando`, `Artistas`, `Álbumes`, `Canciones`, `Favoritas`, `Playlists`, `Buscar`, `Cola`, `Ajustes`) |
| `D-Pad` / Stick izq. / Arrastrar | Desplazarse por listas |
| `←` / `→` (en listas largas) | Saltar por letra inicial |
| Stick derecho (arriba/abajo) | Saltar por página |
| `A` (o tocar fila) | Abrir / reproducir / seleccionar |
| `B` (o tocar `← ...`) | Volver atrás / alternar **Letras** y **A continuación** en `Sonando` |
| `X` | Añadir canción a la cola / marcar favorita `★` en `Sonando` / editar servidor |
| `Y` | Play / Pausa global (y reintentar tras error de red) |
| `L` / `R` | Pista anterior / siguiente |
| `−` (Minus) | Activar / desactivar aleatorio (o borrar servidor en `Servidores`) |
| `+` (Plus) | Apagar / encender la pantalla del GamePad |
| Click Stick derecho | Mostrar / ocultar línea de depuración |
| `HOME` | Menú HOME (pausa/reanuda limpiamente) y salir |

## Compilación con Docker

No necesitas instalar devkitPro en tu máquina; solo Docker:

```bash
# 1. Construir la imagen (usa ghcr.io/wiiu-env/devkitppc)
docker build -t naviwu-builder .

# 2. Compilar naviwu.wuhb
docker run --rm -u $(id -u):$(id -g) -v "$PWD:/project" -w /project naviwu-builder make

# Limpiar artefactos de compilación
docker run --rm -u $(id -u):$(id -g) -v "$PWD:/project" -w /project naviwu-builder make clean
```

El resultado es `naviwu.wuhb` en la raíz del proyecto.

## Instalación en la Wii U (Aroma)

1. Copia `naviwu.wuhb` en tu tarjeta SD en:
   ```text
   sd:/wiiu/apps/naviwu/naviwu.wuhb
   ```
2. Abre **NaviWU** desde el menú de Wii U.
3. Si no hay ningún servidor configurado, se abrirá directamente **Servidores** para añadir uno desde la propia consola (también puedes copiar opcionalmente `config.ini.example` como `sd:/wiiu/apps/naviwu/config.ini` para importarlo en el primer arranque).

### Notas sobre HTTPS en Wii U
- La fecha y hora de la Wii U deben estar en hora para que la validación de certificados no falle.
- `wiiu-mbedtls` (2.28.8) usa **TLS 1.2**, por lo que el servidor o proxy inverso (Caddy, Nginx, Traefik, Cloudflare, etc.) debe tener TLS 1.2 habilitado y un certificado firmado por una CA pública.

## Arquitectura

Los módulos de configuración, idioma, red, decodificación MP3, buffer circular, cola y gestión de energía están desacoplados de SDL2:

```text
src/
├── config/   # Config (.ini) y ServerStore (servers.json con salt + token)
├── i18n/     # Traducción Español / Inglés (detección automática Wii U + selector)
├── net/      # NetworkManager (nn::ac), HttpClient (libcurl + TLS), Md5, SubsonicClient, LyricsLoader
├── audio/    # IAudioOutput, RingBuffer (SPSC lock-free), Mp3Decoder (libmpg123), PlaybackQueue, StreamPlayer
├── system/   # PowerManager (APD/Dim + LCD del GamePad)
└── ui/       # SdlAudioOutput, Input (botones + táctil), OnScreenKeyboard, CoverLoader, Renderer
```

## Recursos incluidos

- `romfs/font.ttf`: **Inter Regular** (SIL Open Font License 1.1).
- `romfs/cacert.pem`: almacén de certificados raíz Mozilla (MPL-2.0).
- `meta/icon.png` / `meta/banner.png`: icono y banner minimalistas propios para Aroma y Homebrew App Store.

## Licencia

NaviWU se distribuye bajo la licencia **GNU General Public License v3.0** — consulta [LICENSE](LICENSE) para más detalles.
Las licencias y avisos de librerías de terceros y recursos incluidos están detallados en [THIRD_PARTY_LICENSES.md](THIRD_PARTY_LICENSES.md).
