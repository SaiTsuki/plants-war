// Консольные проверки ядра: загрузка данных, ресурсы, прогон боя без графики.
//   ./build/pw_tests [data_dir] [stage] [seconds]
//   ./build/pw_tests [data_dir] campaign [first] [last] [difficulty]  — стадии подряд за бота-героя
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>
#include <vector>
#include "pw/ani.hpp"
#include "pw/bot.hpp"
#include "pw/data.hpp"
#include "pw/grid.hpp"
#include "pw/mapgen.hpp"
#include "pw/model.hpp"
#include "pw/progress.hpp"
#include "pw/tuning.hpp"
#include "pw/world.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

static int fails = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                \
        }                                                           \
    } while (0)

// --- Сценарии оружия: стрелок бьёт по неподвижным манекенам в свободной точке карты ---
struct Arena {
    pw::World world;
    float cx = 0, cy = 0;  // точка подальше от построек и героя
    Arena(const pw::GameData& d, pw::ResourceLibrary& r, const char* stage = "stage_001", int hero = 1) : world(d, r) {
        pw::StageSetup s;
        s.stage = stage;
        s.hero_unit_id = hero;
        s.waves = false;
        world.start(s);
        float best = -1;
        for (float y = 64; y < world.map().h * 32 - 64; y += 16)
            for (float x = 64; x < world.map().w * 32 - 64; x += 16) {
                float m = 1e9f;
                for (auto& u : world.units())
                    if (u.kind != pw::Kind::Prop || true) m = std::min(m, std::hypot(u.x - x, u.y - y) - u.size);
                if (m > best) best = m, cx = x, cy = y;
            }
    }
    int dummy(float dx, float dy) {
        int id = world.spawn("babybear", pw::Side::Enemy, 1, cx + dx, cy + dy);
        pw::Unit* u = world.mutable_unit(id);
        u->attackable = u->movable = false;
        u->hp = u->max_hp = u->base.max_hp = 100000;
        u->armor = u->base.armor = 0;
        return id;
    }
    int shooter(const char* name, int level = 1) {
        int id = world.spawn(name, pw::Side::Player, level, cx, cy);
        world.mutable_unit(id)->movable = false;
        return id;
    }
    int lost(int id) const { const pw::Unit* u = world.unit(id); return u ? u->max_hp - u->hp : -1; }
    // Прогнать t секунд; вернуть число попаданий по каждому id.
    std::map<int, int> run(float t) {
        std::map<int, int> hits;
        for (float x = 0; x < t; x += 1.f / 60.f) {
            world.step(1.f / 60.f);
            for (auto& e : world.take_events())
                if (e.type == pw::Event::Hit) ++hits[e.unit];
        }
        return hits;
    }
    const pw::Buff* buff(int id, pw::BuffType b) const {
        for (auto& x : world.unit(id)->buffs)
            if (x.type == b) return &x;
        return nullptr;
    }
};

static void weapon_scenarios(const pw::GameData& data, pw::ResourceLibrary& res) {
    {  // piercing: копьё летит на option (35) дальше цели и бьёт всех на линии по разу
        Arena a(data, res);
        a.shooter("stemskewer");
        int d1 = a.dummy(60, 0), d2 = a.dummy(80, 0), d3 = a.dummy(95, 0), off = a.dummy(60, 60);
        auto h = a.run(1.0f);  // один выстрел (задержка 1.25 с)
        CHECK(h[d1] == 1 && h[d2] == 1 && h[d3] == 1 && h[off] == 0);
        std::printf("piercing: %d %d %d off=%d\n", h[d1], h[d2], h[d3], h[off]);
    }
    {  // splash: fruitpult, радиус option 30 + полразмера цели
        Arena a(data, res);
        a.shooter("fruitpult");
        int t = a.dummy(100, 0), near = a.dummy(100, 35), far = a.dummy(100, 80);
        auto h = a.run(1.2f);
        CHECK(h[t] == 1 && h[near] == 1 && h[far] == 0);
        std::printf("splash: target=%d near=%d far=%d\n", h[t], h[near], h[far]);
    }
    {  // body splash: flametree жжёт вокруг себя в радиусе 60 + полразмера
        Arena a(data, res);
        a.shooter("flametree");
        int d1 = a.dummy(30, 0), d2 = a.dummy(-60, 0), d3 = a.dummy(0, 110);
        auto h = a.run(0.8f);
        CHECK(h[d1] == 1 && h[d2] == 1 && h[d3] == 0);
        std::printf("body splash: %d %d far=%d\n", h[d1], h[d2], h[d3]);
    }
    {  // slow: iceshooter вешает замедление на option (2) с
        Arena a(data, res);
        a.shooter("iceshooter");
        int t = a.dummy(80, 0);
        a.run(1.2f);
        const pw::Buff* b = a.buff(t, pw::BuffType::Slow);
        CHECK(b && b->time > 1.0f && b->time <= 2.0f);
        std::printf("slow: %.2f s left\n", b ? b->time : -1.f);
    }
    {  // poison: 12 урона в секунду 10 с
        Arena a(data, res);
        int s = a.shooter("poisonshooter");
        int t = a.dummy(80, 0);
        a.run(1.2f);
        a.world.mutable_unit(s)->attackable = false;  // больше не стреляет
        int before = a.lost(t);
        auto h = a.run(11.f);
        CHECK(h[t] >= 9 && h[t] <= 10 && a.lost(t) - before == 12 * h[t]);
        std::printf("poison: %d ticks, %d dmg\n", h[t], a.lost(t) - before);
    }
    {  // return: vampireflower лечится на 15 %% нанесённого
        Arena a(data, res);
        int s = a.shooter("vampireflower");
        pw::Unit* v = a.world.mutable_unit(s);
        v->heal_hp = 0;
        v->hp = v->max_hp / 2;
        int hp0 = v->hp, power = v->power;
        int t = a.dummy(30, 0);
        a.run(0.8f);
        CHECK(a.world.unit(s)->hp - hp0 == power * 15 / 100 && a.lost(t) == power);
        std::printf("return: +%d hp from %d dmg\n", a.world.unit(s)->hp - hp0, a.lost(t));
    }
    {  // line: луч sunshooter держится option*100 мс = 1.5 с, бьёт раз в 100 мс
        Arena a(data, res);
        int s = a.shooter("sunshooter");
        a.world.mutable_unit(s)->critical = 0;
        int t = a.dummy(80, 0);
        auto h = a.run(2.0f);
        CHECK(h[t] == 15 && a.lost(t) == 15 * a.world.unit(s)->power);
        std::printf("line: %d ticks\n", h[t]);
    }
    {  // stun: tomatocannon (сплэш со stun) оглушает на 2 с
        Arena a(data, res);
        int s = a.shooter("fruitpult");
        a.world.mutable_unit(s)->weapon = data.weapon(50);
        int t = a.dummy(100, 0);
        a.run(1.2f);
        const pw::Buff* b = a.buff(t, pw::BuffType::Stun);
        CHECK(b && b->time > 1.0f && b->time <= 2.0f);
        std::printf("stun: %.2f s left\n", b ? b->time : -1.f);
    }
    {  // jump: misticball перескакивает на незадетых в 200 px, option раз
        Arena a(data, res);
        int s = a.shooter("seedshooter");
        a.world.mutable_unit(s)->weapon = data.weapon(39);
        a.world.mutable_unit(s)->option = 3;
        int d1 = a.dummy(80, 0), d2 = a.dummy(80, 90), d3 = a.dummy(80, 180), d4 = a.dummy(80, 270);
        auto h = a.run(1.5f);
        CHECK(h[d1] == 1 && h[d2] == 1 && h[d3] == 1 && h[d4] == 0);
        std::printf("jump: %d %d %d %d\n", h[d1], h[d2], h[d3], h[d4]);
    }
}

// Убить юнита "без убийцы" (через отрицательное восстановление, Unit::HealFromTime).
static void doom(pw::World& w, int id) {
    pw::Unit* u = w.mutable_unit(id);
    u->heal_hp = u->base.heal_hp = -1000000;
    u->regen_t = 1.f;
}

static void command_scenarios(const pw::GameData& data, pw::ResourceLibrary& res) {
    // RTS-приказы растениям (свободный параметр порта).
    auto spawn = [](Arena& a, float dx, float dy) { return a.world.spawn("leafblower", pw::Side::Player, 1, a.cx + dx, a.cy + dy); };
    {  // Move группой: все приходят строем в разные точки, потом стоят (Stand), без святилища
        Arena a(data, res);
        std::vector<int> ids;
        for (int i = 0; i < 6; ++i) ids.push_back(spawn(a, -100 + (i % 3) * 30.f, (i / 3) * 30.f));
        CHECK(a.world.order_units(ids, pw::Cmd::Move, a.cx + 100, a.cy) == 6);
        a.run(12.f);
        std::set<std::pair<int, int>> cells;
        bool all_near = true, all_stand = true;
        for (int id : ids) {
            const pw::Unit* u = a.world.unit(id);
            all_near &= std::hypot(u->x - (a.cx + 100), u->y - a.cy) < 110.f;
            all_stand &= u->cmd == pw::Cmd::Stand;
            cells.insert({int(u->x / 16), int(u->y / 16)});
        }
        CHECK(all_near && all_stand && cells.size() == 6);
        std::printf("order move: 6 units arrived in formation (%zu distinct cells)\n", cells.size());
    }
    {  // Stand: растение стоит, а не идёт на вражеское святилище; Auto возвращает автономию
        Arena a(data, res);
        int id = spawn(a, 0, 0);
        a.world.order_units({id}, pw::Cmd::Stand, a.cx, a.cy);
        a.run(6.f);
        const pw::Unit* u = a.world.unit(id);
        CHECK(std::hypot(u->x - a.cx, u->y - a.cy) < 20.f);
        a.world.order_units({id}, pw::Cmd::Auto, 0, 0);
        a.run(4.f);
        u = a.world.unit(id);
        CHECK(std::hypot(u->x - a.cx, u->y - a.cy) > 40.f);
    }
    {  // Оборона точки: далёкая цель (за поводком) не заманивает, ближняя бьётся, потом возврат на место
        Arena a(data, res);
        int id = spawn(a, 0, 0);
        int far = a.dummy(320, 0);
        a.world.order_units({id}, pw::Cmd::Stand, a.cx, a.cy);
        a.run(6.f);
        CHECK(a.lost(far) == 0 && std::hypot(a.world.unit(id)->x - a.cx, a.world.unit(id)->y - a.cy) < 20.f);
        int near = a.dummy(60, 0);
        a.run(6.f);
        CHECK(a.lost(near) > 0 && std::hypot(a.world.unit(id)->x - a.cx, a.world.unit(id)->y - a.cy) < 40.f);
    }
    {  // Hold не преследует цель вне досягаемости; Focus идёт к дальней цели, мимо ближней
        Arena a(data, res);
        int id = spawn(a, 0, 0);
        int d = a.dummy(140, 0);
        a.world.order_units({id}, pw::Cmd::Hold, a.cx, a.cy);
        a.run(5.f);
        CHECK(a.lost(d) == 0 && std::hypot(a.world.unit(id)->x - a.cx, a.world.unit(id)->y - a.cy) < 5.f);
        int far = a.dummy(-160, 0);
        a.world.order_units({id}, pw::Cmd::Focus, 0, 0, far);
        a.run(8.f);
        CHECK(a.lost(far) > 0 && a.lost(d) == 0);
        std::printf("order hold/focus: hold idle, focus hit far dummy for %d\n", a.lost(far));
    }
    {  // AttackMove дерётся по пути, Move идёт мимо
        Arena a(data, res);
        int id = spawn(a, -60, 0);
        int d = a.dummy(0, 0);
        a.world.order_units({id}, pw::Cmd::AttackMove, a.cx + 200, a.cy);
        a.run(6.f);
        CHECK(a.lost(d) > 0);
        Arena b(data, res);
        int id2 = spawn(b, -60, 0);
        int d2 = b.dummy(0, 0);
        b.world.order_units({id2}, pw::Cmd::Move, b.cx + 200, b.cy);
        b.run(6.f);
        CHECK(b.lost(d2) == 0);
        std::printf("order attack-move: dummy -%d, move: -%d\n", a.lost(d), b.lost(d2));
    }
    {  // точка сбора
        Arena a(data, res);
        a.world.set_rally(a.cx, a.cy);
        CHECK(a.world.rally_set());
        a.world.clear_rally();
        CHECK(!a.world.rally_set());
    }
}

