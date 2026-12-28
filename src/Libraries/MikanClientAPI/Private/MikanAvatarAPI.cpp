// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanAvatarAPI.h"
#include "MikanAvatarRequests.h"
#include "MikanCoreCAPI.h"
#include "MikanRequestManager.h"

#include <string>

namespace
{
// Joins a name list into the '\n' separated form the core takes. False when a name holds a '\n'
// itself, which would split it in two.
bool joinNames(const Serialization::List<Serialization::String>& names, std::string& outJoined)
{
	outJoined.clear();
	for (size_t index= 0; index < names.size(); ++index)
	{
		const char* name= names[index].getUtf8Value();
		if (name == nullptr)
			name= "";
		if (std::string(name).find('\n') != std::string::npos)
			return false;

		if (index > 0)
			outJoined+= '\n';
		outJoined+= name;
	}

	return true;
}

// Ties an upload's core callback to the future of the request that started it
struct UploadCompletion
{
	MikanRequestManager* requestManager= nullptr;
	MikanRequestID requestId= INVALID_MIKAN_ID;
};

void MIKAN_CALLBACK onUploadCompleted(MikanCoreResult result, void* userdata)
{
	UploadCompletion* completion= static_cast<UploadCompletion*>(userdata);
	completion->requestManager->completeLocalRequest(completion->requestId, (MikanAPIResult)result);

	delete completion;
}
} // namespace

MikanAvatarAPI::MikanAvatarAPI(MikanRequestManager* requestManager, const IMikanAPI* ownerApi)
	: m_requestManager(requestManager)
	, m_ownerApi(ownerApi)
{
}

MikanResponseFuture MikanAvatarAPI::tryProcessRequest(MikanRequest& request)
{
	// Matched by the name each request's constructor records, as MikanRenderTargetAPI does, so a
	// client compiled without RTTI is served
	if (request.requestTypeName == "OpenAvatarDataBuffer")
	{
		return openAvatarDataBuffer(request);
	}
	else if (request.requestTypeName == "CloseAvatarDataBuffer")
	{
		return closeAvatarDataBuffer(request);
	}
	else if (request.requestTypeName == "RegisterAvatar")
	{
		return registerAvatar(request);
	}
	else if (request.requestTypeName == "UnregisterAvatar")
	{
		return unregisterAvatar(request);
	}
	else if (request.requestTypeName == "WriteAvatarPose")
	{
		return writeAvatarPose(request);
	}
	else if (request.requestTypeName == "UploadAvatarDataBuffer")
	{
		return uploadAvatarDataBuffer(request);
	}
	else if (request.requestTypeName == "UploadAvatarModel")
	{
		return uploadAvatarModel(request);
	}

	return MikanResponseFuture();
}

MikanResponseFuture MikanAvatarAPI::openAvatarDataBuffer(MikanRequest& request)
{
	auto& openRequest= static_cast<OpenAvatarDataBuffer&>(request);

	MikanContext context= m_requestManager->getContext();
	const char* recordingId= openRequest.recording_id.getUtf8Value();
	MikanAPIResult result= (MikanAPIResult)Mikan_OpenAvatarDataBuffer(
		context, recordingId != nullptr ? recordingId : "", openRequest.shot_index);

	return MikanResponseFuture(result);
}

MikanResponseFuture MikanAvatarAPI::closeAvatarDataBuffer(MikanRequest& request)
{
	(void)request;

	MikanContext context= m_requestManager->getContext();
	MikanAPIResult result= (MikanAPIResult)Mikan_CloseAvatarDataBuffer(context);

	return MikanResponseFuture(result);
}

MikanResponseFuture MikanAvatarAPI::registerAvatar(MikanRequest& request)
{
	auto& registerRequest= static_cast<RegisterAvatar&>(request);

	const size_t jointCount= registerRequest.joint_names.size();
	std::string jointNames;
	std::string morphTargetNames;
	if (registerRequest.joint_parents.size() != jointCount || registerRequest.rest_pose.size() != 7 * jointCount
		|| !joinNames(registerRequest.joint_names, jointNames)
		|| !joinNames(registerRequest.morph_target_names, morphTargetNames))
	{
		return MikanResponseFuture(MikanAPIResult::MalformedParameters);
	}

	MikanAvatarDescriptor descriptor= {};
	descriptor.avatar_id= registerRequest.avatar_id;
	descriptor.name= registerRequest.name.getUtf8Value();
	descriptor.model_sha256= registerRequest.model_sha256.getUtf8Value();
	descriptor.joint_count= (uint32_t)jointCount;
	descriptor.joint_names= jointNames.c_str();
	descriptor.joint_parents= registerRequest.joint_parents.data();
	descriptor.rest_pose= registerRequest.rest_pose.data();
	descriptor.morph_target_count= (uint32_t)registerRequest.morph_target_names.size();
	descriptor.morph_target_names= morphTargetNames.c_str();

	MikanContext context= m_requestManager->getContext();
	MikanAPIResult result= (MikanAPIResult)Mikan_RegisterAvatar(context, &descriptor);

	return MikanResponseFuture(result);
}

