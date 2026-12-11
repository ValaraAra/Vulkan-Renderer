#pragma once

#include "models.h"

#include <cstdint>
#include <glm/glm.hpp>

struct DemoSceneSettings
{
	uint32_t seed = 1;
	uint32_t objectCount = 10000;
	uint32_t occluderCount = 300;

	float worldRadius = 200.0f;

	// Box sizes (in meters)
	float minObjectSize = 0.5f;
	float maxObjectSize = 4.0f;
	float minOccluderSize = 5.0f;
	float maxOccluderSize = 60.0f;
};

Model generateDemoScene(const DemoSceneSettings& settings);
