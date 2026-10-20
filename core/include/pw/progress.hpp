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
    std::array<int, 3> standby{};    // докупленные PLANT POINTS этой стадии по сложностям (+0x14)
};

// Характеристики героя, докупленные очками sp (5 байт на героя с PlayManager+0xe0):
// сила, защита, скорость, HP, MP — каждая не выше 10. Порядок совпадает с StageSetup::hero_stats.
enum class HeroStat { Power = 0, Defense = 1, Speed = 2, Hp = 3, Mp = 4 };
using HeroStats = std::array<int, 5>;

// Предмет в инвентаре (ITEM_OWN, вектор PlayManager+0x58 — в порядке получения).
struct ItemOwn {
    int id = 0;
    int count = 0;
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
    int bonus_leaf = 0;         // порт: гарантированные листья за первую победу на стадии и сложности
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

    // Итоги бесконечного режима (InfinityScene): счёт — свободный параметр (в оригинале он уходит в рейтинг
    // онлайн): убитые звери·10 + убитые боссы·300 + секунды выживания − смерти героя·20. Лучший — infinity_best.
    static int infinity_score(int time_s, int kills, int boss_kills, int deaths);
    StageOutcome settle_infinity(float time_s, int kills, int boss_kills, int deaths);

    // Итоги боя кампании: начисления в прогресс и данные для экрана результатов.
    StageOutcome settle(int stage, int difficulty, const Mission& m, bool win, float time_s, int kills,
                        int boss_kills, int deaths, int hero_level, std::mt19937& rng, int towers = 0, int npc_lost = 0,
                        const GameData* data = nullptr);

    // --- Подготовка к бою (SettingScene). Методы возвращают id строки ошибки из string_table, "" — успех. ---
    static constexpr int kTraySize = 6, kStatMax = 10, kStandbyMax = 3;
    bool hero_unlocked(int id) const;
    bool unit_unlocked(int id) const;
    // TouchEndHero "unlock": прохождений normal/hard/hell не меньше условий героя, цена — gold или leaf.
    std::string unlock_hero(const GameData& d, int id);
    std::string select_hero(int id);  // PlayManager::SetSelectHeroID
    std::string add_stat(int hero_id, HeroStat s);  // "power_add"…: −1 sp, "no_stat" без очков
    const HeroStats& stats(int hero_id) const;
    std::string unlock_unit(const GameData& d, int id);  // "unlock" на вкладке союзников
    // PlayManager::EquipUnit в первую пустую ячейку: открытый, есть ячейка, хватает PLANT POINTS стадии.
    std::string equip_unit(const GameData& d, int id, int stage_points);
    void unequip_unit(int slot);  // PlayManager::UnequipUnit
    std::string buy_unit_slot(const GameData& d);  // "unlock_unit_slot": 4–6-я ячейка за листья
    // PLANT POINTS сверх стадии: на эту стадию и сложность (gold) или на все (leaf), вместе не больше 3.
    std::string buy_standby(const GameData& d, bool all_stages);
    int standby_bonus() const;  // SettingScene::CalcUnitPoint: min(3, на стадии + на всех)
    int unit_points_used(const GameData& d) const;
    // TouchEndUnit "start": "unit_zero" — пустой отряд; "more_unit" — есть ячейка и очко (предупреждение).
    std::string check_start(const GameData& d, int stage_points) const;
    std::vector<int> tray_units() const;  // занятые ячейки по порядку — StageSetup::unit_tray

    // --- Предметы и магазин (PlayManager::AddItemOwn/UseItemOwn, Shop::PopupMethod, SettingScene::TouchEndItem). ---
    static constexpr int kInventoryMax = 24, kQuickSlots = 3;
    int item_count(int id) const;  // GetItemOwn: 0 — нет
    void add_item(int id, int n);  // в конец списка, если предмета ещё не было
    bool consume_item(int id);     // −1 штука; на нуле предмет уходит из списка (быстрая ячейка остаётся)
    // Покупка позиции магазина: "inven_full" (новый вид при 24 видах), "no_gold"/"no_leaf"; "" — куплено.
    std::string buy_shop(const ShopEntry& e);
    void add_quick(int item_id);    // "add": в первую пустую быструю ячейку, все заняты — ничего
    void remove_quick(int slot);    // "quick1..3": очистить ячейку

