#include <ugpch.h>
#include "ContentBrowserPanel.h"

#include "Uge/Asset/Asset.h"
#include "Uge/Project/Project.h"

#include "../EditorIcons.h"

#include <imgui.h>


namespace Uge
{

	ContentBrowserPanel::ContentBrowserPanel()
		//: m_baseDirectory(Project::GetAssetDirectory()), m_currentDirectory(m_baseDirectory)
	{
		m_baseDirectory = Project::GetAssetDirectory();
		m_currentDirectory = m_baseDirectory;
		m_directoryIcon = LoadEditorIcon("Resources/Icons/ContentBrowser/DirectoryIcon.png");
		m_fileIcon = LoadEditorIcon("Resources/Icons/ContentBrowser/FileIcon.png");
		m_treeNodes.push_back(TreeNode(".", 0));
		RefreshAssetTree();
		m_mode = Mode::Asset;

	}

	void ContentBrowserPanel::OnImGuiRender()
	{

		ImGui::Begin("Content Browser");
		{
			const char* label = m_mode == Mode::Asset ? "Asset" : "File";

			if (ImGui::Button(label))
			{
				m_mode = m_mode == Mode::Asset ? Mode::FileSystem : Mode::Asset;
			}
			
			if (m_currentDirectory != std::filesystem::path(m_baseDirectory))
			{

				ImGui::SameLine();
				if (ImGui::Button("<-"))
				{
					m_currentDirectory = m_currentDirectory.parent_path();
				}

			}


			static float padding = 16.0f;
			static float thumbnailSize = 128.0f;
			float cellSize = thumbnailSize + padding;

			float panelWidth = ImGui::GetContentRegionAvail().x;
			int columnCount = (int)(panelWidth / cellSize);
			if (columnCount < 1)
				columnCount = 1;

			ImGui::Columns(columnCount, 0, false);

			if (m_mode == Mode::Asset)
			{

				TreeNode* node = &m_treeNodes[0];

				auto currentDir = std::filesystem::relative(m_currentDirectory, Project::GetAssetDirectory());

				for (const auto& p : currentDir)
				{

					if (node->Path == currentDir)
					{
						break;
					}

					if (node->Children.find(p) != node->Children.end())
					{

						node = &m_treeNodes[node->Children[p]];
						continue;
					}
					else
					{
						UG_CORE_ASSERT(false);

					}


				}

				const Ref<EditorAssetManager>& assetManager = Project::GetActive()->GetEditorAssetManager();

				// Erased after the loop, which iterates the same map.
				std::filesystem::path itemToRemove;

				for (const auto& [item, treeNodeIndex] : node->Children)
				{

					std::string itemStr = item.generic_string();
					// item is relative to the current directory, not the asset root.
					bool isDirectory = std::filesystem::is_directory(m_currentDirectory / itemStr);

					const AssetHandle handle = m_treeNodes[treeNodeIndex].Handle;
					const bool missing = !isDirectory && assetManager->GetMetadata(handle).Missing;


					ImGui::PushID(itemStr.c_str());
					{

						Ref<Texture2D> icon = isDirectory ? m_directoryIcon : m_fileIcon;
						const ImVec4 tint = missing ? ImVec4(1.0f, 0.4f, 0.4f, 1.0f) : ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
						ImGui::PushStyleColor(ImGuiCol_Button, { 0, 0, 0, 0 });
						{
							ImGui::ImageButton("CBP_IMG", (ImTextureID)icon->GetRendererID(),
								{ thumbnailSize, thumbnailSize }, { 0, 1 }, { 1, 0 }, { 0, 0, 0, 0 }, tint);

							if (missing)
							{
								ImGui::SetItemTooltip("The file doesn't exist. Right-click to remove it from the registry.");
							}

							if (ImGui::BeginPopupContextItem())
							{
								if (missing && ImGui::MenuItem("Remove from registry"))
								{
									if (assetManager->UnregisterAsset(handle))
									{
										itemToRemove = item;
									}
								}

								if (ImGui::MenuItem("Delete"))
								{
									UG_CORE_ASSERT(false, "Not Implemented!");
								}

								ImGui::EndPopup();
							}

							// Only files can be dragged; a directory is opened by double-clicking.
							if (!isDirectory && !missing && ImGui::BeginDragDropSource())
							{
								ImGui::SetDragDropPayload("CONTENT_BROWSER_ITEM", &handle, sizeof(AssetHandle));
								ImGui::EndDragDropSource();
							}

						}
						ImGui::PopStyleColor();

						if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
						{

							if (isDirectory)
							{
								m_currentDirectory /= item.filename();
							}


						}



						if (missing)
						{
							ImGui::TextWrapped("%s (missing)", itemStr.c_str());
						}
						else
						{
							ImGui::TextWrapped("%s", itemStr.c_str());
						}

						ImGui::NextColumn();

					}
					ImGui::PopID();

				}

				// The node stays in m_treeNodes but can't be reached. A directory it was the
				// last entry in stays listed.
				if (!itemToRemove.empty())
				{
					node->Children.erase(itemToRemove);
				}

			}
			else
			{

				for (auto& directoryEntry : std::filesystem::directory_iterator(m_currentDirectory))
				{
					const auto& path = directoryEntry.path();
					std::string filenameString = path.filename().string();
					ImGui::PushID(filenameString.c_str());
					{

						const bool isDirectory = directoryEntry.is_directory();
						Ref<Texture2D> icon = isDirectory ? m_directoryIcon : m_fileIcon;
						ImGui::PushStyleColor(ImGuiCol_Button, { 0, 0, 0, 0 });
						{
							ImGui::ImageButton("CBP_IMG", (ImTextureID)icon->GetRendererID(),
								{ thumbnailSize, thumbnailSize }, { 0, 1 }, { 1, 0 });

							// Only a file an importer reads has an Import item.
							const bool importable = !isDirectory && AssetTypeFromExtension(path) != AssetType::None;
							if (importable && ImGui::BeginPopupContextItem())
							{
								if (ImGui::MenuItem("Import"))
								{
									auto relPath = std::filesystem::relative(path, Project::GetAssetDirectory());

									Project::GetActive()->GetEditorAssetManager()->GetOrImportAsset(relPath, filenameString);
									RefreshAssetTree();
								}

								ImGui::EndPopup();
							}
						}
						ImGui::PopStyleColor();

						if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
						{
								
							if (isDirectory)
							{
								m_currentDirectory /= path.filename();
							}

						
						}

						

						ImGui::TextWrapped("%s", filenameString.c_str());

						ImGui::NextColumn();

					}
					ImGui::PopID();

				}

			}

			
			

		}
		ImGui::End();

	}

	void ContentBrowserPanel::RefreshAssetTree()
	{

		const auto& assetReg = Project::GetActive()->GetEditorAssetManager()->GetAssetRegistry();

		for (const auto&[handle, metadata] : assetReg)
		{
			uint32_t currentNodeIdx = 0;

			// Only the file's node gets the handle; directory nodes keep 0.
			const std::filesystem::path leaf = metadata.FilePath.filename();

			for (const auto& p : metadata.FilePath)
			{
				bool isLeaf = (p == leaf);

				auto it = m_treeNodes[currentNodeIdx].Children.find(p.generic_string());
				if (it != m_treeNodes[currentNodeIdx].Children.end())
				{
					currentNodeIdx = it->second;

					if (isLeaf)
						m_treeNodes[currentNodeIdx].Handle = handle;
				}
				else
				{
					TreeNode newNode(p, isLeaf ? handle : AssetHandle(0));
					newNode.Parent = currentNodeIdx;
					m_treeNodes.push_back(newNode);

					m_treeNodes[currentNodeIdx].Children[p] = m_treeNodes.size() - 1;
					currentNodeIdx = m_treeNodes.size() - 1;

				}
			}

		}

	}

}