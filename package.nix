{ lib, stdenv, cmake, ninja, pkg-config, python3, nodejs, nodejs-slim, fetchNpmDeps,
  npmHooks, qt6, ffmpeg, fontconfig, makeDesktopItem, copyDesktopItems }:

let
  bridgeDeps = fetchNpmDeps {
    name = "rhine-music-bridge-npm-deps";
    src = ./MusicBridge;
    hash = "sha256-A32jIitgFwgUS2iSPErKl/WOHCaafdya8lIt09TOhr0=";
  };
in
stdenv.mkDerivation {
  pname = "rhine-music-database";
  version = "0.4.0-dev";

  src = lib.cleanSourceWith {
    src = ./.;
    filter = path: type:
      !(builtins.elem (baseNameOf path) [
        ".git" "node_modules" "output" "build" "result"
      ]);
  };

  npmDeps = fetchNpmDeps {
    name = "rhine-music-database-npm-deps";
    src = lib.fileset.toSource {
      root = ./.;
      fileset = lib.fileset.unions [ ./package.json ./package-lock.json ];
    };
    hash = "sha256-FhQS3SNK31NFf4UuVMXcaEbt6ZL4K/S9fi3/khPENJI=";
  };

  nativeBuildInputs = [
    cmake ninja pkg-config python3 nodejs
    npmHooks.npmConfigHook qt6.wrapQtAppsHook copyDesktopItems
  ];
  buildInputs = with qt6; [
    qtbase qtdeclarative qtshadertools qtmultimedia qtwayland qtsvg qtimageformats
  ];
  npmFlags = [ "--ignore-scripts" ];

  preConfigure = ''
    npm ci --prefix MusicBridge --cache ${bridgeDeps} --offline \
      --ignore-scripts --omit=dev --no-audit --no-fund
    python3 scripts/check-qt-project.py
    python3 scripts/export-assets.py
    python3 scripts/bake-archive-lighting.py
    cp Assets/fonts/* output/resources/
    node scripts/bundle-bridge.cjs MusicBridge output/bridge-build
    mkdir -p output/resources/MusicBridge
    cp MusicBridge/lyrics-source.json MusicBridge/LyricsKit-LICENSE output/resources/MusicBridge/
    tar -xOf ${nodejs-slim.src} node-v${nodejs.version}/LICENSE \
      > output/resources/MusicBridge/NODE-LICENSE
    ln -s ${nodejs}/bin/node output/resources/MusicBridge/node
    node scripts/package-resources.cjs output/native-resources
    rm output/native-resources/MusicBridge/node
    ln -s ${nodejs}/bin/node output/native-resources/MusicBridge/node
    cp -r output/bridge-build/MusicBridge/. output/resources/MusicBridge/
  '';

  cmakeFlags = [ "-DRHINE_ENABLE_FIDELITYFX=OFF" ];
  enableParallelBuilding = true;

  doCheck = true;
  checkPhase = ''
    runHook preCheck
    export HOME="$TMPDIR/rhine-test-home"
    export XDG_RUNTIME_DIR="$TMPDIR/rhine-runtime"
    mkdir -p "$HOME" "$XDG_RUNTIME_DIR"
    chmod 700 "$XDG_RUNTIME_DIR"
    export QT_QPA_PLATFORM=offscreen
    export FONTCONFIG_FILE=${fontconfig.out}/etc/fonts/fonts.conf
    export QT_PLUGIN_PATH="${qt6.qtbase}/${qt6.qtbase.qtPluginPrefix}:${qt6.qtmultimedia}/${qt6.qtbase.qtPluginPrefix}"
    export QML2_IMPORT_PATH="${qt6.qtdeclarative}/${qt6.qtbase.qtQmlPrefix}:${qt6.qtmultimedia}/${qt6.qtbase.qtQmlPrefix}"
    ctest --output-on-failure --timeout 120 \
      -R '^qt_(offline|playback_queue_regression)$'
    node ../scripts/check-packaged-core.cjs ../output/native-resources/MusicBridge
    node ../Qt/tests/local-lyrics.cjs ../output/native-resources/MusicBridge
    runHook postCheck
  '';

  postInstall = ''
    # Vendored libraries are linked statically; their development files are not needed.
    rm -rf "$out/include" "$out/lib/cmake" "$out/lib/pkgconfig" "$out/share/utf8cpp"
    rm -f "$out/bin/taglib-config" "$out/lib/libtag.a"
    resources="$out/share/rhine-music-database"
    mkdir -p "$resources/third-party/taglib" "$resources/third-party/utfcpp" \
      "$resources/third-party/FFmpeg" "$out/lib"
    cp -r ../output/native-resources/. "$resources/"
    install -Dm644 ../LICENSE "$resources/LICENSE"
    install -Dm644 ../vendor/qrcodegen/qrcodegen.hpp "$resources/qrcodegen-LICENSE.hpp"
    cp -r ../licenses/Qt "$resources/Qt-Licenses"
    cp -r ../licenses/FFmpeg/. "$resources/third-party/FFmpeg/"
    install -Dm644 ../vendor/ffmpeg/source.json \
      "$resources/third-party/FFmpeg/source.json"
    install -Dm644 ../vendor/taglib/COPYING.LGPL ../vendor/taglib/COPYING.MPL \
      ../vendor/taglib/source.json -t "$resources/third-party/taglib"
    install -Dm644 ../vendor/utfcpp/LICENSE ../vendor/utfcpp/source.json \
      -t "$resources/third-party/utfcpp"
    ln -s ${lib.getLib ffmpeg}/lib/libswresample.so.* "$out/lib/"
    ln -s ${lib.getLib ffmpeg}/lib/libavutil.so.* "$out/lib/"
    for size in 16 32 64 128 256 512 1024; do
      install -Dm644 "../Assets/icons/icon-$size.png" \
        "$out/share/icons/hicolor/''${size}x''${size}/apps/rhine-music-database.png"
    done
    install -Dm644 ../Resources/rhine-plugin.xml "$out/share/mime/packages/rhine-plugin.xml"
  '';
  preFixup = ''
    qtWrapperArgs+=(--set-default RHINE_RESOURCES "$out/share/rhine-music-database")
  '';

  desktopItems = [ (makeDesktopItem {
    name = "rhine-music-database";
    desktopName = "RHINE MUSIC DATABASE";
    genericName = "Music Library";
    comment = "Rhine Lab inspired desktop music player";
    exec = "RhineMusicDatabase --import-plugin %F";
    icon = "rhine-music-database";
    terminal = false;
    mimeTypes = [ "application/x-rhineplugin" ];
    categories = [ "AudioVideo" "Audio" "Player" ];
    startupWMClass = "RhineMusicDatabase";
    extraConfig = {
      "Comment[zh_CN]" = "原生音乐资料库";
    };
  }) ];

  meta = {
    description = "Rhine Lab inspired desktop music player";
    homepage = "https://github.com/Rhine-Music-Database/Rhine-Music-Database";
    license = with lib.licenses; [ mit mpl11 lgpl21Only mpl20 boost ofl unfree ];
    mainProgram = "RhineMusicDatabase";
    platforms = [ "x86_64-linux" ];
  };
}
