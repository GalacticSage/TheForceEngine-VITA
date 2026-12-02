#include <cstring>

#include <TFE_System/profiler.h>
#include <TFE_System/math.h>
#include <TFE_Asset/modelAsset_jedi.h>
#include <TFE_Game/igame.h>
#include <TFE_Jedi/Level/level.h>
#include <TFE_Jedi/Level/rsector.h>
#include <TFE_Jedi/Level/robject.h>
#include <TFE_Jedi/Level/rtexture.h>
#include <TFE_Jedi/Math/fixedPoint.h>
#include <TFE_Jedi/Math/core_math.h>

#include <TFE_Input/input.h>

#include <TFE_RenderBackend/renderBackend.h>
#include <TFE_RenderBackend/vertexBuffer.h>
#include <TFE_RenderBackend/indexBuffer.h>
#include <TFE_RenderBackend/shader.h>
#include <TFE_RenderBackend/shaderBuffer.h>

#include "sectorDisplayList.h"
#include "frustum.h"
#include "../rcommon.h"
#ifdef TFE_VITA
#include "vitaClip.h"
#include "vitaDebug.h"
#include <vector>
#endif

using namespace TFE_RenderBackend;

namespace TFE_Jedi
{
	// Warning: these IDs must match the PartId used in the vertex shader.
	// Converting to 10-bits.
	enum SegmentPartID
	{
		SPARTID_WALL_MID = 0,
		SPARTID_WALL_TOP,
		SPARTID_WALL_BOT,
		SPARTID_FLOOR,
		SPARTID_CEILING,
		SPARTID_FLOOR_CAP,
		SPARTID_CEIL_CAP,
		SPARTID_WALL_MID_SIGN,
		SPARTID_WALL_TOP_SIGN,
		SPARTID_WALL_BOT_SIGN,
		SPARTID_MASK = 15,

		// Flags
		SPARTID_STRETCH_TO_TOP = 16,
		SPARTID_STRETCH = 32,
		SPARTID_FULLBRIGHT = 64,
		SPARTID_OPAQUE = 128,
		SPARTID_SKY_ADJ = 256,
		SPARTID_SKY = 512,
		SPARTID_COUNT
	};

	// Threshold were matching vertices are too far apart between an adjoin segment and its associated mirror.
	// Used to determine when adjoins are bad for "no wall" setups (which auto-heal the issue in software due to the way the no wall segments are drawn).
	// This value is probably *much* bigger than it should be, but I don't want to accidentally break cases where the adjoin/mirror is split intentionally.
	#define BAD_ADJOIN_THRES 4194304	// FIXED(64)

	// TODO: factor out so the sprite, sector, and geometry passes can use it.
	s32 s_displayCurrentPortalId = 0;
	ShaderBuffer s_displayListPlanesGPU;

	static s32 s_displayListCount[SECTOR_PASS_COUNT];
	static s32 s_displayPlaneCount  = 0;
	static s32 s_displayPortalCount = 0;
	static Vec4f*  s_displayListPos    = nullptr;
	static Vec4ui* s_displayListData   = nullptr;
	static Vec4f*  s_displayListPlanes = nullptr;
	static u32*    s_portalPlaneInfo   = nullptr;
	static Frustum* s_portalFrustumVert = nullptr;
	// GPU Memory size = 32 * SECTOR_PASS_COUNT * MAX_DISP_ITEMS = 64 * MAX_DISP_ITEMS = 64 * 8192 = 512Kb; 64 * 65536 = 4Mb 
	static ShaderBuffer s_displayListPosGPU[SECTOR_PASS_COUNT];
	static ShaderBuffer s_displayListDataGPU[SECTOR_PASS_COUNT];
	static s32 s_posIndex[SECTOR_PASS_COUNT];
	static s32 s_dataIndex[SECTOR_PASS_COUNT];
	static s32 s_planesIndex = -1;
	static s32 s_maxPlaneCount = 0;

	void sdisplayList_init(s32* posIndex, s32* dataIndex, s32 planesIndex)
	{
		TFE_COUNTER(s_displayPortalCount, "GPU Portal Count");
		TFE_COUNTER(s_displayPlaneCount, "GPU Plane Count");
		
		// Allocate CPU buffers
		// CPU Memory size = (32 * SECTOR_PASS_COUNT + 16 * MAX_PORTAL_PLANES) * MAX_DISP_ITEMS
		//                 = 192 * MAX_DISP_ITEMS
		//				   : MAX_DISP_ITEMS = 8192  = 192 * 8192  = 1.5Mb
		//                 : MAX_DISP_ITEMS = 65536 = 192 * 65536 = 12Mb
		// TODO: Can increase the display list size here, up to ShaderBuffer::getMaxSize().
		//       Or reduce size needed to 1 item per wall segment (instead of 5 - 7).
		s_displayListPos    = (Vec4f*)malloc(sizeof(Vec4f) * SECTOR_PASS_COUNT * MAX_DISP_ITEMS);
		s_displayListData   = (Vec4ui*)malloc(sizeof(Vec4ui) * SECTOR_PASS_COUNT * MAX_DISP_ITEMS);
		s_displayListPlanes = (Vec4f*)malloc(sizeof(Vec4f) * MAX_BUFFER_SIZE);
		s_portalPlaneInfo   = (u32*)malloc(sizeof(u32) * MAX_BUFFER_SIZE);
		s_portalFrustumVert = (Frustum*)malloc(sizeof(Frustum) * MAX_PORTAL_LIST);
		if (!s_displayListPos || !s_displayListData || !s_displayListPlanes || !s_portalPlaneInfo || !s_portalFrustumVert)
		{
			TFE_System::logWrite(LOG_ERROR, "GPU Renderer", "Out of memory allocating the sector display list.");
		}
	#ifdef TFE_VITA
		VITA_LOG("Display list buffers: portal frustums %u KB (%s)", (u32)(sizeof(Frustum) * MAX_PORTAL_LIST / 1024), s_portalFrustumVert ? "ok" : "ALLOCATION FAILED");
	#endif

		const ShaderBufferDef bufferDefDisplayListPos  = { 4, sizeof(f32), BUF_CHANNEL_FLOAT };
		const ShaderBufferDef bufferDefDisplayListData = { 4, sizeof(u32), BUF_CHANNEL_UINT };
		for (s32 i = 0; i < SECTOR_PASS_COUNT; i++)
		{
			s_displayListPosGPU[i].create(MAX_DISP_ITEMS, bufferDefDisplayListPos, true);
			s_displayListDataGPU[i].create(MAX_DISP_ITEMS, bufferDefDisplayListData, true);

			s_posIndex[i] = posIndex[i];
			s_dataIndex[i] = dataIndex[i];
		}

		const ShaderBufferDef bufferDefDisplayListPlanes = { 4, sizeof(f32), BUF_CHANNEL_FLOAT };
		s_displayListPlanesGPU.create(MAX_BUFFER_SIZE, bufferDefDisplayListPlanes, true);
		s_planesIndex = planesIndex;

		sdisplayList_clear();
	}

