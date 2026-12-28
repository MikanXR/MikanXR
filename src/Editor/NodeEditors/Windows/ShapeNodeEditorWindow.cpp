// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "App.h"
#include "AssetReference.h"
#include "Logger.h"
#include "MkGuiDrawUtils.h"
#include "ShapeComponent.h"
#include "ShapeNodeEditorWindow.h"
#include "PathUtils.h"

#include "Graphs/ShapeNodeGraph.h"
#include "Graphs/NodeEvaluator.h"

ShapeNodeEditorWindow::ShapeNodeEditorWindow(App* ownerApp)
	: NodeEditorWindow(ownerApp)
{
}

// -- IEditorWindow ----
bool ShapeNodeEditorWindow::startup()
{
	if (!NodeEditorWindow::startup())
	{
		return false;
	}

	return true;
}

bool ShapeNodeEditorWindow::bindShapeComponent(ShapeComponentPtr shapeComponent)
{
	assert(shapeComponent);
	m_shapeComponent= shapeComponent;

	// Follow the graph file the shape names while bound to it
	m_shapeComponent->OnShapeGraphPathSet+= MakeDelegate(this, &ShapeNodeEditorWindow::onShapeGraphPathSet);

	// Load the graph from the asset path on the shape component (if any)
	auto graphAssetPath= m_shapeComponent->getShapeComponentDefinition()->getShapeGraphPath();
	const bool bGraphLoaded= !graphAssetPath.empty() && loadGraph(graphAssetPath);

	// A shape with no graph, or one whose file does not load, starts on an empty
	// graph with no path, rather than on the graph another shape left in the
	// window, whose file a save would otherwise overwrite
	if (!bGraphLoaded && m_editorState.nodeGraph)
	{
		showEmptyGraph();
	}

	// Create a new graph if none was loaded
	if (!m_editorState.nodeGraph)
	{
		newGraph();
	}

	// Tell the new node graph about the shape component it's bound to
	auto shapeNodeGraph= std::static_pointer_cast<ShapeNodeGraph>(m_editorState.nodeGraph);
	shapeNodeGraph->bindToShapeComponent(m_shapeComponent);

	// Tell the shape component about the node graph it's bound to
	m_shapeComponent->setEditorShapeNodeGraph(shapeNodeGraph);

	return bGraphLoaded || graphAssetPath.empty();
}

void ShapeNodeEditorWindow::unbindShapeComponent()
{
	if (m_shapeComponent)
	{
		m_shapeComponent->OnShapeGraphPathSet-= MakeDelegate(this, &ShapeNodeEditorWindow::onShapeGraphPathSet);
		m_bBoundGraphFollowPending= false;
		m_shapeComponent->setEditorShapeNodeGraph(nullptr);
		m_shapeComponent= nullptr;
	}
}

bool ShapeNodeEditorWindow::openShapeComponent(ShapeComponentPtr shapeComponent)
{
	if (m_shapeComponent == shapeComponent)
	{
		return true;
	}

	unbindShapeComponent();
	return bindShapeComponent(shapeComponent);
}

bool ShapeNodeEditorWindow::openGraphFile(const std::filesystem::path& graphPath)
{
	// A failed load keeps the graph and shape the window already shows. A window
	// that has none yet gets an empty graph, since the editor always draws one.
	if (!loadGraph(graphPath))
	{
		if (!m_editorState.nodeGraph)
		{
			newGraph();
		}
		return false;
	}

	unbindShapeComponent();
	return true;
}

void ShapeNodeEditorWindow::onGraphRestored()
{
	if (m_shapeComponent == nullptr)
	{
		return;
	}

	// Rebind the rebuilt graph instance so the shape component evaluates it
	auto shapeNodeGraph= std::static_pointer_cast<ShapeNodeGraph>(m_editorState.nodeGraph);
	shapeNodeGraph->bindToShapeComponent(m_shapeComponent);
	m_shapeComponent->setEditorShapeNodeGraph(shapeNodeGraph);
}

bool ShapeNodeEditorWindow::getBoundGraphPath(std::filesystem::path& outPath) const
{
	if (m_shapeComponent == nullptr)
	{
		return false;
	}

	outPath= m_shapeComponent->getShapeComponentDefinition()->getShapeGraphPath();
	return true;
}

