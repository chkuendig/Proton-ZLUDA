"""Bind the reviewed Bokeh sources to the complete packaged runtime."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

REPO = Path(__file__).resolve().parents[1]
PINS = json.loads(Path(__file__).with_name("q24-coherent-pins.json").read_text())


def git(root, *args):
    return subprocess.check_output(["git", "-C", str(root), *args], text=True).strip()


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def verify(observed, expected, name):
    if observed != expected:
        raise SystemExit(f"{name}: expected {expected!r}, got {observed!r}")
    return observed


def verify_files(root, expected):
    return {name: verify(digest(root / name), sha, name) for name, sha in expected.items()}


def main():
    if len(sys.argv) not in (1, 4):
        raise SystemExit("Usage: q24-coherent-provenance.py [BUILD ARCHIVE RECEIPT]")
    checkout = {
        name: verify(git(REPO / name, "rev-parse", "HEAD"), sha, name)
        for name, sha in PINS["checkout"].items()
    }
    bridge = verify(git(REPO / "zluda-wine", "rev-parse", "HEAD^{tree}"),
                    PINS["bridge_tree"], "bridge tree")
    patches = verify_files(REPO, PINS["patches"])
    if len(sys.argv) == 1:
        print("Reviewed component pins and patch hashes verified")
        return
    build, archive, receipt = map(Path, sys.argv[1:])
    effective = verify_files(build, PINS["effective_source"])
    tool = build / "redist"
    runtime = {
        name: {"sha256": digest(tool / name), "size": (tool / name).stat().st_size}
        for name in PINS["runtime"]
    }
    row = {
        "schema": 1, "head": git(REPO, "rev-parse", "HEAD"),
        "base": PINS["base"], "checkout": checkout, "bridge_tree": bridge,
        "review_manifest_sha256": PINS["review_manifest_sha256"],
        "patches": patches, "effective_source": effective, "runtime": runtime,
        "tool": archive.name.removesuffix(".tar.gz"),
        "version": (tool / "version").read_text().strip(),
        "archive": {"name": archive.name, "size": archive.stat().st_size, "sha256": digest(archive)},
    }
    receipt.write_text(json.dumps(row, indent=2) + "\n")


if __name__ == "__main__":
    main()
