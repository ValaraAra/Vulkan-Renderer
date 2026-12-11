#include "demo.h"

#include "axes.h"
#include "culling.h"

#include <array>
#include <cmath>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <random>
#include <vector>

namespace
{
struct Occluder
{
	glm::vec3 position;
	glm::quat inverseRotation;
	glm::vec3 extent;
};

// Unit cube faces
constexpr std::array<glm::vec3, 6> FaceNormals{Axis::X, -Axis::X, Axis::Y, -Axis::Y, Axis::Z, -Axis::Z};
constexpr std::array<glm::vec2, 4> FaceCorners{
	glm::vec2(-1.0f, -1.0f),
	glm::vec2(1.0f, -1.0f),
	glm::vec2(1.0f, 1.0f),
	glm::vec2(-1.0f, 1.0f),
};

constexpr float OccluderCellSize = 32.0f;

// Max attempts before accepting an overlap
constexpr uint32_t MaxPlacementAttempts = 16;

// Smallest per-axis scale relative to size
constexpr float MinStretch = 0.25f;

constexpr std::array<glm::vec3, 8> Palette{
	glm::vec3(0.85f, 0.30f, 0.25f),
	glm::vec3(0.95f, 0.60f, 0.20f),
	glm::vec3(0.90f, 0.85f, 0.30f),
	glm::vec3(0.35f, 0.75f, 0.35f),
	glm::vec3(0.25f, 0.70f, 0.75f),
	glm::vec3(0.30f, 0.45f, 0.85f),
	glm::vec3(0.60f, 0.40f, 0.80f),
	glm::vec3(0.75f, 0.75f, 0.75f),
};

// Random float [0, 1)
float randomFloat(std::mt19937& rng)
{ return static_cast<float>(rng() >> 8) * 0x1p-24f; }

// Random vec3 [0, 1)
glm::vec3 randomVec3(std::mt19937& rng)
{ return glm::vec3{randomFloat(rng), randomFloat(rng), randomFloat(rng)}; }

// Random point inside a sphere (rejection sampled)
glm::vec3 randomInSphere(std::mt19937& rng, float radius)
{
	glm::vec3 point(1.0f);

	while (glm::dot(point, point) > 1.0f)
	{
		point = 2.0f * randomVec3(rng) - 1.0f;
	}

	return radius * point;
}

// Random size between min and max (log scale, stretched per axis)
glm::vec3 randomScale(std::mt19937& rng, float minSize, float maxSize)
{
	const float size = minSize * std::pow(maxSize / minSize, randomFloat(rng));
	return size * glm::mix(glm::vec3(MinStretch), glm::vec3(1.0f), randomVec3(rng));
}

// Occluder grid cell of a point (XZ)
glm::ivec2 gridCell(const glm::vec3& point, const glm::vec2& origin, const glm::ivec2& size)
{
	const glm::ivec2 cell(glm::floor((glm::vec2(point.x, point.z) - origin) / OccluderCellSize));
	return glm::clamp(cell, glm::ivec2(0), size - 1);
}
} // namespace

