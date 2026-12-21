/**
 * @file SceneSerializerTests.cpp
 * @brief Tests for Uge::SceneSerializer.
 */

#include <ugpch.h>

#include "TestSupport/TempProject.h"

#include "Uge/Project/Project.h"
#include "Uge/Scene/Components.h"
#include "Uge/Scene/Entity.h"
#include "Uge/Scene/Scene.h"
#include "Uge/Scene/SceneSerializer.h"
#include "Uge/Scripting/ScriptEngine.h"

#include <gtest/gtest.h>

#include <fstream>
#include <limits>
#include <type_traits>
#include <vector>

using Uge::Entity;
using Uge::Project;
using Uge::Scene;
using Uge::SceneSerializer;
using UgeTests::TempProject;

namespace
{

	/** @brief A project and a scene to save in it. */
	class SceneSerializerTest : public ::testing::Test
	{
	protected:
		void SetUp() override { m_scene = Uge::CreateRef<Scene>(); }

		/** @brief Saves m_scene and loads it into a new scene. */
		Uge::Ref<Scene> RoundTrip(const std::filesystem::path& relativePath = "Scenes/Test.uge")
		{
			const std::filesystem::path path = Project::GetAssetFileSystemPath(relativePath);
			std::filesystem::create_directories(path.parent_path());

			SceneSerializer(m_scene).Serialize(path);

			Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();
			m_deserialized = SceneSerializer(loaded).DeSerialize(path);

			return loaded;
		}

		TempProject m_project;
		Uge::Ref<Scene> m_scene;
		bool m_deserialized = false;
	};

}

TEST_F(SceneSerializerTest, WritesAFileThatCanBeReadBack)
{
	m_scene->CreateEntity("Entity");

	Uge::Ref<Scene> loaded = RoundTrip();

	EXPECT_TRUE(m_deserialized);
	EXPECT_EQ(loaded->GetAllEntitiesWith<Uge::IDComponent>().size(), 1u);
}

TEST_F(SceneSerializerTest, AnEmptySceneRoundTrips)
{
	Uge::Ref<Scene> loaded = RoundTrip();

	EXPECT_TRUE(m_deserialized);
	EXPECT_EQ(loaded->GetAllEntitiesWith<Uge::IDComponent>().size(), 0u);
}

TEST_F(SceneSerializerTest, PreservesEntityIdentity)
{
	// Entity references across a save go through the UUID.
	Entity original = m_scene->CreateEntity("Player");
	const Uge::UUID id = original.GetUUID();

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->GetEntityByUUID(id);
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.GetName(), "Player");
}

TEST_F(SceneSerializerTest, PreservesTransforms)
{
	Entity entity = m_scene->CreateEntity("Crate");
	Uge::TransformComponent& transform = entity.GetComponent<Uge::TransformComponent>();
	transform.Translation = glm::vec3(1.5f, -2.25f, 3.0f);
	transform.Rotation = glm::vec3(0.1f, 0.2f, 0.3f);
	transform.Scale = glm::vec3(2.0f, 0.5f, 1.5f);

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Crate");
	ASSERT_TRUE(restored);

	const Uge::TransformComponent& result = restored.GetComponent<Uge::TransformComponent>();
	EXPECT_NEAR(result.Translation.x, 1.5f, 1e-5f);
	EXPECT_NEAR(result.Translation.y, -2.25f, 1e-5f);
	EXPECT_NEAR(result.Translation.z, 3.0f, 1e-5f);
	EXPECT_NEAR(result.Rotation.x, 0.1f, 1e-5f);
	EXPECT_NEAR(result.Rotation.y, 0.2f, 1e-5f);
	EXPECT_NEAR(result.Rotation.z, 0.3f, 1e-5f);
	EXPECT_NEAR(result.Scale.x, 2.0f, 1e-5f);
	EXPECT_NEAR(result.Scale.y, 0.5f, 1e-5f);
	EXPECT_NEAR(result.Scale.z, 1.5f, 1e-5f);
}

TEST_F(SceneSerializerTest, PreservesCameraSettings)
{
	Entity entity = m_scene->CreateEntity("Camera");
	Uge::CameraComponent& camera = entity.AddComponent<Uge::CameraComponent>();
	camera.Primary = false; // The default is true.
	camera.FixedAspectRatio = true;
	camera.Cam.SetProjectionType(Uge::SceneCamera::ProjectionType::Perspective);
	camera.Cam.SetPerspVerticalFOV(70.0f);
	camera.Cam.SetPerspNearClip(0.25f);
	camera.Cam.SetPerspFarClip(750.0f);
	camera.Cam.SetOrthoSize(12.5f);
	camera.Cam.SetOrthoNearClip(-3.0f);
	camera.Cam.SetOrthoFarClip(4.5f);

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Camera");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::CameraComponent>());

	const Uge::CameraComponent& result = restored.GetComponent<Uge::CameraComponent>();
	EXPECT_FALSE(result.Primary);
	EXPECT_TRUE(result.FixedAspectRatio);
	EXPECT_EQ(result.Cam.GetProjectionType(), Uge::SceneCamera::ProjectionType::Perspective);
	EXPECT_NEAR(result.Cam.GetPerspVerticalFOV(), 70.0f, 1e-3f);
	EXPECT_NEAR(result.Cam.GetPerspNearClip(), 0.25f, 1e-5f);
	EXPECT_NEAR(result.Cam.GetPerspFarClip(), 750.0f, 1e-3f);
	EXPECT_NEAR(result.Cam.GetOrthoSize(), 12.5f, 1e-5f);
	EXPECT_NEAR(result.Cam.GetOrthoNearClip(), -3.0f, 1e-5f);
	EXPECT_NEAR(result.Cam.GetOrthoFarClip(), 4.5f, 1e-5f);
}

