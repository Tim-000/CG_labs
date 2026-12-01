#version 450

// Входные координаты и цвет вершины
layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_color;
layout(location = 0) out vec3 vertex_color;

// Параметры вида
layout(push_constant) uniform ViewParameters {
    float aspect;
    float rotation_x;
    float rotation_y;
    float line_pass;
    float fov_radians;
} view;

void main()
{

    // Повороты вокруг X/Y и смещение объекта перед камерой.
    float ax = view.rotation_x;
    float ay = view.rotation_y;

    vec3 p = vec3(in_position.x,
                  cos(ax) * in_position.y - sin(ax) * in_position.z,
                  sin(ax) * in_position.y + cos(ax) * in_position.z);
    p = vec3(cos(ay) * p.x + sin(ay) * p.z, p.y,
             -sin(ay) * p.x + cos(ay) * p.z);

    p.z += 4.0;

    // Перспективная проекция
    const float near_plane = 0.1;
    const float far_plane = 100.0;
    float f = 1.0 / tan(view.fov_radians * 0.5);

    gl_Position = vec4(p.x * f / view.aspect, -p.y * f,
                       far_plane / (far_plane - near_plane) * p.z
                       - far_plane * near_plane / (far_plane - near_plane), p.z);

    // Рёбра немного приближаются по глубине и получают тёмный цвет.
    if (view.line_pass > 0.5)
        gl_Position.z -= 0.00002 * gl_Position.w;

    vertex_color = view.line_pass > 0.5 ? vec3(0.025) : in_color;
}
