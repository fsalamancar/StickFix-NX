// safety.c: see safety.h. Every path that writes to the controller goes through write_verify().
#include "safety.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const u32 kBlockOff[2] = {SPI_PARAMS1_OFF, SPI_PARAMS2_OFF};

static const u8 *backup_block(const Backup *b, int i) {
    return &b->sector[kBlockOff[i] - SECTOR_OFF];
}

u16 backup_deadzone(const Backup *b, int block) {
    return params_get_deadzone(backup_block(b, block));
}

static bool load_and_validate(const PadSpi *s, Backup *b, char *msg, size_t msglen) {
    FILE *f = fopen(b->path, "rb");
    if (!f) {
        snprintf(msg, msglen, "Could not open the backup %s.", b->path);
        return false;
    }
    size_t n = fread(b->sector, 1, SECTOR_SIZE, f);
    int extra = fgetc(f);
    fclose(f);
    if (n != SECTOR_SIZE || extra != EOF) {
        snprintf(msg, msglen, "The backup on the SD card is incomplete: nothing will be written.");
        return false;
    }
    if (memcmp(b->sector, s->id, SPI_ID_SIZE) != 0) {
        snprintf(msg, msglen, "The backup on the SD card belongs to another controller: nothing will be written.");
        return false;
    }
    for (int i = 0; i < 2; i++) {
        if (!params_dz_plausible(backup_deadzone(b, i))) {
            snprintf(msg, msglen, "The backup has an implausible dead zone: nothing will be written.");
            return false;
        }
    }
    b->ok = true;
    return true;
}

static bool create_backup(const PadEntry *p, const PadSpi *s, Backup *b, char *msg, size_t msglen) {
    Result rc = spi_read(p, SECTOR_OFF, b->sector, SECTOR_SIZE);
    if (R_FAILED(rc)) {
        snprintf(msg, msglen, "Could not read the controller memory for the backup (0x%x).", rc);
        return false;
    }
    if (memcmp(b->sector, s->id, SPI_ID_SIZE) != 0 ||
        memcmp(backup_block(b, 0), s->params[0], SPI_PARAMS_SIZE) != 0 ||
        memcmp(backup_block(b, 1), s->params[1], SPI_PARAMS_SIZE) != 0) {
        snprintf(msg, msglen, "Unstable read while backing up: nothing saved, nothing written.");
        return false;
    }
    mkdir("sdmc:/config", 0777);
    mkdir(STICKFIX_DIR, 0777);
    char tmp[sizeof b->path + 8];
    snprintf(tmp, sizeof tmp, "%s.tmp", b->path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        snprintf(msg, msglen, "Could not create the backup on the SD card.");
        return false;
    }
    bool ok = fwrite(b->sector, 1, SECTOR_SIZE, f) == SECTOR_SIZE;
    ok = (fclose(f) == 0) && ok;
    if (!ok || rename(tmp, b->path) != 0) {
        remove(tmp);
        snprintf(msg, msglen, "Could not save the backup on the SD card.");
        return false;
    }
    log_line("%s: backup created %s (dz %u / %u)", p->label, b->path, backup_deadzone(b, 0), backup_deadzone(b, 1));
    return true;
}

void backup_prepare(const PadEntry *p, const PadSpi *s, Backup *b, bool *created, char *msg, size_t msglen) {
    memset(b, 0, sizeof *b);
    *created = false;
    if (!s->supported) {
        snprintf(msg, msglen, "Unsupported controller (type %u): measure only.", s->dev_type);
        return;
    }
    for (int i = 0; i < 2; i++) {
        if (!params_dz_plausible(params_get_deadzone(s->params[i]))) {
            snprintf(msg, msglen, "Implausible dead zone read (%u): this controller will not be touched.", params_get_deadzone(s->params[i]));
            return;
        }
    }
    if (pad_range(s) == 0) {
        snprintf(msg, msglen, "The stick calibration looks invalid: this controller will not be touched.");
        return;
    }
    static const char *kTag[4] = {"X", "JCL", "JCR", "PRO"};
    snprintf(b->path, sizeof b->path, STICKFIX_DIR "/%s_%016llx_spi6000.bin", kTag[s->dev_type & 3],
             (unsigned long long)calib_fnv1a64(s->id, SPI_ID_SIZE));
    struct stat st;
    if (stat(b->path, &st) != 0) {
        if (errno != ENOENT) {
            snprintf(msg, msglen, "Could not check the backup on the SD card (errno %d).", errno);
            return;
        }
        if (!create_backup(p, s, b, msg, msglen)) return;
        *created = true;
    }
    load_and_validate(s, b, msg, msglen);
}

// Allocates a fresh page per write; if the operation fails the page may still be attached to
// the transfer memory, so it is deliberately not freed in that case.
static Result spi_write_block(const PadEntry *p, u32 off, const u8 blk[SPI_PARAMS_SIZE]) {
    u8 *buf = aligned_alloc(0x1000, 0x1000);
    if (!buf) return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    memset(buf, 0, 0x1000);
    memcpy(buf, blk, SPI_PARAMS_SIZE);
    Result rc = hiddbgWriteSerialFlash(off, buf, 0x1000, SPI_PARAMS_SIZE, p->upid);
    if (R_SUCCEEDED(rc)) free(buf);
    return rc;
}

static Result read_blocks(const PadEntry *p, u8 out[2][SPI_PARAMS_SIZE]) {
    Result rc = spi_read(p, kBlockOff[0], out[0], SPI_PARAMS_SIZE);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, kBlockOff[1], out[1], SPI_PARAMS_SIZE);
    return rc;
}

