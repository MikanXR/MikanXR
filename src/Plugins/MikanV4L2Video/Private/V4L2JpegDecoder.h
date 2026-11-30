#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

/// Decodes one Motion-JPEG frame at a time into a packed RGB24 buffer it owns
class V4L2JpegDecoder
{
public:
	/// False when the frame is damaged or is not the expected size. The buffer
	/// then holds whatever rows were decoded before the fault.
	bool decode(const uint8_t* jpegData, size_t jpegByteCount, int expectedWidth, int expectedHeight);

	const uint8_t* getPixels() const { return m_pixels.data(); }
	size_t getByteCount() const { return m_pixels.size(); }

private:
	std::vector<uint8_t> m_pixels;
};
