# Third-party parts

Everything else in this repository is Tiglio OS code under the MIT license.

| Part | Where | Author | License |
|---|---|---|---|
| BearSSL 0.6, TLS library | `third_party/bearssl` | Thomas Pornin, https://bearssl.org | MIT, see `third_party/bearssl/LICENSE.txt` |
| Root certificates, Mozilla set as converted by the curl project | `third_party/cacert.pem` | Mozilla, https://curl.se/docs/caextract.html | MPL 2.0 |

BearSSL's `src` and `inc` folders are unmodified. `third_party/bearssl/compat` is ours.

Certificates expire and get revoked: replace `cacert.pem` with a fresh copy from time to
time. Tiglio does not check revocation.

## Image decoder

| Part | Where | Author | License |
|---|---|---|---|
| stb_image 2.34, PNG/JPEG/GIF and gzip/deflate pages | `third_party/stb` | Sean Barrett and contributors, https://github.com/nothings/stb | public domain (or MIT), text at the end of the file |

Unmodified.

## JavaScript

| Part | Where | Author | License |
|---|---|---|---|
| QuickJS-ng 0.18.0, JavaScript engine | `third_party/quickjs` | Fabrice Bellard, Charlie Gordon, Ben Noordhuis and the QuickJS-ng contributors, https://github.com/quickjs-ng/quickjs | MIT, see `third_party/quickjs/LICENSE` |
| musl 1.2.5 maths functions | `third_party/quickjs/libm` | Rich Felker and the musl contributors, https://musl.libc.org | MIT, see `third_party/quickjs/libm/COPYRIGHT.musl` |

Small changes for Tiglio are marked `TIGLIO_JS` in `cutils.h` and `quickjs.c` (no threads,
no Windows headers, UTC clock, a function that lists a module's imports, and the
`JS_EVAL_FLAG_NO_RESOLVE` flag in `quickjs.h` so modules can be compiled before their
imports have been downloaded), and `libm.h` no longer includes musl's internal headers.
`compat/`, `jslibc.c` and `jschk.asm` are ours (MIT).

## Fonts (third_party/fonts)

- Noto Sans (Regular, Bold), Copyright 2022 The Noto Project Authors, SIL Open Font License 1.1 ([OFL.txt](third_party/fonts/OFL.txt))
- DejaVu Sans Mono, Bitstream Vera license; DejaVu changes are public domain ([LICENSE-DejaVu.txt](third_party/fonts/LICENSE-DejaVu.txt))
- GNU Unifont 16.0.04 (`unifont-16.0.04.hex.gz`, from unifoundry.com), Copyright Roman Czyborra, Paul Hardy and the GNU Unifont contributors, used under the SIL Open Font License 1.1 (Unifont is dual-licensed: GPLv2+ with the GNU Font Embedding Exception, or SIL OFL 1.1) ([LICENSE-Unifont.txt](third_party/fonts/LICENSE-Unifont.txt))

`tools/art2c.py` turns them into the bitmaps built into the system. The icons and the
pointer are drawn by that script and are part of Tiglio OS (MIT).
