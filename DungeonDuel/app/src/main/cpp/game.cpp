// Dungeon Duel 3D - game logic + OpenGL ES 2.0 3D renderer (native side)
#include <jni.h>
#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <mutex>
#include <random>
#include <string>

static const float PI = 3.14159265f;
static std::mt19937 rng(std::random_device{}());
static int roll(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng); }

struct Enemy { const char* name; int hp, maxHp, minD, maxD; float r, g, b; };
static const Enemy ENEMIES[5] = {
    {"Slime",    20, 20, 2,  5,  0.30f, 0.85f, 0.40f},
    {"Goblin",   30, 30, 4,  8,  0.45f, 0.70f, 0.25f},
    {"Skeleton", 40, 40, 5,  10, 0.90f, 0.90f, 0.85f},
    {"Orc",      55, 55, 7,  12, 0.45f, 0.55f, 0.30f},
    {"Dragon",   90, 90, 9,  16, 0.85f, 0.20f, 0.20f},
};

static const int P_MAX = 60;
static std::mutex mu;
static int pHp, potions, room, eHp;
static bool over, won, inited = false;
static float pFlash, eFlash, pLunge, eLunge, eIn;
static float gW = 1, gH = 1, gT = 0;
static double lastT = -1;

// ---------------- game logic ----------------
static void newGame() {
    pHp = P_MAX; potions = 2; room = 0; eHp = ENEMIES[0].maxHp;
    over = won = false;
    pFlash = eFlash = pLunge = eLunge = 0; eIn = 1;
}
static void ensureInit() { if (!inited) { newGame(); inited = true; } }

static void nextRoom(std::string& m) {
    room++;
    if (room >= 5) {
        won = true; room = 4; eHp = 0;
        m += "\n*** YOU CONQUERED THE DUNGEON! ***";
    } else {
        eHp = ENEMIES[room].maxHp; eIn = 1;
        m += std::string("\nA wild ") + ENEMIES[room].name + " appears!";
    }
}

static std::string doAction(int a) {
    if (a == 9) { newGame(); return "New game! A wild Slime appears!"; }
    if (over || won) return "Game finished - tap New Game.";
    const Enemy& E = ENEMIES[room];
    std::string m;

    if (a == 1) {
        int d = roll(6, 12); eHp -= d; pLunge = 1; eFlash = 1;
        m = "You hit for " + std::to_string(d) + " damage!";
    } else if (a == 2) {
        pLunge = 1;
        if (roll(0, 1)) {
            int d = roll(12, 24); eHp -= d; eFlash = 1;
            m = "CRUSHING BLOW! " + std::to_string(d) + " damage!";
        } else m = "You missed!";
    } else if (a == 3) {
        if (potions <= 0) return "No potions left!";
        potions--;
        int heal = roll(15, 25);
        pHp = std::min(P_MAX, pHp + heal);
        m = "You heal " + std::to_string(heal) + " HP.";
    } else if (a == 4) {
        if (room == 4) m = "The Dragon blocks your escape!";
        else if (roll(0, 2) == 0) { m = "You escaped!"; nextRoom(m); return m; }
        else m = "Couldn't escape!";
    } else return "";

    if (eHp <= 0) {
        m += std::string("\nYou defeated the ") + E.name + "!";
        if (roll(0, 2) == 0) { potions++; m += "\nIt dropped a potion!"; }
        int heal = roll(5, 12);
        pHp = std::min(P_MAX, pHp + heal);
        m += "\nYou rest and recover " + std::to_string(heal) + " HP.";
        nextRoom(m);
        return m;
    }

    int d = roll(E.minD, E.maxD);
    pHp -= d; pFlash = 1; eLunge = 1;
    m += std::string("\n") + E.name + " hits you for " + std::to_string(d) + "!";
    if (pHp <= 0) { pHp = 0; over = true; m += "\nYou have fallen... GAME OVER."; }
    return m;
}

