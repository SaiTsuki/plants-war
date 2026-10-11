// 3D-ресурсы оригинала: модели-иерархии из частей, таблицы материалов, ключевые анимации.
// Система координат как в игре: X вправо, Y "на зрителя" по карте, Z вверх (экспорт 3ds Max).
#pragma once

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pw {

struct V2 { float x = 0, y = 0; };
struct V3 { float x = 0, y = 0, z = 0; };
struct Quat { float x = 0, y = 0, z = 0, w = 1; };

struct MeshPart {
    std::string name, material;
    int parent = -1;
    V3 pivot, pos, scale{1, 1, 1};
    Quat rot;
    std::vector<V3> verts, normals;
    std::vector<V2> uvs;
    std::vector<std::array<int, 3>> faces, uvfaces;  // индексы с нуля
};

struct Model {
    std::vector<MeshPart> parts;
    int find(const std::string& name) const;
};

struct Material {
    std::string name, texture;  // texture — путь от data/
    V3 diffuse{255, 255, 255};
};

struct AnimKey {
    float time = 0;  // секунды
    V3 pos, scale{1, 1, 1};
    Quat rot;
};

struct Animation {
    float length = 0;  // секунды
    bool repeat = false;
    std::map<std::string, std::vector<AnimKey>> tracks;  // имя части -> ключи
};

struct ModelInstanceDef {
    std::string model_path, material_path;
    std::map<std::string, std::pair<std::string, bool>> animations;  // stop/run/attack/end -> (файл, repeat)
};

// Каталог ресурсов: читает 3d_resourcelist.xml и 3d/*.xml, кэширует загруженное.
class ResourceLibrary {
public:
    bool load(const std::string& root);
    bool has(const std::string& instance) const { return instances_.count(instance) > 0; }
    const ModelInstanceDef* instance(const std::string& name) const;

    std::shared_ptr<const Model> model(const std::string& path);
    std::shared_ptr<const std::vector<Material>> materials(const std::string& path);
    std::shared_ptr<const Animation> animation(const std::string& path, bool repeat);

    // Длительность анимации экземпляра (сек), 0 если её нет.
    float animation_length(const std::string& instance, const std::string& anim);

private:
    void parse_list(const std::string& file, const std::string& base);
    std::string resolve(const std::string& base, const std::string& path, const std::string& src) const;

    std::string root_;
    std::map<std::string, std::string> models_, materials_;
    std::map<std::string, std::pair<std::string, bool>> anims_;
    std::map<std::string, ModelInstanceDef> instances_;
    std::map<std::string, std::shared_ptr<const Model>> model_cache_;
    std::map<std::string, std::shared_ptr<const std::vector<Material>>> mat_cache_;
    std::map<std::string, std::shared_ptr<const Animation>> anim_cache_;
};

}  // namespace pw
