/* SPDX-License-Identifier: GPL-3.0-only */
/* Shared scene application for firmware and host audio integration tests. */
static uint32_t arrangement_ready(void)
{
    uint32_t i, ready = 0;
    for (i = 0; i < ARR_SCENES; i++)
        if (proj_ok(&proj_slot[i])) ready |= 1u << i;
    return ready;
}

/* the bars a section's loop takes (its longest pattern: ceil(LEN x step / bar), at least 1): the quick
 * chain (seq.c chain_*) plays each of its sections this long */
static uint32_t section_bars(uint32_t s)
{
    const project_t *p = &proj_slot[s & 3u];
    uint32_t k, bars = 1;
    if (!proj_ok(p))
        return 1;
    for (k = 0; k < NTRK; k++) {
        uint32_t len = (uint32_t)clamp(p->t[k].p[P_SLEN], 1, NSTEP), u = div_units((uint32_t)p->t[k].p[P_SDIV] % NDIV_STEP);
        uint32_t b = (len * u + 4u * BEAT_U - 1u) / (4u * BEAT_U);   /* (64 x 8 beats fits 32 bits) */
        if (b > bars)
            bars = b;
    }
    return bars > 64u ? 64u : bars;
}

/* Called only at an audio-block boundary, after validation of all slots at
 * start. The song keeps one tempo and global FX across every section (only the drum
 * level and reverb come from it). */
static void arrangement_apply(uint32_t scene)
{
    uint32_t k;
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        seq_release(t);
        kh_release(t);                            /* (2.7: KBD HOLD's notes, and their MIDI note-offs) */
        trk_all_off(t);
        t->nheld = t->arp_phys = t->arp_note = t->rh_n = t->rskip_n = 0;
        t->arp_ch[0] = t->arp_ch[1] = t->arp_ch[2] = 0;
        t->rskip_lanes = 0;
    }
    proj_apply(&proj_slot[scene], 0);
    for (k = 0; k < NTRK; k++)
        pat_cur[k] = (int8_t)(scene & 3u);            /* (MOSS v2) every track's pattern: this section's */
    sync_reload = 1;
    ui.force = 1;
}

/* ---- song mode keeps the loop you made: PLAY in song mode puts it aside (each section then plays
 * over the tracks), STOP (or the song's end) brings it back */
static project_t song_keep __attribute__((section(".pool")));
static uint8_t song_kept;
static void song_backup(void)                  /* (audio ISR: seq_start) */
{
    proj_capture(&song_keep);
    song_kept = 1;
}
static void song_restore(void)                 /* (audio ISR: seq_stop) */
{
    uint32_t i;
    if (!song_kept)
        return;
    song_kept = 0;
    for (i = 0; i < NTRK; i++) {
        kh_release(&trk[i]);                      /* (2.7: KBD HOLD's notes, and their MIDI note-offs) */
        trk_all_off(&trk[i]);
        trk[i].nheld = trk[i].arp_phys = trk[i].arp_note = 0;
        trk[i].arp_ch[0] = trk[i].arp_ch[1] = trk[i].arp_ch[2] = 0;
    }
    proj_apply(&song_keep, 1);
    song.sel = (uint8_t)(song_keep.sel < NTRK ? song_keep.sel : 0u);
    sync_reload = 1;
    ui.force = 1;
}

/* ---- (MOSS v2) PATTERNS PER TRACK: one track takes its PATTERN from section s (A..D), the others play on.
 * The pattern: its steps, nudges, fill conditions, locks, LEN, DIV, SWG and GATE. Its sound, level, sends and
 * everything else stay as they are (a section, SAVE + 1..4, still swaps all of it). The track keeps its place
 * on the transport grid (its step = the grid's step mod its LEN): on the bar, a pattern a bar long or a whole
 * number of bars starts from its step 1. Called on the bar (audio side, seq.c live_block) or stopped */
static void track_pattern_apply(uint32_t k, uint32_t s)
{
    static const uint8_t PATP[] = {P_SLEN, P_SDIV, P_SSWING, P_SGATE};
    const project_t *p = &proj_slot[s & 3u];
    const proj_trk_t *st;
    track_t *t;
    uint32_t i;
    if (k >= NTRK || !proj_ok(p))
        return;
    st = &p->t[k];
    t = &trk[k];
    seq_release(t);                                   /* (its notes end: a tie must not hang over the change) */
    locks_restore(t);
    for (i = 0; i < sizeof PATP; i++)
        t->p[PATP[i]] = (int16_t)clamp(pt_get(st, PATP[i]), TP[PATP[i]].min, TP[PATP[i]].max);
    memcpy(t->step, st->step, sizeof t->step);
    memset(t->fill, 0, sizeof t->fill);
    for (i = 0; i < NSTEP; i++) {
        uint32_t c = pt_fill(st, i);
        t->micro[i] = (int8_t)clamp(pt_micro(st, i), MICRO_MIN, MICRO_MAX);
        if (c != 3u)
            t->fill[i / 4u] |= (uint8_t)(c << (2u * (i % 4u)));
    }
    for (i = 0; i < NLOCK; i++) {
        const plock_t *l = &st->lock[i];
        if (l->step < NSTEP && l->param < P_COUNT && p_lockable(l->param)) {
            const param_desc_t *d = lock_desc(t, l->param);
            t->lock[i].step = l->step;
            t->lock[i].param = l->param;
            t->lock[i].val = (int16_t)clamp(l->val, d->min, d->max);
        } else {
            t->lock[i].step = LOCK_FREE, t->lock[i].param = 0, t->lock[i].val = 0;
        }
    }
    if (k != TRK_DRUM)
        for (i = 0; i < NSTEP; i++) {                 /* (as proj_apply: a file's values inside their ranges) */
            step_t *x = &t->step[i];
            uint32_t j;
            if (x->n > 4u)
                x->n = 4;
            if (x->time > ST_REST)
                x->time = ST_REST;
            x->vel &= 127u;
            for (j = 0; j < 4u; j++)
                x->note[j] &= 127u;
        }
    t->seq_abs = SEQ_NONE;                            /* (the step the grid is in plays: no catch-up burst) */
    pat_cur[k] = (int8_t)(s & 3u);
    ui.force = 1;
}
