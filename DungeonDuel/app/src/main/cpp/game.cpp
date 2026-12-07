// Dungeon Duel - game logic + OpenGL ES 2.0 renderer (native side)
#include <jni.h>
#include <GLES2/gl2.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <mutex>
#include <random>
#include <string>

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

static GLuint prog = 0;
static GLint locP, locR, locC, locAsp;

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

// ---------------- rendering ----------------
static GLuint compile(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    return s;
}

static void rect(float x, float y, float w, float h, float r, float g, float b, float a = 1.f) {
    static const GLfloat quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glUniform4f(locR, x, y, w, h);
    glUniform4f(locC, r, g, b, a);
    glVertexAttribPointer(locP, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
// rect that turns white when "flash" > 0 (hit effect)
static void rc(float x, float y, float w, float h, float r, float g, float b, float f) {
    rect(x, y, w, h, r + (1 - r) * f, g + (1 - g) * f, b + (1 - b) * f);
}

static void drawHero(float x, float y, float f) {
    rc(x + 0.04f, y, 0.04f, 0.09f, 0.25f, 0.25f, 0.40f, f);
    rc(x + 0.12f, y, 0.04f, 0.09f, 0.25f, 0.25f, 0.40f, f);
    rc(x + 0.02f, y + 0.09f, 0.16f, 0.14f, 0.20f, 0.45f, 0.85f, f);
    rc(x + 0.05f, y + 0.23f, 0.10f, 0.10f, 0.95f, 0.80f, 0.65f, f);
    rc(x + 0.05f, y + 0.31f, 0.10f, 0.03f, 0.40f, 0.25f, 0.10f, f);
    rc(x + 0.11f, y + 0.28f, 0.02f, 0.02f, 0, 0, 0, f);
    rc(x + 0.19f, y + 0.12f, 0.03f, 0.20f, 0.80f, 0.80f, 0.90f, f);
    rc(x + 0.17f, y + 0.14f, 0.07f, 0.02f, 0.60f, 0.40f, 0.10f, f);
    rc(x - 0.02f, y + 0.10f, 0.05f, 0.12f, 0.60f, 0.40f, 0.10f, f);
}

static void drawEnemy(int i, float x, float y, float f) {
    const Enemy& E = ENEMIES[i];
    float R = E.r, G = E.g, B = E.b;
    switch (i) {
    case 0: // slime
        rc(x, y, 0.22f, 0.12f, R, G, B, f);
        rc(x + 0.03f, y + 0.12f, 0.16f, 0.05f, R, G, B, f);
        rc(x + 0.05f, y + 0.07f, 0.04f, 0.04f, 1, 1, 1, f);
        rc(x + 0.13f, y + 0.07f, 0.04f, 0.04f, 1, 1, 1, f);
        rc(x + 0.06f, y + 0.075f, 0.02f, 0.02f, 0, 0, 0, f);
        rc(x + 0.14f, y + 0.075f, 0.02f, 0.02f, 0, 0, 0, f);
        break;
    case 1: // goblin
        rc(x + 0.05f, y, 0.03f, 0.06f, R * 0.6f, G * 0.6f, B * 0.6f, f);
        rc(x + 0.12f, y, 0.03f, 0.06f, R * 0.6f, G * 0.6f, B * 0.6f, f);
        rc(x + 0.04f, y + 0.06f, 0.12f, 0.14f, R * 0.8f, G * 0.8f, B * 0.8f, f);
        rc(x + 0.03f, y + 0.20f, 0.14f, 0.11f, R, G, B, f);
        rc(x - 0.02f, y + 0.25f, 0.05f, 0.03f, R, G, B, f);
        rc(x + 0.17f, y + 0.25f, 0.05f, 0.03f, R, G, B, f);
        rc(x + 0.06f, y + 0.26f, 0.03f, 0.03f, 1, 0.2f, 0.2f, f);
        rc(x + 0.12f, y + 0.26f, 0.03f, 0.03f, 1, 0.2f, 0.2f, f);
        break;
    case 2: // skeleton
        rc(x + 0.07f, y, 0.03f, 0.10f, R, G, B, f);
        rc(x + 0.12f, y, 0.03f, 0.10f, R, G, B, f);
        rc(x + 0.06f, y + 0.10f, 0.10f, 0.16f, R, G, B, f);
        rc(x + 0.08f, y + 0.14f, 0.06f, 0.02f, 0.1f, 0.1f, 0.1f, f);
        rc(x + 0.08f, y + 0.19f, 0.06f, 0.02f, 0.1f, 0.1f, 0.1f, f);
        rc(x + 0.05f, y + 0.26f, 0.12f, 0.11f, R, G, B, f);
        rc(x + 0.07f, y + 0.30f, 0.03f, 0.03f, 0, 0, 0, f);
        rc(x + 0.12f, y + 0.30f, 0.03f, 0.03f, 0, 0, 0, f);
        break;
    case 3: // orc
        rc(x + 0.03f, y, 0.06f, 0.08f, R * 0.5f, G * 0.5f, B * 0.5f, f);
        rc(x + 0.15f, y, 0.06f, 0.08f, R * 0.5f, G * 0.5f, B * 0.5f, f);
        rc(x, y + 0.08f, 0.24f, 0.20f, R * 0.8f, G * 0.8f, B * 0.8f, f);
        rc(x + 0.05f, y + 0.28f, 0.14f, 0.11f, R, G, B, f);
        rc(x + 0.06f, y + 0.27f, 0.02f, 0.04f, 1, 1, 1, f);
        rc(x + 0.16f, y + 0.27f, 0.02f, 0.04f, 1, 1, 1, f);
        rc(x + 0.08f, y + 0.33f, 0.03f, 0.02f, 1, 0.2f, 0.2f, f);
        rc(x + 0.14f, y + 0.33f, 0.03f, 0.02f, 1, 0.2f, 0.2f, f);
        rc(x - 0.04f, y + 0.10f, 0.03f, 0.25f, 0.50f, 0.35f, 0.20f, f);
        rc(x - 0.09f, y + 0.28f, 0.08f, 0.07f, 0.70f, 0.70f, 0.75f, f);
        break;
    default: // dragon
        rc(x + 0.04f, y, 0.05f, 0.05f, R * 0.6f, G * 0.6f, B * 0.6f, f);
        rc(x + 0.20f, y, 0.05f, 0.05f, R * 0.6f, G * 0.6f, B * 0.6f, f);
        rc(x, y + 0.04f, 0.28f, 0.18f, R, G, B, f);
        rc(x + 0.28f, y + 0.08f, 0.08f, 0.04f, R, G, B, f);
        rc(x + 0.36f, y + 0.10f, 0.05f, 0.03f, R, G, B, f);
        rc(x - 0.05f, y + 0.18f, 0.10f, 0.16f, R, G, B, f);
        rc(x - 0.10f, y + 0.28f, 0.12f, 0.08f, R, G, B, f);
        rc(x - 0.04f, y + 0.35f, 0.02f, 0.05f, 0.90f, 0.90f, 0.70f, f);
        rc(x - 0.07f, y + 0.32f, 0.02f, 0.02f, 1, 1, 0, f);
        rc(x + 0.10f, y + 0.22f, 0.16f, 0.14f, R * 0.7f, G * 0.7f, B * 0.7f, f);
        break;
    }
}

static void bar(float x, float y, float w, float frac, float r, float g, float b) {
    rect(x - 0.005f, y - 0.005f, w + 0.01f, 0.04f, 0.05f, 0.05f, 0.05f);
    rect(x, y, w * std::max(0.f, std::min(1.f, frac)), 0.03f, r, g, b);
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
    pLunge = std::max(0.f, pLunge - dt * 3.f);
    eLunge = std::max(0.f, eLunge - dt * 3.f);
    eIn    = std::max(0.f, eIn - dt * 1.8f);

    glViewport(0, 0, (GLsizei)gW, (GLsizei)gH);
    glClearColor(0.08f, 0.09f, 0.14f, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(prog);
    float A = gH / gW;
    glUniform2f(locAsp, 1.f, A);

    // wall bricks
    for (int row = 0; 0.3f + row * 0.12f < A; row++) {
        float y = 0.3f + row * 0.12f;
        rect(0, y, 1, 0.006f, 0.04f, 0.04f, 0.07f);
        for (int col = 0; col < 6; col++)
            rect(col * 0.2f + (row % 2) * 0.1f, y, 0.006f, 0.12f, 0.04f, 0.04f, 0.07f);
    }
    // torches
    float fl = 0.7f + 0.3f * std::sin(gT * 11.f);
    for (float tx : {0.08f, 0.90f}) {
        rect(tx, 0.52f, 0.02f, 0.08f, 0.35f, 0.22f, 0.10f);
        rect(tx - 0.01f, 0.60f, 0.04f, 0.05f * fl + 0.02f, 1.0f, 0.6f * fl, 0.1f);
    }
    // floor
    rect(0, 0, 1, 0.30f, 0.22f, 0.18f, 0.16f);
    rect(0, 0.28f, 1, 0.02f, 0.32f, 0.27f, 0.24f);

    // hero
    float hx = 0.12f + std::sin(pLunge * 3.14159f) * 0.25f;
    hx += std::sin(gT * 60.f) * 0.012f * pFlash;
    float hy = 0.30f + std::sin(gT * 3.f) * 0.008f;
    if (over) { hy = 0.30f; }
    drawHero(hx, hy, pFlash);

    // enemy
    if (!won) {
        float baseX = (room == 4) ? 0.52f : 0.62f;
        float ex = baseX - std::sin(eLunge * 3.14159f) * 0.25f + eIn * eIn * 0.6f;
        ex += std::sin(gT * 60.f) * 0.012f * eFlash;
        float ey = 0.30f + std::sin(gT * 3.f + 1.f) * 0.008f;
        drawEnemy(room, ex, ey, eFlash);
    }

    // HUD bars
    float top = A - 0.07f;
    bar(0.05f, top, 0.40f, (float)pHp / P_MAX, 0.2f, 0.85f, 0.3f);
    for (int i = 0; i < potions && i < 8; i++)
        rect(0.05f + i * 0.045f, top - 0.05f, 0.03f, 0.035f, 0.8f, 0.2f, 0.9f);
    if (!won)
        bar(0.55f, top, 0.40f, (float)eHp / ENEMIES[room].maxHp, 0.9f, 0.2f, 0.2f);

    if (over) rect(0, 0, 1, A, 0.6f, 0.0f, 0.0f, 0.45f);
    if (won)  rect(0, 0, 1, A, 1.0f, 0.85f, 0.2f, 0.20f);
}

// ---------------- JNI ----------------
extern "C" {

JNIEXPORT void JNICALL Java_com_example_dungeonduel_NativeLib_surfaceCreated(JNIEnv*, jobject) {
    std::lock_guard<std::mutex> lk(mu);
    ensureInit();
    const char* vs =
        "attribute vec2 p; uniform vec4 r; uniform vec2 asp;"
        "void main(){ vec2 q = r.xy + p * r.zw;"
        " gl_Position = vec4(q.x / asp.x * 2.0 - 1.0, q.y / asp.y * 2.0 - 1.0, 0.0, 1.0); }";
    const char* fs =
        "precision mediump float; uniform vec4 c; void main(){ gl_FragColor = c; }";
    prog = glCreateProgram();
    glAttachShader(prog, compile(GL_VERTEX_SHADER, vs));
    glAttachShader(prog, compile(GL_FRAGMENT_SHADER, fs));
    glLinkProgram(prog);
    glUseProgram(prog);
    locP = glGetAttribLocation(prog, "p");
    locR = glGetUniformLocation(prog, "r");
    locC = glGetUniformLocation(prog, "c");
    locAsp = glGetUniformLocation(prog, "asp");
    glEnableVertexAttribArray(locP);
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
