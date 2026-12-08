# Remote clients

A remote client is a sender on another machine whose pictures reach the editor over a peer connection. The one kind built is MikanTap in Spout mode: a person on another PC points MikanTap at a transparent Spout2 sender, and its picture is the texture of a Remote Spout Texture Source in the editor, with color and alpha and no depth or shadow.

Nothing in `MikanClientAPI` or `MikanClientCore` changes for a remote client.

---

## The pieces

- **MikanTap** (`MikanXR/MikanTap`) runs on the other machine. It holds the transport and codec libraries both ends use, and the app that reads a Spout sender and sends it. A collaborator gets it as `MikanTap_<version>_Win64.zip` from the repository's [releases page](https://github.com/MikanXR/MikanTap/releases), extracts it into a folder of its own and runs `MikanTap.exe`. Nothing needs installing.

- **MikanRelay** (`MikanXR/MikanRelay`) is where the two ends meet. The editor opens a lobby and gets a code, the person at the other end types the code, and the lobby carries the few messages that set the peer connection up. The lobby also hands out TURN servers when the relay holds a key for them.

- **`MikanRemoteClient`** (`src/Plugins/MikanRemoteClient`) is the optional plugin that owns the networking and the video decoding. It implements `IRemoteClientHost` (`MikanCoreApp`) over the MikanTap libraries and libdatachannel. The editor links neither.

- **`RemoteClientService`** (`src/Editor/Interprocess`) is the app-level service `MainWindow` owns. It loads the plugin on first use and opens, answers and closes invitations for whoever asks.

- **`RemoteClientInvitation`** (`src/Editor/Interprocess`) holds one invitation on the service for its owner: open, accept, reject, close, the status, and the newest picture. Letting it go closes the invitation.

- **`RemoteInvitationKeeper`** (`src/Editor/Interprocess`) decides when an owner that keeps its invitation open opens one. It keeps time and opens nothing itself.

- **`RemoteSpoutTextureSourceComponent`** (`src/Editor/ECS/TextureSource`) is the texture source. It owns one invitation and a texture, and copies each picture into it.

- **`RemoteClientMessageTransport`** and **`RemoteVideoTextureReceiver`** carry a remote Mikan client, which nothing opens yet. See [A remote Mikan client](#a-remote-mikan-client).

## Invitations

Each remote client has an invitation: one relay lobby, with one code, for one client. `IRemoteClientHost.h` names the states an invitation moves through.

- The service opens an invitation and the plugin creates its lobby. The code arrives in the invitation's status a moment later.

- A client that joins waits in `clientWaiting`. Nothing of it is taken until a person accepts it. A rejected client is told the reason.

- An accepted client connects, directly where the two networks allow it and through the relay's TURN servers where they do not.

- An invitation that ends stays readable, with its reason, until it is closed.

Closing an invitation never blocks the main thread. The plugin tears the connection down on a thread of its own.

### A code that stays

An invitation serves one client and its lobby closes with it, so each invitation is a new lobby. What makes the code last from one to the next is the relay, which holds a lobby's code for the secret that opened it (MikanRelay's `docs/protocol.md`, Held lobbies).

- `RemoteClientSettings::holdSecret` asks for a held lobby, and `heldCode` names the code to open it under again. The plugin passes both to the MikanTap libraries.

- The relay gives the same code back while it still holds it for that secret. It holds a code for 30 days from the moment the editor last left the lobby, and each open renews that.

- A code no longer held, or never this secret's, is replaced by a new held code. Nothing fails: `RemoteClientStatus::lobbyCode` is the code there is, and `bIsCodeHeld` says the relay holds it.

- A relay that does not speak the version with held lobbies gives an ordinary lobby. `bIsCodeHeld` is then false and the code is new each time.

- While the editor is away, a tap that joins the code is told the owner is away and keeps trying, where a code no lobby has ends its attempt.

An invitation has a kind, `eRemoteClientInvitationKind`, given when it is opened:

- **`picture`**: the client sends pictures and nothing else. It raises no client connection, and anything it sends on the message channel is dropped. A Remote Spout source opens this kind.

- **`client`**: the client is a Mikan client. Once connected it is a client connection. Nothing opens this kind yet.

## The Remote Spout texture source

