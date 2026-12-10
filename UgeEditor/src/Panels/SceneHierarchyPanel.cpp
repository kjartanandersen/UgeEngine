#include <ugpch.h>
#include "SceneHierarchyPanel.h"

#include "Uge/Core/Utf8.h"
#include "Uge/Scripting/ScriptEngine.h"
#include "Uge/Utils/PlatformUtils.h"
#include "Uge/UI/UI.h"
#include "Uge/Asset/AssetManager.h"
#include "Uge/Project/Project.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <misc/cpp/imgui_stdlib.h>


#include <glm/gtc/type_ptr.hpp>

#include <filesystem>
#include <string>



namespace Uge
{
	constexpr float dragSpeed = 0.1f;

	// The X, Y and Z button font; null until the editor sets one.
	static ImFont* s_boldFont = nullptr;

	// The drag-and-drop payload of an entity dragged from the hierarchy: its UUID.
	static constexpr const char* s_entityPayload = "SCENE_ENTITY";

	// A drag box for a script field stored as T.
	template<typename T>
	static bool DragScriptNumber(const char* label, ScriptFieldInstance& value, ImGuiDataType dataType, float speed)
	{
		T number = value.GetValue<T>();
		if (!ImGui::DragScalar(label, dataType, &number, speed))
		{
			return false;
		}

		value.SetValue(number);
		return true;
	}

	bool DrawScriptField(const std::string& name, ScriptFieldInstance& value, Scene& scene)
	{
		const char* label = name.c_str();
		bool changed = false;

		// Keeps a field's widgets apart from the component's own, whatever the field is called.
		ImGui::PushID(label);

		switch (value.Field.Type)
		{
			case ScriptFieldType::None:
				break;

			case ScriptFieldType::Float:  changed = DragScriptNumber<float>(label, value, ImGuiDataType_Float, dragSpeed); break;
			case ScriptFieldType::Double: changed = DragScriptNumber<double>(label, value, ImGuiDataType_Double, dragSpeed); break;
			case ScriptFieldType::Byte:   changed = DragScriptNumber<int8_t>(label, value, ImGuiDataType_S8, 1.0f); break;
			case ScriptFieldType::UByte:  changed = DragScriptNumber<uint8_t>(label, value, ImGuiDataType_U8, 1.0f); break;
			case ScriptFieldType::Short:  changed = DragScriptNumber<int16_t>(label, value, ImGuiDataType_S16, 1.0f); break;
			case ScriptFieldType::UShort: changed = DragScriptNumber<uint16_t>(label, value, ImGuiDataType_U16, 1.0f); break;
			case ScriptFieldType::Int:    changed = DragScriptNumber<int32_t>(label, value, ImGuiDataType_S32, 1.0f); break;
			case ScriptFieldType::UInt:   changed = DragScriptNumber<uint32_t>(label, value, ImGuiDataType_U32, 1.0f); break;
			case ScriptFieldType::Long:   changed = DragScriptNumber<int64_t>(label, value, ImGuiDataType_S64, 1.0f); break;
			case ScriptFieldType::ULong:  changed = DragScriptNumber<uint64_t>(label, value, ImGuiDataType_U64, 1.0f); break;

			case ScriptFieldType::Vector2:
			{
				glm::vec2 vector = value.GetValue<glm::vec2>();
				if (ImGui::DragFloat2(label, glm::value_ptr(vector), dragSpeed))
				{
					value.SetValue(vector);
					changed = true;
				}
				break;
			}
			case ScriptFieldType::Vector3:
			{
				glm::vec3 vector = value.GetValue<glm::vec3>();
				if (ImGui::DragFloat3(label, glm::value_ptr(vector), dragSpeed))
				{
					value.SetValue(vector);
					changed = true;
				}
				break;
			}
			case ScriptFieldType::Vector4:
			{
				glm::vec4 vector = value.GetValue<glm::vec4>();
				if (ImGui::DragFloat4(label, glm::value_ptr(vector), dragSpeed))
				{
					value.SetValue(vector);
					changed = true;
				}
				break;
			}

			case ScriptFieldType::Bool:
			{
				bool checked = value.GetValue<bool>();
				if (ImGui::Checkbox(label, &checked))
				{
					value.SetValue(checked);
					changed = true;
				}
				break;
			}

			case ScriptFieldType::Char:
			{
				// Shown as UTF-8, with 0 as empty text. Clicking selects the character, so typing
				// replaces it; the last character typed is kept.
				const uint16_t character = value.GetValue<uint16_t>();
				std::string text = character != 0 ? Utf8::Encode(character) : std::string();
				if (ImGui::InputText(label, &text, ImGuiInputTextFlags_AutoSelectAll))
				{
					uint32_t typed = 0;
					for (size_t offset = 0; offset < text.size(); )
					{
						typed = Utf8::DecodeNext(text, offset);
					}

					// A C# char is one UTF-16 code unit, which can't hold a character above U+FFFF.
					if (typed <= 0xFFFF)
					{
						value.SetValue((uint16_t)typed);
						changed = true;
					}
				}
				break;
			}

			case ScriptFieldType::String:
			{
				std::string text = value.GetString();
				if (ImGui::InputText(label, &text))
				{
					value.SetString(std::move(text));
					changed = true;
				}
				break;
			}

			case ScriptFieldType::Entity:
			{
				const UUID entityID = value.GetValue<UUID>();
				std::string target = "None";
				if ((uint64_t)entityID != 0)
				{
					Entity entity = scene.GetEntityByUUID(entityID);
					target = entity ? entity.GetName() : fmt::format("Missing ({})", (uint64_t)entityID);
				}

				// Room for the clear button, so the label lines up with the other fields.
				const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
				float slotWidth = ImGui::CalcItemWidth();
				if ((uint64_t)entityID != 0)
				{
					slotWidth -= ImGui::GetFrameHeight() + spacing;
				}

				// "###" fixes the ID, so an entity name can't change it.
				ImGui::Button((target + "###Slot").c_str(), ImVec2(slotWidth, 0.0f));
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Drag an entity here from the hierarchy");
				}
				if (ImGui::BeginDragDropTarget())
				{
					const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(s_entityPayload);
					if (payload && payload->DataSize == sizeof(UUID))
					{
						value.SetValue(*(const UUID*)payload->Data);
						changed = true;
					}
					ImGui::EndDragDropTarget();
				}

				if ((uint64_t)entityID != 0)
				{
					ImGui::SameLine(0.0f, spacing);
					if (ImGui::Button("X", ImVec2(ImGui::GetFrameHeight(), 0.0f)))
					{
						value.SetValue(UUID(0));
						changed = true;
					}
				}

				ImGui::SameLine(0.0f, spacing);
				ImGui::TextUnformatted(label);
				break;
			}
		}