	void sdisplayList_destroy()
	{
		free(s_displayListPos);
		free(s_displayListData);
		free(s_displayListPlanes);
		free(s_portalPlaneInfo);
		free(s_portalFrustumVert);
		s_displayListPos = nullptr;
		s_displayListData = nullptr;
		s_displayListPlanes = nullptr;
		s_portalPlaneInfo = nullptr;
		s_portalFrustumVert = nullptr;

		for (s32 i = 0; i < SECTOR_PASS_COUNT; i++)
		{
			s_displayListPosGPU[i].destroy();
			s_displayListDataGPU[i].destroy();
		}
		s_displayListPlanesGPU.destroy();
	}

	void sdisplayList_clear()
	{
		for (s32 i = 0; i < SECTOR_PASS_COUNT; i++)
		{
			s_displayListCount[i] = 0;
		}
		s_displayPlaneCount = 0;
		s_displayPortalCount = 0;
		s_displayCurrentPortalId = 0;
	}

	void sdisplayList_finish()
	{
	#ifdef TFE_VITA
		// The Vita renderer reads the CPU display list directly in sdisplayList_draw().
		return;
	#endif
		for (s32 i = 0; i < SECTOR_PASS_COUNT; i++)
		{
			if (!s_displayListCount[i]) { continue; }
			assert(s_displayListCount[i] <= MAX_DISP_ITEMS);

			s_displayListPosGPU[i].update(&s_displayListPos[i*MAX_DISP_ITEMS], sizeof(Vec4f) * s_displayListCount[i]);
			s_displayListDataGPU[i].update(&s_displayListData[i*MAX_DISP_ITEMS], sizeof(Vec4ui) * s_displayListCount[i]);
		}

		if (s_displayPlaneCount)
		{
			s_displayListPlanesGPU.update(s_displayListPlanes, sizeof(Vec4f) * s_displayPlaneCount);
		}
	}
		
	u32 sdisplayList_getPlanesFromPortal(u32 portalId, u32 planeType, Vec4f* outPlanes)
	{
		if (portalId == 0) { return 0u; }
		const u32 planeInfo = sdisplayList_getPackedPortalInfo(portalId);
		const u32 count  = UNPACK_PORTAL_INFO_COUNT(planeInfo);
		const u32 offset = UNPACK_PORTAL_INFO_OFFSET(planeInfo);
		const Vec4f* planes = &s_displayListPlanes[offset];

		if ((planeType & PLANE_TYPE_BOTH) == PLANE_TYPE_BOTH)
		{
			for (u32 i = 0; i < count; i++)
			{
				outPlanes[i] = planes[i];
			}
			return count;
		}

		u32 finalCount = 0;
		for (u32 i = 0; i < count && finalCount < MAX_PORTAL_PLANES; i++)
		{
			if ((planes[i].y > 0.0f && (planeType & PLANE_TYPE_TOP)) || (planes[i].y < 0.0f && (planeType & PLANE_TYPE_BOT)))
			{
				outPlanes[finalCount++] = planes[i];
			}
		}
		return finalCount;
	}

	u32 sdisplayList_getPackedPortalInfo(s32 portalId)
	{
		s32 portalIndex = portalId - 1;
		if (portalIndex < 0)
		{
			return 0;
		}
		return s_portalPlaneInfo[portalIndex];
	}
		
	bool sdisplayList_addPortal(Vec3f p0, Vec3f p1, s32 parentPortalId)
	{
		if (s_displayPortalCount >= MAX_PORTAL_LIST) { return false; }
		const Vec3f botEdge[] =
		{
			{ p0.x, p1.y, p0.z },
			{ p1.x, p1.y, p1.z },
		};
		const Vec3f topEdge[] =
		{
			{ p1.x, p0.y, p1.z },
			{ p0.x, p0.y, p0.z },
		};
		
		if (parentPortalId > 0)
		{
			Polygon clipped;
			s32 parentPortalIndex = parentPortalId - 1;
			if (frustum_clipQuadToPlanes(s_portalFrustumVert[parentPortalIndex].planeCount, s_portalFrustumVert[parentPortalIndex].planes, botEdge[0], topEdge[0], &clipped))
			{
				// Build a new frustum.
				u32& count = s_portalFrustumVert[s_displayPortalCount].planeCount;
				Vec4f* plane = s_portalFrustumVert[s_displayPortalCount].planes;
				count = 0;
				for (s32 i = 0; i < clipped.vertexCount; i++)
				{
					const s32 a = i, b = (i + 1) % clipped.vertexCount;
					if (fabsf(clipped.vtx[a].x - clipped.vtx[b].x) > FLT_EPSILON || fabsf(clipped.vtx[a].z - clipped.vtx[b].z) > FLT_EPSILON)
					{
						Vec3f edge[] = { clipped.vtx[a], clipped.vtx[b] };
						plane[count++] = frustum_calculatePlaneFromEdge(edge);
					}
				}
				s_maxPlaneCount = max((s32)count, (s32)s_maxPlaneCount);
				assert(s_maxPlaneCount <= FRUSTUM_PLANE_MAX);

				// Add left and right planes if there is enough room...
				// This is so that caps are properly clipped.
				if (count <= 6)
				{
					for (s32 i = 0; i < clipped.vertexCount && count < MAX_PORTAL_PLANES; i++)
					{
						const s32 a = i, b = (i + 1) % clipped.vertexCount;
						if (fabsf(clipped.vtx[a].x - clipped.vtx[b].x) <= FLT_EPSILON && fabsf(clipped.vtx[a].z - clipped.vtx[b].z) <= FLT_EPSILON)
						{
							Vec3f edge[] = { clipped.vtx[a], clipped.vtx[b] };
							plane[count++] = frustum_calculatePlaneFromEdge(edge);
						}
					}
				}
			}
			else
			{
				return false;
			}
		}
		else
		{
			s_portalFrustumVert[s_displayPortalCount].planeCount = 2;
			s_portalFrustumVert[s_displayPortalCount].planes[0] = frustum_calculatePlaneFromEdge(botEdge);
			s_portalFrustumVert[s_displayPortalCount].planes[1] = frustum_calculatePlaneFromEdge(topEdge);

			// Add left and right planes if there is enough room...
			// This is so that caps are properly clipped.
			const Vec3f leftEdge[] =
			{
				{ p0.x, p0.y, p0.z },
				{ p0.x, p1.y, p0.z },
			};
			const Vec3f rightEdge[] =
			{
				{ p1.x, p1.y, p1.z },
				{ p1.x, p0.y, p1.z },
			};

			s_portalFrustumVert[s_displayPortalCount].planeCount += 2;
			s_portalFrustumVert[s_displayPortalCount].planes[2] = frustum_calculatePlaneFromEdge(leftEdge);
			s_portalFrustumVert[s_displayPortalCount].planes[3] = frustum_calculatePlaneFromEdge(rightEdge);
		}

		const u32 planeCount = min((s32)MAX_PORTAL_PLANES, (s32)(s_portalFrustumVert[s_displayPortalCount].planeCount));
		if (s_displayPortalCount + planeCount < MAX_BUFFER_SIZE)
		{
			s_portalPlaneInfo[s_displayPortalCount] = PACK_PORTAL_INFO(s_displayPlaneCount, planeCount);

			// The new planes either match the parent or are created from the edges.
			const Frustum* frust = &s_portalFrustumVert[s_displayPortalCount];
			Vec4f* outPlanes = &s_displayListPlanes[s_displayPlaneCount];
			for (u32 i = 0; i < planeCount; i++)
			{
				outPlanes[i] = frust->planes[i];
				s_displayPlaneCount++;
			}

			s_displayCurrentPortalId = 1 + s_displayPortalCount;
			s_displayPortalCount++;
		}
		else
		{
			TFE_System::logWrite(LOG_WARNING, "GPU Renderer", "Too many portal planes.");
			assert(0);
		}
		return true;
	}

