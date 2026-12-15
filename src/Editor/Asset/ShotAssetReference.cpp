#include "ShotAssetReference.h"
#include "IMkTexture.h"
#include "MovieDecoder.h"
#include "PathUtils.h"
#include "ShotReader.h"
#include "TakeRecorderOutputComponent.h"

#include "opencv2/core.hpp"

// -- ShotAssetReference -----
void ShotAssetReference::rebuildPreview()
{
	m_previewTexture= nullptr;

	ShotReplayManifest manifest;
	std::string error;
	if (!ShotReader::readShotReplayManifest(getResolvedAssetPath(), manifest, error))
		return;

	MovieDecoder decoder;
	if (!decoder.open(manifest.platePath))
		return;

	cv::Mat frame;
	int64_t ptsUs= 0;
	if (!decoder.readNext(frame, ptsUs) || frame.empty())
		return;

	m_previewTexture= CreateMkTexture((uint16_t)frame.cols, (uint16_t)frame.rows, frame.data,
									  MK_RGB,  // texture format
									  MK_BGR); // buffer format
	m_previewTexture->setGenerateMipMap(false);
	m_previewTexture->createTexture();
}

// -- ShotAssetReferenceFactory -----
ShotAssetReferenceFactory::ShotAssetReferenceFactory()
	: TypedAssetReferenceFactory<ShotAssetReference, AssetReferenceConfig>()
{
	m_defaultPath= getDefaultRecordingsPath();
}

std::string ShotAssetReferenceFactory::getDefaultRecordingsPath()
{
	return (PathUtils::getProjectDirectory() / TakeRecorderOutputComponent::k_defaultOutputFolderName / "").string();
}
