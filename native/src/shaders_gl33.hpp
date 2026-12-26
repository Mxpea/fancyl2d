#pragma once

namespace fl2d::shaders {

inline constexpr const char* kVertCopy = R"glsl(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
out vec2 v_texCoord;
void main() {
    v_texCoord = a_texCoord;
    gl_Position = vec4(a_position, 0.0, 1.0);
}
)glsl";

inline constexpr const char* kFragCopy = R"glsl(#version 330 core
in vec2 v_texCoord;
uniform sampler2D s_texture0;
uniform vec4 u_baseColor;
out vec4 fragColor;
void main() {
    fragColor = texture(s_texture0, v_texCoord) * u_baseColor;
}
)glsl";

inline constexpr const char* kVertSetupMask = R"glsl(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
out vec2 v_texCoord;
out vec4 v_myPos;
uniform mat4 u_clipMatrix;
void main() {
    vec4 pos = u_clipMatrix * vec4(a_position, 0.0, 1.0);
    gl_Position = pos;
    v_myPos = pos;
    v_texCoord = vec2(a_texCoord.x, 1.0 - a_texCoord.y);
}
)glsl";

inline constexpr const char* kFragSetupMask = R"glsl(#version 330 core
in vec2 v_texCoord;
in vec4 v_myPos;
uniform sampler2D s_texture0;
uniform vec4 u_channelFlag;
uniform vec4 u_baseColor;
out vec4 fragColor;
void main() {
    vec2 p = v_myPos.xy / v_myPos.w;
    float isInside =
        step(u_baseColor.x, p.x) *
        step(u_baseColor.y, p.y) *
        step(p.x, u_baseColor.z) *
        step(p.y, u_baseColor.w);
    fragColor = u_channelFlag * texture(s_texture0, v_texCoord).a * isInside;
}
)glsl";

inline constexpr const char* kVertStandard = R"glsl(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
out vec2 v_texCoord;
out vec4 v_clipPos;
uniform mat4 u_matrix;
uniform mat4 u_clipMatrix;
uniform float u_flipV;
void main() {
    vec4 pos = vec4(a_position, 0.0, 1.0);
    gl_Position = u_matrix * pos;
    v_clipPos = u_clipMatrix * pos;
    v_texCoord = vec2(a_texCoord.x, mix(a_texCoord.y, 1.0 - a_texCoord.y, u_flipV));
}
)glsl";

inline constexpr const char* kFragStandard = R"glsl(#version 330 core
in vec2 v_texCoord;
in vec4 v_clipPos;
uniform sampler2D s_texture0;
uniform sampler2D s_texture1;
uniform vec4 u_channelFlag;
uniform vec4 u_baseColor;
uniform vec4 u_multiplyColor;
uniform vec4 u_screenColor;
uniform int u_maskMode;
uniform int u_isPremultiplied;
out vec4 fragColor;
void main() {
    vec4 texColor = texture(s_texture0, v_texCoord);
    texColor.rgb *= u_multiplyColor.rgb;
    if (u_isPremultiplied != 0) {
        texColor.rgb = (texColor.rgb + u_screenColor.rgb * texColor.a) - (texColor.rgb * u_screenColor.rgb);
    } else {
        texColor.rgb = texColor.rgb + u_screenColor.rgb - (texColor.rgb * u_screenColor.rgb);
    }
    vec4 col = texColor * u_baseColor;
    if (u_isPremultiplied == 0) {
        col.rgb *= col.a;
    }
    if (u_maskMode != 0) {
        vec2 maskUv = v_clipPos.xy / v_clipPos.w;
        vec4 clipMask = (1.0 - texture(s_texture1, maskUv)) * u_channelFlag;
        float maskVal = clipMask.r + clipMask.g + clipMask.b + clipMask.a;
        maskVal *= step(0.0, maskUv.x) * step(0.0, maskUv.y) * step(maskUv.x, 1.0) * step(maskUv.y, 1.0);
        if (u_maskMode == 2) {
            maskVal = 1.0 - maskVal;
        }
        col *= maskVal;
    }
    fragColor = col;
}
)glsl";

inline constexpr const char* kVertBlend = R"glsl(#version 330 core
layout(location = 0) in vec2 a_position;
layout(location = 1) in vec2 a_texCoord;
out vec2 v_texCoord;
out vec2 v_blendCoord;
out vec4 v_clipPos;
uniform mat4 u_matrix;
uniform mat4 u_clipMatrix;
uniform float u_flipV;
void main() {
    vec4 pos = vec4(a_position, 0.0, 1.0);
    gl_Position = u_matrix * pos;
    v_clipPos = u_clipMatrix * pos;
    v_texCoord = vec2(a_texCoord.x, mix(a_texCoord.y, 1.0 - a_texCoord.y, u_flipV));
    vec2 ndcPos = gl_Position.xy / gl_Position.w;
    v_blendCoord = ndcPos * 0.5 + 0.5;
}
)glsl";

