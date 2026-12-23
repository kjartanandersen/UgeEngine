#include "EditorLayer.h"

#include "Uge/Scripting/ScriptEngine.h"
#include "Uge/Renderer/Font.h"
#include "Uge/Asset/TextureImporter.h"
#include "Uge/Asset/SceneImporter.h"
#include "Uge/Asset/AssetManager.h"
#include "Uge/Renderer/PostProcess.h"
#include "Uge/Renderer/Bloom.h"
#include "Uge/Renderer/ColorSpace.h"
#include "Uge/Physics/PhysicsDebugRenderer.h"
#include "Uge/Physics/ColliderWireframe.h"
#include "EditorIcons.h"

#include "imgui.h"
#include <cstdint>
#include <glm/gtc/type_ptr.hpp>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>

#include <ImGuizmo.h>


namespace Uge
{


	/** @brief Draws Uge::PhysicsDebugRenderer lines with Uge::Renderer2D. */
	class Renderer2DLineSink : public PhysicsDebugRenderer
	{
	public:
		/**
		 * @brief Draws a line with entity ID `-1`.
		 * @param from Start, in world space.
		 * @param to End, in world space.
		 * @param color RGBA colour.
		 */
		void DrawLine(const glm::vec3& from, const glm::vec3& to, const glm::vec4& color) override
		{
			Renderer2D::DrawLine(from, to, color, -1);
		}
	};

	// The file's path relative to the asset directory, or an empty path if it isn't a .uge
	// file inside the asset directory.
	static std::filesystem::path SceneAssetPath(const std::filesystem::path& filepath)
	{
		const std::filesystem::path relative = Project::GetRelativePath(filepath);
		if (relative.empty() || *relative.begin() == ".." || AssetTypeFromExtension(relative) != AssetType::Scene)
		{
			return {};
		}
		return relative;
	}

	// Warns about each asset reference in the scene that is missing or of the wrong type.
	static void WarnAboutUnresolvedAssets(const Ref<Scene>& scene, const std::filesystem::path& scenePath)
	{
		auto check = [&](entt::entity handle, AssetHandle asset, AssetType expected, const char* what)
			{
				if (asset == 0)
				{
					return;
				}

				Entity entity{ handle, scene.get() };
				if (!AssetManager::IsAssetHandleValid(asset))
				{
					UG_WARN("{0}: entity '{1}' has a {2} referencing missing asset {3}",
						scenePath.generic_string(), entity.GetName(), what, (uint64_t)asset);
					return;
				}

				const AssetType type = AssetManager::GetAssetType(asset);
				if (type != expected)
				{
					UG_WARN("{0}: entity '{1}' has a {2} referencing asset {3} of type {4}, where {5} is expected",
						scenePath.generic_string(), entity.GetName(), what, (uint64_t)asset,
						AssetTypeToString(type), AssetTypeToString(expected));
				}
			};

		for (auto [e, mesh] : scene->GetAllEntitiesWith<MeshComponent>().each())
			check(e, mesh.Mesh, AssetType::Mesh, "MeshComponent");
		for (auto [e, collider] : scene->GetAllEntitiesWith<MeshColliderComponent>().each())
			check(e, collider.Mesh, AssetType::Mesh, "MeshColliderComponent");
		for (auto [e, sprite] : scene->GetAllEntitiesWith<SpriteRendererComponent>().each())
			check(e, sprite.Texture, AssetType::Texture2D, "SpriteRendererComponent texture");
		for (auto [e, sky] : scene->GetAllEntitiesWith<SkyLightComponent>().each())
			check(e, sky.Environment, AssetType::Environment, "SkyLightComponent environment");
	}

	EditorLayer::EditorLayer()
		: Layer("Sandbox2D")
	{
	}

	void EditorLayer::OnUpdate(Timestep ts)
	{

		UG_PROFILE_FUNCTION();

		// Once per frame, before anything draws.
		RenderStats::Reset();

		// Counts down an in-progress trace capture and closes the session when it ends.
		m_debugPanel.OnUpdate();

		m_activeScene->OnViewportResize((uint32_t)m_viewportSize.x, (uint32_t)m_viewportSize.y);
		if (m_shouldResize)
		{
			m_frameBuffer->Resize((uint32_t)m_viewportSize.x, (uint32_t)m_viewportSize.y);
			m_displayFrameBuffer->Resize((uint32_t)m_viewportSize.x, (uint32_t)m_viewportSize.y);


			m_editorCamera.SetViewportSize(m_viewportSize.x, m_viewportSize.y);

			m_shouldResize = false;
		}

		if (m_viewportFocused)
		{
			// Update	

		}

		// Render
		m_frameBuffer->Bind();
		{
			{
				UG_PROFILE_SCOPE("Renderer Prep")
				// An sRGB grey, converted because the scene target is linear.
				RenderCommand::SetClearColor(SrgbToLinear(glm::vec4(0.1f, 0.1f, 0.1f, 1.0f)));
				RenderCommand::Clear();
			}
			m_frameBuffer->ClearAttachment(1, -1);

			{
				UG_PROFILE_SCOPE("Scene Update");
				switch (m_sceneState)
				{
				case Uge::EditorLayer::SceneState::Edit:
					m_editorCamera.OnUpdate(ts);
					m_activeScene->OnUpdateEditor(ts, m_editorCamera);

					break;
				case Uge::EditorLayer::SceneState::Play:
					m_activeScene->OnUpdateRuntime(ts);

					break;
				default:

					break;
				}
			}

			UpdateHoveredEntity();

			OnOverlayRender();

		}
		m_frameBuffer->Unbind();

		// Both read m_frameBuffer, so they run once it is unbound. The resolve samples bloom's
		// result.
		{
			UG_PROFILE_SCOPE("Bloom");
			Bloom::Render(m_frameBuffer, PostProcess::GetSettings());
		}
		{
			UG_PROFILE_SCOPE("Post Process Resolve");
			PostProcess::Resolve(m_frameBuffer, m_displayFrameBuffer);
		}
		m_displayFrameBuffer->Unbind();

	}

