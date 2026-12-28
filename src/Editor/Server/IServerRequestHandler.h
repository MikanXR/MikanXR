// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "ObjectSystemConfigFwd.h"
#include "ProjectManager.h"

class MikanServer;
struct ClientRequest;
struct ClientResponse;

class IServerRequestHandler
{
public:
	IServerRequestHandler(class MikanServer* owner)
		: m_owner(owner)
	{
	}
	virtual ~IServerRequestHandler() {}

	virtual bool startup(class MainWindow* mainWindow)= 0;
	virtual void shutdown() {};

	double getServerTime() const;
	ProjectManagerPtr getProjectManager() const;
	ProjectConfigPtr getProjectConfig() const;
	template <class t_object_system_type>
	std::shared_ptr<t_object_system_type> getObjectSystemOfType() const
	{
		auto projectManager= getProjectManager();

		return projectManager ? projectManager->getSystemOfType<t_object_system_type>()
							  : std::shared_ptr<t_object_system_type>();
	}

protected:
	MikanServer* m_owner;
};