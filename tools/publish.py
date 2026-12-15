"""Pubblica un'app nel Tiglio Store (solo chi puo' scrivere nel repository).
    python tools/publish.py app.c --id mia-app --name "La mia app|My app" \
        --desc "Cosa fa|What it does" --category game --version 1 --push
Compila i .c in .tig (i .semi restano sorgenti), aggiorna catalog.txt nella
cartella del repository dello store e, con --push, carica tutto.
Con --private il sorgente .c non viene copiato: nello store va solo il .tig.
SPDX-License-Identifier: MIT"""
import argparse
import hashlib
import pathlib
import re
import shutil
import subprocess
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import tigc  # noqa: E402

DEFAULT_STORE = pathlib.Path(__file__).resolve().parents[2] / "tiglio-store"


def main():
    p = argparse.ArgumentParser()
    p.add_argument("source")
    p.add_argument("--id", required=True, help="lettere minuscole, cifre e -, massimo 15")
    p.add_argument("--name", required=True, help='"italiano|english"')
    p.add_argument("--desc", required=True, help='"italiano|english"')
    p.add_argument("--category", choices=["game", "tool"], required=True)
    p.add_argument("--version", default="1")
    p.add_argument("--author", default="TIGLIO")
    p.add_argument("--store", default=str(DEFAULT_STORE))
    p.add_argument("--push", action="store_true")
    p.add_argument("--private", action="store_true", help="carica solo il .tig, il sorgente resta tuo")
    a = p.parse_args()

    if not re.fullmatch(r"[a-z0-9-]{1,15}", a.id) or a.id == "catalog":
        raise SystemExit("id non valido")
    name, desc = a.name.split("|"), a.desc.split("|")
    if len(name) != 2 or len(desc) != 2:
        raise SystemExit('--name e --desc vogliono "italiano|english"')
    store = pathlib.Path(a.store)
    source = pathlib.Path(a.source).resolve()
    (store / "apps").mkdir(parents=True, exist_ok=True)
    (store / "src").mkdir(exist_ok=True)

    if source.suffix == ".semi":
        kind = "semi"
        target = store / "apps" / (a.id + ".semi")
        target.write_bytes(source.read_bytes().replace(b"\r\n", b"\n"))
        if target.stat().st_size >= 2048:
            raise SystemExit("un programma Semi sta in 2 KB")
    elif source.suffix == ".c":
        kind = "tig"
        target = store / "apps" / (a.id + ".tig")
        tigc.build([str(source)], str(target))
        if not a.private and source.parent != (store / "src").resolve():
            shutil.copy(source, store / "src" / (a.id + ".c"))
    else:
        raise SystemExit("serve un file .c o .semi")

    data = target.read_bytes()
    fields = [a.id, a.version, a.category, kind, str(len(data)), hashlib.sha256(data).hexdigest(), a.author,
              name[0], name[1], desc[0], desc[1]]
    limits = [15, 7, 4, 4, 7, 64, 19, 27, 27, 89, 89]
    for value, limit in zip(fields, limits):
        if "|" in value or "\n" in value or len(value) > limit or any(ord(c) > 255 for c in value):
            raise SystemExit("campo non valido o troppo lungo: %r" % value)
    catalog = store / "catalog.txt"
    lines = catalog.read_text(encoding="latin-1").splitlines() if catalog.exists() else []
    lines = [l for l in lines if l and not l.startswith(a.id + "|")]
    lines.append("|".join(fields))
    if len(lines) > 40:
        raise SystemExit("il catalogo tiene 40 app")
    catalog.write_bytes(("\n".join(lines) + "\n").encode("latin-1"))
    print("%s %s pronta (%d byte)" % (a.id, a.version, len(data)))

    if a.push:
        def git(*args):
            subprocess.run(["git", "-C", str(store), *args], check=True)
        git("add", "-A")
        git("commit", "-m", "Publish %s %s" % (a.id, a.version))
        git("push")


if __name__ == "__main__":
    main()
