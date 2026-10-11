#include "pw/model.hpp"

#include <pugixml.hpp>

#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace pw {

namespace {

V3 v3(const char* s) {
    V3 v;
    std::sscanf(s, "%f %f %f", &v.x, &v.y, &v.z);
    return v;
}

Quat quat(const char* s) {
    Quat q;
    std::sscanf(s, "%f %f %f %f", &q.x, &q.y, &q.z, &q.w);
    return q;
}

std::string dir_of(const std::string& path) { return fs::path(path).parent_path().string(); }

// <structure><node mesh="body"><node mesh="head"/>...</node></structure>
void walk_structure(pugi::xml_node node, int parent, Model& m) {
    for (auto n : node.children("node")) {
        int idx = m.find(n.attribute("mesh").as_string());
        if (idx >= 0) m.parts[idx].parent = parent;
        walk_structure(n, idx, m);
    }
}

}  // namespace

int Model::find(const std::string& name) const {
    for (size_t i = 0; i < parts.size(); ++i)
        if (parts[i].name == name) return static_cast<int>(i);
    return -1;
}

bool ResourceLibrary::load(const std::string& root) {
    root_ = root;
    parse_list(root + "/3d_resourcelist.xml", root);
    for (auto& e : fs::directory_iterator(root + "/3d"))
        if (e.is_regular_file() && e.path().extension() == ".xml")
            parse_list(e.path().string(), root + "/3d");
    return !instances_.empty();
}

std::string ResourceLibrary::resolve(const std::string& base, const std::string& path,
                                     const std::string& src) const {
    // В общем списке пути от data/ ("/3d/Holy/"), в списках юнитов — от data/3d/ ("/Unit/").
    for (const auto& b : {base, root_, root_ + "/3d"}) {
        std::string p = b + path + src;
        if (fs::exists(p)) return p;
    }
    return base + path + src;
}

void ResourceLibrary::parse_list(const std::string& file, const std::string& base) {
    pugi::xml_document doc;
    if (!doc.load_file(file.c_str())) return;
    auto r = doc.child("resource_list");
    auto add = [&](const char* list, const char* item, std::map<std::string, std::string>& dst) {
        for (auto e : r.child(list).children(item))
            dst[e.attribute("name").as_string()] =
                resolve(base, e.attribute("path").as_string(), e.attribute("src").as_string());
    };
    add("model_list", "model", models_);
    add("materialtable_list", "materialtable", materials_);
    for (auto e : r.child("animationtable_list").children("animationtable"))
        anims_[e.attribute("name").as_string()] = {
            resolve(base, e.attribute("path").as_string(), e.attribute("src").as_string()),
            std::string(e.attribute("repeat").as_string()) == "true"};
    for (auto e : r.child("modelinstance_list").children("modelinstance")) {
        ModelInstanceDef d;
        d.model_path = models_[e.attribute("model").as_string()];
        d.material_path = materials_[e.attribute("materialtable").as_string()];
        for (auto a : e.children("animation")) {
            auto it = anims_.find(a.attribute("animationtable").as_string());
            if (it != anims_.end()) d.animations[a.attribute("name").as_string()] = it->second;
        }
        instances_[e.attribute("name").as_string()] = d;
    }
}

const ModelInstanceDef* ResourceLibrary::instance(const std::string& name) const {
    auto it = instances_.find(name);
    return it == instances_.end() ? nullptr : &it->second;
}

std::shared_ptr<const Model> ResourceLibrary::model(const std::string& path) {
    if (auto it = model_cache_.find(path); it != model_cache_.end()) return it->second;
    auto m = std::make_shared<Model>();
    pugi::xml_document doc;
    if (doc.load_file(path.c_str())) {
        auto root = doc.child("model");
        for (auto e : root.children("mesh")) {
            MeshPart p;
            p.name = e.attribute("name").as_string();
            p.material = e.child_value("material");
            p.pivot = v3(e.child_value("pivot"));
            p.pos = v3(e.child_value("pos"));
            p.scale = v3(e.child_value("scale"));
            p.rot = quat(e.child_value("rotation"));
            // Списки пронумерованы с 1: "<vert>N x y z</vert>", индексы граней — тоже с 1 (как float).
            for (auto v : e.child("vertex_list").children("vert")) {
                int n; V3 x;
                std::sscanf(v.child_value(), "%d %f %f %f", &n, &x.x, &x.y, &x.z);
                p.verts.push_back(x);
            }
            for (auto v : e.child("normal_list").children("normal")) {
                int n; V3 x;
                std::sscanf(v.child_value(), "%d %f %f %f", &n, &x.x, &x.y, &x.z);
                p.normals.push_back(x);
            }
            for (auto v : e.child("uv_list").children("uv")) {
                int n; V2 x;
                std::sscanf(v.child_value(), "%d %f %f", &n, &x.x, &x.y);
                p.uvs.push_back(x);
            }
            auto tri = [](const char* s) {
                int n; float a, b, c;
                std::sscanf(s, "%d %f %f %f", &n, &a, &b, &c);
                return std::array<int, 3>{int(a) - 1, int(b) - 1, int(c) - 1};
            };
            for (auto f : e.child("face_list").children("face")) p.faces.push_back(tri(f.child_value()));
            for (auto f : e.child("uvface_list").children("uvface")) p.uvfaces.push_back(tri(f.child_value()));
            m->parts.push_back(std::move(p));
        }
        walk_structure(root.child("structure"), -1, *m);
    }
    model_cache_[path] = m;
    return m;
}

std::shared_ptr<const std::vector<Material>> ResourceLibrary::materials(const std::string& path) {
    if (auto it = mat_cache_.find(path); it != mat_cache_.end()) return it->second;
    auto list = std::make_shared<std::vector<Material>>();
    pugi::xml_document doc;
    if (doc.load_file(path.c_str())) {
        for (auto e : doc.child("material_list").children("material")) {
            Material mt;
            mt.name = e.child_value("name");
            mt.diffuse = v3(e.child_value("diffuse"));
            std::string tex = e.child_value("map");
            if (!tex.empty()) mt.texture = dir_of(path) + "/" + tex;
            list->push_back(mt);
        }
    }
    mat_cache_[path] = list;
    return list;
}

std::shared_ptr<const Animation> ResourceLibrary::animation(const std::string& path, bool repeat) {
    if (auto it = anim_cache_.find(path); it != anim_cache_.end()) return it->second;
    auto a = std::make_shared<Animation>();
    a->repeat = repeat;
    pugi::xml_document doc;
    if (doc.load_file(path.c_str())) {
        auto root = doc.child("animation");
        float fps = root.attribute("fps").as_float(30);
        if (fps <= 0) fps = 30;
        a->length = root.attribute("last_time").as_float() / fps;
        for (auto o : root.children("obj")) {
            auto& keys = a->tracks[o.attribute("name").as_string()];
            for (auto k : o.children("key")) {
                AnimKey key;
                key.time = static_cast<float>(std::atof(k.attribute("time").as_string())) / fps;  // "12f"
                key.pos = v3(k.attribute("pos").as_string());
                key.scale = v3(k.attribute("scale").as_string("1 1 1"));
                key.rot = quat(k.attribute("rotation").as_string("0 0 0 1"));
                keys.push_back(key);
            }
        }
    }
    anim_cache_[path] = a;
    return a;
}

float ResourceLibrary::animation_length(const std::string& instance, const std::string& anim) {
    auto d = this->instance(instance);
    if (!d) return 0;
    auto it = d->animations.find(anim);
    if (it == d->animations.end()) return 0;
    return animation(it->second.first, it->second.second)->length;
}

}  // namespace pw
