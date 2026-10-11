// 2D-анимации оригинала (.wa2) и списки ресурсов *_resourcelist.xml.
// Формат — Ani::InitAni / SetDataTexture / SetDataMovie / SetDataLayer / SetDataSequence:
//   "WA2", int32 число текстур, текстуры, int32 число роликов, ролики.
//   Каждый элемент — байт-метка, int32 размер элемента вместе с этими 5 байтами, тело.
//   Текстура: строка имя, строка файл (строка = int32 длина + байты без нуля).
//   Ролик: строка имя, int32 fps (30), int32 кадров, int32 ширина и высота холста (480×320), int32 число слоёв.
//   Слой: строка имя, int32 (не используется), int32 число последовательностей.
//   Последовательность: позиция, масштаб (по паре VECTOR2 начало/конец), поворот (°) и прозрачность
//   (по паре float), int32 первый и последний кадр, int32 номер текстуры.
// Координаты ролика — экранные: X вправо, Y вниз; текстура — квадрат её размера с центром в точке.
#pragma once

#include "pw/model.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace pw {

// MoviePlayer::Update: кадр ролика — 17 мс; кадры файла удвоены (Movie+4 = кадров·2).
constexpr int kMovieTickMs = 17;

struct AniSeq {
    V2 pos0, pos1, scale0{1, 1}, scale1{1, 1};
    float rot0 = 0, rot1 = 0, alpha0 = 1, alpha1 = 1;
    int start = 0, end = 0;  // в тиках ролика: кадр·2 .. кадр·2 + 1
    int tex = 0;
};

struct AniLayer {
    std::string name;
    std::vector<AniSeq> seqs;
};

struct AniMovie {
    std::string name;
    int fps = 30, frames = 0, width = 0, height = 0;
    std::vector<AniLayer> layers;
    int length() const { return frames * 2; }  // Movie::GetTime, тики
};

struct Ani {
    std::string dir;                    // каталог от data/, например "Image/Effect/"
    std::vector<std::string> textures;  // файлы относительно dir
    std::vector<AniMovie> movies;
    const AniMovie* movie(const std::string& name) const;
};

bool load_wa2(const std::string& path, Ani& out, std::string& err);

// Спрайт кадра: текстура, центр, масштаб, поворот (° по часовой — экранные оси), прозрачность.
struct MovieSprite {
    int tex = 0;
    float x = 0, y = 0, sx = 1, sy = 1, rot = 0, alpha = 1;
};

// Movie::DrawMovie: слои рисуются с последнего к первому (первый — сверху), в слое — первая
// последовательность, в которую попадает тик (Sequence::CheckSequence), значения — линейно (DrawSequence).
void sample_movie(const AniMovie& m, int tick, std::vector<MovieSprite>& out);

// <movieplayer>: набор роликов со смещениями; repeat — по кругу, billboard — лицом к камере,
// иначе ролик лежит в плоскости XY мира (на земле).
struct MoviePlayerDef {
    struct Part {
        std::string ani, movie;
        int x = 0, y = 0;
    };
    std::string name;
    bool repeat = false, billboard = false;
    std::vector<Part> parts;
};

// <effect> из effect_list ресурсов: trail / cross_trail / point_particle / beam / after_image.
struct EffectNodeDef {
    std::string name, type;
    int active_time = 0, create_time = 0;
    float radius = 0, speed = 0;
    std::string texture;   // beam, trail: файл от data/
    std::string resource;  // after_image, point_particle: movieplayer
};

class AniLibrary {
public:
    // Читает все data/*_resourcelist.xml (ani_list, movieplayer_list, effect_list).
    bool load(const std::string& root);
    const std::string& error() const { return error_; }

    std::shared_ptr<const Ani> ani(const std::string& name);  // загружается при первом обращении
    const MoviePlayerDef* player(const std::string& name) const;
    const EffectNodeDef* effect(const std::string& name) const;
    const std::map<std::string, MoviePlayerDef>& players() const { return players_; }
    const std::map<std::string, std::pair<std::string, std::string>>& ani_files() const { return ani_files_; }

    // MoviePlayer: длина — самый длинный ролик (AddMovie), тики.
    int player_length(const std::string& name);

private:
    std::string root_, error_;
    std::map<std::string, std::pair<std::string, std::string>> ani_files_;  // имя -> (каталог, файл)
    std::map<std::string, std::shared_ptr<const Ani>> anis_;
    std::map<std::string, MoviePlayerDef> players_;
    std::map<std::string, EffectNodeDef> effects_;
};

}  // namespace pw
