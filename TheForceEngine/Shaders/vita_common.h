// Shared helpers for the PS Vita GPU renderer (8-bit color modes only).
// These shaders go through the vitaGL GLSL -> CG translator, so:
//  * only GLSL 1.00 constructs (no texelFetch, integer textures, texture arrays or int varyings).
//  * integer math is replaced by exact float math on integer values.
//  * avoid single letter names like s or t, and names the translator renames (see glsl_translator_hdr.h in vitaGL).

// Define VITA_VERTEX_SHADER before including this from a vertex shader: only the lighting
// helpers are available there (using explicit LOD texture reads).

uniform sampler2D Colormap;	// 256 x 32: r = colormap index, g = light ramp (row 0).

#define VITA_ATLAS_SIZE 4096.0

// x mod edge for integer valued x and edge, result in [0, edge).
// The +0.5 keeps the division robust against reciprocal-based float division.
float vitaWrap(float x, float edge)
{
	return x - floor((x + 0.5) / edge) * edge;
}

// Same as vitaWrap() with a precomputed 1/edge (a multiply instead of a divide per pixel).
float vitaWrapInv(float x, float edge, float invEdge)
{
	return x - floor((x + 0.5) * invEdge) * edge;
}

#ifndef VITA_VERTEX_SHADER
// Texture atlas pages (a texture array on desktop).
uniform sampler2D Textures0;
uniform sampler2D Textures1;
uniform sampler2D Textures2;
uniform sampler2D Textures3;
uniform sampler2D Palette;	// Lit palette, 256 x 33 (see vitaLitColor below).

// Read a palette index (0 - 255) from atlas page "layer" at integer texel coordinates.
float vitaAtlasFetch(vec2 texel, float layer)
{
	vec2 coord = (texel + vec2(0.5)) * (1.0 / VITA_ATLAS_SIZE);
#ifdef VITA_SINGLE_PAGE
	// The CPU split the geometry by atlas page and bound the page to Textures0.
	return floor(texture2D(Textures0, coord).r * 255.0 + 0.5);
#else
	float value;
	if (layer < 0.5)      { value = texture2D(Textures0, coord).r; }
	else if (layer < 1.5) { value = texture2D(Textures1, coord).r; }
	else if (layer < 2.5) { value = texture2D(Textures2, coord).r; }
	else                  { value = texture2D(Textures3, coord).r; }
	return floor(value * 255.0 + 0.5);
#endif
}

#ifdef OPT_BILINEAR_DITHER
// Approximate a bilinear filter using a screenspace dither (as in Unreal 1).
vec2 bilinearDither(vec2 uv)
{
	float ix = mod(floor(gl_FragCoord.x), 2.0);
	float iy = mod(floor(gl_FragCoord.y), 2.0);
	vec2 offset;
	if (iy < 0.5) { offset = (ix < 0.5) ? vec2(0.25, 0.00) : vec2(0.50, 0.75); }
	else          { offset = (ix < 0.5) ? vec2(0.75, 0.50) : vec2(0.00, 0.25); }
	return uv + offset;
}
#endif

// texInfo = (atlas x, atlas y, width, height), invSize = 1 / (width, height), layer = atlas page.
float vitaSampleTextureInv(vec2 uv, vec4 texInfo, vec2 invSize, float layer, bool sky, bool flip, bool applyFlatWarp)
{
#ifdef OPT_BILINEAR_DITHER
	uv = bilinearDither(uv);
#endif
	vec2 iuv = floor(uv);
	if (sky)
	{
		if (abs(iuv.y) >= 9999.0)
		{
			iuv = floor(texInfo.zw * 0.5);
		}
		else
		{
			iuv.x = vitaWrapInv(iuv.x, texInfo.z, invSize.x);
			iuv.y = vitaWrapInv(iuv.y, texInfo.w, invSize.y);
		}
	}
	else
	{
		if (applyFlatWarp)
		{
			// Approximate the distortion that happens in software when flat textures are not 64x64.
			float coord = vitaWrapInv(iuv.x, 64.0, 0.015625) * 64.0 + vitaWrapInv(iuv.y, 64.0, 0.015625);
			iuv = vec2(floor((coord + 0.5) * invSize.y), coord);
		}
		iuv.x = vitaWrapInv(iuv.x, texInfo.z, invSize.x);
		iuv.y = vitaWrapInv(iuv.y, texInfo.w, invSize.y);
		if (flip)
		{
			iuv.x = texInfo.z - iuv.x - 1.0;
		}
	}
	return vitaAtlasFetch(iuv + texInfo.xy, layer);
}

