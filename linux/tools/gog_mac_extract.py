#!/usr/bin/env python3
"""Extracts a GOG macOS offline installer (.pkg + GameData_N_xx parts) into a plain game folder, without macOS.

GOG's macOS .pkg is a XAR archive. Its package.pkg/Scripts entry is a gzip'd cpio archive with the postinstall
script (and, for big games, the game itself); package.pkg/Payload is a cpio archive (gzip or Apple pbzx). The
GameData_N_aa, _ab, ... files next to the .pkg are pieces of further archives that the installer joins. This tool
only uses the Python standard library, so it runs on ArmadaOS, any Linux and Windows alike.

  gog_mac_extract.py info    INSTALLER.pkg              list the XAR entries and show the install scripts
  gog_mac_extract.py extract INSTALLER.pkg OUT_DIR      unpack Scripts and Payload into OUT_DIR
  gog_mac_extract.py join    DOWNLOAD_DIR OUT_DIR       join GameData_N_xx pieces into OUT_DIR/GameData_N
  gog_mac_extract.py install DOWNLOAD_DIR OUT_DIR       install every .pkg of DOWNLOAD_DIR (game, DLC, language
                                                        patches) into OUT_DIR as GOG's postinstall does
"""
from __future__ import annotations

import bz2
import lzma
import os
import re
import shutil
import struct
import sys
import xml.etree.ElementTree as ET
import zlib
from pathlib import Path
from typing import BinaryIO, Iterator

CHUNK = 8 << 20


# --- XAR ------------------------------------------------------------------------------------------------------------

class XarEntry:
    def __init__(self, path: str, kind: str, offset: int, length: int, size: int, encoding: str):
        self.path, self.kind, self.offset, self.length, self.size, self.encoding = path, kind, offset, length, size, encoding

    def __repr__(self) -> str:
        return f"{self.path} ({self.kind}, {self.size} bytes, {self.length} stored at +{self.offset}, {self.encoding})"


def read_xar(f: BinaryIO) -> tuple[list[XarEntry], int]:
    head = f.read(28)
    magic, hsize, _ver, toc_c, toc_u, _ck = struct.unpack(">4sHHQQI", head)
    if magic != b"xar!":
        raise SystemExit("not a XAR archive (a macOS .pkg starts with 'xar!')")
    f.seek(hsize)
    toc = zlib.decompress(f.read(toc_c))
    if len(toc) != toc_u:
        print(f"warning: TOC is {len(toc)} bytes, header says {toc_u}", file=sys.stderr)
    heap = hsize + toc_c
    root = ET.fromstring(toc)
    entries: list[XarEntry] = []

    def walk(node: ET.Element, prefix: str) -> None:
        for fe in node.findall("file"):
            name = fe.findtext("name") or "?"
            kind = fe.findtext("type") or "file"
            path = f"{prefix}{name}"
            data = fe.find("data")
            if data is not None:
                enc = data.find("encoding")
                entries.append(XarEntry(path, kind, heap + int(data.findtext("offset", "0")),
                                        int(data.findtext("length", "0")), int(data.findtext("size", "0")),
                                        enc.get("style", "application/octet-stream") if enc is not None else "application/octet-stream"))
            else:
                entries.append(XarEntry(path, kind, 0, 0, 0, ""))
            walk(fe, path + "/")

    walk(root.find("toc"), "")
    return entries, heap


def xar_stream(f: BinaryIO, e: XarEntry) -> Iterator[bytes]:
    """Decoded bytes of one XAR entry, in chunks."""
    f.seek(e.offset)
    left = e.length
    if "gzip" in e.encoding:
        d = zlib.decompressobj()  # XAR "gzip" is a zlib stream
    elif "bzip2" in e.encoding:
        d = bz2.BZ2Decompressor()
    else:
        d = None
    while left > 0:
        buf = f.read(min(CHUNK, left))
        if not buf:
            raise SystemExit(f"{e.path}: the file ends early (incomplete download?)")
        left -= len(buf)
        yield d.decompress(buf) if d else buf
    if d is not None and hasattr(d, "flush"):
        tail = d.flush()
        if tail:
            yield tail


# --- Archive layers inside Scripts / Payload -------------------------------------------------------------------------