	void EditorLayer::UpdateHoveredEntity()
	{
		UG_PROFILE_SCOPE("Entity Picking");

		auto [mx, my] = ImGui::GetMousePos();
		mx -= m_viewportBounds[0].x;
		my -= m_viewportBounds[0].y;
		glm::vec2 viewportSize = m_viewportBounds[1] - m_viewportBounds[0];
		my = viewportSize.y - my;

		int mouseX = (int)mx;
		int mouseY = (int)my;

		const auto& fbSpec = m_frameBuffer->GetSpecification();
		if (mouseX < 0 || mouseY < 0 || mouseX >= (int)fbSpec.Width || mouseY >= (int)fbSpec.Height)
		{
			ClearHoveredEntity();
			return;
		}

		// From a request made in an earlier frame. Until one finishes, the last entity stays.
		int pixelData = -1;
		if (m_frameBuffer->TryGetPixel(pixelData))
		{
			Entity hoveredEntity =
				pixelData == -1
				? Entity()
				: Entity((entt::entity)pixelData, m_activeScene.get());

			// The entity may have been destroyed since the request.
			m_hoveredEntity = hoveredEntity ? hoveredEntity : Entity();
		}

		m_frameBuffer->RequestPixel(1, mouseX, mouseY);
	}

	void EditorLayer::ClearHoveredEntity()
	{
		m_hoveredEntity = {};

		// Null while OnAttach() opens the first project.
		if (m_frameBuffer)
		{
			m_frameBuffer->CancelPixelRequests();
		}
	}

	void EditorLayer::OnAttach()
	{
		UG_PROFILE_FUNCTION();

		// Once per process; OpenProject() loads each project's scripts.
		ScriptEngine::Init();

		// OpenProject() replaces this with the project's start scene, if it has one.
		m_editorScene = CreateRef<Scene>();
		m_activeScene = m_editorScene;
		m_sceneHierarchyPanel.SetContext(m_activeScene);
		m_debugPanel.SetContext(m_activeScene);

		auto appSpec = Application::Get().GetSpecifications();

		// A project on the command line that doesn't load falls back to the file dialog.
		bool projectOpen = appSpec.CommandLineArgs.Count > 1 && OpenProject(appSpec.CommandLineArgs[1]);
		if (!projectOpen && !OpenProject())
		{
			Application::Get().CloseProgram();
			return;
		}
		
		m_iconPlay = LoadEditorIcon("Resources/Icons/PlayButton.png");
		m_iconStop = LoadEditorIcon("Resources/Icons/StopButton.png");
		m_iconPause = LoadEditorIcon("Resources/Icons/PauseButton.png");
		m_iconStep = LoadEditorIcon("Resources/Icons/StepButton.png");
		

		//m_activeScene = CreateRef<Scene>();
		
		// Load ImGui Font
		ImGuiIO& io = ImGui::GetIO();
		ImFontConfig fontConfig;
		fontConfig.Flags |= ImFontFlags_NoLoadError; // return null for a missing file instead of asserting

		ImFont* regularFont = io.Fonts->AddFontFromFileTTF("assets/fonts/Roboto-Regular/static/Roboto-Regular.ttf", 24.5f, &fontConfig);
		if (!regularFont)
		{
			UG_WARN("Could not load the editor font Roboto-Regular.ttf; using ImGui's default font");
			regularFont = io.Fonts->AddFontDefault();
		}

		ImFont* boldFont = io.Fonts->AddFontFromFileTTF("assets/fonts/Roboto-Regular/static/Roboto-Bold.ttf", 24.5f, &fontConfig);
		if (!boldFont)
		{
			UG_WARN("Could not load the editor font Roboto-Bold.ttf; using the regular font");
			boldFont = regularFont;
		}

		io.FontDefault = regularFont;
		SceneHierarchyPanel::SetBoldFont(boldFont);
		io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
		
		// RGBA16F, as RGBA8 would clamp the linear HDR scene at 1.
		FramebufferSpecification fbSpec{ 1280, 720 };
		fbSpec.Attachments = { FramebufferTextureFormat::RGBA16F,FramebufferTextureFormat::RED_INTEGER,  FramebufferTextureFormat::Depth };
		m_frameBuffer = Framebuffer::Create(fbSpec);

		// The tonemapped image the viewport shows. Picking reads m_frameBuffer.
		FramebufferSpecification displaySpec{ 1280, 720 };
		displaySpec.Attachments = { FramebufferTextureFormat::RGBA8 };
		m_displayFrameBuffer = Framebuffer::Create(displaySpec);

		m_editorCamera = EditorCamera(60.0f, 16.0f/9.0f, 0.01f, 10000.0f);


	}

