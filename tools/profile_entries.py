"""Compare interpreter PC visits with exact generated entries and optional PC labels."""
import argparse
import json
from pathlib import Path
import re


def visits(log):
    rows = {}
    for line in log.splitlines():
        match = re.fullmatch(r"\s*\$([0-9A-F]{6})\s+(\d+)\s+\(.*% steps\)((?: M[01]X[01]=\d+)+)", line)
        if not match:
            continue
        pc, total, modes = match.groups()
        counts = re.findall(r"(M[01]X[01])=(\d+)", modes)
        if sum(int(n) for _, n in counts) != int(total):
            raise ValueError(f"incomplete mode counts for {pc}")
        for mode, n in counts:
            key = f"{pc}:{mode}"
            if key in rows:
                raise ValueError("duplicate entry, supply a single run")
            rows[key] = int(n)
    if not rows:
        raise ValueError("no PC mode counts, enable SNESRECOMP_PROFILE_PC and disable MS sampling")
    return sorted(rows.items(), key=lambda row: (-row[1], row[0]))


def label_match(key, labels, lorom):
    if key in labels:
        return "exact"
    pc = int(key[:6], 16)
    if lorom and (pc & 0x7fffff) < 0x400000 and (pc & 0x8000):
        if f"{pc ^ 0x800000:06X}{key[6:]}" in labels:
            return "mirror"
    return "absent"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("--reference-build", type=Path)
    parser.add_argument("--lorom", action="store_true",
                        help="also report upper-half LoROM bank mirrors in the reference")
    args = parser.parse_args()
    try:
        rows = visits(args.log.read_text(errors="replace"))
        nodes = json.loads(args.manifest.read_text())["nodes"]
        labels = set()
        if args.reference_build:
            binary = args.reference_build.read_bytes()
            labels = {(bank + addr + b":" + mode).decode() for bank, addr, mode in
                      re.findall(rb"(?<=\x00)bank_([0-9A-F]{2})_([0-9A-F]{4})_(M[01]X[01])\x00", binary)}
            if not labels:
                parser.error("no generated labels in reference")
    except (ValueError, OSError, KeyError) as exc:
        parser.error(str(exc))
    print("entry           visits  manifest" + ("       reference" if labels else ""))
    for key, count in rows:
        state = nodes.get(key, {}).get("disposition", "no_entry")
        extra = " " + label_match(key, labels, args.lorom) if labels else ""
        print(f"{key} {count:10d}  {state:14}{extra}")


if __name__ == "__main__":
    main()
