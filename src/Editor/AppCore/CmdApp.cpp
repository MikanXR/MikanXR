// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "CmdApp.h"
#include "CrashHandler.h"
#include "DepthMeshGenerator.h"
#include "Logger.h"
#include "MkGuiTheme.h"
#include "ModelCatalog.h"
#include "ModelDownloadTask.h"
#include "ModelRepository.h"
#include "PathUtils.h"
#include "SceneLightingEstimator.h"
#include "TypeRegistry.h"
#include "Version.h"
#include "CharucoPartialBoardTests.h"
#include "HandEyeCalibrationTests.h"
#include "TrackerDelayTests.h"
#include "TrackerPoseCalibratorTests.h"
#include "ARKitDebugProtocolTests.h"
#include "AutomationProtocolTests.h"
#include "AutomationVariantTextTests.h"
#include "AvatarTrackTests.h"
#include "CameraFramePoseTests.h"
#include "CaptureArchiveTests.h"
#include "CaptureMarkerAlignmentTests.h"
#include "ShotExportTests.h"
#include "ShotMatteTests.h"
#include "ClientApiPropertySchemaTests.h"
#include "ClientFrameTimingLogTests.h"
#include "ClientTextureFrameQueueTests.h"
#include "ComponentNamingTests.h"
#include "CompositorGraphReferencesTests.h"
#include "CompositorSurfacePassTests.h"
#include "CompositorStreamRouteTests.h"
#include "DepthOfFieldTests.h"
#include "VideoTextureNodeTests.h"
#include "DepthMeshGeneratorTests.h"
#include "DepthRasterizerTests.h"
#include "DirectoryWatcherTests.h"
#include "DMXPresetPersistenceTests.h"
#include "DMXSequenceTests.h"
#include "DMXUniverseRLETests.h"
#include "FileVideoSourceTests.h"
#include "FrameCoupledAlignmentTests.h"
#include "GlbMeshWriterTests.h"
#include "HttpServerTests.h"
#include "JsonRpcServerTests.h"
#include "LegacyContentMigrationTests.h"
#include "LegacyTakeMigrationTests.h"
#include "LightEnvironmentPersistenceTests.h"
#include "LinkedPinValueTests.h"
#include "LocalizationTests.h"
#include "ProjectHierarchyMigrationTests.h"
#include "ProjectLegacyNamesTests.h"
#include "TransformDefinitionRotationTests.h"
#include "MaterialCompilerTests.h"
#include "MatteTrackTests.h"
#include "MeshCoverageTests.h"
#include "MeshTexturingTests.h"

#include "ModelRepositoryTests.h"
#include "ModelGeometryRouteTests.h"
#include "NetworkVideoSourceSystemTests.h"
#include "NodeGraphHistoryTests.h"
#include "NodeConfigValueTextTests.h"
#include "NodeGraphPropertyNameTests.h"
#include "NodeLinkDirectionTests.h"
#include "OcclusionMeshTests.h"
#include "OcclusionPromptsTests.h"
#include "OutputDefinitionTests.h"
#include "OutputFrameSizeTests.h"
#include "PixelGridLayoutTests.h"
#include "ProjectAssetCatalogTests.h"
#include "ProjectPipelineModelTests.h"
#include "PropertyNotificationGuardTests.h"
#ifdef MIKAN_REMOTE_CLIENT_ENABLED
#include "RemoteClientModuleTests.h"
#endif
#include "RemoteClientServiceTests.h"
#include "ScriptContextTests.h"
#include "ScriptEditorCommandTests.h"
#include "ScriptHttpRouteTests.h"
#include "ScriptVariablePersistenceTests.h"
#include "ServiceAdvertiserTests.h"
#include "ShapeGraphBindingsTests.h"
#include "ShapeShadowMathTests.h"
#include "SharedTextureReceiverFactoryTests.h"
#include "StencilPoseSolverTests.h"
#include "SurfaceProfileMeshTests.h"
#include "SurfaceShapeComponentTests.h"
#include "TakeRecorderTests.h"
#include "TsdfVolumeTests.h"
#include "VideoRecordingTests.h"
#include "ViewportOverlayTests.h"
#include "TrackingDelayTests.h"
#include "VRDevicePoseHoldTests.h"
#include "unit_test.h"

#include "Graphs/MaterialNodeGraph.h"
#include "DepthTrackReader.h"
#include "GlbMeshReader.h"
#include "GlbMeshWriter.h"
#include "MatteTrack.h"
#include "MovieDecoder.h"
#include "NpyWriter.h"
#include "OcclusionMatteBuilder.h"
#include "OcclusionMeshBuilder.h"
#include "Sam2Segmenter.h"
#include "ShotMatteExport.h"
#include "ShotReader.h"
#include "PoseTrack.h"
#include "Capture.h"
#include "CaptureMarkerAlignment.h"
#include "MarkerComponent.h"
#include "MaterialCompiler/GlslShaderWriter.h"
#include "MaterialCompiler/MaterialCompiler.h"

#include <opencv2/opencv.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numeric>
#include <thread>
#include <utility>
#include <vector>

namespace
{
bool run_all_editor_unit_tests()
{
	bool success= true;
	success&= run_tracker_pose_calibrator_unit_tests();
	success&= run_charuco_partial_board_unit_tests();
	success&= run_hand_eye_calibration_unit_tests();
	success&= run_tracker_delay_unit_tests();
	success&= run_arkit_debug_protocol_tests();
	success&= run_automation_protocol_tests();
	success&= run_automation_variant_text_tests();
	success&= run_avatar_track_tests();
	success&= run_camera_frame_pose_tests();
	success&= run_capture_archive_tests();
	success&= run_capture_marker_alignment_tests();
	success&= run_shot_export_tests();
	success&= run_shot_matte_tests();
	success&= run_client_api_property_schema_tests();
	success&= run_client_frame_timing_log_tests();
	success&= run_client_texture_frame_queue_tests();
	success&= run_component_naming_tests();
	success&= run_compositor_graph_references_tests();
	success&= run_compositor_surface_pass_tests();
	success&= run_compositor_stream_route_tests();
	success&= run_depth_of_field_tests();
	success&= run_video_texture_node_tests();
	success&= run_depth_mesh_generator_unit_tests();
	success&= run_depth_rasterizer_unit_tests();
	success&= run_directory_watcher_tests();
	success&= run_dmx_preset_persistence_tests();
	success&= run_dmx_sequence_tests();
	success&= run_dmx_universe_rle_tests();
	success&= run_file_video_source_tests();
	success&= run_frame_coupled_alignment_tests();
	success&= run_glb_mesh_writer_tests();
	success&= run_http_server_tests();
	success&= run_jsonrpc_server_tests();
	success&= run_legacy_content_migration_tests();
	success&= run_legacy_take_migration_tests();
	success&= run_project_hierarchy_migration_tests();
	success&= run_project_legacy_names_tests();
	success&= run_transform_definition_rotation_tests();
	success&= run_light_environment_persistence_tests();
	success&= run_linked_pin_value_tests();
	success&= run_localization_unit_tests();
	success&= run_material_compiler_tests();
	success&= run_matte_track_unit_tests();
	success&= run_mesh_coverage_unit_tests();
	success&= run_mesh_texturing_unit_tests();
	success&= run_model_geometry_route_tests();

	success&= run_model_repository_tests();
	success&= run_network_video_source_system_tests();
	success&= run_node_graph_history_tests();
	success&= run_node_config_value_text_tests();
	success&= run_node_graph_property_name_tests();
	success&= run_node_link_direction_tests();
	success&= run_occlusion_mesh_unit_tests();
	success&= run_occlusion_prompts_unit_tests();
	success&= run_output_definition_tests();
	success&= run_output_frame_size_tests();
	success&= run_pixel_grid_layout_tests();
	success&= run_project_asset_catalog_tests();
	success&= run_project_pipeline_model_tests();
	success&= run_property_notification_guard_tests();
#ifdef MIKAN_REMOTE_CLIENT_ENABLED
	success&= run_remote_client_module_tests();
#endif
	success&= run_remote_client_service_tests();
	success&= run_script_context_tests();
	success&= run_script_editor_command_tests();
	success&= run_script_http_route_tests();
	success&= run_script_variable_persistence_tests();
	success&= run_service_advertiser_tests();
	success&= run_shape_graph_bindings_tests();
	success&= run_shape_shadow_math_tests();
	success&= run_shared_texture_receiver_factory_tests();
	success&= run_stencil_pose_solver_unit_tests();
	success&= run_surface_profile_mesh_tests();
	success&= run_surface_shape_component_tests();
	success&= run_take_recorder_tests();
	success&= run_tsdf_volume_unit_tests();
	success&= run_video_recording_tests();
	success&= run_viewport_overlay_tests();
	success&= run_vr_device_pose_hold_tests();
	success&= run_tracking_delay_tests();
	// Future: add more test modules here
	return success;
}
} // namespace

