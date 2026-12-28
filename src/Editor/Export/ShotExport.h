// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "AudioStemAnchor.h"
#include "AudioStemKind.h"
#include "AudioStreamFormat.h"
#include "MikanCoreTypes.h"
#include "MikanTypeFwd.h"
#include "SphericalHarmonics.h"

#include "glm/ext/matrix_float4x4.hpp"
#include "glm/ext/vector_float2.hpp"
#include "glm/ext/vector_float3.hpp"

#include <configuru.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

class PoseTrack;

namespace cv
{
class Mat;
}

// A model stencil of the shot's scene
struct ShotMesh
{
	std::string name;
	// The bytes the geometry route serves for the stencil's model
	std::shared_ptr<const std::vector<uint8_t>> glbBytes;
	// Mesh local to the editor's world
	glm::mat4 worldTransform= glm::mat4(1.f);
	bool bClientHoldout= true;
	// The stencil's cull mode by its project name: none, zAxis, yAxis or xAxis
	std::string cullMode= "none";
};

// The scene's lighting probe. The environment and the key light direction are in
// the probe's stage space, and the environment already carries the exposure scale.
struct ShotLighting
{
	bool bHasLighting= false;
	SHLightingEnvironment environment;
	float directionality= 0.f;
	glm::vec3 keyLightDirection= glm::vec3(0.f, 0.f, 1.f);
	glm::mat4 stageToWorld= glm::mat4(1.f);
};

// A mesh as shot.json lists it, its file in the recording's shared folder
struct ShotManifestMesh
{
	std::string name;
	// Relative to the shot folder: ../shared/meshes/<sha256>.glb
	std::string file;
	glm::mat4 worldTransform= glm::mat4(1.f);
	bool bClientHoldout= true;
	std::string cullMode= "none";
	// The byte offset of its track in tracks.bin, -1 when it did not move during the shot
	int64_t trackOffset= -1;
};

enum class eShotShapeKind : int
{
	quad,
	surface,
	box,
	model,
};

// A quad, box, model or surface shape of the shot's scene
struct ShotShape
{
	std::string name;
	eShotShapeKind kind= eShotShapeKind::quad;
	// A quad's rectangle width by height in the shape's local XY plane, centred on the origin, facing local +Z, the
	// picture's top row at local +Y
	float width= 1.f;
	float height= 1.f;
	// A box's size along its local axes, the box centred on the origin
	glm::vec3 boxSize= glm::vec3(1.f);
	bool bDoubleSided= true;
	bool bCastsShadow= false;
	// A surface's cutout threshold on the picture's alpha
	float alphaCutoff= 0.f;
	// A surface's bent mesh as it stood when the shot began, in the shape's local frame, or a model's GLB, null when it
	// had none
	std::shared_ptr<const std::vector<uint8_t>> glbBytes;
	// Relative to the shot folder, ../shared/meshes/<sha256>.glb once the mesh is written, empty without one
	std::string meshFile;
	// Shape local to the editor's world, without a quad's or a box's size
	glm::mat4 worldTransform= glm::mat4(1.f);
	// The material the shape draws with, the texture uniform it samples, and the texture movie that uniform shows,
	// all empty when the shape's graph is not the one pattern understood or its picture was not written
	std::string materialName;
	std::string samplerName;
	std::string textureName;
	// The byte offset of its track in tracks.bin, -1 when it did not move during the shot
	int64_t trackOffset= -1;
};

// A spot light of the shot's scene's stage, as it stood when the shot began
struct ShotLight
{
	std::string name;
	// Light local to the editor's world. The light shines along its local -Z.
	glm::mat4 worldTransform= glm::mat4(1.f);
	// The full angle of the cone
	float coneAngleDegrees= 30.f;
	float coneRangeMeters= 2.f;
	// A light at full output emits maxWattage * lumensPerWatt lumens
	float maxWattage= 0.f;
	float lumensPerWatt= 0.f;
	// The byte offset of its track in tracks.bin, -1 when it did not move during the shot
	int64_t trackOffset= -1;
};