class Reader:
    """Pull-based byte reader over a chunk iterator."""

    def __init__(self, it: Iterator[bytes]):
        self.it, self.buf, self.eof = it, bytearray(), False

    def _fill(self, n: int) -> None:
        while len(self.buf) < n and not self.eof:
            try:
                self.buf += next(self.it)
            except StopIteration:
                self.eof = True

    def peek(self, n: int) -> bytes:
        self._fill(n)
        return bytes(self.buf[:n])

    def read(self, n: int) -> bytes:
        self._fill(n)
        out = bytes(self.buf[:n])
        del self.buf[:n]
        return out

    def chunks(self) -> Iterator[bytes]:
        if self.buf:
            yield bytes(self.buf)
            self.buf.clear()
        if not self.eof:
            yield from self.it


def gunzip(it: Iterator[bytes]) -> Iterator[bytes]:
    d = zlib.decompressobj(16 + zlib.MAX_WBITS)
    for c in it:
        while c:
            out = d.decompress(c)
            if out:
                yield out
            if d.eof:  # concatenated gzip members
                c = d.unused_data
                d = zlib.decompressobj(16 + zlib.MAX_WBITS)
            else:
                c = b""


def pbzx(r: Reader) -> Iterator[bytes]:
    """Apple pbzx: 'pbzx' + u64 block size, then (u64 raw size, u64 stored size, data) chunks of xz or raw data."""
    r.read(4)
    r.read(8)
    while True:
        hdr = r.read(16)
        if len(hdr) < 16:
            return
        raw, stored = struct.unpack(">QQ", hdr)
        data = r.read(stored)
        yield lzma.decompress(data) if data[:6] == b"\xfd7zXZ\x00" else data


def decoded(it: Iterator[bytes]) -> Reader:
    """Peels compression layers (gzip, pbzx, xz, bzip2) until a cpio / other archive is left."""
    r = Reader(it)
    while True:
        m = r.peek(6)
        if m[:2] == b"\x1f\x8b":
            r = Reader(gunzip(r.chunks()))
        elif m[:4] == b"pbzx":
            r = Reader(pbzx(r))
        elif m[:6] == b"\xfd7zXZ\x00":
            dec = lzma.LZMADecompressor()
            r = Reader(dec.decompress(c) for c in r.chunks())
        elif m[:3] == b"BZh":
            dec2 = bz2.BZ2Decompressor()
            r = Reader(dec2.decompress(c) for c in r.chunks())
        else:
            return r


def safe_join(base: Path, name: str) -> Path:
    name = name.lstrip("./").lstrip("/")
    p = (base / name).resolve()
    if base.resolve() not in p.parents and p != base.resolve():
        raise SystemExit(f"refusing a path outside the output folder: {name}")
    return p


def cpio_extract(r: Reader, out: Path, verbose: bool = False, rename=None, progress=None) -> int:
    """odc (070707) and newc (070701/070702) cpio. Returns the number of files written.
    rename(name) -> relative path to write it at, or None to skip the entry."""
    count = 0
    while True:
        magic = r.peek(6)
        if magic == b"070707":
            h = r.read(76)
            mode = int(h[18:24], 8)
            namesize = int(h[59:65], 8)
            filesize = int(h[65:76], 8)
            name = r.read(namesize)[:-1].decode("utf-8", "replace")
            pad_name = pad_data = 0
        elif magic in (b"070701", b"070702"):
            h = r.read(110)
            mode = int(h[14:22], 16)
            namesize = int(h[94:102], 16)
            filesize = int(h[54:62], 16)
            name = r.read(namesize)[:-1].decode("utf-8", "replace")
            pad_name = (4 - (110 + namesize) % 4) % 4
            pad_data = (4 - filesize % 4) % 4
        elif not magic:
            return count
        else:
            raise SystemExit(f"unknown archive format inside the package (starts with {magic!r})")
        r.read(pad_name)
        if name == "TRAILER!!!":
            return count
        kind = mode & 0o170000
        if rename is not None:
            new = rename(name)
            if new is None:
                left = filesize
                while left:
                    b = r.read(min(CHUNK, left))
                    if not b:
                        raise SystemExit(f"{name}: archive ends early")
                    left -= len(b)
                r.read(pad_data)
                continue
            name = new
        dest = safe_join(out, name) if name not in (".", "") else out
        if kind == 0o040000:
            dest.mkdir(parents=True, exist_ok=True)
        elif kind == 0o120000:
            target = r.read(filesize).decode("utf-8", "replace")
            dest.parent.mkdir(parents=True, exist_ok=True)
            if dest.is_symlink() or dest.exists():
                dest.unlink()
            made = False
            if os.name != "nt" and not os.environ.get("GOG_NO_SYMLINKS"):
                try:
                    os.symlink(target, dest)
                    made = True
                except OSError:
                    pass
            if not made:
                # Windows (NTFS links do not survive a copy to Linux): resolved into a real copy once the whole
                # archive is out (the target may come later in the archive).
                PENDING_LINKS.append((dest, target))
        elif kind == 0o100000:
            dest.parent.mkdir(parents=True, exist_ok=True)
            left = filesize
            with open(dest, "wb") as o:
                while left:
                    b = r.read(min(CHUNK, left))
                    if not b:
                        raise SystemExit(f"{name}: archive ends early")
                    o.write(b)
                    left -= len(b)
                    if progress:
                        progress(len(b))
            try:
                os.chmod(dest, mode & 0o777 | 0o200)
            except OSError:
                pass
            count += 1
            if verbose:
                print(f"  {name} ({filesize} bytes)")
        else:
            r.read(filesize)
        r.read(pad_data)


