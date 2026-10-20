// Генератор больших карт порта (свободный параметр: карты оригинала — арены 25–40 тайлов с одной задачей).
// Карта задаётся строкой "gen:<layout>:<WxH>:<seed>:<biome>:<towers>", MapData собирается в памяти,
// поэтому файлов в сборке нет, а один seed всегда даёт ту же карту.
#pragma once

#include <string>

#include "pw/data.hpp"

namespace pw {

struct GenSpec {
    std::string layout = "triple";  // triple | river | ring | fork
    int w = 72, h = 52;
    unsigned seed = 1;
    int biome = 0;   // 0 лес (tile.png), 1 зима (tile2.png), 2 пустыня (tile3.png)
    int towers = 2;  // башни зверей на подходах к святилищу
};

bool parse_gen_spec(const std::string& name, GenSpec& out);  // false — это не "gen:..."
std::string gen_name(const GenSpec& s);
// Генерация с проверкой проходимости; при неудаче seed сдвигается (до 40 раз). false — не вышло.
bool generate_map(const GenSpec& spec, MapData& out);

}  // namespace pw
