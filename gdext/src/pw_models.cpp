#include "pw_models.hpp"

#include <cstdlib>
#include <filesystem>

#include <godot_cpp/classes/animation.hpp>
#include <godot_cpp/classes/animation_library.hpp>
#include <godot_cpp/classes/animation_player.hpp>
#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/packed_vector2_array.hpp>
#include <godot_cpp/variant/packed_vector3_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>

namespace godot {

namespace {

std::string str(const String& s) { return s.utf8().get_data(); }

// Игровые оси -> оси Godot: (x, y, z) -> (x, z, y).
Vector3 conv(const pw::V3& v) { return Vector3(v.x, v.z, v.y); }
Vector3 conv_scale(const pw::V3& v) { return Vector3(v.x, v.z, v.y); }
// Поворот при отражении y<->z: ось меняет компоненты местами, угол меняет знак.
Quaternion conv(const pw::Quat& q) {
    Quaternion r(-q.x, -q.z, -q.y, q.w);
    return r.length_squared() > 1e-8 ? r.normalized() : Quaternion();
}

String node_path(const pw::Model& m, int idx) {
    String p;
    for (int i = idx; i >= 0; i = m.parts[i].parent)
        p = p.is_empty() ? String::utf8(m.parts[i].name.c_str()) : String::utf8(m.parts[i].name.c_str()) + "/" + p;
    return p;
}

}  // namespace

bool PWModels::load(const String& data_dir) {
    root_ = str(data_dir);
    while (!root_.empty() && root_.back() == '/') root_.pop_back();
    hd_.clear();
    const char* off = std::getenv("PW_NO_HD");
    if (!(off && *off && std::string(off) != "0") && std::filesystem::is_directory(root_ + "_hd")) hd_ = root_ + "_hd";
    if (!ani_.load(root_)) UtilityFunctions::push_warning("PWModels: ", String::utf8(ani_.error().c_str()));
    return res_.load(root_);
}

Dictionary PWModels::movie_info(const String& player) {
    Dictionary d;
    const pw::MoviePlayerDef* p = ani_.player(str(player));
    if (!p) return d;
    Array textures;
    for (auto& part : p->parts)
        if (auto a = ani_.ani(part.ani))
            for (auto& t : a->textures) textures.push_back(texture_abs(root_ + "/" + a->dir + t));
    d["repeat"] = p->repeat;
    d["billboard"] = p->billboard;
    d["length"] = ani_.player_length(p->name);
    d["textures"] = textures;
    return d;
}

PackedStringArray PWModels::movie_players() const {
    PackedStringArray out;
    for (auto& [name, d] : ani_.players()) out.push_back(String::utf8(name.c_str()));
    return out;
}

PackedFloat32Array PWModels::movie_frame(const String& player, int tick) {
    PackedFloat32Array out;
    const pw::MoviePlayerDef* p = ani_.player(str(player));
    if (!p) return out;
    std::vector<pw::MovieSprite> sprites;
    int base = 0;
    for (auto& part : p->parts) {
        auto a = ani_.ani(part.ani);
        if (!a) continue;
        if (auto* m = a->movie(part.movie)) {
            sprites.clear();
            pw::sample_movie(*m, tick, sprites);
            for (auto& s : sprites) {
                float v[7] = {float(base + s.tex), s.x + part.x, s.y + part.y, s.sx, s.sy, s.rot, s.alpha};
                for (float x : v) out.push_back(x);
            }
        }
        base += int(a->textures.size());
    }
    return out;
}

Dictionary PWModels::ani_movie_info(const String& ani, const String& movie) {
    Dictionary d;
    auto a = ani_.ani(str(ani));
    const pw::AniMovie* m = a ? a->movie(str(movie)) : nullptr;
    if (!m) return d;
    Array textures;
    for (auto& t : a->textures) textures.push_back(texture_abs(root_ + "/" + a->dir + t));
    d["length"] = m->length();
    d["textures"] = textures;
    return d;
}

void PWModels::add_ani(const String& name, const String& rel_path) {
    std::string p = str(rel_path);
    size_t slash = p.rfind('/');
    std::string dir = slash == std::string::npos ? "" : "/" + p.substr(0, slash + 1);
    ani_.add_ani(str(name), dir, p.substr(slash == std::string::npos ? 0 : slash + 1));
}

PackedFloat32Array PWModels::ani_movie_frame(const String& ani, const String& movie, int tick) {
    PackedFloat32Array out;
    auto a = ani_.ani(str(ani));
    const pw::AniMovie* m = a ? a->movie(str(movie)) : nullptr;
    if (!m) return out;
    std::vector<pw::MovieSprite> sprites;
    pw::sample_movie(*m, tick, sprites);
    for (auto& s : sprites) {
        float v[7] = {float(s.tex), s.x, s.y, s.sx, s.sy, s.rot, s.alpha};
        for (float x : v) out.push_back(x);
    }
    return out;
}

Dictionary PWModels::ui_layout(const String& name) {
    Dictionary d;
    const pw::UiDef* def = ani_.ui(str(name));
    auto l = ani_.ui_layout(str(name));
    if (!def || !l) return d;
    auto gs = [](const std::string& x) { return String::utf8(x.c_str()); };
    Array items;
    for (auto& it : l->items) {
        Dictionary e;
        e["kind"] = it.kind == pw::UiItem::Button ? "button" : it.kind == pw::UiItem::Image ? "image" : "text";
        e["name"] = gs(it.name);
        e["pos"] = Vector2(it.x, it.y);
        e["depth"] = it.depth;
        e["enable"] = it.enable;
        if (it.kind == pw::UiItem::Button) {
            e["area"] = Rect2(float(it.area[0]), float(it.area[1]), float(it.area[2]), float(it.area[3]));
            e["sound"] = gs(it.sound);
            e["idle"] = gs(it.idle);
            e["idle_repeat"] = it.idle_repeat;
            e["selected"] = gs(it.selected);
            e["selected_repeat"] = it.selected_repeat;
        } else if (it.kind == pw::UiItem::Image) {
            e["movie"] = gs(it.movie);
            e["repeat"] = it.repeat;
        } else {
            e["system_font"] = it.system_font;
            e["bold"] = it.bold;
            e["multiline"] = it.multiline;
            e["size"] = it.size;
            e["width"] = it.width;
            e["color"] = Color(it.color[0], it.color[1], it.color[2], it.color[3]);
            e["align"] = gs(it.align);
            e["valign"] = gs(it.valign);
            e["text"] = gs(it.text);
        }
        items.push_back(e);
    }
    d["ani"] = gs(def->ani);
    d["font"] = gs(def->font);
    d["items"] = items;
    return d;
}

Dictionary PWModels::bitmap_font(const String& name) {
    Dictionary d;
    auto f = ani_.font(str(name));
    if (!f) return d;
    PackedInt32Array glyphs;
    for (auto& g : f->glyphs)
        for (int v : g) glyphs.push_back(v);
    d["height"] = f->height;
    d["spacing"] = f->spacing;
    d["texture"] = texture_abs(root_ + "/" + f->texture);
    d["glyphs"] = glyphs;
    return d;
}

Dictionary PWModels::effect_node(const String& name) {
    Dictionary d;
    const pw::EffectNodeDef* e = ani_.effect(str(name));
    if (!e) return d;
    d["type"] = String::utf8(e->type.c_str());
    d["active_time"] = e->active_time;
    d["create_time"] = e->create_time;
    d["radius"] = e->radius;
    d["speed"] = e->speed;
    d["texture"] = e->texture.empty() ? Ref<Texture2D>() : texture_abs(root_ + "/" + e->texture);
    d["resource"] = String::utf8(e->resource.c_str());
    return d;
}

bool PWModels::has(const String& instance) const { return res_.has(str(instance)); }

Ref<Texture2D> PWModels::texture_abs(const std::string& path) {
    if (auto it = textures_.find(path); it != textures_.end()) return it->second;
    Ref<Texture2D> tex;
    Ref<Image> img = Image::load_from_file(String::utf8(path.c_str()));
    if (img.is_valid() && !img->is_empty()) {
        // Апскейл из data_hd/: те же пиксели ×4, но логический размер — как у оригинала
        // (раскладки, атласы шрифтов и тайлов считают в пикселях оригинала).
        Ref<Image> hd;
        if (!hd_.empty() && path.rfind(root_ + "/", 0) == 0) {
            std::string hp = hd_ + path.substr(root_.size());
            if (std::filesystem::exists(hp)) hd = Image::load_from_file(String::utf8(hp.c_str()));
        }
        if (hd.is_valid() && !hd->is_empty()) {
            Vector2i logical = img->get_size();
            hd->generate_mipmaps();
            Ref<ImageTexture> it = ImageTexture::create_from_image(hd);
            it->set_size_override(logical);
            tex = it;
        } else {
            img->generate_mipmaps();
            tex = ImageTexture::create_from_image(img);
        }
    } else {
        UtilityFunctions::push_warning("PWModels: нет текстуры ", String::utf8(path.c_str()));
    }
    textures_[path] = tex;
    return tex;
}

Ref<Texture2D> PWModels::texture(const String& rel_path) { return texture_abs(root_ + "/" + str(rel_path)); }

Ref<Material> PWModels::material(const pw::Material& m) {
    std::string key = m.texture + "|" + m.name;
    if (auto it = materials_.find(key); it != materials_.end()) return it->second;
    Ref<StandardMaterial3D> mat;
    mat.instantiate();
    if (!m.texture.empty()) {
        Ref<Texture2D> tex = texture_abs(m.texture);
        if (tex.is_valid()) mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, tex);
    }
    mat->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
    mat->set_shading_mode(BaseMaterial3D::SHADING_MODE_PER_VERTEX);
    mat->set_specular_mode(BaseMaterial3D::SPECULAR_DISABLED);
    mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);  // у части моделей (база) обход граней обратный
    materials_[key] = mat;
    return mat;
}

