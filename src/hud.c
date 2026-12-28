#include "glnac.h"
#include <GL/gl.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

/* ---------- Built-in 5x7 Pixel HUD Font (from stomp3d, zero external files) ---------- */
typedef struct { char ch; uint8_t rows[7]; } Glyph5x7;

static const Glyph5x7 FONT_5X7[] = {
    {'A', {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}},
    {'B', {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}},
    {'C', {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}},
    {'D', {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}},
    {'E', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}},
    {'F', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
    {'G', {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}},
    {'H', {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}},
    {'I', {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}},
    {'J', {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}},
    {'K', {0x11,0x12,0x14,0x18,0x14,0x12,0x11}},
    {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
    {'M', {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}},
    {'N', {0x11,0x19,0x15,0x13,0x11,0x11,0x11}},
    {'O', {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}},
    {'P', {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
    {'Q', {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}},
    {'R', {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
    {'S', {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}},
    {'T', {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}},
    {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}},
    {'V', {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}},
    {'W', {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}},
    {'X', {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
    {'Y', {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}},
    {'Z', {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}},
    {'0', {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}},
    {'1', {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
    {'2', {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}},
    {'3', {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E}},
    {'4', {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}},
    {'5', {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
    {'6', {0x0E,0x10,0x10,0x1E,0x11,0x11,0x0E}},
    {'7', {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
    {'8', {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}},
    {'9', {0x0E,0x11,0x11,0x0F,0x01,0x01,0x0E}},
    {'.', {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}},
    {',', {0x00,0x00,0x00,0x00,0x00,0x04,0x08}},
    {':', {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}},
    {'-', {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}},
    {'+', {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}},
    {'/', {0x01,0x02,0x02,0x04,0x08,0x08,0x10}},
    {'!', {0x04,0x04,0x04,0x04,0x04,0x00,0x04}},
    {'%', {0x18,0x19,0x02,0x04,0x08,0x13,0x03}},
    {'[', {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}},
    {']', {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}},
    {'(', {0x02,0x04,0x08,0x08,0x08,0x04,0x02}},
    {')', {0x08,0x04,0x02,0x02,0x02,0x04,0x08}},
    {'*', {0x00,0x04,0x15,0x0E,0x15,0x04,0x00}},
    {'&', {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}},
    {'<', {0x02,0x04,0x08,0x10,0x08,0x04,0x02}},
    {'>', {0x08,0x04,0x02,0x01,0x02,0x04,0x08}},
    {'_', {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}},
    {' ', {0x00,0x00,0x00,0x00,0x00,0x00,0x00}},
};

static const uint8_t *find_glyph(char c) {
    char u = (char)toupper((unsigned char)c);
    size_t n = sizeof(FONT_5X7) / sizeof(FONT_5X7[0]);
    for (size_t i = 0; i < n; i++) if (FONT_5X7[i].ch == u) return FONT_5X7[i].rows;
    return FONT_5X7[n - 1].rows;
}

float hud_text_width(const char *s, float scale) {
    size_t n = s ? strlen(s) : 0;
    return n ? (float)n * 6.0f * scale - scale : 0.0f;
}

/* y is the TOP of the text */
static void text(float x, float y, float scale, float r, float g, float b, float a, const char *s) {
    if (!s || !*s) return;
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    float cx = x;
    for (; *s; s++) {
        const uint8_t *rows = find_glyph(*s);
        for (int row = 0; row < 7; row++) {
            uint8_t bits = rows[row];
            for (int col = 0; col < 5; col++) {
                if (bits & (1u << (4 - col))) {
                    float px = cx + (float)col * scale;
                    float py = y - (float)(row + 1) * scale;
                    glVertex2f(px, py);
                    glVertex2f(px + scale, py);
                    glVertex2f(px + scale, py + scale);
                    glVertex2f(px, py + scale);
                }
            }
        }
        cx += 6.0f * scale;
    }
    glEnd();
}

static void text_shadow(float x, float y, float scale, float r, float g, float b, const char *s) {
    text(x + scale * 0.6f, y - scale * 0.6f, scale, 0.0f, 0.0f, 0.02f, 0.9f, s);
    text(x, y, scale, r, g, b, 1.0f, s);
}

static void text_center(float cx, float y, float scale, float r, float g, float b, const char *s) {
    text_shadow(cx - hud_text_width(s, scale) * 0.5f, y, scale, r, g, b, s);
}

static void rect(float x0, float y0, float x1, float y1, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    glBegin(GL_QUADS);
    glVertex2f(x0, y0); glVertex2f(x1, y0); glVertex2f(x1, y1); glVertex2f(x0, y1);
    glEnd();
}

static void frame_rect(float x0, float y0, float x1, float y1, float r, float g, float b, float a) {
    glColor4f(r, g, b, a);
    glLineWidth(2.0f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(x0, y0); glVertex2f(x1, y0); glVertex2f(x1, y1); glVertex2f(x0, y1);
    glEnd();
}

static void begin_2d(int w, int h) {
    glViewport(0, 0, w, h);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    /* letterbox a 1280x720 virtual canvas */
    float aspect = (float)w / (float)h;
    float vw = 1280.0f, vh = 720.0f;
    if (aspect > 1280.0f / 720.0f) vw = vh * aspect;
    else vh = vw / aspect;
    glOrtho(0, vw, 0, vh, -1, 1);
    glTranslatef((vw - 1280.0f) * 0.5f, (vh - 720.0f) * 0.5f, 0);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
}

static void end_2d(void) {
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glDisable(GL_BLEND);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}

static const char *alc_lock_name(int l) {
    switch (l) {
    case ALC_LOCK_LOW: return "LOW";
    case ALC_LOCK_MID: return "MID";
    case ALC_LOCK_MAX: return "MAX";
    default: return "OFF";
    }
}

static const char *onoff(bool b) { return b ? "ON" : "OFF"; }

/* ---------------- HUD ---------------- */
static void bar(float x, float y, float w, float h, float frac, float r, float g, float b) {
    rect(x, y, x + w, y + h, 0.02f, 0.03f, 0.08f, 0.8f);
    frac = gl_clampf(frac, 0.0f, 1.0f);
    rect(x + 2, y + 2, x + 2 + (w - 4) * frac, y + h - 2, r, g, b, 0.95f);
    frame_rect(x, y, x + w, y + h, 0.6f, 0.85f, 1.0f, 0.8f);
}

static float sub_frac(const Player *p) {
    switch (p->sub) {
    case 1: return (float)p->sub_ammo / (float)(40 + 10 * p->sub_level);
    case 2: return (float)p->sub_timer / (float)(60 * (12 + 3 * p->sub_level));
    case 3: return (float)p->sub_ammo / (float)(16 + 4 * p->sub_level);
    case 6: return (float)p->sub_ammo / (float)(6 + 2 * p->sub_level);
    case 7: return (float)p->sub_ammo / (float)(2 + p->sub_level / 2 > 0 ? 2 + p->sub_level / 2 : 1);
    default: return 1.0f;
    }
}

static void player_block(const GameState *gs, int i, float x, bool right) {
    const Player *p = &gs->players[i];
    char buf[64];
    float pr = i == 0 ? 0.45f : 1.0f;
    float pg = i == 0 ? 0.9f : 0.45f;
    float pb = i == 0 ? 1.0f : 0.85f;
    float w = 310.0f;
    rect(x, 10, x + w, 138, 0.01f, 0.02f, 0.08f, 0.76f);
    frame_rect(x, 10, x + w, 138, pr, pg, pb, 0.9f);
    snprintf(buf, sizeof(buf), "P%d %s", i + 1, SHIP_SPECS[p->ship].name);
    text_shadow(x + 10, 132, 1.7f, pr, pg, pb, buf);
    snprintf(buf, sizeof(buf), "SCORE %08d", p->score);
    text_shadow(x + 10, 112, 2.1f, 1.0f, 1.0f, 1.0f, buf);
    if (gs->cheats.inf_lives) snprintf(buf, sizeof(buf), "LIVES --");
    else snprintf(buf, sizeof(buf), "LIVES %d", p->lives < 0 ? 0 : p->lives);
    text_shadow(x + 10, 92, 1.9f, 0.9f, 0.95f, 1.0f, buf);
    if (gs->cheats.inf_credits) snprintf(buf, sizeof(buf), "CREDITS --");
    else snprintf(buf, sizeof(buf), "CREDITS %d", p->credits);
    text_shadow(x + 165, 92, 1.9f, 0.9f, 0.95f, 1.0f, buf);
    bool is_max = (p->sub_level >= SUB_MAX_LEVEL[p->sub]);
    if (is_max) snprintf(buf, sizeof(buf), "[%d] %s MAX", p->sub, SUB_NAMES[p->sub]);
    else snprintf(buf, sizeof(buf), "[%d] %s LV%d", p->sub, SUB_NAMES[p->sub], p->sub_level);
    text_shadow(x + 10, 72, 1.75f, is_max ? 1.0f : 1.0f, is_max ? 0.95f : 0.85f, is_max ? 0.45f : 0.35f, buf);
    if (gs->cheats.max_power) {
        char cbuf[32];
        snprintf(cbuf, sizeof(cbuf), "[%s] CYCLE", controls_scancode_name(gs->controls.p[i].key[ACT_CYCLE]));
        float cw = hud_text_width(cbuf, 1.55f);
        text_shadow(x + w - cw - 10, 132, 1.55f, 0.45f, 1.0f, 0.75f, cbuf);
    }
    bar(x + 10, 44, w - 20, 10, sub_frac(p), 1.0f, 0.75f, 0.2f);
    /* Separate subweapon capacitor / duty-cycle bar */
    float efrac = gl_clampf(p->weapon_energy / 100.0f, 0.0f, 1.0f);
    float er = 0.20f, eg = 0.90f, eb = 1.0f;
    if (p->weapon_overheat) {
        bool blink = ((gs->frame / 6) & 1) != 0;
        er = 1.0f; eg = blink ? 0.25f : 0.08f; eb = 0.18f;
        text_shadow(x + 10, 38, 1.45f, 1.0f, blink ? 0.35f : 0.15f, 0.20f, "OVERHEAT");
    } else {
        if (efrac < 0.25f) { er = 1.0f; eg = 0.25f; eb = 0.22f; }
        else if (efrac < 0.55f) { er = 1.0f; eg = 0.78f; eb = 0.20f; }
        text_shadow(x + 10, 38, 1.45f, er, eg, eb, "CAP");
    }
    bar(x + 88, 18, w - 98, 12, efrac, er, eg, eb);
    if (!p->alive && p->active) {
        text_shadow(x + 210, 132, 2.0f, 1.0f, 0.3f, 0.3f, p->respawn_t < 0 ? "OUT" : "DOWN");
    }
    (void)right;
}

static void draw_hud(const GameState *gs) {
    char buf[96];
    /* top bar */
    rect(0, 676, 1280, 720, 0.0f, 0.01f, 0.05f, 0.7f);
    text_shadow(20, 712, 2.4f, 0.5f, 0.8f, 1.0f, "1P");
    snprintf(buf, sizeof(buf), "%08d", gs->players[0].score);
    text_shadow(60, 712, 2.4f, 1, 1, 1, buf);
    text_shadow(230, 712, 2.4f, 1.0f, 0.4f, 0.8f, "HI");
    snprintf(buf, sizeof(buf), "%08d", gs->high_score > game_total_score(gs) || gs->run_cheated ? gs->high_score : game_total_score(gs));
    text_shadow(270, 712, 2.4f, 1.0f, 0.9f, 0.4f, buf);
    if (gs->two_player) {
        text_shadow(440, 712, 2.4f, 1.0f, 0.45f, 0.85f, "2P");
        snprintf(buf, sizeof(buf), "%08d", gs->players[1].score);
        text_shadow(480, 712, 2.4f, 1, 1, 1, buf);
    }
    snprintf(buf, sizeof(buf), "STAGE %d %s", gs->stage, STAGE_SPECS[gs->stage - 1].name);
    text_center(760, 712, 2.2f, 0.7f, 0.95f, 1.0f, buf);

    snprintf(buf, sizeof(buf), "%s", DIFF_SPECS[gs->difficulty].name);
    float dw = hud_text_width(buf, 2.2f);
    rect(1258 - dw - 12, 686, 1262, 714, 0.05f, 0.1f, 0.25f, 0.8f);
    text_shadow(1252 - dw, 710, 2.2f, 0.6f, 1.0f, 0.7f, buf);

    if (gs->run_cheated || cheats_active(&gs->cheats)) {
        rect(1258 - dw - 110, 686, 1252 - dw - 8, 714, 0.5f, 0.05f, 0.1f, 0.85f);
        text_shadow(1258 - dw - 102, 710, 2.2f, 1.0f, 0.85f, 0.3f, "[CHEAT]");
    }

    /* ALC bar */
    int alc = game_alc99(gs);
    text_shadow(560, 690, 2.0f, 1.0f, 0.45f, 0.35f, "ALC");
    float bx = 604, bw = 200;
    rect(bx, 674, bx + bw, 688, 0.05f, 0.02f, 0.05f, 0.8f);
    for (int k = 0; k < 20; k++) {
        if (k * 5 >= alc) break;
        float f = (float)k / 20.0f;
        rect(bx + 2 + (float)k * (bw - 4) / 20.0f, 676, bx + (float)(k + 1) * (bw - 4) / 20.0f - 1, 686,
             0.3f + 0.7f * f, 0.9f - 0.7f * f, 0.3f, 0.95f);
    }
    frame_rect(bx, 674, bx + bw, 688, 1.0f, 0.5f, 0.4f, 0.8f);
    snprintf(buf, sizeof(buf), "%02d", alc);
    text_shadow(bx + bw + 8, 690, 2.0f, 1.0f, 0.6f, 0.4f, buf);
    if (gs->cheats.alc_lock != ALC_LOCK_OFF) {
        snprintf(buf, sizeof(buf), "LOCK %s", alc_lock_name(gs->cheats.alc_lock));
        text_shadow(bx + bw + 40, 690, 1.8f, 1.0f, 0.8f, 0.3f, buf);
    }

    player_block(gs, 0, 16, false);
    if (gs->two_player) player_block(gs, 1, 1280 - 326, true);

    /* boss timer / cores */
    if (gs->boss.active) {
        int cores = 0;
        for (int c = 0; c < MAX_CORES; c++) if (gs->boss.cores[c].active) cores++;
        snprintf(buf, sizeof(buf), "CORES %d  TIME %02d", cores, gs->boss.time_left / 60);
        text_center(640, 668, 2.4f, 1.0f, 0.5f, 0.6f, buf);
    }

    if (gs->banner_t > 0) {
        float a = gs->banner_t < 30 ? (float)gs->banner_t / 30.0f : 1.0f;
        float w = hud_text_width(gs->banner, 4.0f);
        rect(640 - w * 0.5f - 20, 440, 640 + w * 0.5f + 20, 490, 0.0f, 0.02f, 0.1f, 0.65f * a);
        text_center(640, 482, 4.0f, 0.6f, 0.95f, 1.0f, gs->banner);
    }
    if (gs->popup_t > 0) {
        text_center(640, 200, 2.4f, 1.0f, 0.95f, 0.5f, gs->popup);
    }
    if (gs->net_role != NET_NONE) {
        snprintf(buf, sizeof(buf), "NET %s", gs->net_status);
        text_shadow(20, 668, 1.8f, 0.6f, 1.0f, 0.8f, buf);
    }
    if (gs->mode == MODE_GAMEOVER) text_center(640, 400, 7.0f, 1.0f, 0.3f, 0.35f, "GAME OVER");
    if (gs->mode == MODE_ENDING) {
        text_center(640, 420, 6.0f, 0.6f, 0.95f, 1.0f, "MISSION COMPLETE");
        text_center(640, 360, 3.0f, 1.0f, 0.9f, 0.5f, "THE OMEGA CITADEL HAS FALLEN");
    }
    if ((gs->mode == MODE_GAMEOVER || gs->mode == MODE_ENDING) && gs->new_high)
        text_center(640, 310, 3.0f, 1.0f, 0.85f, 0.3f, "NEW HIGH SCORE");
}

/* ---------------- pause ---------------- */
static void draw_pause(const GameState *gs) {
    char buf[80];
    rect(0, 0, 1280, 720, 0.0f, 0.0f, 0.05f, 0.86f);
    rect(390, 120, 890, 620, 0.01f, 0.03f, 0.12f, 0.92f);
    frame_rect(390, 120, 890, 620, 0.3f, 0.8f, 1.0f, 1.0f);
    text_center(640, 600, 4.5f, 0.6f, 0.95f, 1.0f, "PAUSE");
    const Cheats *c = &gs->cheats;
    for (int i = 0; i < 9; i++) {
        float y = 552.0f - (float)i * 42.0f;
        switch (i) {
        case 0: snprintf(buf, sizeof(buf), "RESUME"); break;
        case 1: snprintf(buf, sizeof(buf), "DIFFICULTY         %s", DIFF_SPECS[gs->difficulty].name); break;
        case 2: snprintf(buf, sizeof(buf), "INFINITE CREDITS   %s", onoff(c->inf_credits)); break;
        case 3: snprintf(buf, sizeof(buf), "INFINITE LIVES     %s", onoff(c->inf_lives)); break;
        case 4: snprintf(buf, sizeof(buf), "INVINCIBILITY      %s", onoff(c->invincible)); break;
        case 5: snprintf(buf, sizeof(buf), "MAX POWER          %s", onoff(c->max_power)); break;
        case 6: snprintf(buf, sizeof(buf), "ALC LOCK           %s", alc_lock_name(c->alc_lock)); break;
        case 7: snprintf(buf, sizeof(buf), "STAGE SELECT       %d", c->stage_select); break;
        default: snprintf(buf, sizeof(buf), "QUIT TO TITLE"); break;
        }
        bool sel = (gs->pause_sel == i);
        if (sel) {
            rect(410, y - 28, 870, y + 6, 0.1f, 0.35f, 0.7f, 0.55f);
            text_shadow(420, y, 2.6f, 1.0f, 0.95f, 0.4f, ">");
        }
        text_shadow(450, y, 2.6f, sel ? 1.0f : 0.75f, sel ? 1.0f : 0.9f, 1.0f, buf);
    }
    text_center(640, 150, 1.8f, 0.6f, 0.8f, 1.0f, "UP/DOWN SELECT   LEFT/RIGHT CHANGE   Z/ENTER CONFIRM");
}

/* ---------------- title: Zanac Neo style logo ---------------- */
typedef struct { float x, y; } P2;

static void poly(const P2 *pts, int n, float ox, float oy, float sx, float sy) {
    glBegin(GL_POLYGON);
    for (int i = 0; i < n; i++) glVertex2f(ox + pts[i].x * sx, oy + pts[i].y * sy);
    glEnd();
}

static void poly_outline(const P2 *pts, int n, float ox, float oy, float sx, float sy) {
    glBegin(GL_LINE_LOOP);
    for (int i = 0; i < n; i++) glVertex2f(ox + pts[i].x * sx, oy + pts[i].y * sy);
    glEnd();
}

/* Angular glyphs in a 10x14 box */
static const P2 L_G[] = { {9,14},{1,14},{0,12},{0,2},{1,0},{9,0},{10,2},{10,7},{5,7},{5,5},{7,5},{7,3},{3,3},{3,11},{9,11} };
static const P2 L_L[] = { {0,14},{3,14},{3,3},{10,3},{10,0},{0,0} };
static const P2 L_N[] = { {0,0},{0,14},{3,14},{7,6},{7,14},{10,14},{10,0},{7,0},{3,8},{3,0} };
static const P2 L_A[] = { {0,0},{3.5f,14},{6.5f,14},{10,0},{7,0},{6.3f,3},{3.7f,3},{3,0} };
static const P2 L_C[] = { {10,14},{1,14},{0,12},{0,2},{1,0},{10,0},{10,3},{3,3},{3,11},{10,11} };

static void logo_letter(const P2 *pts, int n, float ox, float oy, float s) {
    /* glow */
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    for (int k = 3; k >= 1; k--) {
        glColor4f(0.2f, 0.8f, 1.0f, 0.10f);
        glLineWidth((float)k * 4.0f);
        poly_outline(pts, n, ox, oy, s, s);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    /* translucent icy fill with vertical gradient feel: two stacked draws */
    glColor4f(0.45f, 0.78f, 0.95f, 0.55f);
    poly(pts, n, ox, oy, s, s);
    glColor4f(0.75f, 0.95f, 1.0f, 1.0f);
    glLineWidth(3.0f);
    poly_outline(pts, n, ox, oy, s, s);
}

static void draw_logo(float cx, float top, float t) {
    const P2 *letters[5] = { L_G, L_L, L_N, L_A, L_C };
    const int counts[5] = {
        (int)(sizeof(L_G) / sizeof(L_G[0])), (int)(sizeof(L_L) / sizeof(L_L[0])),
        (int)(sizeof(L_N) / sizeof(L_N[0])), (int)(sizeof(L_A) / sizeof(L_A[0])),
        (int)(sizeof(L_C) / sizeof(L_C[0]))
    };
    float s = 9.4f;
    float lw = 10.0f * s, gap = 2.1f * s;
    float total = 5.0f * lw + 4.0f * gap;
    float x = cx - total * 0.5f;
    float y = top - 14.0f * s;
    /* back plate */
    glColor4f(0.02f, 0.06f, 0.2f, 0.55f);
    glBegin(GL_POLYGON);
    glVertex2f(x - 44, y - 16); glVertex2f(x + total + 26, y - 16);
    glVertex2f(x + total + 52, y + 14.0f * s + 18); glVertex2f(x - 18, y + 14.0f * s + 18);
    glEnd();
    for (int i = 0; i < 5; i++) {
        logo_letter(letters[i], counts[i], x + (float)i * (lw + gap), y, s);
    }
    /* crimson sub emblem "NEO 3D" (centered cleanly inside ribbon, zero overhang) */
    const char *badge = "NEO 3D";
    float bscale = 3.8f;
    float bw = hud_text_width(badge, bscale);
    float pad = 22.0f;
    float rw = bw + pad * 2.0f;
    float ex = cx + total * 0.5f - rw + 8.0f;
    float ey = y - 40.0f;
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glColor4f(1.0f, 0.2f, 0.4f, 0.25f);
    glLineWidth(10.0f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(ex - 10, ey - 6); glVertex2f(ex + rw - 10, ey - 6);
    glVertex2f(ex + rw + 6, ey + 36); glVertex2f(ex + 6, ey + 36);
    glEnd();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glColor4f(0.76f, 0.05f, 0.18f, 0.96f);
    glBegin(GL_POLYGON);
    glVertex2f(ex - 10, ey - 6); glVertex2f(ex + rw - 10, ey - 6);
    glVertex2f(ex + rw + 6, ey + 36); glVertex2f(ex + 6, ey + 36);
    glEnd();
    glColor4f(1.0f, 0.82f, 0.90f, 1.0f);
    glLineWidth(2.5f);
    glBegin(GL_LINE_LOOP);
    glVertex2f(ex - 10, ey - 6); glVertex2f(ex + rw - 10, ey - 6);
    glVertex2f(ex + rw + 6, ey + 36); glVertex2f(ex + 6, ey + 36);
    glEnd();
    text(ex + pad - 2.0f, ey + 29.0f, bscale, 1.0f, 0.95f, 0.97f, 1.0f, badge);
    (void)t;
}

static void draw_title(const GameState *gs) {
    char buf[96];
    float t = (float)gs->title_t;
    draw_logo(640, 694, t);
    text_center(640, 508, 2.0f, 0.6f, 0.85f, 1.0f, "CEL-SHADED ORBITAL STRIKE");

    /* Selected ship caption directly under the front-and-center 3D ship showcase */
    int shown_p = (gs->title_sel == 3) ? 1 : 0;
    int shown = gs->ship_sel[shown_p];
    snprintf(buf, sizeof(buf), "P%d  %s - %s", shown_p + 1, SHIP_SPECS[shown].name, SHIP_SPECS[shown].role);
    text_center(640, 344, 2.0f, shown_p == 1 ? 1.0f : 0.72f, shown_p == 1 ? 0.68f : 0.95f, 1.0f, buf);

    /* Generous-width 7-item main menu (cheats moved cleanly to OPTIONS) */
    float x0 = 330.0f, x1 = 950.0f;
    rect(x0, 118.0f, x1, 326.0f, 0.0f, 0.02f, 0.10f, 0.88f);
    frame_rect(x0, 118.0f, x1, 326.0f, 0.25f, 0.75f, 1.0f, 0.95f);

    for (int i = 0; i < 7; i++) {
        float y = 312.0f - (float)i * 27.5f;
        const char *label = "";
        const char *val = "";
        switch (i) {
        case 0: label = "GAME START"; break;
        case 1: label = "2P CO-OP"; break;
        case 2: label = "P1 SHIP";    val = SHIP_SPECS[gs->ship_sel[0]].name; break;
        case 3: label = "P2 SHIP";    val = SHIP_SPECS[gs->ship_sel[1]].name; break;
        case 4: label = "DIFFICULTY"; val = DIFF_SPECS[gs->difficulty].name; break;
        case 5: label = "OPTIONS";    val = cheats_active(&gs->cheats) ? "CONTROLS + CHEATS*" : "CONTROLS / CHEATS"; break;
        default: label = "QUIT"; break;
        }
        bool sel = gs->title_sel == i;
        if (sel) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            rect(x0 + 10, y - 20, x1 - 10, y + 4, 0.05f, 0.32f, 0.65f, 0.50f);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            text_shadow(x0 + 20, y, 2.4f, 1.0f, 0.92f, 0.35f, ">");
        }
        text_shadow(x0 + 48, y, 2.4f, sel ? 1.0f : 0.62f, sel ? 1.0f : 0.88f, 1.0f, label);
        if (val[0]) {
            text_shadow(x0 + 286, y, 2.4f,
                        sel ? 1.0f : 0.72f,
                        (i == 5 && cheats_active(&gs->cheats)) ? 0.85f : (sel ? 0.96f : 0.90f),
                        (i == 5 && cheats_active(&gs->cheats)) ? 0.35f : 1.0f,
                        val);
        }
    }

    snprintf(buf, sizeof(buf), "HI-SCORE %08d", gs->high_score);
    text_shadow(28, 700, 2.2f, 1.0f, 0.9f, 0.4f, buf);

    if (((int)t / 30) & 1) text_center(640, 102, 1.9f, 0.9f, 0.95f, 1.0f, "PRESS Z / ENTER TO SELECT");
    text_center(640, 74, 1.65f, 0.55f, 0.75f, 0.95f, "UP/DOWN MOVE   LEFT/RIGHT CHANGE   OPTIONS FOR KEY & GAMEPAD REMAP   F11 FULLSCREEN");
    text_center(640, 50, 2.1f, 0.75f, 0.9f, 1.0f, "PRODUCED BY GROK");
    text_center(640, 26, 2.1f, 1.0f, 0.55f, 0.7f, "PRESENTED BY ODGERZ");
    if (gs->net_role != NET_NONE) {
        snprintf(buf, sizeof(buf), "NET %s", gs->net_status);
        text_shadow(28, 676, 1.8f, 0.6f, 1.0f, 0.8f, buf);
    }
}

/* ---------------- OPTIONS: controls/gamepad remap + tucked-away cheats ---------------- */
static void draw_options(const GameState *gs) {
    char buf[96];
    char jbuf[32];
    const Cheats *c = &gs->cheats;
    const PlayerControls *pc = &gs->controls.p[gs->opt_player & 1];

    text_center(640, 692, 4.0f, 0.65f, 0.95f, 1.0f, "OPTIONS");
    text_center(640, 656, 1.8f, 0.55f, 0.80f, 0.98f, "KEYBOARD / GAMEPAD / ARCADE STICK REMAPPING & CHEATS");

    float x0 = 210.0f, x1 = 1070.0f;
    rect(x0, 58.0f, x1, 636.0f, 0.0f, 0.02f, 0.10f, 0.91f);
    frame_rect(x0, 58.0f, x1, 636.0f, 0.25f, 0.78f, 1.0f, 0.95f);

    /* Section 1 header: CONTROLS */
    text_shadow(x0 + 24, 624.0f, 2.0f, 0.40f, 0.92f, 1.0f, "CONTROLS (ENTER TO REMAP KEY OR PAD/STICK)");
    text_shadow(x0 + 360, 600.0f, 1.7f, 0.55f, 0.75f, 0.95f, "KEYBOARD");
    text_shadow(x0 + 640, 600.0f, 1.7f, 0.55f, 0.75f, 0.95f, "PAD / STICK");

    for (int i = 0; i <= 9; i++) {
        float y = 576.0f - (float)i * 27.0f;
        bool sel = (gs->opt_sel == i);
        if (sel) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            rect(x0 + 10, y - 19, x1 - 10, y + 4, 0.06f, 0.34f, 0.68f, 0.52f);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            text_shadow(x0 + 18, y, 2.1f, 1.0f, 0.92f, 0.35f, ">");
        }
        if (i == 0) {
            text_shadow(x0 + 44, y, 2.1f, sel ? 1.0f : 0.70f, sel ? 1.0f : 0.90f, 1.0f, "EDIT PLAYER");
            snprintf(buf, sizeof(buf), "< PLAYER %d >", gs->opt_player + 1);
            text_shadow(x0 + 360, y, 2.1f, 1.0f, 0.90f, 0.45f, buf);
        } else if (i >= 1 && i <= ACT_COUNT) {
            int act = i - 1;
            text_shadow(x0 + 44, y, 2.1f, sel ? 1.0f : 0.70f, sel ? 1.0f : 0.90f, 1.0f, ACTION_NAMES[act]);
            if (pc->alt_key[act] != 0)
                snprintf(buf, sizeof(buf), "%s / %s",
                         controls_scancode_name(pc->key[act]),
                         controls_scancode_name(pc->alt_key[act]));
            else
                snprintf(buf, sizeof(buf), "%s", controls_scancode_name(pc->key[act]));
            text_shadow(x0 + 360, y, 2.1f, sel ? 1.0f : 0.85f, sel ? 1.0f : 0.95f, 1.0f, buf);
            controls_format_joy(&pc->joy[act], jbuf, sizeof(jbuf));
            text_shadow(x0 + 640, y, 2.1f, sel ? 0.55f : 0.45f, 1.0f, sel ? 0.85f : 0.75f, jbuf);
        } else {
            text_shadow(x0 + 44, y, 2.1f, sel ? 1.0f : 0.85f, sel ? 0.95f : 0.75f, 0.45f, "RESET CONTROLS TO DEFAULTS");
        }
    }

    /* Divider + Section 2 header: CHEATS (tucked at the bottom of OPTIONS) */
    rect(x0 + 18, 304.0f, x1 - 18, 306.0f, 0.25f, 0.65f, 0.95f, 0.55f);
    text_shadow(x0 + 24, 294.0f, 2.0f, 1.0f, 0.55f, 0.45f, "CHEATS (DISABLES LEGIT HI-SCORE)");

    for (int i = 10; i <= 16; i++) {
        float y = 266.0f - (float)(i - 10) * 28.0f;
        bool sel = (gs->opt_sel == i);
        if (sel) {
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            rect(x0 + 10, y - 19, x1 - 10, y + 4, 0.06f, 0.34f, 0.68f, 0.52f);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            text_shadow(x0 + 18, y, 2.1f, 1.0f, 0.92f, 0.35f, ">");
        }
        const char *label = "";
        const char *val = "";
        switch (i) {
        case 10: label = "INFINITE CREDITS"; val = onoff(c->inf_credits); break;
        case 11: label = "INFINITE LIVES";   val = onoff(c->inf_lives); break;
        case 12: label = "INVINCIBILITY";    val = onoff(c->invincible); break;
        case 13: label = "MAX POWER";        val = c->max_power ? "ON (CYCLE KEY ACTIVE)" : "OFF"; break;
        case 14: label = "ALC LOCK";         val = alc_lock_name(c->alc_lock); break;
        case 15:
            label = "STAGE SELECT";
            snprintf(buf, sizeof(buf), "%d - %s", c->stage_select, STAGE_SPECS[c->stage_select - 1].name);
            val = buf;
            break;
        default: label = "BACK TO TITLE"; break;
        }
        text_shadow(x0 + 44, y, 2.1f, sel ? 1.0f : 0.72f, sel ? 1.0f : 0.88f, 1.0f, label);
        if (val[0]) {
            bool on = (i == 10 && c->inf_credits) || (i == 11 && c->inf_lives) ||
                      (i == 12 && c->invincible)  || (i == 13 && c->max_power) ||
                      (i == 14 && c->alc_lock != ALC_LOCK_OFF);
            text_shadow(x0 + 360, y, 2.1f, on ? 1.0f : 0.75f, on ? 0.88f : 0.92f, on ? 0.35f : 1.0f, val);
        }
    }

    text_center(640, 36.0f, 1.75f, 0.60f, 0.82f, 1.0f, "UP/DOWN SELECT   LEFT/RIGHT CHANGE   ENTER REMAP/TOGGLE   ESC BACK & SAVE");

    /* Modal capture overlay while remapping a key or controller button/stick */
    if (gs->remap_wait) {
        rect(0, 0, 1280, 720, 0.0f, 0.0f, 0.04f, 0.72f);
        rect(300, 290, 980, 430, 0.02f, 0.05f, 0.16f, 0.96f);
        frame_rect(300, 290, 980, 430, 1.0f, 0.88f, 0.30f, 1.0f);
        snprintf(buf, sizeof(buf), "REMAP P%d : %s", gs->opt_player + 1,
                 ACTION_NAMES[gs->remap_action >= 0 && gs->remap_action < ACT_COUNT ? gs->remap_action : 0]);
        text_center(640, 404, 2.8f, 1.0f, 0.92f, 0.38f, buf);
        text_center(640, 358, 2.1f, 0.85f, 0.96f, 1.0f, "PRESS ANY KEY, GAMEPAD BUTTON, OR ARCADE STICK");
        text_center(640, 322, 1.8f, 0.65f, 0.80f, 0.95f, "PRESS ESC TO CANCEL");
    }
}

void hud_draw(const GameState *gs, int win_w, int win_h) {
    begin_2d(win_w, win_h);
    if (gs->mode == MODE_TITLE) draw_title(gs);
    else if (gs->mode == MODE_OPTIONS) draw_options(gs);
    else {
        draw_hud(gs);
        if (gs->mode == MODE_PAUSE) draw_pause(gs);
    }
    end_2d();
}
