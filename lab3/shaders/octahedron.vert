#version 450

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 0) out vec3 world_position;
layout(location = 1) out vec3 world_normal;
layout(location = 2) out vec2 uv;

layout(set = 0, binding = 0, std140) uniform ModelUniforms {
    vec4 view_data;
    vec4 camera_position;
    vec4 model_position_scale;
    vec4 model_rotation_flags;
    vec4 scene_camera_position;
    vec4 light_direction;
    vec4 light_color_intensity;
    vec4 ambient_color_intensity;
    vec4 material_specular_shininess;
} model;

vec3 rotate_model(vec3 value)
{
    float cx = cos(model.model_rotation_flags.x);
    float sx = sin(model.model_rotation_flags.x);
    float cy = cos(model.model_rotation_flags.y);
    float sy = sin(model.model_rotation_flags.y);
    vec3 p = vec3(value.x, cx * value.y - sx * value.z, sx * value.y + cx * value.z);
    return vec3(cy * p.x + sy * p.z, p.y, -sy * p.x + cy * p.z);
}

void main()
{
    vec3 position = rotate_model(in_position) * model.model_position_scale.w + model.model_position_scale.xyz;
    vec3 relative = position - model.camera_position.xyz;
    float cy = cos(model.view_data.x);
    float sy = sin(model.view_data.x);
    float cp = cos(model.view_data.y);
    float sp = sin(model.view_data.y);
    vec3 right = vec3(cy, 0.0, sy);
    vec3 up = vec3(-sp * sy, cp, sp * cy);
    vec3 forward = vec3(-cp * sy, -sp, cp * cy);
    vec3 p = vec3(dot(relative, right), dot(relative, up), dot(relative, forward));

    const float near_plane = 0.1;
    const float far_plane = 100.0;
    float f = 1.0 / tan(model.view_data.z * 0.5);
    gl_Position = vec4(p.x * f / model.view_data.w, -p.y * f,
                      far_plane / (far_plane - near_plane) * p.z
                      - far_plane * near_plane / (far_plane - near_plane), p.z);
    if (model.model_rotation_flags.z > 0.5)
        gl_Position.z -= 0.00002 * gl_Position.w;
    world_position = position;
    world_normal = normalize(rotate_model(in_normal));
    uv = in_uv;
}
