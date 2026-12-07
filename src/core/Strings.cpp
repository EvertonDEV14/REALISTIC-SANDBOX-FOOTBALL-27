#include "core/Strings.hpp"

#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "core/Utf8.hpp"

namespace rsf::str {

std::string trim(std::string_view s) {
  size_t a = 0, b = s.size();
  while (a < b && static_cast<unsigned char>(s[a]) <= ' ') ++a;
  while (b > a && static_cast<unsigned char>(s[b - 1]) <= ' ') --b;
  return std::string(s.substr(a, b - a));
}

std::vector<std::string> split(std::string_view s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i <= s.size(); ++i) {
    if (i == s.size() || s[i] == sep) {
      out.emplace_back(s.substr(start, i - start));
      start = i + 1;
    }
  }
  return out;
}

std::string join(const std::vector<std::string>& parts, std::string_view sep) {
  std::string out;
  for (size_t i = 0; i < parts.size(); ++i) {
    if (i) out += sep;
    out += parts[i];
  }
  return out;
}

bool startsWith(std::string_view s, std::string_view p) { return s.size() >= p.size() && s.substr(0, p.size()) == p; }
bool endsWith(std::string_view s, std::string_view p) {
  return s.size() >= p.size() && s.substr(s.size() - p.size()) == p;
}

std::string lowerAscii(std::string_view s) {
  std::string out(s);
  for (char& c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
  return out;
}

std::string replaceAll(std::string s, std::string_view from, std::string_view to) {
  if (from.empty()) return s;
  size_t pos = 0;
  while ((pos = s.find(from, pos)) != std::string::npos) {
    s.replace(pos, from.size(), to);
    pos += to.size();
  }
  return s;
}

std::string fmt(const char* f, ...) {
  va_list a;
  va_start(a, f);
  va_list b;
  va_copy(b, a);
  int n = std::vsnprintf(nullptr, 0, f, a);
  va_end(a);
  std::string out;
  if (n > 0) {
    out.resize(static_cast<size_t>(n) + 1);
    std::vsnprintf(out.data(), out.size(), f, b);
    out.resize(static_cast<size_t>(n));
  }
  va_end(b);
  return out;
}

std::string slugify(std::string_view utf8) {
  std::string folded = utf8::fold(utf8);
  std::string out;
  bool dash = false;
  for (char c : folded) {
    bool alnum = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    if (alnum) {
      out.push_back(c);
      dash = false;
    } else if (!out.empty() && !dash) {
      out.push_back('-');
      dash = true;
    }
  }
  while (!out.empty() && out.back() == '-') out.pop_back();
  if (out.size() > 48) out.resize(48);
  while (!out.empty() && out.back() == '-') out.pop_back();
  return out;
}

std::string thousands(long long v) {
  bool neg = v < 0;
  unsigned long long u = neg ? static_cast<unsigned long long>(-(v + 1)) + 1 : static_cast<unsigned long long>(v);
  std::string digits = std::to_string(u);
  std::string out;
  int count = 0;
  for (auto it = digits.rbegin(); it != digits.rend(); ++it) {
    if (count && count % 3 == 0) out.push_back('.');
    out.push_back(*it);
    ++count;
  }
  if (neg) out.push_back('-');
  return std::string(out.rbegin(), out.rend());
}

std::string decimal(double v, int digits) {
  std::string s = fmt("%.*f", digits, v);
  for (char& c : s)
    if (c == '.') c = ',';
  return s;
}

std::string money(double amount, std::string_view symbol) {
  std::string sign = amount < 0 ? "-" : "";
  double a = std::fabs(amount);
  std::string body;
  if (a >= 1e9) body = decimal(a / 1e9, a >= 1e10 ? 1 : 2) + " bi";
  else if (a >= 1e6) body = decimal(a / 1e6, a >= 1e8 ? 0 : 1) + " mi";
  else if (a >= 1e3) body = decimal(a / 1e3, 0) + " mil";
  else body = decimal(a, 0);
  return sign + std::string(symbol) + " " + body;
}

const char* currencyForCountry(std::string_view cc) {
  if (cc == "BRA") return "R$";
  if (cc == "ENG" || cc == "SCO" || cc == "WAL" || cc == "NIR") return "\xC2\xA3";  // £
  return "\xE2\x82\xAC";                                                           // €
}

bool parseHexColor(std::string_view hex, uint8_t& r, uint8_t& g, uint8_t& b) {
  if (!hex.empty() && hex[0] == '#') hex.remove_prefix(1);
  if (hex.size() != 6) return false;
  auto nib = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  int v[6];
  for (int i = 0; i < 6; ++i)
    if ((v[i] = nib(hex[static_cast<size_t>(i)])) < 0) return false;
  r = static_cast<uint8_t>(v[0] * 16 + v[1]);
  g = static_cast<uint8_t>(v[2] * 16 + v[3]);
  b = static_cast<uint8_t>(v[4] * 16 + v[5]);
  return true;
}

std::string hexColor(uint8_t r, uint8_t g, uint8_t b) { return fmt("#%02X%02X%02X", r, g, b); }

}  // namespace rsf::str
