// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "TestAvatarExercise.h"
#include "HashUtils.h"
#include "Logger.h"
#include "MikanAPI.h"
#include "MikanAvatarRequests.h"
#include "MikanRecordingEvents.h"

#include <cmath>
#include <fstream>
#include <system_error>

namespace
{
constexpr double k_pi= 3.14159265358979323846;

// The roots go round a circle in stage space once every k_circleFrames frames. Joint 1 of each
// avatar swings about its Z axis, and the first morph weight oscillates, on shorter periods.
constexpr double k_circleRadiusMeters= 0.5;
constexpr double k_circleFrames= 600.0;
constexpr double k_swingAmplitudeRadians= 0.5;
constexpr double k_swingFrames= 120.0;
constexpr double k_morphFrames= 90.0;

struct SyntheticJoint
{
	const char* name= nullptr;
	int32_t parent= -1;
	float restTranslation[3]= {0.f, 0.f, 0.f};
};

struct SyntheticAvatar
{
	int32_t avatarId= 0;
	const char* name= nullptr;
	std::vector<SyntheticJoint> joints;
	std::vector<const char*> morphTargetNames;
	// Where the root starts on the circle, in radians
	double circlePhase= 0.0;
	// Uploaded from a file in the temp directory rather than from memory
	bool bModelFromFile= false;
};

const std::vector<SyntheticAvatar>& getSyntheticAvatars()
{
	static const std::vector<SyntheticAvatar> s_avatars= {
		{1,
		 "MikanTestChain",
		 {{"root", -1, {0.f, 0.f, 0.f}},
		  {"spine", 0, {0.f, 0.3f, 0.f}},
		  {"neck", 1, {0.f, 0.25f, 0.f}},
		  {"head", 2, {0.f, 0.15f, 0.f}}},
		 {"blink", "smile"},
		 0.0,
		 false},
		{2, "MikanTestPair", {{"base", -1, {0.f, 0.f, 0.f}}, {"tip", 0, {0.f, 0.5f, 0.f}}}, {}, k_pi, true},
	};

	return s_avatars;
}

// The model file's bytes, the same in the C++ and C# test clients
std::vector<uint8_t> makeModelPayload(const SyntheticAvatar& avatar)
{
	const std::string text= std::string("MikanXR synthetic avatar model ") + avatar.name + "\n";
	return std::vector<uint8_t>(text.begin(), text.end());
}
} // namespace

TestAvatarExercise::TestAvatarExercise()
{
	for (const SyntheticAvatar& avatar : getSyntheticAvatars())
	{
		std::vector<uint8_t> payload= makeModelPayload(avatar);
		m_modelSha256s.push_back(HashUtils::sha256Bytes(payload.data(), payload.size()));
		m_modelPayloads.push_back(std::move(payload));
	}

	m_modelFilePath= std::filesystem::temp_directory_path() / "MikanClientTestCPP_avatar_model.vrm";
}

TestAvatarExercise::~TestAvatarExercise() {}

void TestAvatarExercise::handleRecordingStarted(IMikanAPIPtr mikanAPI, const MikanRecordingStartedEvent& startedEvent)
{
	// A start without a stop leaves the earlier recording's buffers closed and not uploaded
	if (m_bIsBufferOpen)
	{
		closeBuffer(mikanAPI);
	}

	m_recordingId= startedEvent.recording_id.getUtf8Value() != nullptr ? startedEvent.recording_id.getUtf8Value() : "";
	m_recordingCameraId= INVALID_MIKAN_ID;

	MIKAN_LOG_INFO("TestAvatarExercise") << "Recording " << m_recordingId << " started";
}

void TestAvatarExercise::handleShotStarted(IMikanAPIPtr mikanAPI, const MikanRecordingShotStartedEvent& shotEvent)
{
	// A shot start without a stop leaves the earlier shot's buffer closed
	if (m_bIsBufferOpen)
	{
		closeBuffer(mikanAPI);
	}

	const std::string recordingId=
		shotEvent.recording_id.getUtf8Value() != nullptr ? shotEvent.recording_id.getUtf8Value() : "";
	if (recordingId != m_recordingId)
	{
		MIKAN_LOG_WARNING("TestAvatarExercise")
			<< "Shot of recording " << recordingId << " arrived during recording " << m_recordingId;
		m_recordingId= recordingId;
	}
	m_recordingCameraId= shotEvent.camera_id;

	MIKAN_LOG_INFO("TestAvatarExercise") << "Shot " << shotEvent.shot_index << " of recording " << m_recordingId
										 << " started (scene " << shotEvent.scene_id << ", camera "
										 << m_recordingCameraId << ", " << shotEvent.frame_rate << " fps)";

	// The client renders every camera, so every shot records its avatars
	OpenAvatarDataBuffer openRequest;
	openRequest.recording_id.setUtf8Value(m_recordingId.c_str());
	openRequest.shot_index= shotEvent.shot_index;
	const MikanAPIResult openResult= mikanAPI->sendRequest(openRequest).fetchResponse()->resultCode;
	if (openResult != MikanAPIResult::Success)
	{
		MIKAN_LOG_ERROR("TestAvatarExercise") << "OpenAvatarDataBuffer failed (" << (int)openResult << ")";
		return;
	}

	m_bIsBufferOpen= true;
	registerAvatars(mikanAPI);
}

