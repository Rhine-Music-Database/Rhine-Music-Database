#version 440
#extension GL_GOOGLE_include_directive : enable
#include "opticalCommon.glsl"
layout(binding = 2) uniform sampler2D color;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;

/**
 * 紧凑竖屏歌曲控制面板磨砂模糊：预降采样趟（全分辨率 -> 1/4 分辨率）。
 * 在每个目标 texel 周围取四个双线性中心偏移（±1, ±1 源像素），
 * 完整覆盖 4×4 = 16 个全分辨率像素，消除直接跳步降采样造成的竖直梳状混叠。
 */
void main() {
    vec2 pixel = 1.0 / vec2(textureSize(color, 0));
    vec2 halfTexel = 0.5 * pixel;
    vec3 sum = vec3(0.0);
    sum += texture(color, sceneColorUV(clamp(v_uv + vec2(-pixel.x, -pixel.y), vec2(0.0), vec2(1.0)), halfTexel)).rgb;
    sum += texture(color, sceneColorUV(clamp(v_uv + vec2( pixel.x, -pixel.y), vec2(0.0), vec2(1.0)), halfTexel)).rgb;
    sum += texture(color, sceneColorUV(clamp(v_uv + vec2(-pixel.x,  pixel.y), vec2(0.0), vec2(1.0)), halfTexel)).rgb;
    sum += texture(color, sceneColorUV(clamp(v_uv + vec2( pixel.x,  pixel.y), vec2(0.0), vec2(1.0)), halfTexel)).rgb;
    fragColor = vec4(sum * 0.25, 1.0);
}
