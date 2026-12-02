#pragma once
//////////////////////////////////////////////////////////////////////
// PS Vita: diagnostic logging for the GPU renderer.
// Everything is written to the_force_engine_log.txt (flushed per line,
// so the last lines before a crash are kept).
//  VITA_LOG       - always logged (init / level load steps).
//  VITA_LOG_FRAME - only logged during the first few GPU frames of a level.
//  VITA_GLCHECK   - logs any pending GL error with its location.
//////////////////////////////////////////////////////////////////////
#ifdef TFE_VITA
#include <TFE_System/system.h>
#include <TFE_RenderBackend/renderBackend.h>

#define VITA_LOG(...) TFE_System::logWrite(LOG_MSG, "VitaGPU", __VA_ARGS__)
#define VITA_LOG_FRAME(...) do { if (TFE_RenderBackend::vitaGpuVerbose()) { TFE_System::logWrite(LOG_MSG, "VitaGPU", __VA_ARGS__); } } while (0)
#define VITA_GLCHECK(where) TFE_RenderBackend::vitaCheckGlError(where)
#else
#define VITA_LOG(...)
#define VITA_LOG_FRAME(...)
#define VITA_GLCHECK(where)
#endif
