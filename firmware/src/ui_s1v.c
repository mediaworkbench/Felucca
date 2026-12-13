/* SPDX-License-Identifier: GPL-3.0-only
 * Part of Felucca: free software under the GNU General Public License, version 3 only (see LICENSE) */
/* S1VAV's own pages (EDIT family, an S1VAV track only, after EDIT 2 and OSC 2; eng_s1v.c):
 *   DRAW       DRAW (OFF STEP SLOP)  MULT  STEP (1..16: the cursor)  LEVL (that step's level, -64..63)
 *   CHOP       OVTN  COMB  SRC (PLS SAW SUB)  MASK (a pattern of slices for SRC; OWN: one made by hand)
 *   CHOP STEP  SRC  STEP (the cursor)  ON (that slice plays)  SHIFT (turns SRC's mask round; the slices that play)
 * DRAW, MULT, OVTN, COMB are the track's parameters (params.c page_desc hands them out as any other; MULT OVTN COMB
 * record as motion); the rest edit a value of the wave or a bit of a mask, shown in s1v_show (as TB-3PO's settings:
 * page_desc's pointer, ui_input.c edit_param -> s1v_knob), one undo a knob gesture (SAVE held). The cursor and SRC are one for the pages and not stored.
 * The panel: DRAW the sixteen levels round the middle line (SLOP: the line through them), THEME while DRAW is on, the
 * cursor ACCENT; CHOP the three masks, a row each, SRC's bright, the cursor framed on CHOP STEP. Included by ui_graph.c */
#if S1V_ON
static int32_t accel(uint32_t role, int32_t s, int32_t range);   /* (ui_input.c) */

static const uint16_t S1V_MASKS[] = {0xFFFF, 0x5555, 0xAAAA, 0x3333, 0x0F0F, 0x00FF, 0x1111, 0x7777, 0x4949, 0xFF7F};   /* bit
                                                                                                             * k slice k + 1 */
#define S1V_NMASK NELEM(S1V_MASKS)
static const char *const N_S1V_MASK[S1V_NMASK + 1u] = {"ALL", "ODD", "EVEN", "PAIRS", "FOURS", "HALF", "1 OF 4", "3 OF 4",
                                                       "3+3+2", "HOLE", "OWN"};
static const char *const N_S1V_SRC[] = {"PLS", "SAW", "SUB"};
enum { S1K_STEP, S1K_LEVL, S1K_SRC, S1K_MASK, S1K_ON, S1K_SHIFT, S1K_N, S1K_P = 0x80 };   /* S1K_P: page_t's id itself */
static const param_desc_t S1V_KD[S1K_N] = {
    {"STEP", F_INT, 1, 16, 1, 0, "/16"},
    {"LEVL", F_INT, -64, 63, 0, 0, 0},
    {"SRC", F_ENUM, 0, 2, 0, N_S1V_SRC, 0},
    {"MASK", F_ENUM, 0, (int16_t)S1V_NMASK, 0, N_S1V_MASK, 0},
    {"ON", F_ONOFF, 0, 1, 1, 0, 0},
    {"SHIFT", F_INT, 0, 16, 16, 0, "/16"},
};
static const uint8_t S1V_PAGE[3][4] = {
    {S1K_P, S1K_P, S1K_STEP, S1K_LEVL},              /* DRAW */
    {S1K_P, S1K_P, S1K_SRC, S1K_MASK},               /* CHOP */
    {S1K_SRC, S1K_STEP, S1K_ON, S1K_SHIFT},          /* CHOP STEP */
};
static int16_t s1v_show[S1K_N];
static uint8_t s1v_cur, s1v_src;                     /* the cursor 0..15; 0 PLS 1 SAW 2 SUB */

static int s1v_graph(uint32_t g) { return g >= GR_S1DRAW && g <= GR_S1STEP; }
static int s1v_on(void) { return TSEL->eng_req % NENGINES == ENGI_S1V; }
static uint32_t s1v_key(const page_t *pg, uint32_t slot) { return S1V_PAGE[(pg->graph - GR_S1DRAW) % 3u][slot & 3u]; }

