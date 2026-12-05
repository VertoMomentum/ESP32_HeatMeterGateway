#!/usr/bin/env python3
"""
Static site builder for the ESP32_HeatMeterGateway WebSerial flasher.
Assembles the GitHub Pages output directory with docs/index.html, per-release
factory binaries and manifests, versions.json, and a backward-compatible root manifest.json.
Uses Python standard library and GitHub CLI (gh) only.
"""

import argparse
from datetime import datetime, timezone
import json
import os
import shutil
import subprocess
import sys
from typing import Callable, Dict, List, Optional, Tuple


PROJECT_NAME = "Landis+Gyr Ultraheat T550 Gateway"
DEFAULT_MAX_RELEASES = 10
CHIP_ASSETS: Tuple[Tuple[str, str], ...] = (
    ("ESP32-C3", "firmware-esp32-c3-factory.bin"),
    ("ESP32-S3", "firmware-esp32-s3-factory.bin"),
)


def is_safe_tag(tag: str) -> bool:
    """Validate that a Git release tag is safe to use as a single directory name."""
    if not tag or tag in (".", ".."):
        return False
    if "/" in tag or "\\" in tag or ".." in tag:
        return False
    return all(ord(ch) >= 32 for ch in tag)


def sort_releases_newest_first(releases: List[Dict]) -> List[Dict]:
    """Return releases sorted newest first by published_at (falling back to created_at)."""
    return sorted(
        releases,
        key=lambda rel: (
            rel.get("published_at") or rel.get("created_at") or "",
            rel.get("tag_name") or "",
        ),
        reverse=True,
    )


def find_local_factory_assets(local_dir: Optional[str]) -> List[Tuple[str, str]]:
    """Discover supported non-empty factory binaries present in a local directory."""
    if not local_dir or not os.path.isdir(local_dir):
        return []

    found: List[Tuple[str, str]] = []
    for chip_family, asset_name in CHIP_ASSETS:
        candidate = os.path.join(local_dir, asset_name)
        if os.path.isfile(candidate) and os.path.getsize(candidate) > 0:
            found.append((chip_family, asset_name))
    return found


def find_release_factory_assets(
    release: Dict, local_dir: Optional[str] = None
) -> List[Tuple[str, str]]:
    """Return supported (chip_family, asset_name) pairs available for a release."""
    asset_names = {
        asset.get("name")
        for asset in (release.get("assets") or [])
        if isinstance(asset, dict) and asset.get("name")
    }
    local_asset_names = {
        asset_name for _, asset_name in find_local_factory_assets(local_dir)
    }
    combined_names = asset_names | local_asset_names

    matched: List[Tuple[str, str]] = []
    for chip_family, asset_name in CHIP_ASSETS:
        if asset_name in combined_names:
            matched.append((chip_family, asset_name))
    return matched


def select_releases(
    releases: List[Dict],
    max_releases: int = DEFAULT_MAX_RELEASES,
    local_tag: Optional[str] = None,
    local_dir: Optional[str] = None,
) -> List[Tuple[Dict, List[Tuple[str, str]]]]:
    """
    Filter non-draft releases that provide at least one supported factory binary,
    sorted newest first and capped at max_releases.
    """
    candidates = [rel for rel in releases if isinstance(rel, dict)]

    # If a freshly tagged release is not yet visible in the API response, synthesize
    # an entry from the locally built binaries (unless it already exists, e.g. as a draft).
    if local_tag and is_safe_tag(local_tag):
        existing_tags = {rel.get("tag_name") for rel in candidates}
        if local_tag not in existing_tags:
            local_assets = find_local_factory_assets(local_dir)
            if local_assets:
                now_utc = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
                candidates.append(
                    {
                        "tag_name": local_tag,
                        "name": local_tag,
                        "draft": False,
                        "prerelease": "-" in local_tag,
                        "published_at": now_utc,
                        "assets": [{"name": name} for _, name in local_assets],
                    }
                )

    selected: List[Tuple[Dict, List[Tuple[str, str]]]] = []
    seen_tags = set()

    for release in sort_releases_newest_first(candidates):
        if len(selected) >= max_releases:
            break
        if release.get("draft"):
            continue

        tag = release.get("tag_name") or ""
        if not is_safe_tag(tag) or tag in seen_tags:
            continue

        tag_local_dir = local_dir if (local_tag and tag == local_tag) else None
        matched_assets = find_release_factory_assets(release, local_dir=tag_local_dir)
        if not matched_assets:
            continue

        seen_tags.add(tag)
        selected.append((release, matched_assets))

    return selected


