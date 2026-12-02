#pragma once
//////////////////////////////////////////////////////////////////////
// The Force Engine GPU Library
// This handles low level access to the GPU device and is used by
// both the software and hardware rendering systems in order to
// provide basic access.
// 
// Renderers will create a virtual display or render target.
// swap() handles blitting this result and then rendering UI
// on top.
//////////////////////////////////////////////////////////////////////

#include <TFE_System/types.h>
#include <TFE_RenderBackend/renderState.h>
#include <TFE_RenderBackend/textureGpu.h>

enum WindowFlags
{
	WINFLAG_FULLSCREEN = 1 << 0,
	WINFLAG_VSYNC = 1 << 1,
};

enum DisplayMode
{
	DMODE_STRETCH = 0,		// Stretch the virtual display over the whole window, useful for widescreen.
	DMODE_ASPECT_CORRECT,	// Letter/Pillar box to maintain the correct aspect ratio.
	DMODE_COUNT
};

struct WindowState
{
	char name[256];
	u32 width;
	u32 height;
	u32 baseWindowWidth;
	u32 baseWindowHeight;
	u32 monitorWidth;
	u32 monitorHeight;
	u32 flags;
	f32 refreshRate;
};

struct DisplayInfo
{
	u32 width;
	u32 height;
	f32 refreshRate;	//0.0 if vsync not enabled.
};

enum VirtualDisplayFlags
{
	VDISP_WIDESCREEN		= (1 << 0),		// Widescreen output
	VDISP_ASYNC_FRAMEBUFFER = (1 << 1),		// Asynchronous framebuffer upload, trades latency for performance.
	VDISP_GPU_COLOR_CONVERT = (1 << 2),		// Use Gpu color conversion, reducing upload bandwidth for a small GPU cost.
	VDISP_RENDER_TARGET     = (1 << 3),		// Create a render target for GPU rendering.
	VDISP_DEFAULT = (VDISP_ASYNC_FRAMEBUFFER | VDISP_GPU_COLOR_CONVERT)
};

struct VirtualDisplayInfo
{
	DisplayMode mode = DMODE_ASPECT_CORRECT;	// Output display mode.
	u32 flags = VDISP_DEFAULT;					// See VirtualDisplayFlags.

	u32 width;		// full width
	u32 height;		// full height
	u32 widthUi;	// width for 2D game UI and cutscenes.
	u32 width3d;	// width for 3D drawing.

	// offset3d = (width - width3d)>>1
	// offsetUi = (width - widthUi)>>1
	// stride = width
};

struct ColorCorrection
{
	f32 brightness;
	f32 contrast;
	f32 saturation;
	f32 gamma;
};

struct MonitorInfo
{
	s32 x, y;
	s32 w, h;
};

typedef void* RenderTargetHandle;
class TextureGpu;

namespace TFE_RenderBackend
{
	bool init(const WindowState& state);
	void destroy();
	bool getVsyncEnabled();
	void enableVsync(bool enable);
	bool isWindowMinimized();

	void setClearColor(const f32* color);
	void swap(bool blitVirtualDisplay);
	void setSkipDisplayAndClear(bool skip);
	bool getSkipDisplayAndClear();
	void queueScreenshot(const char* screenshotPath);
	void startGifRecording(const char* path, bool skipCountdown = false);
	void stopGifRecording();
	void captureScreenToMemory(u32* mem);

	void resize(s32 width, s32 height);
	s32  getDisplayCount();
	s32  getDisplayIndex(s32 x, s32 y);
	bool getDisplayMonitorInfo(s32 displayIndex, MonitorInfo* monitorInfo);
	f32  getDisplayRefreshRate();
	void getCurrentMonitorInfo(MonitorInfo* monitorInfo);
	void enableFullscreen(bool enable);
	void clearWindow();

	void getDisplayInfo(DisplayInfo* displayInfo);
	// Window-space rectangle the virtual display (game/menu image) is drawn into (after pillar/letterboxing).
	void getVirtualDisplayRect(s32* x, s32* y, s32* w, s32* h);

#ifdef TFE_VITA
	// Vita debugging helpers (logs go to the_force_engine_log.txt).
	// Logs any pending GL error together with the given location.
	void vitaCheckGlError(const char* where);
	// True during the first few frames drawn by the GPU renderer after a level starts,
	// used to log detailed per-frame information without flooding the log.
	bool vitaGpuVerbose();
	u32  vitaGpuFrame();
	void vitaGpuEndFrame();
	void vitaGpuResetFrames();
	// Logs newlib heap usage (the Vita heap is a fixed 128MB block).
	void vitaLogHeap(const char* where);
	// Set by Shader::bind(): drawing with a shader that failed to compile crashes vitaGL, so draws are skipped.
	void vitaSetBoundProgramValid(bool valid);

