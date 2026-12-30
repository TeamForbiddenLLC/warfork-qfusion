uniform mat4 u_ModelMatrix;
uniform mat4 u_ModelViewMatrix;
uniform mat4 u_ModelViewProjectionMatrix;

uniform float u_ShaderTime;

uniform vec3 u_ViewOrigin;
uniform mat3 u_ViewAxis;

uniform vec3 u_EntityDist;
uniform vec3 u_EntityOrigin;
uniform vec4 u_EntityColor;

#ifdef NUM_LIGHTMAPS
uniform vec3 u_LightstyleColor[NUM_LIGHTMAPS];
#endif

uniform vec3 u_LightAmbient;
uniform vec3 u_LightDiffuse;
uniform vec3 u_LightDir;

uniform float u_CameraAmbientFill;

uniform vec2 u_BlendMix;

uniform vec4 u_TextureMatrix[2];
#define TextureMatrix2x3Mul(m2x3,tc) (vec2(dot((m2x3)[0].xy, (tc)), dot((m2x3)[0].zw, (tc))) + (m2x3)[1].xy)

uniform vec2 u_ZRange;

uniform ivec4 u_Viewport; // x, y, width, height

uniform vec4 u_TextureParams;

/* ============================================================
 * Atmospheric & Ground-Mist World Fog Uniforms
 * Set by RP_UpdateAtmosphericFogUniforms() each render pass.
 * ============================================================ */
uniform vec4 u_AtmFogColor;
/* .xyz = fog color [0..1] RGB
   .w   = master alpha weight (0 = fog disabled, >0 = enabled) */

uniform vec4 u_AtmFogDistParams;
/* .x = min_dist (extinction start offset)
   .y = atmospheric fog blend mode (0 = standard, 1 = additive, 2 = multiplicative)
   .z = 0 (unused)
   .w = density (extinction coefficient) */

uniform vec4 u_AtmFogHeightParams;
/* .x = height_clear (height at which fog is fully transparent)
   .y = height_full  (height at which fog is fully opaque)
   .z = 1.0 / (height_full - height_clear) precomputed inverse range (signed)
   .w = height_fog_enabled (0.0 or 1.0)
   height_clear < height_full: fog densifies upward (cloud deck)
   height_clear > height_full: fog densifies downward (ground mist) */

uniform vec4 u_AtmFogSkyParams;
/* .x = horizon_bias
   .y = horizon_scale
   .z = zenith_falloff_exponent
   .w = sky_fog_enabled (0.0 or 1.0) */


uniform vec4 u_AtmFogSunColor;
/* .xyz = sun inscattering RGB color
   .w   = sun inscattering angular exponent */

uniform vec4 u_AtmFogSunParams;
/* .xyz = normalized world direction towards sun
   .w   = sun inscattering intensity (0.0 = disabled) */
