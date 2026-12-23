/**

    @file      PhysicsTests.cpp
    @brief     Tests for the physics system.


**/

#include <ugpch.h>

#include <Uge/Physics/PhysicsTypes.h>

#include "TestSupport/PhysicsFixture.h"
#include <gtest/gtest.h>

#include <cmath>
#include <vector>

namespace
{

	// A cube of 1 m on each side around the origin, with counter-clockwise triangles.
	const std::vector<glm::vec3> s_cubeVertices = {
		{ -0.5f, -0.5f, -0.5f }, { 0.5f, -0.5f, -0.5f }, { 0.5f, 0.5f, -0.5f }, { -0.5f, 0.5f, -0.5f },
		{ -0.5f, -0.5f,  0.5f }, { 0.5f, -0.5f,  0.5f }, { 0.5f, 0.5f,  0.5f }, { -0.5f, 0.5f,  0.5f }
	};
	const std::vector<uint32_t> s_cubeIndices = {
		0, 2, 1,  0, 3, 2,
		4, 5, 6,  4, 6, 7,
		0, 7, 3,  0, 4, 7,
		1, 2, 6,  1, 6, 5,
		3, 6, 2,  3, 7, 6,
		0, 1, 5,  0, 5, 4
	};

	/** @brief Physics, started for each test. */
	class PhysicsTest : public UgeTests::PhysicsFixture
	{
	protected:
		static Uge::ColliderDesc MeshCollider(const Uge::Ref<Uge::PhysicsMeshShape>& shape, float density = 1000.0f)
		{
			Uge::ColliderDesc collider;
			collider.Shape = Uge::MeshShapeDesc{ shape };
			collider.Material.Density = density;
			return collider;
		}

		// A body at rest gets the velocity impulse / mass.
		static float MassOf(Uge::PhysicsScene& scene, Uge::PhysicsBodyID body)
		{
			scene.AddImpulse(body, { 1000.0f, 0.0f, 0.0f });
			return 1000.0f / scene.GetLinearVelocity(body).x;
		}
	};

    TEST_F(PhysicsTest, MaxBodiesTest)
    {

		auto physicsScene = MakeScene();


    }

	// A query without the static layer doesn't report a static body.
	TEST_F(PhysicsTest, OverlapSphereHonoursTheLayerMask)
	{
		auto scene = MakeScene();

		Uge::BodyDesc floor;
		floor.Type = Uge::BodyType::Static;
		floor.Layer = Uge::PhysicsLayer::Static;
		Uge::ColliderDesc floorCollider;
		floorCollider.Shape = Uge::BoxShapeDesc{ glm::vec3(1.0f) };
		floor.Colliders.push_back(floorCollider);
		const Uge::PhysicsBodyID staticBody = scene->CreateBody(floor);

		Uge::BodyDesc ball;
		ball.Position = { 0.5f, 0.0f, 0.0f };
		Uge::ColliderDesc ballCollider;
		ballCollider.Shape = Uge::SphereShapeDesc{ 0.5f };
		ball.Colliders.push_back(ballCollider);
		const Uge::PhysicsBodyID movingBody = scene->CreateBody(ball);

		ASSERT_TRUE(staticBody.IsValid());
		ASSERT_TRUE(movingBody.IsValid());

		std::vector<Uge::PhysicsBodyID> hits;
		scene->OverlapSphere(glm::vec3(0.0f), 1.0f, 1u << (uint32_t)Uge::PhysicsLayer::Moving, hits);

		ASSERT_EQ(hits.size(), 1u);
		EXPECT_EQ(hits[0], movingBody);
	}

	// Triggers aren't reported, as with CastRay.
	TEST_F(PhysicsTest, OverlapSphereSkipsTriggers)
	{
		auto scene = MakeScene();

		Uge::BodyDesc trigger;
		trigger.Type = Uge::BodyType::Static;
		trigger.Layer = Uge::PhysicsLayer::Static;
		Uge::ColliderDesc collider;
		collider.Shape = Uge::BoxShapeDesc{ glm::vec3(1.0f) };
		collider.IsTrigger = true;
		trigger.Colliders.push_back(collider);
		ASSERT_TRUE(scene->CreateBody(trigger).IsValid());

		std::vector<Uge::PhysicsBodyID> hits;
		scene->OverlapSphere(glm::vec3(0.0f), 0.5f, Uge::PhysicsLayerMaskAll, hits);

		EXPECT_TRUE(hits.empty());
	}

