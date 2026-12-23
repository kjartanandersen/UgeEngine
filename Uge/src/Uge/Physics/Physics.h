#pragma once

#include "Uge/Physics/PhysicsAPI.h"

namespace Uge
{
	class PhysicsMeshShape;
	class PhysicsScene;
	struct PhysicsSceneDesc;

	/**
     * @brief Static access to the physics backend, which creates the worlds.
     * @ingroup group_physics
     */
	class Physics
	{

	public:
		/** @brief Starts the backend. Call once. */
		static void Init();

		/** @brief Shuts the backend down. Call after every Uge::PhysicsScene and Uge::PhysicsMeshShape is destroyed. */
		static void Shutdown();

		/**
		 * @brief Creates a physics world.
		 * @param desc Limits and gravity.
		 * @return The world.
		 */
		static Scope<PhysicsScene> CreateScene(const PhysicsSceneDesc& desc);

		/**
		 * @brief Builds a shape from triangles, for Uge::MeshShapeDesc.
		 * @param vertices Positions in mesh-local space.
		 * @param indices Three per triangle, counter-clockwise. A convex hull doesn't use them.
		 * @param convex `true` for a convex hull, `false` for a triangle mesh.
		 * @return The shape, or null if none can be built.
		 *
		 * A hull of a large mesh takes long to build, so keep the shape and share it.
		 * Model::GetCollisionShape() does that for a model.
		 */
		static Ref<PhysicsMeshShape> CreateMeshShape(const std::vector<glm::vec3>& vertices,
			const std::vector<uint32_t>& indices, bool convex);

	private:
		static Scope<PhysicsAPI> s_physicsAPI;

	};

}