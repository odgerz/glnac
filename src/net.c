#include <stdarg.h>
#include "glnac.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

static void set_nonblock(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    if (fl >= 0) fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

static void reset_rx(NetContext *nc) {
    nc->rx_len = 0;
    nc->rx_buf[0] = '\0';
}

void net_reset_tx(NetContext *nc) {
    nc->tx_len = 0;
    nc->tx_off = 0;
}

size_t net_tx_pending(const NetContext *nc) {
    return nc->tx_len - nc->tx_off;
}

/* Append one complete line to the outbound queue. Returns false if the
 * whole line does not fit (caller drops the peer rather than splicing). */
bool net_queue_line(NetContext *nc, const char *data, size_t len) {
    if (nc->tx_off > 0 && nc->tx_off == nc->tx_len) net_reset_tx(nc);
    if (nc->tx_off > 0 && nc->tx_off > sizeof(nc->tx_buf) / 2) {
        memmove(nc->tx_buf, nc->tx_buf + nc->tx_off, nc->tx_len - nc->tx_off);
        nc->tx_len -= nc->tx_off;
        nc->tx_off = 0;
    }
    if (len > sizeof(nc->tx_buf) - nc->tx_len) return false;
    memcpy(nc->tx_buf + nc->tx_len, data, len);
    nc->tx_len += len;
    return true;
}

/* Push queued bytes; partial progress is kept for the next poll. */
bool net_flush_tx(NetContext *nc) {
    int spins = 0;
    while (nc->peer_fd >= 0 && nc->tx_off < nc->tx_len && spins < 8) {
        ssize_t w = send(nc->peer_fd, nc->tx_buf + nc->tx_off, nc->tx_len - nc->tx_off, MSG_NOSIGNAL);
        if (w > 0) {
            nc->tx_off += (size_t)w;
        } else if (w < 0 && errno == EINTR) {
            spins++;
            continue;
        } else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return true; /* try again next poll; tail stays queued */
        } else {
            return false;
        }
    }
    if (nc->tx_off == nc->tx_len) net_reset_tx(nc);
    return true;
}

static void drop_peer(NetContext *nc, GameState *gs, const char *reason) {
    if (nc->peer_fd >= 0) {
        close(nc->peer_fd);
        nc->peer_fd = -1;
    }
    nc->connecting = false;
    nc->connected = false;
    reset_rx(nc);
    net_reset_tx(nc);
    snprintf(nc->status, sizeof(nc->status), "%s", reason ? reason : "PEER DISCONNECTED");
    /* Host/bridge: hand P2 back to the AI wingman when the remote peer drops. */
    if (gs && (nc->role == NET_HOST || nc->role == NET_BRIDGE)) {
        memset(&gs->remote_in, 0, sizeof(gs->remote_in));
        gs->has_remote_in = false;
        gs->players[1].is_remote = false;
        gs->players[1].is_ai = true;
    }
}

bool net_parse_spec(const char *spec, bool allow_unix, char *host_out, size_t host_sz, int *port_out, bool *is_unix_out) {
    if (!spec || !*spec) return false;
    if (is_unix_out) *is_unix_out = false;
    if (host_out && host_sz > 0) host_out[0] = '\0';
    if (port_out) *port_out = 0;

    if (allow_unix && (spec[0] == '/' || spec[0] == '.')) {
        if (strlen(spec) >= 104) return false;
        if (is_unix_out) *is_unix_out = true;
        if (host_out && host_sz > 0) snprintf(host_out, host_sz, "%s", spec);
        return true;
    }

    const char *colon = strrchr(spec, ':');
    const char *port_str = NULL;
    if (colon) {
        size_t hlen = (size_t)(colon - spec);
        if (host_out && host_sz > 0) {
            if (hlen >= host_sz) return false;
            memcpy(host_out, spec, hlen);
            host_out[hlen] = '\0';
        }
        port_str = colon + 1;
    } else {
        if (host_out && host_sz > 0) snprintf(host_out, host_sz, "0.0.0.0");
        port_str = spec;
    }
    if (!port_str || !*port_str) return false;
    char *endp = NULL;
    long p = strtol(port_str, &endp, 10);
    if (!endp || *endp != '\0' || p < 1 || p > 65535) return false;
    if (port_out) *port_out = (int)p;
    return true;
}

void net_init(NetContext *nc) {
    memset(nc, 0, sizeof(*nc));
    nc->listen_fd = -1;
    nc->peer_fd = -1;
    snprintf(nc->status, sizeof(nc->status), "OFFLINE");
}

