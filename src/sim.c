#include "glnac.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const ShipSpec SHIP_SPECS[NSHIPS] = {
    { "AFX-01 VALKYRIE", "BALANCED FIGHTER",   0.20f, 0.42f, 1.00f, 0 },
    { "VX-9 DART",       "HIGH-SPEED INTERCEPTOR", 0.29f, 0.28f, 0.65f, 0 },
    { "HV-4 BASTION",    "HEAVY ARMORED GUNSHIP", 0.155f, 0.55f, 1.00f, 1 },
};

const DiffSpec DIFF_SPECS[NDIFF] = {
    { "KITTEN", 0,  55, 0.72f, 0.70f, 5, 5 },
    { "HUMAN",  0,  80, 1.00f, 1.00f, 3, 3 },
    { "MANIAC", 18, 99, 1.25f, 1.35f, 3, 2 },
    { "ULTRA",  38, 99, 1.55f, 1.80f, 2, 1 },
};

const StageSpec STAGE_SPECS[NSTAGES] = {
    { "ORBITAL TRENCH",  {0.00f,0.00f,0.00f}, {0.02f,0.13f,0.14f}, {0.01f,0.08f,0.09f}, {0.28f,0.42f,0.48f}, {0.08f,0.82f,0.86f}, 0 },
    { "CYBER GRID",      {0.00f,0.00f,0.00f}, {0.09f,0.03f,0.16f}, {0.05f,0.02f,0.10f}, {0.34f,0.22f,0.52f}, {0.62f,0.24f,1.00f}, 1 },
    { "REACTOR CANYON",  {0.00f,0.00f,0.00f}, {0.02f,0.13f,0.05f}, {0.01f,0.08f,0.03f}, {0.28f,0.46f,0.30f}, {0.18f,0.92f,0.36f}, 2 },
    { "ASTEROID BELT",   {0.00f,0.00f,0.00f}, {0.14f,0.09f,0.02f}, {0.09f,0.05f,0.01f}, {0.50f,0.44f,0.34f}, {0.96f,0.66f,0.14f}, 3 },
    { "CARRIER DECK",    {0.00f,0.00f,0.00f}, {0.14f,0.03f,0.10f}, {0.09f,0.02f,0.06f}, {0.48f,0.34f,0.46f}, {0.96f,0.20f,0.70f}, 4 },
    { "MONOLITH CORE",   {0.00f,0.00f,0.00f}, {0.03f,0.07f,0.16f}, {0.02f,0.04f,0.10f}, {0.30f,0.38f,0.58f}, {0.22f,0.50f,1.00f}, 5 },
    { "ION STORM",       {0.00f,0.00f,0.00f}, {0.15f,0.03f,0.04f}, {0.09f,0.02f,0.02f}, {0.52f,0.26f,0.28f}, {0.96f,0.20f,0.26f}, 6 },
    { "OMEGA CITADEL",   {0.00f,0.00f,0.00f}, {0.08f,0.11f,0.14f}, {0.04f,0.06f,0.08f}, {0.48f,0.56f,0.62f}, {0.74f,0.95f,1.00f}, 7 },
};

const char *ACTION_NAMES[ACT_COUNT] = {
    "UP", "DOWN", "LEFT", "RIGHT", "MAIN FIRE", "SUB WEAPON", "CYCLE WEAPON", "PAUSE"
};

const char *SUB_NAMES[8] = {
    "ALL-DIR VULCAN", "TURBO LASER", "ORBITAL SHIELD", "HOMING MISSILES",
    "BENDING PLASMA", "TWIN FLANK+", "PLASMA WAVE", "NOVA BOMB"
};
const int SUB_MAX_LEVEL[8] = { 4, 5, 5, 4, 3, 5, 5, 3 };

static const int BOSS_CORES[NSTAGES]  = { 2, 3, 3, 4, 4, 5, 5, 6 };
static const int BOSS_TIME[NSTAGES]   = { 60, 70, 75, 80, 85, 95, 100, 120 };
static const int BOSS_BONUS[NSTAGES]  = { 8000, 10000, 15000, 20000, 20000, 30000, 30000, 70000 };

static const int ENEMY_HP[EK_BOX + 1] = { 1, 1, 1, 2, 1, 2, 2, 4, 14, 3, 4, 6, 5 };
static const int ENEMY_SCORE[EK_BOX + 1] = { 0, 100, 60, 150, 200, 300, 300, 800, 1000, 500, 300, 500, 300 };

/* ------------------------------------------------------------------ */
float gl_clampf(float v, float lo, float hi) {
    if (!isfinite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

uint32_t gl_rand(GameState *gs) {
    uint32_t x = gs->rng ? gs->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    gs->rng = x;
    return x;
}

float gl_randf(GameState *gs) {
    return (float)(gl_rand(gs) & 0xFFFFFFu) / 16777216.0f;
}

static int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* ---------------------------- ALC ---------------------------------- */
/* All ALC arithmetic goes through 64-bit intermediates so extreme
 * INT_MAX / INT_MIN counters saturate instead of overflowing. */
static int alc_clamp64(int64_t v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (int)v;
}

static int alc_clamp(int v) { return alc_clamp64((int64_t)v); }

static int alc_add(int v, int d) { return alc_clamp64((int64_t)v + (int64_t)d); }

static int sat_inc(int v) { return v < INT_MAX ? v + 1 : INT_MAX; }

int alc_rank_raw(const ALC *a) {
    float r = 0.45f * (float)a->exp + 0.35f * (float)a->aim + 0.20f * (float)a->script;
    if (!isfinite(r)) return 0;
    return alc_clamp((int)lrintf(gl_clampf(r, 0.0f, 255.0f)));
}

void alc_shot(ALC *a, bool rapid) {
    if (rapid) {
        a->shots_fast = sat_inc(a->shots_fast);
        if (a->shots_fast % 8 == 0) { a->exp = alc_add(a->exp, 1); a->aim = alc_add(a->aim, 1); }
    } else {
        a->shots_slow = sat_inc(a->shots_slow);
        if (a->shots_slow % 256 == 0) { a->exp = alc_add(a->exp, 1); a->aim = alc_add(a->aim, 1); }
    }
    a->shots_since_kill = sat_inc(a->shots_since_kill);
    a->calm_frames = 0;
}

void alc_spawn(ALC *a) {
    a->spawns = sat_inc(a->spawns);
    if (a->spawns % 32 == 0) a->exp = alc_add(a->exp, 1);
}

void alc_kill(ALC *a) {
    a->kills = sat_inc(a->kills);
    if (a->kills % 16 == 0) a->exp = alc_add(a->exp, 1);
    int bonus = (a->shots_since_kill <= 2) ? 2 : ((a->shots_since_kill <= 5) ? 1 : 0);
    a->aim = alc_add(a->aim, bonus);
    a->shots_since_kill = 0;
}

void alc_took_weapon(ALC *a, bool changed) {
    if (changed) a->aim = 0;
    else a->aim = alc_add(a->aim, 1);
}

void alc_base_beaten(ALC *a) {
    a->exp = alc_clamp64((int64_t)a->exp / 4 + 1);
    a->script = alc_add(a->script, -8);
}

void alc_base_escaped(ALC *a) { a->exp = alc_add(a->exp, 17); }
void alc_ground_broken(ALC *a) { a->exp = alc_add(a->exp, -1); }
void alc_ground_escaped(ALC *a) { a->exp = alc_add(a->exp, 1); }
void alc_sart_shot(ALC *a) { a->exp = alc_add(a->exp, -2); }

void alc_died(ALC *a) {
    a->exp = alc_clamp64((int64_t)a->exp / 2);
    a->aim = 0;
}

/* restraint: after 2 seconds without firing, cool experience slowly */
void alc_tick(ALC *a, bool firing) {
    if (firing) { a->calm_frames = 0; return; }
    a->calm_frames = sat_inc(a->calm_frames);
    if (a->calm_frames > 120 && (a->calm_frames % 45) == 0) a->exp = alc_add(a->exp, -1);
}

int game_alc99(const GameState *gs) {
    const DiffSpec *d = &DIFF_SPECS[clampi(gs->difficulty, 0, NDIFF - 1)];
    int v;
    switch (gs->cheats.alc_lock) {
        case ALC_LOCK_LOW: v = 15; break;
        case ALC_LOCK_MID: v = 50; break;
        case ALC_LOCK_MAX: v = 99; break;
        default: v = alc_rank_raw(&gs->alc) * 99 / 255; break;
    }
    if (gs->cheats.alc_lock == ALC_LOCK_OFF) {
        if (v < d->alc_floor) v = d->alc_floor;
        if (v > d->alc_ceil) v = d->alc_ceil;
    }
    return clampi(v, 0, 99);
}

bool cheats_active(const Cheats *c) {
    return c->inf_credits || c->inf_lives || c->invincible || c->max_power ||
           c->alc_lock != ALC_LOCK_OFF || c->stage_select != 1;
}

/* ---------------------------- scores ------------------------------- */
static char g_scores_override[512];

void scores_set_override(const char *path) {
    snprintf(g_scores_override, sizeof(g_scores_override), "%s", path ? path : "");
}

static bool scores_path(char *out, size_t sz, bool create_dirs) {
    if (g_scores_override[0]) {
        int n = snprintf(out, sz, "%s", g_scores_override);
        return n > 0 && (size_t)n < sz;
    }
    const char *home = getenv("HOME");
    if (!home || !*home) return false;
    if (create_dirs) {
        char d1[400], d2[460];
        snprintf(d1, sizeof(d1), "%s/.config", home);
        mkdir(d1, 0755);
        snprintf(d2, sizeof(d2), "%s/.config/glnac", home);
        mkdir(d2, 0755);
    }
    int n = snprintf(out, sz, "%s/.config/glnac/scores.cfg", home);
    return n > 0 && (size_t)n < sz;
}

/* Open a save file without ever blocking on a FIFO and without following
 * symlinks; only regular files are accepted. */
static int open_regular(const char *path, int flags, mode_t mode) {
    int fd = open(path, flags | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC, mode);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Strict "key=<digits>" with nothing but an optional CR/LF afterwards. */
static bool parse_score_line(const char *line, const char *key, long *out) {
    size_t kl = strlen(key);
    if (strncmp(line, key, kl) != 0) return false;
    const char *p = line + kl;
    if (*p < '0' || *p > '9') return false;
    errno = 0;
    char *end = NULL;
    long v = strtol(p, &end, 10);
    if (errno != 0 || !end || end == p) return false;
    if (*end == '\r') end++;
    if (*end == '\n') end++;
    if (*end != '\0') return false;
    if (v < 0 || v > 99999999L) return false;
    *out = v;
    return true;
}

bool scores_load(GameState *gs) {
    char path[512];
    if (!scores_path(path, sizeof(path), false)) return false;
    int fd = open_regular(path, O_RDONLY, 0);
    if (fd < 0) return false;
    FILE *f = fdopen(fd, "r");
    if (!f) { close(fd); return false; }
    char line[128];
    int lines = 0;
    while (lines < 64 && fgets(line, sizeof(line), f)) {
        long v = 0;
        lines++;
        /* overlong lines (no newline in buffer) are junk */
        if (!strchr(line, '\n') && !feof(f)) {
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') { }
            continue;
        }
        if (parse_score_line(line, "legit_high=", &v)) gs->high_score = (int)v;
        else if (parse_score_line(line, "cheat_high=", &v)) gs->cheat_high = (int)v;
    }
    fclose(f);
    return true;
}

bool scores_save(const GameState *gs) {
    char path[512];
    if (!scores_path(path, sizeof(path), true)) return false;
    /* O_NOFOLLOW: refuse to write through a symlink. O_NONBLOCK: never hang on a FIFO. */
    int fd = open_regular(path, O_WRONLY | O_CREAT, 0600);
    if (fd < 0) return false;
    if (ftruncate(fd, 0) != 0) { close(fd); return false; }
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); return false; }
    fprintf(f, "legit_high=%d\n", gs->high_score);
    fprintf(f, "cheat_high=%d\n", gs->cheat_high);
    fclose(f);
    return true;
}

int game_total_score(const GameState *gs) {
    int t = gs->players[0].score;
    if (gs->two_player) t += gs->players[1].score;
    return clampi(t, 0, 99999999);
}

/* ---------------------- controls config ---------------------------- */
static char g_controls_override[256] = {0};

void controls_set_override(const char *path) {
    if (path && *path) snprintf(g_controls_override, sizeof(g_controls_override), "%s", path);
    else g_controls_override[0] = '\0';
}

static bool controls_path(char *out, size_t sz, bool create_dirs) {
    if (g_controls_override[0]) {
        int n = snprintf(out, sz, "%s", g_controls_override);
        return n > 0 && (size_t)n < sz;
    }
    const char *home = getenv("HOME");
    if (!home || !*home) return false;
    if (create_dirs) {
        char d1[400], d2[460];
        snprintf(d1, sizeof(d1), "%s/.config", home);
        mkdir(d1, 0755);
        snprintf(d2, sizeof(d2), "%s/.config/glnac", home);
        mkdir(d2, 0755);
    }
    int n = snprintf(out, sz, "%s/.config/glnac/controls.cfg", home);
    return n > 0 && (size_t)n < sz;
}

/* Standard SDL2 USB HID scancode constants (matches SDL_scancode.h) */
enum {
    SC_A = 4, SC_B = 5, SC_C = 6, SC_D = 7, SC_E = 8, SC_F = 9, SC_G = 10, SC_H = 11,
    SC_I = 12, SC_J = 13, SC_K = 14, SC_L = 15, SC_M = 16, SC_N = 17, SC_O = 18, SC_P = 19,
    SC_Q = 20, SC_R = 21, SC_S = 22, SC_T = 23, SC_U = 24, SC_V = 25, SC_W = 26, SC_X = 27,
    SC_Y = 28, SC_Z = 29,
    SC_1 = 30, SC_2 = 31, SC_3 = 32, SC_4 = 33, SC_5 = 34, SC_6 = 35, SC_7 = 36, SC_8 = 37, SC_9 = 38, SC_0 = 39,
    SC_RETURN = 40, SC_ESCAPE = 41, SC_BACKSPACE = 42, SC_TAB = 43, SC_SPACE = 44,
    SC_COMMA = 54, SC_PERIOD = 55, SC_SLASH = 56,
    SC_RIGHT = 79, SC_LEFT = 80, SC_DOWN = 81, SC_UP = 82,
    SC_LCTRL = 224, SC_LSHIFT = 225, SC_LALT = 226, SC_RCTRL = 228, SC_RSHIFT = 229, SC_RALT = 230
};

void controls_defaults(ControlConfig *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    /* P1 defaults: WASD + Z/X (alt Arrows/F/G/Space/Shift), C/Tab cycle, P/Esc pause */
    cfg->p[0].key[ACT_UP]    = SC_W;      cfg->p[0].alt_key[ACT_UP]    = SC_UP;
    cfg->p[0].key[ACT_DOWN]  = SC_S;      cfg->p[0].alt_key[ACT_DOWN]  = SC_DOWN;
    cfg->p[0].key[ACT_LEFT]  = SC_A;      cfg->p[0].alt_key[ACT_LEFT]  = SC_LEFT;
    cfg->p[0].key[ACT_RIGHT] = SC_D;      cfg->p[0].alt_key[ACT_RIGHT] = SC_RIGHT;
    cfg->p[0].key[ACT_FIRE]  = SC_Z;      cfg->p[0].alt_key[ACT_FIRE]  = SC_F;
    cfg->p[0].key[ACT_SUB]   = SC_X;      cfg->p[0].alt_key[ACT_SUB]   = SC_G;
    cfg->p[0].key[ACT_CYCLE] = SC_C;      cfg->p[0].alt_key[ACT_CYCLE] = SC_TAB;
    cfg->p[0].key[ACT_PAUSE] = SC_P;      cfg->p[0].alt_key[ACT_PAUSE] = SC_ESCAPE;

    /* P2 defaults: Arrows + ,/. (alt N/M), / cycle, P pause */
    cfg->p[1].key[ACT_UP]    = SC_UP;     cfg->p[1].alt_key[ACT_UP]    = 0;
    cfg->p[1].key[ACT_DOWN]  = SC_DOWN;   cfg->p[1].alt_key[ACT_DOWN]  = 0;
    cfg->p[1].key[ACT_LEFT]  = SC_LEFT;   cfg->p[1].alt_key[ACT_LEFT]  = 0;
    cfg->p[1].key[ACT_RIGHT] = SC_RIGHT;  cfg->p[1].alt_key[ACT_RIGHT] = 0;
    cfg->p[1].key[ACT_FIRE]  = SC_COMMA;  cfg->p[1].alt_key[ACT_FIRE]  = SC_N;
    cfg->p[1].key[ACT_SUB]   = SC_PERIOD; cfg->p[1].alt_key[ACT_SUB]   = SC_M;
    cfg->p[1].key[ACT_CYCLE] = SC_SLASH;  cfg->p[1].alt_key[ACT_CYCLE] = SC_RSHIFT;
    cfg->p[1].key[ACT_PAUSE] = SC_P;      cfg->p[1].alt_key[ACT_PAUSE] = SC_ESCAPE;

    /* Standard gamepad / arcade stick defaults for both P1 and P2 */
    for (int i = 0; i < 2; i++) {
        cfg->p[i].joy[ACT_UP]    = (JoyBind){ JOY_BIND_AXIS_NEG, 1, 0 };
        cfg->p[i].joy[ACT_DOWN]  = (JoyBind){ JOY_BIND_AXIS_POS, 1, 0 };
        cfg->p[i].joy[ACT_LEFT]  = (JoyBind){ JOY_BIND_AXIS_NEG, 0, 0 };
        cfg->p[i].joy[ACT_RIGHT] = (JoyBind){ JOY_BIND_AXIS_POS, 0, 0 };
        cfg->p[i].joy[ACT_FIRE]  = (JoyBind){ JOY_BIND_BUTTON,   0, 0 };
        cfg->p[i].joy[ACT_SUB]   = (JoyBind){ JOY_BIND_BUTTON,   1, 0 };
        cfg->p[i].joy[ACT_CYCLE] = (JoyBind){ JOY_BIND_BUTTON,   2, 0 };
        cfg->p[i].joy[ACT_PAUSE] = (JoyBind){ JOY_BIND_BUTTON,   7, 0 };
    }
}

const char *controls_scancode_name(int sc) {
    static char numbuf[16];
    if (sc >= SC_A && sc <= SC_Z) {
        static const char *letters[26] = {
            "A","B","C","D","E","F","G","H","I","J","K","L","M",
            "N","O","P","Q","R","S","T","U","V","W","X","Y","Z"
        };
        return letters[sc - SC_A];
    }
    if (sc >= SC_1 && sc <= SC_9) {
        static const char *digs[9] = { "1","2","3","4","5","6","7","8","9" };
        return digs[sc - SC_1];
    }
    switch (sc) {
    case 0:            return "---";
    case SC_0:         return "0";
    case SC_RETURN:    return "ENTER";
    case SC_ESCAPE:    return "ESC";
    case SC_BACKSPACE: return "BKSP";
    case SC_TAB:       return "TAB";
    case SC_SPACE:     return "SPACE";
    case SC_COMMA:     return ",";
    case SC_PERIOD:    return ".";
    case SC_SLASH:     return "/";
    case SC_RIGHT:     return "RIGHT";
    case SC_LEFT:      return "LEFT";
    case SC_DOWN:      return "DOWN";
    case SC_UP:        return "UP";
    case SC_LCTRL:     return "LCTRL";
    case SC_LSHIFT:    return "LSHIFT";
    case SC_LALT:      return "LALT";
    case SC_RCTRL:     return "RCTRL";
    case SC_RSHIFT:    return "RSHIFT";
    case SC_RALT:      return "RALT";
    default:
        snprintf(numbuf, sizeof(numbuf), "KEY%d", sc);
        return numbuf;
    }
}

void controls_format_joy(const JoyBind *jb, char *buf, size_t sz) {
    if (!jb || jb->kind == JOY_BIND_NONE) { snprintf(buf, sz, "NONE"); return; }
    switch (jb->kind) {
    case JOY_BIND_BUTTON:   snprintf(buf, sz, "BTN %d", jb->index); break;
    case JOY_BIND_AXIS_NEG: snprintf(buf, sz, "AXIS%d-", jb->index); break;
    case JOY_BIND_AXIS_POS: snprintf(buf, sz, "AXIS%d+", jb->index); break;
    case JOY_BIND_HAT:
        if (jb->value == 1) snprintf(buf, sz, "HAT%d UP", jb->index);
        else if (jb->value == 4) snprintf(buf, sz, "HAT%d DN", jb->index);
        else if (jb->value == 8) snprintf(buf, sz, "HAT%d LT", jb->index);
        else if (jb->value == 2) snprintf(buf, sz, "HAT%d RT", jb->index);
        else snprintf(buf, sz, "HAT%d:%d", jb->index, jb->value);
        break;
    default: snprintf(buf, sz, "NONE"); break;
    }
}

bool controls_save(const ControlConfig *cfg) {
    char path[512];
    if (!controls_path(path, sizeof(path), true)) return false;
    int fd = open_regular(path, O_WRONLY | O_CREAT, 0600);
    if (fd < 0) return false;
    if (ftruncate(fd, 0) != 0) { close(fd); return false; }
    FILE *f = fdopen(fd, "w");
    if (!f) { close(fd); return false; }
    for (int pi = 0; pi < 2; pi++) {
        for (int a = 0; a < ACT_COUNT; a++) {
            const JoyBind *jb = &cfg->p[pi].joy[a];
            fprintf(f, "p%d_a%d=%d %d %d %d %d\n", pi, a,
                    cfg->p[pi].key[a], cfg->p[pi].alt_key[a],
                    jb->kind, jb->index, jb->value);
        }
    }
    fclose(f);
    return true;
}

bool controls_load(ControlConfig *cfg) {
    controls_defaults(cfg);
    char path[512];
    if (!controls_path(path, sizeof(path), false)) return false;
    int fd = open_regular(path, O_RDONLY, 0);
    if (fd < 0) return false;
    FILE *f = fdopen(fd, "r");
    if (!f) { close(fd); return false; }
    char line[128];
    int lines = 0;
    while (lines < 64 && fgets(line, sizeof(line), f)) {
        lines++;
        if (!strchr(line, '\n') && !feof(f)) {
            int ch;
            while ((ch = fgetc(f)) != EOF && ch != '\n') { }
            continue;
        }
        int pi = -1, a = -1, k = 0, ak = 0, jk = 0, ji = 0, jv = 0, consumed = 0;
        if (sscanf(line, "p%d_a%d=%d %d %d %d %d%n", &pi, &a, &k, &ak, &jk, &ji, &jv, &consumed) == 7) {
            bool trail_ok = true;
            for (const char *tp = line + consumed; *tp; tp++) {
                if (*tp != ' ' && *tp != '\t' && *tp != '\r' && *tp != '\n') { trail_ok = false; break; }
            }
            if (!trail_ok) continue;
            if (pi >= 0 && pi < 2 && a >= 0 && a < ACT_COUNT) {
                if (k >= 0 && k < 512) cfg->p[pi].key[a] = k;
                if (ak >= 0 && ak < 512) cfg->p[pi].alt_key[a] = ak;
                if (jk >= JOY_BIND_NONE && jk <= JOY_BIND_HAT && ji >= 0 && ji < 64 && jv >= 0 && jv < 32) {
                    cfg->p[pi].joy[a].kind = jk;
                    cfg->p[pi].joy[a].index = ji;
                    cfg->p[pi].joy[a].value = jv;
                }
            }
        }
    }
    fclose(f);
    return true;
}

void scores_commit(GameState *gs) {
    int total = game_total_score(gs);
    bool changed = false;
    if (gs->run_cheated) {
        if (total > gs->cheat_high) { gs->cheat_high = total; changed = true; }
    } else {
        if (total > gs->high_score) { gs->high_score = total; gs->new_high = true; changed = true; }
    }
    if (changed) scores_save(gs);
}

/* ---------------------------- helpers ------------------------------ */
static void banner(GameState *gs, const char *text, int frames) {
    snprintf(gs->banner, sizeof(gs->banner), "%s", text);
    gs->banner_t = frames;
}

static void popup(GameState *gs, float x, float y, const char *text) {
    snprintf(gs->popup, sizeof(gs->popup), "%s", text);
    gs->popup_x = x;
    gs->popup_y = y;
    gs->popup_t = 60;
}

void game_add_score(GameState *gs, int player, int pts) {
    if (pts <= 0) return;
    Player *p = &gs->players[clampi(player, 0, 1)];
    int before = p->score;
    p->score = clampi(p->score + pts, 0, 99999999);
    /* extra life every 50,000 per player */
    if (before / 50000 != p->score / 50000 && p->active) {
        p->lives++;
        popup(gs, p->x, p->y + 1.5f, "1UP");
    }
    int total = game_total_score(gs);
    if (!gs->run_cheated && total > gs->high_score) gs->new_high = true;
}

static void burst(GameState *gs, float x, float y, int n, float speed, float cr, float cg, float cb, float size) {
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < MAX_PARTS; k++) {
            Particle *pt = &gs->parts[k];
            if (pt->active) continue;
            float a = gl_randf(gs) * 6.2831853f;
            float s = speed * (0.3f + 0.7f * gl_randf(gs));
            pt->active = true;
            pt->x = x; pt->y = y; pt->z = 0.6f;
            pt->vx = cosf(a) * s;
            pt->vy = sinf(a) * s;
            pt->vz = 0.05f + 0.12f * gl_randf(gs);
            pt->max_life = 18 + (int)(gl_randf(gs) * 22.0f);
            pt->life = pt->max_life;
            pt->size = size * (0.6f + 0.8f * gl_randf(gs));
            pt->cr = cr; pt->cg = cg; pt->cb = cb;
            break;
        }
    }
}

