#include <ugpch.h>
#include "EditorAssetManager.h"

#include "Uge/Project/Project.h"
#include "AssetImporter.h"
#include "Uge/Core/FileSystem.h"
#include <Uge/Renderer/Model.h>


#include <cwctype>
#include <filesystem>
#include <yaml-cpp/yaml.h>


namespace Uge
{

    /**
     * @brief Counts an import in progress, and writes the registry when the outermost one
     * ends, if any of them registered something.
     */
    class EditorAssetManager::RegistryWriteScope
    {
    public:
        /**
         * @brief Starts counting an import.
         * @param manager The manager whose registry is written.
         */
        explicit RegistryWriteScope(EditorAssetManager& manager)
            : m_manager(manager)
        {
            m_manager.m_importDepth++;
        }

        /** @brief Writes the registry if this was the outermost import and something was registered. */
        ~RegistryWriteScope()
        {
            if (--m_manager.m_importDepth == 0 && m_manager.m_registryChanged)
            {
                m_manager.SerializeAssetRegistry();
            }
        }

        RegistryWriteScope(const RegistryWriteScope&) = delete;
        RegistryWriteScope& operator=(const RegistryWriteScope&) = delete;

    private:
        EditorAssetManager& m_manager;
    };

    // The form a path is registered under: "Textures/./a.png" and "Textures\a.png" both
    // become "Textures/a.png".
    static std::filesystem::path NormalizedAssetPath(const std::filesystem::path& path)
    {
        return std::filesystem::path(path.lexically_normal().generic_wstring());
    }

    // The key a path is looked up by. Windows paths ignore case.
    static std::wstring AssetPathKey(const std::filesystem::path& path)
    {
        std::wstring key = path.lexically_normal().generic_wstring();
        for (wchar_t& c : key)
        {
            c = (wchar_t)std::towlower(c);
        }
        return key;
    }

    static std::map<std::filesystem::path, AssetType> s_assetExtentionMap = {
        { ".png",  AssetType::Texture2D },
        { ".jpg",  AssetType::Texture2D },
        { ".jpeg", AssetType::Texture2D },
        { ".JPEG", AssetType::Texture2D },

        { ".uge",  AssetType::Scene     },
        
        { ".obj",  AssetType::Mesh      },
        { ".fbx",  AssetType::Mesh      },
        { ".gltf", AssetType::Mesh      },
        { ".glb",  AssetType::Mesh      },

        { ".hdr",  AssetType::Environment }
    };

    static AssetType GetAssetTypeFromFileExtention(const std::filesystem::path& extention)
    {

        if (s_assetExtentionMap.find(extention) == s_assetExtentionMap.end())
        {
            UG_CORE_WARN("Could not find AssetType for extention: {0}", extention.string());
            return AssetType::None;

        }

        return s_assetExtentionMap.at(extention);

    }

    Ref<Asset> EditorAssetManager::GetAsset(AssetHandle handle) 
    {

        if (!IsAssetHandleValid(handle))
        {

            return nullptr;

        }

        auto memoryIt = m_loadedAssets.find(handle);
        if (memoryIt != m_loadedAssets.end())
        {
            return memoryIt->second;
        }

		// A failed import is not retried.
        if (m_failedImports.count(handle))
        {
			return nullptr;
        }

        Ref<Asset> asset;
        if (IsAssetLoaded(handle))
        {

            asset = m_loadedAssets.at(handle);

        }
        else
        {

            // A model registers its textures while it imports.
            RegistryWriteScope writeScope(*this);

            AssetMetadata& metadata = m_assetRegistry.at(handle);

            asset =  AssetImporter::ImportAsset(handle, metadata);
            if (!asset)
            {

                UG_CORE_ERROR("EditorAssetManager::GetAsset - asset {0} import failed!", metadata.FilePath.string());
				m_failedImports.insert(handle);
				return nullptr;

            }
            m_loadedAssets[handle] = asset;
            metadata.Missing = false;
        }

        return asset;
    }

