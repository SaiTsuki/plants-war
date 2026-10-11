// Сетка проходимости и A*.
// Как в оригинале (GameMap): "детальная" сетка вдвое мельче тайловой, клетка = 16 px.
// Непроходимость задают объекты карты (деревья, камни, башни, святилища) своим размером в тайлах.
// Поверх — занятость клеток юнитами (Unit::SetDetailMap/ReleaseDetailMap): каждый подвижный юнит держит
// область (тайлы·2)² детальных клеток; дальний путь её не видит, ближний (окно 16×16) — обходит.
#pragma once

#include <utility>
#include <vector>

namespace pw {

class Grid {
public:
    static constexpr int kCell = 16;  // px

    void init(int tiles_w, int tiles_h, int tile_px);
    void block_tiles(int tx, int ty, int w, int h, bool blocked = true);

    int w() const { return w_; }
    int h() const { return h_; }
    bool blocked(int cx, int cy) const;
    std::pair<int, int> cell_of(float x, float y) const;
    std::pair<float, float> center_of(int cx, int cy) const;
    // Ближайшая свободная клетка к (cx, cy) по спирали.
    std::pair<int, int> nearest_free(int cx, int cy) const;
    // Путь в клетках от a до b (включая b); пустой, если недостижимо. 8 направлений, без срезания углов.
    std::vector<std::pair<int, int>> find_path(std::pair<int, int> a, std::pair<int, int> b) const;
    // Прямая видимость по клеткам (для сглаживания пути).
    bool line_free(float x0, float y0, float x1, float y1) const;

    // --- Занятость юнитами. Область w×h клеток с левым верхним углом (cx, cy); owner — id юнита. ---
    // GameMap::CheckClashArea: область в карте, без препятствий и без чужих юнитов.
    bool area_free(int cx, int cy, int w, int h, int owner) const;
    void occupy(int cx, int cy, int w, int h, int owner);   // SetDetailArea(.., 1)
    void release(int cx, int cy, int w, int h, int owner);  // SetDetailArea(.., 0) — только свои клетки
    int occupant(int cx, int cy) const;
    // Ближний путь (MoveableUnit::MakeDetailPath, AStar::InitPath/MakePath): A* для области w×h в окне
    // (2·half)² клеток вокруг старта, не больше max_iter раскрытых узлов. Цель вне окна или недостижима —
    // путь к раскрытому узлу, ближайшему к цели. Без старта, пустой — шагать некуда.
    std::vector<std::pair<int, int>> local_path(std::pair<int, int> a, std::pair<int, int> b, int w, int h,
                                                int owner, int half, int max_iter) const;

private:
    int w_ = 0, h_ = 0, per_tile_ = 2;
    std::vector<unsigned char> cells_;
    std::vector<int> occ_;  // id юнита в клетке, 0 — свободна
};

}  // namespace pw
