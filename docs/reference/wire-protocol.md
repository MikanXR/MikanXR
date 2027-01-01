<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Wire Protocol

The foundational contract in MikanXR: every struct and enum in `src/Libraries/MikanClientAPI` and `src/Libraries/MikanClientCore` is the wire protocol. Changing one changes what crosses the websocket between `Mikan.exe` and every client, and changes the generated C#/TypeScript bindings under `bindings/`. This doc covers the contract libraries, the Refureku reflection and codegen pipeline, the serialization layer and its traps, the server-side request routing, the property schema contract and its guard test, and the out-of-band shared texture path. See [modules.md](./modules.md) for the surrounding architecture, [build.md](./build.md) for how the codegen targets fit into the build, and [standards.md](./standards.md) for general coding rules.

---

## The contract libraries

Two DLLs define everything that crosses the process boundary:

- `src/Libraries/MikanClientCore` is the low-level client. A C API (`Public/MikanCoreCAPI.h`: `Mikan_Initialize`, `Mikan_Connect`, `Mikan_SendRequestJSON`, `Mikan_FetchNextEvent`, render target texture functions, the avatar data buffer functions) plus the core types and enums in `Public/MikanCoreTypes.h` (`MikanCoreResult`, `MikanClientGraphicsApi`, `MikanRenderTargetDescriptor`, ...).

- `src/Libraries/MikanClientAPI`: the typed C++ API. `Public/MikanAPI.h` declares `IMikanAPI` (`connect`, `sendRequest`, `fetchNextEvent`). The rest of `Public/` is one header per domain holding the request/response/event structs and shared value types: `Mikan*Requests.h`, `Mikan*Events.h`, `Mikan*Types.h` (camera, stencil, stage, marker, light, property, script, shape, texture source, video source, remote control, ...).

Base types live in `Public/MikanAPITypes.h`: `MikanRequest` (`requestTypeName`, `requestId`), `MikanResponse` (`responseTypeName`, `requestId`, `resultCode`), `MikanEvent` (`eventTypeName`). Every concrete request/response/event derives from one of these. Those base members are plain members, not `FIELD()`s: the JSON-RPC envelope carries them (the type name as `method`, the id as `id`, the result code as the error object), and the struct's own reflected fields are the `params` or `result` object. The deserializers are strict about reflected fields, which is why the envelope members are unreflected rather than merely omitted from the JSON. A request struct names its response type with `Serialization::ResponseType("<ResponseStructName>")` beside `CodeGenModule`; a request without it answers the plain `MikanResponse`. The `client_names` unit test checks both directions: every named response type is a reflected `MikanResponse` subclass, and every `MikanResponse` subclass other than the base is named by some request.

Rules that follow from this being the wire contract:

- The wire type name of a message is the C++ struct name. Each struct's constructor stamps its type-name field via `MIKAN_REQUEST_TYPE_INFO_INIT` / `MIKAN_RESPONSE_TYPE_INFO_INIT` / `MIKAN_EVENT_TYPE_INFO_INIT`, which read `staticGetArchetype().getName()` from Refureku. Renaming a struct renames the message on the wire.

- Enum values must stay numerically stable across versions. `MikanAPIResult` in `MikanAPITypes.h` says so explicitly, and its low range must stay in sync with `MikanCoreResult` in `MikanCoreTypes.h`.

- Strings in these structs are `Serialization::String`, never `std::string` (see the serialization section).

---

## Refureku annotations

Both libraries (and `MikanSerialization`) are annotated for Refureku, a C++ static reflection generator that runs at build time. The pattern, from `Public/MikanVideoSourceRequests.h`:

```cpp
struct MIKAN_API STRUCT(Serialization::CodeGenModule("MikanVideoSourceRequest")) GetVideoSourceIntrinsics
    : public MikanRequest
{
public:
    GetVideoSourceIntrinsics() { MIKAN_REQUEST_TYPE_INFO_INIT(GetVideoSourceIntrinsics) }

    FIELD() MikanVideoSourceID video_source_id= INVALID_MIKAN_ID;

#ifdef MIKANAPI_REFLECTION_ENABLED
    GetVideoSourceIntrinsics_GENERATED
#endif
};
```

Enums follow the same shape (`MikanAPITypes.h`):

```cpp
enum class ENUM(Serialization::CodeGenModule("MikanAPITypes")) MikanAPIResult
{
    Success ENUMVALUE_STRING("Success")= 0,
    ...
};
```

The moving parts:

- `STRUCT(...)` / `ENUM(...)` / `FIELD()` / `CLASS()` are the Refureku parse markers. Only marked entities are reflected (the `shouldParseAll*` flags in `RefurekuSettings.toml` are false, except enum values).

- `Serialization::CodeGenModule("Name")` (defined in `MikanSerialization/Public/SerializationProperty.h`) is an `rfk::Property` that tags the entity with an output-module name. The codegen tool groups types by this tag; one tag becomes one generated `.cs`/`.ts` file.

- Each header includes its generated `<Name>.rfkh.h` and ends with `File_<Name>_GENERATED`; each struct body carries `<Name>_GENERATED`. These expand to the reflection metadata.

- Each library has a `RefurekuSettings.toml` listing exactly which headers are parsed (`toProcessFiles`) and where generated files go (`build/RfkGenerated/<LibraryName>`). A new header with wire types must be added to that list or it is invisible to reflection and codegen.

- CMake runs the generator before compiling: `src/Libraries/MikanClientAPI/CMakeLists.txt` defines a `MikanClientAPIReflection` custom target that runs `RefurekuGenerator.exe` on the toml, and `MikanClientAPI` depends on it. `MikanClientCore` and `MikanSerialization` follow the same pattern. Refureku and its generator build from the `thirdparty/Refureku` submodule as part of the tree. A change to either is a submodule bump rather than a new binary package, and [build.md](./build.md) covers that integration.

---

## Codegen pipeline: C++ to C# and TypeScript

`src/Programs/ClientCodeGen` builds `MikanClientCodeGen.exe`. It links against the reflected `MikanClientCore`/`MikanClientAPI`/`MikanSerialization` DLLs, walks the runtime Refureku database (`rfk::Struct`, `rfk::Enum`), buckets every entity by its `Serialization::CodeGenModule` property, and emits equivalent types per module.

