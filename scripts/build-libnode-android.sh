#!/usr/bin/env bash
# 从固定 nodejs-mobile 源码构建 Android arm64-v8a 的 16 KB 页对齐 libnode.so。
#
# nodejs-mobile v18.20.4 的官方 Android 预编译包只有 4 KB LOAD 对齐；上游把
# 修复放在 main（PR #154）：使用 NDK r24 与
#   LDFLAGS=-Wl,-z,max-page-size=16384 ./android-configure <ndk> 24 arm64
# 重新编译。本脚本复现这条受支持路径，写成 npm run build:libnode:android。
#
# 默认输出：
#   output/native/arm64-v8a/libnode.so
#   output/native/libnode-build.json（产物 SHA/大小/source commit/链接参数）
#
# 可用环境变量：
#   RHINE_LIBNODE_NDK       NDK r24 根目录（默认自动查找 24.0.8215888）
#   RHINE_LIBNODE_PYTHON    Python 3.11 可执行文件
#   RHINE_NODE_SOURCE_CACHE 源码与压缩包缓存目录
#   RHINE_LIBNODE_JOBS      make 并行数（默认 4）
#   RHINE_LIBNODE_FORCE=1   忽略现有产物并重编（也可传 --force）
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
COMMIT=d9552e0e01ed5bdbe12a31d1ce6c0877a4f39580
TARBALL_SHA256=e27d6aad2551b47d81fff65fa7027358435fd7a9761869a302baabf4b84b2983
NDK_REVISION=24.0.8215888
NDK_ARCHIVE_SHA256=caac638f060347c9aae994e718ba00bb18413498d8e0ad4e12e1482964032997
URL="https://codeload.github.com/nodejs-mobile/nodejs-mobile/tar.gz/$COMMIT"
LDFLAGS_16KB="-Wl,-z,max-page-size=16384"
CACHE="${RHINE_NODE_SOURCE_CACHE:-$ROOT/output/dependencies/nodejs-mobile-src}"
OUT_DIR="$ROOT/output/native/arm64-v8a"
PROVENANCE="$ROOT/output/native/libnode-build.json"
FORCE="${RHINE_LIBNODE_FORCE:-0}"
JOBS="${RHINE_LIBNODE_JOBS:-4}"
PYTHON="${RHINE_LIBNODE_PYTHON:-${RHINE_PYTHON:-}}"
CHECKER="$ROOT/scripts/check-android-16kb.py"
CUSTOM_OUTPUT=0

log() { printf '[build-libnode] %s\n' "$*"; }
die() { printf '[build-libnode] ERROR: %s\n' "$*" >&2; exit 1; }

for arg in "$@"; do
    case "$arg" in
        --force) FORCE=1 ;;
        -*) die "未知参数: $arg" ;;
        *)
            OUT_DIR="$arg"
            CUSTOM_OUTPUT=1
            ;;
    esac
done
if [[ "$CUSTOM_OUTPUT" = 1 ]]; then
    PROVENANCE="$OUT_DIR/libnode-build.json"
fi

[[ "$JOBS" =~ ^[1-9][0-9]*$ ]] || die "RHINE_LIBNODE_JOBS 必须是正整数：$JOBS"
command -v sha256sum >/dev/null || die "缺少 sha256sum"
command -v curl >/dev/null || die "缺少 curl"
command -v tar >/dev/null || die "缺少 tar"
command -v make >/dev/null || die "缺少 make"

if [[ -z "$PYTHON" ]]; then
    PYTHON="$(command -v python3.11 || true)"
fi
[[ -n "$PYTHON" && -x "$PYTHON" ]] \
    || die "找不到 Python 3.11；先安装并设置 RHINE_LIBNODE_PYTHON"
"$PYTHON" -c 'import sys; assert sys.version_info[:2] == (3, 11)' \
    || die "$PYTHON 不是 Python 3.11（nodejs-mobile 18 的 android-configure 需要 3.11）"

LIB="$OUT_DIR/libnode.so"

provenance_matches() {
    local expected="${PROVENANCE:-}"
    [[ -n "$expected" && -f "$LIB" && -f "$expected" ]] || return 1
    "$PYTHON" "$CHECKER" "$LIB" >/dev/null 2>&1 || return 1
    "$PYTHON" - "$LIB" "$expected" "$COMMIT" "$LDFLAGS_16KB" "$ROOT" <<'PY' >/dev/null 2>&1
import hashlib
import json
import pathlib
import sys

lib = pathlib.Path(sys.argv[1])
root = lib.resolve().parent.parent.parent
provenance = json.loads(pathlib.Path(sys.argv[2]).read_text(encoding="utf-8"))
expected_commit = sys.argv[3]
expected_ldflags = sys.argv[4]
data = lib.read_bytes()
digest = hashlib.sha256(data).hexdigest()
declared_path = provenance.get("artifact", {}).get("path")
declared_artifact = (
    (pathlib.Path(sys.argv[5]) / declared_path).resolve() if declared_path else None
)
ok = (
    provenance.get("format") == 1
    and provenance.get("abi") == "arm64-v8a"
    and provenance.get("source", {}).get("commit") == expected_commit
    and provenance.get("build", {}).get("ldflags") == expected_ldflags
    and provenance.get("artifact", {}).get("sha256") == digest
    and provenance.get("artifact", {}).get("bytes") == len(data)
    and declared_artifact == lib.resolve()
)
raise SystemExit(0 if ok else 1)
PY
}

