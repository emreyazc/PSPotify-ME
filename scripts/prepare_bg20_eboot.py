"""Host-side source preparation for the BG-20 experimental EBOOT build.

Fetch pinned source dependencies and font data using the host's Python.
Compile the dependencies and EBOOT inside one PSPDEV Docker invocation;
the Docker image does not need Python.
"""
import subprocess

from build import PINS, ROOT, fetch_sources, run
from ui_assets import psp_fonts


def main():
    fetch_sources()
    for name, (url, revision, patch_file) in PINS.items():
        source = ROOT / ".deps" / name
        if not source.exists():
            run("git", "clone", url, source)
            run("git", "-C", source, "checkout", "--detach", revision)
        if run("git", "-C", source, "rev-parse", "HEAD", capture=True) != revision:
            raise RuntimeError(f"{name}: pinned revision mismatch; no source edits performed")

        patch_data = (ROOT / "patches" / patch_file).read_bytes().replace(b"\r\n", b"\n")
        cmd = ["git", "-C", str(source), "apply", "--ignore-space-change"]
        already = subprocess.run(
            [*cmd, "--reverse", "--check", "-"], input=patch_data, capture_output=True
        )
        if already.returncode != 0:
            subprocess.run([*cmd, "--check", "-"], input=patch_data, check=True)
            subprocess.run([*cmd, "-"], input=patch_data, check=True)
    psp_fonts()


if __name__ == "__main__":
    main()