static uint32_t s1v_mask_of(uint32_t m)              /* the MASK pattern m is; S1V_NMASK: OWN */
{
    uint32_t i;
    for (i = 0; i < S1V_NMASK && S1V_MASKS[i] != m; i++)
        ;
    return i;
}
static int32_t s1v_get(const track_t *t, uint32_t k)
{
    uint32_t m = s1v_mask(t->p, s1v_src), i, n = 0;
    switch (k) {
    case S1K_STEP: return s1v_cur + 1;
    case S1K_LEVL: return clamp(t->p[P_S1V_WAVE + s1v_cur], 0, 127) - 64;
    case S1K_SRC: return s1v_src;
    case S1K_MASK: return (int32_t)s1v_mask_of(m);
    case S1K_ON: return (int32_t)(m >> s1v_cur) & 1;
    default:
        for (i = 0; i < 16u; i++)
            n += (m >> i) & 1u;
        return (int32_t)n;
    }
}
/* params.c page_desc on one of the pages: 0 = the page's id is a parameter of the track */
static const param_desc_t *s1v_page_desc(const page_t *pg, uint32_t slot, int16_t **vp)
{
    uint32_t k = s1v_key(pg, slot);
    if (k == S1K_P)
        return 0;
    if (!s1v_on()) {                                 /* (the engine changed before ui_draw left the page) */
        *vp = 0;
        return 0;
    }
    s1v_show[k] = (int16_t)s1v_get(TSEL, k);
    *vp = &s1v_show[k];
    return &S1V_KD[k];
}
/* the undo copy before field k's edit: one per knob gesture (SAVE held), as FM6's patch (ui_fm6op.c fop_write) */
static void s1v_undo(track_t *t, uint32_t k)
{
    edit_undo_take(t, 0x2000u | (uint32_t)s1v_src << 8 | k << 4 | s1v_cur, UNDO_SOUND);
}
/* KNOB slot turned by steps: 1 = taken, 0 = a parameter (ui_input.c edit_param goes on with it) */
static int s1v_knob(uint32_t slot, int32_t steps)
{
    uint32_t k = s1v_key(cur_page(), slot), m;
    track_t *t = TSEL;
    int32_t v, n;
    if (k == S1K_P)
        return !s1v_on();
    if (!s1v_on() || !steps)
        return 1;
    m = s1v_mask(t->p, s1v_src);
    if (k == S1K_SHIFT) {                            /* a slice a detent, right: later */
        uint32_t r = (uint32_t)steps & 15u;
        s1v_undo(t, k);
        s1v_mask_put(t->p, s1v_src, (m << r | m >> (16u - r)) & 0xFFFFu);
        motion_undo_done(t);
        return 1;
    }
    v = s1v_get(t, k);
    n = param_turn(&S1V_KD[k], v, accel(EN_K1 + slot, steps, acc_range(&S1V_KD[k])));
    if (n == v || (k == S1K_MASK && n >= (int32_t)S1V_NMASK))   /* (OWN is shown, not picked) */
        return 1;
    if (k == S1K_STEP || k == S1K_SRC) {
        if (k == S1K_STEP)
            s1v_cur = (uint8_t)(n - 1);
        else
            s1v_src = (uint8_t)n;
        return 1;
    }
    s1v_undo(t, k);
    if (k == S1K_LEVL)
        t->p[P_S1V_WAVE + s1v_cur] = (int16_t)(n + 64);
    else
        s1v_mask_put(t->p, s1v_src, k == S1K_MASK ? S1V_MASKS[clamp(n, 0, (int32_t)S1V_NMASK - 1)] : m ^ 1u << s1v_cur);
    motion_undo_done(t);
    return 1;
}

