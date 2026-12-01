#pragma once

#include "graphics_internal.hpp"

namespace application {

// Ресурсы сцены.
bool initialize();

void shutdown();

// Обновление и отрисовка.
void update();

void render(const graphics::internal::FrameData& fd);

}
