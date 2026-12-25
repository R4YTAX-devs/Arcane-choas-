#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include <vector>
#include <algorithm>
#include <cmath>

static Vector3 eye;
static const Color FOG = {58, 36, 62, 255};

// Lit, fogged, batched box rotated around Y
static void Box(Vector3 p, Vector3 s, Color c, float yaw = 0, bool glow = false) {
    static const int F[6][4] = {{6,7,3,2},{4,5,7,6},{1,0,2,3},{5,1,3,7},{0,4,6,2},{0,1,5,4}};
    static const float L[6] = {1.0f, .85f, .55f, .72f, .63f, .4f};
    float cs = cosf(yaw), sn = sinf(yaw);
    float fog = glow ? 0 : Clamp((Vector3Distance(p, eye) - 10) / 30, 0, 1);
    Vector3 v[8];
    for (int i = 0; i < 8; i++) {
        float x = (i & 1 ? .5f : -.5f) * s.x, y = (i & 2 ? .5f : -.5f) * s.y, z = (i & 4 ? .5f : -.5f) * s.z;
        v[i] = {p.x + x * cs + z * sn, p.y + y, p.z - x * sn + z * cs};
    }
    rlCheckRenderBatchLimit(24);
    rlBegin(RL_QUADS);
    for (int f = 0; f < 6; f++) {
        float l = glow ? 1 : L[f];
        rlColor4ub((unsigned char)Lerp(c.r * l, FOG.r, fog), (unsigned char)Lerp(c.g * l, FOG.g, fog),
                   (unsigned char)Lerp(c.b * l, FOG.b, fog), 255);
        for (int k = 0; k < 4; k++) rlVertex3f(v[F[f][k]].x, v[F[f][k]].y, v[F[f][k]].z);
    }
    rlEnd();
}

struct Zombie { Vector3 p; float hp, speed, phase, hurt, bladeCd; bool big; };
struct Bit { Vector3 p, v; float life; Color c; };
struct Tracer { Vector3 a, b; float life; };

struct Game {
    Vector3 pos = {0, 1.7f, 0};
    float yaw = 0, pitch = -0.1f, hp = 100, maxHp = 100, speed = 5.5f;
    float dmg = 20, fireDelay = .45f, fireCd = 0, bladeDmg = 25, spin = 3, radius = 2.3f;
    float angle = 0, spawnCd = 0, time = 0, droneCd = 0, flash = 0, recoil = 0, pickWait = 0;
    int blades = 1, drones = 0, kills = 0, xp = 0, need = 5, level = 1;
    bool picking = false;
    int cards[3] = {0, 1, 2};
    std::vector<Zombie> z; std::vector<Bit> bits; std::vector<Tracer> tr;
};

static const char* NAME[8] = {"+1 SWORD", "SHARPEN", "DRONE", "BIG BULLETS", "RAPID FIRE", "MEDKIT", "SWIFT BOOTS", "LONG REACH"};
static const char* DESC[8] = {"One more spinning blade", "Blade damage + spin", "A buddy that shoots", "Gun damage +35%",
                              "Shoot 20% faster", "Full heal, +20 max HP", "Move 12% faster", "Wider blade circle"};

static void Apply(Game& g, int c) {
    switch (c) {
        case 0: g.blades++; break;
        case 1: g.bladeDmg *= 1.35f; g.spin += .6f; break;
        case 2: g.drones++; break;
        case 3: g.dmg *= 1.35f; break;
        case 4: g.fireDelay *= .8f; break;
        case 5: g.maxHp += 20; g.hp = g.maxHp; break;
        case 6: g.speed *= 1.12f; break;
        case 7: g.radius += .35f; break;
    }
}

static void Roll(Game& g) {
    std::vector<int> pool;
    for (int i = 0; i < 8; i++) {
        if ((i == 0 && g.blades >= 8) || (i == 2 && g.drones >= 4) || (i == 7 && g.radius >= 3.6f)) continue;
        pool.push_back(i);
    }
    for (int i = 0; i < 3; i++) {
        int k = GetRandomValue(0, (int)pool.size() - 1);
        g.cards[i] = pool[k];
        pool.erase(pool.begin() + k);
    }
}

