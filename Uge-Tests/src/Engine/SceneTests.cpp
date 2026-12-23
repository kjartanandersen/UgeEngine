/**
 * @file SceneTests.cpp
 * @brief Tests for Uge::Scene's entity operations.
 */

#include <ugpch.h>

#include "Uge/Scene/Components.h"
#include "Uge/Scene/Entity.h"
#include "Uge/Scene/Scene.h"
#include "Uge/Scripting/ScriptEngine.h"
#include "Uge/Scene/ScriptableEntity.h"

#include "../TestSupport/PhysicsFixture.h"

#include <gtest/gtest.h>

#include <unordered_set>
#include <cmath>
#include <filesystem>
#include <limits>
#include <vector>

using Uge::Entity;
using Uge::Scene;

namespace
{

	/** @brief An empty scene for each test. */
	class SceneTest : public ::testing::Test
	{
	protected:
		void SetUp() override { m_scene = Uge::CreateRef<Scene>(); }

		Uge::Ref<Scene> m_scene;
	};

}

TEST_F(SceneTest, CreatedEntityCarriesIdTagAndTransform)
{
	Entity entity = m_scene->CreateEntity("Player");

	ASSERT_TRUE(entity);
	EXPECT_TRUE(entity.HasComponent<Uge::IDComponent>());
	EXPECT_TRUE(entity.HasComponent<Uge::TagComponent>());
	EXPECT_TRUE(entity.HasComponent<Uge::TransformComponent>());
	EXPECT_EQ(entity.GetName(), "Player");
}

TEST_F(SceneTest, EntityWithoutANameGetsTheDefaultTag)
{
	Entity entity = m_scene->CreateEntity();

	EXPECT_FALSE(entity.GetName().empty());
}

TEST_F(SceneTest, UUIDsAreUniqueAcrossEntities)
{
	constexpr int count = 64;

	std::unordered_set<uint64_t> ids;
	for (int i = 0; i < count; i++)
	{
		ids.insert((uint64_t)m_scene->CreateEntity("Entity").GetUUID());
	}

	EXPECT_EQ(ids.size(), (size_t)count);
}

TEST_F(SceneTest, EntityCanBeLookedUpByUUIDAndByName)
{
	Entity entity = m_scene->CreateEntity("Camera");
	const Uge::UUID id = entity.GetUUID();

	EXPECT_EQ(m_scene->GetEntityByUUID(id), entity);
	EXPECT_EQ(m_scene->FindEntityByName("Camera"), entity);
}

TEST_F(SceneTest, LookupOfAMissingEntityReturnsAnInvalidHandle)
{
	EXPECT_FALSE(m_scene->FindEntityByName("does-not-exist"));
	EXPECT_FALSE(m_scene->GetEntityByUUID(Uge::UUID(1234567890)));
}

TEST_F(SceneTest, CreateEntityWithUUIDKeepsTheGivenId)
{
	// Loading a scene creates entities with their saved UUIDs.
	const Uge::UUID id(0xABCDEF12);
	Entity entity = m_scene->CreateEntityWithUUID(id, "Restored");

	EXPECT_EQ((uint64_t)entity.GetUUID(), (uint64_t)id);
	EXPECT_EQ(m_scene->GetEntityByUUID(id), entity);
}

TEST_F(SceneTest, DestroyEntityRemovesItFromTheSceneAndTheUUIDMap)
{
	Entity entity = m_scene->CreateEntity("Doomed");
	const Uge::UUID id = entity.GetUUID();

	m_scene->DestroyEntity(entity);

	EXPECT_EQ(m_scene->GetAllEntitiesWith<Uge::IDComponent>().size(), 0u);
	EXPECT_FALSE(m_scene->GetEntityByUUID(id));
}

