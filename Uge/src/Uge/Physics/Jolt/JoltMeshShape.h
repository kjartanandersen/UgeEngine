#pragma once

#include "Uge/Physics/PhysicsShapes.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>

namespace Uge
{

    /**
     * @brief A Jolt convex hull or triangle mesh.
     * @ingroup group_physics
     */
    class JoltMeshShape : public PhysicsMeshShape
    {
    public:
        /**
         * @brief Wraps a Jolt shape.
         * @param shape The shape; not null.
         */
        explicit JoltMeshShape(JPH::ShapeRefC shape);

        /**
         * @brief Builds a hull or a triangle mesh. Logs why if it can't.
         * @param vertices Positions in mesh-local space.
         * @param indices Three per triangle; not used for a hull.
         * @param convex `true` for a convex hull, `false` for a triangle mesh.
         * @return The shape, or null.
         */
        static Ref<JoltMeshShape> Build(const std::vector<glm::vec3>& vertices,
            const std::vector<uint32_t>& indices, bool convex);

        /**
         * @brief The Jolt shape for a collider.
         * @param density The collider's density in kg/m^3. A triangle mesh has no volume, so
         *        it ignores this.
         * @return The shared shape, or a copy if a hull needs another density than it has.
         */
        JPH::ShapeRefC GetShape(float density) const;

    private:
        JPH::ShapeRefC m_shape;
    };

}