TEST_F(SceneSerializerTest, PreservesSpriteRenderers)
{
	Entity entity = m_scene->CreateEntity("Sprite");
	Uge::SpriteRendererComponent& sprite = entity.AddComponent<Uge::SpriteRendererComponent>();
	sprite.Color = glm::vec4(0.1f, 0.2f, 0.3f, 0.4f);
	sprite.TilingFactor = 3.5f;
	sprite.Texture = Uge::AssetHandle(0xABCDEF);

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Sprite");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::SpriteRendererComponent>());

	const Uge::SpriteRendererComponent& result = restored.GetComponent<Uge::SpriteRendererComponent>();
	EXPECT_NEAR(result.Color.r, 0.1f, 1e-5f);
	EXPECT_NEAR(result.Color.a, 0.4f, 1e-5f);
	EXPECT_NEAR(result.TilingFactor, 3.5f, 1e-5f);

	// Handles are saved whether or not the asset exists.
	EXPECT_EQ((uint64_t)result.Texture, 0xABCDEFull);
}

TEST_F(SceneSerializerTest, PreservesMeshHandles)
{
	Entity entity = m_scene->CreateEntity("Model");
	entity.AddComponent<Uge::MeshComponent>().Mesh = Uge::AssetHandle(0x123456);

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Model");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::MeshComponent>());
	EXPECT_EQ((uint64_t)restored.GetComponent<Uge::MeshComponent>().Mesh, 0x123456ull);
}

TEST_F(SceneSerializerTest, PreservesDirectionalLights)
{
	Entity entity = m_scene->CreateEntity("Sun");
	Uge::DirectionalLightComponent& light = entity.AddComponent<Uge::DirectionalLightComponent>();
	light.Color = glm::vec3(1.0f, 0.9f, 0.8f);
	light.Intensity = 4.5f;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Sun");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::DirectionalLightComponent>());

	const Uge::DirectionalLightComponent& result = restored.GetComponent<Uge::DirectionalLightComponent>();
	EXPECT_NEAR(result.Color.g, 0.9f, 1e-5f);
	EXPECT_NEAR(result.Intensity, 4.5f, 1e-5f);
}

TEST_F(SceneSerializerTest, PreservesTextComponents)
{
	Entity entity = m_scene->CreateEntity("Label");
	Uge::TextComponent& text = entity.AddComponent<Uge::TextComponent>();
	text.TextString = "Hello, Uge";
	text.Kerning = 0.5f;
	text.LineSpacing = 1.25f;
	text.Color = glm::vec4(1.0f, 0.0f, 0.5f, 0.75f);

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Label");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::TextComponent>());

	const Uge::TextComponent& result = restored.GetComponent<Uge::TextComponent>();
	EXPECT_EQ(result.TextString, "Hello, Uge");
	EXPECT_NEAR(result.Kerning, 0.5f, 1e-5f);
	EXPECT_NEAR(result.LineSpacing, 1.25f, 1e-5f);
	EXPECT_NEAR(result.Color.r, 1.0f, 1e-5f);
	EXPECT_NEAR(result.Color.g, 0.0f, 1e-5f);
	EXPECT_NEAR(result.Color.b, 0.5f, 1e-5f);
	EXPECT_NEAR(result.Color.a, 0.75f, 1e-5f);
}

TEST_F(SceneSerializerTest, PreservesEveryEntityInTheScene)
{
	for (int i = 0; i < 25; i++)
	{
		m_scene->CreateEntity("Entity" + std::to_string(i));
	}

	Uge::Ref<Scene> loaded = RoundTrip();

	EXPECT_EQ(loaded->GetAllEntitiesWith<Uge::IDComponent>().size(), 25u);
	EXPECT_TRUE(loaded->FindEntityByName("Entity0"));
	EXPECT_TRUE(loaded->FindEntityByName("Entity24"));
}

TEST_F(SceneSerializerTest, ComponentsAreNotAddedToEntitiesThatDidNotHaveThem)
{
	m_scene->CreateEntity("Plain");

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Plain");
	ASSERT_TRUE(restored);
	EXPECT_FALSE(restored.HasComponent<Uge::CameraComponent>());
	EXPECT_FALSE(restored.HasComponent<Uge::SpriteRendererComponent>());
	EXPECT_FALSE(restored.HasComponent<Uge::MeshComponent>());
}

