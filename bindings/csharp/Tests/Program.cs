// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;

namespace MikanXR
{
	class Program
	{
		static int Main(string[] args)
		{
			bool success = true;
			Console.WriteLine("Running Unit Tests.");

			SerializationUnitTests serializationTests = new SerializationUnitTests();
			success &= serializationTests.RunAllTests();
			MikanAPIUnitTests mikanAPITests = new MikanAPIUnitTests();
			success &= mikanAPITests.RunAllTests();
			MikanAvatarAPIUnitTests mikanAvatarAPITests = new MikanAvatarAPIUnitTests();
			success &= mikanAvatarAPITests.RunAllTests();
			MikanManagedAvatarDataWriterUnitTests managedAvatarWriterTests = new MikanManagedAvatarDataWriterUnitTests();
			success &= managedAvatarWriterTests.RunAllTests();

			if (success)
			{
				Console.WriteLine("All Unit Tests Passed.");
			}
			else
			{
				Console.WriteLine("Some Unit Tests Failed!");
			}

			return success ? 0 : 1;
		}
	}
}
