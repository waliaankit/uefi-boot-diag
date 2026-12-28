#include "serial.h"

/* Standard PC COM1 16550A UART base I/O port */
#define COM1_BASE       0x3F8U
#define COM1_DATA       (COM1_BASE + 0U) /* THR (write) / RBR (read), or DLL if DLAB=1 */
#define COM1_IER        (COM1_BASE + 1U) /* Interrupt Enable, or DLM if DLAB=1         */
#define COM1_FCR        (COM1_BASE + 2U) /* FIFO Control (write)                       */
#define COM1_LCR        (COM1_BASE + 3U) /* Line Control (bit 7 = DLAB)                */
#define COM1_MCR        (COM1_BASE + 4U) /* Modem Control                              */
#define COM1_LSR        (COM1_BASE + 5U) /* Line Status (bit 5 = TX buffer empty)      */

#define LSR_TX_EMPTY    0x20U
#define TX_POLL_LIMIT   1000000U

static BOOLEAN g_serial_ready = 0;

/* x86 port I/O instructions (separate 64 KiB address space from RAM) */
static inline void outb(UINT16 port, UINT8 value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline UINT8 inb(UINT16 port) {
    UINT8 value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static void serial_write_raw(UINT8 byte) {
    UINT32 tries = 0;

    if (!g_serial_ready) {
        return;
    }

    /* Wait until Transmit Holding Register is empty (bounded so we never hang) */
    while ((inb(COM1_LSR) & LSR_TX_EMPTY) == 0U && tries < TX_POLL_LIMIT) {
        tries++;
    }
    if (tries < TX_POLL_LIMIT) {
        outb(COM1_DATA, byte);
    }
}

int serial_init(void) {
    g_serial_ready = 0;

    outb(COM1_IER,  0x00U); /* 1. Disable UART interrupts (we poll instead)        */
    outb(COM1_LCR,  0x80U); /* 2. Set DLAB=1 to expose baud-rate divisor registers */
    outb(COM1_DATA, 0x01U); /* 3. Divisor low byte  = 1 (115200 / 1 = 115200 baud) */
    outb(COM1_IER,  0x00U); /* 4. Divisor high byte = 0                            */
    outb(COM1_LCR,  0x03U); /* 5. DLAB=0, 8 data bits, No parity, 1 stop bit (8N1) */
    outb(COM1_FCR,  0xC7U); /* 6. Enable & clear RX/TX FIFOs, 14-byte threshold    */

    /* 7. Loopback self-test: verify the UART chip echoes back 0xAE */
    outb(COM1_MCR,  0x1EU); /* Enable loopback (bit 4) with RTS, OUT1, OUT2        */
    outb(COM1_DATA, 0xAEU);
    if (inb(COM1_DATA) != 0xAEU) {
        return -1;
    }

    /* 8. Return to normal operation (DTR, RTS, OUT1, OUT2; loopback off) */
    outb(COM1_MCR,  0x0FU);
    g_serial_ready = 1;
    return 0;
}

void serial_putc(char c) {
    if (c == '\n') {
        serial_write_raw('\r'); /* Serial terminals need CRLF for column 0 return */
    }
    serial_write_raw((UINT8)c);
}

void serial_puts(const char *str) {
    if (str == NULL) {
        return;
    }
    while (*str != '\0') {
        serial_putc(*str++);
    }
}

void serial_puts_utf16(const CHAR16 *str) {
    if (str == NULL) {
        return;
    }
    while (*str != 0U) {
        CHAR16 ch = *str++;
        if (ch >= 0x20U && ch <= 0x7EU) {
            serial_putc((char)ch);
        } else {
            serial_putc('?');
        }
    }
}

void serial_write_hex64(UINT64 value) {
    static const char hex[] = "0123456789ABCDEF";

    serial_puts("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        serial_putc(hex[(value >> shift) & 0xFU]);
    }
}

void serial_write_dec(UINT64 value) {
    char buf[20]; /* Max 20 digits for UINT64 */
    UINTN i = 0;

    if (value == 0U) {
        serial_putc('0');
        return;
    }
    while (value > 0U) {
        buf[i++] = (char)('0' + (value % 10ULL));
        value /= 10ULL;
    }
    while (i > 0U) {
        serial_putc(buf[--i]);
    }
}
