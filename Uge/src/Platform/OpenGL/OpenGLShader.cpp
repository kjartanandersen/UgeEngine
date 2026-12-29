#include <ugpch.h>
#include "OpenGLShader.h"

#include <filesystem>
#include <fstream>
#include <glad/glad.h>
#include <glm/gtc/type_ptr.hpp>

#include <spirv_cross/spirv_cross.hpp>

#include "Uge/Core/Timer.h"

namespace Uge
{
	namespace Utils
	{
		static GLenum ShaderTypeFromString(const std::string& type)
		{
			if (type == "vertex")
			{
				return GL_VERTEX_SHADER;
			}

			if (type == "fragment" || type == "pixel")
			{
				return GL_FRAGMENT_SHADER;
			}

			UG_CORE_ASSERT(false, "Unknown shader type!");
			return 0;
		}

		static ShaderStage ShaderStageFromGL(GLenum stage)
		{
			switch (stage)
			{
				case GL_VERTEX_SHADER:   return ShaderStage::Vertex;
				case GL_FRAGMENT_SHADER: return ShaderStage::Fragment;
			}
			UG_CORE_ASSERT(false);
			return ShaderStage::Vertex;
		}

		static const char* GLShaderStageToString(GLenum stage)
		{
			switch (stage)
			{
				case GL_VERTEX_SHADER:   return "GL_VERTEX_SHADER";
				case GL_FRAGMENT_SHADER: return "GL_FRAGMENT_SHADER";
			}
			UG_CORE_ASSERT(false);
			return nullptr;
		}

		static const char* GetCacheDirectory()
		{
			return "assets/cache/shader/opengl";
		}

	}

	OpenGLShader::OpenGLShader(const std::string& filePath)
	{
		UG_PROFILE_FUNCTION();

		std::string source = ReadFile(filePath);
		auto shaderSources = PreProcess(source);
		
		{
			Timer timer;
			Build(filePath, shaderSources, Utils::GetCacheDirectory());
			UG_CORE_TRACE("Shader creation took {0} ms", timer.ElapsedMillis());
		}

		// The name is the file stem: Texture for assets/shaders/Texture.glsl.
		auto lastSlash = filePath.find_last_of("/\\");
		lastSlash = lastSlash == std::string::npos ? 0 : lastSlash + 1;
		auto lastDot = filePath.rfind(".");
		auto count = lastDot == std::string::npos ? filePath.size() - lastSlash : lastDot - lastSlash;

		m_name = filePath.substr(lastSlash, count);

	}

	OpenGLShader::OpenGLShader(const std::string& name, const std::string& vertexSource, const std::string& fragmentSource)
		: m_name(name)
	{
		UG_PROFILE_FUNCTION();

		std::unordered_map<GLenum, std::string> sources;
		sources[GL_VERTEX_SHADER] = vertexSource;
		sources[GL_FRAGMENT_SHADER] = fragmentSource;
		
		// Only shaders with a file are cached.
		Build(name, sources, {});

	}

	OpenGLShader::~OpenGLShader()
	{
		UG_PROFILE_FUNCTION();

		glDeleteProgram(m_rendererID);

	}

	std::string OpenGLShader::ReadFile(const std::string& filePath)
	{
		UG_PROFILE_FUNCTION();

		std::string result;
		std::ifstream in(filePath, std::ios::in | std::ios::binary);

		if (in)
		{

			in.seekg(0, std::ios::end);
			result.resize(in.tellg());
			in.seekg(0, std::ios::beg);
			in.read(&result[0], result.size());
			in.close();


		}
		else
		{
			UG_CORE_ERROR("Could not open file: {0}", filePath);
		}

		return result;
	}

