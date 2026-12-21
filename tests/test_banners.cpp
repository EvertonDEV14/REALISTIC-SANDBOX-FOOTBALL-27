#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "core/Paths.hpp"
#include "leagues/Database.hpp"
#include "matchday/MatchBuilder.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "raylib.h"
#include "render/CrowdRenderer.hpp"
#include "storage/Settings.hpp"
#include "teams/Club.hpp"

using namespace rsf;

// Supporters' banners with a picture (Etapa 3, item 9): the optional picture
// of a club banner, how it reaches the match and how it is painted on the
// cloth hanging on the stands.

namespace {

bool near(Color a, Color b, int tol = 10) {
  return std::abs(a.r - b.r) <= tol && std::abs(a.g - b.g) <= tol && std::abs(a.b - b.b) <= tol;
}

// Bounding box of the pixels of `c` inside a region of an image.
Rectangle extentOf(const Image& img, Rectangle region, Color c) {
  int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
  for (int y = static_cast<int>(region.y); y < static_cast<int>(region.y + region.height); ++y)
    for (int x = static_cast<int>(region.x); x < static_cast<int>(region.x + region.width); ++x)
      if (near(GetImageColor(img, x, y), c)) {
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x);
        y1 = std::max(y1, y);
      }
  if (x1 < 0) return {0, 0, 0, 0};
  return {static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1 - x0 + 1), static_cast<float>(y1 - y0 + 1)};
}

const Color kBlue{0, 0, 255, 255};  // raylib's BLUE is not pure blue

Rectangle cell(int k) {
  return {0.0f, static_cast<float>(k * render::kBannerCellHeightPixels), static_cast<float>(render::kBannerCellPixels),
          static_cast<float>(render::kBannerCellHeightPixels)};
}

void writeSquare(const std::filesystem::path& file, Color c) {
  std::filesystem::create_directories(file.parent_path());
  Image img = GenImageColor(64, 64, c);
  REQUIRE(ExportImage(img, pathToUtf8(file).c_str()));
  UnloadImage(img);
}

}  // namespace

TEST_CASE("faixas: imagem opcional na faixa do clube; saves antigos são lidos como antes") {
  Club c;
  c.id = "rsf-faixas";
  c.name = "Faixas FC";
  c.primary = Rgb{200, 0, 0};
  c.secondary = Rgb{255, 255, 255};
  c.matchday.banners = {{"RAÇA", Rgb{9, 9, 9}, Rgb{250, 250, 0}, ""},
                        {"", Rgb{1, 2, 3}, Rgb{4, 5, 6}, "media/banners/escudo.png"},
                        {"FORÇA", Rgb{7, 8, 9}, Rgb{10, 11, 12}, "media/banners/logo.png"}};
  Json j = clubToJson(c);
  const Json& bs = j["matchday"]["banners"];
  REQUIRE(bs.size() == 3);
  CHECK(!bs[0].contains("image"));  // a text banner keeps the old format
  CHECK_EQ(bs[1]["image"].get<std::string>(), std::string("media/banners/escudo.png"));

  Club back;
  std::string err;
  REQUIRE(clubFromJson(j, back, &err));
  REQUIRE(back.matchday.banners.size() == 3);
  CHECK(back.matchday.banners[0].image.empty());
  CHECK(back.matchday.banners[1].text.empty());  // a picture alone is a banner
  CHECK_EQ(back.matchday.banners[1].image, std::string("media/banners/escudo.png"));
  CHECK_EQ(back.matchday.banners[2].text, std::string("FORÇA"));
  CHECK_EQ(back.matchday.banners[2].image, std::string("media/banners/logo.png"));
  CHECK(back.matchday.banners[2].background == (Rgb{7, 8, 9}));
  CHECK(clubToJson(back)["matchday"]["banners"] == bs);  // nothing lost on the way

  // a save from before pictures (no "image" key) and a banner with neither
  // text nor picture
  Json old = j;
  for (Json& b : old["matchday"]["banners"]) b.erase("image");
  old["matchday"]["banners"][1]["text"] = "";
  Club o;
  REQUIRE(clubFromJson(old, o, &err));
  REQUIRE(o.matchday.banners.size() == 2);
  CHECK_EQ(o.matchday.banners[0].text, std::string("RAÇA"));
  CHECK_EQ(o.matchday.banners[1].text, std::string("FORÇA"));
  CHECK(o.matchday.banners[0].image.empty() && o.matchday.banners[1].image.empty());
}

