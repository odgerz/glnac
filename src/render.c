#include "glnac.h"
#include <GL/gl.h>
#include <math.h>
#include <string.h>

#define MAXTRI 420

typedef struct { float x, y, z; } V3;
typedef struct { V3 v[3]; float c[3]; } Tri;
typedef struct { Tri t[MAXTRI]; int n; } Mesh;

static V3 v3(float x, float y, float z) { V3 r = { x, y, z }; return r; }

static void mesh_tri(Mesh *m, V3 a, V3 b, V3 c, const float col[3]) {
    if (m->n >= MAXTRI) return;
    Tri *t = &m->t[m->n++];
    t->v[0] = a; t->v[1] = b; t->v[2] = c;
    t->c[0] = col[0]; t->c[1] = col[1]; t->c[2] = col[2];
}

static void mesh_quad(Mesh *m, V3 a, V3 b, V3 c, V3 d, const float col[3]) {
    mesh_tri(m, a, b, c, col);
    mesh_tri(m, a, c, d, col);
}

/* Box centered at (cx,cy,cz) */
static void mesh_box(Mesh *m, float cx, float cy, float cz, float sx, float sy, float sz, const float col[3]) {
    float x0 = cx - sx * 0.5f, x1 = cx + sx * 0.5f;
    float y0 = cy - sy * 0.5f, y1 = cy + sy * 0.5f;
    float z0 = cz - sz * 0.5f, z1 = cz + sz * 0.5f;
    mesh_quad(m, v3(x0,y0,z1), v3(x1,y0,z1), v3(x1,y1,z1), v3(x0,y1,z1), col);
    mesh_quad(m, v3(x1,y0,z0), v3(x0,y0,z0), v3(x0,y1,z0), v3(x1,y1,z0), col);
    mesh_quad(m, v3(x1,y0,z1), v3(x1,y0,z0), v3(x1,y1,z0), v3(x1,y1,z1), col);
    mesh_quad(m, v3(x0,y0,z0), v3(x0,y0,z1), v3(x0,y1,z1), v3(x0,y1,z0), col);
    mesh_quad(m, v3(x0,y1,z1), v3(x1,y1,z1), v3(x1,y1,z0), v3(x0,y1,z0), col);
    mesh_quad(m, v3(x0,y0,z0), v3(x1,y0,z0), v3(x1,y0,z1), v3(x0,y0,z1), col);
}

/* Pyramid / nose: base rectangle at y=yb, apex at (ax, ya, az) */
static void mesh_nose(Mesh *m, float cx, float yb, float cz, float sx, float sz, float ax, float ya, float az, const float col[3]) {
    float x0 = cx - sx * 0.5f, x1 = cx + sx * 0.5f;
    float z0 = cz - sz * 0.5f, z1 = cz + sz * 0.5f;
    V3 ap = v3(ax, ya, az);
    mesh_tri(m, v3(x0,yb,z1), v3(x1,yb,z1), ap, col);
    mesh_tri(m, v3(x1,yb,z1), v3(x1,yb,z0), ap, col);
    mesh_tri(m, v3(x1,yb,z0), v3(x0,yb,z0), ap, col);
    mesh_tri(m, v3(x0,yb,z0), v3(x0,yb,z1), ap, col);
    mesh_quad(m, v3(x0,yb,z0), v3(x1,yb,z0), v3(x1,yb,z1), v3(x0,yb,z1), col);
}

/* Flat swept wing plate: quad in XY extruded in z */
static void mesh_wing(Mesh *m, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
                      float z, float th, const float col[3]) {
    float zt = z + th * 0.5f, zb = z - th * 0.5f;
    mesh_quad(m, v3(x0,y0,zt), v3(x1,y1,zt), v3(x2,y2,zt), v3(x3,y3,zt), col);
    mesh_quad(m, v3(x3,y3,zb), v3(x2,y2,zb), v3(x1,y1,zb), v3(x0,y0,zb), col);
    mesh_quad(m, v3(x0,y0,zb), v3(x1,y1,zb), v3(x1,y1,zt), v3(x0,y0,zt), col);
    mesh_quad(m, v3(x1,y1,zb), v3(x2,y2,zb), v3(x2,y2,zt), v3(x1,y1,zt), col);
    mesh_quad(m, v3(x2,y2,zb), v3(x3,y3,zb), v3(x3,y3,zt), v3(x2,y2,zt), col);
    mesh_quad(m, v3(x3,y3,zb), v3(x0,y0,zb), v3(x0,y0,zt), v3(x3,y3,zt), col);
}

static void mesh_octa(Mesh *m, float cx, float cy, float cz, float r, float ry, const float col[3]) {
    V3 top = v3(cx, cy, cz + r), bot = v3(cx, cy, cz - r);
    V3 p[4] = { v3(cx + r, cy, cz), v3(cx, cy + ry, cz), v3(cx - r, cy, cz), v3(cx, cy - ry, cz) };
    for (int i = 0; i < 4; i++) {
        V3 a = p[i], b = p[(i + 1) & 3];
        mesh_tri(m, top, a, b, col);
        mesh_tri(m, bot, b, a, col);
    }
}

static void mesh_prism(Mesh *m, float cx, float cy, float cz, float r, float h, int sides, float rot, const float top[3], const float side[3]) {
    if (sides < 3) sides = 3;
    if (sides > 12) sides = 12;
    float zt = cz + h * 0.5f, zb = cz - h * 0.5f;
    for (int i = 0; i < sides; i++) {
        float a0 = rot + 6.2831853f * (float)i / (float)sides;
        float a1 = rot + 6.2831853f * (float)(i + 1) / (float)sides;
        V3 b0 = v3(cx + cosf(a0) * r, cy + sinf(a0) * r, zb);
        V3 b1 = v3(cx + cosf(a1) * r, cy + sinf(a1) * r, zb);
        V3 t0 = v3(cx + cosf(a0) * r, cy + sinf(a0) * r, zt);
        V3 t1 = v3(cx + cosf(a1) * r, cy + sinf(a1) * r, zt);
        mesh_quad(m, b0, b1, t1, t0, side);
        mesh_tri(m, v3(cx, cy, zt), t0, t1, top);
        mesh_tri(m, v3(cx, cy, zb), b1, b0, top);
    }
}

/* ---------------- cel draw with inverted-hull ink outline ---------------- */
static void mesh_centroid(const Mesh *m, V3 *c) {
    float sx = 0, sy = 0, sz = 0;
    int n = 0;
    for (int i = 0; i < m->n; i++)
        for (int k = 0; k < 3; k++) { sx += m->t[i].v[k].x; sy += m->t[i].v[k].y; sz += m->t[i].v[k].z; n++; }
    if (n == 0) n = 1;
    c->x = sx / (float)n; c->y = sy / (float)n; c->z = sz / (float)n;
}

static const float LIGHT[3] = { -0.35f, 0.45f, 0.82f };

static void draw_mesh(const Mesh *m, float outline, float tint_amt, const float tint[3], float alpha_flash) {
    V3 c;
    mesh_centroid(m, &c);
    if (outline > 0.0f) {
        glDisable(GL_LIGHTING);
        glCullFace(GL_FRONT);
        glColor3f(0.02f, 0.02f, 0.05f);
        glBegin(GL_TRIANGLES);
        for (int i = 0; i < m->n; i++) {
            for (int k = 0; k < 3; k++) {
                const V3 *v = &m->t[i].v[k];
                float dx = v->x - c.x, dy = v->y - c.y, dz = v->z - c.z;
                float l = sqrtf(dx * dx + dy * dy + dz * dz);
                float s = (l > 0.0001f) ? (outline / l) : 0.0f;
                glVertex3f(v->x + dx * s, v->y + dy * s, v->z + dz * s);
            }
        }
        glEnd();
        glCullFace(GL_BACK);
    }
    glBegin(GL_TRIANGLES);
    for (int i = 0; i < m->n; i++) {
        const Tri *t = &m->t[i];
        float ux = t->v[1].x - t->v[0].x, uy = t->v[1].y - t->v[0].y, uz = t->v[1].z - t->v[0].z;
        float vx = t->v[2].x - t->v[0].x, vy = t->v[2].y - t->v[0].y, vz = t->v[2].z - t->v[0].z;
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        float l = sqrtf(nx * nx + ny * ny + nz * nz);
        float nd = 0.0f;
        if (l > 1e-6f) nd = (nx * LIGHT[0] + ny * LIGHT[1] + nz * LIGHT[2]) / l;
        /* hard 2-tone (+rim) cel bands */
        float shade = (nd > 0.45f) ? 1.08f : ((nd > 0.05f) ? 0.80f : 0.55f);
        float r = t->c[0] * shade, g = t->c[1] * shade, b = t->c[2] * shade;
        if (tint_amt > 0.0f) {
            r = r * (1.0f - tint_amt) + tint[0] * tint_amt;
            g = g * (1.0f - tint_amt) + tint[1] * tint_amt;
            b = b * (1.0f - tint_amt) + tint[2] * tint_amt;
        }
        if (alpha_flash > 0.0f) {
            r = r + (1.0f - r) * alpha_flash;
            g = g + (1.0f - g) * alpha_flash;
            b = b + (1.0f - b) * alpha_flash;
        }
        glColor3f(gl_clampf(r, 0, 1), gl_clampf(g, 0, 1), gl_clampf(b, 0, 1));
        glVertex3f(t->v[0].x, t->v[0].y, t->v[0].z);
        glVertex3f(t->v[1].x, t->v[1].y, t->v[1].z);
        glVertex3f(t->v[2].x, t->v[2].y, t->v[2].z);
    }
    glEnd();
}

