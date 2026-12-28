// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "unit_test.h"

// The AVFoundation plugin is the macOS USB camera backend, so its sources are only in
// this executable there, where the build defines MIKAN_AVF_VIDEO_AVAILABLE
#if defined(MIKAN_AVF_VIDEO_AVAILABLE)

#include "AVFDeviceInfo.h"
#include "UvcCameraControl.h"

#include <cstdint>
#include <string>

//-- constants -----
namespace
{
// Motion-JPEG as AVFoundation names it, one of the native formats delivered as NV12
const uint32_t k_nativeFormatJpeg= 0x646D6231; // 'dmb1'

// A camera's configuration: a video control interface with a camera terminal
// and a processing unit, then a video streaming interface whose descriptors
// reuse the same subtype numbers for other things
const uint8_t k_cameraConfigDescriptor[]= {
	// Configuration
	0x09, 0x02, 0x3C, 0x00, 0x02, 0x01, 0x00, 0x80, 0xFA,
	// Interface 2: video control
	0x09, 0x04, 0x02, 0x00, 0x01, 0x0E, 0x01, 0x00, 0x00,
	// Class header
	0x0D, 0x24, 0x01, 0x00, 0x01, 0x33, 0x00, 0x00, 0x6C, 0xDC, 0x02, 0x01, 0x03,
	// Input terminal 7, a composite connector, which is not the camera
	0x08, 0x24, 0x02, 0x07, 0x01, 0x04, 0x00, 0x00,
	// Input terminal 1, the camera
	0x08, 0x24, 0x02, 0x01, 0x01, 0x02, 0x00, 0x00,
	// Processing unit 3
	0x0B, 0x24, 0x05, 0x03, 0x01, 0x00, 0x00, 0x02, 0x7F, 0x14, 0x00,
	// Interface 3: video streaming
	0x09, 0x04, 0x03, 0x00, 0x00, 0x0E, 0x02, 0x00, 0x00,
	// A streaming descriptor with the processing unit's subtype number
	0x06, 0x24, 0x05, 0x09, 0x00, 0x00};

// A configuration with one audio interface and no video
const uint8_t k_audioConfigDescriptor[]= {0x09, 0x02, 0x12, 0x00, 0x01, 0x01, 0x00, 0x80, 0xFA,
										  0x09, 0x04, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00};
} // namespace

