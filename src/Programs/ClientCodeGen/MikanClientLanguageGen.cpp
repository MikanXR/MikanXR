// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanClientLanguageGen.h"

#include "ReflectionHandles.h"

#include <cstring>
#include <functional>
#include <map>
#include <set>

// Shared across every language generator. Each of these reads the reflection data; none of them
// decides how it is written out, which is the derived generator's business.

std::string MikanClientLanguageGen::getTypeNameFieldForStruct(rfk::Struct const& structRef)
{
	auto& mikanRequestClass= MikanRequest::staticGetArchetype();
	auto& mikanResponseClass= MikanResponse::staticGetArchetype();
	auto& mikanEventClass= MikanEvent::staticGetArchetype();

	if (structRef.getId() == mikanRequestClass.getId() || structRef.isSubclassOf(mikanRequestClass))
		return "requestTypeName";
	else if (structRef.getId() == mikanResponseClass.getId() || structRef.isSubclassOf(mikanResponseClass))
		return "responseTypeName";
	else if (structRef.getId() == mikanEventClass.getId() || structRef.isSubclassOf(mikanEventClass))
		return "eventTypeName";

	return "";
}

std::string MikanClientLanguageGen::getResponseTypeForRequest(rfk::Struct const& structRef)
{
	char const* responseTypeName= Serialization::getResponseTypeName(&structRef);

	return responseTypeName != nullptr ? responseTypeName : MikanResponse::staticGetArchetype().getName();
}

bool MikanClientLanguageGen::isRuntimeBaseStruct(rfk::Struct const& structRef)
{
	return structRef.getId() == MikanRequest::staticGetArchetype().getId()
		   || structRef.getId() == MikanResponse::staticGetArchetype().getId()
		   || structRef.getId() == MikanEvent::staticGetArchetype().getId();
}

void MikanClientLanguageGen::openOutputFile(std::ofstream& file, std::filesystem::path const& path)
{
	file.exceptions(std::ofstream::failbit | std::ofstream::badbit);
	file.open(path);
}

AllocatedInstance MikanClientLanguageGen::tryAllocateStructInstance(rfk::Struct const& structRef)
{
	AllocatedInstance result;

	auto& mikanEventClass= MikanEvent::staticGetArchetype();
	auto& mikanRequestClass= MikanRequest::staticGetArchetype();
	auto& mikanResponseClass= MikanResponse::staticGetArchetype();
	auto& polymorphicStructClass= Serialization::PolymorphicStruct::staticGetArchetype();

	if (structRef.getId() == mikanEventClass.getId() || structRef.isSubclassOf(mikanEventClass))
	{
		result.eventHolder= structRef.makeSharedInstance<MikanEvent>();
		result.rawPtr= result.eventHolder.get();
	}
	else if (structRef.getId() == mikanRequestClass.getId() || structRef.isSubclassOf(mikanRequestClass))
	{
		result.requestHolder= structRef.makeSharedInstance<MikanRequest>();
		result.rawPtr= result.requestHolder.get();
	}
	else if (structRef.getId() == mikanResponseClass.getId() || structRef.isSubclassOf(mikanResponseClass))
	{
		result.responseHolder= structRef.makeSharedInstance<MikanResponse>();
		result.rawPtr= result.responseHolder.get();
	}
	else if (structRef.getId() == polymorphicStructClass.getId() || structRef.isSubclassOf(polymorphicStructClass))
	{
		result.polymorphicHolder= structRef.makeSharedInstance<Serialization::PolymorphicStruct>();
		result.rawPtr= result.polymorphicHolder.get();
	}
	else
	{
		// A plain struct has no reflected base to ask makeSharedInstance for. Asking for a type
		// with no archetype skips its pointer adjustment, which a struct built as itself does not
		// need, and the control block still destroys the struct that was really made.
		struct UnreflectedStorage
		{
		};

		result.plainHolder= structRef.makeSharedInstance<UnreflectedStorage>();
		result.rawPtr= result.plainHolder.get();
	}

	return result;
}

rfk::Struct const* MikanClientLanguageGen::getValueStructType(rfk::Type const& type)
{
	rfk::Archetype const* archetype= type.getArchetype();
	if (archetype == nullptr || type.isPointer() || type.isCArray() || type == rfk::getType<std::string>())
		return nullptr;

	if (archetype->getKind() == rfk::EEntityKind::Struct)
	{
		return rfk::structCast(archetype);
	}
	else if (archetype->getKind() == rfk::EEntityKind::Class)
	{
		rfk::Class const* classType= rfk::classCast(archetype);
		std::string className= classType->getName();

		if (className != "String" && className != "PolymorphicObjectPtr"
			&& classType->getClassKind() != rfk::EClassKind::TemplateInstantiation)
		{
			return classType;
		}
	}

	return nullptr;
}