/* ---------------- ship models (nose toward +Y) ---------------- */
static void build_ship(Mesh *m, int ship, int player) {
    m->n = 0;
    float hull[3], wing[3], dark[3], trim[3], canopy[3] = { 0.28f, 0.92f, 1.0f };
    if (ship == SHIP_DART) {
        hull[0] = 0.90f; hull[1] = 0.94f; hull[2] = 0.99f;
        wing[0] = 0.12f; wing[1] = 0.70f; wing[2] = 0.96f;
        dark[0] = 0.16f; dark[1] = 0.24f; dark[2] = 0.45f;
        trim[0] = 1.00f; trim[1] = 0.42f; trim[2] = 0.18f;
    } else if (ship == SHIP_BASTION) {
        hull[0] = 0.78f; hull[1] = 0.84f; hull[2] = 0.88f;
        wing[0] = 0.28f; wing[1] = 0.42f; wing[2] = 0.56f;
        dark[0] = 0.18f; dark[1] = 0.24f; dark[2] = 0.34f;
        trim[0] = 0.98f; trim[1] = 0.74f; trim[2] = 0.16f;
    } else {
        /* AFX-01 VALKYRIE: classic blue/white twin-wing twin-pod arcade fighter */
        hull[0] = 0.88f; hull[1] = 0.92f; hull[2] = 0.99f;
        wing[0] = 0.18f; wing[1] = 0.34f; wing[2] = 0.88f;
        dark[0] = 0.10f; dark[1] = 0.16f; dark[2] = 0.46f;
        trim[0] = 0.96f; trim[1] = 0.26f; trim[2] = 0.32f;
    }
    if (player == 1) {
        float mh[3] = { 0.98f, 0.88f, 0.95f };
        float mw[3] = { 0.86f, 0.18f, 0.62f };
        float md[3] = { 0.42f, 0.10f, 0.34f };
        float mt[3] = { 1.00f, 0.72f, 0.16f };
        memcpy(hull, mh, sizeof(mh));
        memcpy(wing, mw, sizeof(mw));
        memcpy(dark, md, sizeof(md));
        memcpy(trim, mt, sizeof(mt));
        canopy[0] = 1.0f; canopy[1] = 0.58f; canopy[2] = 0.88f;
    }

    if (ship == SHIP_DART) {
        /* VX-9 DART: sleek twin-boom forward-prong interceptor */
        mesh_box(m, 0.0f, -0.25f, 0.05f, 0.72f, 1.55f, 0.48f, wing);
        mesh_nose(m, 0.0f, 0.52f, 0.05f, 0.68f, 0.44f, 0.0f, 1.85f, 0.02f, hull);
        /* twin forward needle cannon prongs */
        mesh_box(m, -0.62f, 0.35f, 0.06f, 0.22f, 1.75f, 0.30f, hull);
        mesh_box(m,  0.62f, 0.35f, 0.06f, 0.22f, 1.75f, 0.30f, hull);
        mesh_nose(m, -0.62f, 1.22f, 0.06f, 0.22f, 0.28f, -0.62f, 2.25f, 0.04f, trim);
        mesh_nose(m,  0.62f, 1.22f, 0.06f, 0.22f, 0.28f,  0.62f, 2.25f, 0.04f, trim);
        /* swept outer blades */
        mesh_wing(m,  0.65f,  0.15f,  1.85f, -0.85f,  1.75f, -1.30f,  0.65f, -0.95f, 0.0f, 0.16f, wing);
        mesh_wing(m, -0.65f, -0.95f, -1.75f, -1.30f, -1.85f, -0.85f, -0.65f,  0.15f, 0.0f, 0.16f, wing);
        /* outer tip pods */
        mesh_box(m, -1.65f, -0.85f, 0.10f, 0.34f, 0.90f, 0.32f, hull);
        mesh_box(m,  1.65f, -0.85f, 0.10f, 0.34f, 0.90f, 0.32f, hull);
        /* canopy + twin thrusters */
        mesh_box(m, 0.0f, 0.15f, 0.34f, 0.36f, 0.68f, 0.22f, canopy);
        mesh_box(m, -0.45f, -1.15f, 0.0f, 0.36f, 0.42f, 0.40f, dark);
        mesh_box(m,  0.45f, -1.15f, 0.0f, 0.36f, 0.42f, 0.40f, dark);
    } else if (ship == SHIP_BASTION) {
        /* HV-4 BASTION: heavy twin-sponson armored gunship */
        mesh_box(m, 0.0f, -0.15f, 0.08f, 1.30f, 2.00f, 0.62f, dark);
        mesh_box(m, 0.0f, -0.05f, 0.22f, 0.95f, 1.55f, 0.48f, hull);
        mesh_nose(m, 0.0f, 0.85f, 0.08f, 1.15f, 0.52f, 0.0f, 1.75f, 0.02f, wing);
        /* heavy twin outer armored sponsons / wing pods */
        mesh_box(m, -1.45f, -0.30f, 0.05f, 0.88f, 1.85f, 0.56f, hull);
        mesh_box(m,  1.45f, -0.30f, 0.05f, 0.88f, 1.85f, 0.56f, hull);
        mesh_box(m, -1.45f,  0.55f, 0.14f, 0.42f, 0.85f, 0.38f, trim);
        mesh_box(m,  1.45f,  0.55f, 0.14f, 0.42f, 0.85f, 0.38f, trim);
        mesh_box(m, -2.05f, -0.60f, 0.02f, 0.42f, 1.25f, 0.36f, wing);
        mesh_box(m,  2.05f, -0.60f, 0.02f, 0.42f, 1.25f, 0.36f, wing);
        /* bridge struts + triple cannons + wide canopy */
        mesh_box(m,  0.0f,  1.15f, 0.16f, 0.30f, 1.15f, 0.28f, trim);
        mesh_box(m, -0.78f, -0.25f, 0.04f, 0.55f, 1.10f, 0.34f, wing);
        mesh_box(m,  0.78f, -0.25f, 0.04f, 0.55f, 1.10f, 0.34f, wing);
        mesh_box(m,  0.0f,  0.15f, 0.52f, 0.62f, 0.72f, 0.22f, canopy);
        mesh_box(m, -0.65f, -1.25f, 0.04f, 0.54f, 0.46f, 0.48f, dark);
        mesh_box(m,  0.65f, -1.25f, 0.04f, 0.54f, 0.46f, 0.48f, dark);
    } else {
        /* AFX-01 VALKYRIE: twin-wing chunky fighter matching ref-zanac-gmode29.png */
        /* central dark-blue stepped core */
        mesh_box(m, 0.0f, -0.25f, 0.05f, 0.92f, 1.85f, 0.52f, wing);
        mesh_nose(m, 0.0f, 0.68f, 0.05f, 0.80f, 0.46f, 0.0f, 1.65f, 0.04f, dark);
        /* twin forward white needle cannon prongs */
        mesh_box(m, -0.46f, 0.85f, 0.12f, 0.24f, 1.35f, 0.28f, hull);
        mesh_box(m,  0.46f, 0.85f, 0.12f, 0.24f, 1.35f, 0.28f, hull);
        mesh_nose(m, -0.46f, 1.52f, 0.12f, 0.24f, 0.26f, -0.46f, 2.25f, 0.10f, hull);
        mesh_nose(m,  0.46f, 1.52f, 0.12f, 0.24f, 0.26f,  0.46f, 2.25f, 0.10f, hull);
        /* inner royal-blue wing plates */
        mesh_wing(m,  0.42f,  0.30f,  1.65f, -0.40f,  1.60f, -1.20f,  0.42f, -1.10f, 0.0f, 0.18f, wing);
        mesh_wing(m, -0.42f, -1.10f, -1.60f, -1.20f, -1.65f, -0.40f, -0.42f,  0.30f, 0.0f, 0.18f, wing);
        /* chunky white twin outer wing pods with accent trim */
        mesh_box(m, -1.48f, -0.62f, 0.12f, 0.62f, 1.32f, 0.42f, hull);
        mesh_box(m,  1.48f, -0.62f, 0.12f, 0.62f, 1.32f, 0.42f, hull);
        mesh_nose(m, -1.48f, 0.04f, 0.12f, 0.56f, 0.36f, -1.48f, 0.62f, 0.08f, hull);
        mesh_nose(m,  1.48f, 0.04f, 0.12f, 0.56f, 0.36f,  1.48f, 0.62f, 0.08f, hull);
        mesh_box(m, -1.52f, -0.78f, 0.35f, 0.24f, 0.64f, 0.14f, trim);
        mesh_box(m,  1.52f, -0.78f, 0.35f, 0.24f, 0.64f, 0.14f, trim);
        /* glowing cockpit + twin rear engine bells */
        mesh_box(m,  0.0f,  0.05f, 0.38f, 0.42f, 0.72f, 0.22f, canopy);
        mesh_box(m, -0.44f, -1.28f, 0.02f, 0.38f, 0.42f, 0.40f, dark);
        mesh_box(m,  0.44f, -1.28f, 0.02f, 0.38f, 0.42f, 0.40f, dark);
    }
}

static void draw_thruster(float x, float y, float z, float len, float w, int frame, int player) {
    float fl = 0.8f + 0.2f * sinf((float)frame * 0.9f + x * 3.0f);
    glDisable(GL_CULL_FACE);
    glBegin(GL_TRIANGLES);
    if (player == 1) glColor3f(1.0f, 0.45f, 0.85f); else glColor3f(0.35f, 0.85f, 1.0f);
    glVertex3f(x - w, y, z);
    glVertex3f(x + w, y, z);
    glColor3f(1.0f, 1.0f, 0.9f);
    glVertex3f(x, y - len * fl, z);
    glVertex3f(x - w * 0.5f, y, z + w * 0.6f);
    glVertex3f(x + w * 0.5f, y, z + w * 0.6f);
    glVertex3f(x, y - len * 0.7f * fl, z);
    glEnd();
    glEnable(GL_CULL_FACE);
}

/* ---------------- camera ---------------- */
static void mat_perspective(float fovy, float aspect, float zn, float zf) {
    float f = 1.0f / tanf(fovy * 0.5f * 3.14159265f / 180.0f);
    float m[16] = { f / aspect, 0, 0, 0,  0, f, 0, 0,  0, 0, (zf + zn) / (zn - zf), -1,  0, 0, 2 * zf * zn / (zn - zf), 0 };
    glLoadMatrixf(m);
}

static void norm3(float *v) {
    float l = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 1e-6f) { v[0] /= l; v[1] /= l; v[2] /= l; }
}

static void mat_lookat(V3 eye, V3 at, V3 up) {
    float f[3] = { at.x - eye.x, at.y - eye.y, at.z - eye.z };
    norm3(f);
    float u[3] = { up.x, up.y, up.z };
    float s[3] = { f[1] * u[2] - f[2] * u[1], f[2] * u[0] - f[0] * u[2], f[0] * u[1] - f[1] * u[0] };
    norm3(s);
    float uu[3] = { s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0] };
    float m[16] = {
        s[0], uu[0], -f[0], 0,
        s[1], uu[1], -f[1], 0,
        s[2], uu[2], -f[2], 0,
        0, 0, 0, 1
    };
    glLoadMatrixf(m);
    glTranslatef(-eye.x, -eye.y, -eye.z);
}

void render_init_gl(void) {
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glShadeModel(GL_FLAT);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glDisable(GL_LIGHTING);
}

/* ---------------- backgrounds ---------------- */
static float hashf(int n) {
    uint32_t x = (uint32_t)n * 2654435761u;
    x ^= x >> 15; x *= 2246822519u; x ^= x >> 13;
    return (float)(x & 0xFFFFu) / 65535.0f;
}

static void quad3(float x0, float y0, float x1, float y1, float z) {
    glVertex3f(x0, y0, z); glVertex3f(x1, y0, z); glVertex3f(x1, y1, z); glVertex3f(x0, y1, z);
}

