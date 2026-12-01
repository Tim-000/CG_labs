#pragma once

#include "graphics_internal.hpp"

namespace application {

// Создание и освобождение ресурсов фигуры.
bool initialize();

void shutdown();

// Действия каждого кадра: интерфейс и запись команд рисования.
void update();

void render(const graphics::internal::FrameData& fd);

}
