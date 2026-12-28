// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.IO;
using System.Net.Http;
using System.Net.Http.Headers;
using System.Threading.Tasks;
using MikanXR;

namespace Mikan
{
	// The managed avatar writer's posts over HttpClient. Each post runs on the thread pool and
	// answers from there, so the writer's completions arrive off the client's own thread, as
	// they do from the native upload worker.
	public class TestHttpAvatarUploadTransport : IMikanAvatarUploadTransport
	{
		private readonly HttpClient _httpClient;

		public TestHttpAvatarUploadTransport(HttpClient httpClient)
		{
			_httpClient = httpClient;
		}

		public void PostBytes(string url, byte[] body, MikanAvatarPostCompleted onCompleted)
		{
			Post(url, () => new ByteArrayContent(body), onCompleted);
		}

		public void PostFile(string url, string filePath, MikanAvatarPostCompleted onCompleted)
		{
			Post(url, () => new StreamContent(File.OpenRead(filePath)), onCompleted);
		}

		private void Post(string url, Func<HttpContent> makeContent, MikanAvatarPostCompleted onCompleted)
		{
			Task.Run(async () =>
			{
				MikanAvatarPostOutcome outcome;
				int httpStatus = 0;

				HttpContent content = null;
				try
				{
					content = makeContent();
					content.Headers.ContentType = new MediaTypeHeaderValue("application/octet-stream");

					using (HttpResponseMessage response = await _httpClient.PostAsync(url, content).ConfigureAwait(false))
					{
						outcome = MikanAvatarPostOutcome.Responded;
						httpStatus = (int)response.StatusCode;
						if (!response.IsSuccessStatusCode)
						{
							string reply = await response.Content.ReadAsStringAsync().ConfigureAwait(false);
							Console.WriteLine($"ERROR: Upload to {url} answered {httpStatus}: {reply}");
						}
					}
				}
				catch (OperationCanceledException)
				{
					// Nothing here cancels a post, so this is HttpClient's timeout
					Console.WriteLine($"ERROR: Upload to {url} timed out");
					outcome = MikanAvatarPostOutcome.NoResponse;
				}
				catch (HttpRequestException e)
				{
					Console.WriteLine($"ERROR: Upload to {url} failed: {e.Message}");
					outcome = MikanAvatarPostOutcome.NoResponse;
				}
				catch (Exception e)
				{
					// Such as a model file that could not be read
					Console.WriteLine($"ERROR: Upload to {url} could not be sent: {e.Message}");
					outcome = MikanAvatarPostOutcome.Failed;
				}
				finally
				{
					content?.Dispose();
				}

				onCompleted(outcome, httpStatus);
			});
		}
	}
}
