#include "core/Date.hpp"

#include <cstdio>

namespace rsf {

namespace {
// Howard Hinnant's civil-from-days algorithms.
int daysFromCivil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int>(doe) - 719468;
}
}  // namespace

bool Date::valid(int y, int m, int d) { return m >= 1 && m <= 12 && d >= 1 && d <= daysInMonth(y, m); }

int Date::daysInMonth(int y, int m) {
  static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (m < 1 || m > 12) return 30;
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return kDays[m - 1];
}

std::optional<Date> Date::parse(std::string_view s) {
  if (s.size() < 10) return std::nullopt;
  int y = 0, m = 0, d = 0;
  auto num = [&](size_t a, size_t n, int& out) {
    out = 0;
    for (size_t i = a; i < a + n; ++i) {
      if (s[i] < '0' || s[i] > '9') return false;
      out = out * 10 + (s[i] - '0');
    }
    return true;
  };
  if (!num(0, 4, y) || s[4] != '-' || !num(5, 2, m) || s[7] != '-' || !num(8, 2, d)) return std::nullopt;
  if (!valid(y, m, d)) return std::nullopt;
  return Date{y, m, d};
}

int Date::toDays() const { return daysFromCivil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)); }

Date Date::fromDays(int z) {
  z += 719468;
  const int era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int y = static_cast<int>(yoe) + era * 400;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  const unsigned d = doy - (153 * mp + 2) / 5 + 1;
  const unsigned m = mp < 10 ? mp + 3 : mp - 9;
  return Date{y + (m <= 2), static_cast<int>(m), static_cast<int>(d)};
}

Date Date::addDays(int n) const { return fromDays(toDays() + n); }

int Date::weekday() const {
  int z = toDays();  // 1970-01-01 was a Thursday (index 3)
  int w = (z + 3) % 7;
  return w < 0 ? w + 7 : w;
}

std::string Date::iso() const {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
  return buf;
}

std::string Date::br() const {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%02d/%02d/%04d", day, month, year);
  return buf;
}

std::string Date::longPt() const {
  return std::string(weekdayNamePt(weekday())) + ", " + std::to_string(day) + " de " + monthNamePt(month) + " de " +
         std::to_string(year);
}

std::string Date::shortPt() const {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02d", day);
  return std::string(buf) + " " + monthShortPt(month);
}

int ageOn(const Date& b, const Date& on) {
  int age = on.year - b.year;
  if (on.month < b.month || (on.month == b.month && on.day < b.day)) --age;
  return age;
}

const char* monthNamePt(int m) {
  static const char* k[] = {"janeiro", "fevereiro", "março", "abril", "maio", "junho",
                            "julho", "agosto", "setembro", "outubro", "novembro", "dezembro"};
  return (m >= 1 && m <= 12) ? k[m - 1] : "?";
}

const char* monthShortPt(int m) {
  static const char* k[] = {"JAN", "FEV", "MAR", "ABR", "MAI", "JUN", "JUL", "AGO", "SET", "OUT", "NOV", "DEZ"};
  return (m >= 1 && m <= 12) ? k[m - 1] : "?";
}

const char* weekdayNamePt(int w) {
  static const char* k[] = {"segunda-feira", "terça-feira", "quarta-feira", "quinta-feira",
                            "sexta-feira", "sábado", "domingo"};
  return (w >= 0 && w <= 6) ? k[w] : "?";
}

const char* weekdayShortPt(int w) {
  static const char* k[] = {"SEG", "TER", "QUA", "QUI", "SEX", "SÁB", "DOM"};
  return (w >= 0 && w <= 6) ? k[w] : "?";
}

}  // namespace rsf
