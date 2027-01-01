// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPIExport.h"
#include "MikanComponentTypes.h"
#include "SerializableString.h"

#ifdef MIKANAPI_REFLECTION_ENABLED
#include "MikanOutputTypes.rfkh.h"
#endif

// -- Structures -----

// What every project output shares. An output belongs to the project, not to a
// scene: the current scene's compositor feeds every enabled one.
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanOutputTypes")) MikanOutputComponentValues
	: public MikanComponentValues
{
	FIELD() bool enabled= true; ///< Whether the output takes the composited frame

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanOutputComponentValues_GENERATED
#endif // MIKANAPI_REFLECTION_ENABLED
};

struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanOutputTypes"),
						Serialization::ClientComponentNames("SpoutOutputComponent",
															"SpoutOutputSystem")) MikanSpoutOutputComponentValues
	: public MikanOutputComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

	FIELD() Serialization::String spout_output_name; ///< The name receivers find the sender by
	/// Published picture height, the width follows the video's aspect ratio. 0 keeps the video size.
	FIELD() int spout_output_height= 0;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanSpoutOutputComponentValues_GENERATED
#endif // MIKANAPI_REFLECTION_ENABLED
};

struct MIKAN_API
	STRUCT(Serialization::CodeGenModule("MikanOutputTypes"),
		   Serialization::ClientComponentNames("RTPOutputComponent", "RTPOutputSystem")) MikanRTPOutputComponentValues
	: public MikanOutputComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

	FIELD() Serialization::String rtp_output_host; ///< Where the RTP packets go. Empty sends nothing.
	FIELD() int rtp_output_port= 5004;
	FIELD() int rtp_output_height= 720; ///< Encoded picture height. 0 keeps the video size.
	FIELD() int rtp_output_bitrate_kbps= 4000;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanRTPOutputComponentValues_GENERATED
#endif // MIKANAPI_REFLECTION_ENABLED
};

/// Records the undistorted video frame under each composite and the camera's stage space pose into a take
struct MIKAN_API
	STRUCT(Serialization::CodeGenModule("MikanOutputTypes"),
		   Serialization::ClientComponentNames("TakeRecorderOutputComponent",
											   "TakeRecorderOutputSystem")) MikanTakeRecorderOutputComponentValues
	: public MikanOutputComponentValues
{
	static const char* k_componentClassName;
	static const char* k_ownerSystemName;

#ifdef MIKANAPI_REFLECTION_ENABLED
	MikanTakeRecorderOutputComponentValues_GENERATED
#endif // MIKANAPI_REFLECTION_ENABLED
};

#ifdef MIKANAPI_REFLECTION_ENABLED
File_MikanOutputTypes_GENERATED
#endif