	std::unordered_map<GLenum, std::string> OpenGLShader::PreProcess(const std::string& source)
	{
		UG_PROFILE_FUNCTION();

		std::unordered_map<GLenum, std::string> shaderSources;

		const char* typeToken = "#type";
		size_t typeTokenLength = strlen(typeToken);
		size_t pos = source.find(typeToken, 0);
		while (pos != std::string::npos)
		{

			size_t eol = source.find_first_of("\r\n", pos);
			UG_CORE_ASSERT(eol != std::string::npos, "Syntax Error!");
			size_t begin = pos + typeTokenLength + 1;
			std::string type = source.substr(begin, eol - begin);
			UG_CORE_ASSERT(Utils::ShaderTypeFromString(type), "Invalid shader type specification!");

			size_t nextLinePos = source.find_first_not_of("\r\n", eol);
			pos = source.find(typeToken, nextLinePos);

			shaderSources[Utils::ShaderTypeFromString(type)] = source.substr(nextLinePos, 
				pos - (nextLinePos == std::string::npos ? source.size() - 1 : nextLinePos));


		}
		return shaderSources;

	}

	void OpenGLShader::Build(const std::string& name, const std::unordered_map<GLenum, std::string>& shaderSources,
		const std::filesystem::path& cacheDirectory)
	{
		UG_PROFILE_FUNCTION();

		std::unordered_map<GLenum, std::string> openGLSources;
		for (auto&& [stage, source] : shaderSources)
		{
			std::optional<CompiledShaderStage> compiled =
				OpenGLShaderCompiler::Compile(name, Utils::ShaderStageFromGL(stage), source, cacheDirectory);
			if (compiled)
			{
				Reflect(name, stage, compiled->SPIRV);
				openGLSources[stage] = std::move(compiled->GLSL);
			}
		}

		// The compiler logged why a stage is missing. Without a program, binding the shader
		// binds nothing.
		if (openGLSources.size() == shaderSources.size())
		{
			CreateProgram(name, openGLSources);
		}
	}

	namespace
	{
		// An empty log returns an empty string: spdlog rejects the null data() of an empty
		// vector.
		static std::string GetProgramInfoLog(GLuint program)
		{
			GLint length = 0;
			glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
			if (length <= 0)
			{
				return "<no message from driver>";
			}

			std::vector<GLchar> infoLog(length);
			glGetProgramInfoLog(program, length, &length, infoLog.data());
			return std::string(infoLog.data(), length > 0 ? length : 0);
		}

		static std::string GetShaderInfoLog(GLuint shader)
		{
			GLint length = 0;
			glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &length);
			if (length <= 0)
			{
				return "<no message from driver>";
			}

