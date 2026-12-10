/**
 * @file SceneHierarchyPanelTests.cpp
 * @brief Tests for the scene hierarchy and properties panel.
 */

#include <ugpch.h>

#include "Panels/SceneHierarchyPanel.h"

#include "TestSupport/HeadlessImGui.h"
#include "TestSupport/MockTexture2D.h"
#include "TestSupport/TempProject.h"

#include "Uge/Asset/EditorAssetManager.h"
#include "Uge/Project/Project.h"
#include "Uge/Scene/Components.h"
#include "Uge/Scene/Entity.h"
#include "Uge/Scene/Scene.h"
#include "Uge/Scripting/ScriptEngine.h"

#include <gtest/gtest.h>

#include <vector>

using Uge::Entity;
using Uge::Project;
using Uge::Scene;
using Uge::SceneHierarchyPanel;
using UgeTests::TempProject;

namespace
{

	/**
	 * @brief An ImGui context and an active project, which the asset fields need.
	 */
	class SceneHierarchyPanelTest : public UgeTests::HeadlessImGuiTest
	{
	protected:
		void SetUp() override
		{
			UgeTests::HeadlessImGuiTest::SetUp();
			m_scene = Uge::CreateRef<Scene>();
		}

		Uge::Ref<Uge::EditorAssetManager> Manager() const
		{
			return Project::GetActive()->GetEditorAssetManager();
		}

		TempProject m_project;
		SceneHierarchyPanel m_panel;
		Uge::Ref<Scene> m_scene;
	};

}

TEST_F(SceneHierarchyPanelTest, RendersWithNoContext)
{
	// The editor draws its panels before a scene is opened.
	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersAnEmptyScene)
{
	m_panel.SetContext(m_scene);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersATreeOfEntities)
{
	for (int i = 0; i < 10; i++)
	{
		m_scene->CreateEntity("Entity" + std::to_string(i));
	}

	m_panel.SetContext(m_scene);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, SetContextClearsTheSelection)
{
	Entity entity = m_scene->CreateEntity("Selected");
	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);
	ASSERT_TRUE(m_panel.GetSelectedEntity());

	// A new scene clears the selection, which belongs to the old one.
	m_panel.SetContext(Uge::CreateRef<Scene>());

	EXPECT_FALSE(m_panel.GetSelectedEntity());
}

TEST_F(SceneHierarchyPanelTest, RendersThePropertiesOfASelectedEntity)
{
	Entity entity = m_scene->CreateEntity("Selected");

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });

	EXPECT_EQ(m_panel.GetSelectedEntity(), entity);
}

TEST_F(SceneHierarchyPanelTest, RendersEveryComponentInspector)
{
	// One entity with every component, so every DrawComponent block runs.
	Entity entity = m_scene->CreateEntity("Everything");
	entity.AddComponent<Uge::CameraComponent>();
	entity.AddComponent<Uge::SpriteRendererComponent>();
	entity.AddComponent<Uge::MeshComponent>();
	entity.AddComponent<Uge::SkyLightComponent>();
	entity.AddComponent<Uge::DirectionalLightComponent>();
	entity.AddComponent<Uge::TextComponent>();
	entity.AddComponent<Uge::RigidbodyComponent>();
	entity.AddComponent<Uge::BoxColliderComponent>();
	entity.AddComponent<Uge::SphereColliderComponent>();
	entity.AddComponent<Uge::CapsuleColliderComponent>();
	entity.AddComponent<Uge::MeshColliderComponent>();

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersAnOrthographicCameraInspector)
{
	// Each projection type draws different widgets.
	Entity entity = m_scene->CreateEntity("Camera");
	entity.AddComponent<Uge::CameraComponent>().Cam.SetProjectionType(
		Uge::SceneCamera::ProjectionType::Orthographic);

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersAPerspectiveCameraInspector)
{
	Entity entity = m_scene->CreateEntity("Camera");
	entity.AddComponent<Uge::CameraComponent>().Cam.SetProjectionType(
		Uge::SceneCamera::ProjectionType::Perspective);

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersAnUnassignedAssetSlotAsNone)
{
	Entity entity = m_scene->CreateEntity("Sprite");
	entity.AddComponent<Uge::SpriteRendererComponent>().Texture = 0;

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersADanglingAssetHandleWithoutResolvingIt)
{
	// Handles to deleted assets show as invalid instead of asserting.
	Entity entity = m_scene->CreateEntity("Broken");
	entity.AddComponent<Uge::SpriteRendererComponent>().Texture = Uge::AssetHandle(0xDEAD);
	entity.AddComponent<Uge::MeshComponent>().Mesh = Uge::AssetHandle(0xBEEF);
	entity.AddComponent<Uge::SkyLightComponent>().Environment = Uge::AssetHandle(0xF00D);

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });

	// Drawing registered nothing.
	EXPECT_FALSE(Manager()->IsAssetHandleValid(Uge::AssetHandle(0xDEAD)));
}

