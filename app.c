/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* P6-Display — Roland AIRA Compact P-6 external display & controller for M-VAVE FM-1
 * Palette: Pure Black (C_BLACK) + White (C_WHITE) + M-VAVE Mint (#38E5B8 / RGB565 0x3F37).
 *   - Screen 1 (PERF): Bank A..H + real-time note name badge (C4, F#3...), 16-step MIDI clock,
 *                      BPM, 30-bar snappy spectral equalizer (Rapide 0.6s / Moyen 1.2s / Long 2.5s),
 *                      mini-piano lit on ALL notes in real time (Note On -> Note Off),
 *                      and 6 square Pads 1..6 (notes 48..95 on Canal Pads).
 *   - Screen 2 (FX)  : Auto-switches on P-6 CC / EN_K1..K4 / B_FX, B_ENV, B_LFO, B_EDIT.
 *   - Screen 3 (MENU): 4-line French Settings Menu opened/closed exclusively with B_GLO (exit: B_HOME). */
#include "fastmath.h"

#define UI_TITLE    "P6-Display"
#define C_MINT      RGB(0x38u, 0xE5u, 0xB8u)   /* #38E5B8 -> 0x3F37 */
#define C_MINT_DIM  RGB(0x10u, 0x48u, 0x3Au)

enum {
    SCR_PERF = 0,
    SCR_FX,
    SCR_MENU
};

/* ------------------------------------------- Rounded box drawing helpers -- */
static void fill_round_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t col)
{
    if (w <= 0 || h <= 0)
        return;
    if (r <= 0 || w < 6 || h < 6) {
        cv_rect(x, y, w, h, col);
        return;
    }
    if (r >= 3 && w >= 8 && h >= 8) {
        cv_rect(x + 2, y, w - 4, 1, col);
        cv_rect(x + 1, y + 1, w - 2, 1, col);
        cv_rect(x, y + 2, w, h - 4, col);
        cv_rect(x + 1, y + h - 2, w - 2, 1, col);
        cv_rect(x + 2, y + h - 1, w - 4, 1, col);
    } else {
        cv_rect(x + 1, y, w - 2, 1, col);
        cv_rect(x, y + 1, w, h - 2, col);
        cv_rect(x + 1, y + h - 1, w - 2, 1, col);
    }
}

static void draw_round_rect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint16_t border, uint16_t fill)
{
    fill_round_rect(x, y, w, h, r, border);
    if (w > 2 && h > 2)
        fill_round_rect(x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0, fill);
}

/* ----------------------------------------------------- P-6 CC catalog --- */
enum {
    CAT_GRAN = 0,
    CAT_FILT,
    CAT_ENV,
    CAT_FX,
    CAT_MIX,
    NCATS
};

static const char *const CAT_TITLE[NCATS] = {
    "GRANULAR",
    "FILTER",
    "ENVELOPE",
    "DELAY / REVERB / LO-FI",
    "MIX & PAN"
};

enum {
    DISP_PCT100 = 0,                     /* 0 .. 100 (style P-6) */
    DISP_PITCH24,                        /* -24 .. +24 demi-tons */
    DISP_PITCH12,                        /* -12 .. +12 */
    DISP_FINE50,                         /* -50 .. +50 */
    DISP_BIP100,                         /* -100 .. +100 */
    DISP_PAN,                            /* L50 .. C .. R50 */
    DISP_SW,                             /* OFF / ON */
    DISP_FTYPE,                          /* OFF / LPF / BPF / HPF / PKG */
    DISP_START,                          /* COLD / HOT */
    DISP_ENVMODE,                        /* TRIG / GATE */
    DISP_OUTBUS,                         /* MAIN / BUSA / BUSB / OFF */
    DISP_SAMPLE                          /* A1 .. H6 */
};

typedef struct {
    uint8_t cc;
    uint8_t cat;
    uint8_t def_val;
    uint8_t disp;
    const char *name;
    const char *short_name;
} p6_param_t;

#define P6_NCC 40u

static const p6_param_t P6_PARAMS[P6_NCC] = {
    /* Groupe 1 : Moteur Granulaire & Sample (0..13) */
    {23u, CAT_GRAN,  64u, DISP_PCT100,  "Grain Size",          "GrnSize"},
    {20u, CAT_GRAN,  64u, DISP_BIP100,  "Head Speed",          "HdSpeed"},
    {21u, CAT_GRAN,  64u, DISP_PCT100,  "Grains Count",        "Grains"},
    {15u, CAT_GRAN,  64u, DISP_PCT100,  "Grain Shape",         "GrnShp"},
    {25u, CAT_GRAN,   0u, DISP_PCT100,  "Grain Spread",        "Spread"},
    {19u, CAT_GRAN,   0u, DISP_PCT100,  "Head Position",       "HdPos"},
    {68u, CAT_GRAN,   0u, DISP_PCT100,  "Time Jitter",         "Jitter"},
    { 3u, CAT_GRAN,   0u, DISP_PCT100,  "Reverse Prob",        "RevProb"},
    {76u, CAT_GRAN,  64u, DISP_PITCH24, "Coarse Tune",         "Coarse"},
    {18u, CAT_GRAN,  64u, DISP_FINE50,  "Fine Tune",           "Fine"},
    {13u, CAT_GRAN,   0u, DISP_PITCH12, "Detune",              "Detune"},
    {16u, CAT_GRAN,  64u, DISP_PCT100,  "Key Follow",          "KeyFol"},
    {79u, CAT_GRAN,   0u, DISP_START,   "Start Mode",          "StartMd"},
    {88u, CAT_GRAN,   0u, DISP_SAMPLE,  "Sample Select",       "Sample"},

    /* Groupe 2 : Filtre & Enveloppe (14..26) */
    {74u, CAT_FILT, 127u, DISP_PCT100,  "Filter Cutoff",       "Cutoff"},
    {71u, CAT_FILT,   0u, DISP_PCT100,  "Filter Resonance",    "Reso"},
    {12u, CAT_FILT,  32u, DISP_FTYPE,   "Filter Type",         "FltType"},
    {24u, CAT_FILT,  64u, DISP_BIP100,  "Filter Env Depth",    "FltEnv"},
    {26u, CAT_FILT,   0u, DISP_PCT100,  "Filter Key Follow",   "FltKFl"},
    {78u, CAT_FILT,  64u, DISP_BIP100,  "Filter Velocity",     "FltVel"},
    {28u, CAT_ENV,    0u, DISP_SW,      "Amp Gate Switch",     "AmpGate"},
    {29u, CAT_ENV,    0u, DISP_ENVMODE, "Env Mode",            "EnvMode"},
    {73u, CAT_ENV,    0u, DISP_PCT100,  "Env Attack",          "Attack"},
    {75u, CAT_ENV,   64u, DISP_PCT100,  "Env Decay",           "Decay"},
    {30u, CAT_ENV,  127u, DISP_PCT100,  "Env Sustain",         "Sustain"},
    {72u, CAT_ENV,   24u, DISP_PCT100,  "Env Release",         "Release"},
    {77u, CAT_ENV,    0u, DISP_PCT100,  "Env Time Key Follow", "EnvKFl"},

    /* Groupe 3 : Effets Delay, Reverb & Lo-Fi (27..32) */
    {91u, CAT_FX,     0u, DISP_PCT100,  "Reverb Level",        "RevLvl"},
    {89u, CAT_FX,    64u, DISP_PCT100,  "Reverb Time",         "RevTime"},
    {92u, CAT_FX,     0u, DISP_PCT100,  "Delay Level",         "DlyLvl"},
    {90u, CAT_FX,    64u, DISP_PCT100,  "Delay Time",          "DlyTime"},
    {17u, CAT_FX,     0u, DISP_PCT100,  "Lo-Fi Amount",        "LoFiAmt"},
    {87u, CAT_FX,     0u, DISP_SW,      "Lo-Fi Switch",        "LoFiSw"},

    /* Groupe 4 : Mixage & Panoramique (33..39) */
    { 7u, CAT_MIX,  100u, DISP_PCT100,  "Engine Level",        "Level"},
    {10u, CAT_MIX,   64u, DISP_PAN,     "Pan",                 "Pan"},
    { 9u, CAT_MIX,    0u, DISP_PCT100,  "Auto Pan",            "AutoPan"},
    {14u, CAT_MIX,    0u, DISP_PCT100,  "Level Variation",     "LvlVar"},
    {84u, CAT_MIX,    0u, DISP_OUTBUS,  "Output Bus",          "OutBus"},
    {85u, CAT_MIX,    0u, DISP_PCT100,  "Delay Send",          "DlySend"},
    {86u, CAT_MIX,    0u, DISP_PCT100,  "Reverb Send",         "RevSend"}
};

