// Симуляция боя на стадии: герой, союзные волны, звери, башни, святилища, снаряды.
// Восстановлено по libGame.so (ObjectManager, PlayScene::RegenUnit, AttackableUnit, Weapon).
// Единицы — пиксели оригинала: тайл 32 px, скорость в px/с, время в секундах.
#pragma once

#include "pw/data.hpp"
#include "pw/grid.hpp"
#include "pw/model.hpp"

#include <array>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace pw {

enum class Side { Player, Enemy, Neutral };
enum class Kind { Hero, Npc, Enemy, Mercenary, Boss, Tower, Holy, Prop };
enum class State { Idle, Move, Attack, Dead };

// Режимы ИИ босса (Boss::SetAI): обычный, идти лечиться к святилищу, лечиться у святилища, отступить на 2 с.
enum class BossAi { Normal = 0, HealMove = 1, Heal = 2, BackMove = 3 };
// Режимы наёмника (Mercenary::SetAI): обычный бой, догонять героя.
enum class MercAi { Normal = 0, Follow = 1 };

// Баффы (Unit::AddBuff, тип — ATTRIBUTE): повтор продлевает до большего срока и заменяет значение.
using BuffType = Attr;
struct Buff {
    BuffType type;
    int value = 0;     // яд — урон за тик, замедление — % (не используется: шаг времени делится пополам)
    float time = 0;    // осталось, с
    int weapon = 0;    // UNIT_BUFF+0xc: оружие ответного удара (Attr::Weapon)
    int effect = 0;    // UNIT_BUFF+0x10: эффект на юните, живёт вместе с баффом (id из effect_list)
};

// Статы, которые пересчитывает Unit::UpdateUnitData (уровень + прибавки + баффы).
struct Stats {
    int max_hp = 0, max_mp = 0, power = 0, armor = 0, critical = 0, heal_hp = 0, heal_mp = 0;
    float speed = 0, delay_ms = 0, range = 0;
};

// Итог шага движения (MoveableUnit::Move/NextMovePath): идёт, ждёт освобождения клеток, дошёл, не дойти.
enum class MoveResult { Moving, Waiting, Arrived, Unreachable };

// Фазы применения скилла героем (Hero::Update, команда 3 и статусы 6/7/9/8).
// Приказ игрока своему юниту (RTS-управление, свободный параметр порта: в оригинале растения автономны).
enum class Cmd { Auto, Move, AttackMove, Stand, Hold, Focus };

enum class SkillPhase { None, Approach, Prep, Cast, Channel, End };

// Ячейка скилла героя (SKILL_TRAY в PlayManager+0xa0): скилл, уровень 0..3, перезарядка.
struct SkillSlot {
    const SkillData* skill = nullptr;
    int level = 0;
    float cd = 0, cd_full = 0;  // осталось / полная, с
};

struct Unit {
    int id = 0;
    Kind kind = Kind::Prop;
    Side side = Side::Neutral;
    std::string name;                 // имя из таблиц (leafy, babybear, enemy_tower...)
    std::vector<std::string> models;  // экземпляры моделей (у вражеской башни — тело и голова)
    float model_scale = 1;
    const WeaponData* weapon = nullptr;
    int unit_id = 0;  // id в unit_list (0 — башня/святилище/декорация)
    int level = 1;

    float x = 0, y = 0;  // центр, px
    float dir = 0;       // угол взгляда в плоскости XY, радианы (0 — вдоль +X)
    int tiles_w = 1, tiles_h = 1;
    float size = 16;     // "толщина" для дистанции атаки, px

    int hp = 0, max_hp = 0, mp = 0, max_mp = 0;
    int power = 0, armor = 0, critical = 0;
    float delay = 1, range = 0, speed = 0;
    float option = 0;   // weapon_option (+рост): радиус сплэша, длина пробоя, сек. эффекта, яд, % вампиризма
    int lifesteal = 0;  // Unit+0xb8: % урона, возвращаемый атакующему здоровьем
    int mp_discount = 0;  // Unit+0xd4: скидка на MP скиллов, %
    Stats base;         // от уровня (Unit::UpdateUnitData)
    Stats meta;         // прибавки героя из мета-игры (очки характеристик PlayManager+0xe0)
    int hp_points = 0, mp_points = 0;  // Unit+0xd0/+0xd2: очки навыка в бою, +10 HP / +5 MP за очко
    bool buffed = false;  // в прошлый пересчёт были баффы
    int heal_hp = 0, heal_mp = 0;
    int exp_reward = 0;
    bool attackable = false, movable = false;