	void addDisplayListItem(const Vec4f pos, const Vec4ui data, const SectorPass bufferIndex)
	{
		assert(s_displayListCount[bufferIndex] < MAX_DISP_ITEMS);
		if (s_displayListCount[bufferIndex] >= MAX_DISP_ITEMS)
		{
			return;
		}

		const s32 index = s_displayListCount[bufferIndex] + MAX_DISP_ITEMS*bufferIndex;
		s_displayListCount[bufferIndex]++;

		s_displayListPos[index] = pos;
		s_displayListData[index] = data;
	}

	void reverseOrder(const SectorPass bufferIndex)
	{
		const s32 startIndex = MAX_DISP_ITEMS * bufferIndex;
		const s32 count = s_displayListCount[bufferIndex];
		const s32 swapCount = count >> 1;

		// Use floor(count/2) swaps to reverse the order in-place.
		// There are generally very few transparent edges - usually less than 10
		// (so less than 5 swaps).
		for (s32 i = 0; i < swapCount; i++)
		{
			std::swap( s_displayListPos[startIndex+i],  s_displayListPos[startIndex + count - 1 - i]);
			std::swap(s_displayListData[startIndex+i], s_displayListData[startIndex + count - 1 - i]);
		}
	}

	void sdisplayList_fixupTrans()
	{
		reverseOrder(SECTOR_PASS_TRANS);
	}
		