namespace
{
	/** @brief Adds each component type in the group that the entity doesn't have yet. */
	template<typename... Component>
	void AddEveryComponent(Uge::ComponentGroup<Component...>, Entity entity)
	{
		([&]()
		{
			if (!entity.HasComponent<Component>())
			{
				entity.AddComponent<Component>();
			}
		}(), ...);
	}

	/** @brief Checks that the entity has each component type in the group but a native script. */
	template<typename... Component>
	void ExpectEverySavedComponent(Uge::ComponentGroup<Component...>, Entity entity)
	{
		([&]()
		{
			// A native script is a C++ type bound in code, which a file can't name.
			const bool saved = !std::is_same_v<Component, Uge::NativeScriptComponent>;
			EXPECT_EQ(entity.HasComponent<Component>(), saved) << typeid(Component).name();
		}(), ...);
	}
}

TEST_F(SceneSerializerTest, EveryComponentTypeButNativeScriptIsSaved)
{
	Entity entity = m_scene->CreateEntity("Everything");
	AddEveryComponent(Uge::AllComponents{}, entity);

	Uge::Ref<Scene> loaded = RoundTrip();
	ASSERT_TRUE(m_deserialized);

	Entity restored = loaded->FindEntityByName("Everything");
	ASSERT_TRUE(restored);
	ExpectEverySavedComponent(Uge::AllComponents{}, restored);
}

TEST_F(SceneSerializerTest, TheSceneIsNamedAfterItsPathRelativeToTheContentRoot)
{
	Uge::Ref<Scene> loaded = RoundTrip("Scenes/Named.uge");

	EXPECT_NE(loaded->GetName().find("Named.uge"), std::string::npos);
}

TEST_F(SceneSerializerTest, DeserializingAFileThatIsNotASceneFails)
{
	const std::filesystem::path path = m_project.WriteAssetFile("NotAScene.uge",
		"SomethingElse:\n  key: value\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();

	EXPECT_FALSE(SceneSerializer(loaded).DeSerialize(path));
	EXPECT_EQ(loaded->GetAllEntitiesWith<Uge::IDComponent>().size(), 0u);
}

TEST_F(SceneSerializerTest, DeserializingAMissingFileFailsWithoutThrowing)
{
	// A missing file raises YAML::BadFile, which isn't a ParserException.
	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();

	bool result = true;
	EXPECT_NO_THROW({
		result = SceneSerializer(loaded).DeSerialize(m_project.AssetDirectory() / "Gone.uge");
		});

	EXPECT_FALSE(result);
}

TEST_F(SceneSerializerTest, DeserializingMalformedYamlFails)
{
	const std::filesystem::path path = m_project.WriteAssetFile("Broken.uge",
		"Scene: [unterminated\n  - nonsense: {\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();

	EXPECT_FALSE(SceneSerializer(loaded).DeSerialize(path));
}

TEST_F(SceneSerializerTest, AcceptsBooleansWrittenAsIntegers)
{
	// Flags written as 0 and 1, which yaml-cpp's bool conversion rejects, still load.
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/IntBools.uge",
		"Scene: IntBools\n"
		"Entities:\n"
		"  - Entity: 42\n"
		"    TagComponent:\n"
		"      Tag: Collider\n"
		"    MeshColliderComponent:\n"
		"      Convex: 0\n"
		"      IsTrigger: 1\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(loaded).DeSerialize(path));

	Entity restored = loaded->FindEntityByName("Collider");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::MeshColliderComponent>());

	// Both differ from the defaults, so they were read.
	const Uge::MeshColliderComponent& collider = restored.GetComponent<Uge::MeshColliderComponent>();
	EXPECT_FALSE(collider.Convex);
	EXPECT_TRUE(collider.IsTrigger);
}

TEST_F(SceneSerializerTest, AMistypedValueFailsTheLoadWithoutThrowing)
{
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/Mistyped.uge",
		"Scene: Mistyped\n"
		"Entities:\n"
		"  - Entity: 7\n"
		"    TagComponent:\n"
		"      Tag: Light\n"
		"    DirectionalLightComponent:\n"
		"      Intensity: bright\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();

	bool result = true;
	EXPECT_NO_THROW({ result = SceneSerializer(loaded).DeSerialize(path); });
	EXPECT_FALSE(result);
}

TEST_F(SceneSerializerTest, ANumberOutsideItsEnumKeepsTheDefault)
{
	// 257 is Moving if it is cut to the byte that holds a layer.
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/BadEnums.uge",
		"Scene: BadEnums\n"
		"Entities:\n"
		"  - Entity: 7\n"
		"    TagComponent:\n"
		"      Tag: Box\n"
		"    CameraComponent:\n"
		"      Camera:\n"
		"        ProjectionType: -1\n"
		"    RigidbodyComponent:\n"
		"      BodyType: 3\n"
		"      Layer: 257\n"
		"      Mass: 5\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(loaded).DeSerialize(path));

	Entity restored = loaded->FindEntityByName("Box");
	ASSERT_TRUE(restored);
	EXPECT_EQ(restored.GetComponent<Uge::CameraComponent>().Cam.GetProjectionType(),
		Uge::CameraComponent().Cam.GetProjectionType());

	const Uge::RigidbodyComponent& body = restored.GetComponent<Uge::RigidbodyComponent>();
	EXPECT_EQ(body.Type, Uge::BodyType::Dynamic);
	EXPECT_EQ(body.Layer, Uge::PhysicsLayer::Moving);
	EXPECT_EQ(body.Mass, 5.0f);
}

TEST_F(SceneSerializerTest, AScriptComponentWithAnUnknownClassStillSaves)
{
	// The script engine isn't started, so no class is known. The component and class name
	// are saved, with no fields.
	Entity entity = m_scene->CreateEntity("Scripted");
	entity.AddComponent<Uge::ScriptComponent>().ClassName = "Game.DoesNotExist";

	Uge::Ref<Scene> loaded = RoundTrip();

	EXPECT_TRUE(m_deserialized);
	Entity restored = loaded->FindEntityByName("Scripted");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::ScriptComponent>());
	EXPECT_EQ(restored.GetComponent<Uge::ScriptComponent>().ClassName, "Game.DoesNotExist");
}

