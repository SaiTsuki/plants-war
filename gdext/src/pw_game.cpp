#include "pw_game.hpp"
#include "pw/tuning.hpp"
#include <cmath>

#include <algorithm>
#include <cstdio>
#include <filesystem>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

namespace godot {

namespace {

std::string str(const String& s) { return s.utf8().get_data(); }
String gstr(const std::string& s) { return String::utf8(s.c_str()); }

const char* kind_name(pw::Kind k) {
    switch (k) {
        case pw::Kind::Hero: return "hero";
        case pw::Kind::Npc: return "npc";
        case pw::Kind::Enemy: return "enemy";
        case pw::Kind::Mercenary: return "mercenary";
        case pw::Kind::Boss: return "boss";
        case pw::Kind::Tower: return "tower";
        case pw::Kind::Holy: return "holy";
        default: return "prop";
    }
}

const char* state_name(pw::State s) {
    switch (s) {
        case pw::State::Move: return "run";
        case pw::State::Attack: return "attack";
        case pw::State::Dead: return "end";
        default: return "stop";
    }
}

const char* event_name(pw::Event::Type t) {
    switch (t) {
        case pw::Event::Hit: return "hit";
        case pw::Event::Crit: return "crit";
        case pw::Event::Death: return "death";
        case pw::Event::Shot: return "shot";
        case pw::Event::Wave: return "wave";
        case pw::Event::BigWave: return "big_wave";
        case pw::Event::Win: return "win";
        case pw::Event::Lose: return "lose";
        case pw::Event::LevelUp: return "level_up";
        case pw::Event::Sound: return "sound";
        case pw::Event::Effect: return "effect";
        case pw::Event::Respawn: return "respawn";
        case pw::Event::Quake: return "quake";
    }
    return "?";
}

}  // namespace

bool PWGame::load(const String& data_dir) {
    std::string root = str(data_dir);
    if (!data_.load(root)) {
        error_ = data_.error();
        return false;
    }
    if (!res_.load(root)) {
        error_ = "нет 3D-ресурсов в " + root;
        return false;
    }
    return true;
}

bool PWGame::start(const String& stage, int hero_unit_id, int difficulty) {
    world_ = std::make_unique<pw::World>(data_, res_);
    pw::StageSetup s;
    s.stage = str(stage);
    s.hero_unit_id = hero_unit_id;
    s.difficulty = difficulty;
    s.hero_stats = progress_.stats(hero_unit_id);
    bot_ = pw::HeroBot{};
    if (!world_->start(s)) {
        error_ = world_->error();
        world_.reset();
        return false;
    }
    return true;
}

bool PWGame::start_from_progress() {
    char name[32];
    std::snprintf(name, sizeof name, "stage_%03d", progress_.stage);
    world_ = std::make_unique<pw::World>(data_, res_);
    pw::StageSetup s;
    s.stage = name;
    s.hero_unit_id = progress_.hero;
    s.difficulty = progress_.difficulty;
    s.hero_stats = progress_.stats(progress_.hero);
    s.unit_tray = progress_.tray_units();
    bot_ = pw::HeroBot{};
    if (!world_->start(s)) {
        error_ = world_->error();
        world_.reset();
        return false;
    }
    return true;
}

bool PWGame::start_infinity() {
    world_ = std::make_unique<pw::World>(data_, res_);
    pw::StageSetup s;
    s.stage = "stage_000";
    s.infinity = true;
    s.difficulty = 0;
    s.hero_unit_id = progress_.hero;
    s.hero_stats = progress_.stats(progress_.hero);
    s.unit_tray = progress_.tray_units();
    bot_ = pw::HeroBot{};
    if (!world_->start(s)) {
        error_ = world_->error();
        world_.reset();
        return false;
    }
    return true;
}

Dictionary PWGame::finish_infinity() {
    Dictionary d;
    if (!world_ || world_->result() == 0) return d;
    pw::StageOutcome o = progress_.settle_infinity(world_->time(), world_->kills(), world_->boss_kills(),
                                                   world_->hero_deaths());
    d["score"] = o.score;
    d["gold"] = o.gold;
    d["time"] = o.time_s;
    d["kills"] = o.kills;
    d["boss_kills"] = o.boss_kills;
    d["deaths"] = o.deaths;
    d["best"] = progress_.infinity_best;
    return d;
}

void PWGame::step(double dt) {
    if (!world_) return;
    world_->step(float(dt));
    if (autoplay_) bot_.update(*world_, float(dt));
}

void PWGame::order_move(const Vector2& pos) {
    if (world_) world_->order_move(pos.x, pos.y);
}

void PWGame::order_hold() {
    if (world_) world_->order_hold();
}

int PWGame::order_units(const PackedInt32Array& ids, int cmd, const Vector2& pos, int target) {
    if (!world_ || cmd < 0 || cmd > int(pw::Cmd::Focus)) return 0;
    std::vector<int> v;
    for (int i = 0; i < ids.size(); ++i) v.push_back(ids[i]);
    return world_->order_units(v, pw::Cmd(cmd), pos.x, pos.y, target);
}

void PWGame::set_rally(const Vector2& pos) {
    if (world_) world_->set_rally(pos.x, pos.y);
}

void PWGame::clear_rally() {
    if (world_) world_->clear_rally();
}

void PWGame::order_attack(int unit_id) {
    if (world_) world_->order_attack(unit_id);
}

Array PWGame::get_units() const {
    Array out;
    if (!world_) return out;
    for (auto& u : world_->units()) {
        Dictionary d;
        d["id"] = u.id;
        d["kind"] = kind_name(u.kind);
        d["side"] = int(u.side);
        d["name"] = gstr(u.name);
        PackedStringArray models;
        for (auto& m : u.models) models.push_back(gstr(m));
        d["models"] = models;
        d["scale"] = u.model_scale;
        d["x"] = u.x;
        d["y"] = u.y;
        d["dir"] = u.dir;
        d["tiles"] = Vector2i(u.tiles_w, u.tiles_h);
        d["state"] = state_name(u.state);
        d["state_time"] = u.state_time;
        d["hp"] = u.hp;
        d["max_hp"] = u.max_hp;
        d["mp"] = u.mp;
        d["max_mp"] = u.max_mp;
        d["level"] = u.level;
        d["target"] = u.target;
        d["size"] = u.size;
        d["caravan"] = u.caravan;
        d["cmd"] = int(u.cmd);
        d["order_x"] = u.order_x;
        d["order_y"] = u.order_y;
        // Эффекты баффов (Unit::AddBuff); при гибели снимаются (Unit::RemoveAllBuffEffect).
        PackedStringArray effects;
        if (u.state != pw::State::Dead)
            for (auto& b : u.buffs)
                if (b.effect > 0)
                    if (auto* e = data_.effect(b.effect)) effects.push_back(gstr(e->name));
        d["effects"] = effects;
        out.push_back(d);
    }
    return out;
}

Array PWGame::get_projectiles() const {
    Array out;
    if (!world_) return out;
    for (auto& p : world_->projectiles()) {
        Dictionary d;
        d["id"] = p.id;
        d["x"] = p.x;
        d["y"] = p.y;
        d["z"] = p.z;
        d["side"] = int(p.side);
        d["resource"] = p.weapon ? gstr(p.weapon->resource) : String();
        d["type"] = p.weapon ? gstr(p.weapon->type) : String();
        d["trail"] = p.weapon && p.weapon->trail;
        out.push_back(d);
    }
    return out;
}

Array PWGame::get_beams() const {
    Array out;
    if (!world_) return out;
    for (auto& b : world_->beams()) {
        Dictionary d;
        d["id"] = b.id;
        d["from"] = Vector2(b.x0, b.y0);
        d["to"] = Vector2(b.x1, b.y1);
        d["side"] = int(b.side);
        d["resource"] = b.weapon ? gstr(b.weapon->resource) : String();
        // Weapon::SetStatus case 3: start_effect у стрелка и damage_effect у цели живут вместе с лучом.
        d["start_effect"] = b.weapon ? gstr(b.weapon->start_effect_name) : String();
        d["end_effect"] = b.weapon ? gstr(b.weapon->damage_effect_name) : String();
        d["owner"] = b.owner;
        d["target"] = b.target;
        out.push_back(d);
    }
    return out;
}

Array PWGame::take_events() {
    Array out;
    if (!world_) return out;
    for (auto& e : world_->take_events()) {
        Dictionary d;
        d["type"] = event_name(e.type);
        d["unit"] = e.unit;
        d["value"] = e.value;
        d["x"] = e.x;
        d["y"] = e.y;
        d["name"] = gstr(e.name);
        out.push_back(d);
    }
    return out;
}

Dictionary PWGame::get_map() const {
    Dictionary d;
    if (!world_) return d;
    auto& m = world_->map();
    d["w"] = m.w;
    d["h"] = m.h;
    d["tile_src"] = gstr(m.tile_src);
    d["tile_w"] = m.tile_w;
    d["tile_h"] = m.tile_h;
    PackedInt32Array tiles;
    for (int t : m.tiles) tiles.push_back(t);
    d["tiles"] = tiles;
    if (!m.ground.empty()) {  // карта порта: слой земли для запечённой текстуры
        PackedByteArray ground;
        ground.resize(int64_t(m.ground.size()));
        for (size_t i = 0; i < m.ground.size(); ++i) ground.set(int64_t(i), m.ground[i]);
        d["ground"] = ground;
    }
    return d;
}

Dictionary PWGame::get_status() const {
    Dictionary d;
    if (!world_) return d;
    d["time"] = world_->time();
    d["result"] = world_->result();
    d["wave"] = world_->wave();
    d["kills"] = world_->kills();
    d["hero"] = world_->hero_id();
    d["hero_exp"] = world_->hero_exp();
    d["hero_exp_next"] = world_->hero_exp_next();
    d["hero_respawn"] = world_->hero_respawn();
    const pw::Unit* boss = world_->unit(world_->boss_id());
    const pw::Mission* m = nullptr;
    auto& ms = world_->stage().missions;
    if (!ms.empty()) m = &ms.front();
    d["boss_name"] = m ? gstr(m->boss) : String();
    d["boss_level"] = boss && boss->state != pw::State::Dead ? boss->level : 0;
    d["boss_respawn"] = world_->boss_respawn();
    d["boss_kills"] = world_->boss_kills();
    return d;
}

Dictionary PWGame::get_objective() const {
    // Цель миссии для HUD: тип, цель по времени/счёту, прогресс, точки захвата, караван и флаг.
    Dictionary d;
    d["type"] = "destroy";
    if (!world_) return d;
    const pw::Objective& o = world_->stage().objective;
    static const char* const kNames[] = {"destroy", "survive", "boss", "capture", "escort"};
    d["type"] = kNames[int(o.type)];
    d["time"] = o.time;
    d["count"] = o.count;
    d["progress"] = world_->objective_progress();
    d["boss_kills"] = world_->boss_kills();
    Array pts;
    for (auto& p : world_->cap_points()) {
        Dictionary q;
        q["x"] = p.x, q["y"] = p.y, q["r"] = p.r, q["owner"] = p.owner;
        pts.push_back(q);
    }
    d["points"] = pts;
    d["caravan"] = world_->caravan_id();
    d["dest_x"] = world_->dest_x();
    d["dest_y"] = world_->dest_y();
    return d;
}

Array PWGame::get_heroes() const {
    Array out;
    for (auto& [id, u] : data_.units()) {
        if (u.type != "player") continue;
        Dictionary d;
        d["id"] = id;
        d["name"] = gstr(u.name);
        d["title"] = gstr(data_.text("unit_name_" + std::to_string(id)));
        d["order"] = u.order;
        out.push_back(d);
    }
    return out;
}

Array PWGame::get_skills() const {
    Array out;
    if (!world_) return out;
    const pw::Unit* h = world_->unit(world_->hero_id());
    for (int i = 0; i < 4; ++i) {
        const pw::SkillSlot& k = world_->skill_slots()[i];
        if (!k.skill) continue;
        Dictionary d;
        d["slot"] = i;
        d["id"] = k.skill->id;
        std::string title = data_.text("skill_name_" + std::to_string(k.skill->id));
        d["name"] = gstr(title.empty() ? k.skill->name : title);
        d["icon"] = gstr(k.skill->name);  // ролик skill_icon_ani — имя скилла из skill_list
        d["info"] = gstr(data_.text("skill_info_" + std::to_string(k.skill->id)));
        d["active"] = k.skill->active;
        d["level"] = k.level;
        d["next_hero_level"] = k.level < 3 ? k.skill->lv[k.level] : 0;
        d["cd"] = k.cd;
        d["cd_full"] = k.cd_full;
        d["mp"] = world_->skill_mp_cost(i);
        d["needs_target"] = world_->skill_needs_target(i);
        d["can_learn"] = world_->can_learn(i);
        d["ready"] = world_->skill_ready(i);
        d["casting"] = h && h->skill_slot == i;
        out.push_back(d);
    }
    return out;
}

int PWGame::get_skill_points() const { return world_ ? world_->skill_points() : 0; }

bool PWGame::learn_skill(int slot) { return world_ && world_->learn_skill(slot); }

bool PWGame::train_hero(bool hp) { return world_ && world_->train_hero(hp); }

bool PWGame::use_skill(int slot, int target_unit, const Vector2& pos) {
    return world_ && world_->use_skill(slot, target_unit, pos.x, pos.y);
}

String PWGame::text(const String& id) const { return gstr(data_.text(str(id))); }

String PWGame::error() const { return gstr(error_); }

Dictionary PWGame::get_effect(const String& name) const {
    Dictionary d;
    const pw::EffectData* e = data_.effect(std::string(name.utf8().get_data()));
    if (!e) return d;
    d["type"] = gstr(e->type);
    d["target"] = gstr(e->target);
    d["resource"] = gstr(e->resource);
    return d;
}

bool PWGame::load_progress(const String& path) {
    std::string p = str(path);
    if (!std::filesystem::exists(p)) {
        progress_.reset();
        return true;
    }
    if (!progress_.load(p)) {
        error_ = progress_.error();
        return false;
    }
    return true;
}

bool PWGame::save_progress(const String& path) {
    if (progress_.save(str(path))) return true;
    error_ = "не записалось сохранение " + str(path);
    return false;
}

void PWGame::reset_progress() { progress_.reset(); }

Dictionary PWGame::get_progress() const {
    const pw::Progress& p = progress_;
    Dictionary d;
    d["gold"] = p.gold;
    d["leaf"] = p.leaf;
    d["sp"] = p.sp;
    d["stage"] = p.stage;
    d["difficulty"] = p.difficulty;
    d["hero"] = p.hero;
    d["stars"] = p.total_stars();
    d["infinity_best"] = p.infinity_best;
    Array clears;
    for (int i = 0; i < 3; ++i) clears.push_back(p.clears(i));
    d["clears"] = clears;
    Array stages;
    for (int n = 1; n <= pw::Progress::kStages; ++n) {
        const pw::StageRecord& r = p.record(n);
        Dictionary e;
        e["open"] = r.open;
        e["hard_open"] = r.hard_open;
        e["hell_open"] = r.hell_open;
        e["grade"] = Array::make(r.grade[0], r.grade[1], r.grade[2]);
        e["best"] = Array::make(r.best[0], r.best[1], r.best[2]);
        stages.push_back(e);
    }
    d["stages"] = stages;
    Array items;  // в порядке получения: [{id, count}]
    for (auto [id, n] : p.items) {
        Dictionary e;
        e["id"] = id;
        e["count"] = n;
        items.push_back(e);
    }
    d["items"] = items;
    d["quick"] = Array::make(p.quick[0], p.quick[1], p.quick[2]);
    d["story2_seen"] = p.story2_seen;
    d["unit_slots"] = p.unit_slots;
    Array tray;
    for (int id : p.tray) tray.push_back(id);
    d["tray"] = tray;
    d["standby_all"] = p.standby_all;
    d["standby_once"] = p.record(p.stage).standby[p.difficulty];
    d["standby_bonus"] = p.standby_bonus();
    d["unit_points_used"] = p.unit_points_used(data_);
    d["stage_points"] = stage_points();
    auto price_list = [&](const std::vector<pw::Price>& v) {
        Array a;
        for (auto& x : v) {
            Dictionary e;
            e["leaf"] = x.leaf;
            e["price"] = x.price;
            a.push_back(e);
        }
        return a;
    };
    d["price_unit_slot"] = price_list(data_.prices().unit_slot);
    d["price_once_standby"] = price_list(data_.prices().once_standby);
    d["price_all_standby"] = price_list(data_.prices().all_standby);
    return d;
}

void PWGame::select_stage(int stage, int difficulty) {
    if (!progress_.stage_open(stage, difficulty)) return;
    progress_.stage = stage;
    progress_.difficulty = difficulty;
}

Array PWGame::get_worldmap() const {
    Array out;
    std::vector<pw::WorldmapStage> wm;
    data_.load_worldmap(wm);
    for (auto& w : wm) {
        Dictionary d;
        d["num"] = w.num;
        d["x"] = w.x;
        d["y"] = w.y;
        out.push_back(d);
    }
    return out;
}

Array PWGame::get_catalog(const String& type) const {
    std::vector<const pw::UnitData*> list;
    std::string t = str(type);
    for (auto& [id, u] : data_.units())
        if (u.type == t) list.push_back(&u);
    std::sort(list.begin(), list.end(), [](auto a, auto b) { return a->order < b->order; });
    Array out;
    for (const pw::UnitData* u : list) {
        Dictionary d;
        d["id"] = u->id;
        d["name"] = gstr(u->name);
        d["title"] = gstr(data_.text("unit_name_" + std::to_string(u->id)));
        d["comment"] = gstr(data_.text((t == "player" ? "hero_info_" : "unit_info_") + std::to_string(u->id)));
        d["cost"] = u->cost;
        d["leaf"] = u->leaf;
        d["normal"] = u->normal;
        d["hard"] = u->hard;
        d["hell"] = u->hell;
        d["unit_point"] = u->unit_point;
        d["power"] = u->power;
        d["armor"] = u->armor;
        d["speed"] = u->speed;
        d["hp"] = u->hp;
        d["mp"] = u->mp;
        d["unlocked"] = t == "player" ? progress_.hero_unlocked(u->id) : progress_.unit_unlocked(u->id);
        // PopupHeroInfo/PopupUnitInfo: описание unit_info_N; у героя — 4 скилла (hero_skill_list).
        d["info"] = gstr(data_.text("unit_info_" + std::to_string(u->id)));
        if (t == "player") {
            Array skills;
            for (int sid : data_.hero_skills(u->id)) {
                const pw::SkillData* k = data_.skill(sid);
                if (!k) continue;
                Dictionary e;
                e["id"] = sid;
                e["icon"] = gstr(k->name);
                e["title"] = gstr(data_.text("skill_name_" + std::to_string(sid)));
                e["info"] = gstr(data_.text("skill_info_" + std::to_string(sid)));
                e["active"] = k->active;
                skills.push_back(e);
            }
            d["skills"] = skills;
        }
        out.push_back(d);
    }
    return out;
}

Array PWGame::get_hero_stats(int hero_id) const {
    Array out;
    for (int v : progress_.stats(hero_id)) out.push_back(v);
    return out;
}

int PWGame::stage_points() const {
    char name[32];
    std::snprintf(name, sizeof name, "stage_%03d", progress_.stage);
    pw::StageData sd;
    return data_.load_stage(name, sd) ? sd.unit_point : 0;
}

String PWGame::unlock_hero(int id) { return gstr(progress_.unlock_hero(data_, id)); }
String PWGame::select_hero(int id) { return gstr(progress_.select_hero(id)); }
String PWGame::add_stat(int hero_id, int stat) {
    if (stat < 0 || stat > 4) return "error_condition";
    return gstr(progress_.add_stat(hero_id, pw::HeroStat(stat)));
}
String PWGame::unlock_unit(int id) { return gstr(progress_.unlock_unit(data_, id)); }
String PWGame::equip_unit(int id) { return gstr(progress_.equip_unit(data_, id, stage_points())); }
void PWGame::unequip_unit(int slot) { progress_.unequip_unit(slot); }
String PWGame::buy_unit_slot() { return gstr(progress_.buy_unit_slot(data_)); }
String PWGame::buy_standby(bool all_stages) { return gstr(progress_.buy_standby(data_, all_stages)); }
String PWGame::check_start() const { return gstr(progress_.check_start(data_, stage_points())); }

Array PWGame::get_items() const {
    Array out;
    for (auto& [id, it] : data_.items()) {
        Dictionary d;
        d["id"] = id;
        d["name"] = gstr(it.name);
        d["icon"] = gstr(it.name);
        d["title"] = gstr(data_.text("item_name_" + std::to_string(id)));
        d["info"] = gstr(data_.text("item_info_" + std::to_string(id)));
        d["leaf"] = it.leaf;
        d["cost"] = it.cost;
        d["time"] = it.time;
        out.push_back(d);
    }
    return out;
}

static const std::vector<pw::ShopEntry>* shop_tab(const pw::GameData& data, const String& tab) {
    std::string t = str(tab);
    return t == "item" ? &data.shop_items() : t == "gold" ? &data.shop_gold() : t == "leaf" ? &data.shop_leaf() : nullptr;
}

Array PWGame::get_shop(const String& tab) const {
    Array out;
    auto* list = shop_tab(data_, tab);
    if (!list) return out;
    for (auto& e : *list) {
        Dictionary d;
        d["kind"] = e.kind == pw::ShopKind::Item ? "item" : e.kind == pw::ShopKind::Sp ? "sp"
                  : e.kind == pw::ShopKind::Gold ? "gold" : "leaf";
        d["item"] = e.item ? e.item->id : 0;
        d["count"] = e.count;
        d["leaf"] = e.pay_leaf();
        d["price"] = e.kind == pw::ShopKind::Leaf ? progress_.leaf_price(e.count) : e.price();
        d["discount"] = e.discount;
        // Shop::SetTab: имя/описание предмета (item_name_N/item_info_N + скидка), sp — shop_sp,
        // золото — "N Gold" и shop_gold.
        if (e.item) {
            d["icon"] = gstr(e.item->name);
            d["title"] = gstr(data_.text("item_name_" + std::to_string(e.item->id)));
            std::string c = data_.text("item_info_" + std::to_string(e.item->id));
            if (e.discount > 0) {
                std::string dc = data_.text("discount");
                if (auto at = dc.find("[a]"); at != std::string::npos) dc.replace(at, 3, std::to_string(e.discount));
                c += " " + dc;
            }
            d["comment"] = gstr(c);
            d["new"] = e.item->id >= 10;  // Shop::SetTab: метка "new" у предметов с id от 10
        } else if (e.kind == pw::ShopKind::Sp) {
            d["icon"] = "sp";
            d["title"] = "Stat Point";
            d["comment"] = gstr(data_.text("shop_sp"));
            d["new"] = false;
        } else if (e.kind == pw::ShopKind::Leaf) {
            std::string what = std::to_string(e.count) + " " + data_.text("leaf");
            // Биржа: текущий курс и его отклонение от базового.
            float rate = progress_.leaf_rate();
            int over = int(std::lround((rate / pw::tune::leaf_base() - 1.f) * 100.f));
            char buf[96];
            std::snprintf(buf, sizeof buf, "Exchange: 1 Leaf = %d Gold%s", int(std::lround(rate)),
                          over > 0 ? (" (+" + std::to_string(over) + "%)").c_str() : "");
            d["icon"] = "leaf";
            d["title"] = gstr(what);
            d["comment"] = gstr(buf);
            d["new"] = false;
        } else {
            std::string what = std::to_string(e.count) + " " + data_.text("gold");
            std::string c = data_.text("shop_gold");
            if (auto at = c.find("[a]"); at != std::string::npos) c.replace(at, 3, what);
            d["icon"] = "gold";
            d["title"] = gstr(what);
            d["comment"] = gstr(c);
            d["new"] = false;
        }
        out.push_back(d);
    }
    return out;
}

String PWGame::buy_shop(const String& tab, int index) {
    auto* list = shop_tab(data_, tab);
    if (!list || index < 0 || index >= int(list->size())) return "shop_select_item";
    std::string err = progress_.buy_shop((*list)[index]);
    progress_.check_achievements(data_);
    return gstr(err);
}

void PWGame::add_quick(int item_id) { progress_.add_quick(item_id); }
void PWGame::remove_quick(int slot) { progress_.remove_quick(slot); }

String PWGame::use_item(int item_id) {
    const pw::ItemData* it = data_.item(item_id);
    if (!world_ || !it) return "error_use_item";
    std::string err = world_->use_item(*it, progress_.item_count(item_id));
    if (err.empty()) {
        progress_.consume_item(item_id);
        // Inventory::UseItem: AddAchievementRecord 7 (HP), 8 (MP), 9 (свиток), 10 (отзыв), 11 (подкрепление).
        int rec = it->type == pw::ItemType::HpPotion ? 7 : it->type == pw::ItemType::MpPotion ? 8
                : it->type == pw::ItemType::RegenHero ? 9 : it->type == pw::ItemType::Recall ? 10
                : it->type == pw::ItemType::RegenNpc ? 11 : 0;
        if (rec) progress_.add_record(data_, rec, 1);
    }
    return gstr(err);
}

double PWGame::item_cooldown(int item_id) const { return world_ ? world_->item_cooldown(item_id) : 0.0; }

Dictionary PWGame::get_item_timers() const {
    Dictionary d;
    if (!world_) return d;
    auto& t = world_->item_timers();
    d["short_skill"] = t.short_skill;
    d["speed_up"] = t.speed_up;
    d["delay_up"] = t.delay_up;
    d["critical_up"] = t.critical_up;
    d["skill_up"] = t.skill_up;
    d["tower_up"] = t.tower_up;
    d["exp_up"] = t.exp_up;
    return d;
}

Array PWGame::get_achievements() const {
    Array out;
    for (auto& a : data_.achievements()) {
        Dictionary d;
        d["id"] = a.id;
        d["title"] = gstr(data_.text("ach_" + std::to_string(a.id)));
        d["info"] = gstr(data_.text("ach_info_" + std::to_string(a.id)));
        auto it = progress_.achieved.find(a.id);
        d["done"] = it != progress_.achieved.end() && it->second.first;
        d["got"] = it != progress_.achieved.end() && it->second.second;
        d["progress"] = progress_.achievement_progress(a);
        d["value"] = a.value;
        std::string what = a.reward_type == "item" ? data_.text("item_name_" + std::to_string(a.reward_id))
                         : data_.text(a.reward_type);
        d["reward"] = gstr(what + " x" + std::to_string(a.reward_count));
        out.push_back(d);
    }
    return out;
}

String PWGame::claim_achievement(int id) { return gstr(progress_.claim_achievement(data_, id)); }

PackedInt32Array PWGame::take_new_achievements() {
    PackedInt32Array out;
    for (int id : progress_.unlocked_new) out.push_back(id);
    progress_.unlocked_new.clear();
    return out;
}

Array PWGame::get_stats() const {
    // AchievementScene: Total Gold, Total Stars, Clear Score, Beast Hero Kills, Hero Deaths,
    // Beast Hero Kills Ratio (убийства / смерти), Beast Unit Kills, Towers Destroyed.
    using P = pw::Progress;
    auto& r = progress_.records;
    char kpd[32];
    std::snprintf(kpd, sizeof kpd, "%.2f", r[P::RecDeath] ? double(r[P::RecBossKill]) / r[P::RecDeath] : double(r[P::RecBossKill]));
    std::pair<const char*, std::string> rows[] = {
        {"stats_gold", std::to_string(r[P::RecGold])}, {"stats_star", std::to_string(progress_.total_stars())},
        {"stats_clear", std::to_string(progress_.total_score())}, {"stats_bosskill", std::to_string(r[P::RecBossKill])},
        {"stats_death", std::to_string(r[P::RecDeath])}, {"stats_kpd", kpd},
        {"stats_unitkill", std::to_string(r[P::RecKill])}, {"stats_tower", std::to_string(r[P::RecTower])}};
    Array out;
    for (auto& [k, v] : rows) {
        Dictionary d;
        d["name"] = gstr(data_.text(k));
        d["value"] = gstr(v);
        out.push_back(d);
    }
    return out;
}

Dictionary PWGame::finish_stage(int stage, int difficulty) {
    Dictionary d;
    if (!world_ || world_->result() == 0 || stage < 1 || stage > pw::Progress::kStages) return d;
    auto& ms = world_->stage().missions;
    if (difficulty < 0 || difficulty >= int(ms.size())) return d;
    const pw::Unit* h = world_->unit(world_->hero_id());
    pw::StageOutcome o = progress_.settle(stage, difficulty, ms[difficulty], world_->result() > 0, world_->time(),
                                          world_->kills(), world_->boss_kills(), world_->hero_deaths(),
                                          h ? h->level : 1, rng_, world_->towers_destroyed(), world_->npc_lost(), &data_);
    d["win"] = o.win;
    d["score"] = o.score;
    d["stars"] = o.stars;
    d["gold"] = o.gold;
    d["first_clear"] = o.first_clear;
    d["reward_given"] = o.reward_given;
    d["reward_type"] = gstr(o.reward_type);
    d["reward_item"] = o.reward_item;
    d["bonus_leaf"] = o.bonus_leaf;
    d["reward_count"] = o.reward_count;
    d["time"] = o.time_s;
    d["kills"] = o.kills;
    d["boss_kills"] = o.boss_kills;
    d["deaths"] = o.deaths;
    return d;
}

void PWGame::_bind_methods() {
    ClassDB::bind_method(D_METHOD("load", "data_dir"), &PWGame::load);
    ClassDB::bind_method(D_METHOD("start", "stage", "hero_unit_id", "difficulty"), &PWGame::start);
    ClassDB::bind_method(D_METHOD("step", "dt"), &PWGame::step);
    ClassDB::bind_method(D_METHOD("set_autoplay", "on"), &PWGame::set_autoplay);
    ClassDB::bind_method(D_METHOD("get_autoplay"), &PWGame::get_autoplay);
    ClassDB::bind_method(D_METHOD("order_move", "pos"), &PWGame::order_move);
    ClassDB::bind_method(D_METHOD("order_attack", "unit_id"), &PWGame::order_attack);
    ClassDB::bind_method(D_METHOD("get_objective"), &PWGame::get_objective);
    ClassDB::bind_method(D_METHOD("order_hold"), &PWGame::order_hold);
    ClassDB::bind_method(D_METHOD("order_units", "ids", "cmd", "pos", "target"), &PWGame::order_units, DEFVAL(-1));
    ClassDB::bind_method(D_METHOD("set_rally", "pos"), &PWGame::set_rally);
    ClassDB::bind_method(D_METHOD("clear_rally"), &PWGame::clear_rally);
    ClassDB::bind_method(D_METHOD("get_skills"), &PWGame::get_skills);
    ClassDB::bind_method(D_METHOD("get_skill_points"), &PWGame::get_skill_points);
    ClassDB::bind_method(D_METHOD("learn_skill", "slot"), &PWGame::learn_skill);
    ClassDB::bind_method(D_METHOD("train_hero", "hp"), &PWGame::train_hero);
    ClassDB::bind_method(D_METHOD("use_skill", "slot", "target_unit", "pos"), &PWGame::use_skill);
    ClassDB::bind_method(D_METHOD("get_units"), &PWGame::get_units);
    ClassDB::bind_method(D_METHOD("get_projectiles"), &PWGame::get_projectiles);
    ClassDB::bind_method(D_METHOD("get_beams"), &PWGame::get_beams);
    ClassDB::bind_method(D_METHOD("take_events"), &PWGame::take_events);
    ClassDB::bind_method(D_METHOD("get_map"), &PWGame::get_map);
    ClassDB::bind_method(D_METHOD("get_status"), &PWGame::get_status);
    ClassDB::bind_method(D_METHOD("get_heroes"), &PWGame::get_heroes);
    ClassDB::bind_method(D_METHOD("text", "id"), &PWGame::text);
    ClassDB::bind_method(D_METHOD("get_effect", "name"), &PWGame::get_effect);
    ClassDB::bind_method(D_METHOD("error"), &PWGame::error);
    ClassDB::bind_method(D_METHOD("load_progress", "path"), &PWGame::load_progress);
    ClassDB::bind_method(D_METHOD("save_progress", "path"), &PWGame::save_progress);
    ClassDB::bind_method(D_METHOD("reset_progress"), &PWGame::reset_progress);
    ClassDB::bind_method(D_METHOD("get_progress"), &PWGame::get_progress);
    ClassDB::bind_method(D_METHOD("select_stage", "stage", "difficulty"), &PWGame::select_stage);
    ClassDB::bind_method(D_METHOD("get_worldmap"), &PWGame::get_worldmap);
    ClassDB::bind_method(D_METHOD("finish_stage", "stage", "difficulty"), &PWGame::finish_stage);
    ClassDB::bind_method(D_METHOD("start_from_progress"), &PWGame::start_from_progress);
    ClassDB::bind_method(D_METHOD("start_infinity"), &PWGame::start_infinity);
    ClassDB::bind_method(D_METHOD("finish_infinity"), &PWGame::finish_infinity);
    ClassDB::bind_method(D_METHOD("get_catalog", "type"), &PWGame::get_catalog);
    ClassDB::bind_method(D_METHOD("get_hero_stats", "hero_id"), &PWGame::get_hero_stats);
    ClassDB::bind_method(D_METHOD("stage_points"), &PWGame::stage_points);
    ClassDB::bind_method(D_METHOD("unlock_hero", "id"), &PWGame::unlock_hero);
    ClassDB::bind_method(D_METHOD("select_hero", "id"), &PWGame::select_hero);
    ClassDB::bind_method(D_METHOD("add_stat", "hero_id", "stat"), &PWGame::add_stat);
    ClassDB::bind_method(D_METHOD("unlock_unit", "id"), &PWGame::unlock_unit);
    ClassDB::bind_method(D_METHOD("equip_unit", "id"), &PWGame::equip_unit);
    ClassDB::bind_method(D_METHOD("unequip_unit", "slot"), &PWGame::unequip_unit);
    ClassDB::bind_method(D_METHOD("buy_unit_slot"), &PWGame::buy_unit_slot);
    ClassDB::bind_method(D_METHOD("buy_standby", "all_stages"), &PWGame::buy_standby);
    ClassDB::bind_method(D_METHOD("check_start"), &PWGame::check_start);
    ClassDB::bind_method(D_METHOD("get_items"), &PWGame::get_items);
    ClassDB::bind_method(D_METHOD("get_achievements"), &PWGame::get_achievements);
    ClassDB::bind_method(D_METHOD("claim_achievement", "id"), &PWGame::claim_achievement);
    ClassDB::bind_method(D_METHOD("take_new_achievements"), &PWGame::take_new_achievements);
    ClassDB::bind_method(D_METHOD("get_stats"), &PWGame::get_stats);
    ClassDB::bind_method(D_METHOD("set_story2_seen"), &PWGame::set_story2_seen);
    ClassDB::bind_method(D_METHOD("get_shop", "tab"), &PWGame::get_shop);
    ClassDB::bind_method(D_METHOD("buy_shop", "tab", "index"), &PWGame::buy_shop);
    ClassDB::bind_method(D_METHOD("add_item", "id", "n"), &PWGame::add_item);
    ClassDB::bind_method(D_METHOD("add_quick", "item_id"), &PWGame::add_quick);
    ClassDB::bind_method(D_METHOD("remove_quick", "slot"), &PWGame::remove_quick);
    ClassDB::bind_method(D_METHOD("use_item", "item_id"), &PWGame::use_item);
    ClassDB::bind_method(D_METHOD("item_cooldown", "item_id"), &PWGame::item_cooldown);
    ClassDB::bind_method(D_METHOD("get_item_timers"), &PWGame::get_item_timers);
}

}  // namespace godot
