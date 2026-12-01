// Host tests for calib.c: cc -std=c11 -Wall -Isource tests/test_calib.c source/calib.c -o /tmp/t && /tmp/t
#include <stdio.h>
#include <string.h>

#include "calib.h"

static int failures = 0;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); failures++; } } while (0)

static void test_pair_roundtrip(void) {
    uint8_t b[3];
    uint16_t a, c;
    calib_pack_pair(b, 0x79F, 0x8A0);
    calib_unpack_pair(b, &a, &c);
    CHECK(a == 0x79F);
    CHECK(c == 0x8A0);
    calib_pack_pair(b, 0xFFF, 0x000);
    calib_unpack_pair(b, &a, &c);
    CHECK(a == 0xFFF && c == 0x000);
}

static void test_unpack_matches_jctool_formula(void) {
    // jctool: v0 = ((c[1] << 8) & 0xF00) | c[0]; v1 = (c[2] << 4) | (c[1] >> 4)
    const uint8_t b[3] = {0xAE, 0x40, 0xE1};
    uint16_t a, c;
    calib_unpack_pair(b, &a, &c);
    CHECK(a == 0x0AE);
    CHECK(c == 0xE14);
}

static void test_stick_order(void) {
    // dekuNukem sample values: center 0x79F/0x8A0, max 0x4F7/0x424, min 0x510/0x479
    const StickCal want = {0x79F, 0x8A0, 0x4F7, 0x424, 0x510, 0x479};
    uint8_t left[9], right[9];
    calib_encode_stick(left, true, &want);
    calib_encode_stick(right, false, &want);
    // Left order: X max, Y max, X center, ... -> first pair is the max offsets
    uint16_t a, c;
    calib_unpack_pair(left, &a, &c);
    CHECK(a == 0x4F7 && c == 0x424);
    // Right order: X center, Y center, ... -> first pair is the center
    calib_unpack_pair(right, &a, &c);
    CHECK(a == 0x79F && c == 0x8A0);

    StickCal got;
    calib_decode_stick(left, true, &got);
    CHECK(memcmp(&got, &want, sizeof got) == 0);
    calib_decode_stick(right, false, &got);
    CHECK(memcmp(&got, &want, sizeof got) == 0);
    CHECK(calib_min_range(&want) == 0x424);
    CHECK(calib_looks_valid(&want));
}

static void test_invalid_cal(void) {
    const StickCal blank = {0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF, 0xFFF};
    const StickCal zero = {0x800, 0x800, 0, 0x500, 0x500, 0x500};
    CHECK(!calib_looks_valid(&blank));
    CHECK(!calib_looks_valid(&zero));
}

static void test_user_magic(void) {
    const uint8_t ok[2] = {0xB2, 0xA1};
    const uint8_t no[2] = {0xFF, 0xFF};
    CHECK(calib_user_magic_ok(ok));
    CHECK(!calib_user_magic_ok(no));
}

static void test_params_deadzone(void) {
    uint8_t blk[SPI_PARAMS_SIZE];
    for (unsigned i = 0; i < sizeof blk; i++) blk[i] = (uint8_t)(0x10 + i);
    blk[3] = 0xAE; blk[4] = 0x40; blk[5] = 0xE1;
    CHECK(params_get_deadzone(blk) == 0x0AE);
    CHECK(params_get_range_ratio(blk) == 0xE14);

    uint8_t before[SPI_PARAMS_SIZE];
    memcpy(before, blk, sizeof blk);
    params_set_deadzone(blk, 0x123);
    CHECK(params_get_deadzone(blk) == 0x123);
    CHECK(params_get_range_ratio(blk) == 0xE14);
    // Only byte 3 and the low nibble of byte 4 may change.
    for (unsigned i = 0; i < sizeof blk; i++) {
        if (i == 3) continue;
        if (i == 4) { CHECK((blk[4] & 0xF0) == (before[4] & 0xF0)); continue; }
        CHECK(blk[i] == before[i]);
    }
}

static void test_same_except_dz(void) {
    uint8_t a[SPI_PARAMS_SIZE], b[SPI_PARAMS_SIZE];
    for (unsigned i = 0; i < sizeof a; i++) a[i] = (uint8_t)(0x30 + i);
    memcpy(b, a, sizeof a);
    CHECK(params_same_except_dz(a, b));
    params_set_deadzone(b, 0x2F0);
    CHECK(params_same_except_dz(a, b));       // dz change only -> same
    b[4] ^= 0x10;                              // range-ratio nibble changed
    CHECK(!params_same_except_dz(a, b));
    memcpy(b, a, sizeof a);
    b[17] ^= 0x01;                             // unrelated byte changed
    CHECK(!params_same_except_dz(a, b));
    memcpy(b, a, sizeof a);
    b[0] ^= 0x80;
    CHECK(!params_same_except_dz(a, b));
}

static void test_fnv(void) {
    // Known FNV-1a 64 vectors
    CHECK(calib_fnv1a64((const uint8_t *)"", 0) == 0xcbf29ce484222325ULL);
    CHECK(calib_fnv1a64((const uint8_t *)"a", 1) == 0xaf63dc4c8601ec8cULL);
    CHECK(calib_fnv1a64((const uint8_t *)"foobar", 6) == 0x85944171f73967e8ULL);
}

static void test_recommend(void) {
    const uint16_t range = 1271, dz = 174;
    CHECK(dz_recommend(dz, range, 0.0f) == dz);  // no drift -> no change
    // 5 % drift beyond dz: 174 + 0.05 * 1097 + 0.03 * 1271 = 174 + 54.85 + 38.13 = 267
    uint16_t r = dz_recommend(dz, range, 0.05f);
    CHECK(r >= 266 && r <= 268);
    // Huge drift is clamped to 40 % of the range
    CHECK(dz_recommend(dz, range, 0.9f) == dz_max_allowed(range));
    CHECK(dz_max_allowed(range) == 508);
    // Never lower than the current value
    CHECK(dz_recommend(600, range, 0.01f) == 600);
    float p = dz_percent(174, 1271);
    CHECK(p > 13.6f && p < 13.8f);
}

int main(void) {
    test_pair_roundtrip();
    test_unpack_matches_jctool_formula();
    test_stick_order();
    test_invalid_cal();
    test_user_magic();
    test_params_deadzone();
    test_same_except_dz();
    test_fnv();
    test_recommend();
    if (failures) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("all calib tests passed\n");
    return 0;
}
