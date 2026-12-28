// SPDX-AI-Disclosure: ai-assisted
// SPDX-AI-Provider: Anthropic

#pragma once

#include "SerializationExport.h"

#ifdef SERIALIZATION_REFLECTION_ENABLED
#include "SerializableMap.rfkh.h"
#endif

#include "SerializableList.h"

#include <memory>
#include <utility>
#include <cstddef>

namespace Serialization NAMESPACE()
{
class SERIALIZATION_API CLASS() IMapConstEnumerator
{
public:
	virtual ~IMapConstEnumerator()= default;

	virtual void reset()= 0;
	virtual bool isValid() const= 0;
	virtual void next()= 0;
	virtual const void* getKeyRaw() const= 0;
	virtual const void* getValueRaw() const= 0;

#ifdef SERIALIZATION_REFLECTION_ENABLED
	Serialization_IMapConstEnumerator_GENERATED
#endif
};

class SERIALIZATION_API CLASS() IMapEnumerator
{
public:
	virtual ~IMapEnumerator()= default;

	virtual void reset()= 0;
	virtual bool isValid() const= 0;
	virtual void next()= 0;
	virtual void* getKeyRaw()= 0;
	virtual void* getValueRaw()= 0;

#ifdef SERIALIZATION_REFLECTION_ENABLED
	Serialization_IMapEnumerator_GENERATED
#endif
};

template <typename t_key, typename t_value>
class Map;

// C4251: MapConstEnumerator, MapEnumerator, and Map members are all primitive types
// (pointer + size_t), layout-safe across DLL boundaries — false positive for these
// custom containers.
#pragma warning(push)
#pragma warning(disable : 4251)

// MapConstEnumerator uses an index into the flat entry array.
// Layout: {const Map*, size_t} = 16 bytes on x64, identical Debug/Release.
template <typename t_key, typename t_value>
class CLASS() MapConstEnumerator : public IMapConstEnumerator
{
public:
	MapConstEnumerator(const Map<t_key, t_value>& map)
		: m_map(&map)
		, m_index(0)
	{
	}

	virtual void reset() override { m_index= 0; }

	virtual bool isValid() const override { return m_index < m_map->size(); }

	virtual void next() override
	{
		if (isValid())
			++m_index;
	}

	virtual const void* getKeyRaw() const override
	{
		const auto* entry= m_map->getEntryAt(m_index);
		return entry ? &entry->key : nullptr;
	}

	virtual const void* getValueRaw() const override
	{
		const auto* entry= m_map->getEntryAt(m_index);
		return entry ? &entry->value : nullptr;
	}

#ifdef SERIALIZATION_REFLECTION_ENABLED
Serialization_MapConstEnumerator_GENERATED
#endif

	private : const Map<t_key, t_value>* m_map;
	std::size_t m_index;
};

// MapEnumerator uses an index into the flat entry array.
// Layout: {Map*, size_t} = 16 bytes on x64, identical Debug/Release.
template <typename t_key, typename t_value>
class CLASS() MapEnumerator : public IMapEnumerator
{
public:
	MapEnumerator(Map<t_key, t_value>& map)
		: m_map(&map)
		, m_index(0)
	{
	}

	virtual void reset() override { m_index= 0; }

	virtual bool isValid() const override { return m_index < m_map->size(); }

	virtual void next() override
	{
		if (isValid())
			++m_index;
	}

	virtual void* getKeyRaw() override
	{
		auto* entry= m_map->getEntryAtMutable(m_index);
		return entry ? (void*)&entry->key : nullptr;
	}

	virtual void* getValueRaw() override
	{
		auto* entry= m_map->getEntryAtMutable(m_index);
		return entry ? (void*)&entry->value : nullptr;
	}

#ifdef SERIALIZATION_REFLECTION_ENABLED
Serialization_MapEnumerator_GENERATED
#endif

