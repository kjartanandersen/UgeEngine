-- Translates an application's shaders into its shader cache. The Dist engine has no shader
-- compiler and only reads that cache, so building this project in Dist fills the editor's.
--
-- It compiles the few engine sources it needs itself, as the Dist build of Uge leaves the
-- compiler out.

project "Uge-ShaderCompiler"
	kind "ConsoleApp"
	language "C++"
	cppdialect "C++17"
	staticruntime "off"

	targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
	objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")

	-- Visual Studio would skip the Dist step below when only a shader changed.
	fastuptodate "off"

	files
	{
		"src/**.cpp",

		"../Uge/src/Platform/OpenGL/OpenGLShaderCompiler.h",
		"../Uge/src/Platform/OpenGL/OpenGLShaderCompiler.cpp",
		"../Uge/src/Uge/Core/FileSystem.cpp",
		"../Uge/src/Uge/Core/Log.cpp",
		"../Uge/src/Uge/Debug/LogBuffer.cpp"
	}

	UseUgeManifest()
	UseUgeWarnings()

	includedirs
	{
		"%{wks.location}/Uge/src"
	}

	externalincludedirs
	{
		"%{wks.location}/Uge/thirdparty/spdlog/include",
		"%{IncludeDir.VULKANSDK}"
	}

	buildoptions {"/utf-8"}

	filter "system:windows"
		systemversion "latest"

	filter "configurations:Debug"
		defines "UG_DEBUG"
		runtime "Debug"
		symbols "on"
		links
		{
			"%{Library.ShaderC_Debug}",
			"%{Library.SPIRV_Cross_Debug}",
			"%{Library.SPIRV_Cross_GLSL_Debug}"
		}

	-- UG_RELEASE in Dist too: UG_DIST would leave the shader compiler out of this program.
	filter "configurations:Release or Dist"
		defines "UG_RELEASE"
		runtime "Release"
		optimize "on"
		links
		{
			"%{Library.ShaderC_Release}",
			"%{Library.SPIRV_Cross_Release}",
			"%{Library.SPIRV_Cross_GLSL_Release}"
		}

	-- shaderc is a DLL in the Vulkan SDK's Bin folder. The two skipped shaders are written for
	-- plain OpenGL, which shaderc rejects here, and nothing loads them.
	-- The step runs in this project's folder.
	filter "configurations:Dist"
		postbuildmessage "Translating the editor's shaders"
		postbuildcommands
		{
			'set "PATH=%VULKAN_SDK%\\Bin;%PATH%"',
			'"%{cfg.buildtarget.abspath}" ../UgeEditor --skip FlatColorShader.glsl --skip FlatTexture3D.glsl'
		}
