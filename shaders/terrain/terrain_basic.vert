#version 440

layout(location = 0) in vec3 inPos;      // chunk-local position relative to chunk.worldOrigin
layout(location = 1) in vec3 inNormal;   // unit normal (nz >= 0)
layout(location = 2) in vec2 inUv;       // world-scale UV

layout(std140, binding = 0) uniform FrameUbo {
    mat4 mvp;                // clipSpaceCorrMatrix * proj * viewAtOrigin * translate(chunkOrigin - camPos)
    vec4 lightDirAndBias;    // xyz = normalized sun direction, w = NDC depth pull bias
    vec4 tintAndTexFlag;     // rgb = material tint or solid color, w = 1.0 textured / 0.0 solid
    vec4 fogColorAndStart;   // rgb = fog color, w = fog start distance (meters)
    vec4 fogParams;          // x = invFogSpan (0 disables fog), y = isFoliage, z = isBuildingWall, w = isRock
    vec4 chunkOffsetAndMeta; // xyz = chunkOrigin - camPos, w = matKind (1=terrain/field,2=water,3=roof,4=road,5=veg)
    vec4 pbrParams;          // x = normalStrength (0 disables normal map), y = fadeStart, z = fadeInvSpan, w = noiseMode (0=none,1=1-oct,2=2-oct)
};

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec2 vUv;
layout(location = 2) out vec3 vRelPos;

void main()
{
    vec4 clip = mvp * vec4(inPos, 1.0);
    // Deterministic cross-API depth pull avoids driver-specific glPolygonOffset
    // discrepancies across Direct3D 11, OpenGL, OpenGL ES 3.0 and Vulkan.
    clip.z -= lightDirAndBias.w * clip.w;
    gl_Position = clip;
    vNormal = inNormal;
    vUv = inUv;
    vRelPos = inPos + chunkOffsetAndMeta.xyz;
}