	/*********************************
	Current GPU Renderer Limits:
	* Walls - 65536 per sector   (because of wallGpuId)
	          16.7M total due to storing wall start as a float.
	* Textures (unique) - 16384  (because of texture packer)
	* Sectors - 4M               (because of nextId, 0xfffffc00 = no sector)
	**********************************/
	void sdisplayList_addSegment(RSector* curSector, GPUCachedSector* cached, SegmentClipped* wallSeg, bool forceTreatAsSolid)
	{
		s32 wallId = wallSeg->seg->id;
		RWall* srcWall = &curSector->walls[wallId];
		RSector* nextSector = srcWall->nextSector;
		// Mark only visible walls as being rendered.
		srcWall->seen = JTRUE;

		// Limit 65536 walls **per sector**.
		u32 wallGpuId = u32(wallId) << 16u;
		u32 flip = (((srcWall->flags1 & WF1_FLIP_HORIZ) != 0) ? 1 : 0) << 6u;
		// Add 32 so the value is unsigned and easy to decode in the shader (just subtract 32).
		// Values should never to larger than [-31,31] but clamp just in case (larger values would have no effect anyway).
		u32 wallLight = u32(32 + clamp(floor16(srcWall->wallLight), -31, 31));
		u32 nextId = nextSector ? u32(nextSector->index) << 10u : 0xfffffc00;
		u32 portalInfo = sdisplayList_getPackedPortalInfo(s_displayCurrentPortalId) << 7u;

		assert(srcWall->sector == curSector);
		const bool noWallDraw = (curSector->flags1 & SEC_FLAGS1_NOWALL_DRAW) && ((curSector->flags1 & SEC_FLAGS1_EXTERIOR) || (curSector->flags1 & SEC_FLAGS1_PIT));
		bool noTop = false;
		bool stretchToTop = false;

		Vec4f pos = { wallSeg->v0.x, wallSeg->v0.z, wallSeg->v1.x, wallSeg->v1.z };
		Vec4ui data = {  nextId/*partId | nextSector*/, (u32)curSector->index/*sectorId*/,
				    		   wallLight | portalInfo, 0u/*textureId*/ };

		// TFE fullbright cheat (LABRIGHT); if enabled, add fullbright flag to the flags field:
		if (s_fullBright) data.x |= SPARTID_FULLBRIGHT;

		if (nextSector)
		{
			if (!(curSector->flags1 & SEC_FLAGS1_EXTERIOR) && (nextSector->flags1 & SEC_FLAGS1_EXTERIOR) && curSector->ceilingHeight < nextSector->ceilingHeight)
			{
				noTop = true;
			}
			if ((curSector->flags1 & SEC_FLAGS1_EXTERIOR) && (curSector->flags1 & SEC_FLAGS1_EXT_ADJ) && (srcWall->flags1 & WF1_ADJ_MID_TEX) &&
				(nextSector->flags1 & SEC_FLAGS1_EXTERIOR) && (nextSector->flags1 & SEC_FLAGS1_EXT_ADJ))
			{
				stretchToTop = true;
			}

			// At least one mod has a "no wall" scenario where an invalid adjoin is causing a gap to show up in a sky.
			// In software, this is handled because of the way "no wall" drawing works.
			// For GPU Rendering, we have to manually check if the adjoin is valid.
			if ((curSector->flags1 & SEC_FLAGS1_EXTERIOR) && (curSector->flags1 & SEC_FLAGS1_NOWALL_DRAW))
			{
				// Check to see if the next sector is valid.
				if (srcWall->mirrorWall)
				{
					fixed16_16 dx = TFE_Jedi::abs(srcWall->w0->x - srcWall->mirrorWall->w1->x);
					fixed16_16 dz = TFE_Jedi::abs(srcWall->w0->z - srcWall->mirrorWall->w1->z);
					if (dx > BAD_ADJOIN_THRES || dz > BAD_ADJOIN_THRES)
					{
						nextSector = nullptr;
					}
				}
				else
				{
					nextSector = nullptr;
				}
			}
		}

		//////////////////////////////
		// Mid
		//////////////////////////////
		if (!nextSector || forceTreatAsSolid)
		{
			if (noWallDraw || forceTreatAsSolid)
			{
				// If the floor and ceiling textures are different, split into two.
				// Since no next sector is required, this is treated as a solid wall, the space is re-used as flags to differeniate between the three cases:
				// (0) Both above and below the horizon using the same texture (the ceiling).
				// (1) Below the horizon line, using the floor or wall texture.
				// (2) Above the horizon line, using the ceiling or wall texture.
				if (curSector->floorTex == curSector->ceilTex)
				{
					// Above AND below the horizon line (single quad).
					u32 flags = 0;
					addDisplayListItem(pos, { flags | SPARTID_WALL_MID | SPARTID_SKY, data.y, data.z,
						wallGpuId | (curSector->ceilTex && *curSector->ceilTex ? (*curSector->ceilTex)->textureId : 0) }, SECTOR_PASS_OPAQUE);
				}
				else
				{
					// Below the horizon line.
					u32 flags = ((curSector->flags1 & SEC_FLAGS1_PIT) || forceTreatAsSolid) ? (1 << 10) : (3 << 10);
					u32 texId = ((curSector->flags1 & SEC_FLAGS1_PIT) || forceTreatAsSolid) ?
						(curSector->floorTex && *curSector->floorTex ? (*curSector->floorTex)->textureId : 0) :
						(srcWall->midTex ? srcWall->midTex->textureId : 0);
					addDisplayListItem(pos, { flags | SPARTID_WALL_MID | SPARTID_SKY, data.y, data.z,
						wallGpuId | texId }, SECTOR_PASS_OPAQUE);

					// Above the horizon line.
					texId = ((curSector->flags1 & SEC_FLAGS1_EXTERIOR) || forceTreatAsSolid) ?
						(curSector->ceilTex && *curSector->ceilTex ? (*curSector->ceilTex)->textureId : 0) :
						(srcWall->midTex ? srcWall->midTex->textureId : 0);
					flags = ((curSector->flags1 & SEC_FLAGS1_EXTERIOR) || forceTreatAsSolid) ? (2 << 10) : (4 << 10);
					addDisplayListItem(pos, { flags | SPARTID_WALL_MID | SPARTID_SKY, data.y, data.z,
						wallGpuId | texId }, SECTOR_PASS_OPAQUE);
				}
			}
			else
			{
				addDisplayListItem(pos, {data.x | SPARTID_WALL_MID, data.y, data.z | flip,
					wallGpuId | (srcWall->midTex ? srcWall->midTex->textureId : 0) }, SECTOR_PASS_OPAQUE);
			}
		}
		else if (srcWall->midTex && nextSector && (srcWall->flags1 & WF1_ADJ_MID_TEX))
		{
			// Funky stretching adjoins...
			if (!(curSector->flags1 & SEC_FLAGS1_EXTERIOR) && (nextSector->flags1 & SEC_FLAGS1_EXTERIOR) && curSector->ceilingHeight < nextSector->ceilingHeight)
			{
				// Transparent mid-texture.
				addDisplayListItem(pos, { data.x | SPARTID_WALL_MID | SPARTID_STRETCH, data.y, data.z | flip,
					wallGpuId | (srcWall->midTex ? srcWall->midTex->textureId : 0) }, SECTOR_PASS_TRANS);
			}
			else if (stretchToTop)
			{
				// Transparent mid-texture.
				addDisplayListItem(pos, { data.x | SPARTID_WALL_MID | SPARTID_STRETCH_TO_TOP, data.y, data.z | flip,
					wallGpuId | (srcWall->midTex ? srcWall->midTex->textureId : 0) }, SECTOR_PASS_TRANS);
			}
			else
			{
				// Transparent mid-texture.
				addDisplayListItem(pos, {data.x | SPARTID_WALL_MID, data.y, data.z | flip,
					wallGpuId | (srcWall->midTex ? srcWall->midTex->textureId : 0) }, SECTOR_PASS_TRANS);
			}
		}

		//////////////////////////////
		// Top and Bottom
		//////////////////////////////
		if ((srcWall->drawFlags & WDF_TOP) && nextSector && !(nextSector->flags1 & SEC_FLAGS1_EXT_ADJ) && !noWallDraw && !noTop)
		{
			addDisplayListItem(pos, {data.x | SPARTID_WALL_TOP, data.y, data.z | flip,
				wallGpuId | (srcWall->topTex ? srcWall->topTex->textureId : 0) }, SECTOR_PASS_OPAQUE);
		}
		else if ((srcWall->drawFlags & WDF_TOP) && nextSector && noWallDraw && !noTop)
		{
			addDisplayListItem(pos, { data.x | SPARTID_WALL_TOP | SPARTID_SKY, data.y, data.z | flip,
				wallGpuId | (curSector->ceilTex && *curSector->ceilTex ? (*curSector->ceilTex)->textureId : 0u) }, SECTOR_PASS_OPAQUE);
		}
		else if ((srcWall->drawFlags & WDF_TOP) && nextSector && (nextSector->flags1 & SEC_FLAGS1_EXT_ADJ) && !(curSector->flags1 & SEC_FLAGS1_EXTERIOR) && !noTop)
		{
			addDisplayListItem(pos, { data.x | SPARTID_WALL_TOP | SPARTID_SKY, data.y, data.z | flip,
				wallGpuId | (nextSector->ceilTex && *nextSector->ceilTex ? (*nextSector->ceilTex)->textureId : 0u) }, SECTOR_PASS_OPAQUE);
		}

		if ((srcWall->drawFlags & WDF_BOT) && nextSector && !(nextSector->flags1 & SEC_FLAGS1_EXT_FLOOR_ADJ) && !noWallDraw)
		{
			addDisplayListItem(pos, { data.x | SPARTID_WALL_BOT, data.y, data.z | flip,
				wallGpuId | (srcWall->botTex ? srcWall->botTex->textureId : 0) }, SECTOR_PASS_OPAQUE);
		}
		else if ((srcWall->drawFlags & WDF_BOT) && nextSector && noWallDraw)
		{
			addDisplayListItem(pos, { data.x | SPARTID_WALL_BOT | SPARTID_SKY, data.y, data.z | flip,
				wallGpuId | (curSector->floorTex && *curSector->floorTex ? (*curSector->floorTex)->textureId : 0u) }, SECTOR_PASS_OPAQUE);
		}
		// If there is an exterior pit adjoin, we only add an item if the current sector is *not* a pit.
		else if ((srcWall->drawFlags & WDF_BOT) && nextSector && (nextSector->flags1 & SEC_FLAGS1_EXT_FLOOR_ADJ) && !(curSector->flags1 & SEC_FLAGS1_PIT))
		{
			addDisplayListItem(pos, { data.x | SPARTID_WALL_BOT | SPARTID_SKY, data.y, data.z | flip,
				wallGpuId | (nextSector->floorTex && *nextSector->floorTex ? (*nextSector->floorTex)->textureId : 0u) }, SECTOR_PASS_OPAQUE);
		}

		//////////////////////////////
		// Sign
		//////////////////////////////
		if (srcWall->signTex && *srcWall->signTex)
		{
			const u32 signGpuId = wallGpuId | (*srcWall->signTex)->textureId;
			u32 signFlags = data.x;
			if (srcWall->flags1 & WF1_ILLUM_SIGN)
			{
				signFlags |= SPARTID_FULLBRIGHT;
			}
			if (!((*srcWall->signTex)->flags & OPACITY_TRANS))
			{
				signFlags |= SPARTID_OPAQUE;
			}
			
			// If there is a bottom texture, it goes there..
			if ((srcWall->drawFlags & WDF_BOT) && nextSector && !(nextSector->flags1 & SEC_FLAGS1_EXT_FLOOR_ADJ))
			{
				addDisplayListItem(pos, { signFlags | SPARTID_WALL_BOT_SIGN, data.y, data.z, signGpuId }, SECTOR_PASS_TRANS);
			}
			// Otherwise if there is a top
			else if ((srcWall->drawFlags & WDF_TOP) && nextSector && !(nextSector->flags1 & SEC_FLAGS1_EXT_ADJ))
			{
				addDisplayListItem(pos, { signFlags | SPARTID_WALL_TOP_SIGN, data.y, data.z, signGpuId }, SECTOR_PASS_TRANS);
			}
			// And finally mid.
			else if (srcWall->midTex && srcWall->drawFlags == WDF_MIDDLE && !nextSector)
			{
				addDisplayListItem(pos, { signFlags | SPARTID_WALL_MID_SIGN, data.y, data.z, signGpuId }, SECTOR_PASS_TRANS);
			}
		}

		//////////////////////////////
		// Flats
		//////////////////////////////
		u32 floorSkyFlags = 0u;
		u32 ceilSkyFlags = 0u;
		if (curSector->flags1 & SEC_FLAGS1_PIT)
		{
			floorSkyFlags |= SPARTID_SKY;
			// Special handling for the NoWall flag.
			if (nextSector && (nextSector->flags1 & SEC_FLAGS1_EXT_FLOOR_ADJ) && !(curSector->flags1 & SEC_FLAGS1_NOWALL_DRAW))
			{
				floorSkyFlags |= SPARTID_SKY_ADJ;
			}
		}
		if (curSector->flags1 & SEC_FLAGS1_EXTERIOR)
		{
			ceilSkyFlags |= SPARTID_SKY;
			// Special handling for the NoWall flag.
			if (nextSector && (nextSector->flags1 & SEC_FLAGS1_EXT_ADJ) && !(curSector->flags1 & SEC_FLAGS1_NOWALL_DRAW))
			{
				ceilSkyFlags |= SPARTID_SKY_ADJ;
			}
		}

		// Floor
		addDisplayListItem(pos, {data.x | SPARTID_FLOOR | floorSkyFlags, data.y, data.z,
			curSector->floorTex && *curSector->floorTex ? (*curSector->floorTex)->textureId : 0u }, SECTOR_PASS_OPAQUE);
		addDisplayListItem(pos, { data.x | SPARTID_FLOOR_CAP | floorSkyFlags, data.y, data.z,
			curSector->floorTex && *curSector->floorTex ? (*curSector->floorTex)->textureId : 0u }, SECTOR_PASS_OPAQUE);

		// Ceiling
		addDisplayListItem(pos, { data.x | SPARTID_CEILING | ceilSkyFlags, data.y, data.z,
			curSector->ceilTex && *curSector->ceilTex ? (*curSector->ceilTex)->textureId : 0u }, SECTOR_PASS_OPAQUE);
		addDisplayListItem(pos, { data.x | SPARTID_CEIL_CAP | ceilSkyFlags, data.y, data.z,
			curSector->ceilTex && *curSector->ceilTex ? (*curSector->ceilTex)->textureId : 0u }, SECTOR_PASS_OPAQUE);
	}

