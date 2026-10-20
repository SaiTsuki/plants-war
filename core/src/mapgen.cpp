#include "pw/mapgen.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <queue>
#include <random>

namespace pw {

namespace {

struct V {
    float x = 0, y = 0;
};

constexpr uint8_t kGrass = 0, kRoad = 1, kForest = 2;

struct Canvas {
    int w = 0, h = 0;
    std::vector<uint8_t> open, road, occ;
    explicit Canvas(int w_, int h_) : w(w_), h(h_), open(w_ * h_, 0), road(w_ * h_, 0), occ(w_ * h_, 0) {}
    bool in(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h; }
    int at(int x, int y) const { return y * w + x; }
    // Круг радиуса r вокруг (cx, cy): открыт, при road — ещё и дорога. Край карты (2 тайла) остаётся лесом.
    void stamp(float cx, float cy, float r, bool as_road) {
        for (int y = int(std::floor(cy - r)); y <= int(std::ceil(cy + r)); ++y)
            for (int x = int(std::floor(cx - r)); x <= int(std::ceil(cx + r)); ++x) {
                if (x < 2 || y < 2 || x >= w - 2 || y >= h - 2) continue;
                float dx = float(x) + 0.5f - cx, dy = float(y) + 0.5f - cy;
                if (dx * dx + dy * dy > r * r) continue;
                open[at(x, y)] = 1;
                if (as_road) road[at(x, y)] = 1;
            }
    }
};

// Catmull-Rom: сглаженная ломаная через опорные точки.
std::vector<V> smooth(const std::vector<V>& p) {
    if (p.size() < 3) return p;
    std::vector<V> out;
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        V p0 = p[i == 0 ? 0 : i - 1], p1 = p[i], p2 = p[i + 1], p3 = p[i + 2 < p.size() ? i + 2 : i + 1];
        for (int s = 0; s < 10; ++s) {
            float t = float(s) / 10.f, t2 = t * t, t3 = t2 * t;
            auto f = [&](float a, float b, float c, float d) {
                return 0.5f * ((2 * b) + (-a + c) * t + (2 * a - 5 * b + 4 * c - d) * t2 + (-a + 3 * b - 3 * c + d) * t3);
            };
            out.push_back({f(p0.x, p1.x, p2.x, p3.x), f(p0.y, p1.y, p2.y, p3.y)});
        }
    }
    out.push_back(p.back());
    return out;
}

void carve(Canvas& c, const std::vector<V>& pts, float r) {
    std::vector<V> poly = smooth(pts);
    const float road_r = std::max(1.2f, r * 0.55f);
    for (size_t i = 0; i + 1 < poly.size(); ++i) {
        float dx = poly[i + 1].x - poly[i].x, dy = poly[i + 1].y - poly[i].y;
        float len = std::hypot(dx, dy);
        int n = std::max(1, int(len / 0.4f));
        for (int k = 0; k <= n; ++k) {
            float t = float(k) / float(n);
            c.stamp(poly[i].x + dx * t, poly[i].y + dy * t, r, false);
            c.stamp(poly[i].x + dx * t, poly[i].y + dy * t, road_r, true);
        }
    }
}

struct Biome {
    const char* tile;
    std::vector<const char*> trees, rocks2, rocks1, towers;
};

const Biome& biome_of(int b) {
    static const Biome kForest{"tile.png", {"tree1", "tree2", "tree3", "tree4"}, {"rock1", "rock2", "mushroom", "mushroom2", "brokentree"},
                               {"rock3", "rock4", "mushroom3", "leaf"}, {"enemy_tower", "enemy_tower2", "enemy_tower3"}};
    static const Biome kWinter{"tile2.png", {"w_tree1", "w_tree2", "w_tree3", "w_tree4"}, {"w_rock1", "w_rock2"},
                               {"w_rock3", "w_leaf1", "w_leaf2"}, {"enemy_tower2", "enemy_tower3", "enemy_tower"}};
    static const Biome kDesert{"tile3.png", {"d_object1", "d_object2", "d_object3", "d_object4", "d_object5", "d_object6"},
                               {"d_bone1", "d_bone2", "d_bone3", "d_bone4"}, {}, {"enemy_tower3", "enemy_tower2", "enemy_tower"}};
    return b == 1 ? kWinter : b == 2 ? kDesert : kForest;
}

struct Plan {
    V p, e;                  // центры святилищ
    std::vector<V> spots;    // площадки под точки захвата
};

// Планировка в тайлах: прорезает дороги и поляны; возвращает базы и площадки.
Plan layout(Canvas& c, const GenSpec& s, std::mt19937& rng) {
    const float W = float(c.w), H = float(c.h);
    std::uniform_real_distribution<float> J(-0.035f, 0.035f);
    auto F = [&](float fx, float fy) { return V{fx * W, fy * H}; };
    Plan plan;
    plan.p = F(0.1f, 0.5f + J(rng) * 2.f);
    plan.e = F(0.9f, 0.5f + J(rng) * 2.f);
    const V P = plan.p, E = plan.e;
    auto clearing = [&](V v, float r) {
        c.stamp(v.x, v.y, r, false);
        c.stamp(v.x, v.y, r * 0.6f, true);
    };
    if (s.layout == "river") {
        // Два больших поля, разделённых лесным хребтом, и три моста-перешейка.
        auto ellipse = [&](V ctr, float rx, float ry) {
            for (int y = 2; y < c.h - 2; ++y)
                for (int x = 2; x < c.w - 2; ++x) {
                    float dx = (float(x) + 0.5f - ctr.x) / rx, dy = (float(y) + 0.5f - ctr.y) / ry;
                    if (dx * dx + dy * dy <= 1.f) c.open[c.at(x, y)] = 1;
                }
        };
        ellipse(F(0.24f, 0.5f), 0.17f * W, 0.4f * H);
        ellipse(F(0.76f, 0.5f), 0.17f * W, 0.4f * H);
        const float ys[3] = {0.5f, 0.22f + J(rng), 0.78f + J(rng)};
        for (float y : ys) {
            carve(c, {F(0.36f, y), F(0.5f, y), F(0.64f, y)}, 2.3f);
            clearing(F(0.5f, y), 3.6f);
            carve(c, {P, F(0.25f, 0.5f + (y - 0.5f) * 0.5f), F(0.37f, y)}, 2.6f);
            carve(c, {E, F(0.75f, 0.5f + (y - 0.5f) * 0.5f), F(0.63f, y)}, 2.6f);
            plan.spots.push_back(F(0.5f, y));
        }
    } else if (s.layout == "ring") {
        // Лесной остров в центре: две дуги вокруг и узкий туннель напрямик.
        const float j = J(rng);
        carve(c, {P, F(0.28f, 0.42f), F(0.37f, 0.24f + j), F(0.5f, 0.15f + j), F(0.63f, 0.24f + j), F(0.72f, 0.42f), E}, 3.2f);
        carve(c, {P, F(0.28f, 0.58f), F(0.37f, 0.76f - j), F(0.5f, 0.85f - j), F(0.63f, 0.76f - j), F(0.72f, 0.58f), E}, 3.2f);
        carve(c, {P, F(0.3f, 0.5f), F(0.5f, 0.5f), F(0.7f, 0.5f), E}, 1.7f);
        plan.spots = {F(0.5f, 0.5f), F(0.5f, 0.15f + j), F(0.5f, 0.85f - j)};
        for (auto& v : plan.spots) clearing(v, v.y == 0.5f * H ? 3.2f : 4.6f);
    } else if (s.layout == "fork") {
        // Общий ствол, две ветки вокруг острова, тупики-засады.
        const float j = J(rng);
        carve(c, {P, F(0.2f, 0.5f), F(0.34f, 0.5f)}, 3.6f);
        carve(c, {F(0.34f, 0.5f), F(0.42f, 0.33f), F(0.5f, 0.28f + j), F(0.58f, 0.33f), F(0.66f, 0.5f)}, 3.0f);
        carve(c, {F(0.34f, 0.5f), F(0.42f, 0.67f), F(0.5f, 0.72f - j), F(0.58f, 0.67f), F(0.66f, 0.5f)}, 3.0f);
        carve(c, {F(0.66f, 0.5f), F(0.8f, 0.5f), E}, 3.6f);
        carve(c, {F(0.5f, 0.28f + j), F(0.5f, 0.1f)}, 1.8f);
        carve(c, {F(0.5f, 0.72f - j), F(0.5f, 0.9f)}, 1.8f);
        clearing(F(0.5f, 0.09f), 3.8f);
        clearing(F(0.5f, 0.91f), 3.8f);
        plan.spots = {F(0.5f, 0.28f + j), F(0.5f, 0.72f - j), F(0.36f, 0.5f)};
        for (auto& v : plan.spots) clearing(v, 4.2f);
    } else {  // triple
        const float a = J(rng), b = J(rng);
        carve(c, {P, F(0.26f, 0.2f + a), F(0.5f, 0.14f + a), F(0.74f, 0.2f + a), E}, 3.2f);
        carve(c, {P, F(0.3f, 0.5f + b), F(0.5f, 0.5f + b), F(0.7f, 0.5f + b), E}, 3.8f);
        carve(c, {P, F(0.26f, 0.8f - a), F(0.5f, 0.86f - a), F(0.74f, 0.8f - a), E}, 3.2f);
        carve(c, {F(0.38f, 0.19f + a), F(0.38f, 0.5f + b)}, 2.2f);
        carve(c, {F(0.62f, 0.5f + b), F(0.62f, 0.81f - a)}, 2.2f);
        plan.spots = {F(0.5f, 0.5f + b), F(0.5f, 0.14f + a), F(0.5f, 0.86f - a)};
        for (auto& v : plan.spots) clearing(v, 5.f);
    }
    // Базы: поляна с дорогой вокруг святилища.
    for (V v : {P, E}) {
        c.stamp(v.x, v.y, 6.5f, false);
        c.stamp(v.x, v.y, 4.5f, true);
    }
    return plan;
}

bool reachable(const Canvas& c, const std::vector<uint8_t>& block, V from, V to, float tol) {
    auto free_near = [&](V v, int& ox, int& oy) {
        int cx = int(v.x), cy = int(v.y);
        for (int r = 0; r < 8; ++r)
            for (int dy = -r; dy <= r; ++dy)
                for (int dx = -r; dx <= r; ++dx) {
                    int x = cx + dx, y = cy + dy;
                    if (c.in(x, y) && !block[c.at(x, y)]) return ox = x, oy = y, true;
                }
        return false;
    };
    int sx, sy;
    if (!free_near(from, sx, sy)) return false;
    std::vector<uint8_t> seen(c.w * c.h, 0);
    std::queue<std::pair<int, int>> q;
    q.push({sx, sy});
    seen[c.at(sx, sy)] = 1;
    while (!q.empty()) {
        auto [x, y] = q.front();
        q.pop();
        if (std::hypot(float(x) + 0.5f - to.x, float(y) + 0.5f - to.y) <= tol) return true;
        for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
            int nx = x + dx, ny = y + dy;
            if (!c.in(nx, ny) || seen[c.at(nx, ny)] || block[c.at(nx, ny)]) continue;
            seen[c.at(nx, ny)] = 1;
            q.push({nx, ny});
        }
    }
    return false;
}

