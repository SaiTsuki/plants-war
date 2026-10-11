#include "pw/progress.hpp"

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
    hero_stats = {};
    infinity_best = 0;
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
                              int deaths, int hero_level, std::mt19937& rng) {
    StageOutcome o;
    o.win = win;
    o.time_s = int(time_s);
    o.kills = kills;
    o.boss_kills = boss_kills;
    o.deaths = deaths;
    if (!win) {
        // GameoverUI: доля награды стадии по уровню героя (%) + 10 за босса.
        o.gold = stage_gold(s, d) * hero_level / 100 + boss_kills * 10;
        gold += o.gold;
        return o;
    }
    o.first_clear = record(s).best[d] == 0;
    if (o.first_clear && !m.rewards.empty()) {
        // ClearUI::Initialize: одна награда, выбор по весам rand (0 — вес 1), количество равномерно
        // в [start_count, end_count]. Повторная победа — "no_reward".
        int total = 0;
        for (const Reward& r : m.rewards) total += std::max(1, r.rand);
        int roll = std::uniform_int_distribution<int>(0, total - 1)(rng);
        const Reward* pick = &m.rewards.back();
        for (const Reward& r : m.rewards) {
            roll -= std::max(1, r.rand);
            if (roll < 0) {
                pick = &r;
                break;
            }
        }
        int lo = pick->start_count, hi = std::max(pick->start_count, pick->end_count);
        o.reward_given = true;
        o.reward_type = pick->type;
        o.reward_item = pick->item;
        o.reward_count = std::uniform_int_distribution<int>(lo, hi)(rng);
        if (pick->type == "gold") gold += o.reward_count;
        else if (pick->type == "leaf") leaf += o.reward_count;
        else if (pick->type == "item") items[pick->item] += o.reward_count;
        else if (pick->type == "sp") sp += o.reward_count;
    }
    o.gold = stage_gold(s, d) + boss_kills * 10;
    gold += o.gold;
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
    root.append_child("hero_stats").text() = join({hero_stats.begin(), hero_stats.end()}).c_str();
    auto it = root.append_child("items");
    for (auto [id, n] : items) {
        if (n <= 0) continue;
        auto e = it.append_child("item");
        e.append_attribute("id") = id;
        e.append_attribute("count") = n;
    }
    auto st = root.append_child("stages");
    for (int i = 0; i < kStages; ++i) {
        const StageRecord& r = stages_[i];
        if (!r.open && !r.grade[0]) continue;
        auto e = st.append_child("stage");
        e.append_attribute("num") = i + 1;
        e.append_attribute("open") = r.open;
        e.append_attribute("hard_open") = r.hard_open;
        e.append_attribute("hell_open") = r.hell_open;
        e.append_attribute("grade") = join({r.grade[0], r.grade[1], r.grade[2]}).c_str();
        e.append_attribute("best") = join({r.best.begin(), r.best.end()}).c_str();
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
    auto hs = split(root.child_value("hero_stats"));
    for (size_t i = 0; i < hs.size() && i < hero_stats.size(); ++i) hero_stats[i] = hs[i];
    for (auto e : root.child("items").children("item")) items[e.attribute("id").as_int()] = e.attribute("count").as_int();
    for (auto e : root.child("stages").children("stage")) {
        int n = e.attribute("num").as_int();
        if (n < 1 || n > kStages) continue;
        StageRecord& r = record(n);
        r.open = e.attribute("open").as_bool();
        r.hard_open = e.attribute("hard_open").as_bool();
        r.hell_open = e.attribute("hell_open").as_bool();
        auto g = split(e.attribute("grade").as_string());
        auto b = split(e.attribute("best").as_string());
        for (size_t i = 0; i < 3; ++i) {
            if (i < g.size()) r.grade[i] = uint8_t(std::clamp(g[i], 0, 3));
            if (i < b.size()) r.best[i] = b[i];
        }
    }
    return true;
}

}  // namespace pw