static PShot *alloc_shot(GameState *gs) {
    for (int i = 0; i < MAX_PSHOTS; i++) if (!gs->shots[i].active) return &gs->shots[i];
    return NULL;
}

static EBul *alloc_ebul(GameState *gs) {
    for (int i = 0; i < MAX_EBUL; i++) if (!gs->ebul[i].active) return &gs->ebul[i];
    return NULL;
}

static Item *alloc_item(GameState *gs) {
    for (int i = 0; i < MAX_ITEMS; i++) if (!gs->items[i].active) return &gs->items[i];
    return NULL;
}

static void drop_item(GameState *gs, int kind, float x, float y, int num) {
    Item *it = alloc_item(gs);
    if (!it) return;
    memset(it, 0, sizeof(*it));
    it->active = true;
    it->kind = kind;
    it->x = x;
    it->y = y;
    it->vy = -0.045f;
    it->num = num;
}

static EBul *enemy_bullet_ex(GameState *gs, float x, float y, float tx, float ty, float speed, int style, int color, int kind, float r_override) {
    EBul *b = alloc_ebul(gs);
    if (!b) return NULL;
    memset(b, 0, sizeof(*b));
    float dx = tx - x, dy = ty - y;
    float l = sqrtf(dx * dx + dy * dy);
    if (l < 0.001f) { dx = 0.0f; dy = -1.0f; l = 1.0f; }
    const DiffSpec *d = &DIFF_SPECS[clampi(gs->difficulty, 0, NDIFF - 1)];
    float alc = (float)game_alc99(gs) / 99.0f;
    float sp = speed * d->bullet_speed * (0.85f + 0.45f * alc);
    b->active = true;
    b->x = x; b->y = y;
    b->vx = dx / l * sp;
    b->vy = dy / l * sp;
    b->r = (r_override > 0.0f) ? r_override : ((style == 1) ? 0.22f : 0.30f);
    b->style = style;
    b->color = color;
    b->kind = kind;
    b->hp = (kind == 1) ? 1 : 0;
    b->t = 0;
    return b;
}

static void enemy_bullet(GameState *gs, float x, float y, float tx, float ty, float speed, int style, int color) {
    (void)enemy_bullet_ex(gs, x, y, tx, ty, speed, style, color, 0, 0.0f);
}

bool enemy_on_screen(const Enemy *e) {
    return e && e->active && e->y <= ENEMY_VIS_TOP && e->y >= CAM_VIS_BOT;
}

static int nearest_player(const GameState *gs, float x, float y) {
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < 2; i++) {
        const Player *p = &gs->players[i];
        if (!p->active || !p->alive) continue;
        float dx = p->x - x, dy = p->y - y;
        float d = dx * dx + dy * dy;
        if (d < bd) { bd = d; best = i; }
    }
    return best;
}

static int nearest_target(const GameState *gs, float x, float y, float *tx, float *ty) {
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &gs->enemies[i];
        if (!enemy_on_screen(e)) continue;
        float dx = e->x - x, dy = e->y - y;
        float d = dx * dx + dy * dy;
        if (d < bd) { bd = d; best = i; *tx = e->x; *ty = e->y; }
    }
    if (gs->boss.active) {
        for (int c = 0; c < MAX_CORES; c++) {
            const Core *co = &gs->boss.cores[c];
            if (!co->active || co->y > CAM_VIS_TOP) continue;
            float dx = co->x - x, dy = co->y - y;
            float d = dx * dx + dy * dy;
            if (d < bd) { bd = d; best = 1000 + c; *tx = co->x; *ty = co->y; }
        }
        for (int t = 0; t < MAX_BTUR; t++) {
            const BTurret *bt = &gs->boss.turrets[t];
            if (!bt->active || bt->y > CAM_VIS_TOP) continue;
            float dx = bt->x - x, dy = bt->y - y;
            float d = dx * dx + dy * dy;
            if (d < bd) { bd = d; best = 2000 + t; *tx = bt->x; *ty = bt->y; }
        }
    }
    return best;
}

/* ---------------------------- players ------------------------------ */
static void apply_max_power(GameState *gs, Player *p) {
    if (!gs->cheats.max_power) return;
    p->main_level = 6;
    p->main_power = 5;
    /* keep the player's chosen weapon (weapon 0 stays weapon 0) */
    p->sub_level = SUB_MAX_LEVEL[clampi(p->sub, 0, 7)];
    if (p->sub == 7) p->sub_ammo = 3;
    if (p->sub == 3) p->sub_ammo = 40;
    if (p->sub == 1) p->sub_ammo = 60;
}

static void reset_player_loadout(GameState *gs, Player *p, int ship) {
    p->ship = clampi(ship, 0, NSHIPS - 1);
    p->main_level = 0;
    p->main_power = 0;
    p->chips = 0;
    p->chip_route_ok = true;
    p->sub = 0;
    p->sub_level = 0;
    p->sub_ammo = 0;
    p->sub_timer = 0;
    p->sub_cool = 0;
    p->main_cool = 0;
    p->shield = SHIP_SPECS[p->ship].shield;
    p->shield_regen = 0;
    p->rapid_level = 0;
    p->weapon_energy = 100.0f;
    p->weapon_overheat = false;
    p->sub_firing_tick = false;
    apply_max_power(gs, p);
}

