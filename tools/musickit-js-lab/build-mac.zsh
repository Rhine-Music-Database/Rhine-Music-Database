#!/bin/zsh
# Standalone build. Do not link the player, a plugin runtime or Apple's native MusicKit.
set -eu
cd "${0:A:h}"
app="${PWD:h:h}/output/music-lab/Rhine Music Lab.app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
xcrun clang -fobjc-arc -fblocks -O2 -Wall -Wextra -Werror -mmacosx-version-min=14.4 \
    -framework Cocoa -framework WebKit -framework Network mac/*.m \
    -o "$app/Contents/MacOS/RhineMusicLab"
cp mac/Info.plist "$app/Contents/"
cp web/{index.html,style.css,lab.mjs} ../../Qt/community/MusicKitJS/web/sdk.mjs "$app/Contents/Resources/"
# The loopback server exposes a flat, immutable set of resources.
sed 's|../../../Qt/community/MusicKitJS/web/sdk.mjs|./sdk.mjs|g' web/kit.mjs > "$app/Contents/Resources/kit.mjs"
codesign --force --sign - "$app"
codesign --verify --strict "$app"
print -r -- "$app"