static void draw_terrain(const GameState *gs) {
    int st = gs->stage - 1;
    if (st < 0) st = 0;
    if (st >= NSTAGES) st = NSTAGES - 1;
    const StageSpec *sp = &STAGE_SPECS[st];
    float scroll = gs->scroll;
    const float tile = 3.2f;
    float X0 = -52.0f, X1 = 52.0f;
    float Y0 = -32.0f, Y1 = 38.0f;

    glDisable(GL_CULL_FACE);
    /* Pure black base background */
    glBegin(GL_QUADS);
    glColor3f(0.0f, 0.0f, 0.0f);
    quad3(X0, Y0, X1, Y1, -1.30f);
    glEnd();

    /* Subtle dark recessed neon-tinted panel cells (like G-MODE Zanac grid) */
    int row0 = (int)floorf(scroll / tile) - 11;
    glBegin(GL_QUADS);
    for (int r = 0; r < 24; r++) {
        int ri = row0 + r;
        float y0 = (float)ri * tile - scroll;
        for (int c = -16; c <= 15; c++) {
            float x0 = (float)c * tile;
            if (((ri + c) & 1) == 0)
                glColor3f(sp->floor_a[0], sp->floor_a[1], sp->floor_a[2]);
            else
                glColor3f(sp->floor_b[0], sp->floor_b[1], sp->floor_b[2]);
            quad3(x0 + 0.16f, y0 + 0.16f, x0 + tile - 0.16f, y0 + tile - 0.16f, -1.22f);
        }
    }
    glEnd();

    /* Crisp per-stage neon grid lines (soft outer glow + sharp core) */
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glLineWidth(3.2f);
    glBegin(GL_LINES);
    glColor4f(sp->accent[0], sp->accent[1], sp->accent[2], 0.24f);
    for (int c = -16; c <= 16; c++) {
        float x = (float)c * tile;
        glVertex3f(x, Y0, -1.16f); glVertex3f(x, Y1, -1.16f);
    }
    for (int r = 0; r < 24; r++) {
        float y = (float)(row0 + r) * tile - scroll;
        glVertex3f(X0, y, -1.16f); glVertex3f(X1, y, -1.16f);
    }
    glEnd();

    glLineWidth(1.4f);
    glBegin(GL_LINES);
    glColor4f(sp->accent[0], sp->accent[1], sp->accent[2], 0.68f);
    for (int c = -16; c <= 16; c++) {
        float x = (float)c * tile;
        glVertex3f(x, Y0, -1.12f); glVertex3f(x, Y1, -1.12f);
    }
    for (int r = 0; r < 24; r++) {
        float y = (float)(row0 + r) * tile - scroll;
        glVertex3f(X0, y, -1.12f); glVertex3f(X1, y, -1.12f);
    }
    glEnd();

    /* Subtle neon circuit nodes at alternate grid intersections */
    glPointSize(3.5f);
    glBegin(GL_POINTS);
    glColor4f(sp->accent[0], sp->accent[1], sp->accent[2], 0.55f);
    for (int r = 0; r < 24; r += 2) {
        float y = (float)(row0 + r) * tile - scroll;
        for (int c = -16; c <= 16; c += 2) glVertex3f((float)c * tile, y, -1.08f);
    }
    glEnd();
    glDisable(GL_BLEND);

    /* Sparser, non-repeating, broken-up side barriers (absent in parts) */
    Mesh m;
    float wallc[3] = {
        gl_clampf(sp->wall[0] * 1.15f + 0.12f, 0.0f, 1.0f),
        gl_clampf(sp->wall[1] * 1.15f + 0.12f, 0.0f, 1.0f),
        gl_clampf(sp->wall[2] * 1.15f + 0.12f, 0.0f, 1.0f)
    };
    float darkw[3] = { wallc[0] * 0.45f, wallc[1] * 0.45f, wallc[2] * 0.45f };
    float acc[3] = { sp->accent[0], sp->accent[1], sp->accent[2] };
    float seg = 6.4f;
    int s0 = (int)floorf(scroll / seg) - 6;
    glEnable(GL_CULL_FACE);
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 14; i++) {
            int si = s0 + i;
            float h0 = hashf(si * 17 + side * 31 + st * 97);
            if (h0 < 0.58f) continue; /* open void for ~58% of edge segments */
            float h1 = hashf(si * 29 + side * 13 + 7);
            float h2 = hashf(si * 43 + side * 5 + 19);
            float y = (float)si * seg - scroll + (h1 - 0.5f) * 2.2f;
            float wx = (float)side * (FIELD_X + 2.8f + h2 * 5.2f);
            m.n = 0;
            if (sp->style == 3 || h1 > 0.68f) {
                float rr = 1.2f + 1.4f * h2;
                mesh_octa(&m, 0.0f, 0.0f, 0.2f, rr, rr * 1.15f, wallc);
                mesh_box(&m, 0.0f, 0.0f, 0.4f, rr * 0.5f, rr * 0.5f, 0.3f, acc);
            } else if (h1 > 0.34f) {
                float len = 2.2f + h2 * 2.8f;
                mesh_box(&m, 0.0f, 0.0f, 0.2f, 2.2f, len, 1.3f, wallc);
                mesh_box(&m, -(float)side * 0.6f, 0.0f, 0.92f, 0.35f, len * 0.72f, 0.22f, acc);
                mesh_box(&m, (float)side * 0.3f, 0.0f, 0.88f, 0.8f, len * 0.45f, 0.16f, darkw);
            } else {
                mesh_prism(&m, 0.0f, 0.0f, 0.3f, 1.3f, 1.2f, 6, 0.5f, wallc, darkw);
                mesh_box(&m, 0.0f, 0.0f, 0.98f, 0.9f, 0.9f, 0.22f, acc);
            }
            glPushMatrix();
            glTranslatef(wx, y, 0.0f);
            glRotatef(18.0f, 1, 0, 0);
            draw_mesh(&m, 0.08f, 0.0f, acc, 0.0f);
            glPopMatrix();
        }
    }
}

static void draw_hazards(const GameState *gs) {
    int st = gs->stage - 1;
    if (st < 0) st = 0;
    if (st >= NSTAGES) st = NSTAGES - 1;
    const StageSpec *sp = &STAGE_SPECS[st];
    Mesh m;
    for (int i = 0; i < MAX_HAZARDS; i++) {
        const Hazard *h = &gs->hazards[i];
        if (!h->active) continue;
        m.n = 0;
        float body[3] = {
            gl_clampf(sp->wall[0] * 1.35f + 0.18f, 0.0f, 1.0f),
            gl_clampf(sp->wall[1] * 1.35f + 0.18f, 0.0f, 1.0f),
            gl_clampf(sp->wall[2] * 1.35f + 0.18f, 0.0f, 1.0f)
        };
        float dark[3] = { 0.10f, 0.11f, 0.15f };
        float warn[3] = { 1.00f, 0.52f, 0.12f };
        float acc[3]  = { sp->accent[0], sp->accent[1], sp->accent[2] };
        float sx = h->hw * 1.92f, sy = h->hh * 1.92f;
        if (h->style == 1) {
            float r = (h->hw + h->hh) * 0.52f;
            float rock[3] = { 0.56f, 0.50f, 0.44f };
            float crater[3] = { 0.28f, 0.24f, 0.22f };
            mesh_octa(&m, 0.0f, 0.0f, 0.4f, r * 1.05f, r * 0.95f, rock);
            mesh_prism(&m, 0.18f, -0.12f, 0.55f, r * 0.68f, r * 0.72f, 6, 0.4f, rock, crater);
            mesh_box(&m, -r * 0.25f, r * 0.22f, 0.85f, r * 0.35f, r * 0.35f, 0.22f, warn);
        } else if (h->style == 0) {
            mesh_box(&m, 0.0f, 0.0f, 0.45f, sx, sy, 1.25f, body);
            mesh_box(&m, 0.0f, 0.0f, 1.12f, sx * 0.74f, sy * 0.74f, 0.22f, dark);
            mesh_box(&m, 0.0f,  sy * 0.32f, 1.24f, sx * 0.82f, 0.24f, 0.16f, warn);
            mesh_box(&m, 0.0f, -sy * 0.32f, 1.24f, sx * 0.82f, 0.24f, 0.16f, warn);
            mesh_box(&m, 0.0f, 0.0f, 1.26f, sx * 0.34f, sy * 0.34f, 0.22f, acc);
        } else {
            mesh_box(&m, 0.0f, 0.0f, 0.45f, sx, sy, 1.35f, dark);
            mesh_box(&m, 0.0f, 0.0f, 1.15f, sx * 0.82f, sy * 0.82f, 0.24f, body);
            mesh_box(&m, -sx * 0.36f,  sy * 0.36f, 1.26f, 0.42f, 0.42f, 0.22f, warn);
            mesh_box(&m,  sx * 0.36f,  sy * 0.36f, 1.26f, 0.42f, 0.42f, 0.22f, warn);
            mesh_box(&m, -sx * 0.36f, -sy * 0.36f, 1.26f, 0.42f, 0.42f, 0.22f, warn);
            mesh_box(&m,  sx * 0.36f, -sy * 0.36f, 1.26f, 0.42f, 0.42f, 0.22f, warn);
        }
        float wt = (float)gs->frame * 0.036f + (float)i * 1.17f;
        glPushMatrix();
        glTranslatef(h->x, h->y, 0.0f);
        glRotatef(18.0f + 9.0f * sinf(wt), 1.0f, 0.0f, 0.0f);
        glRotatef(8.5f * cosf(wt * 0.85f), 0.0f, 1.0f, 0.0f);
        if (h->style == 1) glRotatef(h->rot, 0.2f, 0.15f, 1.0f);
        draw_mesh(&m, 0.09f, 0.0f, warn, 0.0f);
        glPopMatrix();
    }
}

static void draw_digit_badge(float x, float y, float size, int num);