TEST_CASE("faixas: na partida a imagem vai com caminho completo; arquivo sumido deixa só o texto") {
  AppPaths p;
  p.root = rsftest::root();
  p.saves = rsftest::tempDir("banners-paths");
  writeSquare(p.saves / "media" / "banners" / "escudo.png", RED);
  Club c;
  c.name = "Faixas FC";
  c.primary = Rgb{200, 0, 0};
  c.secondary = Rgb{255, 255, 255};
  Rgb bg{0, 0, 120}, fg{255, 255, 255};
  c.matchday.banners = {{"", bg, fg, "media/banners/escudo.png"},       // the picture alone
                        {"FORÇA", bg, fg, "media/banners/sumiu.png"},   // picture gone: the text stays
                        {"", bg, fg, "media/banners/sumiu.png"},        // nothing left: skipped
                        {"   ", bg, fg, ""}};                            // blank: skipped
  Kit kit;
  render::CrowdSide s = matchday::crowdSideFor(c, kit, &p);
  REQUIRE(s.banners.size() == 2);
  CHECK(s.banners[0].text.empty());
  CHECK(pathFromUtf8(s.banners[0].image) == p.saves / "media" / "banners" / "escudo.png");
  CHECK_EQ(s.banners[1].text, std::string("FORÇA"));
  CHECK(s.banners[1].image.empty());

  // without the game folder the pictures are left out (texts only)
  render::CrowdSide noPaths = matchday::crowdSideFor(c, kit);
  REQUIRE(noPaths.banners.size() == 1);
  CHECK_EQ(noPaths.banners[0].text, std::string("FORÇA"));
}

