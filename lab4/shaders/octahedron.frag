#version 450
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

layout(location = 0) in vec3 world_position;
layout(location = 1) in vec3 world_normal;
layout(location = 2) in vec2 uv;
layout(location = 3) in vec4 light_clip_position;
layout(location = 0) out vec4 out_color;

layout(set = 0, binding = 1) uniform sampler2D albedo_texture;
layout(set = 0, binding = 2) uniform sampler2DShadow shadow_texture;

float light_visibility(vec3 normal)
{
    if (model.model_rotation_flags.w < 0.5 && model.light_direction.y <= 0.0)
        return 1.0;

    vec3 p = light_clip_position.xyz / light_clip_position.w;
    if (p.z < 0.0 || p.z >= 1.0)
        return 1.0;

    mat3 axes = transpose(mat3(model.light_view_projection));
    vec3 plane = vec3(dot(normal, axes[0]) / dot(axes[0], axes[0]),
                      dot(normal, axes[1]) / dot(axes[1], axes[1]),
                      dot(normal, axes[2]) / dot(axes[2], axes[2]));
    vec2 depth_per_uv = -2.0 * plane.xy / min(plane.z, -0.00001);

    vec2 size = vec2(textureSize(shadow_texture, 0));
    vec2 texel = (p.xy * 0.5 + 0.5) * size - 0.5;
    vec2 base = floor(texel);
    vec2 fraction = fract(texel);
    float reference = p.z - 0.00002;
    float visibility = 0.0;
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 2; ++x) {
            vec2 tap = vec2(x, y);
            vec2 uv = (base + tap + 0.5) / size;
            float depth = clamp(reference + dot(depth_per_uv, (tap - fraction) / size), 0.0, 0.99999);
            vec2 weight = mix(1.0 - fraction, fraction, tap);
            visibility += weight.x * weight.y * textureLod(shadow_texture, vec3(uv, depth), 0.0);
        }
    }
    return visibility;
}

void main()
{
    if (model.model_rotation_flags.z > 0.5) {
        out_color = vec4(0.025, 0.03, 0.045, 1.0);
        return;
    }

    vec3 albedo = vec3(0.26, 0.29, 0.34);
    if (model.model_rotation_flags.w < 0.5)
        albedo = texture(albedo_texture, uv).rgb;
    vec3 ambient = albedo * model.ambient_color_intensity.rgb * model.ambient_color_intensity.w;
    vec3 light_ray = model.light_direction.xyz;
    float light_length = length(light_ray);
    if (light_length <= 0.00000001) {
        out_color = vec4(ambient, 1.0);
        return;
    }
    vec3 n = normalize(world_normal);
    vec3 l = -light_ray / light_length;
    float diffuse_factor = max(dot(n, l), 0.0);
    if (diffuse_factor <= 0.0001) {
        out_color = vec4(ambient, 1.0);
        return;
    }

    vec3 to_camera = model.camera_position.xyz - world_position;
    vec3 v = to_camera * inversesqrt(max(dot(to_camera, to_camera), 0.000000000001));
    vec3 halfway = l + v;
    float halfway_length_sq = dot(halfway, halfway);
    float specular_factor = halfway_length_sq > 0.000000000001
        ? pow(max(dot(n, halfway * inversesqrt(halfway_length_sq)), 0.0), model.material_specular_shininess.w)
        : 0.0;
    vec3 radiance = model.light_color_intensity.rgb * model.light_color_intensity.w;
    vec3 diffuse = albedo * radiance * diffuse_factor;
    vec3 specular = model.material_specular_shininess.rgb * radiance * specular_factor * diffuse_factor;
    out_color = vec4(ambient + light_visibility(n) * (diffuse + specular), 1.0);
}
