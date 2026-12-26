#version 440

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform SkyUbo {
    vec4 zenithColor;    // rgb = zenith sky color, a = 1.0 when framebuffer Y is top-down
    vec4 horizonColor;   // rgb = horizon sky color, a = 1.0 when atmosphere is enabled
    vec4 sunDirAndGlow;  // xyz = normalized sun direction, w = sun disc/glow strength
    vec4 camForward;     // xyz = camera forward (unit), w = tanHalfFovX
    vec4 camRight;       // xyz = camera right (unit), w = tanHalfFovY
    vec4 camUp;          // xyz = camera up (unit), w = reserved
};

void main()
{
    if (horizonColor.a < 0.5) {
        fragColor = vec4(horizonColor.rgb, 1.0);
        return;
    }

    vec2 ndc = vUv * 2.0 - 1.0;
    if (zenithColor.a > 0.5) ndc.y = -ndc.y;
    vec3 viewDir = normalize(camForward.xyz
                             + camRight.xyz * (ndc.x * camForward.w)
                             + camUp.xyz * (ndc.y * camRight.w));

    float elev = clamp(viewDir.z, 0.0, 1.0);
    // Smooth exponential-feeling horizon-to-zenith atmospheric gradient.
    float zenithBlend = pow(elev, 0.58);
    vec3 sky = mix(horizonColor.rgb, zenithColor.rgb, zenithBlend);

    // Subtle warm horizon haze band right along the ridgeline.
    float hazeBand = exp(-elev * 7.5);
    vec3 hazeTint = mix(horizonColor.rgb, vec3(0.95, 0.96, 0.98), 0.35);
    sky = mix(sky, hazeTint, hazeBand * 0.45);

    // Analytic Mie sun glow + soft solar disc (zero texture reads, GLES 3.0 safe).
    if (sunDirAndGlow.w > 0.0) {
        vec3 sunDir = normalize(sunDirAndGlow.xyz);
        float sunDot = max(0.0, dot(viewDir, sunDir));
        float glowWide = pow(sunDot, 6.0) * 0.24 * sunDirAndGlow.w;
        float glowTight = pow(sunDot, 48.0) * 0.40 * sunDirAndGlow.w;
        float sunDisc = smoothstep(0.9988, 0.9995, sunDot) * sunDirAndGlow.w;
        sky += vec3(1.00, 0.90, 0.72) * glowWide;
        sky += vec3(1.00, 0.95, 0.84) * glowTight;
        sky = mix(sky, vec3(1.00, 0.98, 0.92), clamp(sunDisc, 0.0, 1.0));
    }

    // Subtle ground darkening below horizon plane if camera looks steeply down.
    if (viewDir.z < 0.0) {
        float below = clamp(-viewDir.z * 3.0, 0.0, 1.0);
        sky = mix(sky, horizonColor.rgb * 0.62, below * 0.45);
    }

    fragColor = vec4(clamp(sky, 0.0, 1.0), 1.0);
}
