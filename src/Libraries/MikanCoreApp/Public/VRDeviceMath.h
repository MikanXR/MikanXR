#pragma once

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

// A rectangle on the floor, in meters, in the space it is given with
struct VRPlayArea
{
	float minX= -1.f;
	float maxX= 1.f;
	float minZ= -1.f;
	float maxZ= 1.f;
};