	s32 sdisplayList_getSize(SectorPass passId)
	{
		return s_displayListCount[passId];
	}

#ifdef TFE_VITA
	////////////////////////////////////////////////////////////////////
	// PS Vita: CPU geometry expansion.
	// This is a C++ port of gpu_render_wall.vert: each display list item
	// is expanded into a quad, the sector/wall/texture data the vertex
	// shader would read from buffer textures is resolved here, and the
	// quad is clipped against its portal planes (gl_ClipDistance on desktop).
	////////////////////////////////////////////////////////////////////
	extern Vec3f s_cameraPos;
	extern Mat3  s_cameraMtx;

	struct VitaWallVertex
	{
		Vec3f pos;		// world position
		Vec4f uv;		// Frag_Uv
		Vec4f color;	// Frag_Color
		Vec4f texData;	// Texture_Data
		Vec4f texInfo;	// atlas x, y, width, height
		Vec4f misc;		// atlas page, flags, scale, z bias
	};

	static const AttributeMapping c_vitaWallAttrMapping[] =
	{
		{ATTR_POS,   ATYPE_FLOAT, 3, 0, false},
		{ATTR_UV,    ATYPE_FLOAT, 4, 0, false},
		{ATTR_COLOR, ATYPE_FLOAT, 4, 0, false},
		{ATTR_NRM,   ATYPE_FLOAT, 4, 0, false},
		{ATTR_UV1,   ATYPE_FLOAT, 4, 0, false},
		{ATTR_UV2,   ATYPE_FLOAT, 4, 0, false},
	};

	static VertexBuffer s_vitaWallVb;
	static IndexBuffer  s_vitaWallIb;
	static std::vector<VitaWallVertex> s_vitaWallVtx;
	static std::vector<u32> s_vitaBatchIdx[VITA_BATCH_COUNT * VITA_BATCH_PAGES];
	static std::vector<u32> s_vitaWallIdx;

	static const Vec4f* s_vitaSectors = nullptr;
	static const Vec4f* s_vitaWalls = nullptr;
	static const Vec4i* s_vitaTextureTable = nullptr;
	static s32 s_vitaSectorCount = 0;
	static s32 s_vitaWallCount = 0;
	static s32 s_vitaTextureCount = 0;

