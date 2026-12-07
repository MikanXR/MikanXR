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
//   - each request frame the MikanTap app sends parses as JSON-RPC, names a method the remote
//     transport allows, and reads strictly into its request struct with the fields it carries
bool run_remote_client_service_tests();
