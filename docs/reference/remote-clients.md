# Remote clients

A remote client is a client on another machine. Its messages and its pictures reach the editor over a peer connection in place of the websocket and a shared texture. The first kind is MikanTap in Spout mode: a person on another PC points MikanTap at a transparent Spout2 sender, and it appears in the editor as a client with a color buffer and no depth or shadow.

Nothing in `MikanClientAPI` or `MikanClientCore` changes for a remote client. It speaks the same JSON-RPC as a websocket client, and the editor's request handlers cannot tell the two apart.

---

## The pieces

- **MikanTap** (`MikanXR/MikanTap`) runs on the other machine. It holds the transport and codec libraries both ends use, and the app that reads a Spout sender and sends it.

- **MikanRelay** (`MikanXR/MikanRelay`) is where the two ends meet. The editor opens a lobby and gets a code, the person at the other end types the code, and the lobby carries the few messages that set the peer connection up. The lobby also hands out TURN servers when the relay holds a key for them.

- **`MikanRemoteClient`** (`src/Plugins/MikanRemoteClient`) is the optional plugin that owns the networking and the video decoding. It implements `IRemoteClientHost` (`MikanCoreApp`) over the MikanTap libraries and libdatachannel. The editor links neither.

- **`RemoteClientService`** (`src/Editor/Interprocess`) is the app-level service `MainWindow` owns. It loads the plugin on first use, opens and answers invitations, and feeds the two classes below once a frame.

- **`RemoteClientMessageTransport`** is a transport under `InterprocessMessageServerMux`. It turns a connected invitation into a client connection.

- **`RemoteVideoTextureReceiver`** is the `ISharedTextureReceiver` a remote connection's render target reads from.

## Invitations

Each remote client has an invitation: one relay lobby, with one code, for one client. `IRemoteClientHost.h` names the states an invitation moves through.

- The editor opens an invitation and the plugin creates its lobby. The code arrives in the invitation's status a moment later.

- A client that joins waits in `clientWaiting`. Nothing of it is taken until the editor accepts it. A rejected client is told the reason.

- A client's name becomes its client id, `MikanTap-<name>`, which the editor's client sources are keyed by. A client that joins under a name another invitation's client already holds, waiting or connected, is turned away by `RemoteClientService` with the reason, and nobody is asked about it. `InitClientRequest` also answers `AlreadyConnected` to any connection that asks for a client id another connection holds.

- An accepted client connects, directly where the two networks allow it and through the relay's TURN servers where they do not.

- An invitation that ends stays readable, with its reason, until it is closed.

Closing an invitation never blocks the main thread. The plugin tears the connection down on a thread of its own.

## From invitation to client connection

`RemoteClientService::update` runs first in `MainWindow::update`, ahead of `MikanServer::update`. It polls the plugin's events and hands them to the transport, which the mux then drains in the same frame.

- When an invitation reaches `connected`, the transport raises the connect socket event for the connection id `remote-<invitation id>`, with the same `Mikan-<version>` argument a websocket handshake gives. `MikanServer` creates the connection's `MikanClientConnectionState` in its connect handler, as for any client.

- Later in that same `MikanServer::update`, before it hands out the connection's first request, the transport sets the connection's texture receiver factory.

- Each message the client sends becomes one request frame. Replies and events go back through the plugin.

- When a connected invitation ends or is closed, the transport raises the disconnect event, and `MikanServer` tears the client down as it does for a closed websocket.

The transport's `initialize` and `dispose` do nothing to invitations, so a remote client stays connected when the allow-remote setting restarts the websocket server.

## What a remote connection may call

A remote connection reaches only the requests Spout mode needs. Any other method is answered `UnknownFunction` and logged, without reaching its handler.

- `InitClientRequest`
- `DisposeClientRequest`
- `GetComponentListRequest`
- `GetCameraProperties`
- `AllocateCameraRenderTargetTextures`
- `PublishCameraRenderTargetTextures`
- `FreeCameraRenderTargetTextures`