TEST_F(SceneTest, DuplicateCopiesComponentsButNotTheIdentity)
{
	Entity source = m_scene->CreateEntity("Crate");
	source.GetComponent<Uge::TransformComponent>().Translation = glm::vec3(1.0f, 2.0f, 3.0f);
	source.AddComponent<Uge::SpriteRendererComponent>().Color = glm::vec4(0.25f, 0.5f, 0.75f, 1.0f);

	Entity copy = m_scene->DuplicateEntity(source);

	ASSERT_TRUE(copy);
	EXPECT_NE(copy, source);
	EXPECT_NE((uint64_t)copy.GetUUID(), (uint64_t)source.GetUUID());

	EXPECT_EQ(copy.GetName(), source.GetName());
	EXPECT_EQ(copy.GetComponent<Uge::TransformComponent>().Translation, glm::vec3(1.0f, 2.0f, 3.0f));
	ASSERT_TRUE(copy.HasComponent<Uge::SpriteRendererComponent>());
	EXPECT_EQ(copy.GetComponent<Uge::SpriteRendererComponent>().Color, glm::vec4(0.25f, 0.5f, 0.75f, 1.0f));
}

TEST_F(SceneTest, DuplicatedEntityIsIndependentOfItsSource)
{
	Entity source = m_scene->CreateEntity("Crate");
	Entity copy = m_scene->DuplicateEntity(source);

	copy.GetComponent<Uge::TransformComponent>().Translation = glm::vec3(9.0f);

	EXPECT_EQ(source.GetComponent<Uge::TransformComponent>().Translation, glm::vec3(0.0f));
}

TEST_F(SceneTest, PrimaryCameraEntityIsTheOneFlaggedPrimary)
{
	m_scene->CreateEntity("NotACamera");

	Entity secondary = m_scene->CreateEntity("Secondary");
	secondary.AddComponent<Uge::CameraComponent>().Primary = false;

	Entity primary = m_scene->CreateEntity("Primary");
	primary.AddComponent<Uge::CameraComponent>().Primary = true;

	EXPECT_EQ(m_scene->GetPrimaryCameraEntity(), primary);
}

TEST_F(SceneTest, NoPrimaryCameraYieldsAnInvalidEntity)
{
	m_scene->CreateEntity("NotACamera");

	EXPECT_FALSE(m_scene->GetPrimaryCameraEntity());
}

TEST_F(SceneTest, ACopiedSceneHasNoLiveBodies)
{
	// The copy has no body, as it builds its own physics world. The rest of the rigidbody is
	// copied.
	Entity entity = m_scene->CreateEntity("Crate");
	Uge::RigidbodyComponent& body = entity.AddComponent<Uge::RigidbodyComponent>();
	body.Mass = 3.0f;
	body.RuntimeBody.Value = 42;

	Uge::Ref<Scene> copy = Scene::Copy(m_scene);

	Entity copied = copy->GetEntityByUUID(entity.GetUUID());
	ASSERT_TRUE(copied);
	ASSERT_TRUE(copied.HasComponent<Uge::RigidbodyComponent>());

	const Uge::RigidbodyComponent& result = copied.GetComponent<Uge::RigidbodyComponent>();
	EXPECT_NEAR(result.Mass, 3.0f, 1e-5f);
	EXPECT_FALSE(result.RuntimeBody.IsValid());
}

namespace
{

	/** @brief An empty scene, and the script engine's field storage without Mono. */
	class SceneScriptFieldTest : public SceneTest
	{
	protected:
		void SetUp() override
		{
			if (std::filesystem::exists("mono/lib"))
			{
				GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
			}
			Uge::ScriptEngine::Init();
			SceneTest::SetUp();
		}

		void TearDown() override { Uge::ScriptEngine::Shutdown(); }

		/** @brief Gives an entity a script and stores a float field value for it. */
		void StoreSpeed(Entity entity, float speed)
		{
			if (!entity.HasComponent<Uge::ScriptComponent>())
			{
				entity.AddComponent<Uge::ScriptComponent>().ClassName = "Game.Player";
			}
			Uge::ScriptFieldInstance& field = (*Uge::ScriptEngine::GetScriptFieldMap(entity.GetUUID()))["Speed"];
			field.Field.Name = "Speed";
			field.Field.Type = Uge::ScriptFieldType::Float;
			field.SetValue(speed);
		}

		/** @brief The stored Speed value, or -1 if there is none. */
		float StoredSpeed(Uge::UUID id)
		{
			Uge::ScriptFieldMap& fields = *Uge::ScriptEngine::GetScriptFieldMap(id);
			auto it = fields.find("Speed");
			return it == fields.end() ? -1.0f : it->second.GetValue<float>();
		}
	};

}

