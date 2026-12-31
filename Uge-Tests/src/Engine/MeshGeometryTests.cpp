/**
 * @file MeshGeometryTests.cpp
 * @brief Tests for Uge::MeshGeometry.
 */

#include <ugpch.h>

#include "Uge/Renderer/MeshGeometry.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <vector>

namespace
{

	using Uge::MeshVertex;

	/** @brief Vertices and triangle indices. */
	struct Geometry
	{
		std::vector<MeshVertex> Vertices;
		std::vector<uint32_t> Indices;
	};

	/** @brief A box from -1 to 1 whose six faces share its eight corners. */
	Geometry Box()
	{
		Geometry box;
		for (const glm::vec3& position : {
			glm::vec3(-1, -1, -1), glm::vec3(1, -1, -1), glm::vec3(1, 1, -1), glm::vec3(-1, 1, -1),
			glm::vec3(-1, -1, 1), glm::vec3(1, -1, 1), glm::vec3(1, 1, 1), glm::vec3(-1, 1, 1) })
		{
			box.Vertices.push_back({ position, glm::normalize(position), glm::vec2(0.0f) });
		}
		box.Indices = {
			0, 2, 1,  0, 3, 2,
			4, 5, 6,  4, 6, 7,
			0, 7, 3,  0, 4, 7,
			1, 2, 6,  1, 6, 5,
			3, 6, 2,  3, 7, 6,
			0, 1, 5,  0, 5, 4
		};
		return box;
	}

	/** @brief The side of an eight-sided cylinder around the Z axis, with a radius of 1. */
	Geometry CylinderSide()
	{
		constexpr uint32_t sides = 8;

		Geometry cylinder;
		for (uint32_t i = 0; i < sides; i++)
		{
			const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(sides);
			for (const float z : { -1.0f, 1.0f })
			{
				cylinder.Vertices.push_back({ { std::cos(angle), std::sin(angle), z }, glm::vec3(0.0f), glm::vec2(0.0f) });
			}
		}
		for (uint32_t i = 0; i < sides; i++)
		{
			const uint32_t a = i * 2, b = (i + 1) % sides * 2;
			cylinder.Indices.insert(cylinder.Indices.end(), { a, b, b + 1,  a, b + 1, a + 1 });
		}
		return cylinder;
	}

	/** @brief The direction a triangle's front faces, not normalized. */
	glm::vec3 Front(const Geometry& geometry, size_t triangle)
	{
		const glm::vec3& a = geometry.Vertices[geometry.Indices[triangle * 3]].Position;
		const glm::vec3& b = geometry.Vertices[geometry.Indices[triangle * 3 + 1]].Position;
		const glm::vec3& c = geometry.Vertices[geometry.Indices[triangle * 3 + 2]].Position;
		return glm::cross(b - a, c - a);
	}

	/** @brief Expects two vectors to be nearly equal. */
	void ExpectNear(const glm::vec3& actual, const glm::vec3& expected)
	{
		EXPECT_NEAR(actual.x, expected.x, 1e-4f);
		EXPECT_NEAR(actual.y, expected.y, 1e-4f);
		EXPECT_NEAR(actual.z, expected.z, 1e-4f);
	}

}

TEST(MeshGeometryTest, TransformKeepsNormalsPerpendicularToTheSurface)
{
	// A slope at 45 degrees, which a scale of 2 along X makes less steep.
	std::vector<MeshVertex> vertices = { { { 1, 0, 0 }, glm::normalize(glm::vec3(1, 1, 0)), { 0.25f, 0.75f } } };
	std::vector<uint32_t> indices;

	Uge::MeshGeometry::Transform(vertices, indices,
		glm::translate(glm::mat4(1.0f), { 0, 5, 0 }) * glm::scale(glm::mat4(1.0f), { 2, 1, 1 }));

	ExpectNear(vertices[0].Position, { 2, 5, 0 });
	ExpectNear(vertices[0].Normal, glm::normalize(glm::vec3(1, 2, 0)));
	EXPECT_EQ(vertices[0].TexCoord, glm::vec2(0.25f, 0.75f));
}

TEST(MeshGeometryTest, AMirroredMeshKeepsItsFrontOutside)
{
	// The first has a positive determinant, the others are mirrored.
	for (const glm::vec3& scale : { glm::vec3(-1, -2, 1), glm::vec3(-1, 1, 1), glm::vec3(1, 1, -3), glm::vec3(-1, -1, -1) })
	{
		SCOPED_TRACE(testing::Message() << "scale " << scale.x << ' ' << scale.y << ' ' << scale.z);

		Geometry box = Box();
		Uge::MeshGeometry::Transform(box.Vertices, box.Indices, glm::scale(glm::mat4(1.0f), scale));

		for (size_t triangle = 0; triangle < box.Indices.size() / 3; triangle++)
		{
			const MeshVertex& vertex = box.Vertices[box.Indices[triangle * 3]];
			EXPECT_GT(glm::dot(Front(box, triangle), vertex.Position), 0.0f) << "triangle " << triangle;
			EXPECT_GT(glm::dot(Front(box, triangle), vertex.Normal), 0.0f) << "triangle " << triangle;
		}
	}
}

