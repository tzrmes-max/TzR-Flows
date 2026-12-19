/* SPDX-License-Identifier: GPL-3.0-only */
/* Project staging against real settings, descriptors, compression and A/B NOR
 * storage. Audio/UI ownership is covered by the runtime tests; no DSP or
 * project defaults are reimplemented here. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../firmware/src/app/plat.h"

static uint8_t nor[0x100000], protected_flash[sizeof nor], before_flash[sizeof nor];
static unsigned checks, failures, erases, programs, saves;
static const char *test_name;
static int settings_read_failure = -1; /* byte address; -2 fails every settings read */
static int cut_before_object = -1;

static void expect(int ok, const char *what, int line)
{
    checks++;
    if (!ok) {
        fprintf(stderr, "%s:%d: %s: %s\n", __FILE__, line, test_name, what);
        failures++;
    }
}
#define CHECK(x) expect(!!(x), #x, __LINE__)
#define REQUIRE(x) do { int required_ok = !!(x); expect(required_ok, #x, __LINE__); if (!required_ok) exit(2); } while (0)

/* The six project objects are writable. The panel object, owner tag, BT
 * identity/calibration, all sample slots and every other byte are protected. */
static int project_range(uint32_t off, uint32_t n)
{
    return (off >= 0x9D000u && off <= 0xA5000u && n <= 0xA5000u - off) ||
           (off >= 0xA7000u && off <= 0xAB000u && n <= 0xAB000u - off);
}
static int st_read(uint32_t off, void *dst, uint32_t n)
{
    if ((settings_read_failure == -2 && off >= 0x9D000u && off < 0x9F000u) ||
        (settings_read_failure >= 0 && off <= (uint32_t)settings_read_failure &&
         (uint32_t)settings_read_failure - off < n))
        return -1;
    if (off > sizeof nor || n > sizeof nor - off)
        return -1;
    memcpy(dst, nor + off, n);
    return 0;
}
static int st_erase(uint32_t off)
{
    REQUIRE(!(off & 4095u) && project_range(off, 4096u));
    erases++;
    memset(nor + off, 0xFF, 4096u);
    return 0;
}
static int st_prog(uint32_t off, const void *src, uint32_t n)
{
    const uint8_t *p = src;
    uint32_t i;
    REQUIRE((off & 255u) + n <= 256u && project_range(off, n));
    programs++;
    for (i = 0; i < n; i++)
        nor[off + i] &= p[i];
    return 0;
}
#include "../../firmware/src/storage.c"
#define SMP_USER_XIP(k) (nor + SMP_USER_OFF(k))
#include "../../firmware/src/app/slots.c"
/* Device alias: project objects are built in the store buffer (x0x.c). */
#define PROJECT_IO_BUFFER st_buf
#include "../../firmware/src/app/project.c"

int plat_store_load(uint32_t obj, void *dst, uint32_t max)
{
    REQUIRE((obj & 0x7FFFFFFFu) < OBJ_NOBJ && (obj & 0x7FFFFFFFu) != OBJ_PANEL);
    return st_load(obj, dst, max);
}
int plat_store_save(uint32_t obj, const void *src, uint32_t len)
{
    REQUIRE(obj < OBJ_NOBJ && obj != OBJ_PANEL);
    if ((int)obj == cut_before_object) return -1;
    saves++;
    return st_save(obj, src, len);
}
void plat_midi_out(uint32_t pkt)
{
    (void)pkt;
    REQUIRE(0);                         /* project storage must not send MIDI */
}
int plat_midi_passed(uint32_t mark) { (void)mark; return 1; }

static project_t before_project, saved_project;
static seq_t before_seq;
static uint32_t before_length;
static unsigned before_erases, before_programs, before_saves;