TEST_F(SceneScriptFieldTest, DestroyingAnEntityForgetsItsFieldValues)
{
	Entity entity = m_scene->CreateEntity("Player");
	const Uge::UUID id = entity.GetUUID();
	StoreSpeed(entity, 4.0f);

	m_scene->DestroyEntity(entity);

	EXPECT_EQ(StoredSpeed(id), -1.0f);
}

TEST_F(SceneScriptFieldTest, DuplicatingAnEntityCopiesItsFieldValues)
{
	Entity source = m_scene->CreateEntity("Player");
	StoreSpeed(source, 4.0f);

	Entity copy = m_scene->DuplicateEntity(source);
	EXPECT_EQ(StoredSpeed(copy.GetUUID()), 4.0f);

	// The copy's values are its own.
	StoreSpeed(copy, 7.0f);
	EXPECT_EQ(StoredSpeed(source.GetUUID()), 4.0f);
}

TEST_F(SceneScriptFieldTest, DuplicatingAnEntityWithoutAScriptStoresNoFieldValues)
{
	Entity source = m_scene->CreateEntity("Crate");

	Entity copy = m_scene->DuplicateEntity(source);

	EXPECT_TRUE(Uge::ScriptEngine::GetScriptFieldMap(copy.GetUUID())->empty());
}

namespace
{

	/** @brief A scene that can run Play: physics, and the script engine without Mono. */
	class ScenePlayTest : public UgeTests::PhysicsFixture
	{
	protected:
		void SetUp() override
		{
			PhysicsFixture::SetUp();
			if (std::filesystem::exists("mono/lib"))
			{
				GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
			}
			Uge::ScriptEngine::Init();
		}

		void TearDown() override
		{
			Uge::ScriptEngine::Shutdown();
			PhysicsFixture::TearDown();
		}

		// The bodies within half a unit of the origin.
		std::vector<Uge::PhysicsBodyID> BodiesAtOrigin(Scene& scene)
		{
			std::vector<Uge::PhysicsBodyID> hits;
			scene.GetPhysicsScene()->OverlapSphere(glm::vec3(0.0f), 0.5f, Uge::PhysicsLayerMaskAll, hits);
			return hits;
		}
	};

}

TEST_F(ScenePlayTest, DestroyingAnEntityDuringPlayRemovesItsBody)
{
	Scene scene;
	Entity box = scene.CreateEntity("Box");
	box.AddComponent<Uge::RigidbodyComponent>();
	box.AddComponent<Uge::BoxColliderComponent>();

	scene.OnRuntimeStart();
	ASSERT_EQ(BodiesAtOrigin(scene).size(), 1u);

	scene.DestroyEntity(box);
	EXPECT_TRUE(BodiesAtOrigin(scene).empty());

	scene.OnRuntimeStop();
}

TEST_F(ScenePlayTest, DestroyingAnEntityDuringPlayKeepsItsFieldValues)
{
	// Play runs on a copy of the scene, whose entities have the editor scene's UUIDs.
	Scene scene;
	Entity entity = scene.CreateEntity("Player");
	entity.AddComponent<Uge::ScriptComponent>().ClassName = "Game.Player";
	Uge::ScriptFieldInstance& speed = (*Uge::ScriptEngine::GetScriptFieldMap(entity.GetUUID()))["Speed"];
	speed.Field.Name = "Speed";
	speed.Field.Type = Uge::ScriptFieldType::Float;
	speed.SetValue(4.0f);
	const Uge::UUID id = entity.GetUUID();

	scene.OnRuntimeStart();
	scene.DestroyEntity(entity);
	scene.OnRuntimeStop();

	Uge::ScriptFieldMap& fields = *Uge::ScriptEngine::GetScriptFieldMap(id);
	ASSERT_NE(fields.find("Speed"), fields.end());
	EXPECT_EQ(fields.at("Speed").GetValue<float>(), 4.0f);
}