Node3D* PWModels::instantiate(const String& instance) {
    const pw::ModelInstanceDef* def = res_.instance(str(instance));
    if (!def) return nullptr;
    auto model = res_.model(def->model_path);
    auto mats = res_.materials(def->material_path);

    Node3D* root = memnew(Node3D);
    root->set_name(instance);
    std::vector<Node3D*> nodes(model->parts.size(), nullptr);
    // Родители раньше детей: создаём узлы, затем вешаем по иерархии.
    for (size_t i = 0; i < model->parts.size(); ++i) {
        const pw::MeshPart& p = model->parts[i];
        Node3D* n;
        if (!p.faces.empty()) {
            PackedVector3Array verts, normals;
            PackedVector2Array uvs;
            for (size_t f = 0; f < p.faces.size(); ++f) {
                const auto& face = p.faces[f];
                const std::array<int, 3> uvf = f < p.uvfaces.size() ? p.uvfaces[f] : std::array<int, 3>{-1, -1, -1};
                // Обход 3ds Max (против часовой) после отражения осей становится по часовой —
                // как раз лицевым для Godot, поэтому порядок вершин сохраняем.
                for (int k : {0, 1, 2}) {
                    int vi = face[k];
                    if (vi < 0 || vi >= int(p.verts.size())) vi = 0;
                    // Вершины хранятся со сдвигом на pivot части: локальная точка = v + pivot.
                    const pw::V3& v = p.verts[vi];
                    verts.push_back(conv(pw::V3{v.x + p.pivot.x, v.y + p.pivot.y, v.z + p.pivot.z}));
                    normals.push_back(vi < int(p.normals.size()) ? conv(p.normals[vi]).normalized() : Vector3(0, 1, 0));
                    int ui = uvf[k];
                    pw::V2 uv = ui >= 0 && ui < int(p.uvs.size()) ? p.uvs[ui] : pw::V2{};
                    uvs.push_back(Vector2(uv.x, uv.y));
                }
            }
            Array arrays;
            arrays.resize(Mesh::ARRAY_MAX);
            arrays[Mesh::ARRAY_VERTEX] = verts;
            arrays[Mesh::ARRAY_NORMAL] = normals;
            arrays[Mesh::ARRAY_TEX_UV] = uvs;
            Ref<ArrayMesh> mesh;
            mesh.instantiate();
            mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
            for (auto& m : *mats)
                if (m.name == p.material || mats->size() == 1) {
                    mesh->surface_set_material(0, material(m));
                    break;
                }
            MeshInstance3D* mi = memnew(MeshInstance3D);
            mi->set_mesh(mesh);
            n = mi;
        } else {
            n = memnew(Node3D);  // служебные точки: damage, attack, info
        }
        n->set_name(String::utf8(p.name.c_str()));
        n->set_position(conv(p.pos));
        n->set_quaternion(conv(p.rot));
        n->set_scale(conv_scale(p.scale));
        nodes[i] = n;
    }
    for (size_t i = 0; i < nodes.size(); ++i) {
        int parent = model->parts[i].parent;
        if (parent >= 0 && parent != int(i)) nodes[parent]->add_child(nodes[i]);
        else root->add_child(nodes[i]);
    }

    if (!def->animations.empty()) {
        AnimationPlayer* player = memnew(AnimationPlayer);
        player->set_name("AnimationPlayer");
        Ref<AnimationLibrary> lib;
        lib.instantiate();
        for (auto& [name, src] : def->animations) {
            auto a = res_.animation(src.first, src.second);
            Ref<Animation> anim;
            anim.instantiate();
            anim->set_length(std::max(a->length, 1.f / 30.f));
            anim->set_loop_mode(a->repeat ? Animation::LOOP_LINEAR : Animation::LOOP_NONE);
            for (auto& [part, keys] : a->tracks) {
                int idx = model->find(part);
                if (idx < 0 || keys.empty()) continue;
                NodePath path(node_path(*model, idx));
                int tp = anim->add_track(Animation::TYPE_POSITION_3D);
                int tr = anim->add_track(Animation::TYPE_ROTATION_3D);
                int ts = anim->add_track(Animation::TYPE_SCALE_3D);
                anim->track_set_path(tp, path);
                anim->track_set_path(tr, path);
                anim->track_set_path(ts, path);
                for (auto& k : keys) {
                    anim->position_track_insert_key(tp, k.time, conv(k.pos));
                    anim->rotation_track_insert_key(tr, k.time, conv(k.rot));
                    anim->scale_track_insert_key(ts, k.time, conv_scale(k.scale));
                }
            }
            lib->add_animation(String::utf8(name.c_str()), anim);
        }
        player->add_animation_library("", lib);
        root->add_child(player);
    }
    return root;
}

