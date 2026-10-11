// Консольные проверки ядра: загрузка данных, ресурсы, прогон боя без графики.
//   ./build/pw_tests [data_dir] [stage] [seconds]
#include "pw/data.hpp"
#include "pw/model.hpp"
#include "pw/world.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>

static int fails = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                \
        }                                                           \
    } while (0)

int main(int argc, char** argv) {
    std::string root = argc > 1 ? argv[1] : "data";
    std::string stage = argc > 2 ? argv[2] : "stage_001";
    float seconds = argc > 3 ? std::atof(argv[3]) : 180.f;

    pw::GameData data;
    if (!data.load(root)) {
        std::printf("FAIL load: %s\n", data.error().c_str());
        return 1;
    }
    CHECK(data.unit("leafy") && data.unit("leafy")->hp == 200);
    CHECK(data.unit("babybear") && data.unit("babybear")->type == "enemy");
    CHECK(data.tower("enemy_tower") && data.tower("enemy_tower")->range == 165);
    CHECK(data.object("player_holy") && data.object("player_holy")->w == 3);
    CHECK(data.text("unit_name_1") == "Leafy");

    pw::ResourceLibrary res;
    CHECK(res.load(root));
    CHECK(res.has("leafy") && res.has("enemy_tower_head") && res.has("tree1"));
    if (auto* d = res.instance("leafy")) {
        auto m = res.model(d->model_path);
        CHECK(m->parts.size() == 10);
        CHECK(m->find("head") >= 0 && m->parts[m->find("head")].parent == m->find("body"));
        auto mats = res.materials(d->material_path);
        CHECK(!mats->empty() && !mats->front().texture.empty());
    }
    CHECK(res.animation_length("leafy", "run") > 0.5f && res.animation_length("leafy", "run") < 0.6f);

    pw::World world(data, res);
    pw::StageSetup setup;
    setup.stage = stage;
    if (!world.start(setup)) {
        std::printf("FAIL start: %s\n", world.error().c_str());
        return 1;
    }
    CHECK(world.hero_id() >= 0);
    std::printf("stage %s map %s %dx%d, units %zu\n", stage.c_str(), world.stage().map.c_str(), world.map().w,
                world.map().h, world.units().size());

    int deaths = 0, hits = 0, waves = 0, shots = 0;
    float dt = 1.f / 30.f;
    for (int i = 0; i < int(seconds / dt) && world.result() == 0; ++i) {
        world.step(dt);
        for (auto& e : world.take_events()) {
            if (e.type == pw::Event::Death) ++deaths;
            if (e.type == pw::Event::Hit) ++hits;
            if (e.type == pw::Event::Shot) ++shots;
            if (e.type == pw::Event::Wave || e.type == pw::Event::BigWave) ++waves;
        }
        if (i % int(30 / dt) == 0) {
            int npc = 0, enemy = 0;
            for (auto& u : world.units()) {
                if (u.state == pw::State::Dead) continue;
                if (u.kind == pw::Kind::Npc) ++npc;
                if (u.kind == pw::Kind::Enemy) ++enemy;
            }
            const pw::Unit* h = world.unit(world.hero_id());
            std::printf("t=%5.1f npc=%d enemy=%d hero hp=%d lvl=%d at (%.0f,%.0f)\n", world.time(), npc, enemy,
                        h ? h->hp : -1, h ? h->level : 0, h ? h->x : 0, h ? h->y : 0);
        }
    }
    std::printf("waves=%d shots=%d hits=%d deaths=%d kills=%d result=%d t=%.1f\n", waves, shots, hits, deaths,
                world.kills(), world.result(), world.time());
    CHECK(waves > 0 && hits > 0 && deaths > 0);

    std::printf(fails ? "FAILED %d\n" : "OK\n", fails);
    return fails ? 1 : 0;
}