typedef struct {
    const char *sub;
    uint8_t group;
    uint8_t idx[4];
} p6_page_t;

#define P6_NPAGES 12u

static const p6_page_t P6_PAGES[P6_NPAGES] = {
    {"1/4", CAT_GRAN, { 0u,  1u,  2u,  3u}},
    {"2/4", CAT_GRAN, { 4u,  5u,  6u,  7u}},
    {"3/4", CAT_GRAN, { 8u,  9u, 10u, 11u}},
    {"4/4", CAT_GRAN, {12u, 13u,  0u,  5u}},
    {"1/2", CAT_FILT, {14u, 15u, 16u, 17u}},
    {"2/2", CAT_FILT, {18u, 19u, 14u, 15u}},
    {"1/2", CAT_ENV,  {22u, 23u, 24u, 25u}},
    {"2/2", CAT_ENV,  {20u, 21u, 26u, 22u}},
    {"1/4", CAT_FX,   {27u, 28u, 29u, 30u}},
    {"2/4", CAT_FX,   {31u, 32u, 38u, 39u}},
    {"3/4", CAT_MIX,  {33u, 34u, 35u, 36u}},
    {"4/4", CAT_MIX,  {37u, 38u, 39u, 33u}}
};

static int8_t cc_lut[128];

/* ------------------------------------------------------------- settings --- */
#define SET_MAGIC 0x50364437u            /* "P6D7" */
typedef struct {
    uint32_t magic;
    uint8_t gran_ch;                     /* 0..15 = Canaux 1..16 (defaut 3 = Canal 4), 16 = TOUS */
    uint8_t pad_ch;                      /* 0..15 = Canaux 1..16 (defaut 10 = Canal 11), 16 = TOUS */
    uint8_t bank;                        /* 0..7 -> BANK A..H */
    uint8_t spec_dur;                    /* 0: Rapide (0.6s), 1: Moyen (1.2s), 2: Long (2.5s) */
    uint8_t page;                        /* 0..P6_NPAGES-1 */
    uint8_t fine_step;                   /* 1: Fine, 4: Rapide */
    uint8_t ble_off;                     /* 0: BLE actif, 1: BLE coupe */
    int8_t octave;                       /* -2..+2 */
    uint8_t cc_vals[P6_NCC];
} settings_t;

static settings_t set;
static uint8_t set_dirty;

static void settings_defaults(void)
{
    uint32_t i;
    set.magic = SET_MAGIC;
    set.gran_ch = 3u;                    /* Canal 4 par defaut */
    set.pad_ch = 10u;                    /* Canal 11 par defaut */
    set.bank = 0u;                       /* BANK A */
    set.spec_dur = 0u;                   /* Rapide (0.6s) par defaut */
    set.page = 0u;
    set.fine_step = 1u;
    set.ble_off = 0u;
    set.octave = 0;
    for (i = 0; i < P6_NCC; i++)
        set.cc_vals[i] = P6_PARAMS[i].def_val;
}

static void settings_load(void)
{
    uint32_t i;
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || set.magic != SET_MAGIC
        || set.gran_ch > 16u || set.pad_ch > 16u || set.bank > 7u || set.spec_dur > 2u
        || set.page >= P6_NPAGES || (set.fine_step != 1u && set.fine_step != 4u)
        || set.ble_off > 1u || set.octave < -2 || set.octave > 2) {
        settings_defaults();
        return;
    }
    for (i = 0; i < P6_NCC; i++)
        if (set.cc_vals[i] > 127u)
            set.cc_vals[i] = P6_PARAMS[i].def_val;
}

void app_init(void)
{
    uint32_t i;
    for (i = 0; i < 128u; i++)
        cc_lut[i] = -1;
    for (i = 0; i < P6_NCC; i++)
        cc_lut[P6_PARAMS[i].cc] = (int8_t)i;
    settings_load();
}

/* ------------------------------------ MIDI clock, Pads, Piano & CC RX --- */
#define SPEC_NBARS 30u

static volatile uint32_t rx_cc_seq;
static volatile uint8_t rx_cc_idx;
static volatile uint8_t rx_cc_port;

static volatile uint32_t rx_note_seq;
static volatile uint32_t rx_note_off_seq;
static volatile uint32_t rx_perf_wake_seq;
static volatile uint8_t rx_note_val;
static volatile uint8_t rx_note_vel;
static volatile uint8_t rx_note_held;

/* Pads (notes 48..95 sur Canal Pads) */
static volatile uint8_t pad_held_mask;
static volatile uint32_t pad_flash_until[6];

/* Mini-piano (allume sur TOUTE note MIDI Note On -> Note Off, aligne sur note % 12) */
static volatile uint8_t kbd_held_cnt[NKEYS];
static volatile uint32_t kbd_latch_mask;

static volatile uint32_t rx_pc_seq;

static volatile uint8_t seq_running;
static volatile uint8_t seq_stopped;
static volatile uint8_t seq_step;
static volatile uint8_t clk_active;
static volatile uint16_t clk_bpm;
static volatile uint32_t clk_last_ms;
static volatile uint32_t clk_seq;

static uint8_t clk_sub;
static uint8_t clk_just_started;
static uint32_t clk_hist[24];
static uint8_t clk_hist_n;
static uint8_t clk_hist_w;

static uint8_t note_to_fm1_key(uint8_t note)
{
    static const uint8_t SEMI_TO_KEY[12] = {
        7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 15u, 16u, 17u, 18u
    };
    if (note >= 53u && note <= 79u)
        return (uint8_t)(note - 53u);
    return SEMI_TO_KEY[note % 12u];
}

static void midi_clock_pulse(uint32_t now)
{
    uint8_t prev;
    if (clk_last_ms && now - clk_last_ms > 600u)
        clk_hist_n = 0u;
    clk_last_ms = now;
    clk_active = 1u;

    if (clk_hist_n >= 4u) {
        uint8_t span = clk_hist_n < 24u ? clk_hist_n : 24u;
        uint8_t old_i = (uint8_t)((clk_hist_w + 24u - span) % 24u);
        uint32_t dt = now - clk_hist[old_i];
        if (dt > 0u) {
            uint32_t bpm = (2500u * (uint32_t)span + dt / 2u) / dt;
            if (bpm >= 20u && bpm <= 300u)
                clk_bpm = (uint16_t)bpm;
        }
    }
    clk_hist[clk_hist_w] = now;
    clk_hist_w = (uint8_t)((clk_hist_w + 1u) % 24u);
    if (clk_hist_n < 24u)
        clk_hist_n++;

    prev = seq_step;
    if (seq_running) {
        if (clk_just_started) {
            clk_just_started = 0u;
        } else {
            clk_sub++;
            if (clk_sub >= 6u) {
                clk_sub = 0u;
                seq_step = (uint8_t)((seq_step + 1u) & 15u);
            }
        }
    }
    if (seq_step != prev || (clk_seq & 3u) == 0u)
        clk_seq++;
}