// Identity must still match the snapshot taken when the controller was opened.
static bool same_controller(const PadEntry *p, const PadSpi *s, char *msg, size_t msglen) {
    u8 id[SPI_ID_SIZE];
    if (R_FAILED(spi_read(p, SPI_ID_OFF, id, SPI_ID_SIZE)) || memcmp(id, s->id, SPI_ID_SIZE) != 0) {
        snprintf(msg, msglen, "The controller is not responding or is not the same one. Reopen it from the list.");
        return false;
    }
    return true;
}

static Result write_verify(const PadEntry *p, PadSpi *s, const u8 cur[2][SPI_PARAMS_SIZE],
                           const u8 want[2][SPI_PARAMS_SIZE], bool *locked, char *msg, size_t msglen) {
    for (int i = 0; i < 2; i++) {
        if (memcmp(cur[i], want[i], SPI_PARAMS_SIZE) == 0) continue;
        log_line("write 0x%04X: dz %u -> %u", (unsigned)kBlockOff[i], params_get_deadzone(cur[i]),
                 params_get_deadzone(want[i]));
        Result rc = spi_write_block(p, kBlockOff[i], want[i]);
        if (R_FAILED(rc)) {
            *locked = true;
            log_line("write 0x%04X FAILED rc=0x%x", (unsigned)kBlockOff[i], rc);
            snprintf(msg, msglen, "Write error (0x%x). Writing locked: press Y to restore.", rc);
            return rc;
        }
    }
    u8 back[2][SPI_PARAMS_SIZE];
    Result rc = read_blocks(p, back);
    if (R_SUCCEEDED(rc)) memcpy(s->params, back, sizeof back);
    if (R_FAILED(rc) || memcmp(back, want, sizeof back) != 0 || !same_controller(p, s, msg, msglen)) {
        *locked = true;
        log_line("verify FAILED rc=0x%x dz now %u / %u", rc, params_get_deadzone(back[0]), params_get_deadzone(back[1]));
        snprintf(msg, msglen, "WARNING: read-back does not match. Writing locked: press Y to restore.");
        return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_IoError);
    }
    log_line("verify OK: dz %u / %u", params_get_deadzone(back[0]), params_get_deadzone(back[1]));
    return 0;
}

Result dz_write(const PadEntry *p, PadSpi *s, const Backup *b, u16 dz, bool *locked, char *msg, size_t msglen) {
    const Result bad = MAKERESULT(Module_Libnx, LibnxError_BadInput);
    if (!b->ok || !s->supported) { snprintf(msg, msglen, "Writing is disabled for this controller."); return bad; }
    if (*locked) { snprintf(msg, msglen, "Writing locked after an error: press Y to restore."); return bad; }
    const u16 range = pad_range(s);
    if (range == 0 || dz < DZ_MIN_ALLOWED || dz > dz_max_allowed(range)) {
        snprintf(msg, msglen, "Value %u is outside the safe range.", dz);
        return bad;
    }
    if (!same_controller(p, s, msg, msglen)) return bad;
    u8 cur[2][SPI_PARAMS_SIZE], again[2][SPI_PARAMS_SIZE], want[2][SPI_PARAMS_SIZE];
    Result rc = read_blocks(p, cur);
    if (R_SUCCEEDED(rc)) rc = read_blocks(p, again);
    if (R_FAILED(rc) || memcmp(cur, again, sizeof cur) != 0) {
        snprintf(msg, msglen, "Unstable read from the controller: nothing written.");
        return R_FAILED(rc) ? rc : bad;
    }
    for (int i = 0; i < 2; i++) {
        if (!params_same_except_dz(cur[i], backup_block(b, i))) {
            snprintf(msg, msglen, "Block %d does not match the backup: not writing. Press Y to restore.", i + 1);
            log_line("write refused: block %d differs from backup outside the dead zone", i + 1);
            return bad;
        }
        memcpy(want[i], backup_block(b, i), SPI_PARAMS_SIZE);
        params_set_deadzone(want[i], dz);
    }
    if (memcmp(cur, want, sizeof cur) == 0) {
        snprintf(msg, msglen, "The controller already has dead zone %u.", dz);
        return 0;
    }
    log_line("%s: set dead zone %u (range %u)", p->label, dz, range);
    rc = write_verify(p, s, cur, want, locked, msg, msglen);
    if (R_SUCCEEDED(rc))
        snprintf(msg, msglen, "Written and verified: %u. Disconnect and reconnect the controller, then measure again.", dz);
    return rc;
}

Result dz_restore(const PadEntry *p, PadSpi *s, const Backup *b, bool *locked, char *msg, size_t msglen) {
    if (!b->ok) {
        snprintf(msg, msglen, "There is no valid backup for this controller.");
        return MAKERESULT(Module_Libnx, LibnxError_NotFound);
    }
    if (!same_controller(p, s, msg, msglen)) return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    u8 cur[2][SPI_PARAMS_SIZE], want[2][SPI_PARAMS_SIZE];
    Result rc = read_blocks(p, cur);
    if (R_FAILED(rc)) {
        snprintf(msg, msglen, "Could not read the controller (0x%x).", rc);
        return rc;
    }
    for (int i = 0; i < 2; i++) memcpy(want[i], backup_block(b, i), SPI_PARAMS_SIZE);
    if (memcmp(cur, want, sizeof cur) == 0) {
        *locked = false;
        snprintf(msg, msglen, "The controller already has its original values.");
        return 0;
    }
    log_line("%s: restore original (dz %u / %u)", p->label, backup_deadzone(b, 0), backup_deadzone(b, 1));
    rc = write_verify(p, s, cur, want, locked, msg, msglen);
    if (R_SUCCEEDED(rc)) {
        *locked = false;
        snprintf(msg, msglen, "Original restored and verified. Disconnect and reconnect the controller.");
    }
    return rc;
}