static void place_player(GameState *gs, int i) {
    Player *p = &gs->players[i];
    p->alive = true;
    p->x = gs->two_player ? ((i == 0) ? -3.5f : 3.5f) : 0.0f;
    p->y = -10.5f;
    p->vx = p->vy = 0.0f;
    p->dirx = 0;
    p->diry = 1;
    p->invuln = 150;
    p->respawn_t = 0;
    p->bank = 0.0f;
    if (SHIP_SPECS[p->ship].shield) p->shield = 1;
    p->weapon_energy = 100.0f;
    p->weapon_overheat = false;
    p->sub_firing_tick = false;
    apply_max_power(gs, p);
}

void game_init(GameState *gs, uint32_t seed) {
    int hs = gs->high_score, ch = gs->cheat_high;
    NetRole nr = gs->net_role;
    memset(gs, 0, sizeof(*gs));
    gs->high_score = hs;
    gs->cheat_high = ch;
    gs->net_role = nr;
    controls_defaults(&gs->controls);
    gs->rng = seed ? seed : 0xC0FFEEu;
    gs->mode = MODE_TITLE;
    gs->difficulty = DIFF_HUMAN;
    gs->ship_sel[0] = SHIP_VALKYRIE;
    gs->ship_sel[1] = SHIP_DART;
    gs->cheats.stage_select = 1;
    gs->stage = 1;
}

static void clear_field(GameState *gs) {
    memset(gs->enemies, 0, sizeof(gs->enemies));
    memset(gs->hazards, 0, sizeof(gs->hazards));
    memset(gs->shots, 0, sizeof(gs->shots));
    memset(gs->ebul, 0, sizeof(gs->ebul));
    memset(gs->items, 0, sizeof(gs->items));
    memset(&gs->boss, 0, sizeof(gs->boss));
}

void game_begin_stage(GameState *gs, int stage) {
    gs->stage = clampi(stage, 1, NSTAGES);
    gs->stage_t = 0;
    gs->stage_len = 60 * (46 + 5 * gs->stage);
    gs->spawn_t = 80;
    gs->hazard_t = 150;
    gs->distro_t = 60 * 8;
    gs->kills_since_box = 0;
    gs->alc.script = alc_clamp(gs->alc.script + 3 * (gs->stage - 1));
    clear_field(gs);
    gs->mode = MODE_PLAY;
    char b[48];
    snprintf(b, sizeof(b), "STAGE %d  %s", gs->stage, STAGE_SPECS[gs->stage - 1].name);
    banner(gs, b, 150);
}

void game_start(GameState *gs, bool two_player) {
    const DiffSpec *d = &DIFF_SPECS[clampi(gs->difficulty, 0, NDIFF - 1)];
    gs->two_player = two_player ? 1 : 0;
    memset(&gs->alc, 0, sizeof(gs->alc));
    memset(gs->parts, 0, sizeof(gs->parts));
    gs->run_cheated = cheats_active(&gs->cheats);
    gs->new_high = false;
    gs->continues = 0;
    gs->scroll = 0.0f;
    gs->shake = 0.0f;
    for (int i = 0; i < 2; i++) {
        Player *p = &gs->players[i];
        memset(p, 0, sizeof(*p));
        p->active = (i == 0) || gs->two_player;
        reset_player_loadout(gs, p, gs->ship_sel[i]);
        p->lives = d->lives;
        p->credits = d->credits;
        place_player(gs, i);
        if (!p->active) p->alive = false;
    }
    if (gs->net_role == NET_HOST || gs->net_role == NET_BRIDGE) {
        gs->players[1].is_remote = gs->net_connected;
        gs->players[1].is_ai = !gs->net_connected;
    }
    game_begin_stage(gs, gs->cheats.stage_select);
}

/* ---------------------------- weapons ------------------------------ */
static void add_pshot(GameState *gs, int owner, int kind, float x, float y, float vx, float vy,
                      float r, int dmg, int life, int pierce, float cr, float cg, float cb) {
    PShot *s = alloc_shot(gs);
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->active = true;
    s->owner = owner;
    s->kind = kind;
    s->x = x; s->y = y;
    s->vx = vx; s->vy = vy;
    s->r = r;
    s->dmg = dmg;
    s->life = life;
    s->pierce = pierce;
    s->target = -1;
    s->cr = cr; s->cg = cg; s->cb = cb;
    if (owner >= 0 && owner < 2) {
        const Player *op = &gs->players[owner];
        s->lv = (kind == 0) ? (gs->cheats.max_power ? 6 : op->main_level) : op->sub_level;
    }
}

void game_fire_main(GameState *gs, int pi) {
    Player *p = &gs->players[pi];
    if (!p->active || !p->alive || p->main_cool > 0) return;
    int lvl = gs->cheats.max_power ? 6 : p->main_level;
    float sp = 0.62f;
    float cr = 0.55f, cg = 0.95f, cb = 1.0f;
    if (pi == 1) { cr = 1.0f; cg = 0.75f; cb = 0.30f; }
    int shots_n = 0;
    switch (p->ship) {
    case SHIP_DART: {
        /* focused twin-needle */
        int pairs = 1 + (lvl >= 2 ? 1 : 0) + (lvl >= 5 ? 1 : 0);
        float gap = 0.22f;
        for (int k = 0; k < pairs; k++) {
            float off = gap + 0.10f * (float)k;
            add_pshot(gs, pi, 0, p->x - off, p->y + 0.9f - 0.3f * (float)k, 0.0f, sp * 1.15f, 0.22f, 1, 90, 0, cr, cg, cb);
            add_pshot(gs, pi, 0, p->x + off, p->y + 0.9f - 0.3f * (float)k, 0.0f, sp * 1.15f, 0.22f, 1, 90, 0, cr, cg, cb);
            shots_n += 2;
        }
        if (lvl >= 6) {
            add_pshot(gs, pi, 0, p->x, p->y + 1.1f, 0.0f, sp * 1.2f, 0.3f, 2, 90, 1, 1.0f, 1.0f, 1.0f);
        }
        p->main_cool = 5;
        break;
    }
    case SHIP_BASTION: {
        /* wide triple spread */
        int tiers = 1 + (lvl >= 3 ? 1 : 0);
        for (int t = 0; t < tiers; t++) {
            float spread = 0.16f + 0.05f * (float)lvl + 0.06f * (float)t;
            add_pshot(gs, pi, 0, p->x, p->y + 1.0f, 0.0f, sp, 0.34f, 1, 90, 0, cr, cg, cb);
            add_pshot(gs, pi, 0, p->x - 0.7f, p->y + 0.7f, -spread * sp, sp, 0.30f, 1, 90, 0, cr, cg, cb);
            add_pshot(gs, pi, 0, p->x + 0.7f, p->y + 0.7f, spread * sp, sp, 0.30f, 1, 90, 0, cr, cg, cb);
            shots_n += 3;
            if (lvl >= 6) {
                add_pshot(gs, pi, 0, p->x - 1.1f, p->y + 0.5f, -2.2f * spread * sp, sp * 0.95f, 0.30f, 1, 90, 0, cr, cg, cb);
                add_pshot(gs, pi, 0, p->x + 1.1f, p->y + 0.5f, 2.2f * spread * sp, sp * 0.95f, 0.30f, 1, 90, 0, cr, cg, cb);
            }
        }
        p->main_cool = 9;
        break;
    }
    default: {
        /* twin pulse: 1/1/2/2/3/3 columns by level */
        static const int cols[7] = { 1, 1, 2, 2, 3, 3, 3 };
        int n = cols[clampi(lvl, 0, 6)];
        float offs[3] = { 0.0f, 0.0f, 0.0f };
        if (n == 2) { offs[0] = -0.45f; offs[1] = 0.45f; }
        if (n == 3) { offs[0] = -0.75f; offs[1] = 0.0f; offs[2] = 0.75f; }
        if (lvl >= 6) { offs[0] = -1.1f; offs[2] = 1.1f; }
        for (int k = 0; k < n; k++) {
            add_pshot(gs, pi, 0, p->x + offs[k], p->y + 1.0f, 0.0f, sp, (lvl >= 6) ? 0.42f : 0.28f, 1, 90, (lvl >= 6) ? 1 : 0, cr, cg, cb);
            shots_n++;
        }
        p->main_cool = (lvl & 1) ? 6 : 8;
        break;
    }
    }
    (void)shots_n;
    static const int rapid_div[6] = { 1, 1, 1, 1, 1, 1 };
    (void)rapid_div;
    if (p->rapid_level > 0) p->main_cool = p->main_cool * 3 / (3 + p->rapid_level);
    if (p->main_cool < 3) p->main_cool = 3;
    p->fire_anim = 4;
    alc_shot(&gs->alc, true);
    audio_play(SND_SHOT);
}

static void revert_sub(GameState *gs, Player *p) {
    (void)gs;
    if (p->sub == 0) return;
    p->sub = 0;
    p->sub_level = 0;
    p->sub_ammo = 0;
    p->sub_timer = 0;
}

static void sub_stock(Player *p) {
    int lv = p->sub_level;
    switch (p->sub) {
    case 1: p->sub_ammo = 40 + 10 * lv; break;
    case 2: p->sub_timer = 60 * (12 + 3 * lv); break;
    case 3: p->sub_ammo = 16 + 4 * lv; break;
    case 6: p->sub_ammo = 6 + 2 * lv; break;
    case 7: p->sub_ammo = 2 + lv / 2; break;
    default: break;
    }
}

void game_cycle_weapon(GameState *gs, int pi, int dir) {
    if (!gs->cheats.max_power) return;
    if (pi < 0 || pi >= 2) return;
    Player *p = &gs->players[pi];
    if (!p->active || !p->alive) return;
    int step = dir >= 0 ? 1 : -1;
    p->sub = (p->sub + step + 8) % 8;
    p->sub_level = SUB_MAX_LEVEL[p->sub];
    p->beam_t = 0;
    sub_stock(p);
    apply_max_power(gs, p);
    char t[32];
    snprintf(t, sizeof(t), "W%d %s", p->sub, SUB_NAMES[p->sub]);
    popup(gs, p->x, p->y + 1.6f, t);
    audio_play(SND_MENU);
}

void game_collect_weapon(GameState *gs, int pi, int n) {
    Player *p = &gs->players[pi];
    n = clampi(n, 0, 7);
    if (gs->cheats.max_power) {
        /* MAX POWER lock: pickups do not swap you out of your chosen weapon */
        p->sub_level = SUB_MAX_LEVEL[clampi(p->sub, 0, 7)];
        sub_stock(p);
        apply_max_power(gs, p);
        game_add_score(gs, pi, 500);
        p->invuln = p->invuln < 90 ? 90 : p->invuln;
        char t[32];
        snprintf(t, sizeof(t), "LOCK W%d", p->sub);
        popup(gs, p->x, p->y + 1.6f, t);
        audio_play(SND_PICKUP);
        return;
    }
    bool same = (n == p->sub);
    if (n != 0) p->chip_route_ok = false;
    if (same) {
        p->sub_level = clampi(p->sub_level + 1, 0, SUB_MAX_LEVEL[n]);
        alc_took_weapon(&gs->alc, false);
    } else {
        p->sub = n;
        p->sub_level = 0;
        alc_took_weapon(&gs->alc, true);
    }
    sub_stock(p);
    p->invuln = p->invuln < 120 ? 120 : p->invuln;
    char t[32];
    snprintf(t, sizeof(t), "W%d %s", n, SUB_NAMES[n]);
    popup(gs, p->x, p->y + 1.6f, t);
    audio_play(SND_PICKUP);
    /* ALC-reactive ambush: spawns cleanly above visible top */
    int count = 2 + game_alc99(gs) / 25;
    for (int i = 0; i < count; i++) {
        float x = -FIELD_X + 2.0f * FIELD_X * (float)(i + 1) / (float)(count + 1);
        static const int amb[4] = { EK_SIG, EK_DUSTER, EK_UMBER, EK_FORMATION };
        game_spawn_enemy(gs, amb[gl_rand(gs) % 4u], x, SPAWN_Y + (float)i * 1.4f);
    }
}

void game_collect_chip(GameState *gs, int pi) {
    Player *p = &gs->players[pi];
    p->chips++;
    game_add_score(gs, pi, 170);
    p->invuln = p->invuln < 45 ? 45 : p->invuln;
    if (p->main_power < 5) {
        p->main_power++;
        p->main_level = p->main_power;
        popup(gs, p->x, p->y + 1.6f, "POWER UP");
    } else if (p->main_level < 6 && p->chip_route_ok && p->sub == 0 && p->chips >= 18) {
        p->main_level = 6;
        popup(gs, p->x, p->y + 1.6f, "SUPER!");
    } else {
        popup(gs, p->x, p->y + 1.6f, "CHIP");
    }
    /* blue chips also raise the sub-weapon tier */
    if (p->sub != 0 && p->sub_level < SUB_MAX_LEVEL[p->sub]) {
        p->sub_level++;
        sub_stock(p);
    }
    audio_play(SND_PICKUP);
}

void game_screen_clear(GameState *gs, int owner, bool damage_boss) {
    for (int i = 0; i < MAX_EBUL; i++) {
        if (gs->ebul[i].active) {
            burst(gs, gs->ebul[i].x, gs->ebul[i].y, 1, 0.1f, 1.0f, 1.0f, 0.8f, 0.2f);
            gs->ebul[i].active = false;
        }
    }
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &gs->enemies[i];
        if (!e->active) continue;
        if (e->kind == EK_DISTRO) continue;
        game_hurt_enemy(gs, i, 14, owner);
    }
    if (damage_boss && gs->boss.active) {
        for (int c = 0; c < MAX_CORES; c++) {
            Core *co = &gs->boss.cores[c];
            if (co->active) { co->hp -= 12; co->flash = 6; co->last_hit = owner; }
        }
        for (int c = 0; c < MAX_BTUR; c++) {
            BTurret *bt = &gs->boss.turrets[c];
            if (bt->active) { bt->hp -= 14; bt->flash = 6; bt->last_hit = owner; }
        }
    }
    gs->shake = 0.6f;
}

/* Beam weapons (1 turbo laser, 4 bending plasma) stay lit while the sub
 * button keeps refreshing them. */
#define BEAM_HOLD 8

static void refresh_beam(GameState *gs, Player *p, int kind) {
    p->beam_t = BEAM_HOLD;
    p->beam_kind = kind;
    (void)gs;
}