if [[ "$FORCE" != 1 ]] && provenance_matches; then
    log "已存在可用的 16 KB libnode.so，跳过（--force 可重编）：$LIB"
    exit 0
fi

find_ndk() {
    local candidate
    for candidate in \
        "${RHINE_LIBNODE_NDK:-}" \
        "${ANDROID_NDK_HOME:-}" \
        "${ANDROID_NDK_ROOT:-}" \
        "${ANDROID_SDK_ROOT:-}/ndk/$NDK_REVISION" \
        "${ANDROID_HOME:-}/ndk/$NDK_REVISION" \
        "$HOME/Android/Sdk/ndk/$NDK_REVISION" \
        "/opt/android-sdk/ndk/$NDK_REVISION" \
        "$HOME/.local/ndk/r24"; do
        [[ -n "$candidate" && -f "$candidate/source.properties" ]] || continue
        if grep -q "^Pkg.Revision = $NDK_REVISION$" "$candidate/source.properties"; then
            (cd "$candidate" && pwd)
            return 0
        fi
    done
    return 1
}

NDK="$(find_ndk || true)"
[[ -n "$NDK" ]] \
    || die "找不到 NDK r24（Pkg.Revision = $NDK_REVISION）；设置 RHINE_LIBNODE_NDK"
TOOLCHAIN="$NDK/toolchains/llvm/prebuilt/linux-x86_64"
[[ -x "$TOOLCHAIN/bin/aarch64-linux-android26-clang" || -x "$TOOLCHAIN/bin/aarch64-linux-android24-clang" ]] \
    || die "NDK 缺少 Android arm64 clang 工具链：$TOOLCHAIN"

# android-configure 的 shebang 是 python3；把 PATH 固定到 3.11，避免系统
# python3.12+ 因 distutils 缺失而失败。
PY_BIN="$CACHE/python-bin"
mkdir -p "$PY_BIN"
ln -sf "$PYTHON" "$PY_BIN/python3"
ln -sf "$PYTHON" "$PY_BIN/python"
ln -sf "$PYTHON" "$PY_BIN/python3.11"
ln -sf "$PYTHON" "$PY_BIN/python3.12"
export PATH="$PY_BIN:$(dirname "$PYTHON"):$PATH"
command -v python3 | grep -q "^$PY_BIN/" || die "Python 3.11 PATH 垫片未生效"
log "python: $("$PYTHON" --version 2>&1)"

mkdir -p "$CACHE"
TARBALL="$CACHE/nodejs-mobile-$COMMIT.tar.gz"
SRC="$CACHE/nodejs-mobile-$COMMIT"

if [[ ! -f "$TARBALL" ]]; then
    log "下载 $URL"
    curl -fL --retry 3 --retry-all-errors --max-time 1800 -o "$TARBALL.tmp" "$URL"
    mv "$TARBALL.tmp" "$TARBALL"
fi
ACTUAL_SHA="$(sha256sum "$TARBALL" | awk '{print $1}')"
[[ "$ACTUAL_SHA" = "$TARBALL_SHA256" ]] \
    || die "源码包 sha256 不符：期望 $TARBALL_SHA256，实际 $ACTUAL_SHA"

if [[ ! -f "$SRC/.rhine-source-commit" ]]; then
    log "解压源码到 $SRC"
    rm -rf "$SRC" "$SRC.extract"
    mkdir -p "$SRC.extract"
    tar -xzf "$TARBALL" -C "$SRC.extract" --strip-components=1
    [[ -f "$SRC.extract/android-configure" ]] || die "源码包结构异常（缺 android-configure）"
    mv "$SRC.extract" "$SRC"
    printf '%s\n' "$COMMIT" > "$SRC/.rhine-source-commit"
fi
[[ "$(cat "$SRC/.rhine-source-commit")" = "$COMMIT" ]] \
    || die "源码缓存 commit 标记不符：$SRC"

BUILD_MARKER="$SRC/.rhine-libnode-build"
BUILD_ID="$NDK_REVISION|24|arm64|$LDFLAGS_16KB"
if [[ -f "$BUILD_MARKER" && "$(cat "$BUILD_MARKER")" != "$BUILD_ID" ]]; then
    log "构建参数变化，清理旧 out/ 后重编"
    rm -rf "$SRC/out"