float vitaSampleTexture(vec2 uv, vec4 texInfo, float layer, bool sky, bool flip, bool applyFlatWarp)
{
	return vitaSampleTextureInv(uv, texInfo, vec2(1.0) / texInfo.zw, layer, sky, flip, applyFlatWarp);
}

// Clamped sampling (signs and sprites), returns 0 (transparent) outside of the texture.
float vitaSampleTextureClamp(vec2 uv, vec4 texInfo, float layer)
{
#ifdef OPT_BILINEAR_DITHER
	uv = bilinearDither(uv);
#endif
	vec2 iuv = floor(uv);
	if (iuv.x < 0.0 || iuv.y < 0.0 || iuv.x > texInfo.z - 1.0 || iuv.y > texInfo.w - 1.0)
	{
		return 0.0;
	}
	return vitaAtlasFetch(iuv + texInfo.xy, layer);
}

// Clamped sampling for signs: opaque signs never return a transparent value inside the texture.
float vitaSampleTextureClampOpaque(vec2 uv, vec4 texInfo, float layer, bool opaque)
{
#ifdef OPT_BILINEAR_DITHER
	uv = bilinearDither(uv);
#endif
	vec2 iuv = floor(uv);
	if (iuv.x < 0.0 || iuv.y < 0.0 || iuv.x > texInfo.z - 1.0 || iuv.y > texInfo.w - 1.0)
	{
		return 0.0;
	}
	float value = vitaAtlasFetch(iuv + texInfo.xy, layer);
	if (opaque) { value = max(0.75, value); }	// avoid clipping if opaque.
	return value;
}

#endif  // !VITA_VERTEX_SHADER

/////////////////////////////////////
// Lighting
/////////////////////////////////////
float vitaColormapRamp(float index)
{
	vec2 coord = vec2((index + 0.5) / 256.0, 0.5 / 32.0);
#ifdef VITA_VERTEX_SHADER
	return texture2DLod(Colormap, coord, 0.0).g * 255.0;
#else
	return texture2D(Colormap, coord).g * 255.0;
#endif
}

float getDepthAttenuation(float z, float ambient, float baseLight, float lightOffset)
{
#ifdef OPT_COLORMAP_INTERP // Smooth out the attenuation.
	float depthAtten = z * 0.09375;
#else
	float depthAtten = floor(z / 16.0) + floor(z / 32.0);
#endif
	float minAmbient = ambient * 0.875;
	float light = max(baseLight - depthAtten, minAmbient) + lightOffset;
	return clamp(light, 0.0, 31.0);
}

float getLightRampValue(float z, float worldAmbient)
{
#ifdef OPT_SMOOTH_LIGHTRAMP // Smooth out light ramp.
	float depthScaled = min(z * 4.0, 127.0);
	float base = floor(depthScaled);
	float d1 = min(127.0, base + 1.0);
	float blendFactor = fract(depthScaled);
	float lightSource0 = 31.0 - (vitaColormapRamp(base) / 8.23 + worldAmbient);
	float lightSource1 = 31.0 - (vitaColormapRamp(d1) / 8.23 + worldAmbient);
	return mix(lightSource0, lightSource1, blendFactor);
#else // Vanilla style light ramp.
	float depthScaled = min(floor(z * 4.0), 127.0);
	return 31.0 - (vitaColormapRamp(depthScaled) + worldAmbient);
#endif
}

