#include "AnchorObjectSystem.h"
#include "CameraObjectSystem.h"
#include "CameraComponent.h"
#include "Colors.h"
#include "EditorObjectSystem.h"
#include "ModalSelectCamera/ModalDialog_SelectCamera.h"
#include "StencilAlignment/AppStage_StencilAlignment.h"
#include "IEditorWindow.h"
#include "IMkGraphicsContext.h"
#include "IMkLineRenderer.h"
#include "IMkTextureCache.h"
#include "MkMaterialInstance.h"
#include "MikanModelResourceManager.h"
#include "PathUtils.h"
#include "MikanRenderModelResource.h"
#include "IMkTriangulatedMesh.h"
#include "IMkTextRenderer.h"
#include "MikanShaderCache.h"
#include "MikanTextureCache.h"
#include "IMkStaticMeshInstance.h"
#include "IMkWireframeMesh.h"
#include "AnchorComponent.h"
#include "TransformComponent.h"
#include "SelectionComponent.h"
#include "StaticMeshComponent.h"
#include "StencilUtils.h"
#include "ModelStencilSystem.h"
#include "MathGLM.h"
#include "MathMikan.h"
#include "MathTypeConversion.h"
#include "MeshColliderComponent.h"
#include "MikanLineRenderer.h"
#include "MikanTextRenderer.h"
#include "MikanObject.h"
#include "MikanStencilTypes.h"
#include "AssetReferencePropertyMetaData.h"
#include "ModelAssetReference.h"
#include "ModelGeometryRequestHandler.h"
#include "ModelStencilComponent.h"
#include "MulticastDelegate.h"
#include "StringUtils.h"
#include "TextStyle.h"

#include "lua.hpp"
#include "LuaBridge/LuaBridge.h"

#include <glm/gtx/matrix_decompose.hpp>

#include "tinyfiledialogs.h"

// -- ModelStencilConfig -----
const std::string ModelStencilDefinition::k_modelStencilObjPathPropertyId= "model_path";
const std::string ModelStencilDefinition::k_geometryUrlPropertyId= "geometry_url";
const std::string ModelStencilDefinition::k_clientHoldoutPropertyId= "client_holdout";
const std::string ModelStencilDefinition::k_alignedVideoSourceIdPropertyId= "aligned_video_source_id";
const std::string ModelStencilDefinition::k_alignedSessionIdPropertyId= "aligned_session_id";
const std::string ModelStencilDefinition::k_captureKindPropertyId= "capture_kind";

namespace
{
// The persisted spelling, indexed by eModelStencilCaptureKind
const std::string g_modelStencilCaptureKindStrings[(int)eModelStencilCaptureKind::COUNT]= {"none", "depth_proxy",
																						   "occlusion_mesh"};

// The mesh instance the scene view draws for a part of the model. A part with no texture was imported
// with the white fallback, which unlit hides its shape, so it is drawn with a shaded grid instead.
IMkStaticMeshInstancePtr createSolidMeshInstance(IMkGraphicsContext* graphicsContext, IMkTriangulatedMeshPtr triMesh)
{
	IMkTextureConstPtr diffuseTexture;
	triMesh->getMaterialInstance()->getTextureBySemantic(eUniformSemantic::diffuseTexture, diffuseTexture);
	const IMkTextureConstPtr whiteTexture=
		graphicsContext->getTextureCache()->tryGetTextureByName(INTERNAL_TEXTURE_WHITE_RGB);

	if (!diffuseTexture || diffuseTexture == whiteTexture)
	{
		MkMaterialConstPtr gridMaterial=
			graphicsContext->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_PNT_SURFACE_GRID);
		if (gridMaterial)
		{
			return createMkStaticMeshInstance(triMesh->getName(), triMesh, createMkMaterialInstance(gridMaterial));
		}
	}

	return createMkStaticMeshInstance(triMesh->getName(), triMesh);
}
} // namespace

ModelStencilDefinition::ModelStencilDefinition()
	: StencilComponentDefinition()
	, m_modelAssetRefConfig(ModelAssetReferenceFactory().allocateAssetReferenceConfig())
{
}

ModelStencilDefinition::ModelStencilDefinition(MikanStencilID stencilId)
	: StencilComponentDefinition(stencilId, "", MikanTransform())
	, m_modelAssetRefConfig(ModelAssetReferenceFactory().allocateAssetReferenceConfig())
{
}

