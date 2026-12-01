#version 450

// Входы и выходы вершинного шейдера.
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 0) out vec3 world_position;
layout(location = 1) out vec3 world_normal;
layout(location = 2) flat out float line_pass;

// Push constants.
layout(push_constant) uniform ViewParameters {
    float aspect;
    float fov_radians;
    float camera_yaw;
    float camera_pitch;
    vec3 camera_position;
    float line_pass;
    float model_rotation_x;
    float model_rotation_y;
} view;

// Поворот позиции и нормали.
vec3 rotate_model(vec3 value)
{
    float cx = cos(view.model_rotation_x);
    float sx = sin(view.model_rotation_x);
    float cy = cos(view.model_rotation_y);
    float sy = sin(view.model_rotation_y);
    vec3 p = vec3(value.x, cx * value.y - sx * value.z, sx * value.y + cx * value.z);
    return vec3(cy * p.x + sy * p.z, p.y, -sy * p.x + cy * p.z);
}

void main()
{

    // Переход в координаты камеры.
    vec3 model_position = rotate_model(in_position);
    vec3 relative = model_position - view.camera_position;
    float cy = cos(view.camera_yaw);
    float sy = sin(view.camera_yaw);
    float cp = cos(view.camera_pitch);
    float sp = sin(view.camera_pitch);
    vec3 right = vec3(cy, 0.0, sy);
    vec3 up = vec3(-sp * sy, cp, sp * cy);
    vec3 forward = vec3(-cp * sy, -sp, cp * cy);
    vec3 p = vec3(dot(relative, right), dot(relative, up), dot(relative, forward));

    // Перспективная проекция.
    const float near_plane = 0.1;
    const float far_plane = 100.0;
    float f = 1.0 / tan(view.fov_radians * 0.5);

    gl_Position = vec4(p.x * f / view.aspect, -p.y * f,
                       far_plane / (far_plane - near_plane) * p.z
                       - far_plane * near_plane / (far_plane - near_plane), p.z);

    if (view.line_pass > 0.5)
        gl_Position.z -= 0.00002 * gl_Position.w;

    world_position = model_position;
    world_normal = normalize(rotate_model(in_normal));
    line_pass = view.line_pass;
}
