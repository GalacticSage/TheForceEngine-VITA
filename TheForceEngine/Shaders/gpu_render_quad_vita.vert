// PS Vita version of gpu_render_quad.vert (screen-space HUD and weapon quads).
// The texture id is the same for all 4 vertices of a quad, so the texture table lookup and
// decoding is done here once per vertex instead of once per pixel.
uniform vec4 ScaleOffset;
uniform sampler2D TextureTable;	// 2048 x 16 RGBA8, see ShaderBuffer on Vita.

attribute vec4 vtx_pos;
attribute vec4 vtx_color;

varying vec2 Frag_Uv;		// texel coordinates
varying vec4 Frag_TexInfo;	// atlas x, y, width, height
varying vec4 Frag_Misc;		// atlas page, textured (0/1), color index, light level

float quadWrap(float x, float edge)
{
	return x - floor((x + 0.5) / edge) * edge;
}

void main()
{
	vec4 packedData = floor(vtx_color * 255.0 + vec4(0.5));
	float textureId  = packedData.x + packedData.y * 256.0;
	float lightLevel = packedData.w;
	if (lightLevel > 31.5)
	{
		// Indexed colors are only used in true-color mode.
		lightLevel = lightLevel - 32.0;
	}

	float layer = 0.0;
	float textured = 0.0;
	vec4 info = vec4(0.0);
	if (textureId < 65534.5)
	{
		// Note: "row" is a reserved word in the Vita CG compiler.
		float tableRow = floor((textureId + 0.5) / 1024.0);
		float tableCol = textureId - tableRow * 1024.0;
		vec2 coord0 = vec2((tableCol * 2.0 + 0.5) / 2048.0, (tableRow + 0.5) / 16.0);
		vec2 coord1 = coord0 + vec2(1.0 / 2048.0, 0.0);
		vec4 t0 = floor(texture2DLod(TextureTable, coord0, 0.0) * 255.0 + vec4(0.5));
		vec4 t1 = floor(texture2DLod(TextureTable, coord1, 0.0) * 255.0 + vec4(0.5));
		vec4 raw = vec4(t0.x + t0.y * 256.0, t0.z + t0.w * 256.0, t1.x + t1.y * 256.0, t1.z + t1.w * 256.0);

		layer = floor((raw.x + 0.5) / 4096.0);
		info.x = raw.x - layer * 4096.0;
		info.y = quadWrap(raw.y, 4096.0);
		info.z = quadWrap(raw.z, 32768.0);
		info.w = quadWrap(raw.w, 32768.0);
		textured = 1.0;
	}

	Frag_Uv = vtx_pos.zw;
	Frag_TexInfo = info;
	Frag_Misc = vec4(layer, textured, packedData.z, lightLevel);

	vec2 pos = vtx_pos.xy * ScaleOffset.xy + ScaleOffset.zw;
	gl_Position = vec4(pos.xy, 0.0, 1.0);
}