			std::vector<GLchar> infoLog(length);
			glGetShaderInfoLog(shader, length, &length, infoLog.data());
			return std::string(infoLog.data(), length > 0 ? length : 0);
		}
	}

	void OpenGLShader::CreateProgram(const std::string& name, const std::unordered_map<GLenum, std::string>& openGLSources)
	{
		GLuint program = glCreateProgram();

		std::vector<GLuint> shaderIDs;
		for (auto&& [stage, source] : openGLSources)
		{
			// GLSL rather than SPIR-V: Intel's GL_ARB_gl_spirv rejects valid modules with an
			// empty log.
			GLuint shaderID = shaderIDs.emplace_back(glCreateShader(stage));

			const char* sourceData = source.c_str();
			glShaderSource(shaderID, 1, &sourceData, nullptr);
			glCompileShader(shaderID);

			// The link error that follows has no message, so the stage's error is logged here.
			GLint isCompiled;
			glGetShaderiv(shaderID, GL_COMPILE_STATUS, &isCompiled);
			if (isCompiled == GL_FALSE)
			{
				UG_CORE_ERROR("Shader compilation failed ({0}, {1}):\n{2}",
					name, Utils::GLShaderStageToString(stage), GetShaderInfoLog(shaderID));
			}

			glAttachShader(program, shaderID);
		}

		glLinkProgram(program);

		GLint isLinked;
		glGetProgramiv(program, GL_LINK_STATUS, &isLinked);
		if (isLinked == GL_FALSE)
		{
			UG_CORE_ERROR("Shader linking failed ({0}):\n{1}", name, GetProgramInfoLog(program));

			glDeleteProgram(program);

			for (auto id : shaderIDs)
			{
				glDeleteShader(id);
			}

			return;
		}

		for (auto id : shaderIDs)
		{
			glDetachShader(program, id);
			glDeleteShader(id);
		}

		m_rendererID = program;
	}

	void OpenGLShader::Reflect(const std::string& name, GLenum stage, const std::vector<uint32_t>& shaderData)
	{
		spirv_cross::Compiler compiler(shaderData);
		spirv_cross::ShaderResources resources = compiler.get_shader_resources();

		UG_CORE_TRACE("OpenGLShader::Reflect - {0} {1}", Utils::GLShaderStageToString(stage), name);
		UG_CORE_TRACE("    {0} uniform buffers", resources.uniform_buffers.size());
		UG_CORE_TRACE("    {0} resources", resources.sampled_images.size());

		UG_CORE_TRACE("Uniform buffers:");
		for (const auto& resource : resources.uniform_buffers)
		{
			const auto& bufferType = compiler.get_type(resource.base_type_id);
			size_t bufferSize = compiler.get_declared_struct_size(bufferType);
			uint32_t binding = compiler.get_decoration(resource.id, spv::DecorationBinding);
			size_t memberCount = bufferType.member_types.size();

			UG_CORE_TRACE("  {0}", resource.name);
			UG_CORE_TRACE("    Size = {0}", bufferSize);
			UG_CORE_TRACE("    Binding = {0}", binding);
			UG_CORE_TRACE("    Members = {0}", memberCount);
		}
	}

	

	void OpenGLShader::Bind() const
	{
		glUseProgram(m_rendererID);

	}

	void OpenGLShader::Unbind() const
	{
		glUseProgram(0);


	}


	void OpenGLShader::SetInt(const std::string name, int value)
	{
		UploadUniformInt(name, value);


	}

	void OpenGLShader::SetIntArray(const std::string name, int* values, int count)
	{
		UploadUniformIntArray(name, values, count);

	}

	void OpenGLShader::SetFloat(const std::string name, float value)
	{

		UploadUniformFloat(name, value);
	}

	void OpenGLShader::SetFloat3(const std::string name, const glm::vec3& values)
	{
		UploadUniformFloat3(name, values);


	}

	void OpenGLShader::SetFloat4(const std::string name, const glm::vec4& values)
	{
		UploadUniformFloat4(name, values);


	}

	void OpenGLShader::SetMat4(const std::string name, const glm::mat4& values)
	{
		UploadUniformMat4(name, values);


	}

	// Uniform Uploads
	
	void OpenGLShader::UploadUniformInt(const std::string& name, int value)
	{

		GLint location = GetUniformLocation(name);
		glUniform1i(location, value);


	}

	void OpenGLShader::UploadUniformIntArray(const std::string& name, int* values, int count)
	{
		GLint location = GetUniformLocation(name);
		glUniform1iv(location, count, values);


	}

	void OpenGLShader::UploadUniformFloat(const std::string& name, float value)
	{

		GLint location = GetUniformLocation(name);
		glUniform1f(location, value);

	}

	void OpenGLShader::UploadUniformFloat2(const std::string& name, const glm::vec2& values)
	{

		GLint location = GetUniformLocation(name);
		glUniform2f(location, values.x, values.y);

	}

	void OpenGLShader::UploadUniformFloat3(const std::string& name, const glm::vec3& values)
	{

		GLint location = GetUniformLocation(name);
		glUniform3f(location, values.x, values.y, values.z);


	}

	void OpenGLShader::UploadUniformFloat4(const std::string& name, const glm::vec4& values)
	{


		GLint location = GetUniformLocation(name);
		glUniform4f(location, values.x, values.y, values.z, values.w);

	}

	void OpenGLShader::UploadUniformMat3(const std::string& name, const glm::mat3& matrix)
	{

		GLint location = GetUniformLocation(name);
		glUniformMatrix3fv(location, 1, GL_FALSE, glm::value_ptr(matrix));


	}

	void OpenGLShader::UploadUniformMat4(const std::string& name, const glm::mat4& matrix)
	{

		GLint location = GetUniformLocation(name);
		glUniformMatrix4fv(location, 1, GL_FALSE, glm::value_ptr(matrix));


	} 

	GLint OpenGLShader::GetUniformLocation(const std::string name) const
	{

		if (m_uniformLocCache.find(name) != m_uniformLocCache.end())
			return m_uniformLocCache[name];

		GLint location = glGetUniformLocation(m_rendererID, name.c_str());
		m_uniformLocCache[name] = location;

		return location;
	}


}
