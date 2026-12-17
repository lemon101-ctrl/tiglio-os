# Tiglio OS changelog

[Italiano](CHANGELOG.it.md) · [History with screenshots](docs/HISTORY.md)

Every version since the first one, newest first.

## 0.16 — December 17, 2026

**Tiglio Web: a much more complete browser.** It is still far from Chrome: big web apps such as Reddit, Twitch and YouTube don't finish starting. But many more sites now open and look right.

**Finding and downloading sites**
- New name resolver: it keeps each answer for as long as the site allows, tries the network's own server and then 1.1.1.1 and 8.8.8.8, retries every 0.7 seconds and remembers names that don't exist.
- Pages arrive compressed (gzip or deflate), so there are 3 to 5 times fewer bytes to download.
- A larger TCP window: up to 256 KB can be on the way at once.
- A download ends as soon as the whole answer has arrived. Before, the browser waited for 30 seconds of silence after many files.
- If the network cuts a page short, the part that arrived is still shown.
- Pages can be up to 12 MB (before: 768 KB). Scripts can use up to 384 MB of memory, and the virtual machine now gets 1 GB.

**Page layout**
- `position: absolute` and `relative` with `top`, `right`, `bottom`, `left` and `inset`. Before, positioned elements were simply hidden.
- Large backgrounds and overlays stay behind the text.
- Text meant only for screen readers stays hidden.
- Rules such as `:not(:focus)` now apply.
- On slow sites the page appears while the last stylesheets are still arriving.

**JavaScript and DOM**
- Scripts added by the page itself now run: classic scripts and modules, including `blob:` and `data:` addresses.
- Custom elements and Shadow DOM.
- A complete selector engine: `:has`, `:is`, `:where`, `:not` with lists, the `nth-` selectors and every attribute operator.
- `Intl` for numbers, dates, plurals, relative times, lists and sorting.
- `history.pushState` and `replaceState`.
- Forms sent with POST, `requestSubmit` and `form.elements`.
- `TreeWalker` and `NodeFilter`.
- `IntersectionObserver` with sizes.
- `<script>`, `<style>` and `<iframe>` are part of the page's DOM, as in other browsers.
- Also new: `Window`, `CDATASection`, `document.createEvent` with the old `init…Event` methods, about 50 `HTML…Element` classes and `performance.timing`.

**Tested in this version:** Wikipedia, DuckDuckGo, Hacker News, GitHub, Amazon, la Repubblica and example.com work. Google shows its consent page. Reddit passes its JavaScript check but its page stays empty. Twitch and YouTube don't finish starting.

## 0.15 — December 16, 2026

Fixes for the automatic updates, found by testing a real update from GitHub.
- Long download addresses now work: GitHub sends release files to signed links of about 900 characters, and 0.14 accepted only 640. **0.14 cannot update itself: download 0.15 by hand once**, from then on updates are automatic.
- An installed update stays in use at every restart, not only the first one. The boot loader counts the attempts and the system clears them at every good start, so three failed starts in a row still bring back the previous version.

## 0.14 — December 16, 2026

**Automatic updates**
- Tiglio checks for a new version by itself (half a minute after start-up, then every 6 hours) by reading `update.txt` from the latest GitHub release.
- It downloads the system in the background in 640 KB pieces and checks the SHA-256 of every piece and of the whole file. The top bar shows the percentage.
- At the next restart the boot loader checks the hash again and starts the new version. If it fails to start three times, the old one stays.
- Settings › System: "Automatic updates" (on/off) and "Check now". No data is sent: only public files are downloaded.

**Cinematic boot**
- New start-up screen: the linden leaf lights up in the dark, the letters of TIGLIO appear one by one, and the bar follows the real boot steps (memory, disk, network, audio…).
- "Goodbye" or "Restarting…" when shutting down.
- New logo: a linden leaf with its veins.

**A real file system with folders**
- TFS2: 1024 files, nested folders, names up to 95 characters, files up to 8 MB, modification date. Every save writes the new data first and the table last (copy-on-write), so an interruption doesn't damage anything.
- Ready-made folders: Documents, Pictures, Music, Projects, Downloads, System (Documenti, Immagini, Musica, Progetti, Download, Sistema).
- The data disk grows from 8 to 512 MB. Old disks are enlarged automatically and their files move into the right folders.
- New terminal commands: `ls DIR`, `mkdir`, `mv`, `cp`, `open PATH`.

