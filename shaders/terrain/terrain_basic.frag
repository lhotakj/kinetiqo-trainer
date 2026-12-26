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
    vec4 pbrParams;
};

layout(binding = 1) uniform sampler2D uAlbedo;
layout(binding = 2) uniform sampler2D uNormal;

// Non-periodic hash value noise (GLES 3.0 safe, zero zebra/checkerboard symmetry).
float hash21(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float vnoise(vec2 p)
{
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main()
{
    vec3 n = normalize(vNormal);
    if (n.z < 0.0) n = -n;
    float camDist = length(vRelPos);

    // Adaptive screen-space derivative normal mapping (skipped on Android TV / Low
    // preset where pbrParams.x == 0, and faded smoothly with distance to avoid shimmer).
    if (pbrParams.x > 0.001 && camDist < 220.0) {
        float fade = 1.0 - clamp((camDist - pbrParams.y) * pbrParams.z, 0.0, 1.0);
        float strength = pbrParams.x * fade;
        if (strength > 0.005) {
            vec3 dp1 = dFdx(vRelPos);
            vec3 dp2 = dFdy(vRelPos);
            vec2 duv1 = dFdx(vUv);
            vec2 duv2 = dFdy(vUv);
            float det = duv1.x * duv2.y - duv1.y * duv2.x;
            if (abs(det) > 1e-8) {
                float invDet = 1.0 / det;
                vec3 T = (dp1 * duv2.y - dp2 * duv1.y) * invDet;
                vec3 B = (dp2 * duv1.x - dp1 * duv2.x) * invDet;
                float tLen2 = dot(T, T);
                float bLen2 = dot(B, B);
                if (tLen2 > 1e-8 && bLen2 > 1e-8) {
                    T *= inversesqrt(tLen2);
                    B *= inversesqrt(bLen2);
                    vec3 tn = texture(uNormal, vUv).xyz * 2.0 - 1.0;
                    tn.xy *= strength;
                    n = normalize(T * tn.x + B * tn.y + n * max(0.05, tn.z));
                    if (n.z < 0.0) n = -n;
                }
            }
        }
    }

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
    float matKind = chunkOffsetAndMeta.w; // 1=terrain, 2=water, 3=roof, 4=road, 5=veg, 6=field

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

    // Smooth world-space macro breakup (zero triangle spikes, zero periodic stripes).
    if ((abs(matKind - 1.0) < 0.25 || abs(matKind - 5.0) < 0.25 || abs(matKind - 6.0) < 0.25) &&
        tintAndTexFlag.w > 0.5) {
        vec2 macroUv = vec2(vUv.x * 0.23 - vUv.y * 0.17, vUv.x * 0.17 + vUv.y * 0.23);
        vec3 macro = texture(uAlbedo, macroUv).rgb;
        albedo = mix(albedo, macro * tintAndTexFlag.rgb, 0.22);
        if (pbrParams.w > 0.5) {
            float m1 = vnoise(vUv * 0.45 + vec2(3.7, 9.1));
            float m2 = (pbrParams.w > 1.5) ? vnoise(vUv * 1.45 + vec2(19.3, 4.7)) : 0.5;
            float patchMask = mix(m1, m2, 0.32);
            if (abs(matKind - 5.0) < 0.25) {
                // Rich forest-floor / copse soil with subtle mossy dappling.
                vec3 warmSoil = albedo * vec3(1.10, 0.96, 0.84);
                vec3 mossyFloor = albedo * vec3(0.84, 1.04, 0.86);
                albedo = mix(mossyFloor, warmSoil, smoothstep(0.28, 0.72, patchMask));
            } else if (abs(matKind - 6.0) < 0.25) {
                // Farmland/meadow hue breakup + very gentle distance-faded crop rows
                // (never creates Moire on hills or budget Android TVs).
                vec3 meadowWarm = albedo * vec3(1.08, 1.03, 0.86);
                vec3 meadowCool = albedo * vec3(0.92, 0.99, 0.90);
                albedo = mix(meadowCool, meadowWarm, smoothstep(0.26, 0.74, patchMask));
                float furrowFade = 1.0 - clamp((camDist - 18.0) * (1.0 / 95.0), 0.0, 1.0);
                if (furrowFade > 0.01 && pbrParams.w > 1.5) {
                    float fieldWarp = (vnoise(vUv * 0.35 + vec2(2.1, 7.4)) - 0.5) * 0.35;
                    float furrow = 0.5 + 0.5 * sin((vUv.x * 16.0 + vUv.y * 6.0 + fieldWarp) * 6.28318);
                    albedo *= 1.0 - 0.045 * furrowFade * furrow;
                }
            } else {
                // Organic sunlit-to-cool meadow grass variation across Terrain.
                vec3 meadowWarm = albedo * vec3(1.06, 1.01, 0.88);
                vec3 meadowCool = albedo * vec3(0.92, 0.98, 0.91);
                albedo = mix(meadowCool, meadowWarm, smoothstep(0.28, 0.72, patchMask));
            }
        }
    }

    // Subtle horizontal rock strata breaks up flat steep embankments.
    if (isRock > 0.5) {
        float strata = 0.92 + 0.08 * sin(vRelPos.z * 1.15 + vUv.x * 2.2);
        albedo *= strata;
    }

    vec3 lit = albedo * shade;

    // Water Fresnel sky reflection + non-periodic dual-layer ripples + warm pond depth tint + sun glint.
    if (abs(matKind - 2.0) < 0.25) {
        float r1 = vnoise(vUv * 3.8 + vec2(1.4, 2.7));
        float r2 = vnoise(vec2(vUv.y * 6.5 - vUv.x * 2.2, vUv.x * 5.8 + vUv.y * 1.9));
        float ripple = mix(r1, r2, 0.45);
        float fresnel = pow(1.0 - ndotv, 3.8);
        vec3 shallowPond = vec3(0.16, 0.24, 0.18);
        vec3 deepWater = mix(lit * 0.85, vec3(0.08, 0.18, 0.28), 0.35);
        vec3 baseWater = mix(deepWater, shallowPond, 0.28 * (1.0 - ndotv));
        vec3 skyRefl = mix(fogColorAndStart.rgb, vec3(0.38, 0.62, 0.90), 0.32 + 0.30 * ripple);
        lit = mix(baseWater * (0.86 + 0.22 * ripple), skyRefl, clamp(0.18 + 0.64 * fresnel, 0.0, 0.82));
        float glint = pow(ndoth, 88.0) * 0.72 * (0.65 + 0.35 * ripple);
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
        float fogF = clamp((camDist - fogColorAndStart.w) * invFogSpan, 0.0, 1.0);
        // Aerial perspective: warm Mie sun scatter blends into distant fog.
        float mie = pow(max(0.0, dot(-viewDir, lightDir)), 5.0);
        vec3 fogCol = mix(fogColorAndStart.rgb, vec3(0.98, 0.92, 0.82), mie * 0.28);
        lit = mix(lit, fogCol, fogF);
    }
    fragColor = vec4(lit, 1.0);
}
