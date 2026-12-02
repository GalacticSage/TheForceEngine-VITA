// PS Vita version of gpu_render_modelHologram.frag (8-bit color modes).
uniform sampler2D Palette;

varying float Frag_Color;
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

	// Palette is the 256 x 33 lit palette on Vita, row 32 = unlit palette colors.
	gl_FragColor.rgb = texture2D(Palette, vec2((Frag_Color + 0.5) / 256.0, 32.5 / 33.0)).rgb;
	gl_FragColor.a = 1.0;
}
