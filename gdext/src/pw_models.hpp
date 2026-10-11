// PWModels — строит сцены Godot из 3D-ресурсов оригинала.
// Модель: Node3D-иерархия частей (MeshInstance3D) + AnimationPlayer с анимациями stop/run/attack/end.
// Оси игры (X, Y по карте, Z вверх) переводятся в оси Godot как (X, Z, Y): карта лежит в плоскости XZ,
// "вниз по карте" = +Z, к зрителю. Это отражение: обход треугольников меняется на противоположный.
#pragma once

#include "pw/model.hpp"

#include <godot_cpp/classes/material.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/dictionary.hpp>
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

protected:
    static void _bind_methods();

private:
    Ref<Texture2D> texture_abs(const std::string& path);
    Ref<Material> material(const pw::Material& m);

    std::string root_;
    pw::ResourceLibrary res_;
    std::map<std::string, Ref<Texture2D>> textures_;
    std::map<std::string, Ref<Material>> materials_;
};

}  // namespace godot
