// pads.h: controller enumeration, the supported-type gate, SPI reads and the log file.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <switch.h>

#include "calib.h"

#define STICKFIX_DIR "sdmc:/config/stickfix"
#define MAX_PADS 12
#define SPI_ID_OFF 0x6000u
#define SPI_ID_SIZE 0x50u   // 0x6000..0x604F: serial, device type, factory IMU + stick calibration
#define SPI_MAX_CHUNK 0x1Du // Joy-Con SPI subcommand limit

typedef struct {
    HidNpadIdType npad;
    HidsysUniquePadId upid;
    HidsysUniquePadType type;
    char serial[0x11];
    char label[64];
} PadEntry;

typedef struct {
    u8 id[SPI_ID_SIZE];                  // snapshot of 0x6000..0x604F (identity, never written)
    u8 dev_type;                         // id[0x12]: 1 = Joy-Con L, 2 = Joy-Con R, 3 = Pro
    u8 user[0x16];                       // 0x8010: left magic+9, right magic+9
    u8 params[2][SPI_PARAMS_SIZE];       // 0x6086 and 0x6098
    StickCal cal[2];                     // active calibration, 0 = left stick, 1 = right stick
    bool cal_is_user[2];
    bool cal_ok[2];
    bool use[2];                         // sticks this controller has (from dev_type)
    bool supported;                      // HID type and flash device type agree on a known controller
} PadSpi;

/** Fills out[] with every connected controller; returns the count. */
int pads_enumerate(PadEntry *out, int max);
/**
 * Reads identity, calibration and both parameter blocks. Identity and parameter blocks are
 * read twice and must match, so a flaky read is reported as an error instead of used.
 */
Result pad_spi_read(const PadEntry *p, PadSpi *s);
/** Chunked SPI read (<= SPI_MAX_CHUNK per transfer). */
Result spi_read(const PadEntry *p, u32 off, void *buf, size_t size);
/** Shortest stick travel among the sticks in use (raw units); 0 if no valid calibration. */
u16 pad_range(const PadSpi *s);
/** Appends a timestamped line to sdmc:/config/stickfix/log.txt. */
void log_line(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