// ---------------- tiny matrix math (column-major) ----------------
struct M { float m[16]; };
static M ident() { M r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
static M mul(const M& a, const M& b) {
    M r{};
    for (int c = 0; c < 4; c++)
        for (int rr = 0; rr < 4; rr++) {
            float s = 0;
            for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k];
            r.m[c * 4 + rr] = s;
        }
    return r;
}
static M trans(float x, float y, float z) { M r = ident(); r.m[12] = x; r.m[13] = y; r.m[14] = z; return r; }
static M scl(float x, float y, float z) { M r{}; r.m[0] = x; r.m[5] = y; r.m[10] = z; r.m[15] = 1; return r; }
static M rotY(float a) { M r = ident(); float c = std::cos(a), s = std::sin(a); r.m[0] = c; r.m[8] = s; r.m[2] = -s; r.m[10] = c; return r; }
static M rotZ(float a) { M r = ident(); float c = std::cos(a), s = std::sin(a); r.m[0] = c; r.m[1] = s; r.m[4] = -s; r.m[5] = c; return r; }
static M persp(float fovy, float asp, float n, float f) {
    M r{}; float t = 1.f / std::tan(fovy / 2);
    r.m[0] = t / asp; r.m[5] = t; r.m[10] = (f + n) / (n - f); r.m[11] = -1; r.m[14] = 2 * f * n / (n - f);
    return r;
}
static M lookAt(float ex, float ey, float ez, float cx, float cy, float cz) {
    float fx = cx - ex, fy = cy - ey, fz = cz - ez;
    float fl = std::sqrt(fx * fx + fy * fy + fz * fz); fx /= fl; fy /= fl; fz /= fl;
    float sx = -fz, sy = 0, sz = fx;
    float sl = std::sqrt(sx * sx + sz * sz); sx /= sl; sz /= sl;
    float ux = sy * fz - sz * fy, uy = sz * fx - sx * fz, uz = sx * fy - sy * fx;
    M r = ident();
    r.m[0] = sx; r.m[4] = sy; r.m[8] = sz;
    r.m[1] = ux; r.m[5] = uy; r.m[9] = uz;
    r.m[2] = -fx; r.m[6] = -fy; r.m[10] = -fz;
    r.m[12] = -(sx * ex + sy * ey + sz * ez);
    r.m[13] = -(ux * ex + uy * ey + uz * ez);
    r.m[14] = (fx * ex + fy * ey + fz * ez);
    return r;
}

// ---------------- GL state ----------------
static GLuint prog = 0;
static GLint locPos, locNrm, locMVP, locModel, locC, locLit;
static float CP[108], CN[108];
static M gVP, gParent;
static float gF = 0, gLit = 1, gA = 1;

static void buildCube() {
    const float N[6][3] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    const float U[6][3] = {{0,0,1},{0,0,1},{1,0,0},{1,0,0},{1,0,0},{1,0,0}};
    static const int sg[6][2] = {{-1,-1},{1,-1},{1,1},{-1,-1},{1,1},{-1,1}};
    int k = 0;
    for (int f = 0; f < 6; f++) {
        const float* n = N[f]; const float* u = U[f];
        float v[3] = {n[1]*u[2]-n[2]*u[1], n[2]*u[0]-n[0]*u[2], n[0]*u[1]-n[1]*u[0]};
        for (int t = 0; t < 6; t++) {
            for (int c = 0; c < 3; c++) {
                CP[k * 3 + c] = 0.5f * (n[c] + sg[t][0] * u[c] + sg[t][1] * v[c]);
                CN[k * 3 + c] = n[c];
            }
            k++;
        }
    }
}

static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