	// A body touched through two colliders is reported once.
	TEST_F(PhysicsTest, OverlapSphereReportsEachBodyOnce)
	{
		auto scene = MakeScene();

		Uge::BodyDesc body;
		Uge::ColliderDesc left;
		left.Shape = Uge::BoxShapeDesc{ glm::vec3(0.5f) };
		left.Offset = { -0.6f, 0.0f, 0.0f };
		Uge::ColliderDesc right = left;
		right.Offset = { 0.6f, 0.0f, 0.0f };
		body.Colliders = { left, right };
		const Uge::PhysicsBodyID id = scene->CreateBody(body);
		ASSERT_TRUE(id.IsValid());

		std::vector<Uge::PhysicsBodyID> hits;
		scene->OverlapSphere(glm::vec3(0.0f), 1.0f, Uge::PhysicsLayerMaskAll, hits);

		ASSERT_EQ(hits.size(), 1u);
		EXPECT_EQ(hits[0], id);
	}

	// Points on one line can't make a hull, so there is no shape, and no crash or assert.
	TEST_F(PhysicsTest, AConvexHullFromPointsOnALineIsNull)
	{
		const std::vector<glm::vec3> line = { { 0.0f, 0.0f, 0.0f },{ 1.0f, 0.0f, 0.0f },{ 2.0f, 0.0f, 0.0f },{ 3.0f, 0.0f, 0.0f } };
		EXPECT_FALSE(Uge::Physics::CreateMeshShape(line, { 0, 1, 2, 1, 2, 3 }, true));
	}

	TEST_F(PhysicsTest, AMeshShapeWithoutGeometryIsNull)
	{
		EXPECT_FALSE(Uge::Physics::CreateMeshShape({}, {}, true));
		EXPECT_FALSE(Uge::Physics::CreateMeshShape({}, {}, false));
		EXPECT_FALSE(Uge::Physics::CreateMeshShape(s_cubeVertices, {}, false));
	}

	TEST_F(PhysicsTest, AMeshColliderWithoutAShapeCreatesNoBody)
	{
		auto scene = MakeScene();

		Uge::BodyDesc body;
		body.Colliders.push_back(MeshCollider(nullptr));

		EXPECT_FALSE(scene->CreateBody(body).IsValid());
	}

	// Jolt keeps the density in the hull, so each collider needs its own, also when the hull
	// is shared. The cube is 1 m on each side: its mass is its density.
	TEST_F(PhysicsTest, BodiesSharingAConvexHullKeepTheirOwnDensity)
	{
		const Uge::Ref<Uge::PhysicsMeshShape> hull = Uge::Physics::CreateMeshShape(s_cubeVertices, {}, true);
		ASSERT_TRUE(hull);
		auto scene = MakeScene();

		for (const float density : { 1000.0f, 250.0f, 4000.0f, 1000.0f })
		{
			Uge::BodyDesc body;
			body.Mass = 0.0f;
			body.Colliders.push_back(MeshCollider(hull, density));
			const Uge::PhysicsBodyID id = scene->CreateBody(body);
			ASSERT_TRUE(id.IsValid());
			EXPECT_NEAR(MassOf(*scene, id), density, density * 1e-3f);
		}
	}

	// The densities decide where a body with several colliders has its centre of mass, which
	// is the point it turns around.
	TEST_F(PhysicsTest, ASharedConvexHullsDensityMovesTheCentreOfMass)
	{
		const Uge::Ref<Uge::PhysicsMeshShape> hull = Uge::Physics::CreateMeshShape(s_cubeVertices, {}, true);
		ASSERT_TRUE(hull);
		auto scene = MakeScene();
		scene->SetGravity(glm::vec3(0.0f));

		// Three quarters of the mass is at x = 2, so the centre is at x = 1.
		Uge::BodyDesc body;
		body.LinearDamping = 0.0f;
		body.AngularDamping = 0.0f;
		body.Colliders = { MeshCollider(hull, 1000.0f), MeshCollider(hull, 3000.0f) };
		body.Colliders[0].Offset = { -2.0f, 0.0f, 0.0f };
		body.Colliders[1].Offset = { 2.0f, 0.0f, 0.0f };
		const Uge::PhysicsBodyID id = scene->CreateBody(body);
		ASSERT_TRUE(id.IsValid());

		scene->SetAngularVelocity(id, { 0.0f, 0.0f, 1.0f });
		for (int i = 0; i < 60; i++)
		{
			scene->Step(1.0f / 60.0f);
		}

		glm::vec3 position;
		glm::quat rotation;
		scene->GetTransform(id, position, rotation);
		const glm::vec3 centre = position + rotation * glm::vec3(1.0f, 0.0f, 0.0f);
		EXPECT_NEAR(glm::distance(centre, glm::vec3(1.0f, 0.0f, 0.0f)), 0.0f, 1e-3f);
		EXPECT_GT(glm::length(position), 0.5f);
	}

