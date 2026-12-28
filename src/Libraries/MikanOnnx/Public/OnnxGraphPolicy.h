// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <string>

// Which graphs are given to the platform's GPU execution provider
namespace OnnxGraphPolicy
{
/// Whether a model's graph runs on the platform's GPU provider when its caller prefers the
/// GPU. The model is named by its family ("marigold", "moge2", "sam2") and the graph by its
/// file name. True for every graph under DirectML and CUDA. Under CoreML it is true only
/// for the graphs measured to run faster there than on the CPU, since the others are
/// slower, fail as they run, or end the process as they are built.
bool usesGpuProvider(const std::string& modelFamily, const std::string& graphFileName);
}; // namespace OnnxGraphPolicy