static void economy_scenarios(const pw::GameData& data) {
    if (!pw::tune::on()) return;
    pw::tune::set(false);
    pw::GameData orig;
    orig.load(data.root());
    pw::tune::set(true);
    // Цены порта ниже оригинала, но не нулевые.
    for (auto& [id, u] : data.units()) {
        const pw::UnitData* o = orig.unit(id);
        if (!o || o->cost == 0 || (u.type != "player" && u.type != "npc")) continue;
        CHECK(u.cost >= 1 && u.cost < o->cost);
    }
    CHECK(data.item(1)->cost == 100 && data.prices().unit_slot[0].price == 50 && data.shop_items().back().price() == 50);
    // Нет петли «купил листья на бирже — продал за золото»: любая продажа даёт меньше, чем стоят те же листья.
    for (auto& g : data.shop_gold()) {
        pw::Progress q;
        q.gold = 1000000;
        int leaves = g.price();  // сколько листьев отдаём
        int cost = q.leaf_price(leaves);
        CHECK(g.count < cost);
        std::printf("economy: sell %d leaf -> %d gold, buying them costs %d gold\n", leaves, g.count, cost);
    }
    // Покупка и продажа по кругу на любых размерах лотов не даёт прибыли.
    pw::Progress q;
    q.gold = 100000;
    q.leaf = 0;
    int g0 = q.gold;
    for (int i = 0; i < 40; ++i) {
        for (auto& lot : data.shop_leaf()) q.buy_shop(lot);
        for (auto& g : data.shop_gold()) q.buy_shop(g);
        CHECK(q.gold <= g0);  // золота никогда не больше, чем было
    }
    std::printf("economy: buy/sell loop ends with %d gold of %d, %d leaf left\n", q.gold, g0, q.leaf);
}

static void objective_scenarios(const pw::GameData& data, pw::ResourceLibrary& res) {
    if (!pw::tune::objectives()) return;  // PW_NO_OBJECTIVES / PW_NO_TUNING: цели порта выключены
    const float dt = 1.f / 30.f;
    auto holy_hp = [](const pw::World& w, pw::Side side) {
        for (auto& u : w.units())
            if (u.kind == pw::Kind::Holy && u.side == side) return u.hp;
        return -1;
    };
    {  // этапы 1..19 — как в оригинале; с 20-го цели по кругу
        pw::StageData sd;
        CHECK(data.load_stage("stage_019", sd) && sd.objective.type == pw::ObjType::Destroy);
        std::vector<pw::ObjType> got;
        for (int n = 20; n < 26; ++n) {
            char nm[16];
            std::snprintf(nm, sizeof nm, "stage_%03d", n);
            CHECK(data.load_stage(nm, sd));
            got.push_back(sd.objective.type);
        }
        using T = pw::ObjType;
        CHECK((got == std::vector<T>{T::Survive, T::Capture, T::Destroy, T::Escort, T::Boss, T::Capture}));
    }
    {  // Survive: победа по таймеру, святилище зверей неуязвимо
        Arena a(data, res, "stage_020");
        a.world.spawn("leafblower", pw::Side::Player, 30, 1072 - 130, 400);
        int hp0 = holy_hp(a.world, pw::Side::Enemy);
        a.run(20.f);
        CHECK(holy_hp(a.world, pw::Side::Enemy) == hp0 && a.world.result() == 0);
        for (float t = 0; t < 200.f && a.world.result() == 0; t += dt) a.world.step(dt);
        CHECK(a.world.result() == 1 && a.world.time() >= 180.f && a.world.time() < 182.f);
        std::printf("objective survive: won at %.1f s\n", a.world.time());
    }
    {  // Capture: владение большинством точек копит прогресс; без точек он не растёт
        Arena a(data, res, "stage_021");
        CHECK(a.world.cap_points().size() == 3 && a.world.stage().objective.type == pw::ObjType::Capture);
        a.run(10.f);
        CHECK(a.world.objective_progress() == 0.f);
        for (int i = 0; i < 2; ++i) {
            auto& p = a.world.cap_points()[i];
            int id = a.world.spawn("leafblower", pw::Side::Player, 5, p.x, p.y);
            a.world.mutable_unit(id)->movable = false;
        }
        a.run(5.f);
        CHECK(a.world.objective_progress() > 3.f && a.world.cap_points()[0].owner == 0 && a.world.cap_points()[2].owner == -1);
        for (float t = 0; t < 70.f && a.world.result() == 0; t += dt) a.world.step(dt);
        CHECK(a.world.result() == 1);
        std::printf("objective capture: won at %.1f s\n", a.world.time());
    }
    {  // Escort: караван доходит до флага сам; гибель каравана — поражение
        Arena a(data, res, "stage_023");
        CHECK(a.world.caravan_id() >= 0);
        const pw::Unit* c = a.world.unit(a.world.caravan_id());
        CHECK(c && c->caravan && c->state != pw::State::Dead);
        // С башнями на пути караван ждёт на подходе (до них нужно дойти и снести); без башен идёт сам до флага.
        int towers = 0;
        for (auto& u : a.world.units())
            if (u.kind == pw::Kind::Tower && u.side == pw::Side::Enemy) ++towers;
        CHECK(towers >= 2);
        for (float t = 0; t < 400.f && a.world.result() == 0; t += dt) a.world.step(dt);
        float stalled_x = a.world.unit(a.world.caravan_id()) ? a.world.unit(a.world.caravan_id())->x : -1;
        std::printf("objective escort: with towers result %d, caravan x %.0f\n", a.world.result(), stalled_x);
        Arena a2(data, res, "stage_023");
        for (auto& u : a2.world.units())
            if (u.kind == pw::Kind::Tower && u.side == pw::Side::Enemy) a2.world.mutable_unit(u.id)->removed = true;
        for (float t = 0; t < 400.f && a2.world.result() == 0; t += dt) a2.world.step(dt);
        CHECK(a2.world.result() == 1);
        std::printf("objective escort: arrived at %.1f s\n", a2.world.time());
        Arena b(data, res, "stage_023");
        pw::Unit* m = b.world.mutable_unit(b.world.caravan_id());
        m->hp = 1;
        b.world.spawn("babybear", pw::Side::Enemy, 20, m->x + 30, m->y);
        b.run(10.f);
        CHECK(b.world.result() == -1);
        // Звери рядом — караван стоит.
        Arena d(data, res, "stage_023");
        int foe = d.world.spawn("babybear", pw::Side::Enemy, 1, d.world.unit(d.world.caravan_id())->x + 120, d.world.unit(d.world.caravan_id())->y);
        d.world.mutable_unit(foe)->attackable = d.world.mutable_unit(foe)->movable = false;
        float x0 = d.world.unit(d.world.caravan_id())->x;
        d.run(3.f);
        CHECK(std::fabs(d.world.unit(d.world.caravan_id())->x - x0) < 40.f);
        // Приказы войскам караван не принимают.
        CHECK(d.world.order_units({d.world.caravan_id()}, pw::Cmd::Stand, 0, 0) == 0);
    }
    {  // Boss: победа после убийства босса count раз; святилище зверей неуязвимо
        Arena a(data, res, "stage_024");
        CHECK(a.world.stage().objective.type == pw::ObjType::Boss && a.world.stage().objective.count == 2);
        for (int k = 0; k < 2 && a.world.result() == 0; ++k) {
            int id = -1;  // труп прошлого босса убирается не сразу
            for (float t = 0; t < 15.f && id < 0; t += dt) {
                id = a.world.regen_boss();
                if (id < 0) a.world.step(dt);
            }
            CHECK(id >= 0);
            pw::Unit* b = a.world.mutable_unit(id);
            if (!b) break;
            b->hp = 1;
            a.world.spawn("leafblower", pw::Side::Player, 40, b->x - 60, b->y);
            for (float t = 0; t < 30.f && a.world.boss_kills() < k + 1; t += dt) a.world.step(dt);
            CHECK(a.world.boss_kills() == k + 1);
            if (k == 0) CHECK(a.world.result() == 0);
        }
        a.world.step(dt);
        CHECK(a.world.result() == 1);
    }
}