// Земля карты порта (слой ground: 0 трава, 1 дорога, 2 лес): тайлы атласа без перехода между травой и землёй не стыкуются,
// поэтому текстура запекается — трава и грунт смешиваются по сглаженной маске, лес затемняется.
static Ref<ImageTexture> bake_ground(const std::string& atlas_path, const PackedByteArray& ground, int w, int h, int tw, int th) {
    Ref<Image> atlas = Image::load_from_file(String::utf8(atlas_path.c_str()));
    if (atlas.is_null() || atlas->is_empty()) return Ref<ImageTexture>();
    atlas->convert(Image::FORMAT_RGBA8);
    const int aw = atlas->get_width(), cols = std::max(1, aw / tw);
    const PackedByteArray apx = atlas->get_data();
    const uint8_t* ap = apx.ptr();
    const int W = w * tw, H = h * th;
    // Маски по тайлам, размытые дважды: dirt — дорога, wood — лес.
    auto blur = [&](std::vector<float>& m) {
        for (int pass = 0; pass < 2; ++pass) {
            std::vector<float> o(m.size(), 0.f);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x) {
                    float s = 0;
                    int n = 0;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            int nx = std::clamp(x + dx, 0, w - 1), ny = std::clamp(y + dy, 0, h - 1);
                            s += m[ny * w + nx];
                            ++n;
                        }
                    o[y * w + x] = s / float(n);
                }
            m.swap(o);
        }
    };
    std::vector<float> dirt(w * h, 0.f), wood(w * h, 0.f);
    for (int i = 0; i < w * h; ++i) {
        uint8_t g = ground[i];
        dirt[i] = g == 1 ? 1.f : 0.f;
        wood[i] = g == 2 ? 1.f : 0.f;
    }
    blur(dirt);
    blur(wood);
    auto sample = [&](const std::vector<float>& m, float fx, float fy) {
        fx = std::clamp(fx - 0.5f, 0.f, float(w - 1));
        fy = std::clamp(fy - 0.5f, 0.f, float(h - 1));
        int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
        float tx = fx - float(x0), ty = fy - float(y0);
        float a = m[y0 * w + x0] * (1 - tx) + m[y0 * w + x1] * tx, b = m[y1 * w + x0] * (1 - tx) + m[y1 * w + x1] * tx;
        return a * (1 - ty) + b * ty;
    };
    auto smooth = [](float v, float lo, float hi) {
        float t = std::clamp((v - lo) / (hi - lo), 0.f, 1.f);
        return t * t * (3.f - 2.f * t);
    };
    static const int kGrass[4] = {0, 1, 7, 8}, kDirt[4] = {3, 4, 10, 11};  // чистые тайлы атласа (без рисунка)
    PackedByteArray out;
    out.resize(int64_t(W) * H * 3);
    uint8_t* op = out.ptrw();
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int tx = x / tw, ty = y / th, px = x % tw, py = y % th;
            unsigned hsh = unsigned(tx * 73856093u) ^ unsigned(ty * 19349663u);
            auto atlas_px = [&](int id, int c) {
                int ax = 2 + (id % cols) * tw + px, ay = 2 + (id / cols) * th + py;
                return float(ap[(ay * aw + ax) * 4 + c]);
            };
            float d = smooth(sample(dirt, (float(x) + 0.5f) / float(tw), (float(y) + 0.5f) / float(th)), 0.3f, 0.7f);
            float f = smooth(sample(wood, (float(x) + 0.5f) / float(tw), (float(y) + 0.5f) / float(th)), 0.25f, 0.75f);
            int gi = kGrass[(hsh >> 3) & 3], di = kDirt[(hsh >> 5) & 3];
            float c[3];
            for (int k = 0; k < 3; ++k) {
                float g = atlas_px(gi, k), r = atlas_px(di, k);
                float v = g + (r - g) * d;
                // Лес: темнее и зеленее.
                static const float kTint[3] = {0.30f, 0.42f, 0.30f};
                c[k] = v + (v * kTint[k] - v) * f;
            }
            uint8_t* o = op + (int64_t(y) * W + x) * 3;
            for (int k = 0; k < 3; ++k) o[k] = uint8_t(std::clamp(c[k], 0.f, 255.f));
        }
    Ref<Image> img = Image::create_from_data(W, H, false, Image::FORMAT_RGB8, out);
    img->generate_mipmaps();
    return ImageTexture::create_from_image(img);
}