int CmdApp::exec(int argc, char** argv)
{
	// Run with unbuffered stdout so test progress survives a hard crash.
	// When stdout is a pipe (e.g. CI) it is fully buffered by default, so a
	// crash mid-test would discard all buffered fprintf output and hide which
	// test was running. Unbuffered output makes the last printed line the
	// crash site.
	setvbuf(stdout, nullptr, _IONBF, 0);

	parseCommandLine(argc, argv);

	// Command output is written to stdout directly
	LoggerSettings settings= {};
	settings.min_log_level= LogSeverityLevel::debug;
	settings.enable_console= false;
	settings.log_filename= "MikanCmd.log";
	log_init(settings);

	// Crash reports go where the editor's do unless a run points them elsewhere
	CrashHandlerSettings crashSettings= {};
	crashSettings.reportDirectory=
		getCommandLineStringArg("crashReportDir", (PathUtils::getProjectsRootDirectory() / "CrashReports").string());
	crashSettings.logFilePath= settings.log_filename;
	crashSettings.appName= "MikanCmd";
	crashSettings.appVersion= MIKAN_RELEASE_VERSION_STRING;
	CrashHandler::install(crashSettings);

	// Build the reflection type registry
	// (Used by the serialization-based commands such as the unit tests).
	Serialization::TypeRegistry::build();

	// Dispatch to the requested command.
	int result= EXIT_SUCCESS;
	if (!getCommandLineStringArg("crash").empty())
	{
		result= triggerCrash();
	}
	else if (hasCommandLineFlag("runTests"))
	{
		result= runTests();
	}
	else if (hasCommandLineFlag("depthMesh"))
	{
		result= generateDepthMesh();
	}
	else if (hasCommandLineFlag("occlusionMesh"))
	{
		result= buildOcclusionMesh();
	}
	else if (hasCommandLineFlag("occlusionMatte"))
	{
		result= buildOcclusionMatte();
	}
	else if (hasCommandLineFlag("alignTake"))
	{
		result= alignTake();
	}
	else if (hasCommandLineFlag("fetchModels"))
	{
		result= fetchModels();
	}
	else if (!getCommandLineStringArg("compileMaterial").empty())
	{
		result= compileMaterial();
	}
	else if (!getCommandLineStringArg("writeUiGlyphRanges").empty())
	{
		result= writeUiGlyphRanges();
	}
	else if (hasCommandLineFlag("estimateLighting") || !getCommandLineStringArg("image").empty())
	{
		result= estimateLighting();
	}
	else
	{
		printUsage();
		result= EXIT_FAILURE;
	}

	CrashHandler::uninstall();
	log_dispose();

	return result;
}

void CmdApp::parseCommandLine(int argc, char** argv)
{
	for (int i= 1; i < argc; ++i)
	{
		std::string arg= argv[i];
		if (arg.size() > 1 && arg[0] == '-')
		{
			std::string key= arg.substr(1); // strip leading '-'
			auto eqPos= key.find('=');
			if (eqPos != std::string::npos)
				m_commandLineParams[key.substr(0, eqPos)]= key.substr(eqPos + 1);
			else
				m_commandLineFlags.insert(key);
		}
	}
}

bool CmdApp::hasCommandLineFlag(const std::string& flag) const { return m_commandLineFlags.count(flag) > 0; }

bool CmdApp::hasCommandLineArg(const std::string& key) const { return m_commandLineParams.count(key) > 0; }

std::string CmdApp::getCommandLineStringArg(const std::string& key, const std::string& defaultValue) const
{
	auto it= m_commandLineParams.find(key);
	return it != m_commandLineParams.end() ? it->second : defaultValue;
}

void CmdApp::printUsage() const
{
	fprintf(stdout,
			"MikanCmd - Mikan command-line tool\n"
			"\n"
			"Usage: MikanCmd <command>\n"
			"\n"
			"Commands:\n"
			"  -runTests [-module=<name>[,<name>]] [-listModules]\n"
			"               Run the editor unit test modules, or only the named ones. A\n"
			"               name no module carries fails the run. -listModules prints the\n"
			"               module names and runs none.\n"
			"  -estimateLighting -image=<path> [-fov=<degrees>] [-models=<dir>]\n"
			"               [-mogeModels=<dir>] [-cpu] [-dump=<dir>]\n"
			"               Estimate scene lighting from a single frame and print the\n"
			"               recovered spherical harmonic environment.\n"
			"  -depthMesh -image=<path> -fov=<degrees> [-obj=<path>] [-mogeModels=<dir>]\n"
			"               [-stride=<n>] [-maxDepth=<metres>] [-cpu]\n"
			"               Generate a camera-space depth proxy mesh from a single frame\n"
			"               and write it as an OBJ.\n"
			"  -alignTake -take=<path to take.trackcamera> [-markerId=<n>] [-markerMM=<side>]\n"
			"               [-dictionary=<4|5|6|7>]\n"
			"               Solve a take's world-to-stage offset from its marker shot and snap it\n"
			"               onto the table height its depth measures, printing both offsets\n"
			"               column-major and the marker centre in the take's ARKit world.\n"
			"  -occlusionMesh -take=<path to take.trackcamera> [-glb=<path>]\n"
			"               [-voxel=<metres>] [-stride=<n>]\n"
			"               [-pathRadius=<metres>] [-noTexture] [-textureViews=<n>]\n"
			"               [-bounds=<lo.x,lo.y,lo.z,hi.x,hi.y,hi.z>] [-coverage=<dir>]\n"
			"               [-gradientCull=<relative jump, 0 for off>] [-cullSymmetric] [-cullRadius=<pixels>]\n"
			"               Fuse a trackcamera capture's LiDAR depth tracks into an occlusion\n"
			"               mesh in the take's ARKit world space at its recorded poses, trimmed\n"
			"               to the camera path and textured from the video, and write it as a\n"
			"               glTF binary with its atlas.\n"
			"               -bounds fuses inside that box instead of the computed bounds, and\n"
			"               -coverage writes the per-vertex coverage measures as .npy files.\n"
			"  -occlusionMatte -take=<path to take.trackcamera> -glb=<mesh.glb> [-glb2=<mesh.glb>]\n"
			"               [-poses=<track.pose.json>] [-model=sam2_small|sam2_tiny] [-sam2Models=<dir>]\n"
			"               [-band=<pixels>] [-scale=<1|2>] [-step=<n>] [-first=<n>] [-last=<n>] [-noCrop] "
			"[-span=<pixels>] [-minCoverage=<share>] [-out=<path.matte.json>] "
			"[-dump=<dir>] [-cpu]\n"
			"               Build a take's occlusion matte: per frame the meshes (in the take's\n"
			"               ARKit world, as -occlusionMesh writes them) are rendered to depth at the\n"
			"               recorded pose, SAM2 is prompted along each occluding contour, and the\n"
			"               labels are written as the sidecar beside the take. -dump writes each\n"
			"               segmented frame's labels, depth and prompts into the folder.\n"
			"  -occlusionMatte -take=<shot folder or its shot.json> [the options above but -glb, -glb2, -poses]\n"
			"               Build a take recorder shot's occlusion matte from its plate, its camera\n"
			"               track and the meshes that held still: the sidecar beside the plate, one\n"
			"               label image per plate frame in its matte folder, and the matte member of\n"
			"               shot.json. A mesh that moved during the shot is left out.\n"
			"  -fetchModels [-model=<name>]\n"
			"               Download the ML capture models into the per-user model\n"
			"               directory. Without -model every model is fetched. Passing\n"
			"               the flag accepts the model licenses, which the editor's own\n"
			"               download prompt presents instead. Models: %s\n"
			"  -writeUiGlyphRanges=<path>\n"
			"               Write the codepoint ranges the UI font stack is baked with, the\n"
			"               content of resources/font/ui_glyph_ranges.txt in the source tree.\n"
			"  -compileMaterial=<graph>\n"
			"               Compile a material graph (.matgraph) and write its .vert, .frag\n"
			"               and .compmat or .shapemat beside the graph file.\n"
			"  -crash=<kind> [-crashReportDir=<dir>]\n"
			"               Crash on purpose to exercise the crash reporter. Kinds: %s\n",
			ModelCatalog::getEntryNameList().c_str(), CrashHandler::getTestCrashKinds());
}

