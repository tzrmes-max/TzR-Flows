/* Exercise production SMC navigation while a keyboard 303 step is held.
 * SMC must leave the keyboard part, page and temporary sound untouched. */
#include <stdint.h>
#include <stdio.h>

enum { V_PART, V_GEN, PART_303A = 2, PART_303B = 3, PART_909 = 0 };
static struct {
    uint8_t part, mixsel, view, outline_ok;
    int8_t held_step;
} ui;
static int page_part, cancel_count, cancel_part, cancel_page;
static int old_saved = 64, old_sounding = 92;
static struct { uint8_t part,mixsel,view,picked,pending,knob_i; } smc;
static int popup_count;
static void smc_ui_begin(int strip,int kind) { (void)strip;(void)kind;popup_count++; }
static int part_is_303(int part) { return part == PART_303A || part == PART_303B; }
/* LOOP.Y Flow: SMC skips a part the keyboard does not show (ui.c part_position in PART_ORDER
 * {909, 808, 303B, 303A, BREAK}; TZR_NPOS shown, 2 in the MIDI-only build). All shown by default. */
static int tzr_npos = 5;
#define TZR_NPOS tzr_npos
static int part_position(int part) { static const int pos[5] = {0, 1, 3, 2, 4}; return pos[part]; }
#include "smc_rearm.inc"
#include "smc_select_part.inc"

static int fails;
#define CHECK(ok, label) do { if (!(ok)) { fprintf(stderr, "FAIL %s\n", label); fails++; } } while (0)
int main(void)
{
    ui.part = PART_303A;
    ui.mixsel = PART_303A;
    ui.view = V_PART;
    ui.held_step = 0;
    page_part = PART_303A;
    smc.view = V_PART; smc.part = PART_303A; smc.picked = 0xff;
    smc_select_part(PART_303B);
    CHECK(cancel_count == 0 && cancel_part == 0 && cancel_page == 0,
          "SMC navigation never cancels the keyboard held step");
    CHECK(old_sounding == 92 && old_saved == 64, "keyboard temporary 303 sound remains held");
    CHECK(ui.part == PART_303A && ui.mixsel == PART_303A && page_part == PART_303A && ui.held_step == 0,
          "keyboard part, selection, page and held step remain unchanged");
    CHECK(smc.part == PART_303B && smc.mixsel == PART_303B && popup_count == 1 && smc.pending == 0xff && !smc.picked,
          "SMC selects its own destination and refreshes its popup");

    ui.held_step = 1;
    smc_select_part(PART_303B);
    CHECK(cancel_count == 0 && ui.held_step == 1, "selecting the same part leaves its held step active");

    ui.part = PART_303A;
    ui.view = V_GEN;
    ui.held_step = 2;
    page_part = PART_303A;
    smc.view = V_GEN;
    smc_select_part(PART_909);
    CHECK(cancel_count == 0 && ui.held_step == 2 && page_part == PART_303A && old_sounding == 92,
          "GEN to drum SMC navigation preserves keyboard held sound and owner");
    CHECK(ui.view == V_GEN && ui.part == PART_303A, "keyboard GEN view remains unchanged");
    CHECK(smc.view == V_PART && smc.part == PART_909 && smc.mixsel == PART_909, "SMC GEN to drum opens its own part view");

    tzr_npos = 2;                                   /* LOOP.Y Flow MIDI-only: the basses are hidden */
    popup_count = 0;
    smc_select_part(PART_303A);
    CHECK(smc.part == PART_909 && smc.mixsel == PART_909 && smc.view == V_PART && popup_count == 0,
          "SMC does not select a part the keyboard hides (LOOP.Y Flow: 303A/303B in the MIDI-only build)");
    smc_select_part(1);
    CHECK(smc.part == 1 && smc.mixsel == 1 && popup_count == 1, "SMC still selects a shown part (808)");
    puts(fails ? "smc_part_select: failed" : "smc_part_select: ok");
    return fails != 0;
}
