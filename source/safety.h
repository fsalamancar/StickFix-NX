// safety.h: the only code that writes to the controller.
// Backup = raw dump of SPI 0x6000..0x6FFF, named after a hash of the controller's factory
// identity (0x6000..0x604F), created once (tmp file + rename) and never overwritten.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <switch.h>

#include "pads.h"

#define SECTOR_OFF 0x6000u
#define SECTOR_SIZE 0x1000u

typedef struct {
    char path[128];
    bool ok;                 // complete, belongs to this controller, sane dead zones
    u8 sector[SECTOR_SIZE];
} Backup;

/**
 * Loads this controller's backup, or creates it (about 140 small reads, a few seconds).
 * Requires s->supported and plausible data. On failure b->ok is false and msg says why.
 */
void backup_prepare(const PadEntry *p, const PadSpi *s, Backup *b, bool *created, char *msg, size_t msglen);
/** Dead zone stored in the backup for block 0 or 1. */
u16 backup_deadzone(const Backup *b, int block);

/**
 * Writes dz into both parameter blocks. Re-reads the controller first: its identity must match
 * the snapshot and every non-dead-zone bit must equal the backup. The payload is the backup's
 * bytes with only the dead zone replaced. Afterwards re-reads params and identity and compares.
 * On any mismatch after writing, *locked is set (only restore clears it).
 */
Result dz_write(const PadEntry *p, PadSpi *s, const Backup *b, u16 dz, bool *locked, char *msg, size_t msglen);
/** Writes the backup's original parameter blocks back, verifies, and clears *locked on success. */
Result dz_restore(const PadEntry *p, PadSpi *s, const Backup *b, bool *locked, char *msg, size_t msglen);