static void midi_in(void)
{
    uint32_t pkt;
    int port;
    uint32_t now = plat_ms();
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu;
        uint32_t d1 = (pkt >> 16) & 0x7Fu;
        uint32_t d2 = (pkt >> 24) & 0x7Fu;
        uint8_t msg = (uint8_t)(st & 0xF0u);
        uint8_t ch = (uint8_t)(st & 0x0Fu);

        if (st == 0xF8u) {
            midi_clock_pulse(now);
            continue;
        }
        if (st == 0xFAu) {
            seq_running = 1u;
            seq_stopped = 0u;
            seq_step = 0u;
            clk_sub = 0u;
            clk_just_started = 1u;
            clk_last_ms = now;
            clk_seq++;
            continue;
        }
        if (st == 0xFBu) {
            seq_running = 1u;
            seq_stopped = 0u;
            clk_just_started = 0u;
            clk_last_ms = now;
            clk_seq++;
            continue;
        }
        if (st == 0xFCu) {
            seq_running = 0u;
            seq_stopped = 1u;
            clk_seq++;
            continue;
        }

        if (msg == 0xC0u) {
            set.bank = (uint8_t)(d1 & 7u);
            rx_pc_seq++;
            continue;
        }

        if (msg == 0x90u && d2 > 0u) {
            uint8_t note = (uint8_t)d1;
            uint8_t k = note_to_fm1_key(note);
            int pad_ch_ok = (set.pad_ch >= 16u) || (ch == set.pad_ch);

            rx_note_val = note;
            rx_note_vel = (uint8_t)d2;
            if (rx_note_held < 32u)
                rx_note_held++;
            rx_note_seq++;
            rx_perf_wake_seq++;

            /* Toujours allumer la touche correspondante sur le mini-piano en temps reel */
            if (kbd_held_cnt[k] < 16u)
                kbd_held_cnt[k]++;
            kbd_latch_mask |= (1u << k);

            /* En parallele : Pad 1..6 + Bank A..H si note 48..95 sur Canal Pads */
            if (pad_ch_ok && note >= 48u && note <= 95u) {
                uint8_t pad = (uint8_t)((note - 48u) % 6u);
                set.bank = (uint8_t)((note - 48u) / 6u);
                pad_held_mask |= (uint8_t)(1u << pad);
                pad_flash_until[pad] = now + 150u;
            }
            continue;
        }

        if (msg == 0x80u || (msg == 0x90u && d2 == 0u)) {
            uint8_t note = (uint8_t)d1;
            uint8_t k = note_to_fm1_key(note);
            int pad_ch_ok = (set.pad_ch >= 16u) || (ch == set.pad_ch);
            if (rx_note_held > 0u)
                rx_note_held--;
            if (kbd_held_cnt[k] > 0u)
                kbd_held_cnt[k]--;
            if (pad_ch_ok && note >= 48u && note <= 95u) {
                uint8_t pad = (uint8_t)((note - 48u) % 6u);
                pad_held_mask &= (uint8_t)~(1u << pad);
            }
            rx_note_off_seq++;
            continue;
        }

        if (msg == 0xB0u) {
            int accept = (set.gran_ch >= 16u) || (ch == set.gran_ch);
            if (accept) {
                int8_t idx = cc_lut[d1];
                if (idx >= 0) {
                    set.cc_vals[(uint8_t)idx] = (uint8_t)d2;
                    rx_cc_idx = (uint8_t)idx;
                    rx_cc_port = (uint8_t)(port >= 0 && port < NPORTS ? port : 0);
                    rx_cc_seq++;
                }
            }
        }
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    (void)master_q12;
    midi_in();
    for (i = 0; i < n; i++) {
        lr[2u * i] = 0;
        lr[2u * i + 1u] = 0;
    }
}

void app_panic(void)
{
    uint32_t i;
    seq_running = 0u;
    rx_note_held = 0u;
    pad_held_mask = 0u;
    kbd_latch_mask = 0u;
    for (i = 0; i < NKEYS; i++)
        kbd_held_cnt[i] = 0u;
}

/* ----------------------------------------------------- Menu Reglages ---- */
typedef struct {
    const char *label;
    const char *desc1;
    const char *desc2;
} menu_item_t;

#define MENU_ITEMS 4u

static const menu_item_t MENU_LIST[MENU_ITEMS] = {
    {"Bank Active",       "Choisir la banque de sons",    "du P-6 (A a H)"},
    {"Canal Pads",        "Canal MIDI des 6 pads",        "du Roland P-6"},
    {"Canal Effets",      "Canal MIDI des boutons",       "Granular et CC"},
    {"Duree Visualiseur", "Vitesse de descente des barres", "Rapide 0.6s, Moyen 1.2s, Long"}
};

/* ------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    uint8_t note[NKEYS];
    uint8_t looking;
    uint32_t rec_t;
    uint8_t screen;                      /* SCR_PERF, SCR_FX, SCR_MENU */
    uint8_t menu_sel;                    /* 0..MENU_ITEMS-1 */
    uint8_t active_idx;                  /* 0..P6_NCC-1 */
    uint8_t active_src;                  /* 0:USB, 1:BLE, 2:TRS, 3:KNOB */
    uint32_t enc_turned_at[4];
    uint8_t disp_note;                   /* derniere note affichee (C4, F#3...) */
    uint8_t disp_note_on;                /* 1 si une note a deja ete jouee */
    uint32_t disp_note_until;            /* duree affichage badge note apres Note Off */
    float spec_env[SPEC_NBARS];          /* enveloppe soutenue + release rapide/moyen/long */
    float spec_bar[SPEC_NBARS];          /* hauteur affichee avec ondulation BPM */
    float spec_peak[SPEC_NBARS];         /* sommet blanc lumineux */
    float spec_phase;
    uint32_t spec_hold_until;            /* court plateau avant descente */
    uint32_t last_rx_cc;
    uint32_t last_rx_note;
    uint32_t last_rx_note_off;
    uint32_t last_perf_wake;
    uint32_t last_rx_pc;
    uint32_t last_clk_seq;
    uint8_t redraw;
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void signed_text(int32_t v, char *out)
{
    if (v > 0) {
        out[0] = '+';
        int_text(v, out + 1);
    } else {
        int_text(v, out);
    }
}