	void sdisplayList_setVitaSource(const Vec4f* sectors, s32 sectorCount, const Vec4f* walls, s32 wallCount, const Vec4i* textureTable, s32 textureCount)
	{
		s_vitaSectors = sectors;
		s_vitaSectorCount = sectorCount;
		s_vitaWalls = walls;
		s_vitaWallCount = wallCount;
		s_vitaTextureTable = textureTable;
		s_vitaTextureCount = textureCount;
	}

	// Out of range reads return zero, matching texelFetch() on a buffer texture.
	static inline Vec4f vitaSector(s32 index)
	{
		if (!s_vitaSectors || index < 0 || index >= s_vitaSectorCount * 2) { return { 0.0f, 0.0f, 0.0f, 0.0f }; }
		return s_vitaSectors[index];
	}

	static inline Vec4f vitaWall(s32 index)
	{
		if (!s_vitaWalls || index < 0 || index >= s_vitaWallCount * 3) { return { 0.0f, 0.0f, 0.0f, 0.0f }; }
		return s_vitaWalls[index];
	}

	// Decode a texture table entry into the atlas rectangle and page.
	void vita_getTextureInfo(const Vec4i* table, s32 count, s32 id, Vec4f* info, f32* layer)
	{
		if (!table || id < 0 || id >= count)
		{
			*info = { 0.0f, 0.0f, 1.0f, 1.0f };
			*layer = 0.0f;
			return;
		}
		const Vec4i entry = table[id];
		info->x = f32(entry.x & 4095);
		info->y = f32(entry.y & 4095);
		info->z = f32(max(1, entry.z & 32767));
		info->w = f32(max(1, entry.w & 32767));
		*layer = f32((entry.x >> 12) & 15);
	}