	// Frame profiling: averages are logged every few hundred frames ("VitaProfile").
	enum VitaProfSlot
	{
		VPROF_FRAME = 0,	// Whole frame (main loop iteration).
		VPROF_GAME,			// Game logic + rendering submission (task_run).
		VPROF_RENDER3D,		// GPU renderer CPU work (scene traversal, geometry, draw calls).
		VPROF_BLIT,			// Virtual display blit to the screen.
		VPROF_UI,			// System UI (ImGui).
		VPROF_PRESENT,		// SDL_GL_SwapWindow: grows when the GPU is behind.
		VPROF_COUNT
	};
	// Direct rendering (scene drawn straight into the backbuffer, see renderBackend.cpp).
	// TFE renders the virtual display upside down (the final blit flips it), so with direct rendering
	// the projection and screen space scale must be flipped instead.
	bool vitaDirectRenderEnabled();	// Direct rendering is configured for the current display.
	bool vitaRenderFlipY();			// The virtual display is currently bound to the backbuffer.
	void vitaProfBegin(VitaProfSlot slot);
	void vitaProfEnd(VitaProfSlot slot);
	void vitaProfFrameEnd();
	void vitaInstallDisplayTiming();
	void vitaMarkSubmit();	// Logs "VitaDisplay": GPU latency and missed vblanks.
#endif
	void updateSettings();

	// virtual display
	bool createVirtualDisplay(const VirtualDisplayInfo& vdispInfo);
	void updateVirtualDisplay(const void* buffer, size_t size);
	void bindVirtualDisplay();
	void copyToVirtualDisplay(RenderTargetHandle src);
	void copyBackbufferToRenderTarget(RenderTargetHandle dst);
	void clearVirtualDisplay(f32* color, bool clearColor=true);
	void setPalette(const u32* palette);
	const u32* getPalette();
	const TextureGpu* getPaletteTexture();
	void setColorCorrection(bool enabled, const ColorCorrection* color = nullptr, bool bloomChanged = false);
	bool getWidescreen();
	bool getFrameBufferAsync();
	bool getGPUColorConvert();
	void* getVirtualDisplayGpuPtr();

	u32 getVirtualDisplayWidth2D();
	u32 getVirtualDisplayWidth3D();
	u32 getVirtualDisplayHeight();
	u32 getVirtualDisplayOffset2D();
	u32 getVirtualDisplayOffset3D();

	// core gpu functionality for UI and editor.
	// Render target.
	RenderTargetHandle createRenderTarget(u32 width, u32 height, bool hasDepthBuffer = false);
	void freeRenderTarget(RenderTargetHandle handle);
	void bindRenderTarget(RenderTargetHandle handle);
	void clearRenderTarget(RenderTargetHandle handle, const f32* clearColor, f32 clearDepth = 1.0f);
	void clearRenderTargetDepth(RenderTargetHandle handle, f32 clearDepth = 1.0f);
	void copyRenderTarget(RenderTargetHandle dst, RenderTargetHandle src);
	void unbindRenderTarget();
	const TextureGpu* getRenderTargetTexture(RenderTargetHandle rtHandle);
	void getRenderTargetDim(RenderTargetHandle rtHandle, u32* width, u32* height);
	void setViewport(s32 x, s32 y, s32 w, s32 h);
	void setScissorRect(bool enable, s32 x = 0, s32 y = 0, s32 w = 0, s32 h = 0);
	   
	// Create a GPU version of a texture, assumes RGBA8 and returns a GPU handle.
	TextureGpu* createTexture(u32 width, u32 height, const u32* data, MagFilter magFilter = MAG_FILTER_NONE);
	TextureGpu* createTexture(u32 width, u32 height, TexFormat format);
	TextureGpu* createTextureArray(u32 width, u32 height, u32 layers, u32 channels, u32 mipCount = 1);
	void freeTexture(TextureGpu* texture);
	void getTextureDim(TextureGpu* texture, u32* width, u32* height);
	void* getGpuPtr(const TextureGpu* texture);

	// Toggle bloom - but only the final post process.
	void bloomPostEnable(bool enable = true);

	// Generic triangle draw.
	// triCount : number of triangles to draw.
	// indexStride : index buffer stride in bytes.
	// indexOffset : starting index.
	void drawIndexedTriangles(u32 triCount, u32 indexStride, u32 indexStart = 0u);

	// Generic line draw.
	void drawLines(u32 lineCount);

	// macOS: Bind the global VAO
	void bindGlobalVAO();
};
