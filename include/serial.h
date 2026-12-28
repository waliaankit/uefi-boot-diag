#ifndef SERIAL_H
#define SERIAL_H

#include "uefi.h"

/* Initialize COM1 (0x3F8) at 115200 8N1. Returns 0 on success, -1 on failure. */
int  serial_init(void);
void serial_putc(char c);
void serial_puts(const char *str);
void serial_puts_utf16(const CHAR16 *str);
void serial_write_hex64(UINT64 value);
void serial_write_dec(UINT64 value);

#endif /* SERIAL_H */
