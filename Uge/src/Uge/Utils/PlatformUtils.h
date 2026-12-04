/**
 * @file PlatformUtils.h
 * @brief Native file dialogs, the clock, and the exit on a fatal error.
 * @ingroup group_platform
 */

#pragma once

#include <string>

namespace Uge
{

	/**
	 * @brief Native open and save dialogs. They block the frame loop until closed.
	 * @ingroup group_platform
	 */
	class FileDialogs
	{

	public:
		/**
		 * @brief Shows the open dialog.
		 * @param filter Win32 filter: description and pattern pairs, each ending in `\0`, such
		 *        as `"Uge Scene (*.uge)\0*.uge\0"`.
		 * @return The chosen path, or an empty string if cancelled.
		 */
		static std::string OpenFile(const char* filter);
		/**
		 * @brief Shows the save dialog.
		 * @param filter Win32 filter, as for OpenFile().
		 * @return The chosen path, or an empty string if cancelled.
		 */
		static std::string SaveFile(const char* filter);
	};

	/**
	 * @brief The clock the frame loop measures frames with.
	 * @ingroup group_platform
	 */
	class Time
	{

	public:
		/**
		 * @brief The time since the window system started, which is when the window is created.
		 * @return Seconds. A double, because a float of a growing time loses precision: ten
		 *         hours in, consecutive float values are 3.9 ms apart.
		 */
		static double GetTime();
	};

	/**
	 * @brief Ends the process after an error the application can't continue from.
	 * @param message What failed, for the user to read.
	 * @ingroup group_platform
	 *
	 * Logs @p message as fatal and flushes the log, shows the message in a message box with
	 * the log file's path, and exits with code 1 once the box is closed. `std::exit` destroys
	 * static objects but doesn't unwind the stack, so it is meant for startup failures, such
	 * as a driver without OpenGL 4.5, before the renderer has created anything.
	 */
	[[noreturn]] void ExitWithError(const std::string& message);

}