static void format_note_name(uint8_t note, char *out)
{
    static const char *const N[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    char o[8];
    out[0] = 0;
    text_cat(out, N[note % 12u]);
    int_text((int32_t)(note / 12u) - 1, o);
    text_cat(out, o);
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1000u;
    ui.redraw = 1u;
    if (ann_on()) {
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

/* Attaque instantanee, repartition sur toute la largeur (note % 12 + harmoniques) */
static void trigger_spectrum(uint8_t note, uint8_t vel, uint32_t now)
{
    static const uint16_t HOLD_MS[3] = {80u, 150u, 260u};
    uint32_t b;
    float c0, c1, c2, amp;
    c0 = 3.0f + (float)(note % 12u) / 11.0f * 23.0f;
    c1 = (c0 >= 12.0f) ? (c0 - 11.0f) : (c0 * 0.35f);
    c2 = (c0 <= 17.0f) ? (c0 + 11.0f) : (29.0f - (29.0f - c0) * 0.35f);
    amp = 0.45f + 0.55f * ((float)vel / 127.0f);
    ui.spec_hold_until = now + HOLD_MS[set.spec_dur <= 2u ? set.spec_dur : 0u];

    for (b = 0; b < SPEC_NBARS; b++) {
        float d0 = (float)b - c0;
        float d1 = (float)b - c1;
        float d2 = (float)b - c2;
        float w0, w1, w2, v;
        if (d0 < 0.0f) d0 = -d0;
        if (d1 < 0.0f) d1 = -d1;
        if (d2 < 0.0f) d2 = -d2;
        w0 = d0 < 5.0f ? (1.0f - d0 / 5.0f) : 0.0f;
        w1 = d1 < 4.5f ? (1.0f - d1 / 4.5f) * 0.62f : 0.0f;
        w2 = d2 < 4.5f ? (1.0f - d2 / 4.5f) * 0.56f : 0.0f;
        v = amp * (0.20f + w0 + w1 + w2);
        if (v > 1.0f)
            v = 1.0f;
        if (v > ui.spec_env[b])
            ui.spec_env[b] = v;
        if (v > ui.spec_bar[b])
            ui.spec_bar[b] = v;
        if (v > ui.spec_peak[b])
            ui.spec_peak[b] = v;
    }
}

/* Format chiffre identique a l'afficheur 4 caracteres du Roland P-6 */
static void format_p6_value(const p6_param_t *p, uint8_t val, char *out)
{
    out[0] = 0;
    switch (p->disp) {
    case DISP_PITCH24: {
        int32_t st = val <= 64u ? ((int32_t)val - 64) * 24 / 64 : ((int32_t)val - 64) * 24 / 63;
        signed_text(st, out);
        break;
    }
    case DISP_PITCH12: {
        int32_t st = ((int32_t)val * 24 + 63) / 127 - 12;
        signed_text(st, out);
        break;
    }
    case DISP_FINE50: {
        int32_t fn = val <= 64u ? ((int32_t)val - 64) * 50 / 64 : ((int32_t)val - 64) * 50 / 63;
        signed_text(fn, out);
        break;
    }
    case DISP_BIP100: {
        int32_t bp = val <= 64u ? ((int32_t)val - 64) * 100 / 64 : ((int32_t)val - 64) * 100 / 63;
        signed_text(bp, out);
        break;
    }
    case DISP_PAN: {
        if (val == 64u) {
            text_cat(out, "C");
        } else if (val < 64u) {
            int32_t lv = (64 - (int32_t)val) * 50 / 64;
            if (lv < 1) lv = 1;
            out[0] = 'L';
            int_text(lv, out + 1);
        } else {
            int32_t rv = ((int32_t)val - 64) * 50 / 63;
            if (rv < 1) rv = 1;
            out[0] = 'R';
            int_text(rv, out + 1);
        }
        break;
    }
    case DISP_SW:
        text_cat(out, val >= 64u ? "ON" : "OFF");
        break;
    case DISP_FTYPE: {
        static const char *const FT[5] = {"OFF", "LPF", "BPF", "HPF", "PKG"};
        uint32_t k = (uint32_t)val * 5u / 128u;
        text_cat(out, FT[k < 5u ? k : 4u]);
        break;
    }
    case DISP_START:
        text_cat(out, val >= 64u ? "HOT" : "COLD");
        break;
    case DISP_ENVMODE:
        text_cat(out, val >= 64u ? "GATE" : "TRIG");
        break;
    case DISP_OUTBUS: {
        static const char *const OB[4] = {"MAIN", "BUSA", "BUSB", "OFF"};
        uint32_t k = (uint32_t)val * 4u / 128u;
        text_cat(out, OB[k < 4u ? k : 3u]);
        break;
    }
    case DISP_SAMPLE: {
        uint32_t sp = (uint32_t)val * 48u / 128u;
        if (sp >= 48u) sp = 47u;
        out[0] = (char)('A' + (sp / 6u));
        out[1] = (char)('1' + (sp % 6u));
        out[2] = 0;
        break;
    }
    default:
        int_text(((int32_t)val * 100 + 63) / 127, out);
        break;
    }
}

static void format_menu_val(uint8_t idx, char *out)
{
    static const char *const DUR_NAME[3] = {"Rapide", "Moyen", "Long"};
    char n[12];
    out[0] = 0;
    switch (idx) {
    case 0:
        n[0] = (char)('A' + (set.bank & 7u));
        n[1] = 0;
        text_cat(out, n);
        break;
    case 1:
        if (set.pad_ch >= 16u)
            text_cat(out, "TOUS");
        else
            int_text((int32_t)set.pad_ch + 1, out);
        break;
    case 2:
        if (set.gran_ch >= 16u)
            text_cat(out, "TOUS");
        else
            int_text((int32_t)set.gran_ch + 1, out);
        break;
    case 3:
    default:
        text_cat(out, DUR_NAME[set.spec_dur <= 2u ? set.spec_dur : 0u]);
        break;
    }
}

static void speak(void)
{
    char t[96], n[20];
    if (ann_on() && ann_where()) {
        t[0] = 0;
        if (ui.screen == SCR_PERF) {
            text_cat(t, UI_TITLE ". BANK ");
            n[0] = (char)('A' + (set.bank & 7u));
            n[1] = 0;
            text_cat(t, n);
            if (clk_active && clk_bpm > 0u) {
                text_cat(t, ". BPM ");
                int_text((int32_t)clk_bpm, n);
                text_cat(t, n);
            }
        } else if (ui.screen == SCR_FX) {
            const p6_param_t *p = &P6_PARAMS[ui.active_idx];
            text_cat(t, p->name);
            text_cat(t, " ");
            format_p6_value(p, set.cc_vals[ui.active_idx], n);
            text_cat(t, n);
        } else {
            text_cat(t, MENU_LIST[ui.menu_sel].label);
            text_cat(t, " ");
            format_menu_val(ui.menu_sel, n);
            text_cat(t, n);
        }
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

int template_ble_off(void) { return set.ble_off; }

static void ble_toggle(void)
{
    set.ble_off = (uint8_t)!set.ble_off;
    set_dirty = 1u;
    plat_ble_enable(!set.ble_off);
    app_say("BLUETOOTH", set.ble_off ? "COUPE" : "ACTIF");
}

static void ble_device_say(void)
{
    char name[21];
    if (btdev_found(btdev_pick(), name, 0))
        app_say("DEVICE", name);
    else
        app_say("BLE", "SCANNING");
}

static void ble_device_button(void)
{
    int ev;
    if (!btdev_busy() && !ui.looking) {
        ui.looking = 1u;
        app_say("BLE", "SCANNING");
        return;
    }
    ev = btdev_save();
    ui.looking = 0u;
    app_say(ev == BTDEV_CONNECTING ? btdev_word(ev) : "BLE", ev == BTDEV_CONNECTING ? btdev_name() : btdev_word(ev));
}

static void send_cc(uint8_t idx, uint8_t val)
{
    uint8_t ch = set.gran_ch < 16u ? set.gran_ch : 3u;
    uint32_t pkt = 0x0Bu
        | ((uint32_t)(0xB0u | ch) << 8)
        | ((uint32_t)(P6_PARAMS[idx].cc & 0x7Fu) << 16)
        | ((uint32_t)(val & 0x7Fu) << 24);
    plat_midi_send(pkt, TO_USB | TO_BLE);
}

static void send_program_change(uint8_t bank)
{
    uint8_t ch = set.pad_ch < 16u ? set.pad_ch : 10u;
    uint32_t pkt = 0x0Cu
        | ((uint32_t)(0xC0u | ch) << 8)
        | ((uint32_t)(bank & 7u) << 16);
    plat_midi_send(pkt, TO_USB | TO_BLE);
}

static void step_bank(int32_t d)
{
    int32_t b = ((int32_t)set.bank + d) % 8;
    if (b < 0)
        b += 8;
    set.bank = (uint8_t)b;
    set_dirty = 1u;
    send_program_change(set.bank);
    ui.redraw = 1u;
}

static void select_group_page(uint8_t group, uint8_t first_page, uint8_t count)
{
    if (ui.screen == SCR_FX && P6_PAGES[set.page].group == group)
        set.page = (uint8_t)(first_page + ((set.page - first_page + 1u) % count));
    else
        set.page = first_page;
    set_dirty = 1u;
    ui.screen = SCR_FX;
    ui.active_idx = P6_PAGES[set.page].idx[0];
    ui.active_src = 3u;
    ui.redraw = 1u;
}

static void menu_adjust(int32_t delta)
{
    int32_t d = delta > 0 ? 1 : (delta < 0 ? -1 : 0);
    if (!d)
        return;
    switch (ui.menu_sel) {
    case 0:
        step_bank(d);
        break;
    case 1: {
        int32_t ch = ((int32_t)set.pad_ch + d) % 17;
        if (ch < 0) ch += 17;
        set.pad_ch = (uint8_t)ch;
        set_dirty = 1u;
        break;
    }
    case 2: {
        int32_t ch = ((int32_t)set.gran_ch + d) % 17;
        if (ch < 0) ch += 17;
        set.gran_ch = (uint8_t)ch;
        set_dirty = 1u;
        break;
    }
    case 3: {
        int32_t s = ((int32_t)set.spec_dur + d) % 3;
        if (s < 0) s += 3;
        set.spec_dur = (uint8_t)s;
        set_dirty = 1u;
        break;
    }
    default:
        break;
    }
    ui.redraw = 1u;
}

static void input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    uint32_t now = plat_ms();
    touch_poll();
    keys = touch_keys();

    /* Touches physiques FM-1 : allument le mini-piano, affichent la note et animent le spectre */
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k, v;
        int32_t note = ui.note[k];
        uint8_t out_ch = set.gran_ch < 16u ? set.gran_ch : 3u;
        if ((keys & bit) && !(ui.keys & bit)) {
            note = 53 + (int32_t)k + 12 * set.octave;
            note = clamp(note, 0, 127);
            ui.note[k] = (uint8_t)note;
            v = touch_vel(k);
            plat_midi_send(0x09u | ((uint32_t)(0x90u | out_ch) << 8) | ((uint32_t)note << 16) | (v << 24),
                           TO_USB | TO_BLE);
            ui.disp_note = (uint8_t)note;
            ui.disp_note_on = 1u;
            ui.disp_note_until = now + 1200u;
            trigger_spectrum((uint8_t)note, (uint8_t)v, now);
            ui.screen = SCR_PERF;
            ui.redraw = 1u;
        } else if (!(keys & bit) && (ui.keys & bit)) {
            plat_midi_send(0x08u | ((uint32_t)(0x80u | out_ch) << 8) | ((uint32_t)note << 16),
                           TO_USB | TO_BLE);
            ui.disp_note_until = now + 900u;
            ui.redraw = 1u;
        }
    }

    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_FX) {
            select_group_page(CAT_GRAN, 0u, 4u);
        } else if (k == B_ENV) {
            select_group_page(CAT_FILT, 4u, 2u);
        } else if (k == B_LFO) {
            select_group_page(CAT_ENV, 6u, 2u);
        } else if (k == B_EDIT) {
            select_group_page(CAT_FX, 8u, 4u);
        } else if (k == B_PLAY || k == B_HOME) {
            ui.screen = SCR_PERF;
            ui.redraw = 1u;
        } else if (k == B_GLO) {
            /* Seul B_GLO ouvre et ferme le Menu Reglages */
            ui.screen = (uint8_t)(ui.screen == SCR_MENU ? SCR_PERF : SCR_MENU);
            ui.redraw = 1u;
        } else if (k == B_OCTDN) {
            if (ui.screen == SCR_MENU)
                menu_adjust(-1);
            else
                step_bank(-1);
        } else if (k == B_OCTUP) {
            if (ui.screen == SCR_MENU)
                menu_adjust(1);
            else
                step_bank(1);
        } else if (k == B_REC && FM1B_BLE) {
            ui.rec_t = now;
        } else if (k == B_SAVE) {
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0u;
                app_say("SAUVEGARDE", "OK");
            } else {
                app_say("ERREUR", "FLASH");
            }
        }
    }

    if (FM1B_BLE && ui.rec_t) {
        if ((btn >> B_REC) & 1u) {
            if (now - ui.rec_t >= 1000u) {
                ui.rec_t = 0u;
                ble_toggle();
            }
        } else {
            ui.rec_t = 0u;
            if (FM1B_BLE_CENTRAL && !set.ble_off)
                ble_device_button();
        }
    }

    for (k = 0; k < NE; k++) {
        if ((e = plat_enc((int)k)) == 0)
            continue;
        if (k == EN_SELECT) {
            if (ui.screen == SCR_MENU) {
                int32_t m = ((int32_t)ui.menu_sel + e) % (int32_t)MENU_ITEMS;
                if (m < 0)
                    m += (int32_t)MENU_ITEMS;
                ui.menu_sel = (uint8_t)m;
                ui.redraw = 1u;
            }
        } else if (k == EN_ALGO) {
            if (FM1B_BLE_CENTRAL && ui.looking) {
                btdev_choose(btdev_pick() + e);
                ble_device_say();
            } else if (ui.screen == SCR_MENU) {
                menu_adjust(e);
            } else {
                set.fine_step = (uint8_t)(set.fine_step == 4u ? 1u : 4u);
                set_dirty = 1u;
                app_say("VITESSE", set.fine_step == 4u ? "RAPIDE" : "FINE");
            }
        } else if (k == EN_PRESET) {
            if (ui.screen == SCR_FX) {
                int32_t p = ((int32_t)set.page + e) % (int32_t)P6_NPAGES;
                if (p < 0)
                    p += (int32_t)P6_NPAGES;
                set.page = (uint8_t)p;
                set_dirty = 1u;
                ui.active_idx = P6_PAGES[set.page].idx[0];
                ui.active_src = 3u;
                ui.redraw = 1u;
            } else if (ui.screen == SCR_PERF) {
                step_bank(e);
            }
        } else if (k >= EN_K1 && k <= EN_K4) {
            if (ui.screen == SCR_MENU) {
                menu_adjust(e);
            } else {
                uint32_t slot = k - EN_K1;
                uint8_t idx = P6_PAGES[set.page].idx[slot];
                int32_t step = set.fine_step == 4u ? 4 : 1;
                int32_t nv = clamp((int32_t)set.cc_vals[idx] + e * step, 0, 127);
                set.cc_vals[idx] = (uint8_t)nv;
                set_dirty = 1u;
                ui.screen = SCR_FX;
                ui.active_idx = idx;
                ui.active_src = 3u;
                ui.enc_turned_at[slot] = now;
                ui.redraw = 1u;
                send_cc(idx, (uint8_t)nv);
            }
        }
    }

    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1u;
    ui.keys = keys;
    ui.btn = btn;

    {
        static const uint8_t GRP_BTN[NCATS] = {B_FX, B_ENV, B_LFO, B_EDIT, B_EDIT};
        uint32_t led_btn = btn;
        if (ui.screen == SCR_PERF)
            led_btn |= 1u << B_PLAY;
        else if (ui.screen == SCR_FX)
            led_btn |= 1u << GRP_BTN[P6_PAGES[set.page].group];
        else
            led_btn |= 1u << B_GLO;
        if (set_dirty)
            led_btn |= 1u << B_SAVE;
        plat_glow(1);
        plat_leds(led_btn, keys);
    }
}