static bool bind_tcp_listener(NetContext *nc, const char *host, int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return false;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    set_nonblock(fd);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (!host || !*host || strcmp(host, "0.0.0.0") == 0) {
        sa.sin_addr.s_addr = INADDR_ANY;
    } else if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
        close(fd);
        return false;
    }
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0 || listen(fd, 2) != 0) {
        close(fd);
        return false;
    }
    nc->listen_fd = fd;
    return true;
}

bool net_start_host(NetContext *nc, const char *spec) {
    net_init(nc);
    char host[128];
    int port = 0;
    bool is_u = false;
    if (!net_parse_spec(spec, false, host, sizeof(host), &port, &is_u)) {
        snprintf(nc->status, sizeof(nc->status), "INVALID HOST SPEC");
        return false;
    }
    if (!bind_tcp_listener(nc, host, port)) {
        snprintf(nc->status, sizeof(nc->status), "HOST BIND FAILED");
        return false;
    }
    nc->role = NET_HOST;
    nc->port = port;
    snprintf(nc->bind_host, sizeof(nc->bind_host), "%s", host);
    snprintf(nc->status, sizeof(nc->status), "HOSTING :%d", port);
    return true;
}

static bool join_connect(NetContext *nc) {
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    char pstr[16];
    snprintf(pstr, sizeof(pstr), "%d", nc->port);
    if (getaddrinfo(nc->bind_host, pstr, &hints, &res) != 0 || !res) return false;
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0) { freeaddrinfo(res); return false; }
    set_nonblock(fd);
    int rc = connect(fd, res->ai_addr, res->ai_addrlen);
    int saved_err = errno;
    freeaddrinfo(res);
    if (rc < 0 && saved_err != EINPROGRESS) {
        close(fd);
        return false;
    }
    nc->peer_fd = fd;
    nc->connecting = (rc < 0);
    nc->connected = (rc == 0);
    reset_rx(nc);
    net_reset_tx(nc);
    return true;
}

bool net_start_join(NetContext *nc, const char *spec) {
    net_init(nc);
    char host[128];
    int port = 0;
    bool is_u = false;
    if (!spec || !strchr(spec, ':')) {
        snprintf(nc->status, sizeof(nc->status), "INVALID JOIN SPEC");
        return false;
    }
    if (!net_parse_spec(spec, false, host, sizeof(host), &port, &is_u) || !host[0]) {
        snprintf(nc->status, sizeof(nc->status), "INVALID JOIN SPEC");
        return false;
    }
    nc->role = NET_JOIN;
    nc->port = port;
    snprintf(nc->bind_host, sizeof(nc->bind_host), "%s", host);
    if (!join_connect(nc)) {
        snprintf(nc->status, sizeof(nc->status), "CONNECT FAILED - RETRYING");
        nc->peer_fd = -1;
        return true; /* keep running; poll retries */
    }
    snprintf(nc->status, sizeof(nc->status), nc->connected ? "JOIN %.40s:%d" : "CONNECTING %.32s:%d", host, port);
    return true;
}

bool net_start_bridge(NetContext *nc, const char *spec) {
    net_init(nc);
    char host[256];
    int port = 0;
    bool is_u = false;
    if (!net_parse_spec(spec, true, host, sizeof(host), &port, &is_u)) {
        snprintf(nc->status, sizeof(nc->status), "INVALID BRIDGE SPEC");
        return false;
    }
    if (is_u) {
        struct stat st;
        if (lstat(host, &st) == 0) {
            if (!S_ISSOCK(st.st_mode)) {
                snprintf(nc->status, sizeof(nc->status), "BRIDGE ERROR: NOT A SOCKET");
                return false;
            }
            unlink(host);
        }
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) {
            snprintf(nc->status, sizeof(nc->status), "BRIDGE SOCKET FAILED");
            return false;
        }
        set_nonblock(fd);
        struct sockaddr_un su;
        memset(&su, 0, sizeof(su));
        su.sun_family = AF_UNIX;
        snprintf(su.sun_path, sizeof(su.sun_path), "%.103s", host);
        if (bind(fd, (struct sockaddr *)&su, sizeof(su)) != 0 || listen(fd, 2) != 0) {
            close(fd);
            snprintf(nc->status, sizeof(nc->status), "BRIDGE BIND FAILED");
            return false;
        }
        nc->listen_fd = fd;
        nc->is_unix = true;
        snprintf(nc->unix_path, sizeof(nc->unix_path), "%s", host);
        snprintf(nc->status, sizeof(nc->status), "BRIDGE UNIX");
    } else {
        if (!bind_tcp_listener(nc, host, port)) {
            snprintf(nc->status, sizeof(nc->status), "BRIDGE BIND FAILED");
            return false;
        }
        nc->port = port;
        snprintf(nc->status, sizeof(nc->status), "BRIDGE :%d", port);
    }
    nc->role = NET_BRIDGE;
    return true;
}

