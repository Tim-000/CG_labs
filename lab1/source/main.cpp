#include <cstdint>
#include <climits>
#include <cstring>
#include <cstdlib>

#include <iostream>
#include <chrono>
#include <thread>

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <imgui.h>
#include <backends/imgui_impl_glfw.h>

#include "graphics_internal.hpp"
#include "application.hpp"

namespace {

constexpr int32_t default_window_width = 1280;
constexpr int32_t default_window_height = 720;

constexpr char default_window_title[] = "Lab 1 - Octahedron - Basic";

GLFWwindow* glfw_window;

}

// Создаёт окно и графическую инфраструктуру, выполняет цикл кадров и освобождает ресурсы.
int main(int argc, char **argv) {
	int status = EXIT_SUCCESS;

	const bool smoke_test = argc > 1 && std::strcmp(argv[1], "--smoke-test") == 0;
	unsigned rendered_frames = 0;

	// Подготовка окна GLFW для рисования через Vulkan.
	if (!glfwInit()) {
		std::cerr << "Failed to initialize GLFW\n";
		return EXIT_FAILURE;
	}

	glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);

	glfw_window = glfwCreateWindow(default_window_width, default_window_height,
	                               default_window_title, nullptr, nullptr);
	if (glfw_window == nullptr) {
		status = EXIT_FAILURE;
		goto err_null_window;
	}

	// Изменение размера области рисования.
	glfwSetFramebufferSizeCallback(glfw_window, [](GLFWwindow*, int width, int height){
		if (width == 0 || height == 0) {
			return;
		}

		graphics::internal::resize(width, height);
	});

	// Инициализация интерфейса, Vulkan и ресурсов фигуры.
	if (ImGui::CreateContext() == nullptr) {
		std::cerr << "Failed to create ImGUI context\n";
		status = EXIT_FAILURE;
		goto err_imgui_init;
	}

	if (!ImGui_ImplGlfw_InitForVulkan(glfw_window, true)) {
		std::cerr << "Failed to initialize ImGUI GLFW backend for Vulkan renderer\n";
		status = EXIT_FAILURE;
		goto err_imgui_glfw_init;
	}

	if (!graphics::internal::initialize(glfw_window)) {
		std::cerr << "Failed to initialize graphics\n";
		status = EXIT_FAILURE;
		goto err_graphics_init;
	}

	if (!application::initialize()) {
		std::cerr << "Failed to initialize application\n";
		status = EXIT_FAILURE;
		goto err_application_init;
	}

	// Цикл кадра: события, интерфейс, запись команд и показ изображения.
	while (!glfwWindowShouldClose(glfw_window)) {
		const double time = glfwGetTime();

		glfwPollEvents();
		int framebuffer_width = 0, framebuffer_height = 0;
		glfwGetFramebufferSize(glfw_window, &framebuffer_width, &framebuffer_height);

		// При свёрнутом окне рисование приостанавливается.
		if (framebuffer_width == 0 || framebuffer_height == 0) {
			glfwWaitEvents();
			continue;
		}
		ImGui_ImplGlfw_NewFrame();

		ImGui::NewFrame();
		application::update();
		ImGui::Render();

		// Получение доступного изображения, запись и отправка кадра.
		graphics::internal::FrameData fd = graphics::internal::prepare();
		if (fd.command_buffer == VK_NULL_HANDLE || fd.framebuffer == VK_NULL_HANDLE) {
			glfwWaitEventsTimeout(0.01);
			continue;
		}

		application::render(fd);
		graphics::internal::submitAndPresent();
		if (smoke_test && ++rendered_frames >= 3) {
			std::cout << "Smoke test: 3 frames submitted" << std::endl;
			glfwSetWindowShouldClose(glfw_window, GLFW_TRUE);
		}

        // Ограничение частоты примерно до 60 FPS.
        const double remaining = 1.0 / 60.0 - (glfwGetTime() - time);
        if (remaining > 0.0)
            std::this_thread::sleep_for(std::chrono::duration<double>(remaining));
    }

    // Очистка в обратном порядке зависимостей; метки обрабатывают ошибки инициализации.
    application::shutdown();
err_application_init:
	graphics::internal::shutdown();
err_graphics_init:
	ImGui_ImplGlfw_Shutdown();
err_imgui_glfw_init:
	ImGui::DestroyContext();
err_imgui_init:
	glfwDestroyWindow(glfw_window);
err_null_window:
	glfwTerminate();

	return status;
}
