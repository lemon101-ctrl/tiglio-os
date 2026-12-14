# Tiglio OS

A small operating system written from scratch, for learning and for fun.

![Tiglio OS](docs/screenshot.png)

**Status: early prototype (0.8).** It has only been tested in VirtualBox.

*[Leggimi in italiano](README.it.md)*

## What it does

- Own UEFI bootloader and x86-64 kernel. The only third-party part is the HTTPS library (see [credits](THIRD_PARTY.md))
- First-boot setup: language (English or Italian), keyboard, pointer, wallpaper. All changeable later in Settings
- Desktop and taskbar with icons, movable windows
- Terminal, notes, paint, file manager and settings
- Web browser with HTTPS, certificate checks and search (see the limits below)
- Semi, a small language with an interpreter (`run`) and a native x86-64 compiler (`build`) that produces `.tig` programs
- `.tig` programs and user programs run in ring 3 with their own page tables; a faulty one is stopped and the system keeps running
- Preemptive multitasking, up to 8 tasks
- Files saved to a dedicated ATA disk (64 files of 2 KB); a disk with unknown data is left untouched
- Wired networking (Intel 82540EM only): DHCP, ARP, DNS, TCP, `ping`
- No accounts, no telemetry, no data collection

## The browser and its limits

The browser is Tiglio's own code; encryption is done by BearSSL. It shows the text,
headings and links of a page: no CSS, JavaScript, images or forms, one page at a time.
Sites that only work with JavaScript (YouTube, Gmail and the like) do not work. BearSSL
speaks TLS 1.2, so a site that requires TLS 1.3 will not open. A page with a bad
certificate is not opened.

Searches go to [DuckDuckGo](https://duckduckgo.com), which sees what you search under its
own rules. Tiglio itself collects nothing. The browser is young and has had no security
review: do not use it for passwords or payments.

## Make a program

```
edit hello.semi        write the program, then F1 to go back
run hello.semi         interpret it
build hello.semi       compile it to hello.tig
run hello.tig          run the native program
```

```
print Hello
x = 0
repeat 5
  x = x + 1
  show x
  rect x x 4 4
end
```

Variables are `a` to `z`, numbers are integers. Other commands: `if a < 3` ... `end`,
`color 1-6`, `point x y`, `rect x y width height`, `clear`. The Italian words
(`ripeti`, `fine`, `se`, `scrivi`, `mostra`...) work too.

## Run it (Windows)

Requirements: Visual Studio 2022 with C++ tools, Python 3, VirtualBox 7.

```powershell
powershell -ExecutionPolicy Bypass -File .\run.ps1
```

Files are stored in `build\data.vdi`: rebuilding keeps it, deleting it starts over.
`build.ps1` only builds `build\tiglio.img`. Building on Linux and macOS is not supported yet.
Do not boot it on real hardware: there are no USB, SATA AHCI or NVMe drivers yet and it
has never been tried there.

Type `help` in the terminal and `guide` to learn. Keys: F1-F7 open apps, Tab switches,
Esc closes, arrows or PageUp/PageDown scroll the browser.

## More

- [Roadmap](docs/ROADMAP.md)
- [Privacy and law notes](docs/LEGAL.md)

## License

MIT
