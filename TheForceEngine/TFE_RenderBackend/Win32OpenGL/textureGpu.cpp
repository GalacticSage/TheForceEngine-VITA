#include <TFE_RenderBackend/textureGpu.h>
#include <TFE_System/system.h>
#include <TFE_Settings/settings.h>
#include "openGL_Caps.h"
#include "gl.h"
#include <algorithm>
#include <vector>
#include <assert.h>
#ifdef TFE_VITA
#include <psp2/gxm.h>
#include <cstring>
// From vitaGL.h (not included here to avoid clashing with the glad declarations).
extern "C" void vglSetupTexture(unsigned int target, void* data, SceGxmTextureFormat format, SceGxmTextureType type, int width, int height, int mipCount);
extern "C" void* vglForceAlloc(unsigned int size, unsigned char forGpu);

namespace
{
	// Spread the low 16 bits of x to the even bit positions.
	u32 vitaPart1By1(u32 x)
	{
		x &= 0x0000ffff;
		x = (x ^ (x << 8)) & 0x00ff00ff;
		x = (x ^ (x << 4)) & 0x0f0f0f0f;
		x = (x ^ (x << 2)) & 0x33333333;
		x = (x ^ (x << 1)) & 0x55555555;
		return x;
	}

	// Writes a linear 8-bit image into GXM swizzled layout (square, power of two):
	// offset(x, y) = (Part1By1(x) << 1) | Part1By1(y), the same order vitaGL's swizzler uses.
	// Each aligned 8x8 block is 64 consecutive bytes, so the destination is written block by block.
	void vitaSwizzle8(u8* dst, const u8* src, u32 size)
	{
		static u8 s_blockX[64], s_blockY[64];
		static bool s_init = false;
		if (!s_init)
		{
			for (u32 i = 0; i < 64; i++)
			{
				// Inverse of the interleave for 6 bits: x = odd bits, y = even bits.
				s_blockX[i] = u8(((i >> 1) & 1) | ((i >> 2) & 2) | ((i >> 3) & 4));
				s_blockY[i] = u8((i & 1) | ((i >> 1) & 2) | ((i >> 2) & 4));
			}
			s_init = true;
		}
		u8 block[64];
		for (u32 by = 0; by < size; by += 8)
		{
			const u32 yBits = vitaPart1By1(by);
			for (u32 bx = 0; bx < size; bx += 8)
			{
				const u32 base = (vitaPart1By1(bx) << 1) | yBits;
				for (u32 i = 0; i < 64; i++)
				{
					block[i] = src[(by + s_blockY[i]) * size + bx + s_blockX[i]];
				}
				memcpy(dst + base, block, 64);
			}
		}
	}
}
#endif

static std::vector<u8> s_workBuffer;
const GLenum c_channelFormat[] = { GL_UNSIGNED_BYTE, GL_UNSIGNED_BYTE, GL_FLOAT, GL_FLOAT };
const GLenum c_internalFormat[] = { GL_RGBA8, GL_R8, GL_RGBA16F, GL_R16F };
const GLenum c_baseFormat[] = { GL_RGBA, GL_RED, GL_RGBA, GL_RED };
const GLenum c_channelCount[] = { 4, 1, 4, 1 };
const GLenum c_bytesPerChannel[] = {1, 1, 2, 2 };

static const char* c_magFilterStr[] =
{
	"MAG_FILTER_NONE",
	"MAG_FILTER_LINEAR",
};

static const char* c_texFormatStr[] =
{
	"TEX_RGBA8",
	"TEX_R8",
	"TEX_RGBAF16",
	"TEX_R16F",
};

TextureGpu::~TextureGpu()
{
#ifdef TFE_VITA
	if (m_isArray)
	{
		for (u32 i = 0; i < VITA_MAX_LAYERS; i++)
		{
			if (m_layerHandles[i]) { glDeleteTextures(1, &m_layerHandles[i]); }
			m_layerHandles[i] = 0;
		}
		m_gpuHandle = 0;
		return;
	}
#endif
	if (m_gpuHandle)
	{
		glDeleteTextures(1, &m_gpuHandle);
		m_gpuHandle = 0;

		// Catch GL errors up to this point.
		glGetError();
	}
}