bool build(const GenSpec& s, MapData& out) {
    std::mt19937 rng(s.seed * 2654435761u + 12345u);
    Canvas c(s.w, s.h);
    // Зеркала: игрок слева или справа, карта вверх ногами — одна планировка даёт четыре расклада.
    const bool flip_x = (rng() & 1) != 0, flip_y = (rng() & 1) != 0;
    Plan plan = layout(c, s, rng);
    if (flip_x || flip_y) {
        Canvas f(c.w, c.h);
        for (int y = 0; y < c.h; ++y)
            for (int x = 0; x < c.w; ++x) {
                int fx = flip_x ? c.w - 1 - x : x, fy = flip_y ? c.h - 1 - y : y;
                f.open[f.at(fx, fy)] = c.open[c.at(x, y)];
                f.road[f.at(fx, fy)] = c.road[c.at(x, y)];
            }
        c = f;
        auto tr = [&](V& v) {
            if (flip_x) v.x = float(c.w) - v.x;
            if (flip_y) v.y = float(c.h) - v.y;
        };
        tr(plan.p);
        tr(plan.e);
        for (auto& v : plan.spots) tr(v);
    }
    const Biome& bio = biome_of(s.biome);
    out = {};
    out.w = s.w, out.h = s.h;
    out.tile_src = bio.tile;
    out.tile_w = out.tile_h = 32;
    out.tiles.assign(s.w * s.h, 0);
    out.ground.assign(s.w * s.h, kForest);
    for (int i = 0; i < s.w * s.h; ++i)
        if (c.open[i]) out.ground[i] = c.road[i] ? kRoad : kGrass;

    auto free_area = [&](int x, int y, int n) {
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                if (!c.in(x + i, y + j) || c.occ[c.at(x + i, y + j)]) return false;
            }
        return true;
    };
    auto all_ground = [&](int x, int y, int n, uint8_t g) {
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (out.ground[c.at(x + i, y + j)] != g) return false;
        return true;
    };
    auto not_ground = [&](int x, int y, int n, uint8_t g) {
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (out.ground[c.at(x + i, y + j)] == g) return false;
        return true;
    };
    auto mark = [&](int x, int y, int n) {
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) c.occ[c.at(x + i, y + j)] = 1;
    };
    auto add = [&](const std::string& type, const std::string& name, int x, int y, int n, int dir) {
        out.objects.push_back({type, name, x, y, dir});
        mark(x, y, n);
    };
    auto dir_to = [](V a, V b) {
        int d = int(std::lround(std::atan2(b.y - a.y, b.x - a.x) / 0.785398f));
        return ((d % 8) + 8) % 8;
    };

    // Святилища 3×3 по центру баз.
    const int pxi = int(plan.p.x), pyi = int(plan.p.y), exi = int(plan.e.x), eyi = int(plan.e.y);
    add("player_holy", "player_holy", pxi - 1, pyi - 1, 3, dir_to(plan.p, plan.e));
    add("enemy_holy", "enemy_holy", exi - 1, eyi - 1, 3, dir_to(plan.e, plan.p));

    // Башни: на дороге в 12..24 тайлах от святилища зверей, с зазором 7; свои — ближе к базе игрока.
    auto place_towers = [&](V base, int count, bool enemy) {
        std::vector<std::pair<int, int>> cand;
        for (int y = 2; y < s.h - 3; ++y)
            for (int x = 2; x < s.w - 3; ++x) {
                float d = std::hypot(float(x) + 1.f - base.x, float(y) + 1.f - base.y);
                float lo = enemy ? 12.f : 9.f, hi = enemy ? 24.f : 14.f;
                if (d < lo || d > hi || !all_ground(x, y, 2, kRoad) || !free_area(x, y, 2)) continue;
                cand.push_back({x, y});
            }
        std::shuffle(cand.begin(), cand.end(), rng);
        std::vector<std::pair<int, int>> got;
        for (auto [x, y] : cand) {
            if (int(got.size()) >= count) break;
            bool ok = free_area(x, y, 2);
            for (auto [gx, gy] : got) ok &= std::hypot(float(x - gx), float(y - gy)) >= 7.f;
            if (!ok) continue;
            got.push_back({x, y});
            std::string name = enemy ? bio.towers[(got.size() + s.seed) % bio.towers.size()] : "player_tower";
            add(enemy ? "enemy_tower" : "player_tower", name, x, y, 2, int(rng() % 8));
        }
    };
    place_towers(plan.e, s.towers, true);
    place_towers(plan.p, 2, false);

    // Расстояние от открытой земли для лесных тайлов (по 8 соседям).
    std::vector<int> dopen(s.w * s.h, 1 << 20);
    {
        std::queue<int> q;
        for (int i = 0; i < s.w * s.h; ++i)
            if (out.ground[i] != kForest) dopen[i] = 0, q.push(i);
        while (!q.empty()) {
            int i = q.front();
            q.pop();
            int x = i % s.w, y = i / s.w;
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx) {
                    int nx = x + dx, ny = y + dy;
                    if (!c.in(nx, ny) || dopen[c.at(nx, ny)] <= dopen[i] + 1) continue;
                    dopen[c.at(nx, ny)] = dopen[i] + 1;
                    q.push(c.at(nx, ny));
                }
        }
    }
    // Стена леса по краям дорог и редкие деревья в глубине (глубина закрашена тёмным лесом, пройти нельзя).
    std::uniform_real_distribution<float> U(0.f, 1.f);
    for (int y0 = int(rng() % 2); y0 < s.h - 1; y0 += 2)
        for (int x0 = int(rng() % 2); x0 < s.w - 1; x0 += 2) {
            int x = x0, y = y0;
            if (U(rng) < 0.3f) x += int(rng() % 3) - 1, y += int(rng() % 3) - 1;
            if (!c.in(x, y) || !c.in(x + 1, y + 1) || !all_ground(x, y, 2, kForest) || !free_area(x, y, 2)) continue;
            int d = std::min({dopen[c.at(x, y)], dopen[c.at(x + 1, y)], dopen[c.at(x, y + 1)], dopen[c.at(x + 1, y + 1)]});
            float p = d <= 2 ? 1.f : d <= 4 ? 0.5f : d <= 7 ? 0.18f : 0.03f;
            if (U(rng) >= p) continue;
            add("tree", bio.trees[rng() % bio.trees.size()], x, y, 2, 0);
        }
    // Камни и грибы на просторных полянах: не ближе 2 тайлов к лесу, 5 к площадкам и 8 к базам.
    int want = s.w * s.h / 90;
    for (int tries = 0; tries < want * 12 && want > 0; ++tries) {
        int n = (rng() % 3 == 0 && !bio.rocks1.empty()) ? 1 : 2;
        int x = 3 + int(rng() % (s.w - 6)), y = 3 + int(rng() % (s.h - 6));
        if (!c.in(x + 1, y + 1) || !all_ground(x, y, n, kGrass) || !free_area(x, y, n)) continue;
        bool wide = true;
        for (int dy = -2; dy <= n + 1 && wide; ++dy)
            for (int dx = -2; dx <= n + 1; ++dx) {
                int nx = x + dx, ny = y + dy;
                if (c.in(nx, ny) && out.ground[c.at(nx, ny)] == kForest) wide = false;
            }
        if (!wide) continue;
        V ctr{float(x) + 0.5f * float(n), float(y) + 0.5f * float(n)};
        bool far_ok = std::hypot(ctr.x - plan.p.x, ctr.y - plan.p.y) > 8.f && std::hypot(ctr.x - plan.e.x, ctr.y - plan.e.y) > 8.f;
        for (auto& sp : plan.spots) far_ok &= std::hypot(ctr.x - sp.x, ctr.y - sp.y) > 5.f;
        if (!far_ok) continue;
        const auto& list = n == 1 ? bio.rocks1 : bio.rocks2;
        if (list.empty()) continue;
        add("rock", list[rng() % list.size()], x, y, n, 0);
        --want;
    }

    // Проверка: база → база и каждая площадка достижимы по свободным тайлам.
    std::vector<uint8_t> block(s.w * s.h, 0);
    for (int i = 0; i < s.w * s.h; ++i) block[i] = out.ground[i] == kForest || c.occ[i];
    // Тайлы святилищ не считаем стеной для цели/старта: идём к границе базы.
    if (!reachable(c, block, {plan.p.x, plan.p.y + 3.5f}, {plan.e.x, plan.e.y + 3.5f}, 1.5f)) return false;
    for (auto& sp : plan.spots)
        if (!reachable(c, block, {plan.p.x, plan.p.y + 3.5f}, sp, 2.5f)) return false;
    for (auto& sp : plan.spots) out.spots.push_back({int(sp.x), int(sp.y)});
    return true;
}

}  // namespace

bool parse_gen_spec(const std::string& name, GenSpec& out) {
    if (name.rfind("gen:", 0) != 0) return false;
    char layout[24] = {};
    int w = 0, h = 0, biome = 0, towers = 2;
    unsigned seed = 1;
    if (std::sscanf(name.c_str(), "gen:%23[a-z]:%dx%d:%u:%d:%d", layout, &w, &h, &seed, &biome, &towers) < 4) return false;
    out.layout = layout;
    out.w = std::clamp(w, 40, 120);
    out.h = std::clamp(h, 32, 100);
    out.seed = seed;
    out.biome = std::clamp(biome, 0, 2);
    out.towers = std::clamp(towers, 0, 8);
    return true;
}

std::string gen_name(const GenSpec& s) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "gen:%s:%dx%d:%u:%d:%d", s.layout.c_str(), s.w, s.h, s.seed, s.biome, s.towers);
    return buf;
}

bool generate_map(const GenSpec& spec, MapData& out) {
    GenSpec s = spec;
    for (int attempt = 0; attempt < 40; ++attempt, ++s.seed)
        if (build(s, out)) return true;
    return false;
}

}  // namespace pw
