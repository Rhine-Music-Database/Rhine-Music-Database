# RHINE MUSIC DATABASE

[简体中文](README.md) · **English**

**A music panel inspired by the Rhine Lab terminal**

An unofficial recreation of the terminal interface from the *Arknights* special video *"Rhine Lab: Access"*.

The current primary release target is **Android Flutter entry + Flutter LiteMode + native Qt FullMode**, supporting Android 9 (API 28) and newer on `arm64-v8a` only. Flutter `EntryActivity` handles mode selection: FullMode hands the window, 3D scene, playback, and plugin runtime to a separate `QtActivityBase` Activity, while LiteMode stays in Flutter. Both modes share the same application process, plugin directory, credentials, and cache contracts.

This working tree also contains a **Linux x86_64 Flutter bundle** target: LiteMode runs inside Flutter, while FullMode hands off to the bundled Qt desktop host and its separate playback service. Qt desktop/iOS source and platform configuration are still kept for the shared native layer, but they are not part of the current Android release path. Upstream commands such as `npm run build` and `npm run build:ios` are not exposed by this repository.

Rhine Music Database provides plugin-based multi-source search, account sign-in, playback, synchronized lyrics, comments, local music, associated music videos, and system media controls.

By default it supports **Monster Siren Records** (official website source) and **Local Music** (enabled on desktop/Linux targets and disabled by the Android capability matrix). Third-party sources can be installed, enabled, disabled, updated, or rolled back through the Plugin Marketplace.

**Audio quality and playback depend on your account permissions; this project does not provide music downloads.**

