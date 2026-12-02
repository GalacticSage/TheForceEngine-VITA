#include <TFE_RenderBackend/shaderBuffer.h>
#include "gl.h"
#include <memory.h>
#include "openGL_Caps.h"

GLenum getFormat(const ShaderBufferDef& bufferDef);

#ifdef TFE_VITA
#include <TFE_System/system.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

ShaderBuffer::~ShaderBuffer()
{
	destroy();
}

bool ShaderBuffer::create(u32 count, const ShaderBufferDef& bufferDef, bool dynamic, void* initData)
{
	if (!count) { return false; }
	// Note: do not read or free the previous state here. Some owners are malloc'd without running
	// the constructor (e.g. TexturePacker), so the members may hold garbage; callers that recreate
	// a buffer call destroy() first (as on desktop, where create() also ignores the old state).
	m_cpuData = nullptr;
	m_tableTexHandle = 0;
	m_tableTexHeight = 0;
	m_initialized = true;

	m_bufferDef = bufferDef;
	m_stride  = m_bufferDef.channelCount * m_bufferDef.channelSize;
	m_count   = count;
	m_size    = m_stride * m_count;
	m_dynamic = dynamic;
	m_gpuHandle[0] = m_gpuHandle[1] = 0;

	// Only integer RGBA buffers (the texture table) are used on Vita: they get a CPU copy and a GPU mirror.
	// The other buffers are read directly from their CPU sources by the Vita renderer, so no memory is spent on them.
	if (m_bufferDef.channelCount == 4 && m_bufferDef.channelSize == 4 && m_bufferDef.channelType == BUF_CHANNEL_INT)
	{
		m_cpuData = (u8*)malloc(m_size);
		if (!m_cpuData) { m_initialized = false; return false; }
		if (initData) { memcpy(m_cpuData, initData, m_size); }
		else { memset(m_cpuData, 0, m_size); }

		m_tableTexHeight = (m_count + VITA_TABLE_ENTRIES_PER_ROW - 1) / VITA_TABLE_ENTRIES_PER_ROW;
		glGenTextures(1, &m_tableTexHandle);
		glBindTexture(GL_TEXTURE_2D, m_tableTexHandle);
		glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, VITA_TABLE_TEX_WIDTH, m_tableTexHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		glBindTexture(GL_TEXTURE_2D, 0);
		updateTableTexture(m_count);
		const GLenum err = glGetError();
		TFE_System::logWrite(err == GL_NO_ERROR ? LOG_MSG : LOG_ERROR, "VitaGPU", "Texture table texture: %u entries -> %ux%u RGBA8, GL error 0x%04x",
			m_count, (u32)VITA_TABLE_TEX_WIDTH, m_tableTexHeight, err);
	}
	return true;
}

void ShaderBuffer::destroy()
{
	if (m_tableTexHandle) { glDeleteTextures(1, &m_tableTexHandle); }
	free(m_cpuData);
	m_cpuData = nullptr;
	m_tableTexHandle = 0;
	m_tableTexHeight = 0;
	m_gpuHandle[0] = 0;
	m_gpuHandle[1] = 0;
	m_initialized = false;
}

void ShaderBuffer::update(const void* buffer, size_t size)
{
	if (!m_cpuData || !buffer) { return; }
	if (size > m_size) { size = m_size; }
	memcpy(m_cpuData, buffer, size);
	if (m_tableTexHandle)
	{
		updateTableTexture(u32(size / m_stride));
	}
}

// Each entry (4 x s32) is stored as 2 RGBA8 texels holding the low 16 bits of each component:
// texel 0 = (x.lo, x.hi, y.lo, y.hi), texel 1 = (z.lo, z.hi, w.lo, w.hi).
void ShaderBuffer::updateTableTexture(u32 count)
{
	if (!count) { return; }
	const u32 rows = (count + VITA_TABLE_ENTRIES_PER_ROW - 1) / VITA_TABLE_ENTRIES_PER_ROW;
	static std::vector<u8> s_encoded;
	s_encoded.resize(VITA_TABLE_TEX_WIDTH * 4 * rows);
	memset(s_encoded.data(), 0, s_encoded.size());

	const s32* src = (const s32*)m_cpuData;
	for (u32 i = 0; i < count; i++, src += 4)
	{
		u8* dst = &s_encoded[i * 8];
		for (u32 c = 0; c < 4; c++)
		{
			const u32 v = u32(src[c]) & 0xffffu;
			dst[c * 2 + 0] = u8(v & 0xffu);
			dst[c * 2 + 1] = u8(v >> 8u);
		}
	}

	glBindTexture(GL_TEXTURE_2D, m_tableTexHandle);
	glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, VITA_TABLE_TEX_WIDTH, rows, GL_RGBA, GL_UNSIGNED_BYTE, s_encoded.data());
	glBindTexture(GL_TEXTURE_2D, 0);
}

void ShaderBuffer::bind(s32 bindPoint) const
{
	if (bindPoint < 0 || !m_tableTexHandle) { return; }
	glActiveTexture(GL_TEXTURE0 + bindPoint);
	glBindTexture(GL_TEXTURE_2D, m_tableTexHandle);
}