int CmdApp::triggerCrash() const
{
	const std::string kind= getCommandLineStringArg("crash");

	fprintf(stdout, "Triggering a '%s' crash\n", kind.c_str());
	if (!CrashHandler::triggerTestCrash(kind))
	{
		fprintf(stderr, "Unknown crash kind '%s'. Kinds: %s\n", kind.c_str(), CrashHandler::getTestCrashKinds());
		return EXIT_FAILURE;
	}

	return EXIT_SUCCESS;
}

/// Human readable byte count for console progress. Decimal GB, matching how
/// the download sizes are quoted everywhere else in this feature.
static std::string formatGigabytes(uint64_t bytes)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.2f GB", (double)bytes / 1.0e9);

	return std::string(buffer);
}

/// Reports any model a command needs but cannot find, and says how to get it.
/// The editor asks and downloads; a console run is told what to type.
static bool ensureModelsInstalled(const std::vector<std::pair<eModelId, std::string>>& models)
{
	bool bAllInstalled= true;

	for (const std::pair<eModelId, std::string>& entry : models)
	{
		if (ModelRepository::isModelInstalled(entry.first, entry.second))
			continue;

		const ModelCatalogEntry* catalogEntry= ModelCatalog::findEntry(entry.first);
		fprintf(stdout, "error: the %s model is not installed (looked in %s)\n", catalogEntry->name.c_str(),
				ModelRepository::resolveDirectory(entry.first, entry.second).string().c_str());
		bAllInstalled= false;
	}

	if (!bAllInstalled)
		fprintf(stdout, "Run 'MikanCmd -fetchModels' to download the models.\n");

	return bAllInstalled;
}

int CmdApp::fetchModels() const
{
	const std::string modelName= getCommandLineStringArg("model");

	std::vector<eModelId> requested;
	if (modelName.empty())
	{
		for (const ModelCatalogEntry& entry : ModelCatalog::getEntries())
			requested.push_back(entry.id);
	}
	else
	{
		const ModelCatalogEntry* entry= ModelCatalog::findEntryByName(modelName);
		if (entry == nullptr)
		{
			fprintf(stdout, "error: unknown model '%s'. Known models: %s\n", modelName.c_str(),
					ModelCatalog::getEntryNameList().c_str());
			return EXIT_FAILURE;
		}
		requested.push_back(entry->id);
	}

	std::vector<eModelId> toInstall;
	for (const eModelId id : requested)
	{
		const ModelCatalogEntry* entry= ModelCatalog::findEntry(id);
		if (ModelRepository::isModelInstalled(id))
		{
			fprintf(stdout, "%-9s already installed at %s\n", entry->name.c_str(),
					ModelRepository::findInstalledDirectory(id).string().c_str());
			continue;
		}

		fprintf(stdout, "%-9s %s, %s license -> %s\n", entry->name.c_str(),
				formatGigabytes(entry->approxDownloadBytes).c_str(), entry->licenseName.c_str(),
				ModelRepository::getDownloadDirectory(id).string().c_str());
		toInstall.push_back(id);
	}

	if (toInstall.empty())
	{
		fprintf(stdout, "nothing to do\n");
		return EXIT_SUCCESS;
	}

	// The editor presents these licenses in a prompt before it downloads
	// anything. There is no prompt here, so say plainly what the flag means.
	fprintf(stdout, "\nRunning -fetchModels accepts the licenses above. Their terms are saved beside the models.\n\n");

	ModelDownloadTask task;
	task.start(toInstall);

	std::string lastLine;
	for (;;)
	{
		const ModelDownloadTask::Status status= task.getStatus();

		if (!status.currentFile.empty())
		{
			const std::string line= status.currentFile + "  " + formatGigabytes(status.currentFileReceivedBytes) + " / "
									+ formatGigabytes(status.currentFileTotalBytes);
			if (line != lastLine)
			{
				fprintf(stdout, "  %s\n", line.c_str());
				lastLine= line;
			}
		}

		if (status.bFinished)
		{
			if (status.bSucceeded)
			{
				fprintf(stdout, "\ninstalled %s\n", formatGigabytes(status.overallReceivedBytes).c_str());
				return EXIT_SUCCESS;
			}

			if (status.bCancelled)
				fprintf(stdout, "\ncancelled\n");
			else
				fprintf(stdout, "\nerror: %s\n", status.errorDetail.c_str());

			return EXIT_FAILURE;
		}

		std::this_thread::sleep_for(std::chrono::milliseconds(500));
	}
}

int CmdApp::writeUiGlyphRanges() const
{
	const std::filesystem::path outputPath= std::filesystem::absolute(getCommandLineStringArg("writeUiGlyphRanges"));

	// Binary so the file carries the same bytes on every platform
	std::ofstream outputFile(outputPath, std::ios::binary | std::ios::trunc);
	if (!outputFile.is_open())
	{
		fprintf(stdout, "error: cannot write '%s'\n", outputPath.string().c_str());
		return EXIT_FAILURE;
	}

	outputFile << MkGuiTheme::formatUiGlyphRanges();
	fprintf(stdout, "wrote %s\n", outputPath.string().c_str());

	return EXIT_SUCCESS;
}

int CmdApp::compileMaterial() const
{
	// Config loading resolves relative paths against the project and resource roots, so
	// hand the loader an absolute path
	const std::filesystem::path graphPath= std::filesystem::absolute(getCommandLineStringArg("compileMaterial"));

	NodeGraphFactory::registerFactory<MaterialNodeGraphFactory>();

	auto materialGraph= std::dynamic_pointer_cast<MaterialNodeGraph>(
		NodeGraphFactory::loadNodeGraph(nullptr, graphPath, MaterialNodeGraph::k_graphClassName));
	if (!materialGraph)
	{
		fprintf(stdout, "error: '%s' is not a loadable material graph\n", graphPath.string().c_str());
		return EXIT_FAILURE;
	}

	GlslShaderWriter writer;
	MaterialCompileResult result= materialGraph->compile(writer);
	for (const NodeEvaluationError& error : result.errors)
	{
		fprintf(stdout, "error: node %d: %s\n", error.errorNodeId, error.errorMessage.c_str());
	}
	if (result.hasErrors())
	{
		return EXIT_FAILURE;
	}

	std::string writeError;
	if (!MaterialCompiler::writeOutputs(result, graphPath, writeError))
	{
		fprintf(stdout, "error: %s\n", writeError.c_str());
		return EXIT_FAILURE;
	}

	fprintf(stdout, "wrote %s\n", MaterialCompiler::getVertexShaderPathForGraph(graphPath).string().c_str());
	fprintf(stdout, "wrote %s\n", MaterialCompiler::getFragmentShaderPathForGraph(graphPath).string().c_str());
	fprintf(stdout, "wrote %s\n",
			MaterialCompiler::getMaterialPathForGraph(graphPath, materialGraph->getDomain()).string().c_str());

	return EXIT_SUCCESS;
}

