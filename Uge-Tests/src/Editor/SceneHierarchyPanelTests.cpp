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

#include <imgui_internal.h>

#include <filesystem>
#include <string>
#include <vector>

using Uge::Entity;
using Uge::Project;
using Uge::Scene;
using Uge::SceneHierarchyPanel;
using UgeTests::TempProject;

namespace
{

	/** @brief An asset that says it is a mesh. Real ones need OpenGL. */
	class FakeMesh : public Uge::Asset
	{
	public:
		/** @brief The type. @return Uge::AssetType::Mesh. */
		Uge::AssetType GetType() const override { return Uge::AssetType::Mesh; }
	};

	/**
	 * @brief One asset slot for a mesh in a window of its own, and an active project.
	 */
	class AssetSlotTest : public UgeTests::HeadlessImGuiTest
	{
	protected:
		/**
		 * @brief Draws one frame with the slot, and with the asset being dragged, if there is one.
		 * @return What Uge::DrawAssetSlot returned.
		 */
		bool Draw()
		{
			bool changed = false;
			DrawFrame([&]()
			{
				if (m_dragged != 0 && ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceExtern))
				{
					ImGui::SetDragDropPayload("CONTENT_BROWSER_ITEM", &m_dragged, sizeof(Uge::AssetHandle));
					ImGui::EndDragDropSource();
				}

				ImGui::SetNextWindowSize(ImVec2(600.0f, 200.0f));
				ImGui::Begin("Slot");
				m_position = ImGui::GetCursorScreenPos();
				changed = Uge::DrawAssetSlot("Mesh", m_handle, Uge::AssetType::Mesh);

				ImGui::PushID("Mesh");
				m_clearButton = ImGui::GetID("X");
				ImGui::PopID();
				ImGui::End();
			});
			return changed;
		}

		/**
		 * @brief Drags an asset over the slot and drops it.
		 * @param asset The asset.
		 * @return What Uge::DrawAssetSlot returned in the frame of the drop.
		 */
		bool Drop(Uge::AssetHandle asset)
		{
			Draw();
			ImGui::GetIO().AddMousePosEvent(m_position.x + 2.0f, m_position.y + 2.0f);

			m_dragged = asset;
			EXPECT_FALSE(Draw());

			// The drop happens in the first frame the source isn't there.
			m_dragged = 0;
			return Draw();
		}

		/**
		 * @brief Presses the slot's clear button, if it has one.
		 * @return What Uge::DrawAssetSlot returned in that frame.
		 */
		bool PressClear()
		{
			Draw();
			ImGui::ActivateItemByID(m_clearButton);
			return Draw();
		}

		/** @brief A mesh asset in the project. @return Its handle. */
		static Uge::AssetHandle AddMesh()
		{
			return Project::GetActive()->GetEditorAssetManager()->AddMemoryOnlyAsset(Uge::CreateRef<FakeMesh>());
		}

		TempProject m_project;
		Uge::AssetHandle m_handle = 0;