    bool EditorAssetManager::IsAssetHandleValid(AssetHandle handle) const
    {

        return handle != 0
            && (m_assetRegistry.find(handle) != m_assetRegistry.end()
                || m_loadedAssets.find(handle) != m_loadedAssets.end());

    }

    bool EditorAssetManager::IsMeshAssetHandleValid(AssetHandle handle) const
    {


        return handle != 0 && m_meshAssetRegistry.find(handle) != m_meshAssetRegistry.end();
    }

    bool EditorAssetManager::IsAssetLoaded(AssetHandle handle) const
    {

        return m_loadedAssets.find(handle) != m_loadedAssets.end()
            || m_loadedAssets.find(handle) != m_loadedAssets.end();

    }


    AssetType EditorAssetManager::GetAssetType(AssetHandle handle) const
    {

        if (!IsAssetHandleValid(handle))
        {
            return AssetType::None;
        }

        auto memoryIt = m_loadedAssets.find(handle);
        if (memoryIt != m_loadedAssets.end())
        {
            return memoryIt->second->GetType();
        }

        return m_assetRegistry.at(handle).Type;

    }

    AssetHandle EditorAssetManager::ImportAsset(const std::filesystem::path& filepath, const std::string& name)
    {
        AssetHandle handle = AssetHandle::Generate();
        AssetMetadata metadata;
        metadata.FilePath = NormalizedAssetPath(filepath);


        metadata.Type = GetAssetTypeFromFileExtention(filepath.extension());
        UG_CORE_ASSERT(metadata.Type != AssetType::None);
        Ref<Asset> asset = AssetImporter::ImportAsset(handle, metadata);

        if (!asset)
        {
            return 0;
        }

        asset->SetName(name);
        asset->m_handle = handle;
        m_loadedAssets[handle] = asset;
        m_pathToHandle[AssetPathKey(metadata.FilePath)] = handle;
        m_assetRegistry[handle] = std::move(metadata);
        m_registryChanged = true;

        return handle;

    }

    AssetHandle EditorAssetManager::GetOrImportAsset(const std::filesystem::path& filepath, const std::string& name)
    {
        auto it = m_pathToHandle.find(AssetPathKey(filepath));
        if (it != m_pathToHandle.end())
        {
            return it->second;
        }

        RegistryWriteScope writeScope(*this);
        return ImportAsset(filepath, name);
    }

    bool EditorAssetManager::UnregisterAsset(AssetHandle handle)
    {
        auto it = m_assetRegistry.find(handle);
        if (it == m_assetRegistry.end())
        {
            return false;
        }

        // DeleteAsset also unloads a model's textures and materials. It has no case for
        // every type, so the asset itself is unloaded here.
        DeleteAsset(handle);
        m_loadedAssets.erase(handle);
        m_failedImports.erase(handle);

        const std::wstring key = AssetPathKey(it->second.FilePath);
        m_assetRegistry.erase(it);

        // If the path is registered again under another handle, lookups find that one.
        auto pathIt = m_pathToHandle.find(key);
        if (pathIt != m_pathToHandle.end() && pathIt->second == handle)
        {
            m_pathToHandle.erase(pathIt);
            for (const auto& [otherHandle, metadata] : m_assetRegistry)
            {
                if (AssetPathKey(metadata.FilePath) == key)
                {
                    m_pathToHandle[key] = otherHandle;
                    break;
                }
            }
        }

        m_registryChanged = true;
        if (m_importDepth == 0)
        {
            SerializeAssetRegistry();
        }

        return true;
    }

    const AssetMetadata& EditorAssetManager::GetMetadata(AssetHandle handle) const
    {
        static AssetMetadata s_nullMetadata;
        auto it = m_assetRegistry.find(handle);

        if (it == m_assetRegistry.end())
        {
            return s_nullMetadata;

        }
        return it->second;

    }

    const MeshAssetMetadata& EditorAssetManager::GetMeshMetadata(AssetHandle handle) const
    {

        static MeshAssetMetadata s_nullMetadata;
        auto it = m_meshAssetRegistry.find(handle);

        if (it == m_meshAssetRegistry.end())
        {
            return s_nullMetadata;

        }
        return it->second;

    }

