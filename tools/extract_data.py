#!/usr/bin/env python3.12
"""extract_data.py -- copy Return to Castle Wolfenstein's game data into main/ (used by `make data`).

Accepts, in this order of preference:
  * an installed game: a directory with Main/ (or main/) holding pak0.pk3, sp_pak*.pk3, ...
  * the retail CD image (.iso, e.g. RCWUSA.iso) or its Setup/Setup.exe: the files are inside a
    Wise installer; they are unpacked without running it (no Wine, no mounting).

Only the files the installer puts in Main/ are written (pak0.pk3, sp_pak1-2.pk3, mp_pak0-2.pk3,
autoexec.cfg, hunkusage.dat, scripts/translation.cfg), plus rtcwkey from an install, if present.
Pak names are lowercased. Nothing here is ever part of the repository.

  tools/extract_data.py ~/Games/rtcw            # a directory with an install or an .iso
  tools/extract_data.py ~/Games/rtcw/RCWUSA.iso --dest main

How the CD is read (stdlib only): the ISO 9660 directory tree gives the extent of Setup/Setup.exe.
After its small PE stub, a Wise installer stores each file as a raw deflate stream followed by
its CRC-32. One of the first streams is the WiseScript; each "install file" entry in it ends with
the file's CRC-32 followed by the destination path (%MAINDIR%\\main\\pak0.pk3). Every stream is
inflated in turn and kept when its CRC-32 matches a Main/ entry of the script.
"""

import argparse
import mmap
import os
import shutil
import struct
import sys
import zlib

SECTOR = 2048


# ---------------------------------------------------------------------------
# ISO 9660

def iso_find(m, path):
    """(offset, size) of a file in an ISO 9660 image; path components match case-insensitively."""
    pvd = 16 * SECTOR
    if m[pvd + 1:pvd + 6] != b"CD001":
        raise ValueError("not an ISO 9660 image")
    root = m[pvd + 156:pvd + 156 + 34]
    extent, size = struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0]
    parts = [p for p in path.replace("\\", "/").split("/") if p]
    for i, part in enumerate(parts):
        found = None
        pos, end = extent * SECTOR, extent * SECTOR + size
        while pos < end:
            reclen = m[pos]
            if reclen == 0:                                  # records don't cross sectors
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            ext, sz = struct.unpack_from("<I", m, pos + 2)[0], struct.unpack_from("<I", m, pos + 10)[0]
            flags, namelen = m[pos + 25], m[pos + 32]
            name = m[pos + 33:pos + 33 + namelen].decode("latin-1").split(";")[0].rstrip(".")
            if name.lower() == part.lower():
                found = (ext, sz, flags & 2)
                break
            pos += reclen
        if not found:
            return None
        extent, size, isdir = found
        if i < len(parts) - 1 and not isdir:
            return None
    return extent * SECTOR, size


# ---------------------------------------------------------------------------
# Wise installer

def pe_overlay(m, base):
    """End of the last PE section: the Wise data starts there."""
    pe = struct.unpack_from("<I", m, base + 0x3C)[0]
    nsec = struct.unpack_from("<H", m, base + pe + 6)[0]
    optsize = struct.unpack_from("<H", m, base + pe + 20)[0]
    sec = base + pe + 24 + optsize
    end = 0
    for i in range(nsec):
        rawsize, rawptr = struct.unpack_from("<II", m, sec + 40 * i + 16)
        end = max(end, rawptr + rawsize)
    return base + end


def inflate_at(m, pos, limit, sink):
    """Inflate the raw deflate stream at pos. Returns (end, crc, size) or None if there is none."""
    d = zlib.decompressobj(-15)
    crc = size = 0
    p = pos
    step = 4096                                   # small first reads: most offsets fail at once
    try:
        while p < limit:
            chunk = m[p:min(p + step, limit)]
            out = d.decompress(chunk)
            if out:
                crc = zlib.crc32(out, crc)
                size += len(out)
                if sink:
                    sink(out)
            if d.eof:
                return p + len(chunk) - len(d.unused_data), crc, size
            p += len(chunk)
            if size == 0 and p - pos > 65536:
                return None
            step = 1 << 20
    except zlib.error:
        return None
    return None


