#include "application.hpp"

#include <imgui.h>

#include <array>
#include <cstdint>
#include <cstddef>
#include <fstream>
#include <vector>
#include <cstring>
#include <iostream>
#include <cmath>

namespace application
{

	// Позиция и нормаль вершины.
	struct Vertex
	{
		float position[3];
		float normal[3];
	};

	// Точки и грани октаэдра.
	constexpr std::array<std::array<float, 3>, 6> vertex_positions = {{
		{{1.0f, 0.0f, 0.0f}}, {{-1.0f, 0.0f, 0.0f}},
		{{0.0f, 1.0f, 0.0f}}, {{0.0f, -1.0f, 0.0f}},
		{{0.0f, 0.0f, 1.0f}}, {{0.0f, 0.0f, -1.0f}},
	}};
	constexpr std::array<uint32_t, 24> face_indices = {
		0, 2, 4, 2, 1, 4, 1, 3, 4, 3, 0, 4,
		2, 0, 5, 1, 2, 5, 3, 1, 5, 0, 3, 5};

	// Отдельные вершины и нормали для каждой грани.
	std::array<Vertex, 24> generate_vertices()
	{
		std::array<Vertex, 24> result{};
		for (size_t face = 0; face < face_indices.size(); face += 3)
		{
			const auto &a = vertex_positions[face_indices[face]];
			const auto &b = vertex_positions[face_indices[face + 1]];
			const auto &c = vertex_positions[face_indices[face + 2]];
			const float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
			const float v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
			const float normal[3] = {u[1] * v[2] - u[2] * v[1],
				u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
			const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
			for (size_t corner = 0; corner < 3; ++corner)
				for (size_t axis = 0; axis < 3; ++axis)
				{
					result[face + corner].position[axis] = vertex_positions[face_indices[face + corner]][axis];
					result[face + corner].normal[axis] = normal[axis] / length;
				}
		}
		return result;
	}
	const std::array<Vertex, 24> vertices = generate_vertices();
	constexpr auto indices = [] {
		std::array<uint32_t, 24> result{};
		for (uint32_t i = 0; i < result.size(); ++i)
			result[i] = i;
		return result;
	}();

	// Индексы двенадцати рёбер.
	constexpr auto edge_indices = [] {
		std::array<uint32_t, 24> result = {
			0, 2, 2, 1, 1, 3, 3, 0,
			0, 4, 2, 4, 1, 4, 3, 4,
			0, 5, 2, 5, 1, 5, 3, 5};
		for (auto &index : result)
			for (size_t i = 0; i < face_indices.size(); ++i)
				if (face_indices[i] == index)
				{
					index = static_cast<uint32_t>(i);
					break;
				}
		return result;
	}();

	// Параметры камеры и модели.
	struct ViewParameters
	{
		float aspect;
		float fov_radians;
		float camera_yaw;
		float camera_pitch;
		float camera_position[3];
		float line_pass;
		float model_rotation_x;
		float model_rotation_y;
	};

	static_assert(sizeof(ViewParameters) == 40);

	// Данные сцены для uniform buffer.
	struct alignas(16) SceneParameters
	{
		float camera_position[4];
		float light_direction[4];
		float light_color_intensity[4];
		float ambient_color_intensity[4];
		float material_albedo[4];
		float material_specular_shininess[4];
	};

	static_assert(sizeof(SceneParameters) == 96);

	// Камера облетает целевую точку.
	float camera_position[3] = {0.0f, 0.0f, -4.0f};
	float camera_target[3] = {0.0f, 0.0f, 0.0f};
	float camera_distance = 4.0f;
	float camera_yaw = 0.0f;
	float camera_pitch = 0.0f;
	float model_rotation_x = 0.0f;
	float model_rotation_y = 0.0f;
	bool auto_rotate = false;
	float rotation_speed = 30.0f;
	bool show_edges = true;
	float fov_degrees = 45.0f;
	SceneParameters scene_parameters = {
		.camera_position = {0.0f, 0.0f, -4.0f, 1.0f},
		.light_direction = {0.4f, -0.7f, 0.6f, 0.0f},
		.light_color_intensity = {1.0f, 0.95f, 0.85f, 1.0f},
		.ambient_color_intensity = {0.18f, 0.2f, 0.25f, 0.25f},
		.material_albedo = {0.85f, 0.35f, 0.18f, 1.0f},
		.material_specular_shininess = {1.0f, 1.0f, 1.0f, 32.0f},
	};

	// Буферы геометрии и память VMA.
	VkBuffer edge_buffer = VK_NULL_HANDLE;
	VmaAllocation edge_allocation = nullptr;

	VkBuffer vertex_buffer = VK_NULL_HANDLE;
	VmaAllocation vertex_allocation = nullptr;

	VkBuffer index_buffer = VK_NULL_HANDLE;
	VmaAllocation index_allocation = nullptr;

	// Конвейеры и ресурсы сцены.
	VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
	VkPipeline pipeline = VK_NULL_HANDLE;
	VkPipeline edge_pipeline = VK_NULL_HANDLE;
	VkDescriptorSetLayout descriptor_set_layout = VK_NULL_HANDLE;
	VkDescriptorPool descriptor_pool = VK_NULL_HANDLE;
	VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
	VkBuffer scene_buffer = VK_NULL_HANDLE;
	VmaAllocation scene_allocation = nullptr;
	void *scene_mapped_data = nullptr;

	// Загружает модуль шейдера из SPIR-V.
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

		// Создание модуля SPIR-V.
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

	// Создаёт конвейеры рисования.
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

		// Стадии шейдеров.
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

		// Формат вершины.
		const VkVertexInputBindingDescription binding = {
			.binding = 0,
			.stride = sizeof(Vertex),
			.inputRate = VK_VERTEX_INPUT_RATE_VERTEX,
		};

		const VkVertexInputAttributeDescription attributes[] = {
			{.location = 0, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, position)},
			{.location = 1, .binding = 0, .format = VK_FORMAT_R32G32B32_SFLOAT, .offset = offsetof(Vertex, normal)},
		};

