// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "MikanAPI.h"

class MikanRequestManager;

/// Answers the avatar requests inside the client: the avatar data buffer and the uploads to a
/// recording, which reach the core C API rather than the editor's request channel
class MikanAvatarAPI
{
public:
	MikanAvatarAPI()= default;
	MikanAvatarAPI(MikanRequestManager* requestManager, const IMikanAPI* ownerApi);

	MikanResponseFuture tryProcessRequest(MikanRequest& request);

protected:
	MikanResponseFuture openAvatarDataBuffer(MikanRequest& request);
	MikanResponseFuture closeAvatarDataBuffer(MikanRequest& request);
	MikanResponseFuture registerAvatar(MikanRequest& request);
	MikanResponseFuture unregisterAvatar(MikanRequest& request);
	MikanResponseFuture writeAvatarPose(MikanRequest& request);
	MikanResponseFuture uploadAvatarDataBuffer(MikanRequest& request);
	MikanResponseFuture uploadAvatarModel(MikanRequest& request);

private:
	MikanRequestManager* m_requestManager= nullptr;
	// Supplies the HTTP base URL the uploads go to
	const IMikanAPI* m_ownerApi= nullptr;
};
