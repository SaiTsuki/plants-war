#include "pw/bot.hpp"

#include <cmath>

namespace pw {

namespace {

constexpr float kSight = 300.f;        // как радиус поиска целей у юнитов
constexpr float kRetreatHp = 0.35f;    // уходить лечиться к святилищу
constexpr float kReturnHp = 0.9f;      // возвращаться в бой
constexpr float kSupportRadius = 250.f;  // союзники рядом с постройкой — можно штурмовать
constexpr float kBehindFront = 40.f;   // держаться чуть позади самого дальнего союзника
constexpr float kDefendRadius = 400.f; // звери ближе к своему святилищу — бросить всё и защищать
constexpr float kBossBias = 150.f;     // босс в поле зрения — приоритетнее обычного зверя на столько px
constexpr int kSparePoints = 2;        // очков навыка больше этого и учить нечего — в HP

float dist(float ax, float ay, float bx, float by) { return std::hypot(bx - ax, by - ay); }

bool alive(const Unit& u) { return !u.removed && u.state != State::Dead && u.max_hp > 0; }

}  // namespace

void HeroBot::update(World& w, float dt) {
    think_t_ -= dt;
    if (think_t_ > 0 || w.result() != 0) return;
    think_t_ += kThink;

    const Unit* h = w.unit(w.hero_id());
    if (!h || h->state == State::Dead) {
        retreating_ = false;
        return;
    }
    const Unit *own_holy = nullptr, *foe_holy = nullptr;
    for (auto& u : w.units())
        if (u.kind == Kind::Holy) (u.side == h->side ? own_holy : foe_holy) = &u;
    if (!own_holy || !foe_holy) return;

    learn(w);

    float hp = float(h->hp) / float(std::max(1, h->max_hp));
    if (hp < kRetreatHp) retreating_ = true;
    if (retreating_ && hp >= kReturnHp) retreating_ = false;

    // Точка у своего святилища со стороны противника — там действует лечение.
    float fx = foe_holy->x - own_holy->x, fy = foe_holy->y - own_holy->y;
    float fl = std::max(1.f, std::hypot(fx, fy));
    fx /= fl, fy /= fl;
    float home_x = own_holy->x + fx * (own_holy->size * 0.5f + 40.f);
    float home_y = own_holy->y + fy * (own_holy->size * 0.5f + 40.f);

    auto go = [&](float x, float y) {
        if (dist(h->x, h->y, x, y) > 24.f) w.order_move(x, y);
    };

    if (retreating_) {
        go(home_x, home_y);
        return;
    }
    if (h->skill_slot >= 0) return;  // скилл в работе — не перебивать
    if (cast(w, *h, hp)) return;

    // 0. Оборона: звери у своего святилища важнее всего, что впереди.
    const Unit* best = nullptr;
    float best_score = 1e9f;
    for (auto& u : w.units()) {
        if (!alive(u) || u.side == h->side || u.side == Side::Neutral || u.kind == Kind::Tower || u.kind == Kind::Holy)
            continue;
        float d = dist(own_holy->x, own_holy->y, u.x, u.y);
        if (d < kDefendRadius + own_holy->size * 0.5f && d < best_score) best_score = d, best = &u;
    }
    if (best) {
        if (h->target != best->id || h->has_order) w.order_attack(best->id);
        return;
    }

    // 1. Звери в поле зрения: бьём ближайшего (при равенстве — более слабого).
    for (auto& u : w.units()) {
        if (!alive(u) || u.side == h->side || u.side == Side::Neutral) continue;
        if (u.kind == Kind::Tower || u.kind == Kind::Holy) continue;
        float d = dist(h->x, h->y, u.x, u.y);
        if (d > kSight) continue;
        float score = d + 0.2f * float(u.hp) - (u.kind == Kind::Boss ? kBossBias : 0.f);
        if (score < best_score) best_score = score, best = &u;
    }

    // 2. Постройки: штурмуем, только если рядом есть союзники, которые примут огонь на себя.
    if (!best) {
        float best_d = 1e9f;
        for (auto& u : w.units()) {
            if (!alive(u) || u.side == h->side || (u.kind != Kind::Tower && u.kind != Kind::Holy)) continue;
            float d = dist(h->x, h->y, u.x, u.y);
            if (d > kSight + u.size * 0.5f) continue;
            int support = 0;
            for (auto& a : w.units())
                if (alive(a) && a.kind == Kind::Npc && dist(a.x, a.y, u.x, u.y) < kSupportRadius + u.size * 0.5f)
                    ++support;
            bool weak = float(u.hp) < 0.25f * float(u.max_hp) && hp > 0.7f;
            if ((support >= 2 || weak) && d < best_d) best_d = d, best = &u;
        }
    }
    if (best) {
        if (h->target != best->id || h->has_order) w.order_attack(best->id);
        return;
    }

    // 3a. Цель миссии: Capture — на ближайшую чужую точку, Escort — к каравану, Survive — к своему святилищу.
    switch (w.stage().objective.type) {
    case ObjType::Capture: {
        const World::CapPoint* pt = nullptr;
        float pd = 1e9f;
        for (auto& c : w.cap_points())
            if (c.owner != 0 && dist(h->x, h->y, c.x, c.y) < pd) pd = dist(h->x, h->y, c.x, c.y), pt = &c;
        if (!pt)
            for (auto& c : w.cap_points())
                if (dist(h->x, h->y, c.x, c.y) < pd) pd = dist(h->x, h->y, c.x, c.y), pt = &c;
        if (pt) go(pt->x, pt->y);
        return;
    }
    case ObjType::Escort:
        if (const Unit* c = w.unit(w.caravan_id()); c && alive(*c)) {
            go(c->x + fx * 40.f, c->y + fy * 40.f);  // чуть впереди каравана — встречать зверей
            return;
        }
        break;
    case ObjType::Survive:
        go(home_x + fx * 80.f, home_y + fy * 80.f);
        return;
    default:
        break;
    }

    // 3. Целей нет: идти за линией фронта — за самым продвинувшимся союзником.
    const Unit* front = nullptr;
    float front_d = 1e9f;
    for (auto& a : w.units()) {
        if (!alive(a) || a.kind != Kind::Npc) continue;
        float d = dist(a.x, a.y, foe_holy->x, foe_holy->y);
        if (d < front_d) front_d = d, front = &a;
    }
    if (front) go(front->x - fx * kBehindFront, front->y - fy * kBehindFront);
    else go(home_x, home_y);
}

void HeroBot::learn(World& w) {
    // Очки навыка: ульта (ячейка 3), затем активные, затем пассивки — что раньше всего можно поднять.
    static const int order[] = {3, 0, 1, 2};
    while (w.skill_points() > 0) {
        bool done = false;
        for (int lvl = 0; lvl < 3 && !done; ++lvl)
            for (int slot : order)
                if (w.skill_slots()[slot].level == lvl && w.can_learn(slot)) {
                    w.learn_skill(slot);
                    done = true;
                    break;
                }
        if (done) continue;
        if (w.skill_points() > kSparePoints) w.train_hero(true);
        else break;
    }
}

bool HeroBot::cast(World& w, const Unit& h, float hp) {
    // Скиллы: сильнейший готовый. Оружие с целью — по боссу или самому здоровому зверю в досягаемости;
    // с места героя (round, молнии) — если рядом двое и больше или босс; бафф — когда враг вплотную.
    int best_slot = -1, best_target = -1, best_power = -1;
    for (int slot = 0; slot < 4; ++slot) {
        if (!w.skill_ready(slot)) continue;
        const SkillData* k = w.skill_slots()[slot].skill;
        int power = k->v1(w.skill_slots()[slot].level) + slot;  // при равенстве — ячейка постарше
        if (power <= best_power) continue;
        float reach = float(k->range) + 60.f;
        int target = -1, near = 0;
        bool boss = false;
        float target_score = -1;
        for (auto& u : w.units()) {
            if (!alive(u) || u.side == h.side || u.side == Side::Neutral || u.kind == Kind::Holy) continue;
            float d = dist(h.x, h.y, u.x, u.y);
            if (d <= float(k->range) + 16.f && u.kind != Kind::Tower) ++near, boss |= u.kind == Kind::Boss;
            if (d > reach) continue;
            float score = float(u.hp) + (u.kind == Kind::Boss ? 100000.f : 0.f) - (u.kind == Kind::Tower ? 50000.f : 0.f);
            if (score > target_score) target_score = score, target = u.id;
        }
        bool use = false;
        if (k->type == SkillType::Buff) use = near >= 1 && hp > 0.3f;
        else if (w.skill_needs_target(slot)) use = target >= 0;
        else use = near >= 2 || boss;
        if (use) best_slot = slot, best_target = target, best_power = power;
    }
    if (best_slot < 0) return false;
    return w.use_skill(best_slot, w.skill_needs_target(best_slot) ? best_target : -1, 0, 0);
}

}  // namespace pw
