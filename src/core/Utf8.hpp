#pragma once
#include <string>
#include <string_view>

namespace rsf::utf8 {

// Decodes the codepoint starting at byte index i and advances i.
// Invalid sequences yield U+FFFD and advance one byte.
char32_t next(std::string_view s, size_t& i);
void append(std::string& out, char32_t cp);
std::u32string decode(std::string_view s);
std::string encode(std::u32string_view s);
size_t length(std::string_view s);  // number of codepoints
bool isValid(std::string_view s);
// Removes the last codepoint (for text fields).
void popBack(std::string& s);
// Case mapping for Latin scripts (Basic Latin, Latin-1, Latin Extended-A).
char32_t toUpper(char32_t c);
char32_t toLower(char32_t c);
std::string upper(std::string_view s);
std::string lower(std::string_view s);
// Lowercase without diacritics, for search and sorting ("São Paulo" -> "sao paulo").
std::string fold(std::string_view s);
// True when `needle` (folded) is found in `haystack` (folded).
bool containsFolded(std::string_view haystack, std::string_view needle);

}  // namespace rsf::utf8