void net_close(NetContext *nc) {
    if (nc->peer_fd >= 0) { close(nc->peer_fd); nc->peer_fd = -1; }
    if (nc->listen_fd >= 0) { close(nc->listen_fd); nc->listen_fd = -1; }
    if (nc->is_unix && nc->unix_path[0]) {
        struct stat st;
        if (lstat(nc->unix_path, &st) == 0 && S_ISSOCK(st.st_mode)) unlink(nc->unix_path);
        nc->unix_path[0] = '\0';
    }
    nc->connecting = false;
    nc->connected = false;
    nc->role = NET_NONE;
    reset_rx(nc);
    net_reset_tx(nc);
    snprintf(nc->status, sizeof(nc->status), "OFFLINE");
}

/* ---------- Line protocol ----------
 * Joiner/bot -> host:  I <dx> <dy> <fire> <sub> <ship>
 * Host -> joiner/bot:  S <snapshot...>
 */
int net_encode_input(const PadInput *in, char *buf, size_t buf_sz) {
    return snprintf(buf, buf_sz, "I %d %d %d %d\n", in->dx, in->dy, in->fire ? 1 : 0, in->sub ? 1 : 0);
}

static bool parse_num(const char **pp, double *out) {
    const char *p = *pp;
    while (*p == ' ') p++;
    if (!*p) return false;
    char *end = NULL;
    errno = 0;
    double v = strtod(p, &end);
    if (end == p) return false;
    *out = v;
    *pp = end;
    return true;
}

bool net_decode_input(const char *line, PadInput *out) {
    if (!line || line[0] != 'I' || (line[1] != ' ' && line[1] != '\0')) return false;
    const char *p = line + 1;
    double v[4];
    for (int i = 0; i < 4; i++) {
        if (!parse_num(&p, &v[i])) return false;
        if (!isfinite(v[i])) return false;
    }
    while (*p == ' ') p++;
    if (*p != '\0' && *p != '\r') return false;
    memset(out, 0, sizeof(*out));
    out->dx = v[0] > 0.5 ? 1 : (v[0] < -0.5 ? -1 : 0);
    out->dy = v[1] > 0.5 ? 1 : (v[1] < -0.5 ? -1 : 0);
    out->fire = v[2] != 0.0;
    out->sub = v[3] != 0.0;
    return true;
}


/* Snapshot: S header, players, E enemies, B enemy bullets, H player shots, T items, C cores, U turrets */
static int app(char *buf, size_t sz, size_t *off, const char *fmt, ...) {
    if (*off >= sz) return -1;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *off, sz - *off, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sz - *off) return -1;
    *off += (size_t)n;
    return 0;
}