fi

export ANDROID_NDK_HOME="$NDK"
export ANDROID_NDK_ROOT="$NDK"
export LDFLAGS="$LDFLAGS_16KB"

log "配置: ./android-configure $NDK 24 arm64 (LDFLAGS=$LDFLAGS_16KB)"
( cd "$SRC" && ./android-configure "$NDK" 24 arm64 )

# 链接参数不进对象文件 mtime；先删旧 .so，保证 make 必定用当前 LDFLAGS 重链。
rm -f \
    "$SRC/out/Release/lib.target/libnode.so" \
    "$SRC/out/Release/obj.target/libnode.so"
log "编译: make -j$JOBS"
( cd "$SRC" && make -j"$JOBS" )
printf '%s\n' "$BUILD_ID" > "$BUILD_MARKER"

BUILT=""
for candidate in \
    "$SRC/out/Release/lib.target/libnode.so" \
    "$SRC/out/Release/obj.target/libnode.so"; do
    if [[ -f "$candidate" ]]; then
        BUILT="$candidate"
        break
    fi
done
[[ -n "$BUILT" ]] || die "编译结束但找不到 libnode.so"

mkdir -p "$OUT_DIR" "$(dirname "$PROVENANCE")"
TMP_LIB="$LIB.tmp"
cp "$BUILT" "$TMP_LIB"
chmod 0644 "$TMP_LIB"
mv "$TMP_LIB" "$LIB"

LIB_SHA="$(sha256sum "$LIB" | awk '{print $1}')"
LIB_BYTES="$(stat -c %s "$LIB")"
LIB_RELATIVE="${LIB#"$ROOT"/}"
log "libnode.so: $LIB ($LIB_BYTES bytes, sha256=$LIB_SHA)"
log "16 KB ELF 检查: scripts/check-android-16kb.py"
"$PYTHON" "$CHECKER" "$LIB" >/dev/null

READELF=""
for candidate in \
    "$TOOLCHAIN/bin/llvm-readelf" \
    "$TOOLCHAIN/bin/llvm-readobj" \
    "$(command -v llvm-readelf || true)" \
    "$(command -v readelf || true)"; do
    if [[ -n "$candidate" && -x "$candidate" ]]; then
        READELF="$candidate"
        break
    fi
done
[[ -n "$READELF" ]] || die "找不到 llvm-readelf/readelf"
START_SYMBOL_COUNT="$("$READELF" -Ws "$LIB" | grep -c '_ZN4node5StartEiPPc' || true)"
[[ "$START_SYMBOL_COUNT" -ge 1 ]] \
    || die "libnode.so 缺 node::Start(int,char**) 导出符号"
LOAD_ALIGNS="$("$READELF" -lW "$LIB" | awk '$1 == "LOAD" {print $NF}' | sort -u | paste -sd, -)"
HOST_CC="$(gcc --version | sed -n '1p')"
PY_VERSION="$("$PYTHON" --version 2>&1)"

cat > "$PROVENANCE.tmp" <<JSON
{
  "format": 1,
  "abi": "arm64-v8a",
  "name": "Rhine NodeHost arm64 runtime (source-built, 16 KB page compatible)",
  "license": "licenses/nodejs-mobile/LICENSE",
  "source": {
    "repository": "https://github.com/nodejs-mobile/nodejs-mobile",
    "commit": "$COMMIT",
    "nodeVersion": "18.20.4",
    "archive": "$URL",
    "archiveSha256": "$TARBALL_SHA256",
    "upstreamFix": "nodejs-mobile PR #154: LDFLAGS=-Wl,-z,max-page-size=16384 with NDK r24"
  },
  "toolchain": {
    "ndk": "$NDK",
    "ndkRevision": "$NDK_REVISION",
    "ndkArchiveSha256": "$NDK_ARCHIVE_SHA256",
    "python": "$PY_VERSION",
    "hostCc": "$HOST_CC"
  },
  "build": {
    "script": "scripts/build-libnode-android.sh",
    "command": "./android-configure <ndk> 24 arm64 && make -j$JOBS",
    "ldflags": "$LDFLAGS_16KB",
    "jobs": $JOBS,
    "builtAt": "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
  },
  "artifact": {
    "path": "$LIB_RELATIVE",
    "sha256": "$LIB_SHA",
    "bytes": $LIB_BYTES,
    "elfLoadAligns": "$LOAD_ALIGNS",
    "nodeStartSymbol": true
  }
}
JSON
"$PYTHON" -m json.tool "$PROVENANCE.tmp" >/dev/null
mv "$PROVENANCE.tmp" "$PROVENANCE"
log "来源记录: $PROVENANCE"
log "完成：$LIB"