Model generateDemoScene(const DemoSceneSettings& settings)
{
	Model model;

	// Unit cube (flat normals)
	for (const glm::vec3& normal : FaceNormals)
	{
		const glm::vec3 tangent(normal.z, normal.x, normal.y);
		const glm::vec3 bitangent = glm::cross(normal, tangent);
		const uint32_t base = static_cast<uint32_t>(model.vertices.size());

		for (const glm::vec2& corner : FaceCorners)
		{
			model.vertices.push_back({
				.position = 0.5f * (normal + corner.x * tangent + corner.y * bitangent),
				.normal = normal,
				.uv = 0.5f * corner + 0.5f,
			});
		}

		model.indices.insert(model.indices.end(), {base, base + 1, base + 2, base, base + 2, base + 3});
	}

	// One cube mesh per material
	for (uint32_t i = 0; i < Palette.size(); ++i)
	{
		model.materials.push_back({.baseColor = glm::vec4(Palette[i], 1.0f), .textureID = InvalidIndex});
		model.meshes.push_back({
			.name = "Cube",
			.subMeshes = {{
				.vertexCount = model.vertices.size(),
				.indexCount = model.indices.size(),
				.materialID = i,
				.boundsExtent = glm::vec3(0.5f),
			}},
		});
	}

	std::mt19937 rng(settings.seed);

	model.nodes.reserve(settings.occluderCount + settings.objectCount);
	model.rootNodes.reserve(settings.occluderCount + settings.objectCount);

	// Occluder grid (XZ)
	const glm::vec2 gridOrigin(-settings.worldRadius);
	const glm::ivec2 gridSize(glm::ceil(-2.0f * gridOrigin / OccluderCellSize));
	std::vector<std::vector<uint32_t>> occluderGrid(gridSize.x * gridSize.y);

	std::vector<Occluder> occluders;
	occluders.reserve(settings.occluderCount);

	const float maxObjectRadius = 0.5f * std::sqrt(3.0f) * settings.maxObjectSize;

	// Occluders (same for any object count)
	for (uint32_t i = 0; i < settings.occluderCount; ++i)
	{
		const glm::vec3 position = randomInSphere(rng, settings.worldRadius);
		const glm::quat rotation = glm::angleAxis(randomFloat(rng) * glm::two_pi<float>(), Axis::Y);
		const glm::vec3 scale = randomScale(rng, settings.minOccluderSize, settings.maxOccluderSize);
		const glm::mat4 transform =
			glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);

		model.rootNodes.push_back(static_cast<uint32_t>(model.nodes.size()));
		model.nodes.push_back({.transform = transform, .mesh = static_cast<uint32_t>(randomFloat(rng) * Palette.size())});
		occluders.push_back({position, glm::inverse(rotation), 0.5f * scale});

		// Add to every cell it could overlap an object in
		const AABB bounds = transformAABB(transform, {glm::vec3(0.0f), glm::vec3(0.5f)});
		const glm::ivec2 minCell = gridCell(bounds.center - bounds.extent - maxObjectRadius, gridOrigin, gridSize);
		const glm::ivec2 maxCell = gridCell(bounds.center + bounds.extent + maxObjectRadius, gridOrigin, gridSize);

		for (int z = minCell.y; z <= maxCell.y; ++z)
		{
			for (int x = minCell.x; x <= maxCell.x; ++x)
			{
				occluderGrid[z * gridSize.x + x].push_back(i);
			}
		}
	}

	// Objects (rerolled if overlapping an occluder)
	for (uint32_t i = 0; i < settings.objectCount; ++i)
	{
		glm::vec3 position;
		glm::vec3 scale;
		bool overlaps = true;

		for (uint32_t attempt = 0; overlaps && attempt < MaxPlacementAttempts; ++attempt)
		{
			position = randomInSphere(rng, settings.worldRadius);
			scale = randomScale(rng, settings.minObjectSize, settings.maxObjectSize);

			// Bounding sphere against the occluder boxes in its cell
			const float radius = 0.5f * glm::length(scale);
			const glm::ivec2 cell = gridCell(position, gridOrigin, gridSize);
			overlaps = false;

			for (uint32_t index : occluderGrid[cell.y * gridSize.x + cell.x])
			{
				const Occluder& occluder = occluders[index];
				const glm::vec3 local = occluder.inverseRotation * (position - occluder.position);

				if (glm::distance(local, glm::clamp(local, -occluder.extent, occluder.extent)) < radius)
				{
					overlaps = true;
					break;
				}
			}
		}

		const glm::quat rotation(randomVec3(rng) * glm::two_pi<float>());
		const glm::mat4 transform =
			glm::translate(glm::mat4(1.0f), position) * glm::mat4_cast(rotation) * glm::scale(glm::mat4(1.0f), scale);

		model.rootNodes.push_back(static_cast<uint32_t>(model.nodes.size()));
		model.nodes.push_back({.transform = transform, .mesh = static_cast<uint32_t>(randomFloat(rng) * Palette.size())});
	}

	return model;
}