TEST_F(SceneSerializerTest, AMeshComponentWithoutAHandleHasNoMesh)
{
	// An old scene names the mesh by path, with no MeshHandle key. The component loads with
	// no mesh.
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/OldMesh.uge",
		"Scene: OldMesh\n"
		"Entities:\n"
		"  - Entity: 5\n"
		"    TagComponent:\n"
		"      Tag: Backpack\n"
		"    MeshComponent:\n"
		"      Path: Mesh/backpack/scene.gltf\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(loaded).DeSerialize(path));

	Entity restored = loaded->FindEntityByName("Backpack");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::MeshComponent>());
	EXPECT_EQ((uint64_t)restored.GetComponent<Uge::MeshComponent>().Mesh, 0ull);
}

namespace
{
	/** @brief A physics material with no default values. */
	Uge::PhysicsMaterial DistinctMaterial()
	{
		Uge::PhysicsMaterial material;
		material.Friction = 0.7f;
		material.Restitution = 0.25f;
		material.Density = 500.0f;
		return material;
	}

	void ExpectDistinctMaterial(const Uge::PhysicsMaterial& material)
	{
		EXPECT_NEAR(material.Friction, 0.7f, 1e-5f);
		EXPECT_NEAR(material.Restitution, 0.25f, 1e-5f);
		EXPECT_NEAR(material.Density, 500.0f, 1e-3f);
	}

	void ExpectSameVector(const glm::vec3& actual, const glm::vec3& expected)
	{
		EXPECT_NEAR(actual.x, expected.x, 1e-5f);
		EXPECT_NEAR(actual.y, expected.y, 1e-5f);
		EXPECT_NEAR(actual.z, expected.z, 1e-5f);
	}
}

TEST_F(SceneSerializerTest, PreservesRigidbodies)
{
	Entity entity = m_scene->CreateEntity("Crate");
	Uge::RigidbodyComponent& body = entity.AddComponent<Uge::RigidbodyComponent>();
	body.Type = Uge::BodyType::Kinematic;
	body.Layer = Uge::PhysicsLayer::Static;
	body.Mass = 3.5f;
	body.LinearDamping = 0.2f;
	body.AngularDamping = 0.3f;
	body.GravityFactor = 0.5f;
	body.FixedRotation = true;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Crate");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::RigidbodyComponent>());

	const Uge::RigidbodyComponent& result = restored.GetComponent<Uge::RigidbodyComponent>();
	EXPECT_EQ(result.Type, Uge::BodyType::Kinematic);
	EXPECT_EQ(result.Layer, Uge::PhysicsLayer::Static);
	EXPECT_NEAR(result.Mass, 3.5f, 1e-5f);
	EXPECT_NEAR(result.LinearDamping, 0.2f, 1e-5f);
	EXPECT_NEAR(result.AngularDamping, 0.3f, 1e-5f);
	EXPECT_NEAR(result.GravityFactor, 0.5f, 1e-5f);
	EXPECT_TRUE(result.FixedRotation);
}

TEST_F(SceneSerializerTest, PreservesBoxColliders)
{
	Entity entity = m_scene->CreateEntity("Wall");
	Uge::BoxColliderComponent& box = entity.AddComponent<Uge::BoxColliderComponent>();
	box.Offset = { 1.0f, 2.0f, 3.0f };
	box.HalfExtents = { 0.5f, 1.5f, 2.5f };
	box.Material = DistinctMaterial();
	box.IsTrigger = true;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Wall");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::BoxColliderComponent>());

	const Uge::BoxColliderComponent& result = restored.GetComponent<Uge::BoxColliderComponent>();
	ExpectSameVector(result.Offset, { 1.0f, 2.0f, 3.0f });
	ExpectSameVector(result.HalfExtents, { 0.5f, 1.5f, 2.5f });
	ExpectDistinctMaterial(result.Material);
	EXPECT_TRUE(result.IsTrigger);
}