A Remote Spout Texture Source is added from the Sources folder like a Spout or CEF source, and wired into a compositor graph with a color node. Like every texture source it names no camera: the compositor that reads it passes its own, and this source ignores it. One source therefore serves any scene.

- **The invitation belongs to the source.** `open_invitation` opens one, `accept_client` and `reject_client` answer the client that waits on it, and `close_invitation` ends it. An invitation serves one client, so an ended one is replaced by opening again. The invitation is not saved with the project, and each session opens its own.

- **Its code is the source's own.** Every invitation a source opens asks the relay for the code it holds for that source, so a collaborator is given a code once. The source keeps two things for this in its definition, saved with the project:
	- `lobby_secret`, 64 hexadecimal characters drawn the first time an invitation is opened. It is what proves the code is this source's, so it is no property, appears in no panel and is read by no command. Whoever has the project file has it, and can open the code.
	- `held_lobby_code`, the code the relay last told the source it holds. The source writes it when a lobby opens under another code: the first time, and after a hold has run out.

- **Keeping the invitation open.** With `keep_invitation_open` on, the source opens its invitation without being asked: when the project loads, and again after an invitation ends. `RemoteInvitationKeeper` times it from the component's `update`, since a component has no project-loaded moment and the first project loads before the service has started.
	- the first invitation opens as soon as the service is not known to be unavailable
	- one that ends after its lobby had opened, such as one whose client left, is replaced 2 seconds later
	- one that ends before its lobby opened is replaced after a wait that doubles from 2 seconds to 60, and a lobby that opens starts the waits over
	- a source whose switch is off asks nothing of the service, so it never loads the plugin

	`close_invitation` turns the switch off, since a source that keeps its invitation open would otherwise open another at once. Turning the switch off closes nothing.

- **The picture.** `RemoteClientService::update` runs first in `MainWindow::update`, and the texture source systems tick ahead of the compositor. Each tick a connected source takes the newest picture the plugin holds and copies it into the texture it owns, reallocating when the picture's size changes. The texture is freed whenever the client is not connected, so the color node's fallback draws before a client arrives and after it leaves.

- **Saved properties.** `max_bitrate_kbps` is the most the client's video may use, 300 to 50000 with a default of 8000. `force_relay` takes only a relayed path, for testing the relay, and is not shown in the panel. Both are read when an invitation is opened. `keep_invitation_open` is off by default. `held_lobby_code` is saved and read-only: the source sets it, and no person, command or undo does.

- **Live properties.** The invitation as it stands this tick is readable through read-only properties, which undo ignores:
	- `invitation_state` (`none` with no invitation)
	- `lobby_code`
	- `is_code_held`
	- `client_name`
	- `end_reason`
	- `invitation_error`
	- `is_relayed`
	- `is_link_too_slow`
	- `round_trip_ms`
	- `target_bitrate_kbps`
	- `actual_bitrate_kbps`
	- `picture_width`
	- `picture_height`
	- `frames_received`
	- `frames_unshowable`

Every property the source adds is hidden from the client API, and the component keeps the base `MikanTextureSourceValues` struct, so a client application sees a texture source with a name and nothing more.

The source's panel (`GuiPanel_RemoteSpoutTextureSourceComponent`) shows the saved bitrate and the Keep Invitation Open switch, then the invitation as name and value rows: the lobby code with a copy button and a mark when the relay holds it, the state, the client's name, and while the client is connected the path, bitrate, round trip, picture size and frame counts, with a mark when the link is too slow. Its buttons follow the state: Invite with no invitation or an ended one, Accept and Reject while a client waits, and Close whenever an invitation exists. When the service is known to be unavailable the panel shows the reason with Invite disabled. It asks without loading the plugin, so drawing the panel does not load it.

## The accept question

A client that reaches `clientWaiting` raises a question with its name and lobby code, once for each invitation. `RemoteClientAcceptPrompt`, which the project stage ticks each frame, asks it whatever panel is open. A rejected client is sent a fixed English reason, since it is read on the other machine. The question closes itself when the invitation leaves `clientWaiting` by any other route: the source's buttons, an automation command, or the client leaving.

## Pictures

The client's picture crosses the link as H.264. The frame is an atlas twice the picture's width: color in the left half, alpha in the right half as brightness. MikanTap's `codec/TapVideo.h` states the layout.

- The plugin decodes on its own thread and unpacks the atlas to 8-bit RGBA, first row at the top, color sRGB-encoded, alpha as the client sent it.

