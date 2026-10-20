#include "pw/progress.hpp"
#include "pw/tuning.hpp"

#include <pugixml.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace pw {

namespace {
constexpr int kSaveVersion = 1;

std::string join(const std::vector<int>& v) {
    std::ostringstream os;
    for (size_t i = 0; i < v.size(); ++i) os << (i ? " " : "") << v[i];
    return os.str();
}

std::vector<int> split(const char* s) {
    std::vector<int> out;
    std::istringstream is(s);
    for (int v; is >> v;) out.push_back(v);
    return out;
}
}  // namespace

void Progress::reset() {
    gold = leaf = sp = 0;
    stage = 1;
    difficulty = 0;
    hero = 1;
    heroes = {1};
    units = {101};
    items.clear();
    quick.fill(0);
    hero_stats.clear();
    unit_slots = 3;
    tray.fill(-1);
    tray[0] = 101;  // союзник leafblower открыт с начала — сразу в отряде (свободный параметр)
    standby_all = 0;
    infinity_best = 0;
    leaf_pressure = 0;
    story2_seen = false;
    records.fill(0);
    achieved.clear();
    unlocked_new.clear();
    stages_ = {};
    stages_[0].open = true;  // InitData: this[367] = 1
}

bool Progress::stage_open(int s, int d) const {
    if (s < 1 || s > kStages) return false;
    const StageRecord& r = record(s);
    return d == 0 ? r.open : d == 1 ? r.hard_open : r.hell_open;
}

int Progress::stage_gold(int s, int d) {
    int g = int(std::sqrt(float(s)) * 180.0f);
    if (d == 1) g = int(float(g) * 1.2f);
    else if (d == 2) g = int(float(g) * 1.5f);
    return g;
}

int Progress::stage_score(int time_s, int boss_kills, int deaths) {
    return std::max(0, 1200000 / (time_s + 40) + boss_kills * 300 - deaths * 200);
}

int Progress::infinity_score(int time_s, int kills, int boss_kills, int deaths) {
    return std::max(0, kills * 10 + boss_kills * 300 + time_s - deaths * 20);
}

StageOutcome Progress::settle_infinity(float time_s, int kills, int boss_kills, int deaths) {
    StageOutcome o;
    o.win = false;
    o.time_s = int(time_s);
    o.kills = kills;
    o.boss_kills = boss_kills;
    o.deaths = deaths;
    o.score = infinity_score(o.time_s, kills, boss_kills, deaths);
    o.gold = boss_kills * 10;  // как в кампании: золото за убитых боссов
    gold += o.gold;
    infinity_best = std::max(infinity_best, o.score);
    return o;
}

int Progress::clear_stage(int s, int d, int score, const Mission& m) {
    int stars = score > m.grade2 ? 3 : score > m.grade1 ? 2 : 1;
    StageRecord& r = record(s);
    // Звёзды пишутся только вместе с новым рекордом счёта.
    if (r.best[d] < score) {
        r.best[d] = score;
        r.grade[d] = uint8_t(stars);
    }
    if (d == 0) {
        r.hard_open = true;
        if (s < kStages) record(s + 1).open = true;
    } else if (d == 1) {
        r.hell_open = true;
    }
    return stars;
}