static void role_scenarios(const pw::GameData& data, pw::ResourceLibrary& res) {
    if (!pw::tune::roles()) return;  // PW_NO_ROLES / PW_NO_TUNING: звери как в оригинале
    const float dt = 1.f / 30.f;
    {  // ярость тяжёлых: при HP < 35 % быстрее и чаще бьют, один раз
        Arena a(data, res);
        int id = a.world.spawn("lion", pw::Side::Enemy, 1, a.cx, a.cy);
        pw::Unit* u = a.world.mutable_unit(id);
        u->movable = false;
        CHECK(u->role & 4);
        float speed0 = u->speed, delay0 = u->delay;
        a.run(1.f);
        CHECK(!a.world.unit(id)->enraged);
        a.world.mutable_unit(id)->hp = a.world.unit(id)->max_hp * 30 / 100;
        a.run(0.5f);
        u = a.world.mutable_unit(id);
        CHECK(u->enraged && u->speed > speed0 * 1.2f && u->delay < delay0 * 0.8f);
        std::printf("role rage: speed %.0f -> %.0f, delay %.2f -> %.2f\n", speed0, u->speed, delay0, u->delay);
    }
    {  // стая: +12 % атаки за сородича рядом
        Arena a(data, res);
        int ids[3];
        for (int i = 0; i < 3; ++i) {
            ids[i] = a.world.spawn("dog", pw::Side::Enemy, 1, a.cx + i * 40, a.cy);
            a.world.mutable_unit(ids[i])->movable = false;
        }
        a.run(1.f);
        const pw::Unit* u = a.world.unit(ids[1]);
        CHECK(u->power == u->base.power + u->base.power * 24 / 100);  // двое сородичей рядом: +24 %
        int alone = a.world.spawn("dog", pw::Side::Enemy, 1, a.cx + 600, a.cy);
        a.world.mutable_unit(alone)->movable = false;
        a.run(1.f);
        CHECK(a.world.unit(alone)->power == a.world.unit(alone)->base.power);
    }
    {  // фланг: быстрый зверь выбирает слабого и стрелка, а не ближайшего
        Arena a(data, res);
        int cat = a.world.spawn("cat", pw::Side::Enemy, 1, a.cx, a.cy);
        a.world.mutable_unit(cat)->movable = false;
        int tank = a.world.spawn("treeprotector", pw::Side::Player, 1, a.cx + 80, a.cy);
        int weak = a.world.spawn("treeprotector", pw::Side::Player, 1, a.cx - 120, a.cy);
        for (int id : {tank, weak}) a.world.mutable_unit(id)->movable = a.world.mutable_unit(id)->attackable = false;
        a.world.mutable_unit(weak)->hp = a.world.unit(weak)->max_hp / 5;
        a.run(1.f);
        CHECK(a.world.unit(cat)->target == weak);
    }
    {  // кайт: стрелок отходит от подошедшего вплотную, пока перезаряжается
        Arena a(data, res);
        int eagle = a.world.spawn("eagle", pw::Side::Enemy, 1, a.cx, a.cy);
        int mob = a.world.spawn("treeprotector", pw::Side::Player, 1, a.cx + 40, a.cy);
        a.world.mutable_unit(mob)->movable = false;
        a.world.mutable_unit(mob)->hp = a.world.mutable_unit(mob)->max_hp = 100000;
        a.world.mutable_unit(eagle)->attack_cd = 1.2f;
        float d0 = std::hypot(a.world.unit(eagle)->x - a.world.unit(mob)->x, a.world.unit(eagle)->y - a.world.unit(mob)->y);
        a.run(1.f);
        float d1 = std::hypot(a.world.unit(eagle)->x - a.world.unit(mob)->x, a.world.unit(eagle)->y - a.world.unit(mob)->y);
        CHECK(d1 > d0 + 25.f);
        std::printf("role kite: gap %.0f -> %.0f\n", d0, d1);
    }
    {  // герой у святилища зверей: звери вдалеке стягиваются к нему
        Arena a(data, res);
        const pw::Unit* eh = nullptr;
        for (auto& u : a.world.units())
            if (u.kind == pw::Kind::Holy && u.side == pw::Side::Enemy) eh = &u;
        CHECK(eh);
        if (eh) {
            pw::Unit* h = a.world.mutable_unit(a.world.hero_id());
            h->x = eh->x - 150.f, h->y = eh->y;
            int bear = a.world.spawn("bear", pw::Side::Enemy, 1, eh->x - 150.f, eh->y + 900.f);
            a.world.mutable_unit(bear)->movable = false;
            a.run(1.f);
            CHECK(a.world.unit(bear)->target == a.world.hero_id());
        }
    }
    {  // большие карты: часть волны идёт на святилище через площадку, часть напрямик
        Arena a(data, res, "stage_020");
        int via = 0, direct = 0;
        for (int i = 0; i < 60; ++i) {
            int id = a.world.spawn("babybear", pw::Side::Enemy, 1, a.cx, a.cy);
            (a.world.unit(id)->waypoint >= 0 ? via : direct)++;
        }
        CHECK(via > 20 && direct > 5);
        std::printf("role waypoints: %d via spots, %d direct\n", via, direct);
    }
    (void)dt;
}

static const pw::Unit* holy_of(const pw::World& w, pw::Side side) {
    for (auto& u : w.units())
        if (u.kind == pw::Kind::Holy && u.side == side) return &u;
    return nullptr;
}

static void boss_scenarios(const pw::GameData& data, pw::ResourceLibrary& res) {
    const float dt = 1.f / 30.f;
    {  // появление: ObjectManager::Initialize — таймер 20000 мс; уровень = start_level стадии
        pw::World w(data, res);
        pw::StageSetup s;
        s.stage = "stage_002";
        w.start(s);
        float at = -1;
        while (w.time() < 25.f && at < 0) {
            w.step(dt);
            if (w.unit(w.boss_id())) at = w.time();
        }
        const pw::Unit* b = w.unit(w.boss_id());
        CHECK(at > 19.9f && at < 20.1f && b && b->name == "bigbear" && b->level == w.stage().start_level);
        CHECK(std::fabs(w.boss_respawn() - (b ? b->level : 0) * 2.f - 10.f) < 0.01f);
        std::printf("boss: %s lvl %d at %.2f s\n", b ? b->name.c_str() : "-", b ? b->level : 0, at);
    }
    {  // идёт лечиться при HP < 50 %, у святилища +25 HP раз в 1.5 с, при HP > 80 % — снова в бой
        Arena a(data, res, "stage_002");
        int id = a.world.regen_boss();
        CHECK(id >= 0 && a.world.regen_boss() == -1);  // второй не появляется
        pw::Unit* b = a.world.mutable_unit(id);
        b->x = a.cx, b->y = a.cy;
        b->hp = b->max_hp * 4 / 10;
        b->heal_hp = 0;
        a.world.step(dt);
        CHECK(a.world.unit(id)->boss_ai == pw::BossAi::HealMove);
        float reached = -1, healed = -1;
        int hp0 = 0;
        for (float t = 0; t < 120.f && healed < 0; t += dt) {
            a.world.step(dt);
            const pw::Unit* u = a.world.unit(id);
            if (reached < 0 && u->boss_ai == pw::BossAi::Heal) reached = t, hp0 = u->hp;
            if (reached >= 0 && u->boss_ai == pw::BossAi::Normal) healed = t;
        }
        const pw::Unit* u = a.world.unit(id);
        const pw::Unit* holy = holy_of(a.world, pw::Side::Enemy);
        CHECK(reached > 0 && healed > reached);
        CHECK(u->hp > u->max_hp * 8 / 10 && u->hp <= u->max_hp * 8 / 10 + 25);
        // Нужное число импульсов по 25 HP, каждые 1.5 с.
        int pulses = (u->hp - hp0 + 24) / 25;
        CHECK(healed - reached > (pulses - 1) * 1.5f - 0.1f && healed - reached < pulses * 1.5f + 0.1f);
        CHECK(std::hypot(u->x - holy->x, u->y - holy->y) <= 80.f + holy->size * 0.5f);
        std::printf("boss heal: reached %.1f s, %d -> %d HP in %.1f s\n", reached, hp0, u->hp, healed - reached);
    }
    {  // отступление: недавний урон > 15 % макс. HP, если святилищу лучше; 2 с к святилищу, потом в бой
        Arena a(data, res, "stage_002");
        int id = a.world.regen_boss();
        pw::Unit* b = a.world.mutable_unit(id);
        b->x = a.cx, b->y = a.cy;
        b->hp = b->max_hp * 9 / 10;
        b->boss_damage = b->max_hp * 0.2f;
        a.world.step(dt);
        CHECK(a.world.unit(id)->boss_ai == pw::BossAi::BackMove && a.world.unit(id)->boss_damage == 0);
        float back = 0;
        while (a.world.unit(id)->boss_ai == pw::BossAi::BackMove && back < 5.f) a.world.step(dt), back += dt;
        CHECK(back > 1.9f && back < 2.1f);
        std::printf("boss back: %.2f s\n", back);
    }
    {  // опыт босса: гибель нашего юнита в 300 px — опыт юнита (normal x1); рост уровня с полным HP
        Arena a(data, res, "stage_002");
        int id = a.world.regen_boss();
        pw::Unit* b = a.world.mutable_unit(id);
        b->x = a.cx, b->y = a.cy;
        b->attackable = b->movable = false;
        int lvl = b->level;
        int n = a.world.spawn("leafmuscle", pw::Side::Player, 1, a.cx + 100, a.cy);
        int exp = data.unit("leafmuscle")->exp;
        a.world.mutable_unit(n)->attackable = false;
        doom(a.world, n);
        a.world.step(dt);
        CHECK(!a.world.unit(n) || a.world.unit(n)->state == pw::State::Dead);
        // уровни, которые даёт опыт юнита (normal — x1)
        int left = exp, expect = lvl;
        while (left >= 49 * (2 * expect + 3)) left -= 49 * (2 * expect + 3), ++expect;
        CHECK(a.world.unit(id)->level == expect && a.world.unit(id)->hp == a.world.unit(id)->max_hp);
        std::printf("boss exp: +%d -> lvl %d -> %d\n", exp, lvl, a.world.unit(id)->level);
    }
    {  // скилл босса: bigbear (stone, дальность 180) — первый через 60 с, потом раз в 20 с;
       // уровень 1 <= lv3 -> третий уровень скилла: 60 + 2 * 20 = 100 урона
        Arena a(data, res, "stage_002");
        int id = a.world.regen_boss();
        pw::Unit* b = a.world.mutable_unit(id);
        b->x = a.cx, b->y = a.cy;
        b->movable = false;
        CHECK(std::fabs(a.world.boss_skill_cd() - 60.f) < 0.01f);
        int t = a.world.spawn("leafblower", pw::Side::Player, 1, a.cx + 150, a.cy);
        pw::Unit* tu = a.world.mutable_unit(t);
        tu->attackable = tu->movable = false;
        tu->hp = tu->max_hp = tu->base.max_hp = 100000;
        tu->armor = tu->base.armor = 0;
        std::vector<std::pair<float, int>> hits;
        for (float x = 0; x < 85.f; x += dt) {
            a.world.step(dt);
            for (auto& e : a.world.take_events())
                if (e.type == pw::Event::Hit && e.unit == t) hits.push_back({x, e.value});
        }
        CHECK(hits.size() == 2 && hits[0].second == 100 && hits[0].first > 60.f && hits[0].first < 62.5f &&
              hits[1].first - hits[0].first > 19.5f && hits[1].first - hits[0].first < 22.5f);
        std::printf("boss skill: %zu hits", hits.size());
        for (auto& [x, v] : hits) std::printf(" %d@%.1fs", v, x);
        std::printf("\n");
    }
    {  // наёмник: один на бой, уровень героя; догоняет героя; гибнет вместе с ним
        Arena a(data, res);
        pw::Unit* h = a.world.mutable_unit(a.world.hero_id());
        int m = a.world.summon_mercenary("leaftanker");
        CHECK(m >= 0 && a.world.summon_mercenary("treestun") == -1);
        CHECK(a.world.unit(m)->level == h->level && a.world.unit(m)->kind == pw::Kind::Mercenary);
        a.world.order_move(a.cx, a.cy);
        for (float t = 0; t < 30.f; t += dt) a.world.step(dt);
        h = a.world.mutable_unit(a.world.hero_id());
        const pw::Unit* mu = a.world.unit(m);
        float gap = std::hypot(mu->x - h->x, mu->y - h->y);
        CHECK(std::hypot(h->x - a.cx, h->y - a.cy) < 8.f && gap <= 65.f + h->size * 0.5f);
        doom(a.world, a.world.hero_id());
        a.world.step(dt);
        a.world.step(dt);
        CHECK(!a.world.unit(m) || a.world.unit(m)->state == pw::State::Dead);
        std::printf("mercenary: gap %.0f px, dies with hero\n", gap);
    }
    {  // занятость клеток (Unit::SetDetailMap): толпа к одной цели не пересекается; стоящего обходят
        Arena a(data, res);
        auto& w = a.world;
        int target = a.dummy(0, 0);
        std::vector<int> ids;
        for (int i = 0; i < 8; ++i) ids.push_back(w.spawn("babybear", pw::Side::Player, 1, a.cx - 150, a.cy + (i % 2) * 4));
        for (float t = 0; t < 8.f; t += dt) w.step(dt);
        float min_gap = 1e9f, max_d = 0;
        for (size_t i = 0; i < ids.size(); ++i) {
            const pw::Unit* u = w.unit(ids[i]);
            max_d = std::max(max_d, std::hypot(u->x - a.cx, u->y - a.cy));
            CHECK(u->anchored && w.grid().occupant(u->cell_x, u->cell_y) == u->id);
            for (size_t j = i + 1; j < ids.size(); ++j) {
                const pw::Unit* v = w.unit(ids[j]);
                min_gap = std::min(min_gap, std::max(std::abs(u->x - v->x), std::abs(u->y - v->y)));
            }
        }
        CHECK(min_gap >= 31.f && max_d < 110.f);  // не ближе клетки 32 px, все дошли к цели
        (void)target;
        std::printf("occupancy: 8 units, min gap %.0f px, farthest %.0f px from target\n", min_gap, max_d);
    }
    {  // предметы в бою (Inventory::UseItem): зелья, перезарядка, эликсиры, наёмник, возрождение, пушка
        Arena a(data, res);
        auto& w = a.world;
        auto item = [&](int id) { return *data.item(id); };
        pw::Unit* h = w.mutable_unit(w.hero_id());
        h->hp = 10;
        h->mp = 0;
        CHECK(w.use_item(item(1), 0) == "no_item");
        CHECK(w.use_item(item(1), 1) == "" && h->hp == std::min(h->max_hp, 160) && w.item_cooldown(1) == 3.f);
        CHECK(w.use_item(item(1), 1) == "inventory_time");
        CHECK(w.use_item(item(10), 1) == "" && h->mp == std::min(h->max_mp, 150));
        for (float t = 0; t < 3.1f; t += dt) w.step(dt);
        CHECK(w.item_cooldown(1) == 0 && w.use_item(item(1), 1) == "");
        // Эликсиры не складываются; бафф скорости +50 % держится, пока идёт таймер.
        float speed = w.unit(w.hero_id())->speed;
        CHECK(w.use_item(item(13), 1) == "" && w.use_item(item(12), 1) == "already_use_potion");
        w.step(dt);
        CHECK(std::abs(w.unit(w.hero_id())->speed - speed * 1.5f) < 0.5f && w.item_timers().speed_up > 29.f);
        CHECK(w.use_item(item(19), 1) == "" && w.use_item(item(17), 1) == "no_npc" && w.use_item(item(20), 1) == "no_npc");
        // Наёмник — один на бой.
        CHECK(w.use_item(item(8), 1) == "" && w.unit(w.mercenary_id()) && w.use_item(item(9), 1) == "already_use_mercenary");
        // Пушка перед героем: свободное место — ставится, повторно туда же — нет места.
        size_t towers = 0;
        for (auto& u : w.units()) towers += u.kind == pw::Kind::Tower && u.side == pw::Side::Player;
        h = w.mutable_unit(w.hero_id());
        h->x = a.cx, h->y = a.cy, h->dir = 0;
        CHECK(w.use_item(item(18), 1) == "" && w.use_item(item(18), 1) == "inventory_time");
        size_t towers2 = 0;
        for (auto& u : w.units()) towers2 += u.kind == pw::Kind::Tower && u.side == pw::Side::Player && u.name == "mushroom_tower";
        CHECK(towers2 == 1);
        CHECK(w.use_item(item(16), 1) == "");
        // Мёртвому герою помогает только свиток возрождения; эликсиры сгорают.
        doom(w, w.hero_id());
        w.step(dt);
        w.step(dt);
        CHECK(w.use_item(item(2), 1) == "error_use_item" && w.item_timers().speed_up == 0);
        CHECK(w.use_item(item(3), 1) == "");
        w.step(dt);
        CHECK(w.unit(w.hero_id())->state != pw::State::Dead && w.use_item(item(3), 1) == "error_use_item");
        std::printf("items: potions, elixirs, mercenary, cannon, regen ok (towers %zu)\n", towers);
    }
}