configuru::Config ModelStencilDefinition::writeToJSON()
{
	configuru::Config pt= StencilComponentDefinition::writeToJSON();

	if (m_modelAssetRefConfig)
	{
		pt[k_modelStencilObjPathPropertyId]= m_modelAssetRefConfig->writeToJSON();
	}

	pt[k_clientHoldoutPropertyId]= m_bClientHoldout;
	pt[k_captureKindPropertyId]= g_modelStencilCaptureKindStrings[(int)m_captureKind];

	if (m_alignedVideoSourceId != INVALID_MIKAN_ID)
	{
		pt[k_alignedVideoSourceIdPropertyId]= m_alignedVideoSourceId;
		pt[k_alignedSessionIdPropertyId]= m_alignedSessionId;
	}

	return pt;
}

void ModelStencilDefinition::readFromJSON(const configuru::Config& pt)
{
	StencilComponentDefinition::readFromJSON(pt);

	if (pt.has_key(k_modelStencilObjPathPropertyId))
	{
		m_modelAssetRefConfig->readFromJSON(pt[k_modelStencilObjPathPropertyId]);
	}

	m_bClientHoldout= pt.get_or<bool>(k_clientHoldoutPropertyId, true);
	// A stencil saved before the tag existed, or with an unknown one, reads as placed by hand
	const std::string captureKindString= pt.get_or<std::string>(
		k_captureKindPropertyId, g_modelStencilCaptureKindStrings[(int)eModelStencilCaptureKind::none]);
	m_captureKind=
		StringUtils::FindEnumValue<eModelStencilCaptureKind>(captureKindString, g_modelStencilCaptureKindStrings);
	if (m_captureKind == eModelStencilCaptureKind::INVALID)
		m_captureKind= eModelStencilCaptureKind::none;
	m_alignedVideoSourceId= pt.get_or<int>(k_alignedVideoSourceIdPropertyId, INVALID_MIKAN_ID);
	m_alignedSessionId= pt.get_or<std::string>(k_alignedSessionIdPropertyId, std::string());
}

bool ModelStencilDefinition::readFromInitParams(MikanObjectSystem* ownerObjectSystem,
												const Serialization::PolymorphicObjectPtr& initParams)
{
	if (!StencilComponentDefinition::readFromInitParams(ownerObjectSystem, initParams))
		return false;

	const auto* componentValues= initParams.getTypedPointer<MikanModelStencilComponentValues>();
	if (componentValues)
	{
		const std::string utf8Path= componentValues->model_path.getUtf8Value();

		setModelPath(PathUtils::utf8ToPath(utf8Path));
		m_bClientHoldout= componentValues->client_holdout;
	}

	return true;
}

bool ModelStencilDefinition::hasModelPath() const { return !m_modelAssetRefConfig->assetPath.empty(); }

const std::filesystem::path ModelStencilDefinition::getModelPath() const { return m_modelAssetRefConfig->assetPath; }

void ModelStencilDefinition::setModelPath(const std::filesystem::path& path, bool bForceDirty)
{
	const std::string stored= path.empty() ? std::string() : PathUtils::makeStoredProjectPath(path);

	if (bForceDirty || stored != m_modelAssetRefConfig->assetPath)
	{
		m_modelAssetRefConfig->assetPath= stored;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_modelStencilObjPathPropertyId));
	}
}

void ModelStencilDefinition::setClientHoldout(bool bClientHoldout)
{
	if (bClientHoldout != m_bClientHoldout)
	{
		m_bClientHoldout= bClientHoldout;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_clientHoldoutPropertyId));
	}
}

void ModelStencilDefinition::setAlignedTake(MikanVideoSourceID videoSourceId, const std::string& sessionId)
{
	if (videoSourceId != m_alignedVideoSourceId || sessionId != m_alignedSessionId)
	{
		m_alignedVideoSourceId= videoSourceId;
		m_alignedSessionId= sessionId;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_alignedVideoSourceIdPropertyId));
	}
}

void ModelStencilDefinition::setCaptureKind(eModelStencilCaptureKind captureKind)
{
	if (captureKind != m_captureKind)
	{
		m_captureKind= captureKind;
		notifyPropertyChanged(ConfigPropertyChangeSet().addPropertyName(k_captureKindPropertyId));
	}
}

// -- ModelStencilComponent -----
ModelStencilComponent::ModelStencilComponent(MikanObjectWeakPtr owner)
	: StencilComponent(owner)
	, m_modelAssetRef(ModelAssetReferenceFactory().allocateAssetReference())
{
}

