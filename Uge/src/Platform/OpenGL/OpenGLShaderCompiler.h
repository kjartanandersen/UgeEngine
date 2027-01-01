/**
 * @file OpenGLShaderCompiler.h
 * @brief Reads shader files and translates their stages into GLSL for the driver.
 * @ingroup group_platform
 */

#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Uge
{

	/**
	 * @brief The stages a shader file can have.
	 * @ingroup group_platform
	 */
	enum class ShaderStage
	{
		Vertex,  ///< `#type vertex`.
		Fragment ///< `#type fragment` or `#type pixel`.
	};

	/**
	 * @brief A translated shader stage.
	 * @ingroup group_platform
	 */
	struct CompiledShaderStage
	{
		std::vector<uint32_t> SPIRV; ///< Vulkan SPIR-V. Empty in Dist.
		std::string GLSL;            ///< GLSL 450 made from the SPIR-V, for the driver.
	};

	/**
	 * @brief Translates shader stages. Needs no OpenGL context.
	 * @ingroup group_platform
	 *
	 * shaderc compiles the source to Vulkan SPIR-V, and SPIRV-Cross turns that into GLSL. The
	 * results are cached. Dist has neither library and only reads the cache, which the
	 * Uge-ShaderCompiler tool fills when the solution is built in Dist.
	 */
	class OpenGLShaderCompiler
	{

	public:
		/**
		 * @brief The cache folder of shaders that have a file, relative to the working directory.
		 * @return `assets/cache/shader/opengl`.
		 */
		static const char* GetCacheDirectory() { return "assets/cache/shader/opengl"; }

		/**
		 * @brief Reads a shader file and splits it into its stages.
		 * @param filePath The file. A stage starts at the line after its `#type`, and ends at
		 * the next `#type` or the end of the file.
		 * @return Each stage's GLSL. Empty if the file can't be read, has no stages or has an
		 * unknown `#type`. The reason is logged.
		 */
		static std::map<ShaderStage, std::string> ReadStages(const std::filesystem::path& filePath);

		/**
		 * @brief Translates one stage, or reads it from the cache.
		 * @param filePath The shader's file, or its name if it has none. Compile errors show
		 * it, and cache files start with its stem.
		 * @param stage The stage.
		 * @param source The stage's GLSL.
		 * @param cacheDirectory Folder for the cache files, created when needed. If empty, the
		 * cache is neither read nor written.
		 * @return The stage, or nothing if it doesn't compile or, in Dist, isn't in the cache.
		 * The reason is logged.
		 *
		 * A stage has two cache files, `<stem>-<hash>.vert.spv` and `<stem>-<hash>.vert.glsl`,
		 * or `.frag`. The hash covers the source, the compile options and the Vulkan SDK
		 * version, so a change to any of them gives new files. The old ones stay until someone
		 * deletes them. Dist needs only the `.glsl` files.
		 */
		static std::optional<CompiledShaderStage> Compile(const std::filesystem::path& filePath, ShaderStage stage,
			const std::string& source, const std::filesystem::path& cacheDirectory);

		/**
		 * @brief The cache file with a stage's translated GLSL. It may not exist.
		 * @param filePath The shader's file.
		 * @param stage The stage.
		 * @param source The stage's GLSL, as ReadStages() returns it.
		 * @param cacheDirectory Folder for the cache files.
		 * @return The file. The stage's SPIR-V is next to it, with the extension `.spv`.
		 */
		static std::filesystem::path GetCachePath(const std::filesystem::path& filePath, ShaderStage stage,
			const std::string& source, const std::filesystem::path& cacheDirectory);

	};

}