// Герой арены: без крита и регенерации, ставится в точку, полное MP.
static pw::Unit* ready_hero(Arena& a, float x, float y) {
    pw::Unit* h = a.world.mutable_unit(a.world.hero_id());
    h->x = x, h->y = y;
    h->base.critical = 0;
    h->base.heal_hp = h->base.heal_mp = 0;
    h->mp = h->max_mp;
    return h;
}

static void skill_scenarios(const pw::GameData& data, pw::ResourceLibrary& res) {
    const float dt = 1.f / 60.f;
    {  // данные: hero_skill_list и значения по уровню
        auto ids = data.hero_skills(1);
        CHECK(ids.size() == 4 && ids[0] == 1 && ids[2] == 1003);
        const pw::SkillData* k = data.skill(1);
        CHECK(k && k->active && k->v1(1) == 70 && k->v1(3) == 120 && k->range == 180 && k->delay == 4);
        CHECK(data.skill(1003) && !data.skill(1003)->active && data.skill(1003)->attr == pw::Attr::HpSec);
        CHECK(data.boss_skill(205) == 2000);
    }
    {  // прокачка: 1 очко на старте, уровень скилла не выше 3 и не раньше lvN героя
        Arena a(data, res);
        CHECK(a.world.skill_points() == 1);
        CHECK(a.world.can_learn(0) && !a.world.can_learn(3));  // Tree Meteor: lv1 = 5
        CHECK(a.world.learn_skill(0) && a.world.skill_slots()[0].level == 1 && a.world.skill_points() == 0);
        CHECK(!a.world.learn_skill(0) && !a.world.train_hero(true));
    }
    {  // Mistic Shot по цели в 100 px: подготовка 150 мс + анимация attack, урон 70, MP -30, перезарядка 4 с
        Arena a(data, res);
        a.world.learn_skill(0);
        pw::Unit* h = ready_hero(a, a.cx, a.cy);
        int d = a.dummy(100, 0);
        int mp0 = h->mp;
        CHECK(a.world.skill_ready(0) && a.world.skill_needs_target(0));
        CHECK(a.world.use_skill(0, d, 0, 0));
        float t = 0, hit_at = -1;
        int dmg = 0;
        for (; t < 3.f && hit_at < 0; t += dt) {
            a.world.step(dt);
            for (auto& e : a.world.take_events())
                if (e.type == pw::Event::Hit && e.unit == d && hit_at < 0) hit_at = t, dmg = e.value;
        }
        h = a.world.mutable_unit(a.world.hero_id());
        float cast = 0.15f + res.animation_length("leafy", "attack");
        CHECK(dmg == 70 && h->mp == mp0 - 30 && a.world.skill_slots()[0].cd > 3.f);
        CHECK(hit_at > cast && hit_at < cast + 0.5f);  // + полёт снаряда 100 px со скоростью 400
        std::printf("mistic shot: %d dmg at %.2f s (cast %.2f), mp %d -> %d\n", dmg, hit_at, cast, mp0, h->mp);
    }
    {  // подход: цель в 400 px — герой идёт, пока до цели не станет <= 180
        Arena a(data, res);
        a.world.learn_skill(0);
        ready_hero(a, a.cx - 200, a.cy);
        int d = a.dummy(200, 0);
        a.world.use_skill(0, d, 0, 0);
        float cast_x = -1;
        for (float t = 0; t < 8.f && cast_x < 0; t += dt) {
            a.world.step(dt);
            for (auto& e : a.world.take_events())
                if (e.type == pw::Event::Effect && e.name == "skill") cast_x = a.world.unit(a.world.hero_id())->x;
        }
        float gap = a.cx + 200 - cast_x;
        CHECK(cast_x > 0 && gap <= 180.f && gap > 170.f);
        std::printf("skill approach: cast from %.0f px\n", gap);
    }
    {  // Ground Wave (round, stun): с места героя, радиус = полразмера + 100; ближний задет и оглушён, дальний нет
        Arena a(data, res, "stage_001", 5);
        pw::Unit* h = ready_hero(a, a.cx, a.cy);
        h->level = 4;  // lv1 Ground Wave = 1, но проверяем и порог
        int slot = 2;
        CHECK(a.world.skill_slots()[slot].skill && a.world.skill_slots()[slot].skill->id == 3);
        CHECK(a.world.learn_skill(slot) && !a.world.skill_needs_target(slot));
        int near_d = a.dummy(80, 0), far_d = a.dummy(0, 160);
        a.world.use_skill(slot, -1, 0, 0);
        std::map<int, int> hits;  // только удары скилла (60 урона), без обычных атак героя
        for (float t = 0; t < 1.5f; t += dt) {
            a.world.step(dt);
            for (auto& e : a.world.take_events())
                if (e.type == pw::Event::Hit && e.value == 60) ++hits[e.unit];
        }
        CHECK(hits[near_d] == 1 && hits[far_d] == 0 && a.buff(near_d, pw::BuffType::Stun));
        std::printf("ground wave: near %d far %d\n", hits[near_d], hits[far_d]);
    }
    {  // Berserker (бафф 0x12): атака x2, броня /2 на value_2 = 10 с
        Arena a(data, res, "stage_001", 5);
        pw::Unit* h = ready_hero(a, a.cx, a.cy);
        h->level = 5;
        a.world.mutable_unit(a.world.hero_id())->mp = 1000;
        // Очки: 1 есть, ещё 3 — как будто за уровни; ячейка 3 — Berserker (lv1 = 5)
        CHECK(a.world.skill_slots()[3].skill->id == 13 && a.world.learn_skill(3));
        h = a.world.mutable_unit(a.world.hero_id());
        h->max_mp = h->base.max_mp = h->mp = 1000;
        int p0 = h->power, a0 = h->armor;
        CHECK(a.world.use_skill(3, -1, 0, 0));
        a.run(1.f);
        h = a.world.mutable_unit(a.world.hero_id());
        CHECK(h->power == p0 * 2 && h->armor == a0 / 2);
        a.run(10.f);
        h = a.world.mutable_unit(a.world.hero_id());
        CHECK(h->power == p0 && h->armor == a0);
        std::printf("berserker: power %d -> x2, armor %d -> /2, 10 s\n", p0, a0);
    }
    {  // пассивка Naiad Blessing (hp_sec 3): изученная — +3 HP/с герою, пока он жив
        Arena a(data, res);
        pw::Unit* h = ready_hero(a, a.cx, a.cy);
        CHECK(!a.world.can_learn(2));  // lv1 = 2
        h->level = 2;
        a.world.step(dt);
        int heal0 = a.world.unit(a.world.hero_id())->heal_hp;
        CHECK(a.world.learn_skill(2));
        a.world.step(dt);
        a.world.step(dt);
        CHECK(a.world.unit(a.world.hero_id())->heal_hp == heal0 + 3);
        std::printf("naiad blessing: heal_hp %d -> %d\n", heal0, a.world.unit(a.world.hero_id())->heal_hp);
    }
    {  // Anger Overload (бафф 0x14): удар по герою — 6 молний по кругу 100 px, не чаще раза в 0.5 с
        Arena a(data, res, "stage_001", 10);
        ready_hero(a, a.cx, a.cy);
        CHECK(a.world.skill_slots()[0].skill->id == 3024 && a.world.learn_skill(0));
        CHECK(a.world.use_skill(0, -1, 0, 0));
        a.run(1.f);
        int d = a.dummy(60, 0);  // на пути первой молнии (100, 0)
        pw::Unit* foe = a.world.mutable_unit(a.dummy(0, -40));
        foe->attackable = true;  // бьёт героя
        foe->base.power = foe->power = 30;
        auto hits = a.run(2.f);
        CHECK(hits[d] >= 2 && hits[d] <= 5);
        std::printf("anger overload: %d bolts hit the dummy in 2 s\n", hits[d]);
    }
}

