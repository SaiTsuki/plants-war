#include "pw/grid.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace pw {

void Grid::init(int tiles_w, int tiles_h, int tile_px) {
    per_tile_ = std::max(1, tile_px / kCell);
    w_ = tiles_w * per_tile_;
    h_ = tiles_h * per_tile_;
    cells_.assign(w_ * h_, 0);
}

void Grid::block_tiles(int tx, int ty, int w, int h, bool blocked) {
    for (int y = ty * per_tile_; y < (ty + h) * per_tile_; ++y)
        for (int x = tx * per_tile_; x < (tx + w) * per_tile_; ++x)
            if (x >= 0 && y >= 0 && x < w_ && y < h_) cells_[y * w_ + x] = blocked;
}

bool Grid::blocked(int cx, int cy) const {
    if (cx < 0 || cy < 0 || cx >= w_ || cy >= h_) return true;
    return cells_[cy * w_ + cx] != 0;
}

std::pair<int, int> Grid::cell_of(float x, float y) const {
    return {std::clamp(int(std::floor(x / kCell)), 0, w_ - 1), std::clamp(int(std::floor(y / kCell)), 0, h_ - 1)};
}

std::pair<float, float> Grid::center_of(int cx, int cy) const {
    return {(cx + 0.5f) * kCell, (cy + 0.5f) * kCell};
}

std::pair<int, int> Grid::nearest_free(int cx, int cy) const {
    if (!blocked(cx, cy)) return {cx, cy};
    for (int r = 1; r < std::max(w_, h_); ++r)
        for (int dy = -r; dy <= r; ++dy)
            for (int dx = -r; dx <= r; ++dx)
                if ((std::abs(dx) == r || std::abs(dy) == r) && !blocked(cx + dx, cy + dy))
                    return {cx + dx, cy + dy};
    return {cx, cy};
}

std::vector<std::pair<int, int>> Grid::find_path(std::pair<int, int> a, std::pair<int, int> b) const {
    std::vector<std::pair<int, int>> out;
    a = nearest_free(a.first, a.second);
    b = nearest_free(b.first, b.second);
    if (a == b) return {b};
    const int n = w_ * h_;
    std::vector<float> g(n, 1e30f);
    std::vector<int> from(n, -1);
    std::vector<unsigned char> closed(n, 0);
    using Node = std::pair<float, int>;
    std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
    auto H = [&](int x, int y) {
        int dx = std::abs(x - b.first), dy = std::abs(y - b.second);
        return float(std::max(dx, dy)) + 0.4142f * float(std::min(dx, dy));
    };
    int s = a.second * w_ + a.first, t = b.second * w_ + b.first;
    g[s] = 0;
    open.push({H(a.first, a.second), s});
    static const int DX[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const int DY[8] = {0, 0, 1, -1, 1, -1, 1, -1};
    while (!open.empty()) {
        int cur = open.top().second;
        open.pop();
        if (closed[cur]) continue;
        closed[cur] = 1;
        if (cur == t) break;
        int cx = cur % w_, cy = cur / w_;
        for (int k = 0; k < 8; ++k) {
            int nx = cx + DX[k], ny = cy + DY[k];
            if (blocked(nx, ny)) continue;
            if (k >= 4 && (blocked(cx + DX[k], cy) || blocked(cx, cy + DY[k]))) continue;
            int ni = ny * w_ + nx;
            float ng = g[cur] + (k >= 4 ? 1.4142f : 1.f);
            if (ng < g[ni]) {
                g[ni] = ng;
                from[ni] = cur;
                open.push({ng + H(nx, ny), ni});
            }
        }
    }
    if (from[t] < 0) return out;
    for (int c = t; c != s; c = from[c]) out.push_back({c % w_, c / w_});
    std::reverse(out.begin(), out.end());
    return out;
}

bool Grid::line_free(float x0, float y0, float x1, float y1) const {
    float dx = x1 - x0, dy = y1 - y0;
    int steps = int(std::ceil(std::max(std::abs(dx), std::abs(dy)) / (kCell * 0.5f)));
    for (int i = 0; i <= steps; ++i) {
        float t = steps ? float(i) / steps : 0.f;
        auto [cx, cy] = cell_of(x0 + dx * t, y0 + dy * t);
        if (blocked(cx, cy)) return false;
    }
    return true;
}

}  // namespace pw