void TestAvatarExercise::handleShotStopped(IMikanAPIPtr mikanAPI, const MikanRecordingShotStoppedEvent& shotEvent)
{
	MIKAN_LOG_INFO("TestAvatarExercise") << "Shot " << shotEvent.shot_index << " of recording " << m_recordingId
										 << " stopped";

	if (m_bIsBufferOpen)
	{
		closeBuffer(mikanAPI);
	}
}

void TestAvatarExercise::registerAvatars(IMikanAPIPtr mikanAPI)
{
	const std::vector<SyntheticAvatar>& avatars= getSyntheticAvatars();
	for (size_t avatarIndex= 0; avatarIndex < avatars.size(); ++avatarIndex)
	{
		const SyntheticAvatar& avatar= avatars[avatarIndex];

		RegisterAvatar registerRequest;
		registerRequest.avatar_id= avatar.avatarId;
		registerRequest.name.setUtf8Value(avatar.name);
		registerRequest.model_sha256.setUtf8Value(m_modelSha256s[avatarIndex].c_str());
		for (const SyntheticJoint& joint : avatar.joints)
		{
			registerRequest.joint_names.push_back(Serialization::String(joint.name));
			registerRequest.joint_parents.push_back(joint.parent);

			// Identity rotation (x, y, z, w), then the translation
			const float restPose[7]= {
				0.f, 0.f, 0.f, 1.f, joint.restTranslation[0], joint.restTranslation[1], joint.restTranslation[2]};
			for (float value : restPose)
			{
				registerRequest.rest_pose.push_back(value);
			}
		}
		for (const char* morphTargetName : avatar.morphTargetNames)
		{
			registerRequest.morph_target_names.push_back(Serialization::String(morphTargetName));
		}

		const MikanAPIResult result= mikanAPI->sendRequest(registerRequest).fetchResponse()->resultCode;
		if (result == MikanAPIResult::Success)
		{
			MIKAN_LOG_INFO("TestAvatarExercise") << "Registered avatar " << avatar.avatarId << " (" << avatar.name
												 << ", model " << m_modelSha256s[avatarIndex] << ")";
		}
		else
		{
			MIKAN_LOG_ERROR("TestAvatarExercise")
				<< "RegisterAvatar " << avatar.avatarId << " failed (" << (int)result << ")";
		}
	}
}

void TestAvatarExercise::writePoses(IMikanAPIPtr mikanAPI, MikanCameraID cameraId, int64_t clientFrameIndex)
{
	if (!m_bIsBufferOpen)
		return;

	// Only frames of the recorded camera land in the take
	if (m_recordingCameraId != INVALID_MIKAN_ID && cameraId != m_recordingCameraId)
		return;

	const double frame= (double)clientFrameIndex;
	const double swingAngle= k_swingAmplitudeRadians * std::sin(2.0 * k_pi * frame / k_swingFrames);
	const float morphWeight= (float)(0.5 + 0.5 * std::sin(2.0 * k_pi * frame / k_morphFrames));

	for (const SyntheticAvatar& avatar : getSyntheticAvatars())
	{
		const double circleAngle= 2.0 * k_pi * frame / k_circleFrames + avatar.circlePhase;

		WriteAvatarPose poseRequest;
		poseRequest.avatar_id= avatar.avatarId;
		poseRequest.client_frame_index= clientFrameIndex;

		// Identity rotation, translated along the circle on the stage floor. The translation is the
		// fourth column, w0..w2.
		poseRequest.root_transform.w0= (float)(k_circleRadiusMeters * std::cos(circleAngle));
		poseRequest.root_transform.w1= 0.f;
		poseRequest.root_transform.w2= (float)(k_circleRadiusMeters * std::sin(circleAngle));

		for (size_t jointIndex= 0; jointIndex < avatar.joints.size(); ++jointIndex)
		{
			const SyntheticJoint& joint= avatar.joints[jointIndex];

			// Joint 1 swings about its Z axis, and the others hold their rest rotation
			const double halfAngle= jointIndex == 1 ? 0.5 * swingAngle : 0.0;
			const float jointPose[7]= {0.f,
									   0.f,
									   (float)std::sin(halfAngle),
									   (float)std::cos(halfAngle),
									   joint.restTranslation[0],
									   joint.restTranslation[1],
									   joint.restTranslation[2]};
			for (float value : jointPose)
			{
				poseRequest.joint_poses.push_back(value);
			}
		}

		// The first weight oscillates and the second is its complement
		if (avatar.morphTargetNames.size() == 2)
		{
			poseRequest.morph_weights.push_back(morphWeight);
			poseRequest.morph_weights.push_back(1.f - morphWeight);
		}

		const MikanAPIResult result= mikanAPI->sendRequest(poseRequest).fetchResponse()->resultCode;
		if (result != MikanAPIResult::Success)
		{
			MIKAN_LOG_ERROR("TestAvatarExercise") << "WriteAvatarPose " << avatar.avatarId << " at client frame "
												  << clientFrameIndex << " failed (" << (int)result << ")";
		}
	}
}

