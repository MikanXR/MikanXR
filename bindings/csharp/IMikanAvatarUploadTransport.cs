// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

namespace MikanXR
{
	// How a POST the transport accepted ended
	public enum MikanAvatarPostOutcome
	{
		// The server answered, with the status the callback carries
		Responded,
		// The server was never heard from: no connection, or the connection dropped before a reply
		NoResponse,
		// The host abandoned the post
		Canceled,
		// The transport could not send the body, such as a file it could not read
		Failed
	}

	// Called once per post. httpStatus is the server's status for Responded and 0 otherwise.
	public delegate void MikanAvatarPostCompleted(MikanAvatarPostOutcome outcome, int httpStatus);

	// The HTTP half of MikanManagedAvatarDataWriter, which the host supplies, since the writer
	// itself holds no network or file access. Each post sends its body as
	// application/octet-stream. The transport calls onCompleted exactly once for each post, from
	// any thread, and it may call it before the post call returns. A post call that throws counts
	// as a post that failed, and a call to onCompleted after that is ignored.
	public interface IMikanAvatarUploadTransport
	{
		// The writer keeps the array to post again after a failure, so the transport only reads it
		void PostBytes(string url, byte[] body, MikanAvatarPostCompleted onCompleted);

		// The body is the file's content, read by the transport
		void PostFile(string url, string filePath, MikanAvatarPostCompleted onCompleted);
	}
}
