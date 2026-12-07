#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rsf::str {

std::string trim(std::string_view s);
std::vector<std::string> split(std::string_view s, char sep);
std::string join(const std::vector<std::string>& parts, std::string_view sep);
bool startsWith(std::string_view s, std::string_view prefix);
bool endsWith(std::string_view s, std::string_view suffix);
std::string lowerAscii(std::string_view s);
std::string replaceAll(std::string s, std::string_view from, std::string_view to);
// printf-style formatting into std::string
std::string fmt(const char* f, ...);
// "São Paulo FC" -> "sao-paulo-fc" (used to build stable IDs)
std::string slugify(std::string_view utf8);
// 1234567 -> "1.234.567" (pt-BR thousands separator)
std::string thousands(long long v);
// Money in compact pt-BR form with currency symbol: "R$ 12,5 mi", "€ 1,2 bi", "£ 850 mil".
std::string money(double amount, std::string_view currencySymbol);
// Decimal with comma: 3.5 -> "3,5"
std::string decimal(double v, int digits);
// Currency symbol for a FIFA country code (BRA -> "R$", ENG -> "£", default "€").
const char* currencyForCountry(std::string_view countryCode);
// "#RRGGBB" helpers
bool parseHexColor(std::string_view hex, uint8_t& r, uint8_t& g, uint8_t& b);
std::string hexColor(uint8_t r, uint8_t g, uint8_t b);

}  // namespace rsf::str