    State state = State::Idle;
    float state_time = 0;
    float attack_cd = 0;
    float attack_len = 0.5f, end_len = 0.5f;  // длины анимаций attack/end
    int target = -1;

    // Приказ героя: идти в точку; по пути и на месте автоатака ближайших.
    bool has_order = false;
    float order_x = 0, order_y = 0;
    bool hold = false;           // кнопка HOLD (Hero::SetCommand(5)): стоит на месте, бьёт только в досягаемости
    bool forced_target = false;  // герой атакует указанную цель, а не ближайшую
    bool caravan = false;        // караван миссии Escort: идёт сам, игрок им не командует
    // Повадки зверя (core/src/world.cpp, enemy_roles): биты Role*, ярость, путь через площадку карты, отступление стрелка.
    uint8_t role = 0;
    bool enraged = false;
    int waypoint = -1;           // индекс площадки map_.spots, через которую идёт зверь; -1 — напрямик
    float kite_t = 0;
    Cmd cmd = Cmd::Auto;         // приказ игрока своему растению (Kind::Npc); Auto — автономия оригинала

    std::vector<std::pair<float, float>> path;  // дальний путь (AStar +0x138): точки по препятствиям карты
    size_t path_i = 0;
    float path_goal_x = -1, path_goal_y = -1, repath_t = 0;
    // Занятость клеток (Unit+0xe0..+0xec): область foot×foot детальных клеток с углом (cell_x, cell_y).
    int foot = 2;
    int cell_x = 0, cell_y = 0;
    bool anchored = false;   // область занята (SetDetailMap удался)
    std::vector<std::pair<int, int>> local;  // ближний путь (AStar +0x1a8), клетки-углы
    size_t local_i = 0;
    int local_steps = 0;     // MoveableUnit+0x234: шагов с последнего MakeDetailPath
    bool stepping = false;   // идёт в соседнюю клетку (MoveableUnit+0x221)
    float step_x = 0, step_y = 0;  // её центр (MoveableUnit+0x224/+0x228)
    float wait_t = 0;        // сколько стоим, не находя свободной клетки
    float scan_t = 0, regen_t = 0;
    float dead_t = 0;
    std::vector<Buff> buffs;
    float poison_t = 0;  // MoveableUnit+0x238
    int beam = -1;       // луч, который юнит сейчас ведёт (атака длится, пока он жив)
    bool fired = false;  // выстрел текущей атаки уже сделан
    BossAi boss_ai = BossAi::Normal;  // Boss+0x23c
    float boss_back_t = 0;  // Boss+0x240: сколько ещё отступать, с
    float boss_damage = 0;  // Boss+0x250: недавний урон, тает на 50 % в секунду
    float stuck_t = 0;      // Boss+0x244: сколько стоим, не дойдя до святилища
    MercAi merc_ai = MercAi::Normal;  // Mercenary+0x23c
    float counter_t = 0;  // AttackableUnit+0x134: пауза ответного удара (Attr::Weapon), с
    // Команда скилла героя (Hero+0x23c..+0x244, +0x24c).
    int skill_slot = -1, skill_target = -1;
    float skill_x = 0, skill_y = 0, skill_t = 0;
    SkillPhase skill_phase = SkillPhase::None;
    bool removed = false;
};

// Снаряд (Weapon с типом 2d_bullet / 2d_drop / effect_bullet ...): летит к цели или в точку.
struct Projectile {
    int id = 0;
    int owner = -1, target = -1;  // target = -1 — летит в точку (пробивающий)
    Side side = Side::Neutral;
    const WeaponData* weapon = nullptr;
    float x = 0, y = 0, z = 0;
    float tx = 0, ty = 0, tz = 0;
    float sx = 0, sy = 0, sz = 0;  // старт — для дуги
    float speed = 0;
    int damage = 0;
    float option = 0, reach = 0;  // Weapon+0x98 и +0xb0 (дальность + полразмера стрелка)
    std::vector<int> hit;         // Weapon+0xd4: уже задетые (пробой, прыжки)
    int jumps = 0;                // Weapon+0xa8
    float pierce_x = 0, pierce_y = 0;  // где последний раз проверяли пробой (шаг 8 px)
    float max_range = 0;          // скилл: дальность (для лучей — Hero::CheckSkillRadius)
    bool alive = true;
};

