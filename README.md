# Tiglio OS

A tiny operating system written from scratch, for learning and for fun.
*Un piccolo sistema operativo scritto da zero, per imparare e divertirsi.*

![Tiglio OS](docs/screenshot.png)

**Status: early prototype (0.7).** It runs in a virtual machine.

## What it does

- Own UEFI bootloader and x86-64 kernel, with no third-party code
- Interrupts, timer, PS/2 keyboard and mouse
- Desktop and taskbar with icons, movable windows
- File manager (open, run, copy, paste, delete), Settings, Ctrl+C/X/V in the editor
- Terminal, notes and paint apps
- File system saved to a dedicated ATA data disk, surviving power-off
- A disk that contains unknown data is left untouched (files stay in RAM)
- Kernel memory allocator (`mem`, `memtest`)
- Preemptive round-robin multitasking, up to 8 tasks (`primes`, `ps`, `kill N`)
- User programs run in ring 3 with their own page tables; a faulty one is stopped and the system keeps running (`exec ciao|crash|priv|spia`). Kernel tasks still share memory
- Semi, a tiny built-in language to draw and print (`run scala.semi`), editable with `edit FILE`
- Italian and US keyboard layouts (`layout it|us`), built-in guide (`guida`)
- Wired networking (Intel 82540EM only): DHCP, ARP, DNS, `ping`
- Detects Wi-Fi and PCI Bluetooth chips; no drivers for them yet
- No accounts, no telemetry, no data collection

## Run it (Windows)

Requirements: Visual Studio 2022 with C++ tools, Python 3, VirtualBox 7.

```powershell
powershell -ExecutionPolicy Bypass -File .\run.ps1
```

Files are stored in `build\data.vdi`: rebuilding keeps it, deleting it starts over. Limits: 16 files of 2 KB; drawings are not saved yet.

`build.ps1` only builds `build\tiglio.img`. Building on Linux and macOS is not supported yet.
Do not boot it on real hardware: it has only been tested in VirtualBox.

Type `help` in the terminal. Keys: F1-F4 open apps, Tab switches, Esc closes.
The keyboard layout is Italian by default.

## Roadmap

1. Load programs from disk
2. Linux and macOS builds
3. More Semi: mouse input, animation, saving drawings

## License

MIT

See [the roadmap](docs/ROADMAP.md) and [the legal notes, in Italian](docs/LEGALE.md).
