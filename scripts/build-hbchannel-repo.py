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
