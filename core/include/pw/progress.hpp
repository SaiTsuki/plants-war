// Прогресс игрока между боями: валюты, стадии, открытия, предметы; сохранение.
// По PlayManager оригинала (InitData, ClearCurrentStage, GetStageReward, SavePlayData) и итогам боя
// (ClearUI::Initialize — победа, GameoverUI — поражение).
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>
#include "pw/data.hpp"

namespace pw {

// Запись стадии: 36 байт с PlayManager+0x16c на стадию.
struct StageRecord {
    std::array<uint8_t, 3> grade{};  // звёзды 0–3 по сложностям (байты 0–2)
    bool open = false;               // стадия открыта (байт 3)
    bool hard_open = false;          // открыта сложность hard (байт 4) — после normal
    bool hell_open = false;          // открыта сложность hell (байт 5) — после hard
    std::array<int, 3> best{};       // лучший счёт по сложностям (+8)
};

// Итог боя для экрана результатов.
struct StageOutcome {
    bool win = false;
    int score = 0;       // ClearUI+0x2c
    int stars = 0;       // 1–3 по grade1/grade2 миссии
    int gold = 0;        // ClearUI+0x30 / GameoverUI+0x14
    bool first_clear = false;
    bool reward_given = false;  // первая победа на стадии и сложности: одна случайная награда миссии
    std::string reward_type;    // gold | leaf | item | sp
    int reward_item = 0, reward_count = 0;
    int time_s = 0, kills = 0, boss_kills = 0, deaths = 0;
};

class Progress {
public:
    static constexpr int kStages = 100;  // карта мира: 2 листа по 50 стадий

    Progress() { reset(); }
    void reset();  // PlayManager::InitData: стадия 1 открыта, герой leafy, союзник 101

    // Файл сохранения (свой формат, XML): у оригинала pd.dat с CRC, переносить его незачем.
    bool load(const std::string& path);
    bool save(const std::string& path) const;
    std::string error() const { return error_; }

    StageRecord& record(int stage) { return stages_.at(stage - 1); }
    const StageRecord& record(int stage) const { return stages_.at(stage - 1); }
    bool stage_open(int stage, int difficulty) const;

    // PlayManager::GetStageReward: золото за стадию — √стадии·180, ×1.2 hard, ×1.5 hell.
    static int stage_gold(int stage, int difficulty);
    // ClearUI::Initialize: 1 200 000 / (с + 40) + 300 за босса − 200 за смерть героя, не меньше 0.
    static int stage_score(int time_s, int boss_kills, int deaths);
    // PlayManager::ClearCurrentStage: звёзды по grade1/grade2, лучший счёт, открытие сложностей и следующей стадии.
    int clear_stage(int stage, int difficulty, int score, const Mission& m);

    // Итоги боя кампании: начисления в прогресс и данные для экрана результатов.
    StageOutcome settle(int stage, int difficulty, const Mission& m, bool win, float time_s, int kills,
                        int boss_kills, int deaths, int hero_level, std::mt19937& rng);

    int normal_clears() const;  // GetNormalClearCount: 50 — открывается второй лист карты
    int clears(int difficulty) const;
    int total_stars() const;

    // Валюты и состояние (PlayManager+4/+8/+0xc, +0x10/+0x14).
    int gold = 0, leaf = 0, sp = 0;
    int stage = 1, difficulty = 0;  // последняя выбранная стадия на карте мира
    int hero = 1;                   // выбранный герой (unit_id)
    std::vector<int> heroes{1}, units{101};  // открытые герои и союзники
    std::map<int, int> items;                // предмет -> количество
    std::array<int, 5> hero_stats{};         // очки характеристик героя (траты "sp")
    int infinity_best = 0;                   // PlayManager+4284

private:
    std::array<StageRecord, kStages> stages_;
    std::string error_;
};

}  // namespace pw
