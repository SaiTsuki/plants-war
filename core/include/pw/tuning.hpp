// Экономика порта (свободные параметры): оригинал — мобильная «дрочильня» с ценами под покупку листьев за деньги.
// Все множители в одном месте. PW_NO_TUNING=1 возвращает цены и награды оригинала (для сравнения в pw_tests economy).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace pw::tune {

inline bool& flag() {
    static bool v = std::getenv("PW_NO_TUNING") == nullptr;
    return v;
}
inline bool on() { return flag(); }
inline void set(bool enabled) { flag() = enabled; }  // тесты: данные оригинала рядом с данными порта

inline float gold_price() { return on() ? 0.4f : 1.f; }   // цены в золоте: юниты, герои, предметы, PLANT POINTS
inline float leaf_price() { return on() ? 0.5f : 1.f; }   // цены в листьях: герои, юниты, ячейки, очки, предметы
inline float leaf_base() { return on() ? 30.f : 80.f; }   // биржа: золото за лист при нулевом давлении
inline float leaf_scale() { return on() ? 600.f : 400.f; }  // биржа: давление, при котором цена вырастает в e раз
// Продажа листьев за золото (вкладка GOLD) ужата вместе с курсом биржи, иначе купить-продать даёт золото из воздуха.
inline float sell_gold() { return on() ? 30.f / 80.f : 1.f; }
// Повторное прохождение даёт всю таблицу награды (листья и очки тоже) без скидки по сложности.
inline bool full_repeat() { return on(); }

// Цели миссий порта на этапах с номером от 20 (PW_NO_OBJECTIVES=1 — везде «снести святилище», как в оригинале).
inline bool objectives() {
    static const bool v = std::getenv("PW_NO_OBJECTIVES") == nullptr;
    return on() && v;
}
// Большие карты порта (core/src/mapgen.cpp) на тех же этапах (PW_NO_BIGMAPS=1 — карты оригинала).
inline bool big_maps() {
    static const bool v = std::getenv("PW_NO_BIGMAPS") == nullptr;
    return on() && v;
}
// Роли зверей (свободный параметр порта): те же существа, но с повадками — фланг, кайт, ярость, стая, охота на героя.
// PW_NO_ROLES=1 — звери как в оригинале (идут на святилище и бьют ближайшего).
inline bool roles() {
    static const bool v = std::getenv("PW_NO_ROLES") == nullptr;
    return on() && v;
}
inline int first_objective_stage() { return 20; }  // этапы 1..19 не трогаем: рекорды и звёзды в сейве считались по сносу базы

inline int scale(bool leaf, int cost) {
    if (cost <= 0) return cost;
    return std::max(1, int(std::lround(float(cost) * (leaf ? leaf_price() : gold_price()))));
}

}  // namespace pw::tune