bool game_fire_sub(GameState *gs, int pi) {
    Player *p = &gs->players[pi];
    if (!p->active || !p->alive || p->sub_cool > 0) return false;
    if (p->sub != 2 && p->weapon_overheat) return false;
    int w = p->sub;
    int lv = p->sub_level;
    float mul = SHIP_SPECS[p->ship].sub_cool_mul;
    int cool = 10;
    float energy_cost = 10.0f;
    switch (w) {
    case 0: {
        /* ALL-DIR VULCAN: full 8-way spread plus a strong forward burst */
        int shots_dir = 1 + (lv >= 2 ? 1 : 0);
        for (int k = 0; k < 8; k++) {
            float a = 1.5707963f + 6.2831853f * (float)k / 8.0f;
            for (int q = 0; q < shots_dir; q++) {
                float aa = a + (q ? 0.12f : 0.0f);
                add_pshot(gs, pi, 1, p->x, p->y + 0.3f, cosf(aa) * 0.55f, sinf(aa) * 0.55f, 0.32f,
                          2 + lv / 2, 80, lv >= 4 ? 1 : 0, 1.0f, 0.85f, 0.25f);
            }
        }
        int fwd = 2 + (lv >= 1 ? 1 : 0) + (lv >= 3 ? 1 : 0);
        for (int k = 0; k < fwd; k++) {
            float off = ((float)k - (float)(fwd - 1) * 0.5f) * 0.38f;
            add_pshot(gs, pi, 1, p->x + off, p->y + 1.0f, off * 0.06f, 0.72f, 0.36f, 3 + lv / 2, 80,
                      lv >= 3 ? 1 : 0, 1.0f, 0.95f, 0.55f);
        }
        energy_cost = 11.0f;
        cool = 12;
        break;
    }
    case 1: {
        /* TURBO LASER: continuous beam while held (drained per-frame in update_beams) */
        if (p->sub_ammo <= 0) { revert_sub(gs, p); return false; }
        refresh_beam(gs, p, 1);
        energy_cost = 0.0f;
        cool = 4;
        break;
    }
    case 2:
        return false; /* passive orbital shield */
    case 3: {
        /* HOMING MISSILES: rapid tracking micro-missiles */
        if (p->sub_ammo <= 0) { revert_sub(gs, p); return false; }
        p->sub_ammo--;
        int n = 2 + lv / 2 + (lv >= 4 ? 1 : 0);
        for (int k = 0; k < n; k++) {
            float side = (k % 2 == 0) ? -1.0f : 1.0f;
            add_pshot(gs, pi, 9, p->x + side * 0.6f, p->y + 0.2f, side * 0.30f, 0.30f, 0.28f, 3 + lv / 3, 170, 0,
                      1.0f, 0.55f, 0.2f);
            PShot *s = NULL;
            for (int j = MAX_PSHOTS - 1; j >= 0; j--) if (gs->shots[j].active && gs->shots[j].kind == 9 && gs->shots[j].owner == pi) { s = &gs->shots[j]; break; }
            if (s) s->ang = (side < 0) ? 2.2f : 0.95f;
        }
        energy_cost = 13.0f;
        cool = 11;
        break;
    }
    case 4: {
        /* BENDING PLASMA: homing purple lightning that latches onto targets (drained per-frame in update_beams) */
        refresh_beam(gs, p, 4);
        energy_cost = 0.0f;
        cool = 4;
        break;
    }
    case 5: {
        /* TWIN FLANK + FORWARD: angled flank cannons plus forward side-pod streams */
        int pierce = lv >= 3 ? 1 : 0;
        int dmg = 2 + lv / 2;
        add_pshot(gs, pi, 6, p->x - 0.9f, p->y + 0.2f, -0.42f, 0.22f, 0.3f, dmg, 70, pierce, 0.4f, 0.8f, 1.0f);
        add_pshot(gs, pi, 6, p->x + 0.9f, p->y + 0.2f, 0.42f, 0.22f, 0.3f, dmg, 70, pierce, 0.4f, 0.8f, 1.0f);
        if (lv >= 2) {
            add_pshot(gs, pi, 6, p->x - 0.5f, p->y - 0.6f, -0.15f, -0.5f, 0.3f, dmg, 70, 0, 0.4f, 0.8f, 1.0f);
            add_pshot(gs, pi, 6, p->x + 0.5f, p->y - 0.6f, 0.15f, -0.5f, 0.3f, dmg, 70, 0, 0.4f, 0.8f, 1.0f);
        }
        /* forward streams from the side pods */
        add_pshot(gs, pi, 6, p->x - 0.75f, p->y + 0.8f, 0.0f, 0.66f, 0.3f, dmg + 1, 80, pierce, 0.55f, 0.95f, 1.0f);
        add_pshot(gs, pi, 6, p->x + 0.75f, p->y + 0.8f, 0.0f, 0.66f, 0.3f, dmg + 1, 80, pierce, 0.55f, 0.95f, 1.0f);
        if (lv >= 4) {
            add_pshot(gs, pi, 6, p->x - 1.2f, p->y + 0.6f, 0.0f, 0.62f, 0.28f, dmg, 80, 1, 0.55f, 0.95f, 1.0f);
            add_pshot(gs, pi, 6, p->x + 1.2f, p->y + 0.6f, 0.0f, 0.62f, 0.28f, dmg, 80, 1, 0.55f, 0.95f, 1.0f);
        }
        energy_cost = 9.0f;
        cool = 8;
        break;
    }
    case 6: {
        if (p->sub_ammo <= 0) { revert_sub(gs, p); return false; }
        p->sub_ammo--;
        add_pshot(gs, pi, 7, p->x, p->y + 1.0f, 0.0f, 0.30f, 0.9f + 0.25f * (float)lv, 3 + lv / 2, 130, 99,
                  0.45f, 0.9f, 1.0f);
        energy_cost = 18.0f;
        cool = 22;
        break;
    }
    case 7: {
        if (p->sub_ammo <= 0) { revert_sub(gs, p); return false; }
        p->sub_ammo--;
        game_screen_clear(gs, pi, true);
        /* expanding shockwave ring (visual) */
        add_pshot(gs, pi, 8, p->x, p->y, 0.0f, 0.0f, 0.6f, 0, 36, 99, 1.0f, 0.9f, 0.5f);
        game_add_score(gs, pi, 500);
        burst(gs, p->x, p->y, 60, 0.5f, 1.0f, 0.9f, 0.5f, 0.5f);
        audio_play(SND_NOVA);
        energy_cost = 38.0f;
        cool = 40;
        break;
    }
    default:
        return false;
    }
    p->sub_firing_tick = true;
    p->weapon_energy -= energy_cost;
    if (p->weapon_energy <= 0.0f) {
        p->weapon_energy = 0.0f;
        p->weapon_overheat = true;
        p->beam_t = 0;
    }
    p->sub_cool = (int)((float)cool * mul);
    if (p->sub_cool < 2) p->sub_cool = 2;
    if (w != 7) audio_play(SND_SUB);
    return true;
}

/* ---------------------------- spawning ----------------------------- */
int game_spawn_enemy(GameState *gs, int kind, float x, float y) {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &gs->enemies[i];
        if (e->active) continue;
        memset(e, 0, sizeof(*e));
        e->active = true;
        e->kind = kind;
        e->x = x;
        e->y = y;
        e->ox = x;
        float hpm = DIFF_SPECS[clampi(gs->difficulty, 0, NDIFF - 1)].hp_mul;
        int hp = ENEMY_HP[clampi(kind, 0, EK_BOX)];
        if (kind == EK_GIZA || kind == EK_CARLA || kind == EK_TURRET || kind == EK_BOX) hp = (int)ceilf((float)hp * hpm);
        e->hp = hp;
        e->max_hp = hp;
        e->score = ENEMY_SCORE[clampi(kind, 0, EK_BOX)];
        e->r = 0.7f;
        e->ground = (kind == EK_TURRET || kind == EK_DISTRO);
        e->fire_t = 40 + (int)(gl_rand(gs) % 60u);
        switch (kind) {
        case EK_DUSTER: e->vy = -0.16f; e->r = 0.6f; break;
        case EK_SIG: e->vy = -0.13f; e->r = 0.6f; break;
        case EK_UMBER: e->vy = -0.10f; e->r = 0.75f; break;
        case EK_FORMATION: e->vy = -0.15f; e->r = 0.55f; break;
        case EK_SPINNER: e->vy = -0.09f; e->r = 0.7f; break;
        case EK_LOGA: e->vy = -0.07f; e->r = 0.7f; break;
        case EK_CARLA: e->vy = -0.05f; e->r = 0.95f; break;
        case EK_GIZA: e->vy = -0.035f; e->r = 1.4f; break;
        case EK_SART: e->vy = -0.20f; e->r = 0.7f; break;
        case EK_TURRET: e->vy = -0.035f; e->r = 0.8f; e->z = 0.0f; break;
        case EK_DISTRO: e->vy = -0.035f; e->r = 0.9f; e->num = gs->capsule_cycle; break;
        case EK_BOX: e->vy = -0.05f; e->r = 0.8f; e->num = (int)(gl_rand(gs) % 3u); break;
        default: break;
        }
        alc_spawn(&gs->alc);
        return i;
    }
    return -1;
}

static int pick_kind(GameState *gs) {
    int alc = game_alc99(gs);
    unsigned r = gl_rand(gs) % 100u;
    if (alc > 70 && r < 8) return EK_GIZA;
    if (alc > 45 && r < 18) return EK_CARLA;
    if (r < 30) return EK_DUSTER;
    if (r < 50) return EK_SIG;
    if (r < 64) return EK_UMBER;
    if (r < 78) return EK_FORMATION;
    if (r < 86) return EK_SPINNER;
    if (r < 92) return EK_LOGA;
    if (r < 97) return EK_SART;
    return EK_CARLA;
}

int game_spawn_hazard(GameState *gs, int style, float x, float y, float hw, float hh) {
    for (int i = 0; i < MAX_HAZARDS; i++) {
        Hazard *h = &gs->hazards[i];
        if (h->active) continue;
        memset(h, 0, sizeof(*h));
        h->active = true;
        h->style = style;
        h->x = gl_clampf(x, -FIELD_X + hw + 0.4f, FIELD_X - hw - 0.4f);
        h->y = y;
        h->vy = -0.062f - 0.004f * (float)(gs->stage - 1);
        h->hw = hw;
        h->hh = hh;
        h->rot = gl_randf(gs) * 360.0f;
        return i;
    }
    return -1;
}

static void spawn_hazard_wave(GameState *gs) {
    int st = clampi(gs->stage, 1, NSTAGES) - 1;
    int style = (STAGE_SPECS[st].style == 3) ? 1 : ((gl_rand(gs) & 1u) ? 0 : 2);
    float hw = (style == 1) ? (1.15f + gl_randf(gs) * 0.55f) : (1.35f + gl_randf(gs) * 0.75f);
    float hh = (style == 1) ? hw : (1.15f + gl_randf(gs) * 0.65f);
    float y = SPAWN_Y + 1.5f;
    /* Try up to 6 candidate X positions to guarantee fair navigation lanes */
    for (int tries = 0; tries < 6; tries++) {
        float x = -FIELD_X + hw + 1.2f + gl_randf(gs) * (2.0f * (FIELD_X - hw - 1.2f));
        bool clear = true;
        for (int i = 0; i < MAX_HAZARDS; i++) {
            const Hazard *o = &gs->hazards[i];
            if (!o->active) continue;
            if (fabsf(o->y - y) < 7.0f) {
                float gap = fabsf(o->x - x) - (o->hw + hw);
                if (gap < 4.6f) { clear = false; break; }
            }
        }
        if (clear) {
            game_spawn_hazard(gs, style, x, y, hw, hh);
            return;
        }
    }
}

static void spawn_wave(GameState *gs) {
    int kind = pick_kind(gs);
    int alc = game_alc99(gs);
    float x = -FIELD_X + 2.0f + gl_randf(gs) * (2.0f * FIELD_X - 4.0f);
    if (kind == EK_FORMATION || kind == EK_DUSTER) {
        int n = 3 + alc / 30;
        float dir = (gl_rand(gs) & 1u) ? 1.0f : -1.0f;
        for (int i = 0; i < n; i++) {
            float sx = gl_clampf(x + dir * (float)i * 1.6f, -FIELD_X + 1.2f, FIELD_X - 1.2f);
            int idx = game_spawn_enemy(gs, kind, sx, SPAWN_Y + (float)i * 1.6f);
            if (idx >= 0) gs->enemies[idx].phase = i;
        }
    } else {
        game_spawn_enemy(gs, kind, x, SPAWN_Y);
    }
    if (alc > 60 && (gl_rand(gs) % 3u) == 0) {
        /* aggression-gated surprise flankers: spawn above visible top on both flanks */
        game_spawn_enemy(gs, EK_SIG, -FIELD_X + 1.4f, SPAWN_Y + 0.8f);
        game_spawn_enemy(gs, EK_SIG,  FIELD_X - 1.4f, SPAWN_Y + 0.8f);
    }
}

static void spawn_ground(GameState *gs) {
    float x = -FIELD_X + 2.2f + gl_randf(gs) * (2.0f * FIELD_X - 4.4f);
    game_spawn_enemy(gs, EK_TURRET, x, SPAWN_Y + 0.5f);
    if (game_alc99(gs) > 50) {
        game_spawn_enemy(gs, EK_TURRET, -x * 0.8f, SPAWN_Y + 3.2f);
    }
}

/* ---------------------------- damage ------------------------------- */
static void enemy_destroyed(GameState *gs, Enemy *e, int owner) {
    e->active = false;
    game_add_score(gs, owner, e->score);
    alc_kill(&gs->alc);
    bool big = (e->kind == EK_GIZA || e->kind == EK_CARLA);
    burst(gs, e->x, e->y, big ? 26 : 12, big ? 0.35f : 0.25f, 1.0f, 0.65f, 0.2f, big ? 0.5f : 0.32f);
    audio_play(SND_BOOM);
    gs->kills_total++;
    if (e->kind == EK_SART) {
        alc_sart_shot(&gs->alc);
        if ((gl_rand(gs) % 3u) == 0) drop_item(gs, IT_LANDER, e->x, e->y, 0);
    }
    if (e->ground) alc_ground_broken(&gs->alc);
    if (e->kind == EK_DISTRO) {
        drop_item(gs, IT_WEAPON, e->x, e->y, e->num);
        return;
    }
    if (e->kind == EK_BOX) {
        if (e->num == 0) drop_item(gs, IT_CHIP, e->x, e->y, 0);
        else if (e->num == 1) drop_item(gs, IT_WEAPON, e->x, e->y, gs->capsule_cycle);
        return;
    }
    if (!e->ground) {
        gs->kills_since_box++;
        int need = (gs->box_wave == 0) ? 3 : 16;
        if (gs->kills_since_box >= need) {
            gs->kills_since_box = 0;
            gs->box_wave++;
            for (int k = 0; k < 3; k++) {
                int idx = game_spawn_enemy(gs, EK_BOX, -5.0f + 5.0f * (float)k, SPAWN_Y + (float)k * 0.6f);
                if (idx >= 0) gs->enemies[idx].num = (k + gs->box_wave) % 3;
            }
        }
    }
    if ((gl_rand(gs) % 14u) == 0) drop_item(gs, IT_CHIP, e->x, e->y, 0);
}

void game_hurt_enemy(GameState *gs, int idx, int dmg, int owner) {
    if (idx < 0 || idx >= MAX_ENEMIES) return;
    Enemy *e = &gs->enemies[idx];
    if (!enemy_on_screen(e)) return;
    if (e->kind == EK_DISTRO) {
        /* shooting a distro cycles its weapon number */
        e->num = (e->num + 1) % 8;
        e->hits++;
        e->flash = 4;
        if (e->hits < e->max_hp) { audio_play(SND_HIT); return; }
    }
    if (e->kind == EK_BOX && e->hits < 3) {
        e->hits++;
    }
    e->hp -= dmg;
    e->flash = 4;
    if (e->kind == EK_SART) alc_sart_shot(&gs->alc);
    if (e->hp <= 0) enemy_destroyed(gs, e, owner);
    else audio_play(SND_HIT);
}