		const VkPipelineVertexInputStateCreateInfo input = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.vertexBindingDescriptionCount = 1,
			.pVertexBindingDescriptions = &binding,
			.vertexAttributeDescriptionCount = 2,
			.pVertexAttributeDescriptions = attributes,
		};

		// Сборка и растеризация треугольников.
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

		// Проверка глубины.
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

		// Динамические viewport и scissor.
		const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
		const VkPipelineDynamicStateCreateInfo dynamic = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
			.dynamicStateCount = 2,
			.pDynamicStates = states,
		};

		// Ресурсы шейдеров и push constants.
		const VkPushConstantRange push_range = {
			.stageFlags = VK_SHADER_STAGE_VERTEX_BIT,
			.offset = 0,
			.size = sizeof(ViewParameters),
		};
		const VkPipelineLayoutCreateInfo layout = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.setLayoutCount = 1,
			.pSetLayouts = &descriptor_set_layout,
			.pushConstantRangeCount = 1,
			.pPushConstantRanges = &push_range,
		};
		VkResult result = vkCreatePipelineLayout(context.device, &layout, nullptr, &pipeline_layout);
		if (result == VK_SUCCESS)
		{

			// Конвейер поверхности.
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

				// Конвейер рёбер.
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

	// Создаёт и заполняет буфер.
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

		// Память с доступом CPU.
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

		// Загрузка данных в буфер.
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

	// Создаёт ресурсы сцены.
	bool initialize()
	{
		auto &context = graphics::internal::context;
		const VkDescriptorSetLayoutBinding scene_binding = {
			.binding = 0,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
			.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
		};
		const VkDescriptorSetLayoutCreateInfo set_layout_info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.bindingCount = 1,
			.pBindings = &scene_binding,
		};
		if (vkCreateDescriptorSetLayout(context.device, &set_layout_info, nullptr, &descriptor_set_layout) != VK_SUCCESS)
			return false;

		if (!create_buffer(

				vertices.data(), vertices.size() * sizeof(Vertex),
				VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
				vertex_buffer, vertex_allocation))
		{
			return false;
		}

		const VkBufferCreateInfo scene_buffer_info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = sizeof(SceneParameters),
			.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo scene_allocation_info = {
			.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT,
			.usage = VMA_MEMORY_USAGE_AUTO,
		};
		VmaAllocationInfo scene_memory_info = {};
		if (vmaCreateBuffer(context.allocator, &scene_buffer_info, &scene_allocation_info,
						&scene_buffer, &scene_allocation, &scene_memory_info) != VK_SUCCESS)
			return false;
		scene_mapped_data = scene_memory_info.pMappedData;

		const VkDescriptorPoolSize pool_size = {
			.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.descriptorCount = 1,
		};
		const VkDescriptorPoolCreateInfo pool_info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
			.maxSets = 1,
			.poolSizeCount = 1,
			.pPoolSizes = &pool_size,
		};
		if (vkCreateDescriptorPool(context.device, &pool_info, nullptr, &descriptor_pool) != VK_SUCCESS)
			return false;
		const VkDescriptorSetAllocateInfo set_info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
			.descriptorPool = descriptor_pool,
			.descriptorSetCount = 1,
			.pSetLayouts = &descriptor_set_layout,
		};
		if (vkAllocateDescriptorSets(context.device, &set_info, &descriptor_set) != VK_SUCCESS)
			return false;
		const VkDescriptorBufferInfo buffer_info = {
			.buffer = scene_buffer,
			.offset = 0,
			.range = sizeof(SceneParameters),
		};
		const VkWriteDescriptorSet write = {
			.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
			.dstSet = descriptor_set,
			.dstBinding = 0,
			.descriptorCount = 1,
			.descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
			.pBufferInfo = &buffer_info,
		};
		vkUpdateDescriptorSets(context.device, 1, &write, 0, nullptr);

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

	// Освобождает ресурсы сцены.
	void shutdown()
	{
		auto &context = graphics::internal::context;

		vkQueueWaitIdle(context.graphics_queue);
		vkDestroyPipeline(context.device, edge_pipeline, nullptr);
		vkDestroyPipeline(context.device, pipeline, nullptr);
		edge_pipeline = VK_NULL_HANDLE;
		vkDestroyDescriptorPool(context.device, descriptor_pool, nullptr);
		descriptor_pool = VK_NULL_HANDLE;
		vkDestroyPipelineLayout(context.device, pipeline_layout, nullptr);
		pipeline = VK_NULL_HANDLE;
		pipeline_layout = VK_NULL_HANDLE;
		vkDestroyDescriptorSetLayout(context.device, descriptor_set_layout, nullptr);
		descriptor_set_layout = VK_NULL_HANDLE;
		vmaDestroyBuffer(context.allocator, scene_buffer, scene_allocation);
		scene_buffer = VK_NULL_HANDLE;
		scene_allocation = nullptr;
		scene_mapped_data = nullptr;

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

	// Интерфейс управления сценой.
	void update()
	{
		ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_FirstUseEver);
		ImGui::Begin("Lab 2 - Camera and Lighting", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
		ImGui::TextUnformatted("Variant 2 - Basic task");
		if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat3("Orbit center XYZ", camera_target, -4.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderFloat("Camera distance", &camera_distance, 2.0f, 12.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderAngle("Orbit left/right", &camera_yaw, -180.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderAngle("Orbit up/down", &camera_pitch, -89.0f, 89.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderFloat("FOV (degrees)", &fov_degrees, 25.0f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
		}
		ImGui::Checkbox("Show edges", &show_edges);
		if (ImGui::CollapsingHeader("Object rotation", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderAngle("Object X", &model_rotation_x, -180.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderAngle("Object Y", &model_rotation_y, -180.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
			ImGui::Checkbox("Auto rotate Y", &auto_rotate);
			ImGui::SliderFloat("Speed (degrees/sec)", &rotation_speed, -90.0f, 90.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
			if (ImGui::Button("Reset object"))
			{
				model_rotation_x = model_rotation_y = 0.0f;
				auto_rotate = false;
			}
		}
		if (auto_rotate)
			model_rotation_y = std::remainder(model_rotation_y + rotation_speed * 3.14159265f / 180.0f
				* ImGui::GetIO().DeltaTime, 2.0f * 3.14159265f);
		if (ImGui::CollapsingHeader("Directional light", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat3("Ray direction XYZ", scene_parameters.light_direction, -1.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			if (ImGui::IsItemHovered())
				ImGui::SetTooltip("Rays travel along this vector. Light comes from the opposite direction.");
			const auto &direction = scene_parameters.light_direction;
			if (direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2] <= 1e-16f)
				ImGui::TextUnformatted("Zero direction: direct light disabled.");
			ImGui::ColorEdit3("Light color", scene_parameters.light_color_intensity);
			ImGui::SliderFloat("Light intensity", &scene_parameters.light_color_intensity[3], 0.0f, 4.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		}
		if (ImGui::CollapsingHeader("Material and ambient", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::ColorEdit3("Albedo", scene_parameters.material_albedo);
			ImGui::ColorEdit3("Specular color", scene_parameters.material_specular_shininess);
			ImGui::SliderFloat("Shininess", &scene_parameters.material_specular_shininess[3], 2.0f, 128.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::ColorEdit3("Ambient color", scene_parameters.ambient_color_intensity);
			ImGui::SliderFloat("Ambient intensity", &scene_parameters.ambient_color_intensity[3], 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		}
		if (ImGui::Button("Reset view"))
		{
			camera_target[0] = 0.0f;
			camera_target[1] = 0.0f;
			camera_target[2] = 0.0f;
			camera_distance = 4.0f;
			camera_yaw = 0.0f;
			camera_pitch = 0.0f;
			fov_degrees = 45.0f;
		}
		const float cos_pitch = std::cos(camera_pitch);
		camera_position[0] = camera_target[0] + std::sin(camera_yaw) * cos_pitch * camera_distance;
		camera_position[1] = camera_target[1] + std::sin(camera_pitch) * camera_distance;
		camera_position[2] = camera_target[2] - std::cos(camera_yaw) * cos_pitch * camera_distance;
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

		// Очистка цвета и глубины.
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

		// Область вывода.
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

		// Обновление UBO.
		scene_parameters.camera_position[0] = camera_position[0];
		scene_parameters.camera_position[1] = camera_position[1];
		scene_parameters.camera_position[2] = camera_position[2];
		std::memcpy(scene_mapped_data, &scene_parameters, sizeof(scene_parameters));
		vmaFlushAllocation(context.allocator, scene_allocation, 0, VK_WHOLE_SIZE);

		// Рисование поверхности.
		vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		vkCmdBindDescriptorSets(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout,
							0, 1, &descriptor_set, 0, nullptr);
		const VkDeviceSize offset = 0;
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertex_buffer, &offset);
		vkCmdBindIndexBuffer(fd.command_buffer, index_buffer, 0, VK_INDEX_TYPE_UINT32);

		ViewParameters view = {
			.aspect = viewport.width / viewport.height,
			.fov_radians = fov_degrees * 3.14159265f / 180.0f,
			.camera_yaw = camera_yaw,
			.camera_pitch = camera_pitch,
			.camera_position = {camera_position[0], camera_position[1], camera_position[2]},
			.line_pass = 0.0f,
			.model_rotation_x = model_rotation_x,
			.model_rotation_y = model_rotation_y,
		};

		vkCmdPushConstants(fd.command_buffer, pipeline_layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(view), &view);
		vkCmdDrawIndexed(fd.command_buffer, static_cast<uint32_t>(indices.size()), 1, 0, 0, 0);

		// Рисование рёбер.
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