void app_input_only(void) { input(); }

/* ------------------------------------------------------ Screen 1 : Perf --- */
static void draw_screen_perf(uint32_t now)
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    static const uint8_t BK[11] = PLAT_BLACK_KEYS;
    static const uint8_t AT[11] = {0, 1, 2, 4, 5, 7, 8, 9, 11, 12, 14};
    char n[12], pad_sub[4], note_txt[8];
    uint32_t i;
    uint8_t running = seq_running, stopped = seq_stopped, step = seq_step, c_on = clk_active;
    uint16_t bpm = clk_bpm;
    int note_held = (rx_note_held > 0u) || (ui.keys != 0u);
    int show_note = ui.disp_note_on && (note_held || now < ui.disp_note_until);
    uint32_t latch = kbd_latch_mask;

    /* Band 1 (y 0..52) : BANK A..H, badge Note (C4, F#3...), BPM & 16-Step Sequencer */
    cv_begin(240, 52, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 4, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 4, &FONT_B, ui.msg[1], C_MINT);
    } else {
        n[0] = (char)('A' + (set.bank & 7u));
        n[1] = 0;
        draw_round_rect(6, 3, 68, 21, 3, C_DIM, C_BLACK);
        cv_text(11, 7, &FONT_XS, "BANK", C_GRAY);
        cv_text(48, 4, &FONT_B, n, C_MINT);

        if (show_note) {
            int32_t nw;
            format_note_name(ui.disp_note, note_txt);
            nw = text_w(&FONT_XS, note_txt);
            if (note_held) {
                fill_round_rect(78, 4, 40, 19, 3, C_MINT);
                cv_text(78 + (40 - nw) / 2, 7, &FONT_XS, note_txt, C_BLACK);
            } else {
                draw_round_rect(78, 4, 40, 19, 3, C_MINT, C_BLACK);
                cv_text(78 + (40 - nw) / 2, 7, &FONT_XS, note_txt, C_MINT);
            }
        } else {
            cv_text(80, 7, &FONT_XS, UI_TITLE, C_GRAY);
        }

        if (c_on && bpm > 0u) {
            int32_t bw, bx;
            int_text((int32_t)bpm, n);
            bw = text_w(&FONT_B, n);
            bx = 234 - text_w(&FONT_XS, "BPM") - 3 - bw;
            cv_text(bx, 3, &FONT_B, n, running ? C_WHITE : C_MINT);
            cv_text(bx + bw + 3, 8, &FONT_XS, "BPM", C_MINT);
        } else {
            const char *st_txt = stopped ? "STOP" : "SYNC";
            cv_text(234 - text_w(&FONT_XS, st_txt), 8, &FONT_XS, st_txt, stopped ? C_GRAY : C_MINT);
        }
    }

    for (i = 0; i < 16u; i++) {
        int32_t sx = 8 + (int32_t)i * 14;
        int is_cur = running && (i == (uint32_t)step);
        int is_beat = (i & 3u) == 0u;
        if (is_cur) {
            fill_round_rect(sx, 29, 12, 16, 2, C_MINT);
            cv_rect(sx + 2, 31, 8, 3, C_WHITE);
        } else {
            draw_round_rect(sx, is_beat ? 30 : 32, 12, is_beat ? 15 : 13, 2, C_DIM, C_BLACK);
            if (is_beat)
                cv_rect(sx + 2, 47, 8, 2, C_MINT_DIM);
        }
    }
    cv_blit(0, 0);

    /* Band 2 (y 52..146, hauteur 94 px) : Visualiseur spectral 30 barres + reflet */
    cv_begin(240, 94, C_BLACK);
    draw_round_rect(6, 2, 228, 90, 3, C_DIM, C_BLACK);
    cv_rect(12, 60, 216, 1, C_DIM);
    for (i = 0; i < SPEC_NBARS; i++) {
        int32_t bx = 16 + (int32_t)i * 7;
        int32_t h_main = (int32_t)(ui.spec_bar[i] * 48.0f);
        int32_t h_refl = h_main / 2;
        int32_t y;
        if (h_main > 48) h_main = 48;
        if (h_refl > 24) h_refl = 24;

        for (y = 0; y < h_main; y += 4) {
            int32_t seg_h = (h_main - y) >= 3 ? 3 : (h_main - y);
            cv_rect(bx, 59 - y - seg_h, 5, seg_h, C_MINT);
        }

        if (ui.spec_peak[i] > 0.03f) {
            int32_t py = 58 - (int32_t)(ui.spec_peak[i] * 48.0f);
            if (py < 8) py = 8;
            if (py > 58) py = 58;
            cv_rect(bx, py, 5, 2, C_WHITE);
        }

        for (y = 0; y < h_refl; y += 4) {
            int32_t seg_h = (h_refl - y) >= 3 ? 3 : (h_refl - y);
            cv_rect(bx, 62 + y, 5, seg_h, C_MINT_DIM);
        }
    }
    cv_blit(0, 52);

    /* Band 3 (y 146..240, hauteur 94 px) : Mini-piano (y 3..39) + 6 Pads carres 36x36 (y 44..80) */
    cv_begin(240, 94, C_BLACK);

    for (i = 0; i < 16u; i++) {
        uint8_t k = WK[i];
        int32_t kx = 8 + (int32_t)i * 14;
        int lit = ((ui.keys >> k) & 1u) || (kbd_held_cnt[k] > 0u) || ((latch >> k) & 1u);
        if (lit) {
            fill_round_rect(kx, 3, 12, 36, 2, C_MINT);
            cv_rect(kx + 2, 33, 8, 3, C_WHITE);
        } else {
            draw_round_rect(kx, 3, 12, 36, 2, C_DIM, C_BLACK);
        }
    }
    for (i = 0; i < 11u; i++) {
        uint8_t k = BK[i];
        int32_t kx = 8 + (int32_t)AT[i] * 14 + 9;
        int lit = ((ui.keys >> k) & 1u) || (kbd_held_cnt[k] > 0u) || ((latch >> k) & 1u);
        if (lit) {
            fill_round_rect(kx, 3, 8, 21, 1, C_MINT);
            cv_rect(kx + 1, 19, 6, 3, C_WHITE);
        } else {
            draw_round_rect(kx, 3, 8, 21, 1, C_GRAY, C_BLACK);
        }
    }

    if (latch) {
        kbd_latch_mask &= ~latch;
        ui.redraw = 1u;
    }

    pad_sub[0] = (char)('A' + (set.bank & 7u));
    pad_sub[2] = 0;
    for (i = 0; i < 6u; i++) {
        int32_t px = 4 + (int32_t)i * 39;
        int lit = ((pad_held_mask >> i) & 1u) || (now < pad_flash_until[i]);
        int_text((int32_t)i + 1, n);
        pad_sub[1] = (char)('1' + i);
        if (lit) {
            fill_round_rect(px, 44, 36, 36, 3, C_MINT);
            cv_rect(px + 4, 46, 28, 2, C_WHITE);
            cv_text(px + (36 - text_w(&FONT_B, n)) / 2, 46, &FONT_B, n, C_BLACK);
            cv_text(px + (36 - text_w(&FONT_XS, pad_sub)) / 2, 64, &FONT_XS, pad_sub, C_BLACK);
        } else {
            draw_round_rect(px, 44, 36, 36, 3, C_DIM, C_BLACK);
            cv_rect(px + 4, 45, 28, 2, C_MINT_DIM);
            cv_text(px + (36 - text_w(&FONT_B, n)) / 2, 46, &FONT_B, n, C_WHITE);
            cv_text(px + (36 - text_w(&FONT_XS, pad_sub)) / 2, 64, &FONT_XS, pad_sub, C_MINT);
        }
    }
    cv_blit(0, 146);
}

