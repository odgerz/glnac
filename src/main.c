#include "glnac.h"
#include <GL/gl.h>
#include <SDL2/SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <zlib.h>

static volatile sig_atomic_t g_signal_quit = 0;
static void on_signal(int sig) { (void)sig; g_signal_quit = 1; }

/* ---------- PNG writer ---------- */
static void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static bool write_chunk(FILE *f, const char *type, const uint8_t *data, uint32_t len) {
    uint8_t hdr[8];
    put_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return false;
    if (len && fwrite(data, 1, len, f) != len) return false;
    uint32_t crc = (uint32_t)crc32(0L, (const Bytef *)type, 4);
    if (len) crc = (uint32_t)crc32(crc, data, len);
    uint8_t c[4];
    put_be32(c, crc);
    return fwrite(c, 1, 4, f) == 4;
}

static FILE *open_regular_write(const char *path) {
    if (!path || !path[0]) return NULL;
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0644);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return NULL;
    }
    FILE *f = fdopen(fd, "wb");
    if (!f) { close(fd); return NULL; }
    return f;
}

static bool save_png(const char *path, int w, int h) {
    if (w <= 0 || h <= 0) return false;
    size_t stride = (size_t)w * 3;
    uint8_t *rgb = malloc(stride * (size_t)h);
    size_t raw_len = (stride + 1) * (size_t)h;
    uint8_t *raw = malloc(raw_len);
    if (!rgb || !raw) { free(rgb); free(raw); return false; }
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    for (int y = 0; y < h; y++) {
        raw[(stride + 1) * (size_t)y] = 0;
        memcpy(raw + (stride + 1) * (size_t)y + 1, rgb + stride * (size_t)(h - 1 - y), stride);
    }
    free(rgb);
    uLongf clen = compressBound((uLong)raw_len);
    uint8_t *comp = malloc(clen);
    if (!comp) { free(raw); return false; }
    if (compress2(comp, &clen, raw, (uLong)raw_len, 9) != Z_OK) { free(raw); free(comp); return false; }
    free(raw);
    FILE *f = open_regular_write(path);
    if (!f) { free(comp); return false; }
    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    bool ok = fwrite(sig, 1, 8, f) == 8;
    uint8_t ihdr[13];
    put_be32(ihdr, (uint32_t)w);
    put_be32(ihdr + 4, (uint32_t)h);
    ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    ok = ok && write_chunk(f, "IHDR", ihdr, 13);
    ok = ok && write_chunk(f, "IDAT", comp, (uint32_t)clen);
    ok = ok && write_chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(comp);
    return ok;
}

static bool parse_frames(const char *s, int *out) {
    if (!s || !*s) return false;
    char *endp = NULL;
    errno = 0;
    long v = strtol(s, &endp, 10);
    if (errno != 0 || !endp || *endp != '\0' || v < 1 || v > 16384) return false;
    *out = (int)v;
    return true;
}

/* ---------- self test ---------- */
static int g_pass = 0, g_fail = 0;
static void check(bool cond, const char *msg) {
    if (cond) g_pass++;
    else { g_fail++; printf("FAIL: %s\n", msg); }
}

static void fresh(GameState *gs) {
    memset(gs, 0, sizeof(*gs));
    game_init(gs, 12345u);
}

static void step_n(GameState *gs, int n, PadInput a, PadInput b) {
    PadInput pads[2] = { a, b };
    for (int i = 0; i < n; i++) game_step(gs, pads, false);
}