TEST_F(SceneSerializerTest, PreservesSphereColliders)
{
	Entity entity = m_scene->CreateEntity("Ball");
	Uge::SphereColliderComponent& sphere = entity.AddComponent<Uge::SphereColliderComponent>();
	sphere.Offset = { -1.0f, 0.5f, 2.0f };
	sphere.Radius = 1.25f;
	sphere.Material = DistinctMaterial();
	sphere.IsTrigger = true;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Ball");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::SphereColliderComponent>());

	const Uge::SphereColliderComponent& result = restored.GetComponent<Uge::SphereColliderComponent>();
	ExpectSameVector(result.Offset, { -1.0f, 0.5f, 2.0f });
	EXPECT_NEAR(result.Radius, 1.25f, 1e-5f);
	ExpectDistinctMaterial(result.Material);
	EXPECT_TRUE(result.IsTrigger);
}

TEST_F(SceneSerializerTest, PreservesCapsuleColliders)
{
	Entity entity = m_scene->CreateEntity("Pill");
	Uge::CapsuleColliderComponent& capsule = entity.AddComponent<Uge::CapsuleColliderComponent>();
	capsule.Offset = { 0.0f, 1.0f, 0.0f };
	capsule.Radius = 0.4f;
	capsule.HalfHeight = 1.75f; // Not whole, so rounding would show.
	capsule.Material = DistinctMaterial();
	capsule.IsTrigger = true;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Pill");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::CapsuleColliderComponent>());

	const Uge::CapsuleColliderComponent& result = restored.GetComponent<Uge::CapsuleColliderComponent>();
	ExpectSameVector(result.Offset, { 0.0f, 1.0f, 0.0f });
	EXPECT_NEAR(result.Radius, 0.4f, 1e-5f);
	EXPECT_NEAR(result.HalfHeight, 1.75f, 1e-5f);
	ExpectDistinctMaterial(result.Material);
	EXPECT_TRUE(result.IsTrigger);
}

TEST_F(SceneSerializerTest, PreservesMeshColliders)
{
	// The handle is saved and loaded without the model existing.
	Entity entity = m_scene->CreateEntity("Rock");
	Uge::MeshColliderComponent& collider = entity.AddComponent<Uge::MeshColliderComponent>();
	collider.Mesh = Uge::AssetHandle(1234567ull);
	collider.Convex = false;
	collider.Offset = { 2.0f, 0.0f, -1.0f };
	collider.Material = DistinctMaterial();
	collider.IsTrigger = true;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Rock");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::MeshColliderComponent>());

	const Uge::MeshColliderComponent& result = restored.GetComponent<Uge::MeshColliderComponent>();
	EXPECT_EQ((uint64_t)result.Mesh, 1234567ull);
	EXPECT_FALSE(result.Convex);
	ExpectSameVector(result.Offset, { 2.0f, 0.0f, -1.0f });
	ExpectDistinctMaterial(result.Material);
	EXPECT_TRUE(result.IsTrigger);
}

TEST_F(SceneSerializerTest, PreservesSkyLights)
{
	Entity entity = m_scene->CreateEntity("Sky");
	Uge::SkyLightComponent& sky = entity.AddComponent<Uge::SkyLightComponent>();
	sky.Environment = Uge::AssetHandle(7654321ull);
	sky.Intensity = 2.5f;

	Uge::Ref<Scene> loaded = RoundTrip();

	Entity restored = loaded->FindEntityByName("Sky");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::SkyLightComponent>());

	const Uge::SkyLightComponent& result = restored.GetComponent<Uge::SkyLightComponent>();
	EXPECT_EQ((uint64_t)result.Environment, 7654321ull);
	EXPECT_NEAR(result.Intensity, 2.5f, 1e-5f);
}