bool TextureGpu::create(u32 width, u32 height, TexFormat format, bool hasMipmaps, MagFilter magFilter)
{
	m_width = width;
	m_height = height;
	m_channels = c_channelCount[format];
	m_bytesPerChannel = c_bytesPerChannel[format];
	m_layers = 1;

	// Catch a case where a pre-existing error is causing failures.
	GLenum error = glGetError();
	assert(error == GL_NO_ERROR);
	if (error != GL_NO_ERROR)
	{
		TFE_System::logWrite(LOG_WARNING, "TextureGPU - OpenGL", "Pre-existing OpenGL error: 0x%x when calling TextureGpu::create().", error);
	}

	glGenTextures(1, &m_gpuHandle);
	if (!m_gpuHandle) { return false; }

	glBindTexture(GL_TEXTURE_2D, m_gpuHandle);
	glTexImage2D(GL_TEXTURE_2D, 0, c_internalFormat[format], width, height, 0, c_baseFormat[format], c_channelFormat[format], nullptr);
	error = glGetError();
	// Handle OpenGL driver wonkiness around float16 textures.
	if (error != GL_NO_ERROR && c_channelFormat[format] == GL_FLOAT)
	{
		glTexImage2D(GL_TEXTURE_2D, 0, c_internalFormat[format], width, height, 0, c_baseFormat[format], GL_HALF_FLOAT, nullptr);
		error = glGetError();
	}
	assert(error == GL_NO_ERROR);
	if (error != GL_NO_ERROR)
	{
		TFE_System::logWrite(LOG_ERROR, "TextureGPU - OpenGL", "Failed to create texture - size: (%u, %u), format: %s. Error ID: 0x%x",
			m_width, m_height, c_texFormatStr[format], error);
		glBindTexture(GL_TEXTURE_2D, 0);
		return false;
	}

	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, hasMipmaps ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter == MAG_FILTER_LINEAR ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

	glBindTexture(GL_TEXTURE_2D, 0);

	return true;
}

bool TextureGpu::createArray(u32 width, u32 height, u32 layers, u32 channels, u32 mipCount)
{
#ifdef TFE_VITA
	if (layers > VITA_MAX_LAYERS)
	{
		TFE_System::logWrite(LOG_ERROR, "TextureGPU", "Texture array with %u layers requested, only %u are supported on PS Vita.", layers, (u32)VITA_MAX_LAYERS);
		layers = VITA_MAX_LAYERS;
	}
	m_width = width;
	m_height = height;
	m_channels = channels;
	m_bytesPerChannel = 1;
	m_mipCount = 1;	// Mipmapped arrays are only used in true-color mode, which is not supported on Vita.
	m_layers = layers < 1 ? 1 : layers;
	m_isArray = true;

	// 8-bit square power of two pages (the texture atlas) are stored swizzled.
	const bool canSwizzle = channels == 1 && width == height && width >= 8 && (width & (width - 1)) == 0;
	if (canSwizzle)
	{
		m_swizzled = true;
		for (u32 i = 0; i < m_layers && m_swizzled; i++)
		{
			m_layerData[i] = (u8*)vglForceAlloc(width * height, 1);
			if (!m_layerData[i])
			{
				TFE_System::logWrite(LOG_ERROR, "VitaGPU", "Failed to allocate a swizzled texture page, falling back to linear textures.");
				m_swizzled = false;
				break;
			}
			memset(m_layerData[i], 0, width * height);
			glGenTextures(1, &m_layerHandles[i]);
			glBindTexture(GL_TEXTURE_2D, m_layerHandles[i]);
			vglSetupTexture(GL_TEXTURE_2D, m_layerData[i], SCE_GXM_TEXTURE_FORMAT_U8_R, SCE_GXM_TEXTURE_SWIZZLED, width, height, 1);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
			glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		}
		if (!m_swizzled)
		{
			// Release what was created (vitaGL frees the memory of textures set up with vglSetupTexture).
			for (u32 i = 0; i < m_layers; i++)
			{
				if (m_layerHandles[i]) { glDeleteTextures(1, &m_layerHandles[i]); m_layerHandles[i] = 0; }
				m_layerData[i] = nullptr;
			}
		}
	}

	for (u32 i = 0; i < m_layers && !m_swizzled; i++)
	{
		glGenTextures(1, &m_layerHandles[i]);
		glBindTexture(GL_TEXTURE_2D, m_layerHandles[i]);
		if (channels == 1) { glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr); }
		else { glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); }
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}
	glBindTexture(GL_TEXTURE_2D, 0);
	m_gpuHandle = m_layerHandles[0];
	const GLenum err = glGetError();
	TFE_System::logWrite(err == GL_NO_ERROR && m_gpuHandle ? LOG_MSG : LOG_ERROR, "VitaGPU",
		"Texture array: %u layers of %ux%u, %u channel(s) = %u KB, %s, GL error 0x%04x",
		m_layers, width, height, channels, (m_layers * width * height * channels) / 1024u, m_swizzled ? "swizzled" : "linear", err);
	return m_gpuHandle != 0;