// draw a box in the current parent's local space (uses gF flash, gLit, gA)
static void box(float cx, float cy, float cz, float sx, float sy, float sz,
                float r, float g, float b) {
    M model = mul(gParent, mul(trans(cx, cy, cz), scl(sx, sy, sz)));
    M mvp = mul(gVP, model);
    glUniformMatrix4fv(locMVP, 1, GL_FALSE, mvp.m);
    glUniformMatrix4fv(locModel, 1, GL_FALSE, model.m);
    glUniform4f(locC, r + (1 - r) * gF, g + (1 - g) * gF, b + (1 - b) * gF, gA);
    glUniform1f(locLit, gLit);
    glDrawArrays(GL_TRIANGLES, 0, 36);
}

// ---------------- characters (local space, facing +x) ----------------
static void drawHero() {
    box(0, 0.25f, -0.13f, 0.18f, 0.5f, 0.18f, 0.25f, 0.25f, 0.40f);
    box(0, 0.25f,  0.13f, 0.18f, 0.5f, 0.18f, 0.25f, 0.25f, 0.40f);
    box(0, 0.75f, 0, 0.32f, 0.5f, 0.52f, 0.20f, 0.45f, 0.85f);
    box(0, 1.20f, 0, 0.38f, 0.38f, 0.38f, 0.95f, 0.80f, 0.65f);
    box(0, 1.42f, 0, 0.40f, 0.08f, 0.40f, 0.40f, 0.25f, 0.10f);
    box(0.20f, 1.22f, -0.10f, 0.03f, 0.06f, 0.06f, 0, 0, 0);
    box(0.20f, 1.22f,  0.10f, 0.03f, 0.06f, 0.06f, 0, 0, 0);
    box(0.20f, 0.85f,  0.34f, 0.40f, 0.14f, 0.14f, 0.95f, 0.80f, 0.65f); // sword arm
    box(0.40f, 1.20f,  0.34f, 0.07f, 0.90f, 0.12f, 0.80f, 0.82f, 0.90f); // blade
    box(0.40f, 0.78f,  0.34f, 0.08f, 0.08f, 0.30f, 0.60f, 0.40f, 0.10f); // guard
    box(0, 0.80f, -0.34f, 0.14f, 0.45f, 0.14f, 0.95f, 0.80f, 0.65f);     // shield arm
    box(0.12f, 0.85f, -0.45f, 0.32f, 0.45f, 0.06f, 0.60f, 0.40f, 0.10f); // shield
    box(0.16f, 0.85f, -0.49f, 0.10f, 0.20f, 0.04f, 0.90f, 0.75f, 0.20f);
}

