
#include "Precomp.h"
#include "Utils/UTF16.h"
#include "Utils/Exception.h"

#ifdef WIN32

std::string from_utf16(const std::wstring& str)
{
	if (str.empty()) return {};
	int needed = WideCharToMultiByte(CP_UTF8, 0, str.data(), (int)str.size(), nullptr, 0, nullptr, nullptr);
	if (needed == 0)
		Exception::Throw("WideCharToMultiByte failed");
	std::string result;
	result.resize(needed);
	needed = WideCharToMultiByte(CP_UTF8, 0, str.data(), (int)str.size(), &result[0], (int)result.size(), nullptr, nullptr);
	if (needed == 0)
		Exception::Throw("WideCharToMultiByte failed");
	return result;
}

std::wstring to_utf16(const std::string& str)
{
	if (str.empty()) return {};
	int needed = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), nullptr, 0);
	if (needed == 0)
		Exception::Throw("MultiByteToWideChar failed");
	std::wstring result;
	result.resize(needed);
	needed = MultiByteToWideChar(CP_UTF8, 0, str.data(), (int)str.size(), &result[0], (int)result.size());
	if (needed == 0)
		Exception::Throw("MultiByteToWideChar failed");
	return result;
	}

#else

// wchar_t is 32 bits here, but the strings still hold UTF-16 code units (package strings are read that way)

std::string from_utf16(const std::wstring& str)
{
	std::string result;
	result.reserve(str.size());
	for (size_t i = 0; i < str.size(); i++)
	{
		uint32_t c = (uint16_t)str[i];
		if (c >= 0xd800 && c <= 0xdbff && i + 1 < str.size() && (uint16_t)str[i + 1] >= 0xdc00 && (uint16_t)str[i + 1] <= 0xdfff)
		{
			c = 0x10000 + ((c - 0xd800) << 10) + ((uint16_t)str[i + 1] - 0xdc00);
			i++;
		}
		else if (c >= 0xd800 && c <= 0xdfff)
		{
			c = 0xfffd; // Unpaired surrogate
		}

		if (c < 0x80)
		{
			result.push_back((char)c);
		}
		else if (c < 0x800)
		{
			result.push_back((char)(0xc0 | (c >> 6)));
			result.push_back((char)(0x80 | (c & 0x3f)));
		}
		else if (c < 0x10000)
		{
			result.push_back((char)(0xe0 | (c >> 12)));
			result.push_back((char)(0x80 | ((c >> 6) & 0x3f)));
			result.push_back((char)(0x80 | (c & 0x3f)));
		}
		else
		{
			result.push_back((char)(0xf0 | (c >> 18)));
			result.push_back((char)(0x80 | ((c >> 12) & 0x3f)));
			result.push_back((char)(0x80 | ((c >> 6) & 0x3f)));
			result.push_back((char)(0x80 | (c & 0x3f)));
		}
	}
	return result;
}

std::wstring to_utf16(const std::string& str)
{
	std::wstring result;
	result.reserve(str.size());
	size_t i = 0;
	while (i < str.size())
	{
		uint8_t first = (uint8_t)str[i];
		int length = first < 0x80 ? 1 : (first & 0xe0) == 0xc0 ? 2 : (first & 0xf0) == 0xe0 ? 3 : (first & 0xf8) == 0xf0 ? 4 : 0;
		if (length == 0 || i + length > str.size())
		{
			result.push_back(0xfffd); // Invalid UTF-8
			i++;
			continue;
		}

		uint32_t c = length == 1 ? first : first & (0x7f >> length);
		for (int j = 1; j < length; j++)
			c = (c << 6) | ((uint8_t)str[i + j] & 0x3f);
		i += length;

		if (c >= 0x10000)
		{
			c -= 0x10000;
			result.push_back((wchar_t)(0xd800 + (c >> 10)));
			result.push_back((wchar_t)(0xdc00 + (c & 0x3ff)));
		}
		else
		{
			result.push_back((wchar_t)c);
		}
	}
	return result;
}

#endif
