# uefi-boot-diag

![CI](https://github.com/waliaankit/uefi-boot-diag/actions/workflows/ci.yml/badge.svg)

A freestanding **64-bit UEFI (`x86_64`)** boot diagnostics utility built with `clang` and `lld-link` (no EDK2 checkout required), booted on **QEMU Q35 + OVMF**, inspected via **GDB hardware breakpoints**, and verified with automated headless **`pytest`** checks across multiple RAM sizes.

## What It Demonstrates
- **Minimal UEFI 2.10 ABI Header (`include/uefi.h`):** Hand-written `EFI_SYSTEM_TABLE`, `EFI_BOOT_SERVICES`, `EFI_RUNTIME_SERVICES`, and `EFI_MEMORY_DESCRIPTOR` definitions locked with 11 compile-time `_Static_assert` offset checks (`ms_abi`).
- **Bare-Metal COM1 Serial Driver (`src/serial.c`):** Direct `16550A` UART polling driver on I/O port `0x3F8` (115200 8N1) with loopback self-test (`0xAE`), UTF-16LE conversion, and bounded transmit polling.
- **Two-Pass `GetMemoryMap()` Parsing (`src/main.c`):** Handles dynamic map growth during `AllocatePool()`, steps strictly by firmware-reported `DescriptorSize` rather than `sizeof()`, prints runtime `efi_main`/`SystemTable` addresses, and shuts down cleanly via `ResetSystem(EfiResetShutdown)`.
- **Automated Verification (`tests/test_uefi_boot.py`):** Parses raw `PE32+` headers (`MZ`, `PE`, `0x8664`, `0x020B`, subsystem `10`), boots QEMU headless at `-m 128M`, `-m 256M`, and `-m 512M`, checks 4 KiB alignment, zero overlaps, summary reconciliation, and RAM scaling.
- **Hardware-Level Debugging (`docs/gdb_walkthrough.md`):** Live GDB register inspection (`RIP`, `RCX`, `RDX`, `RSP`) and memory signature verification (`IBI SYST`, `BOOTSERV`).

## Sample Output (`QEMU Q35 + OVMF, -m 256M`)

| Metric | Observed Value |
| :--- | :--- |
| Firmware Vendor / Revision | `EDK II` (`0x0000000000010000`) |
| `StructSize` vs. `DescriptorSize` | `40` bytes vs. `48` bytes (`DescriptorVersion: 1`) |
| Memory Map Entries | `99` (`MapSize: 4752` bytes) |
| Conventional RAM | `52273` pages (`204` MiB) |
| Reclaimable (Loader / Boot Services / ACPI Reclaim) | `11692` pages (`45` MiB) |
| Usable After `ExitBootServices` | `63965` pages (`249` MiB) |
| Total Address-Space Span (incl. PCIe ECAM & MMIO) | `3277728` pages (`13425573888` bytes) |

## Repository Structure

```text
uefi-boot-diag/
├── include/
│   ├── uefi.h               # Minimal UEFI 2.10 x86_64 types & _Static_assert checks
│   └── serial.h             # COM1 UART driver interface
├── src/
│   ├── serial.c             # Freestanding 16550A COM1 (0x3F8) driver
│   └── main.c               # efi_main(), GetMemoryMap(), summary & shutdown
├── tests/
│   └── test_uefi_boot.py    # PE32+ header & headless QEMU pytest suite
├── docs/
│   └── gdb_walkthrough.md   # Captured x86_64 GDB registers & signatures
├── .github/workflows/
│   └── ci.yml               # Automated Ubuntu CI build + QEMU tests
└── Makefile                 # all, run, debug, test, clean
```

## Build, Run & Test

```bash
# Build BOOTX64.EFI with strict -Wall -Wextra -Werror
make clean && make

# Boot headless on OVMF (-m 256M) and stream COM1 output
make run

# Run PE32+ check and headless QEMU tests across 128M / 256M / 512M
make test
```

*(Requires `clang`, `lld`, `qemu-system-x86`, `edk2-ovmf` / `ovmf`, `make`, and `pytest`. Override firmware paths with `OVMF_CODE` and `OVMF_VARS` environment variables if installed outside `/usr/share/edk2/x64/`.)*

## Live Debugging
See [`docs/gdb_walkthrough.md`](docs/gdb_walkthrough.md) for the exact `hbreak` procedure, register values, `IBI SYST` / `BOOTSERV` signature checks, and disassembly captured from QEMU.

## Verified Results

All **5/5 tests pass** (`9.65s` on Arch Linux / WSL 2, plus GitHub Actions CI on Ubuntu):

- **PE32+ binary validation:** `BOOTX64.EFI` passes raw header checks (`MZ`, `PE\0\0`, `x86_64` `0x8664`, `PE32+` `0x020B`, subsystem `10` / `EFI_APPLICATION`).
- **Descriptor layout & invariants (`128M`, `256M`, `512M`):** Handles OVMF's runtime stride (`StructSize: 40` vs. `DescriptorSize: 48`, `MapSize: 4752`, `99` entries on `-m 256M`) with 4 KiB page alignment, zero overlaps, and exact page-to-byte reconciliation.
- **Memory-map scaling:** Reports `204 MiB` conventional (`52273` pages) + `45 MiB` reclaimable (`11692` pages) = **`249 MiB` usable** on `-m 256M` (out of `3277728` total address-space pages including PCIe ECAM & MMIO), and scales predictably across `-m 128M` / `256M` / `512M`.
- **Live GDB hardware breakpoint:** Halted at `efi_main` (`0x000000000DC26380`), verified `RDX` matches `SystemTable` (`0x000000000FCD9018` -> `IBI SYST`), and verified offset `+0x60` points to `BootServices` (`0xFB97980` -> `BOOTSERV`).

## Planned Next Steps

- `ExitBootServices()` handoff with a `MapKey` retry loop for map changes between query and exit
- ACPI `RSDP` / `XSDT` discovery via `EFI_SYSTEM_TABLE->ConfigurationTable`
- Hardware USB FAT32 boot test with UEFI `ConOut` fallback when `COM1` is unavailable
- Automated `make gdb-dump` batch target to verify `IBI SYST` / `BOOTSERV` signatures in one command

## License
This project is released under the [MIT License](LICENSE).
