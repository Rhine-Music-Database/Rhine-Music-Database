#!/bin/zsh
# Exercise a separate test bundle. Never ship the injected mock in the real app.
set -eu
cd "${0:A:h}"
root="$(mktemp -d /private/tmp/rhine-lab-check.XXXXXXXX)"
trap 'rm -rf -- "$root"' EXIT
app="$root/RhineLabTest.app"
ditto "../../../output/music-lab/Rhine Music Lab.app" "$app"
cat ui-check.mjs >> "$app/Contents/Resources/lab.mjs"
codesign --force --sign - "$app"
"$app/Contents/MacOS/RhineMusicLab" --self-test
print "WKWebView offline interaction checks passed"
