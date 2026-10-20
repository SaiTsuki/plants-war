// Табличные данные игры: юниты, башни, оружие, стадии, карты, объекты.
// Имена полей совпадают с атрибутами XML оригинала (Data/*.xml после import_apk.py).
#pragma once

#include <cstdint>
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

// Атрибут баффа/скилла (ATTRIBUTE в DataManager::DataManager; имена — строки из libGame.so).
enum class Attr {
    Hp = 0, Mp = 1, Power = 2, Armor = 3, Damage = 4, Critical = 5, HpSec = 6, MpSec = 7, HpOption = 8,
    MpOption = 9, Return = 10, Delay = 11, Speed = 12, Range = 13, MpDiscount = 14, Slow = 15, Stun = 16,
    ArmorPer = 17, Berserker = 18, Berserker2 = 19, Weapon = 20,
    DelayPer = 21, SpeedPer = 22, CriticalPer = 23, ExpDouble = 24, Poison = 25,
};

// Тип скилла (SKILL_TYPE): оружие, бафф на героя и союзников рядом, бафф на героя.
enum class SkillType { Weapon = 1, MultiBuff = 2, Buff = 3 };

// skill_list.xml (DataManager::LoadSkillData). Значение уровня L (1..3): value + grow * (L - 1).
struct SkillData {
    int id = 0;
    std::string name;
    SkillType type = SkillType::Weapon;  // +0x1c
    Attr attr = Attr::Damage;            // +0x20
    bool active = false;                 // +0x24: активный (кнопка) или пассивный
    bool leaf = false;
    int cost = 0;
    int value1 = 0, grow1 = 0;  // урон или сила баффа
    int value2 = 0, grow2 = 0;  // option оружия или длительность баффа, с
    int range = 0;              // +0x3c
    int delay = 0;              // +0x40: перезарядка, с
    int mp = 0, grow_mp = 0;    // +0x44/+0x48
    int effect_id = 0, weapon_id = 0;
    int lv[3] = {0, 0, 0};      // +0x6c..+0x74: уровень героя для 1-го, 2-го, 3-го уровня скилла
    std::string sound;
    int v1(int level) const { return value1 + grow1 * (level - 1); }
    int v2(int level) const { return value2 + grow2 * (level - 1); }
    int mp_cost(int level) const { return mp + grow_mp * (level - 1); }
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
    // Карты порта (core/src/mapgen.cpp): слой земли 0 трава, 1 дорога, 2 лес (непроходим); у карт оригинала пуст.
    std::vector<uint8_t> ground;
    std::vector<std::pair<int, int>> spots;  // тайлы-центры площадок для точек захвата, по порядку layout'а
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

// Цель миссии (свободный параметр порта: в оригинале всегда «снести святилище зверей»).
// Survive — продержаться time с (святилище зверей неуязвимо); Capture — владеть большинством точек между святилищами
// суммарно time с; Escort — довести караван до флага; Boss — убить босса count раз.
enum class ObjType { Destroy, Survive, Boss, Capture, Escort };
struct Objective {
    ObjType type = ObjType::Destroy;
    float time = 0;  // Survive/Capture: секунд
    int count = 0;   // Boss: убийств
    int points = 0;  // Capture: число точек
};

struct StageData {
    std::string map;
    Objective objective;
    int unit_point = 0;
    int start_level = 1;
    std::vector<Mission> missions;  // по сложности: normal, hard, hell
};

// price_list: цены ячеек отряда и PLANT POINTS (num — какая по счёту покупка, с 1).
struct Price {
    bool leaf = false;
    int price = 0;
};
struct PriceList {
    std::vector<Price> unit_slot;     // 4-я, 5-я, 6-я ячейка отряда
    std::vector<Price> once_standby;  // +1 PLANT POINTS на этой стадии и сложности
    std::vector<Price> all_standby;   // +1 PLANT POINTS на всех стадиях
};

// Тип предмета (ItemData+0x28, DataManager: строка type из item_list).
enum class ItemType {
    None = 0, HpPotion = 1, MpPotion = 2, RegenHero = 3, RegenNpc = 4, Recall = 5, ShortSkill = 6,
    Mercenary = 7, AllPotion = 8, ClearPotion = 9, DelayUp = 10, SpeedUp = 11, CriticalUp = 12, SkillUp = 13,
    TowerUp = 14, NpcLvUp = 15, Build = 16, ExpUp = 17, HealNpc = 18,
};

// item_list.xml (ItemData, 0x34 байта).
struct ItemData {
    int id = 0;            // +0x18
    std::string name;      // "red potion" — и ролик иконки в item_icon_ani
    bool leaf = false;     // +0x1c: цена в листьях (только строка "true")
    int cost = 0;          // +0x20: цена одной штуки
    float time = 0;        // +0x24: перезарядка в бою, с
    ItemType type = ItemType::None;  // +0x28
    int value = 0;         // +0x2c: HP/MP зелья, % лечения, id наёмника, длительность эликсира, с
};

// Позиция магазина (shop_list.xml, SHOP_DATA): предмет пачкой, очки sp, золото за листья.
// Leaf — биржа порта: лоты листьев за золото по плавающему курсу (Progress::leaf_price).
enum class ShopKind { Item = 0, Sp = 1, Gold = 2, Leaf = 3 };
struct ShopEntry {
    ShopKind kind = ShopKind::Item;
    const ItemData* item = nullptr;  // [0]
    int count = 0;                   // [1]
    bool leaf = false;               // [3] — у предмета берётся из ItemData
    int cost = 0;                    // [4] — у предмета: count · cost · (100 − скидка) / 100
    int discount = 0;                // [5], %
    bool pay_leaf() const { return item ? item->leaf : leaf; }
    int price() const { return item ? count * item->cost * (100 - discount) / 100 : cost; }
};

// Достижение (achievement_list.xml; тип — номер счётчика PlayManager+0xf80, Achievement::CheckList).
// Типы 4/12/13 считаются по стадиям (GetNormal3StarCount/GetHardClearCount/GetHellClearCount).
struct AchievementData {
    int id = 0;
    int type = 0;   // 1 unit_unlock, 2 hero_unlock, 3 boss_kill, 4 normal_3star, 5 gold, 6 buy_leaf, 7 use_hp_potion,
                    // 8 use_mp_potion, 9 use_rebirth, 10 use_recall, 11 use_regen, 12 hard_clear, 13 hell_clear
    int value = 0;
    std::string reward_type;  // item | leaf | gold
    int reward_id = 0, reward_count = 0;
};

// Точка стадии на карте мира (worldmap_data): смещение от центра листа по X и сверху по Y, px.
struct WorldmapStage {
    int num = 0;
    float x = 0, y = 0;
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
    const SkillData* skill(int id) const;
    std::vector<int> hero_skills(int hero_unit_id) const;  // hero_skill_list: 4 ячейки
    int boss_skill(int unit_id) const;                     // boss_skill_list, 0 — нет
    const std::map<int, SkillData>& skills() const { return skills_; }
    const ObjectInfo* object(const std::string& name) const;
    std::string text(const std::string& id, const std::string& lang = "eng") const;

