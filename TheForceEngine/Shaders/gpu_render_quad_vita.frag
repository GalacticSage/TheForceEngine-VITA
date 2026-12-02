// PS Vita version of gpu_render_quad.frag (screen-space HUD and weapon quads, 8-bit color modes).
// The texture table is decoded in gpu_render_quad_vita.vert.
#include "Shaders/vita_common.h"

varying vec2 Frag_Uv;		// texel coordinates
varying vec4 Frag_TexInfo;	// atlas x, y, width, height
varying vec4 Frag_Misc;		// atlas page, textured (0/1), color index, light level

void main()
{
	// The values are constant per quad; round away interpolation error.
	float baseColor = floor(Frag_Misc.z + 0.5);
	float lightLevel = floor(Frag_Misc.w + 0.5);
	if (Frag_Misc.y > 0.5)
	{
		vec4 texInfo = floor(Frag_TexInfo + vec4(0.5));
		// The desktop shader truncates (int cast) rather than floors.
		vec2 uv = sign(Frag_Uv) * floor(abs(Frag_Uv));
		baseColor = vitaSampleTextureClamp(uv, texInfo, floor(Frag_Misc.x + 0.5));
		if (baseColor < 0.5)
		{
			discard;
		}
	}

	gl_FragColor.rgb = getAttenuatedColor(baseColor, lightLevel);
	gl_FragColor.a = 1.0;
}