/* ------------------------------------------------- Screen 2 : Knobs/P-6 --- */
static void draw_screen_fx(uint32_t now)
{
    static const char *const PORT[NPORTS] = {"USB", "BLE", "TRS"};
    char t[32], p6v[16], raw[16];
    uint32_t i;
    const p6_param_t *p = &P6_PARAMS[ui.active_idx];
    uint8_t val = set.cc_vals[ui.active_idx];

    /* Band 1 (y 0..38) */
    cv_begin(240, 38, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_MINT);
    } else {
        draw_round_rect(6, 4, 228, 28, 3, C_DIM, C_BLACK);
        cv_text(12, 11, &FONT_XS, CAT_TITLE[p->cat], C_MINT);
        t[0] = 0;
        text_cat(t, P6_PAGES[set.page].sub);
        if (set.gran_ch >= 16u) {
            text_cat(t, "  TOUS");
        } else {
            text_cat(t, "  CH");
            int_text((int32_t)set.gran_ch + 1, raw);
            text_cat(t, raw);
        }
        cv_text(228 - text_w(&FONT_XS, t), 11, &FONT_XS, t, C_GRAY);
    }
    cv_blit(0, 0);

    /* Band 2 (y 38..154) */
    cv_begin(240, 116, C_BLACK);
    draw_round_rect(6, 2, 228, 110, 3, C_DIM, C_BLACK);
    {
        int32_t nw, vw, fill_w;

        t[0] = 0;
        text_cat(t, UI_TITLE "  ");
        text_cat(t, ui.active_src < NPORTS ? PORT[ui.active_src] : "KNOB");
        cv_text(12, 8, &FONT_XS, t, C_GRAY);

        t[0] = 0;
        text_cat(t, "CC ");
        int_text((int32_t)p->cc, raw);
        text_cat(t, raw);
        cv_text(228 - text_w(&FONT_XS, t), 8, &FONT_XS, t, C_GRAY);

        nw = text_w(&FONT_B, p->name);
        if (nw <= 216)
            cv_text(12, 25, &FONT_B, p->name, C_WHITE);
        else
            cv_text(12, 29, &FONT_XS, p->name, C_WHITE);

        format_p6_value(p, val, p6v);
        vw = cv_text(12, 54, &FONT_B, p6v, C_MINT);

        t[0] = 0;
        text_cat(t, "(");
        int_text((int32_t)val, raw);
        text_cat(t, raw);
        text_cat(t, "/127)");
        cv_text(vw + 10, 59, &FONT_XS, t, C_GRAY);

        cv_text(228 - text_w(&FONT_XS, set.fine_step == 4u ? "x4" : "x1"), 59, &FONT_XS,
                set.fine_step == 4u ? "x4" : "x1", C_GRAY);

        draw_round_rect(12, 84, 216, 20, 3, C_DIM, C_BLACK);
        if (p->disp == DISP_PITCH24 || p->disp == DISP_PITCH12 || p->disp == DISP_FINE50
            || p->disp == DISP_BIP100 || p->disp == DISP_PAN)
            cv_rect(120, 82, 1, 24, C_GRAY);
        fill_w = ((int32_t)val * 212 + 63) / 127;
        if (fill_w > 0) {
            fill_round_rect(14, 86, fill_w, 16, 2, C_MINT);
            if (fill_w >= 3)
                cv_rect(14 + fill_w - 2, 87, 2, 14, C_WHITE);
        }
    }
    cv_blit(0, 38);

    /* Band 3 (y 154..240) */
    cv_begin(240, 86, C_BLACK);
    for (i = 0; i < 4u; i++) {
        uint8_t idx = P6_PAGES[set.page].idx[i];
        const p6_param_t *kp = &P6_PARAMS[idx];
        uint8_t kv = set.cc_vals[idx];
        int32_t x = 4 + (int32_t)i * 58;
        int lit = ui.enc_turned_at[i] && (now - ui.enc_turned_at[i] < 450u);
        int is_sel = (idx == ui.active_idx);
        int32_t bar_w = ((int32_t)kv * 46 + 63) / 127;

        draw_round_rect(x, 6, 56, 72, 3, (lit || is_sel) ? C_MINT : C_DIM, C_BLACK);

        t[0] = 'K';
        t[1] = (char)('1' + i);
        t[2] = 0;
        cv_text(x + 5, 11, &FONT_XS, t, lit ? C_MINT : C_GRAY);

        format_p6_value(kp, kv, p6v);
        cv_text(x + 51 - text_w(&FONT_XS, p6v), 11, &FONT_XS, p6v, C_WHITE);

        cv_text(x + 5, 31, &FONT_XS, kp->short_name, is_sel ? C_WHITE : C_GRAY);

        draw_round_rect(x + 5, 58, 46, 10, 2, C_DIM, C_BLACK);
        if (bar_w > 2)
            fill_round_rect(x + 6, 59, bar_w - 2, 8, 1, C_MINT);
    }
    cv_blit(0, 154);
}

