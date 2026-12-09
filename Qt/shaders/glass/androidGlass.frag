#version 440

// 移植自 third_party/liquidglass/core/shaders/liquidglass.frag (MIT, v0.5.0)。
// 用途：Android FullMode 播放条和底栏的真实液态玻璃背景。
// 输入适配：上游形状走 RGBA32F 纹理 + tile culling；Rhine 场景最多 4 个面，
// 直接用 uniform vec4 数组承载，逻辑不变。背景纹理由 QML ShaderEffectSource 提供。

layout(std140, binding = 0) uniform GlassBlock {
    mat4 correction;
    vec4 u_res;          // xy = physical pixel size; z = dpr; w = 保留
    vec4 u_params0;      // x = IOR, y = thickness, z = bevel, w = dispersion
    vec4 u_params1;      // x = blur, y = spec, z = absorb, w = merge
    vec4 u_light;        // xy = -1..1; z = shadowK; w = shadowOff
    vec4 u_pass;         // x = transparent; y = specMul; z = thickMul; w = extraLod
    vec4 u_background;   // x = lyrics opacity; y = HUD backdrop opacity
    vec4 u_shapes[4];    // 逐面：xy = center px, zw = half size px
    vec4 u_meta[4];      // 逐面：x = corner radius, y = reach, z = active, w = 拖尾距离
    vec4 u_tints[4];     // 逐面：rgb + 强度
};

layout(binding = 1) uniform sampler2D uBg;
layout(binding = 2) uniform sampler2D uBgOverlay;

layout(location = 0) in vec2 v_uv;
layout(location = 0) out vec4 fragColor;

const int kMaxShapes = 4;

float sdRR(vec2 p, vec2 b, float r) {
    vec2 q = abs(p) - b + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}

float smin(float a, float b, float k) {
    float h = max(k - abs(a - b), 0.0) / k;
    return min(a, b) - h * h * k * 0.25;
}

vec4 shp(int i, int k) {
    // 上游 tail 静止时等于形状中心；当前没有拖尾形状，直接用中心，否则
    // sdDrop 会把远离原点的面当成完全拉伸的液滴。
    // Android 面当前都是静态矩形：尾点等于中心，bevel/thick 固定为 1。
    // 拖尾与逐面材质以后接入时再扩展 uniforms。
    return k == 0 ? u_shapes[i] : k == 1 ? vec4(u_shapes[i].xy, 1.0, 1.0) : k == 2
               ? vec4(u_meta[i].x, u_meta[i].y, u_meta[i].z, u_meta[i].w)
               : u_tints[i];
}

float sdDrop(vec2 p, int i) {
    vec4 r = shp(i, 0);
    vec4 mt = shp(i, 2);
    // 静态面：tail 与 head 重合，drop 退化为普通圆角矩形。
    vec2 d = r.xy - shp(i, 1).xy;
    float len = length(d);
    float m = clamp(len / max(mt.y, 1.0), 0.0, 1.0);
    vec2 u = len > 1e-3 ? d / len : vec2(1.0, 0.0);
    vec2 q = p - (r.xy - u * (0.30 * len));
    float a = dot(q, u), b = dot(q, vec2(-u.y, u.x));
    float hl = max(abs(u.x) * r.z + abs(u.y) * r.w, 1.0);
    float sS = 1.0 + 0.45 * m;
    float rear = pow(clamp(-a / (hl * 1.2), 0.0, 1.0), 1.6);
    float taper = 1.0 + 1.8 * m * rear;
    float a2 = a / sS, b2 = b * sqrt(sS) * taper;
    vec2 p2 = vec2(a2 * u.x - b2 * u.y, a2 * u.y + b2 * u.x);
    float rr = mix(min(mt.x, min(r.z, r.w)), min(r.z, r.w), clamp(m * 1.2, 0.0, 1.0));
    return sdRR(p2, r.zw, rr) / (1.0 + 0.7 * 1.8 * m * rear);
}

float gMin;
vec4 gTint;
vec2 gMat;

float sdAll(vec2 p) {
    float d = 1e5, bm = 1e5;
    vec4 bt = vec4(0.0);
    vec2 bmat = vec2(1.0);
    for (int k = 0; k < kMaxShapes; ++k) {
        vec4 mt = shp(k, 2);
        if (mt.z < 0.5) continue;
        vec4 r = shp(k, 0);
        float bd = length(max(abs(p - r.xy) - r.zw, 0.0));
        if (bd > d + max(u_params1.w, 0.5)) continue;
        float di = sdDrop(p, k);
        if (di < d) {
            bm = min(r.z, r.w);
            bt = shp(k, 3);
            bmat = shp(k, 1).zw;
        }
        d = smin(d, di, max(u_params1.w, 0.5));
    }
    gMin = bm;
    gTint = bt;
    gMat = bmat;
    return d;
}

