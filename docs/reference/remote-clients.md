<!--
SPDX-AI-Disclosure: ai-generated
SPDX-AI-Provider: Anthropic
-->

# Remote clients

A remote client is a sender on another machine whose pictures reach the editor over a peer connection. MikanTap is the sender, in one of two modes:

- **Spout mode.** A person on another machine points MikanTap at a transparent shared texture sender, and its picture is the texture of a Remote Shared Texture Source in the editor, with color and alpha and no depth or shadow.

- **Client mode.** A Mikan client on the other PC, such as MikanStudio, connects to MikanTap as it would to the editor. MikanTap passes its requests on and sends its color, depth and shadow as video, and the client's render target is what a Remote Client Texture Source gives the compositor.

Nothing in `MikanClientAPI` or `MikanClientCore` changes for a remote client.

---

## The pieces

- **MikanTap** (`MikanXR/MikanTap`) runs on the other machine. It holds the transport and codec libraries both ends use, and the app that reads a Spout sender or stands in for the editor and sends what it gets. A collaborator gets it from the repository's [releases page](https://github.com/MikanXR/MikanTap/releases), and nothing needs installing. What it reads as a sender, and how it is had, differ by platform:
	- Windows: a Spout2 sender. `MikanTap_<version>_Win64.zip`, extracted into a folder of its own, holds `MikanTap.exe`
	- macOS: a Syphon server, named as its application's name and then its own. `MikanTap_<version>_MacArm64.zip` holds the signed and notarized `MikanTap` app, for Apple silicon on macOS 14 or newer
	- Linux: a PipeWire video node. There is no release, so it is built from source

	The wire is the same on all three, so a tap on one platform sends to an editor on another. A Mikan client in client mode publishes its color, depth and shadow as three of the platform's senders, which the tap reads in their place.

- **MikanRelay** (`MikanXR/MikanRelay`) is where the two ends meet. The editor opens a lobby and gets a code, the person at the other end types the code, and the lobby carries the few messages that set the peer connection up. The lobby also hands out TURN servers when the relay holds a key for them.

- **`MikanRemoteClient`** (`src/Plugins/MikanRemoteClient`) is the optional plugin that owns the networking and the video decoding. It implements `IRemoteClientHost` (`MikanCoreApp`) over the MikanTap libraries and libdatachannel. The editor links neither.

- **`RemoteClientService`** (`src/Editor/Interprocess`) is the app-level service `MainWindow` owns. It loads the plugin on first use and opens, answers and closes invitations for whoever asks.

- **`RemoteClientInvitation`** (`src/Editor/Interprocess`) holds one invitation on the service for its owner: open, accept, reject, close, the status, and the newest picture. Letting it go closes the invitation.

- **`RemoteInvitationKeeper`** (`src/Editor/Interprocess`) decides when an owner that keeps its invitation open opens one. It keeps time and opens nothing itself.

- **`RemoteInvitationTextureSourceComponent`** (`src/Editor/ECS/TextureSource`) is the base of the two texture sources. It owns one invitation, the saved code and secret, the Keep Invitation Open switch, and the properties and functions that drive them.

- **`RemoteSharedTextureSourceComponent`** is the source for Spout mode. It owns a texture and copies each picture into it. It was the Remote Spout Texture Source through editor release `v2026.12.07`. `ProjectConfig::readFromJSON` reads a project's sources from the old system and pool names, and a graph's texture source property reads the old `remote_spout` type. A save writes the current names.

- **`RemoteClientTextureSourceComponent`** is the source for client mode. It owns no texture: it reads the connected client's render target from the client sources.

