#include "application.hpp"

#include <imgui.h>

#include <array>
#include <algorithm>
#include <cstdint>
#include <cstddef>
#include <fstream>
#include <vector>
#include <cstring>
#include <iostream>
#include <cmath>
#include <functional>
#include <limits>
#include <iterator>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

namespace application
{

	// Позиция, нормаль и текстурные координаты вершины.
	struct Vertex
	{
		float position[3];
		float normal[3];
		float uv[2];
	};

	// Точки и грани октаэдра.
	constexpr std::array<std::array<float, 3>, 6> vertex_positions = {{
		{{1.0f, 0.0f, 0.0f}},
		{{-1.0f, 0.0f, 0.0f}},
		{{0.0f, 1.0f, 0.0f}},
		{{0.0f, -1.0f, 0.0f}},
		{{0.0f, 0.0f, 1.0f}},
		{{0.0f, 0.0f, -1.0f}},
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
			// Право на внешней стороне грани: N x Up; верх картинки вдоль +Y.
			const float right[3] = {-normal[2], 0.0f, normal[0]};
			float horizontal[3];
			for (size_t corner = 0; corner < 3; ++corner)
			{
				const auto &p = vertex_positions[face_indices[face + corner]];
				horizontal[corner] = p[0] * right[0] + p[2] * right[2];
			}
			const float left = std::min({horizontal[0], horizontal[1], horizontal[2]});
			const float width = std::max({horizontal[0], horizontal[1], horizontal[2]}) - left;
			const float top = std::max({a[1], b[1], c[1]});
			const float height = top - std::min({a[1], b[1], c[1]});
			for (size_t corner = 0; corner < 3; ++corner)
			{
				const auto &p = vertex_positions[face_indices[face + corner]];
				result[face + corner].uv[0] = (horizontal[corner] - left) / width;
				result[face + corner].uv[1] = (top - p[1]) / height;
				for (size_t axis = 0; axis < 3; ++axis)
				{
					result[face + corner].position[axis] = vertex_positions[face_indices[face + corner]][axis];
					result[face + corner].normal[axis] = normal[axis] / length;
				}
			}
		}
		return result;
	}
	const std::array<Vertex, 24> vertices = generate_vertices();

	// Пол: четыре вершины с нормалью вверх, два треугольника.
	constexpr std::array<Vertex, 4> floor_vertices = {{
		{{-2.1f, 0.0f, -2.3f}, {0.0f, 1.0f, 0.0f}, {}},
		{{2.1f, 0.0f, -2.3f}, {0.0f, 1.0f, 0.0f}, {}},
		{{2.1f, 0.0f, 2.3f}, {0.0f, 1.0f, 0.0f}, {}},
		{{-2.1f, 0.0f, 2.3f}, {0.0f, 1.0f, 0.0f}, {}},
	}};
	constexpr std::array<uint32_t, 6> floor_indices = {0, 2, 1, 0, 3, 2};
	const auto scene_vertices = []
	{
		std::array<Vertex, face_indices.size() + floor_vertices.size()> result{};
		std::copy(vertices.begin(), vertices.end(), result.begin());
		std::copy(floor_vertices.begin(), floor_vertices.end(), result.begin() + vertices.size());
		return result;
	}();
	constexpr auto indices = []
	{
		std::array<uint32_t, face_indices.size() + floor_indices.size()> result{};
		for (uint32_t i = 0; i < face_indices.size(); ++i)
			result[i] = i;
		for (size_t i = 0; i < floor_indices.size(); ++i)
			result[face_indices.size() + i] = static_cast<uint32_t>(face_indices.size()) + floor_indices[i];
		return result;
	}();
	constexpr float floor_height = -1.0f;

