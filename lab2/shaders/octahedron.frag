#version 450

layout(location = 0) in vec3 world_position;
layout(location = 1) in vec3 world_normal;
layout(location = 2) flat in float line_pass;

layout(location = 0) out vec4 out_color;

// Параметры сцены.
layout(set = 0, binding = 0, std140) uniform SceneParameters {
    vec4 camera_position;
    vec4 light_direction;
    vec4 light_color_intensity;
    vec4 ambient_color_intensity;
    vec4 material_albedo;
    vec4 material_specular_shininess;
} scene;

void main()
{
    if (line_pass > 0.5) {
        out_color = vec4(0.025, 0.03, 0.045, 1.0);
        return;
    }

    vec3 ambient = scene.material_albedo.rgb
        * scene.ambient_color_intensity.rgb * scene.ambient_color_intensity.w;
    vec3 light_ray = scene.light_direction.xyz;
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

    vec3 to_camera = scene.camera_position.xyz - world_position;
    vec3 v = to_camera * inversesqrt(max(dot(to_camera, to_camera), 0.000000000001));
    vec3 halfway = l + v;
    float halfway_length_sq = dot(halfway, halfway);
    float specular_factor = halfway_length_sq > 0.000000000001
        ? pow(max(dot(n, halfway * inversesqrt(halfway_length_sq)), 0.0), scene.material_specular_shininess.w)
        : 0.0;

    vec3 diffuse = scene.material_albedo.rgb * scene.light_color_intensity.rgb
        * scene.light_color_intensity.w * diffuse_factor;
    // Плавное затухание блика.
    vec3 specular = scene.material_specular_shininess.rgb * scene.light_color_intensity.rgb
        * scene.light_color_intensity.w * specular_factor * diffuse_factor;

    out_color = vec4(ambient + diffuse + specular, 1.0);
}
