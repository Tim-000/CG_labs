#version 450

// Интерполированный цвет из вершинного шейдера.
layout(location = 0) in vec3 vertex_color;

layout(location = 0) out vec4 out_color;

void main()
{
    out_color = vec4(vertex_color, 1.0);
}