TEST_CASE("faixas: a imagem fica inteira e sem distorção no pano pendurado na arquibancada") {
  auto dir = rsftest::tempDir("banners-paint");
  writeSquare(dir / "quadrado.png", RED);
  std::string square = pathToUtf8(dir / "quadrado.png");
  render::CrowdBanner pictureOnly{"", Rgb{0, 0, 0}, Rgb{255, 255, 255}, square};
  render::CrowdBanner textOnly{"RAÇA", Rgb{0, 0, 255}, Rgb{255, 255, 0}, ""};
  render::CrowdBanner both{"FORÇA", Rgb{0, 128, 0}, Rgb{255, 255, 255}, square};
  render::CrowdBanner missing{"VAMOS", Rgb{0, 0, 255}, Rgb{255, 255, 0}, pathToUtf8(dir / "sumiu.png")};
  std::vector<render::BannerCell> cells{{pictureOnly, 9.0f, 1.35f},
                                        {textOnly, 9.0f, 1.35f},
                                        {both, 9.0f, 0.95f},
                                        {missing, 9.0f, 1.35f},
                                        {pictureOnly, 4.5f, 1.35f}};
  render::SceneFont noFont;  // texts are skipped without a font (no window needed)
  Image atlas = render::paintBannerAtlas(cells, noFont);
  REQUIRE(atlas.width == render::kBannerCellPixels);
  // 5 cells of 64 rows in a power-of-two height (WebGL 1 mipmaps); the
  // padding repeats the last row
  REQUIRE(atlas.height == 512);
  for (int x : {10, 256, 500})
    CHECK(near(GetImageColor(atlas, x, 400), GetImageColor(atlas, x, 5 * render::kBannerCellHeightPixels - 1), 0));

  // 1) the picture alone takes the cloth's whole height and is as wide as the
  // cloth's proportion asks: a texel of a 9 × 1.35 m cloth is 9/512 m wide and
  // 1.35/64 m tall, so a square 1.35 m picture is 1.35 / (9/512) = 76.8
  // texels wide (it looks square in 3D), centred, black bands around it
  Rectangle r0 = extentOf(atlas, cell(0), RED);
  CHECK(std::fabs(r0.width - 76.8f) <= 1.5f);
  CHECK(std::fabs(r0.height - 64.0f) <= 0.5f);
  CHECK(std::fabs((r0.x + r0.width / 2) - 256.0f) <= 1.5f);
  CHECK(near(GetImageColor(atlas, 20, 32), BLACK));
  // the same picture on a cloth half as wide takes twice the texels
  Rectangle r4 = extentOf(atlas, cell(4), RED);
  CHECK(std::fabs(r4.width - 153.6f) <= 1.5f);
  CHECK(std::fabs(r4.height - 64.0f) <= 0.5f);

  // 2) a text banner as before: background and a stripe near each edge
  CHECK(near(GetImageColor(atlas, 256, 64 + 3), YELLOW));
  CHECK(near(GetImageColor(atlas, 256, 64 + 60), YELLOW));
  CHECK(near(GetImageColor(atlas, 256, 64 + 32), kBlue));
  CHECK(extentOf(atlas, cell(1), RED).width == 0.0f);

  // 3) picture and text keep the stripes; the picture stays between them,
  // whole (0.95 m cloth: 50 texels tall = 0.742 m, so 42.2 texels wide)
  CHECK(near(GetImageColor(atlas, 500, 128 + 3), WHITE));
  Rectangle r2 = extentOf(atlas, cell(2), RED);
  CHECK(r2.y >= 128 + 7.0f);
  CHECK(r2.y + r2.height <= 128 + 57.0f);
  CHECK(std::fabs(r2.height - 50.0f) <= 0.5f);
  CHECK(std::fabs(r2.width - 42.2f) <= 1.5f);

  // 4) a picture that cannot be read leaves the text banner
  CHECK(near(GetImageColor(atlas, 256, 192 + 3), YELLOW));
  CHECK(near(GetImageColor(atlas, 256, 192 + 32), kBlue));
  CHECK(extentOf(atlas, cell(3), RED).width == 0.0f);
  UnloadImage(atlas);

  if (!rsftest::glWindow()) return;  // no display: the font needs the GPU
  render::SceneFont font;
  REQUIRE(font.load(pathToUtf8(rsftest::root() / "assets" / "fonts" / "BarlowCondensed-ExtraBold.ttf"), 64));
  Image withText = render::paintBannerAtlas({{both, 9.0f, 1.35f}}, font);
  // the picture is a logo at the left, the text (white) to its right
  Rectangle logo = extentOf(withText, cell(0), RED);
  CHECK(logo.width > 10.0f);
  CHECK(logo.x < 12.0f);
  Rectangle text = extentOf(withText, {0, 9, 512, 46}, WHITE);  // between the stripes
  CHECK(text.width > 60.0f);
  CHECK(text.x > logo.x + logo.width);
  UnloadImage(withText);
  font.unload();
}

TEST_CASE("faixas: faixa com imagem salva no clube aparece na torcida da partida") {
  AppPaths p;
  p.root = rsftest::root();
  p.saves = rsftest::tempDir("banners-db");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(p, &err));
  const Club* fla = db.club("bra-flamengo");
  REQUIRE(fla != nullptr);
  writeSquare(p.saves / "media" / "banners" / "torcida.png", RED);
  Club edited = *fla;
  edited.matchday.banners = {{"", fla->primary, fla->secondary, "media/banners/torcida.png"},
                             {"SEMPRE", fla->secondary, fla->primary, ""}};
  REQUIRE(db.saveClub(edited, &err));

  // after a restart
  Database again;
  REQUIRE(again.loadAll(p, &err));
  const Club* saved = again.club("bra-flamengo");
  REQUIRE(saved != nullptr);
  REQUIRE(saved->matchday.banners.size() == 2);
  CHECK_EQ(saved->matchday.banners[0].image, std::string("media/banners/torcida.png"));

  Settings prefs;
  MatchSetup m;
  m.home.clubId = "bra-flamengo";
  m.away.clubId = "bra-palmeiras";
  prepareMatchDefaults(again, m, prefs);
  matchday::MatchBundle b = matchday::buildMatch(again, m, prefs, again.paths());
  const auto& home = b.scene.crowd.home.banners;
  REQUIRE(home.size() == 2);
  CHECK(pathFromUtf8(home[0].image) == p.saves / "media" / "banners" / "torcida.png");
  CHECK_EQ(home[1].text, std::string("SEMPRE"));
  CHECK(b.scene.crowd.away.banners.empty());  // Palmeiras keeps the banners made from its name
}