TEST_F(ScenePlayTest, RemovingARigidbodyDuringPlayRemovesItsBody)
{
	Scene scene;
	Entity box = scene.CreateEntity("Box");
	box.AddComponent<Uge::RigidbodyComponent>();
	box.AddComponent<Uge::BoxColliderComponent>();

	scene.OnRuntimeStart();
	ASSERT_EQ(BodiesAtOrigin(scene).size(), 1u);

	box.RemoveComponent<Uge::RigidbodyComponent>();
	EXPECT_TRUE(BodiesAtOrigin(scene).empty());

	// The entity no longer has a body to follow.
	scene.OnUpdateRuntime(Uge::Timestep(1.0f / 60.0f));
	EXPECT_EQ(box.GetComponent<Uge::TransformComponent>().Translation, glm::vec3(0.0f));

	scene.OnRuntimeStop();
}

TEST_F(ScenePlayTest, CollidersWithSizesJoltRejectsStillGetBodies)
{
	// Jolt rejects a radius of 0 or less and a negative half extent or height, which would
	// leave each entity without a body.
	Scene scene;
	auto addStatic = [&scene](const char* name)
	{
		Entity entity = scene.CreateEntity(name);
		entity.AddComponent<Uge::RigidbodyComponent>().Type = Uge::BodyType::Static;
		return entity;
	};

	Entity sphere = addStatic("Sphere");
	sphere.AddComponent<Uge::SphereColliderComponent>().Radius = -1.0f;

	Uge::CapsuleColliderComponent& capsule = addStatic("Capsule").AddComponent<Uge::CapsuleColliderComponent>();
	capsule.Radius = 0.0f;
	capsule.HalfHeight = -1.0f;

	addStatic("Box").AddComponent<Uge::BoxColliderComponent>().HalfExtents =
		{ 0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN() };

	scene.OnRuntimeStart();
	EXPECT_EQ(BodiesAtOrigin(scene).size(), 3u);
	scene.OnRuntimeStop();

	// The component keeps the value as written.
	EXPECT_EQ(sphere.GetComponent<Uge::SphereColliderComponent>().Radius, -1.0f);
}

TEST_F(ScenePlayTest, AColliderWithNoDensityStillGivesItsBodyAMass)
{
	// A mass of 0 takes the mass from the colliders, and Jolt needs a positive one: with a
	// density of 0 it asserted in Debug, and the body's position became NaN in Release.
	Scene scene;
	Entity box = scene.CreateEntity("Box");
	box.AddComponent<Uge::RigidbodyComponent>().Mass = 0.0f;
	box.AddComponent<Uge::BoxColliderComponent>().Material.Density = 0.0f;

	scene.OnRuntimeStart();
	for (int i = 0; i < 30; i++)
	{
		scene.OnUpdateRuntime(Uge::Timestep(1.0f / 60.0f));
	}
	scene.OnRuntimeStop();

	const float height = box.GetComponent<Uge::TransformComponent>().Translation.y;
	EXPECT_TRUE(std::isfinite(height));
	EXPECT_LT(height, 0.0f);
}

TEST_F(ScenePlayTest, ANegativeDampingIsTreatedAsNone)
{
	// A negative damping speeds the body up every step.
	Scene scene;
	Entity box = scene.CreateEntity("Box");
	box.AddComponent<Uge::RigidbodyComponent>().LinearDamping = -50.0f;
	box.AddComponent<Uge::BoxColliderComponent>();

	scene.OnRuntimeStart();
	for (int i = 0; i < 30; i++)
	{
		scene.OnUpdateRuntime(Uge::Timestep(1.0f / 60.0f));
	}
	scene.OnRuntimeStop();

	// Half a second of free fall is about 1.3 m.
	EXPECT_GT(box.GetComponent<Uge::TransformComponent>().Translation.y, -2.0f);
}

namespace
{

	constexpr float s_step = 1.0f / 60.0f;