void ShapeNodeEditorWindow::onShapeGraphPathSet() { requestBoundGraphFollow(); }

void ShapeNodeEditorWindow::update(float deltaSeconds)
{
	// A shape disposed under the window (a project unload) is let go, and the
	// window keeps the graph it shows
	if (m_shapeComponent != nullptr && m_shapeComponent->getWasDisposed())
	{
		unbindShapeComponent();
	}

	m_lastNodeEvalErrors.clear();

	if (m_shapeComponent != nullptr)
	{
		m_lastNodeEvalErrors= m_shapeComponent->getLastNodeEvalErrors();
	}

	NodeEditorWindow::update(deltaSeconds);
}

void ShapeNodeEditorWindow::shutdown()
{
	// Tell the shape component to free the editor shape node graph
	unbindShapeComponent();

	NodeEditorWindow::shutdown();
}

// -- NodeEditorWindow ----
NodeGraphFactoryPtr ShapeNodeEditorWindow::getNodeGraphFactory() const
{
	return std::make_shared<ShapeNodeGraphFactory>();
}

bool ShapeNodeEditorWindow::saveGraph(bool bShowFileDialog)
{
	if (NodeEditorWindow::saveGraph(bShowFileDialog))
	{
		// A graph opened on its own has no shape to follow the saved path. The
		// window already shows the file it hands the shape.
		if (m_shapeComponent)
		{
			m_bSavingBoundGraphPath= true;
			m_shapeComponent->setShapeGraphAssetPath(m_editorState.nodeGraphPath);
			m_bSavingBoundGraphPath= false;
		}
		return true;
	}

	return false;
}

void ShapeNodeEditorWindow::handleGraphVariablesDragDrop(const NodeEditorState& editorState)
{
	// The window may hold no graph for a frame after a failed open
	if (!getNodeGraph())
	{
		return;
	}

	std::vector<AssetReferenceFactoryPtr> validAssetRefFactories=
		getNodeGraph()->editorGetValidAssetRefFactories(editorState);
	for (auto factory : validAssetRefFactories)
	{
		if (auto assetRef= MkGui::receiveTypedDragDropPayload<AssetReference>(factory->getAssetRefClassName()))
		{
			// The payload carries the project catalog's instance, while graph
			// properties bind to the graph's own reference by index
			AssetReferencePtr graphAssetRef=
				getNodeGraph()->findOrAddAssetReference(assetRef->getClassName(), assetRef->getInternalAssetPath());
			if (graphAssetRef)
			{
				graphAssetRef->editorHandleGraphVariablesDragDrop(editorState);
			}
			return;
		}
	}
}

void ShapeNodeEditorWindow::handleMainFrameDragDrop(const NodeEditorState& editorState)
{
	// The window may hold no graph for a frame after a failed open
	if (!getNodeGraph())
	{
		return;
	}

	std::vector<GraphPropertyFactoryPtr> validPropertyFactories=
		getNodeGraph()->editorGetValidPropertyFactories(editorState);
	for (auto factory : validPropertyFactories)
	{
		if (auto property= MkGui::receiveTypedDragDropPayload<GraphProperty>(factory->getGraphPropertyClassName()))
		{
			property->editorHandleMainFrameDragDrop(editorState);
			return;
		}
	}

	std::vector<AssetReferenceFactoryPtr> validAssetRefFactories=
		getNodeGraph()->editorGetValidAssetRefFactories(editorState);
	for (auto factory : validAssetRefFactories)
	{
		if (auto assetRef= MkGui::receiveTypedDragDropPayload<AssetReference>(factory->getAssetRefClassName()))
		{
			// The payload carries the project catalog's instance, while graph
			// properties bind to the graph's own reference by index
			AssetReferencePtr graphAssetRef=
				getNodeGraph()->findOrAddAssetReference(assetRef->getClassName(), assetRef->getInternalAssetPath());
			if (graphAssetRef)
			{
				graphAssetRef->editorHandleMainFrameDragDrop(editorState);
			}
			return;
		}
	}
}

std::filesystem::path ShapeNodeEditorWindow::getDefaultGraphDirectory() const
{
	return PathUtils::getProjectDirectory() / "shapes";
}
