#include <ugpch.h>

#include "Asset.h"

#include <cwctype>
#include <unordered_map>

namespace Uge
{
    std::string_view AssetTypeToString(AssetType type)
    {

        switch (type)
        {
            case Uge::AssetType::None:
            {
                return "AssetType::None";
                
            }
            case Uge::AssetType::Scene:
            {

                return "AssetType::Scene";
            }
            case Uge::AssetType::Texture2D:
            {

                return "AssetType::Texture2D";
            }
            case Uge::AssetType::Mesh:
            {

                return "AssetType::Mesh";
            }
            case Uge::AssetType::Material:
            {
                return "AssetType::Material";
            }
            case Uge::AssetType::Environment:
            {
                return "AssetType::Environment";
            }

        }

        return "AssetType::<Invalid>";

    }

    AssetType AssetTypeFromString(std::string_view type)
    {

        if (type == "AssetType::None")
        {
            return AssetType::None;
        }
        if (type == "AssetType::Scene")
        {
            return AssetType::Scene;
        }
        if (type == "AssetType::Texture2D")
        {
            return AssetType::Texture2D;
        }
        if (type == "AssetType::Mesh")
        {
            return AssetType::Mesh;
        }
        if (type == "AssetType::Material")
        {
            return AssetType::Material;
        }
        if (type == "AssetType::Environment")
        {
            return AssetType::Environment;
        }

        return AssetType::None;

    }

    AssetType AssetTypeFromExtension(const std::filesystem::path& path)
    {
        // Each format is one the importers can read: stb_image for images, and for models
        // the assimp importers the build compiles in (premake/thirdparty/assimp turns off
        // the rest, .3ds, .blend and .stl among them).
        static const std::unordered_map<std::wstring, AssetType> s_extensionTypes = {
            { L".png",  AssetType::Texture2D },
            { L".jpg",  AssetType::Texture2D },
            { L".jpeg", AssetType::Texture2D },
            { L".tga",  AssetType::Texture2D },
            { L".bmp",  AssetType::Texture2D },
            { L".psd",  AssetType::Texture2D },

            { L".uge",  AssetType::Scene },

            { L".obj",  AssetType::Mesh },
            { L".fbx",  AssetType::Mesh },
            { L".gltf", AssetType::Mesh },
            { L".glb",  AssetType::Mesh },
            { L".dae",  AssetType::Mesh },
            { L".ply",  AssetType::Mesh },

            { L".hdr",  AssetType::Environment }
        };

        std::wstring extension = path.extension().wstring();
        for (wchar_t& c : extension)
        {
            c = (wchar_t)std::towlower(c);
        }

        auto it = s_extensionTypes.find(extension);
        return it != s_extensionTypes.end() ? it->second : AssetType::None;
    }
}