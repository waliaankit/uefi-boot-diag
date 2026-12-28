#ifndef UEFI_H
#define UEFI_H

/* ------------------------------------------------------------------ */
/* 1. Fixed-width types & ABI                                         */
/* ------------------------------------------------------------------ */
typedef unsigned char       UINT8;
typedef unsigned short      UINT16;
typedef unsigned int        UINT32;
typedef unsigned long long  UINT64;
typedef long long           INTN;
typedef unsigned long long  UINTN;
typedef unsigned char       BOOLEAN;
typedef unsigned short      CHAR16;   /* UEFI uses UTF-16LE strings   */

typedef UINTN               EFI_STATUS;
typedef void               *EFI_HANDLE;
typedef UINT64              EFI_PHYSICAL_ADDRESS;
typedef UINT64              EFI_VIRTUAL_ADDRESS;

#ifndef NULL
#define NULL ((void *)0)
#endif

/* UEFI x86_64 uses Microsoft x64 calling convention (RCX, RDX, R8, R9) */
#define EFIAPI __attribute__((ms_abi))

#define EFI_PAGE_SIZE 4096ULL

/* ------------------------------------------------------------------ */
/* 2. Status codes (bit 63 = 1 means error on 64-bit UEFI)            */
/* ------------------------------------------------------------------ */
#define EFI_SUCCESS           0ULL
#define EFI_ERROR_BIT         (1ULL << 63)
#define EFI_INVALID_PARAMETER (EFI_ERROR_BIT | 2ULL)
#define EFI_BUFFER_TOO_SMALL  (EFI_ERROR_BIT | 5ULL)
#define EFI_OUT_OF_RESOURCES  (EFI_ERROR_BIT | 9ULL)
#define EFI_ERROR(status)     (((status) & EFI_ERROR_BIT) != 0)

/* ------------------------------------------------------------------ */
/* 3. Memory map types & reset types                                  */
/* ------------------------------------------------------------------ */
typedef enum {
    EfiReservedMemoryType,      /* 0  */
    EfiLoaderCode,              /* 1  */
    EfiLoaderData,              /* 2  */
    EfiBootServicesCode,        /* 3  */
    EfiBootServicesData,        /* 4  */
    EfiRuntimeServicesCode,     /* 5  */
    EfiRuntimeServicesData,     /* 6  */
    EfiConventionalMemory,      /* 7  - free usable RAM */
    EfiUnusableMemory,          /* 8  */
    EfiACPIReclaimMemory,       /* 9  */
    EfiACPIMemoryNVS,           /* 10 */
    EfiMemoryMappedIO,          /* 11 */
    EfiMemoryMappedIOPortSpace, /* 12 */
    EfiPalCode,                 /* 13 */
    EfiPersistentMemory,        /* 14 */
    EfiUnacceptedMemoryType,    /* 15 */
    EfiMaxMemoryType            /* 16 */
} EFI_MEMORY_TYPE;

typedef enum {
    EfiResetCold,
    EfiResetWarm,
    EfiResetShutdown,
    EfiResetPlatformSpecific
} EFI_RESET_TYPE;

/* One entry describing a contiguous range of physical RAM pages */
typedef struct {
    UINT32                Type;
    UINT32                Pad;            /* Explicit 4-byte alignment gap */
    EFI_PHYSICAL_ADDRESS  PhysicalStart;  /* Offset 0x08 */
    EFI_VIRTUAL_ADDRESS   VirtualStart;   /* Offset 0x10 */
    UINT64                NumberOfPages;  /* Offset 0x18 (each = 4 KiB)    */
    UINT64                Attribute;      /* Offset 0x20 */
} EFI_MEMORY_DESCRIPTOR;

/* ------------------------------------------------------------------ */
/* 4. Common 24-byte header shared by System/Boot/Runtime tables      */
/* ------------------------------------------------------------------ */
typedef struct {
    UINT64 Signature;
    UINT32 Revision;
    UINT32 HeaderSize;
    UINT32 CRC32;
    UINT32 Reserved;
} EFI_TABLE_HEADER;

/* ------------------------------------------------------------------ */
/* 5. Simple Text Output Protocol (UEFI screen console: ConOut)       */
/* ------------------------------------------------------------------ */
typedef struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL;

struct _EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL {
    void *Reset;
    EFI_STATUS (EFIAPI *OutputString)(
        EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This,
        CHAR16 *String
    );
    void *TestString;
    void *QueryMode;
    void *SetMode;
    void *SetAttribute;
    EFI_STATUS (EFIAPI *ClearScreen)(
        EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *This
    );
    void *SetCursorPosition;
    void *EnableCursor;
    void *Mode;
};

