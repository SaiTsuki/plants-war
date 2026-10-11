#include "pw/world.hpp"

#include <algorithm>
#include <cmath>

namespace pw {

namespace {

constexpr float kScanPeriod = 0.5f;     // AttackableUnit::Scan: 500 мс
constexpr float kScanRadius = 300.f;    // Unit::UpdateUnitData: радиус поиска целей
constexpr float kRegenPeriod = 20.f;    // PlayScene::RegenUnit: 20000 мс
constexpr float kQueueStep = 0.3f;      // PlayScene::RegenUnit: 300 мс между выходами
constexpr int kWavesPerStampede = 7;    // PlayScene::RegenUnit: счётчик 7
constexpr float kCritMul = 1.5f;        // Weapon::DamageTarget
constexpr float kFirstWave = 5.f;       // PlayScene::InitStage: таймер волн стартует с 15000 из 20000 мс
constexpr float kWaveLevelRate = 0.476191f;  // PlayScene::RegenUnit: уровень = int(1 + волна * 0.476191)
constexpr float kHeroRespawnK = 11.f;   // Hero::SetStatus(DEAD): sqrt(уровень) * 11000 мс
constexpr int kHolyHp = 1500;           // HolyObject::HolyObject; броня 0 (Unit::Unit)
constexpr float kHolyPulse = 1.5f;      // HolyObject::Update: раз в 1500 мс
constexpr float kHolyHealRadius = 100.f;  // ObjectManager::Update: CheckClashForRadius(100) + size/2
constexpr int kHolyHealHp = 25, kHolyHealMp = 15;
constexpr size_t kTraySlots = 6;        // PlayManager::EquipUnit: ячейки +0x88..+0x9c
constexpr int kMaxNpc = 50;             // ObjectManager::CreateNpc: 50 ячеек
constexpr float kUnitHeight = 12.f;     // высота вылета снаряда
// Босс (ObjectManager::Initialize/Update/RegenBoss, Boss::*).
constexpr float kBossFirst = 20.f;      // таймер босса стартует с 20000 мс
constexpr float kBossRegenBase = 10.f, kBossRegenPerLevel = 2.f;  // пока жив: уровень*2000 + 10000 мс
constexpr float kBossHealAt = 0.5f;     // Boss::AINormal: HP < 50 % — идти лечиться
constexpr float kBossBackAt = 0.15f;    // недавний урон > 15 % макс. HP — отступить
constexpr float kBossBackTime = 2.f;    // Boss::SetAI(3): 2000 мс
constexpr float kBossHealed = 0.8f;     // AIHealMove / режим 2: HP > 80 % — обратно в бой
constexpr float kBossHolyNear = 80.f;   // CheckClash со святилищем при лечении
constexpr float kBossBackNear = 100.f;  // ... при отступлении
constexpr float kBossDamageFade = 0.5f; // Boss::Update: урон -= урон * 0.0005 * мс
// AttackableUnit::ReturnExpToBoss: опыт боссу x1 / x1.2 / x1.5 по сложности, в бесконечном режиме x1.5.
constexpr float kBossExpMul[3] = {1.f, 1.2f, 1.5f};
constexpr float kStuckTime = 1.f;       // AIHealMove/AIBackMove/AIFlow: 1000 мс без пути
// Наёмник (Mercenary::*).
constexpr float kMercNear = 65.f;       // AINormal без цели / AIFlow: держится в 65 px от героя
constexpr float kMercLeash = 200.f;     // AINormal с целью: дальше 200 px от героя — назад
constexpr float kMercScanMul = 1.3f;    // Mercenary::FindTarget: радиус поиска * 1.3 (double 0x3FF4CCCCCCCCCCCD)

float dist(float ax, float ay, float bx, float by) { return std::hypot(bx - ax, by - ay); }

bool is_enemy_of(Side a, Side b) {
    return (a == Side::Player && b == Side::Enemy) || (a == Side::Enemy && b == Side::Player);
}

// Unit::CheckClash(точка, r): точка не дальше r от края объекта.
bool near(const Unit& u, float x, float y, float r) { return dist(u.x, u.y, x, y) <= r + u.size * 0.5f; }

float hp_ratio(const Unit& u) { return u.max_hp > 0 ? float(u.hp) / float(u.max_hp) : 0.f; }

// AttackableUnit::CalcExp: опыт до следующего уровня.
int exp_next(int level) { return 49 * (2 * level + 3); }

}  // namespace

Unit* World::get(int id) {
    for (auto& u : units_)
        if (u.id == id && !u.removed) return &u;
    return nullptr;
}

const Unit* World::unit(int id) const {
    for (auto& u : units_)
        if (u.id == id && !u.removed) return &u;
    return nullptr;
}

void World::push(Event::Type t, int unit, int value, float x, float y, std::string name) {
    events_.push_back({t, unit, value, x, y, std::move(name)});
}

Unit& World::add_unit(Kind kind, Side side, const std::string& name) {
    Unit u;
    u.id = next_id_++;
    u.kind = kind;
    u.side = side;
    u.name = name;
    if (auto* o = data_.object(name)) {
        u.tiles_w = o->w;
        u.tiles_h = o->h;
        for (auto& r : o->resources) u.models.push_back(r.model);
        if (!o->resources.empty()) u.model_scale = o->resources.front().scale;
    }
    // Unit::SetObjectInfo: размер = тайлы объекта * тайл карты (у святилища 3x3 — 96 px).
    u.size = float(std::max(u.tiles_w, u.tiles_h) * std::max(1, map_.tile_w));
    units_.push_back(u);
    return units_.back();
}

void World::setup_from_unit_data(Unit& u, const UnitData& d, int level) {
    // Unit::UpdateUnitData: стат = база + (уровень - 1) * рост.
    int l = std::max(0, level - 1);
    u.unit_id = d.id;
    u.level = level;
    int old_max = u.max_hp;
    u.max_hp = d.hp + l * d.grow_hp;
    u.max_mp = d.mp + l * d.grow_mp;
    u.speed = float(d.speed + l * d.grow_speed);
    u.power = d.power + l * d.grow_power;
    u.armor = d.armor + l * d.grow_armor;
    u.critical = d.critical + l * d.grow_critical;
    u.delay = std::max(150, d.delay + l * d.grow_delay) / 1000.f;
    u.range = float(d.range + l * d.grow_range);
    u.heal_hp = d.heal_hp + l * d.grow_heal_hp;
    u.heal_mp = d.heal_mp + l * d.grow_heal_mp;
    if (u.kind == Kind::Hero) {
        // Unit::UpdateUnitData (тип 3): очки характеристик героя из PlayManager+0xe0.
        auto& p = setup_.hero_stats;
        u.power += int(p[0] * 1.4f);
        u.armor += int(p[1] * 1.2f);
        u.speed += float(int(p[2] * 3.f));
        u.max_hp += p[3] * 10;
        u.max_mp += int(p[4] * 5.4f);
    }
    u.hp = old_max > 0 ? std::max(1, u.hp * u.max_hp / old_max) : u.max_hp;
    u.mp = std::min(u.mp ? u.mp : u.max_mp, u.max_mp);
    u.option = float(d.weapon_option + l * d.weapon_grow_option);
    u.weapon = data_.weapon(d.weapon_id);
    // Unit::UpdateUnitData: у оружия с атрибутом return option идёт в вампиризм (+0xb8).
    u.lifesteal = u.weapon && u.weapon->attr == Attribute::Return ? int(u.option) : 0;
    u.exp_reward = d.exp;
    u.attackable = true;
    u.movable = true;
}

void World::setup_from_tower(Unit& u, const TowerData& t) {
    u.max_hp = u.hp = t.hp;
    u.power = t.power;
    u.armor = t.armor;
    u.delay = t.delay / 1000.f;
    u.range = float(t.range);
    u.heal_hp = t.heal_hp;
    u.option = float(t.weapon_option);
    u.weapon = data_.weapon(t.weapon_id);
    u.exp_reward = t.exp;
    u.attackable = true;
}

bool World::start(const StageSetup& setup) {
    setup_ = setup;
    units_.clear();
    projectiles_.clear();
    beams_.clear();
    events_.clear();
    next_id_ = next_proj_ = next_beam_ = 1;
    hero_ = player_holy_ = enemy_holy_ = -1;
    time_ = 0;
    result_ = 0;
    kills_ = 0;
    hero_exp_ = 0;
    hero_respawn_ = 0;
    boss_ = merc_ = -1;
    boss_exp_ = boss_kills_ = 0;
    boss_regen_t_ = kBossFirst;
    wave_level_ = 0;
    waves_to_big_ = kWavesPerStampede;
    regen_timer_ = kRegenPeriod - kFirstWave;
    wave_count_ = 1;
    wave_unit_level_ = 1;
    stampede_ = false;
    holy_pulse_t_ = 0;
    queue_timer_ = 0;
    npc_queue_.clear();
    enemy_queue_.clear();

    if (!data_.load_stage(setup.stage, stage_)) {
        error_ = "нет стадии " + setup.stage;
        return false;
    }
    if (!data_.load_map(stage_.map, map_)) {
        error_ = "нет карты " + stage_.map;
        return false;
    }
    grid_.init(map_.w, map_.h, map_.tile_w);
    boss_level_ = stage_.start_level;  // ObjectManager::CreateBoss: уровень = PlayManager+300

    for (auto& mo : map_.objects) {
        Kind kind = Kind::Prop;
        Side side = Side::Neutral;
        if (mo.type == "player_holy") kind = Kind::Holy, side = Side::Player;
        else if (mo.type == "enemy_holy") kind = Kind::Holy, side = Side::Enemy;
        else if (mo.type == "player_tower") kind = Kind::Tower, side = Side::Player;
        else if (mo.type == "enemy_tower") kind = Kind::Tower, side = Side::Enemy;
        Unit& u = add_unit(kind, side, mo.name);
        u.x = (mo.tx + u.tiles_w * 0.5f) * map_.tile_w;
        u.y = (mo.ty + u.tiles_h * 0.5f) * map_.tile_h;
        u.dir = mo.direction * 0.785398f;
        grid_.block_tiles(mo.tx, mo.ty, u.tiles_w, u.tiles_h);
        if (kind == Kind::Tower) {
            if (auto* t = data_.tower(mo.name)) setup_from_tower(u, *t);
            if (!u.models.empty()) u.attack_len = res_.animation_length(u.models.back(), "attack");
        } else if (kind == Kind::Holy) {
            u.max_hp = u.hp = kHolyHp;
            u.attackable = false;  // святилище не стреляет, но уязвимо
            (side == Side::Player ? player_holy_ : enemy_holy_) = u.id;
        }
    }
    if (player_holy_ < 0 || enemy_holy_ < 0) {
        error_ = "на карте нет святилищ";
        return false;
    }

    if (const UnitData* hd = data_.unit(setup.hero_unit_id)) {
        auto [x, y] = create_pos(*get(player_holy_));
        if (Unit* h = spawn_mobile(Kind::Hero, Side::Player, *hd, setup.hero_level, x, y)) hero_ = h->id;
    }

    if (setup_.unit_tray.empty()) {
        // По умолчанию открыты самые ранние союзники; набираем их по очереди, пока хватает PLANT POINTS
        // и ячеек отряда (6 — PlayManager::EquipUnit).
        std::vector<const UnitData*> npcs;
        for (auto& [id, d] : data_.units())
            if (d.type == "npc" && d.unit_point > 0) npcs.push_back(&d);
        std::sort(npcs.begin(), npcs.end(), [](auto a, auto b) { return a->order < b->order; });
        int points = stage_.unit_point;
        for (size_t i = 0; i < npcs.size() && setup_.unit_tray.size() < kTraySlots; ++i)
            if (npcs[i]->unit_point <= points) {
                setup_.unit_tray.push_back(npcs[i]->id);
                points -= npcs[i]->unit_point;
            }
    }
    return true;
}

std::pair<float, float> World::create_pos(const Unit& holy) const {
    // Выход из святилища в сторону противника, с разбросом (HolyObject::GetCreatePos).
    const Unit* other = nullptr;
    for (auto& u : units_)
        if (u.kind == Kind::Holy && u.side != holy.side) other = &u;
    float dx = 1, dy = 0;
    if (other) {
        float d = std::max(1.f, dist(holy.x, holy.y, other->x, other->y));
        dx = (other->x - holy.x) / d;
        dy = (other->y - holy.y) / d;
    }
    std::uniform_real_distribution<float> jitter(-20.f, 20.f);
    auto& rng = const_cast<std::mt19937&>(rng_);
    float r = holy.size * 0.5f + 20.f;
    float j = jitter(rng);
    float x = holy.x + dx * r - dy * j, y = holy.y + dy * r + dx * j;
    auto [cx, cy] = grid_.cell_of(x, y);
    auto [fx, fy] = grid_.nearest_free(cx, cy);
    return grid_.center_of(fx, fy);
}

Unit* World::spawn_mobile(Kind kind, Side side, const UnitData& d, int level, float x, float y) {
    Unit& u = add_unit(kind, side, d.name);
    if (u.models.empty()) u.models.push_back(d.name);
    setup_from_unit_data(u, d, level);
    u.x = x;
    u.y = y;
    u.dir = side == Side::Player ? -0.785f : 2.356f;
    u.attack_len = res_.animation_length(u.models.front(), "attack");
    u.end_len = res_.animation_length(u.models.front(), "end");
    if (u.attack_len <= 0) u.attack_len = 0.4f;
    u.scan_t = std::uniform_real_distribution<float>(0, kScanPeriod)(rng_);
    return &u;
}

void World::spawn_wave() {
    if (--waves_to_big_ < 1) {
        waves_to_big_ = kWavesPerStampede;
        stampede_ = true;
        ++wave_level_;
        push(Event::BigWave, -1, wave_level_, 0, 0, "effect_warning");
    } else {
        push(Event::Wave, -1, wave_level_, 0, 0);
    }
    // Уровень всей волны растёт с её номером, одинаково для союзников и зверей.
    wave_unit_level_ = int(wave_count_ * kWaveLevelRate + 1.f);
    ++wave_count_;
    for (int id : setup_.unit_tray) npc_queue_.push_back(id);
    if (const Mission* m = mission())
        for (auto& name : m->enemies)
            if (auto* d = data_.unit(name)) enemy_queue_.push_back(d->id);
}

const Mission* World::mission() const {
    if (stage_.missions.empty()) return nullptr;
    return &stage_.missions[std::clamp(setup_.difficulty, 0, int(stage_.missions.size()) - 1)];
}

int World::spawn(const std::string& name, Side side, int level, float x, float y) {
    const UnitData* d = data_.unit(name);
    if (!d) return -1;
    Kind kind = side == Side::Player ? Kind::Npc : Kind::Enemy;
    Unit* u = spawn_mobile(kind, side, *d, level, x, y);
    return u ? u->id : -1;
}

int World::summon_mercenary(const std::string& name) {
    Unit* h = get(hero_);
    const UnitData* d = data_.unit(name);
    if (!h || h->state == State::Dead || !d || d->type != "mercenary" || get(merc_)) return -1;
    auto [cx, cy] = grid_.nearest_free(grid_.cell_of(h->x, h->y).first, grid_.cell_of(h->x, h->y).second);
    auto [x, y] = grid_.center_of(cx, cy);
    Unit* m = spawn_mobile(Kind::Mercenary, Side::Player, *d, h->level, x, y);
    merc_ = m->id;
    push(Event::Effect, m->id, 0, x, y, "rebirth");
    return m->id;
}

int World::regen_boss() {
    // ObjectManager::RegenBoss: у выхода из святилища зверей, взгляд как у святилища, полное HP.
    const Mission* m = mission();
    Unit* holy = get(enemy_holy_);
    const UnitData* d = m ? data_.unit(m->boss) : nullptr;
    if (!d || !holy || holy->state == State::Dead || get(boss_)) return -1;
    auto [x, y] = create_pos(*holy);
    Unit* b = spawn_mobile(Kind::Boss, Side::Enemy, *d, boss_level_, x, y);
    b->dir = holy->dir;
    boss_ = b->id;
    boss_regen_t_ = boss_level_ * kBossRegenPerLevel + kBossRegenBase;
    push(Event::Respawn, b->id, 0, x, y);
    return b->id;
}

void World::update_boss_regen(float dt) {
    // ObjectManager::Update: пока босс на поле (и его труп не убран), таймер держится на уровень*2 + 10 с,
    // потом идёт обратный отсчёт.
    if (!setup_.waves) return;
    if (get(boss_)) {
        boss_regen_t_ = boss_level_ * kBossRegenPerLevel + kBossRegenBase;
        return;
    }
    const Mission* m = mission();
    if (!m || m->boss.empty()) return;
    boss_regen_t_ -= dt;
    if (boss_regen_t_ <= 0) regen_boss();
}

void World::give_boss_exp(const Unit& dead) {
    // AttackableUnit::ReturnExpToBoss: гибель нашего юнита (любая) в радиусе поиска живого босса;
    // опыт юнита с множителем сложности (PlayManager+0x14), за башню — её опыт без множителя.
    Unit* b = get(boss_);
    if (!b || b->state == State::Dead || dist(b->x, b->y, dead.x, dead.y) > kScanRadius) return;
    float mul = kBossExpMul[setup_.infinity ? 2 : std::clamp(setup_.difficulty, 0, 2)];
    boss_exp_ += dead.kind == Kind::Tower ? dead.exp_reward : int(dead.exp_reward * mul);
    // AttackableUnit::AddExp: уровень за уровнем, каждый раз полное HP/MP.
    while (boss_exp_ >= exp_next(boss_level_)) {
        boss_exp_ -= exp_next(boss_level_);
        ++boss_level_;
        if (auto* d = data_.unit(b->unit_id)) setup_from_unit_data(*b, *d, boss_level_);
        b->hp = b->max_hp;
        b->mp = b->max_mp;
        push(Event::LevelUp, b->id, b->level, b->x, b->y, "levelup");
    }
}

void World::spawn_queued(float dt) {
    if (!setup_.waves) return;
    if (npc_queue_.empty() && enemy_queue_.empty()) {
        regen_timer_ += dt;
        if (regen_timer_ >= kRegenPeriod) {
            regen_timer_ -= kRegenPeriod;
            spawn_wave();
        }
        return;
    }
    queue_timer_ += dt;
    if (queue_timer_ < kQueueStep) return;
    queue_timer_ -= kQueueStep;
    // PlayScene::RegenUnit: уровень = прибавка волны + start_level стадии - 1.
    int level = wave_unit_level_ + stage_.start_level - 1;
    if (!npc_queue_.empty()) {
        int id = npc_queue_.front();
        npc_queue_.erase(npc_queue_.begin());
        Unit* holy = get(player_holy_);
        const UnitData* d = data_.unit(id);
        if (holy && holy->state != State::Dead && d) {
            // twinflower выходит парой.
            int n = d->name == "twinflower" ? 2 : 1;
            for (int i = 0; i < n; ++i) {
                int alive = 0;
                for (auto& u : units_) alive += u.kind == Kind::Npc && !u.removed;
                if (alive >= kMaxNpc) break;
                auto [x, y] = create_pos(*holy);
                spawn_mobile(Kind::Npc, Side::Player, *d, level, x, y);
            }
        }
    }
    if (!enemy_queue_.empty()) {
        int id = enemy_queue_.front();
        enemy_queue_.erase(enemy_queue_.begin());
        Unit* holy = get(enemy_holy_);
        const UnitData* d = data_.unit(id);
        if (holy && holy->state != State::Dead && d)
            for (int i = 0; i < (stampede_ ? 2 : 1); ++i) {
                auto [x, y] = create_pos(*holy);
                spawn_mobile(Kind::Enemy, Side::Enemy, *d, level, x, y);
            }
        // Стадо кончается, когда вышел последний зверь волны.
        if (enemy_queue_.empty()) stampede_ = false;
    }
}

void World::order_move(float x, float y) {
    Unit* h = get(hero_);
    if (!h || h->state == State::Dead) return;
    h->has_order = true;
    h->forced_target = false;
    h->target = -1;
    h->order_x = x;
    h->order_y = y;
    h->repath_t = 0;
}

void World::order_attack(int unit_id) {
    Unit* h = get(hero_);
    Unit* t = get(unit_id);
    if (!h || !t || h->state == State::Dead || !is_enemy_of(h->side, t->side) || t->state == State::Dead) return;
    h->has_order = false;
    h->forced_target = true;
    h->target = unit_id;
    h->repath_t = 0;
}

int World::hero_exp_next() const {
    // AttackableUnit::CalcExp: ((L+2)*7)^2 - ((L+1)*7)^2 = 49 * (2L + 3).
    const Unit* h = unit(hero_);
    return exp_next(h ? h->level : setup_.hero_level);
}

bool World::in_reach(const Unit& u, const Unit& t) const {
    // AttackableUnit::CheckAttackRadius: дистанция <= (размер цели + свой размер)/2 + дальность.
    float reach = (u.size + t.size) * 0.5f + u.range;
    return dist(u.x, u.y, t.x, t.y) <= reach;
}

void World::find_target(Unit& u) {
    if (u.forced_target) {
        Unit* t = get(u.target);
        if (t && t->state != State::Dead) return;
        u.forced_target = false;
    }
    float radius = u.kind == Kind::Tower ? u.range + u.size : kScanRadius;
    if (u.kind == Kind::Mercenary) radius *= kMercScanMul;
    int best = -1;
    float best_d = 1e9f;
    for (auto& t : units_) {
        if (t.removed || t.state == State::Dead || !is_enemy_of(u.side, t.side) || t.max_hp <= 0) continue;
        float d = dist(u.x, u.y, t.x, t.y) - t.size * 0.5f;
        if (d <= radius && d < best_d) best_d = d, best = t.id;
    }
    if (best < 0 && (u.kind == Kind::Npc || u.kind == Kind::Enemy || u.kind == Kind::Boss)) {
        // Enemy/Npc::FindTarget: нет никого рядом — идти на вражеское святилище.
        // Наёмник (Mercenary::FindTarget) святилище не ищет — держится героя.
        best = u.side == Side::Player ? enemy_holy_ : player_holy_;
    }
    u.target = best;
}

void World::move_towards(Unit& u, float gx, float gy, float dt) {
    u.repath_t -= dt;
    if (u.repath_t <= 0 || dist(gx, gy, u.path_goal_x, u.path_goal_y) > 24.f || u.path_i >= u.path.size()) {
        u.repath_t = 1.0f;
        u.path_goal_x = gx;
        u.path_goal_y = gy;
        u.path.clear();
        u.path_i = 0;
        auto cells = grid_.find_path(grid_.cell_of(u.x, u.y), grid_.cell_of(gx, gy));
        // Сглаживание: оставляем только точки, которые не видно напрямую.
        float px = u.x, py = u.y;
        for (size_t i = 0; i < cells.size(); ++i) {
            auto [cx, cy] = grid_.center_of(cells[i].first, cells[i].second);
            bool last = i + 1 == cells.size();
            if (!last) {
                auto [nx, ny] = grid_.center_of(cells[i + 1].first, cells[i + 1].second);
                if (grid_.line_free(px, py, nx, ny)) continue;
            }
            u.path.push_back({cx, cy});
            px = cx, py = cy;
        }
        if (!u.path.empty() && !grid_.blocked(grid_.cell_of(gx, gy).first, grid_.cell_of(gx, gy).second))
            u.path.back() = {gx, gy};
    }
    if (u.path_i >= u.path.size()) {
        u.state = State::Idle;
        return;
    }
    auto [wx, wy] = u.path[u.path_i];
    float d = dist(u.x, u.y, wx, wy);
    float step = u.speed * dt;
    if (d <= step) {
        u.x = wx, u.y = wy;
        ++u.path_i;
    } else {
        u.x += (wx - u.x) / d * step;
        u.y += (wy - u.y) / d * step;
    }
    if (d > 0.01f) u.dir = std::atan2(wy - u.y, wx - u.x);
    u.state = State::Move;
}

void World::fire(Unit& u) {
    // AttackableUnit::Attack: body бьёт сразу, остальное создаёт Weapon.
    Unit* t = get(u.target);
    if (!t || t->state == State::Dead) return;
    const WeaponData* w = u.weapon;
    if (w && !w->start_sound.empty()) push(Event::Sound, u.id, 0, u.x, u.y, w->start_sound);
    push(Event::Shot, u.id, t->id, u.x, u.y);
    if (!w || w->delivery == Delivery::Body) {
        if (w && w->attack == AttackType::Splash) {
            // Вокруг себя, радиус option; урон без атакующего — без крита и вампиризма.
            damage_radius(u.side, u.x, u.y, u.option, u.power, w, nullptr);
        } else {
            undergo(&u, *t, u.power, w ? w->damage_effect_name : std::string("hit"));
        }
        if (w && !w->end_sound.empty()) push(Event::Sound, t->id, 0, t->x, t->y, w->end_sound);
        return;
    }
    float reach = u.size * 0.5f + u.range;  // Weapon+0xb0
    if (w->delivery == Delivery::Line) {
        Beam b;
        b.id = next_beam_++;
        b.owner = u.id;
        b.target = t->id;
        b.side = u.side;
        b.weapon = w;
        b.x0 = u.x, b.y0 = u.y, b.x1 = t->x, b.y1 = t->y;
        b.duration = u.option * 0.1f;  // Weapon::SetStatus: option * 100 мс
        b.tick = 0.1f;                 // +0xa8 = -100: первый удар сразу
        b.damage = u.power;
        beams_.push_back(b);
        u.beam = b.id;
        return;
    }
    Projectile p;
    p.id = next_proj_++;
    p.owner = u.id;
    p.target = t->id;
    p.side = u.side;
    p.weapon = w;
    p.sx = p.x = u.x;
    p.sy = p.y = u.y;
    p.sz = p.z = u.kind == Kind::Tower ? 40.f : kUnitHeight;
    p.tx = t->x, p.ty = t->y, p.tz = kUnitHeight;
    p.speed = float(std::max(1, w->speed));
    p.damage = u.power;
    p.option = u.option;
    p.reach = reach;
    if (w->delivery == Delivery::Effect) {
        // Эффект в точке цели: урон сразу (Weapon::SetStatus, case 6).
        p.x = p.tx, p.y = p.ty;
        weapon_hit(p, &u);
        return;
    }
    if (w->delivery == Delivery::Drop) {
        // Свободный параметр: падает на цель сверху (точное смещение старта в SetStatus не разобрано).
        p.sx = p.x = t->x - 40.f, p.sy = p.y = t->y - 40.f, p.sz = p.z = 240.f;
    }
    if (w->attack == AttackType::Piercing) {
        // Weapon::SetStatus: конец пути = старт + (цель - старт) * (option / длина + 1) — на option дальше цели.
        float len = std::max(1.f, dist(p.sx, p.sy, p.tx, p.ty));
        float k = p.option / len + 1.f;
        p.tx = p.sx + (p.tx - p.sx) * k;
        p.ty = p.sy + (p.ty - p.sy) * k;
        p.target = -1;
        p.pierce_x = p.x, p.pierce_y = p.y;
    }
    projectiles_.push_back(p);
}

void World::undergo(Unit* attacker, Unit& t, int damage, const std::string& effect) {
    // AttackableUnit::UndergoAttack: урон минус броня (щит — вдвое), не меньше 1; вампиризм атакующего.
    if (t.state == State::Dead || t.max_hp <= 0) return;
    int dmg = damage - t.armor;
    // Boss::UndergoAttack: недавний урон (без учёта щита) — повод отступить.
    if (t.kind == Kind::Boss) t.boss_damage += float(std::max(1, dmg));
    if (has_buff(t, BuffType::Shield)) dmg /= 2;
    dmg = std::max(1, dmg);
    t.hp -= dmg;
    push(Event::Hit, t.id, dmg, t.x, t.y, effect.empty() ? std::string("hit") : effect);
    bool mobile = t.kind == Kind::Hero || t.kind == Kind::Npc || t.kind == Kind::Enemy || t.kind == Kind::Mercenary;
    if (attacker && attacker->lifesteal > 0 && attacker->state != State::Dead && mobile) {
        attacker->hp = std::min(attacker->max_hp, attacker->hp + attacker->lifesteal * dmg / 100);
        push(Event::Effect, attacker->id, 0, attacker->x, attacker->y, "blood");
    }
    if (t.hp <= 0) {
        t.hp = 0;
        kill(t, attacker);
    }
}

void World::damage_target(Unit* owner, Unit& t, int damage, const WeaponData* w) {
    // Weapon::DamageTarget: крит (шанс critical %, урон x1.5) только у снарядов и лучей.
    if (owner && owner->state != State::Dead && owner->critical > 0 && int(rng_() % 100) < owner->critical) {
        damage = int(damage * kCritMul);
        push(Event::Crit, t.id, damage, t.x, t.y, "critical");
    }
    undergo(owner, t, damage, w ? w->damage_effect_name : std::string());
    if (w && !w->end_sound.empty()) push(Event::Sound, t.id, 0, t.x, t.y, w->end_sound);
}

void World::damage_radius(Side side, float x, float y, float r, int damage, const WeaponData* w,
                          std::vector<int>* hit) {
    // ObjectManager::DamageToRadius: все враги, чей край в радиусе; без атакующего (ни крита, ни вампиризма).
    // hit — уже задетые этим оружием, повторно не бьются.
    std::vector<int> victims;
    for (auto& t : units_)
        if (!t.removed && t.state != State::Dead && t.max_hp > 0 && is_enemy_of(side, t.side) &&
            dist(x, y, t.x, t.y) <= r + t.size * 0.5f &&
            !(hit && std::find(hit->begin(), hit->end(), t.id) != hit->end()))
            victims.push_back(t.id);
    for (int id : victims) {
        if (hit) hit->push_back(id);
        if (Unit* t = get(id)) undergo(nullptr, *t, damage, w ? w->damage_effect_name : std::string());
    }
}

void World::weapon_hit(Projectile& p, Unit* owner) {
    // Weapon::Damage по attack_type, затем Weapon::AddAttributeTarget по всем задетым.
    const WeaponData* w = p.weapon;
    if (w && !w->end_effect_name.empty()) push(Event::Effect, -1, 0, p.x, p.y, w->end_effect_name);
    switch (w ? w->attack : AttackType::Single) {
    case AttackType::Single:
    case AttackType::Jump:
        if (Unit* t = get(p.target); t && t->state != State::Dead) {
            p.hit.push_back(t->id);
            damage_target(owner, *t, p.damage, w);
        }
        break;
    case AttackType::Piercing:
        damage_radius(p.side, p.x, p.y, 8.f, p.damage, w, &p.hit);
        break;
    case AttackType::Splash:
        damage_radius(p.side, p.tx, p.ty, p.option, p.damage, w, &p.hit);
        if (w && !w->end_sound.empty()) push(Event::Sound, -1, 0, p.tx, p.ty, w->end_sound);
        break;
    case AttackType::Round:
        damage_radius(p.side, p.tx, p.ty, p.reach, p.damage, w, &p.hit);
        break;
    }
    add_attributes(w, p.option, p.hit);
}

void World::add_attributes(const WeaponData* w, float option, const std::vector<int>& hit) {
    // Weapon::AddAttributeTarget: не действует на босса и святилища.
    if (!w || w->attr == Attribute::None || w->attr == Attribute::Return) return;
    for (int id : hit) {
        Unit* u = get(id);
        if (!u || u->state == State::Dead || u->kind == Kind::Boss || u->kind == Kind::Holy) continue;
        switch (w->attr) {
        case Attribute::Stun:  // сплэш оглушает на 2 с, остальное — на option с
            add_buff(*u, BuffType::Stun, 0, w->attack == AttackType::Splash ? 2.f : option);
            push(Event::Effect, u->id, 0, u->x, u->y, "stun");
            break;
        case Attribute::Slow:
            add_buff(*u, BuffType::Slow, 50, option);
            break;
        case Attribute::Poison:  // option урона в секунду, 10 с
            add_buff(*u, BuffType::Poison, int(option), 10.f);
            push(Event::Effect, u->id, 0, u->x, u->y, "poison");
            break;
        default:
            break;
        }
    }
}

void World::add_buff(Unit& u, BuffType type, int value, float time) {
    for (auto& b : u.buffs)
        if (b.type == type) {
            b.time = std::max(b.time, time);
            b.value = value;
            return;
        }
    u.buffs.push_back({type, value, time});
}

bool World::has_buff(const Unit& u, BuffType type) const {
    for (auto& b : u.buffs)
        if (b.type == type) return true;
    return false;
}

void World::update_buffs(Unit& u, float dt) {
    // Unit::UpdateBuff + MoveableUnit::PreUpdate: сроки идут по реальному времени; яд — раз в секунду
    // UndergoAttack(броня + value), т.е. ровно value урона.
    for (auto& b : u.buffs) b.time -= dt;
    u.buffs.erase(std::remove_if(u.buffs.begin(), u.buffs.end(), [](auto& b) { return b.time <= 0; }), u.buffs.end());
    for (auto& b : u.buffs)
        if (b.type == BuffType::Poison) {
            u.poison_t += dt;
            if (u.poison_t > 1.f) {
                u.poison_t -= 1.f;
                undergo(nullptr, u, u.armor + b.value, "poison");
            }
            return;
        }
    u.poison_t = 0;
}

void World::kill(Unit& u, Unit* killer) {
    u.state = State::Dead;
    u.state_time = 0;
    u.dead_t = 0;
    u.target = -1;
    u.path.clear();
    push(Event::Death, u.id, 0, u.x, u.y);
    if (u.kind == Kind::Tower || u.kind == Kind::Holy) grid_.block_tiles(int(u.x / map_.tile_w - u.tiles_w * 0.5f),
                                                                         int(u.y / map_.tile_h - u.tiles_h * 0.5f),
                                                                         u.tiles_w, u.tiles_h, false);
    if (u.id == hero_) hero_respawn_ = std::sqrt(float(u.level)) * kHeroRespawnK;
    // Npc/Tower/Hero::SetStatus(DEAD) -> ReturnExpToBoss.
    if (u.side == Side::Player && (u.kind == Kind::Hero || u.kind == Kind::Npc || u.kind == Kind::Mercenary ||
                                   u.kind == Kind::Tower))
        give_boss_exp(u);
    if (u.id == boss_) {
        // Boss::SetStatus(DEAD): счётчик убитых боссов (PlayManager+0x20), эффект "bosskill".
        ++boss_kills_;
        push(Event::Effect, u.id, 0, u.x, u.y, "bosskill");
    }
    // Enemy::SetStatus(DEAD) -> ReturnExpToHero при любой смерти зверя, кто бы (или что бы) ни убил.
    (void)killer;
    if (u.side == Side::Enemy && (u.kind == Kind::Enemy || u.kind == Kind::Boss)) {
        ++kills_;
        // AttackableUnit::ReturnExpToHero: опыт идёт герою, кто бы ни добил, если герой жив и
        // не дальше своего радиуса поиска (300 px). В бесконечном режиме (PlayManager+0x10 = 0) опыт
        // делится на долю n / (n + число стад), где n — длина списка зверей: стадо удваивает зверей.
        Unit* h = get(hero_);
        if (h && h->state != State::Dead && dist(h->x, h->y, u.x, u.y) <= kScanRadius) {
            int exp = u.exp_reward;
            if (const Mission* m = mission(); setup_.infinity && m && !m->enemies.empty()) {
                float n = float(m->enemies.size());
                exp = int(exp * (n / (n + wave_level_)));
            }
            hero_exp_ += exp;
            while (hero_exp_ >= hero_exp_next()) {
                hero_exp_ -= hero_exp_next();
                if (auto* d = data_.unit(h->unit_id)) setup_from_unit_data(*h, *d, h->level + 1);
                h->hp = h->max_hp;
                h->mp = h->max_mp;
                push(Event::LevelUp, h->id, h->level, h->x, h->y, "levelup");
            }
        }
    }
    check_result();
}

void World::check_result() {
    if (result_ != 0) return;
    const Unit* eh = unit(enemy_holy_);
    const Unit* ph = unit(player_holy_);
    if (eh && eh->state == State::Dead) {
        result_ = 1;
        push(Event::Win, -1, 0, eh->x, eh->y);
    } else if (ph && ph->state == State::Dead) {
        result_ = -1;
        push(Event::Lose, -1, 0, ph->x, ph->y);
    }
}

void World::update_unit(Unit& u, float dt) {
    u.state_time += dt;
    if (u.state == State::Dead) {
        u.dead_t += dt;
        if (u.kind != Kind::Holy && u.kind != Kind::Tower && u.kind != Kind::Hero && u.dead_t > u.end_len + 1.5f)
            u.removed = true;
        return;
    }
    // Unit::HealFromTime: раз в секунду восстановление HP/MP.
    u.regen_t += dt;
    if (u.regen_t >= 1.f) {
        u.regen_t -= 1.f;
        u.hp = std::min(u.max_hp, u.hp + u.heal_hp);
        u.mp = std::clamp(u.mp + u.heal_mp, 0, u.max_mp);
        if (u.hp < 0 && u.max_hp > 0) {  // отрицательное восстановление убивает
            u.hp = 0;
            kill(u, nullptr);
            return;
        }
    }
    if (u.kind == Kind::Hero || u.kind == Kind::Npc || u.kind == Kind::Enemy || u.kind == Kind::Mercenary ||
        u.kind == Kind::Boss) {
        // MoveableUnit::PreUpdate: оглушённый стоит, замедленный живёт вдвое медленнее.
        update_buffs(u, dt);
        if (u.state == State::Dead) return;
        if (has_buff(u, BuffType::Stun)) return;
        if (has_buff(u, BuffType::Slow)) dt *= 0.5f;
    }
    if (u.kind == Kind::Boss) u.boss_damage -= u.boss_damage * kBossDamageFade * dt;
    if (u.kind == Kind::Mercenary) {
        // Mercenary::Update: без живого героя наёмник погибает.
        Unit* h = get(hero_);
        if (!h || h->state == State::Dead) {
            u.hp = 0;
            kill(u, nullptr);
            return;
        }
    }
    if (!u.attackable) return;

    u.attack_cd -= dt;
    u.scan_t -= dt;
    if (u.scan_t <= 0) {
        u.scan_t += kScanPeriod;
        // Сканируют все, кроме героя с приказом, босса на пути к святилищу и наёмника, догоняющего героя.
        bool walking = (u.kind == Kind::Hero && u.has_order) ||
                       (u.kind == Kind::Boss && (u.boss_ai == BossAi::HealMove || u.boss_ai == BossAi::BackMove)) ||
                       (u.kind == Kind::Mercenary && u.merc_ai == MercAi::Follow);
        if (!walking) find_target(u);
    }
    Unit* t = get(u.target);
    if (t && (t->state == State::Dead || t->removed)) {
        u.target = -1;
        t = nullptr;
    }

    if (u.state == State::Attack) {
        // Удар наносится по окончании анимации атаки (AttackableUnit::AttackReady).
        if (t) u.dir = std::atan2(t->y - u.y, t->x - u.x);
        if (u.beam >= 0) return;  // ведёт луч: атака длится, пока он жив (статус 5)
        if (u.state_time >= u.attack_len) {
            if (!u.fired) {
                u.fired = true;
                fire(u);
                if (u.beam >= 0) return;
            }
            u.fired = false;
            u.state = State::Idle;
            u.state_time = 0;
            u.attack_cd = u.delay;
        }
        return;
    }

    if (u.kind == Kind::Boss && update_boss_ai(u, dt)) return;
    if (u.kind == Kind::Mercenary && update_merc_ai(u, dt)) return;

    if (u.kind == Kind::Hero && u.has_order) {
        if (dist(u.x, u.y, u.order_x, u.order_y) < 4.f) {
            u.has_order = false;
            u.state = State::Idle;
            u.scan_t = 0;
        } else {
            move_towards(u, u.order_x, u.order_y, dt);
            if (u.state == State::Idle) u.has_order = false;  // недостижимо
        }
        return;
    }

    if (t) {
        if (in_reach(u, *t)) {
            u.dir = std::atan2(t->y - u.y, t->x - u.x);
            if (u.attack_cd <= 0) {
                u.state = State::Attack;
                u.state_time = 0;
            } else if (u.state != State::Idle) {
                u.state = State::Idle;
                u.state_time = 0;
            }
            return;
        }
        if (u.movable) {
            move_towards(u, t->x, t->y, dt);
            return;
        }
    }
    if (u.state != State::Idle) {
        u.state = State::Idle;
        u.state_time = 0;
    }
}

bool World::update_boss_ai(Unit& u, float dt) {
    // Boss::UpdateAI. true — ход сделан режимом, false — обычное поведение зверя (Enemy::Update).
    Unit* holy = get(enemy_holy_);
    if (!holy || holy->state == State::Dead) return false;
    auto set_ai = [&](BossAi ai) {  // Boss::SetAI
        u.boss_ai = ai;
        u.stuck_t = 0;
        if (ai == BossAi::Normal || ai == BossAi::Heal) u.target = -1;
        if (ai == BossAi::BackMove) u.boss_back_t = kBossBackTime;
        u.state = State::Idle;
        u.state_time = 0;
    };
    // Шаг к святилищу; true — путь пройден до конца (MoveableUnit::Move(.., true)). Если путь кончился,
    // а до святилища не дошли, растёт stuck_t.
    auto walk_home = [&](float r) {
        move_towards(u, holy->x, holy->y, dt);
        bool done = u.path_i >= u.path.size();
        if (done && near(*holy, u.x, u.y, r)) return true;
        u.stuck_t = done ? u.stuck_t + dt : 0.f;
        return false;
    };
    float mine = hp_ratio(u), home = hp_ratio(*holy);
    switch (u.boss_ai) {
    case BossAi::Normal:
        // Boss::AINormal: отходит, только если святилищу лучше, чем ему самому.
        if (home > mine) {
            if (mine < kBossHealAt) {
                set_ai(BossAi::HealMove);
                return true;
            }
            if (u.boss_damage > kBossBackAt * u.max_hp) {
                set_ai(BossAi::BackMove);
                u.boss_damage = 0;
                return true;
            }
        }
        return false;
    case BossAi::HealMove:  // Boss::AIHealMove
        if (mine > kBossHealed || home < mine) {
            set_ai(BossAi::Normal);
        } else if (walk_home(kBossHolyNear)) {
            set_ai(BossAi::Heal);
        } else if (u.stuck_t > kStuckTime) {
            u.stuck_t = 0, u.repath_t = 0;  // заново проложить путь
        }
        return true;
    case BossAi::Heal: {
        // Режим 2: стоит у святилища (оно лечит +25 HP раз в 1.5 с) и бьёт только тех, кто в досягаемости.
        if (mine > kBossHealed) {
            set_ai(BossAi::Normal);
            return true;
        }
        if (!near(*holy, u.x, u.y, kBossHolyNear)) {
            set_ai(BossAi::HealMove);
            return true;
        }
        Unit* t = get(u.target);
        bool attack = t && in_reach(u, *t);
        if (attack) u.dir = std::atan2(t->y - u.y, t->x - u.x);
        State next = attack && u.attack_cd <= 0 ? State::Attack : State::Idle;
        if (u.state != next) u.state = next, u.state_time = 0;
        return true;
    }
    case BossAi::BackMove:  // Boss::AIBackMove
        u.boss_back_t -= dt;
        if (u.boss_back_t <= 0 || walk_home(kBossBackNear) || u.stuck_t > kStuckTime) set_ai(BossAi::Normal);
        return true;
    }
    return false;
}

bool World::update_merc_ai(Unit& u, float dt) {
    // Mercenary::AINormal / AIFlow. true — ход сделан, false — обычный бой (Npc::Update).
    Unit* h = get(hero_);
    if (!h) return false;
    if (u.merc_ai == MercAi::Normal) {
        Unit* t = get(u.target);
        float leash = t && t->state != State::Dead ? kMercLeash : kMercNear;
        if (dist(u.x, u.y, h->x, h->y) <= leash) return false;
        u.merc_ai = MercAi::Follow;
        u.target = -1;
    }
    // AIFlow: идёт к герою до конца пути; дошёл и рядом — обратно в бой, сразу поиск цели (SetAI(0)).
    // Свободный параметр: путь ведёт в самого героя, а клетки юниты пока не занимают (Unit::SetDetailMap),
    // поэтому "дошёл" — ещё и вплотную к герою, иначе наёмник толкает его перед собой.
    move_towards(u, h->x, h->y, dt);
    bool done = u.path_i >= u.path.size() || dist(u.x, u.y, h->x, h->y) <= (u.size + h->size) * 0.5f;
    if (done && near(*h, u.x, u.y, kMercNear)) {
        u.merc_ai = MercAi::Normal;
        find_target(u);
    } else if (done) {
        u.repath_t = 0;  // путь кончился, а героя нет рядом — проложить заново
    }
    return true;
}

void World::update_projectiles(float dt) {
    for (size_t i = 0; i < projectiles_.size(); ++i) {
        Projectile& p = projectiles_[i];
        if (!p.alive) continue;
        // Weapon::Update: снаряд с целью доводится до её текущей позиции.
        if (p.target >= 0)
            if (Unit* t = get(p.target); t && t->state != State::Dead) p.tx = t->x, p.ty = t->y;
        float d = dist(p.x, p.y, p.tx, p.ty);
        float step = p.speed * dt;
        bool arrived = d <= step + 1.f;
        if (arrived) p.x = p.tx, p.y = p.ty;
        else {
            p.x += (p.tx - p.x) / d * step;
            p.y += (p.ty - p.y) / d * step;
        }
        // Пробой: по пути каждые 8 px урон в радиусе 8 (Weapon::Update, case 1/5).
        if (p.weapon && p.weapon->attack == AttackType::Piercing)
            while (dist(p.pierce_x, p.pierce_y, p.x, p.y) > 8.f) {
                float l = dist(p.pierce_x, p.pierce_y, p.x, p.y);
                p.pierce_x += (p.x - p.pierce_x) / l * 8.f;
                p.pierce_y += (p.y - p.pierce_y) / l * 8.f;
                damage_radius(p.side, p.pierce_x, p.pierce_y, 8.f, p.damage, p.weapon, &p.hit);
            }
        // Высота: дуга sin(доля пути * pi) * длина * height_rate.
        float total = dist(p.sx, p.sy, p.tx, p.ty);
        float k = total > 1 ? std::clamp(1.f - dist(p.x, p.y, p.tx, p.ty) / total, 0.f, 1.f) : 1.f;
        float arc = p.weapon && p.weapon->curve ? std::sin(k * 3.14159f) * total * p.weapon->height_rate : 0.f;
        p.z = p.sz + (p.tz - p.sz) * k + arc;
        if (!arrived) continue;

        Unit* owner = get(p.owner);
        weapon_hit(p, owner);
        // Прыжок: следующая незадетая цель в 200 px, пока прыжков меньше option.
        if (p.weapon && p.weapon->attack == AttackType::Jump && ++p.jumps < int(p.option)) {
            int next = -1;
            float best = 200.f;
            for (auto& t : units_)
                if (!t.removed && t.state != State::Dead && t.max_hp > 0 && is_enemy_of(p.side, t.side) &&
                    std::find(p.hit.begin(), p.hit.end(), t.id) == p.hit.end() && dist(p.x, p.y, t.x, t.y) < best)
                    best = dist(p.x, p.y, t.x, t.y), next = t.id;
            if (next >= 0) {
                Projectile& q = projectiles_[i];  // weapon_hit мог добавить события, но не снаряды
                q.target = next;
                q.sx = q.x, q.sy = q.y, q.sz = q.z;
                continue;
            }
        }
        projectiles_[i].alive = false;
    }
    projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(), [](auto& p) { return !p.alive; }),
                       projectiles_.end());
}

