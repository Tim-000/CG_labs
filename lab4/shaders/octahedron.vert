#version 450
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 0) out vec3 world_position;
layout(location = 1) out vec3 world_normal;
layout(location = 2) out vec2 uv;
layout(location = 3) out vec4 light_clip_position;

void main()
{
    vec3 position = model_to_world(in_position);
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
    light_clip_position = model.light_view_projection * vec4(position, 1.0);
}