MikanResponseFuture MikanAvatarAPI::unregisterAvatar(MikanRequest& request)
{
	auto& unregisterRequest= static_cast<UnregisterAvatar&>(request);

	MikanContext context= m_requestManager->getContext();
	MikanAPIResult result= (MikanAPIResult)Mikan_UnregisterAvatar(context, unregisterRequest.avatar_id);

	return MikanResponseFuture(result);
}

MikanResponseFuture MikanAvatarAPI::writeAvatarPose(MikanRequest& request)
{
	auto& writeRequest= static_cast<WriteAvatarPose&>(request);

	// MikanMatrix4f is stored column major, x0..x3 being the first column, and the core takes rows
	const MikanMatrix4f& m= writeRequest.root_transform;
	const float rootTransformRowMajor[16]= {
		m.x0, m.y0, m.z0, m.w0, //
		m.x1, m.y1, m.z1, m.w1, //
		m.x2, m.y2, m.z2, m.w2, //
		m.x3, m.y3, m.z3, m.w3, //
	};

	MikanContext context= m_requestManager->getContext();
	MikanAPIResult result= (MikanAPIResult)Mikan_WriteAvatarPose(
		context, writeRequest.avatar_id, writeRequest.client_frame_index, rootTransformRowMajor,
		writeRequest.joint_poses.data(), (uint32_t)writeRequest.joint_poses.size(), writeRequest.morph_weights.data(),
		(uint32_t)writeRequest.morph_weights.size());

	return MikanResponseFuture(result);
}

MikanResponseFuture MikanAvatarAPI::uploadAvatarDataBuffer(MikanRequest& request)
{
	auto& uploadRequest= static_cast<UploadAvatarDataBuffer&>(request);

	const std::string httpBaseUrl= m_ownerApi->getHttpBaseUrl();
	if (httpBaseUrl.empty())
		return MikanResponseFuture(MikanAPIResult::NotConnected);

	// The future exists before the upload starts, since the worker can finish it at once
	MikanResponseFuture future= m_requestManager->addLocalRequest(request);

	UploadCompletion* completion= new UploadCompletion();
	completion->requestManager= m_requestManager;
	completion->requestId= request.requestId;

	const char* recordingId= uploadRequest.recording_id.getUtf8Value();

	MikanContext context= m_requestManager->getContext();
	const MikanCoreResult result= Mikan_UploadAvatarDataBuffer(
		context, httpBaseUrl.c_str(), recordingId != nullptr ? recordingId : "", onUploadCompleted, completion);
	if (result != MikanCoreResult_Success)
	{
		// The callback is never called for an upload that did not start
		delete completion;
		m_requestManager->completeLocalRequest(request.requestId, (MikanAPIResult)result);
	}

	return future;
}

MikanResponseFuture MikanAvatarAPI::uploadAvatarModel(MikanRequest& request)
{
	auto& uploadRequest= static_cast<UploadAvatarModel&>(request);
	if (uploadRequest.model_data_size < 0)
		return MikanResponseFuture(MikanAPIResult::MalformedParameters);

	const std::string httpBaseUrl= m_ownerApi->getHttpBaseUrl();
	if (httpBaseUrl.empty())
		return MikanResponseFuture(MikanAPIResult::NotConnected);

	MikanResponseFuture future= m_requestManager->addLocalRequest(request);

	UploadCompletion* completion= new UploadCompletion();
	completion->requestManager= m_requestManager;
	completion->requestId= request.requestId;

	const char* recordingId= uploadRequest.recording_id.getUtf8Value();
	const char* modelSha256= uploadRequest.model_sha256.getUtf8Value();

	MikanContext context= m_requestManager->getContext();
	const MikanCoreResult result= Mikan_UploadAvatarModel(
		context, httpBaseUrl.c_str(), recordingId != nullptr ? recordingId : "",
		modelSha256 != nullptr ? modelSha256 : "", uploadRequest.model_path.getUtf8Value(), uploadRequest.model_data,
		(uint64_t)uploadRequest.model_data_size, onUploadCompleted, completion);
	if (result != MikanCoreResult_Success)
	{
		delete completion;
		m_requestManager->completeLocalRequest(request.requestId, (MikanAPIResult)result);
	}

	return future;
}
