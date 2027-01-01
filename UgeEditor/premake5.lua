project "Uge-Editor"
	kind "ConsoleApp"
	language "C++"
	cppdialect "C++17"
	staticruntime "off"

	targetdir ("%{wks.location}/bin/" .. outputdir .. "/%{prj.name}")
	objdir ("%{wks.location}/bin-int/" .. outputdir .. "/%{prj.name}")

	files 
	{
		"src/**.h",
		"src/**.cpp"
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
		"%{wks.location}/%{IncludeDir.IMGUI}",
		"%{wks.location}/%{IncludeDir.GLM}",
		"%{wks.location}/%{IncludeDir.ENTT}",
		"%{wks.location}/%{IncludeDir.FILEWATCH}",
		"%{wks.location}/%{IncludeDir.IMGUIZMO}"
	}

	links
	{
		"Uge"
	}

	-- In Dist it fills the shader cache, which the editor can't do itself there.
	dependson "Uge-ShaderCompiler"
	
	buildoptions {"/utf-8"}
	

	filter "system:windows"
		systemversion "latest"

	filter "configurations:Debug"
		defines { "UG_DEBUG", "UG_PROFILE=1" }
		runtime "Debug"
		symbols "on"


	filter "configurations:Release"
		defines { "UG_RELEASE", "UG_PROFILE=1" }
		runtime "Release"
		optimize "on"
		-- Keep PDBs in Release so Uge::CrashHandler can symbolise its stack traces.
		symbols "on"

	filter "configurations:Dist"
		defines "UG_DIST"
		runtime "Release"
		optimize "on"
		
	