#endif
	// No need to make this a texture array if the layer count == 1.
	if (layers <= 1)
	{
		return create(width, height, channels == 4 ? TexFormat::TEX_RGBA8 : TexFormat::TEX_R8);
	}

	m_width = width;
	m_height = height;
	m_channels = channels;
	m_bytesPerChannel = 1;
	m_mipCount = mipCount;
	m_layers = layers;

	glGenTextures(1, &m_gpuHandle);
	if (!m_gpuHandle) { return false; }

	glBindTexture(GL_TEXTURE_2D_ARRAY, m_gpuHandle);
	for (u32 mip = 0; mip < m_mipCount; mip++)
	{
		if (channels == 1)
		{
			glTexImage3D(GL_TEXTURE_2D_ARRAY, mip, GL_R8, width, height, layers, 0, GL_RED, GL_UNSIGNED_BYTE, nullptr);
		}
		else if (channels == 4)
		{
			glTexImage3D(GL_TEXTURE_2D_ARRAY, mip, GL_RGBA8, width, height, layers, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
		}
		width  >>= 1;
		height >>= 1;
		assert(glGetError() == GL_NO_ERROR);
	}

	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);

	glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	assert(glGetError() == GL_NO_ERROR);
	return true;
}

bool TextureGpu::createWithData(u32 width, u32 height, const void* buffer, MagFilter magFilter)
{
	m_width = width;
	m_height = height;
	m_channels = 4;
	m_bytesPerChannel = 1;
	m_layers = 1;

	glGenTextures(1, &m_gpuHandle);
	if (!m_gpuHandle) { return false; }

	glBindTexture(GL_TEXTURE_2D, m_gpuHandle);
	glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, buffer);
	
	f32 maxAniso = OpenGL_Caps::getMaxAnisotropy();
	
#ifdef TFE_VITA
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER,
	magFilter == MAG_FILTER_NONE ? GL_NEAREST : GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
	magFilter == MAG_FILTER_NONE ? GL_NEAREST : GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
#else
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER,
	magFilter == MAG_FILTER_NONE ? GL_NEAREST : GL_LINEAR);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
#endif
	if (OpenGL_Caps::supportsAniso())
	{
		glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, maxAniso);
	}

#ifndef TFE_VITA
	glGenerateMipmap(GL_TEXTURE_2D);
#endif
	glBindTexture(GL_TEXTURE_2D, 0);

	return true;
}

bool TextureGpu::update(const void* buffer, size_t size, s32 layer, s32 mipLevel)
{
	s32 layerCount = layer < 0 ? m_layers : 1;
	s32 layerIndex = layer < 0 ? 0 : layer;
	//if (mipLevel == 0 && size < m_width * m_height * m_channels * layerCount) { return false; }

	u32 width  = m_width  >> mipLevel;
	u32 height = m_height >> mipLevel;

#ifdef TFE_VITA
	if (m_isArray)
	{
		if (mipLevel > 0) { return true; }
		const size_t layerSize = size_t(width) * size_t(height) * m_channels;
		const u8* src = (const u8*)buffer;
		if (m_swizzled)
		{
			// The pages are written directly, make sure the GPU is done with them first.
			glFinish();
			for (s32 l = 0; l < layerCount; l++, src += layerSize)
			{
				const s32 li = layerIndex + l;
				if (li >= (s32)m_layers) { break; }
				vitaSwizzle8(m_layerData[li], src, width);
			}
			return true;
		}
		for (s32 l = 0; l < layerCount; l++, src += layerSize)
		{
			const s32 li = layerIndex + l;
			if (li >= (s32)m_layers) { break; }
			glBindTexture(GL_TEXTURE_2D, m_layerHandles[li]);
			glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, m_channels == 4 ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, src);
		}
		glBindTexture(GL_TEXTURE_2D, 0);
		return true;
	}
