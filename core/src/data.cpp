#include "pw/data.hpp"
#include "pw/mapgen.hpp"
#include "pw/progress.hpp"
#include "pw/tuning.hpp"

#include <pugixml.hpp>

#include <cstdio>
#include <sstream>

namespace pw {

namespace {

bool open(pugi::xml_document& doc, const std::string& path, std::string& err) {
    auto r = doc.load_file(path.c_str());
    if (!r) {
        err = path + ": " + r.description();
        return false;
    }
    return true;
}

bool truthy(const pugi::xml_attribute& a) {
    std::string v = a.as_string();
    return v == "true" || v == "TRUE" || v == "1";
}

}  // namespace

bool GameData::load(const std::string& root) {
    root_ = root;
    pugi::xml_document doc;

    if (!open(doc, root + "/Data/unit_list.xml", error_)) return false;
    for (auto e : doc.child("unit_table").children("unit")) {
        UnitData u;
        u.id = e.attribute("id").as_int();
        u.type = e.attribute("type").as_string();
        u.name = e.attribute("name").as_string();
        u.order = e.attribute("order").as_int();
        u.exp = e.attribute("exp").as_int();
        u.leaf = truthy(e.attribute("leaf"));
        u.cost = tune::scale(u.leaf, e.attribute("cost").as_int());
        u.normal = e.attribute("normal").as_int();
        u.hard = e.attribute("hard").as_int();
        u.hell = e.attribute("hell").as_int();
        u.unit_point = e.attribute("unit_point").as_int();
#define F(x) u.x = e.attribute(#x).as_int()
        F(hp); F(mp); F(speed); F(power); F(armor); F(critical); F(delay); F(range);
        F(heal_hp); F(heal_mp); F(grow_hp); F(grow_mp); F(grow_speed); F(grow_power);
        F(grow_armor); F(grow_critical); F(grow_delay); F(grow_range); F(grow_heal_hp);
        F(grow_heal_mp); F(weapon_id); F(weapon_option); F(weapon_grow_option);
#undef F
        unit_by_name_[u.name] = u.id;
        units_[u.id] = std::move(u);
    }

    if (!open(doc, root + "/Data/price_list.xml", error_)) return false;
    auto prices = [&](const char* list, const char* item, std::vector<Price>& out) {
        for (auto e : doc.child("price_list").child(list).children(item))
            out.push_back({truthy(e.attribute("leaf")), tune::scale(truthy(e.attribute("leaf")), e.attribute("price").as_int())});
    };
    prices("unit_slot_list", "slot", prices_.unit_slot);
    prices("once_standby_list", "standby", prices_.once_standby);
    prices("all_standby_list", "standby", prices_.all_standby);

    // DataManager: item_list.dat (тип по строке, время ×1000 в мс — здесь в секундах).
    if (!open(doc, root + "/Data/item_list.xml", error_)) return false;
    static const std::map<std::string, ItemType> item_types = {
        {"hp_potion", ItemType::HpPotion}, {"mp_potion", ItemType::MpPotion}, {"regen_hero", ItemType::RegenHero},
        {"regen_npc", ItemType::RegenNpc}, {"recall", ItemType::Recall}, {"short_skill", ItemType::ShortSkill},
        {"mercenary", ItemType::Mercenary}, {"all_potion", ItemType::AllPotion},
        {"clear_potion", ItemType::ClearPotion}, {"delay_up", ItemType::DelayUp}, {"speed_up", ItemType::SpeedUp},
        {"critical_up", ItemType::CriticalUp}, {"skill_up", ItemType::SkillUp}, {"tower_up", ItemType::TowerUp},
        {"npc_lv_up", ItemType::NpcLvUp}, {"build", ItemType::Build}, {"exp_up", ItemType::ExpUp},
        {"heal_npc", ItemType::HealNpc}};
    for (auto e : doc.child("item_table").children("item")) {
        ItemData it;
        it.id = e.attribute("id").as_int();
        it.name = e.attribute("name").as_string();
        it.leaf = std::string(e.attribute("leaf").as_string()) == "true";
        it.cost = tune::scale(it.leaf, e.attribute("cost").as_int());
        it.time = e.attribute("time").as_float();
        auto t = item_types.find(e.attribute("type").as_string());
        it.type = t == item_types.end() ? ItemType::None : t->second;
        it.value = e.attribute("value").as_int();
        items_[it.id] = it;
    }
    if (!open(doc, root + "/Data/shop_list.xml", error_)) return false;
    auto shop = [&](const char* list, std::vector<ShopEntry>& out) {
        for (auto e : doc.child("shop_table").child(list).children("item")) {
            ShopEntry s;
            std::string type = e.attribute("type").as_string();
            s.kind = type == "sp" ? ShopKind::Sp : type == "gold" ? ShopKind::Gold : ShopKind::Item;
            s.count = e.attribute("count").as_int();
            s.leaf = std::string(e.attribute("leaf").as_string()) == "true";
            s.cost = e.attribute("cost").as_int();
            // Лоты PLANT POINTS дешевеют; продажа листьев (gold) — только по курсу биржи, цена в листьях та же.
            if (s.kind == ShopKind::Sp) s.cost = tune::scale(s.leaf, s.cost);
            if (s.kind == ShopKind::Gold) s.count = std::max(1, int(std::lround(float(s.count) * tune::sell_gold())));
            s.discount = e.attribute("discount_per").as_int();
            if (s.kind == ShopKind::Item && !(s.item = item(e.attribute("item_id").as_int()))) continue;
            out.push_back(s);
        }
    };
    shop("item_list", shop_items_);
    shop("gold_list", shop_gold_);
    // Вкладка LEAF — биржа порта: лоты листьев за золото, цена плавающая (Progress::leaf_price).
    // Размеры лотов — первые пачки leaf_shop_global (в оригинале — за деньги) и 10 для мелкой покупки.
    for (int n : {10}) shop_leaf_.push_back({ShopKind::Leaf, nullptr, n, false, 0, 0});
    for (auto e : doc.child("shop_table").child("leaf_shop_global").children("item"))
        if (int n = e.attribute("leaf").as_int(); n <= 500) shop_leaf_.push_back({ShopKind::Leaf, nullptr, n, false, 0, 0});

    if (!open(doc, root + "/Data/achievement_list.xml", error_)) return false;
    {
        static const char* types[] = {"", "unit_unlock", "hero_unlock", "boss_kill", "normal_3star", "gold", "buy_leaf",
                                      "use_hp_potion", "use_mp_potion", "use_rebirth", "use_recall", "use_regen",
                                      "hard_clear", "hell_clear"};
        for (auto e : doc.child("achievement_table").children("achievement")) {
            AchievementData a;
            a.id = e.attribute("id").as_int();
            std::string t = e.attribute("type").as_string();
            for (int i = 1; i < 14; ++i)
                if (t == types[i]) a.type = i;
            a.value = e.attribute("value").as_int();
            a.reward_type = e.attribute("reward_type").as_string();
            a.reward_id = e.attribute("reward_id").as_int();
            a.reward_count = e.attribute("reward_count").as_int();
            achievements_.push_back(a);
        }
    }

    if (!open(doc, root + "/Data/tower_list.xml", error_)) return false;
    for (auto e : doc.child("tower_table").children("tower")) {
        TowerData t;
        t.id = e.attribute("id").as_int();
        t.name = e.attribute("name").as_string();
#define F(x) t.x = e.attribute(#x).as_int()
        F(exp); F(hp); F(power); F(armor); F(delay); F(range); F(heal_hp); F(weapon_id); F(weapon_option);
#undef F
        towers_[t.name] = t;
    }

    if (!open(doc, root + "/Data/weapon_list.xml", error_)) return false;
    for (auto e : doc.child("weapon_table").children("weapon")) {
        WeaponData w;
        w.id = e.attribute("id").as_int();
        w.name = e.attribute("name").as_string();
        w.type = e.attribute("type").as_string();
        w.attack_type = e.attribute("attack_type").as_string();
        w.resource = e.attribute("resource").as_string();
        w.attribute = e.attribute("attribute").as_string();
        {
            const std::string& t = w.type;
            w.delivery = t == "2d_bullet" ? Delivery::Bullet : t == "2d_drop" ? Delivery::Drop
                       : t == "line" ? Delivery::Line : t == "effect" ? Delivery::Effect
                       : t == "effect_bullet" ? Delivery::EffectBullet : t == "2d_bullet_effect" ? Delivery::BulletEffect
                       : t == "2d_multi_round" ? Delivery::MultiRound : t == "3d" ? Delivery::Model3d : Delivery::Body;
            const std::string& a = w.attack_type;
            w.attack = a == "splash" ? AttackType::Splash : a == "piercing" ? AttackType::Piercing
                     : a == "round" ? AttackType::Round : a == "jump" ? AttackType::Jump : AttackType::Single;
            const std::string& b = w.attribute;
            w.attr = b == "stun" ? Attribute::Stun : b == "slow" ? Attribute::Slow : b == "poison" ? Attribute::Poison
                   : b == "return" ? Attribute::Return : Attribute::None;
        }
        w.speed = e.attribute("speed").as_int();
        w.curve = truthy(e.attribute("curve"));
        w.trail = truthy(e.attribute("trail"));
        w.quake = truthy(e.attribute("quake"));
        w.height_rate = e.attribute("height_rate").as_float();
        w.damage_effect_id = e.attribute("damage_effect_id").as_int();
        w.start_effect_id = e.attribute("start_effect_id").as_int();
        w.end_effect_id = e.attribute("end_effect_id").as_int();
        w.damage_effect_name = e.attribute("damage_effect_name").as_string();
        w.start_effect_name = e.attribute("start_effect_name").as_string();
        w.end_effect_name = e.attribute("end_effect_name").as_string();
        w.start_sound = e.attribute("start_sound").as_string();
        w.end_sound = e.attribute("end_sound").as_string();
        weapons_[w.id] = w;
    }

    if (!open(doc, root + "/Data/effect_list.xml", error_)) return false;
    for (auto e : doc.child("effect_table").children("effect")) {
        EffectData f;
        f.id = e.attribute("id").as_int();
        f.name = e.attribute("name").as_string();
        f.type = e.attribute("type").as_string();
        f.target = e.attribute("target").as_string();
        f.resource = e.attribute("resource").as_string();
        effects_[f.id] = f;
    }

    if (!open(doc, root + "/Data/skill_list.xml", error_)) return false;
    for (auto e : doc.child("skill_table").children("skill")) {
        SkillData k;
        k.id = e.attribute("id").as_int();
        k.name = e.attribute("name").as_string();
        std::string type = e.attribute("type").as_string();
        k.type = type == "buff" ? SkillType::Buff : type == "multi_buff" ? SkillType::MultiBuff : SkillType::Weapon;
        static const std::map<std::string, Attr> attrs = {
            {"hp", Attr::Hp}, {"mp", Attr::Mp}, {"power", Attr::Power}, {"armor", Attr::Armor},
            {"damage", Attr::Damage}, {"critical", Attr::Critical}, {"hp_sec", Attr::HpSec},
            {"mp_sec", Attr::MpSec}, {"hp_option", Attr::HpOption}, {"mp_option", Attr::MpOption},
            {"return", Attr::Return}, {"delay", Attr::Delay}, {"speed", Attr::Speed}, {"range", Attr::Range},
            {"mp_discount", Attr::MpDiscount}, {"armor_per", Attr::ArmorPer}, {"berserker", Attr::Berserker},
            {"berserker2", Attr::Berserker2}, {"weapon", Attr::Weapon}};
        auto a = attrs.find(e.attribute("attribute").as_string());
        k.attr = a == attrs.end() ? Attr::Damage : a->second;
        k.active = truthy(e.attribute("active"));
        k.leaf = truthy(e.attribute("leaf"));
        k.cost = e.attribute("cost").as_int();
        k.value1 = e.attribute("value_1").as_int();
        k.grow1 = e.attribute("grow_value_1").as_int();
        k.value2 = e.attribute("value_2").as_int();
        k.grow2 = e.attribute("grow_value_2").as_int();
        k.range = e.attribute("range").as_int();
        k.delay = e.attribute("delay").as_int();
        k.mp = e.attribute("mp").as_int();
        k.grow_mp = e.attribute("grow_mp").as_int();
        k.effect_id = e.attribute("effect_id").as_int();
        k.weapon_id = e.attribute("weapon_id").as_int();
        k.lv[0] = e.attribute("lv1").as_int();
        k.lv[1] = e.attribute("lv2").as_int();
        k.lv[2] = e.attribute("lv3").as_int();
        k.sound = e.attribute("sound").as_string();
        skills_[k.id] = k;
    }
    if (!open(doc, root + "/Data/hero_skill_list.xml", error_)) return false;
    for (auto h : doc.child("hero_skill_list").children("hero"))
        for (auto k : h.children("skill")) hero_skills_[h.attribute("id").as_int()].push_back(k.attribute("id").as_int());
    if (!open(doc, root + "/Data/boss_skill_list.xml", error_)) return false;
    for (auto b : doc.child("boss_skill_list").children("boss"))
        boss_skills_[b.attribute("id").as_int()] = b.attribute("skill_id").as_int();

    if (!open(doc, root + "/Data/object_list.xml", error_)) return false;
    for (auto e : doc.child("object_list").children("object")) {
        ObjectInfo o;
        o.name = e.attribute("name").as_string();
        o.type = e.attribute("type").as_string();
        std::sscanf(e.attribute("size").as_string("1 1"), "%d %d", &o.w, &o.h);
        for (auto r : e.children("resource"))
            o.resources.push_back({r.attribute("name").as_string(), r.attribute("model").as_string(),
                                   r.attribute("scale").as_float(1)});
        objects_[o.name] = o;
    }

    if (!open(doc, root + "/Data/string_table.xml", error_)) return false;
    for (auto e : doc.child("string_table").children("string")) {
        auto& m = strings_[e.attribute("id").as_string()];
        for (auto a : e.attributes()) {
            std::string n = a.name();
            if (n.rfind("str_", 0) != 0) continue;
            // Переносы в таблице записаны текстом "\n" (TextBox оригинала разбирает их сам).
            std::string v = a.as_string();
            for (size_t i = 0; (i = v.find("\\n", i)) != std::string::npos;) v.replace(i, 2, "\n");
            m[n.substr(4)] = v;
        }
    }
    return true;
}

const UnitData* GameData::unit(int id) const {
    auto it = units_.find(id);
    return it == units_.end() ? nullptr : &it->second;
}

const UnitData* GameData::unit(const std::string& name) const {
    auto it = unit_by_name_.find(name);
    return it == unit_by_name_.end() ? nullptr : unit(it->second);
}

const TowerData* GameData::tower(const std::string& name) const {
    auto it = towers_.find(name);
    return it == towers_.end() ? nullptr : &it->second;
}

const ItemData* GameData::item(int id) const {
    auto it = items_.find(id);
    return it == items_.end() ? nullptr : &it->second;
}

const SkillData* GameData::skill(int id) const {
    auto it = skills_.find(id);
    return it == skills_.end() ? nullptr : &it->second;
}

std::vector<int> GameData::hero_skills(int hero_unit_id) const {
    auto it = hero_skills_.find(hero_unit_id);
    return it == hero_skills_.end() ? std::vector<int>{} : it->second;
}

int GameData::boss_skill(int unit_id) const {
    auto it = boss_skills_.find(unit_id);
    return it == boss_skills_.end() ? 0 : it->second;
}

const WeaponData* GameData::weapon(int id) const {
    auto it = weapons_.find(id);
    return it == weapons_.end() ? nullptr : &it->second;
}

const EffectData* GameData::effect(int id) const {
    auto it = effects_.find(id);
    return it == effects_.end() ? nullptr : &it->second;
}

const EffectData* GameData::effect(const std::string& name) const {
    for (auto& [id, e] : effects_)
        if (e.name == name) return &e;
    return nullptr;
}

const ObjectInfo* GameData::object(const std::string& name) const {
    auto it = objects_.find(name);
    return it == objects_.end() ? nullptr : &it->second;
}

std::string GameData::text(const std::string& id, const std::string& lang) const {
    auto it = strings_.find(id);
    if (it == strings_.end()) return id;
    auto jt = it->second.find(lang);
    if (jt == it->second.end() || jt->second.empty() || jt->second == "0") return id;
    return jt->second;
}

// Цель этапа порта: с 20-го по кругу Survive, Capture, Destroy, Escort, Boss, Capture. Оценка (звёзды) считается от
// Progress::stage_score по «нормативному» времени цели: 3 звезды — уложиться в норму без смертей героя.
static void apply_port_objective(const std::string& file, StageData& out) {
    int n = 0;
    if (std::sscanf(file.c_str(), "stage_%d", &n) != 1 || n < tune::first_objective_stage()) return;
    if (tune::big_maps()) {
        // Карта порта: планировка по кругу, биом по номеру этапа (1–30 лес, 31–60 зима, 61+ пустыня), размер плавает.
        static const char* const kLayouts[] = {"triple", "river", "ring", "fork"};
        GenSpec g;
        g.layout = kLayouts[(n - tune::first_objective_stage()) % 4];
        g.w = 72 + (n * 7) % 16;
        g.h = 52 + (n * 5) % 12;
        g.seed = unsigned(n);
        g.biome = n <= 30 ? 0 : n <= 60 ? 1 : 2;
        g.towers = 2 + std::min((n - tune::first_objective_stage()) / 10, 4);
        out.map = gen_name(g);
    }
    if (!tune::objectives()) return;
    static const ObjType kCycle[] = {ObjType::Survive, ObjType::Capture, ObjType::Destroy,
                                     ObjType::Escort,  ObjType::Boss,    ObjType::Capture};
    int k = (n - tune::first_objective_stage()) % 6, grow = std::min(n - tune::first_objective_stage(), 40);
    Objective o;
    o.type = kCycle[k];
    float par = 0;
    switch (o.type) {
    case ObjType::Survive: o.time = float(180 + grow * 3), par = o.time; break;
    case ObjType::Capture: o.time = 60.f, o.points = k == 5 ? 2 : 3, par = 300.f; break;
    case ObjType::Escort: par = 240.f; break;
    case ObjType::Boss: o.count = 2, par = 300.f; break;
    case ObjType::Destroy: break;
    }
    out.objective = o;
    if (o.type == ObjType::Destroy) return;
    for (Mission& m : out.missions) {
        m.grade2 = Progress::stage_score(int(par * 1.05f), 0, 0);
        m.grade1 = Progress::stage_score(int(par * 1.6f), 0, 0);
    }
}

bool GameData::load_stage(const std::string& file, StageData& out) const {
    pugi::xml_document doc;
    std::string err;
    if (!open(doc, root_ + "/Stage/" + file + ".xml", err)) return false;
    auto s = doc.child("stage");
    out = {};
    out.map = s.child_value("map");
    out.unit_point = std::atoi(s.child_value("unit_point"));
    out.start_level = std::max(1, std::atoi(s.child_value("start_level")));
    for (auto m : s.children("mission")) {
        Mission ms;
        ms.level = m.attribute("level").as_int(1);
        for (auto e : m.child("enemy_list").children("enemy")) ms.enemies.push_back(e.child_value());
        ms.boss = m.child_value("boss");
        for (auto r : m.children("reward"))
            ms.rewards.push_back({r.attribute("type").as_string(), r.attribute("rand").as_int(),
                                  r.attribute("start_count").as_int(), r.attribute("end_count").as_int(),
                                  std::atoi(r.child_value())});
        ms.grade1 = std::atoi(m.child_value("grade1"));
        ms.grade2 = std::atoi(m.child_value("grade2"));
        out.missions.push_back(std::move(ms));
    }
    apply_port_objective(file, out);
    return !out.map.empty();
}

bool GameData::load_map(const std::string& file, MapData& out) const {
    if (GenSpec spec; parse_gen_spec(file, spec)) return generate_map(spec, out);  // карта порта, в памяти
    pugi::xml_document doc;
    std::string err;
    if (!open(doc, root_ + "/Map/" + file, err)) return false;
    auto m = doc.child("map");
    out = {};
    std::sscanf(m.child("info").child_value("size"), "%d %d", &out.w, &out.h);
    auto tile = m.child("info").child("tile");
    out.tile_src = tile.attribute("src").as_string("tile.png");
    std::sscanf(tile.attribute("size").as_string("32 32"), "%d %d", &out.tile_w, &out.tile_h);
    std::istringstream ts(m.child_value("tile_map"));
    out.tiles.assign(out.w * out.h, 0);
    for (int i = 0, v; i < out.w * out.h && ts >> v; ++i) out.tiles[i] = v;
    for (auto o : m.child("obj_list").children("obj")) {
        MapObject mo;
        mo.type = o.attribute("type").as_string();
        mo.name = o.attribute("name").as_string();
        std::sscanf(o.attribute("tile").as_string("0 0"), "%d %d", &mo.tx, &mo.ty);
        mo.direction = o.attribute("direction").as_int();
        out.objects.push_back(mo);
    }
    return out.w > 0 && out.h > 0;
}

bool GameData::load_worldmap(std::vector<WorldmapStage>& out) const {
    pugi::xml_document doc;
    std::string err;
    if (!open(doc, root_ + "/Data/worldmap_data.xml", err)) return false;
    out.clear();
    for (auto e : doc.child("worldmap").children("stage")) {
        WorldmapStage w;
        w.num = e.attribute("num").as_int();
        std::sscanf(e.attribute("pos").as_string("0 0"), "%f %f", &w.x, &w.y);
        out.push_back(w);
    }
    return !out.empty();
}

}  // namespace pw
