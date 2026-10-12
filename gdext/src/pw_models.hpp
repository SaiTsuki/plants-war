// PWModels — строит сцены Godot из 3D-ресурсов оригинала.
// Модель: Node3D-иерархия частей (MeshInstance3D) + AnimationPlayer с анимациями stop/run/attack/end.
// Оси игры (X, Y по карте, Z вверх) переводятся в оси Godot как (X, Z, Y): карта лежит в плоскости XZ,
// "вниз по карте" = +Z, к зрителю. Это отражение: обход треугольников меняется на противоположный.
#pragma once

#include "pw/ani.hpp"
#include "pw/model.hpp"

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <map>
#include <string>

namespace godot {

class PWModels : public RefCounted {
    GDCLASS(PWModels, RefCounted)

public:
    bool load(const String& data_dir);
    bool has(const String& instance) const;
    // Новый экземпляр модели; null, если такой нет.
    Node3D* instantiate(const String& instance);
    // Земля карты (словарь из PWGame.get_map()), 1 тайл = 1 единица Godot.
    Node3D* build_ground(const Dictionary& map);
    // Текстура по пути от data/ (кэшируется).
    Ref<Texture2D> texture(const String& rel_path);

    // 2D-ролики .wa2 (movieplayer из *_resourcelist.xml).
    // {repeat, billboard, length — тики по 17 мс, textures — Array[Texture2D]}; пусто, если нет.
    Dictionary movie_info(const String& player);
    PackedStringArray movie_players() const;  // все movieplayer из списков ресурсов
    // Кадр: по 7 чисел на спрайт в порядке отрисовки — номер текстуры в textures, x, y (экранные оси,
    // Y вниз), масштаб x, y, поворот (° по часовой), прозрачность.
    PackedFloat32Array movie_frame(const String& player, int tick);
    // Ролик ani напрямую (UI): {length, textures}; кадр — как movie_frame, номера текстур — в textures ani.
    Dictionary ani_movie_info(const String& ani, const String& movie);
    // .wa2 вне списков ресурсов под именем name (rel_path от data/, "Image/Tutorial/img2.wa2"); movie "#N" — по номеру.
    void add_ani(const String& name, const String& rel_path);
    PackedFloat32Array ani_movie_frame(const String& ani, const String& movie, int tick);
    // UI-раскладка из ui_list: {ani, font, items: [словарь элемента в порядке отрисовки]}; пусто — нет.
    Dictionary ui_layout(const String& name);
    // Растровый шрифт: {height, spacing, texture, glyphs: PackedInt32Array по 4 числа x y w h с пробела}.
    Dictionary bitmap_font(const String& name);
    // Узел effect_list ресурсов: {type, active_time, create_time, radius, speed, texture, resource}.
    Dictionary effect_node(const String& name);

protected:
    static void _bind_methods();

private:
    Ref<Texture2D> texture_abs(const std::string& path);
    Ref<Material> material(const pw::Material& m);

    std::string root_;
    std::string hd_;  // data_hd/ (tools/upscale.py): текстуры ×4; пусто — нет или выключено (PW_NO_HD=1)
    pw::ResourceLibrary res_;
    pw::AniLibrary ani_;
    std::map<std::string, Ref<Texture2D>> textures_;
    std::map<std::string, Ref<Material>> materials_;
};

}  // namespace godot
