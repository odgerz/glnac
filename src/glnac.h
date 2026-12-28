#ifndef GLNAC_H
#define GLNAC_H

#define _POSIX_C_SOURCE 200809L
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GLNAC_VERSION      "1.1.0"
#define GLNAC_WINDOW_TITLE "GLNAC NEO 3D"

#define TICK_DT      (1.0f / 60.0f)
#define FIELD_X      12.0f     /* playfield half width */
#define FIELD_TOP    17.0f
#define FIELD_BOT   (-15.0f)
#define CAM_CY        0.6f     /* top-down orthographic camera center Y */
#define CAM_HALF_H   15.6f     /* visible Y is [CAM_CY - CAM_HALF_H, CAM_CY + CAM_HALF_H] = [-15.0, +16.2] */
#define CAM_VIS_TOP  (CAM_CY + CAM_HALF_H)
#define CAM_VIS_BOT  (CAM_CY - CAM_HALF_H)
#define ENEMY_VIS_TOP (CAM_VIS_TOP - 0.8f) /* enemies must enter visible playfield before targeting/damage */
#define SPAWN_Y      (FIELD_TOP + 3.5f)  /* strictly above visible top */

#define NSTAGES      8
#define NSHIPS       3
#define NDIFF        4
#define MAX_ENEMIES  64
#define MAX_PSHOTS   128
#define MAX_EBUL     320
#define MAX_ITEMS    24
#define MAX_PARTS    512
#define MAX_HAZARDS  16
#define MAX_CORES    6
#define MAX_BTUR     4

typedef enum { SHIP_VALKYRIE = 0, SHIP_DART = 1, SHIP_BASTION = 2 } ShipId;
typedef enum { DIFF_KITTEN = 0, DIFF_HUMAN = 1, DIFF_MANIAC = 2, DIFF_ULTRA = 3 } DiffId;
typedef enum { ALC_LOCK_OFF = 0, ALC_LOCK_LOW = 1, ALC_LOCK_MID = 2, ALC_LOCK_MAX = 3 } AlcLock;

typedef enum {
    MODE_TITLE = 0, MODE_OPTIONS, MODE_PLAY, MODE_PAUSE, MODE_STAGECLEAR, MODE_GAMEOVER, MODE_ENDING
} GameMode;

typedef enum {
    EK_NONE = 0, EK_DUSTER, EK_SIG, EK_UMBER, EK_FORMATION, EK_SPINNER, EK_LOGA,
    EK_CARLA, EK_GIZA, EK_SART, EK_TURRET, EK_DISTRO, EK_BOX
} EnemyKind;

typedef enum { IT_CHIP = 0, IT_WEAPON, IT_LANDER } ItemKind;

typedef enum { NET_NONE = 0, NET_HOST, NET_JOIN, NET_BRIDGE } NetRole;

/* Remappable control actions (per player) */
typedef enum {
    ACT_UP = 0,
    ACT_DOWN,
    ACT_LEFT,
    ACT_RIGHT,
    ACT_FIRE,
    ACT_SUB,
    ACT_CYCLE,
    ACT_PAUSE,
    ACT_COUNT
} ControlAction;

typedef enum {
    JOY_BIND_NONE = 0,
    JOY_BIND_BUTTON,
    JOY_BIND_AXIS_NEG,
    JOY_BIND_AXIS_POS,
    JOY_BIND_HAT
} JoyBindKind;

typedef struct {
    int kind;     /* JoyBindKind */
    int index;    /* button index, axis index, or hat index */
    int value;    /* hat mask for JOY_BIND_HAT */
} JoyBind;

typedef struct {
    int     key[ACT_COUNT];     /* primary SDL_Scancode (as int) */
    int     alt_key[ACT_COUNT]; /* secondary SDL_Scancode (0 = none) */
    JoyBind joy[ACT_COUNT];     /* gamepad / arcade-stick binding */
} PlayerControls;

typedef struct {
    PlayerControls p[2];
} ControlConfig;

typedef struct {
    bool inf_credits;
    bool inf_lives;
    bool invincible;
    bool max_power;
    int  alc_lock;      /* AlcLock */
    int  stage_select;  /* 1..8 */
} Cheats;

typedef struct {
    int  exp, aim, script;
    int  shots_fast, shots_slow;
    int  spawns, kills, shots_since_kill;
    int  calm_frames;
} ALC;

