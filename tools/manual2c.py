"""Il manuale di Tiglio Code (docs/manual/en.md e it.md) diventa manual.c.
SPDX-License-Identifier: MIT"""
import pathlib
import sys


def c_bytes(text):
    """Byte per byte: MSVC non accetta stringhe letterali cosi' lunghe."""
    b = list(text.encode("utf-8")) + [0]
    return "{\n" + ",\n".join(",".join(str(v) for v in b[i:i + 40]) for i in range(0, len(b), 40)) + "}"


def main(src, dst):
    folder = pathlib.Path(src)
    parts = []
    for lang in ("en", "it"):
        text = (folder / (lang + ".md")).read_text(encoding="utf-8").replace("\r\n", "\n")
        parts.append("static const char manual_%s[] = %s;\n" % (lang, c_bytes(text)))
    pathlib.Path(dst).write_text(
        "/* Generato da tools/manual2c.py: non modificare, cambia docs/manual. */\n#include \"tiglio.h\"\n"
        + "".join(parts)
        + "const char *const manual_text[2] = {manual_en, manual_it};\n",
        encoding="ascii", newline="\n")
    print("Manuale: %d byte" % sum(len((folder / (l + ".md")).read_bytes()) for l in ("en", "it")))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