def build_manifest(
    version: str,
    chip_assets: List[Tuple[str, str]],
    path_prefix: str = "",
) -> Dict:
    """Build an ESP Web Tools manifest dictionary for the given version and chips."""
    builds = []
    for chip_family, asset_name in chip_assets:
        builds.append(
            {
                "chipFamily": chip_family,
                "parts": [
                    {
                        "path": f"{path_prefix}{asset_name}",
                        "offset": 0,
                    }
                ],
            }
        )

    return {
        "name": PROJECT_NAME,
        "version": version,
        "new_install_prompt_erase": True,
        "builds": builds,
    }


def write_json_file(file_path: str, payload: object) -> None:
    """Write formatted JSON with a trailing newline."""
    with open(file_path, "w", encoding="utf-8") as f:
        json.dump(payload, f, indent=2)
        f.write("\n")


def fetch_github_releases(repo: str, max_pages: int = 5) -> List[Dict]:
    """Fetch repository releases via the GitHub CLI (newest first)."""
    all_releases: List[Dict] = []
    for page in range(1, max_pages + 1):
        endpoint = f"repos/{repo}/releases?per_page=100&page={page}"
        proc = subprocess.run(
            ["gh", "api", endpoint],
            capture_output=True,
            text=True,
            check=False,
        )
        if proc.returncode != 0:
            raise RuntimeError(
                f"Failed to fetch releases from '{endpoint}': {proc.stderr.strip()}"
            )

        page_data = json.loads(proc.stdout or "[]")
        if not isinstance(page_data, list):
            raise RuntimeError(f"Unexpected GitHub API response format for '{endpoint}'")

        all_releases.extend(page_data)
        if len(page_data) < 100:
            break

    return all_releases


