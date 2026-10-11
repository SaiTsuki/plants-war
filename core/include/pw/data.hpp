// Табличные данные игры: юниты, башни, оружие, стадии, карты, объекты.
// Имена полей совпадают с атрибутами XML оригинала (Data/*.xml после import_apk.py).
#pragma once

#include <map>
#include <string>
#include <vector>

namespace pw {

struct UnitData {
    int id = 0;
    std::string type;  // player | npc | enemy | mercenary
    std::string name;
    int order = 0, exp = 0, cost = 0, unit_point = 0;
    bool leaf = false;
    int normal = 0, hard = 0, hell = 0;  // условия открытия
    int hp = 0, mp = 0, speed = 0, power = 0, armor = 0, critical = 0;
    int delay = 0, range = 0, heal_hp = 0, heal_mp = 0;
    int grow_hp = 0, grow_mp = 0, grow_speed = 0, grow_power = 0, grow_armor = 0;
    int grow_critical = 0, grow_delay = 0, grow_range = 0, grow_heal_hp = 0, grow_heal_mp = 0;
    int weapon_id = 0, weapon_option = 0, weapon_grow_option = 0;
};

struct TowerData {
    int id = 0;
    std::string name;
    int exp = 0, hp = 0, power = 0, armor = 0, delay = 0, range = 0, heal_hp = 0;
    int weapon_id = 0, weapon_option = 0;
};

// Коды как в DataManager::LoadWeaponData (WeaponData+0x1c / +0x20 / +0x24).
enum class Delivery { Body = 0, Bullet = 1, Line = 3, Drop = 4, EffectBullet = 5, Effect = 6, Model3d = 7,
                      BulletEffect = 8, MultiRound = 9 };
enum class AttackType { Single = 0, Piercing = 1, Splash = 2, Round = 3, Jump = 4 };  // "line" -> Single
enum class Attribute { None = 0, Stun = 1, Slow = 2, Poison = 3, Return = 4 };

struct WeaponData {
    int id = 0;
    Delivery delivery = Delivery::Body;
    AttackType attack = AttackType::Single;
    Attribute attr = Attribute::None;
    std::string name;
    std::string type;         // body | 2d_bullet | 2d_bullet_effect | 2d_drop | 2d_multi_round | effect | effect_bullet | line
    std::string attack_type;  // single | splash | piercing | round | line | jump
    std::string resource;
    std::string attribute;    // poison | return | slow | stun
    int speed = 0;
    bool curve = false, trail = false, quake = false;
    float height_rate = 0;
    int damage_effect_id = 0, start_effect_id = 0, end_effect_id = 0;
    std::string damage_effect_name, start_effect_name, end_effect_name;
    std::string start_sound, end_sound;
};

struct EffectData {
    int id = 0;
    std::string name, type, target, resource;
};

struct ObjectInfo {
    std::string name, type;
    int w = 1, h = 1;  // занимаемые клетки карты
    struct Resource { std::string name, model; float scale = 1; };
    std::vector<Resource> resources;
};

struct MapObject {
    std::string type, name;
    int tx = 0, ty = 0, direction = 0;
};

struct MapData {
    int w = 0, h = 0;
    std::string tile_src;
    int tile_w = 32, tile_h = 32;
    std::vector<int> tiles;  // w*h, построчно
    std::vector<MapObject> objects;
};

struct Reward {
    std::string type;  // sp | item | leaf
    int rand = 0, start_count = 0, end_count = 0, item = 0;
};

struct Mission {
    int level = 1;
    std::vector<std::string> enemies;
    std::string boss;  // зверь-босс миссии (PlayManager+0x140)
    std::vector<Reward> rewards;
    int grade1 = 0, grade2 = 0;
};

struct StageData {
    std::string map;
    int unit_point = 0;
    int start_level = 1;
    std::vector<Mission> missions;  // по сложности: normal, hard, hell
};

class GameData {
public:
    // root — каталог data/ (содержимое assets/res оригинала).
    bool load(const std::string& root);
    std::string error() const { return error_; }
    const std::string& root() const { return root_; }

    const UnitData* unit(int id) const;
    const UnitData* unit(const std::string& name) const;
    const TowerData* tower(const std::string& name) const;
    const WeaponData* weapon(int id) const;
    const EffectData* effect(int id) const;
    const ObjectInfo* object(const std::string& name) const;
    std::string text(const std::string& id, const std::string& lang = "eng") const;

    bool load_stage(const std::string& file, StageData& out) const;  // "stage_001"
    bool load_map(const std::string& file, MapData& out) const;      // "map_01.xml"

    const std::map<int, UnitData>& units() const { return units_; }

private:
    std::string root_, error_;
    std::map<int, UnitData> units_;
    std::map<std::string, int> unit_by_name_;
    std::map<std::string, TowerData> towers_;
    std::map<int, WeaponData> weapons_;
    std::map<int, EffectData> effects_;
    std::map<std::string, ObjectInfo> objects_;
    std::map<std::string, std::map<std::string, std::string>> strings_;
};

}  // namespace pw