- After a lost or damaged frame the decoder goes on returning pictures that are wrong, with no sign that they are. The plugin therefore gives the editor only pictures that arrived whole, and the last good one stands until the stream has recovered at a keyframe.

- The first row at the top is the row order every source texture has ([conventions.md](./conventions.md)), so the picture is copied in as it arrives and a color node shows it upright with `vertical_flip` off, as for a Spout source.

- The color node's alpha mode says whether the alpha is straight or premultiplied ([compositor.md](./compositor.md)).

## Bitrate and loss

The MikanTap libraries hold the stream to what the link can carry and repair what it loses. None of it is the editor's code.

- The receiving end measures how long frames queue on the way and asks the sender for a bitrate, between a floor and the invitation's maximum.

- Lost packets are asked for again, and packets that arrive out of order are put back in order, before a frame is decoded.

- A link that stays at the floor is too slow to be of use. `RemoteClientStatus::bIsLinkTooSlow` says so.

## Settings and commands

- `remoteClientRelayUrl` in `AppSettingsConfig` is the relay invitations are opened on. The default is `wss://relay.mikanxr.org`. It is edited in the Remote Clients section of the Project Settings panel, and applies to invitations opened afterwards.

- A source's maximum bitrate is its own saved property, as above.

- Automation drives a source with the generic component commands, and `remote status` reports whether the plugin is available ([automation.md](./automation.md)).

## A remote Mikan client

MikanTap's client mode, where a Mikan client on the other machine connects to the tap as it would to the editor, is not built. The editor's side of it is, and stays under test, reached by an invitation of the `client` kind.

- When such an invitation reaches `connected`, `RemoteClientMessageTransport`, a transport under `InterprocessMessageServerMux`, raises the connect socket event for the connection id `remote-<invitation id>`, with the same `Mikan-<version>` argument a websocket handshake gives. `MikanServer` creates the connection's `MikanClientConnectionState` in its connect handler, as for any client. Each message the client sends becomes one request frame, and replies and events go back through the plugin. When the invitation ends or is closed, the transport raises the disconnect event.

- The transport sets the connection's texture receiver factory, which gives a `RemoteVideoTextureReceiver` for the connection's color sender name. That receiver copies the newest picture into the client's color render target.

- The connection reaches only an allowed set of requests, built from the request structs' reflected names in `RemoteClientMessageTransport`. Any other method is answered `UnknownFunction` and logged, without reaching its handler. The set limits requests only: every event the editor publishes goes to the connection too. It is a limit on what an accepted client can do, and not authentication.
	- `InitClientRequest`
	- `DisposeClientRequest`
	- `GetComponentListRequest`
	- `GetCameraProperties`
	- `AllocateCameraRenderTargetTextures`
	- `PublishCameraRenderTargetTextures`
	- `FreeCameraRenderTargetTextures`

- A client's name becomes its client id, which the editor's client sources are keyed by. A client that joins a `client` invitation under a name another `client` invitation's client already holds, waiting or connected, is turned away by `RemoteClientService` with the reason, and nobody is asked about it. `InitClientRequest` also answers `AlreadyConnected` to any connection that asks for a client id another connection holds.

The source that will open these invitations is `RemoteClientTextureSourceComponent`. Like a local client, a remote client will take its camera from the active compositor through the frame events, so one remote client can serve several scenes and cameras.

## Build

`MIKAN_WITH_REMOTE_CLIENT` builds the plugin ([build.md](./build.md)). It is on by default on Windows when libdatachannel is in `deps/`, and the release build requires it. A build without the plugin starts normally, and `RemoteClientService` reports remote clients as unavailable with the reason.

## Limits

- The editor receives on Windows only. The plugin decodes with the Microsoft H.264 decoder.
- A remote Spout source has color and alpha only, in 8 bits, up to 2048 pixels wide.
- Its pictures are free-running. They are not paired with the editor's video frames.
- The picture is copied into its texture on the main thread, from memory.
- A source's lobby code lasts 30 days from the editor's last use of it. A source left longer than that is given a new one.
- A source's secret is in the project file in the clear. A project shared with someone shares the right to open its sources' codes.
- A tap that drops while connected does not rejoin on its own. The person presses Connect again, and it then waits for the editor if it has to.