TEST_F(SceneHierarchyPanelTest, RendersAnAssignedTextureSlot)
{
	// The valid-asset branch only reads the registry, so a mock texture reaches it.
	Uge::Ref<UgeTests::MockTexture2D> texture = Uge::CreateRef<UgeTests::MockTexture2D>();
	const Uge::AssetHandle handle = Manager()->AddMemoryOnlyAsset(texture);

	Entity entity = m_scene->CreateEntity("Sprite");
	entity.AddComponent<Uge::SpriteRendererComponent>().Texture = handle;

	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });

	EXPECT_EQ(entity.GetComponent<Uge::SpriteRendererComponent>().Texture, handle);
}

TEST_F(SceneHierarchyPanelTest, RendersEntitiesWithAwkwardNames)
{
	// Tags with format characters, and duplicate tags.
	m_scene->CreateEntity("100% of %s");
	m_scene->CreateEntity("##hidden");
	m_scene->CreateEntity("");
	m_scene->CreateEntity("Duplicate");
	m_scene->CreateEntity("Duplicate");

	m_panel.SetContext(m_scene);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, RendersAfterTheSelectedEntityIsDestroyed)
{
	Entity entity = m_scene->CreateEntity("Doomed");
	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	m_scene->DestroyEntity(entity);

	// The selection is now a destroyed entity, which the panel must not read.
	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
}

TEST_F(SceneHierarchyPanelTest, DrawsAScriptFieldOfEveryType)
{
	using Uge::ScriptFieldType;

	Entity target = m_scene->CreateEntity("Target");

	std::vector<Uge::ScriptFieldInstance> fields;
	auto add = [&fields](const char* name, ScriptFieldType type)
	{
		Uge::ScriptFieldInstance& field = fields.emplace_back();
		field.Field.Name = name;
		field.Field.Type = type;
		return &field;
	};

	add("Float", ScriptFieldType::Float)->SetValue(2.5f);
	add("Double", ScriptFieldType::Double)->SetValue(0.5);
	add("Bool", ScriptFieldType::Bool)->SetValue(true);
	add("Byte", ScriptFieldType::Byte)->SetValue((int8_t)-128);
	add("UByte", ScriptFieldType::UByte)->SetValue((uint8_t)255);
	add("Short", ScriptFieldType::Short)->SetValue((int16_t)-3);
	add("UShort", ScriptFieldType::UShort)->SetValue((uint16_t)3);
	add("Int", ScriptFieldType::Int)->SetValue(-7);
	add("UInt", ScriptFieldType::UInt)->SetValue(7u);
	add("Long", ScriptFieldType::Long)->SetValue((int64_t)-9);
	add("ULong", ScriptFieldType::ULong)->SetValue((uint64_t)9);
	add("Vector2", ScriptFieldType::Vector2)->SetValue(glm::vec2(1.0f));
	add("Vector3", ScriptFieldType::Vector3)->SetValue(glm::vec3(1.0f));
	add("Vector4", ScriptFieldType::Vector4)->SetValue(glm::vec4(1.0f));
	add("Char", ScriptFieldType::Char)->SetValue((uint16_t)0x20AC);
	add("NoChar", ScriptFieldType::Char);
	add("String", ScriptFieldType::String)->SetString("100% of %s");
	add("NoEntity", ScriptFieldType::Entity);
	add("Entity", ScriptFieldType::Entity)->SetValue(target.GetUUID());
	add("MissingEntity", ScriptFieldType::Entity)->SetValue(Uge::UUID(12345));
	add("Unsupported", ScriptFieldType::None);

	// A field name is user text, so it can hold a printf directive.
	add("%n", ScriptFieldType::Int);

	DrawFrames(2, [&]()
	{
		ImGui::Begin("Fields");
		for (Uge::ScriptFieldInstance& field : fields)
		{
			EXPECT_FALSE(Uge::DrawScriptField(field.Field.Name, field, *m_scene)) << field.Field.Name;
		}
		ImGui::End();
	});

	// Drawing doesn't change a value.
	EXPECT_EQ(fields[14].GetValue<uint16_t>(), 0x20AC);
	EXPECT_EQ(fields[16].GetString(), "100% of %s");
	EXPECT_EQ((uint64_t)fields[18].GetValue<Uge::UUID>(), (uint64_t)target.GetUUID());
}
