/**
 * @file FileSystem.h
 * @brief File helpers.
 * @ingroup group_core
 */

#pragma once

#include <filesystem>
#include <string>
#include <string_view>

#include "Uge/Core/Buffer.h"

namespace Uge
{
	/**
	 * @brief Static file helpers.
	 * @ingroup group_core
	 *
	 * @todo Windows only.
	 */
	class FileSystem
	{


	public:
		/**
		 * @brief Reads a whole file.
		 * @param filepath File to read.
		 * @return The bytes, or an empty buffer if the file can't be opened or is empty. The
		 * caller must Release() it.
		 */
		static Buffer ReadFileBinary(const std::filesystem::path& filepath);

		/**
		 * @brief Creates an empty file, and its parent directories, unless it exists.
		 * @param filepath File to create.
		 * @return `true` if the file exists afterwards.
		 */
		static bool CreateEmptyFile(const std::filesystem::path& filepath);

		/**
		 * @brief Writes a text file without truncating the old one first.
		 * @param filepath File to write.
		 * @param contents The whole new contents.
		 * @param error Receives the reason when the write fails. Can be null.
		 * @return `false` if the file wasn't replaced.
		 *
		 * Writes `<filepath>.tmp`, then renames it over the file. On a failure the
		 * temporary file is removed and the old file is left as it was.
		 */
		static bool WriteTextFile(const std::filesystem::path& filepath, std::string_view contents, std::string* error = nullptr);

		/**
		 * @brief Writes bytes to a file, in the same way as WriteTextFile().
		 * @param filepath File to write.
		 * @param data First byte.
		 * @param size Number of bytes.
		 * @param error Receives the reason when the write fails. Can be null.
		 * @return `false` if the file wasn't replaced.
		 *
		 * WriteTextFile() writes a line feed as a carriage return and a line feed; this
		 * function writes the bytes as they are.
		 */
		static bool WriteBinaryFile(const std::filesystem::path& filepath, const void* data, size_t size, std::string* error = nullptr);

	};

}
