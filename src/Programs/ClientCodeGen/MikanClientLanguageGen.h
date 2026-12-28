// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include "CodeGenDatabase.h"

#include "MikanAPI.h"
#include "SerializableObjectPtr.h"
#include "SerializationVisitor.h"

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

// -- Client language generators -----
// One target language's emitters live in their own file behind this base class, so the app that
// owns them neither names a language nor branches on one, and a new language is a file rather
// than another arm of each dispatch. The base carries what every language needs from the
// reflection data; how any of it turns into source text belongs to the derived generator.

// What a generator reads from the app that owns it. The app owns both and outlives the
// generator, so this is held by value but the database by pointer.
struct ClientCodeGenContext
{
	// Absolute, already emptied and recreated by the app
	std::filesystem::path outputPath;
	CodeGenDatabase const* database= nullptr;
};

// Holds a live default-constructed instance of a struct so a generator can read actual field
// default values. One of the holders keeps the shared_ptr alive; rawPtr points into the same
// allocation.
struct AllocatedInstance
{
	void* rawPtr= nullptr;
	std::shared_ptr<MikanEvent> eventHolder;
	std::shared_ptr<MikanRequest> requestHolder;
	std::shared_ptr<MikanResponse> responseHolder;
	std::shared_ptr<Serialization::PolymorphicStruct> polymorphicHolder;
	// A struct with none of the bases above
	std::shared_ptr<void> plainHolder;

	bool isValid() const { return rawPtr != nullptr; }
};

class MikanClientLanguageGen
{
public:
	MikanClientLanguageGen(ClientCodeGenContext const& context)
		: m_context(context)
	{
	}
	virtual ~MikanClientLanguageGen()= default;

	// Emit the one source file that carries this module's entities.
	virtual bool generateModuleFile(ClientModulePtr const& module)= 0;

	// Emit the files that describe the whole output rather than one module: barrels,
	// registries, a package marker. A language with none keeps this default.
	virtual bool generateWholeOutputFiles() { return true; }

protected:
	// The name of the field a request, response or event stamps its wire type name into, or an
	// empty string for every other struct.
	static std::string getTypeNameFieldForStruct(rfk::Struct const& structRef);

	// The name of the response struct a request is answered with: the one its ResponseType
	// property names, or MikanResponse when it carries none
	static std::string getResponseTypeForRequest(rfk::Struct const& structRef);

	// True for MikanRequest, MikanResponse and MikanEvent. The envelope carries their members, so
	// each runtime writes these three by hand and no generator emits them.
	static bool isRuntimeBaseStruct(rfk::Struct const& structRef);

	// Opens a generated file for writing. A stream reports no failure by default, so this turns
	// on its exceptions first: a failed open, here or in any later write, throws std::ios_base::failure.
	static void openOutputFile(std::ofstream& file, std::filesystem::path const& path);

	// A default-constructed instance of structRef, or an invalid one when the struct cannot be
	// default constructed.
	static AllocatedInstance tryAllocateStructInstance(rfk::Struct const& structRef);

	// The struct a field of this type holds by value, or nullptr when the type is anything else
	// (a string, a container, a polymorphic pointer, an enum, a fundamental).
	static rfk::Struct const* getValueStructType(rfk::Type const& type);

	// The declared value an enum field holds, or nullptr when its integer matches none.
	static rfk::EnumValue const* readEnumFieldValue(rfk::Enum const& enumType, void const* fieldPtr);

	// The fields of structType, in wire order, whose value in the instance differs from what a
	// default-constructed structType holds. A field that is itself a struct differs when any
	// field inside it does. Strings, containers and pointers never count as differing. Empty when
	// structType has no default instance to compare with.
	static std::vector<rfk::Field const*> getFieldsDifferingFromDefault(rfk::Struct const& structType,
																		void const* instancePtr);

	// Reorders structs so every base comes before the types deriving from it, for a language
	// whose file cannot reference a type declared later in it.
	std::vector<rfk::Struct const*> sortStructsByInheritance(std::vector<rfk::Struct const*> const& structs) const;

	// Which module owns a type, for a language that emits per-module imports. Empty when no
	// module declares it.
	std::string findModuleForType(std::string const& typeName) const;

	ClientCodeGenContext m_context;
};
using MikanClientLanguageGenPtr= std::unique_ptr<MikanClientLanguageGen>;

// One per language, each defined beside the generator it builds.
MikanClientLanguageGenPtr createCSharpClientGen(ClientCodeGenContext const& context);
MikanClientLanguageGenPtr createTypeScriptClientGen(ClientCodeGenContext const& context);
MikanClientLanguageGenPtr createDocsClientGen(ClientCodeGenContext const& context);

// How one language's bindings spell a reflected type. Each is defined beside the generator that
// emits that language, so anything describing the bindings prints what they really hold.
std::string getCSharpTypeSpelling(rfk::Type const& type);
std::string getTypeScriptTypeSpelling(rfk::Type const& type);