static void drawEnemy(int i) {
    const Enemy& E = ENEMIES[i];
    float R = E.r, G = E.g, B = E.b;
    switch (i) {
    case 0: { // slime
        float s = 1.f + 0.07f * std::sin(gT * 4.f);
        box(0, 0.30f * s, 0, 0.80f, 0.60f * s, 0.80f, R, G, B);
        box(0, 0.65f * s, 0, 0.55f, 0.15f, 0.55f, R * 1.1f, G * 1.1f, B * 1.1f);
        for (int z = -1; z <= 1; z += 2) {
            box(0.41f, 0.40f * s, 0.18f * z, 0.05f, 0.14f, 0.12f, 1, 1, 1);
            box(0.44f, 0.38f * s, 0.18f * z, 0.04f, 0.07f, 0.06f, 0, 0, 0);
        }
        break; }
    case 1: // goblin
        box(0, 0.20f, -0.10f, 0.14f, 0.40f, 0.14f, R * 0.6f, G * 0.6f, B * 0.6f);
        box(0, 0.20f,  0.10f, 0.14f, 0.40f, 0.14f, R * 0.6f, G * 0.6f, B * 0.6f);
        box(0, 0.60f, 0, 0.30f, 0.45f, 0.40f, R * 0.8f, G * 0.8f, B * 0.8f);
        box(0, 1.00f, 0, 0.40f, 0.38f, 0.42f, R, G, B);
        box(0, 1.05f, -0.30f, 0.08f, 0.10f, 0.20f, R, G, B);
        box(0, 1.05f,  0.30f, 0.08f, 0.10f, 0.20f, R, G, B);
        box(0.21f, 1.05f, -0.10f, 0.03f, 0.06f, 0.07f, 1, 0.2f, 0.2f);
        box(0.21f, 1.05f,  0.10f, 0.03f, 0.06f, 0.07f, 1, 0.2f, 0.2f);
        box(0.20f, 0.65f, 0.27f, 0.30f, 0.10f, 0.10f, R, G, B);
        box(0.42f, 0.65f, 0.27f, 0.30f, 0.05f, 0.05f, 0.80f, 0.80f, 0.90f);
        break;
    case 2: // skeleton
        box(0, 0.30f, -0.10f, 0.10f, 0.60f, 0.10f, R, G, B);
        box(0, 0.30f,  0.10f, 0.10f, 0.60f, 0.10f, R, G, B);
        box(0, 0.65f, 0, 0.25f, 0.10f, 0.35f, R, G, B);
        box(-0.10f, 0.95f, 0, 0.08f, 0.60f, 0.08f, R, G, B);
        for (int k = 0; k < 4; k++) box(0, 0.80f + k * 0.12f, 0, 0.28f, 0.06f, 0.40f, R, G, B);
        box(0, 1.35f, 0, 0.40f, 0.36f, 0.36f, R, G, B);
        box(0.21f, 1.38f, -0.09f, 0.03f, 0.08f, 0.08f, 0, 0, 0);
        box(0.21f, 1.38f,  0.09f, 0.03f, 0.08f, 0.08f, 0, 0, 0);
        box(0.18f, 1.20f, 0, 0.06f, 0.06f, 0.24f, R, G, B);
        box(0, 1.00f, -0.28f, 0.08f, 0.50f, 0.08f, R, G, B);
        box(0.15f, 1.00f, 0.28f, 0.30f, 0.08f, 0.08f, R, G, B);
        box(0.35f, 1.20f, 0.28f, 0.06f, 0.70f, 0.06f, 0.60f, 0.60f, 0.65f);
        break;
    case 3: // orc
        box(0, 0.25f, -0.18f, 0.22f, 0.50f, 0.22f, R * 0.5f, G * 0.5f, B * 0.5f);
        box(0, 0.25f,  0.18f, 0.22f, 0.50f, 0.22f, R * 0.5f, G * 0.5f, B * 0.5f);
        box(0, 0.85f, 0, 0.55f, 0.70f, 0.80f, R * 0.8f, G * 0.8f, B * 0.8f);
        box(0.05f, 1.45f, 0, 0.40f, 0.40f, 0.45f, R, G, B);
        box(0.25f, 1.32f, -0.14f, 0.06f, 0.14f, 0.06f, 1, 1, 1);
        box(0.25f, 1.32f,  0.14f, 0.06f, 0.14f, 0.06f, 1, 1, 1);
        box(0.26f, 1.50f, -0.12f, 0.03f, 0.06f, 0.07f, 1, 0.2f, 0.2f);
        box(0.26f, 1.50f,  0.12f, 0.03f, 0.06f, 0.07f, 1, 0.2f, 0.2f);
        box(0, 0.95f, -0.52f, 0.18f, 0.60f, 0.18f, R, G, B);
        box(0.15f, 0.95f, 0.52f, 0.30f, 0.18f, 0.18f, R, G, B);
        box(0.30f, 1.20f, 0.52f, 0.08f, 1.00f, 0.08f, 0.50f, 0.35f, 0.20f);
        box(0.36f, 1.60f, 0.52f, 0.30f, 0.28f, 0.06f, 0.70f, 0.70f, 0.75f);
        break;
    default: // dragon
        box(0.35f, 0.25f, -0.35f, 0.22f, 0.50f, 0.22f, R * 0.6f, G * 0.6f, B * 0.6f);
        box(0.35f, 0.25f,  0.35f, 0.22f, 0.50f, 0.22f, R * 0.6f, G * 0.6f, B * 0.6f);
        box(-0.50f, 0.25f, -0.35f, 0.22f, 0.50f, 0.22f, R * 0.6f, G * 0.6f, B * 0.6f);
        box(-0.50f, 0.25f,  0.35f, 0.22f, 0.50f, 0.22f, R * 0.6f, G * 0.6f, B * 0.6f);
        box(0, 0.85f, 0, 1.60f, 0.70f, 0.80f, R, G, B);
        box(0.90f, 1.25f, 0, 0.50f, 0.50f, 0.40f, R, G, B);
        box(1.25f, 1.55f, 0, 0.60f, 0.35f, 0.45f, R, G, B);
        box(1.15f, 1.78f, -0.14f, 0.06f, 0.20f, 0.06f, 0.90f, 0.90f, 0.70f);
        box(1.15f, 1.78f,  0.14f, 0.06f, 0.20f, 0.06f, 0.90f, 0.90f, 0.70f);
        box(1.50f, 1.60f, -0.14f, 0.04f, 0.07f, 0.07f, 1, 1, 0);
        box(1.50f, 1.60f,  0.14f, 0.04f, 0.07f, 0.07f, 1, 1, 0);
        box(-0.10f, 1.45f, -0.75f, 0.90f, 0.10f, 0.80f, R * 0.7f, G * 0.7f, B * 0.7f);
        box(-0.10f, 1.45f,  0.75f, 0.90f, 0.10f, 0.80f, R * 0.7f, G * 0.7f, B * 0.7f);
        box(-1.10f, 0.85f, 0, 0.80f, 0.25f, 0.25f, R, G, B);
        box(-1.70f, 0.85f, 0, 0.50f, 0.15f, 0.15f, R * 0.8f, G * 0.8f, B * 0.8f);
        break;
    }
}

