#pragma once

#include "AudioIndex.h"
#include "ShotExport.h"

#include <configuru.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// The audio stems recorded beside a take, copied into a shot under audio/ and
// described by the audio member of shot.json. Runs on the exporter's worker, so it
// logs through the thread safe macros.
class ShotAudioExport
{
public:
	inline static const std::string k_audioFolderName= "audio";

	// Reads the capture's audio index and keeps each stem whose file is beside the
	// capture. A listed stem whose file is missing is left out with a warning, as is
	// every stem of an index that does not load.
	void gather(const std::filesystem::path& capturePath);
	bool hasStems() const { return !m_stems.empty(); }
	// The bytes of the stem files the write copies
	uint64_t getStemBytes() const;

	// Copies each stem to audio/<label>.wav in workingDir. Returns succeeded, failed
	// with outError set, or cancelled once bCancel is seen.
	eShotExportState write(const std::filesystem::path& workingDir, const std::atomic<bool>& bCancel,
						   const std::function<void(uint64_t)>& onBytesCopied, std::string& outError) const;
	// {"stems": [...]}: each stem's label, kind, file, format, frame count and anchors
	configuru::Config toConfig() const;

	// [stem frame index, plate time_us] pairs strictly increasing in both, starting at
	// [0, 0]: stem frame 0 is the sample at plate zero, and an anchor that does not move
	// both forward is dropped
	static std::vector<AudioStemAnchor> makeShotAnchors(const std::vector<AudioStemAnchor>& indexAnchors);

private:
	struct ShotAudioStem
	{
		AudioStemRecord record;
		// The label made file safe and unique across the shot
		std::string fileLabel;
		std::filesystem::path sourcePath;
		uint64_t size= 0;
	};

	std::vector<ShotAudioStem> m_stems;
};
