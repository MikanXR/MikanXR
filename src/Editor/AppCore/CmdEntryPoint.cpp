// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

//-- includes -----
#include "CmdApp.h"
#include "DiscreteGpuPreference.h"
#include "MikanProfiler.h"
#include "ThreadUtils.h"

MIKAN_REQUEST_DISCRETE_GPU()

//-- entry point -----
int main(int argc, char* argv[])
{
	MIKAN_PROFILE_STARTUP();
	ThreadUtils::initMainThreadId();

	int result;
	{
		CmdApp app;
		result= app.exec(argc, argv);
	}

	MIKAN_PROFILE_SHUTDOWN();
	return result;
}
