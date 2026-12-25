#version 440

layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec2 vUv;
layout(location = 2) in vec3 vRelPos;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform FrameUbo {
    mat4 mvp;
    vec4 lightDirAndBias;
    vec4 tintAndTexFlag;
    vec4 fogColorAndStart;
    vec4 fogParams;
    vec4 chunkOffsetAndMeta;
};

layout(binding = 1) uniform sampler2D uAlbedo;

void main()
{
    vec3 n = normalize(vNormal);
    if (n.z < 0.0) n = -n;
    vec3 lightDir = normalize(lightDirAndBias.xyz);
    float illum = max(0.0, dot(n, lightDir));
    float skyFactor = clamp(n.z, 0.0, 1.0);
    float slopeAo = 0.86 + 0.14 * skyFactor;

    float isFoliage = fogParams.y;
    float isBuildingWall = fogParams.z;
    float isRock = fogParams.w;

    float sunWeight = mix(0.74, 0.68, isFoliage);
    float baseAmb = mix(0.28, 0.38, isFoliage);
    baseAmb = mix(baseAmb, 0.42, isRock);
    baseAmb = mix(baseAmb, 0.50, isBuildingWall);
    float hemiAmb = baseAmb + 0.22 * skyFactor;

    vec3 ambColor = mix(vec3(0.88, 0.94, 1.06), vec3(0.98, 0.98, 1.00), isBuildingWall);
    vec3 sunColor = vec3(1.06, 1.02, 0.96);
    vec3 shade = (hemiAmb * ambColor + illum * sunWeight * sunColor) * slopeAo;

    vec3 albedo = (tintAndTexFlag.w > 0.5)
        ? texture(uAlbedo, vUv).rgb * tintAndTexFlag.rgb
        : tintAndTexFlag.rgb;

    // Subtle macro variation on distant terrain breaks up visible repeating tiles.
    if (chunkOffsetAndMeta.w > 0.5 && tintAndTexFlag.w > 0.5) {
        vec2 macroUv = vec2(vUv.x * 0.23 - vUv.y * 0.17, vUv.x * 0.17 + vUv.y * 0.23);
        vec3 macro = texture(uAlbedo, macroUv).rgb;
        albedo = mix(albedo, macro * tintAndTexFlag.rgb, 0.28);
    }

    vec3 lit = clamp(albedo * shade, 0.0, 1.0);
    float invFogSpan = fogParams.x;
    if (invFogSpan > 0.0) {
        float camDist = length(vRelPos);
        float fogF = clamp((camDist - fogColorAndStart.w) * invFogSpan, 0.0, 1.0);
        lit = mix(lit, fogColorAndStart.rgb, fogF);
    }
    fragColor = vec4(lit, 1.0);
}
