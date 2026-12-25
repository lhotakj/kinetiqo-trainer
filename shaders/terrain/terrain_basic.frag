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
    vec3 viewDir = normalize(-vRelPos);
    vec3 halfVec = normalize(lightDir + viewDir);
    float ndotl = max(0.0, dot(n, lightDir));
    float ndoth = max(0.0, dot(n, halfVec));
    float ndotv = max(0.0, dot(n, viewDir));
    float skyFactor = clamp(n.z, 0.0, 1.0);
    float slopeAo = 0.86 + 0.14 * skyFactor;

    float isFoliage = fogParams.y;
    float isBuildingWall = fogParams.z;
    float isRock = fogParams.w;
    float matKind = chunkOffsetAndMeta.w; // 1=terrain, 2=water, 3=roof, 4=road

    float sunWeight = mix(0.74, 0.68, isFoliage);
    float baseAmb = mix(0.28, 0.38, isFoliage);
    baseAmb = mix(baseAmb, 0.42, isRock);
    baseAmb = mix(baseAmb, 0.50, isBuildingWall);
    float hemiAmb = baseAmb + 0.22 * skyFactor;

    vec3 ambColor = mix(vec3(0.88, 0.94, 1.06), vec3(0.98, 0.98, 1.00), isBuildingWall);
    vec3 sunColor = vec3(1.06, 1.02, 0.96);
    vec3 shade = (hemiAmb * ambColor + ndotl * sunWeight * sunColor) * slopeAo;

    // Subtle sunlit leaf translucency when riding toward the sun.
    if (isFoliage > 0.5) {
        float backLight = pow(max(0.0, dot(-viewDir, lightDir)), 3.0);
        shade += vec3(0.26, 0.30, 0.12) * backLight;
    }

    vec3 albedo = (tintAndTexFlag.w > 0.5)
        ? texture(uAlbedo, vUv).rgb * tintAndTexFlag.rgb
        : tintAndTexFlag.rgb;

    // Subtle macro variation on distant terrain breaks up visible repeating tiles.
    if (abs(matKind - 1.0) < 0.25 && tintAndTexFlag.w > 0.5) {
        vec2 macroUv = vec2(vUv.x * 0.23 - vUv.y * 0.17, vUv.x * 0.17 + vUv.y * 0.23);
        vec3 macro = texture(uAlbedo, macroUv).rgb;
        albedo = mix(albedo, macro * tintAndTexFlag.rgb, 0.28);
    }

    // Subtle horizontal rock strata breaks up flat steep embankments.
    if (isRock > 0.5) {
        float strata = 0.92 + 0.08 * sin(vRelPos.z * 1.15 + vUv.x * 2.2);
        albedo *= strata;
    }

    vec3 lit = albedo * shade;

    // Water Fresnel sky reflection + dual-layer ripple variation + crisp sun glint.
    if (abs(matKind - 2.0) < 0.25) {
        vec2 rUv1 = vUv * 1.7 + vec2(0.11, 0.07);
        vec2 rUv2 = vec2(vUv.y * 2.3 - vUv.x * 0.8, vUv.x * 1.9 + vUv.y * 0.6);
        float ripple = (sin(rUv1.x * 6.2831 + rUv2.y * 4.5) * 0.5 + 0.5);
        float fresnel = pow(1.0 - ndotv, 4.0);
        vec3 skyRefl = mix(fogColorAndStart.rgb, vec3(0.36, 0.60, 0.88), 0.35 + 0.25 * ripple);
        lit = mix(lit * (0.86 + 0.14 * ripple), skyRefl, clamp(0.18 + 0.62 * fresnel, 0.0, 0.80));
        float glint = pow(ndoth, 96.0) * 0.65;
        lit += sunColor * glint;
    } else if (abs(matKind - 3.0) < 0.25) {
        // Gentle sheen on terracotta/slate roofs.
        lit += sunColor * pow(ndoth, 28.0) * 0.09 * ndotl;
    } else if (abs(matKind - 4.0) < 0.25) {
        // Subtle grazing asphalt sheen on sunlit roads.
        lit += sunColor * pow(ndoth, 24.0) * 0.05 * ndotl * (0.4 + 0.6 * (1.0 - ndotv));
    }

    lit = clamp(lit, 0.0, 1.0);
    float invFogSpan = fogParams.x;
    if (invFogSpan > 0.0) {
        float camDist = length(vRelPos);
        float fogF = clamp((camDist - fogColorAndStart.w) * invFogSpan, 0.0, 1.0);
        // Aerial perspective: warm Mie sun scatter blends into distant fog.
        float mie = pow(max(0.0, dot(-viewDir, lightDir)), 5.0);
        vec3 fogCol = mix(fogColorAndStart.rgb, vec3(0.98, 0.92, 0.82), mie * 0.28);
        lit = mix(lit, fogCol, fogF);
    }
    fragColor = vec4(lit, 1.0);
}
