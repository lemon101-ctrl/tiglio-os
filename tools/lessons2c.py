"""Mette le lezioni dentro il sistema, dopo aver controllato che ogni
soluzione superi davvero il proprio esercizio (con un piccolo Semi in Python).
Solo libreria standard. SPDX-License-Identifier: MIT"""
import pathlib
import re
import sys
import textwrap

WIDTH = 34          # colonne del testo nell'app
ROWS = 30


def run(source):
    """Esegue un programma Semi che finisce: ritorna (scritte, schermo)."""
    lines = [l.split() for l in source.splitlines()]
    v, out, screen, color = {}, [], [[1] * 96 for _ in range(60)], [2]
    stack, pairs = [], {}
    for i, w in enumerate(lines):
        if w and w[0] in ("if", "repeat"):
            stack.append(i)
        elif w and w[0] == "end":
            j = stack.pop()
            pairs[i], pairs[j] = j, i
    val = lambda t: v.get(t, 0) if t.isalpha() else int(t)

    def rect(x, y, w, h):
        for yy in range(y, min(60, y + h)):
            for xx in range(x, min(96, x + w)):
                screen[yy][xx] = color[0]

    pc, loops, steps = 0, {}, 0
    while pc < len(lines):
        steps += 1
        if steps > 100000:
            raise ValueError("non finisce")
        w, pc = lines[pc], pc + 1
        if not w or w[0].startswith("#"):
            continue
        op = w[0]
        if len(w) > 2 and w[1] == "=":
            a = val(w[2])
            if len(w) > 3:
                b = val(w[4])
                a = {"+": a + b, "-": a - b, "*": a * b, "/": a // b if b else 0, "%": a % b if b else 0}[w[3]]
            v[op] = a
        elif op == "print":
            out.append(" ".join(w[1:]))
        elif op == "show":
            out.append(str(val(w[1])))
        elif op == "color":
            color[0] = val(w[1])
        elif op == "point":
            rect(val(w[1]), val(w[2]), 1, 1)
        elif op == "rect":
            rect(*(val(t) for t in w[1:5]))
        elif op == "number":
            pass
        elif op == "repeat":
            start = pc - 1
            loops[start] = val(w[1])
            if loops[start] <= 0:
                pc = pairs[start] + 1
        elif op == "if":
            a, b = val(w[1]), val(w[3])
            if not {"<": a < b, ">": a > b, "=": a == b, "!=": a != b}[w[2]]:
                pc = pairs[pc - 1] + 1
        elif op == "end":
            start = pairs[pc - 1]
            if lines[start][0] == "repeat":
                loops[start] -= 1
                if loops[start] > 0:
                    pc = start + 1
        else:
            raise ValueError("ordine sconosciuto: " + op)
    return out, screen


def passes(expect, source):
    kind, _, rest = expect.partition(" ")
    if kind == "uses":
        words = source.split()
        return all(w in words for w in rest.split())
    out, screen = run(source)
    if kind == "output":
        return ",".join(out) == rest
    n = [int(t) for t in rest.split()]
    return all(screen[n[i + 1]][n[i]] == n[i + 2] for i in range(0, len(n), 3))


def wrap(text):
    rows = []
    for line in text.split("\n"):
        if line.startswith(" ") or len(line) <= WIDTH:
            rows.append(line)
        else:
            rows += textwrap.wrap(line, WIDTH)
    if len(rows) > ROWS or any(len(r) > WIDTH for r in rows):
        raise ValueError("testo troppo grande: " + max(rows, key=len))
    return "\n".join(rows)


def accents(text):
    """I file delle lezioni sono ASCII: "e'" diventa la lettera accentata."""
    return re.sub(r"(?<!')(?<=[A-Za-z ])([aeiou])'(?![A-Za-z'])", lambda m: dict(zip("aeiou", "\xe0\xe8\xec\xf2\xf9"))[m[1]], text)


def c_string(text):
    return '"%s"' % text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", '\\n"\n     "')


def main(folder, out_path):
    entries = []
    for path in sorted(pathlib.Path(folder).glob("*.txt")):
        head, *parts = path.read_text(encoding="ascii").split("\n== ")
        meta = dict(l.split(":", 1) for l in head.splitlines())
        meta = {k: x.strip() for k, x in meta.items()}
        body = {p.split("\n", 1)[0]: (p.split("\n", 1) + [""])[1].rstrip("\n") for p in parts}
        t_it, t_en = meta["title"].split(" | ")
        expect = meta["expect"]
        try:
            if expect:
                if not passes(expect, body["solution"]):
                    raise ValueError("la soluzione non supera l'esercizio")
                if not expect.startswith("uses") and passes(expect, body["code"]):
                    raise ValueError("l'esercizio e' gia' risolto in partenza")
            entries.append("    {%d, %s}" % (int(meta["level"]), ",\n     ".join(
                c_string(x) for x in (accents(t_it), t_en, wrap(accents(body["it"])), wrap(body["en"]), body["code"], expect))))
        except (ValueError, KeyError, IndexError) as error:
            raise SystemExit("%s: %s" % (path.name, error))
    pathlib.Path(out_path).write_text(
        '/* Generato da tools/lessons2c.py */\n#include "tiglio.h"\n'
        "const Lesson lessons[] = {\n%s\n};\nconst int lesson_count = %d;\n"
        % (",\n".join(entries), len(entries)), encoding="latin-1", newline="\n")
    print("Lezioni e manuale: %d pagine" % len(entries))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
