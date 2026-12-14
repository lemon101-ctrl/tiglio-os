"""Catalogo del Tiglio Store: mette apps/*.semi dentro il sistema.
Solo libreria standard. SPDX-License-Identifier: MIT"""
import pathlib
import sys


def c_string(text):
    return '"%s"' % text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", '\\n"\n     "')


def main(folder, out_path):
    entries = []
    for path in sorted(pathlib.Path(folder).glob("*.semi")):
        lines = path.read_text(encoding="ascii").splitlines()
        meta = dict(l[2:].split(": ", 1) for l in lines[:3])
        name_it, name_en = meta["name"].split(" | ")
        source = "\n".join(lines[3:]) + "\n"
        if len(source) >= 2048 or len(path.stem) > 18:
            raise SystemExit("%s: troppo grande" % path.name)
        fields = [path.stem, name_it, name_en, meta["it"], meta["en"], source]
        entries.append("    {%s}" % ",\n     ".join(c_string(f) for f in fields))
    pathlib.Path(out_path).write_text(
        '/* Generato da tools/apps2c.py */\n#include "tiglio.h"\n'
        "const StoreApp store_apps[] = {\n%s\n};\nconst int store_count = %d;\n"
        % (",\n".join(entries), len(entries)), encoding="ascii", newline="\n")
    print("App nello store: %d" % len(entries))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
