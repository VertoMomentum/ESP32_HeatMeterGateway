#!/usr/bin/env python3
"""Unit tests for scripts/build_web_flasher.py."""

import json
import os
import tempfile
import unittest

import build_web_flasher as bwf


def make_release(
    tag: str,
    published_at: str,
    assets=None,
    prerelease: bool = False,
    draft: bool = False,
    name: str = None,
):
    return {
        "tag_name": tag,
        "name": name if name is not None else tag,
        "prerelease": prerelease,
        "draft": draft,
        "published_at": published_at,
        "assets": [{"name": a} for a in (assets or [])],
    }


class TestBuildWebFlasher(unittest.TestCase):
    def test_is_safe_tag(self):
        self.assertTrue(bwf.is_safe_tag("v1.5.0"))
        self.assertTrue(bwf.is_safe_tag("v1.5.0-rc8"))
        self.assertTrue(bwf.is_safe_tag("v2.0.0-beta.1"))

        self.assertFalse(bwf.is_safe_tag(""))
        self.assertFalse(bwf.is_safe_tag("."))
        self.assertFalse(bwf.is_safe_tag(".."))
        self.assertFalse(bwf.is_safe_tag("../escape"))
        self.assertFalse(bwf.is_safe_tag("v1.0/sub"))
        self.assertFalse(bwf.is_safe_tag("v1.0\\sub"))
        self.assertFalse(bwf.is_safe_tag("v1.0\n"))

    def test_select_releases_filters_drafts_assets_and_limits_to_ten(self):
        releases = [
            make_release(
                "v1.9.0-draft",
                "2026-12-05T10:00:00Z",
                ["firmware-esp32-c3-factory.bin"],
                draft=True,
            ),
            make_release(
                "v1.8.0-no-factory",
                "2026-12-04T10:00:00Z",
                ["firmware-esp32-c3.bin", "firmware-esp32-s3.bin"],
            ),
        ]
        # Add 12 valid releases (mix of stable and prereleases, deliberately out of order)
        for idx in range(1, 13):
            day = f"{idx:02d}"
            assets = (
                ["firmware-esp32-c3-factory.bin", "firmware-esp32-s3-factory.bin"]
                if idx % 2 == 0
                else ["firmware-esp32-c3-factory.bin"]
            )
            releases.append(
                make_release(
                    f"v1.0.{idx}" + ("-rc1" if idx % 3 == 0 else ""),
                    f"2026-01-{day}T12:00:00Z",
                    assets=assets,
                    prerelease=(idx % 3 == 0),
                )
            )

        selected = bwf.select_releases(releases, max_releases=10)
        self.assertEqual(len(selected), 10)

        tags = [rel["tag_name"] for rel, _ in selected]
        self.assertEqual(tags[0], "v1.0.12-rc1")
        self.assertEqual(tags[-1], "v1.0.3-rc1")
        self.assertNotIn("v1.9.0-draft", tags)
        self.assertNotIn("v1.8.0-no-factory", tags)
        self.assertNotIn("v1.0.2", tags)
        self.assertNotIn("v1.0.1", tags)

    def test_select_releases_synthesizes_missing_local_tag_and_respects_draft(self):
        with tempfile.TemporaryDirectory() as tmp:
            local_dir = os.path.join(tmp, "local")
            os.makedirs(local_dir)
            with open(os.path.join(local_dir, "firmware-esp32-c3-factory.bin"), "wb") as f:
                f.write(b"\xe9\x00\x00\x00")

            # Missing from API list -> synthesized
            selected = bwf.select_releases(
                [],
                max_releases=10,
                local_tag="v1.6.0-rc1",
                local_dir=local_dir,
            )
            self.assertEqual(len(selected), 1)
            rel, assets = selected[0]
            self.assertEqual(rel["tag_name"], "v1.6.0-rc1")
            self.assertTrue(rel["prerelease"])
            self.assertEqual(assets, [("ESP32-C3", "firmware-esp32-c3-factory.bin")])

            # Present in API list as draft -> must NOT be published
            draft_list = [
                make_release(
                    "v1.6.0-rc1",
                    "2026-12-05T10:00:00Z",
                    ["firmware-esp32-c3-factory.bin"],
                    draft=True,
                )
            ]
            selected_draft = bwf.select_releases(
                draft_list,
                max_releases=10,
                local_tag="v1.6.0-rc1",
                local_dir=local_dir,
            )
            self.assertEqual(selected_draft, [])

    def test_build_manifest_structure(self):
        manifest = bwf.build_manifest(
            version="v1.5.0",
            chip_assets=[
                ("ESP32-C3", "firmware-esp32-c3-factory.bin"),
                ("ESP32-S3", "firmware-esp32-s3-factory.bin"),
            ],
            path_prefix="firmware/v1.5.0/",
        )
        self.assertEqual(manifest["name"], bwf.PROJECT_NAME)
        self.assertEqual(manifest["version"], "v1.5.0")
        self.assertTrue(manifest["new_install_prompt_erase"])
        self.assertEqual(len(manifest["builds"]), 2)
        self.assertEqual(manifest["builds"][0]["chipFamily"], "ESP32-C3")
        self.assertEqual(
            manifest["builds"][0]["parts"],
            [{"path": "firmware/v1.5.0/firmware-esp32-c3-factory.bin", "offset": 0}],
        )
        self.assertEqual(manifest["builds"][1]["chipFamily"], "ESP32-S3")
        self.assertEqual(
            manifest["builds"][1]["parts"],
            [{"path": "firmware/v1.5.0/firmware-esp32-s3-factory.bin", "offset": 0}],
        )

    def test_assemble_pages_site_prefers_latest_stable_for_root_manifest(self):
        with tempfile.TemporaryDirectory() as tmp:
            docs_dir = os.path.join(tmp, "docs")
            output_dir = os.path.join(tmp, "pages-site")
            local_dir = os.path.join(tmp, "local-bins")
            os.makedirs(docs_dir)
            os.makedirs(local_dir)

            with open(os.path.join(docs_dir, "index.html"), "w", encoding="utf-8") as f:
                f.write("<html><body>Flasher</body></html>")
            with open(os.path.join(docs_dir, "manifest.json"), "w", encoding="utf-8") as f:
                json.dump({"version": "fallback"}, f)

            # Local binaries for newest prerelease tag
            with open(os.path.join(local_dir, "firmware-esp32-c3-factory.bin"), "wb") as f:
                f.write(b"LOCAL_C3_BIN")
            with open(os.path.join(local_dir, "firmware-esp32-s3-factory.bin"), "wb") as f:
                f.write(b"LOCAL_S3_BIN")

            releases = [
                make_release(
                    "v1.6.0-rc2",
                    "2026-05-01T12:00:00Z",
                    ["firmware-esp32-c3-factory.bin", "firmware-esp32-s3-factory.bin"],
                    prerelease=True,
                    name="Release Candidate 2",
                ),
                make_release(
                    "v1.5.0",
                    "2026-04-15T12:00:00Z",
                    ["firmware-esp32-c3-factory.bin", "firmware-esp32-s3-factory.bin"],
                    prerelease=False,
                    name="v1.5.0",
                ),
                make_release(
                    "v1.4.0",
                    "2026-03-01T12:00:00Z",
                    ["firmware-esp32-c3-factory.bin"],
                    prerelease=False,
                    name="",
                ),
            ]

            downloaded_calls = []

            def fake_download(tag: str, asset_name: str, dest_dir: str) -> str:
                downloaded_calls.append((tag, asset_name))
                path = os.path.join(dest_dir, asset_name)
                with open(path, "wb") as fh:
                    fh.write(f"REMOTE:{tag}:{asset_name}".encode("utf-8"))
                return path

            versions = bwf.assemble_pages_site(
                docs_dir=docs_dir,
                output_dir=output_dir,
                releases=releases,
                download_asset_fn=fake_download,
                max_releases=10,
                local_tag="v1.6.0-rc2",
                local_dir=local_dir,
            )

            # Local tag binaries should NOT trigger remote downloads
            self.assertNotIn(("v1.6.0-rc2", "firmware-esp32-c3-factory.bin"), downloaded_calls)
            self.assertNotIn(("v1.6.0-rc2", "firmware-esp32-s3-factory.bin"), downloaded_calls)
            self.assertIn(("v1.5.0", "firmware-esp32-c3-factory.bin"), downloaded_calls)
            self.assertIn(("v1.5.0", "firmware-esp32-s3-factory.bin"), downloaded_calls)
            self.assertIn(("v1.4.0", "firmware-esp32-c3-factory.bin"), downloaded_calls)

            # Verify index.html was copied
            self.assertTrue(os.path.isfile(os.path.join(output_dir, "index.html")))

            # Verify versions.json schema and ordering
            with open(os.path.join(output_dir, "versions.json"), "r", encoding="utf-8") as f:
                written_versions = json.load(f)

            self.assertEqual(written_versions, versions)
            self.assertEqual([v["tag"] for v in written_versions], ["v1.6.0-rc2", "v1.5.0", "v1.4.0"])

            self.assertEqual(
                written_versions[0],
                {
                    "tag": "v1.6.0-rc2",
                    "name": "Release Candidate 2",
                    "prerelease": True,
                    "publishedAt": "2026-05-01T12:00:00Z",
                    "manifest": "firmware/v1.6.0-rc2/manifest.json",
                    "chips": ["ESP32-C3", "ESP32-S3"],
                },
            )
            # Empty release name falls back to tag
            self.assertEqual(written_versions[2]["name"], "v1.4.0")
            self.assertEqual(written_versions[2]["chips"], ["ESP32-C3"])

            # Verify per-release manifest for C3-only release
            with open(
                os.path.join(output_dir, "firmware", "v1.4.0", "manifest.json"),
                "r",
                encoding="utf-8",
            ) as f:
                v140_manifest = json.load(f)

            self.assertEqual(v140_manifest["version"], "v1.4.0")
            self.assertEqual(len(v140_manifest["builds"]), 1)
            self.assertEqual(v140_manifest["builds"][0]["chipFamily"], "ESP32-C3")
            self.assertEqual(
                v140_manifest["builds"][0]["parts"][0]["path"],
                "firmware-esp32-c3-factory.bin",
            )

            # Verify root manifest.json points to latest STABLE (v1.5.0), not prerelease v1.6.0-rc2
            with open(os.path.join(output_dir, "manifest.json"), "r", encoding="utf-8") as f:
                root_manifest = json.load(f)

            self.assertEqual(root_manifest["version"], "v1.5.0")
            self.assertEqual(
                root_manifest["builds"][0]["parts"][0]["path"],
                "firmware/v1.5.0/firmware-esp32-c3-factory.bin",
            )
            self.assertEqual(
                root_manifest["builds"][1]["parts"][0]["path"],
                "firmware/v1.5.0/firmware-esp32-s3-factory.bin",
            )

    def test_assemble_pages_site_falls_back_to_prerelease_when_no_stable(self):
        with tempfile.TemporaryDirectory() as tmp:
            docs_dir = os.path.join(tmp, "docs")
            output_dir = os.path.join(tmp, "pages-site")
            os.makedirs(docs_dir)

            with open(os.path.join(docs_dir, "index.html"), "w", encoding="utf-8") as f:
                f.write("<html></html>")

            releases = [
                make_release(
                    "v1.5.0-rc8",
                    "2026-04-20T12:00:00Z",
                    ["firmware-esp32-s3-factory.bin"],
                    prerelease=True,
                ),
                make_release(
                    "v1.5.0-rc7",
                    "2026-04-10T12:00:00Z",
                    ["firmware-esp32-c3-factory.bin"],
                    prerelease=True,
                ),
            ]

            def fake_download(tag: str, asset_name: str, dest_dir: str) -> str:
                path = os.path.join(dest_dir, asset_name)
                with open(path, "wb") as fh:
                    fh.write(b"BIN")
                return path

            bwf.assemble_pages_site(
                docs_dir=docs_dir,
                output_dir=output_dir,
                releases=releases,
                download_asset_fn=fake_download,
            )

            with open(os.path.join(output_dir, "manifest.json"), "r", encoding="utf-8") as f:
                root_manifest = json.load(f)

            self.assertEqual(root_manifest["version"], "v1.5.0-rc8")
            self.assertEqual(len(root_manifest["builds"]), 1)
            self.assertEqual(root_manifest["builds"][0]["chipFamily"], "ESP32-S3")
            self.assertEqual(
                root_manifest["builds"][0]["parts"][0]["path"],
                "firmware/v1.5.0-rc8/firmware-esp32-s3-factory.bin",
            )

    def test_assemble_pages_site_handles_zero_matching_releases(self):
        with tempfile.TemporaryDirectory() as tmp:
            docs_dir = os.path.join(tmp, "docs")
            output_dir = os.path.join(tmp, "pages-site")
            os.makedirs(docs_dir)

            with open(os.path.join(docs_dir, "index.html"), "w", encoding="utf-8") as f:
                f.write("<html></html>")
            with open(os.path.join(docs_dir, "manifest.json"), "w", encoding="utf-8") as f:
                json.dump({"version": "latest", "builds": []}, f)

            versions = bwf.assemble_pages_site(
                docs_dir=docs_dir,
                output_dir=output_dir,
                releases=[],
                download_asset_fn=lambda *_: "",
            )

            self.assertEqual(versions, [])
            with open(os.path.join(output_dir, "versions.json"), "r", encoding="utf-8") as f:
                self.assertEqual(json.load(f), [])
            with open(os.path.join(output_dir, "manifest.json"), "r", encoding="utf-8") as f:
                self.assertEqual(json.load(f)["version"], "latest")

    def test_cli_main_with_releases_json_and_local_binaries(self):
        with tempfile.TemporaryDirectory() as tmp:
            docs_dir = os.path.join(tmp, "docs")
            output_dir = os.path.join(tmp, "pages-site")
            local_dir = os.path.join(tmp, "local")
            os.makedirs(docs_dir)
            os.makedirs(local_dir)

            with open(os.path.join(docs_dir, "index.html"), "w", encoding="utf-8") as f:
                f.write("<html><body>OK</body></html>")
            with open(os.path.join(local_dir, "firmware-esp32-c3-factory.bin"), "wb") as f:
                f.write(b"\xe9C3")
            with open(os.path.join(local_dir, "firmware-esp32-s3-factory.bin"), "wb") as f:
                f.write(b"\xe9S3")

            releases_path = os.path.join(tmp, "releases.json")
            with open(releases_path, "w", encoding="utf-8") as f:
                json.dump(
                    [
                        make_release(
                            "v1.5.0",
                            "2026-04-15T12:00:00Z",
                            ["firmware-esp32-c3-factory.bin", "firmware-esp32-s3-factory.bin"],
                        )
                    ],
                    f,
                )

            rc = bwf.main(
                [
                    "--docs-dir",
                    docs_dir,
                    "--output-dir",
                    output_dir,
                    "--releases-json",
                    releases_path,
                    "--local-tag",
                    "v1.5.0",
                    "--local-dir",
                    local_dir,
                ]
            )
            self.assertEqual(rc, 0)
            self.assertTrue(os.path.isfile(os.path.join(output_dir, "index.html")))
            self.assertTrue(os.path.isfile(os.path.join(output_dir, "versions.json")))
            self.assertTrue(os.path.isfile(os.path.join(output_dir, "manifest.json")))
            self.assertTrue(
                os.path.isfile(os.path.join(output_dir, "firmware", "v1.5.0", "manifest.json"))
            )

    def test_docs_index_html_contains_selector_and_i18n_keys(self):
        repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        index_path = os.path.join(repo_root, "docs", "index.html")
        with open(index_path, "r", encoding="utf-8") as f:
            html = f.read()

        self.assertIn('id="firmware-version"', html)
        self.assertIn('id="include-prereleases"', html)
        self.assertIn('id="install-button"', html)
        self.assertIn('fetch("versions.json"', html)
        self.assertIn('installButton.setAttribute("manifest"', html)

        for key in (
            "version_label",
            "version_loading",
            "version_fallback",
            "version_latest",
            "version_prerelease",
            "include_prereleases",
            "version_chips",
        ):
            # Must appear in both English and German translation blocks
            self.assertGreaterEqual(
                html.count(f"{key}:"),
                2,
                f"Expected translation key '{key}' in both EN and DE blocks",
            )


if __name__ == "__main__":
    unittest.main()