def download_release_asset(
    repo: str, tag: str, asset_name: str, dest_dir: str
) -> str:
    """Download a single firmware asset from a GitHub Release via gh CLI."""
    proc = subprocess.run(
        [
            "gh",
            "release",
            "download",
            tag,
            "--repo",
            repo,
            "--pattern",
            asset_name,
            "--dir",
            dest_dir,
            "--clobber",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"Failed to download '{asset_name}' for release '{tag}': {proc.stderr.strip()}"
        )

    dest_path = os.path.join(dest_dir, asset_name)
    if not os.path.isfile(dest_path) or os.path.getsize(dest_path) == 0:
        raise RuntimeError(
            f"Downloaded asset '{asset_name}' for release '{tag}' is missing or empty"
        )
    return dest_path


def assemble_pages_site(
    docs_dir: str,
    output_dir: str,
    releases: List[Dict],
    download_asset_fn: Callable[[str, str, str], str],
    max_releases: int = DEFAULT_MAX_RELEASES,
    local_tag: Optional[str] = None,
    local_dir: Optional[str] = None,
) -> List[Dict]:
    """
    Assemble the complete GitHub Pages directory with index.html, per-release
    factory binaries and manifests, versions.json, and root manifest.json.
    """
    index_src = os.path.join(docs_dir, "index.html")
    if not os.path.isfile(index_src):
        raise FileNotFoundError(f"Missing required flasher page: {index_src}")

    if os.path.exists(output_dir):
        shutil.rmtree(output_dir)
    os.makedirs(output_dir, exist_ok=True)

    shutil.copyfile(index_src, os.path.join(output_dir, "index.html"))

    selected = select_releases(
        releases,
        max_releases=max_releases,
        local_tag=local_tag,
        local_dir=local_dir,
    )

    versions: List[Dict] = []
    assets_by_tag: Dict[str, List[Tuple[str, str]]] = {}

    for release, matched_assets in selected:
        tag = release["tag_name"]
        release_dir = os.path.join(output_dir, "firmware", tag)
        os.makedirs(release_dir, exist_ok=True)

        bundled_assets: List[Tuple[str, str]] = []
        for chip_family, asset_name in matched_assets:
            dest_path = os.path.join(release_dir, asset_name)
            local_candidate = (
                os.path.join(local_dir, asset_name)
                if (local_tag and tag == local_tag and local_dir)
                else None
            )

            if (
                local_candidate
                and os.path.isfile(local_candidate)
                and os.path.getsize(local_candidate) > 0
            ):
                shutil.copyfile(local_candidate, dest_path)
            else:
                download_asset_fn(tag, asset_name, release_dir)

            if os.path.isfile(dest_path) and os.path.getsize(dest_path) > 0:
                bundled_assets.append((chip_family, asset_name))

        if not bundled_assets:
            shutil.rmtree(release_dir, ignore_errors=True)
            continue

        release_manifest = build_manifest(version=tag, chip_assets=bundled_assets)
        write_json_file(os.path.join(release_dir, "manifest.json"), release_manifest)

        version_entry = {
            "tag": tag,
            "name": release.get("name") or tag,
            "prerelease": bool(release.get("prerelease", False)),
            "publishedAt": release.get("published_at") or release.get("created_at") or "",
            "manifest": f"firmware/{tag}/manifest.json",
            "chips": [chip for chip, _ in bundled_assets],
        }
        versions.append(version_entry)
        assets_by_tag[tag] = bundled_assets

    write_json_file(os.path.join(output_dir, "versions.json"), versions)

    # Root manifest.json points to the latest stable release, falling back to latest prerelease.
    default_entry = next((entry for entry in versions if not entry["prerelease"]), None)
    if default_entry is None and versions:
        default_entry = versions[0]

    root_manifest_path = os.path.join(output_dir, "manifest.json")
    if default_entry is not None:
        default_tag = default_entry["tag"]
        root_manifest = build_manifest(
            version=default_tag,
            chip_assets=assets_by_tag[default_tag],
            path_prefix=f"firmware/{default_tag}/",
        )
        write_json_file(root_manifest_path, root_manifest)
    else:
        fallback_manifest = os.path.join(docs_dir, "manifest.json")
        if os.path.isfile(fallback_manifest):
            shutil.copyfile(fallback_manifest, root_manifest_path)

    return versions


def parse_args(argv: Optional[List[str]] = None) -> argparse.Namespace:
    """Parse CLI arguments."""
    parser = argparse.ArgumentParser(
        description="Assemble the WebSerial flasher static site for GitHub Pages."
    )
    parser.add_argument(
        "--repo",
        default=os.environ.get("GITHUB_REPOSITORY", ""),
        help="GitHub repository in 'owner/name' format (defaults to GITHUB_REPOSITORY).",
    )
    parser.add_argument(
        "--docs-dir",
        default="docs",
        help="Path to the docs directory containing index.html.",
    )
    parser.add_argument(
        "--output-dir",
        default="pages-site",
        help="Output directory for the assembled GitHub Pages site.",
    )
    parser.add_argument(
        "--max-releases",
        type=int,
        default=DEFAULT_MAX_RELEASES,
        help="Maximum number of recent releases to bundle (default: 10).",
    )
    parser.add_argument(
        "--local-tag",
        default=None,
        help="Tag name for freshly built local binaries (optional).",
    )
    parser.add_argument(
        "--local-dir",
        default=None,
        help="Directory containing freshly built factory binaries for --local-tag (optional).",
    )
    parser.add_argument(
        "--releases-json",
        default=None,
        help="Optional local JSON file containing GitHub releases payload (for offline testing).",
    )
    return parser.parse_args(argv)


def main(argv: Optional[List[str]] = None) -> int:
    """CLI entrypoint."""
    args = parse_args(argv)

    if args.max_releases < 1:
        print("Error: --max-releases must be at least 1.", file=sys.stderr)
        return 1

    if args.releases_json:
        with open(args.releases_json, "r", encoding="utf-8") as f:
            releases = json.load(f)
    else:
        if not args.repo:
            print(
                "Error: --repo (or GITHUB_REPOSITORY env var) is required when fetching from GitHub.",
                file=sys.stderr,
            )
            return 1
        releases = fetch_github_releases(args.repo)

    def _download(tag: str, asset_name: str, dest_dir: str) -> str:
        return download_release_asset(args.repo, tag, asset_name, dest_dir)

    versions = assemble_pages_site(
        docs_dir=args.docs_dir,
        output_dir=args.output_dir,
        releases=releases,
        download_asset_fn=_download,
        max_releases=args.max_releases,
        local_tag=args.local_tag,
        local_dir=args.local_dir,
    )

    print(
        f"[web-flasher] Assembled {len(versions)} release(s) into '{args.output_dir}'."
    )
    for entry in versions:
        kind = "pre-release" if entry["prerelease"] else "stable"
        chips = ", ".join(entry["chips"])
        print(f"  - {entry['tag']} ({kind}): {chips}")

    return 0


if __name__ == "__main__":
    sys.exit(main())
