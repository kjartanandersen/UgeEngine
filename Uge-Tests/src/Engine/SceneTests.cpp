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