// -- IEntityAccessor ----
Serialization::StructTypeHandle ModelStencilComponent::getClientAPIValuesStructType() const
{
	return &MikanModelStencilComponentValues::staticGetArchetype();
}

void ModelStencilComponent::init()
{
	StencilComponent::init();

	ModelStencilDefinitionPtr modelStencilDefinition= getModelStencilDefinition();
	if (modelStencilDefinition)
	{
		// If the component definition has a model path, copy it to the model asset ref
		const std::filesystem::path modelPath= modelStencilDefinition->getModelPath();
		if (!modelPath.empty())
		{
			m_modelAssetRef->setAssetPath(modelPath);
		}

		// Listen for definition changes
		m_definition->OnPropertyChanged+= MakeDelegate(this, &ModelStencilComponent::onStencilDefinitionMarkedDirty);
	}

	// Create a selection component so that we can selection the mesh collision geometry
	SelectionComponentPtr selectionComponentPtr= getOwnerObject()->getComponentOfType<SelectionComponent>();
	if (selectionComponentPtr)
	{
		// Bind selection events
		selectionComponentPtr->OnTransformGizmoBound+=
			MakeDelegate(this, &ModelStencilComponent::onTransformGizmoBound);
		selectionComponentPtr->OnTransformGizmoUnbound+=
			MakeDelegate(this, &ModelStencilComponent::onTransformGizmoUnbound);

		// Remember the selection component
		m_selectionComponentWeakPtr= selectionComponentPtr;
	}

	// Push our world transform to all child scene components
	propogateWorldTransformChange(eTransformChangeType::propogateWorldTransform);
}

void ModelStencilComponent::customRender(IMkGraphicsContext* graphicsContext, MikanCameraPtr viewportCamera) const
{
	ModelStencilDefinitionPtr modelStencilDefinition= getModelStencilDefinition();
	auto editorObjectSystem= getObjectSystemOfType<EditorObjectSystem>();

	// Apply the editor's model-stencil display mode. The solid (textured) and wireframe mesh
	// instances are separate scene renderables; toggling visibility here lets the user drop to
	// wireframe-only so the background video model shows through for alignment checks.
	// Selection is shown by the viewport's outline, never by the wireframe.
	if (editorObjectSystem)
	{
		const eStencilDisplayMode displayMode= editorObjectSystem->getEditorSettings().modelStencilDisplayMode;
		const bool showSolid= (displayMode != eStencilDisplayMode::wireframe);
		const bool showWireframe= (displayMode != eStencilDisplayMode::solid);

		for (const StaticMeshComponentPtr& triMeshComponent : m_triMeshComponents)
		{
			if (IMkStaticMeshInstancePtr triMeshInstance= triMeshComponent->getStaticMesh())
				triMeshInstance->setVisible(showSolid);
		}
		for (const IMkStaticMeshInstancePtr& wireframeMeshInstance : m_wireframeMeshes)
		{
			wireframeMeshInstance->setVisible(showWireframe);
		}
	}

	if (!modelStencilDefinition->getIsDisabled())
	{
		TextStyle style= getDefaultTextStyle();

		const glm::mat4 xform= getWorldTransform();
		const glm::vec3 position= glm::vec3(xform[3]);

		if (!m_bIsTransformGizmoBound)
		{
			drawTransformedAxes(graphicsContext, xform, 0.1f, 0.1f, 0.1f);
			if (getObjectSystemOfType<EditorObjectSystem>()->getEditorSettings().bRenderComponentNames)
			{
				wchar_t wszName[256];
				StringUtils::convertMbsToWcs(modelStencilDefinition->getComponentName().c_str(), wszName,
											 sizeof(wszName));
				drawTextAtWorldPosition(graphicsContext, style, position, L"%s", wszName);
			}
		}
	}
}

void ModelStencilComponent::dispose()
{
	getModelStencilDefinition()->OnPropertyChanged-=
		MakeDelegate(this, &ModelStencilComponent::onStencilDefinitionMarkedDirty);

	SelectionComponentPtr selectionComponentPtr= m_selectionComponentWeakPtr.lock();
	if (selectionComponentPtr)
	{
		selectionComponentPtr->OnTransformGizmoBound-=
			MakeDelegate(this, &ModelStencilComponent::onTransformGizmoBound);
		selectionComponentPtr->OnTransformGizmoUnbound-=
			MakeDelegate(this, &ModelStencilComponent::onTransformGizmoUnbound);

		m_selectionComponentWeakPtr= selectionComponentPtr;
	}

	StencilComponent::dispose();
}