typedef struct {
    bool  active;       /* participating in this run */
    bool  alive;
    int   ship;         /* ShipId */
    float x, y;
    float vx, vy;
    int   dirx, diry;   /* last movement direction for weapon 0 */
    int   lives;
    int   credits;
    int   score;
    int   main_level;   /* 0..5, 6 = SUPER */
    int   main_power;
    int   chips;
    bool  chip_route_ok;
    int   sub;          /* 0..7 */
    int   sub_level;
    int   sub_ammo;
    int   sub_timer;
    int   sub_cool;
    int   main_cool;
    int   invuln;
    int   respawn_t;
    int   shield;       /* bastion bumper */
    int   shield_regen;
    int   rapid_level;
    float bank;         /* visual roll */
    int   flash;
    bool  is_ai;
    bool  is_remote;
    int   fire_anim;
    int   beam_t;       /* frames the turbo / bending beam stays lit */
    int   beam_kind;    /* 1 turbo laser, 4 bending plasma */
    float beam_tx, beam_ty; /* bending plasma latch point */
    int   beam_drain;
    bool  prev_cycle;   /* edge detector for weapon cycle */
    float weapon_energy;   /* 0..100 subweapon duty-cycle capacitor */
    bool  weapon_overheat; /* true during overheat lockout until >= 25 */
    bool  sub_firing_tick; /* true if subweapon fired this tick */
} Player;

typedef struct {
    bool  active;
    int   kind;
    float x, y, z;
    float vx, vy;
    int   hp, max_hp;
    int   t;
    int   flash;
    float r;
    bool  ground;
    int   num;          /* distro number / box contents */
    int   hits;
    int   phase;
    float ox;
    int   fire_t;
    int   score;
    int   wave_cd;      /* plasma-wave per-enemy hit cooldown */
} Enemy;

typedef struct {
    bool  active;
    int   style;        /* 0 circuit pylon, 1 asteroid rock, 2 trench block */
    float x, y;
    float vy;
    float hw, hh;       /* half-width, half-height for collision */
    float rot;
    int   t;
} Hazard;

typedef struct {
    bool  active;
    int   kind;     /* 0 main, 1..8 = sub weapon index+1, 9 missile, 10 orb */
    int   owner;
    float x, y;
    float vx, vy;
    float r;
    int   dmg;
    int   life;
    int   pierce;
    int   target;
    float ang;
    int   t;
    float cr, cg, cb;
    int   lv;       /* weapon upgrade level for progressive visuals */
} PShot;

typedef struct {
    bool  active;
    float x, y;
    float vx, vy;
    float r;
    int   style;    /* 0 orb, 1 needle */
    int   color;    /* 0 magenta, 1 orange, 2 cyan, 3 toxic green, 4 crimson, 5 white */
    int   kind;     /* 0 normal, 1 shootable boss missile, 2 boss plasma wave, 3 molten flank, 4 orbital/nova */
    int   hp;
    int   t;
} EBul;

typedef struct {
    bool  active;
    int   kind;
    float x, y;
    float vy;
    int   num;
    int   t;
} Item;

typedef struct {
    bool  active;
    float x, y, z;
    float vx, vy, vz;
    int   life, max_life;
    float size;
    float cr, cg, cb;
} Particle;

typedef struct {
    bool  active;
    float x, y;
    int   hp, max_hp;
    float r;
    int   flash;
    int   last_hit;     /* player who last damaged it */
    int   wave_cd;
} Core;

typedef struct {
    bool  active;
    float x, y;
    int   hp;
    int   flash;
    int   fire_t;
    int   last_hit;
    int   wave_cd;
} BTurret;

typedef struct {
    bool  active;
    float x, y;
    int   t;
    int   time_left;   /* frames */
    int   cores_total;
    int   bonus;
    Core  cores[MAX_CORES];
    BTurret turrets[MAX_BTUR];
    int   intro;
    /* Unique signature boss weapon state */
    int   sig_kind;    /* 0..6 weapon type (Stage 8 cycles via sig_phase) */
    int   sig_state;   /* 0 idle, 1 telegraph, 2 active */
    int   sig_t;       /* countdown timer for telegraph/active */
    int   sig_cd;      /* cooldown until next signature attack */
    int   sig_phase;   /* Stage 8 Omega Citadel phase counter */
    float sig_x, sig_y;
    float sig_ang;
    float sig_ang_vel;
    float sig_r;
} Boss;

