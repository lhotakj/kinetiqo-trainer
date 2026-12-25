#version 440

layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform SkyUbo {
    vec4 zenithColor;  // rgb = zenith sky color, a = 1.0 when framebuffer Y is top-down
    vec4 horizonColor; // rgb = horizon sky color, a = reserved
};

void main()
{
    float t = (zenithColor.a > 0.5) ? vUv.y : (1.0 - vUv.y);
    float blend = clamp(t * 1.4, 0.0, 1.0);
    fragColor = vec4(mix(zenithColor.rgb, horizonColor.rgb, blend), 1.0);
}
