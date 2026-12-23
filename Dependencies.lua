-- Uge Dependencies

VULKAN_SDK = os.getenv("VULKAN_SDK")

-- Include directories, relative to the solution directory
IncludeDir = {}
IncludeDir["GLFW"]   				= "%{wks.location}/Uge/thirdparty/GLFW/include"
IncludeDir["GLAD"]   				= "%{wks.location}/Uge/thirdparty/GLAD/include"
IncludeDir["IMGUI"]  				= "%{wks.location}/Uge/thirdparty/imgui"
IncludeDir["GLM"]    				= "%{wks.location}/Uge/thirdparty/glm"
IncludeDir["STBI"]   				= "%{wks.location}/Uge/thirdparty/stb_image"
IncludeDir["ENTT"]   				= "%{wks.location}/Uge/thirdparty/entt/include"
IncludeDir["ASSIMP"]				= "%{wks.location}/Uge/thirdparty/assimp/include"
IncludeDir["RAPIDJSON"]				= "%{wks.location}/Uge/thirdparty/assimp/contrib/rapidjson/include"
IncludeDir["YAMLCPP"]				= "%{wks.location}/Uge/thirdparty/yaml-cpp/include"
IncludeDir["JOLT"]					= "%{wks.location}/Uge/thirdparty/JoltPhysics"
IncludeDir["IMGUIZMO"]				= "%{wks.location}/Uge/thirdparty/ImGuizmo"
IncludeDir["MONO"]					= "%{wks.location}/Uge/thirdparty/mono/include"
IncludeDir["FILEWATCH"]    			= "%{wks.location}/Uge/thirdparty/filewatch"
IncludeDir["SHADERC"]				= "%{wks.location}/Uge/thirdparty/shaderc/include"
IncludeDir["SPIRVCROSS"]			= "%{wks.location}/Uge/thirdparty/SPIRV-Cross"
IncludeDir["VULKANSDK"]				= "%{VULKAN_SDK}/Include"
IncludeDir["MSDFGEN"]				= "%{wks.location}/Uge/thirdparty/ch-msdf-atlas-gen/msdfgen"
IncludeDir["MSDF_ATLAS_GEN"]		= "%{wks.location}/Uge/thirdparty/ch-msdf-atlas-gen/msdf-atlas-gen"
IncludeDir["GOOGLETEST"]			= "%{wks.location}/Uge/thirdparty/googletest/googletest/include"
IncludeDir["GOOGLEMOCK"]			= "%{wks.location}/Uge/thirdparty/googletest/googlemock/include"

-- Jolt's defines change its ABI, so the Jolt library, Uge and Uge-Tests apply this set in
-- every configuration. NDEBUG is in it: without it, Jolt defines JPH_DEBUG, which adds
-- assert-only members. JPH::RegisterTypes() aborts on a mismatch and names the define.
JoltDefines = {}
JoltDefines["Common"]  = { "JPH_USE_CPU_COMPUTE" }
JoltDefines["Debug"]   = { "JPH_ENABLE_ASSERTS", "JPH_DEBUG_RENDERER", "JPH_PROFILE_ENABLED" }
JoltDefines["Release"] = { "NDEBUG", "JPH_DEBUG_RENDERER", "JPH_PROFILE_ENABLED" }
JoltDefines["Dist"]    = { "NDEBUG" }

-- Call this in the project of every executable that links Uge. The manifest makes narrow
-- strings UTF-8; without it, the engine throws on a path the ANSI code page can't hold.
function UseUgeManifest()
	local manifest = _MAIN_SCRIPT_DIR .. "/Uge/src/Platform/Windows/Uge.manifest"
	files { manifest }

	-- Shown beside the project's own files in Visual Studio.
	vpaths { ["src"] = manifest }
end

-- Library directories
LibraryDir = {}

LibraryDir["VulkanSDK"]				= "%{VULKAN_SDK}/Lib"
LibraryDir["MONO"] 					= "%{wks.location}/Uge/thirdparty/mono/lib"

-- Libraries
Library = {}

-- Mono has Debug and Release builds only. Dist links Release, which has the same C runtime.
Library["MONO_Debug"]				= "%{LibraryDir.MONO}/Debug/libmono-static-sgen.lib"
Library["MONO_Release"]				= "%{LibraryDir.MONO}/Release/libmono-static-sgen.lib"

Library["Vulkan"]					= "%{LibraryDir.VulkanSDK}/vulkan-1.lib"
Library["VulkanUtils"]				= "%{LibraryDir.VulkanSDK}/VkLayer_utils.lib"

Library["ShaderC_Debug"]			= "%{LibraryDir.VulkanSDK}/shaderc_sharedd.lib"
Library["SPIRV_Cross_Debug"]		= "%{LibraryDir.VulkanSDK}/spirv-cross-cored.lib"
Library["SPIRV_Cross_GLSL_Debug"]	= "%{LibraryDir.VulkanSDK}/spirv-cross-glsld.lib"
Library["SPIRV_Tools_Debug"]		= "%{LibraryDir.VulkanSDK}/SPIRV-Toolsd.lib"

Library["ShaderC_Release"]			= "%{LibraryDir.VulkanSDK}/shaderc_shared.lib"
Library["SPIRV_Cross_Release"]		= "%{LibraryDir.VulkanSDK}/spirv-cross-core.lib"
Library["SPIRV_Cross_GLSL_Release"] = "%{LibraryDir.VulkanSDK}/spirv-cross-glsl.lib"

-- Windows-only dependencies
Library["WINSOCK"] = "Ws2_32.lib"
Library["WINMM"] = "Winmm.lib"
Library["WINVER"] = "Version.lib"
Library["WINCRYPT"] = "Bcrypt.lib"
