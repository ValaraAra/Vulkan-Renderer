#include "culling.h"

// Based on Gribb-Hartmann
FrustumPlanes extractFrustumPlanes(const glm::mat4& viewProjection)
{
	const glm::mat4 rows = glm::transpose(viewProjection);

	// Left, Right, Bottom, Top, Near, Far
	FrustumPlanes planes{
		rows[3] + rows[0],
		rows[3] - rows[0],
		rows[3] + rows[1],
		rows[3] - rows[1],
		rows[2],
		rows[3] - rows[2],
	};

	for (glm::vec4& plane : planes)
	{
		plane /= glm::length(glm::vec3(plane));
	}

	return planes;
}

// Based on Arvo
AABB transformAABB(const glm::mat4& worldMatrix, const AABB& local)
{
	const glm::mat3 rotationScale(worldMatrix);

	return {
		.center = glm::vec3(worldMatrix * glm::vec4(local.center, 1.0f)),
		.extent = glm::abs(rotationScale[0]) * local.extent.x + glm::abs(rotationScale[1]) * local.extent.y
				  + glm::abs(rotationScale[2]) * local.extent.z,
	};
}

bool isAABBVisible(const FrustumPlanes& planes, const AABB& aabb)
{
	for (const glm::vec4& plane : planes)
	{
		const float distance = glm::dot(glm::vec3(plane), aabb.center) + plane.w;
		const float radius = glm::dot(glm::abs(glm::vec3(plane)), aabb.extent);

		// Fully outside the plane
		if (distance + radius < 0.0f) { return false; }
	}

	return true;
}
