#!/usr/bin/env python3
"""Checks a homebrew .nro produced by this project without a console.

  verify_nro.py game.nro                 NRO header, icon and NACP metadata
  verify_nro.py installer.nro --payload  also: every file in the RomFS payload matches the
                                         SHA-1 and size listed in payload/manifest.txt

Formats: NRO header at 0x10 ("NRO0"), asset section "ASET" after the NRO image (icon,
NACP, RomFS), RomFS level-3 layout (header, directory/file metadata tables, file data).
"""
import hashlib
import struct
import sys


def fail(msg):
    print(f"FAIL: {msg}")
    sys.exit(1)


def read_assets(data):
    if data[0x10:0x14] != b"NRO0":
        fail("missing NRO0 magic")
    nro_size = struct.unpack_from("<I", data, 0x18)[0]
    if nro_size > len(data):
        fail("NRO size larger than file")
    if data[nro_size:nro_size + 4] != b"ASET":
        fail("no ASET section (icon/NACP/RomFS)")
    icon_off, icon_size, nacp_off, nacp_size, romfs_off, romfs_size = struct.unpack_from("<6Q", data, nro_size + 8)
    base = nro_size
    return {
        "nro_size": nro_size,
        "icon": data[base + icon_off: base + icon_off + icon_size],
        "nacp": data[base + nacp_off: base + nacp_off + nacp_size],
        "romfs": data[base + romfs_off: base + romfs_off + romfs_size],
    }


def nacp_strings(nacp):
    title = nacp[0:0x200].split(b"\0")[0].decode()
    author = nacp[0x200:0x300].split(b"\0")[0].decode()
    version = nacp[0x3060:0x3070].split(b"\0")[0].decode()
    return title, author, version


def romfs_files(romfs):
    """Returns {path: bytes} for every file in a RomFS image."""
    hdr = struct.unpack_from("<10Q", romfs, 0)
    if hdr[0] != 0x50:
        fail(f"unexpected RomFS header size {hdr[0]:#x}")
    dir_meta_off, file_meta_off, data_off = hdr[3], hdr[7], hdr[9]
    files = {}

    def walk_dir(off, prefix):
        _parent, _sibling, child_dir, child_file, _hash, name_len = struct.unpack_from("<6I", romfs, dir_meta_off + off)
        name = romfs[dir_meta_off + off + 0x18: dir_meta_off + off + 0x18 + name_len].decode()
        path = f"{prefix}{name}/" if name else prefix
        f = child_file
        while f != 0xFFFFFFFF:
            _p, sibling, foff, fsize, _h, nlen = struct.unpack_from("<IIQQII", romfs, file_meta_off + f)
            fname = romfs[file_meta_off + f + 0x20: file_meta_off + f + 0x20 + nlen].decode()
            files[path + fname] = romfs[data_off + foff: data_off + foff + fsize]
            f = sibling
        d = child_dir
        while d != 0xFFFFFFFF:
            walk_dir(d, path)
            d = struct.unpack_from("<I", romfs, dir_meta_off + d + 4)[0]

    walk_dir(0, "")
    return files


def main():
    args = [a for a in sys.argv[1:] if a != "--payload"]
    check_payload = "--payload" in sys.argv[1:]
    if len(args) != 1:
        print(__doc__)
        sys.exit(2)
    path = args[0]
    data = open(path, "rb").read()
    assets = read_assets(data)
    title, author, version = nacp_strings(assets["nacp"])
    if not title or not version:
        fail("NACP title/version empty")
    if assets["icon"][:3] != b"\xff\xd8\xff":
        fail("icon is not a JPEG")
    print(f"OK  {path}: '{title}' v{version} by {author}, code {assets['nro_size'] // 1024} KiB, "
          f"icon {len(assets['icon'])} B, RomFS {len(assets['romfs']) // 1024} KiB")

    if not check_payload:
        return
    if not assets["romfs"]:
        fail("no RomFS: the installer has no payload")
    files = romfs_files(assets["romfs"])
    manifest = files.get("payload/manifest.txt")
    if manifest is None:
        fail("payload/manifest.txt missing from RomFS")
    meta, entries = {}, []
    for line in manifest.decode().splitlines():
        if line.startswith("#"):
            if "=" in line:
                k, v = line[1:].strip().split("=", 1)
                meta[k] = v
            continue
        sha, size, rel = line.split(" ", 2)
        entries.append((sha, int(size), rel))
    bad = 0
    for sha, size, rel in entries:
        blob = files.get("payload/files/" + rel)
        if blob is None:
            print(f"  missing: {rel}")
            bad += 1
        elif len(blob) != size or hashlib.sha1(blob).hexdigest() != sha:
            print(f"  mismatch: {rel}")
            bad += 1
    extra = [p for p in files if p.startswith("payload/files/") and p[len("payload/files/"):] not in {e[2] for e in entries}]
    for p in extra:
        print(f"  not in manifest: {p}")
    if bad or extra:
        fail(f"{bad} bad files, {len(extra)} unlisted files")
    total = sum(e[1] for e in entries)
    if "sm64coopdx.nro" not in {e[2] for e in entries}:
        fail("payload does not contain sm64coopdx.nro")
    game = read_assets(files["payload/files/sm64coopdx.nro"])
    _, _, game_version = nacp_strings(game["nacp"])
    if game_version != meta.get("game"):
        fail(f"embedded game is v{game_version} but the manifest says v{meta.get('game')}")
    print(f"OK  payload: {len(entries)} files, {total // (1024 * 1024)} MiB, all SHA-1 verified; "
          f"game v{meta.get('game')} port {meta.get('port')}")


if __name__ == "__main__":
    main()