rfk::EnumValue const* MikanClientLanguageGen::readEnumFieldValue(rfk::Enum const& enumType, void const* fieldPtr)
{
	int64_t enumIntValue= 0;
	switch (enumType.getUnderlyingArchetype().getMemorySize())
	{
	case sizeof(int64_t):
		enumIntValue= *reinterpret_cast<int64_t const*>(fieldPtr);
		break;
	case sizeof(int32_t):
		enumIntValue= *reinterpret_cast<int32_t const*>(fieldPtr);
		break;
	case sizeof(int16_t):
		enumIntValue= *reinterpret_cast<int16_t const*>(fieldPtr);
		break;
	case sizeof(int8_t):
		enumIntValue= *reinterpret_cast<int8_t const*>(fieldPtr);
		break;
	}

	return enumType.getEnumValue(enumIntValue);
}

std::vector<rfk::Field const*> MikanClientLanguageGen::getFieldsDifferingFromDefault(rfk::Struct const& structType,
																					 void const* instancePtr)
{
	std::vector<rfk::Field const*> result;

	AllocatedInstance defaultInstance= tryAllocateStructInstance(structType);
	if (!defaultInstance.isValid())
		return result;

	for (rfk::Field const* field : Serialization::getStructFieldsInWireOrder(&structType))
	{
		rfk::Type const& fieldType= field->getType();
		rfk::Archetype const* archetype= fieldType.getArchetype();
		if (archetype == nullptr || fieldType.isPointer() || fieldType.isCArray())
			continue;

		void const* fieldPtr= field->getConstPtrUnsafe(instancePtr);
		void const* defaultPtr= field->getConstPtrUnsafe(defaultInstance.rawPtr);

		if (rfk::Struct const* nestedType= getValueStructType(fieldType))
		{
			if (!getFieldsDifferingFromDefault(*nestedType, fieldPtr).empty())
			{
				result.push_back(field);
			}
		}
		else if (archetype->getKind() == rfk::EEntityKind::Enum
				 || archetype->getKind() == rfk::EEntityKind::FundamentalArchetype)
		{
			if (memcmp(fieldPtr, defaultPtr, archetype->getMemorySize()) != 0)
			{
				result.push_back(field);
			}
		}
	}

	return result;
}

std::vector<rfk::Struct const*> MikanClientLanguageGen::sortStructsByInheritance(
	std::vector<rfk::Struct const*> const& structs) const
{
	std::vector<rfk::Struct const*> result;
	std::set<rfk::Struct const*> visited;
	std::set<rfk::Struct const*> visiting;

	// Build a map of struct name to struct pointer for quick lookup
	std::map<std::string, rfk::Struct const*> nameToStruct;
	for (rfk::Struct const* s : structs)
	{
		nameToStruct[s->getName()]= s;
	}

	// Context struct to pass to the foreachDirectParent callback
	struct VisitContext
	{
		std::map<std::string, rfk::Struct const*>* nameToStruct;
		std::function<void(rfk::Struct const*)>* visit;
	};

	// Recursive DFS function
	std::function<void(rfk::Struct const*)> visit= [&](rfk::Struct const* s)
	{
		if (visited.count(s))
			return;
		if (visiting.count(s))
			return; // Cycle detected, skip

		visiting.insert(s);

		// Visit all parent structs first (only those in the same module)
		VisitContext ctx= {&nameToStruct, &visit};
		s->foreachDirectParent(
			[](rfk::ParentStruct const& parentStruct, void* userData) -> bool
			{
				VisitContext* ctx= static_cast<VisitContext*>(userData);
				rfk::Struct const& parentArchetype= parentStruct.getArchetype();
				std::string parentName= parentArchetype.getName();

				// Check if parent is in our list of structs to sort
				auto it= ctx->nameToStruct->find(parentName);
				if (it != ctx->nameToStruct->end())
				{
					(*ctx->visit)(it->second);
				}

				return true;
			},
			&ctx);

		visiting.erase(s);
		visited.insert(s);
		result.push_back(s);
	};

	// Visit all structs
	for (rfk::Struct const* s : structs)
	{
		visit(s);
	}

	return result;
}

std::string MikanClientLanguageGen::findModuleForType(std::string const& typeName) const
{
	// Special case: PolymorphicObject and PolymorphicStruct are imported from parent module
	if (typeName == "PolymorphicObject" || typeName == "PolymorphicStruct")
	{
		return "../PolymorphicObject";
	}

	// So are the request, response and event bases, which the runtime writes by hand
	if (typeName == MikanRequest::staticGetArchetype().getName()
		|| typeName == MikanResponse::staticGetArchetype().getName()
		|| typeName == MikanEvent::staticGetArchetype().getName())
	{
		return "../MikanAPITypes";
	}

	if (!m_context.database)
		return "";

	// Search through all modules to find which one contains this type
	for (const auto& modulePair : m_context.database->modules)
	{
		const ClientModulePtr& module= modulePair.second;

		// Check enums
		for (const rfk::Enum* enumPtr : module->enums)
		{
			if (enumPtr->getName() == typeName)
			{
				return module->name;
			}
		}

		// Check structs
		for (const rfk::Struct* structPtr : module->serializableStructs)
		{
			if (structPtr->getName() == typeName)
			{
				return module->name;
			}
		}
	}

	return "";
}
