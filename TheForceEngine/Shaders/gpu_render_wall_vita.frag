// PS Vita version of gpu_render_wall.frag (8-bit color modes).
// The CPU sorts sector geometry into batches and each batch uses a specialized variant,
// so no pixel pays for the math (or branches) of the other part types:
//   VITA_PART_SKY  - sky walls/flats: sky projection, no lighting.
//   VITA_PART_WALL - walls (and transparent mid-textures + signs with SECTOR_TRANSPARENT_PASS):
//                    the texture coordinates are computed per vertex on the CPU.
//   VITA_PART_FLAT - floors, ceilings and caps: per pixel projection onto the plane.
#include "Shaders/vita_common.h"

uniform vec3 CameraPos;
uniform vec3 CameraDir;
uniform vec4 LightData;
uniform vec4 GlobalLightData;	// x = flat lighting, y = flat light value.

#ifdef VITA_PART_SKY
uniform vec2 SkyParallax;
#ifdef SKYMODE_VANILLA
uniform vec4 SkyParam0;	// xOffset, yOffset, xScale, yScale
uniform vec2 SkyParam1;	// atan(xScale, xOffset)
#endif
#endif

varying vec4 Frag_Uv;		// wall: texel u, v, isSign;  flat: relative plane height
varying vec3 Frag_Pos;		// camera relative position
varying vec4 Texture_Data;	// flat/sky: texture offsets
varying vec4 Frag_Color;	// light offset, unused, sector ambient, flip
varying vec4 Frag_TexInfo;	// atlas x, y, width, height
varying vec4 Frag_Misc;		// atlas page, flags (1 = fullbright, 2 = opaque), 1 / texture width, 1 / texture height
varying vec2 Frag_LightUv;	// wall light table coordinate (see the vertex shader)

#ifdef VITA_PART_WALL
uniform sampler2D LightLut;	// 2048 x 2048 (64 sub-tables of 32 rows), light level * 8 (see vita_updateLightLut() in rsectorGPU.cpp).
#endif

#ifdef VITA_PART_SKY
vec2 calculateSkyProjection(vec3 cameraVec, vec2 texOffset, out float fade, out float yLimit)
{
	// Cylindrical
	float len = length(cameraVec.xz);
	vec2 dir = cameraVec.xz;
	vec2 uv = vec2(0.0);
	fade = 0.0;
	yLimit = 0.0;
#ifdef SKYMODE_VANILLA
	if (len > 0.0)
	{
		vec2 xy = vec2(atan(SkyParam1.x + gl_FragCoord.x*SkyParam1.y), gl_FragCoord.y);
		vec2 skyDir = SkyParam0.xy + xy*SkyParam0.zw;

		uv.x =  (skyDir.x + texOffset.x);
		uv.y = -(skyDir.y + texOffset.y);
	}
#else  // SKYMODE_CYLINDER
	if (len > 0.0)
	{
		// Camera Yaw - this matches the vanilla case, but calculates it per-pixel.
		float oneOverTwoPi = 1.0 / 6.283185;
		float cameraYaw = fract(-atan(dir.y, dir.x) * oneOverTwoPi + 0.25);
		cameraYaw = cameraYaw < 0.0 ? cameraYaw + 1.0 : cameraYaw;
		uv.x = cameraYaw*SkyParallax.x + texOffset.x;

		// Handle vertical.
		float pitchScale = 0.785398;	// 45 degrees in radians.
		float skyPitch = pitchScale * cameraVec.y / len;
		if (SkyParallax.y < 1024.0)
		{
			skyPitch *= 1.5;
		}

		// Cylinder top and bottom coordinates.
		float yTop = -pitchScale * SkyParallax.y * oneOverTwoPi;
		float yBot = -yTop + 200.0;

		// Clamp just shy of the edges to avoid artifacts.
		float eps = 1.0 / 256.0;
		float vc = clamp(skyPitch*0.5 + 0.5, eps, 1.0-eps);
		float yCylinder = mix(yTop, yBot, vc);
		uv.y = -(yCylinder + texOffset.y);

		// yLimit is used for sampling to make sure the top and bottom are a solid color.
		yLimit = mix(yTop, yBot, vc < 0.5 ? eps : 1.0-eps);
		yLimit = -(yLimit + texOffset.y);
		// Ordered dither between the sampled color and cap color.
		fade = smoothstep(0.95, 1.0, abs(skyPitch));
	}
#endif
	return uv;
}

