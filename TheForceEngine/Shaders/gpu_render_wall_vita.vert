// PS Vita version of gpu_render_wall.vert.
// Geometry expansion, sector/wall data lookups and portal clipping are done on the CPU
// (see sdisplayList_draw() in sectorDisplayList.cpp), so this only transforms the vertex.
uniform vec3 CameraPos;
uniform mat3 CameraView;
uniform mat4 CameraProj;
uniform vec3 CameraDirVS;			// Same as CameraDir in the fragment shader.
uniform vec4 GlobalLightDataVS;		// x = flat lighting, y = flat light value, z = first row of the light sub-table.

attribute vec3 vtx_pos;		// World space position.
attribute vec4 vtx_uv;		// Frag_Uv
attribute vec4 vtx_color;	// Frag_Color: light offset, base light, sector ambient, flip
attribute vec4 vtx_nrm;		// Texture_Data
attribute vec4 vtx_uv1;		// Texture atlas rectangle: x, y, width, height
attribute vec4 vtx_uv2;		// Atlas page, flags (1 = fullbright, 2 = opaque), scale, z bias

varying vec4 Frag_Uv;
varying vec3 Frag_Pos;
varying vec4 Texture_Data;
varying vec4 Frag_Color;
varying vec4 Frag_TexInfo;
varying vec4 Frag_Misc;		// atlas page, flags, 1 / texture width, 1 / texture height
// Wall light table coordinate (see vita_updateLightLut() in rsectorGPU.cpp):
// x = depth * 4 / 2048, y = sub-table (world ambient, headlamp) + sector ambient row (31 = fullbright).
// Depth is linear across a polygon and the row is constant, and a texture read from an unmodified
// varying is prefetched by the Vita GPU before the fragment shader runs.
varying vec2 Frag_LightUv;

void main()
{
	vec3 relPos = vtx_pos - CameraPos;
	Frag_Pos = relPos;

	// Transform from world to view space.
	vec3 vpos = relPos * CameraView;
	gl_Position = vec4(vpos, 1.0) * CameraProj;
	gl_Position.z += vtx_uv2.w;

	// Light table row: the sector ambient (or the global flat light), 31 for fullbright.
	float flags = vtx_uv2.y;
	bool fullbright = (flags > 0.5 && flags < 1.5) || flags > 2.5;
	float ambient = (GlobalLightDataVS.x != 0.0) ? GlobalLightDataVS.y : vtx_color.b;
	float lightRow = fullbright ? 31.0 : clamp(floor(ambient + 0.001), 0.0, 31.0);
	Frag_LightUv = vec2(dot(relPos, CameraDirVS) * 0.001953125, (GlobalLightDataVS.z + lightRow + 0.5) / 2048.0);

	Frag_Uv = vtx_uv;
	Frag_Color = vtx_color;
	// The light offset does not apply at full brightness (matches vitaComputeLight).
	if (lightRow > 30.5) { Frag_Color.r = 0.0; }
	Texture_Data = vtx_nrm;
	Frag_TexInfo = vtx_uv1;
	// Reciprocals of the texture size per vertex, so the fragment shader multiplies instead of divides.
	Frag_Misc = vec4(vtx_uv2.x, vtx_uv2.y, vec2(1.0) / max(vtx_uv1.zw, vec2(1.0)));
}
