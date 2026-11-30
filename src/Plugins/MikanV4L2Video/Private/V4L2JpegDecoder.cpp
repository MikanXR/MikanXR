#include "V4L2JpegDecoder.h"

#include <csetjmp>
#include <cstdio>

#include <jpeglib.h>

namespace
{
struct JpegErrorState
{
	jpeg_error_mgr errorManager; // Has to come first: libjpeg hands back a pointer to it
	jmp_buf returnPoint;
};

// libjpeg's default handler ends the process. A camera drops or truncates a
// frame now and then, and that has to cost one frame.
void onJpegError(j_common_ptr decompressor)
{
	JpegErrorState* errorState= reinterpret_cast<JpegErrorState*>(decompressor->err);

	longjmp(errorState->returnPoint, 1);
}

void onJpegMessage(j_common_ptr /*decompressor*/) {}

// Nothing with a destructor lives in this function, since a longjmp out of
// libjpeg unwinds through it without running any
bool decodeIntoBuffer(const uint8_t* jpegData, size_t jpegByteCount, int expectedWidth, int expectedHeight,
					  uint8_t* outPixels)
{
	jpeg_decompress_struct decompressor;
	JpegErrorState errorState;

	decompressor.err= jpeg_std_error(&errorState.errorManager);
	errorState.errorManager.error_exit= onJpegError;
	errorState.errorManager.output_message= onJpegMessage;

	if (setjmp(errorState.returnPoint))
	{
		jpeg_destroy_decompress(&decompressor);
		return false;
	}

	jpeg_create_decompress(&decompressor);
	jpeg_mem_src(&decompressor, jpegData, (unsigned long)jpegByteCount);

	if (jpeg_read_header(&decompressor, TRUE) != JPEG_HEADER_OK)
	{
		jpeg_destroy_decompress(&decompressor);
		return false;
	}

	decompressor.out_color_space= JCS_RGB;
	jpeg_start_decompress(&decompressor);

	if ((int)decompressor.output_width != expectedWidth || (int)decompressor.output_height != expectedHeight
		|| decompressor.output_components != 3)
	{
		jpeg_destroy_decompress(&decompressor);
		return false;
	}

	const size_t stride= (size_t)expectedWidth * 3;
	while (decompressor.output_scanline < decompressor.output_height)
	{
		JSAMPROW row= outPixels + (size_t)decompressor.output_scanline * stride;

		jpeg_read_scanlines(&decompressor, &row, 1);
	}

	jpeg_finish_decompress(&decompressor);
	jpeg_destroy_decompress(&decompressor);

	return true;
}
} // namespace

bool V4L2JpegDecoder::decode(const uint8_t* jpegData, size_t jpegByteCount, int expectedWidth, int expectedHeight)
{
	if (jpegData == nullptr || jpegByteCount == 0 || expectedWidth <= 0 || expectedHeight <= 0)
		return false;

	m_pixels.resize((size_t)expectedWidth * (size_t)expectedHeight * 3);

	return decodeIntoBuffer(jpegData, jpegByteCount, expectedWidth, expectedHeight, m_pixels.data());
}