static uint32_t s1v_sig(const track_t *t)            /* what the panel shows (ui_graph.c graph_hash) */
{
    uint32_t i, h = (s1v_cur + 1u) * 40503u ^ (s1v_src + 1u) * 7919u;
    for (i = 0; i < 16u; i++)
        h = (h ^ (uint32_t)t->p[P_S1V_WAVE + i]) * 16777619u;
    for (i = 0; i < 7u; i++)
        h = (h ^ (uint32_t)t->p[P_S1V_MASK + i]) * 16777619u;
    return (h ^ (uint32_t)t->p[P_S1V_DRAW] ^ (t->p[P_E0] ? 0x100u : 0u) ^ (t->p[P_S1V_OVTN] ? 0x200u : 0u)) * 16777619u;
}
static void graph_s1v(const track_t *t, uint32_t g, uint16_t c)
{
    uint32_t i, r;
    if (g == GR_S1DRAW) {
        int32_t mid = 56, on = t->p[P_S1V_DRAW] > 0, px = 0, py = 0;
        cv_text(PANEL_X0, 4 - GOY, &AF_S, on ? t->p[P_E0] ? "DRAWN WAVE" : "DRAWN WAVE: PLS IS AT 0" : "DRAW OFF: PULSE", T_MID);
        cv_rect(PANEL_X0, mid, 220, 1, T_RAISE);
        for (i = 0; i < 16u; i++) {                  /* 13 wide, 14 apart: 9 .. 231 is 2 + 16 x 14 - 1 */
            int32_t x = 9 + (int32_t)i * 14, v = (clamp(t->p[P_S1V_WAVE + i], 0, 127) - 64) / 2, y = mid - v;
            uint16_t k = i == s1v_cur ? T_ACCENT : !on ? T_DIM : t->p[P_S1V_DRAW] == S1V_DRAW_SLOP ? T_RAISE : c;
            if (v >= 0)
                cv_rect(x, y, 12, v + 1, k);
            else
                cv_rect(x, mid, 12, 1 - v, k);
            if (on && t->p[P_S1V_DRAW] == S1V_DRAW_SLOP && i)
                cv_line_t(px, py, x + 6, y, c, 2);
            px = x + 6;
            py = y;
        }
        return;
    }
    cv_text(PANEL_X0, 4 - GOY, &AF_S, t->p[P_S1V_OVTN] ? "SLICES PLAYING" : "OVTN 0: NO CHOP", T_MID);
    for (r = 0; r < 3u; r++) {
        uint32_t m = s1v_mask(t->p, r);
        int32_t y = 24 + (int32_t)r * 22;
        int sel = r == s1v_src;
        GFX_HOOK_ALIGN(0, y + 2, 0, y + 14, AL_V, "chop source label on its slices' line");
        cv_text(PANEL_X0, y + 1, &AF_S, N_S1V_SRC[r], sel ? T_TEXT : T_DIM);
        for (i = 0; i < 16u; i++) {                  /* 10 wide, 12 apart */
            int32_t x = 40 + (int32_t)i * 12;
            if (g == GR_S1STEP && sel && i == s1v_cur)
                cv_rect(x - 1, y - 1, 12, 18, T_ACCENT);
            cv_rect(x, y, 10, 16, (m >> i) & 1u ? sel ? c : T_MID : T_RAISE);
        }
    }
}
#else
static int s1v_graph(uint32_t g) { (void)g; return 0; }
static int s1v_knob(uint32_t slot, int32_t steps) { (void)slot; (void)steps; return 1; }
static const param_desc_t *s1v_page_desc(const page_t *pg, uint32_t slot, int16_t **vp)
{
    (void)pg; (void)slot;
    *vp = 0;
    return 0;
}
static uint32_t s1v_sig(const track_t *t) { (void)t; return 0; }
static void graph_s1v(const track_t *t, uint32_t g, uint16_t c) { (void)t; (void)g; (void)c; }
#endif