static void drawRoom() {
    gParent = ident(); gF = 0; gLit = 1; gA = 1;
    for (int i = -4; i < 4; i++)
        for (int j = -3; j < 5; j++) {
            bool a = (i + j) & 1;
            box(i + 0.5f, -0.02f, j + 0.5f, 0.97f, 0.04f, 0.97f,
                a ? 0.30f : 0.25f, a ? 0.26f : 0.21f, a ? 0.24f : 0.20f);
        }
    box(0, 2.5f, -3.4f, 9.6f, 5.f, 0.8f, 0.20f, 0.19f, 0.25f);
    box(-4.4f, 2.5f, 1.f, 0.8f, 5.f, 9.f, 0.16f, 0.15f, 0.20f);
    box( 4.4f, 2.5f, 1.f, 0.8f, 5.f, 9.f, 0.16f, 0.15f, 0.20f);
    box(0, 5.2f, 1.f, 9.6f, 0.4f, 9.f, 0.10f, 0.10f, 0.14f);
    float fl = 0.8f + 0.2f * std::sin(gT * 11.f);
    for (int s = -1; s <= 1; s += 2) {
        float x = s * 3.3f;
        box(x, 1.5f, -2.7f, 0.6f, 3.f, 0.6f, 0.32f, 0.30f, 0.36f);
        box(x, 2.0f, -2.3f, 0.14f, 0.35f, 0.14f, 0.35f, 0.20f, 0.10f);
        gLit = 0;
        box(x, 2.3f, -2.3f, 0.22f * fl, 0.30f * fl, 0.22f * fl, 1.0f, 0.6f * fl, 0.1f);
        gLit = 1;
    }
}

static void shadow(float x, float w) {
    gParent = ident(); gF = 0; gLit = 0; gA = 0.35f;
    box(x, 0.006f, 0, w, 0.01f, w * 0.8f, 0, 0, 0);
    gLit = 1; gA = 1;
}