	private : Map<t_key, t_value>* m_map;
	std::size_t m_index;
};

// Map<K,V> keeps its entries in a List<Entry>: {Entry*, size_t, size_t} = 24 bytes on x64,
// identical in Debug and Release builds (no std::map _Container_proxy overhead). The entry
// buffer is List storage, owned by MikanSerialization, so a Map is safe to fill, copy and
// destroy across DLL boundaries built with different MSVC CRT configurations.
// Entry order matches insertion order; lookup is O(n) linear scan (suitable for small maps).
template <typename t_key, typename t_value>
class CLASS() Map
{
public:
	struct Entry
	{
		t_key key= {};
		t_value value;
	};

	METHOD() void clear() noexcept { m_entries.clear(); }

	METHOD() std::size_t size() const noexcept { return m_entries.size(); }

	METHOD() std::shared_ptr<IMapEnumerator> getEnumerator()
	{
		return std::make_shared<MapEnumerator<t_key, t_value>>(*this);
	}

	METHOD() std::shared_ptr<IMapConstEnumerator> getConstEnumerator() const
	{
		return std::make_shared<MapConstEnumerator<t_key, t_value>>(*this);
	}

	METHOD() const void* getOrAddRawValueMutable(const t_key& key) { return &findOrAdd(key); }

	METHOD() const void* getRawValue(const t_key& key) const { return findValue(key); }

	METHOD() void* getRawValueMutable(const t_key& key) { return const_cast<void*>(getRawValue(key)); }

	t_value& operator[](const t_key& key) { return findOrAdd(key); }

	void insert(std::pair<t_key, t_value> pair)
	{
		const std::size_t idx= findIndex(pair.first);
		if (idx < m_entries.size())
		{
			m_entries[idx].value= std::move(pair.second);
		}
		else
		{
			m_entries.push_back(Entry{std::move(pair.first), std::move(pair.second)});
		}
	}

	// Entry access for iterating and for MapEnumerator
	const Entry* getEntryAt(std::size_t index) const { return index < m_entries.size() ? &m_entries[index] : nullptr; }

	Entry* getEntryAtMutable(std::size_t index) { return index < m_entries.size() ? &m_entries[index] : nullptr; }

	// Range iteration (for range-based for and DLL-internal copy loops)
	Entry* begin() noexcept { return m_entries.begin(); }
	const Entry* begin() const noexcept { return m_entries.begin(); }
	Entry* end() noexcept { return m_entries.end(); }
	const Entry* end() const noexcept { return m_entries.end(); }

	// Typed find — returns pointer to value or nullptr if not found.
	// Replaces std::map::find() for callers that need a typed result.
	const t_value* findValue(const t_key& key) const
	{
		const std::size_t idx= findIndex(key);
		return idx < m_entries.size() ? &m_entries[idx].value : nullptr;
	}

	t_value* findValueMutable(const t_key& key)
	{
		const std::size_t idx= findIndex(key);
		return idx < m_entries.size() ? &m_entries[idx].value : nullptr;
	}

	bool contains(const t_key& key) const { return findIndex(key) < m_entries.size(); }

	bool empty() const noexcept { return m_entries.empty(); }

#ifdef SERIALIZATION_REFLECTION_ENABLED
Serialization_Map_GENERATED
#endif

	private : std::size_t
			  findIndex(const t_key& key) const
	{
		for (std::size_t i= 0; i < m_entries.size(); ++i)
		{
			if (m_entries[i].key == key)
				return i;
		}
		return m_entries.size();
	}

	// A new entry's value is value-initialized (zero for arithmetic types).
	t_value& findOrAdd(const t_key& key)
	{
		const std::size_t idx= findIndex(key);
		if (idx < m_entries.size())
			return m_entries[idx].value;

		Entry entry{};
		entry.key= key;
		m_entries.push_back(entry);
		return m_entries[m_entries.size() - 1].value;
	}

	List<Entry> m_entries;
};
#pragma warning(pop)
}; // namespace Serialization

#ifdef SERIALIZATION_REFLECTION_ENABLED
File_SerializableMap_GENERATED
#endif