static void snapshot(void)
{
    memcpy(&before_project, &proj, sizeof proj);
    memcpy(&before_seq, &seq, sizeof seq);
    memcpy(before_flash, nor, sizeof nor);
    before_length = packed_len;
    before_erases = erases;
    before_programs = programs;
    before_saves = saves;
}
static void check_protected_flash(void)
{
    unsigned k;
    CHECK(!memcmp(nor, protected_flash, 0x9D000u));
    CHECK(!memcmp(nor + 0xA5000u, protected_flash + 0xA5000u, 0x2000u));
    CHECK(!memcmp(nor + 0xAB000u, protected_flash + 0xAB000u, sizeof nor - 0xAB000u));
    for (k = 0; k < SMP_USER_SLOTS; k++) {
        smp_user_scan(k);
        CHECK(usr_nz[k] == k + 2u);
        CHECK(!memcmp(smp_user_xip(k), protected_flash + SMP_USER_OFF(k), SMP_USER_SIZE(k)));
    }
}
static void check_no_writes(void)
{
    CHECK(erases == before_erases && programs == before_programs && saves == before_saves);
    CHECK(!memcmp(nor, before_flash, sizeof nor));
    check_protected_flash();
}
static void check_live_unchanged(void)
{
    CHECK(!memcmp(&proj, &before_project, sizeof proj));
    CHECK(!memcmp(&seq, &before_seq, sizeof seq));
    CHECK(packed_len == before_length);
    CHECK(project_mem_pct() == (int)((before_length * 100u + STREAM_CAP - 1u) / STREAM_CAP));
    check_no_writes();
}
static void set_runtime(void)
{
    static const uint8_t ch[NPARTS] = {9, 10, 1, 2, 3};
    unsigned p;
    memset(&seq, 0, sizeof seq);
    for (p = 0; p < NPARTS; p++)
        seq.ch[p] = ch[p];
    seq.bpm = 125.0f;
    seq.accent_q7 = 88;
    seq.send_clock = 1;
    seq.clk_src = SEQ_CLK_AUTO;
}
static void fixture(const char *name)
{
    uint32_t i, k;
    test_name = name;
    settings_read_failure = -1;
    memset(nor, 0xFF, sizeof nor);
    /* Distinct retained data, including bytes beyond each sample's used data. */
    for (i = 0; i < sizeof nor; i++)
        if (!project_range(i, 1))
            nor[i] = (uint8_t)(i * 37u + (i >> 8) * 13u + 11u);
    for (k = 0; k < SMP_USER_SLOTS; k++) {
        smp_user_hdr_t h;
        memset(&h, 0, sizeof h);
        h.magic = SMP_USER_MAGIC;
        h.version = 1;
        h.nz = (uint8_t)(k + 2u);
        memcpy(h.name, "KEEP001", 8);
        h.name[6] = (char)('1' + k);
        h.data_len = 8192u;
        h.crc = st_crc32(nor + SMP_USER_OFF(k) + SMP_USER_DATA, h.data_len);
        for (i = 0; i < h.nz; i++) {
            h.zone[i].off = i * 1024u;
            h.zone[i].n = 2048u;
            h.zone[i].le = 2048u;
            h.zone[i].rate = (k + 1u) * 32768u;
            h.zone[i].root16 = (int16_t)(48u * 16u + k);
            h.zone[i].pred = (int16_t)(i * 113u);
            h.zone[i].idx = (uint8_t)(i + 3u);
            h.zone[i].hi = 127u;
            h.zone[i].looped = 1;
        }
        memcpy(nor + SMP_USER_OFF(k), &h, sizeof h);
    }
    memcpy(protected_flash, nor, sizeof nor);
    erases = programs = saves = 0;
    cut_before_object = -1;
    memset(stored_known, 0, sizeof stored_known);
    memset(stored_hash, 0, sizeof stored_hash);
    project_incompatible = 0; /* a new simulated boot, not an accepted old project */
    settings_read_failed = settings_load_failed = device_bt_pending = 0;
    memset(&proj, 0, sizeof proj);
    proj.set.bt = PROJ_DEVICE_BT | PROJ_BT_CLK_IN;
    project_defaults();
    set_runtime();
    memset(&project_stage, 0xA5, sizeof project_stage);
    packed_len = 1234u;
    check_protected_flash();
}

static void test_defaults(void)
{
    sound_t factory_sound;
    unsigned p, b, s, k;
    static const uint8_t clip[12] = {11, 0, 0, 0, 0, 0, 9, 0, 4, 0, 0, 0};   /* LOOP.Y Flow 1.0.15: channel 11 */
    static const uint8_t break_defaults[BRK_NSET] = {25, 60, 20, 50, 10, 0, 5, 0, 2, 0, 2, 2};
    fixture("complete reset defaults");
    memset(&proj, 0xA5, sizeof proj);
    proj.set.bt = PROJ_DEVICE_BT | PROJ_BT_CLK_IN | (SEQ_CLK_EXT << 1);
    snapshot();
    project_reset_stage();
    check_live_unchanged();
    CHECK(project_validate_stage() == 0);
    CHECK(project_stage.set.magic == PROJ_MAGIC && project_stage.set.format == PROJ_FORMAT);
    CHECK(project_stage.set.palette == 1 && project_stage.set.keyled == 1);
    CHECK(project_stage.set.bpm_x10 == 1250 && project_stage.set.accent_q7 == 88);
    CHECK(project_stage.set.clk_out == 1 && !project_stage.set.notes_out);
    CHECK(project_stage.set.bt == (PROJ_DEVICE_BT | PROJ_BT_CLK_IN));
    CHECK(project_stage.set.stereo == PROJ_STEREO && project_stage.set.snd_rev == PROJ_SND_REV);
    CHECK(!project_stage.set.keysound && !project_stage.set.autosave_off &&
          !project_stage.set.out_loud && !project_stage.set.usb_full && !PROJ_QMUTE_OF(&project_stage.set));
    CHECK(!memcmp(&project_stage.set.ck_ch, clip, sizeof clip));
    for (p = 0; p < NPARTS; p++)
        CHECK(!project_stage.set.midi_ch[p]);
    engine_sound_defaults(&factory_sound);
    CHECK(!memcmp(&project_stage.sound, &factory_sound, sizeof factory_sound));
    for (p = 0; p < NPAT; p++) {
        const pattern_t *pat = &project_stage.pat[p];
        CHECK(!pat->swing);
        for (b = 0; b < NKIT; b++) {
            CHECK(pat->drum[b].len == 16 && pat->drum[b].rate == RATE_16);
            for (k = 0; k < NDRUM; k++)
                CHECK(!sm_any(pat->drum[b].hit[k]));
            CHECK(!sm_any(pat->drum[b].accent));
        }
        for (b = 0; b < NBASS; b++) {
            const bpart_t *bp = &pat->bass[b];
            CHECK(bp->len == 16 && bp->rate == RATE_16 && bp->dir == DIR_FWD && bp->transpose == 24);
            CHECK(bp->gen.density == 70 && bp->gen.accent == 40 && bp->gen.slide == 25);
            CHECK(bp->gen.oct_range == 2 && bp->gen.root == 9 && bp->gen.scale == 0);
            CHECK(bp->gen.base_oct == b + 1u && !bp->gen.mutate_bars);
            CHECK(bp->gen.seed == (b ? 0x5A1u + p * 613u : 0x3B0u + p * 977u));
            for (s = 0; s < NSTEPS; s++) {
                CHECK(bp->step[s].note == (b ? 45 : 33));
                CHECK(bp->step[s].flags == G_REST && !bp->step[s].velocity);
            }
        }
        CHECK(!pat->brk.steps && !pat->brk.rate && !pat->brk.slot_a && pat->brk.slot_b == 1);
        for (k = 0; k < BRK_NSET; k++)
            CHECK(pat->brk.set[k] == break_defaults[k]);
        for (s = 0; s < 16; s++)
            CHECK(!pat->brk.slice[s]);
    }
    for (p = 0; p < sizeof project_stage.arr; p++)
        CHECK(!((const uint8_t *)&project_stage.arr)[p]);
    project_commit_stage();
    CHECK(proj.set.bt == (PROJ_DEVICE_BT | PROJ_BT_CLK_IN));
    CHECK(!memcmp(&proj, &project_stage, sizeof proj));
    CHECK(!memcmp(&seq, &before_seq, sizeof seq));
    CHECK(project_mem_pct() > 0 && project_mem_pct() < 100);
    check_no_writes();
}

