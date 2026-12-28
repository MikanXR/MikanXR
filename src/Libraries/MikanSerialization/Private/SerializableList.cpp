// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#include "SerializableList.h"
#include "SerializableList.rfks.h"

#include <limits>

namespace Serialization
{
void* allocateContainerStorage(std::size_t count, std::size_t elementSize)
{
	if (elementSize != 0 && count > std::numeric_limits<std::size_t>::max() / elementSize)
		throw std::bad_array_new_length();

	return ::operator new(count * elementSize);
}

void freeContainerStorage(void* storage) noexcept { ::operator delete(storage); }
} // namespace Serialization