void ModelStencilComponent::onStencilDefinitionMarkedDirty(CommonConfigPtr configPtr,
														   const ConfigPropertyChangeSet& changedPropertySet)
{
	ModelStencilDefinitionPtr modelStencilConfig= std::dynamic_pointer_cast<ModelStencilDefinition>(configPtr);

	if (modelStencilConfig != nullptr)
	{
		if (changedPropertySet.hasPropertyName(ModelStencilDefinition::k_modelStencilObjPathPropertyId))
		{
			// Copy the model path, if any, from the definition to the asset ref
			m_modelAssetRef->setAssetPath(modelStencilConfig->getModelPath());

			// (Re)Initialize the mesh components
			rebuildMeshComponents();

			// Published after the reload so clients see the new model's etag
			modelStencilConfig->notifyPropertyChanged(
				ConfigPropertyChangeSet().addPropertyName(ModelStencilDefinition::k_geometryUrlPropertyId));
		}
	}
}

void ModelStencilComponent::setModelPath(const std::filesystem::path& path)
{
	ModelStencilDefinitionPtr modelStencilDefinition= getModelStencilDefinition();

	if (path == modelStencilDefinition->getModelPath())
		return;

	// This fires off a config change event, which causes rebuildMeshComponents to be called
	modelStencilDefinition->setModelPath(path);
}

void ModelStencilComponent::disposeMeshComponents()
{
	// Clean up any previously created mesh components
	while (m_meshComponents.size() > 0)
	{
		TransformComponentPtr componentPtr= m_meshComponents[m_meshComponents.size() - 1];
		componentPtr->dispose();

		m_meshComponents.pop_back();
	}

	// Forget about any collider components
	m_colliderComponents.clear();

	// Forget about the triangulated meshes
	m_triMeshComponents.clear();

	// Forget about any wireframe meshes
	m_wireframeMeshes.clear();

	// Forget about the model resource the meshes came from
	m_modelResource.reset();
}

