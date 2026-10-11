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

}  // namespace pw