vec3 bgAt(vec2 px, float lod) {
    vec2 uv = clamp(px / u_res.xy, vec2(0.001), vec2(0.999));
    vec3 scene = textureLod(uBg, uv, lod).rgb;
    float lyricsOpacity = u_background.x;
    if (lyricsOpacity > 0.0) {
        vec4 lyrics = textureLod(uBgOverlay, uv, lod);
        scene = lyrics.rgb * lyricsOpacity + scene * (1.0 - lyrics.a * lyricsOpacity);
    }
    return scene;
}

vec2 refractOffset(float ior, vec3 Nn, float t, float dist, out float tir) {
    vec3 R = refract(vec3(0.0, 0.0, -1.0), Nn, 1.0 / ior);
    vec2 inner = R.xy / max(-R.z, 0.08) * t;
    float s = ior * length(R.xy);
    tir = step(0.985, s);
    s = min(s, 0.985);
    vec3 O = vec3(R.xy * ior, -sqrt(1.0 - s * s));
    vec2 outer = O.xy / (-O.z) * dist;
    return inner + outer;
}

void main() {
    float dpr = u_res.z;
    vec2 px = v_uv * u_res.xy;
    vec3 col = bgAt(px, 0.0);
    float lum = clamp(dot(bgAt(px, 6.0), vec3(0.299, 0.587, 0.114)), 0.0, 1.0);
    float d = sdAll(px);
    float halfMin = gMin;
    vec4 tint = gTint;
    vec2 gm = gMat;
    bool clearIn = gm.x < 0.0;
    gm.x = abs(gm.x);
    float shA = 0.0, glassM = 0.0;
    vec3 glassC = vec3(0.0);

    if (d > 0.0 && d < (90.0 + u_light.w * 2.0) * dpr) {
        float ds = sdAll(px - vec2(0.0, u_light.w * dpr));
        float sh = exp(-max(ds, 0.0) / ((10.0 + u_light.z * 0.5) * dpr)) * u_light.z * mix(1.0, 0.25, lum);
        shA = sh;
        float dc = sdAll(px - vec2(0.0, u_light.w * 1.9 * dpr)) + 7.0 * dpr;
        float caus = exp(-abs(dc) / (26.0 * dpr)) * 0.2;
        col *= 1.0 - sh;
        col += vec3(0.38, 0.72, 1.0) * caus * (0.35 + sh) * (1.0 - 0.7 * lum);
    }

    if (d < 1.5 * dpr) {
        float zR = min(u_params0.z * gm.x * dpr, halfMin * 0.5);
        float depth = max(-d, 0.0);
        float e = 1.0;
        vec2 g = vec2(sdAll(px + vec2(e, 0.0)) - sdAll(px - vec2(e, 0.0)),
                      sdAll(px + vec2(0.0, e)) - sdAll(px - vec2(0.0, e)));
        g = normalize(g + 1e-6);

        float dd = clamp(depth, 0.0, zR);
        float h = sqrt(max(dd * (2.0 * zR - dd), 0.0));
        float dh = dd >= zR ? 0.0 : min((zR - dd) / sqrt(max(dd * (2.0 * zR - dd), 1.0)), 9.0);
        vec3 Nn = normalize(vec3(g * dh, 1.0));

        float th = u_params0.y * abs(gm.y) * u_pass.z;
        float t = (0.25 * zR + h) * th / max(zR, 1.0) * dpr;
        float dist = 1.15 * th * dpr;

        float tirR, tirG, tirB;
        vec2 oR = refractOffset(u_params0.x - u_params0.w, Nn, t, dist, tirR);
        vec2 oG = refractOffset(u_params0.x, Nn, t, dist, tirG);
        vec2 oB = refractOffset(u_params0.x + u_params0.w, Nn, t, dist, tirB);

        float hz = h / max(zR, 1.0);
        float lod = clearIn ? u_pass.w * 0.3 + (1.0 - hz) * u_params1.x * 0.9
                            : u_params1.x + u_pass.w + hz * u_params1.x * 0.6;
        float k = (0.6 + lod) * dpr;
        vec2 pr = px + oR, pg = px + oG, pb = px + oB;
        vec3 tr = vec3(
            (bgAt(pr, lod).r * 2.0 + bgAt(pr + vec2(k, 0.0), lod).r + bgAt(pr - vec2(k, 0.0), lod).r +
             bgAt(pr + vec2(0.0, k), lod).r + bgAt(pr - vec2(0.0, k), lod).r) / 6.0,
            (bgAt(pg, lod).g * 2.0 + bgAt(pg + vec2(k, 0.0), lod).g + bgAt(pg - vec2(k, 0.0), lod).g +
             bgAt(pg + vec2(0.0, k), lod).g + bgAt(pg - vec2(0.0, k), lod).g) / 6.0,
            (bgAt(pb, lod).b * 2.0 + bgAt(pb + vec2(k, 0.0), lod).b + bgAt(pb - vec2(k, 0.0), lod).b +
             bgAt(pb + vec2(0.0, k), lod).b + bgAt(pb - vec2(0.0, k), lod).b) / 6.0);

        float path = t / max(abs(refract(vec3(0.0, 0.0, -1.0), Nn, 1.0 / u_params0.x).z), 0.1) / dpr;
        tr *= exp(-u_params1.z * path * vec3(0.0042, 0.0036, 0.0030) * (1.0 - 0.7 * lum));
        tr = mix(tr, tr * vec3(0.98, 0.99, 1.02), 0.6);
        tr *= mix(1.0, 0.93, lum);
        tr = mix(tr, tint.rgb * (0.5 + 0.5 * dot(tr, vec3(0.3333))), tint.a);

        float cosT = clamp(Nn.z, 0.0, 1.0);
        float F = 0.04 + 0.96 * pow(1.0 - cosT, 5.0);
        vec3 env = mix(vec3(0.05, 0.08, 0.14), vec3(0.78, 0.9, 1.0), clamp(Nn.y * -0.5 + 0.5, 0.0, 1.0));
        env += vec3(0.10, 0.06, 0.16) * clamp(Nn.x * 0.5 + 0.5, 0.0, 1.0);
        vec3 refl = env * F * 1.55 * mix(1.0, 0.4, lum);

        float tir = max(max(tirR, tirG), tirB);
        vec3 tirGlow = vec3(0.75, 0.9, 1.0) * pow(1.0 - cosT, 3.0) * 0.6 * (0.4 + 0.6 * tir) * mix(1.0, 0.35, lum);

        vec3 V = vec3(0.0, 0.0, 1.0);
        vec3 L1 = normalize(vec3(-0.55 + u_light.x * 0.5, -0.65 + u_light.y * 0.5, 0.75));
        vec3 L2 = normalize(vec3(0.60 - u_light.x * 0.3, 0.55 - u_light.y * 0.3, 0.55));
        float s1 = pow(max(dot(Nn, normalize(L1 + V)), 0.0), 160.0);
        float s2 = pow(max(dot(Nn, normalize(L2 + V)), 0.0), 110.0) * 0.5;
        vec3 spec = vec3(1.0) * (s1 + s2) * u_params1.y * u_pass.y * 1.3;

        vec3 glass = tr * (1.0 - F * 0.9) + refl + tirGlow + spec;
        if (any(isnan(glass)) || any(isinf(glass))) glass = col;
        glass = clamp(glass, 0.0, 1.0);

        float edge = smoothstep(2.0 * dpr, 0.0, depth) * smoothstep(-1.5 * dpr, 0.0, -d);
        float topBias = clamp(dot(g, vec2(-0.6, -0.8)) * 0.5 + 0.5, 0.0, 1.0);
        glass += vec3(max(1.0 - 1.6 * lum, -0.28)) * edge * (0.2 + 0.6 * topBias) * 0.8;
        glass = clamp(glass, 0.0, 1.0);

        float m = 1.0 - smoothstep(-0.8 * dpr, 1.2 * dpr, d);
        float ringA = gm.y < 0.0 ? 1.0 - smoothstep(zR * 0.55, zR * 1.2, depth) : 1.0;
        m *= ringA;
        glassC = glass;
        glassM = m;
        col = mix(col, glass, m);
    }

    if (u_pass.x > 0.5) {
        float a = glassM + shA * (1.0 - glassM);
        fragColor = vec4(glassC * glassM, a);
    } else {
        fragColor = vec4(col, 1.0);
    }
}
