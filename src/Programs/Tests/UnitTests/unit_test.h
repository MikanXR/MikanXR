// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

/* Performance measurement structures and functions */
#pragma once

#include <stdio.h>

#include <set>
#include <string>

//-- types ----
// Which modules a run executes: every module when no names are selected. A list run prints
// each module's name and executes none. A run records the modules it reached, so a selected
// name no module carries can be reported.
struct UnitTestModuleFilter
{
	std::set<std::string> selectedNames;
	std::set<std::string> reachedNames;
	bool bListOnly= false;
};

inline UnitTestModuleFilter g_unitTestModuleFilter;

//-- functions ----
// Records that the run reached the named module, and returns whether the module runs
inline bool unitTestModuleSelected(const char* moduleName)
{
	UnitTestModuleFilter& filter= g_unitTestModuleFilter;
	filter.reachedNames.insert(moduleName);

	if (filter.bListOnly)
	{
		fprintf(stdout, "%s\n", moduleName);
		return false;
	}

	return filter.selectedNames.empty() || filter.selectedNames.count(moduleName) > 0;
}

// Prints a failed check's expression with its file and line, and returns the condition
inline bool unitTestCheck(bool bCondition, const char* expression, const char* filePath, int line)
{
	if (!bCondition)
	{
		const char* fileName= filePath;
		for (const char* cursor= filePath; *cursor != '\0'; ++cursor)
		{
			if (*cursor == '/' || *cursor == '\\')
			{
				fileName= cursor + 1;
			}
		}

		fprintf(stdout, "      failed: %s (%s:%d)\n", expression, fileName, line);
	}

	return bCondition;
}

//-- macros ----
#define UNIT_TEST_SUITE_BEGIN()                                                                                        \
	bool success= true;                                                                                                \
	fprintf(stdout, "Running Unit Tests.\n");

#define UNIT_TEST_SUITE_CALL_CPP_MODULE(method)                                                                        \
	bool method();                                                                                                     \
	success&= method();

#define UNIT_TEST_SUITE_DECLARE_C_MODULE(method)                                                                       \
	extern "C"                                                                                                         \
	{                                                                                                                  \
		bool method();                                                                                                 \
	};

#define UNIT_TEST_SUITE_CALL_C_MODULE(method) success&= method();

#define UNIT_TEST_SUITE_END()                                                                                          \
	if (success)                                                                                                       \
	{                                                                                                                  \
		fprintf(stdout, "All Unit Tests Passed.\n");                                                                   \
	}                                                                                                                  \
	else                                                                                                               \
	{                                                                                                                  \
		fprintf(stdout, "Some Unit Tests Failed!.\n");                                                                 \
	}

#define UNIT_TEST_MODULE_BEGIN(name)                                                                                   \
	if (!unitTestModuleSelected(name))                                                                                 \
	{                                                                                                                  \
		return true;                                                                                                   \
	}                                                                                                                  \
	bool success= true;                                                                                                \
	const char* __module_name= name;                                                                                   \
	fprintf(stdout, "[%s]\n", __module_name);

#define UNIT_TEST_MODULE_CALL_TEST(method)                                                                             \
	bool method();                                                                                                     \
	success&= method();

#define UNIT_TEST_MODULE_END()                                                                                         \
	fprintf(stdout, "  %s module - %s\n", __module_name, success ? "PASSED" : "FAILED");                               \
	return success;

#define UNIT_TEST_BEGIN(name)                                                                                          \
	const char* __test_name= name;                                                                                     \
	bool success= true;

// A check that reports where it failed: success&= UNIT_TEST_CHECK(expr);
#define UNIT_TEST_CHECK(expr) unitTestCheck(static_cast<bool>(expr), #expr, __FILE__, __LINE__)

#define UNIT_TEST_COMPLETE()                                                                                           \
	fprintf(stdout, "    %s - %s\n", __test_name, success ? "PASSED" : "FAILED");                                      \
	return success;\