	/** @brief A scene in Play with one body that moves at a constant velocity. */
	class SceneSteppingTest : public ScenePlayTest
	{
	protected:
		// Starts a scene with no gravity and a box without damping.
		void StartMovingBox(const glm::vec3& velocity, const glm::vec3& angularVelocity = glm::vec3(0.0f))
		{
			m_box = m_scene.CreateEntity("Box");
			Uge::RigidbodyComponent& body = m_box.AddComponent<Uge::RigidbodyComponent>();
			body.LinearDamping = 0.0f;
			body.AngularDamping = 0.0f;
			m_box.AddComponent<Uge::BoxColliderComponent>();

			m_scene.OnRuntimeStart();
			m_scene.GetPhysicsScene()->SetGravity(glm::vec3(0.0f));
			m_scene.GetPhysicsScene()->SetLinearVelocity(body.RuntimeBody, velocity);
			m_scene.GetPhysicsScene()->SetAngularVelocity(body.RuntimeBody, angularVelocity);
		}

		// Starts a scene with a kinematic platform, 10 units wide, whose top is at y = 0.
		void StartPlatform()
		{
			m_platform = m_scene.CreateEntity("Platform");
			Transform(m_platform).Translation = { 0.0f, -0.5f, 0.0f };
			m_platform.AddComponent<Uge::RigidbodyComponent>().Type = Uge::BodyType::Kinematic;
			m_platform.AddComponent<Uge::BoxColliderComponent>().HalfExtents = { 5.0f, 0.5f, 5.0f };
			m_scene.OnRuntimeStart();
		}

		// A frame in which a script moves the platform. Scripts run after physics.
		void UpdateAndMovePlatform(float frameTime, const glm::vec3& velocity)
		{
			m_scene.OnUpdateRuntime(Uge::Timestep(frameTime));
			Transform(m_platform).Translation += velocity * frameTime;
		}

		void Update(float frameTime, int frames = 1)
		{
			for (int i = 0; i < frames; i++)
			{
				m_scene.OnUpdateRuntime(Uge::Timestep(frameTime));
			}
		}

		void TearDown() override
		{
			if (m_scene.IsRunning())
			{
				m_scene.OnRuntimeStop();
			}
			ScenePlayTest::TearDown();
		}

		static Uge::TransformComponent& Transform(Entity entity) { return entity.GetComponent<Uge::TransformComponent>(); }
		static Uge::PhysicsBodyID Body(Entity entity) { return entity.GetComponent<Uge::RigidbodyComponent>().RuntimeBody; }

		Scene m_scene;
		Entity m_box;
		Entity m_platform;
	};

}

TEST_F(SceneSteppingTest, TimeLeftOverAfterFourStepsIsKept)
{
	StartMovingBox({ 1.0f, 0.0f, 0.0f });

	// Four steps run and half a one is left, which the next frame completes.
	Update(4.5f * s_step);
	Update(0.75f * s_step);

	// The entity is one step behind the simulation.
	EXPECT_NEAR(Transform(m_box).Translation.x, 4.25f * s_step, 1e-3f);
}

TEST_F(SceneSteppingTest, AHitchDropsTheStepsThatDontFit)
{
	StartMovingBox({ 1.0f, 0.0f, 0.0f });

	// 60 steps and a half: four run, and the half is kept.
	Update(60.5f * s_step);
	EXPECT_NEAR(Transform(m_box).Translation.x, 3.5f * s_step, 1e-3f);

	// The next frame runs one step, not the dropped ones.
	Update(s_step);
	EXPECT_NEAR(Transform(m_box).Translation.x, 4.5f * s_step, 1e-3f);
}

TEST_F(SceneSteppingTest, ADynamicBodyMovesInEveryFrame)
{
	StartMovingBox({ 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f });
	Update(s_step, 2);

	// Four frames to a step.
	const float frameTime = s_step / 4.0f;
	for (int i = 0; i < 40; i++)
	{
		const Uge::TransformComponent before = Transform(m_box);
		Update(frameTime);

		EXPECT_NEAR(Transform(m_box).Translation.x - before.Translation.x, frameTime, 1e-4f) << "frame " << i;
		EXPECT_NEAR(Transform(m_box).Rotation.y - before.Rotation.y, frameTime, 1e-4f) << "frame " << i;
	}
}