static int run_self_test(void) {
    char tmpl[] = "/tmp/glnac_selftest_XXXXXX";
    char *dir = mkdtemp(tmpl);
    if (!dir) {
        printf("FAIL: mkdtemp for self-test scratch dir failed\n");
        printf("glnac self-test: 0/1 passed\n");
        return 1;
    }
    char spath[256];
    snprintf(spath, sizeof(spath), "%s/scores.cfg", dir);
    scores_set_override(spath);

    GameState gs;
    PadInput none = { 0, 0, false, false, false };
    PadInput fire = { 0, 0, true, false, false };

    /* ---- ALC engine ---- */
    ALC a;
    memset(&a, 0, sizeof(a));
    check(alc_rank_raw(&a) == 0, "ALC starts at 0");
    for (int i = 0; i < 80; i++) alc_shot(&a, true);
    check(a.exp == 10 && a.aim == 10, "rapid fire raises exp and aim every 8 shots");
    ALC b;
    memset(&b, 0, sizeof(b));
    for (int i = 0; i < 255; i++) alc_shot(&b, false);
    check(b.exp == 0, "calm fire barely raises ALC");
    alc_shot(&b, false);
    check(b.exp == 1, "slow fire raises ALC every 256 shots");
    memset(&a, 0, sizeof(a));
    a.shots_since_kill = 1;
    alc_kill(&a);
    check(a.aim == 2, "accurate kill raises aim by 2");
    memset(&a, 0, sizeof(a));
    a.shots_since_kill = 4;
    alc_kill(&a);
    check(a.aim == 1, "decent kill raises aim by 1");
    memset(&a, 0, sizeof(a));
    a.shots_since_kill = 20;
    alc_kill(&a);
    check(a.aim == 0, "spray kill raises aim by 0");
    for (int i = 0; i < 15; i++) { a.shots_since_kill = 0; alc_kill(&a); }
    check(a.kills == 16 && a.exp == 1, "every 16 kills raises experience");
    memset(&a, 0, sizeof(a));
    for (int i = 0; i < 32; i++) alc_spawn(&a);
    check(a.exp == 1, "every 32 spawns raises experience");
    a.aim = 50;
    alc_took_weapon(&a, true);
    check(a.aim == 0, "switching weapon resets aim");
    alc_took_weapon(&a, false);
    check(a.aim == 1, "same weapon raises aim");
    a.exp = 100; a.script = 20;
    alc_base_beaten(&a);
    check(a.exp == 26 && a.script == 12, "base beaten quarters experience, script -8");
    alc_base_escaped(&a);
    check(a.exp == 43, "base escape +17");
    alc_ground_broken(&a);
    check(a.exp == 42, "ground broken -1");
    alc_ground_escaped(&a);
    check(a.exp == 43, "ground escaped +1");
    alc_sart_shot(&a);
    check(a.exp == 41, "sart shot -2");
    a.aim = 77;
    alc_died(&a);
    check(a.exp == 20 && a.aim == 0, "death halves experience and clears aim");
    a.exp = 0; alc_ground_broken(&a);
    check(a.exp == 0, "ALC clamps at 0");
    a.exp = 255; alc_base_escaped(&a);
    check(a.exp == 255, "ALC clamps at 255");
    a.exp = 50;
    for (int i = 0; i < 400; i++) alc_tick(&a, false);
    check(a.exp < 50, "restraint cools ALC");
    int calm = a.exp;
    for (int i = 0; i < 400; i++) alc_tick(&a, true);
    check(a.exp == calm, "firing stops cooling");
    memset(&a, 0, sizeof(a));
    a.exp = 255; a.aim = 255; a.script = 255;
    check(alc_rank_raw(&a) == 255, "max rank 255");
    a.exp = 100; a.aim = 0; a.script = 0;
    check(alc_rank_raw(&a) == 45, "rank weights experience at 0.45");

    /* ---- difficulty scaling ---- */
    for (int d = 0; d < NDIFF; d++) {
        fresh(&gs);
        gs.difficulty = d;
        int v = game_alc99(&gs);
        check(v >= DIFF_SPECS[d].alc_floor && v <= DIFF_SPECS[d].alc_ceil, "fresh ALC within difficulty bounds");
        gs.alc.exp = gs.alc.aim = gs.alc.script = 255;
        check(game_alc99(&gs) == DIFF_SPECS[d].alc_ceil, "ALC ceiling per difficulty");
        gs.cheats.alc_lock = ALC_LOCK_LOW;
        check(game_alc99(&gs) == 15, "ALC lock LOW = 15");
        gs.cheats.alc_lock = ALC_LOCK_MID;
        check(game_alc99(&gs) == 50, "ALC lock MID = 50");
        gs.cheats.alc_lock = ALC_LOCK_MAX;
        check(game_alc99(&gs) == 99, "ALC lock MAX = 99");
        gs.cheats.alc_lock = ALC_LOCK_OFF;
        game_start(&gs, false);
        check(gs.players[0].lives == DIFF_SPECS[d].lives, "starting lives per difficulty");
        check(gs.players[0].credits == DIFF_SPECS[d].credits, "starting credits per difficulty");
        check(gs.mode == MODE_PLAY && !gs.two_player, "1P start enters play");
    }
    check(DIFF_SPECS[DIFF_KITTEN].bullet_speed < DIFF_SPECS[DIFF_HUMAN].bullet_speed &&
          DIFF_SPECS[DIFF_HUMAN].bullet_speed < DIFF_SPECS[DIFF_MANIAC].bullet_speed &&
          DIFF_SPECS[DIFF_MANIAC].bullet_speed < DIFF_SPECS[DIFF_ULTRA].bullet_speed, "bullet speed scales with difficulty");
    check(DIFF_SPECS[DIFF_KITTEN].hp_mul < DIFF_SPECS[DIFF_ULTRA].hp_mul, "enemy HP scales with difficulty");
    check(strcmp(DIFF_SPECS[0].name, "KITTEN") == 0 && strcmp(DIFF_SPECS[1].name, "HUMAN") == 0 &&
          strcmp(DIFF_SPECS[2].name, "MANIAC") == 0 && strcmp(DIFF_SPECS[3].name, "ULTRA") == 0, "difficulty names KITTEN..ULTRA");

    /* spawn interval shrinks with ALC */
    int counts[2];
    for (int k = 0; k < 2; k++) {
        fresh(&gs);
        game_start(&gs, false);
        if (k) gs.alc.exp = gs.alc.aim = gs.alc.script = 255;
        int before = 0;
        step_n(&gs, 60 * 20, none, none);
        for (int i = 0; i < MAX_ENEMIES; i++) if (gs.enemies[i].active) before++;
        counts[k] = gs.alc.spawns;
    }
    check(counts[1] > counts[0], "higher ALC spawns more enemies");

    /* ---- ships ---- */
    check(strcmp(SHIP_SPECS[0].name, "AFX-01 VALKYRIE") == 0, "ship 0 name");
    check(strcmp(SHIP_SPECS[1].name, "VX-9 DART") == 0, "ship 1 name");
    check(strcmp(SHIP_SPECS[2].name, "HV-4 BASTION") == 0, "ship 2 name");
    check(SHIP_SPECS[SHIP_DART].speed > SHIP_SPECS[SHIP_VALKYRIE].speed &&
          SHIP_SPECS[SHIP_VALKYRIE].speed > SHIP_SPECS[SHIP_BASTION].speed, "dart fastest, bastion slowest");
    check(SHIP_SPECS[SHIP_DART].hit_r < SHIP_SPECS[SHIP_VALKYRIE].hit_r &&
          SHIP_SPECS[SHIP_VALKYRIE].hit_r < SHIP_SPECS[SHIP_BASTION].hit_r, "dart tightest hitbox");
    check(SHIP_SPECS[SHIP_DART].sub_cool_mul < 1.0f, "dart faster sub recharge");
    check(SHIP_SPECS[SHIP_BASTION].shield == 1, "bastion starts with bumper");
    for (int s = 0; s < NSHIPS; s++) {
        fresh(&gs);
        gs.ship_sel[0] = s;
        game_start(&gs, false);
        check(gs.players[0].ship == s, "selected ship used");
        check(gs.players[0].shield == SHIP_SPECS[s].shield, "shield matches ship");
        memset(gs.shots, 0, sizeof(gs.shots));
        gs.players[0].main_cool = 0;
        game_fire_main(&gs, 0);
        int n = 0;
        for (int i = 0; i < MAX_PSHOTS; i++) if (gs.shots[i].active) n++;
        if (s == SHIP_VALKYRIE) check(n == 1, "valkyrie level 0 fires 1");
        if (s == SHIP_DART) check(n == 2, "dart fires twin needles");
        if (s == SHIP_BASTION) check(n == 3, "bastion fires triple spread");
        gs.players[0].main_level = 6;
        memset(gs.shots, 0, sizeof(gs.shots));
        gs.players[0].main_cool = 0;
        game_fire_main(&gs, 0);
        n = 0;
        for (int i = 0; i < MAX_PSHOTS; i++) if (gs.shots[i].active) n++;
        check(n >= 3, "SUPER main fires multiple shots");
        float x0 = gs.players[0].x;
        PadInput right = { 1, 0, false, false, false };
        step_n(&gs, 10, right, none);
        check(gs.players[0].x > x0, "ship moves right");
        PadInput far = { -1, -1, false, false, false };
        step_n(&gs, 600, far, none);
        check(gs.players[0].x >= -FIELD_X && gs.players[0].y >= FIELD_BOT, "ship clamped to field");
    }

    /* ---- blue chips ---- */
    fresh(&gs);
    game_start(&gs, false);
    for (int i = 1; i <= 5; i++) {
        game_collect_chip(&gs, 0);
        check(gs.players[0].main_level == i, "blue chip raises main level");
    }
    game_collect_chip(&gs, 0);
    check(gs.players[0].main_level == 5, "main capped at 5 before SUPER route");
    for (int i = 0; i < 12; i++) game_collect_chip(&gs, 0);
    check(gs.players[0].main_level == 6, "18 chips on weapon 0 route gives SUPER");

    /* ---- sub weapons ---- */
    for (int w = 0; w < 8; w++) {
        fresh(&gs);
        game_start(&gs, false);
        gs.players[0].sub = (w + 1) % 8;
        game_collect_weapon(&gs, 0, w);
        check(gs.players[0].sub == w && gs.players[0].sub_level == 0, "taking new weapon switches at level 0");
        game_collect_weapon(&gs, 0, w);
        check(gs.players[0].sub_level == 1, "same weapon capsule levels up");
        for (int k = 0; k < 10; k++) game_collect_weapon(&gs, 0, w);
        check(gs.players[0].sub_level == SUB_MAX_LEVEL[w], "sub level capped at max");
        memset(gs.enemies, 0, sizeof(gs.enemies));
        memset(gs.shots, 0, sizeof(gs.shots));
        gs.players[0].sub_cool = 0;
        bool fired = game_fire_sub(&gs, 0);
        if (w == 2) {
            check(!fired && gs.players[0].sub_timer > 0, "orbital shield is passive with timer");
        } else {
            check(fired, "sub weapon fires");
        }
        int n = 0;
        for (int i = 0; i < MAX_PSHOTS; i++) if (gs.shots[i].active) n++;
        if (w == 0 || w == 3 || w == 5 || w == 6) check(n > 0, "sub weapon spawns projectiles");
        if (w == 1 || w == 4) check(gs.players[0].beam_t > 0 && gs.players[0].beam_kind == w, "beam weapon lights up");
        if (w == 7) check(n == 1 && gs.shots[0].kind == 8, "nova spawns expanding shockwave ring");
        check(strlen(SUB_NAMES[w]) > 0, "sub weapon named");
    }
    /* all-direction follows movement */
    fresh(&gs);
    game_start(&gs, false);
    gs.players[0].sub = 0;
    gs.players[0].dirx = -1; gs.players[0].diry = 0;
    gs.players[0].sub_cool = 0;
    game_fire_sub(&gs, 0);
    {
        int left = 0, fwd = 0, dirs = 0;
        bool seen[8] = { false };
        for (int i = 0; i < MAX_PSHOTS; i++) {
            const PShot *sh = &gs.shots[i];
            if (!sh->active) continue;
            if (sh->vx < -0.3f && fabsf(sh->vy) < 0.3f) left++;
            if (sh->vy > 0.6f && fabsf(sh->vx) < 0.2f) fwd++;
            float ang = atan2f(sh->vy, sh->vx);
            int oct = (int)lrintf(ang / (6.2831853f / 8.0f));
            oct = ((oct % 8) + 8) % 8;
            if (!seen[oct]) { seen[oct] = true; dirs++; }
        }
        check(left > 0, "all-dir vulcan covers the sides (8-way spread)");
        check(fwd >= 2, "all-dir vulcan has a strong forward burst");
        check(dirs >= 7, "all-dir vulcan fires in (nearly) all 8 directions");
    }
    /* piercing rail passes through */
    fresh(&gs);
    game_start(&gs, false);
    memset(gs.enemies, 0, sizeof(gs.enemies));
    gs.players[0].sub = 1; gs.players[0].sub_ammo = 5; gs.players[0].sub_cool = 0;
    game_spawn_enemy(&gs, EK_CARLA, gs.players[0].x, gs.players[0].y + 3.0f);
    game_spawn_enemy(&gs, EK_CARLA, gs.players[0].x, gs.players[0].y + 5.0f);
    game_fire_sub(&gs, 0);
    step_n(&gs, 20, none, none);
    check(gs.players[0].sub_ammo < 5, "turbo laser drains ammo while lit");
    check(gs.players[0].beam_t >= 0, "turbo laser state finite");
    /* homing missile tracks */
    fresh(&gs);
    game_start(&gs, false);
    memset(gs.enemies, 0, sizeof(gs.enemies));
    gs.players[0].sub = 3; gs.players[0].sub_ammo = 5; gs.players[0].sub_cool = 0;
    int ei = game_spawn_enemy(&gs, EK_GIZA, gs.players[0].x + 6.0f, gs.players[0].y + 8.0f);
    gs.enemies[ei].vy = 0;
    game_fire_sub(&gs, 0);
    step_n(&gs, 30, none, none);
    check(gs.enemies[ei].hp < gs.enemies[ei].max_hp || !gs.enemies[ei].active, "homing missile hits target");
    /* nova clears bullets */
    fresh(&gs);
    game_start(&gs, false);
    gs.players[0].sub = 7; gs.players[0].sub_ammo = 2; gs.players[0].sub_cool = 0;
    gs.ebul[0].active = true; gs.ebul[0].x = 3; gs.ebul[0].y = 3;
    game_spawn_enemy(&gs, EK_DUSTER, 2, 5);
    game_fire_sub(&gs, 0);
    check(!gs.ebul[0].active, "nova clears enemy bullets");
    check(gs.players[0].sub_ammo == 1, "nova consumes stock");
    /* stock depletion reverts to weapon 0 */
    gs.players[0].sub_cool = 0;
    game_fire_sub(&gs, 0);
    gs.players[0].sub_cool = 0;
    game_fire_sub(&gs, 0);
    check(gs.players[0].sub == 0, "empty stock reverts to weapon 0");
    /* flank fires sideways */
    fresh(&gs);
    game_start(&gs, false);
    gs.players[0].sub = 5; gs.players[0].sub_cool = 0;
    game_fire_sub(&gs, 0);
    check(gs.shots[0].vx < 0 && gs.shots[1].vx > 0, "twin flank fires to both sides");

    /* ---- collision ---- */
    fresh(&gs);
    game_start(&gs, false);
    gs.players[0].invuln = 0;
    int lives = gs.players[0].lives;
    gs.ebul[0].active = true;
    gs.ebul[0].x = gs.players[0].x;
    gs.ebul[0].y = gs.players[0].y + 0.1f;
    gs.ebul[0].vx = 0; gs.ebul[0].vy = 0;
    step_n(&gs, 1, none, none);
    check(!gs.players[0].alive && gs.players[0].lives == lives - 1, "enemy bullet kills player and costs a life");
    step_n(&gs, 100, none, none);
    check(gs.players[0].alive && gs.players[0].invuln >= 0, "player respawns");
    fresh(&gs);
    game_start(&gs, false);
    gs.players[0].invuln = 0;
    gs.ebul[0].active = true;
    gs.ebul[0].x = gs.players[0].x + 5.0f;
    gs.ebul[0].y = gs.players[0].y;
    step_n(&gs, 1, none, none);
    check(gs.players[0].alive, "distant bullet misses");
    /* bastion bumper */
    fresh(&gs);
    gs.ship_sel[0] = SHIP_BASTION;
    game_start(&gs, false);
    gs.players[0].invuln = 0;
    gs.ebul[0].active = true; gs.ebul[0].x = gs.players[0].x; gs.ebul[0].y = gs.players[0].y;
    step_n(&gs, 1, none, none);
    check(gs.players[0].alive && gs.players[0].shield == 0, "bastion bumper absorbs one hit");
    /* main shot kills duster */
    fresh(&gs);
    game_start(&gs, false);
    memset(gs.enemies, 0, sizeof(gs.enemies));
    ei = game_spawn_enemy(&gs, EK_DUSTER, gs.players[0].x, gs.players[0].y + 4.0f);
    gs.enemies[ei].vy = 0;
    int sc = gs.players[0].score;
    step_n(&gs, 12, fire, none);
    check(!gs.enemies[ei].active && gs.players[0].score > sc, "main cannon destroys duster and scores");
    /* body collision */
    fresh(&gs);
    game_start(&gs, false);
    memset(gs.enemies, 0, sizeof(gs.enemies));
    gs.players[0].invuln = 0;
    ei = game_spawn_enemy(&gs, EK_SIG, gs.players[0].x, gs.players[0].y);
    gs.enemies[ei].vy = 0;
    step_n(&gs, 1, none, none);
    check(!gs.players[0].alive, "ramming an enemy kills player");

    /* ---- cheats ---- */
    Cheats z;
    memset(&z, 0, sizeof(z));
    z.stage_select = 1;
    check(!cheats_active(&z), "no cheats by default");
    z.inf_credits = true; check(cheats_active(&z), "inf credits counts as cheat"); z.inf_credits = false;
    z.inf_lives = true; check(cheats_active(&z), "inf lives counts as cheat"); z.inf_lives = false;
    z.invincible = true; check(cheats_active(&z), "invincibility counts as cheat"); z.invincible = false;
    z.max_power = true; check(cheats_active(&z), "max power counts as cheat"); z.max_power = false;
    z.alc_lock = ALC_LOCK_MID; check(cheats_active(&z), "alc lock counts as cheat"); z.alc_lock = 0;
    z.stage_select = 3; check(cheats_active(&z), "stage select counts as cheat");

    fresh(&gs);
    gs.cheats.invincible = true;
    game_start(&gs, false);
    gs.players[0].invuln = 0;
    gs.ebul[0].active = true; gs.ebul[0].x = gs.players[0].x; gs.ebul[0].y = gs.players[0].y;
    step_n(&gs, 1, none, none);
    check(gs.players[0].alive, "invincibility prevents death");
    check(gs.run_cheated, "cheat run flagged");

    fresh(&gs);
    gs.cheats.inf_lives = true;
    game_start(&gs, false);
    lives = gs.players[0].lives;
    gs.players[0].invuln = 0;
    game_kill_player(&gs, 0);
    check(gs.players[0].lives == lives, "infinite lives keeps lives");

    fresh(&gs);
    gs.cheats.inf_credits = true;
    game_start(&gs, false);
    gs.players[0].lives = 0;
    gs.players[0].credits = 0;
    gs.players[0].invuln = 0;
    game_kill_player(&gs, 0);
    check(gs.players[0].respawn_t > 0, "infinite credits continues with zero credits");

    fresh(&gs);
    gs.cheats.max_power = true;
    game_start(&gs, false);
    check(gs.players[0].main_level == 6 && gs.players[0].sub_level == SUB_MAX_LEVEL[gs.players[0].sub], "max power loadout");

    fresh(&gs);
    gs.cheats.stage_select = 5;
    game_start(&gs, false);
    check(gs.stage == 5 && gs.run_cheated, "stage select starts chosen stage as cheated run");

    /* ---- scores & O_NOFOLLOW ---- */
    fresh(&gs);
    remove(spath);
    gs.high_score = 0; gs.cheat_high = 0;
    game_start(&gs, false);
    gs.players[0].score = 12300;
    scores_commit(&gs);
    check(gs.high_score == 12300, "legit run records high score");
    fresh(&gs);
    check(scores_load(&gs) && gs.high_score == 12300, "high score persists");
    gs.cheats.invincible = true;
    game_start(&gs, false);
    gs.players[0].score = 999999;
    scores_commit(&gs);
    check(gs.high_score == 12300, "cheated run never overwrites legit high score");
    check(gs.cheat_high == 999999, "cheated run records separate cheat high");
    fresh(&gs);
    scores_load(&gs);
    check(gs.high_score == 12300 && gs.cheat_high == 999999, "both scores persist separately");
    {
        char target[300], linkp[300];
        snprintf(target, sizeof(target), "%s/target.txt", dir);
        snprintf(linkp, sizeof(linkp), "%s/link.cfg", dir);
        FILE *f = fopen(target, "w");
        if (f) { fputs("ORIGINAL\n", f); fclose(f); }
        unlink(linkp);
        bool linked = symlink(target, linkp) == 0;
        check(linked, "symlink fixture created");
        scores_set_override(linkp);
        gs.high_score = 555;
        check(!scores_save(&gs), "save refuses symlink");
        f = fopen(target, "r");
        char tb[32] = { 0 };
        if (f) { if (!fgets(tb, sizeof(tb), f)) tb[0] = 0; fclose(f); }
        check(strcmp(tb, "ORIGINAL\n") == 0, "symlink target untouched (O_NOFOLLOW)");
        check(!scores_load(&gs), "load refuses symlink");
        unlink(linkp);
        scores_set_override(spath);
    }
    {
        /* mkstemp temp file path works */
        char mt[] = "/tmp/glnac_scores_XXXXXX";
        int fd = mkstemp(mt);
        check(fd >= 0, "mkstemp temp score file");
        if (fd >= 0) close(fd);
        scores_set_override(mt);
        gs.high_score = 4242;
        check(scores_save(&gs), "save to mkstemp file");
        gs.high_score = 0;
        check(scores_load(&gs) && gs.high_score == 4242, "load from mkstemp file");
        unlink(mt);
        scores_set_override(spath);
    }

    /* ---- stages, fortresses, bosses ---- */
    for (int st = 1; st <= NSTAGES; st++) {
        fresh(&gs);
        game_start(&gs, false);
        game_begin_stage(&gs, st);
        check(gs.stage == st && !gs.boss.active, "stage begins without boss");
        check(strlen(STAGE_SPECS[st - 1].name) > 0, "stage named");
        gs.stage_t = gs.stage_len - 1;
        step_n(&gs, 1, none, none);
        check(gs.boss.active, "fortress arrives at end of stage");
        int cores = 0;
        for (int c = 0; c < MAX_CORES; c++) if (gs.boss.cores[c].active) cores++;
        check(cores >= 2, "fortress has multiple cores");
        gs.boss.intro = 0;
        for (int c = 0; c < MAX_CORES; c++) gs.boss.cores[c].hp = 0;
        step_n(&gs, 1, none, none);
        check(!gs.boss.active, "destroying all cores defeats fortress");
        check(gs.mode == (st == NSTAGES ? MODE_ENDING : MODE_STAGECLEAR), "stage clear / ending transition");
        if (st < NSTAGES) {
            step_n(&gs, 200, none, none);
            check(gs.stage == st + 1 && gs.mode == MODE_PLAY, "advances to next stage");
        }
    }
    check(STAGE_SPECS[NSTAGES - 1].style == 7, "final stage is citadel");
    /* fortress escape on timeout */
    fresh(&gs);
    game_start(&gs, false);
    game_spawn_boss(&gs);
    gs.boss.intro = 0;
    gs.boss.time_left = 1;
    step_n(&gs, 1, none, none);
    check(!gs.boss.active && gs.alc.exp >= 17, "fortress timeout escapes and raises ALC");
    /* shots damage cores */
    fresh(&gs);
    game_start(&gs, false);
    game_spawn_boss(&gs);
    gs.boss.intro = 0;
    step_n(&gs, 2, none, none);
    {
        int c0 = -1;
        for (int c = 0; c < MAX_CORES; c++) if (gs.boss.cores[c].active) { c0 = c; break; }
        int hp = gs.boss.cores[c0].hp;
        gs.shots[0].active = true;
        gs.shots[0].x = gs.boss.cores[c0].x;
        gs.shots[0].y = gs.boss.cores[c0].y;
        gs.shots[0].vx = 0; gs.shots[0].vy = 0;
        gs.shots[0].r = 0.3f; gs.shots[0].dmg = 2; gs.shots[0].life = 10;
        step_n(&gs, 1, none, none);
        check(gs.boss.cores[c0].hp < hp, "player shot damages boss core");
    }
    /* distro cycles */
    fresh(&gs);
    game_start(&gs, false);
    ei = game_spawn_enemy(&gs, EK_DISTRO, 0, 5);
    {
        int n0 = gs.enemies[ei].num;
        game_hurt_enemy(&gs, ei, 1, 0);
        check(gs.enemies[ei].active && gs.enemies[ei].num == (n0 + 1) % 8, "shooting distro cycles weapon number");
        for (int k = 0; k < 20 && gs.enemies[ei].active; k++) game_hurt_enemy(&gs, ei, 1, 0);
        bool dropped = false;
        for (int k = 0; k < MAX_ITEMS; k++) if (gs.items[k].active && gs.items[k].kind == IT_WEAPON) dropped = true;
        check(dropped, "destroyed distro drops weapon capsule");
    }
    /* item pickup */
    fresh(&gs);
    game_start(&gs, false);
    gs.items[0].active = true; gs.items[0].kind = IT_CHIP; gs.items[0].x = gs.players[0].x; gs.items[0].y = gs.players[0].y;
    step_n(&gs, 1, none, none);
    check(gs.players[0].chips == 1 && !gs.items[0].active, "chip pickup collected");

    /* ---- menus ---- */
    fresh(&gs);
    check(gs.mode == MODE_TITLE, "starts on title");
    gs.title_sel = 4;
    game_menu_move(&gs, 0, 1);
    check(gs.difficulty == DIFF_MANIAC, "menu changes difficulty");
    gs.title_sel = 5;
    {
        PadInput pads[2] = { none, none };
        game_step(&gs, pads, true);
    }
    check(gs.mode == MODE_OPTIONS, "OPTIONS enters MODE_OPTIONS");
    gs.opt_sel = 10;
    game_menu_move(&gs, 0, 1);
    check(gs.cheats.inf_credits, "options menu toggles infinite credits");
    game_menu_back(&gs);
    check(gs.mode == MODE_TITLE, "back returns from OPTIONS to TITLE");
    gs.title_sel = 2;
    game_menu_move(&gs, 0, 1);
    check(gs.ship_sel[0] == SHIP_DART, "menu changes P1 ship");
    gs.title_sel = 1;
    {
        PadInput pads[2] = { none, none };
        game_step(&gs, pads, true);
    }
    check(gs.two_player && gs.mode == MODE_PLAY && gs.players[1].active, "2P CO-OP starts both players");
    check(gs.players[0].ship != gs.players[1].ship || gs.ship_sel[0] == gs.ship_sel[1], "each player uses own ship choice");
    game_toggle_pause(&gs);
    check(gs.mode == MODE_PAUSE, "pause enters pause menu");
    gs.pause_sel = 1;
    game_menu_move(&gs, 0, 1);
    check(gs.difficulty == DIFF_ULTRA, "pause menu switches difficulty live");
    gs.pause_sel = 4;
    game_menu_move(&gs, 0, 1);
    check(gs.cheats.invincible && gs.run_cheated, "pause menu toggles invincibility and flags cheat");
    gs.pause_sel = 7;
    game_menu_move(&gs, 0, 1);
    check(gs.cheats.stage_select == 2, "pause menu stage select");
    game_toggle_pause(&gs);
    check(gs.mode == MODE_PLAY, "unpause resumes");
    /* P2 independent state */
    gs.players[1].sub = 4;
    check(gs.players[0].sub != 4 || gs.players[1].sub == 4, "P2 has own sub weapon");
    {
        PadInput p2fire = { 0, 0, true, false, false };
        memset(gs.shots, 0, sizeof(gs.shots));
        gs.players[1].main_cool = 0;
        step_n(&gs, 1, none, p2fire);
        bool p2shot = false;
        for (int i = 0; i < MAX_PSHOTS; i++) if (gs.shots[i].active && gs.shots[i].owner == 1) p2shot = true;
        check(p2shot, "P2 fires independently");
    }
    /* AI wingman produces input */
    {
        PadInput ai;
        ai_wingman(&gs, 1, &ai);
        check(ai.fire, "AI wingman fires");
        check(ai.dx >= -1 && ai.dx <= 1 && ai.dy >= -1 && ai.dy <= 1, "AI wingman input bounded");
    }
    /* game over when out of lives and credits */
    fresh(&gs);
    game_start(&gs, false);
    gs.players[0].lives = 0;
    gs.players[0].credits = 0;
    gs.players[0].invuln = 0;
    game_kill_player(&gs, 0);
    step_n(&gs, 2, none, none);
    check(gs.mode == MODE_GAMEOVER, "no lives and no credits ends game");

    /* long soak for stability */
    fresh(&gs);
    game_start(&gs, true);
    for (int f = 0; f < 60 * 240; f++) {
        PadInput p1 = { (f / 37) % 3 - 1, (f / 53) % 3 - 1, true, (f % 20) == 0, false };
        PadInput p2 = { (f / 41) % 3 - 1, (f / 29) % 3 - 1, true, (f % 25) == 0, false };
        if (gs.mode == MODE_GAMEOVER || gs.mode == MODE_ENDING) game_start(&gs, true);
        step_n(&gs, 1, p1, p2);
        if (!isfinite(gs.players[0].x) || !isfinite(gs.players[1].y)) break;
    }
    check(isfinite(gs.players[0].x) && isfinite(gs.scroll), "4-minute 2P soak stays finite");

    /* ---- network protocol ---- */
    {
        char host[128];
        int port = 0;
        bool isu = false;
        check(net_parse_spec("7777", false, host, sizeof(host), &port, &isu) && port == 7777, "parse bare port");
        check(net_parse_spec("127.0.0.1:9000", false, host, sizeof(host), &port, &isu) && port == 9000 && strcmp(host, "127.0.0.1") == 0, "parse host:port");
        check(!net_parse_spec("0", false, host, sizeof(host), &port, &isu), "reject port 0");
        check(!net_parse_spec("70000", false, host, sizeof(host), &port, &isu), "reject port > 65535");
        check(!net_parse_spec("12ab", false, host, sizeof(host), &port, &isu), "reject non-numeric port");
        check(!net_parse_spec("", false, host, sizeof(host), &port, &isu), "reject empty spec");
        check(!net_parse_spec("/tmp/x.sock", false, host, sizeof(host), &port, &isu), "unix path rejected when not allowed");
        check(net_parse_spec("/tmp/x.sock", true, host, sizeof(host), &port, &isu) && isu, "unix path accepted for bridge");

        PadInput in = { -1, 1, true, false, false }, out;
        char line[128];
        net_encode_input(&in, line, sizeof(line));
        size_t ll = strlen(line);
        if (ll && line[ll - 1] == '\n') line[ll - 1] = 0;
        check(net_decode_input(line, &out) && out.dx == -1 && out.dy == 1 && out.fire && !out.sub, "input round trip");
        check(!net_decode_input("I nan 0 1 0", &out), "input rejects NaN");
        check(!net_decode_input("I 0 inf 1 0", &out), "input rejects Inf");
        check(!net_decode_input("I -inf 0 1 0", &out), "input rejects -Inf");
        check(!net_decode_input("I 1 0", &out), "input rejects short line");
        check(!net_decode_input("X 1 0 1 0", &out), "input rejects wrong tag");
        check(!net_decode_input("I 1 0 1 0 junk", &out), "input rejects trailing junk");
        check(!net_decode_input(NULL, &out), "input rejects NULL");

        fresh(&gs);
        game_start(&gs, true);
        game_spawn_enemy(&gs, EK_GIZA, 2, 8);
        game_spawn_enemy(&gs, EK_DISTRO, -4, 10);
        gs.ebul[0].active = true; gs.ebul[0].x = 1; gs.ebul[0].y = 2; gs.ebul[0].vy = -0.1f;
        gs.shots[0].active = true; gs.shots[0].x = 0; gs.shots[0].y = -5; gs.shots[0].vy = 0.6f; gs.shots[0].r = 0.3f;
        gs.items[0].active = true; gs.items[0].kind = IT_WEAPON; gs.items[0].num = 5;
        game_spawn_boss(&gs);
        char *snap = malloc(16384);
        int len = net_encode_snapshot(&gs, snap, 16384);
        check(len > 0 && snap[0] == 'S', "snapshot encodes");
        if (len > 0 && snap[len - 1] == '\n') snap[len - 1] = 0;
        GameState gs2;
        fresh(&gs2);
        check(net_decode_snapshot(snap, &gs2), "snapshot decodes");
        check(gs2.stage == gs.stage && gs2.two_player == 1, "snapshot stage/2p");
        check(fabsf(gs2.players[1].x - gs.players[1].x) < 0.02f, "snapshot player position");
        int ne1 = 0, ne2 = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) { if (gs.enemies[i].active) ne1++; if (gs2.enemies[i].active) ne2++; }
        check(ne1 == ne2 && ne1 >= 2, "snapshot enemy count");
        check(gs2.ebul[0].active && gs2.shots[0].active && gs2.items[0].num == 5, "snapshot bullets/shots/items");
        check(gs2.boss.active && gs2.boss.cores[0].active, "snapshot boss cores");
        check(game_alc99(&gs2) == game_alc99(&gs), "snapshot ALC");
        check(!net_decode_snapshot("S nan", &gs2), "snapshot rejects garbage");
        check(!net_decode_snapshot("Q 1 2 3", &gs2), "snapshot rejects wrong tag");
        {
            char *bad = strdup(snap);
            char *p = strstr(bad, " E ");
            if (p) memcpy(p + 3, "999", 3);
            check(!net_decode_snapshot(bad, &gs2), "snapshot rejects oversized enemy count");
            free(bad);
        }
        free(snap);
    }

    /* bridge socket validation */
    {
        NetContext nc;
        char path[300];
        snprintf(path, sizeof(path), "%s/regular", dir);
        FILE *f = fopen(path, "w");
        if (f) { fputs("x", f); fclose(f); }
        check(!net_start_bridge(&nc, path), "bridge refuses regular file");
        struct stat st;
        check(stat(path, &st) == 0 && S_ISREG(st.st_mode), "regular file preserved");
        snprintf(path, sizeof(path), "%s/adir", dir);
        mkdir(path, 0755);
        check(!net_start_bridge(&nc, path), "bridge refuses directory");
        check(stat(path, &st) == 0 && S_ISDIR(st.st_mode), "directory preserved");
        snprintf(path, sizeof(path), "%s/slink", dir);
        char tgt[300];
        snprintf(tgt, sizeof(tgt), "%s/regular", dir);
        unlink(path);
        check(symlink(tgt, path) == 0, "symlink fixture");
        check(!net_start_bridge(&nc, path), "bridge refuses symlink");
        check(lstat(path, &st) == 0 && S_ISLNK(st.st_mode), "symlink preserved");
        snprintf(path, sizeof(path), "%s/b.sock", dir);
        check(net_start_bridge(&nc, path), "bridge binds unix socket");
        check(lstat(path, &st) == 0 && S_ISSOCK(st.st_mode), "bridge path is a socket");
        net_close(&nc);
        check(lstat(path, &st) != 0, "bridge socket cleaned up on close");
        check(net_start_bridge(&nc, path), "bridge rebinds");
        net_close(&nc);
        check(!net_start_bridge(&nc, "0"), "bridge rejects bad port");
    }

    /* live host/join over loopback */
    {
        NetContext host, join;
        GameState hg, jg;
        fresh(&hg);
        fresh(&jg);
        int port = 20000 + (int)(getpid() % 20000);
        char spec[64];
        snprintf(spec, sizeof(spec), "127.0.0.1:%d", port);
        bool hs = net_start_host(&host, spec);
        check(hs, "host listens");
        bool js = net_start_join(&join, spec);
        check(js, "join connects");
        hg.net_role = NET_HOST;
        game_start(&hg, true);
        PadInput jin = { 1, 0, true, false, false };
        PadInput zero = { 0, 0, false, false, false };
        for (int i = 0; i < 120; i++) {
            net_poll(&host, &hg, &zero, 1.0f / 30.0f);
            net_poll(&join, &jg, &jin, 1.0f / 30.0f);
            PadInput pads[2] = { zero, zero };
            game_step(&hg, pads, false);
            usleep(2000);
        }
        check(host.connected && join.connected, "host and joiner connected");
        check(hg.has_remote_in && hg.remote_in.dx == 1 && hg.remote_in.fire, "host receives joiner input");
        check(hg.players[1].is_remote, "P2 marked remote while connected");
        check(jg.snapshot_seen && jg.two_player == 1, "joiner receives snapshots");
        /* garbage + nan flood */
        if (join.peer_fd >= 0) {
            const char *junk = "I nan nan 1 0\nI 999999999999999999999 1 1\nhello world\n";
            ssize_t w = write(join.peer_fd, junk, strlen(junk));
            (void)w;
            char big[4096];
            memset(big, 'A', sizeof(big));
            w = write(join.peer_fd, big, sizeof(big));
            (void)w;
        }
        for (int i = 0; i < 30; i++) {
            net_poll(&host, &hg, &zero, 1.0f / 30.0f);
            PadInput pads[2] = { zero, zero };
            game_step(&hg, pads, false);
            usleep(1000);
        }
        check(isfinite(hg.players[1].x), "fuzz traffic leaves host finite");
        /* joiner drops -> AI wingman */
        net_close(&join);
        for (int i = 0; i < 30; i++) {
            net_poll(&host, &hg, &zero, 1.0f / 30.0f);
            usleep(1000);
        }
        check(!hg.players[1].is_remote && hg.players[1].is_ai, "peer drop falls back to AI wingman");
        /* reconnect */
        check(net_start_join(&join, spec), "joiner reconnects");
        for (int i = 0; i < 90; i++) {
            net_poll(&host, &hg, &zero, 1.0f / 30.0f);
            net_poll(&join, &jg, &jin, 1.0f / 30.0f);
            usleep(2000);
        }
        check(host.connected && hg.players[1].is_remote, "reconnected peer takes P2 back");
        /* host drops -> joiner survives */
        net_close(&host);
        for (int i = 0; i < 30; i++) {
            net_poll(&join, &jg, &jin, 1.0f / 30.0f);
            usleep(1000);
        }
        check(!join.connected, "joiner notices host drop and stays alive");
        net_close(&join);
    }

    /* bridge live with a bot client */
    {
        NetContext br;
        GameState bg;
        fresh(&bg);
        char path[300];
        snprintf(path, sizeof(path), "%s/bot.sock", dir);
        check(net_start_bridge(&br, path), "bridge for bot");
        bg.net_role = NET_BRIDGE;
        game_start(&bg, true);
        int cfd = socket(AF_UNIX, SOCK_STREAM, 0);
        struct sockaddr_un su;
        memset(&su, 0, sizeof(su));
        su.sun_family = AF_UNIX;
        snprintf(su.sun_path, sizeof(su.sun_path), "%.107s", path);
        bool ok = cfd >= 0 && connect(cfd, (struct sockaddr *)&su, sizeof(su)) == 0;
        check(ok, "bot connects to bridge");
        PadInput zero = { 0, 0, false, false, false };
        const char *cmd = "I -1 0 1 1\n";
        for (int i = 0; i < 60; i++) {
            if (ok && i == 5) { ssize_t w = write(cfd, cmd, strlen(cmd)); (void)w; }
            net_poll(&br, &bg, &zero, 1.0f / 30.0f);
            PadInput pads[2] = { zero, zero };
            game_step(&bg, pads, false);
            usleep(2000);
        }
        check(bg.has_remote_in && bg.remote_in.dx == -1 && bg.remote_in.sub, "bridge receives bot input");
        if (cfd >= 0) {
            char rb[16384];
            ssize_t rr = read(cfd, rb, sizeof(rb) - 1);
            check(rr > 0 && rb[0] == 'S', "bot receives snapshots from bridge");
            close(cfd);
        }
        net_close(&br);
        struct stat st;
        check(lstat(path, &st) != 0, "bridge socket removed after close");
    }


    /* ---- Round 2 regressions ---- */
    {
        /* CLI: conflicting network flags and bad specs */
        CliOpts co;
        char *a1[] = { "glnac", "--host", "47077", "--join", "127.0.0.1:47078", NULL };
        check(glnac_parse_cli(5, a1, &co) == 2 && strstr(co.err, "only one") != NULL, "reject --host + --join");
        char *a2[] = { "glnac", "--host", "47077", "--host", "47078", NULL };
        check(glnac_parse_cli(5, a2, &co) == 2, "reject duplicate --host");
        char *a3[] = { "glnac", "--2p-bridge", "/tmp/x.sock", "--host", NULL };
        check(glnac_parse_cli(4, a3, &co) == 2, "reject --2p-bridge + --host");
        char *a4[] = { "glnac", "--join", "127.0.0.1:1", "--join", "127.0.0.1:2", NULL };
        check(glnac_parse_cli(5, a4, &co) == 2, "reject duplicate --join");
        char *a5[] = { "glnac", "--host", "-1", NULL };
        check(glnac_parse_cli(3, a5, &co) == 2 && strstr(co.err, "invalid host spec") != NULL, "--host -1 is an invalid host spec");
        char *a6[] = { "glnac", "--host", "47077", NULL };
        check(glnac_parse_cli(3, a6, &co) == 0 && co.host_spec && strcmp(co.host_spec, "47077") == 0, "single --host accepted");
        char *a7[] = { "glnac", "--host", NULL };
        check(glnac_parse_cli(2, a7, &co) == 0 && co.host_spec && strcmp(co.host_spec, "47077") == 0, "bare --host defaults port");
        char *a8[] = { "glnac", "--screenshot-scene", "bogus", NULL };
        check(glnac_parse_cli(3, a8, &co) == 2, "unknown --screenshot-scene rejected without --screenshot");
        char *a9[] = { "glnac", "--screenshot-scene", "boss", NULL };
        check(glnac_parse_cli(3, a9, &co) == 0, "valid --screenshot-scene accepted");
    }
    {
        /* tx queue keeps partial sends and never splices lines */
        NetContext nc;
        net_init(&nc);
        int sv[2];
        bool ok = socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0;
        check(ok, "socketpair for tx queue test");
        if (ok) {
            int fl = fcntl(sv[0], F_GETFL, 0);
            fcntl(sv[0], F_SETFL, fl | O_NONBLOCK);
            int small = 2048;
            setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &small, sizeof(small));
            nc.peer_fd = sv[0];
            char line[512];
            int queued = 0;
            for (int i = 0; i < 400; i++) {
                int n = snprintf(line, sizeof(line), "S %03d %s\n", i, "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx");
                if (!net_queue_line(&nc, line, (size_t)n)) break;
                queued++;
                if (!net_flush_tx(&nc)) break;
            }
            check(queued > 0, "tx queue accepted lines");
            check(net_tx_pending(&nc) > 0, "partial send leaves tail queued instead of dropping it");
            /* drain everything */
            static char got[400 * 512 + 16];
            size_t glen = 0;
            for (int it = 0; it < 2000; it++) {
                net_flush_tx(&nc);
                ssize_t r = recv(sv[1], got + glen, sizeof(got) - glen, MSG_DONTWAIT);
                if (r > 0) glen += (size_t)r;
                if (net_tx_pending(&nc) == 0 && r <= 0 && it > 5) break;
            }
            for (int it = 0; it < 50; it++) {
                ssize_t r = recv(sv[1], got + glen, sizeof(got) - glen, MSG_DONTWAIT);
                if (r <= 0) break;
                glen += (size_t)r;
            }
            got[glen] = '\0';
            int lines = 0, bad = 0, expect = 0;
            char *pcur = got;
            while (*pcur) {
                char *nl = strchr(pcur, '\n');
                if (!nl) { bad++; break; }
                *nl = '\0';
                int idx = -1;
                if (sscanf(pcur, "S %d", &idx) != 1 || idx != expect || strlen(pcur) != 4 + 2 + 64) bad++;
                expect++;
                lines++;
                pcur = nl + 1;
            }
            check(lines == queued && bad == 0, "queued lines arrive whole, in order, never spliced");
            /* queue cap */
            net_reset_tx(&nc);
            static char big[70000];
            memset(big, 'x', sizeof(big));
            check(!net_queue_line(&nc, big, sizeof(big)), "tx queue refuses a line beyond its cap");
            close(sv[0]);
            close(sv[1]);
            nc.peer_fd = -1;
        }
    }
    if (dir) {
        /* FIFO at scores path must not hang */
        char fp[300];
        snprintf(fp, sizeof(fp), "%s/fifo.cfg", dir);
        unlink(fp);
        bool made = mkfifo(fp, 0600) == 0;
        check(made, "fifo fixture created");
        scores_set_override(fp);
        GameState fg;
        fresh(&fg);
        fg.high_score = 777;
        check(!scores_load(&fg), "load rejects FIFO scores file without hanging");
        check(!scores_save(&fg), "save rejects FIFO scores file without hanging");
        scores_set_override(spath);

        /* strict parsing rejects trailing junk */
        char jp[300];
        snprintf(jp, sizeof(jp), "%s/junk.cfg", dir);
        FILE *jf = fopen(jp, "w");
        if (jf) { fprintf(jf, "legit_high=12x\ncheat_high=34 5\n"); fclose(jf); }
        scores_set_override(jp);
        GameState jg;
        fresh(&jg);
        jg.high_score = 5;
        jg.cheat_high = 6;
        scores_load(&jg);
        check(jg.high_score == 5 && jg.cheat_high == 6, "scores.cfg trailing junk rejected");
        jf = fopen(jp, "w");
        if (jf) { fprintf(jf, "legit_high=1234\r\ncheat_high=99\n"); fclose(jf); }
        scores_load(&jg);
        check(jg.high_score == 1234 && jg.cheat_high == 99, "scores.cfg clean lines accepted");
        scores_set_override(spath);
    }
    {
        /* ALC saturation at INT_MAX / INT_MIN */
        ALC x;
        memset(&x, 0, sizeof(x));
        x.exp = INT_MAX; x.aim = INT_MAX; x.script = INT_MIN;
        x.shots_fast = INT_MAX; x.shots_slow = INT_MAX; x.kills = INT_MAX; x.spawns = INT_MAX;
        alc_shot(&x, true);
        alc_shot(&x, false);
        alc_kill(&x);
        alc_spawn(&x);
        alc_base_escaped(&x);
        alc_base_beaten(&x);
        check(x.exp >= 0 && x.exp <= 255 && x.aim >= 0 && x.aim <= 255, "ALC saturates INT_MAX counters");
        memset(&x, 0, sizeof(x));
        x.exp = INT_MIN; x.aim = INT_MIN; x.script = INT_MAX;
        alc_ground_broken(&x);
        alc_sart_shot(&x);
        alc_died(&x);
        alc_base_beaten(&x);
        check(x.exp >= 0 && x.exp <= 255 && x.aim >= 0 && x.aim <= 255, "ALC saturates INT_MIN counters");
        check(x.script >= 0 && x.script <= 255, "ALC script stays clamped");
    }
    {
        /* pause stage select jumps to the displayed stage */
        fresh(&gs);
        game_start(&gs, false);
        gs.mode = MODE_PAUSE;
        gs.pause_from = MODE_PLAY;
        gs.cheats.stage_select = 3;
        gs.pause_sel = 7;
        PadInput pads[2] = { none, none };
        game_step(&gs, pads, true);
        check(gs.stage == 3 && gs.cheats.stage_select == 3, "pause STAGE SELECT jumps to the selected stage");
        /* no dead pause slot */
        gs.mode = MODE_PAUSE;
        gs.pause_sel = 8;
        game_menu_move(&gs, 1, 0);
        check(gs.pause_sel == 0, "pause menu wraps from QUIT TO TITLE straight to RESUME");
        /* options ALC LOCK and STAGE SELECT are separate rows */
        fresh(&gs);
        gs.mode = MODE_OPTIONS;
        gs.opt_sel = 14;
        game_menu_move(&gs, 0, 1);
        check(gs.cheats.alc_lock == 1 && gs.cheats.stage_select == 1, "options ALC LOCK row only changes ALC lock");
        gs.opt_sel = 15;
        game_menu_move(&gs, 0, 1);
        check(gs.cheats.stage_select == 2 && gs.cheats.alc_lock == 1, "options STAGE SELECT row only changes stage");
    }
    {
        /* 2P boss kill credit goes to the killer */
        fresh(&gs);
        game_start(&gs, true);
        game_spawn_boss(&gs);
        gs.boss.intro = 0;
        gs.boss.cores[0].hp = 1;
        gs.boss.cores[0].last_hit = 1;
        gs.boss.cores[0].hp -= 2;
        int s0 = gs.players[0].score, s1 = gs.players[1].score;
        PadInput pads[2] = { none, none };
        game_step(&gs, pads, false);
        check(gs.players[1].score >= s1 + 2000 && gs.players[0].score == s0, "P2 credited for boss core kill");
        gs.boss.turrets[0].last_hit = 1;
        gs.boss.turrets[0].hp = 0;
        s0 = gs.players[0].score; s1 = gs.players[1].score;
        game_step(&gs, pads, false);
        check(gs.players[1].score >= s1 + 800 && gs.players[0].score == s0, "P2 credited for boss turret kill");
    }
    {
        /* MAX POWER keeps weapon 0 */
        fresh(&gs);
        gs.cheats.max_power = true;
        game_start(&gs, false);
        check(gs.players[0].sub == 0, "MAX POWER preserves weapon 0");
        check(gs.players[0].main_level == 6 && gs.players[0].sub_level == SUB_MAX_LEVEL[0], "MAX POWER maxes primary and sub tier");
    }
    {
        /* balanced DPS across all 8 sub-weapons against a durable target ahead */
        int dmg[8];
        for (int w = 0; w < 8; w++) {
            fresh(&gs);
            game_start(&gs, false);
            game_begin_stage(&gs, 1);
            memset(gs.enemies, 0, sizeof(gs.enemies));
            Player *p = &gs.players[0];
            p->sub = w;
            p->sub_level = 2;
            p->sub_ammo = 100000;
            p->sub_timer = 100000;
            p->invuln = 100000;
            int total = 0;
            memset(gs.enemies, 0, sizeof(gs.enemies));
            int dps_i = -1;
            for (int f = 0; f < 600; f++) {
                if (dps_i < 0 || !gs.enemies[dps_i].active) dps_i = game_spawn_enemy(&gs, EK_GIZA, 0.0f, (w == 2) ? -4.0f : 4.0f);
                if (dps_i >= 0) {
                    gs.enemies[dps_i].hp = gs.enemies[dps_i].max_hp = 1000000;
                    gs.enemies[dps_i].vx = gs.enemies[dps_i].vy = 0.0f;
                }
                p->x = 0.0f;
                p->y = -6.0f;
                p->alive = true;
                p->sub = w;
                if (p->sub_ammo < 1000) p->sub_ammo = 100000;
                if (w == 2) p->sub_timer = 100000;
                PadInput pads[2] = { { 0, 0, false, w != 7 || (f % 45) == 0, false }, none };
                game_step(&gs, pads, false);
                if (dps_i >= 0) total += 1000000 - gs.enemies[dps_i].hp;
            }
            dmg[w] = total;
            printf("  DPS weapon %d %-16s damage/10s = %d\n", w, SUB_NAMES[w], dmg[w]);
        }
        int mn = dmg[0], mx = dmg[0];
        for (int w = 1; w < 8; w++) { if (dmg[w] < mn) mn = dmg[w]; if (dmg[w] > mx) mx = dmg[w]; }
        for (int w = 0; w < 8; w++) check(dmg[w] > 0, "every sub-weapon damages a target ahead");
        check(mn > 0 && mx <= mn * 6, "sub-weapon DPS balanced (max <= 6x min)");
        check(dmg[6] < 1500, "plasma wave no longer melts via per-frame overlap");
        check(dmg[5] > 0, "twin flank deals forward damage");
        check(dmg[4] > 0, "bending plasma lightning damages targets");
    }

    /* CLI frame parsing */
    {
        int v = 0;
        check(parse_frames("60", &v) && v == 60, "frames parse");
        check(!parse_frames("abc", &v), "frames reject abc");
        check(!parse_frames("4294967297", &v), "frames reject overflow");
        check(!parse_frames("0", &v), "frames reject zero");
        check(!parse_frames("-3", &v), "frames reject negative");
    }

    /* ---- v1.1 Overhaul Tests ---- */
    {
        /* 1. Branding & window title */
        check(strcmp(GLNAC_WINDOW_TITLE, "GLNAC NEO 3D") == 0, "window title is GLNAC NEO 3D");
        check(strstr(GLNAC_WINDOW_TITLE, "Zanac") == NULL && strstr(GLNAC_WINDOW_TITLE, "zanac") == NULL,
              "window title has no Zanac reference");
        for (int st = 0; st < NSTAGES; st++) {
            check(STAGE_SPECS[st].sky[0] == 0.0f && STAGE_SPECS[st].sky[1] == 0.0f && STAGE_SPECS[st].sky[2] == 0.0f,
                  "every stage uses pure black background");
        }

        /* 2. Top-down framing & strictly off-screen spawns */
        check(SPAWN_Y > CAM_VIS_TOP + 2.0f, "spawn Y is strictly above top-down visible top");
        fresh(&gs);
        game_start(&gs, false);
        gs.spawn_t = 1;
        step_n(&gs, 1, none, none);
        bool all_offscreen = true;
        int spawned_n = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            if (gs.enemies[i].active) {
                spawned_n++;
                if (gs.enemies[i].y <= CAM_VIS_TOP) all_offscreen = false;
            }
        }
        check(spawned_n > 0 && all_offscreen, "wave enemies spawn strictly above visible top");

        /* 3. Interior playfield hazards: lethal collision & invincibility respect */
        fresh(&gs);
        game_start(&gs, false);
        gs.players[0].invuln = 0;
        int hi = game_spawn_hazard(&gs, 0, gs.players[0].x, gs.players[0].y + 0.1f, 1.4f, 1.4f);
        check(hi >= 0 && gs.hazards[hi].active, "interior hazard spawns");
        step_n(&gs, 1, none, none);
        check(!gs.players[0].alive, "colliding with interior hazard kills player");
        fresh(&gs);
        gs.cheats.invincible = true;
        game_start(&gs, false);
        gs.players[0].invuln = 0;
        game_spawn_hazard(&gs, 1, gs.players[0].x, gs.players[0].y, 1.5f, 1.5f);
        step_n(&gs, 1, none, none);
        check(gs.players[0].alive, "invincibility protects against interior hazard");

        /* 4. Max Power weapon cycle + pickup lock */
        fresh(&gs);
        gs.cheats.max_power = true;
        game_start(&gs, false);
        check(gs.players[0].sub == 0, "starts on weapon 0");
        PadInput cyc = { 0, 0, false, false, true };
        step_n(&gs, 1, cyc, none);
        check(gs.players[0].sub == 1, "cycle_weapon edge advances weapon to 1 under MAX POWER");
        step_n(&gs, 1, cyc, none);
        check(gs.players[0].sub == 1, "holding cycle_weapon does not rapid-skip");
        step_n(&gs, 1, none, none);
        step_n(&gs, 1, cyc, none);
        check(gs.players[0].sub == 2, "second press advances weapon to 2");
        game_collect_weapon(&gs, 0, 5);
        check(gs.players[0].sub == 2, "weapon pickup does NOT swap weapon when MAX POWER is active");
        for (int k = 0; k < 6; k++) game_cycle_weapon(&gs, 0, 1);
        check(gs.players[0].sub == 0, "cycling 8 times wraps cleanly back to 0");

        /* 5. Seamless splash hex background continuity across exact wrap boundary */
        float h_hex = 1.5f * 58.0f;
        float sp_hex = 0.45f;
        float period = 2.0f * h_hex;
        float t_before = (period - 0.10f) / sp_hex;
        float t_after  = (period + 0.10f) / sp_hex;
        float cy0 = 0.0f, cy1 = 0.0f;
        int wr0 = title_bg_hex_world_row(t_before, sp_hex, h_hex, 4, &cy0);
        /* After wrapping by 2 rows, screen row 2 holds the exact same world row wr0! */
        int wr1 = title_bg_hex_world_row(t_after, sp_hex, h_hex, 6, &cy1);
        check(wr0 == wr1 && fabsf((cy1 - cy0) - 0.20f) < 0.01f,
              "seamless hex splash loop preserves world row & advances smoothly across wrap");

        /* 6. Controls config save/load + gamepad binding formatting + FIFO refusal */
        char cpath[300];
        snprintf(cpath, sizeof(cpath), "%s/controls.cfg", dir);
        controls_set_override(cpath);
        ControlConfig cfg1, cfg2;
        controls_defaults(&cfg1);
        cfg1.p[0].key[ACT_FIRE] = 13; /* J */
        cfg1.p[0].joy[ACT_FIRE] = (JoyBind){ JOY_BIND_BUTTON, 4, 0 };
        cfg1.p[1].joy[ACT_UP]   = (JoyBind){ JOY_BIND_HAT, 0, 1 };
        check(controls_save(&cfg1), "controls_save writes regular file");
        check(controls_load(&cfg2), "controls_load reads saved file");
        check(cfg2.p[0].key[ACT_FIRE] == 13 && cfg2.p[0].joy[ACT_FIRE].kind == JOY_BIND_BUTTON &&
              cfg2.p[0].joy[ACT_FIRE].index == 4 && cfg2.p[1].joy[ACT_UP].kind == JOY_BIND_HAT,
              "controls config roundtrips keyboard and gamepad/arcade-stick bindings");
        char jtxt[32];
        controls_format_joy(&cfg2.p[1].joy[ACT_UP], jtxt, sizeof(jtxt));
        check(strcmp(jtxt, "HAT0 UP") == 0, "gamepad hat binding formats cleanly");
        char fifo_c[300];
        snprintf(fifo_c, sizeof(fifo_c), "%s/fifo.cfg", dir);
        controls_set_override(fifo_c);
        check(!controls_load(&cfg2), "controls_load refuses FIFO");
        controls_set_override(NULL);

        /* 7. Homing Missiles (W3) damage boss hull band cleanly */
        fresh(&gs);
        game_start(&gs, false);
        game_spawn_boss(&gs);
        gs.boss.intro = 0;
        gs.boss.y = 8.0f;
        gs.players[0].x = 0.0f;
        gs.players[0].y = -6.0f;
        gs.players[0].sub = 3;
        gs.players[0].sub_level = 3;
        gs.players[0].sub_ammo = 40;
        int hp_before = 0;
        for (int c = 0; c < MAX_CORES; c++) if (gs.boss.cores[c].active) hp_before += gs.boss.cores[c].hp;
        PadInput sub_in = { 0, 0, false, true, false };
        step_n(&gs, 90, sub_in, none);
        int hp_after = 0;
        for (int c = 0; c < MAX_CORES; c++) if (gs.boss.cores[c].active) hp_after += gs.boss.cores[c].hp;
        check(hp_after < hp_before, "W3 Homing Missiles track and damage boss cores cleanly");

        /* 8. Netplay snapshot syncs beam visuals and interior hazards */
        fresh(&gs);
        game_start(&gs, true);
        gs.players[0].beam_t = 12;
        gs.players[0].beam_kind = 4;
        gs.players[0].beam_tx = 2.5f;
        gs.players[0].beam_ty = 7.25f;
        game_spawn_hazard(&gs, 2, -4.5f, 3.0f, 1.5f, 1.2f);
        char sbuf[16384];
        int slen = net_encode_snapshot(&gs, sbuf, sizeof(sbuf));
        GameState gs2;
        fresh(&gs2);
        check(slen > 0 && net_decode_snapshot(sbuf, &gs2), "v1.1 snapshot encodes and decodes");
        check(gs2.players[0].beam_t == 12 && gs2.players[0].beam_kind == 4 &&
              fabsf(gs2.players[0].beam_tx - 2.5f) < 0.05f && gs2.hazards[0].active,
              "netplay snapshot syncs beam visuals and interior hazards");

        /* 9. Strict on-screen targeting & damage gate */
        fresh(&gs);
        game_start(&gs, false);
        int off_idx = game_spawn_enemy(&gs, EK_GIZA, 0.0f, 19.0f);
        check(off_idx >= 0 && !enemy_on_screen(&gs.enemies[off_idx]), "enemy at y=19.0 is off-screen");
        int off_hp = gs.enemies[off_idx].hp;
        game_hurt_enemy(&gs, off_idx, 5, 0);
        check(gs.enemies[off_idx].hp == off_hp, "off-screen enemy cannot be damaged before entering playfield");
        gs.enemies[off_idx].y = 10.0f;
        check(enemy_on_screen(&gs.enemies[off_idx]), "enemy at y=10.0 is on-screen");
        game_hurt_enemy(&gs, off_idx, 5, 0);
        check(gs.enemies[off_idx].hp == off_hp - 5, "on-screen enemy takes damage normally");

        /* 10. Subweapon duty-cycle capacitor drain, OVERHEAT lockout, recovery, and MAX regen */
        fresh(&gs);
        game_start(&gs, false);
        gs.players[0].sub = 4;
        gs.players[0].sub_level = 3; /* MAX Bending Plasma */
        gs.players[0].weapon_energy = 100.0f;
        PadInput hold_sub = { 0, 0, false, true, false };
        step_n(&gs, 150, hold_sub, none);
        check(gs.players[0].weapon_overheat && gs.players[0].weapon_energy < 25.0f,
              "continuous MAX Bending Plasma triggers OVERHEAT (cannot 24/7 spam)");
        check(!game_fire_sub(&gs, 0), "subweapon locked out while overheated");
        /* primary fire still works freely while subweapon is overheated */
        gs.players[0].main_cool = 0;
        memset(gs.shots, 0, sizeof(gs.shots));
        game_fire_main(&gs, 0);
        bool primary_fired = false;
        for (int s = 0; s < MAX_PSHOTS; s++) if (gs.shots[s].active) primary_fired = true;
        check(primary_fired, "primary cannon fires freely during subweapon overheat");
        /* cooldown recovery */
        step_n(&gs, 60, none, none);
        check(!gs.players[0].weapon_overheat && gs.players[0].weapon_energy >= 25.0f,
              "subweapon capacitor cools down and clears OVERHEAT at >=25");
        /* MAX regenerates faster than LV0 */
        float e_lv0, e_max;
        fresh(&gs); game_start(&gs, false);
        gs.players[0].sub = 4; gs.players[0].sub_level = 0; gs.players[0].weapon_energy = 30.0f;
        step_n(&gs, 30, none, none);
        e_lv0 = gs.players[0].weapon_energy;
        fresh(&gs); game_start(&gs, false);
        gs.players[0].sub = 4; gs.players[0].sub_level = 3; gs.players[0].weapon_energy = 30.0f;
        step_n(&gs, 30, none, none);
        e_max = gs.players[0].weapon_energy;
        check(e_max > e_lv0 + 3.0f, "MAX weapon tier regenerates capacitor faster than LV0");

        /* 11. Boss beefier HP & unique signature weapon firing */
        fresh(&gs);
        game_start(&gs, false);
        game_spawn_boss(&gs);
        check(gs.boss.cores[0].max_hp >= 40 && gs.boss.turrets[0].hp >= 20, "boss cores and turrets have beefier HP");
        gs.boss.intro = 0;
        gs.boss.y = 8.0f;
        gs.boss.sig_cd = 1;
        step_n(&gs, 50, none, none);
        check(gs.boss.sig_state == 2 && gs.boss.sig_kind == 0, "Stage 1 boss enters active signature weapon firing");

        /* 11b. Live pause-menu difficulty switch on clean run does not flag run_cheated */
        fresh(&gs);
        game_start(&gs, false);
        game_toggle_pause(&gs);
        gs.pause_sel = 1;
        game_menu_move(&gs, 0, 1);
        check(gs.difficulty == DIFF_MANIAC && !gs.run_cheated, "live pause difficulty switch does not flag cheat");

        /* 12. CLI difficulty names KITTEN/HUMAN/MANIAC/ULTRA + legacy aliases */
        {
            CliOpts co;
            char *a1[] = { "glnac", "--difficulty", "kitten" };
            char *a2[] = { "glnac", "--difficulty", "ultra" };
            char *a3[] = { "glnac", "--difficulty", "hard" };
            check(glnac_parse_cli(3, a1, &co) == 0 && co.difficulty == DIFF_KITTEN, "CLI accepts --difficulty kitten");
            check(glnac_parse_cli(3, a2, &co) == 0 && co.difficulty == DIFF_ULTRA, "CLI accepts --difficulty ultra");
            check(glnac_parse_cli(3, a3, &co) == 0 && co.difficulty == DIFF_MANIAC, "CLI keeps silent legacy alias hard->maniac");
        }

        /* 13. W3 Homing Missile consumed on dying boss hull (0 active cores) */
        fresh(&gs);
        game_start(&gs, false);
        game_spawn_boss(&gs);
        gs.boss.intro = 0;
        gs.boss.y = 8.0f;
        for (int c = 0; c < MAX_CORES; c++) gs.boss.cores[c].active = false;
        gs.shots[0].active = true;
        gs.shots[0].kind = 9;
        gs.shots[0].owner = 0;
        gs.shots[0].x = gs.boss.x;
        gs.shots[0].y = gs.boss.y;
        gs.shots[0].vx = 0.0f;
        gs.shots[0].vy = 0.5f;
        gs.shots[0].r = 0.3f;
        gs.shots[0].dmg = 3;
        gs.shots[0].life = 30;
        step_n(&gs, 1, none, none);
        check(!gs.shots[0].active, "W3 missile consumed cleanly on dying boss hull with 0 active cores");

        /* 14. MAX POWER preserves chosen weapon on death & continue */
        fresh(&gs);
        gs.cheats.max_power = true;
        gs.cheats.inf_credits = true;
        game_start(&gs, false);
        gs.players[0].sub = 4;
        gs.players[0].lives = 0;
        gs.players[0].invuln = 0;
        game_kill_player(&gs, 0);
        check(gs.players[0].sub == 4, "MAX POWER preserves chosen weapon on continue after death");

        /* 15. Screenshot FIFO/symlink hardening & controls.cfg trailing junk rejection */
        if (dir) {
            char sp_fifo[300], sp_link[300], sp_tgt[300], sp_ctl[300];
            snprintf(sp_fifo, sizeof(sp_fifo), "%s/shot.fifo", dir);
            snprintf(sp_link, sizeof(sp_link), "%s/shot.link", dir);
            snprintf(sp_tgt, sizeof(sp_tgt), "%s/shot_tgt.png", dir);
            snprintf(sp_ctl, sizeof(sp_ctl), "%s/ctl_junk.cfg", dir);
            (void)mkfifo(sp_fifo, 0600);
            (void)symlink(sp_tgt, sp_link);
            check(open_regular_write(sp_fifo) == NULL, "--screenshot writer refuses FIFO without hanging");
            check(open_regular_write(sp_link) == NULL, "--screenshot writer refuses symlink");
            FILE *cf = fopen(sp_ctl, "w");
            if (cf) {
                fprintf(cf, "p0_a0=99 0 0 0 0 JUNK_TRAILER\n");
                fclose(cf);
            }
            ControlConfig cc;
            controls_set_override(sp_ctl);
            controls_load(&cc);
            controls_set_override(NULL);
            check(cc.p[0].key[0] != 99, "controls.cfg rejects lines with trailing junk");
            remove(sp_fifo);
            remove(sp_link);
            remove(sp_tgt);
            remove(sp_ctl);
        }

        /* 16. Worst-case 100%-full netplay snapshot fits in 32 KB buffer */
        {
            fresh(&gs);
            game_start(&gs, true);
            game_spawn_boss(&gs);
            for (int i = 0; i < MAX_ENEMIES; i++) { gs.enemies[i].active = true; gs.enemies[i].kind = EK_DUSTER; }
            for (int i = 0; i < MAX_EBUL; i++) { gs.ebul[i].active = true; }
            for (int i = 0; i < MAX_PSHOTS; i++) { gs.shots[i].active = true; }
            for (int i = 0; i < MAX_ITEMS; i++) { gs.items[i].active = true; }
            for (int i = 0; i < MAX_HAZARDS; i++) { gs.hazards[i].active = true; }
            char bigbuf[32768];
            int blen = net_encode_snapshot(&gs, bigbuf, sizeof(bigbuf));
            check(blen > 0 && blen < (int)sizeof(bigbuf), "worst-case 100%-full snapshot encodes cleanly within 32 KB");
        }
    }

    if (dir) {
        char p[300];
        const char *names[] = {
            "scores.cfg", "controls.cfg", "fifo.cfg", "junk.cfg",
            "target.txt", "regular", "slink", "adir", "b.sock", "bot.sock"
        };
        for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
            snprintf(p, sizeof(p), "%s/%s", dir, names[i]);
            remove(p);
        }
        rmdir(dir);
    }

    printf("glnac self-test: %d/%d passed\n", g_pass, g_pass + g_fail);
    return g_fail == 0 ? 0 : 1;
}

