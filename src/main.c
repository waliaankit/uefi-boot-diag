#include "uefi.h"
#include "serial.h"

static void con_puts(EFI_SYSTEM_TABLE *st, const CHAR16 *msg) {
    if (st != NULL && st->ConOut != NULL && st->ConOut->OutputString != NULL) {
        st->ConOut->OutputString(st->ConOut, (CHAR16 *)msg);
    }
}

static const char *mem_type_name(UINT32 type) {
    static const char *const names[] = {
        "EfiReservedMemoryType",
        "EfiLoaderCode",
        "EfiLoaderData",
        "EfiBootServicesCode",
        "EfiBootServicesData",
        "EfiRuntimeServicesCode",
        "EfiRuntimeServicesData",
        "EfiConventionalMemory",
        "EfiUnusableMemory",
        "EfiACPIReclaimMemory",
        "EfiACPIMemoryNVS",
        "EfiMemoryMappedIO",
        "EfiMemoryMappedIOPortSpace",
        "EfiPalCode",
        "EfiPersistentMemory",
        "EfiUnacceptedMemoryType"
    };

    if (type < (UINT32)(sizeof(names) / sizeof(names[0]))) {
        return names[type];
    }
    return "EfiUnknownMemoryType";
}

static void shutdown_or_halt(EFI_SYSTEM_TABLE *st, EFI_STATUS status) {
    if (st != NULL && st->RuntimeServices != NULL &&
        st->RuntimeServices->ResetSystem != NULL) {
        st->RuntimeServices->ResetSystem(EfiResetShutdown, status, 0, NULL);
    }
    for (;;) {
        __asm__ volatile ("hlt");
    }
}

static EFI_STATUS fetch_memory_map(
    EFI_BOOT_SERVICES      *bs,
    EFI_MEMORY_DESCRIPTOR **out_map,
    UINTN                  *out_map_size,
    UINTN                  *out_map_key,
    UINTN                  *out_desc_size,
    UINT32                 *out_desc_ver
) {
    UINTN map_size = 0;
    UINTN map_key = 0;
    UINTN desc_size = 0;
    UINT32 desc_ver = 0;
    EFI_MEMORY_DESCRIPTOR *map = NULL;
    EFI_STATUS status;

    /* Pass 1: intentionally probe with size 0 to learn required buffer size */
    status = bs->GetMemoryMap(&map_size, NULL, &map_key, &desc_size, &desc_ver);
    if (status != EFI_BUFFER_TOO_SMALL) {
        serial_puts("[ERR] Initial GetMemoryMap probe failed: ");
        serial_write_hex64(status);
        serial_puts("\n");
        return status;
    }

    if (desc_size < sizeof(EFI_MEMORY_DESCRIPTOR)) {
        serial_puts("[ERR] Invalid DescriptorSize: ");
        serial_write_dec(desc_size);
        serial_puts("\n");
        return EFI_INVALID_PARAMETER;
    }

    /* Pass 2: allocate with slack (AllocatePool itself can grow the map) */
    for (UINTN attempt = 0; attempt < 4; attempt++) {
        void *raw_buf = NULL;

        map_size += desc_size * 8;
        status = bs->AllocatePool(EfiLoaderData, map_size, &raw_buf);
        if (EFI_ERROR(status) || raw_buf == NULL) {
            serial_puts("[ERR] AllocatePool failed: ");
            serial_write_hex64(status);
            serial_puts("\n");
            return EFI_ERROR(status) ? status : EFI_OUT_OF_RESOURCES;
        }

        map = (EFI_MEMORY_DESCRIPTOR *)raw_buf;
        status = bs->GetMemoryMap(&map_size, map, &map_key, &desc_size, &desc_ver);
        if (status == EFI_SUCCESS) {
            if (desc_size < sizeof(EFI_MEMORY_DESCRIPTOR)) {
                bs->FreePool(map);
                return EFI_INVALID_PARAMETER;
            }
            *out_map = map;
            *out_map_size = map_size;
            *out_map_key = map_key;
            *out_desc_size = desc_size;
            *out_desc_ver = desc_ver;
            return EFI_SUCCESS;
        }

        bs->FreePool(map);
        map = NULL;
        if (status != EFI_BUFFER_TOO_SMALL) {
            serial_puts("[ERR] GetMemoryMap failed: ");
            serial_write_hex64(status);
            serial_puts("\n");
            return status;
        }
    }

    serial_puts("[ERR] GetMemoryMap failed to converge\n");
    return EFI_BUFFER_TOO_SMALL;
}