**Tiglio-named apps with a new interface**
- Every system app is now called Tiglio X: Tiglio Terminal, Tiglio Notes, Tiglio Paint, Tiglio Files, Tiglio Settings, Tiglio Web, Tiglio Code, Tiglio Store, Tiglio Info.
- One Open/Save dialog shared by all the apps, with places, folders and file name.
- **Tiglio Files**: sidebar, breadcrumbs, search, columns (name, type, size, modified), open, rename, copy, cut, paste, delete, new folder, disk usage.
- **Tiglio Notes**: New, Open, Save, Save as; selection, undo, line numbers and word count; autosave.
- **Tiglio Paint**: pencil, brush, eraser, line, rectangle, ellipse and fill; 16 colours, 4 sizes, undo; saves and opens images.
- **Tiglio Info**: logo, version, memory, display, disk and network.
- New top bar and dock; loading bars with a gradient and an animated shine.

**Tiglio Code, a development environment**
- The lessons in levels are gone. Tiglio Code is now an IDE like the real ones: project folders, tabs, syntax colours, completion (Ctrl+Space), errors underlined while you type, a Problems panel, program output and a 96×60 screen.
- It works with Semi and JavaScript. F9 runs, Ctrl+S saves, and files also save by themselves.
- Auto-indent, `fine` dedents to the right level by itself, Backspace removes one indent level.
- A complete manual inside the app (F12), in Italian and English: 15 chapters on the language, errors, compilation and JavaScript, plus a quick reference.

**Browser (between 0.13 and 0.14)**
- JavaScript with QuickJS-ng, cookies and forms, fetch, XMLHttpRequest, JS modules, 2D canvas, WebSocket and Workers.
- Pages adapt to every site and every window size: grid areas, media queries, attribute selectors, CSS variables, serif and italic fonts.
- Fonts for every alphabet.

## 0.13 — December 16, 2026
- HD Audio driver with DMA, volume, test sound and notification sounds.
- New app calls: audio, clipboard, songs and notifications.
- Code app: syntax colours, Tab suggestions, auto-indent, help on commands.
- Store: arrow-key navigation; Tiglio Music featured.

## 0.12 — December 15, 2026
- Windows with minimize, full screen and close; double-click on the title, F11 and F10.
- Notifications with a bell, history and Do Not Disturb.
- Tiglio menu: lock screen, restart, shut down.
- Tiglio Defender: signatures, suspicious behaviour, damaged .tig files, real-time protection and full scan.
- `get` command (also `curl` and `wget`) to download files.
- x86-64 .exe to .tig converter with the basic Windows functions.
- New Settings with sections, dark theme, accent colour, 12/24-hour clock and keyboard.

## 0.11 — December 15, 2026
- Online Store: apps download from GitHub and their hash is checked.
- Kit for writing apps in C, and large programs.
- Browser with a real layout engine (CSS cascade, flex, grid, tables, floats), images and styles, file downloads and a real progress bar.

## 0.10 — December 14, 2026
- Redesigned interface: anti-aliased graphics, dock, shadowed windows, welcome screen.
- Code app with lessons in levels (replaced by the IDE in 0.14).
- New Store and browser.

## 0.9 — December 14, 2026
- Browser tabs.
- Tiglio Store with 12 apps.
- Keyboard and timing for .tig programs.

## 0.8 — December 14, 2026
- Browser with search and HTTPS (BearSSL), highlighted headings and clickable links.
- .tig compiler.
- Guided first start, English and Italian.

## 0.7 — December 14, 2026
- Wired networking (Intel e1000), PCI device detection, `ping`.
- Legal notes.

## 0.6 — December 14, 2026
- Desktop icons, file manager, settings, roadmap.

## 0.5 — December 14, 2026
- Semi language, file editor, Italian keyboard and in-OS guide.

## 0.4 — December 14, 2026
- User programs run in ring 3 with their own page tables.

## 0.3 — December 14, 2026
- Kernel memory allocator and preemptive multitasking.

## 0.2 — December 14, 2026
- Files are saved to an ATA data disk and survive a restart.

## 0.1 — December 14, 2026
- First bootable prototype: UEFI, x86-64, graphical screen, terminal, Notes, Paint, Info.