static void musical_fixture(void)
{
    unsigned p;
    proj.set.palette = 4;
    proj.set.ck_ch = 15;
    proj.sound.v[T_303][1][0] = 1;
    engine_bass_sound_refresh(&proj.sound, 1); /* changed macro also updates its revision-13 identity */
    for (p = 0; p < NPAT; p++) {
        proj.pat[p].drum[1].len = NSTEPS;
        sm_set(proj.pat[p].drum[1].hit[10], (int)((p * 7u) % NSTEPS));
        proj.pat[p].bass[1].step[63].note = (uint8_t)(40u + p);
        proj.pat[p].bass[1].step[63].flags = G_NOTE | BS_ACCENT | BS_SLIDE;
        proj.pat[p].bass[1].step[63].velocity = (uint8_t)(96u + p);
        proj.pat[p].brk.slot_a = 2;
        proj.pat[p].brk.slot_b = 7;
        proj.pat[p].brk.slice[15] = 8;
    }
    proj.arr.song.len = NSONG;
    proj.arr.song.bar[NSONG - 1].pat[PART_303B] = NPAT - 1;
    proj.arr.song.bar[NSONG - 1].mute = 0xFF;
    proj.arr.lane[NLANE - 1].used = 1;
    proj.arr.lane[NLANE - 1].pat = NPAT - 1;
    proj.arr.lane[NLANE - 1].part = PART_303B;
    proj.arr.lane[NLANE - 1].t = T_303;
    proj.arr.lane[NLANE - 1].v = 1;
    proj.arr.lane[NLANE - 1].i = 0;
    memset(proj.arr.lane[NLANE - 1].val, MOT_NONE, NSTEPS);
    proj.arr.lane[NLANE - 1].val[NSTEPS - 1] = engine_param(T_303, 1, 0)->max;
}

static void test_save_export_load(void)
{
    uint8_t h[PROJECT_FILE_HDR];
    unsigned n;
    fixture("save/export/load preserve samples and live data");
    musical_fixture();
    seq.bpm = 173.2f;
    seq.accent_q7 = 127;
    seq.send_clock = 0;
    seq.send_notes = 1;
    proj.set.bt = (uint8_t)((proj.set.bt & ~PROJ_BT_CLK_MASK) | (SEQ_CLK_EXT << 1));
    seq.clk_src = SEQ_CLK_AUTO;        /* clip mode's temporary override must not replace the stored preference */
    seq.ch[0] = SEQ_CH_OFF;
    seq.ch[1] = 15;
    snapshot();
    project_capture_stage();
    project_file_header(h);
    CHECK(project_file_validate(h) == 0);
    check_live_unchanged();
    CHECK(project_stage.set.bpm_x10 == 1732 && project_stage.set.accent_q7 == 127);
    CHECK(project_stage.set.midi_ch[0] == 17 && project_stage.set.midi_ch[1] == 16);
    CHECK(!project_stage.set.clk_out && project_stage.set.notes_out);
    CHECK(PROJ_CLK_SRC(project_stage.set.bt) == SEQ_CLK_EXT);
    CHECK(!memcmp(&project_stage.sound, &proj.sound, sizeof proj - offsetof(project_t, sound)));
    CHECK(project_save() == 0);
    CHECK(!memcmp(&seq, &before_seq, sizeof seq));
    CHECK(!memcmp(&proj.sound, &before_project.sound, sizeof proj - offsetof(project_t, sound)));
    CHECK(!memcmp(&proj, &project_stage, sizeof proj));
    check_protected_flash();
    memcpy(&saved_project, &proj, sizeof proj);
    n = saves;
    snapshot();
    CHECK(project_save() == 0);
    CHECK(saves == n);
    check_live_unchanged();

    /* Staging a stored project is read-only even when the live project has
     * diverged. Applying it preserves this keyboard's Bluetooth role bits. */
    proj.set.palette = 0;
    proj.set.bt &= (uint8_t)~PROJ_DEVICE_BT;
    proj.pat[0].bass[0].step[0].note = 111;
    seq.bpm = 99.9f;
    packed_len = 2031u;
    snapshot();
    CHECK(project_load_stage() == 0);
    CHECK(!memcmp(&project_stage, &saved_project, sizeof saved_project));
    check_live_unchanged();
    project_commit_stage();
    saved_project.set.bt &= (uint8_t)~PROJ_DEVICE_BT;
    CHECK(!memcmp(&proj, &saved_project, sizeof proj));
    CHECK(!memcmp(&seq, &before_seq, sizeof seq));
    check_no_writes();
}

