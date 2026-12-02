"""Host-side source preparation for the BG-20 experimental EBOOT build.

Fetch pinned source dependencies and font data using the host's Python.
Compile the dependencies and EBOOT inside one PSPDEV Docker invocation;
the Docker image does not need Python.
"""
import shutil
import subprocess

from build import PINS, ROOT, fetch_sources, run
from ui_assets import psp_fonts


def stage_portable_me_dependencies():
    """Separate BG-20-only copies: never modify the pinned user clones.

    The older pinned ME patches require Python3 at Docker/CMake configure
    time (find_package(Python3 REQUIRED)). The pspdev Docker image used by
    BG-19's existing builders does not provide a Python interpreter.
    Patch only throwaway BG-20 build copies to generate the embedded
    kcall C using cmake -P instead. Host Python remains responsible for
    pinned source checks and font creation only.
    """
    stage_root = ROOT / ".deps" / "bg20-stage"
    generator = ROOT / "tools" / "embed_prx_bg20.cmake"
    if not generator.is_file():
        raise RuntimeError("BG-20 portable kcall embed generator missing")
    for name in PINS:
        source = ROOT / ".deps" / name
        target = stage_root / name
        if target.exists():
            shutil.rmtree(target)
        shutil.copytree(
            source, target,
            ignore=shutil.ignore_patterns(
                ".git", "build", "build-*", "CMakeFiles", "__pycache__"
            ),
        )
        cmake_file = target / "CMakeLists.txt"
        original = cmake_file.read_text(encoding="utf-8")
        python_requirement = "find_package(Python3 REQUIRED COMPONENTS Interpreter)"
        python_command = (
            "COMMAND ${Python3_EXECUTABLE} "
            "${CMAKE_CURRENT_SOURCE_DIR}/embed-prx.py"
        )
        if original.count(python_requirement) != 1 or original.count(python_command) != 1:
            raise RuntimeError(
                f"{name}: pinned ME patch differs from audited version; "
                "no PSP installation was changed"
            )
        portable_command = (
            "COMMAND ${CMAKE_COMMAND} "
            "-DINPUT=${CMAKE_CURRENT_BINARY_DIR}/kernel/kcall.prx "
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/embedded.c "
            "-P ${CMAKE_CURRENT_SOURCE_DIR}/embed-prx-bg20.cmake"
        )
        # Match the 3 CMake input lines as individual stripped lines.
        # Both pinned repos use distinct indentation; Python text slices
        # avoid regex escaping and preserve the surrounding CMake file.
        lines = original.splitlines(keepends=True)
        matches = [
            i for i in range(len(lines) - 2)
            if lines[i].strip() == python_command
            and lines[i + 1].strip() ==
            "${CMAKE_CURRENT_BINARY_DIR}/kernel/kcall.prx"
            and lines[i + 2].strip() ==
            "${CMAKE_CURRENT_BINARY_DIR}/embedded.c"
        ]
        replaced = len(matches)
        if replaced == 1:
            i = matches[0]
            indent = lines[i][:len(lines[i]) - len(lines[i].lstrip())]
            lines[i:i + 3] = [indent + portable_command + "\n"]
        portable = "".join(lines)
        if replaced != 1:
            raise RuntimeError(
                f"{name}: expected one pinned ME embed command, found {replaced}"
            )
        portable = portable.replace(
            python_requirement,
            "# BG20 staged dependency: CMake-only generator, no Docker Python"
        ).replace(
            "DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/embed-prx.py",
            "DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/embed-prx-bg20.cmake"
        )
        if (portable.count(portable_command) != 1 or
                python_command in portable or
                "Python3_EXECUTABLE" in portable or
                "find_package(Python3" in portable or
                "DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/embed-prx.py" in portable or
                portable.count("DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/embed-prx-bg20.cmake") != 1):
            raise RuntimeError(
                f"{name}: staged generator verification failed; "
                "original pinned clones remain untouched"
            )
        cmake_file.write_text(portable, encoding="utf-8", newline="\n")
        shutil.copyfile(generator, target / "embed-prx-bg20.cmake")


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
    stage_portable_me_dependencies()


if __name__ == "__main__":
    main()
