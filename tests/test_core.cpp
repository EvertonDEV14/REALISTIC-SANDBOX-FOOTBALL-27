#include "TestFramework.hpp"
#include "core/Color.hpp"
#include "core/Date.hpp"
#include "core/Json.hpp"
#include "core/Paths.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "core/Utf8.hpp"

using namespace rsf;

TEST_CASE("utf8: decodificação e codificação") {
  std::string s = "São Paulo – Grêmio ʻ";
  auto u = utf8::decode(s);
  CHECK_EQ(utf8::encode(u), s);
  CHECK_EQ(utf8::length("Ñandú"), static_cast<size_t>(5));
  CHECK(utf8::isValid("Atlético"));
  CHECK(!utf8::isValid(std::string("\xC3\x28", 2)));
  std::string t = "Coração";
  utf8::popBack(t);
  CHECK_EQ(t, std::string("Coraçã"));
}

TEST_CASE("utf8: maiúsculas, minúsculas e busca sem acentos") {
  CHECK_EQ(utf8::upper("são paulo ğ ș"), std::string("SÃO PAULO Ğ Ș"));
  CHECK_EQ(utf8::lower("ÁRVORE ÇÃ Ł"), std::string("árvore çã ł"));
  CHECK_EQ(utf8::fold("Atlético-MG Øystein Ğ Ș"), std::string("atletico-mg oystein g s"));
  CHECK(utf8::containsFolded("Grêmio Foot-Ball", "gremio"));
  CHECK(!utf8::containsFolded("Palmeiras", "flamengo"));
}

TEST_CASE("strings: slug, milhares, dinheiro, cores") {
  CHECK_EQ(str::slugify("São Paulo FC!"), std::string("sao-paulo-fc"));
  CHECK_EQ(str::slugify("  "), std::string(""));
  CHECK_EQ(str::thousands(1234567), std::string("1.234.567"));
  CHECK_EQ(str::thousands(-1000), std::string("-1.000"));
  CHECK_EQ(str::money(12.5e6, "R$"), std::string("R$ 12,5 mi"));
  CHECK_EQ(str::money(1.25e9, "€"), std::string("€ 1,25 bi"));
  CHECK_EQ(str::money(850e3, "£"), std::string("£ 850 mil"));
  uint8_t r, g, b;
  CHECK(str::parseHexColor("#C8102E", r, g, b));
  CHECK_EQ(static_cast<int>(r), 0xC8);
  CHECK(!str::parseHexColor("#12345", r, g, b));
  CHECK_EQ(Rgb::hex("#00ff85").toHex(), std::string("#00FF85"));
  CHECK(Rgb{255, 255, 255}.isLight());
  CHECK(!Rgb{20, 20, 60}.isLight());
}

TEST_CASE("datas: conversões, dia da semana e idade") {
  auto d = Date::parse("2026-08-21");
  REQUIRE(d.has_value());
  CHECK_EQ(d->weekday(), 4);  // sexta-feira
  CHECK_EQ(Date::fromDays(d->toDays()).iso(), std::string("2026-08-21"));
  CHECK_EQ(d->addDays(11).iso(), std::string("2026-09-01"));
  CHECK_EQ((Date{2028, 2, 28}.addDays(1).iso()), std::string("2028-02-29"));
  CHECK(!Date::parse("2026-02-30").has_value());
  CHECK(!Date::parse("abc").has_value());
  CHECK_EQ(ageOn(Date{1995, 8, 21}, Date{2026, 8, 20}), 30);
  CHECK_EQ(ageOn(Date{1995, 8, 21}, Date{2026, 8, 21}), 31);
  CHECK_EQ(d->br(), std::string("21/08/2026"));
  CHECK_EQ(d->longPt(), std::string("sexta-feira, 21 de agosto de 2026"));
}

#ifdef _WIN32
// Windows gives main() its arguments in the ANSI code page; the game reads the
// wide command line instead and converts it with this helper.
TEST_CASE("windows: texto largo vira UTF-8 (argumentos com acentos)") {
  CHECK_EQ(utf8FromWide(L"Jo\u00e3o"), std::string("João"));
  CHECK_EQ(utf8FromWide(L"C:\\Jogos\\S\u00e3o Paulo\\gol \U0001F600"), std::string("C:\\Jogos\\São Paulo\\gol 😀"));
  CHECK(utf8FromWide(L"").empty());
  CHECK_EQ(pathToUtf8(pathFromUtf8(utf8FromWide(L"a\u00e7\u00e3o.json"))), std::string("ação.json"));
}
#endif

TEST_CASE("json: gravação atômica e leitura") {
  auto dir = rsftest::tempDir("json");
  // Non-ASCII names go through pathFromUtf8: a narrow literal would be read in the
  // ANSI code page on Windows, which is exactly the bug this test guards against.
  auto file = dir / pathFromUtf8("pasta com espaço") / pathFromUtf8("ação.json");
  Json j{{"nome", "Grêmio"}, {"valor", 3}};
  std::string err;
  REQUIRE(saveJsonFile(file, j, &err, true));
  REQUIRE(saveJsonFile(file, Json{{"nome", "Inter"}}, &err, true));
  Json back;
  REQUIRE(loadJsonFile(file, back, &err));
  CHECK_EQ(jstr(back, "nome"), std::string("Inter"));
  CHECK(std::filesystem::exists(std::filesystem::path(file).concat(".bak")));
  CHECK(!std::filesystem::exists(std::filesystem::path(file).concat(".tmp")));
  // invalid JSON reports an error instead of throwing
  std::string bad = "{ \"a\": ";
  writeFileBytes(dir / "ruim.json", bad.data(), bad.size());
  CHECK(!loadJsonFile(dir / "ruim.json", back, &err));
  CHECK(!err.empty());
  Json textValue = Json{{"x", "texto"}};
  CHECK_EQ(jint(textValue, "x", 7), 7);
  std::filesystem::remove_all(dir);
}

TEST_CASE("ids únicos e gerador determinístico") {
  CHECK(makeUniqueId("career") != makeUniqueId("career"));
  CHECK(str::startsWith(makeUniqueId("crest"), "crest-"));
  Rng a(42), b(42);
  for (int i = 0; i < 5; ++i) CHECK_EQ(a.next(), b.next());
}
