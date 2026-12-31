/**
 * @file MeshImporterTests.cpp
 * @brief Tests for the material import of Uge::MeshImporter, without a GPU.
 */

#include <ugpch.h>

#include "Uge/Asset/AssetManager.h"
#include "Uge/Asset/MeshImporter.h"
#include "Uge/Project/Project.h"
#include "Uge/Renderer/Material.h"

#include "TestSupport/TempProject.h"

#include <assimp/Importer.hpp>
#include <assimp/material.h>
#include <assimp/scene.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <memory>

namespace
{

	using namespace Uge;

	/** @brief Makes the material import public. */
	class ProbeImporter : public MeshImporter
	{
	public:
		using MeshImporter::ImportMaterialData;
	};

	/**
	 * @brief A project with two registered textures. Loading them would need a GPU, but the
	 * import only asks for the handle of a file that is registered already.
	 */
	class MeshImporterTest : public testing::Test
	{
	protected:
		static constexpr uint64_t Occlusion = 11; ///< Handle of `occlusion.png`.
		static constexpr uint64_t Color = 12; ///< Handle of `color.png`.

		void SetUp() override
		{
			m_project.WriteAssetFile("occlusion.png", "");
			m_project.WriteAssetFile("color.png", "");
			m_project.WriteAssetFile("AssetRegistry.ugreg",
				"AssetRegistry:\n"
				"  - Handle: 11\n    FilePath: occlusion.png\n    Type: AssetType::Texture2D\n"
				"  - Handle: 12\n    FilePath: color.png\n    Type: AssetType::Texture2D\n");
			ASSERT_TRUE(Project::Load(m_project.ProjectFile()));
		}

		/** @brief Imports the materials of a scene, as if read from @p fileName, and returns the first. */
		Ref<Material> ImportFirstMaterial(const aiScene& scene, const std::string& fileName)
		{
			const MeshAssetMetadata metadata =
				ProbeImporter::ImportMaterialData(m_project.AssetDirectory() / fileName, &scene);
			return metadata.MaterialHandles.empty() ? nullptr
				: AssetManager::GetAsset<Material>(metadata.MaterialHandles[0]);
		}

		UgeTests::TempProject m_project;
	};

	/** @brief A scene with one material. */
	std::unique_ptr<aiScene> SceneWithMaterial()
	{
		auto scene = std::make_unique<aiScene>();
		scene->mNumMaterials = 1;
		scene->mMaterials = new aiMaterial*[1] { new aiMaterial() };
		return scene;
	}

	/** @brief Gives a scene's first material a texture. */
	void AddTexture(aiScene& scene, aiTextureType type, const char* path)
	{
		const aiString value(path);
		scene.mMaterials[0]->AddProperty(&value, AI_MATKEY_TEXTURE(type, 0));
	}

}

TEST_F(MeshImporterTest, ReadsTheOcclusionTextureOfAGltfFile)
{
	// The second material's occlusion texture needs the second UV set.
	const std::filesystem::path file = m_project.WriteAssetFile("model.gltf", R"({
		"asset": { "version": "2.0" },
		"scene": 0,
		"scenes": [ { "nodes": [ 0 ] } ],
		"nodes": [ { "mesh": 0 } ],
		"meshes": [ { "primitives": [
			{ "attributes": { "POSITION": 0 }, "material": 0 },
			{ "attributes": { "POSITION": 0 }, "material": 1 } ] } ],
		"materials": [
			{ "occlusionTexture": { "index": 0 }, "pbrMetallicRoughness": { "baseColorTexture": { "index": 1 } } },
			{ "occlusionTexture": { "index": 0, "texCoord": 1 }, "pbrMetallicRoughness": { "baseColorTexture": { "index": 1 } } } ],
		"textures": [ { "source": 0 }, { "source": 1 } ],
		"images": [ { "uri": "occlusion.png" }, { "uri": "color.png" } ],
		"accessors": [ { "bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
			"min": [ 0, 0, 0 ], "max": [ 1, 1, 0 ] } ],
		"bufferViews": [ { "buffer": 0, "byteLength": 36 } ],
		"buffers": [ { "byteLength": 36,
			"uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAAgD8AAAAA" } ]
	})");

	Assimp::Importer importer;
	const aiScene* scene = importer.ReadFile(file.string(), 0);
	ASSERT_NE(scene, nullptr) << importer.GetErrorString();

	const MeshAssetMetadata metadata = ProbeImporter::ImportMaterialData(file, scene);
	ASSERT_GE(metadata.MaterialHandles.size(), 2u);

	const Ref<Material> material = AssetManager::GetAsset<Material>(metadata.MaterialHandles[0]);
	ASSERT_NE(material, nullptr);
	EXPECT_EQ((uint64_t)material->GetAmbientOcclusionMap(), Occlusion);
	EXPECT_EQ((uint64_t)material->GetAlbedoMap(), Color);

	const Ref<Material> otherUVSet = AssetManager::GetAsset<Material>(metadata.MaterialHandles[1]);
	ASSERT_NE(otherUVSet, nullptr);
	EXPECT_EQ((uint64_t)otherUVSet->GetAmbientOcclusionMap(), 0u);
	EXPECT_EQ((uint64_t)otherUVSet->GetAlbedoMap(), Color);
}

TEST_F(MeshImporterTest, ReadsTheOcclusionTextureOfAnFbxFile)
{
	const std::unique_ptr<aiScene> scene = SceneWithMaterial();
	AddTexture(*scene, aiTextureType_AMBIENT_OCCLUSION, "occlusion.png");

	const Ref<Material> material = ImportFirstMaterial(*scene, "model.fbx");
	ASSERT_NE(material, nullptr);
	EXPECT_EQ((uint64_t)material->GetAmbientOcclusionMap(), Occlusion);
}

TEST_F(MeshImporterTest, DoesNotUseAColladaAmbientColorAsOcclusion)
{
	// assimp gives the ambient colour texture of a Collada file as the light map.
	const std::unique_ptr<aiScene> scene = SceneWithMaterial();
	AddTexture(*scene, aiTextureType_LIGHTMAP, "color.png");
	AddTexture(*scene, aiTextureType_DIFFUSE, "color.png");

	const Ref<Material> material = ImportFirstMaterial(*scene, "model.dae");
	ASSERT_NE(material, nullptr);
	EXPECT_EQ((uint64_t)material->GetAmbientOcclusionMap(), 0u);
	EXPECT_EQ((uint64_t)material->GetAlbedoMap(), Color);
}
