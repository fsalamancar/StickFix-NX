// StickFix: measures stick drift and raises the stick dead zone stored in the controller.
// Writes go only through safety.c (backup of SPI 0x6000..0x6FFF first, read-back after).
// Menus use buttons/D-pad only, never the drifting stick.
#include <stdio.h>
#include <string.h>
#include <switch.h>

#include "calib.h"
#include "measure.h"
#include "pads.h"
#include "safety.h"

#define APP_NAME "StickFix NX"
#define VERSION "1.0.0"
#define DZ_STEP_SMALL 5
#define DZ_STEP_BIG 25

typedef enum { SCR_LIST, SCR_DETAIL, SCR_CONFIRM_WRITE, SCR_CONFIRM_RESTORE } Screen;

typedef struct {
    PadEntry pad;
    PadSpi spi;
    Backup bk;
    PadState in;
    Measure meas;
    bool can_write;
    bool locked;           // a write failed or did not verify: only restore allowed
    bool needs_reconnect;  // something was written: HID still uses the old value
    u16 rec_dz, new_dz, confirm_dz;
} Detail;

static char g_msg[192];

static void at(int row, int col) { printf("\x1b[%d;%dH", row, col); }

static void status_screen(const char *text) {
    consoleClear();
    printf("\n\n  %s\n", text);
    consoleUpdate(NULL);
}

static void draw_grid(int row, int col, const char *title, HidAnalogStickState st) {
    enum { W = 21, H = 11 };
    at(row, col);
    printf("%s", title);
    int px = (int)((st.x + JOYSTICK_MAX) * (s64)(W - 1) / (2 * JOYSTICK_MAX));
    int py = (int)((JOYSTICK_MAX - st.y) * (s64)(H - 1) / (2 * JOYSTICK_MAX));
    for (int r = 0; r < H; r++) {
        at(row + 1 + r, col);
        for (int c = 0; c < W; c++) putchar(r == py && c == px ? '@' : (r == H / 2 && c == W / 2) ? '+' : '.');
    }
    at(row + H + 1, col);
    printf("X %+6.1f%%  Y %+6.1f%%", 100.0f * st.x / JOYSTICK_MAX, 100.0f * st.y / JOYSTICK_MAX);
}

static void read_sticks(Detail *d, HidAnalogStickState st[2]) {
    padUpdate(&d->in);
    st[0] = padGetStickPos(&d->in, 0);
    st[1] = padGetStickPos(&d->in, 1);
    // A single Joy-Con held sideways may report its only stick in either slot.
    if (padGetStyleSet(&d->in) & (HidNpadStyleTag_NpadJoyLeft | HidNpadStyleTag_NpadJoyRight)) {
        const HidAnalogStickState one = (st[0].x || st[0].y) ? st[0] : st[1];
        st[0] = st[1] = one;
    }
}

static u16 cur_dz(const Detail *d) { return params_get_deadzone(d->spi.params[0]); }

static bool open_detail(Detail *d, const PadEntry *p) {
    memset(d, 0, sizeof *d);
    d->pad = *p;
    status_screen("Reading the controller...");
    Result rc = pad_spi_read(&d->pad, &d->spi);
    if (R_FAILED(rc)) {
        snprintf(g_msg, sizeof g_msg, "Could not read the controller memory (0x%x). Try again.", rc);
        log_line("%s: SPI read failed rc=0x%x", p->label, rc);
        return false;
    }
    status_screen("Checking the backup (takes a few seconds the first time)...");
    bool created = false;
    g_msg[0] = '\0';
    backup_prepare(&d->pad, &d->spi, &d->bk, &created, g_msg, sizeof g_msg);
    d->can_write = d->bk.ok && d->spi.supported && pad_range(&d->spi) > 0;
    if (created && d->bk.ok) snprintf(g_msg, sizeof g_msg, "Backup saved: %s", d->bk.path);
    d->new_dz = d->rec_dz = cur_dz(d);
    padInitializeWithMask(&d->in, BITL(d->pad.npad));
    log_line("open %s serial '%s' devtype %u: dz %u / %u, range %u, backup %s", p->label, p->serial,
             d->spi.dev_type, params_get_deadzone(d->spi.params[0]), params_get_deadzone(d->spi.params[1]),
             pad_range(&d->spi), d->bk.ok ? d->bk.path : "NONE");
    return true;
}

