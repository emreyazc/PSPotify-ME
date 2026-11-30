"""BG-19: validate contiguous PSP firmware import tables before deployment.

Call on the linked *ELF* (before psp-prxgen) with host Windows Python;
does not require psp-gcc or psp-objdump. This is a binary structure check,
not proof that USER PRX libc, gameplay or Spotify decoding work on hardware.
"""
from __future__ import annotations

import argparse
from pathlib import Path
import struct

from verify_artifacts import sections


def validate(path: Path) -> tuple[int, int]:
    data = path.read_bytes()
    if data[:6] != b"\x7fELF\x01\x01":
        raise ValueError("Not a little-endian ELF32 binary")
    if struct.unpack_from("<H", data, 18)[0] != 8:
        raise ValueError("Not a PSP MIPS ELF")

    sec = sections(data)
    required = (".lib.stub", ".sceStub.text", ".rodata.sceNid")
    for key in required:
        if key not in sec or sec[key]["size"] == 0:
            raise ValueError(f"Missing or empty firmware import section {key}")

    region = sec[".lib.stub"]
    cursor = region["offset"]
    end = cursor + region["size"]
    entries = []
    while cursor < end:
        if cursor + 20 > end:
            raise ValueError("Truncated PSP import entry")
        # PSP libstub layout: moduleName, flags, len, numVars, numFuncs,
        # NID address, function stub address.
        name, flags, words, vars_count, count, nids, funcs = struct.unpack_from(
            "<IIBBHII", data, cursor
        )
        if words < 5 or vars_count or count == 0:
            raise ValueError(f"Unexpected import header at offset {cursor:#x}")
        if cursor + words * 4 > end:
            raise ValueError("Import header overran .lib.stub")
        entries.append({"count": count, "nids": nids, "stubs": funcs})
        cursor += words * 4
    if cursor != end or not entries:
        raise ValueError("Invalid import table end")

    for section_name, field, stride in (
        (".rodata.sceNid", "nids", 4),
        (".sceStub.text", "stubs", 8),
    ):
        region = sec[section_name]
        expected = region["addr"]
        for entry in sorted(entries, key=lambda e: e[field]):
            if entry[field] != expected:
                raise ValueError(
                    f"Split/overlap/gap in {section_name} at {entry[field]:#x}, "
                    f"expected {expected:#x}"
                )
            expected += entry["count"] * stride
        if expected != region["addr"] + region["size"]:
            raise ValueError(f"Unclaimed import bytes in {section_name}")

    return len(entries), sum(e["count"] for e in entries)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("elf", type=Path)
    args = parser.parse_args()
    libraries, functions = validate(args.elf)
    print(
        f"BG-19 imports PASS: {libraries} contiguous firmware tables, "
        f"{functions} functions"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
