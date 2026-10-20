// PWGame — симуляция боя (pw::World) для GDScript.
// Координаты наружу — пиксели оригинала (x, y по карте); перевод в 3D делает сцена.
#pragma once

#include "pw/bot.hpp"
#include "pw/data.hpp"
#include "pw/model.hpp"
#include "pw/progress.hpp"
#include "pw/world.hpp"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <memory>
#include <random>

namespace godot {

class PWGame : public RefCounted {
    GDCLASS(PWGame, RefCounted)

public:
    bool load(const String& data_dir);
    bool start(const String& stage, int hero_unit_id, int difficulty);
    void step(double dt);
    void set_autoplay(bool on) { autoplay_ = on; }
    bool get_autoplay() const { return autoplay_; }

    void order_move(const Vector2& pos);
    void order_attack(int unit_id);
    void order_hold();
    int order_units(const PackedInt32Array& ids, int cmd, const Vector2& pos, int target);
    void set_rally(const Vector2& pos);
    void clear_rally();

    // Скиллы героя: 4 ячейки, очки навыка, прокачка, применение (по юниту или в точку).
    Array get_skills() const;
    int get_skill_points() const;
    bool learn_skill(int slot);
    bool train_hero(bool hp);
    bool use_skill(int slot, int target_unit, const Vector2& pos);

    Array get_units() const;
    Array get_projectiles() const;
    Array get_beams() const;
    Array take_events();
    Dictionary get_map() const;
    Dictionary get_status() const;
    Dictionary get_objective() const;
    Array get_heroes() const;
    // effect_list: {type: movie|effect|model, target: damage|attack|info|null, resource}; пусто — нет такого.
    Dictionary get_effect(const String& name) const;
    String text(const String& id) const;
    String error() const;

    // Прогресс игрока (pw::Progress): файл сохранения, карта мира, итоги боя кампании.
    bool load_progress(const String& path);  // нет файла — новый прогресс, true
    bool save_progress(const String& path);
    void reset_progress();
    Dictionary get_progress() const;
    void select_stage(int stage, int difficulty);
    Array get_worldmap() const;  // [{num, x, y}]
    // Бой выбранной в прогрессе стадии: герой, его характеристики и отряд — из прогресса.
    bool start_from_progress();
    bool start_infinity();  // InfinityScene "start": stage_000, герой и отряд из сохранения
    Dictionary finish_infinity();
    // Подготовка к бою (SettingScene): каталог героев и союзников, действия; "" — успех, иначе id строки.
    Array get_catalog(const String& type) const;  // "player" | "npc", по order
    Array get_hero_stats(int hero_id) const;
    int stage_points() const;  // PLANT POINTS выбранной стадии (<unit_point>)
    String unlock_hero(int id);
    String select_hero(int id);
    String add_stat(int hero_id, int stat);
    String unlock_unit(int id);
    String equip_unit(int id);
    void unequip_unit(int slot);
    String buy_unit_slot();
    String buy_standby(bool all_stages);
    String check_start() const;
    // Предметы и магазин. Каталог: [{id, name, icon, title, info, leaf, cost, time}].
    Array get_items() const;
    // Позиции магазина вкладки "item" | "gold": [{kind, item, count, leaf, price, discount, icon, title, comment}].
    Array get_shop(const String& tab) const;
    String buy_shop(const String& tab, int index);
    void add_item(int id, int n) { progress_.add_item(id, n); }  // PlayManager::AddItemOwn
    void add_quick(int item_id);
    void remove_quick(int slot);
    // В бою: предмет из инвентаря (Inventory::UseItem), при успехе −1 штука. "" — применён, иначе id строки.
    String use_item(int item_id);
    double item_cooldown(int item_id) const;
    Dictionary get_item_timers() const;
    // Достижения: [{id, title, info, done, got, progress, value, reward}], награда "get", новые открытия.
    Array get_achievements() const;
    String claim_achievement(int id);
    PackedInt32Array take_new_achievements();
    Array get_stats() const;  // вкладка MY STATS: [{name, value}]
    void set_story2_seen() { progress_.story2_seen = true; }
    // Итог текущего боя кампании (stage — номер стадии): начисления и данные для экрана результатов.
    Dictionary finish_stage(int stage, int difficulty);

protected:
    static void _bind_methods();

private:
    pw::GameData data_;
    pw::ResourceLibrary res_;
    std::unique_ptr<pw::World> world_;
    pw::HeroBot bot_;
    pw::Progress progress_;
    std::mt19937 rng_{std::random_device{}()};
    bool autoplay_ = false;
    std::string error_;
};

}  // namespace godot