void game_kill_player(GameState *gs, int pi) {
    Player *p = &gs->players[pi];
    if (!p->active || !p->alive) return;
    if (gs->cheats.invincible || p->invuln > 0) return;
    if (p->shield > 0) {
        p->shield--;
        p->shield_regen = 60 * 8;
        p->invuln = 60;
        burst(gs, p->x, p->y, 14, 0.3f, 0.4f, 0.9f, 1.0f, 0.3f);
        audio_play(SND_HIT);
        return;
    }
    p->alive = false;
    burst(gs, p->x, p->y, 40, 0.4f, 1.0f, 0.5f, 0.2f, 0.45f);
    gs->shake = 0.8f;
    alc_died(&gs->alc);
    audio_play(SND_DIE);
    if (!gs->cheats.inf_lives) p->lives--;
    if (p->lives < 0) {
        if (gs->cheats.inf_credits || p->credits > 0) {
            if (!gs->cheats.inf_credits) p->credits--;
            gs->continues++;
            int saved_sub = p->sub;
            p->lives = DIFF_SPECS[clampi(gs->difficulty, 0, NDIFF - 1)].lives - 1;
            reset_player_loadout(gs, p, p->ship);
            if (gs->cheats.max_power) {
                p->sub = clampi(saved_sub, 0, 7);
                apply_max_power(gs, p);
            }
            p->respawn_t = 90;
        } else {
            p->respawn_t = -1; /* out */
        }
    } else {
        /* death loses some power */
        if (p->main_level > 0 && !gs->cheats.max_power) { p->main_level--; p->main_power = p->main_level > 5 ? 5 : p->main_level; }
        p->respawn_t = 90;
    }
}

/* ---------------------------- boss --------------------------------- */
void game_spawn_boss(GameState *gs) {
    Boss *b = &gs->boss;
    memset(b, 0, sizeof(*b));
    b->active = true;
    b->x = 0.0f;
    b->y = FIELD_TOP + 8.0f;
    b->intro = 140;
    int st = clampi(gs->stage, 1, NSTAGES) - 1;
    b->cores_total = BOSS_CORES[st];
    b->time_left = BOSS_TIME[st] * 60;
    b->bonus = BOSS_BONUS[st];
    float hpm = DIFF_SPECS[clampi(gs->difficulty, 0, NDIFF - 1)].hp_mul;
    for (int c = 0; c < b->cores_total && c < MAX_CORES; c++) {
        Core *co = &b->cores[c];
        co->active = true;
        co->max_hp = (int)ceilf((float)(44 + 10 * st) * hpm);
        co->hp = co->max_hp;
        co->r = 1.0f;
    }
    int nt = 2 + (st >= 3 ? 1 : 0) + (st >= 6 ? 1 : 0);
    for (int t = 0; t < nt && t < MAX_BTUR; t++) {
        b->turrets[t].active = true;
        b->turrets[t].hp = (int)ceilf((float)(24 + 4 * st) * hpm);
        b->turrets[t].fire_t = 50 + t * 23;
    }
    b->sig_kind = (st == 7) ? 0 : st;
    b->sig_state = 0;
    b->sig_t = 0;
    b->sig_cd = 100;
    b->sig_phase = 0;
    char txt[48];
    snprintf(txt, sizeof(txt), "WARNING  FORTRESS %d CORES", b->cores_total);
    banner(gs, txt, 140);
}

static void boss_layout(const GameState *gs, int c, float *x, float *y) {
    const Boss *b = &gs->boss;
    int n = b->cores_total;
    float span = 8.0f;
    if (n <= 1) { *x = b->x; *y = b->y; return; }
    if (n <= 3) {
        *x = b->x - span * 0.5f + span * (float)c / (float)(n - 1);
        *y = b->y + ((c & 1) ? -0.8f : 0.6f);
    } else {
        int cols = (n + 1) / 2;
        int row = c / cols;
        int col = c % cols;
        int in_row = (row == 0) ? cols : (n - cols);
        if (in_row < 1) in_row = 1;
        *x = b->x - span * 0.5f + (in_row > 1 ? span * (float)col / (float)(in_row - 1) : span * 0.5f);
        *y = b->y + (row == 0 ? 1.2f : -1.6f);
    }
}

static int boss_cores_alive(const GameState *gs) {
    int n = 0;
    for (int c = 0; c < MAX_CORES; c++) if (gs->boss.cores[c].active) n++;
    return n;
}

static void boss_defeated(GameState *gs) {
    Boss *b = &gs->boss;
    b->active = false;
    alc_base_beaten(&gs->alc);
    for (int i = 0; i < 2; i++) if (gs->players[i].active) game_add_score(gs, i, b->bonus / (gs->two_player ? 2 : 1));
    for (int k = 0; k < 8; k++)
        burst(gs, b->x - 5.0f + gl_randf(gs) * 10.0f, b->y - 2.0f + gl_randf(gs) * 4.0f, 20, 0.45f, 1.0f, 0.7f, 0.3f, 0.6f);
    gs->shake = 1.0f;
    memset(gs->ebul, 0, sizeof(gs->ebul));
    audio_play(SND_NOVA);
    gs->phase_t = 0;
    gs->mode = (gs->stage >= NSTAGES) ? MODE_ENDING : MODE_STAGECLEAR;
    banner(gs, gs->stage >= NSTAGES ? "ALL STAGES CLEAR" : "FORTRESS DESTROYED", 200);
}

static void update_boss(GameState *gs) {
    Boss *b = &gs->boss;
    if (!b->active) return;
    b->t++;
    if (b->intro > 0) {
        b->intro--;
        b->y -= 0.115f;
        if (b->y < 9.0f) b->y = 9.0f;
    } else {
        b->y = 9.0f + 0.4f * sinf((float)b->t * 0.01f);
        b->x = 3.0f * sinf((float)b->t * 0.013f);
        b->time_left--;
        if (b->time_left <= 0) {
            /* fortress escapes */
            alc_base_escaped(&gs->alc);
            b->active = false;
            banner(gs, "FORTRESS ESCAPED", 150);
            gs->phase_t = 0;
            gs->mode = (gs->stage >= NSTAGES) ? MODE_ENDING : MODE_STAGECLEAR;
            return;
        }
    }
    for (int c = 0; c < MAX_CORES; c++) {
        Core *co = &b->cores[c];
        if (!co->active) continue;
        boss_layout(gs, c, &co->x, &co->y);
        if (co->flash > 0) co->flash--;
        if (co->hp <= 0) {
            co->active = false;
            burst(gs, co->x, co->y, 30, 0.4f, 1.0f, 0.4f, 0.8f, 0.5f);
            game_add_score(gs, co->last_hit, 2000);
            gs->shake = 0.5f;
            audio_play(SND_BOOM);
        }
    }
    int alc = game_alc99(gs);
    for (int t = 0; t < MAX_BTUR; t++) {
        BTurret *bt = &b->turrets[t];
        if (!bt->active) continue;
        float side = (t & 1) ? 1.0f : -1.0f;
        bt->x = b->x + side * (5.6f - 1.6f * (float)(t / 2));
        bt->y = b->y - 2.6f + (float)(t / 2) * 1.2f;
        if (bt->flash > 0) bt->flash--;
        if (bt->hp <= 0) {
            bt->active = false;
            burst(gs, bt->x, bt->y, 18, 0.35f, 1.0f, 0.6f, 0.2f, 0.4f);
            game_add_score(gs, bt->last_hit, 800);
            continue;
        }
        if (b->intro > 0) continue;
        bt->fire_t--;
        if (bt->fire_t <= 0) {
            bt->fire_t = 92 - alc * 42 / 99 + (int)(gl_rand(gs) % 24u);
            int tp = nearest_player(gs, bt->x, bt->y);
            if (tp >= 0) {
                /* Crisp aimed 2-3 shot spread with readable dodge lanes (no bullet hell) */
                int n = (alc >= 55) ? 3 : 2;
                float base_a = atan2f(gs->players[tp].y - bt->y, gs->players[tp].x - bt->x);
                for (int k = 0; k < n; k++) {
                    float a = base_a + ((float)k - (float)(n - 1) * 0.5f) * 0.22f;
                    enemy_bullet(gs, bt->x, bt->y - 0.5f, bt->x + cosf(a) * 10.0f,
                                 bt->y - 0.5f + sinf(a) * 10.0f, 0.18f, 1, 1);
                }
            }
        }
    }
    /* Core aimed twin volleys (readable pressure, not bullet hell) */
    if (b->intro <= 0 && (b->t % (130 - alc / 2)) == 0) {
        for (int c = 0; c < MAX_CORES; c++) {
            Core *co = &b->cores[c];
            if (!co->active) continue;
            int tp = nearest_player(gs, co->x, co->y);
            if (tp < 0) continue;
            float base_a = atan2f(gs->players[tp].y - co->y, gs->players[tp].x - co->x);
            for (int k = -1; k <= 1; k += 2) {
                float a = base_a + (float)k * 0.14f;
                enemy_bullet(gs, co->x, co->y, co->x + cosf(a) * 8.0f, co->y + sinf(a) * 8.0f, 0.15f, 0, 0);
            }
        }
    }
    /* Unique signature boss weapon state machine */
    if (b->intro <= 0) {
        int st = clampi(gs->stage, 1, NSTAGES) - 1;
        if (b->sig_state == 0) {
            b->sig_cd--;
            if (b->sig_cd <= 0) {
                b->sig_kind = (st == 7) ? (b->sig_phase % 7) : st;
                int tp = nearest_player(gs, b->x, b->y);
                float px = (tp >= 0) ? gs->players[tp].x : 0.0f;
                float py = (tp >= 0) ? gs->players[tp].y : -9.0f;
                b->sig_x = px;
                b->sig_y = py;
                float aim = atan2f(py - (b->y - 1.5f), px - b->x);
                if (b->sig_kind == 0) {
                    /* Stage 1 Crimson Turbo Laser Sweep: start offset and sweep across player lane */
                    float dir = (px >= b->x) ? 1.0f : -1.0f;
                    b->sig_ang = aim - dir * 0.36f;
                    b->sig_ang_vel = dir * (0.72f / 48.0f);
                } else if (b->sig_kind == 6) {
                    /* Stage 7 White-Hot Nova Pulse: safe 70-deg gap angled near player side */
                    b->sig_ang = aim + (((b->sig_phase & 1) ? 0.35f : -0.35f));
                    b->sig_r = 1.2f;
                } else {
                    b->sig_ang = aim;
                    b->sig_ang_vel = 0.0f;
                }
                b->sig_state = 1;
                b->sig_t = 44; /* 0.73s crisp telegraph */
            }
        } else if (b->sig_state == 1) {
            b->sig_t--;
            if (b->sig_t <= 0) {
                b->sig_state = 2;
                switch (b->sig_kind) {
                case 0: b->sig_t = 48; audio_play(SND_SUB); break;
                case 1: b->sig_t = 36; audio_play(SND_SUB); break;
                case 2: b->sig_t = 24; audio_play(SND_SUB); break;
                case 3: b->sig_t = 36; audio_play(SND_SUB); break;
                case 4: b->sig_t = 45; audio_play(SND_SUB); break;
                case 5: b->sig_t = 30; audio_play(SND_SUB); break;
                default: b->sig_t = 55; b->sig_r = 1.4f; audio_play(SND_NOVA); break;
                }
            }
        } else if (b->sig_state == 2) {
            float ox = b->x, oy = b->y - 1.6f;
            switch (b->sig_kind) {
            case 0: {
                /* Crimson/Orange Turbo Laser Sweep */
                b->sig_ang += b->sig_ang_vel;
                float dx = cosf(b->sig_ang), dy = sinf(b->sig_ang);
                for (int pi = 0; pi < 2; pi++) {
                    Player *p = &gs->players[pi];
                    if (!p->active || !p->alive) continue;
                    float rx = p->x - ox, ry = p->y - oy;
                    float proj = rx * dx + ry * dy;
                    if (proj > 0.0f && proj < 30.0f) {
                        float perp = fabsf(rx * (-dy) + ry * dx);
                        if (perp < 0.78f + SHIP_SPECS[p->ship].hit_r) game_kill_player(gs, pi);
                    }
                }
                break;
            }
            case 1: {
                /* Toxic-Green Bending Plasma Arc locked to telegraphed lane */
                float dx = b->sig_x - ox, dy = b->sig_y - oy;
                float l = sqrtf(dx * dx + dy * dy);
                if (l > 0.1f) {
                    float ux = dx / l, uy = dy / l;
                    for (int pi = 0; pi < 2; pi++) {
                        Player *p = &gs->players[pi];
                        if (!p->active || !p->alive) continue;
                        float rx = p->x - ox, ry = p->y - oy;
                        float proj = rx * ux + ry * uy;
                        if (proj > 0.0f && proj < l + 1.2f) {
                            float perp = fabsf(rx * (-uy) + ry * ux);
                            if (perp < 0.72f + SHIP_SPECS[p->ship].hit_r) game_kill_player(gs, pi);
                        }
                    }
                }
                break;
            }
            case 2: {
                /* Crimson Aimed Homing Missile salvo (shootable!) */
                if (b->sig_t == 24 || b->sig_t == 12) {
                    int tp = nearest_player(gs, ox, oy);
                    float px = (tp >= 0) ? gs->players[tp].x : 0.0f;
                    float py = (tp >= 0) ? gs->players[tp].y : -9.0f;
                    for (int side = -1; side <= 1; side += 2) {
                        enemy_bullet_ex(gs, ox + (float)side * 3.8f, oy,
                                        px + (float)side * 2.5f, py, 0.155f, 1, 4, 1, 0.44f);
                    }
                }
                break;
            }
            case 3: {
                /* Molten-Gold Twin Flank + Crossfire pincer volleys */
                if ((b->sig_t % 12) == 0) {
                    for (int side = -1; side <= 1; side += 2) {
                        float sx = b->x + (float)side * 5.8f;
                        enemy_bullet_ex(gs, sx, oy, b->x - (float)side * 3.0f, -14.0f, 0.18f, 1, 1, 3, 0.30f);
                        enemy_bullet_ex(gs, sx, oy, sx - (float)side * 1.4f, -14.0f, 0.16f, 1, 1, 3, 0.30f);
                    }
                }
                break;
            }
            case 4: {
                /* Hot-Magenta Plasma Wave crescent arcs */
                if ((b->sig_t % 15) == 0) {
                    int tp = nearest_player(gs, ox, oy);
                    float px = (tp >= 0) ? gs->players[tp].x : 0.0f;
                    float py = (tp >= 0) ? gs->players[tp].y : -9.0f;
                    enemy_bullet_ex(gs, ox, oy, px, py, 0.16f, 0, 0, 2, 1.15f);
                }
                break;
            }
            case 5: {
                /* Electric-Cyan Orbital Turret Ring bursts */
                if (b->sig_t == 30 || b->sig_t == 15) {
                    float off = (b->sig_t == 15) ? 0.52f : 0.0f;
                    for (int k = 0; k < 6; k++) {
                        float a = 6.2831853f * (float)k / 6.0f + off;
                        float sx = b->x + cosf(a) * 3.2f;
                        float sy = b->y + sinf(a) * 2.0f;
                        enemy_bullet_ex(gs, sx, sy, sx + cosf(a) * 8.0f, sy + sinf(a) * 8.0f, 0.145f, 0, 2, 4, 0.36f);
                    }
                }
                break;
            }
            default: {
                /* White-Hot Nova Pulse shockwave with 70-deg safe angular gap */
                b->sig_r += 0.42f;
                for (int pi = 0; pi < 2; pi++) {
                    Player *p = &gs->players[pi];
                    if (!p->active || !p->alive) continue;
                    float rx = p->x - b->x, ry = p->y - b->y;
                    float dist = sqrtf(rx * rx + ry * ry);
                    if (fabsf(dist - b->sig_r) < 0.55f + SHIP_SPECS[p->ship].hit_r) {
                        float pa = atan2f(ry, rx);
                        float d = pa - b->sig_ang;
                        while (d > 3.14159265f) d -= 6.2831853f;
                        while (d < -3.14159265f) d += 6.2831853f;
                        if (fabsf(d) > 0.61f) game_kill_player(gs, pi);
                    }
                }
                break;
            }
            }
            b->sig_t--;
            if (b->sig_t <= 0) {
                b->sig_state = 0;
                b->sig_phase++;
                b->sig_cd = 175 - alc * 55 / 99;
                if (b->sig_cd < 95) b->sig_cd = 95;
            }
        }
    }
    if (boss_cores_alive(gs) == 0) boss_defeated(gs);
}

