# Tiglio OS

A small operating system written from scratch, for learning and for fun.

![Tiglio OS 0.14: Tiglio Code](docs/history/0.14-code.jpg)

**Status: early prototype (0.16).** It has only been tested in VirtualBox.

*[Leggimi in italiano](README.it.md)* · **[What's new (changelog)](CHANGELOG.md)** · **[From 0.1 to today, with screenshots](docs/HISTORY.md)**

![0.1 and 0.14](docs/history/prima-dopo.jpg)

## What it does

- Own UEFI bootloader and x86-64 kernel. Third-party parts: the HTTPS library, the image decoder, the JavaScript engine and the fonts (see [credits](THIRD_PARTY.md))
- First-boot setup: language (English or Italian), keyboard, pointer, wallpaper. All changeable later in Settings
- Desktop and taskbar with icons, movable windows
- Cinematic boot animation with a progress bar that follows the real boot steps
- Apps all named Tiglio X: Tiglio Terminal, Notes, Paint, Files, Settings, Web, Code, Store, Info
- A real file system (TFS2) with folders, long names, files up to 8 MB and copy-on-write saves; one Open/Save dialog for every app
- Automatic updates: new versions are downloaded from GitHub Releases in the background, checked with SHA-256 and installed at the next restart, with a fallback to the old version
- Web browser with HTTPS, certificate checks and search (see the limits below)
- Semi, a small language compiled to native x86-64 `.tig` programs, with keys, timing and its own screen ([reference](docs/SEMI.md))
- Its own graphics engine: anti-aliased text, rounded windows with soft shadows, a dock and drawn icons, all in software
- Tiglio Code, a development environment for Semi and JavaScript: project folders, tabs, syntax colours, completion, live error checking, and a complete manual inside the app
- Tiglio Store: apps downloaded from a [public catalogue](https://github.com/lemon101-ctrl/tiglio-store), with progress, size and SHA-256 check, updates and removal
- A [C kit](docs/SDK.md) to write full colour apps with mouse and keyboard, compiled to `.tig`
- `.tig` programs and user programs run in ring 3 with their own page tables; a faulty one is stopped and the system keeps running
- Preemptive multitasking, up to 8 tasks
- Files saved to a dedicated 512 MB ATA data disk; a disk with unknown data is left untouched
- Wired networking (Intel 82540EM only): DHCP, ARP, DNS, TCP, `ping`
- No accounts, no telemetry, no data collection

## The browser and its limits

![A page in the Tiglio browser](docs/screenshot-web.png)

The browser is Tiglio's own code; encryption is done by BearSSL, PNG, JPEG and GIF
images are decoded by stb_image, and JavaScript runs on QuickJS-ng (with maths from musl).
It shows text, links, images and much of a page's style, in up to 4 tabs, and it fills
and sends forms and keeps cookies in memory until the computer is switched off.

Page scripts run with a DOM (`document`, elements, events, timers, `localStorage`
in memory), `fetch` and `XMLHttpRequest`, modules (`type="module"`, `import()` and import
maps), `WebSocket` (also over TLS), `Worker`, `MessageChannel` and `BroadcastChannel`, a 2D
canvas with gradients, patterns, clipping, blend modes, transformed images and PNG export,
`TextEncoder`, `Blob`, `FormData`, `URL` and `crypto.getRandomValues`: simple sites and
libraries like jQuery and Preact work. Requests go one at a time, and a script only gets
cookies from its own site. Text is UTF-8 and shows every alphabet: Latin, Greek and Cyrillic
come from Noto, everything else (Chinese, Japanese, Korean, Arabic, Hebrew, Hindi, Thai and
more) from GNU Unifont; Arabic letters are joined, right-to-left lines are reversed, and
Chinese and Japanese lines wrap between characters. Not yet there: SVG, WebP, shared
workers and emoji (characters past U+FFFF show as a box).
Since 0.16 pages arrive compressed and are laid out with absolute and relative positioning; scripts that the
page adds itself also run, and custom elements, Shadow DOM, `Intl` and the full range of CSS selectors work. Wikipedia,
DuckDuckGo, GitHub, Amazon and news sites open.
Big web apps (YouTube, Reddit, Twitch, Gmail, Google search) still do not work, and sites behind a browser
check such as Cloudflare's will not open. In the terminal, `js CODE` runs JavaScript,
`jsp CODE` runs it inside the open page and `jslog` shows the pages' console. It speaks TLS 1.2, so a site that requires TLS 1.3 will
not open. A page with a bad certificate is not opened. Images load one at a time.

Searches go to [DuckDuckGo](https://duckduckgo.com), which sees what you search under its
own rules. Tiglio itself collects nothing. The browser is young and has had no security
review: do not use it for passwords or payments.

## Make a program

```
edit hello.semi        write the program, then F1 to go back
run hello.semi         compile and run it
build hello.semi       keep it as hello.tig
```

```
x = 40
forever
  key k
  if k = 'a'
    x = x - 2
  end
  if k = 'd'
    x = x + 2
  end
  clear
  rect x 50 16 4
  wait 3
end
```

The whole language is explained in the [Tiglio Code manual](docs/manual/en.md) (also inside the app, F12).

## The Store

The system reads the catalogue from [tiglio-store](https://github.com/lemon101-ctrl/tiglio-store)
over HTTPS and downloads an app when you ask for it. Only the maintainer can publish
([how](docs/SDK.md#publishing)). GitHub sees the IP address of who downloads. The files are
checked against the SHA-256 written in the catalogue; they are not signed with a separate key.

## Updates

Every release on GitHub carries `update.txt`, the system in 640 KB pieces and their SHA-256
hashes (made by `tools/make_update.py`). Tiglio reads `update.txt` from the latest release half a
minute after start-up and then every 6 hours, downloads the pieces in the background, checks every
hash and the hash of the whole file, and writes it to the data disk. At the next restart the boot
loader checks the hash once more and starts the new version; if it fails to start three times, the
old one stays. Nothing is sent except the downloads themselves (GitHub sees the IP address).
Turn it off in Settings › System.

## Run it (Windows)

Requirements: Visual Studio 2022 with C++ tools, Python 3 with Pillow, VirtualBox 7.

```powershell
powershell -ExecutionPolicy Bypass -File .\run.ps1
```

Files are stored in `build\data.vdi` (512 MB; an older 8 MB disk is enlarged automatically and keeps its files): rebuilding keeps it, deleting it starts over.
`build.ps1` only builds `build\tiglio.img`. Building on Linux and macOS is not supported yet.
Do not boot it on real hardware: there are no USB, SATA AHCI or NVMe drivers yet and it
has never been tried there.

Type `help` in the terminal; open Tiglio Code and press F12 for the manual. Keys: F1-F7 open apps, F8 next browser tab, Tab switches,
Esc closes, arrows or PageUp/PageDown scroll the browser.

## More

- [Changelog](CHANGELOG.md) and [history with screenshots](docs/HISTORY.md)
- [Roadmap](docs/ROADMAP.md)
- [Privacy and law notes](docs/LEGAL.md)

## License

MIT
