#!/usr/bin/env python3
"""Turns the hex dumps in debug logs (logs/, git-ignored) into test fixtures under tests/fixtures/.

The debug build logs every ATA buffer as "  0000: XX XX ..." lines after the command's IDE_PASS_THROUGH line. This
script takes IDENTIFY, SMART READ DATA / THRESHOLDS, the SMART log directory and the Device Statistics pages from
one log per drive and writes them as the same hex text, one file per buffer.

The serial never reaches a fixture: IDENTIFY words 10-19 (serial) and 108-111 (World Wide Name) are zeroed and the
IDENTIFY checksum (word 255) recomputed, so it says nothing about the old bytes. Then every fixture and golden file
is searched for each serial found anywhere in logs/ (older logs hold unblanked IDENTIFY dumps and "serial:" lines),
as text and with the bytes of each pair swapped, as ATA strings store it. The serials are never printed.

  extract_fixtures.py            extract, then check
  extract_fixtures.py --check    only check (ctest runs this when logs/ exists)
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]

# Which log each fixture comes from: run 9's debug-build logs, the newest with every dump.
SOURCES = {
    "hdd-st500lm012": "360Health-rgh-debug-2.log",  # console A, Seagate ST500LM012, no log 04h
    "ssd-870evo": "360Health-devgl-debug-2.log",  # console B, Samsung SSD 870 EVO, log 04h pages 00 01 04 05 06 07
}

# DVD drives: only the IDENTIFY PACKET DEVICE block.
DVD_SOURCES = {
    "dvd-dg16d5s": "360Health-rgh-dvd-9.log",  # console A (Corona), Lite-On DG-16D5S, firmware 1175
}

HEX_LINE = re.compile(r"^  ([0-9A-F]{4}):((?: [0-9A-F]{2})+)\s*$")
STEP_LOG = re.compile(r"ATA B0/D5 log ([0-9A-F]{2}), (\d+) pages")
DEVSTAT_PAGE = re.compile(r"^devstat: page ([0-9A-F]{2}):$")
STATUS = re.compile(r"smart: status registers after: cyl_low ([0-9A-F]{2}), cyl_high ([0-9A-F]{2})")


def parse_log(path):
    """The buffers a debug log dumps, by name: identify, identify_packet, smart_data, smart_thresholds, log_directory,
    page_NN."""
    blocks, target, last_log = {}, None, None
    status = None
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        match = HEX_LINE.match(line)
        if match:
            if target:
                blocks.setdefault(target, bytearray()).extend(bytes.fromhex(match.group(2)))
            continue
        if line.startswith("  (serial"):
            continue
        target = None
        step = STEP_LOG.search(line)
        if step:
            last_log = step.group(1)
        if "IDE_PASS_THROUGH EC/" in line:
            target = "identify"
        elif "IDE_PASS_THROUGH A1:" in line:
            target = "identify_packet"
        elif "IDE_PASS_THROUGH B0/D0" in line:
            target = "smart_data"
        elif "IDE_PASS_THROUGH B0/D1" in line:
            target = "smart_thresholds"
        elif "IDE_PASS_THROUGH B0/D5" in line and last_log == "00":
            target = "log_directory"
        page = DEVSTAT_PAGE.match(line)
        if page:
            target = "page_" + page.group(1)
        found = STATUS.search(line)
        if found:
            status = bytes.fromhex(found.group(1) + found.group(2))
    return blocks, status


def scrub_identify(identify):
    """Zeroes the serial (words 10-19) and WWN (words 108-111); recomputes the checksum if the block has one."""
    data = bytearray(identify)
    data[20:40] = bytes(20)
    data[216:224] = bytes(8)
    # ACS-3 7.12.7.88: word 255 = A5h signature in bits 7:0, and a checksum making all 512 bytes sum to 0 mod 256.
    if data[510] == 0xA5:
        data[511] = (-sum(data[:511])) & 0xFF
    return bytes(data)


def write_hex(path, data, comment):
    lines = [f"# {line}" for line in comment]
    for offset in range(0, len(data), 16):
        chunk = " ".join(f"{b:02X}" for b in data[offset:offset + 16])
        lines.append(f"{offset:04X}: {chunk}")
    path.write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")


def extract(logs, out):
    for name, log_name in SOURCES.items():
        blocks, status = parse_log(logs / log_name)
        folder = out / name
        folder.mkdir(parents=True, exist_ok=True)
        source = f"from logs/{log_name} by tests/tools/extract_fixtures.py"
        needed = ["identify", "smart_data", "smart_thresholds", "log_directory"]
        for key in needed:
            data = blocks[key]
            assert len(data) == 512, f"{log_name}: {key} has {len(data)} bytes"
            if key == "identify":
                data = scrub_identify(data)
            note = [source]
            if key == "identify":
                note.append("serial (words 10-19) and WWN (words 108-111) zeroed, checksum recomputed")
            write_hex(folder / f"{key}.hex", data, note)
        pages = sorted(k for k in blocks if k.startswith("page_"))
        if pages:
            data = b"".join(blocks[f"page_{n:02X}"] for n in range(len(pages)))
            assert len(data) == 512 * len(pages), f"{log_name}: pages {pages}"
            write_hex(folder / "devstat.hex", data, [source, f"Device Statistics log pages 00-{len(pages) - 1:02X}"])
        assert status, f"{log_name}: no SMART RETURN STATUS registers"
        write_hex(folder / "smart_status.hex", status, [source, "SMART RETURN STATUS: cylinder low, cylinder high"])
        print(f"{name}: {', '.join(sorted(['identify', 'smart_data', 'smart_thresholds', 'log_directory'] + (['devstat'] if pages else [])))}")
    for name, log_name in DVD_SOURCES.items():
        blocks, _ = parse_log(logs / log_name)
        data = blocks["identify_packet"]
        assert len(data) == 512, f"{log_name}: identify_packet has {len(data)} bytes"
        folder = out / name
        folder.mkdir(parents=True, exist_ok=True)
        write_hex(folder / "identify_packet.hex", scrub_identify(data),
                  [f"from logs/{log_name} by tests/tools/extract_fixtures.py",
                   "IDENTIFY PACKET DEVICE; serial (words 10-19) and words 108-111 zeroed"])
        print(f"{name}: identify_packet")


def ata_string(data, first_word, words):
    out = bytearray()
    for w in range(first_word, first_word + words):
        out += bytes([data[w * 2 + 1], data[w * 2]])
    return out.decode("latin-1").strip(" \0")


def known_serials(logs):
    """Every drive serial the logs reveal: unblanked IDENTIFY (and IDENTIFY PACKET) dumps and "serial: X" lines."""
    serials = set()
    for log in sorted(logs.glob("*")):
        if not log.is_file():
            continue
        text = log.read_text(encoding="utf-8", errors="replace")
        for match in re.finditer(r"serial:\s+([A-Za-z0-9-]{6,})", text):
            serials.add(match.group(1))
        if log.suffix == ".log":
            blocks, _ = parse_log(log)
            for key in ("identify", "identify_packet"):
                identify = blocks.get(key)
                if identify and len(identify) >= 40 and identify[20:40] != b"*" * 20:
                    serial = ata_string(identify, 10, 10)
                    if len(serial) >= 6:
                        serials.add(serial)
    return serials


def check(logs):
    serials = known_serials(logs)
    if not serials:
        print(f"no serials found in {logs}: nothing to check against")
        return 0
    files = [p for p in (ROOT / "tests").rglob("*")
             if p.is_file() and p.suffix in (".hex", ".txt", ".c", ".h") and "build" not in p.relative_to(ROOT).parts]
    failures = 0
    for path in files:
        raw = path.read_bytes()
        # A .hex file's bytes too, not only its text.
        if path.suffix == ".hex":
            data = bytearray()
            for line in raw.decode("ascii").splitlines():
                if not line.startswith("#") and ":" in line:
                    data += bytes.fromhex(line.split(":", 1)[1])
            raw += bytes(data)
        for serial in serials:
            plain = serial.encode("latin-1")
            padded = plain + (b" " if len(plain) % 2 else b"")
            swapped = bytes(b for i in range(0, len(padded), 2) for b in (padded[i + 1], padded[i]))
            if plain in raw or swapped.strip() in raw:
                print(f"FAIL: {path.relative_to(ROOT)} holds a drive serial from logs/ ({len(serial)} characters)")
                failures += 1
    print(f"checked {len(files)} files against {len(serials)} serial(s) from logs/: {failures} hit(s)")
    return 1 if failures else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--logs", type=pathlib.Path, default=ROOT / "logs")
    parser.add_argument("--out", type=pathlib.Path, default=ROOT / "tests" / "fixtures")
    parser.add_argument("--check", action="store_true", help="only search the fixtures for serials")
    args = parser.parse_args()
    if not args.check:
        extract(args.logs, args.out)
    return check(args.logs)


if __name__ == "__main__":
    sys.exit(main())