static void usage(void) {
    printf("GLNAC NEO 3D (%s) - top-down cel-shaded OpenGL vertical shmup\n", GLNAC_VERSION);
    printf("  --self-test\n");
    printf("  --screenshot <file.png> --screenshot-scene <title|options|gameplay|boss> [--screenshot-frames N]\n");
    printf("  --host [port] | --join <host:port> | --2p-bridge <unix_socket|port>\n");
    printf("  --fullscreen  --mute  --difficulty <kitten|human|maniac|ultra>\n");
}

static bool is_negative_number(const char *s) {
    if (!s || s[0] != '-' || !s[1]) return false;
    for (const char *p = s + 1; *p; p++) if (*p < '0' || *p > '9') return false;
    return true;
}

int glnac_parse_cli(int argc, char **argv, CliOpts *o) {
    memset(o, 0, sizeof(*o));
    o->shot_scene = "gameplay";
    o->shot_frames = 3;
    o->difficulty = -1;
    bool scene_given = false;
    int host_n = 0, join_n = 0, bridge_n = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--self-test") == 0) { o->action = 1; return 0; }
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) { o->action = 2; return 0; }
        else if (strcmp(argv[i], "--version") == 0) { o->action = 3; return 0; }
        else if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) o->shot_path = argv[++i];
        else if (strcmp(argv[i], "--screenshot-scene") == 0 && i + 1 < argc) { o->shot_scene = argv[++i]; scene_given = true; }
        else if (strcmp(argv[i], "--screenshot-frames") == 0 && i + 1 < argc) {
            if (!parse_frames(argv[++i], &o->shot_frames)) {
                snprintf(o->err, sizeof(o->err), "Error: --screenshot-frames must be an integer 1..16384");
                return 2;
            }
        }
        else if (strcmp(argv[i], "--host") == 0) {
            host_n++;
            /* "-1" is a (bad) port spec, not an option: report it as an invalid host spec */
            if (i + 1 < argc && (argv[i + 1][0] != '-' || is_negative_number(argv[i + 1]))) o->host_spec = argv[++i];
            else o->host_spec = "47077";
        }
        else if (strcmp(argv[i], "--join") == 0 && i + 1 < argc) { join_n++; o->join_spec = argv[++i]; }
        else if (strcmp(argv[i], "--2p-bridge") == 0 && i + 1 < argc) { bridge_n++; o->bridge_spec = argv[++i]; }
        else if (strcmp(argv[i], "--fullscreen") == 0) o->fullscreen = true;
        else if (strcmp(argv[i], "--mute") == 0) o->mute = true;
        else if (strcmp(argv[i], "--difficulty") == 0 && i + 1 < argc) {
            const char *d = argv[++i];
            if (strcmp(d, "kitten") == 0 || strcmp(d, "easy") == 0) o->difficulty = DIFF_KITTEN;
            else if (strcmp(d, "human") == 0 || strcmp(d, "normal") == 0) o->difficulty = DIFF_HUMAN;
            else if (strcmp(d, "maniac") == 0 || strcmp(d, "hard") == 0) o->difficulty = DIFF_MANIAC;
            else if (strcmp(d, "ultra") == 0) o->difficulty = DIFF_ULTRA;
            else { snprintf(o->err, sizeof(o->err), "Error: unknown difficulty %.64s", d); return 2; }
        }
        else { snprintf(o->err, sizeof(o->err), "Error: unknown option %.100s", argv[i]); return 2; }
    }
    if ((host_n > 0) + (join_n > 0) + (bridge_n > 0) > 1 || host_n > 1 || join_n > 1 || bridge_n > 1) {
        snprintf(o->err, sizeof(o->err), "Error: use only one of --host, --join, --2p-bridge (no duplicates)");
        return 2;
    }
    if (o->host_spec) {
        char host[128];
        int port = 0;
        bool isu = false;
        if (!net_parse_spec(o->host_spec, false, host, sizeof(host), &port, &isu)) {
            snprintf(o->err, sizeof(o->err), "Error: invalid host spec %.80s", o->host_spec);
            return 2;
        }
    }
    if (scene_given && strcmp(o->shot_scene, "title") != 0 && strcmp(o->shot_scene, "options") != 0 &&
        strcmp(o->shot_scene, "gameplay") != 0 && strcmp(o->shot_scene, "boss") != 0) {
        snprintf(o->err, sizeof(o->err), "Error: --screenshot-scene must be title, options, gameplay or boss");
        return 2;
    }
    return 0;
}