// Луч (тип line): держится option*100 мс, раз в 100 мс бьёт цель полным уроном (Weapon::Update, case 3).
struct Beam {
    int id = 0;
    int owner = -1, target = -1;
    Side side = Side::Neutral;
    const WeaponData* weapon = nullptr;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float time = 0, duration = 0, tick = 0;
    int damage = 0;
    float max_dist = 0;  // луч скилла рвётся, если цель дальше дальности скилла (статус 9)
    bool alive = true;
};

struct Event {
    enum Type { Hit, Crit, Death, Shot, Wave, BigWave, Win, Lose, LevelUp, Sound, Effect, Respawn, Quake };
    Type type;
    int unit = -1;   // кто получил / кто умер / кто стрелял
    int value = 0;   // урон и т.п.
    float x = 0, y = 0;
    std::string name;  // звук или эффект
};

// Таймеры предметов в PlayManager (Inventory::UseItem ставит, Hero::UpdateBuffItem/Tower::Update тратят), с.
struct ItemTimers {
    float short_skill = 0;  // +0x34: перезарядка активных скиллов держится на нуле
    float speed_up = 0;     // +0x3c: бафф SpeedPer +50
    float delay_up = 0;     // +0x40: DelayPer −50
    float critical_up = 0;  // +0x44: CriticalPer +50
    float skill_up = 0;     // +0x48: MpDiscount +50
    float tower_up = 0;     // +0x4c: свои башни — урон по ним /2, атака в 1.5 раза чаще
    float exp_up = 0;       // +0x50: ExpDouble — опыт героя x2
};

struct StageSetup {
    std::string stage = "stage_001";
    int difficulty = 0;          // 0 normal, 1 hard, 2 hell
    int hero_unit_id = 1;        // leafy
    int hero_level = 1;
    std::vector<int> unit_tray;  // NPC в союзной волне; пусто — подобрать по unit_point
    // Очки характеристик героя из мета-игры (награда "sp"): атака, броня, скорость, HP, MP.
    std::array<int, 5> hero_stats{};
    bool waves = true;  // false — без волн (сценарии проверок)
    bool infinity = false;  // бесконечный режим (PlayManager+0x10 = 0 — номер стадии), иначе кампания
};

class World {
public:
    World(const GameData& data, ResourceLibrary& res) : data_(data), res_(res) {}

    bool start(const StageSetup& setup);
    void step(float dt);

    // Поставить юнита из unit_list (сценарии проверок, позже — наёмники и предметы).
    int spawn(const std::string& name, Side side, int level, float x, float y);
    // Наёмник-предмет (Inventory::UseItem, тип 7): один на бой, уровень героя, встаёт у героя.
    // Возвращает id или -1, если наёмник уже есть ("already_use_mercenary") или нет героя.
    int summon_mercenary(const std::string& name);
    int summon_mercenary(int unit_id);
    // Предмет в бою (Inventory::UseItem): проверки и действие, перезарядка предмета — здесь;
    // owned — сколько штук у игрока (расход ведёт вызывающий). Возвращает id строки ошибки
    // ("no_item", "inventory_time", "error_use_item", "already_use_potion", ...), "" — применён.
    std::string use_item(const ItemData& it, int owned);
    float item_cooldown(int item_id) const;  // ITEM_OWN+8, с
    const ItemTimers& item_timers() const { return item_t_; }
    // Вызвать босса сейчас (ObjectManager::RegenBoss); -1 — у миссии нет босса или он уже на поле.
    int regen_boss();
    Unit* mutable_unit(int id) { return get(id); }

    void order_move(float x, float y);
    void order_attack(int unit_id);
    void order_hold();  // PlayScene::TouchEnd "hold": Hero::SetCommand(5)
    // RTS-приказы растениям игрока (свободный параметр порта). Точки группы раскладываются сеткой вокруг (x, y).
    // Auto возвращает автономию; target нужен Focus. Возвращает число юнитов, принявших приказ.
    int order_units(const std::vector<int>& ids, Cmd cmd, float x, float y, int target = -1);
    // --- Цель миссии (stage().objective). ---
    struct CapPoint {
        float x = 0, y = 0, r = 110;
        int owner = -1;  // -1 никто, 0 игрок, 1 звери
    };
    const std::vector<CapPoint>& cap_points() const { return points_; }
    float objective_progress() const { return obj_t_; }  // Survive/Capture: накоплено секунд
    int caravan_id() const { return caravan_; }
    float dest_x() const { return dest_x_; }
    float dest_y() const { return dest_y_; }
    void set_rally(float x, float y) { rally_set_ = true, rally_x_ = x, rally_y_ = y; }
    void clear_rally() { rally_set_ = false; }
    bool rally_set() const { return rally_set_; }

