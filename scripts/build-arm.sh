#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
NDK_DIR="${WEBOS_NDK:-/home/antigravity/.local/webos-ndk}"
CC="$NDK_DIR/bin/arm-webos-linux-gnueabi-gcc"
READELF="$NDK_DIR/bin/arm-webos-linux-gnueabi-readelf"
STRIP="$NDK_DIR/bin/arm-webos-linux-gnueabi-strip"
SYSROOT="$NDK_DIR/arm-webos-linux-gnueabi/sysroot"

if [ ! -x "$CC" ]; then
  echo "Error: webOS ARM NDK compiler not found at $CC" >&2
  exit 1
fi

BUILD_DIR="$ROOT_DIR/build/arm"
STAGE_DIR="$ROOT_DIR/build/stage"
DIST_DIR="$ROOT_DIR/dist"
rm -rf "$BUILD_DIR" "$STAGE_DIR"
mkdir -p "$BUILD_DIR" "$STAGE_DIR/assets" "$DIST_DIR"

APP_VER="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' "$ROOT_DIR/appinfo.json")"
echo "==> Cross-compiling Cinemana C v${APP_VER} (Console Mode) for LG webOS 5.6 (ARMv7 softfp + NEON)..."
"$CC" \
  -std=gnu11 -O2 \
  -march=armv7-a -mfpu=neon -mfloat-abi=softfp \
  -ffunction-sections -fdata-sections -flto \
  -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
  -DCINEMANA_WEBOS \
  -DCINEMANA_VERSION="\"$APP_VER\"" \
  -I"$SYSROOT/usr/include" \
  -I"$SYSROOT/usr/include/SDL2" \
  -I"$ROOT_DIR/src" \
  -I"$ROOT_DIR/third_party" \
  "$ROOT_DIR/src/main.c" \
  "$ROOT_DIR/src/util.c" \
  "$ROOT_DIR/src/http.c" \
  "$ROOT_DIR/src/progress.c" \
  "$ROOT_DIR/src/settings.c" \
  "$ROOT_DIR/src/arabic.c" \
  "$ROOT_DIR/src/text.c" \
  "$ROOT_DIR/src/subtitles.c" \
  "$ROOT_DIR/src/player_ui.c" \
  "$ROOT_DIR/src/home_ui.c" \
  "$ROOT_DIR/src/ui_fx.c" \
  "$ROOT_DIR/src/catalog.c" \
  "$ROOT_DIR/src/search_fuzzy.c" \
  "$ROOT_DIR/src/video_webos.c" \
  "$ROOT_DIR/src/poster_cache.c" \
  "$ROOT_DIR/src/api.c" \
  "$ROOT_DIR/third_party/cJSON.c" \
  -o "$BUILD_DIR/cinemana-native" \
  -L"$SYSROOT/usr/lib" \
  -Wl,--gc-sections -Wl,--as-needed \
  -lSDL2 -ldl -lpthread -lm -static-libgcc

"$STRIP" --strip-unneeded "$BUILD_DIR/cinemana-native"
chmod 755 "$BUILD_DIR/cinemana-native"

echo "==> Verifying ELF architecture & DT_NEEDED dependencies:"
file "$BUILD_DIR/cinemana-native"
"$READELF" -d "$BUILD_DIR/cinemana-native" | grep NEEDED
echo "==> Checking max GLIBC symbol version required (webOS 5.6 ceiling: 2.28):"
GLIBC_VERS="$("$READELF" -V "$BUILD_DIR/cinemana-native" | grep -oE 'GLIBC_[0-9]+\.[0-9]+(\.[0-9]+)?' | sort -Vu || true)"
echo "$GLIBC_VERS"
MAX_GLIBC_CEILING="2.28"
MAX_GLIBC_REQ="$(printf '%s\n' "$GLIBC_VERS" | sed 's/^GLIBC_//' | tail -n 1)"
if [ -n "$MAX_GLIBC_REQ" ]; then
  HIGHEST="$(printf '%s\n%s\n' "$MAX_GLIBC_CEILING" "$MAX_GLIBC_REQ" | sort -V | tail -n 1)"
  if [ "$HIGHEST" != "$MAX_GLIBC_CEILING" ]; then
    echo "ERROR: Binary requires GLIBC_${MAX_GLIBC_REQ} which exceeds webOS 5.6 ceiling GLIBC_${MAX_GLIBC_CEILING}" >&2
    exit 1
  fi
  echo "OK: max required GLIBC_${MAX_GLIBC_REQ} <= GLIBC_${MAX_GLIBC_CEILING}"
fi

echo "==> Staging native IPK..."
cp "$BUILD_DIR/cinemana-native" "$STAGE_DIR/cinemana-native"
cp "$ROOT_DIR/appinfo.json" "$STAGE_DIR/"
cp "$ROOT_DIR/assets/icon.png" "$STAGE_DIR/"
cp "$ROOT_DIR/assets/largeIcon.png" "$STAGE_DIR/"
cp "$ROOT_DIR/assets/splash.png" "$STAGE_DIR/"
cp "$ROOT_DIR/assets/NotoSansArabic-Regular.ttf" "$STAGE_DIR/assets/NotoSansArabic-Regular.ttf"
cp "$ROOT_DIR/assets/NotoSansArabic-Medium.ttf" "$STAGE_DIR/assets/NotoSansArabic-Medium.ttf"
cp "$ROOT_DIR/assets/NotoSansArabic-Bold.ttf" "$STAGE_DIR/assets/NotoSansArabic-Bold.ttf"
cp "$ROOT_DIR/assets/OFL-NotoSansArabic.txt" "$STAGE_DIR/assets/OFL-NotoSansArabic.txt"
cp "$ROOT_DIR/assets/cacert.pem" "$STAGE_DIR/assets/cacert.pem"

rm -f "$DIST_DIR"/*.ipk
ares-package --no-minify -o "$DIST_DIR" "$STAGE_DIR"
IPK_FILE="$(ls -1 "$DIST_DIR"/*.ipk | head -n 1)"
echo "==> Verifying IPK archive timestamps (webOS 5.x compatibility):"
python3 - "$IPK_FILE" <<'PY'
import io, sys, tarfile
path = sys.argv[1]
raw = open(path, "rb").read()
assert raw.startswith(b"!<arch>\n"), "Invalid ar archive"
pos = 8
checked = 0
while pos < len(raw):
    hdr = raw[pos:pos+60]
    if len(hdr) < 60: break
    fname = hdr[:16].decode("ascii", "replace").strip().rstrip("/")
    fsize = int(hdr[48:58].decode("ascii").strip())
    body = raw[pos+60:pos+60+fsize]
    pos += 60 + fsize + (fsize % 2)
    if fname.endswith(".tar.gz"):
        with tarfile.open(fileobj=io.BytesIO(body), mode="r:gz") as tf:
            for m in tf.getmembers():
                if m.mtime < 1000000000:
                    sys.stderr.write(f"ERROR: {fname} member {m.name} has invalid mtime={m.mtime} (causes -5 on webOS 5.x)\n")
                    sys.exit(1)
                checked += 1
print(f"OK: verified {checked} tar entries with valid non-zero mtimes in {path}")
PY
ls -lh "$DIST_DIR"
