#pragma once
//////////////////////////////////////////////////////////////////////
// PS Vita: CPU portal clipping for the GPU renderer.
// The desktop renderer clips with gl_ClipDistance in the vertex shader,
// reading the portal planes from buffer textures. vitaGL has neither, so
// sector and sprite quads are expanded and clipped on the CPU instead.
//////////////////////////////////////////////////////////////////////
#ifdef TFE_VITA
#include <TFE_System/types.h>

namespace TFE_Jedi
{
	struct VitaClipVtx
	{
		Vec3f pos;
		Vec2f uv;
	};

	enum
	{
		// A quad clipped by N planes has at most 4 + N vertices.
		VITA_CLIP_MAX_VTX = 16,
	};

	// Clip a convex polygon against planes, keeping the side where dot(vec4(pos, 1), plane) >= 0
	// (the same convention as gl_ClipDistance). Returns the final vertex count, 0 if rejected.
	inline s32 vitaClipPolygon(VitaClipVtx* poly, s32 count, const Vec4f* planes, u32 planeCount)
	{
		VitaClipVtx scratch[VITA_CLIP_MAX_VTX];
		VitaClipVtx* src = poly;
		VitaClipVtx* dst = scratch;
		f32 dist[VITA_CLIP_MAX_VTX];

		for (u32 p = 0; p < planeCount && count >= 3; p++)
		{
			const Vec4f& pl = planes[p];
			bool anyOut = false, allOut = true;
			for (s32 i = 0; i < count; i++)
			{
				dist[i] = pl.x*src[i].pos.x + pl.y*src[i].pos.y + pl.z*src[i].pos.z + pl.w;
				if (dist[i] < 0.0f) { anyOut = true; }
				else { allOut = false; }
			}
			if (allOut) { return 0; }
			if (!anyOut) { continue; }

			s32 outCount = 0;
			for (s32 i = 0; i < count && outCount < VITA_CLIP_MAX_VTX - 1; i++)
			{
				const s32 j = (i + 1 < count) ? i + 1 : 0;
				const bool inI = dist[i] >= 0.0f;
				const bool inJ = dist[j] >= 0.0f;
				if (inI) { dst[outCount++] = src[i]; }
				if (inI != inJ)
				{
					const f32 u = dist[i] / (dist[i] - dist[j]);
					VitaClipVtx& v = dst[outCount++];
					v.pos.x = src[i].pos.x + (src[j].pos.x - src[i].pos.x) * u;
					v.pos.y = src[i].pos.y + (src[j].pos.y - src[i].pos.y) * u;
					v.pos.z = src[i].pos.z + (src[j].pos.z - src[i].pos.z) * u;
					v.uv.x  = src[i].uv.x  + (src[j].uv.x  - src[i].uv.x)  * u;
					v.uv.z  = src[i].uv.z  + (src[j].uv.z  - src[i].uv.z)  * u;
				}
			}
			VitaClipVtx* tmp = src; src = dst; dst = tmp;
			count = outCount;
		}

		if (count < 3) { return 0; }
		if (src != poly)
		{
			for (s32 i = 0; i < count; i++) { poly[i] = src[i]; }
		}
		return count;
	}
}
#endif
