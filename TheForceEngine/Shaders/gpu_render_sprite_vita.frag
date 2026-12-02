// PS Vita version of gpu_render_sprite.frag (8-bit color modes).
#include "Shaders/vita_common.h"

uniform vec3 CameraDir;
uniform vec4 LightData;
uniform vec4 GlobalLightData;	// x = flat lighting, y = flat light value.

varying vec2 Frag_Uv;
varying vec3 Frag_Pos;
varying vec4 Frag_TexInfo;	// atlas x, y, width, height
varying vec2 Frag_Misc;		// atlas page, sector ambient

void main()
{
	// Sample the texture first so transparent pixels can be rejected early.
	float baseColor = vitaSampleTextureClamp(Frag_Uv, Frag_TexInfo, Frag_Misc.x);
	if (baseColor < 0.5 && LightData.w < 1.0)
	{
		discard;
	}

	// Handle shading.
	float light = 31.0;
	if (GlobalLightData.x == 0.0)
	{
		float z = dot(Frag_Pos, CameraDir);
		light = vitaComputeLight(z, Frag_Misc.y, 0.0, LightData);
	}

	gl_FragColor = getFinalColor(baseColor, light);
	if (LightData.w > 0.5)
	{
		gl_FragColor.rgb = vec3(0.6, 0.8, 0.6);
	}
}