//-- private functions -----
static bool avf_video_test_mode_names()
{
	UNIT_TEST_BEGIN("mode names follow the form the editor persists")

	success&= UNIT_TEST_CHECK(AVFFormatUtils::makeVideoModeName(1280, 720, 30, 1, "NV12") == "1280x720@30fps (NV12)");
	success&=
		UNIT_TEST_CHECK(AVFFormatUtils::makeVideoModeName(640, 480, 30000, 1001, "YUY2") == "640x480@30fps (YUY2)");
	success&= UNIT_TEST_CHECK(AVFFormatUtils::makeVideoModeName(1920, 1080, 5, 1, "YUY2") == "1920x1080@5fps (YUY2)");
	success&= UNIT_TEST_CHECK(AVFFormatUtils::makeVideoModeName(320, 240, 0, 0, "") == "320x240");

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_frame_rates()
{
	UNIT_TEST_BEGIN("a frame duration becomes the small fraction the editor shows and matches")

	int numerator= 0;
	int denominator= 0;

	// A camera lists durations in ten millionths of a second
	AVFFormatUtils::makeFrameRate(333333, 10000000, numerator, denominator);
	success&= UNIT_TEST_CHECK(numerator == 30 && denominator == 1);
	AVFFormatUtils::makeFrameRate(1333333, 10000000, numerator, denominator);
	success&= UNIT_TEST_CHECK(numerator == 15 && denominator == 2);
	AVFFormatUtils::makeFrameRate(1001, 30000, numerator, denominator);
	success&= UNIT_TEST_CHECK(numerator == 30000 && denominator == 1001);
	AVFFormatUtils::makeFrameRate(1, 60, numerator, denominator);
	success&= UNIT_TEST_CHECK(numerator == 60 && denominator == 1);
	AVFFormatUtils::makeFrameRate(0, 30, numerator, denominator);
	success&= UNIT_TEST_CHECK(numerator == 0 && denominator == 0);

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_format_names()
{
	UNIT_TEST_BEGIN("packed 4:2:2 passes through and every other format is delivered as NV12")

	const uint32_t yuy2= AVFFormatUtils::getDeliveredPixelFormat(AVFFormatUtils::k_pixelFormatYUY2);
	const uint32_t nv12= AVFFormatUtils::getDeliveredPixelFormat(AVFFormatUtils::k_pixelFormatNV12VideoRange);
	const uint32_t fullRange= AVFFormatUtils::getDeliveredPixelFormat(AVFFormatUtils::k_pixelFormatNV12FullRange);
	const uint32_t jpeg= AVFFormatUtils::getDeliveredPixelFormat(k_nativeFormatJpeg);

	success&= UNIT_TEST_CHECK(yuy2 == AVFFormatUtils::k_pixelFormatYUY2);
	success&= UNIT_TEST_CHECK(nv12 == AVFFormatUtils::k_pixelFormatNV12VideoRange);
	success&= UNIT_TEST_CHECK(fullRange == AVFFormatUtils::k_pixelFormatNV12FullRange);
	success&= UNIT_TEST_CHECK(jpeg == AVFFormatUtils::k_pixelFormatNV12VideoRange);

	success&= UNIT_TEST_CHECK(std::string(AVFFormatUtils::getSupportedFormatName(yuy2)) == "YUY2");
	success&= UNIT_TEST_CHECK(std::string(AVFFormatUtils::getSupportedFormatName(nv12)) == "NV12");
	success&= UNIT_TEST_CHECK(std::string(AVFFormatUtils::getSupportedFormatName(fullRange)) == "NV12");
	success&= UNIT_TEST_CHECK(AVFFormatUtils::getSupportedFormatName(k_nativeFormatJpeg) == nullptr);

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_usb_location()
{
	UNIT_TEST_BEGIN("a USB camera's id gives its location, vendor and product")

	AVFUsbLocation location= {};
	success&= UNIT_TEST_CHECK(AVFFormatUtils::parseUsbLocation("0x1130000046d0892", location));
	success&= UNIT_TEST_CHECK(location.locationId == 0x1130000);
	success&= UNIT_TEST_CHECK(location.vendorId == 0x046D);
	success&= UNIT_TEST_CHECK(location.productId == 0x0892);

	success&= UNIT_TEST_CHECK(AVFFormatUtils::parseUsbLocation("0x14200000BDA5843", location));
	success&= UNIT_TEST_CHECK(location.locationId == 0x1420000 && location.vendorId == 0x0BDA);

	// The built-in camera's id, an id with no location, and ids that are not hex
	success&= UNIT_TEST_CHECK(!AVFFormatUtils::parseUsbLocation("1F06D5FF-4C76-410E-9770-C04C467C1317", location));
	success&= UNIT_TEST_CHECK(!AVFFormatUtils::parseUsbLocation("0x046d0892", location));
	success&= UNIT_TEST_CHECK(!AVFFormatUtils::parseUsbLocation("0x1130000046dZ892", location));
	success&= UNIT_TEST_CHECK(!AVFFormatUtils::parseUsbLocation("0x11300001130000046d0892", location));
	success&= UNIT_TEST_CHECK(!AVFFormatUtils::parseUsbLocation("", location));

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_device_paths()
{
	UNIT_TEST_BEGIN("a device path names the camera, not its port")

	success&=
		UNIT_TEST_CHECK(AVFFormatUtils::makeUsbDevicePath(0x046D, 0x0892, "6C5015DF") == "usb:046d:0892:6C5015DF");
	success&= UNIT_TEST_CHECK(AVFFormatUtils::makeUsbDevicePath(0x0001, 0x00AB, "X") == "usb:0001:00ab:X");
	success&= UNIT_TEST_CHECK(AVFFormatUtils::makeUniqueIdDevicePath("0x1130000046d0892") == "avf:0x1130000046d0892");

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_setting_controls()
{
	UNIT_TEST_BEGIN("settings map to their UVC controls")

	UvcControlUtils::UvcSettingControl control= {};

	// Exposure is a four byte time on the camera terminal, manual while the mode control reads 1
	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::Exposure, control));
	success&= UNIT_TEST_CHECK(control.value.unit == UvcControlUtils::eUvcUnit::cameraTerminal);
	success&= UNIT_TEST_CHECK(control.value.selector == 0x04 && control.value.controlLength == 4);
	success&= UNIT_TEST_CHECK(control.bHasAutomaticControl && control.automatic.selector == 0x02);
	success&= UNIT_TEST_CHECK(control.manualValue == 1);

	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::Gain, control));
	success&= UNIT_TEST_CHECK(control.value.unit == UvcControlUtils::eUvcUnit::processingUnit);
	success&= UNIT_TEST_CHECK(control.value.selector == 0x04 && !control.bHasAutomaticControl);

	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::Brightness, control));
	success&= UNIT_TEST_CHECK(control.value.bSigned);

	// Pan and tilt are two fields of one control, as are blue and red balance
	UvcControlUtils::UvcSettingControl pan= {};
	UvcControlUtils::UvcSettingControl tilt= {};
	UvcControlUtils::UvcSettingControl blue= {};
	UvcControlUtils::UvcSettingControl red= {};
	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::Pan, pan));
	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::Tilt, tilt));
	success&= UNIT_TEST_CHECK(pan.value.selector == tilt.value.selector && pan.value.controlLength == 8);
	success&= UNIT_TEST_CHECK(pan.value.fieldOffset == 0 && tilt.value.fieldOffset == 4);
	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::BlueBalance, blue));
	success&= UNIT_TEST_CHECK(UvcControlUtils::getSettingControl(eVideoSettingType::RedBalance, red));
	success&= UNIT_TEST_CHECK(blue.value.selector == red.value.selector && blue.value.controlLength == 4);
	success&= UNIT_TEST_CHECK(blue.value.fieldOffset == 0 && red.value.fieldOffset == 2);

	success&= UNIT_TEST_CHECK(!UvcControlUtils::getSettingControl(eVideoSettingType::GreenBalance, control));

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_field_packing()
{
	UNIT_TEST_BEGIN("control values pack and unpack little endian")

	using UvcControlUtils::eUvcUnit;
	using UvcControlUtils::UvcControlField;

	const UvcControlField signedWord= {eUvcUnit::processingUnit, 0x02, 2, 0, 2, true};
	const UvcControlField unsignedWord= {eUvcUnit::processingUnit, 0x04, 2, 0, 2, false};
	const UvcControlField exposure= {eUvcUnit::cameraTerminal, 0x04, 4, 0, 4, false};
	const UvcControlField tilt= {eUvcUnit::cameraTerminal, 0x0D, 8, 4, 4, true};

	uint8_t data[8]= {};
	UvcControlUtils::packField(data, signedWord, -5);
	success&= UNIT_TEST_CHECK(data[0] == 0xFB && data[1] == 0xFF);
	success&= UNIT_TEST_CHECK(UvcControlUtils::unpackField(data, signedWord) == -5);
	success&= UNIT_TEST_CHECK(UvcControlUtils::unpackField(data, unsignedWord) == 0xFFFB);

	UvcControlUtils::packField(data, exposure, 2047);
	success&= UNIT_TEST_CHECK(data[0] == 0xFF && data[1] == 0x07 && data[2] == 0x00 && data[3] == 0x00);
	success&= UNIT_TEST_CHECK(UvcControlUtils::unpackField(data, exposure) == 2047);

	// Writing one field of a shared control leaves the other as it was
	uint8_t panTilt[8]= {0x10, 0x0E, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
	UvcControlUtils::packField(panTilt, tilt, -7200);
	success&= UNIT_TEST_CHECK(panTilt[0] == 0x10 && panTilt[1] == 0x0E && panTilt[2] == 0x00 && panTilt[3] == 0x00);
	success&= UNIT_TEST_CHECK(UvcControlUtils::unpackField(panTilt, tilt) == -7200);

	UNIT_TEST_COMPLETE()
}

static bool avf_video_test_descriptor_parse()
{
	UNIT_TEST_BEGIN("the video control interface and its units are found in a configuration descriptor")

	UvcControlUtils::UvcInterfaceInfo info;
	success&= UNIT_TEST_CHECK(
		UvcControlUtils::parseVideoControlInterface(k_cameraConfigDescriptor, sizeof(k_cameraConfigDescriptor), info));
	success&= UNIT_TEST_CHECK(info.videoControlInterface == 2);
	success&= UNIT_TEST_CHECK(info.cameraTerminalId == 1);
	success&= UNIT_TEST_CHECK(info.processingUnitId == 3);

	success&= UNIT_TEST_CHECK(
		!UvcControlUtils::parseVideoControlInterface(k_audioConfigDescriptor, sizeof(k_audioConfigDescriptor), info));
	success&= UNIT_TEST_CHECK(info.videoControlInterface < 0);

	// A descriptor cut short mid-entry stops the walk without reading past the end
	success&= UNIT_TEST_CHECK(UvcControlUtils::parseVideoControlInterface(k_cameraConfigDescriptor, 40, info));
	success&= UNIT_TEST_CHECK(info.videoControlInterface == 2 && info.cameraTerminalId < 0);
	success&= UNIT_TEST_CHECK(!UvcControlUtils::parseVideoControlInterface(k_cameraConfigDescriptor, 0, info));

	UNIT_TEST_COMPLETE()
}

//-- public interface -----
bool run_avf_video_unit_tests()
{
	UNIT_TEST_MODULE_BEGIN("avf_video")
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_mode_names);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_frame_rates);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_format_names);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_usb_location);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_device_paths);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_setting_controls);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_field_packing);
	UNIT_TEST_MODULE_CALL_TEST(avf_video_test_descriptor_parse);
	UNIT_TEST_MODULE_END()
}

#else // !defined(MIKAN_AVF_VIDEO_AVAILABLE)

bool run_avf_video_unit_tests()
{
	fprintf(stdout, "[avf_video]\n");
	fprintf(stdout, "  skipped - the AVFoundation plugin is built on macOS only\n");
	return true;
}

#endif // defined(MIKAN_AVF_VIDEO_AVAILABLE)
