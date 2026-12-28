# Live x86_64 GDB Walkthrough

This walkthrough verifies the Microsoft x64 calling convention (`RCX` = `ImageHandle`, `RDX` = `SystemTable`) and the byte-level UEFI table offsets in `include/uefi.h` against a live **QEMU Q35 + OVMF** boot (`-m 256M`).

## Why a Hardware Breakpoint (`hbreak`) Is Used
Software breakpoints (`break`) patch RAM with `0xCC` (`INT3`). Because OVMF loads `BOOTX64.EFI` dynamically into memory *after* reset, a software breakpoint placed before boot gets overwritten. A hardware breakpoint (`hbreak`) uses CPU debug registers instead and pauses QEMU on the exact cycle `RIP` enters `efi_main`.

## Reproducing the Capture
1. Reset `build/OVMF_VARS.4m.fd` from `/usr/share/edk2/x64/OVMF_VARS.4m.fd` so NVRAM allocations remain consistent.
2. Start QEMU paused with `-s -S` (GDB stub on TCP `:1234`) and serial redirected to a log file.
3. Attach GDB in batch mode:

```gdb
set pagination off
set confirm off
set architecture i386:x86-64
target remote :1234
hbreak *0x000000000DC26380
continue
info registers rip rcx rdx rsp
x/8cb $rdx
x/8cb *(unsigned long long*)($rdx + 0x60)
x/6i $rip
continue
```

## Captured GDB Output

```text
The target architecture is set to "i386:x86-64".
warning: No executable has been specified and target does not support
determining executable automatically.  Try using the "file" command.
0x000000000000fff0 in ?? ()
Hardware assisted breakpoint 1 at 0xdc26380

Breakpoint 1, 0x000000000dc26380 in ?? ()
rip            0xdc26380           0xdc26380
rcx            0xe5be518           240903448
rdx            0xfcd9018           265130008
rsp            0xfb7c788           0xfb7c788
0xfcd9018:	73 'I'	66 'B'	73 'I'	32 ' '	83 'S'	89 'Y'	83 'S'	84 'T'
0xfb97980:	66 'B'	79 'O'	79 'O'	84 'T'	83 'S'	69 'E'	82 'R'	86 'V'
=> 0xdc26380:	sub    $0xc8,%rsp
   0xdc26387:	mov    %rdx,0xc0(%rsp)
   0xdc2638f:	mov    %rcx,0xb8(%rsp)
   0xdc26397:	cmpq   $0x0,0xc0(%rsp)
   0xdc263a0:	je     0xdc263b1
   0xdc263a2:	mov    0xc0(%rsp),%rax
[Inferior 1 (process 1) exited normally]
```

## Matching COM1 Serial Output (`[INFO]` / `[SUM]`)

```text
[UEFI-DIAG] START
[INFO] Vendor: EDK II
[INFO] FirmwareRevision: 0x0000000000010000
[INFO] efi_main: 0x000000000DC26380 SystemTable: 0x000000000FCD9018
[INFO] StructSize: 40 DescriptorSize: 48 DescriptorVersion: 1
[INFO] MapKey: 0x000000000000088F MapSize: 4752 Entries: 99
[SUM] Entries: 99
[SUM] TotalPages: 3277728 TotalBytes: 13425573888
[SUM] ConventionalPages: 52273 ConventionalMiB: 204
[SUM] ReclaimablePages: 11692 ReclaimableMiB: 45
[SUM] UsableAfterExitPages: 63965 UsableAfterExitMiB: 249
[SUM] OtherPages: 3213763
[UEFI-DIAG] DONE
```

## What Each Inspection Proves
- **`info registers rip rcx rdx rsp`**: `$rip` stopped at `efi_main` and `$rdx` holds the exact `SystemTable` pointer reported over `COM1`.
- **`x/8cb $rdx`**: Reads the 8-byte header signature of `EFI_SYSTEM_TABLE` (`IBI SYST`) directly from firmware RAM.
- **`x/8cb *(unsigned long long*)($rdx + 0x60)`**: Follows offset `0x60` (compile-time checked by `_Static_assert` in `include/uefi.h`) into `EFI_BOOT_SERVICES` (`BOOTSERV`).
- **`x/6i $rip`**: Disassembles the freestanding `x86_64` entry instructions of `efi_main`.