PENDING_LINKS: list[tuple[Path, str]] = []


def resolve_pending_links() -> None:
    """Replaces each symbolic link that could not be created by a copy of what it points to."""
    for _ in range(8):  # links to links: a few passes
        left = []
        for dest, target in PENDING_LINKS:
            src = (dest.parent / target).resolve()
            if src.is_dir():
                shutil.copytree(src, dest, dirs_exist_ok=True)
            elif src.is_file():
                shutil.copy2(src, dest)
            else:
                left.append((dest, target))
        if len(left) == len(PENDING_LINKS):
            break
        PENDING_LINKS[:] = left
    for dest, target in PENDING_LINKS:
        print(f"warning: link {dest} -> {target} points to nothing in the archive", file=sys.stderr)
    PENDING_LINKS.clear()


def unpack_entry(f: BinaryIO, e: XarEntry, out: Path) -> None:
    out.mkdir(parents=True, exist_ok=True)
    r = decoded(xar_stream(f, e))
    head = r.peek(6)
    if head[:5] in (b"07070",):
        n = cpio_extract(r, out, verbose=e.size < (64 << 20))
        resolve_pending_links()
        print(f"{e.path}: {n} files -> {out}")
    else:
        dest = out / Path(e.path).name
        with open(dest, "wb") as o:
            for c in r.chunks():
                o.write(c)
        print(f"{e.path}: saved as {dest} (not a cpio archive, starts with {head!r})")


# --- Commands ---------------------------------------------------------------------------------------------------------

def cmd_info(pkg: Path) -> None:
    with open(pkg, "rb") as f:
        entries, heap = read_xar(f)
        print(f"{pkg.name}: {pkg.stat().st_size} bytes, heap at {heap}")
        for e in entries:
            print("  ", e)
        for e in entries:
            if e.kind == "file" and Path(e.path).name in ("Distribution", "PackageInfo"):
                print(f"\n----- {e.path} -----")
                print(b"".join(xar_stream(f, e)).decode("utf-8", "replace"))
        for e in entries:
            if e.kind == "file" and Path(e.path).name == "Scripts" and e.size < (256 << 20):
                tmp = Path(".gog_scripts_preview")
                shutil.rmtree(tmp, ignore_errors=True)
                unpack_entry(f, e, tmp)
                for s in sorted(tmp.rglob("*")):
                    if s.is_file() and s.stat().st_size < 200_000:
                        print(f"\n----- Scripts/{s.relative_to(tmp)} -----")
                        print(s.read_text("utf-8", "replace"))
                shutil.rmtree(tmp, ignore_errors=True)


