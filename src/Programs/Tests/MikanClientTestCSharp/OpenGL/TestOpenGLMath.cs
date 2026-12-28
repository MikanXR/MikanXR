// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

using System.Numerics;
using MikanXR;

namespace Mikan
{
	// System.Numerics matrices are row vector matrices stored row by row, which is the memory
	// layout OpenGL reads as the column vector matrix of the same transform. They upload as they
	// are, and they compose left to right: world * view * projection.
	public static class TestOpenGLMath
	{
		public static Vector3 ToVector3(MikanVector3f v)
		{
			return new Vector3(v.x, v.y, v.z);
		}

		// The OpenGL frustum, with clip space depth running -1 to 1. Matrix4x4's own perspective
		// builders target a 0 to 1 depth range, which would leave the device depth the editor
		// linearizes in the wrong range.
		public static Matrix4x4 CreateFrustum(float left, float right, float bottom, float top, float zNear, float zFar)
		{
			Matrix4x4 m = new Matrix4x4();
			m.M11 = 2.0f * zNear / (right - left);
			m.M22 = 2.0f * zNear / (top - bottom);
			m.M31 = (right + left) / (right - left);
			m.M32 = (top + bottom) / (top - bottom);
			m.M33 = -(zFar + zNear) / (zFar - zNear);
			m.M34 = -1.0f;
			m.M43 = -2.0f * zFar * zNear / (zFar - zNear);
			return m;
		}

		// fx, fy - focal lengths in pixels
		// cx, cy - principal point in pixels
		public static Matrix4x4 CameraIntrinsicsToProjection(
			float fx, float fy, float cx, float cy, float width, float height, float zNear, float zFar)
		{
			float left = -cx * zNear / fx;
			float right = (width - cx) * zNear / fx;
			float bottom = -(height - cy) * zNear / fy;
			float top = cy * zNear / fy;

			return CreateFrustum(left, right, bottom, top, zNear, zFar);
		}
	}
}
