// PS Vita version of gpu_render_sprite.vert.
// Sprite quads are expanded and portal-clipped on the CPU (see sprdisplayList_draw()).
uniform vec3 CameraPos;
uniform mat3 CameraView;
uniform mat4 CameraProj;

attribute vec3 vtx_pos;		// World space position.
attribute vec4 vtx_uv;		// u, v, sector ambient, unused
attribute vec4 vtx_uv1;		// Texture atlas rectangle: x, y, width, height
attribute vec4 vtx_uv2;		// Atlas page, unused...

varying vec2 Frag_Uv;
varying vec3 Frag_Pos;
varying vec4 Frag_TexInfo;
varying vec2 Frag_Misc;		// atlas page, sector ambient

void main()
{
	vec3 relPos = vtx_pos - CameraPos;
	Frag_Pos = relPos;

	vec3 vpos = relPos * CameraView;
	gl_Position = vec4(vpos, 1.0) * CameraProj;

	Frag_Uv = vtx_uv.xy;
	Frag_TexInfo = vtx_uv1;
	Frag_Misc = vec2(vtx_uv2.x, vtx_uv.z);
}
