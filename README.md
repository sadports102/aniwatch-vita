# Aniwatch — PS Vita & PS TV

**Version 0.2.0**

Aniwatch is a homebrew anime and movie player for the PlayStation Vita and PlayStation TV. It combines a local video library with an online anime catalogue, subtitle support, playback history and episode navigation in a single application. The original offline player is still available.

## Features

### Offline library

- Browse locally stored anime, seasons, episodes and movies without an internet connection.
- Original legacy MP4 player and an improved hardware-accelerated HD playback backend.
- Continue Watching, saved resume positions, automatic next episode and manual intro/outro marks.
- Optional AniSkip lookup with saved suggestions and remembered season mappings. Manual marks take priority.
- Fetch titles, descriptions, covers and banners using supported metadata services; the legacy metadata Worker option is retained.
- Manual video importer for organising finished MP4 and MKV files, including supported subtitle sidecars from AniDL, with preview, editing and duplicate protection.
- Offline subtitle manager: load local UTF-8 SRT or WebVTT files, download missing subtitle tracks when available, preview tracks, adjust timing and save preferences.

### Online viewing

- Browse and search the online catalogue, view details and select episodes.
- SUB and DUB selection, where available.
- 360p, 480p, 720p and compatible 1080p playback, depending on the available source and device capabilities.
- Adaptive buffering, compatible-resolution fallback, touch seeking, pause/resume and automatic next episode.
- Subtitle tracks, on/off controls, size, position and background settings, where supported by the source.
- Separate online playback history and remembered viewing progress.

Online features require an internet connection. Availability, language tracks, metadata and playback quality depend on external services and can change without notice. Local playback does not require a streaming service.

### Interface

- Updated application icon and purple LiveArea artwork.
- Background cover decoding and preloading for smoother Home, Anime and Movies navigation.
- Controller navigation and touchscreen controls on PS Vita.
- English plus 26 additional interface language packs, with English fallback where translations are unavailable.
- Persistent language and playback settings.

## Installation

