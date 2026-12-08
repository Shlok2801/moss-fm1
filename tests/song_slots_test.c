/* SPDX-License-Identifier: GPL-3.0-only */
/* MOSS v2 SONG SLOTS (project.c song_switch, storage.c OBJ_SONG0), on the simulated flash: three songs, each its own
 * sections A..D and song order; song 1's in SLOOP's place, songs 2 and 3's where the USR3 sample slot was. A switch
 * writes the song that was on, reads the other; which song is on survives a power cycle; songs never touch USR1,
 * USR2 or USR4; USR3 never reads them as a sample. Exit status: failed checks. */
#include "../firmware/hal/fm1_flash_id.h"   /* (FL_JEDEC_OK, which the harness does not pull in) */
#include "editor_host.c"
static int fails;
static void check(int c, const char *what) { printf("song_slots: %-84s %s\n", what, c ? "ok" : "FAIL"); fails += !c; }
static void boot(void)
{
    persist_boot();
    settings_init();
    autosave_resume();
    layers_init();
    go_home();
}
/* a loop whose drum step 0 marks it (lane `mark`), stored as section s of the song on */
static void store(uint32_t s, uint32_t mark)
{
    memset(TDRUM->dstep, 0, sizeof TDRUM->dstep);
    dstep_set(&TDRUM->dstep[0], mark, LV_NORM, 0);
    section_store(s);
}
static int has(uint32_t s, uint32_t mark)
{
    return proj_ok(&proj_slot[s]) && dstep_has(&proj_slot[s].t[TRK_DRUM].dstep[0], mark);
}
int main(void)
{
    static uint8_t usr[3][0x1000];
    uint32_t i;
    harness_init();
    memset(nor, 0xFF, sizeof nor);
    for (i = 0; i < 3u; i++)                          /* USR1, USR2, USR4: bytes that must never change */
        memset(nor + SMP_USER_OFF(i == 2u ? 3u : i), 0x5A + (int)i, 0x1000u), memcpy(usr[i], nor + SMP_USER_OFF(i == 2u ? 3u : i), 0x1000u);
    boot();
    check(song_cur == 0u, "a first power-on: song 1");
    store(0, 1);                                      /* song 1: A (lane 1), B (lane 2) */
    store(1, 2);
    arrangement.count = 2, arrangement.entry[0].scene = 0, arrangement.entry[0].bars = 2;
    arrangement.entry[1].scene = 1, arrangement.entry[1].bars = 2;
    sections_write();
    check(song_switch(1) == 0 && song_cur == 1u, "SAVE + 15 twice: song 2 on");
    check(!proj_ok(&proj_slot[0]) && !proj_ok(&proj_slot[1]), "song 2: no sections yet");
    store(0, 5);                                      /* song 2: A (lane 5) */
    sections_write();
    song.playing = 1;
    check(song_switch(2) == 1 && song_cur == 1u, "playing: no switch (STOP FIRST)");
    song.playing = 0;
    check(song_switch(0) == 0 && song_cur == 0u && has(0, 1) && has(1, 2), "back to song 1: its A and B as they were");
    check(arrangement.count == 2u, "song 1's song order back");
    check(song_switch(1) == 0 && has(0, 5) && !proj_ok(&proj_slot[1]), "song 2 again: its own A");
    check(dstep_has(&TDRUM->dstep[0], 5), "the loop: song 2's first section");
    for (i = 0; i < 400; i++) ui_frame();             /* (quiet: the settings, which song is on) */
    persist_flush_now();
    boot();                                           /* a power cycle */
    check(song_cur == 1u && has(0, 5) && !proj_ok(&proj_slot[1]), "power cycle: song 2 still on, its sections read");
    check(song_switch(2) == 0 && song_cur == 2u && !proj_ok(&proj_slot[0]), "song 3: empty");
    store(3, 9);
    sections_write();
    check(song_switch(0) == 0 && has(0, 1) && has(1, 2) && !proj_ok(&proj_slot[3]), "song 1: untouched by songs 2 and 3");
    check(song_switch(2) == 0 && has(3, 9), "song 3: its D kept");
    for (i = 0; i < 3u; i++)
        check(!memcmp(usr[i], nor + SMP_USER_OFF(i == 2u ? 3u : i), 0x1000u), i == 0u ? "USR1's flash untouched" :
              i == 1u ? "USR2's flash untouched" : "USR4's flash untouched");
    smp_user_scan(SMP_RETIRED);
    check(!usr_nz[SMP_RETIRED], "USR3 (songs there now): never read as a sample");
    printf("song_slots: %s\n", fails ? "FAILED" : "all checks ok");
    return fails != 0;
}