StageOutcome Progress::settle(int s, int d, const Mission& m, bool win, float time_s, int kills, int boss_kills,
                              int deaths, int hero_level, std::mt19937& rng, int towers, int npc_lost,
                              const GameData* data) {
    // Счётчики боя: Enemy/Boss/Hero/Tower/Npc::SetStatus(DEAD) и ClearUI/GameoverUI (золото).
    records[RecKill] += kills;
    records[RecBossKill] += boss_kills;
    records[RecDeath] += deaths;
    records[RecTower] += towers;
    records[RecNpcLost] += npc_lost;
    struct Check {
        Progress* p;
        const GameData* d;
        ~Check() { if (d) p->check_achievements(*d); }
    } check{this, data};
    StageOutcome o;
    leaf_pressure *= kMarketCool;  // биржа остывает за каждый бой
    o.win = win;
    o.time_s = int(time_s);
    o.kills = kills;
    o.boss_kills = boss_kills;
    o.deaths = deaths;
    if (!win) {
        // GameoverUI: доля награды стадии по уровню героя (%) + 10 за босса.
        o.gold = stage_gold(s, d) * hero_level / 100 + boss_kills * 10;
        gold += o.gold;
        records[RecGold] += o.gold;
        return o;
    }
    o.first_clear = record(s).best[d] == 0;
    if (o.first_clear) {
        o.bonus_leaf = first_clear_leaf(s, d);
        leaf += o.bonus_leaf;
    }
    if (!m.rewards.empty()) {
        // ClearUI::Initialize: одна награда, выбор по весам rand (0 — вес 1), количество равномерно
        // в [start_count, end_count]. Оригинал на пройденной стадии даёт "no_reward"; порт (свободный параметр)
        // выдаёт награду за каждую победу: на повторной берётся та же таблица миссии без дорогих leaf/sp,
        // количество ×0.5 / 0.75 / 1.0 по сложности.
        const bool repeat = !o.first_clear;
        std::vector<const Reward*> pool;
        for (const Reward& r : m.rewards)
            if (!repeat || tune::full_repeat() || (r.type != "sp" && r.type != "leaf")) pool.push_back(&r);
        o.reward_given = true;
        if (pool.empty()) {
            o.reward_type = "gold";
            o.reward_count = std::max(1, stage_gold(s, d) / 2);
        } else {
            int total = 0;
            for (const Reward* r : pool) total += std::max(1, r->rand);
            int roll = std::uniform_int_distribution<int>(0, total - 1)(rng);
            const Reward* pick = pool.back();
            for (const Reward* r : pool) {
                roll -= std::max(1, r->rand);
                if (roll < 0) {
                    pick = r;
                    break;
                }
            }
            int lo = pick->start_count, hi = std::max(pick->start_count, pick->end_count);
            if (repeat && !tune::full_repeat()) {
                const float k = 0.5f + 0.25f * float(d);
                lo = std::max(1, int(float(lo) * k));
                hi = std::max(lo, int(float(hi) * k));
            }
            o.reward_type = pick->type;
            o.reward_item = pick->item;
            o.reward_count = std::uniform_int_distribution<int>(lo, hi)(rng);
        }
        if (o.reward_type == "gold") gold += o.reward_count;
        else if (o.reward_type == "leaf") leaf += o.reward_count;
        else if (o.reward_type == "item") add_item(o.reward_item, o.reward_count);
        else if (o.reward_type == "sp") sp += o.reward_count;
    }
    o.gold = stage_gold(s, d) + boss_kills * 10;
    gold += o.gold;
    records[RecGold] += o.gold;
    o.score = stage_score(o.time_s, boss_kills, deaths);
    o.stars = clear_stage(s, d, o.score, m);
    // После победы карта мира встаёт на следующую стадию, normal.
    if (s < kStages) {
        stage = s + 1;
        difficulty = 0;
    }
    return o;
}

int Progress::clears(int d) const {
    return int(std::count_if(stages_.begin(), stages_.end(), [d](const StageRecord& r) { return r.grade[d] > 0; }));
}

int Progress::normal_clears() const { return clears(0); }

int Progress::total_stars() const {
    int n = 0;
    for (const StageRecord& r : stages_) n += r.grade[0] + r.grade[1] + r.grade[2];
    return n;
}

bool Progress::save(const std::string& path) const {
    pugi::xml_document doc;
    auto root = doc.append_child("plants_war_save");
    root.append_attribute("version") = kSaveVersion;
    auto p = root.append_child("player");
    p.append_attribute("gold") = gold;
    p.append_attribute("leaf") = leaf;
    p.append_attribute("sp") = sp;
    p.append_attribute("stage") = stage;
    p.append_attribute("difficulty") = difficulty;
    p.append_attribute("hero") = hero;
    p.append_attribute("infinity_best") = infinity_best;
    root.append_child("heroes").text() = join(heroes).c_str();
    root.append_child("units").text() = join(units).c_str();
    p.append_attribute("unit_slots") = unit_slots;
    p.append_attribute("standby_all") = standby_all;
    p.append_attribute("leaf_pressure") = leaf_pressure;
    p.append_attribute("story2_seen") = story2_seen;
    root.append_child("records").text() = join({records.begin(), records.end()}).c_str();
    auto ach = root.append_child("achievements");
    for (auto& [id, st] : achieved) {
        if (!st.first) continue;
        auto e = ach.append_child("achievement");
        e.append_attribute("id") = id;
        e.append_attribute("got") = st.second;
    }
    root.append_child("tray").text() = join({tray.begin(), tray.end()}).c_str();
    auto hs = root.append_child("hero_stats");
    for (auto& [id, st] : hero_stats) {
        auto e = hs.append_child("hero");
        e.append_attribute("id") = id;
        e.append_attribute("stats") = join({st.begin(), st.end()}).c_str();
    }
    auto it = root.append_child("items");
    it.append_attribute("quick") = join({quick.begin(), quick.end()}).c_str();
    for (auto [id, n] : items) {
        if (n <= 0) continue;
        auto e = it.append_child("item");
        e.append_attribute("id") = id;
        e.append_attribute("count") = n;
    }
    auto st = root.append_child("stages");
    for (int i = 0; i < kStages; ++i) {
        const StageRecord& r = stages_[i];
        if (!r.open && !r.grade[0] && r.standby == std::array<int, 3>{}) continue;
        auto e = st.append_child("stage");
        e.append_attribute("num") = i + 1;
        e.append_attribute("open") = r.open;
        e.append_attribute("hard_open") = r.hard_open;
        e.append_attribute("hell_open") = r.hell_open;
        e.append_attribute("grade") = join({r.grade[0], r.grade[1], r.grade[2]}).c_str();
        e.append_attribute("best") = join({r.best.begin(), r.best.end()}).c_str();
        if (r.standby != std::array<int, 3>{}) e.append_attribute("standby") = join({r.standby.begin(), r.standby.end()}).c_str();
    }
    // Как SavePlayData: сначала во временный файл, потом подмена — сохранение не бьётся при сбое записи.
    std::string tmp = path + ".tmp";
    if (!doc.save_file(tmp.c_str(), "  ")) return false;
    return std::rename(tmp.c_str(), path.c_str()) == 0;
}