Two more properties ride on the values structs. `Serialization::ClientComponentNames(componentClass, ownerSystem)` on a `Mikan*ComponentValues` struct and `Serialization::ClientSystemName(system)` on a `Mikan*SystemValues` struct name what the property requests address, and the generators emit them as `k_componentClassName`, `k_ownerSystemName` and `k_systemName` constants on the generated class (`public const string` in C#, `static readonly` in TypeScript), so a client addresses a system by the constant rather than a spelled string. The C++ statics of the same names in `MikanAPI.cpp` stay for consumers built without reflection, and `client_names_unit_tests.cpp` in `unit_test_suite_cpp` holds the two in step: every annotated struct is listed there, and each listed struct's statics must equal its property.

A target language is one file behind the `MikanClientLanguageGen` base class, which declares a `create*ClientGen` factory per language the way `ISharedTextureWriterBackend` does per graphics API. The base carries what every language needs from the reflection data: the wire type-name field of a request, response or event, a default-constructed instance of any struct to read real field defaults from, the inheritance ordering a language needs when its file cannot reference a type declared later, and which module owns a type. A generator emits one file per module through `generateModuleFile`, plus whatever files describe the whole output through `generateWholeOutputFiles` (TypeScript writes four: the shared field descriptor, the two registries, and the barrel. C# writes one, the type registry). Adding a language is a generator file, a case in `createLanguageGen`, a `target_language` string, and a config plus CMake target under `bindings/`.

A C++ default member initializer reaches both bindings. `tryAllocateStructInstance` builds a default-constructed instance of any reflected struct, and each generator copies its field values into the declarations it emits: literals for numbers and flags, the member for an enum, and for a struct-typed field the fields that differ from that struct type's own default (`pixel_size_mm` in `MikanRGBPixelGridComponentValues` starts at 30, 30, 10). In C# a field whose value is already the language default carries no initializer, and every string, object, list, map and polymorphic field is constructed, so a new C# struct holds no null and serializes as constructed. An `IntPtr` field is the exception and stays at its zero. A wire struct therefore has to stay default constructible: a struct with no default instance fails the generator run. A default is never on the wire, since the serializers write every field.

Entity order is decided once, in `CodeGenDatabase::sortEntities`, before anything emits. The reflection database enumerates in an order that varies between runs, so a generator that walks those vectors as filled rewrites unchanged files on every regeneration. Sorting centrally is also what makes the TypeScript inheritance ordering deterministic, since it preserves input order among structs that have no relationship to each other.

How it runs (all wired in CMake, not manual):

- `bindings/csharp/CMakeLists.txt` defines the custom target `MikanCSharpCodeGen`, which runs `MikanClientCodeGen` with `bindings/csharp/CSharpCodeGenConfig.json` (`"output_path": "Generated"`). The `MikanClientCSharp` target depends on it, so building the C# bindings regenerates first. That target runs `dotnet build` on `MikanClientCSharp.csproj` and exists wherever a `dotnet` SDK is found ([build.md](./build.md)).

- `bindings/typescript/CMakeLists.txt` defines `MikanTypeScriptCodeGen`, which runs the tool with `TypescriptCodeGenConfig.json` (`"output_path": "types"`), then `MikanTypeScriptNpmInstall` (`npm install`), then `MikanClientTypeScript` (`npm run build`) compile to `dist/`.

The generated outputs are checked into git (`bindings/csharp/CMakeLists.txt` carries a TODO about removing that need). This creates the hard rule:

**Never hand-edit `bindings/csharp/Generated/` or `bindings/typescript/types/`.** They are overwritten by the next codegen run. To change a client-facing type, edit the C++ header in `MikanClientAPI`/`MikanClientCore`, rebuild, and let `MikanCSharpCodeGen` / `MikanTypeScriptCodeGen` regenerate. The hand-written runtime around the generated types (`bindings/csharp/MikanAPI.cs`, `bindings/typescript/MikanClient.ts`, the `Serialization/` folders) is editable.

---

## API reference pages

The client API reference on the project site is generated from the same sources as the bindings, as Markdown pages for a Docusaurus docs folder. `cmake/ApiDocs.cmake` defines the `MikanApiDocs` target that runs the pipeline ([build.md](./build.md)).

Reflection knows every type and field and carries no comments, and the headers carry the comments. So two sources are joined by name:

- `MikanClientCodeGen` has a third generator, `docs` (`MikanClientDocsGen.cpp`, `docs/api/DocsCodeGenConfig.json`). It emits no source. It writes one `api-model.json` holding each module's enums and structs, whether a struct is a request, response, event or plain type, the response a request is answered with, the component and system names, each field's default, and the C# and TypeScript spelling of each field's type. The spellings come from `getCSharpTypeSpelling` and `getTypeScriptTypeSpelling`, which are the functions the two bindings generators emit with.

- Doxygen reads `MIKAN_CLIENT_SDK_HEADERS` in XML mode (`docs/api/Doxyfile.cpp.in`) for the C++ spellings and the descriptions. The reflection symbols stay undefined and the annotation macros are erased through `PREDEFINED`, so it sees the headers as a client without reflection does.

`tools/api_docs.py` joins the two and writes the pages. A struct, field, enum or enum value that the model names and the headers do not declare fails the run. The pages are laid out as follows:

- `protocol/`: one page per feature area. Modules that share a name once the `Mikan` prefix and the `Types`, `Requests` or `Events` suffix are removed share a page (`MikanCameraTypes`, `MikanCameraRequests` and `MikanCameraEvents` are the Camera page). Each type appears once, with its declaration in a tab per language and one field table.

- `cpp/`: every class the SDK headers declare that the model does not cover (`IMikanAPI`, `MikanResponseFuture`), and one page per header for its free functions (the core C API).

- `csharp/`: the hand-written C# client, from a second Doxygen pass (`docs/api/Doxyfile.csharp.in`) that leaves `Generated/` out.

- `typescript/`: the hand-written TypeScript client, from TypeDoc with `typedoc-plugin-markdown` (`bindings/typescript/typedoc.json`), which leaves `types/` out.

A description is a `///` comment in the C++ header, and that one comment serves all three languages on the protocol pages. The renderer prints how many types, fields, enum values and client methods carry one, and writes the same numbers to `build/ApiDocs/coverage.json`.

The site carries the reference of the latest release. A release run generates the pages and proposes them to the site repository as a pull request ([build.md](./build.md#ci-configuration)).

## Message flow over the websocket

`src/Editor/Interprocess/WebsocketClientMessageTransport` hosts the socket (IXWebSocket, `ws://127.0.0.1`, port `8080`, protocol prefix `Mikan-`, all `#define`d in `InterprocessMessageServerInterface.h`). It binds loopback unless the "Allow connections from other machines" setting is on, the same setting and the same rule as the HTTP server, so a client on another machine (the phone) reaches both or neither. Toggling the setting restarts the websocket server through `MikanServer::restartMessageServers`, which drops every connected client; they reconnect as after an editor restart. The port is advertised as the `ws` key of the editor's DNS-SD TXT record ([videosources.md](./videosources.md)).

Every frame is a JSON-RPC 2.0 text frame. The envelope codec is `JsonRpc.h` in `MikanUtility` (`JsonRpcRequest`, `JsonRpcResponse`, `JsonRpcError`, `JsonRpc::parseIncoming` classifying a frame as request, notification, response or invalid, and the `format*` builders), shared by the server and the C++ client, with its own `jsonrpc` unit test module.

- Request: `{"jsonrpc":"2.0","method":"<RequestStructName>","params":{<request fields>},"id":<n>}`. Params are by name. A request that carries no params, or an empty array, reaches the handler as `{}`. The id is an integer from the runtimes, and a string or null id is accepted and echoed back, which is what the OpenRPC inspector's client sends. A request without `id` is a notification: the handler runs and nothing is sent back, not even for an unknown method.

- Response: `{"jsonrpc":"2.0","id":<n>,"result":{<response fields>}}`. A request whose response is the plain `MikanResponse` answers `"result":{}`.

- Error: `{"jsonrpc":"2.0","id":<n>,"error":{"code":<int>,"message":"<MikanAPIResult name>","data":{"resultCode":"<MikanAPIResult name>"}}}`. `code` is -32601 for `UnknownFunction`, -32602 for `MalformedParameters` and for a non-empty params array, -32700 for an unparsable frame (with `"id":null`), -32600 for a frame that is not a JSON-RPC object (batch arrays included, answered with one -32600, and scalar params), and otherwise the `MikanAPIResult` numeric value, which lies outside the reserved range. `data.resultCode` is always present so a runtime fills the response struct from it. A response-shaped frame sent to the server is dropped with a warning.

- Event: `{"jsonrpc":"2.0","method":"<EventStructName>","params":{<event fields>}}`, a notification from the server. Every publish site goes through `mikanEventToJsonRpc` in `ServerResponseHelpers.h`, and `MikanServer::publishMikanJsonEvent` fans it out to every connection. Clients poll events off a queue via `IMikanAPI::fetchNextEvent` / `Mikan_FetchNextEvent`; there is no per-event acknowledgement.

- Dispatch: `InterprocessMessageServerMux` (`src/Editor/Interprocess`) is the `IInterprocessMessageServer` the handlers register with. It owns the request and socket-event handler maps and an ordered list of `IClientMessageTransport`s, each one source of client connections: the websocket transport, which `MikanServer` adds, and the remote client transport, which `MainWindow` adds ahead of the server's startup (below). `processRequests` polls each transport's request frames, parses each with the codec, dispatches by `method` through the registered handlers, and sends the reply back through the transport the frame came from. `sendMessageToClient` goes to the transport whose `ownsConnection` claims the id, and `sendMessageToAllClients` to every transport. `dispatchRequestFrame` is the static core the `jsonrpc_server` test module drives without a socket. It takes an optional predicate, which the mux fills from the transport's `isMethodAllowed`: a refused method never reaches its handler, a refused request is answered as an unknown method (`UnknownFunction`), a refused notification gets nothing, and the refusal is logged as a warning. The websocket transport allows every method. `ClientRequest` carries the connection id, the method, the optional id and the params text, and `readTypedRequest` deserializes the params into the request struct, so the handlers are untouched by the envelope. `writeTypedJsonResponse` wraps the response struct as `result`, `writeSimpleJsonResponse` emits `result:{}` on `Success` and an error object otherwise, and both emit nothing for a notification.

- `processRequests` drains every connection's queue each tick, in arrival order per connection, starting on a different transport each tick and, within the websocket transport, on a different connection each tick. The websocket carries no binary frames. Bulk model geometry is served over HTTP instead (see "Model geometry over HTTP" below).

- Remote clients: `RemoteClientMessageTransport` carries the Mikan clients on other machines that the `MikanRemoteClient` plugin reaches, fed each frame by `RemoteClientService` ahead of `MikanServer::update`. Only an invitation of the `client` kind is such a client, which a Remote Client texture source opens: a Remote Shared texture source's invitation carries pictures alone and raises no connection ([remote-clients.md](./remote-clients.md)). A connection is `remote-<invitation id>` and exists from the moment its invitation is connected until it ends or is closed. Its connect event carries the one protocol `Mikan-<MIKAN_SERVER_API_VERSION>`, and its disconnect event a close code and the reason, so `MikanServer`'s handlers serve it as they serve a websocket client. Each message the client sends is one request frame. Its `initialize` and `dispose` leave the connections alone, so the websocket restart on a change of the allow-remote setting does not drop a remote client. Each connection's texture receiver factory makes a receiver for each of its color, depth and shadow buffers from the plugin's decoded pictures. A remote connection is sent frame events only once its tap has said it can pair, at about 30 a second, and its render targets are then stamped with the frame index each picture carries when the picture arrives, not when the publish request does. `RemoteClientMessageTransport::isMethodAllowed` allows only these methods, and refuses the rest:
	- `InitClientRequest`
	- `DisposeClientRequest`
	- `GetComponentListRequest`
	- `GetCameraProperties`
	- `AllocateCameraRenderTargetTextures`
	- `PublishCameraRenderTargetTextures`
	- `FreeCameraRenderTargetTextures`
	- `GetAppStageInfo`
	- `ComponentGetValuesRequest`
	- `SystemGetValuesRequest`
	- `SetPropertyNotifyMode`
	- `SetLightDMXDataSubcription`

---

## OpenRPC discovery

`rpc.discover` is registered on the dispatcher in `MikanServer::startup` once every handler has registered, and answers an OpenRPC 1.3.2 document built by `OpenRpcDocument` (`src/Editor/Server/OpenRpcDocument.h`) from reflection, so tools such as the inspector at inspector.open-rpc.org list every method with its schemas. The same text is served at `GET /openrpc.json` on the HTTP server as a background route, so `curl` verifies the document without a websocket client. The document is built once at startup, since it depends only on the registered names and reflection.

- `info.version` is `MIKAN_RELEASE_VERSION_STRING`, `servers` names the editor's websocket URL.
- One method per registered name except `rpc.discover` itself, with `paramStructure: "by-name"`, one content descriptor per reflected field of the request struct, the result as a `$ref` to the response struct the request's `ResponseType` names, and errors as `$ref`s into `components.errors`, one per distinct `MikanAPIResult` value (`InvalidStageID` shares `InvalidSceneID`'s value and is folded into it).
- `components.schemas` holds every struct and enum a method or event reaches, keyed by struct name, in the shapes the serializer writes: bool as `boolean`, integer fundamentals as `integer`, float and double as `number`, `Serialization::String` as `string`, enums as `string` with the `ENUMVALUE_STRING` names, `List<T>` as `array`, `Map<String,String>` as an array of `{key,value}` objects, nested structs as `$ref`, and `PolymorphicObjectPtr` as one shared `{class_name, value}` schema whose `oneOf` lists every reflected `PolymorphicStruct` subclass. Inherited fields are flattened into the subclass schema and every field is required.
- Events are not callable, so they sit under a top-level `x-mikan-events` array with the same content-descriptor shape. `MikanDisconnectedEvent` appears there although the runtimes synthesize it locally.
- The reflection walk uses the `Serialization::StructTypeHandle` and `ValueAccessor` vocabulary the schema guard test uses (`forEachEnumValue`, `forEachSubclass`, `getStructTypeName`, `getResponseTypeName` in `ReflectionHandles.h`), never `rfk::` directly.
- `MikanLongValue::value` is declared `long`, a type the serializer does not support, so the document logs one warning at startup and that schema has no `value` property.

---

## Serialization layer and its traps

`src/Libraries/MikanSerialization` walks reflected structs generically: `JsonSerializer`/`JsonDeserializer` (nlohmann-backed) for the websocket and config files, with `SerializationVisitor` as the shared field-visiting core and `Serialization::List`/`Map`/`PolymorphicObjectPtr`/`String` as the reflected container types. `TypeRegistry::build` must run at startup before deserializing polymorphic objects by type name (both `MikanServer` clients and `CmdApp::exec` do this).

Refureku is MikanSerialization's implementation detail, not a vocabulary the rest of the tree shares. Code outside the library names two things instead:

- `Serialization::StructTypeHandle` (`Public/ReflectionHandles.h`), the opaque reflected-struct handle that `getClientAPIValuesStructType`, `TypeRegistry::getStructByName`, and every serializer entry point traffic in
- `Serialization::ValueAccessor`'s own type questions: `isType<T>()`, `isTemplateInstantiation()`, `getTemplateName()`, `getTemplateArgumentCount()`, `isTemplateArgumentType<T>(index)`, and `setEnumValueFromInt()`

`isType<T>()` stays compile-time checked without the public header including Refureku: a reflected struct carries a `staticGetArchetype()` whose address the accessor compares, and a fundamental resolves through the `Serialization::FundamentalType` enum. A visitor subclass outside the library (`EntityAccessorReadVisitor` in `src/Editor/Server/ServerEntitySerializer.cpp`, `PropertySchemaVisitor` in the schema test) is written entirely in that vocabulary. `rfk::` itself appears only in `MikanSerialization`, `ClientCodeGen.cpp`, and `MikanClientAPI/Private/MikanVariantTypes.cpp`, which reads its own enum's `ENUMVALUE_STRING`.

A struct's fields are serialized in memory offset order, parents first. `Serialization::getStructFieldsInWireOrder` is the definition of that order for one struct: its own public, non-static fields sorted by memory offset. The JSON serializer walks the parent chain around it, and the bindings generator emits the fields in the same order. Those two used to compute the order separately and disagreed on whether to skip non-public and static fields, which nothing would have caught until a reflected field was one of those.

Each client runtime recovers that order from the generated type, and neither infers it from reflection order:

- C#: each generated class's `WriteFields` and `ReadFields` walk its fields in this order and call the base class first, so the order is fixed at generation rather than recovered at runtime.
- TypeScript: each generated class carries a `__serializationMetadata` array, and the runtime walks the prototype chain base-first to concatenate them.

Two traps, real and verified in code:

**The client SDK's public interface carries no STL strings or containers.** Under MSVC, `std::string`, `std::vector`, `std::map`, and the other containers change layout with `_ITERATOR_DEBUG_LEVEL`: a Debug build adds a `_Container_proxy` pointer. One built by a client against the Debug CRT and read by the Release SDK DLLs, or the reverse, corrupts memory. Every public header of `MikanClientAPI`, `MikanClientCore`, and `MikanSerialization` therefore passes and returns `const char*` and the `Serialization::` types (`String`, `List`, `Map`), whose layouts are the same under both CRTs. `MikanSerialization` allocates and frees every `List` and `Map` buffer itself, whichever module instantiates the template, so a client built with another CRT configuration can fill and destroy containers the SDK DLLs also copy and destroy. A returned `const char*` is owned by the SDK, with its lifetime stated beside the method. `IMikanAPI` follows this (`getClientName` and `getHttpBaseUrl` return `const char*`, and `connect` and `disconnect` take it), as does `PolymorphicObjectPtr` (`allocateByClassName` takes a class name as `const char*`, and `getRuntimeClassName` returns one), whose methods the serializer invokes through reflection. The existing exceptions, and why each holds:

- `std::shared_ptr` crosses as `IMikanAPIPtr`, `MikanEventPtr`, and `MikanResponsePtr`. Its layout does not change with the debug level, and its control block carries the deleter of the DLL that allocated the object.

- The `MikanVariant` setters that take `std::string` and `std::vector` compile only under the reflection macros private to `MikanClientAPI`, so a non-reflection consumer never sees them.

**`Serialization::String` is `const char*`-only. Do not widen it.** `Public/SerializableString.h` exposes only `const char*` (`setUtf8Value`/`getUtf8Value`, `const char*` constructor and assignment) and hides `std::string` in a pimpl. The header comment states why: `std::string` memory layout differs between Debug and Release CRTs, so passing it across a DLL boundary built against a different CRT (the Unreal plugin uses the Release CRT) corrupts the data. Bytes are always UTF-8; convert at the ingestion boundary. Keep the interface `const char*` even though `std::string` would be more convenient.

---

## Server side: MikanServer and request handlers

`src/Editor/Server/MikanServer` owns the `InterprocessMessageServerMux` with its websocket transport (plus an `HttpInterprocessMessageServer` for HTTP triggers) and a fixed set of per-domain handlers constructed in its constructor: `CameraRequestHandler`, `FunctionRequestHandler`, `LightRequestHandler`, `PropertyRequestHandler`, `MarkerRequestHandler`, `ModelGeometryRequestHandler`, `ScriptRequestHandler`, `TextureSourceRequestHandler`, `VideoSourceRequestHandler`, and the `RemoteControlManager`. `MikanServer` itself only handles connection lifecycle (`InitClientRequest`/`DisposeClientRequest`). `ScriptRequestHandler` also installs the project's HTTP trigger routes on the HTTP server from the script system's route table, and `InvokeScriptTrigger` addresses a script component by name or broadcasts (see [scripting.md](./scripting.md)).

Each handler derives from `IServerRequestHandler` (`src/Editor/Server/IServerRequestHandler.h`) and, in its `startup`, registers each request type by reflected name:

```cpp
messageServer->setRequestHandler(GetVideoSourceMode::staticGetArchetype().getName(), ...);
```

Recipe for a new remote-controllable capability (do not modify request routing in `MikanServer` beyond construction/startup wiring):

1. Define the request/response structs in a `MikanClientAPI/Public` header, annotated with `STRUCT(Serialization::CodeGenModule(...))` and `FIELD()`, with the `MIKAN_*_TYPE_INFO_INIT` constructor macro, and `Serialization::ResponseType("<ResponseStructName>")` on the request when its response is not the plain `MikanResponse`. Add the header to `RefurekuSettings.toml` if new.
2. Add (or extend) an `IServerRequestHandler` in `src/Editor/Server` that registers the type names and implements the behavior, and wire it into `MikanServer`'s constructor/`startup` if it is a new handler class.
3. Rebuild and regenerate the C#/TypeScript bindings.

`RemoteControlManager` plus `IRemoteControllable` (`handleRemoteControlCommand`, `sendRemoteControlEvent`) is the string-command channel objects implement to be remotely driven; the structured "properties" system on top is served by `PropertyRequestHandler` (`PropertyGetValueRequest`, `PropertySetValueRequest`, `GetPropertyDescriptors`, `ComponentGetValuesRequest`, `GetComponentListRequest`, `SystemGetValuesRequest`, ...).

---

## The property contract and its guard test

A client-facing property must be wired consistently in three places:

1. **Values struct**: the `Mikan*Values` struct in `MikanClientAPI` (e.g. `MikanAnchorComponentValues` in `MikanAnchorTypes.h`) with a `FIELD()` per property. This is what `ComponentGetValuesRequest`/`SystemGetValuesRequest` return, filled generically by `Serialization::serializeFromEntity` (`src/Editor/Server/ServerEntitySerializer.cpp`), whose `EntityAccessorReadVisitor` maps each field type to a required `MikanVariantType`.
2. **Descriptor**: the class's static `getPropertyDescriptors` must advertise a `PropertyDescriptor` (`src/Editor/ECS/PropertyInterface.h`) with the same name and the exact `MikanVariantType` the serializer demands. Every `PropertyDescriptor` constructor leaves the descriptor client visible, so an editor-only property calls `setClientAPIHidden()`. A hidden descriptor is invisible to clients and exempt from the field check, and still registers for automation and undo.
3. **`getPropertyValue`**: the component/system's `IPropertyInterface::getPropertyValue` must answer for that name with a `MikanVariant` of that type, since `EntityAccessorReadVisitor` fills every values-struct field by calling it.

The guard test is `src/Editor/Server/Test/ClientApiPropertySchemaTests.cpp`, run from `CmdApp::runTests` via `MikanCmd.exe -runTests` (see [commands.md](./commands.md)). For every entry in `k_schemaTestEntries` (each `SCHEMA_ENTRY(EditorClass, ValuesStruct)` pair, covering all components and object systems) it:

- instantiates the values struct via reflection and walks it with `PropertySchemaVisitor`, a deliberate mirror of `EntityAccessorReadVisitor`, computing the `MikanVariantType` the serializer will demand per field (failing on unsupported field types). The mirror is only as good as what it checks: for a `Serialization::Map` field it used to record `STRING_MAP` on the template name alone, while the serializer tested the key against `std::string`. Every map on the wire is `Map<Serialization::String, Serialization::String>`, so that test never passed and `MikanUSBVideoSourceSystemValues::usb_device_map` came back empty with a serialization error. Both sides now check the key and value types, and a map of any other shape fails the guard test rather than at runtime;
- fails if any values-struct field has no non-hidden descriptor of the exact same name and type;
- fails if any non-hidden descriptor has no matching values-struct field.

What it cannot check is leg 3: a `getPropertyValue` that ignores a name fails only at runtime (the field stays default-valued). So when adding a property: add the `FIELD()`, add the descriptor with matching name/type, implement `getPropertyValue` (and `setPropertyValue` if writable), and add a `SCHEMA_ENTRY` if the class is new. Then regenerate bindings, since the values struct changed the wire protocol.

There is a fourth wire, easy to miss on an object system. `SystemGetValuesRequest` allocates its response object from `MikanObjectSystem::getClientAPIValuesStructType`, whose base returns the empty `MikanSystemValues`. A system that declares a `Mikan*SystemValues` struct but never overrides that accessor answers the base struct instead, so a client reading the response as the derived type reads whatever follows the base in its own memory. Nothing fails loudly. A `SCHEMA_ENTRY` for the system is what catches it, which is why every system with a values struct has one.

Note also that a property the editor panels show needs a localization key, or `run_localization_unit_tests` fails the build ([localization.md](./localization.md)). Only a `setUIHidden` descriptor is exempt.

---

## Camera frame pacing

A client renders for a camera in one of two ways, chosen by the camera's `frame_sync_mode` property (`MikanCameraFrameSyncMode` in `MikanCameraTypes.h`).

- `VideoFrame`: the editor publishes a `MikanCameraNewFrameEvent` per video frame, carrying the camera state and the frame index, and the client renders each one from that state and publishes with that index. This is the pairing a moving camera needs, since a render from a stale pose composites against the wrong video frame.
- `FreeRunning`: the editor publishes a `MikanCameraNewPropertiesEvent` (the same fields without `frame`) only when the camera state changes, and the client renders on its own clock, capped to the video source frame rate it reads through `GetVideoSourceMode`, publishing with `frame_index` of -1 and a `client_frame_index` of its own that counts up with each frame it renders. The compositor serves its newest texture for that client. A static camera loses nothing to this, and the wire carries no per-frame traffic for it.
- `Auto`, the default, resolves at runtime from `pose_driven_per_frame`, a read-only camera property that is true when a tracking mount or a frame-coupled video source (ARKit, or a take with a pose track) drives the pose. A marker-aligned camera is static and resolves to free running.

The properties event is published on change while the compositor runs, and is republished regardless of change when the compositor starts and when the camera's effective mode becomes free running. A client that starts or binds a camera between changes hears nothing, so it pulls the state with `GetCameraProperties` (`MikanCameraRequests.h`), whose `MikanCameraPropertiesResponse` carries the same fields plus `compositor_running`. `MikanCompositorStartedEvent` and `MikanCompositorStoppedEvent` (`MikanCompositorEvents.h`, `compositor_id` plus `camera_id`) bracket the run, which is what a free-running client has in place of the frame events as its signal that something consumes what it publishes. The Unreal plugin pulls when its camera data binds, which covers a play-in-editor session starting against an editor whose compositor has been running all along.

A publish carries two indices. `frame_index` is the editor video frame the render answers, which the compositor pairs it with. `client_frame_index` is the client's own index for the render, the index its avatar poses are written under (Avatar recording below), and it must not restart while a recording runs. The editor records which client frame each composite took from each client, so a recording can join the poses to the plate however the two rates differ. A video-frame synced client may send the event's frame index as both. A free-running client must send `client_frame_index` for its poses to join, since a free-running publish's frame index is -1. A publish whose `client_frame_index` is missing or below 0, as an older client sends, takes its `frame_index` in its place, applied once as the editor receives it (`CameraRequestHandler::readPublishRequest`).

The Unreal plugin and the link-engine game implement the free-running side today. A client that ignores the mode and renders per frame event keeps working for a video-frame synced camera, and simply never renders for a free-running one.

---

## The resolution a client renders at

`pixel_size` on the camera events is not the video resolution. It is the size the camera asks a client to render its color buffer at, and the resolution `focal_length` and `principal_point` are expressed in. Three camera properties decide it:

- `client_color_render_scale` for the color buffer, default 1, held to [0.5, 2]
- `client_aux_render_scale` for the depth and shadow buffers, same range, whose size travels separately as `aux_pixel_size`
- `client_max_buffer_dimension` (`MikanClientMaxBufferDimension`: 1024, 2048, 4096 or 8192, default 4096), a ceiling on the longer edge of every buffer, applied after the scales with the aspect ratio kept

The scales are relative to the video resolution whatever size the composite is built at. The composite is the video's size unless an output asks for a taller picture ([compositor.md](./compositor.md#the-composite-size)), so a client pixel beyond the composite's buys edge coverage that survives the downsample, and a scale that matches an output's height lands one to one: 720p video at a scale of 1.5 fills a 1080p output. The depth and shadow buffers get their own scale because each is a full render pass on the client and neither usually needs the color buffer's resolution. The ceiling exists because the scales alone cannot bound the result: they multiply a video resolution the camera does not choose, so without it a setting can outrun a client's texture allocator.

`CameraDefinition::computeClientRenderSize` is the only place that arithmetic lives, and both the published size and the size the editor's camera panel reports come through it, so the two cannot disagree.

`CameraComponent::applyClientRenderScales` is the single place it is applied. It multiplies `pixel_size`, `focal_length` and `principal_point` by the same factor, taken from the size that was actually published rather than from the requested scale. A client builds its projection from those values only as ratios against the pixel size, so the projection matrix comes out unchanged and neither a scale nor the ceiling can move where anything lands in frame. The depth and shadow passes share that projection and differ only in target size. `CameraComponent::getAperturePixelDimensions` remains the video resolution and is what the calibration tools and `DepthMaskNode` read.

`MikanRenderTargetDescriptor` carries `aux_width` and `aux_height` beside `width` and `height` so the editor allocates its texture ring to match. Zero in either means the depth and shadow buffers are the color size. A client that ignores `aux_pixel_size` renders all three buffers at `pixel_size` and keeps working, since `SharedTextureReadAccessor` sizes each texture from its own Spout sender.

Adding a field to this struct has a fourth leg the other wire types do not have. The struct crosses the core C API by value, so the C# bindings mirror it by hand as `MikanRenderTargetDescriptor_Native` in `bindings/csharp/Native/MikanCoreNative.cs`, with `LayoutKind.Sequential` and no field names on the wire to catch a mismatch. A field missing there shifts every field after it, and since `Mikan_GetCameraRenderTargetDescriptor` takes the struct as an `out` parameter, a short struct is also written past its end. `MikanNativeRenderTargetWriter.cs` then has to copy the new field in both directions. The generated bindings and the property schema guard test cover none of this, because the struct reaches C# through P/Invoke rather than through JSON.

`csharp_interop_unit_tests.cpp` (in `unit_test_suite_cpp`) is what holds that leg. It reads the mirror's field names out of the C# source and compares them, in order, against `getStructFieldsInWireOrder` on the reflected struct, so a field added on one side and not the other fails the build's test run rather than corrupting a client's stack. A `static_assert` on `sizeof` sits beside it to catch a field whose type changed without its name changing, which the name comparison cannot see. The test needs the repo it was configured from, which arrives as the `MIKAN_REPO_ROOT_DIR` compile definition.

`MikanAvatarDescriptor` (`MikanCoreTypes.h`) is the second hand-mirrored struct, as `MikanAvatarDescriptor_Native` in the same C# file. It crosses by pointer into `Mikan_RegisterAvatar` (see "Avatar recording" below) and is not reflected, since its pointer fields are no wire type, so it never reaches the generated bindings. Its fields are blittable, and `MikanNativeAvatarDataWriter.cs` pins the strings and arrays they point at for the length of the call. The same test file holds its leg: the field list is spelled there with each name tied to the C++ struct by `offsetof`, the mirror's names are compared against it in order, and a `static_assert` holds the 64-bit size at 72. The C# suite checks the mirror's own `Marshal.OffsetOf` offsets and size against the same numbers.

---

## Which space a client receives

The component values a client mirrors are relative, never absolute. `MikanTransformComponentValues` (`MikanTransformTypes.h`) carries `parent_transform_id` plus a relative scale, quaternion and position, and nothing else. A client rebuilds a world transform by walking the parent chain itself, which is what lets it anchor a whole stage wherever it likes in its own scene. The Unreal plugin does exactly this, and deliberately lets the artist place the stage actor freely and pin it there, so the editor's own stage transform is not the client's.

Two things on the wire are absolute, and both are therefore stage-relative rather than world-relative:

- `MikanCameraNewFrameEvent` and `MikanCameraNewPropertiesEvent` (`MikanCameraEvents.h`) carry `camera_position` / `camera_forward` / `camera_up` from `CameraComponent::getStageSpaceAperturePose`. A world-space pose here would be applied a second time by the client's own stage anchor, putting the composited CG off by the stage transform.
- `MikanLightEnvironmentComponentValues`' `sh_coefficients` and `key_light_direction` (`MikanLightTypes.h`) are in the stage space of the owner scene's stage, so a stage's lighting travels with the stage. A client finds a scene's probe through `MikanSceneComponentValues.light_environment_id`. Spherical harmonics do not transform like vectors. See [conventions.md](./conventions.md) and [scene-lighting.md](./scene-lighting.md) for why a client evaluates them in Mikan space rather than converting them.

---

## Out-of-band: video frames via shared textures

Rendered frames never travel over the websocket. A client that loads the core writes its render targets through the core C API, and a managed client writes the same Spout senders itself (the contract is under "Managed clients" below). Clients on the core allocate shared render target textures through the core C API (`Mikan_AllocateCameraRenderTargetTextures` with a `MikanRenderTargetDescriptor`, then `Mikan_WriteCameraColorRenderTargetTexture` / `...Depth...` / `...Shadow...` per frame), backed by the `src/Libraries/MikanSharedTexture` library (`SharedTextureWriter.h`). A client may hand a different texture each write, as the Unreal plugin does with its staging ring, since the D3D12 writer keeps its D3D11On12 wrap of each pointer it has seen rather than rewrapping per frame, and drops them all when the client frees the render target. On the editor side, `src/Editor/Interprocess/SharedTextureReader.h` (`SharedTextureReadAccessor`) opens the same shared textures by sender name and pulls color/depth/shadow into `IMkTexture`s when `readRenderTargetTextures` sees a new frame index. A float depth buffer (`FLOAT_DEVICE_DEPTH` or `FLOAT_SCENE_DEPTH`) is packed on the client side into an RGBA8 sender as linear eye depth normalized between the camera's near and far planes, `(eyeDepth - zNear) / (zFar - zNear)` clamped below 1, the same normalization the editor's `DepthMaskNode` writes for stencils, so a client surface and a stencil at one distance compare equal in the depth mask. The websocket carries only the control traffic around this seam (the render-target requests in `MikanCameraRequests.h` and frame events); pixels move through GPU shared texture memory. See [compositor.md](./compositor.md) for how the editor consumes these frames.

A Vulkan client takes the same path with one more step, since a Spout sender is a D3D11 texture. `SpoutVulkanTextureWriter` (`SpoutVulkanTextureWriter.cpp`, beside the OpenGL, D3D11, and D3D12 writers) creates each buffer as a `D3D11_RESOURCE_MISC_SHARED` texture on a D3D11 device of its own, on the adapter whose LUID the `VkPhysicalDevice` reports, and imports that texture's KMT share handle into the client's `VkDevice` through `VK_KHR_external_memory_win32` as a dedicated allocation. A write transfers the client's image into one of two imported images per buffer on the client's queue and returns without waiting. The next write finds that transfer's fence signaled and sends its D3D11 side through the ordinary `SendTexture` path, so the client never stalls on its own GPU and the sender runs one frame behind. The fence status is the synchronization between the two APIs, and the editor's reader sees a plain Spout sender. The transfer verb follows what each sender's bytes mean, read off the `VkFormat` the client names: the color and depth buffers cross by a `vkCmdCopyImage`, so an sRGB-encoded color image stays encoded as an 8-bit color sender is read, and the shadow buffer crosses by a `vkCmdBlitImage`, which linearizes an sRGB source and writes the UNORM destination as is, the linear multiplier a shadow sender is. A copy needs the extents and the texel sizes to agree, and a write where they do not falls back to the blit, logged once when that decodes an sRGB image. link-engine is the first Vulkan client (its `mikan-studio` game hands the main view's offscreen image each frame). The client hands its device as a `MikanVulkanDeviceInterface` (instance, physical device, device, a graphics queue and its family, the device created with `VK_KHR_external_memory_win32` enabled) and each frame as a `MikanVulkanTexture` (image, layout, format, extent). Both are declared in `MikanClientCore/Public/MikanCoreVulkanTypes.h`, the one SDK header that names a Vulkan type, kept outside the Refureku-parsed set so nothing Vulkan reaches the wire or the bindings. `MikanClient.cpp` converts them at the boundary into the header-free `SharedVulkanDeviceInterface` and `SharedVulkanTexture` mirrors in `SharedTextureWriter.h`, the way it converts the render target descriptor. A depth buffer is expected as an `R32_SFLOAT` color image already holding depth, because a depth-format image cannot be copied to a color format, and the same D3D11 packer the DX11 writer uses packs it to RGBA8. volk loads `vulkan-1.dll` at runtime, so `MikanSharedTexture.dll` carries no Vulkan import and every other client is unaffected.

---

On Linux the transport is PipeWire, behind the same accessor and the same C API. Each buffer type is one video node named as its Spout sender is, and nothing else about the contract changes: the formats, the packed depth, and the publish request are the same.

- **The frame index travels with the pixels.** A PipeWire stream is a queue of buffers where a Spout sender is one texture holding the latest write, so a buffer has to say which frame it is. `MikanRenderTargetAPI::publishRenderTargetTextures` calls `Mikan_PublishCameraRenderTargetTextures` with the frame index before it sends the request, which reaches `ISharedTextureWriteAccessor::publishFrame`. The client frame index travels in the request alone. When the buffers arrive after the request, the editor holds the publish's client frame index with the pending frame and reports it once the frame is read (`SharedTextureReadAccessor::readPendingRenderTargetTextures`). A transport whose frames announce their own index has no publish to take one from, so its frames are recorded with that index as the client frame index. The writer stamps the buffers written since the last publish with the frame index, in the `seq` field of each buffer's header metadata, and sends them. The Spout writers do nothing there. A client that never publishes sends nothing.

- **A buffer follows its publish.** Publishing does not wait for the GPU. The copy into a buffer leaves a fence, the PipeWire loop watches the fence's descriptor, and the buffer is sent when the fence signals. So the publish request can reach the editor before its buffers do, where on Windows the copy has landed first.

- **Row order.** A buffer's first row is the top of the picture. The OpenGL writer turns the client's texture over in its copy, as Spout's `SendTexture` does.

- **Byte order.** An 8-bit buffer travels in the byte order its type names: `RGBA32` as `SPA_VIDEO_FORMAT_RGBA` (`DRM_FORMAT_ABGR8888`) and `BGRA32` as `SPA_VIDEO_FORMAT_BGRA` (`DRM_FORMAT_ARGB8888`). `RGBA16F` travels as `SPA_VIDEO_FORMAT_RGBA_F16`, and packed depth as RGBA. So a Vulkan writer that copies a client's image as stored sends the bytes the client rendered.

- **Zero copy needs an EGL context.** `PipeWireOpenGLTextureWriter` allocates its pool with GBM on the render node the client's EGL display names, renders into each buffer through an `EGLImage`, and sends DMA-BUFs. It offers the modifiers its context can render into, the receiver narrows the list, and the writer takes the first one an allocation succeeds with. A context made through GLX has no route to a DMA-BUF, and its frames are read back into memory buffers. A memory format is always offered last, which is also what a receiver on another GPU negotiates.

- **A buffer's layout is known when it is added.** The sender fills each buffer's chunk (offset, stride, size) when PipeWire asks for the buffer, not only when a frame is sent. A consumer may import a DMA-BUF at that point, ahead of the first frame, and obs-pwvideo does. With an empty chunk it fails the import, drops the modifier, and works its way down to memory buffers.

- **Nothing is sent until a receiver links.** The format and the pool are negotiated at link time, so a write before then returns false. A node is sized by the texture it is handed, and a client that resizes its render target gets a new node of the same name.

- **The pool is small and comes back slowly.** A node's pool is four buffers. A receiver hands one buffer back to the sender per graph cycle, and a cycle runs only when a buffer is sent, so buffers returned in a burst would otherwise leave the pool short for good. The sender runs a cycle that carries no buffer whenever it has fewer than two free.

The editor reads these nodes through `ISharedTextureReceiver` (`SharedTextureReceiver.h`, `PipeWireTextureReceiver.cpp`), which the shared texture library exports beside the writers. `SharedTextureReadAccessor` tries it first and falls to Spout where the library has no receiver, which is Windows.

- **Links.** A receiver watches the PipeWire registry and links its own input port to the output port of the node with the sender's name, whenever that node appears. It does not autoconnect, since a session manager links an unmatched video receiver to the default video source.

- **Arrival.** Buffers are taken on PipeWire's realtime thread and handed to the main thread through a lock-free queue. A receiver holds at most three unread buffers and returns older ones to the sender.

- **Matching.** A frame is read only when every buffer type the client allocated holds a buffer stamped with the published frame index. The copy into the ring's texture is a blit from the imported DMA-BUF, or an upload from a memory buffer.

- **A publish ahead of its buffers waits.** `readRenderTargetTextures` returns false and holds the frame pending. `CameraRequestHandler::readPendingRenderTargets`, called at the start of each `MikanServer::update`, reads it once the buffers are in and fires `OnClientRenderTargetUpdated` then. A pending frame is dropped when the next publish arrives or after 100 ms, and what did arrive for it is let go, so color and depth never come from different frames.

A connection may bring its own receivers, for a transport that delivers a client's frames itself rather than through a local sender. `MikanClientConnectionState::setTextureReceiverFactory` takes a `SharedTextureReceiverFactory` (`SharedTextureReader.h`), which makes an `ISharedTextureReceiver` from the sender name the accessor derives for a buffer and that buffer's type. It is empty for a local client, which reads as described above. `RenderTargetClientState::allocateRenderTargetTextures` hands the connection's factory to its accessor before `initialize`. When one is set, the accessor:

- reads the client's buffers only through the factory's receivers, whatever graphics API the descriptor names, `UNKNOWN` included
- asks the factory for a color receiver, and for depth and shadow receivers only when the descriptor allocates those buffers
- fails `initialize` when the factory gives no receiver, with no Spout fallback, since such a connection has no local sender
- matches, holds, and drops frames by the rules above

The factory lives in the editor alone. The wire protocol and the client's requests are unchanged.

The editor's own output goes out through the same OpenGL writer, with two differences it states in its `SharedTextureDescriptor`. `bListedAsSource` gives the node the media role `Production`, where a client's nodes carry `Game`. Every sender is a plain video output stream (`Stream/Output/Video`), and the role is what obs-pwvideo goes by when it offers streams to pick from, so OBS lists the editor's output and not a client's render targets. `bTopRowFirst` says the composited frame is already stored top row first, so the writer does not turn it over. The output publishes each frame it writes with a running count as the frame index, since nothing pairs its frames.

`PipeWireVulkanTextureWriter` is the Vulkan writer there, taking the same `MikanVulkanDeviceInterface` and `MikanVulkanTexture` as on Windows.

- **Pool.** Each pool buffer is a `VkImage` created on the client's device with `VK_EXT_image_drm_format_modifier`, restricted to the negotiated modifier, and exported through `VK_KHR_external_memory_fd` as a DMA-BUF. The modifiers offered are the single-plane ones the format can be copied, blitted, and drawn into.

- **Transfer.** The verb follows the Windows writer's rule: color and depth cross by `vkCmdCopyImage` where the texel sizes agree, and shadow by `vkCmdBlitImage`. A write is one command buffer submitted on the client's queue, with the source barrier waiting on every stage so it lands after the client's own work.

- **Fence.** With `VK_KHR_external_fence_fd` the transfer's fence is exported as a descriptor the PipeWire loop watches, as the OpenGL writer's is. Without it publishing waits on the fence, up to 100 ms.

- **Float depth.** `VulkanDepthPacker` packs an `R32_SFLOAT` depth image by a draw, with the encoding the OpenGL and Direct3D packers use. Its shaders are `Private/PipeWire/Shaders/depth_pack.vert` and `.frag`, checked in beside the SPIR-V compiled from them. `getPackDepthTextureResourcePtr` returns nothing, since the packed depth lives in whichever pool buffer the frame went to.

- **Memory path.** A device created without the DMA-BUF extensions, or a receiver on another GPU, gets memory buffers. The frame is converted in a scratch image, read into a host-visible buffer, and copied into the memory buffer when the fence signals.

On macOS the transport is Syphon, behind the same accessor and the same C API. Each buffer type is one Syphon server named as its Spout sender is. Syphon is built from source into `MikanSharedTexture` with its Objective-C classes renamed (`MikanSyphon...`), so a host application that loads its own Syphon framework has no class in common with it ([build.md](./build.md)).

- **A server holds the latest frame.** A Syphon server is one IOSurface that the next write draws over, as a Spout sender is one texture. No frame index travels with the pixels, and a write succeeds whether or not anything reads the server. A read that overlaps the next write can get a torn frame, part new and part old, so the editor reads when a publish request arrives. Nothing holds a client back from writing its next frame before that read. Torn frames have been seen on Apple's software renderer only.

- **The main run loop has to turn.** A server announces itself, and a client hears of servers and of new frames, through distributed notifications delivered on the main run loop. A process that never turns it is never found and never finds. An SDL or AppKit application turns it when it gathers events, which the editor and every windowed client do.

- **A surface is 8-bit BGRA.** A half float color buffer is drawn into an 8-bit one with the sRGB transfer applied, since 8-bit color is sRGB encoded where half float color is linear ([compositor.md](./compositor.md)). A half float shadow buffer is copied as it is, which clamps a factor above 1. The accessor logs it at each allocation, and the descriptor `Mikan_GetCameraRenderTargetDescriptor` gives back names `RGBA32` for both, so the editor allocates what it receives.

- **A surface's first row is the bottom of the picture.** That is how an OpenGL application publishes to Syphon, so every buffer and the editor's output read upright in any Syphon client. The OpenGL writer publishes a client's texture as it is, and one whose descriptor says `bTopRowFirst` as flipped. The Metal writer publishes every texture as flipped, since a Metal texture's first row is the top.

- **Servers are public.** A private Syphon server is not found by name, so a client's buffers are listed beside the editor's output wherever Syphon servers are offered. `bListedAsSource` has no effect here.

- **Two servers may share a name.** Syphon lists both. The receiver takes the one listed last.

`SyphonOpenGLTextureWriter.mm` is the OpenGL writer. It makes its servers on the CGL context current when the render target is allocated, not on the device pointer the client set, and packs float depth with the pass the other OpenGL writers use. A write flushes the client's commands before it publishes, since a server draws from a context of its own that shares the client's objects.

`SyphonMetalTextureWriter.mm` is the Metal writer. A Metal client's contract:

- The device interface for `MikanClientGraphicsApi_Metal` is its `id<MTLDevice>`.

- `Mikan_SetGraphicsCommandQueueInterface` takes its `id<MTLCommandQueue>`, set before the render target is allocated. The writer encodes its copies on that queue, so they run after the rendering the client committed before them. Without one the writer makes a queue of its own, which gives no such order, and says so in the log.

- A texture pointer is an `id<MTLTexture>` with `MTLTextureUsageShaderRead`, alive until the publish call returns. Color is `BGRA32` from `MTLPixelFormatBGRA8Unorm`. An sRGB format is read through its linear twin, so the stored texels cross unchanged.

- Depth is `FLOAT_DEVICE_DEPTH` from a depth format such as `MTLPixelFormatDepth32Float`, 0 at the near plane and 1 at the far, with the depth attachment stored by the pass that drew it. `SyphonMetalDepthPacker` linearizes it as the Direct3D packer does. `FLOAT_SCENE_DEPTH` is read from the red channel of a color format.

- Each frame the client commits its own command buffer for the camera's targets, then writes, then publishes. No buffer the client has enqueued on that queue may be left uncommitted at the publish call, since the writer's buffer would wait behind it. The writes of a frame share one command buffer. Publishing commits it and waits for it to complete, since Syphon tells a server's clients of a frame in the buffer's completion handler. The wait measured about 2 ms a frame on an M3 Max.

- `Mikan_GetCameraPackDepthTextureResourcePtr` gives the packed depth as an `id<MTLTexture>`, once a float depth frame has been written.

A Vulkan client has no writer on macOS and its allocation fails.

The editor reads these servers through the same `ISharedTextureReceiver` (`SyphonTextureReceiver.mm`), as a receiver that does not announce its frames. It reports a frame for any index once the server has published one, so `readRenderTargetTextures` reads on the publish request, and a publish that arrives before the server is found pends by the rule above. A copy attaches the frame's rectangle texture to a read framebuffer and blits it turned over into the ring's texture, so the editor holds the top row first as it does on Linux.

The editor's own output goes out through the OpenGL writer as the server `<spout_output_name>_color`, and reads upright in a Syphon client.

## Model geometry over HTTP

Model stencil and model shape geometry is served by `ModelGeometryRequestHandler` on the HTTP message server rather than over the websocket. A model runs to megabytes, and a websocket response that size stalls the connection it shares with every other request and event.

- `MikanModelStencilComponentValues` carries `client_holdout` (default true): whether the client draws the stencil as a holdout occluder and in its published depth. Off, the client keeps only its shadow catcher for the stencil and the editor's compositor decides occlusion per pixel against the client depth ([occlusion-matte.md](./occlusion-matte.md)).
- `MikanModelStencilComponentValues` and `MikanModelShapeComponentValues` carry a read-only `geometry_url`: the server-relative path `/geometry/stencil/<componentId>?v=<etag>` or `/geometry/shape/<componentId>?v=<etag>`, empty while the component has no loaded model.
- A client on another machine cannot reach that server. MikanTap serves the `/geometry/` paths on the client's machine, gets each file from the editor over the link, and puts its own port in the `MikanConnectedEvent` it passes on ([remote-clients.md](./remote-clients.md)).
- `MikanConnectedEvent.httpPort` is the HTTP server's port. Each runtime joins it to the host it connected to as `IMikanAPI::getHttpBaseUrl()` (C++), `MikanAPI.HttpBaseUrl` (C#) and `MikanClient.httpBaseUrl` (TypeScript), and a client fetches `<base><geometry_url>` with its own HTTP stack. The SDK fetches no geometry. Its only HTTP is the avatar uploads (see "Avatar recording" below).
- The etag is FNV-1a 64 over the model file and every diffuse texture file it references (path, size and last-write time), recorded when the model loads. The URL's `v` query and the `ETag` header both carry it, a matching `If-None-Match` answers 304, and the reply carries `Cache-Control: no-cache`.
- A component notifies `geometry_url` after a `model_path` change has reloaded the model, so the `MikanPropertyUpdateEvent` a client refetches on already carries the new etag. Notifying it beside `model_path` would publish before the reload, because the property handler hears the definition before the component does.

The reply is `model/gltf-binary`, written by `GlbMeshWriter::writeToBytes` from the resource's own triangulated meshes and built once per resource on the first request:

- one mesh and one node per triangulated mesh under one scene
- positions in the editor's world convention with no axis conversion, the same as the occlusion mesh GLB
- normals at unit length, as glTF requires. A zero-length one, which model files carry on triangles with no area, takes the normal of a triangle that uses the vertex, or up.
- texcoords stored V-down, as glTF requires
- each mesh's diffuse texture embedded in the binary chunk as an image `bufferView`, with a material naming it as `baseColorTexture` under `KHR_materials_unlit`. PNG and JPEG files are embedded as they are, other formats are re-encoded as PNG, and a mesh with no texture file has no material.

Every reply on the HTTP server carries `Access-Control-Allow-Origin: *`, and an `OPTIONS` preflight to a registered path answers 204, so browser clients (TypeScript clients) can fetch the geometry. The server binds loopback unless the user enables remote access.

## Avatar recording

A client records its avatars' poses beside a take the editor records, so the take carries the performance as well as the plate. A recording is one or more shots, each through one scene's camera. The editor tells clients when a recording and each of its shots start and stop, the client SDK appends each avatar's pose to a local file per shot beside every frame the client publishes, and once the recording stops the SDK uploads every shot's file and the avatar models to the editor over HTTP. Where the uploads land and the file's layout are in [videosources.md](./videosources.md#avatar-tracks).

The recording events are declared in `MikanRecordingEvents.h`:

- `MikanRecordingStartedEvent`: `recording_id`
- `MikanRecordingShotStartedEvent`: `recording_id`, `shot_index`, `scene_id`, `camera_id`, `frame_rate`
- `MikanRecordingShotStoppedEvent`: `recording_id`, `shot_index`
- `MikanRecordingStoppedEvent`: `recording_id`

They arrive in the order RecordingStarted, ShotStarted 0, ShotStopped 0, ShotStarted 1, ShotStopped 1, and so on, then RecordingStopped. Shot indices count from 0 within a recording. The recording id is made fresh for each recording, and it names the recording in the avatar requests and the uploads, and in its folder's `recording.json`. `TakeRecorderOutputSystem` (`src/Editor/ECS/Output/TakeRecorderOutputSystem.h`) is the registry of the session's recordings: `notifyRecordingStarted` records the folder the recording's shots share, `notifyShotStarted` records a `TakeRecordingShotInfo` with the shot's scene, camera, frame rate and folder, and `notifyShotStopped` and `notifyRecordingStopped` only publish their events, closing nothing in the registry. Each publishes its event through `RecordingRequestHandler` (`src/Editor/Server/RecordingRequestHandler.h`). A take recorder output records a shot per run of frames from one compositor, each in a folder of its own inside the recording folder, whose `shared/` folder is the recording's shared folder ([shot-export.md](./shot-export.md)). It begins a shot with the shot's first frame and stops it as it asks the shot's encoder to finish, on a change of compositor, a stop, or the output closing ([compositor.md](./compositor.md)). Each event also fires `OnRecordingEventPublished` on the system with its JSON, for editor code and tests. `MikanServer::publishMikanJsonEvent` sends the events to every connection, remote clients included.

`MikanSceneChangedEvent` in `MikanSceneEvents.h` carries `scene_id`, `scene_name` and `camera_id`, the scene's camera or `INVALID_MIKAN_ID` when it has none. `SceneObjectSystem` publishes it through `RecordingRequestHandler::publishSceneChangedEvent` each time `OnSceneActivated` fires for a valid scene, as a project loads and as the current scene changes.

The seven avatar requests in `MikanAvatarRequests.h` are handled inside the client SDK, as the render target writes are, and never reach the editor's request channel. `MikanAPI::sendRequest` offers a request to `MikanRenderTargetAPI`, then to `MikanAvatarAPI` (`MikanClientAPI/Private/MikanAvatarAPI.h`), which matches by `requestTypeName`, and only a request neither takes goes on the wire. A client holds one open avatar data buffer at a time, and every request answers a plain `MikanResponse` with a result code alone:

- `OpenAvatarDataBuffer` opens the buffer for the `recording_id` and `shot_index` of a shot started event. It fails while a buffer is open, or while the file it would write is still uploading, and needs no connection. Opening a shot again replaces that shot's closed buffer. Opening a shot of a new recording deletes the closed buffers of every other recording, and one an upload holds is deleted when that upload ends.

- `CloseAvatarDataBuffer` writes the trailer and completes the file. Poses are refused from then on, and the SDK keeps the file in its list of closed buffers until it is uploaded, a shot of another recording opens, or the client shuts down. A buffer whose write or close failed is discarded.

- `RegisterAvatar` declares an avatar by the client's own `avatar_id`: its `name`, the lowercase hex SHA-256 of its model file, its joint names, each joint's parent index (-1 for a root, parents before children), the rest pose, and its morph target names. The rest pose is seven floats per joint in model space, the rotation quaternion (x, y, z, w) then the translation in meters. These fix the layout of every pose written for the avatar. An avatar may register at any point while the buffer is open, and an id already registered answers `InvalidParam`.

- `UnregisterAvatar` ends an avatar's poses. Its id may register again.

- `WriteAvatarPose` appends one avatar's pose under the `client_frame_index` of the `PublishCameraRenderTargetTextures` it goes with: `root_transform` from model space to stage space, the space the camera's pose arrives in, `joint_poses` in model space laid out as the rest pose, and one `morph_weights` entry per morph target. An avatar not registered answers `InvalidParam`, and a count that differs from the registration `MalformedParameters`.

- `UploadAvatarDataBuffer` uploads every closed buffer of `recording_id`, one POST per shot in shot order, and answers once, with success only when every shot succeeded. Each shot that landed deletes its local file, and each that failed keeps it for the next upload of the recording to try again, unless a shot of another recording has opened since, which deletes it.

- `UploadAvatarModel` uploads a model to `recording_id` under `model_sha256`, read from `model_path`, or from `model_data` and `model_data_size` when the path is empty. The bytes are copied before the request returns, and a negative `model_data_size` answers `MalformedParameters`.

The two uploads answer `NotConnected` while the HTTP base URL is empty, which it is until `MikanConnectedEvent` arrives. Their futures complete when the upload ends rather than when the request returns. `MikanAvatarAPI` stamps the request through `MikanRequestManager::addLocalRequest`, which makes the future before the upload starts, since the worker can finish it at once. The core's completion callback then calls `completeLocalRequest` with the upload's result, from the upload worker thread. An upload that does not start is completed at once with the core's result, and a future the caller canceled is gone when its completion arrives, which drops it. `WriteAvatarPose` hands the core the rows of the column-major `MikanMatrix4f`.

The core C API in `MikanCoreCAPI.h` does the work, and states the file layout beside `Mikan_OpenAvatarDataBuffer`:

- `Mikan_OpenAvatarDataBuffer`
- `Mikan_CloseAvatarDataBuffer`
- `Mikan_RegisterAvatar`, taking a `MikanAvatarDescriptor` by pointer, whose name lists are joined with `\n`
- `Mikan_UnregisterAvatar`
- `Mikan_WriteAvatarPose`, taking the root transform as 16 floats in row major order
- `Mikan_UploadAvatarDataBuffer`
- `Mikan_UploadAvatarModel`

`MikanAvatarDataBuffer` (`MikanClientCore/Private`) owns the open file and the list of closed ones, each `<temp>/mikan_avatars_<client name>_<recording id>_<shot index>.mkavtrk` with each name's characters outside `[A-Za-z0-9._-]` replaced by `_`, behind a mutex since the upload worker takes the files and hands them back. `MikanUploadWorker` runs the uploads one at a time, each queued behind the one before, on a thread of its own that the first upload starts, so a client that never uploads holds no thread. An accepted upload's `MikanUploadCallback` is called exactly once from that thread, and a refused one never. An upload that throws completes with `GeneralError` and holds none of its files, since `MikanAvatarUploadRelease` ends each one not reached as failed. A callback may call `Mikan_Shutdown`, and since the thread cannot join itself, the worker then completes the queued uploads with `Canceled` on that thread and detaches it, and the thread exits holding only the queue state it shares with the worker. The worker POSTs through `HttpDownloader::uploadFile` and `uploadBytes` in `MikanUtility`. A 2xx reply is `Success`, a cancel `Canceled`, no reply at all `SocketError`, and any other status `RequestFailed`. `Mikan_UploadAvatarDataBuffer` runs a recording's shots as one queued upload, so its callback answers once after the last shot, with the first shot's failure if any failed. It fails with `NoData` when the recording has no closed buffer, and with `RequestFailed` while the open buffer belongs to the recording or one of its files is already uploading. `Mikan_OpenAvatarDataBuffer` refuses a negative shot index with `InvalidParam`. `Mikan_Shutdown` cancels the running upload, completes the queued ones with `Canceled`, and then deletes every buffer, the open one included, since nothing can upload them any more. On Windows the POST runs in WinHTTP's asynchronous mode and checks for the cancel every 50 ms, so a server that does not answer holds the shutdown no longer than that. `Mikan_Initialize` deletes what a crash left: the client's own buffer files whose last write is over a day old. The age also protects a running client whose name begins with this one's and an underscore, since its files match the same pattern.

In C#, `MikanAvatarAPI.cs` routes the requests to an `IMikanAvatarDataWriter`, the seam `MikanAPI.AvatarDataWriter` exposes. The parameterless `MikanAPI()` installs `MikanNativeAvatarDataWriter`, which calls the core through `MikanCoreNative.cs`. `MikanAPI(transport, renderTargetWriter)` installs none, and with no writer every avatar request answers `RequestFailed`, so a managed host installs `MikanManagedAvatarDataWriter` after `Initialize`. The upload futures complete the same way, through `MikanRequestManager.AddLocalRequest` and `CompleteLocalRequest`, called from the native worker thread. `AddLocalRequest` makes its `TaskCompletionSource` with `RunContinuationsAsynchronously`, so a continuation never runs on that thread. The native writer hands the core one delegate that lives as long as the process, with each upload's own completion carried in the userdata as a `GCHandle`. The TypeScript runtime has no local handling, so it sends these requests on the wire, where no handler is registered and the editor answers `UnknownFunction`.

`MikanManagedAvatarDataWriter` (`bindings/csharp`) is the core's writer in managed code alone, for a host that loads no Mikan DLL. It uses no file access, interop, or thread of its own, so it compiles into a Unity package and a Warudo mod. It is constructed with the client name the avatars route checks and an `IMikanAvatarUploadTransport`. It keeps the core's rules and refusal codes and writes the same bytes, the trailer included, but holds each closed shot's track in memory, so the shot an upload still holds is a buffer rather than a file. A new recording drops the closed shots of the others as the core does, and with no files there is nothing to delete at startup or shutdown. Nothing depends on a file name, since the avatars route names the stored track from its query arguments. The transport is the host's: two calls, `PostBytes` and `PostFile`, that POST a byte array or a file's content to a URL as `application/octet-stream` and call back once with a `MikanAvatarPostOutcome` and the HTTP status, from any thread and possibly before the call returns. The writer builds both routes with the core's percent encoding and trailing slash strip, runs the uploads one at a time in the order it accepted them, and maps each outcome as the core does:

- a reply with a 2xx status is `Success`, and any other status `RequestFailed`
- no reply at all is `SocketError`
- a cancel is `Canceled`
- a transport that throws, or cannot send the body, is `GeneralError`

It differs from the core where the core reads memory or files. `UploadAvatarModel` takes a model from `model_path` only and answers `InvalidParam` when the path is empty, since reading `model_data` would take interop. A path that names no file fails in the upload's completion rather than at the call. The writer also refuses with `MalformedParameters` an array shorter than its count, which the core cannot check, and it has no shutdown, so an upload under way at exit ends whenever its transport does. `unit_test_suite_csharp` gives the core's writer and the managed one the same calls and compares their files byte for byte where `MikanClientCore` loads beside the suite, which its build arranges on Windows, and checks the managed writer's rules and uploads against a fake transport everywhere.

`RecordingRequestHandler` serves the two upload routes on the HTTP message server:

```
POST /recordings/avatars?recording=<id>&shot=<index>&client=<client name>   body: the avatar track file
POST /recordings/models?recording=<id>&sha256=<model sha256>                 body: the model file
```

A missing `shot` is shot 0. Both are streaming routes shaped like the asset upload route ([videosources.md](./videosources.md#uploading-takes-from-the-phone)). Once the headers are in, a hop to the main thread asks `TakeRecorderOutputSystem::findShot` for the shot's folder, or `findSharedFolder` for the recording's shared folder on the models route, and checks the client. The body streams into a hidden temporary file in that folder's `avatars/` subfolder, which the hop creates. Once the body has landed, a model body is hashed on the HTTP thread and removed when it does not match its `sha256`. A second hop then moves the body into place, a track as `avatars/<client>_<recording id>_<shot index>.mkavtrk` in the shot's folder, replacing a file of the same name, and a model as `avatars/<sha256>.vrm` in the shared folder. A model already there holds the same bytes, so the upload drops its body and answers as stored, which lets every client upload the models it used without coordinating. The shot may still be writing its members, and joins the upload once they are written. A recording is found when an output of `TakeRecorderOutputSystem` began it this editor session, wherever its folders lie, since the registry is the authority on where its uploads go. `client` has to equal the `clientId` of a connected client. The registry outlives a project unload, so an upload for an earlier project's recording is accepted once another project is loaded, and refused while none is. Once a file is in place, the system's `notifyAvatarTrackPlaced` or `notifyAvatarModelPlaced` runs on the main thread and asks for the join. The reply is `{"storedPath": "<path>", "replaced": bool}` on 200, the path project relative when the file is in the project and absolute otherwise, and `{"error": "..."}` otherwise:

- 400: a missing or empty argument, a `shot` that is not a non-negative integer, a `sha256` that is not 64 lowercase hex digits, an empty body, or a model body that does not hash to its `sha256`
- 403: a `client` no connected client holds, on the avatars route
- 404: a recording or shot the editor does not know
- 405: a verb other than POST
- 409: the destination is held open by a reader
- 500: the shot or shared folder is missing, or the move failed
- 503: no project is loaded
- 504: the main thread did not answer within 10 seconds

A remote client receives the recording events but reaches the editor's HTTP server only through the paths MikanTap serves on its machine, which are the `/geometry/` paths, so it has no route to upload to.

---

## Client side

A client may be compiled without RTTI, as an Unreal module is on Linux. Nothing in the client API compares the type information of an object the client built: `MikanRenderTargetAPI::tryProcessRequest` matches the render target requests by `requestTypeName`, which each request's constructor records, and a client matches events by `eventTypeName`.

A C++ client calls `IMikanAPI::createMikanAPI()`, `init(...)`, then `connect()` (defaults) or `connect(host, port)`, and drives everything through `sendRequest(MikanRequest&)`, which returns a `MikanResponseFuture` keyed by `requestId`. Events arrive by polling `fetchNextEvent(MikanEventPtr&)` each frame. The C# (`bindings/csharp/MikanAPI.cs`, `MikanRequestManager.cs`, `MikanEventManager.cs`) and TypeScript (`bindings/typescript/MikanClient.ts`, `MikanRequestManager.ts`, `MikanEventManager.ts`) runtimes mirror this shape over the same JSON protocol, using the generated types in `Generated/` and `types/` respectively. Under the hood all three serialize the request struct's fields as the `params` object of a JSON-RPC request whose `method` is the struct name, send it as a websocket text frame, and match responses back to futures by `id`. Each runtime records the expected response type when it sends (the generated request classes carry the type their `ResponseType` property names), reads `result` into that type, and on an `error` builds a base `MikanResponse` with `resultCode` from `error.data.resultCode`. Events are typed from `method`. The C++ runtime's `MikanClient::textResponseHandler` hands the envelope id to the C callback `MikanTextResponseCallback`, whose signature did not change.

The C# runtime reaches the wire through two seams, both chosen when `MikanAPI` is constructed. `IMikanTransport` carries the messages: `MikanNativeTransport` drives the native client library through the P/Invokes in `MikanCoreNative.cs`, which name it `MikanClientCore` with no extension so that each runtime resolves `MikanClientCore.dll`, `libMikanClientCore.so`, or `libMikanClientCore.dylib`, and `MikanWebSocketTransport` speaks the protocol from managed code alone over `System.Net.WebSockets.ClientWebSocket`. `IMikanRenderTargetWriter` owns the shared texture senders: `MikanNativeRenderTargetWriter` is the native library's, and a managed host supplies its own. A writer that has to be told where a frame's buffers end also implements `IMikanRenderTargetPublisher`, which `MikanRenderTargetAPI` calls ahead of sending `PublishCameraRenderTargetTextures`. The native writer does, since on Linux it stamps the frame index on the buffers it queues. The interface is separate so a managed writer written before it keeps compiling. The parameterless `MikanAPI()` is the native pair, which is what every consumer before the managed path was built against. `MikanClientTestCSharp --managed` runs the test client on the websocket transport, rendering locally and publishing nothing, so the managed transport is exercised against a live editor without a host engine.

The three native files and the parameterless constructor (`MikanAPI.Native.cs`, `MikanAPI` being `partial`) live in `bindings/csharp/Native/`, and nothing outside that folder names them. A host that forbids P/Invoke compiles the bindings without it and constructs `MikanAPI` with a managed transport and its own writer.

### C# serialization

The C# runtime never reflects on a type, so it compiles into hosts that forbid `System.Reflection` and `System.IO`, such as a Warudo plugin mod, whose mod tools reject any IL reference into those namespaces (including `Type.Name`, which is declared on `System.Reflection.MemberInfo`). The generator does the work reflection used to:

- Every generated class derives from `MikanSerializableObject` (directly, or through its reflected parent or `PolymorphicStruct`) and overrides four members over its own fields, each calling its base first:
	- `WriteFields(JObject)` and `ReadFields(JObject)`, in wire order
	- `TryGetField(name, out value)` and `TrySetField(name, value)`, by wire field name, the set converting through `MikanJson.TryAssign` (the value as is, an int for an enum, or `Convert.ChangeType`)

- `MikanJson` holds the wire rules the generated members call: lists as arrays, maps as arrays of `{key, value}`, a `PolymorphicObject` as `{class_name, value}`, a null string written as `""`, a missing field on read an error. Nested containers compose by passing element conversions as lambdas.

- Each enum gets an `internal static class <Enum>Json`. Its writer names a value the way the C++ serializer does, through `rfk::Enum::getEnumValue`, which settles names that share a value (`MikanAPIResult`'s `InvalidSceneID` and `InvalidStageID`). Its reader takes an integer or any of the names.

- `MikanTypeRegistry` creates an object from its wire type name. The generated `Generated/MikanTypeRegistry.cs` registers every generated class, and a hand-written polymorphic type calls `Register` before it is read. The event and request managers create events and responses through it, and `ReadPolymorphic` creates a `class_name`'s instance through it. A polymorphic value names itself through the generated `RuntimeClassName` override.

Pointer fields (`IntPtr`, only on the `Write*RenderTargetTexture` requests and `UploadAvatarModel`, which the C# runtime handles locally) throw if serialized, and `ulong` is unsupported as on every client. The generator fails rather than emit a field type it cannot serialize. `unit_test_suite_csharp` round-trips every registered type filled with distinct values, so a generator change that breaks a type's symmetry fails there.

### Managed clients

A client that loads no Mikan DLL has two contracts to keep, both of which the native library otherwise keeps for it.

The transport contract, from `WebsocketInterprocessMessageClient.cpp` and `WebsocketClientMessageTransport.cpp`:

- The URL is `ws://<host>:<port>`, `ws://127.0.0.1:8080` by default, with the sub-protocol `Mikan-<ClientAPIVersion>` (`Mikan-1`) on the handshake. The server echoes that sub-protocol only when it was among the client's offers, since RFC 6455 has a client fail the handshake when the server names one it did not offer; a client that offered none, such as a browser running the OpenRPC inspector, gets no sub-protocol header and is accepted with a warning. `MikanConnectedEvent.isClientCompatible` reports whether any offered `Mikan-<N>` meets `MIKAN_MIN_ALLOWED_CLIENT_API_VERSION`; the connection is never refused.
- Every frame in both directions is a JSON-RPC 2.0 text frame. A runtime logs and drops a binary frame.
- A frame with `id` and `result` or `error` is a response, a frame with `method` and no `id` is an event. A response whose id is not an integer is dropped by the C++ runtime with an error log.
- A close is surfaced to the event parser as the string `disconnect:<code>:<reason>`, which `MikanEventManager` turns into `MikanDisconnectedEvent` in every runtime.
- The server pings every connection every 5 seconds and closes one whose pong has not arrived by the next ping (code 1011, reason `Ping timeout`), so a client that leaves the network without a close frame is torn down, with any connection-scoped state such as alignment watches and return feeds, within about 10 seconds. A managed client answers pings; every websocket library does so by default except Network.framework, where `autoReplyPing` must be set.
- The editor sends `MikanConnectedEvent` once the connection is up, so connect returns at once and that event is the signal.

The shared texture contract, for a client that writes Spout senders itself instead of calling the core C API (`SharedTextureUtility.cpp`, `CameraRequestHandler.cpp`, `SpoutDXDepthTexturePacker.cpp`):

- The editor opens a camera's senders by name after `AllocateCameraRenderTargetTextures`: `<clientId>_camera<N>_color`, `<clientId>_camera<N>_depth`, and `<clientId>_camera<N>_shadow`, where `clientId` is the name the client initialized with and stamped into `MikanClientInfo.clientId`, and `N` is the camera id. The editor sizes each receiver from the sender, so the descriptor's sizes are what the client intends to send, not a promise.
- Color and shadow are `RGBA32` or `BGRA32` senders (or `RGBA16F` where the Spout library allows it). An 8-bit color buffer is sRGB encoded, as 8-bit color is, and the editor decodes it when it composites; a half float color buffer is linear. A shadow buffer is a linear multiplier at either depth and is never decoded, so a client writes it, and a packed depth buffer, without an sRGB conversion. Depth from a managed client is `PACK_DEPTH_RGBA`: the client packs `zNorm = min((eyeDepth - zNear) / (zFar - zNear), 0.999999)` into an RGBA8 texture as `frac(float4(1, 255, 65025, 16581375) * zNorm)` with the `yzww * 1/255` carry subtracted, the encoding the native packer and the editor's `DepthMaskNode` both use, so a client surface and a stencil at one distance compare equal in the depth mask. The float depth types are the native packer's inputs and have no meaning for a sender written by the client.
- `PublishCameraRenderTargetTextures` with the frame index is what pairs the senders' contents with a video frame, and its client frame index names them for the avatar join. The Spout frame counter plays no part in it, so a client publishes only once the GPU copy into its senders has landed.

Native clients build against the client SDK in `dist/ClientSDK/Win64`, or `dist/ClientSDK/Linux64` on Linux ([build.md](./build.md)), whose headers are an explicit list in `cmake/ClientSdk.cmake`: all of `MikanClientAPI/Public`, the four `MikanClientCore/Public` headers, and the six `MikanSerialization/Public` headers the API headers include. That list is the supported native surface, and a new client-facing header reaches clients only once it is added there. The `ClientSdkConsumer` build catches the case where an SDK header includes a repo header the list lacks, but not a new header nothing in the SDK includes yet.

A C++ consumer stamps `requestTypeName` in the request struct's inline constructor. With `ENABLE_MIKANAPI_REFLECTION` the name comes from the Refureku archetype, and without it (the Unreal plugin and any other consumer that ships only the public headers) `MikanAPITypes.h` stringifies the class name instead, which is the same string. The inline constructor is what runs in an optimized consumer build, so the header must produce the name in both configurations or the server answers `UnknownFunction` and the future times out.
