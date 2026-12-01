#version 450

layout(location = 0) in vec3 world_position;
layout(location = 1) in vec3 world_normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec4 out_color;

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
layout(set = 0, binding = 1) uniform sampler2D albedo_texture;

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
    if (diffuse_factor <= 0.0) {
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
    out_color = vec4(ambient + diffuse + specular, 1.0);
}