/* ------------------------------------------- Screen 3 : Menu Reglages ----- */
static void draw_screen_menu(uint32_t now)
{
    char val_txt[16];
    uint32_t i;

    /* Band 1 (y 0..36) */
    cv_begin(240, 36, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 5, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 5, &FONT_B, ui.msg[1], C_MINT);
    } else {
        draw_round_rect(6, 3, 228, 28, 3, C_DIM, C_BLACK);
        cv_text(12, 10, &FONT_XS, UI_TITLE " : REGLAGES", C_MINT);
        cv_text(228 - text_w(&FONT_XS, set_dirty ? "SAVE*" : "HOME:Sortir"), 10, &FONT_XS,
                set_dirty ? "SAVE*" : "HOME:Sortir", set_dirty ? C_MINT : C_GRAY);
    }
    cv_blit(0, 0);

    /* Band 2 (y 36..176) : 4 lignes claires sans abreviation */
    cv_begin(240, 140, C_BLACK);
    for (i = 0; i < MENU_ITEMS; i++) {
        int32_t y = 8 + (int32_t)i * 31;
        int sel = (i == (uint32_t)ui.menu_sel);
        draw_round_rect(6, y, 228, 27, 3, sel ? C_MINT : C_DIM, C_BLACK);
        if (sel)
            cv_rect(8, y + 4, 3, 19, C_MINT);

        cv_text(14, y + 7, &FONT_XS, MENU_LIST[i].label, sel ? C_WHITE : C_GRAY);
        format_menu_val((uint8_t)i, val_txt);
        cv_text(227 - text_w(&FONT_XS, val_txt), y + 7, &FONT_XS, val_txt, sel ? C_MINT : C_WHITE);
    }
    cv_blit(0, 36);

    /* Band 3 (y 176..240) : Boite explication en bas + guide */
    cv_begin(240, 64, C_BLACK);
    draw_round_rect(6, 2, 228, 44, 3, C_DIM, C_BLACK);
    cv_text(12, 8, &FONT_XS, MENU_LIST[ui.menu_sel].desc1, C_WHITE);
    cv_text(12, 25, &FONT_XS, MENU_LIST[ui.menu_sel].desc2, C_MINT);
    cv_text(8, 50, &FONT_XS, "SELECT:Nav  K1:Modif  SAVE:Sauver", C_GRAY);
    cv_blit(0, 176);
}

static void draw(void)
{
    uint32_t now = plat_ms();
    if (ui.screen == SCR_PERF)
        draw_screen_perf(now);
    else if (ui.screen == SCR_FX)
        draw_screen_fx(now);
    else
        draw_screen_menu(now);
}

void app_ui_init(void)
{
    touch_on(1);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.screen = SCR_PERF;
    ui.active_idx = P6_PAGES[set.page].idx[0];
    ui.active_src = 3u;
    ui.redraw = 1u;
}