    const std::vector<Unit>& units() const { return units_; }
    const std::vector<Projectile>& projectiles() const { return projectiles_; }
    const std::vector<Beam>& beams() const { return beams_; }
    std::vector<Event> take_events() { return std::move(events_); }
    const MapData& map() const { return map_; }
    const StageData& stage() const { return stage_; }
    const Grid& grid() const { return grid_; }
    const Unit* unit(int id) const;
    int hero_id() const { return hero_; }
    int result() const { return result_; }  // 0 — идёт бой, 1 — победа, -1 — поражение
    float time() const { return time_; }
    int wave() const { return wave_level_; }  // число "стад" с начала боя
    int kills() const { return kills_; }
    int hero_deaths() const { return hero_deaths_; }  // PlayManager+0x1c (Hero::SetStatus DEAD)
    int towers_destroyed() const { return towers_destroyed_; }  // Tower::SetStatus(DEAD): счётчик 15
    int npc_lost() const { return npc_lost_; }                   // Npc::SetStatus(DEAD): счётчик 17
    int hero_exp() const { return hero_exp_; }
    int hero_exp_next() const;
    float hero_respawn() const { return hero_respawn_; }
    int boss_id() const { return boss_; }
    int mercenary_id() const { return merc_; }

    // Скиллы героя (PlayScene::UseSkill, экран прокачки, Hero::Skill).
    const std::array<SkillSlot, 4>& skill_slots() const { return skills_; }
    int skill_points() const { return skill_points_; }
    // +1 уровень скилла за очко: не выше 3 и не раньше уровня героя lvN (PlayScene::UpdateSkillTrayUI).
    bool can_learn(int slot) const;
    bool learn_skill(int slot);
    // Очко навыка в характеристику героя: +10 HP (hp=true) или +5 MP.
    bool train_hero(bool hp);
    int skill_mp_cost(int slot) const;  // с учётом скидки mp_discount
    bool skill_ready(int slot) const;   // активный, изучен, перезаряжен, хватает MP
    // Нужна цель (иначе скилл бьёт с места героя): оружие не round и не 2d_multi_round.
    bool skill_needs_target(int slot) const;
    // Применить: target_unit >= 0 — по юниту, иначе в точку (x, y).
    bool use_skill(int slot, int target_unit, float x, float y);
    float boss_skill_cd() const { return boss_skill_t_; }
    float boss_respawn() const { return boss_regen_t_; }
    int boss_kills() const { return boss_kills_; }
    std::string error() const { return error_; }

private:
    Unit* get(int id);
    Unit& add_unit(Kind kind, Side side, const std::string& name);
    void setup_from_unit_data(Unit& u, const UnitData& d, int level);
    void setup_from_tower(Unit& u, const TowerData& t);
    void spawn_wave();
    void spawn_queued(float dt);
    Unit* spawn_mobile(Kind kind, Side side, const UnitData& d, int level, float x, float y);
    std::pair<float, float> create_pos(const Unit& holy) const;