void ModelStencilComponent::rebuildMeshComponents()
{
	ModelStencilDefinitionPtr modelStencilDefinition= getModelStencilDefinition();
	MikanObjectPtr stencilObject= getOwnerObject();
	StencilComponentPtr stencilComponentPtr= getSelfPtr<StencilComponent>();

	// Clean up any previously created mesh components
	disposeMeshComponents();

	// Fetch the stencil model resource
	IEditorWindow* ownerWindow= getOwnerEditorWindow();
	MikanModelResourceManager* modelResourceManager= ownerWindow->getModelResourceManager();
	MkMaterialConstPtr stencilMaterial=
		ownerWindow->getGraphicsContext()->getShaderCache()->getMaterialByName(INTERNAL_MATERIAL_PNT_TEXTURED);
	MikanRenderModelResourcePtr modelResourcePtr= modelResourceManager->fetchRenderModel(
		PathUtils::resolveProjectResource(modelStencilDefinition->getModelPath()), stencilMaterial);

	// Held onto so the client geometry route can reach the resource's GLB and etag without
	// re-resolving the model path and material.
	m_modelResource= modelResourcePtr;

	// If a model loaded, create meshes and colliders for it
	if (modelResourcePtr)
	{
		// Add static tri meshes
		for (int meshIndex= 0; meshIndex < modelResourcePtr->getTriangulatedMeshCount(); ++meshIndex)
		{
			// Fetch the mesh and material resources
			IMkTriangulatedMeshPtr triMeshPtr= modelResourcePtr->getTriangulatedMesh(meshIndex);

			// Create a new static mesh instance from the mesh resources
			IMkStaticMeshInstancePtr triMeshInstancePtr=
				createSolidMeshInstance(ownerWindow->getGraphicsContext().get(), triMeshPtr);
			triMeshInstancePtr->setVisible(true);

			// Create a static mesh component to hold the mesh instance
			StaticMeshComponentPtr meshComponentPtr= stencilObject->addComponent<StaticMeshComponent>();
			meshComponentPtr->setName(triMeshPtr->getName());
			meshComponentPtr->setStaticMesh(triMeshInstancePtr);
			meshComponentPtr->attachToComponent(stencilComponentPtr);
			m_meshComponents.push_back(meshComponentPtr);
			m_triMeshComponents.push_back(meshComponentPtr);

			// Add a mesh collider component that generates collision from the mesh data
			MeshColliderComponentPtr colliderPtr= stencilObject->addComponent<MeshColliderComponent>();
			colliderPtr->setName(triMeshPtr->getName());
			colliderPtr->setStaticMeshComponent(meshComponentPtr);
			colliderPtr->attachToComponent(stencilComponentPtr);
			m_colliderComponents.push_back(colliderPtr);
			m_meshComponents.push_back(colliderPtr);
		}

		// Add static wireframe meshes
		for (int meshIndex= 0; meshIndex < modelResourcePtr->getWireframeMeshCount(); ++meshIndex)
		{
			// Fetch the mesh and material resources
			IMkWireframeMeshPtr wireframeMeshPtr= modelResourcePtr->getWireframeMesh(meshIndex);

			// Create a new (hidden) static mesh instance from the mesh resources
			IMkStaticMeshInstancePtr wireframeMeshInstancePtr=
				createMkStaticMeshInstance("wireframe", wireframeMeshPtr);
			wireframeMeshInstancePtr->getMaterialInstance()->setVec4BySemantic(eUniformSemantic::diffuseColorRGBA,
																			   glm::vec4(Colors::DarkGray, 1.f));
			m_wireframeMeshes.push_back(wireframeMeshInstancePtr);

			// Create a static mesh component to hold the mesh instance
			StaticMeshComponentPtr meshComponentPtr= stencilObject->addComponent<StaticMeshComponent>();
			meshComponentPtr->setName(wireframeMeshPtr->getName());
			meshComponentPtr->setStaticMesh(wireframeMeshInstancePtr);
			meshComponentPtr->attachToComponent(stencilComponentPtr);
			m_meshComponents.push_back(meshComponentPtr);
		}

		// Initialize all of the newly created components
		for (TransformComponentPtr childComponentPtr : m_meshComponents)
		{
			childComponentPtr->init();
		}

		// Initialize all of the newly created components
		for (TransformComponentPtr childComponentPtr : m_meshComponents)
		{
			childComponentPtr->postInit();
		}
	}

	// Refresh the child collider list on the selection component
	SelectionComponentPtr selectionComponentPtr= m_selectionComponentWeakPtr.lock();
	if (selectionComponentPtr)
	{
		selectionComponentPtr->rebindColliders();
	}
}

void ModelStencilComponent::onTransformGizmoBound() { m_bIsTransformGizmoBound= true; }

void ModelStencilComponent::onTransformGizmoUnbound() { m_bIsTransformGizmoBound= false; }

// -- ISelectionOutlineSource ----
void ModelStencilComponent::getSelectionOutlineRenderables(
	std::vector<IMkSceneRenderableConstPtr>& outRenderables) const
{
	for (const StaticMeshComponentPtr& triMeshComponent : m_triMeshComponents)
	{
		if (IMkStaticMeshInstancePtr triMeshInstance= triMeshComponent->getStaticMesh())
		{
			outRenderables.push_back(triMeshInstance);
		}
	}
}

// -- IPropertyInterface ----
void ModelStencilComponent::getPropertyDescriptors(std::vector<PropertyDescriptorConstPtr>& outDescriptors)
{
	StencilComponent::getPropertyDescriptors(outDescriptors);

	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(
								 ModelStencilDefinition::k_modelStencilObjPathPropertyId, MikanVariantType::STRING)
								 ->addMetaData(std::make_shared<AssetReferenceFactoryMetaData>(
									 AssetReferenceFactory::createFactory<ModelAssetReferenceFactory>())));
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(ModelStencilDefinition::k_geometryUrlPropertyId, MikanVariantType::STRING)
			->setReadOnly());
	outDescriptors.push_back(std::make_shared<PropertyDescriptor>(ModelStencilDefinition::k_clientHoldoutPropertyId,
																  MikanVariantType::BOOL));
	// An eModelStencilCaptureKind, set by the capture stages
	outDescriptors.push_back(
		std::make_shared<PropertyDescriptor>(ModelStencilDefinition::k_captureKindPropertyId, MikanVariantType::INT)
			->setDefaultValue((int)eModelStencilCaptureKind::none)
			->setUIHidden()
			->setClientAPIHidden());
}