static void test_file_rejection(void)
{
    uint8_t h[PROJECT_FILE_HDR], wrong[PROJECT_FILE_HDR];
    static const unsigned words[] = {0, 4, 8, 16, 20, 24, 28};
    unsigned k;
    fixture("file identity, length, revision and CRC rejection");
    musical_fixture();
    project_capture_stage();
    project_file_header(h);
    snapshot();
    CHECK(get32(h) == 0x50583058u && get32(h + 4) == 1u);
    CHECK(get32(h + 8) + PROJECT_FILE_HDR == PROJECT_FILE_SIZE);
    CHECK(project_file_validate(h) == 0);
    for (k = 0; k < sizeof words / sizeof words[0]; k++) {
        memcpy(wrong, h, sizeof wrong);
        wrong[words[k]] ^= 1;
        CHECK(project_file_validate(wrong) == -1);
        check_live_unchanged();
    }
    memcpy(wrong, h, sizeof wrong);
    wrong[12] ^= 1;
    CHECK(project_file_validate(wrong) == -4);
    project_stage.pat[NPAT - 1].bass[1].step[NSTEPS - 1].velocity ^= 1;
    CHECK(project_file_validate(h) == -4);
    check_live_unchanged();
}

typedef struct { size_t offset; unsigned bytes; uint32_t value; } invalid_t;
#define BAD8(field, value) {offsetof(project_t, field), 1, value}
#define BAD16(field, value) {offsetof(project_t, field), 2, value}
static void test_semantic_rejection(void)
{
    static const invalid_t invalid[] = {
        BAD8(set.palette, 6), BAD8(set.keyled, 3), BAD8(set.clk_out, 2), BAD8(set.notes_out, 2),
        BAD16(set.bpm_x10, 199), BAD16(set.bpm_x10, 2751), BAD8(set.accent_q7, 128),
        BAD8(set.keysound, 2), BAD8(set.autosave_off, 2), BAD8(set.out_loud, 2), BAD8(set.usb_full, 2),
        BAD8(set.bt, 0), BAD8(set.bt, 0xC8), BAD8(set.bt, 14), BAD8(set.ck_ch, 1),
        BAD8(set.ck_root, 12), BAD8(set.ck_rate, 13), BAD8(set.midi_ch[4], 18),
        BAD8(pat[31].swing, 101), BAD8(pat[31].drum[1].len, 0), BAD8(pat[31].drum[1].len, 65),
        BAD8(pat[31].drum[1].rate, NRATES), BAD8(pat[31].bass[1].len, 0),
        BAD8(pat[31].bass[1].dir, NDIRS), BAD8(pat[31].bass[1].transpose, 49),
        BAD8(pat[31].bass[1].gen.density, 101), BAD8(pat[31].bass[1].gen.oct_range, 0),
        BAD8(pat[31].bass[1].gen.scale, TB3PO_NSCALES), BAD8(pat[31].bass[1].step[63].flags, 3),
        BAD8(pat[31].bass[1].step[63].flags, 16), BAD8(pat[31].bass[1].step[63].note, 128),
        BAD8(pat[31].bass[1].step[63].velocity, 128), BAD8(pat[31].brk.set[BRK_PHRASE], 255),
        BAD8(pat[31].brk.slice[15], 33), BAD8(pat[31].brk.slice_mode, 16), BAD16(arr.song.len, NSONG + 1),
        BAD8(arr.song.bar[NSONG - 1].pat[PART_BRK], NPAT),
        BAD8(arr.lane[NLANE - 1].used, 2), BAD8(arr.lane[NLANE - 1].pat, NPAT),
        BAD8(arr.lane[NLANE - 1].part, NPARTS), BAD8(arr.lane[NLANE - 1].t, T_VEL + 1),
        BAD8(arr.lane[NLANE - 1].v, NVOICES_MAX), BAD8(arr.lane[NLANE - 1].i, NPARAMS_MAX),
        BAD8(arr.lane[NLANE - 1].val[NSTEPS - 1], 254), BAD8(sound.v[T_303][1][0], 254),
        BAD8(sound.v[T_FX][1][0], 128),
    };
    uint8_t h[PROJECT_FILE_HDR];
    unsigned k, b;
    fixture("CRC-valid unsafe values rejected before commit");
    musical_fixture();
    project_capture_stage();
    memcpy(&saved_project, &project_stage, sizeof saved_project);
    snapshot();
    CHECK(project_validate_stage() == 0);
    for (k = 0; k < sizeof invalid / sizeof invalid[0]; k++) {
        memcpy(&project_stage, &saved_project, sizeof project_stage);
        for (b = 0; b < invalid[k].bytes; b++)
            ((uint8_t *)&project_stage)[invalid[k].offset + b] = (uint8_t)(invalid[k].value >> (b * 8u));
        project_file_header(h);       /* correct CRC: this must be semantic rejection */
        int invalid_rc = project_file_validate(h);
        if (invalid_rc != -1 && invalid_rc != -9) {
            fprintf(stderr, "unsafe case %u (offset %zu) was accepted\n", k, invalid[k].offset);
            CHECK(0);
        }
        check_live_unchanged();
    }
    memcpy(&project_stage, &saved_project, sizeof project_stage);
    project_stage.arr.lane[0].used = 1;
    project_stage.arr.lane[0].part = PART_909;
    project_stage.arr.lane[0].t = T_PROB;
    project_stage.arr.lane[0].v = NDRUM - 1;
    memset(project_stage.arr.lane[0].val, MOT_NONE, NSTEPS);
    for (k = 0; k < PROB_NCOND; k++)
        project_stage.arr.lane[0].val[k] = (uint8_t)(PROB_COND + k);
    CHECK(project_validate_stage() == 0); /* all 1:2 through 8:8 conditions are valid */
    project_stage.arr.lane[0].val[63] = PROB_COND + PROB_NCOND;
    CHECK(project_validate_stage() == -1);
    project_stage.arr.lane[0].val[63] = MOT_NONE;
    project_stage.arr.lane[0].v = NDRUM;
    CHECK(project_validate_stage() == -1);
    /* T_VEL: drum strike velocity lanes (1..127); not for 303 parts. */
    memcpy(&project_stage, &saved_project, sizeof project_stage);
    project_stage.arr.lane[0].used = 1;
    project_stage.arr.lane[0].part = PART_909;
    project_stage.arr.lane[0].t = T_VEL;
    project_stage.arr.lane[0].v = (uint8_t)(PART_909 << 4 | (NDRUM - 1));
    project_stage.arr.lane[0].i = 0;
    memset(project_stage.arr.lane[0].val, MOT_NONE, NSTEPS);
    project_stage.arr.lane[0].val[0] = 1;
    project_stage.arr.lane[0].val[1] = 127;
    CHECK(project_validate_stage() == 0);
    project_stage.arr.lane[0].val[2] = 128;
    CHECK(project_validate_stage() == -1);
    project_stage.arr.lane[0].val[2] = MOT_NONE;
    project_stage.arr.lane[0].part = PART_303A;
    project_stage.arr.lane[0].v = (uint8_t)(PART_303A << 4);
    CHECK(project_validate_stage() == -1);
    check_live_unchanged();
}