[Quick Start](#quick-start) · [Features](#features) · [Architecture](#architecture) · [Building from Source](#building-from-source) · [Android Guide](docs/ANDROID.md) · [Linux Guide](docs/LINUX.md)

## Quick Start

Android packages are published through [GitHub Releases](https://github.com/Rhine-Music-Database/Rhine-Music-Database/releases). Source build artifacts:

```text
build/app/outputs/flutter-apk/app-arm64-v8a-release.apk
build/app/outputs/flutter-apk/app-arm64-v8a-debug.apk
```

The APK contains `arm64-v8a` only. Debug builds use Android's debug signing key. Release builds are signed only when complete signing material is supplied; they never silently fall back to the debug key. Upgrades must use the same signing identity.

Linux Flutter bundle artifacts:

```text
build/linux/x64/release/bundle/
build/linux/x64/debug/bundle/
```

Full builds also produce installable packages by default:

```text
build/linux/x64/release/packages/*.deb
build/linux/x64/release/packages/*.pkg.tar.zst
```

See [Android Build and Platform Guide](docs/ANDROID.md) and [Linux Desktop (Flutter)](docs/LINUX.md) for build and runtime details.

## Features

Checked items are implemented in the current source tree. Unchecked items are not implemented and do not imply a commitment.

### Music Providers and Plugins

- [x] Search and pagination for songs, albums, playlists, and artists
- [x] Paginated artist tracks and released albums
- [x] QR code, SMS verification, and plugin-declared login methods
- [x] Like songs and favorite playlists, albums, and artists
- [x] Create, rename, and delete your own playlists
- [x] Add songs to or remove songs from playlists
- [x] Recommendations, charts, new albums, and categorized playlists
- [x] In-panel playback and official-client entry points declared by plugins
- [x] Playback lifecycle and listening-duration reporting
- [x] Synchronized lyrics, line scrolling, comments, and associated MVs
- [x] Plugin install, enable/disable, update, rollback, and live reload
- [x] Official/third-party source distinction with install receipts
- [x] Guarded Node module loading for high-risk built-ins, native addons, and path escapes
- [ ] Cloud drive and radio

See [Plugin System](docs/插件系统.md) and the [MusicBridge Plugin SDK](MusicBridge/plugins/sdk/README.md).

### Action Mode (Flutter LiteMode)

- [x] Flick Rust/Oboe audio path on Android and Flick Rust/CPAL on Linux
- [x] EQ, AutoEQ, dynamics, FX, convolution IR, extended gain, and anti-clipping
- [x] Android USB DAC (UAC2) passthrough, format policies, native DSD, bit-perfect, and hot-plug recovery
- [x] Live output sample rate, bit depth, channels, and bitrate display
- [x] Song detail, lyrics, comments, queue drag reordering, and associated MVs
- [x] Plugin login and platform settings share the same account/plugin directories as FullMode
- [x] Listening-duration reporting follows real playback and never breaks playback on failure
- [x] Play, pause, skip, seek, volume, repeat, and shuffle
- [x] Lyrics shortcut, current-track lyrics page, click-to-seek, calibration, and offline cache
- [x] Search/playback history, light/dark/system theme, and reduced motion
- [x] Artist/album grouping of loaded results
- [x] Multi-provider selection with isolated accounts, requests, and caches
- [x] Shared keyboard bindings across desktop, external keyboards, and remotes
- [x] Linux GStreamer MV playback and MPRIS media controls
- [x] Built-in CLI Agent terminal platform and MCP bridge, see [CLI Platform](docs/CLI.md)

### Stationed Mode (Native Qt FullMode)
- [x] 3D jewel case, disc, and library animations
- [x] Native fullscreen and windowed mode switching
- [x] On Windows, press `F11` in the main window to toggle fullscreen. In portrait fullscreen, **Exit Fullscreen** remains visible in the top-right corner; in landscape fullscreen, move the cursor to the top edge to reveal it.
- [x] On Windows, press `Esc` in fullscreen to exit fullscreen; holding it down will not continue navigating back to the previous page. Input fields, dialogs, viewers, and the library overview handle `Esc` first.
- [x] On multi-monitor Windows setups, clicking **Switch Display** preserves the window mode and remembers the target monitor. You can also drag the empty area at the top of fullscreen mode to restore and move the window.
- [x] Group and browse loaded results by artist or album
- [x] Direct multi-source plugin selection with isolated accounts, requests, and caches
- [x] Play, pause, track skipping, seek bar, and volume controls
- [x] Playback bar lyrics shortcut, current track lyrics view, click-to-seek on lyrics, per-track timing offset calibration, and offline lyrics cache
- [x] Playback queue, removing upcoming tracks, repeat, and shuffle modes
- [x] Search history, playback history, and local preference persistence
- [x] Light mode, dark mode, follow system, and reduced motion
- [x] Audio quality selection and preview indicators
- [x] Windows taskbar track info, album artwork, and thumbnail playback controls
- [x] macOS system media keys
- [x] Builds and packaging for macOS Apple Silicon, Linux x86_64, and Windows x64
- [x] Auto-play for associated song MVs (desktop)

- [x] First-run onboarding, platform install/login flow, and privacy page
- [x] Native 3D library, jewel cases, discs, and animated scene
- [x] Responsive HUD for portrait, landscape, and resizable desktop windows
- [x] Queue, lyrics, comments, discover, search, library, playlist management, and settings
- [x] Direct multi-provider selection with isolated accounts, caches, and credentials
- [x] Marketplace confirmation, official/third-party origin labels, and recoverable install transactions
- [x] Android Qt Multimedia system MediaPlayer plus `RhineMediaService` MediaSession, notifications, and audio focus
- [x] Linux Qt playback service, desktop tray, MPRIS, window, and fullscreen controls
- [x] Qt desktop target retains local-music indexing, tag grouping, heart favorites and liked lists, lyrics/cover fallback, and ignore rules
- [ ] Local music and official-client delivery on Android (disabled by the mobile capability matrix)

### Platform Integration

- [x] Android 9 (API 28) and newer, `arm64-v8a` only
- [x] Android plugin package import and sandboxed install transaction
- [x] Android foreground media notification, lock screen, headset, and Bluetooth controls
- [x] Linux x86_64 Flutter bundle with Qt FullMode staging, Qt playback service, and relocatable runtime
- [x] Linux XDG data/cache paths, `xdg-open`, and cover export to Pictures
- [x] Windows/macOS/iOS Qt native source and platform configuration retained in the shared tree (not the current Android release path; see [Architecture](docs/ARCHITECTURE.md))

The retained Qt native layer also carries upstream Windows/macOS/iOS capabilities, including Apple playback-page DSP (EQ, preamp, headphone crossfeed, spatial effects, dynamics, and limiter; off by default and applied on the next loaded track), Windows wallpaper/taskbar/fullscreen and WASAPI DSP, plus macOS/iOS Metal rendering and AVPlayer playback. These remain separate from the mobile capability matrix and do not imply that the Android release package exposes the same features.

## Architecture

```text
Flutter entry (lib/main.dart / lib/android_entrypoints.dart)
  ├─ Stationed Mode (FullMode)
  │    ├─ Android: EntryActivity → separate QtActivityBase; Qt owns window, 3D, playback, HUD, plugins
  │    └─ Linux:   PlatformEntryApp → LinuxModeHost → bundle/bin/rhine-fullmode
  │                   → RhineMusicDatabase + RhinePlaybackService
  └─ Action Mode (LiteMode)
       └─ Separate Flutter Activity / in-process LiteApp
            → Flick Rust audio + Flutter UI + embedded Node plugin bridge
```

- **Flutter entry:** `lib/entry/` handles mode selection, persistence, and launch handoff; `lib/lite/` is Action Mode.
- **Qt FullMode:** Android uses `MainActivity : QtActivityBase`; Linux uses the bundled Qt desktop host. Neither is hosted by Flutter business pages or a production PlatformView.
- **Retained embedding contracts:** `lib/basic/`, `lib/platform/qt_platform_view.dart`, `QtPlatformViewHost.kt`, MethodChannels, and their tests remain for the existing host contract and embedded path. The current production entry does not mount FullMode into a Flutter PlatformView.
- **Node bridge:** Android starts Node in-process through `libnode.so`; Linux LiteMode uses a bundled Node or `node` on `PATH`, authenticated by a loopback token handshake. Business and control Workers are separate.
- **Shared data contract:** Plugin directories, credentials, caches, and sessions stay aligned across FullMode and LiteMode. Android uses the app sandbox; Linux follows XDG directories.

## Building from Source

### Common Requirements

- Flutter 3.50.x / Dart 3.14.x; CI pins Flutter `3.50.4`
- Node.js and npm; run `npm ci`
- Python 3, CMake 3.24+, and Ninja
- Qt 6.12.1 for the relevant Android or Linux target

Android also needs Android SDK, NDK r27+, Rust with the `aarch64-linux-android` target, and the Flick, Qt, and media-kit submodules. Linux also needs GTK 3, GStreamer 1.x, stable Rust, and the Qt desktop dependencies listed in [docs/LINUX.md](docs/LINUX.md).

### Android

```sh
git submodule update --init --depth 1 third_party/qt third_party/Flick third_party/media-kit
npm ci
npm run build:qt:android -- --check
# If no Qt Android kit exists locally: npm run build:qt:android
npm run build:flutter:android
# Debug build: npm run build:flutter:android -- --debug
```

Always use `npm run build:flutter:android` for official Android artifacts. A bare `flutter build apk` skips resource preparation, Qt staging, Flick patches, ABI splitting, and version-code verification. Gradle also enforces complete Qt staging and the dual entry points in `lib/android_entrypoints.dart`.

For physical-device verification, data-preserving installs, mode switching, UI driving, and diagnostics, see the updatable project skill [Android Device Debug](.agents/skills/rhine-device-debug/SKILL.md) and [docs/ANDROID.md](docs/ANDROID.md).

#### Release Signing

Gradle reads release signing material in this order:

1. Gradle property `-PrhineSigningProperties=<file>`
2. Environment variable `RHINE_ANDROID_SIGNING_PROPERTIES=<file>`
3. `android/keystore.properties`

The file must define `storeFile`, `storePassword`, `keyAlias`, and `keyPassword`. A relative `storeFile` is resolved from the properties file directory. Missing or incomplete material produces an unsigned release artifact; never commit keys or passwords.

### Linux x86_64

```sh
git submodule update --init --depth 1 third_party/Flick
npm ci
flutter pub get
npm run build:flutter:linux -- --no-pub
# Debug build: npm run build:flutter:linux -- --debug --no-pub
```

Use `npm run build:flutter:linux`: it prepares resources, applies and restores `patches/flick/*.patch`, stages Qt FullMode, the Qt playback service, and MusicBridge, and by default builds Debian `.deb` and Arch Linux pacman `.pkg.tar.zst` packages (`--no-package` skips them; `npm run package:linux` repackages an existing complete bundle). A bare `flutter build linux` can produce a bundle without Qt FullMode or with mismatched Flick FFI symbols. `RHINE_QT_ROOT` / `QT_ROOT` selects the Qt kit; `RHINE_NODE_BINARY` bundles a standalone Node at build time, while `RHINE_NODE_EXECUTABLE` overrides it at runtime.

### Checks and Regressions

```sh
npm run lint
npm run format:check
npm run check:contract-freeze
npm run check:provider-literals
python3 scripts/check-qt-project.py
node --test scripts/test-plugin-registry.cjs scripts/test-plugin-package.cjs scripts/test-ios-bridge-plugin.cjs
node --test scripts/test-cli-terminal.cjs scripts/test-flick-patches.cjs
flutter test test/entry/platform_entry_test.dart -r expanded
```

Run `git diff --check` for whitespace errors. Before changing HUD, layout, audio, or platform behavior, check the relevant frozen contract under [docs/flutter-migration/contracts/](docs/flutter-migration/contracts/).

## Data and Privacy

Search, metadata, QR login, and personal-library requests go to APIs and image domains declared by installed music-source plugins. Raw authentication records are handled by the host and Node bridge and stay out of ordinary logs; Android stores them in the app sandbox platform credential interface, while Linux follows XDG data directories.

Sessions, plugins, search history, and playback history live in the app-private directory or XDG data root. Clearing caches does not remove themes, accounts, plugin installation records, `plugin-data`, or user-saved data. Flutter diagnostic initialization is in `lib/core/diagnostics/flutter_bootstrap.dart`; the consent gate/page modules remain in `lib/app/consent_gate.dart` and `lib/ui/pages/consent_page.dart`. Android diagnostic and cache paths are part of the platform-isolation contract.

When using the external playlist import feature in the iOS App Store build, only the public playlist link or share text pasted by the user is sent directly to the third-party public resolution service `playlistout-api.lengxiqwq.com` (provided by the open-source project [Playlist Out](https://github.com/LengxiQwQ/playlistout)), without attaching Apple credentials or source-platform account data.

Signing in is optional. The app does not read login data from browsers or official clients.

## Star History

<a href="https://www.star-history.com/?repos=rhine-music-database%2Frhine-music-database%2Crhine-music-database%2Frhine-music-database-flutter&type=date&legend=top-left">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/chart?repos=rhine-music-database/rhine-music-database,rhine-music-database/rhine-music-database-flutter&type=date&theme=dark&legend=top-left" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/chart?repos=rhine-music-database/rhine-music-database,rhine-music-database/rhine-music-database-flutter&type=date&legend=top-left" />
   <img alt="Star History Chart" src="https://api.star-history.com/chart?repos=rhine-music-database/rhine-music-database,rhine-music-database/rhine-music-database-flutter&type=date&legend=top-left" />
 </picture>
</a>

## References

- **[LBEILC / RhineLabUI](https://github.com/LBEILC/RhineLabUI)**: Special thanks to the original authors of the UI, models, and scene; copyright notices are preserved with this project.
- **[LyricsX](https://github.com/MxIris-LyricsX-Project/LyricsX)**: Reference for layered lyrics fetching, parsing, and display.
- **[LyricsKit](https://github.com/MxIris-LyricsX-Project/LyricsKit)**: Ported LRC, YRC, and KRC parsers; `MusicBridge/lyrics-format.cjs` is separately licensed under MPL-2.0, with its pinned version and license bundled.
- **[Lyrimuse](https://github.com/Yudaotor/lyrimuse)**: Reference for unified timelines, lyric synchronization, and recording-version matching.
- **[Playlist Out](https://github.com/LengxiQwQ/playlistout)**: Public playlist resolution service used by the iOS App Store build to import external playlist share links.

## Disclaimer and License

AI assistance was used extensively during development, and subtle issues may remain. Please report problems through GitHub Issues.

This project's own source is licensed under the [MIT + NO CLAUDE License (MITNC-1.0)](LICENSE), a source-available license that is not an OSI open-source license. Original authors' copyright notices are retained. Third-party fonts, Qt, Flutter, Node.js, and other dependencies remain under their respective licenses; bundled license information is recorded in [NOTICE](NOTICE).

*Arknights*, Rhine Lab, and their names, logos, and original visual designs belong to their respective rights holders. This is an unofficial derivative project; the MITNC-1.0 License does not replace third-party content authorization.
