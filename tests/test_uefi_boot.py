import os
import re
import shutil
import struct
import subprocess
from pathlib import Path

import pytest

ROOT_DIR = Path(__file__).resolve().parent.parent
ESP_DIR = ROOT_DIR / "build" / "esp"
EFI_BIN = ESP_DIR / "EFI" / "BOOT" / "BOOTX64.EFI"

OVMF_CODE = Path(os.environ.get("OVMF_CODE", "/usr/share/edk2/x64/OVMF_CODE.4m.fd"))
OVMF_VARS = Path(os.environ.get("OVMF_VARS", "/usr/share/edk2/x64/OVMF_VARS.4m.fd"))

INFO_RE = re.compile(
    r"\[INFO\] StructSize:\s*(\d+)\s+DescriptorSize:\s*(\d+)\s+DescriptorVersion:\s*(\d+)"
)
MEM_RE = re.compile(
    r"\[MEM\] idx=(\d+) type=(\S+) start=(0x[0-9A-F]+) pages=(\d+) bytes=(\d+) attr=(0x[0-9A-F]+)"
)
SUM_PAIR_RE = {
    "Entries": re.compile(r"\[SUM\] Entries:\s*(\d+)"),
    "TotalPages": re.compile(r"\[SUM\] TotalPages:\s*(\d+)\s+TotalBytes:\s*(\d+)"),
    "Conventional": re.compile(r"\[SUM\] ConventionalPages:\s*(\d+)\s+ConventionalMiB:\s*(\d+)"),
    "Reclaimable": re.compile(r"\[SUM\] ReclaimablePages:\s*(\d+)\s+ReclaimableMiB:\s*(\d+)"),
    "Usable": re.compile(r"\[SUM\] UsableAfterExitPages:\s*(\d+)\s+UsableAfterExitMiB:\s*(\d+)"),
    "OtherPages": re.compile(r"\[SUM\] OtherPages:\s*(\d+)"),
}


def run_qemu(mem_mib: int, vars_copy: Path) -> str:
    shutil.copyfile(OVMF_VARS, vars_copy)
    cmd = [
        "qemu-system-x86_64",
        "-machine", "q35",
        "-m", f"{mem_mib}M",
        "-display", "none",
        "-serial", "stdio",
        "-monitor", "none",
        "-no-reboot",
        "-drive", f"if=pflash,format=raw,readonly=on,file={OVMF_CODE}",
        "-drive", f"if=pflash,format=raw,file={vars_copy}",
        "-drive", f"format=raw,snapshot=on,file=fat:{ESP_DIR}",
    ]
    result = subprocess.run(
        cmd,
        capture_output=True,
        text=True,
        errors="replace",
        timeout=30,
        check=False,
    )
    assert result.returncode == 0, f"QEMU exited {result.returncode}:\n{result.stderr}"
    return result.stdout.replace("\r", "")


def parse_report(output: str) -> dict:
    assert "[UEFI-DIAG] START" in output, f"Missing START marker:\n{output}"
    assert "[UEFI-DIAG] DONE" in output, f"Missing DONE marker:\n{output}"

    info_match = INFO_RE.search(output)
    assert info_match is not None, f"Missing [INFO] descriptor metadata:\n{output}"
    struct_size, desc_size, desc_ver = map(int, info_match.groups())

    entries = []
    for m in MEM_RE.finditer(output):
        entries.append({
            "idx": int(m.group(1)),
            "type": m.group(2),
            "start": int(m.group(3), 16),
            "pages": int(m.group(4)),
            "bytes": int(m.group(5)),
            "attr": int(m.group(6), 16),
        })

    assert entries, "No [MEM] entries parsed from serial output"

    summary = {}
    for key, regex in SUM_PAIR_RE.items():
        match = regex.search(output)
        assert match is not None, f"Missing [SUM] field {key}:\n{output}"
        summary[key] = tuple(int(g) for g in match.groups())

    return {
        "struct_size": struct_size,
        "desc_size": desc_size,
        "desc_ver": desc_ver,
        "entries": entries,
        "summary": summary,
    }