static void Hit(Game& g, Zombie& z, float d) {
    z.hp -= d; z.hurt = .12f;
    for (int i = 0; i < 5 && g.bits.size() < 300; i++)
        g.bits.push_back({{z.p.x, 1.3f, z.p.z},
            {GetRandomValue(-30, 30) / 10.f, GetRandomValue(10, 45) / 10.f, GetRandomValue(-30, 30) / 10.f},
            .6f, {170, 20, 30, 255}});
}

static Zombie* Nearest(Game& g, Vector3 from, float range) {
    Zombie* best = nullptr;
    for (auto& z : g.z) {
        float d = Vector2Distance({from.x, from.z}, {z.p.x, z.p.z});
        if (z.hp > 0 && d < range) { range = d; best = &z; }
    }
    return best;
}

static Vector3 Orbit(const Game& g, int i, int n, float a, float r, float y) {
    a += i * 2 * PI / n;
    return {g.pos.x + sinf(a) * r, y, g.pos.z + cosf(a) * r};
}

static void Update(Game& g, Vector2 stick, float dt) {
    g.time += dt; g.angle += g.spin * dt; g.flash -= dt; g.recoil = fmaxf(0, g.recoil - dt * 6);
    Vector3 fwd = {sinf(g.yaw), 0, cosf(g.yaw)}, right = {-fwd.z, 0, fwd.x};
    Vector3 mv = Vector3Add(Vector3Scale(fwd, -stick.y), Vector3Scale(right, stick.x));
    g.pos = Vector3Add(g.pos, Vector3Scale(mv, g.speed * dt));
    g.pos.x = Clamp(g.pos.x, -40, 40); g.pos.z = Clamp(g.pos.z, -40, 40);

    g.spawnCd -= dt;
    if (g.spawnCd <= 0 && g.z.size() < 45) {
        float a = GetRandomValue(0, 628) / 100.f, r = (float)GetRandomValue(18, 28);
        bool big = g.time > 40 && GetRandomValue(0, 9) == 0;
        float hp = (40 + g.time * .6f) * (big ? 4 : 1);
        g.z.push_back({{g.pos.x + sinf(a) * r, 0, g.pos.z + cosf(a) * r}, hp,
                       (big ? 1.4f : 2.f) + GetRandomValue(0, 10) / 10.f, a, 0, 0, big});
        g.spawnCd = fmaxf(.25f, 1.2f - g.time * .007f);
    }

    for (size_t i = 0; i < g.z.size(); i++) {
        Zombie& z = g.z[i];
        Vector3 to = {g.pos.x - z.p.x, 0, g.pos.z - z.p.z};
        float d = Vector3Length(to);
        if (d > 1.1f) z.p = Vector3Add(z.p, Vector3Scale(to, z.speed * dt / d));
        else g.hp -= (z.big ? 25 : 10) * dt;
        for (size_t j = i + 1; j < g.z.size(); j++) {
            Vector3 s = Vector3Subtract(z.p, g.z[j].p);
            float l = Vector3Length(s);
            if (l < .8f && l > .001f) {
                s = Vector3Scale(s, (.8f - l) * .5f / l);
                z.p = Vector3Add(z.p, s); g.z[j].p = Vector3Subtract(g.z[j].p, s);
            }
        }
        z.phase += dt * z.speed * 3; z.hurt -= dt; z.bladeCd -= dt;
        for (int b = 0; b < g.blades; b++) {
            Vector3 bp = Orbit(g, b, g.blades, g.angle, g.radius, 0);
            if (z.bladeCd <= 0 && Vector3Distance(bp, z.p) < (z.big ? 1.3f : .9f)) { Hit(g, z, g.bladeDmg); z.bladeCd = .35f; }
        }
    }

    g.fireCd -= dt;
    if (g.fireCd <= 0) {
        Zombie* t = nullptr; float best = 28;
        for (auto& z : g.z) {
            Vector3 to = {z.p.x - g.pos.x, 0, z.p.z - g.pos.z};
            float d = Vector3Length(to);
            if (d < best && Vector3DotProduct(Vector3Normalize(to), fwd) > .95f) { best = d; t = &z; }
        }
        if (t) {
            Hit(g, *t, g.dmg); g.fireCd = g.fireDelay; g.recoil = 1;
            g.tr.push_back({{g.pos.x + fwd.x + right.x * .35f, 1.35f, g.pos.z + fwd.z + right.z * .35f},
                            {t->p.x, 1.3f, t->p.z}, .07f});
        }
    }
    g.droneCd -= dt;
    if (g.droneCd <= 0) {
        for (int i = 0; i < g.drones; i++) {
            Vector3 dp = Orbit(g, i, g.drones, g.time, 1.8f, 2.4f);
            if (Zombie* t = Nearest(g, dp, 16)) { Hit(g, *t, g.dmg * .7f); g.tr.push_back({dp, {t->p.x, 1.2f, t->p.z}, .08f}); }
        }
        g.droneCd = .8f;
    }

    for (auto& z : g.z) if (z.hp <= 0) { g.kills++; g.xp += z.big ? 4 : 1; }
    g.z.erase(std::remove_if(g.z.begin(), g.z.end(), [](const Zombie& z) { return z.hp <= 0; }), g.z.end());
    for (auto& b : g.bits) { b.v.y -= 12 * dt; b.p = Vector3Add(b.p, Vector3Scale(b.v, dt)); b.life -= dt; }
    g.bits.erase(std::remove_if(g.bits.begin(), g.bits.end(), [](const Bit& b) { return b.life <= 0; }), g.bits.end());
    for (auto& t : g.tr) t.life -= dt;
    g.tr.erase(std::remove_if(g.tr.begin(), g.tr.end(), [](const Tracer& t) { return t.life <= 0; }), g.tr.end());
    if (g.xp >= g.need && g.hp > 0) {
        g.xp -= g.need; g.need += 3; g.level++; g.picking = true; g.pickWait = .6f; Roll(g);
    }
}