void ShaderBuffer::unbind(s32 bindPoint) const
{
	if (bindPoint < 0 || !m_tableTexHandle) { return; }
	glActiveTexture(GL_TEXTURE0 + bindPoint);
	glBindTexture(GL_TEXTURE_2D, 0);
}

s32 ShaderBuffer::getMaxSize()
{
	return 1 << 24;
}

#else  // !TFE_VITA

ShaderBuffer::~ShaderBuffer()
{
	destroy();
}

bool ShaderBuffer::create(u32 count, const ShaderBufferDef& bufferDef, bool dynamic, void* initData)
{
	if (!count) { return false; }
	GLenum internalFormat = getFormat(bufferDef);
	if (internalFormat == GL_INVALID_ENUM)
	{
		return false;
	}
	m_initialized = true;

	// Track shader buffer attributes.
	m_bufferDef = bufferDef;
	m_stride  = m_bufferDef.channelCount * m_bufferDef.channelSize;
	m_count   = count;
	m_size    = m_stride * m_count;
	m_dynamic = dynamic;
	
	// Build the GPU buffer and copy the initial data.
	glGenBuffers(1, &m_gpuHandle[0]);
	glBindBuffer(GL_TEXTURE_BUFFER, m_gpuHandle[0]);
	glBufferData(GL_TEXTURE_BUFFER, m_size, initData, dynamic ? GL_STREAM_DRAW : GL_STATIC_DRAW);
	glBindBuffer(GL_TEXTURE_BUFFER, 0);

	glGenTextures(1, &m_gpuHandle[1]);
	glBindTexture(GL_TEXTURE_BUFFER, m_gpuHandle[1]);
	glTexBuffer(GL_TEXTURE_BUFFER, internalFormat, m_gpuHandle[0]);
	glBindTexture(GL_TEXTURE_BUFFER, 0);
	
	return true;
}

void ShaderBuffer::destroy()
{
	if (m_initialized)
	{
		if (m_gpuHandle[1]) { glDeleteTextures(1, &m_gpuHandle[1]); }
		if (m_gpuHandle[0]) { glDeleteBuffers(1, &m_gpuHandle[0]); }
	}
	m_gpuHandle[0] = 0;
	m_gpuHandle[1] = 0;
	m_initialized = false;
}

void ShaderBuffer::update(const void* buffer, size_t size)
{
	glBindBuffer(GL_TEXTURE_BUFFER, m_gpuHandle[0]);
	glBufferData(GL_TEXTURE_BUFFER, size, buffer, m_dynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW);
	glBindBuffer(GL_TEXTURE_BUFFER, 0);
}

void ShaderBuffer::bind(s32 bindPoint) const
{
	if (bindPoint < 0) { return; }
	glActiveTexture(GL_TEXTURE0 + bindPoint);
	glBindTexture(GL_TEXTURE_BUFFER, m_gpuHandle[1]);
}

void ShaderBuffer::unbind(s32 bindPoint) const
{
	if (bindPoint < 0) { return; }
	glActiveTexture(GL_TEXTURE0 + bindPoint);
	glBindTexture(GL_TEXTURE_BUFFER, 0);
}

s32 ShaderBuffer::getMaxSize()
{
	return OpenGL_Caps::getMaxTextureBufferSize();
}
#endif  // TFE_VITA

GLenum getFormat(const ShaderBufferDef& bufferDef)
{
	if (bufferDef.channelCount == 1)
	{
		if (bufferDef.channelSize == 1)
		{
			return GL_R8;
		}
		else if (bufferDef.channelSize == 2)
		{
			return GL_R16;
		}
		else if (bufferDef.channelSize == 4)
		{
			if (bufferDef.channelType == BUF_CHANNEL_UINT)
			{
				return GL_R32UI;
			}
			else if (bufferDef.channelType == BUF_CHANNEL_INT)
			{
				return GL_R32I;
			}
			else if (bufferDef.channelType == BUF_CHANNEL_FLOAT)
			{
				return GL_R32F;
			}
		}
	}
	else if (bufferDef.channelCount == 2)
	{
		if (bufferDef.channelSize == 1)
		{
			return GL_RG8;
		}
		else if (bufferDef.channelSize == 2)
		{
			return GL_RG16;
		}
		else if (bufferDef.channelSize == 4)
		{
			if (bufferDef.channelType == BUF_CHANNEL_UINT)
			{
				return GL_RG32UI;
			}
			else if (bufferDef.channelType == BUF_CHANNEL_INT)
			{
				return GL_RG32I;
			}
			else if (bufferDef.channelType == BUF_CHANNEL_FLOAT)
			{
				return GL_RG32F;
			}
		}
	}
	else if (bufferDef.channelCount == 4)
	{
		if (bufferDef.channelSize == 1)
		{
			return GL_RGBA8;
		}
		else if (bufferDef.channelSize == 2)
		{
			return GL_RGBA16;
		}
		else if (bufferDef.channelSize == 4)
		{
			if (bufferDef.channelType == BUF_CHANNEL_UINT)
			{
				return GL_RGBA32UI;
			}
			else if (bufferDef.channelType == BUF_CHANNEL_INT)
			{
				return GL_RGBA32I;
			}
			else if (bufferDef.channelType == BUF_CHANNEL_FLOAT)
			{
				return GL_RGBA32F;
			}
		}
	}
	return GL_INVALID_ENUM;
}