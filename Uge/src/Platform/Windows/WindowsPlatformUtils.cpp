#include <ugpch.h>
#include "Uge/Utils/PlatformUtils.h"
#include "Uge/Core/Application.h"

#include <commdlg.h>
#include <GLFW/glfw3.h>

#include <string>
#include <string_view>
#include <vector>


#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>


namespace Uge
{
	namespace
	{
		// A Win32 filter from UTF-8 to UTF-16. It ends at an empty string: the result holds
		// every string's own null, and c_str() adds the last one.
		std::wstring WideFilter(const char* filter)
		{
			const char* end = filter;
			while (*end != '\0')
			{
				end += std::strlen(end) + 1;
			}
			const int length = (int)(end - filter);

			std::wstring wide((size_t)MultiByteToWideChar(CP_UTF8, 0, filter, length, nullptr, 0), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, filter, length, wide.data(), (int)wide.size());
			return wide;
		}

		// The extension in the filter's first pattern: "uge" for "*.uge;*.txt".
		std::wstring DefaultExtension(const std::wstring& filter)
		{
			const size_t pattern = filter.find(L'\0') + 1;
			const size_t begin = filter.find_first_not_of(L"*.", pattern);
			if (begin == std::wstring::npos)
			{
				return {};
			}
			const size_t end = filter.find_first_of(std::wstring_view(L";\0", 2), begin);
			return filter.substr(begin, end - begin);
		}

		std::filesystem::path ShowFileDialog(const char* filter, const std::filesystem::path& initialDirectory, bool save)
		{
			const std::wstring wideFilter = WideFilter(filter);
			const std::wstring extension = DefaultExtension(wideFilter);

			// The dialog ignores a folder with forward slashes.
			std::filesystem::path directory = initialDirectory;
			directory.make_preferred();

			// The longest path Windows has.
			std::vector<wchar_t> file(32768, L'\0');

			OPENFILENAMEW ofn = {};
			ofn.lStructSize = sizeof(ofn);
			ofn.hwndOwner = glfwGetWin32Window((GLFWwindow*)Application::Get().GetWindow().GetNativeWindow());
			ofn.lpstrFilter = wideFilter.c_str();
			ofn.nFilterIndex = 1;
			ofn.lpstrFile = file.data();
			ofn.nMaxFile = (DWORD)file.size();
			ofn.lpstrInitialDir = directory.empty() ? nullptr : directory.c_str();
			ofn.lpstrDefExt = save && !extension.empty() ? extension.c_str() : nullptr;
			ofn.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);

			if (save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn))
			{
				return std::filesystem::path(file.data());
			}

			// 0 if the user cancelled.
			if (const DWORD error = CommDlgExtendedError())
			{
				UG_CORE_ERROR("The file dialog failed with error {0}", error);
			}
			return {};
		}
	}

	std::filesystem::path FileDialogs::OpenFile(const char* filter, const std::filesystem::path& initialDirectory)
	{
		return ShowFileDialog(filter, initialDirectory, false);
	}

	std::filesystem::path FileDialogs::SaveFile(const char* filter, const std::filesystem::path& initialDirectory)
	{
		return ShowFileDialog(filter, initialDirectory, true);
	}

	double Time::GetTime()
	{
		return glfwGetTime();
	}

	void ExitWithError(const std::string& message)
	{
		UG_CORE_FATAL("{0}", message);

		// Flushed before the box opens, so the file is complete while the user reads it.
		Log::Shutdown();

		const std::string text = message + "\n\nThe log is in "
			+ std::filesystem::absolute(Log::GetLogFilePath()).string() + ".";
		MessageBoxA(nullptr, text.c_str(), "Uge", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);

		std::exit(EXIT_FAILURE);
	}

}