	void EditorLayer::OnDetach()
	{


		UG_PROFILE_FUNCTION();

		// Stops play mode before the physics and scripting subsystems shut down.
		if (m_sceneState != SceneState::Edit)
		{
			OnSceneStop();
		}

	}

	void EditorLayer::OnImGuiRender()
	{
		UG_PROFILE_FUNCTION();
		
#pragma region DockspacePrep


		/*****************************
		*
		* Dockspace
		*
		*****************************/


		static bool isOpen = true;
		static bool opt_fullscreen = true;
		static bool opt_padding = false;
		static ImGuiDockNodeFlags dockspace_flags = ImGuiDockNodeFlags_None;

		// The host window can't be docked into.
		ImGuiWindowFlags window_flags = ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking;
		if (opt_fullscreen)
		{
			const ImGuiViewport* viewport = ImGui::GetMainViewport();
			ImGui::SetNextWindowPos(viewport->WorkPos);
			ImGui::SetNextWindowSize(viewport->WorkSize);
			ImGui::SetNextWindowViewport(viewport->ID);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
			window_flags |= ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove;
			window_flags |= ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
		}
		else
		{
			dockspace_flags &= ~ImGuiDockNodeFlags_PassthruCentralNode;
		}

		// With a pass-through central node, DockSpace() draws the background.
		if (dockspace_flags & ImGuiDockNodeFlags_PassthruCentralNode)
			window_flags |= ImGuiWindowFlags_NoBackground;

		// The dockspace is submitted even if Begin() returns false, or the windows docked in
		// it would come undocked.
		if (!opt_padding)
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
#pragma endregion

		ImGui::Begin("DockSpace Demo", &isOpen, window_flags);
		{

			if (!opt_padding)
				ImGui::PopStyleVar();

			if (opt_fullscreen)
				ImGui::PopStyleVar(2);

			// Submit the DockSpace
			ImGuiIO& io = ImGui::GetIO();
			ImGuiStyle& style = ImGui::GetStyle();
			float minWidthSize = style.WindowMinSize.x;
			style.WindowMinSize.x = 370.0f;
			if (io.ConfigFlags & ImGuiConfigFlags_DockingEnable)
			{
				ImGuiID dockspace_id = ImGui::GetID("MyDockSpace");
				ImGui::DockSpace(dockspace_id, ImVec2(0.0f, 0.0f), dockspace_flags);
			}

			style.WindowMinSize.x = minWidthSize;

			// Menu bar
			if (ImGui::BeginMenuBar())
			{
				if (ImGui::BeginMenu("File"))
				{

					if (ImGui::MenuItem("Open Project", "Ctrl+P"))
					{
						OpenProject();

					}
					ImGui::Separator();
					if (ImGui::MenuItem("New Scene", "Ctrl+N"))
					{
						NewScene();

					}

					if (ImGui::MenuItem("Open Scene...", "Ctrl+O"))
					{
						OpenScene();

					}

					// Disabled during Play, when the scene on screen is a copy that is never saved.
					if (ImGui::MenuItem("Save Scene", "Ctrl+S", false, CanEditScene()))
					{
						SaveScene();

					}
					if (!CanEditScene())
					{
						ImGui::SetItemTooltip("Stop Play to save the scene.");
					}

					if (ImGui::MenuItem("Save Scene As", "Ctrl+Shift+S", false, CanEditScene()))
					{
						SaveSceneAs();

					}
					if (!CanEditScene())
					{
						ImGui::SetItemTooltip("Stop Play to save the scene.");
					}

					if (ImGui::MenuItem("Exit"))
					{
						Application::Get().CloseProgram();

					}
					ImGui::Separator();

					ImGui::EndMenu();
				}
				//ImGui::EndMenuBar();

				if (ImGui::BeginMenu("Script"))
				{
					// During Play, ReloadAssembly only puts the reload off until Play stops.
					if (ImGui::MenuItem("Reload assembly", "Ctrl+R", false, CanEditScene()))
					{
						ScriptEngine::ReloadAssembly();
					}
					if (!CanEditScene())
					{
						ImGui::SetItemTooltip("Stop Play to reload the scripts.");
					}

					ImGui::EndMenu();
				}

				if (ImGui::BeginMenu("View"))
				{
					ImGui::MenuItem("Scene Hierarchy", nullptr, &m_showSceneHierarchy);
					ImGui::MenuItem("Content Browser", nullptr, &m_showContentBrowser);
					ImGui::MenuItem("Renderer Settings", nullptr, &m_showRendererSettings);
					ImGui::Separator();
					ImGui::MenuItem("Console", nullptr, &m_showConsole);
					ImGui::MenuItem("Diagnostics", nullptr, &m_showDebug);
					ImGui::MenuItem("Loaded Assets", nullptr, &m_showLoadedAssets);
					ImGui::Separator();
					ImGui::MenuItem("Physics Colliders", nullptr, &m_showPhysicsColliders);
					ImGui::BeginDisabled(!m_showPhysicsColliders);
					ImGui::MenuItem("   X-Ray", nullptr, &m_colliderXRay);
					ImGui::EndDisabled();

					ImGui::EndMenu();
				}
				ImGui::EndMenuBar();
			}

			if (m_showSceneHierarchy)
			{
				m_sceneHierarchyPanel.OnImGuiRender();
			}
			if (m_showContentBrowser)
			{
				m_contentBrowserPanel->OnImGuiRender();
			}
			if (m_showRendererSettings)
			{
				m_rendererSettingsPanel.OnImGuiRender();
			}
			if (m_showConsole)
			{
				m_consolePanel.OnImGuiRender();
			}
			if (m_showDebug)
			{
				// Set here, in the frame the panel draws.
				m_debugPanel.SetHoveredEntity(m_hoveredEntity);
				m_debugPanel.OnImGuiRender();
			}

			if (m_showLoadedAssets)
			{
				ImGui::Begin("Loaded Assets", &m_showLoadedAssets);
				{

					auto loadedAssetNames = Project::GetActive()->GetEditorAssetManager()->GetLoadedAssetsNames();

					for (auto& asset : loadedAssetNames)
					{
						ImGui::TextUnformatted(asset.c_str());
					}

				}
				ImGui::End();
			}


			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});

