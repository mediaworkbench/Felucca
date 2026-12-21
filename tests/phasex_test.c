/* SPDX-License-Identifier: GPL-3.0-only */
/* This fork's PHASE presets (src/phase_more.c, FELUCCA_PHASEX) on the Mac, through hostsim.c as regress.c.
 *   build/host/phasex_test                 (run_tests.sh)
 * 1. the same engine: ENGINES[2] is ENG_PHASE_X, and every field of it but presets / npresets is Felucca-Engines'
 *    ENG_PHASE's (the struct byte for byte, its strings by their text): an upstream change of PHASE's controls,
 *    callbacks or knobs fails here until phase_more.c follows it.
 * 2. the first six are ENG_PHASE's presets as they are, in its order (a stored PRESET number keeps its sound).
 * 3. the 11 more: names of at most 10 characters and unique, every E value within its edit range, A D S R 0..127,
 *    FX sends 0..127, a demo pattern; category.c gives each a category.
 * 4. level: 8 held notes, dry, LEVEL 80: each new preset's RMS within the six's span (RESO's -12.8 dB .. ORGAN's
 *    +5.3 dB around their median, 1 dB of slack), its peak below the mix's full scale. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include "../firmware/src/category.c"

static int fails;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

static void same_text(const char **a, const char *const *b, const char *what)
{
    if (*a == *b)
        return;
    CHECK(*a && *b && !strcmp(*a, *b), "%s differs (%s / %s)", what, *a ? *a : "0", *b ? *b : "0");
    *a = *b;                                     /* the same text: compare the rest byte for byte */
}

static double phrase_db(uint32_t pi, double *peak)
{
    static const uint8_t N[8] = {48, 60, 55, 63, 67, 51, 72, 58};
    static int32_t o[2 * CTL];
    uint32_t s, i, j, n = 0;
    double sum = 0;
    memset(trk, 0, sizeof trk);
    eng_mem_owner[0] = 0;
    host_tracks_init();
    host_preset(&trk[0], 2, pi);
    trk[0].p[P_DIST] = trk[0].p[P_CHOR] = trk[0].p[P_DLY] = trk[0].p[P_REV] = 0;
    trk[0].p[P_LEVEL] = 80;
    *peak = 0;
    for (s = 0; s < 8u; s++) {
        trk_note_on(&trk[0], N[s], 100);
        for (i = 0; i < FS / 2u; i += CTL) {
            if (i / CTL == (FS * 3u / 8u) / CTL)
                trk_note_off(&trk[0], N[s]);
            mix_block(o, CTL);
            for (j = 0; j < 2u * CTL; j++, n++) {
                sum += (double)o[j] * o[j];
                if (fabs((double)o[j]) > *peak)
                    *peak = fabs((double)o[j]);
            }
        }
    }
    return 10 * log10(sum / n + 1e-9);
}

int main(void)
{
    const engine_t *X = ENGINES[2], *P = &ENG_PHASE;
    engine_t a, b;
    uint32_t i, k, j;

    /* 1 */
    CHECK(X == &ENG_PHASE_X, "ENGINES[2] is not ENG_PHASE_X");
    memcpy(&a, X, sizeof a);
    memcpy(&b, P, sizeof b);
    same_text(&a.name, &b.name, "name");
    for (k = 0; k < 2u; k++)
        same_text(&a.page_title[k], &b.page_title[k], "page_title");
    for (k = 0; k < 8u; k++) {
        same_text(&a.edit[k].label, &b.edit[k].label, "edit label");
        same_text(&a.edit[k].unit, &b.edit[k].unit, "edit unit");
    }
    a.presets = b.presets;
    a.npresets = b.npresets;
    for (k = 0; k < 8u; k++)
        CHECK(!memcmp(&a.edit[k], &b.edit[k], sizeof a.edit[k]), "edit %u (%s) differs from ENG_PHASE's", k, P->edit[k].label);
    CHECK(!memcmp(&a, &b, sizeof a), "ENG_PHASE_X differs from ENG_PHASE beyond its presets");

    /* 2 */
    CHECK(X->npresets == P->npresets + 11u, "%u presets, want %u", X->npresets, P->npresets + 11u);
    for (i = 0; i < P->npresets && i < X->npresets; i++) {
        preset_t c = X->presets[i];
        CHECK(!strcmp(c.name, P->presets[i].name), "preset %u: %s, want %s", i, c.name, P->presets[i].name);
        c.name = P->presets[i].name;
        CHECK(!memcmp(&c, &P->presets[i], sizeof c), "preset %u (%s) differs from ENG_PHASE's", i, c.name);
    }

    /* 3 */
    for (i = P->npresets; i < X->npresets; i++) {
        const preset_t *p = &X->presets[i];
        CHECK(strlen(p->name) >= 1u && strlen(p->name) <= 10u, "preset %u: name '%s'", i, p->name);
        for (j = 0; j < i; j++)
            CHECK(strcmp(p->name, X->presets[j].name), "preset %u: name '%s' twice", i, p->name);
        for (k = 0; k < 8u; k++)
            CHECK(p->e[k] >= X->edit[k].min && p->e[k] <= X->edit[k].max, "%s: %s %d outside %d..%d", p->name,
                  X->edit[k].label, p->e[k], X->edit[k].min, X->edit[k].max);
        for (k = 0; k < 4u; k++) {
            CHECK(p->env[k] <= 127u, "%s: env[%u] %u", p->name, k, p->env[k]);
            CHECK(p->fx[k] >= 1u && p->fx[k] <= 128u, "%s: fx[%u] %u", p->name, k, p->fx[k]);
        }
        CHECK(p->fenv == 0 && p->mono <= 1u, "%s: fenv %d mono %u", p->name, p->fenv, p->mono);
        CHECK(p->pat >= 1u && p->pat <= NELEM(PATTERNS), "%s: pattern %u", p->name, p->pat);
    }
    CHECK(strlen(PRESET_CAT[2]) == X->npresets, "category.c: %u categories for %u PHASE presets",
          (unsigned)strlen(PRESET_CAT[2]), X->npresets);

    /* 4 */
    {
        double v[64], pk[64], s[6], med, lo, hi;
        uint32_t m, n;
        for (i = 0; i < X->npresets && i < 64u; i++)
            v[i] = phrase_db(i, &pk[i]);
        for (m = 0; m < 6u; m++)
            s[m] = v[m];
        for (m = 0; m < 6u; m++)
            for (n = m + 1; n < 6u; n++)
                if (s[n] < s[m]) { double t = s[m]; s[m] = s[n]; s[n] = t; }
        med = (s[2] + s[3]) / 2;
        lo = s[0] - 1.0;
        hi = s[5] + 1.0;
        for (i = 0; i < X->npresets && i < 64u; i++) {
            printf("  %-11s rms %+6.1f dB   peak %6.0f\n", X->presets[i].name, v[i] - med, pk[i]);
            if (i >= 6u) {
                CHECK(v[i] >= lo && v[i] <= hi, "%s: %+.1f dB outside the six's %+.1f..%+.1f", X->presets[i].name,
                      v[i] - med, lo - med, hi - med);
                CHECK(pk[i] < 32767.0, "%s: peak %.0f", X->presets[i].name, pk[i]);
            }
        }
    }

    printf(fails ? "phasex: %d FAILED\n" : "phasex: all passed (%u presets, ENG_PHASE's fields)\n", fails ? fails : X->npresets);
    return fails != 0;
}