bool ModelStencilComponent::getPropertyValue(const std::string& propertyName, MikanVariant& outValue) const
{
	if (propertyName == ModelStencilDefinition::k_modelStencilObjPathPropertyId)
	{
		outValue= getModelStencilDefinition()->getModelPath();
		return true;
	}
	if (propertyName == ModelStencilDefinition::k_geometryUrlPropertyId)
	{
		outValue= ModelGeometryRequestHandler::makeGeometryUrl(eModelGeometryKind::stencil, getComponentId(),
															   m_modelResource ? m_modelResource->getGeometryETag()
																			   : std::string());
		return true;
	}
	if (propertyName == ModelStencilDefinition::k_clientHoldoutPropertyId)
	{
		outValue= getModelStencilDefinition()->getClientHoldout();
		return true;
	}
	if (propertyName == ModelStencilDefinition::k_captureKindPropertyId)
	{
		outValue= (int)getModelStencilDefinition()->getCaptureKind();
		return true;
	}

	return StencilComponent::getPropertyValue(propertyName, outValue);
}

bool ModelStencilComponent::setPropertyValue(const std::string& propertyName, const MikanVariant& inValue)
{
	if (propertyName == ModelStencilDefinition::k_modelStencilObjPathPropertyId)
	{
		const std::string fileString= inValue.getUtf8Value();
		const std::filesystem::path filePath(fileString);

		setModelPath(filePath);
		return true;
	}
	if (propertyName == ModelStencilDefinition::k_clientHoldoutPropertyId)
	{
		getModelStencilDefinition()->setClientHoldout(inValue.getBoolValue());
		return true;
	}
	if (propertyName == ModelStencilDefinition::k_captureKindPropertyId)
	{
		const int captureKind= inValue.getIntValue();
		if (captureKind < 0 || captureKind >= (int)eModelStencilCaptureKind::COUNT)
			return false;

		getModelStencilDefinition()->setCaptureKind((eModelStencilCaptureKind)captureKind);
		return true;
	}

	return StencilComponent::setPropertyValue(propertyName, inValue);
}

// -- IFunctionInterface ----
const std::string ModelStencilComponent::k_alignStencilFunctionId= "align_stencil";

void ModelStencilComponent::getFunctionDescriptors(std::vector<FunctionDescriptorConstPtr>& outDescriptors)
{
	StencilComponent::getFunctionDescriptors(outDescriptors);

	outDescriptors.push_back(std::make_shared<FunctionDescriptor>(k_alignStencilFunctionId, "Align Stencil"));
}

bool ModelStencilComponent::invokeFunction(const std::string& functionName)
{
	if (functionName == ModelStencilComponent::k_alignStencilFunctionId)
	{
		alignStencil();
		return true;
	}

	return StencilComponent::invokeFunction(functionName);
}

void ModelStencilComponent::alignStencil()
{
	AppStage* ownerAppStage= getOwnerEditorWindow()->getCurrentAppStage();

	ModalDialog_SelectCamera::selectCamera(
		ownerAppStage,
		[this](MikanCameraID cameraId)
		{
			// Show Anchor Triangulation Tool
			auto* stencilAligner= getOwnerEditorWindow()->pushAppStageOfType<AppStage_StencilAlignment>();
			if (stencilAligner)
			{
				CameraComponentPtr cameraComponent=
					getObjectSystemOfType<CameraObjectSystem>()->getTypedComponentById(cameraId);

				stencilAligner->setTargetStencil(getSelfPtr<ModelStencilComponent>());
				stencilAligner->setSourceCamera(cameraComponent);
			}
		});
}

// -- Lua Binding ----
void ModelStencilComponent::bindLuaFunctions(lua_State* L)
{
	luabridge::getGlobalNamespace(L)
		.deriveClass<ModelStencilComponent, StencilComponent>(ModelStencilComponent::k_componentClassName.c_str())
		.addProperty("modelPath", [](ModelStencilComponent* component) -> std::string
					 { return component->getModelStencilDefinition()->getModelPath().string(); })
		.addProperty(
			"clientHoldout", [](ModelStencilComponent* component) -> bool
			{ return component->getModelStencilDefinition()->getClientHoldout(); },
			[](ModelStencilComponent* component, bool bClientHoldout)
			{ component->getModelStencilDefinition()->setClientHoldout(bClientHoldout); })
		.addFunction("alignStencil", [](ModelStencilComponent* c) { c->alignStencil(); })
		.endClass();
}