/* ---------------- entities ---------------- */
static void draw_enemy(const GameState *gs, const Enemy *e) {
    Mesh m;
    m.n = 0;
    float body[3] = { 0.75f, 0.25f, 0.30f };
    float trim[3] = { 0.95f, 0.80f, 0.30f };
    float z = e->ground ? -0.4f : 0.6f;
    switch (e->kind) {
    case EK_DUSTER:
        body[0] = 0.35f; body[1] = 0.55f; body[2] = 0.95f;
        mesh_octa(&m, 0, 0, 0, 0.7f, 0.9f, body);
        mesh_wing(&m, 0.4f, 0.2f, 1.2f, 0.6f, 1.1f, 0.1f, 0.4f, -0.2f, 0, 0.08f, trim);
        mesh_wing(&m, -0.4f, -0.2f, -1.1f, 0.1f, -1.2f, 0.6f, -0.4f, 0.2f, 0, 0.08f, trim);
        break;
    case EK_SIG:
        body[0] = 0.95f; body[1] = 0.55f; body[2] = 0.15f;
        mesh_nose(&m, 0, 0.6f, 0, 1.1f, 0.5f, 0, -1.0f, 0, body);
        mesh_box(&m, 0, 0.6f, 0, 1.1f, 0.3f, 0.5f, trim);
        break;
    case EK_UMBER:
        body[0] = 0.65f; body[1] = 0.30f; body[2] = 0.80f;
        mesh_prism(&m, 0, 0, 0, 0.8f, 0.5f, 6, (float)e->t * 0.05f, trim, body);
        break;
    case EK_FORMATION:
        body[0] = 0.90f; body[1] = 0.85f; body[2] = 0.30f;
        mesh_octa(&m, 0, 0, 0, 0.55f, 0.8f, body);
        break;
    case EK_SPINNER:
        body[0] = 0.30f; body[1] = 0.85f; body[2] = 0.55f;
        mesh_prism(&m, 0, 0, 0, 0.75f, 0.4f, 3, (float)e->t * 0.12f, trim, body);
        break;
    case EK_LOGA:
        body[0] = 0.85f; body[1] = 0.35f; body[2] = 0.55f;
        mesh_box(&m, 0, 0, 0, 1.3f, 1.0f, 0.5f, body);
        mesh_box(&m, 0, 0, 0.3f, 0.6f, 0.5f, 0.2f, trim);
        break;
    case EK_CARLA:
        body[0] = 0.55f; body[1] = 0.60f; body[2] = 0.68f;
        mesh_prism(&m, 0, 0, 0, 1.0f, 0.7f, 8, 0.3f, trim, body);
        mesh_octa(&m, 0, 0, 0.5f, 0.45f, 0.45f, body);
        break;
    case EK_GIZA:
        body[0] = 0.45f; body[1] = 0.48f; body[2] = 0.58f;
        mesh_box(&m, 0, 0, 0, 2.6f, 1.8f, 0.7f, body);
        mesh_nose(&m, 0, -0.9f, 0, 2.6f, 0.7f, 0, -1.8f, 0, body);
        mesh_box(&m, 0.8f, 0.2f, 0.45f, 0.5f, 0.5f, 0.3f, trim);
        mesh_box(&m, -0.8f, 0.2f, 0.45f, 0.5f, 0.5f, 0.3f, trim);
        break;
    case EK_SART:
        body[0] = 0.95f; body[1] = 0.30f; body[2] = 0.75f;
        mesh_octa(&m, 0, 0, 0, 0.75f, 0.75f, body);
        mesh_prism(&m, 0, 0, 0, 1.0f, 0.15f, 8, (float)e->t * 0.08f, trim, trim);
        break;
    case EK_TURRET:
        body[0] = 0.50f; body[1] = 0.52f; body[2] = 0.58f;
        mesh_prism(&m, 0, 0, 0, 0.9f, 0.6f, 8, 0.39f, body, body);
        mesh_box(&m, 0, -0.6f, 0.45f, 0.3f, 1.0f, 0.25f, trim);
        mesh_octa(&m, 0, 0, 0.45f, 0.45f, 0.45f, trim);
        break;
    case EK_DISTRO:
        body[0] = 0.25f; body[1] = 0.75f; body[2] = 0.45f;
        mesh_box(&m, 0, 0, 0.1f, 1.6f, 1.6f, 0.9f, body);
        mesh_box(&m, 0, 0, 0.62f, 1.1f, 1.1f, 0.15f, trim);
        break;
    case EK_BOX:
        body[0] = 0.80f; body[1] = 0.62f; body[2] = 0.25f;
        if (e->hits >= 3) {
            if (e->num == 0) { body[0] = 0.25f; body[1] = 0.55f; body[2] = 1.0f; }
            else if (e->num == 1) { body[0] = 0.95f; body[1] = 0.35f; body[2] = 0.35f; }
            else { body[0] = 0.45f; body[1] = 0.45f; body[2] = 0.45f; }
        }
        mesh_box(&m, 0, 0, 0, 1.2f, 1.2f, 0.9f, body);
        break;
    default:
        mesh_box(&m, 0, 0, 0, 1, 1, 1, body);
        break;
    }
    glPushMatrix();
    glTranslatef(e->x, e->y, z);
    if (!e->ground && e->kind != EK_BOX) {
        glRotatef(24.0f, 1, 0, 0);
        glRotatef(12.0f * sinf((float)e->t * 0.06f + e->ox), 0, 1, 0);
    } else {
        float wt = (float)gs->frame * 0.042f + e->ox * 0.7f;
        glRotatef(17.0f + 8.5f * sinf(wt), 1, 0, 0);
        glRotatef(8.0f * cosf(wt * 0.82f), 0, 1, 0);
    }
    glScalef(1.55f, 1.55f, 1.55f);
    if (e->kind == EK_DUSTER || e->kind == EK_SIG) glRotatef(180.0f, 0, 0, 1);
    draw_mesh(&m, 0.075f, 0.0f, trim, e->flash > 0 ? 0.75f : 0.0f);
    glPopMatrix();
    if (e->kind == EK_DISTRO) draw_digit_badge(e->x, e->y, 1.25f, e->num);
    (void)gs;
}

static void draw_boss(const GameState *gs) {
    const Boss *b = &gs->boss;
    if (!b->active) return;
    int st = gs->stage - 1;
    if (st < 0) st = 0;
    if (st >= NSTAGES) st = NSTAGES - 1;

    static const float PCB_MAIN[NSTAGES][3] = {
        {0.84f, 0.68f, 0.20f}, /* 1: Burnished Gold */
        {0.66f, 0.44f, 0.88f}, /* 2: Violet Chrome */
        {0.58f, 0.74f, 0.24f}, /* 3: Reactor Brass */
        {0.88f, 0.56f, 0.18f}, /* 4: Amber Industrial */
        {0.76f, 0.34f, 0.62f}, /* 5: Magenta Alloy */
        {0.38f, 0.58f, 0.88f}, /* 6: Cobalt Titanium */
        {0.86f, 0.32f, 0.24f}, /* 7: Crimson Copper */
        {0.84f, 0.88f, 0.94f}, /* 8: Pearl-Gold Citadel */
    };
    float gold[3]  = { PCB_MAIN[st][0], PCB_MAIN[st][1], PCB_MAIN[st][2] };
    float gold2[3] = { gold[0] * 0.72f, gold[1] * 0.72f, gold[2] * 0.72f };
    float dark[3]  = { 0.08f, 0.08f, 0.10f };
    float slat[3]  = { 0.96f, 0.26f, 0.08f };
    float pod[3]   = { 0.95f, 0.34f, 0.10f };
    float eye[3]   = { 1.00f, 0.82f, 0.22f };
    float trace[3] = { STAGE_SPECS[st].accent[0], STAGE_SPECS[st].accent[1], STAGE_SPECS[st].accent[2] };

    Mesh m;
    m.n = 0;

    /* Central spine / bridge connecting left & right PCB wings */
    mesh_box(&m, 0.0f, 0.1f, 0.45f, 3.6f, 4.4f, 1.45f, gold2);
    mesh_box(&m, 0.0f, 0.2f, 1.24f, 2.2f, 3.4f, 0.22f, gold);
    /* Left & right segmented PCB decks */
    float wing_h = (st % 2 == 0) ? 5.6f : 4.8f;
    mesh_box(&m, -4.4f, 0.0f, 0.40f, 5.6f, wing_h, 1.35f, gold);
    mesh_box(&m,  4.4f, 0.0f, 0.40f, 5.6f, wing_h, 1.35f, gold);

    /* Left wing recessed dark vent-grid bay (circular exhaust cutouts) */
    mesh_box(&m, -4.4f, 0.2f, 1.12f, 4.1f, 3.5f, 0.20f, dark);
    for (int r = 0; r < 2; r++) {
        for (int c = 0; c < 2; c++) {
            float vx = -5.4f + (float)c * 2.0f;
            float vy = -0.6f + (float)r * 1.6f;
            mesh_prism(&m, vx, vy, 1.25f, 0.62f, 0.16f, 8, 0.39f, gold2, dark);
            mesh_prism(&m, vx, vy, 1.34f, 0.34f, 0.12f, 8, 0.39f, dark, dark);
        }
    }

    /* Right wing recessed radiator bay with glowing orange-red slats */
    mesh_box(&m, 4.4f, 0.2f, 1.12f, 4.1f, 3.5f, 0.20f, dark);
    for (int r = 0; r < 3; r++) {
        float sy = -0.95f + (float)r * 1.05f;
        mesh_box(&m, 3.55f, sy, 1.26f, 1.55f, 0.42f, 0.18f, slat);
        mesh_box(&m, 5.25f, sy, 1.26f, 1.55f, 0.42f, 0.18f, slat);
    }

    /* Stage-specific PCB silhouette extensions */
    if (st == 1 || st == 5) {
        mesh_box(&m, -6.2f, -3.4f, 0.35f, 2.0f, 2.6f, 1.15f, gold2);
        mesh_box(&m,  6.2f, -3.4f, 0.35f, 2.0f, 2.6f, 1.15f, gold2);
        mesh_box(&m, -6.2f, -3.6f, 1.00f, 0.7f, 1.8f, 0.18f, trace);
        mesh_box(&m,  6.2f, -3.6f, 1.00f, 0.7f, 1.8f, 0.18f, trace);
    } else if (st == 2 || st == 6) {
        mesh_box(&m, -7.8f,  2.2f, 0.35f, 2.6f, 1.8f, 1.10f, gold2);
        mesh_box(&m,  7.8f,  2.2f, 0.35f, 2.6f, 1.8f, 1.10f, gold2);
        mesh_box(&m, -7.8f, -2.2f, 0.35f, 2.6f, 1.8f, 1.10f, gold2);
        mesh_box(&m,  7.8f, -2.2f, 0.35f, 2.6f, 1.8f, 1.10f, gold2);
    } else if (st == 3 || st == 7) {
        mesh_box(&m, 0.0f, -3.2f, 0.45f, 2.8f, 2.6f, 1.25f, gold);
        mesh_box(&m, 0.0f, -3.6f, 1.16f, 1.4f, 1.4f, 0.22f, slat);
        mesh_box(&m, 0.0f,  3.2f, 0.55f, 9.2f, 1.6f, 1.10f, gold2);
    } else {
        mesh_box(&m, -7.6f,  0.0f, 0.35f, 1.8f, 4.4f, 1.25f, gold2);
        mesh_box(&m,  7.6f,  0.0f, 0.35f, 1.8f, 4.4f, 1.25f, gold2);
        mesh_box(&m, -7.9f, -2.4f, 0.40f, 2.2f, 1.6f, 1.20f, gold);
        mesh_box(&m,  7.9f, -2.4f, 0.40f, 2.2f, 1.6f, 1.20f, gold);
    }

    /* Four angled corner cannon pods with glowing red-orange eyes */
    static const float cpx[4] = { -8.1f, 8.1f, -8.1f, 8.1f };
    static const float cpy[4] = {  2.4f, 2.4f, -2.4f, -2.4f };
    for (int k = 0; k < 4; k++) {
        mesh_prism(&m, cpx[k], cpy[k], 1.05f, 1.12f, 1.00f, 8, 0.39f, dark, gold2);
        mesh_prism(&m, cpx[k], cpy[k], 1.62f, 0.72f, 0.24f, 8, 0.39f, pod, pod);
        mesh_box(&m, cpx[k], cpy[k], 1.78f, 0.38f, 0.38f, 0.14f, eye);
    }

    /* PCB trace strips along top and bottom edge */
    mesh_box(&m, 0.0f,  2.55f, 1.15f, 11.4f, 0.24f, 0.16f, trace);
    mesh_box(&m, 0.0f, -2.55f, 1.15f, 11.4f, 0.24f, 0.16f, trace);

    glPushMatrix();
    glTranslatef(b->x, b->y, 0.0f);
    glRotatef(10.0f, 1, 0, 0);
    draw_mesh(&m, 0.13f, 0.0f, gold, 0.0f);
    glPopMatrix();

    /* Glowing orange/magenta destructible cores */
    for (int c = 0; c < MAX_CORES; c++) {
        const Core *co = &b->cores[c];
        if (!co->active) continue;
        m.n = 0;
        float ringc[3] = { 0.96f, 0.32f, 0.10f };
        float corec[3] = { 1.00f, 0.92f, 0.45f };
        float pulse = 0.5f + 0.5f * sinf((float)gs->frame * 0.18f + (float)c);
        corec[1] = 0.65f + 0.30f * pulse;
        mesh_prism(&m, 0, 0, 1.45f, 1.35f, 0.55f, 10, 0.2f, ringc, dark);
        mesh_octa(&m, 0, 0, 2.05f, 0.85f, 0.85f, corec);
        glPushMatrix();
        glTranslatef(co->x, co->y, 0.0f);
        glRotatef(14.0f, 1, 0, 0);
        glRotatef((float)gs->frame * 2.2f, 0, 0, 1);
        draw_mesh(&m, 0.09f, 0.0f, corec, co->flash > 0 ? 0.85f : 0.0f);
        glPopMatrix();
    }
    /* Sub-turrets */
    for (int t = 0; t < MAX_BTUR; t++) {
        const BTurret *bt = &b->turrets[t];
        if (!bt->active) continue;
        m.n = 0;
        float tc[3] = { 0.35f, 0.36f, 0.42f };
        float tt[3] = { 1.00f, 0.45f, 0.12f };
        mesh_prism(&m, 0, 0, 1.40f, 0.95f, 0.65f, 6, 0.5f, tc, dark);
        mesh_box(&m, 0, -0.82f, 1.72f, 0.34f, 1.15f, 0.32f, tt);
        glPushMatrix();
        glTranslatef(bt->x, bt->y, 0.0f);
        glRotatef(16.0f, 1, 0, 0);
        draw_mesh(&m, 0.08f, 0.0f, tt, bt->flash > 0 ? 0.85f : 0.0f);
        glPopMatrix();
    }
}