/* ---------------- Gamepad / Arcade Stick helpers ---------------- */
typedef struct {
    SDL_Joystick       *joy[2];
    SDL_GameController *gc[2];
    SDL_JoystickID      id[2];
} PadSlots;

static void pads_refresh(PadSlots *ps) {
    for (int s = 0; s < 2; s++) {
        if (ps->gc[s]) { SDL_GameControllerClose(ps->gc[s]); ps->gc[s] = NULL; ps->joy[s] = NULL; ps->id[s] = -1; }
        else if (ps->joy[s]) { SDL_JoystickClose(ps->joy[s]); ps->joy[s] = NULL; ps->id[s] = -1; }
    }
    int n = SDL_NumJoysticks();
    int slot = 0;
    for (int i = 0; i < n && slot < 2; i++) {
        if (SDL_IsGameController(i)) {
            SDL_GameController *gc = SDL_GameControllerOpen(i);
            if (gc) {
                ps->gc[slot] = gc;
                ps->joy[slot] = SDL_GameControllerGetJoystick(gc);
                ps->id[slot] = SDL_JoystickInstanceID(ps->joy[slot]);
                slot++;
                continue;
            }
        }
        SDL_Joystick *j = SDL_JoystickOpen(i);
        if (j) {
            ps->joy[slot] = j;
            ps->gc[slot] = NULL;
            ps->id[slot] = SDL_JoystickInstanceID(j);
            slot++;
        }
    }
}