static void DrawZombie(const Zombie& z, Vector3 player) {
    float yaw = atan2f(player.x - z.p.x, player.z - z.p.z), k = z.big ? 1.5f : 1, sw = sinf(z.phase) * .25f;
    auto part = [&](float x, float y, float f, Vector3 s, Color c, bool glow = false) {
        Vector3 p = {z.p.x + (x * cosf(yaw) + f * sinf(yaw)) * k, y * k, z.p.z + (-x * sinf(yaw) + f * cosf(yaw)) * k};
        Box(p, Vector3Scale(s, k), c, yaw, glow);
    };
    Color skin = z.hurt > 0 ? WHITE : Color{110, 170, 90, 255};
    Color shirt = z.big ? Color{140, 45, 55, 255} : Color{70, 80, 125, 255};
    part(-.18f, .4f, sw, {.24f, .8f, .26f}, {50, 45, 55, 255});
    part(.18f, .4f, -sw, {.24f, .8f, .26f}, {50, 45, 55, 255});
    part(0, 1.15f, 0, {.68f, .72f, .36f}, shirt);
    part(0, 1.76f, .05f, {.48f, .46f, .46f}, skin);
    part(-.44f, 1.32f, .35f + sw * .4f, {.17f, .17f, .75f}, skin);
    part(.44f, 1.32f, .35f - sw * .4f, {.17f, .17f, .75f}, skin);
    part(-.11f, 1.81f, .29f, {.1f, .07f, .03f}, {255, 220, 40, 255}, true);
    part(.11f, 1.81f, .29f, {.1f, .07f, .03f}, {255, 220, 40, 255}, true);
}