/* ---------------------------- update ------------------------------- */
static void update_player(GameState *gs, int pi, const PadInput *in) {
    Player *p = &gs->players[pi];
    if (!p->active) return;
    if (!p->alive) {
        if (p->respawn_t > 0) {
            p->respawn_t--;
            if (p->respawn_t == 0) place_player(gs, pi);
        }
        return;
    }
    const ShipSpec *sp = &SHIP_SPECS[p->ship];
    int dx = clampi(in->dx, -1, 1);
    int dy = clampi(in->dy, -1, 1);
    float mx = (float)dx, my = (float)dy;
    if (dx && dy) { mx *= 0.7071f; my *= 0.7071f; }
    p->x += mx * sp->speed;
    p->y += my * sp->speed;
    p->x = gl_clampf(p->x, -FIELD_X + 0.8f, FIELD_X - 0.8f);
    p->y = gl_clampf(p->y, FIELD_BOT + 1.0f, FIELD_TOP - 4.0f);
    if (dx || dy) { p->dirx = dx; p->diry = dy; }
    float target_bank = -(float)dx * 0.55f;
    p->bank += (target_bank - p->bank) * 0.2f;
    if (p->main_cool > 0) p->main_cool--;
    if (p->sub_cool > 0) p->sub_cool--;
    if (p->invuln > 0) p->invuln--;
    if (p->fire_anim > 0) p->fire_anim--;
    if (p->flash > 0) p->flash--;
    if (SHIP_SPECS[p->ship].shield && p->shield == 0 && p->shield_regen > 0) {
        p->shield_regen--;
        if (p->shield_regen == 0) p->shield = 1;
    }
    if (in->cycle_weapon && !p->prev_cycle && gs->cheats.max_power) {
        game_cycle_weapon(gs, pi, 1);
    }
    p->prev_cycle = in->cycle_weapon;
    p->sub_firing_tick = false;
    if (in->fire) game_fire_main(gs, pi);
    if (in->sub) game_fire_sub(gs, pi);
    apply_max_power(gs, p);

    /* Subweapon duty-cycle capacitor regen when not actively firing subweapon */
    if (!p->sub_firing_tick && p->beam_t <= 0) {
        int max_lv = SUB_MAX_LEVEL[clampi(p->sub, 0, 7)];
        float lv_frac = (max_lv > 0) ? gl_clampf((float)p->sub_level / (float)max_lv, 0.0f, 1.0f) : 0.0f;
        float regen = 0.30f + 0.30f * lv_frac; /* 18/s at LV0 -> 36/s at MAX */
        p->weapon_energy = gl_clampf(p->weapon_energy + regen, 0.0f, 100.0f);
        if (p->weapon_overheat && p->weapon_energy >= 25.0f) p->weapon_overheat = false;
    }

    /* passive orbital shield */
    if (p->sub == 2) {
        if (p->sub_timer > 0) p->sub_timer--;
        else revert_sub(gs, p);
        int norb = 2 + (p->sub_level >= 3 ? 1 : 0);
        for (int o = 0; o < norb; o++) {
            float a = (float)gs->frame * 0.07f + 6.2831853f * (float)o / (float)norb;
            float ox = p->x + cosf(a) * 1.9f;
            float oy = p->y + sinf(a) * 1.9f;
            for (int i = 0; i < MAX_ENEMIES; i++) {
                Enemy *e = &gs->enemies[i];
                if (!enemy_on_screen(e)) continue;
                float ddx = e->x - ox, ddy = e->y - oy;
                if (ddx * ddx + ddy * ddy < (e->r + 0.7f) * (e->r + 0.7f) && (gs->frame % 5) == 0)
                    game_hurt_enemy(gs, i, 2 + p->sub_level / 2, pi);
            }
            for (int i = 0; i < MAX_EBUL; i++) {
                EBul *b = &gs->ebul[i];
                if (!b->active) continue;
                float ddx = b->x - ox, ddy = b->y - oy;
                if (ddx * ddx + ddy * ddy < 0.7f * 0.7f) b->active = false;
            }
        }
    }
    if (p->sub == 7 || p->sub == 1 || p->sub == 3 || p->sub == 6) {
        /* stock weapons revert when empty (checked on fire) */
    }
}

static void tick_wave_cds(GameState *gs) {
    for (int i = 0; i < MAX_ENEMIES; i++) if (gs->enemies[i].wave_cd > 0) gs->enemies[i].wave_cd--;
    for (int c = 0; c < MAX_CORES; c++) if (gs->boss.cores[c].wave_cd > 0) gs->boss.cores[c].wave_cd--;
    for (int c = 0; c < MAX_BTUR; c++) if (gs->boss.turrets[c].wave_cd > 0) gs->boss.turrets[c].wave_cd--;
}

#define WAVE_HIT_CD 14

static void update_shots(GameState *gs) {
    for (int i = 0; i < MAX_PSHOTS; i++) {
        PShot *s = &gs->shots[i];
        if (!s->active) continue;
        s->t++;
        if (s->kind == 8) {
            /* nova shockwave ring: visual only, expands fast */
            s->r += 0.75f;
            s->life--;
            if (s->life <= 0) s->active = false;
            continue;
        }
        if (s->kind == 9) {
            /* homing missile */
            float tx = s->x, ty = s->y + 5.0f;
            int tgt = nearest_target(gs, s->x, s->y, &tx, &ty);
            (void)tgt;
            float want = atan2f(ty - s->y, tx - s->x);
            float cur = atan2f(s->vy, s->vx);
            float d = want - cur;
            while (d > 3.14159265f) d -= 6.2831853f;
            while (d < -3.14159265f) d += 6.2831853f;
            cur += gl_clampf(d, -0.16f, 0.16f);
            float sp = 0.50f;
            s->vx = cosf(cur) * sp;
            s->vy = sinf(cur) * sp;
            if ((s->t % 2) == 0) burst(gs, s->x, s->y, 1, 0.02f, 1.0f, 0.7f, 0.3f, 0.18f);
        }
        if (s->kind == 7) s->r += 0.035f; /* plasma wave expands */
        s->x += s->vx;
        s->y += s->vy;
        s->life--;
        if (s->life <= 0 || s->y > SPAWN_Y + 2.0f || s->y < FIELD_BOT - 3.0f ||
            s->x < -FIELD_X - 3.0f || s->x > FIELD_X + 3.0f) {
            s->active = false;
            continue;
        }

        /* Interior hazards block non-piercing shots with metallic sparks */
        if (s->kind != 7 && s->pierce <= 0) {
            bool blocked = false;
            for (int hi = 0; hi < MAX_HAZARDS; hi++) {
                const Hazard *hz = &gs->hazards[hi];
                if (!hz->active) continue;
                if (fabsf(s->x - hz->x) < hz->hw + s->r * 0.5f &&
                    fabsf(s->y - hz->y) < hz->hh + s->r * 0.5f) {
                    burst(gs, s->x, s->y, 3, 0.14f, 0.85f, 0.95f, 1.0f, 0.16f);
                    s->active = false;
                    blocked = true;
                    break;
                }
            }
            if (blocked) continue;
        }

        bool wave = (s->kind == 7);
        bool consumed = false;
        /* Player shots can shoot down boss homing missiles (EBul kind == 1) */
        for (int bi = 0; bi < MAX_EBUL && !consumed; bi++) {
            EBul *eb = &gs->ebul[bi];
            if (!eb->active || eb->kind != 1) continue;
            float dx = eb->x - s->x, dy = eb->y - s->y;
            float rr = eb->r + s->r + 0.25f;
            if (dx * dx + dy * dy <= rr * rr) {
                eb->active = false;
                burst(gs, eb->x, eb->y, 6, 0.25f, 1.0f, 0.35f, 0.20f, 0.25f);
                game_add_score(gs, s->owner, 100);
                if (s->pierce > 0) { if (s->pierce < 99) s->pierce--; }
                else consumed = true;
            }
        }
        for (int j = 0; j < MAX_ENEMIES && !consumed; j++) {
            Enemy *e = &gs->enemies[j];
            if (!enemy_on_screen(e)) continue;
            float dx = e->x - s->x, dy = e->y - s->y;
            float rr = e->r + s->r;
            if (dx * dx + dy * dy > rr * rr) continue;
            if (wave) {
                /* per-enemy hit cooldown: no 60 Hz overlap melting */
                if (e->wave_cd > 0) continue;
                e->wave_cd = WAVE_HIT_CD;
                game_hurt_enemy(gs, j, s->dmg, s->owner);
                continue;
            }
            game_hurt_enemy(gs, j, s->dmg, s->owner);
            if (s->pierce > 0) { if (s->pierce < 99) s->pierce--; }
            else consumed = true;
        }
        if (gs->boss.active && !consumed) {
            Boss *b = &gs->boss;
            for (int c = 0; c < MAX_CORES && !consumed; c++) {
                Core *co = &b->cores[c];
                if (!co->active) continue;
                float dx = co->x - s->x, dy = co->y - s->y;
                float rr = co->r + s->r;
                if (dx * dx + dy * dy > rr * rr) continue;
                if (wave) {
                    if (co->wave_cd > 0) continue;
                    co->wave_cd = WAVE_HIT_CD;
                    co->hp -= s->dmg;
                    co->flash = 4;
                    co->last_hit = s->owner;
                    continue;
                }
                co->hp -= s->dmg;
                co->flash = 4;
                co->last_hit = s->owner;
                if (s->pierce > 0) { if (s->pierce < 99) s->pierce--; }
                else consumed = true;
            }
            for (int c = 0; c < MAX_BTUR && !consumed; c++) {
                BTurret *bt = &b->turrets[c];
                if (!bt->active) continue;
                float dx = bt->x - s->x, dy = bt->y - s->y;
                float rr = 0.9f + s->r;
                if (dx * dx + dy * dy > rr * rr) continue;
                if (wave) {
                    if (bt->wave_cd > 0) continue;
                    bt->wave_cd = WAVE_HIT_CD;
                    bt->hp -= s->dmg;
                    bt->flash = 4;
                    bt->last_hit = s->owner;
                    continue;
                }
                bt->hp -= s->dmg;
                bt->flash = 4;
                bt->last_hit = s->owner;
                if (s->pierce > 0) { if (s->pierce < 99) s->pierce--; }
                else consumed = true;
            }
            /* Homing missiles (W3) detonate cleanly on the boss hull band,
             * channeling damage to the nearest active core instead of fizzling on the hull. */
            if (!consumed && s->kind == 9 &&
                fabsf(s->y - b->y) < 3.2f && fabsf(s->x - b->x) < 7.6f) {
                int best_c = -1;
                float best_d = 1e9f;
                for (int c = 0; c < MAX_CORES; c++) {
                    if (!b->cores[c].active) continue;
                    float dx = b->cores[c].x - s->x, dy = b->cores[c].y - s->y;
                    float d = dx * dx + dy * dy;
                    if (d < best_d) { best_d = d; best_c = c; }
                }
                if (best_c >= 0) {
                    b->cores[best_c].hp -= s->dmg;
                    b->cores[best_c].flash = 4;
                    b->cores[best_c].last_hit = s->owner;
                }
                burst(gs, s->x, s->y, 5, 0.22f, 1.0f, 0.65f, 0.2f, 0.26f);
                consumed = true;
            }
            /* fortress hull blocks other non-piercing shots without damage */
            if (!consumed && s->pierce == 0 && s->kind != 7 && s->kind != 9) {
                if (fabsf(s->y - b->y) < 3.2f && fabsf(s->x - b->x) < 7.5f && s->vy > 0.0f) {
                    consumed = true;
                    burst(gs, s->x, s->y, 2, 0.1f, 0.7f, 0.8f, 1.0f, 0.15f);
                }
            }
        }
        if (consumed) s->active = false;
    }
}

/* ---------------- beam weapons ---------------- */
static void beam_hurt_boss(GameState *gs, int pi, float x0, float y0, float x1, float y1, float width, int dmg, bool latch_only, float lx, float ly) {
    Boss *b = &gs->boss;
    if (!b->active) return;
    for (int c = 0; c < MAX_CORES; c++) {
        Core *co = &b->cores[c];
        if (!co->active) continue;
        bool hit;
        if (latch_only) {
            float dx = co->x - lx, dy = co->y - ly;
            hit = dx * dx + dy * dy < 2.2f * 2.2f;
        } else {
            (void)x0; (void)y0; (void)y1;
            hit = co->y > y0 && fabsf(co->x - x1) < width + co->r;
        }
        if (!hit) continue;
        co->hp -= dmg;
        co->flash = 4;
        co->last_hit = pi;
    }
    for (int c = 0; c < MAX_BTUR; c++) {
        BTurret *bt = &b->turrets[c];
        if (!bt->active) continue;
        bool hit;
        if (latch_only) {
            float dx = bt->x - lx, dy = bt->y - ly;
            hit = dx * dx + dy * dy < 2.0f * 2.0f;
        } else {
            hit = bt->y > y0 && fabsf(bt->x - x1) < width + 0.9f;
        }
        if (!hit) continue;
        bt->hp -= dmg;
        bt->flash = 4;
        bt->last_hit = pi;
    }
}