    // --- Биржа порта: листья за золото по плавающему курсу (вместо покупки листьев за деньги). ---
    // Цена листа = kLeafBase · e^(давление / kLeafScale); давление растёт на каждый купленный лист,
    // падает на проданные (вкладка GOLD) и остывает на kMarketCool за каждый сыгранный бой.
    // Пачка стоит интеграл цены — купить разом или по листу выходит одинаково.
    static constexpr float kMarketCool = 0.8f;  // kLeafBase и kLeafScale — core/include/pw/tuning.hpp (pw::tune)
    int leaf_price(int n) const;      // золото за n листьев сейчас
    float leaf_rate() const;          // золото за лист сейчас (для витрины)
    // Гарантированные листья за первую победу: 5 + стадия/4, ×1 / ×1.5 / ×2 по сложности.
    static int first_clear_leaf(int stage, int difficulty);

    // --- Достижения (PlayManager::AddAchievementRecord, Achievement::CheckList, AchievementScene "get"). ---
    // Счётчики PlayManager+0xf80: 1–13 — типы достижений, 14 смерти героя, 15 разрушенные башни,
    // 16 убитые звери, 17 погибшие союзники (только статистика).
    enum Record { RecUnitUnlock = 1, RecHeroUnlock, RecBossKill, RecNormal3Star, RecGold, RecBuyLeaf, RecHpPotion,
                  RecMpPotion, RecRebirth, RecRecall, RecRegen, RecHardClear, RecHellClear, RecDeath, RecTower,
                  RecKill, RecNpcLost, kRecords };
    void add_record(const GameData& d, int rec, int n);  // + проверка достижений (для rec < 14)
    int achievement_progress(const AchievementData& a) const;
    // Открыть выполненные (Achievement::CheckList); новые id — в unlocked_new для плашки "Achievement Unlocked".
    void check_achievements(const GameData& d);
    // "get": награда открытого и ещё не полученного; "" — получено.
    std::string claim_achievement(const GameData& d, int id);
    int normal_3star() const;
    int total_score() const;  // GetTotalStagePoint: сумма лучших счётов

    int normal_clears() const;  // GetNormalClearCount: 50 — открывается второй лист карты
    int clears(int difficulty) const;
    int total_stars() const;

    // Валюты и состояние (PlayManager+4/+8/+0xc, +0x10/+0x14).
    int gold = 0, leaf = 0, sp = 0;
    int stage = 1, difficulty = 0;  // последняя выбранная стадия на карте мира
    int hero = 1;                   // выбранный герой (unit_id)
    std::vector<int> heroes{1}, units{101};  // открытые герои и союзники
    std::vector<ItemOwn> items;              // PlayManager+0x58: инвентарь
    std::array<int, kQuickSlots> quick{};    // PlayManager+4296: быстрые ячейки (id предмета, 0 — пусто)
    std::map<int, HeroStats> hero_stats;     // герой -> докупленные характеристики
    int unit_slots = 3;                      // PlayManager+0x30: открытые ячейки отряда
    std::array<int, kTraySize> tray{};       // PlayManager+0x88: союзники в ячейках, −1 — пусто
    int standby_all = 0;                     // PlayManager+3964: PLANT POINTS на всех стадиях
    int infinity_best = 0;                   // PlayManager+4284
    float leaf_pressure = 0;                 // биржа: «перегрев» спроса на листья, не меньше 0
    bool story2_seen = false;                // PlayManager+4308: сюжетная картинка перед вторым листом показана
    std::array<int, kRecords> records{};
    std::map<int, std::pair<bool, bool>> achieved;  // id -> (открыто, награда получена): PlayManager+(id+0x7f8)·2
    std::vector<int> unlocked_new;                  // открыты, плашка ещё не показана (не сохраняется)

private:
    std::array<StageRecord, kStages> stages_;
    std::string error_;
    bool pay(bool leaf_currency, int price, std::string& err);
};

}  // namespace pw
