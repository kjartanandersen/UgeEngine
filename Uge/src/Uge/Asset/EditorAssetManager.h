/**
 * @file EditorAssetManager.h
 * @brief The editor's asset manager.
 * @ingroup group_asset
 */

#pragma once

#include "AssetManagerBase.h"
#include "AssetMetadata.h"
#include <map>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Uge
{
	/**
	 * @brief Each asset's type and file, by handle.
	 * @ingroup group_asset
	 */
	using AssetRegistry = std::map<AssetHandle, AssetMetadata>;

	/**
	 * @brief Each imported model's material handles and dependencies, by handle.
	 * @ingroup group_asset
	 */
	using MeshAssetRegistry = std::map<AssetHandle, MeshAssetMetadata>;

	/**
	 * @brief Asset manager that imports each file on first use.
	 * @ingroup group_asset
	 *
	 * The registry is saved to Uge::Project::GetAssetRegistryPath(). Memory-only assets
	 * are never written to it.
	 *
	 * The file is written when an import that registered something returns. A model's
	 * textures are registered by imports nested inside the model's, so a model and all its
	 * textures cost one write. A registry file that couldn't be read when the project opened
	 * is never written over.
	 */
	class EditorAssetManager : public AssetManagerBase
	{

	public:
		/**
		 * @brief Returns an asset, importing it on first use.
		 * @param handle Asset to fetch.
		 * @return The asset, or null if the handle is unknown or the import failed. A failed
		 * import is not retried.
		 */
		virtual Ref<Asset> GetAsset(AssetHandle handle) override;

		/**
		 * @brief Whether a handle names a known asset.
		 * @param handle Handle to test.
		 * @return `true` if the asset is registered or in memory.
		 */
		virtual bool IsAssetHandleValid(AssetHandle handle) const override;

		/**
		 * @brief Whether a handle is in the mesh registry.
		 * @param handle Handle to test.
		 * @return `true` if it is.
		 */
		virtual bool IsMeshAssetHandleValid(AssetHandle handle) const override;

		/**
		 * @brief Whether an asset is in memory.
		 * @param handle Asset to test.
		 * @return `true` if it is loaded.
		 */
		virtual bool IsAssetLoaded(AssetHandle handle) const override;

		/**
		 * @brief An asset's type, without loading it.
		 * @param handle Asset to query.
		 * @return The type, or Uge::AssetType::None for an unknown handle.
		 */
		virtual AssetType GetAssetType(AssetHandle handle) const override;

		/**
		 * @brief Returns the handle registered for a file, importing the file if there is none.
		 * @param filepath Path relative to the asset directory.
		 * @param name Display name, used only for a new import.
		 * @return The handle, or `0` if the file wasn't registered and its import failed.
		 *
		 * Paths are compared after `.` and `..` are resolved, with either slash, and ignoring
		 * case, as Windows does. A file is registered only if its import succeeds. A path
		 * whose extension Uge::AssetTypeFromExtension doesn't know (usually a folder's, or none)
		 * returns `0` with a warning.
		 */
		AssetHandle GetOrImportAsset(const std::filesystem::path& filepath, const std::string& name = "");

		/**
		 * @brief Removes an asset from the registry, unloads it and writes the registry file.
		 * @param handle Registered asset.
		 * @return `false` if the handle wasn't registered.
		 *
		 * Scenes that refer to the handle are left as they are; they warn about it when they
		 * open.
		 */
		bool UnregisterAsset(AssetHandle handle);

		/**
		 * @brief Adds an asset that has no file. It is never written to the registry.
		 * @param asset Asset to add; it receives the new handle.
		 * @return The new handle.
		 */
		AssetHandle AddMemoryOnlyAsset(const Ref<Asset>& asset);

		/**
		 * @brief An asset's registry entry.
		 * @param handle Asset to look up.
		 * @return The entry, or an empty one (which converts to `false`) for an unknown handle.
		 */
		const AssetMetadata& GetMetadata(AssetHandle handle) const;

		/**
		 * @brief An asset's file.
		 * @param handle Asset to look up.
		 * @return Path relative to the asset directory; empty for a memory-only asset.
		 */
		const std::filesystem::path& GetFilePath(AssetHandle handle) const;

		/**
		 * @brief A model's mesh registry entry.
		 * @param handle Model to look up.
		 * @return The entry, or an empty one for an unknown handle.
		 */
		const MeshAssetMetadata& GetMeshMetadata(AssetHandle handle) const;

		/**
		 * @brief Sets a model's mesh registry entry.
		 * @param handle Model.
		 * @param metadata Its material handles and dependencies.
		 */
		void SetMeshMetadata(AssetHandle handle, const MeshAssetMetadata& metadata);

		/**
		 * @brief Names of the assets in memory.
		 * @return One display name per loaded asset.
		 */
		std::vector<std::string> GetLoadedAssetsNames();

		/**
		 * @brief The asset registry.
		 * @return Every registered asset's entry.
		 */
		const AssetRegistry& GetAssetRegistry() const { return m_assetRegistry; }

		/**
		 * @brief A number that goes up each time a registry entry is added or removed.
		 * @return The current value.
		 *
		 * The content browser keeps the value it last built its tree from, and rebuilds the
		 * tree when this differs.
		 */
		uint64_t GetRegistryVersion() const { return m_registryVersion; }

		/**
		 * @brief Writes the registry file.
		 * @return `false` if it wasn't written. The reason is logged.
		 *
		 * Writes `<registry>.tmp`, then renames it over the file, so a failed write leaves
		 * the old file. Refuses to write over a file that DeserializeAssetRegistry() couldn't
		 * read.
		 */
		bool SerializeAssetRegistry();

		/**
		 * @brief Reads the registry file.
		 * @return `false` if the file is missing, empty or unreadable. A missing file is
		 * created empty.
		 *
		 * An entry that can't be read makes the whole file unreadable: the registry stays
		 * empty, and the file is never written over, so it can be fixed by hand. Entries
		 * whose file doesn't exist are marked AssetMetadata::Missing, and a path registered
		 * more than once is logged; lookups by path find the first of its entries.
		 */
		bool DeserializeAssetRegistry();

		/**
		 * @brief Unloads an asset, and any dependency no other model uses.
		 * @param handle Asset to unload.
		 *
		 * The handle stays registered, and the next GetAsset() imports the asset again.
		 */
		virtual void DeleteAsset(AssetHandle handle) override;

		/**
		 * @brief Unloads a model, and the materials and textures no other model uses.
		 * @param handle Model to unload.
		 *
		 * Removes its mesh registry entry; a reimport recreates it.
		 */
		void DeleteModel(AssetHandle handle);

		/**
		 * @brief Unloads a texture.
		 * @param handle Texture to unload.
		 */
		void DeleteTexture(AssetHandle handle);

		/**
		 * @brief Unloads a material.
		 * @param handle Material to unload.
		 *
		 * A memory-only material can't be loaded again; reimporting its model recreates it.
		 */
		void DeleteMaterial(AssetHandle handle);

		/**
		 * @brief Unloads a scene, and lets a failed import of it be retried.
		 * @param handle Scene to unload.
		 */
		void DeleteScene(AssetHandle handle);

	private:
		class RegistryWriteScope;

		/**
		 * @brief Registers a file that isn't registered yet, and imports it.
		 * @param filepath Path relative to the asset directory.
		 * @param name Display name.
		 * @return A new handle, or `0` if the import failed.
		 */
		AssetHandle ImportAsset(const std::filesystem::path& filepath, const std::string& name);

		/**
		 * @brief Whether any model in the mesh registry lists an asset as a dependency.
		 * @param dependency Material or texture.
		 * @return `true` if one does.
		 */
		bool IsDependencyOfAnyModel(AssetHandle dependency) const;

	private:

		AssetRegistry m_assetRegistry;
		MeshAssetRegistry m_meshAssetRegistry;
		AssetMap  m_loadedAssets;
		std::unordered_set<AssetHandle> m_failedImports; ///< Handles whose import failed.

		/// Registered handles by path. Keys are normalized, use forward slashes and are lower case.
		std::unordered_map<std::wstring, AssetHandle> m_pathToHandle;

		uint32_t m_importDepth = 0; ///< Imports in progress, counting nested ones.
		bool m_registryChanged = false; ///< The registry has changes that aren't in the file.
		bool m_registryUnreadable = false; ///< The file couldn't be read, so it isn't written over.
		uint64_t m_registryVersion = 0; ///< Goes up when an entry is added or removed.


	};

}