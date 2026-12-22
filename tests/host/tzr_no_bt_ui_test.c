/* SPDX-License-Identifier: GPL-3.0-only */
/* LOOP.Y Flow 1.0.18 (owner 22.12.2026: no Bluetooth support for now): GLO's sections on the SMK-37 host harness
 * (smc_ui_test.c), built with X0X_TZR_NO_BT=0 and 1 (tzr_no_bt_ui_test.sh builds both). With 1, GLO lists no
 * BLUETOOTH, each section it lists opens as itself, and back comes to the same row; with 0, as DnBOX. PNGs in the
 * out dir: the GLO list, and the MIDI + CLOCK section. */
#define SMC_UI_MAIN tzr_no_bt_ui_unused_main
#include "smc_ui_test.c"

volatile uint8_t tzr_idle_pads, tzr_loop_bars, tzr_knob_sens = 1, tzr_play_note;   /* main_fm1.c's (GLO), not in this harness */

static int fails;
static void ok(int c, const char *what) { printf("%s %s\n", c ? "PASS" : "FAIL", what); fails += !c; }

int main(void)
{
    int i, n, bt = 0, right = 1, back = 1;
    int sec[6];
    setup(V_HOME, PART_909);
    ui.msg_until = 0;
    global_index();
    n = ui.list_n;
    for (i = 0; i < n; i++) {
        sec[i] = list_rows[i].kind == R_SECTION ? list_rows[i].a : -1;
        bt += sec[i] == 1;
        printf("  GLO row %d: %s\n", i, GLOBAL_SECTIONS[sec[i] >= 0 ? sec[i] : 0]);
    }
    ui_frame();
    shot("glo");
#if X0X_TZR_NO_BT
    ok(n == 5 && !bt, "GLO: five sections, and no BLUETOOTH");
#else
    ok(n == 6 && bt == 1, "GLO: six sections, BLUETOOTH among them (as DnBOX)");
#endif
    for (i = 0; i < n; i++) {                          /* each row opens its own section, and back comes to it */
        global_index();
        ui.list_sel = i;
        list_enter();
        right &= ui.glo_section == sec[i];
        if (i == 0) {
            ui_frame();
            shot("midi-clock");
        }
        global_back();
        back &= ui.glo_section == -1 && ui.list_sel == i;
    }
    ok(right, "each GLO row opens the section it names");
    ok(back, "back from a section comes to the same GLO row");
    close_overlay();
    printf("%s: %d failed\n", X0X_TZR_NO_BT ? "no Bluetooth" : "with Bluetooth", fails);
    return fails != 0;
}