int CmdApp::estimateLighting() const
{
	const std::string imagePath= getCommandLineStringArg("image");
	// An explicit -models wins; otherwise the repository finds an installed
	// copy in the working directory or the per-user location.
	const std::string modelDirectory=
		ModelRepository::resolveDirectory(eModelId::marigold, getCommandLineStringArg("models")).string();
	const std::string dumpDirectory= getCommandLineStringArg("dump");

	if (imagePath.empty())
	{
		fprintf(stdout, "error: -image=<path> is required\n");
		return EXIT_FAILURE;
	}

	cv::Mat bgrImage= cv::imread(imagePath, cv::IMREAD_COLOR);
	if (bgrImage.empty())
	{
		fprintf(stdout, "error: could not read image '%s'\n", imagePath.c_str());
		return EXIT_FAILURE;
	}
	fprintf(stdout, "image  : %s (%dx%d)\n", imagePath.c_str(), bgrImage.cols, bgrImage.rows);

	if (!ensureModelsInstalled({{eModelId::marigold, getCommandLineStringArg("models")},
								{eModelId::moge2, getCommandLineStringArg("mogeModels")}}))
	{
		return EXIT_FAILURE;
	}

	SceneLightingEstimator::Config config;
	config.modelDirectory= modelDirectory;
	config.mogeModelDirectory=
		ModelRepository::resolveDirectory(eModelId::moge2, getCommandLineStringArg("mogeModels")).string();
	config.preferGpu= !hasCommandLineFlag("cpu");

	// The denoise loop starts from random latents, so the seed changes the
	// result. Exposed so the run-to-run spread can be measured rather than
	// guessed at.
	const std::string seedArg= getCommandLineStringArg("seed");
	if (!seedArg.empty())
		config.seed= (unsigned int)strtoul(seedArg.c_str(), nullptr, 10);

	SceneLightingEstimator estimator;
	if (!estimator.startup(config))
	{
		fprintf(stdout, "error: failed to initialize the estimator (see MikanCmd.log)\n");
		return EXIT_FAILURE;
	}

	// No tracked camera here, so the camera-space result is reported as-is.
	// The FOV only affects MoGe-2's metric depth recovery, not the normals the
	// fit consumes, so a nominal default is fine for standalone images.
	const float fovXDegrees= (float)atof(getCommandLineStringArg("fov", "60").c_str());

	SceneLightingEstimator::Result result;
	if (!estimator.estimate(bgrImage, glm::mat3(1.f), fovXDegrees, result))
	{
		fprintf(stdout, "error: estimation failed (see MikanCmd.log)\n");
		return EXIT_FAILURE;
	}

	// The models are loaded during the estimate, so the provider is known after it
	fprintf(stdout, "backend: %s\n", estimator.getActiveExecutionProvider());
	fprintf(stdout, "samples: %d used, %d rejected\n", result.sampleCount, result.rejectedPixelCount);
	fprintf(stdout, "l1/l0  : %.4f%s\n", result.directionality,
			result.directionality < 0.25f ? "  (near-ambient: key direction not meaningful)" : "");
	fprintf(stdout, "key dir: %.4f %.4f %.4f\n", result.keyLightDirection.x, result.keyLightDirection.y,
			result.keyLightDirection.z);
	fprintf(stdout, "negative solid angle: %.1f%%  (expected non-zero for directional scenes)\n",
			result.negativeSolidAngleFraction * 100.f);

	const glm::vec3 ambient= result.environment.coefficients[0] * 0.282095f * 3.14159265f;
	fprintf(stdout, "ambient: %.4f %.4f %.4f\n", ambient.r, ambient.g, ambient.b);

	fprintf(stdout, "sh coefficients (camera space, r g b):\n");
	for (int i= 0; i < k_shCoefficientCount; ++i)
	{
		const glm::vec3& c= result.cameraSpaceEnvironment.coefficients[i];
		fprintf(stdout, "  [%d] %+.6f %+.6f %+.6f\n", i, c.r, c.g, c.b);
	}

	if (!dumpDirectory.empty())
	{
		std::filesystem::create_directories(dumpDirectory);
		const std::filesystem::path root(dumpDirectory);

		// Written as 32-bit float TIFF so the linear values survive round trip;
		// an 8-bit PNG would quantize away exactly what the fit consumes.
		struct DumpTarget
		{
			const cv::Mat* image;
			const char* name;
		};
		const DumpTarget targets[]= {{&result.modelOutputs.albedo, "albedo.tiff"},
									 {&result.modelOutputs.shading, "shading.tiff"},
									 {&result.modelOutputs.residual, "residual.tiff"},
									 {&result.modelOutputs.normals, "normals.tiff"}};
		for (const DumpTarget& target : targets)
		{
			const std::string path= (root / target.name).string();
			if (!cv::imwrite(path, *target.image))
				fprintf(stdout, "warning: failed to write %s\n", path.c_str());
		}

		// Display-encoded reconstructions: what the recovered environment says
		// the scene's lighting is, next to the shading it was fit against. The
		// difference is dominated by cast shadows, which a probe cannot carry.
		struct ReconstructionTarget
		{
			SceneLightingEstimator::eReconstructionView view;
			const char* name;
		};
		const ReconstructionTarget reconstructions[]= {
			{SceneLightingEstimator::eReconstructionView::lighting, "reconstruction_lighting.png"},
			{SceneLightingEstimator::eReconstructionView::relit, "reconstruction_relit.png"},
			{SceneLightingEstimator::eReconstructionView::modelShading, "reconstruction_target_shading.png"}};
		for (const ReconstructionTarget& target : reconstructions)
		{
			const cv::Mat image= SceneLightingEstimator::renderReconstructionImage(result, target.view);
			const std::string path= (root / target.name).string();
			if (image.empty() || !cv::imwrite(path, image))
				fprintf(stdout, "warning: failed to write %s\n", path.c_str());
		}

		fprintf(stdout, "dumped model outputs to %s\n", dumpDirectory.c_str());
	}

	return EXIT_SUCCESS;
}

int CmdApp::generateDepthMesh() const
{
	const std::string imagePath= getCommandLineStringArg("image");
	const std::string fovArg= getCommandLineStringArg("fov");

	if (imagePath.empty() || fovArg.empty())
	{
		fprintf(stdout, "error: -image=<path> and -fov=<degrees> are required\n");
		return EXIT_FAILURE;
	}

	cv::Mat bgrImage= cv::imread(imagePath, cv::IMREAD_COLOR);
	if (bgrImage.empty())
	{
		fprintf(stdout, "error: could not read image '%s'\n", imagePath.c_str());
		return EXIT_FAILURE;
	}
	fprintf(stdout, "image  : %s (%dx%d)\n", imagePath.c_str(), bgrImage.cols, bgrImage.rows);

	MoGeInference::Config config;
	if (!ensureModelsInstalled({{eModelId::moge2, getCommandLineStringArg("mogeModels")}}))
		return EXIT_FAILURE;

	config.modelDirectory=
		ModelRepository::resolveDirectory(eModelId::moge2, getCommandLineStringArg("mogeModels")).string();
	config.preferGpu= !hasCommandLineFlag("cpu");

	MoGeInference inference;
	if (!inference.startup(config))
	{
		fprintf(stdout, "error: failed to load the MoGe-2 model (see MikanCmd.log)\n");
		return EXIT_FAILURE;
	}
	fprintf(stdout, "backend: %s\n", inference.getActiveExecutionProvider());

	const float fovXDegrees= (float)atof(fovArg.c_str());
	MoGeInference::Result geometry;
	if (!inference.run(bgrImage, fovXDegrees, geometry))
	{
		fprintf(stdout, "error: inference failed (see MikanCmd.log)\n");
		return EXIT_FAILURE;
	}

	DepthMeshGenerator::Config meshConfig;
	meshConfig.vertexStride= atoi(getCommandLineStringArg("stride", "4").c_str());
	const std::string maxDepthArg= getCommandLineStringArg("maxDepth");
	if (!maxDepthArg.empty())
		meshConfig.maxDepth= (float)atof(maxDepthArg.c_str());

	DepthMeshGenerator::Mesh mesh;
	DepthMeshGenerator::Stats stats;
	if (!DepthMeshGenerator::generateMesh(geometry, meshConfig, mesh, stats))
	{
		fprintf(stdout, "error: mesh generation produced no triangles (see MikanCmd.log)\n");
		return EXIT_FAILURE;
	}

	fprintf(stdout, "mesh   : %zu vertices, %zu triangles (%d cells cut at depth discontinuities)\n",
			mesh.vertices.size(), mesh.getTriangleCount(), stats.culledDiscontinuityEdges);
	fprintf(stdout, "depth  : %.2f - %.2f m\n", stats.nearDepth, stats.farDepth);

	const std::string objPath= getCommandLineStringArg("obj", "depth_mesh.obj");

	// The source frame doubles as the proxy's projected texture.
	const std::filesystem::path texturePath= std::filesystem::path(objPath).replace_extension(".png");
	std::string textureFileName;
	if (cv::imwrite(texturePath.string(), bgrImage))
		textureFileName= texturePath.filename().string();
	else
		fprintf(stdout, "warning: failed to write '%s'; mesh will be untextured\n", texturePath.string().c_str());

	if (!DepthMeshGenerator::saveObj(mesh, objPath, "DepthProxyMesh", textureFileName))
	{
		fprintf(stdout, "error: failed to write '%s'\n", objPath.c_str());
		return EXIT_FAILURE;
	}
	fprintf(stdout, "wrote  : %s\n", objPath.c_str());

	return EXIT_SUCCESS;
}

