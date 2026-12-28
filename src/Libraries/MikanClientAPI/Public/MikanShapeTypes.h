// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPIExport.h"
#include "MikanAPITypes.h"
#include "MikanMathTypes.h"
#include "MikanPropertyTypes.h"
#include "MikanTransformTypes.h"
#include "SerializableString.h"
#include "SerializationProperty.h"

#ifdef MIKANAPI_REFLECTION_ENABLED
#include "MikanShapeTypes.rfkh.h"
#endif

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
						Serialization::ClientSystemName("QuadShapeSystem")) MikanQuadShapeSystemValues
	: public MikanSystemValues
{
	static const char* k_systemName;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanQuadShapeSystemValues_GENERATED
#endif
};

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
						Serialization::ClientSystemName("BoxShapeSystem")) MikanBoxShapeSystemValues
	: public MikanSystemValues
{
	static const char* k_systemName;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanBoxShapeSystemValues_GENERATED
#endif
};

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
						Serialization::ClientSystemName("ModelShapeSystem")) MikanModelShapeSystemValues
	: public MikanSystemValues
{
	static const char* k_systemName;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanModelShapeSystemValues_GENERATED
#endif
};

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
						Serialization::ClientSystemName("SurfaceShapeSystem")) MikanSurfaceShapeSystemValues
	: public MikanSystemValues
{
	static const char* k_systemName;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanSurfaceShapeSystemValues_GENERATED
#endif
};

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes")) MikanShapeComponentValues
	: public MikanTransformComponentValues
{
	FIELD() Serialization::String shape_graph_path;
	/// Whether the shape casts a shadow in the compositor's shadow pass. On by default for a surface, off for the
	/// other kinds.
	FIELD() bool casts_shadow= false;
	/// Whether the shape is left out of every draw: the compositor, the shadow pass and a recorded shot.
	FIELD() bool is_disabled= false;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanShapeComponentValues_GENERATED
#endif
};

struct MIKAN_API
	STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
		   Serialization::ClientComponentNames("QuadShapeComponent", "QuadShapeSystem")) MikanQuadShapeComponentValues
	: public MikanShapeComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

	FIELD() float quad_width= 0.0f;
	FIELD() float quad_height= 0.0f;
	FIELD() bool is_double_sided= false;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanQuadShapeComponentValues_GENERATED
#endif
};

struct MIKAN_API
	STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
		   Serialization::ClientComponentNames("BoxShapeComponent", "BoxShapeSystem")) MikanBoxShapeComponentValues
	: public MikanShapeComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

	FIELD() float box_x_size= 0.0f;
	FIELD() float box_y_size= 0.0f;
	FIELD() float box_z_size= 0.0f;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanBoxShapeComponentValues_GENERATED
#endif
};

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
						Serialization::ClientComponentNames("ModelShapeComponent",
															"ModelShapeSystem")) MikanModelShapeComponentValues
	: public MikanShapeComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

	FIELD() Serialization::String model_path;
	// Read-only. The server-relative path of the model's GLB, joined to the HTTP base URL, or empty
	// when no model is loaded. Its ?v= query changes whenever the served model does.
	FIELD() Serialization::String geometry_url;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanModelShapeComponentValues_GENERATED
#endif
};

/// A picture standing on the stage as a bent strip: the texture source its shape graph samples, cropped, stood
/// `height` meters tall and bent down a side profile. The profile's points are editor-side and do not cross the wire.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanShapeTypes"),
						Serialization::ClientComponentNames("SurfaceShapeComponent",
															"SurfaceShapeSystem")) MikanSurfaceShapeComponentValues
	: public MikanShapeComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

	/// The crop's top left corner in the picture's UV space, each axis in [0, 1] and below `crop_max`.
	FIELD() MikanVector2f crop_min= {0.f, 0.f};
	/// The crop's bottom right corner in the picture's UV space, each axis in [0, 1] and above `crop_min`.
	FIELD() MikanVector2f crop_max= {1.f, 1.f};
	/// The surface's height in meters. The width follows from the crop's pixel aspect.
	FIELD() float height= 1.6f;
	/// How far down the crop, in (0, 1), the profile's first bend sits.
	FIELD() float hip_v= 0.5f;
	/// How far down the crop, in (0, 1), the profile's second bend sits.
	FIELD() float knee_v= 0.75f;
	/// The picture's alpha below which a pixel is cut out, in [0, 1].
	FIELD() float alpha_cutoff= 0.5f;
	/// The texture source the surface shows in place of the one its shape graph picks, -1 for none.
	FIELD() MikanTextureSourceID texture_source_id= INVALID_MIKAN_ID;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanSurfaceShapeComponentValues_GENERATED
#endif
};

#ifdef MIKANAPI_REFLECTION_ENABLED
File_MikanShapeTypes_GENERATED
#endif
