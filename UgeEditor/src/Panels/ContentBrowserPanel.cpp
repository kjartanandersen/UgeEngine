#include <ugpch.h>
#include "ContentBrowserPanel.h"

#include "Uge/Asset/Asset.h"
#include "Uge/Project/Project.h"

#include "../EditorIcons.h"

#include <imgui.h>

// FileWatch.hpp has a "#pragma mark", which MSVC doesn't know (warning C4068).
#pragma warning(push)
#pragma warning(disable : 4068)
#include <FileWatch.hpp>
#pragma warning(pop)


namespace Uge
{

	AssetTree::AssetTree()
		: m_nodes(1)
	{
	}

	void AssetTree::Build(const AssetRegistry& registry)
	{
		m_nodes.assign(1, Node{});

		for (const auto& [handle, metadata] : registry)
		{
			const std::filesystem::path path = metadata.FilePath.lexically_normal();

			// A path outside the asset directory has no folder in it to be listed in.
			if (path.empty() || path.has_root_path() || *path.begin() == "..")
			{
				continue;
			}

			std::vector<std::filesystem::path> parts;
			for (const std::filesystem::path& part : path)
			{
				if (!part.empty() && part != ".")
				{
					parts.push_back(part);
				}
			}

			uint32_t index = Root;
			for (size_t i = 0; i < parts.size(); i++)
			{
				auto it = m_nodes[index].Children.find(parts[i]);
				if (it != m_nodes[index].Children.end())
				{
					index = it->second;
					continue;
				}

				// The last part is the file, so a folder named like the file inside it is
				// still a folder.
				Node node;
				node.Name = parts[i];
				node.Handle = i + 1 == parts.size() ? handle : AssetHandle(0);
				m_nodes.push_back(std::move(node));

				const uint32_t newIndex = (uint32_t)m_nodes.size() - 1;
				m_nodes[index].Children[parts[i]] = newIndex;
				index = newIndex;
			}
		}
	}

	uint32_t AssetTree::FindFolder(const std::filesystem::path& folder, std::filesystem::path& outFound) const
	{
		uint32_t index = Root;
		outFound.clear();

		for (const std::filesystem::path& part : folder.lexically_normal())
		{
			if (part.empty() || part == ".")
			{
				continue;
			}

			auto it = m_nodes[index].Children.find(part);
			if (it == m_nodes[index].Children.end() || !m_nodes[it->second].IsDirectory())
			{
				break;
			}

			index = it->second;
			outFound /= part;
		}

		return index;
	}

	ContentBrowserPanel::ContentBrowserPanel()
	{
		m_baseDirectory = Project::GetAssetDirectory();
		m_directoryIcon = LoadEditorIcon("Resources/Icons/ContentBrowser/DirectoryIcon.png");
		m_fileIcon = LoadEditorIcon("Resources/Icons/ContentBrowser/FileIcon.png");
		RebuildAssetTree();

		// The watcher calls back on its own thread, so the callback only sets a flag.
		try
		{
			m_fileWatcher = CreateScope<filewatch::FileWatch<std::wstring>>(m_baseDirectory.wstring(),
				[this](const std::wstring&, const filewatch::Event)
				{
					m_filesChanged = true;
				});
		}
		catch (const std::system_error& e)
		{
			UG_WARN("Can't watch {0} for changes ({1}). Press Refresh in the content browser's file view to see new files.",
				m_baseDirectory.u8string(), e.what());
		}
	}

	ContentBrowserPanel::~ContentBrowserPanel()
	{
		// Stopped before the flag its thread writes is destroyed.
		m_fileWatcher.reset();
	}

	void ContentBrowserPanel::OnImGuiRender()
	{
		if (Project::GetActive()->GetEditorAssetManager()->GetRegistryVersion() != m_assetTreeVersion)
		{
			RebuildAssetTree();
		}

		if (m_filesChanged.exchange(false))
		{
			m_listingStale = true;
		}

		ImGui::Begin("Content Browser");
		{
			const char* label = m_mode == Mode::Asset ? "Asset" : "File";

			if (ImGui::Button(label))
			{
				m_mode = m_mode == Mode::Asset ? Mode::FileSystem : Mode::Asset;
				m_listingStale = true;
			}

			if (!m_currentDirectory.empty())
			{
				ImGui::SameLine();
				if (ImGui::Button("<-"))
				{
					m_currentDirectory = m_currentDirectory.parent_path();
				}
			}

			if (m_mode == Mode::FileSystem)
			{
				ImGui::SameLine();
				if (ImGui::Button("Refresh"))
				{
					m_listingStale = true;
				}
			}

			static float padding = 16.0f;
			static float thumbnailSize = 128.0f;
			float cellSize = thumbnailSize + padding;

			float panelWidth = ImGui::GetContentRegionAvail().x;
			int columnCount = (int)(panelWidth / cellSize);
			if (columnCount < 1)
				columnCount = 1;

			// The columns share the width equally.
			if (ImGui::BeginTable("ContentBrowserItems", columnCount, ImGuiTableFlags_SizingStretchSame))
			{
				if (m_mode == Mode::Asset)
				{
					DrawAssetView(thumbnailSize);
				}
				else
				{
					DrawFileView(thumbnailSize);
				}

				ImGui::EndTable();
			}

		}
		ImGui::End();

	}

