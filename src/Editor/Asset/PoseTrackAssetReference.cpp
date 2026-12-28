// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "PoseTrackAssetReference.h"
#include "PathUtils.h"

// -- PoseTrackAssetReferenceFactory -----
PoseTrackAssetReferenceFactory::PoseTrackAssetReferenceFactory()
	: TypedAssetReferenceFactory<PoseTrackAssetReference, AssetReferenceConfig>()
{
	m_defaultPath= (PathUtils::getProjectDirectory() / "captures" / "").string();
}
