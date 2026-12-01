// pads.c: see pads.h.
#include "pads.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static const HidNpadIdType kNpads[] = {
    HidNpadIdType_Handheld, HidNpadIdType_No1, HidNpadIdType_No2, HidNpadIdType_No3, HidNpadIdType_No4,
    HidNpadIdType_No5, HidNpadIdType_No6, HidNpadIdType_No7, HidNpadIdType_No8,
};

void log_line(const char *fmt, ...) {
    mkdir("sdmc:/config", 0777);
    mkdir(STICKFIX_DIR, 0777);
    FILE *f = fopen(STICKFIX_DIR "/log.txt", "a");
    if (!f) return;
    time_t now = time(NULL);
    char stamp[32];
    strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(f, "[%s] ", stamp);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static const char *type_name(HidsysUniquePadType t) {
    switch (t) {
    case HidsysUniquePadType_LeftController: return "Joy-Con (L)";
    case HidsysUniquePadType_RightController: return "Joy-Con (R)";
    case HidsysUniquePadType_FullKeyController: return "Pro Controller";
    case HidsysUniquePadType_Embedded: return "Built-in controls (not supported)";
    default: return "Unsupported controller";
    }
}

int pads_enumerate(PadEntry *out, int max) {
    int count = 0;
    for (size_t i = 0; i < sizeof kNpads / sizeof kNpads[0] && count < max; i++) {
        HidNpadIdType id = kNpads[i];
        if (hidGetNpadStyleSet(id) == 0) continue;
        HidsysUniquePadId ids[2];
        s32 total = 0;
        if (R_FAILED(hidsysGetUniquePadsFromNpad(id, ids, 2, &total))) continue;
        for (s32 k = 0; k < total && k < 2 && count < max; k++) {
            PadEntry *e = &out[count];
            memset(e, 0, sizeof *e);
            e->npad = id;
            e->upid = ids[k];
            if (R_FAILED(hidsysGetUniquePadType(ids[k], &e->type))) e->type = (HidsysUniquePadType)-1;
            HidsysUniquePadSerialNumber sn;
            memset(&sn, 0, sizeof sn);
            if (R_SUCCEEDED(hidsysGetUniquePadSerialNumber(ids[k], &sn))) memcpy(e->serial, sn.serial_number, 0x10);
            e->serial[0x10] = '\0';
            if (id == HidNpadIdType_Handheld)
                snprintf(e->label, sizeof e->label, "%s  - attached to console", type_name(e->type));
            else
                snprintf(e->label, sizeof e->label, "%s  - player %d", type_name(e->type), (int)id + 1);
            count++;
        }
    }
    return count;
}

Result spi_read(const PadEntry *p, u32 off, void *buf, size_t size) {
    u8 *dst = buf;
    while (size) {
        size_t n = size > SPI_MAX_CHUNK ? SPI_MAX_CHUNK : size;
        Result rc = hiddbgReadSerialFlash(off, dst, n, p->upid);
        if (R_FAILED(rc)) return rc;
        off += n;
        dst += n;
        size -= n;
    }
    return 0;
}

u16 pad_range(const PadSpi *s) {
    u16 r = 0xFFF;
    bool any = false;
    for (int i = 0; i < 2; i++) {
        if (!s->use[i]) continue;
        if (!s->cal_ok[i]) return 0;
        u16 v = calib_min_range(&s->cal[i]);
        if (v < r) r = v;
        any = true;
    }
    return any ? r : 0;
}

static void decode_active_cal(PadSpi *s) {
    const u8 *factory = &s->id[SPI_FACTORY_CAL - SPI_ID_OFF];  // left 9 bytes, right 9 bytes
    for (int i = 0; i < 2; i++) {
        const bool left = (i == 0);
        const u8 *magic = &s->user[left ? 0 : 11];
        StickCal user_cal, fact_cal;
        calib_decode_stick(magic + 2, left, &user_cal);
        calib_decode_stick(&factory[left ? 0 : 9], left, &fact_cal);
        s->cal_is_user[i] = calib_user_magic_ok(magic) && calib_looks_valid(&user_cal);
        s->cal[i] = s->cal_is_user[i] ? user_cal : fact_cal;
        s->cal_ok[i] = calib_looks_valid(&s->cal[i]);
    }
}

// Only these (HID type, flash device type) pairs use the documented SPI layout.
static void apply_type_gate(const PadEntry *p, PadSpi *s) {
    s->dev_type = s->id[SPI_DEVICE_TYPE - SPI_ID_OFF];
    s->use[0] = s->use[1] = false;
    s->supported = false;
    if (p->type == HidsysUniquePadType_LeftController && s->dev_type == 1) s->use[0] = true;
    else if (p->type == HidsysUniquePadType_RightController && s->dev_type == 2) s->use[1] = true;
    else if (p->type == HidsysUniquePadType_FullKeyController && s->dev_type == 3) s->use[0] = s->use[1] = true;
    else return;
    s->supported = true;
}

Result pad_spi_read(const PadEntry *p, PadSpi *s) {
    memset(s, 0, sizeof *s);
    u8 id2[SPI_ID_SIZE], params2[2][SPI_PARAMS_SIZE];
    Result rc = spi_read(p, SPI_ID_OFF, s->id, SPI_ID_SIZE);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, SPI_USER_CAL, s->user, sizeof s->user);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, SPI_PARAMS1_OFF, s->params[0], SPI_PARAMS_SIZE);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, SPI_PARAMS2_OFF, s->params[1], SPI_PARAMS_SIZE);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, SPI_ID_OFF, id2, SPI_ID_SIZE);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, SPI_PARAMS1_OFF, params2[0], SPI_PARAMS_SIZE);
    if (R_SUCCEEDED(rc)) rc = spi_read(p, SPI_PARAMS2_OFF, params2[1], SPI_PARAMS_SIZE);
    if (R_FAILED(rc)) return rc;
    if (memcmp(id2, s->id, SPI_ID_SIZE) != 0 || memcmp(params2, s->params, sizeof params2) != 0)
        return MAKERESULT(Module_Libnx, LibnxError_IoError);
    apply_type_gate(p, s);
    decode_active_cal(s);
    return 0;
}