namespace CmdAppOcclusionMesh
{
// Prints the build phases as they change and a frame count during integration
class ConsoleObserver : public IOcclusionMeshBuildObserver
{
public:
	virtual bool isCancelRequested() const override { return false; }
	virtual void onProgress(eOcclusionMeshBuildPhase phase, int done, int total) override
	{
		if (phase != m_lastPhase)
		{
			m_lastPhase= phase;
			switch (phase)
			{
			case eOcclusionMeshBuildPhase::computingBounds:
				fprintf(stdout, "bounds : computing from the confident depth cloud\n");
				break;
			case eOcclusionMeshBuildPhase::integrating:
				fprintf(stdout, "fuse   : %d keyframes\n", total);
				break;
			case eOcclusionMeshBuildPhase::extracting:
				fprintf(stdout, "extract: marching cubes\n");
				break;
			case eOcclusionMeshBuildPhase::cleaning:
				fprintf(stdout, "clean  : islands and normals\n");
				break;
			case eOcclusionMeshBuildPhase::coverage:
				fprintf(stdout, "cover  : %d keyframes\n", total);
				break;
			case eOcclusionMeshBuildPhase::texturing:
				fprintf(stdout, "texture: %d video frames\n", total);
				break;
			default:
				break;
			}
		}
		if (phase == eOcclusionMeshBuildPhase::integrating && total > 0 && done % 50 == 0)
		{
			fprintf(stdout, "         frame %d of %d\n", done, total);
			fflush(stdout);
		}
	}

private:
	eOcclusionMeshBuildPhase m_lastPhase= eOcclusionMeshBuildPhase::idle;
};
} // namespace CmdAppOcclusionMesh

namespace CmdAppAlignTake
{
void printOffset(const char* label, const glm::mat4& worldToStage)
{
	const glm::vec3 markerCentre(glm::inverse(worldToStage)[3]);
	fprintf(stdout, "%s marker %.5f %.5f %.5f offset", label, markerCentre.x, markerCentre.y, markerCentre.z);
	for (int column= 0; column < 4; ++column)
		for (int row= 0; row < 4; ++row)
			fprintf(stdout, " %.7f", worldToStage[column][row]);
	fprintf(stdout, "\n");
}
} // namespace CmdAppAlignTake

namespace CmdAppOcclusionMatte
{
class ConsoleObserver : public IOcclusionMatteBuildObserver
{
public:
	ConsoleObserver(const std::filesystem::path& dumpDirectory)
		: m_dumpDirectory(dumpDirectory)
	{
	}

	virtual bool isCancelRequested() const override { return false; }
	virtual void onProgress(eOcclusionMatteBuildPhase phase, int done, int total) override
	{
		if (phase == eOcclusionMatteBuildPhase::decoding && (done % 100 == 0 || done == total))
		{
			fprintf(stdout, "matte  : frame %d of %d\n", done, total);
		}
	}
	// Each segmented frame's labels (0, 128, 255), depth (a flat float32 .npy of matte height x
	// width rows), prompts with their run's contour, and each run's chosen mask, for the parity
	// check and for tracing a label back to the run that set it
	virtual void onFrameProcessed(const OcclusionMatteFrame& frame) override
	{
		if (m_dumpDirectory.empty())
			return;
		std::filesystem::create_directories(m_dumpDirectory);
		char stem[32];
		snprintf(stem, sizeof(stem), "%06zu", frame.fileIndex);
		const std::string prefix= (m_dumpDirectory / stem).string();

		cv::Mat lut(1, 256, CV_8UC1, cv::Scalar(0));
		lut.at<uint8_t>(OcclusionPrompts::k_labelKeep)= 128;
		lut.at<uint8_t>(OcclusionPrompts::k_labelAdded)= 255;
		cv::Mat image;
		cv::LUT(frame.labels, lut, image);
		cv::imwrite(prefix + "_labels.png", image);

		std::vector<float> depth;
		depth.reserve((size_t)frame.depth.total());
		for (int y= 0; y < frame.depth.rows; ++y)
		{
			const float* row= frame.depth.ptr<float>(y);
			depth.insert(depth.end(), row, row + frame.depth.cols);
		}
		NpyWriter::write(prefix + "_depth.npy", depth);

		FILE* file= fopen((prefix + "_prompts.json").c_str(), "w");
		if (file == nullptr)
			return;
		fprintf(file, "{\"file_index\": %zu, \"time_us\": %lld, \"width\": %d, \"height\": %d, \"runs\": [",
				frame.fileIndex, (long long)frame.timeUs, frame.depth.cols, frame.depth.rows);
		for (size_t r= 0; r < frame.runs.size(); ++r)
		{
			const OcclusionPromptRun& run= frame.runs[r];
			const float iou= r < frame.runIoU.size() ? frame.runIoU[r] : -1.f;
			const float coverage= r < frame.runCoverage.size() ? frame.runCoverage[r] : -1.f;
			const float excess= r < frame.runExcess.size() ? frame.runExcess[r] : -1.f;
			fprintf(file,
					"%s{\"split_depth\": %.4f, \"contour_points\": %zu, \"box\": [%d, %d, %d, %d], "
					"\"iou\": %.4f, \"coverage\": %.4f, \"excess\": %.4f, \"positives\": [",
					r > 0 ? ", " : "", run.splitDepth, run.contour.size(), run.box.x, run.box.y, run.box.width,
					run.box.height, iou, coverage, excess);
			for (size_t p= 0; p < run.positives.size(); ++p)
			{
				fprintf(file, "%s[%.1f, %.1f]", p > 0 ? ", " : "", run.positives[p].x, run.positives[p].y);
			}
			fprintf(file, "], \"contour\": [");
			for (size_t p= 0; p < run.contour.size(); ++p)
			{
				fprintf(file, "%s[%d, %d]", p > 0 ? ", " : "", run.contour[p].x, run.contour[p].y);
			}
			fprintf(file, "]}");

			if (r < frame.runMasks.size() && !frame.runMasks[r].empty())
			{
				char maskSuffix[32];
				snprintf(maskSuffix, sizeof(maskSuffix), "_run%zu_mask.png", r);
				cv::imwrite(prefix + maskSuffix, frame.runMasks[r]);
			}
		}
		fprintf(file, "]}\n");
		fclose(file);
	}

private:
	std::filesystem::path m_dumpDirectory;
};
} // namespace CmdAppOcclusionMatte