static void finish_measure(Detail *d) {
    const float worst = measure_worst(&d->meas, d->spi.use);
    d->rec_dz = dz_recommend(cur_dz(d), pad_range(&d->spi), worst);
    d->new_dz = d->rec_dz;
    log_line("measure: worst %.1f%% (L %.1f%%, R %.1f%%), moving L %u/%u R %u/%u, recommend dz %u",
             100 * worst, 100 * d->meas.max_mag[0], 100 * d->meas.max_mag[1], d->meas.moving[0],
             d->meas.samples[0], d->meas.moving[1], d->meas.samples[1], d->rec_dz);
}

static void draw_measure_status(const Detail *d, u16 range) {
    if (d->meas.state == MEAS_RUNNING) {
        int bar = (int)(40 * measure_progress(&d->meas));
        printf(">> %s\n[", measure_prompt(&d->meas));
        for (int i = 0; i < 40; i++) putchar(i < bar ? '#' : '.');
        printf("]   (B = cancel)\n");
        return;
    }
    if (d->meas.state != MEAS_DONE) {
        printf(d->needs_reconnect ? "Reconnect the controller (- or detach it) and reopen it to measure.\n"
                                  : "Press A to measure drift (about 20 seconds, guided).\n");
        return;
    }
    const float worst = measure_worst(&d->meas, d->spi.use);
    printf("Last measurement: largest movement with the stick released = %.1f%%\n", 100 * worst);
    if (worst <= 0.0f)
        printf("No drift outside the current dead zone. Nothing to change.\n");
    else if (d->rec_dz >= dz_max_allowed(range))
        printf("VERY large drift: even the safe maximum (%u) cannot hide it. Replace the stick.\n", dz_max_allowed(range));
    else if (dz_percent(d->rec_dz, range) >= 100 * DZ_HARDWARE_FRACTION)
        printf("Recommended: %u (%.1f%%). That is a lot: consider replacing the stick.\n", d->rec_dz, dz_percent(d->rec_dz, range));
    else
        printf("Recommended: %u (%.1f%% of stick travel)\n", d->rec_dz, dz_percent(d->rec_dz, range));
}

static void draw_detail(const Detail *d, const HidAnalogStickState st[2]) {
    const u16 range = pad_range(&d->spi);
    at(1, 1);
    printf("%s %s - measure and fix stick drift\n", APP_NAME, VERSION);
    printf("%s   serial: %s\n", d->pad.label, d->pad.serial[0] ? d->pad.serial : "?");
    printf("--------------------------------------------------------------------------------\n");
    static const char *kName[2] = {"Left stick", "Right stick"};
    static const char *kShort[2] = {"Left stick", "Right stick"};
    for (int i = 0; i < 2; i++) {
        if (!d->spi.use[i]) continue;
        const StickCal *c = &d->spi.cal[i];
        printf("%s: %s calibration, center %u/%u, min travel %u%s\n", kShort[i],
               d->spi.cal_is_user[i] ? "user" : "factory", c->x_center, c->y_center,
               calib_min_range(c), d->spi.cal_ok[i] ? "" : "  (INVALID)");
    }
    printf("Dead zone stored in controller: %u / %u  (%.1f%% of travel)", params_get_deadzone(d->spi.params[0]),
           params_get_deadzone(d->spi.params[1]), dz_percent(cur_dz(d), range));
    if (d->bk.ok) printf("   original: %u", backup_deadzone(&d->bk, 0));
    if (d->pad.type == HidsysUniquePadType_FullKeyController) printf("\n(Pro Controller: the value applies to both sticks)");

    const bool single = d->spi.use[0] != d->spi.use[1];
    for (int i = 0; i < 2; i++)
        if (single ? d->spi.use[i] : true) draw_grid(9, single ? 6 : (i ? 44 : 6), kName[i], st[i]);

    at(23, 1);
    printf("--------------------------------------------------------------------------------\n");
    draw_measure_status(d, range);
    at(28, 1);
    printf("New dead zone: %u (%.1f%%)    Left/Right: -%d/+%d    L/R: -%d/+%d\n", d->new_dz,
           dz_percent(d->new_dz, range), DZ_STEP_SMALL, DZ_STEP_SMALL, DZ_STEP_BIG, DZ_STEP_BIG);
    printf("--------------------------------------------------------------------------------\n");
    printf("A measure  X write  Y restore original  - disconnect  B back  + exit\n");
    if (!d->can_write) printf("(Writing disabled for this controller: measure only)\n");
    if (d->locked) printf("(Writing LOCKED after an error: press Y to restore)\n");
    printf("\n%s\n", g_msg);
}