static void disc(float x, float y, float z, float r, int n) {
    glBegin(GL_TRIANGLE_FAN);
    glVertex3f(x, y, z);
    for (int i = 0; i <= n; i++) {
        float a = 6.2831853f * (float)i / (float)n;
        glVertex3f(x + cosf(a) * r, y + sinf(a) * r, z);
    }
    glEnd();
}

static void ring(float x, float y, float z, float r, int n) {
    glBegin(GL_LINE_LOOP);
    for (int i = 0; i < n; i++) {
        float a = 6.2831853f * (float)i / (float)n;
        glVertex3f(x + cosf(a) * r, y + sinf(a) * r, z);
    }
    glEnd();
}

static void draw_bullets(const GameState *gs) {
    glDisable(GL_CULL_FACE);
    /* player shots */
    for (int i = 0; i < MAX_PSHOTS; i++) {
        const PShot *s = &gs->shots[i];
        if (!s->active) continue;
        float cr = 0.6f, cg = 0.95f, cb = 1.0f;
        if (s->owner == 1) { cr = 1.0f; cg = 0.78f; cb = 0.35f; }
        if (s->kind == 1) { cr = 1.0f; cg = 0.9f; cb = 0.3f; }
        if (s->kind == 2) { cr = 0.5f; cg = 1.0f; cb = 0.6f; }
        if (s->kind == 5) { cr = 0.9f; cg = 0.55f; cb = 1.0f; }
        if (s->kind == 6) { cr = 0.45f; cg = 0.85f; cb = 1.0f; }
        int slv = s->lv;
        if (s->kind == 8) {
            float f = (float)s->life / 36.0f;
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(1.0f, 0.85f, 0.45f, 0.35f + 0.5f * f);
            glLineWidth(10.0f + 2.0f * (float)slv);
            ring(s->x, s->y, 0.85f, s->r, 48);
            glColor4f(1.0f, 1.0f, 1.0f, 0.9f * f + 0.1f);
            glLineWidth(3.0f);
            ring(s->x, s->y, 0.86f, s->r * 0.96f, 48);
            if (slv >= 2) {
                glColor4f(0.45f, 0.95f, 1.0f, 0.65f * f);
                glLineWidth(4.0f);
                ring(s->x, s->y, 0.87f, s->r * 0.78f, 40);
            }
            if (slv >= 3) {
                glColor4f(1.0f, 0.55f, 0.95f, 0.75f * f);
                glLineWidth(5.0f);
                ring(s->x, s->y, 0.88f, s->r * 0.58f, 36);
            }
            glLineWidth(1.0f);
            glDisable(GL_BLEND);
            continue;
        }
        if (s->kind == 7) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(cr, cg, cb, 0.48f + 0.06f * (float)slv);
            disc(s->x, s->y, 0.8f, s->r, 20);
            if (slv >= 3) {
                glColor4f(0.85f, 0.55f, 1.0f, 0.55f);
                glLineWidth(3.0f);
                ring(s->x, s->y, 0.81f, s->r * 1.18f, 22);
            }
            if (slv >= 5) {
                glColor4f(1.0f, 0.95f, 0.55f, 0.85f);
                glLineWidth(4.0f);
                ring(s->x, s->y, 0.83f, s->r * 1.35f, 24);
            }
            glDisable(GL_BLEND);
            glColor3f(1, 1, 1);
            glLineWidth(2.0f + 0.4f * (float)slv);
            ring(s->x, s->y, 0.82f, s->r, 20);
            glLineWidth(1.0f);
            continue;
        }
        if (s->kind == 9) { cr = 1.0f; cg = 0.55f; cb = 0.2f; }
        float l = sqrtf(s->vx * s->vx + s->vy * s->vy);
        float dx = l > 0.001f ? s->vx / l : 0.0f;
        float dy = l > 0.001f ? s->vy / l : 1.0f;
        float lv_scale = 1.0f + 0.11f * (float)slv;
        float len = ((s->kind == 2) ? 3.0f : (s->kind == 9 ? 2.1f : 1.7f)) * (0.95f + 0.09f * (float)slv);
        float w = s->r * 1.15f * lv_scale;
        float px = -dy * w, py = dx * w;
        if (slv >= 3) {
            /* Progressive overcharge outer halo */
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            float halo = (slv >= 5) ? 2.8f : 2.1f;
            glColor4f(cr, cg, cb, (slv >= 5) ? 0.52f : 0.34f);
            glBegin(GL_QUADS);
            glVertex3f(s->x + px * halo, s->y + py * halo, 0.78f);
            glVertex3f(s->x - px * halo, s->y - py * halo, 0.78f);
            glVertex3f(s->x - dx * len * 1.25f - px * halo, s->y - dy * len * 1.25f - py * halo, 0.78f);
            glVertex3f(s->x - dx * len * 1.25f + px * halo, s->y - dy * len * 1.25f + py * halo, 0.78f);
            glEnd();
            glDisable(GL_BLEND);
        }
        glColor3f(cr * 0.7f, cg * 0.7f, cb * 0.7f);
        glBegin(GL_QUADS);
        glVertex3f(s->x + px * 1.8f, s->y + py * 1.8f, 0.8f);
        glVertex3f(s->x - px * 1.8f, s->y - py * 1.8f, 0.8f);
        glVertex3f(s->x - dx * len - px * 1.8f, s->y - dy * len - py * 1.8f, 0.8f);
        glVertex3f(s->x - dx * len + px * 1.8f, s->y - dy * len + py * 1.8f, 0.8f);
        glEnd();
        glColor3f(1.0f, 1.0f, 1.0f);
        glBegin(GL_QUADS);
        glVertex3f(s->x + px, s->y + py, 0.82f);
        glVertex3f(s->x - px, s->y - py, 0.82f);
        glVertex3f(s->x - dx * len - px, s->y - dy * len - py, 0.82f);
        glVertex3f(s->x - dx * len + px, s->y - dy * len + py, 0.82f);
        glEnd();
        glColor3f(cr, cg, cb);
        disc(s->x + dx * 0.1f, s->y + dy * 0.1f, 0.83f, w * 1.3f, 8);
    }

    /* enemy bullets: dark outline, bright body, white core */
    for (int i = 0; i < MAX_EBUL; i++) {
        const EBul *b = &gs->ebul[i];
        if (!b->active) continue;
        float cr = 1.0f, cg = 0.2f, cb = 0.85f;
        if (b->color == 1) { cr = 1.0f; cg = 0.62f; cb = 0.08f; }
        if (b->color == 2) { cr = 0.15f; cg = 0.95f; cb = 1.0f; }
        if (b->color == 3) { cr = 0.25f; cg = 1.0f; cb = 0.30f; }
        if (b->color == 4) { cr = 1.0f; cg = 0.18f; cb = 0.15f; }
        if (b->color == 5) { cr = 1.0f; cg = 0.98f; cb = 0.92f; }
        if (b->kind == 2) {
            /* Hot-magenta boss Plasma Wave crescent */
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(1.0f, 0.15f, 0.78f, 0.55f);
            disc(b->x, b->y, 0.90f, b->r, 20);
            glColor4f(1.0f, 0.85f, 1.0f, 0.95f);
            glLineWidth(3.0f);
            ring(b->x, b->y, 0.93f, b->r, 20);
            glLineWidth(1.0f);
            glDisable(GL_BLEND);
            continue;
        }
        if (b->kind == 1) {
            /* Shootable crimson boss Homing Missile */
            float l = sqrtf(b->vx * b->vx + b->vy * b->vy);
            float dx = l > 0.001f ? b->vx / l : 0.0f, dy = l > 0.001f ? b->vy / l : -1.0f;
            float px = -dy, py = dx;
            float w = 0.42f, len = 1.65f;
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(1.0f, 0.45f, 0.10f, 0.75f);
            disc(b->x - dx * len, b->y - dy * len, 0.90f, 0.55f + 0.12f * sinf((float)gs->frame * 0.6f), 10);
            glDisable(GL_BLEND);
            glColor3f(0.10f, 0.0f, 0.02f);
            glBegin(GL_TRIANGLES);
            glVertex3f(b->x + dx * 0.55f, b->y + dy * 0.55f, 0.91f);
            glVertex3f(b->x - dx * len + px * w * 1.4f, b->y - dy * len + py * w * 1.4f, 0.91f);
            glVertex3f(b->x - dx * len - px * w * 1.4f, b->y - dy * len - py * w * 1.4f, 0.91f);
            glEnd();
            glColor3f(1.0f, 0.18f, 0.15f);
            glBegin(GL_TRIANGLES);
            glVertex3f(b->x + dx * 0.45f, b->y + dy * 0.45f, 0.93f);
            glVertex3f(b->x - dx * len * 0.9f + px * w, b->y - dy * len * 0.9f + py * w, 0.93f);
            glVertex3f(b->x - dx * len * 0.9f - px * w, b->y - dy * len * 0.9f - py * w, 0.93f);
            glEnd();
            glColor3f(1.0f, 0.95f, 0.85f);
            disc(b->x + dx * 0.15f, b->y + dy * 0.15f, 0.94f, 0.22f, 8);
            continue;
        }
        if (b->style == 1) {
            float l = sqrtf(b->vx * b->vx + b->vy * b->vy);
            float dx = l > 0.001f ? b->vx / l : 0.0f, dy = l > 0.001f ? b->vy / l : -1.0f;
            float px = -dy, py = dx;
            float w = 0.34f, len = 1.2f;
            glColor3f(0.03f, 0.0f, 0.05f);
            glBegin(GL_QUADS);
            glVertex3f(b->x + px * w * 1.7f + dx * 0.2f, b->y + py * w * 1.7f + dy * 0.2f, 0.9f);
            glVertex3f(b->x - px * w * 1.7f + dx * 0.2f, b->y - py * w * 1.7f + dy * 0.2f, 0.9f);
            glVertex3f(b->x - dx * len - px * w * 1.7f, b->y - dy * len - py * w * 1.7f, 0.9f);
            glVertex3f(b->x - dx * len + px * w * 1.7f, b->y - dy * len + py * w * 1.7f, 0.9f);
            glEnd();
            glColor3f(cr, cg, cb);
            glBegin(GL_QUADS);
            glVertex3f(b->x + px * w, b->y + py * w, 0.92f);
            glVertex3f(b->x - px * w, b->y - py * w, 0.92f);
            glVertex3f(b->x - dx * len * 0.85f - px * w, b->y - dy * len * 0.85f - py * w, 0.92f);
            glVertex3f(b->x - dx * len * 0.85f + px * w, b->y - dy * len * 0.85f + py * w, 0.92f);
            glEnd();
            glColor3f(1, 1, 1);
            disc(b->x, b->y, 0.93f, w * 0.55f, 8);
        } else {
            float r = 0.58f;
            glColor3f(0.04f, 0.0f, 0.06f);
            disc(b->x, b->y, 0.90f, r * 1.35f, 14);
            glColor3f(cr, cg, cb);
            disc(b->x, b->y, 0.92f, r, 14);
            glColor3f(1.0f, 0.95f, 1.0f);
            disc(b->x, b->y, 0.94f, r * 0.45f, 10);
        }
    }
    glEnable(GL_CULL_FACE);
}