static void update_beams(GameState *gs) {
    for (int pi = 0; pi < 2; pi++) {
        Player *p = &gs->players[pi];
        if (!p->active || !p->alive) { p->beam_t = 0; continue; }
        if (p->beam_t <= 0) continue;
        if (p->sub != p->beam_kind || (p->sub != 1 && p->sub != 4)) { p->beam_t = 0; continue; }
        p->beam_t--;
        int lv = p->sub_level;
        /* Continuous beam drains subweapon capacitor every active frame */
        float beam_cost = (p->beam_kind == 1) ? 0.82f : 0.76f;
        p->weapon_energy -= beam_cost;
        if (p->weapon_energy <= 0.0f) {
            p->weapon_energy = 0.0f;
            p->weapon_overheat = true;
            p->beam_t = 0;
            continue;
        }
        if (p->beam_kind == 1) {
            /* ammo drains while the laser is lit */
            p->beam_drain++;
            if (p->beam_drain >= 5) {
                p->beam_drain = 0;
                if (p->sub_ammo > 0) p->sub_ammo--;
                if (p->sub_ammo <= 0) { p->beam_t = 0; revert_sub(gs, p); continue; }
            }
        }
        /* latch point for bending plasma */
        float tx = p->x, ty = p->y + 8.0f;
        int tgt = nearest_target(gs, p->x, p->y, &tx, &ty);
        if (tgt < 0) { tx = p->x; ty = ENEMY_VIS_TOP; }
        /* smooth the latch so the arc bends toward targets */
        if (p->beam_tx == 0.0f && p->beam_ty == 0.0f) { p->beam_tx = tx; p->beam_ty = ty; }
        p->beam_tx += (tx - p->beam_tx) * 0.25f;
        p->beam_ty += (ty - p->beam_ty) * 0.25f;

        int cadence = (p->beam_kind == 1) ? 6 : 8;
        if ((gs->frame % cadence) != 0) continue;
        if (p->beam_kind == 1) {
            float width = 0.55f + 0.12f * (float)lv;
            int dmg = 2 + lv / 2;
            for (int j = 0; j < MAX_ENEMIES; j++) {
                Enemy *e = &gs->enemies[j];
                if (!enemy_on_screen(e) || e->y < p->y) continue;
                if (fabsf(e->x - p->x) < width + e->r) game_hurt_enemy(gs, j, dmg, pi);
            }
            beam_hurt_boss(gs, pi, p->x, p->y, p->x, FIELD_TOP, width, dmg, false, 0, 0);
        } else {
            int dmg = 2 + (lv >= 2 ? 1 : 0);
            /* damage along the arc: sample segments from ship to latch point */
            for (int j = 0; j < MAX_ENEMIES; j++) {
                Enemy *e = &gs->enemies[j];
                if (!enemy_on_screen(e)) continue;
                bool hit = false;
                for (int k = 1; k <= 12 && !hit; k++) {
                    float f = (float)k / 12.0f;
                    float sx = p->x + (p->beam_tx - p->x) * f;
                    float sy = p->y + (p->beam_ty - p->y) * f;
                    float dx = e->x - sx, dy = e->y - sy;
                    if (dx * dx + dy * dy < (e->r + 0.9f) * (e->r + 0.9f)) hit = true;
                }
                if (hit) game_hurt_enemy(gs, j, dmg, pi);
            }
            /* boss: arc segments */
            if (gs->boss.active) {
                for (int c = 0; c < MAX_CORES; c++) {
                    Core *co = &gs->boss.cores[c];
                    if (!co->active) continue;
                    for (int k = 1; k <= 12; k++) {
                        float f = (float)k / 12.0f;
                        float sx = p->x + (p->beam_tx - p->x) * f;
                        float sy = p->y + (p->beam_ty - p->y) * f;
                        float dx = co->x - sx, dy = co->y - sy;
                        if (dx * dx + dy * dy < (co->r + 1.0f) * (co->r + 1.0f)) {
                            co->hp -= dmg; co->flash = 4; co->last_hit = pi; break;
                        }
                    }
                }
                for (int c = 0; c < MAX_BTUR; c++) {
                    BTurret *bt = &gs->boss.turrets[c];
                    if (!bt->active) continue;
                    for (int k = 1; k <= 12; k++) {
                        float f = (float)k / 12.0f;
                        float sx = p->x + (p->beam_tx - p->x) * f;
                        float sy = p->y + (p->beam_ty - p->y) * f;
                        float dx = bt->x - sx, dy = bt->y - sy;
                        if (dx * dx + dy * dy < 1.9f * 1.9f) {
                            bt->hp -= dmg; bt->flash = 4; bt->last_hit = pi; break;
                        }
                    }
                }
            }
        }
    }
}

static void update_enemies(GameState *gs) {
    int alc = game_alc99(gs);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &gs->enemies[i];
        if (!e->active) continue;
        e->t++;
        if (e->flash > 0) e->flash--;
        int tp = nearest_player(gs, e->x, e->y);
        float px = tp >= 0 ? gs->players[tp].x : 0.0f;
        float py = tp >= 0 ? gs->players[tp].y : -10.0f;
        switch (e->kind) {
        case EK_DUSTER:
            e->x = e->ox + 1.5f * sinf((float)e->t * 0.05f);
            break;
        case EK_SIG:
            e->x = e->ox + 3.0f * sinf((float)e->t * 0.035f);
            break;
        case EK_UMBER:
            if (e->t == 50) { e->vx = (px > e->x) ? 0.06f : -0.06f; }
            e->x += e->vx;
            break;
        case EK_FORMATION:
            e->x += 0.03f * sinf((float)e->t * 0.02f + (float)e->phase);
            break;
        case EK_SPINNER:
            e->x = e->ox + 2.5f * sinf((float)e->t * 0.06f);
            e->vy = -0.09f + 0.04f * cosf((float)e->t * 0.04f);
            break;
        case EK_LOGA:
            if (e->phase == 0 && e->y < 8.0f) { e->phase = 1; e->vy = 0.0f; }
            if (e->phase == 1 && e->t > 200) { e->phase = 2; e->vy = -0.12f; }
            break;
        case EK_CARLA:
            e->x += (px > e->x ? 0.02f : -0.02f);
            break;
        case EK_GIZA:
            e->x = e->ox + 2.0f * sinf((float)e->t * 0.015f);
            break;
        case EK_SART:
            if (e->phase == 0 && e->y < 4.0f) { e->phase = 1; e->vy = 0.0f; e->fire_t = 40; }
            if (e->phase == 1 && e->t > 150) { e->phase = 2; e->vy = 0.18f; }
            break;
        default:
            break;
        }
        e->y += e->vy;
        e->x = gl_clampf(e->x, -FIELD_X - 1.0f, FIELD_X + 1.0f);

        /* firing */
        bool can_fire = !e->ground ? (e->y < FIELD_TOP - 1.0f && e->y > py + 2.0f) : (e->y < FIELD_TOP - 1.0f);
        if (e->kind == EK_BOX || e->kind == EK_DISTRO || e->kind == EK_FORMATION) can_fire = false;
        if (e->kind == EK_DUSTER && alc < 30) can_fire = false;
        if (can_fire && tp >= 0) {
            e->fire_t--;
            if (e->fire_t <= 0) {
                int base = 150 - alc;
                if (base < 35) base = 35;
                e->fire_t = base + (int)(gl_rand(gs) % 50u);
                if (e->kind == EK_GIZA) {
                    int n = 3 + alc / 25;
                    for (int k = 0; k < n; k++)
                        enemy_bullet(gs, e->x, e->y - 1.0f, px + (float)(k - n / 2) * 2.0f, py, 0.13f, 0, 2);
                } else if (e->kind == EK_TURRET) {
                    enemy_bullet(gs, e->x, e->y, px, py, 0.15f, 1, 1);
                } else if (e->kind == EK_CARLA) {
                    enemy_bullet(gs, e->x - 0.5f, e->y, px, py, 0.14f, 0, 0);
                    enemy_bullet(gs, e->x + 0.5f, e->y, px, py, 0.14f, 0, 0);
                } else {
                    enemy_bullet(gs, e->x, e->y, px, py, 0.14f, 0, (e->kind == EK_SART) ? 2 : 0);
                }
            }
        }

        if (e->y < FIELD_BOT - 2.0f || (e->kind == EK_SART && e->phase == 2 && e->y > FIELD_TOP + 2.0f)) {
            if (e->ground || e->kind == EK_SART) alc_ground_escaped(&gs->alc);
            e->active = false;
        }
    }
}

static void update_ebul(GameState *gs) {
    for (int i = 0; i < MAX_EBUL; i++) {
        EBul *b = &gs->ebul[i];
        if (!b->active) continue;
        b->t++;
        if (b->kind == 1 && b->t < 85) {
            int tp = nearest_player(gs, b->x, b->y);
            if (tp >= 0) {
                float want = atan2f(gs->players[tp].y - b->y, gs->players[tp].x - b->x);
                float cur = atan2f(b->vy, b->vx);
                float d = want - cur;
                while (d > 3.14159265f) d -= 6.2831853f;
                while (d < -3.14159265f) d += 6.2831853f;
                cur += gl_clampf(d, -0.045f, 0.045f);
                float sp = sqrtf(b->vx * b->vx + b->vy * b->vy);
                if (sp < 0.05f) sp = 0.15f;
                b->vx = cosf(cur) * sp;
                b->vy = sinf(cur) * sp;
            }
        }
        b->x += b->vx;
        b->y += b->vy;
        if (b->y < FIELD_BOT - 2.0f || b->y > FIELD_TOP + 3.0f || b->x < -FIELD_X - 2.0f || b->x > FIELD_X + 2.0f) {
            b->active = false;
            continue;
        }
        for (int pi = 0; pi < 2; pi++) {
            Player *p = &gs->players[pi];
            if (!p->active || !p->alive) continue;
            float dx = p->x - b->x, dy = p->y - b->y;
            float rr = SHIP_SPECS[p->ship].hit_r + b->r * 0.6f;
            if (dx * dx + dy * dy < rr * rr) {
                b->active = false;
                game_kill_player(gs, pi);
                break;
            }
        }
    }
}

static void update_items(GameState *gs) {
    for (int i = 0; i < MAX_ITEMS; i++) {
        Item *it = &gs->items[i];
        if (!it->active) continue;
        it->t++;
        it->y += it->vy - 0.035f;
        if (it->y < FIELD_BOT - 2.0f) { it->active = false; continue; }
        for (int pi = 0; pi < 2; pi++) {
            Player *p = &gs->players[pi];
            if (!p->active || !p->alive) continue;
            float dx = p->x - it->x, dy = p->y - it->y;
            if (dx * dx + dy * dy < 1.3f * 1.3f) {
                if (it->kind == IT_CHIP) game_collect_chip(gs, pi);
                else if (it->kind == IT_WEAPON) game_collect_weapon(gs, pi, it->num);
                else {
                    p->lives++;
                    if (p->rapid_level < 4) p->rapid_level++;
                    popup(gs, p->x, p->y + 1.6f, "1UP");
                    audio_play(SND_PICKUP);
                }
                it->active = false;
                break;
            }
        }
    }
}

static void update_hazards(GameState *gs) {
    for (int i = 0; i < MAX_HAZARDS; i++) {
        Hazard *h = &gs->hazards[i];
        if (!h->active) continue;
        h->t++;
        h->y += h->vy;
        if (h->style == 1) h->rot += 0.6f;
        if (h->y < FIELD_BOT - 4.0f) {
            h->active = false;
            continue;
        }
        for (int pi = 0; pi < 2; pi++) {
            Player *p = &gs->players[pi];
            if (!p->active || !p->alive) continue;
            float hr = SHIP_SPECS[p->ship].hit_r * 0.85f;
            if (fabsf(p->x - h->x) < h->hw + hr && fabsf(p->y - h->y) < h->hh + hr) {
                game_kill_player(gs, pi);
            }
        }
    }
}

static void collide_players_enemies(GameState *gs) {
    for (int pi = 0; pi < 2; pi++) {
        Player *p = &gs->players[pi];
        if (!p->active || !p->alive) continue;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy *e = &gs->enemies[i];
            if (!e->active || e->ground) continue;
            float dx = p->x - e->x, dy = p->y - e->y;
            float rr = SHIP_SPECS[p->ship].hit_r + e->r * 0.75f;
            if (dx * dx + dy * dy < rr * rr) {
                if (e->kind != EK_GIZA && e->kind != EK_BOX) game_hurt_enemy(gs, i, 3, pi);
                game_kill_player(gs, pi);
            }
        }
    }
}

static void update_particles(GameState *gs) {
    for (int i = 0; i < MAX_PARTS; i++) {
        Particle *pt = &gs->parts[i];
        if (!pt->active) continue;
        pt->x += pt->vx;
        pt->y += pt->vy;
        pt->z += pt->vz;
        pt->vz -= 0.006f;
        pt->life--;
        if (pt->life <= 0) pt->active = false;
    }
    if (gs->shake > 0.0f) gs->shake *= 0.90f;
    if (gs->shake < 0.01f) gs->shake = 0.0f;
    if (gs->banner_t > 0) gs->banner_t--;
    if (gs->popup_t > 0) gs->popup_t--;
}

static bool any_player_in_play(const GameState *gs) {
    for (int i = 0; i < 2; i++) {
        const Player *p = &gs->players[i];
        if (p->active && (p->alive || p->respawn_t > 0)) return true;
    }
    return false;
}

/* ---------------------------- AI ----------------------------------- */
void ai_wingman(const GameState *gs, int pi, PadInput *out) {
    memset(out, 0, sizeof(*out));
    const Player *p = &gs->players[pi];
    if (!p->active || !p->alive) return;
    /* seek nearest item, else hover near threats' x, dodge nearby bullets */
    float tx = (pi == 0) ? -3.0f : 3.0f;
    float ty = -9.0f;
    float bd = 1e9f;
    bool found = false;
    for (int i = 0; i < MAX_ITEMS; i++) {
        const Item *it = &gs->items[i];
        if (!it->active) continue;
        float dx = it->x - p->x, dy = it->y - p->y;
        float d = dx * dx + dy * dy;
        if (d < bd) { bd = d; tx = it->x; ty = it->y; found = true; }
    }
    if (!found) {
        bd = 1e9f;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            const Enemy *e = &gs->enemies[i];
            if (!e->active || e->y < p->y) continue;
            float dx = e->x - p->x, dy = e->y - p->y;
            float d = dx * dx + dy * dy;
            if (d < bd) { bd = d; tx = e->x; ty = -8.0f; found = true; }
        }
        if (gs->boss.active) {
            for (int c = 0; c < MAX_CORES; c++) {
                const Core *co = &gs->boss.cores[c];
                if (!co->active) continue;
                tx = co->x + ((pi == 0) ? -1.5f : 1.5f);
                ty = -7.0f;
                break;
            }
        }
    }
    float ax = 0.0f;
    for (int i = 0; i < MAX_EBUL; i++) {
        const EBul *b = &gs->ebul[i];
        if (!b->active) continue;
        float dx = p->x - b->x, dy = p->y - b->y;
        float d2 = dx * dx + dy * dy;
        if (d2 < 6.0f && b->vy < 0.0f) {
            ax += (dx >= 0.0f ? 1.0f : -1.0f) * (6.0f - d2);
        }
    }
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &gs->enemies[i];
        if (!e->active || e->ground) continue;
        float dx = p->x - e->x, dy = p->y - e->y;
        float d2 = dx * dx + dy * dy;
        if (d2 < 5.0f) ax += (dx >= 0.0f ? 1.0f : -1.0f) * 3.0f;
    }
    float gx = tx - p->x + ax * 0.6f;
    float gy = ty - p->y;
    if (gx > 0.35f) out->dx = 1;
    else if (gx < -0.35f) out->dx = -1;
    if (gy > 0.35f) out->dy = 1;
    else if (gy < -0.35f) out->dy = -1;
    out->fire = true;
    out->sub = (p->sub != 2) && ((gs->frame % 12) < 2);
}

void ai_demo(const GameState *gs, int pi, PadInput *out) {
    ai_wingman(gs, pi, out);
}

/* ---------------------------- menus -------------------------------- */
#define TITLE_ITEMS 7
#define OPT_ITEMS   17
#define PAUSE_ITEMS 9

