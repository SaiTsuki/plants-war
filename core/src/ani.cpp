#include "pw/ani.hpp"

#include <pugixml.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace pw {

namespace {

// Читатель элементов .wa2; любой выход за конец буфера — ошибка формата.
struct Reader {
    const std::vector<char>& b;
    size_t p = 0;
    bool ok = true;

    bool need(size_t n) {
        if (p + n > b.size()) ok = false;
        return ok;
    }
    int i32() {
        if (!need(4)) return 0;
        int v;
        std::memcpy(&v, b.data() + p, 4);
        p += 4;
        return v;
    }
    float f32() {
        int v = i32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    std::string str() {
        int n = i32();
        if (n < 0 || !need(size_t(n))) return {};
        std::string s(b.data() + p, size_t(n));
        p += size_t(n);
        return s;
    }
    // Заголовок элемента: метка и размер; возвращает позицию конца элемента.
    size_t element() {
        if (!need(5)) return p;
        size_t start = p;
        p += 1;
        int sz = i32();
        if (sz < 5 || start + size_t(sz) > b.size()) ok = false;
        return start + size_t(std::max(sz, 5));
    }
};

V2 v2(Reader& r) {
    V2 v;
    v.x = r.f32();
    v.y = r.f32();
    return v;
}

std::string join(const std::string& dir, const std::string& file) {
    std::string d = dir;
    while (!d.empty() && d.front() == '/') d.erase(d.begin());
    if (!d.empty() && d.back() != '/') d += '/';
    return d + file;
}

}  // namespace

const AniMovie* Ani::movie(const std::string& name) const {
    if (name.size() > 1 && name[0] == '#') {
        size_t i = std::stoul(name.substr(1));
        return i < movies.size() ? &movies[i] : nullptr;
    }
    for (auto& m : movies)
        if (m.name == name) return &m;
    return nullptr;
}

bool load_wa2(const std::string& path, Ani& out, std::string& err) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        err = path + ": не открывается";
        return false;
    }
    std::vector<char> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (buf.size() < 7 || std::memcmp(buf.data(), "WA2", 3) != 0) {
        err = path + ": нет заголовка WA2";
        return false;
    }
    Reader r{buf};
    r.p = 3;
    int ntex = r.i32();
    for (int i = 0; i < ntex && r.ok; ++i) {
        size_t end = r.element();
        r.str();  // имя текстуры
        out.textures.push_back(r.str());
        r.p = end;
    }
    int nmov = r.i32();
    for (int i = 0; i < nmov && r.ok; ++i) {
        size_t end = r.element();
        AniMovie m;
        m.name = r.str();
        m.fps = r.i32();
        m.frames = r.i32();
        m.width = r.i32();
        m.height = r.i32();
        int nl = r.i32();
        for (int l = 0; l < nl && r.ok; ++l) {
            size_t lend = r.element();
            AniLayer layer;
            layer.name = r.str();
            r.i32();
            int ns = r.i32();
            for (int s = 0; s < ns && r.ok; ++s) {
                size_t send = r.element();
                AniSeq q;
                q.pos0 = v2(r);
                q.pos1 = v2(r);
                q.scale0 = v2(r);
                q.scale1 = v2(r);
                q.rot0 = r.f32();
                q.rot1 = r.f32();
                q.alpha0 = r.f32();
                q.alpha1 = r.f32();
                // Ani::SetDataSequence: кадры удваиваются; последовательность в один кадр — сразу конечные значения.
                int a = r.i32(), e = r.i32();
                q.start = a * 2;
                q.end = e * 2 + 1;
                if (q.end - q.start < 2) {
                    q.pos0 = q.pos1;
                    q.scale0 = q.scale1;
                    q.rot0 = q.rot1;
                    q.alpha0 = q.alpha1;
                }
                q.tex = r.i32();
                if (q.tex < 0 || q.tex >= int(out.textures.size())) q.tex = 0;
                layer.seqs.push_back(q);
                r.p = send;
            }
            m.layers.push_back(std::move(layer));
            r.p = lend;
        }
        out.movies.push_back(std::move(m));
        r.p = end;
    }
    if (!r.ok || r.p != buf.size()) {
        err = path + ": повреждён (позиция " + std::to_string(r.p) + ")";
        return false;
    }
    return true;
}