	// A shape belongs to no world, so a second Play can use the first one's.
	TEST_F(PhysicsTest, AMeshShapeOutlivesTheWorldItWasUsedIn)
	{
		for (const bool convex : { true, false })
		{
			const Uge::Ref<Uge::PhysicsMeshShape> shape = Uge::Physics::CreateMeshShape(s_cubeVertices, s_cubeIndices, convex);
			ASSERT_TRUE(shape);

			for (int play = 0; play < 2; play++)
			{
				auto scene = MakeScene();
				Uge::BodyDesc body;
				body.Type = Uge::BodyType::Static;
				body.Layer = Uge::PhysicsLayer::Static;
				body.Scale = glm::vec3(1.0f + play);
				body.Colliders.push_back(MeshCollider(shape));
				ASSERT_TRUE(scene->CreateBody(body).IsValid());

				// The scale belongs to the body, not to the shape.
				Uge::RayHit hit;
				ASSERT_TRUE(scene->CastRay({ 0.1f, 5.0f, 0.2f }, { 0.0f, -1.0f, 0.0f }, 10.0f, Uge::PhysicsLayerMaskAll, hit));
				EXPECT_NEAR(hit.Position.y, 0.5f * (1.0f + play), 1e-3f);
			}
		}
	}

	// Jolt can't simulate a moving triangle mesh. The scene uses a hull for such a body.
	TEST_F(PhysicsTest, ATriangleMeshOnlyWorksOnAStaticBody)
	{
		const Uge::Ref<Uge::PhysicsMeshShape> triangles = Uge::Physics::CreateMeshShape(s_cubeVertices, s_cubeIndices, false);
		ASSERT_TRUE(triangles);
		auto scene = MakeScene();

		Uge::BodyDesc body;
		body.Colliders.push_back(MeshCollider(triangles));
		body.Type = Uge::BodyType::Dynamic;
		EXPECT_FALSE(scene->CreateBody(body).IsValid());
		body.Type = Uge::BodyType::Kinematic;
		EXPECT_FALSE(scene->CreateBody(body).IsValid());
		body.Type = Uge::BodyType::Static;
		EXPECT_TRUE(scene->CreateBody(body).IsValid());
	}

	// A mass of 0 takes the mass from the shape, and a flat one has none. Jolt asserted on
	// the zero mass in Debug, and the body's position became NaN in Release.
	TEST_F(PhysicsTest, AMovingBodyWithNoVolumeGetsAMass)
	{
		auto scene = MakeScene();

		Uge::BodyDesc body;
		body.Mass = 0.0f;
		Uge::ColliderDesc collider;
		collider.Shape = Uge::BoxShapeDesc{ glm::vec3(1.0f, 0.0f, 1.0f) };
		body.Colliders.push_back(collider);
		const Uge::PhysicsBodyID id = scene->CreateBody(body);
		ASSERT_TRUE(id.IsValid());

		for (int i = 0; i < 30; i++)
		{
			scene->Step(1.0f / 60.0f);
		}

		glm::vec3 position;
		glm::quat rotation;
		scene->GetTransform(id, position, rotation);
		EXPECT_TRUE(std::isfinite(position.y));
		EXPECT_LT(position.y, 0.0f);
	}

	// Jolt needs a positive mass for a kinematic body too, though the simulation doesn't use it.
	TEST_F(PhysicsTest, AKinematicBodyWithNoVolumeIsCreated)
	{
		auto scene = MakeScene();

		Uge::BodyDesc body;
		body.Type = Uge::BodyType::Kinematic;
		Uge::ColliderDesc collider;
		collider.Shape = Uge::BoxShapeDesc{ glm::vec3(1.0f, 0.0f, 1.0f) };
		body.Colliders.push_back(collider);

		EXPECT_TRUE(scene->CreateBody(body).IsValid());
	}