void app_frame(void)
{
    static uint32_t lit_until, last_ble, last_spec_ms;
    static const float DECAY_RATE[3] = {7.6f, 4.0f, 1.95f};   /* Rapide ~0.65s, Moyen ~1.25s, Long ~2.5s */
    static const float PEAK_DROP[3]  = {0.75f, 0.42f, 0.24f};
    uint32_t i, now = plat_ms();
    int spec_active = 0;
    input();
    speak();

    if (clk_active && now - clk_last_ms > 600u) {
        clk_active = 0u;
        clk_bpm = 0u;
        ui.redraw = 1u;
    }

    if (rx_pc_seq != ui.last_rx_pc) {
        ui.last_rx_pc = rx_pc_seq;
        ui.redraw = 1u;
    }

    if (rx_note_seq != ui.last_rx_note) {
        ui.last_rx_note = rx_note_seq;
        ui.disp_note = rx_note_val;
        ui.disp_note_on = 1u;
        ui.disp_note_until = now + 1200u;
        trigger_spectrum(rx_note_val, rx_note_vel, now);
        ui.redraw = 1u;
    }

    if (rx_note_off_seq != ui.last_rx_note_off) {
        ui.last_rx_note_off = rx_note_off_seq;
        if (rx_note_held == 0u)
            ui.disp_note_until = now + 900u;
        ui.redraw = 1u;
    }

    if (ui.disp_note_until && now >= ui.disp_note_until && rx_note_held == 0u && ui.keys == 0u) {
        ui.disp_note_until = 0u;
        ui.redraw = 1u;
    }

    if (rx_perf_wake_seq != ui.last_perf_wake) {
        ui.last_perf_wake = rx_perf_wake_seq;
        if (ui.screen == SCR_FX)
            ui.screen = SCR_PERF;
        ui.redraw = 1u;
    }

    if (rx_cc_seq != ui.last_rx_cc) {
        ui.last_rx_cc = rx_cc_seq;
        ui.active_idx = rx_cc_idx;
        ui.active_src = rx_cc_port;
        ui.screen = SCR_FX;
        ui.redraw = 1u;
    }

    if (clk_seq != ui.last_clk_seq) {
        ui.last_clk_seq = clk_seq;
        if (ui.screen == SCR_PERF)
            ui.redraw = 1u;
    }

    for (i = 0; i < SPEC_NBARS; i++)
        if (ui.spec_env[i] > 0.008f || ui.spec_bar[i] > 0.008f || ui.spec_peak[i] > 0.008f)
            spec_active = 1;

    if (spec_active || rx_note_held || ui.keys || pad_held_mask || (now < ui.spec_hold_until) || (now - last_spec_ms < 220u)) {
        uint8_t d_idx = set.spec_dur <= 2u ? set.spec_dur : 0u;
        float dt = (float)(now - last_spec_ms) * 0.001f;
        float bpm_hz, rel_decay, peak_drop;
        int holding = (rx_note_held > 0u) || (ui.keys != 0u) || (now < ui.spec_hold_until);
        if (dt <= 0.0f || dt > 0.08f)
            dt = 0.016f;
        last_spec_ms = now;

        bpm_hz = (clk_active && clk_bpm > 0u) ? ((float)clk_bpm / 60.0f) : 2.0f;
        ui.spec_phase += dt * bpm_hz * 6.2831853f;
        if (ui.spec_phase > 628.31853f)
            ui.spec_phase -= 628.31853f;

        rel_decay = 1.0f - DECAY_RATE[d_idx] * dt;
        if (rel_decay < 0.45f) rel_decay = 0.45f;
        if (rel_decay > 0.995f) rel_decay = 0.995f;
        peak_drop = PEAK_DROP[d_idx] * dt;

        for (i = 0; i < SPEC_NBARS; i++) {
            float w1 = 0.5f + 0.5f * fm_sinf(ui.spec_phase * 2.0f + (float)i * 0.42f);
            float w2 = 0.5f + 0.5f * fm_sinf(ui.spec_phase * 1.0f - (float)i * 0.27f);
            float wave = 0.65f * w1 + 0.35f * w2;
            float mod;

            if (!holding) {
                ui.spec_env[i] *= rel_decay;
                if (ui.spec_env[i] < 0.008f)
                    ui.spec_env[i] = 0.0f;
                mod = 0.72f + 0.28f * wave;
            } else {
                mod = 0.62f + 0.38f * wave;
            }

            ui.spec_bar[i] = ui.spec_env[i] * mod;
            if (ui.spec_bar[i] < 0.008f)
                ui.spec_bar[i] = 0.0f;

            if (ui.spec_peak[i] > ui.spec_bar[i])
                ui.spec_peak[i] -= peak_drop;
            if (ui.spec_peak[i] < ui.spec_bar[i])
                ui.spec_peak[i] = ui.spec_bar[i];
            if (ui.spec_peak[i] < 0.008f)
                ui.spec_peak[i] = 0.0f;
        }
        if (ui.screen == SCR_PERF)
            ui.redraw = 1u;
    } else {
        last_spec_ms = now;
    }

    for (i = 0; i < 4u; i++) {
        if (ui.enc_turned_at[i] && now - ui.enc_turned_at[i] < 500u && now > lit_until)
            lit_until = ui.enc_turned_at[i] + 450u;
    }
    if (lit_until && now >= lit_until) {
        lit_until = 0u;
        ui.redraw = 1u;
    }

    if (FM1B_BLE_CENTRAL) {
        static int found;
        int n = ui.looking ? btdev_count() : 0, ev;
        btdev_page(ui.looking && !set.ble_off);
        if (n > found && btdev_pick() < n)
            ble_device_say();
        found = n;
        while ((ev = btdev_event()) != BTDEV_NONE)
            if (ev == BTDEV_CONNECTED || ev == BTDEV_NO_ANSWER || ev == BTDEV_LOST)
                app_say("DEVICE", btdev_word(ev));
    }

    if ((uint32_t)(plat_ble_connected() | plat_ble_device() << 1) != last_ble
        || (ui.msg_until && now >= ui.msg_until)) {
        last_ble = (uint32_t)(plat_ble_connected() | plat_ble_device() << 1);
        if (now >= ui.msg_until)
            ui.msg_until = 0u;
        ui.redraw = 1u;
    }

    if (ui.redraw) {
        ui.redraw = 0u;
        draw();
    }
}

/* ------------------------------------------------------------ companion --- */
int app_file_busy(void) { return 0; }
void app_file_changed(uint32_t obj)
{
    if (obj != OBJ_SETTINGS)
        return;
    settings_load();
    set_dirty = 0u;
    ui.active_idx = P6_PAGES[set.page].idx[0];
    ui.redraw = 1u;
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "screen"))
        *got = (int)ui.screen;
    else if (!strcmp(what, "bank"))
        *got = (int)set.bank;
    else if (!strcmp(what, "pad_ch"))
        *got = (int)set.pad_ch + 1;
    else if (!strcmp(what, "gran_ch"))
        *got = (int)set.gran_ch + 1;
    else if (!strcmp(what, "spec_dur"))
        *got = (int)set.spec_dur;
    else if (!strcmp(what, "bpm"))
        *got = (int)clk_bpm;
    else if (!strcmp(what, "step"))
        *got = (int)seq_step;
    else if (!strcmp(what, "dirty"))
        *got = (int)set_dirty;
    else if (!strcmp(what, "last_cc"))
        *got = (int)P6_PARAMS[ui.active_idx].cc;
    else if (!strcmp(what, "last_val"))
        *got = (int)set.cc_vals[ui.active_idx];
    else
        return 0;
    return 1;
}
#endif