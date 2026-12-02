#ifdef OPT_CURVE
#include "Shaders/curve.h"
#endif

varying vec2 Frag_Pos;
varying vec4 Frag_Color;

#ifdef OPT_CURVE
	varying vec4 Frag_ControlAB;
	varying vec2 Frag_ControlC;
	varying vec4 Frag_Offsets;
#else
	varying float Frag_Width;
	varying vec4 Frag_UV;
#endif

#ifdef OPT_BLOOM
	#define Out_Color gl_FragColor
	vec4 Out_Material;
#else
	#define Out_Color gl_FragColor
#endif

#ifdef OPT_CURVE
float calculateCurveAlpha()
{
	// Calculate the distance from the current position to the curve.
	float bt;
#ifdef OPT_CURVE_OFFSETS
	float sd = signedDistQuadraticBezierExact(Frag_Pos, Frag_ControlAB.xy, Frag_ControlC, Frag_ControlAB.zw, bt);
	
	// Signed distance to alpha value based on desired width, alpha, and partial derivatives.
	float width = 2.0;
	float dFx = abs(dFdx(Frag_Pos.x));
    float dFy = abs(dFdy(Frag_Pos.y));
	float dFxy = 1.5 * max(dFx, dFy);
	float alpha = smoothstep(0.0, -dFxy, abs(sd)-width) * Frag_Color.a;

	// Apply up to 4 offsets, 0 = end of offset list.
	float endWidth = 0.001;
	float offsetAlpha = smoothstep(-endWidth, 0.0, bt) * smoothstep(1.0, 1.0-endWidth, bt) * 0.5 * Frag_Color.a;
	// Unrolled (no dynamic vector indexing): offsets after the first 0.0 are ignored.
	vec4 offsetAlphas = offsetAlpha * smoothstep(vec4(0.0), vec4(-dFxy), abs(vec4(sd) - Frag_Offsets) - vec4(width));
	if (Frag_Offsets.x != 0.0)
	{
		alpha = max(alpha, offsetAlphas.x);
		if (Frag_Offsets.y != 0.0)
		{
			alpha = max(alpha, offsetAlphas.y);
			if (Frag_Offsets.z != 0.0)
			{
				alpha = max(alpha, offsetAlphas.z);
				if (Frag_Offsets.w != 0.0) { alpha = max(alpha, offsetAlphas.w); }
			}
		}
	}
#else
	float sd = signedDistQuadraticBezier(Frag_Pos, Frag_ControlAB.xy, Frag_ControlC, Frag_ControlAB.zw, bt);

	// Signed distance to alpha value based on desired width, alpha, and partial derivatives.
	float width = 2.0;
	float dFx = abs(dFdx(Frag_Pos.x));
    float dFy = abs(dFdy(Frag_Pos.y));
	float dFxy = 1.5 * max(dFx, dFy);
	float alpha = smoothstep(0.0, -dFxy, abs(sd)-width) * Frag_Color.a;
#endif

#ifdef OPT_DASHED_LINE
	float L = approximateArcLength(Frag_ControlAB.xy, Frag_ControlAB.zw, Frag_ControlC, bt);
	float fade = smoothstep(0.45, 0.5, fract(L * 0.1));
	alpha *= fade;
#endif

	return alpha;
}
#else
float calculateLineAlpha()
{
	vec2 dir = Frag_UV.zw - Frag_UV.xy;
    float l2 = dot(dir, dir);	// dist^2
    float lt = max(0.0, min(1.0, dot(Frag_Pos - Frag_UV.xy, dir) / l2));
    vec2 proj = Frag_UV.xy + lt * dir;
    float dist = length(Frag_Pos - proj);
    float dFx = abs(dFdx(Frag_Pos.x));
    float dFy = abs(dFdy(Frag_Pos.y));
    float dFxy = 1.5 * max(dFx, dFy);
    float alpha = smoothstep(0.0, -dFxy, dist-Frag_Width) * Frag_Color.a;

#ifdef OPT_DASHED_LINE
	float L = length(lt * dir);
	float fade = smoothstep(0.45, 0.5, fract(L*0.1));
	alpha *= fade;
#endif

	return alpha;
}
#endif

void main()
{
#ifdef OPT_CURVE
	float alpha = calculateCurveAlpha();
#else
	float alpha = calculateLineAlpha();
#endif

    Out_Color.rgb = Frag_Color.rgb * alpha;
    Out_Color.a = alpha;

#ifdef OPT_BLOOM
	Out_Material = vec4(0.0);
#endif
}

