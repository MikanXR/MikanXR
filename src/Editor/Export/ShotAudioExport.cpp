#include "ShotAudioExport.h"
#include "Logger.h"

#include <system_error>
#include <utility>

void ShotAudioExport::gather(const std::filesystem::path& capturePath)
{
	m_stems.clear();

	const std::filesystem::path indexPath= AudioIndex::sidecarPathForCapture(capturePath);
	std::error_code ec;
	if (!std::filesystem::is_regular_file(indexPath, ec))
		return;

	AudioIndex index;
	if (!index.loadFromFile(indexPath))
	{
		MIKAN_MT_LOG_WARNING("ShotAudioExport::gather")
			<< "The audio index " << indexPath.filename().string() << " did not load, so the shot carries no audio";
		return;
	}

	std::vector<ShotAudioStem> stems;
	std::vector<std::string> labels;
	for (const AudioStemRecord& record : index.getStems())
	{
		// The file is named in the index, and only a bare file name may reach beside the capture
		const std::filesystem::path fileName= std::filesystem::path(record.file).filename();
		const std::filesystem::path sourcePath= capturePath.parent_path() / fileName;
		if (fileName.empty() || fileName.string() != record.file || !std::filesystem::is_regular_file(sourcePath, ec))
		{
			MIKAN_MT_LOG_WARNING("ShotAudioExport::gather")
				<< "The audio stem " << record.label << " is left out of the shot: " << record.file << " is missing";
			continue;
		}

		ShotAudioStem stem;
		stem.record= record;
		stem.sourcePath= sourcePath;
		const uintmax_t stemSize= std::filesystem::file_size(sourcePath, ec);
		stem.size= ec ? 0 : (uint64_t)stemSize;
		stems.push_back(stem);
		labels.push_back(AudioIndex::sanitizeLabel(record.label));
	}

	labels= AudioIndex::makeUniqueLabels(labels);
	for (size_t stemIndex= 0; stemIndex < stems.size(); ++stemIndex)
	{
		stems[stemIndex].fileLabel= labels[stemIndex];
	}
	m_stems= std::move(stems);
}

uint64_t ShotAudioExport::getStemBytes() const
{
	uint64_t totalBytes= 0;
	for (const ShotAudioStem& stem : m_stems)
		totalBytes+= stem.size;
	return totalBytes;
}

eShotExportState ShotAudioExport::write(const std::filesystem::path& workingDir, const std::atomic<bool>& bCancel,
										const std::function<void(uint64_t)>& onBytesCopied, std::string& outError) const
{
	if (m_stems.empty())
		return eShotExportState::succeeded;

	std::error_code ec;
	std::filesystem::create_directories(workingDir / k_audioFolderName, ec);
	if (ec)
	{
		outError= "Could not create the audio folder: " + ec.message();
		return eShotExportState::failed;
	}

	for (const ShotAudioStem& stem : m_stems)
	{
		const eShotExportState result=
			ShotExporter::copyFile(stem.sourcePath, workingDir / k_audioFolderName / (stem.fileLabel + ".wav"), bCancel,
								   onBytesCopied, outError);
		if (result != eShotExportState::succeeded)
			return result;
	}

	return eShotExportState::succeeded;
}

configuru::Config ShotAudioExport::toConfig() const
{
	configuru::Config stems= configuru::Config::array();
	for (const ShotAudioStem& stem : m_stems)
	{
		configuru::Config anchors= configuru::Config::array();
		for (const AudioStemAnchor& anchor : makeShotAnchors(stem.record.anchors))
		{
			configuru::Config pair= configuru::Config::array();
			pair.push_back(static_cast<int64_t>(anchor.frameIndex));
			pair.push_back(static_cast<int64_t>(anchor.timeUs));
			anchors.push_back(pair);
		}

		configuru::Config stemConfig= configuru::Config::object();
		stemConfig["label"]= stem.fileLabel;
		stemConfig["kind"]= std::string(audioStemKindToString(stem.record.kind));
		stemConfig["file"]= k_audioFolderName + "/" + stem.fileLabel + ".wav";
		stemConfig["sample_rate"]= static_cast<int64_t>(stem.record.sampleRate);
		stemConfig["channel_count"]= static_cast<int64_t>(stem.record.channelCount);
		stemConfig["sample_format"]= std::string(audioSampleKindToString(stem.record.sampleKind));
		stemConfig["frame_count"]= static_cast<int64_t>(stem.record.frameCount);
		stemConfig["anchors"]= anchors;
		stems.push_back(stemConfig);
	}

	configuru::Config pt= configuru::Config::object();
	pt["stems"]= stems;
	return pt;
}

std::vector<AudioStemAnchor> ShotAudioExport::makeShotAnchors(const std::vector<AudioStemAnchor>& indexAnchors)
{
	std::vector<AudioStemAnchor> anchors;
	anchors.push_back(AudioStemAnchor());

	for (const AudioStemAnchor& anchor : indexAnchors)
	{
		const AudioStemAnchor& last= anchors.back();
		if (anchor.frameIndex > last.frameIndex && anchor.timeUs > last.timeUs)
		{
			anchors.push_back(anchor);
		}
	}

	return anchors;
}