static void draw_list(const PadEntry *pads, int n, int sel) {
    printf("%s %s - measure and fix stick drift\n", APP_NAME, VERSION);
    printf("--------------------------------------------------------------------------------\n");
    printf("Pick the controller that drifts (Up/Down, then A).  + = exit\n\n");
    if (n == 0) printf("  No controllers connected.\n");
    for (int i = 0; i < n; i++) printf(" %s %s\n", i == sel ? ">" : " ", pads[i].label);
    printf("\nOfficial Joy-Con and Pro Controller only. ONLY the dead zone is changed.\n");
    printf("A backup is saved to " STICKFIX_DIR " first.\n");
    printf("Use the D-pad: the drifting stick is never used for menus.\n\n%s\n", g_msg);
}

static u16 clamp_dz(int v, u16 range) {
    const int hi = dz_max_allowed(range);
    if (v > hi) v = hi;
    if (v < (int)DZ_MIN_ALLOWED) v = DZ_MIN_ALLOWED;
    return (u16)v;
}

// Detail-screen buttons. Returns the next screen. One action per frame (else-if chain).
static Screen detail_input(Detail *d, u64 down) {
    const u16 range = pad_range(&d->spi);
    if (d->meas.state == MEAS_RUNNING) {
        if (down & HidNpadButton_B) d->meas.state = MEAS_IDLE;
        return SCR_DETAIL;
    }
    if (down & HidNpadButton_A) {
        if (d->needs_reconnect) snprintf(g_msg, sizeof g_msg, "Reconnect the controller first, then reopen it from the list.");
        else { measure_start(&d->meas); g_msg[0] = '\0'; }
    } else if (down & HidNpadButton_Left) {
        d->new_dz = clamp_dz(d->new_dz - DZ_STEP_SMALL, range);
    } else if (down & HidNpadButton_Right) {
        d->new_dz = clamp_dz(d->new_dz + DZ_STEP_SMALL, range);
    } else if (down & (HidNpadButton_L | HidNpadButton_LeftSL | HidNpadButton_RightSL)) {
        d->new_dz = clamp_dz(d->new_dz - DZ_STEP_BIG, range);
    } else if (down & (HidNpadButton_R | HidNpadButton_LeftSR | HidNpadButton_RightSR)) {
        d->new_dz = clamp_dz(d->new_dz + DZ_STEP_BIG, range);
    } else if (down & HidNpadButton_X) {
        if (!d->can_write) snprintf(g_msg, sizeof g_msg, "Writing is disabled for this controller.");
        else if (d->locked) snprintf(g_msg, sizeof g_msg, "Writing locked: press Y to restore.");
        else { d->confirm_dz = d->new_dz; return SCR_CONFIRM_WRITE; }
    } else if (down & HidNpadButton_Y) {
        if (!d->bk.ok) snprintf(g_msg, sizeof g_msg, "There is no valid backup for this controller.");
        else return SCR_CONFIRM_RESTORE;
    } else if (down & HidNpadButton_Minus) {
        Result rc = hidsysDisconnectUniquePad(d->pad.upid);
        snprintf(g_msg, sizeof g_msg, R_SUCCEEDED(rc) ? "Controller disconnected. Press a button on it to reconnect."
                                                      : "If it is attached to the console, slide it off and back on.");
        return SCR_LIST;
    } else if (down & HidNpadButton_B) {
        g_msg[0] = '\0';
        return SCR_LIST;
    }
    return SCR_DETAIL;
}