bool Progress::load(const std::string& path) {
    pugi::xml_document doc;
    auto res = doc.load_file(path.c_str());
    if (!res) {
        error_ = path + ": " + res.description();
        return false;
    }
    auto root = doc.child("plants_war_save");
    if (!root) {
        error_ = path + ": не сохранение Plants War";
        return false;
    }
    reset();
    auto p = root.child("player");
    gold = p.attribute("gold").as_int();
    leaf = p.attribute("leaf").as_int();
    sp = p.attribute("sp").as_int();
    stage = std::clamp(p.attribute("stage").as_int(1), 1, kStages);
    difficulty = std::clamp(p.attribute("difficulty").as_int(), 0, 2);
    hero = p.attribute("hero").as_int(1);
    infinity_best = p.attribute("infinity_best").as_int();
    if (auto v = split(root.child_value("heroes")); !v.empty()) heroes = v;
    if (auto v = split(root.child_value("units")); !v.empty()) units = v;
    unit_slots = std::clamp(p.attribute("unit_slots").as_int(3), 3, kTraySize);
    standby_all = std::clamp(p.attribute("standby_all").as_int(), 0, kStandbyMax);
    leaf_pressure = std::max(0.f, p.attribute("leaf_pressure").as_float());
    story2_seen = p.attribute("story2_seen").as_bool();
    if (auto r = split(root.child_value("records")); !r.empty())
        for (size_t i = 0; i < r.size() && i < records.size(); ++i) records[i] = r[i];
    for (auto e : root.child("achievements").children("achievement"))
        achieved[e.attribute("id").as_int()] = {true, e.attribute("got").as_bool()};
    if (auto t = split(root.child_value("tray")); !t.empty()) {
        tray.fill(-1);
        for (size_t i = 0; i < t.size() && i < tray.size(); ++i) tray[i] = t[i];
    }
    for (auto e : root.child("hero_stats").children("hero")) {
        auto v = split(e.attribute("stats").as_string());
        HeroStats& st = hero_stats[e.attribute("id").as_int()];
        for (size_t i = 0; i < v.size() && i < st.size(); ++i) st[i] = std::clamp(v[i], 0, kStatMax);
    }
    for (auto e : root.child("items").children("item")) add_item(e.attribute("id").as_int(), e.attribute("count").as_int());
    if (auto q = split(root.child("items").attribute("quick").as_string()); !q.empty())
        for (size_t i = 0; i < q.size() && i < quick.size(); ++i) quick[i] = std::max(0, q[i]);
    for (auto e : root.child("stages").children("stage")) {
        int n = e.attribute("num").as_int();
        if (n < 1 || n > kStages) continue;
        StageRecord& r = record(n);
        r.open = e.attribute("open").as_bool();
        r.hard_open = e.attribute("hard_open").as_bool();
        r.hell_open = e.attribute("hell_open").as_bool();
        auto g = split(e.attribute("grade").as_string());
        auto b = split(e.attribute("best").as_string());
        auto sb = split(e.attribute("standby").as_string());
        for (size_t i = 0; i < 3; ++i) {
            if (i < g.size()) r.grade[i] = uint8_t(std::clamp(g[i], 0, 3));
            if (i < b.size()) r.best[i] = b[i];
            if (i < sb.size()) r.standby[i] = std::clamp(sb[i], 0, kStandbyMax);
        }
    }
    return true;
}

