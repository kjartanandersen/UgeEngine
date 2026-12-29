/**
 * @file FileSystemTests.cpp
 * @brief Tests for Uge::FileSystem.
 */

#include <ugpch.h>

#include "Uge/Core/FileSystem.h"
#include "Uge/Core/UUID.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

TEST(FileSystemTest, WriteBinaryFileKeepsEveryByte)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path()
		/ ("uge-tests-" + std::to_string((uint64_t)Uge::UUID::Generate()) + ".bin");
	std::ofstream(path) << "an older and longer version of the file";

	// Text mode would write a carriage return before the line feed.
	const std::string bytes("a\nb\r\nc\0d\x1a", 9);
	std::string error;
	EXPECT_TRUE(Uge::FileSystem::WriteBinaryFile(path, bytes.data(), bytes.size(), &error)) << error;

	std::ifstream in(path, std::ios::binary);
	EXPECT_EQ(std::string(std::istreambuf_iterator<char>(in), {}), bytes);
	in.close();

	EXPECT_FALSE(std::filesystem::exists(path.string() + ".tmp"));
	std::filesystem::remove(path);
}