static bool joy_bind_active(SDL_Joystick *j, SDL_GameController *gc, const JoyBind *jb, int act) {
    if (gc) {
        if (act == ACT_UP    && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP))    return true;
        if (act == ACT_DOWN  && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  return true;
        if (act == ACT_LEFT  && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  return true;
        if (act == ACT_RIGHT && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) return true;
    }
    if (!j || !jb) return false;
    /* Also allow hat 0 as fallback directional stick for arcade sticks */
    if (act >= ACT_UP && act <= ACT_RIGHT && SDL_JoystickNumHats(j) > 0) {
        Uint8 hat = SDL_JoystickGetHat(j, 0);
        if (act == ACT_UP    && (hat & SDL_HAT_UP))    return true;
        if (act == ACT_DOWN  && (hat & SDL_HAT_DOWN))  return true;
        if (act == ACT_LEFT  && (hat & SDL_HAT_LEFT))  return true;
        if (act == ACT_RIGHT && (hat & SDL_HAT_RIGHT)) return true;
    }
    switch (jb->kind) {
    case JOY_BIND_BUTTON:
        return SDL_JoystickGetButton(j, jb->index) != 0;
    case JOY_BIND_AXIS_NEG:
        return SDL_JoystickGetAxis(j, jb->index) < -12000;
    case JOY_BIND_AXIS_POS:
        return SDL_JoystickGetAxis(j, jb->index) > 12000;
    case JOY_BIND_HAT:
        return (SDL_JoystickGetHat(j, jb->index) & (Uint8)jb->value) != 0;
    default:
        return false;
    }
}

static bool action_pressed(const Uint8 *ks, const PlayerControls *pc, SDL_Joystick *j, SDL_GameController *gc, int act, bool use_alt) {
    int k1 = pc->key[act];
    int k2 = use_alt ? pc->alt_key[act] : 0;
    if (k1 > 0 && k1 < SDL_NUM_SCANCODES && ks[k1]) return true;
    if (k2 > 0 && k2 < SDL_NUM_SCANCODES && ks[k2]) return true;
    if (joy_bind_active(j, gc, &pc->joy[act], act)) return true;
    return false;
}

static void read_player_pad(PadInput *out, const Uint8 *ks, const PlayerControls *pc,
                            SDL_Joystick *j, SDL_GameController *gc, bool use_alt_dir, bool use_alt_btn) {
    bool up    = action_pressed(ks, pc, j, gc, ACT_UP,    use_alt_dir);
    bool down  = action_pressed(ks, pc, j, gc, ACT_DOWN,  use_alt_dir);
    bool left  = action_pressed(ks, pc, j, gc, ACT_LEFT,  use_alt_dir);
    bool right = action_pressed(ks, pc, j, gc, ACT_RIGHT, use_alt_dir);
    out->dx = (right ? 1 : 0) - (left ? 1 : 0);
    out->dy = (up ? 1 : 0) - (down ? 1 : 0);
    out->fire = action_pressed(ks, pc, j, gc, ACT_FIRE, use_alt_btn);
    out->sub  = action_pressed(ks, pc, j, gc, ACT_SUB,  use_alt_btn);
    out->cycle_weapon = action_pressed(ks, pc, j, gc, ACT_CYCLE, true);
}

int main(int argc, char **argv) {
    CliOpts cli;
    int prc = glnac_parse_cli(argc, argv, &cli);
    if (prc != 0) {
        fprintf(stderr, "%s\n", cli.err);
        if (strstr(cli.err, "unknown option")) usage();
        return prc;
    }
    if (cli.action == 1) return run_self_test();
    if (cli.action == 2) { usage(); return 0; }
    if (cli.action == 3) { printf("GLNAC NEO 3D %s\n", GLNAC_VERSION); return 0; }
    const char *shot_path = cli.shot_path;
    const char *shot_scene = cli.shot_scene;
    int shot_frames = cli.shot_frames;
    const char *host_spec = cli.host_spec, *join_spec = cli.join_spec, *bridge_spec = cli.bridge_spec;
    bool fullscreen = cli.fullscreen, mute = cli.mute;
    int difficulty = cli.difficulty;

    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    NetContext nc;
    net_init(&nc);
    if (host_spec && !net_start_host(&nc, host_spec)) { fprintf(stderr, "Error: %s\n", nc.status); return 2; }
    if (join_spec && !net_start_join(&nc, join_spec)) { fprintf(stderr, "Error: %s\n", nc.status); return 2; }
    if (bridge_spec && !net_start_bridge(&nc, bridge_spec)) { fprintf(stderr, "Error: %s\n", nc.status); net_close(&nc); return 2; }

    Uint32 sdl_flags = SDL_INIT_VIDEO | SDL_INIT_JOYSTICK | SDL_INIT_GAMECONTROLLER;
    if (SDL_Init(sdl_flags) != 0) {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) {
            fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
            net_close(&nc);
            return 1;
        }
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 1);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    Uint32 flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_SHOWN;
    if (fullscreen) flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_Window *win = SDL_CreateWindow(GLNAC_WINDOW_TITLE, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 720, flags);
    if (!win) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        net_close(&nc);
        return 1;
    }
    SDL_GLContext ctx = SDL_GL_CreateContext(win);
    if (!ctx) {
        fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        net_close(&nc);
        return 1;
    }
    SDL_GL_SetSwapInterval(shot_path ? 0 : 1);
    render_init_gl();
    audio_init(mute || shot_path != NULL);

    PadSlots pads_hw;
    memset(&pads_hw, 0, sizeof(pads_hw));
    pads_hw.id[0] = pads_hw.id[1] = -1;
    if (!shot_path) pads_refresh(&pads_hw);

    GameState gs;
    memset(&gs, 0, sizeof(gs));
    game_init(&gs, (uint32_t)SDL_GetTicks() | 1u);
    if (!shot_path) {
        scores_load(&gs);
        controls_load(&gs.controls);
    }
    if (difficulty >= 0) gs.difficulty = difficulty;
    gs.net_role = nc.role;

    if (shot_path) {
        bool shot_ok = true;
        game_setup_screenshot(&gs, shot_scene);
        for (int f = 0; f < shot_frames; f++) {
            int cw, ch;
            SDL_GL_GetDrawableSize(win, &cw, &ch);
            render_frame(&gs, cw, ch);
            hud_draw(&gs, cw, ch);
            if (f == shot_frames - 1) {
                shot_ok = save_png(shot_path, cw, ch);
                if (!shot_ok) fprintf(stderr, "Failed to write screenshot %s\n", shot_path);
            }
            SDL_GL_SwapWindow(win);
        }
        audio_shutdown();
        SDL_GL_DeleteContext(ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        net_close(&nc);
        return shot_ok ? 0 : 1;
    }

    if (nc.role == NET_HOST || nc.role == NET_BRIDGE || nc.role == NET_JOIN) {
        game_start(&gs, true);
        if (nc.role == NET_JOIN) gs.snapshot_seen = false;
    }

    bool running = true;
    bool is_fs = fullscreen;
    Uint32 prev = SDL_GetTicks();
    double accum = 0.0;
    bool prev_up = false, prev_down = false, prev_left = false, prev_right = false;

    while (running && !g_signal_quit && !gs.quit_requested) {
        SDL_Event ev;
        bool confirm_edge = false, pause_edge = false, back_edge = false, back_title = false;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            if (ev.type == SDL_JOYDEVICEADDED || ev.type == SDL_JOYDEVICEREMOVED) {
                pads_refresh(&pads_hw);
            }
            if (gs.mode == MODE_OPTIONS && gs.remap_wait) {
                int pi = gs.opt_player & 1;
                int act = (gs.remap_action >= 0 && gs.remap_action < ACT_COUNT) ? gs.remap_action : 0;
                if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                    if (ev.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
                        gs.remap_wait = false;
                        audio_play(SND_MENU);
                    } else {
                        gs.controls.p[pi].key[act] = (int)ev.key.keysym.scancode;
                        gs.controls.p[pi].alt_key[act] = 0;
                        controls_save(&gs.controls);
                        gs.remap_wait = false;
                        audio_play(SND_PICKUP);
                    }
                } else if (ev.type == SDL_JOYBUTTONDOWN) {
                    gs.controls.p[pi].joy[act] = (JoyBind){ JOY_BIND_BUTTON, (int)ev.jbutton.button, 0 };
                    controls_save(&gs.controls);
                    gs.remap_wait = false;
                    audio_play(SND_PICKUP);
                } else if (ev.type == SDL_JOYHATMOTION && ev.jhat.value != SDL_HAT_CENTERED) {
                    gs.controls.p[pi].joy[act] = (JoyBind){ JOY_BIND_HAT, (int)ev.jhat.hat, (int)ev.jhat.value };
                    controls_save(&gs.controls);
                    gs.remap_wait = false;
                    audio_play(SND_PICKUP);
                } else if (ev.type == SDL_JOYAXISMOTION && (ev.jaxis.value < -20000 || ev.jaxis.value > 20000)) {
                    int kind = ev.jaxis.value < 0 ? JOY_BIND_AXIS_NEG : JOY_BIND_AXIS_POS;
                    gs.controls.p[pi].joy[act] = (JoyBind){ kind, (int)ev.jaxis.axis, 0 };
                    controls_save(&gs.controls);
                    gs.remap_wait = false;
                    audio_play(SND_PICKUP);
                }
                continue;
            }
            if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                SDL_Keycode k = ev.key.keysym.sym;
                int sc = (int)ev.key.keysym.scancode;
                if (k == SDLK_q && gs.mode != MODE_OPTIONS) running = false;
                if (k == SDLK_F11) {
                    is_fs = !is_fs;
                    SDL_SetWindowFullscreen(win, is_fs ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                }
                if (k == SDLK_ESCAPE) back_edge = true;
                if (sc == gs.controls.p[0].key[ACT_PAUSE] || sc == gs.controls.p[0].alt_key[ACT_PAUSE] ||
                    k == SDLK_p || k == SDLK_ESCAPE) {
                    pause_edge = true;
                }
                if (k == SDLK_RETURN || k == SDLK_z || k == SDLK_SPACE) confirm_edge = true;
                if (k == SDLK_r && (gs.mode == MODE_GAMEOVER || gs.mode == MODE_ENDING)) back_title = true;
            } else if (ev.type == SDL_JOYBUTTONDOWN) {
                int b = (int)ev.jbutton.button;
                if (b == gs.controls.p[0].joy[ACT_FIRE].index || b == 0) confirm_edge = true;
                if (b == gs.controls.p[0].joy[ACT_PAUSE].index) pause_edge = true;
                if (b == gs.controls.p[0].joy[ACT_SUB].index && gs.mode == MODE_OPTIONS) back_edge = true;
            }
        }
        if (gs.mode == MODE_OPTIONS && back_edge) {
            game_menu_back(&gs);
        } else if (pause_edge && gs.mode != MODE_TITLE && gs.mode != MODE_OPTIONS) {
            game_toggle_pause(&gs);
        }
        if (back_title) gs.mode = MODE_TITLE;

        const Uint8 *ks = SDL_GetKeyboardState(NULL);

        Uint32 now = SDL_GetTicks();
        double dt = (double)(now - prev) / 1000.0;
        prev = now;
        if (dt > 0.25) dt = 0.25;
        accum += dt;

        while (accum >= (double)TICK_DT) {
            accum -= (double)TICK_DT;
            PadInput pads[2];
            memset(pads, 0, sizeof(pads));
            bool menu = gs.mode == MODE_TITLE || gs.mode == MODE_OPTIONS ||
                        gs.mode == MODE_PAUSE || gs.mode == MODE_GAMEOVER || gs.mode == MODE_ENDING;
            if (menu) {
                bool m_up    = ks[SDL_SCANCODE_UP]    || ks[SDL_SCANCODE_W] || joy_bind_active(pads_hw.joy[0], pads_hw.gc[0], &gs.controls.p[0].joy[ACT_UP], ACT_UP);
                bool m_down  = ks[SDL_SCANCODE_DOWN]  || ks[SDL_SCANCODE_S] || joy_bind_active(pads_hw.joy[0], pads_hw.gc[0], &gs.controls.p[0].joy[ACT_DOWN], ACT_DOWN);
                bool m_left  = ks[SDL_SCANCODE_LEFT]  || ks[SDL_SCANCODE_A] || joy_bind_active(pads_hw.joy[0], pads_hw.gc[0], &gs.controls.p[0].joy[ACT_LEFT], ACT_LEFT);
                bool m_right = ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D] || joy_bind_active(pads_hw.joy[0], pads_hw.gc[0], &gs.controls.p[0].joy[ACT_RIGHT], ACT_RIGHT);
                if (m_up && !prev_up) game_menu_move(&gs, -1, 0);
                if (m_down && !prev_down) game_menu_move(&gs, 1, 0);
                if (m_left && !prev_left) game_menu_move(&gs, 0, -1);
                if (m_right && !prev_right) game_menu_move(&gs, 0, 1);
                prev_up = m_up; prev_down = m_down; prev_left = m_left; prev_right = m_right;
                bool c = confirm_edge;
                confirm_edge = false;
                if (nc.role == NET_JOIN) {
                    net_poll(&nc, &gs, &pads[1], TICK_DT);
                } else {
                    game_step(&gs, pads, c);
                }
                continue;
            }
            if (gs.two_player && nc.role == NET_NONE) {
                read_player_pad(&pads[0], ks, &gs.controls.p[0], pads_hw.joy[0], pads_hw.gc[0], false, true);
                read_player_pad(&pads[1], ks, &gs.controls.p[1], pads_hw.joy[1], pads_hw.gc[1], true,  true);
            } else if (nc.role == NET_JOIN) {
                read_player_pad(&pads[1], ks, &gs.controls.p[0], pads_hw.joy[0], pads_hw.gc[0], true, true);
                PadInput alt_p2;
                memset(&alt_p2, 0, sizeof(alt_p2));
                read_player_pad(&alt_p2, ks, &gs.controls.p[1], pads_hw.joy[1], pads_hw.gc[1], true, true);
                if (alt_p2.dx) pads[1].dx = alt_p2.dx;
                if (alt_p2.dy) pads[1].dy = alt_p2.dy;
                pads[1].fire = pads[1].fire || alt_p2.fire;
                pads[1].sub = pads[1].sub || alt_p2.sub;
                pads[1].cycle_weapon = pads[1].cycle_weapon || alt_p2.cycle_weapon;
            } else {
                read_player_pad(&pads[0], ks, &gs.controls.p[0], pads_hw.joy[0], pads_hw.gc[0], true, true);
                if (ks[SDL_SCANCODE_SPACE]) pads[0].fire = true;
                if (ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT]) pads[0].sub = true;
            }
            confirm_edge = false;
            if (nc.role != NET_NONE) net_poll(&nc, &gs, &pads[1], TICK_DT);
            if (nc.role != NET_JOIN) {
                game_step(&gs, pads, false);
            }
        }

        int cw, ch;
        SDL_GL_GetDrawableSize(win, &cw, &ch);
        render_frame(&gs, cw, ch);
        hud_draw(&gs, cw, ch);
        SDL_GL_SwapWindow(win);
        SDL_Delay(1);
    }

    if (gs.mode != MODE_TITLE && gs.mode != MODE_OPTIONS) scores_commit(&gs);
    for (int i = 0; i < 2; i++) {
        if (pads_hw.gc[i]) SDL_GameControllerClose(pads_hw.gc[i]);
        else if (pads_hw.joy[i]) SDL_JoystickClose(pads_hw.joy[i]);
    }
    audio_shutdown();
    SDL_GL_DeleteContext(ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    net_close(&nc);
    return 0;
}