TEST(MeshGeometryTest, ANormalThatCannotBeNormalizedIsReplaced)
{
	std::vector<uint32_t> indices;

	std::vector<MeshVertex> zero = { { glm::vec3(0.0f), glm::vec3(0.0f), glm::vec2(0.0f) } };
	Uge::MeshGeometry::Transform(zero, indices, glm::mat4(1.0f));
	ExpectNear(zero[0].Normal, { 0, 0, 1 });

	// A scale of 0 has no inverse to transform normals with.
	Geometry flattened = Box();
	Uge::MeshGeometry::Transform(flattened.Vertices, flattened.Indices, glm::scale(glm::mat4(1.0f), { 1, 0, 1 }));
	for (const MeshVertex& vertex : flattened.Vertices)
	{
		EXPECT_NEAR(glm::length(vertex.Normal), 1.0f, 1e-4f);
	}
}

TEST(MeshGeometryTest, ABoxGetsSharpEdges)
{
	// 0 is flat shading; 60 is less than the 90 degrees between a box's faces.
	for (const float smoothingAngle : { 0.0f, 60.0f })
	{
		SCOPED_TRACE(smoothingAngle);

		Geometry box = Box();
		Uge::MeshGeometry::GenerateNormals(box.Vertices, box.Indices, smoothingAngle);

		// Four for each face: its two triangles have the same normal, so they share two.
		EXPECT_EQ(box.Vertices.size(), 24u);
		ASSERT_EQ(box.Indices.size(), 36u);
		for (size_t i = 0; i < box.Indices.size(); i++)
		{
			ExpectNear(box.Vertices[box.Indices[i]].Normal, glm::normalize(Front(box, i / 3)));
		}
	}
}

TEST(MeshGeometryTest, ACurvedSurfaceIsSmooth)
{
	Geometry cylinder = CylinderSide();
	const std::vector<uint32_t> indices = cylinder.Indices;
	Uge::MeshGeometry::GenerateNormals(cylinder.Vertices, cylinder.Indices, 60.0f);

	// 45 degrees between the sides, so no vertex is split, and each normal points straight out.
	// One side has two triangles at a vertex and the other has one; that makes no difference.
	EXPECT_EQ(cylinder.Vertices.size(), 16u);
	for (const MeshVertex& vertex : cylinder.Vertices)
	{
		ExpectNear(vertex.Normal, { vertex.Position.x, vertex.Position.y, 0.0f });
	}

	Geometry flat = CylinderSide();
	Uge::MeshGeometry::GenerateNormals(flat.Vertices, flat.Indices, 0.0f);
	EXPECT_EQ(flat.Vertices.size(), 32u);
	for (size_t i = 0; i < flat.Indices.size(); i++)
	{
		ExpectNear(flat.Vertices[flat.Indices[i]].Normal, glm::normalize(Front(flat, i / 3)));
	}
}

TEST(MeshGeometryTest, ATextureSeamIsNotAnEdge)
{
	// The cylinder again, with a vertex of its own and other coordinates for every corner.
	const Geometry shared = CylinderSide();
	Geometry cylinder;
	for (const uint32_t index : shared.Indices)
	{
		cylinder.Indices.push_back(static_cast<uint32_t>(cylinder.Vertices.size()));
		cylinder.Vertices.push_back(shared.Vertices[index]);
		cylinder.Vertices.back().TexCoord.x = static_cast<float>(cylinder.Vertices.size());
	}

	Uge::MeshGeometry::GenerateNormals(cylinder.Vertices, cylinder.Indices, 60.0f);

	ASSERT_EQ(cylinder.Vertices.size(), shared.Indices.size());
	for (size_t i = 0; i < cylinder.Indices.size(); i++)
	{
		const MeshVertex& vertex = cylinder.Vertices[cylinder.Indices[i]];
		EXPECT_EQ(vertex.TexCoord.x, static_cast<float>(i + 1));
		ExpectNear(vertex.Normal, { vertex.Position.x, vertex.Position.y, 0.0f });
	}
}

TEST(MeshGeometryTest, ATriangleWithoutAreaDoesNotSpoilItsNeighbours)
{
	Geometry box = Box();
	box.Indices.insert(box.Indices.end(), { 0, 1, 1 });

	Uge::MeshGeometry::GenerateNormals(box.Vertices, box.Indices, 60.0f);

	for (size_t i = 0; i < 36; i++)
	{
		ExpectNear(box.Vertices[box.Indices[i]].Normal, glm::normalize(Front(box, i / 3)));
	}
	for (const MeshVertex& vertex : box.Vertices)
	{
		EXPECT_NEAR(glm::length(vertex.Normal), 1.0f, 1e-4f);
	}
}

TEST(MeshGeometryTest, AnEmptyMeshStaysEmpty)
{
	Geometry empty;
	Uge::MeshGeometry::Transform(empty.Vertices, empty.Indices, glm::mat4(1.0f));
	Uge::MeshGeometry::GenerateNormals(empty.Vertices, empty.Indices, 60.0f);
	EXPECT_TRUE(empty.Vertices.empty());
	EXPECT_TRUE(empty.Indices.empty());
}