int CmdApp::buildOcclusionMatte() const
{
	const std::string takeArg= getCommandLineStringArg("take");
	const std::filesystem::path mediaPath(takeArg);
	// A take recorder shot, named by its folder or its shot.json, carries its own meshes and camera track
	const std::filesystem::path shotManifestPath=
		takeArg.empty() ? std::filesystem::path() : ShotReader::findShotManifestPath(mediaPath);
	const bool bShot= !shotManifestPath.empty();
	if (takeArg.empty() || (!bShot && getCommandLineStringArg("glb").empty()))
	{
		fprintf(stdout, "error: -occlusionMatte needs -take=<path to the take's .trackcamera capture> and "
						"-glb=<mesh>, or -take=<a shot folder or its shot.json>\n");
		return EXIT_FAILURE;
	}
	if (bShot && (!getCommandLineStringArg("glb").empty() || !getCommandLineStringArg("poses").empty()))
	{
		fprintf(stdout, "error: a shot is rendered with its own meshes at its own camera track, so -glb, -glb2 and "
						"-poses apply to a capture only\n");
		return EXIT_FAILURE;
	}

	Capture capture;
	PoseTrack overrideTrack;
	ShotMatteSources shotSources;
	const PoseTrack* trackPointer= nullptr;
	if (bShot)
	{
		std::string shotError;
		if (!ShotMatteExport::loadShotMatteSources(shotManifestPath, shotSources, shotError))
		{
			fprintf(stdout, "error: %s\n", shotError.c_str());
			return EXIT_FAILURE;
		}
		trackPointer= &shotSources.cameraTrack;
	}
	else
	{
		std::string captureError;
		if (CaptureKindUtils::kindFromExtension(mediaPath) != eCaptureKind::trackcamera)
		{
			fprintf(stdout, "error: '%s' is neither a .trackcamera capture nor a shot\n", mediaPath.string().c_str());
			return EXIT_FAILURE;
		}
		if (!capture.open(mediaPath, captureError))
		{
			fprintf(stdout, "error: could not open the capture '%s': %s\n", mediaPath.string().c_str(),
					captureError.c_str());
			return EXIT_FAILURE;
		}
		if (capture.findMember(eCaptureMemberRole::movie) == nullptr)
		{
			fprintf(stdout, "error: the capture has no movie\n");
			return EXIT_FAILURE;
		}
		// A pose track of the same session may stand in for the capture's own, which is how a
		// mesh fused at other poses is rendered at those poses
		const std::string posesArg= getCommandLineStringArg("poses");
		if (!posesArg.empty())
		{
			const PoseTrack& captureTrack= capture.getPoseTrack(eCaptureMemberRole::movie_pose);
			if (!overrideTrack.loadFromFile(posesArg) || overrideTrack.getSessionId() != captureTrack.getSessionId()
				|| overrideTrack.getFrameCount() != captureTrack.getFrameCount())
			{
				fprintf(stdout, "error: '%s' is not a pose track of this capture's session and frame count\n",
						posesArg.c_str());
				return EXIT_FAILURE;
			}
		}
		trackPointer= posesArg.empty() ? &capture.getPoseTrack(eCaptureMemberRole::movie_pose) : &overrideTrack;
	}
	const PoseTrack& track= *trackPointer;

	const std::string modelName= getCommandLineStringArg("model", "sam2_small");
	const ModelCatalogEntry* modelEntry= ModelCatalog::findEntryByName(modelName);
	if (modelEntry == nullptr || (modelEntry->id != eModelId::sam2_small && modelEntry->id != eModelId::sam2_tiny))
	{
		fprintf(stdout, "error: -model must be sam2_small or sam2_tiny\n");
		return EXIT_FAILURE;
	}
	const std::string modelOverride= getCommandLineStringArg("sam2Models");
	if (!ensureModelsInstalled({{modelEntry->id, modelOverride}}))
		return EXIT_FAILURE;

	// A capture's meshes are in the take's ARKit world as -occlusionMesh writes them. A shot's
	// are placed in the editor's world by their manifest transforms, the world its camera track is in.
	std::vector<TriangleMesh> meshes;
	std::vector<MatteMesh> matteMeshes;
	if (bShot)
	{
		matteMeshes= shotSources.matteMeshes;
		for (const MatteMesh& matteMesh : matteMeshes)
		{
			fprintf(stdout, "mesh   : %s, %zu triangles\n", matteMesh.modelPath.c_str(),
					matteMesh.mesh->getTriangleCount());
		}
		// A mesh is captured from a real object that stands still, so one that moved is virtual and has no outline in
		// the plate
		for (const std::string& movedName : shotSources.manifest.movedMeshNames)
		{
			fprintf(stdout, "skipped: %s, it moved during the shot\n", movedName.c_str());
		}
	}
	else
	{
		std::vector<std::filesystem::path> meshPaths;
		for (const char* key : {"glb", "glb2"})
		{
			const std::string pathArg= getCommandLineStringArg(key);
			if (pathArg.empty())
				continue;
			TriangleMesh mesh;
			std::string meshError;
			if (!GlbMeshReader::read(pathArg, mesh, meshError))
			{
				fprintf(stdout, "error: %s\n", meshError.c_str());
				return EXIT_FAILURE;
			}
			fprintf(stdout, "mesh   : %s, %zu triangles\n", pathArg.c_str(), mesh.getTriangleCount());
			meshes.push_back(std::move(mesh));
			meshPaths.push_back(pathArg);
		}
		for (size_t i= 0; i < meshes.size(); ++i)
		{
			MatteMesh matteMesh;
			matteMesh.mesh= &meshes[i];
			matteMesh.name= meshPaths[i].stem().string();
			matteMesh.modelPath= meshPaths[i].string();
			matteMeshes.push_back(matteMesh);
		}
	}

	MovieDecoder decoder;
	const bool bMovieOpen= bShot ? decoder.open(shotSources.manifest.platePath)
								 : decoder.openMovieUrl(capture.makeSubfileUrl(eCaptureMemberRole::movie));
	if (!bMovieOpen)
	{
		fprintf(stdout, "error: could not open the take's movie (see MikanCmd.log)\n");
		return EXIT_FAILURE;
	}

	Sam2Segmenter segmenter;
	Sam2Segmenter::Config segmenterConfig;
	segmenterConfig.modelDirectory= ModelRepository::resolveDirectory(modelEntry->id, modelOverride).string();
	segmenterConfig.preferGpu= !hasCommandLineFlag("cpu");
	if (!segmenter.startup(segmenterConfig))
	{
		fprintf(stdout, "error: could not start the segmenter from %s (see MikanCmd.log)\n",
				segmenterConfig.modelDirectory.c_str());
		return EXIT_FAILURE;
	}
	fprintf(stdout, "model  : %s on %s\n", modelEntry->name.c_str(), segmenter.getActiveExecutionProvider());

	OcclusionMatteSettings settings;
	settings.bandPx= std::max(atoi(getCommandLineStringArg("band", "64").c_str()), 1);
	settings.bCropSmallRuns= !hasCommandLineFlag("noCrop");
	settings.minRunCoverage= std::clamp((float)atof(getCommandLineStringArg("minCoverage", "0.5").c_str()), 0.f, 1.f);
	settings.prompts.runMaxSpanPx= std::max(atoi(getCommandLineStringArg("span", "640").c_str()), 1);
	settings.matteScale= std::clamp(atoi(getCommandLineStringArg("scale", "1").c_str()), 1, 4);
	settings.frameStep= std::max(atoi(getCommandLineStringArg("step", "1").c_str()), 1);
	settings.firstFrame= std::max(atoi(getCommandLineStringArg("first", "0").c_str()), 0);
	settings.lastFrame= atoi(getCommandLineStringArg("last", "-1").c_str());
	settings.modelName= modelEntry->name;

	const std::string outArg= getCommandLineStringArg("out");
	const std::filesystem::path defaultJsonPath=
		bShot ? shotSources.sidecarJsonPath : MatteTrack::sidecarPathForCapture(mediaPath);
	const std::filesystem::path jsonPath= outArg.empty() ? defaultJsonPath : std::filesystem::path(outArg);
	fprintf(stdout, "frames : %zu in the track, band %d px, scale 1/%d, every %d%s frame\n", track.getFrameCount(),
			settings.bandPx, settings.matteScale, settings.frameStep, settings.frameStep == 1 ? "" : "th");

	CmdAppOcclusionMatte::ConsoleObserver observer(getCommandLineStringArg("dump"));
	OcclusionMatteBuildResult result;
	if (!OcclusionMatteBuilder::build(track, decoder, matteMeshes, settings, segmenter, jsonPath, &observer, result))
	{
		fprintf(stdout, "error: %s\n", result.failureReason.c_str());
		return EXIT_FAILURE;
	}

	const OcclusionMatteBuildStats& stats= result.stats;
	fprintf(stdout,
			"matte  : %dx%d, %d frames segmented, %d held, %d unmatched, %d runs (%.1f per frame), %d dropped\n",
			stats.matteWidth, stats.matteHeight, stats.framesSegmented, stats.framesHeld, stats.framesUnmatched,
			stats.runsTotal, stats.framesSegmented > 0 ? (float)stats.runsTotal / stats.framesSegmented : 0.f,
			stats.runsDropped);
	fprintf(stdout, "time   : %.0f s, %.0f s in the segmenter (%.0f ms per segmented frame)\n", stats.totalSeconds,
			stats.segmentSeconds,
			stats.framesSegmented > 0 ? 1000.f * stats.segmentSeconds / stats.framesSegmented : 0.f);
	fprintf(stdout, "wrote  : %s\n", result.jsonPath.string().c_str());

	// A shot's renderer reads the labels as an image sequence named by shot.json, not the sidecar
	if (bShot)
	{
		std::string shotError;
		MatteTrackReader reader;
		if (!reader.open(result.jsonPath, track.getSessionId(), track.getFrameCount(), shotError)
			|| !ShotMatteExport::writeLabelImages(reader, shotSources.manifest.shotFolder, shotError))
		{
			fprintf(stdout, "error: %s\n", shotError.c_str());
			return EXIT_FAILURE;
		}

		const MatteTrackHeader& header= reader.getHeader();
		ShotMatteInfo info;
		info.width= header.matteWidth;
		info.height= header.matteHeight;
		info.frameCount= (int64_t)header.recordCount;
		info.bandPx= header.bandPx;
		if (!ShotMatteExport::writeMatteToShotManifest(shotManifestPath, info, shotError))
		{
			fprintf(stdout, "error: %s\n", shotError.c_str());
			return EXIT_FAILURE;
		}
		fprintf(stdout, "wrote  : %zu label images in %s\n", header.recordCount,
				(shotSources.manifest.shotFolder / ShotMatteExport::k_matteFolderName).string().c_str());
		fprintf(stdout, "wrote  : the %s member of %s\n", ShotMatteExport::k_matteKey.c_str(),
				shotManifestPath.string().c_str());
	}
	return EXIT_SUCCESS;
}

