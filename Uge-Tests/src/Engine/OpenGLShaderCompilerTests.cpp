/**
 * @file OpenGLShaderCompilerTests.cpp
 * @brief Tests for Uge::OpenGLShaderCompiler and its cache, without a GPU.
 */

#include <ugpch.h>

#include "Platform/OpenGL/OpenGLShaderCompiler.h"
#include "Uge/Core/UUID.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>

using Uge::CompiledShaderStage;
using Uge::OpenGLShaderCompiler;
using Uge::ShaderStage;

namespace
{
	/** @brief A fragment stage that writes one value. */
	std::string FragmentSource(const std::string& value)
	{
		return "#version 450 core\n"
			"layout(location = 0) out vec4 o_Color;\n"
			"void main() { o_Color = vec4(" + value + "); }\n";
	}

	/** @brief A stage that compiles as a vertex and as a fragment stage. */
	const std::string s_emptyStage = "#version 450 core\nvoid main() {}\n";

	/** @brief Gives each test a cache folder of its own, which doesn't exist yet. */
	class OpenGLShaderCompilerTest : public testing::Test
	{
	protected:
		void SetUp() override
		{
			m_root = std::filesystem::temp_directory_path()
				/ ("uge-tests-" + std::to_string((uint64_t)Uge::UUID::Generate()));
			std::filesystem::create_directories(m_root);
			m_cache = m_root / "cache" / "opengl";
		}

		void TearDown() override
		{
			std::error_code error;
			std::filesystem::remove_all(m_root, error);
		}

		/** @brief The cache files and their contents, by file name. */
		std::map<std::string, std::string> CacheFiles() const
		{
			std::map<std::string, std::string> files;
			if (std::filesystem::exists(m_cache))
			{
				for (const auto& entry : std::filesystem::directory_iterator(m_cache))
				{
					std::ifstream in(entry.path(), std::ios::binary);
					files[entry.path().filename().string()] = std::string(std::istreambuf_iterator<char>(in), {});
				}
			}
			return files;
		}

		/** @brief The only cache file with an extension. */
		std::filesystem::path CacheFile(const std::string& extension) const
		{
			std::filesystem::path found;
			for (const auto& entry : std::filesystem::directory_iterator(m_cache))
			{
				if (entry.path().extension() == extension)
				{
					EXPECT_TRUE(found.empty()) << "more than one " << extension << " file";
					found = entry.path();
				}
			}
			return found;
		}

		/** @brief Writes a shader file into the test's folder. */
		std::filesystem::path WriteShader(const std::string& contents) const
		{
			const std::filesystem::path path = m_root / "Test.glsl";
			Overwrite(path, contents);
			return path;
		}

		static void Overwrite(const std::filesystem::path& path, const std::string& contents)
		{
			std::ofstream(path, std::ios::binary) << contents;
		}

		std::filesystem::path m_root;
		std::filesystem::path m_cache;
	};
}

TEST_F(OpenGLShaderCompilerTest, SplitsAFileIntoItsStages)
{
	const auto stages = OpenGLShaderCompiler::ReadStages(WriteShader(
		"// a comment\r\n#type vertex\r\n#version 450 core\r\nvoid main() {}\r\n\r\n"
		"#type fragment\r\n\r\n#version 450 core\r\nvoid main() { }"));

	ASSERT_EQ(stages.size(), 2u);
	EXPECT_EQ(stages.at(ShaderStage::Vertex), "#version 450 core\r\nvoid main() {}\r\n\r\n");
	EXPECT_EQ(stages.at(ShaderStage::Fragment), "#version 450 core\r\nvoid main() { }");
}

TEST_F(OpenGLShaderCompilerTest, AcceptsPixelAndSpacesAfterTheStageName)
{
	const auto stages = OpenGLShaderCompiler::ReadStages(WriteShader("#type  pixel \t\nvoid main() {}\n"));

	ASSERT_EQ(stages.size(), 1u);
	EXPECT_EQ(stages.at(ShaderStage::Fragment), "void main() {}\n");
}

TEST_F(OpenGLShaderCompilerTest, AFileWithoutUsableStagesGivesNone)
{
	EXPECT_TRUE(OpenGLShaderCompiler::ReadStages(m_root / "missing.glsl").empty());
	EXPECT_TRUE(OpenGLShaderCompiler::ReadStages(WriteShader("")).empty());
	EXPECT_TRUE(OpenGLShaderCompiler::ReadStages(WriteShader("void main() {}\n")).empty());
	EXPECT_TRUE(OpenGLShaderCompiler::ReadStages(WriteShader("#type vertex\nvoid main() {}\n#type geometry\nvoid main() {}\n")).empty());
	EXPECT_TRUE(OpenGLShaderCompiler::ReadStages(WriteShader("#type")).empty());
}