int net_encode_snapshot(const GameState *gs, char *buf, size_t buf_sz) {
    size_t off = 0;
    const Boss *b = &gs->boss;
    if (app(buf, buf_sz, &off, "S %d %d %d %d %.2f %d %d %d %d %.2f %.2f %d",
            (int)gs->mode, gs->stage, gs->difficulty, gs->two_player, (double)gs->scroll,
            game_alc99(gs), gs->frame, gs->banner_t, b->active ? 1 : 0, (double)b->x, (double)b->y, b->time_left) < 0) return -1;
    for (int i = 0; i < 2; i++) {
        const Player *p = &gs->players[i];
        if (app(buf, buf_sz, &off, " %d %d %d %.2f %.2f %.2f %d %d %d %d %d %d %d %d %d %d %d %.2f %.2f %.1f %d",
                p->active ? 1 : 0, p->alive ? 1 : 0, p->ship, (double)p->x, (double)p->y, (double)p->bank,
                p->lives, p->credits, p->score, p->main_level, p->sub, p->sub_level, p->sub_ammo, p->invuln, p->shield,
                p->beam_t, p->beam_kind, (double)p->beam_tx, (double)p->beam_ty, (double)p->weapon_energy, p->weapon_overheat ? 1 : 0) < 0) return -1;
    }
    int n = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) if (gs->enemies[i].active) n++;
    if (app(buf, buf_sz, &off, " E %d", n) < 0) return -1;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &gs->enemies[i];
        if (!e->active) continue;
        if (app(buf, buf_sz, &off, " %d %.2f %.2f %d %d %d", e->kind, (double)e->x, (double)e->y, e->flash, e->hp, e->num) < 0) return -1;
    }
    n = 0;
    for (int i = 0; i < MAX_EBUL; i++) if (gs->ebul[i].active) n++;
    if (app(buf, buf_sz, &off, " B %d", n) < 0) return -1;
    for (int i = 0; i < MAX_EBUL; i++) {
        const EBul *e = &gs->ebul[i];
        if (!e->active) continue;
        if (app(buf, buf_sz, &off, " %.2f %.2f %d %d %.2f %.2f", (double)e->x, (double)e->y, e->style, e->color, (double)e->vx, (double)e->vy) < 0) return -1;
    }
    n = 0;
    for (int i = 0; i < MAX_PSHOTS; i++) if (gs->shots[i].active) n++;
    if (app(buf, buf_sz, &off, " H %d", n) < 0) return -1;
    for (int i = 0; i < MAX_PSHOTS; i++) {
        const PShot *s = &gs->shots[i];
        if (!s->active) continue;
        if (app(buf, buf_sz, &off, " %d %d %.2f %.2f %.2f %.2f %.2f", s->kind, s->owner, (double)s->x, (double)s->y, (double)s->r, (double)s->vx, (double)s->vy) < 0) return -1;
    }
    n = 0;
    for (int i = 0; i < MAX_ITEMS; i++) if (gs->items[i].active) n++;
    if (app(buf, buf_sz, &off, " T %d", n) < 0) return -1;
    for (int i = 0; i < MAX_ITEMS; i++) {
        const Item *it = &gs->items[i];
        if (!it->active) continue;
        if (app(buf, buf_sz, &off, " %d %.2f %.2f %d", it->kind, (double)it->x, (double)it->y, it->num) < 0) return -1;
    }
    if (app(buf, buf_sz, &off, " C %d", MAX_CORES) < 0) return -1;
    for (int c = 0; c < MAX_CORES; c++) {
        const Core *co = &b->cores[c];
        if (app(buf, buf_sz, &off, " %d %.2f %.2f %d %d %d", co->active ? 1 : 0, (double)co->x, (double)co->y, co->hp, co->max_hp, co->flash) < 0) return -1;
    }
    if (app(buf, buf_sz, &off, " U %d", MAX_BTUR) < 0) return -1;
    for (int c = 0; c < MAX_BTUR; c++) {
        const BTurret *bt = &b->turrets[c];
        if (app(buf, buf_sz, &off, " %d %.2f %.2f %d %d", bt->active ? 1 : 0, (double)bt->x, (double)bt->y, bt->hp, bt->flash) < 0) return -1;
    }
    n = 0;
    for (int i = 0; i < MAX_HAZARDS; i++) if (gs->hazards[i].active) n++;
    if (app(buf, buf_sz, &off, " Z %d", n) < 0) return -1;
    for (int i = 0; i < MAX_HAZARDS; i++) {
        const Hazard *hz = &gs->hazards[i];
        if (!hz->active) continue;
        if (app(buf, buf_sz, &off, " %d %.2f %.2f %.2f %.2f %.1f",
                hz->style, (double)hz->x, (double)hz->y, (double)hz->hw, (double)hz->hh, (double)hz->rot) < 0) return -1;
    }
    if (app(buf, buf_sz, &off, "\n") < 0) return -1;
    return (int)off;
}

static bool rd(const char **pp, double *v) {
    if (!parse_num(pp, v)) return false;
    return isfinite(*v) && fabs(*v) < 1.0e7;
}

static bool rd_int(const char **pp, int *v, int lo, int hi) {
    double d;
    if (!rd(pp, &d)) return false;
    if (d < (double)lo || d > (double)hi) return false;
    *v = (int)lrint(d);
    return true;
}

static bool tag(const char **pp, char t) {
    const char *p = *pp;
    while (*p == ' ') p++;
    if (*p != t) return false;
    *pp = p + 1;
    return true;
}

