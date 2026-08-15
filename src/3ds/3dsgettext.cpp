// gettext for 3ds, Copyright (C) 2024 R-YaTian
// Ported from ftpd, Copyright (C) 2024 Michael Theall
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#include "3dsgettext.h"

#include <cerrno>
#include <cinttypes>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace
{
	using StringMap = std::map<std::string, std::string>;
	using Table     = std::vector<std::pair<std::uint32_t, std::uint32_t>>;

	StringMap s_translations;

	/// \brief Read u32 value
	/// \param file_ File to read
	/// \param[out] data_ Output data
	/// \param le_ Whether little-endian
	bool read(FILE* file_, std::uint32_t &data_, bool const le_)
	{
		if (!fread(&data_, sizeof(uint8_t), sizeof(data_), file_))
			return false;

		if (!le_)
			data_ = __builtin_bswap32(data_);

		return true;
	}

	/// \brief Load string table [offset, length]
	/// \param file_ File to read
	/// \param offset_ Offset to read from
	/// \param count_ Number of entries
	/// \param le_ Whether little-endian
	Table loadTable (FILE* file_, off_t const offset_, std::uint32_t const count_, bool const le_)
	{
		if (fseek(file_, offset_, SEEK_SET) != 0)
			return {};

		Table table;
		for (std::uint32_t i = 0; i < count_; ++i)
		{
			std::uint32_t length;
			if (!read(file_, length, le_))
				return {};

			std::uint32_t offset;
			if (!read(file_, offset, le_))
				return {};

			table.emplace_back(std::make_pair(offset, length));
		}

		return table;
	}

	/// \brief Load string
	/// \param file_ File to read
	/// \param offset_ String offset
	/// \param length_ String length
	std::string loadString(FILE* file_, std::uint32_t const offset_, std::uint32_t const length_)
	{
		if (length_ == 0)
			return {};

		if (fseek(file_, offset_, SEEK_SET) != 0)
			return {};

		std::string str(length_, 0);

		if (!fread(&str[0], sizeof(uint8_t), length_, file_))
			return {};

		return str;
	}

	/// \brief Owns a FILE* for the duration of a scope.
	///
	/// loadTranslations has a dozen early returns; before this every one of
	/// them leaked the handle, including the success path. The 3DS FS
	/// service has a bounded handle table, so repeated language switches
	/// eventually exhausted it and every later file operation - save
	/// states, SRAM, config - failed with no visible connection to the
	/// language menu.
	class FileHandle
	{
	public:
		explicit FileHandle(FILE *file) : file_(file) {}
		~FileHandle() { if (file_ != NULL) fclose(file_); }

		FileHandle(FileHandle const &) = delete;
		FileHandle &operator=(FileHandle const &) = delete;

		FILE *get() const { return file_; }
		explicit operator bool() const { return file_ != NULL; }

	private:
		FILE *file_;
	};

	/// \brief Load translations
	/// \param language_ Language to load
	/// \returns true if the catalogue was parsed and installed
	bool loadTranslations(char const *const language_)
	{
		if (language_ == NULL)
			return false;

		char path[64];
		std::snprintf(path, sizeof(path), "romfs:/locale/%s/emus3ds.mo", language_);

		FileHandle handle(fopen(path, "rb"));
		if (!handle) return false;
		FILE *file = handle.get();

		std::uint32_t magic;
		if (!read(file, magic, true))
			return false;

		bool le;
		if (magic == 0x950412DE)
			le = true;
		else if (magic == 0xDE120495)
			le = false;
		else
			return false;

		std::uint32_t version;
		if (!read(file, version, le) || version != 0)
			return false;

		std::uint32_t numStrings;
		if (!read(file, numStrings, le))
			return false;

		std::uint32_t originalOffset;
		if (!read(file, originalOffset, le))
			return false;

		std::uint32_t translationOffset;
		if (!read(file, translationOffset, le))
			return false;

		std::uint32_t hashSize;
		if (!read(file, hashSize, le))
			return false;

		std::uint32_t hashOffset;
		if (!read(file, hashOffset, le))
			return false;

		auto originalTable = loadTable(file, originalOffset, numStrings, le);
		if (originalTable.size () != numStrings)
			return false;

		auto translationTable = loadTable(file, translationOffset, numStrings, le);
		if (translationTable.size () != numStrings)
			return false;

		StringMap strings;
		for (std::uint32_t i = 0; i < numStrings; ++i)
		{
			auto originalString = loadString(file, originalTable[i].first, originalTable[i].second);
			auto translationString =
				loadString(file, translationTable[i].first, translationTable[i].second);

			strings.emplace(std::make_pair(originalString, translationString));
		}

		std::swap(strings, s_translations);
		return true;
	}
}

void setLanguage(char const *const language_)
{
	if (language_ == NULL)
		return;

	// strcmp, not ==: comparing a char const* to a string literal compares
	// ADDRESSES. The only caller passes the literal from another
	// translation unit, so this worked solely because the toolchain
	// happened to merge identical .rodata constants. When it did not, the
	// English -> Chinese switch fell through to loadTranslations("zh_Hans")
	// - a catalogue that does not exist, by design - which returned early
	// without clearing the map, leaving the UI stuck in English.
	if (std::strcmp(language_, "zh_Hans") == 0)
	{
		// Chinese IS the source language: the literals compiled into the
		// binary are already Chinese, so "translating" to it means having
		// no catalogue at all.
		s_translations.clear();
		return;
	}

	// A failed load leaves the previous catalogue in place rather than
	// dropping the user into raw source strings.
	loadTranslations(language_);
}

char const *getText(char const *const text_)
{
	return text_;
}

char const *getTextFromMap(char const *const text_)
{
	// std::map::find would build a std::string from this pointer, and
	// std::string(nullptr) is undefined behaviour.
	if (text_ == NULL)
		return NULL;

	auto it = s_translations.find(text_);
	if (it != std::end(s_translations) && !it->first.empty() && !it->second.empty())
		return it->second.c_str();

	return text_;
}
