"""Recover a four-byte-stride 65816 RTL table and optionally verify a ptrtail."""
import argparse
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "recompiler"))
import snes65816 as cpu
from v2.cfg_loader import load_bank_cfg


def read(rom, bank, addr, size):
    end = addr + size - 1
    if not (0 <= bank <= 255 and 0 <= addr <= end <= 0xffff
            and cpu.is_rom_address(bank, addr) and cpu.is_rom_address(bank, end)
            and cpu.rom_offset(bank, end) == cpu.rom_offset(bank, addr) + size - 1):
        raise ValueError(f"unmapped or crossing ROM range at {bank:02X}:{addr:04X}")
    data = cpu.rom_slice(rom, bank, addr, size)
    if len(data) != size:
        raise ValueError(f"short ROM read at {bank:02X}:{addr:04X}")
    return data


def recover(rom, site, db, count):
    """Assume M=1 X=0 and X indices 0,4,... as confirmed by the caller."""
    if not 1 <= count <= 4096:
        raise ValueError("count must be in 1..4096")
    bank, pc = divmod(site, 65536)
    code = read(rom, bank, pc - 8, 9)
    # LDA bank,X / PHA / LDY address,X / PHY / RTL
    base = int.from_bytes(code[5:7], "little")
    if (code[0] != 0xbd or code[3:5] != b"\x48\xbc" or code[7:] != b"\x5a\x6b"
            or int.from_bytes(code[1:3], "little") != base + 2):
        raise ValueError(f"unsupported RTL table sequence ending at {site:06X}")
    targets = []
    for i in range(count):
        lo, hi, dest = read(rom, db, base + 4*i, 3)
        # RTL increments the pulled PC without carrying into the bank.
        addr = ((hi << 8 | lo) + 1) & 0xffff
        read(rom, dest, addr, 1)
        targets.append(dest << 16 | addr)
    return targets


def check(path, site, targets):
    cfg = load_bank_cfg(str(path))
    bank, pc = divmod(site, 65536)
    entries = [d for d in cfg.indirect_dispatch if d["site_pc16"] == pc
               and d.get("pointer_match") and not d.get("ptr_call")
               and not d.get("popped_call_frame")]
    if cfg.bank not in (bank, cpu.rom_bank_mirror(bank)) or len(entries) != 1:
        raise ValueError(f"{path}: expected one matching ptrtail for {site:06X}")
    if list(entries[0]["targets"]) != targets:
        raise ValueError(f"{path}: ptrtail targets differ from ROM at {site:06X}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("rom")
    parser.add_argument("--site", required=True, help="hex address of RTL")
    parser.add_argument("--db", required=True, help="hex data bank at dispatch")
    parser.add_argument("--count", type=int, required=True, help="known number of slots")
    parser.add_argument("--check", type=Path, help="compare with a bank cfg")
    args = parser.parse_args()
    try:
        site = int(args.site, 16)
        targets = recover(cpu.load_rom(args.rom), site, int(args.db, 16), args.count)
        if args.check:
            check(args.check, site, targets)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    values = ",".join(f"{target:06X}" for target in targets)
    print(f"indirect_dispatch {site & 0xffff:04x} {len(targets)} ptrtail targets:{values}")


if __name__ == "__main__":
    main()