			ImGui::Begin("Scene Viewport");
			{
				//ImVec2 viewportOffset = ImGui::GetCursorPos();			// Includes Tab bar

				auto viewportMinRegion = ImGui::GetWindowContentRegionMin();
				auto viewportMaxRegion = ImGui::GetWindowContentRegionMax();
				auto viewportOffset = ImGui::GetWindowPos();
				m_viewportBounds[0] = { viewportMinRegion.x + viewportOffset.x, viewportMinRegion.y + viewportOffset.y };
				m_viewportBounds[1] = { viewportMaxRegion.x + viewportOffset.x, viewportMaxRegion.y + viewportOffset.y };

				m_viewportFocused = ImGui::IsWindowFocused();
				m_viewportHovered = ImGui::IsWindowHovered();

				
				Application::Get().GetImGuiLayer()->BlockEvents(!m_viewportHovered);
				

				ImVec2 viewportPanelSize = ImGui::GetContentRegionAvail();

					

				if (m_viewportSize != *((glm::vec2*)&viewportPanelSize))
				{

					m_viewportSize = {viewportPanelSize.x, viewportPanelSize.y};
					
					m_shouldResize = true;
				}


				uint32_t textureID = m_displayFrameBuffer->GetColorAttachment();
				ImGui::Image((void*)(uintptr_t)textureID, ImVec2{ m_viewportSize.x, m_viewportSize.y }, { 0, 1 }, { 1, 0 });

				if (ImGui::BeginDragDropTarget())
				{
					if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("CONTENT_BROWSER_ITEM"))
					{
						AssetHandle handle = *(AssetHandle*)payload->Data;

						AssetType assetType = Project::GetActive()->GetEditorAssetManager()->GetAssetType(handle);

						switch (assetType)
						{
						case Uge::AssetType::None:
							break;
						case Uge::AssetType::Scene:
							OpenScene(handle);
							break;
						case Uge::AssetType::Texture2D:
							break;
						case Uge::AssetType::Mesh:
							if (CanEditScene())
							{
								AssetMetadata metadata = Project::GetActive()->GetEditorAssetManager()->GetMetadata(handle);
								
								Entity ent = m_editorScene->CreateEntity(metadata.FilePath.filename().string());
								MeshComponent& mcomp = ent.AddComponent<MeshComponent>();
								mcomp.Mesh = handle;
								

							}

							break;
						case Uge::AssetType::Material:
							break;
						default:
							break;
						}
					}

					ImGui::EndDragDropTarget();
				}