	// Индексы двенадцати рёбер.
	constexpr auto edge_indices = []
	{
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

	// Данные сцены для uniform buffer.
	struct alignas(16) SceneParameters
	{
		float camera_position[4];
		float light_direction[4];
		float light_color_intensity[4];
		float ambient_color_intensity[4];
		float material_specular_shininess[4];
	};

	static_assert(sizeof(SceneParameters) == 80);

	// Одна запись динамического UBO: камера, модель и освещение (std140).
	struct alignas(16) ModelUniforms
	{
		float view_data[4]; // yaw, pitch, FOV, aspect
		float camera_position[4];
		float model_position_scale[4];
		float model_rotation_flags[4]; // X, Y, проход рёбер, однотонный пол
		SceneParameters scene;
		std::array<float, 16> light_view_projection;
	};
	static_assert(sizeof(ModelUniforms) == 208);
	static_assert(offsetof(ModelUniforms, scene) == 64);
	static_assert(offsetof(ModelUniforms, light_view_projection) == 144);
	constexpr uint32_t model_count = 2;
	constexpr uint32_t octahedron_slot = 0, floor_slot = 1, edges_slot = 2;
	constexpr uint32_t uniform_count = 3;
	VkDeviceSize uniform_stride = 0;

	// Камера облетает целевую точку.
	float camera_position[3] = {0.0f, 0.0f, -4.0f};
	float camera_target[3] = {0.0f, 0.0f, 0.0f};
	float camera_distance = 6.5f;
	float camera_yaw = 0.0f;
	constexpr float default_camera_pitch = 0.34f;
	float camera_pitch = default_camera_pitch;
	float model_rotation_x = 0.25f;
	float model_rotation_y = 0.45f;
	bool auto_rotate = false;
	float rotation_speed = 30.0f;
	bool show_edges = false;
	float fov_degrees = 45.0f;
	SceneParameters scene_parameters = {
		.camera_position = {0.0f, 0.0f, -4.0f, 1.0f},
		.light_direction = {0.4f, -0.7f, 0.6f, 0.0f},
		.light_color_intensity = {1.0f, 0.95f, 0.85f, 1.0f},
		.ambient_color_intensity = {1.0f, 1.0f, 1.0f, 0.3f},
		.material_specular_shininess = {0.25f, 0.25f, 0.25f, 32.0f},
	};

	// Карта глубины солнца переиспользуется после завершения предыдущего кадра.
	constexpr uint32_t shadow_map_size = 2048;
	constexpr VkExtent2D shadow_extent{shadow_map_size, shadow_map_size};
	constexpr VkImageLayout shadow_read_layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
	constexpr float light_distance = 8.0f;
	constexpr float shadow_depth_span = 2.0f * light_distance;
	float shadow_coverage = 6.0f;
	float shadow_depth_bias = 1.0f;

	struct ShadowMap
	{
		VkFormat format = VK_FORMAT_UNDEFINED;
		VkImage image = VK_NULL_HANDLE;
		VmaAllocation allocation = nullptr;
		VkImageView view = VK_NULL_HANDLE;
		VkSampler sampler = VK_NULL_HANDLE;
		VkPipeline pipeline = VK_NULL_HANDLE;
		bool has_read_layout = false;
	};
	ShadowMap shadow_map;

	using Vec3 = std::array<float, 3>;

	float dot(const Vec3 &a, const Vec3 &b)
	{
		return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
	}

	Vec3 cross(const Vec3 &a, const Vec3 &b)
	{
		return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
	}

	Vec3 normalized(Vec3 v)
	{
		const float scale = 1.0f / std::sqrt(dot(v, v));
		for (float &component : v)
			component *= scale;
		return v;
	}

	std::array<float, 16> light_matrix()
	{
		const auto &direction = scene_parameters.light_direction;
		const Vec3 rays{direction[0], direction[1], direction[2]};
		const Vec3 forward = dot(rays, rays) > 1e-16f ? normalized(rays) : Vec3{0.0f, -1.0f, 0.0f};

		// LookAt: свет смотрит на начало координат вдоль направления лучей.
		const Vec3 up_hint = std::abs(forward[1]) < 0.99f ? Vec3{0.0f, 1.0f, 0.0f} : Vec3{0.0f, 0.0f, 1.0f};
		const Vec3 right = normalized(cross(up_hint, forward));
		const Vec3 up = cross(forward, right);
		const Vec3 eye{-light_distance * forward[0], -light_distance * forward[1], -light_distance * forward[2]};

		// Ortho * LookAt, по столбцам для GLSL. Y инвертируем, Z переводим в [0, 1].
		const float xy = 2.0f / shadow_coverage;
		constexpr float z = 1.0f / shadow_depth_span;
		return {
			right[0] * xy, -up[0] * xy, forward[0] * z, 0.0f,
			right[1] * xy, -up[1] * xy, forward[1] * z, 0.0f,
			right[2] * xy, -up[2] * xy, forward[2] * z, 0.0f,
			-dot(right, eye) * xy, dot(up, eye) * xy, -dot(forward, eye) * z, 1.0f,
		};
	}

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
	VkCommandPool upload_pool = VK_NULL_HANDLE;
	VkImage albedo_image = VK_NULL_HANDLE;
	VmaAllocation albedo_allocation = nullptr;
	VkImageView albedo_view = VK_NULL_HANDLE;
	VkSampler albedo_sampler = VK_NULL_HANDLE;
	int texture_width = 0, texture_height = 0;
	constexpr const char *texture_path = "textures/albedo.png";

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

	// Конвейер карты глубины заимствует общие настройки основного конвейера.
	VkResult create_shadow_pipeline(const VkGraphicsPipelineCreateInfo &scene_info)
	{
		const auto device = graphics::internal::context.device;
		VkShaderModule vertex_shader = VK_NULL_HANDLE;
		if (!load_shader("shaders/shadow.vert.spv", vertex_shader))
			return VK_ERROR_INITIALIZATION_FAILED;

		VkPipelineShaderStageCreateInfo stage = scene_info.pStages[0];
		stage.module = vertex_shader;
		VkPipelineVertexInputStateCreateInfo input = *scene_info.pVertexInputState;
		input.vertexAttributeDescriptionCount = 1; // Только позиция вершины.
		VkPipelineRasterizationStateCreateInfo raster = *scene_info.pRasterizationState;
		raster.depthBiasEnable = VK_TRUE;
		const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_BIAS};
		const VkPipelineDynamicStateCreateInfo dynamic = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
			.dynamicStateCount = static_cast<uint32_t>(std::size(states)),
			.pDynamicStates = states,
		};
		const VkPipelineRenderingCreateInfo rendering = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO,
			.depthAttachmentFormat = shadow_map.format,
		};
		VkGraphicsPipelineCreateInfo info = scene_info;
		info.pNext = &rendering;
		info.stageCount = 1;
		info.pStages = &stage;
		info.pVertexInputState = &input;
		info.pRasterizationState = &raster;
		info.pColorBlendState = nullptr;
		info.pDynamicState = &dynamic;
		info.renderPass = VK_NULL_HANDLE;

		const VkResult result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &shadow_map.pipeline);
		vkDestroyShaderModule(device, vertex_shader, nullptr);
		return result;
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
			{.location = 2, .binding = 0, .format = VK_FORMAT_R32G32_SFLOAT, .offset = offsetof(Vertex, uv)},
		};

		const VkPipelineVertexInputStateCreateInfo input = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
			.vertexBindingDescriptionCount = 1,
			.pVertexBindingDescriptions = &binding,
			.vertexAttributeDescriptionCount = 3,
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

		// Все свойства читаются из дескрипторов
		const VkPipelineLayoutCreateInfo layout = {
			.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
			.setLayoutCount = 1,
			.pSetLayouts = &descriptor_set_layout,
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
			if (result == VK_SUCCESS)
				result = create_shadow_pipeline(info);
		}

		vkDestroyShaderModule(context.device, fragment_shader, nullptr);
		vkDestroyShaderModule(context.device, vertex_shader, nullptr);
		if (result != VK_SUCCESS)
			std::cerr << "Cannot create graphics pipeline (" << result << ")\n";
		return result == VK_SUCCESS;
	}

	// Создаёт и заполняет буфер.
	bool create_host_buffer(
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

	// Одноразовые команды загрузки, выполняемые до начала рисования.
	bool upload(const std::function<void(VkCommandBuffer)> &record)
	{
		auto &context = graphics::internal::context;
		VkCommandBuffer command = VK_NULL_HANDLE;
		const VkCommandBufferAllocateInfo allocate = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
			.commandPool = upload_pool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
			.commandBufferCount = 1,
		};
		if (vkAllocateCommandBuffers(context.device, &allocate, &command) != VK_SUCCESS)
			return false;
		const VkCommandBufferBeginInfo begin = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
			.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
		};
		VkResult result = vkBeginCommandBuffer(command, &begin);
		if (result == VK_SUCCESS)
		{
			record(command);
			result = vkEndCommandBuffer(command);
		}
		if (result == VK_SUCCESS)
		{
			const VkSubmitInfo submit = {
				.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
				.commandBufferCount = 1,
				.pCommandBuffers = &command,
			};
			result = vkQueueSubmit(context.graphics_queue, 1, &submit, VK_NULL_HANDLE);
			if (result == VK_SUCCESS)
				result = vkQueueWaitIdle(context.graphics_queue);
		}
		vkFreeCommandBuffers(context.device, upload_pool, 1, &command);
		if (result != VK_SUCCESS)
			std::cerr << "Upload failed: " << result << '\n';
		return result == VK_SUCCESS;
	}

	// Геометрия хранится в DEVICE_LOCAL памяти и заполняется через staging.
	bool create_gpu_buffer(const void *data, VkDeviceSize size, VkBufferUsageFlags usage,
						   VkBuffer &buffer, VmaAllocation &allocation)
	{
		auto &context = graphics::internal::context;
		VkBuffer staging = VK_NULL_HANDLE;
		VmaAllocation staging_allocation = nullptr;
		if (!create_host_buffer(data, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging, staging_allocation))
			return false;
		const VkBufferCreateInfo info = {
			.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
			.size = size,
			.usage = usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
		};
		const VmaAllocationCreateInfo memory = {
			.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
			.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		};
		bool ok = vmaCreateBuffer(context.allocator, &info, &memory, &buffer, &allocation, nullptr) == VK_SUCCESS;
		if (ok)
			ok = upload([&](VkCommandBuffer command)
						{
				const VkBufferCopy copy = {.size = size};
				vkCmdCopyBuffer(command, staging, buffer, 1, &copy);
				const VkBufferMemoryBarrier barrier = {
					.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
					.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
					.dstAccessMask = static_cast<VkAccessFlags>(usage & VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
						? VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT : VK_ACCESS_INDEX_READ_BIT),
					.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.buffer = buffer, .offset = 0, .size = size,
				};
				vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
					0, 0, nullptr, 1, &barrier, 0, nullptr); });
		vmaDestroyBuffer(context.allocator, staging, staging_allocation);
		if (ok)
		{
			VkMemoryPropertyFlags flags = 0;
			vmaGetAllocationMemoryProperties(context.allocator, allocation, &flags);
			std::cout << "GPU geometry: " << size << " bytes, DEVICE_LOCAL="
					  << ((flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0) << '\n';
		}
		return ok;
	}

	// Декодирует PNG/JPEG и загружает его как альбедо.
	bool create_texture()
	{
		auto &context = graphics::internal::context;
		int channels = 0;
		stbi_uc *pixels = stbi_load(texture_path, &texture_width, &texture_height, &channels, STBI_rgb_alpha);
		if (!pixels)
		{
			std::cerr << "Cannot load texture: " << texture_path << " (" << stbi_failure_reason() << ")\n";
			return false;
		}
		VkPhysicalDeviceProperties properties{};
		vkGetPhysicalDeviceProperties(context.physical_device, &properties);
		if (texture_width <= 0 || texture_height <= 0 ||
			static_cast<uint32_t>(texture_width) > properties.limits.maxImageDimension2D ||
			static_cast<uint32_t>(texture_height) > properties.limits.maxImageDimension2D)
		{
			stbi_image_free(pixels);
			std::cerr << "Texture dimensions exceed GPU limits\n";
			return false;
		}
		const VkDeviceSize size = VkDeviceSize(texture_width) * texture_height * 4;
		VkBuffer staging = VK_NULL_HANDLE;
		VmaAllocation staging_allocation = nullptr;
		const bool staged = create_host_buffer(pixels, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, staging, staging_allocation);
		stbi_image_free(pixels);
		if (!staged)
			return false;

		const VkImageCreateInfo image = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			.imageType = VK_IMAGE_TYPE_2D,
			.format = VK_FORMAT_R8G8B8A8_SRGB,
			.extent = {static_cast<uint32_t>(texture_width), static_cast<uint32_t>(texture_height), 1},
			.mipLevels = 1,
			.arrayLayers = 1,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.tiling = VK_IMAGE_TILING_OPTIMAL,
			.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
		};
		const VmaAllocationCreateInfo memory = {
			.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
			.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		};
		bool ok = vmaCreateImage(context.allocator, &image, &memory, &albedo_image, &albedo_allocation, nullptr) == VK_SUCCESS;
		if (ok)
			ok = upload([&](VkCommandBuffer command)
						{
				VkImageMemoryBarrier barrier = {
					.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
					.srcAccessMask = 0, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
					.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
					.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
					.image = albedo_image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
				};
				vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
					0, 0, nullptr, 0, nullptr, 1, &barrier);
				const VkBufferImageCopy copy = {
					.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = image.extent,
				};
				vkCmdCopyBufferToImage(command, staging, albedo_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
				barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
				barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
				barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
				barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
					0, 0, nullptr, 0, nullptr, 1, &barrier); });
		vmaDestroyBuffer(context.allocator, staging, staging_allocation);
		if (!ok)
			return false;
		const VkImageViewCreateInfo view = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
			.image = albedo_image,
			.viewType = VK_IMAGE_VIEW_TYPE_2D,
			.format = image.format,
			.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
		};
		if (vkCreateImageView(context.device, &view, nullptr, &albedo_view) != VK_SUCCESS)
			return false;
		const VkSamplerCreateInfo sampler = {
			.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
			.magFilter = VK_FILTER_LINEAR,
			.minFilter = VK_FILTER_LINEAR,
			.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
			.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
			.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
			.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
			.maxLod = 0.0f,
		};
		if (vkCreateSampler(context.device, &sampler, nullptr, &albedo_sampler) != VK_SUCCESS)
			return false;
		std::cout << "Albedo loaded: " << texture_path << " (" << texture_width << "x" << texture_height << ")\n";
		return true;
	}

	// Одна текстура глубины для записи и последующего сравнения в шейдере.
	bool create_shadow_map()
	{
		auto &context = graphics::internal::context;
		constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		constexpr VkFormat candidates[] = {VK_FORMAT_D32_SFLOAT, VK_FORMAT_D16_UNORM};
		for (const VkFormat candidate : candidates)
		{
			VkImageFormatProperties properties{};
			const VkResult result = vkGetPhysicalDeviceImageFormatProperties(
				context.physical_device, candidate, VK_IMAGE_TYPE_2D, VK_IMAGE_TILING_OPTIMAL, usage, 0, &properties);
			if (result == VK_SUCCESS && properties.maxExtent.width >= shadow_map_size && properties.maxExtent.height >= shadow_map_size)
			{
				shadow_map.format = candidate;
				break;
			}
		}
		if (shadow_map.format == VK_FORMAT_UNDEFINED)
		{
			std::cerr << "No supported sampled depth format for the shadow map\n";
			return false;
		}
		const VkImageCreateInfo image = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
			.imageType = VK_IMAGE_TYPE_2D,
			.format = shadow_map.format,
			.extent = {shadow_extent.width, shadow_extent.height, 1},
			.mipLevels = 1,
			.arrayLayers = 1,
			.samples = VK_SAMPLE_COUNT_1_BIT,
			.tiling = VK_IMAGE_TILING_OPTIMAL,
			.usage = usage,
			.sharingMode = VK_SHARING_MODE_EXCLUSIVE,
			.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
		};
		const VmaAllocationCreateInfo memory = {
			.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
			.requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
		};
		if (vmaCreateImage(context.allocator, &image, &memory, &shadow_map.image, &shadow_map.allocation, nullptr) != VK_SUCCESS)
			return false;
		const VkImageViewCreateInfo view = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
			.image = shadow_map.image,
			.viewType = VK_IMAGE_VIEW_TYPE_2D,
			.format = shadow_map.format,
			.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
		};
		if (vkCreateImageView(context.device, &view, nullptr, &shadow_map.view) != VK_SUCCESS)
			return false;

		const VkSamplerCreateInfo sampler = {
			.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
			.magFilter = VK_FILTER_NEAREST,
			.minFilter = VK_FILTER_NEAREST,
			.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
			.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
			.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
			.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
			.compareEnable = VK_TRUE,
			.compareOp = VK_COMPARE_OP_LESS,
			.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE,
		};
		if (vkCreateSampler(context.device, &sampler, nullptr, &shadow_map.sampler) != VK_SUCCESS)
			return false;
		return true;
	}

	// Общий набор дескрипторов для UBO, альбедо и карты глубины.
	bool initialize()
	{
		auto &context = graphics::internal::context;
		const VkCommandPoolCreateInfo pool = {
			.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
			.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT,
			.queueFamilyIndex = context.graphics_queue_index,
		};
		if (vkCreateCommandPool(context.device, &pool, nullptr, &upload_pool) != VK_SUCCESS)
			return false;
		if (!create_gpu_buffer(scene_vertices.data(), sizeof(scene_vertices), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, vertex_buffer, vertex_allocation) ||
			!create_gpu_buffer(indices.data(), sizeof(indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, index_buffer, index_allocation) ||
			!create_gpu_buffer(edge_indices.data(), sizeof(edge_indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, edge_buffer, edge_allocation) ||
			!create_texture() || !create_shadow_map())
			return false;

		VkPhysicalDeviceProperties properties{};
		vkGetPhysicalDeviceProperties(context.physical_device, &properties);
		const auto alignment = properties.limits.minUniformBufferOffsetAlignment;
		uniform_stride = (sizeof(ModelUniforms) + alignment - 1) / alignment * alignment;
		if (sizeof(ModelUniforms) > properties.limits.maxUniformBufferRange ||
			uniform_stride * uniform_count > std::numeric_limits<uint32_t>::max())
			return false;
		const std::vector<char> empty(static_cast<size_t>(uniform_stride * uniform_count), 0);
		if (!create_host_buffer(empty.data(), empty.size(), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, scene_buffer, scene_allocation))
			return false;
		VmaAllocationInfo memory{};
		vmaGetAllocationInfo(context.allocator, scene_allocation, &memory);
		scene_mapped_data = memory.pMappedData;

		const VkDescriptorSetLayoutBinding bindings[] = {
			{.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT},
			{.binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
			{.binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1, .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT},
		};
		const VkDescriptorSetLayoutCreateInfo layout = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
			.bindingCount = static_cast<uint32_t>(std::size(bindings)),
			.pBindings = bindings,
		};
		if (vkCreateDescriptorSetLayout(context.device, &layout, nullptr, &descriptor_set_layout) != VK_SUCCESS)
			return false;
		const VkDescriptorPoolSize sizes[] = {
			{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1},
			{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2},
		};
		const VkDescriptorPoolCreateInfo descriptor_pool_info = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
			.maxSets = 1,
			.poolSizeCount = 2,
			.pPoolSizes = sizes,
		};
		if (vkCreateDescriptorPool(context.device, &descriptor_pool_info, nullptr, &descriptor_pool) != VK_SUCCESS)
			return false;
		const VkDescriptorSetAllocateInfo allocate = {
			.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
			.descriptorPool = descriptor_pool,
			.descriptorSetCount = 1,
			.pSetLayouts = &descriptor_set_layout,
		};
		if (vkAllocateDescriptorSets(context.device, &allocate, &descriptor_set) != VK_SUCCESS)
			return false;
		const VkDescriptorBufferInfo buffer_info = {.buffer = scene_buffer, .offset = 0, .range = sizeof(ModelUniforms)};
		const VkDescriptorImageInfo image_info = {
			.sampler = albedo_sampler,
			.imageView = albedo_view,
			.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		};
		const VkDescriptorImageInfo shadow_info = {
			.sampler = shadow_map.sampler,
			.imageView = shadow_map.view,
			.imageLayout = shadow_read_layout,
		};
		const VkWriteDescriptorSet writes[] = {
			{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = descriptor_set, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .pBufferInfo = &buffer_info},
			{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = descriptor_set, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &image_info},
			{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = descriptor_set, .dstBinding = 2, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &shadow_info},
		};
		vkUpdateDescriptorSets(context.device, static_cast<uint32_t>(std::size(writes)), writes, 0, nullptr);
		std::cout << "Dynamic UBO: record=" << sizeof(ModelUniforms) << ", alignment=" << alignment
				  << ", stride=" << uniform_stride << ", models=" << model_count << ", scene descriptor sets=1\n";
		return create_pipeline();
	}

	// Освобождает ресурсы сцены.
	void shutdown()
	{
		auto &context = graphics::internal::context;

		vkQueueWaitIdle(context.graphics_queue);
		vkDestroyPipeline(context.device, shadow_map.pipeline, nullptr);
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
		vkDestroySampler(context.device, shadow_map.sampler, nullptr);
		vkDestroyImageView(context.device, shadow_map.view, nullptr);
		if (shadow_map.image)
			vmaDestroyImage(context.allocator, shadow_map.image, shadow_map.allocation);
		shadow_map = {};
		vkDestroySampler(context.device, albedo_sampler, nullptr);
		vkDestroyImageView(context.device, albedo_view, nullptr);
		if (albedo_image)
			vmaDestroyImage(context.allocator, albedo_image, albedo_allocation);
		albedo_sampler = VK_NULL_HANDLE;
		albedo_view = VK_NULL_HANDLE;
		albedo_image = VK_NULL_HANDLE;
		albedo_allocation = nullptr;
		vkDestroyCommandPool(context.device, upload_pool, nullptr);
		upload_pool = VK_NULL_HANDLE;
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
		ImGui::SetNextWindowPos(ImVec2(16, 16), ImGuiCond_Once);
		const auto display = ImGui::GetIO().DisplaySize;
		ImGui::SetNextWindowSize(ImVec2(std::min(460.0f, display.x - 32.0f),
										std::max(160.0f, std::min(680.0f, display.y - 32.0f))),
								 ImGuiCond_Once);
		ImGui::Begin("Lab 4 - Shadow mapping", nullptr, 0);
		ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
		ImGui::TextUnformatted("Variant 2 - Octahedron and floor");
		ImGui::Text("Texture: %s (%d x %d)", texture_path, texture_width, texture_height);
		if (ImGui::CollapsingHeader("Shadows", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat("Coverage width", &shadow_coverage, 1.0f, 16.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("Width of the light's projection. Small values clip the shadow on the floor.");
			ImGui::SliderFloat("Depth bias", &shadow_depth_bias, 0.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SetItemTooltip("Slope-scaled depth offset when writing the shadow map.");
		}
		if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::SliderFloat3("Orbit center XYZ", camera_target, -4.0f, 4.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderFloat("Camera distance", &camera_distance, 2.0f, 12.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderAngle("Orbit left/right", &camera_yaw, -180.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderAngle("Orbit up/down", &camera_pitch, -89.0f, 89.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
			ImGui::SliderFloat("FOV (degrees)", &fov_degrees, 25.0f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
		}
		ImGui::Checkbox("Show octahedron edges", &show_edges);
		if (ImGui::CollapsingHeader("Octahedron rotation", ImGuiTreeNodeFlags_DefaultOpen))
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
			model_rotation_y = std::remainder(model_rotation_y + rotation_speed * 3.14159265f / 180.0f * ImGui::GetIO().DeltaTime, 2.0f * 3.14159265f);
		if (ImGui::CollapsingHeader("Directional light"))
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
		if (ImGui::CollapsingHeader("Material and ambient"))
		{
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
			camera_distance = 6.5f;
			camera_yaw = 0.0f;
			camera_pitch = default_camera_pitch;
			fov_degrees = 45.0f;
		}
		const float cos_pitch = std::cos(camera_pitch);
		camera_position[0] = camera_target[0] + std::sin(camera_yaw) * cos_pitch * camera_distance;
		camera_position[1] = camera_target[1] + std::sin(camera_pitch) * camera_distance;
		camera_position[2] = camera_target[2] - std::cos(camera_yaw) * cos_pitch * camera_distance;
		ImGui::PopItemWidth();
		ImGui::End();
	}

	void draw_model(VkCommandBuffer command, uint32_t slot, uint32_t count, uint32_t first_index)
	{
		const uint32_t dynamic_offset = static_cast<uint32_t>(slot * uniform_stride);
		vkCmdBindDescriptorSets(command, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout,
								0, 1, &descriptor_set, 1, &dynamic_offset);
		vkCmdDrawIndexed(command, count, 1, first_index, 0, 0);
	}

	void draw_surfaces(VkCommandBuffer command, bool include_floor)
	{
		vkCmdBindIndexBuffer(command, index_buffer, 0, VK_INDEX_TYPE_UINT32);
		draw_model(command, octahedron_slot, static_cast<uint32_t>(face_indices.size()), 0);
		if (include_floor)
			draw_model(command, floor_slot, static_cast<uint32_t>(floor_indices.size()), static_cast<uint32_t>(face_indices.size()));
	}

	// Сначала записываем глубину со стороны солнца.
	void render_shadow_map(VkCommandBuffer command)
	{
		constexpr VkImageLayout depth_layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		constexpr VkPipelineStageFlags depth_stages =
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
		constexpr VkAccessFlags depth_access =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		VkImageMemoryBarrier barrier = {
			.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
			.srcAccessMask = shadow_map.has_read_layout ? VkAccessFlags{VK_ACCESS_SHADER_READ_BIT} : 0u,
			.dstAccessMask = depth_access,
			.oldLayout = shadow_map.has_read_layout ? shadow_read_layout : VK_IMAGE_LAYOUT_UNDEFINED,
			.newLayout = depth_layout,
			.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
			.image = shadow_map.image,
			.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1},
		};
		const VkPipelineStageFlags previous_stage =
			shadow_map.has_read_layout ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
		vkCmdPipelineBarrier(command, previous_stage, depth_stages, 0, 0, nullptr, 0, nullptr, 1, &barrier);

		const VkRect2D area{.offset = {0, 0}, .extent = shadow_extent};
		const VkRenderingAttachmentInfo attachment = {
			.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO,
			.imageView = shadow_map.view,
			.imageLayout = depth_layout,
			.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
			.storeOp = VK_ATTACHMENT_STORE_OP_STORE,
			.clearValue = {.depthStencil = {1.0f, 0}},
		};
		const VkRenderingInfo rendering = {
			.sType = VK_STRUCTURE_TYPE_RENDERING_INFO,
			.renderArea = area,
			.layerCount = 1,
			.pDepthAttachment = &attachment,
		};
		const VkViewport viewport{
			.width = static_cast<float>(shadow_extent.width),
			.height = static_cast<float>(shadow_extent.height),
			.minDepth = 0.0f,
			.maxDepth = 1.0f,
		};
		vkCmdBeginRendering(command, &rendering);
		vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS, shadow_map.pipeline);
		vkCmdSetViewport(command, 0, 1, &viewport);
		vkCmdSetScissor(command, 0, 1, &area);
		vkCmdSetDepthBias(command, 1.25f, 0.0f, shadow_depth_bias);
		// Лучи сверху освещают верх пола; пол может перекрыть свет только снизу.
		draw_surfaces(command, scene_parameters.light_direction[1] > 0.0f);
		vkCmdEndRendering(command);

		// Делаем записанную глубину доступной фрагментному шейдеру.
		barrier.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
		barrier.oldLayout = depth_layout;
		barrier.newLayout = shadow_read_layout;
		vkCmdPipelineBarrier(command, depth_stages, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
							 0, 0, nullptr, 0, nullptr, 1, &barrier);
		shadow_map.has_read_layout = true;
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

		// Сцена справа от панели управления.
		const float panel_width = context.swapchain_extent.width >= 1000 ? 490.0f : 0.0f;
		const VkViewport viewport = {
			.x = panel_width,
			.y = 0.0f,
			.width = static_cast<float>(context.swapchain_extent.width) - panel_width,
			.height = static_cast<float>(context.swapchain_extent.height),
			.minDepth = 0.0f,
			.maxDepth = 1.0f,
		};
		const VkRect2D scissor = {.offset = {0, 0}, .extent = context.swapchain_extent};

		// prepare() уже дождался fence: CPU может обновить общий UBO.
		std::memcpy(scene_parameters.camera_position, camera_position, sizeof(camera_position));
		// Нижняя вершина касается пола при любом угле поворота.
		const float bottom_extent = std::max(std::abs(std::cos(model_rotation_x)), std::abs(std::sin(model_rotation_x)));
		const ModelUniforms octahedron = {
			.view_data = {camera_yaw, camera_pitch, fov_degrees * 3.14159265f / 180.0f, viewport.width / viewport.height},
			.camera_position = {camera_position[0], camera_position[1], camera_position[2], 1.0f},
			.model_position_scale = {0.0f, floor_height + bottom_extent, 0.0f, 1.0f},
			.model_rotation_flags = {model_rotation_x, model_rotation_y, 0.0f, 0.0f},
			.scene = scene_parameters,
			.light_view_projection = light_matrix(),
		};
		ModelUniforms floor = octahedron;
		floor.model_position_scale[1] = floor_height;
		floor.model_rotation_flags[0] = floor.model_rotation_flags[1] = 0.0f;
		floor.model_rotation_flags[3] = 1.0f;
		std::fill_n(floor.scene.material_specular_shininess, 3, 0.0f);
		ModelUniforms edges = octahedron;
		edges.model_rotation_flags[2] = 1.0f;
		const auto write_uniforms = [&](uint32_t slot, const ModelUniforms &uniforms)
		{
			std::memcpy(static_cast<char *>(scene_mapped_data) + slot * uniform_stride, &uniforms, sizeof(uniforms));
		};
		write_uniforms(octahedron_slot, octahedron);
		write_uniforms(floor_slot, floor);
		if (show_edges)
			write_uniforms(edges_slot, edges);
		if (vmaFlushAllocation(context.allocator, scene_allocation, 0, VK_WHOLE_SIZE) != VK_SUCCESS)
			std::cerr << "Cannot flush dynamic UBO\n";

		const VkDeviceSize offset = 0;
		vkCmdBindVertexBuffers(fd.command_buffer, 0, 1, &vertex_buffer, &offset);
		render_shadow_map(fd.command_buffer);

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

		vkCmdSetViewport(fd.command_buffer, 0, 1, &viewport);
		vkCmdSetScissor(fd.command_buffer, 0, 1, &scissor);

		vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
		draw_surfaces(fd.command_buffer, true);
		if (show_edges)
		{
			vkCmdBindPipeline(fd.command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, edge_pipeline);
			vkCmdBindIndexBuffer(fd.command_buffer, edge_buffer, 0, VK_INDEX_TYPE_UINT32);
			draw_model(fd.command_buffer, edges_slot, static_cast<uint32_t>(edge_indices.size()), 0);
		}

		vkCmdEndRenderPass(fd.command_buffer);

		vkEndCommandBuffer(fd.command_buffer);
	}
}