inline constexpr const char* kFragBlend = R"glsl(#version 330 core
in vec2 v_texCoord;
in vec2 v_blendCoord;
in vec4 v_clipPos;
uniform sampler2D s_texture0;
uniform sampler2D s_texture1;
uniform sampler2D s_blendTexture;
uniform vec4 u_channelFlag;
uniform vec4 u_baseColor;
uniform vec4 u_multiplyColor;
uniform vec4 u_screenColor;
uniform int u_maskMode;
uniform int u_isPremultiplied;
uniform int u_colorBlendMode;
uniform int u_alphaBlendMode;
out vec4 fragColor;

vec4 ConvertPremultipliedToStraight(vec4 source) {
    if (abs(source.a) < 0.00001) {
        source.rgb = vec3(0.0);
    } else {
        source.rgb /= source.a;
    }
    return source;
}

float ColorBurnChannel(float src, float dst) {
    if (abs(dst - 1.0) < 0.000001) return 1.0;
    if (abs(src) < 0.000001) return 0.0;
    return 1.0 - min(1.0, (1.0 - dst) / src);
}

float ColorDodgeChannel(float src, float dst) {
    if (dst <= 0.0) return 0.0;
    if (src == 1.0) return 1.0;
    return min(1.0, dst / (1.0 - src));
}

float OverlayChannel(float src, float dst) {
    float mul = 2.0 * src * dst;
    float scr = 1.0 - 2.0 * (1.0 - src) * (1.0 - dst);
    return dst < 0.5 ? mul : scr;
}

float SoftLightChannel(float src, float dst) {
    if (src <= 0.5) {
        return dst - (1.0 - 2.0 * src) * dst * (1.0 - dst);
    } else if (dst <= 0.25) {
        return dst + (2.0 * src - 1.0) * dst * ((16.0 * dst - 12.0) * dst + 3.0);
    }
    return dst + (2.0 * src - 1.0) * (sqrt(max(dst, 0.0)) - dst);
}

float HardLightChannel(float src, float dst) {
    float mul = 2.0 * src * dst;
    float scr = 1.0 - 2.0 * (1.0 - src) * (1.0 - dst);
    return src < 0.5 ? mul : scr;
}

float LinearLightChannel(float src, float dst) {
    float burn = max(0.0, 2.0 * src + dst - 1.0);
    float dodge = min(1.0, 2.0 * (src - 0.5) + dst);
    return src < 0.5 ? burn : dodge;
}

float Luma(vec3 c) {
    return 0.30 * c.r + 0.59 * c.g + 0.11 * c.b;
}

vec3 ClipColor(vec3 c) {
    float l = Luma(c);
    float maxv = max(c.r, max(c.g, c.b));
    float minv = min(c.r, min(c.g, c.b));
    if (minv < 0.0) {
        c = l + (c - l) * l / (l - minv);
    }
    if (maxv > 1.0) {
        c = l + (c - l) * (1.0 - l) / (maxv - l);
    }
    return c;
}

vec3 SetLuma(vec3 c, float l) {
    return ClipColor(c + (l - Luma(c)));
}

float Saturation(vec3 c) {
    return max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
}

vec3 SetSaturation(vec3 c, float s) {
    float maxv = max(c.r, max(c.g, c.b));
    float minv = min(c.r, min(c.g, c.b));
    float medv = c.r + c.g + c.b - maxv - minv;
    float oMax = minv < maxv ? s : 0.0;
    float oMed = minv < maxv ? (medv - minv) * s / (maxv - minv) : 0.0;
    float oMin = 0.0;
    if (c.r == maxv) {
        return c.b < c.g ? vec3(oMax, oMed, oMin) : vec3(oMax, oMin, oMed);
    } else if (c.g == maxv) {
        return c.r < c.b ? vec3(oMin, oMax, oMed) : vec3(oMed, oMax, oMin);
    } else {
        return c.g < c.r ? vec3(oMed, oMin, oMax) : vec3(oMin, oMed, oMax);
    }
}

