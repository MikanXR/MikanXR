// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ComponentFwd.h"
#include "ObjectSystemFwd.h"
#include "ProjectConfigConstants.h"
#include "ProjectOutlinerModel.h"
#include "SceneFwd.h"

#include <string>

// Object creation and deletion entry points for the project outliner. Every
// mutation here expects to run outside the ImGui frame (deferred gui events).
namespace ProjectOutlinerActions
{
// Creation. Each returns the new primary component id, or INVALID_MIKAN_ID.
int addUSBVideoSource(ProjectManagerPtr projectManager);
int addNetworkVideoSource(ProjectManagerPtr projectManager);
int addARKitVideoSource(ProjectManagerPtr projectManager);
int addFileVideoSource(ProjectManagerPtr projectManager);
int addClientTextureSource(ProjectManagerPtr projectManager);
int addSpoutTextureSource(ProjectManagerPtr projectManager);
int addCEFTextureSource(ProjectManagerPtr projectManager);
int addRemoteSharedTextureSource(ProjectManagerPtr projectManager);
int addRemoteClientTextureSource(ProjectManagerPtr projectManager);
int addMarker(ProjectManagerPtr projectManager);
int addVRTrackingVolume(ProjectManagerPtr projectManager);
int addMarkerTrackingVolume(ProjectManagerPtr projectManager);
int addTrackingMount(ProjectManagerPtr projectManager, int vrVolumeId);
int addStage(ProjectManagerPtr projectManager, int trackingVolumeId);
int addScene(ProjectManagerPtr projectManager, int stageId);
int addCamera(ProjectManagerPtr projectManager, int stageId);
int addSpotLight(ProjectManagerPtr projectManager, int stageId);
int addPixelGrid(ProjectManagerPtr projectManager, int stageId);
int addLightGroup(ProjectManagerPtr projectManager, int stageId);
int addPreset(ProjectManagerPtr projectManager, int groupId);
int addSequence(ProjectManagerPtr projectManager, int groupId);
int addAnchor(ProjectManagerPtr projectManager, int parentTransformId);
int addStencil(ProjectManagerPtr projectManager, eStencilType stencilType, int parentTransformId);
int addShape(ProjectManagerPtr projectManager, eShapeType shapeType, int parentTransformId);
int addScript(ProjectManagerPtr projectManager);
int addSpoutOutput(ProjectManagerPtr projectManager);
int addRTPOutput(ProjectManagerPtr projectManager);
int addTakeRecorderOutput(ProjectManagerPtr projectManager);

// The kind of object a component class is created under by the add function
// that takes a parent
enum class eAddParentKind : int
{
	INVALID= -1,

	stage,
	sceneActorParent,
	fixtureGroup,
	trackingVolume,
	vrTrackingVolume,

	COUNT
};

// One component class the outliner creates under a parent, the system that
// owns it, and the add function its button calls
struct ParentedAddSpec
{
	const std::string* componentClassName= nullptr;
	const std::string* systemName= nullptr;
	eAddParentKind parentKind= eAddParentKind::INVALID;
	int (*addFunction)(ProjectManagerPtr projectManager, int parentId)= nullptr;
};

// The entry for a component class, or nullptr for a class that takes no parent
const ParentedAddSpec* findParentedAddSpec(const std::string& componentClassName);

// What a parent of that kind is, for error text
std::string describeAddParentKind(eAddParentKind parentKind);

// Whether a component is a parent of that kind, the same parents the created
// object's canAttachToParent accepts
bool isAcceptedAddParent(eAddParentKind parentKind, MikanComponentConstPtr parentComponent);

// Checks a parented create without creating anything: the class takes a
// parent, the system owns the class, and the parent exists and is of the
// kind the class needs. On failure outError names what was expected.
bool checkParentedAdd(const std::string& systemName, const std::string& componentClassName,
					  MikanComponentConstPtr parentComponent, int parentId, std::string& outError);

// Creates a component class under a parent through the add function the
// outliner's button calls. Returns the new component id, or INVALID_MIKAN_ID
// with outError set. A refused request creates nothing.
int addComponentWithParent(ProjectManagerPtr projectManager, const std::string& systemName,
						   const std::string& componentClassName, int parentId, std::string& outError);

// Number of objects a cascade delete of this node would remove
int countSubtreeObjects(ProjectOutlinerNodeConstPtr node);

// Cascade delete: children before parents, every object through its typed
// system so the transaction recorder sees each destroy
bool deleteSubtree(ProjectManagerPtr projectManager, ProjectOutlinerNodeConstPtr node);

// Reparent a scene actor, preserving its world transform. Fails on a null or
// cyclic target. Callers bracket this in an undo gesture.
bool reparentSceneActor(TransformComponentPtr draggedComponent, TransformComponentPtr newParentComponent);
} // namespace ProjectOutlinerActions