TEST_F(SceneSerializerTest, AMissingKeyKeepsTheDefault)
{
	// Rotation, Scale, the Camera map, Kerning and Color are all left out.
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/Sparse.uge",
		"Scene: Sparse\n"
		"Entities:\n"
		"  - Entity: 11\n"
		"    TagComponent:\n"
		"      Tag: Sparse\n"
		"    TransformComponent:\n"
		"      Translation: [1, 2, 3]\n"
		"    CameraComponent:\n"
		"      FixedAspectRatio: true\n"
		"    TextComponent:\n"
		"      TextString: Hi\n");

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(loaded).DeSerialize(path));

	Entity restored = loaded->FindEntityByName("Sparse");
	ASSERT_TRUE(restored);

	const Uge::TransformComponent defaultTransform;
	const Uge::TransformComponent& transform = restored.GetComponent<Uge::TransformComponent>();
	ExpectSameVector(transform.Translation, { 1.0f, 2.0f, 3.0f });
	ExpectSameVector(transform.Rotation, defaultTransform.Rotation);
	ExpectSameVector(transform.Scale, defaultTransform.Scale);

	ASSERT_TRUE(restored.HasComponent<Uge::CameraComponent>());
	const Uge::SceneCamera defaultCamera;
	const Uge::CameraComponent& camera = restored.GetComponent<Uge::CameraComponent>();
	EXPECT_TRUE(camera.FixedAspectRatio);
	EXPECT_TRUE(camera.Primary);
	EXPECT_EQ(camera.Cam.GetProjectionType(), defaultCamera.GetProjectionType());
	EXPECT_NEAR(camera.Cam.GetOrthoSize(), defaultCamera.GetOrthoSize(), 1e-5f);

	ASSERT_TRUE(restored.HasComponent<Uge::TextComponent>());
	const Uge::TextComponent& text = restored.GetComponent<Uge::TextComponent>();
	EXPECT_EQ(text.TextString, "Hi");
	EXPECT_NEAR(text.Kerning, 0.0f, 1e-5f);
	EXPECT_NEAR(text.Color.a, 1.0f, 1e-5f);
}

TEST_F(SceneSerializerTest, AScriptComponentWithNoClassKeepsItsEmptyName)
{
	// A script component with no class yet survives a round trip.
	Entity entity = m_scene->CreateEntity("Unassigned");
	entity.AddComponent<Uge::ScriptComponent>();

	Uge::Ref<Scene> loaded = RoundTrip();
	ASSERT_TRUE(m_deserialized);

	Entity restored = loaded->FindEntityByName("Unassigned");
	ASSERT_TRUE(restored);
	ASSERT_TRUE(restored.HasComponent<Uge::ScriptComponent>());
	EXPECT_TRUE(restored.GetComponent<Uge::ScriptComponent>().ClassName.empty());
}

namespace
{
	/** @brief Starts the script engine for one test, and shuts it down at the end. */
	struct ScopedScriptEngine
	{
		ScopedScriptEngine() { Uge::ScriptEngine::Init(); }
		~ScopedScriptEngine() { Uge::ScriptEngine::Shutdown(); }
	};
}

TEST_F(SceneSerializerTest, AScriptWhoseClassIsMissingKeepsItsFieldValues)
{
	// From the repo root, Init() finds no Mono runtime, so it only creates the field
	// storage. Elsewhere it would start Mono, which can't start twice in one process.
	if (std::filesystem::exists("mono/lib"))
	{
		GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
	}
	ScopedScriptEngine scriptEngine;

	const std::filesystem::path original = m_project.WriteAssetFile("Scenes/Scripted.uge",
		"Scene: Scripted\n"
		"Entities:\n"
		"  - Entity: 42\n"
		"    TagComponent:\n"
		"      Tag: Player\n"
		"    ScriptComponent:\n"
		"      ClassName: Game.Player\n"
		"      ScriptFields:\n"
		"        - Name: Speed\n"
		"          Type: Float\n"
		"          Data: 2.5\n");

	Uge::Ref<Scene> opened = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(opened).DeSerialize(original));

	const std::filesystem::path resaved = Project::GetAssetFileSystemPath("Scenes/Resaved.uge");
	SceneSerializer(opened).Serialize(resaved);

	// Restart the engine, so the value comes from the saved file.
	Uge::ScriptEngine::Shutdown();
	Uge::ScriptEngine::Init();

	Uge::Ref<Scene> reopened = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(reopened).DeSerialize(resaved));

	Uge::ScriptFieldMap* fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);
	auto speed = fields->find("Speed");
	ASSERT_NE(speed, fields->end());
	EXPECT_EQ(speed->second.Field.Type, Uge::ScriptFieldType::Float);
	EXPECT_FLOAT_EQ(speed->second.GetValue<float>(), 2.5f);
}

namespace
{
	/** @brief Stores a field value for an entity, as the editor does. */
	template<typename T>
	void StoreField(Uge::ScriptFieldMap& fields, const std::string& name, Uge::ScriptFieldType type, T value)
	{
		Uge::ScriptFieldInstance& field = fields[name];
		field.Field.Name = name;
		field.Field.Type = type;
		if constexpr (std::is_same_v<T, std::string>)
		{
			field.SetString(value);
		}
		else
		{
			field.SetValue(value);
		}
	}

	/** @brief A string field's value that YAML could read as something else. */
	const std::vector<std::string> s_awkwardStrings = {
		"", "Hello, world", "~", "null", "true", "123", "line one\nline two", "  padded  ",
		"# not a comment", "key: value", "- item", "'single' \"double\"", "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80",
	};
}

