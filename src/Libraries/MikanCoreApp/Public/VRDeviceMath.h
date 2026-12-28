// SPDX-AI-Disclosure: ai-generated
// SPDX-AI-Provider: Anthropic

#pragma once

#include <cmath>

struct VRDevicePosition
{
	float x= 0.0f;
	float y= 0.0f;
	float z= 0.0f;
};

struct VRDeviceQuat
{
	float w= 1.f;
	float x= 0.f;
	float y= 0.f;
	float z= 0.f;
};

// OpenGL right-handed coordinate system
// +X = Right
// +Y = Up
// -Z = Forward
// World Units = Meters
struct VRDevicePose
{
	VRDevicePosition position;
	VRDeviceQuat orientation;
};

// The pose a fraction of the way from one pose to another: a straight line between
// the positions, and the shortest arc between the orientations
inline VRDevicePose VRDevicePose_interpolate(const VRDevicePose& from, const VRDevicePose& to, float blend)
{
	const VRDeviceQuat& a= from.orientation;
	VRDeviceQuat b= to.orientation;

	// A quaternion and its negation are the same orientation, so take the nearer one
	float cosHalfAngle= a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
	if (cosHalfAngle < 0.f)
	{
		b= {-b.w, -b.x, -b.y, -b.z};
		cosHalfAngle= -cosHalfAngle;
	}

	// Orientations this close together are blended linearly, where the arc's weights lose precision
	float weightA= 1.f - blend;
	float weightB= blend;
	if (cosHalfAngle < 0.9995f)
	{
		const float halfAngle= std::acos(cosHalfAngle);
		const float sinHalfAngle= std::sin(halfAngle);

		weightA= std::sin((1.f - blend) * halfAngle) / sinHalfAngle;
		weightB= std::sin(blend * halfAngle) / sinHalfAngle;
	}

	VRDeviceQuat orientation= {weightA * a.w + weightB * b.w, weightA * a.x + weightB * b.x,
							   weightA * a.y + weightB * b.y, weightA * a.z + weightB * b.z};
	const float length= std::sqrt(orientation.w * orientation.w + orientation.x * orientation.x
								  + orientation.y * orientation.y + orientation.z * orientation.z);
	if (length > 0.f)
	{
		orientation= {orientation.w / length, orientation.x / length, orientation.y / length, orientation.z / length};
	}

	VRDevicePose result;
	result.position= {from.position.x + (to.position.x - from.position.x) * blend,
					  from.position.y + (to.position.y - from.position.y) * blend,
					  from.position.z + (to.position.z - from.position.z) * blend};
	result.orientation= orientation;

	return result;
}

// A rectangle on the floor, in meters, in the space it is given with
struct VRPlayArea
{
	float minX= -1.f;
	float maxX= 1.f;
	float minZ= -1.f;
	float maxZ= 1.f;
};
