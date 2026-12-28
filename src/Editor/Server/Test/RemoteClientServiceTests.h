// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

// Validates the remote client service, its message transport, and its texture receiver over a
// fake host, with a real client message server, no network, no plugin, and no GL context:
//   - a connected invitation raises one connect event for remote-<id>, which reaches its handler
//   - a connected invitation's message reaches its method's handler, and the reply goes back
//     through the host to that invitation
//   - a method outside the allowed set never reaches its handler and is answered with an error
//   - a message from an invitation that is not connected is dropped
//   - a connected invitation that ends, or is closed, raises one disconnect event with a code
//     and a reason, and a closed one is closed on the host
//   - a service with no host reports why and opens no invitation
//   - the texture receiver takes the newest picture, holds it until discarded, and answers
//     false everywhere once its invitation is closed. Its copy into a texture needs GL and is
//     not covered here.
//   - an invitation's kind names the stream layout the host opens it with
//   - a Remote Client source asks for a client invitation and a Remote Shared source for a
//     picture one, each with its definition's bitrate, relay choice, secret and held code
//   - a client's color, depth and shadow receivers read one shared picture, depth and shadow at
//     the aux size, and a newer picture is taken only once every receiver has consumed the
//     current one or none has. The transport's factory needs a running server and is not
//     covered here.
//   - a remote connection is allowed the requests that read the editor's state, and no others
//   - a connection that takes no frame events is sent a camera's properties only when they
//     change, while a local one takes frame events. The publish loop over the server's
//     connections needs a running server and is not covered here.
//   - a client invitation's request for a /geometry/ file is answered with the bytes the
//     resolver gives, and any other path, a missing model, or a picture invitation is refused
//   - each request frame the MikanTap app sends parses as JSON-RPC, names a method the remote
//     transport allows, and reads strictly into its request struct with the fields it carries
bool run_remote_client_service_tests();
