#include "culling.h"

// Based on Arvo's method
AABB transformAABB(const glm::mat4& worldMatrix, const AABB& local)
{
	const glm::mat3 rotationScale(worldMatrix);

	return {
		.center = glm::vec3(worldMatrix * glm::vec4(local.center, 1.0f)),
		.extent = glm::abs(rotationScale[0]) * local.extent.x
			+ glm::abs(rotationScale[1]) * local.extent.y
			+ glm::abs(rotationScale[2]) * local.extent.z,
	};
}