@pytest.fixture(scope="module")
def boot_runs(tmp_path_factory: pytest.TempPathFactory) -> dict[int, dict]:
    assert EFI_BIN.exists(), f"Build first with 'make': missing {EFI_BIN}"
    assert OVMF_CODE.exists(), f"Missing OVMF_CODE: {OVMF_CODE}"
    assert OVMF_VARS.exists(), f"Missing OVMF_VARS: {OVMF_VARS}"

    work = tmp_path_factory.mktemp("ovmf")
    runs = {}
    for mem_mib in (128, 256, 512):
        raw = run_qemu(mem_mib, work / f"OVMF_VARS_{mem_mib}.fd")
        runs[mem_mib] = parse_report(raw)
    return runs


def test_efi_binary_is_pe32plus_x86_64_app() -> None:
    data = EFI_BIN.read_bytes()
    assert data[:2] == b"MZ", "Missing DOS MZ header"

    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    assert data[pe_offset : pe_offset + 4] == b"PE\x00\x00", "Missing PE signature"

    coff_offset = pe_offset + 4
    machine = struct.unpack_from("<H", data, coff_offset)[0]
    assert machine == 0x8664, f"Expected x86_64 (0x8664), got {hex(machine)}"

    opt_offset = coff_offset + 20
    opt_magic = struct.unpack_from("<H", data, opt_offset)[0]
    assert opt_magic == 0x020B, f"Expected PE32+ (0x020B), got {hex(opt_magic)}"

    subsystem = struct.unpack_from("<H", data, opt_offset + 68)[0]
    assert subsystem == 10, f"Expected EFI_APPLICATION (10), got {subsystem}"


@pytest.mark.parametrize("mem_mib", [128, 256, 512])
def test_descriptor_metadata_and_invariants(boot_runs: dict[int, dict], mem_mib: int) -> None:
    report = boot_runs[mem_mib]
    entries = report["entries"]
    summary = report["summary"]

    assert report["struct_size"] == 40
    assert report["desc_size"] >= report["struct_size"]
    assert report["desc_size"] % 8 == 0
    assert report["desc_ver"] >= 1
    assert summary["Entries"][0] == len(entries)

    # Check alignment, page/byte math, and zero overlapping regions
    sorted_entries = sorted(entries, key=lambda e: e["start"])
    prev_end = 0
    for e in sorted_entries:
        assert e["start"] % 4096 == 0, f"Unaligned start {hex(e['start'])}"
        assert e["pages"] > 0, f"Zero-page entry: {e}"
        assert e["bytes"] == e["pages"] * 4096, f"Byte mismatch: {e}"
        assert e["start"] >= prev_end, f"Overlap before {hex(e['start'])} (prev_end={hex(prev_end)})"
        prev_end = e["start"] + e["bytes"]

    # Check key UEFI region categories exist
    types_seen = {e["type"] for e in entries}
    for required in (
        "EfiConventionalMemory",
        "EfiRuntimeServicesCode",
        "EfiRuntimeServicesData",
        "EfiMemoryMappedIO",
    ):
        assert required in types_seen, f"Missing region type {required}"

    # Reconcile totals against raw descriptor list
    total_pages, total_bytes = summary["TotalPages"]
    conv_pages, conv_mib = summary["Conventional"]
    reclaim_pages, reclaim_mib = summary["Reclaimable"]
    usable_pages, usable_mib = summary["Usable"]
    other_pages = summary["OtherPages"][0]

    assert sum(e["pages"] for e in entries) == total_pages
    assert total_bytes == total_pages * 4096
    assert conv_pages + reclaim_pages == usable_pages
    assert usable_pages + other_pages == total_pages
    assert conv_mib == conv_pages // 256
    assert reclaim_mib == reclaim_pages // 256
    assert usable_mib == usable_pages // 256


def test_usable_ram_scales_with_qemu_memory(boot_runs: dict[int, dict]) -> None:
    usable_128 = boot_runs[128]["summary"]["Usable"][1]
    usable_256 = boot_runs[256]["summary"]["Usable"][1]
    usable_512 = boot_runs[512]["summary"]["Usable"][1]

    for target, measured in ((128, usable_128), (256, usable_256), (512, usable_512)):
        assert target - 20 <= measured <= target, f"-m {target}M gave {measured} MiB usable"

    assert usable_128 < usable_256 < usable_512
    assert abs((usable_256 - usable_128) - 128) <= 4
    assert abs((usable_512 - usable_256) - 256) <= 4
