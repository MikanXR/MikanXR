// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "IMkShaderCache.h"
#include "MkMaterial.h"
#include "IMkShader.h"
#include "IMkShaderCode.h"
#include "FatalStartupError.h"
#include "Logger.h"

class GlShaderCache;

namespace InternalShaders
{
bool registerInternalShaders(GlShaderCache* shaderCache);
}

class GlShaderCache : public IMkShaderCache
{
public:
	GlShaderCache()= delete;
	GlShaderCache(IMkGraphicsContext* ownerContext)
		: m_ownerContext(ownerContext)
	{
	}
	virtual ~GlShaderCache() { GlShaderCache::shutdown(); }

	virtual bool startup() override { return InternalShaders::registerInternalShaders(this); }

	virtual void shutdown() override { m_programCache.clear(); }

	MkMaterialPtr registerMaterial(IMkShaderCodeConstPtr code)
	{
		const std::string materialName= code->getProgramName();

		auto it= m_materialCache.find(materialName);
		if (it != m_materialCache.end())
		{
			return it->second;
		}

		IMkShaderPtr program= fetchCompiledIMkShader(code);
		if (program)
		{
			auto material= std::make_shared<MkMaterial>(materialName, program);

			m_materialCache.insert({materialName, material});
			return material;
		}
		else
		{
			MIKAN_LOG_ERROR("GlShaderCache::registerMaterial") << "Failed to compile material: " << materialName;
			return MkMaterialPtr();
		}
	}

	MkMaterialConstPtr getMaterialByName(const std::string& name)
	{
		auto it= m_materialCache.find(name);
		if (it != m_materialCache.end())
		{
			return it->second;
		}

		return MkMaterialConstPtr();
	}

	IMkShaderPtr fetchCompiledIMkShader(IMkShaderCodeConstPtr code)
	{
		auto it= m_programCache.find(code->getProgramName());
		if (it != m_programCache.end())
		{
			IMkShaderPtr existingProgram= it->second;

			if (existingProgram->getProgramCode()->getCodeHash() == code->getCodeHash())
			{
				// Found a compiled version of the code
				return existingProgram;
			}
			else
			{
				// Old compiled program is stale so delete it
				m_programCache.erase(it);
			}
		}

		// (Re)compile program and add it to the cache
		IMkShaderPtr program= createIMkShader(code);
		if (program->compileProgram())
		{
			m_lastCompileLog.clear();
			m_programCache[code->getProgramName()]= program;
			return program;
		}
		else
		{
			// Keep the driver's log past the failed program, which is discarded here
			m_lastCompileLog= program->getCompileLog();
			return nullptr;
		}
	}

	virtual const std::string& getLastCompileLog() const override { return m_lastCompileLog; }

private:
	IMkGraphicsContext* m_ownerContext;
	std::string m_lastCompileLog;
	std::map<std::string, IMkShaderPtr> m_programCache;
	std::map<std::string, MkMaterialPtr> m_materialCache;
};

IMkShaderCachePtr createMkShaderCache(class IMkGraphicsContext* ownerContext)
{
	return std::make_shared<GlShaderCache>(ownerContext);
}

namespace InternalShaders
{
IMkShaderCodeConstPtr getPTTexturedFullScreenRGBQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_FULLSCREEN_RGB_TEXTURE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0); 
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;

				void main()
				{
					vec3 col = texture(rgbTexture, TexCoords).rgb;
					FragColor = vec4(col, 1.0);
				} 
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTUndistortTexturedFullScreenRGBQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_UNDISTORT_FULLSCREEN_RGB_TEXTURE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0); 
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;
				uniform sampler2D distortionTexture;

				void main()
				{
					vec2 offset = texture(distortionTexture, TexCoords.xy).rg;
					vec3 col = texture(rgbTexture, offset).rgb;

					FragColor = vec4(col, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
		x_shaderCode->addUniform("distortionTexture", eUniformSemantic::distortionTexture);
	}

	return x_shaderCode;
}

