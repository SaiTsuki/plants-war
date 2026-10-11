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
        float score = d + 0.2f * float(u.hp);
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

}  // namespace pw