// --- Подготовка к бою ---

bool Progress::pay(bool leaf_currency, int price, std::string& err) {
    int& wallet = leaf_currency ? leaf : gold;
    if (wallet < price) {
        err = leaf_currency ? "no_leaf" : "no_gold";
        return false;
    }
    wallet -= price;
    return true;
}

void Progress::add_record(const GameData& d, int rec, int n) {
    if (rec <= 0 || rec >= kRecords) return;
    records[rec] += n;
    if (rec < 14) check_achievements(d);
}

int Progress::normal_3star() const {
    int n = 0;
    for (auto& r : stages_) n += r.grade[0] >= 3;
    return n;
}

int Progress::total_score() const {
    int n = 0;
    for (auto& r : stages_)
        for (int b : r.best) n += b;
    return n;
}

int Progress::achievement_progress(const AchievementData& a) const {
    switch (a.type) {
    case RecNormal3Star: return normal_3star();
    case RecHardClear: return clears(1);
    case RecHellClear: return clears(2);
    default: return a.type > 0 && a.type < kRecords ? records[a.type] : 0;
    }
}

void Progress::check_achievements(const GameData& d) {
    for (auto& a : d.achievements()) {
        auto& st = achieved[a.id];
        if (st.first || achievement_progress(a) < a.value) continue;
        st = {true, false};
        unlocked_new.push_back(a.id);
    }
}

std::string Progress::claim_achievement(const GameData& d, int id) {
    auto it = achieved.find(id);
    if (it == achieved.end() || !it->second.first || it->second.second) return "error_condition";
    for (auto& a : d.achievements())
        if (a.id == id) {
            if (a.reward_type == "gold") gold += a.reward_count;
            else if (a.reward_type == "leaf") leaf += a.reward_count;
            else add_item(a.reward_id, a.reward_count);
            it->second.second = true;
            return "";
        }
    return "error_condition";
}

int Progress::leaf_price(int n) const {
    double a = std::exp(double(leaf_pressure) / tune::leaf_scale()), b = std::exp(double(leaf_pressure + n) / tune::leaf_scale());
    return int(std::ceil(double(tune::leaf_base()) * tune::leaf_scale() * (b - a)));
}

float Progress::leaf_rate() const { return tune::leaf_base() * std::exp(leaf_pressure / tune::leaf_scale()); }

int Progress::first_clear_leaf(int s, int d) {
    int base = 5 + s / 4;
    return d == 2 ? base * 2 : d == 1 ? base * 3 / 2 : base;
}

int Progress::item_count(int id) const {
    for (auto& o : items)
        if (o.id == id) return o.count;
    return 0;
}

void Progress::add_item(int id, int n) {
    if (n <= 0) return;
    for (auto& o : items)
        if (o.id == id) {
            o.count += n;
            return;
        }
    items.push_back({id, n});
}

bool Progress::consume_item(int id) {
    for (size_t i = 0; i < items.size(); ++i)
        if (items[i].id == id && items[i].count > 0) {
            if (--items[i].count < 1) items.erase(items.begin() + i);
            return true;
        }
    return false;
}

std::string Progress::buy_shop(const ShopEntry& e) {
    // Shop::PopupMethod(OK): новый вид предмета при 24 видах в инвентаре — "inven_full"; потом оплата.
    if (e.kind == ShopKind::Item && (!e.item || (!item_count(e.item->id) && int(items.size()) >= kInventoryMax)))
        return "inven_full";
    std::string err;
    if (e.kind == ShopKind::Leaf) {
        // Биржа: листья за золото по текущему курсу, спрос поднимает курс.
        if (!pay(false, leaf_price(e.count), err)) return err;
        leaf += e.count;
        leaf_pressure += float(e.count);
        ++records[RecBuyLeaf];  // Shop::PurchaseSuccess: AddAchievementRecord(6, 1); проверка — у вызывающего
        return "";
    }
    if (!pay(e.pay_leaf(), e.price(), err)) return err;
    if (e.kind == ShopKind::Sp) sp += e.count;
    else if (e.kind == ShopKind::Gold) {
        gold += e.count;
        // Продажа листьев за золото сбивает перегрев биржи.
        leaf_pressure = std::max(0.f, leaf_pressure - float(e.price()));
    }
    else add_item(e.item->id, e.count);
    return "";
}

void Progress::add_quick(int item_id) {
    for (int& q : quick)
        if (q == 0) {
            q = item_id;
            return;
        }
}

void Progress::remove_quick(int slot) {
    if (slot >= 0 && slot < kQuickSlots) quick[slot] = 0;
}