// 2D HUD rectangle; x in [0,1], y in world units where top = A = gH/gW
static void hud(float x, float y, float w, float h, float r, float g, float b, float a = 1.f) {
    float A = gH / gW;
    M model = mul(trans((x + w / 2) * 2 - 1, ((y + h / 2) / A) * 2 - 1, 0), scl(w * 2, h / A * 2, 0.1f));
    glUniformMatrix4fv(locMVP, 1, GL_FALSE, model.m);
    glUniformMatrix4fv(locModel, 1, GL_FALSE, ident().m);
    glUniform4f(locC, r, g, b, a);
    glUniform1f(locLit, 0);
    glDrawArrays(GL_TRIANGLES, 0, 36);
}
static void bar(float x, float y, float w, float frac, float r, float g, float b) {
    hud(x - 0.005f, y - 0.005f, w + 0.01f, 0.04f, 0.05f, 0.05f, 0.05f);
    hud(x, y, w * std::max(0.f, std::min(1.f, frac)), 0.03f, r, g, b);
}

static void drawFrame() {
    std::lock_guard<std::mutex> lk(mu);
    ensureInit();

    timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec + ts.tv_nsec * 1e-9;
    float dt = lastT < 0 ? 0.016f : (float)(now - lastT);
    lastT = now;
    if (dt > 0.1f) dt = 0.1f;
    gT += dt;
    pFlash = std::max(0.f, pFlash - dt * 2.5f);
    eFlash = std::max(0.f, eFlash - dt * 2.5f);
    pLunge = std::max(0.f, pLunge - dt * 2.2f);
    eLunge = std::max(0.f, eLunge - dt * 2.2f);
    eIn    = std::max(0.f, eIn - dt * 1.2f);

    glViewport(0, 0, (GLsizei)gW, (GLsizei)gH);
    glClearColor(0.05f, 0.05f, 0.09f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glUseProgram(prog);
    glVertexAttribPointer(locPos, 3, GL_FLOAT, GL_FALSE, 0, CP);
    glVertexAttribPointer(locNrm, 3, GL_FLOAT, GL_FALSE, 0, CN);

    // camera: gentle sway + hit shake
    float shake = std::max(pFlash, eFlash) * 0.06f * std::sin(gT * 70.f);
    float camX = std::sin(gT * 0.35f) * 0.8f + shake;
    M proj = persp(0.96f, gW / gH, 0.1f, 60.f);
    M view = lookAt(camX, 2.0f + shake, 6.2f, 0, 0.9f, 0);
    gVP = mul(proj, view);

    drawRoom();

    // hero
    float reach = (room == 4) ? 1.1f : 2.1f;
    float hx = -1.7f + std::sin(pLunge * PI) * reach;
    hx += std::sin(gT * 60.f) * 0.05f * pFlash;
    float hy = 0.f + std::fabs(std::sin(gT * 3.f)) * 0.03f;
    shadow(hx, 0.9f);
    gF = pFlash; gLit = 1; gA = 1;
    if (over) {
        gParent = mul(trans(hx, 0.28f, 0), rotZ(-PI / 2));
    } else {
        float tilt = -std::sin(pLunge * PI) * 0.35f;
        gParent = mul(trans(hx, hy, 0), rotZ(tilt));
    }
    drawHero();

    // enemy
    if (!won) {
        float baseX = (room == 4) ? 1.0f : 1.6f;
        float sc = (room == 3) ? 1.25f : (room == 4) ? 0.85f : 1.f;
        float reachE = (room == 4) ? 0.9f : 2.0f;
        float ex = baseX - std::sin(eLunge * PI) * reachE + eIn * eIn * 5.f;
        ex += std::sin(gT * 60.f) * 0.05f * eFlash;
        float ey = std::fabs(std::sin(gT * 3.f + 1.f)) * 0.03f;
        shadow(ex, 1.0f * sc + (room == 4 ? 1.2f : 0.f));
        gF = eFlash; gLit = 1; gA = 1;
        gParent = mul(trans(ex, ey, 0), mul(rotY(PI), scl(sc, sc, sc)));
        drawEnemy(room);
    }
    gF = 0; gParent = ident();

    // HUD overlay
    glDisable(GL_DEPTH_TEST);
    float A = gH / gW;
    float top = A - 0.07f;
    bar(0.05f, top, 0.40f, (float)pHp / P_MAX, 0.2f, 0.85f, 0.3f);
    for (int i = 0; i < potions && i < 8; i++)
        hud(0.05f + i * 0.045f, top - 0.05f, 0.03f, 0.035f, 0.8f, 0.2f, 0.9f);
    if (!won)
        bar(0.55f, top, 0.40f, (float)eHp / ENEMIES[room].maxHp, 0.9f, 0.2f, 0.2f);
    if (over) hud(0, 0, 1, A, 0.6f, 0.0f, 0.0f, 0.40f);
    if (won)  hud(0, 0, 1, A, 1.0f, 0.85f, 0.2f, 0.20f);
}

// ---------------- JNI ----------------
extern "C" {

JNIEXPORT void JNICALL Java_com_example_dungeonduel_NativeLib_surfaceCreated(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(mu);
    ensureInit();
    buildCube();
    const char* vs =
        "attribute vec3 aPos; attribute vec3 aNrm;"
        "uniform mat4 uMVP; uniform mat4 uModel; varying vec3 vN;"
        "void main(){ vN = (uModel * vec4(aNrm, 0.0)).xyz;"
        " gl_Position = uMVP * vec4(aPos, 1.0); }";
    const char* fs =
        "precision mediump float; varying vec3 vN; uniform vec4 uC; uniform float uLit;"
        "void main(){ vec3 n = normalize(vN);"
        " float d = max(dot(n, normalize(vec3(0.4, 0.8, 0.5))), 0.0);"
        " float s = max(dot(n, normalize(vec3(-0.6, 0.2, 0.4))), 0.0);"
        " float l = 0.35 + 0.65 * d + 0.15 * s;"
        " gl_FragColor = vec4(uC.rgb * mix(1.0, l, uLit), uC.a); }";
    prog = glCreateProgram();
    glAttachShader(prog, compile(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, compile(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(prog);
    glUseProgram(prog);
    locPos = glGetAttribLocation(prog, "aPos");
    locNrm = glGetAttribLocation(prog, "aNrm");
    locMVP = glGetUniformLocation(prog, "uMVP");
    locModel = glGetUniformLocation(prog, "uModel");
    locC = glGetUniformLocation(prog, "uC");
    locLit = glGetUniformLocation(prog, "uLit");
    glEnableVertexAttribArray(locPos);
    glEnableVertexAttribArray(locNrm);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    lastT = -1;
}

JNIEXPORT void JNICALL Java_com_example_dungeonduel_NativeLib_resize(JNIEnv*, jobject, jint w, jint h) {
    std::lock_guard<std::mutex> lk(mu);
    gW = (float)w; gH = (float)h;
}

JNIEXPORT void JNICALL Java_com_example_dungeonduel_NativeLib_draw(JNIEnv*, jobject) {
    drawFrame();
}

JNIEXPORT jstring JNICALL Java_com_example_dungeonduel_NativeLib_action(JNIEnv* env, jobject, jint a) {
    std::lock_guard<std::mutex> lk(mu);
    ensureInit();
    return env->NewStringUTF(doAction(a).c_str());
}

JNIEXPORT jstring JNICALL Java_com_example_dungeonduel_NativeLib_hud(JNIEnv* env, jobject) {
    std::lock_guard<std::mutex> lk(mu);
    ensureInit();
    std::string s = "Room " + std::to_string(room + 1) + "/5   |   HP " + std::to_string(pHp) + "/" +
                    std::to_string(P_MAX) + "   |   Potions " + std::to_string(potions);
    if (!won) s += std::string("   |   ") + ENEMIES[room].name + " " + std::to_string(std::max(0, eHp));
    return env->NewStringUTF(s.c_str());
}

} // extern "C"
