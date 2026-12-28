// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#include "MikanClientLanguageGen.h"

#include "Logger.h"

#include <cmath>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

// The documentation side of the client bindings. It writes no pages. It writes one JSON model
// of everything the reflection data knows about the protocol: each module's enums and structs,
// what kind of message a struct is, the response a request is answered with, and how the C# and
// TypeScript bindings spell each field. The reference renderer joins that model with the
// descriptions written in the C++ headers, which reflection does not carry.
//
// ordered_json keeps the keys in the order written here, so the file reads top down the way a
// declaration does and stays stable from run to run.
using ordered_json= nlohmann::ordered_json;

class MikanClientDocsGen : public MikanClientLanguageGen
{
public:
	MikanClientDocsGen(ClientCodeGenContext const& context)
		: MikanClientLanguageGen(context)
	{
	}

	// The model is one file, so a module only adds its entry here
	virtual bool generateModuleFile(ClientModulePtr const& module) override
	{
		ordered_json moduleJson;
		moduleJson["name"]= module->name;

		ordered_json enumsJson= ordered_json::array();
		for (rfk::Enum const* enumRef : module->enums)
		{
			enumsJson.push_back(describeEnum(*enumRef));
		}
		moduleJson["enums"]= enumsJson;

		ordered_json structsJson= ordered_json::array();
		for (rfk::Struct const* structRef : module->serializableStructs)
		{
			structsJson.push_back(describeStruct(*structRef));
		}
		moduleJson["structs"]= structsJson;

		m_modulesJson.push_back(moduleJson);

		return true;
	}

	virtual bool generateWholeOutputFiles() override
	{
		ordered_json modelJson;
		modelJson["schema_version"]= k_schemaVersion;
		modelJson["modules"]= m_modulesJson;

		std::filesystem::path modelPath= m_context.outputPath / "api-model.json";

		try
		{
			std::ofstream modelFile;
			openOutputFile(modelFile, modelPath);
			modelFile << modelJson.dump(1, '\t') << std::endl;
			modelFile.close();
		}
		catch (const std::exception&)
		{
			MIKAN_LOG_ERROR("MikanClientCodeGen") << "Failed to write docs model file: " << modelPath;
			return false;
		}

		return true;
	}

private:
	// Bumped when a key the renderer reads changes meaning or goes away
	static constexpr int k_schemaVersion= 1;

	static ordered_json describeEnum(rfk::Enum const& enumRef)
	{
		ordered_json valuesJson= ordered_json::array();
		enumRef.foreachEnumValue(
			[](rfk::EnumValue const& enumValue, void* userData) -> bool
			{
				auto* valuesJsonPtr= reinterpret_cast<ordered_json*>(userData);

				// Only enum values with a string property cross the wire, and that string is
				// the name the C# and TypeScript enums declare the value under
				auto const* property= enumValue.getProperty<Serialization::EnumStringValue>();
				if (property != nullptr)
				{
					ordered_json valueJson;
					valueJson["name"]= enumValue.getName();
					valueJson["wire_name"]= property->getValue();
					valueJson["value"]= enumValue.getValue();
					valuesJsonPtr->push_back(valueJson);
				}

				return true;
			},
			&valuesJson);

		ordered_json enumJson;
		enumJson["name"]= enumRef.getName();
		enumJson["values"]= valuesJson;

		return enumJson;
	}

	static ordered_json describeStruct(rfk::Struct const& structRef)
	{
		ordered_json structJson;
		structJson["name"]= structRef.getName();
		structJson["kind"]= getStructKind(structRef);
		// The envelope carries these three, so each runtime writes them by hand
		structJson["runtime_base"]= isRuntimeBaseStruct(structRef);

		ordered_json basesJson= ordered_json::array();
		structRef.foreachDirectParent(
			[](rfk::ParentStruct const& parentStruct, void* userData) -> bool
			{
				reinterpret_cast<ordered_json*>(userData)->push_back(parentStruct.getArchetype().getName());
				return true;
			},
			&basesJson);
		structJson["bases"]= basesJson;

		if (structJson["kind"] == "request" && !isRuntimeBaseStruct(structRef))
		{
			structJson["response_type"]= getResponseTypeForRequest(structRef);
		}

		if (auto const* names= structRef.getProperty<Serialization::ClientComponentNames>())
		{
			structJson["component_class_name"]= names->getComponentClassName();
			structJson["owner_system_name"]= names->getOwnerSystemName();
		}
		if (auto const* systemName= structRef.getProperty<Serialization::ClientSystemName>())
		{
			structJson["system_name"]= systemName->getSystemName();
		}

		// Defaults are read from a live default-constructed struct, as the bindings read them
		AllocatedInstance instance= tryAllocateStructInstance(structRef);

		ordered_json fieldsJson= ordered_json::array();
		for (rfk::Field const* field : Serialization::getStructFieldsInWireOrder(&structRef))
		{
			rfk::Type const& fieldType= field->getType();

			ordered_json fieldJson;
			fieldJson["name"]= field->getName();
			fieldJson["csharp_type"]= getCSharpTypeSpelling(fieldType);
			fieldJson["typescript_type"]= getTypeScriptTypeSpelling(fieldType);

			std::set<std::string> referencedTypes;
			collectReferencedTypes(fieldType, referencedTypes);
			fieldJson["referenced_types"]= referencedTypes;

			if (instance.isValid())
			{
				ordered_json defaultJson= readDefaultValue(fieldType, field->getConstPtrUnsafe(instance.rawPtr));
				if (!defaultJson.is_null())
				{
					fieldJson["default"]= defaultJson;
				}
			}

			fieldsJson.push_back(fieldJson);
		}
		structJson["fields"]= fieldsJson;

		return structJson;
	}