EFI_STATUS EFIAPI efi_main(EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable) {
    (void)ImageHandle;

    if (SystemTable == NULL || SystemTable->BootServices == NULL) {
        shutdown_or_halt(SystemTable, EFI_INVALID_PARAMETER);
    }

    if (serial_init() != 0) {
        con_puts(SystemTable, (CHAR16 *)L"[ERR] COM1 UART loopback test failed.\r\n");
        shutdown_or_halt(SystemTable, EFI_OUT_OF_RESOURCES);
    }

    con_puts(SystemTable, (CHAR16 *)L"uefi-boot-diag: running GetMemoryMap()...\r\n");

    serial_puts("[UEFI-DIAG] START\n");
    serial_puts("[INFO] Vendor: ");
    serial_puts_utf16(SystemTable->FirmwareVendor);
    serial_puts("\n");
    serial_puts("[INFO] FirmwareRevision: ");
    serial_write_hex64(SystemTable->FirmwareRevision);
    serial_puts("\n");
    serial_puts("[INFO] efi_main: ");
    serial_write_hex64((UINT64)(UINTN)efi_main);
    serial_puts(" SystemTable: ");
    serial_write_hex64((UINT64)(UINTN)SystemTable);
    serial_puts("\n");

    EFI_MEMORY_DESCRIPTOR *map = NULL;
    UINTN map_size = 0;
    UINTN map_key = 0;
    UINTN desc_size = 0;
    UINT32 desc_ver = 0;

    EFI_STATUS status = fetch_memory_map(
        SystemTable->BootServices,
        &map, &map_size, &map_key, &desc_size, &desc_ver
    );
    if (EFI_ERROR(status)) {
        serial_puts("[UEFI-DIAG] FAIL\n");
        shutdown_or_halt(SystemTable, status);
    }

    UINTN entry_count = map_size / desc_size;
    UINT8 *cursor = (UINT8 *)map;
    UINT64 total_pages = 0;
    UINT64 conventional_pages = 0;
    UINT64 reclaimable_pages = 0;
    UINT64 other_pages = 0;

    serial_puts("[INFO] StructSize: ");
    serial_write_dec(sizeof(EFI_MEMORY_DESCRIPTOR));
    serial_puts(" DescriptorSize: ");
    serial_write_dec(desc_size);
    serial_puts(" DescriptorVersion: ");
    serial_write_dec(desc_ver);
    serial_puts("\n");

    serial_puts("[INFO] MapKey: ");
    serial_write_hex64(map_key);
    serial_puts(" MapSize: ");
    serial_write_dec(map_size);
    serial_puts(" Entries: ");
    serial_write_dec(entry_count);
    serial_puts("\n");

    for (UINTN i = 0; i < entry_count; i++) {
        EFI_MEMORY_DESCRIPTOR *d = (EFI_MEMORY_DESCRIPTOR *)(cursor + (i * desc_size));
        UINT64 bytes = d->NumberOfPages * EFI_PAGE_SIZE;

        serial_puts("[MEM] idx=");
        serial_write_dec(i);
        serial_puts(" type=");
        serial_puts(mem_type_name(d->Type));
        serial_puts(" start=");
        serial_write_hex64(d->PhysicalStart);
        serial_puts(" pages=");
        serial_write_dec(d->NumberOfPages);
        serial_puts(" bytes=");
        serial_write_dec(bytes);
        serial_puts(" attr=");
        serial_write_hex64(d->Attribute);
        serial_puts("\n");

        total_pages += d->NumberOfPages;
        if (d->Type == EfiConventionalMemory) {
            conventional_pages += d->NumberOfPages;
        } else if (d->Type == EfiLoaderCode ||
                   d->Type == EfiLoaderData ||
                   d->Type == EfiBootServicesCode ||
                   d->Type == EfiBootServicesData ||
                   d->Type == EfiACPIReclaimMemory) {
            reclaimable_pages += d->NumberOfPages;
        } else {
            other_pages += d->NumberOfPages;
        }
    }

    UINT64 usable_pages = conventional_pages + reclaimable_pages;

    serial_puts("[SUM] Entries: ");
    serial_write_dec(entry_count);
    serial_puts("\n");
    serial_puts("[SUM] TotalPages: ");
    serial_write_dec(total_pages);
    serial_puts(" TotalBytes: ");
    serial_write_dec(total_pages * EFI_PAGE_SIZE);
    serial_puts("\n");
    serial_puts("[SUM] ConventionalPages: ");
    serial_write_dec(conventional_pages);
    serial_puts(" ConventionalMiB: ");
    serial_write_dec(conventional_pages / 256ULL);
    serial_puts("\n");
    serial_puts("[SUM] ReclaimablePages: ");
    serial_write_dec(reclaimable_pages);
    serial_puts(" ReclaimableMiB: ");
    serial_write_dec(reclaimable_pages / 256ULL);
    serial_puts("\n");
    serial_puts("[SUM] UsableAfterExitPages: ");
    serial_write_dec(usable_pages);
    serial_puts(" UsableAfterExitMiB: ");
    serial_write_dec(usable_pages / 256ULL);
    serial_puts("\n");
    serial_puts("[SUM] OtherPages: ");
    serial_write_dec(other_pages);
    serial_puts("\n");
    serial_puts("[UEFI-DIAG] DONE\n");

    SystemTable->BootServices->FreePool(map);
    shutdown_or_halt(SystemTable, EFI_SUCCESS);
    return EFI_SUCCESS;
}