    bool load_stage(const std::string& file, StageData& out) const;  // "stage_001"
    bool load_map(const std::string& file, MapData& out) const;      // "map_01.xml"
    // WorldmapScene::LoadWorldmapData: 100 стадий, по 50 на лист карты.
    bool load_worldmap(std::vector<WorldmapStage>& out) const;
    const PriceList& prices() const { return prices_; }
    const ItemData* item(int id) const;
    const std::vector<AchievementData>& achievements() const { return achievements_; }
    const std::map<int, ItemData>& items() const { return items_; }
    // Shop: вкладки ITEM (item_list), GOLD (gold_list), LEAF (биржа: лоты листьев за золото).
    const std::vector<ShopEntry>& shop_items() const { return shop_items_; }
    const std::vector<ShopEntry>& shop_gold() const { return shop_gold_; }
    const std::vector<ShopEntry>& shop_leaf() const { return shop_leaf_; }

    const std::map<int, UnitData>& units() const { return units_; }
    const std::map<int, WeaponData>& weapons() const { return weapons_; }
    const std::map<int, EffectData>& effects() const { return effects_; }
    const EffectData* effect(const std::string& name) const;

private:
    std::string root_, error_;
    std::map<int, UnitData> units_;
    std::map<std::string, int> unit_by_name_;
    std::map<std::string, TowerData> towers_;
    std::map<int, WeaponData> weapons_;
    std::map<int, EffectData> effects_;
    std::map<int, SkillData> skills_;
    std::map<int, std::vector<int>> hero_skills_;
    std::map<int, int> boss_skills_;
    std::map<std::string, ObjectInfo> objects_;
    std::map<std::string, std::map<std::string, std::string>> strings_;
    PriceList prices_;
    std::map<int, ItemData> items_;
    std::vector<ShopEntry> shop_items_, shop_gold_, shop_leaf_;
    std::vector<AchievementData> achievements_;
};

}  // namespace pw