/* Crisp high-contrast digit (0-7) drawn as world-space quads on a dark plate. */
static const uint8_t DIGIT_ROWS[8][5] = {
    {0x7,0x5,0x5,0x5,0x7}, {0x2,0x6,0x2,0x2,0x7}, {0x7,0x1,0x7,0x4,0x7}, {0x7,0x1,0x7,0x1,0x7},
    {0x5,0x5,0x7,0x1,0x1}, {0x7,0x4,0x7,0x1,0x7}, {0x7,0x4,0x7,0x5,0x7}, {0x7,0x1,0x1,0x2,0x2},
};

static void draw_digit_badge(float x, float y, float size, int num) {
    if (num < 0 || num > 7) return;
    float cw = size / 5.0f;
    float w = cw * 3.0f, h = cw * 5.0f;
    glDisable(GL_DEPTH_TEST);
    glColor3f(0.02f, 0.02f, 0.06f);
    glBegin(GL_QUADS);
    glVertex3f(x - w * 0.5f - cw * 0.9f, y - h * 0.5f - cw * 0.7f, 1.30f);
    glVertex3f(x + w * 0.5f + cw * 0.9f, y - h * 0.5f - cw * 0.7f, 1.30f);
    glVertex3f(x + w * 0.5f + cw * 0.9f, y + h * 0.5f + cw * 0.7f, 1.30f);
    glVertex3f(x - w * 0.5f - cw * 0.9f, y + h * 0.5f + cw * 0.7f, 1.30f);
    glEnd();
    glColor3f(1.0f, 0.95f, 0.35f);
    glLineWidth(2.0f);
    glBegin(GL_LINE_LOOP);
    glVertex3f(x - w * 0.5f - cw * 0.9f, y - h * 0.5f - cw * 0.7f, 1.31f);
    glVertex3f(x + w * 0.5f + cw * 0.9f, y - h * 0.5f - cw * 0.7f, 1.31f);
    glVertex3f(x + w * 0.5f + cw * 0.9f, y + h * 0.5f + cw * 0.7f, 1.31f);
    glVertex3f(x - w * 0.5f - cw * 0.9f, y + h * 0.5f + cw * 0.7f, 1.31f);
    glEnd();
    glColor3f(1.0f, 1.0f, 0.92f);
    glBegin(GL_QUADS);
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 3; c++) {
            if (!(DIGIT_ROWS[num][r] & (1u << (2 - c)))) continue;
            float px = x - w * 0.5f + (float)c * cw;
            float py = y + h * 0.5f - (float)(r + 1) * cw;
            glVertex3f(px, py, 1.32f);
            glVertex3f(px + cw, py, 1.32f);
            glVertex3f(px + cw, py + cw, 1.32f);
            glVertex3f(px, py + cw, 1.32f);
        }
    }
    glEnd();
    glEnable(GL_DEPTH_TEST);
}

static void beam_strip(float x0, float y0, float x1, float y1, float w, float z) {
    float dx = x1 - x0, dy = y1 - y0;
    float l = sqrtf(dx * dx + dy * dy);
    if (l < 0.001f) return;
    float px = -dy / l * w, py = dx / l * w;
    glBegin(GL_QUADS);
    glVertex3f(x0 + px, y0 + py, z); glVertex3f(x0 - px, y0 - py, z);
    glVertex3f(x1 - px, y1 - py, z); glVertex3f(x1 + px, y1 + py, z);
    glEnd();
}

static void draw_lightning_arc(float sx, float sy, float ex, float ey, float w, int frame,
                               uint32_t salt, float phase, float bend_amp, float jit_amp,
                               float r0, float g0, float b0, float r1, float g1, float b1, bool branches) {
    enum { SEG = 18 };
    float xs[SEG + 1], ys[SEG + 1];
    float dx = ex - sx, dy = ey - sy;
    float l = sqrtf(dx * dx + dy * dy);
    float nx = l > 0.001f ? -dy / l : 1.0f, ny = l > 0.001f ? dx / l : 0.0f;
    for (int k = 0; k <= SEG; k++) {
        float f = (float)k / (float)SEG;
        float env = sinf(f * 3.14159265f);
        uint32_t h = (uint32_t)(frame / 2) * 2654435761u + (uint32_t)k * 40503u + salt;
        h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15;
        float jit = ((float)(h & 1023u) / 1023.0f - 0.5f) * jit_amp;
        float bend = bend_amp * sinf(f * 6.2831853f + (float)frame * 0.32f + phase);
        xs[k] = sx + dx * f + nx * (jit + bend) * env;
        ys[k] = sy + dy * f + ny * (jit + bend) * env;
    }
    xs[SEG] = ex; ys[SEG] = ey;
    for (int pass = 0; pass < 3; pass++) {
        if (pass == 0) glColor4f(r0, g0, b0, 0.45f);
        else if (pass == 1) glColor4f(r1, g1, b1, 0.88f);
        else glColor4f(1.0f, 0.98f, 1.0f, 1.0f);
        float ww = pass == 0 ? w * 3.2f : (pass == 1 ? w * 1.55f : w * 0.52f);
        for (int k = 0; k < SEG; k++) beam_strip(xs[k], ys[k], xs[k + 1], ys[k + 1], ww, 1.05f + 0.01f * (float)pass);
    }
    if (branches) {
        for (int k = 3; k < SEG - 2; k += 4) {
            uint32_t h = (uint32_t)(frame / 2) * 1664525u + (uint32_t)k * 1013904223u + salt;
            float side = ((h & 1u) ? 1.0f : -1.0f);
            float blen = 1.15f + (float)((h >> 4) & 7u) * 0.16f;
            float bx = xs[k] + (nx * side * 0.85f + (dx / (l + 0.01f)) * 0.35f) * blen;
            float by = ys[k] + (ny * side * 0.85f + (dy / (l + 0.01f)) * 0.35f) * blen;
            glColor4f(r1, g1, b1, 0.80f);
            beam_strip(xs[k], ys[k], bx, by, w * 0.95f, 1.07f);
            glColor4f(1.0f, 0.98f, 1.0f, 0.95f);
            beam_strip(xs[k], ys[k], bx, by, w * 0.35f, 1.08f);
        }
    }
}

