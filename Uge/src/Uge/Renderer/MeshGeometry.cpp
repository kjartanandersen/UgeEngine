#include <ugpch.h>
#include "MeshGeometry.h"

#include <cmath>
#include <functional>
#include <limits>
#include <unordered_map>
#include <utility>

namespace Uge::MeshGeometry
{

	namespace
	{
		// How far below 1 the cosine between two equal normals can fall from rounding.
		constexpr float k_cosineTolerance = 1e-5f;

		struct PositionHash
		{
			size_t operator()(const glm::vec3& position) const
			{
				const std::hash<float> hash;
				size_t seed = hash(position.x);
				seed ^= hash(position.y) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
				seed ^= hash(position.z) + 0x9e3779b9 + (seed << 6) + (seed >> 2);
				return seed;
			}
		};

		// A triangle's corner at some position.
		struct Corner
		{
			glm::vec3 Normal; // The triangle's normal, or zero if it has no area.
			float Angle;      // The angle between the two edges that meet here, in radians.
		};

		glm::vec3 NormalizeOr(const glm::vec3& vector, const glm::vec3& fallback)
		{
			const float length = glm::length(vector);
			return length > 0.0f && std::isfinite(length) ? vector / length : fallback;
		}
	}

	void Transform(std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices,
		const glm::mat4& transform)
	{
		const glm::mat3 linear(transform);
		const glm::mat3 normalMatrix = glm::transpose(glm::inverse(linear));

		for (MeshVertex& vertex : vertices)
		{
			vertex.Position = glm::vec3(transform * glm::vec4(vertex.Position, 1.0f));
			vertex.Normal = NormalizeOr(normalMatrix * vertex.Normal, glm::vec3(0.0f, 0.0f, 1.0f));
		}

		if (glm::determinant(linear) < 0.0f)
		{
			for (size_t i = 0; i + 2 < indices.size(); i += 3)
			{
				std::swap(indices[i + 1], indices[i + 2]);
			}
		}
	}

	void GenerateNormals(std::vector<MeshVertex>& vertices, std::vector<uint32_t>& indices,
		float smoothingAngle)
	{
		const size_t cornerCount = indices.size() / 3 * 3;

		// Vertices at the same position get the same position ID.
		std::vector<uint32_t> positionIDs(vertices.size());
		uint32_t positionCount = 0;
		{
			std::unordered_map<glm::vec3, uint32_t, PositionHash> ids;
			ids.reserve(vertices.size());
			for (size_t i = 0; i < vertices.size(); i++)
			{
				const auto [it, inserted] = ids.try_emplace(vertices[i].Position, positionCount);
				positionIDs[i] = it->second;
				positionCount += inserted ? 1 : 0;
			}
		}

		// The corners, grouped by position: those at position p are the elements from
		// firstCorner[p] up to firstCorner[p + 1].
		std::vector<uint32_t> firstCorner(static_cast<size_t>(positionCount) + 1, 0);
		for (size_t i = 0; i < cornerCount; i++)
		{
			firstCorner[positionIDs[indices[i]] + 1]++;
		}
		for (size_t p = 1; p < firstCorner.size(); p++)
		{
			firstCorner[p] += firstCorner[p - 1];
		}

		std::vector<Corner> corners(cornerCount);
		std::vector<glm::vec3> triangleNormals(cornerCount / 3);
		std::vector<uint32_t> nextFree(firstCorner.begin(), firstCorner.end() - 1);
		for (size_t t = 0; t < triangleNormals.size(); t++)
		{
			glm::vec3 positions[3];
			for (size_t k = 0; k < 3; k++)
			{
				positions[k] = vertices[indices[t * 3 + k]].Position;
			}

			triangleNormals[t] = NormalizeOr(
				glm::cross(positions[1] - positions[0], positions[2] - positions[0]), glm::vec3(0.0f));

			for (size_t k = 0; k < 3; k++)
			{
				const glm::vec3 toNext = NormalizeOr(positions[(k + 1) % 3] - positions[k], glm::vec3(0.0f));
				const glm::vec3 toPrevious = NormalizeOr(positions[(k + 2) % 3] - positions[k], glm::vec3(0.0f));
				const float angle = std::acos(glm::clamp(glm::dot(toNext, toPrevious), -1.0f, 1.0f));

				corners[nextFree[positionIDs[indices[t * 3 + k]]]++] = { triangleNormals[t], angle };
			}
		}

		// The new vertices made from the same old one are a linked list, so a corner can find
		// one that already has its normal.
		constexpr uint32_t none = std::numeric_limits<uint32_t>::max();
		std::vector<uint32_t> newest(vertices.size(), none);
		std::vector<uint32_t> older;
		std::vector<MeshVertex> result;
		older.reserve(vertices.size());
		result.reserve(vertices.size());

		const float minCosine = std::cos(glm::radians(smoothingAngle)) - k_cosineTolerance;
		for (size_t i = 0; i < cornerCount; i++)
		{
			const uint32_t oldIndex = indices[i];
			const uint32_t position = positionIDs[oldIndex];
			const glm::vec3& triangleNormal = triangleNormals[i / 3];

			// Weighted by the angle, so it makes no difference how a flat face is divided
			// into triangles.
			glm::vec3 sum(0.0f);
			for (uint32_t c = firstCorner[position]; c < firstCorner[position + 1]; c++)
			{
				if (glm::dot(corners[c].Normal, triangleNormal) >= minCosine)
				{
					sum += corners[c].Normal * corners[c].Angle;
				}
			}
			const glm::vec3 normal = NormalizeOr(sum, glm::vec3(0.0f, 0.0f, 1.0f));

			uint32_t newIndex = newest[oldIndex];
			while (newIndex != none && glm::dot(result[newIndex].Normal, normal) < 1.0f - k_cosineTolerance)
			{
				newIndex = older[newIndex];
			}

			if (newIndex == none)
			{
				newIndex = static_cast<uint32_t>(result.size());
				result.push_back(vertices[oldIndex]);
				result.back().Normal = normal;
				older.push_back(newest[oldIndex]);
				newest[oldIndex] = newIndex;
			}

			indices[i] = newIndex;
		}

		vertices = std::move(result);
	}

}
