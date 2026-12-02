using System;

namespace Mikan
{
	public static class TestPlatform
	{
		public static bool IsWindows => Environment.OSVersion.Platform == PlatformID.Win32NT;
	}
}