// --- 2D-анимации .wa2 и списки ресурсов ---
static void ani_scenarios(const std::string& root, const pw::GameData& data) {
    int files = 0, movies = 0;
    for (auto& e : std::filesystem::recursive_directory_iterator(root))
        if (e.path().extension() == ".wa2") {
            pw::Ani a;
            std::string err;
            bool ok = pw::load_wa2(e.path().string(), a, err);
            if (!ok) std::printf("  %s\n", err.c_str());
            CHECK(ok);
            ++files;
            movies += int(a.movies.size());
        }
    CHECK(files == 43);

    pw::AniLibrary lib;
    CHECK(lib.load(root));
    int broken = 0;
    for (auto& [name, d] : lib.players())
        for (auto& part : d.parts) {
            auto a = lib.ani(part.ani);
            if (!a || !a->movie(part.movie)) {
                std::printf("  movieplayer %s: нет %s/%s\n", name.c_str(), part.ani.c_str(), part.movie.c_str());
                ++broken;
            }
        }
    CHECK(broken == 0);
    // effect_list: movie — movieplayer, effect — узел effect_list ресурсов.
    // В данных оригинала нет effect_shield и effect_flame2 (ResourceManager::CreateMoviePlayer: "Can't find").
    std::vector<std::string> missing;
    for (auto& [id, e] : data.effects()) {
        if (e.type == "movie" && !lib.player(e.resource)) missing.push_back(e.resource);
        if (e.type == "effect") CHECK(lib.effect(e.resource));
    }
    CHECK(missing == std::vector<std::string>({"effect_shield", "effect_flame2"}));
    // Снаряды: 2d_bullet и т.п. — movieplayer по resource оружия, effect_bullet и line — эффект по имени.
    for (auto& [id, w] : data.weapons())
        if (w.resource.rfind("bullet_", 0) == 0) CHECK(lib.player(w.resource));

    CHECK(lib.player_length("effect_blast") == 28);  // 14 кадров × 2
    auto fx = lib.ani("effect_ani");
    const pw::AniMovie* lv = fx ? fx->movie("levelup") : nullptr;
    CHECK(lv && lv->fps == 30 && lv->width == 480 && lv->height == 320);
    if (lv) {
        std::vector<pw::MovieSprite> out;
        pw::sample_movie(*lv, 0, out);
        CHECK(out.size() == 1 && out[0].y == 5.f && out[0].sy == 0.f && out[0].alpha == 0.f);
        out.clear();
        pw::sample_movie(*lv, 8, out);  // второй ключ с 4-го кадра: y = -15, alpha 1 -> 0
        CHECK(out.size() == 1 && out[0].y == -15.f && out[0].alpha == 1.f);
    }
    if (auto* b = fx ? fx->movie("berserker") : nullptr) {
        std::vector<pw::MovieSprite> out;
        pw::sample_movie(*b, 2, out);  // слои 1 и 3 (второй стартует с 3-го кадра), третий — первым
        CHECK(out.size() == 2 && out[0].rot > 0.f && out[1].sx < 1.f);
    }
    // UI-раскладки: все из ui_list читаются, ролики кнопок и картинок есть в ani раскладки.
    // В APK нет ending.xml, на который ссылается ending_ui (ending_resourcelist.xml).
    int layouts = 0, items = 0, no_movie = 0;
    std::vector<std::string> no_file;
    for (auto& [name, d] : lib.uis()) {
        auto l = lib.ui_layout(name);
        if (!l) no_file.push_back(name);
        if (!l) continue;
        ++layouts;
        auto a = lib.ani(d.ani);
        CHECK(a != nullptr);
        for (auto& it : l->items) {
            ++items;
            for (auto* m : {&it.idle, &it.selected, &it.movie})
                if (!m->empty() && a && !a->movie(*m)) {
                    std::printf("  ui %s/%s: нет ролика %s в %s\n", name.c_str(), it.name.c_str(), m->c_str(), d.ani.c_str());
                    ++no_movie;
                }
        }
        for (size_t i = 1; i < l->items.size(); ++i) CHECK(l->items[i - 1].depth >= l->items[i].depth);
    }
    CHECK(no_movie == 0);
    std::sort(no_file.begin(), no_file.end());
    CHECK(no_file == std::vector<std::string>({"ending_ui"}));
    if (auto l = lib.ui_layout("ingame_bottom_ui")) {
        const pw::UiItem* hold = nullptr;
        for (auto& it : l->items)
            if (it.name == "hold") hold = &it;
        CHECK(hold && hold->kind == pw::UiItem::Button && hold->x == 135 && hold->y == 214 && hold->area[2] == 49 &&
              hold->idle == "btn_hold" && hold->depth == -3);
    }
    for (const char* fn : {"default_font", "small_font"}) {
        auto f = lib.font(fn);
        CHECK(f && f->glyphs.size() == 95 && f->height > 0);
    }
    if (auto f = lib.font("default_font")) CHECK(f->height == 13 && f->glyphs[0][2] == 4 && f->glyphs[10][1] == 15);
    std::printf("wa2: %d files, %d movies, %zu movieplayers; ui: %d layouts, %d items\n", files, movies,
                lib.players().size(), layouts, items);
}

