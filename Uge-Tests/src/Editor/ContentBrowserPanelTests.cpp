/**
 * @file ContentBrowserPanelTests.cpp
 * @brief Tests for the content browser's asset tree.
 */

#include <ugpch.h>

#include "Panels/ContentBrowserPanel.h"

#include <gtest/gtest.h>

#include <initializer_list>
#include <utility>

using Uge::AssetHandle;
using Uge::AssetMetadata;
using Uge::AssetRegistry;
using Uge::AssetTree;
using Uge::AssetType;

namespace
{

	AssetRegistry MakeRegistry(std::initializer_list<std::pair<uint64_t, const char*>> entries)
	{
		AssetRegistry registry;
		for (const auto& [handle, path] : entries)
		{
			AssetMetadata metadata;
			metadata.FilePath = path;
			metadata.Type = AssetType::Texture2D;
			registry[AssetHandle(handle)] = metadata;
		}
		return registry;
	}

	// The index of a node's child. A missing child fails the test and gives the root.
	uint32_t Child(const AssetTree& tree, uint32_t parent, const char* name)
	{
		const auto& children = tree.GetNode(parent).Children;
		auto it = children.find(name);
		if (it == children.end())
		{
			ADD_FAILURE() << "No child named " << name;
			return AssetTree::Root;
		}
		return it->second;
	}

}

TEST(AssetTreeTest, FoldersComeFromTheRegisteredPaths)
{
	AssetTree tree;
	tree.Build(MakeRegistry({ { 1, "Textures/a.png" }, { 2, "Textures/Sub/b.png" }, { 3, "Level.uge" } }));

	EXPECT_EQ(tree.GetNode(AssetTree::Root).Children.size(), 2u);
	EXPECT_EQ((uint64_t)tree.GetNode(Child(tree, AssetTree::Root, "Level.uge")).Handle, 3ull);

	const uint32_t textures = Child(tree, AssetTree::Root, "Textures");
	EXPECT_TRUE(tree.GetNode(textures).IsDirectory());
	EXPECT_EQ((uint64_t)tree.GetNode(Child(tree, textures, "a.png")).Handle, 1ull);

	const uint32_t sub = Child(tree, textures, "Sub");
	EXPECT_TRUE(tree.GetNode(sub).IsDirectory());
	EXPECT_EQ((uint64_t)tree.GetNode(Child(tree, sub, "b.png")).Handle, 2ull);
}

TEST(AssetTreeTest, AFolderNamedLikeTheFileInsideItIsAFolder)
{
	AssetTree tree;
	tree.Build(MakeRegistry({ { 7, "Car.glb/Car.glb" } }));

	const uint32_t folder = Child(tree, AssetTree::Root, "Car.glb");
	EXPECT_TRUE(tree.GetNode(folder).IsDirectory());
	EXPECT_EQ((uint64_t)tree.GetNode(Child(tree, folder, "Car.glb")).Handle, 7ull);
}

TEST(AssetTreeTest, FindingAFolderStopsAtTheDeepestOneTheTreeHas)
{
	AssetTree tree;
	tree.Build(MakeRegistry({ { 1, "Textures/a.png" } }));
	const uint32_t textures = Child(tree, AssetTree::Root, "Textures");

	std::filesystem::path found;
	EXPECT_EQ(tree.FindFolder("Textures", found), textures);
	EXPECT_EQ(found.generic_string(), "Textures");

	// A folder with no registered asset in it, as the file view can open.
	EXPECT_EQ(tree.FindFolder("Textures/Empty/Deeper", found), textures);
	EXPECT_EQ(found.generic_string(), "Textures");

	// A file isn't a folder.
	EXPECT_EQ(tree.FindFolder("Textures/a.png", found), textures);
	EXPECT_EQ(found.generic_string(), "Textures");

	EXPECT_EQ(tree.FindFolder("", found), AssetTree::Root);
	EXPECT_TRUE(found.empty());
	EXPECT_EQ(tree.FindFolder("Models", found), AssetTree::Root);
	EXPECT_TRUE(found.empty());
}

TEST(AssetTreeTest, ARebuildDropsWhatIsNoLongerRegistered)
{
	AssetTree tree;
	tree.Build(MakeRegistry({ { 1, "Textures/a.png" }, { 2, "Scenes/Level.uge" } }));
	tree.Build(MakeRegistry({ { 2, "Scenes/Level.uge" } }));

	const auto& children = tree.GetNode(AssetTree::Root).Children;
	ASSERT_EQ(children.size(), 1u);
	EXPECT_EQ(children.begin()->first.generic_string(), "Scenes");
}

TEST(AssetTreeTest, APathRegisteredTwiceIsListedOnce)
{
	AssetTree tree;
	tree.Build(MakeRegistry({ { 1, "Textures/a.png" }, { 2, "Textures/a.png" } }));

	EXPECT_EQ(tree.GetNode(Child(tree, AssetTree::Root, "Textures")).Children.size(), 1u);
}

TEST(AssetTreeTest, APathOutsideTheAssetDirectoryIsLeftOut)
{
	AssetTree tree;
	tree.Build(MakeRegistry({ { 1, "../Elsewhere/a.png" }, { 2, "Textures/../b.png" } }));

	// "Textures/../b.png" is b.png in the asset directory.
	EXPECT_EQ(tree.GetNode(AssetTree::Root).Children.size(), 1u);
	EXPECT_EQ((uint64_t)tree.GetNode(Child(tree, AssetTree::Root, "b.png")).Handle, 2ull);
}
