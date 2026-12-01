// calib.h: pure decode/encode and dead-zone math for Switch controller SPI stick data.
// No libnx dependency, so the same file builds for the Switch and for host tests.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define SPI_PARAMS1_OFF   0x6086u  // stick parameters block 1 (18 bytes)
#define SPI_PARAMS2_OFF   0x6098u  // stick parameters block 2 (18 bytes)
#define SPI_PARAMS_SIZE   0x12u
#define SPI_FACTORY_CAL   0x603Du  // left 9 bytes, then right 9 bytes
#define SPI_USER_CAL      0x8010u  // left magic+9, right magic+9 (0x16 bytes)
#define SPI_DEVICE_TYPE   0x6012u

#define DZ_MIN_ALLOWED    0x20u    // never write a dead zone below this
#define DZ_MAX_FRACTION   0.40f    // never write a dead zone above 40 % of the stick range
#define DZ_MARGIN_FRACTION 0.03f   // safety margin added on top of the measured drift
#define DZ_HARDWARE_FRACTION 0.30f // above this the stick should be replaced

typedef struct {
    uint16_t x_center, y_center;
    uint16_t x_max, y_max;  // offsets above center
    uint16_t x_min, y_min;  // offsets below center
} StickCal;

/** Decodes 3 bytes into two 12-bit values (Nintendo packing). */
void calib_unpack_pair(const uint8_t b[3], uint16_t *a, uint16_t *c);
/** Encodes two 12-bit values into 3 bytes (inverse of calib_unpack_pair). */
void calib_pack_pair(uint8_t b[3], uint16_t a, uint16_t c);

/** Decodes a 9-byte stick calibration block. is_left selects the left/right value order. */
void calib_decode_stick(const uint8_t c[9], bool is_left, StickCal *out);
/** Encodes a calibration back into 9 bytes (used by tests). */
void calib_encode_stick(uint8_t c[9], bool is_left, const StickCal *in);
/** True if the user calibration magic (B2 A1) is present. */
bool calib_user_magic_ok(const uint8_t magic[2]);
/** Smallest of the four center offsets, i.e. the shortest stick travel in raw units. */
uint16_t calib_min_range(const StickCal *cal);
/** True if all four offsets look like a real calibration (not 0x000 / 0xFFF garbage). */
bool calib_looks_valid(const StickCal *cal);

/** Dead zone (12 bit) from an 18-byte stick parameter block. */
uint16_t params_get_deadzone(const uint8_t blk[SPI_PARAMS_SIZE]);
/** Range ratio (12 bit) from an 18-byte stick parameter block. */
uint16_t params_get_range_ratio(const uint8_t blk[SPI_PARAMS_SIZE]);
/** Sets only the dead-zone bits; keeps the range ratio and every other byte. */
void params_set_deadzone(uint8_t blk[SPI_PARAMS_SIZE], uint16_t dz);
/** True if two parameter blocks are identical except for the dead-zone bits. */
bool params_same_except_dz(const uint8_t a[SPI_PARAMS_SIZE], const uint8_t b[SPI_PARAMS_SIZE]);
/** True if a dead zone value looks like real controller data (not erased/zeroed flash). */
bool params_dz_plausible(uint16_t dz);
/** FNV-1a 64-bit hash, used to name backup files after the controller's factory data. */
uint64_t calib_fnv1a64(const uint8_t *data, unsigned len);

/**
 * Recommended dead zone in raw units.
 * max_rest_frac: largest stick deflection seen while the stick was released, 0..1 of full scale.
 * Returns cur_dz when no drift was seen. Result is clamped to [cur_dz, DZ_MAX_FRACTION * range].
 */
uint16_t dz_recommend(uint16_t cur_dz, uint16_t range, float max_rest_frac);
/** Largest dead zone StickFix will write for this range. */
uint16_t dz_max_allowed(uint16_t range);
/** Dead zone as a percentage of the stick range. */
float dz_percent(uint16_t dz, uint16_t range);
