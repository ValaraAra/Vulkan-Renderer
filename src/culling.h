#pragma once

#include <glm/glm.hpp>

struct AABB
{
	glm::vec3 center;
	glm::vec3 extent;
};

AABB transformAABB(const glm::mat4& worldMatrix, const AABB& local);
