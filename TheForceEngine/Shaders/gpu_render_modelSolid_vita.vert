// PS Vita version of gpu_render_modelSolid.vert (8-bit color modes).
// Portal clipping: the plane distances are interpolated and tested in the fragment shader
// (Frag_Clip0/1), since the portal planes cannot be read from a buffer texture.
#define VITA_VERTEX_SHADER
#include "Shaders/vita_common.h"

uniform vec3 CameraPos;
uniform vec3 CameraDir;
uniform mat3 CameraView;
uniform mat4 CameraProj;
uniform vec2 LightData;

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
attribute vec3 vtx_nrm;
attribute vec2 vtx_uv;
attribute vec4 vtx_color;

varying vec3 Frag_UvId;		// uv, texture id (merged: lone scalar varyings are costly on the Vita GPU)
varying vec3 Frag_WorldPos;
varying vec4 Frag_Data;		// light, model y, palette color, texture mode
varying vec4 Frag_Clip0;
varying vec4 Frag_Clip1;

float directionalLighting(vec3 nrm, float scale)
{
	// Three directional lights along -X, -Y and -Z.
	float lighting = (max(0.0, -nrm.x) + max(0.0, -nrm.y) + max(0.0, -nrm.z)) * 31.0;
#ifdef OPT_COLORMAP_INTERP // Smooth out the attenuation.
	return lighting * scale;
#else
	return floor(lighting * scale);
#endif
}

void main()
{
	// Transform by the model matrix.
	vec3 worldPos = vtx_pos * ModelMtx + ModelPos;

	// Transform from world to view space.
	vec3 vpos = (worldPos - CameraPos) * CameraView;
	gl_Position = vec4(vpos, 1.0) * CameraProj;

	// Portal clipping distances (1.0 = unused plane).
	vec4 wpos = vec4(worldPos, 1.0);
	vec4 dist0 = vec4(dot(wpos, PortalPlane0), dot(wpos, PortalPlane1), dot(wpos, PortalPlane2), dot(wpos, PortalPlane3));
	vec4 dist1 = vec4(dot(wpos, PortalPlane4), dot(wpos, PortalPlane5), dot(wpos, PortalPlane6), dot(wpos, PortalPlane7));
	Frag_Clip0 = mix(vec4(1.0), dist0, step(vec4(0.5, 1.5, 2.5, 3.5), vec4(PortalPlaneCount)));
	Frag_Clip1 = mix(vec4(1.0), dist1, step(vec4(4.5, 5.5, 6.5, 7.5), vec4(PortalPlaneCount)));

	// Lighting
	float ambient = max(0.0, LightData.y > 32.0 ? LightData.y - 64.0 : LightData.y);
	float light = 0.0;
	float textureMode = floor(vtx_color.w * 255.0 + 0.5);
	bool vertexLighting = (textureMode < 0.5);
	if (vertexLighting)
	{
		if (ambient < 31.0)
		{
			// Directional lights.
			vec3 nrm = vtx_nrm * ModelMtx;
			float ambientScale = floor(ambient * 2048.0) / 65536.0;	// ambient / 32, quantized like the software renderer.
			light += directionalLighting(nrm, ambientScale);

			// Calculate Z value and scaled ambient.
			float z = max(0.0, dot((worldPos - CameraPos), CameraDir));

			// Camera Light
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
		else
		{
			light = 31.0;
		}
	}

	Frag_WorldPos = worldPos;
	Frag_Data = vec4(vertexLighting ? light : ambient, ModelPos.y, floor(vtx_color.x * 255.0 + 0.5), textureMode);
	float textureId = floor(vtx_color.y * 255.0 + 0.5) + floor(vtx_color.z * 255.0 + 0.5) * 256.0;
	Frag_UvId = vec3(vtx_uv, textureId);
}