static void test_storage_rejection(void)
{
    static const uint32_t objects[] = {OBJ_SET, OBJ_SOUND, OBJ_PAT0};
    uint8_t payload[PLAT_STORE_MAX];
    unsigned k;
    for (k = 0; k < sizeof objects / sizeof objects[0]; k++) {
        int n;
        fixture("truncated store leaves live project/settings/gauge intact");
        musical_fixture();
        REQUIRE(project_save() == 0);
        n = st_load(objects[k], payload, sizeof payload);
        REQUIRE(n > 16);
        /* A valid NOR CRC around a truncated project payload. Settings older
         * than 20 bytes are malformed; sound/stream lose their final byte. */
        REQUIRE(st_save(objects[k], payload, objects[k] == OBJ_SET ? 19u : (uint32_t)n - 1u) == 0);
        proj.set.palette = 0;
        proj.pat[NPAT - 1].bass[1].step[63].note = 19;
        seq.bpm = 231.0f;
        packed_len = 4321u;
        snapshot();
        if (objects[k] == OBJ_PAT0) {
            CHECK(project_load_stage() == 0);
            CHECK(project_stage.pat[NPAT - 1].bass[1].step[63].note != 19);
        } else CHECK(project_load_stage() < 0);
        check_live_unchanged();
    }
    fixture("corrupt stream payload leaves live project and samples intact");
    musical_fixture();
    REQUIRE(project_save() == 0);
    {
        int n = st_load(OBJ_PAT0, payload, sizeof payload);
        REQUIRE(n > (int)STREAM_HDR);
        payload[STREAM_HDR] ^= 0x40;
        REQUIRE(st_save(OBJ_PAT0, payload, (uint32_t)n) == 0);
    }
    snapshot();
    CHECK(project_load_stage() == 0); /* intact older A/B copy */
    CHECK(!memcmp(project_stage.pat, proj.pat, sizeof proj.pat));
    check_live_unchanged();
    fixture("empty storage leaves live project intact");
    musical_fixture();
    snapshot();
    CHECK(project_load_stage() < 0);
    check_live_unchanged();
}

/* Revision 13 is the sole accepted on-device format. Old, CRC-valid
 * objects must be rejected without touching live playback or sample slots. */
