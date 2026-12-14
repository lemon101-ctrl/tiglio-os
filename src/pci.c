/* Elenco dei dispositivi PCI: serve a capire che hardware c'e' davvero.
   SPDX-License-Identifier: MIT */
#include "tiglio.h"

PciDevice pci_devices[MAX_PCI];
int pci_count;

static u32 address(const PciDevice *d, int reg)
{
    return 0x80000000u | ((u32)d->bus << 16) | ((u32)d->slot << 11) |
           ((u32)d->function << 8) | (reg & 0xFC);
}

u32 pci_read(const PciDevice *d, int reg)
{
    __outdword(0xCF8, address(d, reg));
    return __indword(0xCFC);
}

void pci_write(const PciDevice *d, int reg, u32 value)
{
    __outdword(0xCF8, address(d, reg));
    __outdword(0xCFC, value);
}

void pci_scan(void)
{
    int bus, slot, function;
    pci_count = 0;
    for (bus = 0; bus < 256; bus++)
        for (slot = 0; slot < 32; slot++)
            for (function = 0; function < 8; function++) {
                PciDevice d;
                u32 id, kind;
                d.bus = (u8)bus;
                d.slot = (u8)slot;
                d.function = (u8)function;
                id = pci_read(&d, 0);
                if ((id & 0xFFFF) == 0xFFFF) {
                    if (function == 0) break;
                    continue;
                }
                kind = pci_read(&d, 8);
                d.vendor = (u16)id;
                d.device = (u16)(id >> 16);
                d.class_id = (u8)(kind >> 24);
                d.subclass = (u8)(kind >> 16);
                if (pci_count < MAX_PCI) pci_devices[pci_count++] = d;
                /* senza il bit "piu' funzioni" c'e' solo la funzione 0 */
                if (function == 0 && !(pci_read(&d, 0x0C) & 0x800000)) break;
            }
}

static const PciDevice *find(u8 class_id, u8 subclass)
{
    int i;
    for (i = 0; i < pci_count; i++)
        if (pci_devices[i].class_id == class_id && pci_devices[i].subclass == subclass)
            return &pci_devices[i];
    return 0;
}

/* Le schede Wi-Fi si presentano come "rete, altro" o "controller senza fili". */
const PciDevice *pci_wifi(void)
{
    const PciDevice *d = find(0x02, 0x80);
    if (!d) d = find(0x0D, 0x20);
    if (!d) d = find(0x0D, 0x21);
    return d;
}

/* Quasi sempre il Bluetooth e' USB: qui si vede solo quello su PCI. */
const PciDevice *pci_bluetooth(void) { return find(0x0D, 0x11); }
