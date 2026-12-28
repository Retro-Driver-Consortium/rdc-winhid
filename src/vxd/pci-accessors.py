# SPDX-License-Identifier: GPL-2.0-or-later
"""Stage the accessor portions of the pinned PCI source for RDCHID."""
import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    source = args.source.read_text(encoding="ascii")

    # The pinned file puts the BAR relocation implementation between these
    # accessors. Neither its relocation entry point nor pci_bar_mem is used by SMBus.
    before, start, rest = source.partition("/* ---- 64-bit BARs above 4G:")
    _, end, after = rest.partition("u32 pci_bar_io(struct pcidev *p, int bar)")
    if not start or not end or "pci_relocate_all(" not in rest:
        parser.error("PCI relocation boundaries changed at the platform pin")
    source = before + end + after
    # The staged platform accessors use RDCHID's levels too. Check the
    # pinned call shapes so a changed message cannot silently escape.
    calls = (
        ('kprintf("pci: no PCI configuration mechanism #1\\n")', "NORMAL"),
        ('kprintf("pci %02x:%02x.%u: power state D%u -> D0\\n", '
         'p->bus, p->dev, p->fn, csr & 3)', "DIAG"),
    )
    for call, level in calls:
        if source.count(call) != 1:
            parser.error("PCI log call changed at the platform pin")
        source = source.replace(call, f"HID_LOG(RDCH_LEVEL_{level}, (HID_LOG_BUFFER {call[8:]})")
    args.output.write_text('#include "hidtrace.h"\n' + source,
                           encoding="ascii", newline="\r\n")


if __name__ == "__main__":
    main()