static void test_old_revision_rejection(void)
{
    static const uint8_t old_revisions[] = {1u, 2u, 3u, 6u, 10u, 11u, 12u};
    uint8_t payload[PLAT_STORE_MAX];
    unsigned k;
    for (k = 0; k < sizeof old_revisions / sizeof old_revisions[0]; k++) {
        int n;
        fixture("old sound revisions cannot stage into revision 13");
        musical_fixture();
        REQUIRE(project_save() == 0);
        n = st_load(OBJ_SET, payload, sizeof payload);
        REQUIRE(n == (int)(4u + sizeof(settings_t)));
        payload[4u + offsetof(settings_t, snd_rev)] = old_revisions[k];
        REQUIRE(st_save(OBJ_SET, payload, (uint32_t)n) == 0);
        snapshot();
        CHECK(project_load_stage() == -9);
        check_live_unchanged();
    }
    for (k = 0; k < sizeof old_revisions / sizeof old_revisions[0]; k++) {
        int n;
        fixture("old stream revisions cannot stage into revision 13");
        musical_fixture();
        REQUIRE(project_save() == 0);
        n = st_load(OBJ_PAT0, payload, sizeof payload);
        REQUIRE(n > (int)STREAM_HDR);
        put32(payload, old_revisions[k]);
        REQUIRE(st_save(OBJ_PAT0, payload, (uint32_t)n) == 0);
        snapshot();
        CHECK(project_load_stage() == -9);
        check_live_unchanged();
    }
}

static uint32_t random_state = 0x1C0369E7u;
static uint32_t next_random(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}
static void fill_capacity(project_t *p)
{
    unsigned k, b, v, i;
    for (k = 0; k < NPAT; k++) {
        for (b = 0; b < NKIT; b++) {
            for (v = 0; v < NDRUM; v++)
                for (i = 0; i < NSW; i++)
                    p->pat[k].drum[b].hit[v][i] = next_random();
            for (i = 0; i < NSW; i++)
                p->pat[k].drum[b].accent[i] = next_random();
        }
        for (b = 0; b < NBASS; b++)
            for (i = 0; i < NSTEPS; i++) {
                p->pat[k].bass[b].step[i].note = (uint8_t)(next_random() % 128u);
                p->pat[k].bass[b].step[i].velocity = (uint8_t)(next_random() % 128u);
                p->pat[k].bass[b].step[i].flags = (uint8_t)((next_random() % 3u) | ((next_random() & 3u) << 2));
            }
    }
    for (k = 0; k < NLANE; k++) {
        lane_t *l = &p->arr.lane[k];
        l->used = 1;
        l->pat = (uint8_t)(k % NPAT);
        l->part = (uint8_t)(k / NPAT);
        l->t = T_MIX;
        l->v = l->part;
        l->i = MX_LEVEL;
        for (i = 0; i < NSTEPS; i++)
            l->val[i] = (uint8_t)(next_random() % 128u);
    }
}
static void test_capacity_rejection(void)
{
    uint8_t h[PROJECT_FILE_HDR];
    fixture("capacity rejected before any flash write");
    musical_fixture();
    REQUIRE(project_save() == 0);
    memcpy(&saved_project, &proj, sizeof saved_project);
    project_capture_stage();
    fill_capacity(&project_stage);
    snapshot();
    CHECK(project_validate_stage() == -7);
    project_file_header(h);
    CHECK(project_file_validate(h) == -7);
    check_live_unchanged();
    memcpy(&proj, &project_stage, sizeof proj);
    snapshot();
    CHECK(project_save() == -7);
    check_live_unchanged();
    /* The previously saved project is still readable after the rejected save. */
    memset(stored_known, 0, sizeof stored_known);
    CHECK(project_load_stage() == 0);
    CHECK(!memcmp(&project_stage, &saved_project, sizeof saved_project));
    check_live_unchanged();
}


/* A read error must never turn stored settings into first-boot defaults.
 * Real A/B NOR, project load/save and the independent Bluetooth flush share
 * this test; removing either write guard destroys the saved payload. */
static void test_settings_read_retry(void)
{
    for (int fault = 0; fault < 4; ++fault) {
        fixture("settings I/O failure retains bytes until controlled retry");
        REQUIRE(project_save() == 0);
        proj.set.palette = 4;
        proj.set.ck_x2 = 17;
        REQUIRE(project_save() == 0);
        settings_t original = proj.set, loaded, sentinel;
        st_hdr_t h;
        int cur = st_current(OBJ_SET, &h);
        REQUIRE(cur >= 0);
        project_device_bt_set(!(original.bt & 1u));
        uint8_t requested_bt = proj.set.bt;
        const int address[] = {-2, (int)st_sector(OBJ_SET, 0),
            (int)st_sector(OBJ_SET, 1),
            (int)(st_sector(OBJ_SET, (uint32_t)cur) + ST_PAYLOAD_OFF)};
        snapshot();
        settings_read_failure = address[fault];
        memset(&loaded, 0xA5, sizeof loaded);
        sentinel = loaded;
        CHECK(load_settings(&loaded) == -2);
        CHECK(!memcmp(&loaded, &sentinel, sizeof loaded));
        CHECK(project_device_bt_save() == -2);
        CHECK(project_device_bt_pending());
        CHECK(project_load() < 0);
        CHECK(project_save() == -8);
        check_no_writes();
        /* Only this explicit test action restores I/O. The queued flush must
         * re-read the saved object, patch bit 0 and retain every other byte. */
        settings_read_failure = -1;
        CHECK(project_device_bt_save() == 0);
        CHECK(!project_device_bt_pending());
        CHECK(project_save() == -8); /* live fallback defaults still need a validated LOAD */
        original.bt = (uint8_t)((original.bt & ~1u) | (requested_bt & 1u));
        CHECK(load_settings(&loaded) == 0);
        CHECK(!memcmp(&loaded, &original, sizeof loaded));
        CHECK(project_load() == 0);
        CHECK(!memcmp(&proj.set, &original, sizeof original));
        CHECK(project_save() == 0);
        check_protected_flash();
    }
    fixture("confirmed empty settings allow first-boot Bluetooth save");
    CHECK(project_load() < 0);
    project_device_bt_set(!(proj.set.bt & 1u));
    CHECK(project_device_bt_save() == 0);
    CHECK(!project_device_bt_pending());
    settings_t loaded;
    CHECK(load_settings(&loaded) == 0);
    CHECK((loaded.bt & 1u) == (proj.set.bt & 1u));
}