1. Use a homebrew-enabled PS Vita or PS TV with VitaShell installed.
2. Download the appropriate VPK from [GitHub Releases](https://github.com/sadports102/aniwatch-vita/releases). Use `Aniwatch-0.2.0.vpk` when the final release is published.
3. Transfer the VPK to the device using VitaShell USB or FTP.
4. Select the VPK in VitaShell and install it.
5. Launch Aniwatch from its LiveArea bubble.

### Upgrading from an older version

**Back up `ux0:data/aniwatch/` and any Aniwatch savedata before upgrading.** Keep a copy of your previous working VPK. Existing application data is automatically migrated on the first launch of 0.2.0. Do not move files or run imports while migration is in progress.

Existing anime and movie files remain in their current locations. Known settings, history, progress, marks, certificates and other supporting files are reorganised. Unrecognised files are left untouched. Conflicting old/new files are not overwritten; if migration stops, check `ux0:data/aniwatch/logs/migration48e.log` and resolve the conflict using your backup before restarting.

Older builds expect the old data layout. Restore your pre-upgrade data backup before downgrading.

If the LiveArea background does not update after installing over an older build, back up your data and savedata, remove the existing application bubble, restart the device and reinstall the VPK. Do not manually delete your video library. This resolved the stale LiveArea artwork on the test device.

## Storage layout

Aniwatch creates the following folders:

```text
ux0:data/aniwatch/
├── anime/          # Existing anime library
├── movies/         # Existing movie library
├── system/         # Settings, fonts, languages, certificates and API configuration
├── video_info/     # Watch history, resume positions, skip marks and subtitle data
├── cache/          # Temporary data and online artwork cache
├── logs/           # Diagnostic and migration logs
├── import/         # Manual video import inbox
└── conversion/     # Reserved for a future converter; not active in 0.2.0
```

Existing library-specific artwork and metadata may remain alongside the videos. Manual and fetched AniSkip marks retain their separate storage formats and precedence inside `video_info/`.

### Organising videos

Example layout for a new library:

```text
anime/
└── Example Anime/
    ├── Season 01/
    │   ├── S01E0001.mp4
    │   └── S01E0002.mp4
    └── Season 02/
        └── S02E0001.mp4
movies/
└── Example Movie/
    └── Example Movie.mp4
```

You can also use the manual importer to organise videos rather than renaming and moving them yourself.

### Manual video importing

1. Copy completed video files to `ux0:data/aniwatch/import/`.
2. Open the application menu with START and select **Import videos**.
3. Select a file and press Cross (X) to preview the destination.
4. Use Square to edit the title, season or episode if necessary. For a movie, enter `Movie: Title`.
5. Confirm the preview with Cross to move the file, or press Circle to cancel. Triangle refreshes the file list.

Files are moved only after user confirmation. There is no automatic background importing or conversion. Duplicate and ambiguous destinations are blocked. Import completed transfers only. Known AniDL metadata and numbered subtitle sidecars move with the video; unrelated files are left alone. Import is not power-loss atomic, so inspect both locations if an import is interrupted.

### Offline subtitles

During local playback, press START to open the subtitle manager. Choose a track, download missing subtitles by selecting the matching anime, season, episode and SUB/DUB version, or enter the full `ux0:` path to a UTF-8 `.srt` or `.vtt` file. Preview downloaded tracks before saving. Adjust timing in 250 ms steps (positive means later); the offset applies globally to offline videos. SELECT retains the AniSkip/chapter controls. Subtitle availability and timing are not guaranteed. ASS styling and embedded MKV subtitle extraction are not supported.

## Video compatibility

The Vita's decoder and network performance impose limits. A supported file extension alone does not guarantee successful playback.

| Format or feature | Status in 0.2.0 |
| --- | --- |
| MP4 with H.264 (AVC), 8-bit, and AAC | Recommended |
| H.264 Baseline, Main or High profile, up to Level 4.1 | Recommended compatibility target |
| 360p / 480p / 720p MP4 | Hardware tested |
| 720p60 MP4 | Tested with compatible files |
| 1080p MP4 | Hardware tested with compatible files |
| H.264 above Level 4.1 | Some files work; not guaranteed |
| 1080p50/60 | Experimental; reduced frame rate or an intermittent startup freeze may occur |
| MKV (H.264 8-bit + single AAC-LC mono/stereo track) | Experimental in Automatic/HD mode; hardware verification outstanding |
| HEVC/H.265, AV1 and 10-bit H.264 | Not supported by the current playback path |
| On-device video conversion | Not available in this release |

For the best reliability, choose 8-bit H.264 with AAC audio. Lower the resolution if a stream stutters or fails. The Vita's native display is 960 × 544, so 1080p is not required for a sharp picture on the handheld. A compatible 1080p file may still be useful for PS TV.

For local playback, **Automatic** uses the HD backend and can fall back to the original player for compatible MP4 files; **HD** selects the new backend without legacy fallback; **Legacy** selects the original player. MKV requires Automatic or HD mode. Experimental MKV support has conservative H.264 profile, level, dimensions and frame-rate checks; embedded MKV subtitle selection is not implemented.

If a 1080p60 video freezes at startup, exit and reopen it or use a lower frame rate/resolution.

## Languages

English is the fallback interface language. Additional language packs:

Czech, Danish, German, Greek, Spanish, Finnish, French, Hungarian, Indonesian, Italian, Japanese, Korean, Malay, Dutch, Norwegian, Polish, Brazilian Portuguese, Romanian, Russian, Swedish, Filipino/Tagalog, Turkish, Ukrainian, Vietnamese, Simplified Chinese and Traditional Chinese.

Translations are selected in Settings and persist after restart. Some provider-generated errors, metadata and external content may remain in their original language or use English fallback. Localised descriptions depend on the metadata provider; not all titles are available in every language.

## Building from source

### Requirements

- A working [VitaSDK](https://vitasdk.org/) toolchain with its development libraries installed.
- CMake, Git, Python 3 and a Linux/WSL build environment.
- Required Vita libraries, including SDL2, SDL2_image, SDL2_ttf, FreeType, libcurl, OpenSSL, zlib, libpng, libjpeg, WebP and vita2d, plus the dependencies listed in `CMakeLists.txt`.
- The pinned [VitaIPTV](https://github.com/emrhky/VitaIPTV) source revision used by the native HD backend.

The HD backend uses VitaIPTV at the pinned revision `287d6e5451c611122c0d39ee7df5756c1bae422d` (the development baseline). Keep the matching source and upstream licence notices. The release configuration defaults to HD enabled and looks for `third_party/VitaIPTV` inside the source tree; an alternate path can be passed as `-DVITAIPTV_SRC=/path/to/VitaIPTV`.

From the root of the clean Aniwatch source checkout, with VitaSDK installed at `/usr/local/vitasdk`:

```bash
export VITASDK=/usr/local/vitasdk
export PATH="$VITASDK/bin:$PATH"
```

If the dependency is not already supplied in the source checkout, obtain it once (requires internet access):

```bash
mkdir -p third_party
git clone https://github.com/emrhky/VitaIPTV.git third_party/VitaIPTV
git -C third_party/VitaIPTV checkout --detach 287d6e5451c611122c0d39ee7df5756c1bae422d
git -C third_party/VitaIPTV submodule update --init --recursive
```

Then build using standard CMake and Make commands:

```bash
mkdir -p build
cd build
cmake ..
make -j2
```

The default build includes the branded packaging target. The installable package is `build/Aniwatch-branded.vpk` (relative to the source root). For the public release, copy it as `Aniwatch-0.2.0.vpk` after verification. The unbranded `aniwatch.vpk` and intermediate ELF/SELF files are not release assets. No development patch installers or historical test directories are required. Keep `res/`, `native_online/`, and `aniwatch_release/` intact.

## Changes in 0.2.0

- Added online anime browsing and playback alongside the original local library.
- Added a new HD playback backend and experimental local MKV support.
- Improved buffering, seeking, subtitle controls, playback recovery and automatic episode progression.
- Added AniSkip search, saved suggestions, remembered season mappings and manual-mark priority.
- Added a manual import workflow with confirmation and duplicate protection.
- Expanded direct metadata fetching and multilingual interface support while retaining the legacy Worker option.
- Added automatic migration of existing data to an organised folder layout.
- Updated application branding and permanent LiveArea packaging.
- Added offline subtitle downloading, local SRT/WebVTT selection, previews and persistent timing controls.
- Added background cover loading and improved text caching for smoother browsing.
- Improved network block retry and timeout recovery on slow or unstable connections.
- Expanded subtitle menus and provider-message translations.
- Added a clean source export and branded release build target.

### Release testing status

Development builds have been tested on PS Vita and PS TV. The storage migration build passed all 15 reported hardware checks, including existing library data, settings, history, marks, both players, subtitles, metadata, legacy Worker and manual importer. The offline subtitle manager passed 15 reported checks, and background cover loading passed 12 reported checks, including playback regression checks. Smooth scrolling was reported on hardware; precise post-patch FPS measurements were unavailable. Compatible 1080p streaming worked before the mobile connection was throttled. The combined clean 0.2.0 build still requires compilation and final hardware regression testing, and all translated text has not been visually checked. MKV and 1080p60 remain experimental.

### Planned for 0.2.1 (not included)

- Background downloads and a download queue.
- Offline video conversion/remuxing for compatible playback.
- Further resource optimisation, playback compatibility and translation improvements.

Plans may change after testing.

## Troubleshooting and reporting issues

Report reproducible problems through [GitHub Issues](https://github.com/sadports102/aniwatch-vita/issues). Include your Aniwatch version, Vita/PS TV model, playback mode, local or online source type, video codec/resolution/frame rate if known, and steps to reproduce. Logs are in `ux0:data/aniwatch/logs/`.

Remove private API keys, authentication tokens, private URLs, server credentials and personal information before sharing logs or configuration files. Do not upload personal media, watch history or private configuration to the public repository.

## Credits and licences

- **[sadports102](https://github.com/sadports102)** — original Aniwatch project and development.
- **[emrhky / VitaIPTV](https://github.com/emrhky/VitaIPTV)** — upstream media playback code used by the native HD backend. VitaIPTV is MIT-licensed; its bundled components retain their own licences. See the upstream [third-party notices](https://github.com/emrhky/VitaIPTV/blob/main/THIRD_PARTY_NOTICES.md).
- **[VitaSDK](https://github.com/vitasdk)**, SDL, FreeType, curl, OpenSSL, vita2d and their contributors — homebrew development and supporting libraries.
- **[Kitsu](https://kitsu.io/)**, **[AniList](https://anilist.co/)**, **[TMDB](https://www.themoviedb.org/)**, **[Shikimori](https://shikimori.one/)** and **[Bangumi](https://bgm.tv/)** — supported catalogue or metadata services.
- **[AniSkip](https://aniskip.com/)** — anime intro/outro timestamp data.
- **AniLight** — external source and caption resolution used by the online integration and offline subtitle downloader; availability depends on the service.
- Font and translation contributors, the HENkaku / Ensō teams, Vita homebrew community, and PS Vita / PS TV hardware testers.
- Development assistance: ChatGPT (OpenAI).

This product uses the TMDB API but is not endorsed or certified by TMDB.

Aniwatch's original source is distributed under the [MIT licence](LICENSE). Original copyright and licence notices must be retained. Third-party libraries, fonts, certificates and other assets remain subject to their respective licence terms; the MIT licence for Aniwatch does not replace those terms. This README provides attribution but does not replace required copyright notices, licence texts or other redistribution obligations. See the licence files accompanying the source and the relevant upstream projects. Retain the exact upstream notices for the VitaIPTV revision and its incorporated third-party code (including any LGPL components actually linked), and the licence files for redistributed fonts and other assets.

Aniwatch does not include anime or movie files. Use media and online services you have permission to access. Aniwatch is an unofficial homebrew application and is not affiliated with Sony Interactive Entertainment or the listed external services.
