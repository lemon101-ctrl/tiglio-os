# Tiglio OS roadmap

Fixed rules: no accounts, no telemetry, no server of ours collecting data, nothing paid.
Third-party code is kept to what cannot be written safely by us (today: TLS). Anything reused in the future is named and
credited, never presented as ours.

## Steps

| # | Step | State |
|---|---|---|
| 1 | Network card, ARP, IPv4, DHCP, ping | done |
| 2 | UDP, DNS, TCP, HTTP | done |
| 3 | Text browser with search and tabs | done |
| 4 | `.tig` format and Semi compiler | done |
| 5 | TLS (done, with BearSSL) and signature checks for downloads | half done |
| 6 | Tiglio Store: install, remove, reinstall | done for built-in apps; online catalogue to do |
| 7 | Coding app with lessons and levels | to do |
| 8 | Real hardware: USB keyboard and mouse, AHCI/NVMe, installer | to do |

## Modern websites

Most sites need HTTPS, CSS and JavaScript. Writing a full engine from scratch is years of
work for a team. HTTPS works now; the next realistic step is to port an
existing open-source engine (NetSurf is a candidate) under our own interface, credited as
what it is. Heavy web apps will still not work.

## Converting existing apps to `.tig`

Today only Semi compiles to `.tig`. There is no tool that turns any app into a `.tig`
without changes. The planned route:

1. A translator from WebAssembly to `.tig`, so that C, C++ and Rust programs can be
   recompiled. They would still have to use Tiglio's own calls for screen and input, so
   an app written for Windows or a phone needs that part adapted.
2. Later, a subset of Python for small programs.

## Wi-Fi and Bluetooth

The system detects the chips but has no drivers. Each chip needs its own driver and
usually a firmware file from its maker. The first target is the chip of a real test PC.

## Store

- The catalogue is a separate GitHub repository that only the maintainers can change.
- The system downloads it over HTTPS and checks a signature before installing.
- Only free apps. It starts with the project's own apps; see [LEGAL.md](LEGAL.md) for
  why submissions from others wait.
- "TIGLIO" is the author name only for apps written by the project.
- The store cannot be removed; other apps can, and can be installed again.