static void test_settings_damaged_and_busy(void)
{
    for (int damage = 0; damage < 2; ++damage) {
        fixture("readable damaged settings cannot authorize defaults writes");
        REQUIRE(project_save() == 0);
        proj.set.palette = 4;
        REQUIRE(project_save() == 0); /* both A/B payloads must exist */
        for (unsigned copy = 0; copy < 2; ++copy) {
            uint32_t base = st_sector(OBJ_SET, copy);
            if (damage) nor[base + ST_PAYLOAD_OFF] ^= 1u;
            else memset(nor + base, 0, sizeof(st_hdr_t));
        }
        project_device_bt_set(!(proj.set.bt & 1u));
        snapshot();
        settings_t loaded;
        /* Integration #790+#810: readable damage is -3 (not retryable I/O -2)
         * and is held as damaged storage (#810), so writes refuse with -9. */
        CHECK(load_settings(&loaded) == -3);
        CHECK(project_device_bt_save() == -3);
        CHECK(project_device_bt_pending());
        CHECK(project_load() == -3);
        CHECK(project_storage_unsupported() == 2);
        CHECK(project_save() == -9);
        CHECK(project_device_bt_save() == -9);
        CHECK(project_device_bt_pending());
        check_no_writes();
        /* Permanent damage needs explicit validated adoption, not a retry
         * that silently replaces the damaged bytes with boot defaults. */
        project_reset_stage();
        REQUIRE(project_validate_stage() == 0);
        project_commit_stage();
        CHECK(project_save() == 0);
    }
    fixture("busy settings read retains pending intent until unlock");
    REQUIRE(project_save() == 0);
    settings_t original = proj.set, loaded;
    project_device_bt_set(!(original.bt & 1u));
    original.bt ^= 1u;
    uint32_t cap;
    REQUIRE(store_stage_lock(&cap) != 0);
    snapshot();
    CHECK(load_settings(&loaded) == -8);
    CHECK(project_device_bt_save() == -8);
    CHECK(project_device_bt_pending());
    CHECK(project_save() == -8);
    check_no_writes();
    store_stage_unlock();
    CHECK(project_device_bt_save() == 0);
    CHECK(!project_device_bt_pending());
    CHECK(load_settings(&loaded) == 0);
    CHECK(!memcmp(&loaded, &original, sizeof loaded));
    CHECK(project_save() == 0);
}

static void test_settings_survive_sound_read_failure(void)
{
    fixture("sound read failure cannot overwrite successfully read settings");
    proj.set.palette = 4;
    REQUIRE(project_save() == 0);
    settings_t original = proj.set;
    snapshot();
    /* The current sound copy is readable; failure to inspect the other
     * header must not lead to persisting a whole-project fallback. */
    settings_read_failure = (int)st_sector(OBJ_SOUND, 1);
    CHECK(project_load() < 0);
    CHECK(project_save() == -8);
    settings_read_failure = -1;
    CHECK(project_load_stage() == 0);
    CHECK(project_save() == -8); /* staging alone does not adopt the project */
    check_no_writes();
    CHECK(project_load() == 0);
    CHECK(!memcmp(&proj.set, &original, sizeof original));
    CHECK(project_save() == 0);
}

/* A complete older stream must survive a cut after PAT0 commits, before PAT1.
 * Removing fallback or the damaged-data save latch breaks these assertions. */