bool net_decode_snapshot(const char *line, GameState *gs) {
    if (!line || line[0] != 'S' || line[1] != ' ') return false;
    const char *p = line + 1;
    int mode, stage, diff, two, alc, frame, bt, bactive, btime;
    double scroll, bx, by;
    if (!rd_int(&p, &mode, 0, 6) || !rd_int(&p, &stage, 1, NSTAGES) || !rd_int(&p, &diff, 0, NDIFF - 1) ||
        !rd_int(&p, &two, 0, 1) || !rd(&p, &scroll) || !rd_int(&p, &alc, 0, 99) || !rd_int(&p, &frame, 0, 1000000000) ||
        !rd_int(&p, &bt, 0, 100000) || !rd_int(&p, &bactive, 0, 1) || !rd(&p, &bx) || !rd(&p, &by) ||
        !rd_int(&p, &btime, -100000, 100000)) return false;

    Player pl[2];
    for (int i = 0; i < 2; i++) {
        int a, al, ship, lives, credits, score, ml, sub, sl, ammo, inv, shield, bt_f, bkind, woh;
        double x, y, bank, btx, bty, wen;
        if (!rd_int(&p, &a, 0, 1) || !rd_int(&p, &al, 0, 1) || !rd_int(&p, &ship, 0, NSHIPS - 1) ||
            !rd(&p, &x) || !rd(&p, &y) || !rd(&p, &bank) || !rd_int(&p, &lives, -99, 999) ||
            !rd_int(&p, &credits, -99, 99999) || !rd_int(&p, &score, 0, 99999999) || !rd_int(&p, &ml, 0, 6) ||
            !rd_int(&p, &sub, 0, 7) || !rd_int(&p, &sl, 0, 9) || !rd_int(&p, &ammo, -1, 100000) ||
            !rd_int(&p, &inv, -1, 100000) || !rd_int(&p, &shield, 0, 9) ||
            !rd_int(&p, &bt_f, 0, 1000) || !rd_int(&p, &bkind, 0, 8) ||
            !rd(&p, &btx) || !rd(&p, &bty) || !rd(&p, &wen) || !rd_int(&p, &woh, 0, 1)) return false;
        memset(&pl[i], 0, sizeof(pl[i]));
        pl[i].active = a != 0;
        pl[i].alive = al != 0;
        pl[i].ship = ship;
        pl[i].x = gl_clampf((float)x, -40.0f, 40.0f);
        pl[i].y = gl_clampf((float)y, -40.0f, 40.0f);
        pl[i].bank = gl_clampf((float)bank, -3.2f, 3.2f);
        pl[i].lives = lives;
        pl[i].credits = credits;
        pl[i].score = score;
        pl[i].main_level = ml;
        pl[i].sub = sub;
        pl[i].sub_level = sl;
        pl[i].sub_ammo = ammo;
        pl[i].invuln = inv;
        pl[i].shield = shield;
        pl[i].beam_t = bt_f;
        pl[i].beam_kind = bkind;
        pl[i].beam_tx = gl_clampf((float)btx, -40.0f, 40.0f);
        pl[i].beam_ty = gl_clampf((float)bty, -40.0f, 40.0f);
        pl[i].weapon_energy = gl_clampf((float)wen, 0.0f, 100.0f);
        pl[i].weapon_overheat = woh != 0;
    }

    Enemy en[MAX_ENEMIES];
    int ne = 0;
    if (!tag(&p, 'E') || !rd_int(&p, &ne, 0, MAX_ENEMIES)) return false;
    for (int i = 0; i < ne; i++) {
        int kind, flash, hp, num;
        double x, y;
        if (!rd_int(&p, &kind, 0, EK_BOX) || !rd(&p, &x) || !rd(&p, &y) || !rd_int(&p, &flash, -1, 1000) ||
            !rd_int(&p, &hp, -100000, 100000) || !rd_int(&p, &num, -1, 64)) return false;
        memset(&en[i], 0, sizeof(en[i]));
        en[i].active = true;
        en[i].kind = kind;
        en[i].x = (float)x;
        en[i].y = (float)y;
        en[i].flash = flash;
        en[i].hp = hp;
        en[i].num = num;
        en[i].r = (kind == EK_GIZA) ? 1.4f : 0.7f;
        en[i].ground = (kind == EK_TURRET || kind == EK_DISTRO);
    }

    EBul eb[MAX_EBUL];
    int nb = 0;
    if (!tag(&p, 'B') || !rd_int(&p, &nb, 0, MAX_EBUL)) return false;
    for (int i = 0; i < nb; i++) {
        double x, y, vx, vy;
        int style, color;
        if (!rd(&p, &x) || !rd(&p, &y) || !rd_int(&p, &style, 0, 4) || !rd_int(&p, &color, 0, 6) || !rd(&p, &vx) || !rd(&p, &vy)) return false;
        memset(&eb[i], 0, sizeof(eb[i]));
        eb[i].active = true;
        eb[i].x = (float)x;
        eb[i].y = (float)y;
        eb[i].style = style;
        eb[i].color = color;
        eb[i].vx = (float)vx;
        eb[i].vy = (float)vy;
        eb[i].r = style == 1 ? 0.22f : 0.30f;
    }

    PShot ps[MAX_PSHOTS];
    int nh = 0;
    if (!tag(&p, 'H') || !rd_int(&p, &nh, 0, MAX_PSHOTS)) return false;
    for (int i = 0; i < nh; i++) {
        int kind, owner;
        double x, y, r, vx, vy;
        if (!rd_int(&p, &kind, 0, 16) || !rd_int(&p, &owner, 0, 1) || !rd(&p, &x) || !rd(&p, &y) || !rd(&p, &r) || !rd(&p, &vx) || !rd(&p, &vy)) return false;
        memset(&ps[i], 0, sizeof(ps[i]));
        ps[i].active = true;
        ps[i].kind = kind;
        ps[i].owner = owner;
        ps[i].x = (float)x;
        ps[i].y = (float)y;
        ps[i].r = gl_clampf((float)r, 0.05f, 8.0f);
        ps[i].vx = (float)vx;
        ps[i].vy = (float)vy;
    }

    Item its[MAX_ITEMS];
    int nt = 0;
    if (!tag(&p, 'T') || !rd_int(&p, &nt, 0, MAX_ITEMS)) return false;
    for (int i = 0; i < nt; i++) {
        int kind, num;
        double x, y;
        if (!rd_int(&p, &kind, 0, 2) || !rd(&p, &x) || !rd(&p, &y) || !rd_int(&p, &num, 0, 7)) return false;
        memset(&its[i], 0, sizeof(its[i]));
        its[i].active = true;
        its[i].kind = kind;
        its[i].x = (float)x;
        its[i].y = (float)y;
        its[i].num = num;
    }

    Core cores[MAX_CORES];
    int nc;
    if (!tag(&p, 'C') || !rd_int(&p, &nc, 0, MAX_CORES)) return false;
    for (int c = 0; c < nc; c++) {
        int a, hp, mhp, flash;
        double x, y;
        if (!rd_int(&p, &a, 0, 1) || !rd(&p, &x) || !rd(&p, &y) || !rd_int(&p, &hp, -100000, 100000) ||
            !rd_int(&p, &mhp, 0, 100000) || !rd_int(&p, &flash, -1, 1000)) return false;
        memset(&cores[c], 0, sizeof(cores[c]));
        cores[c].active = a != 0;
        cores[c].x = (float)x;
        cores[c].y = (float)y;
        cores[c].hp = hp;
        cores[c].max_hp = mhp;
        cores[c].flash = flash;
        cores[c].r = 1.0f;
    }
    BTurret tur[MAX_BTUR];
    int nu;
    if (!tag(&p, 'U') || !rd_int(&p, &nu, 0, MAX_BTUR)) return false;
    for (int c = 0; c < nu; c++) {
        int a, hp, flash;
        double x, y;
        if (!rd_int(&p, &a, 0, 1) || !rd(&p, &x) || !rd(&p, &y) || !rd_int(&p, &hp, -100000, 100000) || !rd_int(&p, &flash, -1, 1000)) return false;
        memset(&tur[c], 0, sizeof(tur[c]));
        tur[c].active = a != 0;
        tur[c].x = (float)x;
        tur[c].y = (float)y;
        tur[c].hp = hp;
        tur[c].flash = flash;
    }

    Hazard hz[MAX_HAZARDS];
    int nz = 0;
    if (tag(&p, 'Z')) {
        if (!rd_int(&p, &nz, 0, MAX_HAZARDS)) return false;
        for (int i = 0; i < nz; i++) {
            int st_h;
            double x, y, hw, hh, rot;
            if (!rd_int(&p, &st_h, 0, 4) || !rd(&p, &x) || !rd(&p, &y) ||
                !rd(&p, &hw) || !rd(&p, &hh) || !rd(&p, &rot)) return false;
            memset(&hz[i], 0, sizeof(hz[i]));
            hz[i].active = true;
            hz[i].style = st_h;
            hz[i].x = gl_clampf((float)x, -40.0f, 40.0f);
            hz[i].y = gl_clampf((float)y, -40.0f, 40.0f);
            hz[i].hw = gl_clampf((float)hw, 0.2f, 6.0f);
            hz[i].hh = gl_clampf((float)hh, 0.2f, 6.0f);
            hz[i].rot = (float)rot;
        }
    }

    /* Joiner is P2: swap so the local player is drawn/labelled as the viewer? No:
       keep host ordering; the joiner HUD highlights P2. */
    if (gs->mode != MODE_PAUSE) gs->mode = (GameMode)mode;
    gs->stage = stage;
    gs->difficulty = diff;
    gs->two_player = two;
    gs->scroll = (float)scroll;
    gs->frame = frame;
    gs->banner_t = bt;
    /* represent remote ALC on the HUD through script so game_alc99 matches roughly */
    gs->alc.exp = alc * 255 / 99;
    gs->alc.aim = alc * 255 / 99;
    gs->alc.script = alc * 255 / 99;
    for (int i = 0; i < 2; i++) {
        bool ai = gs->players[i].is_ai, rem = gs->players[i].is_remote;
        gs->players[i] = pl[i];
        gs->players[i].is_ai = ai;
        gs->players[i].is_remote = rem;
    }
    memset(gs->enemies, 0, sizeof(gs->enemies));
    memcpy(gs->enemies, en, sizeof(Enemy) * (size_t)ne);
    memset(gs->ebul, 0, sizeof(gs->ebul));
    memcpy(gs->ebul, eb, sizeof(EBul) * (size_t)nb);
    memset(gs->shots, 0, sizeof(gs->shots));
    memcpy(gs->shots, ps, sizeof(PShot) * (size_t)nh);
    memset(gs->items, 0, sizeof(gs->items));
    memcpy(gs->items, its, sizeof(Item) * (size_t)nt);
    memset(gs->hazards, 0, sizeof(gs->hazards));
    if (nz > 0) memcpy(gs->hazards, hz, sizeof(Hazard) * (size_t)nz);
    gs->boss.active = bactive != 0;
    gs->boss.x = (float)bx;
    gs->boss.y = (float)by;
    gs->boss.time_left = btime;
    memset(gs->boss.cores, 0, sizeof(gs->boss.cores));
    memcpy(gs->boss.cores, cores, sizeof(Core) * (size_t)nc);
    memset(gs->boss.turrets, 0, sizeof(gs->boss.turrets));
    memcpy(gs->boss.turrets, tur, sizeof(BTurret) * (size_t)nu);
    int alive_cores = 0;
    for (int c = 0; c < nc; c++) if (cores[c].active) alive_cores++;
    gs->boss.cores_total = nc;
    (void)alive_cores;
    gs->snapshot_seen = true;
    return true;
}

