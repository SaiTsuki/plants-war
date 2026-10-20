#include "pw/world.hpp"
#include "pw/tuning.hpp"

#include <algorithm>
#include <cmath>

namespace pw {

namespace {

constexpr float kScanPeriod = 0.5f;     // AttackableUnit::Scan: 500 мс
constexpr float kGuardLeash = 150.f;     // свободный параметр порта: оборона точки — цель не дальше этого (+дальность) от якоря
constexpr float kAimSearch = 260.f, kAimCluster = 100.f;  // свободный параметр порта: умный прицел скиллов героя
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
constexpr float kBossAfterQueue = 2.f;  // 2000 мс
constexpr float kBossFirst = 20.f;      // таймер босса стартует с 20000 мс
constexpr float kBossRegenBase = 10.f, kBossRegenPerLevel = 2.f;  // пока жив: уровень*2000 + 10000 мс
constexpr float kBossHealAt = 0.5f;     // Boss::AINormal: HP < 50 % — идти лечиться
constexpr float kBossBackAt = 0.15f;    // недавний урон > 15 % макс. HP — отступить
constexpr float kBossBackTime = 2.f;    // Boss::SetAI(3): 2000 мс
constexpr float kBossHealed = 0.8f;     // AIHealMove / режим 2: HP > 80 % — обратно в бой
// Повадки зверей (свободный параметр порта, tune::roles): без новых зверей — те же существа с ролями.
enum Role : uint8_t { RoleFlank = 1, RoleKite = 2, RoleRage = 4, RolePack = 8, RoleHunt = 16 };
constexpr float kRageHp = 0.35f, kRageSpeed = 25.f, kRageDelay = -30.f, kRageTime = 10.f;  // ярость: скорость +25 %, задержка −30 %
constexpr float kPackRadius = 150.f, kPackPower = 12.f;  // стая: +12 % атаки за каждого сородича рядом (до трёх)
constexpr float kFlankScan = 1.3f, kHuntScan = 1.3f;     // фланговые и охотники видят дальше
constexpr float kKiteFrac = 0.4f, kKiteTime = 0.5f, kKiteCool = 3.0f, kKiteStep = 70.f;
constexpr float kDefendHeroR = 550.f, kDefendReach = 1400.f;  // герой у святилища зверей — звери в радиусе стягиваются к нему

uint8_t enemy_roles(const UnitData& d) {
    const bool melee = d.range <= 40, ranged = d.range >= 110;
    uint8_t r = 0;
    if (melee && d.speed >= 90) r |= RoleFlank;     // быстрые зубастые бьют слабых и стрелков
    if (ranged && d.armor < 8) r |= RoleKite;       // стрелки отходят, пока перезаряжаются
    if (melee && d.hp >= 250) r |= RoleRage;        // тяжёлые звери звереют при малом HP
    static const char* const kPack[] = {"dog", "madwolf", "mouse", "whitemouse", "boar", "bigboar", "chipmunk", "cat"};
    static const char* const kHunt[] = {"raven", "tiger", "dog", "smartmonkey"};
    for (const char* n : kPack)
        if (d.name == n) r |= RolePack;
    for (const char* n : kHunt)
        if (d.name == n) r |= RoleHunt;
    return r;
}

constexpr float kCaravanFear = 170.f;  // звери ближе — караван стоит
constexpr float kCaravanTowerMargin = 50.f;  // башня достаёт до каравана с запасом — он ждёт
constexpr float kBossHolyNear = 80.f;   // CheckClash со святилищем при лечении
constexpr float kBossBackNear = 100.f;  // ... при отступлении
constexpr float kBossDamageFade = 0.5f; // Boss::Update: урон -= урон * 0.0005 * мс
// AttackableUnit::ReturnExpToBoss: опыт боссу x1 / x1.2 / x1.5 по сложности, в бесконечном режиме x1.5.
constexpr float kBossExpMul[3] = {1.f, 1.2f, 1.5f};
constexpr float kBossSkillFirst = 60.f;  // Boss::InitSkill: 60000 мс до первого скилла
constexpr float kBossSkillDelay = 20.f;  // Boss::Attack: потом раз в 20000 мс
// Скиллы героя (Hero::*, PlayScene::*, AttackableUnit::UndergoAttack).
constexpr float kSkillPrep = 0.15f;      // Hero::SetStatus(6): 150 мс подготовки
constexpr int kSkillMaxLevel = 3;        // PlayScene::UpdateSkillTrayUI: уровень > 2 — полоса заполнена
constexpr int kSkillPointsStart = 1;     // PlayScene::InitStage: PlayManager+0x28 = 1
constexpr float kPassiveTime = 1.f;      // PassiveSkill::AddBuff: бафф на 1000 мс, обновляется каждый кадр
constexpr int kStunEffect = 35;          // Weapon::AddAttributeTarget: AddBuff(stun, .., эффект 0x23 "stun")
constexpr int kPoisonEffect = 65;        // там же: яд — эффект 0x41 ("freeze" в effect_list)
constexpr float kCounterPause = 0.5f;    // UndergoAttack: ответный удар не чаще раза в 500 мс
constexpr float kMultiRoundHit = 8.f;    // Weapon::Update case 9: GetTarget в радиусе 8
// Ответный удар (Attr::Weapon): 6 снарядов из героя в точки на окружности 100 px через 60°.
constexpr float kCounterRing[6][2] = {{100, 0}, {50, 86.6025f}, {-50, 86.6025f}, {-100, 0}, {-50, -86.6025f}, {50, -86.6025f}};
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
    Stats& b = u.base;
    b.max_hp = d.hp + l * d.grow_hp;
    b.max_mp = d.mp + l * d.grow_mp;
    b.speed = float(d.speed + l * d.grow_speed);
    b.power = d.power + l * d.grow_power;
    b.armor = d.armor + l * d.grow_armor;
    b.critical = d.critical + l * d.grow_critical;
    b.delay_ms = float(d.delay + l * d.grow_delay);
    b.range = float(d.range + l * d.grow_range);
    b.heal_hp = d.heal_hp + l * d.grow_heal_hp;
    b.heal_mp = d.heal_mp + l * d.grow_heal_mp;
    if (u.kind == Kind::Hero) {
        // Unit::UpdateUnitData (тип 3): очки характеристик героя из PlayManager+0xe0.
        auto& p = setup_.hero_stats;
        u.meta.power = int(p[0] * 1.4f);
        u.meta.armor = int(p[1] * 1.2f);
        u.meta.speed = float(int(p[2] * 3.f));
        u.meta.max_hp = p[3] * 10;
        u.meta.max_mp = int(p[4] * 5.4f);
    }
    u.option = float(d.weapon_option + l * d.weapon_grow_option);
    u.weapon = data_.weapon(d.weapon_id);
    recalc_stats(u);
    u.hp = old_max > 0 ? std::max(1, u.hp * u.max_hp / old_max) : u.max_hp;
    u.mp = std::min(u.mp ? u.mp : u.max_mp, u.max_mp);
    u.exp_reward = d.exp;
    u.attackable = true;
    u.movable = true;
}

void World::recalc_stats(Unit& u) {
    // Unit::UpdateUnitData: уровень + прибавки героя + баффы. Проценты — от значения уровня.
    const Stats& b = u.base;
    const Stats& m = u.meta;
    int power = 0, armor = 0, critical = 0, heal_hp = 0, heal_mp = 0, lifesteal = 0, discount = 0;
    float delay = 0, speed = 0, range = 0;
    for (auto& f : u.buffs) {
        int v = f.value;
        switch (f.type) {
        case Attr::Power: power += b.power * v / 100; break;
        case Attr::Armor: armor += b.armor * v / 100; break;
        case Attr::Critical: critical += v; break;
        case Attr::HpSec: heal_hp += v; break;
        case Attr::MpSec: heal_mp += v; break;
        case Attr::Return: lifesteal += v; break;
        case Attr::Delay: delay += float(v); break;
        case Attr::Speed: speed += float(v); break;
        case Attr::Range: range += float(v); break;
        case Attr::MpDiscount: discount += v; break;
        case Attr::DelayPer: delay += float(int(b.delay_ms) * v / 100); break;
        case Attr::SpeedPer: speed += b.speed * 0.01f * float(v); break;
        case Attr::CriticalPer: critical += b.critical * v / 100; break;
        default: break;
        }
    }
    u.max_hp = b.max_hp + m.max_hp + u.hp_points * 10;
    u.max_mp = b.max_mp + m.max_mp + u.mp_points * 5;
    u.power = b.power + m.power + power;
    u.armor = b.armor + m.armor + armor;
    u.critical = b.critical + critical;
    u.heal_hp = b.heal_hp + heal_hp;
    u.heal_mp = b.heal_mp + heal_mp;
    u.speed = b.speed + m.speed + speed;
    float delay_ms = b.delay_ms + delay;
    // Дальность от баффа — только у стреляющих (оружие не body).
    u.range = b.range + (u.weapon && u.weapon->delivery != Delivery::Body ? range : 0.f);
    // У оружия с атрибутом return option идёт в вампиризм (+0xb8).
    u.lifesteal = lifesteal + (u.weapon && u.weapon->attr == Attribute::Return ? int(u.option) : 0);
    u.mp_discount = discount;
    // Берсерк (0x12): атака x2, броня /2; берсерк-мастер (0x13) ещё и задержка атаки /2.
    if (has_buff(u, Attr::Berserker)) {
        u.power *= 2;
        u.armor /= 2;
    } else if (has_buff(u, Attr::Berserker2)) {
        u.power *= 2;
        delay_ms /= 2;
        u.armor /= 2;
    }
    u.delay = std::max(150.f, delay_ms) / 1000.f;  // нижняя граница 150 мс — как было в M0
    u.hp = std::min(u.hp, u.max_hp);
    u.mp = std::min(u.mp, u.max_mp);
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
    if (const char* sd = std::getenv("PW_SEED")) rng_.seed(unsigned(std::atoi(sd)));  // проверки баланса: разброс по seed
    setup_ = setup;
    units_.clear();
    projectiles_.clear();
    spawned_.clear();
    beams_.clear();
    events_.clear();
    next_id_ = next_proj_ = next_beam_ = 1;
    hero_ = player_holy_ = enemy_holy_ = -1;
    time_ = 0;
    result_ = 0;
    kills_ = 0;
    hero_exp_ = 0;
    hero_respawn_ = 0;
    hero_deaths_ = 0;
    boss_ = merc_ = -1;
    boss_exp_ = boss_kills_ = 0;
    points_.clear();
    obj_t_ = 0;
    caravan_ = -1;
    boss_regen_t_ = kBossFirst;
    boss_skill_ = nullptr;
    boss_skill_t_ = kBossSkillFirst;
    // PlayScene::InitStage: уровни скиллов сброшены, одно очко навыка.
    skills_ = {};
    skill_points_ = kSkillPointsStart;
    {
        auto ids = data_.hero_skills(setup.hero_unit_id);
        for (size_t i = 0; i < ids.size() && i < skills_.size(); ++i) {
            skills_[i].skill = data_.skill(ids[i]);
            // PlayScene::InitStage: полная перезарядка = delay * 1000 мс, остаток 0.
            if (skills_[i].skill) skills_[i].cd_full = float(skills_[i].skill->delay);
        }
    }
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
    // Карты порта: лес (слой земли 2) непроходим целиком, а деревья стоят только по краям дорог.
    if (!map_.ground.empty())
        for (int y = 0; y < map_.h; ++y)
            for (int x = 0; x < map_.w; ++x)
                if (map_.ground[y * map_.w + x] == 2) grid_.block_tiles(x, y, 1, 1);

    if (const UnitData* hd = data_.unit(setup.hero_unit_id)) {
        auto [x, y] = create_pos(*get(player_holy_));
        if (Unit* h = spawn_mobile(Kind::Hero, Side::Player, *hd, setup.hero_level, x, y)) hero_ = h->id;
    }

    setup_objective();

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
    // Ближайшая свободная область 2×2 клетки (юнит 1×1 тайл), по препятствиям и занятости; нет — как есть.
    int bx = int(std::floor(x / Grid::kCell)) - 1, by = int(std::floor(y / Grid::kCell)) - 1;
    for (int rr = 0; rr < 6; ++rr)
        for (int oy = -rr; oy <= rr; ++oy)
            for (int ox = -rr; ox <= rr; ++ox)
                if ((std::abs(ox) == rr || std::abs(oy) == rr) && grid_.area_free(bx + ox, by + oy, 2, 2, 0))
                    return {float(bx + ox + 1) * Grid::kCell, float(by + oy + 1) * Grid::kCell};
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
    u.foot = std::max(u.tiles_w, u.tiles_h) * std::max(1, map_.tile_w / Grid::kCell);  // SetObjectInfo: тайлы·2
    anchor(u);
    u.dir = side == Side::Player ? -0.785f : 2.356f;
    u.attack_len = res_.animation_length(u.models.front(), "attack");
    u.end_len = res_.animation_length(u.models.front(), "end");
    if (u.attack_len <= 0) u.attack_len = 0.4f;
    u.scan_t = std::uniform_real_distribution<float>(0, kScanPeriod)(rng_);
    if (kind == Kind::Enemy && tune::roles()) {
        u.role = enemy_roles(d);
        // Большие карты: часть волны идёт на святилище не напрямик, а через площадку — волны расходятся по дорогам.
        if (!map_.spots.empty()) {
            int k = int(rng_() % (map_.spots.size() + 1));
            u.waypoint = k < int(map_.spots.size()) ? k : -1;
        }
    }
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
    // PlayScene::RegenUnit: в бесконечном режиме (PlayManager+0x10 = 0) обычная волна при wave_level > 0
    // дописывает в очередь копии её первых wave_level зверей.
    if (setup_.infinity && !stampede_ && wave_level_ > 0) {
        size_t n = std::min(enemy_queue_.size(), size_t(wave_level_));
        for (size_t i = 0; i < n; ++i) enemy_queue_.push_back(enemy_queue_[i]);
    }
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

int World::summon_mercenary(int unit_id) {
    const UnitData* d = data_.unit(unit_id);
    return d ? summon_mercenary(d->name) : -1;
}

int World::effect_id(const char* name) const {
    const EffectData* e = data_.effect(name);
    return e ? e->id : 0;
}

float World::item_cooldown(int item_id) const {
    auto it = item_cd_.find(item_id);
    return it == item_cd_.end() ? 0.f : it->second;
}

std::string World::use_item(const ItemData& it, int owned) {
    // Inventory::UseItem: нет штук — молча; идёт перезарядка — "inventory_time".
    if (owned < 1) return "no_item";
    if (item_cooldown(it.id) > 0) return "inventory_time";
    if (result_ != 0) return "error_use_item";
    Unit* h = get(hero_);
    bool dead = !h || h->state == State::Dead;
    // Без живого героя годится только свиток возрождения.
    if (dead && it.type != ItemType::RegenHero) return "error_use_item";
    auto elixir_busy = [&] {
        return item_t_.delay_up > 0 || item_t_.speed_up > 0 || item_t_.critical_up > 0 || item_t_.skill_up > 0;
    };
    auto heal = [&](int hp, int mp) {
        // AttackableUnit::HealHP/HealMP, эффект "heal", звук "effect_potion".
        h->hp = std::min(h->max_hp, h->hp + hp);
        h->mp = std::min(h->max_mp, h->mp + mp);
        push(Event::Effect, h->id, 0, h->x, h->y, "heal");
        push(Event::Sound, h->id, 0, h->x, h->y, "effect_potion");
    };
    auto npcs_alive = [&] {
        int n = 0;
        for (auto& u : units_) n += u.kind == Kind::Npc && !u.removed && u.state != State::Dead;
        return n;
    };
    switch (it.type) {
    case ItemType::HpPotion: heal(it.value, 0); break;
    case ItemType::MpPotion: heal(0, it.value); break;
    case ItemType::AllPotion: heal(it.value, it.value); break;
    case ItemType::RegenHero:
        // Hero+0x248 = 0: возрождение на следующем кадре.
        if (!dead || !h) return "error_use_item";
        hero_respawn_ = 1e-4f;
        break;
    case ItemType::RegenNpc:
        // PlayScene::RegenUnit (флаг +6): весь отряд сразу в очередь выхода, без волны зверей.
        for (int id : setup_.unit_tray) npc_queue_.push_back(id);
        break;
    case ItemType::Recall: {
        // Герой — к выходу из своего святилища, приказ сброшен, эффект "rebirth".
        Unit* holy = get(player_holy_);
        if (!holy) return "error_use_item";
        auto [x, y] = create_pos(*holy);
        place(*h, x, y);
        h->has_order = false;
        h->target = -1;
        h->skill_slot = -1;
        h->skill_phase = SkillPhase::None;
        h->state = State::Idle;
        h->state_time = 0;
        push(Event::Effect, h->id, 0, x, y, "rebirth");
        break;
    }
    case ItemType::ShortSkill: item_t_.short_skill = 10.f; break;  // PlayManager+0x34 = 10000 мс
    case ItemType::Mercenary:
        if (get(merc_)) return "already_use_mercenary";
        if (summon_mercenary(it.value) < 0) return "error_use_item";
        break;
    case ItemType::ClearPotion:
        // Hero::ClearBadEffect: снять замедление, оглушение и яд (маска 0x2018000).
        h->buffs.erase(std::remove_if(h->buffs.begin(), h->buffs.end(), [](const Buff& b) {
                           return b.type == Attr::Slow || b.type == Attr::Stun || b.type == Attr::Poison;
                       }), h->buffs.end());
        push(Event::Effect, h->id, 0, h->x, h->y, "heal");
        push(Event::Sound, h->id, 0, h->x, h->y, "effect_potion");
        break;
    case ItemType::DelayUp:
    case ItemType::SpeedUp:
    case ItemType::CriticalUp:
    case ItemType::SkillUp: {
        // Эликсиры не складываются: пока действует любой — "already_use_potion".
        if (elixir_busy()) return "already_use_potion";
        float& t = it.type == ItemType::DelayUp ? item_t_.delay_up
                 : it.type == ItemType::SpeedUp ? item_t_.speed_up
                 : it.type == ItemType::CriticalUp ? item_t_.critical_up : item_t_.skill_up;
        t = float(it.value);
        break;
    }
    case ItemType::ExpUp: item_t_.exp_up = float(it.value); break;
    case ItemType::TowerUp: {
        bool towers = false;
        for (auto& u : units_) towers |= u.kind == Kind::Tower && u.side == Side::Player && u.state != State::Dead;
        if (!towers) return "no_tower";
        item_t_.tower_up = float(it.value);
        break;
    }
    case ItemType::NpcLvUp:
        // ObjectManager::UpgradeNpc: живым союзникам +1 уровень, эффект "npclvup".
        if (!npcs_alive()) return "no_npc";
        for (auto& u : units_)
            if (u.kind == Kind::Npc && !u.removed && u.state != State::Dead)
                if (const UnitData* d = data_.unit(u.unit_id)) {
                    setup_from_unit_data(u, *d, u.level + 1);
                    push(Event::Effect, u.id, 0, u.x, u.y, "npclvup");
                }
        break;
    case ItemType::HealNpc:
        // ObjectManager::RepairNpc: живым союзникам value % от макс. HP.
        if (!npcs_alive()) return "no_npc";
        for (auto& u : units_)
            if (u.kind == Kind::Npc && !u.removed && u.state != State::Dead) {
                u.hp = std::min(u.max_hp, u.hp + u.max_hp * it.value / 100);
                push(Event::Effect, u.id, 0, u.x, u.y, "heal");
            }
        break;
    case ItemType::Build: {
        // Пушка "mushroom_tower": клетка героя + (0, −2) тайла, повёрнутые взглядом героя (модель смотрит
        // вдоль −Y); место 2×2 тайла (CheckClashArea 4×4 детальных клетки) должно быть свободно.
        const TowerData* td = data_.tower("mushroom_tower");
        if (!td) return "error_use_item";
        int tx = int(float(int(h->x / map_.tile_w)) + 2.f * std::cos(h->dir));
        int ty = int(float(int(h->y / map_.tile_h)) + 2.f * std::sin(h->dir));
        if (!grid_.area_free(tx * 2, ty * 2, 4, 4, 0)) return "no_tower_area";  // препятствия и юниты
        Unit& u = add_unit(Kind::Tower, Side::Player, td->name);
        u.x = (tx + u.tiles_w * 0.5f) * map_.tile_w;
        u.y = (ty + u.tiles_h * 0.5f) * map_.tile_h;
        u.dir = h->dir;
        grid_.block_tiles(tx, ty, u.tiles_w, u.tiles_h);
        setup_from_tower(u, *td);
        if (!u.models.empty()) u.attack_len = res_.animation_length(u.models.back(), "attack");
        push(Event::Effect, u.id, 0, u.x, u.y, "rebirth");
        break;
    }
    default: return "error_use_item";
    }
    // PlayManager::UseItemOwn: перезарядка = time предмета.
    item_cd_[it.id] = it.time;
    return "";
}

void World::update_item_buffs(float dt) {
    // PlayScene::UpdateItem: перезарядка предметов.
    for (auto& [id, t] : item_cd_) t = t - dt > 1e-4f ? t - dt : 0.f;  // в оригинале — целые мс
    // PlayScene::UpdateSkill: пока действует "Cool Time Zero", перезарядка скиллов — ноль.
    if (item_t_.short_skill > 0) {
        item_t_.short_skill = std::max(0.f, item_t_.short_skill - dt);
        for (auto& k : skills_)
            if (k.skill && k.skill->active) k.cd = 0;
    }
    // ObjectManager::UpdateTower: свои башни под баффом "towerup" (Power 0 — только эффект, 500 мс).
    if (item_t_.tower_up > 0) {
        item_t_.tower_up = std::max(0.f, item_t_.tower_up - dt);
        for (auto& u : units_)
            if (u.kind == Kind::Tower && u.side == Side::Player && !u.removed && u.state != State::Dead)
                add_buff(u, Attr::Power, 0, 0.5f, effect_id("towerup"));
    }
    // Hero::Update: у мёртвого героя эликсиры и свиток опыта сгорают.
    Unit* h = get(hero_);
    if (!h || h->state == State::Dead) {
        item_t_.delay_up = item_t_.speed_up = item_t_.critical_up = item_t_.skill_up = item_t_.exp_up = 0;
        return;
    }
    // Hero::UpdateBuffItem: пока таймер идёт, бафф на 1000 мс обновляется каждый кадр.
    struct { float* t; Attr a; int v; const char* fx; } list[] = {
        {&item_t_.delay_up, Attr::DelayPer, -50, "delayup"},
        {&item_t_.speed_up, Attr::SpeedPer, 50, "speedup"},
        {&item_t_.critical_up, Attr::CriticalPer, 50, "criticalup"},
        {&item_t_.skill_up, Attr::MpDiscount, 50, "skillup"},
        {&item_t_.exp_up, Attr::ExpDouble, 100, "expup"},
    };
    for (auto& b : list)
        if (*b.t > 0) {
            *b.t = std::max(0.f, *b.t - dt);
            add_buff(*h, b.a, b.v, 1.f, effect_id(b.fx));
        }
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
    // Boss::InitSkill — только при первом создании объекта босса; таймер скилла переживает возрождения.
    if (!boss_skill_) boss_skill_ = data_.skill(data_.boss_skill(d->id));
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
    // PlayScene::RegenUnit: после второй волны (PlayManager+0x2c == 2) с пустой очередью зверей
    // таймер босса не больше 2000 мс.
    if (wave_count_ == 3 && enemy_queue_.empty() && boss_regen_t_ > kBossAfterQueue) boss_regen_t_ = kBossAfterQueue;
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
                Unit* n = spawn_mobile(Kind::Npc, Side::Player, *d, level, x, y);
                if (n && rally_set_) {  // точка сбора: сходятся с боем, а не бегут к чужому святилищу поодиночке
                    n->cmd = Cmd::AttackMove, n->has_order = true;
                    n->order_x = rally_x_, n->order_y = rally_y_;
                }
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
    if (h->skill_phase == SkillPhase::Approach) h->skill_slot = -1, h->skill_phase = SkillPhase::None;
    h->has_order = true;
    h->hold = false;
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
    if (h->skill_phase == SkillPhase::Approach) h->skill_slot = -1, h->skill_phase = SkillPhase::None;
    h->has_order = false;
    h->hold = false;
    h->forced_target = true;
    h->target = unit_id;
    h->repath_t = 0;
}

void World::order_hold() {
    Unit* h = get(hero_);
    if (!h || h->state == State::Dead) return;
    if (h->skill_phase == SkillPhase::Approach) h->skill_slot = -1, h->skill_phase = SkillPhase::None;
    h->has_order = false;  // Hero::SetCommand сбрасывает пути
    h->forced_target = false;
    h->target = -1;
    h->hold = true;
    h->stepping = false;
    if (h->state == State::Move) h->state = State::Idle, h->state_time = 0;
}

int World::order_units(const std::vector<int>& ids, Cmd cmd, float x, float y, int target) {
    std::vector<Unit*> us;
    for (int id : ids)
        if (Unit* u = get(id); u && u->kind == Kind::Npc && u->side == Side::Player && u->state != State::Dead && !u->removed && !u->caravan)
            us.push_back(u);
    if (us.empty()) return 0;
    Unit* foe = get(target);
    if (cmd == Cmd::Focus && (!foe || foe->state == State::Dead || !is_enemy_of(Side::Player, foe->side))) return 0;
    // Слоты строем вокруг точки; ближайшие юниты берут ближайшие к себе слоты — группа не слипается и не перекрещивается.
    float cx = 0, cy = 0, step = 40.f;
    for (auto* u : us) cx += u->x, cy += u->y, step = std::max(step, u->size + 10.f);
    cx /= float(us.size()), cy /= float(us.size());
    int cols = int(std::ceil(std::sqrt(float(us.size())))), rows = (int(us.size()) + cols - 1) / cols;
    std::vector<std::pair<float, float>> slots;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            slots.push_back({x + (float(c) - float(cols - 1) * 0.5f) * step, y + (float(r) - float(rows - 1) * 0.5f) * step});
    std::sort(slots.begin(), slots.end(), [&](auto& a, auto& b) {
        return dist(a.first, a.second, cx, cy) < dist(b.first, b.second, cx, cy);
    });
    std::sort(us.begin(), us.end(), [&](Unit* a, Unit* b) { return dist(a->x, a->y, x, y) < dist(b->x, b->y, x, y); });
    for (size_t i = 0; i < us.size(); ++i) {
        Unit& u = *us[i];
        auto [sx, sy] = slots[i];
        if (cmd == Cmd::Stand || cmd == Cmd::Hold) sx = u.x, sy = u.y;  // стойка без точки: якорь там, где стоит
        auto [fx, fy] = foot_cell(u, sx, sy);
        if (!grid_.area_free(fx, fy, u.foot, u.foot, u.id)) sx = x, sy = y;  // слот занят препятствием — в саму точку
        u.cmd = cmd;
        u.hold = cmd == Cmd::Hold;
        u.forced_target = cmd == Cmd::Focus;
        u.target = cmd == Cmd::Focus ? target : -1;
        u.has_order = cmd == Cmd::Move || cmd == Cmd::AttackMove;
        u.order_x = sx, u.order_y = sy;
        u.repath_t = 0;
        u.scan_t = 0;
        if (cmd == Cmd::Hold || cmd == Cmd::Stand) {
            u.stepping = false;
            if (u.state == State::Move) u.state = State::Idle, u.state_time = 0;
        }
    }
    return int(us.size());
}

int World::hero_exp_next() const {
    // AttackableUnit::CalcExp: ((L+2)*7)^2 - ((L+1)*7)^2 = 49 * (2L + 3).
    const Unit* h = unit(hero_);
    return exp_next(h ? h->level : setup_.hero_level);
}

bool World::in_reach(const Unit& u, const Unit& t) const {
    // AttackableUnit::CheckAttackRadius: дистанция <= (размер цели + свой размер)/2 + дальность.
    // Boss::CheckAttackRadius: со скиллом наготове — дальность скилла.
    float range = u.kind == Kind::Boss && boss_skill_ && boss_skill_t_ <= 0 ? float(boss_skill_->range) : u.range;
    float reach = (u.size + t.size) * 0.5f + range;
    return dist(u.x, u.y, t.x, t.y) <= reach;
}

void World::find_target(Unit& u) {
    if (u.forced_target) {
        Unit* t = get(u.target);
        if (t && t->state != State::Dead) return;
        u.forced_target = false;
        if (u.cmd == Cmd::Focus) u.cmd = Cmd::Stand;
    }
    float radius = u.kind == Kind::Tower ? u.range + u.size : kScanRadius;
    if (u.kind == Kind::Mercenary) radius *= kMercScanMul;
    const bool smart = u.kind == Kind::Enemy && u.role != 0 && tune::roles();
    if (smart && (u.role & RoleFlank)) radius *= kFlankScan;
    if (smart && (u.role & RoleHunt)) radius *= kHuntScan;
    const bool guard = u.kind == Kind::Npc && u.cmd == Cmd::Stand;  // оборона точки: не гоняться за зверями
    int best = -1;
    float best_d = 1e9f;
    for (auto& t : units_) {
        if (t.removed || t.state == State::Dead || !is_enemy_of(u.side, t.side) || t.max_hp <= 0) continue;
        float d = dist(u.x, u.y, t.x, t.y) - t.size * 0.5f;
        if (d > radius) continue;
        if (guard && dist(u.order_x, u.order_y, t.x, t.y) > kGuardLeash + u.range + t.size * 0.5f) continue;
        float score = d;
        if (smart) {
            // Флангеры выбирают слабых (по доле HP) и стрелков; охотники — героя.
            if (u.role & RoleFlank) {
                score *= 0.6f + 0.8f * float(t.hp) / float(std::max(1, t.max_hp));
                if (t.range >= 110.f) score *= 0.6f;
            }
            if ((u.role & RoleHunt) && t.kind == Kind::Hero) score *= 0.4f;
        }
        if (score < best_d) best_d = score, best = t.id;
    }
    // Герой у святилища зверей: звери в радиусе стягиваются к нему (рывок на базу в одиночку наказуем).
    if (best < 0 && u.kind == Kind::Enemy && tune::roles()) {
        const Unit* hero = unit(hero_);
        const Unit* eh = unit(enemy_holy_);
        if (hero && hero->state != State::Dead && eh && dist(hero->x, hero->y, eh->x, eh->y) < kDefendHeroR &&
            dist(u.x, u.y, hero->x, hero->y) < kDefendReach)
            best = hero_;
    }
    // Растение под приказом игрока (cmd != Auto) само на святилище не идёт; под целью миссии — идёт к её точке.
    float gx = 0, gy = 0, gstop = 0;
    const bool goal = best < 0 && !u.caravan && (u.kind == Kind::Npc || u.kind == Kind::Enemy) &&
                      (objective_goal(u, gx, gy, gstop) || (u.kind == Kind::Enemy && waypoint_goal(u, gx, gy, gstop)));
    if (best < 0 && !goal && ((u.kind == Kind::Npc && u.cmd == Cmd::Auto) || u.kind == Kind::Enemy || u.kind == Kind::Boss)) {
        // Enemy/Npc::FindTarget: нет никого рядом — идти на вражеское святилище.
        // Наёмник (Mercenary::FindTarget) святилище не ищет — держится героя.
        best = u.side == Side::Player ? enemy_holy_ : player_holy_;
    }
    u.target = best;
}

bool World::waypoint_goal(Unit& u, float& x, float& y, float& stop) {
    if (u.waypoint < 0 || u.waypoint >= int(map_.spots.size())) return false;
    auto [tx, ty] = map_.spots[u.waypoint];
    x = (float(tx) + 0.5f) * float(map_.tile_w), y = (float(ty) + 0.5f) * float(map_.tile_h);
    stop = 110.f;
    if (dist(u.x, u.y, x, y) < stop) {
        u.waypoint = -1;  // дошёл — дальше на святилище игрока
        return false;
    }
    return true;
}

void World::update_roles(Unit& u) {
    // Стая: +12 % атаки за каждого сородича рядом (до трёх), пересчёт на каждом скане.
    if (u.role & RolePack) {
        int n = 0;
        for (auto& o : units_)
            if (&o != &u && !o.removed && o.state != State::Dead && o.kind == Kind::Enemy && (o.role & RolePack) &&
                dist(o.x, o.y, u.x, u.y) < kPackRadius)
                ++n;
        if (n > 0) add_buff(u, Attr::Power, int(kPackPower) * std::min(n, 3), kScanPeriod * 2.f, 0);
    }
}

void World::setup_objective() {
    // Цель миссии: точки захвата между святилищами, караван и флаг, поправки по сложности.
    Objective& o = stage_.objective;
    const int d = std::clamp(setup_.difficulty, 0, 2);
    if (o.type == ObjType::Survive) o.time += 30.f * float(d);
    if (o.type == ObjType::Capture) o.time += 15.f * float(d);
    if (o.type == ObjType::Boss) o.count += d;
    const Unit* ph = get(player_holy_);
    const Unit* eh = get(enemy_holy_);
    if (!ph || !eh || o.type == ObjType::Destroy) return;
    float dx = eh->x - ph->x, dy = eh->y - ph->y;
    float len = std::max(1.f, std::hypot(dx, dy));
    auto snap = [&](float x, float y) {
        auto [cx, cy] = grid_.cell_of(x, y);
        auto [fx, fy] = grid_.nearest_free(cx, cy);
        return grid_.center_of(fx, fy);
    };
    if (o.type == ObjType::Capture) {
        if (!map_.spots.empty()) {
            // Карта порта: площадки задаёт планировка; из них — самые разнесённые (две) или все.
            std::vector<V2> sp;
            for (auto [tx, ty] : map_.spots) sp.push_back({(tx + 0.5f) * map_.tile_w, (ty + 0.5f) * map_.tile_h});
            if (o.points < int(sp.size())) {
                size_t a = 0, b = 1;
                float best = -1;
                for (size_t i = 0; i < sp.size(); ++i)
                    for (size_t j = i + 1; j < sp.size(); ++j)
                        if (float d = dist(sp[i].x, sp[i].y, sp[j].x, sp[j].y); d > best) best = d, a = i, b = j;
                sp = {sp[a], sp[b]};
            }
            for (auto& v : sp) points_.push_back({v.x, v.y, 110.f, -1});
        } else {
            // Точки на линии между святилищами, прижатые к свободной клетке.
            static const float k3[] = {0.3f, 0.5f, 0.7f}, k2[] = {0.4f, 0.6f};
            for (int i = 0; i < o.points; ++i) {
                float k = o.points == 2 ? k2[i] : k3[i];
                auto [x, y] = snap(ph->x + dx * k, ph->y + dy * k);
                points_.push_back({x, y, 110.f, -1});
            }
        }
    } else if (o.type == ObjType::Escort) {
        // Флаг — у святилища зверей со стороны игрока; караван выходит из своего святилища.
        auto [fx, fy] = snap(eh->x - dx / len * (eh->size * 0.5f + 160.f), eh->y - dy / len * (eh->size * 0.5f + 160.f));
        dest_x_ = fx, dest_y_ = fy;
        auto [x, y] = create_pos(*ph);
        if (Unit* c = spawn_mobile(Kind::Npc, Side::Player, *data_.unit("treeprotector"), stage_.start_level, x, y)) {
            c->caravan = true;
            c->max_hp = c->hp = c->max_hp * 8;  // свободный параметр: караван живучий, но не бессмертный
            c->speed *= 0.5f;                   // и медленный: юниты на этих картах быстрые, а путь короткий
            c->cmd = Cmd::Move;
            c->has_order = true;
            c->order_x = dest_x_, c->order_y = dest_y_;
            caravan_ = c->id;
        }
    }
}

void World::update_objective(float dt) {
    if (result_ != 0 || stage_.objective.type == ObjType::Destroy) return;
    const Objective& o = stage_.objective;
    const Unit* ph = get(player_holy_);
    auto win = [&](float x, float y) {
        result_ = 1;
        push(Event::Win, -1, 0, x, y);
    };
    switch (o.type) {
    case ObjType::Survive:
        obj_t_ += dt;
        if (obj_t_ >= o.time && ph) win(ph->x, ph->y);
        break;
    case ObjType::Boss:
        if (boss_kills_ >= o.count && ph) win(ph->x, ph->y);
        break;
    case ObjType::Capture: {
        // Точка — того, кто один в её круге; спорная и пустая остаются как были.
        int mine = 0;
        for (auto& p : points_) {
            bool pl = false, en = false;
            for (auto& u : units_) {
                if (u.removed || u.state == State::Dead || u.max_hp <= 0 || dist(u.x, u.y, p.x, p.y) > p.r + u.size * 0.5f) continue;
                if (u.side == Side::Player && (u.kind == Kind::Hero || u.kind == Kind::Npc || u.kind == Kind::Mercenary)) pl = true;
                if (u.side == Side::Enemy && (u.kind == Kind::Enemy || u.kind == Kind::Boss)) en = true;
            }
            if (pl && !en) p.owner = 0;
            else if (en && !pl) p.owner = 1;
            mine += p.owner == 0;
        }
        // Большинство точек копит прогресс, иначе он тает вдвое медленнее.
        if (mine * 2 > int(points_.size())) obj_t_ += dt;
        else obj_t_ = std::max(0.f, obj_t_ - dt * 0.5f);
        if (obj_t_ >= o.time && ph) win(ph->x, ph->y);
        break;
    }
    case ObjType::Escort: {
        const Unit* c = get(caravan_);
        if (!c || c->state == State::Dead) {
            result_ = -1;
            push(Event::Lose, -1, 0, dest_x_, dest_y_);
        } else if (dist(c->x, c->y, dest_x_, dest_y_) <= 70.f) {
            win(dest_x_, dest_y_);
        } else {
            // Караван встаёт, когда рядом звери, и идёт дальше, когда их перебили (свободный параметр порта).
            // Башня зверей — тоже опасность: караван ждёт на подходе, пока её не снесут.
            bool danger = false;
            for (auto& u : units_) {
                if (u.removed || u.state == State::Dead || u.side != Side::Enemy) continue;
                float d = dist(u.x, u.y, c->x, c->y);
                if ((u.kind == Kind::Enemy || u.kind == Kind::Boss) && d < kCaravanFear) danger = true;
                if (u.kind == Kind::Tower && d < u.range + kCaravanTowerMargin) danger = true;
            }
            Unit* m = get(caravan_);
            if (danger && m->cmd == Cmd::Move) m->cmd = Cmd::Hold, m->hold = true, m->stepping = false;  // стоит и отбивается
            else if (!danger && m->cmd == Cmd::Hold) m->cmd = Cmd::Move, m->hold = false, m->repath_t = 0;
        }
        break;
    }
    case ObjType::Destroy:
        break;
    }
}

bool World::objective_goal(const Unit& u, float& x, float& y, float& stop) const {
    const bool player = u.side == Side::Player;
    switch (stage_.objective.type) {
    case ObjType::Capture: {
        // Игрок идёт к ближайшей чужой точке (все свои — стоит на ближайшей); звери — к ближайшей не своей.
        const CapPoint* best = nullptr;
        float best_d = 1e9f;
        for (auto& p : points_) {
            if (p.owner == (player ? 0 : 1)) continue;
            float d = dist(u.x, u.y, p.x, p.y);
            if (d < best_d) best_d = d, best = &p;
        }
        if (!best && player)
            for (auto& p : points_)
                if (float d = dist(u.x, u.y, p.x, p.y); d < best_d) best_d = d, best = &p;
        if (!best) return false;  // звери владеют всеми точками — на святилище игрока
        x = best->x, y = best->y, stop = best->r * 0.6f;
        return true;
    }
    case ObjType::Escort: {
        const Unit* c = unit(caravan_);
        if (!c || c->state == State::Dead) return false;
        x = c->x, y = c->y, stop = player ? 90.f : 30.f;  // свои конвоируют, звери нападают
        return true;
    }
    case ObjType::Survive: {
        if (!player) return false;
        const Unit* ph = unit(player_holy_);
        const Unit* eh = unit(enemy_holy_);
        if (!ph || !eh) return false;
        float dx = eh->x - ph->x, dy = eh->y - ph->y, l = std::max(1.f, std::hypot(dx, dy));
        x = ph->x + dx / l * (ph->size * 0.5f + 120.f), y = ph->y + dy / l * (ph->size * 0.5f + 120.f);
        stop = 90.f;
        return true;
    }
    default:
        return false;
    }
}

std::pair<int, int> World::foot_cell(const Unit& u, float x, float y) const {
    // Unit::CalcDetailPos: угол области — позиция минус полразмера, в детальных клетках.
    float half = u.foot * Grid::kCell * 0.5f;
    return {int(std::floor((x - half) / Grid::kCell)), int(std::floor((y - half) / Grid::kCell))};
}

void World::anchor(Unit& u) {
    if (!u.movable || u.anchored) return;
    auto [cx, cy] = foot_cell(u, u.x, u.y);
    u.cell_x = cx, u.cell_y = cy;
    // Unit::SetDetailMap: занято другими — юнит стоит, не держа клеток, до первого шага.
    if (grid_.area_free(cx, cy, u.foot, u.foot, u.id)) {
        grid_.occupy(cx, cy, u.foot, u.foot, u.id);
        u.anchored = true;
    }
}

void World::unanchor(Unit& u) {
    if (u.anchored) grid_.release(u.cell_x, u.cell_y, u.foot, u.foot, u.id);
    u.anchored = false;
}

void World::place(Unit& u, float x, float y) {
    unanchor(u);
    u.x = x, u.y = y;
    u.stepping = false;
    u.local.clear();
    u.path.clear();
    u.path_i = 0;
    anchor(u);
}

MoveResult World::move_towards(Unit& u, float gx, float gy, float dt) {
    // MoveableUnit::Move/NextMovePath/MakeDetailPath: дальний путь — по препятствиям карты, без юнитов;
    // ближний — A* в окне 16×16 детальных клеток вокруг юнита по занятости (чужие юниты — стены), до 4 шагов,
    // потом заново. Шаг: освободить свою область, занять соседнюю; занята — вернуть свою и перестроить путь.
    auto walk = [&](float step) {
        float d = dist(u.x, u.y, u.step_x, u.step_y);
        if (d > 0.01f) u.dir = std::atan2(u.step_y - u.y, u.step_x - u.x);
        if (d <= step) {
            u.x = u.step_x, u.y = u.step_y;
            u.stepping = false;
            return step - d;
        }
        u.x += (u.step_x - u.x) / d * step;
        u.y += (u.step_y - u.y) / d * step;
        return 0.f;
    };
    // Юнита переставили извне (телепорт без place): занятая область осталась на старом месте.
    float half_foot = u.foot * Grid::kCell * 0.5f;
    if (!u.stepping && (!u.anchored || dist(u.x, u.y, u.cell_x * Grid::kCell + half_foot,
                                            u.cell_y * Grid::kCell + half_foot) > Grid::kCell)) {
        unanchor(u);
        anchor(u);
        u.local.clear();
    }
    float step = u.speed * dt;
    if (u.stepping) {
        step = walk(step);
        u.state = State::Move;
        if (u.stepping || step <= 0) return MoveResult::Moving;
    }
    auto goal = foot_cell(u, gx, gy);
    auto cur = std::make_pair(u.cell_x, u.cell_y);
    if (!u.anchored) cur = foot_cell(u, u.x, u.y);
    if (cur == goal) {
        u.state = State::Idle;
        u.wait_t = 0;
        return MoveResult::Arrived;
    }
    // Дальний путь (как раньше: детальная сетка препятствий, сглаживание по прямой видимости).
    u.repath_t -= dt;
    if (u.repath_t <= 0 || dist(gx, gy, u.path_goal_x, u.path_goal_y) > 24.f || u.path_i >= u.path.size()) {
        u.repath_t = 1.0f;
        u.path_goal_x = gx;
        u.path_goal_y = gy;
        u.path.clear();
        u.path_i = 0;
        u.local.clear();
        auto cells = grid_.find_path(grid_.cell_of(u.x, u.y), grid_.cell_of(gx, gy));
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
        if (!u.path.empty()) u.path.back() = {gx, gy};
        if (u.path.empty()) {
            u.state = State::Idle;
            return MoveResult::Unreachable;
        }
    }
    // Точка дальнего пути, пройденная — следующая; цель ближнего пути — её клетка, но не дальше окна.
    auto [wx, wy] = u.path[u.path_i];
    float cx = u.x, cy = u.y;
    if (dist(cx, cy, wx, wy) < Grid::kCell * 1.5f && u.path_i + 1 < u.path.size()) {
        ++u.path_i;
        wx = u.path[u.path_i].first, wy = u.path[u.path_i].second;
    }
    const int half = 8;  // AStar::SetOffset(x − 8, y − 8), окно 16×16
    float reach = (half - 1) * Grid::kCell;
    float d = dist(cx, cy, wx, wy);
    float tx = d > reach ? cx + (wx - cx) / d * reach : wx, ty = d > reach ? cy + (wy - cy) / d * reach : wy;
    auto lgoal = foot_cell(u, tx, ty);
    if (u.local_i >= u.local.size() || u.local_steps >= 4) {
        u.local = grid_.local_path(cur, lgoal, u.foot, u.foot, u.id, half, 96);
        u.local_i = 0;
        u.local_steps = 0;
    }
    if (u.local_i >= u.local.size()) {
        // Шагнуть некуда (окружён или упёрся): ждать. Долго — цель недостижима.
        u.wait_t += dt;
        u.state = State::Idle;
        u.local.clear();
        return u.wait_t > 2.f ? MoveResult::Unreachable : MoveResult::Waiting;
    }
    auto next = u.local[u.local_i];
    unanchor(u);
    if (!grid_.area_free(next.first, next.second, u.foot, u.foot, u.id)) {
        anchor(u);  // вернуть свою область (если свободна)
        u.local.clear();
        u.wait_t += dt;
        u.state = State::Idle;
        return u.wait_t > 2.f ? MoveResult::Unreachable : MoveResult::Waiting;
    }
    grid_.occupy(next.first, next.second, u.foot, u.foot, u.id);
    u.anchored = true;
    u.cell_x = next.first, u.cell_y = next.second;
    ++u.local_i;
    ++u.local_steps;
    u.wait_t = 0;
    float half_px = u.foot * Grid::kCell * 0.5f;
    u.step_x = next.first * Grid::kCell + half_px;
    u.step_y = next.second * Grid::kCell + half_px;
    u.stepping = true;
    walk(step);
    u.state = State::Move;
    return MoveResult::Moving;
}

void World::fire(Unit& u) {
    // AttackableUnit::Attack: body бьёт сразу, остальное создаёт Weapon.
    Unit* t = get(u.target);
    if (!t || t->state == State::Dead) return;
    if (u.kind == Kind::Boss && boss_skill_ && boss_skill_t_ <= 0) {
        // Boss::Attack: раз в 20 с вместо удара — оружие скилла (boss_skill_list). Уровень скилла в оригинале
        // перевёрнут: уровень босса <= lv3 — третий, иначе (lv2 >= уровня ? второй : первый), т.е. почти всегда первый.
        const SkillData* k = boss_skill_;
        int idx = u.level <= k->lv[2] ? 2 : (k->lv[1] >= u.level ? 1 : 0);
        boss_skill_t_ = kBossSkillDelay;
        launch_weapon(u, data_.weapon(k->weapon_id), t->id, t->x, t->y, k->value1 + idx * k->grow1,
                      float(k->value2 + idx * k->grow2), u.size * 0.5f + float(k->range), 0.f);
        return;
    }
    const WeaponData* w = u.weapon;
    if (!w || w->delivery == Delivery::Body) {
        if (w && !w->start_sound.empty()) push(Event::Sound, u.id, 0, u.x, u.y, w->start_sound);
        push(Event::Shot, u.id, t->id, u.x, u.y);
        if (w && w->attack == AttackType::Splash) {
            // Вокруг себя, радиус option; урон без атакующего — без крита и вампиризма.
            damage_radius(u.side, u.x, u.y, u.option, u.power, w, nullptr);
        } else {
            undergo(&u, *t, u.power, w ? w->damage_effect_name : std::string("hit"));
        }
        if (w && !w->end_sound.empty()) push(Event::Sound, t->id, 0, t->x, t->y, w->end_sound);
        return;
    }
    launch_weapon(u, w, t->id, t->x, t->y, u.power, u.option, u.size * 0.5f + u.range, 0.f);
}

void World::launch_weapon(Unit& u, const WeaponData* w, int target, float tx, float ty, int damage, float option,
                          float reach, float skill_range) {
    // Weapon::InitWeapon + SetTarget/SetTargetPos + SetStatus(0). damage — Weapon+0x9c, option — +0x98,
    // reach — +0xb0 (полразмера стрелка + дальность). target < 0 — в точку (tx, ty).
    if (!w) return;
    Unit* t = get(target);
    if (t && t->state == State::Dead) t = nullptr;
    if (!w->start_sound.empty()) push(Event::Sound, u.id, 0, u.x, u.y, w->start_sound);
    push(Event::Shot, u.id, t ? t->id : -1, u.x, u.y);
    if (t) tx = t->x, ty = t->y;
    if (w->delivery == Delivery::Line) {
        if (!t) return;
        Beam b;
        b.id = next_beam_++;
        b.owner = u.id;
        b.target = t->id;
        b.side = u.side;
        b.weapon = w;
        b.x0 = u.x, b.y0 = u.y, b.x1 = t->x, b.y1 = t->y;
        b.duration = option * 0.1f;  // Weapon::SetStatus: option * 100 мс
        b.tick = 0.1f;               // +0xa8 = -100: первый удар сразу
        b.damage = damage;
        b.max_dist = skill_range;
        beams_.push_back(b);
        u.beam = b.id;
        return;
    }
    Projectile p;
    p.id = next_proj_++;
    p.owner = u.id;
    p.target = t ? t->id : -1;
    p.side = u.side;
    p.weapon = w;
    p.sx = p.x = u.x;
    p.sy = p.y = u.y;
    p.sz = p.z = u.kind == Kind::Tower ? 40.f : kUnitHeight;
    p.tx = tx, p.ty = ty, p.tz = kUnitHeight;
    p.speed = float(std::max(1, w->speed));
    p.damage = damage;
    p.option = option;
    p.reach = reach;
    p.max_range = skill_range;
    // Weapon::SetStatus: start_effect — в точке цели у effect (case 6), у луча — в сцене вместе с лучом
    // (case 3), у остальных — на стрелке.
    if (!w->start_effect_name.empty() && w->delivery != Delivery::Line) {
        if (w->delivery == Delivery::Effect) push(Event::Effect, -1, 0, p.tx, p.ty, w->start_effect_name);
        else push(Event::Effect, u.id, 0, u.x, u.y, w->start_effect_name);
    }
    if (w->quake && (w->delivery == Delivery::Effect || w->delivery == Delivery::BulletEffect))
        push(Event::Quake, -1, 0, p.tx, p.ty);
    if (w->delivery == Delivery::Effect || w->delivery == Delivery::BulletEffect) {
        // Эффект в точке цели (case 6) и 2d_bullet_effect (case 8): урон сразу при создании.
        p.x = p.tx, p.y = p.ty;
        weapon_hit(p, &u);
        return;
    }
    if (w->delivery == Delivery::MultiRound) {
        // 2d_multi_round (case 9): летит в точку, бьёт первого врага в 8 px.
        p.target = -1;
    }
    if (w->delivery == Delivery::Drop) {
        // Свободный параметр: падает на цель сверху (точное смещение старта в SetStatus не разобрано).
        p.sx = p.x = tx - 40.f, p.sy = p.y = ty - 40.f, p.sz = p.z = 240.f;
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
    // В очередь: снаряд может родиться посреди обхода projectiles_ (ответный удар при попадании).
    spawned_.push_back(p);
}

void World::undergo(Unit* attacker, Unit& t, int damage, const std::string& effect) {
    // AttackableUnit::UndergoAttack: урон минус броня (щит — вдвое), не меньше 1; вампиризм атакующего.
    if (t.state == State::Dead || t.max_hp <= 0) return;
    // infinity_info: «последняя башня зверей неуязвима» — в бесконечном режиме святилище зверей не падает
    // (механизм оригинала не найден — свободный параметр: считаем «последней башней» само святилище).
    // Цели Survive/Capture/Escort/Boss — тоже: святилище зверей не падает, иначе миссию решал бы рывок на базу.
    if (holy_immortal() && t.kind == Kind::Holy && t.side == Side::Enemy) return;
    // Tower::UndergoAttack: своя башня под "Tower Reinforcement" получает половину урона (до брони).
    if (t.kind == Kind::Tower && t.side == Side::Player && item_t_.tower_up > 0) damage /= 2;
    int dmg = damage - t.armor;
    // Boss::UndergoAttack: недавний урон (без учёта щита) — повод отступить.
    if (t.kind == Kind::Boss) t.boss_damage += float(std::max(1, dmg));
    if (has_buff(t, Attr::ArmorPer)) dmg /= 2;  // щит (скилл Shield): урон вдвое меньше
    for (auto& b : t.buffs)
        if (b.type == Attr::Weapon && t.counter_t <= 0) {
            Buff copy = b;
            counter_attack(t, copy);
            break;
        }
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
    if (w && w->quake) push(Event::Quake, -1, 0, p.x, p.y);  // weapon_list quake="true": метеор, землетрясение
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
            add_buff(*u, BuffType::Stun, 0, w->attack == AttackType::Splash ? 2.f : option, kStunEffect);
            break;
        case Attribute::Slow:
            add_buff(*u, BuffType::Slow, 50, option);
            break;
        case Attribute::Poison:  // option урона в секунду, 10 с
            add_buff(*u, BuffType::Poison, int(option), 10.f, kPoisonEffect);
            break;
        default:
            break;
        }
    }
}

Buff* World::add_buff(Unit& u, BuffType type, int value, float time, int effect) {
    // Unit::AddBuff: новый бафф создаёт эффект на юните; у уже висящего — только время (максимум) и значение.
    for (auto& b : u.buffs)
        if (b.type == type) {
            b.time = std::max(b.time, time);
            b.value = value;
            return &b;
        }
    u.buffs.push_back({type, value, time, 0, effect});
    return &u.buffs.back();
}

void World::counter_attack(Unit& t, const Buff& b) {
    // AttackableUnit::UndergoAttack, бафф 0x14 (Anger Overload): при любом уроне — 6 снарядов оружия баффа
    // (2d_multi_round) из себя по кругу, урон = значение баффа; потом пауза 500 мс.
    const WeaponData* w = data_.weapon(b.weapon);
    t.counter_t = kCounterPause;
    if (!w) return;
    for (auto& o : kCounterRing) launch_weapon(t, w, -1, t.x + o[0], t.y + o[1], b.value, 0.f, 0.f, 0.f);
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
    u.skill_slot = -1;
    u.skill_phase = SkillPhase::None;
    push(Event::Death, u.id, 0, u.x, u.y);
    unanchor(u);  // MoveableUnit::SetStatus(DEAD): ReleaseDetailMap
    if (u.kind == Kind::Tower && u.side == Side::Enemy) ++towers_destroyed_;
    if (u.kind == Kind::Npc) ++npc_lost_;
    u.stepping = false;
    if (u.kind == Kind::Tower || u.kind == Kind::Holy) grid_.block_tiles(int(u.x / map_.tile_w - u.tiles_w * 0.5f),
                                                                         int(u.y / map_.tile_h - u.tiles_h * 0.5f),
                                                                         u.tiles_w, u.tiles_h, false);
    if (u.id == hero_) {
        hero_respawn_ = std::sqrt(float(u.level)) * kHeroRespawnK;
        ++hero_deaths_;
    }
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
            // AttackableUnit::AddExp: у героя с баффом ExpDouble (свиток опыта) — вдвое.
            if (has_buff(*h, Attr::ExpDouble)) exp *= 2;
            hero_exp_ += exp;
            while (hero_exp_ >= hero_exp_next()) {
                hero_exp_ -= hero_exp_next();
                if (auto* d = data_.unit(h->unit_id)) setup_from_unit_data(*h, *d, h->level + 1);
                ++skill_points_;  // AttackableUnit::AddExp: герою +1 очко навыка за уровень (PlayManager+0x28)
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
        // Unit::UpdateUnitData: герой — каждый кадр (ObjectManager::Update), остальные — пока на них баффы.
        if (u.kind == Kind::Hero || !u.buffs.empty() || u.buffed) {
            recalc_stats(u);
            u.buffed = !u.buffs.empty();
        }
        if (u.counter_t > 0) u.counter_t -= dt;
        if (has_buff(u, BuffType::Stun)) return;
        if (has_buff(u, BuffType::Slow)) dt *= 0.5f;
    }
    if (u.kind == Kind::Tower) {
        update_buffs(u, dt);
        // Tower::Update: под "Tower Reinforcement" таймер своей башни идёт в 1.5 раза быстрее.
        if (u.side == Side::Player && item_t_.tower_up > 0) dt *= 1.5f;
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
    // Ярость тяжёлых зверей: при малом HP бегут и бьют быстрее (один раз за жизнь).
    if ((u.role & RoleRage) && !u.enraged && u.hp < int(kRageHp * float(u.max_hp))) {
        u.enraged = true;
        add_buff(u, Attr::SpeedPer, int(kRageSpeed), kRageTime, effect_id("berserker"));
        add_buff(u, Attr::DelayPer, int(kRageDelay), kRageTime, 0);
    }
    if (u.scan_t <= 0) {
        u.scan_t += kScanPeriod;
        // Сканируют все, кроме героя с приказом, босса на пути к святилищу и наёмника, догоняющего героя.
        bool walking = (u.kind == Kind::Hero && (u.has_order || u.skill_slot >= 0)) ||
                       (u.kind == Kind::Boss && (u.boss_ai == BossAi::HealMove || u.boss_ai == BossAi::BackMove)) ||
                       (u.kind == Kind::Mercenary && u.merc_ai == MercAi::Follow) ||
                       (u.kind == Kind::Npc && u.cmd == Cmd::Move);
        if (!walking) find_target(u);
        if (u.role && tune::roles()) update_roles(u);
    }
    Unit* t = get(u.target);
    if (t && (t->state == State::Dead || t->removed)) {
        u.target = -1;
        t = nullptr;
    }

    if (u.kind == Kind::Hero && u.skill_slot >= 0 && update_hero_skill(u, dt)) return;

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
        MoveResult r = move_towards(u, u.order_x, u.order_y, dt);
        if (r == MoveResult::Arrived || r == MoveResult::Unreachable) {
            u.has_order = false;
            u.state = State::Idle;
            u.scan_t = 0;
        }
        return;
    }

    // Приказ игрока растению: Move идёт без боя, AttackMove — пока цели нет; пришёл или упёрся — стоит (Stand).
    if (u.kind == Kind::Npc && (u.cmd == Cmd::Move || (u.cmd == Cmd::AttackMove && !t))) {
        MoveResult r = move_towards(u, u.order_x, u.order_y, dt);
        // Караван не бросает путь, упершись в толпу: ждёт и пробует снова.
        if (u.caravan && r == MoveResult::Unreachable) u.wait_t = 0, u.repath_t = 0;
        else if (r == MoveResult::Arrived || r == MoveResult::Unreachable) {
            u.cmd = Cmd::Stand;
            u.has_order = false;
            u.state = State::Idle;
            u.scan_t = 0;
        }
        return;
    }

    // MoveableUnit::NextMovePath: начатый шаг в соседнюю клетку доводится до конца — атака и
    // преследование решаются на границе клеток (занята уже следующая).
    if (u.stepping && u.movable) {
        float d = dist(u.x, u.y, u.step_x, u.step_y), step = u.speed * dt;
        if (d > step) {
            u.x += (u.step_x - u.x) / d * step;
            u.y += (u.step_y - u.y) / d * step;
            u.dir = std::atan2(u.step_y - u.y, u.step_x - u.x);
            u.state = State::Move;
            return;
        }
        u.x = u.step_x, u.y = u.step_y;
        u.stepping = false;
    }
    // Стрелки зверей отходят от того, кто подошёл вплотную, пока перезаряжаются (кайт); потом снова стреляют.
    if ((u.role & RoleKite) && u.movable && tune::roles()) {
        if (u.kite_t < 0) u.kite_t = std::min(0.f, u.kite_t + dt);
        bool retreat = u.kite_t > 0;
        if (t && !retreat && u.kite_t == 0 && u.attack_cd > 0.2f && t->kind != Kind::Holy && t->kind != Kind::Tower &&
            t->range <= 70.f && dist(u.x, u.y, t->x, t->y) < kKiteFrac * u.range + (u.size + t->size) * 0.5f) {
            u.kite_t = kKiteTime;
            retreat = true;
        }
        if (retreat && t) {
            u.kite_t -= dt;
            if (u.kite_t <= 0) u.kite_t = -kKiteCool;
            float dx = u.x - t->x, dy = u.y - t->y, l = std::max(1.f, std::hypot(dx, dy));
            auto [cx, cy] = grid_.cell_of(u.x + dx / l * kKiteStep, u.y + dy / l * kKiteStep);
            auto [fx, fy] = grid_.nearest_free(cx, cy);
            auto [rx, ry] = grid_.center_of(fx, fy);
            move_towards(u, rx, ry, dt);
            return;
        }
    }
    if (t && u.kind == Kind::Npc && u.cmd == Cmd::Stand && !in_reach(u, *t) &&
        dist(u.order_x, u.order_y, t->x, t->y) > kGuardLeash + u.range + t->size * 0.5f) {
        u.target = -1;
        t = nullptr;
    }
    if (t) {
        if (in_reach(u, *t)) {
            u.dir = std::atan2(t->y - u.y, t->x - u.x);
            if (u.attack_cd <= 0) {
                u.state = State::Attack;
                u.state_time = 0;
                // Boss::SetStatus(ATTACK): со скиллом наготове — эффект "skill".
                if (u.kind == Kind::Boss && boss_skill_ && boss_skill_t_ <= 0)
                    push(Event::Effect, u.id, 0, u.x, u.y, "skill");
            } else if (u.state != State::Idle) {
                u.state = State::Idle;
                u.state_time = 0;
            }
            return;
        }
        if (u.movable && !u.hold) {
            move_towards(u, t->x, t->y, dt);
            return;
        }
    }
    // Оборона точки: без цели возвращается на своё место в строю.
    if (!t && u.kind == Kind::Npc && u.cmd == Cmd::Stand && u.movable && dist(u.x, u.y, u.order_x, u.order_y) > 24.f) {
        MoveResult r = move_towards(u, u.order_x, u.order_y, dt);
        if (r == MoveResult::Arrived || r == MoveResult::Unreachable) u.state = State::Idle;
        return;
    }
    // Цель миссии: автономный юнит без цели идёт к её точке и стоит, дойдя (Capture, Escort, Survive).
    if (!t && u.movable && !u.hold && !u.caravan && ((u.kind == Kind::Npc && u.cmd == Cmd::Auto) || u.kind == Kind::Enemy)) {
        float gx, gy, stop;
        if ((objective_goal(u, gx, gy, stop) || (u.kind == Kind::Enemy && tune::roles() && waypoint_goal(u, gx, gy, stop))) &&
            dist(u.x, u.y, gx, gy) > stop) {
            move_towards(u, gx, gy, dt);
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
        MoveResult mr = move_towards(u, holy->x, holy->y, dt);
        bool done = mr == MoveResult::Arrived || mr == MoveResult::Unreachable;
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
    // Путь ведёт в клетку героя, а она занята: "дошёл" — упёрся рядом (ждёт) или вплотную.
    MoveResult mr = move_towards(u, h->x, h->y, dt);
    bool done = mr != MoveResult::Moving || dist(u.x, u.y, h->x, h->y) <= (u.size + h->size) * 0.5f;
    if (done && near(*h, u.x, u.y, kMercNear)) {
        u.merc_ai = MercAi::Normal;
        find_target(u);
    } else if (done) {
        u.repath_t = 0;  // путь кончился, а героя нет рядом — проложить заново
    }
    return true;
}

bool World::can_learn(int slot) const {
    // PlayScene::UpdateSkillTrayUI: кнопка "add" — есть очко, уровень < 3, уровень героя >= lv[уровень].
    const Unit* h = unit(hero_);
    if (slot < 0 || slot >= int(skills_.size()) || !h || skill_points_ < 1) return false;
    const SkillSlot& k = skills_[slot];
    return k.skill && k.level < kSkillMaxLevel && h->level >= k.skill->lv[k.level];
}

bool World::learn_skill(int slot) {
    if (!can_learn(slot)) return false;
    ++skills_[slot].level;
    --skill_points_;
    return true;
}

bool World::train_hero(bool hp) {
    // Экран прокачки: очко в героя — Unit+0xd0 (+10 HP) или +0xd2 (+5 MP), затем UpdateUnitData.
    Unit* h = get(hero_);
    if (!h || skill_points_ < 1) return false;
    (hp ? h->hp_points : h->mp_points) += 1;
    --skill_points_;
    recalc_stats(*h);
    return true;
}

int World::skill_mp_cost(int slot) const {
    // PlayScene::UseSkill / Hero::Skill: (mp + grow_mp * (L - 1)) * (100 - скидка) / 100.
    const Unit* h = unit(hero_);
    if (slot < 0 || slot >= int(skills_.size()) || !skills_[slot].skill) return 0;
    const SkillSlot& k = skills_[slot];
    return int(float(100 - (h ? h->mp_discount : 0)) * 0.01f * float(k.skill->mp_cost(std::max(1, k.level))));
}

bool World::skill_ready(int slot) const {
    const Unit* h = unit(hero_);
    if (slot < 0 || slot >= int(skills_.size()) || !h || h->state == State::Dead) return false;
    const SkillSlot& k = skills_[slot];
    return k.skill && k.skill->active && k.level > 0 && k.cd <= 0 && skill_mp_cost(slot) <= h->mp;
}

bool World::skill_needs_target(int slot) const {
    // PlayScene::UseSkill: бафф, оружие round и 2d_multi_round применяются сразу, остальное — выбор цели (режим 5).
    if (slot < 0 || slot >= int(skills_.size()) || !skills_[slot].skill) return false;
    const SkillData* k = skills_[slot].skill;
    if (k->type == SkillType::Buff) return false;
    const WeaponData* w = data_.weapon(k->weapon_id);
    return w && w->attack != AttackType::Round && w->delivery != Delivery::MultiRound;
}

bool World::use_skill(int slot, int target_unit, float x, float y) {
    // Hero::UseSkill: команда 3 — подойти на дальность скилла, подготовка 150 мс, удар по концу анимации attack.
    Unit* h = get(hero_);
    if (!skill_ready(slot) || h->skill_slot >= 0) return false;
    if (skill_needs_target(slot)) {
        Unit* t = get(target_unit);
        if (t && (t->state == State::Dead || !is_enemy_of(h->side, t->side))) return false;
        // Свободный параметр порта: прицел смещается на самого «весомого» зверя в скоплении рядом с кликом.
        if (!t || (t->kind != Kind::Holy && t->kind != Kind::Tower)) {
            const float cx = t ? t->x : x, cy = t ? t->y : y;
            auto weight = [](const Unit& e) { return float(e.max_hp) + 5.f * float(e.power); };
            float best = -1;
            for (auto& c : units_) {
                if (c.removed || c.state == State::Dead || !is_enemy_of(h->side, c.side) || c.max_hp <= 0 ||
                    (c.kind != Kind::Enemy && c.kind != Kind::Boss) || dist(c.x, c.y, cx, cy) > kAimSearch)
                    continue;
                float sum = 0;
                for (auto& e : units_)
                    if (!e.removed && e.state != State::Dead && is_enemy_of(h->side, e.side) && e.max_hp > 0 &&
                        (e.kind == Kind::Enemy || e.kind == Kind::Boss) && dist(c.x, c.y, e.x, e.y) <= kAimCluster)
                        sum += weight(e);
                if (sum > best) best = sum, t = &c;
            }
        }
        h->skill_target = t ? t->id : -1;
        h->skill_x = t ? t->x : x;
        h->skill_y = t ? t->y : y;
    } else {
        h->skill_target = -1;  // с места героя
        h->skill_x = h->x;
        h->skill_y = h->y;
    }
    h->skill_slot = slot;
    h->skill_phase = SkillPhase::Approach;
    h->skill_t = 0;
    h->has_order = false;
    h->forced_target = false;
    return true;
}

bool World::update_hero_skill(Unit& u, float dt) {
    // Hero::Update: команда 3 и статусы 6 (подготовка), 7 (attack -> Hero::Skill), 9 (луч), 8 (end).
    // false — дать доиграть обычной атаке, команда ждёт.
    const SkillSlot& slot = skills_[u.skill_slot];
    const SkillData* k = slot.skill;
    auto finish = [&] {
        u.skill_slot = -1;
        u.skill_phase = SkillPhase::None;
        u.state = State::Idle;
        u.state_time = 0;
        u.scan_t = 0;
    };
    Unit* t = get(u.skill_target);
    if (t && t->state != State::Dead) u.skill_x = t->x, u.skill_y = t->y;
    switch (u.skill_phase) {
    case SkillPhase::Approach: {
        if (u.state == State::Attack) return false;
        if (u.skill_target >= 0 && (!t || t->state == State::Dead)) {  // цель погибла, пока шли
            finish();
            return true;
        }
        // Hero::CheckSkillRadius: до цели не дальше дальности скилла (без размеров).
        if (skill_needs_target(u.skill_slot) && dist(u.x, u.y, u.skill_x, u.skill_y) > float(k->range)) {
            move_towards(u, u.skill_x, u.skill_y, dt);
            return true;
        }
        u.skill_phase = SkillPhase::Prep;
        u.skill_t = kSkillPrep;
        u.state = State::Idle;
        u.state_time = 0;
        push(Event::Sound, u.id, 0, u.x, u.y, "effect_skillready");
        push(Event::Effect, u.id, 0, u.x, u.y, "skill");
        return true;
    }
    case SkillPhase::Prep:
        if (dist(u.x, u.y, u.skill_x, u.skill_y) > 0.5f) u.dir = std::atan2(u.skill_y - u.y, u.skill_x - u.x);
        if ((u.skill_t -= dt) <= 0) {
            u.skill_phase = SkillPhase::Cast;
            u.state = State::Attack;
            u.state_time = 0;
        }
        return true;
    case SkillPhase::Cast:
        if (dist(u.x, u.y, u.skill_x, u.skill_y) > 0.5f) u.dir = std::atan2(u.skill_y - u.y, u.skill_x - u.x);
        if (u.state_time < u.attack_len) return true;
        cast_skill(u);
        if (u.beam >= 0) {
            u.skill_phase = SkillPhase::Channel;
        } else {
            u.skill_phase = SkillPhase::End;
            u.skill_t = u.end_len;
            u.state = State::Idle;
        }
        return true;
    case SkillPhase::Channel:  // статус 9: стоит в атаке, пока жив луч
        if (t) u.dir = std::atan2(t->y - u.y, t->x - u.x);
        if (u.beam < 0) {
            u.skill_phase = SkillPhase::End;
            u.skill_t = u.end_len;
            u.state = State::Idle;
        }
        return true;
    case SkillPhase::End:  // статус 8: анимация end
        if ((u.skill_t -= dt) <= 0) finish();
        return true;
    case SkillPhase::None:
        break;
    }
    finish();
    return true;
}

void World::cast_skill(Unit& u) {
    // Hero::Skill: списать MP, начать перезарядку; бафф на себя или оружие скилла.
    SkillSlot& slot = skills_[u.skill_slot];
    const SkillData* k = slot.skill;
    int L = std::max(1, slot.level);
    u.mp = std::min(u.max_mp, u.mp - skill_mp_cost(u.skill_slot));
    slot.cd = slot.cd_full;
    if (k->type == SkillType::Buff) {
        if (!k->sound.empty()) push(Event::Sound, u.id, 0, u.x, u.y, k->sound);
        // Unit::AddBuff(атрибут, value_1, value_2 секунд, эффект); у Attr::Weapon — ещё и оружие ответа.
        Buff* b = add_buff(u, k->attr, k->v1(L), float(k->v2(L)), k->effect_id);
        b->weapon = k->attr == Attr::Weapon ? k->weapon_id : 0;
        recalc_stats(u);
        return;
    }
    // Урон = value_1, option = value_2, досягаемость = полразмера + дальность скилла.
    launch_weapon(u, data_.weapon(k->weapon_id), u.skill_target, u.skill_x, u.skill_y, k->v1(L), float(k->v2(L)),
                  u.size * 0.5f + float(k->range), float(k->range));
}

void World::update_passives() {
    // Hero::UpdatePassiveSkill / PassiveSkill::Update: изученные пассивки каждый кадр дают бафф на 1 с —
    // multi_buff герою и растениям в радиусе скилла от героя, buff — только герою.
    Unit* h = get(hero_);
    if (!h || h->state == State::Dead) return;
    for (auto& slot : skills_) {
        const SkillData* k = slot.skill;
        if (!k || k->active || slot.level < 1) continue;
        int v = k->v1(slot.level);
        if (k->type == SkillType::MultiBuff)
            for (auto& n : units_)
                if (!n.removed && n.kind == Kind::Npc && n.state != State::Dead && near(n, h->x, h->y, float(k->range)))
                    add_buff(n, k->attr, v, kPassiveTime, k->effect_id);
        add_buff(*h, k->attr, v, kPassiveTime, k->effect_id);
    }
}

void World::update_projectiles(float dt) {
    auto flush = [this] {
        for (auto& p : spawned_) projectiles_.push_back(p);
        spawned_.clear();
    };
    flush();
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
        if (p.weapon && p.weapon->delivery == Delivery::MultiRound) {
            // Weapon::Update case 9: первый враг в 8 px получает удар, снаряд гаснет; долетел до точки — гаснет.
            Unit* hit = nullptr;
            for (auto& t : units_)
                if (!t.removed && t.state != State::Dead && t.max_hp > 0 && is_enemy_of(p.side, t.side) &&
                    near(t, p.x, p.y, kMultiRoundHit))
                    hit = &t;
            if (hit) {
                p.target = hit->id;
                Unit* owner = get(p.owner);
                weapon_hit(p, owner);
                projectiles_[i].alive = false;
                continue;
            }
            if (arrived) projectiles_[i].alive = false;
            continue;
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
                Projectile& q = projectiles_[i];
                q.target = next;
                q.sx = q.x, q.sy = q.y, q.sz = q.z;
                continue;
            }
        }
        projectiles_[i].alive = false;
    }
    projectiles_.erase(std::remove_if(projectiles_.begin(), projectiles_.end(), [](auto& p) { return !p.alive; }),
                       projectiles_.end());
    flush();
}

void World::update_beams(float dt) {
    // Weapon::Update, case 3: луч живёт, пока живы стрелок и цель; раз в 100 мс — DamageTarget.
    for (auto& b : beams_) {
        Unit* o = get(b.owner);
        Unit* t = get(b.target);
        // Луч скилла рвётся, если цель ушла дальше дальности скилла (Hero::Update, статус 9).
        bool gone = b.max_dist > 0 && o && t && dist(o->x, o->y, t->x, t->y) > b.max_dist;
        if (!o || !t || o->state == State::Dead || t->state == State::Dead || b.time >= b.duration || gone) {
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
    for (auto& k : skills_)
        if (k.cd > 0) k.cd = std::max(0.f, k.cd - dt);  // PlayScene::UpdateSkill
    if (Unit* b = get(boss_); b && b->state != State::Dead && boss_skill_t_ > 0) boss_skill_t_ -= dt;  // Boss::Update
    update_passives();
    update_item_buffs(dt);
    for (size_t i = 0; i < units_.size(); ++i)
        if (!units_[i].removed) update_unit(units_[i], dt);
    update_projectiles(dt);
    update_beams(dt);
    holy_heal(dt);
    update_objective(dt);

    if (hero_respawn_ > 0 && result_ == 0) {
        hero_respawn_ -= dt;
        if (hero_respawn_ <= 0) {
            hero_respawn_ = 0;
            Unit* h = get(hero_);
            Unit* holy = get(player_holy_);
            if (h && holy) {
                auto [x, y] = create_pos(*holy);
                place(*h, x, y);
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
