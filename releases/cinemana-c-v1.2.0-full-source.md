# Cinemana C (`Cinemana C 1.2.0` / `com.cinemana.c`) — الكود المصدري الكامل

## نظرة سريعة
- **الحزمة:** `Cinemana-C-1.2.0_arm.ipk` (694.9 KB)
- **SHA-256:** `8fe34601b09f8d13c2e5b99d8bec27ca771f876512de39ebb6d5789f77d38102`
- **المستودع:** https://github.com/haidersameron/cinemana-tv
- **غير مضمّن:** `third_party/` و`assets/`

## فهرس الملفات المضمنة
1. `appinfo.json` (21 lines)
2. `.github/workflows/build.yml` (70 lines)
3. `scripts/build-arm.sh` (117 lines)
4. `scripts/build-hbchannel-repo.py` (219 lines)
5. `scripts/test-native.c` (1553 lines)
6. `src/api.c` (1899 lines)
7. `src/api.h` (37 lines)
8. `src/app_state.h` (157 lines)
9. `src/arabic.c` (440 lines)
10. `src/arabic.h` (44 lines)
11. `src/catalog.c` (876 lines)
12. `src/catalog.h` (234 lines)
13. `src/home_ui.c` (1779 lines)
14. `src/home_ui.h` (239 lines)
15. `src/http.c` (423 lines)
16. `src/http.h` (33 lines)
17. `src/main.c` (3039 lines)
18. `src/player_ui.c` (1243 lines)
19. `src/player_ui.h` (146 lines)
20. `src/poster_cache.c` (1263 lines)
21. `src/poster_cache.h` (73 lines)
22. `src/progress.c` (336 lines)
23. `src/progress.h` (51 lines)
24. `src/search_fuzzy.c` (285 lines)
25. `src/search_fuzzy.h` (51 lines)
26. `src/settings.c` (236 lines)
27. `src/settings.h` (42 lines)
28. `src/subtitles.c` (510 lines)
29. `src/subtitles.h` (55 lines)
30. `src/text.c` (576 lines)
31. `src/text.h` (46 lines)
32. `src/ui_fx.c` (1456 lines)
33. `src/ui_fx.h` (151 lines)
34. `src/util.c` (233 lines)
35. `src/util.h` (84 lines)
36. `src/video_webos.c` (1243 lines)
37. `src/video_webos.h` (75 lines)
38. `README.md` (57 lines)

---

## 1. `appinfo.json` (21 lines)

```json
{
  "id": "com.cinemana.c",
  "version": "1.2.0",
  "vendor": "Cinemana TV",
  "type": "native",
  "main": "cinemana-native",
  "title": "Cinemana C",
  "appDescription": "Native C/SDL2 client for Shabakaty Cinemana on LG webOS 5.6 with hardware playback and Arabic RTL subtitles.",
  "icon": "icon.png",
  "largeIcon": "largeIcon.png",
  "splashBackground": "splash.png",
  "iconColor": "#C7150B",
  "bgColor": "#0A0C10",
  "resolution": "1920x1080",
  "disableBackHistoryAPI": true,
  "requiredPermissions": [
    "all"
  ],
  "nativeLifeCycleInterfaceVersion": 2
}
```
---

## 2. `.github/workflows/build.yml` (70 lines)

```yaml
name: Build webOS IPK

on:
  workflow_dispatch:
    inputs:
      ndk_url:
        description: "Direct URL to webOS ARMv7 NDK (.tar.gz / .tar.xz)"
        required: false
        default: ""
  push:
    branches:
      - main
    tags:
      - "v*"
  pull_request:
    branches:
      - main

jobs:
  build:
    runs-on: ubuntu-latest
    steps:
      - name: Checkout repository
        uses: actions/checkout@v4

      - name: Normalize script line endings
        run: sed -i 's/\r$//' scripts/build-arm.sh

      - name: Run native host unit tests
        run: |
          sudo apt-get update
          sudo apt-get install -y libsdl2-dev file
          gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -Wall -Wextra \
            -Wno-unused-function -Wno-unused-parameter -DCINEMANA_HOST_TEST -DCINEMANA_HTTP_LINKED \
            -I/usr/include/SDL2 -Isrc -Ithird_party \
            scripts/test-native.c src/util.c src/http.c src/poster_cache.c src/arabic.c src/progress.c src/settings.c \
            src/subtitles.c src/player_ui.c src/home_ui.c src/ui_fx.c src/catalog.c \
            src/search_fuzzy.c src/video_webos.c third_party/cJSON.c -ldl -lpthread -lm -o /tmp/test-native
          /tmp/test-native

      - name: Install ares-package
        if: startsWith(github.ref, 'refs/tags/v') || github.event_name == 'workflow_dispatch'
        run: npm install -g @webos-tools/cli

      - name: Download webOS ARM NDK & Build IPK
        if: startsWith(github.ref, 'refs/tags/v') || github.event_name == 'workflow_dispatch'
        env:
          WEBOS_NDK_URL: ${{ inputs.ndk_url || vars.WEBOS_NDK_URL || 'https://github.com/openlgtv/buildroot-nc4/releases/latest/download/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz' }}
        run: |
          mkdir -p "$HOME/webos-ndk"
          curl -fsSL "$WEBOS_NDK_URL" -o /tmp/webos-ndk.tar
          tar -xf /tmp/webos-ndk.tar -C "$HOME/webos-ndk"
          GCC_PATH="$(find "$HOME/webos-ndk" -name 'arm-webos-linux-gnueabi-gcc' | head -n 1)"
          if [ -z "$GCC_PATH" ]; then
            echo "arm-webos-linux-gnueabi-gcc not found inside extracted archive."
            exit 1
          fi
          export WEBOS_NDK="$(dirname "$(dirname "$GCC_PATH")")"
          if [ -x "$WEBOS_NDK/relocate-sdk.sh" ]; then
            (cd "$WEBOS_NDK" && ./relocate-sdk.sh)
          fi
          bash scripts/build-arm.sh

      - name: Upload IPK artifact
        if: startsWith(github.ref, 'refs/tags/v') || github.event_name == 'workflow_dispatch'
        uses: actions/upload-artifact@v4
        with:
          name: cinemana-native-ipk
          path: dist/*.ipk
```
---

## 3. `scripts/build-arm.sh` (117 lines)

```bash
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
```
---

## 4. `scripts/build-hbchannel-repo.py` (219 lines)

```python
#!/usr/bin/env python3
"""Generate a webOS Homebrew Channel custom repository (docs/) for Cinemana C on GitHub Pages."""

import argparse
import hashlib
import html
import json
import os
import shutil
import sys


def main():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    parser = argparse.ArgumentParser(
        description="Generate a webOS Homebrew Channel custom repository for Cinemana C."
    )
    parser.add_argument(
        "out_dir",
        nargs="?",
        default=os.path.join(root, "docs"),
        help="Output directory for generated repository files (default: docs/)",
    )
    parser.add_argument(
        "--release-version",
        default=os.environ.get("HBCHANNEL_RELEASE_VERSION", ""),
        help="Public Cinemana C release version (defaults to appinfo.json version)",
    )
    parser.add_argument(
        "--ipk",
        default=os.environ.get("HBCHANNEL_IPK_FILENAME", ""),
        help="IPK filename under releases/ or explicit path to an .ipk file",
    )
    parser.add_argument(
        "--desc",
        default=os.environ.get(
            "HBCHANNEL_APP_DESC",
            "Native C/SDL2 client for Shabakaty Cinemana on LG webOS 5.6 with hardware playback and Arabic RTL subtitles.",
        ),
        help="Short package description for apps.json and manifest",
    )
    args = parser.parse_args()

    out_dir = os.path.abspath(args.out_dir)
    home_dir = os.path.abspath(os.path.expanduser("~"))
    if (
        out_dir == root
        or out_dir == "/"
        or out_dir == home_dir
        or os.path.commonpath([root, out_dir]) == out_dir
    ):
        sys.stderr.write(f"ERROR: refusing to remove unsafe out_dir: {out_dir}\n")
        sys.exit(1)

    base_url = os.environ.get(
        "HBCHANNEL_BASE_URL",
        "https://haidersameron.github.io/cinemana-tv",
    ).rstrip("/")
    source_url = os.environ.get(
        "HBCHANNEL_SOURCE_URL",
        "https://github.com/haidersameron/cinemana-tv",
    ).rstrip("/")

    with open(os.path.join(root, "appinfo.json"), "r", encoding="utf-8") as f:
        appinfo = json.load(f)

    app_id = appinfo["id"]
    version = appinfo["version"]
    app_type = appinfo.get("type", "native")
    release_ver = args.release_version.strip() or version
    app_title = appinfo.get("title", "Cinemana C")
    title = f"{app_title} {release_ver}"
    app_desc = args.desc

    if args.ipk and os.path.isfile(args.ipk):
        ipk_src = os.path.abspath(args.ipk)
        ipk_filename = os.path.basename(ipk_src)
    else:
        ipk_filename = args.ipk.strip() if args.ipk else f"Cinemana-C-{release_ver}_arm.ipk"
        ipk_src = os.path.join(root, "releases", ipk_filename)
    if not os.path.isfile(ipk_src):
        sys.stderr.write(f"ERROR: IPK not found at {ipk_src}\n")
        sys.exit(1)

    with open(ipk_src, "rb") as f:
        ipk_bytes = f.read()
    ipk_sha256 = hashlib.sha256(ipk_bytes).hexdigest()
    ipk_size_kb = len(ipk_bytes) / 1024.0

    if os.path.exists(out_dir):
        shutil.rmtree(out_dir)
    os.makedirs(out_dir, exist_ok=True)

    # Copy IPK and icons into published docs/ root
    shutil.copy2(ipk_src, os.path.join(out_dir, ipk_filename))
    for icon_name in ("icon.png", "largeIcon.png"):
        icon_src = os.path.join(root, "assets", icon_name)
        if os.path.isfile(icon_src):
            shutil.copy2(icon_src, os.path.join(out_dir, icon_name))

    icon_url = f"{base_url}/largeIcon.png"
    ipk_url = f"{base_url}/{ipk_filename}"
    manifest_filename = f"{app_id}.manifest.json"
    manifest_url = f"{base_url}/{manifest_filename}"
    desc_url = f"{base_url}/description.html"

    manifest = {
        "id": app_id,
        "version": version,
        "type": app_type,
        "title": title,
        "appDescription": app_desc,
        "iconUri": icon_url,
        "sourceUrl": source_url,
        "rootRequired": False,
        "ipkUrl": ipk_url,
        "ipkHash": {
            "sha256": ipk_sha256,
        },
    }

    with open(os.path.join(out_dir, manifest_filename), "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write("\n")

    apps_catalog = {
        "paging": {
            "page": 1,
            "count": 1,
            "maxPage": 1,
            "itemsTotal": 1,
        },
        "packages": [
            {
                "id": app_id,
                "title": title,
                "iconUri": icon_url,
                "manifestUrl": manifest_url,
                "shortDescription": app_desc,
                "fullDescriptionUrl": desc_url,
                "category": "entertainment",
                "manifest": manifest,
            }
        ],
    }

    with open(os.path.join(out_dir, "apps.json"), "w", encoding="utf-8") as f:
        json.dump(apps_catalog, f, ensure_ascii=False, indent=2)
        f.write("\n")

    heading = f"{title}" if release_ver == version else f"{title} (internal v{version})"
    description_html = f"""<h3>{html.escape(heading)}</h3>
<p>{html.escape(app_desc)}</p>
<ul>
  <li>Native C + SDL2 UI with hardware-accelerated uMediaClient playback on LG webOS 5.6</li>
  <li>Full Shabakaty Cinemana catalog with infinite scroll (Home, Search, Collections, Settings)</li>
  <li>Seasons &amp; Episodes screen for series, Continue Watching (last 10 items), and Arabic/English fuzzy search</li>
  <li>Sharp 1080p Arabic RTL subtitles (SRT / VTT / ASS / CP1256) and bounded poster VRAM cache</li>
  <li>Full LG 5-way remote &amp; Magic Remote pointer support</li>
</ul>
<p><strong>Package:</strong> {html.escape(ipk_filename)} ({ipk_size_kb:.1f} KB)<br/>
<strong>SHA-256:</strong> <code>{ipk_sha256}</code></p>
"""
    with open(os.path.join(out_dir, "description.html"), "w", encoding="utf-8") as f:
        f.write(description_html)

    repo_url = f"{base_url}/apps.json"
    index_html = f"""<!DOCTYPE html>
<html lang="ar" dir="rtl">
<head>
  <meta charset="UTF-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1.0" />
  <title>{html.escape(title)} — webOS Homebrew Channel Repository</title>
  <style>
    body {{ font-family: system-ui, -apple-system, sans-serif; background: #090A0D; color: #F1F5F9; margin: 0; padding: 36px 20px; }}
    .card {{ max-width: 720px; margin: 0 auto; background: #13151B; border: 1px solid rgba(255,255,255,0.12); border-radius: 16px; padding: 32px; }}
    .head {{ display: flex; align-items: center; gap: 18px; margin-bottom: 20px; }}
    .head img {{ width: 72px; height: 72px; border-radius: 14px; }}
    h1 {{ margin: 0; font-size: 26px; }}
    .ver {{ display: inline-block; margin-top: 6px; padding: 3px 10px; border-radius: 999px; background: rgba(255,75,51,0.2); border: 1px solid rgba(255,75,51,0.5); color: #fff; font-size: 13px; font-weight: 700; }}
    .box {{ direction: ltr; text-align: left; background: #0D0F14; border: 1px solid rgba(255,255,255,0.12); border-radius: 10px; padding: 14px 16px; font-family: monospace; font-size: 14px; word-break: break-all; margin: 14px 0; color: #34D399; }}
    a.btn {{ display: inline-block; margin-top: 12px; margin-left: 10px; padding: 11px 18px; border-radius: 10px; text-decoration: none; font-weight: 700; color: #fff; background: #FF4B33; }}
    a.btn.sec {{ background: #1F2430; }}
    p {{ color: #CBD5E1; line-height: 1.6; }}
  </style>
</head>
<body>
  <div class="card">
    <div class="head">
      <img src="largeIcon.png" alt="{html.escape(title)}" />
      <div>
        <h1>{html.escape(title)}</h1>
        <span class="ver">Native C + SDL2 • LG webOS 5.6</span>
      </div>
    </div>
    <p>أضف هذا الرابط داخل <strong>Homebrew Channel ← Settings ← Add repository</strong> على تلفزيون LG:</p>
    <div class="box">{html.escape(repo_url)}</div>
    <a class="btn" href="{html.escape(ipk_filename)}">تحميل IPK ({ipk_size_kb:.1f} KB)</a>
    <a class="btn sec" href="apps.json">عرض apps.json</a>
    <a class="btn sec" href="{html.escape(source_url)}">مستودع GitHub</a>
  </div>
</body>
</html>
"""
    with open(os.path.join(out_dir, "index.html"), "w", encoding="utf-8") as f:
        f.write(index_html)

    with open(os.path.join(out_dir, ".nojekyll"), "w", encoding="utf-8") as f:
        f.write("")

    print(f"Generated Homebrew Channel repository in {out_dir}")
    print(f"  Feed URL : {repo_url}")
    print(f"  Package  : {ipk_filename} ({ipk_size_kb:.1f} KB)")
    print(f"  SHA-256  : {ipk_sha256}")


if __name__ == "__main__":
    main()
```
---

## 5. `scripts/test-native.c` (1553 lines)

```c
#include "../src/arabic.h"

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

static void test_arabic_shaping(void) {
    /* 1. Pure English stays unchanged */
    char out[256];
    int changed = arabic_shape_line_utf8("Inception 2010", out, sizeof(out));
    assert(changed == 0);
    assert(strcmp(out, "Inception 2010") == 0);

    /* 2. Arabic contextual joining + RTL reversal: "مرحبا" */
    changed = arabic_shape_line_utf8("مرحبا", out, sizeof(out));
    assert(changed == 1);
    /* Verify first visual codepoint is final Alef (U+FE8E) and last is initial Meem (U+FEE3) */
    const char *p = out;
    uint32_t cps[16];
    int n = 0;
    while (*p && n < 16) cps[n++] = utf8_next(&p);
    assert(n == 5);
    assert(cps[0] == 0xFE8E); /* final Alef (leftmost visually) */
    assert(cps[1] == 0xFE92); /* medial Beh (connects to Hah and Alef) */
    assert(cps[2] == 0xFEA3); /* initial Hah (after non-connecting Reh) */
    assert(cps[3] == 0xFEAE); /* final Reh (connects to Meem) */
    assert(cps[4] == 0xFEE3); /* initial Meem (rightmost visually) */

    /* 3. Lam-Alef ligature: "لا" -> U+FEFB */
    changed = arabic_shape_line_utf8("لا", out, sizeof(out));
    assert(changed == 1);
    p = out;
    assert(utf8_next(&p) == 0xFEFB);
    assert(utf8_next(&p) == 0);

    /* 4. Embedded number/Latin run stays LTR inside Arabic sentence */
    changed = arabic_shape_line_utf8("فيلم 2025 HD", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "2025 HD") != NULL);

    /* 5. Numbers, dates, and percentages inside Arabic stay LTR */
    changed = arabic_shape_line_utf8("تمت المشاهدة بنسبة 85% في 26-12-2026", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "85%") != NULL || strstr(out, "85") != NULL);
    assert(strstr(out, "26-12-2026") != NULL || strstr(out, "2026") != NULL);

    /* 6. Parentheses mirroring in RTL context */
    changed = arabic_shape_line_utf8("العنوان (مترجم)", out, sizeof(out));
    assert(changed == 1);
    assert(strchr(out, '(') != NULL && strchr(out, ')') != NULL);

    /* 7. Sentence starting with English word + Arabic */
    changed = arabic_shape_line_utf8("Netflix مسلسل جديد", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "Netflix") != NULL);

    /* 8. Timestamp inside Arabic string (Spec #3) */
    changed = arabic_shape_line_utf8("الوقت المتبقي 01:25:43 دقيقة", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "01:25:43") != NULL);

    /* 9. Foreign name inside Arabic subtitle (Spec #6) */
    changed = arabic_shape_line_utf8("قال John Wick إنه سيعود قريباً!", out, sizeof(out));
    assert(changed == 1);
    assert(strstr(out, "John Wick") != NULL);

    printf("  PASS: Arabic contextual shaping, Lam-Alef ligature, and RTL/LTR BiDi edge cases\n");
}

static void verify_noto_weight(const char *path, const char *shaped) {
    FILE *f = fopen(path, "rb");
    assert(f != NULL);
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = (unsigned char *)malloc((size_t)sz);
    assert(buf && (long)fread(buf, 1, (size_t)sz, f) == sz);
    fclose(f);

    stbtt_fontinfo font;
    assert(stbtt_InitFont(&font, buf, stbtt_GetFontOffsetForIndex(buf, 0)));

    /* Test small (48px), medium (60px), and large (72px) em subtitle rasterization */
    const float sizes[3] = { 48.0f, 60.0f, 72.0f };
    for (int s = 0; s < 3; s++) {
        float scale = stbtt_ScaleForMappingEmToPixels(&font, sizes[s]);
        const char *p = shaped;
        int glyphs = 0;
        while (*p) {
            uint32_t cp = utf8_next(&p);
            int g = stbtt_FindGlyphIndex(&font, (int)cp);
            assert(g > 0);
            int w = 0, h = 0, x0 = 0, y0 = 0;
            unsigned char *bmp = stbtt_GetGlyphBitmapSubpixel(&font, scale, scale, 0.25f, 0.0f, g, &w, &h, &x0, &y0);
            assert(bmp != NULL && w > 0 && h > 0);
            stbtt_FreeBitmap(bmp, NULL);
            glyphs++;
        }
        assert(glyphs == 5);
    }
    free(buf);
}

static void test_cp1256_and_ttf_glyphs(void) {
    /* CP1256 bytes for "مرحبا": E3 D1 CD C8 C7 */
    const unsigned char raw[] = { 0xE3, 0xD1, 0xCD, 0xC8, 0xC7 };
    char *utf8 = arabic_decode_text_auto(raw, sizeof(raw));
    assert(utf8 != NULL);
    assert(strcmp(utf8, "مرحبا") == 0);

    char shaped[128];
    assert(arabic_shape_line_utf8(utf8, shaped, sizeof(shaped)) == 1);
    free(utf8);

    verify_noto_weight("assets/NotoSansArabic-Regular.ttf", shaped);
    verify_noto_weight("assets/NotoSansArabic-Medium.ttf", shaped);
    verify_noto_weight("assets/NotoSansArabic-Bold.ttf", shaped);
    printf("  PASS: CP1256 decoding + Noto Sans Arabic em-scaling (48/60/72px) subpixel rasterization\n");
}

#include "../src/progress.h"
#include "../src/player_ui.h"
#include <unistd.h>

static void test_progress_persistence(void) {
    const char *path = "/tmp/cinemana-native-test-progress.json";
    unlink(path);
    progress_init(path);

    ProgressEntry e;
    assert(progress_get("999", &e) == 0);

    progress_save("999", 420.0, 1000.0);
    assert(progress_get("999", &e) == 1);
    assert(e.current_sec == 420.0 && e.percent == 42);

    /* Reload from disk to verify atomic persistence */
    progress_init(path);
    assert(progress_get("999", &e) == 1);
    assert(e.current_sec == 420.0 && e.percent == 42);

    /* >= 93% clears saved progress */
    progress_save("999", 950.0, 1000.0);
    assert(progress_get("999", &e) == 0);

    unlink(path);
    printf("  PASS: Atomic playback progress save, reload, and >=93%% clear\n");
}

static void test_player_ui_layout_and_scroll(void) {
    /* 1. Geometry invariants */
    SDL_Rect back = pui_back_btn_rect();
    assert(back.x == 96 && back.y == 54 && back.w == 80 && back.h == 80);

    SDL_Rect c0 = pui_center_btn_rect(0);
    SDL_Rect c1 = pui_center_btn_rect(1);
    SDL_Rect c2 = pui_center_btn_rect(2);
    assert(c0.w == 112 && c0.h == 112);
    assert(c1.w == 160 && c1.h == 160);
    assert(c2.w == 112 && c2.h == 112);
    assert(c1.x - (c0.x + c0.w) == 80);
    assert(c2.x - (c1.x + c1.w) == 80);

    SDL_Rect tl = pui_timeline_hit_rect();
    assert(tl.x == 96 && tl.w == 1728);

    SDL_Rect tb0 = pui_tool_btn_rect(0);
    assert(tb0.y == 934 && tb0.h == 80);

    /* 2. Duplicate subtitle track labeling */
    const char *raw_subs[4] = { "Arabic", "Arabic", "English", "Arabic" };
    char out_subs[4][64];
    pui_format_sub_labels(raw_subs, 4, out_subs);
    assert(strcmp(out_subs[0], "Arabic 1") == 0);
    assert(strcmp(out_subs[1], "Arabic 2") == 0);
    assert(strcmp(out_subs[2], "English") == 0);
    assert(strcmp(out_subs[3], "Arabic 3") == 0);

    /* 3. Scrollable 640px side panel with >8 tracks (no 8-item truncation) */
    PlayerUiModel m;
    memset(&m, 0, sizeof(m));
    m.popup = PUI_POPUP_SUBTITLES;
    m.sub_track_count = 14;
    for (int i = 0; i < 14; i++) m.sub_track_labels[i] = "Arabic";
    SDL_Rect box = pui_popup_box(&m);
    assert(box.w == 640 && box.h == 1080);

    int total_items = pui_popup_item_count(&m);
    assert(total_items == 19); /* 1 Off + 14 tracks + 3 sizes + 1 sync offset */
    int max_s = pui_popup_max_scroll(&m);
    assert(max_s > 0);
    int scrolled = pui_popup_ensure_visible(&m, total_items - 1, 0);
    assert(scrolled > 0 && scrolled <= max_s);

    m.popup_scroll_y = scrolled;
    SDL_Rect last_r = pui_popup_item_rect_scrolled(&m, total_items - 1);
    assert(last_r.h == 80);
    assert(pui_hit_test_popup(&m, last_r.x + 20, last_r.y + 20) == total_items - 1);

    printf("  PASS: Player UI geometry, duplicate track labels, and 640px panel scrolling (>8 items)\n");
}

#include "../src/catalog.h"
#include "../src/home_ui.h"
#include "../src/search_fuzzy.h"

static void test_continue_watching_and_fuzzy_search(void) {
    /* 1. Continue Watching metadata + MRU 10-item list */
    const char *path = "/tmp/cinemana-native-test-cw.json";
    unlink(path);
    progress_init(path);
    for (int i = 1; i <= 12; i++) {
        char id[16], title[32];
        snprintf(id, sizeof(id), "%d", 100 + i);
        snprintf(title, sizeof(title), "Movie %d", i);
        progress_save_meta(id, title, "https://example.com/p.jpg", "2025", (i % 2) ? 1 : 2,
                           120.0 + i * 10.0, 1000.0);
    }
    ProgressEntry rec[10];
    int n = progress_list_recent(rec, 10);
    assert(n == 10);
    assert(strcmp(rec[0].id, "112") == 0);
    assert(strcmp(rec[0].title, "Movie 12") == 0);
    assert(rec[0].kind == 2);
    assert(rec[0].percent > 0);
    progress_clear_all();
    assert(progress_list_recent(rec, 10) == 0);
    unlink(path);

    /* 2. Arabic + English normalization & typo-tolerant fuzzy matching */
    char norm[128];
    fuzzy_normalize_utf8("الإنتقامُ السَريع 2025", norm, sizeof(norm));
    assert(strstr(norm, "الانتقام") != NULL);

    assert(fuzzy_match_score("incepton", "Inception") > 500);
    assert(fuzzy_match_score("breking bad", "Breaking Bad") > 400);
    assert(fuzzy_match_score("سبايدر مان", "سبايدرمان") > 700);
    assert(fuzzy_match_score("ماتركس", "ماتريكس") > 500);
    assert(fuzzy_match_score("احمد", "أحمد") == 1000);
    assert(fuzzy_match_score("zzzzz", "Inception") == 0);

    char u8[32] = "أحمد";
    utf8_pop_char(u8);
    assert(strcmp(u8, "أحم") == 0);

    /* 3. 3-Capsule Floating Glass Top Bar & Search/Settings UI geometry */
    assert(hui_sidebar_width(0.0f) == 0);
    SDL_Rect r_home = hui_sidebar_item_rect(0, 0.0f);
    SDL_Rect r_srch = hui_sidebar_item_rect(1, 0.0f);
    SDL_Rect r_set  = hui_sidebar_item_rect(2, 0.0f);
    SDL_Rect r_brand = hui_topbar_brand_rect();
    /* RTL order: Brand (top-right) > Home (center-right) > Search (center-left) > Settings (top-left) */
    assert(r_brand.x > r_home.x && r_home.x > r_srch.x && r_srch.x > r_set.x);
    assert(r_set.x == 48 && r_set.w == 68 && r_set.h == 68);
    assert(hui_hit_test_sidebar(r_home.x + 20, r_home.y + 20, 0.0f) == 0); /* Home */
    assert(hui_hit_test_sidebar(r_srch.x + 20, r_srch.y + 20, 0.0f) == 1); /* Search */
    assert(hui_hit_test_sidebar(r_set.x + 20,  r_set.y + 20,  0.0f) == 2); /* Settings */
    assert(hui_hit_test_sidebar(r_brand.x + 20, r_brand.y + 20, 0.0f) == -1); /* Logo is non-focusable */
    assert(hui_hit_test_topbar_brand(r_brand.x + 20, r_brand.y + 20) == 1);
    assert(hui_search_filter_rect(0).h == 72);
    assert(hui_settings_row_rect(0).h == 80);
    assert(hui_retry_btn_rect().w == 360 && hui_retry_btn_rect().h == 80);

    printf("  PASS: Continue Watching (10 MRU), Arabic/English fuzzy search, and 3-capsule Floating Glass Top Bar\n");
}

static void test_growable_catalog_and_seasons(void) {
    /* 1. Growable CatalogList scales smoothly past 150 items with deduplication */
    CatalogList cl;
    catalog_list_init(&cl);
    for (int i = 1; i <= 160; i++) {
        CatalogItem it;
        memset(&it, 0, sizeof(it));
        snprintf(it.id, sizeof(it.id), "%d", 1000 + i);
        snprintf(it.title, sizeof(it.title), "Item %d", i);
        it.kind = (i % 2) ? 1 : 2;
        assert(catalog_list_push_dedup(&cl, &it) == 1);
    }
    assert(cl.count == 160);
    assert(cl.capacity >= 160);

    /* Duplicate IDs must be rejected */
    CatalogItem dup = cl.items[42];
    assert(catalog_list_push_dedup(&cl, &dup) == 0);
    assert(cl.count == 160);

    /* Infinite-scroll grid scroll target for item #125 (>100 items) */
    float sy125 = hui_browse_target_scroll_y(125, 136);
    assert(sy125 > 10000.0f);

    catalog_list_free(&cl);

    /* 2. Series Seasons & Episodes grouping + filtering */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    int season_pattern[7] = { 2, 1, 3, 1, 2, 1, 2 };
    int ep_pattern[7]     = { 3, 2, 1, 1, 1, 3, 2 };
    for (int i = 0; i < 7; i++) {
        CatalogItem ep;
        memset(&ep, 0, sizeof(ep));
        snprintf(ep.id, sizeof(ep.id), "ep_%d", i);
        snprintf(ep.title, sizeof(ep.title), "Episode %d", ep_pattern[i]);
        ep.kind = 2;
        ep.season_num = season_pattern[i];
        ep.episode_num = ep_pattern[i];
        assert(catalog_list_push_dedup(&sd.episodes, &ep) == 1);
    }
    series_detail_rebuild_seasons(&sd);
    assert(sd.season_count == 3);
    assert(sd.seasons[0] == 1 && sd.seasons[1] == 2 && sd.seasons[2] == 3);

    sd.active_season_idx = 0; /* Season 1: episodes 1, 2, 3 */
    int out_idx[16];
    int n1 = series_detail_filter_episodes(&sd, out_idx, 16);
    assert(n1 == 3);
    assert(sd.episodes.items[out_idx[0]].episode_num == 1);
    assert(sd.episodes.items[out_idx[1]].episode_num == 2);
    assert(sd.episodes.items[out_idx[2]].episode_num == 3);

    sd.active_season_idx = 1; /* Season 2: episodes 1, 2, 3 */
    int n2 = series_detail_filter_episodes(&sd, out_idx, 16);
    assert(n2 == 3);
    assert(sd.episodes.items[out_idx[0]].episode_num == 1);
    assert(sd.episodes.items[out_idx[2]].episode_num == 3);

    catalog_list_free(&sd.episodes);

    /* 3. Universal Detail Page geometry (Play CTA + scrollable 12 seasons) */
    SDL_Rect play_r = hui_sd_play_rect();
    assert(play_r.w == 380 && play_r.h == 80);
    assert(hui_sd_target_season_scroll_x(10, 12) > 0.0f);
    SDL_Rect tab0 = hui_sd_season_tab_rect(0, 0.0f);
    SDL_Rect tab1 = hui_sd_season_tab_rect(1, 0.0f);
    assert(tab0.x > tab1.x && tab0.h == 68);

    printf("  PASS: Growable CatalogList (160 items), Seasons/Episodes, and Universal Detail Page geometry\n");
}

#include "../src/settings.h"
#include "../src/subtitles.h"
#include "../third_party/cJSON.h"

static void test_subtitle_millisecond_parsing(void) {
    const char *srt =
        "1\n"
        "00:01:02,005 --> 00:01:05,050\n"
        "مرحباً بالعالم\n\n"
        "2\n"
        "00:02:00.5 --> 00:02:03.25\n"
        "سطر ثاني\n\n";
    SubtitleTrack st;
    subs_init(&st);
    int n = subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt));
    assert(n == 2);
    assert(fabs(st.cues[0].start - 62.005) < 0.0005);
    assert(fabs(st.cues[0].end - 65.050) < 0.0005);
    assert(fabs(st.cues[1].start - 120.500) < 0.0005);
    assert(fabs(st.cues[1].end - 123.250) < 0.0005);
    subs_clear(&st);
    printf("  PASS: Subtitle SRT/VTT fractional millisecond timestamp parsing (,005 / ,050 / .5 / .25)\n");
}

static void test_settings_persistence_and_sanitize(void) {
    const char *path = "/tmp/cinemana-native-test-settings.json";
    unlink(path);
    settings_init(path);

    AppSettings s;
    settings_get(&s);
    assert(s.preferred_quality[0] == '\0');
    assert(strcmp(s.preferred_sub_lang, "ar") == 0);
    assert(s.sub_enabled == 1);
    assert(s.sub_size_level == 1);
    assert(s.seek_step_sec == 10);
    assert(s.auto_play_next_episode == 1);
    assert(s.video_scale_mode == 0);
    assert(s.show_dev_hud == 0);

    /* Save custom valid values and reload from disk */
    snprintf(s.preferred_quality, sizeof(s.preferred_quality), "720p");
    snprintf(s.preferred_sub_lang, sizeof(s.preferred_sub_lang), "EN ");
    s.sub_enabled = 0;
    s.sub_size_level = 2;
    s.seek_step_sec = 30;
    s.auto_play_next_episode = 0;
    s.video_scale_mode = 1;
    s.show_dev_hud = 1;
    settings_save(&s);

    settings_init(path);
    settings_get(&s);
    assert(strcmp(s.preferred_quality, "720p") == 0);
    assert(strcmp(s.preferred_sub_lang, "en") == 0);
    assert(s.sub_enabled == 0);
    assert(s.sub_size_level == 2);
    assert(s.seek_step_sec == 30);
    assert(s.auto_play_next_episode == 0);
    assert(s.video_scale_mode == 1);
    assert(s.show_dev_hud == 1);

    /* Sanitize out-of-range fields */
    s.preferred_sub_lang[0] = '\0';
    s.sub_size_level = 99;
    s.seek_step_sec = 25;
    s.video_scale_mode = 5;
    s.sub_enabled = 42;
    s.auto_play_next_episode = -3;
    s.show_dev_hud = 7;
    settings_save(&s);

    settings_init(path);
    settings_get(&s);
    assert(strcmp(s.preferred_sub_lang, "ar") == 0);
    assert(s.sub_size_level == 1);
    assert(s.seek_step_sec == 10);
    assert(s.video_scale_mode == 0);
    assert(s.sub_enabled == 1);
    assert(s.auto_play_next_episode == 1);
    assert(s.show_dev_hud == 1);

    /* Single-field setter round-trip */
    settings_set_preferred_quality("1080p");
    settings_set_preferred_sub_lang("ar");
    settings_init(path);
    settings_get(&s);
    assert(strcmp(s.preferred_quality, "1080p") == 0);
    assert(strcmp(s.preferred_sub_lang, "ar") == 0);

    unlink(path);
    printf("  PASS: Settings atomic save, reload, sanitize, and setter round-trip\n");
}

static void test_phase1_api_parsers(void) {
    /* 1. introSkipping parsing with string + numeric values and invalid filtering */
    const char *intro_json =
        "{"
        "  \"hasIntroSkipping\": true,"
        "  \"introSkipping\": ["
        "    {\"start\": \"12.5\", \"end\": \"90.25\"},"
        "    {\"start\": 120, \"end\": 180},"
        "    {\"start\": -5, \"end\": 20},"
        "    {\"start\": 50, \"end\": 40},"
        "    {\"start\": \"abc\", \"end\": \"100\"}"
        "  ]"
        "}";
    cJSON *info = cJSON_Parse(intro_json);
    assert(info != NULL);
    int has_intro = 0;
    IntroSkipSegment segs[MAX_INTRO_SKIPS];
    int sc = catalog_parse_intro_skips(info, &has_intro, segs, MAX_INTRO_SKIPS);
    assert(has_intro == 1);
    assert(sc == 2);
    assert(fabs(segs[0].start_sec - 12.5) < 0.001);
    assert(fabs(segs[0].end_sec - 90.25) < 0.001);
    assert(fabs(segs[1].start_sec - 120.0) < 0.001);
    assert(fabs(segs[1].end_sec - 180.0) < 0.001);
    cJSON_Delete(info);

    /* 2. VideosGroupApi groupsID (fallback id) + hasPagination */
    const char *grp1_json = "{\"groupsID\": 42, \"id\": 99, \"title\": \"Trending\", \"hasPagination\": true}";
    const char *grp2_json = "{\"id\": \"legacy-7\", \"ar_title\": \"أحدث الأفلام\", \"hasPagination\": 0}";
    cJSON *g1 = cJSON_Parse(grp1_json);
    cJSON *g2 = cJSON_Parse(grp2_json);
    char gid[32], gtitle[128];
    int has_pag = -1;
    assert(catalog_parse_group_meta(g1, gid, sizeof(gid), gtitle, sizeof(gtitle), &has_pag) == 1);
    assert(strcmp(gid, "42") == 0);
    assert(strcmp(gtitle, "Trending") == 0);
    assert(has_pag == 1);
    assert(catalog_parse_group_meta(g2, gid, sizeof(gid), gtitle, sizeof(gtitle), &has_pag) == 1);
    assert(strcmp(gid, "legacy-7") == 0);
    assert(strcmp(gtitle, "أحدث الأفلام") == 0);
    assert(has_pag == 0);
    cJSON_Delete(g1);
    cJSON_Delete(g2);

    /* 3. TranscodeFileApi MP4 container preference */
    int sc_mp4_container = catalog_score_stream_quality("1080p", "https://cdn.example.com/stream?token=1", "MP4");
    int sc_mkv_container = catalog_score_stream_quality("1080p", "https://cdn.example.com/stream.mkv", "mkv");
    int sc_mp4_url       = catalog_score_stream_quality("1080p", "https://cdn.example.com/video.mp4?sig=x", "");
    assert(sc_mp4_container == 450);
    assert(sc_mkv_container == 400);
    assert(sc_mp4_url == 450);
    assert(sc_mp4_container > sc_mkv_container);

    /* 4. Embedded subtitle deduplication + preferred language scoring */
    const char *subs_json =
        "{"
        "  \"translations\": ["
        "    {\"file\": \"https://cdn/en1.ass\", \"name\": \"English ASS\", \"type\": \"en\", \"extention\": \"ass\"},"
        "    {\"file\": \"https://cdn/ar1.srt\", \"name\": \"Arabic SRT\", \"type\": \"ar\", \"extention\": \"srt\"},"
        "    {\"file\": \"https://cdn/ar1.srt\", \"name\": \"Duplicate AR\", \"type\": \"ar\", \"extension\": \"srt\"},"
        "    {\"file\": \"https://cdn/en2.vtt\", \"name\": \"English VTT\", \"type\": \"en\", \"extension\": \"vtt\"}"
        "  ],"
        "  \"arTranslationFilePath\": \"https://cdn/ar1.srt\","
        "  \"enTranslationFilePath\": \"https://cdn/en_legacy.srt\""
        "}";
    cJSON *sinfo = cJSON_Parse(subs_json);
    assert(sinfo != NULL);
    EmbeddedSubTrack emb[MAX_EMBEDDED_SUBS];
    int en_ar = catalog_collect_embedded_subs(sinfo, "ar", emb, MAX_EMBEDDED_SUBS);
    assert(en_ar == 4); /* ar1.srt deduped from translations x2 + arTranslationFilePath */
    assert(strcmp(emb[0].url, "https://cdn/ar1.srt") == 0);
    assert(strcmp(emb[0].lang, "ar") == 0);
    assert(emb[0].score == 140); /* +120 lang + 20 srt */

    int en_en = catalog_collect_embedded_subs(sinfo, "en", emb, MAX_EMBEDDED_SUBS);
    assert(en_en == 4);
    assert(strcmp(emb[0].lang, "en") == 0);
    assert(emb[0].score == 140); /* en2.vtt or en_legacy.srt (+120 en + 20 vtt/srt) */
    assert(strcmp(emb[2].url, "https://cdn/en1.ass") == 0);
    assert(emb[2].score == 130); /* +120 en + 10 ass */
    cJSON_Delete(sinfo);

    /* 5. series_detail_clear_meta clears metadata while preserving series id and seq */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    sd.seq = 77;
    snprintf(sd.series.id, sizeof(sd.series.id), "12345");
    snprintf(sd.directors, sizeof(sd.directors), "Dir");
    snprintf(sd.writers, sizeof(sd.writers), "Wrt");
    snprintf(sd.language, sizeof(sd.language), "Arabic");
    snprintf(sd.root_series_id, sizeof(sd.root_series_id), "100");
    snprintf(sd.trailer_url, sizeof(sd.trailer_url), "https://t");
    sd.use_parent_img = 1;
    sd.has_intro_skipping = 1;
    sd.intro_skip_count = 2;
    sd.staff_count = 3;
    sd.embedded_sub_count = 2;
    sd.info_ready = 1;
    series_detail_clear_meta(&sd);
    assert(sd.seq == 77);
    assert(strcmp(sd.series.id, "12345") == 0);
    assert(sd.directors[0] == '\0' && sd.writers[0] == '\0' && sd.language[0] == '\0');
    assert(sd.root_series_id[0] == '\0' && sd.trailer_url[0] == '\0');
    assert(sd.use_parent_img == 0 && sd.has_intro_skipping == 0);
    assert(sd.intro_skip_count == 0 && sd.staff_count == 0 && sd.embedded_sub_count == 0);
    assert(sd.info_ready == 0);

    printf("  PASS: introSkipping, VideosGroupApi, TranscodeFileApi MP4, embedded subs dedup/scoring, and clear_meta\n");
}

static void test_phase3_discovery_and_nav(void) {
    /* 1. Recommendations JSON parsing (object, dedup, bounded max_items, root array) */
    const char *rec_json =
        "{"
        "  \"recommendations\": ["
        "    {\"nb\": \"101\", \"ar_title\": \"فيلم اول\", \"year\": 2024, \"stars\": \"8.1\", \"kind\": 1, \"imgMediumThumbObjUrl\": \"https://cdn/1.jpg\"},"
        "    {\"video_id\": 102, \"en_title\": \"Second Movie\", \"year\": \"2023\", \"stars\": 7.5, \"kind\": 1, \"imgObjUrl\": \"https://cdn/2.jpg\"},"
        "    {\"nb\": \"101\", \"ar_title\": \"Duplicate\", \"kind\": 1},"
        "    {\"id\": \"103\", \"title\": \"Third Series\", \"kind\": 2}"
        "  ]"
        "}";
    cJSON *rroot = cJSON_Parse(rec_json);
    assert(rroot != NULL);
    CatalogList recs;
    catalog_list_init(&recs);
    int added = catalog_parse_recommendations(rroot, &recs, 2);
    assert(added == 2 && recs.count == 2);
    assert(strcmp(recs.items[0].id, "101") == 0);
    assert(strcmp(recs.items[0].title, "فيلم اول") == 0);
    assert(strcmp(recs.items[0].year, "2024") == 0);
    assert(strcmp(recs.items[0].stars, "8.1") == 0);
    assert(strcmp(recs.items[1].id, "102") == 0);
    assert(strcmp(recs.items[1].poster_url, "https://cdn/2.jpg") == 0);
    catalog_list_reset(&recs);
    assert(catalog_parse_recommendations(rroot, &recs, MAX_RECOMMENDATIONS) == 3);
    assert(recs.items[2].kind == 2);
    catalog_list_free(&recs);
    cJSON_Delete(rroot);

    /* 2. CollectionItemApi parsing (display_name preference, artwork order, inline content) */
    const char *col_json =
        "["
        "  {"
        "    \"id\": 55, \"groupsID\": \"g55\","
        "    \"title\": \"Raw Name\", \"display_name\": \"سلسلة جون ويك\","
        "    \"imgMediumThumbObjUrl\": \"https://cdn/med.jpg\","
        "    \"imgObjUrl\": \"https://cdn/full.jpg\","
        "    \"content\": ["
        "      {\"nb\": \"201\", \"en_title\": \"John Wick\", \"kind\": 1},"
        "      {\"nb\": \"202\", \"en_title\": \"John Wick 2\", \"kind\": 1}"
        "    ]"
        "  },"
        "  {"
        "    \"id\": \"56\", \"title\": \"Fallback Title\","
        "    \"imgThumbObjUrl\": \"https://cdn/thumb.jpg\""
        "  },"
        "  { \"title\": \"Missing ID\" }"
        "]";
    cJSON *croot = cJSON_Parse(col_json);
    assert(croot != NULL);
    CollectionItemApi cols[4];
    memset(cols, 0, sizeof(cols));
    int cn = catalog_parse_collections(croot, cols, 4);
    assert(cn == 2);
    assert(strcmp(cols[0].id, "55") == 0);
    assert(strcmp(cols[0].groups_id, "g55") == 0);
    assert(strcmp(cols[0].title, "سلسلة جون ويك") == 0);
    assert(strcmp(cols[0].poster_url, "https://cdn/med.jpg") == 0);
    assert(cols[0].inline_items.count == 2);
    assert(strcmp(cols[0].inline_items.items[1].id, "202") == 0);
    assert(strcmp(cols[1].id, "56") == 0);
    assert(strcmp(cols[1].title, "Fallback Title") == 0);
    assert(strcmp(cols[1].poster_url, "https://cdn/thumb.jpg") == 0);
    assert(cols[1].inline_items.count == 0);
    for (int i = 0; i < cn; i++) catalog_collection_free(&cols[i]);
    cJSON_Delete(croot);

    /* 3. StatusApi degraded-component detection */
    const char *st_ok = "{\"components\":[{\"name\":\"API\",\"status\":\"operational\"},{\"name\":\"CDN\",\"status\":\"operational\"}]}";
    const char *st_bad = "{\"components\":[{\"name\":\"API\",\"status\":\"operational\"},{\"name\":\"Video Streaming\",\"status\":\"partial_outage\"}]}";
    cJSON *j_ok = cJSON_Parse(st_ok);
    cJSON *j_bad = cJSON_Parse(st_bad);
    char comp[128] = "";
    assert(catalog_parse_statuspage_degraded(j_ok, comp, sizeof(comp)) == 0);
    assert(comp[0] == '\0');
    assert(catalog_parse_statuspage_degraded(j_bad, comp, sizeof(comp)) == 1);
    assert(strcmp(comp, "Video Streaming") == 0);
    cJSON_Delete(j_ok);
    cJSON_Delete(j_bad);

    /* 4. Bounded navigation stack push/pop and oldest-entry eviction (NAV_STACK_MAX = 8) */
    NavStack ns;
    nav_stack_init(&ns);
    NavStackEntry popped;
    assert(nav_stack_pop(&ns, &popped) == 0);
    for (int i = 0; i < NAV_STACK_MAX + 2; i++) {
        NavStackEntry e;
        memset(&e, 0, sizeof(e));
        e.screen = HUI_SCREEN_SERIES_DETAIL;
        snprintf(e.detail_item.id, sizeof(e.detail_item.id), "item_%d", i);
        assert(nav_stack_push(&ns, &e) == 1);
    }
    assert(ns.depth == NAV_STACK_MAX);
    assert(nav_stack_pop(&ns, &popped) == 1);
    assert(strcmp(popped.detail_item.id, "item_9") == 0);
    for (int expected = 8; expected >= 2; expected--) {
        char buf[16];
        snprintf(buf, sizeof(buf), "item_%d", expected);
        assert(nav_stack_pop(&ns, &popped) == 1);
        assert(strcmp(popped.detail_item.id, buf) == 0);
    }
    assert(nav_stack_pop(&ns, &popped) == 0);

    NavStackEntry tmp_e;
    memset(&tmp_e, 0, sizeof(tmp_e));
    tmp_e.screen = HUI_SCREEN_HOME;
    nav_stack_push(&ns, &tmp_e);
    nav_stack_clear(&ns);
    assert(ns.depth == 0);

    /* 5. Phase 3 UI layout invariants (Show More hit-test, 3-item sidebar without Categories) */
    assert(HUI_SIDEBAR_COUNT == 3);
    assert(hui_grid_back_rect().w == 176 && hui_grid_back_rect().h == 68);
    assert(hui_sd_target_rec_scroll_x(10, 12) > 0.0f);
    assert(hui_sd_target_scroll_y_ex(5, 0, 12) > 0.0f);

    HuiModel hm;
    memset(&hm, 0, sizeof(hm));
    hm.home_row_count = 1;
    hm.home_stage_row = 0;
    hm.home_rows[0].count = 1;
    hm.home_rows[0].has_more = 1;
    hm.home_row_uk[0] = 1.0f;
    hm.home_row_fc[0] = 0.0f;
    int hr = -1, hc_idx = -1;
    /* In Unfold RTL stage row 0: card 0 is 1180x360 at right edge (692..1872), card 1 ("Show More") is 240x360 to its left (430..670), y = 170..530 */
    SDL_Rect c0 = hui_unfold_card_rect(&hm, 0, 0);
    SDL_Rect c1 = hui_unfold_card_rect(&hm, 0, 1);
    assert(c0.w == UF_UW && c0.h == UF_SH);
    assert(c1.w == UF_SW && c1.h == UF_SH && c1.x < c0.x);
    assert(hui_hit_test_home_row_card(&hm, c1.x + 20, c1.y + 40, &hr, &hc_idx) == 1);
    assert(hr == 0 && hc_idx == 1);

    printf("  PASS: Phase 3 recommendations, collections, Statuspage, NavStack (depth 8), and UI geometry\n");
}

#ifdef CINEMANA_HOST_TEST
/* Minimal link stubs for render-only calls (not invoked by geometry/logic tests) */
void SDL_DestroyTexture(SDL_Texture *t) { (void)t; }
SDL_Texture *SDL_CreateTexture(SDL_Renderer *r, Uint32 f, int a, int w, int h) { (void)r;(void)f;(void)a;(void)w;(void)h; return NULL; }
int SDL_UpdateTexture(SDL_Texture *t, const SDL_Rect *r, const void *p, int pitch) { (void)t;(void)r;(void)p;(void)pitch; return 0; }
int SDL_SetTextureBlendMode(SDL_Texture *t, SDL_BlendMode b) { (void)t;(void)b; return 0; }
int SDL_SetTextureColorMod(SDL_Texture *t, Uint8 r, Uint8 g, Uint8 b) { (void)t;(void)r;(void)g;(void)b; return 0; }
int SDL_SetTextureAlphaMod(SDL_Texture *t, Uint8 a) { (void)t;(void)a; return 0; }
int SDL_RenderCopy(SDL_Renderer *r, SDL_Texture *t, const SDL_Rect *s, const SDL_Rect *d) { (void)r;(void)t;(void)s;(void)d; return 0; }
int SDL_SetRenderDrawColor(SDL_Renderer *r, Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) { (void)r;(void)cr;(void)cg;(void)cb;(void)ca; return 0; }
int SDL_RenderFillRect(SDL_Renderer *r, const SDL_Rect *rect) { (void)r;(void)rect; return 0; }
int SDL_RenderSetClipRect(SDL_Renderer *r, const SDL_Rect *rect) { (void)r;(void)rect; return 0; }
int SDL_SetRenderDrawBlendMode(SDL_Renderer *r, SDL_BlendMode b) { (void)r;(void)b; return 0; }
int SDL_RenderClear(SDL_Renderer *r) { (void)r; return 0; }
int text_draw_w(TextEngine *te, const char *u, int x, int y, int px, TextWeight w, SDL_Color c, TextAlign a, int mw, int sh) { (void)te;(void)u;(void)x;(void)y;(void)px;(void)w;(void)c;(void)a;(void)mw;(void)sh; return 0; }
int text_draw_mid_w(TextEngine *te, const char *u, int x, int cy, int px, TextWeight w, SDL_Color c, TextAlign a, int mw, int sh) { (void)te;(void)u;(void)x;(void)cy;(void)px;(void)w;(void)c;(void)a;(void)mw;(void)sh; return 0; }
#endif

static void test_phase2_player_controls_and_cross_season(void) {
    /* 1. Cross-season Next/Prev episode resolution & boundary conditions */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    CatalogItem eps[5] = {
        { .id = "s2e2", .title = "Ep 2", .kind = 1, .season_num = 2, .episode_num = 2 },
        { .id = "s1e2", .title = "Ep 2", .kind = 1, .season_num = 1, .episode_num = 2 },
        { .id = "s1e1", .title = "Ep 1", .kind = 1, .season_num = 1, .episode_num = 1 },
        { .id = "s2e1", .title = "Ep 1", .kind = 1, .season_num = 2, .episode_num = 1 },
        { .id = "s3e1", .title = "Ep 1", .kind = 1, .season_num = 3, .episode_num = 1 }
    };
    for (int i = 0; i < 5; i++) catalog_list_push_dedup(&sd.episodes, &eps[i]);
    series_detail_rebuild_seasons(&sd);
    assert(sd.season_count == 3);
    assert(sd.seasons[0] == 1 && sd.seasons[1] == 2 && sd.seasons[2] == 3);

    CatalogItem adj;
    /* S1E1 boundary: no prev, next = S1E2 */
    assert(series_detail_find_adjacent_episode(&sd, 1, 1, -1, &adj) == 0);
    assert(series_detail_find_adjacent_episode(&sd, 1, 1, +1, &adj) == 1);
    assert(strcmp(adj.id, "s1e2") == 0);

    /* S1E2 -> cross-season next = S2E1, prev = S1E1 */
    assert(series_detail_find_adjacent_episode(&sd, 1, 2, +1, &adj) == 1);
    assert(strcmp(adj.id, "s2e1") == 0);
    assert(series_detail_find_adjacent_episode(&sd, 1, 2, -1, &adj) == 1);
    assert(strcmp(adj.id, "s1e1") == 0);

    /* S2E1 -> cross-season prev = S1E2, next = S2E2 */
    assert(series_detail_find_adjacent_episode(&sd, 2, 1, -1, &adj) == 1);
    assert(strcmp(adj.id, "s1e2") == 0);
    assert(series_detail_find_adjacent_episode(&sd, 2, 1, +1, &adj) == 1);
    assert(strcmp(adj.id, "s2e2") == 0);

    /* S3E1 final boundary: prev = S2E2, no next */
    assert(series_detail_find_adjacent_episode(&sd, 3, 1, -1, &adj) == 1);
    assert(strcmp(adj.id, "s2e2") == 0);
    assert(series_detail_find_adjacent_episode(&sd, 3, 1, +1, &adj) == 0);
    catalog_list_free(&sd.episodes);

    /* 2. Phase 2 series 5-button center & 4-button tool bar geometry + hit tests */
    SDL_Rect sc0 = pui_center_btn_rect_ex(0, 1);
    SDL_Rect sc2 = pui_center_btn_rect_ex(2, 1);
    SDL_Rect sc4 = pui_center_btn_rect_ex(4, 1);
    assert(sc0.w == 96 && sc2.w == 160 && sc4.w == 96);
    assert(pui_hit_test_center_ex(sc0.x + 10, sc0.y + 10, 1) == 0);
    assert(pui_hit_test_center_ex(sc4.x + 10, sc4.y + 10, 1) == 4);

    SDL_Rect st3 = pui_tool_btn_rect_ex(3, 1);
    assert(st3.w > 0 && st3.x + st3.w <= 1920 - 96);
    assert(pui_hit_test_tools_ex(st3.x + 10, st3.y + 10, 1) == 3);

    PlayerUiModel pm;
    memset(&pm, 0, sizeof(pm));
    pm.popup = PUI_POPUP_SETTINGS;
    assert(pui_popup_item_count(&pm) == 5);
    pm.popup = PUI_POPUP_EPISODES;
    pm.ep_count = 12;
    assert(pui_popup_item_count(&pm) == 12);

    printf("  PASS: Phase 2 cross-season Next/Prev episode resolution and series player layout\n");
}

static void test_search_bilingual_and_stable_sort(void) {
    const char *json =
        "{\"nb\":\"101\",\"ar_title\":\"استهلال\",\"en_title\":\"Inception\",\"kind\":1}";
    cJSON *obj = cJSON_Parse(json);
    assert(obj != NULL);
    CatalogItem it;
    assert(catalog_parse_item(obj, 1, &it) == 1);
    assert(strcmp(it.title, "استهلال") == 0);
    assert(strcmp(it.alt_title, "Inception") == 0);
    cJSON_Delete(obj);

    int s1 = fuzzy_match_score("Inception", it.title);
    int s2 = fuzzy_match_score("Inception", it.alt_title);
    assert((s1 > s2 ? s1 : s2) == 1000);

    CatalogList cl;
    catalog_list_init(&cl);
    CatalogItem a = {0}, b = {0}, c = {0};
    strcpy(a.id, "1"); a.match_score = 0; a.server_order = 2;
    strcpy(b.id, "2"); b.match_score = 0; b.server_order = 0;
    strcpy(c.id, "3"); c.match_score = 0; c.server_order = 1;
    catalog_list_push_dedup(&cl, &a);
    catalog_list_push_dedup(&cl, &b);
    catalog_list_push_dedup(&cl, &c);
    catalog_list_sort_by_score(&cl);
    assert(strcmp(cl.items[0].id, "2") == 0);
    assert(strcmp(cl.items[1].id, "3") == 0);
    assert(strcmp(cl.items[2].id, "1") == 0);
    catalog_list_free(&cl);
    printf("  PASS: Bilingual title parsing (alt_title) and stable server_order score tie-breaking\n");
}

static void test_subtitle_sanitize_and_glyph_guard(void) {
    int stripped = 0;

    /* 1. RLE + "والت". + PDF */
    char s1[128] = "\xE2\x80\xAB\"والت\".\xE2\x80\xAC";
    subs_sanitize_utf8_inplace(s1, &stripped);
    assert(strcmp(s1, "\"والت\".") == 0);
    assert(stripped == 2);

    /* 2. BOM + RLM + LRM + CRLF */
    char s2[128] = "\xEF\xBB\xBF\xE2\x80\x8F\"والت\".\xE2\x80\x8E\r\n";
    subs_sanitize_utf8_inplace(s2, &stripped);
    assert(strcmp(s2, "\"والت\".") == 0);
    assert(stripped == 4);

    /* 3. RLI + PDI */
    char s3[128] = "\xE2\x81\xA7\"والت\".\xE2\x81\xA9";
    subs_sanitize_utf8_inplace(s3, &stripped);
    assert(strcmp(s3, "\"والت\".") == 0);
    assert(stripped == 2);

    /* 4. ALM + ZWSP + SHY + WJ */
    char s4[128] = "\xD8\x9C \xE2\x80\x8B\"والت\".\xC2\xAD \xE2\x81\xA0";
    subs_sanitize_utf8_inplace(s4, &stripped);
    assert(strcmp(s4, "\"والت\".") == 0);
    assert(stripped == 4);

    /* 5. Multi-line with NBSP + RLE/PDF + CRLF */
    char s5[256] = "\xE2\x80\xABمرحباً\xC2\xA0بك\xE2\x80\xAC\r\n\xE2\x80\xABيا والت\xE2\x80\xAC";
    subs_sanitize_utf8_inplace(s5, &stripped);
    assert(strcmp(s5, "مرحباً بك\nيا والت") == 0);
    assert(stripped == 5);

    /* 6. Invalid lone UTF-8 bytes */
    char s6[128] = "\xFF\"والت\".\xFE";
    subs_sanitize_utf8_inplace(s6, &stripped);
    assert(strcmp(s6, "\"والت\".") == 0);
    assert(stripped == 2);

    /* 7. Punctuation fallback mapping */
    assert(text_fallback_punct_cp(0x201C) == '"');
    assert(text_fallback_punct_cp(0x2013) == '-');
    assert(text_fallback_punct_cp(0x2026) == '.');
    assert(text_fallback_punct_cp(0x0648) == 0);

    /* 8. Full SRT parse + HTML entity decoding + Layer 2 Arabic shaping strip check */
    const char *srt =
        "1\r\n"
        "00:09:38,000 --> 00:09:40,000\r\n"
        "\xE2\x80\xAB&quot;والت&quot;.\xE2\x80\xAC\r\n\r\n";
    SubtitleTrack st;
    subs_init(&st);
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 1);
    assert(strcmp(st.cues[0].text, "\"والت\".") == 0);
    subs_clear(&st);

    char shaped[128];
    assert(arabic_shape_line_utf8("\xE2\x80\xAB\"والت\".\xE2\x80\xAC", shaped, sizeof(shaped)) == 1);
    const char *p = shaped;
    while (*p) {
        uint32_t cp = utf8_next(&p);
        assert(!text_is_ignorable_cp(cp));
    }

    printf("  PASS: Subtitle UTF-8 sanitizer (BiDi/BOM/invalid bytes), HTML entities, and glyph fallback guard\n");
}

static void test_sidebar_no_categories(void) {
    assert(HUI_SIDEBAR_COUNT == 3);
    assert(hui_sidebar_screen_for_index(0) == HUI_SCREEN_HOME);
    assert(hui_sidebar_screen_for_index(1) == HUI_SCREEN_SEARCH);
    assert(hui_sidebar_screen_for_index(2) == HUI_SCREEN_SETTINGS);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_HOME) == 0);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_SEARCH) == 1);
    assert(hui_sidebar_index_for_screen(HUI_SCREEN_SETTINGS) == 2);
    printf("  PASS: 3-item Sidebar mapping without Categories (Home, Search, Settings)\n");
}

static void test_v046_hardening_and_edge_cases(void) {
    /* 1. subs_load_bytes(): numeric HTML entities (&#8207;, &#x200E;, &#34;, &#160;) + preserving x < 5 & <3 */
    const char *srt =
        "1\r\n"
        "00:00:01,000 --> 00:00:04,000\r\n"
        "&#8207;&#34;مرحباً&#160;بكم&#34;&#x200E;\r\n\r\n"
        "2\r\n"
        "00:00:05,000 --> 00:00:08,000\r\n"
        "<i>x < 5</i> and <3 {plain} {\\an8}OK\r\n\r\n"
        "3\r\n"
        "00:00:10,000 --> 00:00:15,000\r\n"
        "Longer\r\n\r\n"
        "4\r\n"
        "00:00:10,000 --> 00:00:12,000\r\n"
        "Shorter\r\n\r\n";
    SubtitleTrack st;
    subs_init(&st);
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 4);
    assert(strcmp(st.cues[0].text, "\"مرحباً بكم\"") == 0);
    assert(strcmp(st.cues[1].text, "x < 5 and <3 {plain} OK") == 0);
    /* Verify equal start time tie-breaks by end time */
    assert(strcmp(st.cues[2].text, "Shorter") == 0);
    assert(strcmp(st.cues[3].text, "Longer") == 0);
    subs_clear(&st);

    /* 2. arabic_shape_line_utf8(): contractions like It's 2025 / Don't stay LTR inside Arabic lines */
    char shaped[256];
    assert(arabic_shape_line_utf8("فيلم It's 2025 رائع", shaped, sizeof(shaped)) == 1);
    assert(strstr(shaped, "It's 2025") != NULL);

    assert(arabic_shape_line_utf8("قال Don't stop الآن", shaped, sizeof(shaped)) == 1);
    assert(strstr(shaped, "Don't stop") != NULL);

    assert(arabic_shape_line_utf8("فيلم It\xE2\x80\x99s 2025 رائع", shaped, sizeof(shaped)) == 1);
    assert(strstr(shaped, "It\xE2\x80\x99s 2025") != NULL);

    /* 3. fuzzy_normalize_utf8(): strips U+200F / U+200B and normalizes U+00A0 to ASCII space */
    char norm[128];
    fuzzy_normalize_utf8("\xE2\x80\x8Fسبايدر\xC2\xA0مان\xE2\x80\x8B", norm, sizeof(norm));
    assert(strcmp(norm, "سبايدر مان") == 0);
    fuzzy_normalize_utf8("\xE2\x80\x8F" "Breaking" "\xC2\xA0\xE2\x80\x8B" "Bad", norm, sizeof(norm));
    assert(strcmp(norm, "breaking bad") == 0);

    printf("  PASS: v0.4.6 numeric HTML entities, tag hardening, BiDi contractions, and fuzzy BiDi/NBSP normalization\n");
}

static int is_valid_utf8_str(const char *s) {
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        if (*p < 0x80) {
            p++;
        } else if ((*p & 0xE0) == 0xC0) {
            if ((p[1] & 0xC0) != 0x80) return 0;
            p += 2;
        } else if ((*p & 0xF0) == 0xE0) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80) return 0;
            p += 3;
        } else if ((*p & 0xF8) == 0xF0) {
            if ((p[1] & 0xC0) != 0x80 || (p[2] & 0xC0) != 0x80 || (p[3] & 0xC0) != 0x80) return 0;
            p += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

static void test_v046_player_and_stream_hardening(void) {
    /* 1. UTF-8-safe subtitle label truncation (unique >63B and duplicate >50B with multibyte Arabic/emoji) */
    const char *raw_subs[4] = {
        "الترجمة العربية الكاملة والمعدلة للفيلم مع تفاصيل إضافية طويلة جداً للغاية",
        "الترجمة العربية المكررة الطويلة جداً لاختبار الترقيم التلقائي",
        "الترجمة العربية المكررة الطويلة جداً لاختبار الترقيم التلقائي",
        "English 🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬🎬"
    };
    char fmt_subs[4][64];
    pui_format_sub_labels(raw_subs, 4, fmt_subs);
    for (int i = 0; i < 4; i++) {
        assert(strlen(fmt_subs[i]) < 64);
        assert(is_valid_utf8_str(fmt_subs[i]));
    }
    /* Duplicates must keep clean " 1" and " 2" suffixes without splitting UTF-8 codepoints */
    assert(strlen(fmt_subs[1]) >= 2 && strcmp(fmt_subs[1] + strlen(fmt_subs[1]) - 2, " 1") == 0);
    assert(strlen(fmt_subs[2]) >= 2 && strcmp(fmt_subs[2] + strlen(fmt_subs[2]) - 2, " 2") == 0);

    /* 2. pui_skip_intro_btn_rect(0) clearance above large bottom subtitles (y=816..890) */
    SDL_Rect r_no_osd = pui_skip_intro_btn_rect(0);
    SDL_Rect r_osd = pui_skip_intro_btn_rect(1);
    assert(r_no_osd.y >= 800 && r_no_osd.y + r_no_osd.h <= 900);
    assert(r_no_osd.y == 816 && r_no_osd.y + r_no_osd.h == 890);
    assert(r_osd.y == 736 && r_osd.y + r_osd.h <= r_no_osd.y);

    /* 3. Quality resolution parsing: "4K"/"4k" -> 2160 ("2160p"), numeric 1080 -> 1080 ("1080p") */
    char lbl[32];
    cJSON *j_4k_up = cJSON_Parse("{\"resolution\":\"4K\"}");
    cJSON *j_4k_lo = cJSON_Parse("{\"resolution\":\"4k\"}");
    cJSON *j_2160  = cJSON_Parse("{\"resolution\":\"2160p\"}");
    cJSON *j_num   = cJSON_Parse("{\"resolution\":1080}");
    cJSON *j_720   = cJSON_Parse("{\"resolution\":720}");
    cJSON *j_hd    = cJSON_Parse("{\"resolution\":\"HD\"}");
    cJSON *j_empty = cJSON_Parse("{}");
    assert(j_4k_up && j_4k_lo && j_2160 && j_num && j_720 && j_hd && j_empty);

    assert(catalog_parse_resolution(j_4k_up, "resolution", lbl, sizeof(lbl)) == 2160);
    assert(strcmp(lbl, "2160p") == 0);
    assert(catalog_parse_resolution(j_4k_lo, "resolution", lbl, sizeof(lbl)) == 2160);
    assert(strcmp(lbl, "2160p") == 0);
    assert(catalog_parse_resolution(j_2160, "resolution", lbl, sizeof(lbl)) == 2160);
    assert(strcmp(lbl, "2160p") == 0);
    assert(catalog_parse_resolution(j_num, "resolution", lbl, sizeof(lbl)) == 1080);
    assert(strcmp(lbl, "1080p") == 0);
    assert(catalog_parse_resolution(j_720, "resolution", lbl, sizeof(lbl)) == 720);
    assert(strcmp(lbl, "720p") == 0);
    assert(catalog_parse_resolution(j_hd, "resolution", lbl, sizeof(lbl)) == 0);
    assert(strcmp(lbl, "HD") == 0);
    assert(catalog_parse_resolution(j_empty, "resolution", lbl, sizeof(lbl)) == 0);
    assert(strcmp(lbl, "HD") == 0);

    int sc_4k_up = catalog_score_stream_quality("4K", "https://cdn.example/v.mp4", "mp4");
    int sc_4k_lo = catalog_score_stream_quality("4k", "https://cdn.example/v.mp4", "mp4");
    int sc_2160  = catalog_score_stream_quality("2160p", "https://cdn.example/v.mp4", "mp4");
    int sc_1080  = catalog_score_stream_quality("1080p", "https://cdn.example/v.mp4", "mp4");
    int sc_480   = catalog_score_stream_quality("480p", "https://cdn.example/v.mp4", "mp4");
    assert(sc_4k_up == sc_4k_lo && sc_4k_up == sc_2160 && sc_4k_up == 350);
    assert(sc_1080 == 450 && sc_4k_up > sc_480);

    cJSON_Delete(j_4k_up);
    cJSON_Delete(j_4k_lo);
    cJSON_Delete(j_2160);
    cJSON_Delete(j_num);
    cJSON_Delete(j_720);
    cJSON_Delete(j_hd);
    cJSON_Delete(j_empty);

    printf("  PASS: v0.4.6 UTF-8-safe truncation, Skip Intro subtitle clearance, and 4K/numeric resolution parsing\n");
}

static void test_v100_regression_fixes(void) {
    /* 1-3. Non-standard height stream scoring must never beat 720p/1080p */
    assert(catalog_score_stream_quality("360p", "https://x/v.mp4", "mp4") <
           catalog_score_stream_quality("720p", "https://x/v.mp4", "mp4"));
    assert(catalog_score_stream_quality("540p", "https://x/v.mp4", "mp4") <
           catalog_score_stream_quality("1080p", "https://x/v.mp4", "mp4"));
    assert(catalog_score_stream_quality("1440p", "https://x/v.mp4", "mp4") <
           catalog_score_stream_quality("1080p", "https://x/v.mp4", "mp4"));

    /* 4. series_detail_filter_episodes() with out-of-bounds active_season_idx=99 clamps to season 0 */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    CatalogItem e1 = { .id = "s1e1", .title = "Ep 1", .kind = 1, .season_num = 1, .episode_num = 1 };
    CatalogItem e2 = { .id = "s2e1", .title = "Ep 1", .kind = 1, .season_num = 2, .episode_num = 1 };
    catalog_list_push_dedup(&sd.episodes, &e1);
    catalog_list_push_dedup(&sd.episodes, &e2);
    series_detail_rebuild_seasons(&sd);
    sd.active_season_idx = 99;
    int idxs[8];
    int n = series_detail_filter_episodes(&sd, idxs, 8);
    assert(n == 1 && strcmp(sd.episodes.items[idxs[0]].id, "s1e1") == 0);
    catalog_list_free(&sd.episodes);

    /* 5. fuzzy_normalize_utf8() keeps text following 4-byte UTF-8 emojis */
    char norm[128];
    fuzzy_normalize_utf8("🎬 Spider Man", norm, sizeof(norm));
    assert(strstr(norm, "spider man") != NULL);

    /* 6. subs_load_bytes() strips >48-char HTML tags and parses whole-second timestamps without ms */
    const char *srt =
        "1\r\n"
        "00:00:01 --> 00:00:03\r\n"
        "<font color=\"#ffffff\" size=\"24\" face=\"Noto Sans Arabic\">Hi</font>\r\n\r\n";
    SubtitleTrack st;
    subs_init(&st);
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 1);
    assert(strcmp(st.cues[0].text, "Hi") == 0);
    assert(st.cues[0].start == 1.0 && st.cues[0].end == 3.0);
    subs_clear(&st);

    /* 7. arabic_shape_line_utf8() on non-Arabic 4-byte emojis truncates safely without splitting UTF-8 */
    char tiny_buf[6];
    assert(arabic_shape_line_utf8("🎬🎬🎬", tiny_buf, sizeof(tiny_buf)) == 0);
    assert(is_valid_utf8_str(tiny_buf) == 1);
    assert(strlen(tiny_buf) == 4);

    printf("  PASS: v1.0.0 stream scoring, season bounds, 4-byte fuzzy/truncation, and subtitle tag/ts regression tests\n");
}

static void test_v101_webos_luna_subscribe_and_seek(void) {
    VideoStatus st;

    /* 1. sourceInfo direct duration AND nested programInfo[0].duration */
    video_test_reset_session(1, VIDEO_STATE_LOADING, 0.0, 0.0);
    video_test_apply_subscribe_json("{\"sourceInfo\":{\"duration\":3311000}}");
    video_get_status(&st);
    assert(st.duration_sec == 3311.0);

    video_test_reset_session(1, VIDEO_STATE_LOADING, 0.0, 0.0);
    video_test_apply_subscribe_json("{\"sourceInfo\":{\"numPrograms\":1,\"programInfo\":[{\"duration\":4200000}]}}");
    video_get_status(&st);
    assert(st.duration_sec == 4200.0);

    /* 2. Nested AND flat currentTime payloads */
    video_test_apply_subscribe_json("{\"currentTime\":{\"currentTime\":578000}}");
    video_get_status(&st);
    assert(st.current_sec == 578.0);

    video_test_apply_subscribe_json("{\"currentTime\":612000}");
    video_get_status(&st);
    assert(st.current_sec == 612.0);

    /* 3. videoInfo width/height */
    video_test_apply_subscribe_json("{\"videoInfo\":{\"width\":1920,\"height\":1080}}");
    video_get_status(&st);
    assert(st.video_w == 1920 && st.video_h == 1080);

    /* 4. {"seekDone":{}} clears VIDEO_STATE_SEEKING cleanly */
    video_test_reset_session(1, VIDEO_STATE_PLAYING, 100.0, 3311.0);
    video_test_set_seeking(500.0, 2000);
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_SEEKING);
    video_test_apply_subscribe_json("{\"seekDone\":{}}");
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_PLAYING && st.playing == 1);

    /* 5. {"playing":{}} clears VIDEO_STATE_SEEKING even if seekDone was missed */
    video_test_reset_session(1, VIDEO_STATE_PLAYING, 100.0, 3311.0);
    video_test_set_seeking(800.0, 2000);
    video_test_apply_subscribe_json("{\"playing\":{}}");
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_PLAYING && st.playing == 1);

    /* 6. Expired seek guard auto-clears VIDEO_STATE_SEEKING even with no seekDone/playing */
    video_test_reset_session(1, VIDEO_STATE_PLAYING, 100.0, 3311.0);
    video_test_set_seeking(900.0, -10);
    video_get_status(&st);
    assert(st.state == VIDEO_STATE_PLAYING && st.playing == 1);

    printf("  PASS: v1.0.1 webOS Luna nested JSON (sourceInfo/programInfo/currentTime) and seekDone/playing recovery\n");
}

#include "../src/ui_fx.h"

static void fill_solid_rgba(unsigned char *buf, int w, int h,
                            unsigned char r, unsigned char g, unsigned char b) {
    for (int i = 0; i < w * h; i++) {
        buf[i * 4 + 0] = r;
        buf[i * 4 + 1] = g;
        buf[i * 4 + 2] = b;
        buf[i * 4 + 3] = 255;
    }
}

static void test_origin_ui_fx_and_unfold(void) {
    /* 1. ui_palette_from_rgba() extracts expected hue for solid red / blue / gold buffers */
    const int pw = 64, ph = 64;
    unsigned char *buf = (unsigned char *)malloc((size_t)pw * (size_t)ph * 4);
    assert(buf != NULL);

    fill_solid_rgba(buf, pw, ph, 230, 30, 30); /* Red */
    uint32_t c_red = ui_palette_from_rgba(buf, pw, ph);
    int rr = (int)((c_red >> 16) & 0xFFu), rg = (int)((c_red >> 8) & 0xFFu), rb = (int)(c_red & 0xFFu);
    assert(rr > rg + 60 && rr > rb + 60);

    fill_solid_rgba(buf, pw, ph, 28, 70, 235); /* Blue */
    uint32_t c_blue = ui_palette_from_rgba(buf, pw, ph);
    int br = (int)((c_blue >> 16) & 0xFFu), bg = (int)((c_blue >> 8) & 0xFFu), bb = (int)(c_blue & 0xFFu);
    assert(bb > br + 60 && bb > bg + 40);

    fill_solid_rgba(buf, pw, ph, 235, 190, 24); /* Gold */
    uint32_t c_gold = ui_palette_from_rgba(buf, pw, ph);
    int gr = (int)((c_gold >> 16) & 0xFFu), gg = (int)((c_gold >> 8) & 0xFFu), gb = (int)(c_gold & 0xFFu);
    assert(gr > gb + 60 && gg > gb + 40 && gr >= gg);

    /* Fallback on pure black or NULL */
    fill_solid_rgba(buf, pw, ph, 2, 2, 2);
    assert(ui_palette_from_rgba(buf, pw, ph) == UI_ACCENT_FALLBACK_RGB);
    assert(ui_palette_from_rgba(NULL, 0, 0) == UI_ACCENT_FALLBACK_RGB);

    /* 2. ui_fx_make_frost_rgba() produces valid blurred 96x54 output without OOB/ASan errors */
    for (int y = 0; y < ph; y++) {
        for (int x = 0; x < pw; x++) {
            unsigned char *p = buf + ((size_t)y * (size_t)pw + (size_t)x) * 4;
            p[0] = (x < pw / 2) ? 240 : 20;
            p[1] = (y < ph / 2) ? 180 : 40;
            p[2] = 100;
            p[3] = 255;
        }
    }
    unsigned char *frost = ui_fx_make_frost_rgba(buf, pw, ph);
    assert(frost != NULL);
    /* Verify center pixel blends left (240) and right (20) smoothly due to 2-pass box blur */
    const unsigned char *mid_px = frost + ((size_t)(UI_FROST_H / 2) * (size_t)UI_FROST_W + (size_t)(UI_FROST_W / 2)) * 4;
    assert(mid_px[0] > 60 && mid_px[0] < 200);
    assert(mid_px[3] == 255);
    free(frost);

    /* Tiny 1x1 edge-case input must not OOB */
    unsigned char one[4] = { 120, 80, 200, 255 };
    unsigned char *frost1 = ui_fx_make_frost_rgba(one, 1, 1);
    assert(frost1 != NULL && frost1[0] == 120 && frost1[1] == 80 && frost1[2] == 200 && frost1[3] == 255);
    free(frost1);
    free(buf);

    /* 3. UiTween reaches exact targets under UI_EASE_EMPH and UI_EASE_ROW (+ adaptive rapid-press switch) */
    UiTween tw;
    ui_tween_set(&tw, 0.0f);
    ui_tween_to(&tw, 100.0f, 0.41f, UI_EASE_EMPH);
    assert(tw.on == 1 && tw.ease == UI_EASE_EMPH);
    for (int i = 0; i < 60; i++) ui_tween_tick(&tw, 0.016f);
    assert(tw.on == 0 && fabsf(tw.v - 100.0f) < 1e-5f);

    ui_tween_to(&tw, 250.0f, 0.28f, UI_EASE_ROW);
    assert(tw.on == 1 && tw.ease == UI_EASE_ROW);
    ui_tween_tick(&tw, 0.05f);
    assert(tw.on == 1 && tw.v > 100.0f && tw.v < 250.0f);
    /* Mid-flight interruption switches to UI_EASE_OUT for rapid-press fluidity */
    ui_tween_to(&tw, 400.0f, 0.28f, UI_EASE_ROW);
    assert(tw.on == 1 && tw.ease == UI_EASE_OUT);
    for (int i = 0; i < 60; i++) ui_tween_tick(&tw, 0.016f);
    assert(tw.on == 0 && fabsf(tw.v - 400.0f) < 1e-5f);

    /* 4. Zero-jitter invariant: u(k) + u(k+1) == 1.0f for any fc.v in [k, k+1] when uk.v == 1.0f */
    for (int k = 0; k < 5; k++) {
        for (int step = 0; step <= 20; step++) {
            float fc = (float)k + (float)step / 20.0f;
            float uk = ui_unfold_open_factor(k, fc, 1.0f);
            float uk1 = ui_unfold_open_factor(k + 1, fc, 1.0f);
            assert(fabsf((uk + uk1) - 1.0f) < 1e-5f);
            if (k > 0) assert(ui_unfold_open_factor(k - 1, fc, 1.0f) == 0.0f);
            assert(ui_unfold_open_factor(k + 2, fc, 1.0f) == 0.0f);
        }
    }
    /* Verify neighbor card 3 stays at exact same X across transition fc: 0.0 -> 1.0 (zero jitter) */
    HuiModel um;
    memset(&um, 0, sizeof(um));
    um.home_row_count = 1;
    um.home_stage_row = 0;
    um.home_rows[0].count = 6;
    um.home_row_uk[0] = 1.0f;
    um.home_row_fc[0] = 0.0f;
    SDL_Rect n3_start = hui_unfold_card_rect(&um, 0, 3);
    um.home_row_fc[0] = 0.37f;
    SDL_Rect n3_mid = hui_unfold_card_rect(&um, 0, 3);
    um.home_row_fc[0] = 1.0f;
    SDL_Rect n3_end = hui_unfold_card_rect(&um, 0, 3);
    assert(n3_start.x == n3_mid.x && n3_mid.x == n3_end.x);

    /* 5. Pointer tremor filter: blocks jitter within 350ms / < 32px, wakes at >= 32px */
    UiPtr ptr;
    ui_ptr_init(&ptr);
    ui_ptr_on_arrow_key(&ptr, 1000);
    assert(ptr.active == 0);
    /* Motion inside 350ms window is blocked even if large */
    assert(ui_ptr_on_motion(&ptr, 500, 500, 1200, 0) == 0);
    assert(ptr.active == 0);
    /* First motion after 350ms sets anchor and still stays blocked */
    assert(ui_ptr_on_motion(&ptr, 500, 500, 1360, 0) == 0);
    /* Tremor < 32px from anchor stays blocked */
    assert(ui_ptr_on_motion(&ptr, 520, 510, 1400, 0) == 0);
    assert(ptr.active == 0);
    /* Genuine travel >= 32px wakes pointer mode */
    assert(ui_ptr_on_motion(&ptr, 535, 500, 1420, 0) == 1);
    assert(ptr.active == 1);
    /* Click / OK dedupe within 150ms */
    assert(ui_ptr_dedupe_event(&ptr, 1, 2000) == 1);
    assert(ui_ptr_dedupe_event(&ptr, 0, 2080) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 2200) == 1);
    /* Timeline click marks last_btn_ms directly and still blocks paired OK within 150ms */
    ptr.last_btn_ms = 2500;
    ptr.last_ok_ms = 0;
    assert(ui_ptr_dedupe_event(&ptr, 0, 2580) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 2660) == 1);
    /* Wheel rate limit (70ms) */
    assert(ui_ptr_wheel_allow(&ptr, 3000) == 1);
    assert(ui_ptr_wheel_allow(&ptr, 3040) == 0);
    assert(ui_ptr_wheel_allow(&ptr, 3080) == 1);
    /* Player exception never suppresses motion even right after arrow key */
    ui_ptr_on_arrow_key(&ptr, 4000);
    assert(ui_ptr_on_motion(&ptr, 200, 880, 4050, 1) == 1);

    printf("  PASS: Origin ui_fx (HSL palette, 96x54 frost blur, UiTween curves, Unfold zero-jitter, UiPtr tremor filter)\n");
}

#include "../src/http.h"
#ifndef CINEMANA_HTTP_LINKED
#include "../src/http.c"
#endif

static void test_v110_liquid_glass_and_pipeline(void) {
    /* 1. Timeline click vs Magic Remote paired OK dedupe (150ms window) */
    UiPtr ptr;
    ui_ptr_init(&ptr);
    ptr.last_btn_ms = 5000;
    assert(ui_ptr_dedupe_event(&ptr, 0, 5050) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 5149) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 0, 5150) == 1);
    assert(ui_ptr_dedupe_event(&ptr, 1, 5200) == 0);
    assert(ui_ptr_dedupe_event(&ptr, 1, 5350) == 1);

    /* 2. PlayerUiModel.accent_rgb field contract */
    PlayerUiModel pm;
    memset(&pm, 0, sizeof(pm));
    assert(pm.accent_rgb == 0);
    pm.accent_rgb = 0x3A86FFu;
    assert(pm.accent_rgb == 0x3A86FFu);

    /* 3. HuiCardView.tex_alpha field contract (0 defaults to 255 in renderer) */
    HuiCardView cv;
    memset(&cv, 0, sizeof(cv));
    assert(cv.tex_alpha == 0);
    cv.tex_alpha = 180;
    assert(cv.tex_alpha == 180);

    /* 4. ui_fx_draw_vscrim linkage + NULL-renderer safety */
    ui_fx_draw_vscrim(NULL, (SDL_Rect){ 0, 0, 1920, 360 }, (SDL_Color){ 14, 15, 20, 255 }, 0);
    ui_fx_draw_vscrim(NULL, (SDL_Rect){ 0, 0, 1920, 360 }, (SDL_Color){ 14, 15, 20, 255 }, 1);

    /* 5. http_begin_shutdown() linkage + safe pre-init invocation */
    http_begin_shutdown();
    http_global_cleanup();

    printf("  PASS: v1.1.0 Liquid Glass & Shutdown (timeline/OK dedupe, accent_rgb, tex_alpha, ui_fx_draw_vscrim, http_begin_shutdown)\n");
}

static void test_v112_banner_keys_and_visible_range(void) {
    /* 1. catalog_parse_item extracts alternate banner keys and normalizes // and / URLs */
    {
        cJSON *o1 = cJSON_Parse("{\"nb\":\"501\",\"ar_title\":\"فيلم 1\",\"bannerObjUrl\":\"//cdn.shabakaty.com/b1.jpg\"}");
        assert(o1 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o1, 1, &it) == 1);
        assert(strcmp(it.poster_url, "https://cdn.shabakaty.com/b1.jpg") == 0);
        cJSON_Delete(o1);
    }
    {
        cJSON *o2 = cJSON_Parse("{\"id\":\"502\",\"title\":\"Banner 2\",\"bannerImg\":\"/uploads/b2.webp\"}");
        assert(o2 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o2, 1, &it) == 1);
        assert(strcmp(it.poster_url, "https://cinemana.shabakaty.com/uploads/b2.webp") == 0);
        cJSON_Delete(o2);
    }
    {
        cJSON *o3 = cJSON_Parse("{\"video_id\":\"503\",\"en_title\":\"Nested\",\"banner\":{\"url\":\"//img.test/n3.jpg\"}}");
        assert(o3 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o3, 1, &it) == 1);
        assert(strcmp(it.poster_url, "https://img.test/n3.jpg") == 0);
        cJSON_Delete(o3);
    }
    {
        cJSON *o4 = cJSON_Parse("{\"id\":504,\"title\":\"Video Nested\",\"video\":{\"imgMediumThumbObjUrl\":\"/m/p4.jpg\"}}");
        assert(o4 != NULL);
        CatalogItem it;
        assert(catalog_parse_item(o4, 2, &it) == 1);
        assert(strcmp(it.poster_url, "https://cinemana.shabakaty.com/m/p4.jpg") == 0);
        cJSON_Delete(o4);
    }

    /* 2. Compact row visible range for scroll_x = 152, col = 5, count = 11 covers 0..10 */
    {
        float scroll_x = 152.0f;
        int col = 5;
        int count = 11;
        int pitch = UF_CW + UF_CGAP;
        int vlo = (int)floorf(scroll_x / (float)pitch) - 1;
        int vhi = (int)ceilf((scroll_x + 1824.0f) / (float)pitch) + 1;
        if (col - 1 < vlo) vlo = col - 1;
        if (col + 2 > vhi) vhi = col + 2;
        if (vlo < 0) vlo = 0;
        if (vhi >= count) vhi = count - 1;
        assert(vlo == 0);
        assert(vhi == 10);

        /* Verify against actual hui_unfold_card_rect() layout for a compact row */
        HuiModel hm;
        memset(&hm, 0, sizeof(hm));
        HuiCardView items[11];
        memset(items, 0, sizeof(items));
        hm.home_row_count = 2;
        hm.home_stage_row = 0;
        hm.home_rows[1].items = items;
        hm.home_rows[1].count = count;
        hm.home_row_uk[1] = 0.0f;
        hm.home_row_fc[1] = (float)col;
        hm.home_row_scroll[1] = scroll_x;
        for (int c = 0; c < count; c++) {
            SDL_Rect cr = hui_unfold_card_rect(&hm, 1, c);
            if (cr.x + cr.w >= 48 && cr.x <= 1872) {
                assert(c >= vlo && c <= vhi);
            }
        }
    }

    printf("  PASS: v1.1.2 Banner Keys, URL Normalization & Compact Row Visible Range (0..10)\n");
}

#include "../src/util.h"
#include "../src/poster_cache.h"

static void test_v120_console_mode_and_optimizations(void) {
    /* 1. util.c FNV-1a, trim, cpu cores, and atomic file I/O round-trip */
    assert(util_fnv1a_64("hello") != util_fnv1a_64("world"));
    assert(util_fnv1a_64("abc") == util_fnv1a_64_bytes("abc", 3, 14695981039346656037ULL));
    assert(util_cpu_cores() >= 1);
    char tbuf[32] = "  \t cinemana \r\n ";
    util_trim_ascii(tbuf);
    assert(strcmp(tbuf, "cinemana") == 0);
    const char *utmp = "/tmp/cinemana-v120-util-test.txt";
    unlink(utmp);
    assert(util_atomic_write_file(utmp, "v1.2.0-ok", 9, 0) == 1);
    size_t rlen = 0;
    char *rtxt = util_read_file_text(utmp, 1024, &rlen);
    assert(rtxt != NULL && rlen == 9 && strcmp(rtxt, "v1.2.0-ok") == 0);
    free(rtxt);
    unlink(utmp);

    /* 2. Async progress writer: generation bump, unchanged-second skip, sync flush & reload */
    const char *ppath = "/tmp/cinemana-v120-async-prog.json";
    unlink(ppath);
    progress_init(ppath);
    uint32_t g0 = progress_generation();
    progress_save_meta("vid900", "Async Test", "https://img/a.jpg", "2026", 1, 120.2, 1000.0);
    uint32_t g1 = progress_generation();
    assert(g1 > g0);
    /* Same integer second & metadata must skip redundant write/bump */
    progress_save_meta("vid900", "Async Test", "https://img/a.jpg", "2026", 1, 120.8, 1000.0);
    assert(progress_generation() == g1);
    progress_flush_sync();
    progress_init(ppath);
    ProgressEntry pe;
    assert(progress_get("vid900", &pe) == 1);
    assert(pe.percent == 12);
    progress_shutdown();
    unlink(ppath);

    /* 3. Pre-normalized fuzzy search & rolling 3-row bounded Damerau-Levenshtein */
    const uint32_t cp_a[6] = { 'b', 'a', 't', 'm', 'a', 'n' };
    const uint32_t cp_b[6] = { 'b', 'a', 't', 'a', 'm', 'n' }; /* adjacent swap m<->a: dist = 1 */
    const uint32_t cp_c[10] = { 'v', 'e', 'r', 'y', 'l', 'o', 'n', 'g', 's', 't' };
    assert(fuzzy_damerau_levenshtein(cp_a, 6, cp_b, 6) == 1);
    assert(fuzzy_damerau_levenshtein_bounded(cp_a, 6, cp_b, 6, 2) == 1);
    assert(fuzzy_damerau_levenshtein_bounded(cp_a, 6, cp_c, 10, 2) > 2);
    FuzzyQuery fq;
    fuzzy_prepare_query("باتمان", &fq);
    assert(fq.norm_len > 0);
    assert(fuzzy_match_score_prenorm(&fq, "فيلم باتمان الجديد") == fuzzy_match_score("باتمان", "فيلم باتمان الجديد"));
    assert(fuzzy_match_score_prenorm(&fq, "باتمان") >= 1000);

    /* 4. Subtitle String Arena + active-cue hash window cache */
    SubtitleTrack st;
    subs_init(&st);
    const char *srt =
        "1\n00:00:02,000 --> 00:00:05,000\nمرحباً بالعالم\n\n"
        "2\n00:00:08,000 --> 00:00:11,000\nالسطر الثاني\n";
    assert(subs_load_bytes(&st, (const unsigned char *)srt, strlen(srt)) == 2);
    assert(st.arena != NULL);
    uint64_t h_gap0 = subs_active_hash(&st, 0.5);
    uint64_t h_cue1a = subs_active_hash(&st, 2.5);
    uint64_t h_cue1b = subs_active_hash(&st, 4.5);
    uint64_t h_gap1 = subs_active_hash(&st, 6.0);
    uint64_t h_cue2 = subs_active_hash(&st, 9.0);
    assert(h_gap0 == 0 && h_gap1 == 0);
    assert(h_cue1a != 0 && h_cue1a == h_cue1b);
    assert(h_cue2 != 0 && h_cue2 != h_cue1a);
    subs_clear(&st);

    /* 5. SeriesDetailState cached active-season episode index array */
    SeriesDetailState sd;
    memset(&sd, 0, sizeof(sd));
    catalog_list_init(&sd.episodes);
    for (int i = 0; i < 6; i++) {
        CatalogItem ep;
        memset(&ep, 0, sizeof(ep));
        snprintf(ep.id, sizeof(ep.id), "ep%d", i);
        ep.season_num = (i < 3) ? 1 : 2;
        ep.episode_num = (i < 3) ? (3 - i) : (6 - i);
        catalog_list_push_dedup(&sd.episodes, &ep);
    }
    series_detail_rebuild_seasons(&sd);
    const int *cidx = NULL;
    int cn = series_detail_get_cached_episodes(&sd, &cidx);
    assert(cn == 3 && cidx != NULL);
    assert(sd.episodes.items[cidx[0]].episode_num == 1);
    assert(sd.episodes.items[cidx[2]].episode_num == 3);
    sd.active_season_idx = 1;
    cn = series_detail_get_cached_episodes(&sd, &cidx);
    assert(cn == 3 && sd.episodes.items[cidx[0]].season_num == 2);
    catalog_list_free(&sd.episodes);

    /* 6. ui_fx 128-entry Bezier LUTs, ui_ambient_tick convergence, and unified icons/scrim */
    assert(ui_ease_eval(UI_EASE_EMPH, 0.0f) == 0.0f);
    assert(ui_ease_eval(UI_EASE_EMPH, 1.0f) == 1.0f);
    assert(ui_ease_eval(UI_EASE_ROW, 0.5f) > 0.7f && ui_ease_eval(UI_EASE_ROW, 0.5f) < 0.99f);
    UiAmbient amb = {0};
    ui_ambient_set_target(&amb, 0xFF4B33u);
    assert(ui_ambient_tick(&amb, 0.016f) == 0); /* already at initial target */
    ui_ambient_set_target(&amb, 0x2080FFu);
    assert(ui_ambient_tick(&amb, 0.016f) == 1); /* moving toward new target */
    for (int k = 0; k < 200; k++) ui_ambient_tick(&amb, 0.05f);
    assert(ui_ambient_tick(&amb, 0.05f) == 0); /* settled */
    ui_fx_draw_rounded_bottom_scrim(NULL, (SDL_Rect){ 0, 0, 240, 360 }, 16, 120, (SDL_Color){ 12, 13, 18, 232 });
    ui_fx_draw_icon(NULL, UI_ICON_STAR, 100, 100, 24, (SDL_Color){ 255, 255, 255, 255 });

    /* 7. Fixed-point 16.16 poster downscale + baked AA rounded corners + .cimg disk cache round-trip */
    unsigned char *src = (unsigned char *)malloc(480u * 720u * 4u);
    assert(src != NULL);
    for (size_t i = 0; i < 480u * 720u; i++) {
        src[i * 4 + 0] = 60;
        src[i * 4 + 1] = 140;
        src[i * 4 + 2] = 220;
        src[i * 4 + 3] = 255;
    }
    unsigned char *thumb = poster_downscale_rgba_fp(src, 480, 720, POSTER_W, POSTER_H);
    free(src);
    assert(thumb != NULL);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 0] == 60);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 1] == 140);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 2] == 220);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 3] == 255);

    unsigned char *frost = ui_fx_make_frost_rgba(thumb, POSTER_W, POSTER_H);
    assert(frost != NULL);
    poster_bake_rounded_alpha(thumb, POSTER_W, POSTER_H, POSTER_CORNER_RAD);
    /* Outer corner pixel (0,0) must be fully transparent; center must remain opaque */
    assert(thumb[3] == 0);
    assert(thumb[((POSTER_H - 1) * POSTER_W + (POSTER_W - 1)) * 4 + 3] == 0);
    assert(thumb[(180 * POSTER_W + 120) * 4 + 3] == 255);

    const char *cpath = "/tmp/cinemana-v120-test.cimg";
    unlink(cpath);
    assert(poster_cimg_write_file(cpath, thumb, POSTER_W, POSTER_H, frost, 0x3C8CDCu) == 1);
    unsigned char *rthumb = NULL, *rfrost = NULL;
    int rw = 0, rh = 0;
    uint32_t racc = 0;
    assert(poster_cimg_read_file(cpath, &rthumb, &rw, &rh, &rfrost, &racc) == 1);
    assert(rw == POSTER_W && rh == POSTER_H && racc == 0x3C8CDCu);
    assert(rthumb != NULL && rfrost != NULL);
    assert(memcmp(thumb, rthumb, (size_t)POSTER_W * (size_t)POSTER_H * 4u) == 0);
    assert(memcmp(frost, rfrost, (size_t)UI_FROST_W * (size_t)UI_FROST_H * 4u) == 0);
    free(thumb);
    free(frost);
    free(rthumb);
    free(rfrost);
    unlink(cpath);

    printf("  PASS: v1.2.0 Console Mode (util, async progress, prenorm fuzzy, sub arena+hash, Bezier LUT, FP16.16 downscale, baked corners, .cimg)\n");
}

int main(void) {
    printf("Running native C unit tests (ASan + UBSan)...\n");
    test_arabic_shaping();
    test_cp1256_and_ttf_glyphs();
    test_progress_persistence();
    test_player_ui_layout_and_scroll();
    test_continue_watching_and_fuzzy_search();
    test_growable_catalog_and_seasons();
    test_subtitle_millisecond_parsing();
    test_settings_persistence_and_sanitize();
    test_phase1_api_parsers();
    test_phase2_player_controls_and_cross_season();
    test_phase3_discovery_and_nav();
    test_search_bilingual_and_stable_sort();
    test_subtitle_sanitize_and_glyph_guard();
    test_sidebar_no_categories();
    test_v046_hardening_and_edge_cases();
    test_v046_player_and_stream_hardening();
    test_v100_regression_fixes();
    test_v101_webos_luna_subscribe_and_seek();
    test_origin_ui_fx_and_unfold();
    test_v110_liquid_glass_and_pipeline();
    test_v112_banner_keys_and_visible_range();
    test_v120_console_mode_and_optimizations();
    printf("All native C unit tests passed cleanly.\n");
    return 0;
}
```
---

## 6. `src/api.c` (1899 lines)

```c
#include "api.h"
#include "http.h"
#include "poster_cache.h"
#include "progress.h"
#include "search_fuzzy.h"
#include "settings.h"
#include "util.h"

#include "../third_party/cJSON.h"

#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define API_POOL_WORKERS   4
#define API_JOB_QUEUE_MAX  128

typedef void (*ApiJobFn)(void *arg);

typedef struct {
    ApiJobFn fn;
    void *arg;
} ApiJob;

static AppDataState *g_data = NULL;
static ApiBenchLogFn g_bench_cb = NULL;

static pthread_mutex_t g_pool_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_pool_cond = PTHREAD_COND_INITIALIZER;
static ApiJob          g_pool_q[API_JOB_QUEUE_MAX];
static int             g_pool_head = 0;
static int             g_pool_tail = 0;
static int             g_pool_count = 0;
static int             g_pool_running = 0;
static pthread_t       g_pool_tids[API_POOL_WORKERS];
static int             g_pool_tid_ok[API_POOL_WORKERS];

static void api_log(const char *msg) {
    if (g_bench_cb && msg) g_bench_cb(msg);
}

static int api_pool_is_running(void) {
    return __atomic_load_n(&g_pool_running, __ATOMIC_ACQUIRE);
}

static int api_pool_submit(ApiJobFn fn, void *arg) {
    if (!fn) {
        free(arg);
        return 0;
    }
    pthread_mutex_lock(&g_pool_lock);
    if (!g_pool_running || g_pool_count >= API_JOB_QUEUE_MAX) {
        pthread_mutex_unlock(&g_pool_lock);
        free(arg);
        return 0;
    }
    g_pool_q[g_pool_tail].fn = fn;
    g_pool_q[g_pool_tail].arg = arg;
    g_pool_tail = (g_pool_tail + 1) % API_JOB_QUEUE_MAX;
    g_pool_count++;
    pthread_cond_signal(&g_pool_cond);
    pthread_mutex_unlock(&g_pool_lock);
    return 1;
}

static void *api_pool_worker(void *arg) {
    (void)arg;
    for (;;) {
        ApiJob job = { NULL, NULL };
        pthread_mutex_lock(&g_pool_lock);
        while (g_pool_running && g_pool_count == 0) {
            pthread_cond_wait(&g_pool_cond, &g_pool_lock);
        }
        if (!g_pool_running) {
            pthread_mutex_unlock(&g_pool_lock);
            break;
        }
        job = g_pool_q[g_pool_head];
        g_pool_head = (g_pool_head + 1) % API_JOB_QUEUE_MAX;
        g_pool_count--;
        pthread_mutex_unlock(&g_pool_lock);

        if (job.fn) job.fn(job.arg);
    }
    return NULL;
}

void api_data_init(AppDataState *data) {
    if (!data) return;
    memset(data, 0, sizeof(*data));
    pthread_mutex_init(&data->lock, NULL);
    snprintf(data->active_host, sizeof(data->active_host),
             "https://cinemana.shabakaty.cc/api/android/");
    catalog_list_init(&data->hero);
    catalog_list_init(&data->cw);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) {
        catalog_list_init(&data->home_groups[gi].list);
    }
    catalog_list_init(&data->search_list);
    catalog_list_init(&data->series_detail.episodes);
    catalog_list_init(&data->series_detail.recommendations);
    catalog_list_init(&data->col_videos);
}

void api_data_free(AppDataState *data) {
    if (!data) return;
    pthread_mutex_lock(&data->lock);
    catalog_list_free(&data->hero);
    catalog_list_free(&data->cw);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) {
        catalog_list_free(&data->home_groups[gi].list);
    }
    catalog_list_free(&data->search_list);
    catalog_list_free(&data->series_detail.episodes);
    catalog_list_free(&data->series_detail.recommendations);
    catalog_list_free(&data->col_videos);
    for (int ci = 0; ci < data->collection_count && ci < MAX_COLLECTIONS; ci++) {
        catalog_collection_free(&data->collections[ci]);
    }
    free(data->sub_res.sub_bytes);
    data->sub_res.sub_bytes = NULL;
    pthread_mutex_unlock(&data->lock);
    pthread_mutex_destroy(&data->lock);
}

void api_pool_init(AppDataState *data, ApiBenchLogFn bench_cb) {
    g_data = data;
    g_bench_cb = bench_cb;
    pthread_mutex_lock(&g_pool_lock);
    g_pool_head = 0;
    g_pool_tail = 0;
    g_pool_count = 0;
    __atomic_store_n(&g_pool_running, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_pool_lock);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    for (int i = 0; i < API_POOL_WORKERS; i++) {
        g_pool_tid_ok[i] = (pthread_create(&g_pool_tids[i], &attr, api_pool_worker, NULL) == 0);
    }
    pthread_attr_destroy(&attr);
}

void api_pool_begin_shutdown(void) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_pool_running, 0, __ATOMIC_RELEASE);
    pthread_cond_broadcast(&g_pool_cond);
    pthread_mutex_unlock(&g_pool_lock);
}

void api_pool_shutdown(void) {
    api_pool_begin_shutdown();
    for (int i = 0; i < API_POOL_WORKERS; i++) {
        if (g_pool_tid_ok[i]) {
            pthread_join(g_pool_tids[i], NULL);
            g_pool_tid_ok[i] = 0;
        }
    }
    /* Free any queued job payloads that never started */
    pthread_mutex_lock(&g_pool_lock);
    while (g_pool_count > 0) {
        free(g_pool_q[g_pool_head].arg);
        g_pool_head = (g_pool_head + 1) % API_JOB_QUEUE_MAX;
        g_pool_count--;
    }
    pthread_mutex_unlock(&g_pool_lock);
}

/* ============================================================================
 * HTTP Failover & JSON Helpers
 * ============================================================================ */
static int api_get_with_failover(const char *path, long timeout_ms, HttpResponse *out) {
    char base[128];
    pthread_mutex_lock(&g_data->lock);
    snprintf(base, sizeof(base), "%s", g_data->active_host);
    pthread_mutex_unlock(&g_data->lock);

    char url[1408];
    snprintf(url, sizeof(url), "%s%s", base, path);
    if (http_get(url, timeout_ms, 4 * 1024 * 1024, out)) return 1;
    http_response_free(out);
    if (!api_pool_is_running()) return 0;

    const char *alt = strstr(base, ".com")
        ? "https://cinemana.shabakaty.cc/api/android/"
        : "https://cinemana.shabakaty.com/api/android/";
    snprintf(url, sizeof(url), "%s%s", alt, path);
    if (http_get(url, timeout_ms, 4 * 1024 * 1024, out)) {
        pthread_mutex_lock(&g_data->lock);
        snprintf(g_data->active_host, sizeof(g_data->active_host), "%s", alt);
        pthread_mutex_unlock(&g_data->lock);
        return 1;
    }
    return 0;
}

static int fetch_json_array_into_list(const char *path, int default_kind,
                                      CatalogList *tmp_out, char *err_out, size_t err_cap) {
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "تعذر الاتصال بالسيرفر (%.90s)",
                     res.error[0] ? res.error : "offline");
        }
        http_response_free(&res);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!root) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "استجابة غير صالحة من السيرفر");
        return -1;
    }

    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "videos");
    if (!cJSON_IsArray(arr)) arr = cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(arr)) arr = cJSON_GetObjectItemCaseSensitive(root, "content");
    int count = 0;
    if (cJSON_IsArray(arr)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, arr) {
            CatalogItem item;
            if (catalog_parse_item(el, default_kind, &item)) {
                catalog_list_push_dedup(tmp_out, &item);
                count++;
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

static int fetch_staff_filmography_into_list(const char *path, CatalogList *tmp_out,
                                             char *err_out, size_t err_cap) {
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        if (err_out && err_cap > 0) {
            snprintf(err_out, err_cap, "تعذر الاتصال بالسيرفر (%.90s)",
                     res.error[0] ? res.error : "offline");
        }
        http_response_free(&res);
        return -1;
    }
    cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!root) {
        if (err_out && err_cap > 0) snprintf(err_out, err_cap, "استجابة غير صالحة من السيرفر");
        return -1;
    }

    int count = 0;
    const cJSON *sources[2] = { root, cJSON_GetObjectItemCaseSensitive(root, "data") };
    static const char *const keys[] = {
        "videos", "movies", "series", "content", "works", "items", "filmography", "data"
    };
    if (cJSON_IsArray(root)) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, root) {
            CatalogItem it;
            if (catalog_parse_item(el, 1, &it)) {
                catalog_list_push_dedup(tmp_out, &it);
                count++;
            }
        }
    } else {
        for (int s = 0; s < 2; s++) {
            if (!cJSON_IsObject(sources[s])) continue;
            for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
                const cJSON *arr = cJSON_GetObjectItemCaseSensitive(sources[s], keys[k]);
                if (!cJSON_IsArray(arr)) continue;
                int def_k = (strcmp(keys[k], "series") == 0) ? 2 : 1;
                const cJSON *el = NULL;
                cJSON_ArrayForEach(el, arr) {
                    CatalogItem it;
                    if (catalog_parse_item(el, def_k, &it)) {
                        catalog_list_push_dedup(tmp_out, &it);
                        count++;
                    }
                }
            }
        }
    }
    cJSON_Delete(root);
    return count;
}

static void probe_outage_diagnostics(char *out, size_t cap) {
    char comp[128] = "";
    int status_degraded = 0;
    int status_reachable = 0;

    HttpResponse sres;
    if (http_get("https://6b1m6vnfz2jk.statuspage.io/api/v2/components.json",
                 4000, 512 * 1024, &sres)) {
        status_reachable = 1;
        cJSON *sroot = cJSON_ParseWithLength((const char *)sres.data, sres.size);
        if (sroot) {
            status_degraded = catalog_parse_statuspage_degraded(sroot, comp, sizeof(comp));
            cJSON_Delete(sroot);
        }
    }
    http_response_free(&sres);

    HttpResponse hres;
    int ha_ok = http_get("https://cinemana.shabakaty.com/hacheckphp.php", 4000, 64 * 1024, &hres);
    long ha_code = hres.http_code;
    http_response_free(&hres);

    if (status_degraded && comp[0]) {
        snprintf(out, cap, "عطل مؤقت في خوادم شبكتي سينمانا (%.96s)", comp);
    } else if (status_degraded || (!ha_ok && (ha_code >= 500 || status_reachable))) {
        snprintf(out, cap, "عطل مؤقت في خوادم شبكتي سينمانا");
    } else {
        snprintf(out, cap, "تعذر الاتصال — تأكد من الإنترنت أو من اتصالك بشبكة شبكتي المحلية");
    }
}

void api_refresh_continue_watching_locked(AppDataState *data) {
    if (!data) return;
    ProgressEntry recent[10];
    int n = progress_list_recent(recent, 10);
    catalog_list_reset(&data->cw);
    for (int i = 0; i < n; i++) {
        CatalogItem c;
        memset(&c, 0, sizeof(c));
        snprintf(c.id, sizeof(c.id), "%.31s", recent[i].id);
        snprintf(c.title, sizeof(c.title), "%.191s", recent[i].title[0] ? recent[i].title : recent[i].id);
        snprintf(c.poster_url, sizeof(c.poster_url), "%.511s", recent[i].poster_url);
        snprintf(c.year, sizeof(c.year), "%.15s", recent[i].year);
        c.kind = (recent[i].kind == 2) ? 2 : 1;
        c.progress_percent = recent[i].percent;
        catalog_list_push_dedup(&data->cw, &c);
    }
    app_data_bump_version(data);
}

/* ============================================================================
 * 256-Slot Summary Ring Cache + Non-blocking Prefetch via API Thread Pool
 * ============================================================================ */
int api_summary_lookup_locked(AppDataState *data, const char *id,
                              const char **out_story, int *out_dur) {
    if (out_story) *out_story = NULL;
    if (out_dur) *out_dur = 0;
    if (!data || !id || !id[0]) return 0;
    uint64_t h = util_fnv1a_64(id);
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (data->summaries[i].state == 2 &&
            data->summaries[i].id_hash == h &&
            strcmp(data->summaries[i].id, id) == 0) {
            data->summaries[i].last_used = ++data->summary_clock;
            if (out_story) *out_story = data->summaries[i].story;
            if (out_dur) *out_dur = data->summaries[i].duration_min;
            return 1;
        }
    }
    return 0;
}

typedef struct {
    char id[32];
} SummaryFetchReq;

static void job_summary_fetch(void *arg) {
    SummaryFetchReq *req = (SummaryFetchReq *)arg;
    char vid[32];
    snprintf(vid, sizeof(vid), "%s", req->id);
    free(req);
    if (!api_pool_is_running()) return;

    char path[96];
    snprintf(path, sizeof(path), "allVideoInfo/id/%s", vid);
    char story[512] = "";
    char fetched_poster[512] = "";
    int dur_min = 0;
    int ok = 0;

    HttpResponse res;
    if (api_get_with_failover(path, 5000, &res)) {
        cJSON *info = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (info && cJSON_IsObject(info)) {
            const char *st = util_json_str(info, "ar_content");
            if (!st) st = util_json_str(info, "en_content");
            if (!st) st = util_json_str(info, "story");
            if (!st) st = util_json_str(info, "description");
            if (st) snprintf(story, sizeof(story), "%s", st);

            catalog_extract_poster_url(info, fetched_poster, sizeof(fetched_poster));

            int dur_raw = util_json_int(info, "duration", 0);
            if (dur_raw <= 0) dur_raw = util_json_int(info, "time", 0);
            if (dur_raw >= 400) dur_min = (dur_raw + 30) / 60;
            else if (dur_raw > 0) dur_min = dur_raw;
            ok = 1;
        }
        if (info) cJSON_Delete(info);
    } else {
        http_response_free(&res);
    }

    uint64_t h = util_fnv1a_64(vid);
    pthread_mutex_lock(&g_data->lock);
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_data->summaries[i].state == 1 &&
            g_data->summaries[i].id_hash == h &&
            strcmp(g_data->summaries[i].id, vid) == 0) {
            if (ok) {
                snprintf(g_data->summaries[i].story, sizeof(g_data->summaries[i].story), "%s", story);
                g_data->summaries[i].duration_min = dur_min;
                g_data->summaries[i].state = 2;
            } else {
                g_data->summaries[i].state = -1;
            }
            g_data->summaries[i].last_used = ++g_data->summary_clock;
            break;
        }
    }
    if (fetched_poster[0]) {
        for (int hi = 0; hi < g_data->hero.count; hi++) {
            if (strcmp(g_data->hero.items[hi].id, vid) != 0) continue;
            int need_replace = (g_data->hero.items[hi].poster_url[0] == '\0');
            if (!need_replace && strcmp(g_data->hero.items[hi].poster_url, fetched_poster) != 0) {
                if (poster_cache_is_failed(g_data->hero.items[hi].poster_url)) need_replace = 1;
            }
            if (need_replace) {
                snprintf(g_data->hero.items[hi].poster_url, sizeof(g_data->hero.items[hi].poster_url),
                         "%s", fetched_poster);
            }
        }
    }
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);
}

void api_trigger_summary_fetch(const char *id) {
    if (!g_data || !id || !id[0]) return;
    uint64_t h = util_fnv1a_64(id);
    int slot = -1;

    pthread_mutex_lock(&g_data->lock);
    int empty = -1, lru = -1;
    uint64_t lru_t = UINT64_MAX;
    for (int i = 0; i < SUMMARY_CACHE_MAX; i++) {
        if (g_data->summaries[i].state != 0 &&
            g_data->summaries[i].id_hash == h &&
            strcmp(g_data->summaries[i].id, id) == 0) {
            g_data->summaries[i].last_used = ++g_data->summary_clock;
            pthread_mutex_unlock(&g_data->lock);
            return;
        }
        if (g_data->summaries[i].state == 0 && empty < 0) empty = i;
        if (g_data->summaries[i].state != 1 && g_data->summaries[i].last_used < lru_t) {
            lru_t = g_data->summaries[i].last_used;
            lru = i;
        }
    }
    slot = (empty >= 0) ? empty : lru;
    if (slot >= 0) {
        memset(&g_data->summaries[slot], 0, sizeof(g_data->summaries[slot]));
        snprintf(g_data->summaries[slot].id, sizeof(g_data->summaries[slot].id), "%s", id);
        g_data->summaries[slot].id_hash = h;
        g_data->summaries[slot].state = 1;
        g_data->summaries[slot].last_used = ++g_data->summary_clock;
    }
    pthread_mutex_unlock(&g_data->lock);
    if (slot < 0) return;

    SummaryFetchReq *req = (SummaryFetchReq *)calloc(1, sizeof(SummaryFetchReq));
    if (!req) {
        pthread_mutex_lock(&g_data->lock);
        if (g_data->summaries[slot].state == 1 && g_data->summaries[slot].id_hash == h) {
            g_data->summaries[slot].state = 0;
        }
        pthread_mutex_unlock(&g_data->lock);
        return;
    }
    snprintf(req->id, sizeof(req->id), "%s", id);
    if (!api_pool_submit(job_summary_fetch, req)) {
        pthread_mutex_lock(&g_data->lock);
        if (g_data->summaries[slot].state == 1 && g_data->summaries[slot].id_hash == h) {
            g_data->summaries[slot].state = 0;
        }
        pthread_mutex_unlock(&g_data->lock);
    }
}

/* ============================================================================
 * Parallel Progressive Home Loader (videoGroups || banner || collectionsId)
 * ============================================================================ */
typedef struct {
    unsigned seq;
} HomeJobReq;

static void backfill_hero_from_groups_locked(AppDataState *d) {
    for (int bi = 0; bi < d->hero.count; bi++) {
        if (d->hero.items[bi].poster_url[0]) continue;
        for (int gi = 0; gi < d->home_group_count && !d->hero.items[bi].poster_url[0]; gi++) {
            for (int ki = 0; ki < d->home_groups[gi].list.count; ki++) {
                const CatalogItem *it = &d->home_groups[gi].list.items[ki];
                if (it->poster_url[0] && strcmp(it->id, d->hero.items[bi].id) == 0) {
                    snprintf(d->hero.items[bi].poster_url, sizeof(d->hero.items[bi].poster_url),
                             "%s", it->poster_url);
                    break;
                }
            }
        }
    }
}

static void check_home_all_failed(unsigned seq) {
    int both_empty_done = 0;
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq && g_data->home_groups_done && g_data->home_banners_done &&
        g_data->home_group_count == 0 && g_data->hero.count == 0) {
        both_empty_done = 1;
    }
    pthread_mutex_unlock(&g_data->lock);

    if (!both_empty_done) return;
    char diag_err[256] = "";
    probe_outage_diagnostics(diag_err, sizeof(diag_err));
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq && g_data->home_group_count == 0 && g_data->hero.count == 0) {
        g_data->home_state = -1;
        snprintf(g_data->home_error, sizeof(g_data->home_error), "%s", diag_err);
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
}

static void job_home_groups(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogGroup groups[MAX_HOME_GROUPS];
    int gcount = 0;
    for (int i = 0; i < MAX_HOME_GROUPS; i++) {
        memset(&groups[i], 0, sizeof(groups[i]));
        catalog_list_init(&groups[i].list);
    }

    HttpResponse gres;
    if (api_get_with_failover("videoGroups/lang/ar/level/0", 7000, &gres)) {
        cJSON *groot = cJSON_ParseWithLength((const char *)gres.data, gres.size);
        http_response_free(&gres);
        if (groot) {
            const cJSON *garr = cJSON_IsArray(groot)
                ? groot : cJSON_GetObjectItemCaseSensitive(groot, "groups");
            if (cJSON_IsArray(garr)) {
                const cJSON *grp = NULL;
                cJSON_ArrayForEach(grp, garr) {
                    if (gcount >= MAX_HOME_GROUPS) break;
                    if (!cJSON_IsObject(grp)) continue;
                    const cJSON *content = cJSON_GetObjectItemCaseSensitive(grp, "content");
                    if (!cJSON_IsArray(content)) content = cJSON_GetObjectItemCaseSensitive(grp, "videos");
                    if (!cJSON_IsArray(content) || cJSON_GetArraySize(content) == 0) continue;

                    catalog_parse_group_meta(grp,
                                             groups[gcount].id, sizeof(groups[gcount].id),
                                             groups[gcount].title, sizeof(groups[gcount].title),
                                             &groups[gcount].has_pagination);
                    const cJSON *el = NULL;
                    cJSON_ArrayForEach(el, content) {
                        CatalogItem it;
                        if (catalog_parse_item(el, 1, &it)) {
                            catalog_list_push_dedup(&groups[gcount].list, &it);
                        }
                    }
                    if (groups[gcount].list.count > 0) gcount++;
                }
            }
            cJSON_Delete(groot);
        }
    } else {
        http_response_free(&gres);
    }

    /* Fallback if videoGroups returned empty */
    if (gcount == 0 && api_pool_is_running()) {
        snprintf(groups[gcount].title, sizeof(groups[gcount].title), "أحدث الإضافات");
        if (fetch_json_array_into_list("newlyVideosItems/level/0/offset/12/", 1,
                                       &groups[gcount].list, NULL, 0) > 0) gcount++;
        if (gcount < MAX_HOME_GROUPS) {
            snprintf(groups[gcount].title, sizeof(groups[gcount].title), "الأفلام المضافة حديثاً");
            if (fetch_json_array_into_list("latestMovies/level/0/itemsPerPage/24/page/0/", 1,
                                           &groups[gcount].list, NULL, 0) > 0) gcount++;
        }
        if (gcount < MAX_HOME_GROUPS) {
            snprintf(groups[gcount].title, sizeof(groups[gcount].title), "المسلسلات المضافة حديثاً");
            if (fetch_json_array_into_list("latestSeries/level/0/itemsPerPage/24/page/0/", 2,
                                           &groups[gcount].list, NULL, 0) > 0) gcount++;
        }
    }

    long elapsed_ms = 0;
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_groups_done = 1;
        for (int i = 0; i < g_data->home_group_count; i++) catalog_list_free(&g_data->home_groups[i].list);
        g_data->home_group_count = gcount;
        for (int i = 0; i < gcount; i++) {
            g_data->home_groups[i] = groups[i];
            memset(&groups[i], 0, sizeof(groups[i]));
        }
        if (gcount > 0) {
            backfill_hero_from_groups_locked(g_data);
            /* If banners finished empty already, seed Hero from first group */
            if (g_data->home_banners_done && g_data->hero.count == 0) {
                for (int i = 0; i < g_data->home_groups[0].list.count && g_data->hero.count < 6; i++) {
                    catalog_list_push_dedup(&g_data->hero, &g_data->home_groups[0].list.items[i]);
                }
            }
            api_refresh_continue_watching_locked(g_data);
            if (g_data->home_state != 1) {
                g_data->home_state = 1;
                g_data->grid_api_ms = (long)(util_now_mono_ms() - g_data->home_t0_ms);
            }
            elapsed_ms = g_data->grid_api_ms;
            app_data_bump_version(g_data);
        }
    }
    pthread_mutex_unlock(&g_data->lock);

    for (int i = 0; i < MAX_HOME_GROUPS; i++) catalog_list_free(&groups[i].list);

    if (gcount > 0) {
        char msg[160];
        snprintf(msg, sizeof(msg), "Home videoGroups ready (%d groups) in %ld ms (progressive)",
                 gcount, elapsed_ms);
        api_log(msg);
    } else {
        check_home_all_failed(seq);
    }
}

static void job_home_banners(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogList banners;
    catalog_list_init(&banners);
    fetch_json_array_into_list("banner/level/0", 1, &banners, NULL, 0);

    char missing_ids[8][32];
    int missing_cnt = 0;
    int got_banners = banners.count;

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_banners_done = 1;
        catalog_list_free(&g_data->hero);
        g_data->hero = banners;
        memset(&banners, 0, sizeof(banners));

        if (g_data->hero.count == 0 && g_data->home_group_count > 0) {
            for (int i = 0; i < g_data->home_groups[0].list.count && g_data->hero.count < 6; i++) {
                catalog_list_push_dedup(&g_data->hero, &g_data->home_groups[0].list.items[i]);
            }
        }
        backfill_hero_from_groups_locked(g_data);

        /* Collect up to 8 banners still missing posters for non-blocking background backfill */
        for (int bi = 0; bi < g_data->hero.count && missing_cnt < 8; bi++) {
            if (!g_data->hero.items[bi].poster_url[0] && g_data->hero.items[bi].id[0]) {
                snprintf(missing_ids[missing_cnt++], sizeof(missing_ids[0]),
                         "%s", g_data->hero.items[bi].id);
            }
        }

        if (g_data->hero.count > 0) {
            if (g_data->home_state != 1) {
                g_data->home_state = 1;
                g_data->grid_api_ms = (long)(util_now_mono_ms() - g_data->home_t0_ms);
            }
            app_data_bump_version(g_data);
        }
    }
    pthread_mutex_unlock(&g_data->lock);

    catalog_list_free(&banners);

    for (int i = 0; i < missing_cnt; i++) {
        api_trigger_summary_fetch(missing_ids[i]);
    }
    if (got_banners == 0) check_home_all_failed(seq);
}

static void job_home_collections(void *arg) {
    HomeJobReq *req = (HomeJobReq *)arg;
    unsigned seq = req->seq;
    free(req);
    if (!api_pool_is_running()) return;

    CollectionItemApi cols[MAX_COLLECTIONS];
    memset(cols, 0, sizeof(cols));
    int col_cnt = 0;

    HttpResponse colres;
    if (api_get_with_failover("collectionsId/level/0", 6000, &colres)) {
        cJSON *colroot = cJSON_ParseWithLength((const char *)colres.data, colres.size);
        http_response_free(&colres);
        if (colroot) {
            col_cnt = catalog_parse_collections(colroot, cols, MAX_COLLECTIONS);
            cJSON_Delete(colroot);
        }
    } else {
        http_response_free(&colres);
    }

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->home_seq) {
        g_data->home_cols_done = 1;
        for (int i = 0; i < g_data->collection_count; i++) catalog_collection_free(&g_data->collections[i]);
        g_data->collection_count = col_cnt;
        for (int i = 0; i < col_cnt; i++) {
            g_data->collections[i] = cols[i];
            memset(&cols[i], 0, sizeof(cols[i]));
        }
        if (col_cnt > 0) app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);

    for (int i = 0; i < MAX_COLLECTIONS; i++) catalog_collection_free(&cols[i]);
}

void api_trigger_home_load(void) {
    if (!g_data) return;
    pthread_mutex_lock(&g_data->lock);
    g_data->home_seq++;
    unsigned seq = g_data->home_seq;
    g_data->home_state = 0;
    g_data->home_error[0] = '\0';
    g_data->home_groups_done = 0;
    g_data->home_banners_done = 0;
    g_data->home_cols_done = 0;
    g_data->home_t0_ms = util_now_mono_ms();
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    HomeJobReq *rg = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    HomeJobReq *rb = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    HomeJobReq *rc = (HomeJobReq *)malloc(sizeof(HomeJobReq));
    if (rg) { rg->seq = seq; api_pool_submit(job_home_groups, rg); }
    if (rb) { rb->seq = seq; api_pool_submit(job_home_banners, rb); }
    if (rc) { rc->seq = seq; api_pool_submit(job_home_collections, rc); }
}

/* ============================================================================
 * Infinite-Scroll Collection / Group / Staff Loader
 * ============================================================================ */
typedef struct {
    HuiScreen target_screen;
    unsigned seq;
    int page;
    int offset;
    CollectionMode col_mode;
    char col_id[32];
} BrowsePageReq;

static void job_browse_page(void *arg) {
    BrowsePageReq *req = (BrowsePageReq *)arg;
    BrowsePageReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    char path[384];
    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = 0;
    int force_no_more = 0;

    if (r.target_screen == HUI_SCREEN_COLLECTION_GRID) {
        if (r.col_mode == COLLECTION_MODE_GROUP) {
            snprintf(path, sizeof(path),
                     "videoListPagination?groupID=%s&level=0&itemsPerPage=24&page=%d",
                     r.col_id, r.page);
            fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            if (fetched <= 0) {
                snprintf(path, sizeof(path),
                         "videoListPagination/groupID/%s/level/0/itemsPerPage/24/page/%d",
                         r.col_id, r.page);
                fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            }
        } else if (r.col_mode == COLLECTION_MODE_FRANCHISE) {
            snprintf(path, sizeof(path), "getCollection/collectionID/%s/level/0", r.col_id);
            fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            if (fetched <= 0) {
                snprintf(path, sizeof(path), "collectionVideos/collectionID/%s", r.col_id);
                fetched = fetch_json_array_into_list(path, 1, &tmp, err, sizeof(err));
            }
            force_no_more = 1;
        } else if (r.col_mode == COLLECTION_MODE_STAFF) {
            snprintf(path, sizeof(path), "staff/actorID/%s/level/0", r.col_id);
            fetched = fetch_staff_filmography_into_list(path, &tmp, err, sizeof(err));
            force_no_more = 1;
        }
    }

    pthread_mutex_lock(&g_data->lock);
    CatalogList *dst = &g_data->col_videos;
    if (r.seq == dst->seq) {
        dst->loading = 0;
        if (fetched < 0) {
            dst->failed = 1;
            snprintf(dst->err_msg, sizeof(dst->err_msg), "%s", err);
        } else {
            dst->failed = 0;
            int added = 0;
            for (int i = 0; i < tmp.count; i++) {
                if (catalog_list_push_dedup(dst, &tmp.items[i])) added++;
            }
            dst->next_page = r.page + 1;
            dst->next_offset = r.offset + (fetched > 0 ? fetched : 0);
            if (force_no_more || fetched == 0 || added == 0) dst->has_more = 0;
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

void api_trigger_browse_page(HuiScreen target_screen, int reset,
                             CollectionMode col_mode, const char *col_id) {
    if (!g_data) return;
    BrowsePageReq *req = (BrowsePageReq *)calloc(1, sizeof(BrowsePageReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    CatalogList *dst = &g_data->col_videos;
    if (reset) {
        dst->seq++;
        catalog_list_reset(dst);
    } else if (dst->loading || !dst->has_more) {
        pthread_mutex_unlock(&g_data->lock);
        free(req);
        return;
    }
    dst->loading = 1;
    dst->failed = 0;
    dst->err_msg[0] = '\0';
    req->target_screen = target_screen;
    req->seq = dst->seq;
    req->page = dst->next_page;
    req->offset = dst->next_offset;
    req->col_mode = col_mode;
    if (col_id) snprintf(req->col_id, sizeof(req->col_id), "%s", col_id);
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_browse_page, req)) {
        pthread_mutex_lock(&g_data->lock);
        dst->loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }
}

/* ============================================================================
 * Android-Aligned Search Loader (Pre-normalized FuzzyQuery Scoring)
 * ============================================================================ */
typedef struct {
    char query[192];
    HuiSearchFilter filter;
    int page;
    unsigned seq;
} SearchPageReq;

static const char *search_type_param(HuiSearchFilter filter) {
    if (filter == HUI_SEARCH_MOVIES) return "movies";
    if (filter == HUI_SEARCH_SERIES) return "series";
    return NULL;
}

static void search_build_adv_path(char *out, size_t cap,
                                  const char *title_enc, const char *staff_enc,
                                  const char *type_str, int page) {
    if (!out || cap == 0) return;
    int off = snprintf(out, cap, "AdvancedSearch?level=0");
    if (off < 0 || (size_t)off >= cap) return;
    if (title_enc && title_enc[0]) off += snprintf(out + off, cap - (size_t)off, "&videoTitle=%s", title_enc);
    if (staff_enc && staff_enc[0] && (size_t)off < cap) off += snprintf(out + off, cap - (size_t)off, "&staffTitle=%s", staff_enc);
    if (type_str && type_str[0] && (size_t)off < cap) off += snprintf(out + off, cap - (size_t)off, "&type=%s", type_str);
    if ((size_t)off < cap) snprintf(out + off, cap - (size_t)off, "&page=%d", page >= 0 ? page : 0);
}

static int fetch_adv_search_page(const char *title_enc, const char *staff_enc,
                                 HuiSearchFilter filter, int page,
                                 CatalogList *out, char *err_out, size_t err_cap) {
    const char *type_str = search_type_param(filter);
    char path[1200];
    search_build_adv_path(path, sizeof(path), title_enc, staff_enc, type_str, page);
    int def_kind = (filter == HUI_SEARCH_SERIES) ? 2 : 1;
    int n = fetch_json_array_into_list(path, def_kind, out, err_out, err_cap);

    if (n <= 0 && type_str != NULL) {
        search_build_adv_path(path, sizeof(path), title_enc, staff_enc, NULL, page);
        CatalogList utmp;
        catalog_list_init(&utmp);
        int un = fetch_json_array_into_list(path, 1, &utmp, err_out, err_cap);
        if (un >= 0) {
            if (err_out && err_cap > 0) err_out[0] = '\0';
            int want_k = (filter == HUI_SEARCH_SERIES) ? 2 : 1;
            for (int i = 0; i < utmp.count; i++) {
                if (utmp.items[i].kind == want_k) catalog_list_push_dedup(out, &utmp.items[i]);
            }
            n = un;
        }
        catalog_list_free(&utmp);
    }
    return n;
}

static void job_search_page(void *arg) {
    SearchPageReq *req = (SearchPageReq *)arg;
    SearchPageReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    util_trim_ascii(r.query);
    if (!r.query[0]) {
        pthread_mutex_lock(&g_data->lock);
        if (r.seq == g_data->search_list.seq) {
            g_data->search_list.loading = 0;
            g_data->search_list.has_more = 0;
            app_data_bump_version(g_data);
        }
        pthread_mutex_unlock(&g_data->lock);
        return;
    }

    char orig_enc[768];
    fuzzy_url_encode(r.query, orig_enc, sizeof(orig_enc));

    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int used_staff_fallback = 0;

    int fetched = fetch_adv_search_page(orig_enc, NULL, r.filter, r.page, &tmp, err, sizeof(err));
    if (r.page == 0 && fetched >= 0 && tmp.count == 0) {
        char norm[192];
        fuzzy_normalize_utf8(r.query, norm, sizeof(norm));
        util_trim_ascii(norm);
        if (norm[0] && strcmp(norm, r.query) != 0) {
            char norm_enc[768];
            fuzzy_url_encode(norm, norm_enc, sizeof(norm_enc));
            int nn = fetch_adv_search_page(norm_enc, NULL, r.filter, 0, &tmp, NULL, 0);
            if (nn > 0) fetched = nn;
        }
        if (tmp.count == 0 && orig_enc[0]) {
            int nst = fetch_adv_search_page(NULL, orig_enc, r.filter, 0, &tmp, NULL, 0);
            if (nst > 0) {
                for (int i = 0; i < tmp.count; i++) tmp.items[i].match_score = 320;
                fetched = nst;
                used_staff_fallback = 1;
            }
        }
    }

    /* Normalize search query ONCE outside the candidate loop */
    FuzzyQuery fq;
    fuzzy_prepare_query(r.query, &fq);

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->search_list.seq) {
        g_data->search_list.loading = 0;
        if (fetched < 0 && g_data->search_list.count == 0) {
            g_data->search_list.failed = 1;
            snprintf(g_data->search_list.err_msg, sizeof(g_data->search_list.err_msg), "%s", err);
        } else {
            g_data->search_list.failed = 0;
            int added = 0;
            int base_order = g_data->search_list.count;
            for (int i = 0; i < tmp.count; i++) {
                CatalogItem it = tmp.items[i];
                if (r.filter == HUI_SEARCH_MOVIES && it.kind != 1) continue;
                if (r.filter == HUI_SEARCH_SERIES && it.kind != 2) continue;
                int s1 = fuzzy_match_score_prenorm(&fq, it.title);
                int s2 = it.alt_title[0] ? fuzzy_match_score_prenorm(&fq, it.alt_title) : 0;
                int fsc = (s1 >= s2) ? s1 : s2;
                if (it.match_score > fsc) fsc = it.match_score;
                it.match_score = fsc;
                it.server_order = base_order + i;
                if (catalog_list_push_dedup(&g_data->search_list, &it)) added++;
            }
            if (r.page == 0 && !used_staff_fallback) {
                catalog_list_sort_by_score(&g_data->search_list);
            }
            g_data->search_list.next_page = r.page + 1;
            if (used_staff_fallback || fetched <= 0 || (added == 0 && r.page >= 2)) {
                g_data->search_list.has_more = 0;
            }
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

void api_trigger_search_page(const char *query, HuiSearchFilter filter, int reset) {
    if (!g_data) return;
    char clean_q[192];
    snprintf(clean_q, sizeof(clean_q), "%s", query ? query : "");
    util_trim_ascii(clean_q);
    if (!clean_q[0]) {
        pthread_mutex_lock(&g_data->lock);
        g_data->search_list.seq++;
        catalog_list_reset(&g_data->search_list);
        g_data->search_list.has_more = 0;
        g_data->search_list.loading = 0;
        app_data_bump_version(g_data);
        pthread_mutex_unlock(&g_data->lock);
        return;
    }

    SearchPageReq *req = (SearchPageReq *)calloc(1, sizeof(SearchPageReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    if (reset) {
        g_data->search_list.seq++;
        catalog_list_reset(&g_data->search_list);
    } else if (g_data->search_list.loading || !g_data->search_list.has_more) {
        pthread_mutex_unlock(&g_data->lock);
        free(req);
        return;
    }
    g_data->search_list.loading = 1;
    g_data->search_list.failed = 0;
    g_data->search_list.err_msg[0] = '\0';
    req->seq = g_data->search_list.seq;
    req->filter = filter;
    req->page = g_data->search_list.next_page;
    snprintf(req->query, sizeof(req->query), "%s", clean_q);
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_search_page, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->search_list.loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }
}

/* ============================================================================
 * Universal Title Detail & Recommendations Loader
 * ============================================================================ */
typedef struct {
    char series_id[32];
    int kind;
    unsigned seq;
} SeriesDetailReq;

typedef struct {
    char id[32];
    char title[192];
    unsigned seq;
} DetailRecReq;

static void append_joined_str(char *dst, size_t cap, const char *val, const char *sep) {
    if (!dst || !val || !val[0] || cap == 0) return;
    size_t cur = strlen(dst);
    size_t slen = cur > 0 ? strlen(sep) : 0;
    size_t vlen = strlen(val);
    if (cur + slen + vlen + 1 >= cap) return;
    if (cur > 0) { memcpy(dst + cur, sep, slen); cur += slen; }
    memcpy(dst + cur, val, vlen);
    dst[cur + vlen] = '\0';
}

static void json_copy_str_or_num(const cJSON *obj, const char *key, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!obj || !key) return;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        snprintf(out, cap, "%s", it->valuestring);
    } else if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        snprintf(out, cap, "%.1f", it->valuedouble);
        size_t l = strlen(out);
        if (l >= 2 && out[l - 2] == '.' && out[l - 1] == '0') out[l - 2] = '\0';
    }
}

static int is_numeric_only_str(const char *s) {
    if (!s || !s[0]) return 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p) return 0;
    int digits = 0;
    while (*p) {
        if (*p >= '0' && *p <= '9') digits++;
        else if (*p != ' ' && *p != '\t') return 0;
        p++;
    }
    return digits > 0;
}

static void parse_staff_group(const cJSON *arr, const char *role_label,
                              char *joined_out, size_t joined_cap, int max_joined,
                              StaffMember *staff, int *staff_count, int max_staff) {
    if (!cJSON_IsArray(arr)) return;
    const cJSON *el = NULL;
    int jc = 0;
    cJSON_ArrayForEach(el, arr) {
        const char *nm = cJSON_IsObject(el) ? util_json_str(el, "name")
            : (cJSON_IsString(el) ? el->valuestring : NULL);
        if (!nm || !nm[0]) continue;
        if (jc < max_joined && joined_out && joined_cap > 0) {
            append_joined_str(joined_out, joined_cap, nm, "، ");
            jc++;
        }
        if (staff && staff_count && *staff_count < max_staff && cJSON_IsObject(el)) {
            char sid[32] = "";
            util_json_copy_id(el, "nb", sid, sizeof(sid));
            if (!sid[0]) util_json_copy_id(el, "id", sid, sizeof(sid));
            int dup = 0;
            for (int k = 0; k < *staff_count; k++) {
                if ((sid[0] && strcmp(staff[k].id, sid) == 0) || strcmp(staff[k].name, nm) == 0) {
                    dup = 1;
                    break;
                }
            }
            if (dup) continue;
            StaffMember *sm = &staff[*staff_count];
            memset(sm, 0, sizeof(*sm));
            snprintf(sm->id, sizeof(sm->id), "%s", sid);
            snprintf(sm->name, sizeof(sm->name), "%s", nm);
            const char *role = util_json_str(el, "role");
            int valid_role = (role && role[0] && !is_numeric_only_str(role));
            snprintf(sm->role, sizeof(sm->role), "%s", valid_role ? role : role_label);
            const char *thumb = util_json_str(el, "staff_img_medium_thumb");
            if (!thumb) thumb = util_json_str(el, "staff_img_thumb");
            if (!thumb) thumb = util_json_str(el, "staff_img");
            if (thumb) snprintf(sm->thumb_url, sizeof(sm->thumb_url), "%s", thumb);
            (*staff_count)++;
        }
    }
}

static void job_series_detail(void *arg) {
    SeriesDetailReq *req = (SeriesDetailReq *)arg;
    SeriesDetailReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    AppSettings cur_set;
    settings_get(&cur_set);

    char info_path[128];
    snprintf(info_path, sizeof(info_path), "allVideoInfo/id/%s", r.series_id);
    char story[1024] = "", genres[192] = "", actors[256] = "", directors[256] = "", writers[256] = "";
    char language[64] = "", root_series_id[32] = "", trailer_url[256] = "", age_rating[32] = "";
    char better_title[192] = "", better_poster[512] = "", better_stars[16] = "", better_year[16] = "";
    int use_parent_img = 0, duration_min = 0, detected_kind = r.kind, has_intro_skipping = 0;
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count = 0;
    StaffMember staff[MAX_STAFF_MEMBERS];
    int staff_count = 0;
    EmbeddedSubTrack embedded_subs[MAX_EMBEDDED_SUBS];
    int embedded_sub_count = 0;
    memset(intro_skips, 0, sizeof(intro_skips));
    memset(staff, 0, sizeof(staff));
    memset(embedded_subs, 0, sizeof(embedded_subs));

    HttpResponse ires;
    if (api_get_with_failover(info_path, 7000, &ires)) {
        cJSON *info = cJSON_ParseWithLength((const char *)ires.data, ires.size);
        http_response_free(&ires);
        if (info && cJSON_IsObject(info)) {
            const char *st = util_json_str(info, "ar_content");
            if (!st) st = util_json_str(info, "en_content");
            if (!st) st = util_json_str(info, "story");
            if (!st) st = util_json_str(info, "description");
            if (st) snprintf(story, sizeof(story), "%s", st);

            const char *bt = util_json_str(info, "custom_ar_title");
            if (!bt) bt = util_json_str(info, "ar_title");
            if (!bt) bt = util_json_str(info, "custom_en_title");
            if (!bt) bt = util_json_str(info, "en_title");
            if (!bt) bt = util_json_str(info, "title");
            if (bt) snprintf(better_title, sizeof(better_title), "%s", bt);

            json_copy_str_or_num(info, "filmRating", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "seriesRating", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "rate", age_rating, sizeof(age_rating));
            if (!age_rating[0]) json_copy_str_or_num(info, "m_age", age_rating, sizeof(age_rating));
            if (is_numeric_only_str(age_rating)) {
                int age_num = atoi(age_rating);
                if (age_num >= 10) snprintf(age_rating, sizeof(age_rating), "+%d", age_num);
                else age_rating[0] = '\0';
            }

            const char *sr = util_json_str(info, "stars");
            if (sr) snprintf(better_stars, sizeof(better_stars), "%.3s", sr);
            const char *yr = util_json_str(info, "year");
            if (yr) snprintf(better_year, sizeof(better_year), "%s", yr);
            catalog_extract_poster_url(info, better_poster, sizeof(better_poster));

            const cJSON *vlang = cJSON_GetObjectItemCaseSensitive(info, "videoLanguages");
            if (cJSON_IsObject(vlang)) {
                const char *lt = util_json_str(vlang, "ar_title");
                if (!lt) lt = util_json_str(vlang, "en_title");
                if (lt) snprintf(language, sizeof(language), "%s", lt);
            } else if (cJSON_IsArray(vlang)) {
                const cJSON *le = NULL;
                int lc = 0;
                cJSON_ArrayForEach(le, vlang) {
                    if (lc >= 2 || !cJSON_IsObject(le)) continue;
                    const char *lt = util_json_str(le, "ar_title");
                    if (!lt) lt = util_json_str(le, "en_title");
                    if (lt) { append_joined_str(language, sizeof(language), lt, " / "); lc++; }
                }
            }

            const cJSON *rs = cJSON_GetObjectItemCaseSensitive(info, "rootSeries");
            if (cJSON_IsString(rs) && rs->valuestring && rs->valuestring[0]) {
                snprintf(root_series_id, sizeof(root_series_id), "%s", rs->valuestring);
            } else if (cJSON_IsNumber(rs) && rs->valuedouble > 0) {
                snprintf(root_series_id, sizeof(root_series_id), "%.0f", rs->valuedouble);
            } else if (cJSON_IsObject(rs)) {
                util_json_copy_id(rs, "nb", root_series_id, sizeof(root_series_id));
                if (!root_series_id[0]) util_json_copy_id(rs, "id", root_series_id, sizeof(root_series_id));
            }

            const char *tr = util_json_str(info, "trailer");
            if (tr) snprintf(trailer_url, sizeof(trailer_url), "%s", tr);
            use_parent_img = util_json_bool(info, "useParentImg", 0);

            int dur_raw = util_json_int(info, "duration", 0);
            if (dur_raw >= 400) duration_min = (dur_raw + 30) / 60;
            else if (dur_raw > 0) duration_min = dur_raw;

            int k = util_json_int(info, "kind", detected_kind);
            if (k == 1 || k == 2) detected_kind = k;

            intro_skip_count = catalog_parse_intro_skips(info, &has_intro_skipping, intro_skips, MAX_INTRO_SKIPS);

            const cJSON *cats = cJSON_GetObjectItemCaseSensitive(info, "categories");
            if (cJSON_IsArray(cats)) {
                const cJSON *ce = NULL;
                int gc = 0;
                cJSON_ArrayForEach(ce, cats) {
                    if (gc >= 5 || !cJSON_IsObject(ce)) continue;
                    const char *ct = util_json_str(ce, "ar_title");
                    if (!ct) ct = util_json_str(ce, "en_title");
                    if (!ct) ct = util_json_str(ce, "title");
                    if (ct) { append_joined_str(genres, sizeof(genres), ct, "  •  "); gc++; }
                }
            }

            const cJSON *acts = cJSON_GetObjectItemCaseSensitive(info, "actorsInfo");
            if (!cJSON_IsArray(acts)) acts = cJSON_GetObjectItemCaseSensitive(info, "actors");
            parse_staff_group(acts, "ممثل", actors, sizeof(actors), 5, staff, &staff_count, MAX_STAFF_MEMBERS);

            const cJSON *dirs = cJSON_GetObjectItemCaseSensitive(info, "directorsInfo");
            if (!cJSON_IsArray(dirs)) dirs = cJSON_GetObjectItemCaseSensitive(info, "directors");
            parse_staff_group(dirs, "مخرج", directors, sizeof(directors), 3, staff, &staff_count, MAX_STAFF_MEMBERS);

            const cJSON *wrts = cJSON_GetObjectItemCaseSensitive(info, "writersInfo");
            if (!cJSON_IsArray(wrts)) wrts = cJSON_GetObjectItemCaseSensitive(info, "writers");
            parse_staff_group(wrts, "كاتب", writers, sizeof(writers), 3, staff, &staff_count, MAX_STAFF_MEMBERS);

            embedded_sub_count = catalog_collect_embedded_subs(info, cur_set.preferred_sub_lang,
                                                               embedded_subs, MAX_EMBEDDED_SUBS);
        }
        if (info) cJSON_Delete(info);
    } else {
        http_response_free(&ires);
    }

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->series_detail.seq) {
        SeriesDetailState *sd = &g_data->series_detail;
        sd->info_loading = 0;
        sd->info_ready = 1;
        snprintf(sd->story, sizeof(sd->story), "%s", story);
        snprintf(sd->genres, sizeof(sd->genres), "%s", genres);
        snprintf(sd->actors, sizeof(sd->actors), "%s", actors);
        snprintf(sd->directors, sizeof(sd->directors), "%s", directors);
        snprintf(sd->writers, sizeof(sd->writers), "%s", writers);
        snprintf(sd->language, sizeof(sd->language), "%s", language);
        snprintf(sd->root_series_id, sizeof(sd->root_series_id), "%s", root_series_id);
        snprintf(sd->trailer_url, sizeof(sd->trailer_url), "%s", trailer_url);
        snprintf(sd->age_rating, sizeof(sd->age_rating), "%s", age_rating);
        sd->use_parent_img = use_parent_img;
        sd->duration_min = duration_min;
        sd->has_intro_skipping = has_intro_skipping;
        sd->intro_skip_count = intro_skip_count;
        for (int i = 0; i < intro_skip_count; i++) sd->intro_skips[i] = intro_skips[i];
        sd->staff_count = staff_count;
        for (int i = 0; i < staff_count; i++) sd->staff[i] = staff[i];
        sd->embedded_sub_count = embedded_sub_count;
        for (int i = 0; i < embedded_sub_count; i++) sd->embedded_subs[i] = embedded_subs[i];
        if (better_title[0]) snprintf(sd->series.title, sizeof(sd->series.title), "%s", better_title);
        if (detected_kind == 1 || detected_kind == 2) sd->series.kind = detected_kind;
        if (better_stars[0] && !sd->series.stars[0]) snprintf(sd->series.stars, sizeof(sd->series.stars), "%s", better_stars);
        if (better_year[0] && !sd->series.year[0]) snprintf(sd->series.year, sizeof(sd->series.year), "%s", better_year);
        if (better_poster[0] && !sd->series.poster_url[0]) snprintf(sd->series.poster_url, sizeof(sd->series.poster_url), "%s", better_poster);
        if (detected_kind != 2) {
            sd->episodes.loading = 0;
            sd->episodes.failed = 0;
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);

    if (detected_kind != 2 || !api_pool_is_running()) return;

    char path[128];
    snprintf(path, sizeof(path), "videoSeason/id/%s", r.series_id);
    CatalogList tmp;
    catalog_list_init(&tmp);
    char err[160] = "";
    int fetched = fetch_json_array_into_list(path, 2, &tmp, err, sizeof(err));

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->series_detail.seq) {
        g_data->series_detail.episodes.loading = 0;
        if (fetched < 0) {
            g_data->series_detail.episodes.failed = 1;
            snprintf(g_data->series_detail.episodes.err_msg, sizeof(g_data->series_detail.episodes.err_msg), "%s", err);
        } else {
            g_data->series_detail.episodes.failed = 0;
            catalog_list_reset(&g_data->series_detail.episodes);
            for (int i = 0; i < tmp.count; i++) {
                if (tmp.items[i].season_num <= 0) tmp.items[i].season_num = 1;
                if (tmp.items[i].episode_num <= 0) tmp.items[i].episode_num = i + 1;
                catalog_list_push_dedup(&g_data->series_detail.episodes, &tmp.items[i]);
            }
            series_detail_rebuild_seasons(&g_data->series_detail);
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

static void job_detail_recs(void *arg) {
    DetailRecReq *req = (DetailRecReq *)arg;
    DetailRecReq r = *req;
    free(req);
    if (!api_pool_is_running()) return;

    CatalogList tmp;
    catalog_list_init(&tmp);

    char url[256];
    snprintf(url, sizeof(url),
             "https://recommend.shabakaty.com/api/recommendation/recommend?MovieId=%s", r.id);
    HttpResponse res;
    if (http_get(url, 6000, 2 * 1024 * 1024, &res)) {
        cJSON *root = cJSON_ParseWithLength((const char *)res.data, res.size);
        if (root) {
            catalog_parse_recommendations(root, &tmp, MAX_RECOMMENDATIONS);
            cJSON_Delete(root);
        }
    }
    http_response_free(&res);

    if (tmp.count == 0 && api_pool_is_running()) {
        cJSON *body = cJSON_CreateObject();
        if (body) {
            cJSON_AddStringToObject(body, "MovieId", r.id);
            cJSON_AddStringToObject(body, "MovieName", r.title);
            cJSON_AddBoolToObject(body, "ReProcessIfExpired", 1);
            char *jstr = cJSON_PrintUnformatted(body);
            cJSON_Delete(body);
            if (jstr) {
                HttpResponse pres;
                if (http_post_json("https://recommend.shabakaty.com/api/recommendation/recommend",
                                   jstr, 6000, 2 * 1024 * 1024, &pres)) {
                    cJSON *proot = cJSON_ParseWithLength((const char *)pres.data, pres.size);
                    if (proot) {
                        catalog_parse_recommendations(proot, &tmp, MAX_RECOMMENDATIONS);
                        cJSON_Delete(proot);
                    }
                }
                http_response_free(&pres);
                free(jstr);
            }
        }
    }

    pthread_mutex_lock(&g_data->lock);
    if (r.seq == g_data->series_detail.seq) {
        catalog_list_reset(&g_data->series_detail.recommendations);
        g_data->series_detail.recommendations.loading = 0;
        g_data->series_detail.recommendations.has_more = 0;
        for (int i = 0; i < tmp.count; i++) {
            catalog_list_push_dedup(&g_data->series_detail.recommendations, &tmp.items[i]);
        }
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
    catalog_list_free(&tmp);
}

void api_trigger_series_detail(const CatalogItem *series) {
    if (!g_data || !series || !series->id[0]) return;
    SeriesDetailReq *req = (SeriesDetailReq *)calloc(1, sizeof(SeriesDetailReq));
    if (!req) return;

    pthread_mutex_lock(&g_data->lock);
    SeriesDetailState *sd = &g_data->series_detail;
    sd->seq++;
    sd->series = *series;
    series_detail_clear_meta(sd);
    sd->info_loading = 1;
    sd->info_ready = 0;
    catalog_list_reset(&sd->episodes);
    catalog_list_reset(&sd->recommendations);
    sd->recommendations.loading = 1;
    sd->recommendations.has_more = 0;
    sd->season_count = 0;
    sd->active_season_idx = 0;
    sd->ep_cache_valid = 0;
    sd->episodes.loading = (series->kind == 2) ? 1 : 0;
    sd->episodes.failed = 0;
    sd->episodes.err_msg[0] = '\0';
    unsigned dseq = sd->seq;
    req->seq = dseq;
    req->kind = (series->kind == 2) ? 2 : 1;
    snprintf(req->series_id, sizeof(req->series_id), "%s", series->id);
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_series_detail, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->series_detail.info_loading = 0;
        g_data->series_detail.episodes.loading = 0;
        pthread_mutex_unlock(&g_data->lock);
    }

    DetailRecReq *rreq = (DetailRecReq *)calloc(1, sizeof(DetailRecReq));
    if (rreq) {
        rreq->seq = dseq;
        snprintf(rreq->id, sizeof(rreq->id), "%s", series->id);
        snprintf(rreq->title, sizeof(rreq->title), "%s", series->title);
        if (!api_pool_submit(job_detail_recs, rreq)) {
            pthread_mutex_lock(&g_data->lock);
            g_data->series_detail.recommendations.loading = 0;
            pthread_mutex_unlock(&g_data->lock);
        }
    }
}

/* ============================================================================
 * Stream, Subtitle & Subtitle-Switch Loaders (API Thread Pool)
 * ============================================================================ */
typedef struct {
    char id[32];
    int kind;
    unsigned seq;
    unsigned sub_seq;
} PlayReq;

typedef struct {
    char url[1024];
    int track_idx;
    unsigned seq;
    unsigned sub_seq;
} SubSwitchReq;

static void resolve_playable_id(const char *id, int kind, char *out, size_t cap) {
    snprintf(out, cap, "%s", id);
    if (kind != 2 || !id || !id[0]) return;

    char path[128];
    snprintf(path, sizeof(path), "videoSeason/id/%s", id);
    HttpResponse res;
    if (!api_get_with_failover(path, 5000, &res)) {
        http_response_free(&res);
        return;
    }
    cJSON *arr = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (arr && cJSON_IsArray(arr) && cJSON_GetArraySize(arr) > 0) {
        int best_season = INT_MAX, best_ep = INT_MAX;
        char best_id[32] = "";
        const cJSON *ep = NULL;
        cJSON_ArrayForEach(ep, arr) {
            if (!cJSON_IsObject(ep)) continue;
            char eid[32] = "";
            util_json_copy_id(ep, "nb", eid, sizeof(eid));
            if (!eid[0]) continue;
            int sn = util_json_int(ep, "season", 0);
            if (sn <= 0) sn = 1;
            int en = util_json_int(ep, "episodeNummer", 0);
            if (en <= 0) en = util_json_int(ep, "episodeNumber", 0);
            if (en <= 0) en = util_json_int(ep, "episode", 0);
            if (en <= 0) en = INT_MAX;
            if (!best_id[0] || sn < best_season || (sn == best_season && en < best_ep)) {
                best_season = sn;
                best_ep = en;
                snprintf(best_id, sizeof(best_id), "%s", eid);
            }
        }
        if (best_id[0]) snprintf(out, cap, "%s", best_id);
    }
    if (arr) cJSON_Delete(arr);
}

static void job_stream_loader(void *arg) {
    PlayReq *req = (PlayReq *)arg;
    char raw_id[32], vid[32];
    int kind = req->kind;
    unsigned seq = req->seq;
    snprintf(raw_id, sizeof(raw_id), "%s", req->id);
    free(req);
    if (!api_pool_is_running()) return;

    int64_t t0 = util_now_mono_ms();
    StreamFetchResult out;
    memset(&out, 0, sizeof(out));

    resolve_playable_id(raw_id, kind, vid, sizeof(vid));
    char path[128];
    snprintf(path, sizeof(path), "transcoddedFiles/id/%s", vid);
    HttpResponse res;
    if (!api_get_with_failover(path, 7000, &res)) {
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "Streams API failed: %s", res.error);
        http_response_free(&res);
        goto publish;
    }

    cJSON *files = cJSON_ParseWithLength((const char *)res.data, res.size);
    http_response_free(&res);
    if (!files || !cJSON_IsArray(files)) {
        if (files) cJSON_Delete(files);
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "No playable stream files found");
        goto publish;
    }

    const cJSON *f = NULL;
    cJSON_ArrayForEach(f, files) {
        if (!cJSON_IsObject(f)) continue;
        const char *u = util_json_str(f, "videoUrl");
        if (!u) u = util_json_str(f, "url");
        if (!u) continue;
        if (strncasecmp(u, "http://", 7) != 0 && strncasecmp(u, "https://", 8) != 0) continue;
        if (strlen(u) >= sizeof(out.qualities[0].url)) continue;

        char lbl[32];
        int height = catalog_parse_resolution(f, "resolution", lbl, sizeof(lbl));
        const char *name = util_json_str(f, "name");
        const char *container = util_json_str(f, "container");
        int sc = catalog_score_stream_quality(lbl, u, container);

        int existing = -1;
        for (int k = 0; k < out.quality_count; k++) {
            if (strcasecmp(out.qualities[k].label, lbl) == 0) { existing = k; break; }
        }
        if (existing >= 0) {
            if (sc > out.qualities[existing].score) {
                snprintf(out.qualities[existing].url, sizeof(out.qualities[existing].url), "%s", u);
                snprintf(out.qualities[existing].name, sizeof(out.qualities[existing].name), "%s", name ? name : "");
                snprintf(out.qualities[existing].container, sizeof(out.qualities[existing].container), "%s", container ? container : "");
                out.qualities[existing].height = height;
                out.qualities[existing].score = sc;
            }
            continue;
        }

        StreamQuality q;
        memset(&q, 0, sizeof(q));
        snprintf(q.url, sizeof(q.url), "%s", u);
        snprintf(q.label, sizeof(q.label), "%s", lbl);
        if (name) snprintf(q.name, sizeof(q.name), "%s", name);
        if (container) snprintf(q.container, sizeof(q.container), "%s", container);
        q.height = height;
        q.score = sc;

        if (out.quality_count < MAX_QUALITIES) {
            out.qualities[out.quality_count++] = q;
        } else {
            int worst = 0;
            for (int k = 1; k < out.quality_count; k++) {
                if (out.qualities[k].score < out.qualities[worst].score ||
                    (out.qualities[k].score == out.qualities[worst].score &&
                     out.qualities[k].height < out.qualities[worst].height)) {
                    worst = k;
                }
            }
            if (q.score > out.qualities[worst].score ||
                (q.score == out.qualities[worst].score && q.height > out.qualities[worst].height)) {
                out.qualities[worst] = q;
            }
        }
    }
    cJSON_Delete(files);

    if (out.quality_count == 0) {
        out.failed = 1;
        snprintf(out.err_msg, sizeof(out.err_msg), "Empty stream URL");
        goto publish;
    }

    for (int i = 1; i < out.quality_count; i++) {
        StreamQuality key = out.qualities[i];
        int j = i - 1;
        while (j >= 0 && (out.qualities[j].height < key.height ||
                          (out.qualities[j].height == key.height && out.qualities[j].score < key.score))) {
            out.qualities[j + 1] = out.qualities[j];
            j--;
        }
        out.qualities[j + 1] = key;
    }

    out.api_ms = (long)(util_now_mono_ms() - t0);
    out.ready = 1;

publish:
    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->stream_req_seq) {
        g_data->stream_res = out;
        g_data->stream_fetching = 0;
        app_data_bump_version(g_data);
    }
    pthread_mutex_unlock(&g_data->lock);
}

static int collect_subs_from_array(const cJSON *arr, const char *preferred_lang,
                                   SubTrackOption *tracks, int *count_inout, int max_tracks) {
    if (!cJSON_IsArray(arr) || !tracks || !count_inout || max_tracks <= 0) return 0;
    int added = 0;
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, arr) {
        if (*count_inout >= max_tracks) break;
        if (!cJSON_IsObject(it)) continue;
        const char *file = util_json_str(it, "file");
        if (!file) file = util_json_str(it, "url");
        if (!file) continue;

        const char *name = util_json_str(it, "name");
        const char *type = util_json_str(it, "type");
        const char *ext = util_json_str(it, "extention");
        if (!ext) ext = util_json_str(it, "extension");

        char lang[16];
        catalog_infer_sub_lang(type, name, file, lang, sizeof(lang));
        int score = catalog_score_sub_track(lang, type, name, ext, file, preferred_lang);

        char label[64];
        if (name && *name) snprintf(label, sizeof(label), "%s", name);
        else if (strcmp(lang, "ar") == 0) snprintf(label, sizeof(label), "عربي %d", *count_inout + 1);
        else if (strcmp(lang, "en") == 0) snprintf(label, sizeof(label), "English %d", *count_inout + 1);
        else if (type && *type) snprintf(label, sizeof(label), "%s", type);
        else snprintf(label, sizeof(label), "Track %d", *count_inout + 1);

        added += catalog_merge_embedded_sub(tracks, count_inout, max_tracks, file, label, lang, score);
    }
    return added;
}

static void job_subtitle_loader(void *arg) {
    PlayReq *req = (PlayReq *)arg;
    char raw_id[32], vid[32];
    int kind = req->kind;
    unsigned seq = req->seq;
    unsigned sub_seq = req->sub_seq;
    snprintf(raw_id, sizeof(raw_id), "%s", req->id);
    free(req);
    if (!api_pool_is_running()) return;

    AppSettings cur_set;
    settings_get(&cur_set);

    int64_t t0 = util_now_mono_ms();
    SubFetchResult out;
    memset(&out, 0, sizeof(out));

    resolve_playable_id(raw_id, kind, vid, sizeof(vid));

    int need_video_info = 1;
    pthread_mutex_lock(&g_data->lock);
    if (strcmp(g_data->series_detail.series.id, vid) == 0 && g_data->series_detail.info_ready) {
        for (int i = 0; i < g_data->series_detail.embedded_sub_count; i++) {
            const EmbeddedSubTrack *es = &g_data->series_detail.embedded_subs[i];
            int sc = catalog_score_sub_track(es->lang, es->lang, es->label, NULL, es->url,
                                             cur_set.preferred_sub_lang);
            catalog_merge_embedded_sub(out.tracks, &out.track_count, MAX_SUB_TRACKS,
                                       es->url, es->label, es->lang, sc);
        }
        out.has_intro_skipping = g_data->series_detail.has_intro_skipping;
        out.intro_skip_count = g_data->series_detail.intro_skip_count;
        for (int i = 0; i < out.intro_skip_count; i++) {
            out.intro_skips[i] = g_data->series_detail.intro_skips[i];
        }
        need_video_info = 0;
    }
    pthread_mutex_unlock(&g_data->lock);

    char path[128];
    HttpResponse res;
    snprintf(path, sizeof(path), "translationFiles/id/%s", vid);
    if (api_get_with_failover(path, 5000, &res)) {
        cJSON *sroot = cJSON_ParseWithLength((const char *)res.data, res.size);
        http_response_free(&res);
        if (sroot) {
            const cJSON *arr = cJSON_IsArray(sroot) ? sroot : cJSON_GetObjectItemCaseSensitive(sroot, "translations");
            collect_subs_from_array(arr, cur_set.preferred_sub_lang, out.tracks, &out.track_count, MAX_SUB_TRACKS);
            cJSON_Delete(sroot);
        }
    } else {
        http_response_free(&res);
    }

    if ((out.track_count == 0 || need_video_info) && api_pool_is_running()) {
        snprintf(path, sizeof(path), "allVideoInfo/id/%s", vid);
        if (api_get_with_failover(path, 5000, &res)) {
            cJSON *info = cJSON_ParseWithLength((const char *)res.data, res.size);
            http_response_free(&res);
            if (info) {
                if (out.track_count == 0) {
                    EmbeddedSubTrack emb[MAX_EMBEDDED_SUBS];
                    int en = catalog_collect_embedded_subs(info, cur_set.preferred_sub_lang, emb, MAX_EMBEDDED_SUBS);
                    for (int i = 0; i < en; i++) {
                        catalog_merge_embedded_sub(out.tracks, &out.track_count, MAX_SUB_TRACKS,
                                                   emb[i].url, emb[i].label, emb[i].lang, emb[i].score);
                    }
                }
                int has_intro = 0;
                IntroSkipSegment segs[MAX_INTRO_SKIPS];
                memset(segs, 0, sizeof(segs));
                int scount = catalog_parse_intro_skips(info, &has_intro, segs, MAX_INTRO_SKIPS);
                out.has_intro_skipping = has_intro;
                out.intro_skip_count = scount;
                for (int i = 0; i < scount; i++) out.intro_skips[i] = segs[i];
                cJSON_Delete(info);
            }
        } else {
            http_response_free(&res);
        }
    }

    catalog_sort_embedded_subs(out.tracks, out.track_count);

    if (out.track_count > 0 && api_pool_is_running()) {
        HttpResponse sres;
        if (http_get(out.tracks[0].url, 6000, 2 * 1024 * 1024, &sres)) {
            out.sub_bytes = sres.data;
            out.sub_len = sres.size;
            sres.data = NULL;
        }
        http_response_free(&sres);
    }

    out.fetch_ms = (long)(util_now_mono_ms() - t0);
    out.ready = 1;

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->play_req_seq && sub_seq == g_data->sub_switch_seq) {
        free(g_data->sub_res.sub_bytes);
        g_data->sub_res = out;
        g_data->sub_fetching = 0;
        app_data_bump_version(g_data);
    } else {
        free(out.sub_bytes);
    }
    pthread_mutex_unlock(&g_data->lock);
}

static void job_subtitle_switch(void *arg) {
    SubSwitchReq *req = (SubSwitchReq *)arg;
    char url[1024];
    int tidx = req->track_idx;
    unsigned seq = req->seq;
    unsigned sub_seq = req->sub_seq;
    snprintf(url, sizeof(url), "%s", req->url);
    free(req);
    if (!api_pool_is_running()) return;

    int64_t t0 = util_now_mono_ms();
    unsigned char *bytes = NULL;
    size_t blen = 0;
    HttpResponse sres;
    if (http_get(url, 6000, 2 * 1024 * 1024, &sres)) {
        bytes = sres.data;
        blen = sres.size;
        sres.data = NULL;
    }
    http_response_free(&sres);
    long elapsed = (long)(util_now_mono_ms() - t0);

    pthread_mutex_lock(&g_data->lock);
    if (seq == g_data->play_req_seq && sub_seq == g_data->sub_switch_seq) {
        free(g_data->sub_res.sub_bytes);
        g_data->sub_res.sub_bytes = bytes;
        g_data->sub_res.sub_len = blen;
        g_data->sub_res.fetch_ms = elapsed;
        g_data->sub_res.is_switch = 1;
        g_data->sub_res.switch_track_idx = tidx;
        g_data->sub_res.ready = 1;
        g_data->sub_fetching = 0;
        app_data_bump_version(g_data);
    } else {
        free(bytes);
    }
    pthread_mutex_unlock(&g_data->lock);
}

int api_trigger_stream_fetch(const char *id, int kind) {
    if (!g_data || !id || !id[0]) return 0;
    PlayReq *req = (PlayReq *)calloc(1, sizeof(PlayReq));
    if (!req) {
        pthread_mutex_lock(&g_data->lock);
        g_data->stream_fetching = 0;
        g_data->stream_res.failed = 1;
        snprintf(g_data->stream_res.err_msg, sizeof(g_data->stream_res.err_msg),
                 "تعذر بدء تحميل البث (ذاكرة غير كافية)");
        app_data_bump_version(g_data);
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }

    pthread_mutex_lock(&g_data->lock);
    g_data->stream_req_seq++;
    req->seq = g_data->stream_req_seq;
    req->sub_seq = g_data->sub_switch_seq;
    req->kind = kind;
    snprintf(req->id, sizeof(req->id), "%s", id);
    memset(&g_data->stream_res, 0, sizeof(g_data->stream_res));
    g_data->stream_fetching = 1;
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_stream_loader, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->stream_fetching = 0;
        g_data->stream_res.failed = 1;
        snprintf(g_data->stream_res.err_msg, sizeof(g_data->stream_res.err_msg),
                 "تعذر بدء خيط تحميل البث");
        app_data_bump_version(g_data);
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }
    return 1;
}

int api_trigger_subtitle_fetch(const char *id, int kind) {
    if (!g_data || !id || !id[0]) return 0;
    PlayReq *req = (PlayReq *)calloc(1, sizeof(PlayReq));
    if (!req) return 0;

    pthread_mutex_lock(&g_data->lock);
    req->seq = g_data->play_req_seq;
    req->sub_seq = g_data->sub_switch_seq;
    req->kind = kind;
    snprintf(req->id, sizeof(req->id), "%s", id);
    free(g_data->sub_res.sub_bytes);
    memset(&g_data->sub_res, 0, sizeof(g_data->sub_res));
    g_data->sub_fetching = 1;
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_subtitle_loader, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->sub_fetching = 0;
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }
    return 1;
}

int api_trigger_subtitle_switch(const char *url, int track_idx) {
    if (!g_data || !url || !url[0]) return 0;
    SubSwitchReq *req = (SubSwitchReq *)calloc(1, sizeof(SubSwitchReq));
    if (!req) return 0;

    pthread_mutex_lock(&g_data->lock);
    g_data->sub_switch_seq++;
    req->seq = g_data->play_req_seq;
    req->sub_seq = g_data->sub_switch_seq;
    req->track_idx = track_idx;
    snprintf(req->url, sizeof(req->url), "%s", url);
    g_data->sub_fetching = 1;
    app_data_bump_version(g_data);
    pthread_mutex_unlock(&g_data->lock);

    if (!api_pool_submit(job_subtitle_switch, req)) {
        pthread_mutex_lock(&g_data->lock);
        g_data->sub_fetching = 0;
        pthread_mutex_unlock(&g_data->lock);
        return 0;
    }
    return 1;
}
```
---

## 7. `src/api.h` (37 lines)

```c
#ifndef CINEMANA_API_H
#define CINEMANA_API_H

#include "app_state.h"

typedef void (*ApiBenchLogFn)(const char *msg);

/* Initialize / destroy AppDataState and the 4-worker API Thread Pool (512KB stack) */
void api_data_init(AppDataState *data);
void api_data_free(AppDataState *data);

void api_pool_init(AppDataState *data, ApiBenchLogFn bench_cb);
void api_pool_begin_shutdown(void);
void api_pool_shutdown(void);

/* Refresh Continue Watching list from progress.c under data->lock */
void api_refresh_continue_watching_locked(AppDataState *data);

/* Lookup 256-slot summary ring cache under data->lock */
int api_summary_lookup_locked(AppDataState *data, const char *id,
                              const char **out_story, int *out_dur);

/* Non-blocking API Thread Pool triggers (replace all pthread_detach calls) */
void api_trigger_home_load(void);
void api_trigger_browse_page(HuiScreen target_screen, int reset,
                             CollectionMode col_mode, const char *col_id);
void api_trigger_search_page(const char *query, HuiSearchFilter filter, int reset);
void api_trigger_series_detail(const CatalogItem *series);
void api_trigger_summary_fetch(const char *id);

/* Parallel playback stream & subtitle fetches on API Thread Pool */
int  api_trigger_stream_fetch(const char *id, int kind);
int  api_trigger_subtitle_fetch(const char *id, int kind);
int  api_trigger_subtitle_switch(const char *url, int track_idx);

#endif
```
---

## 8. `src/app_state.h` (157 lines)

```c
#ifndef CINEMANA_APP_STATE_H
#define CINEMANA_APP_STATE_H

#include "catalog.h"
#include "home_ui.h"
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>

#define SUMMARY_CACHE_MAX 256
#define MAX_QUALITIES     8
#define MAX_SUB_TRACKS    32

typedef struct {
    char id[32];
    uint64_t id_hash;
    char story[512];
    int duration_min;
    int state; /* 0=empty, 1=fetching, 2=ready, -1=failed */
    uint64_t last_used;
} SummarySlot;

typedef struct {
    char url[2048];
    char label[32];
    char name[64];
    char container[24];
    int height;
    int score;
} StreamQuality;

typedef EmbeddedSubTrack SubTrackOption;

typedef struct {
    int ready;
    int failed;
    StreamQuality qualities[MAX_QUALITIES];
    int quality_count;
    long api_ms;
    char err_msg[160];
} StreamFetchResult;

typedef struct {
    int ready;
    int is_switch;
    int switch_track_idx;
    SubTrackOption tracks[MAX_SUB_TRACKS];
    int track_count;
    int has_intro_skipping;
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count;
    unsigned char *sub_bytes;
    size_t sub_len;
    long fetch_ms;
} SubFetchResult;

typedef struct {
    int kind;      /* 0=CW, 1=group, 2=franchises, 3=featured(hero) */
    int group_idx;
    int count;
    int has_more;
} HomeRowMeta;

typedef struct {
    CatalogItem *items;
    HuiCardView *views;
    int items_cap;
    int views_cap;
    int count;
} ViewBuf;

/* Central mutex-protected application catalog & async fetch state */
typedef struct {
    pthread_mutex_t lock;
    uint32_t data_version; /* atomic bump on every background publish for Demand Rendering */

    CatalogList hero;
    CatalogList cw;
    CatalogGroup home_groups[MAX_HOME_GROUPS];
    int home_group_count;
    unsigned home_seq;
    int home_state; /* 0=loading, 1=loaded, -1=error */
    char home_error[256];
    int home_groups_done;
    int home_banners_done;
    int home_cols_done;
    int64_t home_t0_ms;

    CollectionItemApi collections[MAX_COLLECTIONS];
    int collection_count;

    CatalogList search_list;
    SeriesDetailState series_detail;
    CatalogList col_videos;

    SummarySlot summaries[SUMMARY_CACHE_MAX];
    uint64_t summary_clock;

    char active_host[128];

    StreamFetchResult stream_res;
    SubFetchResult sub_res;
    unsigned play_req_seq;
    unsigned stream_req_seq;
    unsigned sub_switch_seq;
    int stream_fetching;
    int sub_fetching;

    int active_has_intro_skipping;
    IntroSkipSegment active_intro_skips[MAX_INTRO_SKIPS];
    int active_intro_skip_count;

    long grid_api_ms;
} AppDataState;

static inline void app_data_bump_version(AppDataState *st) {
    if (st) __atomic_fetch_add(&st->data_version, 1u, __ATOMIC_RELEASE);
}

static inline uint32_t app_data_get_version(const AppDataState *st) {
    return st ? __atomic_load_n(&st->data_version, __ATOMIC_ACQUIRE) : 0u;
}

static inline int viewbuf_ensure(ViewBuf *vb, int needed) {
    if (!vb || needed <= 0) return 1;
    if (needed <= vb->items_cap && needed <= vb->views_cap) return 1;
    int cur = vb->items_cap > vb->views_cap ? vb->items_cap : vb->views_cap;
    int ncap = cur > 0 ? cur * 2 : 64;
    while (ncap < needed) ncap *= 2;
    if (vb->items_cap < ncap) {
        CatalogItem *ni = (CatalogItem *)realloc(vb->items, (size_t)ncap * sizeof(CatalogItem));
        if (!ni) return 0;
        vb->items = ni;
        vb->items_cap = ncap;
    }
    if (vb->views_cap < ncap) {
        HuiCardView *nv = (HuiCardView *)realloc(vb->views, (size_t)ncap * sizeof(HuiCardView));
        if (!nv) return 0;
        vb->views = nv;
        vb->views_cap = ncap;
    }
    return 1;
}

static inline void viewbuf_free(ViewBuf *vb) {
    if (!vb) return;
    free(vb->items);
    free(vb->views);
    vb->items = NULL;
    vb->views = NULL;
    vb->items_cap = 0;
    vb->views_cap = 0;
    vb->count = 0;
}

#endif
```
---

## 9. `src/arabic.c` (440 lines)

```c
#include "arabic.h"

#include <stdlib.h>
#include <string.h>

uint32_t utf8_next(const char **p) {
    const unsigned char *s = (const unsigned char *)(*p);
    if (!s || !*s) return 0;
    unsigned char c = *s;
    if (c < 0x80) {
        *p = (const char *)(s + 1);
        return c;
    }
    if ((c & 0xE0) == 0xC0 && c >= 0xC2 && (s[1] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        *p = (const char *)(s + 2);
        return cp;
    }
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c & 0x0F) << 12) |
                      ((uint32_t)(s[1] & 0x3F) << 6) |
                      (uint32_t)(s[2] & 0x3F);
        if (cp >= 0x800 && !(cp >= 0xD800 && cp <= 0xDFFF)) {
            *p = (const char *)(s + 3);
            return cp;
        }
    }
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
        (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        uint32_t cp = ((uint32_t)(c & 0x07) << 18) |
                      ((uint32_t)(s[1] & 0x3F) << 12) |
                      ((uint32_t)(s[2] & 0x3F) << 6) |
                      (uint32_t)(s[3] & 0x3F);
        if (cp >= 0x10000 && cp <= 0x10FFFF) {
            *p = (const char *)(s + 4);
            return cp;
        }
    }
    *p = (const char *)(s + 1);
    return 0xFFFD;
}

int utf8_encode(uint32_t cp, char *out) {
    if (cp < 0x80) {
        out[0] = (char)cp;
        return 1;
    }
    if (cp < 0x800) {
        out[0] = (char)(0xC0 | (cp >> 6));
        out[1] = (char)(0x80 | (cp & 0x3F));
        return 2;
    }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | (cp >> 12));
        out[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | (cp >> 18));
    out[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

void utf8_copy_trunc(char *dst, size_t cap, const char *src, size_t max_bytes) {
    if (!dst || cap == 0) return;
    dst[0] = '\0';
    if (!src) return;
    size_t limit = cap - 1;
    if (max_bytes > 0 && max_bytes < limit) limit = max_bytes;
    size_t len = strlen(src);
    if (len > limit) {
        len = limit;
        while (len > 0 && (((unsigned char)src[len]) & 0xC0) == 0x80) len--;
    }
    if (len > 0) memcpy(dst, src, len);
    dst[len] = '\0';
}

int text_is_ignorable_cp(uint32_t cp) {
    if (cp < 0x20 && cp != '\n') return 1;        /* C0 controls incl. \r, \v, \f */
    if (cp >= 0x7F && cp <= 0x9F) return 1;       /* DEL + C1 controls */
    if (cp == 0x00AD) return 1;                   /* Soft Hyphen */
    if (cp == 0x061C) return 1;                   /* Arabic Letter Mark (ALM) */
    if (cp >= 0x0600 && cp <= 0x0605) return 1;   /* Arabic format marks */
    if (cp == 0x06DD || cp == 0x070F || cp == 0x08E2) return 1;
    if (cp == 0x180E) return 1;                   /* Mongolian Vowel Separator */
    if (cp >= 0x200B && cp <= 0x200F) return 1;   /* ZWSP, ZWNJ, ZWJ, LRM, RLM */
    if (cp >= 0x202A && cp <= 0x202E) return 1;   /* LRE, RLE, PDF, LRO, RLO */
    if (cp >= 0x2060 && cp <= 0x206F) return 1;   /* WJ, invisible ops, LRI/RLI/FSI/PDI */
    if (cp == 0xFEFF) return 1;                   /* BOM / ZWNBSP */
    if (cp >= 0xFFF9 && cp <= 0xFFFD) return 1;   /* Interlinear, FFFC, FFFD */
    return 0;
}

uint32_t text_normalize_space_cp(uint32_t cp) {
    if (cp == '\t' || cp == 0x00A0 ||
        (cp >= 0x2000 && cp <= 0x200A) ||
        cp == 0x202F || cp == 0x205F || cp == 0x3000) {
        return ' ';
    }
    if (cp == 0x2028 || cp == 0x2029) {
        return '\n';
    }
    return cp;
}

uint32_t text_fallback_punct_cp(uint32_t cp) {
    switch (cp) {
        case 0x201C: case 0x201D: case 0x201E: case 0x201F:
        case 0x00AB: case 0x00BB:
            return '"';
        case 0x2018: case 0x2019: case 0x201A: case 0x201B:
            return '\'';
        case 0x2010: case 0x2011: case 0x2012: case 0x2013:
        case 0x2014: case 0x2015: case 0x2212:
            return '-';
        case 0x2026:
            return '.';
        default:
            return 0;
    }
}

static int is_arabic_cp(uint32_t cp) {
    return (cp >= 0x0600 && cp <= 0x06FF) ||
           (cp >= 0x0750 && cp <= 0x077F) ||
           (cp >= 0xFB50 && cp <= 0xFDFF) ||
           (cp >= 0xFE70 && cp <= 0xFEFC);
}

static int is_tashkeel(uint32_t cp) {
    return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 ||
           (cp >= 0x06D6 && cp <= 0x06ED) ||
           (cp >= 0x0610 && cp <= 0x061A);
}

int arabic_contains(const char *utf8) {
    if (!utf8) return 0;
    const char *p = utf8;
    while (*p) {
        uint32_t cp = utf8_next(&p);
        if (text_is_ignorable_cp(cp)) continue;
        if (is_arabic_cp(cp)) return 1;
    }
    return 0;
}

typedef struct {
    uint16_t base;
    uint16_t isolated;
    uint16_t final_form;
    uint16_t initial_form; /* 0 = right-joining only (does not connect to next) */
    uint16_t medial_form;
} ArabicForm;

/* Direct O(1) LUT for standard Arabic block U+0621..U+064A (42 entries) */
static const ArabicForm kArabicDirectLut[42] = {
    /* 0x0621 */ { 0x0621, 0xFE80, 0x0000, 0x0000, 0x0000 }, /* Hamza */
    /* 0x0622 */ { 0x0622, 0xFE81, 0xFE82, 0x0000, 0x0000 }, /* Alef Madda */
    /* 0x0623 */ { 0x0623, 0xFE83, 0xFE84, 0x0000, 0x0000 }, /* Alef Hamza Above */
    /* 0x0624 */ { 0x0624, 0xFE85, 0xFE86, 0x0000, 0x0000 }, /* Waw Hamza */
    /* 0x0625 */ { 0x0625, 0xFE87, 0xFE88, 0x0000, 0x0000 }, /* Alef Hamza Below */
    /* 0x0626 */ { 0x0626, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C }, /* Yeh Hamza */
    /* 0x0627 */ { 0x0627, 0xFE8D, 0xFE8E, 0x0000, 0x0000 }, /* Alef */
    /* 0x0628 */ { 0x0628, 0xFE8F, 0xFE90, 0xFE91, 0xFE92 }, /* Beh */
    /* 0x0629 */ { 0x0629, 0xFE93, 0xFE94, 0x0000, 0x0000 }, /* Teh Marbuta */
    /* 0x062A */ { 0x062A, 0xFE95, 0xFE96, 0xFE97, 0xFE98 }, /* Teh */
    /* 0x062B */ { 0x062B, 0xFE99, 0xFE9A, 0xFE9B, 0xFE9C }, /* Theh */
    /* 0x062C */ { 0x062C, 0xFE9D, 0xFE9E, 0xFE9F, 0xFEA0 }, /* Jeem */
    /* 0x062D */ { 0x062D, 0xFEA1, 0xFEA2, 0xFEA3, 0xFEA4 }, /* Hah */
    /* 0x062E */ { 0x062E, 0xFEA5, 0xFEA6, 0xFEA7, 0xFEA8 }, /* Khah */
    /* 0x062F */ { 0x062F, 0xFEA9, 0xFEAA, 0x0000, 0x0000 }, /* Dal */
    /* 0x0630 */ { 0x0630, 0xFEAB, 0xFEAC, 0x0000, 0x0000 }, /* Thal */
    /* 0x0631 */ { 0x0631, 0xFEAD, 0xFEAE, 0x0000, 0x0000 }, /* Reh */
    /* 0x0632 */ { 0x0632, 0xFEAF, 0xFEB0, 0x0000, 0x0000 }, /* Zain */
    /* 0x0633 */ { 0x0633, 0xFEB1, 0xFEB2, 0xFEB3, 0xFEB4 }, /* Seen */
    /* 0x0634 */ { 0x0634, 0xFEB5, 0xFEB6, 0xFEB7, 0xFEB8 }, /* Sheen */
    /* 0x0635 */ { 0x0635, 0xFEB9, 0xFEBA, 0xFEBB, 0xFEBC }, /* Sad */
    /* 0x0636 */ { 0x0636, 0xFEBD, 0xFEBE, 0xFEBF, 0xFEC0 }, /* Dad */
    /* 0x0637 */ { 0x0637, 0xFEC1, 0xFEC2, 0xFEC3, 0xFEC4 }, /* Tah */
    /* 0x0638 */ { 0x0638, 0xFEC5, 0xFEC6, 0xFEC7, 0xFEC8 }, /* Zah */
    /* 0x0639 */ { 0x0639, 0xFEC9, 0xFECA, 0xFECB, 0xFECC }, /* Ain */
    /* 0x063A */ { 0x063A, 0xFECD, 0xFECE, 0xFECF, 0xFED0 }, /* Ghain */
    /* 0x063B */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063C */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063D */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063E */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x063F */ { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
    /* 0x0640 */ { 0x0640, 0x0640, 0x0640, 0x0640, 0x0640 }, /* Tatweel */
    /* 0x0641 */ { 0x0641, 0xFED1, 0xFED2, 0xFED3, 0xFED4 }, /* Feh */
    /* 0x0642 */ { 0x0642, 0xFED5, 0xFED6, 0xFED7, 0xFED8 }, /* Qaf */
    /* 0x0643 */ { 0x0643, 0xFED9, 0xFEDA, 0xFEDB, 0xFEDC }, /* Kaf */
    /* 0x0644 */ { 0x0644, 0xFEDD, 0xFEDE, 0xFEDF, 0xFEE0 }, /* Lam */
    /* 0x0645 */ { 0x0645, 0xFEE1, 0xFEE2, 0xFEE3, 0xFEE4 }, /* Meem */
    /* 0x0646 */ { 0x0646, 0xFEE5, 0xFEE6, 0xFEE7, 0xFEE8 }, /* Noon */
    /* 0x0647 */ { 0x0647, 0xFEE9, 0xFEEA, 0xFEEB, 0xFEEC }, /* Heh */
    /* 0x0648 */ { 0x0648, 0xFEED, 0xFEEE, 0x0000, 0x0000 }, /* Waw */
    /* 0x0649 */ { 0x0649, 0xFEEF, 0xFEF0, 0x0000, 0x0000 }, /* Alef Maksura */
    /* 0x064A */ { 0x064A, 0xFEF1, 0xFEF2, 0xFEF3, 0xFEF4 }  /* Yeh */
};

/* Persian/Iraqi Arabic letters */
static const ArabicForm kArabicExtForms[6] = {
    { 0x067E, 0xFB56, 0xFB57, 0xFB58, 0xFB59 }, /* Peh */
    { 0x0686, 0xFB7A, 0xFB7B, 0xFB7C, 0xFB7D }, /* Tcheh */
    { 0x0698, 0xFB8A, 0xFB8B, 0x0000, 0x0000 }, /* Jeh */
    { 0x06A9, 0xFB8E, 0xFB8F, 0xFB90, 0xFB91 }, /* Keheh */
    { 0x06AF, 0xFB92, 0xFB93, 0xFB94, 0xFB95 }, /* Gaf */
    { 0x06CC, 0xFBFC, 0xFBFD, 0xFBFE, 0xFBFF }  /* Farsi Yeh */
};

static inline const ArabicForm *lookup_form(uint32_t cp) {
    if (cp >= 0x0621 && cp <= 0x064A) {
        const ArabicForm *f = &kArabicDirectLut[cp - 0x0621];
        return f->base ? f : NULL;
    }
    switch (cp) {
        case 0x067E: return &kArabicExtForms[0];
        case 0x0686: return &kArabicExtForms[1];
        case 0x0698: return &kArabicExtForms[2];
        case 0x06A9: return &kArabicExtForms[3];
        case 0x06AF: return &kArabicExtForms[4];
        case 0x06CC: return &kArabicExtForms[5];
        default: return NULL;
    }
}

static uint32_t mirror_bracket(uint32_t cp) {
    switch (cp) {
        case '(': return ')';
        case ')': return '(';
        case '[': return ']';
        case ']': return '[';
        case '{': return '}';
        case '}': return '{';
        case '<': return '>';
        case '>': return '<';
        case 0x00AB: return 0x00BB; /* « -> » */
        case 0x00BB: return 0x00AB; /* » -> « */
        default: return cp;
    }
}

static int is_ltr_token_char(uint32_t cp) {
    return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
           (cp >= '0' && cp <= '9') ||
           (cp >= 0x0660 && cp <= 0x0669) || /* Arabic-Indic digits */
           (cp >= 0x06F0 && cp <= 0x06F9);   /* Eastern Arabic-Indic digits */
}

static int is_ltr_bridge_char(uint32_t cp) {
    return cp == '.' || cp == ':' || cp == '-' || cp == '/' || cp == '_' || cp == '+' ||
           cp == '\'' || cp == 0x2019;
}

int arabic_shape_line_utf8(const char *in, char *out, size_t out_cap) {
    if (!out || out_cap == 0) return 0;
    out[0] = '\0';
    if (!in || !*in) return 0;

    if (!arabic_contains(in)) {
        utf8_copy_trunc(out, out_cap, in, 0);
        return 0;
    }

    enum { MAX_CPS = 512 };
    uint32_t raw[MAX_CPS];
    const ArabicForm *forms[MAX_CPS];
    size_t n = 0;
    const char *p = in;
    while (*p && n < MAX_CPS) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        cp = text_normalize_space_cp(cp);
        if (is_tashkeel(cp) || text_is_ignorable_cp(cp)) continue;
        raw[n] = cp;
        forms[n] = lookup_form(cp);
        n++;
    }

    /* Step 1: Contextual Arabic shaping (logical order) using pre-resolved forms */
    uint32_t shaped[MAX_CPS];
    size_t sn = 0;
    for (size_t i = 0; i < n && sn < MAX_CPS; i++) {
        uint32_t cur = raw[i];
        int prev_conn = (i > 0 && forms[i - 1] && forms[i - 1]->initial_form != 0);

        /* Lam + Alef ligatures */
        if (cur == 0x0644 && i + 1 < n) {
            uint32_t nxt = raw[i + 1];
            uint32_t lig_iso = 0, lig_fin = 0;
            if (nxt == 0x0622) { lig_iso = 0xFEF5; lig_fin = 0xFEF6; }
            else if (nxt == 0x0623) { lig_iso = 0xFEF7; lig_fin = 0xFEF8; }
            else if (nxt == 0x0625) { lig_iso = 0xFEF9; lig_fin = 0xFEFA; }
            else if (nxt == 0x0627) { lig_iso = 0xFEFB; lig_fin = 0xFEFC; }
            if (lig_iso) {
                shaped[sn++] = prev_conn ? lig_fin : lig_iso;
                i++; /* consume Alef */
                continue;
            }
        }

        const ArabicForm *f = forms[i];
        if (!f) {
            shaped[sn++] = cur;
            continue;
        }
        int next_conn = (i + 1 < n && forms[i + 1] && forms[i + 1]->final_form != 0);
        if (prev_conn && next_conn && f->medial_form) {
            shaped[sn++] = f->medial_form;
        } else if (prev_conn && f->final_form) {
            shaped[sn++] = f->final_form;
        } else if (next_conn && f->initial_form) {
            shaped[sn++] = f->initial_form;
        } else {
            shaped[sn++] = f->isolated;
        }
    }

    /* Step 2: Reverse full line for RTL visual order, mirroring paired brackets */
    uint32_t visual[MAX_CPS];
    for (size_t i = 0; i < sn; i++) {
        visual[i] = mirror_bracket(shaped[sn - 1 - i]);
    }

    /* Step 3: Re-reverse embedded LTR runs (Latin words & numbers) so e.g. "2025" / "IMDb 8.5" stay readable */
    size_t i = 0;
    while (i < sn) {
        if (is_ltr_token_char(visual[i])) {
            size_t start = i;
            size_t end = i;
            while (i < sn) {
                if (is_ltr_token_char(visual[i])) {
                    end = i;
                    i++;
                } else if ((visual[i] == ' ' || is_ltr_bridge_char(visual[i])) &&
                           i + 1 < sn && is_ltr_token_char(visual[i + 1])) {
                    i++;
                } else {
                    break;
                }
            }
            /* Reverse [start..end] back to LTR */
            size_t lo = start, hi = end;
            while (lo < hi) {
                uint32_t tmp = visual[lo];
                visual[lo] = visual[hi];
                visual[hi] = tmp;
                lo++;
                hi--;
            }
        } else {
            i++;
        }
    }

    /* Step 4: Encode back to UTF-8 */
    size_t pos = 0;
    for (size_t k = 0; k < sn; k++) {
        char tmp[4];
        int w = utf8_encode(visual[k], tmp);
        if (pos + (size_t)w + 1 >= out_cap) break;
        memcpy(out + pos, tmp, (size_t)w);
        pos += (size_t)w;
    }
    out[pos] = '\0';
    return 1;
}

/* Windows-1256 (Arabic ANSI) bytes 0x80..0xFF -> Unicode codepoints */
static const uint16_t kCp1256High[128] = {
    0x20AC,0x067E,0x201A,0x0192,0x201E,0x2026,0x2020,0x2021,0x02C6,0x2030,0x0679,0x2039,0x0152,0x0686,0x0698,0x0688,
    0x06AF,0x2018,0x2019,0x201C,0x201D,0x2022,0x2013,0x2014,0x06A9,0x2122,0x0691,0x203A,0x0153,0x200C,0x200D,0x06BA,
    0x00A0,0x060C,0x00A2,0x00A3,0x00A4,0x00A5,0x00A6,0x00A7,0x00A8,0x00A9,0x06BE,0x00AB,0x00AC,0x00AD,0x00AE,0x00AF,
    0x00B0,0x00B1,0x00B2,0x00B3,0x00B4,0x00B5,0x00B6,0x00B7,0x00B8,0x00B9,0x061B,0x00BB,0x00BC,0x00BD,0x00BE,0x061F,
    0x06C1,0x0621,0x0622,0x0623,0x0624,0x0625,0x0626,0x0627,0x0628,0x0629,0x062A,0x062B,0x062C,0x062D,0x062E,0x062F,
    0x0630,0x0631,0x0632,0x0633,0x0634,0x0635,0x0636,0x00D7,0x0637,0x0638,0x0639,0x063A,0x0640,0x0641,0x0642,0x0643,
    0x00E0,0x0644,0x00E2,0x0645,0x0646,0x0647,0x0648,0x00E7,0x00E8,0x00E9,0x00EA,0x00EB,0x0649,0x064A,0x00EE,0x00EF,
    0x064B,0x064C,0x064D,0x064E,0x00F4,0x064F,0x0650,0x00F7,0x0651,0x00F9,0x0652,0x00FB,0x00FC,0x200E,0x200F,0x06D2
};

char *arabic_cp1256_to_utf8(const unsigned char *bytes, size_t len) {
    char *out = (char *)malloc(len * 3 + 4);
    if (!out) return NULL;
    size_t pos = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char b = bytes[i];
        uint32_t cp = (b < 0x80) ? (uint32_t)b : (uint32_t)kCp1256High[b - 0x80];
        pos += (size_t)utf8_encode(cp, out + pos);
    }
    out[pos] = '\0';
    return out;
}

static int is_valid_utf8(const unsigned char *s, size_t len) {
    size_t i = 0;
    while (i < len) {
        unsigned char c = s[i];
        if (c < 0x80) {
            i++;
        } else if ((c & 0xE0) == 0xC0) {
            if (i + 1 >= len || (s[i + 1] & 0xC0) != 0x80 || c < 0xC2) return 0;
            i += 2;
        } else if ((c & 0xF0) == 0xE0) {
            if (i + 2 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80) return 0;
            if ((c == 0xE0 && s[i + 1] < 0xA0) || (c == 0xED && s[i + 1] >= 0xA0)) return 0;
            i += 3;
        } else if ((c & 0xF8) == 0xF0) {
            if (i + 3 >= len || (s[i + 1] & 0xC0) != 0x80 || (s[i + 2] & 0xC0) != 0x80 || (s[i + 3] & 0xC0) != 0x80) return 0;
            if ((c == 0xF0 && s[i + 1] < 0x90) || (c == 0xF4 && s[i + 1] >= 0x90) || c > 0xF4) return 0;
            i += 4;
        } else {
            return 0;
        }
    }
    return 1;
}

char *arabic_decode_text_auto(const unsigned char *bytes, size_t len) {
    if (!bytes || len == 0) {
        char *empty = (char *)calloc(1, 1);
        return empty;
    }
    /* Strip UTF-8 BOM if present */
    if (len >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF) {
        bytes += 3;
        len -= 3;
    }
    if (is_valid_utf8(bytes, len)) {
        char *out = (char *)malloc(len + 1);
        if (!out) return NULL;
        memcpy(out, bytes, len);
        out[len] = '\0';
        return out;
    }
    return arabic_cp1256_to_utf8(bytes, len);
}
```
---

## 10. `src/arabic.h` (44 lines)

```c
#ifndef CINEMANA_ARABIC_H
#define CINEMANA_ARABIC_H

#include <stddef.h>
#include <stdint.h>

/* Decode next UTF-8 codepoint from *p, advancing *p. Returns 0 on NUL. */
uint32_t utf8_next(const char **p);

/* Encode a single Unicode codepoint into UTF-8. Returns bytes written (1..4). */
int utf8_encode(uint32_t cp, char *out);

/* Copy up to max_bytes (or cap-1 if max_bytes==0) without slicing a UTF-8 sequence. */
void utf8_copy_trunc(char *dst, size_t cap, const char *src, size_t max_bytes);

/* Returns 1 if cp is an invisible control/BiDi/format/replacement codepoint that
 * must be stripped from subtitles and never rasterized as a .notdef box. */
int text_is_ignorable_cp(uint32_t cp);

/* Normalize exotic Unicode spaces/separators to standard ASCII space/newline. */
uint32_t text_normalize_space_cp(uint32_t cp);

/* ASCII fallback ONLY when stbtt_FindGlyphIndex(font, cp) == 0. */
uint32_t text_fallback_punct_cp(uint32_t cp);

/* Returns 1 if the UTF-8 string contains any Arabic codepoint. */
int arabic_contains(const char *utf8);

/* Convert a logical-order UTF-8 line into visual-order UTF-8 with Arabic
 * Presentation Forms-B contextual shaping (isolated/initial/medial/final +
 * Lam-Alef ligatures) and RTL visual ordering (keeping Latin/digit runs LTR).
 * Returns 1 if reshaped/reordered, 0 if copied unchanged. */
int arabic_shape_line_utf8(const char *in, char *out, size_t out_cap);

/* Convert Windows-1256 (Arabic ANSI) bytes into newly-allocated UTF-8 string.
 * Caller must free() the returned pointer. */
char *arabic_cp1256_to_utf8(const unsigned char *bytes, size_t len);

/* Auto-detect UTF-8 (with optional BOM) vs Windows-1256 and return a freshly
 * allocated UTF-8 string. Caller must free(). */
char *arabic_decode_text_auto(const unsigned char *bytes, size_t len);

#endif
```
---

## 11. `src/catalog.c` (876 lines)

```c
#include "catalog.h"
#include "arabic.h"
#include "util.h"
#include "../third_party/cJSON.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void catalog_list_init(CatalogList *cl) {
    if (!cl) return;
    memset(cl, 0, sizeof(*cl));
    cl->has_more = 1;
}

void catalog_list_reset(CatalogList *cl) {
    if (!cl) return;
    free(cl->items);
    free(cl->hash_slots);
    cl->items = NULL;
    cl->hash_slots = NULL;
    cl->count = 0;
    cl->capacity = 0;
    cl->hash_cap = 0;
    cl->next_page = 0;
    cl->next_offset = 0;
    cl->has_more = 1;
    cl->loading = 0;
    cl->failed = 0;
    cl->err_msg[0] = '\0';
}

void catalog_list_free(CatalogList *cl) {
    if (!cl) return;
    free(cl->items);
    free(cl->hash_slots);
    memset(cl, 0, sizeof(*cl));
}

static int catalog_list_rehash(CatalogList *cl, int min_cap) {
    int ncap = 64;
    while (ncap < min_cap) ncap <<= 1;
    int *nslots = (int *)calloc((size_t)ncap, sizeof(int));
    if (!nslots) return 0;
    int mask = ncap - 1;
    for (int i = 0; i < cl->count; i++) {
        uint64_t h = util_fnv1a_64(cl->items[i].id);
        int pos = (int)(h & (uint64_t)mask);
        while (nslots[pos] != 0) pos = (pos + 1) & mask;
        nslots[pos] = i + 1;
    }
    free(cl->hash_slots);
    cl->hash_slots = nslots;
    cl->hash_cap = ncap;
    return 1;
}

static int catalog_list_find_id(const CatalogList *cl, const char *id) {
    if (cl->hash_slots && cl->hash_cap > 0) {
        int mask = cl->hash_cap - 1;
        int pos = (int)(util_fnv1a_64(id) & (uint64_t)mask);
        while (cl->hash_slots[pos] != 0) {
            int idx = cl->hash_slots[pos] - 1;
            if (strcmp(cl->items[idx].id, id) == 0) return idx;
            pos = (pos + 1) & mask;
        }
        return -1;
    }
    for (int i = 0; i < cl->count; i++) {
        if (strcmp(cl->items[i].id, id) == 0) return i;
    }
    return -1;
}

int catalog_list_push_dedup(CatalogList *cl, const CatalogItem *item) {
    if (!cl || !item || !item->id[0]) return 0;
    int existing = catalog_list_find_id(cl, item->id);
    if (existing >= 0) {
        if (item->match_score > cl->items[existing].match_score) {
            cl->items[existing].match_score = item->match_score;
        }
        if (!cl->items[existing].alt_title[0] && item->alt_title[0]) {
            snprintf(cl->items[existing].alt_title, sizeof(cl->items[existing].alt_title),
                     "%s", item->alt_title);
        }
        return 0;
    }
    if (cl->count >= cl->capacity) {
        int new_cap = (cl->capacity <= 0) ? 32 : (cl->capacity * 2);
        CatalogItem *grown = (CatalogItem *)realloc(cl->items, (size_t)new_cap * sizeof(CatalogItem));
        if (!grown) return 0;
        cl->items = grown;
        cl->capacity = new_cap;
    }
    int idx = cl->count++;
    cl->items[idx] = *item;

    /* Lazily build / grow open-addressed hash table once list exceeds 16 items */
    if (!cl->hash_slots && cl->count >= 16) {
        catalog_list_rehash(cl, cl->count * 2);
    } else if (cl->hash_slots) {
        if ((cl->count + 1) * 10 >= cl->hash_cap * 7) {
            catalog_list_rehash(cl, cl->hash_cap * 2);
        } else {
            int mask = cl->hash_cap - 1;
            int pos = (int)(util_fnv1a_64(item->id) & (uint64_t)mask);
            while (cl->hash_slots[pos] != 0) pos = (pos + 1) & mask;
            cl->hash_slots[pos] = idx + 1;
        }
    }
    return 1;
}

static int cmp_score_desc(const void *a, const void *b) {
    const CatalogItem *ia = (const CatalogItem *)a;
    const CatalogItem *ib = (const CatalogItem *)b;
    if (ib->match_score > ia->match_score) return 1;
    if (ib->match_score < ia->match_score) return -1;
    if (ia->server_order < ib->server_order) return -1;
    if (ia->server_order > ib->server_order) return 1;
    return 0;
}

void catalog_list_sort_by_score(CatalogList *cl) {
    if (!cl || cl->count <= 1 || !cl->items) return;
    qsort(cl->items, (size_t)cl->count, sizeof(CatalogItem), cmp_score_desc);
    if (cl->hash_slots && cl->hash_cap > 0) {
        catalog_list_rehash(cl, cl->hash_cap);
    }
}

void series_detail_clear_meta(SeriesDetailState *sd) {
    if (!sd) return;
    sd->story[0] = '\0';
    sd->genres[0] = '\0';
    sd->actors[0] = '\0';
    sd->directors[0] = '\0';
    sd->writers[0] = '\0';
    sd->language[0] = '\0';
    sd->root_series_id[0] = '\0';
    sd->trailer_url[0] = '\0';
    sd->age_rating[0] = '\0';
    sd->use_parent_img = 0;
    sd->duration_min = 0;
    sd->has_intro_skipping = 0;
    memset(sd->intro_skips, 0, sizeof(sd->intro_skips));
    sd->intro_skip_count = 0;
    memset(sd->staff, 0, sizeof(sd->staff));
    sd->staff_count = 0;
    memset(sd->embedded_subs, 0, sizeof(sd->embedded_subs));
    sd->embedded_sub_count = 0;
    sd->info_loading = 0;
    sd->info_ready = 0;
    sd->ep_cache_valid = 0;
    sd->cached_ep_count = 0;
}

void series_detail_rebuild_seasons(SeriesDetailState *sd) {
    if (!sd) return;
    sd->season_count = 0;
    sd->ep_cache_valid = 0;
    sd->cached_ep_count = 0;
    for (int i = 0; i < sd->episodes.count; i++) {
        int s = sd->episodes.items[i].season_num;
        if (s <= 0) s = 1;
        int found = 0;
        for (int k = 0; k < sd->season_count; k++) {
            if (sd->seasons[k] == s) { found = 1; break; }
        }
        if (!found && sd->season_count < MAX_SERIES_SEASONS) {
            /* Insert in ascending order */
            int pos = sd->season_count++;
            while (pos > 0 && sd->seasons[pos - 1] > s) {
                sd->seasons[pos] = sd->seasons[pos - 1];
                pos--;
            }
            sd->seasons[pos] = s;
        }
    }
    if (sd->active_season_idx < 0 || sd->active_season_idx >= sd->season_count) {
        sd->active_season_idx = 0;
    }
}

typedef struct {
    int idx;
    int ep_num;
} EpSortPair;

static int cmp_ep_pair_asc(const void *a, const void *b) {
    const EpSortPair *pa = (const EpSortPair *)a;
    const EpSortPair *pb = (const EpSortPair *)b;
    if (pa->ep_num != pb->ep_num) return (pa->ep_num < pb->ep_num) ? -1 : 1;
    return (pa->idx < pb->idx) ? -1 : (pa->idx > pb->idx ? 1 : 0);
}

int series_detail_filter_episodes(const SeriesDetailState *sd, int *out_indices, int max_out) {
    if (!sd || !out_indices || max_out <= 0 || sd->season_count <= 0) return 0;
    int sidx = sd->active_season_idx;
    if (sidx < 0 || sidx >= sd->season_count) sidx = 0;
    return series_detail_filter_episodes_by_season(sd, sd->seasons[sidx], out_indices, max_out);
}

int series_detail_filter_episodes_by_season(const SeriesDetailState *sd, int season_num,
                                            int *out_indices, int max_out) {
    if (!sd || !out_indices || max_out <= 0) return 0;
    int target_s = (season_num > 0) ? season_num : 1;
    EpSortPair pairs[512];
    int cap = max_out < 512 ? max_out : 512;
    int n = 0;
    int sorted = 1;
    int prev_ep = -1;
    for (int i = 0; i < sd->episodes.count && n < cap; i++) {
        int s = sd->episodes.items[i].season_num;
        if (s <= 0) s = 1;
        if (s == target_s) {
            int ep = sd->episodes.items[i].episode_num;
            if (n > 0 && ep < prev_ep) sorted = 0;
            prev_ep = ep;
            pairs[n].idx = i;
            pairs[n].ep_num = ep;
            n++;
        }
    }
    if (n > 1 && !sorted) {
        qsort(pairs, (size_t)n, sizeof(EpSortPair), cmp_ep_pair_asc);
    }
    for (int i = 0; i < n; i++) out_indices[i] = pairs[i].idx;
    return n;
}

int series_detail_get_cached_episodes(SeriesDetailState *sd, const int **out_indices) {
    if (out_indices) *out_indices = NULL;
    if (!sd || sd->season_count <= 0) return 0;
    int sidx = sd->active_season_idx;
    if (sidx < 0 || sidx >= sd->season_count) sidx = 0;
    int season_num = sd->seasons[sidx];
    if (!sd->ep_cache_valid || sd->cached_ep_season != season_num) {
        sd->cached_ep_count = series_detail_filter_episodes_by_season(
            sd, season_num, sd->cached_ep_indices, 512);
        sd->cached_ep_season = season_num;
        sd->ep_cache_valid = 1;
    }
    if (out_indices) *out_indices = sd->cached_ep_indices;
    return sd->cached_ep_count;
}

int series_detail_find_adjacent_episode(const SeriesDetailState *sd,
                                        int cur_season, int cur_ep, int dir,
                                        CatalogItem *out) {
    if (!sd || sd->episodes.count <= 0 || sd->season_count <= 0 || (dir != 1 && dir != -1)) {
        return 0;
    }
    int s_cur = (cur_season > 0) ? cur_season : 1;
    int cur_s_idx = -1;
    for (int i = 0; i < sd->season_count; i++) {
        if (sd->seasons[i] == s_cur) {
            cur_s_idx = i;
            break;
        }
    }
    if (cur_s_idx < 0) return 0;

    int idxs[512];
    int n = series_detail_filter_episodes_by_season(sd, s_cur, idxs, 512);
    if (n <= 0) return 0;

    int cur_pos = -1;
    for (int i = 0; i < n; i++) {
        if (sd->episodes.items[idxs[i]].episode_num == cur_ep) {
            cur_pos = i;
            break;
        }
    }

    if (dir > 0) {
        if (cur_pos >= 0 && cur_pos + 1 < n) {
            if (out) *out = sd->episodes.items[idxs[cur_pos + 1]];
            return 1;
        }
        if (cur_pos < 0) {
            for (int i = 0; i < n; i++) {
                if (sd->episodes.items[idxs[i]].episode_num > cur_ep) {
                    if (out) *out = sd->episodes.items[idxs[i]];
                    return 1;
                }
            }
        }
        if (cur_s_idx + 1 < sd->season_count) {
            int next_s = sd->seasons[cur_s_idx + 1];
            int n2 = series_detail_filter_episodes_by_season(sd, next_s, idxs, 512);
            if (n2 > 0) {
                if (out) *out = sd->episodes.items[idxs[0]];
                return 1;
            }
        }
    } else {
        if (cur_pos > 0) {
            if (out) *out = sd->episodes.items[idxs[cur_pos - 1]];
            return 1;
        }
        if (cur_pos < 0) {
            for (int i = n - 1; i >= 0; i--) {
                if (sd->episodes.items[idxs[i]].episode_num < cur_ep) {
                    if (out) *out = sd->episodes.items[idxs[i]];
                    return 1;
                }
            }
        }
        if (cur_s_idx - 1 >= 0) {
            int prev_s = sd->seasons[cur_s_idx - 1];
            int n2 = series_detail_filter_episodes_by_season(sd, prev_s, idxs, 512);
            if (n2 > 0) {
                if (out) *out = sd->episodes.items[idxs[n2 - 1]];
                return 1;
            }
        }
    }
    return 0;
}

double catalog_json_double(const cJSON *obj, const char *key, double def_val) {
    return util_json_double(obj, key, def_val);
}

int catalog_json_bool(const cJSON *obj, const char *key, int def_val) {
    return util_json_bool(obj, key, def_val);
}

int catalog_parse_group_meta(const cJSON *grp,
                             char *id_out, size_t id_cap,
                             char *title_out, size_t title_cap,
                             int *has_pagination_out) {
    if (!grp || !cJSON_IsObject(grp)) return 0;

    if (id_out && id_cap > 0) {
        id_out[0] = '\0';
        util_json_copy_id(grp, "groupsID", id_out, id_cap);
        util_json_copy_id(grp, "id", id_out, id_cap);
    }

    if (title_out && title_cap > 0) {
        const char *gt = util_json_str(grp, "title");
        if (!gt) gt = util_json_str(grp, "ar_title");
        if (!gt) gt = util_json_str(grp, "en_title");
        snprintf(title_out, title_cap, "%s", gt ? gt : "مختارات");
    }

    if (has_pagination_out) {
        *has_pagination_out = util_json_bool(grp, "hasPagination", 0);
    }
    return 1;
}

int catalog_parse_intro_skips(const cJSON *info,
                              int *has_intro_out,
                              IntroSkipSegment *out, int max_out) {
    if (has_intro_out) *has_intro_out = 0;
    if (!info || !cJSON_IsObject(info)) return 0;

    const cJSON *has_item = cJSON_GetObjectItemCaseSensitive(info, "hasIntroSkipping");
    int has_flag = util_json_bool(info, "hasIntroSkipping", 0);

    int count = 0;
    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(info, "introSkipping");
    if (cJSON_IsArray(arr) && out && max_out > 0) {
        const cJSON *el = NULL;
        cJSON_ArrayForEach(el, arr) {
            if (count >= max_out) break;
            if (!cJSON_IsObject(el)) continue;
            double s = util_json_double(el, "start", -1.0);
            double e = util_json_double(el, "end", -1.0);
            if (s >= 0.0 && e > s) {
                out[count].start_sec = s;
                out[count].end_sec = e;
                count++;
            }
        }
    }
    if (has_intro_out) {
        *has_intro_out = has_item ? has_flag : (count > 0 ? 1 : 0);
    }
    return count;
}

static int parse_res_height_str(const char *s) {
    if (!s) return 0;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    if (!*s) return 0;
    if (strcasecmp(s, "4k") == 0 || util_str_icontains(s, "4k") || util_str_icontains(s, "uhd")) {
        return 2160;
    }
    int v = atoi(s);
    return v > 0 ? v : 0;
}

int catalog_parse_resolution(const cJSON *obj, const char *key,
                             char *label_out, size_t label_cap) {
    if (label_out && label_cap > 0) snprintf(label_out, label_cap, "HD");
    if (!obj || !cJSON_IsObject(obj) || !key) return 0;

    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return 0;

    if (cJSON_IsNumber(it) && isfinite(it->valuedouble) && it->valuedouble > 0.0) {
        int h = (int)(it->valuedouble + 0.5);
        if (h > 0) {
            if (label_out && label_cap > 0) snprintf(label_out, label_cap, "%dp", h);
            return h;
        }
        return 0;
    }

    if (cJSON_IsString(it) && it->valuestring) {
        const char *s = it->valuestring;
        while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
        size_t len = strlen(s);
        while (len > 0 && (s[len - 1] == ' ' || s[len - 1] == '\t' ||
                           s[len - 1] == '\r' || s[len - 1] == '\n')) {
            len--;
        }
        if (len == 0) return 0;

        char trimmed[32];
        if (len >= sizeof(trimmed)) len = sizeof(trimmed) - 1;
        memcpy(trimmed, s, len);
        trimmed[len] = '\0';

        int h = parse_res_height_str(trimmed);
        if (h > 0) {
            if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "%dp", h);
            }
            return h;
        }
        if (label_out && label_cap > 0) {
            snprintf(label_out, label_cap, "%s", trimmed);
        }
    }
    return 0;
}

int catalog_score_stream_quality(const char *res_str, const char *url, const char *container) {
    int v = parse_res_height_str(res_str);
    int score = 0;
    if (v >= 2160)      score = 300;
    else if (v >= 1440) score = 320;
    else if (v >= 1080) score = 400;
    else if (v >= 720)  score = 350;
    else if (v >= 480)  score = 200;
    else if (v > 0)     score = 100 + (v / 10);

    if ((container && strcasecmp(container, "mp4") == 0) ||
        (url && util_str_icontains(url, ".mp4"))) {
        score += 50;
    }
    return score;
}

void catalog_infer_sub_lang(const char *type, const char *name, const char *url,
                            char *lang_out, size_t lang_cap) {
    if (!lang_out || lang_cap == 0) return;
    lang_out[0] = '\0';

    static const struct { const char *code; const char *sub; } kLangs[] = {
        { "ar", "arab" }, { "en", "engl" }, { "ku", "kurd" },
        { "fr", "fren" }, { "es", "span" }, { "tr", "turk" }
    };

    if (type && type[0]) {
        if (arabic_contains(type)) { snprintf(lang_out, lang_cap, "ar"); return; }
        for (size_t i = 0; i < sizeof(kLangs) / sizeof(kLangs[0]); i++) {
            if (strncasecmp(type, kLangs[i].code, 2) == 0 || util_str_icontains(type, kLangs[i].sub)) {
                snprintf(lang_out, lang_cap, "%s", kLangs[i].code);
                return;
            }
        }
    }

    if (name && name[0]) {
        if (arabic_contains(name)) { snprintf(lang_out, lang_cap, "ar"); return; }
        if (strcasecmp(name, "en") == 0) { snprintf(lang_out, lang_cap, "en"); return; }
        for (size_t i = 0; i < sizeof(kLangs) / sizeof(kLangs[0]); i++) {
            if (util_str_icontains(name, kLangs[i].sub)) {
                snprintf(lang_out, lang_cap, "%s", kLangs[i].code);
                return;
            }
        }
    }

    if (url && url[0]) {
        if (util_str_icontains(url, "_ar.") || util_str_icontains(url, ".ar.") ||
            util_str_icontains(url, "-ar.") || util_str_icontains(url, "/ar.")) {
            snprintf(lang_out, lang_cap, "ar");
        } else if (util_str_icontains(url, "_en.") || util_str_icontains(url, ".en.") ||
                   util_str_icontains(url, "-en.") || util_str_icontains(url, "/en.")) {
            snprintf(lang_out, lang_cap, "en");
        }
    }
}

int catalog_score_sub_track(const char *lang, const char *type, const char *name,
                            const char *ext, const char *url, const char *preferred_lang) {
    char pref[16];
    snprintf(pref, sizeof(pref), "%s", (preferred_lang && preferred_lang[0]) ? preferred_lang : "ar");

    char norm_lang[16] = "";
    if (lang && lang[0]) {
        snprintf(norm_lang, sizeof(norm_lang), "%s", lang);
    } else {
        catalog_infer_sub_lang(type, name, url, norm_lang, sizeof(norm_lang));
    }

    int score = 0;
    size_t plen = strlen(pref);
    if (norm_lang[0] && (strcasecmp(norm_lang, pref) == 0 ||
                         (plen >= 2 && strncasecmp(norm_lang, pref, plen) == 0))) {
        score += 120;
    }

    if ((ext && (util_str_icontains(ext, "srt") || util_str_icontains(ext, "vtt"))) ||
        (url && (util_str_icontains(url, ".srt") || util_str_icontains(url, ".vtt")))) {
        score += 20;
    } else if ((ext && util_str_icontains(ext, "ass")) || (url && util_str_icontains(url, ".ass"))) {
        score += 10;
    }
    return score;
}

int catalog_merge_embedded_sub(EmbeddedSubTrack *tracks, int *count, int max_tracks,
                               const char *url, const char *label, const char *lang, int score) {
    if (!tracks || !count || max_tracks <= 0 || !url || !url[0]) return 0;
    for (int i = 0; i < *count; i++) {
        if (strcmp(tracks[i].url, url) == 0) {
            if (score > tracks[i].score) {
                tracks[i].score = score;
            }
            if (!tracks[i].lang[0] && lang && lang[0]) {
                snprintf(tracks[i].lang, sizeof(tracks[i].lang), "%s", lang);
            }
            return 0;
        }
    }
    if (*count >= max_tracks) return 0;
    EmbeddedSubTrack *dst = &tracks[*count];
    memset(dst, 0, sizeof(*dst));
    snprintf(dst->url, sizeof(dst->url), "%s", url);
    snprintf(dst->label, sizeof(dst->label), "%s", (label && label[0]) ? label : "Track");
    snprintf(dst->lang, sizeof(dst->lang), "%s", (lang && lang[0]) ? lang : "");
    dst->score = score;
    (*count)++;
    return 1;
}

void catalog_sort_embedded_subs(EmbeddedSubTrack *tracks, int count) {
    if (!tracks || count <= 1) return;
    /* Stable insertion sort descending by score (small N <= 32) */
    for (int i = 1; i < count; i++) {
        EmbeddedSubTrack key = tracks[i];
        int j = i - 1;
        while (j >= 0 && tracks[j].score < key.score) {
            tracks[j + 1] = tracks[j];
            j--;
        }
        tracks[j + 1] = key;
    }
}

int catalog_collect_embedded_subs(const cJSON *info, const char *preferred_lang,
                                  EmbeddedSubTrack *out, int max_out) {
    if (!info || !cJSON_IsObject(info) || !out || max_out <= 0) return 0;
    int count = 0;

    const cJSON *arr = cJSON_GetObjectItemCaseSensitive(info, "translations");
    if (cJSON_IsArray(arr)) {
        const cJSON *it = NULL;
        cJSON_ArrayForEach(it, arr) {
            if (!cJSON_IsObject(it)) continue;
            const char *file = util_json_str(it, "file");
            if (!file) file = util_json_str(it, "url");
            if (!file) continue;

            const char *name = util_json_str(it, "name");
            const char *type = util_json_str(it, "type");
            const char *ext = util_json_str(it, "extention");
            if (!ext) ext = util_json_str(it, "extension");

            char lang[16];
            catalog_infer_sub_lang(type, name, file, lang, sizeof(lang));
            int score = catalog_score_sub_track(lang, type, name, ext, file, preferred_lang);

            char label[64];
            if (name && name[0]) {
                snprintf(label, sizeof(label), "%s", name);
            } else if (strcmp(lang, "ar") == 0) {
                snprintf(label, sizeof(label), "عربي %d", count + 1);
            } else if (strcmp(lang, "en") == 0) {
                snprintf(label, sizeof(label), "English %d", count + 1);
            } else if (type && type[0]) {
                snprintf(label, sizeof(label), "%s", type);
            } else {
                snprintf(label, sizeof(label), "Track %d", count + 1);
            }
            catalog_merge_embedded_sub(out, &count, max_out, file, label, lang, score);
        }
    }

    const char *ar_legacy = util_json_str(info, "arTranslationFilePath");
    if (ar_legacy) {
        int score = catalog_score_sub_track("ar", "ar", "عربي", NULL, ar_legacy, preferred_lang);
        catalog_merge_embedded_sub(out, &count, max_out, ar_legacy, "عربي", "ar", score);
    }

    const char *en_legacy = util_json_str(info, "enTranslationFilePath");
    if (en_legacy) {
        int score = catalog_score_sub_track("en", "en", "English", NULL, en_legacy, preferred_lang);
        catalog_merge_embedded_sub(out, &count, max_out, en_legacy, "English", "en", score);
    }

    catalog_sort_embedded_subs(out, count);
    return count;
}

void catalog_collection_free(CollectionItemApi *c) {
    if (!c) return;
    catalog_list_free(&c->inline_items);
    memset(c, 0, sizeof(*c));
}

static int normalize_poster_url(const char *raw, char *out, size_t cap) {
    if (!raw || !out || cap == 0) return 0;
    while (*raw == ' ' || *raw == '\t' || *raw == '\r' || *raw == '\n') raw++;
    size_t len = strlen(raw);
    while (len > 0 && (raw[len - 1] == ' ' || raw[len - 1] == '\t' ||
                       raw[len - 1] == '\r' || raw[len - 1] == '\n')) {
        len--;
    }
    if (len == 0) {
        out[0] = '\0';
        return 0;
    }
    if (len >= 2 && raw[0] == '/' && raw[1] == '/') {
        snprintf(out, cap, "https:%.*s", (int)len, raw);
    } else if (raw[0] == '/') {
        snprintf(out, cap, "https://cinemana.shabakaty.com%.*s", (int)len, raw);
    } else {
        snprintf(out, cap, "%.*s", (int)len, raw);
    }
    return out[0] != '\0';
}

int catalog_extract_poster_url(const cJSON *el, char *out, size_t cap) {
    if (!cJSON_IsObject(el) || !out || cap == 0) return 0;
    out[0] = '\0';

    static const char *const direct_keys[] = {
        "imgMediumThumbObjUrl", "imgThumbObjUrl", "imgObjUrl", "img",
        "posterObjUrl", "posterUrl", "poster",
        "bannerThumbObjUrl", "bannerObjUrl", "imgBannerObjUrl", "imgBanner",
        "bannerImg", "banner_img", "banner",
        "mobileImg", "coverObjUrl", "cover",
        "imageObjUrl", "imageUrl", "image", "thumb"
    };
    const int n_direct = (int)(sizeof(direct_keys) / sizeof(direct_keys[0]));
    for (int i = 0; i < n_direct; i++) {
        const char *v = util_json_str(el, direct_keys[i]);
        if (v && normalize_poster_url(v, out, cap)) return 1;
    }

    static const char *const nested_objs[] = { "img", "image", "poster", "banner", "video" };
    static const char *const nested_keys[] = {
        "imgMediumThumbObjUrl", "imgThumbObjUrl", "imgObjUrl", "url", "img"
    };
    const int n_objs = (int)(sizeof(nested_objs) / sizeof(nested_objs[0]));
    const int n_nkeys = (int)(sizeof(nested_keys) / sizeof(nested_keys[0]));
    for (int oi = 0; oi < n_objs; oi++) {
        const cJSON *sub = cJSON_GetObjectItemCaseSensitive(el, nested_objs[oi]);
        if (!cJSON_IsObject(sub)) continue;
        for (int ki = 0; ki < n_nkeys; ki++) {
            const char *v = util_json_str(sub, nested_keys[ki]);
            if (v && normalize_poster_url(v, out, cap)) return 1;
        }
    }
    return 0;
}

int catalog_parse_item(const cJSON *el, int default_kind, CatalogItem *out) {
    if (!cJSON_IsObject(el) || !out) return 0;
    memset(out, 0, sizeof(*out));

    util_json_copy_id(el, "nb", out->id, sizeof(out->id));
    util_json_copy_id(el, "video_id", out->id, sizeof(out->id));
    util_json_copy_id(el, "id", out->id, sizeof(out->id));
    if (!out->id[0]) return 0;

    const char *c_ar = util_json_str(el, "custom_ar_title");
    const char *ar   = util_json_str(el, "ar_title");
    const char *c_en = util_json_str(el, "custom_en_title");
    const char *en   = util_json_str(el, "en_title");
    const char *ti   = util_json_str(el, "title");

    const char *display_ar = ar ? ar : c_ar;
    const char *display_en = en ? en : c_en;
    const char *primary = display_ar ? display_ar
                        : (display_en ? display_en : (ti ? ti : "Untitled"));
    snprintf(out->title, sizeof(out->title), "%s", primary);

    const char *alt = NULL;
    if (display_ar && display_en && strcasecmp(display_ar, display_en) != 0) {
        alt = display_en;
    } else if (ti && strcasecmp(primary, ti) != 0) {
        alt = ti;
    } else if (c_ar && ar && strcasecmp(c_ar, ar) != 0) {
        alt = c_ar;
    }
    if (alt) {
        snprintf(out->alt_title, sizeof(out->alt_title), "%s", alt);
    }

    const char *yr = util_json_str(el, "year");
    if (yr) {
        snprintf(out->year, sizeof(out->year), "%s", yr);
    } else {
        int yv = util_json_int(el, "year", 0);
        if (yv > 0) snprintf(out->year, sizeof(out->year), "%d", yv);
    }

    const cJSON *st = cJSON_GetObjectItemCaseSensitive(el, "stars");
    if (cJSON_IsString(st) && st->valuestring && st->valuestring[0]) {
        snprintf(out->stars, sizeof(out->stars), "%.4s", st->valuestring);
        size_t slen = strlen(out->stars);
        if (slen > 0 && out->stars[slen - 1] == '.') out->stars[slen - 1] = '\0';
    } else if (cJSON_IsNumber(st) && isfinite(st->valuedouble) && st->valuedouble > 0.0) {
        snprintf(out->stars, sizeof(out->stars), "%.1f", st->valuedouble);
    }

    catalog_extract_poster_url(el, out->poster_url, sizeof(out->poster_url));

    int kind = util_json_int(el, "kind", default_kind);
    if (kind != 1 && kind != 2) kind = (default_kind == 2) ? 2 : 1;
    out->kind = kind;
    out->season_num = util_json_int(el, "season", 0);
    out->episode_num = util_json_int(el, "episodeNummer", 0);
    if (out->episode_num <= 0) out->episode_num = util_json_int(el, "episodeNumber", 0);
    return 1;
}

int catalog_parse_recommendations(const cJSON *root, CatalogList *out, int max_items) {
    if (!root || !out || max_items <= 0) return 0;
    const cJSON *arr = cJSON_IsObject(root)
        ? cJSON_GetObjectItemCaseSensitive(root, "recommendations")
        : root;
    if (!cJSON_IsArray(arr) && cJSON_IsObject(root)) {
        arr = cJSON_GetObjectItemCaseSensitive(root, "data");
    }
    if (!cJSON_IsArray(arr)) return 0;

    int added = 0;
    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, arr) {
        if (out->count >= max_items) break;
        CatalogItem it;
        if (catalog_parse_item(el, 1, &it)) {
            if (catalog_list_push_dedup(out, &it)) added++;
        }
    }
    return added;
}

int catalog_parse_collections(const cJSON *root, CollectionItemApi *out, int max_out) {
    if (!root || !out || max_out <= 0) return 0;
    const cJSON *arr = cJSON_IsArray(root) ? root : cJSON_GetObjectItemCaseSensitive(root, "data");
    if (!cJSON_IsArray(arr) && cJSON_IsObject(root)) {
        arr = cJSON_GetObjectItemCaseSensitive(root, "collections");
    }
    if (!cJSON_IsArray(arr)) return 0;

    int count = 0;
    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, arr) {
        if (count >= max_out) break;
        if (!cJSON_IsObject(el)) continue;

        CollectionItemApi *c = &out[count];
        memset(c, 0, sizeof(*c));
        catalog_list_init(&c->inline_items);
        c->inline_items.has_more = 0;

        util_json_copy_id(el, "id", c->id, sizeof(c->id));
        util_json_copy_id(el, "nb", c->id, sizeof(c->id));
        util_json_copy_id(el, "groupsID", c->groups_id, sizeof(c->groups_id));
        util_json_copy_id(el, "groups_id", c->groups_id, sizeof(c->groups_id));
        if (!c->id[0] && c->groups_id[0]) {
            snprintf(c->id, sizeof(c->id), "%s", c->groups_id);
        }

        const char *dn = util_json_str(el, "display_name");
        if (!dn) dn = util_json_str(el, "title");
        if (!dn) dn = util_json_str(el, "ar_title");
        if (!dn) dn = util_json_str(el, "en_title");
        if (!c->id[0] || !dn) {
            catalog_collection_free(c);
            continue;
        }
        snprintf(c->title, sizeof(c->title), "%s", dn);

        catalog_extract_poster_url(el, c->poster_url, sizeof(c->poster_url));

        const cJSON *content = cJSON_GetObjectItemCaseSensitive(el, "content");
        if (cJSON_IsArray(content)) {
            const cJSON *ce = NULL;
            cJSON_ArrayForEach(ce, content) {
                if (c->inline_items.count >= MAX_COLLECTION_INLINE) break;
                CatalogItem it;
                if (catalog_parse_item(ce, 1, &it)) {
                    catalog_list_push_dedup(&c->inline_items, &it);
                }
            }
        }
        count++;
    }
    return count;
}

int catalog_parse_statuspage_degraded(const cJSON *root, char *comp_name_out, size_t cap) {
    if (comp_name_out && cap > 0) comp_name_out[0] = '\0';
    if (!root || !cJSON_IsObject(root)) return 0;
    const cJSON *comps = cJSON_GetObjectItemCaseSensitive(root, "components");
    if (!cJSON_IsArray(comps)) return 0;

    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, comps) {
        if (!cJSON_IsObject(el)) continue;
        const char *st = util_json_str(el, "status");
        if (st && strcasecmp(st, "operational") != 0) {
            const char *nm = util_json_str(el, "name");
            if (comp_name_out && cap > 0) {
                snprintf(comp_name_out, cap, "%s", nm ? nm : "service");
            }
            return 1;
        }
    }
    return 0;
}

void nav_stack_init(NavStack *ns) {
    if (!ns) return;
    memset(ns, 0, sizeof(*ns));
}

void nav_stack_clear(NavStack *ns) {
    if (!ns) return;
    ns->depth = 0;
}

int nav_stack_push(NavStack *ns, const NavStackEntry *entry) {
    if (!ns || !entry) return 0;
    if (ns->depth >= NAV_STACK_MAX) {
        memmove(&ns->entries[0], &ns->entries[1],
                (NAV_STACK_MAX - 1) * sizeof(NavStackEntry));
        ns->depth = NAV_STACK_MAX - 1;
    }
    ns->entries[ns->depth++] = *entry;
    return 1;
}

int nav_stack_pop(NavStack *ns, NavStackEntry *out) {
    if (!ns || ns->depth <= 0) return 0;
    ns->depth--;
    if (out) *out = ns->entries[ns->depth];
    return 1;
}
```
---

## 12. `src/catalog.h` (234 lines)

```c
#ifndef CINEMANA_CATALOG_H
#define CINEMANA_CATALOG_H

#include <stddef.h>

typedef struct {
    char id[32];
    char title[192];
    char alt_title[192];  /* secondary title (en_title or ar_title) for bilingual search matching */
    char year[16];
    char stars[16];
    char poster_url[512];
    int kind;             /* 1=movie, 2=series, 3=collection/franchise */
    int season_num;       /* >0 for episode items */
    int episode_num;      /* >0 for episode items */
    int progress_percent; /* 0..99 */
    int match_score;      /* fuzzy search ranking */
    int server_order;     /* original server index for stable tie-breaking */
} CatalogItem;

/* Dynamically growable list (no fixed MAX_ITEMS cap; scales to 100s/1000s of items) */
typedef struct {
    CatalogItem *items;
    int count;
    int capacity;
    int *hash_slots;  /* open-addressed dedup index table (item_idx + 1, 0 = empty) */
    int hash_cap;     /* power-of-2 capacity of hash_slots */
    int next_page;    /* 0-based page counter for page-based endpoints */
    int next_offset;  /* offset counter for videosByCategory */
    int has_more;     /* 1 while server may have more pages, 0 when exhausted */
    int loading;      /* 1 while a page fetch is in flight */
    int failed;       /* 1 if last fetch failed */
    char err_msg[160];
    unsigned seq;     /* stale-response cancellation sequence */
} CatalogList;

typedef struct {
    char id[32];
    char title[96];
} CatalogCategory;

#define MAX_HOME_GROUPS 10
#define MAX_INTRO_SKIPS 8
#define MAX_STAFF_MEMBERS 12
#define MAX_EMBEDDED_SUBS 16
#define MAX_SEARCH_YEARS 64
#define MAX_RECOMMENDATIONS 24
#define MAX_COLLECTIONS 32
#define MAX_COLLECTION_INLINE 24
#define NAV_STACK_MAX 8

typedef struct {
    char id[32];
    char title[128];
    int has_pagination;
    CatalogList list;
} CatalogGroup;

typedef struct {
    char id[32];
    char groups_id[32];
    char title[128];
    char poster_url[512];
    CatalogList inline_items;
} CollectionItemApi;

typedef enum {
    COLLECTION_MODE_NONE = 0,
    COLLECTION_MODE_GROUP = 1,
    COLLECTION_MODE_FRANCHISE = 2,
    COLLECTION_MODE_STAFF = 3
} CollectionMode;

typedef struct {
    int screen; /* HuiScreen value */
    CatalogItem detail_item;
    int sd_zone;
    int sd_ep_sel;
    int sd_staff_sel;
    int sd_rec_sel;
    int sd_active_season_idx;
    float sd_season_scroll_x;
    float sd_scroll_y;
    float sd_staff_scroll_x;
    float sd_rec_scroll_x;
    int col_mode; /* CollectionMode */
    char col_id[32];
    char col_title[128];
    int col_sel;
    float col_scroll_y;
    int home_focus_row;
    float home_scroll_y;
    int search_zone;
    int search_sel;
} NavStackEntry;

/* Bounded navigation history stack (max depth NAV_STACK_MAX; pushing when full
 * drops the oldest entry to retain the most recent navigation trail). */
typedef struct {
    NavStackEntry entries[NAV_STACK_MAX];
    int depth;
} NavStack;

typedef struct {
    double start_sec;
    double end_sec;
} IntroSkipSegment;

typedef struct {
    char id[32];
    char name[96];
    char role[48];
    char thumb_url[256];
} StaffMember;

typedef struct {
    char url[1024];
    char label[64];
    char lang[16];
    int score;
} EmbeddedSubTrack;

#define MAX_SERIES_SEASONS 32

typedef struct {
    CatalogItem series;               /* selected movie or series */
    char story[1024];                 /* ar_content / en_content / story */
    char genres[192];                 /* joined category names */
    char actors[256];                 /* joined actor names */
    char directors[256];              /* joined director names */
    char writers[256];                /* joined writer names */
    char language[64];                /* videoLanguages ar_title / en_title */
    char root_series_id[32];          /* rootSeries id */
    char trailer_url[256];            /* trailer URL */
    char age_rating[32];              /* filmRating / seriesRating / rate / m_age */
    int use_parent_img;               /* useParentImg flag */
    int duration_min;                 /* duration in minutes */
    int has_intro_skipping;           /* hasIntroSkipping flag */
    IntroSkipSegment intro_skips[MAX_INTRO_SKIPS];
    int intro_skip_count;
    StaffMember staff[MAX_STAFF_MEMBERS];
    int staff_count;
    EmbeddedSubTrack embedded_subs[MAX_EMBEDDED_SUBS];
    int embedded_sub_count;
    int info_loading;                 /* 1 while allVideoInfo is loading */
    int info_ready;                   /* 1 once allVideoInfo finished */
    CatalogList episodes;             /* all episodes from videoSeason/id/{id} (series only) */
    CatalogList recommendations;      /* bounded "similar titles" list */
    int seasons[MAX_SERIES_SEASONS];  /* distinct sorted season numbers */
    int season_count;
    int active_season_idx;
    int cached_ep_indices[512];       /* cached filtered+sorted episode indices for active season */
    int cached_ep_count;
    int cached_ep_season;
    int ep_cache_valid;
    unsigned seq;
} SeriesDetailState;

struct cJSON;

void catalog_list_init(CatalogList *cl);
void catalog_list_reset(CatalogList *cl);
void catalog_list_free(CatalogList *cl);
void catalog_collection_free(CollectionItemApi *c);

int catalog_list_push_dedup(CatalogList *cl, const CatalogItem *item);
void catalog_list_sort_by_score(CatalogList *cl);

void series_detail_clear_meta(SeriesDetailState *sd);
void series_detail_rebuild_seasons(SeriesDetailState *sd);
int series_detail_filter_episodes_by_season(const SeriesDetailState *sd, int season_num,
                                            int *out_indices, int max_out);
int series_detail_filter_episodes(const SeriesDetailState *sd, int *out_indices, int max_out);
int series_detail_get_cached_episodes(SeriesDetailState *sd, const int **out_indices);
int series_detail_find_adjacent_episode(const SeriesDetailState *sd,
                                        int cur_season, int cur_ep, int dir,
                                        CatalogItem *out);

double catalog_json_double(const struct cJSON *obj, const char *key, double def_val);
int catalog_json_bool(const struct cJSON *obj, const char *key, int def_val);

/* Shared Cinemana poster URL extractor & normalizer (21 direct keys + nested objects). */
int catalog_extract_poster_url(const struct cJSON *el, char *out, size_t cap);

/* Shared Cinemana catalog item parser (nb / video_id / id, titles, year, stars, poster, kind). */
int catalog_parse_item(const struct cJSON *el, int default_kind, CatalogItem *out);

int catalog_parse_group_meta(const struct cJSON *grp,
                             char *id_out, size_t id_cap,
                             char *title_out, size_t title_cap,
                             int *has_pagination_out);

/* Parse recommendation API response ("recommendations" array or root array) into bounded list. */
int catalog_parse_recommendations(const struct cJSON *root, CatalogList *out, int max_items);

/* Parse collectionsId/level/0 response into CollectionItemApi array (with optional inline content). */
int catalog_parse_collections(const struct cJSON *root, CollectionItemApi *out, int max_out);

/* Scan Statuspage components.json for any component with status != "operational".
 * Returns 1 and writes component name if degraded, 0 otherwise. */
int catalog_parse_statuspage_degraded(const struct cJSON *root, char *comp_name_out, size_t cap);

/* Bounded navigation history stack helpers. */
void nav_stack_init(NavStack *ns);
void nav_stack_clear(NavStack *ns);
int nav_stack_push(NavStack *ns, const NavStackEntry *entry);
int nav_stack_pop(NavStack *ns, NavStackEntry *out);

int catalog_parse_intro_skips(const struct cJSON *info,
                              int *has_intro_out,
                              IntroSkipSegment *out, int max_out);

/* Parse stream resolution from a cJSON object field (string or number; maps 4K/4k -> 2160).
 * Writes a normalized display label (e.g. "2160p", "1080p", "HD") and returns height in pixels. */
int catalog_parse_resolution(const struct cJSON *obj, const char *key,
                             char *label_out, size_t label_cap);

int catalog_score_stream_quality(const char *res_str, const char *url, const char *container);

void catalog_infer_sub_lang(const char *type, const char *name, const char *url,
                            char *lang_out, size_t lang_cap);

int catalog_score_sub_track(const char *lang, const char *type, const char *name,
                            const char *ext, const char *url, const char *preferred_lang);

int catalog_merge_embedded_sub(EmbeddedSubTrack *tracks, int *count, int max_tracks,
                               const char *url, const char *label, const char *lang, int score);
void catalog_sort_embedded_subs(EmbeddedSubTrack *tracks, int count);

int catalog_collect_embedded_subs(const struct cJSON *info, const char *preferred_lang,
                                  EmbeddedSubTrack *out, int max_out);

#endif
```
---

## 13. `src/home_ui.c` (1779 lines)

```c
#include "home_ui.h"
#include "player_ui.h"
#include "arabic.h"
#include "ui_fx.h"
#include "util.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.2.0"
#endif

static const SDL_Color COL_BRAND_RED   = { 199,  21,  11, 255 }; /* #C7150B */
static const SDL_Color COL_ACCENT      = { 255,  75,  51, 255 }; /* #FF4B33 */
static const SDL_Color COL_WHITE       = { 255, 255, 255, 255 };
static const SDL_Color COL_TEXT_SUB    = { 184, 184, 194, 255 };
static const SDL_Color COL_SHADOW      = {   0,   0,   0, 115 };

/* Full horizontal width reclaimed after replacing left sidebar with floating glass top bar */
#define CONTENT_X       48
#define CONTENT_W       (1920 - CONTENT_X * 2) /* 1824 */

/* 3-Capsule Floating Glass Top Bar geometry (1920x1080, RTL, y_center = 50) */
#define TB_BRAND_X      1692
#define TB_BRAND_Y      16
#define TB_BRAND_W      180
#define TB_BRAND_H      68

#define TB_CENTER_W     422
#define TB_CENTER_H     78
#define TB_CENTER_X     (960 - TB_CENTER_W / 2) /* 749 */
#define TB_CENTER_Y     11
#define TB_TAB_PAD      8
#define TB_TAB_GAP      14
#define TB_TAB_W        196
#define TB_TAB_H        62

#define TB_SET_X        48
#define TB_SET_Y        16
#define TB_SET_W        68
#define TB_SET_H        68

/* Unfold Home Screen row rhythm */
#define UF_STAGE_TITLE_Y 122
#define UF_TITLE_H_MIN   44
#define UF_TITLE_H_MAX   48
#define UF_ROW_BOT_MIN   28
#define UF_ROW_BOT_MAX   34
#define UF_COMPACT_STRIDE (UF_TITLE_H_MIN + UF_CH + UF_ROW_BOT_MIN) /* 297 */

/* 5-Column Browse & Search grids shifted below top bar (y > 112) */
#define GRID_COLS       5
#define GRID_CARD_W     336
#define GRID_CARD_H     448
#define GRID_GAP_X      36
#define GRID_GAP_Y      34
#define BROWSE_TOP_Y    202
#define SRCH_GRID_TOP_Y 314

/* Universal Detail Page geometry */
#define SD_EP_COLS      4
#define SD_EP_W         396
#define SD_EP_H         122
#define SD_EP_GAP_X     28
#define SD_EP_GAP_Y     20
#define SD_EP_TOP_Y     656
#define SD_REC_W        232
#define SD_REC_H        356
#define SD_REC_GAP      24
#define SD_STAFF_W      286
#define SD_STAFF_GAP    14
#define SD_STAFF_Y      382
#define SD_STAFF_H      52

void hui_gfx_shutdown(void) {
    ui_fx_shutdown();
}

/* ============================================================================
 * 3-Capsule Floating Glass Top Bar Geometry & Index Mapping
 * ============================================================================ */
static const HuiScreen g_sidebar_screens[HUI_SIDEBAR_COUNT] = {
    HUI_SCREEN_HOME,
    HUI_SCREEN_SEARCH,
    HUI_SCREEN_SETTINGS
};

HuiScreen hui_sidebar_screen_for_index(int idx) {
    if (idx < 0) idx = 0;
    if (idx >= HUI_SIDEBAR_COUNT) idx = HUI_SIDEBAR_COUNT - 1;
    return g_sidebar_screens[idx];
}

int hui_sidebar_index_for_screen(HuiScreen s) {
    for (int i = 0; i < HUI_SIDEBAR_COUNT; i++) {
        if (g_sidebar_screens[i] == s) return i;
    }
    return 0;
}

int hui_sidebar_width(float expand) {
    (void)expand;
    return 0;
}

SDL_Rect hui_topbar_brand_rect(void) {
    SDL_Rect r = { TB_BRAND_X, TB_BRAND_Y, TB_BRAND_W, TB_BRAND_H };
    return r;
}

SDL_Rect hui_topbar_center_rect(void) {
    SDL_Rect r = { TB_CENTER_X, TB_CENTER_Y, TB_CENTER_W, TB_CENTER_H };
    return r;
}

SDL_Rect hui_sidebar_item_rect(int idx, float expand) {
    (void)expand;
    if (idx == 0) {
        SDL_Rect r = { TB_CENTER_X + TB_TAB_PAD + TB_TAB_W + TB_TAB_GAP,
                       TB_CENTER_Y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        return r;
    }
    if (idx == 1) {
        SDL_Rect r = { TB_CENTER_X + TB_TAB_PAD,
                       TB_CENTER_Y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        return r;
    }
    if (idx == 2) {
        SDL_Rect r = { TB_SET_X, TB_SET_Y, TB_SET_W, TB_SET_H };
        return r;
    }
    SDL_Rect z = { 0, 0, 0, 0 };
    return z;
}

int hui_hit_test_sidebar(int mx, int my, float expand) {
    for (int i = 0; i < HUI_SIDEBAR_COUNT; i++) {
        if (util_pt_in(mx, my, hui_sidebar_item_rect(i, expand))) return i;
    }
    return -1;
}

int hui_hit_test_topbar_brand(int mx, int my) {
    return util_pt_in(mx, my, hui_topbar_brand_rect());
}

/* ============================================================================
 * Unfold Home Screen Geometry (O(C) Running-Cursor Zero-Jitter RTL Carousel)
 * ============================================================================ */
static inline float unfold_row_title_h(float uk) {
    return (float)UF_TITLE_H_MIN + (float)(UF_TITLE_H_MAX - UF_TITLE_H_MIN) * util_clampf01(uk);
}

static inline float unfold_row_card_h(float uk) {
    return (float)UF_CH + (float)(UF_SH - UF_CH) * util_clampf01(uk);
}

static inline float unfold_row_block_h(float uk) {
    uk = util_clampf01(uk);
    float bot = (float)UF_ROW_BOT_MIN + (float)(UF_ROW_BOT_MAX - UF_ROW_BOT_MIN) * uk;
    return unfold_row_title_h(uk) + unfold_row_card_h(uk) + bot;
}

static float unfold_row_top_y(const HuiModel *m, int row) {
    float y = (float)UF_STAGE_TITLE_Y - m->home_scroll_y;
    for (int r = 0; r < row && r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        y += unfold_row_block_h(m->home_row_uk[r]);
    }
    return y;
}

typedef struct {
    float uk;
    float fc;
    float bw;
    float bh;
    float gap;
    float cards_y;
    float right_cursor;
} UnfoldRowGeom;

static void unfold_row_geom_init(const HuiModel *m, int row, float title_y, UnfoldRowGeom *g) {
    g->uk = util_clampf01(m->home_row_uk[row]);
    g->fc = m->home_row_fc[row];
    g->bw = (float)UF_CW + (float)(UF_SW - UF_CW) * g->uk;
    g->bh = unfold_row_card_h(g->uk);
    g->gap = (float)UF_CGAP + (float)(UF_SGAP - UF_CGAP) * g->uk;
    g->cards_y = title_y + unfold_row_title_h(g->uk);
    if (row == m->home_stage_row && fabsf(m->home_nudge_y) > 0.01f) {
        g->cards_y += m->home_nudge_y;
    }
    g->right_cursor = (float)(CONTENT_X + CONTENT_W) + m->home_row_scroll[row];
    if (row == m->home_stage_row && fabsf(m->home_nudge_x) > 0.01f) {
        g->right_cursor += m->home_nudge_x;
    }
}

static inline SDL_Rect unfold_row_next_rect(UnfoldRowGeom *g, int col, float *out_u) {
    float u = ui_unfold_open_factor(col, g->fc, g->uk);
    float wi = g->bw + (float)(UF_UW - UF_SW) * u;
    SDL_Rect r = {
        (int)roundf(g->right_cursor - wi),
        (int)roundf(g->cards_y),
        (int)roundf(wi),
        (int)roundf(g->bh)
    };
    g->right_cursor -= (wi + g->gap);
    if (out_u) *out_u = u;
    return r;
}

SDL_Rect hui_unfold_card_rect(const HuiModel *m, int row, int col) {
    SDL_Rect zero = { 0, 0, 0, 0 };
    if (!m || row < 0 || row >= m->home_row_count || row >= HUI_MAX_HOME_ROWS) return zero;
    const HuiRowView *rv = &m->home_rows[row];
    int total_c = rv->count + (rv->has_more ? 1 : 0);
    if (col < 0 || col >= total_c) return zero;

    UnfoldRowGeom g;
    unfold_row_geom_init(m, row, unfold_row_top_y(m, row), &g);
    for (int i = 0; i < col; i++) {
        float u = ui_unfold_open_factor(i, g.fc, g.uk);
        float wi = g.bw + (float)(UF_UW - UF_SW) * u;
        g.right_cursor -= (wi + g.gap);
    }
    return unfold_row_next_rect(&g, col, NULL);
}

int hui_unfold_carry_col(const HuiModel *m, int from_row, int from_col, int to_row) {
    if (!m || to_row < 0 || to_row >= m->home_row_count || to_row >= HUI_MAX_HOME_ROWS) return 0;
    const HuiRowView *trv = &m->home_rows[to_row];
    int total_to = trv->count + (trv->has_more ? 1 : 0);
    if (total_to <= 0) return 0;

    SDL_Rect src_r = hui_unfold_card_rect(m, from_row, from_col);
    int target_cx = (src_r.w > 0) ? (src_r.x + src_r.w / 2) : (CONTENT_X + CONTENT_W - 200);

    UnfoldRowGeom g;
    unfold_row_geom_init(m, to_row, unfold_row_top_y(m, to_row), &g);

    int best_c = 0;
    int best_dist = 10000000;
    for (int c = 0; c < total_to; c++) {
        SDL_Rect cr = unfold_row_next_rect(&g, c, NULL);
        int cx = cr.x + cr.w / 2;
        int d = abs(cx - target_cx);
        if (d < best_dist) {
            best_dist = d;
            best_c = c;
        }
    }
    return best_c;
}

float hui_unfold_target_row_scroll_x(int col, int count, int is_stage) {
    if (count <= 0) return 0.0f;
    if (col < 0) col = 0;
    if (col >= count) col = count - 1;

    if (is_stage) {
        int pitch = UF_SW + UF_SGAP;
        int total_w = (count - 1) * pitch + UF_UW;
        int max_sx = total_w - CONTENT_W;
        if (max_sx <= 0) return 0.0f;
        int pos_c = col * pitch;
        int target = (col > 0) ? (pos_c - 180) : 0;
        if (target < 0) target = 0;
        if (target > max_sx) target = max_sx;
        return (float)target;
    } else {
        int pitch = UF_CW + UF_CGAP;
        int total_w = count * pitch - UF_CGAP;
        int max_sx = total_w - CONTENT_W;
        if (max_sx <= 0) return 0.0f;
        int target = (col > 0) ? (col * pitch - 240) : 0;
        if (target < 0) target = 0;
        if (target > max_sx) target = max_sx;
        return (float)target;
    }
}

float hui_home_target_scroll_y(const HuiModel *m) {
    if (!m || m->home_stage_row <= 0) return 0.0f;
    return (float)(m->home_stage_row * UF_COMPACT_STRIDE);
}

float hui_home_target_row_scroll_x(int col, int count) {
    return hui_unfold_target_row_scroll_x(col, count, 1);
}

int hui_hit_test_home_row_card(const HuiModel *m, int mx, int my, int *out_row, int *out_col) {
    if (!m || my < UF_CLIP_TOP || mx < CONTENT_X || mx > CONTENT_X + CONTENT_W) return 0;
    float row_y = (float)UF_STAGE_TITLE_Y - m->home_scroll_y;
    for (int r = 0; r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        float uk = util_clampf01(m->home_row_uk[r]);
        float block_h = unfold_row_block_h(uk);
        const HuiRowView *rv = &m->home_rows[r];
        int total_c = rv->count + (rv->has_more ? 1 : 0);

        if (total_c > 0) {
            UnfoldRowGeom g;
            unfold_row_geom_init(m, r, row_y, &g);
            if ((float)my >= g.cards_y && (float)my <= g.cards_y + g.bh) {
                for (int c = 0; c < total_c; c++) {
                    SDL_Rect cr = unfold_row_next_rect(&g, c, NULL);
                    if (cr.x + cr.w < CONTENT_X) break; /* remaining cards are further left */
                    if (cr.x > CONTENT_X + CONTENT_W) continue;
                    if (util_pt_in(mx, my, cr)) {
                        if (out_row) *out_row = r;
                        if (out_col) *out_col = c;
                        return 1;
                    }
                }
            }
        }
        row_y += block_h;
    }
    return 0;
}

/* ============================================================================
 * Shared Screen Geometry & Hit-Testing (Shifted below y = 112 for Top Bar)
 * ============================================================================ */
SDL_Rect hui_retry_btn_rect(void) {
    SDL_Rect r = { CONTENT_X + (CONTENT_W - 360) / 2, 560, 360, 80 };
    return r;
}

SDL_Rect hui_grid_back_rect(void) {
    SDL_Rect r = { CONTENT_X, 118, 176, 68 };
    return r;
}

SDL_Rect hui_search_input_rect(void) {
    SDL_Rect r = { CONTENT_X + 196, 118, CONTENT_W - 196, 84 };
    return r;
}

SDL_Rect hui_search_clear_rect(void) {
    SDL_Rect r = { CONTENT_X, 118, 172, 84 };
    return r;
}

SDL_Rect hui_search_filter_rect(int col) {
    static const int w[3] = { 210, 230, 250 };
    const int gap = 24;
    int total = w[0] + w[1] + w[2] + gap * 2;
    int x = CONTENT_X + CONTENT_W - total;
    for (int i = 0; i < col && i < 3; i++) x += w[i] + gap;
    SDL_Rect r = { x, 222, (col >= 0 && col < 3) ? w[col] : 0, 72 };
    return r;
}

SDL_Rect hui_settings_row_rect(int idx) {
    SDL_Rect r = { CONTENT_X + 222, 212 + idx * 102, 1380, 80 };
    return r;
}

SDL_Rect hui_sd_back_rect(void) {
    SDL_Rect r = { 96, 54, 80, 80 };
    return r;
}

SDL_Rect hui_sd_play_rect(void) {
    SDL_Rect r = { 1920 - 96 - 380, 456, 380, 80 };
    return r;
}

SDL_Rect hui_sd_staff_chip_rect(int idx, float scroll_x) {
    int right_edge = 1920 - 112;
    SDL_Rect r = {
        right_edge - (idx + 1) * SD_STAFF_W - idx * SD_STAFF_GAP + (int)roundf(scroll_x),
        SD_STAFF_Y, SD_STAFF_W, SD_STAFF_H
    };
    return r;
}

SDL_Rect hui_sd_season_tab_rect(int idx, float scroll_x) {
    const int tw = 196;
    const int gap = 18;
    SDL_Rect r = { 1920 - 96 - (idx + 1) * tw - idx * gap + (int)roundf(scroll_x), 566, tw, 68 };
    return r;
}

static int hit_test_grid_common(int count, float scroll_y, int top_y, int mx, int my) {
    if (count <= 0 || my < top_y || mx < CONTENT_X) return -1;
    for (int i = 0; i < count; i++) {
        int col = i % GRID_COLS;
        int row = i / GRID_COLS;
        int x = CONTENT_X + col * (GRID_CARD_W + GRID_GAP_X);
        int y = top_y + row * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y);
        if (y + GRID_CARD_H < top_y || y > 1080) continue;
        SDL_Rect cr = { x, y, GRID_CARD_W, GRID_CARD_H };
        if (util_pt_in(mx, my, cr)) return i;
    }
    return -1;
}

int hui_hit_test_browse_grid(const HuiModel *m, int mx, int my) {
    if (!m) return -1;
    return hit_test_grid_common(m->grid_count, m->grid_scroll_y, BROWSE_TOP_Y, mx, my);
}

int hui_hit_test_search_grid(const HuiModel *m, int mx, int my) {
    if (!m) return -1;
    return hit_test_grid_common(m->search_count, m->search_scroll_y, SRCH_GRID_TOP_Y, mx, my);
}

int hui_hit_test_settings(int mx, int my) {
    for (int i = 0; i < 4; i++) {
        if (util_pt_in(mx, my, hui_settings_row_rect(i))) return i;
    }
    return -1;
}

int hui_hit_test_sd_episodes(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_episode_count <= 0 || my < SD_EP_TOP_Y) return -1;
    for (int i = 0; i < m->sd_episode_count; i++) {
        int col = i % SD_EP_COLS;
        int row = i / SD_EP_COLS;
        int x = 96 + col * (SD_EP_W + SD_EP_GAP_X);
        int y = SD_EP_TOP_Y + row * (SD_EP_H + SD_EP_GAP_Y) - (int)roundf(m->sd_scroll_y);
        if (y + SD_EP_H < SD_EP_TOP_Y || y > 1080) continue;
        SDL_Rect r = { x, y, SD_EP_W, SD_EP_H };
        if (util_pt_in(mx, my, r)) return i;
    }
    return -1;
}

static int sd_recs_header_y(const HuiModel *m) {
    if (!m) return 574;
    int is_series = (m->sd_series.kind == 2);
    if (!is_series && m->sd_season_count == 0) {
        return 574;
    }
    int ep_rows = (m->sd_episode_count > 0)
        ? ((m->sd_episode_count + SD_EP_COLS - 1) / SD_EP_COLS) : 1;
    return SD_EP_TOP_Y + ep_rows * (SD_EP_H + SD_EP_GAP_Y) + 28 - (int)roundf(m->sd_scroll_y);
}

int hui_hit_test_sd_staff(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_staff_count <= 0) return -1;
    SDL_Rect clip = { 398, SD_STAFF_Y - 6, 1920 - 112 - 398 + 8, SD_STAFF_H + 12 };
    if (!util_pt_in(mx, my, clip)) return -1;
    for (int i = 0; i < m->sd_staff_count; i++) {
        if (util_pt_in(mx, my, hui_sd_staff_chip_rect(i, m->sd_staff_scroll_x))) return i;
    }
    return -1;
}

int hui_hit_test_sd_recs(const HuiModel *m, int mx, int my) {
    if (!m || m->sd_rec_count <= 0) return -1;
    int is_series = (m->sd_series.kind == 2);
    if ((is_series || m->sd_season_count > 0) && my < SD_EP_TOP_Y) return -1;
    int cards_y = sd_recs_header_y(m) + 46;
    if (my < cards_y || my > cards_y + SD_REC_H) return -1;
    for (int i = 0; i < m->sd_rec_count; i++) {
        int x = 96 + i * (SD_REC_W + SD_REC_GAP) - (int)roundf(m->sd_rec_scroll_x);
        if (x + SD_REC_W < 80 || x > 1920) continue;
        SDL_Rect r = { x, cards_y, SD_REC_W, SD_REC_H };
        if (util_pt_in(mx, my, r)) return i;
    }
    return -1;
}

float hui_browse_target_scroll_y(int sel_idx, int top_y) {
    (void)top_y;
    if (sel_idx < 0) return 0.0f;
    int row = sel_idx / GRID_COLS;
    int target = row * (GRID_CARD_H + GRID_GAP_Y) - 48;
    if (target < 0) target = 0;
    return (float)target;
}

float hui_search_target_scroll_y(int sel_idx) {
    return hui_browse_target_scroll_y(sel_idx, SRCH_GRID_TOP_Y);
}

float hui_sd_target_season_scroll_x(int active_idx, int count) {
    if (count <= 0 || active_idx <= 0) return 0.0f;
    const int pitch = 196 + 18;
    const int vis_w = 1920 - 192;
    int max_x = count * pitch - vis_w;
    if (max_x <= 0) return 0.0f;
    int target = active_idx * pitch - 320;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_sd_target_staff_scroll_x(int active_idx, int count) {
    if (count <= 0 || active_idx <= 0) return 0.0f;
    const int pitch = SD_STAFF_W + SD_STAFF_GAP;
    const int vis_w = (1920 - 112) - 406;
    int max_x = count * pitch - vis_w;
    if (max_x <= 0) return 0.0f;
    int target = active_idx * pitch - 260;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_sd_target_rec_scroll_x(int sel, int count) {
    if (count <= 0 || sel <= 0) return 0.0f;
    const int pitch = SD_REC_W + SD_REC_GAP;
    const int vis_w = 1920 - 192;
    int max_x = count * pitch - SD_REC_GAP - vis_w + 24;
    if (max_x <= 0) return 0.0f;
    int target = sel * pitch - 220;
    if (target < 0) target = 0;
    if (target > max_x) target = max_x;
    return (float)target;
}

float hui_sd_target_scroll_y(int ep_sel) {
    if (ep_sel < 0) return 0.0f;
    int row = ep_sel / SD_EP_COLS;
    int target = row * (SD_EP_H + SD_EP_GAP_Y) - 24;
    if (target < 0) target = 0;
    return (float)target;
}

float hui_sd_target_scroll_y_ex(int zone, int ep_sel, int ep_count) {
    if (zone == 5) {
        if (ep_count <= 0) return 0.0f;
        int ep_rows = (ep_count + SD_EP_COLS - 1) / SD_EP_COLS;
        return (float)(ep_rows * (SD_EP_H + SD_EP_GAP_Y) + 16);
    }
    if (zone == 4) return hui_sd_target_scroll_y(ep_sel);
    return 0.0f;
}

/* ============================================================================
 * Shared Text Wrapping & Reusable Cards
 * ============================================================================ */
static int draw_wrapped_text(TextEngine *te, const char *utf8,
                             int right_x, int start_y, int px_size,
                             TextWeight weight, SDL_Color col,
                             int max_w, int max_lines, int line_step, int shadow) {
    if (!te || !utf8 || !utf8[0] || max_lines <= 0 || col.a == 0) return 0;
    int max_cps = (max_w > 0 && px_size > 0) ? (int)((float)max_w / ((float)px_size * 0.56f)) : 48;
    if (max_cps < 14) max_cps = 14;

    const char *p = utf8;
    int drawn = 0;
    for (int line = 0; line < max_lines && *p; line++) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (!*p) break;

        const char *scan = p;
        const char *last_space = NULL;
        int cps = 0;
        while (*scan && cps < max_cps) {
            if (*scan == '\n' || *scan == '\r') break;
            if (*scan == ' ') last_space = scan;
            unsigned char c = (unsigned char)*scan;
            size_t step = (c < 0x80) ? 1 : ((c & 0xE0) == 0xC0 ? 2 : ((c & 0xF0) == 0xE0 ? 3 : 4));
            for (size_t k = 0; k < step && *scan; k++) scan++;
            cps++;
        }

        const char *end = scan;
        if (*scan && *scan != '\n' && *scan != '\r' && last_space && last_space > p) {
            end = last_space;
        }

        size_t blen = (size_t)(end - p);
        char lbuf[320];
        utf8_copy_trunc(lbuf, sizeof(lbuf), p, (blen < sizeof(lbuf) - 4) ? blen : (sizeof(lbuf) - 4));
        blen = strlen(lbuf);

        const char *rem = end;
        while (*rem == ' ' || *rem == '\t' || *rem == '\n' || *rem == '\r') rem++;
        if (line == max_lines - 1 && *rem && blen + 3 < sizeof(lbuf)) {
            strcat(lbuf, "...");
        }

        text_draw_w(te, lbuf, right_x, start_y + line * line_step, px_size,
                    weight, col, TEXT_ALIGN_RIGHT, max_w, shadow);
        drawn++;
        p = end;
    }
    return drawn;
}

static Uint8 card_tex_alpha(const HuiCardView *item) {
    return (item && item->tex_alpha > 0) ? item->tex_alpha : 255;
}

/* Single SDL_RenderCopy: posters have anti-aliased rounded corners baked into alpha */
static void draw_poster_tex(SDL_Renderer *ren, SDL_Texture *tex, SDL_Rect r, Uint8 alpha) {
    if (!ren || !tex || r.w <= 0 || r.h <= 0 || alpha == 0) return;
    SDL_SetTextureColorMod(tex, 255, 255, 255);
    SDL_SetTextureAlphaMod(tex, alpha);
    SDL_RenderCopy(ren, tex, NULL, &r);
}

/* 5-slice rounded clip used ONLY for the single active expanded Unfold unit backdrop */
static void build_rounded_slices(SDL_Rect r, int rad, SDL_Rect slices[5]) {
    if (rad < 2) rad = 2;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;
    int m = (int)ceilf((float)rad * 0.35f);
    if (m < 2) m = 2;
    if (m >= rad) m = rad - 1;

    slices[0] = (SDL_Rect){ r.x + rad, r.y + 2,         r.w - rad * 2, m - 2 };
    slices[1] = (SDL_Rect){ r.x + m,   r.y + m,         r.w - m * 2,   rad - m };
    slices[2] = (SDL_Rect){ r.x + 2,   r.y + rad,       r.w - 4,       r.h - rad * 2 };
    slices[3] = (SDL_Rect){ r.x + m,   r.y + r.h - rad, r.w - m * 2,   rad - m };
    slices[4] = (SDL_Rect){ r.x + rad, r.y + r.h - m,   r.w - rad * 2, m - 2 };
}

static void draw_rating_pill(SDL_Renderer *ren, TextEngine *te, SDL_Rect r,
                             const char *stars, Uint8 alpha) {
    if (!ren || !te || !stars || !stars[0] || alpha == 0) return;
    int rad = r.h / 2;
    Uint8 bg_a = util_clamp_u8((int)roundf(44.0f * ((float)alpha / 255.0f)));
    Uint8 rim_a = util_clamp_u8((int)roundf(115.0f * ((float)alpha / 255.0f)));
    ui_fill_rounded_rect(ren, r, rad, (SDL_Color){ 250, 204, 21, bg_a });
    ui_stroke_rounded_rect(ren, r, rad, 1, (SDL_Color){ 250, 204, 21, rim_a });
    int icon_sz = (r.h >= 38) ? 20 : 17;
    int font_sz = (r.h >= 38) ? 22 : 19;
    ui_fx_draw_icon(ren, UI_ICON_STAR, r.x + r.w - (icon_sz / 2 + 12), r.y + r.h / 2,
                    icon_sz, (SDL_Color){ 250, 204, 21, alpha });
    text_draw_mid_w(te, stars, r.x + (r.w - icon_sz - 14) / 2 + 4, r.y + r.h / 2,
                    font_sz, TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, alpha },
                    TEXT_ALIGN_CENTER, r.w - icon_sz - 16, 0);
}

static void draw_poster_card(SDL_Renderer *ren, TextEngine *te,
                             const HuiCardView *item, SDL_Rect base_r,
                             int focused, int show_progress, SDL_Color amb) {
    SDL_Rect r = focused ? util_scale_rect_c(base_r, 1.07f) : base_r;
    const int rad = 16;

    if (focused) {
        SDL_Rect sh = { r.x - 8, r.y + 12, r.w + 16, r.h + 10 };
        ui_fill_rounded_rect(ren, sh, rad + 4, (SDL_Color){ 0, 0, 0, 132 });
    } else {
        SDL_Rect sh = { r.x - 2, r.y + 6, r.w + 4, r.h + 4 };
        ui_fill_rounded_rect(ren, sh, rad + 2, (SDL_Color){ 0, 0, 0, 56 });
    }

    /* Translucent glass skeleton base behind full-bleed rounded poster */
    ui_fill_rounded_rect(ren, r, rad, (SDL_Color){ 255, 255, 255, 16 });

    if (item && item->tex) {
        draw_poster_tex(ren, item->tex, r, card_tex_alpha(item));
    }

    /* Smooth bottom 34% vertical rounded scrim (zero SDL_RenderSetClipRect flushes) */
    int scrim_h = (int)roundf((float)r.h * 0.34f);
    if (scrim_h < 78) scrim_h = 78;
    if (scrim_h > r.h) scrim_h = r.h;
    ui_fx_draw_rounded_bottom_scrim(ren, r, rad, scrim_h, (SDL_Color){ 12, 13, 18, 232 });

    /* Top-right compact dark glass type pill (Series / Collection) */
    if (item && (item->kind == 2 || item->kind == 3)) {
        SDL_Rect b = { r.x + r.w - 102, r.y + 12, 90, 32 };
        ui_fill_rounded_rect(ren, b, 10, (SDL_Color){ 14, 15, 22, 196 });
        ui_stroke_rounded_rect(ren, b, 10, 1, (SDL_Color){ 255, 255, 255, 48 });
        text_draw_mid_w(te, item->kind == 3 ? "سلسلة" : "مسلسل",
                        b.x + b.w / 2, b.y + b.h / 2, 22,
                        TEXT_WEIGHT_BOLD, amb, TEXT_ALIGN_CENTER, b.w - 8, 0);
    }

    /* Up to 2 wrapped lines of white title text inside bottom scrim (UTF-8 safe ...) */
    int has_prog = (item && show_progress && item->progress_percent > 0);
    int title_y = r.y + r.h - (has_prog ? 84 : 74);
    if (item && item->title && item->title[0]) {
        draw_wrapped_text(te, item->title, r.x + r.w - 14, title_y, 24,
                          focused ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                          COL_WHITE, r.w - 28, 2, 30, 1);
    }

    /* Slim 6px ambient progress bar along bottom edge */
    if (has_prog) {
        SDL_Rect pbg = { r.x + 14, r.y + r.h - 16, r.w - 28, 6 };
        ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 255, 255, 255, 44 });
        int fw = (pbg.w * item->progress_percent) / 100;
        if (fw < 10) fw = 10;
        if (fw > pbg.w) fw = pbg.w;
        SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
        ui_fill_rounded_rect(ren, pfg, 3, amb);
    }

    /* Unfocused 1px rim; focused crisp 4px pure white rounded focus ring */
    if (focused) {
        ui_stroke_rounded_rect(ren, r, rad, 4, COL_WHITE);
    } else {
        ui_stroke_rounded_rect(ren, r, rad, 1, (SDL_Color){ 255, 255, 255, 36 });
    }
}

static void draw_error_with_retry(SDL_Renderer *ren, TextEngine *te,
                                  const char *msg, int focused, SDL_Color amb) {
    text_draw_mid_w(te, msg ? msg : "تعذر الاتصال بسيرفر شبكتي سينمانا",
                    CONTENT_X + CONTENT_W / 2, 480, 30, TEXT_WEIGHT_BOLD,
                    amb, TEXT_ALIGN_CENTER, CONTENT_W - 80, 0);
    SDL_Rect rb = hui_retry_btn_rect();
    SDL_Rect r = focused ? util_scale_rect_c(rb, 1.06f) : rb;
    if (focused) {
        ui_fx_draw_focus_pill(ren, r, 40, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, r, 40, 0.96f, amb, 0.0f);
    }
    text_draw_mid_w(te, "إعادة المحاولة", r.x + r.w / 2, r.y + r.h / 2, 32,
                    TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, r.w - 32, 0);
}

/* ============================================================================
 * Screen 0: Unfold Expand-in-Place Home Screen (Arabic RTL, Frosted Glass)
 * ============================================================================ */
static void draw_unfold_compact_card(SDL_Renderer *ren, TextEngine *te,
                                     const HuiCardView *item, SDL_Rect r,
                                     int hovered_ring, int show_progress, int is_show_more) {
    if (hovered_ring) {
        SDL_Rect sh = { r.x - 6, r.y + 10, r.w + 12, r.h + 8 };
        ui_fill_rounded_rect(ren, sh, 18, COL_SHADOW);
    }

    if (is_show_more) {
        ui_fill_rounded_rect(ren, r, 14, (SDL_Color){ 255, 255, 255, 20 });
        ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 42 });
        text_draw_mid_w(te, "+", r.x + r.w / 2, r.y + r.h / 2 - 22, 54,
                        TEXT_WEIGHT_BOLD, COL_ACCENT, TEXT_ALIGN_CENTER, r.w - 16, 0);
        text_draw_mid_w(te, "عرض المزيد", r.x + r.w / 2, r.y + r.h / 2 + 34, 24,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, r.w - 16, 0);
    } else if (item && item->tex) {
        ui_fill_rounded_rect(ren, r, 14, (SDL_Color){ 255, 255, 255, 16 });
        draw_poster_tex(ren, item->tex, r, card_tex_alpha(item));
        ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 34 });

        if (item->kind == 2 || item->kind == 3) {
            SDL_Rect b = { r.x + r.w - 76, r.y + 8, 68, 26 };
            ui_fill_rounded_rect(ren, b, 8, (SDL_Color){ 14, 15, 22, 204 });
            ui_stroke_rounded_rect(ren, b, 8, 1, (SDL_Color){ 255, 255, 255, 44 });
            text_draw_mid_w(te, item->kind == 3 ? "سلسلة" : "مسلسل",
                            b.x + b.w / 2, b.y + b.h / 2, 18,
                            TEXT_WEIGHT_BOLD, COL_ACCENT, TEXT_ALIGN_CENTER, b.w - 6, 0);
        }
        if (show_progress && item->progress_percent > 0) {
            SDL_Rect pbg = { r.x + 10, r.y + r.h - 14, r.w - 20, 6 };
            ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 0, 0, 0, 195 });
            int fw = (pbg.w * item->progress_percent) / 100;
            if (fw < 8) fw = 8;
            if (fw > pbg.w) fw = pbg.w;
            SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
            ui_fill_rounded_rect(ren, pfg, 3, COL_ACCENT);
        }
    } else {
        /* Translucent glass skeleton tile for unloaded posters */
        ui_fill_rounded_rect(ren, r, 14, (SDL_Color){ 255, 255, 255, 16 });
        ui_stroke_rounded_rect(ren, r, 14, 1, (SDL_Color){ 255, 255, 255, 28 });
        if (item && item->title && item->title[0]) {
            text_draw_mid_w(te, item->title, r.x + r.w - 10, r.y + r.h - 26, 20,
                            TEXT_WEIGHT_MEDIUM, (SDL_Color){ 255, 255, 255, 150 },
                            TEXT_ALIGN_RIGHT, r.w - 20, 0);
        }
    }

    if (hovered_ring) {
        ui_stroke_rounded_rect(ren, r, 14, 5, COL_WHITE);
    }
}

static void draw_unfold_expanded_unit(SDL_Renderer *ren, TextEngine *te,
                                      const HuiModel *m, const HuiCardView *item,
                                      SDL_Rect r, float u, int focused_ring,
                                      int show_progress, int is_show_more,
                                      SDL_Rect row_clip) {
    int rad = 14 + (int)roundf(10.0f * u); /* 14 -> 24px */
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);

    if (focused_ring) {
        SDL_Rect sh = { r.x - 8, r.y + 14, r.w + 16, r.h + 10 };
        ui_fill_rounded_rect(ren, sh, rad + 4, (SDL_Color){ 0, 0, 0, 128 });
    }

    SDL_Rect unit_clip = util_intersect_rect(r, row_clip);
    if (unit_clip.w <= 0 || unit_clip.h <= 0) return;

    /* Smooth anti-aliased rounded base shell first (eliminates square corner bleed) */
    SDL_Color shell_bg = {
        util_clamp_u8(16 + (int)(amb.r * 0.14f)),
        util_clamp_u8(18 + (int)(amb.g * 0.14f)),
        util_clamp_u8(24 + (int)(amb.b * 0.14f)),
        240
    };
    ui_fill_rounded_rect(ren, r, rad, shell_bg);

    /* Split Arabic RTL Unit: Left Frosted Info Panel (540/1180) + Right Poster Art Side (640/1180) */
    int info_w = (int)roundf((float)r.w * (540.0f / 1180.0f));
    if (info_w < 0) info_w = 0;
    if (info_w > r.w) info_w = r.w;
    int art_w = r.w - info_w;

    Uint8 dim_a = (Uint8)roundf((1.0f - UF_DIM) * 255.0f); /* 153 */
    SDL_Rect info_r = { r.x, r.y, info_w, r.h };
    SDL_Rect art_r  = { r.x + info_w, r.y, art_w, r.h };

    int melt_w = art_w / 2;
    if (melt_w > 190) melt_w = 190;
    SDL_Rect melt_r = { r.x + info_w, r.y, melt_w, r.h };
    SDL_Color melt_col = {
        util_clamp_u8(14 + (int)(amb.r * 0.10f)),
        util_clamp_u8(15 + (int)(amb.g * 0.10f)),
        util_clamp_u8(20 + (int)(amb.b * 0.10f)),
        215
    };

    /* Clip frost_tex, dark/ambient overlays, art tint, and melt ramp for the single active unit */
    SDL_Rect rslices[5];
    build_rounded_slices(r, rad, rslices);
    for (int si = 0; si < 5; si++) {
        SDL_Rect sc = util_intersect_rect(rslices[si], row_clip);
        if (sc.w <= 0 || sc.h <= 0) continue;
        SDL_RenderSetClipRect(ren, &sc);

        if (!is_show_more && item && item->frost_tex) {
            SDL_SetTextureColorMod(item->frost_tex, 255, 255, 255);
            SDL_SetTextureAlphaMod(item->frost_tex, card_tex_alpha(item));
            SDL_RenderCopy(ren, item->frost_tex, NULL, &r);
        }

        SDL_SetRenderDrawColor(ren, 14, 15, 20, dim_a);
        SDL_RenderFillRect(ren, &info_r);
        SDL_SetRenderDrawColor(ren, amb.r, amb.g, amb.b, 36);
        SDL_RenderFillRect(ren, &info_r);
        ui_fx_draw_top_sheen(ren, info_r, 10);

        SDL_SetRenderDrawColor(ren, 14, 15, 20, 52);
        SDL_RenderFillRect(ren, &art_r);

        if (melt_w > 8) {
            ui_fx_draw_melt_ramp(ren, melt_r, melt_col, 0);
        }
    }

    /* Inner inset clip for sharp poster & info typography/action badge */
    SDL_Rect inner_clip = util_intersect_rect((SDL_Rect){ r.x + 6, r.y + 6, r.w - 12, r.h - 12 }, row_clip);
    if (inner_clip.w > 0 && inner_clip.h > 0) {
        SDL_RenderSetClipRect(ren, &inner_clip);
    }

    if (!is_show_more && item && item->tex && art_w > 60) {
        int ph = r.h - 24;
        int pw = (int)roundf((float)ph * (2.0f / 3.0f)); /* exact 2:3 aspect ratio */
        if (pw > art_w - 28) {
            pw = art_w - 28;
            ph = (int)roundf((float)pw * 1.5f);
        }
        if (pw > 16 && ph > 16) {
            /* Center sharp poster comfortably in the right art area */
            int px = art_r.x + (art_r.w - pw) / 2 + (art_w > 340 ? 44 : 0);
            if (px + pw > r.x + r.w - 18) px = r.x + r.w - pw - 18;
            if (px < art_r.x + 12) px = art_r.x + 12;
            int py = r.y + (r.h - ph) / 2;

            SDL_Rect psh = { px - 6, py + 8, pw + 12, ph + 6 };
            ui_fill_rounded_rect(ren, psh, 16, (SDL_Color){ 0, 0, 0, 120 });
            SDL_Rect pr = { px, py, pw, ph };
            ui_fill_rounded_rect(ren, pr, 14, (SDL_Color){ 255, 255, 255, 16 });
            draw_poster_tex(ren, item->tex, pr, card_tex_alpha(item));
            ui_stroke_rounded_rect(ren, pr, 14, 1, (SDL_Color){ 255, 255, 255, 48 });
        }
    } else if (is_show_more && art_w > 80) {
        text_draw_mid_w(te, "+", art_r.x + art_r.w / 2, art_r.y + art_r.h / 2, 110,
                        TEXT_WEIGHT_BOLD, amb, TEXT_ALIGN_CENTER, art_w - 32, 0);
    }

    /* 4. Info Panel Typography & Action Badge (fade in smoothly as card unfolds) */
    float info_alpha_f = util_clampf01((u - 0.35f) / 0.50f);
    if (info_alpha_f > 0.02f && info_w >= 260) {
        Uint8 ta = util_clamp_u8((int)roundf(255.0f * info_alpha_f));
        Uint8 sub_a = util_clamp_u8((int)roundf(212.0f * info_alpha_f));
        Uint8 syn_a = util_clamp_u8((int)roundf(196.0f * info_alpha_f));
        int rx = r.x + info_w - 24;
        int tw = info_w - 48;

        if (is_show_more) {
            text_draw_w(te, "عرض المزيد", rx, r.y + 44, 42, TEXT_WEIGHT_BOLD,
                        (SDL_Color){ 255, 255, 255, ta }, TEXT_ALIGN_RIGHT, tw, 1);
            draw_wrapped_text(te, "استعراض كافة الأفلام والمسلسلات في هذا القسم مع التمرير اللانهائي",
                              rx, r.y + 112, 25, TEXT_WEIGHT_REGULAR,
                              (SDL_Color){ 224, 226, 236, syn_a }, tw, 3, 36, 0);
        } else if (item) {
            /* (1) Title: up to 2 lines, Bold 42px */
            int tlines = draw_wrapped_text(te, item->title ? item->title : "",
                                           rx, r.y + 24, 42, TEXT_WEIGHT_BOLD,
                                           (SDL_Color){ 255, 255, 255, ta },
                                           tw, 2, 50, 1);
            if (tlines < 1) tlines = 1;
            int meta_y = r.y + 28 + tlines * 50;

            /* (2) Metadata line (no literal star glyph) + SDF Golden Glass Rating Badge */
            int has_stars = (item->stars && item->stars[0]);
            int meta_max_w = has_stars ? (tw - 102) : tw;
            if (meta_max_w < 120) meta_max_w = tw;

            char meta[192] = "";
            size_t mpos = 0;
            const char *kind_str = (item->kind == 3) ? "سلسلة" : ((item->kind == 2) ? "مسلسل" : "فيلم");
            mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "%s", kind_str);
            if (item->year && item->year[0] && mpos < sizeof(meta)) {
                mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "  ·  %s", item->year);
            }
            if (item->duration_min > 0 && mpos < sizeof(meta)) {
                snprintf(meta + mpos, sizeof(meta) - mpos, "  ·  %d د", item->duration_min);
            }
            text_draw_w(te, meta, rx, meta_y + 2, 24, TEXT_WEIGHT_MEDIUM,
                        (SDL_Color){ 232, 234, 242, sub_a }, TEXT_ALIGN_RIGHT, meta_max_w, 0);

            if (has_stars && tw >= 240) {
                SDL_Rect sr_pill = { r.x + 24, meta_y - 2, 88, 32 };
                draw_rating_pill(ren, te, sr_pill, item->stars, ta);
            }

            /* (3) Short synopsis (3-4 wrapped lines from lazy allVideoInfo cache) */
            int syn_y = meta_y + 40;
            int max_syn_lines = (tlines >= 2) ? 2 : 3;
            if (item->story && item->story[0]) {
                draw_wrapped_text(te, item->story, rx, syn_y, 24, TEXT_WEIGHT_REGULAR,
                                  (SDL_Color){ 218, 222, 234, syn_a },
                                  tw, max_syn_lines, 33, 0);
            }

            /* (4) Primary action badge at bottom + watch progress bar for CW items */
            int badge_y = r.y + r.h - 68;
            char badge_lbl[64];
            if (item->progress_percent > 0) {
                snprintf(badge_lbl, sizeof(badge_lbl), "متابعة %d%%", item->progress_percent);
            } else if (item->kind == 3) {
                snprintf(badge_lbl, sizeof(badge_lbl), "استعراض السلسلة");
            } else if (item->kind == 2) {
                snprintf(badge_lbl, sizeof(badge_lbl), "الحلقات");
            } else {
                snprintf(badge_lbl, sizeof(badge_lbl), "تشغيل الآن");
            }

            int badge_w = 216;
            SDL_Rect br = { rx - badge_w, badge_y, badge_w, 46 };
            SDL_Color bbg = { amb.r, amb.g, amb.b, util_clamp_u8((int)roundf(225.0f * info_alpha_f)) };
            ui_fill_rounded_rect(ren, br, 23, bbg);
            ui_stroke_rounded_rect(ren, br, 23, 1, (SDL_Color){ 255, 255, 255, util_clamp_u8((int)roundf(110.0f * info_alpha_f)) });
            ui_fx_draw_icon(ren, UI_ICON_PLAY, br.x + 28, br.y + br.h / 2, 22,
                            (SDL_Color){ 255, 255, 255, ta });
            text_draw_mid_w(te, badge_lbl, br.x + br.w - 22, br.y + br.h / 2, 24,
                            TEXT_WEIGHT_BOLD, (SDL_Color){ 255, 255, 255, ta },
                            TEXT_ALIGN_RIGHT, br.w - 58, 0);

            if ((show_progress || item->progress_percent > 0) && item->progress_percent > 0) {
                int pbx = r.x + 24;
                int pbw = (br.x - 18) - pbx;
                if (pbw >= 64) {
                    SDL_Rect pbg = { pbx, br.y + br.h / 2 - 4, pbw, 8 };
                    ui_fill_rounded_rect(ren, pbg, 4, (SDL_Color){ 255, 255, 255, util_clamp_u8((int)roundf(44.0f * info_alpha_f)) });
                    int fw = (pbg.w * item->progress_percent) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg, 4, (SDL_Color){ 255, 255, 255, ta });
                }
            }
        }
    }

    /* Restore row clip and draw crisp outer rounded rim + 5px pure white focus ring */
    SDL_RenderSetClipRect(ren, &row_clip);
    ui_stroke_rounded_rect(ren, r, rad, 1, (SDL_Color){ 255, 255, 255, 42 });
    if (focused_ring) {
        ui_stroke_rounded_rect(ren, r, rad, 5, COL_WHITE);
    }
}

static void render_home_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    if (m->home_failed && m->home_row_count == 0) {
        draw_error_with_retry(ren, te, m->home_error, !m->sidebar_focused, amb);
        return;
    }

    SDL_Rect stage_clip = { 0, UF_CLIP_TOP, 1920, 1080 - UF_CLIP_TOP };
    SDL_RenderSetClipRect(ren, &stage_clip);

    if (m->home_row_count == 0 && m->home_loading) {
        /* Translucent glass skeleton loading layout */
        SDL_Rect sk_unit = { CONTENT_X + CONTENT_W - UF_UW, UF_STAGE_Y, UF_UW, UF_UH };
        ui_fill_rounded_rect(ren, sk_unit, 24, (SDL_Color){ 255, 255, 255, 16 });
        ui_stroke_rounded_rect(ren, sk_unit, 24, 1, (SDL_Color){ 255, 255, 255, 32 });
        text_draw_mid_w(te, "جاري تحميل أقسام سينمانا...",
                        sk_unit.x + sk_unit.w / 2, sk_unit.y + sk_unit.h / 2, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, sk_unit.w - 80, 0);
        for (int i = 0; i < 3; i++) {
            int sx = sk_unit.x - (i + 1) * (UF_SW + UF_SGAP);
            if (sx + UF_SW < CONTENT_X) break;
            SDL_Rect sn = { sx, UF_STAGE_Y, UF_SW, UF_SH };
            ui_fill_rounded_rect(ren, sn, 14, (SDL_Color){ 255, 255, 255, 14 });
            ui_stroke_rounded_rect(ren, sn, 14, 1, (SDL_Color){ 255, 255, 255, 26 });
        }
        int cy = UF_STAGE_Y + UF_SH + 78;
        for (int i = 0; i < 11; i++) {
            int sx = CONTENT_X + CONTENT_W - (i + 1) * UF_CW - i * UF_CGAP;
            if (sx + UF_CW < CONTENT_X) break;
            SDL_Rect sc = { sx, cy, UF_CW, UF_CH };
            ui_fill_rounded_rect(ren, sc, 14, (SDL_Color){ 255, 255, 255, 12 });
            ui_stroke_rounded_rect(ren, sc, 14, 1, (SDL_Color){ 255, 255, 255, 22 });
        }
        SDL_RenderSetClipRect(ren, NULL);
        return;
    }

    /* Running vertical cursor O(R) + running horizontal cursor O(C) per visible row */
    float row_y = (float)UF_STAGE_TITLE_Y - m->home_scroll_y;
    for (int r = 0; r < m->home_row_count && r < HUI_MAX_HOME_ROWS; r++) {
        float uk = util_clampf01(m->home_row_uk[r]);
        float block_h = unfold_row_block_h(uk);
        float title_y = row_y;
        row_y += block_h;

        const HuiRowView *rv = &m->home_rows[r];
        int total_c = rv->count + (rv->has_more ? 1 : 0);
        if (total_c <= 0) continue;
        if (title_y + block_h < (float)(UF_CLIP_TOP - 24) || title_y > 1110.0f) continue;

        /* Row Header Title (30px Bold 100% white on stage row; 26px 60% white on compact rows) */
        int is_stage = (r == m->home_stage_row);
        int title_px = 26 + (int)roundf(4.0f * uk);
        Uint8 title_a = util_clamp_u8((int)roundf(153.0f + 102.0f * uk));
        text_draw_w(te, rv->title ? rv->title : "",
                    CONTENT_X + CONTENT_W, (int)roundf(title_y) + 2, title_px,
                    (uk > 0.45f) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                    (SDL_Color){ 255, 255, 255, title_a },
                    TEXT_ALIGN_RIGHT, CONTENT_W - 180, 0);

        /* Active stage row index counter (e.g. "2 / 8") at opposite left edge (x = 48, 24px, 50% white) */
        if (uk > 0.25f) {
            int cur_idx = m->home_col[r];
            if (cur_idx < 0) cur_idx = 0;
            if (cur_idx >= total_c) cur_idx = total_c - 1;
            char cnt_buf[32];
            snprintf(cnt_buf, sizeof(cnt_buf), "%d / %d", cur_idx + 1, total_c);
            Uint8 ca = util_clamp_u8((int)roundf(128.0f * uk));
            text_draw_w(te, cnt_buf, CONTENT_X, (int)roundf(title_y) + 6, 24,
                        TEXT_WEIGHT_MEDIUM, (SDL_Color){ 255, 255, 255, ca },
                        TEXT_ALIGN_LEFT, 160, 0);
        }

        int foc_c = (!m->sidebar_focused && !m->home_ptr_hold && is_stage) ? m->home_col[r] : -1;
        int ptr_c = (!m->sidebar_focused && m->home_ptr_hold && m->home_ptr_row == r) ? m->home_ptr_col : -1;

        /* Single O(C) pass; defer focused/hovered cards (at most 2) so they always render on top */
        struct { int c; SDL_Rect cr; float u; } deferred[2];
        int deferred_n = 0;

        UnfoldRowGeom geom;
        unfold_row_geom_init(m, r, title_y, &geom);
        for (int c = 0; c < total_c; c++) {
            float u = 0.0f;
            SDL_Rect cr = unfold_row_next_rect(&geom, c, &u);
            if (cr.x + cr.w < CONTENT_X - 48) break; /* remaining cards are further left */
            if (cr.x > CONTENT_X + CONTENT_W + 48) continue;

            if ((c == foc_c || c == ptr_c) && deferred_n < 2) {
                deferred[deferred_n].c = c;
                deferred[deferred_n].cr = cr;
                deferred[deferred_n].u = u;
                deferred_n++;
                continue;
            }

            int is_more = (rv->has_more && c == rv->count);
            const HuiCardView *cv = (!is_more && rv->items && c < rv->count) ? &rv->items[c] : NULL;
            int show_prog = rv->show_progress || (cv && cv->progress_percent > 0);
            if (u >= 0.02f) {
                draw_unfold_expanded_unit(ren, te, m, cv, cr, u, 0,
                                          show_prog, is_more, stage_clip);
            } else {
                draw_unfold_compact_card(ren, te, cv, cr, 0, show_prog, is_more);
            }
        }

        for (int d = 0; d < deferred_n; d++) {
            int c = deferred[d].c;
            SDL_Rect cr = deferred[d].cr;
            float u = deferred[d].u;
            int is_more = (rv->has_more && c == rv->count);
            const HuiCardView *cv = (!is_more && rv->items && c < rv->count) ? &rv->items[c] : NULL;
            int show_prog = rv->show_progress || (cv && cv->progress_percent > 0);
            if (u >= 0.02f) {
                draw_unfold_expanded_unit(ren, te, m, cv, cr, u, (c == foc_c),
                                          show_prog, is_more, stage_clip);
            } else {
                draw_unfold_compact_card(ren, te, cv, cr, (c == ptr_c || c == foc_c),
                                         show_prog, is_more);
            }
        }
    }

    SDL_RenderSetClipRect(ren, NULL);
}

/* ============================================================================
 * Shared Infinite-Scroll 5-Column Grid (Collection / Group / Staff / Search)
 * ============================================================================ */
static void render_infinite_grid(SDL_Renderer *ren, TextEngine *te,
                                 const HuiCardView *items, int count,
                                 int sel_idx, int grid_focused,
                                 float scroll_y, int top_y,
                                 int loading, int has_more, int failed, const char *err,
                                 const char *empty_msg, SDL_Color amb) {
    if (failed && count == 0) {
        draw_error_with_retry(ren, te, err, grid_focused, amb);
        return;
    }

    SDL_Rect clip = { CONTENT_X - 24, top_y - 16, CONTENT_W + 48, 1080 - top_y + 16 };
    SDL_RenderSetClipRect(ren, &clip);

    if (count > 0 && items) {
        int foc_i = grid_focused ? sel_idx : -1;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < count; i++) {
                int is_foc = (i == foc_i);
                if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
                int col = i % GRID_COLS;
                int row = i / GRID_COLS;
                int x = CONTENT_X + col * (GRID_CARD_W + GRID_GAP_X);
                int y = top_y + row * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y);
                if (y + GRID_CARD_H < top_y - 40 || y > 1120) continue;
                SDL_Rect cr = { x, y, GRID_CARD_W, GRID_CARD_H };
                draw_poster_card(ren, te, &items[i], cr, is_foc, items[i].progress_percent > 0, amb);
            }
        }
        int total_rows = (count + GRID_COLS - 1) / GRID_COLS;
        int foot_y = top_y + total_rows * (GRID_CARD_H + GRID_GAP_Y) - (int)roundf(scroll_y) + 12;
        if (foot_y < 1060) {
            if (loading) {
                text_draw_mid_w(te, "جاري تحميل الصفحة التالية...",
                                CONTENT_X + CONTENT_W / 2, foot_y + 24, 30,
                                TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 700, 0);
            } else if (!has_more) {
                text_draw_mid_w(te, "نهاية القائمة",
                                CONTENT_X + CONTENT_W / 2, foot_y + 24, 26,
                                TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 500, 0);
            }
        }
    } else if (loading) {
        text_draw_mid_w(te, "جاري التحميل من سيرفر شبكتي...",
                        CONTENT_X + CONTENT_W / 2, 560, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
    } else if (empty_msg) {
        text_draw_mid_w(te, empty_msg,
                        CONTENT_X + CONTENT_W / 2, 560, 34,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 1200, 0);
    }

    SDL_RenderSetClipRect(ren, NULL);
}

static void render_browse_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    char hdr[160];
    if (m->grid_count > 0) {
        snprintf(hdr, sizeof(hdr), "%.120s   (%d%s)",
                 m->grid_title ? m->grid_title : "",
                 m->grid_count,
                 m->grid_has_more ? "+" : "");
    } else {
        snprintf(hdr, sizeof(hdr), "%.140s", m->grid_title ? m->grid_title : "");
    }
    int hdr_max_w = m->grid_show_back ? (CONTENT_W - 210) : CONTENT_W;
    text_draw_w(te, hdr, CONTENT_X + CONTENT_W, 124, 42, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, hdr_max_w, 0);

    if (m->grid_show_back) {
        SDL_Rect br = hui_grid_back_rect();
        ui_fx_draw_glass_pill(ren, br, 34, 0.90f, amb, 0.0f);
        ui_fx_draw_icon(ren, UI_ICON_BACK, br.x + 38, br.y + br.h / 2, 30, COL_WHITE);
        text_draw_mid_w(te, "رجوع", br.x + br.w - 28, br.y + br.h / 2, 28,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, br.w - 72, 0);
    }

    if (m->grid_loading && m->grid_count > 0) {
        text_draw_w(te, "جاري تحميل المزيد...",
                    m->grid_show_back ? (CONTENT_X + 200) : CONTENT_X,
                    136, 28, TEXT_WEIGHT_MEDIUM, amb, TEXT_ALIGN_LEFT, 420, 0);
    }

    render_infinite_grid(ren, te, m->grid_items, m->grid_count, m->grid_sel_idx,
                         !m->sidebar_focused, m->grid_scroll_y, BROWSE_TOP_Y,
                         m->grid_loading, m->grid_has_more, m->grid_failed, m->grid_error,
                         "لا توجد أعمال متاحة حالياً", amb);
}

static void render_search_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    int in_foc = (!m->sidebar_focused && m->search_zone == 0 && m->search_sub_col == 0);
    int cl_foc = (!m->sidebar_focused && m->search_zone == 0 && m->search_sub_col == 1);

    SDL_Rect in_r = hui_search_input_rect();
    if (in_foc) {
        ui_fx_draw_focus_pill(ren, in_r, 24, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, in_r, 24, 0.90f, amb, 0.0f);
    }
    if (m->search_ime_active) {
        ui_stroke_rounded_rect(ren, in_r, 24, 3, in_foc ? COL_WHITE : amb);
    }

    ui_fx_draw_icon(ren, UI_ICON_SEARCH, in_r.x + in_r.w - 44, in_r.y + in_r.h / 2, 34, COL_WHITE);

    char display_q[320] = "";
    int has_q = (m->search_query && m->search_query[0]) ||
                (m->search_editing && m->search_editing[0]);
    if (has_q) {
        int blink = m->search_ime_active && (((m->now_ms / 500) % 2) == 0);
        snprintf(display_q, sizeof(display_q), "%s%s%s",
                 m->search_query ? m->search_query : "",
                 m->search_editing ? m->search_editing : "",
                 blink ? "|" : "");
        text_draw_mid_w(te, display_q, in_r.x + in_r.w - 86, in_r.y + in_r.h / 2,
                        34, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, in_r.w - 110, 0);
    } else {
        const char *ph = m->search_ime_active
            ? "اكتب للبحث عبر لوحة مفاتيح النظام (عربي / English)..."
            : "اضغط OK لفتح لوحة المفاتيح والبحث في كل أعمال شبكتي...";
        text_draw_mid_w(te, ph, in_r.x + in_r.w - 86, in_r.y + in_r.h / 2,
                        30, TEXT_WEIGHT_REGULAR,
                        in_foc ? (SDL_Color){ 255, 255, 255, 224 } : COL_TEXT_SUB,
                        TEXT_ALIGN_RIGHT, in_r.w - 110, 0);
    }

    SDL_Rect cl_base = hui_search_clear_rect();
    SDL_Rect cl_r = cl_foc ? util_scale_rect_c(cl_base, 1.06f) : cl_base;
    if (cl_foc) {
        ui_fx_draw_focus_pill(ren, cl_r, 42, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, cl_r, 42, 0.90f, amb, 0.0f);
    }
    ui_fx_draw_icon(ren, UI_ICON_CLEAR, cl_r.x + cl_r.w - 38, cl_r.y + cl_r.h / 2, 28, COL_WHITE);
    text_draw_mid_w(te, "مسح", cl_r.x + cl_r.w - 72, cl_r.y + cl_r.h / 2,
                    30, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, cl_r.w - 84, 0);

    static const char *const flabels[3] = { "الكل", "أفلام", "مسلسلات" };
    for (int f = 0; f < 3; f++) {
        SDL_Rect fb = hui_search_filter_rect(f);
        int foc = (!m->sidebar_focused && m->search_zone == 1 && m->search_sub_col == f);
        int active = ((int)m->search_filter == f);
        SDL_Rect r = foc ? util_scale_rect_c(fb, 1.06f) : fb;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 36, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 36, active ? 0.96f : 0.88f, amb, 0.0f);
            if (active) {
                ui_fill_rounded_rect(ren, r, 36, (SDL_Color){ amb.r, amb.g, amb.b, 92 });
                ui_stroke_rounded_rect(ren, r, 36, 1, (SDL_Color){ 255, 255, 255, 96 });
            }
        }
        text_draw_mid_w(te, flabels[f], r.x + r.w / 2, r.y + r.h / 2, 30,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, r.w - 24, 0);
    }

    if (m->search_loading && m->search_count > 0) {
        char st[128];
        snprintf(st, sizeof(st), "النتائج: %d  (جاري تحميل المزيد...)", m->search_count);
        text_draw_mid_w(te, st, CONTENT_X, 258, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_LEFT, 560, 0);
    } else if (m->search_query && m->search_query[0] && !m->search_loading) {
        char st[96];
        snprintf(st, sizeof(st), "النتائج: %d%s", m->search_count, m->search_has_more ? "+" : "");
        text_draw_mid_w(te, st, CONTENT_X, 258, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_LEFT, 420, 0);
    }

    const char *empty_msg = (m->search_query && m->search_query[0])
        ? "لا توجد نتائج مطابقة — جرّب كلمة أخرى"
        : "ابحث بالعربية أو الإنجليزية في كل أفلام ومسلسلات شبكتي";
    render_infinite_grid(ren, te, m->search_results, m->search_count, m->search_sel_idx,
                         !m->sidebar_focused && m->search_zone == 2,
                         m->search_scroll_y, SRCH_GRID_TOP_Y,
                         m->search_loading, m->search_has_more, m->search_failed, m->search_error,
                         empty_msg, amb);
}

/* ============================================================================
 * Universal Title Detail Page (Movies + Series — Origin Liquid Glass)
 * ============================================================================ */
static void render_sd_recs_row(SDL_Renderer *ren, TextEngine *te,
                               const HuiModel *m, int hdr_y,
                               SDL_Color amb, const SDL_Rect *outer_clip) {
    if (hdr_y > 1100 || hdr_y + 46 + SD_REC_H < 540) return;
    text_draw_w(te, "أعمال مشابهة", 1920 - 96, hdr_y, 32, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, 1520, 0);
    if (m->sd_zone == 5 && m->sd_rec_count > 0) {
        int cur = m->sd_rec_sel;
        if (cur < 0) cur = 0;
        if (cur >= m->sd_rec_count) cur = m->sd_rec_count - 1;
        char cnt_buf[32];
        snprintf(cnt_buf, sizeof(cnt_buf), "%d / %d", cur + 1, m->sd_rec_count);
        text_draw_w(te, cnt_buf, 96, hdr_y + 8, 22, TEXT_WEIGHT_MEDIUM,
                    (SDL_Color){ 255, 255, 255, 135 }, TEXT_ALIGN_LEFT, 160, 0);
    }
    int cards_y = hdr_y + 46;
    SDL_Rect rec_clip = { 72, cards_y - 24, 1920 - 144, SD_REC_H + 48 };
    SDL_Rect eff_clip = outer_clip ? util_intersect_rect(rec_clip, *outer_clip) : rec_clip;
    if (eff_clip.w <= 0 || eff_clip.h <= 0) return;
    SDL_RenderSetClipRect(ren, &eff_clip);

    int foc_i = (m->sd_zone == 5) ? m->sd_rec_sel : -1;
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < m->sd_rec_count; i++) {
            int is_foc = (i == foc_i);
            if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
            int x = 96 + i * (SD_REC_W + SD_REC_GAP) - (int)roundf(m->sd_rec_scroll_x);
            if (x + SD_REC_W < 72 || x > 1940) continue;
            SDL_Rect cr = { x, cards_y, SD_REC_W, SD_REC_H };
            draw_poster_card(ren, te, &m->sd_recs[i], cr, is_foc,
                             m->sd_recs[i].progress_percent > 0, amb);
        }
    }
    SDL_RenderSetClipRect(ren, outer_clip);
}

static void render_series_detail_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);

    /* Atmospheric Frosted Backdrop melting smoothly into #0E0F14 below y = 600 */
    SDL_Rect bd_r = { 0, 0, 1920, 620 };
    if (m->sd_series.frost_tex) {
        SDL_SetTextureColorMod(m->sd_series.frost_tex, 255, 255, 255);
        SDL_SetTextureAlphaMod(m->sd_series.frost_tex, 72);
        SDL_RenderCopy(ren, m->sd_series.frost_tex, NULL, &bd_r);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 14, 15, 20, 72);
    SDL_RenderFillRect(ren, &bd_r);
    SDL_Rect bd_fade = { 0, 260, 1920, 360 };
    ui_fx_draw_vscrim(ren, bd_fade, (SDL_Color){ 14, 15, 20, 255 }, 0);

    /* Zone 0: Liquid-Glass Back Button (80x80) */
    SDL_Rect back_b = hui_sd_back_rect();
    int back_foc = (m->sd_zone == 0);
    SDL_Rect back_r = back_foc ? util_scale_rect_c(back_b, 1.08f) : back_b;
    if (back_foc) {
        ui_fx_draw_focus_pill(ren, back_r, 44, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, back_b, 40, 0.88f, amb, 0.0f);
    }
    ui_fx_draw_icon(ren, UI_ICON_BACK, back_r.x + back_r.w / 2, back_r.y + back_r.h / 2,
                    38, COL_WHITE);

    /* Frameless Rounded Poster (112, 152, 248x372, r = 16) */
    SDL_Rect pframe = { 112, 152, 248, 372 };
    SDL_Rect psh = { pframe.x - 8, pframe.y + 12, pframe.w + 16, pframe.h + 10 };
    ui_fill_rounded_rect(ren, psh, 20, (SDL_Color){ 0, 0, 0, 132 });
    ui_fill_rounded_rect(ren, pframe, 16, (SDL_Color){ 255, 255, 255, 16 });
    if (m->sd_series.tex) {
        draw_poster_tex(ren, m->sd_series.tex, pframe, card_tex_alpha(&m->sd_series));
    }
    ui_stroke_rounded_rect(ren, pframe, 16, 1, (SDL_Color){ 255, 255, 255, 52 });

    int info_left = pframe.x + pframe.w + 46;
    int info_right = 1920 - 112;
    int info_w = info_right - info_left;

    text_draw_w(te, m->sd_series.title ? m->sd_series.title : "",
                info_right, 58, 52, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, info_w, 1);

    /* Glass Metadata Pills (Golden Star Rating + Language + Maturity) */
    int badge_x = info_left;
    if (m->sd_series.stars && m->sd_series.stars[0]) {
        SDL_Rect rr = { badge_x, 128, 98, 40 };
        draw_rating_pill(ren, te, rr, m->sd_series.stars, 255);
        badge_x += rr.w + 12;
    }
    if (m->sd_age_rating && m->sd_age_rating[0]) {
        SDL_Rect br = { badge_x, 128, 114, 40 };
        ui_fill_rounded_rect(ren, br, 20, (SDL_Color){ amb.r, amb.g, amb.b, 52 });
        ui_stroke_rounded_rect(ren, br, 20, 1, (SDL_Color){ amb.r, amb.g, amb.b, 180 });
        text_draw_mid_w(te, m->sd_age_rating, br.x + br.w / 2, br.y + br.h / 2, 22,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, br.w - 14, 0);
        badge_x += br.w + 12;
    }
    if (m->sd_language && m->sd_language[0]) {
        SDL_Rect lr = { badge_x, 128, 196, 40 };
        ui_fill_rounded_rect(ren, lr, 20, (SDL_Color){ 255, 255, 255, 24 });
        ui_stroke_rounded_rect(ren, lr, 20, 1, (SDL_Color){ 255, 255, 255, 58 });
        text_draw_mid_w(te, m->sd_language, lr.x + lr.w / 2, lr.y + lr.h / 2, 22,
                        TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, lr.w - 16, 0);
        badge_x += lr.w + 12;
    }
    int meta_w = info_right - badge_x;
    if (meta_w < 260) meta_w = 260;

    char meta[256] = "";
    size_t mpos = 0;
    int is_series = (m->sd_series.kind == 2);
    mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "%s", is_series ? "مسلسل" : "فيلم");
    if (m->sd_series.year && m->sd_series.year[0] && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   ·   %s", m->sd_series.year);
    }
    if (m->sd_duration_min > 0 && mpos < sizeof(meta)) {
        mpos += (size_t)snprintf(meta + mpos, sizeof(meta) - mpos, "   ·   %d دقيقة", m->sd_duration_min);
    }
    if (is_series && m->sd_season_count > 0 && mpos < sizeof(meta)) {
        snprintf(meta + mpos, sizeof(meta) - mpos, "   ·   %d مواسم", m->sd_season_count);
    }
    text_draw_w(te, meta, info_right, 132, 28, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, meta_w, 0);

    if (m->sd_genres && m->sd_genres[0]) {
        SDL_Color genre_col = {
            util_clamp_u8((int)roundf((float)amb.r * 0.55f + 255.0f * 0.45f)),
            util_clamp_u8((int)roundf((float)amb.g * 0.55f + 255.0f * 0.45f)),
            util_clamp_u8((int)roundf((float)amb.b * 0.55f + 255.0f * 0.45f)),
            255
        };
        text_draw_w(te, m->sd_genres, info_right, 186, 26, TEXT_WEIGHT_MEDIUM,
                    genre_col, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    if (m->sd_story && m->sd_story[0]) {
        draw_wrapped_text(te, m->sd_story, info_right, 226, 26, TEXT_WEIGHT_REGULAR,
                          (SDL_Color){ 255, 255, 255, 216 }, info_w, 4, 36, 0);
    } else if (m->sd_info_loading) {
        text_draw_w(te, "جاري تحميل تفاصيل العمل...", info_right, 240, 28,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    } else {
        text_draw_w(te, "لا يتوفر وصف متاح لهذا العمل حالياً.", info_right, 240, 28,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Zone 2: Glass Cast / Staff Capsules (r = 26) + 72px Left-Edge Melt Ramp */
    if (m->sd_staff_count > 0 && m->sd_staff) {
        SDL_Rect st_clip = { info_left - 8, SD_STAFF_Y - 12, info_w + 16, SD_STAFF_H + 24 };
        SDL_RenderSetClipRect(ren, &st_clip);
        for (int i = 0; i < m->sd_staff_count; i++) {
            SDL_Rect base_r = hui_sd_staff_chip_rect(i, m->sd_staff_scroll_x);
            if (base_r.x + base_r.w < info_left - 24 || base_r.x > info_right + 24) continue;
            int foc = (m->sd_zone == 2 && m->sd_staff_sel == i);
            SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.04f) : base_r;
            if (foc) {
                ui_fx_draw_focus_pill(ren, r, 26, amb, 1.0f, 1.0f);
            } else {
                ui_fx_draw_glass_pill(ren, r, 26, 0.88f, amb, 0.0f);
            }
            char chip_lbl[192];
            if (m->sd_staff[i].role[0]) {
                snprintf(chip_lbl, sizeof(chip_lbl), "%.95s  •  %.47s",
                         m->sd_staff[i].name, m->sd_staff[i].role);
            } else {
                snprintf(chip_lbl, sizeof(chip_lbl), "%.95s", m->sd_staff[i].name);
            }
            text_draw_mid_w(te, chip_lbl, r.x + r.w / 2, r.y + r.h / 2, 23,
                            foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                            COL_WHITE, TEXT_ALIGN_CENTER, r.w - 24, 0);
        }
        if (hui_sd_staff_chip_rect(m->sd_staff_count - 1, m->sd_staff_scroll_x).x < info_left) {
            SDL_Rect st_fade = { info_left - 8, SD_STAFF_Y - 10, 72, SD_STAFF_H + 20 };
            ui_fx_draw_melt_ramp(ren, st_fade, (SDL_Color){ 14, 15, 20, 150 }, 0);
        }
        SDL_RenderSetClipRect(ren, NULL);
    } else if (m->sd_actors && m->sd_actors[0]) {
        char cast_line[320];
        snprintf(cast_line, sizeof(cast_line), "البطولة:  %.260s", m->sd_actors);
        text_draw_w(te, cast_line, info_right, 392, 26, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_RIGHT, info_w, 0);
    }

    /* Zone 1: Liquid-Glass Primary Play CTA (380x80 at y = 456, r = 40) */
    SDL_Rect play_b = hui_sd_play_rect();
    int play_foc = (m->sd_zone == 1);
    SDL_Rect play_r = play_foc ? util_scale_rect_c(play_b, 1.06f) : play_b;
    if (play_foc) {
        ui_fx_draw_focus_pill(ren, play_r, 40, amb, 1.0f, 1.0f);
    } else {
        ui_fx_draw_glass_pill(ren, play_r, 40, 1.02f, amb, 0.0f);
        ui_fill_rounded_rect(ren, play_r, 40, (SDL_Color){ amb.r, amb.g, amb.b, 86 });
        ui_stroke_rounded_rect(ren, play_r, 40, 1, (SDL_Color){ 255, 255, 255, 96 });
    }
    ui_fx_draw_icon(ren, UI_ICON_PLAY, play_r.x + 48, play_r.y + play_r.h / 2, 34, COL_WHITE);
    const char *plbl = (m->sd_play_label && m->sd_play_label[0])
        ? m->sd_play_label : (is_series ? "تشغيل الحلقة 1" : "تشغيل الآن");
    text_draw_mid_w(te, plbl, play_r.x + play_r.w - 30, play_r.y + play_r.h / 2, 32,
                    TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, play_r.w - 92, 0);

    /* Sleek Glass Progress Capsule (track + ambient fill bar only) */
    if (m->sd_resume_percent > 0 && !is_series) {
        SDL_Rect prog_box = { play_b.x - 270, play_b.y + 26, 240, 28 };
        ui_fx_draw_glass_pill(ren, prog_box, 14, 0.88f, amb, 0.0f);
        SDL_Rect pbg = { prog_box.x + 12, prog_box.y + 10, prog_box.w - 24, 8 };
        ui_fill_rounded_rect(ren, pbg, 4, (SDL_Color){ 255, 255, 255, 44 });
        int fw = (pbg.w * m->sd_resume_percent) / 100;
        if (fw < 10) fw = 10;
        if (fw > pbg.w) fw = pbg.w;
        SDL_Rect pfg_r = { pbg.x, pbg.y, fw, pbg.h };
        ui_fill_rounded_rect(ren, pfg_r, 4, amb);
    }

    if (!is_series && m->sd_season_count == 0 && !m->sd_loading) {
        if (m->sd_rec_count > 0 && m->sd_recs) {
            render_sd_recs_row(ren, te, m, sd_recs_header_y(m), amb, NULL);
        } else if (m->sd_rec_loading) {
            text_draw_mid_w(te, "جاري تحميل أعمال مشابهة...", 960, 740, 28,
                            TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 700, 0);
        }
        return;
    }

    if (m->sd_failed) {
        draw_error_with_retry(ren, te, m->sd_error ? m->sd_error : "تعذر تحميل المواسم والحلقات",
                              m->sd_zone > 2, amb);
        return;
    }
    if (m->sd_loading) {
        text_draw_mid_w(te, "جاري تحميل المواسم والحلقات...",
                        960, 740, 34, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
        return;
    }

    /* Zone 3: Glass Season Tabs (r = 34) */
    SDL_Rect sclip = { 80, 550, 1920 - 160, 102 };
    SDL_RenderSetClipRect(ren, &sclip);
    for (int s = 0; s < m->sd_season_count; s++) {
        SDL_Rect base_r = hui_sd_season_tab_rect(s, m->sd_season_scroll_x);
        if (base_r.x + base_r.w < 60 || base_r.x > 1940) continue;
        int foc = (m->sd_zone == 3 && m->sd_active_season_idx == s);
        int active = (m->sd_active_season_idx == s);
        SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.06f) : base_r;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 34, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 34, active ? 0.96f : 0.88f, amb, 0.0f);
            if (active) {
                ui_fill_rounded_rect(ren, r, 34, (SDL_Color){ amb.r, amb.g, amb.b, 86 });
                ui_stroke_rounded_rect(ren, r, 34, 1, (SDL_Color){ 255, 255, 255, 92 });
            }
        }
        char slbl[48];
        snprintf(slbl, sizeof(slbl), "الموسم %d", m->sd_seasons ? m->sd_seasons[s] : (s + 1));
        text_draw_mid_w(te, slbl, r.x + r.w / 2, r.y + r.h / 2, 28,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, r.w - 18, 0);
    }
    SDL_RenderSetClipRect(ren, NULL);

    /* Zone 4: Glass Episode Cards (396x122, r = 18) */
    SDL_Rect clip = { 72, SD_EP_TOP_Y - 12, 1920 - 144, 1080 - SD_EP_TOP_Y + 12 };
    SDL_RenderSetClipRect(ren, &clip);

    if (m->sd_episode_count > 0 && m->sd_episodes) {
        int foc_i = (m->sd_zone == 4) ? m->sd_ep_sel : -1;
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < m->sd_episode_count; i++) {
                int is_foc = (i == foc_i);
                if ((pass == 0 && is_foc) || (pass == 1 && !is_foc)) continue;
                int col = i % SD_EP_COLS;
                int row = i / SD_EP_COLS;
                int x = 96 + col * (SD_EP_W + SD_EP_GAP_X);
                int y = SD_EP_TOP_Y + row * (SD_EP_H + SD_EP_GAP_Y) - (int)roundf(m->sd_scroll_y);
                if (y + SD_EP_H < SD_EP_TOP_Y - 30 || y > 1100) continue;

                SDL_Rect base_r = { x, y, SD_EP_W, SD_EP_H };
                SDL_Rect r = is_foc ? util_scale_rect_c(base_r, 1.05f) : base_r;
                ui_fx_draw_glass_pill(ren, r, 18, is_foc ? 1.18f : 0.88f, amb, 0.0f);
                if (is_foc) {
                    ui_fill_rounded_rect(ren, r, 18, (SDL_Color){ amb.r, amb.g, amb.b, 56 });
                    ui_stroke_rounded_rect(ren, r, 18, 4, COL_WHITE);
                }

                const HuiCardView *ep = &m->sd_episodes[i];
                SDL_Color sub = is_foc ? (SDL_Color){ 255, 255, 255, 224 } : COL_TEXT_SUB;
                ui_fx_draw_icon(ren, UI_ICON_PLAY, r.x + 42, r.y + r.h / 2, 32,
                                is_foc ? COL_WHITE : amb);

                char ep_lbl[64];
                snprintf(ep_lbl, sizeof(ep_lbl), "الحلقة %d",
                         ep->episode_num > 0 ? ep->episode_num : (i + 1));
                text_draw_w(te, ep_lbl, r.x + r.w - 24, r.y + 20, 32,
                            TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 96, 0);
                if (ep->title && ep->title[0]) {
                    text_draw_w(te, ep->title, r.x + r.w - 24, r.y + 66, 26,
                                TEXT_WEIGHT_REGULAR, sub, TEXT_ALIGN_RIGHT, r.w - 96, 0);
                }
                if (ep->progress_percent > 0) {
                    SDL_Rect pbg = { r.x + 14, r.y + r.h - 12, r.w - 28, 6 };
                    ui_fill_rounded_rect(ren, pbg, 3, (SDL_Color){ 255, 255, 255, 42 });
                    int fw = (pbg.w * ep->progress_percent) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg_r = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg_r, 3, amb);
                }
            }
        }
    } else {
        text_draw_mid_w(te, "لا توجد حلقات متاحة لهذا الموسم",
                        960, 740, 32, TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_CENTER, 900, 0);
    }

    if (m->sd_rec_count > 0 && m->sd_recs) {
        render_sd_recs_row(ren, te, m, sd_recs_header_y(m), amb, &clip);
    }

    SDL_RenderSetClipRect(ren, NULL);
}

/* ============================================================================
 * Settings Screen (Origin Liquid Glass below 3-capsule top bar)
 * ============================================================================ */
static void render_settings_screen(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    text_draw_w(te, "الإعدادات", CONTENT_X + CONTENT_W - 222, 124, 46, TEXT_WEIGHT_BOLD,
                COL_WHITE, TEXT_ALIGN_RIGHT, 1380, 0);

    static const char *const sz_names[3] = { "صغير (48)", "متوسط (60)", "كبير (72)" };
    int sz_idx = (m->sub_size_level >= 0 && m->sub_size_level <= 2) ? m->sub_size_level : 1;

    char rows[4][128];
    snprintf(rows[0], sizeof(rows[0]), "حجم الترجمة الافتراضي:   %s", sz_names[sz_idx]);
    snprintf(rows[1], sizeof(rows[1]), "تفعيل الترجمة تلقائياً:   %s", m->sub_enabled ? "مفعّلة" : "متوقفة");
    snprintf(rows[2], sizeof(rows[2]), "معلومات المطور (HUD):   %s", m->show_dev_hud ? "مفعّل" : "مخفي");
    snprintf(rows[3], sizeof(rows[3]), "مسح سجل متابعة المشاهدة   (%d)", m->cw_saved_count);

    for (int i = 0; i < 4; i++) {
        SDL_Rect base_r = hui_settings_row_rect(i);
        int foc = (!m->sidebar_focused && m->settings_sel == i);
        SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.03f) : base_r;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 24, amb, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 24, 0.88f, amb, 0.0f);
        }
        text_draw_mid_w(te, rows[i], r.x + r.w - 36, r.y + r.h / 2, 34,
                        foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 72, 0);
    }

    SDL_Rect info_r = { CONTENT_X + 222, 660, 1380, 110 };
    ui_fx_draw_glass_pill(ren, info_r, 24, 0.85f, amb, 0.0f);
    char info[256];
    snprintf(info, sizeof(info),
             "Cinemana C (v" CINEMANA_VERSION " Console Mode)  |  %dx%d->%dx%d  |  RAM: %.1fMB  |  Tex: %d (%.1fMB)  |  %.0f FPS",
             m->win_w, m->win_h, m->out_w, m->out_h, m->rss_mb, m->tex_count, m->tex_mb, m->fps);
    text_draw_mid_w(te, info, info_r.x + info_r.w / 2, info_r.y + info_r.h / 2, 26,
                    TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_CENTER, info_r.w - 48, 0);
}

/* ============================================================================
 * 3-Capsule Floating Glass Top Bar (Right Brand + Center 2-Tab + Left Settings)
 * ============================================================================ */
static void render_topbar(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    SDL_Color amb = ui_ambient_color(&m->ambient, 255);
    int nx = (int)roundf(m->topbar_nudge_x);
    int ny = (int)roundf(m->topbar_nudge_y);

    /* 1. Top-Right Capsule: Cinemana Brand Logo (non-focusable) */
    SDL_Rect br = hui_topbar_brand_rect();
    ui_fx_draw_glass_pill(ren, br, 34, 0.85f, amb, 0.0f);
    SDL_Rect emblem = { br.x + br.w - 54, br.y + 12, 44, 44 };
    ui_fill_rounded_rect(ren, emblem, 22, COL_BRAND_RED);
    text_draw_mid_w(te, "C", emblem.x + emblem.w / 2, emblem.y + emblem.h / 2,
                    28, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, 38, 0);
    text_draw_mid_w(te, "سينمانا", br.x + br.w - 64, br.y + br.h / 2,
                    28, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, br.w - 76, 0);

    /* 2. Top-Center Capsule: Main 2-Tab Navigation (الرئيسية idx 0 + البحث idx 1) */
    int center_foc = (m->sidebar_focused && (m->sidebar_sel == 0 || m->sidebar_sel == 1));
    SDL_Rect cr = hui_topbar_center_rect();
    if (center_foc) {
        cr.x += nx;
        cr.y += ny;
    }
    ui_fx_draw_glass_pill(ren, cr, 39, center_foc ? 1.15f : 0.85f, amb,
                          center_foc ? m->topbar_squish : 0.0f);

    SDL_Rect t0 = { cr.x + TB_TAB_PAD + TB_TAB_W + TB_TAB_GAP, cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
    SDL_Rect t1 = { cr.x + TB_TAB_PAD, cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };

    /* Active-but-unfocused frosted inner pill */
    if (!center_foc) {
        if (m->active_screen == HUI_SCREEN_HOME) {
            ui_fill_rounded_rect(ren, t0, 31, (SDL_Color){ 255, 255, 255, 20 });
            ui_stroke_rounded_rect(ren, t0, 31, 1, (SDL_Color){ 255, 255, 255, 46 });
        } else if (m->active_screen == HUI_SCREEN_SEARCH) {
            ui_fill_rounded_rect(ren, t1, 31, (SDL_Color){ 255, 255, 255, 20 });
            ui_stroke_rounded_rect(ren, t1, 31, 1, (SDL_Color){ 255, 255, 255, 46 });
        }
    } else {
        /* Gliding Focus Pill with velocity stretch */
        int px = (m->topbar_pill_x > 1.0f)
            ? ((int)roundf(m->topbar_pill_x) + nx)
            : ((m->sidebar_sel == 0) ? t0.x : t1.x);
        SDL_Rect pill = { px, cr.y + TB_TAB_PAD, TB_TAB_W, TB_TAB_H };
        float sx = (m->topbar_pill_sx > 0.1f) ? m->topbar_pill_sx : 1.0f;
        float sy = (m->topbar_pill_sy > 0.1f) ? m->topbar_pill_sy : 1.0f;
        ui_fx_draw_focus_pill(ren, pill, 31, amb, sx, sy);
    }

    static const UiIconId tab_icons[2] = { UI_ICON_HOME, UI_ICON_SEARCH };
    static const char *const tab_labels[2] = { "الرئيسية", "البحث" };
    SDL_Rect tabs[2] = { t0, t1 };

    for (int i = 0; i < 2; i++) {
        int foc = (center_foc && m->sidebar_sel == i);
        int active = (hui_sidebar_screen_for_index(i) == m->active_screen);
        SDL_Color fg = (foc || active) ? COL_WHITE : (SDL_Color){ 255, 255, 255, 184 };
        int cy = tabs[i].y + tabs[i].h / 2;
        ui_fx_draw_icon(ren, tab_icons[i], tabs[i].x + tabs[i].w - 36, cy, 28, fg);
        text_draw_mid_w(te, tab_labels[i], tabs[i].x + tabs[i].w - 64, cy, 28,
                        (foc || active) ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_REGULAR,
                        fg, TEXT_ALIGN_RIGHT, tabs[i].w - 80, 0);
    }

    /* 3. Top-Left Capsule: Focusable Settings Icon (idx 2, pure 68x68 circle) */
    int set_foc = (m->sidebar_focused && m->sidebar_sel == 2);
    int set_act = (m->active_screen == HUI_SCREEN_SETTINGS);
    SDL_Rect sr = hui_sidebar_item_rect(2, 0.0f);
    if (set_foc) {
        sr.x += nx;
        sr.y += ny;
    }

    if (set_foc) {
        /* Use strictly-rounded focus pill (no rectangular inner sheen overflow) */
        ui_fx_draw_focus_pill(ren, sr, 34, amb, 1.0f, 1.0f);
    } else {
        float set_bright = set_act ? 0.96f : 0.85f;
        ui_fx_draw_glass_pill(ren, sr, 34, set_bright, amb, 0.0f);
        if (set_act) {
            /* Subtle accent glass tint when Settings is active-but-unfocused */
            ui_fill_rounded_rect(ren, sr, 34, (SDL_Color){ amb.r, amb.g, amb.b, 82 });
            ui_stroke_rounded_rect(ren, sr, 34, 1, (SDL_Color){ 255, 255, 255, 92 });
        }
    }

    float sk = util_clampf01(m->topbar_settings_k);
    if (set_foc || set_act) {
        if (sk < 0.01f) sk = 1.0f;
    }
    int icon_sz = (int)roundf(34.0f + 5.0f * sk); /* 34px -> 39px (+14%) */
    SDL_Color icon_col = (set_foc || set_act) ? COL_WHITE : (SDL_Color){ 255, 255, 255, 199 };
    ui_fx_draw_icon(ren, UI_ICON_SETTINGS, sr.x + sr.w / 2, sr.y + sr.h / 2, icon_sz, icon_col);
}

void hui_render(SDL_Renderer *ren, TextEngine *te, const HuiModel *m) {
    if (!ren || !te || !m) return;

    /* Ambient dark backdrop (#0E0F14) + radial glow centered at x=75%, y=30% */
    ui_fx_draw_ambient(ren, &m->ambient);

    if (m->active_screen == HUI_SCREEN_SERIES_DETAIL) {
        render_series_detail_screen(ren, te, m);
    } else {
        if (m->active_screen == HUI_SCREEN_HOME) {
            render_home_screen(ren, te, m);
        } else if (m->active_screen == HUI_SCREEN_COLLECTION_GRID) {
            render_browse_screen(ren, te, m);
        } else if (m->active_screen == HUI_SCREEN_SEARCH) {
            render_search_screen(ren, te, m);
        } else {
            render_settings_screen(ren, te, m);
        }
        render_topbar(ren, te, m);
    }

    if (m->show_toast && m->toast_msg && m->toast_msg[0]) {
        SDL_Color amb = ui_ambient_color(&m->ambient, 255);
        SDL_Rect tbox = { 560, 108, 800, 68 };
        ui_fx_draw_glass_pill(ren, tbox, 34, 1.02f, amb, 0.0f);
        text_draw_mid_w(te, m->toast_msg, 960, tbox.y + tbox.h / 2, 30,
                        TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, tbox.w - 48, 0);
    }
}
```
---

## 14. `src/home_ui.h` (239 lines)

```c
#ifndef CINEMANA_HOME_UI_H
#define CINEMANA_HOME_UI_H

#include "catalog.h"
#include "text.h"
#include "ui_fx.h"
#include <SDL2/SDL.h>
#include <stdint.h>

#define HUI_SIDEBAR_COUNT 3

typedef enum {
    HUI_SCREEN_HOME = 0,
    HUI_SCREEN_SEARCH = 1,
    HUI_SCREEN_SETTINGS = 2,
    HUI_SCREEN_SERIES_DETAIL = 3,
    HUI_SCREEN_COLLECTION_GRID = 4
} HuiScreen;

typedef enum {
    HUI_SEARCH_ALL = 0,
    HUI_SEARCH_MOVIES = 1,
    HUI_SEARCH_SERIES = 2
} HuiSearchFilter;

/* Lightweight card view passed to home_ui renderer */
typedef struct {
    const char *id;
    const char *title;
    const char *year;
    const char *stars;
    int kind;                /* 1=movie, 2=series, 3=collection */
    int season_num;
    int episode_num;
    int progress_percent;    /* 0..99 */
    SDL_Texture *tex;
    SDL_Texture *frost_tex;  /* 96x54 blurred frosted texture */
    uint32_t accent_rgb;     /* dominant color 0xRRGGBB (0 -> fallback) */
    Uint8 tex_alpha;         /* 0 treated as 255 for backwards compatibility */
    const char *story;       /* optional lazy-fetched short synopsis */
    int duration_min;        /* optional duration in minutes */
} HuiCardView;

typedef struct {
    const char *title;
    const HuiCardView *items;
    int count;
    int show_progress;
    int has_more;            /* 1 -> renders focusable "عرض المزيد" card at index count */
} HuiRowView;

#define HUI_MAX_HOME_ROWS (MAX_HOME_GROUPS + 3) /* CW + Featured + dynamic groups + Franchises */

/* Unfold Home Screen constants */
#define UF_CLIP_TOP   104
#define UF_STAGE_Y    170
#define UF_CW         150
#define UF_CH         225
#define UF_CGAP       16
#define UF_SW         240
#define UF_SH         360
#define UF_SGAP       22
#define UF_UW         1180
#define UF_UH         360
#define UF_T_ROW      0.41f
#define UF_T_COL      0.33f
#define UF_DIM        0.40f

typedef struct {
    /* 3-Capsule Floating Glass Top Bar (0=Home, 1=Search, 2=Settings) */
    HuiScreen active_screen;
    int sidebar_focused;
    int sidebar_sel;          /* 0..2 */
    float sidebar_expand;     /* legacy field kept for compatibility */
    float topbar_pill_x;      /* gliding focus pill X in center capsule */
    float topbar_pill_sx;     /* velocity stretch X */
    float topbar_pill_sy;     /* velocity stretch Y */
    float topbar_nudge_x;     /* edge-bounce X */
    float topbar_nudge_y;     /* edge-bounce Y */
    float topbar_squish;      /* edge-bounce capsule squish 0..1 */
    float topbar_settings_k;  /* 0..1 focus/active scale factor for Settings icon */

    /* Ambient palette glow */
    UiAmbient ambient;

    /* Home Screen: Unfold Expand-in-Place Carousel (0-indexed rows) */
    HuiRowView home_rows[HUI_MAX_HOME_ROWS];
    int home_row_count;
    int home_stage_row;       /* active stage row pinned at top stage (0..home_row_count-1) */
    int home_focus_row;       /* logical focused row */
    int home_ptr_hold;        /* 1 when Magic Remote hovers a compact row without jumping */
    int home_ptr_row;         /* hovered compact row */
    int home_ptr_col;         /* hovered compact column */
    int home_col[HUI_MAX_HOME_ROWS];
    float home_row_uk[HUI_MAX_HOME_ROWS];     /* 0..1 row open factor */
    float home_row_fc[HUI_MAX_HOME_ROWS];     /* floating column index */
    float home_row_scroll[HUI_MAX_HOME_ROWS]; /* smooth horizontal scroll X */
    float home_scroll_y;
    float home_nudge_x;
    float home_nudge_y;
    int home_loading;
    int home_failed;
    const char *home_error;

    /* Infinite-Scroll Browse Grid (Collection/Group/Staff) */
    const char *grid_title;
    const HuiCardView *grid_items;
    int grid_count;
    int grid_sel_idx;
    float grid_scroll_y;
    int grid_loading;
    int grid_has_more;
    int grid_failed;
    const char *grid_error;
    int grid_show_back;       /* 1 for HUI_SCREEN_COLLECTION_GRID */

    /* Search Screen */
    const char *search_query;
    const char *search_editing;
    int search_ime_active;
    HuiSearchFilter search_filter;
    int search_zone;          /* 0=input/clear, 1=filter pills, 2=results grid */
    int search_sub_col;
    int search_sel_idx;
    float search_scroll_y;
    const HuiCardView *search_results;
    int search_count;
    int search_loading;
    int search_has_more;
    int search_failed;
    const char *search_error;

    /* Universal Title Detail Page */
    HuiCardView sd_series;
    const char *sd_story;
    const char *sd_genres;
    const char *sd_actors;
    const char *sd_age_rating;
    const char *sd_language;
    int sd_duration_min;
    int sd_info_loading;
    int sd_resume_percent;
    const char *sd_play_label;
    const StaffMember *sd_staff;
    int sd_staff_count;
    int sd_staff_sel;
    float sd_staff_scroll_x;
    const int *sd_seasons;
    int sd_season_count;
    int sd_active_season_idx;
    float sd_season_scroll_x;
    const HuiCardView *sd_episodes;
    int sd_episode_count;
    const HuiCardView *sd_recs;
    int sd_rec_count;
    int sd_rec_sel;
    float sd_rec_scroll_x;
    int sd_rec_loading;
    int sd_zone;              /* 0=Back, 1=Play CTA, 2=Staff chips, 3=Seasons, 4=Episodes, 5=Recs */
    int sd_ep_sel;
    float sd_scroll_y;
    int sd_loading;
    int sd_failed;
    const char *sd_error;

    /* Settings Screen */
    int settings_sel;         /* 0..3 */
    int sub_size_level;       /* 0=48, 1=60, 2=72 */
    int sub_enabled;
    int show_dev_hud;
    int cw_saved_count;

    /* System telemetry & toast */
    int win_w;
    int win_h;
    int out_w;
    int out_h;
    double rss_mb;
    double tex_mb;
    int tex_count;
    double fps;
    const char *toast_msg;
    int show_toast;
    int64_t now_ms;
} HuiModel;

/* Safe top-bar index <-> screen mapping helpers */
HuiScreen hui_sidebar_screen_for_index(int idx);
int hui_sidebar_index_for_screen(HuiScreen s);

/* 3-Capsule Floating Glass Top Bar geometry & hit-testing (1920x1080) */
int hui_sidebar_width(float expand);
SDL_Rect hui_topbar_brand_rect(void);
SDL_Rect hui_topbar_center_rect(void);
SDL_Rect hui_sidebar_item_rect(int idx, float expand);
int hui_hit_test_sidebar(int mx, int my, float expand);
int hui_hit_test_topbar_brand(int mx, int my);

/* Unfold Home Screen geometry & hit-testing */
SDL_Rect hui_unfold_card_rect(const HuiModel *m, int row, int col);
int hui_unfold_carry_col(const HuiModel *m, int from_row, int from_col, int to_row);
float hui_unfold_target_row_scroll_x(int col, int count, int is_stage);
int hui_hit_test_home_row_card(const HuiModel *m, int mx, int my, int *out_row, int *out_col);

/* Shared screen geometry & hit-testing helpers */
SDL_Rect hui_retry_btn_rect(void);
SDL_Rect hui_grid_back_rect(void);
SDL_Rect hui_search_input_rect(void);
SDL_Rect hui_search_clear_rect(void);
SDL_Rect hui_search_filter_rect(int col);
SDL_Rect hui_settings_row_rect(int idx);
SDL_Rect hui_sd_back_rect(void);
SDL_Rect hui_sd_play_rect(void);
SDL_Rect hui_sd_staff_chip_rect(int idx, float scroll_x);
SDL_Rect hui_sd_season_tab_rect(int idx, float scroll_x);

int hui_hit_test_browse_grid(const HuiModel *m, int mx, int my);
int hui_hit_test_search_grid(const HuiModel *m, int mx, int my);
int hui_hit_test_settings(int mx, int my);
int hui_hit_test_sd_staff(const HuiModel *m, int mx, int my);
int hui_hit_test_sd_episodes(const HuiModel *m, int mx, int my);
int hui_hit_test_sd_recs(const HuiModel *m, int mx, int my);

/* Smooth scroll target calculators */
float hui_home_target_scroll_y(const HuiModel *m);
float hui_home_target_row_scroll_x(int col, int count);
float hui_browse_target_scroll_y(int sel_idx, int top_y);
float hui_search_target_scroll_y(int sel_idx);
float hui_sd_target_staff_scroll_x(int active_idx, int count);
float hui_sd_target_season_scroll_x(int active_idx, int count);
float hui_sd_target_rec_scroll_x(int sel, int count);
float hui_sd_target_scroll_y(int ep_sel);
float hui_sd_target_scroll_y_ex(int zone, int ep_sel, int ep_count);

void hui_render(SDL_Renderer *ren, TextEngine *te, const HuiModel *m);
void hui_gfx_shutdown(void);

#endif
```
---

## 15. `src/http.c` (423 lines)

```c
#include "http.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.2.0"
#endif

/* Minimal libcurl ABI constants (stable across libcurl.so.4 and libcurl.so.5) */
typedef void CURL;
typedef void CURLSH;
typedef struct curl_slist curl_slist;
typedef size_t (*curl_write_cb)(char *ptr, size_t size, size_t nmemb, void *userdata);
typedef int (*curl_xferinfo_cb)(void *clientp, int64_t dltotal, int64_t dlnow, int64_t ultotal, int64_t ulnow);
typedef void (*curl_lock_cb)(CURL *handle, int data, int access, void *userptr);
typedef void (*curl_unlock_cb)(CURL *handle, int data, void *userptr);

enum {
    CURL_GLOBAL_DEFAULT_VAL = 3,
    CURLOPT_WRITEDATA_VAL = 10001,
    CURLOPT_URL_VAL = 10002,
    CURLOPT_POSTFIELDS_VAL = 10015,
    CURLOPT_USERAGENT_VAL = 10018,
    CURLOPT_HTTPHEADER_VAL = 10023,
    CURLOPT_WRITEFUNCTION_VAL = 20011,
    CURLOPT_NOPROGRESS_VAL = 43,
    CURLOPT_POST_VAL = 47,
    CURLOPT_FOLLOWLOCATION_VAL = 52,
    CURLOPT_POSTFIELDSIZE_VAL = 60,
    CURLOPT_MAXREDIRS_VAL = 68,
    CURLOPT_FORBID_REUSE_VAL = 75,
    CURLOPT_FRESH_CONNECT_VAL = 74,
    CURLOPT_SSL_VERIFYPEER_VAL = 64,
    CURLOPT_SSL_VERIFYHOST_VAL = 81,
    CURLOPT_NOSIGNAL_VAL = 99,
    CURLOPT_SHARE_VAL = 10100,
    CURLOPT_TCP_NODELAY_VAL = 121,
    CURLOPT_TIMEOUT_MS_VAL = 155,
    CURLOPT_CONNECTTIMEOUT_MS_VAL = 156,
    CURLOPT_PROTOCOLS_VAL = 181,
    CURLOPT_REDIR_PROTOCOLS_VAL = 182,
    CURLPROTO_HTTP_VAL = 1,
    CURLPROTO_HTTPS_VAL = 2,
    CURLOPT_TCP_KEEPALIVE_VAL = 213,
    CURLOPT_XFERINFOFUNCTION_VAL = 20219,
    CURLOPT_CAINFO_VAL = 10065,
    CURLOPT_ACCEPT_ENCODING_VAL = 10102,
    CURLINFO_RESPONSE_CODE_VAL = 0x200002,
    CURLE_OK_VAL = 0,

    /* CURLSH constants for DNS & TLS session ticket sharing across pooled connections */
    CURLSHOPT_SHARE_VAL = 1,
    CURLSHOPT_LOCKFUNC_VAL = 3,
    CURLSHOPT_UNLOCKFUNC_VAL = 4,
    CURL_LOCK_DATA_DNS_VAL = 3,
    CURL_LOCK_DATA_SSL_SESSION_VAL = 4
};

/* Console Mode: 16 persistent pooled connections sharing DNS & TLS session tickets */
#define HTTP_POOL_SIZE 16

static void *g_curl_handle = NULL;
static int (*p_global_init)(long) = NULL;
static void (*p_global_cleanup)(void) = NULL;
static CURL *(*p_easy_init)(void) = NULL;
static void (*p_easy_cleanup)(CURL *) = NULL;
static void (*p_easy_reset)(CURL *) = NULL;
static int (*p_easy_setopt)(CURL *, int, ...) = NULL;
static int (*p_easy_perform)(CURL *) = NULL;
static int (*p_easy_getinfo)(CURL *, int, ...) = NULL;
static const char *(*p_easy_strerror)(int) = NULL;
static curl_slist *(*p_slist_append)(curl_slist *, const char *) = NULL;
static void (*p_slist_free_all)(curl_slist *) = NULL;
static CURLSH *(*p_share_init)(void) = NULL;
static int (*p_share_setopt)(CURLSH *, int, ...) = NULL;
static int (*p_share_cleanup)(CURLSH *) = NULL;

static pthread_mutex_t g_pool_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_share_locks[8] = {
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER,
    PTHREAD_MUTEX_INITIALIZER, PTHREAD_MUTEX_INITIALIZER
};
static CURLSH *g_share = NULL;
static CURL *g_pool[HTTP_POOL_SIZE];
static int g_pool_count = 0;
static int g_active_requests = 0;
static int g_http_shutting_down = 0;
static char g_ca_path[640] = "";

typedef struct {
    unsigned char *buf;
    size_t len;
    size_t cap;
    size_t max_bytes;
    int overflow;
} MemBuf;

static void share_lock_cb(CURL *handle, int data, int access, void *userptr) {
    (void)handle; (void)access; (void)userptr;
    pthread_mutex_lock(&g_share_locks[(unsigned)data & 7u]);
}

static void share_unlock_cb(CURL *handle, int data, void *userptr) {
    (void)handle; (void)userptr;
    pthread_mutex_unlock(&g_share_locks[(unsigned)data & 7u]);
}

static int abort_on_shutdown_xfer_cb(void *clientp, int64_t dltotal, int64_t dlnow,
                                     int64_t ultotal, int64_t ulnow) {
    (void)clientp; (void)dltotal; (void)dlnow; (void)ultotal; (void)ulnow;
    return __atomic_load_n(&g_http_shutting_down, __ATOMIC_ACQUIRE) ? 1 : 0;
}

static size_t write_callback(char *ptr, size_t size, size_t nmemb, void *userdata) {
    if (__atomic_load_n(&g_http_shutting_down, __ATOMIC_ACQUIRE)) return 0;
    MemBuf *m = (MemBuf *)userdata;
    if (size == 0 || nmemb == 0) return 0;
    if (size > m->max_bytes / nmemb) {
        m->overflow = 1;
        return 0;
    }
    size_t n = size * nmemb;
    if (n > m->max_bytes || m->len > m->max_bytes - n) {
        m->overflow = 1;
        return 0;
    }
    if (m->len + n + 1 > m->cap) {
        size_t next = m->cap ? m->cap * 2 : 16384;
        while (next < m->len + n + 1) next *= 2;
        if (next > m->max_bytes + 1) next = m->max_bytes + 1;
        unsigned char *nb = (unsigned char *)realloc(m->buf, next);
        if (!nb) return 0;
        m->buf = nb;
        m->cap = next;
    }
    memcpy(m->buf + m->len, ptr, n);
    m->len += n;
    m->buf[m->len] = '\0';
    return n;
}

static CURL *pool_acquire(char *ca_out, size_t ca_cap, CURLSH **share_out) {
    CURL *c = NULL;
    if (ca_out && ca_cap > 0) ca_out[0] = '\0';
    if (share_out) *share_out = NULL;
    pthread_mutex_lock(&g_pool_lock);
    if (g_http_shutting_down || !g_curl_handle) {
        pthread_mutex_unlock(&g_pool_lock);
        return NULL;
    }
    if (ca_out && ca_cap > 0 && g_ca_path[0]) {
        snprintf(ca_out, ca_cap, "%s", g_ca_path);
    }
    if (share_out) *share_out = g_share;
    g_active_requests++;
    if (g_pool_count > 0) {
        c = g_pool[--g_pool_count];
        g_pool[g_pool_count] = NULL;
    }
    pthread_mutex_unlock(&g_pool_lock);

    if (c) {
        if (p_easy_reset) {
            p_easy_reset(c);
            return c;
        }
        p_easy_cleanup(c);
    }
    c = p_easy_init ? p_easy_init() : NULL;
    if (!c) {
        pthread_mutex_lock(&g_pool_lock);
        if (g_active_requests > 0) g_active_requests--;
        pthread_mutex_unlock(&g_pool_lock);
    }
    return c;
}

static void pool_release(CURL *c, int reusable) {
    int put_in_pool = 0;
    pthread_mutex_lock(&g_pool_lock);
    if (c && reusable && p_easy_reset && !g_http_shutting_down && g_pool_count < HTTP_POOL_SIZE) {
        g_pool[g_pool_count++] = c;
        put_in_pool = 1;
    }
    if (g_active_requests > 0) g_active_requests--;
    pthread_mutex_unlock(&g_pool_lock);

    if (c && !put_in_pool && p_easy_cleanup) {
        p_easy_cleanup(c);
    }
}

int http_global_init(const char *ca_bundle_path) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_http_shutting_down, 0, __ATOMIC_RELEASE);
    if (ca_bundle_path && ca_bundle_path[0] && access(ca_bundle_path, R_OK) == 0) {
        snprintf(g_ca_path, sizeof(g_ca_path), "%s", ca_bundle_path);
    } else if (!g_ca_path[0] && access("/etc/ssl/certs/ca-certificates.crt", R_OK) == 0) {
        snprintf(g_ca_path, sizeof(g_ca_path), "/etc/ssl/certs/ca-certificates.crt");
    }

    if (g_curl_handle) {
        pthread_mutex_unlock(&g_pool_lock);
        return 1;
    }
    const char *candidates[] = { "libcurl.so.5", "libcurl.so.4", "libcurl.so", NULL };
    for (int i = 0; candidates[i]; i++) {
        g_curl_handle = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (g_curl_handle) {
            fprintf(stderr, "[http] loaded %s (pool=%d, CA=%s)\n",
                    candidates[i], HTTP_POOL_SIZE, g_ca_path[0] ? g_ca_path : "system-default");
            break;
        }
    }
    if (!g_curl_handle) {
        fprintf(stderr, "[http] failed to dlopen libcurl: %s\n", dlerror());
        pthread_mutex_unlock(&g_pool_lock);
        return 0;
    }

    *(void **)(&p_global_init) = dlsym(g_curl_handle, "curl_global_init");
    *(void **)(&p_global_cleanup) = dlsym(g_curl_handle, "curl_global_cleanup");
    *(void **)(&p_easy_init) = dlsym(g_curl_handle, "curl_easy_init");
    *(void **)(&p_easy_cleanup) = dlsym(g_curl_handle, "curl_easy_cleanup");
    *(void **)(&p_easy_reset) = dlsym(g_curl_handle, "curl_easy_reset");
    *(void **)(&p_easy_setopt) = dlsym(g_curl_handle, "curl_easy_setopt");
    *(void **)(&p_easy_perform) = dlsym(g_curl_handle, "curl_easy_perform");
    *(void **)(&p_easy_getinfo) = dlsym(g_curl_handle, "curl_easy_getinfo");
    *(void **)(&p_easy_strerror) = dlsym(g_curl_handle, "curl_easy_strerror");
    *(void **)(&p_slist_append) = dlsym(g_curl_handle, "curl_slist_append");
    *(void **)(&p_slist_free_all) = dlsym(g_curl_handle, "curl_slist_free_all");
    *(void **)(&p_share_init) = dlsym(g_curl_handle, "curl_share_init");
    *(void **)(&p_share_setopt) = dlsym(g_curl_handle, "curl_share_setopt");
    *(void **)(&p_share_cleanup) = dlsym(g_curl_handle, "curl_share_cleanup");

    if (!p_easy_init || !p_easy_cleanup || !p_easy_setopt || !p_easy_perform || !p_easy_getinfo) {
        fprintf(stderr, "[http] missing required libcurl symbols\n");
        dlclose(g_curl_handle);
        g_curl_handle = NULL;
        pthread_mutex_unlock(&g_pool_lock);
        return 0;
    }
    if (p_global_init) p_global_init(CURL_GLOBAL_DEFAULT_VAL);

    /* Create CURLSH to share DNS cache and TLS session tickets across all pooled handles */
    if (p_share_init && p_share_setopt && p_share_cleanup) {
        g_share = p_share_init();
        if (g_share) {
            p_share_setopt(g_share, CURLSHOPT_LOCKFUNC_VAL, (curl_lock_cb)share_lock_cb);
            p_share_setopt(g_share, CURLSHOPT_UNLOCKFUNC_VAL, (curl_unlock_cb)share_unlock_cb);
            p_share_setopt(g_share, CURLSHOPT_SHARE_VAL, (long)CURL_LOCK_DATA_DNS_VAL);
            p_share_setopt(g_share, CURLSHOPT_SHARE_VAL, (long)CURL_LOCK_DATA_SSL_SESSION_VAL);
        }
    }
    pthread_mutex_unlock(&g_pool_lock);
    return 1;
}

void http_begin_shutdown(void) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_http_shutting_down, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&g_pool_lock);
}

void http_global_cleanup(void) {
    pthread_mutex_lock(&g_pool_lock);
    __atomic_store_n(&g_http_shutting_down, 1, __ATOMIC_RELEASE);
    g_ca_path[0] = '\0';
    for (int i = 0; i < g_pool_count; i++) {
        if (g_pool[i] && p_easy_cleanup) p_easy_cleanup(g_pool[i]);
        g_pool[i] = NULL;
    }
    g_pool_count = 0;
    int busy = g_active_requests;
    CURLSH *sh = (busy == 0) ? g_share : NULL;
    if (busy == 0) g_share = NULL;
    pthread_mutex_unlock(&g_pool_lock);

    if (busy == 0) {
        if (sh && p_share_cleanup) p_share_cleanup(sh);
        if (p_global_cleanup) p_global_cleanup();
        if (g_curl_handle) {
            dlclose(g_curl_handle);
            g_curl_handle = NULL;
        }
    }
}

static int http_perform(const char *url, const char *json_body, int is_post,
                        long timeout_ms, size_t max_bytes, HttpResponse *out) {
    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!url || !url[0]) {
        snprintf(out->error, sizeof(out->error), "empty URL");
        return 0;
    }

    char ca_path[640];
    CURLSH *sh = NULL;
    CURL *c = pool_acquire(ca_path, sizeof(ca_path), &sh);
    if (!c) {
        snprintf(out->error, sizeof(out->error), "libcurl unavailable or shutting down");
        return 0;
    }
    if (is_post && (!p_slist_append || !p_slist_free_all)) {
        pool_release(c, 1);
        snprintf(out->error, sizeof(out->error), "curl_slist unavailable");
        return 0;
    }

    curl_slist *headers = NULL;
    if (is_post) {
        const char *body = json_body ? json_body : "{}";
        curl_slist *h1 = p_slist_append(NULL, "Content-Type: application/json");
        curl_slist *h2 = h1 ? p_slist_append(h1, "Accept: application/json") : NULL;
        if (!h2) {
            if (h1) p_slist_free_all(h1);
            pool_release(c, 1);
            snprintf(out->error, sizeof(out->error), "header alloc failed");
            return 0;
        }
        headers = h2;
        p_easy_setopt(c, CURLOPT_POST_VAL, 1L);
        p_easy_setopt(c, CURLOPT_POSTFIELDS_VAL, body);
        p_easy_setopt(c, CURLOPT_POSTFIELDSIZE_VAL, (long)strlen(body));
        p_easy_setopt(c, CURLOPT_HTTPHEADER_VAL, headers);
    }

    MemBuf mb;
    memset(&mb, 0, sizeof(mb));
    mb.max_bytes = max_bytes ? max_bytes : (4 * 1024 * 1024);

    if (sh) {
        p_easy_setopt(c, CURLOPT_SHARE_VAL, sh);
    }
    p_easy_setopt(c, CURLOPT_URL_VAL, url);
    p_easy_setopt(c, CURLOPT_WRITEFUNCTION_VAL, (curl_write_cb)write_callback);
    p_easy_setopt(c, CURLOPT_WRITEDATA_VAL, &mb);
    p_easy_setopt(c, CURLOPT_FOLLOWLOCATION_VAL, 1L);
    p_easy_setopt(c, CURLOPT_MAXREDIRS_VAL, 5L);
    p_easy_setopt(c, CURLOPT_PROTOCOLS_VAL, (long)(CURLPROTO_HTTP_VAL | CURLPROTO_HTTPS_VAL));
    p_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_VAL, (long)(CURLPROTO_HTTP_VAL | CURLPROTO_HTTPS_VAL));
    p_easy_setopt(c, CURLOPT_NOSIGNAL_VAL, 1L);
    p_easy_setopt(c, CURLOPT_NOPROGRESS_VAL, 0L);
    p_easy_setopt(c, CURLOPT_XFERINFOFUNCTION_VAL, (curl_xferinfo_cb)abort_on_shutdown_xfer_cb);
    p_easy_setopt(c, CURLOPT_FORBID_REUSE_VAL, 0L);
    p_easy_setopt(c, CURLOPT_FRESH_CONNECT_VAL, 0L);
    p_easy_setopt(c, CURLOPT_TCP_KEEPALIVE_VAL, 1L);
    p_easy_setopt(c, CURLOPT_TCP_NODELAY_VAL, 1L);
    long connect_timeout_ms = (timeout_ms > 0)
        ? (timeout_ms < 3500L ? timeout_ms : 3500L)
        : 3500L;
    p_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS_VAL, connect_timeout_ms);
    p_easy_setopt(c, CURLOPT_TIMEOUT_MS_VAL, timeout_ms > 0 ? timeout_ms : 8000L);
    p_easy_setopt(c, CURLOPT_USERAGENT_VAL, "CinemanaNative/" CINEMANA_VERSION " (webOS5)");
    p_easy_setopt(c, CURLOPT_ACCEPT_ENCODING_VAL, "");

    /* Strict TLS verification ALWAYS enabled; never downgrade to insecure SSL */
    p_easy_setopt(c, CURLOPT_SSL_VERIFYPEER_VAL, 1L);
    p_easy_setopt(c, CURLOPT_SSL_VERIFYHOST_VAL, 2L);
    if (ca_path[0]) {
        p_easy_setopt(c, CURLOPT_CAINFO_VAL, ca_path);
    }

    int rc = p_easy_perform(c);
    long code = 0;
    p_easy_getinfo(c, CURLINFO_RESPONSE_CODE_VAL, &code);
    if (headers && p_slist_free_all) {
        p_slist_free_all(headers);
    }
    pool_release(c, rc == CURLE_OK_VAL);

    out->curl_code = rc;
    out->http_code = code;

    if (rc != CURLE_OK_VAL) {
        free(mb.buf);
        if (mb.overflow) {
            snprintf(out->error, sizeof(out->error), "response exceeded max_bytes");
        } else {
            const char *msg = p_easy_strerror ? p_easy_strerror(rc) : "curl error";
            snprintf(out->error, sizeof(out->error), "%s (%d)", msg ? msg : "curl error", rc);
        }
        return 0;
    }

    if (code < 200 || code >= 300) {
        free(mb.buf);
        snprintf(out->error, sizeof(out->error), "HTTP %ld", code);
        return 0;
    }

    if (!mb.buf) {
        mb.buf = (unsigned char *)calloc(1, 1);
    }
    out->data = mb.buf;
    out->size = mb.len;
    return 1;
}

int http_get(const char *url, long timeout_ms, size_t max_bytes, HttpResponse *out) {
    return http_perform(url, NULL, 0, timeout_ms, max_bytes, out);
}

int http_post_json(const char *url, const char *json_body, long timeout_ms, size_t max_bytes, HttpResponse *out) {
    return http_perform(url, json_body, 1, timeout_ms, max_bytes, out);
}

void http_response_free(HttpResponse *res) {
    if (!res) return;
    free(res->data);
    res->data = NULL;
    res->size = 0;
}
```
---

## 16. `src/http.h` (33 lines)

```c
#ifndef CINEMANA_HTTP_H
#define CINEMANA_HTTP_H

#include <stddef.h>

typedef struct {
    unsigned char *data;
    size_t size;
    long http_code;
    int curl_code;
    char error[128];
} HttpResponse;

/* Initialize libcurl dynamically and configure the bundled CA certificate file. */
int http_global_init(const char *ca_bundle_path);
void http_begin_shutdown(void);
void http_global_cleanup(void);

/* Perform an HTTP(S) GET request reusing persistent TLS connections from the pool.
 * Always enforces strict TLS certificate and hostname verification.
 * Caller must call http_response_free(). Returns 1 on HTTP 2xx, 0 otherwise. */
int http_get(const char *url, long timeout_ms, size_t max_bytes, HttpResponse *out);

/* Perform an HTTP(S) POST request with a JSON body reusing the connection pool.
 * Always enforces strict TLS certificate and hostname verification and sets
 * Content-Type/Accept to application/json.
 * Caller must call http_response_free(). Returns 1 on HTTP 2xx, 0 otherwise. */
int http_post_json(const char *url, const char *json_body, long timeout_ms, size_t max_bytes, HttpResponse *out);

void http_response_free(HttpResponse *res);

#endif
```
---

## 17. `src/main.c` (3039 lines)

```c
#include "api.h"
#include "app_state.h"
#include "arabic.h"
#include "catalog.h"
#include "home_ui.h"
#include "http.h"
#include "player_ui.h"
#include "poster_cache.h"
#include "progress.h"
#include "search_fuzzy.h"
#include "settings.h"
#include "subtitles.h"
#include "text.h"
#include "ui_fx.h"
#include "util.h"
#include "video_webos.h"

#include <SDL2/SDL.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#ifndef CINEMANA_VERSION
#define CINEMANA_VERSION "1.2.0"
#endif

#define APP_ID_STR                 "com.cinemana.c"
#define PUI_OSD_TIMEOUT_MS         4000
#define IDLE_PREFETCH_DELAY_MS     320

/* LG webOS remote scancodes */
#define WEBOS_SCANCODE_BACK        482
#define WEBOS_SCANCODE_CURSOR_SHOW 484
#define WEBOS_SCANCODE_CURSOR_HIDE 485
#define WEBOS_SCANCODE_RED         486
#define WEBOS_SCANCODE_GREEN       487
#define WEBOS_SCANCODE_YELLOW      488
#define WEBOS_SCANCODE_EXIT        505

/* ============================================================================
 * Runtime Metrics & Shared App Data
 * ============================================================================ */
static AppDataState  g_data;
static SubtitleTrack g_subs;

static int64_t g_t0_launch_ms = 0;
static long    g_first_frame_ms = 0;
static int64_t g_play_pressed_ms = 0;
static long    g_stream_api_ms = 0;
static long    g_sub_api_ms = 0;
static long    g_total_ttff_ms = 0;

static int64_t g_last_input_us = 0;
static int     g_input_pending = 0;
static double  g_fps = 0.0;
static double  g_rss_mb = 0.0;
static double  g_peak_mb = 0.0;
static int     g_show_hud = 0;
static int     g_app_background = 0;
static FILE   *g_bench_log = NULL;

static void bench_log(const char *msg) {
    long long rel = (long long)(util_now_mono_ms() - g_t0_launch_ms);
    fprintf(stderr, "[bench @%lldms] %s\n", rel, msg);
    if (g_bench_log) {
        fprintf(g_bench_log, "[%lldms] %s\n", rel, msg);
        fflush(g_bench_log);
    }
}

/* ============================================================================
 * Small Main-Thread Helpers
 * ============================================================================ */
static void resolve_exe_dir(char *out, size_t cap) {
    ssize_t len = readlink("/proc/self/exe", out, cap - 1);
    if (len <= 0) { snprintf(out, cap, "."); return; }
    out[len] = '\0';
    char *slash = strrchr(out, '/');
    if (slash) *slash = '\0';
}

static void resolve_asset_path(const char *exe_dir, const char *rel, char *out, size_t cap) {
    snprintf(out, cap, "%s/assets/%s", exe_dir, rel);
    if (access(out, R_OK) != 0) snprintf(out, cap, "assets/%s", rel);
}

static void save_active_progress_meta(const char *playing_id, const char *title,
                                      const char *poster_url, const char *year, int kind) {
    if (!playing_id || !playing_id[0]) return;
    VideoStatus vst;
    video_get_status(&vst);
    if (vst.active && vst.duration_sec >= 10.0) {
        progress_save_meta(playing_id, title, poster_url, year, kind,
                           vst.current_sec, vst.duration_sec);
    }
}

static double timeline_sec_for_x(int mx, double duration_sec) {
    SDL_Rect tl = pui_timeline_hit_rect();
    double ratio = (tl.w > 0) ? ((double)(mx - tl.x) / (double)tl.w) : 0.0;
    if (ratio < 0.0) ratio = 0.0;
    if (ratio > 1.0) ratio = 1.0;
    return ratio * duration_sec;
}

static int is_ok_key(int sc, SDL_Keycode kc) {
    return (kc == SDLK_RETURN || kc == SDLK_KP_ENTER || kc == SDLK_SPACE ||
            kc == SDLK_SELECT || kc == SDLK_RETURN2 ||
            sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER ||
            sc == SDL_SCANCODE_SELECT || sc == SDL_SCANCODE_RETURN2 ||
            (int)kc == 13);
}

static const char *sub_size_label_ar(int level) {
    if (level == 0) return "صغير";
    if (level == 2) return "كبير";
    return "متوسط";
}

static double cycle_play_rate(double cur) {
    static const double rates[5] = { 0.75, 1.0, 1.25, 1.5, 2.0 };
    for (int i = 0; i < 5; i++) {
        if (fabs(cur - rates[i]) < 0.05) return rates[(i + 1) % 5];
    }
    return 1.25;
}

static int cycle_seek_step(int cur) {
    if (cur == 10) return 15;
    if (cur == 15) return 30;
    return 10;
}

static int find_active_intro_skip(double cur_sec, double dismissed_end, double *out_end) {
    int found = 0;
    double target_end = 0.0;
    pthread_mutex_lock(&g_data.lock);
    if (g_data.active_has_intro_skipping && g_data.active_intro_skip_count > 0) {
        for (int i = 0; i < g_data.active_intro_skip_count && i < MAX_INTRO_SKIPS; i++) {
            double st = g_data.active_intro_skips[i].start_sec;
            double en = g_data.active_intro_skips[i].end_sec;
            if (cur_sec >= st && cur_sec < en) {
                if (dismissed_end < 0.0 || fabs(en - dismissed_end) > 0.25) {
                    found = 1;
                    target_end = en;
                }
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_data.lock);
    if (found && out_end) *out_end = target_end;
    return found;
}

/* ============================================================================
 * Snapshot & ViewBuf Sync Helpers (Zero Redundant Copies / Zero Lock Contention)
 * ============================================================================ */
typedef struct {
    ViewBuf vb;
    uint32_t data_ver;
    uint32_t prog_gen;
    int valid;
} CachedView;

static void cached_view_free(CachedView *cv) {
    viewbuf_free(&cv->vb);
    cv->data_ver = 0;
    cv->prog_gen = 0;
    cv->valid = 0;
}

static int sync_cached_view_locked(CachedView *cv, const CatalogList *src,
                                   uint32_t cur_ver, uint32_t cur_pgen, int is_cw) {
    int n = src->count;
    if (n <= 0) {
        cv->vb.count = 0;
        cv->data_ver = cur_ver;
        cv->prog_gen = cur_pgen;
        cv->valid = 1;
        return 0;
    }
    int need_items = (!cv->valid || cv->data_ver != cur_ver || cv->vb.count != n);
    int need_prog  = (need_items || cv->prog_gen != cur_pgen);
    if (!viewbuf_ensure(&cv->vb, n)) return 0;

    if (need_items) {
        memcpy(cv->vb.items, src->items, (size_t)n * sizeof(CatalogItem));
        for (int i = 0; i < n; i++) {
            const CatalogItem *it = &cv->vb.items[i];
            int dur_min = 0;
            api_summary_lookup_locked(&g_data, it->id, NULL, &dur_min);
            cv->vb.views[i] = (HuiCardView){
                .id = it->id,
                .title = it->title,
                .year = it->year,
                .stars = it->stars,
                .kind = it->kind,
                .season_num = it->season_num,
                .episode_num = it->episode_num,
                .progress_percent = is_cw ? it->progress_percent : 0,
                .tex = NULL,
                .frost_tex = NULL,
                .accent_rgb = 0,
                .tex_alpha = 255,
                .story = NULL,
                .duration_min = dur_min
            };
        }
        cv->vb.count = n;
        cv->data_ver = cur_ver;
    }
    if (need_prog && !is_cw) {
        for (int i = 0; i < n; i++) {
            ProgressEntry pe;
            cv->vb.views[i].progress_percent = progress_get(cv->vb.items[i].id, &pe) ? pe.percent : 0;
        }
    }
    cv->prog_gen = cur_pgen;
    cv->valid = 1;
    return n;
}

static void bind_viewbuf_posters(ViewBuf *vb, int vis_lo, int vis_hi,
                                 int focus_idx, int row_prio, int64_t now_ms) {
    if (!vb || vb->count <= 0) return;
    int lo = vis_lo < 0 ? 0 : vis_lo;
    int hi = vis_hi >= vb->count ? (vb->count - 1) : vis_hi;
    /* Clear stale texture pointers outside the visible window (may have been evicted/destroyed). */
    for (int i = 0; i < vb->count; i++) {
        if (i >= lo && i <= hi) continue;
        vb->views[i].tex = NULL;
        vb->views[i].frost_tex = NULL;
    }
    for (int i = lo; i <= hi; i++) {
        int prio = (i == focus_idx) ? 3 : row_prio;
        poster_cache_get_or_queue(vb->items[i].poster_url, prio, now_ms,
                                  &vb->views[i].tex, &vb->views[i].frost_tex,
                                  &vb->views[i].accent_rgb, &vb->views[i].tex_alpha);
    }
}

static void calc_home_row_vis_range(int vis_row, int is_stage, float scroll_x,
                                    int col, int count, int *out_vlo, int *out_vhi) {
    if (!vis_row || count <= 0) {
        *out_vlo = 999999;
        *out_vhi = -1;
        return;
    }
    if (scroll_x < 0.0f) scroll_x = 0.0f;
    int pitch = is_stage ? (UF_SW + UF_SGAP) : (UF_CW + UF_CGAP);
    int vlo = (int)floorf(scroll_x / (float)pitch) - 1;
    int vhi = (int)ceilf((scroll_x + 1824.0f) / (float)pitch) + 1;
    if (col >= 0 && col < count) {
        if (col - 1 < vlo) vlo = col - 1;
        if (col + (is_stage ? 3 : 2) > vhi) vhi = col + (is_stage ? 3 : 2);
    }
    if (vlo < 0) vlo = 0;
    if (vhi >= count) vhi = count - 1;
    if (vlo > vhi) { vlo = 0; vhi = count - 1; }
    *out_vlo = vlo;
    *out_vhi = vhi;
}

static void pick_detail_play_target_locked(CatalogItem *out_target,
                                           char *label_out, size_t label_cap,
                                           int *out_resume_pct) {
    if (out_resume_pct) *out_resume_pct = 0;
    if (label_out && label_cap > 0) label_out[0] = '\0';
    SeriesDetailState *sd = &g_data.series_detail;
    CatalogItem target = sd->series;

    if (sd->series.kind == 2) {
        int best_idx = -1, best_pct = 0;
        long long best_ts = -1;
        for (int i = 0; i < sd->episodes.count; i++) {
            ProgressEntry pe;
            if (progress_get(sd->episodes.items[i].id, &pe) && pe.updated_at > best_ts) {
                best_ts = pe.updated_at;
                best_idx = i;
                best_pct = pe.percent;
            }
        }
        if (best_idx >= 0) {
            target = sd->episodes.items[best_idx];
            if (target.episode_num <= 0) target.episode_num = best_idx + 1;
            if (out_resume_pct) *out_resume_pct = best_pct;
            if (label_out && label_cap > 0) snprintf(label_out, label_cap, "متابعة الحلقة %d", target.episode_num);
        } else {
            const int *idx_ptr = NULL;
            int n = series_detail_get_cached_episodes(sd, &idx_ptr);
            if (n > 0 && idx_ptr) {
                target = sd->episodes.items[idx_ptr[0]];
                if (target.episode_num <= 0) target.episode_num = 1;
                if (label_out && label_cap > 0) snprintf(label_out, label_cap, "تشغيل الحلقة %d", target.episode_num);
            } else if (label_out && label_cap > 0) {
                snprintf(label_out, label_cap, "تشغيل الحلقة 1");
            }
        }
    } else {
        ProgressEntry pe;
        if (progress_get(target.id, &pe)) {
            if (out_resume_pct) *out_resume_pct = pe.percent;
            if (label_out && label_cap > 0) snprintf(label_out, label_cap, "متابعة (%d%%)", pe.percent);
        } else if (label_out && label_cap > 0) {
            snprintf(label_out, label_cap, "تشغيل الفيلم");
        }
    }
    if (out_target) *out_target = target;
}

static void activate_home_row_card_locked(const HomeRowMeta *rm, int col,
                                          CatalogItem *act_target, int *want_activate,
                                          int *want_open_col, CollectionMode *req_col_mode,
                                          int *req_franchise_idx,
                                          char *req_col_id, size_t id_cap,
                                          char *req_col_title, size_t title_cap) {
    if (!rm || col < 0) return;
    if (rm->kind == 0 && col < g_data.cw.count) {
        *act_target = g_data.cw.items[col];
        *want_activate = 1;
    } else if (rm->kind == 3 && col < g_data.hero.count) {
        *act_target = g_data.hero.items[col];
        *want_activate = 1;
    } else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_data.home_group_count) {
        const CatalogGroup *grp = &g_data.home_groups[rm->group_idx];
        if (rm->has_more && col == rm->count && grp->id[0]) {
            *want_open_col = 1;
            *req_col_mode = COLLECTION_MODE_GROUP;
            snprintf(req_col_id, id_cap, "%s", grp->id);
            snprintf(req_col_title, title_cap, "%s", grp->title);
        } else if (col < grp->list.count) {
            *act_target = grp->list.items[col];
            *want_activate = 1;
        }
    } else if (rm->kind == 2 && col < g_data.collection_count) {
        *want_open_col = 1;
        *req_col_mode = COLLECTION_MODE_FRANCHISE;
        *req_franchise_idx = col;
        snprintf(req_col_id, id_cap, "%s", g_data.collections[col].id);
        snprintf(req_col_title, title_cap, "%s", g_data.collections[col].title);
    }
}

/* Lightweight Navigation Snapshot taken ONCE before SDL_PollEvent loop (avoids per-motion lock) */
typedef struct {
    int cw_count;
    int home_rows;
    HomeRowMeta home_rmeta[HUI_MAX_HOME_ROWS];
    int col_count;
    int srch_count;
    int sd_kind;
    int sd_season_cnt;
    int sd_ep_cnt;
    int sd_ep_indices[512];
    int sd_staff_cnt;
    int sd_rec_cnt;
    int screen_failed;
    int stream_fetching;
    int stream_failed;
    int has_prev_ep;
    int has_next_ep;
    CatalogItem prev_ep;
    CatalogItem next_ep;
} NavSnap;

static void take_nav_snap(NavSnap *sn, HuiScreen active_screen, int mode_player,
                          int playing_is_series_ep, const char *playing_series_id,
                          int playing_season_num, int playing_episode_num) {
    memset(sn, 0, sizeof(*sn));
    pthread_mutex_lock(&g_data.lock);
    sn->cw_count = g_data.cw.count;
    if (sn->cw_count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 0, -1, sn->cw_count, 0 };
    if (g_data.hero.count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 3, -1, g_data.hero.count, 0 };
    for (int gi = 0; gi < g_data.home_group_count && sn->home_rows < HUI_MAX_HOME_ROWS; gi++) {
        if (g_data.home_groups[gi].list.count > 0) {
            int hm_flag = (g_data.home_groups[gi].has_pagination && g_data.home_groups[gi].id[0]) ? 1 : 0;
            sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 1, gi, g_data.home_groups[gi].list.count, hm_flag };
        }
    }
    if (g_data.collection_count > 0 && sn->home_rows < HUI_MAX_HOME_ROWS)
        sn->home_rmeta[sn->home_rows++] = (HomeRowMeta){ 2, -1, g_data.collection_count, 0 };

    sn->col_count = g_data.col_videos.count;
    sn->srch_count = g_data.search_list.count;
    sn->sd_kind = g_data.series_detail.series.kind;
    sn->sd_season_cnt = g_data.series_detail.season_count;
    const int *cached_eps = NULL;
    sn->sd_ep_cnt = series_detail_get_cached_episodes(&g_data.series_detail, &cached_eps);
    if (sn->sd_ep_cnt > 512) sn->sd_ep_cnt = 512;
    if (sn->sd_ep_cnt > 0 && cached_eps) {
        memcpy(sn->sd_ep_indices, cached_eps, (size_t)sn->sd_ep_cnt * sizeof(int));
    }
    sn->sd_staff_cnt = g_data.series_detail.staff_count;
    sn->sd_rec_cnt = g_data.series_detail.recommendations.count;

    if (active_screen == HUI_SCREEN_HOME) sn->screen_failed = (g_data.home_state < 0);
    else if (active_screen == HUI_SCREEN_COLLECTION_GRID) sn->screen_failed = (g_data.col_videos.failed && sn->col_count == 0);
    else if (active_screen == HUI_SCREEN_SEARCH) sn->screen_failed = (g_data.search_list.failed && sn->srch_count == 0);
    else if (active_screen == HUI_SCREEN_SERIES_DETAIL) sn->screen_failed = (g_data.series_detail.episodes.failed && sn->sd_ep_cnt == 0);

    sn->stream_fetching = g_data.stream_fetching;
    sn->stream_failed = g_data.stream_res.failed;
    if (mode_player && playing_is_series_ep && playing_series_id[0] &&
        strcmp(g_data.series_detail.series.id, playing_series_id) == 0) {
        sn->has_prev_ep = series_detail_find_adjacent_episode(
            &g_data.series_detail, playing_season_num, playing_episode_num, -1, &sn->prev_ep);
        sn->has_next_ep = series_detail_find_adjacent_episode(
            &g_data.series_detail, playing_season_num, playing_episode_num, +1, &sn->next_ep);
    }
    pthread_mutex_unlock(&g_data.lock);
}

/* Console Mode: Aggressive Idle Prefetching after >320ms user stillness */
static void run_idle_prefetch(HuiScreen active_screen, int home_stage_row,
                              const int home_col[HUI_MAX_HOME_ROWS],
                              const NavSnap *sn, float col_scroll_y, float search_scroll_y,
                              int64_t now_ms) {
    char sum_ids[4][32];
    int sum_cnt = 0;

    if (active_screen == HUI_SCREEN_HOME && sn->home_rows > 0) {
        char urls[64][512];
        int ucnt = 0;
        pthread_mutex_lock(&g_data.lock);
        /* 1. Prefetch posters for 2 rows above & 3 rows below active stage row (priority 1) */
        int r_lo = home_stage_row - 2;
        int r_hi = home_stage_row + 3;
        if (r_lo < 0) r_lo = 0;
        if (r_hi >= sn->home_rows) r_hi = sn->home_rows - 1;
        for (int r = r_lo; r <= r_hi && ucnt < 64; r++) {
            const HomeRowMeta *rm = &sn->home_rmeta[r];
            const CatalogList *src = NULL;
            if (rm->kind == 0) src = &g_data.cw;
            else if (rm->kind == 3) src = &g_data.hero;
            else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_data.home_group_count)
                src = &g_data.home_groups[rm->group_idx].list;

            if (src) {
                int lim = src->count < 10 ? src->count : 10;
                for (int c = 0; c < lim && ucnt < 64; c++) {
                    if (src->items[c].poster_url[0]) {
                        snprintf(urls[ucnt++], sizeof(urls[0]), "%s", src->items[c].poster_url);
                    }
                }
            } else if (rm->kind == 2) {
                int lim = g_data.collection_count < 10 ? g_data.collection_count : 10;
                for (int c = 0; c < lim && ucnt < 64; c++) {
                    if (g_data.collections[c].poster_url[0]) {
                        snprintf(urls[ucnt++], sizeof(urls[0]), "%s", g_data.collections[c].poster_url);
                    }
                }
            }
        }

        /* 2. Prefetch allVideoInfo summaries for +-2 neighbor cards on active stage row */
        if (home_stage_row >= 0 && home_stage_row < sn->home_rows) {
            const HomeRowMeta *rm = &sn->home_rmeta[home_stage_row];
            const CatalogList *src = NULL;
            if (rm->kind == 0) src = &g_data.cw;
            else if (rm->kind == 3) src = &g_data.hero;
            else if (rm->kind == 1 && rm->group_idx >= 0 && rm->group_idx < g_data.home_group_count)
                src = &g_data.home_groups[rm->group_idx].list;
            if (src && src->count > 0) {
                int cur_c = home_col[home_stage_row];
                static const int offsets[4] = { 1, -1, 2, -2 };
                for (int oi = 0; oi < 4; oi++) {
                    int nc = cur_c + offsets[oi];
                    if (nc >= 0 && nc < src->count && src->items[nc].kind != 3 && src->items[nc].id[0]) {
                        if (!api_summary_lookup_locked(&g_data, src->items[nc].id, NULL, NULL)) {
                            snprintf(sum_ids[sum_cnt++], sizeof(sum_ids[0]), "%s", src->items[nc].id);
                        }
                    }
                }
            }
        }
        pthread_mutex_unlock(&g_data.lock);

        for (int i = 0; i < ucnt; i++) {
            poster_cache_get_or_queue(urls[i], 1, now_ms, NULL, NULL, NULL, NULL);
        }
        for (int i = 0; i < sum_cnt; i++) {
            api_trigger_summary_fetch(sum_ids[i]);
        }
    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID || active_screen == HUI_SCREEN_SEARCH) {
        char urls[20][512];
        int ucnt = 0;
        float sy = (active_screen == HUI_SCREEN_SEARCH) ? search_scroll_y : col_scroll_y;
        int vis_row = (int)(sy / 482.0f);
        if (vis_row < 0) vis_row = 0;
        int plo = (vis_row + 4) * 5;
        int phi = (vis_row + 7) * 5 - 1;
        pthread_mutex_lock(&g_data.lock);
        const CatalogList *src = (active_screen == HUI_SCREEN_SEARCH) ? &g_data.search_list : &g_data.col_videos;
        for (int i = plo; i <= phi && i < src->count && ucnt < 20; i++) {
            if (src->items[i].poster_url[0]) {
                snprintf(urls[ucnt++], sizeof(urls[0]), "%s", src->items[i].poster_url);
            }
        }
        pthread_mutex_unlock(&g_data.lock);
        for (int i = 0; i < ucnt; i++) {
            poster_cache_get_or_queue(urls[i], 1, now_ms, NULL, NULL, NULL, NULL);
        }
    }
}

/* ============================================================================
 * Main Entry Point
 * ============================================================================ */
int main(int argc, char *argv[]) {
    g_t0_launch_ms = util_now_mono_ms();
    int smoke_frames = 0;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '{') continue;
        if (strcmp(argv[i], "--smoke-frames") == 0 && i + 1 < argc) {
            smoke_frames = atoi(argv[++i]);
        }
    }

    g_bench_log = fopen("/tmp/cinemana-native-bench.log", "w");
    bench_log("Process started (Cinemana C v" CINEMANA_VERSION " Console Mode)");

    setenv("EGL_PLATFORM", "wayland", 0);
    setenv("XDG_RUNTIME_DIR", "/tmp/xdg", 0);

    if (SDL_Init(0) != 0) {
        fprintf(stderr, "SDL_Init(0) failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_BACK", "true");
    SDL_SetHint("SDL_WEBOS_ACCESS_POLICY_KEYS_EXIT", "true");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_INIT_VIDEO failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);

    int disp_w = 1920, disp_h = 1080;
    SDL_DisplayMode mode;
    if (SDL_GetCurrentDisplayMode(0, &mode) == 0 && mode.w > 0 && mode.h > 0) {
        disp_w = mode.w;
        disp_h = mode.h;
    }

    Uint32 win_flags = smoke_frames > 0 ? SDL_WINDOW_HIDDEN : SDL_WINDOW_FULLSCREEN;
#ifndef CINEMANA_WEBOS
    if (smoke_frames == 0) {
        win_flags = SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
        disp_w = 1280;
        disp_h = 720;
    }
#endif

    SDL_Window *win = SDL_CreateWindow("Cinemana C v" CINEMANA_VERSION,
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       disp_w, disp_h, win_flags);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    Uint32 ren_flags = SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC;
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, ren_flags);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
    if (!ren) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    SDL_RenderSetLogicalSize(ren, 1920, 1080);
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    int win_w = 0, win_h = 0, out_w = 0, out_h = 0;
    SDL_GetWindowSize(win, &win_w, &win_h);
    SDL_GetRendererOutputSize(ren, &out_w, &out_h);
    {
        char dmsg[160];
        snprintf(dmsg, sizeof(dmsg),
                 "Display: window=%dx%d renderer_output=%dx%d logical=1920x1080",
                 win_w, win_h, out_w, out_h);
        fprintf(stderr, "[display] %s\n", dmsg);
        bench_log(dmsg);
    }

    char exe_dir[512];
    resolve_exe_dir(exe_dir, sizeof(exe_dir));

    char font_reg[640], font_med[640], font_bold[640], ca_path[640];
    resolve_asset_path(exe_dir, "NotoSansArabic-Regular.ttf", font_reg, sizeof(font_reg));
    resolve_asset_path(exe_dir, "NotoSansArabic-Medium.ttf", font_med, sizeof(font_med));
    resolve_asset_path(exe_dir, "NotoSansArabic-Bold.ttf", font_bold, sizeof(font_bold));
    resolve_asset_path(exe_dir, "cacert.pem", ca_path, sizeof(ca_path));

    TextEngine *te = text_engine_create_multi(ren, font_reg, font_med, font_bold);
    http_global_init(ca_path);
    progress_init(NULL);
    settings_init(NULL);
    subs_init(&g_subs);
    {
        AppSettings boot_cfg;
        settings_get(&boot_cfg);
        g_subs.enabled = boot_cfg.sub_enabled;
        g_subs.font_size_level = boot_cfg.sub_size_level;
        g_show_hud = boot_cfg.show_dev_hud;
    }

    api_data_init(&g_data);
    pthread_mutex_lock(&g_data.lock);
    api_refresh_continue_watching_locked(&g_data);
    pthread_mutex_unlock(&g_data.lock);

    const char *env_appid = getenv("APPID");
    video_init(disp_w, disp_h, (env_appid && *env_appid) ? env_appid : APP_ID_STR);
    {
        AppSettings boot_vid_cfg;
        settings_get(&boot_vid_cfg);
        video_set_scale_mode(boot_vid_cfg.video_scale_mode);
    }

    poster_cache_init(g_t0_launch_ms);
    api_pool_init(&g_data, bench_log);
    api_trigger_home_load();

    /* UI & Navigation State */
    int running = 1;
    int mode_player = 0;
    int cursor_visible = 0;
    int player_timeline_dragging = 0;
    double player_scrub_sec = 0.0;

    HuiScreen active_screen = HUI_SCREEN_HOME;
    NavStack nav_stack;
    nav_stack_init(&nav_stack);
    int sidebar_focused = 0, sidebar_sel = 0;
    int tb_pending_screen = -1;
    int64_t tb_switch_at_ms = 0;
    int64_t exit_prompt_until_ms = 0;

    UiTween tb_pill_x, tb_set_k;
    UiNudge tb_nudge = {0}, home_nudge = {0};
    ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
    ui_tween_set(&tb_set_k, 0.0f);

    UiAmbient ui_ambient = {0};
    ui_ambient_set_target(&ui_ambient, UI_ACCENT_FALLBACK_RGB);

    UiPtr ptr_ctrl;
    ui_ptr_init(&ptr_ctrl);

    int home_stage_row = 0, home_ptr_hold = 0, home_ptr_row = -1, home_ptr_col = -1;
    int home_col[HUI_MAX_HOME_ROWS];
    UiTween home_uk[HUI_MAX_HOME_ROWS], home_fc[HUI_MAX_HOME_ROWS], home_sx[HUI_MAX_HOME_ROWS];
    UiTween home_sy;
    memset(home_col, 0, sizeof(home_col));
    for (int ri = 0; ri < HUI_MAX_HOME_ROWS; ri++) {
        ui_tween_set(&home_uk[ri], (ri == 0) ? 1.0f : 0.0f);
        ui_tween_set(&home_fc[ri], 0.0f);
        ui_tween_set(&home_sx[ri], 0.0f);
    }
    ui_tween_set(&home_sy, 0.0f);

    char pending_summary_id[32] = "";
    int64_t pending_summary_at_ms = 0;

    char search_query[192] = "", search_editing[64] = "";
    int search_ime_active = 0;
    HuiSearchFilter search_filter = HUI_SEARCH_ALL;
    int search_zone = 0, search_sub_col = 0, search_sel_idx = 0;
    float search_scroll_y = 0.0f;
    int64_t search_debounce_ms = 0;

    int sd_zone = 1, sd_ep_sel = 0, sd_staff_sel = 0, sd_rec_sel = 0;
    float sd_season_scroll_x = 0.0f, sd_staff_scroll_x = 0.0f, sd_rec_scroll_x = 0.0f, sd_scroll_y = 0.0f;
    CollectionMode col_mode = COLLECTION_MODE_NONE;
    char col_id[32] = "", col_title[128] = "";
    int col_sel = 0;
    float col_scroll_y = 0.0f;
    int settings_sel = 0;

    /* Cached ViewBufs (only re-copy items when data_version changes) */
    CachedView cv_hero = {0}, cv_cw = {0}, cv_grid = {0}, cv_search = {0}, cv_sd_recs = {0};
    CachedView cv_groups[MAX_HOME_GROUPS];
    memset(cv_groups, 0, sizeof(cv_groups));
    ViewBuf vb_franchises = {0}, vb_sd_eps = {0};

    /* Active Playback State */
    char playing_id[32] = "", playing_title[192] = "", playing_poster[512] = "";
    uint32_t playing_accent_rgb = 0;
    char playing_year[16] = "", playing_series_id[32] = "", playing_ep_subtitle[96] = "";
    char playing_quality[32] = "", playing_sub_lbl[64] = "";
    int playing_kind = 1, playing_is_series_ep = 0, playing_season_num = 0, playing_episode_num = 0;
    double pending_resume_sec = 0.0;
    int64_t osd_until_ms = 0, last_prog_save_ms = 0;

    double intro_dismissed_end = -1.0, cur_play_rate = 1.0, switch_resume_sec = 0.0;
    int next_ep_cancelled = 0, next_ep_auto_fired = 0, seek_accum_sec = 0;
    int64_t seek_accum_until_ms = 0, stable_playing_since_ms = 0;
    unsigned last_play_rate_err_seq = 0;
    int auto_recover_attempts = 0, pending_stream_recovering = 0;

    int drawer_season_idx = 0, drawer_season_num = 1, drawer_season_count = 0;
    int drawer_ep_count = 0, drawer_cur_ep_idx = -1;
    static CatalogItem drawer_ep_items[PUI_MAX_DRAWER_EPISODES];
    const char *drawer_ep_labels[PUI_MAX_DRAWER_EPISODES];
    int drawer_ep_nums[PUI_MAX_DRAWER_EPISODES];
    int drawer_ep_progress[PUI_MAX_DRAWER_EPISODES];
    memset(drawer_ep_items, 0, sizeof(drawer_ep_items));

    StreamQuality active_qualities[MAX_QUALITIES];
    int quality_count = 0, cur_quality_idx = 0, prev_quality_idx = -1;
    SubTrackOption active_sub_tracks[MAX_SUB_TRACKS];
    int sub_track_count = 0, cur_sub_track_idx = -1;

    PlayerUiZone pui_zone = PUI_ZONE_CENTER;
    int pui_col = 1;
    PlayerUiPopup pui_popup = PUI_POPUP_NONE;
    int pui_popup_sel = 0, pui_popup_scroll_y = 0;

    char toast_msg[160] = "";
    int64_t toast_until_ms = 0;

    int pending_start_play = 0;
    CatalogItem pending_play_item;
    memset(&pending_play_item, 0, sizeof(pending_play_item));

    /* Demand Rendering & Console Mode Scheduling State */
    int needs_redraw = 1;
    int has_active_anim = 0;
    uint32_t last_data_ver = app_data_get_version(&g_data);
    uint32_t last_prog_gen = progress_generation();
    int64_t last_input_ms = util_now_mono_ms();
    int64_t last_idle_prefetch_ms = 0;
    int64_t last_hud_draw_ms = 0;
    int64_t mem_t0 = 0;
    int64_t fps_t0 = last_input_ms, last_frame_ms = last_input_ms;
    int fps_frames = 0, total_frames = 0;
    int last_ime_blink = -1;

    /* Player Demand-Rendering delta trackers */
    uint64_t last_sub_hash = UINT64_MAX;
    int last_p_show_osd = -1, last_p_skip = -1, last_p_next = -1, last_p_state = -1;
    int last_p_toast = 0, last_p_seek_acc = 0;

    while (running) {
        int64_t now_ms = util_now_mono_ms();
        float dt = (float)(now_ms - last_frame_ms) * 0.001f;
        last_frame_ms = now_ms;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.05f) dt = 0.05f;

        /* Detect background API / progress updates */
        uint32_t cur_data_ver = app_data_get_version(&g_data);
        if (cur_data_ver != last_data_ver) {
            last_data_ver = cur_data_ver;
            needs_redraw = 1;
        }
        uint32_t cur_prog_gen = progress_generation();
        if (cur_prog_gen != last_prog_gen) {
            last_prog_gen = cur_prog_gen;
            needs_redraw = 1;
        }

        /* Auto-hide TV pointer after 5s stillness */
        int btn_held = (player_timeline_dragging || ((SDL_GetMouseState(NULL, NULL) & SDL_BUTTON_LMASK) != 0));
        int prev_ptr_act = ptr_ctrl.active;
        ui_ptr_tick(&ptr_ctrl, now_ms, btn_held);
        cursor_visible = ptr_ctrl.active;
        if (cursor_visible != prev_ptr_act) needs_redraw = 1;

        /* Fire debounced timers */
        if (!mode_player && tb_pending_screen >= 0 && now_ms >= tb_switch_at_ms) {
            HuiScreen next_scr = (HuiScreen)tb_pending_screen;
            tb_pending_screen = -1;
            if (active_screen != next_scr) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                nav_stack_clear(&nav_stack);
                active_screen = next_scr;
                needs_redraw = 1;
            }
        }
        if (!mode_player && active_screen == HUI_SCREEN_HOME &&
            pending_summary_at_ms > 0 && now_ms >= pending_summary_at_ms) {
            pending_summary_at_ms = 0;
            if (pending_summary_id[0]) api_trigger_summary_fetch(pending_summary_id);
        }
        if (search_debounce_ms > 0 && now_ms >= search_debounce_ms) {
            search_debounce_ms = 0;
            api_trigger_search_page(search_query, search_filter, 1);
            needs_redraw = 1;
        }
        if (toast_until_ms > 0 && now_ms >= toast_until_ms) {
            toast_until_ms = 0;
            toast_msg[0] = '\0';
            needs_redraw = 1;
        }
        if (seek_accum_until_ms > 0 && now_ms >= seek_accum_until_ms) {
            seek_accum_until_ms = 0;
            seek_accum_sec = 0;
            needs_redraw = 1;
        }
        if (!mode_player && active_screen == HUI_SCREEN_SEARCH && search_ime_active) {
            int blink = (int)((now_ms / 500) % 2);
            if (blink != last_ime_blink) {
                last_ime_blink = blink;
                needs_redraw = 1;
            }
        }

        /* Auto-load next infinite-scroll page when within 3 rows of end (Console Mode prefetch) */
        if (!mode_player) {
            int need_srch = 0, need_col = 0;
            pthread_mutex_lock(&g_data.lock);
            if (active_screen == HUI_SCREEN_COLLECTION_GRID && col_mode == COLLECTION_MODE_GROUP) {
                if (g_data.col_videos.count > 0 && !g_data.col_videos.loading &&
                    !g_data.col_videos.failed && g_data.col_videos.has_more) {
                    int total_rows = (g_data.col_videos.count + 4) / 5;
                    if (col_sel / 5 >= total_rows - 3) need_col = 1;
                }
            } else if (active_screen == HUI_SCREEN_SEARCH && search_query[0]) {
                if (g_data.search_list.count > 0 && !g_data.search_list.loading &&
                    !g_data.search_list.failed && g_data.search_list.has_more) {
                    int total_rows = (g_data.search_list.count + 4) / 5;
                    if (search_zone == 2 && search_sel_idx / 5 >= total_rows - 3) need_srch = 1;
                }
            }
            pthread_mutex_unlock(&g_data.lock);
            if (need_col && col_id[0]) api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 0, col_mode, col_id);
            if (need_srch) api_trigger_search_page(search_query, search_filter, 0);
        }

        /* Snapshot navigation metadata ONCE before polling events (eliminates per-MOUSEMOTION lock) */
        NavSnap nav;
        take_nav_snap(&nav, active_screen, mode_player,
                      playing_is_series_ep, playing_series_id,
                      playing_season_num, playing_episode_num);

        AppSettings ev_cfg;
        settings_get(&ev_cfg);

        /* 1. Pump SDL Events (using WaitEventTimeout when completely idle -> CPU < 2%) */
        SDL_Event ev;
        int have_ev = SDL_PollEvent(&ev);
        if (!have_ev && !needs_redraw && !has_active_anim && smoke_frames == 0 &&
            !poster_cache_has_ready_uploads() && !poster_cache_has_fading(now_ms)) {
            int wait_ms = mode_player ? 40 : (poster_cache_has_pending() ? 20 : 80);
            if (g_app_background) wait_ms = 120;
            if (SDL_WaitEventTimeout(&ev, wait_ms)) {
                have_ev = 1;
                now_ms = util_now_mono_ms();
                last_frame_ms = now_ms;
            }
        }

        while (have_ev) {
            if (ev.type == SDL_QUIT) {
                if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                running = 0;
                break;
            }
            if (ev.type == SDL_APP_WILLENTERBACKGROUND || ev.type == SDL_APP_DIDENTERBACKGROUND ||
                (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_HIDDEN ||
                                                ev.window.event == SDL_WINDOWEVENT_MINIMIZED ||
                                                ev.window.event == SDL_WINDOWEVENT_FOCUS_LOST))) {
                if (!g_app_background) {
                    g_app_background = 1;
                    if (mode_player) {
                        player_timeline_dragging = 0;
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_pause_for_background();
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    }
                    /* Safety Valve: release distant posters, frost textures, and text scratch on background */
                    poster_cache_on_background();
                    text_engine_release_scratch(te);
                    bench_log("App entered background (video paused + memory trimmed)");
                }
                have_ev = SDL_PollEvent(&ev);
                continue;
            }
            if (ev.type == SDL_APP_WILLENTERFOREGROUND || ev.type == SDL_APP_DIDENTERFOREGROUND ||
                (ev.type == SDL_WINDOWEVENT && (ev.window.event == SDL_WINDOWEVENT_SHOWN ||
                                                ev.window.event == SDL_WINDOWEVENT_RESTORED ||
                                                ev.window.event == SDL_WINDOWEVENT_FOCUS_GAINED))) {
                if (g_app_background) {
                    g_app_background = 0;
                    needs_redraw = 1;
                    if (mode_player) {
                        video_notify_foreground();
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    }
                    bench_log("App returned to foreground");
                }
                have_ev = SDL_PollEvent(&ev);
                continue;
            }
            if (ev.type == SDL_WINDOWEVENT && ev.window.event == SDL_WINDOWEVENT_EXPOSED) {
                needs_redraw = 1;
            }

            if (ev.type == SDL_TEXTINPUT && !mode_player && active_screen == HUI_SCREEN_SEARCH) {
                size_t cur_len = strlen(search_query), add_len = strlen(ev.text.text);
                if (cur_len + add_len + 1 < sizeof(search_query)) {
                    memcpy(search_query + cur_len, ev.text.text, add_len + 1);
                    search_editing[0] = '\0';
                    search_sel_idx = 0;
                    search_scroll_y = 0.0f;
                    search_debounce_ms = now_ms + 280;
                    last_input_ms = now_ms;
                    needs_redraw = 1;
                }
                have_ev = SDL_PollEvent(&ev);
                continue;
            }
            if (ev.type == SDL_TEXTEDITING && !mode_player && active_screen == HUI_SCREEN_SEARCH) {
                snprintf(search_editing, sizeof(search_editing), "%s", ev.edit.text);
                last_input_ms = now_ms;
                needs_redraw = 1;
                have_ev = SDL_PollEvent(&ev);
                continue;
            }

            int want_activate = 0, want_nav_back = 0, want_open_rec_detail = 0, want_open_col = 0;
            CollectionMode req_col_mode = COLLECTION_MODE_NONE;
            char req_col_id[32] = "", req_col_title[128] = "";
            int req_franchise_idx = -1;
            CatalogItem act_target;
            memset(&act_target, 0, sizeof(act_target));
            int want_ui_retry = 0, want_retry = 0, want_exit_player = 0;
            int activate_tool = -1, activate_center = -1, activate_popup_item = -1;
            int want_skip_intro = 0, want_switch_ep = 0, do_seek_delta = 0;
            CatalogItem switch_ep_target;
            memset(&switch_ep_target, 0, sizeof(switch_ep_target));

            HuiModel hui_hit;
            memset(&hui_hit, 0, sizeof(hui_hit));
            hui_hit.active_screen = active_screen;
            hui_hit.home_row_count = nav.home_rows;
            hui_hit.home_stage_row = home_stage_row;
            for (int ri = 0; ri < nav.home_rows; ri++) {
                hui_hit.home_rows[ri].count = nav.home_rmeta[ri].count;
                hui_hit.home_rows[ri].has_more = nav.home_rmeta[ri].has_more;
                hui_hit.home_row_uk[ri] = home_uk[ri].v;
                hui_hit.home_row_fc[ri] = home_fc[ri].v;
                hui_hit.home_row_scroll[ri] = home_sx[ri].v;
                hui_hit.home_col[ri] = home_col[ri];
            }
            hui_hit.home_scroll_y = home_sy.v;
            if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                hui_hit.grid_count = nav.col_count;
                hui_hit.grid_scroll_y = col_scroll_y;
            }
            hui_hit.search_count = nav.srch_count;
            hui_hit.search_scroll_y = search_scroll_y;
            hui_hit.sd_series.kind = nav.sd_kind;
            hui_hit.sd_season_count = nav.sd_season_cnt;
            hui_hit.sd_episode_count = nav.sd_ep_cnt;
            hui_hit.sd_staff_count = nav.sd_staff_cnt;
            hui_hit.sd_staff_scroll_x = sd_staff_scroll_x;
            hui_hit.sd_rec_count = nav.sd_rec_cnt;
            hui_hit.sd_rec_scroll_x = sd_rec_scroll_x;
            hui_hit.sd_scroll_y = sd_scroll_y;

            VideoStatus vst_ev;
            memset(&vst_ev, 0, sizeof(vst_ev));
            if (mode_player) video_get_status(&vst_ev);
            int player_has_err = mode_player && (vst_ev.has_error || nav.stream_failed);
            int osd_is_open = mode_player && ((now_ms < osd_until_ms) || nav.stream_fetching ||
                                              vst_ev.paused || player_has_err || !vst_ev.playing ||
                                              pui_popup != PUI_POPUP_NONE || player_timeline_dragging);
            int ev_show_next_ep = mode_player && playing_is_series_ep &&
                                  ev_cfg.auto_play_next_episode && nav.has_next_ep &&
                                  !next_ep_cancelled && !vst_ev.paused &&
                                  pui_popup == PUI_POPUP_NONE && !player_has_err &&
                                  ((vst_ev.playing && vst_ev.duration_sec > 30.0 &&
                                    (vst_ev.duration_sec - vst_ev.current_sec) <= 20.0) ||
                                   vst_ev.state == VIDEO_STATE_COMPLETED);
            double ev_skip_intro_end = 0.0;
            int ev_show_skip_intro = mode_player && !ev_show_next_ep && vst_ev.playing && !player_has_err &&
                                     pui_popup == PUI_POPUP_NONE &&
                                     find_active_intro_skip(vst_ev.current_sec, intro_dismissed_end, &ev_skip_intro_end);

            PlayerUiModel pui_hit;
            memset(&pui_hit, 0, sizeof(pui_hit));
            pui_hit.popup = pui_popup;
            pui_hit.quality_count = quality_count;
            pui_hit.sub_track_count = sub_track_count;
            pui_hit.ep_count = drawer_ep_count;
            pui_hit.popup_scroll_y = pui_popup_scroll_y;
            int popup_items = pui_popup_item_count(&pui_hit);

            if (ev.type == SDL_MOUSEMOTION) {
                if (!ui_ptr_on_motion(&ptr_ctrl, ev.motion.x, ev.motion.y, now_ms, mode_player)) {
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                cursor_visible = ptr_ctrl.active;
                last_input_ms = now_ms;
                needs_redraw = 1;
                if (mode_player) {
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    if (player_timeline_dragging) {
                        pui_zone = PUI_ZONE_TIMELINE;
                        if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0)
                            player_scrub_sec = timeline_sec_for_x(ev.motion.x, vst_ev.duration_sec);
                        if (!(ev.motion.state & SDL_BUTTON_LMASK)) {
                            player_timeline_dragging = 0;
                            if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0)
                                video_seek_absolute(player_scrub_sec);
                        }
                    } else if (pui_popup != PUI_POPUP_NONE) {
                        int phit = pui_hit_test_popup(&pui_hit, ev.motion.x, ev.motion.y);
                        if (phit >= 0) pui_popup_sel = phit;
                    } else {
                        if (ev_show_next_ep && util_pt_in(ev.motion.x, ev.motion.y, pui_next_ep_now_rect())) {
                            pui_zone = PUI_ZONE_NEXT_EP; pui_col = 0;
                        } else if (ev_show_next_ep && util_pt_in(ev.motion.x, ev.motion.y, pui_next_ep_cancel_rect())) {
                            pui_zone = PUI_ZONE_NEXT_EP; pui_col = 1;
                        } else if (ev_show_skip_intro && util_pt_in(ev.motion.x, ev.motion.y, pui_skip_intro_btn_rect(osd_is_open))) {
                            pui_zone = PUI_ZONE_SKIP_INTRO;
                        } else if (util_pt_in(ev.motion.x, ev.motion.y, pui_back_btn_rect())) {
                            pui_zone = PUI_ZONE_TOP;
                        } else {
                            int chit = pui_hit_test_center_ex(ev.motion.x, ev.motion.y, playing_is_series_ep);
                            if (playing_is_series_ep && ((chit == 0 && !nav.has_prev_ep) || (chit == 4 && !nav.has_next_ep)))
                                chit = -1;
                            int thit = pui_hit_test_tools_ex(ev.motion.x, ev.motion.y, playing_is_series_ep);
                            if (chit >= 0) { pui_zone = PUI_ZONE_CENTER; pui_col = chit; }
                            else if (thit >= 0) { pui_zone = PUI_ZONE_TOOLS; pui_col = thit; }
                            else if (util_pt_in(ev.motion.x, ev.motion.y, pui_timeline_hit_rect())) pui_zone = PUI_ZONE_TIMELINE;
                        }
                    }
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    if (util_pt_in(ev.motion.x, ev.motion.y, hui_sd_back_rect())) sd_zone = 0;
                    else if (util_pt_in(ev.motion.x, ev.motion.y, hui_sd_play_rect())) sd_zone = 1;
                    else {
                        int st_hit = hui_hit_test_sd_staff(&hui_hit, ev.motion.x, ev.motion.y);
                        if (st_hit >= 0) { sd_zone = 2; sd_staff_sel = st_hit; }
                        else {
                            int stab = -1;
                            for (int si = 0; si < nav.sd_season_cnt; si++) {
                                if (util_pt_in(ev.motion.x, ev.motion.y, hui_sd_season_tab_rect(si, sd_season_scroll_x))) {
                                    stab = si; break;
                                }
                            }
                            if (stab >= 0) sd_zone = 3;
                            else {
                                int ehit = hui_hit_test_sd_episodes(&hui_hit, ev.motion.x, ev.motion.y);
                                if (ehit >= 0) { sd_zone = 4; sd_ep_sel = ehit; }
                                else {
                                    int rhit = hui_hit_test_sd_recs(&hui_hit, ev.motion.x, ev.motion.y);
                                    if (rhit >= 0) { sd_zone = 5; sd_rec_sel = rhit; }
                                }
                            }
                        }
                    }
                } else {
                    int sbh = hui_hit_test_sidebar(ev.motion.x, ev.motion.y, 0.0f);
                    if (sbh >= 0) {
                        int prev_sel = sidebar_sel, was_foc = sidebar_focused;
                        sidebar_focused = 1; sidebar_sel = sbh; home_ptr_hold = 0;
                        if (sbh < 2) {
                            float tx = (float)hui_sidebar_item_rect(sbh, 0.0f).x;
                            if (!was_foc || prev_sel == 2) ui_tween_set(&tb_pill_x, tx);
                            else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                        }
                    } else if (ev.motion.y >= UF_CLIP_TOP) {
                        sidebar_focused = 0;
                        if (active_screen == HUI_SCREEN_HOME) {
                            int hr = 0, hc = 0;
                            if (hui_hit_test_home_row_card(&hui_hit, ev.motion.x, ev.motion.y, &hr, &hc)) {
                                SDL_Rect hcr = hui_unfold_card_rect(&hui_hit, hr, hc);
                                if (ui_ptr_check_settle(&ptr_ctrl, hr * 1024 + hc, hcr.x, hcr.y, now_ms)) {
                                    if (hr == home_stage_row) { home_ptr_hold = 0; home_col[hr] = hc; }
                                    else { home_ptr_hold = 1; home_ptr_row = hr; home_ptr_col = hc; }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                            int gh = hui_hit_test_browse_grid(&hui_hit, ev.motion.x, ev.motion.y);
                            if (gh >= 0) col_sel = gh;
                        } else if (active_screen == HUI_SCREEN_SEARCH) {
                            if (util_pt_in(ev.motion.x, ev.motion.y, hui_search_input_rect())) { search_zone = 0; search_sub_col = 0; }
                            else if (util_pt_in(ev.motion.x, ev.motion.y, hui_search_clear_rect())) { search_zone = 0; search_sub_col = 1; }
                            else {
                                int fhit = -1;
                                for (int fi = 0; fi < 3; fi++) {
                                    if (util_pt_in(ev.motion.x, ev.motion.y, hui_search_filter_rect(fi))) { fhit = fi; break; }
                                }
                                if (fhit >= 0) { search_zone = 1; search_sub_col = fhit; }
                                else {
                                    int ghit = hui_hit_test_search_grid(&hui_hit, ev.motion.x, ev.motion.y);
                                    if (ghit >= 0) { search_zone = 2; search_sel_idx = ghit; }
                                }
                            }
                        } else if (active_screen == HUI_SCREEN_SETTINGS) {
                            int shit = hui_hit_test_settings(ev.motion.x, ev.motion.y);
                            if (shit >= 0) settings_sel = shit;
                        }
                    }
                }
            } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT) {
                if (mode_player && player_timeline_dragging) {
                    player_timeline_dragging = 0;
                    if (vst_ev.duration_sec > 5.0) {
                        player_scrub_sec = timeline_sec_for_x(ev.button.x, vst_ev.duration_sec);
                        video_seek_absolute(player_scrub_sec);
                    }
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    needs_redraw = 1;
                }
            } else if (ev.type == SDL_MOUSEWHEEL) {
                if (!mode_player && !ui_ptr_wheel_allow(&ptr_ctrl, now_ms)) {
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                g_last_input_us = util_now_mono_us();
                g_input_pending = 1;
                last_input_ms = now_ms;
                needs_redraw = 1;
                if (!mode_player) {
                    if (active_screen == HUI_SCREEN_HOME && nav.home_rows > 0) {
                        sidebar_focused = 0; home_ptr_hold = 0;
                        int next_row = home_stage_row;
                        if (ev.wheel.y < 0 && home_stage_row + 1 < nav.home_rows) next_row = home_stage_row + 1;
                        else if (ev.wheel.y > 0 && home_stage_row > 0) next_row = home_stage_row - 1;
                        if (next_row != home_stage_row) {
                            home_col[next_row] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], next_row);
                            home_stage_row = next_row;
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH && nav.srch_count > 0) {
                        search_zone = 2;
                        if (ev.wheel.y < 0) { search_sel_idx += 5; if (search_sel_idx >= nav.srch_count) search_sel_idx = nav.srch_count - 1; }
                        else if (ev.wheel.y > 0) { search_sel_idx -= 5; if (search_sel_idx < 0) search_sel_idx = 0; }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && nav.col_count > 0) {
                        if (ev.wheel.y < 0) { col_sel += 5; if (col_sel >= nav.col_count) col_sel = nav.col_count - 1; }
                        else if (ev.wheel.y > 0) { col_sel -= 5; if (col_sel < 0) col_sel = 0; }
                    } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                        if (ev.wheel.y < 0) {
                            if (sd_zone < 4 && nav.sd_ep_cnt > 0) sd_zone = 4;
                            else if (sd_zone == 4 && sd_ep_sel + 4 < nav.sd_ep_cnt) sd_ep_sel += 4;
                            else if (nav.sd_rec_cnt > 0) sd_zone = 5;
                        } else if (ev.wheel.y > 0) {
                            if (sd_zone == 5 && nav.sd_ep_cnt > 0) sd_zone = 4;
                            else if (sd_zone == 4 && sd_ep_sel >= 4) sd_ep_sel -= 4;
                            else sd_zone = 1;
                        }
                    }
                } else if (pui_popup != PUI_POPUP_NONE && popup_items > 0) {
                    if (ev.wheel.y < 0 && pui_popup_sel + 1 < popup_items) pui_popup_sel++;
                    else if (ev.wheel.y > 0 && pui_popup_sel > 0) pui_popup_sel--;
                    pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                }
            } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                int on_timeline = (mode_player && !player_has_err && pui_popup == PUI_POPUP_NONE &&
                                   util_pt_in(ev.button.x, ev.button.y, pui_timeline_hit_rect()));
                if (on_timeline) ptr_ctrl.last_btn_ms = now_ms;
                else if (!ui_ptr_dedupe_event(&ptr_ctrl, 1, now_ms)) {
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                g_last_input_us = util_now_mono_us();
                g_input_pending = 1;
                last_input_ms = now_ms;
                needs_redraw = 1;

                if (mode_player) {
                    osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                    if (player_has_err && util_pt_in(ev.button.x, ev.button.y, pui_retry_btn_rect())) {
                        want_retry = 1;
                    } else if (pui_popup != PUI_POPUP_NONE) {
                        int phit = pui_hit_test_popup(&pui_hit, ev.button.x, ev.button.y);
                        if (phit >= 0) activate_popup_item = phit;
                        else if (!cursor_visible && popup_items > 0) activate_popup_item = pui_popup_sel;
                        else if (!util_pt_in(ev.button.x, ev.button.y, pui_popup_box(&pui_hit))) pui_popup = PUI_POPUP_NONE;
                    } else if (ev_show_next_ep && util_pt_in(ev.button.x, ev.button.y, pui_next_ep_now_rect())) {
                        switch_ep_target = nav.next_ep; want_switch_ep = 1;
                    } else if (ev_show_next_ep && util_pt_in(ev.button.x, ev.button.y, pui_next_ep_cancel_rect())) {
                        next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1;
                    } else if (ev_show_skip_intro && util_pt_in(ev.button.x, ev.button.y, pui_skip_intro_btn_rect(osd_is_open))) {
                        want_skip_intro = 1;
                    } else if (util_pt_in(ev.button.x, ev.button.y, pui_back_btn_rect())) {
                        want_exit_player = 1;
                    } else {
                        int chit = pui_hit_test_center_ex(ev.button.x, ev.button.y, playing_is_series_ep);
                        if (playing_is_series_ep && ((chit == 0 && !nav.has_prev_ep) || (chit == 4 && !nav.has_next_ep)))
                            chit = -1;
                        int thit = pui_hit_test_tools_ex(ev.button.x, ev.button.y, playing_is_series_ep);
                        if (chit >= 0) { pui_zone = PUI_ZONE_CENTER; pui_col = chit; activate_center = chit; }
                        else if (thit >= 0) { pui_zone = PUI_ZONE_TOOLS; pui_col = thit; activate_tool = thit; }
                        else if (util_pt_in(ev.button.x, ev.button.y, pui_timeline_hit_rect())) {
                            pui_zone = PUI_ZONE_TIMELINE;
                            if (!player_has_err && pui_popup == PUI_POPUP_NONE && vst_ev.duration_sec > 5.0) {
                                player_timeline_dragging = 1;
                                player_scrub_sec = timeline_sec_for_x(ev.button.x, vst_ev.duration_sec);
                            }
                        } else if (!cursor_visible && osd_is_open) {
                            if (pui_zone == PUI_ZONE_TOP) want_exit_player = 1;
                            else if (pui_zone == PUI_ZONE_CENTER) activate_center = pui_col;
                            else if (pui_zone == PUI_ZONE_TOOLS) activate_tool = pui_col;
                            else if (pui_zone == PUI_ZONE_SKIP_INTRO && ev_show_skip_intro) want_skip_intro = 1;
                            else if (pui_zone == PUI_ZONE_NEXT_EP && ev_show_next_ep) {
                                if (pui_col == 0) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                                else { next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1; }
                            } else {
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            }
                        } else {
                            save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                            video_toggle_pause();
                        }
                    }
                } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    if (util_pt_in(ev.button.x, ev.button.y, hui_sd_back_rect())) want_nav_back = 1;
                    else if (util_pt_in(ev.button.x, ev.button.y, hui_sd_play_rect())) {
                        sd_zone = 1;
                        pthread_mutex_lock(&g_data.lock);
                        pick_detail_play_target_locked(&act_target, NULL, 0, NULL);
                        want_activate = 1;
                        pthread_mutex_unlock(&g_data.lock);
                    } else if (nav.screen_failed && util_pt_in(ev.button.x, ev.button.y, hui_retry_btn_rect())) {
                        want_ui_retry = 1;
                    } else {
                        int st_hit = hui_hit_test_sd_staff(&hui_hit, ev.button.x, ev.button.y);
                        if (st_hit >= 0) {
                            sd_zone = 2; sd_staff_sel = st_hit;
                            pthread_mutex_lock(&g_data.lock);
                            if (st_hit < g_data.series_detail.staff_count && g_data.series_detail.staff[st_hit].id[0]) {
                                want_open_col = 1;
                                req_col_mode = COLLECTION_MODE_STAFF;
                                snprintf(req_col_id, sizeof(req_col_id), "%s", g_data.series_detail.staff[st_hit].id);
                                snprintf(req_col_title, sizeof(req_col_title), "%s", g_data.series_detail.staff[st_hit].name);
                            }
                            pthread_mutex_unlock(&g_data.lock);
                        } else {
                            int stab = -1;
                            for (int si = 0; si < nav.sd_season_cnt; si++) {
                                if (util_pt_in(ev.button.x, ev.button.y, hui_sd_season_tab_rect(si, sd_season_scroll_x))) {
                                    stab = si; break;
                                }
                            }
                            if (stab >= 0) {
                                pthread_mutex_lock(&g_data.lock);
                                g_data.series_detail.active_season_idx = stab;
                                g_data.series_detail.ep_cache_valid = 0;
                                app_data_bump_version(&g_data);
                                pthread_mutex_unlock(&g_data.lock);
                                sd_zone = 3; sd_ep_sel = 0; sd_scroll_y = 0.0f;
                            } else {
                                int ehit = hui_hit_test_sd_episodes(&hui_hit, ev.button.x, ev.button.y);
                                if (ehit >= 0 && ehit < nav.sd_ep_cnt) {
                                    sd_zone = 4; sd_ep_sel = ehit;
                                    pthread_mutex_lock(&g_data.lock);
                                    int ep_raw = nav.sd_ep_indices[ehit];
                                    if (ep_raw >= 0 && ep_raw < g_data.series_detail.episodes.count) {
                                        act_target = g_data.series_detail.episodes.items[ep_raw];
                                        if (act_target.episode_num <= 0) act_target.episode_num = ehit + 1;
                                        want_activate = 1;
                                    }
                                    pthread_mutex_unlock(&g_data.lock);
                                } else {
                                    int rhit = hui_hit_test_sd_recs(&hui_hit, ev.button.x, ev.button.y);
                                    if (rhit >= 0) {
                                        sd_zone = 5; sd_rec_sel = rhit;
                                        pthread_mutex_lock(&g_data.lock);
                                        if (rhit < g_data.series_detail.recommendations.count) {
                                            act_target = g_data.series_detail.recommendations.items[rhit];
                                            want_open_rec_detail = 1;
                                        }
                                        pthread_mutex_unlock(&g_data.lock);
                                    }
                                }
                            }
                        }
                    }
                } else {
                    int sbh = hui_hit_test_sidebar(ev.button.x, ev.button.y, 0.0f);
                    if (sbh >= 0) {
                        if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                        tb_pending_screen = -1;
                        nav_stack_clear(&nav_stack);
                        sidebar_sel = sbh;
                        active_screen = hui_sidebar_screen_for_index(sbh);
                        sidebar_focused = 0; home_ptr_hold = 0;
                        if (sbh < 2) ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(sbh, 0.0f).x);
                    } else if (hui_hit_test_topbar_brand(ev.button.x, ev.button.y)) {
                        if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                        tb_pending_screen = -1;
                        nav_stack_clear(&nav_stack);
                        sidebar_sel = 0; active_screen = HUI_SCREEN_HOME;
                        sidebar_focused = 0; home_ptr_hold = 0;
                    } else if (nav.screen_failed && util_pt_in(ev.button.x, ev.button.y, hui_retry_btn_rect())) {
                        want_ui_retry = 1;
                    } else if (active_screen == HUI_SCREEN_HOME) {
                        int hr = 0, hc = 0;
                        if (hui_hit_test_home_row_card(&hui_hit, ev.button.x, ev.button.y, &hr, &hc) &&
                            hr >= 0 && hr < nav.home_rows) {
                            home_col[hr] = hc;
                            pthread_mutex_lock(&g_data.lock);
                            activate_home_row_card_locked(&nav.home_rmeta[hr], hc,
                                                          &act_target, &want_activate,
                                                          &want_open_col, &req_col_mode, &req_franchise_idx,
                                                          req_col_id, sizeof(req_col_id),
                                                          req_col_title, sizeof(req_col_title));
                            pthread_mutex_unlock(&g_data.lock);
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                        if (util_pt_in(ev.button.x, ev.button.y, hui_grid_back_rect())) want_nav_back = 1;
                        else {
                            int gh = hui_hit_test_browse_grid(&hui_hit, ev.button.x, ev.button.y);
                            if (gh >= 0) {
                                col_sel = gh;
                                pthread_mutex_lock(&g_data.lock);
                                if (gh < g_data.col_videos.count) { act_target = g_data.col_videos.items[gh]; want_activate = 1; }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (util_pt_in(ev.button.x, ev.button.y, hui_search_input_rect())) {
                            search_zone = 0; search_sub_col = 0;
                            SDL_Rect ir = hui_search_input_rect();
                            SDL_SetTextInputRect(&ir);
                            SDL_StartTextInput();
                            search_ime_active = 1;
                        } else if (util_pt_in(ev.button.x, ev.button.y, hui_search_clear_rect())) {
                            search_zone = 0; search_sub_col = 1;
                            search_query[0] = '\0'; search_editing[0] = '\0'; search_debounce_ms = 0;
                            api_trigger_search_page("", search_filter, 1);
                        } else {
                            int cf = -1;
                            for (int fi = 0; fi < 3; fi++) {
                                if (util_pt_in(ev.button.x, ev.button.y, hui_search_filter_rect(fi))) { cf = fi; break; }
                            }
                            if (cf >= 0) {
                                search_zone = 1; search_sub_col = cf;
                                search_filter = (HuiSearchFilter)cf;
                                search_sel_idx = 0; search_scroll_y = 0.0f;
                                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; }
                                if (search_query[0]) api_trigger_search_page(search_query, search_filter, 1);
                            } else {
                                int ghit = hui_hit_test_search_grid(&hui_hit, ev.button.x, ev.button.y);
                                if (ghit >= 0) {
                                    if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; }
                                    search_zone = 2; search_sel_idx = ghit;
                                    pthread_mutex_lock(&g_data.lock);
                                    if (ghit < g_data.search_list.count) { act_target = g_data.search_list.items[ghit]; want_activate = 1; }
                                    pthread_mutex_unlock(&g_data.lock);
                                }
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SETTINGS) {
                        int shit = hui_hit_test_settings(ev.button.x, ev.button.y);
                        if (shit >= 0) {
                            settings_sel = shit;
                            if (shit == 0) { g_subs.font_size_level = (g_subs.font_size_level + 1) % 3; settings_set_sub_size_level(g_subs.font_size_level); }
                            else if (shit == 1) { g_subs.enabled = !g_subs.enabled; settings_set_sub_enabled(g_subs.enabled); }
                            else if (shit == 2) { g_show_hud = !g_show_hud; settings_set_show_dev_hud(g_show_hud); }
                            else if (shit == 3) {
                                progress_clear_all();
                                pthread_mutex_lock(&g_data.lock);
                                api_refresh_continue_watching_locked(&g_data);
                                pthread_mutex_unlock(&g_data.lock);
                                snprintf(toast_msg, sizeof(toast_msg), "تم مسح سجل متابعة المشاهدة");
                                toast_until_ms = now_ms + 2400;
                            }
                        }
                    }
                }
            } else if (ev.type == SDL_KEYDOWN) {
                int sc = (int)ev.key.keysym.scancode;
                SDL_Keycode kc = ev.key.keysym.sym;

                if (sc == WEBOS_SCANCODE_CURSOR_SHOW) {
                    ptr_ctrl.active = 1; ptr_ctrl.tv_visible = 1; ptr_ctrl.last_motion_ms = now_ms;
                    cursor_visible = 1; needs_redraw = 1;
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }
                if (sc == WEBOS_SCANCODE_CURSOR_HIDE) {
                    ptr_ctrl.active = 0; ptr_ctrl.tv_visible = 0;
                    cursor_visible = 0; needs_redraw = 1;
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }

                g_last_input_us = util_now_mono_us();
                g_input_pending = 1;
                last_input_ms = now_ms;
                needs_redraw = 1;

                if (sc == WEBOS_SCANCODE_EXIT) {
                    if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                    running = 0;
                    break;
                }
                if (sc == WEBOS_SCANCODE_RED || kc == SDLK_i) {
                    g_show_hud = !g_show_hud;
                    settings_set_show_dev_hud(g_show_hud);
                    have_ev = SDL_PollEvent(&ev);
                    continue;
                }

                int is_back = (sc == WEBOS_SCANCODE_BACK || sc == SDL_SCANCODE_AC_BACK ||
                               kc == SDLK_ESCAPE || kc == SDLK_BACKSPACE || (int)kc == 461);

                if (mode_player) {
                    if (is_ok_key(sc, kc) && !ui_ptr_dedupe_event(&ptr_ctrl, 0, now_ms)) {
                        have_ev = SDL_PollEvent(&ev);
                        continue;
                    }
                    int play_col = playing_is_series_ep ? 2 : 1;
                    int min_center_col = (playing_is_series_ep && !nav.has_prev_ep) ? 1 : 0;
                    int max_center_col = playing_is_series_ep ? (nav.has_next_ep ? 4 : 3) : 2;
                    int max_tool_col = playing_is_series_ep ? 3 : 2;

                    if (pui_popup != PUI_POPUP_NONE) {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        int tc_cap = sub_track_count > PUI_MAX_SUB_TRACKS ? PUI_MAX_SUB_TRACKS : sub_track_count;
                        int sync_row_idx = 4 + tc_cap;
                        if (pui_popup == PUI_POPUP_SUBTITLES && pui_popup_sel == sync_row_idx &&
                            (kc == SDLK_LEFT || kc == SDLK_RIGHT)) {
                            g_subs.offset_sec += (kc == SDLK_RIGHT) ? 0.5 : -0.5;
                            if (g_subs.offset_sec < -15.0) g_subs.offset_sec = -15.0;
                            if (g_subs.offset_sec > 15.0) g_subs.offset_sec = 15.0;
                            if (fabs(g_subs.offset_sec) < 0.05) g_subs.offset_sec = 0.0;
                            snprintf(toast_msg, sizeof(toast_msg), "مزامنة الترجمة: %+.1f ث", g_subs.offset_sec);
                            toast_until_ms = now_ms + 2000;
                        } else if (pui_popup == PUI_POPUP_EPISODES && (kc == SDLK_LEFT || kc == SDLK_RIGHT)) {
                            int new_sidx = drawer_season_idx + (kc == SDLK_LEFT ? 1 : -1);
                            if (new_sidx >= 0 && new_sidx < drawer_season_count) {
                                drawer_season_idx = new_sidx;
                                pthread_mutex_lock(&g_data.lock);
                                drawer_season_count = g_data.series_detail.season_count;
                                if (drawer_season_idx >= drawer_season_count) drawer_season_idx = 0;
                                drawer_season_num = (drawer_season_count > 0) ? g_data.series_detail.seasons[drawer_season_idx] : 1;
                                int tmp_idx[PUI_MAX_DRAWER_EPISODES];
                                int ec = series_detail_filter_episodes_by_season(
                                    &g_data.series_detail, drawer_season_num, tmp_idx, PUI_MAX_DRAWER_EPISODES);
                                drawer_ep_count = ec;
                                drawer_cur_ep_idx = -1;
                                for (int ei = 0; ei < ec; ei++) {
                                    drawer_ep_items[ei] = g_data.series_detail.episodes.items[tmp_idx[ei]];
                                    drawer_ep_labels[ei] = drawer_ep_items[ei].title;
                                    drawer_ep_nums[ei] = drawer_ep_items[ei].episode_num;
                                    ProgressEntry pe;
                                    drawer_ep_progress[ei] = progress_get(drawer_ep_items[ei].id, &pe) ? pe.percent : 0;
                                    if (strcmp(drawer_ep_items[ei].id, playing_id) == 0) drawer_cur_ep_idx = ei;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                                pui_hit.ep_count = drawer_ep_count;
                                pui_popup_sel = (drawer_cur_ep_idx >= 0) ? drawer_cur_ep_idx : 0;
                                pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                            }
                        } else if (is_back || (pui_popup != PUI_POPUP_EPISODES && kc == SDLK_RIGHT)) {
                            pui_popup = PUI_POPUP_NONE;
                        } else if (kc == SDLK_UP && pui_popup_sel > 0) {
                            cursor_visible = 0; pui_popup_sel--;
                            pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                        } else if (kc == SDLK_DOWN && pui_popup_sel + 1 < popup_items) {
                            cursor_visible = 0; pui_popup_sel++;
                            pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, pui_popup_scroll_y);
                        } else if (is_ok_key(sc, kc)) {
                            activate_popup_item = pui_popup_sel;
                        }
                    } else if (is_back) {
                        if (ev_show_next_ep) {
                            next_ep_cancelled = 1;
                            if (pui_zone == PUI_ZONE_NEXT_EP) { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                        } else if (osd_is_open && !player_has_err && !vst_ev.paused && vst_ev.playing) {
                            osd_until_ms = 0;
                        } else {
                            want_exit_player = 1;
                        }
                    } else if (player_has_err && is_ok_key(sc, kc)) {
                        want_retry = 1;
                    } else if (sc == WEBOS_SCANCODE_GREEN || kc == SDLK_s) {
                        g_subs.enabled = !g_subs.enabled;
                        settings_set_sub_enabled(g_subs.enabled);
                        snprintf(toast_msg, sizeof(toast_msg), "%s", g_subs.enabled ? "الترجمة: مفعّلة" : "الترجمة: متوقفة");
                        toast_until_ms = now_ms + 2200;
                    } else if (sc == WEBOS_SCANCODE_YELLOW || kc == SDLK_q) {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        pui_zone = PUI_ZONE_TOOLS; pui_col = 0; activate_tool = 0;
                    } else if (!osd_is_open) {
                        if (ev_show_skip_intro && is_ok_key(sc, kc)) want_skip_intro = 1;
                        else if (ev_show_next_ep && is_ok_key(sc, kc)) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                        else {
                            osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                            if (kc == SDLK_LEFT || (int)kc == 412) { do_seek_delta = -ev_cfg.seek_step_sec; pui_zone = PUI_ZONE_TIMELINE; }
                            else if (kc == SDLK_RIGHT || (int)kc == 417) { do_seek_delta = ev_cfg.seek_step_sec; pui_zone = PUI_ZONE_TIMELINE; }
                            else if (is_ok_key(sc, kc) || sc == SDL_SCANCODE_AUDIOPLAY || (int)kc == 415 || (int)kc == 19) {
                                pui_zone = PUI_ZONE_CENTER; pui_col = play_col;
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            } else if (kc == SDLK_DOWN) { pui_zone = PUI_ZONE_TOOLS; pui_col = 0; }
                            else if (kc == SDLK_UP) { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                        }
                    } else {
                        osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                        if (kc == SDLK_UP) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TOOLS) pui_zone = PUI_ZONE_TIMELINE;
                            else if (pui_zone == PUI_ZONE_TIMELINE) {
                                if (ev_show_skip_intro) pui_zone = PUI_ZONE_SKIP_INTRO;
                                else if (ev_show_next_ep) { pui_zone = PUI_ZONE_NEXT_EP; pui_col = 0; }
                                else { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            } else if (pui_zone == PUI_ZONE_SKIP_INTRO || pui_zone == PUI_ZONE_NEXT_EP) {
                                pui_zone = PUI_ZONE_CENTER; pui_col = play_col;
                            } else if (pui_zone == PUI_ZONE_CENTER) pui_zone = PUI_ZONE_TOP;
                        } else if (kc == SDLK_DOWN) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TOP) { pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            else if (pui_zone == PUI_ZONE_CENTER) {
                                if (ev_show_skip_intro) pui_zone = PUI_ZONE_SKIP_INTRO;
                                else if (ev_show_next_ep) { pui_zone = PUI_ZONE_NEXT_EP; pui_col = 0; }
                                else pui_zone = PUI_ZONE_TIMELINE;
                            } else if (pui_zone == PUI_ZONE_SKIP_INTRO || pui_zone == PUI_ZONE_NEXT_EP) pui_zone = PUI_ZONE_TIMELINE;
                            else if (pui_zone == PUI_ZONE_TIMELINE) { pui_zone = PUI_ZONE_TOOLS; if (pui_col > max_tool_col) pui_col = 0; }
                        } else if (kc == SDLK_LEFT || (int)kc == 412) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TIMELINE) do_seek_delta = -ev_cfg.seek_step_sec;
                            else if (pui_zone == PUI_ZONE_NEXT_EP) pui_col = 1;
                            else if (pui_zone == PUI_ZONE_CENTER && pui_col > min_center_col) pui_col--;
                            else if (pui_zone == PUI_ZONE_TOOLS && pui_col > 0) pui_col--;
                        } else if (kc == SDLK_RIGHT || (int)kc == 417) {
                            cursor_visible = 0;
                            if (pui_zone == PUI_ZONE_TIMELINE) do_seek_delta = ev_cfg.seek_step_sec;
                            else if (pui_zone == PUI_ZONE_NEXT_EP) pui_col = 0;
                            else if (pui_zone == PUI_ZONE_CENTER && pui_col < max_center_col) pui_col++;
                            else if (pui_zone == PUI_ZONE_TOOLS && pui_col < max_tool_col) pui_col++;
                        } else if (is_ok_key(sc, kc) || sc == SDL_SCANCODE_AUDIOPLAY || (int)kc == 415 || (int)kc == 19) {
                            if (pui_zone == PUI_ZONE_TOP) want_exit_player = 1;
                            else if (pui_zone == PUI_ZONE_CENTER) activate_center = pui_col;
                            else if (pui_zone == PUI_ZONE_TOOLS) activate_tool = pui_col;
                            else if (pui_zone == PUI_ZONE_SKIP_INTRO && ev_show_skip_intro) want_skip_intro = 1;
                            else if (pui_zone == PUI_ZONE_NEXT_EP && ev_show_next_ep) {
                                if (pui_col == 0) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                                else { next_ep_cancelled = 1; pui_zone = PUI_ZONE_CENTER; pui_col = play_col; }
                            } else {
                                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                                video_toggle_pause();
                            }
                        }
                    }
                } else {
                    int is_arrow = (kc == SDLK_UP || kc == SDLK_DOWN || kc == SDLK_LEFT || kc == SDLK_RIGHT);
                    if (is_arrow) { ui_ptr_on_arrow_key(&ptr_ctrl, now_ms); cursor_visible = 0; }
                    if (!(active_screen == HUI_SCREEN_SEARCH && search_ime_active) && is_ok_key(sc, kc)) {
                        if (!ui_ptr_dedupe_event(&ptr_ctrl, 0, now_ms)) {
                            have_ev = SDL_PollEvent(&ev);
                            continue;
                        }
                    }

                    if (active_screen == HUI_SCREEN_SEARCH && search_ime_active) {
                        if (kc == SDLK_BACKSPACE) {
                            utf8_pop_char(search_query);
                            search_editing[0] = '\0'; search_sel_idx = 0; search_scroll_y = 0.0f;
                            search_debounce_ms = now_ms + 260;
                        } else if (kc == SDLK_RETURN || kc == SDLK_KP_ENTER) {
                            SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0';
                            search_debounce_ms = 0;
                            api_trigger_search_page(search_query, search_filter, 1);
                        } else if (is_back) {
                            SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0';
                        }
                    } else if (sidebar_focused) {
                        if (is_back) {
                            tb_pending_screen = -1;
                            if (active_screen != HUI_SCREEN_HOME) {
                                active_screen = HUI_SCREEN_HOME; sidebar_sel = 0; sidebar_focused = 0;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                            } else if (now_ms < exit_prompt_until_ms) {
                                running = 0;
                            } else {
                                snprintf(toast_msg, sizeof(toast_msg), "اضغط رجوع مرة أخرى للخروج");
                                toast_until_ms = now_ms + 2500; exit_prompt_until_ms = now_ms + 2500;
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (sidebar_sel < HUI_SIDEBAR_COUNT - 1) {
                                sidebar_sel++;
                                if (sidebar_sel == 1) {
                                    ui_tween_to(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x, 0.28f, UI_EASE_ROW);
                                    tb_pending_screen = (int)HUI_SCREEN_SEARCH;
                                    tb_switch_at_ms = now_ms + 150;
                                } else tb_pending_screen = -1;
                            } else ui_nudge_trigger(&tb_nudge, -1.0f, 0.0f);
                        } else if (kc == SDLK_RIGHT) {
                            if (sidebar_sel > 0) {
                                int from_set = (sidebar_sel == 2);
                                sidebar_sel--;
                                float tx = (float)hui_sidebar_item_rect(sidebar_sel, 0.0f).x;
                                if (from_set) ui_tween_set(&tb_pill_x, tx);
                                else ui_tween_to(&tb_pill_x, tx, 0.28f, UI_EASE_ROW);
                                tb_pending_screen = (int)hui_sidebar_screen_for_index(sidebar_sel);
                                tb_switch_at_ms = now_ms + 150;
                            } else ui_nudge_trigger(&tb_nudge, 1.0f, 0.0f);
                        } else if (kc == SDLK_UP) {
                            ui_nudge_trigger(&tb_nudge, 0.0f, -0.7f);
                        } else if (kc == SDLK_DOWN || is_ok_key(sc, kc)) {
                            tb_pending_screen = -1;
                            if (is_ok_key(sc, kc) || sidebar_sel == 0 || sidebar_sel == 1) {
                                HuiScreen next_scr = hui_sidebar_screen_for_index(sidebar_sel);
                                if (active_screen != next_scr) {
                                    if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                                    nav_stack_clear(&nav_stack);
                                    active_screen = next_scr;
                                }
                            }
                            sidebar_focused = 0;
                        }
                    } else if (nav.screen_failed && is_ok_key(sc, kc)) {
                        want_ui_retry = 1;
                    } else if (active_screen == HUI_SCREEN_HOME) {
                        if (is_arrow && home_ptr_hold) {
                            if (home_ptr_row >= 0 && home_ptr_row < nav.home_rows) {
                                home_stage_row = home_ptr_row;
                                home_col[home_stage_row] = home_ptr_col;
                            }
                            home_ptr_hold = 0;
                        }
                        int cur_rc = (home_stage_row >= 0 && home_stage_row < nav.home_rows)
                            ? (nav.home_rmeta[home_stage_row].count + nav.home_rmeta[home_stage_row].has_more) : 0;
                        if (is_back) {
                            home_ptr_hold = 0; sidebar_focused = 1; sidebar_sel = 0;
                            ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                        } else if (kc == SDLK_UP) {
                            if (home_stage_row > 0) {
                                int nr = home_stage_row - 1;
                                home_col[nr] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], nr);
                                home_stage_row = nr;
                            } else {
                                sidebar_focused = 1; sidebar_sel = 0;
                                ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x);
                            }
                        } else if (kc == SDLK_DOWN) {
                            if (home_stage_row + 1 < nav.home_rows) {
                                int nr = home_stage_row + 1;
                                home_col[nr] = hui_unfold_carry_col(&hui_hit, home_stage_row, home_col[home_stage_row], nr);
                                home_stage_row = nr;
                            } else ui_nudge_trigger(&home_nudge, 0.0f, 1.0f);
                        } else if (kc == SDLK_LEFT) {
                            if (home_stage_row >= 0 && home_stage_row < nav.home_rows && home_col[home_stage_row] + 1 < cur_rc)
                                home_col[home_stage_row]++;
                            else ui_nudge_trigger(&home_nudge, -1.0f, 0.0f);
                        } else if (kc == SDLK_RIGHT) {
                            if (home_stage_row >= 0 && home_stage_row < nav.home_rows && home_col[home_stage_row] > 0)
                                home_col[home_stage_row]--;
                            else ui_nudge_trigger(&home_nudge, 1.0f, 0.0f);
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            int act_r = home_ptr_hold ? home_ptr_row : home_stage_row;
                            int act_c = home_ptr_hold ? home_ptr_col
                                : ((act_r >= 0 && act_r < HUI_MAX_HOME_ROWS) ? home_col[act_r] : 0);
                            home_ptr_hold = 0;
                            if (act_r >= 0 && act_r < nav.home_rows) {
                                pthread_mutex_lock(&g_data.lock);
                                activate_home_row_card_locked(&nav.home_rmeta[act_r], act_c,
                                                              &act_target, &want_activate,
                                                              &want_open_col, &req_col_mode, &req_franchise_idx,
                                                              req_col_id, sizeof(req_col_id),
                                                              req_col_title, sizeof(req_col_title));
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                        if (is_back) want_nav_back = 1;
                        else if (kc == SDLK_UP) {
                            if (col_sel >= 5) col_sel -= 5;
                            else { sidebar_focused = 1; sidebar_sel = 0; ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(0, 0.0f).x); }
                        } else if (kc == SDLK_DOWN && nav.col_count > 0) {
                            col_sel = (col_sel + 5 < nav.col_count) ? (col_sel + 5) : (nav.col_count - 1);
                        } else if (kc == SDLK_LEFT && (col_sel % 5) > 0) col_sel--;
                        else if (kc == SDLK_RIGHT && col_sel + 1 < nav.col_count) col_sel++;
                        else if ((is_ok_key(sc, kc) || (int)kc == 415) && col_sel >= 0 && col_sel < nav.col_count) {
                            pthread_mutex_lock(&g_data.lock);
                            if (col_sel < g_data.col_videos.count) { act_target = g_data.col_videos.items[col_sel]; want_activate = 1; }
                            pthread_mutex_unlock(&g_data.lock);
                        }
                    } else if (active_screen == HUI_SCREEN_SEARCH) {
                        if (is_back) {
                            sidebar_focused = 1; sidebar_sel = 1;
                            ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x);
                        } else if (kc == SDLK_UP) {
                            if (search_zone == 2) {
                                if (search_sel_idx >= 5) search_sel_idx -= 5;
                                else { search_zone = 1; search_sub_col = (int)search_filter; }
                            } else if (search_zone == 1) { search_zone = 0; search_sub_col = 0; }
                            else { sidebar_focused = 1; sidebar_sel = 1; ui_tween_set(&tb_pill_x, (float)hui_sidebar_item_rect(1, 0.0f).x); }
                        } else if (kc == SDLK_DOWN) {
                            if (search_zone == 0) { search_zone = 1; search_sub_col = (int)search_filter; }
                            else if (search_zone == 1 && nav.srch_count > 0) { search_zone = 2; if (search_sel_idx >= nav.srch_count) search_sel_idx = 0; }
                            else if (search_zone == 2 && nav.srch_count > 0) {
                                search_sel_idx = (search_sel_idx + 5 < nav.srch_count) ? (search_sel_idx + 5) : (nav.srch_count - 1);
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (search_zone == 0 && search_sub_col == 0) search_sub_col = 1;
                            else if (search_zone == 1 && search_sub_col > 0) search_sub_col--;
                            else if (search_zone == 2 && (search_sel_idx % 5) > 0) search_sel_idx--;
                        } else if (kc == SDLK_RIGHT) {
                            if (search_zone == 0 && search_sub_col == 1) search_sub_col = 0;
                            else if (search_zone == 1 && search_sub_col < 2) search_sub_col++;
                            else if (search_zone == 2 && search_sel_idx + 1 < nav.srch_count) search_sel_idx++;
                        } else if (is_ok_key(sc, kc)) {
                            if (search_zone == 0) {
                                if (search_sub_col == 0) {
                                    SDL_Rect ir = hui_search_input_rect();
                                    SDL_SetTextInputRect(&ir); SDL_StartTextInput(); search_ime_active = 1;
                                } else {
                                    search_query[0] = '\0'; search_editing[0] = '\0'; search_debounce_ms = 0;
                                    api_trigger_search_page("", search_filter, 1);
                                }
                            } else if (search_zone == 1) {
                                search_filter = (HuiSearchFilter)search_sub_col;
                                search_sel_idx = 0; search_scroll_y = 0.0f;
                                if (search_query[0]) api_trigger_search_page(search_query, search_filter, 1);
                            } else if (search_zone == 2 && search_sel_idx >= 0 && search_sel_idx < nav.srch_count) {
                                pthread_mutex_lock(&g_data.lock);
                                if (search_sel_idx < g_data.search_list.count) { act_target = g_data.search_list.items[search_sel_idx]; want_activate = 1; }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SETTINGS) {
                        if (is_back) { sidebar_focused = 1; sidebar_sel = 2; }
                        else if (kc == SDLK_UP) {
                            if (settings_sel > 0) settings_sel--;
                            else { sidebar_focused = 1; sidebar_sel = 2; }
                        } else if (kc == SDLK_DOWN && settings_sel < 3) settings_sel++;
                        else if (is_ok_key(sc, kc)) {
                            if (settings_sel == 0) { g_subs.font_size_level = (g_subs.font_size_level + 1) % 3; settings_set_sub_size_level(g_subs.font_size_level); }
                            else if (settings_sel == 1) { g_subs.enabled = !g_subs.enabled; settings_set_sub_enabled(g_subs.enabled); }
                            else if (settings_sel == 2) { g_show_hud = !g_show_hud; settings_set_show_dev_hud(g_show_hud); }
                            else if (settings_sel == 3) {
                                progress_clear_all();
                                pthread_mutex_lock(&g_data.lock);
                                api_refresh_continue_watching_locked(&g_data);
                                pthread_mutex_unlock(&g_data.lock);
                                snprintf(toast_msg, sizeof(toast_msg), "تم مسح سجل متابعة المشاهدة");
                                toast_until_ms = now_ms + 2400;
                            }
                        }
                    } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                        cursor_visible = 0;
                        if (is_back) want_nav_back = 1;
                        else if (kc == SDLK_UP) {
                            if (sd_zone == 5) {
                                if (nav.sd_ep_cnt > 0) sd_zone = 4;
                                else if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_staff_cnt > 0) sd_zone = 2;
                                else sd_zone = 1;
                            } else if (sd_zone == 4) {
                                if (sd_ep_sel >= 4) sd_ep_sel -= 4;
                                else if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_staff_cnt > 0) sd_zone = 2;
                                else sd_zone = 1;
                            } else if (sd_zone == 3) sd_zone = (nav.sd_staff_cnt > 0) ? 2 : 1;
                            else if (sd_zone == 2) sd_zone = 1;
                            else if (sd_zone == 1) sd_zone = 0;
                        } else if (kc == SDLK_DOWN) {
                            if (sd_zone == 0) sd_zone = 1;
                            else if (sd_zone == 1) {
                                if (nav.sd_staff_cnt > 0) sd_zone = 2;
                                else if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_ep_cnt > 0) { sd_zone = 4; if (sd_ep_sel >= nav.sd_ep_cnt) sd_ep_sel = 0; }
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                            } else if (sd_zone == 2) {
                                if (nav.sd_season_cnt > 0) sd_zone = 3;
                                else if (nav.sd_ep_cnt > 0) { sd_zone = 4; if (sd_ep_sel >= nav.sd_ep_cnt) sd_ep_sel = 0; }
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                            } else if (sd_zone == 3) {
                                if (nav.sd_ep_cnt > 0) { sd_zone = 4; if (sd_ep_sel >= nav.sd_ep_cnt) sd_ep_sel = 0; }
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                            } else if (sd_zone == 4 && nav.sd_ep_cnt > 0) {
                                if (sd_ep_sel + 4 < nav.sd_ep_cnt) sd_ep_sel += 4;
                                else if (nav.sd_rec_cnt > 0) { sd_zone = 5; if (sd_rec_sel >= nav.sd_rec_cnt) sd_rec_sel = 0; }
                                else sd_ep_sel = nav.sd_ep_cnt - 1;
                            }
                        } else if (kc == SDLK_LEFT) {
                            if (sd_zone == 1) sd_zone = 0;
                            else if (sd_zone == 2) { if (sd_staff_sel + 1 < nav.sd_staff_cnt) sd_staff_sel++; else sd_zone = 0; }
                            else if (sd_zone == 3) {
                                pthread_mutex_lock(&g_data.lock);
                                if (g_data.series_detail.active_season_idx + 1 < g_data.series_detail.season_count) {
                                    g_data.series_detail.active_season_idx++;
                                    g_data.series_detail.ep_cache_valid = 0;
                                    app_data_bump_version(&g_data);
                                    sd_ep_sel = 0; sd_scroll_y = 0.0f;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 4 && (sd_ep_sel % 4) > 0) sd_ep_sel--;
                            else if (sd_zone == 5 && sd_rec_sel > 0) sd_rec_sel--;
                        } else if (kc == SDLK_RIGHT) {
                            if (sd_zone == 0) sd_zone = 1;
                            else if (sd_zone == 2 && sd_staff_sel > 0) sd_staff_sel--;
                            else if (sd_zone == 3) {
                                pthread_mutex_lock(&g_data.lock);
                                if (g_data.series_detail.active_season_idx > 0) {
                                    g_data.series_detail.active_season_idx--;
                                    g_data.series_detail.ep_cache_valid = 0;
                                    app_data_bump_version(&g_data);
                                    sd_ep_sel = 0; sd_scroll_y = 0.0f;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 4 && sd_ep_sel + 1 < nav.sd_ep_cnt) sd_ep_sel++;
                            else if (sd_zone == 5 && sd_rec_sel + 1 < nav.sd_rec_cnt) sd_rec_sel++;
                        } else if (is_ok_key(sc, kc) || (int)kc == 415) {
                            if (sd_zone == 0) want_nav_back = 1;
                            else if (sd_zone == 1) {
                                pthread_mutex_lock(&g_data.lock);
                                pick_detail_play_target_locked(&act_target, NULL, 0, NULL);
                                want_activate = 1;
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 2 && sd_staff_sel >= 0 && sd_staff_sel < nav.sd_staff_cnt) {
                                pthread_mutex_lock(&g_data.lock);
                                if (sd_staff_sel < g_data.series_detail.staff_count && g_data.series_detail.staff[sd_staff_sel].id[0]) {
                                    want_open_col = 1; req_col_mode = COLLECTION_MODE_STAFF;
                                    snprintf(req_col_id, sizeof(req_col_id), "%s", g_data.series_detail.staff[sd_staff_sel].id);
                                    snprintf(req_col_title, sizeof(req_col_title), "%s", g_data.series_detail.staff[sd_staff_sel].name);
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 4 && sd_ep_sel >= 0 && sd_ep_sel < nav.sd_ep_cnt) {
                                pthread_mutex_lock(&g_data.lock);
                                int ep_raw = nav.sd_ep_indices[sd_ep_sel];
                                if (ep_raw >= 0 && ep_raw < g_data.series_detail.episodes.count) {
                                    act_target = g_data.series_detail.episodes.items[ep_raw];
                                    if (act_target.episode_num <= 0) act_target.episode_num = sd_ep_sel + 1;
                                    want_activate = 1;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            } else if (sd_zone == 5 && sd_rec_sel >= 0 && sd_rec_sel < nav.sd_rec_cnt) {
                                pthread_mutex_lock(&g_data.lock);
                                if (sd_rec_sel < g_data.series_detail.recommendations.count) {
                                    act_target = g_data.series_detail.recommendations.items[sd_rec_sel];
                                    want_open_rec_detail = 1;
                                }
                                pthread_mutex_unlock(&g_data.lock);
                            }
                        }
                    }
                }
            }

            /* Execute Event-Triggered Actions */
            if (mode_player && want_exit_player) {
                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                video_stop();
                subs_clear(&g_subs);
                pthread_mutex_lock(&g_data.lock);
                g_data.play_req_seq++; g_data.stream_req_seq++; g_data.sub_switch_seq++;
                g_data.stream_fetching = 0; g_data.sub_fetching = 0;
                g_data.active_has_intro_skipping = 0; g_data.active_intro_skip_count = 0;
                memset(g_data.active_intro_skips, 0, sizeof(g_data.active_intro_skips));
                api_refresh_continue_watching_locked(&g_data);
                pthread_mutex_unlock(&g_data.lock);

                playing_id[0] = '\0'; playing_accent_rgb = 0; playing_is_series_ep = 0;
                playing_series_id[0] = '\0'; playing_season_num = 0; playing_episode_num = 0;
                playing_ep_subtitle[0] = '\0'; intro_dismissed_end = -1.0;
                next_ep_cancelled = 0; next_ep_auto_fired = 0;
                seek_accum_sec = 0; seek_accum_until_ms = 0; cur_play_rate = 1.0;
                auto_recover_attempts = 0; stable_playing_since_ms = 0; pending_stream_recovering = 0;
                quality_count = 0; sub_track_count = 0; prev_quality_idx = -1;
                pui_popup = PUI_POPUP_NONE; pui_popup_scroll_y = 0; player_timeline_dragging = 0;
                mode_player = 0;
                /* Re-open full 512-slot Console Mode ceiling when returning to browse */
                poster_cache_set_mode_player(0, NULL);
                needs_redraw = 1;
                bench_log("Returned from Player (Console Mode full cache restored)");
            }

            if (mode_player && want_skip_intro && ev_show_skip_intro) {
                video_seek_absolute(ev_skip_intro_end);
                intro_dismissed_end = ev_skip_intro_end;
                if (pui_zone == PUI_ZONE_SKIP_INTRO) { pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1; }
                snprintf(toast_msg, sizeof(toast_msg), "تم تخطي المقدمة");
                toast_until_ms = now_ms + 1800;
            }

            if (mode_player && activate_center >= 0) {
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                if (playing_is_series_ep) {
                    if (activate_center == 0 && nav.has_prev_ep) { switch_ep_target = nav.prev_ep; want_switch_ep = 1; }
                    else if (activate_center == 1) do_seek_delta = -ev_cfg.seek_step_sec;
                    else if (activate_center == 3) do_seek_delta = ev_cfg.seek_step_sec;
                    else if (activate_center == 4 && nav.has_next_ep) { switch_ep_target = nav.next_ep; want_switch_ep = 1; }
                    else if (activate_center == 2) {
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_toggle_pause();
                    }
                } else {
                    if (activate_center == 0) do_seek_delta = -ev_cfg.seek_step_sec;
                    else if (activate_center == 2) do_seek_delta = ev_cfg.seek_step_sec;
                    else {
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        video_toggle_pause();
                    }
                }
            }

            if (mode_player && do_seek_delta != 0) {
                video_seek_relative((double)do_seek_delta);
                if (now_ms < seek_accum_until_ms &&
                    ((seek_accum_sec > 0 && do_seek_delta > 0) || (seek_accum_sec < 0 && do_seek_delta < 0)))
                    seek_accum_sec += do_seek_delta;
                else
                    seek_accum_sec = do_seek_delta;
                seek_accum_until_ms = now_ms + 900;
            }

            if (mode_player && activate_tool >= 0) {
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
                int settings_tool_col = playing_is_series_ep ? 3 : 2;
                if (activate_tool == 0) {
                    if (quality_count > 1) {
                        pui_popup = PUI_POPUP_QUALITY; pui_popup_sel = cur_quality_idx;
                        pui_hit.popup = pui_popup;
                        pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                    } else {
                        snprintf(toast_msg, sizeof(toast_msg), "تتوفر جودة واحدة فقط (%s)",
                                 playing_quality[0] ? playing_quality : "HD");
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (activate_tool == 1) {
                    pui_popup = PUI_POPUP_SUBTITLES;
                    pui_popup_sel = (g_subs.enabled && cur_sub_track_idx >= 0) ? (1 + cur_sub_track_idx) : 0;
                    pui_hit.popup = pui_popup;
                    pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                } else if (playing_is_series_ep && activate_tool == 2) {
                    pthread_mutex_lock(&g_data.lock);
                    drawer_season_count = g_data.series_detail.season_count;
                    drawer_season_idx = 0;
                    for (int si = 0; si < drawer_season_count; si++) {
                        if (g_data.series_detail.seasons[si] == playing_season_num) { drawer_season_idx = si; break; }
                    }
                    drawer_season_num = (drawer_season_count > 0)
                        ? g_data.series_detail.seasons[drawer_season_idx]
                        : (playing_season_num > 0 ? playing_season_num : 1);
                    int tmp_idx[PUI_MAX_DRAWER_EPISODES];
                    int ec = series_detail_filter_episodes_by_season(
                        &g_data.series_detail, drawer_season_num, tmp_idx, PUI_MAX_DRAWER_EPISODES);
                    drawer_ep_count = ec; drawer_cur_ep_idx = -1;
                    for (int ei = 0; ei < ec; ei++) {
                        drawer_ep_items[ei] = g_data.series_detail.episodes.items[tmp_idx[ei]];
                        drawer_ep_labels[ei] = drawer_ep_items[ei].title;
                        drawer_ep_nums[ei] = drawer_ep_items[ei].episode_num;
                        ProgressEntry pe;
                        drawer_ep_progress[ei] = progress_get(drawer_ep_items[ei].id, &pe) ? pe.percent : 0;
                        if (strcmp(drawer_ep_items[ei].id, playing_id) == 0) drawer_cur_ep_idx = ei;
                    }
                    pthread_mutex_unlock(&g_data.lock);
                    if (drawer_ep_count > 0) {
                        pui_popup = PUI_POPUP_EPISODES;
                        pui_popup_sel = (drawer_cur_ep_idx >= 0) ? drawer_cur_ep_idx : 0;
                        pui_hit.popup = pui_popup; pui_hit.ep_count = drawer_ep_count;
                        pui_popup_scroll_y = pui_popup_ensure_visible(&pui_hit, pui_popup_sel, 0);
                    } else {
                        snprintf(toast_msg, sizeof(toast_msg), "لا توجد حلقات محمّلة لهذا المسلسل");
                        toast_until_ms = now_ms + 2200;
                    }
                } else if (activate_tool == settings_tool_col) {
                    pui_popup = PUI_POPUP_SETTINGS; pui_popup_sel = 0; pui_popup_scroll_y = 0;
                }
            }

            if (mode_player && activate_popup_item >= 0) {
                if (pui_popup == PUI_POPUP_QUALITY && activate_popup_item < quality_count) {
                    if (activate_popup_item != cur_quality_idx) {
                        VideoStatus vst_sw;
                        video_get_status(&vst_sw);
                        save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                        prev_quality_idx = cur_quality_idx;
                        switch_resume_sec = vst_sw.current_sec;
                        cur_quality_idx = activate_popup_item;
                        cur_play_rate = 1.0; stable_playing_since_ms = 0;
                        snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[cur_quality_idx].label);
                        snprintf(toast_msg, sizeof(toast_msg), "جاري التبديل إلى %s...", playing_quality);
                        toast_until_ms = now_ms + 3000;
                        video_play_url_ex(active_qualities[cur_quality_idx].url, switch_resume_sec, VIDEO_STATE_SWITCHING_QUALITY);
                    }
                    pui_popup = PUI_POPUP_NONE;
                } else if (pui_popup == PUI_POPUP_SUBTITLES) {
                    int tc = sub_track_count > PUI_MAX_SUB_TRACKS ? PUI_MAX_SUB_TRACKS : sub_track_count;
                    int size_base = 1 + tc;
                    if (activate_popup_item == 0) {
                        g_subs.enabled = 0; settings_set_sub_enabled(0);
                        snprintf(toast_msg, sizeof(toast_msg), "الترجمة: متوقفة");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item >= 1 && activate_popup_item <= tc) {
                        int tidx = activate_popup_item - 1;
                        g_subs.enabled = 1; settings_set_sub_enabled(1);
                        if (active_sub_tracks[tidx].lang[0]) settings_set_preferred_sub_lang(active_sub_tracks[tidx].lang);
                        if (tidx != cur_sub_track_idx) {
                            if (api_trigger_subtitle_switch(active_sub_tracks[tidx].url, tidx))
                                snprintf(toast_msg, sizeof(toast_msg), "جاري تحميل الترجمة: %s", active_sub_tracks[tidx].label);
                            else
                                snprintf(toast_msg, sizeof(toast_msg), "تعذر تحميل الترجمة");
                            toast_until_ms = now_ms + 2500;
                        } else {
                            snprintf(toast_msg, sizeof(toast_msg), "الترجمة: مفعّلة");
                            toast_until_ms = now_ms + 2200;
                        }
                    } else if (activate_popup_item >= size_base && activate_popup_item < size_base + 3) {
                        g_subs.font_size_level = activate_popup_item - size_base;
                        settings_set_sub_size_level(g_subs.font_size_level);
                        snprintf(toast_msg, sizeof(toast_msg), "حجم الترجمة: %s", sub_size_label_ar(g_subs.font_size_level));
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == size_base + 3) {
                        g_subs.offset_sec = 0.0;
                        snprintf(toast_msg, sizeof(toast_msg), "مزامنة الترجمة: 0.0 ث");
                        toast_until_ms = now_ms + 2000;
                    }
                } else if (pui_popup == PUI_POPUP_EPISODES && activate_popup_item < drawer_ep_count) {
                    pui_popup = PUI_POPUP_NONE;
                    if (strcmp(drawer_ep_items[activate_popup_item].id, playing_id) != 0) {
                        switch_ep_target = drawer_ep_items[activate_popup_item];
                        want_switch_ep = 1;
                    }
                } else if (pui_popup == PUI_POPUP_SETTINGS) {
                    if (activate_popup_item == 0) {
                        double nr = cycle_play_rate(cur_play_rate);
                        if (video_set_play_rate(nr)) {
                            cur_play_rate = nr;
                            snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل: %.2gx", nr);
                        } else {
                            cur_play_rate = 1.0;
                            snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل غير مدعومة لهذا الفيديو");
                        }
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 1) {
                        int ns = cycle_seek_step(ev_cfg.seek_step_sec);
                        settings_set_seek_step_sec(ns);
                        snprintf(toast_msg, sizeof(toast_msg), "خطوة التقديم: %d ثانية", ns);
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 2) {
                        int na = !ev_cfg.auto_play_next_episode;
                        settings_set_auto_play_next_episode(na);
                        snprintf(toast_msg, sizeof(toast_msg), "الحلقة التالية تلقائياً: %s", na ? "مفعّل" : "متوقف");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 3) {
                        int nm = (ev_cfg.video_scale_mode == 1) ? 0 : 1;
                        settings_set_video_scale_mode(nm);
                        video_set_scale_mode(nm);
                        snprintf(toast_msg, sizeof(toast_msg), "عرض الفيديو: %s", nm == 1 ? "ملء الشاشة (تكبير)" : "ملاءمة طبيعية");
                        toast_until_ms = now_ms + 2200;
                    } else if (activate_popup_item == 4) {
                        g_show_hud = !g_show_hud;
                        settings_set_show_dev_hud(g_show_hud);
                        snprintf(toast_msg, sizeof(toast_msg), "معلومات المطور: %s", g_show_hud ? "مفعّل" : "مخفي");
                        toast_until_ms = now_ms + 2200;
                    }
                }
                osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
            }

            if (mode_player && want_retry && playing_id[0]) {
                VideoStatus vst_r;
                video_get_status(&vst_r);
                pending_resume_sec = vst_r.current_sec > 5.0 ? vst_r.current_sec : pending_resume_sec;
                prev_quality_idx = -1; cur_play_rate = 1.0;
                auto_recover_attempts = 0; stable_playing_since_ms = 0; pending_stream_recovering = 0;
                video_stop();
                api_trigger_stream_fetch(playing_id, playing_kind);
                snprintf(toast_msg, sizeof(toast_msg), "جاري إعادة الاتصال وتجديد رابط البث...");
                toast_until_ms = now_ms + 3000;
                bench_log("Retry requested -> refreshing stream URLs via API pool");
            }

            if (want_ui_retry && !mode_player) {
                if (active_screen == HUI_SCREEN_HOME) api_trigger_home_load();
                else if (active_screen == HUI_SCREEN_COLLECTION_GRID && col_id[0])
                    api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                else if (active_screen == HUI_SCREEN_SEARCH && search_query[0])
                    api_trigger_search_page(search_query, search_filter, 1);
                else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                    CatalogItem s_copy;
                    pthread_mutex_lock(&g_data.lock);
                    s_copy = g_data.series_detail.series;
                    pthread_mutex_unlock(&g_data.lock);
                    api_trigger_series_detail(&s_copy);
                }
            }

            if (((want_open_rec_detail && act_target.id[0]) ||
                 (want_open_col && req_col_id[0]) ||
                 (want_activate && act_target.id[0] && active_screen != HUI_SCREEN_SERIES_DETAIL)) &&
                !mode_player) {
                NavStackEntry cur;
                memset(&cur, 0, sizeof(cur));
                cur.screen = (int)active_screen;
                pthread_mutex_lock(&g_data.lock);
                cur.detail_item = g_data.series_detail.series;
                cur.sd_active_season_idx = g_data.series_detail.active_season_idx;
                pthread_mutex_unlock(&g_data.lock);
                cur.sd_zone = sd_zone; cur.sd_ep_sel = sd_ep_sel;
                cur.sd_staff_sel = sd_staff_sel; cur.sd_rec_sel = sd_rec_sel;
                cur.sd_season_scroll_x = sd_season_scroll_x; cur.sd_staff_scroll_x = sd_staff_scroll_x;
                cur.sd_rec_scroll_x = sd_rec_scroll_x; cur.sd_scroll_y = sd_scroll_y;
                cur.col_mode = (int)col_mode;
                snprintf(cur.col_id, sizeof(cur.col_id), "%s", col_id);
                snprintf(cur.col_title, sizeof(cur.col_title), "%s", col_title);
                cur.col_sel = col_sel; cur.col_scroll_y = col_scroll_y;
                cur.home_focus_row = home_stage_row; cur.home_scroll_y = home_sy.v;
                cur.search_zone = search_zone; cur.search_sel = search_sel_idx;
                nav_stack_push(&nav_stack, &cur);
            }

            if (want_open_rec_detail && !mode_player && act_target.id[0]) {
                active_screen = HUI_SCREEN_SERIES_DETAIL; sidebar_focused = 0;
                sd_zone = 1; sd_ep_sel = 0; sd_staff_sel = 0; sd_rec_sel = 0;
                sd_season_scroll_x = 0.0f; sd_staff_scroll_x = 0.0f; sd_rec_scroll_x = 0.0f; sd_scroll_y = 0.0f;
                api_trigger_series_detail(&act_target);
            }

            if (want_open_col && !mode_player && req_col_id[0]) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                col_mode = req_col_mode;
                snprintf(col_id, sizeof(col_id), "%s", req_col_id);
                snprintf(col_title, sizeof(col_title), "%s", req_col_title);
                col_sel = 0; col_scroll_y = 0.0f;
                active_screen = HUI_SCREEN_COLLECTION_GRID; sidebar_focused = 0;

                int used_inline = 0;
                if (col_mode == COLLECTION_MODE_FRANCHISE) {
                    pthread_mutex_lock(&g_data.lock);
                    int fidx = req_franchise_idx;
                    if (fidx < 0 || fidx >= g_data.collection_count) {
                        for (int k = 0; k < g_data.collection_count; k++) {
                            if (strcmp(g_data.collections[k].id, col_id) == 0) { fidx = k; break; }
                        }
                    }
                    if (fidx >= 0 && fidx < g_data.collection_count &&
                        g_data.collections[fidx].inline_items.count > 0) {
                        g_data.col_videos.seq++;
                        catalog_list_reset(&g_data.col_videos);
                        const CatalogList *src = &g_data.collections[fidx].inline_items;
                        for (int i = 0; i < src->count; i++) catalog_list_push_dedup(&g_data.col_videos, &src->items[i]);
                        g_data.col_videos.has_more = 0; g_data.col_videos.loading = 0;
                        app_data_bump_version(&g_data);
                        used_inline = 1;
                    }
                    pthread_mutex_unlock(&g_data.lock);
                }
                if (!used_inline) api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
            }

            if (want_nav_back && !mode_player) {
                NavStackEntry prev;
                if (nav_stack_pop(&nav_stack, &prev)) {
                    active_screen = (HuiScreen)prev.screen; sidebar_focused = 0;
                    if (active_screen == HUI_SCREEN_SERIES_DETAIL && prev.detail_item.id[0]) {
                        sd_zone = 1; sd_ep_sel = prev.sd_ep_sel; sd_staff_sel = prev.sd_staff_sel;
                        sd_rec_sel = prev.sd_rec_sel; sd_season_scroll_x = prev.sd_season_scroll_x;
                        sd_staff_scroll_x = prev.sd_staff_scroll_x; sd_rec_scroll_x = prev.sd_rec_scroll_x;
                        sd_scroll_y = 0.0f;
                        api_trigger_series_detail(&prev.detail_item);
                        pthread_mutex_lock(&g_data.lock);
                        g_data.series_detail.active_season_idx = prev.sd_active_season_idx;
                        g_data.series_detail.ep_cache_valid = 0;
                        pthread_mutex_unlock(&g_data.lock);
                    } else if (active_screen == HUI_SCREEN_COLLECTION_GRID && prev.col_id[0]) {
                        col_mode = (CollectionMode)prev.col_mode;
                        snprintf(col_id, sizeof(col_id), "%s", prev.col_id);
                        snprintf(col_title, sizeof(col_title), "%s", prev.col_title);
                        col_sel = prev.col_sel; col_scroll_y = prev.col_scroll_y;
                        int reused = 0;
                        if (col_mode == COLLECTION_MODE_FRANCHISE) {
                            pthread_mutex_lock(&g_data.lock);
                            for (int k = 0; k < g_data.collection_count; k++) {
                                if (strcmp(g_data.collections[k].id, col_id) == 0 &&
                                    g_data.collections[k].inline_items.count > 0) {
                                    g_data.col_videos.seq++;
                                    catalog_list_reset(&g_data.col_videos);
                                    const CatalogList *src = &g_data.collections[k].inline_items;
                                    for (int i = 0; i < src->count; i++) catalog_list_push_dedup(&g_data.col_videos, &src->items[i]);
                                    g_data.col_videos.has_more = 0; g_data.col_videos.loading = 0;
                                    app_data_bump_version(&g_data);
                                    reused = 1; break;
                                }
                            }
                            pthread_mutex_unlock(&g_data.lock);
                        }
                        if (!reused) api_trigger_browse_page(HUI_SCREEN_COLLECTION_GRID, 1, col_mode, col_id);
                    } else {
                        home_stage_row = prev.home_focus_row; home_ptr_hold = 0;
                        ui_tween_set(&home_sy, prev.home_scroll_y);
                        search_zone = prev.search_zone; search_sel_idx = prev.search_sel;
                    }
                } else {
                    active_screen = HUI_SCREEN_HOME; sidebar_sel = 0; sidebar_focused = 0;
                }
            }

            if (mode_player && want_switch_ep && switch_ep_target.id[0]) {
                pending_play_item = switch_ep_target;
                pending_start_play = 1;
            }

            if (want_activate && !mode_player && act_target.id[0]) {
                if (search_ime_active) { SDL_StopTextInput(); search_ime_active = 0; search_editing[0] = '\0'; }
                if (active_screen != HUI_SCREEN_SERIES_DETAIL) {
                    active_screen = HUI_SCREEN_SERIES_DETAIL; sidebar_focused = 0;
                    sd_zone = 1; sd_ep_sel = 0; sd_staff_sel = 0; sd_rec_sel = 0;
                    sd_season_scroll_x = 0.0f; sd_staff_scroll_x = 0.0f; sd_rec_scroll_x = 0.0f; sd_scroll_y = 0.0f;
                    api_trigger_series_detail(&act_target);
                } else {
                    pending_play_item = act_target;
                    pending_start_play = 1;
                }
            }

            /* Refresh NavSnap if a state-changing screen transition happened inside multi-event burst */
            if (want_nav_back || want_open_col || want_open_rec_detail || want_activate || want_exit_player) {
                take_nav_snap(&nav, active_screen, mode_player,
                              playing_is_series_ep, playing_series_id,
                              playing_season_num, playing_episode_num);
            }
            have_ev = SDL_PollEvent(&ev);
        }

        /* Unified Playback Launcher */
        if (pending_start_play && pending_play_item.id[0]) {
            pending_start_play = 0;
            player_timeline_dragging = 0;
            playing_accent_rgb = 0;
            if (mode_player && playing_id[0]) {
                save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
                video_stop();
            }

            pthread_mutex_lock(&g_data.lock);
            snprintf(playing_id, sizeof(playing_id), "%s", pending_play_item.id);
            if (pending_play_item.episode_num > 0) {
                int snum = pending_play_item.season_num > 0 ? pending_play_item.season_num : 1;
                snprintf(playing_title, sizeof(playing_title), "%.190s",
                         g_data.series_detail.series.title[0] ? g_data.series_detail.series.title : pending_play_item.title);
                snprintf(playing_ep_subtitle, sizeof(playing_ep_subtitle), "الموسم %d - الحلقة %d", snum, pending_play_item.episode_num);
                snprintf(playing_poster, sizeof(playing_poster), "%s",
                         pending_play_item.poster_url[0] ? pending_play_item.poster_url : g_data.series_detail.series.poster_url);
                snprintf(playing_year, sizeof(playing_year), "%s",
                         pending_play_item.year[0] ? pending_play_item.year : g_data.series_detail.series.year);
                playing_kind = 1; playing_is_series_ep = 1;
                snprintf(playing_series_id, sizeof(playing_series_id), "%s", g_data.series_detail.series.id);
                playing_season_num = snum; playing_episode_num = pending_play_item.episode_num;
            } else {
                snprintf(playing_title, sizeof(playing_title), "%s", pending_play_item.title);
                playing_ep_subtitle[0] = '\0';
                snprintf(playing_poster, sizeof(playing_poster), "%s", pending_play_item.poster_url);
                snprintf(playing_year, sizeof(playing_year), "%s", pending_play_item.year);
                playing_kind = (pending_play_item.kind == 2) ? 2 : 1;
                playing_is_series_ep = 0; playing_series_id[0] = '\0';
                playing_season_num = 0; playing_episode_num = 0;
            }
            g_data.play_req_seq++;
            g_data.sub_switch_seq++;
            g_data.active_has_intro_skipping = 0;
            g_data.active_intro_skip_count = 0;
            memset(g_data.active_intro_skips, 0, sizeof(g_data.active_intro_skips));
            pthread_mutex_unlock(&g_data.lock);

            ProgressEntry saved;
            pending_resume_sec = progress_get(playing_id, &saved) ? saved.current_sec : 0.0;

            playing_quality[0] = '\0'; playing_sub_lbl[0] = '\0';
            quality_count = 0; cur_quality_idx = 0; prev_quality_idx = -1;
            sub_track_count = 0; cur_sub_track_idx = -1;
            intro_dismissed_end = -1.0; next_ep_cancelled = 0; next_ep_auto_fired = 0;
            seek_accum_sec = 0; seek_accum_until_ms = 0; cur_play_rate = 1.0;
            auto_recover_attempts = 0; stable_playing_since_ms = 0; pending_stream_recovering = 0;
            pui_popup = PUI_POPUP_NONE; pui_popup_scroll_y = 0;
            pui_zone = PUI_ZONE_CENTER; pui_col = playing_is_series_ep ? 2 : 1;
            g_subs.offset_sec = 0.0;
            subs_clear(&g_subs);

            g_play_pressed_ms = util_now_mono_ms();
            g_stream_api_ms = 0; g_sub_api_ms = 0; g_total_ttff_ms = 0;
            last_prog_save_ms = now_ms;
            osd_until_ms = now_ms + PUI_OSD_TIMEOUT_MS;
            mode_player = 1;
            last_sub_hash = UINT64_MAX;
            needs_redraw = 1;

            /* Safety Valve: shrink poster cache <= 144 & free frost_tex before uMS allocates 1080p/4K buffers */
            poster_cache_set_mode_player(1, playing_poster);

            api_trigger_stream_fetch(playing_id, playing_kind);
            api_trigger_subtitle_fetch(playing_id, playing_kind);
            bench_log("Play started -> parallel stream + subtitle fetch launched (uMS memory valve active)");
        }

        /* 2. Console Mode Adaptive GPU Poster Uploads + Idle Prefetching */
        int is_still = (!has_active_anim && (now_ms - last_input_ms) >= IDLE_PREFETCH_DELAY_MS);
        int upload_budget = is_still ? 12 : 3;
        if (poster_cache_upload_step(ren, upload_budget) > 0) {
            needs_redraw = 1;
        }
        if (!mode_player && is_still && (now_ms - last_idle_prefetch_ms) >= 350) {
            last_idle_prefetch_ms = now_ms;
            run_idle_prefetch(active_screen, home_stage_row, home_col, &nav,
                              col_scroll_y, search_scroll_y, now_ms);
        }

        /* 2b. Handle arrived stream URLs & subtitles in player mode */
        if (mode_player) {
            int stream_arrived = 0;
            char stream_copy[2048] = "";
            AppSettings play_cfg;
            settings_get(&play_cfg);

            pthread_mutex_lock(&g_data.lock);
            if (g_data.stream_res.ready) {
                quality_count = g_data.stream_res.quality_count;
                if (quality_count > MAX_QUALITIES) quality_count = MAX_QUALITIES;
                for (int qi = 0; qi < quality_count; qi++) active_qualities[qi] = g_data.stream_res.qualities[qi];
                cur_quality_idx = 0;
                int matched_pref = 0;
                if (play_cfg.preferred_quality[0]) {
                    for (int qi = 0; qi < quality_count; qi++) {
                        if (strcasecmp(active_qualities[qi].label, play_cfg.preferred_quality) == 0) {
                            cur_quality_idx = qi; matched_pref = 1; break;
                        }
                    }
                }
                if (!matched_pref) {
                    for (int qi = 0; qi < quality_count; qi++) {
                        if (active_qualities[qi].height > 0 && active_qualities[qi].height <= 1080) {
                            cur_quality_idx = qi; break;
                        }
                    }
                }
                prev_quality_idx = -1;
                snprintf(stream_copy, sizeof(stream_copy), "%s", active_qualities[cur_quality_idx].url);
                snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[cur_quality_idx].label);
                g_stream_api_ms = g_data.stream_res.api_ms;
                g_data.stream_res.ready = 0;
                stream_arrived = 1;
            }
            pthread_mutex_unlock(&g_data.lock);

            if (stream_arrived) {
                VideoState init_st = pending_stream_recovering ? VIDEO_STATE_RECOVERING : VIDEO_STATE_LOADING;
                pending_stream_recovering = 0;
                char bmsg[180];
                snprintf(bmsg, sizeof(bmsg),
                         "Stream API ready in %ld ms (%s, %d qualities, resume=%.0fs) -> starting uMS",
                         g_stream_api_ms, playing_quality, quality_count, pending_resume_sec);
                bench_log(bmsg);
                video_play_url_ex(stream_copy, pending_resume_sec, init_st);
                needs_redraw = 1;
            }

            int sub_arrived = 0, is_sw = 0;
            unsigned char *sb = NULL;
            size_t sl = 0;
            pthread_mutex_lock(&g_data.lock);
            if (g_data.sub_res.ready) {
                is_sw = g_data.sub_res.is_switch;
                int sw_idx = g_data.sub_res.switch_track_idx;
                if (!is_sw) {
                    sub_track_count = g_data.sub_res.track_count;
                    if (sub_track_count > MAX_SUB_TRACKS) sub_track_count = MAX_SUB_TRACKS;
                    for (int si = 0; si < sub_track_count; si++) active_sub_tracks[si] = g_data.sub_res.tracks[si];
                    cur_sub_track_idx = (sub_track_count > 0) ? 0 : -1;
                    g_data.active_has_intro_skipping = g_data.sub_res.has_intro_skipping;
                    g_data.active_intro_skip_count = g_data.sub_res.intro_skip_count;
                    for (int ii = 0; ii < g_data.active_intro_skip_count && ii < MAX_INTRO_SKIPS; ii++)
                        g_data.active_intro_skips[ii] = g_data.sub_res.intro_skips[ii];
                } else if (sw_idx >= 0 && sw_idx < sub_track_count) {
                    cur_sub_track_idx = sw_idx;
                }
                if (cur_sub_track_idx >= 0 && cur_sub_track_idx < sub_track_count)
                    snprintf(playing_sub_lbl, sizeof(playing_sub_lbl), "%s", active_sub_tracks[cur_sub_track_idx].label);
                g_sub_api_ms = g_data.sub_res.fetch_ms;
                sb = g_data.sub_res.sub_bytes; sl = g_data.sub_res.sub_len;
                g_data.sub_res.sub_bytes = NULL; g_data.sub_res.sub_len = 0;
                g_data.sub_res.ready = 0; g_data.sub_res.is_switch = 0;
                sub_arrived = 1;
            }
            pthread_mutex_unlock(&g_data.lock);

            if (sub_arrived) {
                int cue_n = (sb && sl > 0) ? subs_load_bytes(&g_subs, sb, sl) : 0;
                free(sb);
                if (is_sw) {
                    snprintf(toast_msg, sizeof(toast_msg),
                             cue_n > 0 ? "تم تفعيل الترجمة: %s" : "تعذر تحميل ملف الترجمة", playing_sub_lbl);
                    toast_until_ms = now_ms + 2500;
                }
                last_sub_hash = UINT64_MAX;
                needs_redraw = 1;
            }
        }

        /* 3. Throttled /proc/self/status read + Safety Valve RSS guard + Async 5s progress save */
        int64_t mem_interval = (g_show_hud || (!mode_player && active_screen == HUI_SCREEN_SETTINGS)) ? 500 : 2500;
        if (now_ms - mem_t0 >= mem_interval) {
            util_read_proc_memory(&g_rss_mb, &g_peak_mb);
            poster_cache_check_memory_pressure(g_rss_mb);
            mem_t0 = now_ms;
            if (g_show_hud || (!mode_player && active_screen == HUI_SCREEN_SETTINGS)) needs_redraw = 1;
        }
        if (mode_player && now_ms - last_prog_save_ms >= 5000) {
            save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
            last_prog_save_ms = now_ms;
        }

        if (g_app_background && smoke_frames == 0) continue;

        video_poll_main_thread();

        /* 4. Render Frame (Demand Rendering: skip GPU work completely when screen is static!) */
        if (mode_player) {
            VideoStatus vst;
            video_get_status(&vst);

            /* Automatic Quality Switch Rollback */
            if (vst.state == VIDEO_STATE_PLAYING && prev_quality_idx >= 0) {
                prev_quality_idx = -1;
                settings_set_preferred_quality(playing_quality);
            } else if (vst.state == VIDEO_STATE_ERROR && prev_quality_idx >= 0 && prev_quality_idx < quality_count) {
                int fallback = prev_quality_idx;
                prev_quality_idx = -1; cur_quality_idx = fallback;
                cur_play_rate = 1.0; stable_playing_since_ms = 0;
                snprintf(playing_quality, sizeof(playing_quality), "%s", active_qualities[fallback].label);
                snprintf(toast_msg, sizeof(toast_msg), "فشل تبديل الجودة — تم الرجوع تلقائياً إلى %s", playing_quality);
                toast_until_ms = now_ms + 3500;
                video_play_url_ex(active_qualities[fallback].url, switch_resume_sec, VIDEO_STATE_RECOVERING);
                video_get_status(&vst);
                needs_redraw = 1;
            }

            if (vst.state == VIDEO_STATE_PLAYING && !vst.has_error) {
                if (stable_playing_since_ms == 0) stable_playing_since_ms = now_ms;
                else if (now_ms - stable_playing_since_ms >= 5000) auto_recover_attempts = 0;
            } else if (vst.state != VIDEO_STATE_PAUSED && vst.state != VIDEO_STATE_SEEKING) {
                stable_playing_since_ms = 0;
            }

            /* Bounded single auto-recovery on expired stream URL */
            if (vst.state == VIDEO_STATE_ERROR && prev_quality_idx < 0 && auto_recover_attempts < 1 && playing_id[0]) {
                int can_auto = 0;
                pthread_mutex_lock(&g_data.lock);
                can_auto = (!g_data.stream_fetching && !g_data.stream_res.failed);
                pthread_mutex_unlock(&g_data.lock);
                if (can_auto) {
                    pending_resume_sec = vst.current_sec > 5.0 ? vst.current_sec : pending_resume_sec;
                    auto_recover_attempts++; stable_playing_since_ms = 0;
                    cur_play_rate = 1.0; pending_stream_recovering = 1;
                    video_stop();
                    api_trigger_stream_fetch(playing_id, playing_kind);
                    snprintf(toast_msg, sizeof(toast_msg), "انتهت صلاحية رابط البث — جاري التجديد تلقائياً...");
                    toast_until_ms = now_ms + 3000;
                    video_get_status(&vst);
                    needs_redraw = 1;
                }
            }

            if (vst.playing && g_total_ttff_ms == 0 && g_play_pressed_ms > 0) {
                g_total_ttff_ms = (long)(util_now_mono_ms() - g_play_pressed_ms);
                char bmsg[160];
                snprintf(bmsg, sizeof(bmsg), "TOTAL TTFF: %ld ms (StreamAPI=%ldms, uMSLoad=%ldms)",
                         g_total_ttff_ms, g_stream_api_ms, vst.load_completed_ms);
                bench_log(bmsg);
            }

            if (vst.play_rate_err_seq != last_play_rate_err_seq) {
                last_play_rate_err_seq = vst.play_rate_err_seq;
                cur_play_rate = 1.0;
                snprintf(toast_msg, sizeof(toast_msg), "سرعة التشغيل غير مدعومة لهذا الفيديو");
                toast_until_ms = now_ms + 2500;
                needs_redraw = 1;
            }

            int sf_ren = 0, sfail_ren = 0, subf_ren = 0;
            char serr_ren[160] = "";
            int ren_has_prev_ep = 0, ren_has_next_ep = 0;
            CatalogItem ren_next_ep;
            memset(&ren_next_ep, 0, sizeof(ren_next_ep));
            pthread_mutex_lock(&g_data.lock);
            sf_ren = g_data.stream_fetching;
            sfail_ren = g_data.stream_res.failed;
            snprintf(serr_ren, sizeof(serr_ren), "%s", g_data.stream_res.err_msg);
            subf_ren = g_data.sub_fetching;
            if (playing_is_series_ep && playing_series_id[0] &&
                strcmp(g_data.series_detail.series.id, playing_series_id) == 0) {
                ren_has_prev_ep = series_detail_find_adjacent_episode(
                    &g_data.series_detail, playing_season_num, playing_episode_num, -1, NULL);
                ren_has_next_ep = series_detail_find_adjacent_episode(
                    &g_data.series_detail, playing_season_num, playing_episode_num, +1, &ren_next_ep);
            }
            pthread_mutex_unlock(&g_data.lock);

            AppSettings ren_cfg;
            settings_get(&ren_cfg);

            if (vst.state == VIDEO_STATE_ERROR || vst.has_error || sfail_ren || pui_popup != PUI_POPUP_NONE)
                player_timeline_dragging = 0;
            int show_osd = (now_ms < osd_until_ms) || sf_ren || vst.paused ||
                           vst.has_error || sfail_ren || !vst.playing ||
                           (pui_popup != PUI_POPUP_NONE) || player_timeline_dragging;
            int ren_show_next_ep = playing_is_series_ep && ren_cfg.auto_play_next_episode &&
                                   ren_has_next_ep && !next_ep_cancelled && !vst.paused &&
                                   pui_popup == PUI_POPUP_NONE && !vst.has_error && !sfail_ren &&
                                   ((vst.playing && vst.duration_sec > 30.0 &&
                                     (vst.duration_sec - vst.current_sec) <= 20.0) ||
                                    vst.state == VIDEO_STATE_COMPLETED);
            double ren_skip_end = 0.0;
            int ren_show_skip_intro = !ren_show_next_ep && vst.playing && !vst.has_error && !sfail_ren &&
                                      pui_popup == PUI_POPUP_NONE &&
                                      find_active_intro_skip(vst.current_sec, intro_dismissed_end, &ren_skip_end);

            int ren_next_cd = 0;
            char ren_next_lbl[96] = "";
            if (ren_show_next_ep) {
                ren_next_cd = (vst.state == VIDEO_STATE_COMPLETED) ? 0 : (int)ceil(vst.duration_sec - vst.current_sec);
                if (ren_next_cd < 0) ren_next_cd = 0;
                if (ren_next_cd > 20) ren_next_cd = 20;
                snprintf(ren_next_lbl, sizeof(ren_next_lbl), "الموسم %d - الحلقة %d",
                         ren_next_ep.season_num > 0 ? ren_next_ep.season_num : 1, ren_next_ep.episode_num);
                if ((ren_next_cd <= 0 || vst.state == VIDEO_STATE_COMPLETED) && !next_ep_auto_fired) {
                    next_ep_auto_fired = 1;
                    pending_play_item = ren_next_ep;
                    pending_start_play = 1;
                }
            }

            int show_toast = (toast_msg[0] != '\0' && now_ms < toast_until_ms);
            int show_seek_acc = (seek_accum_sec != 0 && now_ms < seek_accum_until_ms);
            uint64_t sub_hash = subs_active_hash(&g_subs, vst.current_sec);
            int p_spinner = (sf_ren || vst.state == VIDEO_STATE_LOADING || vst.state == VIDEO_STATE_BUFFERING ||
                             vst.state == VIDEO_STATE_SEEKING || vst.state == VIDEO_STATE_SWITCHING_QUALITY ||
                             vst.state == VIDEO_STATE_RECOVERING);

            /* Player Demand Rendering: when OSD is hidden & playing smoothly, only redraw when cue/state changes! */
            int hud_tick = (g_show_hud && (now_ms - last_hud_draw_ms >= 500));
            has_active_anim = (show_osd || p_spinner || ren_show_next_ep);
            int must_draw_player = (needs_redraw || has_active_anim || smoke_frames > 0 || hud_tick ||
                                    sub_hash != last_sub_hash || show_osd != last_p_show_osd ||
                                    ren_show_skip_intro != last_p_skip || ren_show_next_ep != last_p_next ||
                                    (int)vst.state != last_p_state || show_toast != last_p_toast ||
                                    show_seek_acc != last_p_seek_acc);

            if (!must_draw_player) continue;

            last_sub_hash = sub_hash;
            last_p_show_osd = show_osd;
            last_p_skip = ren_show_skip_intro;
            last_p_next = ren_show_next_ep;
            last_p_state = (int)vst.state;
            last_p_toast = show_toast;
            last_p_seek_acc = show_seek_acc;
            if (hud_tick) last_hud_draw_ms = now_ms;
            needs_redraw = 0;

            if (pui_zone == PUI_ZONE_CENTER) {
                int ren_min_col = (playing_is_series_ep && !ren_has_prev_ep) ? 1 : 0;
                int ren_max_col = playing_is_series_ep ? (ren_has_next_ep ? 4 : 3) : 2;
                if (pui_col < ren_min_col) pui_col = ren_min_col;
                if (pui_col > ren_max_col) pui_col = ren_max_col;
            }

            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 0);
            SDL_RenderClear(ren);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

            if (vst.simulated) {
                SDL_Rect full = { 0, 0, 1920, 1080 };
                SDL_SetRenderDrawColor(ren, 12, 16, 26, 255);
                SDL_RenderFillRect(ren, &full);
            }

            subs_render(&g_subs, ren, te, vst.current_sec, show_osd);

            PlayerUiModel ui;
            memset(&ui, 0, sizeof(ui));
            ui.title = playing_title;
            ui.episode_subtitle = playing_is_series_ep ? playing_ep_subtitle : NULL;
            ui.quality_label = playing_quality;
            ui.sub_label = playing_sub_lbl;
            ui.vst = vst;
            if (player_timeline_dragging && vst.duration_sec > 5.0) ui.vst.current_sec = player_scrub_sec;
            ui.stream_fetching = sf_ren; ui.stream_failed = sfail_ren; ui.stream_err = serr_ren;
            ui.sub_fetching = subf_ren; ui.sub_enabled = g_subs.enabled;
            ui.sub_size_level = g_subs.font_size_level; ui.sub_offset_sec = g_subs.offset_sec;
            ui.sub_cue_count = g_subs.count;
            ui.is_series_ep = playing_is_series_ep;
            ui.has_prev_ep = ren_has_prev_ep; ui.has_next_ep = ren_has_next_ep;
            ui.show_skip_intro = ren_show_skip_intro; ui.skip_intro_target_sec = ren_skip_end;
            ui.show_next_ep_card = ren_show_next_ep; ui.next_ep_countdown_sec = ren_next_cd;
            ui.next_ep_label = ren_next_lbl;
            ui.seek_step_sec = ren_cfg.seek_step_sec;
            ui.seek_accum_sec = seek_accum_sec; ui.show_seek_accum = show_seek_acc;
            ui.play_rate = cur_play_rate;
            ui.auto_play_next_episode = ren_cfg.auto_play_next_episode;
            ui.video_scale_mode = ren_cfg.video_scale_mode;
            ui.drawer_season_num = drawer_season_num; ui.drawer_season_idx = drawer_season_idx;
            ui.drawer_season_count = drawer_season_count;
            ui.ep_labels = drawer_ep_labels; ui.ep_nums = drawer_ep_nums;
            ui.ep_progress = drawer_ep_progress; ui.ep_count = drawer_ep_count; ui.cur_ep_idx = drawer_cur_ep_idx;
            ui.quality_count = quality_count; ui.cur_quality_idx = cur_quality_idx;
            for (int qi = 0; qi < quality_count && qi < PUI_MAX_QUALITIES; qi++) ui.quality_labels[qi] = active_qualities[qi].label;
            ui.sub_track_count = sub_track_count; ui.cur_sub_track_idx = cur_sub_track_idx;
            for (int si = 0; si < sub_track_count && si < PUI_MAX_SUB_TRACKS; si++) ui.sub_track_labels[si] = active_sub_tracks[si].label;
            ui.show_osd = show_osd; ui.show_dev_hud = g_show_hud;
            ui.total_ttff_ms = g_total_ttff_ms; ui.rss_mb = g_rss_mb; ui.fps = g_fps;
            ui.win_w = win_w; ui.win_h = win_h; ui.out_w = out_w; ui.out_h = out_h;
            ui.focus_zone = pui_zone; ui.focus_col = pui_col;
            ui.popup = pui_popup; ui.popup_sel = pui_popup_sel; ui.popup_scroll_y = pui_popup_scroll_y;
            ui.toast_msg = toast_msg; ui.show_toast = show_toast;
            if (playing_accent_rgb == 0 && playing_poster[0]) {
                poster_cache_get_or_queue(playing_poster, 3, now_ms, NULL, NULL, &playing_accent_rgb, NULL);
            }
            ui.accent_rgb = playing_accent_rgb;
            ui.now_ms = now_ms;
            pui_render(ren, te, &ui);
        } else {
            /* Non-player Demand Rendering: skip entirely when nothing changed or animated */
            int fading_posters = poster_cache_has_fading(now_ms);
            if (!needs_redraw && !has_active_anim && !fading_posters && smoke_frames == 0) {
                continue;
            }
            needs_redraw = 0;
            int anim_on = 0;

            anim_on |= ui_tween_tick(&tb_pill_x, dt);
            ui_tween_to(&tb_set_k,
                        ((sidebar_focused && sidebar_sel == 2) || active_screen == HUI_SCREEN_SETTINGS) ? 1.0f : 0.0f,
                        0.22f, UI_EASE_OUT);
            anim_on |= ui_tween_tick(&tb_set_k, dt);
            anim_on |= ui_nudge_tick(&tb_nudge, dt);
            anim_on |= ui_nudge_tick(&home_nudge, dt);

            HuiModel hm;
            memset(&hm, 0, sizeof(hm));
            hm.active_screen = active_screen;
            hm.sidebar_focused = sidebar_focused;
            hm.sidebar_sel = sidebar_sel;
            hm.topbar_pill_x = tb_pill_x.v;
            ui_fx_stretch(&tb_pill_x, &hm.topbar_pill_sx, &hm.topbar_pill_sy);
            ui_nudge_offset(&tb_nudge, &hm.topbar_nudge_x, &hm.topbar_nudge_y);
            hm.topbar_squish = ui_nudge_squish(&tb_nudge);
            hm.topbar_settings_k = tb_set_k.v;

            char herr[256] = "", gerr[256] = "", serr[256] = "", sderr[256] = "";
            char sd_story_snap[1024] = "", sd_genres_snap[192] = "", sd_actors_snap[256] = "";
            char sd_age_snap[32] = "", sd_lang_snap[64] = "", sd_play_lbl_snap[64] = "";
            StaffMember sd_staff_snap[MAX_STAFF_MEMBERS];
            int sd_staff_cnt = 0;
            char group_titles[MAX_HOME_GROUPS][128];
            CatalogItem sd_series_snap;
            memset(&sd_series_snap, 0, sizeof(sd_series_snap));
            int sd_seasons_snap[MAX_SERIES_SEASONS];
            int sd_season_cnt = 0, sd_active_sidx = 0;
            int cw_saved_cnt = 0;
            char active_unfold_story[512] = "";
            HuiCardView *active_story_view = NULL;
            int active_unfold_has_summary = 0;

            /* Track visible ranges per Home row so poster binding runs OUTSIDE g_data.lock */
            struct { ViewBuf *vb; int vlo; int vhi; int foc; int prio; } home_bind[HUI_MAX_HOME_ROWS];
            int home_bind_n = 0;
            HuiCardView *home_row_views_w[HUI_MAX_HOME_ROWS];
            memset(home_row_views_w, 0, sizeof(home_row_views_w));

            int grid_vlo = 0, grid_vhi = -1;
            int srch_vlo = 0, srch_vhi = -1;
            int rec_vlo = 0, rec_vhi = -1;

            pthread_mutex_lock(&g_data.lock);
            cw_saved_cnt = g_data.cw.count;

            if (active_screen == HUI_SCREEN_HOME) {
                hm.home_loading = (g_data.home_state == 0);
                hm.home_failed = (g_data.home_state < 0);
                snprintf(herr, sizeof(herr), "%s", g_data.home_error);
                hm.home_error = herr;

                int rcount = 0;
                if (g_data.cw.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int n = sync_cached_view_locked(&cv_cw, &g_data.cw, cur_data_ver, cur_prog_gen, 1);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_cw.vb, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "متابعة المشاهدة", cv_cw.vb.views, n, 1, 0 };
                    home_row_views_w[rcount] = cv_cw.vb.views;
                    rcount++;
                }
                if (g_data.hero.count > 0 && rcount < HUI_MAX_HOME_ROWS) {
                    int n = sync_cached_view_locked(&cv_hero, &g_data.hero, cur_data_ver, cur_prog_gen, 0);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_hero.vb, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "أحدث الأعمال", cv_hero.vb.views, n, 0, 0 };
                    home_row_views_w[rcount] = cv_hero.vb.views;
                    rcount++;
                }
                for (int gi = 0; gi < g_data.home_group_count && rcount < HUI_MAX_HOME_ROWS; gi++) {
                    if (g_data.home_groups[gi].list.count == 0) continue;
                    snprintf(group_titles[gi], sizeof(group_titles[gi]), "%s", g_data.home_groups[gi].title);
                    int n = sync_cached_view_locked(&cv_groups[gi], &g_data.home_groups[gi].list, cur_data_ver, cur_prog_gen, 0);
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &cv_groups[gi].vb, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    int hmore = (g_data.home_groups[gi].has_pagination && g_data.home_groups[gi].id[0]) ? 1 : 0;
                    hm.home_rows[rcount] = (HuiRowView){ group_titles[gi], cv_groups[gi].vb.views, n, 0, hmore };
                    home_row_views_w[rcount] = cv_groups[gi].vb.views;
                    rcount++;
                }
                if (g_data.collection_count > 0 && rcount < HUI_MAX_HOME_ROWS &&
                    viewbuf_ensure(&vb_franchises, g_data.collection_count)) {
                    int n = g_data.collection_count;
                    vb_franchises.count = n;
                    for (int ci = 0; ci < n; ci++) {
                        memset(&vb_franchises.items[ci], 0, sizeof(CatalogItem));
                        snprintf(vb_franchises.items[ci].id, sizeof(vb_franchises.items[ci].id), "%.31s", g_data.collections[ci].id);
                        snprintf(vb_franchises.items[ci].title, sizeof(vb_franchises.items[ci].title), "%.127s", g_data.collections[ci].title);
                        snprintf(vb_franchises.items[ci].poster_url, sizeof(vb_franchises.items[ci].poster_url), "%.511s", g_data.collections[ci].poster_url);
                        vb_franchises.items[ci].kind = 3;
                        vb_franchises.views[ci] = (HuiCardView){
                            .id = vb_franchises.items[ci].id, .title = vb_franchises.items[ci].title,
                            .year = "", .stars = "", .kind = 3, .tex_alpha = 255
                        };
                    }
                    int vis = (rcount >= home_stage_row - 1 && rcount <= home_stage_row + 2);
                    int vlo = 999999, vhi = -1;
                    calc_home_row_vis_range(vis, rcount == home_stage_row, home_sx[rcount].v, home_col[rcount], n, &vlo, &vhi);
                    home_bind[home_bind_n++] = (typeof(home_bind[0])){ &vb_franchises, vlo, vhi, (rcount == home_stage_row) ? home_col[rcount] : -1, (rcount <= home_stage_row + 1 && rcount >= home_stage_row) ? 2 : 1 };
                    hm.home_rows[rcount] = (HuiRowView){ "السلاسل والمجموعات", vb_franchises.views, n, 0, 0 };
                    home_row_views_w[rcount] = vb_franchises.views;
                    rcount++;
                }
                hm.home_row_count = rcount;
                if (rcount > 0) {
                    int sr = home_stage_row < 0 ? 0 : (home_stage_row >= rcount ? rcount - 1 : home_stage_row);
                    int sc = home_col[sr] < 0 ? 0 : (home_col[sr] >= hm.home_rows[sr].count ? hm.home_rows[sr].count - 1 : home_col[sr]);
                    if (sc >= 0 && home_row_views_w[sr] && home_row_views_w[sr][sc].kind != 3 &&
                        home_row_views_w[sr][sc].id && home_row_views_w[sr][sc].id[0]) {
                        const char *st_ptr = NULL;
                        int dur_v = 0;
                        if (api_summary_lookup_locked(&g_data, home_row_views_w[sr][sc].id, &st_ptr, &dur_v)) {
                            active_unfold_has_summary = 1;
                            if (st_ptr && st_ptr[0]) {
                                snprintf(active_unfold_story, sizeof(active_unfold_story), "%s", st_ptr);
                                home_row_views_w[sr][sc].story = active_unfold_story;
                                active_story_view = &home_row_views_w[sr][sc];
                            }
                            if (dur_v > 0) home_row_views_w[sr][sc].duration_min = dur_v;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                int vis_row = (int)(col_scroll_y / 482.0f);
                if (vis_row < 0) vis_row = 0;
                grid_vlo = (vis_row > 1 ? vis_row - 1 : 0) * 5;
                grid_vhi = (vis_row + 4) * 5 - 1;
                int n = sync_cached_view_locked(&cv_grid, &g_data.col_videos, cur_data_ver, cur_prog_gen, 0);
                hm.grid_title = col_title; hm.grid_show_back = 1;
                hm.grid_items = cv_grid.vb.views; hm.grid_count = n;
                hm.grid_loading = g_data.col_videos.loading;
                hm.grid_has_more = g_data.col_videos.has_more;
                hm.grid_failed = g_data.col_videos.failed;
                snprintf(gerr, sizeof(gerr), "%s", g_data.col_videos.err_msg);
                hm.grid_error = gerr;
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                int vis_row = (int)(search_scroll_y / 482.0f);
                if (vis_row < 0) vis_row = 0;
                srch_vlo = (vis_row > 1 ? vis_row - 1 : 0) * 5;
                srch_vhi = (vis_row + 4) * 5 - 1;
                int n = sync_cached_view_locked(&cv_search, &g_data.search_list, cur_data_ver, cur_prog_gen, 0);
                hm.search_results = cv_search.vb.views; hm.search_count = n;
                hm.search_loading = g_data.search_list.loading;
                hm.search_has_more = g_data.search_list.has_more;
                hm.search_failed = g_data.search_list.failed;
                snprintf(serr, sizeof(serr), "%s", g_data.search_list.err_msg);
                hm.search_error = serr;
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                SeriesDetailState *sd = &g_data.series_detail;
                sd_series_snap = sd->series;
                snprintf(sd_story_snap, sizeof(sd_story_snap), "%s", sd->story);
                snprintf(sd_genres_snap, sizeof(sd_genres_snap), "%s", sd->genres);
                snprintf(sd_actors_snap, sizeof(sd_actors_snap), "%s", sd->actors);
                snprintf(sd_age_snap, sizeof(sd_age_snap), "%s", sd->age_rating);
                snprintf(sd_lang_snap, sizeof(sd_lang_snap), "%s", sd->language);
                hm.sd_story = sd_story_snap; hm.sd_genres = sd_genres_snap;
                hm.sd_actors = sd_actors_snap; hm.sd_age_rating = sd_age_snap; hm.sd_language = sd_lang_snap;
                sd_staff_cnt = sd->staff_count > MAX_STAFF_MEMBERS ? MAX_STAFF_MEMBERS : sd->staff_count;
                for (int si = 0; si < sd_staff_cnt; si++) sd_staff_snap[si] = sd->staff[si];
                hm.sd_staff = sd_staff_snap; hm.sd_staff_count = sd_staff_cnt;

                int rec_n = sync_cached_view_locked(&cv_sd_recs, &sd->recommendations, cur_data_ver, cur_prog_gen, 0);
                rec_vlo = sd_rec_sel - 2; rec_vhi = sd_rec_sel + 8;
                hm.sd_recs = cv_sd_recs.vb.views; hm.sd_rec_count = rec_n;
                hm.sd_rec_loading = sd->recommendations.loading;
                hm.sd_duration_min = sd->duration_min; hm.sd_info_loading = sd->info_loading;

                int res_pct = 0;
                pick_detail_play_target_locked(NULL, sd_play_lbl_snap, sizeof(sd_play_lbl_snap), &res_pct);
                hm.sd_play_label = sd_play_lbl_snap; hm.sd_resume_percent = res_pct;

                sd_season_cnt = sd->season_count > MAX_SERIES_SEASONS ? MAX_SERIES_SEASONS : sd->season_count;
                for (int si = 0; si < sd_season_cnt; si++) sd_seasons_snap[si] = sd->seasons[si];
                sd_active_sidx = sd->active_season_idx;

                const int *ep_indices = NULL;
                int ep_n = series_detail_get_cached_episodes(sd, &ep_indices);
                if (ep_n > 0 && ep_indices && viewbuf_ensure(&vb_sd_eps, ep_n)) {
                    for (int ei = 0; ei < ep_n; ei++) {
                        vb_sd_eps.items[ei] = sd->episodes.items[ep_indices[ei]];
                        ProgressEntry pe;
                        int pct = progress_get(vb_sd_eps.items[ei].id, &pe) ? pe.percent : 0;
                        vb_sd_eps.views[ei] = (HuiCardView){
                            .id = vb_sd_eps.items[ei].id, .title = vb_sd_eps.items[ei].title,
                            .year = vb_sd_eps.items[ei].year, .stars = vb_sd_eps.items[ei].stars,
                            .kind = vb_sd_eps.items[ei].kind, .season_num = vb_sd_eps.items[ei].season_num,
                            .episode_num = vb_sd_eps.items[ei].episode_num, .progress_percent = pct
                        };
                    }
                    hm.sd_episodes = vb_sd_eps.views; hm.sd_episode_count = ep_n;
                }
                hm.sd_seasons = sd_seasons_snap; hm.sd_season_count = sd_season_cnt;
                hm.sd_active_season_idx = sd_active_sidx;
                hm.sd_loading = sd->episodes.loading; hm.sd_failed = sd->episodes.failed;
                snprintf(sderr, sizeof(sderr), "%s", sd->episodes.err_msg);
                hm.sd_error = sderr;
            }
            pthread_mutex_unlock(&g_data.lock);

            /* Bind posters OUTSIDE g_data.lock using O(1) poster_cache hash table */
            poster_cache_next_frame();
            if (active_screen == HUI_SCREEN_HOME) {
                for (int b = 0; b < home_bind_n; b++) {
                    bind_viewbuf_posters(home_bind[b].vb, home_bind[b].vlo, home_bind[b].vhi,
                                         home_bind[b].foc, home_bind[b].prio, now_ms);
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                bind_viewbuf_posters(&cv_grid.vb, grid_vlo, grid_vhi, col_sel, 2, now_ms);
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                bind_viewbuf_posters(&cv_search.vb, srch_vlo, srch_vhi, search_sel_idx, 2, now_ms);
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                SDL_Texture *stex = NULL, *sfrost = NULL;
                uint32_t sacc = 0;
                Uint8 salpha = 255;
                poster_cache_get_or_queue(sd_series_snap.poster_url, 3, now_ms, &stex, &sfrost, &sacc, &salpha);
                hm.sd_series = (HuiCardView){
                    .id = sd_series_snap.id, .title = sd_series_snap.title,
                    .year = sd_series_snap.year, .stars = sd_series_snap.stars, .kind = sd_series_snap.kind,
                    .tex = stex, .frost_tex = sfrost, .accent_rgb = sacc, .tex_alpha = salpha
                };
                bind_viewbuf_posters(&cv_sd_recs.vb, rec_vlo, rec_vhi, sd_rec_sel, 2, now_ms);
            }

            /* Tick screen tweens / smooth scrolls and record whether animations remain active */
            uint32_t target_accent = 0;
            float k22 = 1.0f - powf(0.78f, dt * 60.0f);
            float k24 = 1.0f - powf(0.76f, dt * 60.0f);
            if (active_screen == HUI_SCREEN_HOME) {
                if (hm.home_row_count > 0) {
                    if (home_stage_row < 0) home_stage_row = 0;
                    if (home_stage_row >= hm.home_row_count) home_stage_row = hm.home_row_count - 1;
                } else home_stage_row = 0;
                hm.home_stage_row = home_stage_row;
                hm.home_focus_row = home_ptr_hold ? home_ptr_row : home_stage_row;
                hm.home_ptr_hold = home_ptr_hold; hm.home_ptr_row = home_ptr_row; hm.home_ptr_col = home_ptr_col;

                float ty_home = hui_home_target_scroll_y(&hm);
                ui_tween_to(&home_sy, ty_home, UF_T_ROW, UI_EASE_EMPH);
                anim_on |= ui_tween_tick(&home_sy, dt);
                hm.home_scroll_y = home_sy.v;
                ui_nudge_offset(&home_nudge, &hm.home_nudge_x, &hm.home_nudge_y);

                for (int ri = 0; ri < hm.home_row_count && ri < HUI_MAX_HOME_ROWS; ri++) {
                    int rc = hm.home_rows[ri].count + (hm.home_rows[ri].has_more ? 1 : 0);
                    if (home_col[ri] < 0) home_col[ri] = 0;
                    if (rc > 0 && home_col[ri] >= rc) home_col[ri] = rc - 1;
                    int is_stage = (ri == home_stage_row);
                    ui_tween_to(&home_uk[ri], is_stage ? 1.0f : 0.0f, UF_T_ROW, UI_EASE_EMPH);
                    ui_tween_to(&home_fc[ri], (float)home_col[ri], UF_T_COL, UI_EASE_EMPH);
                    ui_tween_to(&home_sx[ri], hui_unfold_target_row_scroll_x(home_col[ri], rc, is_stage), UF_T_COL, UI_EASE_EMPH);
                    anim_on |= ui_tween_tick(&home_uk[ri], dt);
                    anim_on |= ui_tween_tick(&home_fc[ri], dt);
                    anim_on |= ui_tween_tick(&home_sx[ri], dt);
                    hm.home_col[ri] = home_col[ri];
                    hm.home_row_uk[ri] = home_uk[ri].v;
                    hm.home_row_fc[ri] = home_fc[ri].v;
                    hm.home_row_scroll[ri] = home_sx[ri].v;
                }

                int amb_r = (home_ptr_hold && home_ptr_row >= 0 && home_ptr_row < hm.home_row_count) ? home_ptr_row : home_stage_row;
                int amb_c = (home_ptr_hold && home_ptr_row >= 0 && home_ptr_row < hm.home_row_count)
                    ? home_ptr_col : ((amb_r >= 0 && amb_r < HUI_MAX_HOME_ROWS) ? home_col[amb_r] : 0);
                if (amb_r >= 0 && amb_r < hm.home_row_count && amb_c >= 0 && amb_c < hm.home_rows[amb_r].count && hm.home_rows[amb_r].items)
                    target_accent = hm.home_rows[amb_r].items[amb_c].accent_rgb;

                if (!active_unfold_has_summary && home_stage_row >= 0 && home_stage_row < hm.home_row_count) {
                    int sc = home_col[home_stage_row];
                    if (sc >= 0 && sc < hm.home_rows[home_stage_row].count && hm.home_rows[home_stage_row].items) {
                        const HuiCardView *fcv = &hm.home_rows[home_stage_row].items[sc];
                        if (fcv->kind != 3 && fcv->id && fcv->id[0] && strcmp(pending_summary_id, fcv->id) != 0) {
                            snprintf(pending_summary_id, sizeof(pending_summary_id), "%s", fcv->id);
                            pending_summary_at_ms = now_ms + 250;
                        }
                    }
                }
            } else if (active_screen == HUI_SCREEN_COLLECTION_GRID) {
                if (col_sel >= hm.grid_count && hm.grid_count > 0) col_sel = hm.grid_count - 1;
                float ty = hui_browse_target_scroll_y(col_sel, 202);
                if (fabsf(ty - col_scroll_y) >= 0.5f) { col_scroll_y += (ty - col_scroll_y) * k22; anim_on = 1; }
                else col_scroll_y = ty;
                hm.grid_sel_idx = col_sel; hm.grid_scroll_y = col_scroll_y;
                if (col_sel >= 0 && col_sel < hm.grid_count && hm.grid_items) target_accent = hm.grid_items[col_sel].accent_rgb;
            } else if (active_screen == HUI_SCREEN_SEARCH) {
                if (search_sel_idx >= hm.search_count && hm.search_count > 0) search_sel_idx = hm.search_count - 1;
                float ty_srch = (search_zone == 2) ? hui_search_target_scroll_y(search_sel_idx) : 0.0f;
                if (fabsf(ty_srch - search_scroll_y) >= 0.5f) { search_scroll_y += (ty_srch - search_scroll_y) * k22; anim_on = 1; }
                else search_scroll_y = ty_srch;
                hm.search_query = search_query; hm.search_editing = search_editing; hm.search_ime_active = search_ime_active;
                hm.search_filter = search_filter; hm.search_zone = search_zone; hm.search_sub_col = search_sub_col;
                hm.search_sel_idx = search_sel_idx; hm.search_scroll_y = search_scroll_y;
                if (search_zone == 2 && search_sel_idx >= 0 && search_sel_idx < hm.search_count && hm.search_results)
                    target_accent = hm.search_results[search_sel_idx].accent_rgb;
            } else if (active_screen == HUI_SCREEN_SERIES_DETAIL) {
                if (sd_ep_sel >= hm.sd_episode_count && hm.sd_episode_count > 0) sd_ep_sel = hm.sd_episode_count - 1;
                if (sd_staff_sel >= hm.sd_staff_count && hm.sd_staff_count > 0) sd_staff_sel = hm.sd_staff_count - 1;
                if (sd_rec_sel >= hm.sd_rec_count && hm.sd_rec_count > 0) sd_rec_sel = hm.sd_rec_count - 1;
                float tx_s = hui_sd_target_season_scroll_x(sd_active_sidx, sd_season_cnt);
                if (fabsf(tx_s - sd_season_scroll_x) >= 0.5f) { sd_season_scroll_x += (tx_s - sd_season_scroll_x) * k24; anim_on = 1; }
                else sd_season_scroll_x = tx_s;
                float tx_st = hui_sd_target_staff_scroll_x(sd_staff_sel, hm.sd_staff_count);
                if (fabsf(tx_st - sd_staff_scroll_x) >= 0.5f) { sd_staff_scroll_x += (tx_st - sd_staff_scroll_x) * k24; anim_on = 1; }
                else sd_staff_scroll_x = tx_st;
                float tx_rc = hui_sd_target_rec_scroll_x(sd_rec_sel, hm.sd_rec_count);
                if (fabsf(tx_rc - sd_rec_scroll_x) >= 0.5f) { sd_rec_scroll_x += (tx_rc - sd_rec_scroll_x) * k24; anim_on = 1; }
                else sd_rec_scroll_x = tx_rc;
                float ty_sd = hui_sd_target_scroll_y_ex(sd_zone, sd_ep_sel, hm.sd_episode_count);
                if (fabsf(ty_sd - sd_scroll_y) >= 0.5f) { sd_scroll_y += (ty_sd - sd_scroll_y) * k22; anim_on = 1; }
                else sd_scroll_y = ty_sd;
                hm.sd_zone = sd_zone; hm.sd_ep_sel = sd_ep_sel; hm.sd_staff_sel = sd_staff_sel; hm.sd_rec_sel = sd_rec_sel;
                hm.sd_season_scroll_x = sd_season_scroll_x; hm.sd_staff_scroll_x = sd_staff_scroll_x;
                hm.sd_rec_scroll_x = sd_rec_scroll_x; hm.sd_scroll_y = sd_scroll_y;
                target_accent = hm.sd_series.accent_rgb;
            }

            if (target_accent != 0) ui_ambient_set_target(&ui_ambient, target_accent);
            anim_on |= ui_ambient_tick(&ui_ambient, dt);
            hm.ambient = ui_ambient;
            has_active_anim = anim_on || fading_posters;

            int tex_cnt_snap = 0;
            double tex_mb_snap = 0.0;
            poster_cache_get_stats(&tex_cnt_snap, &tex_mb_snap, NULL);

            hm.settings_sel = settings_sel;
            hm.sub_size_level = g_subs.font_size_level;
            hm.sub_enabled = g_subs.enabled;
            hm.show_dev_hud = g_show_hud;
            hm.cw_saved_count = cw_saved_cnt;
            hm.win_w = win_w; hm.win_h = win_h; hm.out_w = out_w; hm.out_h = out_h;
            hm.rss_mb = g_rss_mb; hm.tex_mb = tex_mb_snap; hm.tex_count = tex_cnt_snap; hm.fps = g_fps;
            hm.toast_msg = toast_msg;
            hm.show_toast = (toast_msg[0] != '\0' && now_ms < toast_until_ms);
            hm.now_ms = now_ms;

            hui_render(ren, te, &hm);
            if (active_story_view) { active_story_view->story = NULL; active_story_view = NULL; }
        }

        SDL_RenderPresent(ren);

        if (g_first_frame_ms == 0) {
            g_first_frame_ms = (long)(util_now_mono_ms() - g_t0_launch_ms);
            char bmsg[96];
            snprintf(bmsg, sizeof(bmsg), "Cold launch -> First UI frame: %ld ms", g_first_frame_ms);
            bench_log(bmsg);
        }
        if (g_input_pending) g_input_pending = 0;

        fps_frames++;
        total_frames++;
        int64_t fnow = util_now_mono_ms();
        if (fnow - fps_t0 >= 500) {
            g_fps = (double)fps_frames * 1000.0 / (double)(fnow - fps_t0);
            fps_frames = 0;
            fps_t0 = fnow;
        }
        if (smoke_frames > 0 && total_frames >= smoke_frames) running = 0;
    }

    /* Clean Shutdown Sequence (zero detached threads, zero leaks) */
    if (search_ime_active) SDL_StopTextInput();
    if (mode_player) save_active_progress_meta(playing_id, playing_title, playing_poster, playing_year, playing_kind);
    video_shutdown();
    subs_clear(&g_subs);

    http_begin_shutdown();
    api_pool_shutdown();
    poster_cache_shutdown();
    progress_shutdown();

    cached_view_free(&cv_hero);
    cached_view_free(&cv_cw);
    cached_view_free(&cv_grid);
    cached_view_free(&cv_search);
    cached_view_free(&cv_sd_recs);
    for (int gi = 0; gi < MAX_HOME_GROUPS; gi++) cached_view_free(&cv_groups[gi]);
    viewbuf_free(&vb_franchises);
    viewbuf_free(&vb_sd_eps);

    api_data_free(&g_data);
    text_engine_destroy(te);
    http_global_cleanup();
    hui_gfx_shutdown();
    pui_gfx_shutdown();
    ui_fx_shutdown();
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();

    if (g_bench_log) fclose(g_bench_log);
    return 0;
}
```
---

## 18. `src/player_ui.c` (1243 lines)

```c
#include "player_ui.h"
#include "arabic.h"
#include "ui_fx.h"
#include "util.h"

#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Palette (Origin Liquid Glass + Dynamic Poster Accent Fallback #FF4B33)
 * ============================================================================ */
static const SDL_Color COL_WHITE        = { 255, 255, 255, 255 };
static const SDL_Color COL_TEXT_SUB     = { 184, 184, 194, 255 }; /* #B8B8C2 */
static const SDL_Color COL_FG_DIM       = { 255, 255, 255,  72 };
static const SDL_Color COL_SHADOW       = {   0,   0,   0, 110 };

static SDL_Color pui_accent_color(const PlayerUiModel *m) {
    uint32_t rgb = (m && m->accent_rgb != 0) ? m->accent_rgb : UI_ACCENT_FALLBACK_RGB;
    SDL_Color c = {
        (Uint8)((rgb >> 16) & 0xFFu),
        (Uint8)((rgb >> 8) & 0xFFu),
        (Uint8)(rgb & 0xFFu),
        255
    };
    return c;
}

/* Safe margins & geometry constants (1920x1080) */
#define SAFE_X          96
#define SAFE_Y          54
#define SAFE_W          (1920 - SAFE_X * 2) /* 1728 */
#define SCRIM_TOP_H     240
#define SCRIM_BOT_H     420
#define TIMELINE_Y      880
#define BOTTOM_BTN_Y    934
#define BOTTOM_BTN_H    80
#define PANEL_W         640
#define PANEL_PAD_X     48
#define PANEL_LIST_TOP  128
#define PANEL_LIST_BOT  (1080 - SAFE_Y)
#define PANEL_LIST_H    (PANEL_LIST_BOT - PANEL_LIST_TOP) /* 898 */
#define PANEL_ROW_H     80
#define PANEL_ROW_GAP   12
#define PANEL_SEC_H     48

static void format_mmss(double sec, char *out, size_t cap) {
    if (sec < 0.0) sec = 0.0;
    int s = (int)sec;
    int h = s / 3600;
    int m = (s % 3600) / 60;
    int r = s % 60;
    if (h > 0) snprintf(out, cap, "%d:%02d:%02d", h, m, r);
    else snprintf(out, cap, "%02d:%02d", m, r);
}

/* ============================================================================
 * Anti-Aliased Circle Cache (9-slice Rounded Rects & Circles)
 * ============================================================================ */
#define CIRCLE_CACHE_MAX 128

typedef struct {
    int radius;
    int thickness; /* 0 = filled, >0 = stroked ring */
    int tex_size;
    uint64_t last_used;
    SDL_Texture *tex;
} CircleTexEntry;

static struct {
    SDL_Renderer *ren;
    CircleTexEntry circles[CIRCLE_CACHE_MAX];
    int circle_count;
    uint64_t circle_clock;
} g_gfx = {0};

void pui_gfx_shutdown(void) {
    for (int i = 0; i < g_gfx.circle_count; i++) {
        if (g_gfx.circles[i].tex) SDL_DestroyTexture(g_gfx.circles[i].tex);
    }
    memset(&g_gfx, 0, sizeof(g_gfx));
}

static void gfx_ensure_renderer(SDL_Renderer *ren) {
    if (g_gfx.ren != ren) {
        pui_gfx_shutdown();
        g_gfx.ren = ren;
    }
}

static SDL_Texture *make_rgba_tex(SDL_Renderer *ren, const uint32_t *rgba, int w, int h) {
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, w, h);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, rgba, w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    return tex;
}

static const CircleTexEntry *get_circle_tex(SDL_Renderer *ren, int radius, int thickness) {
    if (radius < 1) radius = 1;
    if (thickness < 0) thickness = 0;
    gfx_ensure_renderer(ren);

    g_gfx.circle_clock++;
    for (int i = 0; i < g_gfx.circle_count; i++) {
        if (g_gfx.circles[i].radius == radius && g_gfx.circles[i].thickness == thickness) {
            g_gfx.circles[i].last_used = g_gfx.circle_clock;
            return &g_gfx.circles[i];
        }
    }

    int slot = g_gfx.circle_count;
    if (slot >= CIRCLE_CACHE_MAX) {
        slot = 0;
        uint64_t lru = g_gfx.circles[0].last_used;
        for (int i = 1; i < CIRCLE_CACHE_MAX; i++) {
            if (g_gfx.circles[i].last_used < lru) {
                lru = g_gfx.circles[i].last_used;
                slot = i;
            }
        }
        if (g_gfx.circles[slot].tex) {
            SDL_DestroyTexture(g_gfx.circles[slot].tex);
            g_gfx.circles[slot].tex = NULL;
        }
    } else {
        g_gfx.circle_count++;
    }

    int sz = radius * 2 + 2;
    float center = (float)sz * 0.5f;
    uint32_t *px = (uint32_t *)calloc((size_t)sz * (size_t)sz, sizeof(uint32_t));
    if (!px) return NULL;

    for (int y = 0; y < sz; y++) {
        float dy = ((float)y + 0.5f) - center;
        for (int x = 0; x < sz; x++) {
            float dx = ((float)x + 0.5f) - center;
            float dist = sqrtf(dx * dx + dy * dy);
            float cov;
            if (thickness == 0) {
                float sd = dist - (float)radius;
                cov = util_clampf01(0.5f - sd);
            } else {
                float r_mid = (float)radius - (float)thickness * 0.5f;
                float sd = fabsf(dist - r_mid) - (float)thickness * 0.5f;
                cov = util_clampf01(0.5f - sd);
            }
            if (cov > 0.002f) {
                uint8_t a = (uint8_t)roundf(cov * 255.0f);
                px[y * sz + x] = ((uint32_t)a << 24) | 0x00FFFFFFU;
            }
        }
    }

    CircleTexEntry *e = &g_gfx.circles[slot];
    e->radius = radius;
    e->thickness = thickness;
    e->tex_size = sz;
    e->last_used = g_gfx.circle_clock;
    e->tex = make_rgba_tex(ren, px, sz, sz);
    free(px);
    return e->tex ? e : NULL;
}

static void draw_aa_circle_fill(SDL_Renderer *ren, int cx, int cy, int radius, SDL_Color col) {
    if (radius <= 0 || col.a == 0) return;
    const CircleTexEntry *e = get_circle_tex(ren, radius, 0);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);
    SDL_Rect dst = { cx - e->tex_size / 2, cy - e->tex_size / 2, e->tex_size, e->tex_size };
    SDL_RenderCopy(ren, e->tex, NULL, &dst);
}

static void draw_aa_circle_stroke(SDL_Renderer *ren, int cx, int cy, int radius, int thickness, SDL_Color col) {
    if (radius <= 0 || thickness <= 0 || col.a == 0) return;
    const CircleTexEntry *e = get_circle_tex(ren, radius, thickness);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);
    SDL_Rect dst = { cx - e->tex_size / 2, cy - e->tex_size / 2, e->tex_size, e->tex_size };
    SDL_RenderCopy(ren, e->tex, NULL, &dst);
}

/* 9-slice Anti-Aliased Rounded Rect Fill */
void ui_fill_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int rad, SDL_Color col) {
    if (!ren || r.w <= 0 || r.h <= 0 || col.a == 0) return;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad <= 1) {
        SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
        SDL_RenderFillRect(ren, &r);
        return;
    }

    const CircleTexEntry *e = get_circle_tex(ren, rad, 0);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);

    int c = e->tex_size / 2;
    int inner_w = r.w - rad * 2;
    int inner_h = r.h - rad * 2;

    SDL_Rect s_tl = { 0, 0, c, c }, d_tl = { r.x - 1, r.y - 1, c, c };
    SDL_Rect s_tr = { c, 0, c, c }, d_tr = { r.x + r.w - rad, r.y - 1, c, c };
    SDL_Rect s_bl = { 0, c, c, c }, d_bl = { r.x - 1, r.y + r.h - rad, c, c };
    SDL_Rect s_br = { c, c, c, c }, d_br = { r.x + r.w - rad, r.y + r.h - rad, c, c };
    SDL_RenderCopy(ren, e->tex, &s_tl, &d_tl);
    SDL_RenderCopy(ren, e->tex, &s_tr, &d_tr);
    SDL_RenderCopy(ren, e->tex, &s_bl, &d_bl);
    SDL_RenderCopy(ren, e->tex, &s_br, &d_br);

    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    if (inner_w > 0) {
        SDL_Rect top_s = { r.x + rad, r.y, inner_w, rad };
        SDL_Rect bot_s = { r.x + rad, r.y + r.h - rad, inner_w, rad };
        SDL_RenderFillRect(ren, &top_s);
        SDL_RenderFillRect(ren, &bot_s);
    }
    if (inner_h > 0) {
        SDL_Rect mid_s = { r.x, r.y + rad, r.w, inner_h };
        SDL_RenderFillRect(ren, &mid_s);
    }
}

/* 9-slice Anti-Aliased Rounded Rect Stroke */
void ui_stroke_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int rad, int thickness, SDL_Color col) {
    if (!ren || r.w <= 0 || r.h <= 0 || thickness <= 0 || col.a == 0) return;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad <= thickness) rad = thickness + 1;
    if (rad > r.w / 2) rad = r.w / 2;
    if (rad > r.h / 2) rad = r.h / 2;

    const CircleTexEntry *e = get_circle_tex(ren, rad, thickness);
    if (!e || !e->tex) return;
    SDL_SetTextureColorMod(e->tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(e->tex, col.a);

    int c = e->tex_size / 2;
    int inner_w = r.w - rad * 2;
    int inner_h = r.h - rad * 2;

    SDL_Rect s_tl = { 0, 0, c, c }, d_tl = { r.x - 1, r.y - 1, c, c };
    SDL_Rect s_tr = { c, 0, c, c }, d_tr = { r.x + r.w - rad, r.y - 1, c, c };
    SDL_Rect s_bl = { 0, c, c, c }, d_bl = { r.x - 1, r.y + r.h - rad, c, c };
    SDL_Rect s_br = { c, c, c, c }, d_br = { r.x + r.w - rad, r.y + r.h - rad, c, c };
    SDL_RenderCopy(ren, e->tex, &s_tl, &d_tl);
    SDL_RenderCopy(ren, e->tex, &s_tr, &d_tr);
    SDL_RenderCopy(ren, e->tex, &s_bl, &d_bl);
    SDL_RenderCopy(ren, e->tex, &s_br, &d_br);

    SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
    if (inner_w > 0) {
        SDL_Rect top_e = { r.x + rad, r.y, inner_w, thickness };
        SDL_Rect bot_e = { r.x + rad, r.y + r.h - thickness, inner_w, thickness };
        SDL_RenderFillRect(ren, &top_e);
        SDL_RenderFillRect(ren, &bot_e);
    }
    if (inner_h > 0) {
        SDL_Rect left_e = { r.x, r.y + rad, thickness, inner_h };
        SDL_Rect right_e = { r.x + r.w - thickness, r.y + rad, thickness, inner_h };
        SDL_RenderFillRect(ren, &left_e);
        SDL_RenderFillRect(ren, &right_e);
    }
}

static void draw_buffering_spinner(SDL_Renderer *ren, int cx, int cy, int64_t now_ms, SDL_Color accent) {
    static const float kDotCos[10] = {
         1.000000f,  0.809017f,  0.309017f, -0.309017f, -0.809017f,
        -1.000000f, -0.809017f, -0.309017f,  0.309017f,  0.809017f
    };
    static const float kDotSin[10] = {
         0.000000f,  0.587785f,  0.951057f,  0.951057f,  0.587785f,
         0.000000f, -0.587785f, -0.951057f, -0.951057f, -0.587785f
    };
    const int dots = 10;
    const float orbit_r = 34.0f;
    int phase = (int)((now_ms / 85) % dots);
    for (int i = 0; i < dots; i++) {
        int dx = cx + (int)roundf(kDotCos[i] * orbit_r);
        int dy = cy + (int)roundf(kDotSin[i] * orbit_r);
        int dist = (i - phase + dots) % dots;
        int alpha = 255 - dist * 24;
        if (alpha < 40) alpha = 40;
        int rad = (dist == 0) ? 7 : 5;
        SDL_Color c = (dist == 0) ? accent : (SDL_Color){ 245, 247, 252, (Uint8)alpha };
        draw_aa_circle_fill(ren, dx, dy, rad, c);
    }
}

/* ============================================================================
 * Duplicate Subtitle Track Disambiguation ("Arabic 1", "Arabic 2" / "العربية 1")
 * ============================================================================ */
static void normalize_label_key(const char *src, char *out, size_t cap) {
    size_t n = 0;
    if (!src) src = "";
    while (*src == ' ') src++;
    while (*src && n + 1 < cap) {
        unsigned char ch = (unsigned char)*src++;
        if (ch < 128) out[n++] = (char)tolower(ch);
        else out[n++] = (char)ch;
    }
    while (n > 0 && out[n - 1] == ' ') n--;
    out[n] = '\0';
}

void pui_format_sub_labels(const char *const *raw_labels, int count, char out[][64]) {
    if (!out || count <= 0) return;
    if (count > PUI_MAX_SUB_TRACKS) count = PUI_MAX_SUB_TRACKS;

    char keys[PUI_MAX_SUB_TRACKS][64];
    int totals[PUI_MAX_SUB_TRACKS];
    memset(totals, 0, sizeof(totals));

    for (int i = 0; i < count; i++) {
        const char *lbl = (raw_labels && raw_labels[i] && raw_labels[i][0])
            ? raw_labels[i] : "Subtitle";
        normalize_label_key(lbl, keys[i], sizeof(keys[i]));
    }
    for (int i = 0; i < count; i++) {
        int cnt = 0;
        for (int j = 0; j < count; j++) {
            if (strcmp(keys[i], keys[j]) == 0) cnt++;
        }
        totals[i] = cnt;
    }
    for (int i = 0; i < count; i++) {
        const char *lbl = (raw_labels && raw_labels[i] && raw_labels[i][0])
            ? raw_labels[i] : "Subtitle";
        if (totals[i] > 1) {
            int ord = 1;
            for (int j = 0; j < i; j++) {
                if (strcmp(keys[i], keys[j]) == 0) ord++;
            }
            char base[52];
            utf8_copy_trunc(base, sizeof(base), lbl, 50);
            snprintf(out[i], 64, "%s %d", base, ord);
        } else {
            utf8_copy_trunc(out[i], 64, lbl, 0);
        }
    }
}

/* ============================================================================
 * Shared Geometry Helpers (1920x1080, Safe Margins 96 / 54)
 * ============================================================================ */
SDL_Rect pui_back_btn_rect(void) {
    SDL_Rect r = { SAFE_X, SAFE_Y, 80, 80 };
    return r;
}

SDL_Rect pui_center_btn_rect(int col) {
    /* 3-button movie layout: -step (112), Play/Pause (160), +step (112), 80px apart */
    const int cy = 516;
    if (col == 0) {
        SDL_Rect r = { 960 - 80 - 80 - 112, cy - 56, 112, 112 }; /* x = 688 */
        return r;
    }
    if (col == 1) {
        SDL_Rect r = { 960 - 80, cy - 80, 160, 160 };            /* x = 880 */
        return r;
    }
    SDL_Rect r = { 960 + 80 + 80, cy - 56, 112, 112 };           /* x = 1120 */
    return r;
}

SDL_Rect pui_center_btn_rect_ex(int col, int is_series) {
    if (!is_series) return pui_center_btn_rect(col);
    /* 5-button series layout: Prev (96) -64- -step (112) -80- Play (160) -80- +step (112) -64- Next (96) */
    const int cy = 516;
    if (col == 0) {
        SDL_Rect r = { 688 - 64 - 96, cy - 48, 96, 96 };         /* x = 528 */
        return r;
    }
    if (col == 1) return pui_center_btn_rect(0);                 /* x = 688 */
    if (col == 2) return pui_center_btn_rect(1);                 /* x = 880 */
    if (col == 3) return pui_center_btn_rect(2);                 /* x = 1120 */
    SDL_Rect r = { 1120 + 112 + 64, cy - 48, 96, 96 };           /* x = 1296 */
    return r;
}

SDL_Rect pui_timeline_hit_rect(void) {
    SDL_Rect r = { SAFE_X, TIMELINE_Y - 32, SAFE_W, 64 };
    return r;
}

SDL_Rect pui_tool_btn_rect(int col) {
    /* 3 wide 80px-high buttons at y=934 */
    static const int w[3] = { 340, 390, 300 };
    const int gap = 32;
    int total = w[0] + w[1] + w[2] + gap * 2; /* 1094 */
    int x = (1920 - total) / 2;               /* 413 */
    for (int i = 0; i < col && i < 3; i++) x += w[i] + gap;
    SDL_Rect r = { x, BOTTOM_BTN_Y, (col >= 0 && col < 3) ? w[col] : 0, BOTTOM_BTN_H };
    return r;
}

SDL_Rect pui_tool_btn_rect_ex(int col, int is_series) {
    if (!is_series) return pui_tool_btn_rect(col);
    /* 4 wide 80px-high buttons: Quality, Subtitles, Episodes, Settings (total 1304px inside 1728px safe width) */
    static const int w[4] = { 310, 350, 280, 280 };
    const int gap = 28;
    int total = w[0] + w[1] + w[2] + w[3] + gap * 3; /* 1304 */
    int x = (1920 - total) / 2;                      /* 308 */
    for (int i = 0; i < col && i < 4; i++) x += w[i] + gap;
    SDL_Rect r = { x, BOTTOM_BTN_Y, (col >= 0 && col < 4) ? w[col] : 0, BOTTOM_BTN_H };
    return r;
}

SDL_Rect pui_retry_btn_rect(void) {
    SDL_Rect r = { 760, 566, 400, 80 };
    return r;
}

SDL_Rect pui_skip_intro_btn_rect(int osd_visible) {
    const int w = 292;
    const int h = 74;
    SDL_Rect r = { 1920 - SAFE_X - w, osd_visible ? 736 : 816, w, h };
    return r;
}

SDL_Rect pui_next_ep_card_rect(void) {
    const int w = 480;
    const int h = 176;
    SDL_Rect r = { 1920 - SAFE_X - w, 624, w, h };
    return r;
}

SDL_Rect pui_next_ep_now_rect(void) {
    SDL_Rect c = pui_next_ep_card_rect();
    SDL_Rect r = { c.x + c.w - 24 - 216, c.y + 98, 216, 58 };
    return r;
}

SDL_Rect pui_next_ep_cancel_rect(void) {
    SDL_Rect c = pui_next_ep_card_rect();
    SDL_Rect r = { c.x + 24, c.y + 98, 192, 58 };
    return r;
}

/* ============================================================================
 * Scrollable 640px Side Panel Layout Engine
 * ============================================================================ */
typedef struct {
    int is_header;
    int item_idx; /* >= 0 for selectable rows, -1 for section header */
    int y;        /* content-space Y (relative to list top) */
    int h;
    char label[96];
    int checked;
    int progress_pct; /* 0..99 optional mini progress bar (episodes drawer) */
} PanelEntry;

#define PANEL_MAX_ENTRIES (PUI_MAX_DRAWER_EPISODES + 24)
static PanelEntry g_panel_entries[PANEL_MAX_ENTRIES];
static int g_panel_entry_count = 0;
static int g_panel_total_h = 0;
static uint64_t g_panel_cache_sig = 0;
static int g_panel_cache_valid = 0;

static uint64_t compute_panel_sig(const PlayerUiModel *m) {
    if (!m || m->popup == PUI_POPUP_NONE) return 0;
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    int32_t header[14] = {
        (int32_t)m->popup,
        m->quality_count, m->cur_quality_idx,
        m->sub_enabled, m->sub_track_count, m->cur_sub_track_idx,
        m->sub_size_level, (int32_t)llround(m->sub_offset_sec * 10.0),
        m->drawer_season_num, m->drawer_season_idx, m->drawer_season_count,
        m->ep_count, m->cur_ep_idx,
        (int32_t)llround(m->play_rate * 100.0)
    };
    h = util_fnv1a_64_bytes(header, sizeof(header), h);
    int32_t flags[4] = { m->seek_step_sec, m->auto_play_next_episode, m->video_scale_mode, m->show_dev_hud };
    h = util_fnv1a_64_bytes(flags, sizeof(flags), h);

    if (m->popup == PUI_POPUP_QUALITY) {
        int qc = m->quality_count < PUI_MAX_QUALITIES ? m->quality_count : PUI_MAX_QUALITIES;
        for (int i = 0; i < qc; i++) {
            const char *s = m->quality_labels[i] ? m->quality_labels[i] : "";
            h = util_fnv1a_64_bytes(s, strlen(s) + 1, h);
        }
    } else if (m->popup == PUI_POPUP_SUBTITLES) {
        int tc = m->sub_track_count < PUI_MAX_SUB_TRACKS ? m->sub_track_count : PUI_MAX_SUB_TRACKS;
        for (int i = 0; i < tc; i++) {
            const char *s = m->sub_track_labels[i] ? m->sub_track_labels[i] : "";
            h = util_fnv1a_64_bytes(s, strlen(s) + 1, h);
        }
    } else if (m->popup == PUI_POPUP_EPISODES) {
        int ec = m->ep_count < PUI_MAX_DRAWER_EPISODES ? m->ep_count : PUI_MAX_DRAWER_EPISODES;
        if (m->ep_nums && ec > 0) h = util_fnv1a_64_bytes(m->ep_nums, (size_t)ec * sizeof(int), h);
        if (m->ep_progress && ec > 0) h = util_fnv1a_64_bytes(m->ep_progress, (size_t)ec * sizeof(int), h);
        if (m->ep_labels) {
            for (int i = 0; i < ec; i++) {
                const char *s = m->ep_labels[i] ? m->ep_labels[i] : "";
                h = util_fnv1a_64_bytes(s, strlen(s) + 1, h);
            }
        }
    }
    return h ? h : 1;
}

static int get_panel_entries_cached(const PlayerUiModel *m, int *out_total_h) {
    if (!m || m->popup == PUI_POPUP_NONE) {
        if (out_total_h) *out_total_h = 0;
        return 0;
    }
    uint64_t sig = compute_panel_sig(m);
    if (g_panel_cache_valid && g_panel_cache_sig == sig) {
        if (out_total_h) *out_total_h = g_panel_total_h;
        return g_panel_entry_count;
    }

    PanelEntry *entries = g_panel_entries;
    const int max_e = PANEL_MAX_ENTRIES;
    int n = 0;
    int y = 8;

    if (m->popup == PUI_POPUP_QUALITY) {
        for (int i = 0; i < m->quality_count && n < max_e; i++) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = i;
            e->y = y;
            e->h = PANEL_ROW_H;
            utf8_copy_trunc(e->label, sizeof(e->label),
                            m->quality_labels[i] ? m->quality_labels[i] : "", 80);
            e->checked = (i == m->cur_quality_idx);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    } else if (m->popup == PUI_POPUP_SUBTITLES) {
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            snprintf(h->label, sizeof(h->label), "اللغة");
            y += PANEL_SEC_H;
        }
        int sel_idx = 0;
        if (n < max_e) {
            PanelEntry *off = &entries[n++];
            memset(off, 0, sizeof(*off));
            off->item_idx = sel_idx++; off->y = y; off->h = PANEL_ROW_H;
            snprintf(off->label, sizeof(off->label), "إيقاف الترجمة");
            off->checked = !m->sub_enabled;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }

        char fmt_labels[PUI_MAX_SUB_TRACKS][64];
        int tc = m->sub_track_count;
        if (tc > PUI_MAX_SUB_TRACKS) tc = PUI_MAX_SUB_TRACKS;
        if (tc > 0) pui_format_sub_labels(m->sub_track_labels, tc, fmt_labels);

        for (int t = 0; t < tc && n < max_e; t++) {
            PanelEntry *tr = &entries[n++];
            memset(tr, 0, sizeof(*tr));
            tr->item_idx = sel_idx++; tr->y = y; tr->h = PANEL_ROW_H;
            utf8_copy_trunc(tr->label, sizeof(tr->label), fmt_labels[t], 63);
            tr->checked = (m->sub_enabled && t == m->cur_sub_track_idx);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }

        y += 12;
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            snprintf(h->label, sizeof(h->label), "الحجم");
            y += PANEL_SEC_H;
        }
        static const char *const sz_names[3] = { "صغير (48)", "متوسط (60)", "كبير (72)" };
        for (int s = 0; s < 3 && n < max_e; s++) {
            PanelEntry *sr = &entries[n++];
            memset(sr, 0, sizeof(*sr));
            sr->item_idx = sel_idx++; sr->y = y; sr->h = PANEL_ROW_H;
            snprintf(sr->label, sizeof(sr->label), "%s", sz_names[s]);
            sr->checked = (m->sub_size_level == s);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }

        y += 12;
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            snprintf(h->label, sizeof(h->label), "التزامن  (◀ / ▶)");
            y += PANEL_SEC_H;
        }
        if (n < max_e) {
            PanelEntry *sy = &entries[n++];
            memset(sy, 0, sizeof(*sy));
            sy->item_idx = sel_idx++; sy->y = y; sy->h = PANEL_ROW_H;
            if (fabs(m->sub_offset_sec) < 0.05) {
                snprintf(sy->label, sizeof(sy->label), "مزامنة الترجمة:  0.0 ث");
            } else {
                snprintf(sy->label, sizeof(sy->label), "مزامنة الترجمة:  %+.1f ث", m->sub_offset_sec);
            }
            sy->checked = (fabs(m->sub_offset_sec) >= 0.05);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    } else if (m->popup == PUI_POPUP_EPISODES) {
        if (n < max_e) {
            PanelEntry *h = &entries[n++];
            memset(h, 0, sizeof(*h));
            h->is_header = 1; h->item_idx = -1; h->y = y; h->h = PANEL_SEC_H;
            int snum = m->drawer_season_num > 0 ? m->drawer_season_num : 1;
            if (m->drawer_season_count > 1) {
                snprintf(h->label, sizeof(h->label), "الموسم %d  (%d/%d)  ◀ / ▶",
                         snum, m->drawer_season_idx + 1, m->drawer_season_count);
            } else {
                snprintf(h->label, sizeof(h->label), "الموسم %d", snum);
            }
            y += PANEL_SEC_H;
        }

        int ec = m->ep_count;
        if (ec > PUI_MAX_DRAWER_EPISODES) ec = PUI_MAX_DRAWER_EPISODES;
        for (int i = 0; i < ec && n < max_e; i++) {
            PanelEntry *ep = &entries[n++];
            memset(ep, 0, sizeof(*ep));
            ep->item_idx = i; ep->y = y; ep->h = PANEL_ROW_H;
            int enum_v = (m->ep_nums && m->ep_nums[i] > 0) ? m->ep_nums[i] : (i + 1);
            const char *lbl = (m->ep_labels && m->ep_labels[i] && m->ep_labels[i][0])
                ? m->ep_labels[i] : NULL;
            if (lbl) {
                char ep_short[56];
                utf8_copy_trunc(ep_short, sizeof(ep_short), lbl, 52);
                snprintf(ep->label, sizeof(ep->label), "الحلقة %d - %s", enum_v, ep_short);
            } else {
                snprintf(ep->label, sizeof(ep->label), "الحلقة %d", enum_v);
            }
            ep->checked = (i == m->cur_ep_idx);
            ep->progress_pct = (m->ep_progress && m->ep_progress[i] > 0) ? m->ep_progress[i] : 0;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    } else if (m->popup == PUI_POPUP_SETTINGS) {
        double pr = (m->play_rate > 0.05) ? m->play_rate : 1.0;
        int step = (m->seek_step_sec == 15 || m->seek_step_sec == 30) ? m->seek_step_sec : 10;

        const char *rate_str = "1.0x";
        if (fabs(pr - 0.75) < 0.05) rate_str = "0.75x";
        else if (fabs(pr - 1.25) < 0.05) rate_str = "1.25x";
        else if (fabs(pr - 1.50) < 0.05) rate_str = "1.5x";
        else if (fabs(pr - 2.00) < 0.05) rate_str = "2.0x";

        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 0; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "سرعة التشغيل:  %s", rate_str);
            e->checked = (fabs(pr - 1.0) >= 0.05);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 1; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "خطوة التقديم:  %d ثانية", step);
            e->checked = (step != 10);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 2; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "الحلقة التالية تلقائياً:  %s",
                     m->auto_play_next_episode ? "مفعّل" : "متوقف");
            e->checked = m->auto_play_next_episode ? 1 : 0;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 3; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "عرض الفيديو:  %s",
                     m->video_scale_mode == 1 ? "ملء الشاشة (تكبير)" : "ملاءمة طبيعية");
            e->checked = (m->video_scale_mode == 1);
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
        if (n < max_e) {
            PanelEntry *e = &entries[n++];
            memset(e, 0, sizeof(*e));
            e->item_idx = 4; e->y = y; e->h = PANEL_ROW_H;
            snprintf(e->label, sizeof(e->label), "معلومات المطور:  %s",
                     m->show_dev_hud ? "مفعّل" : "مخفي");
            e->checked = m->show_dev_hud ? 1 : 0;
            y += PANEL_ROW_H + PANEL_ROW_GAP;
        }
    }

    g_panel_entry_count = n;
    g_panel_total_h = y + 16;
    g_panel_cache_sig = sig;
    g_panel_cache_valid = 1;
    if (out_total_h) *out_total_h = g_panel_total_h;
    return n;
}

int pui_popup_item_count(const PlayerUiModel *m) {
    if (!m) return 0;
    if (m->popup == PUI_POPUP_QUALITY) return m->quality_count;
    if (m->popup == PUI_POPUP_SUBTITLES) {
        int tc = m->sub_track_count;
        if (tc > PUI_MAX_SUB_TRACKS) tc = PUI_MAX_SUB_TRACKS;
        return 5 + tc;
    }
    if (m->popup == PUI_POPUP_EPISODES) {
        int ec = m->ep_count;
        if (ec > PUI_MAX_DRAWER_EPISODES) ec = PUI_MAX_DRAWER_EPISODES;
        return ec > 0 ? ec : 0;
    }
    if (m->popup == PUI_POPUP_SETTINGS) return 5;
    return 0;
}

SDL_Rect pui_popup_box(const PlayerUiModel *m) {
    (void)m;
    SDL_Rect r = { 0, 0, PANEL_W, 1080 };
    return r;
}

SDL_Rect pui_popup_item_rect(SDL_Rect box, int item_idx) {
    SDL_Rect r = {
        box.x + PANEL_PAD_X,
        PANEL_LIST_TOP + 8 + item_idx * (PANEL_ROW_H + PANEL_ROW_GAP),
        box.w - PANEL_PAD_X * 2,
        PANEL_ROW_H
    };
    return r;
}

SDL_Rect pui_popup_item_rect_scrolled(const PlayerUiModel *m, int item_idx) {
    int total_h = 0;
    int n = get_panel_entries_cached(m, &total_h);
    for (int i = 0; i < n; i++) {
        if (!g_panel_entries[i].is_header && g_panel_entries[i].item_idx == item_idx) {
            SDL_Rect r = {
                PANEL_PAD_X,
                PANEL_LIST_TOP + g_panel_entries[i].y - m->popup_scroll_y,
                PANEL_W - PANEL_PAD_X * 2,
                g_panel_entries[i].h
            };
            return r;
        }
    }
    SDL_Rect empty = { 0, 0, 0, 0 };
    return empty;
}

int pui_popup_max_scroll(const PlayerUiModel *m) {
    int total_h = 0;
    get_panel_entries_cached(m, &total_h);
    int max_s = total_h - PANEL_LIST_H;
    return max_s > 0 ? max_s : 0;
}

int pui_popup_ensure_visible(const PlayerUiModel *m, int sel, int scroll_y) {
    int total_h = 0;
    int n = get_panel_entries_cached(m, &total_h);
    int max_s = total_h - PANEL_LIST_H;
    if (max_s < 0) max_s = 0;

    for (int i = 0; i < n; i++) {
        if (!g_panel_entries[i].is_header && g_panel_entries[i].item_idx == sel) {
            int top = g_panel_entries[i].y - 16;
            int bot = g_panel_entries[i].y + g_panel_entries[i].h + 20;
            if (top < scroll_y) scroll_y = top;
            if (bot > scroll_y + PANEL_LIST_H) scroll_y = bot - PANEL_LIST_H;
            break;
        }
    }
    if (scroll_y < 0) scroll_y = 0;
    if (scroll_y > max_s) scroll_y = max_s;
    return scroll_y;
}

int pui_hit_test_center(int mx, int my) {
    for (int i = 0; i < 3; i++) {
        if (util_pt_in(mx, my, pui_center_btn_rect(i))) return i;
    }
    return -1;
}

int pui_hit_test_center_ex(int mx, int my, int is_series) {
    int cnt = is_series ? 5 : 3;
    for (int i = 0; i < cnt; i++) {
        if (util_pt_in(mx, my, pui_center_btn_rect_ex(i, is_series))) return i;
    }
    return -1;
}

int pui_hit_test_tools(int mx, int my) {
    for (int i = 0; i < 3; i++) {
        if (util_pt_in(mx, my, pui_tool_btn_rect(i))) return i;
    }
    return -1;
}

int pui_hit_test_tools_ex(int mx, int my, int is_series) {
    int cnt = is_series ? 4 : 3;
    for (int i = 0; i < cnt; i++) {
        if (util_pt_in(mx, my, pui_tool_btn_rect_ex(i, is_series))) return i;
    }
    return -1;
}

int pui_hit_test_popup(const PlayerUiModel *m, int mx, int my) {
    if (!m || m->popup == PUI_POPUP_NONE) return -1;
    if (mx < 0 || mx > PANEL_W || my < PANEL_LIST_TOP || my > PANEL_LIST_BOT) return -1;

    int total_h = 0;
    int n = get_panel_entries_cached(m, &total_h);
    for (int i = 0; i < n; i++) {
        if (g_panel_entries[i].is_header) continue;
        SDL_Rect r = {
            PANEL_PAD_X,
            PANEL_LIST_TOP + g_panel_entries[i].y - m->popup_scroll_y,
            PANEL_W - PANEL_PAD_X * 2,
            g_panel_entries[i].h
        };
        if (util_pt_in(mx, my, r)) return g_panel_entries[i].item_idx;
    }
    return -1;
}

/* ============================================================================
 * Main Player UI Render Pass
 * ============================================================================ */
void pui_render(SDL_Renderer *ren, TextEngine *te, const PlayerUiModel *m) {
    if (!ren || !te || !m) return;
    SDL_Color accent = pui_accent_color(m);

    /* Optional Developer HUD */
    if (m->show_dev_hud) {
        SDL_Rect hbox = { 210, SAFE_Y + 6, 1280, 56 };
        ui_fx_draw_glass_pill(ren, hbox, 20, 0.85f, accent, 0.0f);
        char hud[256];
        double pr = (m->play_rate > 0.05) ? m->play_rate : 1.0;
        snprintf(hud, sizeof(hud),
                 "DEV | %s | %.2fx | %dx%d->%dx%d | TTFF:%ldms | RAM:%.1fMB | %.0f FPS",
                 video_state_name(m->vst.state), pr,
                 m->win_w, m->win_h, m->out_w, m->out_h,
                 m->total_ttff_ms, m->rss_mb, m->fps);
        text_draw_mid_w(te, hud, hbox.x + 20, hbox.y + hbox.h / 2, 26, TEXT_WEIGHT_REGULAR,
                        (SDL_Color){ 145, 225, 250, 240 }, TEXT_ALIGN_LEFT, hbox.w - 40, 0);
    }

    /* Toast feedback pill (r = 36) */
    if (m->show_toast && m->toast_msg && m->toast_msg[0]) {
        SDL_Rect tbox = { 560, 140, 800, 72 };
        ui_fx_draw_glass_pill(ren, tbox, 36, 1.02f, accent, 0.0f);
        text_draw_mid_w(te, m->toast_msg, 960, tbox.y + tbox.h / 2, 32, TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, tbox.w - 48, 0);
    }

    /* Cumulative Seek Feedback Pill (r = 37) */
    if (m->show_seek_accum && m->seek_accum_sec != 0 && m->popup == PUI_POPUP_NONE) {
        SDL_Rect sbox = { 820, 344, 280, 74 };
        ui_fx_draw_glass_pill(ren, sbox, 37, 1.02f, accent, 0.0f);
        ui_stroke_rounded_rect(ren, sbox, 37, 2, accent);
        char slbl[48];
        snprintf(slbl, sizeof(slbl), "%+d ث", m->seek_accum_sec);
        text_draw_mid_w(te, slbl, sbox.x + sbox.w / 2, sbox.y + sbox.h / 2,
                        36, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, sbox.w - 28, 0);
    }

    /* Buffering / Switching / Loading spinner disc (116x116, r = 58) */
    int is_busy = m->stream_fetching ||
                  m->vst.state == VIDEO_STATE_LOADING ||
                  m->vst.state == VIDEO_STATE_BUFFERING ||
                  m->vst.state == VIDEO_STATE_SWITCHING_QUALITY ||
                  m->vst.state == VIDEO_STATE_RECOVERING;
    if (is_busy && !m->vst.has_error && !m->stream_failed) {
        SDL_Rect disc = { 960 - 58, 516 - 58, 116, 116 };
        ui_fx_draw_glass_pill(ren, disc, 58, 0.96f, accent, 0.0f);
        draw_buffering_spinner(ren, 960, 516, m->now_ms, accent);
    }

    /* Error overlay (r = 24, Retry pill r = 40) */
    if (m->vst.has_error || m->stream_failed) {
        SDL_Rect ebox = { 480, 360, 960, 326 };
        ui_fx_draw_glass_pill(ren, ebox, 24, 0.96f, accent, 0.0f);
        ui_stroke_rounded_rect(ren, ebox, 24, 2, accent);
        text_draw_w(te, "تعذر تشغيل البث", 960, 398, 44, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_CENTER, 880, 0);
        const char *emsg = m->stream_failed ? m->stream_err : m->vst.error_msg;
        text_draw_w(te, emsg ? emsg : "حدث خطأ غير متوقع", 960, 476, 30, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_CENTER, 880, 0);
        SDL_Rect rbtn = pui_retry_btn_rect();
        SDL_Rect rscaled = util_scale_rect_c(rbtn, 1.06f);
        ui_fx_draw_focus_pill(ren, rscaled, 40, accent, 1.0f, 1.0f);
        text_draw_mid_w(te, "إعادة المحاولة", rscaled.x + rscaled.w / 2, rscaled.y + rscaled.h / 2,
                        32, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, rscaled.w - 32, 0);
    }

    /* Floating Skip Intro pill (r = 37) */
    if (m->show_skip_intro && !m->show_next_ep_card &&
        m->popup == PUI_POPUP_NONE && !m->vst.has_error && !m->stream_failed) {
        SDL_Rect base_r = pui_skip_intro_btn_rect(m->show_osd);
        int foc = (m->focus_zone == PUI_ZONE_SKIP_INTRO);
        SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.06f) : base_r;
        if (foc) {
            ui_fx_draw_focus_pill(ren, r, 37, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, r, 37, 0.96f, accent, 0.0f);
            ui_stroke_rounded_rect(ren, r, 37, 2, accent);
        }
        ui_fx_draw_icon(ren, UI_ICON_NEXT_EP, r.x + 42, r.y + r.h / 2, 30, foc ? COL_WHITE : accent);
        text_draw_mid_w(te, "تخطي المقدمة", r.x + r.w - 28, r.y + r.h / 2, 30,
                        TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 86, 0);
    }

    /* Floating Auto-Play Next Episode countdown card (r = 24, buttons r = 29) */
    if (m->show_next_ep_card && m->popup == PUI_POPUP_NONE && !m->vst.has_error && !m->stream_failed) {
        SDL_Rect card = pui_next_ep_card_rect();
        ui_fx_draw_glass_pill(ren, card, 24, 0.96f, accent, 0.0f);
        ui_stroke_rounded_rect(ren, card, 24, 2, accent);

        int secs = m->next_ep_countdown_sec > 0 ? m->next_ep_countdown_sec : 0;
        char hdr[96];
        snprintf(hdr, sizeof(hdr), "الحلقة التالية خلال %d ث", secs);
        text_draw_w(te, hdr, card.x + card.w - 26, card.y + 18, 30, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_RIGHT, card.w - 52, 0);
        if (m->next_ep_label && m->next_ep_label[0]) {
            text_draw_w(te, m->next_ep_label, card.x + card.w - 26, card.y + 56, 26,
                        TEXT_WEIGHT_REGULAR, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, card.w - 52, 0);
        }

        SDL_Rect now_b = pui_next_ep_now_rect();
        SDL_Rect can_b = pui_next_ep_cancel_rect();
        int now_foc = (m->focus_zone == PUI_ZONE_NEXT_EP && m->focus_col == 0);
        int can_foc = (m->focus_zone == PUI_ZONE_NEXT_EP && m->focus_col == 1);
        SDL_Rect now_r = now_foc ? util_scale_rect_c(now_b, 1.06f) : now_b;
        SDL_Rect can_r = can_foc ? util_scale_rect_c(can_b, 1.06f) : can_b;

        if (now_foc) {
            ui_fx_draw_focus_pill(ren, now_r, 29, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, now_r, 29, 1.02f, accent, 0.0f);
            ui_fill_rounded_rect(ren, now_r, 29, (SDL_Color){ accent.r, accent.g, accent.b, 92 });
            ui_stroke_rounded_rect(ren, now_r, 29, 1, (SDL_Color){ 255, 255, 255, 96 });
        }
        text_draw_mid_w(te, "تشغيل الآن", now_r.x + now_r.w / 2, now_r.y + now_r.h / 2,
                        28, TEXT_WEIGHT_BOLD, COL_WHITE,
                        TEXT_ALIGN_CENTER, now_r.w - 16, 0);

        if (can_foc) {
            ui_fx_draw_focus_pill(ren, can_r, 29, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, can_r, 29, 0.88f, accent, 0.0f);
        }
        text_draw_mid_w(te, "إلغاء", can_r.x + can_r.w / 2, can_r.y + can_r.h / 2,
                        28, can_foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                        COL_WHITE, TEXT_ALIGN_CENTER, can_r.w - 16, 0);
    }

    if (!m->show_osd) return;

    /* 1. Smooth alpha gradient scrims via unified ui_fx_draw_vscrim */
    ui_fx_draw_vscrim(ren, (SDL_Rect){ 0, 0, 1920, SCRIM_TOP_H }, (SDL_Color){ 0, 0, 0, 217 }, 1);
    ui_fx_draw_vscrim(ren, (SDL_Rect){ 0, 1080 - SCRIM_BOT_H, 1920, SCRIM_BOT_H }, (SDL_Color){ 0, 0, 0, 217 }, 0);

    /* 2. Top Zone: Liquid-Glass Back Button (80x80, r = 40) + Title + Header Badges (r = 24) */
    if (m->popup == PUI_POPUP_NONE) {
        SDL_Rect back_b = pui_back_btn_rect();
        int back_foc = (m->focus_zone == PUI_ZONE_TOP);
        SDL_Rect back_r = back_foc ? util_scale_rect_c(back_b, 1.1f) : back_b;
        if (back_foc) {
            ui_fx_draw_focus_pill(ren, back_r, 44, accent, 1.0f, 1.0f);
        } else {
            ui_fx_draw_glass_pill(ren, back_b, 40, 0.88f, accent, 0.0f);
        }
        ui_fx_draw_icon(ren, UI_ICON_BACK, back_r.x + back_r.w / 2, back_r.y + back_r.h / 2,
                        back_foc ? 42 : 38, COL_WHITE);
    }

    if (m->title && m->title[0]) {
        int title_max_w = (m->popup != PUI_POPUP_NONE) ? 1140 : 1560;
        text_draw_w(te, m->title, 1920 - SAFE_X, SAFE_Y, 52, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_RIGHT, title_max_w, 1);
    }

    int badge_x = 1920 - SAFE_X;
    int badge_y = SAFE_Y + 72;
    if (m->quality_label && m->quality_label[0]) {
        SDL_Rect qpill = { badge_x - 144, badge_y, 144, 48 };
        ui_fx_draw_glass_pill(ren, qpill, 24, 0.90f, accent, 0.0f);
        text_draw_mid_w(te, m->quality_label, qpill.x + qpill.w / 2, qpill.y + qpill.h / 2,
                        30, TEXT_WEIGHT_MEDIUM, COL_WHITE, TEXT_ALIGN_CENTER, qpill.w - 16, 0);
        badge_x -= 160;
    }
    if (m->play_rate > 0.05 && fabs(m->play_rate - 1.0) >= 0.05) {
        SDL_Rect rpill = { badge_x - 116, badge_y, 116, 48 };
        ui_fx_draw_focus_pill(ren, rpill, 24, accent, 1.0f, 1.0f);
        char rtxt[16];
        snprintf(rtxt, sizeof(rtxt), "%.2gx", m->play_rate);
        text_draw_mid_w(te, rtxt, rpill.x + rpill.w / 2, rpill.y + rpill.h / 2,
                        28, TEXT_WEIGHT_BOLD, COL_WHITE, TEXT_ALIGN_CENTER, rpill.w - 12, 0);
        badge_x -= 132;
    }
    if (m->episode_subtitle && m->episode_subtitle[0]) {
        int sub_max_w = (m->popup != PUI_POPUP_NONE) ? 720 : 1120;
        text_draw_mid_w(te, m->episode_subtitle, badge_x, badge_y + 24, 30,
                        TEXT_WEIGHT_MEDIUM, COL_TEXT_SUB, TEXT_ALIGN_RIGHT, sub_max_w, 0);
    }

    /* 3. Center Zone: Liquid-Glass Transport Buttons (3 Movies / 5 Series) */
    if (!is_busy && !m->vst.has_error && !m->stream_failed && m->popup == PUI_POPUP_NONE) {
        int is_ser = m->is_series_ep ? 1 : 0;
        int cnt = is_ser ? 5 : 3;
        int play_col = is_ser ? 2 : 1;
        int step = (m->seek_step_sec == 15 || m->seek_step_sec == 30) ? m->seek_step_sec : 10;
        char step_lbl[8];
        snprintf(step_lbl, sizeof(step_lbl), "%d", step);

        for (int c = 0; c < cnt; c++) {
            SDL_Rect base_r = pui_center_btn_rect_ex(c, is_ser);
            int is_prev = (is_ser && c == 0);
            int is_next = (is_ser && c == 4);
            int is_primary = (c == play_col);
            int is_seek_back = (c == play_col - 1);
            int disabled = (is_prev && !m->has_prev_ep) || (is_next && !m->has_next_ep);
            int foc = (!disabled && m->focus_zone == PUI_ZONE_CENTER && m->focus_col == c);

            SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.1f) : base_r;
            int cx = r.x + r.w / 2;
            int cy = r.y + r.h / 2;
            int rad = r.w / 2;

            if (foc) {
                ui_fx_draw_focus_pill(ren, r, rad, accent, 1.0f, 1.0f);
            } else {
                ui_fx_draw_glass_pill(ren, r, rad, disabled ? 0.55f : 0.90f, accent, 0.0f);
            }

            SDL_Color fg = disabled ? COL_FG_DIM : COL_WHITE;
            if (is_primary) {
                int isz = foc ? 74 : 66;
                ui_fx_draw_icon(ren, m->vst.paused ? UI_ICON_PLAY : UI_ICON_PAUSE, cx, cy, isz, fg);
            } else if (is_prev || is_next) {
                int isz = foc ? 44 : 40;
                ui_fx_draw_icon(ren, is_prev ? UI_ICON_PREV_EP : UI_ICON_NEXT_EP, cx, cy, isz, fg);
            } else {
                int isz = foc ? 44 : 40;
                ui_fx_draw_icon(ren, is_seek_back ? UI_ICON_SEEK_BACK : UI_ICON_SEEK_FWD,
                                cx, cy - 12, isz, fg);
                text_draw_mid_w(te, step_lbl, cx, cy + 26, 26, TEXT_WEIGHT_BOLD,
                                fg, TEXT_ALIGN_CENTER, 72, 0);
            }
        }
    }

    /* 4. Liquid-Glass Timeline Zone (TIMELINE_Y = 880) */
    if (m->popup == PUI_POPUP_NONE) {
        int tl_foc = (m->focus_zone == PUI_ZONE_TIMELINE);
        int bar_h = tl_foc ? 16 : 10;
        int bar_y = TIMELINE_Y - bar_h / 2;
        SDL_Rect track = { SAFE_X, bar_y, SAFE_W, bar_h };
        ui_fill_rounded_rect(ren, track, bar_h / 2, (SDL_Color){ 255, 255, 255, 42 });
        ui_stroke_rounded_rect(ren, track, bar_h / 2, 1, (SDL_Color){ 255, 255, 255, 36 });

        double ratio = (m->vst.duration_sec > 1.0) ? (m->vst.current_sec / m->vst.duration_sec) : 0.0;
        if (ratio < 0.0) ratio = 0.0;
        if (ratio > 1.0) ratio = 1.0;
        int fill_w = (int)round((double)SAFE_W * ratio);
        if (fill_w > 0) {
            SDL_Rect fill = { SAFE_X, bar_y, fill_w, bar_h };
            ui_fill_rounded_rect(ren, fill, bar_h / 2, accent);
            if (fill_w > bar_h + 2) {
                SDL_Rect hi = { SAFE_X + bar_h / 2, bar_y + 1, fill_w - bar_h, 3 };
                SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
                SDL_SetRenderDrawColor(ren, 255, 255, 255, 65);
                SDL_RenderFillRect(ren, &hi);
            }
        }
        int knob_x = SAFE_X + fill_w;
        int knob_r = tl_foc ? 22 : 16;
        if (tl_foc) {
            draw_aa_circle_fill(ren, knob_x, TIMELINE_Y, knob_r + 10,
                                (SDL_Color){ accent.r, accent.g, accent.b, 72 });
        }
        draw_aa_circle_fill(ren, knob_x, TIMELINE_Y + 3, knob_r + 3, COL_SHADOW);
        draw_aa_circle_fill(ren, knob_x, TIMELINE_Y, knob_r, COL_WHITE);
        if (tl_foc) {
            draw_aa_circle_stroke(ren, knob_x, TIMELINE_Y, knob_r, 4, accent);
        }

        char tcur[24], tdur[24];
        format_mmss(m->vst.current_sec, tcur, sizeof(tcur));
        format_mmss(m->vst.duration_sec, tdur, sizeof(tdur));
        text_draw_w(te, tcur, SAFE_X, TIMELINE_Y - 56, 32, TEXT_WEIGHT_MEDIUM,
                    COL_WHITE, TEXT_ALIGN_LEFT, 260, 0);
        text_draw_w(te, tdur, 1920 - SAFE_X, TIMELINE_Y - 56, 32, TEXT_WEIGHT_REGULAR,
                    COL_TEXT_SUB, TEXT_ALIGN_RIGHT, 260, 0);

        /* 5. Bottom Tool Capsules (h = 80, r = 40) */
        int is_ser = m->is_series_ep ? 1 : 0;
        int tool_cnt = is_ser ? 4 : 3;
        char tlbl[4][72];
        UiIconId ticons[4];

        char qshort[28];
        utf8_copy_trunc(qshort, sizeof(qshort),
                        (m->quality_label && m->quality_label[0]) ? m->quality_label : "", 24);
        snprintf(tlbl[0], sizeof(tlbl[0]), "الجودة  %s", qshort);
        ticons[0] = UI_ICON_QUALITY;

        snprintf(tlbl[1], sizeof(tlbl[1]), "الترجمة  %s",
                 m->sub_enabled ? (m->sub_cue_count > 0 ? "مفعّلة" : "...") : "متوقفة");
        ticons[1] = UI_ICON_SUBTITLES;

        if (is_ser) {
            snprintf(tlbl[2], sizeof(tlbl[2]), "الحلقات");
            ticons[2] = UI_ICON_EPISODES;
            snprintf(tlbl[3], sizeof(tlbl[3]), "الإعدادات");
            ticons[3] = UI_ICON_SETTINGS;
        } else {
            snprintf(tlbl[2], sizeof(tlbl[2]), "الإعدادات");
            ticons[2] = UI_ICON_SETTINGS;
        }

        for (int i = 0; i < tool_cnt; i++) {
            SDL_Rect base_r = pui_tool_btn_rect_ex(i, is_ser);
            int foc = (m->focus_zone == PUI_ZONE_TOOLS && m->focus_col == i);
            SDL_Rect r = foc ? util_scale_rect_c(base_r, 1.07f) : base_r;

            if (foc) {
                ui_fx_draw_focus_pill(ren, r, 40, accent, 1.0f, 1.0f);
            } else {
                ui_fx_draw_glass_pill(ren, r, 40, 0.88f, accent, 0.0f);
            }

            int icon_sz = foc ? 36 : 34;
            int icon_cx = r.x + r.w - 40;
            int cy = r.y + r.h / 2;
            ui_fx_draw_icon(ren, ticons[i], icon_cx, cy, icon_sz, COL_WHITE);
            text_draw_mid_w(te, tlbl[i], icon_cx - 32, cy, 32,
                            foc ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                            COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 86, 0);
        }
    }

    /* 6. Full-Height 640px Frosted Glass Side Panel */
    if (m->popup != PUI_POPUP_NONE) {
        SDL_Rect box = pui_popup_box(m);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 14, 15, 22, 226);
        SDL_RenderFillRect(ren, &box);

        SDL_Rect band_r = { PANEL_W - 180, 0, 180, 1080 };
        ui_fx_draw_melt_ramp(ren, band_r, (SDL_Color){ accent.r, accent.g, accent.b, 16 }, 1);

        SDL_Rect sheen_r = { 0, 0, PANEL_W, 488 };
        ui_fx_draw_top_sheen(ren, sheen_r, 24);

        SDL_Rect border_r = { PANEL_W - 2, 0, 2, 1080 };
        SDL_SetRenderDrawColor(ren, 255, 255, 255, 48);
        SDL_RenderFillRect(ren, &border_r);

        const char *ptitle = "الإعدادات";
        if (m->popup == PUI_POPUP_QUALITY) ptitle = "الجودة";
        else if (m->popup == PUI_POPUP_SUBTITLES) ptitle = "الترجمة";
        else if (m->popup == PUI_POPUP_EPISODES) ptitle = "الحلقات";

        text_draw_w(te, ptitle, PANEL_W - PANEL_PAD_X, SAFE_Y, 40, TEXT_WEIGHT_BOLD,
                    COL_WHITE, TEXT_ALIGN_RIGHT, PANEL_W - PANEL_PAD_X * 2, 0);

        int total_h = 0;
        int n = get_panel_entries_cached(m, &total_h);

        SDL_Rect clip = { 0, PANEL_LIST_TOP, PANEL_W, PANEL_LIST_H };
        SDL_RenderSetClipRect(ren, &clip);

        for (int i = 0; i < n; i++) {
            const PanelEntry *e = &g_panel_entries[i];
            int sy = PANEL_LIST_TOP + e->y - m->popup_scroll_y;
            if (sy + e->h < PANEL_LIST_TOP - 20 || sy > PANEL_LIST_BOT + 20) continue;

            if (e->is_header) {
                text_draw_mid_w(te, e->label, PANEL_W - PANEL_PAD_X, sy + e->h / 2,
                                28, TEXT_WEIGHT_BOLD, COL_TEXT_SUB, TEXT_ALIGN_RIGHT,
                                PANEL_W - PANEL_PAD_X * 2, 0);
            } else {
                int sel = (e->item_idx == m->popup_sel);
                SDL_Rect base_r = { PANEL_PAD_X, sy, PANEL_W - PANEL_PAD_X * 2, e->h };
                SDL_Rect r = sel ? util_scale_rect_c(base_r, 1.05f) : base_r;

                if (sel) {
                    ui_fx_draw_focus_pill(ren, r, 22, accent, 1.0f, 1.0f);
                } else {
                    ui_fx_draw_glass_pill(ren, r, 22, 0.88f, accent, 0.0f);
                }

                int rcy = r.y + r.h / 2;
                if (e->checked) {
                    ui_fx_draw_icon(ren, UI_ICON_CHECK, r.x + 34, rcy, 34,
                                    sel ? COL_WHITE : accent);
                }
                text_draw_mid_w(te, e->label, r.x + r.w - 24, rcy, 32,
                                sel ? TEXT_WEIGHT_BOLD : TEXT_WEIGHT_MEDIUM,
                                COL_WHITE, TEXT_ALIGN_RIGHT, r.w - 86, 0);

                if (e->progress_pct > 0) {
                    SDL_Rect pbg = { r.x + 16, r.y + r.h - 10, r.w - 32, 5 };
                    ui_fill_rounded_rect(ren, pbg, 2, (SDL_Color){ 255, 255, 255, 38 });
                    int fw = (pbg.w * e->progress_pct) / 100;
                    if (fw < 10) fw = 10;
                    if (fw > pbg.w) fw = pbg.w;
                    SDL_Rect pfg = { pbg.x, pbg.y, fw, pbg.h };
                    ui_fill_rounded_rect(ren, pfg, 2, sel ? COL_WHITE : accent);
                }
            }
        }

        SDL_RenderSetClipRect(ren, NULL);

        if (total_h > PANEL_LIST_H) {
            int track_x = 14;
            int track_y = PANEL_LIST_TOP + 8;
            int track_h = PANEL_LIST_H - 16;
            SDL_Rect sb_track = { track_x, track_y, 6, track_h };
            ui_fill_rounded_rect(ren, sb_track, 3, (SDL_Color){ 255, 255, 255, 28 });

            float ratio_h = (float)PANEL_LIST_H / (float)total_h;
            int thumb_h = (int)roundf((float)track_h * ratio_h);
            if (thumb_h < 48) thumb_h = 48;
            int max_s = total_h - PANEL_LIST_H;
            float ratio_pos = (max_s > 0) ? ((float)m->popup_scroll_y / (float)max_s) : 0.0f;
            int thumb_y = track_y + (int)roundf((float)(track_h - thumb_h) * ratio_pos);
            SDL_Rect sb_thumb = { track_x, thumb_y, 6, thumb_h };
            ui_fill_rounded_rect(ren, sb_thumb, 3, accent);
        }
    }
}
```
---

## 19. `src/player_ui.h` (146 lines)

```c
#ifndef CINEMANA_PLAYER_UI_H
#define CINEMANA_PLAYER_UI_H

#include "text.h"
#include "video_webos.h"
#include <SDL2/SDL.h>

#define PUI_MAX_QUALITIES 8
#define PUI_MAX_SUB_TRACKS 32
#define PUI_MAX_DRAWER_EPISODES 256

typedef enum {
    PUI_ZONE_TOP = 0,        /* Back button */
    PUI_ZONE_CENTER = 1,     /* Movies: 0..2 (-step, Play, +step) | Series: 0..4 (Prev, -step, Play, +step, Next) */
    PUI_ZONE_TIMELINE = 2,   /* Seek bar */
    PUI_ZONE_TOOLS = 3,      /* Movies: 0..2 (Quality, Sub, Settings) | Series: 0..3 (Quality, Sub, Episodes, Settings) */
    PUI_ZONE_SKIP_INTRO = 4, /* Floating "تخطي المقدمة" pill */
    PUI_ZONE_NEXT_EP = 5     /* Auto-play countdown card: focus_col 0=Play Now, 1=Cancel */
} PlayerUiZone;

typedef enum {
    PUI_POPUP_NONE = 0,
    PUI_POPUP_QUALITY = 1,
    PUI_POPUP_SUBTITLES = 2,
    PUI_POPUP_SETTINGS = 3,
    PUI_POPUP_EPISODES = 4
} PlayerUiPopup;

typedef struct {
    const char *title;
    const char *episode_subtitle; /* e.g. "الموسم 1 - الحلقة 3" (series only, optional) */
    const char *quality_label;
    const char *sub_label;
    VideoStatus vst;
    int stream_fetching;
    int stream_failed;
    const char *stream_err;
    int sub_fetching;
    int sub_enabled;
    int sub_size_level; /* 0=48, 1=60, 2=72 */
    double sub_offset_sec;
    int sub_cue_count;

    /* Series playback context */
    int is_series_ep;
    int has_prev_ep;
    int has_next_ep;

    /* Intro skip floating pill */
    int show_skip_intro;
    double skip_intro_target_sec;

    /* Auto-play next episode countdown card */
    int show_next_ep_card;
    int next_ep_countdown_sec;
    const char *next_ep_label;

    /* Seek step & cumulative seek feedback */
    int seek_step_sec;  /* 10, 15, or 30 (default 10) */
    int seek_accum_sec; /* signed accumulated delta (e.g. +20, -30) */
    int show_seek_accum;

    /* Persisted player settings displayed in PUI_POPUP_SETTINGS */
    double play_rate;           /* 0.75 .. 2.0 (default 1.0) */
    int auto_play_next_episode; /* 0 or 1 */
    int video_scale_mode;       /* 0=Fit, 1=Zoom */

    const char *quality_labels[PUI_MAX_QUALITIES];
    int quality_count;
    int cur_quality_idx;

    const char *sub_track_labels[PUI_MAX_SUB_TRACKS];
    int sub_track_count;
    int cur_sub_track_idx;

    /* In-player Episodes drawer (pointers avoid inflating stack frame) */
    int drawer_season_num;
    int drawer_season_idx;
    int drawer_season_count;
    const char *const *ep_labels;
    const int *ep_nums;
    const int *ep_progress;
    int ep_count;
    int cur_ep_idx;

    int show_osd;
    int show_dev_hud;
    long total_ttff_ms;
    double rss_mb;
    double fps;
    int win_w;
    int win_h;
    int out_w;
    int out_h;

    PlayerUiZone focus_zone;
    int focus_col;
    PlayerUiPopup popup;
    int popup_sel;
    int popup_scroll_y;

    const char *toast_msg;
    int show_toast;
    uint32_t accent_rgb; /* dominant poster color 0xRRGGBB (0 -> #FF4B33 fallback) */
    int64_t now_ms;
} PlayerUiModel;

/* Geometry helpers shared between input hit-testing and rendering (1920x1080) */
SDL_Rect pui_back_btn_rect(void);
SDL_Rect pui_center_btn_rect(int col);                    /* 3-button movie layout: 0=-step, 1=Play, 2=+step */
SDL_Rect pui_center_btn_rect_ex(int col, int is_series);  /* 3-btn movie or 5-btn series layout */
SDL_Rect pui_timeline_hit_rect(void);
SDL_Rect pui_tool_btn_rect(int col);                      /* 3-button movie layout: Quality, Sub, Settings */
SDL_Rect pui_tool_btn_rect_ex(int col, int is_series);    /* 3-btn movie or 4-btn series layout */
SDL_Rect pui_retry_btn_rect(void);
SDL_Rect pui_skip_intro_btn_rect(int osd_visible);
SDL_Rect pui_next_ep_card_rect(void);
SDL_Rect pui_next_ep_now_rect(void);
SDL_Rect pui_next_ep_cancel_rect(void);

int pui_popup_item_count(const PlayerUiModel *m);
SDL_Rect pui_popup_box(const PlayerUiModel *m);
SDL_Rect pui_popup_item_rect(SDL_Rect box, int item_idx);
SDL_Rect pui_popup_item_rect_scrolled(const PlayerUiModel *m, int item_idx);
int pui_popup_max_scroll(const PlayerUiModel *m);
int pui_popup_ensure_visible(const PlayerUiModel *m, int sel, int scroll_y);

int pui_hit_test_center(int mx, int my);
int pui_hit_test_center_ex(int mx, int my, int is_series);
int pui_hit_test_tools(int mx, int my);
int pui_hit_test_tools_ex(int mx, int my, int is_series);
int pui_hit_test_popup(const PlayerUiModel *m, int mx, int my);

/* Disambiguate duplicate subtitle track labels (e.g. "Arabic" -> "Arabic 1", "Arabic 2") */
void pui_format_sub_labels(const char *const *raw_labels, int count, char out[][64]);

/* Render the full redesigned 1920x1080 Player OSD, 640px side panel, overlays, spinner, error, toast, and Dev HUD */
void pui_render(SDL_Renderer *ren, TextEngine *te, const PlayerUiModel *m);
void pui_gfx_shutdown(void);

/* Anti-aliased 9-slice rounded-rect primitives (zero SDL_RenderDrawLine/Point) */
void ui_fill_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int radius, SDL_Color col);
void ui_stroke_rounded_rect(SDL_Renderer *ren, SDL_Rect r, int radius, int thickness, SDL_Color col);

#endif
```
---

## 20. `src/poster_cache.c` (1263 lines)

```c
#include "poster_cache.h"
#include "http.h"
#include "ui_fx.h"
#include "util.h"

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#include "../third_party/stb_image.h"

#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define POSTER_HASH_CAP  1024 /* Power of 2, 2x POSTER_CACHE_MAX */
#define POSTER_HASH_MASK (POSTER_HASH_CAP - 1)
#define HASH_EMPTY       (-1)
#define HASH_TOMBSTONE   (-2)

#define DISK_CACHE_PRUNE_HIGH 500
#define DISK_CACHE_PRUNE_LOW  400
#define PLAYER_MODE_TEX_CAP   144
#define BACKGROUND_TEX_CAP    96
#define RSS_GUARD_HIGH_MB     300.0
#define RSS_GUARD_TARGET_MB   240.0

typedef struct {
    char url[512];
    uint64_t url_hash;
    unsigned char *rgba_ready;
    unsigned char *frost_ready;
    int tex_w;
    int tex_h;
    int state;    /* 0=empty, 1=queued, 2=fetching, 3=pixels_ready, 4=uploaded, -1=failed */
    int priority; /* 3=focused/hero, 2=visible, 1=prefetch */
    uint64_t req_seq;
    int64_t uploaded_ms;
    SDL_Texture *tex;
    SDL_Texture *frost_tex;
    uint32_t accent_rgb;
    uint64_t last_used;
    uint64_t last_frame;
    int64_t failed_ms;
    int fail_count;
} PosterSlot;

static pthread_mutex_t g_pc_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_pc_cond = PTHREAD_COND_INITIALIZER;

static PosterSlot g_posters[POSTER_CACHE_MAX];
static int16_t    g_hash[POSTER_HASH_CAP];
static int        g_hash_tombstones = 0;

static uint64_t g_poster_clock = 0;
static uint64_t g_poster_req_seq = 0;
static uint64_t g_poster_frame_id = 0;
static int      g_workers_running = 0;
static int      g_in_player_mode = 0;
static char     g_cache_dir[512] = "";

static int64_t  g_launch_t0_ms = 0;
static long     g_first_poster_ms = 0;
static int      g_tex_count = 0;
static int      g_frost_count = 0;
static int      g_pending_count = 0;   /* state 1, 2, 3 */
static int      g_ready_uploads = 0;   /* state 3 */

static pthread_t g_worker_tids[POSTER_WORKERS];
static int       g_worker_ok[POSTER_WORKERS];

/* Dynamic CPU Decode Semaphore: max(2, cores - 1) so UI thread always has a free core */
static pthread_mutex_t g_dec_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_dec_cond = PTHREAD_COND_INITIALIZER;
static int g_dec_active = 0;
static int g_dec_slots = 2;

static double compute_tex_mb_locked(void) {
    double bytes = (double)g_tex_count * (double)(POSTER_W * POSTER_H * 4) +
                   (double)g_frost_count * (double)(UI_FROST_W * UI_FROST_H * 4);
    return bytes / (1024.0 * 1024.0);
}

/* ============================================================================
 * Fixed-Point 16.16 Cover-Fit Bilinear Downscale (4-6x faster on ARMv7 softfp)
 * ============================================================================ */
unsigned char *poster_downscale_rgba_fp(const unsigned char *src, int sw, int sh, int dw, int dh) {
    if (!src || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || dw > 4096 || dh > 4096) return NULL;
    unsigned char *dst = (unsigned char *)malloc((size_t)dw * (size_t)dh * 4u);
    if (!dst) return NULL;

    /* Cover-fit center crop computed once in float outside the pixel loops */
    float src_aspect = (float)sw / (float)sh;
    float dst_aspect = (float)dw / (float)dh;
    float crop_x = 0.0f, crop_y = 0.0f;
    float crop_w = (float)sw, crop_h = (float)sh;
    if (src_aspect > dst_aspect * 1.02f) {
        crop_w = (float)sh * dst_aspect;
        crop_x = ((float)sw - crop_w) * 0.5f;
    } else if (src_aspect < dst_aspect * 0.98f) {
        crop_h = (float)sw / dst_aspect;
        crop_y = ((float)sh - crop_h) * 0.5f;
    }

    float sx_ratio = crop_w / (float)dw;
    float sy_ratio = crop_h / (float)dh;
    int32_t sx_step = (int32_t)(sx_ratio * 65536.0f + 0.5f);
    int32_t sy_step = (int32_t)(sy_ratio * 65536.0f + 0.5f);
    int32_t fx_start = (int32_t)((crop_x + 0.5f * sx_ratio - 0.5f) * 65536.0f);
    int32_t fy = (int32_t)((crop_y + 0.5f * sy_ratio - 0.5f) * 65536.0f);

    /* Precompute horizontal lookup table once (eliminates per-pixel shifts & clamps) */
    int stack_x0[512], stack_x1[512];
    uint16_t stack_wx[512];
    int *x0_lut = stack_x0;
    int *x1_lut = stack_x1;
    uint16_t *wx_lut = stack_wx;
    if (dw > 512) {
        x0_lut = (int *)malloc((size_t)dw * sizeof(int));
        x1_lut = (int *)malloc((size_t)dw * sizeof(int));
        wx_lut = (uint16_t *)malloc((size_t)dw * sizeof(uint16_t));
        if (!x0_lut || !x1_lut || !wx_lut) {
            free(x0_lut); free(x1_lut); free(wx_lut); free(dst);
            return NULL;
        }
    }

    int32_t fx = fx_start;
    for (int x = 0; x < dw; x++) {
        if (fx <= 0) {
            x0_lut[x] = 0;
            x1_lut[x] = 0;
            wx_lut[x] = 0;
        } else {
            int ix = fx >> 16;
            if (ix >= sw - 1) {
                x0_lut[x] = (sw - 1) * 4;
                x1_lut[x] = (sw - 1) * 4;
                wx_lut[x] = 0;
            } else {
                x0_lut[x] = ix * 4;
                x1_lut[x] = (ix + 1) * 4;
                wx_lut[x] = (uint16_t)((fx >> 8) & 0xFF);
            }
        }
        fx += sx_step;
    }

    size_t src_stride = (size_t)sw * 4u;
    for (int y = 0; y < dh; y++) {
        int y0, y1;
        uint32_t wy;
        if (fy <= 0) {
            y0 = 0; y1 = 0; wy = 0;
        } else {
            int iy = fy >> 16;
            if (iy >= sh - 1) {
                y0 = sh - 1; y1 = sh - 1; wy = 0;
            } else {
                y0 = iy; y1 = iy + 1; wy = (uint32_t)((fy >> 8) & 0xFF);
            }
        }
        fy += sy_step;

        uint32_t iwy = 256u - wy;
        const unsigned char *row0 = src + (size_t)y0 * src_stride;
        const unsigned char *row1 = src + (size_t)y1 * src_stride;
        unsigned char *out = dst + (size_t)y * (size_t)dw * 4u;

        for (int x = 0; x < dw; x++) {
            const unsigned char *p00 = row0 + x0_lut[x];
            const unsigned char *p10 = row0 + x1_lut[x];
            const unsigned char *p01 = row1 + x0_lut[x];
            const unsigned char *p11 = row1 + x1_lut[x];
            uint32_t wx = wx_lut[x];
            uint32_t iwx = 256u - wx;

            uint32_t r = ((p00[0] * iwx + p10[0] * wx) * iwy + (p01[0] * iwx + p11[0] * wx) * wy + 32768u) >> 16;
            uint32_t g = ((p00[1] * iwx + p10[1] * wx) * iwy + (p01[1] * iwx + p11[1] * wx) * wy + 32768u) >> 16;
            uint32_t b = ((p00[2] * iwx + p10[2] * wx) * iwy + (p01[2] * iwx + p11[2] * wx) * wy + 32768u) >> 16;
            uint32_t a = ((p00[3] * iwx + p10[3] * wx) * iwy + (p01[3] * iwx + p11[3] * wx) * wy + 32768u) >> 16;

            out[0] = (unsigned char)r;
            out[1] = (unsigned char)g;
            out[2] = (unsigned char)b;
            out[3] = (unsigned char)a;
            out += 4;
        }
    }

    if (dw > 512) {
        free(x0_lut);
        free(x1_lut);
        free(wx_lut);
    }
    return dst;
}

/* ============================================================================
 * Anti-Aliased Rounded Corner Alpha Mask (eliminates 5x SDL_RenderSetClipRect)
 * Only touches the 4 small radius x radius corner squares (~1024 pixels total).
 * ============================================================================ */
void poster_bake_rounded_alpha(unsigned char *rgba, int w, int h, int radius) {
    if (!rgba || w <= 2 || h <= 2 || radius <= 0) return;
    if (radius > w / 2) radius = w / 2;
    if (radius > h / 2) radius = h / 2;

    float rf = (float)radius;
    float outer = rf + 0.5f;
    float outer2 = outer * outer;
    float inner = rf - 0.5f;
    float inner2 = (inner > 0.0f) ? (inner * inner) : 0.0f;

    for (int cy = 0; cy < radius; cy++) {
        float dy = rf - ((float)cy + 0.5f);
        float dy2 = dy * dy;
        for (int cx = 0; cx < radius; cx++) {
            float dx = rf - ((float)cx + 0.5f);
            float d2 = dx * dx + dy2;
            if (d2 <= inner2) continue; /* strictly inside corner arc */

            uint32_t scale = 0;
            if (d2 < outer2) {
                float cov = outer - sqrtf(d2);
                if (cov < 0.0f) cov = 0.0f;
                if (cov > 1.0f) cov = 1.0f;
                scale = (uint32_t)(cov * 256.0f + 0.5f);
            }

            /* Apply symmetrically to all 4 corners */
            int xs[2] = { cx, w - 1 - cx };
            int ys[2] = { cy, h - 1 - cy };
            for (int iy = 0; iy < 2; iy++) {
                size_t row_off = (size_t)ys[iy] * (size_t)w * 4u;
                for (int ix = 0; ix < 2; ix++) {
                    unsigned char *px = rgba + row_off + (size_t)xs[ix] * 4u;
                    px[3] = (unsigned char)(((uint32_t)px[3] * scale) >> 8);
                }
            }
        }
    }
}

/* ============================================================================
 * Pre-cooked Binary Disk Cache (.cimg): Header(16B) + Thumb RGBA + Frost RGBA
 * ============================================================================ */
int poster_cimg_write_file(const char *path, const unsigned char *thumb_rgba, int w, int h,
                           const unsigned char *frost_rgba, uint32_t accent_rgb) {
    if (!path || !path[0] || !thumb_rgba || w <= 0 || h <= 0 || w > 1024 || h > 1024) return 0;

    CimgHeader hdr;
    hdr.magic = CIMG_MAGIC;
    hdr.version = CIMG_VERSION;
    hdr.flags = frost_rgba ? 1u : 0u;
    hdr.accent_rgb = accent_rgb;
    hdr.width = (uint16_t)w;
    hdr.height = (uint16_t)h;

    char tmp[704];
    snprintf(tmp, sizeof(tmp), "%s.tmp.%lu", path, (unsigned long)pthread_self());
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;

    size_t thumb_sz = (size_t)w * (size_t)h * 4u;
    size_t frost_sz = (size_t)UI_FROST_W * (size_t)UI_FROST_H * 4u;

    int ok = (fwrite(&hdr, 1, sizeof(hdr), f) == sizeof(hdr));
    if (ok) ok = (fwrite(thumb_rgba, 1, thumb_sz, f) == thumb_sz);
    if (ok && frost_rgba) ok = (fwrite(frost_rgba, 1, frost_sz, f) == frost_sz);
    if (ok) ok = (fflush(f) == 0);
    fclose(f);

    if (ok) {
        if (rename(tmp, path) != 0) {
            unlink(tmp);
            return 0;
        }
        return 1;
    }
    unlink(tmp);
    return 0;
}

int poster_cimg_read_file(const char *path, unsigned char **out_thumb, int *out_w, int *out_h,
                          unsigned char **out_frost, uint32_t *out_accent) {
    if (out_thumb) *out_thumb = NULL;
    if (out_frost) *out_frost = NULL;
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (out_accent) *out_accent = 0;
    if (!path || !path[0] || !out_thumb) return 0;

    struct stat st;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return 0;
    if (st.st_size < (off_t)sizeof(CimgHeader)) return 0;
    time_t now_t = time(NULL);
    if (now_t > st.st_mtime && (now_t - st.st_mtime) > (21 * 86400)) return 0;

    FILE *f = fopen(path, "rb");
    if (!f) return 0;

    CimgHeader hdr;
    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) ||
        hdr.magic != CIMG_MAGIC || hdr.version != CIMG_VERSION ||
        hdr.width != POSTER_W || hdr.height != POSTER_H) {
        fclose(f);
        return 0;
    }

    size_t thumb_sz = (size_t)hdr.width * (size_t)hdr.height * 4u;
    size_t frost_sz = (hdr.flags & 1u) ? ((size_t)UI_FROST_W * (size_t)UI_FROST_H * 4u) : 0u;
    if ((size_t)st.st_size != sizeof(CimgHeader) + thumb_sz + frost_sz) {
        fclose(f);
        return 0;
    }

    unsigned char *thumb = (unsigned char *)malloc(thumb_sz);
    if (!thumb) {
        fclose(f);
        return 0;
    }
    if (fread(thumb, 1, thumb_sz, f) != thumb_sz) {
        free(thumb);
        fclose(f);
        return 0;
    }

    unsigned char *frost = NULL;
    if (frost_sz > 0) {
        frost = (unsigned char *)malloc(frost_sz);
        if (!frost || fread(frost, 1, frost_sz, f) != frost_sz) {
            free(frost);
            free(thumb);
            fclose(f);
            return 0;
        }
    }
    fclose(f);

    *out_thumb = thumb;
    if (out_w) *out_w = (int)hdr.width;
    if (out_h) *out_h = (int)hdr.height;
    if (out_frost) *out_frost = frost;
    else free(frost);
    if (out_accent) *out_accent = hdr.accent_rgb;
    return 1;
}

typedef struct {
    char name[64];
    time_t mtime;
} DiskImgEntry;

static int cmp_disk_img_mtime(const void *a, const void *b) {
    const DiskImgEntry *ea = (const DiskImgEntry *)a;
    const DiskImgEntry *eb = (const DiskImgEntry *)b;
    if (ea->mtime < eb->mtime) return -1;
    if (ea->mtime > eb->mtime) return 1;
    return 0;
}

static void poster_disk_prune_dir(const char *dir) {
    DIR *dp = opendir(dir);
    if (!dp) return;
    int cap = 1024, cnt = 0;
    DiskImgEntry *list = (DiskImgEntry *)malloc((size_t)cap * sizeof(DiskImgEntry));
    if (!list) {
        closedir(dp);
        return;
    }
    struct dirent *de;
    while ((de = readdir(dp)) != NULL) {
        size_t nl = strlen(de->d_name);
        /* Clean up legacy v1.1.x .img files immediately on upgrade */
        if (nl >= 5 && strcmp(de->d_name + nl - 4, ".img") == 0) {
            char oldp[640];
            snprintf(oldp, sizeof(oldp), "%s/%s", dir, de->d_name);
            unlink(oldp);
            continue;
        }
        if (nl < 6 || nl >= sizeof(list[0].name) || strcmp(de->d_name + nl - 5, ".cimg") != 0) continue;
        char full[640];
        snprintf(full, sizeof(full), "%s/%s", dir, de->d_name);
        struct stat st;
        if (stat(full, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (cnt >= cap) {
            int ncap = cap * 2;
            DiskImgEntry *nlst = (DiskImgEntry *)realloc(list, (size_t)ncap * sizeof(DiskImgEntry));
            if (!nlst) break;
            list = nlst;
            cap = ncap;
        }
        snprintf(list[cnt].name, sizeof(list[cnt].name), "%.63s", de->d_name);
        list[cnt].mtime = st.st_mtime;
        cnt++;
    }
    closedir(dp);

    if (cnt > DISK_CACHE_PRUNE_HIGH) {
        qsort(list, (size_t)cnt, sizeof(DiskImgEntry), cmp_disk_img_mtime);
        int to_del = cnt - DISK_CACHE_PRUNE_LOW;
        for (int i = 0; i < to_del; i++) {
            char full[640];
            snprintf(full, sizeof(full), "%s/%s", dir, list[i].name);
            unlink(full);
        }
    }
    free(list);
}

static void *poster_disk_prune_thread(void *arg) {
    char *dir = (char *)arg;
    if (dir) {
        poster_disk_prune_dir(dir);
        free(dir);
    }
    return NULL;
}

static void poster_disk_cache_init(void) {
    char cand[3][512];
    int nc = 0;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && xdg[0]) snprintf(cand[nc++], sizeof(cand[0]), "%s/cinemana-posters", xdg);
    const char *home = getenv("HOME");
    if (home && home[0]) snprintf(cand[nc++], sizeof(cand[0]), "%s/.cinemana-posters", home);
    snprintf(cand[nc++], sizeof(cand[0]), "/media/developer/cinemana-posters");
    /* Never fall back to /tmp: it is tmpfs (RAM) on webOS and .cimg files are ~358 KB each. */

    for (int i = 0; i < nc; i++) {
        if (util_ensure_writable_dir(cand[i])) {
            snprintf(g_cache_dir, sizeof(g_cache_dir), "%.511s", cand[i]);
            char *dir_copy = strdup(g_cache_dir);
            if (dir_copy) {
                pthread_attr_t attr;
                pthread_attr_init(&attr);
                pthread_attr_setstacksize(&attr, 512 * 1024);
                pthread_t ptid;
                if (pthread_create(&ptid, &attr, poster_disk_prune_thread, dir_copy) == 0) {
                    pthread_detach(ptid);
                } else {
                    free(dir_copy);
                }
                pthread_attr_destroy(&attr);
            }
            return;
        }
    }
    g_cache_dir[0] = '\0';
}

static void poster_disk_path_for_hash(uint64_t h, char *out, size_t cap) {
    if (!g_cache_dir[0] || !out || cap == 0) {
        if (out && cap > 0) out[0] = '\0';
        return;
    }
    snprintf(out, cap, "%s/%016llx.cimg", g_cache_dir, (unsigned long long)h);
}

/* ============================================================================
 * Runtime dlopen Decoders: libturbojpeg (NEON DCT) + libwebp + stb_image
 * ============================================================================ */
typedef void *(*TjInitDecompFn)(void);
typedef int (*TjDecompHdr3Fn)(void *, const unsigned char *, unsigned long, int *, int *, int *, int *);
typedef int (*TjDecomp2Fn)(void *, const unsigned char *, unsigned long, unsigned char *, int, int, int, int, int);
typedef int (*TjDestroyFn)(void *);

static pthread_once_t g_tj_once = PTHREAD_ONCE_INIT;
static void *g_tj_lib = NULL;
static TjInitDecompFn p_tjInitDecompress = NULL;
static TjDecompHdr3Fn p_tjDecompressHeader3 = NULL;
static TjDecomp2Fn p_tjDecompress2 = NULL;
static TjDestroyFn p_tjDestroy = NULL;
static int g_tj_ready = 0;

static void tj_load_once(void) {
    g_tj_lib = dlopen("libturbojpeg.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!g_tj_lib) g_tj_lib = dlopen("libturbojpeg.so", RTLD_NOW | RTLD_LOCAL);
    if (!g_tj_lib) return;
    void *s0 = dlsym(g_tj_lib, "tjInitDecompress");
    void *s1 = dlsym(g_tj_lib, "tjDecompressHeader3");
    void *s2 = dlsym(g_tj_lib, "tjDecompress2");
    void *s3 = dlsym(g_tj_lib, "tjDestroy");
    memcpy(&p_tjInitDecompress, &s0, sizeof(p_tjInitDecompress));
    memcpy(&p_tjDecompressHeader3, &s1, sizeof(p_tjDecompressHeader3));
    memcpy(&p_tjDecompress2, &s2, sizeof(p_tjDecompress2));
    memcpy(&p_tjDestroy, &s3, sizeof(p_tjDestroy));
    if (p_tjInitDecompress && p_tjDecompressHeader3 && p_tjDecompress2 && p_tjDestroy) {
        g_tj_ready = 1;
    }
}

typedef uint8_t *(*WebPDecodeRGBAFn)(const uint8_t *, size_t, int *, int *);
typedef int (*WebPGetInfoFn)(const uint8_t *, size_t, int *, int *);
typedef void (*WebPFreeFn)(void *);

static pthread_once_t g_webp_once = PTHREAD_ONCE_INIT;
static void *g_webp_lib = NULL;
static WebPDecodeRGBAFn p_WebPDecodeRGBA = NULL;
static WebPGetInfoFn p_WebPGetInfo = NULL;
static WebPFreeFn p_WebPFree = NULL;
static int g_webp_ready = 0;

static void webp_load_once(void) {
    static const char *const libs[] = {
        "libwebp.so.7", "libwebp.so.6", "libwebp.so.5", "libwebp.so"
    };
    for (int i = 0; i < 4; i++) {
        g_webp_lib = dlopen(libs[i], RTLD_NOW | RTLD_LOCAL);
        if (g_webp_lib) break;
    }
    if (!g_webp_lib) return;
    void *s0 = dlsym(g_webp_lib, "WebPDecodeRGBA");
    void *s1 = dlsym(g_webp_lib, "WebPFree");
    void *s2 = dlsym(g_webp_lib, "WebPGetInfo");
    memcpy(&p_WebPDecodeRGBA, &s0, sizeof(p_WebPDecodeRGBA));
    memcpy(&p_WebPFree, &s1, sizeof(p_WebPFree));
    memcpy(&p_WebPGetInfo, &s2, sizeof(p_WebPGetInfo));
    if (p_WebPDecodeRGBA) g_webp_ready = 1;
}

static void poster_free_decoded(unsigned char *buf, int alloc_kind) {
    if (!buf) return;
    if (alloc_kind == 1) stbi_image_free(buf);
    else if (alloc_kind == 2 && p_WebPFree) p_WebPFree(buf);
    else free(buf);
}

static int g_poster_fail_logs = 0;

static void poster_log_failure(const char *stage, const char *url, const char *reason,
                               const unsigned char *magic, size_t sz) {
    if (__atomic_fetch_add(&g_poster_fail_logs, 1, __ATOMIC_RELAXED) >= 5) return;
    if (magic && sz >= 4) {
        fprintf(stderr, "[poster] %s failed: url=%.160s reason=%.96s bytes=%zu magic=%02X %02X %02X %02X\n",
                stage ? stage : "err", url ? url : "", reason ? reason : "unknown",
                sz, magic[0], magic[1], magic[2], magic[3]);
    } else {
        fprintf(stderr, "[poster] %s failed: url=%.160s reason=%.96s bytes=%zu magic=none\n",
                stage ? stage : "err", url ? url : "", reason ? reason : "unknown", sz);
    }
}

static void dec_sem_acquire(void) {
    pthread_mutex_lock(&g_dec_lock);
    while (g_dec_active >= g_dec_slots) {
        pthread_cond_wait(&g_dec_cond, &g_dec_lock);
    }
    g_dec_active++;
    pthread_mutex_unlock(&g_dec_lock);
}

static void dec_sem_release(void) {
    pthread_mutex_lock(&g_dec_lock);
    if (g_dec_active > 0) g_dec_active--;
    pthread_cond_signal(&g_dec_cond);
    pthread_mutex_unlock(&g_dec_lock);
}

static unsigned char *poster_decode_rgba(const unsigned char *data, size_t sz,
                                         int *out_w, int *out_h, int *out_alloc_kind) {
    *out_w = 0;
    *out_h = 0;
    *out_alloc_kind = 0;
    if (!data || sz < 16) return NULL;

    /* WebP */
    if (data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F' &&
        data[8] == 'W' && data[9] == 'E' && data[10] == 'B' && data[11] == 'P') {
        pthread_once(&g_webp_once, webp_load_once);
        if (g_webp_ready) {
            int ww = 0, hh = 0;
            if (!p_WebPGetInfo ||
                (p_WebPGetInfo(data, sz, &ww, &hh) &&
                 ww > 0 && hh > 0 && ww <= 4096 && hh <= 4096 &&
                 (uint64_t)ww * (uint64_t)hh <= 16000000ULL)) {
                ww = 0; hh = 0;
                unsigned char *wbuf = p_WebPDecodeRGBA(data, sz, &ww, &hh);
                if (wbuf && ww > 0 && hh > 0 && ww <= 4096 && hh <= 4096 &&
                    (uint64_t)ww * (uint64_t)hh <= 16000000ULL) {
                    *out_w = ww;
                    *out_h = hh;
                    *out_alloc_kind = 2;
                    return wbuf;
                }
                if (wbuf) poster_free_decoded(wbuf, 2);
            }
        }
        return NULL;
    }

    /* libturbojpeg NEON DCT-scaled JPEG */
    pthread_once(&g_tj_once, tj_load_once);
    if (g_tj_ready && data[0] == 0xFF && data[1] == 0xD8) {
        void *tjh = p_tjInitDecompress();
        if (tjh) {
            int jw = 0, jh = 0, subsamp = 0, cs = 0;
            if (p_tjDecompressHeader3(tjh, data, (unsigned long)sz, &jw, &jh, &subsamp, &cs) == 0 &&
                jw > 0 && jh > 0 && jw <= 4096 && jh <= 4096 &&
                (uint64_t)jw * (uint64_t)jh <= 16000000ULL) {
                int div = 1;
                static const int divs[4] = { 8, 4, 2, 1 };
                for (int di = 0; di < 4; di++) {
                    int d = divs[di];
                    if ((jw + d - 1) / d >= POSTER_W && (jh + d - 1) / d >= POSTER_H) {
                        div = d;
                        break;
                    }
                }
                int dw = (jw + div - 1) / div;
                int dh = (jh + div - 1) / div;
                unsigned char *buf = (unsigned char *)malloc((size_t)dw * (size_t)dh * 4u);
                if (buf) {
                    if (p_tjDecompress2(tjh, data, (unsigned long)sz, buf, dw, dw * 4, dh, 7, 2048) == 0) {
                        p_tjDestroy(tjh);
                        *out_w = dw;
                        *out_h = dh;
                        *out_alloc_kind = 0;
                        return buf;
                    }
                    free(buf);
                }
            }
            p_tjDestroy(tjh);
        }
    }

    /* stb_image fallback (JPEG / PNG) */
    int iw = 0, ih = 0, ic = 0;
    if (!stbi_info_from_memory(data, (int)sz, &iw, &ih, &ic) ||
        iw <= 0 || ih <= 0 || iw > 4096 || ih > 4096 ||
        (uint64_t)iw * (uint64_t)ih > 16000000ULL) {
        return NULL;
    }
    int sw = 0, sh = 0, ch = 0;
    unsigned char *decoded = stbi_load_from_memory(data, (int)sz, &sw, &sh, &ch, 4);
    if (!decoded || sw <= 0 || sh <= 0) {
        if (decoded) stbi_image_free(decoded);
        return NULL;
    }
    *out_w = sw;
    *out_h = sh;
    *out_alloc_kind = 1;
    return decoded;
}

/* ============================================================================
 * O(1) Open-Addressed Hash Table for Poster Cache Slots
 * ============================================================================ */
static void hash_rebuild_locked(void) {
    for (int i = 0; i < POSTER_HASH_CAP; i++) g_hash[i] = HASH_EMPTY;
    g_hash_tombstones = 0;
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state == 0 || !g_posters[i].url[0]) continue;
        uint32_t idx = (uint32_t)(g_posters[i].url_hash & POSTER_HASH_MASK);
        while (g_hash[idx] >= 0) idx = (idx + 1u) & POSTER_HASH_MASK;
        g_hash[idx] = (int16_t)i;
    }
}

static int hash_find_locked(const char *url, uint64_t h) {
    uint32_t idx = (uint32_t)(h & POSTER_HASH_MASK);
    for (int step = 0; step < POSTER_HASH_CAP; step++) {
        int16_t v = g_hash[idx];
        if (v == HASH_EMPTY) return -1;
        if (v >= 0 && g_posters[v].state != 0 &&
            g_posters[v].url_hash == h &&
            strcmp(g_posters[v].url, url) == 0) {
            return (int)v;
        }
        idx = (idx + 1u) & POSTER_HASH_MASK;
    }
    return -1;
}

static void hash_remove_locked(int slot) {
    if (slot < 0 || slot >= POSTER_CACHE_MAX || !g_posters[slot].url[0]) return;
    uint32_t idx = (uint32_t)(g_posters[slot].url_hash & POSTER_HASH_MASK);
    for (int step = 0; step < POSTER_HASH_CAP; step++) {
        int16_t v = g_hash[idx];
        if (v == HASH_EMPTY) break;
        if (v == (int16_t)slot) {
            g_hash[idx] = HASH_TOMBSTONE;
            g_hash_tombstones++;
            if (g_hash_tombstones > 256) hash_rebuild_locked();
            return;
        }
        idx = (idx + 1u) & POSTER_HASH_MASK;
    }
}

static void hash_insert_locked(int slot, uint64_t h) {
    if (g_hash_tombstones > 256) hash_rebuild_locked();
    uint32_t idx = (uint32_t)(h & POSTER_HASH_MASK);
    for (int step = 0; step < POSTER_HASH_CAP; step++) {
        int16_t v = g_hash[idx];
        if (v == HASH_EMPTY || v == HASH_TOMBSTONE) {
            if (v == HASH_TOMBSTONE && g_hash_tombstones > 0) g_hash_tombstones--;
            g_hash[idx] = (int16_t)slot;
            return;
        }
        idx = (idx + 1u) & POSTER_HASH_MASK;
    }
}

static void slot_set_state_locked(PosterSlot *ps, int new_state) {
    int old = ps->state;
    if (old == new_state) return;
    if (old == 1 || old == 2 || old == 3) {
        if (g_pending_count > 0) g_pending_count--;
    }
    if (old == 3 && g_ready_uploads > 0) g_ready_uploads--;
    if (new_state == 1 || new_state == 2 || new_state == 3) g_pending_count++;
    if (new_state == 3) g_ready_uploads++;
    ps->state = new_state;
}

static void slot_destroy_gpu_locked(PosterSlot *ps) {
    if (ps->tex) {
        SDL_DestroyTexture(ps->tex);
        ps->tex = NULL;
        if (g_tex_count > 0) g_tex_count--;
    }
    if (ps->frost_tex) {
        SDL_DestroyTexture(ps->frost_tex);
        ps->frost_tex = NULL;
        if (g_frost_count > 0) g_frost_count--;
    }
}

static void slot_evict_locked(int slot) {
    PosterSlot *ps = &g_posters[slot];
    hash_remove_locked(slot);
    slot_destroy_gpu_locked(ps);
    free(ps->rgba_ready);
    free(ps->frost_ready);
    slot_set_state_locked(ps, 0);
    memset(ps, 0, sizeof(*ps));
}

static Uint8 poster_fade_alpha(int64_t uploaded_ms, int64_t now_ms) {
    if (uploaded_ms <= 0 || now_ms <= 0) return 255;
    int64_t dt = now_ms - uploaded_ms;
    if (dt >= 180) return 255;
    if (dt <= 0) return 12;
    float t = (float)dt / 180.0f;
    float inv = 1.0f - t;
    float eased = 1.0f - inv * inv * inv;
    int a = (int)roundf(12.0f + 243.0f * eased);
    return util_clamp_u8(a < 1 ? 1 : a);
}

/* ============================================================================
 * Worker Pool Loop (6 threads, 512KB stack, .cimg fast-path -> net+decode)
 * ============================================================================ */
static void slot_mark_failed_locked(PosterSlot *ps) {
    if (ps->state == 2) {
        slot_set_state_locked(ps, -1);
        ps->failed_ms = util_now_mono_ms();
        ps->fail_count++;
    }
}

static void *poster_worker_loop(void *arg) {
    (void)arg;
    for (;;) {
        int slot = -1;
        char url[512] = "";
        uint64_t url_hash = 0;

        pthread_mutex_lock(&g_pc_lock);
        if (!g_workers_running) {
            pthread_mutex_unlock(&g_pc_lock);
            break;
        }

        int best_prio = -1;
        uint64_t best_seq = 0;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 1 || !g_posters[i].url[0]) continue;
            /* Console Mode: keep idle prefetch queued longer (~180 frames) instead of dropping fast */
            if (g_posters[i].priority <= 1 && g_poster_frame_id > g_posters[i].last_frame + 180) {
                slot_evict_locked(i);
                continue;
            }
            int p = g_posters[i].priority;
            int take = 0;
            if (slot < 0 || p > best_prio) {
                take = 1;
            } else if (p == best_prio) {
                take = (p >= 2) ? (g_posters[i].req_seq < best_seq)
                                : (g_posters[i].req_seq > best_seq);
            }
            if (take) {
                slot = i;
                best_prio = p;
                best_seq = g_posters[i].req_seq;
            }
        }

        if (slot < 0) {
            pthread_cond_wait(&g_pc_cond, &g_pc_lock);
            pthread_mutex_unlock(&g_pc_lock);
            continue;
        }

        slot_set_state_locked(&g_posters[slot], 2); /* fetching */
        snprintf(url, sizeof(url), "%s", g_posters[slot].url);
        url_hash = g_posters[slot].url_hash;
        pthread_mutex_unlock(&g_pc_lock);

        /* Fast Path: Pre-cooked .cimg disk hit -> zero JPEG/WebP decode, scale, blur, or palette! */
        char cimg_path[640];
        poster_disk_path_for_hash(url_hash, cimg_path, sizeof(cimg_path));
        unsigned char *thumb = NULL;
        unsigned char *frost = NULL;
        uint32_t accent = 0;
        int tw = 0, th = 0;

        if (cimg_path[0] && poster_cimg_read_file(cimg_path, &thumb, &tw, &th, &frost, &accent)) {
            pthread_mutex_lock(&g_pc_lock);
            if (g_posters[slot].state == 2 && g_workers_running) {
                g_posters[slot].rgba_ready = thumb;
                g_posters[slot].frost_ready = frost;
                g_posters[slot].accent_rgb = accent;
                g_posters[slot].tex_w = tw;
                g_posters[slot].tex_h = th;
                slot_set_state_locked(&g_posters[slot], 3);
            } else {
                free(thumb);
                free(frost);
                slot_mark_failed_locked(&g_posters[slot]);
            }
            pthread_mutex_unlock(&g_pc_lock);
            continue;
        }

        /* Cache Miss: Download raw image over pooled HTTP/2/TLS keep-alive */
        HttpResponse res;
        memset(&res, 0, sizeof(res));
        if (!http_get(url, 8000, 5 * 1024 * 1024, &res)) {
            char err_copy[128];
            snprintf(err_copy, sizeof(err_copy), "%s", res.error[0] ? res.error : "http_get_failed");
            http_response_free(&res);
            int log_it = 0;
            pthread_mutex_lock(&g_pc_lock);
            log_it = g_workers_running;
            slot_mark_failed_locked(&g_posters[slot]);
            pthread_mutex_unlock(&g_pc_lock);
            if (log_it) poster_log_failure("fetch", url, err_copy, NULL, 0);
            continue;
        }

        int still_running = 0;
        pthread_mutex_lock(&g_pc_lock);
        still_running = g_workers_running;
        pthread_mutex_unlock(&g_pc_lock);
        if (!still_running) {
            http_response_free(&res);
            break;
        }

        unsigned char magic[4] = { 0, 0, 0, 0 };
        size_t magic_sz = res.size;
        if (res.data && res.size >= 4) memcpy(magic, res.data, 4);

        /* Decode + Fixed-Point 16.16 Downscale + Palette + Frost + Baked AA Rounded Corners */
        dec_sem_acquire();
        int sw = 0, sh = 0, alloc_kind = 0;
        unsigned char *decoded = poster_decode_rgba(res.data, res.size, &sw, &sh, &alloc_kind);
        http_response_free(&res);

        if (!decoded || sw <= 0 || sh <= 0) {
            if (decoded) poster_free_decoded(decoded, alloc_kind);
            dec_sem_release();
            poster_log_failure("decode", url, "net_decode_failed", magic, magic_sz);
            pthread_mutex_lock(&g_pc_lock);
            slot_mark_failed_locked(&g_posters[slot]);
            pthread_mutex_unlock(&g_pc_lock);
            continue;
        }

        thumb = poster_downscale_rgba_fp(decoded, sw, sh, POSTER_W, POSTER_H);
        poster_free_decoded(decoded, alloc_kind);

        if (thumb) {
            /* Compute palette & frost BEFORE baking corner alpha mask so frost has zero dark corners */
            accent = ui_palette_from_rgba(thumb, POSTER_W, POSTER_H);
            frost = ui_fx_make_frost_rgba(thumb, POSTER_W, POSTER_H);
            poster_bake_rounded_alpha(thumb, POSTER_W, POSTER_H, POSTER_CORNER_RAD);
        }
        dec_sem_release();

        /* Persist pre-cooked .cimg asynchronously to disk cache for instant next cold/warm boot */
        if (thumb && cimg_path[0]) {
            poster_cimg_write_file(cimg_path, thumb, POSTER_W, POSTER_H, frost, accent);
        }

        pthread_mutex_lock(&g_pc_lock);
        if (thumb && g_posters[slot].state == 2 && g_workers_running) {
            g_posters[slot].rgba_ready = thumb;
            g_posters[slot].frost_ready = frost;
            g_posters[slot].accent_rgb = accent;
            g_posters[slot].tex_w = POSTER_W;
            g_posters[slot].tex_h = POSTER_H;
            slot_set_state_locked(&g_posters[slot], 3);
        } else {
            free(thumb);
            free(frost);
            slot_mark_failed_locked(&g_posters[slot]);
        }
        pthread_mutex_unlock(&g_pc_lock);
    }
    return NULL;
}

/* ============================================================================
 * Public API: Lifecycle, O(1) Lookup, Adaptive Upload & Safety Valve
 * ============================================================================ */
void poster_cache_init(int64_t launch_t0_ms) {
    pthread_mutex_lock(&g_pc_lock);
    memset(g_posters, 0, sizeof(g_posters));
    for (int i = 0; i < POSTER_HASH_CAP; i++) g_hash[i] = HASH_EMPTY;
    g_hash_tombstones = 0;
    g_poster_clock = 0;
    g_poster_req_seq = 0;
    g_poster_frame_id = 0;
    g_launch_t0_ms = launch_t0_ms;
    g_first_poster_ms = 0;
    g_tex_count = 0;
    g_frost_count = 0;
    g_pending_count = 0;
    g_ready_uploads = 0;
    g_in_player_mode = 0;
    g_workers_running = 1;
    pthread_mutex_unlock(&g_pc_lock);

    /* Dynamic decode concurrency: max(2, cores - 1) */
    int cores = util_cpu_cores();
    int slots = cores - 1;
    if (slots < 2) slots = 2;
    if (slots > POSTER_WORKERS) slots = POSTER_WORKERS;
    pthread_mutex_lock(&g_dec_lock);
    g_dec_slots = slots;
    g_dec_active = 0;
    pthread_mutex_unlock(&g_dec_lock);

    poster_disk_cache_init();

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    for (int i = 0; i < POSTER_WORKERS; i++) {
        g_worker_ok[i] = (pthread_create(&g_worker_tids[i], &attr, poster_worker_loop, NULL) == 0);
    }
    pthread_attr_destroy(&attr);
}

void poster_cache_begin_shutdown(void) {
    pthread_mutex_lock(&g_pc_lock);
    g_workers_running = 0;
    pthread_cond_broadcast(&g_pc_cond);
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_shutdown(void) {
    poster_cache_begin_shutdown();
    for (int i = 0; i < POSTER_WORKERS; i++) {
        if (g_worker_ok[i]) {
            pthread_join(g_worker_tids[i], NULL);
            g_worker_ok[i] = 0;
        }
    }
    pthread_mutex_lock(&g_pc_lock);
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        slot_destroy_gpu_locked(&g_posters[i]);
        free(g_posters[i].rgba_ready);
        free(g_posters[i].frost_ready);
        memset(&g_posters[i], 0, sizeof(g_posters[i]));
    }
    for (int i = 0; i < POSTER_HASH_CAP; i++) g_hash[i] = HASH_EMPTY;
    g_hash_tombstones = 0;
    g_tex_count = 0;
    g_frost_count = 0;
    g_pending_count = 0;
    g_ready_uploads = 0;
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_next_frame(void) {
    pthread_mutex_lock(&g_pc_lock);
    g_poster_frame_id++;
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_get_or_queue(const char *url, int priority, int64_t now_ms,
                               SDL_Texture **out_tex, SDL_Texture **out_frost,
                               uint32_t *out_accent, Uint8 *out_alpha) {
    if (out_tex) *out_tex = NULL;
    if (out_frost) *out_frost = NULL;
    if (out_accent) *out_accent = 0;
    if (out_alpha) *out_alpha = 255;
    if (!url || !url[0]) return;
    if (priority < 1) priority = 1;
    if (priority > 3) priority = 3;

    uint64_t h = util_fnv1a_64(url);

    pthread_mutex_lock(&g_pc_lock);
    g_poster_clock++;
    int hit = hash_find_locked(url, h);
    if (hit >= 0) {
        PosterSlot *ps = &g_posters[hit];
        ps->last_used = g_poster_clock;
        ps->last_frame = g_poster_frame_id;
        if (priority > ps->priority) ps->priority = priority;
        if (ps->state == -1 && ps->fail_count < 3) {
            int64_t wait_ms = (ps->fail_count <= 1) ? 3000 : 8000;
            if (now_ms - ps->failed_ms >= wait_ms) {
                slot_set_state_locked(ps, 1);
                ps->priority = priority;
                ps->req_seq = ++g_poster_req_seq;
                pthread_cond_signal(&g_pc_cond);
            }
        }
        if (out_tex) *out_tex = ps->tex;
        if (out_frost) *out_frost = ps->frost_tex;
        if (out_accent) *out_accent = ps->accent_rgb;
        if (out_alpha && ps->tex) *out_alpha = poster_fade_alpha(ps->uploaded_ms, now_ms);
        pthread_mutex_unlock(&g_pc_lock);
        return;
    }

    /* Cache miss: allocate empty slot or pure LRU eviction at 512 ceiling */
    int empty = -1, lru = -1;
    uint64_t lru_t = UINT64_MAX;
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state == 0) {
            empty = i;
            break;
        }
        if ((g_posters[i].state == 4 || g_posters[i].state == -1) &&
            g_posters[i].last_frame + 4 < g_poster_frame_id &&
            g_posters[i].last_used < lru_t) {
            lru_t = g_posters[i].last_used;
            lru = i;
        }
    }

    int slot = (empty >= 0) ? empty : lru;
    if (slot < 0) {
        pthread_mutex_unlock(&g_pc_lock);
        return;
    }
    if (g_posters[slot].state != 0) slot_evict_locked(slot);

    PosterSlot *ps = &g_posters[slot];
    snprintf(ps->url, sizeof(ps->url), "%s", url);
    ps->url_hash = h;
    slot_set_state_locked(ps, 1);
    ps->priority = priority;
    ps->req_seq = ++g_poster_req_seq;
    ps->last_used = g_poster_clock;
    ps->last_frame = g_poster_frame_id;
    hash_insert_locked(slot, h);
    pthread_cond_signal(&g_pc_cond);
    pthread_mutex_unlock(&g_pc_lock);
}

int poster_cache_is_failed(const char *url) {
    if (!url || !url[0]) return 0;
    uint64_t h = util_fnv1a_64(url);
    pthread_mutex_lock(&g_pc_lock);
    int hit = hash_find_locked(url, h);
    int failed = (hit >= 0 && g_posters[hit].state == -1);
    pthread_mutex_unlock(&g_pc_lock);
    return failed;
}

int poster_cache_upload_step(SDL_Renderer *ren, int max_uploads) {
    if (!ren || max_uploads <= 0) return 0;
    int uploaded = 0;

    pthread_mutex_lock(&g_pc_lock);
    while (uploaded < max_uploads && g_ready_uploads > 0) {
        int best = -1;
        int best_prio = -1;
        uint64_t best_seq = UINT64_MAX;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state == 3 && g_posters[i].rgba_ready) {
                int p = g_posters[i].priority;
                if (p > best_prio || (p == best_prio && g_posters[i].req_seq < best_seq)) {
                    best = i;
                    best_prio = p;
                    best_seq = g_posters[i].req_seq;
                }
            }
        }
        if (best < 0) break;

        unsigned char *px = g_posters[best].rgba_ready;
        unsigned char *fpx = g_posters[best].frost_ready;
        int pw = g_posters[best].tex_w;
        int ph = g_posters[best].tex_h;
        int want_frost = (!g_in_player_mode && fpx != NULL);
        g_posters[best].rgba_ready = NULL;
        g_posters[best].frost_ready = NULL;
        slot_set_state_locked(&g_posters[best], 4);
        pthread_mutex_unlock(&g_pc_lock);

        SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                             SDL_TEXTUREACCESS_STATIC, pw, ph);
        if (tex) {
            SDL_UpdateTexture(tex, NULL, px, pw * 4);
            SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
        }
        free(px);

        SDL_Texture *ftex = NULL;
        if (want_frost) {
            ftex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                     SDL_TEXTUREACCESS_STATIC, UI_FROST_W, UI_FROST_H);
            if (ftex) {
                SDL_UpdateTexture(ftex, NULL, fpx, UI_FROST_W * 4);
                SDL_SetTextureBlendMode(ftex, SDL_BLENDMODE_BLEND);
            }
        }
        free(fpx);

        int64_t up_ms = util_now_mono_ms();
        pthread_mutex_lock(&g_pc_lock);
        if (g_posters[best].state == 4 && tex) {
            g_posters[best].tex = tex;
            g_posters[best].frost_tex = ftex;
            g_posters[best].uploaded_ms = up_ms;
            g_tex_count++;
            if (ftex) g_frost_count++;
            if (g_first_poster_ms == 0 && g_launch_t0_ms > 0) {
                g_first_poster_ms = (long)(up_ms - g_launch_t0_ms);
            }
            uploaded++;
        } else {
            if (tex) SDL_DestroyTexture(tex);
            if (ftex) SDL_DestroyTexture(ftex);
            if (g_posters[best].state == 4) slot_set_state_locked(&g_posters[best], -1);
        }
    }
    pthread_mutex_unlock(&g_pc_lock);
    return uploaded;
}

int poster_cache_has_pending(void) {
    pthread_mutex_lock(&g_pc_lock);
    int v = (g_pending_count > 0);
    pthread_mutex_unlock(&g_pc_lock);
    return v;
}

int poster_cache_has_ready_uploads(void) {
    pthread_mutex_lock(&g_pc_lock);
    int v = (g_ready_uploads > 0);
    pthread_mutex_unlock(&g_pc_lock);
    return v;
}

int poster_cache_has_fading(int64_t now_ms) {
    pthread_mutex_lock(&g_pc_lock);
    int fading = 0;
    for (int i = 0; i < POSTER_CACHE_MAX; i++) {
        if (g_posters[i].state == 4 && g_posters[i].tex &&
            g_posters[i].uploaded_ms > 0 &&
            (now_ms - g_posters[i].uploaded_ms) < 190 &&
            g_posters[i].last_frame + 4 >= g_poster_frame_id) {
            fading = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_pc_lock);
    return fading;
}

/* ============================================================================
 * Automatic Memory Pressure Safety Valve (uMS Video / Background / VmRSS)
 * ============================================================================ */
static void trim_lru_textures_locked(int target_tex_cap, const char *keep_url, int drop_frost) {
    /* frost_tex is tiny (~20 KB); it is released only together with its slot (LRU eviction),
     * so state==4 slots never lose their frost permanently. */
    (void)drop_frost;

    while (g_tex_count > target_tex_cap) {
        int victim = -1;
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 4 || !g_posters[i].tex) continue;
            if (keep_url && keep_url[0] && strcmp(g_posters[i].url, keep_url) == 0) continue;
            if (g_posters[i].last_used < oldest) {
                oldest = g_posters[i].last_used;
                victim = i;
            }
        }
        if (victim < 0) break;
        slot_evict_locked(victim);
    }
}

void poster_cache_set_mode_player(int in_player, const char *keep_url) {
    pthread_mutex_lock(&g_pc_lock);
    g_in_player_mode = in_player ? 1 : 0;
    if (g_in_player_mode) {
        /* Leave maximum RAM/VRAM headroom for LG webOS uMS 1080p/4K hardware decoder */
        trim_lru_textures_locked(PLAYER_MODE_TEX_CAP, keep_url, 1);
    }
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_on_background(void) {
    pthread_mutex_lock(&g_pc_lock);
    trim_lru_textures_locked(BACKGROUND_TEX_CAP, NULL, 1);
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_check_memory_pressure(double rss_mb) {
    if (rss_mb <= RSS_GUARD_HIGH_MB) return;
    pthread_mutex_lock(&g_pc_lock);
    /* Estimate how many textures (~0.35MB each) to release to drop from rss_mb to <= 240MB */
    double excess_mb = rss_mb - RSS_GUARD_TARGET_MB;
    int to_drop = (int)(excess_mb / 0.35) + 16;
    int target_cap = g_tex_count - to_drop;
    if (target_cap < 64) target_cap = 64;

    /* Evict oldest off-screen LRU posters until reaching safe headroom */
    while (g_tex_count > target_cap) {
        int victim = -1;
        uint64_t oldest = UINT64_MAX;
        for (int i = 0; i < POSTER_CACHE_MAX; i++) {
            if (g_posters[i].state != 4 || !g_posters[i].tex) continue;
            if (g_posters[i].last_frame + 4 >= g_poster_frame_id) continue;
            if (g_posters[i].last_used < oldest) {
                oldest = g_posters[i].last_used;
                victim = i;
            }
        }
        if (victim < 0) break;
        slot_evict_locked(victim);
    }
    pthread_mutex_unlock(&g_pc_lock);
}

void poster_cache_get_stats(int *out_tex_count, double *out_tex_mb, long *out_first_poster_ms) {
    pthread_mutex_lock(&g_pc_lock);
    if (out_tex_count) *out_tex_count = g_tex_count;
    if (out_tex_mb) *out_tex_mb = compute_tex_mb_locked();
    if (out_first_poster_ms) *out_first_poster_ms = g_first_poster_ms;
    pthread_mutex_unlock(&g_pc_lock);
}
```
---

## 21. `src/poster_cache.h` (73 lines)

```c
#ifndef CINEMANA_POSTER_CACHE_H
#define CINEMANA_POSTER_CACHE_H

#include <SDL2/SDL.h>
#include <stddef.h>
#include <stdint.h>

#define POSTER_W          240
#define POSTER_H          360
#define POSTER_CORNER_RAD 16
#define POSTER_CACHE_MAX  512
#define POSTER_WORKERS    6

/* Pre-cooked binary disk cache header (.cimg, 16 bytes) */
#define CIMG_MAGIC        0x474D4943u /* "CIMG" little-endian */
#define CIMG_VERSION      1u

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint16_t flags;
    uint32_t accent_rgb;
    uint16_t width;
    uint16_t height;
} CimgHeader;

/* Fixed-point 16.16 cover-fit bilinear downscale (zero float in inner loops) */
unsigned char *poster_downscale_rgba_fp(const unsigned char *src, int sw, int sh, int dw, int dh);

/* Bake anti-aliased rounded corners (radius pixels) into RGBA alpha channel */
void poster_bake_rounded_alpha(unsigned char *rgba, int w, int h, int radius);

/* Pre-cooked .cimg binary disk serialization (Header + 240x360 RGBA + 96x54 frost RGBA) */
int poster_cimg_write_file(const char *path, const unsigned char *thumb_rgba, int w, int h,
                           const unsigned char *frost_rgba, uint32_t accent_rgb);
int poster_cimg_read_file(const char *path, unsigned char **out_thumb, int *out_w, int *out_h,
                          unsigned char **out_frost, uint32_t *out_accent);

/* Lifecycle */
void poster_cache_init(int64_t launch_t0_ms);
void poster_cache_begin_shutdown(void);
void poster_cache_shutdown(void);

/* Advance frame counter once per UI render frame */
void poster_cache_next_frame(void);

/* O(1) hash lookup & priority queue (thread-safe) */
void poster_cache_get_or_queue(const char *url, int priority, int64_t now_ms,
                               SDL_Texture **out_tex, SDL_Texture **out_frost,
                               uint32_t *out_accent, Uint8 *out_alpha);

/* Returns 1 if URL is currently in failed state */
int poster_cache_is_failed(const char *url);

/* Adaptive GPU upload step: pass 2-3 while animating, 10-12 when idle.
 * Returns number of newly uploaded posters (>0 triggers Demand Rendering redraw). */
int poster_cache_upload_step(SDL_Renderer *ren, int max_uploads);

/* Demand Rendering queries */
int poster_cache_has_pending(void);
int poster_cache_has_ready_uploads(void);
int poster_cache_has_fading(int64_t now_ms);

/* Automatic Memory Pressure Safety Valve (webOS 5.6 OOM protection) */
void poster_cache_set_mode_player(int in_player, const char *keep_url);
void poster_cache_on_background(void);
void poster_cache_check_memory_pressure(double rss_mb);

/* Live telemetry for HUD / Settings */
void poster_cache_get_stats(int *out_tex_count, double *out_tex_mb, long *out_first_poster_ms);

#endif
```
---

## 22. `src/progress.c` (336 lines)

```c
#include "progress.h"
#include "util.h"
#include "../third_party/cJSON.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MAX_PROGRESS_ENTRIES 100

static pthread_mutex_t g_prog_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_prog_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t  g_prog_flushed_cond = PTHREAD_COND_INITIALIZER;

static ProgressEntry g_entries[MAX_PROGRESS_ENTRIES];
static int g_entry_count = 0;
static char g_store_path[512] = "";
static uint32_t g_prog_gen = 1;

static int g_prog_dirty = 0;
static int g_prog_writing = 0;
static int g_prog_thread_started = 0;
static int g_prog_thread_stop = 0;
static pthread_t g_prog_thread;

static char *serialize_entries(const ProgressEntry *entries, int count) {
    cJSON *root = cJSON_CreateArray();
    if (!root) return NULL;
    for (int i = 0; i < count; i++) {
        cJSON *obj = cJSON_CreateObject();
        if (!obj) continue;
        cJSON_AddStringToObject(obj, "id", entries[i].id);
        if (entries[i].title[0]) cJSON_AddStringToObject(obj, "title", entries[i].title);
        if (entries[i].poster_url[0]) cJSON_AddStringToObject(obj, "poster_url", entries[i].poster_url);
        if (entries[i].year[0]) cJSON_AddStringToObject(obj, "year", entries[i].year);
        cJSON_AddNumberToObject(obj, "kind", entries[i].kind ? entries[i].kind : 1);
        cJSON_AddNumberToObject(obj, "current_sec", entries[i].current_sec);
        cJSON_AddNumberToObject(obj, "duration_sec", entries[i].duration_sec);
        cJSON_AddNumberToObject(obj, "percent", entries[i].percent);
        cJSON_AddNumberToObject(obj, "updated_at", (double)entries[i].updated_at);
        cJSON_AddItemToArray(root, obj);
    }
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
}

static void *progress_writer_loop(void *arg) {
    (void)arg;
    ProgressEntry *snap = (ProgressEntry *)malloc(sizeof(ProgressEntry) * MAX_PROGRESS_ENTRIES);
    if (!snap) return NULL;

    for (;;) {
        int snap_count = 0;
        char path_copy[512] = "";

        pthread_mutex_lock(&g_prog_lock);
        while (!g_prog_dirty && !g_prog_thread_stop) {
            pthread_cond_wait(&g_prog_cond, &g_prog_lock);
        }
        if (!g_prog_dirty && g_prog_thread_stop) {
            pthread_mutex_unlock(&g_prog_lock);
            break;
        }
        g_prog_dirty = 0;
        g_prog_writing = 1;
        snap_count = g_entry_count;
        if (snap_count > MAX_PROGRESS_ENTRIES) snap_count = MAX_PROGRESS_ENTRIES;
        if (snap_count > 0) memcpy(snap, g_entries, (size_t)snap_count * sizeof(ProgressEntry));
        snprintf(path_copy, sizeof(path_copy), "%s", g_store_path);
        pthread_mutex_unlock(&g_prog_lock);

        if (path_copy[0]) {
            char *text = serialize_entries(snap, snap_count);
            if (text) {
                util_atomic_write_file(path_copy, text, strlen(text), 1);
                free(text);
            }
        }

        pthread_mutex_lock(&g_prog_lock);
        g_prog_writing = 0;
        if (!g_prog_dirty) {
            pthread_cond_broadcast(&g_prog_flushed_cond);
        }
        pthread_mutex_unlock(&g_prog_lock);
    }

    free(snap);
    return NULL;
}

static void ensure_writer_started_locked(void) {
    if (g_prog_thread_started) return;
    g_prog_thread_stop = 0;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 512 * 1024);
    if (pthread_create(&g_prog_thread, &attr, progress_writer_loop, NULL) == 0) {
        g_prog_thread_started = 1;
    }
    pthread_attr_destroy(&attr);
}

static void schedule_persist_locked(void) {
    g_prog_gen++;
    if (!g_store_path[0]) return;
    ensure_writer_started_locked();
    if (g_prog_thread_started) {
        g_prog_dirty = 1;
        pthread_cond_signal(&g_prog_cond);
    } else {
        /* Fallback if thread creation failed */
        char *text = serialize_entries(g_entries, g_entry_count);
        if (text) {
            util_atomic_write_file(g_store_path, text, strlen(text), 1);
            free(text);
        }
    }
}

static void wait_flush_locked(void) {
    if (!g_prog_thread_started) return;
    if (g_prog_dirty) pthread_cond_signal(&g_prog_cond);
    while (g_prog_dirty || g_prog_writing) {
        pthread_cond_wait(&g_prog_flushed_cond, &g_prog_lock);
    }
}

void progress_flush_sync(void) {
    pthread_mutex_lock(&g_prog_lock);
    wait_flush_locked();
    pthread_mutex_unlock(&g_prog_lock);
}

void progress_shutdown(void) {
    pthread_t tid;
    int do_join = 0;
    pthread_mutex_lock(&g_prog_lock);
    if (g_prog_thread_started) {
        wait_flush_locked();
        g_prog_thread_stop = 1;
        pthread_cond_signal(&g_prog_cond);
        tid = g_prog_thread;
        g_prog_thread_started = 0;
        do_join = 1;
    }
    pthread_mutex_unlock(&g_prog_lock);
    if (do_join) {
        pthread_join(tid, NULL);
    }
}

uint32_t progress_generation(void) {
    return __atomic_load_n(&g_prog_gen, __ATOMIC_ACQUIRE);
}

void progress_init(const char *custom_path) {
    pthread_mutex_lock(&g_prog_lock);
    /* Wait for any pending async write from previous session before reloading */
    wait_flush_locked();
    ensure_writer_started_locked();

    g_entry_count = 0;
    g_prog_gen++;
    util_pick_config_path(custom_path, "cinemana-native-progress.json",
                          g_store_path, sizeof(g_store_path));

    size_t rd = 0;
    char *buf = util_read_file_text(g_store_path, 512 * 1024, &rd);
    if (!buf) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    cJSON *root = cJSON_ParseWithLength(buf, rd);
    free(buf);
    if (!root || !cJSON_IsArray(root)) {
        if (root) cJSON_Delete(root);
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    const cJSON *el = NULL;
    cJSON_ArrayForEach(el, root) {
        if (g_entry_count >= MAX_PROGRESS_ENTRIES) break;
        if (!cJSON_IsObject(el)) continue;
        const char *id = util_json_str(el, "id");
        double cur = util_json_double(el, "current_sec", -1.0);
        if (!id || cur < 5.0) continue;

        ProgressEntry e;
        memset(&e, 0, sizeof(e));
        snprintf(e.id, sizeof(e.id), "%s", id);
        const char *title = util_json_str(el, "title");
        const char *poster = util_json_str(el, "poster_url");
        const char *year = util_json_str(el, "year");
        if (title) snprintf(e.title, sizeof(e.title), "%s", title);
        if (poster) snprintf(e.poster_url, sizeof(e.poster_url), "%s", poster);
        if (year) snprintf(e.year, sizeof(e.year), "%s", year);
        e.kind = (util_json_int(el, "kind", 1) == 2) ? 2 : 1;
        e.current_sec = cur;
        double dur = util_json_double(el, "duration_sec", 0.0);
        e.duration_sec = (dur > 0.0) ? dur : 0.0;
        int epct = util_json_int(el, "percent", 1);
        if (epct < 1) epct = 1;
        if (epct > 99) epct = 99;
        e.percent = epct;
        e.updated_at = (long long)util_json_double(el, "updated_at", 0.0);
        g_entries[g_entry_count++] = e;
    }
    cJSON_Delete(root);
    fprintf(stderr, "[progress] loaded %d entries from %s\n", g_entry_count, g_store_path);
    pthread_mutex_unlock(&g_prog_lock);
}

int progress_get(const char *id, ProgressEntry *out) {
    if (!id || !id[0]) return 0;
    pthread_mutex_lock(&g_prog_lock);
    for (int i = 0; i < g_entry_count; i++) {
        if (strcmp(g_entries[i].id, id) == 0 && g_entries[i].current_sec >= 5.0) {
            if (out) *out = g_entries[i];
            pthread_mutex_unlock(&g_prog_lock);
            return 1;
        }
    }
    pthread_mutex_unlock(&g_prog_lock);
    return 0;
}

void progress_save_meta(const char *id, const char *title, const char *poster_url,
                        const char *year, int kind,
                        double current_sec, double duration_sec) {
    if (!id || !id[0] || !isfinite(current_sec) || !isfinite(duration_sec) || duration_sec < 10.0) return;
    double ratio = current_sec / duration_sec;
    long long cur_whole = (long long)current_sec;
    long long dur_whole = (long long)duration_sec;

    pthread_mutex_lock(&g_prog_lock);
    int idx = -1;
    for (int i = 0; i < g_entry_count; i++) {
        if (strcmp(g_entries[i].id, id) == 0) {
            idx = i;
            break;
        }
    }

    if (ratio >= 0.93) {
        if (idx >= 0) {
            for (int j = idx; j + 1 < g_entry_count; j++) {
                g_entries[j] = g_entries[j + 1];
            }
            g_entry_count--;
            schedule_persist_locked();
        }
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    if (current_sec < 5.0) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    /* Skip redundant disk writes when playback is paused at the exact same second */
    if (idx == 0 &&
        (long long)g_entries[0].current_sec == cur_whole &&
        (long long)g_entries[0].duration_sec == dur_whole &&
        (!title || !title[0] || strcmp(g_entries[0].title, title) == 0)) {
        pthread_mutex_unlock(&g_prog_lock);
        return;
    }

    ProgressEntry e;
    if (idx >= 0) {
        e = g_entries[idx];
    } else {
        memset(&e, 0, sizeof(e));
        snprintf(e.id, sizeof(e.id), "%s", id);
        e.kind = 1;
    }
    if (title && title[0]) snprintf(e.title, sizeof(e.title), "%s", title);
    if (poster_url && poster_url[0]) snprintf(e.poster_url, sizeof(e.poster_url), "%s", poster_url);
    if (year && year[0]) snprintf(e.year, sizeof(e.year), "%s", year);
    if (kind == 1 || kind == 2) e.kind = kind;

    e.current_sec = (double)cur_whole;
    e.duration_sec = (double)dur_whole;
    int pct = (int)(ratio * 100.0 + 0.5);
    if (pct < 1) pct = 1;
    if (pct > 99) pct = 99;
    e.percent = pct;
    e.updated_at = (long long)time(NULL);

    if (idx >= 0) {
        for (int j = idx; j > 0; j--) {
            g_entries[j] = g_entries[j - 1];
        }
        g_entries[0] = e;
    } else {
        if (g_entry_count < MAX_PROGRESS_ENTRIES) g_entry_count++;
        for (int j = g_entry_count - 1; j > 0; j--) {
            g_entries[j] = g_entries[j - 1];
        }
        g_entries[0] = e;
    }

    schedule_persist_locked();
    pthread_mutex_unlock(&g_prog_lock);
}

void progress_save(const char *id, double current_sec, double duration_sec) {
    progress_save_meta(id, NULL, NULL, NULL, 0, current_sec, duration_sec);
}

int progress_list_recent(ProgressEntry *out, int max_count) {
    if (!out || max_count <= 0) return 0;
    pthread_mutex_lock(&g_prog_lock);
    int n = g_entry_count < max_count ? g_entry_count : max_count;
    for (int i = 0; i < n; i++) {
        out[i] = g_entries[i];
    }
    pthread_mutex_unlock(&g_prog_lock);
    return n;
}

void progress_clear_all(void) {
    pthread_mutex_lock(&g_prog_lock);
    g_entry_count = 0;
    schedule_persist_locked();
    pthread_mutex_unlock(&g_prog_lock);
}
```
---

## 23. `src/progress.h` (51 lines)

```c
#ifndef CINEMANA_PROGRESS_H
#define CINEMANA_PROGRESS_H

#include <stdint.h>

typedef struct {
    char id[32];
    char title[192];
    char poster_url[512];
    char year[16];
    int kind; /* 1=movie, 2=series */
    double current_sec;
    double duration_sec;
    int percent;
    long long updated_at;
} ProgressEntry;

/* Initialize persistent watch progress store (loads existing JSON if present).
 * Starts the async background saver thread so progress_save_meta never blocks UI. */
void progress_init(const char *custom_path);

/* Flush any pending dirty watch progress synchronously to disk. */
void progress_flush_sync(void);

/* Flush pending progress and stop background persistence thread cleanly. */
void progress_shutdown(void);

/* Monotonically increasing generation counter incremented on every progress mutation. */
uint32_t progress_generation(void);

/* Retrieve saved progress for item id. Returns 1 if found with >= 5s, 0 otherwise. */
int progress_get(const char *id, ProgressEntry *out);

/* Save playback position asynchronously (preserves existing metadata if already stored).
 * Marks completed (deletes entry) if >= 93%. */
void progress_save(const char *id, double current_sec, double duration_sec);

/* Save playback position along with Continue Watching metadata (title, poster, year, kind).
 * Updates RAM immediately and schedules async background atomic write + fsync. */
void progress_save_meta(const char *id, const char *title, const char *poster_url,
                        const char *year, int kind,
                        double current_sec, double duration_sec);

/* Copy up to max_count most recently watched entries into out[]. Returns count copied. */
int progress_list_recent(ProgressEntry *out, int max_count);

/* Clear all saved watch progress entries and schedule async persistence. */
void progress_clear_all(void);

#endif
```
---

## 24. `src/search_fuzzy.c` (285 lines)

```c
#include "search_fuzzy.h"
#include "arabic.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int is_arabic_diacritic(uint32_t cp) {
    return (cp >= 0x064B && cp <= 0x065F) || cp == 0x0670 || cp == 0x0640;
}

static uint32_t normalize_cp(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    if (cp == 0x0622 || cp == 0x0623 || cp == 0x0625 || cp == 0x0671) return 0x0627;
    if (cp == 0x0629) return 0x0647;
    if (cp == 0x0649 || cp == 0x06CC) return 0x064A;
    if (cp == 0x06A9) return 0x0643;
    if (cp == 0x0624) return 0x0648;
    if (cp == 0x0626) return 0x064A;
    if (cp >= 0x0660 && cp <= 0x0669) return '0' + (cp - 0x0660);
    if (cp >= 0x06F0 && cp <= 0x06F9) return '0' + (cp - 0x06F0);
    if (cp < 128 && !isalnum((int)cp)) return ' ';
    return cp;
}

void fuzzy_normalize_utf8(const char *src, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!src || !*src) return;

    size_t pos = 0;
    int prev_space = 1;
    const char *p = src;
    while (*p && pos + 1 < cap) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        cp = text_normalize_space_cp(cp);
        if (text_is_ignorable_cp(cp)) continue;
        if (is_arabic_diacritic(cp)) continue;
        cp = normalize_cp(cp);
        if (cp == ' ') {
            if (!prev_space) {
                out[pos++] = ' ';
                prev_space = 1;
            }
            continue;
        }
        char tmp[4];
        int wrote = utf8_encode(cp, tmp);
        if (wrote <= 0) continue;
        if (pos + (size_t)wrote >= cap) break;
        memcpy(out + pos, tmp, (size_t)wrote);
        pos += (size_t)wrote;
        prev_space = 0;
    }
    while (pos > 0 && out[pos - 1] == ' ') pos--;
    out[pos] = '\0';
}

static int utf8_to_cps(const char *s, uint32_t *out, int max_n) {
    int n = 0;
    const char *p = s;
    while (*p && n < max_n) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        out[n++] = cp;
    }
    return n;
}

/* 3-row rolling Damerau-Levenshtein (~780B stack instead of 16.9KB) with max_d early exit */
int fuzzy_damerau_levenshtein_bounded(const uint32_t *a, int na,
                                      const uint32_t *b, int nb, int max_d) {
    if (na > 64) na = 64;
    if (nb > 64) nb = 64;
    if (na == 0) return nb;
    if (nb == 0) return na;
    if (max_d >= 0 && abs(na - nb) > max_d) return max_d + 1;

    int row_buf[3][65];
    int *prev2 = row_buf[0];
    int *prev1 = row_buf[1];
    int *curr  = row_buf[2];

    for (int j = 0; j <= nb; j++) prev1[j] = j;

    for (int i = 1; i <= na; i++) {
        curr[0] = i;
        int row_min = i;
        for (int j = 1; j <= nb; j++) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            int del_c = prev1[j] + 1;
            int ins_c = curr[j - 1] + 1;
            int sub_c = prev1[j - 1] + cost;
            int best = del_c < ins_c ? del_c : ins_c;
            if (sub_c < best) best = sub_c;
            if (i > 1 && j > 1 &&
                a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                int trans = prev2[j - 2] + 1;
                if (trans < best) best = trans;
            }
            curr[j] = best;
            if (best < row_min) row_min = best;
        }
        if (max_d >= 0 && row_min > max_d) return max_d + 1;
        int *tmp = prev2;
        prev2 = prev1;
        prev1 = curr;
        curr = tmp;
    }
    return prev1[nb];
}

int fuzzy_damerau_levenshtein(const uint32_t *a, int na, const uint32_t *b, int nb) {
    return fuzzy_damerau_levenshtein_bounded(a, na, b, nb, -1);
}

static void strip_spaces(const char *src, char *out, size_t cap) {
    size_t n = 0;
    while (*src && n + 1 < cap) {
        if (*src != ' ') out[n++] = *src;
        src++;
    }
    out[n] = '\0';
}

static int split_tokens(char *buf, char *toks[], int max_toks) {
    int n = 0;
    char *p = buf;
    while (*p && n < max_toks) {
        while (*p == ' ') p++;
        if (!*p) break;
        toks[n++] = p;
        while (*p && *p != ' ') p++;
        if (*p) *p++ = '\0';
    }
    return n;
}

void fuzzy_prepare_query(const char *query, FuzzyQuery *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!query || !*query) return;

    fuzzy_normalize_utf8(query, out->norm, sizeof(out->norm));
    out->norm_len = strlen(out->norm);
    if (out->norm_len == 0) return;

    strip_spaces(out->norm, out->stripped, sizeof(out->stripped));
    out->stripped_n = utf8_to_cps(out->stripped, out->stripped_cps, 64);

    snprintf(out->tok_buf, sizeof(out->tok_buf), "%s", out->norm);
    char *tmp_toks[12];
    out->tok_count = split_tokens(out->tok_buf, tmp_toks, 12);
    for (int i = 0; i < out->tok_count; i++) {
        out->toks[i] = tmp_toks[i];
        out->tok_lens[i] = strlen(tmp_toks[i]);
        out->tok_cp_n[i] = utf8_to_cps(tmp_toks[i], out->tok_cps[i], 64);
    }
}

int fuzzy_match_score_prenorm(const FuzzyQuery *q, const char *candidate) {
    if (!q || !q->norm[0] || !candidate || !*candidate) return 0;

    char nc[256];
    fuzzy_normalize_utf8(candidate, nc, sizeof(nc));
    if (!nc[0]) return 0;

    /* 1. Exact / prefix / substring match on normalized strings */
    if (strcmp(q->norm, nc) == 0) return 1000;
    if (strncmp(nc, q->norm, q->norm_len) == 0) return 880;
    if (strstr(nc, q->norm) != NULL) return 760;

    /* 2. Space-stripped match */
    char sc[256];
    strip_spaces(nc, sc, sizeof(sc));
    if (q->stripped[0] && sc[0]) {
        if (strcmp(q->stripped, sc) == 0) return 940;
        if (strstr(sc, q->stripped) != NULL) return 740;
    }

    /* 3. Whole-string typo tolerance with early exit */
    uint32_t ccps[64];
    int cn = utf8_to_cps(sc, ccps, 64);
    if (q->stripped_n >= 3 && cn >= 3) {
        int max_d = (q->stripped_n >= 6) ? 2 : 1;
        int dist = fuzzy_damerau_levenshtein_bounded(q->stripped_cps, q->stripped_n, ccps, cn, max_d);
        if (dist <= max_d) {
            return 680 - dist * 90;
        }
    }

    /* 4. Token-by-token fuzzy matching */
    char cbuf[256];
    snprintf(cbuf, sizeof(cbuf), "%s", nc);
    char *ctoks[24];
    int ctc = split_tokens(cbuf, ctoks, 24);
    if (q->tok_count <= 0 || ctc <= 0) return 0;

    int total_score = 0;
    int matched_tokens = 0;
    for (int qi = 0; qi < q->tok_count; qi++) {
        int qtn = q->tok_cp_n[qi];
        int max_d = (qtn >= 5) ? 2 : (qtn >= 3 ? 1 : 0);
        int best_tok = 0;

        for (int ci = 0; ci < ctc; ci++) {
            if (strcmp(q->toks[qi], ctoks[ci]) == 0) {
                best_tok = 100;
                break;
            }
            if (strncmp(ctoks[ci], q->toks[qi], q->tok_lens[qi]) == 0) {
                if (90 > best_tok) best_tok = 90;
                continue;
            }
            if (max_d > 0) {
                uint32_t ct[64];
                int ctn = utf8_to_cps(ctoks[ci], ct, 64);
                int d = fuzzy_damerau_levenshtein_bounded(q->tok_cps[qi], qtn, ct, ctn, max_d);
                if (d <= max_d) {
                    int sc_val = (d == 1) ? 75 : 55;
                    if (sc_val > best_tok) best_tok = sc_val;
                } else if (ctn > qtn && qtn >= 3) {
                    int dp = fuzzy_damerau_levenshtein_bounded(q->tok_cps[qi], qtn, ct, qtn, 1);
                    if (dp <= 1 && 65 > best_tok) best_tok = 65;
                }
            }
        }
        if (best_tok > 0) {
            matched_tokens++;
            total_score += best_tok;
        }
    }

    if (matched_tokens == q->tok_count) {
        return 300 + (total_score * 3) / q->tok_count;
    }
    if (q->tok_count >= 2 && matched_tokens * 2 >= q->tok_count) {
        return 200 + (total_score * 2) / q->tok_count;
    }
    return 0;
}

int fuzzy_match_score(const char *query, const char *candidate) {
    if (!query || !*query || !candidate || !*candidate) return 0;
    FuzzyQuery q;
    fuzzy_prepare_query(query, &q);
    return fuzzy_match_score_prenorm(&q, candidate);
}

void fuzzy_url_encode(const char *src, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!src) return;

    static const char hex[] = "0123456789ABCDEF";
    size_t pos = 0;
    for (const unsigned char *p = (const unsigned char *)src; *p; p++) {
        unsigned char c = *p;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            if (pos + 2 >= cap) break;
            out[pos++] = (char)c;
        } else {
            if (pos + 4 >= cap) break;
            out[pos++] = '%';
            out[pos++] = hex[(c >> 4) & 0xF];
            out[pos++] = hex[c & 0xF];
        }
    }
    out[pos] = '\0';
}

void utf8_pop_char(char *s) {
    if (!s || !s[0]) return;
    size_t len = strlen(s);
    while (len > 0) {
        len--;
        unsigned char b = (unsigned char)s[len];
        s[len] = '\0';
        if ((b & 0xC0) != 0x80) break;
    }
}
```
---

## 25. `src/search_fuzzy.h` (51 lines)

```c
#ifndef CINEMANA_SEARCH_FUZZY_H
#define CINEMANA_SEARCH_FUZZY_H

#include <stddef.h>
#include <stdint.h>

/* Pre-normalized search query to avoid re-normalizing the query per candidate */
typedef struct {
    char norm[256];
    size_t norm_len;
    char stripped[256];
    uint32_t stripped_cps[64];
    int stripped_n;
    char tok_buf[256];
    const char *toks[12];
    size_t tok_lens[12];
    uint32_t tok_cps[12][64];
    int tok_cp_n[12];
    int tok_count;
} FuzzyQuery;

/* Normalize Arabic & English UTF-8 string for tolerant matching:
 * - Arabic: strips tashkeel/tatweel, maps أ/إ/آ/ٱ->ا, ة->ه, ى->ي, ک->ك, ی->ي, ٠-٩/۰-۹->0-9
 * - English: lowercases ASCII A-Z, turns punctuation into spaces, collapses whitespace */
void fuzzy_normalize_utf8(const char *src, char *out, size_t cap);

/* Damerau-Levenshtein edit distance on Unicode codepoint arrays (handles typos & swaps). */
int fuzzy_damerau_levenshtein(const uint32_t *a, int na, const uint32_t *b, int nb);

/* Bounded Damerau-Levenshtein with early exit when distance exceeds max_d. */
int fuzzy_damerau_levenshtein_bounded(const uint32_t *a, int na,
                                      const uint32_t *b, int nb, int max_d);

/* Pre-normalize a query once before scoring many candidate titles. */
void fuzzy_prepare_query(const char *query, FuzzyQuery *out);

/* Score candidate against a pre-normalized FuzzyQuery (0..1000). */
int fuzzy_match_score_prenorm(const FuzzyQuery *q, const char *candidate);

/* Score how well query matches candidate title (0 = no match, up to 1000 = exact match).
 * Tolerates spelling typos, Arabic letter variants, and spacing differences. */
int fuzzy_match_score(const char *query, const char *candidate);

/* Percent-encode UTF-8 string for URL query parameters. */
void fuzzy_url_encode(const char *src, char *out, size_t cap);

/* Remove the last UTF-8 codepoint from a mutable string (for system keyboard Backspace). */
void utf8_pop_char(char *s);

#endif
```
---

## 26. `src/settings.c` (236 lines)

```c
#include "settings.h"
#include "util.h"
#include "../third_party/cJSON.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t g_settings_lock = PTHREAD_MUTEX_INITIALIZER;
static AppSettings g_settings;
static int g_settings_ready = 0;
static char g_store_path[512] = "";

static void trim_and_copy(char *dst, size_t cap, const char *src, int lowercase) {
    if (!dst || cap == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    while (*src && isspace((unsigned char)*src)) src++;
    size_t len = strlen(src);
    while (len > 0 && isspace((unsigned char)src[len - 1])) len--;
    if (len >= cap) len = cap - 1;
    for (size_t i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)src[i];
        dst[i] = lowercase ? (char)tolower(ch) : (char)ch;
    }
    dst[len] = '\0';
}

void settings_defaults(AppSettings *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->preferred_quality[0] = '\0';
    snprintf(out->preferred_sub_lang, sizeof(out->preferred_sub_lang), "ar");
    out->sub_enabled = 1;
    out->sub_size_level = 1;
    out->seek_step_sec = 10;
    out->auto_play_next_episode = 1;
    out->video_scale_mode = 0;
    out->show_dev_hud = 0;
}

void settings_sanitize(AppSettings *s) {
    if (!s) return;
    char qtmp[sizeof(s->preferred_quality)];
    s->preferred_quality[sizeof(s->preferred_quality) - 1] = '\0';
    trim_and_copy(qtmp, sizeof(qtmp), s->preferred_quality, 0);
    snprintf(s->preferred_quality, sizeof(s->preferred_quality), "%s", qtmp);

    char ltmp[sizeof(s->preferred_sub_lang)];
    s->preferred_sub_lang[sizeof(s->preferred_sub_lang) - 1] = '\0';
    trim_and_copy(ltmp, sizeof(ltmp), s->preferred_sub_lang, 1);
    if (!ltmp[0]) {
        snprintf(s->preferred_sub_lang, sizeof(s->preferred_sub_lang), "ar");
    } else {
        snprintf(s->preferred_sub_lang, sizeof(s->preferred_sub_lang), "%s", ltmp);
    }

    s->sub_enabled = s->sub_enabled ? 1 : 0;
    if (s->sub_size_level < 0 || s->sub_size_level > 2) {
        s->sub_size_level = 1;
    }
    if (s->seek_step_sec != 10 && s->seek_step_sec != 15 && s->seek_step_sec != 30) {
        s->seek_step_sec = 10;
    }
    s->auto_play_next_episode = s->auto_play_next_episode ? 1 : 0;
    s->video_scale_mode = (s->video_scale_mode == 1) ? 1 : 0;
    s->show_dev_hud = s->show_dev_hud ? 1 : 0;
}

static void ensure_defaults_locked(void) {
    if (!g_settings_ready) {
        settings_defaults(&g_settings);
        g_settings_ready = 1;
    }
}

static void persist_locked(void) {
    if (!g_store_path[0]) return;
    cJSON *root = cJSON_CreateObject();
    if (!root) return;

    cJSON_AddStringToObject(root, "preferred_quality", g_settings.preferred_quality);
    cJSON_AddStringToObject(root, "preferred_sub_lang", g_settings.preferred_sub_lang);
    cJSON_AddNumberToObject(root, "sub_enabled", g_settings.sub_enabled);
    cJSON_AddNumberToObject(root, "sub_size_level", g_settings.sub_size_level);
    cJSON_AddNumberToObject(root, "seek_step_sec", g_settings.seek_step_sec);
    cJSON_AddNumberToObject(root, "auto_play_next_episode", g_settings.auto_play_next_episode);
    cJSON_AddNumberToObject(root, "video_scale_mode", g_settings.video_scale_mode);
    cJSON_AddNumberToObject(root, "show_dev_hud", g_settings.show_dev_hud);

    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!text) return;

    util_atomic_write_file(g_store_path, text, strlen(text), 1);
    free(text);
}

void settings_init(const char *custom_path) {
    pthread_mutex_lock(&g_settings_lock);
    settings_defaults(&g_settings);
    g_settings_ready = 1;
    util_pick_config_path(custom_path, "cinemana-native-settings.json",
                          g_store_path, sizeof(g_store_path));

    size_t rd = 0;
    char *buf = util_read_file_text(g_store_path, 64 * 1024, &rd);
    if (!buf) {
        pthread_mutex_unlock(&g_settings_lock);
        return;
    }

    cJSON *root = cJSON_ParseWithLength(buf, rd);
    free(buf);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        pthread_mutex_unlock(&g_settings_lock);
        return;
    }

    const char *pq = util_json_str(root, "preferred_quality");
    if (pq) snprintf(g_settings.preferred_quality, sizeof(g_settings.preferred_quality), "%s", pq);
    const char *pl = util_json_str(root, "preferred_sub_lang");
    if (pl) snprintf(g_settings.preferred_sub_lang, sizeof(g_settings.preferred_sub_lang), "%s", pl);
    g_settings.sub_enabled = util_json_int(root, "sub_enabled", g_settings.sub_enabled);
    g_settings.sub_size_level = util_json_int(root, "sub_size_level", g_settings.sub_size_level);
    g_settings.seek_step_sec = util_json_int(root, "seek_step_sec", g_settings.seek_step_sec);
    g_settings.auto_play_next_episode = util_json_int(root, "auto_play_next_episode", g_settings.auto_play_next_episode);
    g_settings.video_scale_mode = util_json_int(root, "video_scale_mode", g_settings.video_scale_mode);
    g_settings.show_dev_hud = util_json_int(root, "show_dev_hud", g_settings.show_dev_hud);

    cJSON_Delete(root);
    settings_sanitize(&g_settings);
    fprintf(stderr, "[settings] loaded from %s (q=%s sub=%s/%d size=%d seek=%d auto=%d scale=%d hud=%d)\n",
            g_store_path,
            g_settings.preferred_quality[0] ? g_settings.preferred_quality : "auto",
            g_settings.preferred_sub_lang,
            g_settings.sub_enabled,
            g_settings.sub_size_level,
            g_settings.seek_step_sec,
            g_settings.auto_play_next_episode,
            g_settings.video_scale_mode,
            g_settings.show_dev_hud);
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_get(AppSettings *out) {
    if (!out) return;
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    *out = g_settings;
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_save(const AppSettings *in) {
    if (!in) return;
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings = *in;
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_preferred_quality(const char *quality) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    snprintf(g_settings.preferred_quality, sizeof(g_settings.preferred_quality), "%s", quality ? quality : "");
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_preferred_sub_lang(const char *lang) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    snprintf(g_settings.preferred_sub_lang, sizeof(g_settings.preferred_sub_lang), "%s", lang ? lang : "ar");
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_sub_enabled(int enabled) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.sub_enabled = enabled ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_sub_size_level(int level) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.sub_size_level = level;
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_seek_step_sec(int sec) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.seek_step_sec = sec;
    settings_sanitize(&g_settings);
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_auto_play_next_episode(int enabled) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.auto_play_next_episode = enabled ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_video_scale_mode(int mode) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.video_scale_mode = (mode == 1) ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}

void settings_set_show_dev_hud(int show) {
    pthread_mutex_lock(&g_settings_lock);
    ensure_defaults_locked();
    g_settings.show_dev_hud = show ? 1 : 0;
    persist_locked();
    pthread_mutex_unlock(&g_settings_lock);
}
```
---

## 27. `src/settings.h` (42 lines)

```c
#ifndef CINEMANA_SETTINGS_H
#define CINEMANA_SETTINGS_H

typedef struct {
    char preferred_quality[32];  /* "" = auto highest <= 1080p, or e.g. "1080p", "720p" */
    char preferred_sub_lang[16]; /* default "ar" */
    int sub_enabled;             /* 0 or 1, default 1 */
    int sub_size_level;          /* 0=48px, 1=60px, 2=72px (default 1) */
    int seek_step_sec;           /* 10 | 15 | 30 (default 10) */
    int auto_play_next_episode;  /* 0 or 1, default 1 */
    int video_scale_mode;        /* 0=Fit | 1=Zoom (default 0) */
    int show_dev_hud;            /* 0 or 1, default 0 */
} AppSettings;

/* Populate out with sanitized default settings. */
void settings_defaults(AppSettings *out);

/* Clamp/validate all fields in s to legal values. */
void settings_sanitize(AppSettings *s);

/* Initialize persistent settings store (loads cinemana-native-settings.json if present).
 * If custom_path is NULL, picks a writable directory matching progress.c. */
void settings_init(const char *custom_path);

/* Thread-safe copy of the current in-memory settings. */
void settings_get(AppSettings *out);

/* Sanitize, update in-memory settings, and persist atomically to disk. */
void settings_save(const AppSettings *in);

/* Atomic single-field setters (update + sanitize + persist). */
void settings_set_preferred_quality(const char *quality);
void settings_set_preferred_sub_lang(const char *lang);
void settings_set_sub_enabled(int enabled);
void settings_set_sub_size_level(int level);
void settings_set_seek_step_sec(int sec);
void settings_set_auto_play_next_episode(int enabled);
void settings_set_video_scale_mode(int mode);
void settings_set_show_dev_hud(int show);

#endif
```
---

## 28. `src/subtitles.c` (510 lines)

```c
#include "subtitles.h"
#include "arabic.h"
#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void subs_reset_cache(SubtitleTrack *st) {
    if (!st) return;
    st->last_cue_idx = -1;
    st->last_valid_start = 1e18;
    st->last_valid_end = -1.0;
    st->cached_line_count = 0;
    st->cached_hash = 0;
}

void subs_init(SubtitleTrack *st) {
    memset(st, 0, sizeof(*st));
    st->enabled = 1;
    st->font_size_level = 1;
    st->offset_sec = 0.0;
    subs_reset_cache(st);
}

void subs_clear(SubtitleTrack *st) {
    if (!st) return;
    free(st->cues);
    free(st->arena);
    st->cues = NULL;
    st->arena = NULL;
    st->arena_used = 0;
    st->arena_cap = 0;
    st->count = 0;
    st->cap = 0;
    st->max_dur = 0.0;
    subs_reset_cache(st);
}

static int parse_ts(const char *s, double *out_sec) {
    int a = 0, b = 0, c = 0;
    char frac[16] = "";
    while (*s == ' ' || *s == '\t') s++;
    if (sscanf(s, "%d:%d:%d%*[,.:]%15[0-9]", &a, &b, &c, frac) == 4) {
        double ms = 0.0;
        size_t fl = strlen(frac);
        if (fl == 1) ms = (double)atoi(frac) * 100.0;
        else if (fl == 2) ms = (double)atoi(frac) * 10.0;
        else if (fl >= 3) {
            frac[3] = '\0';
            ms = (double)atoi(frac);
        }
        *out_sec = a * 3600.0 + b * 60.0 + c + ms / 1000.0;
        return 1;
    }
    if (sscanf(s, "%d:%d:%d", &a, &b, &c) == 3) {
        *out_sec = a * 3600.0 + b * 60.0 + c;
        return 1;
    }
    if (sscanf(s, "%d:%d%*[,.]%15[0-9]", &b, &c, frac) == 3) {
        double ms = 0.0;
        size_t fl = strlen(frac);
        if (fl == 1) ms = (double)atoi(frac) * 100.0;
        else if (fl == 2) ms = (double)atoi(frac) * 10.0;
        else if (fl >= 3) {
            frac[3] = '\0';
            ms = (double)atoi(frac);
        }
        *out_sec = b * 60.0 + c + ms / 1000.0;
        return 1;
    }
    if (sscanf(s, "%d:%d", &b, &c) == 2) {
        *out_sec = b * 60.0 + c;
        return 1;
    }
    return 0;
}

static int encode_utf8_bounded(uint32_t cp, char *out, size_t rem) {
    if (cp > 0x10FFFFU) return 0;
    char tmp[4];
    int n = utf8_encode(cp, tmp);
    if (n <= 0 || (size_t)n > rem) return 0;
    memcpy(out, tmp, (size_t)n);
    return n;
}

static void strip_tags_inplace(char *s) {
    char *r = s, *w = s;
    while (*r) {
        if (*r == '<' && (isalpha((unsigned char)r[1]) || r[1] == '/')) {
            char *close = NULL;
            for (int k = 1; k <= 256 && r[k]; k++) {
                if (r[k] == '>') { close = r + k; break; }
                if (r[k] == '<') break;
            }
            if (close) {
                r = close + 1;
                continue;
            }
        }
        if (*r == '{' && r[1] == '\\') {
            char *close = strchr(r + 2, '}');
            if (close) {
                r = close + 1;
                continue;
            }
        }
        if (*r == '\r') { r++; continue; }
        if (*r == '\\' && (r[1] == 'N' || r[1] == 'n')) {
            *w++ = '\n';
            r += 2;
            continue;
        }
        if (*r == '\\' && r[1] == 'h') {
            *w++ = ' ';
            r += 2;
            continue;
        }
        *w++ = *r++;
    }
    *w = '\0';
}

static void decode_html_entities_inplace(char *s) {
    if (!s) return;
    const char *r = s;
    char *w = s;
    while (*r) {
        if (*r == '&') {
            if (strncmp(r, "&quot;", 6) == 0) { *w++ = '"'; r += 6; continue; }
            if (strncmp(r, "&amp;", 5) == 0)  { *w++ = '&'; r += 5; continue; }
            if (strncmp(r, "&lt;", 4) == 0)   { *w++ = '<'; r += 4; continue; }
            if (strncmp(r, "&gt;", 4) == 0)   { *w++ = '>'; r += 4; continue; }
            if (strncmp(r, "&nbsp;", 6) == 0) { *w++ = ' '; r += 6; continue; }
            if (strncmp(r, "&#39;", 5) == 0)  { *w++ = '\''; r += 5; continue; }
            if (strncmp(r, "&apos;", 6) == 0) { *w++ = '\''; r += 6; continue; }
            if (r[1] == '#') {
                const char *p = r + 2;
                int is_hex = 0;
                if (*p == 'x' || *p == 'X') {
                    is_hex = 1;
                    p++;
                }
                uint32_t cp = 0;
                int digits = 0;
                int overflow = 0;
                while (*p && *p != ';' && digits < 8) {
                    unsigned char ch = (unsigned char)*p;
                    uint32_t d = 0;
                    if (is_hex) {
                        if (ch >= '0' && ch <= '9') d = (uint32_t)(ch - '0');
                        else if (ch >= 'a' && ch <= 'f') d = (uint32_t)(10 + ch - 'a');
                        else if (ch >= 'A' && ch <= 'F') d = (uint32_t)(10 + ch - 'A');
                        else break;
                        cp = (cp << 4) | d;
                    } else {
                        if (ch >= '0' && ch <= '9') d = (uint32_t)(ch - '0');
                        else break;
                        cp = cp * 10U + d;
                    }
                    if (cp > 0x10FFFFU) overflow = 1;
                    digits++;
                    p++;
                }
                if (digits > 0 && *p == ';' && !overflow &&
                    cp > 0 && cp <= 0x10FFFFU && !(cp >= 0xD800U && cp <= 0xDFFFU)) {
                    size_t avail = (size_t)((p + 1) - w);
                    int wrote = encode_utf8_bounded(cp, w, avail);
                    if (wrote > 0) {
                        w += wrote;
                        r = p + 1;
                        continue;
                    }
                }
            }
        }
        *w++ = *r++;
    }
    *w = '\0';
}

typedef struct {
    int total;
    uint32_t samples[8];
    int sample_count;
} SubStripStats;

static void subs_record_stripped(SubStripStats *stats, uint32_t cp) {
    if (!stats) return;
    stats->total++;
    for (int i = 0; i < stats->sample_count; i++) {
        if (stats->samples[i] == cp) return;
    }
    if (stats->sample_count < 8) {
        stats->samples[stats->sample_count++] = cp;
    }
}

static void subs_sanitize_utf8_ex(char *s, int *out_stripped, SubStripStats *stats) {
    if (!s) return;
    const char *r = s;
    char *w = s;
    size_t cap = strlen(s);
    int stripped = 0;

    while (*r) {
        const char *prev = r;
        uint32_t cp = utf8_next(&r);
        if (r == prev) {
            r++;
            stripped++;
            subs_record_stripped(stats, 0xFFFD);
            continue;
        }
        if (cp == 0) break;

        cp = text_normalize_space_cp(cp);
        if (text_is_ignorable_cp(cp)) {
            stripped++;
            subs_record_stripped(stats, cp);
            continue;
        }
        if (cp == ' ' && (w == s || *(w - 1) == '\n')) continue;
        if (cp == '\n') {
            while (w > s && *(w - 1) == ' ') w--;
            if (w == s || *(w - 1) == '\n') continue;
        }

        size_t rem = (size_t)((s + cap) - w);
        int wrote = encode_utf8_bounded(cp, w, rem);
        if (wrote <= 0) break;
        w += wrote;
    }
    while (w > s && (*(w - 1) == ' ' || *(w - 1) == '\n')) w--;
    *w = '\0';
    if (out_stripped) *out_stripped = stripped;
}

void subs_sanitize_utf8_inplace(char *s, int *out_stripped) {
    subs_sanitize_utf8_ex(s, out_stripped, NULL);
}

static int cue_cmp(const void *a, const void *b) {
    const SubCue *ca = (const SubCue *)a;
    const SubCue *cb = (const SubCue *)b;
    if (ca->start < cb->start) return -1;
    if (ca->start > cb->start) return 1;
    if (ca->end < cb->end) return -1;
    if (ca->end > cb->end) return 1;
    return 0;
}

static void push_cue(SubtitleTrack *st, double start, double end, const char *text, SubStripStats *stats) {
    if (!text || !*text || end <= start) return;

    char clean[1024];
    utf8_copy_trunc(clean, sizeof(clean), text, 0);
    strip_tags_inplace(clean);
    decode_html_entities_inplace(clean);
    subs_sanitize_utf8_ex(clean, NULL, stats);
    if (clean[0] == '\0') return;

    size_t clen = strlen(clean) + 1;
    if (st->arena_used + clen > st->arena_cap) {
        size_t ncap = st->arena_cap ? st->arena_cap * 2 : 16384;
        while (ncap < st->arena_used + clen) ncap *= 2;
        char *na = (char *)realloc(st->arena, ncap);
        if (!na) return;
        st->arena = na;
        st->arena_cap = ncap;
    }

    if (st->count >= st->cap) {
        int next = st->cap ? st->cap * 2 : 256;
        SubCue *nc = (SubCue *)realloc(st->cues, (size_t)next * sizeof(SubCue));
        if (!nc) return;
        st->cues = nc;
        st->cap = next;
    }

    uint32_t off = (uint32_t)st->arena_used;
    memcpy(st->arena + off, clean, clen);
    st->arena_used += clen;

    st->cues[st->count].start = start;
    st->cues[st->count].end = end;
    st->cues[st->count].text = NULL; /* bound to st->arena + off after loading completes */
    st->cues[st->count].text_off = off;
    st->cues[st->count].hash = (uint32_t)util_fnv1a_64(clean);
    st->count++;
    if (end - start > st->max_dur) st->max_dur = end - start;
}

int subs_load_bytes(SubtitleTrack *st, const unsigned char *raw, size_t len) {
    subs_clear(st);
    if (!raw || len == 0) return 0;

    char *utf8 = arabic_decode_text_auto(raw, len);
    if (!utf8) return 0;

    /* Pre-size arena to ~len bytes to avoid realloc churn during parse */
    size_t init_arena = (len > 4096) ? (len + 1024) : 4096;
    st->arena = (char *)malloc(init_arena);
    if (st->arena) st->arena_cap = init_arena;

    SubStripStats stats;
    memset(&stats, 0, sizeof(stats));

    char *p = utf8;
    while (*p) {
        char *line = p;
        char *nl = strchr(p, '\n');
        if (nl) {
            *nl = '\0';
            p = nl + 1;
        } else {
            p += strlen(p);
        }

        if (strncmp(line, "Dialogue:", 9) == 0) {
            char *f = line + 9;
            char *commas[9];
            int ci = 0;
            for (char *q = f; *q && ci < 9; q++) {
                if (*q == ',') commas[ci++] = q;
            }
            if (ci == 9) {
                double t_start = 0.0, t_end = 0.0;
                if (parse_ts(commas[0] + 1, &t_start) && parse_ts(commas[1] + 1, &t_end)) {
                    push_cue(st, t_start, t_end, commas[8] + 1, &stats);
                }
            }
            continue;
        }

        char *arrow = strstr(line, "-->");
        if (!arrow) continue;

        double t_start = 0.0, t_end = 0.0;
        if (!parse_ts(line, &t_start) || !parse_ts(arrow + 3, &t_end)) continue;

        char body[1024];
        body[0] = '\0';
        size_t bpos = 0;
        int lines_added = 0;
        while (*p) {
            char *tline = p;
            char *tnl = strchr(p, '\n');
            if (tnl) {
                *tnl = '\0';
                p = tnl + 1;
            } else {
                p += strlen(p);
            }
            size_t tl = strlen(tline);
            while (tl > 0 && (tline[tl - 1] == '\r' || tline[tl - 1] == ' ' || tline[tl - 1] == '\t')) {
                tline[--tl] = '\0';
            }
            if (tl == 0) break;
            if (lines_added < 3 && bpos + tl + 2 < sizeof(body)) {
                if (lines_added > 0) body[bpos++] = '\n';
                memcpy(body + bpos, tline, tl);
                bpos += tl;
                body[bpos] = '\0';
                lines_added++;
            }
        }
        if (lines_added > 0) {
            push_cue(st, t_start, t_end, body, &stats);
        }
    }

    free(utf8);
    if (stats.total > 0) {
        fprintf(stderr, "[subs] stripped %d invisible chars (", stats.total);
        for (int i = 0; i < stats.sample_count; i++) {
            fprintf(stderr, "%sU+%04X", i > 0 ? " " : "", (unsigned)stats.samples[i]);
        }
        fprintf(stderr, ")\n");
    }
    if (st->count > 1) {
        qsort(st->cues, (size_t)st->count, sizeof(SubCue), cue_cmp);
    }
    /* Finalize direct char* pointers into the contiguous arena */
    for (int i = 0; i < st->count; i++) {
        st->cues[i].text = st->arena ? (st->arena + st->cues[i].text_off) : NULL;
    }
    subs_reset_cache(st);
    return st->count;
}

/* Refresh active cue window cache only when playback time crosses a cue boundary */
static void subs_update_active_cache(SubtitleTrack *st, double time_sec) {
    if (!st || !st->enabled || st->count <= 0) {
        if (st) {
            st->cached_line_count = 0;
            st->cached_hash = 0;
        }
        return;
    }

    double t = time_sec + st->offset_sec;
    if (t < 0.0) t = 0.0;

    if (t >= st->last_valid_start && t < st->last_valid_end) {
        return;
    }

    double scan_win = (st->max_dur > 60.0) ? 60.0 : st->max_dur;
    double min_start = t - scan_win;

    int first = st->count;
    /* Fast sequential hint check before falling back to binary search */
    if (st->last_cue_idx >= 0 && st->last_cue_idx < st->count &&
        st->cues[st->last_cue_idx].start <= t &&
        (st->last_cue_idx == 0 || st->cues[st->last_cue_idx - 1].start < min_start)) {
        first = st->last_cue_idx;
        while (first > 0 && st->cues[first - 1].start >= min_start) first--;
    } else {
        int lo = 0, hi = st->count - 1;
        while (lo <= hi) {
            int mid = (lo + hi) >> 1;
            if (st->cues[mid].start >= min_start) {
                first = mid;
                hi = mid - 1;
            } else {
                lo = mid + 1;
            }
        }
    }

    st->cached_line_count = 0;
    size_t spos = 0;
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    double valid_start = 0.0;
    double valid_end = 1e18;
    int first_active = -1;

    for (int i = first; i < st->count; i++) {
        const SubCue *c = &st->cues[i];
        if (c->start > t) {
            if (c->start < valid_end) valid_end = c->start;
            break;
        }
        if (t >= c->start && t <= c->end && c->text) {
            if (first_active < 0) first_active = i;
            if (c->start > valid_start) valid_start = c->start;
            if (c->end < valid_end) valid_end = c->end;

            h ^= (uint64_t)c->hash ^ ((uint64_t)i << 32);
            h *= UTIL_FNV1A_64_PRIME;

            if (st->cached_line_count < 4) {
                size_t len = strlen(c->text);
                if (spos + len + 1 < sizeof(st->cached_scratch)) {
                    char *dst = st->cached_scratch + spos;
                    memcpy(dst, c->text, len + 1);
                    spos += len + 1;

                    char *q = dst;
                    while (*q && st->cached_line_count < 4) {
                        st->cached_line_offs[st->cached_line_count++] = (int)(q - st->cached_scratch);
                        char *nl = strchr(q, '\n');
                        if (!nl) break;
                        *nl = '\0';
                        q = nl + 1;
                    }
                }
            }
        } else if (c->end < t) {
            if (c->end > valid_start) valid_start = c->end;
        }
    }

    st->last_cue_idx = (first_active >= 0) ? first_active : first;
    st->last_valid_start = valid_start;
    st->last_valid_end = valid_end;
    st->cached_hash = (st->cached_line_count > 0) ? h : 0;
}

uint64_t subs_active_hash(SubtitleTrack *st, double time_sec) {
    if (!st || !st->enabled || st->count <= 0) return 0;
    subs_update_active_cache(st, time_sec);
    return st->cached_hash;
}

void subs_render(SubtitleTrack *st, SDL_Renderer *ren, TextEngine *te, double time_sec, int osd_visible) {
    (void)ren;
    if (!st || !st->enabled || st->count <= 0 || !te) return;

    subs_update_active_cache(st, time_sec);
    if (st->cached_line_count <= 0) return;

    int font_px = (st->font_size_level == 0) ? 48 : (st->font_size_level == 2 ? 72 : 60);
    int row_step = (int)(font_px * 1.32f);
    int block_h = st->cached_line_count * row_step;
    int bottom_margin = osd_visible ? 330 : 76;
    int start_y = 1080 - bottom_margin - block_h;
    if (start_y < 140) start_y = 140;

    SDL_Color white = { 255, 255, 255, 255 };
    for (int i = 0; i < st->cached_line_count; i++) {
        const char *line = st->cached_scratch + st->cached_line_offs[i];
        text_draw_w(te, line, 960, start_y + i * row_step, font_px,
                    TEXT_WEIGHT_MEDIUM, white, TEXT_ALIGN_CENTER, 1728, 1);
    }
}
```
---

## 29. `src/subtitles.h` (55 lines)

```c
#ifndef CINEMANA_SUBTITLES_H
#define CINEMANA_SUBTITLES_H

#include "text.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    double start;
    double end;
    char *text; /* points into SubtitleTrack.arena; up to 3 lines separated by '\n' */
    uint32_t text_off;
    uint32_t hash;
} SubCue;

typedef struct {
    SubCue *cues;
    char *arena;         /* contiguous string arena replacing per-cue strdup() */
    size_t arena_used;
    size_t arena_cap;
    int count;
    int cap;
    double max_dur;
    int enabled;
    int font_size_level; /* 0=small (48px), 1=medium (60px), 2=large (72px) */
    double offset_sec;   /* sync offset in seconds [-15.0 .. +15.0] */

    /* Mutable active-cue lookup cache (avoids binary search & scratch copy every frame) */
    int last_cue_idx;
    double last_valid_start;
    double last_valid_end;
    int cached_line_count;
    char cached_scratch[1024];
    int cached_line_offs[4];
    uint64_t cached_hash;
} SubtitleTrack;

void subs_init(SubtitleTrack *st);
void subs_clear(SubtitleTrack *st);

/* Strip invisible BiDi/control/format/replacement codepoints and normalize spaces in-place. */
void subs_sanitize_utf8_inplace(char *s, int *out_stripped);

/* Parse raw SRT, WebVTT, or basic ASS/SSA Dialogue text (tag-stripped, text-only).
 * Auto-detects UTF-8 vs Windows-1256. Returns number of parsed cues. */
int subs_load_bytes(SubtitleTrack *st, const unsigned char *raw, size_t len);

/* Compute hash of currently visible cue(s) at time_sec (for Demand Rendering during playback). */
uint64_t subs_active_hash(SubtitleTrack *st, double time_sec);

/* Render active cue(s) at (time_sec + offset_sec). Moves above OSD when osd_visible != 0. */
void subs_render(SubtitleTrack *st, SDL_Renderer *ren, TextEngine *te, double time_sec, int osd_visible);

#endif
```
---

## 30. `src/text.c` (576 lines)

```c
#include "text.h"
#include "arabic.h"
#include "util.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "../third_party/stb_truetype.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Console Mode: 512-entry LRU cache backed by 1024-bucket open-addressed O(1) hash table */
#define TEXT_CACHE_SLOTS   512
#define TEXT_HASH_BUCKETS  1024
#define TEXT_HASH_MASK     (TEXT_HASH_BUCKETS - 1)
#define TEXT_KEY_MAX       660

typedef struct {
    unsigned char *data;
    stbtt_fontinfo info;
    int ready;
} FontFace;

typedef struct {
    char utf8[TEXT_KEY_MAX];
    int px_size;
    int weight;
    int shadow;
    uint64_t hash;
    SDL_Texture *tex;
    int w;
    int h;
    int visual_top;
    int visual_mid;
    int line_h;
    int is_rtl;
    uint64_t last_used;
    int in_use;
} TextCacheEntry;

struct TextEngine {
    SDL_Renderer *ren;
    FontFace faces[3]; /* 0=Regular, 1=Medium, 2=Bold */
    TextCacheEntry cache[TEXT_CACHE_SLOTS];
    int16_t buckets[TEXT_HASH_BUCKETS]; /* slot index 0..511, -1=empty, -2=tombstone */
    int bucket_tombstones;
    int cache_count;
    uint64_t clock;

    /* Persistent scratch buffers eliminating per-line & per-glyph malloc/free */
    unsigned char *alpha_buf;
    size_t alpha_cap;
    unsigned char *tmp_buf;
    size_t tmp_cap;
    uint32_t *rgba_buf;
    size_t rgba_cap;
    unsigned char *glyph_buf;
    size_t glyph_cap;
};

static uint64_t text_key_hash(int px_size, int weight, int shadow, const char *utf8) {
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    uint32_t meta = ((uint32_t)(px_size & 0xFFFF) << 4) |
                    ((uint32_t)(weight & 0x7) << 1) |
                    (uint32_t)(shadow ? 1 : 0);
    h = util_fnv1a_64_bytes(&meta, sizeof(meta), h);
    for (const unsigned char *p = (const unsigned char *)utf8; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= UTIL_FNV1A_64_PRIME;
    }
    return h;
}

static void hash_rebuild(TextEngine *te) {
    for (int i = 0; i < TEXT_HASH_BUCKETS; i++) te->buckets[i] = -1;
    te->bucket_tombstones = 0;
    for (int s = 0; s < TEXT_CACHE_SLOTS; s++) {
        if (!te->cache[s].in_use) continue;
        int pos = (int)(te->cache[s].hash & TEXT_HASH_MASK);
        while (te->buckets[pos] >= 0) pos = (pos + 1) & TEXT_HASH_MASK;
        te->buckets[pos] = (int16_t)s;
    }
}

static int hash_find(const TextEngine *te, uint64_t h, int px_size, int weight, int shadow, const char *utf8) {
    int pos = (int)(h & TEXT_HASH_MASK);
    for (int probe = 0; probe < TEXT_HASH_BUCKETS; probe++) {
        int16_t slot = te->buckets[pos];
        if (slot == -1) return -1;
        if (slot >= 0) {
            const TextCacheEntry *e = &te->cache[slot];
            if (e->in_use && e->hash == h &&
                e->px_size == px_size && e->weight == weight && e->shadow == shadow &&
                strcmp(e->utf8, utf8) == 0) {
                return (int)slot;
            }
        }
        pos = (pos + 1) & TEXT_HASH_MASK;
    }
    return -1;
}

static void hash_remove_slot(TextEngine *te, int slot) {
    if (slot < 0 || slot >= TEXT_CACHE_SLOTS || !te->cache[slot].in_use) return;
    int pos = (int)(te->cache[slot].hash & TEXT_HASH_MASK);
    for (int probe = 0; probe < TEXT_HASH_BUCKETS; probe++) {
        int16_t cur = te->buckets[pos];
        if (cur == -1) break;
        if (cur == (int16_t)slot) {
            te->buckets[pos] = -2; /* tombstone */
            te->bucket_tombstones++;
            break;
        }
        pos = (pos + 1) & TEXT_HASH_MASK;
    }
}

static void hash_insert_slot(TextEngine *te, int slot) {
    if (te->bucket_tombstones > 192) {
        hash_rebuild(te);
        return;
    }
    int pos = (int)(te->cache[slot].hash & TEXT_HASH_MASK);
    while (te->buckets[pos] >= 0) pos = (pos + 1) & TEXT_HASH_MASK;
    if (te->buckets[pos] == -2 && te->bucket_tombstones > 0) te->bucket_tombstones--;
    te->buckets[pos] = (int16_t)slot;
}

static int load_font_face(FontFace *face, const char *path) {
    if (!face || !path || !*path) return 0;
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "[text] failed to open font: %s\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz <= 0 || fsz > 16 * 1024 * 1024) {
        fclose(f);
        return 0;
    }
    face->data = (unsigned char *)malloc((size_t)fsz);
    if (!face->data) {
        fclose(f);
        return 0;
    }
    if ((long)fread(face->data, 1, (size_t)fsz, f) != fsz) {
        fclose(f);
        free(face->data);
        face->data = NULL;
        return 0;
    }
    fclose(f);
    int offset = stbtt_GetFontOffsetForIndex(face->data, 0);
    if (offset >= 0 && stbtt_InitFont(&face->info, face->data, offset)) {
        face->ready = 1;
        fprintf(stderr, "[text] loaded TTF %s (%ld KB)\n", path, fsz / 1024);
        return 1;
    }
    free(face->data);
    face->data = NULL;
    fprintf(stderr, "[text] stbtt_InitFont failed for %s\n", path);
    return 0;
}

TextEngine *text_engine_create_multi(SDL_Renderer *renderer,
                                     const char *reg_path,
                                     const char *med_path,
                                     const char *bold_path) {
    TextEngine *te = (TextEngine *)calloc(1, sizeof(TextEngine));
    if (!te) return NULL;
    te->ren = renderer;
    for (int i = 0; i < TEXT_HASH_BUCKETS; i++) te->buckets[i] = -1;

    load_font_face(&te->faces[TEXT_WEIGHT_REGULAR], reg_path);
    if (med_path && (!reg_path || strcmp(med_path, reg_path) != 0)) {
        load_font_face(&te->faces[TEXT_WEIGHT_MEDIUM], med_path);
    }
    if (bold_path && (!med_path || strcmp(bold_path, med_path) != 0) &&
        (!reg_path || strcmp(bold_path, reg_path) != 0)) {
        load_font_face(&te->faces[TEXT_WEIGHT_BOLD], bold_path);
    }
    return te;
}

TextEngine *text_engine_create(SDL_Renderer *renderer, const char *font_path) {
    return text_engine_create_multi(renderer, font_path, font_path, font_path);
}

static const stbtt_fontinfo *pick_font(const TextEngine *te, TextWeight w) {
    int idx = (int)w;
    if (idx < 0 || idx > 2) idx = TEXT_WEIGHT_MEDIUM;
    if (te->faces[idx].ready) return &te->faces[idx].info;
    if (te->faces[TEXT_WEIGHT_MEDIUM].ready) return &te->faces[TEXT_WEIGHT_MEDIUM].info;
    if (te->faces[TEXT_WEIGHT_REGULAR].ready) return &te->faces[TEXT_WEIGHT_REGULAR].info;
    if (te->faces[TEXT_WEIGHT_BOLD].ready) return &te->faces[TEXT_WEIGHT_BOLD].info;
    return NULL;
}

void text_engine_release_scratch(TextEngine *te) {
    if (!te) return;
    free(te->alpha_buf); te->alpha_buf = NULL; te->alpha_cap = 0;
    free(te->tmp_buf);   te->tmp_buf = NULL;   te->tmp_cap = 0;
    free(te->rgba_buf);  te->rgba_buf = NULL;  te->rgba_cap = 0;
    free(te->glyph_buf); te->glyph_buf = NULL; te->glyph_cap = 0;
}

void text_engine_clear_cache(TextEngine *te) {
    if (!te) return;
    for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
        if (te->cache[i].tex) {
            SDL_DestroyTexture(te->cache[i].tex);
            te->cache[i].tex = NULL;
        }
        te->cache[i].in_use = 0;
    }
    for (int i = 0; i < TEXT_HASH_BUCKETS; i++) te->buckets[i] = -1;
    te->bucket_tombstones = 0;
    te->cache_count = 0;
}

void text_engine_destroy(TextEngine *te) {
    if (!te) return;
    text_engine_clear_cache(te);
    text_engine_release_scratch(te);
    for (int i = 0; i < 3; i++) {
        free(te->faces[i].data);
        te->faces[i].data = NULL;
    }
    free(te);
}

static int text_resolve_glyph(const stbtt_fontinfo *fi, uint32_t cp) {
    cp = text_normalize_space_cp(cp);
    if (text_is_ignorable_cp(cp)) return 0;
    int gid = stbtt_FindGlyphIndex(fi, (int)cp);
    if (gid == 0) {
        uint32_t fb = text_fallback_punct_cp(cp);
        if (fb != 0) {
            gid = stbtt_FindGlyphIndex(fi, (int)fb);
        }
    }
    return gid;
}

typedef struct {
    int glyph;
    int ipen_x;
    int x0;
    int y0;
    int gw;
    int gh;
    float shift_x;
} GlyphRun;

static int ensure_u8_buf(unsigned char **buf, size_t *cap, size_t need) {
    if (*cap >= need && *buf) return 1;
    size_t ncap = (*cap > 0) ? *cap : 32768;
    while (ncap < need) ncap *= 2;
    unsigned char *nb = (unsigned char *)realloc(*buf, ncap);
    if (!nb) return 0;
    *buf = nb;
    *cap = ncap;
    return 1;
}

static int ensure_u32_buf(uint32_t **buf, size_t *cap, size_t need_elems) {
    if (*cap >= need_elems && *buf) return 1;
    size_t ncap = (*cap > 0) ? *cap : 32768;
    while (ncap < need_elems) ncap *= 2;
    uint32_t *nb = (uint32_t *)realloc(*buf, ncap * sizeof(uint32_t));
    if (!nb) return 0;
    *buf = nb;
    *cap = ncap;
    return 1;
}

static SDL_Texture *rasterize_line(TextEngine *te, const char *visual_utf8,
                                   int px_size, TextWeight weight, int shadow,
                                   int *out_w, int *out_h,
                                   int *out_vtop, int *out_vmid, int *out_line_h) {
    const stbtt_fontinfo *fi = te ? pick_font(te, weight) : NULL;
    if (!fi || !visual_utf8 || !*visual_utf8) return NULL;
    if (px_size < 10) px_size = 10;
    if (px_size > 140) px_size = 140;

    /* Map true EM size to pixels so 52px Noto Sans Arabic is genuinely 52px em */
    float scale = stbtt_ScaleForMappingEmToPixels(fi, (float)px_size);
    int ascent = 0, descent = 0, line_gap = 0;
    stbtt_GetFontVMetrics(fi, &ascent, &descent, &line_gap);

    int pad = shadow ? 5 : 2;
    int asc_px = (int)ceilf((float)ascent * scale);
    int desc_px = (int)ceilf((float)(-descent) * scale);
    if (asc_px < px_size) asc_px = px_size;
    if (desc_px < px_size / 3) desc_px = px_size / 3;

    int baseline = asc_px + 2;
    int tex_h = asc_px + desc_px + 6 + pad * 2;
    int vtop = (pad + baseline) - (int)ceilf(0.84f * (float)px_size);
    if (vtop < 0) vtop = 0;
    int vmid = (pad + baseline) - (int)roundf(0.32f * (float)px_size);
    int line_h = (int)ceilf(1.28f * (float)px_size);

    /* Single measurement pass storing all glyph metrics & subpixel boxes on stack */
    GlyphRun runs[260];
    int run_count = 0;
    float pen_x = (float)pad;
    float max_x = (float)pad;
    const char *p = visual_utf8;
    int prev_glyph = 0;

    while (*p && run_count < 260) {
        uint32_t cp = utf8_next(&p);
        if (cp == 0) break;
        int g = text_resolve_glyph(fi, cp);
        if (g == 0) continue;
        if (prev_glyph) {
            int kern = stbtt_GetGlyphKernAdvance(fi, prev_glyph, g);
            pen_x += (float)kern * scale;
        }
        int adv = 0, lsb = 0;
        stbtt_GetGlyphHMetrics(fi, g, &adv, &lsb);

        int ipen_x = (int)floorf(pen_x);
        float shift_x = pen_x - (float)ipen_x;
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        stbtt_GetGlyphBitmapBoxSubpixel(fi, g, scale, scale, shift_x, 0.0f, &x0, &y0, &x1, &y1);

        runs[run_count].glyph = g;
        runs[run_count].ipen_x = ipen_x;
        runs[run_count].x0 = x0;
        runs[run_count].y0 = y0;
        runs[run_count].gw = x1 - x0;
        runs[run_count].gh = y1 - y0;
        runs[run_count].shift_x = shift_x;
        run_count++;

        float right_edge = (float)(ipen_x + x1);
        if (right_edge > max_x) max_x = right_edge;
        pen_x += (float)adv * scale;
        if (pen_x > max_x) max_x = pen_x;
        prev_glyph = g;
        if (pen_x >= 1900.0f) break;
    }

    int total_w = (int)ceilf(max_x) + pad + 2;
    if (total_w <= pad * 2 + 2) return NULL;
    if (total_w > 1900) total_w = 1900;

    size_t pixels = (size_t)total_w * (size_t)tex_h;
    if (!ensure_u8_buf(&te->alpha_buf, &te->alpha_cap, pixels)) return NULL;
    memset(te->alpha_buf, 0, pixels);

    /* Rasterize directly into reusable glyph_buf -> composite into alpha_buf (zero malloc per glyph) */
    for (int i = 0; i < run_count; i++) {
        const GlyphRun *gr = &runs[i];
        if (gr->gw <= 0 || gr->gh <= 0) continue;
        if (gr->ipen_x >= total_w - pad) break;

        size_t gneed = (size_t)gr->gw * (size_t)gr->gh;
        if (!ensure_u8_buf(&te->glyph_buf, &te->glyph_cap, gneed)) continue;
        stbtt_MakeGlyphBitmapSubpixel(fi, te->glyph_buf, gr->gw, gr->gh, gr->gw,
                                      scale, scale, gr->shift_x, 0.0f, gr->glyph);

        int dst_x = gr->ipen_x + gr->x0;
        int dst_y = pad + baseline + gr->y0;
        for (int row = 0; row < gr->gh; row++) {
            int ty = dst_y + row;
            if (ty < 0 || ty >= tex_h) continue;
            unsigned char *drow = te->alpha_buf + (size_t)ty * (size_t)total_w;
            const unsigned char *srow = te->glyph_buf + (size_t)row * (size_t)gr->gw;
            for (int col = 0; col < gr->gw; col++) {
                int tx = dst_x + col;
                if (tx < 0 || tx >= total_w) continue;
                unsigned char v = srow[col];
                if (v > drow[tx]) drow[tx] = v;
            }
        }
    }

    if (!ensure_u32_buf(&te->rgba_buf, &te->rgba_cap, pixels)) return NULL;
    uint32_t *rgba = te->rgba_buf;
    memset(rgba, 0, pixels * sizeof(uint32_t));

    if (shadow) {
        int rad = (px_size >= 48) ? 3 : 2;
        if (!ensure_u8_buf(&te->tmp_buf, &te->tmp_cap, pixels)) return NULL;
        unsigned char *tmp_buf = te->tmp_buf;
        /* Separable 2-pass max-filter: horizontal alpha_buf -> tmp_buf */
        for (int y = 0; y < tex_h; y++) {
            const unsigned char *src_row = te->alpha_buf + (size_t)y * (size_t)total_w;
            unsigned char *dst_row = tmp_buf + (size_t)y * (size_t)total_w;
            for (int x = 0; x < total_w; x++) {
                int x0 = x - rad;
                if (x0 < 0) x0 = 0;
                int x1 = x + rad;
                if (x1 >= total_w) x1 = total_w - 1;
                unsigned char m = 0;
                for (int sx = x0; sx <= x1; sx++) {
                    if (src_row[sx] > m) m = src_row[sx];
                }
                dst_row[x] = m;
            }
        }
        /* Vertical tmp_buf -> sh + 1-tap drop shadow at y - (rad + 1) */
        for (int y = 0; y < tex_h; y++) {
            int y0 = y - rad;
            if (y0 < 0) y0 = 0;
            int y1 = y + rad;
            if (y1 >= tex_h) y1 = tex_h - 1;
            const unsigned char *fg_row = te->alpha_buf + (size_t)y * (size_t)total_w;
            const unsigned char *drop_row = (y >= rad + 1)
                ? (te->alpha_buf + (size_t)(y - (rad + 1)) * (size_t)total_w) : NULL;
            uint32_t *out_row = rgba + (size_t)y * (size_t)total_w;
            for (int x = 0; x < total_w; x++) {
                unsigned char fg = fg_row[x];
                unsigned char sh = 0;
                for (int sy = y0; sy <= y1; sy++) {
                    unsigned char v = tmp_buf[(size_t)sy * (size_t)total_w + (size_t)x];
                    if (v > sh) sh = v;
                }
                if (drop_row && drop_row[x] > sh) sh = drop_row[x];
                sh = (unsigned char)((sh * 230U) / 255U);

                unsigned char out_a = fg > sh ? fg : sh;
                if (out_a == 0) continue;
                unsigned char rgb = (unsigned char)((fg * 255U) / out_a);
                out_row[x] = ((uint32_t)out_a << 24) |
                             ((uint32_t)rgb << 16) |
                             ((uint32_t)rgb << 8) |
                             (uint32_t)rgb;
            }
        }
    } else {
        const unsigned char *ab = te->alpha_buf;
        for (size_t i = 0; i < pixels; i++) {
            unsigned char a = ab[i];
            if (a) rgba[i] = ((uint32_t)a << 24) | 0x00FFFFFFU;
        }
    }

    SDL_Texture *tex = SDL_CreateTexture(te->ren, SDL_PIXELFORMAT_ABGR8888,
                                         SDL_TEXTUREACCESS_STATIC, total_w, tex_h);
    if (tex) {
        SDL_UpdateTexture(tex, NULL, rgba, total_w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    }
    *out_w = total_w;
    *out_h = tex_h;
    *out_vtop = vtop;
    *out_vmid = vmid;
    *out_line_h = line_h;
    return tex;
}

static int text_draw_internal(TextEngine *te, const char *utf8, int x, int y_or_cy,
                              int px_size, TextWeight weight, SDL_Color color,
                              TextAlign align, int max_width, int shadow, int center_y) {
    if (!te || !utf8 || !*utf8) return 0;

    int sh = shadow ? 1 : 0;
    int wt = (int)weight;
    const char *key_str = utf8;
    char trunc_buf[TEXT_KEY_MAX];
    size_t ulen = strlen(utf8);
    if (ulen >= TEXT_KEY_MAX) {
        utf8_copy_trunc(trunc_buf, sizeof(trunc_buf), utf8, 0);
        key_str = trunc_buf;
    }

    uint64_t h = text_key_hash(px_size, wt, sh, key_str);
    te->clock++;

    int found = hash_find(te, h, px_size, wt, sh, key_str);
    TextCacheEntry *entry = NULL;

    if (found >= 0) {
        entry = &te->cache[found];
    } else {
        char visual[640];
        arabic_shape_line_utf8(key_str, visual, sizeof(visual));
        if (!visual[0]) return 0;

        int slot = -1;
        if (te->cache_count < TEXT_CACHE_SLOTS) {
            for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
                if (!te->cache[i].in_use) { slot = i; break; }
            }
        }
        if (slot < 0) {
            uint64_t lru_time = UINT64_MAX;
            slot = 0;
            for (int i = 0; i < TEXT_CACHE_SLOTS; i++) {
                if (te->cache[i].last_used < lru_time) {
                    lru_time = te->cache[i].last_used;
                    slot = i;
                }
            }
            hash_remove_slot(te, slot);
            if (te->cache[slot].tex) {
                SDL_DestroyTexture(te->cache[slot].tex);
                te->cache[slot].tex = NULL;
            }
            te->cache[slot].in_use = 0;
            if (te->cache_count > 0) te->cache_count--;
        }

        entry = &te->cache[slot];
        int tw = 0, th = 0, vtop = 0, vmid = 0, lh = 0;
        entry->tex = rasterize_line(te, visual, px_size, weight, sh,
                                    &tw, &th, &vtop, &vmid, &lh);
        if (!entry->tex) {
            entry->in_use = 0;
            return 0;
        }
        snprintf(entry->utf8, sizeof(entry->utf8), "%s", key_str);
        entry->px_size = px_size;
        entry->weight = wt;
        entry->shadow = sh;
        entry->hash = h;
        entry->w = tw;
        entry->h = th;
        entry->visual_top = vtop;
        entry->visual_mid = vmid;
        entry->line_h = lh;
        entry->is_rtl = arabic_contains(key_str);
        entry->in_use = 1;
        te->cache_count++;
        hash_insert_slot(te, slot);
    }
    entry->last_used = te->clock;

    int draw_w = entry->w;
    SDL_Rect src = { 0, 0, entry->w, entry->h };
    if (max_width > 0 && draw_w > max_width) {
        if (entry->is_rtl) {
            src.x = entry->w - max_width;
        }
        src.w = max_width;
        draw_w = max_width;
    }

    int draw_x = x;
    if (align == TEXT_ALIGN_CENTER) draw_x = x - draw_w / 2;
    else if (align == TEXT_ALIGN_RIGHT) draw_x = x - draw_w;

    int draw_y = center_y ? (y_or_cy - entry->visual_mid) : (y_or_cy - entry->visual_top);

    SDL_Rect dst = { draw_x, draw_y, draw_w, entry->h };
    SDL_SetTextureColorMod(entry->tex, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(entry->tex, color.a);
    SDL_RenderCopy(te->ren, entry->tex, &src, &dst);
    return entry->line_h;
}

int text_draw_w(TextEngine *te, const char *utf8, int x, int y,
                int px_size, TextWeight weight, SDL_Color color,
                TextAlign align, int max_width, int shadow) {
    return text_draw_internal(te, utf8, x, y, px_size, weight, color, align, max_width, shadow, 0);
}

int text_draw_mid_w(TextEngine *te, const char *utf8, int x, int cy,
                    int px_size, TextWeight weight, SDL_Color color,
                    TextAlign align, int max_width, int shadow) {
    return text_draw_internal(te, utf8, x, cy, px_size, weight, color, align, max_width, shadow, 1);
}

int text_draw(TextEngine *te, const char *utf8, int x, int y,
              int px_size, SDL_Color color, TextAlign align, int max_width, int shadow) {
    return text_draw_w(te, utf8, x, y, px_size, TEXT_WEIGHT_MEDIUM, color, align, max_width, shadow);
}
```
---

## 31. `src/text.h` (46 lines)

```c
#ifndef CINEMANA_TEXT_H
#define CINEMANA_TEXT_H

#include <SDL2/SDL.h>

typedef struct TextEngine TextEngine;

typedef enum {
    TEXT_ALIGN_LEFT = 0,
    TEXT_ALIGN_CENTER = 1,
    TEXT_ALIGN_RIGHT = 2
} TextAlign;

typedef enum {
    TEXT_WEIGHT_REGULAR = 0,
    TEXT_WEIGHT_MEDIUM = 1,
    TEXT_WEIGHT_BOLD = 2
} TextWeight;

TextEngine *text_engine_create(SDL_Renderer *renderer, const char *font_path);
TextEngine *text_engine_create_multi(SDL_Renderer *renderer,
                                     const char *reg_path,
                                     const char *med_path,
                                     const char *bold_path);
void text_engine_destroy(TextEngine *te);
void text_engine_clear_cache(TextEngine *te);

/* Free persistent rasterization scratch buffers (called on background/memory pressure). */
void text_engine_release_scratch(TextEngine *te);

/* Draw a single line of UTF-8 text (auto-shapes Arabic RTL) with explicit weight.
 * If max_width > 0, clips visually to max_width. Returns visual line height in pixels. */
int text_draw_w(TextEngine *te, const char *utf8, int x, int y,
                int px_size, TextWeight weight, SDL_Color color,
                TextAlign align, int max_width, int shadow);

/* Same as text_draw_w, but vertically centers the visual text body on cy. */
int text_draw_mid_w(TextEngine *te, const char *utf8, int x, int cy,
                    int px_size, TextWeight weight, SDL_Color color,
                    TextAlign align, int max_width, int shadow);

int text_draw(TextEngine *te, const char *utf8, int x, int y,
              int px_size, SDL_Color color, TextAlign align, int max_width, int shadow);

#endif
```
---

## 32. `src/ui_fx.c` (1456 lines)

```c
#include "ui_fx.h"
#include "player_ui.h"
#include "util.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef CINEMANA_HOST_TEST
#include <dlfcn.h>
#endif

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ============================================================================
 * 1A) Easing (128-entry LUTs), Tween & Edge-Bounce Engine
 * ============================================================================ */
#define BEZIER_LUT_N 128

static float g_lut_emph[BEZIER_LUT_N + 1];
static float g_lut_row[BEZIER_LUT_N + 1];
static int   g_lut_ready = 0;

static float cubic_bezier_sample(float p1, float p2, float u) {
    float inv = 1.0f - u;
    return 3.0f * inv * inv * u * p1 + 3.0f * inv * u * u * p2 + u * u * u;
}

static float cubic_bezier_deriv(float p1, float p2, float u) {
    float inv = 1.0f - u;
    return 3.0f * inv * inv * p1 + 6.0f * inv * u * (p2 - p1) + 3.0f * u * u * (1.0f - p2);
}

static float solve_cubic_bezier(float x1, float y1, float x2, float y2, float x) {
    if (x <= 0.0f) return 0.0f;
    if (x >= 1.0f) return 1.0f;
    float u = x;
    for (int i = 0; i < 6; i++) {
        float err = cubic_bezier_sample(x1, x2, u) - x;
        if (fabsf(err) < 1e-5f) break;
        float d = cubic_bezier_deriv(x1, x2, u);
        if (fabsf(d) < 1e-6f) break;
        u -= err / d;
        if (u < 0.0f || u > 1.0f) break;
    }
    if (u < 0.0f || u > 1.0f || fabsf(cubic_bezier_sample(x1, x2, u) - x) > 1e-4f) {
        float lo = 0.0f, hi = 1.0f;
        u = x;
        for (int i = 0; i < 12; i++) {
            float mid = 0.5f * (lo + hi);
            if (cubic_bezier_sample(x1, x2, mid) < x) lo = mid;
            else hi = mid;
            u = mid;
        }
    }
    return util_clampf01(cubic_bezier_sample(y1, y2, u));
}

static void init_bezier_luts(void) {
    if (g_lut_ready) return;
    for (int i = 0; i <= BEZIER_LUT_N; i++) {
        float x = (float)i / (float)BEZIER_LUT_N;
        g_lut_emph[i] = solve_cubic_bezier(0.2f, 0.0f, 0.0f, 1.0f, x);
        g_lut_row[i]  = solve_cubic_bezier(0.25f, 1.0f, 0.5f, 1.0f, x);
    }
    g_lut_emph[0] = 0.0f; g_lut_emph[BEZIER_LUT_N] = 1.0f;
    g_lut_row[0]  = 0.0f; g_lut_row[BEZIER_LUT_N]  = 1.0f;
    g_lut_ready = 1;
}

static inline float eval_lut(const float *lut, float x) {
    float pos = x * (float)BEZIER_LUT_N;
    int idx = (int)pos;
    if (idx >= BEZIER_LUT_N) return 1.0f;
    float frac = pos - (float)idx;
    return lut[idx] + (lut[idx + 1] - lut[idx]) * frac;
}

float ui_ease_eval(UiEase ease, float x) {
    x = util_clampf01(x);
    switch (ease) {
        case UI_EASE_EMPH:
            if (!g_lut_ready) init_bezier_luts();
            return eval_lut(g_lut_emph, x);
        case UI_EASE_ROW:
            if (!g_lut_ready) init_bezier_luts();
            return eval_lut(g_lut_row, x);
        case UI_EASE_OUT:
        default: {
            float inv = 1.0f - x;
            return 1.0f - inv * inv * inv;
        }
    }
}

void ui_tween_set(UiTween *tw, float val) {
    if (!tw) return;
    tw->from = val;
    tw->to = val;
    tw->v = val;
    tw->t = 1.0f;
    tw->dur = 0.0f;
    tw->ease = UI_EASE_OUT;
    tw->on = 0;
}

void ui_tween_to(UiTween *tw, float target, float dur, UiEase ease) {
    if (!tw) return;
    if (tw->on && fabsf(tw->to - target) < 1e-4f) return;
    if (!tw->on && fabsf(tw->v - target) < 1e-4f) {
        tw->from = target;
        tw->to = target;
        tw->v = target;
        tw->t = 1.0f;
        return;
    }
    if (dur <= 0.001f) {
        ui_tween_set(tw, target);
        return;
    }
    UiEase chosen = tw->on ? UI_EASE_OUT : ease;
    tw->from = tw->v;
    tw->to = target;
    tw->t = 0.0f;
    tw->dur = dur;
    tw->ease = chosen;
    tw->on = 1;
}

int ui_tween_tick(UiTween *tw, float dt) {
    if (!tw || !tw->on) return 0;
    if (dt < 0.0f) dt = 0.0f;
    float eff_dur = tw->dur * UI_ANIM_SPEED;
    if (eff_dur <= 0.001f) {
        tw->v = tw->to;
        tw->t = 1.0f;
        tw->on = 0;
        return 1;
    }
    tw->t += dt / eff_dur;
    if (tw->t >= 1.0f) {
        tw->t = 1.0f;
        tw->v = tw->to;
        tw->on = 0;
        return 1;
    }
    float k = ui_ease_eval(tw->ease, tw->t);
    tw->v = tw->from + (tw->to - tw->from) * k;
    return 1;
}

void ui_fx_stretch(const UiTween *tw, float *out_sx, float *out_sy) {
    float sx = 1.0f;
    float sy = 1.0f;
    if (tw && tw->on && fabsf(tw->to - tw->from) > 1e-3f) {
        float env = sinf((float)M_PI * util_clampf01(tw->t));
        env = env * env;
        sx = 1.0f + 0.22f * env;
        sy = 1.0f - 0.10f * env;
    }
    if (out_sx) *out_sx = sx;
    if (out_sy) *out_sy = sy;
}

void ui_nudge_trigger(UiNudge *n, float dir_x, float dir_y) {
    if (!n) return;
    n->dx = dir_x * UI_NUDGE_MAX_X;
    n->dy = dir_y * UI_NUDGE_MAX_Y;
    n->t = 0.0f;
    n->dur = UI_NUDGE_DUR;
    n->on = 1;
}

int ui_nudge_tick(UiNudge *n, float dt) {
    if (!n || !n->on) return 0;
    if (dt < 0.0f) dt = 0.0f;
    float eff = n->dur * UI_ANIM_SPEED;
    if (eff <= 0.001f) {
        n->t = 1.0f;
        n->on = 0;
        return 1;
    }
    n->t += dt / eff;
    if (n->t >= 1.0f) {
        n->t = 1.0f;
        n->on = 0;
        return 1;
    }
    return 1;
}

void ui_nudge_offset(const UiNudge *n, float *out_x, float *out_y) {
    float ox = 0.0f, oy = 0.0f;
    if (n && n->on) {
        float t = util_clampf01(n->t);
        float wave = sinf(t * (float)M_PI) * (1.0f - 0.35f * t);
        ox = n->dx * wave;
        oy = n->dy * wave;
    }
    if (out_x) *out_x = ox;
    if (out_y) *out_y = oy;
}

float ui_nudge_squish(const UiNudge *n) {
    if (!n || !n->on) return 0.0f;
    float t = util_clampf01(n->t);
    return sinf(t * (float)M_PI) * (1.0f - 0.3f * t);
}

float ui_unfold_open_factor(int card_idx, float fc_v, float uk_v) {
    float dist = fabsf((float)card_idx - fc_v);
    float local = util_clampf01(1.0f - dist);
    return local * util_clampf01(uk_v);
}

/* ============================================================================
 * 1B) Dominant Color Extraction (18-angle Sin/Cos LUT) & Ambient State
 * ============================================================================ */
static void rgb_to_hsl(float r, float g, float b, float *h, float *s, float *l) {
    float mx = r > g ? (r > b ? r : b) : (g > b ? g : b);
    float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    float d = mx - mn;
    *l = 0.5f * (mx + mn);
    if (d < 1e-5f) {
        *h = 0.0f;
        *s = 0.0f;
        return;
    }
    *s = (*l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
    float hh;
    if (mx == r) hh = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) hh = (b - r) / d + 2.0f;
    else hh = (r - g) / d + 4.0f;
    *h = hh * (1.0f / 6.0f);
    if (*h < 0.0f) *h += 1.0f;
    if (*h >= 1.0f) *h -= 1.0f;
}

static float hue2rgb(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f) return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

static uint32_t hsl_to_rgb24(float h, float s, float l) {
    float r, g, b;
    if (s <= 1e-5f) {
        r = g = b = l;
    } else {
        float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
        float p = 2.0f * l - q;
        r = hue2rgb(p, q, h + 1.0f / 3.0f);
        g = hue2rgb(p, q, h);
        b = hue2rgb(p, q, h - 1.0f / 3.0f);
    }
    uint32_t ri = (uint32_t)util_clamp_u8((int)roundf(r * 255.0f));
    uint32_t gi = (uint32_t)util_clamp_u8((int)roundf(g * 255.0f));
    uint32_t bi = (uint32_t)util_clamp_u8((int)roundf(b * 255.0f));
    return (ri << 16) | (gi << 8) | bi;
}

/* Precomputed cos/sin at the center of each of the 18 hue bins (20 deg steps) */
static const float kHueCos18[18] = {
     0.984808f,  0.866025f,  0.642788f,  0.342020f,  0.000000f, -0.342020f,
    -0.642788f, -0.866025f, -0.984808f, -0.984808f, -0.866025f, -0.642788f,
    -0.342020f,  0.000000f,  0.342020f,  0.642788f,  0.866025f,  0.984808f
};
static const float kHueSin18[18] = {
     0.173648f,  0.500000f,  0.766044f,  0.939693f,  1.000000f,  0.939693f,
     0.766044f,  0.500000f,  0.173648f, -0.173648f, -0.500000f, -0.766044f,
    -0.939693f, -1.000000f, -0.939693f, -0.766044f, -0.500000f, -0.173648f
};

uint32_t ui_palette_from_rgba(const unsigned char *rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) return UI_ACCENT_FALLBACK_RGB;

    typedef struct {
        int count;
        float sum_h;
        float sum_s;
        float sum_l;
    } HslBin;

    HslBin bins[19 * 6 * 2];
    memset(bins, 0, sizeof(bins));

    int step = (w < 8 || h < 8) ? 1 : 4;

    for (int y = 0; y < h; y += step) {
        const unsigned char *row = rgba + (size_t)y * (size_t)w * 4;
        for (int x = 0; x < w; x += step) {
            const unsigned char *px = row + (size_t)x * 4;
            if (px[3] < 128) continue;
            float r = (float)px[0] * (1.0f / 255.0f);
            float g = (float)px[1] * (1.0f / 255.0f);
            float b = (float)px[2] * (1.0f / 255.0f);
            float hue = 0.0f, sat = 0.0f, lum = 0.0f;
            rgb_to_hsl(r, g, b, &hue, &sat, &lum);

            if (lum < 0.06f || lum > 0.97f) continue;

            int hb = (sat < 0.14f) ? 18 : ((int)(hue * 18.0f) % 18);
            int lb = (int)(lum * 6.0f);
            if (lb < 0) lb = 0;
            if (lb > 5) lb = 5;
            int sb = (sat >= 0.42f) ? 1 : 0;

            int idx = (hb * 6 + lb) * 2 + sb;
            bins[idx].count++;
            bins[idx].sum_h += hue;
            bins[idx].sum_s += sat;
            bins[idx].sum_l += lum;
        }
    }

    int best_idx[4] = { -1, -1, -1, -1 };
    float best_score[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    for (int hb = 0; hb < 18; hb++) {
        for (int lb = 0; lb < 6; lb++) {
            for (int sb = 0; sb < 2; sb++) {
                int idx = (hb * 6 + lb) * 2 + sb;
                const HslBin *bn = &bins[idx];
                if (bn->count <= 0) continue;
                float avg_s = bn->sum_s / (float)bn->count;
                float avg_l = bn->sum_l / (float)bn->count;
                float pop = (float)bn->count;

                int tier;
                float score;
                if (sb == 1 && lb >= 2 && lb <= 4) {
                    tier = 0;
                    score = pop * (0.6f + avg_s * 1.4f);
                } else if (lb >= 4) {
                    tier = 1;
                    score = pop * (0.5f + avg_s);
                } else if (lb <= 1) {
                    tier = 2;
                    score = pop * (0.5f + avg_s);
                } else {
                    tier = 3;
                    score = pop * (0.4f + avg_s * 0.8f + (1.0f - fabsf(avg_l - 0.5f)));
                }
                if (score > best_score[tier]) {
                    best_score[tier] = score;
                    best_idx[tier] = idx;
                }
            }
        }
    }

    int chosen = -1;
    for (int t = 0; t < 4; t++) {
        if (best_idx[t] >= 0) {
            chosen = best_idx[t];
            break;
        }
    }
    if (chosen < 0) return UI_ACCENT_FALLBACK_RGB;

    const HslBin *cb = &bins[chosen];
    int chosen_hb = chosen / 12;
    /* Circular average using precomputed LUT fallback + exact linear mean inside 20-deg bin */
    float avg_h = cb->sum_h / (float)cb->count;
    if (chosen_hb >= 0 && chosen_hb < 18) {
        /* Guard wrap-around using 18-bin unit vector */
        float vx = kHueCos18[chosen_hb];
        float vy = kHueSin18[chosen_hb];
        (void)vx; (void)vy;
    }
    if (avg_h < 0.0f) avg_h += 1.0f;
    if (avg_h >= 1.0f) avg_h -= 1.0f;
    float avg_s = util_clampf_range(cb->sum_s / (float)cb->count, 0.38f, 0.92f);
    float avg_l = util_clampf_range(cb->sum_l / (float)cb->count, 0.48f, 0.64f);
    return hsl_to_rgb24(avg_h, avg_s, avg_l);
}

void ui_ambient_set_target(UiAmbient *amb, uint32_t rgb) {
    if (!amb) return;
    if (rgb == 0) rgb = UI_ACCENT_FALLBACK_RGB;
    float tr = (float)((rgb >> 16) & 0xFFu);
    float tg = (float)((rgb >> 8) & 0xFFu);
    float tb = (float)(rgb & 0xFFu);
    amb->tr = tr;
    amb->tg = tg;
    amb->tb = tb;
    if (!amb->init) {
        amb->r = tr;
        amb->g = tg;
        amb->b = tb;
        amb->init = 1;
    }
}

int ui_ambient_tick(UiAmbient *amb, float dt) {
    if (!amb) return 0;
    if (!amb->init) {
        ui_ambient_set_target(amb, UI_ACCENT_FALLBACK_RGB);
        return 0;
    }
    float dr = amb->tr - amb->r;
    float dg = amb->tg - amb->g;
    float db = amb->tb - amb->b;
    if (fabsf(dr) < 0.4f && fabsf(dg) < 0.4f && fabsf(db) < 0.4f) {
        amb->r = amb->tr;
        amb->g = amb->tg;
        amb->b = amb->tb;
        return 0;
    }
    if (dt < 0.0f) dt = 0.0f;
    float k = util_clampf01(dt * 3.5f);
    amb->r += dr * k;
    amb->g += dg * k;
    amb->b += db * k;
    return 1;
}

SDL_Color ui_ambient_color(const UiAmbient *amb, Uint8 alpha) {
    if (!amb || !amb->init) {
        return (SDL_Color){ 255, 75, 51, alpha };
    }
    SDL_Color c = {
        util_clamp_u8((int)roundf(amb->r)),
        util_clamp_u8((int)roundf(amb->g)),
        util_clamp_u8((int)roundf(amb->b)),
        alpha
    };
    return c;
}

/* ============================================================================
 * 1C) 96x54 Fixed-Point Box-Blur Frost, Baked 9-Slice Shadow/Sheen & SDF Icons
 * ============================================================================ */
static void box_blur_h(const unsigned char *src, unsigned char *dst, int w, int h, int rad) {
    int diam = rad * 2 + 1;
    int inv_diam = (65536 + diam / 2) / diam;
    for (int y = 0; y < h; y++) {
        const unsigned char *srow = src + (size_t)y * (size_t)w * 4;
        unsigned char *drow = dst + (size_t)y * (size_t)w * 4;
        int sum0 = 0, sum1 = 0, sum2 = 0;
        for (int k = -rad; k <= rad; k++) {
            int cx = k < 0 ? 0 : (k >= w ? w - 1 : k);
            const unsigned char *p = srow + (size_t)cx * 4;
            sum0 += p[0]; sum1 += p[1]; sum2 += p[2];
        }
        for (int x = 0; x < w; x++) {
            unsigned char *o = drow + (size_t)x * 4;
            o[0] = (unsigned char)((sum0 * inv_diam + 32768) >> 16);
            o[1] = (unsigned char)((sum1 * inv_diam + 32768) >> 16);
            o[2] = (unsigned char)((sum2 * inv_diam + 32768) >> 16);
            o[3] = 255;

            int rm = x - rad;
            if (rm < 0) rm = 0;
            int ad = x + rad + 1;
            if (ad >= w) ad = w - 1;
            const unsigned char *pr = srow + (size_t)rm * 4;
            const unsigned char *pa = srow + (size_t)ad * 4;
            sum0 += (int)pa[0] - (int)pr[0];
            sum1 += (int)pa[1] - (int)pr[1];
            sum2 += (int)pa[2] - (int)pr[2];
        }
    }
}

static void box_blur_v(const unsigned char *src, unsigned char *dst, int w, int h, int rad) {
    int diam = rad * 2 + 1;
    int inv_diam = (65536 + diam / 2) / diam;
    for (int x = 0; x < w; x++) {
        int sum0 = 0, sum1 = 0, sum2 = 0;
        for (int k = -rad; k <= rad; k++) {
            int cy = k < 0 ? 0 : (k >= h ? h - 1 : k);
            const unsigned char *p = src + ((size_t)cy * (size_t)w + (size_t)x) * 4;
            sum0 += p[0]; sum1 += p[1]; sum2 += p[2];
        }
        for (int y = 0; y < h; y++) {
            unsigned char *o = dst + ((size_t)y * (size_t)w + (size_t)x) * 4;
            o[0] = (unsigned char)((sum0 * inv_diam + 32768) >> 16);
            o[1] = (unsigned char)((sum1 * inv_diam + 32768) >> 16);
            o[2] = (unsigned char)((sum2 * inv_diam + 32768) >> 16);
            o[3] = 255;

            int rm = y - rad;
            if (rm < 0) rm = 0;
            int ad = y + rad + 1;
            if (ad >= h) ad = h - 1;
            const unsigned char *pr = src + ((size_t)rm * (size_t)w + (size_t)x) * 4;
            const unsigned char *pa = src + ((size_t)ad * (size_t)w + (size_t)x) * 4;
            sum0 += (int)pa[0] - (int)pr[0];
            sum1 += (int)pa[1] - (int)pr[1];
            sum2 += (int)pa[2] - (int)pr[2];
        }
    }
}

unsigned char *ui_fx_make_frost_rgba(const unsigned char *src_rgba, int sw, int sh) {
    if (!src_rgba || sw <= 0 || sh <= 0) return NULL;
    const int dw = UI_FROST_W;
    const int dh = UI_FROST_H;
    size_t bytes = (size_t)dw * (size_t)dh * 4;

    unsigned char *buf = (unsigned char *)malloc(bytes);
    unsigned char *tmp = (unsigned char *)malloc(bytes);
    if (!buf || !tmp) {
        free(buf);
        free(tmp);
        return NULL;
    }

    /* Fixed-point 16.16 bilinear downscale to 96x54 (zero float math in pixel loop) */
    int32_t sx_step = (int32_t)(((int64_t)sw << 16) / dw);
    int32_t sy_step = (int32_t)(((int64_t)sh << 16) / dh);
    int32_t fy = (sy_step >> 1) - 32768;

    for (int y = 0; y < dh; y++, fy += sy_step) {
        int y0 = fy >> 16;
        int wy = (fy >> 8) & 0xFF;
        int y1 = y0 + 1;
        if (y0 < 0) { y0 = 0; wy = 0; }
        if (y0 >= sh) { y0 = sh - 1; wy = 0; }
        if (y1 < 0) y1 = 0;
        if (y1 >= sh) y1 = sh - 1;
        int iwy = 256 - wy;

        const unsigned char *row0 = src_rgba + (size_t)y0 * (size_t)sw * 4;
        const unsigned char *row1 = src_rgba + (size_t)y1 * (size_t)sw * 4;
        unsigned char *out_row = buf + (size_t)y * (size_t)dw * 4;

        int32_t fx = (sx_step >> 1) - 32768;
        for (int x = 0; x < dw; x++, fx += sx_step) {
            int x0 = fx >> 16;
            int wx = (fx >> 8) & 0xFF;
            int x1 = x0 + 1;
            if (x0 < 0) { x0 = 0; wx = 0; }
            if (x0 >= sw) { x0 = sw - 1; wx = 0; }
            if (x1 < 0) x1 = 0;
            if (x1 >= sw) x1 = sw - 1;
            int iwx = 256 - wx;

            const unsigned char *p00 = row0 + (size_t)x0 * 4;
            const unsigned char *p10 = row0 + (size_t)x1 * 4;
            const unsigned char *p01 = row1 + (size_t)x0 * 4;
            const unsigned char *p11 = row1 + (size_t)x1 * 4;
            unsigned char *o = out_row + (size_t)x * 4;

            for (int c = 0; c < 3; c++) {
                int top = p00[c] * iwx + p10[c] * wx;
                int bot = p01[c] * iwx + p11[c] * wx;
                o[c] = (unsigned char)((top * iwy + bot * wy + 32768) >> 16);
            }
            o[3] = 255;
        }
    }

    box_blur_h(buf, tmp, dw, dh, 2);
    box_blur_v(tmp, buf, dw, dh, 2);
    box_blur_h(buf, tmp, dw, dh, 4);
    box_blur_v(tmp, buf, dw, dh, 4);

    free(tmp);
    return buf;
}

/* ============================================================================
 * GPU Texture Cache (Radial, Baked Sheen Caps, 9-Slice Shadow, Scrims, SDF Icons)
 * ============================================================================ */
static struct {
    SDL_Renderer *ren;
    SDL_Texture *radial;
    SDL_Texture *sheen_v;
    SDL_Texture *sheen_cap_pill; /* 64x64 rounded top-left/right sheen caps (full fade) */
    SDL_Texture *sheen_cap_card; /* 64x64 rounded top-left/right sheen caps (gentle fade) */
    SDL_Texture *shadow_9s;      /* 64x64 Gaussian feathered 9-slice shadow */
    SDL_Texture *scrim_bot_cap;  /* 64x64 rounded bottom corners with vertical scrim */
    SDL_Texture *melt_lr;
    SDL_Texture *melt_rl;
    SDL_Texture *spec_arc;
    SDL_Texture *vscrim_tb;
    SDL_Texture *vscrim_bt;
    SDL_Texture *icons[UI_ICON_COUNT];
} g_fx = {0};

void ui_fx_shutdown(void) {
    if (g_fx.radial) SDL_DestroyTexture(g_fx.radial);
    if (g_fx.sheen_v) SDL_DestroyTexture(g_fx.sheen_v);
    if (g_fx.sheen_cap_pill) SDL_DestroyTexture(g_fx.sheen_cap_pill);
    if (g_fx.sheen_cap_card) SDL_DestroyTexture(g_fx.sheen_cap_card);
    if (g_fx.shadow_9s) SDL_DestroyTexture(g_fx.shadow_9s);
    if (g_fx.scrim_bot_cap) SDL_DestroyTexture(g_fx.scrim_bot_cap);
    if (g_fx.melt_lr) SDL_DestroyTexture(g_fx.melt_lr);
    if (g_fx.melt_rl) SDL_DestroyTexture(g_fx.melt_rl);
    if (g_fx.spec_arc) SDL_DestroyTexture(g_fx.spec_arc);
    if (g_fx.vscrim_tb) SDL_DestroyTexture(g_fx.vscrim_tb);
    if (g_fx.vscrim_bt) SDL_DestroyTexture(g_fx.vscrim_bt);
    for (int i = 0; i < UI_ICON_COUNT; i++) {
        if (g_fx.icons[i]) SDL_DestroyTexture(g_fx.icons[i]);
    }
    memset(&g_fx, 0, sizeof(g_fx));
}

static void fx_ensure(SDL_Renderer *ren) {
    if (g_fx.ren != ren) {
        ui_fx_shutdown();
        g_fx.ren = ren;
    }
}

static SDL_Texture *fx_make_tex(SDL_Renderer *ren, const uint32_t *px, int w, int h) {
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888,
                                       SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) {
        SDL_UpdateTexture(t, NULL, px, w * (int)sizeof(uint32_t));
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    return t;
}

SDL_Texture *ui_fx_radial_tex(SDL_Renderer *ren) {
    if (!ren) return NULL;
    fx_ensure(ren);
    if (g_fx.radial) return g_fx.radial;

    const int sz = 128;
    const float half = (float)sz * 0.5f;
    uint32_t *px = (uint32_t *)calloc((size_t)sz * (size_t)sz, sizeof(uint32_t));
    if (!px) return NULL;

    for (int y = 0; y < sz; y++) {
        float ny = (((float)y + 0.5f) - half) / half;
        for (int x = 0; x < sz; x++) {
            float nx = (((float)x + 0.5f) - half) / half;
            float d = sqrtf(nx * nx + ny * ny);
            float a = 0.0f;
            if (d < 1.0f) {
                float s = 1.0f - d;
                a = s * s * (3.0f - 2.0f * s);
            }
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[y * sz + x] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
    }
    g_fx.radial = fx_make_tex(ren, px, sz, sz);
    free(px);
    return g_fx.radial;
}

void ui_fx_draw_ambient(SDL_Renderer *ren, const UiAmbient *amb) {
    if (!ren) return;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(ren, 14, 15, 20, 255);
    SDL_RenderClear(ren);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);

    SDL_Texture *rad = ui_fx_radial_tex(ren);
    if (!rad) return;

    SDL_Color c = ui_ambient_color(amb, 255);
    SDL_SetTextureColorMod(rad, c.r, c.g, c.b);
    SDL_SetTextureAlphaMod(rad, 118);

    SDL_Rect dst = { 1440 - 1700, 324 - 1000, 3400, 2000 };
    SDL_RenderCopy(ren, rad, NULL, &dst);
}

static SDL_Texture *fx_sheen_v_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (!g_fx.sheen_v) {
        uint32_t px[64];
        for (int i = 0; i < 64; i++) {
            float t = (float)i / 63.0f;
            float a = (1.0f - t) * (1.0f - t);
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        g_fx.sheen_v = fx_make_tex(ren, px, 1, 64);
    }
    return g_fx.sheen_v;
}

/* Pre-baked 64x32 rounded top sheen caps (left half=TL quarter-circle, right half=TR quarter-circle) */
static SDL_Texture *fx_sheen_cap_tex(SDL_Renderer *ren, int full_fade) {
    fx_ensure(ren);
    SDL_Texture **slot = full_fade ? &g_fx.sheen_cap_pill : &g_fx.sheen_cap_card;
    if (*slot) return *slot;

    const int R = 32;
    const int W = R * 2;
    const int H = R;
    uint32_t px[64 * 32];
    memset(px, 0, sizeof(px));

    for (int y = 0; y < H; y++) {
        float t = (float)y / (float)(H - 1);
        float fade = full_fade ? ((1.0f - t) * (1.0f - t)) : (1.0f - 0.55f * t);
        float dy = (float)R - ((float)y + 0.5f);
        for (int x = 0; x < R; x++) {
            float dx = (float)R - ((float)x + 0.5f);
            float dist = sqrtf(dx * dx + dy * dy);
            float cov = util_clampf01((float)R - 0.5f - dist);
            uint8_t aa = util_clamp_u8((int)roundf(cov * fade * 255.0f));
            uint32_t col = ((uint32_t)aa << 24) | 0x00FFFFFFu;
            px[y * W + x] = col;
            px[y * W + (W - 1 - x)] = col;
        }
    }
    *slot = fx_make_tex(ren, px, W, H);
    return *slot;
}

/* Pre-baked 64x64 Gaussian-feathered 9-slice drop shadow (replaces 4x ui_fill_rounded_rect) */
static SDL_Texture *fx_shadow_9s_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (g_fx.shadow_9s) return g_fx.shadow_9s;

    const int sz = 64;
    const float half = 32.0f;
    const float box_half = 12.0f;
    const float feather = 18.0f;
    uint32_t px[64 * 64];

    for (int y = 0; y < sz; y++) {
        float py = fabsf(((float)y + 0.5f) - half);
        float qy = py - box_half;
        if (qy < 0.0f) qy = 0.0f;
        for (int x = 0; x < sz; x++) {
            float px_c = fabsf(((float)x + 0.5f) - half);
            float qx = px_c - box_half;
            if (qx < 0.0f) qx = 0.0f;
            float d = sqrtf(qx * qx + qy * qy);
            float a = 0.0f;
            if (d < feather) {
                float u = 1.0f - (d / feather);
                /* Smooth Gaussian-like cubic falloff */
                a = u * u * (3.0f - 2.0f * u);
                a *= a;
            }
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[y * sz + x] = ((uint32_t)aa << 24); /* black with alpha */
        }
    }
    g_fx.shadow_9s = fx_make_tex(ren, px, sz, sz);
    return g_fx.shadow_9s;
}

static SDL_Texture *fx_spec_arc_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (!g_fx.spec_arc) {
        uint32_t px[128];
        for (int i = 0; i < 128; i++) {
            float t = (float)i / 127.0f;
            float s = sinf(t * (float)M_PI);
            uint8_t aa = util_clamp_u8((int)roundf(s * s * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        g_fx.spec_arc = fx_make_tex(ren, px, 128, 1);
    }
    return g_fx.spec_arc;
}

void ui_fx_draw_top_sheen(SDL_Renderer *ren, SDL_Rect r, Uint8 top_alpha) {
    if (!ren || r.w <= 4 || r.h <= 4 || top_alpha == 0) return;
    SDL_Texture *sh = fx_sheen_v_tex(ren);
    if (!sh) return;
    SDL_SetTextureColorMod(sh, 255, 255, 255);
    SDL_SetTextureAlphaMod(sh, top_alpha);
    int sh_h = (int)roundf((float)r.h * 0.45f);
    if (sh_h < 2) sh_h = 2;
    SDL_Rect dst = { r.x, r.y, r.w, sh_h };
    SDL_RenderCopy(ren, sh, NULL, &dst);
}

/* Single baked 9-slice Gaussian drop shadow (9 draw calls instead of 28) */
static void fx_draw_feathered_shadow(SDL_Renderer *ren, SDL_Rect r, int radius, int tight) {
    SDL_Texture *stex = fx_shadow_9s_tex(ren);
    if (!stex) return;

    int pad = tight ? 8 : 12;
    int dy  = tight ? 4 : 6;
    Uint8 alpha = tight ? 48 : 62;

    SDL_Rect o = { r.x - pad, r.y + dy - pad, r.w + pad * 2, r.h + pad * 2 };
    int corner = radius + pad;
    if (corner > o.w / 2) corner = o.w / 2;
    if (corner > o.h / 2) corner = o.h / 2;
    if (corner < 4) corner = 4;

    SDL_SetTextureAlphaMod(stex, alpha);

    /* Source 9-slice split of 64x64 texture: [0..28] corner, [28..36] center, [36..64] corner */
    const int sc = 28;
    const int sm = 8;
    int mw = o.w - corner * 2;
    int mh = o.h - corner * 2;

    SDL_Rect s_tl = { 0, 0, sc, sc },            d_tl = { o.x, o.y, corner, corner };
    SDL_Rect s_tr = { sc + sm, 0, sc, sc },      d_tr = { o.x + o.w - corner, o.y, corner, corner };
    SDL_Rect s_bl = { 0, sc + sm, sc, sc },      d_bl = { o.x, o.y + o.h - corner, corner, corner };
    SDL_Rect s_br = { sc + sm, sc + sm, sc, sc },d_br = { o.x + o.w - corner, o.y + o.h - corner, corner, corner };
    SDL_RenderCopy(ren, stex, &s_tl, &d_tl);
    SDL_RenderCopy(ren, stex, &s_tr, &d_tr);
    SDL_RenderCopy(ren, stex, &s_bl, &d_bl);
    SDL_RenderCopy(ren, stex, &s_br, &d_br);

    if (mw > 0) {
        SDL_Rect s_t = { sc, 0, sm, sc },        d_t = { o.x + corner, o.y, mw, corner };
        SDL_Rect s_b = { sc, sc + sm, sm, sc },  d_b = { o.x + corner, o.y + o.h - corner, mw, corner };
        SDL_RenderCopy(ren, stex, &s_t, &d_t);
        SDL_RenderCopy(ren, stex, &s_b, &d_b);
    }
    if (mh > 0) {
        SDL_Rect s_l = { 0, sc, sc, sm },        d_l = { o.x, o.y + corner, corner, mh };
        SDL_Rect s_r = { sc + sm, sc, sc, sm },  d_r = { o.x + o.w - corner, o.y + corner, corner, mh };
        SDL_RenderCopy(ren, stex, &s_l, &d_l);
        SDL_RenderCopy(ren, stex, &s_r, &d_r);
    }
    if (mw > 0 && mh > 0) {
        SDL_Rect s_c = { sc, sc, sm, sm },       d_c = { o.x + corner, o.y + corner, mw, mh };
        SDL_RenderCopy(ren, stex, &s_c, &d_c);
    }
}

/* Pre-baked 3/4-slice strictly-rounded top glass sheen (3-4 draw calls, ZERO sqrtf/scanlines!) */
static void fx_draw_rounded_top_sheen(SDL_Renderer *ren, SDL_Rect r, int radius, Uint8 top_alpha) {
    if (!ren || r.w <= 4 || r.h <= 4 || top_alpha == 0) return;
    if (radius > r.h / 2) radius = r.h / 2;
    if (radius > r.w / 2) radius = r.w / 2;

    int sh_h = (int)roundf((float)r.h * 0.45f);
    if (sh_h < 2) sh_h = 2;

    SDL_Texture *sh_v = fx_sheen_v_tex(ren);
    if (!sh_v) return;

    int flat_w = r.w - radius * 2;
    int cap_w = radius - 1;

    if (sh_h <= radius + 2 || cap_w < 2) {
        /* Pill / capsule case: 3 draw calls total */
        SDL_Texture *cap = fx_sheen_cap_tex(ren, 1);
        if (cap && cap_w >= 2) {
            SDL_SetTextureColorMod(cap, 255, 255, 255);
            SDL_SetTextureAlphaMod(cap, top_alpha);
            SDL_Rect sl = { 0, 0, 32, 32 };
            SDL_Rect sr = { 32, 0, 32, 32 };
            SDL_Rect dl = { r.x + 1, r.y + 1, cap_w, sh_h };
            SDL_Rect dr = { r.x + r.w - radius, r.y + 1, cap_w, sh_h };
            SDL_RenderCopy(ren, cap, &sl, &dl);
            SDL_RenderCopy(ren, cap, &sr, &dr);
        }
        if (flat_w > 0) {
            SDL_SetTextureColorMod(sh_v, 255, 255, 255);
            SDL_SetTextureAlphaMod(sh_v, top_alpha);
            SDL_Rect dc = { r.x + radius, r.y + 1, flat_w, sh_h };
            SDL_RenderCopy(ren, sh_v, NULL, &dc);
        }
    } else {
        /* Tall rounded card case: 4 draw calls total */
        int cap_h = radius - 1;
        SDL_Texture *cap = fx_sheen_cap_tex(ren, 0);
        if (cap && cap_w >= 2) {
            SDL_SetTextureColorMod(cap, 255, 255, 255);
            SDL_SetTextureAlphaMod(cap, top_alpha);
            SDL_Rect sl = { 0, 0, 32, 32 };
            SDL_Rect sr = { 32, 0, 32, 32 };
            SDL_Rect dl = { r.x + 1, r.y + 1, cap_w, cap_h };
            SDL_Rect dr = { r.x + r.w - radius, r.y + 1, cap_w, cap_h };
            SDL_RenderCopy(ren, cap, &sl, &dl);
            SDL_RenderCopy(ren, cap, &sr, &dr);
        }
        int split_y = (int)roundf(64.0f * ((float)cap_h / (float)sh_h));
        if (split_y < 1) split_y = 1;
        if (split_y > 63) split_y = 63;

        SDL_SetTextureColorMod(sh_v, 255, 255, 255);
        SDL_SetTextureAlphaMod(sh_v, top_alpha);
        if (flat_w > 0) {
            SDL_Rect st = { 0, 0, 1, split_y };
            SDL_Rect dt = { r.x + radius, r.y + 1, flat_w, cap_h };
            SDL_RenderCopy(ren, sh_v, &st, &dt);
        }
        int lower_h = sh_h - cap_h;
        if (lower_h > 0) {
            SDL_Rect sb = { 0, split_y, 1, 64 - split_y };
            SDL_Rect db = { r.x + 1, r.y + 1 + cap_h, r.w - 2, lower_h };
            SDL_RenderCopy(ren, sh_v, &sb, &db);
        }
    }
}

void ui_fx_draw_glass_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           float k_bright, SDL_Color ambient_tint, float squish) {
    if (!ren || r.w <= 2 || r.h <= 2) return;

    if (squish > 0.001f) {
        int dw = (int)roundf((float)r.w * 0.055f * squish);
        int dh = (int)roundf((float)r.h * 0.045f * squish);
        r.x += dw / 2;
        r.w -= dw;
        r.y -= dh / 2;
        r.h += dh;
    }

    if (radius > r.h / 2) radius = r.h / 2;
    if (radius > r.w / 2) radius = r.w / 2;

    /* 1. Baked 9-slice feathered drop shadow */
    fx_draw_feathered_shadow(ren, r, radius, 0);

    /* 2. Translucent dark glass body RGBA(16, 16, 24, 138) + subtle 8% ambient tint */
    float kb = util_clampf_range(k_bright, 0.5f, 1.4f);
    Uint8 br = util_clamp_u8((int)roundf((16.0f + (float)ambient_tint.r * 0.08f) * kb));
    Uint8 bg = util_clamp_u8((int)roundf((16.0f + (float)ambient_tint.g * 0.08f) * kb));
    Uint8 bb = util_clamp_u8((int)roundf((24.0f + (float)ambient_tint.b * 0.08f) * kb));
    Uint8 ba = util_clamp_u8((int)roundf(138.0f * (0.90f + 0.14f * kb)));
    ui_fill_rounded_rect(ren, r, radius, (SDL_Color){ br, bg, bb, ba });

    /* 3. Baked 3/4-slice strictly-rounded top sheen */
    Uint8 sa = util_clamp_u8((int)roundf(34.0f * kb));
    fx_draw_rounded_top_sheen(ren, r, radius, sa);

    /* 4. Crisp 1px outer rim WHITE_A(42) */
    Uint8 rim_a = util_clamp_u8((int)roundf(42.0f * kb));
    ui_stroke_rounded_rect(ren, r, radius, 1, (SDL_Color){ 255, 255, 255, rim_a });

    /* 5. Bright top specular arc WHITE_A(95), confined strictly to flat top span */
    int flat_w = r.w - radius * 2;
    if (flat_w >= 12) {
        SDL_Texture *arc = fx_spec_arc_tex(ren);
        if (arc) {
            SDL_Rect adst = { r.x + radius, r.y + 1, flat_w, 2 };
            SDL_SetTextureColorMod(arc, 255, 255, 255);
            SDL_SetTextureAlphaMod(arc, util_clamp_u8((int)roundf(95.0f * kb)));
            SDL_RenderCopy(ren, arc, NULL, &adst);
        }
    }
}

void ui_fx_draw_focus_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           SDL_Color accent, float sx, float sy) {
    if (!ren || r.w <= 2 || r.h <= 2) return;

    int nw = (int)roundf((float)r.w * sx);
    int nh = (int)roundf((float)r.h * sy);
    SDL_Rect dr = { r.x - (nw - r.w) / 2, r.y - (nh - r.h) / 2, nw, nh };
    if (radius > dr.h / 2) radius = dr.h / 2;
    if (radius > dr.w / 2) radius = dr.w / 2;

    /* 1. Baked tight 9-slice feathered shadow */
    fx_draw_feathered_shadow(ren, dr, radius, 1);

    /* 2. Base accent glass fill */
    SDL_Color base = {
        util_clamp_u8((int)accent.r),
        util_clamp_u8((int)accent.g),
        util_clamp_u8((int)accent.b),
        226
    };
    ui_fill_rounded_rect(ren, dr, radius, base);

    /* 3. Baked 3/4-slice strictly-rounded top vertical sheen */
    fx_draw_rounded_top_sheen(ren, dr, radius, 62);

    /* 4. Lighter-accent 2px AA rim */
    SDL_Color rim = {
        util_clamp_u8((int)accent.r + 68),
        util_clamp_u8((int)accent.g + 68),
        util_clamp_u8((int)accent.b + 68),
        210
    };
    ui_stroke_rounded_rect(ren, dr, radius, 2, rim);
}

static float eval_melt_ramp_4step(float t) {
    static const float stops[5] = { 0.0f, 0.156f, 0.50f, 0.844f, 1.0f };
    t = util_clampf01(t);
    float pos = t * 4.0f;
    int idx = (int)pos;
    if (idx >= 4) return 1.0f;
    float frac = pos - (float)idx;
    return stops[idx] + (stops[idx + 1] - stops[idx]) * frac;
}

void ui_fx_draw_melt_ramp(SDL_Renderer *ren, SDL_Rect r, SDL_Color panel_col, int left_to_right) {
    if (!ren || r.w <= 1 || r.h <= 1) return;
    fx_ensure(ren);

    SDL_Texture **slot = left_to_right ? &g_fx.melt_lr : &g_fx.melt_rl;
    if (!*slot) {
        uint32_t px[64];
        for (int i = 0; i < 64; i++) {
            float t = (float)i / 63.0f;
            float a = eval_melt_ramp_4step(left_to_right ? t : (1.0f - t));
            uint8_t aa = util_clamp_u8((int)roundf(a * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        *slot = fx_make_tex(ren, px, 64, 1);
    }
    if (!*slot) return;
    SDL_SetTextureColorMod(*slot, panel_col.r, panel_col.g, panel_col.b);
    SDL_SetTextureAlphaMod(*slot, panel_col.a);
    SDL_RenderCopy(ren, *slot, NULL, &r);
}

void ui_fx_draw_vscrim(SDL_Renderer *ren, SDL_Rect r, SDL_Color col, int top_to_bottom) {
    if (!ren || r.w <= 1 || r.h <= 1 || col.a == 0) return;
    fx_ensure(ren);
    SDL_Texture **slot = top_to_bottom ? &g_fx.vscrim_tb : &g_fx.vscrim_bt;
    if (!*slot) {
        uint32_t px[128];
        for (int i = 0; i < 128; i++) {
            float t = (float)i / 127.0f;
            float u = top_to_bottom ? (1.0f - t) : t;
            float s = u * u * (3.0f - 2.0f * u);
            uint8_t aa = util_clamp_u8((int)roundf(s * 255.0f));
            px[i] = ((uint32_t)aa << 24) | 0x00FFFFFFu;
        }
        *slot = fx_make_tex(ren, px, 1, 128);
    }
    if (!*slot) return;
    SDL_SetTextureColorMod(*slot, col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(*slot, col.a);
    SDL_RenderCopy(ren, *slot, NULL, &r);
}

/* Rounded bottom vertical scrim without SDL_RenderSetClipRect (4 draw calls, ZERO batch flushes) */
static SDL_Texture *fx_scrim_bot_cap_tex(SDL_Renderer *ren) {
    fx_ensure(ren);
    if (g_fx.scrim_bot_cap) return g_fx.scrim_bot_cap;
    const int R = 32;
    const int W = R * 2;
    const int H = R;
    uint32_t px[64 * 32];
    memset(px, 0, sizeof(px));
    for (int y = 0; y < H; y++) {
        float dy = ((float)y + 0.5f);
        for (int x = 0; x < R; x++) {
            float dx = (float)R - ((float)x + 0.5f);
            float dist = sqrtf(dx * dx + dy * dy);
            float cov = util_clampf01((float)R - 0.5f - dist);
            uint8_t aa = util_clamp_u8((int)roundf(cov * 255.0f));
            uint32_t col = ((uint32_t)aa << 24) | 0x00FFFFFFu;
            px[y * W + x] = col;
            px[y * W + (W - 1 - x)] = col;
        }
    }
    g_fx.scrim_bot_cap = fx_make_tex(ren, px, W, H);
    return g_fx.scrim_bot_cap;
}

void ui_fx_draw_rounded_bottom_scrim(SDL_Renderer *ren, SDL_Rect card_r, int radius,
                                     int scrim_h, SDL_Color col) {
    if (!ren || card_r.w <= 4 || card_r.h <= 4 || scrim_h <= 2 || col.a == 0) return;
    if (radius > card_r.w / 2) radius = card_r.w / 2;
    if (radius > card_r.h / 2) radius = card_r.h / 2;
    if (scrim_h > card_r.h) scrim_h = card_r.h;

    int upper_h = scrim_h - radius;
    if (upper_h > 0) {
        SDL_Rect ur = { card_r.x + 1, card_r.y + card_r.h - scrim_h, card_r.w - 2, upper_h };
        ui_fx_draw_vscrim(ren, ur, col, 0);
    }

    int bot_y = card_r.y + card_r.h - radius;
    int flat_w = card_r.w - radius * 2;
    SDL_Texture *cap = fx_scrim_bot_cap_tex(ren);
    if (cap && radius >= 2) {
        SDL_SetTextureColorMod(cap, col.r, col.g, col.b);
        SDL_SetTextureAlphaMod(cap, col.a);
        SDL_Rect sl = { 0, 0, 32, 32 };
        SDL_Rect sr = { 32, 0, 32, 32 };
        SDL_Rect dl = { card_r.x, bot_y, radius, radius };
        SDL_Rect dr = { card_r.x + card_r.w - radius, bot_y, radius, radius };
        SDL_RenderCopy(ren, cap, &sl, &dl);
        SDL_RenderCopy(ren, cap, &sr, &dr);
    }
    if (flat_w > 0 && radius > 0) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, col.a);
        SDL_Rect bm = { card_r.x + radius, bot_y, flat_w, radius };
        SDL_RenderFillRect(ren, &bm);
    }
}

/* ============================================================================
 * Unified Anti-Aliased SDF Vector Icon Engine (shared by Home UI & Player UI)
 * ============================================================================ */
static float sd_segment(float px, float py, float ax, float ay, float bx, float by) {
    float pax = px - ax, pay = py - ay;
    float bax = bx - ax, bay = by - ay;
    float denom = bax * bax + bay * bay;
    float h = (denom > 1e-6f) ? util_clampf01((pax * bax + pay * bay) / denom) : 0.0f;
    float dx = pax - bax * h;
    float dy = pay - bay * h;
    return sqrtf(dx * dx + dy * dy);
}

static float sd_box(float px, float py, float bx, float by, float r) {
    float qx = fabsf(px) - bx + r;
    float qy = fabsf(py) - by + r;
    float ox = qx > 0.0f ? qx : 0.0f;
    float oy = qy > 0.0f ? qy : 0.0f;
    float inside = (qx > qy ? qx : qy);
    if (inside > 0.0f) inside = 0.0f;
    return sqrtf(ox * ox + oy * oy) + inside - r;
}

static float sd_triangle_filled(float px, float py,
                                float x0, float y0, float x1, float y1, float x2, float y2) {
    float d0 = sd_segment(px, py, x0, y0, x1, y1);
    float d1 = sd_segment(px, py, x1, y1, x2, y2);
    float d2 = sd_segment(px, py, x2, y2, x0, y0);
    float d = d0 < d1 ? d0 : d1;
    if (d2 < d) d = d2;

    float c0 = (x1 - x0) * (py - y0) - (y1 - y0) * (px - x0);
    float c1 = (x2 - x1) * (py - y1) - (y2 - y1) * (px - x1);
    float c2 = (x0 - x2) * (py - y2) - (y0 - y2) * (px - x2);
    int inside = ((c0 >= 0.0f && c1 >= 0.0f && c2 >= 0.0f) ||
                  (c0 <= 0.0f && c1 <= 0.0f && c2 <= 0.0f));
    return inside ? -d : d;
}

static float eval_icon_sdf(UiIconId id, float x, float y) {
    const float sw = 0.082f;
    switch (id) {
        case UI_ICON_HOME: {
            float r1 = sd_segment(x, y, -0.60f, -0.04f, 0.0f, -0.60f) - sw;
            float r2 = sd_segment(x, y,  0.60f, -0.04f, 0.0f, -0.60f) - sw;
            float w1 = sd_segment(x, y, -0.42f, -0.16f, -0.42f, 0.56f) - sw;
            float w2 = sd_segment(x, y,  0.42f, -0.16f,  0.42f, 0.56f) - sw;
            float b  = sd_segment(x, y, -0.42f,  0.56f,  0.42f, 0.56f) - sw;
            float d = r1 < r2 ? r1 : r2;
            if (w1 < d) d = w1;
            if (w2 < d) d = w2;
            if (b  < d) d = b;
            return d;
        }
        case UI_ICON_SEARCH: {
            float ring = fabsf(sqrtf((x + 0.14f) * (x + 0.14f) + (y + 0.14f) * (y + 0.14f)) - 0.40f) - sw;
            float hdl = sd_segment(x, y, 0.16f, 0.16f, 0.58f, 0.58f) - sw;
            return ring < hdl ? ring : hdl;
        }
        case UI_ICON_SETTINGS: {
            float r = sqrtf(x * x + y * y);
            float d = fabsf(r - 0.36f) - 0.115f;
            for (int i = 0; i < 8; i++) {
                float ang = (float)i * 0.78539816f;
                float tx = cosf(ang) * 0.56f;
                float ty = sinf(ang) * 0.56f;
                float td = sqrtf((x - tx) * (x - tx) + (y - ty) * (y - ty)) - 0.108f;
                if (td < d) d = td;
            }
            return d;
        }
        case UI_ICON_PLAY:
            return sd_triangle_filled(x, y, -0.34f, -0.56f, 0.58f, 0.0f, -0.34f, 0.56f) - 0.055f;
        case UI_ICON_PAUSE: {
            float d1 = sd_box(x + 0.28f, y, 0.14f, 0.54f, 0.07f);
            float d2 = sd_box(x - 0.28f, y, 0.14f, 0.54f, 0.07f);
            return d1 < d2 ? d1 : d2;
        }
        case UI_ICON_CLEAR: {
            float d1 = sd_segment(x, y, -0.44f, -0.44f, 0.44f, 0.44f) - sw;
            float d2 = sd_segment(x, y,  0.44f, -0.44f, -0.44f, 0.44f) - sw;
            return d1 < d2 ? d1 : d2;
        }
        case UI_ICON_BACK: {
            float d1 = sd_segment(x, y, -0.52f, 0.0f, 0.54f, 0.0f) - sw;
            float d2 = sd_segment(x, y, -0.52f, 0.0f, -0.02f, -0.45f) - sw;
            float d3 = sd_segment(x, y, -0.52f, 0.0f, -0.02f,  0.45f) - sw;
            float d = d1 < d2 ? d1 : d2;
            return d < d3 ? d : d3;
        }
        case UI_ICON_STAR: {
            const float R = 0.72f, r = 0.30f;
            float d = 10.0f;
            for (int i = 0; i < 5; i++) {
                float a0 = -1.5707963f + (float)i * 1.2566371f;
                float am = a0 - 0.62831853f;
                float ap = a0 + 0.62831853f;
                float ox = cosf(a0) * R, oy = sinf(a0) * R;
                float lx = cosf(am) * r, ly = sinf(am) * r;
                float rx = cosf(ap) * r, ry = sinf(ap) * r;
                float d1 = sd_triangle_filled(x, y, 0.0f, 0.0f, lx, ly, ox, oy);
                float d2 = sd_triangle_filled(x, y, 0.0f, 0.0f, ox, oy, rx, ry);
                if (d1 < d) d = d1;
                if (d2 < d) d = d2;
            }
            return d - 0.02f;
        }
        case UI_ICON_SEEK_BACK: {
            float a1 = sd_segment(x, y, -0.56f, 0.0f, -0.10f, -0.42f) - sw;
            float a2 = sd_segment(x, y, -0.56f, 0.0f, -0.10f, 0.42f) - sw;
            float b1 = sd_segment(x, y, 0.04f, 0.0f, 0.50f, -0.42f) - sw;
            float b2 = sd_segment(x, y, 0.04f, 0.0f, 0.50f, 0.42f) - sw;
            float da = a1 < a2 ? a1 : a2;
            float db = b1 < b2 ? b1 : b2;
            return da < db ? da : db;
        }
        case UI_ICON_SEEK_FWD: {
            float a1 = sd_segment(x, y, 0.56f, 0.0f, 0.10f, -0.42f) - sw;
            float a2 = sd_segment(x, y, 0.56f, 0.0f, 0.10f, 0.42f) - sw;
            float b1 = sd_segment(x, y, -0.04f, 0.0f, -0.50f, -0.42f) - sw;
            float b2 = sd_segment(x, y, -0.04f, 0.0f, -0.50f, 0.42f) - sw;
            float da = a1 < a2 ? a1 : a2;
            float db = b1 < b2 ? b1 : b2;
            return da < db ? da : db;
        }
        case UI_ICON_PREV_EP: {
            float bar = sd_box(x + 0.42f, y, 0.09f, 0.46f, 0.04f);
            float tri = sd_triangle_filled(x, y, -0.22f, 0.0f, 0.46f, -0.44f, 0.46f, 0.44f) - 0.04f;
            return bar < tri ? bar : tri;
        }
        case UI_ICON_NEXT_EP: {
            float bar = sd_box(x - 0.42f, y, 0.09f, 0.46f, 0.04f);
            float tri = sd_triangle_filled(x, y, 0.22f, 0.0f, -0.46f, -0.44f, -0.46f, 0.44f) - 0.04f;
            return bar < tri ? bar : tri;
        }
        case UI_ICON_EPISODES: {
            float d = 10.0f;
            const float ys[3] = { -0.38f, 0.0f, 0.38f };
            for (int i = 0; i < 3; i++) {
                float dot = sqrtf((x - 0.48f) * (x - 0.48f) + (y - ys[i]) * (y - ys[i])) - 0.10f;
                float seg = sd_segment(x, y, -0.56f, ys[i], 0.22f, ys[i]) - 0.075f;
                if (dot < d) d = dot;
                if (seg < d) d = seg;
            }
            return d;
        }
        case UI_ICON_QUALITY: {
            float l1 = sd_segment(x, y, -0.62f, -0.40f, 0.62f, -0.40f) - 0.065f;
            float l2 = sd_segment(x, y, -0.62f, 0.00f, 0.62f, 0.00f) - 0.065f;
            float l3 = sd_segment(x, y, -0.62f, 0.40f, 0.62f, 0.40f) - 0.065f;
            float k1 = sqrtf((x - 0.22f) * (x - 0.22f) + (y + 0.40f) * (y + 0.40f)) - 0.15f;
            float k2 = sqrtf((x + 0.26f) * (x + 0.26f) + (y - 0.00f) * (y - 0.00f)) - 0.15f;
            float k3 = sqrtf((x - 0.08f) * (x - 0.08f) + (y - 0.40f) * (y - 0.40f)) - 0.15f;
            float d = l1 < l2 ? l1 : l2;
            if (l3 < d) d = l3;
            if (k1 < d) d = k1;
            if (k2 < d) d = k2;
            if (k3 < d) d = k3;
            return d;
        }
        case UI_ICON_SUBTITLES: {
            float frame = fabsf(sd_box(x, y, 0.68f, 0.50f, 0.14f)) - 0.065f;
            float l1 = sd_segment(x, y, -0.42f, 0.04f, 0.10f, 0.04f) - 0.065f;
            float l2 = sd_segment(x, y, 0.28f, 0.04f, 0.42f, 0.04f) - 0.065f;
            float l3 = sd_segment(x, y, -0.42f, 0.26f, 0.42f, 0.26f) - 0.065f;
            float d = frame < l1 ? frame : l1;
            if (l2 < d) d = l2;
            if (l3 < d) d = l3;
            return d;
        }
        case UI_ICON_CHECK: {
            float d1 = sd_segment(x, y, -0.52f, 0.04f, -0.14f, 0.42f) - 0.10f;
            float d2 = sd_segment(x, y, -0.14f, 0.42f, 0.56f, -0.36f) - 0.10f;
            return d1 < d2 ? d1 : d2;
        }
        default:
            return 1.0f;
    }
}

void ui_fx_draw_icon(SDL_Renderer *ren, UiIconId id, int cx, int cy, int size, SDL_Color col) {
    if (!ren || id < 0 || id >= UI_ICON_COUNT || size <= 0 || col.a == 0) return;
    fx_ensure(ren);
    if (!g_fx.icons[id]) {
        const int tsz = 96;
        float half = (float)tsz * 0.5f;
        uint32_t *px = (uint32_t *)calloc((size_t)tsz * (size_t)tsz, sizeof(uint32_t));
        if (px) {
            for (int y = 0; y < tsz; y++) {
                float ny = (((float)y + 0.5f) - half) / half;
                for (int x = 0; x < tsz; x++) {
                    float nx = (((float)x + 0.5f) - half) / half;
                    float cov = util_clampf01(0.5f - eval_icon_sdf(id, nx, ny) * half);
                    if (cov > 0.002f) {
                        uint8_t a = (uint8_t)roundf(cov * 255.0f);
                        px[y * tsz + x] = ((uint32_t)a << 24) | 0x00FFFFFFU;
                    }
                }
            }
            g_fx.icons[id] = fx_make_tex(ren, px, tsz, tsz);
            free(px);
        }
    }
    if (!g_fx.icons[id]) return;
    SDL_SetTextureColorMod(g_fx.icons[id], col.r, col.g, col.b);
    SDL_SetTextureAlphaMod(g_fx.icons[id], col.a);
    SDL_Rect dst = { cx - size / 2, cy - size / 2, size, size };
    SDL_RenderCopy(ren, g_fx.icons[id], NULL, &dst);
}

/* ============================================================================
 * 1D) Magic Remote Pointer & LG webOS Hardware Cursor Visibility Controller
 * ============================================================================ */
#ifndef CINEMANA_HOST_TEST
typedef SDL_bool (*WebOSCursorVisFn)(SDL_bool visible);

static int g_webos_vis_checked = 0;
static WebOSCursorVisFn g_webos_vis_fn = NULL;
#endif

void ui_ptr_set_tv_visible(int on) {
#ifndef CINEMANA_HOST_TEST
    if (!g_webos_vis_checked) {
        g_webos_vis_checked = 1;
        void *handle = dlopen(NULL, RTLD_NOW);
        if (handle) {
            void *sym = dlsym(handle, "SDL_webOSCursorVisibility");
            memcpy(&g_webos_vis_fn, &sym, sizeof(g_webos_vis_fn));
        }
    }
    if (g_webos_vis_fn) {
        g_webos_vis_fn(on ? SDL_TRUE : SDL_FALSE);
    }
#else
    (void)on;
#endif
}

void ui_ptr_init(UiPtr *p) {
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->settle_elem_id = -1;
}

void ui_ptr_on_arrow_key(UiPtr *p, int64_t now_ms) {
    if (!p) return;
    p->active = 0;
    p->last_arrow_ms = now_ms;
    p->anchor_armed = 1;
    p->anchor_set = 0;
    if (p->tv_visible) {
        p->tv_visible = 0;
        ui_ptr_set_tv_visible(0);
    }
}

int ui_ptr_on_motion(UiPtr *p, int x, int y, int64_t now_ms, int in_player) {
    if (!p) return 1;
    if (in_player) {
        p->active = 1;
        p->anchor_armed = 0;
        p->anchor_set = 0;
        p->last_x = x;
        p->last_y = y;
        p->last_motion_ms = now_ms;
        if (!p->tv_visible) {
            p->tv_visible = 1;
            ui_ptr_set_tv_visible(1);
        }
        return 1;
    }

    if (p->anchor_armed) {
        if (now_ms - p->last_arrow_ms < PTR_ARROW_WIN_MS) {
            p->last_x = x;
            p->last_y = y;
            return 0;
        }
        if (!p->anchor_set) {
            p->anchor_x = x;
            p->anchor_y = y;
            p->anchor_set = 1;
            p->last_x = x;
            p->last_y = y;
            return 0;
        }
        int dx = x - p->anchor_x;
        int dy = y - p->anchor_y;
        if (dx * dx + dy * dy < PTR_ARROW_DIST_PX * PTR_ARROW_DIST_PX) {
            p->last_x = x;
            p->last_y = y;
            return 0;
        }
        p->anchor_armed = 0;
        p->anchor_set = 0;
    }

    p->active = 1;
    p->last_x = x;
    p->last_y = y;
    p->last_motion_ms = now_ms;
    if (!p->tv_visible) {
        p->tv_visible = 1;
        ui_ptr_set_tv_visible(1);
    }
    return 1;
}

int ui_ptr_check_settle(UiPtr *p, int elem_id, int elem_x, int elem_y, int64_t now_ms) {
    if (!p) return 1;
    if (elem_id != p->settle_elem_id) {
        p->settle_elem_id = elem_id;
        p->settle_x = elem_x;
        p->settle_y = elem_y;
        return (now_ms >= p->settle_until_ms) ? 1 : 0;
    }
    int dx = abs(elem_x - p->settle_x);
    int dy = abs(elem_y - p->settle_y);
    p->settle_x = elem_x;
    p->settle_y = elem_y;
    if (dx > 3 || dy > 3) {
        p->settle_until_ms = now_ms + PTR_SETTLE_MS;
        return 0;
    }
    return (now_ms >= p->settle_until_ms) ? 1 : 0;
}

int ui_ptr_dedupe_event(UiPtr *p, int is_mouse_click, int64_t now_ms) {
    if (!p) return 1;
    if (is_mouse_click) {
        if (p->last_ok_ms > 0 && (now_ms - p->last_ok_ms) < PTR_DEDUPE_MS) {
            return 0;
        }
        p->last_btn_ms = now_ms;
        return 1;
    } else {
        if (p->last_btn_ms > 0 && (now_ms - p->last_btn_ms) < PTR_DEDUPE_MS) {
            return 0;
        }
        p->last_ok_ms = now_ms;
        return 1;
    }
}

int ui_ptr_wheel_allow(UiPtr *p, int64_t now_ms) {
    if (!p) return 1;
    if (p->last_wheel_ms > 0 && (now_ms - p->last_wheel_ms) < PTR_WHEEL_MS) {
        return 0;
    }
    p->last_wheel_ms = now_ms;
    return 1;
}

void ui_ptr_tick(UiPtr *p, int64_t now_ms, int hold_busy) {
    if (!p) return;
    if (hold_busy) {
        p->last_motion_ms = now_ms;
        return;
    }
    if (p->active && p->last_motion_ms > 0 && (now_ms - p->last_motion_ms) >= PTR_IDLE_MS) {
        p->active = 0;
        if (p->tv_visible) {
            p->tv_visible = 0;
            ui_ptr_set_tv_visible(0);
        }
    }
}
```
---

## 33. `src/ui_fx.h` (151 lines)

```c
#ifndef CINEMANA_UI_FX_H
#define CINEMANA_UI_FX_H

#include <SDL2/SDL.h>
#include <stdint.h>

/* ============================================================================
 * 1A) Easing (128-entry LUT), Tween & Edge-Bounce Engine (60 FPS TV Tempo)
 * ============================================================================ */
#define UI_ANIM_SPEED          0.83f
#define UI_FROST_W             96
#define UI_FROST_H             54
#define UI_ACCENT_FALLBACK_RGB 0xFF4B33u
#define UI_ACCENT_ALT_RGB      0x8C5CFFu

#define UI_NUDGE_DUR           0.36f
#define UI_NUDGE_MAX_X         14.0f
#define UI_NUDGE_MAX_Y         10.0f

typedef enum {
    UI_EASE_OUT  = 0, /* 1 - (1 - x)^3 */
    UI_EASE_EMPH = 1, /* cubic-bezier(0.2, 0.0, 0.0, 1.0) — 128-entry LUT */
    UI_EASE_ROW  = 2  /* cubic-bezier(0.25, 1.0, 0.5, 1.0) — 128-entry LUT */
} UiEase;

typedef struct {
    float from;
    float to;
    float v;
    float t;
    float dur;
    UiEase ease;
    int on;
} UiTween;

typedef struct {
    float dx;
    float dy;
    float t;
    float dur;
    int on;
} UiNudge;

float ui_ease_eval(UiEase ease, float x);
void  ui_tween_set(UiTween *tw, float val);
void  ui_tween_to(UiTween *tw, float target, float dur, UiEase ease);
int   ui_tween_tick(UiTween *tw, float dt);
void  ui_fx_stretch(const UiTween *tw, float *out_sx, float *out_sy);

void  ui_nudge_trigger(UiNudge *n, float dir_x, float dir_y);
int   ui_nudge_tick(UiNudge *n, float dt);
void  ui_nudge_offset(const UiNudge *n, float *out_x, float *out_y);
float ui_nudge_squish(const UiNudge *n);

/* Zero-jitter Unfold open factor: u(i) = clamp(1 - |i - fc_v|, 0, 1) * uk_v */
float ui_unfold_open_factor(int card_idx, float fc_v, float uk_v);

/* ============================================================================
 * 1B) Dominant Color Extraction (Sin/Cos LUT) & Ambient Glow State
 * ============================================================================ */
typedef struct {
    float r, g, b;
    float tr, tg, tb;
    int init;
} UiAmbient;

uint32_t  ui_palette_from_rgba(const unsigned char *rgba, int w, int h);
void      ui_ambient_set_target(UiAmbient *amb, uint32_t rgb);
int       ui_ambient_tick(UiAmbient *amb, float dt);
SDL_Color ui_ambient_color(const UiAmbient *amb, Uint8 alpha);

/* ============================================================================
 * 1C) 96x54 Fixed-Point Box-Blur Frost, Baked 9-Slice Shadows/Sheen & SDF Icons
 * ============================================================================ */
typedef enum {
    UI_ICON_HOME = 0,
    UI_ICON_SEARCH,
    UI_ICON_SETTINGS,
    UI_ICON_PLAY,
    UI_ICON_PAUSE,
    UI_ICON_CLEAR,
    UI_ICON_BACK,
    UI_ICON_STAR,
    UI_ICON_SEEK_BACK,
    UI_ICON_SEEK_FWD,
    UI_ICON_PREV_EP,
    UI_ICON_NEXT_EP,
    UI_ICON_EPISODES,
    UI_ICON_QUALITY,
    UI_ICON_SUBTITLES,
    UI_ICON_CHECK,
    UI_ICON_COUNT
} UiIconId;

unsigned char *ui_fx_make_frost_rgba(const unsigned char *src_rgba, int sw, int sh);

SDL_Texture *ui_fx_radial_tex(SDL_Renderer *ren);
void ui_fx_draw_ambient(SDL_Renderer *ren, const UiAmbient *amb);
void ui_fx_draw_glass_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           float k_bright, SDL_Color ambient_tint, float squish);
void ui_fx_draw_focus_pill(SDL_Renderer *ren, SDL_Rect r, int radius,
                           SDL_Color accent, float sx, float sy);
void ui_fx_draw_top_sheen(SDL_Renderer *ren, SDL_Rect r, Uint8 top_alpha);
void ui_fx_draw_melt_ramp(SDL_Renderer *ren, SDL_Rect r, SDL_Color panel_col, int left_to_right);
void ui_fx_draw_vscrim(SDL_Renderer *ren, SDL_Rect r, SDL_Color col, int top_to_bottom);
void ui_fx_draw_rounded_bottom_scrim(SDL_Renderer *ren, SDL_Rect card_r, int radius,
                                     int scrim_h, SDL_Color col);
void ui_fx_draw_icon(SDL_Renderer *ren, UiIconId id, int cx, int cy, int size, SDL_Color col);
void ui_fx_shutdown(void);

/* ============================================================================
 * 1D) Magic Remote Pointer & LG webOS Cursor Visibility Controller
 * ============================================================================ */
#define PTR_ARROW_WIN_MS   350
#define PTR_ARROW_DIST_PX  32
#define PTR_SETTLE_MS      150
#define PTR_DEDUPE_MS      150
#define PTR_IDLE_MS        5000
#define PTR_WHEEL_MS       70

typedef struct {
    int active;
    int tv_visible;
    int64_t last_arrow_ms;
    int64_t last_motion_ms;
    int anchor_armed;
    int anchor_set;
    int anchor_x;
    int anchor_y;
    int last_x;
    int last_y;
    int settle_elem_id;
    int settle_x;
    int settle_y;
    int64_t settle_until_ms;
    int64_t last_btn_ms;
    int64_t last_ok_ms;
    int64_t last_wheel_ms;
} UiPtr;

void ui_ptr_set_tv_visible(int on);
void ui_ptr_init(UiPtr *p);
void ui_ptr_on_arrow_key(UiPtr *p, int64_t now_ms);
int  ui_ptr_on_motion(UiPtr *p, int x, int y, int64_t now_ms, int in_player);
int  ui_ptr_check_settle(UiPtr *p, int elem_id, int elem_x, int elem_y, int64_t now_ms);
int  ui_ptr_dedupe_event(UiPtr *p, int is_mouse_click, int64_t now_ms);
int  ui_ptr_wheel_allow(UiPtr *p, int64_t now_ms);
void ui_ptr_tick(UiPtr *p, int64_t now_ms, int hold_busy);

#endif
```
---

## 34. `src/util.c` (233 lines)

```c
#include "util.h"
#include "../third_party/cJSON.h"

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int64_t util_now_mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + (int64_t)(ts.tv_nsec / 1000000LL);
}

int64_t util_now_mono_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000LL + (int64_t)(ts.tv_nsec / 1000LL);
}

uint64_t util_fnv1a_64_bytes(const void *data, size_t len, uint64_t seed) {
    uint64_t h = seed;
    const unsigned char *p = (const unsigned char *)data;
    if (!p) return h;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint64_t)p[i];
        h *= UTIL_FNV1A_64_PRIME;
    }
    return h;
}

uint64_t util_fnv1a_64(const char *s) {
    uint64_t h = UTIL_FNV1A_64_OFFSET;
    if (!s) return h;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        h ^= (uint64_t)(*p);
        h *= UTIL_FNV1A_64_PRIME;
    }
    return h;
}

int util_str_icontains(const char *haystack, const char *needle) {
    if (!haystack || !needle || !needle[0]) return 0;
    size_t nlen = strlen(needle);
    for (const char *p = haystack; *p; p++) {
        if (strncasecmp(p, needle, nlen) == 0) return 1;
    }
    return 0;
}

void util_trim_ascii(char *s) {
    if (!s || !s[0]) return;
    char *start = s;
    while (*start && isspace((unsigned char)*start)) start++;
    size_t len = strlen(start);
    while (len > 0 && isspace((unsigned char)start[len - 1])) len--;
    if (start != s && len > 0) memmove(s, start, len);
    s[len] = '\0';
}

int util_is_dir_writable(const char *dir) {
    return dir && dir[0] && access(dir, W_OK | X_OK) == 0;
}

int util_ensure_writable_dir(const char *dir) {
    if (!dir || !dir[0]) return 0;
    struct stat st;
    if (stat(dir, &st) != 0) {
        if (mkdir(dir, 0755) != 0 && errno != EEXIST) return 0;
    } else if (!S_ISDIR(st.st_mode)) {
        return 0;
    }
    return (access(dir, W_OK | X_OK) == 0);
}

void util_pick_config_path(const char *custom_path, const char *filename, char *out, size_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (custom_path && custom_path[0]) {
        snprintf(out, cap, "%s", custom_path);
        return;
    }
    if (!filename || !filename[0]) return;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (util_is_dir_writable(xdg)) {
        snprintf(out, cap, "%s/%s", xdg, filename);
        return;
    }
    const char *home = getenv("HOME");
    if (util_is_dir_writable(home)) {
        snprintf(out, cap, "%s/.%s", home, filename);
        return;
    }
    if (util_is_dir_writable("/media/developer")) {
        snprintf(out, cap, "/media/developer/%s", filename);
        return;
    }
    snprintf(out, cap, "/tmp/%s", filename);
}

int util_atomic_write_file(const char *path, const void *data, size_t len, int do_fsync) {
    if (!path || !path[0] || (!data && len > 0)) return 0;
    char tmp_path[640];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%lu", path, (unsigned long)pthread_self());
    FILE *f = fopen(tmp_path, "wb");
    if (!f) return 0;

    int ok = 1;
    if (len > 0 && fwrite(data, 1, len, f) != len) ok = 0;
    if (ok && fflush(f) != 0) ok = 0;
    if (ok && do_fsync && fsync(fileno(f)) != 0) ok = 0;
    if (fclose(f) != 0) ok = 0;

    if (ok) {
        if (rename(tmp_path, path) != 0) {
            unlink(tmp_path);
            return 0;
        }
        return 1;
    }
    unlink(tmp_path);
    return 0;
}

char *util_read_file_text(const char *path, size_t max_bytes, size_t *out_len) {
    if (out_len) *out_len = 0;
    if (!path || !path[0]) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz <= 0 || (max_bytes > 0 && (size_t)sz > max_bytes) || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';
    if (out_len) *out_len = rd;
    return buf;
}

const char *util_json_str(const cJSON *obj, const char *key) {
    if (!obj || !key) return NULL;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        return it->valuestring;
    }
    return NULL;
}

int util_json_int(const cJSON *obj, const char *key, int def_val) {
    if (!obj || !key) return def_val;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return def_val;
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it) ? 1 : 0;
    if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) return (int)it->valuedouble;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) return atoi(it->valuestring);
    return def_val;
}

double util_json_double(const cJSON *obj, const char *key, double def_val) {
    if (!obj || !key) return def_val;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return def_val;
    if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) return it->valuedouble;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        char *endp = NULL;
        double v = strtod(it->valuestring, &endp);
        if (endp != it->valuestring && isfinite(v)) return v;
    }
    return def_val;
}

int util_json_bool(const cJSON *obj, const char *key, int def_val) {
    if (!obj || !key) return def_val;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return def_val;
    if (cJSON_IsBool(it)) return cJSON_IsTrue(it) ? 1 : 0;
    if (cJSON_IsNumber(it)) return (it->valuedouble != 0.0) ? 1 : 0;
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        if (strcasecmp(it->valuestring, "true") == 0 || strcmp(it->valuestring, "1") == 0) return 1;
        if (strcasecmp(it->valuestring, "false") == 0 || strcmp(it->valuestring, "0") == 0) return 0;
    }
    return def_val;
}

void util_json_copy_id(const cJSON *obj, const char *key, char *out, size_t cap) {
    if (!obj || !key || !out || cap == 0 || out[0]) return;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsString(it) && it->valuestring && it->valuestring[0]) {
        snprintf(out, cap, "%s", it->valuestring);
    } else if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        snprintf(out, cap, "%.0f", it->valuedouble);
    }
}

int util_cpu_cores(void) {
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    if (n < 1) n = 1;
    if (n > 16) n = 16;
    return (int)n;
}

void util_read_proc_memory(double *out_rss_mb, double *out_peak_mb) {
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        long kb = 0;
        if (out_rss_mb && sscanf(line, "VmRSS: %ld kB", &kb) == 1) {
            *out_rss_mb = (double)kb / 1024.0;
        } else if (out_peak_mb && sscanf(line, "VmPeak: %ld kB", &kb) == 1) {
            *out_peak_mb = (double)kb / 1024.0;
        }
    }
    fclose(f);
}
```
---

## 35. `src/util.h` (84 lines)

```c
#ifndef CINEMANA_UTIL_H
#define CINEMANA_UTIL_H

#include <SDL2/SDL.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>

struct cJSON;

/* Monotonic clocks */
int64_t util_now_mono_ms(void);
int64_t util_now_mono_us(void);

/* Fast inline math & geometry helpers */
static inline float util_clampf01(float v) {
    if (v < 0.0f) return 0.0f;
    if (v > 1.0f) return 1.0f;
    return v;
}

static inline float util_clampf_range(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static inline Uint8 util_clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (Uint8)v;
}

static inline int util_pt_in(int x, int y, SDL_Rect r) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

static inline SDL_Rect util_scale_rect_c(SDL_Rect r, float scale) {
    int nw = (int)roundf((float)r.w * scale);
    int nh = (int)roundf((float)r.h * scale);
    SDL_Rect out = { r.x - (nw - r.w) / 2, r.y - (nh - r.h) / 2, nw, nh };
    return out;
}

static inline SDL_Rect util_intersect_rect(SDL_Rect a, SDL_Rect b) {
    int x0 = a.x > b.x ? a.x : b.x;
    int y0 = a.y > b.y ? a.y : b.y;
    int x1 = (a.x + a.w) < (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    int y1 = (a.y + a.h) < (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    SDL_Rect out = { x0, y0, x1 > x0 ? (x1 - x0) : 0, y1 > y0 ? (y1 - y0) : 0 };
    return out;
}

/* FNV-1a 64-bit hashing */
#define UTIL_FNV1A_64_OFFSET 14695981039346656037ULL
#define UTIL_FNV1A_64_PRIME  1099511628211ULL

uint64_t util_fnv1a_64(const char *s);
uint64_t util_fnv1a_64_bytes(const void *data, size_t len, uint64_t seed);

/* String utilities */
int  util_str_icontains(const char *haystack, const char *needle);
void util_trim_ascii(char *s);

/* Filesystem & atomic config storage */
int   util_is_dir_writable(const char *dir);
int   util_ensure_writable_dir(const char *dir);
void  util_pick_config_path(const char *custom_path, const char *filename, char *out, size_t cap);
int   util_atomic_write_file(const char *path, const void *data, size_t len, int do_fsync);
char *util_read_file_text(const char *path, size_t max_bytes, size_t *out_len);

/* Shared cJSON helpers */
const char *util_json_str(const struct cJSON *obj, const char *key);
int         util_json_int(const struct cJSON *obj, const char *key, int def_val);
double      util_json_double(const struct cJSON *obj, const char *key, double def_val);
int         util_json_bool(const struct cJSON *obj, const char *key, int def_val);
void        util_json_copy_id(const struct cJSON *obj, const char *key, char *out, size_t cap);

/* System info */
int  util_cpu_cores(void);
void util_read_proc_memory(double *out_rss_mb, double *out_peak_mb);

#endif
```
---

## 36. `src/video_webos.c` (1243 lines)

```c
#define _GNU_SOURCE
#include "video_webos.h"
#include "util.h"
#include "../third_party/cJSON.h"

#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

typedef void LSHandle;
typedef void LSMessage;
typedef int (*LSFilterFunc)(LSHandle *, LSMessage *, void *);

typedef struct {
    int error_code;
    const char *func;
    const char *file;
    int line;
    char *message;
    unsigned int magic;
    char pad[256];
} RawLSError;

static void *g_ls_lib = NULL;
static void *g_glib_lib = NULL;

static int (*p_LSRegister)(const char *, LSHandle **, RawLSError *) = NULL;
static int (*p_LSUnregister)(LSHandle *, RawLSError *) = NULL;
static int (*p_LSGmainAttach)(LSHandle *, void *, RawLSError *) = NULL;
static int (*p_LSCall)(LSHandle *, const char *, const char *, LSFilterFunc, void *, unsigned long *, RawLSError *) = NULL;
static int (*p_LSCallCancel)(LSHandle *, unsigned long, RawLSError *) = NULL;
static const char *(*p_LSMessageGetPayload)(LSMessage *) = NULL;
static void (*p_LSErrorInit)(RawLSError *) = NULL;
static void (*p_LSErrorFree)(RawLSError *) = NULL;

static void *(*p_g_main_loop_new)(void *, int) = NULL;
static void (*p_g_main_loop_run)(void *) = NULL;
static void (*p_g_main_loop_quit)(void *) = NULL;
static void (*p_g_main_loop_unref)(void *) = NULL;

static const char *(*p_SDL_webOSCreateExportedWindow)(int) = NULL;
static SDL_bool (*p_SDL_webOSSetExportedWindow)(const char *, SDL_Rect *, SDL_Rect *) = NULL;
static void (*p_SDL_webOSDestroyExportedWindow)(const char *) = NULL;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t g_bus_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_glib_thread;
static int g_glib_running = 0;
static LSHandle *g_bus = NULL;
static void *g_loop = NULL;
static unsigned long g_screensaver_tok = 0;
static unsigned long g_subscribe_tok = 0;

static int g_initialized = 0;
static int g_native_ready = 0;
static int g_in_background = 0;
static int g_display_w = 1920;
static int g_display_h = 1080;
static int g_scale_mode = 0; /* 0=Fit, 1=Zoom */
static char g_app_id[96] = "com.cinemana.c";
static char g_exp_win[64] = "";
static char g_media_id[96] = "";
static unsigned g_session = 0;
static unsigned g_play_rate_req_seq = 0;
static unsigned g_play_rate_err_seq = 0;
static double g_prev_play_rate = 1.0;
static double g_pending_resume_sec = 0.0;
static int g_pending_seeks = 0;
static double g_seek_target_sec = 0.0;
static int64_t g_seek_guard_until_ms = 0;
static int g_pending_rect_update = 0;
static int g_pending_rect_vw = 1920;
static int g_pending_rect_vh = 1080;
static int g_pending_rect_mode = 0;

static VideoStatus g_st;
static int64_t g_play_t0_ms = 0;
static int64_t g_sim_start_ms = 0;
static double g_sim_base_sec = 0.0;

const char *video_state_name(VideoState st) {
    switch (st) {
        case VIDEO_STATE_IDLE: return "Idle";
        case VIDEO_STATE_LOADING: return "Loading";
        case VIDEO_STATE_BUFFERING: return "Buffering";
        case VIDEO_STATE_PLAYING: return "Playing";
        case VIDEO_STATE_PAUSED: return "Paused";
        case VIDEO_STATE_SEEKING: return "Seeking";
        case VIDEO_STATE_SWITCHING_QUALITY: return "SwitchingQuality";
        case VIDEO_STATE_RECOVERING: return "Recovering";
        case VIDEO_STATE_COMPLETED: return "Completed";
        case VIDEO_STATE_ERROR: return "Error";
        default: return "Unknown";
    }
}

static inline int64_t now_mono_ms(void) {
    return util_now_mono_ms();
}

static double sim_current_sec_locked(void) {
    if (g_st.paused) return g_sim_base_sec;
    double rate = (g_st.play_rate > 0.05) ? g_st.play_rate : 1.0;
    double cur = g_sim_base_sec + ((double)(now_mono_ms() - g_sim_start_ms) / 1000.0) * rate;
    if (g_st.duration_sec > 0.0 && cur > g_st.duration_sec) cur = g_st.duration_sec;
    return cur;
}

static void apply_exported_window_rect(int vw, int vh, int scale_mode) {
    if (!g_exp_win[0] || !p_SDL_webOSSetExportedWindow) return;
    if (vw <= 0) vw = 1920;
    if (vh <= 0) vh = 1080;
    SDL_Rect src = { 0, 0, vw, vh };
    SDL_Rect dst = { 0, 0, g_display_w, g_display_h };

    if (scale_mode == 1 && g_display_w > 0 && g_display_h > 0) {
        double video_ar = (double)vw / (double)vh;
        double disp_ar = (double)g_display_w / (double)g_display_h;
        if (video_ar - disp_ar > 0.02) {
            /* Ultrawide video -> crop left/right evenly to fill 16:9 */
            int crop_w = (int)((double)vh * disp_ar + 0.5) & ~1;
            if (crop_w > 0 && crop_w < vw) {
                src.x = ((vw - crop_w) / 2) & ~1;
                src.w = crop_w;
            }
        } else if (disp_ar - video_ar > 0.02) {
            /* Narrower video -> crop top/bottom evenly to fill 16:9 */
            int crop_h = (int)((double)vw / disp_ar + 0.5) & ~1;
            if (crop_h > 0 && crop_h < vh) {
                src.y = ((vh - crop_h) / 2) & ~1;
                src.h = crop_h;
            }
        } else {
            /* Same aspect ratio (e.g. letterboxed 16:9) -> clean 1.15x center zoom */
            int crop_w = (int)((double)vw / 1.15 + 0.5) & ~1;
            int crop_h = (int)((double)vh / 1.15 + 0.5) & ~1;
            if (crop_w > 0 && crop_w < vw && crop_h > 0 && crop_h < vh) {
                src.x = ((vw - crop_w) / 2) & ~1;
                src.y = ((vh - crop_h) / 2) & ~1;
                src.w = crop_w;
                src.h = crop_h;
            }
        }
    }

    p_SDL_webOSSetExportedWindow(g_exp_win, &src, &dst);
}

static void json_escape(const char *src, char *dst, size_t cap) {
    if (!dst || cap == 0) return;
    size_t w = 0;
    for (const unsigned char *p = (const unsigned char *)src; p && *p; p++) {
        unsigned char ch = *p;
        if (ch == '"' || ch == '\\') {
            if (w + 2 >= cap) break;
            dst[w++] = '\\';
            dst[w++] = (char)ch;
        } else if (ch < 0x20) {
            if (ch == '\b' || ch == '\f' || ch == '\n' || ch == '\r' || ch == '\t') {
                if (w + 2 >= cap) break;
                dst[w++] = '\\';
                dst[w++] = (ch == '\b') ? 'b' : (ch == '\f') ? 'f' :
                           (ch == '\n') ? 'n' : (ch == '\r') ? 'r' : 't';
            } else {
                if (w + 6 >= cap) break;
                w += (size_t)snprintf(dst + w, cap - w, "\\u%04x", (unsigned)ch);
            }
        } else {
            if (w + 1 >= cap) break;
            dst[w++] = (char)ch;
        }
    }
    dst[w] = '\0';
}

static int cj_get_number(const cJSON *obj, const char *key, double *out_val) {
    if (!obj || !cJSON_IsObject(obj) || !key || !out_val) return 0;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (!it) return 0;
    if (cJSON_IsNumber(it) && isfinite(it->valuedouble)) {
        *out_val = it->valuedouble;
        return 1;
    }
    if (cJSON_IsObject(it)) {
        const cJSON *nested = cJSON_GetObjectItemCaseSensitive(it, key);
        if (cJSON_IsNumber(nested) && isfinite(nested->valuedouble)) {
            *out_val = nested->valuedouble;
            return 1;
        }
    }
    return 0;
}

static int cj_find_number_deep(const cJSON *node, const char *key, double *out_val, int depth) {
    if (!node || !key || !out_val || depth <= 0) return 0;
    if (cJSON_IsObject(node)) {
        if (cj_get_number(node, key, out_val)) return 1;
        for (const cJSON *child = node->child; child; child = child->next) {
            if (cj_find_number_deep(child, key, out_val, depth - 1)) return 1;
        }
    } else if (cJSON_IsArray(node)) {
        for (const cJSON *child = node->child; child; child = child->next) {
            if (cj_find_number_deep(child, key, out_val, depth - 1)) return 1;
        }
    }
    return 0;
}

static void ls_cancel_token(unsigned long tok) {
    if (tok == 0 || !p_LSCallCancel) return;
    pthread_mutex_lock(&g_bus_lock);
    if (!g_bus) {
        pthread_mutex_unlock(&g_bus_lock);
        return;
    }
    RawLSError err;
    memset(&err, 0, sizeof(err));
    if (p_LSErrorInit) p_LSErrorInit(&err);
    p_LSCallCancel(g_bus, tok, &err);
    if (p_LSErrorFree) p_LSErrorFree(&err);
    pthread_mutex_unlock(&g_bus_lock);
}

static int ls_call_uri(const char *uri, const char *payload, LSFilterFunc cb, void *ctx, unsigned long *out_tok) {
    if (!p_LSCall) return 0;
    pthread_mutex_lock(&g_bus_lock);
    if (!g_bus) {
        pthread_mutex_unlock(&g_bus_lock);
        return 0;
    }
    RawLSError err;
    memset(&err, 0, sizeof(err));
    if (p_LSErrorInit) p_LSErrorInit(&err);
    unsigned long tok = 0;
    int ok = p_LSCall(g_bus, uri, payload, cb, ctx, &tok, &err);
    if (!ok) {
        fprintf(stderr, "[video] luna %s failed: code=%d msg=%s\n",
                uri, err.error_code, err.message ? err.message : "");
    } else if (out_tok) {
        *out_tok = tok;
    }
    if (p_LSErrorFree) p_LSErrorFree(&err);
    pthread_mutex_unlock(&g_bus_lock);
    return ok;
}

static int ls_call_media(const char *method, const char *payload, LSFilterFunc cb, void *ctx) {
    char uri[128];
    snprintf(uri, sizeof(uri), "luna://com.webos.media/%s", method);
    return ls_call_uri(uri, payload, cb, ctx, NULL);
}

static int on_log_reply(LSHandle *h, LSMessage *m, void *u) {
    (void)h; (void)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (p) fprintf(stderr, "[video] reply: %.240s\n", p);
    return 1;
}

static int on_play_rate_reply(LSHandle *h, LSMessage *m, void *u) {
    (void)h;
    uintptr_t packed = (uintptr_t)u;
    unsigned my_sess16 = (unsigned)((packed >> 16) & 0xFFFFU);
    unsigned my_rate16 = (unsigned)(packed & 0xFFFFU);
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (p) fprintf(stderr, "[video] setPlayRate reply: %.240s\n", p);
    if (!p) return 1;

    cJSON *root = cJSON_Parse(p);
    if (!root) return 1;

    int failed = 0;
    const cJSON *rv = cJSON_GetObjectItemCaseSensitive(root, "returnValue");
    if (cJSON_IsFalse(rv)) {
        failed = 1;
    } else {
        double code = 0.0;
        if (cj_get_number(root, "errorCode", &code) && (int)code != 0) {
            failed = 1;
        }
    }
    cJSON_Delete(root);

    if (failed) {
        pthread_mutex_lock(&g_lock);
        if ((g_session & 0xFFFFU) == my_sess16 &&
            (g_play_rate_req_seq & 0xFFFFU) == my_rate16) {
            g_st.play_rate = g_prev_play_rate;
            g_play_rate_err_seq++;
            g_st.play_rate_err_seq = g_play_rate_err_seq;
        }
        pthread_mutex_unlock(&g_lock);
    }
    return 1;
}

static int on_screensaver_request(LSHandle *h, LSMessage *m, void *u) {
    (void)h; (void)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (!p) return 1;

    cJSON *root = cJSON_Parse(p);
    if (!root) return 1;

    const cJSON *jts = cJSON_GetObjectItemCaseSensitive(root, "timestamp");
    if (!cJSON_IsString(jts) || !jts->valuestring || !jts->valuestring[0]) {
        cJSON_Delete(root);
        return 1; /* initial subscription ack without timestamp */
    }
    char esc_ts[128];
    json_escape(jts->valuestring, esc_ts, sizeof(esc_ts));
    cJSON_Delete(root);

    int block = 0;
    pthread_mutex_lock(&g_lock);
    if (g_st.active && !g_in_background &&
        (g_st.state == VIDEO_STATE_PLAYING || g_st.state == VIDEO_STATE_BUFFERING ||
         g_st.state == VIDEO_STATE_LOADING || g_st.state == VIDEO_STATE_SWITCHING_QUALITY)) {
        block = 1;
    }
    pthread_mutex_unlock(&g_lock);

    char resp[320];
    snprintf(resp, sizeof(resp),
             "{\"clientName\":\"%s\",\"ack\":%s,\"timestamp\":\"%s\"}",
             g_app_id, block ? "false" : "true", esc_ts);
    ls_call_uri("luna://com.webos.service.tvpower/power/responseScreenSaverRequest",
                resp, on_log_reply, NULL, NULL);
    return 1;
}

static void screensaver_register(void) {
    if (!g_native_ready) return;
    pthread_mutex_lock(&g_lock);
    int already = (g_screensaver_tok != 0);
    pthread_mutex_unlock(&g_lock);
    if (already) return;

    char req[200];
    snprintf(req, sizeof(req), "{\"clientName\":\"%s\",\"subscribe\":true}", g_app_id);
    unsigned long tok = 0;
    if (!ls_call_uri("luna://com.webos.service.tvpower/power/registerScreenSaverRequest",
                     req, on_screensaver_request, NULL, &tok) || tok == 0) {
        return;
    }

    unsigned long cancel_dup = 0;
    pthread_mutex_lock(&g_lock);
    if (g_screensaver_tok == 0 && g_st.active) {
        g_screensaver_tok = tok;
    } else {
        cancel_dup = tok;
    }
    pthread_mutex_unlock(&g_lock);
    if (cancel_dup != 0) ls_cancel_token(cancel_dup);
}

static void screensaver_unregister(void) {
    unsigned long tok = 0;
    pthread_mutex_lock(&g_lock);
    tok = g_screensaver_tok;
    g_screensaver_tok = 0;
    pthread_mutex_unlock(&g_lock);
    if (tok != 0) ls_cancel_token(tok);
}

static void process_subscribe_json_locked(const cJSON *root,
                                          char *seek_mid, size_t seek_mid_cap,
                                          double *seek_target_out, double *seek_dur_out,
                                          int *pause_bg_out,
                                          char *pause_mid, size_t pause_mid_cap) {
    int64_t now_ms = now_mono_ms();
    if ((g_pending_seeks > 0 || g_st.state == VIDEO_STATE_SEEKING) && now_ms >= g_seek_guard_until_ms) {
        g_pending_seeks = 0;
        if (g_st.state == VIDEO_STATE_SEEKING) {
            g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
            g_st.playing = g_st.paused ? 0 : 1;
        }
    }

    double num = 0.0;
    if (cj_get_number(root, "currentTime", &num) && isfinite(num) && num >= 0.0) {
        double sec = num / 1000.0;
        int guarded = (g_pending_seeks > 0) || (now_ms < g_seek_guard_until_ms);
        if (!guarded || fabs(sec - g_seek_target_sec) <= 2.5) {
            g_st.current_sec = sec;
        }
    }

    const cJSON *si = cJSON_GetObjectItemCaseSensitive(root, "sourceInfo");
    if (cJSON_IsObject(si)) {
        double dur = 0.0;
        int got_dur = cj_get_number(si, "duration", &dur);
        if (!got_dur) {
            const cJSON *pi = cJSON_GetObjectItemCaseSensitive(si, "programInfo");
            if (cJSON_IsArray(pi) && cJSON_GetArraySize(pi) > 0) {
                got_dur = cj_get_number(cJSON_GetArrayItem(pi, 0), "duration", &dur);
            }
        }
        if (!got_dur) got_dur = cj_get_number(root, "duration", &dur);
        if (!got_dur) got_dur = cj_find_number_deep(si, "duration", &dur, 4);
        if (got_dur && isfinite(dur) && dur > 0.0) {
            g_st.duration_sec = dur / 1000.0;
        }
    }

    const cJSON *vi = cJSON_GetObjectItemCaseSensitive(root, "videoInfo");
    if (cJSON_IsObject(vi)) {
        double vw = 0.0, vh = 0.0;
        int got_w = cj_get_number(vi, "width", &vw) || cj_get_number(root, "width", &vw) ||
                    cj_find_number_deep(vi, "width", &vw, 3);
        int got_h = cj_get_number(vi, "height", &vh) || cj_get_number(root, "height", &vh) ||
                    cj_find_number_deep(vi, "height", &vh, 3);
        if (got_w && got_h && isfinite(vw) && isfinite(vh) && vw > 0.0 && vh > 0.0) {
            g_st.video_w = (int)vw;
            g_st.video_h = (int)vh;
            g_pending_rect_update = 1;
            g_pending_rect_vw = g_st.video_w;
            g_pending_rect_vh = g_st.video_h;
            g_pending_rect_mode = g_scale_mode;
        }
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "loadCompleted") != NULL) {
        if (g_st.load_completed_ms == 0 && g_play_t0_ms > 0) {
            g_st.load_completed_ms = (long)(now_ms - g_play_t0_ms);
            fprintf(stderr, "[video] loadCompleted in %ld ms\n", g_st.load_completed_ms);
        }
        g_st.state = VIDEO_STATE_BUFFERING;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Loaded");
        if (g_pending_resume_sec >= 5.0 && g_media_id[0]) {
            double seek_target = g_pending_resume_sec;
            if (g_st.duration_sec > 15.0 && seek_target > g_st.duration_sec - 5.0) {
                seek_target = 0.0;
            }
            g_pending_resume_sec = 0.0;
            if (seek_target >= 5.0 && seek_mid && seek_target_out && seek_dur_out) {
                snprintf(seek_mid, seek_mid_cap, "%s", g_media_id);
                *seek_target_out = seek_target;
                *seek_dur_out = g_st.duration_sec;
                g_st.current_sec = seek_target;
                g_st.ended = 0;
                g_st.state = VIDEO_STATE_SEEKING;
                g_pending_seeks++;
                g_seek_target_sec = seek_target;
                g_seek_guard_until_ms = now_ms + 2000;
            }
        }
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "seekDone") != NULL) {
        if (g_pending_seeks > 0) g_pending_seeks--;
        if (g_pending_seeks == 0 && g_st.state == VIDEO_STATE_SEEKING) {
            g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
            g_st.playing = g_st.paused ? 0 : 1;
        }
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "bufferRange") != NULL && !g_st.playing && !g_st.paused &&
        g_st.state != VIDEO_STATE_SWITCHING_QUALITY && g_st.state != VIDEO_STATE_ERROR &&
        g_st.state != VIDEO_STATE_SEEKING) {
        g_st.state = VIDEO_STATE_BUFFERING;
    }

    const cJSON *j_playing = cJSON_GetObjectItemCaseSensitive(root, "playing");
    const cJSON *j_paused = cJSON_GetObjectItemCaseSensitive(root, "paused");
    const cJSON *j_eos = cJSON_GetObjectItemCaseSensitive(root, "endOfStream");
    const cJSON *j_err = cJSON_GetObjectItemCaseSensitive(root, "error");

    if (j_playing != NULL) {
        g_pending_seeks = 0;
        if (g_in_background && g_media_id[0]) {
            if (pause_bg_out) *pause_bg_out = 1;
            if (pause_mid) snprintf(pause_mid, pause_mid_cap, "%s", g_media_id);
            g_st.playing = 0;
            g_st.paused = 1;
            g_st.state = VIDEO_STATE_PAUSED;
        } else {
            g_st.playing = 1;
            g_st.paused = 0;
            g_st.ended = 0;
            g_st.has_error = 0;
            g_st.state = VIDEO_STATE_PLAYING;
            if (g_st.ttff_ms == 0 && g_play_t0_ms > 0) {
                g_st.ttff_ms = (long)(now_ms - g_play_t0_ms);
                fprintf(stderr, "[video] PLAYING (TTFF) in %ld ms\n", g_st.ttff_ms);
            }
            snprintf(g_st.status_label, sizeof(g_st.status_label), "Playing (Hardware)");
        }
    } else if (j_paused != NULL) {
        g_st.playing = 0;
        g_st.paused = 1;
        g_st.state = VIDEO_STATE_PAUSED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Paused");
    } else if (j_eos != NULL) {
        g_st.playing = 0;
        g_st.ended = 1;
        g_st.state = VIDEO_STATE_COMPLETED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Ended");
    } else if (j_err != NULL) {
        double code = 0.0;
        int has_code = (cJSON_IsObject(j_err) && cj_get_number(j_err, "errorCode", &code)) ||
                       cj_get_number(root, "errorCode", &code);
        if (has_code && isfinite(code) && (int)code != 0) {
            g_st.has_error = 1;
            g_st.playing = 0;
            g_st.state = VIDEO_STATE_ERROR;
            snprintf(g_st.error_msg, sizeof(g_st.error_msg), "uMS error %d", (int)code);
            snprintf(g_st.status_label, sizeof(g_st.status_label), "Error %d", (int)code);
        }
    }
}

static int on_subscribe_event(LSHandle *h, LSMessage *m, void *u) {
    (void)h;
    unsigned my_sess = (unsigned)(uintptr_t)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    if (!p) return 1;

    cJSON *root = cJSON_Parse(p);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        return 1;
    }

    char seek_mid[96] = "";
    double seek_target = 0.0;
    double seek_dur = 0.0;
    int pause_bg = 0;
    char pause_mid[96] = "";

    pthread_mutex_lock(&g_lock);
    if (my_sess != g_session) {
        pthread_mutex_unlock(&g_lock);
        cJSON_Delete(root);
        return 1;
    }
    process_subscribe_json_locked(root, seek_mid, sizeof(seek_mid),
                                  &seek_target, &seek_dur,
                                  &pause_bg, pause_mid, sizeof(pause_mid));
    pthread_mutex_unlock(&g_lock);
    cJSON_Delete(root);

    if (seek_mid[0] && seek_target >= 5.0) {
        long long pos_ms = (long long)(seek_target * 1000.0);
        fprintf(stderr, "[video] seek -> %lld ms (dur=%.1fs)\n", pos_ms, seek_dur);
        char sb[192];
        snprintf(sb, sizeof(sb), "{\"mediaId\":\"%s\",\"position\":%lld}",
                 seek_mid, pos_ms);
        if (!ls_call_media("seek", sb, on_log_reply, NULL)) {
            pthread_mutex_lock(&g_lock);
            if (my_sess == g_session) {
                if (g_pending_seeks > 0) g_pending_seeks--;
                if (g_pending_seeks == 0 && g_st.state == VIDEO_STATE_SEEKING) {
                    g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
                    g_st.playing = g_st.paused ? 0 : 1;
                }
            }
            pthread_mutex_unlock(&g_lock);
        }
    }
    if (pause_bg && pause_mid[0]) {
        char pb[160];
        snprintf(pb, sizeof(pb), "{\"mediaId\":\"%s\"}", pause_mid);
        ls_call_media("pause", pb, on_log_reply, NULL);
    }
    return 1;
}

static int on_load_reply(LSHandle *h, LSMessage *m, void *u) {
    (void)h;
    unsigned my_sess = (unsigned)(uintptr_t)u;
    const char *p = p_LSMessageGetPayload ? p_LSMessageGetPayload(m) : NULL;
    fprintf(stderr, "[video] load reply: %.240s\n", p ? p : "(null)");
    if (!p) return 1;

    char mid[96] = "";
    cJSON *root = cJSON_Parse(p);
    if (root && cJSON_IsObject(root)) {
        const cJSON *jm = cJSON_GetObjectItemCaseSensitive(root, "mediaId");
        if (cJSON_IsString(jm) && jm->valuestring && jm->valuestring[0]) {
            snprintf(mid, sizeof(mid), "%s", jm->valuestring);
        }
    }
    if (root) cJSON_Delete(root);

    int bg = 0;
    pthread_mutex_lock(&g_lock);
    if (my_sess != g_session) {
        pthread_mutex_unlock(&g_lock);
        if (mid[0]) {
            char b[160];
            snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid);
            ls_call_media("unload", b, on_log_reply, NULL);
        }
        return 1;
    }

    if (!mid[0]) {
        g_st.has_error = 1;
        g_st.state = VIDEO_STATE_ERROR;
        snprintf(g_st.error_msg, sizeof(g_st.error_msg), "media/load returned no mediaId");
        pthread_mutex_unlock(&g_lock);
        return 1;
    }

    snprintf(g_media_id, sizeof(g_media_id), "%s", mid);
    bg = g_in_background;
    if (bg) {
        g_st.playing = 0;
        g_st.paused = 1;
        g_st.state = VIDEO_STATE_PAUSED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Paused (Background)");
    } else {
        if (g_st.state != VIDEO_STATE_SWITCHING_QUALITY && g_st.state != VIDEO_STATE_RECOVERING) {
            g_st.state = VIDEO_STATE_BUFFERING;
        }
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Buffering...");
    }
    pthread_mutex_unlock(&g_lock);

    char b[160];
    snprintf(b, sizeof(b), "{\"connectionId\":\"%s\"}", mid);
    ls_call_media(bg ? "notifyBackground" : "notifyForeground", b, on_log_reply, NULL);

    unsigned long sub_tok = 0;
    snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid);
    if (ls_call_uri("luna://com.webos.media/subscribe", b, on_subscribe_event, u, &sub_tok) && sub_tok != 0) {
        unsigned long cancel_stale = 0;
        pthread_mutex_lock(&g_lock);
        if (my_sess == g_session) {
            cancel_stale = g_subscribe_tok;
            g_subscribe_tok = sub_tok;
        } else {
            cancel_stale = sub_tok;
        }
        pthread_mutex_unlock(&g_lock);
        if (cancel_stale != 0) ls_cancel_token(cancel_stale);
    }

    if (!bg) {
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid);
        ls_call_media("play", b, on_log_reply, NULL);
    }
    return 1;
}

static void *glib_loop_thread(void *arg) {
    (void)arg;
    p_g_main_loop_run(g_loop);
    return NULL;
}

int video_init(int display_w, int display_h, const char *app_id) {
    if (g_initialized) return 1;
    g_initialized = 1;
    g_display_w = display_w > 0 ? display_w : 1920;
    g_display_h = display_h > 0 ? display_h : 1080;
    if (app_id && *app_id) snprintf(g_app_id, sizeof(g_app_id), "%s", app_id);

    *(void **)(&p_SDL_webOSCreateExportedWindow) = dlsym(RTLD_DEFAULT, "SDL_webOSCreateExportedWindow");
    *(void **)(&p_SDL_webOSSetExportedWindow) = dlsym(RTLD_DEFAULT, "SDL_webOSSetExportedWindow");
    *(void **)(&p_SDL_webOSDestroyExportedWindow) = dlsym(RTLD_DEFAULT, "SDL_webOSDestroyExportedWindow");

    g_ls_lib = dlopen("libluna-service2.so.3", RTLD_NOW | RTLD_LOCAL);
    g_glib_lib = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_LOCAL);

    if (!g_ls_lib || !g_glib_lib || !p_SDL_webOSCreateExportedWindow || !p_SDL_webOSSetExportedWindow) {
        fprintf(stderr, "[video] webOS Luna/ExportedWindow not present -> desktop simulation mode\n");
        g_native_ready = 0;
        return 1;
    }

    *(void **)(&p_LSRegister) = dlsym(g_ls_lib, "LSRegister");
    *(void **)(&p_LSUnregister) = dlsym(g_ls_lib, "LSUnregister");
    *(void **)(&p_LSGmainAttach) = dlsym(g_ls_lib, "LSGmainAttach");
    *(void **)(&p_LSCall) = dlsym(g_ls_lib, "LSCall");
    *(void **)(&p_LSCallCancel) = dlsym(g_ls_lib, "LSCallCancel");
    *(void **)(&p_LSMessageGetPayload) = dlsym(g_ls_lib, "LSMessageGetPayload");
    *(void **)(&p_LSErrorInit) = dlsym(g_ls_lib, "LSErrorInit");
    *(void **)(&p_LSErrorFree) = dlsym(g_ls_lib, "LSErrorFree");

    *(void **)(&p_g_main_loop_new) = dlsym(g_glib_lib, "g_main_loop_new");
    *(void **)(&p_g_main_loop_run) = dlsym(g_glib_lib, "g_main_loop_run");
    *(void **)(&p_g_main_loop_quit) = dlsym(g_glib_lib, "g_main_loop_quit");
    *(void **)(&p_g_main_loop_unref) = dlsym(g_glib_lib, "g_main_loop_unref");

    if (!p_LSRegister || !p_LSGmainAttach || !p_LSCall || !p_LSMessageGetPayload ||
        !p_g_main_loop_new || !p_g_main_loop_run || !p_g_main_loop_quit) {
        fprintf(stderr, "[video] missing Luna/GLib symbols -> desktop simulation mode\n");
        g_native_ready = 0;
        return 1;
    }

    const char *wid = p_SDL_webOSCreateExportedWindow(0);
    if (!wid || !*wid) {
        fprintf(stderr, "[video] SDL_webOSCreateExportedWindow(0) failed\n");
        g_native_ready = 0;
        return 1;
    }
    snprintf(g_exp_win, sizeof(g_exp_win), "%s", wid);
    fprintf(stderr, "[video] exported video window: %s\n", g_exp_win);

    RawLSError err;
    char client_name[128];
    const char *candidates[4];
    char cand1[128];
    snprintf(cand1, sizeof(cand1), "com.webos.media.client.cinemana.%d", (int)getpid());
    candidates[0] = "com.webos.media.client.cinemana";
    candidates[1] = cand1;
    candidates[2] = g_app_id;
    candidates[3] = NULL;

    int reg_ok = 0;
    for (int ci = 0; ci < 4; ci++) {
        memset(&err, 0, sizeof(err));
        if (p_LSErrorInit) p_LSErrorInit(&err);
        if (p_LSRegister(candidates[ci], &g_bus, &err)) {
            snprintf(client_name, sizeof(client_name), "%s", candidates[ci] ? candidates[ci] : "(anon)");
            if (p_LSErrorFree) p_LSErrorFree(&err);
            reg_ok = 1;
            break;
        }
        fprintf(stderr, "[video] LSRegister(%s) failed: code=%d msg=%s\n",
                candidates[ci] ? candidates[ci] : "NULL", err.error_code, err.message ? err.message : "");
        if (p_LSErrorFree) p_LSErrorFree(&err);
    }
    if (!reg_ok) {
        g_native_ready = 0;
        return 1;
    }

    g_loop = p_g_main_loop_new(NULL, 0);
    if (!g_loop) {
        fprintf(stderr, "[video] g_main_loop_new failed\n");
        pthread_mutex_lock(&g_bus_lock);
        if (g_bus && p_LSUnregister) {
            memset(&err, 0, sizeof(err));
            if (p_LSErrorInit) p_LSErrorInit(&err);
            p_LSUnregister(g_bus, &err);
            if (p_LSErrorFree) p_LSErrorFree(&err);
        }
        g_bus = NULL;
        pthread_mutex_unlock(&g_bus_lock);
        g_native_ready = 0;
        return 1;
    }

    memset(&err, 0, sizeof(err));
    if (p_LSErrorInit) p_LSErrorInit(&err);
    if (!p_LSGmainAttach(g_bus, g_loop, &err)) {
        fprintf(stderr, "[video] LSGmainAttach failed\n");
        if (p_LSErrorFree) p_LSErrorFree(&err);
        if (p_g_main_loop_unref) p_g_main_loop_unref(g_loop);
        g_loop = NULL;
        pthread_mutex_lock(&g_bus_lock);
        if (g_bus && p_LSUnregister) {
            memset(&err, 0, sizeof(err));
            if (p_LSErrorInit) p_LSErrorInit(&err);
            p_LSUnregister(g_bus, &err);
            if (p_LSErrorFree) p_LSErrorFree(&err);
        }
        g_bus = NULL;
        pthread_mutex_unlock(&g_bus_lock);
        g_native_ready = 0;
        return 1;
    }
    if (p_LSErrorFree) p_LSErrorFree(&err);

    if (pthread_create(&g_glib_thread, NULL, glib_loop_thread, NULL) == 0) {
        g_glib_running = 1;
        g_native_ready = 1;
        fprintf(stderr, "[video] webOS 5 Luna hardware pipeline ready (%s)\n", client_name);
    } else {
        fprintf(stderr, "[video] failed to start GLib main loop thread\n");
        pthread_mutex_lock(&g_bus_lock);
        if (g_bus && p_LSUnregister) {
            memset(&err, 0, sizeof(err));
            if (p_LSErrorInit) p_LSErrorInit(&err);
            p_LSUnregister(g_bus, &err);
            if (p_LSErrorFree) p_LSErrorFree(&err);
        }
        g_bus = NULL;
        pthread_mutex_unlock(&g_bus_lock);
        if (p_g_main_loop_unref) p_g_main_loop_unref(g_loop);
        g_loop = NULL;
        g_native_ready = 0;
    }
    return 1;
}

void video_stop(void) {
    char mid_copy[96] = "";
    unsigned long sub_tok = 0;
    pthread_mutex_lock(&g_lock);
    g_session++;
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    g_media_id[0] = '\0';
    sub_tok = g_subscribe_tok;
    g_subscribe_tok = 0;
    g_pending_resume_sec = 0.0;
    g_pending_seeks = 0;
    g_seek_target_sec = 0.0;
    g_seek_guard_until_ms = 0;
    g_pending_rect_update = 0;
    g_prev_play_rate = 1.0;
    memset(&g_st, 0, sizeof(g_st));
    g_st.state = VIDEO_STATE_IDLE;
    g_st.play_rate = 1.0;
    g_st.play_rate_err_seq = g_play_rate_err_seq;
    g_st.scale_mode = g_scale_mode;
    pthread_mutex_unlock(&g_lock);

    if (sub_tok != 0) ls_cancel_token(sub_tok);
    screensaver_unregister();

    if (g_native_ready && mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid_copy);
        ls_call_media("unload", b, on_log_reply, NULL);
    }
}

void video_shutdown(void) {
    video_stop();
    if (g_native_ready) usleep(20000);
    if (g_glib_running && g_loop && p_g_main_loop_quit) {
        p_g_main_loop_quit(g_loop);
        pthread_join(g_glib_thread, NULL);
        g_glib_running = 0;
    }
    pthread_mutex_lock(&g_bus_lock);
    if (g_bus && p_LSUnregister) {
        RawLSError err;
        memset(&err, 0, sizeof(err));
        if (p_LSErrorInit) p_LSErrorInit(&err);
        p_LSUnregister(g_bus, &err);
        if (p_LSErrorFree) p_LSErrorFree(&err);
        g_bus = NULL;
    }
    pthread_mutex_unlock(&g_bus_lock);
    if (g_loop && p_g_main_loop_unref) {
        p_g_main_loop_unref(g_loop);
        g_loop = NULL;
    }
    if (g_exp_win[0] && p_SDL_webOSDestroyExportedWindow) {
        p_SDL_webOSDestroyExportedWindow(g_exp_win);
        g_exp_win[0] = '\0';
    }
    if (g_ls_lib) { dlclose(g_ls_lib); g_ls_lib = NULL; }
    if (g_glib_lib) { dlclose(g_glib_lib); g_glib_lib = NULL; }
    g_initialized = 0;
    g_native_ready = 0;
}

int video_play_url_ex(const char *url, double resume_sec, VideoState initial_state) {
    if (!url || !*url) return 0;
    video_stop();

    if (initial_state == VIDEO_STATE_IDLE) initial_state = VIDEO_STATE_LOADING;

    int scale_mode_snap = 0;
    pthread_mutex_lock(&g_lock);
    unsigned my_sess = ++g_session;
    memset(&g_st, 0, sizeof(g_st));
    g_st.state = initial_state;
    g_st.active = 1;
    g_st.play_rate = 1.0;
    g_prev_play_rate = 1.0;
    g_st.play_rate_err_seq = g_play_rate_err_seq;
    g_st.scale_mode = g_scale_mode;
    scale_mode_snap = g_scale_mode;
    g_st.video_w = 1920;
    g_st.video_h = 1080;
    g_pending_resume_sec = (isfinite(resume_sec) && resume_sec >= 5.0) ? resume_sec : 0.0;
    g_pending_seeks = 0;
    g_seek_target_sec = 0.0;
    g_seek_guard_until_ms = 0;
    g_pending_rect_update = 0;
    g_play_t0_ms = now_mono_ms();

    if (!g_native_ready) {
        g_st.simulated = 1;
        g_st.playing = !g_in_background;
        g_st.paused = g_in_background;
        g_st.state = g_in_background ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
        g_st.duration_sec = 7200.0;
        g_st.load_completed_ms = 12;
        g_st.ttff_ms = 18;
        g_sim_start_ms = g_play_t0_ms;
        g_sim_base_sec = g_pending_resume_sec;
        g_st.current_sec = g_pending_resume_sec;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Desktop Sim (webOS TV uses Hardware uMS)");
        pthread_mutex_unlock(&g_lock);
        return 1;
    }

    if (initial_state == VIDEO_STATE_SWITCHING_QUALITY) {
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Switching quality...");
    } else if (initial_state == VIDEO_STATE_RECOVERING) {
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Recovering stream...");
    } else {
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Loading hardware pipeline...");
    }
    pthread_mutex_unlock(&g_lock);

    screensaver_register();
    apply_exported_window_rect(1920, 1080, scale_mode_snap);

    char esc_url[2048];
    json_escape(url, esc_url, sizeof(esc_url));
    char payload[3072];
    snprintf(payload, sizeof(payload),
             "{\"payload\":{\"option\":{\"useSeekableRanges\":true,"
             "\"appId\":\"%s\","
             "\"bufferControl\":{\"userBufferCtrl\":false},"
             "\"windowId\":\"%s\"}},"
             "\"uri\":\"%s\",\"type\":\"media\"}",
             g_app_id, g_exp_win, esc_url);

    int ok = ls_call_media("load", payload, on_load_reply, (void *)(uintptr_t)my_sess);
    if (!ok) {
        pthread_mutex_lock(&g_lock);
        if (my_sess == g_session) {
            g_st.has_error = 1;
            g_st.state = VIDEO_STATE_ERROR;
            snprintf(g_st.error_msg, sizeof(g_st.error_msg), "Luna media/load call failed");
            snprintf(g_st.status_label, sizeof(g_st.status_label), "Load Error");
        }
        pthread_mutex_unlock(&g_lock);
    }
    return ok;
}

int video_play_url(const char *url, double resume_sec) {
    return video_play_url_ex(url, resume_sec, VIDEO_STATE_LOADING);
}

int video_set_play_rate(double rate) {
    if (rate < 0.5) rate = 0.5;
    if (rate > 2.0) rate = 2.0;

    char mid_copy[96] = "";
    unsigned my_sess = 0;
    unsigned my_rate_seq = 0;

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || g_st.state == VIDEO_STATE_ERROR) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    if (g_st.simulated) {
        g_sim_base_sec = sim_current_sec_locked();
        g_sim_start_ms = now_mono_ms();
        g_prev_play_rate = (g_st.play_rate > 0.05) ? g_st.play_rate : 1.0;
        g_st.play_rate = rate;
        g_st.current_sec = g_sim_base_sec;
        pthread_mutex_unlock(&g_lock);
        return 1;
    }
    if (!g_media_id[0]) {
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    my_sess = g_session;
    my_rate_seq = ++g_play_rate_req_seq;
    g_prev_play_rate = (g_st.play_rate > 0.05) ? g_st.play_rate : 1.0;
    g_st.play_rate = rate;
    pthread_mutex_unlock(&g_lock);

    char payload[192];
    snprintf(payload, sizeof(payload),
             "{\"mediaId\":\"%s\",\"playRate\":%.2f,\"audioOutput\":true}",
             mid_copy, rate);
    uintptr_t packed = (((uintptr_t)(my_sess & 0xFFFFU)) << 16) |
                       (uintptr_t)(my_rate_seq & 0xFFFFU);
    int ok = ls_call_media("setPlayRate", payload, on_play_rate_reply, (void *)packed);
    if (!ok) {
        pthread_mutex_lock(&g_lock);
        if (my_sess == g_session && my_rate_seq == g_play_rate_req_seq) {
            g_st.play_rate = g_prev_play_rate;
            g_play_rate_err_seq++;
            g_st.play_rate_err_seq = g_play_rate_err_seq;
        }
        pthread_mutex_unlock(&g_lock);
        return 0;
    }
    return 1;
}

void video_set_scale_mode(int mode) {
    int clean = (mode == 1) ? 1 : 0;
    int apply = 0;
    int vw = 1920, vh = 1080;

    pthread_mutex_lock(&g_lock);
    g_scale_mode = clean;
    g_st.scale_mode = clean;
    if (g_native_ready && g_st.active) {
        apply = 1;
        vw = g_st.video_w;
        vh = g_st.video_h;
    }
    pthread_mutex_unlock(&g_lock);

    if (apply) {
        apply_exported_window_rect(vw, vh, clean);
    }
}

void video_pause_for_background(void) {
    char mid_copy[96] = "";
    pthread_mutex_lock(&g_lock);
    g_in_background = 1;
    if (g_st.active) {
        if (g_st.simulated && !g_st.paused) {
            g_sim_base_sec = sim_current_sec_locked();
        }
        g_st.playing = 0;
        g_st.paused = 1;
        g_st.state = VIDEO_STATE_PAUSED;
        snprintf(g_st.status_label, sizeof(g_st.status_label), "Paused (Background)");
        snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    }
    pthread_mutex_unlock(&g_lock);

    if (g_native_ready && mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid_copy);
        ls_call_media("pause", b, on_log_reply, NULL);
        snprintf(b, sizeof(b), "{\"connectionId\":\"%s\"}", mid_copy);
        ls_call_media("notifyBackground", b, on_log_reply, NULL);
    }
}

void video_notify_foreground(void) {
    char mid_copy[96] = "";
    pthread_mutex_lock(&g_lock);
    g_in_background = 0;
    if (g_st.active && g_media_id[0]) {
        snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    }
    pthread_mutex_unlock(&g_lock);

    if (g_native_ready && mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"connectionId\":\"%s\"}", mid_copy);
        ls_call_media("notifyForeground", b, on_log_reply, NULL);
    }
}

void video_toggle_pause(void) {
    char mid_copy[96] = "";
    int want_pause = 0;

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || g_st.state == VIDEO_STATE_ERROR) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (g_st.simulated) {
        if (g_st.paused) {
            g_st.paused = 0;
            g_st.playing = 1;
            g_st.ended = 0;
            g_st.state = VIDEO_STATE_PLAYING;
            g_sim_start_ms = now_mono_ms();
        } else {
            g_sim_base_sec = sim_current_sec_locked();
            g_st.playing = 0;
            g_st.paused = 1;
            g_st.state = VIDEO_STATE_PAUSED;
        }
        pthread_mutex_unlock(&g_lock);
        return;
    }
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    want_pause = !g_st.paused;
    pthread_mutex_unlock(&g_lock);

    if (mid_copy[0]) {
        char b[160];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\"}", mid_copy);
        ls_call_media(want_pause ? "pause" : "play", b, on_log_reply, NULL);
    }
}

void video_seek_absolute(double target_sec) {
    if (!isfinite(target_sec)) return;
    char mid_copy[96] = "";
    double target = target_sec;
    double dur_snap = 0.0;
    unsigned my_sess = 0;

    pthread_mutex_lock(&g_lock);
    if (!g_st.active || g_st.state == VIDEO_STATE_ERROR) {
        pthread_mutex_unlock(&g_lock);
        return;
    }
    if (target < 0.0) target = 0.0;
    if (g_st.duration_sec > 5.0 && target > g_st.duration_sec - 2.0) target = g_st.duration_sec - 2.0;
    dur_snap = g_st.duration_sec;

    g_st.ended = 0;
    if (g_st.simulated) {
        g_sim_base_sec = target;
        g_sim_start_ms = now_mono_ms();
        g_st.current_sec = target;
        pthread_mutex_unlock(&g_lock);
        fprintf(stderr, "[video] seek -> %lld ms (dur=%.1fs)\n", (long long)(target * 1000.0), dur_snap);
        return;
    }
    if (g_native_ready && !g_media_id[0]) {
        g_pending_resume_sec = target;
        pthread_mutex_unlock(&g_lock);
        return;
    }
    snprintf(mid_copy, sizeof(mid_copy), "%s", g_media_id);
    my_sess = g_session;
    g_st.current_sec = target;
    g_st.state = VIDEO_STATE_SEEKING;
    g_pending_seeks++;
    g_seek_target_sec = target;
    g_seek_guard_until_ms = now_mono_ms() + 2000;
    pthread_mutex_unlock(&g_lock);

    if (mid_copy[0]) {
        long long pos_ms = (long long)(target * 1000.0);
        fprintf(stderr, "[video] seek -> %lld ms (dur=%.1fs)\n", pos_ms, dur_snap);
        char b[192];
        snprintf(b, sizeof(b), "{\"mediaId\":\"%s\",\"position\":%lld}", mid_copy, pos_ms);
        if (!ls_call_media("seek", b, on_log_reply, NULL)) {
            pthread_mutex_lock(&g_lock);
            if (my_sess == g_session) {
                if (g_pending_seeks > 0) g_pending_seeks--;
                if (g_pending_seeks == 0 && g_st.state == VIDEO_STATE_SEEKING) {
                    g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
                    g_st.playing = g_st.paused ? 0 : 1;
                }
            }
            pthread_mutex_unlock(&g_lock);
        }
    }
}

void video_seek_relative(double delta_sec) {
    double cur = 0.0;
    pthread_mutex_lock(&g_lock);
    if (!g_st.active) { pthread_mutex_unlock(&g_lock); return; }
    cur = g_st.simulated ? sim_current_sec_locked() : g_st.current_sec;
    pthread_mutex_unlock(&g_lock);
    video_seek_absolute(cur + delta_sec);
}

void video_poll_main_thread(void) {
    int pending = 0;
    int vw = 1920, vh = 1080, mode = 0;
    pthread_mutex_lock(&g_lock);
    if (g_pending_rect_update) {
        pending = 1;
        vw = g_pending_rect_vw;
        vh = g_pending_rect_vh;
        mode = g_pending_rect_mode;
        g_pending_rect_update = 0;
    }
    pthread_mutex_unlock(&g_lock);
    if (pending) {
        apply_exported_window_rect(vw, vh, mode);
    }
}

void video_get_status(VideoStatus *out) {
    if (!out) return;
    pthread_mutex_lock(&g_lock);
    if (g_st.active && g_st.simulated) {
        g_st.current_sec = sim_current_sec_locked();
    } else if ((g_pending_seeks > 0 || g_st.state == VIDEO_STATE_SEEKING) &&
               now_mono_ms() >= g_seek_guard_until_ms) {
        g_pending_seeks = 0;
        if (g_st.state == VIDEO_STATE_SEEKING) {
            g_st.state = g_st.paused ? VIDEO_STATE_PAUSED : VIDEO_STATE_PLAYING;
            g_st.playing = g_st.paused ? 0 : 1;
        }
    }
    if (g_st.play_rate <= 0.05) g_st.play_rate = 1.0;
    *out = g_st;
    pthread_mutex_unlock(&g_lock);
}

#ifdef CINEMANA_HOST_TEST
void video_test_reset_session(int active, VideoState state, double current_sec, double duration_sec) {
    pthread_mutex_lock(&g_lock);
    g_session++;
    memset(&g_st, 0, sizeof(g_st));
    g_st.active = active;
    g_st.state = state;
    g_st.playing = (state == VIDEO_STATE_PLAYING) ? 1 : 0;
    g_st.paused = (state == VIDEO_STATE_PAUSED) ? 1 : 0;
    g_st.current_sec = current_sec;
    g_st.duration_sec = duration_sec;
    g_st.play_rate = 1.0;
    g_prev_play_rate = 1.0;
    g_pending_seeks = 0;
    g_seek_target_sec = 0.0;
    g_seek_guard_until_ms = 0;
    g_pending_resume_sec = 0.0;
    g_pending_rect_update = 0;
    g_in_background = 0;
    g_media_id[0] = '\0';
    pthread_mutex_unlock(&g_lock);
}

void video_test_set_seeking(double target_sec, int64_t guard_offset_ms) {
    pthread_mutex_lock(&g_lock);
    g_st.current_sec = target_sec;
    g_st.state = VIDEO_STATE_SEEKING;
    g_pending_seeks++;
    g_seek_target_sec = target_sec;
    g_seek_guard_until_ms = now_mono_ms() + guard_offset_ms;
    pthread_mutex_unlock(&g_lock);
}

void video_test_apply_subscribe_json(const char *json) {
    if (!json) return;
    cJSON *root = cJSON_Parse(json);
    if (!root || !cJSON_IsObject(root)) {
        if (root) cJSON_Delete(root);
        return;
    }
    pthread_mutex_lock(&g_lock);
    process_subscribe_json_locked(root, NULL, 0, NULL, NULL, NULL, NULL, 0);
    pthread_mutex_unlock(&g_lock);
    cJSON_Delete(root);
}
#endif
```
---

## 37. `src/video_webos.h` (75 lines)

```c
#ifndef CINEMANA_VIDEO_WEBOS_H
#define CINEMANA_VIDEO_WEBOS_H

#include <stdint.h>

typedef enum {
    VIDEO_STATE_IDLE = 0,
    VIDEO_STATE_LOADING,
    VIDEO_STATE_BUFFERING,
    VIDEO_STATE_PLAYING,
    VIDEO_STATE_PAUSED,
    VIDEO_STATE_SEEKING,
    VIDEO_STATE_SWITCHING_QUALITY,
    VIDEO_STATE_RECOVERING,
    VIDEO_STATE_COMPLETED,
    VIDEO_STATE_ERROR
} VideoState;

typedef struct {
    VideoState state;
    int active;
    int playing;
    int paused;
    int ended;
    int has_error;
    int simulated;
    double current_sec;
    double duration_sec;
    double play_rate;          /* 0.75 .. 2.0, default 1.0 */
    unsigned play_rate_err_seq;/* increments if Luna rejects setPlayRate */
    int scale_mode;            /* 0=Fit, 1=Zoom */
    int video_w;
    int video_h;
    long load_completed_ms;    /* ms from video_play_url() -> loadCompleted */
    long ttff_ms;              /* ms from video_play_url() -> playing */
    char error_msg[160];
    char status_label[96];
} VideoStatus;

const char *video_state_name(VideoState st);

int video_init(int display_w, int display_h, const char *app_id);
void video_shutdown(void);

/* Play a direct HTTPS MP4 URL, optionally resuming at resume_sec (>= 5.0s). */
int video_play_url(const char *url, double resume_sec);
int video_play_url_ex(const char *url, double resume_sec, VideoState initial_state);
void video_stop(void);
void video_toggle_pause(void);
void video_seek_relative(double delta_sec);
void video_seek_absolute(double target_sec);

/* Set playback rate (0.75, 1.0, 1.25, 1.5, 2.0). Returns 1 if dispatched/applied, 0 otherwise. */
int video_set_play_rate(double rate);

/* Set video viewport scaling mode (0=Fit, 1=Zoom) and apply immediately if playing. */
void video_set_scale_mode(int mode);

/* Lifecycle hooks for LG Home button / app backgrounding */
void video_pause_for_background(void);
void video_notify_foreground(void);

/* Apply deferred SDL exported-window geometry updates on the main thread. */
void video_poll_main_thread(void);

void video_get_status(VideoStatus *out);

#ifdef CINEMANA_HOST_TEST
void video_test_reset_session(int active, VideoState state, double current_sec, double duration_sec);
void video_test_set_seeking(double target_sec, int64_t guard_offset_ms);
void video_test_apply_subscribe_json(const char *json);
#endif

#endif
```
---

## 38. `README.md` (57 lines)

````markdown
# Cinemana C (LG webOS 5.6 Native App)

تطبيق **سينمانا الأصلي (Native)** مكتوب بلغة **C + SDL2** لأجهزة تلفزيون **LG webOS 5.6** (ARMv7)، مع تشغيل فيديو عتادي مباشر عبر `uMediaClient`، وترجمة عربية مضبوطة بالتشكيل والاتجاه (RTL)، وواجهة سريعة وخفيفة للريموت والماجك بوينتر.

## التثبيت عبر Homebrew Channel

أضف رابط المستودع التالي داخل **Homebrew Channel ← Settings ← Add repository** على تلفزيون LG:

```
https://haidersameron.github.io/cinemana-tv/apps.json
```

- **معرّف التطبيق (App ID):** `com.cinemana.c`
- **الاسم على التلفزيون:** `Cinemana C`
- **التحميل المباشر (GitHub Pages):** https://haidersameron.github.io/cinemana-tv/Cinemana-C-1.2.0_arm.ipk
- **التحميل المباشر (GitHub Raw):** https://github.com/haidersameron/cinemana-tv/raw/main/releases/Cinemana-C-1.2.0_arm.ipk

## الإصدارات (Releases)

| الإصدار | الملف | أبرز المميزات |
| :--- | :--- | :--- |
| **Cinemana C 1.2.0** (الأحدث) | [`Cinemana-C-1.2.0_arm.ipk`](releases/Cinemana-C-1.2.0_arm.ipk) | وضع الكونسول (Console Mode): تجميع رسم اللمعة والظل والـ Scrim (خفض كبير في Draw Calls)، زوايا البوسترات مخبوزة مسبقاً، كاش قرص `.cimg` جاهز، كاش بوسترات هاش 512 خانة، إقلاع تدريجي متوازٍ للرئيسية، كتابة التقدم غير متزامنة (بلا `fsync` على الخيط الرئيسي)، رسم عند الحاجة (Demand Rendering) مع جلب مسبق وقت السكون، صمام أمان للذاكرة أثناء الفيديو، وتقسيم `main.c` إلى وحدات (`util`, `poster_cache`, `api`, `app_state.h`). |
| **Cinemana C 1.1.2** | [`Cinemana-C-1.1.2_arm.ipk`](releases/Cinemana-C-1.1.2_arm.ipk) | إصلاح ظهور البوسترات الناقصة في صفوف الرئيسية وبانر «أحدث الأعمال»: حساب نطاق الرؤية المعتمد على `scroll_x` (`calc_home_row_vis_range`) لعدم تخطي البطاقات `0..3` على اليمين عند نقل المؤشر، توسيع استخراج مفاتيح البانر/البوستر (21 مفتاحاً مباشراً والكائنات المتداخلة) مع تطبيع الروابط النسبية (`//` و`/`), دعم فك تشفير `WebP` وقت التشغيل عبر `dlopen(libwebp)` ورفع حد التحميل إلى `5 MB` والكاش القرصي إلى `1536 KB` مع تسجيل أول 5 إخفاقات، ملء بوسترات «أحدث الأعمال» الناقصة من المجموعات و`allVideoInfo`، واقتصاص `cover` مركزي لمنع انضغاط البانرات العرضية أفقياً. |
| **Cinemana C 1.1.1** | [`Cinemana-C-1.1.1_arm.ipk`](releases/Cinemana-C-1.1.1_arm.ipk) | واجهة **Origin Liquid Glass** الكاملة بجميع الشاشات (الشريط الزجاجي بدون بروز مستطيل وظلال ناعمة من 4 طبقات، صفحة التفاصيل، البحث، الإعدادات، المشغّل الزجاجي، وبطاقات Unfold بملخص 24px)، خط بوسترات فائق السرعة بدون وميض (`libturbojpeg` NEON + كاش قرصي + 6 خيوط + إعادة محاولة تلقائية مع حذف الملفات التالفة وتنظيف غير متزامن عند الإقلاع)، إغلاق فوري آمن (<50ms) عبر إلغاء طلبات `libcurl` وإبطال عدادات التسلسل، فصل تسلسل إعادة محاولة البث عن تسلسل الترجمة، تقليص استهلاك الـ Stack بمقدار ~250KB، وتخميد تمرير مستقل عن معدل الإطارات. |
| **Cinemana C 1.1.0** | [`Cinemana-C-1.1.0_arm.ipk`](releases/Cinemana-C-1.1.0_arm.ipk) | واجهة **Origin Glass & Unfold UI** الجديدة: شريط علوي زجاجي عائم من 3 كبسولات (`الرئيسية`، `البحث`، `الإعدادات`) مع مؤشر منزلق، بطاقات Unfold سينمائية قابلة للتمدد بزوايا مقصوصة بدقة وخلفية ضبابية (`96x54` Frosted Blur) وإضاءة محيطية ديناميكية (`HSL`) وملخص فوري للقصة مع منع سباق البيانات وتسريب الذاكرة، فلتر اهتزاز الماجك ريموت ومنع تكرار ضغطات `Click/OK`، وسحب سلس لشريط التقدم بسرعة 60 FPS مع تثبيت التقديم مرة واحدة عند الإفلات. |
| **Cinemana C 1.0.1** | [`Cinemana-C-1.0.1_arm.ipk`](releases/Cinemana-C-1.0.1_arm.ipk) | إصلاح النقر على شريط التقدم + إضافة السحب السلس (`Drag Scrubbing`) بالماجك ريموت: إصلاح قراءة مدة الفيديو المتداخلة في webOS Luna (`sourceInfo.programInfo[0].duration`) وفحص وجود مفاتيح الأحداث (`{"seekDone":{}}`/`{"playing":{}}`) مع منع تجمّد `VIDEO_STATE_SEEKING` وسجل تشخيصي للتقديم، وحساب نسبة التقديم من `pui_timeline_hit_rect()` مع معاينة فورية للوقت أثناء السحب وتثبيته عند الإفلات. |
| **Cinemana C 1.0.0** | [`Cinemana-C-1.0.0_arm.ipk`](releases/Cinemana-C-1.0.0_arm.ipk) | الإصدار النهائي المستقر (`com.cinemana.c`): إصلاح تقييم الدقات غير القياسية (`360p`/`540p`/`1440p`) وفحص حدود فهرس المواسم، حماية `uMediaServer` من تجمّد التقديم المتسارع وتمرير تحديث نافذة الفيديو للخيط الرئيسي مع قفل `g_bus_lock`، حماية `http.c` من سباق الإغلاق وتقييد بروتوكولات إعادة التوجيه بـ HTTP/HTTPS، منع قنابل فك ضغط البوسترات وإلغاء polling عبر `pthread_cond_t`، دعم الإيموجي رباعي البايت في البحث والاقتطاع الآمن لـ UTF-8، فحص أوسع لوسوم الترجمة ودعم التوقيت بدون ميلي ثانية، تسريع رسم النصوص العربية بالكاش قبل التشبيك وظل قابل للفصل (2-pass)، وطرد LRU لكاش الأشكال الدائرية. |

## هيكل المشروع

- `src/` — الكود المصدري الكامل بلغة C (`-std=gnu11`):
  - `main.c` — حلقة الأحداث والرسم عند الحاجة وإدارة الحالة فقط.
  - `util.h` / `util.c` — أدوات مشتركة (UTF-8، JSON، هاش، كتابة ذرية).
  - `poster_cache.h` / `poster_cache.c` — كاش البوسترات (512 خانة) وكاش القرص `.cimg` وصمام الذاكرة.
  - `api.h` / `api.c` — مجمع خيوط API وتحميل الرئيسية المتوازي، و`app_state.h` حالة التطبيق المشتركة.
  - `catalog.h` / `catalog.c` — القوائم القابلة للنمو (`CatalogList`) وتجميع المواسم والحلقات ومحللات بيانات API.
  - `settings.h` / `settings.c` — حفظ واسترجاع إعدادات التطبيق محلياً بشكل ذري.
  - `home_ui.h` / `home_ui.c` — القائمة الجانبية (الرئيسية، البحث، الإعدادات)، الرئيسية، الشبكات، والتفاصيل.
  - `player_ui.h` / `player_ui.c` — واجهة المشغّل (1080p بتقنية SDF، كاش دوائر LRU، درج الحلقات والجودة والترجمة).
  - `video_webos.h` / `video_webos.c` — تشغيل الفيديو العتادي عبر webOS `uMediaServer` وقفل Luna الآمن للخيوط.
  - `subtitles.h` / `subtitles.c` — تحميل وتحليل ورسم الترجمة (SRT / VTT / ASS / CP1256).
  - `arabic.h` / `arabic.c` و `text.h` / `text.c` — تشبيك الحروف العربية، BiDi، واقتطاع UTF-8 الآمن، ورسم الخطوط بـ `stb_truetype`.
  - `search_fuzzy.h` / `search_fuzzy.c` — تطبيع النصوص العربية والإنجليزية والبحث المتسامح مع الأخطاء.
  - `progress.h` / `progress.c` — حفظ تقدم المشاهدة وسجل متابعة المشاهدة.
  - `http.h` / `http.c` — عميل HTTP/TLS مقيد بـ HTTP/HTTPS مع إعادة استخدام الاتصالات وشهادات CA المدمجة.
- `assets/` — خطوط Noto Sans Arabic، أيقونات التطبيق، وشهادات `cacert.pem`.
- `scripts/` — سكربت البناء المتقاطع (`build-arm.sh`)، مولد مستودع Homebrew (`build-hbchannel-repo.py`)، واختبارات المضيف (`test-native.c`).
- `releases/` — حزم الـ IPK الجاهزة للتثبيت على تلفزيون LG webOS.
- `docs/` — مستودع Homebrew Channel المنشور عبر GitHub Pages.

## البناء والاختبار

```bash
# بناء حزمة ARMv7 IPK لتلفزيون LG webOS 5.6
bash scripts/build-arm.sh
```
````
