#pragma once
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace rsf {

// Calendar date (proleptic Gregorian). Days are counted from 1970-01-01.
struct Date {
  int year = 2026;
  int month = 1;
  int day = 1;

  static std::optional<Date> parse(std::string_view iso);  // "YYYY-MM-DD"
  static Date fromDays(int days);
  static bool valid(int y, int m, int d);
  static int daysInMonth(int y, int m);

  int toDays() const;
  Date addDays(int n) const;
  int weekday() const;  // 0 = segunda-feira ... 6 = domingo
  std::string iso() const;
  std::string br() const;        // "22/08/2026"
  std::string longPt() const;    // "sábado, 22 de agosto de 2026"
  std::string shortPt() const;   // "22 AGO"

  auto operator<=>(const Date&) const = default;
};

int ageOn(const Date& birth, const Date& on);
const char* monthNamePt(int month);       // "agosto"
const char* monthShortPt(int month);      // "AGO"
const char* weekdayNamePt(int weekday);   // "sábado"
const char* weekdayShortPt(int weekday);  // "SÁB"

}  // namespace rsf
