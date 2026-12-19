/**
 * @file ContentBrowserPanel.h
 * @brief The content browser panel.
 * @ingroup group_editor
 */

#pragma once


#include <atomic>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "Uge.h"
#include "Uge/Asset/EditorAssetManager.h"

namespace filewatch
{
	template<class StringType>
	class FileWatch;
}

namespace Uge
{

	/**
	 * @brief The registered assets, arranged in the folders of their paths.
	 * @ingroup group_editor
	 *
	 * A node is a folder or a registered file. Folders come only from the registered paths,
	 * so a folder with no registered asset under it isn't in the tree. Needs no project and
	 * no GPU.
	 */
	class AssetTree
	{
	public:
		/** @brief A folder, or a registered file. Nodes refer to each other by index. */
		struct Node
		{
			std::filesystem::path Name; ///< The last component of the node's path.
			AssetHandle Handle = 0; ///< The asset; `0` for a folder.
			std::map<std::filesystem::path, uint32_t> Children; ///< Indices of the folders and files inside, by name.

			/**
			 * @brief Whether the node is a folder.
			 * @return `true` for a folder, `false` for a file.
			 */
			bool IsDirectory() const { return Handle == 0; }
		};

		/** @brief The index of the root folder, the asset directory. */
		static constexpr uint32_t Root = 0;

		/** @brief A tree with the root folder only. */
		AssetTree();

		/**
		 * @brief Replaces the tree with one built from a registry.
		 * @param registry The assets, with paths relative to the asset directory.
		 *
		 * The last component of a path is the file; the ones before it are folders. A path
		 * registered twice is listed once, under the first handle in the registry.
		 */
		void Build(const AssetRegistry& registry);

		/**
		 * @brief Finds a folder.
		 * @param folder Path relative to the asset directory; empty for the root.
		 * @param[out] outFound The part of @p folder that leads to the returned folder: all of
		 * it, or as much as the tree has.
		 * @return The index of the folder, or of the deepest folder on its path that is in
		 * the tree.
		 */
		uint32_t FindFolder(const std::filesystem::path& folder, std::filesystem::path& outFound) const;

		/**
		 * @brief A node.
		 * @param index Index from FindFolder(), Node::Children or #Root.
		 * @return The node.
		 */
		const Node& GetNode(uint32_t index) const { return m_nodes[index]; }

	private:
		std::vector<Node> m_nodes;
	};

	/**
	 * @brief Lists the project's registered assets, or every file in the asset directory.
	 * @ingroup group_editor
	 *
	 * An asset can be dragged out; the payload is its Uge::AssetHandle. An asset whose file
	 * was missing when the project opened is drawn in red and can't be dragged; its context
	 * menu removes it from the registry.
	 *
	 * The asset view is rebuilt when the registry's version changes
	 * (EditorAssetManager::GetRegistryVersion()). The file view lists the current folder
	 * again when it changes folder, when Refresh is pressed, and after a file watcher reports
	 * a change anywhere in the asset directory.
	 */
	class ContentBrowserPanel
	{

	public:
		/** @brief Loads the icons, builds the asset tree and starts watching the asset directory. Needs an active project. */
		ContentBrowserPanel();

		/** @brief Stops the file watcher. */
		~ContentBrowserPanel();

		ContentBrowserPanel(const ContentBrowserPanel&) = delete;
		ContentBrowserPanel& operator=(const ContentBrowserPanel&) = delete;

		/** @brief Draws the current folder. */
		void OnImGuiRender();

	private:
		/** @brief A file or folder in the file view's listing. */
		struct DirectoryEntry
		{
			std::filesystem::path Name; ///< The file or folder name.
			std::string Label; ///< Name in UTF-8, as drawn.
			bool IsDirectory = false; ///< Whether it is a folder.
			bool Importable = false; ///< A file with an extension an importer reads.
		};

		/** @brief Rebuilds the asset tree from the registry, and records its version. */
		void RebuildAssetTree();

		/** @brief Lists the current folder, moving up first to the nearest one that exists. */
		void RefreshListing();

		/** @brief Draws the registered assets in the current folder, one table cell each. */
		void DrawAssetView(float thumbnailSize);
		/** @brief Draws the files and folders in the current folder, one table cell each. */
		void DrawFileView(float thumbnailSize);

		std::filesystem::path m_baseDirectory; ///< The asset directory.
		std::filesystem::path m_currentDirectory; ///< Relative to the asset directory; empty for the root.

		Ref<Texture2D> m_directoryIcon;
		Ref<Texture2D> m_fileIcon;

		AssetTree m_assetTree;
		uint64_t m_assetTreeVersion = 0; ///< The registry version the tree was built from.

		std::vector<DirectoryEntry> m_directoryEntries; ///< The file view's listing.
		std::filesystem::path m_listedDirectory; ///< The folder m_directoryEntries lists.
		bool m_listingStale = true; ///< List the folder again before drawing it.

		/// Set by the file watcher's thread, read and cleared on the main thread.
		std::atomic<bool> m_filesChanged{ false };
		Scope<filewatch::FileWatch<std::wstring>> m_fileWatcher;

		/** @brief What the browser lists: registered assets, or every file. */
		enum class Mode
		{
			Asset = 0, FileSystem = 1
		};

		Mode m_mode = Mode::Asset;

	};


}