typedef struct {
    /* per-player input for one tick */
    int  dx, dy;       /* -1..1 */
    bool fire;
    bool sub;
    bool cycle_weapon; /* cycles sub-weapon when MAX POWER cheat is active */
} PadInput;

typedef struct {
    GameMode mode;
    GameMode pause_from;
    int   two_player;     /* local co-op or net co-op */
    int   difficulty;
    int   ship_sel[2];
    Cheats cheats;
    ControlConfig controls;
    bool  run_cheated;
    bool  quit_requested;

    Player   players[2];
    ALC      alc;
    Enemy    enemies[MAX_ENEMIES];
    Hazard   hazards[MAX_HAZARDS];
    PShot    shots[MAX_PSHOTS];
    EBul     ebul[MAX_EBUL];
    Item     items[MAX_ITEMS];
    Particle parts[MAX_PARTS];
    Boss     boss;

    int   stage;          /* 1..8 */
    int   stage_t;
    int   stage_len;      /* frames of scrolling before boss */
    float scroll;
    int   spawn_t;
    int   hazard_t;
    int   kills_total;
    int   kills_since_box;
    int   box_wave;
    int   capsule_cycle;
    int   distro_t;
    int   frame;
    int   phase_t;
    float shake;
    int   banner_t;
    char  banner[48];
    int   popup_t;
    char  popup[32];
    float popup_x, popup_y;
    uint32_t rng;
    int   high_score;
    int   cheat_high;
    bool  new_high;
    int   title_sel;
    int   opt_sel;
    int   opt_player;     /* 0 = P1, 1 = P2 in Options remapping */
    bool  remap_wait;     /* true while waiting for key/gamepad press */
    int   remap_action;   /* ControlAction being rebound */
    int   pause_sel;
    int   title_t;
    int   continues;
    bool  attract;

    NetRole net_role;
    bool  net_connected;
    char  net_status[64];
    PadInput remote_in;
    bool  has_remote_in;
    bool  snapshot_seen;
} GameState;

typedef struct {
    NetRole role;
    int     listen_fd;
    int     peer_fd;
    bool    is_unix;
    char    unix_path[256];
    char    bind_host[128];
    int     port;
    bool    connecting;
    bool    connected;
    char    rx_buf[32768];
    size_t  rx_len;
    float   tx_accum;
    float   retry_accum;
    char    status[64];
    char    tx_buf[65536]; /* outbound queue, flushed across polls */
    size_t  tx_len;
    size_t  tx_off;
} NetContext;

typedef struct {
    const char *name;
    const char *role;
    float speed;
    float hit_r;
    float sub_cool_mul;
    int   shield;
} ShipSpec;

typedef struct {
    const char *name;
    int   alc_floor;   /* 0..99 */
    int   alc_ceil;
    float bullet_speed;
    float hp_mul;
    int   lives;
    int   credits;
} DiffSpec;

typedef struct {
    const char *name;
    float sky[3];
    float floor_a[3];
    float floor_b[3];
    float wall[3];
    float accent[3];   /* per-stage neon grid color */
    int   style;       /* 0..7 stage theme */
} StageSpec;

extern const ShipSpec  SHIP_SPECS[NSHIPS];
extern const DiffSpec  DIFF_SPECS[NDIFF];
extern const StageSpec STAGE_SPECS[NSTAGES];
extern const char *SUB_NAMES[8];
extern const int   SUB_MAX_LEVEL[8];
extern const char *ACTION_NAMES[ACT_COUNT];