void net_poll(NetContext *nc, GameState *gs, const PadInput *local_in, float dt) {
    if (nc->role == NET_NONE) return;
    gs->net_role = nc->role;

    if ((nc->role == NET_HOST || nc->role == NET_BRIDGE) && nc->listen_fd >= 0 && nc->peer_fd < 0) {
        int cfd = accept(nc->listen_fd, NULL, NULL);
        if (cfd >= 0) {
            set_nonblock(cfd);
            nc->peer_fd = cfd;
            nc->connecting = false;
            nc->connected = true;
            reset_rx(nc);
            net_reset_tx(nc);
            snprintf(nc->status, sizeof(nc->status), "PEER CONNECTED");
            gs->players[1].is_remote = true;
            gs->players[1].is_ai = false;
        }
    }

    /* Joiner reconnect: retry every 1.5 s while disconnected. */
    if (nc->role == NET_JOIN && nc->peer_fd < 0) {
        nc->retry_accum += dt;
        if (nc->retry_accum >= 1.5f) {
            nc->retry_accum = 0.0f;
            if (join_connect(nc)) snprintf(nc->status, sizeof(nc->status), "CONNECTING %.32s:%d", nc->bind_host, nc->port);
        }
    }

    if (nc->role == NET_JOIN && nc->peer_fd >= 0 && nc->connecting) {
        struct pollfd pfd;
        pfd.fd = nc->peer_fd;
        pfd.events = POLLOUT | POLLERR | POLLHUP;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 0);
        if (pr > 0 && (pfd.revents & (POLLOUT | POLLERR | POLLHUP))) {
            int so_err = 0;
            socklen_t slen = sizeof(so_err);
            if (getsockopt(nc->peer_fd, SOL_SOCKET, SO_ERROR, &so_err, &slen) != 0 || so_err != 0) {
                drop_peer(nc, gs, "CONNECT FAILED - RETRYING");
            } else {
                nc->connecting = false;
                nc->connected = true;
                snprintf(nc->status, sizeof(nc->status), "JOIN %.40s:%d", nc->bind_host, nc->port);
            }
        }
    }

    /* flush anything left over from a partial send before queueing more */
    if (nc->peer_fd >= 0 && !nc->connecting && net_tx_pending(nc) > 0) {
        if (!net_flush_tx(nc)) drop_peer(nc, gs, "PEER DISCONNECTED");
    }

    if (nc->peer_fd < 0 || nc->connecting) {
        gs->net_connected = false;
        snprintf(gs->net_status, sizeof(gs->net_status), "%s", nc->status);
        return;
    }

    if (nc->rx_len >= sizeof(nc->rx_buf) - 1) reset_rx(nc);

    ssize_t r = recv(nc->peer_fd, nc->rx_buf + nc->rx_len, sizeof(nc->rx_buf) - 1 - nc->rx_len, 0);
    if (r > 0) {
        nc->connected = true;
        nc->rx_len += (size_t)r;
        nc->rx_buf[nc->rx_len] = '\0';
        bool got = false;
        PadInput latest;
        memset(&latest, 0, sizeof(latest));
        char *nl = NULL;
        while ((nl = strchr(nc->rx_buf, '\n')) != NULL) {
            *nl = '\0';
            if (nc->role == NET_JOIN) {
                net_decode_snapshot(nc->rx_buf, gs);
            } else {
                PadInput tmp;
                if (net_decode_input(nc->rx_buf, &tmp)) {
                    bool pf = latest.fire, ps = latest.sub;
                    latest = tmp;
                    if (got) { latest.fire = latest.fire || pf; latest.sub = latest.sub || ps; }
                    got = true;
                }
            }
            size_t rest = nc->rx_len - (size_t)(nl - nc->rx_buf) - 1;
            memmove(nc->rx_buf, nl + 1, rest);
            nc->rx_len = rest;
            nc->rx_buf[nc->rx_len] = '\0';
        }
        if (got && (nc->role == NET_HOST || nc->role == NET_BRIDGE)) {
            gs->remote_in = latest;
            gs->has_remote_in = true;
            gs->players[1].is_remote = true;
            gs->players[1].is_ai = false;
        }
    } else if (r == 0) {
        drop_peer(nc, gs, nc->role == NET_JOIN ? "HOST DISCONNECTED - RETRYING" : "PEER DISCONNECTED");
    } else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
        drop_peer(nc, gs, nc->role == NET_JOIN ? "HOST DISCONNECTED - RETRYING" : "PEER DISCONNECTED");
    }

    nc->tx_accum += dt;
    if (nc->peer_fd >= 0 && nc->connected && nc->tx_accum >= 1.0f / 30.0f) {
        nc->tx_accum = 0.0f;
        char tx[32768];
        int len;
        if (nc->role == NET_JOIN) {
            PadInput zero;
            memset(&zero, 0, sizeof(zero));
            len = net_encode_input(local_in ? local_in : &zero, tx, sizeof(tx));
        } else {
            len = net_encode_snapshot(gs, tx, sizeof(tx));
        }
        if (len > 0 && (size_t)len < sizeof(tx)) {
            if (net_tx_pending(nc) > 0 && !net_flush_tx(nc)) {
                drop_peer(nc, gs, "PEER DISCONNECTED");
            } else if (!net_queue_line(nc, tx, (size_t)len)) {
                /* outbound queue full: peer is not keeping up */
                drop_peer(nc, gs, "PEER TOO SLOW - DROPPED");
            } else if (!net_flush_tx(nc)) {
                drop_peer(nc, gs, "PEER DISCONNECTED");
            }
        }
    }

    gs->net_connected = nc->connected && nc->peer_fd >= 0;
    snprintf(gs->net_status, sizeof(gs->net_status), "%s", nc->status);
}