Node3D* PWModels::build_ground(const Dictionary& map) {
    int w = map.get("w", 0), h = map.get("h", 0);
    int tw = map.get("tile_w", 32), th = map.get("tile_h", 32);
    String src = map.get("tile_src", "tile.png");
    PackedInt32Array tiles = map.get("tiles", PackedInt32Array());
    PackedByteArray ground = map.get("ground", PackedByteArray());
    Ref<Texture2D> tex = texture("Map/" + src);
    Node3D* root = memnew(Node3D);
    root->set_name("Ground");
    if (tex.is_null() || w <= 0 || h <= 0) return root;
    bool baked_ok = false;
    if (ground.size() == w * h) {
        // Карта порта: одна запечённая текстура на всю землю.
        Ref<ImageTexture> baked = bake_ground(root_ + "/Map/" + str(src), ground, w, h, tw, th);
        if (baked.is_valid()) {
            PackedVector3Array gv, gn;
            PackedVector2Array gu;
            Vector3 a(0, 0, 0), b(w, 0, 0), c(w, 0, h), d(0, 0, h);
            Vector2 ua(0, 0), ub(1, 0), uc(1, 1), ud(0, 1);
            for (auto [p, uv] : {std::pair{a, ua}, {b, ub}, {c, uc}, {a, ua}, {c, uc}, {d, ud}}) {
                gv.push_back(p);
                gn.push_back(Vector3(0, 1, 0));
                gu.push_back(uv);
            }
            Array ga;
            ga.resize(Mesh::ARRAY_MAX);
            ga[Mesh::ARRAY_VERTEX] = gv;
            ga[Mesh::ARRAY_NORMAL] = gn;
            ga[Mesh::ARRAY_TEX_UV] = gu;
            Ref<ArrayMesh> gm;
            gm.instantiate();
            gm->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, ga);
            Ref<StandardMaterial3D> gmat;
            gmat.instantiate();
            gmat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, baked);
            gmat->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
            gmat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
            gmat->set_specular_mode(BaseMaterial3D::SPECULAR_DISABLED);
            gm->surface_set_material(0, gmat);
            MeshInstance3D* gi = memnew(MeshInstance3D);
            gi->set_name("Tiles");
            gi->set_mesh(gm);
            root->add_child(gi);
            baked_ok = true;  // обычная сетка тайлов ниже не нужна, края карты — те же
        }
    }

    if (!baked_ok) {
    // TileMap::CreateTile: тайлы tw x th, отступ 2 px от края атласа, столбцов = ширина / tw.
    const float pad = 2.f, inset = 0.5f;
    const float iw = float(tex->get_width()), ih = float(tex->get_height());
    const int cols = std::max(1, int(iw) / tw);
    PackedVector3Array verts, normals;
    PackedVector2Array uvs;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            int t = y * w + x < tiles.size() ? tiles[y * w + x] : 0;
            float u0 = (pad + (t % cols) * tw + inset) / iw, u1 = (pad + (t % cols + 1) * tw - inset) / iw;
            float v0 = (pad + (t / cols) * th + inset) / ih, v1 = (pad + (t / cols + 1) * th - inset) / ih;
            Vector3 a(x, 0, y), b(x + 1, 0, y), c(x + 1, 0, y + 1), d(x, 0, y + 1);
            Vector2 ua(u0, v0), ub(u1, v0), uc(u1, v1), ud(u0, v1);
            // По часовой стрелке при взгляде сверху — лицевая сторона в Godot.
            for (auto [p, uv] : {std::pair{a, ua}, {b, ub}, {c, uc}, {a, ua}, {c, uc}, {d, ud}}) {
                verts.push_back(p);
                normals.push_back(Vector3(0, 1, 0));
                uvs.push_back(uv);
            }
        }
    Array arrays;
    arrays.resize(Mesh::ARRAY_MAX);
    arrays[Mesh::ARRAY_VERTEX] = verts;
    arrays[Mesh::ARRAY_NORMAL] = normals;
    arrays[Mesh::ARRAY_TEX_UV] = uvs;
    Ref<ArrayMesh> mesh;
    mesh.instantiate();
    mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
    Ref<StandardMaterial3D> mat;
    mat.instantiate();
    mat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, tex);
    mat->set_texture_filter(BaseMaterial3D::TEXTURE_FILTER_LINEAR_WITH_MIPMAPS);
    mat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
    mat->set_specular_mode(BaseMaterial3D::SPECULAR_DISABLED);
    mesh->surface_set_material(0, mat);
    MeshInstance3D* mi = memnew(MeshInstance3D);
    mi->set_name("Tiles");
    mi->set_mesh(mesh);
    root->add_child(mi);
    }

    // Края карты: TileMap рисует три квада с Map/side.png (срез земли, к низу темнеет). Размеры квадов в
    // декомпиляте потеряны (float) — свободный параметр: камера смотрит наискосок и за краем видна пустота,
    // поэтому текстура ложится плоской каймой шириной 14 тайлов вокруг карты и темнеет к её внешнему краю.
    Ref<Texture2D> side = texture("Map/side.png");
    if (side.is_valid()) {
        const float ext = 14.f, tile_uv = 4.f;
        PackedVector3Array sv, sn;
        PackedVector2Array su;
        PackedColorArray sc;
        // Прямоугольник [x0,x1]×[z0,z1]; v растёт от края карты наружу (vin→vout), по оси вдоль края — u.
        auto quad = [&](float x0, float z0, float x1, float z1, bool along_x, bool outward_pos) {
            float lenu = (along_x ? x1 - x0 : z1 - z0) / tile_uv, lenv = (along_x ? z1 - z0 : x1 - x0) / ext;
            auto uvf = [&](float x, float z) {
                float uu = ((along_x ? x - x0 : z - z0)) / tile_uv;
                float vv = (along_x ? z - z0 : x - x0) / (along_x ? (z1 - z0) : (x1 - x0));
                if (!outward_pos) vv = 1.f - vv;
                return Vector2(uu, vv);
            };
            (void)lenu; (void)lenv;
            Vector3 pa(x0, -0.02f, z0), pb(x1, -0.02f, z0), pc(x1, -0.02f, z1), pd(x0, -0.02f, z1);
            for (Vector3 p : {pa, pb, pc, pa, pc, pd}) {
                sv.push_back(p);
                sn.push_back(Vector3(0, 1, 0));
                Vector2 uv = uvf(p.x, p.z);
                su.push_back(uv);
                float k = 0.65f * (1.f - uv.y) * (1.f - uv.y);  // к внешнему краю — в чёрный
                sc.push_back(Color(k, k, k, 1.f));
            }
        };
        quad(-ext, h, w + ext, h + ext, true, true);        // юг
        quad(-ext, -ext, w + ext, 0, true, false);          // север
        quad(-ext, 0, 0, h, false, false);                  // запад
        quad(w, 0, w + ext, h, false, true);                // восток
        Array sa;
        sa.resize(Mesh::ARRAY_MAX);
        sa[Mesh::ARRAY_VERTEX] = sv;
        sa[Mesh::ARRAY_NORMAL] = sn;
        sa[Mesh::ARRAY_TEX_UV] = su;
        sa[Mesh::ARRAY_COLOR] = sc;
        Ref<ArrayMesh> smesh;
        smesh.instantiate();
        smesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, sa);
        Ref<StandardMaterial3D> smat;
        smat.instantiate();
        smat->set_texture(BaseMaterial3D::TEXTURE_ALBEDO, side);
        smat->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
        smat->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
        smat->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
        smesh->surface_set_material(0, smat);
        MeshInstance3D* sm = memnew(MeshInstance3D);
        sm->set_name("Sides");
        sm->set_mesh(smesh);
        root->add_child(sm);
    }
    return root;
}