void sample_movie(const AniMovie& m, int tick, std::vector<MovieSprite>& out) {
    // Movie::DrawMovie: кадр за концом ролика — последний.
    if (tick >= m.length()) tick = m.length() - 1;
    for (int l = int(m.layers.size()) - 1; l >= 0; --l) {
        for (auto& q : m.layers[size_t(l)].seqs) {
            if (tick < q.start || tick > q.end) continue;
            float t = float(tick - q.start) / float(q.end - q.start);
            MovieSprite s;
            s.tex = q.tex;
            s.x = q.pos0.x + (q.pos1.x - q.pos0.x) * t;
            s.y = q.pos0.y + (q.pos1.y - q.pos0.y) * t;
            s.sx = q.scale0.x + (q.scale1.x - q.scale0.x) * t;
            s.sy = q.scale0.y + (q.scale1.y - q.scale0.y) * t;
            s.rot = q.rot0 + (q.rot1 - q.rot0) * t;
            s.alpha = q.alpha0 + (q.alpha1 - q.alpha0) * t;
            out.push_back(s);
            break;
        }
    }
}

bool AniLibrary::load(const std::string& root) {
    root_ = root;
    namespace fs = std::filesystem;
    std::vector<std::string> lists;
    for (auto& e : fs::directory_iterator(root)) {
        std::string n = e.path().filename().string();
        if (n.size() > 17 && n.ends_with("_resourcelist.xml")) lists.push_back(e.path().string());
    }
    if (lists.empty()) {
        error_ = root + ": нет *_resourcelist.xml";
        return false;
    }
    std::sort(lists.begin(), lists.end());
    for (auto& path : lists) {
        pugi::xml_document doc;
        if (!doc.load_file(path.c_str())) continue;
        auto rl = doc.child("resource_list");
        for (auto a : rl.child("ani_list").children("ani"))
            ani_files_[a.attribute("name").as_string()] = {a.attribute("path").as_string(), a.attribute("src").as_string()};
        for (auto p : rl.child("movieplayer_list").children("movieplayer")) {
            MoviePlayerDef d;
            d.name = p.attribute("name").as_string();
            d.repeat = std::string(p.attribute("repeat").as_string()) == "true";
            d.billboard = std::string(p.attribute("billboard").as_string()) == "true";
            for (auto m : p.children("movie")) {
                MoviePlayerDef::Part part;
                part.ani = m.attribute("ani").as_string();
                part.movie = m.attribute("movie_name").as_string();
                std::istringstream ss(m.attribute("pos").as_string());
                ss >> part.x >> part.y;
                d.parts.push_back(part);
            }
            players_[d.name] = std::move(d);
        }
        for (auto u : rl.child("ui_list").children("ui")) {
            UiDef d;
            d.name = u.attribute("name").as_string();
            d.ani = u.attribute("ani").as_string();
            d.font = u.attribute("font").as_string();
            d.file = join(u.attribute("path").as_string(), u.attribute("src").as_string());
            d.multi = std::string(u.attribute("multi").as_string()) == "true";
            uis_[d.name] = std::move(d);
        }
        for (auto f : rl.child("font_list").children("font"))
            font_files_[f.attribute("name").as_string()] = {join(f.attribute("path").as_string(), f.attribute("data").as_string()),
                                                            join(f.attribute("path").as_string(), f.attribute("src").as_string())};
        for (auto e : rl.child("effect_list").children("effect")) {
            EffectNodeDef d;
            d.name = e.attribute("name").as_string();
            d.type = e.attribute("type").as_string();
            d.active_time = e.attribute("active_time").as_int();
            d.create_time = e.attribute("create_time").as_int();
            d.radius = e.attribute("radius").as_float();
            d.speed = e.attribute("speed").as_float();
            if (e.attribute("src")) d.texture = join(e.attribute("path").as_string(), e.attribute("src").as_string());
            d.resource = e.attribute("resource_name").as_string();
            effects_[d.name] = std::move(d);
        }
    }
    return true;
}

void AniLibrary::add_ani(const std::string& name, const std::string& dir, const std::string& file) {
    ani_files_.try_emplace(name, dir, file);
}

std::shared_ptr<const Ani> AniLibrary::ani(const std::string& name) {
    if (auto it = anis_.find(name); it != anis_.end()) return it->second;
    auto f = ani_files_.find(name);
    if (f == ani_files_.end()) return nullptr;
    auto a = std::make_shared<Ani>();
    a->dir = join(f->second.first, "");
    if (!load_wa2(root_ + "/" + join(f->second.first, f->second.second), *a, error_)) a.reset();
    anis_[name] = a;
    return a;
}

const MoviePlayerDef* AniLibrary::player(const std::string& name) const {
    auto it = players_.find(name);
    return it == players_.end() ? nullptr : &it->second;
}

const EffectNodeDef* AniLibrary::effect(const std::string& name) const {
    auto it = effects_.find(name);
    return it == effects_.end() ? nullptr : &it->second;
}