#ifdef UG_DIST

// Dist has no compiler, so these write the cache files themselves.

TEST_F(OpenGLShaderCompilerTest, DistReadsTheTranslatedGLSL)
{
	const std::string source = FragmentSource("0.25");
	const std::filesystem::path cached = OpenGLShaderCompiler::GetCachePath("Test.glsl", ShaderStage::Fragment, source, m_cache);
	std::filesystem::create_directories(m_cache);
	Overwrite(cached, "#version 450\n// translated\n");

	const auto compiled = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache);

	ASSERT_TRUE(compiled.has_value());
	EXPECT_EQ(compiled->GLSL, "#version 450\n// translated\n");
	EXPECT_TRUE(compiled->SPIRV.empty());
}

TEST_F(OpenGLShaderCompilerTest, DistReturnsNothingForAStageThatIsNotCached)
{
	const std::string source = FragmentSource("0.25");
	EXPECT_FALSE(OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache));
	EXPECT_FALSE(OpenGLShaderCompiler::Compile("Named", ShaderStage::Fragment, source, {}));
	EXPECT_FALSE(std::filesystem::exists(m_cache));

	// Another version of the source, and a damaged file.
	std::filesystem::create_directories(m_cache);
	Overwrite(OpenGLShaderCompiler::GetCachePath("Test.glsl", ShaderStage::Fragment, FragmentSource("0.75"), m_cache), "#version 450\n");
	EXPECT_FALSE(OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache));
	Overwrite(OpenGLShaderCompiler::GetCachePath("Test.glsl", ShaderStage::Fragment, source, m_cache), std::string(64, '\0'));
	EXPECT_FALSE(OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache));
}

#else

TEST_F(OpenGLShaderCompilerTest, TranslatesAStageWithoutACache)
{
	const auto compiled = OpenGLShaderCompiler::Compile("Named", ShaderStage::Fragment, FragmentSource("0.25"), {});

	ASSERT_TRUE(compiled.has_value());
	ASSERT_FALSE(compiled->SPIRV.empty());
	EXPECT_EQ(compiled->SPIRV[0], 0x07230203u);
	EXPECT_EQ(compiled->GLSL.rfind("#version 450", 0), 0u);
	EXPECT_NE(compiled->GLSL.find("0.25"), std::string::npos);
}

TEST_F(OpenGLShaderCompilerTest, WritesTwoFilesPerStage)
{
	ASSERT_TRUE(OpenGLShaderCompiler::Compile("shaders/Empty.glsl", ShaderStage::Vertex, s_emptyStage, m_cache));
	ASSERT_TRUE(OpenGLShaderCompiler::Compile("shaders/Empty.glsl", ShaderStage::Fragment, s_emptyStage, m_cache));

	std::vector<std::string> endings;
	for (const auto& [name, contents] : CacheFiles())
	{
		EXPECT_EQ(name.rfind("Empty-", 0), 0u) << name;
		// "Empty-" and 16 hexadecimal digits come before the ending.
		endings.push_back(name.substr(22));
	}
	std::sort(endings.begin(), endings.end());
	EXPECT_EQ(endings, (std::vector<std::string>{ ".frag.glsl", ".frag.spv", ".vert.glsl", ".vert.spv" }));
}

TEST_F(OpenGLShaderCompilerTest, ReadsAStageItHasCached)
{
	const std::string source = FragmentSource("0.25");
	const auto first = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache);
	ASSERT_TRUE(first.has_value());

	// Only the cache file has this line, so the result shows where it came from.
	const std::string marked = first->GLSL + "// from the cache\n";
	Overwrite(CacheFile(".glsl"), marked);

	const auto second = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache);
	ASSERT_TRUE(second.has_value());
	EXPECT_EQ(second->GLSL, marked);
	EXPECT_EQ(second->SPIRV, first->SPIRV);
}

