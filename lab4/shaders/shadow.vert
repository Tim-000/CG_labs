#version 450
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

layout(location = 0) in vec3 in_position;

void main()
{
    gl_Position = model.light_view_projection * vec4(model_to_world(in_position), 1.0);
}