// An RGB pixel grid of the shot's scene's stage, as it stood when the shot began
struct ShotPixelGrid
{
	std::string name;
	// Grid local to the editor's world. Columns run along local +X and rows along local -Y, centred on the origin, and
	// the panel faces +Z.
	glm::mat4 worldTransform= glm::mat4(1.f);
	int columns= 0;
	int rows= 0;
	// One pixel's box, Z the panel's depth, and the centre to centre spacing of neighbouring pixels
	glm::vec3 pixelSizeMM= glm::vec3(0.f);
	glm::vec2 pixelSeparationMM= glm::vec2(0.f);
	// The fixture's one emitter spec
	float maxWattage= 0.f;
	float lumensPerWatt= 0.f;
	// For each pixel in grid order, row by row from the top row and each row from the left column as the panel is seen
	// from its front, the pixel's index in the fixture's wire order
	std::vector<int> wireIndices;
	// The byte offset of its track in tracks.bin, -1 when it did not move during the shot
	int64_t trackOffset= -1;

	int getPixelCount() const { return columns * rows; }
};

enum class eShotStencilKind : int
{
	quad,
	box,
};

// A quad or box stencil of the shot's scene, as it stood when the shot began
struct ShotStencil
{
	std::string name;
	eShotStencilKind kind= eShotStencilKind::quad;
	// A quad's size in its local XY plane, centred on the origin
	float width= 1.f;
	float height= 1.f;
	// A box's size along its local axes, centred on the origin
	glm::vec3 boxSize= glm::vec3(1.f);
	bool bDoubleSided= false;
	// The stencil's cull mode by its project name: none, zAxis, yAxis or xAxis
	std::string cullMode= "none";
	// Stencil local to the editor's world, without its size
	glm::mat4 worldTransform= glm::mat4(1.f);
	// The byte offset of its track in tracks.bin, -1 when it did not move during the shot
	int64_t trackOffset= -1;
};

// The shot camera's focus and aperture from a plate frame on, until the next key
struct ShotLensKey
{
	int64_t frameIndex= 0;
	float focusDistance= 1.f;
	float apertureDiameterMM= 0.f;
};

// The shot camera's lens as it stood when the shot began, and its keys when it changed during the shot
struct ShotLens
{
	// Meters from the aperture to the plane the lens is focused on
	float focusDistance= 1.f;
	// The entrance pupil's diameter, 0 when depth of field is off
	float apertureDiameterMM= 0.f;
	// One on frame 0 and one on each frame either value changed on, empty when neither changed
	std::vector<ShotLensKey> keys;
};

// The camera the shot was recorded from, and the stage its camera track was carried out of into the world
struct ShotCamera
{
	bool bHasCamera= false;
	MikanCameraID cameraId= INVALID_MIKAN_ID;
	glm::mat4 stageToWorld= glm::mat4(1.f);
};

// A texture movie as shot.json lists it, one per texture source the shot's shapes draw
struct ShotManifestTexture
{
	// The texture source's name, which a shape's textureName names
	std::string name;
	// Relative to the shot folder: textures/<stem>.<ext>
	std::string file;
	// The picture's size. A color_alpha movie is twice as wide.
	int width= 0;
	int height= 0;
	int64_t frameCount= 0;
	// The movie holds the straight color in its left half and the alpha as grey in its right half
	bool bColorAlpha= false;
};

// An audio stem as shot.json lists it
struct ShotAudioStem
{
	std::string label;
	eAudioStemKind kind= eAudioStemKind::INVALID;
	uint32_t sampleRate= 0;
	uint16_t channelCount= 0;
	eAudioSampleKind sampleKind= eAudioSampleKind::INVALID;
	uint64_t frameCount= 0;
	// [stem frame index, plate time_us], as the recorder converted them
	std::vector<AudioStemAnchor> anchors;
};

// Everything shot.json says
struct ShotManifest
{
	std::string producer;
	std::string createdUtc;
	std::string recordingId;
	int32_t shotIndex= 0;
	std::string sceneName;
	MikanSceneID sceneId= INVALID_MIKAN_ID;
	int imageWidth= 0;
	int imageHeight= 0;
	int64_t frameCount= 0;
	double frameRate= 0.0;
	int64_t durationUs= 0;
	std::string plateFileName;
	ShotLens lens;
	ShotCamera camera;
	std::vector<ShotManifestMesh> meshes;
	std::vector<ShotStencil> stencils;
	// The records each track in tracks.bin holds, one per plate frame, 0 when no item moved and there is no file
	int64_t trackFrameCount= 0;
	bool bHasLighting= false;
	bool bHasLights= false;
	std::vector<ShotAudioStem> audioStems;
	std::vector<ShotManifestTexture> textures;
	std::vector<ShotShape> shapes;
};