	static void vita_expandItem(const Vec4f& positions, const Vec4ui& data, bool transPass)
	{
		const Vec3f cameraPos = s_cameraPos;
		const u32 dx = data.x;
		bool sky = (dx & 512u) != 0u;
		const bool skyAdj = (dx & 256u) != 0u;
		const bool fullbright = (dx & 64u) != 0u;
		const bool opaque = (dx & 128u) != 0u;
		const bool stretch = (dx & 32u) != 0u;
		const bool stretchToTop = (dx & 16u) != 0u;
		const s32 partId = s32(dx & 15u);

		const s32 nextId = s32(dx >> 10u);
		const s32 sectorId = s32(data.y);
		const s32 lightOffset = s32(data.z & 63u) - 32;
		const f32 flags = (fullbright ? 1.0f : 0.0f) + (opaque ? 2.0f : 0.0f);
		const bool flip = (data.z & 64u) != 0u;
		f32 scale = 1.0f;

		const u32 portalInfo = data.z >> 7u;
		const u32 portalCount = (portalInfo >> 16u) & 15u;
		const u32 portalOffset = portalInfo & 65535u;

		s32 wallId = s32(data.w >> 16u);
		const s32 textureId = s32(data.w & 65535u);

		// Get the current sector heights.
		const Vec4f sectorData = vitaSector(sectorId * 2);
		const f32 floorHeight = sectorData.x;
		const f32 ceilHeight = sectorData.y;
		const f32 sectorAmbient = sectorData.z;
		wallId += s32(sectorData.w + 0.5f);

		const Vec2f pA = { positions.x, positions.y };
		const Vec2f pB = { positions.z, positions.w };

		// Corner layout matches the shader's vertexId: 0,1 = top (A, B); 2,3 = bottom (A, B).
		VitaClipVtx quad[VITA_CLIP_MAX_VTX];
		f32 yTop = ceilHeight, yBot = floorHeight;
		Vec4f uv = { 0.0f, 0.0f, 0.0f, 0.0f };
		Vec4f color = { 0.0f, 0.0f, sectorAmbient, flip ? 1.0f : 0.0f };
		Vec4f texData = { 0.0f, 0.0f, 0.0f, 0.0f };
		f32 zbias = 0.0f;
		bool isCap = false;
		s32 capFlatIndex = 0;

		if (transPass || partId < 3)	// Wall
		{
			f32 texBase = floorHeight;
			if (transPass)
			{
				uv.y = 0.0f;
				if (partId == 7)  // Mid Sign
				{
					const Vec4f w1 = vitaWall(wallId * 3 + 1);
					uv.z = w1.z; uv.w = w1.w;
					zbias = -0.00005f;
				}
				else if (partId == 8) // Top Sign
				{
					const Vec4f w1 = vitaWall(wallId * 3 + 1);
					uv.z = w1.z; uv.w = w1.w;

					const f32 nextTop = vitaSector(nextId * 2).y;
					const f32 curTop = min(floorHeight, max(nextTop, ceilHeight));
					yBot = curTop;
					texBase = nextTop;
					zbias = -0.00005f;
				}
				else if (partId == 9) // Bottom Sign
				{
					const Vec4f w1 = vitaWall(wallId * 3 + 1);
					uv.z = w1.z; uv.w = w1.w;

					const f32 nextBot = vitaSector(nextId * 2).x;
					const f32 curBot = max(ceilHeight, min(nextBot, floorHeight));
					yTop = curBot;
					zbias = -0.00005f;
				}
				else  // Transparent Mid-texture
				{
					const Vec4f w1 = vitaWall(wallId * 3 + 1);
					uv.z = w1.x; uv.w = w1.y;
					uv.y = 2.0f;

					if (nextId < 4194303)	//1<<22 - 1
					{
						const Vec4f nextHeights = vitaSector(nextId * 2);
						f32 y0;
						if (stretchToTop)
						{
							// Top of the frustum when looking forward.
							const f32 cx = (positions.x + positions.z) * 0.5f - cameraPos.x;
							const f32 cz = (positions.y + positions.w) * 0.5f - cameraPos.z;
							f32 d = sqrtf(cx*cx + cz*cz) * 0.625f;
							// CameraView[1].y (the matrix diagonal, so the layout does not matter).
							d /= s_cameraMtx.data[4];
							y0 = cameraPos.y - min(100.0f, d);
						}
						else
						{
							y0 = stretch ? min(floorHeight, ceilHeight) : min(floorHeight, max(nextHeights.y, ceilHeight));
						}
						const f32 y1 = max(ceilHeight, min(nextHeights.x, floorHeight));
						texBase = y1;
						scale = fabsf((min(floorHeight, max(nextHeights.y, ceilHeight)) - y1) / (y0 - y1));
						yTop = y0;
						yBot = y1;
					}
					zbias = -0.00005f;
				}
			}
			else
			{
				if (partId == 1) // Top
				{
					const Vec4f nextTopBot = vitaSector(nextId * 2);
					texBase = nextTopBot.y;
					// Handle the case where the floor is higher than the ceiling.
					const f32 nextTop = min(nextTopBot.x, nextTopBot.y);
					const f32 curTop = min(floorHeight, max(nextTop, ceilHeight));
					yBot = curTop;
					const Vec4f w2 = vitaWall(wallId * 3 + 2);
					uv.z = w2.z; uv.w = w2.w;

					if (sky)
					{
						const Vec4f sectorTexOffsets = vitaSector(sectorId * 2 + 1);
						texData.x = sectorTexOffsets.z; texData.y = sectorTexOffsets.w;
					}
				}
				else if (partId == 2) // Bottom
				{
					const f32 nextBot = vitaSector(nextId * 2).x;
					const f32 curBot = max(ceilHeight, min(nextBot, floorHeight));
					yTop = curBot;
					const Vec4f w2 = vitaWall(wallId * 3 + 2);
					uv.z = w2.x; uv.w = w2.y;

					if (sky)
					{
						const Vec4f sectorTexOffsets = vitaSector(sectorId * 2 + 1);
						texData.x = sectorTexOffsets.x; texData.y = sectorTexOffsets.y;
					}
				}
				else if (sky) // Mid-sky
				{
					// nextId holds flags in this case.
					s32 flatIndex = 1;
					if (nextId == 1)	// floor
					{
						yTop = cameraPos.y;
						flatIndex = 0;
					}
					else if (nextId == 2)	// ceiling
					{
						yBot = cameraPos.y;
					}
					else if (nextId == 3)   // floor but not really sky
					{
						yTop = cameraPos.y;
						const Vec4f w1 = vitaWall(wallId * 3 + 1);
						uv.z = w1.x; uv.w = w1.y;
						sky = false;
						flatIndex = 0;
					}
					else if (nextId == 4)	// ceiling but not really sky
					{
						yBot = cameraPos.y;
						const Vec4f w1 = vitaWall(wallId * 3 + 1);
						uv.z = w1.x; uv.w = w1.y;
						sky = false;
					}
					const Vec4f sectorTexOffsets = vitaSector(sectorId * 2 + 1);
					texData.x = (flatIndex == 0) ? sectorTexOffsets.x : sectorTexOffsets.z;
					texData.y = (flatIndex == 0) ? sectorTexOffsets.y : sectorTexOffsets.w;
				}
				else
				{
					const Vec4f w1 = vitaWall(wallId * 3 + 1);
					uv.z = w1.x; uv.w = w1.y;
				}
				uv.y = sky ? 3.0f : 2.0f;
			}

			if (!sky)
			{
				texData = vitaWall(wallId * 3);
			}
			uv.x = texBase;
			color.x = f32(lightOffset);
			color.y = 32.0f;
		}
		else if (partId < 5)	// Flat
		{
			const f32 extrusion = 200.0f;
			const s32 flatIndex = partId - 3;	// 0 = floor, 1 = ceiling.
			f32 y0 = (flatIndex == 0) ? floorHeight : ceilHeight - extrusion;
			f32 y1 = (flatIndex == 0) ? floorHeight + extrusion : ceilHeight;
			if (skyAdj)
			{
				if (flatIndex == 0) { y0 += 100.0f; }
				else { y1 -= 100.0f; }
			}
			yTop = y0;
			yBot = y1;
			color.x = 0.0f;
			color.y = f32(48 + 16 * (1 - flatIndex));

			const f32 planeHeight = (flatIndex == 0) ? floorHeight : ceilHeight;
			uv.x = planeHeight - cameraPos.y;
			uv.y = sky ? 3.0f : 1.0f;

			const Vec4f sectorTexOffsets = vitaSector(sectorId * 2 + 1);
			texData.x = (flatIndex == 0) ? sectorTexOffsets.x : sectorTexOffsets.z;
			texData.y = (flatIndex == 0) ? sectorTexOffsets.y : sectorTexOffsets.w;
			zbias = -0.00005f;
		}
		else // Cap
		{
			const f32 extrusion = 200.0f;
			capFlatIndex = partId - 5;	// 0 = floor, 1 = ceiling.
			isCap = true;
			yTop = yBot = (capFlatIndex == 0) ? floorHeight + extrusion : ceilHeight - extrusion;
			color.x = 0.0f;
			color.y = f32(48 + 16 * (1 - capFlatIndex));

			const f32 planeHeight = (capFlatIndex == 0) ? floorHeight : ceilHeight;
			uv.x = planeHeight - cameraPos.y;
			uv.y = sky ? 3.0f : 1.0f;

			const Vec4f sectorTexOffsets = vitaSector(sectorId * 2 + 1);
			texData.x = (capFlatIndex == 0) ? sectorTexOffsets.x : sectorTexOffsets.z;
			texData.y = (capFlatIndex == 0) ? sectorTexOffsets.y : sectorTexOffsets.w;
		}

		// Build the quad as a convex polygon: vertex ids 0, 1, 3, 2.
		static const s32 c_polyOrder[4] = { 0, 1, 3, 2 };
		for (s32 i = 0; i < 4; i++)
		{
			const s32 vertexId = c_polyOrder[i];
			Vec2f xz = (vertexId & 1) == 0 ? pA : pB;
			if (isCap && !((capFlatIndex == 0 && vertexId < 2) || (capFlatIndex == 1 && vertexId >= 2)))
			{
				// Projected position at infinity, clamped in y.
				xz = { cameraPos.x, cameraPos.z };
			}
			quad[i].pos = { xz.x, vertexId < 2 ? yTop : yBot, xz.z };
			quad[i].uv = { 0.0f, 0.0f };
		}

		s32 vertexCount = 4;
		if (portalCount)
		{
			vertexCount = vitaClipPolygon(quad, 4, &s_displayListPlanes[portalOffset], min(portalCount, (u32)MAX_PORTAL_PLANES));
			if (!vertexCount) { return; }
		}

		Vec4f texInfo;
		f32 layer;
		vita_getTextureInfo(s_vitaTextureTable, s_vitaTextureCount, textureId, &texInfo, &layer);
		const Vec4f misc = { layer, flags, scale, zbias };

		// Pick the batch (shader variant): the part type is encoded in uv.y (3 = sky, 2 = wall, 1 = flat, 0 = sign).
		VitaSectorBatch batch;
		if (transPass) { batch = VITA_BATCH_WALL; }
		else if (uv.y > 2.5f) { batch = VITA_BATCH_SKY; }
		else if (uv.y > 1.5f) { batch = VITA_BATCH_WALL; }
		else { batch = VITA_BATCH_FLAT; }

		const u32 base = (u32)s_vitaWallVtx.size();
		if (batch == VITA_BATCH_WALL)
		{
			// Walls: compute the texel coordinates per vertex. Both the distance along the wall and the
			// height are linear in world space, so perspective correct interpolation gives the same result
			// as the desktop per-pixel computation (minus the per-pixel sqrt).
			const bool isSign = transPass && uv.y < 1.0f;
			const f32 vScale = isSign ? 8.0f : scale * 8.0f;
			// Mirrored walls: flip u here instead of per pixel. For a texture of width w,
			// floor(w - u) = w - floor(u) - 1, which wraps to the same texel as the shader's flip.
			const bool flipU = !isSign && color.w > 0.5f;
			Vec4f wallColor = color;
			if (!isSign) { wallColor.w = 0.0f; }
			for (s32 i = 0; i < vertexCount; i++)
			{
				const f32 dx = quad[i].pos.x - texData.x;
				const f32 dz = quad[i].pos.z - texData.y;
				Vec4f vtxUv;
				vtxUv.x = sqrtf(dx*dx + dz*dz) * texData.z * 8.0f + uv.z;
				if (flipU) { vtxUv.x = texInfo.z - vtxUv.x; }
				vtxUv.y = (uv.x - quad[i].pos.y) * vScale + uv.w;
				vtxUv.z = isSign ? 1.0f : 0.0f;
				vtxUv.w = 0.0f;
				s_vitaWallVtx.push_back({ quad[i].pos, vtxUv, wallColor, texData, texInfo, misc });
			}
		}
		else
		{
			for (s32 i = 0; i < vertexCount; i++)
			{
				s_vitaWallVtx.push_back({ quad[i].pos, uv, color, texData, texInfo, misc });
			}
		}
		// Triangle fan, same winding as the desktop quad indices.
		s32 page = s32(layer + 0.5f);
		page = page < 0 ? 0 : (page >= VITA_BATCH_PAGES ? VITA_BATCH_PAGES - 1 : page);
		std::vector<u32>& indices = s_vitaBatchIdx[VITA_BATCH_INDEX(batch, page)];
		for (s32 i = 1; i < vertexCount - 1; i++)
		{
			indices.push_back(base);
			indices.push_back(base + i);
			indices.push_back(base + i + 1);
		}
	}