- **`RemoteClientMessageTransport`** and **`RemoteVideoTextureReceiver`** make a remote Mikan client a client connection and fill its render target. See [A remote Mikan client](#a-remote-mikan-client).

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

- **`picture`**: the client sends pictures and nothing else. It raises no client connection, and anything it sends on the message channel is dropped. A Remote Shared source opens this kind.

- **`client`**: the client is a Mikan client behind a tap. Once connected it is a client connection. A Remote Client source opens this kind.

The kind sets the stream layout the invitation asks for, `eRemoteClientStreamLayout` in `RemoteClientSettings`. A tap in the other mode names the other layout and is turned away when the link opens, with a reason that says which mode each end is in.

## The Remote Shared texture source

A Remote Shared Texture Source is added from the Sources folder like a Spout or CEF source, and wired into a compositor graph with a color node. Like every texture source it names no camera: the compositor that reads it passes its own, and this source ignores it. One source therefore serves any scene.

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
	- `frames_per_second`, the pictures received over the last second, 0 with no client connected

Every property the source adds is hidden from the client API, and the component keeps the base `MikanTextureSourceValues` struct, so a client application sees a texture source with a name and nothing more.

The source's panel (`GuiPanel_RemoteInvitationTextureSourceComponent`, which the panel of each of the two sources derives from) shows the saved bitrate and the Keep Invitation Open switch, then the invitation as name and value rows: the lobby code with a copy button and a mark when the relay holds it, the state, the client's name, and while the client is connected the path, bitrate, round trip, picture size, frame counts and frame rate, with a mark when the link is too slow. Its buttons follow the state: Invite with no invitation or an ended one, Accept and Reject while a client waits, and Close whenever an invitation exists. When the service is known to be unavailable the panel shows the reason with Invite disabled. It asks without loading the plugin, so drawing the panel does not load it. Under the invitation it has the Show Texture Source Settings button every texture source has, which opens the preview below.

## Previewing a remote source

`show_texture_source_settings` on either remote source pushes `AppStage_TextureSourceSettings`, the stage the local Spout and client sources preview in. It draws one buffer of the source across the viewport, beside the source's own panel, so the invitation can be opened, answered and closed from the stage and the link's figures are in view with the picture.

- **What is drawn is what the compositor reads.** The stage asks the source through the texture getters a graph node uses, so a Remote Shared source shows the texture it owns and a Remote Client source shows the client's render target as rebuilt from the atlas. The atlas itself never reaches the editor and is not shown.

- **The buffers.** The stage's Display Buffer choice offers Color and Alpha for every source, and Depth and Shadow for a source that says it carries them (`TextureSourceComponent::getHasDepthAndShadowSources`), which a Remote Client source and a local client source do. Alpha is the color buffer's alpha as a gray. Depth is drawn unpacked. Shadow is drawn as the opaque picture it is.

- **No camera is named.** The stage is given no camera, so a Remote Client source shows the newest render target of its client, whichever camera that is for.

- **The client keeps rendering.** The stage pauses every compositor, and with them the frame events a paired client renders on. It sends its own frame events for the camera the source names (`getPreviewCameraId`, the first camera the connected client renders), as it does for a local client's camera. A client that has yet to render for any camera is sent the events of the current scene's compositor's camera, since a client allocates its render target when it first hears of a camera. Those events carry no frame index, so a client reads as free-running while the stage is open, and is paired again on return. On leaving, the stage sends the camera's properties event when the camera's clients run free, since no compositor would send such a client another frame event and it would wait for one. A Spout sender needs none.

- **With no texture** the viewport shows one line that says where the source stands: no invitation, waiting for a client with the code, a client waiting to be accepted, connecting, connected with no picture yet, connected with nothing for the chosen buffer, or ended with the reason. `RemoteInvitationTextureSourceComponent::getStanding` gives that standing, and the Pipeline panel's status rule reads the same one.

- **The accept question is not asked here.** The project stage asks it, and it is not the one ticking. The panel's Accept and Reject buttons answer the client.

## The accept question

A client that reaches `clientWaiting` raises a question with its name and lobby code, once for each invitation. `RemoteClientAcceptPrompt`, which the project stage ticks each frame, asks it whatever panel is open. A rejected client is sent a fixed English reason, since it is read on the other machine. The question closes itself when the invitation leaves `clientWaiting` by any other route: the source's buttons, an automation command, or the client leaving.

## Pictures

The client's picture crosses the link as H.264. The frame is an atlas twice the picture's width: color in the left half, alpha in the right half as brightness. MikanTap's `codec/TapVideo.h` states the layout.

A `client` invitation's atlas has a strip of four half-size tiles under that picture: depth twice, the client's shadow, and one unused.

- Depth is the client's normalized depth, 0 at its camera's near plane and 1 at the far plane. One tile carries it in 219 steps. The other carries the same depth as a triangle wave of 16 runs over the range, and the two together resolve about one part in 3500.

- A depth sample is the nearest pixel of its 2 by 2 block that the client drew color on. The samples around what was drawn are filled with its depth, so the codec meets no step at a silhouette.

- The plugin puts depth back in the client API's packed form, `PACK_DEPTH_RGBA`, which is what the depth node reads from a local client. No near or far plane crosses the link.

- A shadow crosses as a brightness, read from its red channel, so a colored shadow arrives gray.

- Depth and shadow arrive at half the color picture's size in each direction.

For either kind:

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

In MikanTap's client mode a Mikan client on the other machine connects to the tap as it would to the editor: the tap listens on port 8080 of that machine alone, passes each request to the editor over the link's message channel, and passes replies and events back. The client and its bindings are unchanged. The editor reaches it through an invitation of the `client` kind.

- When such an invitation reaches `connected`, `RemoteClientMessageTransport`, a transport under `InterprocessMessageServerMux`, raises the connect socket event for the connection id `remote-<invitation id>`, with the same `Mikan-<version>` argument a websocket handshake gives. `MikanServer` creates the connection's `MikanClientConnectionState` in its connect handler, as for any client. Each message the client sends becomes one request frame, and replies and events go back through the plugin. When the invitation ends or is closed, the transport raises the disconnect event.

- The transport sets the connection's texture receiver factory, which gives a `RemoteVideoTextureReceiver` for each of the connection's color, depth and shadow sender names. The three share one `RemoteClientPictureFeed`, which takes a new picture only when every receiver has consumed the last one or none has, so a frame's color, depth and shadow are of one atlas. A receiver that stops consuming holds the others for 100 ms at most. The feed takes the newest picture until one carries a published index, and from then on takes them in the order they were sent.

- The connection reaches only an allowed set of requests, built from the request structs' reflected names in `RemoteClientMessageTransport`. Any other method is answered `UnknownFunction` and logged, without reaching its handler. The set is what a client needs to join, read the scene it renders into, and send its pictures. It changes nothing in the editor. It is a limit on what an accepted client can do, and not authentication.
	- `InitClientRequest`
	- `DisposeClientRequest`
	- `GetAppStageInfo`
	- `GetComponentListRequest`
	- `ComponentGetValuesRequest`
	- `SystemGetValuesRequest`
	- `SetPropertyNotifyMode`
	- `SetLightDMXDataSubcription`
	- `GetCameraProperties`
	- `AllocateCameraRenderTargetTextures`
	- `PublishCameraRenderTargetTextures`
	- `FreeCameraRenderTargetTextures`

- **Frame events follow what the tap can do.** `ClientCameraEventGate` on the connection's `MikanClientConnectionState` sends a remote connection the camera's properties event in place of a frame event, and only when the properties differ from the last ones it was sent for that camera. When the tap says it can pair, the transport turns frame events on for the connection at a pace of about 30 a second ([A tracked camera](#a-tracked-camera)). Every other event the editor publishes goes to the connection as to any client.

- **Two names.** The invitation's `clientName` is the name the tap's owner gave their machine, shown to the person who accepts. The client id is what the Mikan client says in its `InitClientRequest`, and is what the editor's client sources are keyed by. `RemoteClientService::getConnectedClientId` gives the second for an invitation, empty until the client has said it.

- A tap that joins a `client` invitation under a display name another `client` invitation's tap already holds, waiting or connected, is turned away by `RemoteClientService` with the reason, and nobody is asked about it. `InitClientRequest` answers `AlreadyConnected` to any connection that asks for a client id another connection holds, so two remote clients of one application cannot both be served.

- **Model geometry.** A client fetches a model stencil's mesh over HTTP from the port in `MikanConnectedEvent` ([wire-protocol.md](./wire-protocol.md)), which means nothing on another machine. The tap serves that port's `/geometry/` paths itself and puts its own port in the event it passes to the client. It asks the editor for each file with a control message on the message channel, and `RemoteClientService` answers with the bytes `ModelGeometryRequestHandler` would serve, in parts, or with a refusal and its reason. Only `/geometry/` paths are answered, and a file over 64 MB is refused.

- **Control messages.** A message on the channel that begins with the tap's control prefix is the tap's own and never reaches the request router. MikanTap's `transport/TapControl.h` states the prefix and the messages.

## A tracked camera

Behind a camera whose effective frame sync mode is video-frame sync, a remote client's frames are paired with the editor's video frames by frame index, as a local client's are ([compositor.md](./compositor.md)). The client and its bindings do not change.

- **The tap says it can pair.** A tap in client mode sends the control message `can pair` when its link connects. `RemoteClientHost` records it as `RemoteClientStatus::bCanPairFrames`, and `RemoteClientMessageTransport::enableFrameEventsForPairingClients` then turns frame events on for that connection, once. A tap that does not say so gets no frame events, and its client runs free.

- **Frame events are paced.** A remote connection gets a frame event no sooner than 30 ms after the last, with 16 ms of slack for a late frame (`ClientCameraEventGate::setFrameEventPace`). A 30 fps video passes whole. Behind a 60 fps video the client gets about every other frame, and the frames between draw the client's newest picture and count as missed.

- **The index rides the picture.** The client publishes under the frame index of the event it rendered. The tap reads that index from the publish request and sends it in the video frame that carries the render, in a unit of its own beside the frame tag. A free-running publish carries -1. A tap sends a client's picture when the client publishes it, and again only after 100 ms with no new one.

- **The picture's arrival is the read.** The publish request crosses the message channel ahead of its picture, so it reads nothing. `RemoteVideoTextureReceiver::announcesFrames` tells `SharedTextureReadAccessor` to read on arrival: each tick `readPendingRenderTargetTextures` asks the receiver for an arrived frame's index (`peekArrivedFrame`), reads it, and reports that index to `OnClientRenderTargetUpdated`, which stamps the client's texture ring. One picture is read a tick. The plugin holds up to four decoded pictures in order, and drops a repeat of a published index it already holds.

- **The video queue has to cover the round trip.** The compositor draws frame N when `video_frame_queue_size` frames are queued behind it, and does not wait. A client frame that arrives L video frames behind the newest queued one needs a queue of L + 1, and a frame that misses draws the client's newest picture. Nothing resizes the queue. `ClientFrameLagTracker` measures L for every client render target, local or remote, and the Remote Client source reports it.

- **Mode.** The camera's frame sync mode chooses, as for a local client. A properties event in place of a frame event returns the client to free-running, and the next frame event pairs it again.

- **Older ends.** A tap that cannot pair runs free against this editor. A tap that can pair runs free against an editor that does not turn frame events on, which passes over the control message and the extra unit in the stream.

## The Remote Client texture source

A Remote Client Texture Source is added from the Sources folder and wired into a compositor graph with color and depth nodes, as a local client's source is. It shares everything about its invitation with the Remote Shared source: the functions, the code that stays, the Keep Invitation Open switch, the saved and live properties, the panel and the accept question.

- **It holds no texture.** A graph node asks it for a camera's color, depth or shadow, and it gives what `ClientSourceManager` holds for the connected client's id and that camera. With no client connected, or one that has yet to say who it is, it gives nothing and the node's fallback draws.

- **One source serves any camera.** Like a local client, the remote client allocates a render target for the camera of the active compositor, and the node passes the compositor's camera when it asks.

- **A graph made for a local client needs its nodes repointed.** A `ClientTextureSourceComponent` names a client id. A node that reads from one does not find the same application arriving through a tap, so the graph's color and depth nodes have to name the Remote Client source.

- **Frame sync readout.** Under a connected invitation the panel shows whether the client is paired or free-running, how many video frames behind its frames arrive, the queue size that lag needs against the camera's video source's `video_frame_queue_size`, with a warning when the queue is shorter, and the frames that missed. The same values are the read-only properties `is_paired`, `frame_lag`, `needed_queue_size`, `camera_queue_size` and `missed_frames`, hidden from the client API. `needed_queue_size` is the worst lag of the last few seconds plus one.

- **A free-running client behind a moving camera lags it.** Its picture arrives later than the camera's pose by the link's delay. That is the case with a tap that cannot pair, or a camera set to free-running.

- **`picture_width` and `picture_height`** are the color picture's size as it crossed, after the tap fitted it to 1920 wide. The client's own render target may be larger.

What an accepted remote client can read is the scene it renders into: stages, scenes, anchors, stencils, cameras, lights and the DMX data of lights it subscribes to. A person who accepts a client shares that.

## Build

`MIKAN_WITH_REMOTE_CLIENT` builds the plugin ([build.md](./build.md)). It is on by default on Windows when libdatachannel is in `deps/`, on macOS when OpenSSL is in `deps/`, and on Linux when FFmpeg is in `deps/`, and every release build requires it. A build without the plugin starts normally, and `RemoteClientService` reports remote clients as unavailable with the reason.

## Limits

- The plugin decodes with the Microsoft H.264 decoder on Windows, with VideoToolbox on macOS, and on Linux with the software H.264 decoder of the FFmpeg the editor ships.
- A Remote Shared source has color and alpha only, in 8 bits, up to 2048 pixels wide.
- A remote client's color is fitted to 1920 pixels wide, and its depth and shadow are half that size each way.
- A Remote Shared source's pictures are free-running. A remote client's are paired with the editor's video frames only at up to about 30 frames a second, and only when the video queue covers the link's round trip.
- A paired client's picture that stops changing is not sent again in finer detail, since a repeat of a published index is dropped on arrival.
- One remote client of an application at a time: a second with the same client id is refused.
- A model's geometry is read and answered on the main thread.
- The picture is copied into its texture on the main thread, from memory.
- A source's lobby code lasts 30 days from the editor's last use of it. A source left longer than that is given a new one.
- A source's secret is in the project file in the clear. A project shared with someone shares the right to open its sources' codes.
- A tap that drops while connected does not rejoin on its own. The person presses Connect again, and it then waits for the editor if it has to.
