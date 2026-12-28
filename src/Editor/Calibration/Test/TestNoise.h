// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <math.h>
#include <random>

// A sample of the unit normal distribution, built from the engine's raw output.
// std::normal_distribution gives each standard library its own sequence for a seed,
// so a test that draws through it runs on different noise on each platform.
inline double sample_unit_normal(std::mt19937& generator)
{
	// Two 32 bit draws mapped into (0, 1], then Box-Muller
	const double u1= (static_cast<double>(generator()) + 1.0) / 4294967296.0;
	const double u2= (static_cast<double>(generator()) + 1.0) / 4294967296.0;

	return sqrt(-2.0 * log(u1)) * cos(6.283185307179586 * u2);
}
