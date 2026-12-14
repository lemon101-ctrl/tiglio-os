"""Trasforma i certificati radice (PEM) nelle "trust anchor" di BearSSL.
Solo libreria standard. SPDX-License-Identifier: MIT"""
import base64
import re
import sys

RSA = bytes.fromhex("2a864886f70d010101")
EC = bytes.fromhex("2a8648ce3d0201")
CURVES = {bytes.fromhex("2a8648ce3d030107"): 23,    # secp256r1
          bytes.fromhex("2b81040022"): 24,          # secp384r1
          bytes.fromhex("2b81040023"): 25}          # secp521r1


def item(data, pos):
    """Elemento DER: (tipo, inizio contenuto, fine)."""
    tag = data[pos]
    length = data[pos + 1]
    start = pos + 2
    if length & 0x80:
        n = length & 0x7F
        length = int.from_bytes(data[start:start + n], "big")
        start += n
    return tag, start, start + length


def children(data, start, end):
    while start < end:
        tag, body, stop = item(data, start)
        yield tag, start, body, stop
        start = stop


def anchor(der):
    _, body, _ = item(der, 0)
    _, tbs, tbs_end = item(der, body)
    fields = list(children(der, tbs, tbs_end))
    if fields[0][0] == 0xA0:                        # versione
        fields = fields[1:]
    subject = fields[4]
    spki = list(children(der, fields[5][2], fields[5][3]))
    algorithm = list(children(der, spki[0][2], spki[0][3]))
    oid = der[algorithm[0][2]:algorithm[0][3]]
    key = der[spki[1][2] + 1:spki[1][3]]            # salta i bit inutilizzati
    dn = der[subject[1]:subject[3]]
    if oid == RSA:
        _, body, end = item(key, 0)
        n, e = [key[c[2]:c[3]].lstrip(b"\0") for c in children(key, body, end)]
        return dn, ("rsa", n, e)
    if oid == EC:
        curve = CURVES.get(der[algorithm[1][2]:algorithm[1][3]])
        if curve:
            return dn, ("ec", curve, key)
    return None


def array(name, data):
    return "static unsigned char %s[] = {%s};\n" % (name, ",".join(str(b) for b in data))


def main(pem_path, out_path):
    with open(pem_path, encoding="utf-8") as f:
        blocks = re.findall(r"-----BEGIN CERTIFICATE-----(.*?)-----END CERTIFICATE-----", f.read(), re.S)
    out = ['/* Generato da tools/ca2c.py: certificati radice di Mozilla. */\n#include "bearssl.h"\n']
    entries = []
    for block in blocks:
        parsed = anchor(base64.b64decode("".join(block.split())))
        if not parsed:
            continue
        dn, key = parsed
        i = len(entries)
        out.append(array("dn%d" % i, dn))
        if key[0] == "rsa":
            out.append(array("n%d" % i, key[1]) + array("e%d" % i, key[2]))
            pkey = "{BR_KEYTYPE_RSA, {.rsa = {n%d, %d, e%d, %d}}}" % (i, len(key[1]), i, len(key[2]))
        else:
            out.append(array("q%d" % i, key[2]))
            pkey = "{BR_KEYTYPE_EC, {.ec = {%d, q%d, %d}}}" % (key[1], i, len(key[2]))
        entries.append("    {{dn%d, %d}, BR_X509_TA_CA, %s}" % (i, len(dn), pkey))
    if not entries:
        raise SystemExit("nessun certificato trovato")
    out.append("const br_x509_trust_anchor trust_anchors[] = {\n%s\n};\n" % ",\n".join(entries))
    out.append("const unsigned trust_anchor_count = %d;\n" % len(entries))
    with open(out_path, "w", encoding="ascii", newline="\n") as f:
        f.write("".join(out))
    print("Certificati radice: %d su %d" % (len(entries), len(blocks)))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2])
