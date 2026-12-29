/**
 * @file Main.cpp
 * @brief Translates an application's shaders into its shader cache.
 *
 * Usage: Uge-ShaderCompiler <folder> [--skip <file name>]...
 *
 * <folder> is the one the application runs from, with its shaders in `assets/shaders`. The
 * Dist engine can't compile shaders and only reads the cache, so building the solution in Dist
 * runs this for the editor. Stages that are already cached aren't compiled again.
 *
 * Exits with 1 if a shader doesn't compile or its cache files can't be written.
 */

#include <ugpch.h>

#include "Platform/OpenGL/OpenGLShaderCompiler.h"

#include <spdlog/sinks/stdout_sinks.h>

#include <filesystem>
#include <set>

using namespace Uge;

int main(int argc, char** argv)
{
	// Log::Init() would also empty logs/Uge.log, which belongs to the application.
	Log::GetCoreLogger() = spdlog::stdout_logger_mt("Uge-ShaderCompiler");
	Log::GetCoreLogger()->set_pattern("%v");

	std::filesystem::path folder;
	std::set<std::string> skipped;
	bool validArguments = argc >= 2;
	for (int i = 1; i < argc; i++)
	{
		const std::string argument = argv[i];
		if (argument == "--skip" && i + 1 < argc)
		{
			skipped.insert(argv[++i]);
		}
		else if (folder.empty() && argument.rfind("--", 0) != 0)
		{
			folder = argument;
		}
		else
		{
			validArguments = false;
		}
	}

	if (!validArguments || folder.empty())
	{
		UG_CORE_ERROR("Usage: Uge-ShaderCompiler <folder> [--skip <file name>]...");
		return 2;
	}

	// From here on, paths are relative to the folder, as they are in the application.
	const std::filesystem::path shaderDirectory = "assets/shaders";
	const std::filesystem::path cacheDirectory = OpenGLShaderCompiler::GetCacheDirectory();

	std::error_code ec;
	std::filesystem::current_path(folder, ec);
	if (ec || !std::filesystem::is_directory(shaderDirectory, ec))
	{
		UG_CORE_ERROR("{0} has no {1} folder", folder.string(), shaderDirectory.string());
		return 1;
	}

	int ready = 0;
	int failed = 0;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(shaderDirectory))
	{
		// With forward slashes, as the application writes its shaders' paths.
		const std::filesystem::path file = entry.path().generic_string();
		if (file.extension() != ".glsl" || skipped.count(file.filename().string()) != 0)
		{
			continue;
		}

		const std::map<ShaderStage, std::string> stages = OpenGLShaderCompiler::ReadStages(file);
		bool succeeded = !stages.empty();
		for (const auto& [stage, source] : stages)
		{
			// A cache that can't be written is only a warning to the compiler, so look for the file.
			succeeded &= OpenGLShaderCompiler::Compile(file, stage, source, cacheDirectory).has_value()
				&& std::filesystem::exists(OpenGLShaderCompiler::GetCachePath(file, stage, source, cacheDirectory), ec);
		}
		(succeeded ? ready : failed)++;
	}

	UG_CORE_INFO("{0} shaders are ready in {1}, {2} failed", ready, (folder / cacheDirectory).generic_string(), failed);
	return failed == 0 ? 0 : 1;
}
