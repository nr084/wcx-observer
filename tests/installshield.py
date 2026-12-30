"""Synthetic coverage for the InstallShield readers.

The fixtures exercise the layouts handled by the WCX bridge without shipping
vendor installers.  Pass the built WCX and a test host executable as the first
two arguments.  The host is the same small executable produced by build.ps1.
"""
from __future__ import annotations

import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib


def put(buf: bytearray, off: int, fmt: str, value: int) -> None:
    struct.pack_into("<" + fmt, buf, off, value)


def is3(path: pathlib.Path) -> bytes:
    payload = bytes((0, 4, 0x82, 0x24, 0x25, 0x8F, 0x80, 0x7F))
    directory = b"payload"
    filename = b"hello.txt"
    header = bytearray(59)
    dir_off = len(header)
    dir_desc = struct.pack("<HHH", 1, 6 + len(directory), len(directory)) + directory
    file_off = dir_off + len(dir_desc)
    file_desc = bytearray(30 + len(filename))
    put(file_desc, 1, "H", 0)
    put(file_desc, 3, "I", 13)
    put(file_desc, 7, "I", len(payload))
    put(file_desc, 11, "I", file_off + len(file_desc))
    put(file_desc, 23, "H", len(file_desc))
    file_desc[29] = len(filename)
    file_desc[30:] = filename
    total = file_off + len(file_desc) + len(payload)
    put(header, 0, "I", 0x8C655D13)
    put(header, 12, "H", 1)
    put(header, 18, "I", total)
    put(header, 22, "I", 12)
    put(header, 41, "I", dir_off)
    put(header, 45, "I", len(dir_desc))
    put(header, 49, "H", 1)
    put(header, 51, "I", file_off)
    put(header, 55, "I", len(file_desc))
    path.write_bytes(header + dir_desc + file_desc + payload)
    return b"AIAIAIAIAIAIA"


def cab(path: pathlib.Path, major: int, unicode: bool = False,
        compressed: bool = False, old_zdata: bool = False) -> bytes:
    data = b"InstallShield"
    if compressed:
        raw = zlib.compress(data)[2:-4]
        packed = raw + b"\0\0\xff\xff" if old_zdata else struct.pack("<H", len(raw)) + raw
    else:
        packed = data
    desc_off = 0x60
    desc_size = 0x300
    dft_off = desc_off + desc_size
    dft_size = 512
    data_off = dft_off + dft_size
    dft = bytearray(dft_size)
    if unicode:
        dir_off, name_off = 200, 220
        dft[dir_off:dir_off + 10] = "payload".encode("utf-16le") + b"\0\0"
        dft[name_off:name_off + 20] = "hello.txt".encode("utf-16le") + b"\0\0"
    else:
        dir_off, name_off = 200, 210
        dft[dir_off:dir_off + 8] = b"payload\0"
        dft[name_off:name_off + 10] = b"hello.txt\0"
    put(dft, 0, "I", dir_off)
    files_rel = 8
    if major == 5:
        put(dft, 4, "I", 16)
        f = bytearray(42)
        put(f, 0, "I", name_off)
        put(f, 4, "I", 0)
        put(f, 8, "H", 4 if compressed else 0)
        put(f, 10, "I", len(data))
        put(f, 14, "I", len(packed))
        put(f, 38, "I", data_off)
        dft[16:16 + len(f)] = f
        version = 0x01005000
    else:
        f = bytearray(87)
        put(f, 0, "H", 4 if compressed else 0)
        put(f, 2, "Q", len(data))
        put(f, 10, "Q", len(packed))
        put(f, 18, "Q", data_off)
        put(f, 58, "I", name_off)
        put(f, 62, "H", 0)
        put(f, 85, "H", 0)
        dft[files_rel:files_rel + len(f)] = f
        version = 0x01006000 if major < 17 else 0x020006A4
    desc = bytearray(desc_size)
    put(desc, 12, "I", desc_size)
    put(desc, 20, "I", dft_size)
    put(desc, 28, "H" if major >= 6 else "I", 1)
    put(desc, 40, "I", 1)
    if major >= 6:
        put(desc, 44, "I", files_rel)
    header = bytearray(0x60)
    put(header, 0, "I", 0x28635349)
    put(header, 4, "I", version)
    put(header, 12, "I", desc_off)
    put(header, 16, "I", desc_size)
    path.write_bytes(header + desc + dft + packed)
    return data