def script_entries(script):
    """{crc32: relative path under main/} for the Main/ files of the WiseScript."""
    entries = {}
    key = b"%MAINDIR%\\"
    i = script.find(key)
    while i >= 0:
        end = script.find(b"\0", i)
        dest = script[i + len(key):end].decode("latin-1")
        if dest.lower().startswith("main\\") and i >= 4:
            crc = struct.unpack_from("<I", script, i - 4)[0]
            rel = dest[5:].replace("\\", "/")
            if rel.lower().endswith(".pk3"):
                rel = rel.lower()
            if crc and rel and "/" not in rel.rstrip("/")[-1:]:
                entries[crc] = rel
        i = script.find(key, i + 1)
    return entries


def extract_wise(m, start, limit, dest):
    pos = pe_overlay(m, start)
    wanted = None
    written = []
    tmp = os.path.join(dest, ".extract.tmp")
    while pos < limit - 4:
        buf = bytearray() if wanted is None else None
        fh = open(tmp, "wb") if wanted is not None else None

        def sink(data):
            if fh:
                fh.write(data)
            else:
                buf.extend(data)

        r = inflate_at(m, pos, limit, sink)
        if fh:
            fh.close()
        if not r:
            pos += 1
            continue
        end, crc, size = r
        if struct.unpack_from("<I", m, end)[0] != crc or size == 0:
            pos += 1
            continue
        if wanted is None:
            if b"%MAINDIR%\\" in buf:
                wanted = script_entries(bytes(buf))
                if not wanted:
                    sys.exit("the Wise script lists no Main/ files")
        elif crc in wanted:
            rel = wanted.pop(crc)
            out = os.path.join(dest, rel)
            os.makedirs(os.path.dirname(out), exist_ok=True)
            os.replace(tmp, out)
            written.append(rel)
            print(f"extract {rel} ({size} bytes)")
            if not wanted:
                break
        pos = end + 4
    if os.path.exists(tmp):
        os.remove(tmp)
    if wanted is None:
        sys.exit("no Wise installer script found")
    missing = sorted(v for v in (wanted or {}).values() if v.endswith(".pk3"))
    if missing:
        print("warning: not found in the installer: " + ", ".join(missing), file=sys.stderr)
    return written


# ---------------------------------------------------------------------------

def copy_install(src, dest):
    main = next((os.path.join(src, d) for d in os.listdir(src)
                 if d.lower() == "main" and os.path.isdir(os.path.join(src, d))), None)
    if not main:
        return False
    paks = [f for f in os.listdir(main) if f.lower().endswith(".pk3")]
    if not paks:
        return False
    for f in sorted(paks):
        print(f"copy {os.path.join(main, f)} -> {dest}/{f.lower()}")
        shutil.copy2(os.path.join(main, f), os.path.join(dest, f.lower()))
    for f in ("rtcwkey", "hunkusage.dat"):
        p = os.path.join(main, f)
        if os.path.isfile(p):
            print(f"copy {p} -> {dest}/{f}")
            shutil.copy2(p, os.path.join(dest, f))
    return True


def extract_image(path, dest):
    with open(path, "rb") as f:
        m = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        if m[:2] == b"MZ":
            start, size = 0, len(m)
        else:
            loc = iso_find(m, "Setup/Setup.exe")
            if not loc:
                sys.exit(f"{path}: no Setup/Setup.exe on this image")
            start, size = loc
        if m[start:start + 2] != b"MZ":
            sys.exit(f"{path}: Setup.exe is not a Windows executable")
        print(f"unpacking the Wise installer in {path} (takes a minute)")
        extract_wise(m, start, start + size, dest)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("source", help="install directory, CD image (.iso), Setup.exe, or a directory holding one")
    p.add_argument("--dest", default=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "main"))
    a = p.parse_args()
    src = os.path.expanduser(a.source)
    os.makedirs(a.dest, exist_ok=True)
    if os.path.isdir(src):
        if copy_install(src, a.dest):
            return
        images = sorted(f for f in os.listdir(src) if f.lower().endswith(".iso"))
        if not images:
            sys.exit(f"{src}: no Main/*.pk3 and no .iso image (set GAMEDIR=...)")
        src = os.path.join(src, images[0])
    if not os.path.isfile(src):
        sys.exit(f"{src}: not found (set GAMEDIR=...)")
    extract_image(src, a.dest)


if __name__ == "__main__":
    main()