TEST_F(SceneSerializerTest, EveryScriptFieldTypeKeepsItsValue)
{
	if (std::filesystem::exists("mono/lib"))
	{
		GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
	}
	ScopedScriptEngine scriptEngine;
	using Uge::ScriptFieldType;

	Entity entity = m_scene->CreateEntityWithUUID(Uge::UUID(42), "Player");
	entity.AddComponent<Uge::ScriptComponent>().ClassName = "Game.Player";

	Uge::ScriptFieldMap* fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);

	StoreField(*fields, "Float", ScriptFieldType::Float, 2.5f);
	StoreField(*fields, "Double", ScriptFieldType::Double, 0.1 + 0.2);
	StoreField(*fields, "Bool", ScriptFieldType::Bool, true);
	StoreField(*fields, "Byte", ScriptFieldType::Byte, (int8_t)-128);
	StoreField(*fields, "UByte", ScriptFieldType::UByte, (uint8_t)255);
	StoreField(*fields, "Short", ScriptFieldType::Short, (int16_t)-32768);
	StoreField(*fields, "UShort", ScriptFieldType::UShort, (uint16_t)65535);
	StoreField(*fields, "Int", ScriptFieldType::Int, (int32_t)-2147483647 - 1);
	StoreField(*fields, "UInt", ScriptFieldType::UInt, (uint32_t)4294967295u);
	StoreField(*fields, "Long", ScriptFieldType::Long, std::numeric_limits<int64_t>::min());
	StoreField(*fields, "ULong", ScriptFieldType::ULong, std::numeric_limits<uint64_t>::max());
	StoreField(*fields, "Vector2", ScriptFieldType::Vector2, glm::vec2(1.5f, -2.0f));
	StoreField(*fields, "Vector3", ScriptFieldType::Vector3, glm::vec3(1.0f, 2.0f, 3.25f));
	StoreField(*fields, "Vector4", ScriptFieldType::Vector4, glm::vec4(-1.0f, 0.5f, 8.0f, 16.0f));
	StoreField(*fields, "Entity", ScriptFieldType::Entity, Uge::UUID(0xDEADBEEFCAFEull));
	StoreField(*fields, "NoEntity", ScriptFieldType::Entity, Uge::UUID(0));
	StoreField(*fields, "CharAscii", ScriptFieldType::Char, (uint16_t)'A');
	StoreField(*fields, "CharDigit", ScriptFieldType::Char, (uint16_t)'5');
	StoreField(*fields, "CharAccent", ScriptFieldType::Char, (uint16_t)0xE9);
	StoreField(*fields, "CharEuro", ScriptFieldType::Char, (uint16_t)0x20AC);
	StoreField(*fields, "CharNull", ScriptFieldType::Char, (uint16_t)0);
	for (size_t i = 0; i < s_awkwardStrings.size(); i++)
	{
		StoreField(*fields, "String" + std::to_string(i), ScriptFieldType::String, s_awkwardStrings[i]);
	}

	const std::filesystem::path path = Project::GetAssetFileSystemPath("Scenes/Fields.uge");
	std::filesystem::create_directories(path.parent_path());
	ASSERT_TRUE(SceneSerializer(m_scene).Serialize(path));

	// Restart the engine, so the values come from the file.
	Uge::ScriptEngine::Shutdown();
	Uge::ScriptEngine::Init();

	Uge::Ref<Scene> loaded = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(loaded).DeSerialize(path));

	fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);

	auto field = [&](const std::string& name, ScriptFieldType type) -> const Uge::ScriptFieldInstance&
	{
		static const Uge::ScriptFieldInstance missing;
		auto it = fields->find(name);
		EXPECT_NE(it, fields->end()) << name;
		if (it == fields->end())
		{
			return missing;
		}
		EXPECT_EQ(it->second.Field.Type, type) << name;
		return it->second;
	};

	EXPECT_EQ(field("Float", ScriptFieldType::Float).GetValue<float>(), 2.5f);
	EXPECT_EQ(field("Double", ScriptFieldType::Double).GetValue<double>(), 0.1 + 0.2);
	EXPECT_EQ(field("Bool", ScriptFieldType::Bool).GetValue<bool>(), true);
	EXPECT_EQ(field("Byte", ScriptFieldType::Byte).GetValue<int8_t>(), -128);
	EXPECT_EQ(field("UByte", ScriptFieldType::UByte).GetValue<uint8_t>(), 255);
	EXPECT_EQ(field("Short", ScriptFieldType::Short).GetValue<int16_t>(), -32768);
	EXPECT_EQ(field("UShort", ScriptFieldType::UShort).GetValue<uint16_t>(), 65535);
	EXPECT_EQ(field("Int", ScriptFieldType::Int).GetValue<int32_t>(), -2147483647 - 1);
	EXPECT_EQ(field("UInt", ScriptFieldType::UInt).GetValue<uint32_t>(), 4294967295u);
	EXPECT_EQ(field("Long", ScriptFieldType::Long).GetValue<int64_t>(), std::numeric_limits<int64_t>::min());
	EXPECT_EQ(field("ULong", ScriptFieldType::ULong).GetValue<uint64_t>(), std::numeric_limits<uint64_t>::max());
	EXPECT_EQ(field("Vector2", ScriptFieldType::Vector2).GetValue<glm::vec2>(), glm::vec2(1.5f, -2.0f));
	EXPECT_EQ(field("Vector3", ScriptFieldType::Vector3).GetValue<glm::vec3>(), glm::vec3(1.0f, 2.0f, 3.25f));
	EXPECT_EQ(field("Vector4", ScriptFieldType::Vector4).GetValue<glm::vec4>(), glm::vec4(-1.0f, 0.5f, 8.0f, 16.0f));
	EXPECT_EQ((uint64_t)field("Entity", ScriptFieldType::Entity).GetValue<Uge::UUID>(), 0xDEADBEEFCAFEull);
	EXPECT_EQ((uint64_t)field("NoEntity", ScriptFieldType::Entity).GetValue<Uge::UUID>(), 0u);
	EXPECT_EQ(field("CharAscii", ScriptFieldType::Char).GetValue<uint16_t>(), 'A');
	EXPECT_EQ(field("CharDigit", ScriptFieldType::Char).GetValue<uint16_t>(), '5');
	EXPECT_EQ(field("CharAccent", ScriptFieldType::Char).GetValue<uint16_t>(), 0xE9);
	EXPECT_EQ(field("CharEuro", ScriptFieldType::Char).GetValue<uint16_t>(), 0x20AC);
	EXPECT_EQ(field("CharNull", ScriptFieldType::Char).GetValue<uint16_t>(), 0);
	for (size_t i = 0; i < s_awkwardStrings.size(); i++)
	{
		EXPECT_EQ(field("String" + std::to_string(i), ScriptFieldType::String).GetString(), s_awkwardStrings[i]) << i;
	}
}

