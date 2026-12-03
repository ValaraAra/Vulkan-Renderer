#pragma once

#include <glm/glm.hpp>
#include <array>

struct AABB
{
	glm::vec3 center;
	glm::vec3 extent;
};


using FrustumPlanes = std::array<glm::vec4, 6>;
FrustumPlanes extractFrustumPlanes(const glm::mat4& viewProjection);

AABB transformAABB(const glm::mat4& worldMatrix, const AABB& local);
bool isAABBVisible(const FrustumPlanes& planes, const AABB& aabb);