def cmd_extract(pkg: Path, out: Path) -> None:
    with open(pkg, "rb") as f:
        entries, _ = read_xar(f)
        for e in entries:
            if e.kind != "file":
                continue
            name = Path(e.path).name
            if name == "Scripts":
                unpack_entry(f, e, out / "scripts")
            elif name == "Payload":
                unpack_entry(f, e, out / "payload")
            elif name in ("Distribution", "PackageInfo", "Bom"):
                (out / "meta").mkdir(parents=True, exist_ok=True)
                with open(out / "meta" / name, "wb") as o:
                    for c in xar_stream(f, e):
                        o.write(c)


def cmd_join(src: Path, out: Path) -> None:
    groups: dict[str, list[Path]] = {}
    for p in sorted(src.iterdir()):
        m = re.fullmatch(r"(GameData_\d+)_([a-z]{2})", p.name)
        if m:
            groups.setdefault(m.group(1), []).append(p)
    if not groups:
        raise SystemExit(f"no GameData_N_xx pieces in {src}")
    out.mkdir(parents=True, exist_ok=True)
    for name, parts in sorted(groups.items()):
        dest = out / name
        print(f"{name}: {' + '.join(p.name for p in parts)} -> {dest}")
        with open(dest, "wb") as o:
            for p in parts:
                with open(p, "rb") as i:
                    shutil.copyfileobj(i, o, CHUNK)
        with open(dest, "rb") as i:
            print(f"  starts with {i.read(8)!r}")


# --- install: what GOG's postinstall does, without macOS ------------------------------------------------------------

def pkg_order(p: Path) -> tuple[int, str]:
    n = p.name.lower()
    if n.startswith("dlc_"):
        return (1, n)
    if "language_patch" in n or "language" in n:
        return (2 if "phantom" not in n else 3, n)
    return (0, n)


class Progress:
    def __init__(self, total: int):
        import time
        self.total, self.done, self.t0, self.last, self.time = max(1, total), 0, time.time(), 0.0, time.time

    def __call__(self, n: int) -> None:
        self.done += n
        now = self.time()
        if now - self.last >= 5:
            self.last = now
            el = now - self.t0
            rate = self.done / el if el > 0 else 0
            eta = (self.total - self.done) / rate if rate > 0 else 0
            print(f"  {self.done / 2**30:7.1f} / {self.total / 2**30:.1f} GiB  "
                  f"({100 * self.done / self.total:5.1f} %, {rate / 2**20:6.1f} MiB/s, quedan ~{eta / 60:.0f} min)",
                  flush=True)