// Standard sector/sprite lighting. Returns the light level (0 - 31).
float vitaComputeLight(float z, float ambient, float lightOffset, vec4 lightData)
{
	float light = 31.0;
	if (ambient < 31.0)
	{
		// Camera light and world ambient.
		float worldAmbient = floor(lightData.x + 0.5);
		float cameraLightSource = lightData.y;

		light = 0.0;
		if (worldAmbient < 31.0 || cameraLightSource != 0.0)
		{
			float lightSource = getLightRampValue(z, worldAmbient);
			if (lightSource > 0.0)
			{
				light += lightSource;
			}
		}
		light = max(light, ambient);
		light = getDepthAttenuation(z, ambient, light, lightOffset);
	}
	return light;
}

#ifndef VITA_VERTEX_SHADER
/////////////////////////////////////
// Color
/////////////////////////////////////
// "Palette" is the combined lit palette on Vita (see TFE_Sectors_GPU::getVitaLitPalette()):
// 256 x 33, row L < 32 = palette[colormap[L][color]], row 32 = palette[color] (unlit).
// One texture read replaces the dependent colormap -> palette reads.
vec3 vitaLitColor(float color, float litRow)	// Note: "row" is a reserved word in the Vita CG compiler.
{
	return texture2D(Palette, vec2((color + 0.5) / 256.0, (litRow + 0.5) / 33.0)).rgb;
}

vec3 vitaPaletteColor(float index)
{
	return vitaLitColor(index, 32.0);
}

vec3 getAttenuatedColor(float baseColor, float light)
{
	return vitaLitColor(baseColor, light < 31.0 ? light : 32.0);
}

vec3 getAttenuatedColorBlend(float baseColor, float light)
{
	if (light < 31.0)
	{
		// The lit palette uses linear filtering and the column center is hit exactly,
		// so the hardware blends light rows floor(light) and floor(light) + 1 in one read.
		return vitaLitColor(baseColor, light);
	}
	return vitaLitColor(baseColor, 32.0);
}

vec4 getFinalColor(float baseColor, float lightLevel)
{
	vec4 color;
#ifdef OPT_COLORMAP_INTERP
	color.rgb = getAttenuatedColorBlend(baseColor, lightLevel);
#else
	color.rgb = getAttenuatedColor(baseColor, floor(lightLevel));
#endif
	color.a = 1.0;
	return color;
}

#ifdef VITA_TEXTURE_TABLE
// The texture table (texture id -> atlas rectangle) stored as a 2048 x 16 RGBA8 texture,
// 2 texels per entry holding the low 16 bits of each component (see ShaderBuffer on Vita).
uniform sampler2D TextureTable;

// Returns (atlas x, atlas y, width, height); layer receives the atlas page.
vec4 vitaGetTextureInfo(float id, out float layer)
{
	// Note: "row" is a reserved word in the Vita CG compiler.
	float tableRow = floor((id + 0.5) / 1024.0);
	float tableCol = id - tableRow * 1024.0;
	vec2 coord0 = vec2((tableCol * 2.0 + 0.5) / 2048.0, (tableRow + 0.5) / 16.0);
	vec2 coord1 = coord0 + vec2(1.0 / 2048.0, 0.0);
	vec4 t0 = floor(texture2D(TextureTable, coord0) * 255.0 + vec4(0.5));
	vec4 t1 = floor(texture2D(TextureTable, coord1) * 255.0 + vec4(0.5));
	vec4 raw = vec4(t0.x + t0.y * 256.0, t0.z + t0.w * 256.0, t1.x + t1.y * 256.0, t1.z + t1.w * 256.0);

	layer = floor((raw.x + 0.5) / 4096.0);
	vec4 info;
	info.x = raw.x - layer * 4096.0;
	info.y = vitaWrap(raw.y, 4096.0);
	info.z = vitaWrap(raw.z, 32768.0);
	info.w = vitaWrap(raw.w, 32768.0);
	return info;
}
#endif
#endif  // !VITA_VERTEX_SHADER