	static std::string getStructKind(rfk::Struct const& structRef)
	{
		std::string typeNameField= getTypeNameFieldForStruct(structRef);

		if (typeNameField == "requestTypeName")
			return "request";
		else if (typeNameField == "responseTypeName")
			return "response";
		else if (typeNameField == "eventTypeName")
			return "event";

		return "struct";
	}

	// The reflected structs and enums a type names, through any list or map it is wrapped in,
	// so the renderer can link a field to the types it holds
	static void collectReferencedTypes(rfk::Type const& type, std::set<std::string>& outTypeNames)
	{
		rfk::Archetype const* archetype= type.getArchetype();
		if (archetype == nullptr || type.isPointer())
			return;

		switch (archetype->getKind())
		{
		case rfk::EEntityKind::Struct:
		case rfk::EEntityKind::Enum:
			outTypeNames.insert(archetype->getName());
			break;
		case rfk::EEntityKind::Class:
		{
			rfk::Class const* classType= rfk::classCast(archetype);

			if (classType->getClassKind() == rfk::EClassKind::TemplateInstantiation)
			{
				const auto* instantiation= rfk::classTemplateInstantiationCast(classType);

				for (size_t i= 0; i < instantiation->getTemplateArgumentsCount(); ++i)
				{
					auto const& argument=
						static_cast<rfk::TypeTemplateArgument const&>(instantiation->getTemplateArgumentAt(i));

					collectReferencedTypes(argument.getType(), outTypeNames);
				}
			}
			else if (getValueStructType(type) != nullptr)
			{
				outTypeNames.insert(classType->getName());
			}
		}
		break;
		default:
			break;
		}
	}

	// The value a default-constructed struct holds in a field, as a JSON scalar. Null for
	// anything with no scalar to show: a struct, a container, a pointer, an array.
	static ordered_json readDefaultValue(rfk::Type const& type, void const* fieldPtr)
	{
		rfk::Archetype const* archetype= type.getArchetype();
		if (archetype == nullptr || type.isPointer() || type.isCArray())
			return nullptr;

		if (type == rfk::getType<std::string>())
		{
			return *reinterpret_cast<std::string const*>(fieldPtr);
		}
		else if (archetype->getKind() == rfk::EEntityKind::Enum)
		{
			rfk::EnumValue const* enumValue= readEnumFieldValue(*rfk::enumCast(archetype), fieldPtr);
			if (enumValue != nullptr)
			{
				auto const* property= enumValue->getProperty<Serialization::EnumStringValue>();

				return property != nullptr ? std::string(property->getValue()) : std::string(enumValue->getName());
			}
		}
		else if (archetype->getKind() == rfk::EEntityKind::FundamentalArchetype)
		{
			if (type == rfk::getType<bool>())
				return *reinterpret_cast<bool const*>(fieldPtr);
			else if (type == rfk::getType<uint8_t>())
				return *reinterpret_cast<uint8_t const*>(fieldPtr);
			else if (type == rfk::getType<int8_t>())
				return *reinterpret_cast<int8_t const*>(fieldPtr);
			else if (type == rfk::getType<uint16_t>())
				return *reinterpret_cast<uint16_t const*>(fieldPtr);
			else if (type == rfk::getType<int16_t>())
				return *reinterpret_cast<int16_t const*>(fieldPtr);
			else if (type == rfk::getType<uint32_t>())
				return *reinterpret_cast<uint32_t const*>(fieldPtr);
			else if (type == rfk::getType<int32_t>() || type == rfk::getType<int>())
				return *reinterpret_cast<int32_t const*>(fieldPtr);
			else if (type == rfk::getType<uint64_t>())
				return *reinterpret_cast<uint64_t const*>(fieldPtr);
			else if (type == rfk::getType<int64_t>())
				return *reinterpret_cast<int64_t const*>(fieldPtr);
			else if (type == rfk::getType<float>())
			{
				float value= *reinterpret_cast<float const*>(fieldPtr);
				if (std::isfinite(value))
					return value;
			}
			else if (type == rfk::getType<double>())
			{
				double value= *reinterpret_cast<double const*>(fieldPtr);
				if (std::isfinite(value))
					return value;
			}
		}

		return nullptr;
	}

	ordered_json m_modulesJson= ordered_json::array();
};

MikanClientLanguageGenPtr createDocsClientGen(ClientCodeGenContext const& context)
{
	return std::make_unique<MikanClientDocsGen>(context);
}
