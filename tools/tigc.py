"""Compila una o piu' sorgenti C in un programma .tig per Tiglio OS.
    python tools/tigc.py app.c [altri.c ...] [-o app.tig]
Serve Visual Studio con gli strumenti C++. SPDX-License-Identifier: MIT"""
import argparse
import os
import pathlib
import struct
import subprocess
import tempfile

SDK = pathlib.Path(__file__).resolve().parent.parent / "sdk"
BASE = 0x8000000000
LIMIT = 256 * 1024 - 512


def tools():
    vswhere = os.path.expandvars(r"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe")
    found = subprocess.run([vswhere, "-all", "-products", "*", "-find", r"VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe"],
                           capture_output=True, text=True, check=True).stdout.split("\n")
    found = [f.strip() for f in found if f.strip()]
    if not found:
        raise SystemExit("Compilatore MSVC non trovato")
    return pathlib.Path(found[-1]).parent


def run(command):
    result = subprocess.run([str(c) for c in command], capture_output=True, text=True, errors="replace")
    if result.returncode:
        raise SystemExit(result.stdout + result.stderr)


def flat(exe):
    """Dal file PE: l'immagine cosi' come va in memoria, quanta ne serve e il punto di partenza."""
    d = exe.read_bytes()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    count = struct.unpack_from("<H", d, pe + 6)[0]
    optional = struct.unpack_from("<H", d, pe + 20)[0]
    entry = struct.unpack_from("<I", d, pe + 24 + 16)[0]
    image, memory = bytearray(), 0
    for i in range(count):
        at = pe + 24 + optional + 40 * i
        name = d[at:at + 8].rstrip(b"\0")
        vsize, rva, rsize, raw = struct.unpack_from("<IIII", d, at + 8)
        if name in (b".reloc", b".pdata"):
            continue
        memory = max(memory, rva + vsize)
        data = d[raw:raw + min(rsize, vsize)].rstrip(b"\0")
        if data:
            if len(image) < rva + len(data):
                image += bytes(rva + len(data) - len(image))
            image[rva:rva + len(data)] = data
    return bytes(image), memory, entry


def build(sources, output):
    bin_dir = tools()
    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        run([bin_dir / "ml64.exe", "/nologo", "/c", "/Fo" + str(folder / "syscall.obj"), SDK / "syscall.asm"])
        objects = [folder / "syscall.obj"]
        for i, source in enumerate(sources):
            obj = folder / ("s%d.obj" % i)
            run([bin_dir / "cl.exe", "/nologo", "/c", "/O1", "/GS-", "/Gs10000000", "/Zl", "/W3",
                 "/I" + str(SDK), "/Fo" + str(obj), source])
            objects.append(obj)
        exe = folder / "app.exe"
        run([bin_dir / "link.exe", "/nologo", "/NODEFAULTLIB", "/ENTRY:_start", "/SUBSYSTEM:NATIVE",
             "/BASE:0x%x" % BASE, "/FIXED", "/OUT:" + str(exe), *objects])
        image, memory, entry = flat(exe)
    data = b"TIG2" + struct.pack("<III", len(image), memory, entry) + image
    if len(data) > LIMIT or memory > 0x800000:
        raise SystemExit("App troppo grande: file %d byte (max %d), memoria %d (max 8 MB)" % (len(data), LIMIT, memory))
    pathlib.Path(output).write_bytes(data)
    return len(data), memory


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("sources", nargs="+")
    parser.add_argument("-o", "--output")
    args = parser.parse_args()
    out = args.output or str(pathlib.Path(args.sources[0]).with_suffix(".tig"))
    size, memory = build(args.sources, out)
    print("%s: %d byte, %d KB di memoria" % (out, size, memory // 1024))