The set is built from the request structs' reflected names in `RemoteClientMessageTransport`. It limits requests only: every event the editor publishes to its clients goes to a remote client too.

This is a limit on what an accepted client can do, and not authentication. Who may connect is decided by a person accepting each invitation.

## Pictures

The client's picture crosses the link as H.264. The frame is an atlas twice the picture's width: color in the left half, alpha in the right half as brightness. MikanTap's `codec/TapVideo.h` states the layout.

- The plugin decodes on its own thread and unpacks the atlas to 8-bit RGBA, first row at the top, color sRGB-encoded, alpha as the client sent it.

- After a lost or damaged frame the decoder goes on returning pictures that are wrong, with no sign that they are. The plugin therefore gives the editor only pictures that arrived whole, and the last good one stands until the stream has recovered at a keyframe.

- The client publishes with frame index -1, the free-running index. `RemoteVideoTextureReceiver` answers every frame index alike: it holds the newest picture the plugin has, and copies it into the client's color texture when `SharedTextureReadAccessor` reads. The texture is resized to each picture before the copy, so a client may change its picture's size at any time.

- The factory gives a receiver for the connection's color sender name only. A remote client that asks for depth or shadow fails its allocation.

From there the picture is an ordinary client color texture. The person at the editor adds a Client Texture Source, sets its client to the remote client's id, and points a color node at it, as for any client ([compositor.md](./compositor.md)). The color node's alpha mode says whether the alpha is straight or premultiplied.

## Bitrate and loss

The MikanTap libraries hold the stream to what the link can carry and repair what it loses. None of it is the editor's code.

- The receiving end measures how long frames queue on the way and asks the sender for a bitrate, between a floor and the invitation's maximum.

- Lost packets are asked for again, and packets that arrive out of order are put back in order, before a frame is decoded.

- A link that stays at the floor is too slow to be of use. `RemoteClientStatus::bIsLinkTooSlow` says so.

## Settings and commands

- `remoteClientRelayUrl` in `AppSettingsConfig` is the relay invitations are opened on. The default is `wss://relay.mikanxr.org`. It is edited in the Remote Clients panel.
- `remoteClientMaxBitrateKbps` is the most one client's video may use. The default is 8000. It is edited in the Remote Clients panel, between 300 and 50000.
- Both settings apply to invitations opened afterwards.
- The `remote` automation namespace opens, lists, accepts, rejects and closes invitations ([automation.md](./automation.md)).

## The panel

The Remote Clients panel of the project stage (`GuiPanel_RemoteClients`) is the GUI over `RemoteClientService`. It is laid out as the component panels are, in groups of name and value rows, since an editor seldom has more than a few remote clients. A Settings group holds the two settings, an Invite button follows it, and each invitation is a group named for its client and lobby code. The group shows the code, state and client name, then the path, bitrate, round trip, picture size and frame counts while the client is connected, with a mark when the link is too slow. When the service is known to be unavailable, the panel shows the reason and nothing else. It asks the service without loading the plugin, so drawing the panel does not load it.

A client that reaches `clientWaiting` raises a question with its name and lobby code, once per invitation. The project stage asks it each frame, whatever panel is open. A rejected client is sent a fixed English reason, since it is read on the other machine. The group's Accept and Reject buttons are the second route to the same answer. The question closes itself when the invitation leaves `clientWaiting` by any other route: its group's buttons, an automation command, or the client leaving.

## Build

`MIKAN_WITH_REMOTE_CLIENT` builds the plugin ([build.md](./build.md)). It is on by default on Windows when libdatachannel is in `deps/`, and the release build requires it. A build without the plugin starts normally, and `RemoteClientService` reports remote clients as unavailable with the reason.

## Limits

- The editor receives on Windows only. The plugin decodes with the Microsoft H.264 decoder.
- A remote client has color and alpha only, in 8 bits, up to 2048 pixels wide.
- A remote client is free-running. Its pictures are not paired with the editor's video frames, so it suits a camera that does not move.
- The picture is copied into its texture on the main thread, from memory.
