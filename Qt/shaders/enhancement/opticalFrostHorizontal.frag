#version 440
#extension GL_GOOGLE_include_directive : enable
#include "opticalCommon.glsl"
layout(binding = 2) uniform sampler2D color;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;

/**
 * 紧凑竖屏歌曲控制面板磨砂模糊：水平高斯趟（输入已预降采样至 1/4 分辨率）。
 * 将 17-tap 高斯（sigma = 4.0 模糊纹理像素）折叠为 9 次双线性采样，
 * 与垂直趟对称，连续覆盖 [-8, +8] 模糊纹理像素，无跳步混叠。
 */
void main() {
    float stepX = 1.0 / max(1.0, float(textureSize(color, 0).x));
    vec3 sum = texture(color, rtUV(v_uv)).rgb * 0.103153;
    const float offsets[4] = float[4](1.476580, 3.445530, 5.414899, 7.384912);
    const float weights[4] = float[4](0.191011, 0.140429, 0.080715, 0.036269);
    for (int i = 0; i < 4; ++i) {
        vec2 delta = vec2(offsets[i] * stepX, 0.0);
        vec2 leftUV = clamp(v_uv - delta, vec2(0.0), vec2(1.0));
        vec2 rightUV = clamp(v_uv + delta, vec2(0.0), vec2(1.0));
        sum += texture(color, rtUV(leftUV)).rgb * weights[i];
        sum += texture(color, rtUV(rightUV)).rgb * weights[i];
    }
    fragColor = vec4(sum, 1.0);
}
