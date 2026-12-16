"""Prepara i file di un aggiornamento automatico per una release su GitHub.

Uso: python tools/make_update.py VERSIONE build/BOOTX64.EFI CARTELLA

Scrive in CARTELLA:
  BOOTX64.EFI        il sistema intero (per chi lo installa a mano)
  BOOTX64.part00..   lo stesso file in pezzi da 640 KB, che Tiglio scarica uno per volta
  update.txt         versione, dimensione e impronte SHA-256 di tutto e di ogni pezzo

Tiglio OS legge update.txt da releases/latest, scarica i pezzi, controlla ogni
impronta e quella del file intero, e solo allora lo prepara per il riavvio.
"""
import hashlib
import sys
from pathlib import Path

PART = 655360

def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    version, efi, out = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
    data = efi.read_bytes()
    if data[:2] != b"MZ":
        sys.exit("non e' un programma UEFI")
    out.mkdir(parents=True, exist_ok=True)
    (out / "BOOTX64.EFI").write_bytes(data)
    parts = [data[i:i + PART] for i in range(0, len(data), PART)]
    lines = [
        "tiglio-update 1",
        f"version {version}",
        f"size {len(data)}",
        f"sha256 {hashlib.sha256(data).hexdigest()}",
        f"parts {len(parts)}",
    ]
    for i, p in enumerate(parts):
        (out / f"BOOTX64.part{i:02d}").write_bytes(p)
        lines.append(f"part{i:02d} {hashlib.sha256(p).hexdigest()}")
    (out / "update.txt").write_text("\n".join(lines) + "\n", encoding="ascii", newline="\n")
    print(f"{len(parts)} pezzi, {len(data)} byte")

if __name__ == "__main__":
    main()