	// A kinematic body with Fixed Rotation still turns: the lock is for the simulation.
	TEST_F(PhysicsTest, MoveKinematicReachesThePoseInOneStep)
	{
		auto scene = MakeScene();

		Uge::BodyDesc body;
		body.Type = Uge::BodyType::Kinematic;
		body.FixedRotation = true;
		Uge::ColliderDesc collider;
		collider.Shape = Uge::BoxShapeDesc{ glm::vec3(0.5f) };
		collider.Offset = { 1.0f, 0.0f, 0.0f };
		body.Colliders.push_back(collider);
		const Uge::PhysicsBodyID id = scene->CreateBody(body);
		ASSERT_TRUE(id.IsValid());

		const glm::vec3 target = { 0.5f, 1.0f, -0.25f };
		const glm::quat targetRotation(glm::vec3(0.0f, 1.0f, 0.0f));
		scene->MoveKinematic(id, target, targetRotation, 1.0f / 60.0f);
		scene->Step(1.0f / 60.0f);

		glm::vec3 position;
		glm::quat rotation;
		scene->GetTransform(id, position, rotation);
		EXPECT_NEAR(glm::distance(position, target), 0.0f, 1e-4f);
		EXPECT_NEAR(std::abs(glm::dot(rotation, targetRotation)), 1.0f, 1e-5f);

		// Still moving, until it is told to stay.
		EXPECT_GT(glm::length(scene->GetLinearVelocity(id)), 1.0f);
		scene->MoveKinematic(id, position, rotation, 1.0f / 60.0f);
		EXPECT_EQ(scene->GetLinearVelocity(id), glm::vec3(0.0f));
		EXPECT_EQ(scene->GetAngularVelocity(id), glm::vec3(0.0f));
	}

	// Jolt asserts on a static body in MoveKinematic, and would give a dynamic one the velocity.
	TEST_F(PhysicsTest, MoveKinematicIgnoresBodiesThatArentKinematic)
	{
		auto scene = MakeScene();

		Uge::BodyDesc body;
		Uge::ColliderDesc collider;
		collider.Shape = Uge::BoxShapeDesc{ glm::vec3(0.5f) };
		body.Colliders.push_back(collider);
		const Uge::PhysicsBodyID dynamicBody = scene->CreateBody(body);
		body.Type = Uge::BodyType::Static;
		body.Position = { 10.0f, 0.0f, 0.0f };
		const Uge::PhysicsBodyID staticBody = scene->CreateBody(body);

		const glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
		scene->MoveKinematic(dynamicBody, { 0.0f, 5.0f, 0.0f }, rotation, 1.0f / 60.0f);
		scene->MoveKinematic(staticBody, { 0.0f, 5.0f, 0.0f }, rotation, 1.0f / 60.0f);
		scene->MoveKinematic({}, { 0.0f, 5.0f, 0.0f }, rotation, 1.0f / 60.0f);

		EXPECT_EQ(scene->GetLinearVelocity(dynamicBody), glm::vec3(0.0f));
	}

	// Jolt doesn't wake a body resting on one that is removed, so DestroyBody does.
	TEST_F(PhysicsTest, DestroyingABodyWakesTheBodiesRestingOnIt)
	{
		auto scene = MakeScene();

		Uge::BodyDesc floor;
		floor.Type = Uge::BodyType::Static;
		floor.Layer = Uge::PhysicsLayer::Static;
		floor.Position = { 0.0f, -0.5f, 0.0f };
		Uge::ColliderDesc floorCollider;
		floorCollider.Shape = Uge::BoxShapeDesc{ glm::vec3(5.0f, 0.5f, 5.0f) };
		floor.Colliders.push_back(floorCollider);
		const Uge::PhysicsBodyID floorBody = scene->CreateBody(floor);

		Uge::BodyDesc box;
		box.Position = { 0.0f, 0.5f, 0.0f };
		Uge::ColliderDesc boxCollider;
		boxCollider.Shape = Uge::BoxShapeDesc{ glm::vec3(0.5f) };
		box.Colliders.push_back(boxCollider);
		const Uge::PhysicsBodyID boxBody = scene->CreateBody(box);

		// Two seconds, well past the half second before Jolt puts a resting body to sleep.
		for (int i = 0; i < 120; i++)
		{
			scene->Step(1.0f / 60.0f);
		}

		glm::vec3 restingPosition;
		glm::quat rotation;
		scene->GetTransform(boxBody, restingPosition, rotation);

		scene->DestroyBody(floorBody);
		for (int i = 0; i < 30; i++)
		{
			scene->Step(1.0f / 60.0f);
		}

		// Half a second of free fall is over a metre.
		glm::vec3 position;
		scene->GetTransform(boxBody, position, rotation);
		EXPECT_LT(position.y, restingPosition.y - 0.5f);
	}

}

TEST(PhysicsLayerTest, EveryLayerHasAName)
{
	EXPECT_STREQ(Uge::PhysicsLayerToString(Uge::PhysicsLayer::Static), "Static");
	EXPECT_STREQ(Uge::PhysicsLayerToString(Uge::PhysicsLayer::Moving), "Moving");

	// A scene file can hold any number.
	EXPECT_STREQ(Uge::PhysicsLayerToString(Uge::PhysicsLayer::Count), "Unknown");
	EXPECT_STREQ(Uge::PhysicsLayerToString((Uge::PhysicsLayer)200), "Unknown");
}