int AniLibrary::player_length(const std::string& name) {
    const MoviePlayerDef* d = player(name);
    if (!d) return 0;
    int len = 0;
    for (auto& p : d->parts)
        if (auto a = ani(p.ani))
            if (auto* m = a->movie(p.movie)) len = std::max(len, m->length());
    return len;
}

bool load_ui(const std::string& path, UiLayout& out, std::string& err) {
    pugi::xml_document doc;
    if (auto r = doc.load_file(path.c_str()); !r) {
        err = path + ": " + r.description();
        return false;
    }
    auto ui = doc.child("ui");
    auto pos = [](pugi::xml_node n, UiItem& it) {
        std::istringstream ss(n.attribute("pos").as_string());
        ss >> it.x >> it.y;
        it.name = n.attribute("name").as_string();
        it.depth = n.attribute("depth").as_int();
        it.enable = std::string(n.attribute("enable").as_string("true")) != "false";
    };
    for (auto b : ui.child("buttonlist").children("button")) {
        UiItem it;
        it.kind = UiItem::Button;
        pos(b, it);
        std::istringstream ss(b.attribute("area").as_string());
        ss >> it.area[0] >> it.area[1] >> it.area[2] >> it.area[3];
        it.sound = b.attribute("sound").as_string();
        it.idle = b.child("idle").attribute("movie").as_string();
        it.idle_repeat = std::string(b.child("idle").attribute("repeat").as_string()) == "true";
        it.selected = b.child("selected").attribute("movie").as_string();
        it.selected_repeat = std::string(b.child("selected").attribute("repeat").as_string()) == "true";
        out.items.push_back(std::move(it));
    }
    for (auto m : ui.child("imagelist").children("image")) {
        UiItem it;
        it.kind = UiItem::Image;
        pos(m, it);
        it.movie = m.attribute("movie").as_string();
        it.repeat = std::string(m.attribute("repeat").as_string()) == "true";
        out.items.push_back(std::move(it));
    }
    for (auto t : ui.child("textboxlist").children("textbox")) {
        UiItem it;
        it.kind = UiItem::Text;
        pos(t, it);
        it.system_font = std::string(t.attribute("system_font").as_string("true")) != "false";
        it.bold = std::string(t.attribute("bold").as_string()) == "true";
        it.multiline = std::string(t.attribute("multiline").as_string()) == "true";
        it.size = t.attribute("size").as_int(10);
        it.width = t.attribute("width").as_int();
        std::istringstream ss(t.attribute("color").as_string("1 1 1 1"));
        ss >> it.color[0] >> it.color[1] >> it.color[2] >> it.color[3];
        it.align = t.attribute("align").as_string("left");
        it.valign = t.attribute("valign").as_string("top");
        it.text = t.attribute("default").as_string();
        out.items.push_back(std::move(it));
    }
    std::stable_sort(out.items.begin(), out.items.end(), [](const UiItem& a, const UiItem& b) { return a.depth > b.depth; });
    return true;
}

bool load_bitmap_font(const std::string& dat_path, BitmapFont& out, std::string& err) {
    std::ifstream f(dat_path);
    if (!f) {
        err = dat_path + ": не открывается";
        return false;
    }
    std::string line;
    std::getline(f, line);
    out.height = std::atoi(line.c_str());
    std::getline(f, line);
    out.spacing = std::atoi(line.c_str());
    int y = 1;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        int w, x = 1;
        bool any = false;
        while (ss >> w) {
            out.glyphs.push_back({x, y, w, out.height});
            x += w + 1;
            any = true;
        }
        if (any) y += out.height + 1;
    }
    if (out.height <= 0 || out.glyphs.empty()) {
        err = dat_path + ": пустой шрифт";
        return false;
    }
    return true;
}

const UiDef* AniLibrary::ui(const std::string& name) const {
    auto it = uis_.find(name);
    return it == uis_.end() ? nullptr : &it->second;
}

std::shared_ptr<const UiLayout> AniLibrary::ui_layout(const std::string& name) {
    if (auto it = layouts_.find(name); it != layouts_.end()) return it->second;
    const UiDef* d = ui(name);
    if (!d) return nullptr;
    auto l = std::make_shared<UiLayout>();
    if (!load_ui(root_ + "/" + d->file, *l, error_)) l.reset();
    layouts_[name] = l;
    return l;
}

std::shared_ptr<const BitmapFont> AniLibrary::font(const std::string& name) {
    if (auto it = fonts_.find(name); it != fonts_.end()) return it->second;
    auto f = font_files_.find(name);
    if (f == font_files_.end()) return nullptr;
    auto b = std::make_shared<BitmapFont>();
    b->texture = f->second.second;
    if (!load_bitmap_font(root_ + "/" + f->second.first, *b, error_)) b.reset();
    fonts_[name] = b;
    return b;
}

}  // namespace pw
