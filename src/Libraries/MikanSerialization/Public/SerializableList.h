// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "SerializationExport.h"

#ifdef SERIALIZATION_REFLECTION_ENABLED
#include "SerializableList.rfkh.h"
#endif

#include <initializer_list>
#include <new>
#include <utility>
#include <cstddef>

namespace Serialization NAMESPACE()
{
// The storage of every List and Map buffer. Both live in MikanSerialization, so a buffer is
// allocated and freed on that DLL's heap whichever module instantiates the container template.
// allocateContainerStorage throws std::bad_array_new_length when count * elementSize overflows
// and std::bad_alloc when the heap is exhausted. freeContainerStorage accepts nullptr.
SERIALIZATION_API void* allocateContainerStorage(std::size_t count, std::size_t elementSize);
SERIALIZATION_API void freeContainerStorage(void* storage) noexcept;

// C4251: List<T> members are all primitive types (pointer + size_t), layout-safe
// across DLL boundaries — the warning is a false positive for this custom container.
#pragma warning(push)
#pragma warning(disable : 4251)
// List<T> uses a plain flat-array layout: {T*, size_t, size_t} = 24 bytes on x64,
// identical in Debug and Release builds (no std::vector _Container_proxy overhead).
// The buffer comes from allocateContainerStorage and returns through freeContainerStorage,
// and the elements in [0, size) are constructed in place and destroyed by explicit destructor
// calls. No new[] or delete[] runs in the instantiating module, so a client built against
// another MSVC CRT configuration than the SDK DLLs can fill, copy and destroy a List the DLLs
// also copy and destroy.
template <class T>
class CLASS() List
{
public:
	List() noexcept
		: m_data(nullptr)
		, m_size(0)
		, m_capacity(0)
	{
	}

	List(std::initializer_list<T> init)
		: m_data(copyToNewStorage(init.begin(), init.size()))
		, m_size(init.size())
		, m_capacity(init.size())
	{
	}

	List(const List& other)
		: m_data(copyToNewStorage(other.m_data, other.m_size))
		, m_size(other.m_size)
		, m_capacity(other.m_size)
	{
	}

	List(List&& other) noexcept
		: m_data(other.m_data)
		, m_size(other.m_size)
		, m_capacity(other.m_capacity)
	{
		other.m_data= nullptr;
		other.m_size= 0;
		other.m_capacity= 0;
	}

	~List() { releaseStorage(); }

	List& operator=(const List& other)
	{
		if (this != &other)
			assign(other.m_data, other.m_data + other.m_size);
		return *this;
	}

	List& operator=(List&& other) noexcept
	{
		if (this != &other)
		{
			releaseStorage();
			m_data= other.m_data;
			m_size= other.m_size;
			m_capacity= other.m_capacity;
			other.m_data= nullptr;
			other.m_size= 0;
			other.m_capacity= 0;
		}
		return *this;
	}

	METHOD() std::size_t size() const noexcept { return m_size; }

	// Elements added by growing are value-initialized (zero for arithmetic types), as
	// std::vector<T>::resize does. Elements removed by shrinking are destroyed.
	METHOD() void resize(const std::size_t& newSize) noexcept
	{
		if (newSize > m_capacity)
			reserve(newSize);
		while (m_size < newSize)
		{
			::new (static_cast<void*>(m_data + m_size)) T();
			++m_size;
		}
		destroyFrom(newSize);
	}

	METHOD() const void* getRawElement(const std::size_t& index) const
	{
		if (index < m_size)
			return &m_data[index];
		return nullptr;
	}

	METHOD() void* getRawElementMutable(const std::size_t& index) { return const_cast<void*>(getRawElement(index)); }

	void push_back(const T& value)
	{
		if (m_size == m_capacity)
		{
			// value may be an element of this list, which growing moves away
			T valueCopy(value);
			reserve(m_capacity == 0 ? 4 : m_capacity * 2);
			::new (static_cast<void*>(m_data + m_size)) T(std::move(valueCopy));
		}
		else
		{
			::new (static_cast<void*>(m_data + m_size)) T(value);
		}
		++m_size;
	}

	T& operator[](std::size_t index) { return m_data[index]; }
	const T& operator[](std::size_t index) const { return m_data[index]; }