    void EditorAssetManager::SetMeshMetadata(AssetHandle handle, const MeshAssetMetadata& metadata)
    {
        m_meshAssetRegistry[handle] = metadata;
    }

    AssetHandle EditorAssetManager::AddMemoryOnlyAsset(const Ref<Asset>& asset)
    {
        AssetHandle handle = AssetHandle::Generate();

        if (asset)
        {
            asset->m_handle = handle;
            m_loadedAssets[handle] = asset;
        }

        return handle;
    }

    std::vector<std::string> EditorAssetManager::GetLoadedAssetsNames()
    {
        std::vector<std::string> names;
        names.resize(m_loadedAssets.size());
        
        uint32_t i = 0;
        for (const auto& [k,v] : m_loadedAssets)
        {
            names[i++] = v->GetName();
        }

        return names;
    }

    const std::filesystem::path& EditorAssetManager::GetFilePath(AssetHandle handle) const
    {

        return GetMetadata(handle).FilePath;
        
    }

    bool EditorAssetManager::SerializeAssetRegistry()
    {
        // RegistryWriteScope's destructor calls this, so nothing may escape. Converting a
        // path that the system code page can't represent throws.
        try
        {
            const std::filesystem::path path = Project::GetAssetRegistryPath();

            if (m_registryUnreadable)
            {
                UG_CORE_ERROR("The asset registry wasn't saved: '{0}' couldn't be read when the project opened, and saving would replace it. Fix or delete the file, then open the project again.", path.string());
                return false;
            }

            YAML::Emitter out;

            out << YAML::BeginMap;		// Root
            out << YAML::Key << "AssetRegistry" << YAML::Value;
            out << YAML::BeginSeq;
            for (const auto& [handle, metadata] : m_assetRegistry)
            {
                out << YAML::BeginMap;
                out << YAML::Key << "Handle" << YAML::Value << handle;
                out << YAML::Key << "FilePath" << YAML::Value << metadata.FilePath.generic_string();
                out << YAML::Key << "Type" << YAML::Value << AssetTypeToString(metadata.Type);
                out << YAML::EndMap;
            }
            out << YAML::EndSeq;
            out << YAML::EndMap;		// Root

            if (!out.good())
            {
                UG_CORE_ERROR("Failed to save the asset registry '{0}': {1}", path.string(), out.GetLastError());
                return false;
            }

            std::string error;
            if (!FileSystem::WriteTextFile(path, out.c_str(), &error))
            {
                UG_CORE_ERROR("Failed to save the asset registry '{0}': {1}", path.string(), error);
                return false;
            }

            UG_CORE_TRACE("Saved the asset registry: {0} assets", m_assetRegistry.size());
            m_registryChanged = false;
            return true;
        }
        catch (const std::exception& e)
        {
            UG_CORE_ERROR("Failed to save the asset registry: {0}", e.what());
            return false;
        }
    }

