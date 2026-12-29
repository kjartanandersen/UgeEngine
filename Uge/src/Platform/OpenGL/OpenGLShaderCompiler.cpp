#include <ugpch.h>
#include "OpenGLShaderCompiler.h"

#include <vulkan/vulkan_core.h>

// Dist doesn't link these two.
#ifndef UG_DIST
	#include <shaderc/shaderc.hpp>
	#include <spirv_cross/spirv_glsl.hpp>
#endif

#include "Uge/Core/FileSystem.h"

namespace Uge
{
	namespace
	{
		// Raise this after changing an option in CompileToSPIRV or CrossCompileToGLSL. It is
		// part of the hash in the cache's file names, so the old files are no longer found.
		constexpr uint32_t s_cacheVersion = 1;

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

#ifndef UG_DIST
		std::filesystem::path SpirvPath(std::filesystem::path glslPath)
		{
			return glslPath.replace_extension(".spv");
		}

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

		// A failure costs only time: the stage is compiled again on the next start.
		void WriteCache(const std::filesystem::path& glslPath, const CompiledShaderStage& compiled)
		{
			// Without the folder, the write below fails and gives the reason.
			std::error_code ec;
			std::filesystem::create_directories(glslPath.parent_path(), ec);

			std::string error;
			if (!FileSystem::WriteBinaryFile(SpirvPath(glslPath), compiled.SPIRV.data(), compiled.SPIRV.size() * sizeof(uint32_t), &error)
				|| !FileSystem::WriteBinaryFile(glslPath, compiled.GLSL.data(), compiled.GLSL.size(), &error))
			{
				UG_CORE_WARN("Could not cache a compiled shader: {0}", error);
			}
		}
#endif

		// False unless the files are there and begin the way GLSL and SPIR-V do.
		bool ReadCache(const std::filesystem::path& glslPath, CompiledShaderStage& compiled)
		{
			ScopedBuffer glsl(FileSystem::ReadFileBinary(glslPath));
			if (!glsl)
			{
				return false;
			}

			compiled.GLSL.assign(glsl.As<char>(), (size_t)glsl.Size());
			if (compiled.GLSL.compare(0, 8, "#version") != 0)
			{
				return false;
			}

			// Only OpenGLShader's reflection log uses the SPIR-V, and Dist doesn't have that log.
#ifndef UG_DIST
			ScopedBuffer spirv(FileSystem::ReadFileBinary(SpirvPath(glslPath)));
			if (!spirv || spirv.Size() % sizeof(uint32_t) != 0 || *spirv.As<uint32_t>() != spv::MagicNumber)
			{
				return false;
			}

			compiled.SPIRV.assign(spirv.As<uint32_t>(), spirv.As<uint32_t>() + spirv.Size() / sizeof(uint32_t));
#endif
			return true;
		}
	}

	std::map<ShaderStage, std::string> OpenGLShaderCompiler::ReadStages(const std::filesystem::path& filePath)
	{
		UG_PROFILE_FUNCTION();

		std::string source;
		{
			ScopedBuffer file(FileSystem::ReadFileBinary(filePath));
			if (!file)
			{
				UG_CORE_ERROR("Could not read the shader file {0}, or it is empty", filePath.string());
				return {};
			}
			source.assign(file.As<char>(), (size_t)file.Size());
		}

		const std::string token = "#type";
		std::map<ShaderStage, std::string> stages;

		size_t pos = source.find(token);
		while (pos != std::string::npos)
		{
			const size_t lineEnd = std::min(source.find_first_of("\r\n", pos), source.size());
			std::string type = source.substr(pos + token.size(), lineEnd - pos - token.size());
			type.erase(0, type.find_first_not_of(" \t"));
			type.erase(type.find_last_not_of(" \t") + 1);

			const size_t begin = std::min(source.find_first_not_of("\r\n", lineEnd), source.size());
			pos = source.find(token, begin);
			std::string text = source.substr(begin, pos == std::string::npos ? pos : pos - begin);

			if (type == "vertex")
			{
				stages[ShaderStage::Vertex] = std::move(text);
			}
			else if (type == "fragment" || type == "pixel")
			{
				stages[ShaderStage::Fragment] = std::move(text);
			}
			else
			{
				UG_CORE_ERROR("{0} has an unknown stage: #type {1}", filePath.string(), type);
				return {};
			}
		}

		if (stages.empty())
		{
			UG_CORE_ERROR("{0} has no stages. Each one starts with a #type line", filePath.string());
		}
		return stages;
	}

	std::filesystem::path OpenGLShaderCompiler::GetCachePath(const std::filesystem::path& filePath, ShaderStage stage,
		const std::string& source, const std::filesystem::path& cacheDirectory)
	{
		const uint64_t hash = Hash(fmt::format("{} {} {}", s_cacheVersion, (uint32_t)VK_HEADER_VERSION_COMPLETE, source));
		return cacheDirectory / fmt::format("{}-{:016x}{}.glsl", filePath.stem().string(), hash, StageExtension(stage));
	}

	std::optional<CompiledShaderStage> OpenGLShaderCompiler::Compile(const std::filesystem::path& filePath, ShaderStage stage,
		const std::string& source, const std::filesystem::path& cacheDirectory)
	{
		UG_PROFILE_FUNCTION();

		CompiledShaderStage compiled;

		const bool useCache = !cacheDirectory.empty();
		const std::filesystem::path glslPath = useCache ? GetCachePath(filePath, stage, source, cacheDirectory) : std::filesystem::path();
		if (useCache && ReadCache(glslPath, compiled))
		{
			return compiled;
		}

#ifdef UG_DIST
		UG_CORE_ERROR("The {0} stage of {1} isn't in the shader cache, and Dist can't compile it. Building the solution in Dist caches the shaders in assets/shaders",
			StageName(stage), filePath.string());
		return std::nullopt;
#else
		if (!CompileToSPIRV(filePath.string(), stage, source, compiled.SPIRV)
			|| !CrossCompileToGLSL(filePath.string(), stage, compiled.SPIRV, compiled.GLSL))
		{
			return std::nullopt;
		}

		if (useCache)
		{
			WriteCache(glslPath, compiled);
		}

		return compiled;
#endif
	}

}