def pe_overlay(payload: bytes, manifest: bytes = b"") -> bytes:
    buf = bytearray(0x300)
    buf[0:2] = b"MZ"
    put(buf, 0x3C, "I", 0x80)
    buf[0x80:0x84] = b"PE\0\0"
    put(buf, 0x84, "H", 0x14C)
    put(buf, 0x86, "H", 1)
    put(buf, 0x94, "H", 0xE0)
    put(buf, 0x98, "H", 0x10B)
    sec = 0x80 + 24 + 0xE0
    buf[sec:sec + 8] = b".text\0\0\0"
    put(buf, sec + 8, "I", 0x100)
    put(buf, sec + 16, "I", 0x100)
    put(buf, sec + 20, "I", 0x200)
    buf[0x120:0x120 + len(manifest)] = manifest
    return bytes(buf) + payload


def plain_sfx(path: pathlib.Path, wide: bool = False) -> bytes:
    payload = b"plain-data"
    if wide:
        body = b"".join(x.encode("utf-16le") + b"\0\0" for x in ("file", "payload.txt", "1", str(len(payload))))
        body = struct.pack("<I", 1) + body + payload
    else:
        body = b"file\0payload.txt\0" + b"1\0" + str(len(payload)).encode() + b"\0" + payload
    path.write_bytes(pe_overlay(body, b"InstallShield.Setup"))
    return payload


def encoded_sfx(path: pathlib.Path, wide: bool = False) -> bytes:
    plain = b"encoded-data"
    name = "payload.txt"
    if wide:
        raw = zlib.compress(plain)[2:-4]
        key_source = name.encode("utf-16le")
        key_bytes = bytearray()
        for value in key_source:
            if value:
                key_bytes.append(value ^ (0xEC, 0xCA, 0x79, 0xF8)[len(key_bytes) % 4])
        key = bytes(key_bytes)
        enc = bytes((((x ^ key[i % len(key)]) >> 4) | ((x ^ key[i % len(key)]) << 4)) & 0xFF for i, x in enumerate(raw))
        header = b"ISSetupStream\0" + struct.pack("<HI", 1, 2) + b"\0" * 26
        # Build the packed Unicode entry explicitly to avoid format-string ambiguity.
        eh = bytearray(24)
        put(eh, 0, "I", len(name.encode("utf-16le")))
        put(eh, 4, "H", 2)
        put(eh, 10, "I", len(enc))
        put(eh, 22, "H", 1)
        body = header[:20] + b"\0" * 26 + bytes(eh) + name.encode("utf-16le") + enc
    else:
        body = bytearray(b"InstallShield\0" + struct.pack("<HI", 1, 0) + b"\0" * 26)
        eh = bytearray(312)
        eh[:len(name)] = name.encode()
        put(eh, 260, "I", 0)
        put(eh, 268, "I", len(plain))
        body += eh + plain
    path.write_bytes(pe_overlay(bytes(body)))
    return plain


def run(host: pathlib.Path, wcx: pathlib.Path, archive: pathlib.Path, out: pathlib.Path, expected: bytes, count: int | None = None) -> None:
    out.mkdir(parents=True, exist_ok=True)
    args = [str(host), str(wcx), str(archive), str(out)]
    if count is not None:
        args += ["payload.txt", str(count)]
    subprocess.run(args, check=True)
    files = [p for p in out.rglob("*") if p.is_file()]
    assert files and any(p.read_bytes() == expected for p in files), (archive, files)


def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: installshield.py HOST WCX")
    host, wcx = map(pathlib.Path, sys.argv[1:])
    with tempfile.TemporaryDirectory() as td:
        root = pathlib.Path(td)
        cases = []
        for name, make, expected in (
            ("is3.cab", is3, b"AIAIAIAIAIAIA"),
            ("is5.cab", lambda p: cab(p, 5), b"InstallShield"),
            ("is5-zdata.cab", lambda p: cab(p, 5, compressed=True), b"InstallShield"),
            ("is6-old-zdata.cab", lambda p: cab(p, 6, compressed=True, old_zdata=True), b"InstallShield"),
            ("is6.cab", lambda p: cab(p, 6), b"InstallShield"),
            ("is17.cab", lambda p: cab(p, 17, unicode=True), b"InstallShield"),
            ("plain.cab", lambda p: plain_sfx(p, False), b"plain-data"),
            ("plain-unicode.cab", lambda p: plain_sfx(p, True), b"plain-data"),
            ("encoded.cab", lambda p: encoded_sfx(p, False), b"encoded-data"),
            ("encoded-unicode.cab", lambda p: encoded_sfx(p, True), b"encoded-data"),
        ):
            archive = root / name
            data = make(archive)
            out = root / (name + ".out")
            run(host, wcx, archive, out, expected)
            cases.append(name)
        print("InstallShield synthetic cases passed:", ", ".join(cases))


if __name__ == "__main__":
    main()
