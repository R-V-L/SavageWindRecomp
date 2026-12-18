#!/usr/bin/env python3
"""Static checks for the PS5 title manifest and public release allowlist."""
# SPDX-License-Identifier: GPL-3.0-or-later
import ast
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def literal_assignment(path, name):
    tree = ast.parse(path.read_text(encoding="utf-8"), filename=str(path))
    for node in tree.body:
        if isinstance(node, ast.Assign):
            for target in node.targets:
                if isinstance(target, ast.Name) and target.id == name:
                    return ast.literal_eval(node.value)
    raise SystemExit(f"{path}: missing {name}")


def main():
    build = (ROOT / "ps5/tools/build-game.sh").read_text(encoding="utf-8")
    package = ROOT / "ps5/tools/package-public-release.py"
    package_text = package.read_text(encoding="utf-8")
    title_files = set(literal_assignment(package, "title_files"))
    notices = literal_assignment(package, "notices")

    # Desktop DLC filesystem probing is not part of the PS5 manifest; the package-mode
    # service still routes DLC opens through the package reader.
    assert "runtime/dlc_check.c" not in build
    for required in (
        "runtime/services/fs.c",
        "runtime/storage_ps5.c",
        "ps5/storagebroker/client.c",
        "ps5/storagebroker/startup.c",
    ):
        assert required in build, f"manifest is missing {required}"
    assert "runtime/dlc_check.c" not in package_text

    # Shipped CC0 colour LUTs: present in source, staged into the title and allowlisted.
    lut_dir = ROOT / "third_party/luts"
    luts = sorted(p.name for p in lut_dir.glob("*.cube"))
    assert luts == ["Dormant.cube", "Ember.cube", "Savage_Wind.cube"], luts
    assert (lut_dir / "README.md").is_file()
    assert 'third_party/luts/*.cube third_party/luts/README.md "$app/colour-luts/"' in build
    for name in luts + ["README.md"]:
        assert f"colour-luts/{name}" in title_files, name
    readme = (lut_dir / "README.md").read_text(encoding="utf-8")
    for name in luts:
        assert name in readme
    third_party = (ROOT / "ps5/release/notices/THIRD_PARTY_NOTICES.txt").read_text(encoding="utf-8")
    assert "FreshLUTs" in third_party and "CC0 1.0" in third_party
    assert "colour-luts/README.md" in third_party

    # Required shipping notices exist and are in the release notice allowlist.
    for required in (
        "THIRD_PARTY_NOTICES.txt",
        "OPENSANS.txt",
        "FREETYPE.txt",
        "PS5-PAYLOAD-SDK.txt",
        "MIHAWKGEN.txt",
        "MIHAWKGEN-THIRD-PARTY.txt",
        "FIDELITYFX.txt",
    ):
        assert required in notices, f"notice not allowlisted: {required}"
        assert (ROOT / "ps5/release/notices" / required).is_file(), required
    for name in notices:
        assert (ROOT / "ps5/release/notices" / name).is_file(), f"missing notice: {name}"

    print(f"ps5 manifest check passed: {len(luts)} LUTs, {len(notices)} notices")


if __name__ == "__main__":
    sys.exit(main())