void TestAvatarExercise::handleRecordingStopped(IMikanAPIPtr mikanAPI, const MikanRecordingStoppedEvent& stoppedEvent)
{
	MIKAN_LOG_INFO("TestAvatarExercise") << "Recording "
										 << (stoppedEvent.recording_id.getUtf8Value() != nullptr
												 ? stoppedEvent.recording_id.getUtf8Value()
												 : "")
										 << " stopped";

	if (m_bIsBufferOpen)
	{
		closeBuffer(mikanAPI);
	}

	if (m_recordingId.empty())
		return;

	// One request uploads every shot's buffer
	UploadAvatarDataBuffer uploadBufferRequest;
	uploadBufferRequest.recording_id.setUtf8Value(m_recordingId.c_str());
	m_pendingUploads.push_back(
		std::make_unique<PendingUpload>("avatar data buffers", mikanAPI->sendRequest(uploadBufferRequest)));

	for (int avatarIndex= 0; avatarIndex < (int)getSyntheticAvatars().size(); ++avatarIndex)
	{
		uploadModel(mikanAPI, avatarIndex);
	}
}

void TestAvatarExercise::uploadModel(IMikanAPIPtr mikanAPI, int avatarIndex)
{
	const SyntheticAvatar& avatar= getSyntheticAvatars()[avatarIndex];
	const std::vector<uint8_t>& payload= m_modelPayloads[avatarIndex];

	UploadAvatarModel uploadRequest;
	uploadRequest.recording_id.setUtf8Value(m_recordingId.c_str());
	uploadRequest.model_sha256.setUtf8Value(m_modelSha256s[avatarIndex].c_str());

	std::string label= std::string("model of ") + avatar.name;
	if (avatar.bModelFromFile)
	{
		std::ofstream modelFile(m_modelFilePath, std::ios::binary | std::ios::trunc);
		modelFile.write(reinterpret_cast<const char*>(payload.data()), (std::streamsize)payload.size());
		modelFile.close();

		const std::string modelPath= m_modelFilePath.string();
		uploadRequest.model_path.setUtf8Value(modelPath.c_str());
		label+= " from " + modelPath;
	}
	else
	{
		// The SDK copies the bytes before the request returns
		uploadRequest.model_data= payload.data();
		uploadRequest.model_data_size= (int64_t)payload.size();
		label+= " from memory";
	}

	m_pendingUploads.push_back(std::make_unique<PendingUpload>(label, mikanAPI->sendRequest(uploadRequest)));
}

void TestAvatarExercise::closeBuffer(IMikanAPIPtr mikanAPI)
{
	CloseAvatarDataBuffer closeRequest;
	const MikanAPIResult result= mikanAPI->sendRequest(closeRequest).fetchResponse()->resultCode;
	if (result != MikanAPIResult::Success)
	{
		MIKAN_LOG_ERROR("TestAvatarExercise") << "CloseAvatarDataBuffer failed (" << (int)result << ")";
	}

	m_bIsBufferOpen= false;
}

void TestAvatarExercise::handleDisconnected(IMikanAPIPtr mikanAPI)
{
	// The recording cannot be uploaded to an editor that is gone
	if (m_bIsBufferOpen)
	{
		closeBuffer(mikanAPI);
	}
}

void TestAvatarExercise::update()
{
	for (auto it= m_pendingUploads.begin(); it != m_pendingUploads.end();)
	{
		MikanResponsePtr response;
		if ((*it)->future.tryFetchResponse(response))
		{
			if (response->resultCode == MikanAPIResult::Success)
			{
				MIKAN_LOG_INFO("TestAvatarExercise") << "Uploaded " << (*it)->label;
			}
			else
			{
				MIKAN_LOG_ERROR("TestAvatarExercise")
					<< "Upload of " << (*it)->label << " failed (" << (int)response->resultCode << ")";
			}

			it= m_pendingUploads.erase(it);
		}
		else
		{
			++it;
		}
	}
}

void TestAvatarExercise::dispose(IMikanAPIPtr mikanAPI)
{
	if (m_bIsBufferOpen)
	{
		closeBuffer(mikanAPI);
	}

	// The SDK cancels the uploads still under way when it shuts down
	if (!m_pendingUploads.empty())
	{
		MIKAN_LOG_WARNING("TestAvatarExercise") << m_pendingUploads.size() << " uploads unfinished at exit";
		m_pendingUploads.clear();
	}

	std::error_code removeError;
	std::filesystem::remove(m_modelFilePath, removeError);
}
