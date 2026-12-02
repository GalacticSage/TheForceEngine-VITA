// PS Vita version of gpu_render_modelHologram.vert (8-bit color modes).
uniform vec3 CameraPos;
uniform vec3 CameraRight;
uniform mat3 CameraView;
uniform mat4 CameraProj;

uniform mat3 ModelMtx;
uniform vec3 ModelPos;

uniform vec4 PortalPlane0;
uniform vec4 PortalPlane1;
uniform vec4 PortalPlane2;
uniform vec4 PortalPlane3;
uniform vec4 PortalPlane4;
uniform vec4 PortalPlane5;
uniform vec4 PortalPlane6;
uniform vec4 PortalPlane7;
uniform float PortalPlaneCount;

// Vertex Data
attribute vec3 vtx_pos;
attribute vec2 vtx_uv;
attribute vec4 vtx_color;

varying float Frag_Color;
varying vec4 Frag_Clip0;
varying vec4 Frag_Clip1;

void main()
{
	// Transform by the model matrix.
	vec3 worldPos = vtx_pos * ModelMtx + ModelPos;

	vec3 centerPos = (worldPos - CameraPos) * CameraView;
	float scale = abs(0.5/200.0 * centerPos.z);

	// Expand the quad, aligned to the right vector and world up.
	worldPos.xz -= vec2(scale) * CameraRight.xz;
	worldPos.xz += vec2(2.0*scale) * CameraRight.xz * vtx_uv.xx;
	worldPos.y  += scale - 2.0*scale * vtx_uv.y;

	// Portal clipping distances (1.0 = unused plane).
	vec4 wpos = vec4(worldPos, 1.0);
	vec4 dist0 = vec4(dot(wpos, PortalPlane0), dot(wpos, PortalPlane1), dot(wpos, PortalPlane2), dot(wpos, PortalPlane3));
	vec4 dist1 = vec4(dot(wpos, PortalPlane4), dot(wpos, PortalPlane5), dot(wpos, PortalPlane6), dot(wpos, PortalPlane7));
	Frag_Clip0 = mix(vec4(1.0), dist0, step(vec4(0.5, 1.5, 2.5, 3.5), vec4(PortalPlaneCount)));
	Frag_Clip1 = mix(vec4(1.0), dist1, step(vec4(4.5, 5.5, 6.5, 7.5), vec4(PortalPlaneCount)));

	// Transform from world to view space.
	vec3 vpos = (worldPos - CameraPos) * CameraView;
	gl_Position = vec4(vpos, 1.0) * CameraProj;

	Frag_Color = floor(vtx_color.x * 255.0 + 0.5);
}