				// Gizmos
				Entity selectedEntity = m_sceneHierarchyPanel.GetSelectedEntity();
				if (selectedEntity && m_gizmoType != -1 && CanEditScene())
				{

					ImGuizmo::SetOrthographic(false);
					ImGuizmo::SetDrawlist();
					// ImGuizmo::SetRect(ImGui::GetWindowPos().x, ImGui::GetWindowPos().y, 
					// 	ImGui::GetWindowWidth(), ImGui::GetWindowHeight());

					ImGuizmo::SetRect(m_viewportBounds[0].x, m_viewportBounds[0].y, 
						m_viewportBounds[1].x - m_viewportBounds[0].x, 
						m_viewportBounds[1].y - m_viewportBounds[0].y);

					// Camera
					
					// Runtime camera from entity
					//auto cameraEntity = m_activeScene->GetPrimaryCameraEntity();
					//const auto& camera = cameraEntity.GetComponent<CameraComponent>().Cam;
					//const glm::mat4& camProj = camera.GetProjection();
					//glm::mat4 cameraView = glm::inverse(
					//	cameraEntity.GetComponent<TransformComponent>().GetTransform());

					// Editor Camera

					const glm::mat4& camProj = m_editorCamera.GetProjection();
					glm::mat4 cameraView = m_editorCamera.GetViewMatrix();



					// Entity
					auto& tc = selectedEntity.GetComponent<TransformComponent>();
					glm::mat4 transform = tc.GetTransform();

					// Snapping
					bool snap = Input::IsKeyPressed(KeyCode::UG_KEY_LEFT_CONTROL);
					float snapVal = 0.5f;		// Snap to 0.5 meters for translation and scale

					if (m_gizmoType == ImGuizmo::OPERATION::ROTATE)
					{
						
						snapVal = 45.0f;		// Snap to 45 degrees for rotation
					}

					float snapValues[3] = { snapVal, snapVal, snapVal };




					ImGuizmo::Manipulate(glm::value_ptr(cameraView), glm::value_ptr(camProj),
						(ImGuizmo::OPERATION)m_gizmoType, ImGuizmo::MODE::LOCAL, glm::value_ptr(transform)
					, nullptr, snap ? snapValues : nullptr);

					if (ImGuizmo::IsUsing())
					{
						glm::vec3 transl, rot, scale;
						Math::DecomposeTransform(transform, transl, rot, scale);
						glm::vec3 deltaRot = rot - tc.Rotation;

						tc.Translation = transl;
						tc.Rotation += deltaRot;
						tc.Scale = scale;

					}


				}
			}
			ImGui::End();
			ImGui::PopStyleVar();

		}
		UI_Toolbar();
		ImGui::End();
	}

	void EditorLayer::UI_Toolbar()
	{

		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 2));
		ImGui::PushStyleVar(ImGuiStyleVar_ItemInnerSpacing, ImVec2(0, 0));
		ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
		auto& colors = ImGui::GetStyle().Colors;
		const auto& buttonHovered = colors[ImGuiCol_ButtonHovered];
		ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(buttonHovered.x, buttonHovered.y, buttonHovered.z, 0.5f));
		const auto& buttonActive = colors[ImGuiCol_ButtonActive];
		ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(buttonActive.x, buttonActive.y, buttonActive.z, 0.5f));


		ImGui::Begin("##toolbar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		{

			float size = ImGui::GetWindowHeight() - 16.0f;

			{
				Ref<Texture2D> icon = m_sceneState == SceneState::Play ? m_iconStop : m_iconPlay;
				ImGui::SetCursorPosX((ImGui::GetWindowContentRegionMax().x * 0.5f) - (size * 0.5f));
				if (ImGui::ImageButton("SceneState", (ImTextureID)icon->GetRendererID(), ImVec2(size, size), ImVec2(0, 0), ImVec2(1, 1)))
				{
					if (m_sceneState == SceneState::Edit)
					{
						OnScenePlay();
					}
					else if (m_sceneState == SceneState::Play)
					{
						OnSceneStop();
					}
				}

			}
			if (m_sceneState != SceneState::Edit)
			{
				bool isPaused = m_activeScene->IsPaused();
				ImGui::SameLine();
				{
					Ref<Texture2D> icon = m_iconPause;
					if (ImGui::ImageButton("PauseBtn", (ImTextureID)icon->GetRendererID(), ImVec2(size, size), ImVec2(0, 0), ImVec2(1, 1)))
					{
						m_activeScene->SetPaused(!isPaused);
					}

				}

				if (isPaused)
				{

					ImGui::SameLine();
					{
						Ref<Texture2D> icon = m_iconStep;
						if (ImGui::ImageButton("StepBtn", (ImTextureID)icon->GetRendererID(), ImVec2(size, size), ImVec2(0, 0), ImVec2(1, 1)))
						{
							m_activeScene->Step(1);
						}

					}

				}

			}

			
		}
		ImGui::PopStyleVar(2);
		ImGui::PopStyleColor(3);
		ImGui::End();

	}

	void EditorLayer::OnEvent(Event& e)
	{

		m_editorCamera.OnEvent(e);

		EventDispatcher dispatcher(e);
		dispatcher.Dispatch<KeyPressedEvent>(UG_BIND_EVENT_FN(EditorLayer::OnKeyPressed));
		dispatcher.Dispatch<MouseButtonPressedEvent>(UG_BIND_EVENT_FN(EditorLayer::OnMouseButtonPressed));


	}

	bool EditorLayer::OnKeyPressed(KeyPressedEvent& e)
	{
		// Shortcuts
		if (e.GetRepeatCount() > 0)
		{
			return false;
		}

		bool ctrlPressed = (Input::IsKeyPressed(KeyCode::UG_KEY_LEFT_CONTROL) || Input::IsKeyPressed(KeyCode::UG_KEY_RIGHT_CONTROL));
		bool shift = (Input::IsKeyPressed(KeyCode::UG_KEY_LEFT_SHIFT) || Input::IsKeyPressed(KeyCode::UG_KEY_RIGHT_SHIFT));

		if (!m_editorCamera.IsBeingRotated())
		{
			switch (e.GetKeyCode())
			{
				case KeyCode::UG_KEY_S:
				{
			

					if (ctrlPressed && shift)
					{
						SaveSceneAs();
					}
					else if (ctrlPressed)
					{
						SaveScene();
					}

			
					break;
				}
				case KeyCode::UG_KEY_N:
				{


					if (ctrlPressed)
					{
						NewScene();
					}


					break;
				}
				case KeyCode::UG_KEY_O:
				{


					if (ctrlPressed)
					{
						OpenScene();
					}


					break;
				}
				case KeyCode::UG_KEY_P:
				{


					if (ctrlPressed)
					{
						OpenProject();
					}


					break;
				}

				case KeyCode::UG_KEY_Q:
				{
					m_gizmoType = -1;
					break;
				}

				case KeyCode::UG_KEY_W:
				{
					m_gizmoType = ImGuizmo::OPERATION::TRANSLATE;
					break;
				}

				case KeyCode::UG_KEY_E:
				{
					m_gizmoType = ImGuizmo::OPERATION::ROTATE;
					break;
				}

				case KeyCode::UG_KEY_R:
				{
					if (ctrlPressed)
					{
						// Like the menu item, disabled during Play.
						if (CanEditScene())
						{
							ScriptEngine::ReloadAssembly();
						}
					}
					else
					{
						m_gizmoType = ImGuizmo::OPERATION::SCALE;

					}
					break;

				}

				case KeyCode::UG_KEY_T:
				{
					m_gizmoType = ImGuizmo::OPERATION::UNIVERSAL;
					break;
				}

				case KeyCode::UG_KEY_DELETE:
				{
					if (Application::Get().GetImGuiLayer()->GetActiveWidgetID() == 0)
					{
						Entity selectedEnt = m_sceneHierarchyPanel.GetSelectedEntity();
						if (selectedEnt)
						{
							m_sceneHierarchyPanel.SetSelectedEntity({});

							m_activeScene->DestroyEntity(selectedEnt);
						}


					}
					break;
				}

				case KeyCode::UG_KEY_D:
				{
					if (ctrlPressed)
					{
						OnDuplicateEntry();
					}

					break;
				}

				default:
					break;
			}

		}


		return false;
	}

	bool EditorLayer::OnMouseButtonPressed(MouseButtonPressedEvent& e)
	{

		if (e.GetMouseButton() == MouseButton::UG_MOUSE_BUTTON_LEFT)
		{
			if (m_viewportHovered && !ImGuizmo::IsOver() && !Input::IsKeyPressed(KeyCode::UG_KEY_LEFT_ALT))
			{
				m_sceneHierarchyPanel.SetSelectedEntity(m_hoveredEntity);

			}

		}

		return false;
	}

	void EditorLayer::SaveProject()
	{

		// Project::SaveActive();
	}

	void EditorLayer::NewProject()
	{
		Project::New();

	}

	bool EditorLayer::OpenProject()
	{

		const std::filesystem::path filepath = FileDialogs::OpenFile("Uge Project (*.ugproj)\0*.ugproj\0",
			Project::GetActive() ? Project::GetProjectDirectory() : std::filesystem::path());

		return !filepath.empty() && OpenProject(filepath);

	}

	bool EditorLayer::OpenProject(const std::filesystem::path& path)
	{
		// Play runs on the open project's scene and scripts.
		if (m_sceneState != SceneState::Edit)
		{
			OnSceneStop();
		}

		if (!Project::Load(path))
		{
			return false;
		}

		// The open scene belongs to the old project. Its asset handles mean nothing in the
		// new one, and its saved path would resolve against the new asset directory.
		NewScene();

		ScriptEngine::UnloadProject();
		ScriptEngine::LoadProject();

		AssetHandle startScene = Project::GetActive()->GetConfig().StartScene;
		if (startScene)
		{
			OpenScene(startScene);
		}
		m_contentBrowserPanel = CreateScope<ContentBrowserPanel>();
		return true;
	}

	void EditorLayer::SaveScene()
	{

		// The menu item is disabled during Play; this catches Ctrl+S.
		if (!CanEditScene())
		{

			UG_WARN("Cannot save scene while in play mode.");
			return;

		}

		if (!m_editorScenePath.empty())
		{
			SerializeScene(m_editorScene, m_editorScenePath);
		}
		else
		{
			SaveSceneAs();
		}

	}

	void EditorLayer::SaveSceneAs()
	{

		// The menu item is disabled during Play; this catches Ctrl+Shift+S.
		if (!CanEditScene())
		{
			UG_WARN("Cannot save scene while in play mode.");
			return;
		}

		const std::filesystem::path filepath = FileDialogs::SaveFile("Uge Scene (*.uge)\0*.uge\0", Project::GetAssetDirectory());

		if (filepath.empty())
		{
			return;
		}

		// The serializer has logged why. The scene keeps its old path.
		if (!SerializeScene(m_editorScene, filepath))
		{
			return;
		}
		m_editorScenePath = filepath;

		// Register the file so the content browser lists it. Only a .uge file in the asset
		// directory can be registered.
		const std::filesystem::path relative = SceneAssetPath(filepath);
		if (relative.empty())
		{
			UG_WARN("Saved {0}, but it isn't in the asset registry: it's outside the asset directory or not a .uge file.", filepath.u8string());
			return;
		}

		const AssetHandle handle = Project::GetActive()->GetEditorAssetManager()->GetOrImportAsset(relative, relative.filename().string());
		if (AssetManager::IsAssetHandleValid(handle))
		{
			m_editorScenePath = relative; // the same form OpenScene uses
		}

	}

	void EditorLayer::NewScene()
	{

		if (m_sceneState != SceneState::Edit)
		{
			OnSceneStop();
		}

		m_activeScene = CreateRef<Scene>();
		m_activeScene->OnViewportResize((uint32_t)m_viewportSize.x, (uint32_t)m_viewportSize.y);
		m_editorScene = m_activeScene;
		m_sceneHierarchyPanel.SetContext(m_activeScene);
		m_debugPanel.SetContext(m_activeScene);

		m_editorScenePath = std::filesystem::path();

		m_colliderEdgeCache.clear();
		ClearHoveredEntity();

	}

	void EditorLayer::OpenScene()
	{
		const std::filesystem::path filepath = FileDialogs::OpenFile("Uge Scene (*.uge)\0*.uge\0", Project::GetAssetDirectory());
		if (filepath.empty())
		{
			return;
		}

		// Scenes open as assets, so the file has to be in the asset directory.
		const std::filesystem::path relative = SceneAssetPath(filepath);
		if (relative.empty())
		{
			UG_WARN("Can't open {0}: only a .uge file in the asset directory can be opened.", filepath.u8string());
			return;
		}

		const AssetHandle handle = Project::GetActive()->GetEditorAssetManager()->GetOrImportAsset(relative, relative.filename().string());
		if (!AssetManager::IsAssetHandleValid(handle))
		{
			// The importer has logged why.
			return;
		}

		OpenScene(handle);
	}

	void EditorLayer::OpenScene(AssetHandle handle)
	{
		UG_CORE_ASSERT(handle, "Handle is invalid!");

		if (m_sceneState != SceneState::Edit)
		{
			OnSceneStop();
		}

		// Reloaded from disk every time: a cached scene is stale after a save or an edit made
		// outside the editor.
		AssetManager::DeleteAsset(handle);

		Ref<Scene> scene = AssetManager::GetAsset<Scene>(handle);
		if (!scene)
		{
			UG_ERROR("Could not open scene {0}; see the errors above.", (uint64_t)handle);
			return;
		}
		Ref<Scene> newScene = Scene::Copy(scene);
		
		m_editorScene = newScene;

		m_editorScene->OnViewportResize((uint32_t)m_viewportSize.x, (uint32_t)m_viewportSize.y);
		m_sceneHierarchyPanel.SetContext(m_editorScene);
		m_debugPanel.SetContext(m_editorScene);

		m_activeScene = m_editorScene;
		m_editorScenePath = Project::GetActive()->GetEditorAssetManager()->GetFilePath(handle);

		m_colliderEdgeCache.clear();
		ClearHoveredEntity();
		WarnAboutUnresolvedAssets(m_editorScene, m_editorScenePath);

	}

	void EditorLayer::OnScenePlay()
	{

		m_sceneState = SceneState::Play;

		m_activeScene = Scene::Copy(m_editorScene);
		m_activeScene->OnRuntimeStart();

		m_sceneHierarchyPanel.SetContext(m_activeScene);
		m_debugPanel.SetContext(m_activeScene);

		// The hovered entity is in the edited scene. A click before the next pixel is read
		// from the copy would select an entity of the wrong scene.
		ClearHoveredEntity();

	}

	void EditorLayer::OnSceneStop()
	{

		UG_CORE_ASSERT(m_sceneState == SceneState::Play);

		if (m_sceneState == SceneState::Play)
		{
			m_activeScene->OnRuntimeStop();

		}
		
		m_sceneState = SceneState::Edit;

		m_activeScene = m_editorScene;

		m_sceneHierarchyPanel.SetContext(m_activeScene);
		m_debugPanel.SetContext(m_activeScene);

		// The hovered entity was in the copy, which has just been destroyed.
		ClearHoveredEntity();

	}

	void EditorLayer::OnScenePause()
	{
		if (m_sceneState == SceneState::Edit)
		{
			return;
		}

		m_activeScene->SetPaused(true);
	}

	bool EditorLayer::SerializeScene(Ref<Scene> scene, const std::filesystem::path& path)
	{

		return SceneImporter::SaveScene(scene, path);


	}

	void EditorLayer::OnDuplicateEntry()
	{

		// The copy would go into the edited scene, which isn't the one on screen during Play.
		if (!CanEditScene())
		{
			return;
		}

		Entity selectedEnt = m_sceneHierarchyPanel.GetSelectedEntity();
		if (selectedEnt)
		{
			Entity newEnt = m_editorScene->DuplicateEntity(selectedEnt);
			m_sceneHierarchyPanel.SetSelectedEntity(newEnt);
		}


	}

	void EditorLayer::OnOverlayRender()
	{

		if (!m_showPhysicsColliders)
		{
			return;
		}

		if (m_sceneState == SceneState::Play)
		{
			Entity cam = m_activeScene->GetPrimaryCameraEntity();
			if (!cam)
			{
				return;
			}
			Renderer2D::BeginScene(cam.GetComponent<CameraComponent>().Cam,
				cam.GetComponent<TransformComponent>().GetTransform());
		}
		else
		{
			Renderer2D::BeginScene(m_editorCamera);
		}

		if (m_colliderXRay)
		{
			RenderCommand::SetDepthTest(false);
		}

		Renderer2DLineSink sink;

		const glm::vec4 solidColor{ 0.35f, 0.90f, 0.35f, 1.0f };
		const glm::vec4 triggerColor{ 0.95f, 0.80f, 0.25f, 1.0f };

		auto boxes = m_activeScene->GetAllEntitiesWith<TransformComponent, BoxColliderComponent>();
		for (auto [e, tc, bc] : boxes.each())
		{
			const glm::mat4 m = tc.GetTransform() * glm::translate(glm::mat4(1.0f), bc.Offset);
			ColliderWireframe::DrawBox(sink, m, bc.HalfExtents,
				bc.IsTrigger ? triggerColor : solidColor);
		}

		auto spheres = m_activeScene->GetAllEntitiesWith<TransformComponent, SphereColliderComponent>();
		for (auto [e, tc, sc] : spheres.each())
		{
			const glm::mat4 m = tc.GetTransform() * glm::translate(glm::mat4(1.0f), sc.Offset);
			ColliderWireframe::DrawSphere(sink, m, sc.Radius,
				sc.IsTrigger ? triggerColor : solidColor);
		}

		auto capsules = m_activeScene->GetAllEntitiesWith<TransformComponent, CapsuleColliderComponent>();
		for (auto [e, tc, cc] : capsules.each())
		{
			const glm::mat4 m = tc.GetTransform() * glm::translate(glm::mat4(1.0f), cc.Offset);
			ColliderWireframe::DrawCapsule(sink, m, cc.Radius, cc.HalfHeight,
				cc.IsTrigger ? triggerColor : solidColor);
		}

		auto meshes = m_activeScene->GetAllEntitiesWith<TransformComponent, MeshColliderComponent>();
		for (auto [e, tc, mc] : meshes.each())
		{
			if (!mc.Mesh)
				continue;

			auto it = m_colliderEdgeCache.find(mc.Mesh);
			if (it == m_colliderEdgeCache.end())
			{
				std::vector<glm::vec3> vertices, edges;
				std::vector<uint32_t> indices;

				const Ref<Model> model = AssetManager::GetAsset<Model>(mc.Mesh);
				if (model && model->BuildCollisionGeometry(vertices, indices)
					&& !ColliderWireframe::BuildEdges(vertices, indices, edges))
				{
					UG_WARN("Collider overlay: mesh is too dense to wireframe in full; truncated.");
				}
				it = m_colliderEdgeCache.emplace(mc.Mesh, std::move(edges)).first;
			}

			const glm::mat4 m = tc.GetTransform() * glm::translate(glm::mat4(1.0f), mc.Offset);
			ColliderWireframe::DrawEdges(sink, m, it->second, mc.IsTrigger ? triggerColor : solidColor);
		}
		

		Renderer2D::EndScene();

		if (m_colliderXRay)
		{
			RenderCommand::SetDepthTest(true);
		}

	}

}