bool Progress::hero_unlocked(int id) const { return std::find(heroes.begin(), heroes.end(), id) != heroes.end(); }

bool Progress::unit_unlocked(int id) const { return std::find(units.begin(), units.end(), id) != units.end(); }

std::string Progress::unlock_hero(const GameData& d, int id) {
    const UnitData* u = d.unit(id);
    if (!u || u->type != "player" || hero_unlocked(id)) return "error_condition";
    if (clears(0) < u->normal || clears(1) < u->hard || clears(2) < u->hell) return "error_condition";
    std::string err;
    if (!pay(u->leaf, u->cost, err)) return err;
    heroes.push_back(id);
    add_record(d, RecHeroUnlock, 1);  // SettingScene: AddAchievementRecord(2, 1)
    return "";
}

std::string Progress::select_hero(int id) {
    if (!hero_unlocked(id)) return "error_condition";
    hero = id;
    return "";
}

const HeroStats& Progress::stats(int hero_id) const {
    static const HeroStats zero{};
    auto it = hero_stats.find(hero_id);
    return it == hero_stats.end() ? zero : it->second;
}

std::string Progress::add_stat(int hero_id, HeroStat st) {
    if (sp < 1) return "no_stat";
    int& v = hero_stats[hero_id][int(st)];
    if (v >= kStatMax) return "";  // предел: кнопка молчит, очко не тратится
    ++v;
    --sp;
    return "";
}

std::string Progress::unlock_unit(const GameData& d, int id) {
    const UnitData* u = d.unit(id);
    if (!u || u->type != "npc" || unit_unlocked(id)) return "error_condition";
    std::string err;
    if (!pay(u->leaf, u->cost, err)) return err;
    units.push_back(id);
    add_record(d, RecUnitUnlock, 1);  // AddAchievementRecord(1, 1)
    return "";
}

int Progress::standby_bonus() const {
    int once = stage >= 1 && stage <= kStages ? record(stage).standby[difficulty] : 0;
    return std::min(kStandbyMax, once + standby_all);
}

int Progress::unit_points_used(const GameData& d) const {
    int n = 0;
    for (int i = 0; i < unit_slots; ++i)
        if (const UnitData* u = tray[i] >= 0 ? d.unit(tray[i]) : nullptr) n += u->unit_point;
    return n;
}

std::string Progress::equip_unit(const GameData& d, int id, int stage_points) {
    const UnitData* u = d.unit(id);
    if (!u || !unit_unlocked(id)) return "error_condition";
    if (std::find(tray.begin(), tray.begin() + unit_slots, id) != tray.begin() + unit_slots) return "";
    int slot = -1;
    for (int i = 0; i < unit_slots && slot < 0; ++i)
        if (tray[i] < 0) slot = i;
    if (slot < 0) return "unit_tray_full";
    if (stage_points + standby_bonus() < unit_points_used(d) + u->unit_point) return "unit_point_full";
    tray[slot] = id;
    return "";
}

void Progress::unequip_unit(int slot) {
    if (slot >= 0 && slot < kTraySize) tray[slot] = -1;
}

std::string Progress::buy_unit_slot(const GameData& d) {
    const auto& list = d.prices().unit_slot;
    size_t n = size_t(unit_slots - 3);  // SettingScene: price_list slot num = PlayManager+0x30 − 2
    if (unit_slots >= kTraySize || n >= list.size()) return "error_condition";
    std::string err;
    if (!pay(list[n].leaf, list[n].price, err)) return err;
    ++unit_slots;
    return "";
}

std::string Progress::buy_standby(const GameData& d, bool all_stages) {
    int& once = record(stage).standby[difficulty];
    if (once + standby_all >= kStandbyMax) return "plantspoint_max";
    const auto& list = all_stages ? d.prices().all_standby : d.prices().once_standby;
    size_t n = size_t(all_stages ? standby_all : once);
    if (n >= list.size()) return "plantspoint_max";
    std::string err;
    if (!pay(list[n].leaf, list[n].price, err)) return err;
    ++(all_stages ? standby_all : once);
    return "";
}

std::string Progress::check_start(const GameData& d, int stage_points) const {
    int used = unit_points_used(d);
    if (used == 0) return "unit_zero";
    bool empty = false;
    for (int i = 0; i < unit_slots; ++i) empty = empty || tray[i] < 0;
    if (empty && used + 1 <= stage_points + standby_bonus()) return "more_unit";
    return "";
}

std::vector<int> Progress::tray_units() const {
    std::vector<int> out;
    for (int i = 0; i < unit_slots; ++i)
        if (tray[i] >= 0) out.push_back(tray[i]);
    return out;
}

}  // namespace pw
