# Tiglio OS

A tiny operating system written from scratch, for learning and for fun.
*Un piccolo sistema operativo scritto da zero, per imparare e divertirsi.*

![Tiglio OS](docs/screenshot.png)

**Status: early prototype (0.1).** It runs in a virtual machine.

## What it does

- Own UEFI bootloader and x86-64 kernel, with no third-party code
- Interrupts, timer, PS/2 keyboard and mouse
- Desktop with movable windows and a taskbar
- Terminal, notes and paint apps
- In-memory file system (files are lost on shutdown)
- No network, no accounts, no data collection

## Run it (Windows)

Requirements: Visual Studio 2022 with C++ tools, Python 3, VirtualBox 7.

```powershell
powershell -ExecutionPolicy Bypass -File .\run.ps1
```

`build.ps1` only builds `build\tiglio.img`. Building on Linux and macOS is not supported yet.
Do not boot it on real hardware: it has only been tested in VirtualBox.

Type `help` in the terminal. Keys: F1-F4 open apps, Tab switches, Esc closes.
The keyboard layout is US for now.

## Roadmap

1. Persistent disk file system
2. Memory allocator and multitasking
3. User programs isolated from the kernel
4. Italian keyboard layout, Linux and macOS builds
5. A small programming language to write apps inside Tiglio

## License

MIT
