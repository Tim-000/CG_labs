#include "application.hpp"

#include <imgui.h>

#include <array>
#include <cstdint>
#include <cstddef>
#include <fstream>
#include <vector>
#include <cstring>
#include <iostream>

namespace application
{

	// Вершина
	struct Vertex
	{
		float position[3];
		float color[3];
	};

	// Вершины
	constexpr std::array<Vertex, 6> vertices = {
		Vertex{{1.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
		Vertex{{-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}},
		Vertex{{0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}},
		Vertex{{0.0f, -1.0f, 0.0f}, {1.0f, 1.0f, 0.0f}},
		Vertex{{0.0f, 0.0f, 1.0f}, {1.0f, 0.0f, 1.0f}},
		Vertex{{0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 1.0f}},
	};

	// Каждая тройка индексов задаёт одну из восьми граней.
	constexpr std::array<uint32_t, 24> indices = {
		0, 2, 4,
		2, 1, 4,
		1, 3, 4,
		3, 0, 4,

		2, 0, 5,
		1, 2, 5,
		3, 1, 5,
		0, 3, 5};

	// Пары индексов задают двенадцать рёбер
	constexpr std::array<uint32_t, 24> edge_indices = {

		0,
		2,
		2,
		1,
		1,
		3,
		3,
		0,

		0,
		4,
		2,
		4,
		1,
		4,
		3,
		4,

		0,
		5,
		2,
		5,
		1,
		5,
		3,
		5,
	};

	// Параметры вершинного шейдера
	struct ViewParameters
	{
		float aspect;
		float rotation_x;
		float rotation_y;
		float line_pass;
		float fov_radians;
	};

	static_assert(sizeof(ViewParameters) == 20);

	// Начальные настройки интерфейса.
	float rotation_x = 0.4f;
	float rotation_y = 0.6f;
	bool show_edges = true;
	float fov_degrees = 45.0f;

	// Буферы геометрии и соответствующие выделения памяти VMA.
	VkBuffer edge_buffer = VK_NULL_HANDLE;
	VmaAllocation edge_allocation = nullptr;

	VkBuffer vertex_buffer = VK_NULL_HANDLE;
	VmaAllocation vertex_allocation = nullptr;

	VkBuffer index_buffer = VK_NULL_HANDLE;
	VmaAllocation index_allocation = nullptr;

	// Общий интерфейс параметров и конвейеры поверхности и рёбер.
	VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
	VkPipeline pipeline = VK_NULL_HANDLE;
	VkPipeline edge_pipeline = VK_NULL_HANDLE;

	// Читает с диска скомпилированный шейдер и создаёт модуль Vulkan
	// для последующего создания конвейера.
	bool load_shader(const char *path, VkShaderModule &module)
	{

		std::ifstream file(path, std::ios::binary | std::ios::ate);
		if (!file)
		{
			std::cerr << "Cannot open shader: " << path << '\n';
			return false;
		}

		const auto size = static_cast<std::streamoff>(file.tellg());
		if (size <= 0 || size % sizeof(uint32_t) != 0)
		{
			std::cerr << "Invalid SPIR-V file: " << path << '\n';
			return false;
		}

		std::vector<uint32_t> code(static_cast<size_t>(size) / sizeof(uint32_t));

		file.seekg(0);
		if (!file.read(reinterpret_cast<char *>(code.data()), size))
		{
			std::cerr << "Cannot read shader: " << path << '\n';
			return false;
		}

		// Создание модуля из прочитанного кода SPIR-V.
		const VkShaderModuleCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
			.codeSize = static_cast<size_t>(size),
			.pCode = code.data(),
		};
		const auto result = vkCreateShaderModule(graphics::internal::context.device, &info, nullptr, &module);
		if (result != VK_SUCCESS)
			std::cerr << "Cannot create shader module: " << path << " (" << result << ")\n";
		return result == VK_SUCCESS;
	}

	// Создаёт конвейеры рисования: подключает шейдеры и задаёт настройки обработки геометрии.
	bool create_pipeline()
	{
		auto &context = graphics::internal::context;
		VkShaderModule vertex_shader = VK_NULL_HANDLE;
		VkShaderModule fragment_shader = VK_NULL_HANDLE;
		if (!load_shader("shaders/octahedron.vert.spv", vertex_shader))
			return false;
		if (!load_shader("shaders/octahedron.frag.spv", fragment_shader))
		{
			vkDestroyShaderModule(context.device, vertex_shader, nullptr);
			return false;
		}

		// Вершинный и фрагментный этапы обработки.
		const VkPipelineShaderStageCreateInfo stages[] = {
			{.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			 .stage = VK_SHADER_STAGE_VERTEX_BIT,
			 .module = vertex_shader,
			 .pName = "main"},
			{.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
			 .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
			 .module = fragment_shader,
			 .pName = "main"},
		};

		// Формат буфера вершин: координаты и цвет, по три float.
		const VkVertexInputBindingDescription binding = {
			.binding = 0,
			.stride = sizeof(Vertex),
			.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
		};

		const VkVertexInputAttributeDescription attributes[] = {
			{.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, position)},
			{.location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, color)},
		};