int main(int, char**) {
    SetConfigFlags(FLAG_MSAA_4X_HINT | FLAG_VSYNC_HINT);
    InitWindow(0, 0, "Zombie Cards");
    SetTargetFPS(60);
    Game g;
    int moveId = -1, lookId = -1;
    Vector2 origin = {0, 0}, last = {0, 0}, stick = {0, 0};
    bool wasTouch = false;

    while (!WindowShouldClose()) {
        float dt = fminf(GetFrameTime(), .05f);
        int w = GetScreenWidth(), h = GetScreenHeight(), n = GetTouchPointCount();
        float u = h / 720.f;
        bool tap = n > 0 && !wasTouch;
        wasTouch = n > 0;
        bool moveSeen = false, lookSeen = false;
        for (int i = 0; i < n; i++) {
            int id = GetTouchPointId(i);
            Vector2 p = GetTouchPosition(i);
            if (id != moveId && id != lookId) {
                if (p.x < w / 2 && moveId < 0) { moveId = id; origin = p; }
                else if (p.x >= w / 2 && lookId < 0) { lookId = id; last = p; }
            }
            if (id == moveId) {
                moveSeen = true;
                stick = Vector2ClampValue(Vector2Scale(Vector2Subtract(p, origin), 1 / (90 * u)), 0, 1);
            }
            if (id == lookId) {
                lookSeen = true;
                if (!g.picking) {
                    g.yaw -= (p.x - last.x) * .005f / u;
                    g.pitch = Clamp(g.pitch - (p.y - last.y) * .004f / u, -.8f, .6f);
                }
                last = p;
            }
        }
        if (!moveSeen) { moveId = -1; stick = {0, 0}; }
        if (!lookSeen) lookId = -1;

        Rectangle card[3];
        for (int i = 0; i < 3; i++) card[i] = {w / 2 + (i - 1) * 330 * u - 150 * u, h / 2 - 180 * u, 300 * u, 380 * u};

        if (g.hp <= 0) {
            g.pickWait -= dt;
            if (tap && g.pickWait < -1) g = Game();
        } else if (g.picking) {
            g.pickWait -= dt;
            for (int i = 0; i < 3; i++)
                if (tap && g.pickWait <= 0 && CheckCollisionPointRec(GetTouchPosition(0), card[i])) {
                    Apply(g, g.cards[i]); g.picking = false;
                }
        } else Update(g, stick, dt);

        eye = g.pos;
        Camera3D cam = {eye, Vector3Add(eye, {sinf(g.yaw) * cosf(g.pitch), sinf(g.pitch), cosf(g.yaw) * cosf(g.pitch)}),
                        {0, 1, 0}, 70, CAMERA_PERSPECTIVE};
        BeginDrawing();
        ClearBackground(FOG);
        int horizon = (int)(h / 2 + tanf(g.pitch) * h / 2 / tanf(35 * DEG2RAD));
        DrawRectangleGradientV(0, horizon - h, w, h, {10, 10, 32, 255}, FOG);
        BeginMode3D(cam);
        for (int x = -12; x < 12; x++)
            for (int z = -12; z < 12; z++)
                Box({x * 4 + 2.f, -.1f, z * 4 + 2.f}, {4, .2f, 4}, (x + z) & 1 ? Color{52, 62, 56, 255} : Color{43, 52, 49, 255});
        for (int i = 0; i < 60; i++) {  // tombstones and dead trees
            Vector3 p = {(float)((i * 37) % 83 - 41), 0, (float)((i * 53) % 79 - 39)};
            if (i % 4) Box({p.x, .55f, p.z}, {.8f, 1.1f, .25f}, {120, 118, 135, 255}, i * .7f);
            else {
                Box({p.x, 2, p.z}, {.4f, 4, .4f}, {70, 48, 42, 255}, (float)i);
                Box({p.x, 3, p.z}, {2, .18f, .18f}, {70, 48, 42, 255}, (float)i);
            }
        }
        for (const auto& z : g.z) DrawZombie(z, g.pos);
        for (int i = 0; i < g.blades; i++) {
            float a = g.angle + i * 2 * PI / g.blades;
            Box(Orbit(g, i, g.blades, g.angle, g.radius, 1.05f), {.14f, .07f, 1.1f}, {210, 230, 255, 255}, a, true);
            Box(Orbit(g, i, g.blades, g.angle, g.radius - .65f, 1.05f), {.36f, .12f, .22f}, {255, 180, 40, 255}, a);
            for (int t = 1; t < 5; t++)
                Box(Orbit(g, i, g.blades, g.angle - t * .09f, g.radius + .3f, 1.05f), {.1f, .03f, .1f}, {90, 200, 255, 255}, a, true);
        }
        for (int i = 0; i < g.drones; i++) {
            Vector3 p = Orbit(g, i, g.drones, g.time, 1.8f, 2.4f);
            Box(p, {.32f, .14f, .32f}, {190, 195, 210, 255}, g.time);
            Box(p, {.7f, .03f, .06f}, {40, 40, 50, 255}, g.time * 25);
            Box({p.x, p.y - .1f, p.z}, {.08f, .06f, .08f}, {0, 255, 220, 255}, 0, true);
        }
        for (const auto& b : g.bits) Box(b.p, {.09f, .09f, .09f}, b.c);
        for (const auto& t : g.tr) DrawCylinderEx(t.a, t.b, .025f, .01f, 4, {255, 220, 120, 255});
        DrawSphere(Vector3Add(eye, {30, 25, 70}), 5, {245, 235, 200, 255});
        EndMode3D();

        float r = g.recoil * 30 * u, gx = w * .66f, gy = h - 120 * u + r;
        if (g.recoil > .7f) DrawCircleGradient((int)gx, (int)(gy - 30 * u), 55 * u, {255, 240, 160, 255}, BLANK);
        DrawRectanglePro({gx, gy, 55 * u, 190 * u}, {27 * u, 0}, -18, {45, 48, 60, 255});
        DrawRectanglePro({gx, gy, 18 * u, 180 * u}, {9 * u, 0}, -18, {95, 100, 120, 255});
        DrawCircleLines(w / 2, h / 2, 9 * u, {255, 255, 255, 180});
        if (g.flash > 0 || (g.hp < 35 && g.hp > 0)) DrawRectangle(0, 0, w, h, {200, 0, 0, 50});
        auto text = [&](const char* s, float x, float y, float size, Color c) {
            int fs = (int)(size * u);
            DrawText(s, (int)x - MeasureText(s, fs) / 2, (int)y, fs, c);
        };
        DrawRectangle(20 * u, 20 * u, 300 * u, 24 * u, {0, 0, 0, 160});
        DrawRectangle(20 * u, 20 * u, 300 * u * Clamp(g.hp / g.maxHp, 0, 1), 24 * u, {230, 50, 70, 255});
        DrawRectangle(20 * u, 52 * u, 300 * u * Clamp((float)g.xp / g.need, 0, 1), 10 * u, SKYBLUE);
        text(TextFormat("LV %i   KILLS %i   %i:%02i", g.level, g.kills, (int)g.time / 60, (int)g.time % 60), w / 2, 20 * u, 30, RAYWHITE);
        if (moveId >= 0) {
            DrawCircleLines((int)origin.x, (int)origin.y, 90 * u, {255, 255, 255, 120});
            DrawCircleV(Vector2Add(origin, Vector2Scale(stick, 90 * u)), 35 * u, {255, 255, 255, 100});
        }
        if (g.picking && g.hp > 0) {
            DrawRectangle(0, 0, w, h, {0, 0, 0, 170});
            text("PICK AN UPGRADE", w / 2, h / 2 - 260 * u, 50, GOLD);
            for (int i = 0; i < 3; i++) {
                Rectangle c = card[i];
                DrawRectangleRounded(c, .12f, 8, {38, 30, 66, 255});
                DrawRectangleRounded({c.x + 12 * u, c.y + 12 * u, c.width - 24 * u, 140 * u}, .15f, 8,
                                     i == 0 ? MAROON : i == 1 ? DARKBLUE : DARKGREEN);
                text(TextFormat("%i", i + 1), c.x + c.width / 2, c.y + 45 * u, 80, RAYWHITE);
                text(NAME[g.cards[i]], c.x + c.width / 2, c.y + 190 * u, 34, GOLD);
                text(DESC[g.cards[i]], c.x + c.width / 2, c.y + 260 * u, 20, RAYWHITE);
            }
        }
        if (g.hp <= 0) {
            DrawRectangle(0, 0, w, h, {40, 0, 0, 180});
            text("YOU GOT EATEN", w / 2, h / 2 - 60 * u, 70, RED);
            text("Tap to try again", w / 2, h / 2 + 40 * u, 30, RAYWHITE);
        }
        EndDrawing();
    }
    CloseWindow();
    return 0;
}