vec3 ColorBlend(vec3 src, vec3 dst, int mode) {
    switch (mode) {
        case 1: return min(src + dst, 1.0); // ADD
        case 2: return src + dst;            // ADD_GLOW
        case 3: return min(src, dst);        // DARKEN
        case 4: return src * dst;            // MULTIPLY
        case 5: return vec3(ColorBurnChannel(src.r, dst.r), ColorBurnChannel(src.g, dst.g), ColorBurnChannel(src.b, dst.b));
        case 6: return max(vec3(0.0), src + dst - 1.0); // LINEAR_BURN
        case 7: return max(src, dst);        // LIGHTEN
        case 8: return src + dst - src * dst; // SCREEN
        case 9: return vec3(ColorDodgeChannel(src.r, dst.r), ColorDodgeChannel(src.g, dst.g), ColorDodgeChannel(src.b, dst.b));
        case 10: return vec3(OverlayChannel(src.r, dst.r), OverlayChannel(src.g, dst.g), OverlayChannel(src.b, dst.b));
        case 11: return vec3(SoftLightChannel(src.r, dst.r), SoftLightChannel(src.g, dst.g), SoftLightChannel(src.b, dst.b));
        case 12: return vec3(HardLightChannel(src.r, dst.r), HardLightChannel(src.g, dst.g), HardLightChannel(src.b, dst.b));
        case 13: return vec3(LinearLightChannel(src.r, dst.r), LinearLightChannel(src.g, dst.g), LinearLightChannel(src.b, dst.b));
        case 14: return SetLuma(SetSaturation(src, Saturation(dst)), Luma(dst)); // HUE
        case 15: return SetLuma(src, Luma(dst)); // COLOR
        default: return src; // NORMAL
    }
}

vec4 OverlapRgba(vec3 blended, vec3 srcRgb, vec3 dstRgb, vec3 p) {
    vec3 rgb = blended * p.x + srcRgb * p.y + dstRgb * p.z;
    float a = p.x + p.y + p.z;
    return vec4(rgb, a);
}

vec4 AlphaBlend(vec3 blended, vec4 src, vec4 dst, int mode) {
    vec3 p;
    switch (mode) {
        case 1: // ATOP
            p = vec3(src.a * dst.a, 0.0, dst.a * (1.0 - src.a));
            break;
        case 2: // OUT
            p = vec3(0.0, 0.0, dst.a * (1.0 - src.a));
            break;
        case 3: // CONJOINT_OVER
            p = vec3(min(src.a, dst.a), max(src.a - dst.a, 0.0), max(dst.a - src.a, 0.0));
            break;
        case 4: // DISJOINT_OVER
            p = vec3(max(src.a + dst.a - 1.0, 0.0), min(src.a, 1.0 - dst.a), min(dst.a, 1.0 - src.a));
            break;
        default: // OVER
            p = vec3(src.a * dst.a, src.a * (1.0 - dst.a), dst.a * (1.0 - src.a));
            break;
    }
    return OverlapRgba(blended, src.rgb, dst.rgb, p);
}

void main() {
    vec4 texColor = texture(s_texture0, v_texCoord);
    texColor.rgb *= u_multiplyColor.rgb;
    vec4 colorSource;
    if (u_isPremultiplied != 0) {
        texColor.rgb = (texColor.rgb + u_screenColor.rgb * texColor.a) - (texColor.rgb * u_screenColor.rgb);
        colorSource = ConvertPremultipliedToStraight(texColor * u_baseColor);
    } else {
        texColor.rgb = texColor.rgb + u_screenColor.rgb - (texColor.rgb * u_screenColor.rgb);
        colorSource = texColor * u_baseColor;
    }
    if (u_maskMode != 0) {
        vec2 maskUv = v_clipPos.xy / v_clipPos.w;
        vec4 clipMask = (1.0 - texture(s_texture1, maskUv)) * u_channelFlag;
        float maskVal = clipMask.r + clipMask.g + clipMask.b + clipMask.a;
        maskVal *= step(0.0, maskUv.x) * step(0.0, maskUv.y) * step(maskUv.x, 1.0) * step(maskUv.y, 1.0);
        if (u_maskMode == 2) {
            maskVal = 1.0 - maskVal;
        }
        colorSource.a *= maskVal;
    }
    vec4 colorDestination = ConvertPremultipliedToStraight(texture(s_blendTexture, v_blendCoord));
    fragColor = AlphaBlend(ColorBlend(colorSource.rgb, colorDestination.rgb, u_colorBlendMode), colorSource, colorDestination, u_alphaBlendMode);
}
)glsl";

} // namespace fl2d::shaders