TEST_F(SceneSteppingTest, AKinematicBodyMovesAtItsEntitysSpeedAtAnyFrameRate)
{
	StartPlatform();

	for (const float framesPerSecond : { 144.0f, 60.0f, 30.0f, 16.0f })
	{
		for (int i = 0; i < 60; i++)
		{
			UpdateAndMovePlatform(1.0f / framesPerSecond, { 2.0f, 0.0f, 0.0f });

			// The first frames still have the previous frame rate, or the start, in them.
			if (i >= 10)
			{
				EXPECT_NEAR(m_scene.GetPhysicsScene()->GetLinearVelocity(Body(m_platform)).x, 2.0f, 0.01f)
					<< framesPerSecond << " frames a second, frame " << i;
			}
		}
	}

	// Once the entity stops, the body reaches it and stops too.
	Update(s_step, 3);
	glm::vec3 position;
	glm::quat rotation;
	m_scene.GetPhysicsScene()->GetTransform(Body(m_platform), position, rotation);
	EXPECT_NEAR(position.x, Transform(m_platform).Translation.x, 1e-4f);
	EXPECT_EQ(m_scene.GetPhysicsScene()->GetLinearVelocity(Body(m_platform)), glm::vec3(0.0f));
}

TEST_F(SceneSteppingTest, AKinematicBodyNeverPassesItsEntityOrMovesBackInUnevenFrames)
{
	// Its speed isn't constant here: a script's move reaches physics a frame later, and is
	// spread over that frame's time.
	StartPlatform();

	const float frameTimes[] = { 0.004f, 0.021f, 0.009f, 0.038f, 0.1f };
	float lastPosition = 0.0f;
	for (int i = 0; i < 60; i++)
	{
		UpdateAndMovePlatform(frameTimes[i % std::size(frameTimes)], { 2.0f, 0.0f, 0.0f });

		glm::vec3 position;
		glm::quat rotation;
		m_scene.GetPhysicsScene()->GetTransform(Body(m_platform), position, rotation);
		EXPECT_GE(position.x, lastPosition - 1e-4f) << "frame " << i;
		EXPECT_LE(position.x, Transform(m_platform).Translation.x + 1e-4f) << "frame " << i;
		lastPosition = position.x;
	}
	EXPECT_GT(lastPosition, 3.0f);
}

TEST_F(SceneSteppingTest, AKinematicBodyCarriesABodyRestingOnIt)
{
	m_box = m_scene.CreateEntity("Box");
	Transform(m_box).Translation = { 0.0f, 0.5f, 0.0f };
	m_box.AddComponent<Uge::RigidbodyComponent>();
	m_box.AddComponent<Uge::BoxColliderComponent>();
	StartPlatform();

	// Long enough for both bodies to go to sleep; the moving platform has to wake the box.
	Update(s_step, 120);
	ASSERT_FALSE(m_scene.GetPhysicsScene()->IsActive(Body(m_box)));

	for (int i = 0; i < 180; i++)
	{
		UpdateAndMovePlatform(s_step, { 1.0f, 0.0f, 0.0f });
	}

	// The platform went 3 units. The box slips until friction has brought it up to speed.
	EXPECT_GT(Transform(m_box).Translation.x, 2.5f);
	EXPECT_NEAR(m_scene.GetPhysicsScene()->GetLinearVelocity(Body(m_box)).x, 1.0f, 0.05f);
	EXPECT_NEAR(Transform(m_box).Translation.y, 0.5f, 0.05f);
}

TEST_F(SceneSteppingTest, AKinematicBodyTurnsWithItsEntityAndLeavesItsRotationAlone)
{
	StartPlatform();

	// More than half a turn about y. Reading the body's rotation back as Euler angles would
	// give another set of angles for it.
	Transform(m_platform).Rotation = { 0.0f, 2.0f, 0.0f };
	Update(s_step, 3);
	EXPECT_EQ(Transform(m_platform).Rotation, glm::vec3(0.0f, 2.0f, 0.0f));

	glm::vec3 position;
	glm::quat rotation;
	m_scene.GetPhysicsScene()->GetTransform(Body(m_platform), position, rotation);
	EXPECT_NEAR(std::abs(glm::dot(rotation, glm::quat(glm::vec3(0.0f, 2.0f, 0.0f)))), 1.0f, 1e-5f);
}

