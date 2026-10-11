// Симуляция боя на стадии: герой, союзные волны, звери, башни, святилища, снаряды.
// Восстановлено по libGame.so (ObjectManager, PlayScene::RegenUnit, AttackableUnit, Weapon).
// Единицы — пиксели оригинала: тайл 32 px, скорость в px/с, время в секундах.
#pragma once

#include "pw/data.hpp"
#include "pw/grid.hpp"
#include "pw/model.hpp"

#include <array>
#include <random>
#include <string>
#include <vector>

namespace pw {

enum class Side { Player, Enemy, Neutral };
enum class Kind { Hero, Npc, Enemy, Mercenary, Boss, Tower, Holy, Prop };
enum class State { Idle, Move, Attack, Dead };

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
    float delay = 1, range = 0, speed = 0, splash = 0;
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
    bool forced_target = false;  // герой атакует указанную цель, а не ближайшую

    std::vector<std::pair<float, float>> path;
    size_t path_i = 0;
    float path_goal_x = -1, path_goal_y = -1, repath_t = 0;
    float scan_t = 0, regen_t = 0;
    float dead_t = 0;
    bool removed = false;
};

struct Projectile {
    int id = 0;
    int owner = -1, target = -1;
    Side side = Side::Neutral;
    const WeaponData* weapon = nullptr;
    float x = 0, y = 0, z = 0;
    float tx = 0, ty = 0, tz = 0;
    float sx = 0, sy = 0, sz = 0;  // старт — для дуги
    float speed = 0, t = 0, total = 0;
    int damage = 0, critical = 0;
    float splash = 0;
    bool alive = true;
};

struct Event {
    enum Type { Hit, Crit, Death, Shot, Wave, BigWave, Win, Lose, LevelUp, Sound, Effect, Respawn };
    Type type;
    int unit = -1;   // кто получил / кто умер / кто стрелял
    int value = 0;   // урон и т.п.
    float x = 0, y = 0;
    std::string name;  // звук или эффект
};

struct StageSetup {
    std::string stage = "stage_001";
    int difficulty = 0;          // 0 normal, 1 hard, 2 hell
    int hero_unit_id = 1;        // leafy
    int hero_level = 1;
    std::vector<int> unit_tray;  // NPC в союзной волне; пусто — подобрать по unit_point
    // Очки характеристик героя из мета-игры (награда "sp"): атака, броня, скорость, HP, MP.
    std::array<int, 5> hero_stats{};
};

class World {
public:
    World(const GameData& data, ResourceLibrary& res) : data_(data), res_(res) {}

    bool start(const StageSetup& setup);
    void step(float dt);

    void order_move(float x, float y);
    void order_attack(int unit_id);

    const std::vector<Unit>& units() const { return units_; }
    const std::vector<Projectile>& projectiles() const { return projectiles_; }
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
    int hero_exp() const { return hero_exp_; }
    int hero_exp_next() const;
    float hero_respawn() const { return hero_respawn_; }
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
    bool in_reach(const Unit& u, const Unit& t) const;
    void move_towards(Unit& u, float gx, float gy, float dt);
    void fire(Unit& u);
    void deal_damage(Unit* attacker, Unit& t, int damage, int critical, const WeaponData* w);
    void splash_damage(Unit* attacker, Side side, float x, float y, float r, int damage, int critical,
                       const WeaponData* w);
    void kill(Unit& u, Unit* killer);
    void update_projectiles(float dt);
    void separate(float dt);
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
    std::vector<Event> events_;
    std::mt19937 rng_{12345};
    std::string error_;

    int next_id_ = 1, next_proj_ = 1;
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
    float hero_respawn_ = 0;
    float holy_pulse_t_ = 0;  // HolyObject+0x138
};

}  // namespace pw