// --- Прогресс игрока: формулы итогов боя, открытие стадий, сохранение ---
static void progress_scenarios(const pw::GameData& data) {
    // PlayManager::GetStageReward: int(√s·180), затем ×1.2 / ×1.5.
    CHECK(pw::Progress::stage_gold(1, 0) == 180);
    CHECK(pw::Progress::stage_gold(4, 0) == 360 && pw::Progress::stage_gold(4, 1) == 432 &&
          pw::Progress::stage_gold(4, 2) == 540);
    // ClearUI::Initialize: 1 200 000 / (с + 40) + 300·боссы − 200·смерти.
    CHECK(pw::Progress::stage_score(260, 1, 0) == 4300);
    CHECK(pw::Progress::stage_score(5000, 0, 3) == 0);

    pw::StageData sd;
    CHECK(data.load_stage("stage_005", sd) && sd.missions.size() == 3);
    const pw::Mission& m = sd.missions[0];  // grade1 2800, grade2 3800
    pw::Progress p;
    CHECK(p.stage_open(1, 0) && !p.stage_open(1, 1) && !p.stage_open(2, 0));
    std::mt19937 rng(7);
    // Поражение: награда стадии × уровень героя / 100 + 10 за босса; стадия не открывается.
    auto lose = p.settle(5, 0, m, false, 300, 40, 1, 2, 10, rng);
    CHECK(lose.gold == pw::Progress::stage_gold(5, 0) * 10 / 100 + 10 && p.gold == lose.gold);
    CHECK(!p.stage_open(6, 0) && p.record(5).best[0] == 0);
    // Первая победа: награда миссии, 2 звезды (3000 > grade1), открыты hard и стадия 6.
    int gold0 = p.gold;
    auto win = p.settle(5, 0, m, true, 360, 50, 0, 0, 10, rng);
    CHECK(win.first_clear && win.reward_given && win.score == 3000 && win.stars == 2);
    CHECK(win.reward_count >= 1);
    CHECK(p.record(5).grade[0] == 2 && p.stage_open(5, 1) && !p.stage_open(5, 2) && p.stage_open(6, 0));
    CHECK(p.stage == 6 && p.difficulty == 0);
    CHECK(p.gold - gold0 == win.gold + (win.reward_type == "gold" ? win.reward_count : 0));
    // Повтор с худшим счётом: награда есть всегда (порт), но без дорогих leaf/sp; звёзды и рекорд не падают.
    auto again = p.settle(5, 0, m, true, 600, 0, 0, 1, 10, rng);
    CHECK(!again.first_clear && again.reward_given && again.reward_count >= 1 && again.stars == 1 && p.record(5).grade[0] == 2);
    std::map<std::string, int> seen_repeat;
    for (int i = 0; i < 300; ++i) {
        pw::Progress q;
        q.settle(5, 0, m, true, 360, 0, 0, 0, 1, rng);
        auto rep = q.settle(5, 0, m, true, 360, 0, 0, 0, 1, rng);
        CHECK(rep.reward_given && rep.reward_count >= 1);
        if (!pw::tune::full_repeat()) CHECK(rep.reward_type != "leaf" && rep.reward_type != "sp");  // PW_NO_TUNING: оригинал порта
        else seen_repeat[rep.reward_type]++;
    }
    // Порт: повтор даёт и листья, и очки (раньше только предметы и золото).
    if (pw::tune::full_repeat()) CHECK(seen_repeat["leaf"] > 0 && seen_repeat["sp"] > 0);
    // Победа на hard открывает hell.
    p.settle(5, 1, sd.missions[1], true, 200, 0, 1, 0, 10, rng);
    CHECK(p.stage_open(5, 2) && p.clears(1) == 1 && p.normal_clears() == 1);
    // Распределение награды по весам rand: sp 1, item 2+2+3+1+1, leaf 2 — всего 12.
    std::map<std::string, int> picks;
    for (int i = 0; i < 1200; ++i) {
        pw::Progress q;
        picks[q.settle(5, 0, m, true, 360, 0, 0, 0, 1, rng).reward_type]++;
    }
    CHECK(picks["sp"] > 50 && picks["sp"] < 150 && picks["leaf"] > 130 && picks["leaf"] < 270 && picks["item"] > 800);

    // Сохранение туда-обратно.
    p.add_item(3, 4);
    p.hero_stats[1] = {1, 2, 3, 4, 5};
    std::string path = (std::filesystem::temp_directory_path() / "pw_progress_test.xml").string();
    CHECK(p.save(path));
    pw::Progress r;
    CHECK(r.load(path));
    CHECK(r.gold == p.gold && r.leaf == p.leaf && r.sp == p.sp && r.stage == 6 && r.item_count(3) == p.item_count(3) && p.item_count(3) >= 4);
    CHECK(r.hero_stats == p.hero_stats && r.record(5).best == p.record(5).best && r.record(5).grade == p.record(5).grade);
    CHECK(r.stage_open(6, 0) && r.stage_open(5, 2) && !r.stage_open(7, 0));
    std::filesystem::remove(path);

    // Подготовка к бою (SettingScene): герои, характеристики, отряд, PLANT POINTS.
    {
        pw::Progress q;
        CHECK(data.prices().unit_slot.size() == 3 && data.prices().unit_slot[0].price == 100 &&
              data.prices().once_standby[2].price == 2500 && data.prices().all_standby[0].leaf);
        CHECK(q.hero_unlocked(1) && !q.hero_unlocked(2) && q.select_hero(2) == "error_condition");
        CHECK(q.unlock_hero(data, 2) == "no_gold");  // quickleafy: 5000 gold, без условий
        q.gold = 6000;
        CHECK(q.unlock_hero(data, 2) == "" && q.gold == 1000 && q.select_hero(2) == "" && q.hero == 2);
        q.gold = 99999;
        CHECK(q.unlock_hero(data, 3) == "error_condition");  // spearleafy: 5 прохождений normal
        CHECK(q.add_stat(2, pw::HeroStat::Hp) == "no_stat");
        q.sp = 12;
        for (int i = 0; i < 12; ++i) q.add_stat(2, pw::HeroStat::Hp);
        CHECK(q.stats(2)[3] == 10 && q.sp == 2 && q.stats(1)[3] == 0);  // предел 10, лишние очки целы
        // Отряд: leafblower (2 очка) уже стоит; seedshooter (103, 300 gold, 2 очка) — после покупки.
        CHECK(q.unit_points_used(data) == 2 && q.equip_unit(data, 103, 4) == "error_condition");
        CHECK(q.unlock_unit(data, 103) == "" && q.equip_unit(data, 103, 4) == "");
        CHECK(q.check_start(data, 4) == "");  // ячейка свободна, но очков нет
        CHECK(q.unlock_unit(data, 111) == "" && q.equip_unit(data, 111, 4) == "unit_point_full");
        q.stage = 5;
        CHECK(q.buy_standby(data, false) == "" && q.gold == 99999 - 300 - 500 - 600);
        CHECK(q.standby_bonus() == 1 && q.equip_unit(data, 111, 5) == "" && q.tray_units().size() == 3);
        CHECK(q.unlock_unit(data, 102) == "" && q.equip_unit(data, 102, 9) == "unit_tray_full");
        CHECK(q.buy_unit_slot(data) == "no_leaf");
        q.leaf = 1000;
        CHECK(q.buy_unit_slot(data) == "" && q.leaf == 900 && q.unit_slots == 4);
        CHECK(q.buy_standby(data, true) == "" && q.buy_standby(data, true) == "" &&
              q.buy_standby(data, true) == "plantspoint_max" && q.standby_bonus() == 3);
        q.unequip_unit(0);
        CHECK(q.tray_units() == std::vector<int>({103, 111}));
        q.stage = 6;  // докупка "на стадию" не переходит на другие
        CHECK(q.standby_bonus() == 2);
        std::string path2 = (std::filesystem::temp_directory_path() / "pw_progress_test2.xml").string();
        CHECK(q.save(path2));
        pw::Progress r2;
        CHECK(r2.load(path2) && r2.stats(2) == q.stats(2) && r2.tray == q.tray && r2.unit_slots == 4 &&
              r2.standby_all == 2 && r2.record(5).standby[0] == 1 && r2.heroes == q.heroes && r2.units == q.units);
        std::filesystem::remove(path2);
        pw::Progress empty;
        empty.unequip_unit(0);
        CHECK(empty.check_start(data, 2) == "unit_zero");
    }

    // Магазин и инвентарь (Shop::PopupMethod, PlayManager::AddItemOwn/UseItemOwn, быстрые ячейки).
    {
        CHECK(data.items().size() == 20 && data.item(1)->type == pw::ItemType::HpPotion && data.item(1)->time == 3 &&
              !data.item(5)->leaf && data.item(7)->type == pw::ItemType::Mercenary && data.item(7)->value == 301 &&
              data.item(3)->name == "regen hero" && data.item(20)->type == pw::ItemType::HealNpc);
        auto& shop = data.shop_items();
        CHECK(shop.size() == 24 && shop.back().kind == pw::ShopKind::Sp && shop.back().price() == 100 &&
              shop.back().pay_leaf() && shop[5].item->id == 3 && shop[5].price() == 150 && shop[5].pay_leaf());
        CHECK(data.shop_gold().size() == 3 && data.shop_gold()[0].count == 2500 && data.shop_gold()[0].price() == 40);
        pw::Progress q;
        CHECK(q.buy_shop(shop[0]) == "no_gold");  // красное зелье: 250 золота
        q.gold = 1000;
        CHECK(q.buy_shop(shop[0]) == "" && q.gold == 750 && q.item_count(1) == 1);
        CHECK(q.buy_shop(shop[1]) == "no_gold" && q.item_count(1) == 1);  // x10 — 2500
        CHECK(q.buy_shop(shop.back()) == "no_leaf");
        q.leaf = 150;
        CHECK(q.buy_shop(shop.back()) == "" && q.sp == 5 && q.leaf == 50);
        CHECK(q.buy_shop(data.shop_gold()[0]) == "" && q.gold == 3250 && q.leaf == 10);
        // Биржа: 10 листьев по 80 — около 802 золота; спрос поднимает курс, продажа листьев и бои его сбивают.
        auto& lots = data.shop_leaf();
        CHECK(lots.size() == 5 && lots[0].count == 10 && lots[4].count == 500);
        int p10 = q.leaf_price(10), g0 = q.gold;
        CHECK(p10 >= 800 && p10 <= 815 && q.buy_shop(lots[0]) == "" && q.leaf == 20 && q.gold == g0 - p10);
        CHECK(q.leaf_price(10) > p10 && q.leaf_rate() > pw::tune::leaf_base());
        // Разом или по частям — одинаково (интеграл цены).
        pw::Progress m1, m2;
        m1.gold = m2.gold = 1000000;
        m1.buy_shop(lots[2]);  // 130
        for (int i = 0; i < 13; ++i) m2.buy_shop(lots[0]);
        CHECK(std::abs(m1.gold - m2.gold) <= 13 && m1.leaf == m2.leaf);
        float hot = m1.leaf_pressure;
        m1.leaf += 40;
        m1.buy_shop(data.shop_gold()[0]);  // продать 40 листьев
        CHECK(m1.leaf_pressure == hot - 40.f);
        CHECK(pw::Progress::first_clear_leaf(1, 0) == 5 && pw::Progress::first_clear_leaf(100, 2) == 60);
        q.leaf = 50;
        for (int id = 100; q.items.size() < 24; ++id) q.add_item(id, 1);
        CHECK(q.buy_shop(shop[2]) == "inven_full" && q.buy_shop(shop[0]) == "" && q.item_count(1) == 2);
        // Расход: на нуле вид уходит из списка, порядок остальных сохраняется.
        CHECK(q.consume_item(100) && q.items.size() == 23 && q.items[0].id == 1 && q.items[1].id == 101);
        CHECK(!q.consume_item(100) && q.consume_item(1) && q.item_count(1) == 1);
        q.add_quick(1);
        q.add_quick(101);
        q.add_quick(102);
        q.add_quick(103);  // все заняты
        CHECK((q.quick == std::array<int, 3>{1, 101, 102}));
        q.remove_quick(1);
        q.add_quick(103);
        CHECK((q.quick == std::array<int, 3>{1, 103, 102}));
        std::string path3 = (std::filesystem::temp_directory_path() / "pw_progress_test3.xml").string();
        CHECK(q.save(path3));
        pw::Progress r3;
        CHECK(r3.load(path3) && r3.quick == q.quick && r3.items.size() == q.items.size() && r3.leaf == 50 && r3.leaf_pressure == q.leaf_pressure &&
              r3.items[1].id == 101 && r3.item_count(1) == 1 && r3.sp == 5);
        std::filesystem::remove(path3);
    }

    // Достижения (AddAchievementRecord, Achievement::CheckList, AchievementScene "get").
    {
        CHECK(data.achievements().size() == 24 && data.achievements()[0].type == 1 && data.achievements()[23].type == 13);
        pw::Progress q;
        q.gold = 100000;
        CHECK(q.unlock_unit(data, 102) == "" && q.achieved[1].first && !q.achieved[1].second);
        CHECK(q.unlocked_new == std::vector<int>{1});
        CHECK(q.claim_achievement(data, 1) == "" && q.item_count(1) == 5 && q.claim_achievement(data, 1) != "");
        CHECK(q.claim_achievement(data, 2) != "");  // ещё не открыто
        pw::StageData sd5;
        data.load_stage("stage_005", sd5);
        std::mt19937 rng(3);
        auto o = q.settle(5, 0, sd5.missions[0], true, 60, 10, 1, 2, 5, rng, 1, 3, &data);
        CHECK(o.bonus_leaf == pw::Progress::first_clear_leaf(5, 0));
        CHECK(q.records[pw::Progress::RecBossKill] == 1 && q.records[pw::Progress::RecDeath] == 2 &&
              q.records[pw::Progress::RecTower] == 1 && q.records[pw::Progress::RecNpcLost] == 3 &&
              q.records[pw::Progress::RecKill] == 10 && q.achieved[5].first);
        q.add_record(data, pw::Progress::RecGold, 1000);
        CHECK(q.achieved[12].first && q.claim_achievement(data, 5) == "");  // 10 листьев
        std::string path4 = (std::filesystem::temp_directory_path() / "pw_progress_test4.xml").string();
        CHECK(q.save(path4));
        pw::Progress r4;
        CHECK(r4.load(path4) && r4.records == q.records && r4.achieved[5].second && r4.achieved[12].first &&
              !r4.achieved[12].second && r4.unlocked_new.empty());
        std::filesystem::remove(path4);
    }

    std::vector<pw::WorldmapStage> wm;
    CHECK(data.load_worldmap(wm) && wm.size() == 100 && wm[0].num == 1 && wm[0].x == -120 && wm[0].y == 432);
}

