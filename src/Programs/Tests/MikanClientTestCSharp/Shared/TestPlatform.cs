// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System;
using System.Runtime.InteropServices;

namespace Mikan
{
	public static class TestPlatform
	{
		public static bool IsWindows => Environment.OSVersion.Platform == PlatformID.Win32NT;
		public static bool IsLinux => RuntimeInformation.IsOSPlatform(OSPlatform.Linux);
		public static bool IsMacOS => RuntimeInformation.IsOSPlatform(OSPlatform.OSX);
	}
}