static void draw_beams(const GameState *gs) {
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    for (int i = 0; i < 2; i++) {
        const Player *p = &gs->players[i];
        if (!p->active || !p->alive || p->beam_t <= 0) continue;
        int lv = p->sub_level;
        float pulse = 0.5f + 0.5f * sinf((float)gs->frame * 0.45f);
        if (p->beam_kind == 1 && p->sub == 1) {
            /* Progressive Turbo Laser -> MAX "OH SHIT" TURBO CANNON */
            float w = 0.42f + 0.145f * (float)lv;
            float top = FIELD_TOP + 2.0f;
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(0.08f, 0.32f, 1.0f, 0.48f + 0.06f * (float)lv);
            beam_strip(p->x, p->y + 0.8f, p->x, top, w * (1.85f + 0.12f * (float)lv), 1.04f);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glColor4f(0.22f, 0.78f, 1.0f, 0.95f);
            beam_strip(p->x, p->y + 0.8f, p->x, top, w, 1.06f);
            glColor4f(1.0f, 1.0f, 1.0f, 1.0f);
            beam_strip(p->x, p->y + 0.8f, p->x, top, w * (0.34f + 0.05f * (float)lv), 1.07f);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            /* Twin outer plasma rail beams from LV3+, massive at MAX (LV5) */
            if (lv >= 3) {
                float roff = w + ((lv >= 5) ? 0.52f : 0.32f);
                float rw = (lv >= 5) ? 0.28f : 0.14f;
                for (int side = -1; side <= 1; side += 2) {
                    float rx = p->x + (float)side * roff;
                    glColor4f(0.25f, 0.92f, 1.0f, (lv >= 5) ? 0.88f : 0.55f);
                    beam_strip(rx, p->y + 0.5f, rx, top, rw * 1.9f, 1.05f);
                    glColor4f(1.0f, 1.0f, 1.0f, (lv >= 5) ? 0.95f : 0.65f);
                    beam_strip(rx, p->y + 0.5f, rx, top, rw * 0.65f, 1.07f);
                }
            }
            /* Traveling pulsing shockwave rings along the beam at LV4+ (and intense at MAX) */
            if (lv >= 4) {
                int nrings = (lv >= 5) ? 6 : 3;
                float span = top - (p->y + 1.2f);
                for (int r = 0; r < nrings; r++) {
                    float f = fmodf((float)r / (float)nrings + (float)gs->frame * 0.045f, 1.0f);
                    float ry = p->y + 1.2f + f * span;
                    float rr = w * ((lv >= 5) ? 1.85f : 1.35f) + 0.18f * pulse;
                    glColor4f(0.55f, 0.95f, 1.0f, 0.75f * (1.0f - f * 0.45f));
                    glLineWidth((lv >= 5) ? 3.5f : 2.0f);
                    ring(p->x, ry, 1.08f, rr, 20);
                }
                glLineWidth(1.0f);
            }
            /* Muzzle bloom scaling sharply up to MAX */
            glColor4f(0.45f, 0.88f, 1.0f, 0.85f);
            disc(p->x, p->y + 1.0f, 1.08f, w * (1.5f + 0.25f * (float)lv) + 0.25f * pulse, 18);
            glColor4f(1.0f, 1.0f, 1.0f, 0.95f);
            disc(p->x, p->y + 1.0f, 1.09f, w * 0.95f, 14);
            if (lv >= 5) {
                glColor4f(0.75f, 0.98f, 1.0f, 0.85f);
                glLineWidth(3.0f);
                ring(p->x, p->y + 1.0f, 1.10f, w * 2.25f + 0.25f * pulse, 24);
                glLineWidth(1.0f);
            }
        } else if (p->beam_kind == 4 && p->sub == 4) {
            /* Progressive Bending Plasma Lightning: 1 arc -> bright core -> 2 streams -> 3 blazing branching streams at MAX */
            float sx = p->x, sy = p->y + 0.8f;
            float ex = p->beam_tx, ey = p->beam_ty;
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            if (lv == 0) {
                draw_lightning_arc(sx, sy, ex, ey, 0.16f, gs->frame, (uint32_t)i * 7919u + 1u,
                                   0.0f, 0.65f, 1.15f, 0.48f, 0.10f, 0.95f, 0.88f, 0.30f, 1.0f, false);
            } else if (lv == 1) {
                draw_lightning_arc(sx, sy, ex, ey, 0.22f, gs->frame, (uint32_t)i * 7919u + 17u,
                                   0.0f, 0.85f, 1.45f, 0.55f, 0.12f, 1.0f, 0.95f, 0.38f, 1.0f, false);
                glColor4f(0.85f, 0.55f, 1.0f, 0.75f);
                disc(sx, sy, 1.08f, 0.65f + 0.12f * pulse, 12);
            } else if (lv == 2) {
                /* 2 twisting parallel lightning streams */
                draw_lightning_arc(sx - 0.32f, sy, ex, ey, 0.22f, gs->frame, (uint32_t)i * 7919u + 31u,
                                   0.0f, 1.15f, 1.55f, 0.52f, 0.10f, 1.0f, 0.95f, 0.32f, 1.0f, false);
                draw_lightning_arc(sx + 0.32f, sy, ex, ey, 0.22f, gs->frame, (uint32_t)i * 7919u + 97u,
                                   3.14159f, 1.15f, 1.55f, 0.30f, 0.35f, 1.0f, 0.75f, 0.65f, 1.0f, false);
                glColor4f(0.90f, 0.55f, 1.0f, 0.85f);
                disc(sx, sy, 1.08f, 0.90f + 0.18f * pulse, 14);
            } else {
                /* MAX (LV3): 3 blazing multi-stream branching lightning arcs + bright muzzle flare + impact starburst */
                draw_lightning_arc(sx, sy, ex, ey, 0.30f, gs->frame, (uint32_t)i * 7919u + 131u,
                                   0.0f, 0.95f, 1.75f, 0.62f, 0.08f, 1.0f, 1.0f, 0.35f, 1.0f, true);
                draw_lightning_arc(sx - 0.58f, sy - 0.15f, ex, ey, 0.22f, gs->frame, (uint32_t)i * 7919u + 257u,
                                   2.094f, 1.65f, 1.95f, 0.25f, 0.55f, 1.0f, 0.60f, 0.92f, 1.0f, true);
                draw_lightning_arc(sx + 0.58f, sy - 0.15f, ex, ey, 0.22f, gs->frame, (uint32_t)i * 7919u + 509u,
                                   4.188f, 1.65f, 1.95f, 0.85f, 0.15f, 0.95f, 1.0f, 0.55f, 0.95f, true);
                glColor4f(0.85f, 0.45f, 1.0f, 0.90f);
                disc(sx, sy, 1.08f, 1.35f + 0.25f * pulse, 18);
                glColor4f(1.0f, 0.95f, 1.0f, 0.95f);
                glLineWidth(2.8f);
                ring(sx, sy, 1.09f, 1.65f + 0.30f * pulse, 22);
                glLineWidth(1.0f);
            }
            /* latch spark / impact starburst */
            float ir = (lv >= 3) ? (1.25f + 0.30f * pulse) : (0.55f + 0.15f * (float)lv);
            glColor4f(1.0f, 0.72f, 1.0f, 0.92f);
            disc(ex, ey, 1.09f, ir, 16);
            if (lv >= 3) {
                glColor4f(1.0f, 1.0f, 1.0f, 0.95f);
                glLineWidth(2.5f);
                ring(ex, ey, 1.10f, ir * 1.45f, 20);
                glLineWidth(1.0f);
            }
        }
    }
    /* Boss signature weapon rendering */
    if (gs->boss.active && gs->boss.sig_state > 0) {
        const Boss *b = &gs->boss;
        float ox = b->x, oy = b->y - 1.6f;
        float pulse = 0.5f + 0.5f * sinf((float)gs->frame * 0.55f);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        if (b->sig_kind == 0) {
            /* Stage 1: Crimson/Orange Turbo Laser Sweep */
            float ex = ox + cosf(b->sig_ang) * 32.0f;
            float ey = oy + sinf(b->sig_ang) * 32.0f;
            if (b->sig_state == 1) {
                glColor4f(1.0f, 0.25f, 0.10f, 0.35f + 0.45f * pulse);
                beam_strip(ox, oy, ex, ey, 0.16f, 1.06f);
                glColor4f(1.0f, 0.55f, 0.15f, 0.85f);
                disc(ox, oy, 1.08f, 0.9f + 0.35f * pulse, 16);
            } else {
                glColor4f(1.0f, 0.12f, 0.05f, 0.65f);
                beam_strip(ox, oy, ex, ey, 1.55f, 1.05f);
                glColor4f(1.0f, 0.52f, 0.10f, 0.92f);
                beam_strip(ox, oy, ex, ey, 0.85f, 1.06f);
                glColor4f(1.0f, 0.96f, 0.78f, 1.0f);
                beam_strip(ox, oy, ex, ey, 0.34f, 1.07f);
                glColor4f(1.0f, 0.45f, 0.12f, 0.95f);
                disc(ox, oy, 1.09f, 1.65f + 0.25f * pulse, 18);
            }
        } else if (b->sig_kind == 1) {
            /* Stage 2: Toxic-Green Bending Plasma Arc */
            if (b->sig_state == 1) {
                glColor4f(0.20f, 1.0f, 0.28f, 0.35f + 0.45f * pulse);
                beam_strip(ox, oy, b->sig_x, b->sig_y, 0.14f, 1.06f);
                glLineWidth(2.5f);
                ring(b->sig_x, b->sig_y, 1.07f, 1.15f + 0.25f * pulse, 20);
                glLineWidth(1.0f);
            } else {
                draw_lightning_arc(ox, oy, b->sig_x, b->sig_y, 0.28f, gs->frame, 3313u,
                                   0.0f, 1.1f, 1.5f, 0.10f, 0.85f, 0.18f, 0.45f, 1.0f, 0.35f, true);
                draw_lightning_arc(ox, oy, b->sig_x, b->sig_y, 0.20f, gs->frame, 9973u,
                                   3.14f, 1.1f, 1.5f, 0.15f, 0.95f, 0.40f, 0.70f, 1.0f, 0.55f, false);
                glColor4f(0.45f, 1.0f, 0.35f, 0.92f);
                disc(b->sig_x, b->sig_y, 1.09f, 1.1f + 0.25f * pulse, 16);
            }
        } else if (b->sig_kind == 5 && b->sig_state == 1) {
            /* Stage 6: Electric-Cyan Orbital Ring charge */
            glColor4f(0.15f, 0.95f, 1.0f, 0.55f + 0.35f * pulse);
            glLineWidth(3.0f);
            ring(b->x, b->y, 1.07f, 3.2f + 0.2f * pulse, 28);
            glLineWidth(1.0f);
        } else if (b->sig_kind == 6) {
            /* Stage 7: White-Hot Nova Pulse shockwave with 70-deg safe angular gap */
            if (b->sig_state == 1) {
                glColor4f(1.0f, 0.96f, 0.88f, 0.45f + 0.45f * pulse);
                glLineWidth(3.5f);
                ring(b->x, b->y, 1.07f, 1.8f + 0.4f * pulse, 28);
                glLineWidth(1.0f);
            } else {
                float gap = 0.61f; /* ~35 deg half-angle = 70 deg safe gap */
                float a0 = b->sig_ang + gap;
                float a1 = b->sig_ang + 6.2831853f - gap;
                int segs = 44;
                glLineWidth(8.0f);
                glColor4f(1.0f, 0.88f, 0.65f, 0.65f);
                glBegin(GL_LINE_STRIP);
                for (int k = 0; k <= segs; k++) {
                    float a = a0 + (a1 - a0) * (float)k / (float)segs;
                    glVertex3f(b->x + cosf(a) * b->sig_r, b->y + sinf(a) * b->sig_r, 1.06f);
                }
                glEnd();
                glLineWidth(3.0f);
                glColor4f(1.0f, 1.0f, 1.0f, 0.98f);
                glBegin(GL_LINE_STRIP);
                for (int k = 0; k <= segs; k++) {
                    float a = a0 + (a1 - a0) * (float)k / (float)segs;
                    glVertex3f(b->x + cosf(a) * b->sig_r, b->y + sinf(a) * b->sig_r, 1.08f);
                }
                glEnd();
                glLineWidth(1.0f);
            }
        } else if (b->sig_state == 1) {
            /* Telegraph charge glow on boss center for missile/flank/wave weapons */
            float cr = 1.0f, cg = 0.25f, cb = 0.20f;
            if (b->sig_kind == 3) { cr = 1.0f; cg = 0.72f; cb = 0.12f; }
            if (b->sig_kind == 4) { cr = 1.0f; cg = 0.18f; cb = 0.82f; }
            glColor4f(cr, cg, cb, 0.55f + 0.35f * pulse);
            disc(ox, oy, 1.07f, 0.95f + 0.30f * pulse, 16);
        }
    }
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

static void draw_items(const GameState *gs) {
    Mesh m;
    for (int i = 0; i < MAX_ITEMS; i++) {
        const Item *it = &gs->items[i];
        if (!it->active) continue;
        m.n = 0;
        float c[3] = { 0.2f, 0.5f, 1.0f };
        if (it->kind == IT_WEAPON) { c[0] = 0.95f; c[1] = 0.8f; c[2] = 0.2f; }
        if (it->kind == IT_LANDER) { c[0] = 0.3f; c[1] = 1.0f; c[2] = 0.5f; }
        if (it->kind == IT_CHIP) mesh_octa(&m, 0, 0, 0, 0.55f, 0.55f, c);
        else mesh_prism(&m, 0, 0, 0, 0.65f, 0.35f, 6, 0.5f, c, c);
        float wt = (float)gs->frame * 0.075f + (float)i * 1.35f;
        glPushMatrix();
        glTranslatef(it->x, it->y, 0.8f + 0.12f * sinf(wt));
        glRotatef(26.0f + 13.0f * sinf(wt), 1.0f, 0.0f, 0.0f);
        glRotatef(14.0f * cosf(wt * 0.82f), 0.0f, 1.0f, 0.0f);
        glRotatef((float)it->t * 3.2f, 0.0f, 0.0f, 1.0f);
        glScalef(1.18f, 1.18f, 1.18f);
        draw_mesh(&m, 0.065f, 0.0f, c, 0.0f);
        glPopMatrix();
        if (it->kind == IT_WEAPON) draw_digit_badge(it->x, it->y, 1.05f, it->num);
    }
}

static void draw_particles(const GameState *gs) {
    glDisable(GL_CULL_FACE);
    glBegin(GL_QUADS);
    for (int i = 0; i < MAX_PARTS; i++) {
        const Particle *p = &gs->parts[i];
        if (!p->active) continue;
        float f = (float)p->life / (float)(p->max_life > 0 ? p->max_life : 1);
        float s = p->size * (0.4f + 0.6f * f);
        glColor3f(p->cr * (0.4f + 0.6f * f) + (f > 0.7f ? 0.3f : 0.0f), p->cg * f + 0.1f * f, p->cb * f * 0.6f);
        if (f < 0.35f) glColor3f(0.45f * f + 0.1f, 0.2f * f, 0.2f * f);
        glVertex3f(p->x - s, p->y - s, p->z);
        glVertex3f(p->x + s, p->y - s, p->z);
        glVertex3f(p->x + s, p->y + s, p->z);
        glVertex3f(p->x - s, p->y + s, p->z);
    }
    glEnd();
    glEnable(GL_CULL_FACE);
}

static void draw_players(const GameState *gs) {
    Mesh m;
    for (int i = 0; i < 2; i++) {
        const Player *p = &gs->players[i];
        if (!p->active || !p->alive) continue;
        if (p->invuln > 0 && ((gs->frame / 4) & 1) && gs->mode == MODE_PLAY) continue;
        build_ship(&m, p->ship, i);
        glPushMatrix();
        glTranslatef(p->x, p->y, 1.0f);
        glRotatef(12.0f, 1, 0, 0);
        glRotatef(p->bank * 57.2958f, 0, 1, 0);
        glScalef(0.92f, 0.92f, 0.92f);
        draw_mesh(&m, 0.08f, 0.0f, NULL, p->flash > 0 ? 0.6f : 0.0f);
        float ty = (p->ship == SHIP_DART) ? -1.36f : -1.48f;
        float tx = (p->ship == SHIP_BASTION) ? 0.65f : 0.45f;
        draw_thruster(-tx, ty, 0.0f, 1.35f, 0.22f, gs->frame, i);
        draw_thruster( tx, ty, 0.0f, 1.35f, 0.22f, gs->frame, i);
        glPopMatrix();
        /* bastion bumper / orbital shield visuals */
        if (p->shield > 0) {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            glColor4f(0.4f, 0.9f, 1.0f, 0.7f);
            glLineWidth(2.5f);
            ring(p->x, p->y, 1.0f, 1.9f + 0.08f * sinf((float)gs->frame * 0.2f), 24);
            glDisable(GL_BLEND);
        }
        if (p->sub == 2) {
            int slv = p->sub_level;
            int norb = 2 + (slv >= 3 ? 1 : 0) + (slv >= 5 ? 1 : 0);
            if (slv >= 2) {
                glEnable(GL_BLEND);
                glBlendFunc(GL_SRC_ALPHA, GL_ONE);
                glColor4f(0.35f, 1.0f, 0.88f, 0.45f + 0.08f * (float)slv);
                glLineWidth(2.0f + 0.5f * (float)slv);
                ring(p->x, p->y, 1.0f, 1.92f, 28);
                if (slv >= 5) {
                    glColor4f(1.0f, 0.90f, 0.40f, 0.75f);
                    glLineWidth(2.5f);
                    ring(p->x, p->y, 1.02f, 2.28f + 0.08f * sinf((float)gs->frame * 0.25f), 32);
                }
                glLineWidth(1.0f);
                glDisable(GL_BLEND);
            }
            for (int o = 0; o < norb; o++) {
                float a = (float)gs->frame * 0.07f + 6.2831853f * (float)o / (float)norb;
                float ox = p->x + cosf(a) * 1.9f, oy = p->y + sinf(a) * 1.9f;
                m.n = 0;
                float oc[3] = { slv >= 5 ? 1.0f : 0.5f, 1.0f, slv >= 5 ? 0.55f : 0.9f };
                float osz = 0.36f + 0.04f * (float)slv;
                mesh_octa(&m, 0, 0, 0, osz, osz, oc);
                glPushMatrix();
                glTranslatef(ox, oy, 1.0f);
                glRotatef((float)gs->frame * 4.0f, 0, 0, 1);
                draw_mesh(&m, 0.05f, 0.0f, oc, 0.0f);
                glPopMatrix();
            }
        }
    }
}

/* ---------------- title background: Zanac Neo hex circuit ---------------- */
static void hexagon(float cx, float cy, float r, bool fill) {
    glBegin(fill ? GL_POLYGON : GL_LINE_LOOP);
    for (int i = 0; i < 6; i++) {
        float a = 3.14159265f / 180.0f * (60.0f * (float)i + 30.0f);
        glVertex2f(cx + cosf(a) * r, cy + sinf(a) * r);
    }
    glEnd();
}

int title_bg_hex_world_row(float t, float sp, float h, int screen_rr, float *cy_out) {
    float period = h * 2.0f;
    float total = t * sp;
    float cycles = floorf(total / period);
    float scroll = total - cycles * period;
    int row_shift = (int)cycles * 2;
    if (cy_out) *cy_out = (float)screen_rr * h + scroll - h;
    return screen_rr - row_shift;
}

static int pos_mod(int v, int m) {
    int r = v % m;
    return r < 0 ? r + m : r;
}

static void draw_title_bg(const GameState *gs) {
    glDisable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(0, 1280, 0, 720, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();

    glBegin(GL_QUADS);
    glColor3f(0.005f, 0.01f, 0.05f);
    glVertex2f(0, 0); glVertex2f(1280, 0);
    glColor3f(0.02f, 0.04f, 0.16f);
    glVertex2f(1280, 720); glVertex2f(0, 720);
    glEnd();

    float t = (float)gs->title_t;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    for (int layer = 0; layer < 3; layer++) {
        float r = (layer == 0) ? 34.0f : ((layer == 1) ? 58.0f : 92.0f);
        float w = 1.7320508f * r;
        float h = 1.5f * r;
        float sp = (layer == 0) ? 0.25f : ((layer == 1) ? 0.45f : 0.70f);
        float alpha = (layer == 0) ? 0.22f : ((layer == 1) ? 0.36f : 0.28f);
        glLineWidth((layer == 2) ? 2.4f : 1.4f);
        int rows = (int)(720.0f / h) + 5;
        int cols = (int)(1280.0f / w) + 3;
        for (int rr = -2; rr < rows; rr++) {
            float cy = 0.0f;
            int wr = title_bg_hex_world_row(t, sp, h, rr, &cy);
            for (int cc = -1; cc < cols; cc++) {
                float cx = (float)cc * w + ((wr & 1) ? w * 0.5f : 0.0f) + (float)layer * 17.0f;
                int id = wr * 31 + cc * 7 + layer * 101;
                float pulse = 0.65f + 0.35f * sinf(t * 0.03f + (float)pos_mod(id, 628) * 0.01f);
                glColor4f(0.10f, 0.45f * pulse + 0.2f, 1.0f, alpha * pulse);
                hexagon(cx, cy, r * 0.92f, false);
                if (pos_mod(id, 5) == 0) {
                    glColor4f(0.15f, 0.55f, 1.0f, alpha * 0.32f);
                    hexagon(cx, cy, r * 0.92f, true);
                }
                if (pos_mod(id, 4) == 0) {
                    glColor4f(0.2f, 0.7f, 1.0f, alpha * 1.15f);
                    glBegin(GL_LINE_STRIP);
                    glVertex2f(cx + w * 0.5f, cy + r * 0.5f);
                    glVertex2f(cx + w * 0.5f + r * 0.6f, cy + r * 0.5f + r * 0.6f);
                    glVertex2f(cx + w * 0.5f + r * 1.6f, cy + r * 0.5f + r * 0.6f);
                    glEnd();
                    glPointSize(4.0f);
                    glBegin(GL_POINTS);
                    glVertex2f(cx + w * 0.5f + r * 1.6f, cy + r * 0.5f + r * 0.6f);
                    glEnd();
                }
            }
        }
    }
    glDisable(GL_BLEND);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glEnable(GL_DEPTH_TEST);
}

static void draw_title_ship_showcase(const GameState *gs, int win_w, int win_h) {
    float aspect = (float)win_w / (float)win_h;
    glViewport(0, 0, win_w, win_h);
    glMatrixMode(GL_PROJECTION);
    mat_perspective(34.0f, aspect, 0.5f, 200.0f);
    glMatrixMode(GL_MODELVIEW);
    mat_lookat(v3(0.0f, -11.8f, 13.0f), v3(0.0f, -1.42f, 0.0f), v3(0.0f, 0.0f, 1.0f));

    int active_player = (gs->title_sel == 3) ? 1 : 0;
    int ship_id = gs->ship_sel[active_player];
    float t = (float)gs->title_t;

    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE);
    glLineWidth(2.0f);
    if (active_player == 1) glColor4f(1.0f, 0.35f, 0.78f, 0.45f);
    else glColor4f(0.20f, 0.85f, 1.0f, 0.45f);
    ring(0.0f, 0.0f, -0.7f, 1.85f + 0.06f * sinf(t * 0.05f), 36);
    glColor4f(0.40f, 0.90f, 1.0f, 0.22f);
    ring(0.0f, 0.0f, -0.7f, 2.25f, 36);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);

    Mesh m;
    build_ship(&m, ship_id, active_player);
    glPushMatrix();
    glTranslatef(0.0f, 0.0f, 0.25f * sinf(t * 0.045f));
    glRotatef(26.0f, 1, 0, 0);
    glRotatef(sinf(t * 0.025f) * 24.0f, 0, 1, 0);
    glRotatef(t * 0.65f, 0, 0, 1);
    glScalef(0.54f, 0.54f, 0.54f);
    draw_mesh(&m, 0.075f, 0.0f, NULL, 0.0f);
    float ty = (ship_id == SHIP_DART) ? -1.36f : -1.48f;
    float tx = (ship_id == SHIP_BASTION) ? 0.65f : 0.45f;
    draw_thruster(-tx, ty, 0.0f, 1.25f, 0.20f, gs->title_t, active_player);
    draw_thruster( tx, ty, 0.0f, 1.25f, 0.20f, gs->title_t, active_player);
    glPopMatrix();
}