	bool sdisplayList_vitaPrepare(SectorPass passId, VitaSectorBatches* batches)
	{
		const s32 count = s_displayListCount[passId];
		if (!count) { return false; }

		if (!s_vitaWallVb.getHandle())
		{
			s_vitaWallVb.create(1024, sizeof(VitaWallVertex), TFE_ARRAYSIZE(c_vitaWallAttrMapping), c_vitaWallAttrMapping, true);
			s_vitaWallIb.create(1024, sizeof(u32), true);
		}

		s_vitaWallVtx.clear();
		for (s32 b = 0; b < VITA_BATCH_COUNT * VITA_BATCH_PAGES; b++) { s_vitaBatchIdx[b].clear(); }
		const Vec4f* pos = &s_displayListPos[passId * MAX_DISP_ITEMS];
		const Vec4ui* data = &s_displayListData[passId * MAX_DISP_ITEMS];
		const bool transPass = (passId == SECTOR_PASS_TRANS);
		for (s32 i = 0; i < count; i++)
		{
			vita_expandItem(pos[i], data[i], transPass);
		}

		// Concatenate the batches into a single index buffer.
		s_vitaWallIdx.clear();
		for (s32 b = 0; b < VITA_BATCH_COUNT * VITA_BATCH_PAGES; b++)
		{
			batches->start[b] = (u32)s_vitaWallIdx.size();
			batches->count[b] = (u32)s_vitaBatchIdx[b].size();
			s_vitaWallIdx.insert(s_vitaWallIdx.end(), s_vitaBatchIdx[b].begin(), s_vitaBatchIdx[b].end());
		}
		u32 partTris[VITA_BATCH_COUNT] = { 0 };
		for (s32 b = 0; b < VITA_BATCH_COUNT * VITA_BATCH_PAGES; b++) { partTris[b / VITA_BATCH_PAGES] += batches->count[b] / 3; }
		VITA_LOG_FRAME("  sector pass %d: %d items -> %u vertices, %u triangles (sky %u, wall %u, flat %u)", (s32)passId, count,
			(u32)s_vitaWallVtx.size(), (u32)(s_vitaWallIdx.size() / 3), partTris[VITA_BATCH_SKY], partTris[VITA_BATCH_WALL], partTris[VITA_BATCH_FLAT]);
		if (s_vitaWallIdx.empty()) { return false; }

		s_vitaWallVb.update(s_vitaWallVtx.data(), sizeof(VitaWallVertex) * s_vitaWallVtx.size());
		s_vitaWallIb.update(s_vitaWallIdx.data(), sizeof(u32) * s_vitaWallIdx.size());
		s_vitaWallVb.bind();
		s_vitaWallIb.bind();
		return true;
	}

	void sdisplayList_vitaDrawBatch(const VitaSectorBatches* batches, s32 batch)
	{
		if (!batches->count[batch]) { return; }
		TFE_RenderBackend::drawIndexedTriangles(batches->count[batch] / 3, sizeof(u32), batches->start[batch]);
		VITA_GLCHECK("sdisplayList_vitaDrawBatch");
	}

	void sdisplayList_vitaFinish()
	{
		s_vitaWallVb.unbind();
	}

	// Not used on Vita (see TFE_Sectors_GPU drawPass), kept for the shared interface.
	void sdisplayList_draw(SectorPass passId)
	{
		VitaSectorBatches batches;
		if (!sdisplayList_vitaPrepare(passId, &batches)) { return; }
		for (s32 b = 0; b < VITA_BATCH_COUNT * VITA_BATCH_PAGES; b++) { sdisplayList_vitaDrawBatch(&batches, b); }
		sdisplayList_vitaFinish();
	}
#else
	void sdisplayList_draw(SectorPass passId)
	{
		if (!s_displayListCount[passId]) { return; }

		s_displayListPosGPU[passId].bind(s_posIndex[passId]);
		s_displayListDataGPU[passId].bind(s_dataIndex[passId]);
		s_displayListPlanesGPU.bind(s_planesIndex);

		TFE_RenderBackend::drawIndexedTriangles(2 * s_displayListCount[passId], sizeof(u32));

		s_displayListPosGPU[passId].unbind(s_posIndex[passId]);
		s_displayListDataGPU[passId].unbind(s_dataIndex[passId]);
		s_displayListPlanesGPU.unbind(s_planesIndex);
	}
#endif
}