#endif

	if (m_layers == 1)
	{
		glBindTexture(GL_TEXTURE_2D, m_gpuHandle);
		glTexSubImage2D(GL_TEXTURE_2D, mipLevel, 0, 0, width, height, m_channels == 4 ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, buffer);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_gpuHandle);
		glTexSubImage3D(GL_TEXTURE_2D_ARRAY, mipLevel, 0/*xOffset*/, 0/*yOffset*/, layerIndex, width, height, layerCount,
			m_channels == 4 ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, buffer);
		glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
	}

	assert(glGetError() == GL_NO_ERROR);
	return true;
}

void TextureGpu::setFilter(MagFilter magFilter, MinFilter minFilter, bool isArray) const
{
#ifdef TFE_VITA
	// Arrays are only sampled with point filtering on Vita (8-bit modes); no array target exists.
	if (isArray || m_isArray) { return; }
#endif
	glTexParameteri(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, magFilter == MAG_FILTER_LINEAR ? GL_LINEAR : GL_NEAREST);
	if (minFilter == MIN_FILTER_MIPMAP && m_mipCount > 1)
	{
		const f32 ani = std::min(16.0f, OpenGL_Caps::getAnisotropyFromQuality(TFE_Settings::getGraphicsSettings()->anisotropyQuality));
		// Anisotropic filters read further into the mipchain than trilinear, so we have to factor that in and modify the maximum LOD to compensate.
		const f32 maxLodBias = (ani - 1.0f) * 0.2f;

		glTexParameteri(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		glTexParameteri(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (s32)m_mipCount - 1);
		glTexParameterf(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAX_LOD, max(0.0f, (f32)m_mipCount - 1.0f - maxLodBias));
		if (OpenGL_Caps::supportsAniso())
		{
			glTexParameterf(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, ani);
		}
	}
	else
	{
		glTexParameteri(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, minFilter == MIN_FILTER_NONE ? GL_NEAREST : GL_LINEAR);
		glTexParameteri(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
		glTexParameterf(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAX_LOD, 0.0f);
		if (OpenGL_Caps::supportsAniso())
		{
			glTexParameterf(isArray ? GL_TEXTURE_2D_ARRAY : GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY, 1.0f);
		}
	}
}

#ifdef TFE_VITA
void TextureGpu::setLinearFilter(bool linear)
{
	if (m_isArray || !m_gpuHandle) { return; }
	glBindTexture(GL_TEXTURE_2D, m_gpuHandle);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

void TextureGpu::bindLayer(u32 slot, u32 layer) const
{
	glActiveTexture(GL_TEXTURE0 + slot);
	if (!m_isArray) { glBindTexture(GL_TEXTURE_2D, m_gpuHandle); return; }
	glBindTexture(GL_TEXTURE_2D, m_layerHandles[layer < m_layers ? layer : m_layers - 1]);
}
#endif

void TextureGpu::bind(u32 slot/* = 0*/) const
{
#ifdef TFE_VITA
	if (m_isArray)
	{
		for (u32 i = 0; i < VITA_MAX_LAYERS; i++)
		{
			glActiveTexture(GL_TEXTURE0 + slot + i);
			glBindTexture(GL_TEXTURE_2D, m_layerHandles[i < m_layers ? i : m_layers - 1]);
		}
		return;
	}
#endif
	glActiveTexture(GL_TEXTURE0 + slot);
	if (m_layers == 1)
	{
		glBindTexture(GL_TEXTURE_2D, m_gpuHandle);
	}
	else
	{
		glBindTexture(GL_TEXTURE_2D_ARRAY, m_gpuHandle);
	}
}

void TextureGpu::clear(u32 slot/* = 0*/)
{
	glActiveTexture(GL_TEXTURE0 + slot);
	glBindTexture(GL_TEXTURE_2D, 0);
}

void TextureGpu::clearSlots(u32 count, u32 start/* = 0*/)
{
	for (u32 i = 0; i < count; i++)
	{
		glActiveTexture(GL_TEXTURE0 + i + start);
		glBindTexture(GL_TEXTURE_2D, 0);
	}
}

void TextureGpu::readCpu(u8* image)
{
	glBindTexture(GL_TEXTURE_2D, m_gpuHandle);
	glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, image);
	glBindTexture(GL_TEXTURE_2D, 0);
}