		ImGui::PopID();
		return changed;
	}

	// Three drag boxes with X, Y and Z buttons that set resetValue. With minValue below
	// maxValue, dragged and typed values stay between them.
	static bool DrawVec3Control(const std::string& label, glm::vec3& values,
		float resetValue = 0.0f, float minValue = 0.0f, float maxValue = 0.0f, float columnWidth = 100.0f)
	{

		ImFont* boldFont = s_boldFont; // null keeps the current font
		const ImGuiSliderFlags clampFlags = minValue < maxValue ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;


		bool hasChanged = false;
		ImGui::PushID(label.c_str());
		ImGui::Columns(2);
		ImGui::SetColumnWidth(0, columnWidth);
		ImGui::Text("%s", label.c_str());
		ImGui::NextColumn();


		ImGui::PushMultiItemsWidths(3, ImGui::CalcItemWidth());
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2{ 0, 0 });


		float lineHeight = GImGui->Font->LegacySize + GImGui->Style.FramePadding.y * 2.0f;
		ImVec2 buttonSize = { lineHeight + 3.0f, lineHeight };

		// X
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.8f, 0.1f, 0.15f, 1.0f });
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.9f, 0.2f, 0.2f, 1.0f });
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 0.8f, 0.1f, 0.15f, 1.0f });
		ImGui::PushFont(boldFont);
		if (ImGui::Button("X", buttonSize))
		{
			values.x = resetValue;
		}
		ImGui::PopFont();

		ImGui::SameLine();
		if (ImGui::DragFloat("##X", &values.x, dragSpeed, minValue, maxValue, "%.2f", clampFlags))
		{
			hasChanged = true;
		}
		ImGui::PopItemWidth();
		ImGui::SameLine();
		ImGui::PopStyleColor(3);


		// Y
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.2f, 0.7f, 0.3f, 1.0f });
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.3f, 0.8f, 0.3f, 1.0f });
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 0.2f, 0.7f, 0.2f, 1.0f });
		ImGui::PushFont(boldFont);
		if (ImGui::Button("Y", buttonSize))
		{
			values.y = resetValue;
		}
		ImGui::PopFont();

		ImGui::SameLine();
		if (ImGui::DragFloat("##Y", &values.y, dragSpeed, minValue, maxValue, "%.2f", clampFlags))
		{
			hasChanged = true;
		}
		ImGui::PopItemWidth();
		ImGui::SameLine();
		ImGui::PopStyleColor(3);


		// Z
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4{ 0.1f, 0.25f, 0.8f, 1.0f });
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4{ 0.2f, 0.35f, 0.9f, 1.0f });
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4{ 0.1f, 0.25f, 0.8f, 1.0f });
		ImGui::PushFont(boldFont);
		if (ImGui::Button("Z", buttonSize))
		{
			values.z = resetValue;
		}
		ImGui::PopFont();

		ImGui::SameLine();
		if (ImGui::DragFloat("##Z", &values.z, dragSpeed, minValue, maxValue, "%.2f", clampFlags))
		{
			hasChanged = true;
		}
		ImGui::PopItemWidth();
		ImGui::PopStyleVar();
		ImGui::PopStyleColor(3);

		ImGui::Columns(1);

		ImGui::PopID();
		return hasChanged;

	}

	// A collider's friction, restitution and density, under a collapsing header. Dragged and
	// typed values stay within what Jolt accepts.
	static void DrawPhysicsMaterial(PhysicsMaterial& material)
	{
		if (ImGui::CollapsingHeader("Physics Material"))
		{
			ImGui::DragFloat("Friction", &material.Friction, 0.01f, 0.0f, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::DragFloat("Restitution", &material.Restitution, 0.01f, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			ImGui::DragFloat("Density", &material.Density, 10.0f, MinColliderDensity, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp);
		}
	}

	template<typename T, typename UIFunction>
	static void DrawComponent(const std::string& name, Entity entity, bool canBeDeleted, UIFunction uiFunction)
	{

		const ImGuiTreeNodeFlags treeNodeFlags = ImGuiTreeNodeFlags_DefaultOpen 
			| ImGuiTreeNodeFlags_Framed 
			| ImGuiTreeNodeFlags_SpanAvailWidth 
			| ImGuiTreeNodeFlags_FramePadding 
			| ImGuiTreeNodeFlags_AllowOverlap;

		if (entity.HasComponent<T>())	
		{
			auto& component = entity.GetComponent<T>();

			ImVec2 contentRegAvail = ImGui::GetContentRegionAvail();

			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2{ 4, 4 });
			float lineHeight = GImGui->Font->LegacySize + GImGui->Style.FramePadding.y * 2.0f;
			ImGui::Separator();
			bool open = ImGui::TreeNodeEx((void*)typeid(T).hash_code(), treeNodeFlags, "%s", name.c_str());
			ImGui::PopStyleVar();
			ImGui::SameLine(contentRegAvail.x - lineHeight * 0.5f);
			if (ImGui::Button("+", ImVec2{ lineHeight, lineHeight }))
			{
				ImGui::OpenPopup("ComponentSettings");
			}

			bool removeComponent = false;

			if (canBeDeleted)
			{

				if (ImGui::BeginPopup("ComponentSettings"))
				{

					if (ImGui::MenuItem("Remove Component"))
					{
						removeComponent = true;
					}
					ImGui::EndPopup();
				}


			}

			if (open)
			{

				uiFunction(component);
				ImGui::TreePop();

			}

			if (canBeDeleted)
			{
				if (removeComponent)
				{
					if constexpr (std::is_same_v<T, MeshComponent>)
					{
						// Copy the handle out first: `component` dangles once the
						// component is gone.
						AssetHandle mesh = component.Mesh;
						entity.RemoveComponent<T>();
						entity.GetScene()->ReleaseMeshIfUnused(mesh);
					}
					else if constexpr (std::is_same_v<T, MeshColliderComponent>)
					{
						// Copy the handle out first: `component` dangles once the
						// component is gone.
						AssetHandle mesh = component.Mesh;
						entity.RemoveComponent<T>();
						entity.GetScene()->ReleaseMeshIfUnused(mesh);
					}
					else
					{
						entity.RemoveComponent<T>();
					}
				}

			}
		}


	}

	SceneHierarchyPanel::SceneHierarchyPanel(const Ref<Scene>& context)
	{
		SetContext(context);
	}

	void SceneHierarchyPanel::SetContext(const Ref<Scene>& context)
	{
		m_context = context;

		m_selectionContext = {};
	}

	void SceneHierarchyPanel::OnImGuiRender()
	{

		ImGui::Begin("Scene Hierarchy");
		{

			if (m_context)
			{

				for (auto entityID : m_context->m_registry.view<entt::entity>())
				{
					Entity entity{ entityID, m_context.get() };
					DrawEntityNode(entity);

				}

				if (ImGui::IsMouseDown(0) && ImGui::IsWindowHovered())
				{
					m_selectionContext = {};
				}


				if (ImGui::BeginPopupContextWindow(0, 
						ImGuiPopupFlags_NoOpenOverItems |
						ImGuiPopupFlags_MouseButtonRight |
						ImGuiPopupFlags_NoOpenOverExistingPopup))
				{

					if (ImGui::MenuItem("Create Empty Entity"))
					{
						m_context->CreateEntity("Empty Entity");
					}
					ImGui::EndPopup();

				}


			}


		}
		ImGui::End();

		ImGui::Begin("Properties");
		{

			if (m_selectionContext)
			{

				DrawComponents(m_selectionContext);

			}

		}
		ImGui::End();

	}

	void SceneHierarchyPanel::SetSelectedEntity(Entity entity)
	{

		m_selectionContext = entity;


	}

	void SceneHierarchyPanel::SetBoldFont(ImFont* font)
	{
	
		s_boldFont = font;
	
	}

	void SceneHierarchyPanel::DrawEntityNode(Entity entity)
	{

		auto& tag = entity.GetComponent<TagComponent>().Tag;
		

		ImGuiTreeNodeFlags flags = ((m_selectionContext == entity) ? ImGuiTreeNodeFlags_Selected : 0) | ImGuiTreeNodeFlags_OpenOnArrow;
		flags |= ImGuiTreeNodeFlags_SpanAvailWidth;

		// The tag is user text, so it goes through "%s" rather than as the format.
		bool opened = ImGui::TreeNodeEx((void*)(uint64_t)(uint32_t)entity, flags, "%s", tag.c_str());

		if (ImGui::IsItemClicked())
		{

			m_selectionContext = entity;

		}

		// Dropped on an Entity field of a script.
		if (ImGui::BeginDragDropSource())
		{
			const UUID entityID = entity.GetUUID();
			ImGui::SetDragDropPayload(s_entityPayload, &entityID, sizeof(UUID));
			ImGui::TextUnformatted(tag.c_str());
			ImGui::EndDragDropSource();
		}

		bool entityDeleted = false;
		if (ImGui::BeginPopupContextItem())
		{

			if (ImGui::MenuItem("Delete Entity"))
			{
				entityDeleted = true;
			}
			ImGui::EndPopup();

		}

		if (opened)
		{
			
			ImGui::TreePop();
		}

		if (entityDeleted)
		{
			m_context->DestroyEntity(entity);
			if (m_selectionContext == entity)
			{
				m_selectionContext = {};
			}
		}

	}

	void SceneHierarchyPanel::DrawComponents(Entity entity)
	{

#pragma region TagComponent

		if (entity.HasComponent<TagComponent>())
		{

			auto& tag = entity.GetComponent<TagComponent>().Tag;



			char buffer[256];
			memset(buffer ,0, sizeof(buffer));
			strcpy_s(buffer, sizeof(buffer), tag.c_str());

			if (ImGui::InputText("##Tag", buffer, sizeof(buffer))) 
			{
				
				tag = std::string(buffer);

			}

		}


#pragma endregion

#pragma region Add Component

		ImGui::SameLine();
		ImGui::PushItemWidth(-1);
		if (ImGui::Button("Add Component"))
		{
			ImGui::OpenPopup("AddComponent");
		}
		if (ImGui::BeginPopup("AddComponent"))
		{

			DisplayAddComponentEntry<CameraComponent>("Camera");
			DisplayAddComponentEntry<ScriptComponent>("Script");
			DisplayAddComponentEntry<SpriteRendererComponent>("Sprite Renderer");
			DisplayAddComponentEntry<MeshComponent>("Mesh");
			DisplayAddComponentEntry<TextComponent>("Text Component");
			DisplayAddComponentEntry<SkyLightComponent>("Sky Light");
			DisplayAddComponentEntry<DirectionalLightComponent>("Directional Light");
			DisplayAddComponentEntry<RigidbodyComponent>("Rigidbody");
			DisplayAddComponentEntry<BoxColliderComponent>("Box Collider");
			DisplayAddComponentEntry<SphereColliderComponent>("Sphere Collider");
			DisplayAddComponentEntry<CapsuleColliderComponent>("Capsule Collider");
			DisplayAddComponentEntry<MeshColliderComponent>("Mesh Collider");


			ImGui::EndPopup();
		}
		ImGui::PopItemWidth();

		const ImGuiTreeNodeFlags treeNodeFlags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap;


#pragma endregion

#pragma region TransformComponent

		DrawComponent<TransformComponent>("Transform", entity, false, [](auto& component)
			{
				

				if (DrawVec3Control("Translation", component.Translation))
				{

				}

				glm::vec3 rotation = glm::degrees(component.Rotation);
				if (DrawVec3Control("Rotation", rotation))
				{
					component.Rotation = glm::radians(rotation);
				}
				if (DrawVec3Control("Scale", component.Scale, 1.0f))
				{

				}

			});


#pragma endregion

#pragma region CameraComponent

		DrawComponent<CameraComponent>("Camera Component", entity, true, [](auto& component)
			{

				auto& camera = component.Cam;


				ImGui::Checkbox("Primary", &component.Primary);

				const char* projectionTypeStrings[] = { "Perspective", "Orthographic" };
				const char* currentProjectionTypeString = projectionTypeStrings[(int)camera.GetProjectionType()];
				if (ImGui::BeginCombo("Projection", currentProjectionTypeString))
				{

					for (int i = 0; i < 2; i++)
					{

						bool isSelected = currentProjectionTypeString == projectionTypeStrings[i];

						if (ImGui::Selectable(projectionTypeStrings[i], isSelected))
						{
							currentProjectionTypeString = projectionTypeStrings[i];
							camera.SetProjectionType((SceneCamera::ProjectionType)i);
						}

						if (isSelected)
						{
							ImGui::SetItemDefaultFocus();
						}

					}
					ImGui::EndCombo();
				}

				if (camera.GetProjectionType() == SceneCamera::ProjectionType::Perspective)
				{

					float perspFovy = camera.GetPerspVerticalFOV();
					float perspNear = camera.GetPerspNearClip();
					float perspFar = camera.GetPerspFarClip();



					if (ImGui::DragFloat("Vertical FOV", &perspFovy))
					{
						camera.SetPerspVerticalFOV(perspFovy);
					}
					if (ImGui::DragFloat("Near Clip", &perspNear))
					{
						camera.SetPerspNearClip(perspNear);
					}
					if (ImGui::DragFloat("Far Clip", &perspFar))
					{
						camera.SetPerspFarClip(perspFar);
					}


				}

				if (camera.GetProjectionType() == SceneCamera::ProjectionType::Orthographic)
				{
					float orthoSize = camera.GetOrthoSize();
					float orthoNear = camera.GetOrthoNearClip();
					float orthoFar = camera.GetOrthoFarClip();



					if (ImGui::DragFloat("Size", &orthoSize))
					{
						camera.SetOrthoSize(orthoSize);
					}
					if (ImGui::DragFloat("Near Clip", &orthoNear))
					{
						camera.SetOrthoNearClip(orthoNear);
					}
					if (ImGui::DragFloat("Far Clip", &orthoFar))
					{
						camera.SetOrthoFarClip(orthoFar);
					}

					ImGui::Checkbox("Fixed Aspect Ratio", &component.FixedAspectRatio);



				}

			});

#pragma endregion

#pragma region ScriptComponent

		DrawComponent<ScriptComponent>("Script", entity, true, [entity, scene = m_context](auto& component) mutable
			{

				bool scriptClassExists = ScriptEngine::EntityClassExists(component.ClassName);

				static char buffer[64];
				strcpy_s(buffer, sizeof(buffer), component.ClassName.c_str());

				UI::ScopedStyleColor textColor(ImGuiCol_Text, ImVec4(0.9f, 0.2f, 0.3f, 1.0f), !scriptClassExists);


				if (ImGui::InputText("Class", buffer, sizeof(buffer)))
				{
					component.ClassName = buffer;
				
					return;

				}


				// Fields

				bool isSceneRunning = scene->IsRunning();
				if (isSceneRunning)
				{
					Ref<ScriptInstance> scriptInstance = ScriptEngine::GetEntityScriptInstance(entity.GetUUID());
					if (scriptInstance)
					{
						// Read from the script object every frame, and written back when changed.
						for (const auto& [name, field] : scriptInstance->GetScriptClass()->GetFields())
						{
							ScriptFieldInstance value;
							if (scriptInstance->GetFieldValue(name, value) && DrawScriptField(name, value, *scene))
							{
								scriptInstance->SetFieldValue(name, value);
							}
						}
					}
					else
					{
						// No instance: the class is missing, or the component was added during Play.
						ImGui::TextDisabled(scriptClassExists ? "Not running: added during Play; starts on the next Play"
							: "Not running: class not found");
					}


				}
				else
				{

					if (scriptClassExists)
					{
						Ref<ScriptClass> entityClass = ScriptEngine::GetEntityClass(component.ClassName);
						const auto& fields = entityClass->GetFields();

						ScriptFieldMap& entityFields = *ScriptEngine::GetScriptFieldMap(entity.GetUUID()); // Not null: a class exists, so the engine is initialized.

						for (const auto& [name, field] : fields)
						{
							if (field.Type == ScriptFieldType::None)
							{
								continue;
							}

							// The stored value, edited in place.
							auto it = entityFields.find(name);
							if (it != entityFields.end() && it->second.Field.Type == field.Type)
							{
								DrawScriptField(name, it->second, *scene);
								continue;
							}

							// No stored value, or one of another type after a reload: shows zero, and
							// what the user enters is stored.
							ScriptFieldInstance value;
							value.Field = field;
							if (DrawScriptField(name, value, *scene))
							{
								entityFields[name] = std::move(value);
							}
						}
					}

				}

			});

#pragma endregion

#pragma region SpriteRendererComponent

			DrawComponent<SpriteRendererComponent>("Sprite Renderer", entity, true, [](auto& component)
				{
					// Color
					if (ImGui::ColorEdit4("Color", glm::value_ptr(component.Color)))
					{

					}

					// Texture
					
					std::string label = "None";
					bool isTextureValid = false;
					if (component.Texture != 0)
					{
						if (AssetManager::IsAssetHandleValid(component.Texture) && AssetManager::GetAssetType(component.Texture) == AssetType::Texture2D)
						{
							const auto& metadata = Project::GetActive()->GetEditorAssetManager()->GetMetadata(component.Texture);
							label = metadata.FilePath.filename().string();
							isTextureValid = true;
						}
						else
						{
							label = fmt::format("Missing ({})", (uint64_t)component.Texture);
						}
					}

					ImVec2 BtnLabelSize = ImGui::CalcTextSize(label.c_str());
					BtnLabelSize.x += 20.0f;
					float btnLabelWidth = glm::max<float>(100.0f, BtnLabelSize.x);


					ImGui::Button(label.c_str(), BtnLabelSize);
					if (ImGui::BeginDragDropTarget())
					{
						if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
						{

							AssetHandle handle = *(AssetHandle*)payload->Data;

							// TODO: validate
							if (AssetManager::GetAssetType(handle) == AssetType::Texture2D)
							{
								component.Texture = handle;

							}
							else
							{
								UG_CORE_WARN("Wrong Asset Type!");
							}

							
						}
						ImGui::EndDragDropTarget();

					}
					if (isTextureValid)
					{

						ImGui::SameLine();

						ImVec2 xLabelSize = ImGui::CalcTextSize("X");
						float buttonSize = xLabelSize.y + ImGui::GetStyle().FramePadding.y * 2.0f;
						if (ImGui::Button("X", ImVec2(buttonSize, buttonSize)))
						{
							component.Texture = 0;
						}
					}


					ImGui::SameLine();
					ImGui::Text("Texture");

					ImGui::DragFloat("Tiling Factor", &component.TilingFactor, 0.1f, 0.0f, 100.0f);
				});

#pragma endregion

#pragma region MeshComponent

			DrawComponent<MeshComponent>("Mesh", entity, true, [scene = m_context](auto& component)
				{
					std::string label = "None";
					bool isMeshValid = false;
					if (component.Mesh != 0)
					{
						if (AssetManager::IsAssetHandleValid(component.Mesh) && AssetManager::GetAssetType(component.Mesh) == AssetType::Mesh)
						{
							const auto& metadata = Project::GetActive()->GetEditorAssetManager()->GetMetadata(component.Mesh);
							label = metadata.FilePath.filename().string();
							isMeshValid = true;
						}
						else
						{
							label = fmt::format("Missing ({})", (uint64_t)component.Mesh);
						}
					}

					ImVec2 BtnLabelSize = ImGui::CalcTextSize(label.c_str());
					BtnLabelSize.x += 20.0f;

					ImGui::Button(label.c_str(), BtnLabelSize);
					if (ImGui::BeginDragDropTarget())
					{
						if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
						{
							AssetHandle handle = *(AssetHandle*)payload->Data;

							if (AssetManager::GetAssetType(handle) == AssetType::Mesh)
							{
								// The previous model is released if nothing else uses it.
								AssetHandle previous = component.Mesh;
								component.Mesh = handle;
								if (previous != handle)
								{
									scene->ReleaseMeshIfUnused(previous);
								}
							}
							else
							{
								UG_CORE_WARN("Wrong Asset Type!");
							}
						}
						ImGui::EndDragDropTarget();
					}

					if (isMeshValid)
					{
						ImGui::SameLine();

						ImVec2 xLabelSize = ImGui::CalcTextSize("X");
						float buttonSize = xLabelSize.y + ImGui::GetStyle().FramePadding.y * 2.0f;
						if (ImGui::Button("X", ImVec2(buttonSize, buttonSize)))
						{
							AssetHandle mesh = component.Mesh;
							component.Mesh = 0;
							scene->ReleaseMeshIfUnused(mesh);
						}
					}

					ImGui::SameLine();
					ImGui::Text("Mesh");

					ImGui::Text("Status: %s", isMeshValid ? "Loaded" : "No model");
				});

#pragma endregion

#pragma region SkyLightComponent

			DrawComponent<SkyLightComponent>("Sky Light", entity, true, [](auto& component)
				{
					std::string label = "None";
					bool isEnvironmentValid = false;
					if (component.Environment != 0)
					{
						if (AssetManager::IsAssetHandleValid(component.Environment)
							&& AssetManager::GetAssetType(component.Environment) == AssetType::Environment)
						{
							const auto& metadata =
								Project::GetActive()->GetEditorAssetManager()->GetMetadata(component.Environment);
							label = metadata.FilePath.filename().string();
							isEnvironmentValid = true;
						}
						else
						{
							label = fmt::format("Missing ({})", (uint64_t)component.Environment);
						}
					}

					ImVec2 btnLabelSize = ImGui::CalcTextSize(label.c_str());
					btnLabelSize.x += 20.0f;

					ImGui::Button(label.c_str(), btnLabelSize);
					if (ImGui::BeginDragDropTarget())
					{
						if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
						{
							AssetHandle handle = *(AssetHandle*)payload->Data;

							if (AssetManager::GetAssetType(handle) == AssetType::Environment)
							{
								component.Environment = handle;
							}
							else
							{
								UG_CORE_WARN("Wrong Asset Type!");
							}
						}
						ImGui::EndDragDropTarget();
					}

					if (isEnvironmentValid)
					{
						ImGui::SameLine();

						ImVec2 xLabelSize = ImGui::CalcTextSize("X");
						float buttonSize = xLabelSize.y + ImGui::GetStyle().FramePadding.y * 2.0f;
						if (ImGui::Button("X", ImVec2(buttonSize, buttonSize)))
						{
							component.Environment = 0;
						}
					}

					ImGui::SameLine();
					ImGui::Text("Environment");

					ImGui::DragFloat("Intensity", &component.Intensity, 0.05f, 0.0f, 20.0f);

					ImGui::Text("Status: %s", isEnvironmentValid ? "Loaded" : "No environment");
				});

#pragma endregion

#pragma region DirectionalLightComponent

			DrawComponent<DirectionalLightComponent>("Directional Light", entity, true, [](auto& component)
				{
					ImGui::ColorEdit3("Color", glm::value_ptr(component.Color));

					// Up to 100: sunlight is well above 1, as the diffuse term divides by pi.
					ImGui::DragFloat("Intensity", &component.Intensity, 0.05f, 0.0f, 100.0f);

					ImGui::TextWrapped(
						"Shines along the entity's local -Z; rotate the entity to aim it. "
						"Position is ignored.");
				});

#pragma endregion

#pragma region TextComponent

			DrawComponent<TextComponent>("Text Renderer", entity, true, [](auto& component)
				{
					ImGui::InputTextMultiline("Text String", &component.TextString);
					ImGui::DragFloat("Kerning", &component.Kerning, 0.025f, 0.0f, 100.0f);
					ImGui::DragFloat("Line Spacing", &component.LineSpacing, 0.025f, 0.0f, 100.0f);
					ImGui::ColorEdit4("Color", glm::value_ptr(component.Color));



				});

#pragma endregion

#pragma region RigidBodyComponent

			DrawComponent<RigidbodyComponent>("Rigidbody", entity, true, [](auto& component)
			{
				const char* bodyTypeStrings[] = { "Static", "Kinematic", "Dynamic" };
				const char* current = bodyTypeStrings[(int)component.Type];

				if (ImGui::BeginCombo("Body Type", current))
				{
					for (int i = 0; i < 3; i++)
					{
						bool selected = current == bodyTypeStrings[i];
						if (ImGui::Selectable(bodyTypeStrings[i], selected))
							component.Type = (BodyType)i;
						if (selected)
							ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}

				const char* layerStrings[] = { "Static", "Moving" };
				const char* currentLayer = layerStrings[(int)component.Layer];

				if (ImGui::BeginCombo("Layer", currentLayer))
				{
					for (int i = 0; i < (int)PhysicsLayer::Count; i++)
					{
						bool selected = currentLayer == layerStrings[i];
						if (ImGui::Selectable(layerStrings[i], selected))
							component.Layer = (PhysicsLayer)i;
						if (selected)
							ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}

				ImGui::DragFloat("Mass", &component.Mass, 0.1f, 0.0f, 10000.0f);
				ImGui::DragFloat("Linear Damping", &component.LinearDamping, 0.01f, 0.0f, 1.0f);
				ImGui::DragFloat("Angular Damping", &component.AngularDamping, 0.01f, 0.0f, 1.0f);
				ImGui::DragFloat("Gravity Factor", &component.GravityFactor, 0.05f, -2.0f, 2.0f);
				ImGui::Checkbox("Fixed Rotation", &component.FixedRotation);
			});
#pragma endregion

#pragma region BoxColliderComponent

			DrawComponent<BoxColliderComponent>("Box Collider", entity, true, [](auto& component)
			{

				if (DrawVec3Control("Offset", component.Offset))
				{

				}

				DrawVec3Control("HalfExtents", component.HalfExtents,
					BoxColliderComponent().HalfExtents.x, MinColliderSize, FLT_MAX);

				DrawPhysicsMaterial(component.Material);

				ImGui::Checkbox("Is Trigger", &component.IsTrigger);


			});
#pragma endregion

#pragma region SphereColliderComponent

			DrawComponent<SphereColliderComponent>("Sphere Collider", entity, true, [](auto& component)
			{

				if (DrawVec3Control("Offset", component.Offset))
				{

				}

				ImGui::DragFloat("Radius", &component.Radius, dragSpeed, MinColliderSize, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp);

				DrawPhysicsMaterial(component.Material);

				ImGui::Checkbox("Is Trigger", &component.IsTrigger);

			});

#pragma endregion

#pragma region CapsuleColliderComponent

			DrawComponent<CapsuleColliderComponent>("Capsule Collider", entity, true, [](auto& component)
			{

				if (DrawVec3Control("Offset", component.Offset))
				{

				}

				ImGui::DragFloat("Radius", &component.Radius, dragSpeed, MinColliderSize, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp);
				// 0 makes a sphere.
				ImGui::DragFloat("Half Height", &component.HalfHeight, dragSpeed, 0.0f, FLT_MAX, "%.3f", ImGuiSliderFlags_AlwaysClamp);

				DrawPhysicsMaterial(component.Material);

				ImGui::Checkbox("Is Trigger", &component.IsTrigger);

			});

#pragma endregion

#pragma region MeshColliderComponent

			DrawComponent<MeshColliderComponent>("Mesh Collider", entity, true, [](auto& component)
			{

				std::string label = "None";
				bool isMeshValid = false;
				if (component.Mesh != 0)
				{
					if (AssetManager::IsAssetHandleValid(component.Mesh)
						&& AssetManager::GetAssetType(component.Mesh) == AssetType::Mesh)
					{
						const auto& metadata =
							Project::GetActive()->GetEditorAssetManager()->GetMetadata(component.Mesh);
						label = metadata.FilePath.filename().string();
						isMeshValid = true;
					}
					else
					{
						
						label = fmt::format("Missing ({})", (uint64_t)component.Mesh);
					}
				}

				ImVec2 btnLabelSize = ImGui::CalcTextSize(label.c_str());
				btnLabelSize.x += 20.0f;

				ImGui::Button(label.c_str(), btnLabelSize);
				if (ImGui::BeginDragDropTarget())
				{
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
					{
						AssetHandle handle = *(AssetHandle*)payload->Data;

						if (AssetManager::GetAssetType(handle) == AssetType::Mesh)
						{
							component.Mesh = handle;
						}
						else
						{
							UG_CORE_WARN("Wrong Asset Type!");
						}
					}
					ImGui::EndDragDropTarget();
				}

				if (isMeshValid)
				{
					ImGui::SameLine();

					ImVec2 xLabelSize = ImGui::CalcTextSize("X");
					float buttonSize = xLabelSize.y + ImGui::GetStyle().FramePadding.y * 2.0f;
					if (ImGui::Button("X", ImVec2(buttonSize, buttonSize)))
					{
						component.Mesh = 0;
					}
				}

				ImGui::SameLine();
				ImGui::Text("Mesh Collider");

				DrawVec3Control("Offset", component.Offset);

				ImGui::Checkbox("Is Convex", &component.Convex);


				DrawPhysicsMaterial(component.Material);

				ImGui::Checkbox("Is Trigger", &component.IsTrigger);

				

			});

#pragma endregion

	}

	template<typename T>
	void SceneHierarchyPanel::DisplayAddComponentEntry(const std::string& entryName) {
		if (!m_selectionContext.HasComponent<T>())
		{
			if (ImGui::MenuItem(entryName.c_str()))
			{
				m_selectionContext.AddComponent<T>();
				ImGui::CloseCurrentPopup();
			}
		}
	}

}
