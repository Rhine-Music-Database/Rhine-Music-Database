#version 440
#extension GL_GOOGLE_include_directive : enable
#include "opticalCommon.glsl"
layout(binding = 2) uniform sampler2D color;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;

/**
 * 紧凑竖屏歌曲控制面板磨砂模糊：第二趟（垂直方向，1/4 分辨率）。
 * 与水平趟共用同一组 17-tap 折叠双线性高斯权重，输出平滑的预模糊场景纹理。
 */
void main() {
    float stepY = 1.0 / max(1.0, float(textureSize(color, 0).y));
    vec3 sum = texture(color, rtUV(v_uv)).rgb * 0.103153;
    const float offsets[4] = float[4](1.476580, 3.445530, 5.414899, 7.384912);
    const float weights[4] = float[4](0.191011, 0.140429, 0.080715, 0.036269);
    for (int i = 0; i < 4; ++i) {
        vec2 delta = vec2(0.0, offsets[i] * stepY);
        vec2 upUV = clamp(v_uv - delta, vec2(0.0), vec2(1.0));
        vec2 downUV = clamp(v_uv + delta, vec2(0.0), vec2(1.0));
        sum += texture(color, rtUV(upUV)).rgb * weights[i];
        sum += texture(color, rtUV(downUV)).rgb * weights[i];
    }
    fragColor = vec4(sum, 1.0);
}