// A finished shot as recording.json lists it
struct RecordingManifestShot
{
	std::string folder;
	int32_t shotIndex= 0;
	std::string sceneName;
	MikanSceneID sceneId= INVALID_MIKAN_ID;
	int64_t frameCount= 0;
	double frameRate= 0.0;
	int64_t durationUs= 0;
};

// The writers of a recording folder's members: recording.json, the shared meshes, and
// each shot's camera track, item tracks, lighting, environment map, spot lights, pixel grid images and shot.json. They
// run on the take recorder's workers, so they log through the thread safe macros and touch no editor state.
namespace ShotExport
{
inline const std::string k_formatName= "mikan-shot";
constexpr int k_version= 2;
inline const std::string k_lightingFormatName= "mikan-shot-lighting";
constexpr int k_lightingVersion= 1;
inline const std::string k_lightsFormatName= "mikan-shot-lights";
constexpr int k_lightsVersion= 1;
inline const std::string k_recordingFormatName= "mikan-recording";
constexpr int k_recordingVersion= 1;

inline const std::string k_recordingFileName= "recording.json";
inline const std::string k_sharedFolderName= "shared";
inline const std::string k_meshesFolderName= "meshes";
inline const std::string k_avatarsFolderName= "avatars";
inline const std::string k_audioFolderName= "audio";
inline const std::string k_texturesFolderName= "textures";
inline const std::string k_shotFileName= "shot.json";
inline const std::string k_cameraFileName= "camera.json";
inline const std::string k_framesFileName= "frames.json";
inline const std::string k_lightingFileName= "lighting.json";
inline const std::string k_environmentFileName= "environment.hdr";
inline const std::string k_lightsFileName= "lights.json";
inline const std::string k_lightsFolderName= "lights";
inline const std::string k_avatarTableFileName= "avatars.json";
inline const std::string k_avatarRecordsFileName= "avatars.bin";
inline const std::string k_tracksFileName= "tracks.bin";
constexpr int k_environmentWidth= 128;
constexpr int k_environmentHeight= 64;
inline const std::string k_colorAlphaLayoutName= "color_alpha";
// The shot.json member holding ShotCamera, since "camera" already names the camera track file
inline const std::string k_cameraSetupKey= "camera_setup";
// The shot.json member naming the avatar table
inline const std::string k_avatarsKey= "avatars";

// shot_01_<scene>: the 1-based shot number in two digits and the scene name made file safe
std::string makeShotFolderName(int32_t shotIndex, const std::string& sceneName);
// A file-safe ASCII token: letters, digits, '-' and '_' kept, anything else '_', and
// fallback when nothing is left
std::string sanitizeFileStem(const std::string& name, const std::string& fallback);
// Each name through sanitizeFileStem, with _2, _3 appended to a stem an earlier one took. Stems that differ only in
// case name the same file, so they count as taken.
std::vector<std::string> makeUniqueFileStems(const std::vector<std::string>& names, const std::string& fallback);
// Each name as given, with _2, _3 appended to a name an earlier one took
std::vector<std::string> makeUniqueNames(const std::vector<std::string>& names);

// A pose track whose transforms are each stage-space transform premultiplied by
// stageToWorld, with time_us and the pinhole values passed through, in time order
bool writeCameraTrack(const PoseTrack& stageTrack, const glm::mat4& stageToWorld, const std::filesystem::path& path,
					  std::string& outError);
bool writeLighting(const ShotLighting& lighting, const std::filesystem::path& path, std::string& outError);
bool writeEnvironmentMap(const ShotLighting& lighting, const std::filesystem::path& path, std::string& outError);
// The spot lights with the track of their channel bytes, and the pixel grids naming their images, from frameBytes
// holding each plate frame's bytes in frame order: three per spot light in light order, then each grid's pixels in
// grid order, three per pixel. A frame short of bytes reads zeros for the lights it lacks. Each spot light's keys are
// [frame, red, green, blue] on frame 0 and on every frame its bytes change.
configuru::Config makeLightsConfig(const std::vector<ShotLight>& lights, const std::vector<ShotPixelGrid>& grids,
								   const std::vector<std::vector<uint8_t>>& frameBytes);
// lights.json in the shot folder, and each grid's image in its lights folder
bool writeLights(const std::vector<ShotLight>& lights, const std::vector<ShotPixelGrid>& grids,
				 const std::vector<std::vector<uint8_t>>& frameBytes, const std::filesystem::path& shotFolder,
				 std::string& outError);
// Each grid's image as the shot names it, lights/<stem>.png, the stems unique within the shot ignoring case
std::vector<std::string> makePixelGridFiles(const std::vector<ShotPixelGrid>& grids);
// A grid's image as an 8-bit BGR picture: a column per pixel in grid order and a row per plate frame, read from each
// frame's bytes at firstByte. A frame short of bytes reads zeros. Empty with no frame or no pixel.
void makePixelGridImage(const ShotPixelGrid& grid, size_t firstByte,
						const std::vector<std::vector<uint8_t>>& frameBytes, cv::Mat& outBgr);
// tracks.bin from each plate frame's item transforms, frameTransforms[frame][item], in frame order. An item moved when
// its transform on any frame differs exactly from its own on frame 0. Each moved item's track is a row-major
// float32[16] per plate frame, little endian, and the tracks follow one another in item order. outOffsets holds each
// item's byte offset into the file, -1 for an item that did not move. A frame short of an item repeats that item's
// transform from the frame before, frame 0 its beginTransforms entry. With no item moved no file is written.
bool writeTracks(const std::vector<glm::mat4>& beginTransforms,
				 const std::vector<std::vector<glm::mat4>>& frameTransforms, const std::filesystem::path& path,
				 std::vector<int64_t>& outOffsets, std::string& outError);
// The lens keys from each plate frame's focus distance and aperture in frame order, the two lists of one length: one
// on frame 0 and one on each frame where either differs from the frame before. Empty when neither ever changes.
std::vector<ShotLensKey> makeLensKeys(const std::vector<float>& focusDistances,
									  const std::vector<float>& apertureDiametersMM);
// Writes the GLB to <sharedFolder>/meshes/<sha256>.glb unless that file is there, and
// hands back the file as a shot lists it
bool writeSharedMesh(const std::vector<uint8_t>& glbBytes, const std::filesystem::path& sharedFolder,
					 std::string& outShotRelativeFile, std::string& outError);

// A color_alpha movie frame from an 8-bit RGBA picture whose color is premultiplied by its alpha: a BGR picture twice
// as wide, the straight color on the left with the alpha divided out, black where the alpha is 0, and the alpha as
// grey on the right. The color stays in the picture's own encoding. Empty for any other input type.
void packColorAlphaPicture(const cv::Mat& premultipliedRgba, cv::Mat& outBgr);
// A surface's mesh as a GLB of one mesh: positions and normals as given, and UVs as given with v= 0 at the picture's
// top, which is glTF's own convention
bool makeSurfaceMeshGlb(const std::string& meshName, const std::vector<glm::vec3>& positions,
						const std::vector<glm::vec3>& normals, const std::vector<glm::vec2>& uvs,
						const std::vector<uint32_t>& indices, std::vector<uint8_t>& outGlbBytes);

configuru::Config makeShotConfig(const ShotManifest& manifest);
configuru::Config makeRecordingConfig(const std::string& recordingId, const std::string& producer,
									  const std::string& createdUtc, const std::vector<RecordingManifestShot>& shots);
// The audio member of shot.json: {"stems": [...]}
configuru::Config makeAudioConfig(const std::vector<ShotAudioStem>& stems);
// [stem frame index, plate time_us] pairs strictly increasing in both, starting at
// [0, 0]: stem frame 0 is the sample at plate zero, and an anchor that does not move
// both forward is dropped
std::vector<AudioStemAnchor> makeShotAnchors(const std::vector<AudioStemAnchor>& plateAnchors);

// Writes to a hidden sibling temporary file and renames it into place, so a reader
// never sees a partial file
bool writeFileAtomically(const std::filesystem::path& path, const void* data, size_t size, std::string& outError);
bool writeJsonFileAtomically(const std::filesystem::path& path, const configuru::Config& config, std::string& outError);
// Puts every number of a parsed file that the writer wrote from a float back as that float, so a rewrite of the file
// spells each in the digits it had and changes no member it does not set
void restoreFloatDigits(configuru::Config& inoutConfig);

// The world direction at the centre of environment map pixel (column, row): the image
// centre looks along -Z, the top row is +Y, right of centre is +X
glm::vec3 environmentPixelDirection(int column, int row);
} // namespace ShotExport