// Кампания за бота. Герой каждую стадию начинает с 1-го уровня (ObjectManager::Initialize удаляет его
// в PlayScene::InitStage). Зачёт — бой закончился за 15 мин игры (победой или поражением).
// Очки характеристик: в среднем 2 за пройденную стадию (награда sp 1..3), поровну в атаку, броню и HP.
static int run_campaign(const pw::GameData& data, pw::ResourceLibrary& res, int first, int last, int difficulty) {
    const int hero_level = 1;
    int won = 0;
    pw::Progress progress;  // итоги боёв: счёт, звёзды, золото (сами бои идут на допущениях ниже)
    std::mt19937 rng(1);
    for (int n = first; n <= last; ++n) {
        char name[32];
        std::snprintf(name, sizeof name, "stage_%03d", n);
        pw::World world(data, res);
        pw::StageSetup setup;
        setup.stage = name;
        setup.difficulty = difficulty;
        setup.hero_level = hero_level;
        int sp = 2 * (n - 1);
        setup.hero_stats = {sp / 3, sp / 3, 0, sp - 2 * (sp / 3), 0};
        // Отряд: допущение — к стадии n куплены первые 3 + n/3 союзника. Не больше 6 ячеек и PLANT POINTS стадии.
        {
            pw::StageData sd;
            data.load_stage(name, sd);
            std::vector<const pw::UnitData*> npcs;
            for (auto& [id, d] : data.units())
                if (d.type == "npc" && d.unit_point > 0) npcs.push_back(&d);
            std::sort(npcs.begin(), npcs.end(), [](auto a, auto b) { return a->order < b->order; });
            npcs.resize(std::min(npcs.size(), size_t(3 + n / 3)));
            int points = sd.unit_point;
            // Каждый вид — одна ячейка. Сильнейшие — пока остаётся 4 очка на пару дешёвых, остальное — дешёвыми.
            auto take = [&](const pw::UnitData* d) {
                if (std::find(setup.unit_tray.begin(), setup.unit_tray.end(), d->id) != setup.unit_tray.end()) return;
                setup.unit_tray.push_back(d->id);
                points -= d->unit_point;
            };
            for (auto it = npcs.rbegin(); it != npcs.rend() && setup.unit_tray.size() < 4; ++it)
                if (points - (*it)->unit_point >= 4) take(*it);
            for (auto it = npcs.begin(); it != npcs.end() && setup.unit_tray.size() < 6; ++it)
                if ((*it)->unit_point <= points) take(*it);
        }
        if (!world.start(setup)) {
            std::printf("%s FAIL start: %s\n", name, world.error().c_str());
            ++fails;
            continue;
        }
        pw::HeroBot bot;
        int hero_deaths = 0;
        const bool trace = std::getenv("PW_TRACE") != nullptr;
        float trace_t = 0;
        const float dt = 1.f / 30.f;
        while (world.result() == 0 && world.time() < 900.f) {
            world.step(dt);
            bot.update(world, dt);
            for (auto& e : world.take_events())
                if (e.type == pw::Event::Death && e.unit == world.hero_id()) {
                    ++hero_deaths;
                    if (trace) std::printf("  t=%.1f hero died at (%.0f,%.0f)\n", world.time(), e.x, e.y);
                }
            if (trace && (trace_t += dt) >= 10.f) {
                trace_t = 0;
                if (const pw::Unit* cv = world.unit(world.caravan_id())) std::printf("  caravan (%.0f,%.0f) hp %d/%d cmd %d dest (%.0f,%.0f)\n", cv->x, cv->y, cv->hp, cv->max_hp, int(cv->cmd), world.dest_x(), world.dest_y());
                int npc = 0, enemy = 0, ptw = 0, etw = 0, php = 0, ehp = 0;
                const pw::Unit* h = world.unit(world.hero_id());
                for (auto& u : world.units()) {
                    if (u.state == pw::State::Dead) continue;
                    npc += u.kind == pw::Kind::Npc;
                    enemy += u.kind == pw::Kind::Enemy;
                    if (u.kind == pw::Kind::Tower) (u.side == pw::Side::Player ? ptw : etw)++;
                    if (u.kind == pw::Kind::Holy) (u.side == pw::Side::Player ? php : ehp) = u.hp;
                }
                std::printf("  t=%5.0f npc=%2d enemy=%2d towers %d:%d holy %4d:%4d hero lvl%d hp%d/%d (%.0f,%.0f)\n",
                            world.time(), npc, enemy, ptw, etw, php, ehp, h ? h->level : 0, h ? h->hp : 0,
                            h ? h->max_hp : 0, h ? h->x : 0, h ? h->y : 0);
            }
        }
        const pw::Unit* h = world.unit(world.hero_id());
        int lvl = h ? h->level : hero_level;
        const char* res_s = world.result() > 0 ? "WIN " : world.result() < 0 ? "LOSE" : "DRAW";
        const pw::Unit* boss = world.unit(world.boss_id());
        std::printf("%s up=%2d tray=%zu start_lvl=%2d %s t=%6.1f hero %2d->%2d deaths=%d kills=%d stampedes=%d boss lvl%d x%d\n",
                    name, world.stage().unit_point, setup.unit_tray.size(), world.stage().start_level, res_s, world.time(),
                    hero_level, lvl, hero_deaths, world.kills(), world.wave(), boss ? boss->level : 0, world.boss_kills());
        // Зачёт M1: бой доигрывается (нет ничьей = зависания). Поражения считаем, но не валим тест:
        // без скиллов и предметов (M3) часть поздних стадий честно не проходится.
        if (world.result() > 0) ++won;
        else if (world.result() == 0) ++fails;
        if (world.result() != 0 && n <= pw::Progress::kStages && size_t(difficulty) < world.stage().missions.size())
            progress.settle(n, difficulty, world.stage().missions[difficulty], world.result() > 0, world.time(),
                            world.kills(), world.boss_kills(), world.hero_deaths(), lvl, rng);
    }
    std::printf("stars %d, gold %d, leaf %d, sp %d\n", progress.total_stars(), progress.gold, progress.leaf,
                progress.sp);
    std::printf("won %d/%d\n", won, last - first + 1);
    return fails ? 1 : 0;
}

// Аудит экономики: сколько боёв (обычная сложность, повтор этапа) нужно до каждой покупки.
//   ./build/pw_tests data economy [этап]        PW_NO_TUNING=1 — цены и награды оригинала
static int economy_audit(const pw::GameData& data, int stage) {
    char name[32];
    std::snprintf(name, sizeof name, "stage_%03d", stage);
    pw::StageData sd;
    if (!data.load_stage(name, sd) || sd.missions.empty()) {
        std::printf("FAIL stage %s\n", name);
        return 1;
    }
    const pw::Mission& m = sd.missions[0];
    pw::Progress p;
    p.reset();
    // Ожидание награды повтора: одна позиция таблицы по весам rand, количество — середина диапазона.
    double w_all = 0, e_leaf = 0, e_sp = 0;
    for (auto& r : m.rewards) w_all += std::max(1, r.rand);
    bool full = pw::tune::full_repeat();
    for (auto& r : m.rewards) {
        double w = std::max(1, r.rand), cnt = (r.start_count + std::max(r.start_count, r.end_count)) / 2.0;
        if (!full) cnt *= 0.5;
        if (r.type == "leaf" && full) e_leaf += w / w_all * cnt;
        if (r.type == "sp" && full) e_sp += w / w_all * cnt;
    }
    double gold = pw::Progress::stage_gold(stage, 0);
    double rate = p.leaf_rate();
    std::printf("economy %s%s: за бой %.0f золота, %.2f листа, %.2f очка; биржа %.0f золота/лист\n", name,
                pw::tune::on() ? " (порт)" : " (оригинал)", gold, e_leaf, e_sp, rate);
    // Золото-эквивалент: листья либо с реальной ценой биржи (при нулевом давлении), либо из награды.
    auto battles = [&](bool leaf, int cost) {
        double g = leaf ? double(p.leaf_price(cost)) : double(cost);
        double per = gold + e_leaf * rate;
        return g / per;
    };
    auto line = [&](const char* what, bool leaf, int cost) {
        std::printf("  %-26s %6d %-4s ~ %5.1f боёв\n", what, cost, leaf ? "лист" : "зол", battles(leaf, cost));
    };
    for (auto& [id, u] : data.units()) {
        if (u.type == "player" && id > 1) line(("герой " + u.name).c_str(), u.leaf, u.cost);
        if (u.type == "npc") line(("растение " + u.name).c_str(), u.leaf, u.cost);
    }
    for (size_t i = 0; i < data.prices().unit_slot.size(); ++i)
        line(("ячейка отряда " + std::to_string(i + 4)).c_str(), data.prices().unit_slot[i].leaf, data.prices().unit_slot[i].price);
    for (auto& e : data.shop_items())
        if (e.kind == pw::ShopKind::Sp) {
            int c = e.price();
            std::printf("  %-26s %6d %-4s ~ %5.1f боёв (%.1f боя на очко)\n", "5 очков характеристик", c, e.pay_leaf() ? "лист" : "зол",
                        battles(e.pay_leaf(), c), battles(e.pay_leaf(), c) / e.count);
        }
    for (int id : {1, 5, 10, 12})
        if (auto* it = data.item(id)) line(it->name.c_str(), it->leaf, it->cost);
    return 0;
}