void render_frame(const GameState *gs, int win_w, int win_h) {
    if (win_w < 1) win_w = 1;
    if (win_h < 1) win_h = 1;
    glViewport(0, 0, win_w, win_h);
    int st = gs->stage - 1;
    if (st < 0) st = 0;
    if (st >= NSTAGES) st = NSTAGES - 1;
    const float *sky = STAGE_SPECS[st].sky;
    glClearColor(sky[0], sky[1], sky[2], 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (gs->mode == MODE_TITLE || gs->mode == MODE_OPTIONS) {
        draw_title_bg(gs);
        if (gs->mode == MODE_TITLE) draw_title_ship_showcase(gs, win_w, win_h);
        return;
    }

    float aspect = (float)win_w / (float)win_h;
    float half_h = CAM_HALF_H;
    float half_w = half_h * aspect;
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glOrtho((double)-half_w, (double)half_w, (double)-half_h, (double)half_h, -80.0, 80.0);
    glMatrixMode(GL_MODELVIEW);
    float shx = 0.0f, shy = 0.0f;
    if (gs->shake > 0.0f) {
        shx = gs->shake * 0.45f * sinf((float)gs->frame * 2.3f);
        shy = gs->shake * 0.45f * cosf((float)gs->frame * 1.7f);
    }
    mat_lookat(v3(shx, CAM_CY + shy, 30.0f), v3(shx, CAM_CY + shy, 0.0f), v3(0.0f, 1.0f, 0.0f));

    draw_terrain(gs);
    draw_hazards(gs);
    for (int i = 0; i < MAX_ENEMIES; i++) if (gs->enemies[i].active) draw_enemy(gs, &gs->enemies[i]);
    draw_boss(gs);
    draw_items(gs);
    draw_players(gs);
    draw_bullets(gs);
    draw_beams(gs);
    draw_particles(gs);
}
