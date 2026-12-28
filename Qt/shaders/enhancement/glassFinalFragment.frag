#version 440
#extension GL_GOOGLE_include_directive : enable
#include "opticalCommon.glsl"
#include "glassCommon.glsl"
layout(binding = 2) uniform sampler2D color;
layout(binding = 3) uniform sampler2D frostedColor;
layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;
vec4 effect() {
    float theme = g.viewport.z;
    float exposure = mix(0.76, 0.98, theme);
    float frostFade = 0.0;
    float frostTransition = 0.001;
    if (backend.w > 0.5 && backend.y > 0.0 && emissionColor.w > 0.001) {
        frostTransition = max(backend.z, .001);
        frostFade = smoothstep(backend.y - frostTransition, backend.y, v_uv.y) * saturate(emissionColor.w);
        if (frostFade >= 1.0) {
            vec3 frosted = outputColor(aces(texture(frostedColor, rtUV(v_uv)).rgb, exposure));
            float body = smoothstep(backend.y - frostTransition * .35, backend.y + frostTransition, v_uv.y);
            vec3 tint = mix(vec3(.933, .925, .894), vec3(14, 20, 32) / 255.0, theme);
            float grain = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - .5;
            vec3 acrylic = mix(frosted, tint, mix(.46, .82, body)) + grain * .002;
            return vec4(acrylic, 1.0);
        }
    }
    vec2 pixel = 1.0 / vec2(textureSize(color, 0));
    vec2 halfTexel = 0.5 * pixel;
    vec4 source = texture(color, sceneColorUV(v_uv, halfTexel));
    vec3 center = source.rgb;
    float overview = normalParams.y;
    vec3 hdr = center;
    if (overview != 1.0) {
        // 手机布局仅关闭额外扩散，基础半径仍为 1 纹素。保留原除法精度、九点采样顺序和权重。
        float distanceFromFocus = smoothstep(0.05, 0.48, abs(v_uv.y - 0.52));
        float soften = (1.0 - g.clip.z) * (1.0 - g.viewport.w) * (1.0 - backend.w);
        vec2 texel = (1.0 + 6.0 * distanceFromFocus * soften) / vec2(textureSize(color, 0));
        hdr = center * 4.0;
        vec3 neighbors = texture(color, sceneColorUV(v_uv + vec2(texel.x, 0.0), halfTexel)).rgb;
        neighbors += texture(color, sceneColorUV(v_uv - vec2(texel.x, 0.0), halfTexel)).rgb;
        neighbors += texture(color, sceneColorUV(v_uv + vec2(0.0, texel.y), halfTexel)).rgb;
        neighbors += texture(color, sceneColorUV(v_uv - vec2(0.0, texel.y), halfTexel)).rgb;
        hdr += neighbors * 2.0;
        hdr += texture(color, sceneColorUV(v_uv + texel, halfTexel)).rgb;
        hdr += texture(color, sceneColorUV(v_uv - texel, halfTexel)).rgb;
        hdr += texture(color, sceneColorUV(v_uv + vec2(texel.x, -texel.y), halfTexel)).rgb;
        hdr += texture(color, sceneColorUV(v_uv + vec2(-texel.x, texel.y), halfTexel)).rgb;
        hdr /= 16.0;
        // 浏览歌单或命中盘面封面像素时保留原始清晰采样。
        float sharpCover = source.a < 0.0 ? 1.0 : 0.0;
        hdr = mix(hdr, center, max(overview, sharpCover));
    }
    vec3 rgb = outputColor(aces(hdr, exposure));
    float shade = g.clip.z;
    if (g.viewport.w < 0.5 && g.clip.w < 0.5 && backend.w < 0.5) {
        vec3 paper = mix(vec3(222, 219, 215) / 255.0, vec3(14, 20, 32) / 255.0, theme);
        float top = mix(.72 * (1 - saturate(v_uv.y / .50)), .82 * (1 - saturate(v_uv.y / .36)), theme);
        rgb = mix(rgb, mix(vec3(224, 221, 216) / 255.0, paper, theme), top * (1 - shade) * (1.0 - overview));
        float bottom = mix(.72, .84, theme) * (1 - saturate((1 - v_uv.y) / .35));
        rgb = mix(rgb, paper, bottom * (1 - shade) * (1.0 - overview));
        float radius = length((v_uv - vec2(.42, .47)) / vec2(.58, .53)) / sqrt(2.0);
        float darkRadius = length((v_uv - vec2(.48, .48)) / vec2(.58, .53)) / sqrt(2.0);
        float edge = mix(.19 * saturate((radius - .32) / (.85 - .32)),
                         .48 * saturate((darkRadius - .42) / (.90 - .42)), theme);
        rgb = mix(rgb, paper, edge * (1 - shade) * (1.0 - overview));
        float side = v_uv.x < .59   ? mix(0.0, .2, saturate((v_uv.x - .4) / .19))
                     : v_uv.x < .68 ? mix(.2, .92, (v_uv.x - .59) / .09)
                                    : mix(.92, 1.0, (v_uv.x - .68) / .32);
        rgb = mix(rgb, paper, side * shade);
    }
    if (frostFade > 0.0) {
        // 直接读取 1/4 分辨率两趟可分离高斯预模糊纹理，消除稀疏网格采样的条纹混叠。
        vec3 frosted = outputColor(aces(texture(frostedColor, rtUV(v_uv)).rgb, exposure));
        float body = smoothstep(backend.y - frostTransition * .35, backend.y + frostTransition, v_uv.y);
        vec3 tint = mix(vec3(.933, .925, .894), vec3(14, 20, 32) / 255.0, theme);
        float grain = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453) - .5;
        vec3 acrylic = mix(frosted, tint, mix(.46, .82, body)) + grain * .002;
        rgb = mix(rgb, acrylic, frostFade);
    }
    return vec4(rgb, 1.0);
}
void main() {
    fragColor = effect();
}