TEST_F(SceneSteppingTest, AKinematicBodyGoesToSleepOnceItsEntityIsStill)
{
	StartPlatform();

	// A pose whose numbers aren't round, reached by moving, so rounding errors are left.
	Transform(m_platform).Rotation = { 0.3f, 0.7f, -0.2f };
	Transform(m_platform).Translation = { 1.37f, -2.91f, 0.73f };
	Update(s_step, 2);
	EXPECT_TRUE(m_scene.GetPhysicsScene()->IsActive(Body(m_platform)));

	Update(s_step, 120);
	EXPECT_FALSE(m_scene.GetPhysicsScene()->IsActive(Body(m_platform)));

	Transform(m_platform).Translation.x += 0.1f;
	Update(s_step);
	EXPECT_TRUE(m_scene.GetPhysicsScene()->IsActive(Body(m_platform)));
}

TEST_F(SceneSteppingTest, AKinematicTriggerStaysAwake)
{
	// Awake, it also detects bodies that are asleep.
	Entity trigger = m_scene.CreateEntity("Trigger");
	trigger.AddComponent<Uge::RigidbodyComponent>().Type = Uge::BodyType::Kinematic;
	trigger.AddComponent<Uge::BoxColliderComponent>().IsTrigger = true;
	m_scene.OnRuntimeStart();

	Update(s_step, 120);
	EXPECT_TRUE(m_scene.GetPhysicsScene()->IsActive(Body(trigger)));
}

TEST_F(SceneSteppingTest, PlayCanStartAgainAfterStopping)
{
	StartMovingBox({ 1.0f, 0.0f, 0.0f });
	Update(s_step, 30);
	m_scene.OnRuntimeStop();

	// The body starts from where the entity is now.
	const glm::vec3 start = Transform(m_box).Translation;
	m_scene.OnRuntimeStart();
	m_scene.GetPhysicsScene()->SetGravity(glm::vec3(0.0f));
	Update(s_step, 3);
	EXPECT_EQ(Transform(m_box).Translation, start);
}

namespace
{

	/** @brief A native script that counts its creations and destructions. */
	struct CountingScript : Uge::ScriptableEntity
	{
		static inline int Created = 0;
		static inline int Destroyed = 0;

		void OnCreate() override { Created++; }
		void OnDestroy() override { Destroyed++; }
	};

}

TEST_F(ScenePlayTest, StoppingPlayDestroysNativeScripts)
{
	CountingScript::Created = CountingScript::Destroyed = 0;

	Scene scene;
	scene.CreateEntity("Scripted").AddComponent<Uge::NativeScriptComponent>().Bind<CountingScript>();

	scene.OnRuntimeStart();
	scene.OnUpdateRuntime(Uge::Timestep(1.0f / 60.0f));
	EXPECT_EQ(CountingScript::Created, 1);

	scene.OnRuntimeStop();
	EXPECT_EQ(CountingScript::Destroyed, 1);
}

TEST_F(ScenePlayTest, DestroyingAnEntityDuringPlayDestroysItsNativeScript)
{
	CountingScript::Created = CountingScript::Destroyed = 0;

	Scene scene;
	Entity entity = scene.CreateEntity("Scripted");
	entity.AddComponent<Uge::NativeScriptComponent>().Bind<CountingScript>();

	scene.OnRuntimeStart();
	scene.OnUpdateRuntime(Uge::Timestep(1.0f / 60.0f));

	scene.DestroyEntity(entity);
	EXPECT_EQ(CountingScript::Destroyed, 1);

	scene.OnRuntimeStop();
	EXPECT_EQ(CountingScript::Destroyed, 1);
}

TEST(NativeScriptComponentTest, CopyingLeavesTheObjectBehind)
{
	Uge::NativeScriptComponent original;
	original.Bind<CountingScript>();
	original.Instance = original.InstantiateScript();

	Uge::NativeScriptComponent copy(original);
	EXPECT_EQ(copy.Instance, nullptr);
	EXPECT_EQ(copy.InstantiateScript, original.InstantiateScript);

	original.DestroyScript(&original);
}