    void update_unit(Unit& u, float dt);
    void find_target(Unit& u);
    void recalc_stats(Unit& u);
    bool update_hero_skill(Unit& u, float dt);
    void cast_skill(Unit& u);
    void update_passives();
    void counter_attack(Unit& t, const Buff& b);
    void launch_weapon(Unit& u, const WeaponData* w, int target, float tx, float ty, int damage, float option,
                       float reach, float skill_range);
    bool update_boss_ai(Unit& u, float dt);
    bool update_merc_ai(Unit& u, float dt);
    void update_boss_regen(float dt);
    void give_boss_exp(const Unit& dead);
    bool in_reach(const Unit& u, const Unit& t) const;
    std::vector<CapPoint> points_;
    float obj_t_ = 0, dest_x_ = 0, dest_y_ = 0;
    int caravan_ = -1;
    void setup_objective();
    void update_objective(float dt);
    // Куда идёт автономное растение/зверь вместо святилища (Capture, Escort, Survive); false — как в оригинале.
    bool objective_goal(const Unit& u, float& x, float& y, float& stop) const;
    bool holy_immortal() const { return setup_.infinity || stage_.objective.type != ObjType::Destroy; }
    bool waypoint_goal(Unit& u, float& x, float& y, float& stop);
    void update_roles(Unit& u);
    bool rally_set_ = false;
    float rally_x_ = 0, rally_y_ = 0;
    std::pair<float, float> approach_point(const Unit& u, float tx, float ty, float stop) const;
    MoveResult move_towards(Unit& u, float gx, float gy, float dt);
    std::pair<int, int> foot_cell(const Unit& u, float x, float y) const;  // Unit::CalcDetailPos
    void anchor(Unit& u);    // Unit::SetDetailMap на текущем месте
    void unanchor(Unit& u);  // Unit::ReleaseDetailMap
    void place(Unit& u, float x, float y);  // телепорт: освободить, переставить, занять
    void fire(Unit& u);
    void undergo(Unit* attacker, Unit& t, int damage, const std::string& effect);
    void damage_target(Unit* owner, Unit& t, int damage, const WeaponData* w);
    void damage_radius(Side side, float x, float y, float r, int damage, const WeaponData* w,
                       std::vector<int>* hit);
    void weapon_hit(Projectile& p, Unit* owner);
    void add_attributes(const WeaponData* w, float option, const std::vector<int>& hit);
    Buff* add_buff(Unit& u, BuffType type, int value, float time, int effect = 0);
    bool has_buff(const Unit& u, BuffType type) const;
    void update_buffs(Unit& u, float dt);
    void update_item_buffs(float dt);
    int effect_id(const char* name) const;
    void update_beams(float dt);
    void kill(Unit& u, Unit* killer);
    void update_projectiles(float dt);
    void holy_heal(float dt);
    const Mission* mission() const;
    void check_result();
    void push(Event::Type t, int unit, int value, float x, float y, std::string name = {});

    const GameData& data_;
    ResourceLibrary& res_;
    StageSetup setup_;
    StageData stage_;
    MapData map_;
    Grid grid_;
    std::vector<Unit> units_;
    std::vector<Projectile> projectiles_;
    std::vector<Projectile> spawned_;  // созданы за кадр, в projectiles_ — вне обхода
    std::vector<Beam> beams_;
    std::vector<Event> events_;
    std::mt19937 rng_{12345};
    std::string error_;

    int next_id_ = 1, next_proj_ = 1, next_beam_ = 1;
    int hero_ = -1, player_holy_ = -1, enemy_holy_ = -1;
    float time_ = 0;
    int result_ = 0;
    int kills_ = 0;

    // Волны (PlayScene::RegenUnit): раз в 20 с, юниты выходят по одному раз в 0.3 с,
    // каждая 7-я волна — "стадо": каждый зверь выходит парой.
    float regen_timer_ = 0, queue_timer_ = 0;
    int waves_to_big_ = 7, wave_level_ = 0;
    int wave_count_ = 1;     // PlayManager+0x2c: номер следующей волны
    int wave_unit_level_ = 1;  // PlayManager+0x24: прибавка уровня юнитов текущей волны
    bool stampede_ = false;  // PlayScene+0x38
    std::vector<int> npc_queue_, enemy_queue_;

    int hero_exp_ = 0;
    // Босс (ObjectManager+0xc): один объект на бой, уровень и опыт сохраняются между возрождениями.
    int boss_ = -1, boss_level_ = 1, boss_exp_ = 0, boss_kills_ = 0;
    float boss_regen_t_ = 0;  // ObjectManager+247724
    int merc_ = -1;           // ObjectManager+0x10
    const SkillData* boss_skill_ = nullptr;  // Boss+0x248 (boss_skill_list)
    float boss_skill_t_ = 0;                 // Boss+0x24c: до скилла, с
    std::array<SkillSlot, 4> skills_{};
    int skill_points_ = 0;  // PlayManager+0x28
    float hero_respawn_ = 0;
    int hero_deaths_ = 0;
    int towers_destroyed_ = 0, npc_lost_ = 0;
    float holy_pulse_t_ = 0;  // HolyObject+0x138
    ItemTimers item_t_;
    std::map<int, float> item_cd_;
};

}  // namespace pw