void World::update_beams(float dt) {
    // Weapon::Update, case 3: луч живёт, пока живы стрелок и цель; раз в 100 мс — DamageTarget.
    for (auto& b : beams_) {
        Unit* o = get(b.owner);
        Unit* t = get(b.target);
        if (!o || !t || o->state == State::Dead || t->state == State::Dead || b.time >= b.duration) {
            b.alive = false;
            if (o && o->beam == b.id) o->beam = -1;
            continue;
        }
        b.x0 = o->x, b.y0 = o->y, b.x1 = t->x, b.y1 = t->y;
        b.time += dt;
        b.tick += dt;
        while (b.tick >= 0.1f && t->state != State::Dead) {
            b.tick -= 0.1f;
            damage_target(o, *t, b.damage, b.weapon);
        }
    }
    beams_.erase(std::remove_if(beams_.begin(), beams_.end(), [](auto& b) { return !b.alive; }), beams_.end());
}

void World::separate(float dt) {
    // Мягкое расталкивание, чтобы толпа не схлопывалась в точку (в оригинале — занятость клеток).
    const float r = 14.f;
    for (size_t i = 0; i < units_.size(); ++i) {
        Unit& a = units_[i];
        if (!a.movable || a.removed || a.state == State::Dead) continue;
        for (size_t j = i + 1; j < units_.size(); ++j) {
            Unit& b = units_[j];
            if (!b.movable || b.removed || b.state == State::Dead) continue;
            float dx = b.x - a.x, dy = b.y - a.y, d = std::hypot(dx, dy);
            if (d >= r) continue;
            if (d < 0.01f) dx = 1, dy = 0, d = 1;
            float push = std::min((r - d) * 0.5f, 60.f * dt);
            float ux = dx / d * push, uy = dy / d * push;
            auto try_move = [&](Unit& u, float mx, float my) {
                auto [cx, cy] = grid_.cell_of(u.x + mx, u.y + my);
                if (!grid_.blocked(cx, cy)) u.x += mx, u.y += my;
            };
            try_move(a, -ux, -uy);
            try_move(b, ux, uy);
        }
    }
}