def check_pieces(group: str, pieces: list[Path]) -> None:
    """GameData_N_aa, _ab, ... must be consecutive, and every piece but the last a full chunk."""
    def idx(p: Path) -> int:
        a, b = p.name[-2:]
        return (ord(a) - 97) * 26 + (ord(b) - 97)
    want = 0
    for p in pieces:
        if idx(p) != want:
            missing = chr(97 + want // 26) + chr(97 + want % 26)
            raise SystemExit(f"Falta el archivo {group}_{missing}: vuelve a descargarlo de GOG")
        want += 1
    sizes = {p.stat().st_size for p in pieces[:-1]}
    if len(sizes) > 1:
        bad = [p.name for p in pieces[:-1] if p.stat().st_size != max(sizes)]
        raise SystemExit("Archivos incompletos (vuelve a descargarlos de GOG): " + ", ".join(bad))


def cmd_install(src: Path, out: Path) -> None:
    pkgs = sorted(src.glob("*.pkg"), key=pkg_order)
    if not pkgs:
        raise SystemExit(f"No hay archivos .pkg en {src}")
    partial = [p.name for p in src.iterdir() if p.suffix.lower() in (".crdownload", ".part", ".partial", ".tmp")]
    if partial:
        raise SystemExit("La descarga no ha terminado (hay archivos a medias: " + ", ".join(partial[:5]) + ")")
    if not any(pkg_order(p)[0] == 0 for p in pkgs):
        raise SystemExit("No está el instalador del juego base (cyberpunk_2077_..._macOS_....pkg)")
    parts = sorted(src.glob("GameData_*_*"))
    groups: dict[int, list[Path]] = {}
    for p in parts:
        m = re.fullmatch(r"GameData_(\d+)_([a-z]{2})", p.name)
        if m:
            groups.setdefault(int(m.group(1)), []).append(p)
    for n in range(1, max(groups, default=0) + 1):
        if n not in groups:
            raise SystemExit(f"Faltan los archivos GameData_{n}_*: vuelve a descargarlos de GOG")
        check_pieces(f"GameData_{n}", sorted(groups[n]))
    need = sum(p.stat().st_size for p in pkgs) + sum(p.stat().st_size for p in parts)
    out.mkdir(parents=True, exist_ok=True)
    free = shutil.disk_usage(out).free
    print(f"Paquetes: {', '.join(p.name for p in pkgs)}")
    print(f"Trozos GameData: {len(parts)}")
    print(f"Espacio necesario ~{need / 2**30:.0f} GiB, libre en destino {free / 2**30:.0f} GiB")
    if free < need * 1.02:
        raise SystemExit("No hay espacio suficiente en el destino.")
    prog = Progress(need)
    support_dir = out / "_gog_support"
    post_scripts: list[str] = []

    def rename(name: str):
        n = name[2:] if name.startswith("./") else name
        if n.startswith("payload/"):
            return n[len("payload/"):]
        if n == "payload":
            return "."
        if n.startswith("support/"):
            return "_gog_support/" + n[len("support/"):]
        if n == "postinstall":
            return "_gog_support/postinstall-" + current[0]
        return None

    current = [""]
    for pkg in pkgs:
        current[0] = pkg.stem
        print(f"\n== {pkg.name}", flush=True)
        with open(pkg, "rb") as f:
            entries, _ = read_xar(f)
            scripts = [e for e in entries if e.kind == "file" and Path(e.path).name == "Scripts"]
            payload = [e for e in entries if e.kind == "file" and Path(e.path).name == "Payload"]
            for e in scripts + payload:
                r = decoded(xar_stream(f, e))
                n = cpio_extract(r, out, rename=rename, progress=prog)
                resolve_pending_links()
                print(f"  {e.path}: {n} archivos", flush=True)
        post = out / "_gog_support" / f"postinstall-{pkg.stem}"
        if post.exists():
            post_scripts.append(post.read_text("utf-8", "replace"))
            # cat "${pkgpath}"/GameData_N_* > "${gog_full_path}/<file>"
            for m in re.finditer(r'cat\s+"\$\{pkgpath\}"/(GameData_\d+)_\*\s*>\s*"\$\{gog_full_path\}/([^"]+)"',
                                 post.read_text("utf-8", "replace")):
                group, rel = m.group(1), m.group(2)
                pieces = sorted(src.glob(f"{group}_*"))
                if not pieces:
                    raise SystemExit(f"Faltan los archivos {group}_* en {src}")
                check_pieces(group, pieces)
                dest = safe_join(out, rel)
                dest.parent.mkdir(parents=True, exist_ok=True)
                print(f"  {group} ({len(pieces)} trozos) -> {rel}", flush=True)
                with open(dest, "wb") as o:
                    for piece in pieces:
                        with open(piece, "rb") as i:
                            while True:
                                b = i.read(CHUNK)
                                if not b:
                                    break
                                o.write(b)
                                prog(len(b))
    extra = sorted(p for p in support_dir.glob("*.sh")) if support_dir.exists() else []
    if extra:
        print("\nAVISO: el instalador trae scripts de soporte que no se han ejecutado:")
        for p in extra:
            print(f"  {p}")
    exe = out / "Cyberpunk2077.app" / "Contents" / "MacOS" / "Cyberpunk2077"
    print(f"\nListo: {out}")
    print("Ejecutable del juego: " + ("OK" if exe.exists() else "NO ENCONTRADO"))
    if not exe.exists():
        raise SystemExit(1)


def main(argv: list[str]) -> int:
    if len(argv) < 3 or argv[1] not in ("info", "extract", "join", "install"):
        print(__doc__)
        return 2
    if argv[1] == "info":
        cmd_info(Path(argv[2]))
    elif argv[1] == "extract" and len(argv) >= 4:
        cmd_extract(Path(argv[2]), Path(argv[3]))
    elif argv[1] == "install" and len(argv) >= 4:
        cmd_install(Path(argv[2]), Path(argv[3]))
    elif argv[1] == "join" and len(argv) >= 4:
        cmd_join(Path(argv[2]), Path(argv[3]))
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