// NV12 (Y + interleaved UV planes) -> RGBA color conversion (ticket "Phase 6").
// Replaces the CUDA NV12ConversionKernel that used to do this on the plugin
// side - the plugin now only copies the decoded planes into GL textures (see
// CudaGLInterop.h in MikanARKitVideo), this shader does the actual YUV->RGB math.
IMkShaderCodeConstPtr getPTConvertNV12ToRGBAQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_CONVERT_NV12_TO_RGBA,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D lumaTexture;
				uniform sampler2D chromaTexture;
				// 1.0 selects BT.709 (HD) limited-range coefficients, 0.0 selects
				// BT.601 (SD) - set from the source frame's resolution (see
				// ARKitVideoSourceComponent::processDirectVideoFrame), the same
				// resolution-based heuristic MikanGStreamerVideoDevice::
				// extractColorimetryInfo falls back to when caps don't carry
				// explicit colorimetry.
				uniform float floatConstant0;

				void main()
				{
					float y = texture(lumaTexture, TexCoords).r * 255.0;
					vec2 uv = texture(chromaTexture, TexCoords).rg * 255.0;
					float u = uv.x - 128.0;
					float v = uv.y - 128.0;

					float fy = 1.164 * (y - 16.0);

					vec3 rgb601 = vec3(fy + 1.596 * v, fy - 0.391 * u - 0.813 * v, fy + 2.018 * u);
					vec3 rgb709 = vec3(fy + 1.793 * v, fy - 0.213 * u - 0.533 * v, fy + 2.112 * u);
					vec3 rgb = mix(rgb601, rgb709, floatConstant0);

					FragColor = vec4(clamp(rgb / 255.0, 0.0, 1.0), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("lumaTexture", eUniformSemantic::lumaTexture);
		x_shaderCode->addUniform("chromaTexture", eUniformSemantic::chromaTexture);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTTexturedFullScreenRGBAQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_FULLSCREEN_RGBA_TEXTURE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0); 
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbaTexture;

				void main()
				{
					FragColor = texture(rgbaTexture, TexCoords).rgba;
				} 
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbaTexture", eUniformSemantic::rgbaTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTFullScreenAlphaAsGrayQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_FULLSCREEN_ALPHA_AS_GRAY,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0); 
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbaTexture;

				void main()
				{
					float alpha = texture(rgbaTexture, TexCoords).a;
					FragColor = vec4(alpha, alpha, alpha, 1.0);
				} 
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbaTexture", eUniformSemantic::rgbaTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTResolveDownsampleRGBQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_RESOLVE_DOWNSAMPLE_RGB,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;
				// Source size in texels
				uniform vec2 screenSize;
				// Source texels covered by one destination pixel, per axis
				uniform float floatConstant0;
				uniform float floatConstant1;

				void main()
				{
					// One tap per source texel the destination pixel covers, capped to match the
					// camera's maximum client render scale. Taps sit at the centers of equal
					// sub-intervals of the footprint, so the estimate is exact at integer ratios.
					int tapsX = clamp(int(ceil(floatConstant0)), 1, 4);
					int tapsY = clamp(int(ceil(floatConstant1)), 1, 4);
					vec2 footprint = vec2(floatConstant0, floatConstant1) / screenSize;
					vec2 origin = TexCoords - 0.5 * footprint;
					vec2 tapStep = footprint / vec2(float(tapsX), float(tapsY));

					vec3 sumRGB = vec3(0.0);
					for (int y = 0; y < tapsY; ++y)
					{
						for (int x = 0; x < tapsX; ++x)
						{
							vec2 uv = origin + (vec2(float(x), float(y)) + 0.5) * tapStep;
							sumRGB += texture(rgbTexture, uv).rgb;
						}
					}

					FragColor = vec4(sumRGB / float(tapsX * tapsY), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
		x_shaderCode->addUniform("floatConstant1", eUniformSemantic::floatConstant1);
	}

	return x_shaderCode;
}

// Catmull-Rom upsample of an RGB texture over the 4x4 texels around each destination
// pixel, clamped at the texture's border. The filter passes through the source texels, so
// a destination the size of the source gets its texels back. It overshoots beside a hard
// edge, and the result is held at zero so no later pass meets a negative color.
IMkShaderCodeConstPtr getPTBicubicUpscaleRGBShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_BICUBIC_UPSCALE_RGB,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;

				void main()
				{
					ivec2 size = textureSize(rgbTexture, 0);
					ivec2 last = size - 1;

					// Texel centers sit at half integers, so after the shift a whole number is a
					// center and f is the distance past the nearest center below
					vec2 position = TexCoords * vec2(size) - 0.5;
					vec2 base = floor(position);
					vec2 f = position - base;

					// Catmull-Rom weights of the texels at -1, 0, 1 and 2 from the base
					vec2 weights[4];
					weights[0] = f * (-0.5 + f * (1.0 - 0.5 * f));
					weights[1] = 1.0 + f * f * (-2.5 + 1.5 * f);
					weights[2] = f * (0.5 + f * (2.0 - 1.5 * f));
					weights[3] = f * f * (-0.5 + 0.5 * f);

					vec3 sumRGB = vec3(0.0);
					for (int y = 0; y < 4; ++y)
					{
						for (int x = 0; x < 4; ++x)
						{
							ivec2 texelCoord = clamp(ivec2(base) + ivec2(x - 1, y - 1), ivec2(0), last);
							sumRGB += texelFetch(rgbTexture, texelCoord, 0).rgb * (weights[x].x * weights[y].y);
						}
					}

					FragColor = vec4(max(sumRGB, vec3(0.0)), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTResolveDownsampleRGBAQuad()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_RESOLVE_DOWNSAMPLE_RGBA,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbaTexture;
				// Source size in texels
				uniform vec2 screenSize;
				// Source texels covered by one destination pixel, per axis
				uniform float floatConstant0;
				uniform float floatConstant1;
				// What the alpha channel means: 0 nothing, 1 coverage, 2 one minus coverage
				uniform float floatConstant2;

				void main()
				{
					// One tap per source texel the destination pixel covers, capped to match the
					// camera's maximum client render scale. Taps sit at the centers of equal
					// sub-intervals of the footprint, so the estimate is exact at integer ratios.
					int tapsX = clamp(int(ceil(floatConstant0)), 1, 4);
					int tapsY = clamp(int(ceil(floatConstant1)), 1, 4);
					vec2 footprint = vec2(floatConstant0, floatConstant1) / screenSize;
					vec2 origin = TexCoords - 0.5 * footprint;
					vec2 tapStep = footprint / vec2(float(tapsX), float(tapsY));
					float tapCount = float(tapsX * tapsY);

					int alphaMode = int(floatConstant2 + 0.5);

					vec4 sumPlain = vec4(0.0);
					vec3 sumWeightedRGB = vec3(0.0);
					float sumCoverage = 0.0;
					for (int y = 0; y < tapsY; ++y)
					{
						for (int x = 0; x < tapsX; ++x)
						{
							vec2 uv = origin + (vec2(float(x), float(y)) + 0.5) * tapStep;
							vec4 texel = texture(rgbaTexture, uv);

							float coverage = alphaMode == 2 ? (1.0 - texel.a) : texel.a;
							sumPlain += texel;
							sumWeightedRGB += texel.rgb * coverage;
							sumCoverage += coverage;
						}
					}

					if (alphaMode == 0)
					{
						// The alpha channel carries no coverage, so every channel gets a plain box
						FragColor = sumPlain / tapCount;
					}
					else
					{
						// Averaging color and alpha separately blends the empty region's color into
						// a silhouette edge, which then composites darker than it should. Weighting
						// color by coverage is the premultiplied average, decoded back into the
						// convention the layer material reads.
						vec3 color = sumCoverage > 0.0 ? sumWeightedRGB / sumCoverage : vec3(0.0);
						float coverage = sumCoverage / tapCount;

						FragColor = vec4(color, alphaMode == 2 ? (1.0 - coverage) : coverage);
					}
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbaTexture", eUniformSemantic::rgbaTexture);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
		x_shaderCode->addUniform("floatConstant1", eUniformSemantic::floatConstant1);
		x_shaderCode->addUniform("floatConstant2", eUniformSemantic::floatConstant2);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getTextShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_TEXT,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				uniform vec2 screenSize;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(2.0*(aPos.x / screenSize.x) - 1.0, 1.0 - 2.0*(aPos.y / screenSize.y), 0.0, 1.0); 
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D glyphTexture;

				void main()
				{
					vec4 col = texture(glyphTexture, TexCoords);
					FragColor = col;
				} 
			)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("glyphTexture", eUniformSemantic::rgbaTexture);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getUnpackRGBALinearDepthTextureShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_UNPACK_RGBA_DEPTH_TEXTURE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0); 
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbaPackedDepthTexture;

				void main()
				{
					// Convert rgba8 packed linear depth to linear depth float
					vec4 rgba = texture(rgbaPackedDepthTexture, TexCoords).rgba;
					float linearDepth= dot( rgba, vec4(1.0, 1/255.0, 1/65025.0, 1/16581375.0) );

					// Output linear depth to color and non-linear depth to depth buffer
					FragColor = vec4(linearDepth, linearDepth, linearDepth, 1.0);
					gl_FragDepth = linearDepth;
				} 
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbaPackedDepthTexture", eUniformSemantic::rgbaTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPWireframeShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_WIREFRAME,
										  // vertex shader
										  R""""(
				#version 410
				uniform mat4 mvpMatrix;
				layout(location = 0) in vec3 in_position;
				void main()
				{
					gl_Position = mvpMatrix * vec4(in_position.xyz, 1);
					// Bias toward the camera so wireframe overlays win the depth
					// tie against the coincident solid mesh they are drawn over
					gl_Position.z -= 0.001 * gl_Position.w;
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 410 core
				uniform vec4 diffuseColor; 
				out vec4 out_FragColor;
				void main()
				{
					out_FragColor = diffuseColor;
				}
				)"""");
		x_shaderCode->addVertexAttribute("in_position", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("diffuseColor", eUniformSemantic::diffuseColorRGBA);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPSolidColorShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_SOLID_COLOR,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 mvpMatrix;

				void main()
				{
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				uniform vec4 diffuseColor;

				void main()
				{    
					FragColor = diffuseColor;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("diffuseColor", eUniformSemantic::diffuseColorRGBA);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPCUnlitColorShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PC_UNLIT_COLOR,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 inPosition;
				layout (location = 1) in vec4 inColor0; 

				uniform mat4 mvpMatrix;

				out vec4 fragColor;
				void main()
				{
					fragColor = inColor0;
					gl_Position = mvpMatrix * vec4(inPosition, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				in vec4 fragColor;
				out vec4 finalColor;

				void main()
				{    
					finalColor = fragColor;
				}
				)"""");
		x_shaderCode->addVertexAttribute("inPosition", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("inColor0", eVertexDataType::datatype_vec4, eVertexSemantic::color);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTTexturedShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_TEXTURED,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;
				layout (location = 1) in vec2 aTexCoords;

				uniform mat4 mvpMatrix;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;

				void main()
				{
					vec3 col = texture(rgbTexture, TexCoords).rgb;
					FragColor = vec4(col, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPNTTexturedShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PNT_TEXTURED,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;
				layout(location = 1) in vec3 v3NormalIn; 
				layout (location = 2) in vec2 aTexCoords;

				uniform mat4 mvpMatrix;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}  
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;

				void main()
				{
					vec3 col = texture(rgbTexture, vec2(TexCoords.x, 1 - TexCoords.y)).rgb;
					FragColor = vec4(col, 1.0);
				} 
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("v3NormalIn", eVertexDataType::datatype_vec3, eVertexSemantic::normal);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::diffuseTexture);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPNTTexturedColoredShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PNT_TEXTURED_LIT_COLORED,
										  // vertex shader
										  R""""(
				#version 410 
				uniform mat4 matrix; 
				layout(location = 0) in vec3 aPos; 
				layout(location = 1) in vec3 v3NormalIn; 
				layout(location = 2) in vec2 v2TexCoordsIn; 

				out vec3 Normal; // Normal for the fragment shader
				out vec2 TexCoords; // Texture coordinate for the fragment shader
				out vec3 FragPos; // Fragment position in world space

				uniform mat4 model; // Model matrix
				uniform mat4 view; // View matrix
				uniform mat4 projection; // Projection matrix

				void main() 
				{ 
					FragPos = vec3(model * vec4(aPos, 1.0)); // Position in world space
					Normal = mat3(transpose(inverse(model))) * v3NormalIn; // Transform normal to world space
					TexCoords = v2TexCoordsIn;
    
					gl_Position = projection * view * vec4(FragPos, 1.0); // Calculate the final position

				}
				)"""",
										  // fragment shader
										  R""""(
				#version 410 core

				in vec3 Normal; // Normal from the vertex shader
				in vec2 TexCoords; // Texture coordinate from the vertex shader
				in vec3 FragPos; // Position in world space from the vertex shader

				out vec4 FragColor;

				uniform sampler2D diffuse_tex;
				uniform vec3 lightDir; // The direction of the light
				uniform vec3 lightColor; // The color of the light
				uniform vec4 modelColor;
				uniform float ambientStrength;
				uniform vec3 cameraPos;
				uniform vec3 specularColor;
				uniform float shininess;

				void main()
				{
					// Ambient
					vec3 ambient = ambientStrength * lightColor;

					// Diffuse
					vec3 norm = normalize(Normal);
					vec3 lightDirNormalized = normalize(-lightDir);
					float diff = max(dot(norm, lightDirNormalized), 0.0);
					vec3 diffuse = diff * lightColor;

					// Specular
					vec3 viewDir = normalize(cameraPos - FragPos);
					vec3 reflectDir = reflect(lightDir, norm);
					float spec = pow(max(dot(viewDir, reflectDir), 0.0), shininess);
					vec3 specular = spec * specularColor * lightColor;

					// Combine ambient, diffuse, and specular
					vec4 lighting = vec4(ambient + diffuse + specular, 1.0);

					FragColor = texture(diffuse_tex, TexCoords) * lighting * modelColor;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("v3NormalIn", eVertexDataType::datatype_vec3, eVertexSemantic::normal);
		x_shaderCode->addVertexAttribute("v2TexCoordsIn", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("model", eUniformSemantic::modelMatrix);
		x_shaderCode->addUniform("view", eUniformSemantic::viewMatrix);
		x_shaderCode->addUniform("projection", eUniformSemantic::projectionMatrix);
		x_shaderCode->addUniform("diffuse_tex", eUniformSemantic::diffuseTexture);
		x_shaderCode->addUniform("modelColor", eUniformSemantic::diffuseColorRGBA);
		x_shaderCode->addUniform("lightDir", eUniformSemantic::lightDirection);
		x_shaderCode->addUniform("lightColor", eUniformSemantic::lightColorRGB);
		x_shaderCode->addUniform("ambientStrength", eUniformSemantic::ambientStrength);
		x_shaderCode->addUniform("cameraPos", eUniformSemantic::cameraPosition);
		x_shaderCode->addUniform("specularColor", eUniformSemantic::specularColorRGB);
		x_shaderCode->addUniform("shininess", eUniformSemantic::specularHighlights);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPNTSurfaceGridShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PNT_SURFACE_GRID,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;
				layout (location = 1) in vec3 aNormal;
				layout (location = 2) in vec2 aTexCoords;

				uniform mat4 modelMatrix;
				uniform mat4 viewMatrix;
				uniform mat4 projMatrix;

				out vec3 GridPosition;
				out vec3 GridNormal;
				out vec3 ViewPosition;
				out vec3 ViewNormal;

				void main()
				{
					// The grid turns with the mesh, but its spacing stays in meters under any scale
					vec3 scale= vec3(length(modelMatrix[0].xyz), length(modelMatrix[1].xyz), length(modelMatrix[2].xyz));
					mat4 mvMatrix= viewMatrix * modelMatrix;
					vec4 viewPosition= mvMatrix * vec4(aPos, 1.0);

					GridPosition= aPos * scale;
					GridNormal= aNormal / scale;
					ViewPosition= viewPosition.xyz;
					ViewNormal= transpose(inverse(mat3(mvMatrix))) * aNormal;

					gl_Position= projMatrix * viewPosition;
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec3 GridPosition;
				in vec3 GridNormal;
				in vec3 ViewPosition;
				in vec3 ViewNormal;

				// How much of this pixel the lines of one spacing cover, zero once the lines crowd together
				float gridCoverage(vec2 position, float spacing, float lineWidthPixels)
				{
					vec2 cell= position / spacing;
					vec2 cellsPerPixel= max(fwidth(cell), vec2(1e-6));
					vec2 pixelsToLine= (0.5 - abs(fract(cell) - 0.5)) / cellsPerPixel;
					vec2 coverage= 1.0 - smoothstep(0.5 * lineWidthPixels, 0.5 * lineWidthPixels + 1.0, pixelsToLine);
					coverage*= 1.0 - smoothstep(0.1, 0.3, cellsPerPixel);

					return max(coverage.x, coverage.y);
				}

				// Lines every centimeter, stronger every ten, strongest every meter
				float gridOnPlane(vec2 position)
				{
					float fine= 0.45 * gridCoverage(position, 0.01, 1.0);
					float medium= 0.7 * gridCoverage(position, 0.1, 1.5);
					float coarse= 0.9 * gridCoverage(position, 1.0, 2.0);

					return max(fine, max(medium, coarse));
				}

				void main()
				{
					// Blend the three axis planes by how squarely the surface faces each
					vec3 weights= pow(abs(normalize(GridNormal)), vec3(8.0));
					weights/= weights.x + weights.y + weights.z;
					float grid= weights.x * gridOnPlane(GridPosition.yz) + weights.y * gridOnPlane(GridPosition.xz)
								+ weights.z * gridOnPlane(GridPosition.xy);

					// Lit from the viewer on both sides, so every visible face shows its slope
					float facing= abs(dot(normalize(ViewNormal), normalize(-ViewPosition)));
					vec3 surfaceColor= vec3(0.68, 0.7, 0.73) * mix(0.35, 1.0, facing);

					FragColor= vec4(mix(surfaceColor, vec3(0.06, 0.09, 0.14), grid), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aNormal", eVertexDataType::datatype_vec3, eVertexSemantic::normal);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("modelMatrix", eUniformSemantic::modelMatrix);
		x_shaderCode->addUniform("viewMatrix", eUniformSemantic::viewMatrix);
		x_shaderCode->addUniform("projMatrix", eUniformSemantic::projectionMatrix);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPLinearDepthShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_LINEAR_DEPTH,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 modelMatrix;
				uniform mat4 viewMatrix;
				uniform mat4 projMatrix;

				out float depth;

				void main()
				{
					mat4 mvMatrix= viewMatrix * modelMatrix;
					mat4 mvpMatrix= projMatrix * mvMatrix;

					gl_Position = mvpMatrix * vec4(aPos, 1.0);
					depth = -(mvMatrix * vec4(aPos, 1.0)).z;
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core

				uniform mat4 projMatrix;

				in float depth;

				out vec4 FragColor;

				void main()
				{
					// Compute the zNear and zFar from projection matrix
					float A = projMatrix[2].z;
					float B = projMatrix[3].z;
					float zNear = - B / (1.0 - A);
					float zFar  =   B / (1.0 + A);

					// Compute linear depth [0, 1]
					float linearDepth = clamp((depth - zNear)/(zFar - zNear), 0.0, 1.0);

					// Output linear depth to color and depth buffers
					FragColor = vec4(linearDepth, linearDepth, linearDepth, 1.0);
					gl_FragDepth = linearDepth;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("modelMatrix", eUniformSemantic::modelMatrix);
		x_shaderCode->addUniform("viewMatrix", eUniformSemantic::viewMatrix);
		x_shaderCode->addUniform("projMatrix", eUniformSemantic::projectionMatrix);
	}

	return x_shaderCode;
}

// The linear depth Internal_P_LinearDepth writes, for a textured mesh whose transparent pixels hold no depth: a
// fragment whose texture alpha is under the cutoff writes nothing. It reads the texture coordinates at location 1, so a
// caller draws through it only a mesh whose layout has a vec2 texture coordinate there.
IMkShaderCodeConstPtr getPTLinearDepthCutoutShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_LINEAR_DEPTH_CUTOUT,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;
				layout (location = 1) in vec2 aTexCoords;

				uniform mat4 modelMatrix;
				uniform mat4 viewMatrix;
				uniform mat4 projMatrix;

				out vec2 vTexCoords;
				out float depth;

				void main()
				{
					mat4 mvMatrix= viewMatrix * modelMatrix;
					mat4 mvpMatrix= projMatrix * mvMatrix;

					vTexCoords = aTexCoords;
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
					depth = -(mvMatrix * vec4(aPos, 1.0)).z;
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core

				uniform mat4 projMatrix;
				uniform sampler2D cutoutTexture;
				uniform float alphaCutoff;

				in vec2 vTexCoords;
				in float depth;

				out vec4 FragColor;

				void main()
				{
					if (texture(cutoutTexture, vTexCoords).a < alphaCutoff)
						discard;

					// The zNear and zFar of the projection matrix, as Internal_P_LinearDepth recovers them
					float A = projMatrix[2].z;
					float B = projMatrix[3].z;
					float zNear = - B / (1.0 - A);
					float zFar  =   B / (1.0 + A);

					float linearDepth = clamp((depth - zNear)/(zFar - zNear), 0.0, 1.0);

					FragColor = vec4(linearDepth, linearDepth, linearDepth, 1.0);
					gl_FragDepth = linearDepth;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("modelMatrix", eUniformSemantic::modelMatrix);
		x_shaderCode->addUniform("viewMatrix", eUniformSemantic::viewMatrix);
		x_shaderCode->addUniform("projMatrix", eUniformSemantic::projectionMatrix);
		x_shaderCode->addUniform("cutoutTexture", eUniformSemantic::rgbaTexture);
		x_shaderCode->addUniform("alphaCutoff", eUniformSemantic::alphaCutoff);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTVisualizeGLDepthShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// Assumes float depth texture with non-linear depth values in [0, 1] range
		// and the perspective projection formula is using the OpenGL convention where:
		// Near plane(z = zNear) -> NDC z = -1 -> depth buffer = 0
		// Far plane(z = zFar) -> NDC z = 1 -> depth buffer = 1
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_NORMALIZE_DEPTH,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D depthTexture;
				uniform float zNear;
				uniform float zFar;

				void main()
				{
					// Sample non-linear depth from depth buffer [0, 1]
					float depth = texture(depthTexture, TexCoords).r;

					// Convert from [0, 1] depth buffer range to [-1, 1] NDC range
					float z_ndc = depth * 2.0 - 1.0;

					// Convert non-linear depth to linear eye-space depth using OpenGL perspective projection formula
					float eyeDepth = (2.0 * zNear * zFar) / (zFar + zNear - z_ndc * (zFar - zNear));

					// Normalize to [0, 1] range for visualization
					float zNorm = eyeDepth / zFar;

					FragColor = vec4(zNorm, zNorm, zNorm, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("depthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("zNear", eUniformSemantic::zNear);
		x_shaderCode->addUniform("zFar", eUniformSemantic::zFar);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTDepthColorizeShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// Takes the linear depth [0, 1] an Internal_P_LinearDepth pass wrote into a color
		// attachment and remaps it for a preview: window the range, bend the curve, then
		// apply a palette. Defaults (full range, linear curve, grayscale) reproduce the
		// source texture exactly.
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_DEPTH_COLORIZE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;
				// The slice of [0, 1] linear depth the ramp spans
				uniform float zNear;
				uniform float zFar;
				// 0 grayscale, 1 grayscale inverted, 2 turbo, 3 banded
				uniform float floatConstant0;
				// 0 linear, 1 gamma, 2 log
				uniform float floatConstant1;
				// Exponent for the gamma curve
				uniform float floatConstant2;

				// Compact polynomial fit of the turbo ramp. A lookup texture would read
				// closer to the reference, but keeping the math inline keeps this material
				// self contained like every other internal one.
				vec3 turbo(float t)
				{
					float r = 0.1357 + t * (4.5974 + t * (-42.3277 + t * (130.5887 + t * (-150.5666 + t * 58.1375))));
					float g = 0.0914 + t * (2.1856 + t * (4.8052 + t * (-14.0195 + t * (4.2109 + t * 2.7747))));
					float b = 0.1067 + t * (12.5925 + t * (-60.1097 + t * (109.0745 + t * (-88.5066 + t * 26.8183))));

					return clamp(vec3(r, g, b), 0.0, 1.0);
				}

				void main()
				{
					float depth = texture(rgbTexture, TexCoords).r;

					// Window the range, so a narrow slab of depth can fill the whole ramp
					float span = max(zFar - zNear, 1e-5);
					float t = clamp((depth - zNear) / span, 0.0, 1.0);

					int curve = int(floatConstant1 + 0.5);
					if (curve == 1)
					{
						t = pow(t, max(floatConstant2, 1e-3));
					}
					else if (curve == 2)
					{
						// log1p normalized back to [0, 1], which lifts the near range
						// harder than a gamma without an exponent to tune
						const float k = 99.0;
						t = log(1.0 + t * k) / log(1.0 + k);
					}

					int palette = int(floatConstant0 + 0.5);
					vec3 color;
					if (palette == 1)
					{
						color = vec3(1.0 - t);
					}
					else if (palette == 2)
					{
						color = turbo(t);
					}
					else if (palette == 3)
					{
						// Repeating ramp, so depth structure stays readable even when the
						// windowed range is still much wider than the subject
						const float bands = 16.0;
						color = vec3(fract(t * bands));
					}
					else
					{
						color = vec3(t);
					}

					FragColor = vec4(color, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
		x_shaderCode->addUniform("zNear", eUniformSemantic::zNear);
		x_shaderCode->addUniform("zFar", eUniformSemantic::zFar);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
		x_shaderCode->addUniform("floatConstant1", eUniformSemantic::floatConstant1);
		x_shaderCode->addUniform("floatConstant2", eUniformSemantic::floatConstant2);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTLinearToHardwareDepthShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// The inverse of Internal_P_LinearDepth: takes the linear [0, 1] depth that shader wrote
		// (measured between the zNear and zFar recovered from the same projection matrix) and writes
		// the hardware depth the fixed-function pipeline would have produced for that eye depth, so
		// geometry rasterized afterwards through the same projection depth tests against it.
		// Color output is a placeholder; callers mask color writes.
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_LINEAR_TO_HARDWARE_DEPTH,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D depthTexture;
				uniform mat4 projMatrix;

				void main()
				{
					// Compute the zNear and zFar from projection matrix (same as Internal_P_LinearDepth)
					float A = projMatrix[2].z;
					float B = projMatrix[3].z;
					float zNear = - B / (1.0 - A);
					float zFar  =   B / (1.0 + A);

					// Linear depth [0, 1] back to eye-space depth
					float linearDepth = texture(depthTexture, TexCoords).r;
					float eyeDepth = zNear + linearDepth * (zFar - zNear);

					// Eye-space depth to hardware depth through the OpenGL perspective mapping
					float z_ndc = (zFar + zNear - 2.0 * zNear * zFar / eyeDepth) / (zFar - zNear);
					float hardwareDepth = (linearDepth >= 1.0) ? 1.0 : clamp(z_ndc * 0.5 + 0.5, 0.0, 1.0);

					FragColor = vec4(hardwareDepth, hardwareDepth, hardwareDepth, 1.0);
					gl_FragDepth = hardwareDepth;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("depthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("projMatrix", eUniformSemantic::projectionMatrix);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPM5544TestCardShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// PM5544 Test Card from here: https://www.shadertoy.com/view/4ccyWH
		// CRT effects from here: https://www.shadertoy.com/view/XtlSD7
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_PM5544_TEST_CARD,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				uniform vec2  screenSize;
				uniform float time;

				const vec2 R = vec2(768, 576);

				// A function rather than a macro: some drivers try to expand a function-like
				// macro wherever its name appears, even without a following '(', and this
				// shader also uses 'color' as a parameter name
				vec3 pmColor(vec3 a, bool b)
				{
					return (b ? 244. - a : a) / 255.;
				}

				// ---- CRT effects ------------------------------------------------

				vec2 CRTCurveUV(vec2 uv)
				{
					uv = uv * 2.0 - 1.0;
					vec2 offset = abs(uv.yx) / vec2(6.0, 4.0);
					uv = uv + uv * offset * offset;
					uv = uv * 0.5 + 0.5;
					return uv;
				}

				void DrawVignette(inout vec3 color, vec2 uv)
				{
					float vignette = uv.x * uv.y * (1.0 - uv.x) * (1.0 - uv.y);
					vignette = clamp(pow(16.0 * vignette, 0.3), 0.0, 1.0);
					color *= vignette;
				}

				void DrawScanline(inout vec3 color, vec2 uv)
				{
					float scanline = clamp(0.95 + 0.05 * cos(3.14 * (uv.y + 0.008 * time) * 240.0), 0.0, 1.0);
					float grille   = 0.85 + 0.15 * clamp(1.5 * cos(3.14 * uv.x * 640.0), 0.0, 1.0);
					color *= scanline * grille * 1.2;
				}

				// ---- PM5544 test card -------------------------------------------

				vec3 PM5544(vec2 I)
				{
					vec3 col = vec3(122) / 255.;

					I = (I - .5) * R;

					vec2 i = I / 42. + .5,
					     p = fract(i) * 42.,
					     q = abs(I);

					if (length(I) < 252.)
					{
						int y = int(I.y) / 21,
						    i = int(ceil(I.x / 84.));

						vec2 c = vec2(61, 242) / 255.;

						if      (y < -8) col = q.x < 19. ? c.yxx : c.yyx;
						else if (y < -6) col = vec3(float(q.x > 126.));
						else if (y < -4) col = .2 * vec3(floor((I.x+sin(time)*100.0) / 84.)) + .6;
						else if (y <  0)
						{
							float w, p;
							if (i == -2) { w = 1.5;  p = 5.4; }
							if (i == -1) { w = 2.5;  p = 5.3; }
							if (i ==  0) { w = 3.5;  p = 3.3; }
							if (i ==  1) { w = 4.;   p = 0.8; }
							if (i ==  2) { w = 4.5;  p = 4.1; }
							if (i ==  3) { w = 5.25; p = 1.1; }
							col = .3625 * vec3(sin(36.8 * w * fract(I.x / 84.) + p + time*5.0) + 1.);
						}
						else if (y < 1)
						{
							col = vec3(0);
							if (p.x > 40. || p.x <  2.) col = vec3(2) / 3.;
							if (p.x > 41. || p.x <  1.) col = vec3(1);
							if (q.x < 2.) col = vec3(float(4 - int(q.x))) / 3.;
							if (abs(p.y - 21.) < 1.) col = vec3(1);
						}
						else if (q.x < 19. && y < 3) col = vec3(float(q.x < 2. ? 4 - int(q.x) : 0)) / 3.;
						else if (y < 5)
						{ 
							int i2 = int(ceil((I.x-sin(time)*75.0) / 84.));

							col = vec3(c[(5 * i2 + 3) / 7 & 1], c[int(i2 < 1)], c[i2 & 1]);
						}
						else if (y < 7) col = vec3(1) - .75 * mod(ceil((I.x+time*25.0) / 29.6), 2.);
						else if (y < 9)
						{
							col = vec3(float(q.x < 126.));
							I.x = abs(I.x + 105.);
							if (I.x < 2.) col = vec3(float(int(I.x) - 1)) / 3.;
						}
						else col = vec3(float(q.x > 84. || y > 10));
					}
					else
					{
						i = floor(i);
						if (abs(i.x) > 8. || abs(i.y) > 6.) col = vec3(float(mod(i.x + i.y, 2.) < .5));
						if (p.y > 41. || p.y < 1.) col = vec3(1);
						if (q.x > 273. && q.x < 314. && q.y < 230.)
							col = I.x > 0. ? pmColor(vec3(122, 100, 233), I.y > 0.)
							               : pmColor(vec3(184,  90, 122), I.y > 0.);
						if (q.x > 232. && q.x < 273. && q.y > 148. && q.y < 230.)
							col = pmColor(vec3(157, 122, 30), I.y > 0.);
						if (q.x < 271. || q.x > 275. || q.y < 148. || q.y > 230.)
						{
							if (p.x > 40. || p.x < 2.) col = (col + 2.) / 3.;
							if (p.x > 41. || p.x < 1.) col = vec3(1);
						}
					}

					return col;
				}

				// ---- Entry point ------------------------------------------------

				void main()
				{
					FragColor = vec4(0, 0, 0, 1);

					// Flat UV [0,1] and CRT-curved UV
					vec2 uv    = gl_FragCoord.xy / screenSize;
					vec2 crtUV = CRTCurveUV(uv);

					// Black outside the curved screen edge
					if (crtUV.x < 0.0 || crtUV.x > 1.0 || crtUV.y < 0.0 || crtUV.y > 1.0)
						return;

					// Map curved UV back to PM5544 pixel space
					vec2 I = crtUV * screenSize;
					if (1.5 * abs(I.x - .5 * screenSize.x) > screenSize.y) return;
					I.x -= .5 * screenSize.x;
					I /= R * screenSize.y / R.y;
					I.x += .5;

					vec3 col = PM5544(I);

					// CRT post-processing (vignette uses curved UV, scanlines use flat UV)
					DrawVignette(col, crtUV);
					DrawScanline(col, uv);

					FragColor = vec4(col, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("time", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPConeVolumeShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_CONE_VOLUME,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 mvpMatrix;

				out float vertZ;

				void main()
				{
					vertZ = aPos.z;
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in float vertZ;

				uniform vec4 diffuseColor;

				void main()
				{
					// Bake intensity fade into RGB so it works with additive (ONE, ONE) blending.
					// fade = 1 at tip (z=0), 0 at base (z=-1).
					float fade = clamp(1.0 + vertZ, 0.0, 1.0);
					FragColor = vec4(diffuseColor.rgb * (diffuseColor.a * fade), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("diffuseColor", eUniformSemantic::diffuseColorRGBA);
	}

	return x_shaderCode;
}

// The viewport's reference grid, on a quad in the grid plane. The plane coordinates are meters
// from the world origin, so the lines stay put while the quad follows the view.
IMkShaderCodeConstPtr getPWorldGridShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_WORLD_GRID,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 mvpMatrix;
				// Quad center, half size, and 1 to draw behind the whole scene
				uniform vec4 quadPlacement;

				out vec2 PlanePosition;

				void main()
				{
					PlanePosition= quadPlacement.xy + aPos.xy * quadPlacement.z;
					gl_Position= mvpMatrix * vec4(PlanePosition, 0.0, 1.0);

					// Behind anything lying in the plane, such as a marker on the floor
					gl_Position.z+= 0.00002 * gl_Position.w;
					if (quadPlacement.w > 0.5)
						gl_Position.z= 0.99999 * gl_Position.w;
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 PlanePosition;

				uniform vec4 quadPlacement;
				uniform vec4 eyePosition;
				uniform float floatConstant0; // base cell size in meters
				uniform vec4 diffuseColor;
				uniform vec4 uAxisColor;
				uniform vec4 vAxisColor;

				// The closest spacing in pixels a level is drawn at
				const float MIN_SPACING_PIXELS= 6.0;
				const float MINOR_ALPHA= 0.3;
				const float MAJOR_ALPHA= 0.6;

				// How much of this pixel a line covers, from its distance in meters on each plane axis
				vec2 lineCoverage(vec2 distanceToLine, vec2 metersPerPixel, float widthPixels)
				{
					vec2 pixels= distanceToLine / metersPerPixel;
					return 1.0 - smoothstep(0.5 * widthPixels - 0.5, 0.5 * widthPixels + 0.5, pixels);
				}

				float gridLevel(float spacing, vec2 metersPerPixel)
				{
					vec2 cell= PlanePosition / spacing;
					vec2 distanceToLine= (0.5 - abs(fract(cell) - 0.5)) * spacing;
					vec2 coverage= lineCoverage(distanceToLine, metersPerPixel, 1.2);

					// Foreshortened lines that crowd together fade out instead of shimmering
					coverage*= 1.0 - smoothstep(0.1, 0.4, metersPerPixel / spacing);

					return max(coverage.x, coverage.y);
				}

				void main()
				{
					vec2 dx= dFdx(PlanePosition);
					vec2 dy= dFdy(PlanePosition);
					vec2 metersPerPixel= max(sqrt(dx * dx + dy * dy), vec2(1e-7));
					// The footprint across the view, which foreshortening leaves alone
					float footprint= max(min(length(dx), length(dy)), 1e-7);

					// Three levels a factor of ten apart. Every weight at fade 1 equals its finer
					// neighbor's at fade 0, so a level changes role without a visible step.
					float level= log(footprint * MIN_SPACING_PIXELS / floatConstant0) / log(10.0);
					float fade= fract(level);
					float spacing= floatConstant0 * pow(10.0, floor(level) + 1.0);
					float alpha= gridLevel(spacing, metersPerPixel) * MINOR_ALPHA * (1.0 - fade);
					alpha= max(alpha, gridLevel(spacing * 10.0, metersPerPixel) * mix(MAJOR_ALPHA, MINOR_ALPHA, fade));
					alpha= max(alpha, gridLevel(spacing * 100.0, metersPerPixel) * MAJOR_ALPHA);

					vec4 color= vec4(diffuseColor.rgb, alpha * diffuseColor.a);

					// The u axis is the line v = 0, and the v axis the line u = 0
					vec2 axisCoverage= lineCoverage(abs(PlanePosition), metersPerPixel, 1.8);
					color= mix(color, vec4(uAxisColor.rgb, 1.0), axisCoverage.y * uAxisColor.a);
					color= mix(color, vec4(vAxisColor.rgb, 1.0), axisCoverage.x * vAxisColor.a);

					// Fade out ahead of the quad's edge, and toward the horizon
					float edge= length(PlanePosition - quadPlacement.xy) / quadPlacement.z;
					color.a*= 1.0 - smoothstep(0.4, 1.0, edge);
					if (eyePosition.w > 0.5)
					{
						vec3 toEye= normalize(eyePosition.xyz - vec3(PlanePosition, 0.0));
						color.a*= smoothstep(0.01, 0.2, abs(toEye.z));
					}

					if (color.a <= 0.0)
						discard;
					FragColor= color;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("quadPlacement", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("eyePosition", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
		x_shaderCode->addUniform("diffuseColor", eUniformSemantic::diffuseColorRGBA);
		x_shaderCode->addUniform("uAxisColor", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("vAxisColor", eUniformSemantic::float4Param);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPSHEnvironmentShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// Draws an order-2 spherical harmonic environment on a mesh, evaluating
		// radiance along the direction from the mesh's origin to the fragment.
		// Intended for a unit sphere, where the object-space position IS that
		// direction - so the mesh must be drawn with an unrotated transform for
		// the environment (which is world space) to line up.
		//
		// This is the editor twin of the Unreal skydome material, and uses the
		// same basis constants as sh_eval_basis in SphericalHarmonics.cpp.
		// Unreal needs a Y/Z swap because its space is a handedness flip away;
		// here the direction is already Mikan space, so there is no swap.
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_SH_ENVIRONMENT,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 mvpMatrix;

				out vec3 vertDirection;

				void main()
				{
					vertDirection = aPos;
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec3 vertDirection;

				uniform vec3 shCoefficient0;
				uniform vec3 shCoefficient1;
				uniform vec3 shCoefficient2;
				uniform vec3 shCoefficient3;
				uniform vec3 shCoefficient4;
				uniform vec3 shCoefficient5;
				uniform vec3 shCoefficient6;
				uniform vec3 shCoefficient7;
				uniform vec3 shCoefficient8;

				void main()
				{
					vec3 n = normalize(vertDirection);

					vec3 radiance =
						  0.282095 * shCoefficient0
						+ 0.488603 * (n.y * shCoefficient1 + n.z * shCoefficient2 + n.x * shCoefficient3)
						+ 1.092548 * (n.x * n.y) * shCoefficient4
						+ 1.092548 * (n.y * n.z) * shCoefficient5
						+ 0.315392 * (3.0 * n.z * n.z - 1.0) * shCoefficient6
						+ 1.092548 * (n.x * n.z) * shCoefficient7
						+ 0.546274 * (n.x * n.x - n.y * n.y) * shCoefficient8;

					// Order-2 SH rings negative around sharp lights - that is
					// inherent to the representation, not a bad fit - so clamp
					// exactly as every other consumer of this environment does.
					FragColor = vec4(max(radiance, vec3(0.0)), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("shCoefficient0", eUniformSemantic::shCoefficient0);
		x_shaderCode->addUniform("shCoefficient1", eUniformSemantic::shCoefficient1);
		x_shaderCode->addUniform("shCoefficient2", eUniformSemantic::shCoefficient2);
		x_shaderCode->addUniform("shCoefficient3", eUniformSemantic::shCoefficient3);
		x_shaderCode->addUniform("shCoefficient4", eUniformSemantic::shCoefficient4);
		x_shaderCode->addUniform("shCoefficient5", eUniformSemantic::shCoefficient5);
		x_shaderCode->addUniform("shCoefficient6", eUniformSemantic::shCoefficient6);
		x_shaderCode->addUniform("shCoefficient7", eUniformSemantic::shCoefficient7);
		x_shaderCode->addUniform("shCoefficient8", eUniformSemantic::shCoefficient8);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTLinearizeRGBShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// Converts a non-linear (gamma/sRGB encoded) RGB texture to linear color space, carrying
		// the texture's alpha through unchanged (1 for an RGB texture).
		// The transferFunction uniform carries the integer value of the eVideoTransferFunction
		// enum (from IVideoDevice.h) as a float. Only a pragmatic subset is handled; anything
		// unrecognized (HLG, PQ, log, INVALID, etc.) falls back to an sRGB decode.
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_LINEARIZE_RGB,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;
				uniform float transferFunction;

				// eVideoTransferFunction enum values (see IVideoDevice.h)
				const int TF_NoGamma   = 0;
				const int TF_Gamma_1_0 = 1;
				const int TF_Gamma_1_8 = 2;
				const int TF_Gamma_2_0 = 3;
				const int TF_Gamma_2_2 = 4;
				const int TF_Gamma_2_6 = 5;
				const int TF_Gamma_2_8 = 6;
				const int TF_BT709     = 8;
				const int TF_SRGB      = 14;

				vec3 srgbToLinear(vec3 c)
				{
					vec3 lo = c / 12.92;
					vec3 hi = pow((c + 0.055) / 1.055, vec3(2.4));
					return mix(lo, hi, step(vec3(0.04045), c));
				}

				vec3 bt709ToLinear(vec3 c)
				{
					vec3 lo = c / 4.5;
					vec3 hi = pow((c + 0.099) / 1.099, vec3(1.0 / 0.45));
					return mix(lo, hi, step(vec3(0.081), c));
				}

				void main()
				{
					vec4 sampled = texture(rgbTexture, TexCoords);
					vec3 encoded = sampled.rgb;
					int tf = int(floor(transferFunction + 0.5));

					vec3 linearColor;
					if (tf == TF_Gamma_1_0 || tf == TF_NoGamma)
						linearColor = encoded; // already linear
					else if (tf == TF_BT709)
						linearColor = bt709ToLinear(encoded);
					else if (tf == TF_Gamma_1_8)
						linearColor = pow(encoded, vec3(1.8));
					else if (tf == TF_Gamma_2_0)
						linearColor = pow(encoded, vec3(2.0));
					else if (tf == TF_Gamma_2_2)
						linearColor = pow(encoded, vec3(2.2));
					else if (tf == TF_Gamma_2_6)
						linearColor = pow(encoded, vec3(2.6));
					else if (tf == TF_Gamma_2_8)
						linearColor = pow(encoded, vec3(2.8));
					else // TF_SRGB and all unrecognized values fall back to sRGB decode
						linearColor = srgbToLinear(encoded);

					FragColor = vec4(linearColor, sampled.a);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
		x_shaderCode->addUniform("transferFunction", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

IMkShaderCodeConstPtr getPTLinearToSRGBShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		// Converts a linear RGB texture back to sRGB encoding (plain gamma encode, no tonemapping).
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_LINEAR_TO_SRGB,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D rgbTexture;

				vec3 linearToSrgb(vec3 c)
				{
					c = clamp(c, 0.0, 1.0);
					vec3 lo = c * 12.92;
					vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
					return mix(lo, hi, step(vec3(0.0031308), c));
				}

				void main()
				{
					vec3 linearColor = texture(rgbTexture, TexCoords).rgb;
					FragColor = vec4(linearToSrgb(linearColor), 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("rgbTexture", eUniformSemantic::rgbTexture);
	}

	return x_shaderCode;
}

// Depth min/max pass 1: the min and max of a one channel image over a horizontal
// band of floatConstant0 pixels either side, packed as (min, max).
// The window is clamped at the image border, so every pixel sees 2r + 1 taps.
IMkShaderCodeConstPtr getPTDepthMinMaxHShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_DEPTH_MINMAX_H,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D depthTexture;
				// Mask size in pixels
				uniform vec2 screenSize;
				// Band radius in pixels
				uniform float floatConstant0;

				void main()
				{
					ivec2 p = ivec2(gl_FragCoord.xy);
					ivec2 last = ivec2(screenSize) - 1;
					// The same bound as VideoPixelRadius::k_maxPassRadius
					int r = clamp(int(floatConstant0 + 0.5), 1, 256);

					float mn = texelFetch(depthTexture, p, 0).r;
					float mx = mn;
					for (int i = -r; i <= r; ++i)
					{
						ivec2 q = clamp(p + ivec2(i, 0), ivec2(0), last);
						float d = texelFetch(depthTexture, q, 0).r;
						mn = min(mn, d);
						mx = max(mx, d);
					}

					FragColor = vec4(mn, mx, 0.0, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("depthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

// Depth min/max pass 2: the vertical half of the separable window, the
// min of the pass 1 mins and the max of the pass 1 maxes over the same band
// along y. The pass 1 target is linearly filtered, so it is read with texelFetch.
IMkShaderCodeConstPtr getPTDepthMinMaxVShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_DEPTH_MINMAX_V,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				// Pass 1 result: min in r, max in g
				uniform sampler2D minMaxTexture;
				// Mask size in pixels
				uniform vec2 screenSize;
				// Band radius in pixels
				uniform float floatConstant0;

				void main()
				{
					ivec2 p = ivec2(gl_FragCoord.xy);
					ivec2 last = ivec2(screenSize) - 1;
					// The same bound as VideoPixelRadius::k_maxPassRadius
					int r = clamp(int(floatConstant0 + 0.5), 1, 256);

					vec2 center = texelFetch(minMaxTexture, p, 0).rg;
					float mn = center.r;
					float mx = center.g;
					for (int j = -r; j <= r; ++j)
					{
						ivec2 q = clamp(p + ivec2(0, j), ivec2(0), last);
						vec2 window = texelFetch(minMaxTexture, q, 0).rg;
						mn = min(mn, window.r);
						mx = max(mx, window.g);
					}

					FragColor = vec4(mn, mx, 0.0, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("minMaxTexture", eUniformSemantic::textureParam);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

// The fullscreen vertex shader the depth of field passes share
static const char* k_depthOfFieldVertexShader= R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""";

// The thin lens circle of confusion both depth of field passes evaluate from the
// client's linear depth, so the dilated reach and the gather's per tap test agree.
// The depth texture may be a different size than the color the passes run at, so
// it is fetched by normalized coordinate.
static const char* k_depthOfFieldLensFunctions= R""""(
				// Linear depth normalized between zNear and zFar, 1 where nothing was drawn
				uniform sampler2D depthTexture;
				// x zNear and y zFar in meters, z the circle of confusion scale (half the focal
				// length in pixels times the aperture diameter in meters), w 1 / focus distance
				uniform vec4 lensParams;
				// Largest blur radius in pixels
				uniform float floatConstant0;

				const float k_emptyDepth = 0.999;

				ivec2 depthTexelAt(vec2 uv)
				{
					ivec2 size = textureSize(depthTexture, 0);
					return clamp(ivec2(uv * vec2(size)), ivec2(0), size - 1);
				}

				// Eye depth in meters, or -1 where the client drew nothing
				float eyeDepthAt(vec2 uv)
				{
					float linearDepth = texelFetch(depthTexture, depthTexelAt(uv), 0).r;
					return linearDepth >= k_emptyDepth ? -1.0 : mix(lensParams.x, lensParams.y, linearDepth);
				}

				// Blur radius in pixels, 0 where the client drew nothing
				float cocRadius(float eyeDepth)
				{
					if (eyeDepth < 0.0)
						return 0.0;

					return min(lensParams.z * abs(lensParams.w - 1.0 / max(eyeDepth, 1e-4)), floatConstant0);
				}
				)"""";

// Depth of field pass 1: the circle of confusion radius per pixel of the color, in r,
// which the depth min/max passes then dilate into the reach of every blur.
IMkShaderCodeConstPtr getPTDepthOfFieldCoCShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		const std::string fragmentShader= std::string(R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;
				)"""") + k_depthOfFieldLensFunctions
										  + R""""(
				void main()
				{
					FragColor = vec4(cocRadius(eyeDepthAt(TexCoords)), 0.0, 0.0, 1.0);
				}
				)"""";

		x_shaderCode=
			createIMkShaderCode(INTERNAL_MATERIAL_PT_DEPTH_OF_FIELD_COC, k_depthOfFieldVertexShader, fragmentShader);
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("depthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("lensParams", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

// Depth of field pass 2: a scatter-as-gather disc blur of the client color. A golden
// angle spiral of taps covers the dilated reach. Taps nearer than the center are a
// foreground whose spread energy covers the pixel, unnormalized, so a blurry silhouette
// fades out over the transparent region around it. The rest are a background,
// normalized, with each tap's radius held to the center's so a blurry surface behind
// never bleeds over a sharp one in front. Empty taps join the background at the
// center's radius, which is what lets a blurry surface's own edge turn transparent.
// The foreground goes over the background in premultiplied color, and the result is
// written back in the alpha convention it was read in.
IMkShaderCodeConstPtr getPTDepthOfFieldGatherShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		const std::string fragmentShader= std::string(R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;
				)"""") + k_depthOfFieldLensFunctions
										  + R""""(
				uniform sampler2D rgbaTexture;
				// The dilated circle of confusion, the largest radius that reaches each pixel, in g
				uniform sampler2D reachTexture;
				// Color size in texels
				uniform vec2 screenSize;
				// What the alpha channel means: 0 nothing (read as coverage), 1 coverage, 2 one minus coverage
				uniform float floatConstant1;

				const int k_tapCount = 64;
				const float k_goldenAngle = 2.39996323;
				const float k_pi = 3.14159265;

				int alphaMode() { return int(floatConstant1 + 0.5); }

				// Nearest rather than filtered: a filtered tap across a silhouette mixes the empty
				// region's color into the edge before the alpha can weight it out
				vec4 premultipliedAt(vec2 uv)
				{
					ivec2 texelCoord = clamp(ivec2(uv * screenSize), ivec2(0), ivec2(screenSize) - 1);
					vec4 texel = texelFetch(rgbaTexture, texelCoord, 0);
					float coverage = alphaMode() == 2 ? (1.0 - texel.a) : texel.a;
					return vec4(texel.rgb * coverage, coverage);
				}

				// The share of a source's spread energy that one tap of the given area receives. A
				// source covers its own half pixel plus its blur radius, and spreads over at least
				// that half pixel's area.
				float tapWeight(float radius, float tapDistance, float tapArea)
				{
					float r = max(radius, 0.5);
					return tapArea * clamp(radius - tapDistance + 0.5, 0.0, 1.0) / (k_pi * r * r);
				}

				void main()
				{
					float reach = texelFetch(reachTexture, ivec2(gl_FragCoord.xy), 0).g;
					if (reach < 0.5)
					{
						FragColor = texelFetch(rgbaTexture, ivec2(gl_FragCoord.xy), 0);
						return;
					}

					float centerDepth = eyeDepthAt(TexCoords);
					float centerRadius = cocRadius(centerDepth);
					vec2 texelSize = 1.0 / screenSize;
					float tapArea = k_pi * reach * reach / float(k_tapCount);

					// The center pixel is background at its own area
					float backgroundWeight = tapWeight(centerRadius, 0.0, 1.0);
					vec4 backgroundSum = premultipliedAt(TexCoords) * backgroundWeight;
					vec4 foregroundSum = vec4(0.0);
					float foregroundEnergy = 0.0;

					for (int i = 0; i < k_tapCount; ++i)
					{
						float tapDistance = reach * sqrt((float(i) + 0.5) / float(k_tapCount));
						float angle = float(i) * k_goldenAngle;
						vec2 uv = TexCoords + tapDistance * vec2(cos(angle), sin(angle)) * texelSize;

						float tapDepth = eyeDepthAt(uv);
						vec4 tapColor = premultipliedAt(uv);
						bool bNearer = tapDepth >= 0.0 && (centerDepth < 0.0 || tapDepth < centerDepth * 0.98);
						if (bNearer)
						{
							float weight = tapWeight(cocRadius(tapDepth), tapDistance, tapArea);
							foregroundSum += tapColor * weight;
							foregroundEnergy += weight;
						}
						else
						{
							float radius = tapDepth < 0.0 ? centerRadius : min(cocRadius(tapDepth), centerRadius);
							float weight = tapWeight(radius, tapDistance, tapArea);
							backgroundSum += tapColor * weight;
							backgroundWeight += weight;
						}
					}

					// A nearer surface's energy covers at most the whole pixel
					vec4 foreground = foregroundEnergy > 0.0
						? foregroundSum * (min(foregroundEnergy, 1.0) / foregroundEnergy)
						: vec4(0.0);
					vec4 background = backgroundSum / backgroundWeight;
					vec4 result = foreground + (1.0 - foreground.a) * background;

					vec3 color = result.a > 1e-5 ? result.rgb / result.a : vec3(0.0);
					FragColor = vec4(color, alphaMode() == 2 ? (1.0 - result.a) : result.a);
				}
				)"""";

		x_shaderCode=
			createIMkShaderCode(INTERNAL_MATERIAL_PT_DEPTH_OF_FIELD_GATHER, k_depthOfFieldVertexShader, fragmentShader);
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("depthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("lensParams", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
		x_shaderCode->addUniform("rgbaTexture", eUniformSemantic::rgbaTexture);
		x_shaderCode->addUniform("reachTexture", eUniformSemantic::textureParam);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("floatConstant1", eUniformSemantic::floatConstant1);
	}

	return x_shaderCode;
}

// Matte depth refine: applies a frame's occlusion matte to a linear depth mask using
// the window min and max the two depth min/max passes computed over the band. The
// matte is 0 where the matte removes a mesh pixel, 0.5 where it keeps it and 1 where
// it adds one. An added pixel takes the nearest depth around it, the object the matte
// extended; a removed pixel takes the farthest, the surface behind or the far plane.
// The matte is sampled by normalized coordinate so it may be at another resolution.
IMkShaderCodeConstPtr getPTMatteDepthRefineShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_MATTE_DEPTH_REFINE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				// Linear depth mask, 1 where nothing was drawn
				uniform sampler2D depthTexture;
				// The matte: 0 removed, 0.5 keep, 1 added
				uniform sampler2D alphaTexture;
				// Pass 2 result: window min in r, window max in g
				uniform sampler2D minMaxTexture;
				// Mask size in pixels
				uniform vec2 screenSize;

				void main()
				{
					ivec2 p = ivec2(gl_FragCoord.xy);
					float dp = texelFetch(depthTexture, p, 0).r;
					vec2 window = texelFetch(minMaxTexture, p, 0).rg;
					float label = texture(alphaTexture, (vec2(p) + 0.5) / screenSize).r;

					float result = dp;
					if (label > 0.75)
					{
						result = window.r;
					}
					else if (label < 0.25)
					{
						result = window.g;
					}

					FragColor = vec4(result, result, result, 1.0);
					gl_FragDepth = result;
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("depthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("alphaTexture", eUniformSemantic::alphaTexture);
		x_shaderCode->addUniform("minMaxTexture", eUniformSemantic::textureParam);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
	}

	return x_shaderCode;
}

// A shadow caster's depth from a light. Only the position attribute is declared, so any mesh whose layout starts with
// a vec3 position draws through its own vertex array. The color output is a placeholder the depth target never keeps.
IMkShaderCodeConstPtr getPShadowCasterDepthShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_SHADOW_CASTER_DEPTH,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 mvpMatrix;

				void main()
				{
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				void main()
				{
					FragColor = vec4(1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
	}

	return x_shaderCode;
}

// A cutout shadow caster's depth from a light: a fragment whose picture alpha is under the cutoff casts nothing, so the
// shadow takes the picture's silhouette. It reads the texture coordinates at location 1, so a caller draws through it
// only a mesh whose layout has a vec2 texture coordinate there.
IMkShaderCodeConstPtr getPTShadowCasterCutoutShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_SHADOW_CASTER_CUTOUT,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;
				layout (location = 1) in vec2 aTexCoords;

				uniform mat4 mvpMatrix;

				out vec2 vTexCoords;

				void main()
				{
					vTexCoords = aTexCoords;
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				uniform sampler2D cutoutTexture;
				uniform float alphaCutoff;

				in vec2 vTexCoords;

				out vec4 FragColor;

				void main()
				{
					// The same test the cutout shape material makes, so the shadow has the drawn silhouette
					if (texture(cutoutTexture, vTexCoords).a < alphaCutoff)
						discard;
					FragColor = vec4(1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("cutoutTexture", eUniformSemantic::rgbaTexture);
		x_shaderCode->addUniform("alphaCutoff", eUniformSemantic::alphaCutoff);
	}

	return x_shaderCode;
}

// One light's share of the shape shadow factor: each working buffer pixel with depth is rebuilt in world space,
// projected into the light's map and compared with a slope-scaled bias over a 3x3 neighborhood. It writes
// shadowWeight * occluded, so a reverse subtract blend over a buffer cleared to 1 gives 1 - the sum over the lights.
IMkShaderCodeConstPtr getPTShadowLookupShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_SHADOW_LOOKUP,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				// The working buffer's hardware depth
				uniform sampler2D sceneDepthTexture;
				// The light's caster depth, hardware depth through lightProjection
				uniform sampler2D shadowMapTexture;
				// The inverse of the view projection the working buffer's depth was written through
				uniform mat4 inverseViewProjection;
				uniform mat4 lightView;
				uniform mat4 lightProjection;
				// The near and far planes of lightProjection
				uniform vec2 lightDepthRange;
				// 1 for an orthographic map, 0 for a perspective one
				uniform float lightIsOrthographic;
				// The light's world position with w 1, or the direction toward it with w 0
				uniform vec4 lightPositionOrDirection;
				// The shadow strength times the light's share of the brightness
				uniform float shadowWeight;

				// A map depth back to the distance along the light's axis
				float lightEyeDepth(float mapDepth)
				{
					float zNear = lightDepthRange.x;
					float zFar = lightDepthRange.y;
					if (lightIsOrthographic > 0.5)
						return zNear + mapDepth * (zFar - zNear);

					float zNdc = mapDepth * 2.0 - 1.0;
					return (2.0 * zNear * zFar) / (zFar + zNear - zNdc * (zFar - zNear));
				}

				void main()
				{
					float sceneDepth = texture(sceneDepthTexture, TexCoords).r;
					vec4 world4 = inverseViewProjection * vec4(TexCoords * 2.0 - 1.0, sceneDepth * 2.0 - 1.0, 1.0);
					vec3 world = world4.xyz / world4.w;

					// Derivatives first, while every fragment of the quad is still running
					vec3 surfaceNormal = cross(dFdx(world), dFdy(world));

					// Nothing was drawn at the far plane, so nothing there receives
					if (sceneDepth >= 1.0)
					{
						FragColor = vec4(0.0);
						return;
					}

					vec4 lightEye = lightView * vec4(world, 1.0);
					vec4 lightClip = lightProjection * lightEye;
					if (lightClip.w <= 0.0)
					{
						FragColor = vec4(0.0);
						return;
					}

					// A spot light's map covers its cone, the circle inscribed in its square frustum
					vec2 lightNdc = lightClip.xy / lightClip.w;
					bool bOutside = (lightIsOrthographic > 0.5) ? any(greaterThan(abs(lightNdc), vec2(1.0)))
																: dot(lightNdc, lightNdc) > 1.0;
					if (bOutside)
					{
						FragColor = vec4(0.0);
						return;
					}

					float receiverDepth = -lightEye.z;
					vec3 toLight = (lightPositionOrDirection.w > 0.5)
									   ? normalize(lightPositionOrDirection.xyz - world)
									   : normalize(lightPositionOrDirection.xyz);
					float cosTheta = 1.0;
					if (dot(surfaceNormal, surfaceNormal) > 1e-20)
						cosTheta = abs(dot(normalize(surfaceNormal), toLight));
					cosTheta = clamp(cosTheta, 0.1, 1.0);
					float tanTheta = sqrt(1.0 - cosTheta * cosTheta) / cosTheta;

					// A map texel's width in meters at the receiver, and the bias it needs: one texel, plus the depth
					// the receiver's slope covers across the filter's reach
					vec2 mapSize = vec2(textureSize(shadowMapTexture, 0));
					float frustumWidth = 2.0 / lightProjection[0][0];
					float texelWorld = frustumWidth * ((lightIsOrthographic > 0.5) ? 1.0 : receiverDepth) / mapSize.x;
					float bias = texelWorld * (1.0 + 1.5 * tanTheta);

					vec2 mapUv = lightNdc * 0.5 + 0.5;
					float occluded = 0.0;
					for (int y = -1; y <= 1; ++y)
					{
						for (int x = -1; x <= 1; ++x)
						{
							vec2 tapUv = mapUv + vec2(x, y) / mapSize;
							if (any(lessThan(tapUv, vec2(0.0))) || any(greaterThan(tapUv, vec2(1.0))))
								continue;

							// A texel left at the clear holds no caster. An explicit level, since this runs in
							// divergent control flow where implicit derivatives are undefined.
							float mapDepth = textureLod(shadowMapTexture, tapUv, 0.0).r;
							if (mapDepth < 1.0 && receiverDepth - bias > lightEyeDepth(mapDepth))
								occluded += 1.0;
						}
					}
					occluded /= 9.0;

					// Alpha 0 leaves the factor's alpha at 1 under the subtract
					FragColor = vec4(vec3(shadowWeight * occluded), 0.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("sceneDepthTexture", eUniformSemantic::depthTexture);
		x_shaderCode->addUniform("shadowMapTexture", eUniformSemantic::textureParam);
		x_shaderCode->addUniform("inverseViewProjection", eUniformSemantic::transformMatrix);
		x_shaderCode->addUniform("lightView", eUniformSemantic::viewMatrix);
		x_shaderCode->addUniform("lightProjection", eUniformSemantic::projectionMatrix);
		x_shaderCode->addUniform("lightDepthRange", eUniformSemantic::float2Param);
		x_shaderCode->addUniform("lightIsOrthographic", eUniformSemantic::floatParam);
		x_shaderCode->addUniform("lightPositionOrDirection", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("shadowWeight", eUniformSemantic::floatParam);
	}

	return x_shaderCode;
}

// Selection outline pass 1: writes floatConstant0 as an integer code into an R8 mask.
// Only the position attribute is declared, so any mesh whose layout starts with a vec3
// position draws through its own vertex array. The depth bias lets a mesh pass the depth
// test against its own copy of the scene depth, and is twice the wireframe shader's so it
// also passes where only the mesh's (already biased) wireframe was drawn.
IMkShaderCodeConstPtr getPSelectionMaskShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_P_SELECTION_MASK,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec3 aPos;

				uniform mat4 mvpMatrix;

				void main()
				{
					gl_Position = mvpMatrix * vec4(aPos, 1.0);
					gl_Position.z -= 0.002 * gl_Position.w;
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				// Mask code, an integer in [0, 255]
				uniform float floatConstant0;

				void main()
				{
					FragColor = vec4(floatConstant0 / 255.0, 0.0, 0.0, 1.0);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec3, eVertexSemantic::position);
		x_shaderCode->addUniform("mvpMatrix", eUniformSemantic::modelViewProjectionMatrix);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
	}

	return x_shaderCode;
}

// Selection outline pass 2: a mask code is (state * 2 + visible), state 1 = hovered,
// 2 = selected, 3 = transform gizmo bound. Each pixel outside the mask takes the highest
// code within floatConstant0 pixels, colored by its state and faded to floatConstant1
// where occluded. Pixels inside the mask are left untouched.
IMkShaderCodeConstPtr getPTSelectionOutlineShaderCode()
{
	static IMkShaderCodePtr x_shaderCode= nullptr;

	if (x_shaderCode == nullptr)
	{
		x_shaderCode= createIMkShaderCode(INTERNAL_MATERIAL_PT_SELECTION_OUTLINE,
										  // vertex shader
										  R""""(
				#version 330 core
				layout (location = 0) in vec2 aPos;
				layout (location = 1) in vec2 aTexCoords;

				out vec2 TexCoords;

				void main()
				{
					TexCoords = aTexCoords;
					gl_Position = vec4(aPos.x, aPos.y, 0.0, 1.0);
				}
				)"""",
										  // fragment shader
										  R""""(
				#version 330 core
				out vec4 FragColor;

				in vec2 TexCoords;

				uniform sampler2D maskTexture;
				// Mask size in pixels
				uniform vec2 screenSize;
				// Outline radius in pixels
				uniform float floatConstant0;
				// Alpha scale for the occluded part of an outline
				uniform float floatConstant1;
				uniform vec4 hoverColor;
				uniform vec4 selectedColor;
				uniform vec4 gizmoColor;

				int fetchCode(ivec2 p)
				{
					return int(texelFetch(maskTexture, p, 0).r * 255.0 + 0.5);
				}

				void main()
				{
					ivec2 last = ivec2(screenSize) - 1;
					ivec2 p = clamp(ivec2(TexCoords * screenSize), ivec2(0), last);
					if (fetchCode(p) != 0)
						discard;

					float radius = max(floatConstant0, 0.5);
					int r = clamp(int(ceil(radius)), 1, 8);

					int bestCode = 0;
					float bestDist = 1e6;
					for (int dy = -r; dy <= r; ++dy)
					{
						for (int dx = -r; dx <= r; ++dx)
						{
							float dist = length(vec2(dx, dy));
							if (dist > radius + 0.5)
								continue;

							int code = fetchCode(clamp(p + ivec2(dx, dy), ivec2(0), last));
							if (code > bestCode || (code == bestCode && dist < bestDist))
							{
								bestCode = code;
								bestDist = dist;
							}
						}
					}

					if (bestCode == 0)
						discard;

					int state = bestCode / 2;
					bool bVisible = (bestCode & 1) == 1;
					vec4 color = (state >= 3) ? gizmoColor : ((state == 2) ? selectedColor : hoverColor);
					float coverage = clamp(radius + 0.5 - bestDist, 0.0, 1.0);
					float alpha = color.a * coverage * (bVisible ? 1.0 : floatConstant1);

					FragColor = vec4(color.rgb, alpha);
				}
				)"""");
		x_shaderCode->addVertexAttribute("aPos", eVertexDataType::datatype_vec2, eVertexSemantic::position);
		x_shaderCode->addVertexAttribute("aTexCoords", eVertexDataType::datatype_vec2, eVertexSemantic::texCoord);
		x_shaderCode->addUniform("maskTexture", eUniformSemantic::rgbTexture);
		x_shaderCode->addUniform("screenSize", eUniformSemantic::screenSize);
		x_shaderCode->addUniform("floatConstant0", eUniformSemantic::floatConstant0);
		x_shaderCode->addUniform("floatConstant1", eUniformSemantic::floatConstant1);
		x_shaderCode->addUniform("hoverColor", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("selectedColor", eUniformSemantic::float4Param);
		x_shaderCode->addUniform("gizmoColor", eUniformSemantic::float4Param);
	}

	return x_shaderCode;
}

bool registerInternalShaders(GlShaderCache* shaderCache)
{
	std::vector<IMkShaderCodeConstPtr> internalShaders= {
		getPTTexturedFullScreenRGBQuad(),
		getPTUndistortTexturedFullScreenRGBQuad(),
		getPTConvertNV12ToRGBAQuad(),
		getPTTexturedFullScreenRGBAQuad(),
		getPTFullScreenAlphaAsGrayQuad(),
		getPTResolveDownsampleRGBQuad(),
		getPTResolveDownsampleRGBAQuad(),
		getPTBicubicUpscaleRGBShaderCode(),
		getTextShaderCode(),
		getUnpackRGBALinearDepthTextureShaderCode(),
		getPWireframeShaderCode(),
		getPSolidColorShaderCode(),
		getPCUnlitColorShaderCode(),
		getPTTexturedShaderCode(),
		getPNTTexturedShaderCode(),
		getPNTTexturedColoredShaderCode(),
		getPNTSurfaceGridShaderCode(),
		getPLinearDepthShaderCode(),
		getPTLinearDepthCutoutShaderCode(),
		getPTVisualizeGLDepthShaderCode(),
		getPTDepthColorizeShaderCode(),
		getPTLinearToHardwareDepthShaderCode(),
		getPM5544TestCardShaderCode(),
		getPConeVolumeShaderCode(),
		getPWorldGridShaderCode(),
		getPSHEnvironmentShaderCode(),
		getPTLinearizeRGBShaderCode(),
		getPTLinearToSRGBShaderCode(),
		getPTDepthMinMaxHShaderCode(),
		getPTDepthMinMaxVShaderCode(),
		getPTDepthOfFieldCoCShaderCode(),
		getPTDepthOfFieldGatherShaderCode(),
		getPTMatteDepthRefineShaderCode(),
		getPShadowCasterDepthShaderCode(),
		getPTShadowCasterCutoutShaderCode(),
		getPTShadowLookupShaderCode(),
		getPSelectionMaskShaderCode(),
		getPTSelectionOutlineShaderCode(),
	};

	bool bSuccess= true;
	for (IMkShaderCodeConstPtr code : internalShaders)
	{
		if (!shaderCache->registerMaterial(code))
		{
			MIKAN_LOG_ERROR("InternalShaders::registerInternalShaders()")
				<< "Failed to compile " << code->getProgramName();

			// Every internal shader is required, so the app cannot launch without this one
			FatalStartupError::report(eFatalStartupErrorType::internalShaderCompile, code->getProgramName(),
									  shaderCache->getLastCompileLog());
			bSuccess= false;
		}
	}

	return bSuccess;
}
}; // namespace InternalShaders
