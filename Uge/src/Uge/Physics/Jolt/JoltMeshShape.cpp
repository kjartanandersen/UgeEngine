#include <ugpch.h>
#include "JoltMeshShape.h"

#include "Uge/Physics/Jolt/JoltUtils.h"

#include <Jolt/Core/StreamWrapper.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>

#include <sstream>

namespace Uge
{

    static JPH::ShapeSettings::ShapeResult BuildHull(const std::vector<glm::vec3>& vertices)
    {
        JPH::Array<JPH::Vec3> points;
        points.reserve(vertices.size());
        for (const glm::vec3& v : vertices)
            points.push_back(ToJolt(v));

        JPH::Ref<JPH::ConvexHullShapeSettings> settings = new JPH::ConvexHullShapeSettings(points);
        settings->SetDensity(PhysicsMaterial().Density);

        JPH::ShapeSettings::ShapeResult result = settings->Create();
        if (result.HasError())
        {
            UG_CORE_WARN("Physics: convex hull failed ({0}); retrying with a looser tolerance.", result.GetError());
            settings->mHullTolerance = 0.05f;
            settings->ClearCachedResult();
            result = settings->Create();
        }
        return result;
    }

    static JPH::ShapeSettings::ShapeResult BuildTriangleMesh(const std::vector<glm::vec3>& vertices,
        const std::vector<uint32_t>& indices)
    {
        JPH::VertexList points;
        points.reserve(vertices.size());
        for (const glm::vec3& v : vertices)
            points.push_back(JPH::Float3(v.x, v.y, v.z));

        JPH::IndexedTriangleList triangles;
        triangles.reserve(indices.size() / 3);
        for (size_t i = 0; i + 2 < indices.size(); i += 3)
            triangles.push_back(JPH::IndexedTriangle(indices[i], indices[i + 1], indices[i + 2], 0));

        // The constructor drops duplicate and degenerate triangles.
        JPH::Ref<JPH::MeshShapeSettings> settings =
            new JPH::MeshShapeSettings(std::move(points), std::move(triangles));
        return settings->Create();
    }

    JoltMeshShape::JoltMeshShape(JPH::ShapeRefC shape)
        : m_shape(std::move(shape))
    {
    }

    Ref<JoltMeshShape> JoltMeshShape::Build(const std::vector<glm::vec3>& vertices,
        const std::vector<uint32_t>& indices, bool convex)
    {
        if (vertices.empty() || (!convex && indices.size() < 3))
        {
            UG_CORE_WARN("Physics: a mesh shape needs geometry; none was built.");
            return nullptr;
        }

        const JPH::ShapeSettings::ShapeResult result =
            convex ? BuildHull(vertices) : BuildTriangleMesh(vertices, indices);
        if (result.HasError())
        {
            UG_CORE_ERROR("Physics: failed to build a mesh shape: {0}", result.GetError());
            return nullptr;
        }

        return CreateRef<JoltMeshShape>(result.Get());
    }

    JPH::ShapeRefC JoltMeshShape::GetShape(float density) const
    {
        if (m_shape->GetSubType() != JPH::EShapeSubType::ConvexHull
            || static_cast<const JPH::ConvexHullShape*>(m_shape.GetPtr())->GetDensity() == density)
        {
            return m_shape;
        }

        // The density is part of Jolt's shape, and a shape can't be copied directly. Saving
        // and restoring the finished hull, at most 256 points, avoids building it again.
        std::stringstream data(std::ios::in | std::ios::out | std::ios::binary);
        JPH::StreamOutWrapper writer(data);
        m_shape->SaveBinaryState(writer);
        JPH::StreamInWrapper reader(data);
        const JPH::Shape::ShapeResult copy = JPH::Shape::sRestoreFromBinaryState(reader);
        if (copy.HasError())
        {
            UG_CORE_ERROR("Physics: failed to copy a convex hull: {0}", copy.GetError());
            return {};
        }

        static_cast<JPH::ConvexHullShape*>(copy.Get().GetPtr())->SetDensity(density);
        return copy.Get();
    }

}
