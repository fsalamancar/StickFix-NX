// calib.c: see calib.h. Packing follows jc_toolkit / dekuNukem spi_flash_notes.md.
#include "calib.h"

void calib_unpack_pair(const uint8_t b[3], uint16_t *a, uint16_t *c) {
    *a = (uint16_t)(((b[1] << 8) & 0xF00) | b[0]);
    *c = (uint16_t)((b[2] << 4) | (b[1] >> 4));
}

void calib_pack_pair(uint8_t b[3], uint16_t a, uint16_t c) {
    b[0] = (uint8_t)(a & 0xFF);
    b[1] = (uint8_t)(((a >> 8) & 0x0F) | ((c & 0x0F) << 4));
    b[2] = (uint8_t)((c >> 4) & 0xFF);
}

void calib_decode_stick(const uint8_t c[9], bool is_left, StickCal *out) {
    uint16_t v[6];
    calib_unpack_pair(&c[0], &v[0], &v[1]);
    calib_unpack_pair(&c[3], &v[2], &v[3]);
    calib_unpack_pair(&c[6], &v[4], &v[5]);
    if (is_left) {  // max-above, center, min-below
        out->x_max = v[0]; out->y_max = v[1];
        out->x_center = v[2]; out->y_center = v[3];
        out->x_min = v[4]; out->y_min = v[5];
    } else {        // center, min-below, max-above
        out->x_center = v[0]; out->y_center = v[1];
        out->x_min = v[2]; out->y_min = v[3];
        out->x_max = v[4]; out->y_max = v[5];
    }
}

void calib_encode_stick(uint8_t c[9], bool is_left, const StickCal *in) {
    if (is_left) {
        calib_pack_pair(&c[0], in->x_max, in->y_max);
        calib_pack_pair(&c[3], in->x_center, in->y_center);
        calib_pack_pair(&c[6], in->x_min, in->y_min);
    } else {
        calib_pack_pair(&c[0], in->x_center, in->y_center);
        calib_pack_pair(&c[3], in->x_min, in->y_min);
        calib_pack_pair(&c[6], in->x_max, in->y_max);
    }
}

bool calib_user_magic_ok(const uint8_t magic[2]) {
    return magic[0] == 0xB2 && magic[1] == 0xA1;
}

uint16_t calib_min_range(const StickCal *cal) {
    uint16_t m = cal->x_max;
    if (cal->y_max < m) m = cal->y_max;
    if (cal->x_min < m) m = cal->x_min;
    if (cal->y_min < m) m = cal->y_min;
    return m;
}

bool calib_looks_valid(const StickCal *cal) {
    const uint16_t offs[4] = {cal->x_max, cal->y_max, cal->x_min, cal->y_min};
    for (int i = 0; i < 4; i++) {
        if (offs[i] < 0x100 || offs[i] >= 0xFFF) return false;
    }
    return true;
}

uint16_t params_get_deadzone(const uint8_t blk[SPI_PARAMS_SIZE]) {
    uint16_t dz, rr;
    calib_unpack_pair(&blk[3], &dz, &rr);
    return dz;
}

uint16_t params_get_range_ratio(const uint8_t blk[SPI_PARAMS_SIZE]) {
    uint16_t dz, rr;
    calib_unpack_pair(&blk[3], &dz, &rr);
    return rr;
}

void params_set_deadzone(uint8_t blk[SPI_PARAMS_SIZE], uint16_t dz) {
    calib_pack_pair(&blk[3], dz & 0xFFF, params_get_range_ratio(blk));
}

bool params_same_except_dz(const uint8_t a[SPI_PARAMS_SIZE], const uint8_t b[SPI_PARAMS_SIZE]) {
    for (unsigned i = 0; i < SPI_PARAMS_SIZE; i++) {
        if (i == 3) continue;                                   // dead zone low 8 bits
        if (i == 4) {                                           // high nibble = range ratio
            if ((a[4] & 0xF0) != (b[4] & 0xF0)) return false;
            continue;
        }
        if (a[i] != b[i]) return false;
    }
    return true;
}

bool params_dz_plausible(uint16_t dz) {
    return dz >= 0x10 && dz <= 0x800;
}

uint64_t calib_fnv1a64(const uint8_t *data, unsigned len) {
    uint64_t h = 0xcbf29ce484222325ULL;
    for (unsigned i = 0; i < len; i++) {
        h ^= data[i];
        h *= 0x100000001b3ULL;
    }
    return h;
}

uint16_t dz_max_allowed(uint16_t range) {
    return (uint16_t)(DZ_MAX_FRACTION * (float)range);
}

uint16_t dz_recommend(uint16_t cur_dz, uint16_t range, float max_rest_frac) {
    const uint16_t cap = dz_max_allowed(range);
    if (max_rest_frac <= 0.0f || cur_dz >= cap) return cur_dz;
    if (max_rest_frac > 1.0f) max_rest_frac = 1.0f;
    // Conservative: assume HID rescales the travel outside the dead zone, so a reported
    // deflection f means raw distance dz + f * (range - dz).
    float raw = (float)cur_dz + max_rest_frac * (float)(range - cur_dz);
    float rec = raw + DZ_MARGIN_FRACTION * (float)range + 0.5f;
    uint16_t out = rec > (float)cap ? cap : (uint16_t)rec;
    if (out < cur_dz) out = cur_dz;
    if (out < DZ_MIN_ALLOWED) out = DZ_MIN_ALLOWED;
    return out;
}

float dz_percent(uint16_t dz, uint16_t range) {
    return range ? 100.0f * (float)dz / (float)range : 0.0f;
}