	private:
		Uge::AssetHandle m_dragged = 0;
		ImVec2 m_position;
		ImGuiID m_clearButton = 0;
	};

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

		/**
		 * @brief The ID of a widget in the Properties window. Call it inside a frame.
		 * @tparam Fn Callable returning the ID, with the window's ID stack current.
		 * @param getID Pushes what is above the widget and calls `ImGui::GetID`.
		 * @return The ID.
		 */
		template<typename Fn>
		static ImGuiID PropertiesID(Fn&& getID)
		{
			ImGui::Begin("Properties");
			const ImGuiID id = getID();
			ImGui::End();
			return id;
		}

		/**
		 * @brief Draws the panel and gives a widget the keyboard focus, or presses a button.
		 * @tparam Fn As for PropertiesID().
		 * @param getID As for PropertiesID().
		 */
		template<typename Fn>
		void Activate(Fn&& getID)
		{
			DrawFrame([&]()
			{
				m_panel.OnImGuiRender();
				ImGui::ActivateItemByID(PropertiesID(getID));
			});

			// The activation is handled in the frame after the request.
			DrawFrame([this]() { m_panel.OnImGuiRender(); });
		}

		/**
		 * @brief Presses the clear button of an asset slot in a component's properties.
		 * @tparam Component The component.
		 * @param slot The slot's label.
		 */
		template<typename Component>
		void PressClear(const char* slot)
		{
			Activate([slot]()
			{
				ImGui::PushID((void*)typeid(Component).hash_code());
				ImGui::PushID(slot);
				const ImGuiID id = ImGui::GetID("X");
				ImGui::PopID();
				ImGui::PopID();
				return id;
			});
		}

		/**
		 * @brief Types into the text field that has the focus, replacing its text.
		 * @param text The text.
		 */
		void Type(const std::string& text)
		{
			ImGui::GetIO().AddInputCharactersUTF8(text.c_str());
			DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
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

TEST_F(SceneHierarchyPanelTest, ATagCanBeAnyLength)
{
	Entity entity = m_scene->CreateEntity(std::string(300, 'a'));
	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
	EXPECT_EQ(entity.GetName(), std::string(300, 'a'));

	Activate([]() { return ImGui::GetID("##Tag"); });
	Type(std::string(400, 'b'));
	EXPECT_EQ(entity.GetName(), std::string(400, 'b'));
}

TEST_F(SceneHierarchyPanelTest, AScriptClassNameCanBeAnyLength)
{
	// From the repo root, Init() finds no Mono runtime, so it only creates the class table.
	// Elsewhere it would start Mono, which can't start twice in one process.
	if (std::filesystem::exists("mono/lib"))
	{
		GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
	}
	Uge::ScriptEngine::Init();

	Entity entity = m_scene->CreateEntity("Scripted");
	entity.AddComponent<Uge::ScriptComponent>().ClassName = std::string(100, 'a');
	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	DrawFrames(2, [this]() { m_panel.OnImGuiRender(); });
	EXPECT_EQ(entity.GetComponent<Uge::ScriptComponent>().ClassName, std::string(100, 'a'));

	Activate([]()
	{
		ImGui::PushID((void*)typeid(Uge::ScriptComponent).hash_code());
		const ImGuiID id = ImGui::GetID("Class");
		ImGui::PopID();
		return id;
	});
	Type(std::string(120, 'b'));
	EXPECT_EQ(entity.GetComponent<Uge::ScriptComponent>().ClassName, std::string(120, 'b'));

	Uge::ScriptEngine::Shutdown();
}

TEST_F(SceneHierarchyPanelTest, ClearingAMeshColliderUnloadsItsModel)
{
	const Uge::AssetHandle model = Manager()->AddMemoryOnlyAsset(Uge::CreateRef<FakeMesh>());

	Entity entity = m_scene->CreateEntity("Collider");
	entity.AddComponent<Uge::MeshColliderComponent>().Mesh = model;
	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	PressClear<Uge::MeshColliderComponent>("Mesh Collider");

	EXPECT_EQ(entity.GetComponent<Uge::MeshColliderComponent>().Mesh, Uge::AssetHandle(0));
	EXPECT_FALSE(Manager()->IsAssetLoaded(model));
}

TEST_F(SceneHierarchyPanelTest, AModelStaysLoadedUntilNoSlotUsesIt)
{
	const Uge::AssetHandle model = Manager()->AddMemoryOnlyAsset(Uge::CreateRef<FakeMesh>());

	Entity entity = m_scene->CreateEntity("Both");
	entity.AddComponent<Uge::MeshComponent>().Mesh = model;
	entity.AddComponent<Uge::MeshColliderComponent>().Mesh = model;
	m_panel.SetContext(m_scene);
	m_panel.SetSelectedEntity(entity);

	PressClear<Uge::MeshColliderComponent>("Mesh Collider");
	EXPECT_EQ(entity.GetComponent<Uge::MeshColliderComponent>().Mesh, Uge::AssetHandle(0));
	EXPECT_EQ(entity.GetComponent<Uge::MeshComponent>().Mesh, model);
	EXPECT_TRUE(Manager()->IsAssetLoaded(model));

	PressClear<Uge::MeshComponent>("Mesh");
	EXPECT_EQ(entity.GetComponent<Uge::MeshComponent>().Mesh, Uge::AssetHandle(0));
	EXPECT_FALSE(Manager()->IsAssetLoaded(model));
}

TEST_F(AssetSlotTest, TakesADroppedAssetOfItsType)
{
	const Uge::AssetHandle first = AddMesh();
	const Uge::AssetHandle second = AddMesh();

	EXPECT_TRUE(Drop(first));
	EXPECT_EQ(m_handle, first);

	EXPECT_TRUE(Drop(second));
	EXPECT_EQ(m_handle, second);

	// The same asset again is no change.
	EXPECT_FALSE(Drop(second));
	EXPECT_EQ(m_handle, second);
}

TEST_F(AssetSlotTest, RefusesADroppedAssetOfAnotherType)
{
	const Uge::AssetHandle mesh = AddMesh();
	const Uge::AssetHandle texture = Project::GetActive()->GetEditorAssetManager()->AddMemoryOnlyAsset(
		Uge::CreateRef<UgeTests::MockTexture2D>());
	m_handle = mesh;

	EXPECT_FALSE(Drop(texture));
	EXPECT_EQ(m_handle, mesh);

	// A handle that names nothing.
	EXPECT_FALSE(Drop(Uge::AssetHandle(0xDEAD)));
	EXPECT_EQ(m_handle, mesh);
}

TEST_F(AssetSlotTest, TheClearButtonEmptiesIt)
{
	m_handle = AddMesh();
	EXPECT_TRUE(PressClear());
	EXPECT_EQ(m_handle, Uge::AssetHandle(0));

	// An empty slot has no clear button.
	EXPECT_FALSE(PressClear());
}

TEST_F(AssetSlotTest, AMissingAssetCanBeCleared)
{
	m_handle = Uge::AssetHandle(0xDEAD);
	EXPECT_TRUE(PressClear());
	EXPECT_EQ(m_handle, Uge::AssetHandle(0));
}
