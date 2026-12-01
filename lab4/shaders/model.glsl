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
    mat4 light_view_projection;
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

vec3 model_to_world(vec3 position)
{
    return rotate_model(position) * model.model_position_scale.w + model.model_position_scale.xyz;
}