void game_menu_move(GameState *gs, int dir, int horiz) {
    if (gs->mode == MODE_TITLE) {
        if (dir) { gs->title_sel = (gs->title_sel + dir + TITLE_ITEMS) % TITLE_ITEMS; audio_play(SND_MENU); }
        if (horiz) {
            switch (gs->title_sel) {
            case 2: gs->ship_sel[0] = (gs->ship_sel[0] + horiz + NSHIPS) % NSHIPS; break;
            case 3: gs->ship_sel[1] = (gs->ship_sel[1] + horiz + NSHIPS) % NSHIPS; break;
            case 4: gs->difficulty = (gs->difficulty + horiz + NDIFF) % NDIFF; break;
            default: break;
            }
            audio_play(SND_MENU);
        }
    } else if (gs->mode == MODE_OPTIONS) {
        if (gs->remap_wait) return;
        if (dir) { gs->opt_sel = (gs->opt_sel + dir + OPT_ITEMS) % OPT_ITEMS; audio_play(SND_MENU); }
        if (horiz) {
            Cheats *c = &gs->cheats;
            switch (gs->opt_sel) {
            case 0:  gs->opt_player = (gs->opt_player + horiz + 2) % 2; break;
            case 10: c->inf_credits = !c->inf_credits; break;
            case 11: c->inf_lives = !c->inf_lives; break;
            case 12: c->invincible = !c->invincible; break;
            case 13: c->max_power = !c->max_power; break;
            case 14: c->alc_lock = (c->alc_lock + horiz + 4) % 4; break;
            case 15: c->stage_select = (c->stage_select - 1 + horiz + NSTAGES) % NSTAGES + 1; break;
            default: break;
            }
            audio_play(SND_MENU);
        }
    } else if (gs->mode == MODE_PAUSE) {
        if (dir) { gs->pause_sel = (gs->pause_sel + dir + PAUSE_ITEMS) % PAUSE_ITEMS; audio_play(SND_MENU); }
        if (horiz) {
            Cheats *c = &gs->cheats;
            switch (gs->pause_sel) {
            case 1: gs->difficulty = (gs->difficulty + horiz + NDIFF) % NDIFF; break;
            case 2: c->inf_credits = !c->inf_credits; break;
            case 3: c->inf_lives = !c->inf_lives; break;
            case 4: c->invincible = !c->invincible; break;
            case 5: c->max_power = !c->max_power; break;
            case 6: c->alc_lock = (c->alc_lock + horiz + 4) % 4; break;
            case 7: c->stage_select = (c->stage_select - 1 + horiz + NSTAGES) % NSTAGES + 1; break;
            default: break;
            }
            if (gs->pause_sel >= 2 && gs->pause_sel <= 7 && cheats_active(c)) gs->run_cheated = true;
            audio_play(SND_MENU);
        }
    }
}

void game_menu_back(GameState *gs) {
    if (gs->mode == MODE_OPTIONS) {
        if (gs->remap_wait) {
            gs->remap_wait = false;
        } else {
            controls_save(&gs->controls);
            gs->mode = MODE_TITLE;
        }
        audio_play(SND_MENU);
    } else if (gs->mode == MODE_PAUSE) {
        gs->mode = gs->pause_from;
        audio_play(SND_MENU);
    }
}

void game_toggle_pause(GameState *gs) {
    if (gs->mode == MODE_PLAY || gs->mode == MODE_STAGECLEAR) {
        gs->pause_from = gs->mode;
        gs->mode = MODE_PAUSE;
        gs->pause_sel = 0;
    } else if (gs->mode == MODE_PAUSE) {
        gs->mode = gs->pause_from;
    }
}

static void title_confirm(GameState *gs) {
    switch (gs->title_sel) {
    case 0: game_start(gs, false); break;
    case 1: game_start(gs, true); break;
    case 2: gs->ship_sel[0] = (gs->ship_sel[0] + 1) % NSHIPS; audio_play(SND_MENU); break;
    case 3: gs->ship_sel[1] = (gs->ship_sel[1] + 1) % NSHIPS; audio_play(SND_MENU); break;
    case 4: gs->difficulty = (gs->difficulty + 1) % NDIFF; audio_play(SND_MENU); break;
    case 5: gs->mode = MODE_OPTIONS; gs->opt_sel = 0; gs->remap_wait = false; audio_play(SND_MENU); break;
    case 6: gs->quit_requested = true; break;
    default: break;
    }
}

static void options_confirm(GameState *gs) {
    if (gs->remap_wait) return;
    if (gs->opt_sel >= 1 && gs->opt_sel <= ACT_COUNT) {
        gs->remap_wait = true;
        gs->remap_action = gs->opt_sel - 1;
        audio_play(SND_MENU);
        return;
    }
    switch (gs->opt_sel) {
    case 0:  gs->opt_player = (gs->opt_player + 1) % 2; audio_play(SND_MENU); break;
    case 9:  controls_defaults(&gs->controls); controls_save(&gs->controls); audio_play(SND_PICKUP); break;
    case 10: gs->cheats.inf_credits = !gs->cheats.inf_credits; audio_play(SND_MENU); break;
    case 11: gs->cheats.inf_lives = !gs->cheats.inf_lives; audio_play(SND_MENU); break;
    case 12: gs->cheats.invincible = !gs->cheats.invincible; audio_play(SND_MENU); break;
    case 13: gs->cheats.max_power = !gs->cheats.max_power; audio_play(SND_MENU); break;
    case 14: gs->cheats.alc_lock = (gs->cheats.alc_lock + 1) % 4; audio_play(SND_MENU); break;
    case 15: gs->cheats.stage_select = gs->cheats.stage_select % NSTAGES + 1; audio_play(SND_MENU); break;
    case 16: controls_save(&gs->controls); gs->mode = MODE_TITLE; audio_play(SND_MENU); break;
    default: break;
    }
}

static void pause_confirm(GameState *gs) {
    switch (gs->pause_sel) {
    case 0: gs->mode = gs->pause_from; break;
    case 1: gs->difficulty = (gs->difficulty + 1) % NDIFF; audio_play(SND_MENU); break;
    case 2: gs->cheats.inf_credits = !gs->cheats.inf_credits; break;
    case 3: gs->cheats.inf_lives = !gs->cheats.inf_lives; break;
    case 4: gs->cheats.invincible = !gs->cheats.invincible; break;
    case 5: gs->cheats.max_power = !gs->cheats.max_power; break;
    case 6: gs->cheats.alc_lock = (gs->cheats.alc_lock + 1) % 4; break;
    case 7:
        /* jump to the stage shown on the menu (no off-by-one) */
        gs->cheats.stage_select = clampi(gs->cheats.stage_select, 1, NSTAGES);
        gs->run_cheated = true;
        clear_field(gs);
        game_begin_stage(gs, gs->cheats.stage_select);
        break;
    case 8:
        scores_commit(gs);
        gs->mode = MODE_TITLE;
        break;
    default: break;
    }
    if (gs->pause_sel >= 2 && gs->pause_sel <= 7 && cheats_active(&gs->cheats) && gs->mode != MODE_TITLE) gs->run_cheated = true;
}

/* ---------------------------- step --------------------------------- */
void game_step(GameState *gs, const PadInput pads[2], bool menu_confirm) {
    gs->frame++;
    gs->title_t++;
    if (gs->mode == MODE_TITLE) {
        gs->scroll += 0.05f;
        if (menu_confirm) title_confirm(gs);
        update_particles(gs);
        return;
    }
    if (gs->mode == MODE_OPTIONS) {
        gs->scroll += 0.05f;
        if (menu_confirm) options_confirm(gs);
        return;
    }
    if (gs->mode == MODE_PAUSE) {
        if (menu_confirm) pause_confirm(gs);
        return;
    }
    if (gs->mode == MODE_STAGECLEAR || gs->mode == MODE_ENDING || gs->mode == MODE_GAMEOVER) {
        gs->phase_t++;
        gs->scroll += 0.04f;
        update_particles(gs);
        if (gs->mode == MODE_STAGECLEAR && gs->phase_t > 180) {
            int next = gs->stage + 1;
            for (int i = 0; i < 2; i++) if (gs->players[i].active && !gs->players[i].alive && gs->players[i].respawn_t > 0) place_player(gs, i);
            game_begin_stage(gs, next);
        }
        if ((gs->mode == MODE_ENDING || gs->mode == MODE_GAMEOVER) && gs->phase_t == 1) scores_commit(gs);
        if ((gs->mode == MODE_ENDING || gs->mode == MODE_GAMEOVER) && gs->phase_t > 240 && menu_confirm) {
            gs->mode = MODE_TITLE;
        }
        return;
    }

    /* MODE_PLAY */
    PadInput local[2] = { pads[0], pads[1] };
    bool firing = false;
    for (int i = 0; i < 2; i++) {
        Player *p = &gs->players[i];
        if (!p->active) continue;
        PadInput in = local[i];
        if (i == 1 && gs->two_player && (gs->net_role == NET_HOST || gs->net_role == NET_BRIDGE)) {
            if (p->is_remote && gs->has_remote_in) in = gs->remote_in;
            else if (p->is_remote) memset(&in, 0, sizeof(in));
            else ai_wingman(gs, i, &in);
        } else if (gs->attract || p->is_ai) {
            ai_wingman(gs, i, &in);
        }
        if (in.fire) firing = true;
        update_player(gs, i, &in);
    }
    alc_tick(&gs->alc, firing);

    bool boss_phase = gs->boss.active;
    if (!boss_phase) gs->scroll += 0.06f;
    else gs->scroll += 0.015f;
    gs->stage_t++;

    if (!boss_phase && gs->stage_t < gs->stage_len) {
        gs->spawn_t--;
        if (gs->spawn_t <= 0) {
            int alc = game_alc99(gs);
            gs->spawn_t = 128 - alc * 56 / 99 + (int)(gl_rand(gs) % 32u);
            if (gs->spawn_t < 38) gs->spawn_t = 38;
            spawn_wave(gs);
        }
        gs->hazard_t--;
        if (gs->hazard_t <= 0) {
            int st_idx = clampi(gs->stage, 1, NSTAGES) - 1;
            int base = (STAGE_SPECS[st_idx].style == 3) ? 105 : 175;
            gs->hazard_t = base + (int)(gl_rand(gs) % 75u);
            spawn_hazard_wave(gs);
        }
        if ((gs->stage_t % 320) == 0) spawn_ground(gs);
        gs->distro_t--;
        if (gs->distro_t <= 0) {
            gs->distro_t = 60 * 13;
            gs->capsule_cycle = (gs->capsule_cycle + 1) % 8;
            float x = -FIELD_X + 2.5f + gl_randf(gs) * (2.0f * FIELD_X - 5.0f);
            game_spawn_enemy(gs, EK_DISTRO, x, SPAWN_Y);
        }
    } else if (!boss_phase && gs->stage_t == gs->stage_len) {
        game_spawn_boss(gs);
    }

    update_hazards(gs);
    update_enemies(gs);
    tick_wave_cds(gs);
    update_shots(gs);
    update_beams(gs);
    update_boss(gs);
    update_ebul(gs);
    update_items(gs);
    collide_players_enemies(gs);
    update_particles(gs);

    if (!any_player_in_play(gs)) {
        gs->mode = MODE_GAMEOVER;
        gs->phase_t = 0;
        banner(gs, "GAME OVER", 240);
    }
}

/* ---------------------------- screenshots -------------------------- */
void game_setup_screenshot(GameState *gs, const char *scene) {
    if (strcmp(scene, "title") == 0) {
        gs->mode = MODE_TITLE;
        gs->title_t = 90;
        gs->scroll = 3.0f;
        return;
    }
    if (strcmp(scene, "options") == 0) {
        gs->mode = MODE_OPTIONS;
        gs->opt_sel = 5;
        gs->opt_player = 0;
        gs->title_t = 120;
        gs->scroll = 4.0f;
        return;
    }
    gs->cheats.stage_select = 1;
    if (strcmp(scene, "boss") == 0) {
        gs->ship_sel[0] = SHIP_VALKYRIE;
        gs->ship_sel[1] = SHIP_BASTION;
        game_start(gs, true);
        game_begin_stage(gs, 1);
        gs->players[0].x = -3.4f; gs->players[0].y = -9.5f;
        gs->players[1].x =  3.8f; gs->players[1].y = -8.0f;
        gs->players[0].main_level = 4;
        gs->players[1].main_level = 3;
        gs->players[0].sub = 4; gs->players[0].sub_level = 3;
        gs->players[1].sub = 2; gs->players[1].sub_level = 2; gs->players[1].sub_timer = 900;
        gs->players[0].invuln = 0; gs->players[1].invuln = 0;
        gs->players[0].score = 184500; gs->players[1].score = 96200;
        gs->alc.exp = 150; gs->alc.aim = 120; gs->alc.script = 90;
        game_spawn_boss(gs);
        gs->boss.intro = 0;
        gs->boss.y = 6.8f;
        gs->boss.cores_total = 4;
        for (int c = 0; c < 4; c++) {
            gs->boss.cores[c].active = true;
            gs->boss.cores[c].max_hp = 30;
            gs->boss.cores[c].hp = 24;
            gs->boss.cores[c].r = 1.0f;
        }
        for (int t = 0; t < 4; t++) {
            gs->boss.turrets[t].active = true;
            gs->boss.turrets[t].hp = 12;
            gs->boss.turrets[t].fire_t = 40 + t * 15;
        }
        gs->banner_t = 0;
        PadInput pads[2] = { {0, 0, true, true, false}, {0, 0, true, false, false} };
        for (int f = 0; f < 30; f++) game_step(gs, pads, false);
        gs->boss.y = 6.8f;
        gs->boss.sig_kind = 0;
        gs->boss.sig_state = 2;
        gs->boss.sig_t = 28;
        gs->boss.sig_ang = -1.35f;
        gs->boss.sig_ang_vel = 0.012f;
        gs->players[0].weapon_energy = 68.0f;
        gs->players[1].weapon_energy = 82.0f;
        gs->banner_t = 0;
        for (int k = 0; k < 6; k++) {
            float a = -2.0f + 0.45f * (float)k;
            enemy_bullet(gs, gs->boss.x + (float)(k - 3) * 1.8f, gs->boss.y - 2.6f,
                         gs->boss.x + sinf(a) * 10.0f, -12.0f, 0.14f, k % 2, k % 3);
        }
        return;
    }
    /* gameplay: 2P co-op on Stage 1 teal neon grid with interior hazards */
    gs->ship_sel[0] = SHIP_VALKYRIE;
    gs->ship_sel[1] = SHIP_DART;
    game_start(gs, true);
    game_begin_stage(gs, 1);
    gs->players[0].x = -3.4f; gs->players[0].y = -9.5f;
    gs->players[1].x =  3.8f; gs->players[1].y = -7.2f;
    gs->players[0].main_level = 4;
    gs->players[1].main_level = 3;
    gs->players[0].sub = 4; gs->players[0].sub_level = 3;
    gs->players[1].sub = 1; gs->players[1].sub_level = 5; gs->players[1].sub_ammo = 80;
    gs->players[0].invuln = 0; gs->players[1].invuln = 0;
    gs->players[0].score = 76300; gs->players[1].score = 52800;
    gs->alc.exp = 120; gs->alc.aim = 100; gs->alc.script = 40;
    /* Interior playfield hazard blocks */
    game_spawn_hazard(gs, 0, -7.8f,  3.2f, 1.55f, 1.45f);
    game_spawn_hazard(gs, 2,  7.4f, -0.8f, 1.65f, 1.35f);
    game_spawn_hazard(gs, 1,  0.4f,  7.5f, 1.35f, 1.35f);
    static const int kinds[8] = { EK_DUSTER, EK_SIG, EK_UMBER, EK_CARLA, EK_SPINNER, EK_GIZA, EK_TURRET, EK_DISTRO };
    for (int k = 0; k < 8; k++) {
        float x = -9.2f + 2.6f * (float)k;
        float y = 11.2f - 2.2f * (float)(k % 4);
        game_spawn_enemy(gs, kinds[k], x, y);
    }
    drop_item(gs, IT_CHIP, -0.6f, -1.5f, 0);
    drop_item(gs, IT_WEAPON, 6.2f, 4.2f, 4);
    PadInput pads[2] = { {0, 0, true, true, false}, {0, 0, true, true, false} };
    for (int f = 0; f < 16; f++) game_step(gs, pads, false);
    gs->players[0].weapon_energy = 64.0f;
    gs->players[1].weapon_energy = 42.0f;
    gs->banner_t = 0;
    for (int k = 0; k < 12; k++) {
        float x = -9.0f + 1.6f * (float)k;
        enemy_bullet(gs, x, 8.5f - 0.5f * (float)(k % 3), x * 0.6f, -10.0f, 0.12f, k % 2, k % 3);
    }
}