int CmdApp::alignTake() const
{
	const std::filesystem::path mediaPath(getCommandLineStringArg("take"));
	Capture capture;
	std::string error;
	if (mediaPath.empty() || !capture.open(mediaPath, error))
	{
		fprintf(stdout, "error: -alignTake needs -take=<a .trackcamera capture that opens> %s\n", error.c_str());
		return EXIT_FAILURE;
	}

	auto originMarker= std::make_shared<MarkerDefinition>();
	originMarker->setArucoId(atoi(getCommandLineStringArg("markerId", "2").c_str()));
	originMarker->setLengthMM((float)atof(getCommandLineStringArg("markerMM", "47").c_str()));
	const int dictionarySize= atoi(getCommandLineStringArg("dictionary", "6").c_str());
	const eCharucoDictionaryType dictionaryType= dictionarySize == 4   ? eCharucoDictionaryType::DICT_4X4
												 : dictionarySize == 5 ? eCharucoDictionaryType::DICT_5X5
												 : dictionarySize == 7 ? eCharucoDictionaryType::DICT_7X7
																	   : eCharucoDictionaryType::DICT_6X6;

	glm::mat4 shotWorldToStage;
	if (!CaptureMarkerAlignment::solveWorldToStage(capture, originMarker, dictionaryType, shotWorldToStage, error))
	{
		fprintf(stdout, "error: %s\n", error.c_str());
		return EXIT_FAILURE;
	}
	CmdAppAlignTake::printOffset("shot   :", shotWorldToStage);

	const PoseTrack& track= capture.getPoseTrack(eCaptureMemberRole::movie_pose);
	const CaptureArchiveMember* depthMember= capture.findMember(eCaptureMemberRole::depth);
	const CaptureArchiveMember* confidenceMember= capture.findMember(eCaptureMemberRole::confidence);
	if (!track.hasDepthTrack() || depthMember == nullptr || confidenceMember == nullptr)
	{
		fprintf(stdout, "warning: the capture has no depth track, so the shot's height stands\n");
		return EXIT_SUCCESS;
	}

	CaptureMarkerAlignment::TableHeightResult result;
	if (!CaptureMarkerAlignment::snapToTableHeight(mediaPath, *depthMember, *confidenceMember, track, shotWorldToStage,
												   originMarker->getLengthMM() * 0.001f, nullptr, result, error))
	{
		fprintf(stdout, "warning: %s, so the shot's height stands\n", error.c_str());
		return EXIT_SUCCESS;
	}

	fprintf(stdout, "table  : %.2f mm along the marker normal, spread %.2f mm, %d frames\n", result.heightM * 1000.f,
			result.spreadM * 1000.f, result.framesUsed);
	CmdAppAlignTake::printOffset("snapped:", result.snappedWorldToStage);
	return EXIT_SUCCESS;
}

