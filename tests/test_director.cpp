// SPDX-License-Identifier: GPL-3.0-or-later
// test-links:
// test-includes: apps/d2d
#include "autopilot/director.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <exception>

int main() try {
    using d2d::client::Director;
    using Shot = Director::Shot;
    Director camera;
    const auto crowd = [&] {
        camera.begin(2);
        camera.hero(1, { 4, -4 }, false, true, false, false);
        camera.finish();
    };
    crowd();
    assert(camera.shot() == Shot::lead && camera.frame(1).x == 0);
    camera.enabled = true;
    crowd();
    assert(camera.shot() == Shot::action && camera.frame(0).x == 0);
    assert(camera.frame(0.5f).x > 0 && camera.frame(0.5f).x < camera.frame(1).x);
    for (int i = 0; i < 74; ++i) crowd();
    assert(std::hypot(camera.frame(1).x, camera.frame(1).y) <= 1.201f);
    crowd();
    assert(camera.shot() == Shot::lead);
    crowd();
    assert(camera.shot() == Shot::lead);
    camera.begin(2);
    camera.hero(2, { 1, 0 }, true, false, false, false);
    camera.finish();
    assert(camera.shot() == Shot::danger);
    camera.begin(2);
    camera.hero(1, { 0, 1 }, false, false, true, false);
    camera.boss({ 3, 1 });
    camera.finish();
    assert(camera.shot() == Shot::rescue);
    camera.begin(3);
    camera.boss({ 9, 1 });
    camera.finish();
    assert(camera.frame(1).x == 0 && camera.shot() == Shot::lead);
    camera.begin(3);
    camera.boss({ 2, 0 });
    camera.finish();
    assert(camera.shot() == Shot::boss && camera.frame(1).x > 0);
    camera.reset();
    assert(camera.enabled && camera.frame(1).x == 0);
    camera.begin(3);
    camera.hero(2, { -1, 1 }, false, false, false, true);
    camera.finish();
    assert(camera.shot() == Shot::find);
    camera.begin(3);
    camera.hero(2, { -2, 1 }, false, false, false, false);
    camera.finish();
    assert(camera.shot() == Shot::find && camera.frame(1).x < 0);
    camera.begin(3);
    camera.finish();
    assert(camera.shot() == Shot::lead);
    camera.enabled = false;
    assert(camera.frame(1).x == 0 && camera.frame(1).y == 0);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "%s\n", error.what());
    return 1;
}