// Проверка генератора карт: все планировки и биомы, достижимость по тому же Grid, что у боя.
//   ./build/pw_tests data mapgen [каталог для .ppm]
static int mapgen_audit(const char* outdir) {
    int bad = 0, total = 0;
    size_t max_obj = 0;
    for (const char* layout : {"triple", "river", "ring", "fork"})
        for (unsigned seed = 1; seed <= 40; ++seed) {
            pw::GenSpec g;
            g.layout = layout;
            g.w = 72 + int(seed * 7) % 16;
            g.h = 52 + int(seed * 5) % 12;
            g.seed = seed;
            g.biome = int(seed % 3);
            g.towers = 2 + int(seed % 5);
            pw::MapData m, m2;
            ++total;
            if (!pw::generate_map(g, m) || !pw::generate_map(g, m2)) {
                std::printf("FAIL gen %s\n", pw::gen_name(g).c_str());
                ++bad;
                continue;
            }
            CHECK(m.objects.size() == m2.objects.size() && m.ground == m2.ground);  // seed детерминирован
            max_obj = std::max(max_obj, m.objects.size());
            pw::Grid grid;
            grid.init(m.w, m.h, m.tile_w);
            for (auto& o : m.objects) {
                int n = o.name.find("holy") != std::string::npos ? 3 : 2;
                if (o.type == "rock" && (o.name == "rock3" || o.name == "rock4" || o.name == "mushroom3" || o.name == "leaf" ||
                                         o.name == "w_rock3" || o.name == "w_leaf1" || o.name == "w_leaf2")) n = 1;
                grid.block_tiles(o.tx, o.ty, n, n);
            }
            for (int y = 0; y < m.h; ++y)
                for (int x = 0; x < m.w; ++x)
                    if (m.ground[y * m.w + x] == 2) grid.block_tiles(x, y, 1, 1);
            const pw::MapObject *ph = nullptr, *eh = nullptr;
            for (auto& o : m.objects) {
                if (o.type == "player_holy") ph = &o;
                if (o.type == "enemy_holy") eh = &o;
            }
            CHECK(ph && eh);
            if (!ph || !eh) continue;
            auto cell = [&](float tx, float ty) { return grid.cell_of(tx * 32.f, ty * 32.f); };
            auto path = grid.find_path(cell(float(ph->tx) + 1.5f, float(ph->ty) + 5.f), cell(float(eh->tx) + 1.5f, float(eh->ty) + 5.f));
            auto last = path.empty() ? std::pair<int, int>{-1, -1} : path.back();
            auto want = grid.nearest_free(cell(float(eh->tx) + 1.5f, float(eh->ty) + 5.f).first, cell(float(eh->tx) + 1.5f, float(eh->ty) + 5.f).second);
            if (path.empty() || last != want) {
                std::printf("FAIL path %s\n", pw::gen_name(g).c_str());
                ++bad;
            }
            CHECK(m.spots.size() == 3);
            if (outdir && seed <= 3) {
                char fn[256];
                std::snprintf(fn, sizeof fn, "%s/%s_%u.ppm", outdir, layout, seed);
                if (FILE* f = std::fopen(fn, "wb")) {
                    std::fprintf(f, "P6\n%d %d\n255\n", m.w * 8, m.h * 8);
                    for (int y = 0; y < m.h * 8; ++y)
                        for (int x = 0; x < m.w * 8; ++x) {
                            int gx = x / 8, gy = y / 8;
                            unsigned char col[3] = {40, 120, 40};
                            uint8_t gr = m.ground[gy * m.w + gx];
                            if (gr == 1) col[0] = 150, col[1] = 110, col[2] = 60;
                            if (gr == 2) col[0] = 10, col[1] = 45, col[2] = 15;
                            for (auto& o : m.objects) {
                                int n = o.name.find("holy") != std::string::npos ? 3 : 2;
                                if (gx >= o.tx && gx < o.tx + n && gy >= o.ty && gy < o.ty + n) {
                                    col[0] = o.type == "tree" ? 20 : o.type == "rock" ? 130 : o.type == "player_holy" ? 80 : o.type == "player_tower" ? 80 : 230;
                                    col[1] = o.type == "tree" ? 90 : o.type == "rock" ? 130 : o.type == "enemy_holy" || o.type == "enemy_tower" ? 40 : 230;
                                    col[2] = o.type == "tree" ? 20 : o.type == "rock" ? 130 : o.type == "player_holy" || o.type == "player_tower" ? 255 : 40;
                                }
                            }
                            for (auto& sp : m.spots)
                                if (std::abs(gx - sp.first) <= 1 && std::abs(gy - sp.second) <= 1) col[0] = 255, col[1] = 255, col[2] = 0;
                            std::fwrite(col, 1, 3, f);
                        }
                    std::fclose(f);
                }
            }
        }
    std::printf("mapgen: %d maps, %d bad, max %zu objects\n", total, bad, max_obj);
    return bad ? 1 : 0;
}

int main(int argc, char** argv) {
    std::string root = argc > 1 ? argv[1] : "data";
    std::string stage = argc > 2 ? argv[2] : "stage_001";
    float seconds = argc > 3 ? std::atof(argv[3]) : 180.f;

    pw::GameData data;
    if (!data.load(root)) {
        std::printf("FAIL load: %s\n", data.error().c_str());
        return 1;
    }
    CHECK(data.unit("leafy") && data.unit("leafy")->hp == 200);
    CHECK(data.unit("babybear") && data.unit("babybear")->type == "enemy");
    CHECK(data.tower("enemy_tower") && data.tower("enemy_tower")->range == 165);
    CHECK(data.object("player_holy") && data.object("player_holy")->w == 3);
    CHECK(data.text("unit_name_1") == "Leafy");

    pw::ResourceLibrary res;
    CHECK(res.load(root));
    CHECK(res.has("leafy") && res.has("enemy_tower_head") && res.has("tree1"));
    if (auto* d = res.instance("leafy")) {
        auto m = res.model(d->model_path);
        CHECK(m->parts.size() == 10);
        CHECK(m->find("head") >= 0 && m->parts[m->find("head")].parent == m->find("body"));
        auto mats = res.materials(d->material_path);
        CHECK(!mats->empty() && !mats->front().texture.empty());
    }
    CHECK(res.animation_length("leafy", "run") > 0.5f && res.animation_length("leafy", "run") < 0.6f);

    if (stage == "mapgen") return mapgen_audit(argc > 3 ? argv[3] : nullptr);
    if (stage == "economy") return economy_audit(data, argc > 3 ? std::atoi(argv[3]) : 10);
    ani_scenarios(root, data);
    weapon_scenarios(data, res);
    boss_scenarios(data, res);
    command_scenarios(data, res);
    objective_scenarios(data, res);
    role_scenarios(data, res);
    skill_scenarios(data, res);
    {  // арифметика прогресса — на ценах оригинала (тюнинг выключен на время загрузки и прогона)
        const bool was = pw::tune::on();
        pw::tune::set(false);
        pw::GameData orig;
        CHECK(orig.load(root));
        progress_scenarios(orig);
        pw::tune::set(was);
    }
    economy_scenarios(data);
    if (stage == "campaign")
        return run_campaign(data, res, argc > 3 ? std::atoi(argv[3]) : 1, argc > 4 ? std::atoi(argv[4]) : 30,
                            argc > 5 ? std::atoi(argv[5]) : 0);

    pw::World world(data, res);
    pw::StageSetup setup;
    setup.stage = stage;
    if (!world.start(setup)) {
        std::printf("FAIL start: %s\n", world.error().c_str());
        return 1;
    }
    CHECK(world.hero_id() >= 0);
    // Числа из кода оригинала (см. комментарии в world.cpp).
    CHECK(world.hero_exp_next() == 245);  // AttackableUnit::CalcExp(1)
    for (auto& u : world.units())
        if (u.kind == pw::Kind::Holy) CHECK(u.max_hp == 1500 && u.armor == 0 && u.size == 96);
    std::printf("stage %s map %s %dx%d, units %zu\n", stage.c_str(), world.stage().map.c_str(), world.map().w,
                world.map().h, world.units().size());

    int deaths = 0, hits = 0, waves = 0, shots = 0;
    float first_wave = -1;
    std::vector<int> wave_levels;  // уровень первого зверя каждой волны
    bool level_pending = false;
    int wave_id0 = 0;  // id юнитов, вышедших до объявления волны
    float dt = 1.f / 30.f;
    for (int i = 0; i < int(seconds / dt) && world.result() == 0; ++i) {
        world.step(dt);
        for (auto& e : world.take_events()) {
            if (e.type == pw::Event::Death) ++deaths;
            if (e.type == pw::Event::Hit) ++hits;
            if (e.type == pw::Event::Shot) ++shots;
            if (e.type == pw::Event::Wave || e.type == pw::Event::BigWave) {
                ++waves;
                if (first_wave < 0) first_wave = world.time();
                level_pending = true;
                for (auto& u : world.units()) wave_id0 = std::max(wave_id0, u.id);
            }
        }
        if (level_pending) {
            for (auto& u : world.units())
                if (u.kind == pw::Kind::Enemy && u.id > wave_id0) {
                    wave_levels.push_back(u.level);
                    level_pending = false;
                    break;
                }
        }
        if (i % int(30 / dt) == 0) {
            int npc = 0, enemy = 0;
            for (auto& u : world.units()) {
                if (u.state == pw::State::Dead) continue;
                if (u.kind == pw::Kind::Npc) ++npc;
                if (u.kind == pw::Kind::Enemy) ++enemy;
            }
            const pw::Unit* h = world.unit(world.hero_id());
            std::printf("t=%5.1f npc=%d enemy=%d hero hp=%d lvl=%d at (%.0f,%.0f)\n", world.time(), npc, enemy,
                        h ? h->hp : -1, h ? h->level : 0, h ? h->x : 0, h ? h->y : 0);
        }
    }
    std::printf("waves=%d shots=%d hits=%d deaths=%d kills=%d result=%d t=%.1f\n", waves, shots, hits, deaths,
                world.kills(), world.result(), world.time());
    CHECK(waves > 0 && hits > 0 && deaths > 0);
    CHECK(first_wave > 4.9f && first_wave < 5.1f);  // PlayScene::InitStage: 15000 из 20000 мс
    // PlayScene::RegenUnit: прибавка уровня int(1 + n * 0.476191) для волн 1..5: 1 1 2 2 3.
    const int expect[] = {1, 1, 2, 2, 3};
    for (size_t i = 0; i < wave_levels.size() && i < 5; ++i)
        CHECK(wave_levels[i] == expect[i] + world.stage().start_level - 1);
    std::printf("first_wave=%.2f wave_levels:", first_wave);
    for (int l : wave_levels) std::printf(" %d", l);
    std::printf("\n");

    std::printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
