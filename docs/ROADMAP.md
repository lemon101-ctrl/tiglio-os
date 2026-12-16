# Tiglio OS roadmap

Fixed rules: no accounts, no telemetry, no server of ours collecting data, nothing paid.
Third-party code is kept to what cannot be written safely by us (today: TLS and image decoding). Anything reused in the future is named and
credited, never presented as ours.

## Steps

| # | Step | State |
|---|---|---|
| 1 | Network card, ARP, IPv4, DHCP, ping | done |
| 2 | UDP, DNS, TCP, HTTP | done |
| 3 | Browser with search, tabs, images and basic style | done |
| 4 | `.tig` format, Semi compiler and C kit | done |
| 5 | TLS (done, with BearSSL) and signature checks for downloads | half done |
| 6 | Tiglio Store: install, remove, reinstall | done, with online catalogue |
| 7 | Tiglio Code: a development environment with completion and a full manual (lessons removed in 0.14) | done |
| 8 | Real hardware: USB keyboard and mouse, AHCI/NVMe, installer | to do |

## Modern websites

Most sites need HTTPS, CSS and JavaScript. Writing a full engine from scratch is years of
work for a team. HTTPS works now; the next realistic step is to port an
existing open-source engine (NetSurf is a candidate) under our own interface, credited as
what it is. Heavy web apps will still not work.

## Converting existing apps to `.tig`

Semi and C (with the [kit](SDK.md)) compile to `.tig`. There is no tool that turns any app into a `.tig`
without changes. The planned route:

1. More of the C standard library, then C++.
2. Later, a subset of Python for small programs.

An app written for Windows or a phone will always need its screen and input part adapted.

## Wi-Fi and Bluetooth

The system detects the chips but has no drivers. Each chip needs its own driver and
usually a firmware file from its maker. The first target is the chip of a real test PC.

## Store

- The catalogue is a separate GitHub repository that only the maintainers can change.
- The system downloads over HTTPS and checks size and SHA-256. A separate signature is still to do.
- Only free apps. It starts with the project's own apps; see [LEGAL.md](LEGAL.md) for
  why submissions from others wait.
- "TIGLIO" is the author name only for apps written by the project.
- The store cannot be removed; other apps can, and can be installed again.