void World::holy_heal(float dt) {
    // HolyObject::Update + ObjectManager::Update: раз в 1.5 с святилище лечит героя рядом.
    holy_pulse_t_ += dt;
    if (holy_pulse_t_ < kHolyPulse) return;
    holy_pulse_t_ -= kHolyPulse;
    // Святилище зверей так же лечит босса: +25 HP, без MP.
    Unit* eholy = get(enemy_holy_);
    Unit* b = get(boss_);
    if (eholy && b && eholy->state != State::Dead && b->state != State::Dead &&
        dist(b->x, b->y, eholy->x, eholy->y) <= kHolyHealRadius + eholy->size * 0.5f) {
        b->hp = std::min(b->max_hp, b->hp + kHolyHealHp);
        push(Event::Effect, b->id, 0, b->x, b->y, "heal");
    }
    Unit* holy = get(player_holy_);
    Unit* h = get(hero_);
    if (!holy || !h || holy->state == State::Dead || h->state == State::Dead) return;
    if (dist(h->x, h->y, holy->x, holy->y) > kHolyHealRadius + holy->size * 0.5f) return;
    h->hp = std::min(h->max_hp, h->hp + kHolyHealHp);
    h->mp = std::min(h->max_mp, h->mp + kHolyHealMp);
    push(Event::Effect, h->id, 0, h->x, h->y, "heal");
    push(Event::Sound, h->id, 0, h->x, h->y, "effect_hprecorvery");
}

void World::step(float dt) {
    if (result_ != 0) dt *= 0.f;
    time_ += dt;
    spawn_queued(dt);
    update_boss_regen(dt);
    for (size_t i = 0; i < units_.size(); ++i)
        if (!units_[i].removed) update_unit(units_[i], dt);
    update_projectiles(dt);
    update_beams(dt);
    separate(dt);
    holy_heal(dt);

    if (hero_respawn_ > 0 && result_ == 0) {
        hero_respawn_ -= dt;
        if (hero_respawn_ <= 0) {
            hero_respawn_ = 0;
            Unit* h = get(hero_);
            Unit* holy = get(player_holy_);
            if (h && holy) {
                auto [x, y] = create_pos(*holy);
                h->x = x, h->y = y;
                h->hp = h->max_hp;
                h->mp = h->max_mp;
                h->state = State::Idle;
                h->state_time = 0;
                h->has_order = false;
                h->target = -1;
                push(Event::Respawn, h->id, 0, x, y);
            }
        }
    }
    // Мёртвые выпадают из списка, кроме героя (он возрождается) и построек (руины остаются).
    units_.erase(std::remove_if(units_.begin(), units_.end(), [](auto& u) { return u.removed; }), units_.end());
}

}  // namespace pw
