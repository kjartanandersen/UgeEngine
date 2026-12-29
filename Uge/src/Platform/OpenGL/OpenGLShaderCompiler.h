/**
 * @file OpenGLShaderCompiler.h
 * @brief Translates shader stages into GLSL for the driver, and caches the results.
 * @ingroup group_platform
 */

#pragma once

#include <cstdint>
#include <filesystem>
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
		std::vector<uint32_t> SPIRV; ///< Vulkan SPIR-V.
		std::string GLSL;            ///< GLSL 450 made from the SPIR-V, for the driver.
	};

	/**
	 * @brief Translates shader stages. Needs no OpenGL context.
	 * @ingroup group_platform
	 *
	 * shaderc compiles the source to Vulkan SPIR-V, and SPIRV-Cross turns that into GLSL.
	 */
	class OpenGLShaderCompiler
	{

	public:
		/**
		 * @brief Translates one stage, or reads it from the cache.
		 * @param filePath The shader's file, or its name if it has none. Compile errors show
		 * it, and cache files start with its stem.
		 * @param stage The stage.
		 * @param source The stage's GLSL.
		 * @param cacheDirectory Folder for the cache files, created when needed. If empty, the
		 * cache is neither read nor written.
		 * @return The stage, or nothing if it doesn't compile. The reason is logged.
		 *
		 * A stage has two cache files, `<stem>-<hash>.vert.spv` and `<stem>-<hash>.vert.glsl`,
		 * or `.frag`. The hash covers the source, the compile options and the Vulkan SDK
		 * version, so a change to any of them gives new files. The old ones stay until someone
		 * deletes them.
		 */
		static std::optional<CompiledShaderStage> Compile(const std::filesystem::path& filePath, ShaderStage stage,
			const std::string& source, const std::filesystem::path& cacheDirectory);

	};

}