	T* begin() noexcept { return m_data; }
	const T* begin() const noexcept { return m_data; }
	T* end() noexcept { return m_data + m_size; }
	const T* end() const noexcept { return m_data + m_size; }
	T* data() noexcept { return m_data; }
	const T* data() const noexcept { return m_data; }

	void clear() noexcept { destroyFrom(0); }

	void assign(const T* first, const T* last)
	{
		const std::size_t count= static_cast<std::size_t>(last - first);
		if (count > m_capacity)
		{
			// Copied before the old buffer is released, so [first, last) may lie inside it
			T* newData= copyToNewStorage(first, count);
			releaseStorage();
			m_data= newData;
			m_size= count;
			m_capacity= count;
			return;
		}

		const std::size_t assignedCount= count < m_size ? count : m_size;
		for (std::size_t i= 0; i < assignedCount; ++i)
			m_data[i]= first[i];
		while (m_size < count)
		{
			::new (static_cast<void*>(m_data + m_size)) T(first[m_size]);
			++m_size;
		}
		destroyFrom(count);
	}

	bool empty() const noexcept { return m_size == 0; }

#ifdef SERIALIZATION_REFLECTION_ENABLED
Serialization_List_GENERATED
#endif

	private :
	// Owns a buffer and the elements constructed at its front until release, so a throwing
	// element constructor frees what was built so far without needing exception handling.
	struct StorageGuard
	{
		T* data;
		std::size_t constructedCount;

		explicit StorageGuard(T* inData) noexcept
			: data(inData)
			, constructedCount(0)
		{
		}

		StorageGuard(const StorageGuard&)= delete;
		StorageGuard& operator=(const StorageGuard&)= delete;

		~StorageGuard()
		{
			if (data != nullptr)
			{
				destroyElements(data, constructedCount);
				freeContainerStorage(data);
			}
		}

		T* release() noexcept
		{
			T* result= data;
			data= nullptr;
			return result;
		}
	};

	static T* allocateElements(std::size_t capacity)
	{
		static_assert(alignof(T) <= __STDCPP_DEFAULT_NEW_ALIGNMENT__,
					  "allocateContainerStorage only guarantees the default new alignment");
		return static_cast<T*>(allocateContainerStorage(capacity, sizeof(T)));
	}

	static void destroyElements(T* elements, std::size_t count) noexcept
	{
		while (count > 0)
		{
			--count;
			elements[count].~T();
		}
	}

	static T* copyToNewStorage(const T* source, std::size_t count)
	{
		if (count == 0)
			return nullptr;

		StorageGuard guard(allocateElements(count));
		for (; guard.constructedCount < count; ++guard.constructedCount)
			::new (static_cast<void*>(guard.data + guard.constructedCount)) T(source[guard.constructedCount]);
		return guard.release();
	}

	// Moves the elements to a buffer of newCapacity. When T's move constructor may throw the
	// elements are copied, so a throw leaves the list unchanged.
	void reserve(std::size_t newCapacity)
	{
		if (newCapacity <= m_capacity)
			return;

		StorageGuard guard(allocateElements(newCapacity));
		for (; guard.constructedCount < m_size; ++guard.constructedCount)
		{
			::new (static_cast<void*>(guard.data + guard.constructedCount))
				T(std::move_if_noexcept(m_data[guard.constructedCount]));
		}

		destroyElements(m_data, m_size);
		freeContainerStorage(m_data);
		m_data= guard.release();
		m_capacity= newCapacity;
	}

	// Destroys the elements at and past newSize, keeping the capacity.
	void destroyFrom(std::size_t newSize) noexcept
	{
		while (m_size > newSize)
		{
			--m_size;
			m_data[m_size].~T();
		}
	}

	void releaseStorage() noexcept
	{
		destroyElements(m_data, m_size);
		freeContainerStorage(m_data);
		m_data= nullptr;
		m_size= 0;
		m_capacity= 0;
	}

	T* m_data;
	std::size_t m_size;
	std::size_t m_capacity;
};
#pragma warning(pop)
}; // namespace Serialization

#ifdef SERIALIZATION_REFLECTION_ENABLED
File_SerializableList_GENERATED
#endif
