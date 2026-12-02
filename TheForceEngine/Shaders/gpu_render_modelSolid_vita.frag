// PS Vita version of gpu_render_modelSolid.frag (8-bit color modes).
#define VITA_TEXTURE_TABLE
#include "Shaders/vita_common.h"

uniform vec3 CameraPos;
uniform vec3 CameraDir;
uniform vec2 LightData;
uniform vec4 TextureOffsets;

varying vec3 Frag_UvId;		// uv, texture id
varying vec3 Frag_WorldPos;
varying vec4 Frag_Data;		// light, model y, palette color, texture mode
varying vec4 Frag_Clip0;
varying vec4 Frag_Clip1;

void main()
{
	// Portal clipping.
	vec4 clipMin = min(Frag_Clip0, Frag_Clip1);
	if (min(min(clipMin.x, clipMin.y), min(clipMin.z, clipMin.w)) < 0.0)
	{
		discard;
	}

	float baseColor = Frag_Data.z;
	float textureMode = Frag_Data.w;
	float light = 31.0;
	float textureId = Frag_UvId.z;
	if (textureId < 65534.5) // 0xffff = no texture
	{
		vec2 uv = Frag_UvId.xy;
		if (textureMode > 0.5) // PLANE shaded.
		{
			// Sector flat style projection.
			float planeY = uv.x + Frag_Data.y;
			vec2 offset = TextureOffsets.xy;
			if (planeY < CameraPos.y)
			{
				offset = TextureOffsets.zw;
			}

			// Intersect the eye with the plane at planeY.
			float planeT = (planeY - CameraPos.y) / (Frag_WorldPos.y - CameraPos.y);
			vec2 posXZ = CameraPos.xz + planeT*(Frag_WorldPos.xz - CameraPos.xz);
			uv.xy = (posXZ - offset) * vec2(-8.0, 8.0);

			float ambient = max(0.0, LightData.y > 32.0 ? LightData.y - 64.0 : LightData.y);
			if (ambient < 31.0)
			{
				light = 0.0;
				float z = max(0.0, dot((Frag_WorldPos - CameraPos), CameraDir));

				float worldAmbient = LightData.x > 64.0 ? LightData.x - 128.0 : LightData.x;
				float cameraLightSource = LightData.y > 32.0 ? 1.0 : 0.0;
				if (worldAmbient < 31.0 || cameraLightSource > 0.0)
				{
					float lightSource = getLightRampValue(z, worldAmbient);
					if (lightSource > 0.0)
					{
						light += lightSource;
					}
				}
				light = max(light, ambient);
				light = getDepthAttenuation(z, ambient, light, 0.0);
			}
		}

		float layer;
		vec4 texInfo = vitaGetTextureInfo(textureId, layer);
		// The desktop shader truncates (int cast) rather than floors.
		uv = sign(uv) * floor(abs(uv));
		baseColor = vitaSampleTexture(uv, texInfo, layer, false, false, false);

	#ifdef MODEL_TRANSPARENT_PASS
		if (baseColor < 0.5) { discard; }
	#endif
	}

	// Vertex-lit.
	if (textureMode < 0.5)
	{
	#ifdef OPT_COLORMAP_INTERP // Smooth out the attenuation.
		light = Frag_Data.x;
	#else // Apply dithering like the original.
		float dither = mod(floor(gl_FragCoord.x) + floor(gl_FragCoord.y), 2.0);
		light = floor(Frag_Data.x + 0.5*dither);
	#endif
	}

	gl_FragColor = getFinalColor(baseColor, light);

	// Solid color rendering for wireframe.
	if (LightData.x > 64.0)
	{
		gl_FragColor.rgb = vec3(0.3, 0.3, 0.8);
	}
}