    bool EditorAssetManager::DeserializeAssetRegistry()
    {

        auto path = Project::GetAssetRegistryPath();

        if (!std::filesystem::exists(path))
        {
            UG_CORE_WARN("EditorAssetManager::DeserializeAssetRegistry - Asset registry file does not exist, creating: {0}", path.string());
            FileSystem::CreateEmptyFile(path);
            return false;
        }

        // Every entry is read before any is used, so a file with one bad entry leaves the
        // registry empty instead of half read.
        std::vector<std::pair<AssetHandle, AssetMetadata>> entries;
        try
        {
            const YAML::Node data = YAML::LoadFile(path.string());

            // A new project's registry file is empty.
            if (data.IsNull())
            {
                return false;
            }

            const YAML::Node registryNode = data["AssetRegistry"];
            if (!registryNode || !(registryNode.IsSequence() || registryNode.IsNull()))
            {
                UG_CORE_ERROR("Couldn't read the asset registry '{0}': it has no AssetRegistry list. The file won't be saved over.", path.string());
                m_registryUnreadable = true;
                return false;
            }

            for (const YAML::Node& node : registryNode)
            {
                AssetMetadata metadata;
                metadata.FilePath = NormalizedAssetPath(node["FilePath"].as<std::string>());
                metadata.Type = AssetTypeFromString(node["Type"].as<std::string>());
                entries.emplace_back(AssetHandle(node["Handle"].as<uint64_t>()), std::move(metadata));
            }
        }
        // Also catches YAML::BadFile: the file can exist and still be unreadable.
        catch (const YAML::Exception& e)
        {
            UG_CORE_ERROR("Couldn't read the asset registry '{0}': {1}. The file won't be saved over.", path.string(), e.what());
            m_registryUnreadable = true;
            return false;
        }

        for (auto& [handle, metadata] : entries)
        {
            if (m_assetRegistry.count(handle))
            {
                UG_CORE_WARN("The asset registry lists handle {0} twice. Only its first entry, '{1}', is used.", (uint64_t)handle, m_assetRegistry.at(handle).FilePath.string());
                continue;
            }

            const auto [pathIt, inserted] = m_pathToHandle.emplace(AssetPathKey(metadata.FilePath), handle);
            if (!inserted)
            {
                UG_CORE_WARN("'{0}' is registered twice, as {1} and {2}. Both handles work; looking the file up by path gives {1}.", metadata.FilePath.string(), (uint64_t)pathIt->second, (uint64_t)handle);
            }

            std::error_code ec;
            if (!std::filesystem::exists(Project::GetAssetFileSystemPath(metadata.FilePath), ec))
            {
                metadata.Missing = true;
                UG_CORE_WARN("The file of registered asset {0}, '{1}', doesn't exist. The content browser can remove it from the registry.", (uint64_t)handle, metadata.FilePath.string());
            }

            m_assetRegistry[handle] = std::move(metadata);
        }

        m_registryUnreadable = false;
        return true;

    }

    void EditorAssetManager::DeleteAsset(AssetHandle handle)
    {

        switch (GetAssetType(handle))
        {
        case AssetType::Texture2D:
            DeleteTexture(handle);
            break;
        case AssetType::Material:
            DeleteMaterial(handle);
            break;
        case AssetType::Mesh:
            DeleteModel(handle);
            break;
        case AssetType::Scene:
			DeleteScene(handle);
            break;
        case AssetType::None:
            break;
        default:
            break;
        }

    }

    void EditorAssetManager::DeleteModel(AssetHandle handle)
    {
        auto meshIt = m_meshAssetRegistry.find(handle);
        if (meshIt != m_meshAssetRegistry.end())
        {
            // Erased first, so IsDependencyOfAnyModel doesn't count this model.
            std::vector<AssetHandle> dependencies = meshIt->second.Dependencies;
            m_meshAssetRegistry.erase(meshIt);

            for (AssetHandle dependency : dependencies)
            {
                if (IsDependencyOfAnyModel(dependency))
                    continue;   // another model still needs it

                DeleteAsset(dependency);
            }
        }

        // Unload only. The registry entry stays, so the handle remains valid.
        m_loadedAssets.erase(handle);

    }

    void EditorAssetManager::DeleteTexture(AssetHandle handle)
    {
        m_loadedAssets.erase(handle);
    }

    void EditorAssetManager::DeleteMaterial(AssetHandle handle)
    {
        m_loadedAssets.erase(handle);
    }

    void EditorAssetManager::DeleteScene(AssetHandle handle)
    {
        // Unload only. The registry entry stays, so the handle remains valid.

		m_loadedAssets.erase(handle);
		m_failedImports.erase(handle);

    }

    bool EditorAssetManager::IsDependencyOfAnyModel(AssetHandle dependency) const
    {
        for (const auto& [modelHandle, meshMetadata] : m_meshAssetRegistry)
        {
            if (std::find(meshMetadata.Dependencies.begin(), meshMetadata.Dependencies.end(), dependency)
                != meshMetadata.Dependencies.end())
                return true;
        }
        return false;
    }

    

}