TEST_F(SceneSerializerTest, AFieldValueOfAnUnknownTypeIsLeftOut)
{
	if (std::filesystem::exists("mono/lib"))
	{
		GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
	}
	ScopedScriptEngine scriptEngine;

	Entity entity = m_scene->CreateEntityWithUUID(Uge::UUID(42), "Player");
	entity.AddComponent<Uge::ScriptComponent>().ClassName = "Game.Player";

	Uge::ScriptFieldMap* fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);
	StoreField(*fields, "Speed", Uge::ScriptFieldType::Float, 2.5f);
	StoreField(*fields, "Unsupported", Uge::ScriptFieldType::None, 0);

	const std::filesystem::path path = Project::GetAssetFileSystemPath("Scenes/Fields.uge");
	std::filesystem::create_directories(path.parent_path());
	SceneSerializer(m_scene).Serialize(path);

	std::ifstream in(path);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	EXPECT_NE(text.find("Speed"), std::string::npos);
	EXPECT_EQ(text.find("Unsupported"), std::string::npos);
}

TEST_F(SceneSerializerTest, ACharAboveUFFFFReadsAsTheReplacementCharacter)
{
	if (std::filesystem::exists("mono/lib"))
	{
		GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
	}
	ScopedScriptEngine scriptEngine;

	// A C# char is one UTF-16 code unit, and U+1F600 needs two.
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/Char.uge",
		"Scene: Char\n"
		"Entities:\n"
		"  - Entity: 42\n"
		"    TagComponent:\n"
		"      Tag: Player\n"
		"    ScriptComponent:\n"
		"      ClassName: Game.Player\n"
		"      ScriptFields:\n"
		"        - Name: Letter\n"
		"          Type: Char\n"
		"          Data: \"\xF0\x9F\x98\x80\"\n");

	Uge::Ref<Scene> opened = Uge::CreateRef<Scene>();
	ASSERT_TRUE(SceneSerializer(opened).DeSerialize(path));

	Uge::ScriptFieldMap* fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);
	auto letter = fields->find("Letter");
	ASSERT_NE(letter, fields->end());
	EXPECT_EQ(letter->second.GetValue<uint16_t>(), 0xFFFD);
}

TEST_F(SceneSerializerTest, SavingIntoAMissingFolderFails)
{
	m_scene->CreateEntity("Crate");
	const std::filesystem::path path = Project::GetAssetFileSystemPath("NoSuchFolder/Level.uge");

	EXPECT_FALSE(SceneSerializer(m_scene).Serialize(path));
	EXPECT_FALSE(std::filesystem::exists(path));
}

TEST_F(SceneSerializerTest, AFailedSaveLeavesThePreviousFileIntact)
{
	const std::filesystem::path path = m_project.WriteAssetFile("Scenes/Level.uge", "previous contents\n");
	m_scene->CreateEntity("Crate");

	// On Windows a file open in std::ifstream can't be replaced, so the final rename fails.
	bool saved = true;
	{
		std::ifstream held(path);
		ASSERT_TRUE(held.is_open());
		saved = SceneSerializer(m_scene).Serialize(path);
	}
	EXPECT_FALSE(saved);

	std::ifstream in(path);
	const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	EXPECT_EQ(text, "previous contents\n");

	std::filesystem::path temp = path;
	temp += ".tmp";
	EXPECT_FALSE(std::filesystem::exists(temp));
}

