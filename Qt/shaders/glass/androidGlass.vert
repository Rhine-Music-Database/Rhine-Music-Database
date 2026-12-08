#version 440

layout(location = 0) out vec2 v_uv;
layout(std140, binding = 0) uniform GlassBlock {
    mat4 correction;
};

void main() {
    int id = gl_VertexIndex;
    vec2 p = vec2(id == 2 ? 3.0 : -1.0, id == 1 ? 3.0 : -1.0);
    gl_Position = correction * vec4(p, 0.0, 1.0);
    v_uv = vec2((p.x + 1.0) * .5, 1.0 - (p.y + 1.0) * .5);
}