int CmdApp::buildOcclusionMesh() const
{
	const std::string takeArg= getCommandLineStringArg("take");
	if (takeArg.empty())
	{
		fprintf(stdout, "error: -occlusionMesh needs -take=<path to the take's .trackcamera capture>\n");
		return EXIT_FAILURE;
	}

	const std::filesystem::path mediaPath(takeArg);
	Capture capture;
	std::string captureError;
	if (CaptureKindUtils::kindFromExtension(mediaPath) != eCaptureKind::trackcamera)
	{
		fprintf(stdout, "error: '%s' is not a .trackcamera capture\n", mediaPath.string().c_str());
		return EXIT_FAILURE;
	}
	if (!capture.open(mediaPath, captureError))
	{
		fprintf(stdout, "error: could not open the capture '%s': %s\n", mediaPath.string().c_str(),
				captureError.c_str());
		return EXIT_FAILURE;
	}

	const PoseTrack& track= capture.getPoseTrack(eCaptureMemberRole::movie_pose);
	const CaptureArchiveMember* depthMember= capture.findMember(eCaptureMemberRole::depth);
	const CaptureArchiveMember* confidenceMember= capture.findMember(eCaptureMemberRole::confidence);
	if (!track.hasDepthTrack() || depthMember == nullptr || confidenceMember == nullptr)
	{
		fprintf(stdout, "error: the capture has no depth track\n");
		return EXIT_FAILURE;
	}

	DepthTrackReader reader;
	if (!reader.open(mediaPath, *depthMember, *confidenceMember, track.getDepthWidth(), track.getDepthHeight(),
					 track.getDepthUnitMm(), track.getFrameCount()))
	{
		fprintf(stdout, "error: could not open the depth tracks of '%s' (see MikanCmd.log)\n",
				mediaPath.string().c_str());
		return EXIT_FAILURE;
	}

	OcclusionMeshBuildSettings settings;
	const std::string voxelArg= getCommandLineStringArg("voxel");
	if (!voxelArg.empty())
	{
		settings.volume.voxelSize= (float)atof(voxelArg.c_str());
		settings.volume.truncation= settings.volume.voxelSize * 4.f;
	}
	const std::string cullArg= getCommandLineStringArg("gradientCull");
	if (!cullArg.empty())
	{
		// 0 turns the flying pixel cull off
		const float cull= (float)atof(cullArg.c_str());
		settings.volume.gradientCull= cull > 0.f ? cull : std::numeric_limits<float>::infinity();
	}
	// The cull before keep-near: both pixels of a bad pair, no far band
	if (hasCommandLineFlag("cullSymmetric"))
	{
		settings.volume.gradientCullKeepsNear= false;
		settings.volume.gradientCullRadius= 1;
	}
	const std::string cullRadiusArg= getCommandLineStringArg("cullRadius");
	if (!cullRadiusArg.empty())
	{
		settings.volume.gradientCullRadius= std::max(atoi(cullRadiusArg.c_str()), 1);
	}
	settings.keyframeStride= atoi(getCommandLineStringArg("stride", "3").c_str());
	settings.cameraPathRadius= std::max((float)atof(getCommandLineStringArg("pathRadius", "2").c_str()), 0.f);
	settings.bTexture= !hasCommandLineFlag("noTexture");
	settings.textureViews= std::max(atoi(getCommandLineStringArg("textureViews", "16").c_str()), 1);
	const std::string boundsArg= getCommandLineStringArg("bounds");
	if (!boundsArg.empty())
	{
		float box[6];
		if (sscanf(boundsArg.c_str(), "%f,%f,%f,%f,%f,%f", &box[0], &box[1], &box[2], &box[3], &box[4], &box[5]) != 6)
		{
			fprintf(stdout, "error: -bounds needs six comma separated metres: lo.x,lo.y,lo.z,hi.x,hi.y,hi.z\n");
			return EXIT_FAILURE;
		}
		settings.bBoundsOverride= true;
		settings.boundsOverrideLo= glm::vec3(box[0], box[1], box[2]);
		settings.boundsOverrideHi= glm::vec3(box[3], box[4], box[5]);
	}

	fprintf(stdout, "take   : %zu frames, depth %dx%d, trim %.1f m, texture %s\n", track.getFrameCount(),
			track.getDepthWidth(), track.getDepthHeight(), settings.cameraPathRadius, settings.bTexture ? "on" : "off");
	fprintf(stdout, "volume : %.1f cm voxels, cull %.2f%s, radius %d\n", settings.volume.voxelSize * 100.f,
			settings.volume.gradientCull, settings.volume.gradientCullKeepsNear ? " keeping the near pixel" : "",
			settings.volume.gradientCullRadius);

	// The movie member plays in place inside the capture; without it the
	// mesh still comes out, untextured
	MovieDecoder decoder;
	const CaptureArchiveMember* movieMember= capture.findMember(eCaptureMemberRole::movie);
	if (settings.bTexture
		&& (movieMember == nullptr || !decoder.openMovieUrl(Capture::makeSubfileUrl(mediaPath, *movieMember))))
	{
		fprintf(stdout, "warning: the capture's movie could not be opened, the mesh will be untextured\n");
	}

	CmdAppOcclusionMesh::ConsoleObserver observer;
	OcclusionMeshBuildResult result;
	if (!OcclusionMeshBuilder::build(track, reader, settings, &observer, result, decoder.isOpen() ? &decoder : nullptr))
	{
		fprintf(stdout, "error: %s\n", result.failureReason.c_str());
		return EXIT_FAILURE;
	}

	const OcclusionMeshBuildStats& stats= result.stats;
	fprintf(stdout, "mesh   : %zu vertices, %d triangles (%d island triangles removed), grid %dx%dx%d at %.1f cm\n",
			result.mesh.vertices.size(), stats.trianglesClean, stats.trianglesRemovedAsIslands, stats.gridDims.x,
			stats.gridDims.y, stats.gridDims.z, stats.voxelSize * 100.f);
	fprintf(stdout, "frames : %d of %d keyframes fused in %.0f s, %zu voxels trimmed\n", stats.framesIntegrated,
			stats.keyframes, stats.totalSeconds, stats.voxelsClipped);
	if (stats.bVoxelGrown)
	{
		fprintf(stdout, "warning: the voxel grew from %.1f to %.1f cm to fit the bounds, -bounds keeps it\n",
				stats.configuredVoxelSize * 100.f, stats.voxelSize * 100.f);
	}
	fprintf(stdout, "cover  : %.0f%% good, %.0f%% weak, %.0f%% unseen by area\n", stats.coverageGood * 100.f,
			stats.coverageWeak * 100.f, stats.coverageUnseen * 100.f);
	if (stats.textureViews > 0)
	{
		fprintf(stdout, "texture: %d of %d video frames used, %dx%d atlas, %d triangles unseen\n",
				stats.textureViewsUsed, stats.textureViews, stats.atlasWidth, stats.atlasHeight,
				stats.trianglesUntextured);
	}

	const std::filesystem::path glbPath= getCommandLineStringArg("glb", "occlusion_mesh.glb");

	// The atlas sits beside the glb under its stem, written first so the
	// glb's reference never dangles
	std::string textureFileName;
	if (result.mesh.hasTexCoords() && !result.atlas.empty())
	{
		const std::filesystem::path texturePath= glbPath.parent_path() / (glbPath.stem().string() + ".png");
		if (cv::imwrite(texturePath.string(), result.atlas))
		{
			textureFileName= texturePath.filename().string();
			fprintf(stdout, "wrote  : %s\n", texturePath.string().c_str());
		}
		else
		{
			fprintf(stdout, "warning: failed to write '%s', the mesh will be untextured\n",
					texturePath.string().c_str());
		}
	}

	if (!GlbMeshWriter::write(glbPath, "OcclusionMesh", result.mesh.vertices, result.mesh.normals,
							  textureFileName.empty() ? std::vector<glm::vec2>() : result.mesh.texCoords,
							  result.mesh.indices, textureFileName))
	{
		fprintf(stdout, "error: failed to write '%s'\n", glbPath.string().c_str());
		return EXIT_FAILURE;
	}
	fprintf(stdout, "wrote  : %s\n", glbPath.string().c_str());

	// One array per measure, indexed by the glb's vertices
	const std::string coverageArg= getCommandLineStringArg("coverage");
	if (!coverageArg.empty())
	{
		const std::filesystem::path coverageDir(coverageArg);
		std::error_code directoryError;
		std::filesystem::create_directories(coverageDir, directoryError);
		const MeshCoverageResult& coverage= result.coverage;
		const bool bWritten= NpyWriter::write(coverageDir / "support.npy", coverage.support)
							 && NpyWriter::write(coverageDir / "support_high.npy", coverage.supportHigh)
							 && NpyWriter::write(coverageDir / "carve.npy", coverage.carve)
							 && NpyWriter::write(coverageDir / "directions.npy", coverage.directions)
							 && NpyWriter::write(coverageDir / "best_cos.npy", coverage.bestCos)
							 && NpyWriter::write(coverageDir / "nearest.npy", coverage.nearest)
							 && NpyWriter::write(coverageDir / "class.npy", coverage.coverageClass);
		if (!bWritten)
		{
			fprintf(stdout, "error: failed to write the coverage arrays into '%s'\n", coverageDir.string().c_str());
			return EXIT_FAILURE;
		}
		fprintf(stdout, "wrote  : %s (coverage, %zu vertices)\n", coverageDir.string().c_str(),
				coverage.getVertexCount());
	}

	return EXIT_SUCCESS;
}

int CmdApp::runTests() const
{
	UnitTestModuleFilter& filter= g_unitTestModuleFilter;
	const bool bListModules= hasCommandLineFlag("listModules");

	if (hasCommandLineFlag("module"))
	{
		fprintf(stderr, "-module takes its names after '=': -module=<name>[,<name>]\n");
		return EXIT_FAILURE;
	}

	if (hasCommandLineArg("module"))
	{
		if (bListModules)
		{
			fprintf(stderr, "-listModules lists every module and takes no -module\n");
			return EXIT_FAILURE;
		}

		const std::string moduleList= getCommandLineStringArg("module");
		size_t nameStart= 0;
		while (true)
		{
			const size_t nameEnd= moduleList.find(',', nameStart);
			const std::string name= moduleList.substr(nameStart, nameEnd - nameStart);
			if (name.empty())
			{
				fprintf(stderr, "-module='%s' has an empty module name\n", moduleList.c_str());
				return EXIT_FAILURE;
			}

			filter.selectedNames.insert(name);
			if (nameEnd == std::string::npos)
			{
				break;
			}
			nameStart= nameEnd + 1;
		}
	}

	filter.bListOnly= bListModules;
	const bool testsPassed= run_all_editor_unit_tests();
	if (bListModules)
	{
		return EXIT_SUCCESS;
	}

	bool bAllNamesMatched= true;
	for (const std::string& name : filter.selectedNames)
	{
		if (filter.reachedNames.count(name) == 0)
		{
			fprintf(stderr, "No test module is named '%s'\n", name.c_str());
			bAllNamesMatched= false;
		}
	}

	return testsPassed && bAllNamesMatched ? EXIT_SUCCESS : EXIT_FAILURE;
}
