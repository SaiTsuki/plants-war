// Бот-герой: играет за героя через те же приказы, что и игрок (order_move / order_attack, скиллы).
// Нужен для прогона стадий без ручной игры (pw_tests) и как автобой в сцене. Не из оригинала.
#pragma once

#include "pw/world.hpp"

namespace pw {

class HeroBot {
public:
    // Вызывать каждый кадр после World::step; решения принимаются раз в kThink секунд.
    void update(World& w, float dt);

private:
    void learn(World& w);                          // потратить очки навыка
    bool cast(World& w, const Unit& h, float hp);  // применить скилл, если есть смысл
    static constexpr float kThink = 0.25f;
    float think_t_ = 0;
    bool retreating_ = false;
};

}  // namespace pw
