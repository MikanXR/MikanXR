#pragma once

#include <string>

class SceneComponent;
struct ShotExportRequest;

// Collects what a shot export of the scene needs from the editor, on the main
// thread: the take its camera plays and where that take lands in the world, the
// scene's model stencils, and its lighting probe. False with a translated refusal
// when the scene cannot be exported. The output directory is named from the
// current project and time.
bool gatherShotExportRequest(const SceneComponent& scene, ShotExportRequest& outRequest, std::string& outRefusal);
