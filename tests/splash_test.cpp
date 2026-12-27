#include <cmath>
#include <cstdio>
#include <cstdlib>
#include "app/splash.hpp"

#define CHECK(x) do { if (!(x)) { std::printf("failed: %s (line %d)\n", #x, __LINE__); return EXIT_FAILURE; } } while (0)

int main() {
    using namespace chicago;
    // keyframes of the "main" animation in splash.tscn
    CHECK(kCards[0].alpha(0.5f) == 0.0f && kCards[0].alpha(1.0f) == 1.0f);
    CHECK(kCards[0].alpha(2.5f) == 1.0f && kCards[0].alpha(3.0f) == 0.0f);
    CHECK(kCards[1].alpha(4.0f) == 0.0f && kCards[1].alpha(4.5f) == 1.0f);
    CHECK(kCards[1].alpha(6.0f) == 1.0f && kCards[1].alpha(6.5f) == 0.0f);

    CHECK(kCards[2].alpha(7.5f) == 1.0f && kCards[2].alpha(9.5f) == 0.0f && kCards[2].end() < kAnimationLength);

    CHECK(reveal_circle(0.0f) == 0.0f && std::fabs(reveal_circle(0.6f) - 1.05f) < 1e-4f);

    constexpr float dt = 1.0f / 60.0f;
    Splash splash;
    int loading_frames = 0;
    while (splash.phase() != Splash::Phase::Cards) {
        splash.skip();  // ignored until loading has finished
        CHECK(splash.phase() != Splash::Phase::Cut);
        splash.update(dt);
        loading_frames += splash.phase() == Splash::Phase::Loading;
    }
    CHECK(splash.progress() == 1.0f && loading_frames >= kLoadSteps);
    while (splash.total() <= kSkipDelay) splash.update(dt);
    splash.skip();
    CHECK(splash.phase() == Splash::Phase::Cut && splash.circle() == 0.0f);
    for (int i = 0; i < 200; ++i) splash.update(dt);
    CHECK(splash.phase() == Splash::Phase::Done);
    return EXIT_SUCCESS;
}