// 4x4 ordered dither pattern.
float getBayerIndex(vec2 uv)
{
	float ix = vitaWrap(floor(uv.x * 2.0), 4.0);
	float iy = vitaWrap(floor(uv.y * 2.0), 4.0);
	vec4 col;
	if (ix < 0.5)      { col = vec4(0.0, 12.0, 3.0, 15.0); }
	else if (ix < 1.5) { col = vec4(8.0, 4.0, 11.0, 7.0); }
	else if (ix < 2.5) { col = vec4(2.0, 14.0, 1.0, 13.0); }
	else               { col = vec4(10.0, 6.0, 9.0, 5.0); }
	float value = (iy < 0.5) ? col.x : ((iy < 1.5) ? col.y : ((iy < 2.5) ? col.z : col.w));
	return value / 16.0;
}
#else
float computeShading(vec3 cameraRelativePos)
{
	float flags = Frag_Misc.y;
	bool fullbright = (flags > 0.5 && flags < 1.5) || flags > 2.5;
	if (fullbright) { return 31.0; }

	float z = dot(cameraRelativePos, CameraDir);
	float ambient = Frag_Color.b;
	if (GlobalLightData.x != 0.0)
	{
		ambient = GlobalLightData.y;
	}
	return vitaComputeLight(z, ambient, Frag_Color.r, LightData);
}


#endif

void main()
{
#ifdef VITA_PART_WALL
	// Keep this read first and unconditional so it stays a non-dependent (prefetched) read.
	float lightLut = texture2D(LightLut, Frag_LightUv).r;
#endif
	bool flip = Frag_Color.a > 0.5;
	float baseColor;
	float light = 31.0;

#if defined(VITA_PART_SKY)
	float skyFade = 0.0;
	float yLimit = 0.0;
	vec2 uv = calculateSkyProjection(Frag_Pos, Texture_Data.xy, skyFade, yLimit);
	baseColor = vitaSampleTextureInv(uv, Frag_TexInfo, Frag_Misc.zw, Frag_Misc.x, true, flip, false);
	// Handle sky fading.
	if (skyFade > 0.0 && getBayerIndex(uv) < skyFade)
	{
		baseColor = vitaSampleTextureInv(vec2(256.0, yLimit), Frag_TexInfo, Frag_Misc.zw, Frag_Misc.x, true, flip, false);
	}
#elif defined(VITA_PART_FLAT)
	// Project onto the floor or ceiling plane.
	float planeT = Frag_Uv.x / Frag_Pos.y;
	vec3 cameraRelativePos = planeT*Frag_Pos;
	vec2 uv = (cameraRelativePos.xz + CameraPos.xz - Texture_Data.xy)*vec2(-8.0, 8.0);
	light = computeShading(cameraRelativePos);
	baseColor = vitaSampleTextureInv(uv, Frag_TexInfo, Frag_Misc.zw, Frag_Misc.x, false, flip, true);
#else // VITA_PART_WALL
	// Table value (light * 8 / 255) plus the per-wall light offset; the small bias keeps
	// exact integer levels from rounding down in the 8-bit floor().
	light = clamp(lightLut * 31.875 + 0.01 + Frag_Color.r, 0.0, 31.0);
	#ifdef SECTOR_TRANSPARENT_PASS
	if (Frag_Uv.z > 0.5)	// Sign
	{
		baseColor = vitaSampleTextureClampOpaque(Frag_Uv.xy, Frag_TexInfo, Frag_Misc.x, Frag_Misc.y > 1.5);
	}
	else
	#endif
	{
		// Mirroring is applied to the texture coordinates on the CPU for walls.
		baseColor = vitaSampleTextureInv(Frag_Uv.xy, Frag_TexInfo, Frag_Misc.zw, Frag_Misc.x, false, false, false);
	}
	#ifdef SECTOR_TRANSPARENT_PASS
	if (baseColor < 0.5 && LightData.w < 1.0) { discard; }
	#endif
#endif

	// Get the final shaded color.
	gl_FragColor = getFinalColor(baseColor, light);

	// Solid color rendering for wireframe.
	if (LightData.w > 0.5)
	{
		gl_FragColor.rgb = vec3(0.6, 0.7, 0.8);
	}
}