void PWModels::_bind_methods() {
    ClassDB::bind_method(D_METHOD("load", "data_dir"), &PWModels::load);
    ClassDB::bind_method(D_METHOD("has", "instance"), &PWModels::has);
    ClassDB::bind_method(D_METHOD("instantiate", "instance"), &PWModels::instantiate);
    ClassDB::bind_method(D_METHOD("build_ground", "map"), &PWModels::build_ground);
    ClassDB::bind_method(D_METHOD("texture", "rel_path"), &PWModels::texture);
    ClassDB::bind_method(D_METHOD("movie_info", "player"), &PWModels::movie_info);
    ClassDB::bind_method(D_METHOD("movie_frame", "player", "tick"), &PWModels::movie_frame);
    ClassDB::bind_method(D_METHOD("movie_players"), &PWModels::movie_players);
    ClassDB::bind_method(D_METHOD("effect_node", "name"), &PWModels::effect_node);
    ClassDB::bind_method(D_METHOD("ani_movie_info", "ani", "movie"), &PWModels::ani_movie_info);
    ClassDB::bind_method(D_METHOD("ani_movie_frame", "ani", "movie", "tick"), &PWModels::ani_movie_frame);
    ClassDB::bind_method(D_METHOD("add_ani", "name", "rel_path"), &PWModels::add_ani);
    ClassDB::bind_method(D_METHOD("ui_layout", "name"), &PWModels::ui_layout);
    ClassDB::bind_method(D_METHOD("bitmap_font", "name"), &PWModels::bitmap_font);
}

}  // namespace godot
