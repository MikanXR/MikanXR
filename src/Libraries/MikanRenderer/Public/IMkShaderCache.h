// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MkRendererExport.h"
#include "MkRendererFwd.h"

#include <memory>
#include <string>
#include <map>

#define INTERNAL_MATERIAL_PT_FULLSCREEN_RGB_TEXTURE "Internal_PT_FullscreenRGBTexture"
#define INTERNAL_MATERIAL_PT_UNDISTORT_FULLSCREEN_RGB_TEXTURE "Internal_PT_UndistortFullscreenRGBTexture"
#define INTERNAL_MATERIAL_PT_CONVERT_NV12_TO_RGBA "Internal_PT_ConvertNV12ToRGBA"
#define INTERNAL_MATERIAL_PT_FULLSCREEN_RGBA_TEXTURE "Internal_PT_FullscreenRGBATexture"
// An RGBA texture's alpha drawn as an opaque gray
#define INTERNAL_MATERIAL_PT_FULLSCREEN_ALPHA_AS_GRAY "Internal_PT_FullscreenAlphaAsGray"
// Box-filter downsample of a texture rendered above the destination resolution. The RGBA
// variant can weight color by coverage so a silhouette edge does not drag the empty
// region's color in with it.
#define INTERNAL_MATERIAL_PT_RESOLVE_DOWNSAMPLE_RGB "Internal_PT_ResolveDownsampleRGB"
#define INTERNAL_MATERIAL_PT_RESOLVE_DOWNSAMPLE_RGBA "Internal_PT_ResolveDownsampleRGBA"
// Catmull-Rom upsample of an RGB texture drawn below the destination resolution
#define INTERNAL_MATERIAL_PT_BICUBIC_UPSCALE_RGB "Internal_PT_BicubicUpscaleRGB"
#define INTERNAL_MATERIAL_TEXT "Internal_Text"
#define INTERNAL_MATERIAL_UNPACK_RGBA_DEPTH_TEXTURE "Internal_UnpackRGBADepthTexture"
#define INTERNAL_MATERIAL_P_WIREFRAME "Internal_P_Wireframe"
#define INTERNAL_MATERIAL_P_SOLID_COLOR "Internal_P_SolidColor"
#define INTERNAL_MATERIAL_PC_UNLIT_COLOR "Internal_PC_UnlitColor"
#define INTERNAL_MATERIAL_PNT_TEXTURED "Internal_PNT_Textured"
#define INTERNAL_MATERIAL_PNT_TEXTURED_LIT_COLORED "Internal_PNT_TexturedLitColored"
// A shaded measuring grid for an untextured mesh, drawn from its positions in meters so it needs
// no texture coordinates. Never used in a composite.
#define INTERNAL_MATERIAL_PNT_SURFACE_GRID "Internal_PNT_SurfaceGrid"
#define INTERNAL_MATERIAL_P_LINEAR_DEPTH "Internal_P_LinearDepth"
// Internal_P_LinearDepth for a textured mesh, discarding where the texture's alpha is under a cutoff
#define INTERNAL_MATERIAL_PT_LINEAR_DEPTH_CUTOUT "Internal_PT_LinearDepthCutout"
#define INTERNAL_MATERIAL_PT_NORMALIZE_DEPTH "Internal_PT_NormalizeDepth"
// Maps a linear depth texture to a readable color ramp for an editor preview, through a
// range window, a curve and a palette. Never used in a composite.
#define INTERNAL_MATERIAL_PT_DEPTH_COLORIZE "Internal_PT_DepthColorize"
#define INTERNAL_MATERIAL_PT_LINEAR_TO_HARDWARE_DEPTH "Internal_PT_LinearToHardwareDepth"
// The separable window min/max of a one channel image, a horizontal then a vertical pass
#define INTERNAL_MATERIAL_PT_DEPTH_MINMAX_H "Internal_PT_DepthMinMaxH"
#define INTERNAL_MATERIAL_PT_DEPTH_MINMAX_V "Internal_PT_DepthMinMaxV"
#define INTERNAL_MATERIAL_PT_MATTE_DEPTH_REFINE "Internal_PT_MatteDepthRefine"
// The two depth of field passes around the depth min/max dilation: the circle of confusion of
// a client's depth, then a disc gather of its color out to the dilated reach
#define INTERNAL_MATERIAL_PT_DEPTH_OF_FIELD_COC "Internal_PT_DepthOfFieldCoC"
#define INTERNAL_MATERIAL_PT_DEPTH_OF_FIELD_GATHER "Internal_PT_DepthOfFieldGather"
// The compositor's shape shadow pass: a caster's depth from a light, opaque or cut out under its alpha cutoff, then a
// full screen lookup of the working buffer's depth in one light's map
#define INTERNAL_MATERIAL_P_SHADOW_CASTER_DEPTH "Internal_P_ShadowCasterDepth"
#define INTERNAL_MATERIAL_PT_SHADOW_CASTER_CUTOUT "Internal_PT_ShadowCasterCutout"
#define INTERNAL_MATERIAL_PT_SHADOW_LOOKUP "Internal_PT_ShadowLookup"
#define INTERNAL_MATERIAL_PT_PM5544_TEST_CARD "Internal_PT_PM5544TestCard"
#define INTERNAL_MATERIAL_PT_TEXTURED "Internal_PT_Textured"
#define INTERNAL_MATERIAL_P_CONE_VOLUME "Internal_P_ConeVolume"
// The project viewport's reference grid, one quad whose lines come from the pixel footprint
#define INTERNAL_MATERIAL_P_WORLD_GRID "Internal_P_WorldGrid"
#define INTERNAL_MATERIAL_P_SH_ENVIRONMENT "Internal_P_SHEnvironment"
#define INTERNAL_MATERIAL_PT_LINEARIZE_RGB "Internal_PT_LinearizeRGB"
#define INTERNAL_MATERIAL_PT_LINEAR_TO_SRGB "Internal_PT_LinearToSRGB"
// The two passes of the editor's selection outline: an integer code per selected mesh written
// into an R8 mask, then a dilation of that mask drawn as an outline over the viewport
#define INTERNAL_MATERIAL_P_SELECTION_MASK "Internal_P_SelectionMask"
#define INTERNAL_MATERIAL_PT_SELECTION_OUTLINE "Internal_PT_SelectionOutline"

class IMkShaderCache
{
public:
	virtual ~IMkShaderCache() {}

	virtual bool startup()= 0;
	virtual void shutdown()= 0;

	virtual MkMaterialPtr registerMaterial(IMkShaderCodeConstPtr code)= 0;
	virtual MkMaterialConstPtr getMaterialByName(const std::string& name)= 0;

	virtual IMkShaderPtr fetchCompiledIMkShader(IMkShaderCodeConstPtr code)= 0;
	// The driver info log of the last failed compile, empty after a success
	virtual const std::string& getLastCompileLog() const= 0;
};

MIKAN_RENDERER_FUNC(IMkShaderCachePtr) createMkShaderCache(class IMkGraphicsContext* ownerContext);