static void test_interobject_power_cut(void)
{
    fixture("power cut between stream objects 1 and 2");
    musical_fixture();
    for (unsigned k = 0; k < NPAT; ++k) {
        for (unsigned b = 0; b < NKIT; ++b)
            for (unsigned v = 0; v < NDRUM; ++v)
                for (unsigned i = 0; i < NSW; ++i)
                    proj.pat[k].drum[b].hit[v][i] = next_random();
        for (unsigned b = 0; b < NBASS; ++b)
            for (unsigned i = 0; i < NSTEPS; ++i)
                proj.pat[k].bass[b].step[i] =
                    (bstep_t){next_random()%128u, G_NOTE, next_random()%128u};
        REQUIRE(measure_project(&proj, &packed_len) == 0);
        if (packed_len > 3u * (PLAT_STORE_MAX - 4u) - (STREAM_HDR - 4u)) break;
    }
    proj.pat[0].bass[0].step[0] = (bstep_t){48, G_NOTE, 110};
    REQUIRE(project_save() == 0);
    REQUIRE(packed_len > 3u * (PLAT_STORE_MAX - 4u) - (STREAM_HDR - 4u));
    /* Leave genuinely different A/B history; recovery must choose per object,
     * rather than blindly taking the older copy of every object. */
    proj.pat[0].bass[0].step[0] = (bstep_t){60, G_NOTE, 100};
    REQUIRE(project_save() == 0);
    memcpy(&saved_project, &proj, sizeof proj);
    proj.pat[0].bass[0].step[0].note = 72;
    proj.pat[7].bass[0].step[0] = (bstep_t){67, G_NOTE, 90};
    cut_before_object = OBJ_PAT1;
    REQUIRE(project_save() == -3);
    cut_before_object = -1;
    memset(stored_known, 0, sizeof stored_known); /* cold-boot cache */
    snapshot();
    CHECK(project_load() == 0);
    CHECK(!memcmp(&proj, &saved_project, sizeof proj));
    CHECK(!project_storage_unsupported());
    check_no_writes();
    /* Saving recovered data must not skip the differing newest object due
     * to a hash cached from the selected older copy. */
    uint32_t torn_seq, repaired_seq;
    REQUIRE(st_pick(OBJ_PAT0, &torn_seq) >= 0);
    CHECK(project_save() == 0);
    REQUIRE(st_pick(OBJ_PAT0, &repaired_seq) >= 0);
    CHECK(repaired_seq == torn_seq + 1u);
    memset(stored_known, 0, sizeof stored_known);
    CHECK(project_load() == 0);
    CHECK(!memcmp(&proj, &saved_project, sizeof proj));
    /* Destroy both copies of a required segment: defaults must never erase
     * the remaining good A/B bytes, even after edits or project_defaults(). */
    memset(nor + st_sector(OBJ_PAT1, 0), 0, 2u * ST_SECTOR);
    memset(stored_known, 0, sizeof stored_known);
    CHECK(project_load() < 0);
    CHECK(project_storage_unsupported());
    snapshot();
    project_defaults();
    proj.pat[0].bass[0].step[0] = (bstep_t){55, G_NOTE, 100};
    CHECK(project_save() == -9);
    check_no_writes();
    /* Only explicit validated adoption authorizes replacing damaged storage. */
    project_reset_stage();
    REQUIRE(project_validate_stage() == 0);
    project_commit_stage();
    CHECK(project_save() == 0);
    CHECK(!project_storage_unsupported());
}

static void test_damaged_single_object(void)
{
    const unsigned objects[] = {OBJ_SET, OBJ_SOUND};
    for (unsigned i=0;i<2;i++) {
        fixture("damaged settings/sound alone is not an erased first boot");
        unsigned obj=objects[i];
        if(obj==OBJ_SET) REQUIRE(save_obj(obj,&proj.set,sizeof proj.set)==0);
        else REQUIRE(save_obj(obj,&proj.sound,sizeof proj.sound)==0);
        memset(nor+st_sector(obj,0),0,2u*ST_SECTOR);
        CHECK(project_load()<0);CHECK(project_storage_unsupported()==2);
        snapshot();project_defaults();CHECK(project_save()==-9);check_no_writes();
    }
    fixture("truly erased first boot can save defaults");
    CHECK(project_load()<0);CHECK(!project_storage_unsupported());
    CHECK(project_save()==0);
}

static void test_rates_format(void)
{
    uint8_t h[32];
    fixture("M13 downgrade format");
    project_reset_stage();
    CHECK(project_rates_format(&project_stage) == PROJ_FORMAT);
    project_file_header(h);
    CHECK(get32(h + 16) == PROJ_FORMAT);
    CHECK(project_file_validate(h) == 0);
    project_stage.pat[0].drum[0].rate = RATE_8;
    CHECK(project_rates_format(&project_stage) == PROJ_FORMAT_RATES);
    project_file_header(h);
    CHECK(get32(h + 16) == PROJ_FORMAT_RATES);
    CHECK(project_file_validate(h) == 0);
    project_stage.pat[0].drum[0].rate = RATE_16;
    project_stage.pat[3].bass[1].rate = RATE_4;
    CHECK(project_rates_format(&project_stage) == PROJ_FORMAT_RATES);
    project_stage.pat[3].bass[1].rate = RATE_16;
    project_stage.pat[2].brk.rate = RATE_8;
    CHECK(project_rates_format(&project_stage) == PROJ_FORMAT_RATES);
    project_file_header(h);
    CHECK(get32(h + 16) == PROJ_FORMAT_RATES);
    project_stage.pat[2].brk.rate = 0xA5; /* legacy reserved garbage plays as 1/16, stays format 1 */
    CHECK(project_rates_format(&project_stage) == PROJ_FORMAT);
    project_file_header(h);
    CHECK(get32(h + 16) == PROJ_FORMAT);
}

int main(void)
{
    test_defaults();
    test_rates_format();
    test_save_export_load();
    test_file_rejection();
    test_semantic_rejection();
    test_storage_rejection();
    test_capacity_rejection();
    test_old_revision_rejection();
    test_settings_read_retry();
    test_settings_damaged_and_busy();
    test_settings_survive_sound_read_failure();
    test_interobject_power_cut();
    test_damaged_single_object();
    printf("project staging: %u checks, %u failures; real storage, defaults and sample metadata\n", checks, failures);
    return failures ? 1 : 0;
}
