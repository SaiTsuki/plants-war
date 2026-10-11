// PWGame — симуляция боя (pw::World) для GDScript.
// Координаты наружу — пиксели оригинала (x, y по карте); перевод в 3D делает сцена.
#pragma once

#include "pw/bot.hpp"
#include "pw/data.hpp"
#include "pw/model.hpp"
#include "pw/world.hpp"

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <memory>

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

    Array get_units() const;
    Array get_projectiles() const;
    Array get_beams() const;
    Array take_events();
    Dictionary get_map() const;
    Dictionary get_status() const;
    Array get_heroes() const;
    String text(const String& id) const;
    String error() const;

protected:
    static void _bind_methods();

private:
    pw::GameData data_;
    pw::ResourceLibrary res_;
    std::unique_ptr<pw::World> world_;
    pw::HeroBot bot_;
    bool autoplay_ = false;
    std::string error_;
};

}  // namespace godot