		const VkPipelineVertexInputStateCreateInfo input = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.vertexBindingDescriptionCount = 1,
			.pVertexBindingDescriptions = &binding,
			.vertexAttributeDescriptionCount = 2,
			.pVertexAttributeDescriptions = attributes,
		};

		// Сборка треугольников и настройки растеризации.
		const VkPipelineInputAssemblyStateCreateInfo assembly = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
			.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
		};

		const VkPipelineViewportStateCreateInfo viewport = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
			.viewportCount = 1,
			.scissorCount = 1,
		};

		const VkPipelineRasterizationStateCreateInfo raster = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
			.polygonMode = VK_POLYGON_MODE_FILL,
			.cullMode = VK_CULL_MODE_NONE,
			.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
			.lineWidth = 1.0f,
		};

		const VkPipelineMultisampleStateCreateInfo multisampling = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
			.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
		};

		// Проверка глубины
		const VkPipelineDepthStencilStateCreateInfo depth = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
			.depthTestEnable = VK_TRUE,
			.depthWriteEnable = VK_TRUE,
			.depthCompareOp = VK_COMPARE_OP_LESS,
		};

		const VkPipelineColorBlendAttachmentState attachment = {
			.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
							  VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
		};
		const VkPipelineColorBlendStateCreateInfo blending = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
			.attachmentCount = 1,
			.pAttachments = &attachment,
		};

		// Размеры viewport и scissor задаются при записи кадра.
		const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
		const VkPipelineDynamicStateCreateInfo dynamic = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
			.dynamicStateCount = 2,
			.pDynamicStates = states,
		};

		// Общий блок параметров вида размером 20 байт.
		const VkPushConstantRange push_range = {
			.stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
			.offset = 0,
			.size = sizeof(ViewParameters),
		};
		const VkPipelineLayoutCreateInfo layout = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.pushConstantRangeCount = 1,
			.pPushConstantRanges = &push_range,
		};
		VkResult result = vkCreatePipelineLayout(context.device, &layout, nullptr, &pipeline_layout);
		if (result == VK_SUCCESS)
		{

			// Создание конвейера цветной поверхности.
			const VkGraphicsPipelineCreateInfo info = {
				.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
				.stageCount = 2,
				.pStages = stages,
				.pVertexInputState = &input,
				.pInputAssemblyState = &assembly,
				.pViewportState = &viewport,
				.pRasterizationState = &raster,
				.pMultisampleState = &multisampling,
				.pDepthStencilState = &depth,
				.pColorBlendState = &blending,
				.pDynamicState = &dynamic,
				.layout = pipeline_layout,
				.renderPass = context.render_pass,
				.subpass = 0,
			};
			result = vkCreateGraphicsPipelines(context.device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline);
			if (result == VK_SUCCESS)
			{
				VkPipelineInputAssemblyStateCreateInfo line_assembly = assembly;
				line_assembly.topology = VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
				VkPipelineDepthStencilStateCreateInfo line_depth = depth;
				line_depth.depthWriteEnable = VK_FALSE;
				line_depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
				VkGraphicsPipelineCreateInfo line_info = info;
				line_info.pInputAssemblyState = &line_assembly;
				line_info.pDepthStencilState = &line_depth;
				result = vkCreateGraphicsPipelines(context.device, VK_NULL_HANDLE, 1, &line_info, nullptr, &edge_pipeline);
			}
		}

		vkDestroyShaderModule(context.device, fragment_shader, nullptr);
		vkDestroyShaderModule(context.device, vertex_shader, nullptr);
		if (result != VK_SUCCESS)
			std::cerr << "Cannot create graphics pipeline (" << result << ")\n";
		return result == VK_SUCCESS;
	}

	// Создаёт буфер через VMA и копирует в него переданный массив данных.
	bool create_buffer(
		const void *data,
		VkDeviceSize size,
		VkBufferUsageFlags usage,
		VkBuffer &buffer,
		VmaAllocation &allocation)
	{
		auto &context = graphics::internal::context;

		const VkBufferCreateInfo buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = size,
			.usage = usage,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE};

		const VmaAllocationCreateInfo allocation_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
					 VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO};

		VmaAllocationInfo memory_info = {};

		VkResult result = vmaCreateBuffer(
			context.allocator,
			&buffer_info,
			&allocation_info,
			&buffer,
			&allocation,
			&memory_info);

		if (result != VK_SUCCESS)
		{
			std::cerr << "Failed to create buffer\n";
			return false;
		}

		std::memcpy(memory_info.pMappedData, data, static_cast<size_t>(size));

		result = vmaFlushAllocation(
			context.allocator,
			allocation,
			0,
			VK_WHOLE_SIZE);

		if (result != VK_SUCCESS)
		{
			std::cerr << "Failed to flush buffer memory\n";

			vmaDestroyBuffer(context.allocator, buffer, allocation);

			buffer = VK_NULL_HANDLE;
			allocation = nullptr;

			return false;
		}

		return true;
	}

	// Подготавливает три буфера геометрии и конвейеры перед первым кадром.
	bool initialize()
	{
		auto &context = graphics::internal::context;

		if (!create_buffer(

				vertices.data(), vertices.size() * sizeof(Vertex),
				VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
				vertex_buffer, vertex_allocation))
		{
			return false;
		}

		if (!create_buffer(

				indices.data(), indices.size() * sizeof(uint32_t),
				VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
				index_buffer, index_allocation))
		{
			vmaDestroyBuffer(context.allocator, vertex_buffer, vertex_allocation);
			vertex_buffer = VK_NULL_HANDLE;
			vertex_allocation = nullptr;
			return false;
		}

		if (!create_buffer(

				edge_indices.data(), edge_indices.size() * sizeof(uint32_t),
				VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
				edge_buffer, edge_allocation))
		{
			shutdown();
			return false;
		}

		std::cout << "Octahedron buffers created successfully" << std::endl;
		if (!create_pipeline())
		{
			shutdown();
			return false;
		}
		std::cout << "Octahedron pipeline created successfully" << std::endl;
		return true;
	}

	// Дожидается завершения работы GPU и освобождает ресурсы фигуры.
	void shutdown()
	{
		auto &context = graphics::internal::context;

		vkQueueWaitIdle(context.graphics_queue);
		vkDestroyPipeline(context.device, edge_pipeline, nullptr);
		vkDestroyPipeline(context.device, pipeline, nullptr);
		edge_pipeline = VK_NULL_HANDLE;
		vkDestroyPipelineLayout(context.device, pipeline_layout, nullptr);
		pipeline = VK_NULL_HANDLE;
		pipeline_layout = VK_NULL_HANDLE;

		vmaDestroyBuffer(context.allocator, edge_buffer, edge_allocation);
		edge_buffer = VK_NULL_HANDLE;
		edge_allocation = nullptr;
		vmaDestroyBuffer(context.allocator, index_buffer, index_allocation);
		vmaDestroyBuffer(context.allocator, vertex_buffer, vertex_allocation);
		index_buffer = VK_NULL_HANDLE;
		index_allocation = nullptr;
		vertex_buffer = VK_NULL_HANDLE;
		vertex_allocation = nullptr;
	}

	// Строит интерфейс управления поворотами, углом обзора и отображением рёбер.
	void update()
	{
		ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_FirstUseEver);
		ImGui::Begin("Lab 1 - Octahedron", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
		ImGui::TextUnformatted("Variant 2");
		ImGui::TextUnformatted("6 vertices, 8 triangles, 12 edges");
		ImGui::Checkbox("Show edges", &show_edges);

		ImGui::SliderAngle("Rotate X", &rotation_x, -180.0f, 180.0f);
		ImGui::SliderAngle("Rotate Y", &rotation_y, -180.0f, 180.0f);

		ImGui::SliderFloat("FOV (degrees)", &fov_degrees, 25.0f, 90.0f, "%.1f");
		if (ImGui::Button("Reset view"))
		{
			rotation_x = 0.4f;
			rotation_y = 0.6f;
			fov_degrees = 45.0f;
		}
		ImGui::End();
	}

	// Записывает команды кадра.
	void render(const graphics::internal::FrameData &fd)
	{
		auto &context = graphics::internal::context;

		vkResetCommandBuffer(fd.command_buffer, 0);

		const VkCommandBufferBeginInfo command_buffer_begin = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
			.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
		};

		vkBeginCommandBuffer(fd.command_buffer, &command_buffer_begin);

		// Очистка цвета и глубины перед рисованием сцены.
		const VkClearValue clear_values[] = {
			{.color = {
				 .float32 = {0.025f, 0.035f, 0.055f, 1.0f}}},
			{.depthStencil = {.depth = 1.0f, .stencil = 0}}};

		const VkRenderPassBeginInfo render_pass_begin = {
			.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
			.renderPass = context.render_pass,
			.framebuffer = fd.framebuffer,
			.renderArea = {
				.offset = {0, 0},
				.extent = context.swapchain_extent},
			.clearValueCount = 2,
			.pClearValues = clear_values,
		};

		vkCmdBeginRenderPass(
			fd.command_buffer,
			&render_pass_begin,
			VK_SUBPASS_CONTENTS_INLINE);

		// Область вывода занимает всё изображение окна.
		const VkViewport viewport = {
			.x = 0.0f,
			.y = 0.0f,
			.width = static_cast<float>(context.swapchain_extent.width),
			.height = static_cast<float>(context.swapchain_extent.height),
			.minDepth = 0.0f,
			.maxDepth = 1.0f,
		};
		const VkRect2D scissor = {.offset = {0, 0}, .extent = context.swapchain_extent};
		vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);
		vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

		// Рисование цветной поверхности с текущими параметрами вида.
		vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		const VkDeviceSize offset = 0;
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertex_buffer, &offset);
		vkCmdBindIndexBuffer(fd.command_buffer, index_buffer, 0, VK_INDEX_TYPE_UINT32);

		ViewParameters view = {
			.aspect = viewport.width / viewport.height,
			.rotation_x = rotation_x,
			.rotation_y = rotation_y,
			.line_pass = 0.0f,
			.fov_radians = fov_degrees * 3.14159265f / 180.0f,
		};

		vkCmdPushConstants(fd.command_buffer, pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(view), &view);
		vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(indices.size()), 1, 0, 0, 0);

		// Наложение тёмных рёбер поверх той же геометрии.
		if (show_edges)
		{
			view.line_pass = 1.0f;
			vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, edge_pipeline);
			vkCmdBindIndexBuffer(fd.command_buffer, edge_buffer, 0, VK_INDEX_TYPE_UINT32);
			vkCmdPushConstants(fd.command_buffer, pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(view), &view);
			vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(edge_indices.size()), 1, 0, 0, 0);
		}

		vkCmdEndRenderPass(fd.command_buffer);

		vkEndCommandBuffer(fd.command_buffer);
	}
}