static Screen confirm_input(Detail *d, Screen scr, u64 down) {
    const u16 range = pad_range(&d->spi);
    if (scr == SCR_CONFIRM_WRITE)
        printf("\n  Write dead zone %u (%.1f%%) to:\n  %s\n\n  Current value: %u. The original stays backed up on the SD card.\n",
               d->confirm_dz, dz_percent(d->confirm_dz, range), d->pad.label, cur_dz(d));
    else
        printf("\n  Restore the original dead zone (%u) on:\n  %s\n", backup_deadzone(&d->bk, 0), d->pad.label);
    printf("\n  Make sure it is charged (or attached). Do not disconnect it while writing.\n\n");
    printf("  A = yes      B = cancel\n");
    if (down & HidNpadButton_A) {
        status_screen("Writing to the controller... do not disconnect it.");
        Result rc = scr == SCR_CONFIRM_WRITE
                        ? dz_write(&d->pad, &d->spi, &d->bk, d->confirm_dz, &d->locked, g_msg, sizeof g_msg)
                        : dz_restore(&d->pad, &d->spi, &d->bk, &d->locked, g_msg, sizeof g_msg);
        if (R_SUCCEEDED(rc) || d->locked) d->needs_reconnect = true;
        d->meas.state = MEAS_IDLE;
        return SCR_DETAIL;
    }
    return (down & HidNpadButton_B) ? SCR_DETAIL : scr;
}

int main(void) {
    consoleInit(NULL);
    padConfigureInput(8, HidNpadStyleSet_NpadStandard);
    PadState nav;
    padInitializeAny(&nav);

    Result rc1 = hidsysInitialize(), rc2 = hiddbgInitialize();
    if (R_FAILED(rc1) || R_FAILED(rc2))
        snprintf(g_msg, sizeof g_msg, "Could not open hid:sys (0x%x) / hid:dbg (0x%x).", rc1, rc2);

    static PadEntry pads[MAX_PADS];
    static Detail det;
    int n = 0, sel = 0, frame = 0;
    Screen scr = SCR_LIST;

    while (appletMainLoop()) {
        padUpdate(&nav);
        const u64 down = padGetButtonsDown(&nav);
        if (down & HidNpadButton_Plus) break;
        consoleClear();

        if (scr == SCR_LIST) {
            if (frame++ % 30 == 0 && R_SUCCEEDED(rc1)) n = pads_enumerate(pads, MAX_PADS);
            if (sel >= n) sel = n ? n - 1 : 0;
            if (down & HidNpadButton_Up) sel = sel > 0 ? sel - 1 : sel;
            else if (down & HidNpadButton_Down) sel = sel + 1 < n ? sel + 1 : sel;
            else if ((down & HidNpadButton_A) && n > 0 && R_SUCCEEDED(rc2) && open_detail(&det, &pads[sel])) scr = SCR_DETAIL;
            if (scr == SCR_LIST) draw_list(pads, n, sel);
        } else if (scr == SCR_DETAIL) {
            HidAnalogStickState st[2];
            read_sticks(&det, st);
            const MeasState before = det.meas.state;
            measure_update(&det.meas, st, det.spi.use);
            if (before == MEAS_RUNNING && det.meas.state == MEAS_DONE) finish_measure(&det);
            scr = detail_input(&det, down);
            if (scr == SCR_DETAIL) draw_detail(&det, st);
            if (scr == SCR_LIST) { det.meas.state = MEAS_IDLE; frame = 0; }
        } else {
            scr = confirm_input(&det, scr, down);
        }
        consoleUpdate(NULL);
    }

    hiddbgExit();
    hidsysExit();
    consoleExit(NULL);
    return 0;
}