/* sim.c */
float gl_clampf(float v, float lo, float hi);
uint32_t gl_rand(GameState *gs);
float gl_randf(GameState *gs);
int   alc_rank_raw(const ALC *a);
int   game_alc99(const GameState *gs);
void  alc_shot(ALC *a, bool rapid);
void  alc_spawn(ALC *a);
void  alc_kill(ALC *a);
void  alc_took_weapon(ALC *a, bool changed);
void  alc_base_beaten(ALC *a);
void  alc_base_escaped(ALC *a);
void  alc_ground_broken(ALC *a);
void  alc_ground_escaped(ALC *a);
void  alc_sart_shot(ALC *a);
void  alc_died(ALC *a);
void  alc_tick(ALC *a, bool firing);
bool  cheats_active(const Cheats *c);
void  game_init(GameState *gs, uint32_t seed);
void  game_start(GameState *gs, bool two_player);
void  game_begin_stage(GameState *gs, int stage);
void  game_step(GameState *gs, const PadInput pads[2], bool menu_confirm);
void  game_menu_move(GameState *gs, int dir, int horiz);
void  game_menu_back(GameState *gs);
void  game_toggle_pause(GameState *gs);
void  game_add_score(GameState *gs, int player, int pts);
int   game_total_score(const GameState *gs);
void  game_collect_weapon(GameState *gs, int player, int n);
void  game_cycle_weapon(GameState *gs, int player, int dir);
void  game_collect_chip(GameState *gs, int player);
bool  game_fire_sub(GameState *gs, int player);
void  game_fire_main(GameState *gs, int player);
void  game_spawn_boss(GameState *gs);
bool  enemy_on_screen(const Enemy *e);
void  game_hurt_enemy(GameState *gs, int idx, int dmg, int owner);
void  game_kill_player(GameState *gs, int player);
void  game_screen_clear(GameState *gs, int owner, bool damage_boss);
int   game_spawn_enemy(GameState *gs, int kind, float x, float y);
int   game_spawn_hazard(GameState *gs, int style, float x, float y, float hw, float hh);
void  game_setup_screenshot(GameState *gs, const char *scene);
void  ai_wingman(const GameState *gs, int pi, PadInput *out);
void  ai_demo(const GameState *gs, int pi, PadInput *out);

/* scores & controls config (FIFO-safe regular file I/O) */
void  scores_set_override(const char *path);
bool  scores_load(GameState *gs);
bool  scores_save(const GameState *gs);
void  scores_commit(GameState *gs);
void  controls_set_override(const char *path);
void  controls_defaults(ControlConfig *cfg);
bool  controls_load(ControlConfig *cfg);
bool  controls_save(const ControlConfig *cfg);
const char *controls_scancode_name(int scancode);
void  controls_format_joy(const JoyBind *jb, char *buf, size_t sz);

/* render.c */
void  render_init_gl(void);
void  render_frame(const GameState *gs, int win_w, int win_h);
int   title_bg_hex_world_row(float t, float sp, float h, int screen_rr, float *cy_out);

/* hud.c */
void  hud_draw(const GameState *gs, int win_w, int win_h);
float hud_text_width(const char *s, float scale);

/* audio.c */
void  audio_init(bool muted);
void  audio_shutdown(void);
void  audio_play(int kind);
enum { SND_SHOT = 0, SND_SUB, SND_BOOM, SND_HIT, SND_PICKUP, SND_DIE, SND_MENU, SND_NOVA };

/* net.c */
bool  net_parse_spec(const char *spec, bool allow_unix, char *host_out, size_t host_sz, int *port_out, bool *is_unix_out);
void  net_init(NetContext *nc);
bool  net_start_host(NetContext *nc, const char *spec);
bool  net_start_join(NetContext *nc, const char *spec);
bool  net_start_bridge(NetContext *nc, const char *spec);
void  net_poll(NetContext *nc, GameState *gs, const PadInput *local_in, float dt);
void  net_close(NetContext *nc);
int   net_encode_input(const PadInput *in, char *buf, size_t buf_sz);
bool  net_decode_input(const char *line, PadInput *out);
int   net_encode_snapshot(const GameState *gs, char *buf, size_t buf_sz);
bool  net_decode_snapshot(const char *line, GameState *gs);
bool  net_queue_line(NetContext *nc, const char *data, size_t len);
bool  net_flush_tx(NetContext *nc);
size_t net_tx_pending(const NetContext *nc);
void  net_reset_tx(NetContext *nc);

/* cli validation shared by main and --self-test */
typedef struct {
    const char *shot_path;
    const char *shot_scene;
    int   shot_frames;
    const char *host_spec;
    const char *join_spec;
    const char *bridge_spec;
    bool  fullscreen;
    bool  mute;
    int   difficulty;
    int   action;     /* 0 run, 1 self-test, 2 help, 3 version */
    char  err[160];
} CliOpts;
int   glnac_parse_cli(int argc, char **argv, CliOpts *o);

#endif
