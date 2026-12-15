#include "MovieAssetReference.h"
#include "IMkTexture.h"
#include "CaptureAssetReference.h"
#include "MovieDecoder.h"
#include "PathUtils.h"
#include "ShotAssetReference.h"
#include "TextureAssetReference.h"

#include "opencv2/opencv.hpp"

// -- MovieAssetReference -----
void MovieAssetReference::rebuildPreview()
{
	m_previewTexture= nullptr;

	MovieDecoder decoder;
	if (!decoder.open(getResolvedAssetPath()))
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

// -- MovieAssetReferenceFactory -----
MovieAssetReferenceFactory::MovieAssetReferenceFactory()
	: TypedAssetReferenceFactory<MovieAssetReference, AssetReferenceConfig>()
{
	m_defaultPath= getDefaultMoviePath();
}

std::string MovieAssetReferenceFactory::getDefaultMoviePath()
{
	return (PathUtils::getProjectDirectory() / "movies" / "").string();
}

// -- MediaAssetReferenceFactory -----
MediaAssetReferenceFactory::MediaAssetReferenceFactory()
	: TypedAssetReferenceFactory<MovieAssetReference, AssetReferenceConfig>()
{
	m_defaultPath= CaptureAssetReferenceFactory::getDefaultCapturePath();

	char const* const* capturePatterns= CaptureAssetReferenceFactory::getCaptureFilterPatterns();
	for (int i= 0; i < CaptureAssetReferenceFactory::getCaptureFilterPatternCount(); ++i)
		m_filterPatterns.push_back(capturePatterns[i]);

	char const* const* shotPatterns= ShotAssetReferenceFactory::getShotFilterPatterns();
	for (int i= 0; i < ShotAssetReferenceFactory::getShotFilterPatternCount(); ++i)
		m_filterPatterns.push_back(shotPatterns[i]);

	char const* const* moviePatterns= MovieAssetReferenceFactory::getMovieFilterPatterns();
	for (int i= 0; i < MovieAssetReferenceFactory::getMovieFilterPatternCount(); ++i)
		m_filterPatterns.push_back(moviePatterns[i]);

	char const* const* texturePatterns= TextureAssetReferenceFactory::getTextureFilterPatterns();
	for (int i= 0; i < TextureAssetReferenceFactory::getTextureFilterPatternCount(); ++i)
		m_filterPatterns.push_back(texturePatterns[i]);
}