TEST_F(OpenGLShaderCompilerTest, CompilesAChangedSourceWhateverTheFileTimesAre)
{
	const auto before = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, FragmentSource("0.25"), m_cache);
	ASSERT_TRUE(before.has_value());

	const auto later = std::filesystem::file_time_type::clock::now() + std::chrono::hours(1);
	for (const auto& entry : std::filesystem::directory_iterator(m_cache))
	{
		std::filesystem::last_write_time(entry.path(), later);
	}

	const auto after = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, FragmentSource("0.75"), m_cache);
	ASSERT_TRUE(after.has_value());
	EXPECT_NE(after->GLSL.find("0.75"), std::string::npos);
	EXPECT_EQ(CacheFiles().size(), 4u);

	const auto restored = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, FragmentSource("0.25"), m_cache);
	ASSERT_TRUE(restored.has_value());
	EXPECT_EQ(restored->GLSL, before->GLSL);
	EXPECT_EQ(CacheFiles().size(), 4u);
}

TEST_F(OpenGLShaderCompilerTest, KeepsFilesOfTheSameNameApart)
{
	ASSERT_TRUE(OpenGLShaderCompiler::Compile("a/Same.glsl", ShaderStage::Fragment, FragmentSource("0.25"), m_cache));
	ASSERT_TRUE(OpenGLShaderCompiler::Compile("b/Same.glsl", ShaderStage::Fragment, FragmentSource("0.75"), m_cache));

	const auto a = OpenGLShaderCompiler::Compile("a/Same.glsl", ShaderStage::Fragment, FragmentSource("0.25"), m_cache);
	const auto b = OpenGLShaderCompiler::Compile("b/Same.glsl", ShaderStage::Fragment, FragmentSource("0.75"), m_cache);

	ASSERT_TRUE(a.has_value() && b.has_value());
	EXPECT_NE(a->GLSL.find("0.25"), std::string::npos);
	EXPECT_NE(b->GLSL.find("0.75"), std::string::npos);
	EXPECT_EQ(CacheFiles().size(), 4u);
}

TEST_F(OpenGLShaderCompilerTest, ReturnsNothingAndCachesNothingForASyntaxError)
{
	EXPECT_FALSE(OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, FragmentSource("missing"), m_cache));
	EXPECT_FALSE(OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, "", m_cache));

	EXPECT_TRUE(CacheFiles().empty());
}

TEST_F(OpenGLShaderCompilerTest, ReplacesDamagedCacheFiles)
{
	const std::string source = FragmentSource("0.25");
	const auto first = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache);
	ASSERT_TRUE(first.has_value());

	const std::filesystem::path spirv = CacheFile(".spv");
	const std::filesystem::path glsl = CacheFile(".glsl");
	const std::map<std::string, std::string> files = CacheFiles();

	const auto expectReplaced = [&](const char* damage)
	{
		SCOPED_TRACE(damage);
		const auto compiled = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, source, m_cache);
		ASSERT_TRUE(compiled.has_value());
		EXPECT_EQ(compiled->SPIRV, first->SPIRV);
		EXPECT_EQ(compiled->GLSL, first->GLSL);
		EXPECT_EQ(CacheFiles(), files);
	};

	Overwrite(spirv, "");
	expectReplaced("empty SPIR-V");
	Overwrite(spirv, files.at(spirv.filename().string()).substr(0, 6));
	expectReplaced("cut off SPIR-V");
	Overwrite(spirv, std::string(64, '\0'));
	expectReplaced("zeros in place of SPIR-V");
	Overwrite(glsl, std::string(64, '\0'));
	expectReplaced("zeros in place of GLSL");
	std::filesystem::remove(glsl);
	expectReplaced("no GLSL");
}

TEST_F(OpenGLShaderCompilerTest, CompilesWhenTheCacheCannotBeWritten)
{
	// A file where the folder should be.
	std::filesystem::create_directories(m_cache.parent_path());
	Overwrite(m_cache, "in the way");

	const auto compiled = OpenGLShaderCompiler::Compile("Test.glsl", ShaderStage::Fragment, FragmentSource("0.25"), m_cache);

	ASSERT_TRUE(compiled.has_value());
	EXPECT_NE(compiled->GLSL.find("0.25"), std::string::npos);
}

TEST_F(OpenGLShaderCompilerTest, GetCachePathNamesTheFileCompileWrites)
{
	const std::string source = FragmentSource("0.25");
	const std::filesystem::path cached = OpenGLShaderCompiler::GetCachePath("shaders/Test.glsl", ShaderStage::Fragment, source, m_cache);
	EXPECT_FALSE(std::filesystem::exists(cached));

	ASSERT_TRUE(OpenGLShaderCompiler::Compile("shaders/Test.glsl", ShaderStage::Fragment, source, m_cache));
	EXPECT_EQ(cached, CacheFile(".glsl"));
}

#endif