	void ContentBrowserPanel::DrawAssetView(float thumbnailSize)
	{
		// The file view can open a folder with no registered assets, and unregistering an
		// asset can leave a folder with none. Then the nearest folder above it that has
		// assets is shown.
		std::filesystem::path found;
		const uint32_t folderIndex = m_assetTree.FindFolder(m_currentDirectory, found);
		if (found != m_currentDirectory)
		{
			m_currentDirectory = found;
		}

		const Ref<EditorAssetManager>& assetManager = Project::GetActive()->GetEditorAssetManager();

		for (const auto& [name, childIndex] : m_assetTree.GetNode(folderIndex).Children)
		{
			const AssetTree::Node& child = m_assetTree.GetNode(childIndex);
			const bool isDirectory = child.IsDirectory();
			const AssetHandle handle = child.Handle;
			const bool missing = !isDirectory && assetManager->GetMetadata(handle).Missing;
			const std::string label = name.u8string();

			ImGui::TableNextColumn();
			ImGui::PushID(label.c_str());
			{

				const Ref<Texture2D>& icon = isDirectory ? m_directoryIcon : m_fileIcon;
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
						// The tree is rebuilt next frame, when the registry version has changed.
						if (missing && ImGui::MenuItem("Remove from registry"))
						{
							assetManager->UnregisterAsset(handle);
						}

						ImGui::MenuItem("Delete", nullptr, false, false);
						ImGui::SetItemTooltip("Not implemented yet.");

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

				if (isDirectory && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					m_currentDirectory /= name;
				}

				if (missing)
				{
					ImGui::TextWrapped("%s (missing)", label.c_str());
				}
				else
				{
					ImGui::TextWrapped("%s", label.c_str());
				}

			}
			ImGui::PopID();

		}
	}

	void ContentBrowserPanel::DrawFileView(float thumbnailSize)
	{
		if (m_listingStale || m_listedDirectory != m_currentDirectory)
		{
			RefreshListing();
		}

		for (const DirectoryEntry& entry : m_directoryEntries)
		{
			ImGui::TableNextColumn();
			ImGui::PushID(entry.Label.c_str());
			{

				const Ref<Texture2D>& icon = entry.IsDirectory ? m_directoryIcon : m_fileIcon;
				ImGui::PushStyleColor(ImGuiCol_Button, { 0, 0, 0, 0 });
				{
					ImGui::ImageButton("CBP_IMG", (ImTextureID)icon->GetRendererID(),
						{ thumbnailSize, thumbnailSize }, { 0, 1 }, { 1, 0 });

					// Only a file an importer reads has an Import item. The asset view picks
					// the new asset up from the registry version.
					if (entry.Importable && ImGui::BeginPopupContextItem())
					{
						if (ImGui::MenuItem("Import"))
						{
							Project::GetActive()->GetEditorAssetManager()->GetOrImportAsset(m_listedDirectory / entry.Name, entry.Label);
						}

						ImGui::EndPopup();
					}
				}
				ImGui::PopStyleColor();

				if (entry.IsDirectory && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
				{
					m_currentDirectory = m_listedDirectory / entry.Name;
				}

				ImGui::TextWrapped("%s", entry.Label.c_str());

			}
			ImGui::PopID();

		}
	}

	void ContentBrowserPanel::RebuildAssetTree()
	{
		const Ref<EditorAssetManager>& assetManager = Project::GetActive()->GetEditorAssetManager();
		m_assetTree.Build(assetManager->GetAssetRegistry());
		m_assetTreeVersion = assetManager->GetRegistryVersion();
	}

	void ContentBrowserPanel::RefreshListing()
	{
		std::error_code error;

		// A folder deleted on disk is left for the nearest one above it that exists.
		while (!m_currentDirectory.empty() && !std::filesystem::is_directory(m_baseDirectory / m_currentDirectory, error))
		{
			m_currentDirectory = m_currentDirectory.parent_path();
		}

		m_directoryEntries.clear();
		m_listedDirectory = m_currentDirectory;
		m_listingStale = false;

		const std::filesystem::path folder = m_baseDirectory / m_currentDirectory;
		std::filesystem::directory_iterator it(folder, error);
		for (; !error && it != std::filesystem::directory_iterator(); it.increment(error))
		{
			DirectoryEntry entry;
			entry.Name = it->path().filename();
			entry.Label = entry.Name.u8string();

			std::error_code typeError;
			entry.IsDirectory = it->is_directory(typeError);
			entry.Importable = !entry.IsDirectory && AssetTypeFromExtension(entry.Name) != AssetType::None;

			m_directoryEntries.push_back(std::move(entry));
		}

		if (error)
		{
			UG_WARN("Can't list the folder {0}: {1}", folder.u8string(), error.message());
		}
	}

}
