#include <ugpch.h>
#include "OpenGLShaderCompiler.h"

#include <shaderc/shaderc.hpp>
#include <spirv_cross/spirv_glsl.hpp>
#include <vulkan/vulkan_core.h>

#include "Uge/Core/FileSystem.h"

namespace Uge
{
	namespace
	{
		// Raise this after changing an option in CompileToSPIRV or CrossCompileToGLSL. It is
		// part of the hash in the cache's file names, so the old files are no longer found.
		constexpr uint32_t s_cacheVersion = 1;

		shaderc_shader_kind ToShaderCKind(ShaderStage stage)
		{
			switch (stage)
			{
				case ShaderStage::Vertex:   return shaderc_glsl_vertex_shader;
				case ShaderStage::Fragment: return shaderc_glsl_fragment_shader;
			}
			UG_CORE_ASSERT(false, "Unknown shader stage!");
			return shaderc_glsl_vertex_shader;
		}

		const char* StageExtension(ShaderStage stage)
		{
			switch (stage)
			{
				case ShaderStage::Vertex:   return ".vert";
				case ShaderStage::Fragment: return ".frag";
			}
			UG_CORE_ASSERT(false, "Unknown shader stage!");
			return "";
		}

		const char* StageName(ShaderStage stage)
		{
			return stage == ShaderStage::Vertex ? "vertex" : "fragment";
		}

		// 64-bit FNV-1a. The value ends up in file names, so it can't come from std::hash,
		// whose result may differ between standard libraries.
		uint64_t Hash(std::string_view text)
		{
			uint64_t hash = 14695981039346656037ull;
			for (char c : text)
			{
				hash ^= (uint8_t)c;
				hash *= 1099511628211ull;
			}
			return hash;
		}

		bool CompileToSPIRV(const std::string& filePath, ShaderStage stage, const std::string& source, std::vector<uint32_t>& spirv)
		{
			// Shared by all compiles: a new compiler first sets up the built-in GLSL symbols, which
			// takes longer than compiling a shader.
			static shaderc::Compiler s_compiler;

			shaderc::CompileOptions options;
			// Vulkan 1.0 and SPIR-V 1.0, which SPIRV-Cross translates reliably, discard included.
			options.SetTargetEnvironment(shaderc_target_env_vulkan, shaderc_env_version_vulkan_1_0);
			options.SetTargetSpirv(shaderc_spirv_version_1_0);
			options.SetOptimizationLevel(shaderc_optimization_level_performance);

			shaderc::SpvCompilationResult module = s_compiler.CompileGlslToSpv(source, ToShaderCKind(stage), filePath.c_str(), options);
			if (module.GetCompilationStatus() != shaderc_compilation_status_success)
			{
				UG_CORE_ERROR("Shader compilation failed ({0}, {1} stage):\n{2}", filePath, StageName(stage), module.GetErrorMessage());
				return false;
			}

			spirv.assign(module.cbegin(), module.cend());
			return true;
		}

		bool CrossCompileToGLSL(const std::string& filePath, ShaderStage stage, const std::vector<uint32_t>& spirv, std::string& glsl)
		{
			try
			{
				spirv_cross::CompilerGLSL glslCompiler(spirv);
				spirv_cross::CompilerGLSL::Options glslOptions = glslCompiler.get_common_options();
				glslOptions.version = 450;
				glslOptions.es = false;
				glslCompiler.set_common_options(glslOptions);

				glsl = glslCompiler.compile();
				return true;
			}
			catch (const spirv_cross::CompilerError& e)
			{
				UG_CORE_ERROR("SPIRV-Cross failed to translate {0} ({1} stage): {2}", filePath, StageName(stage), e.what());
				return false;
			}
		}

		// False unless both files are there and begin the way SPIR-V and GLSL do.
		bool ReadCache(const std::filesystem::path& spirvPath, const std::filesystem::path& glslPath, CompiledShaderStage& compiled)
		{
			ScopedBuffer spirv(FileSystem::ReadFileBinary(spirvPath));
			ScopedBuffer glsl(FileSystem::ReadFileBinary(glslPath));

			if (!glsl || !spirv || spirv.Size() % sizeof(uint32_t) != 0 || *spirv.As<uint32_t>() != spv::MagicNumber)
			{
				return false;
			}

			compiled.SPIRV.assign(spirv.As<uint32_t>(), spirv.As<uint32_t>() + spirv.Size() / sizeof(uint32_t));
			compiled.GLSL.assign(glsl.As<char>(), (size_t)glsl.Size());
			return compiled.GLSL.compare(0, 8, "#version") == 0;
		}

		// A failure costs only time: the stage is compiled again on the next start.
		void WriteCache(const std::filesystem::path& spirvPath, const std::filesystem::path& glslPath, const CompiledShaderStage& compiled)
		{
			// Without the folder, the write below fails and gives the reason.
			std::error_code ec;
			std::filesystem::create_directories(spirvPath.parent_path(), ec);

			std::string error;
			if (!FileSystem::WriteBinaryFile(spirvPath, compiled.SPIRV.data(), compiled.SPIRV.size() * sizeof(uint32_t), &error)
				|| !FileSystem::WriteBinaryFile(glslPath, compiled.GLSL.data(), compiled.GLSL.size(), &error))
			{
				UG_CORE_WARN("Could not cache a compiled shader: {0}", error);
			}
		}
	}

	std::optional<CompiledShaderStage> OpenGLShaderCompiler::Compile(const std::filesystem::path& filePath, ShaderStage stage,
		const std::string& source, const std::filesystem::path& cacheDirectory)
	{
		UG_PROFILE_FUNCTION();

		CompiledShaderStage compiled;
		std::filesystem::path spirvPath;
		std::filesystem::path glslPath;

		const bool useCache = !cacheDirectory.empty();
		if (useCache)
		{
			const uint64_t hash = Hash(fmt::format("{} {} {}", s_cacheVersion, (uint32_t)VK_HEADER_VERSION_COMPLETE, source));
			const std::string fileName = fmt::format("{}-{:016x}{}", filePath.stem().string(), hash, StageExtension(stage));
			spirvPath = cacheDirectory / (fileName + ".spv");
			glslPath = cacheDirectory / (fileName + ".glsl");

			if (ReadCache(spirvPath, glslPath, compiled))
			{
				return compiled;
			}
		}

		if (!CompileToSPIRV(filePath.string(), stage, source, compiled.SPIRV)
			|| !CrossCompileToGLSL(filePath.string(), stage, compiled.SPIRV, compiled.GLSL))
		{
			return std::nullopt;
		}

		if (useCache)
		{
			WriteCache(spirvPath, glslPath, compiled);
		}

		return compiled;
	}

}