/* ------------------------------------------------------------------ */
/* 6. Boot Services (only fields up to FreePool are needed)           */
/* ------------------------------------------------------------------ */
typedef struct {
    EFI_TABLE_HEADER Hdr;

    /* Task Priority Services */
    void *RaiseTPL;
    void *RestoreTPL;

    /* Memory Services */
    void *AllocatePages;
    void *FreePages;
    EFI_STATUS (EFIAPI *GetMemoryMap)(
        UINTN                 *MemoryMapSize,
        EFI_MEMORY_DESCRIPTOR *MemoryMap,
        UINTN                 *MapKey,
        UINTN                 *DescriptorSize,
        UINT32                *DescriptorVersion
    );
    EFI_STATUS (EFIAPI *AllocatePool)(
        EFI_MEMORY_TYPE PoolType,
        UINTN           Size,
        void          **Buffer
    );
    EFI_STATUS (EFIAPI *FreePool)(
        void *Buffer
    );
} EFI_BOOT_SERVICES;

/* ------------------------------------------------------------------ */
/* 7. Runtime Services (only fields up to ResetSystem are needed)     */
/* ------------------------------------------------------------------ */
typedef struct {
    EFI_TABLE_HEADER Hdr;

    /* Time Services */
    void *GetTime;
    void *SetTime;
    void *GetWakeupTime;
    void *SetWakeupTime;

    /* Virtual Memory Services */
    void *SetVirtualAddressMap;
    void *ConvertPointer;

    /* Variable Services */
    void *GetVariable;
    void *GetNextVariableName;
    void *SetVariable;

    /* Miscellaneous Services */
    void *GetNextHighMonotonicCount;
    void (EFIAPI *ResetSystem)(
        EFI_RESET_TYPE ResetType,
        EFI_STATUS     ResetStatus,
        UINTN          DataSize,
        void          *ResetData
    );
} EFI_RUNTIME_SERVICES;

/* ------------------------------------------------------------------ */
/* 8. Master System Table passed into efi_main()                      */
/* ------------------------------------------------------------------ */
typedef struct {
    EFI_TABLE_HEADER                 Hdr;                  /* 0x00 */
    CHAR16                          *FirmwareVendor;       /* 0x18 */
    UINT32                           FirmwareRevision;     /* 0x20 (+4B pad) */
    EFI_HANDLE                       ConsoleInHandle;      /* 0x28 */
    void                            *ConIn;                /* 0x30 */
    EFI_HANDLE                       ConsoleOutHandle;     /* 0x38 */
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *ConOut;               /* 0x40 */
    EFI_HANDLE                       StandardErrorHandle;  /* 0x48 */
    EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *StdErr;               /* 0x50 */
    EFI_RUNTIME_SERVICES            *RuntimeServices;      /* 0x58 */
    EFI_BOOT_SERVICES               *BootServices;         /* 0x60 */
    UINTN                            NumberOfTableEntries; /* 0x68 */
    void                            *ConfigurationTable;   /* 0x70 */
} EFI_SYSTEM_TABLE;

/* ------------------------------------------------------------------ */
/* 9. Compile-time ABI checks against the UEFI 2.10 x86_64 spec       */
/* ------------------------------------------------------------------ */
_Static_assert(sizeof(EFI_TABLE_HEADER) == 24, "EFI_TABLE_HEADER must be 24 bytes");
_Static_assert(sizeof(EFI_MEMORY_DESCRIPTOR) == 40, "EFI_MEMORY_DESCRIPTOR must be 40 bytes");
_Static_assert(__builtin_offsetof(EFI_MEMORY_DESCRIPTOR, PhysicalStart) == 0x08, "PhysicalStart offset");
_Static_assert(__builtin_offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, OutputString) == 0x08, "OutputString offset");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, GetMemoryMap) == 0x38, "GetMemoryMap offset");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, AllocatePool) == 0x40, "AllocatePool offset");
_Static_assert(__builtin_offsetof(EFI_BOOT_SERVICES, FreePool) == 0x48, "FreePool offset");
_Static_assert(__builtin_offsetof(EFI_RUNTIME_SERVICES, ResetSystem) == 0x68, "ResetSystem offset");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, ConOut) == 0x40, "ConOut offset");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, RuntimeServices) == 0x58, "RuntimeServices offset");
_Static_assert(__builtin_offsetof(EFI_SYSTEM_TABLE, BootServices) == 0x60, "BootServices offset");

#endif /* UEFI_H */
