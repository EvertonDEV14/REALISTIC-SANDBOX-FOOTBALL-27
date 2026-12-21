#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "TestFramework.hpp"
#include "TestWindow.hpp"
#include "ads/AdCatalog.hpp"
#include "core/ImageType.hpp"
#include "core/Paths.hpp"
#include "core/Utf8.hpp"
#include "imports/MediaLibrary.hpp"
#include "imports/MediaValidator.hpp"
#include "leagues/Database.hpp"
#include "matchday/MatchBuilder.hpp"
#include "quickmatch/MatchSetup.hpp"
#include "raylib.h"
#include "render/SignArt.hpp"
#include "render/StadiumModel.hpp"
#include "storage/Settings.hpp"

using namespace rsf;

namespace {

AdSpec textAd(const std::string& t) {
  AdSpec a;
  a.text = t;
  return a;
}

AdSpec imageAd(const std::string& file, AdFit fit = AdFit::Contain) {
  AdSpec a;
  a.image = file;
  a.fit = fit;
  return a;
}

AdMatch sampleMatch() {
  AdMatch m;
  m.competitionId = "bra-serie-a";
  m.homeClubId = "bra-flamengo";
  m.stadiumId = "maracana";
  m.homeName = "Flamengo";
  m.awayName = "Palmeiras";
  m.stadiumName = "Maracanã";
  m.competitionName = "Brasileirão 2026";
  m.homeA = Rgb{200, 16, 46};
  m.homeB = Rgb{12, 12, 12};
  m.awayA = Rgb{0, 110, 60};
  m.awayB = Rgb{255, 255, 255};
  return m;
}

std::vector<std::string> texts(const std::vector<ResolvedAd>& v) {
  std::vector<std::string> out;
  for (const ResolvedAd& r : v) out.push_back(r.ad.text);
  return out;
}

bool near(Color a, Color b, int tol = 6) {
  return std::abs(a.r - b.r) <= tol && std::abs(a.g - b.g) <= tol && std::abs(a.b - b.b) <= tol;
}

// Bounding box of the pixels of `c` inside a region of an image.
Rectangle extentOf(const Image& img, Rectangle region, Color c) {
  int x0 = 1 << 30, y0 = 1 << 30, x1 = -1, y1 = -1;
  for (int y = static_cast<int>(region.y); y < static_cast<int>(region.y + region.height); ++y)
    for (int x = static_cast<int>(region.x); x < static_cast<int>(region.x + region.width); ++x)
      if (near(GetImageColor(img, x, y), c, 10)) {
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x);
        y1 = std::max(y1, y);
      }
  if (x1 < 0) return {0, 0, 0, 0};
  return {static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1 - x0 + 1), static_cast<float>(y1 - y0 + 1)};
}

}  // namespace

// ---------------------------------------------------------------------------
// Image formats
// ---------------------------------------------------------------------------
TEST_CASE("imagens: assinaturas de PNG, JPG, BMP, GIF, QOI, PSD e TGA") {
  auto type = [](const std::string& bytes, std::string_view ext = {}) {
    std::vector<unsigned char> b(bytes.begin(), bytes.end());
    b.resize(std::max<size_t>(b.size(), 32), 0);
    const char* t = imageFileType(b.data(), b.size(), ext);
    return std::string(t ? t : "nenhum");
  };
  CHECK_EQ(type("\x89PNG\r\n\x1a\n"), std::string(".png"));
  CHECK_EQ(type("\xFF\xD8\xFF\xE0"), std::string(".jpg"));
  CHECK_EQ(type("BM"), std::string(".bmp"));
  CHECK_EQ(type("GIF89a"), std::string(".gif"));
  CHECK_EQ(type("GIF87a"), std::string(".gif"));
  CHECK_EQ(type("qoif"), std::string(".qoi"));
  CHECK_EQ(type("8BPS"), std::string(".psd"));
  CHECK_EQ(type("isto não é uma imagem"), std::string("nenhum"));
  // TGA has no signature: only a .tga file with a sane header counts
  std::string tga(18, '\0');
  tga[2] = 2;            // uncompressed true colour
  tga[12] = 16;          // width 16
  tga[14] = 8;           // height 8
  tga[16] = 32;          // 32 bits per pixel
  CHECK_EQ(type(tga, ".tga"), std::string(".tga"));
  CHECK_EQ(type(tga, ".png"), std::string("nenhum"));
  std::string badTga = tga;
  badTga[2] = 7;  // no such image type
  CHECK_EQ(type(badTga, ".tga"), std::string("nenhum"));
  CHECK(imageFileType(nullptr, 0, ".png") == nullptr);
}

TEST_CASE("imagens: BMP, TGA, QOI e GIF entram na biblioteca convertidos para PNG, sem perder pixels") {
  AppPaths paths;
  paths.root = rsftest::root();
  paths.saves = rsftest::tempDir("ads-formats");
  auto src = rsftest::tempDir("ads-formats-src");
  // a 40×20 picture: left half red, right half blue
  Image img = GenImageColor(40, 20, RED);
  ImageDrawRectangle(&img, 20, 0, 20, 20, BLUE);
  MediaLibrary lib;
  std::string warn, err;
  REQUIRE(lib.load(paths, &warn));
  for (const char* ext : {".bmp", ".tga", ".qoi"}) {
    std::string name = std::string("placa") + ext;
    std::filesystem::path file = src / name;
    REQUIRE(ExportImage(img, pathToUtf8(file).c_str()));
    MediaValidation v = validateImageFile(file);
    CHECK(v.ok);
    CHECK_EQ(v.probe.width, 40);
    CHECK_EQ(v.probe.height, 20);
    auto item = lib.addFile(file, MediaKind::AdBoard, v.probe, &err);
    REQUIRE(item.has_value());
    CHECK_EQ(item->format, std::string("png"));
    CHECK_EQ(item->originalName, name);
    CHECK(item->file.find("media/ads/") == 0);
    CHECK(item->file.size() > 4 && item->file.substr(item->file.size() - 4) == ".png");
    // the stored copy is a real PNG with the same pixels
    std::vector<unsigned char> bytes;
    REQUIRE(readFileBytes(paths.saves / pathFromUtf8(item->file), bytes));
    REQUIRE(imageFileType(bytes.data(), bytes.size()) != nullptr);
    CHECK_EQ(std::string(imageFileType(bytes.data(), bytes.size())), std::string(".png"));
    Image back = LoadImageFromMemory(".png", bytes.data(), static_cast<int>(bytes.size()));
    REQUIRE(back.data != nullptr);
    CHECK_EQ(back.width, 40);
    CHECK_EQ(back.height, 20);
    CHECK(near(GetImageColor(back, 5, 10), RED));
    CHECK(near(GetImageColor(back, 35, 10), BLUE));
    UnloadImage(back);
  }
  UnloadImage(img);

  // GIF (first frame): a 1×1 red pixel
  const unsigned char gif[] = {'G',  'I',  'F',  '8',  '9',  'a',  0x01, 0x00, 0x01, 0x00, 0x80, 0x00, 0x00, 0xFF,
                               0x00, 0x00, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00,
                               0x00, 0x02, 0x02, 0x44, 0x01, 0x00, 0x3B};
  std::vector<unsigned char> bytes(gif, gif + sizeof(gif));
  std::string ext = ".gif";
  REQUIRE(normalizeImageBytes(bytes, ext, &err));
  CHECK_EQ(ext, std::string(".png"));
  Image g = LoadImageFromMemory(".png", bytes.data(), static_cast<int>(bytes.size()));
  REQUIRE(g.data != nullptr);
  CHECK_EQ(g.width, 1);
  CHECK(near(GetImageColor(g, 0, 0), Color{255, 0, 0, 255}));
  UnloadImage(g);

  // PNG and JPG stay as they are; a PNG saved as .jpg is kept as .png
  Image p = GenImageColor(8, 8, GREEN);
  int size = 0;
  unsigned char* png = ExportImageToMemory(p, ".png", &size);
  UnloadImage(p);
  REQUIRE(png != nullptr);
  std::vector<unsigned char> pb(png, png + size);
  MemFree(png);
  std::vector<unsigned char> before = pb;
  std::string pext = ".jpg";
  REQUIRE(normalizeImageBytes(pb, pext, &err));
  CHECK_EQ(pext, std::string(".png"));
  CHECK(pb == before);

  // not an image (even with an accepted extension)
  std::string text = "isto não é uma imagem";
  std::vector<unsigned char> tb(text.begin(), text.end());
  std::string bext = ".bmp";
  CHECK(!normalizeImageBytes(tb, bext, &err));
  CHECK(!err.empty());
  writeFileBytes(src / "falso.bmp", text.data(), text.size());
  CHECK(!validateImageFile(src / "falso.bmp").ok);
  CHECK(!validateImageFile(src / "imagem.webp").ok);  // formats raylib cannot read are refused up front
  CHECK(isSupportedImageExtension(".tga"));
  CHECK(!isSupportedImageExtension(".webp"));
  CHECK(supportedImageFormatsLabel().find("BMP") != std::string::npos);
  // the new kinds keep their keys (saved in media.json) and are images
  CHECK(mediaKindFromKey("adBoard") == MediaKind::AdBoard);
  CHECK(mediaKindFromKey("bannerImage") == MediaKind::BannerImage);
  CHECK(isImageKind(MediaKind::AdBoard));
  CHECK(mediaKindFromKey("bootModel") == MediaKind::BootModel);  // the old ones did not move
}

// ---------------------------------------------------------------------------
// Catalog
// ---------------------------------------------------------------------------
TEST_CASE("placas: catálogo salva e carrega listas por padrão, competição, clube e estádio") {
  AdCatalog c;
  AdList comp;
  comp.scope = AdScope::Competition;
  comp.id = "bra-serie-a";
  comp.exclusive = true;
  AdSpec logo = imageAd("media/ads/liga.png", AdFit::Cover);
  logo.text = "LIGA";
  logo.background = Rgb{1, 2, 3};
  logo.color = Rgb{250, 251, 252};
  comp.ads = {logo, textAd("FUTEBOL LIMPO")};
  c.put(comp);
  AdList club;
  club.scope = AdScope::Club;
  club.id = "bra-flamengo";
  AdSpec home = textAd("SÓCIO {casa}");
  home.colors = AdColors::Home;
  club.ads = {home};
  c.put(club);
  AdList def;
  def.scope = AdScope::Default;
  def.id = "ignorado";  // the default list has no id
  def.ads = {textAd("SUA MARCA AQUI")};
  c.put(def);
  CHECK_EQ(c.lists().size(), static_cast<size_t>(3));
  CHECK(c.find(AdScope::Default, "") != nullptr);
  CHECK(c.find(AdScope::Default, "qualquer") != nullptr);
  CHECK(c.find(AdScope::Stadium, "maracana") == nullptr);
  CHECK_EQ(c.countFor(AdScope::Club), static_cast<size_t>(1));

  auto dir = rsftest::tempDir("ads-catalog");
  auto file = dir / "universes" / "default" / "ads.json";
  std::string err;
  REQUIRE(c.save(file, &err));
  AdCatalog back;
  REQUIRE(back.load(file, &err));
  REQUIRE(back.lists().size() == c.lists().size());
  for (size_t i = 0; i < c.lists().size(); ++i) CHECK(back.lists()[i] == c.lists()[i]);
  const AdList* bc = back.find(AdScope::Competition, "bra-serie-a");
  REQUIRE(bc != nullptr);
  CHECK(bc->exclusive);
  CHECK(bc->ads[0].fit == AdFit::Cover);
  CHECK_EQ(bc->ads[0].image, std::string("media/ads/liga.png"));
  CHECK(bc->ads[0].background == (Rgb{1, 2, 3}));
  CHECK(back.find(AdScope::Club, "bra-flamengo")->ads[0].colors == AdColors::Home);

  // replacing and removing
  club.ads.push_back(textAd("NAÇÃO"));
  c.put(club);
  CHECK_EQ(c.find(AdScope::Club, "bra-flamengo")->ads.size(), static_cast<size_t>(2));
  club.ads.clear();
  c.put(club);  // a list without ads is removed
  CHECK(c.find(AdScope::Club, "bra-flamengo") == nullptr);
  CHECK(c.remove(AdScope::Competition, "bra-serie-a"));
  CHECK(!c.remove(AdScope::Competition, "bra-serie-a"));

  // limits: 8 ads per list, 32 characters per text, empty ads dropped
  AdList big;
  big.scope = AdScope::Stadium;
  big.id = "maracana";
  for (int i = 0; i < 12; ++i) big.ads.push_back(textAd("ANÚNCIO " + std::to_string(i)));
  big.ads.insert(big.ads.begin(), AdSpec{});
  big.ads.push_back(textAd(std::string(60, 'X')));
  c.put(big);
  const AdList* st = c.find(AdScope::Stadium, "maracana");
  REQUIRE(st != nullptr);
  CHECK_EQ(static_cast<int>(st->ads.size()), kAdSlots);
  CHECK_EQ(st->ads[0].text, std::string("ANÚNCIO 0"));
  AdList longText;
  longText.scope = AdScope::Club;
  longText.id = "x";
  longText.ads = {textAd("ÁÉÍÓÚ" + std::string(40, 'A'))};
  c.put(longText);
  CHECK_EQ(utf8::length(c.find(AdScope::Club, "x")->ads[0].text), static_cast<size_t>(kMaxAdText));
}

TEST_CASE("placas: arquivo ausente, danificado ou de versão nova não quebra o jogo") {
  auto dir = rsftest::tempDir("ads-files");
  AdCatalog c;
  std::string err;
  CHECK(c.load(dir / "nao-existe.json", &err));  // old saves: no file, no lists
  CHECK(c.empty());
  std::string broken = "{ \"lists\": [ { \"scope\": ";
  writeFileBytes(dir / "quebrado.json", broken.data(), broken.size());
  CHECK(!c.load(dir / "quebrado.json", &err));
  CHECK(!err.empty());
  CHECK(c.empty());
  // unknown scopes and keys of a newer version are skipped, the rest is read
  Json j = Json::parse(R"({"version": 9, "extra": 1, "lists": [
      {"scope": "torneio", "id": "copa", "ads": [{"text": "COPA"}]},
      {"scope": "club", "ads": [{"text": "SEM ID"}]},
      {"scope": "stadium", "id": "maracana", "ads": [{"text": "MARACANÃ", "fit": "desconhecido", "colors": "away", "novo": true},
                                                      {"text": ""}, 5]}]})");
  REQUIRE(c.fromJson(j, &err));
  REQUIRE(c.lists().size() == 1);
  const AdList* st = c.find(AdScope::Stadium, "maracana");
  REQUIRE(st != nullptr);
  REQUIRE(st->ads.size() == 1);
  CHECK(st->ads[0].fit == AdFit::Contain);
  CHECK(st->ads[0].colors == AdColors::Away);
  CHECK(!c.fromJson(Json::array(), &err));
}

// ---------------------------------------------------------------------------
// Which ads a match shows
// ---------------------------------------------------------------------------
TEST_CASE("placas: sem listas salvas, as placas mostram o conjunto padrão de antes") {
  AdCatalog none;
  AdMatch m = sampleMatch();
  std::vector<ResolvedAd> slots = resolveAds(none, m);
  REQUIRE(static_cast<int>(slots.size()) == kAdSlots);
  std::vector<std::string> want{"FLAMENGO",  "REALISTIC SANDBOX FOOTBALL 27", "MARACANÃ", "FAIR PLAY",
                                "PALMEIRAS", "BRASILEIRÃO 2026",              "RESPEITO", "RSF27"};
  CHECK(texts(slots) == want);
  for (const ResolvedAd& r : slots) CHECK(r.from == AdScope::Default);
  // club colours: the home club's name on its colours, readable text
  CHECK(slots[0].ad.background == m.homeA);
  CHECK(colorDistance(slots[0].ad.color, slots[0].ad.background) >= 120.0f);
  CHECK(slots[4].ad.background == m.awayA);
  CHECK(slots[4].ad.color == m.awayB);
  // a name the match does not have drops that ad (editor previews have no visitor)
  m.awayName.clear();
  m.competitionName.clear();
  std::vector<ResolvedAd> preview = resolveAds(none, m);
  for (const ResolvedAd& r : preview) {
    CHECK(r.ad.text != std::string("PALMEIRAS"));
    CHECK(!r.ad.text.empty());
  }
  CHECK_EQ(preview[0].ad.text, std::string("FLAMENGO"));
  CHECK_EQ(preview[6].ad.text, std::string("FLAMENGO"));  // 6 ads repeated over the 8 slots
}

TEST_CASE("placas: competição, estádio e clube se revezam e o padrão completa as posições") {
  AdCatalog c;
  AdMatch m = sampleMatch();
  auto list = [&](AdScope scope, const std::string& id, std::vector<std::string> names) {
    AdList l;
    l.scope = scope;
    l.id = id;
    for (const std::string& n : names) l.ads.push_back(textAd(n));
    c.put(l);
  };
  list(AdScope::Competition, "bra-serie-a", {"C1", "C2", "C3"});
  list(AdScope::Stadium, "maracana", {"E1"});
  list(AdScope::Club, "bra-flamengo", {"T1", "T2"});
  list(AdScope::Club, "bra-palmeiras", {"VISITANTE"});      // the visitor's list is not used
  list(AdScope::Competition, "amistoso", {"AMISTOSO"});     // another competition
  std::vector<ResolvedAd> slots = resolveAds(c, m);
  std::vector<std::string> want{"C1", "E1", "T1", "C2", "T2", "C3", "FLAMENGO", "REALISTIC SANDBOX FOOTBALL 27"};
  CHECK(texts(slots) == want);
  CHECK(slots[0].from == AdScope::Competition);
  CHECK(slots[1].from == AdScope::Stadium);
  CHECK(slots[2].from == AdScope::Club);
  CHECK(slots[6].from == AdScope::Default);

  // an edited default list replaces the built-in one
  list(AdScope::Default, "", {"SUA MARCA AQUI"});
  slots = resolveAds(c, m);
  CHECK_EQ(slots[6].ad.text, std::string("SUA MARCA AQUI"));
  CHECK_EQ(slots[7].ad.text, std::string("C1"));  // nothing left: the ads repeat in order

  // friendly: the friendly list instead of the league's
  m.competitionId = kFriendlyCompetitionId;
  slots = resolveAds(c, m);
  CHECK_EQ(slots[0].ad.text, std::string("AMISTOSO"));

  // an exclusive list is shown alone: competition before stadium before club
  AdList ex;
  ex.scope = AdScope::Club;
  ex.id = "bra-flamengo";
  ex.exclusive = true;
  ex.ads = {textAd("SÓ O CLUBE")};
  c.put(ex);
  slots = resolveAds(c, m);
  for (const ResolvedAd& r : slots) CHECK_EQ(r.ad.text, std::string("SÓ O CLUBE"));
  AdList exStadium;
  exStadium.scope = AdScope::Stadium;
  exStadium.id = "maracana";
  exStadium.exclusive = true;
  exStadium.ads = {textAd("S1"), textAd("S2")};
  c.put(exStadium);
  slots = resolveAds(c, m);
  CHECK_EQ(slots[0].ad.text, std::string("S1"));
  CHECK_EQ(slots[1].ad.text, std::string("S2"));
  CHECK_EQ(slots[2].ad.text, std::string("S1"));
  m.competitionId = "bra-serie-a";
  AdList exComp;
  exComp.scope = AdScope::Competition;
  exComp.id = "bra-serie-a";
  exComp.exclusive = true;
  exComp.ads = {textAd("LIGA")};
  c.put(exComp);
  slots = resolveAds(c, m);
  CHECK_EQ(slots[3].ad.text, std::string("LIGA"));
  CHECK(slots[3].from == AdScope::Competition);
}

TEST_CASE("placas: textos com nomes da partida e cores dos clubes") {
  AdMatch m = sampleMatch();
  CHECK_EQ(expandAdText("VAI {casa}!", m), std::string("VAI FLAMENGO!"));
  CHECK_EQ(expandAdText("{casa} x {visitante}", m), std::string("FLAMENGO x PALMEIRAS"));
  CHECK_EQ(expandAdText("{estádio} · {competição}", m), std::string("MARACANÃ · BRASILEIRÃO 2026"));
  CHECK_EQ(expandAdText("{estadio}{estadio}", m), std::string("MARACANÃMARACANÃ"));
  CHECK_EQ(expandAdText("{outro}", m), std::string("{outro}"));
  bool missing = false;
  m.awayName.clear();
  expandAdText("{visitante}", m, &missing);
  CHECK(missing);

  AdCatalog c;
  AdList l;
  l.scope = AdScope::Club;
  l.id = "bra-flamengo";
  AdSpec a = textAd("{casa}");
  a.colors = AdColors::Away;
  AdSpec own = textAd("PRÓPRIAS");
  own.background = Rgb{9, 9, 9};
  own.color = Rgb{10, 10, 10};  // the editor's choice is kept as it is
  AdSpec pic = imageAd("media/ads/x.png");
  pic.text = "{visitante}";  // a picture is still shown when a name is missing
  l.ads = {a, own, pic};
  c.put(l);
  m = sampleMatch();
  std::vector<ResolvedAd> s = resolveAds(c, m);
  CHECK(s[0].ad.background == m.awayA);
  CHECK(s[1].ad.background == (Rgb{9, 9, 9}));
  CHECK(s[1].ad.color == (Rgb{10, 10, 10}));
  m.awayName.clear();
  s = resolveAds(c, m);
  bool picture = false;
  for (const ResolvedAd& r : s) picture = picture || r.ad.image == "media/ads/x.png";
  CHECK(picture);
  CHECK(readableOn(Rgb{250, 250, 250}, Rgb{245, 245, 245}) == (Rgb{20, 20, 24}));
  CHECK(readableOn(Rgb{10, 10, 10}, Rgb{12, 12, 12}) == (Rgb{250, 250, 250}));
  CHECK(readableOn(Rgb{10, 10, 10}, Rgb{250, 200, 0}) == (Rgb{250, 200, 0}));
}

// ---------------------------------------------------------------------------
// Painting without distortion
// ---------------------------------------------------------------------------
TEST_CASE("placas: imagens encaixadas sem distorção, em qualquer proporção") {
  // contain: the whole picture, centred, same proportion as the source
  for (auto [w, h] : {std::pair{300, 300}, std::pair{1000, 100}, std::pair{90, 400}, std::pair{4096, 64}}) {
    render::FitRects f = render::fitPicture(w, h, {0, 0, 512, 64}, false, 1.0f);
    CHECK(f.dst.width <= 512.01f);
    CHECK(f.dst.height <= 64.01f);
    CHECK(std::fabs(f.dst.width / f.dst.height - static_cast<float>(w) / h) < 1e-3f);
    CHECK(std::fabs(f.dst.x + f.dst.width * 0.5f - 256.0f) < 0.01f);
    CHECK(f.src.width == static_cast<float>(w));
  }
  // cover: fills the box and crops the source in the box's proportion
  render::FitRects c = render::fitPicture(300, 300, {10, 0, 512, 64}, true, 1.0f);
  CHECK(c.dst.x == 10.0f);
  CHECK(c.dst.width == 512.0f);
  CHECK(std::fabs(c.src.width / c.src.height - 512.0f / 64.0f) < 1e-3f);
  CHECK(std::fabs(c.src.x + c.src.width * 0.5f - 150.0f) < 0.01f);
  // world proportions: a square picture on a board slot is square in metres
  render::FitRects b = render::fitPicture(300, 300, {0, 0, 512, 64}, false, render::kBoardTexelAspect);
  float metresW = b.dst.width * render::kBoardSlotMetres / render::kBoardSlotPixels;
  float metresH = b.dst.height * render::kBoardFaceMetres / render::kBoardSlotHeightPixels;
  CHECK(std::fabs(metresW / metresH - 1.0f) < 1e-3f);
  CHECK(render::kBoardTexelAspect > 1.05f && render::kBoardTexelAspect < 1.15f);
}

TEST_CASE("placas: a textura das placas pinta imagem, faixas na cor de fundo e repete as posições") {
  auto dir = rsftest::tempDir("ads-atlas");
  // a square red picture and a wide one (left green, right blue)
  Image sq = GenImageColor(200, 200, RED);
  REQUIRE(ExportImage(sq, pathToUtf8(dir / "quadrado.png").c_str()));
  UnloadImage(sq);
  Image wide = GenImageColor(800, 50, GREEN);
  ImageDrawRectangle(&wide, 400, 0, 400, 50, BLUE);
  REQUIRE(ExportImage(wide, pathToUtf8(dir / "larga.png").c_str()));
  UnloadImage(wide);

  render::BoardContent bc;
  render::BoardAd square;
  square.image = pathToUtf8(dir / "quadrado.png");
  square.background = Rgb{255, 255, 0};
  render::BoardAd cover = square;
  cover.cover = true;
  render::BoardAd banner;
  banner.image = pathToUtf8(dir / "larga.png");
  banner.background = Rgb{255, 255, 0};
  render::BoardAd missing;
  missing.image = pathToUtf8(dir / "nao-existe.png");
  missing.background = Rgb{0, 0, 0};
  bc.ads = {square, cover, banner, missing};
  render::SceneFont noFont;  // texts are skipped without a font (no window needed)
  Image atlas = render::paintBoardAtlas(bc, noFont);
  REQUIRE(atlas.data != nullptr);
  CHECK_EQ(atlas.width, render::kBoardSlots * render::kBoardSlotPixels);
  CHECK_EQ(atlas.height, render::kBoardSlotHeightPixels);
  const float W = render::kBoardSlotPixels, H = render::kBoardSlotHeightPixels;
  // slot 0: the square picture, centred, square in metres, yellow bands around it
  Rectangle red = extentOf(atlas, {0, 0, W, H}, RED);
  CHECK(red.height >= H - 1.0f);
  float metres = (red.width * render::kBoardSlotMetres / W) / (red.height * render::kBoardFaceMetres / H);
  CHECK(std::fabs(metres - 1.0f) < 0.06f);
  CHECK(std::fabs(red.x + red.width * 0.5f - W * 0.5f) <= 1.0f);
  CHECK(near(GetImageColor(atlas, 10, 32), Color{255, 255, 0, 255}));
  CHECK(near(GetImageColor(atlas, static_cast<int>(W) - 10, 32), Color{255, 255, 0, 255}));
  // slot 1: cover fills the whole slot
  CHECK(near(GetImageColor(atlas, static_cast<int>(W) + 2, 2), RED));
  CHECK(near(GetImageColor(atlas, static_cast<int>(2 * W) - 3, static_cast<int>(H) - 3), RED));
  // slot 2: the wide picture keeps its 16:1 proportion (in metres) and both halves
  Rectangle g = extentOf(atlas, {2 * W, 0, W, H}, GREEN), bl = extentOf(atlas, {2 * W, 0, W, H}, BLUE);
  float wideW = (g.width + bl.width) * render::kBoardSlotMetres / W;
  float wideH = std::max(g.height, bl.height) * render::kBoardFaceMetres / H;
  CHECK(std::fabs(wideW / wideH - 16.0f) < 1.0f);
  CHECK(std::fabs(g.width - bl.width) <= 2.0f);
  // slot 3: a missing picture leaves the slot in its colour (no crash, no garbage)
  CHECK(near(GetImageColor(atlas, static_cast<int>(3 * W) + 40, 32), Color{0, 0, 0, 255}, 20));
  // 4 ads for 8 slots: they repeat
  CHECK(near(GetImageColor(atlas, static_cast<int>(4 * W + W * 0.5f), 32), RED));
  CHECK(near(GetImageColor(atlas, static_cast<int>(4 * W) + 10, 32), Color{255, 255, 0, 255}));
  UnloadImage(atlas);

  // no ads: plain messages in the club colours (the old boards)
  render::BoardContent plain;
  plain.messages = {"A"};
  plain.homeA = Rgb{200, 0, 0};
  Image old = render::paintBoardAtlas(plain, noFont);
  CHECK(near(GetImageColor(old, 100, 32), Color{200, 0, 0, 255}, 30));
  UnloadImage(old);
}

TEST_CASE("placas: imagem com texto vira logotipo à esquerda, sem corte") {
  Image pic = GenImageColor(100, 100, RED);
  render::Sign s;
  s.text = "MARCA";
  s.background = Rgb{0, 0, 255};
  s.color = Rgb{255, 255, 255};
  s.cover = true;  // beside a text the picture is a logo: never cropped
  {
    // without a font the text is skipped and the picture takes the whole sign
    Image dst = GenImageColor(512, 64, BLACK);
    render::SceneFont noFont;
    Rectangle used = render::paintSign(dst, {0, 0, 512, 64}, s, pic, noFont, 54.0f);
    CHECK(used.width == 512.0f);
    UnloadImage(dst);
  }
  if (!rsftest::glWindow()) {
    UnloadImage(pic);
    return;  // no display: the font needs the GPU
  }
  render::SceneFont font;
  REQUIRE(font.load(pathToUtf8(rsftest::root() / "assets" / "fonts" / "BarlowCondensed-ExtraBold.ttf"), 64));
  Image dst = GenImageColor(512, 64, BLACK);
  Rectangle used = render::paintSign(dst, {0, 0, 512, 64}, s, pic, font, 54.0f);
  // the logo: whole (square), at the left, inside 40% of the sign
  CHECK(std::fabs(used.width - used.height) <= 1.0f);
  CHECK(used.x < 10.0f);
  CHECK(used.x + used.width <= 512.0f * 0.4f + 1.0f);
  Rectangle red = extentOf(dst, {0, 0, 512, 64}, RED);
  CHECK(std::fabs(red.width - red.height) <= 1.0f);
  // the text (white) only to the right of the logo, on the blue background
  Rectangle white = extentOf(dst, {0, 0, 512, 64}, WHITE);
  CHECK(white.width > 40.0f);
  CHECK(white.x > used.x + used.width);
  CHECK(near(GetImageColor(dst, 500, 2), Color{0, 0, 255, 255}));
  UnloadImage(dst);
  font.unload();
  UnloadImage(pic);
}

// ---------------------------------------------------------------------------
// Database and match
// ---------------------------------------------------------------------------
TEST_CASE("placas: listas salvas no universo entram na partida, com imagem e competição certas") {
  AppPaths p;
  p.root = rsftest::root();
  p.saves = rsftest::tempDir("ads-db");
  Database db;
  std::string err;
  REQUIRE(db.loadAll(p, &err));
  CHECK(db.ads().empty());  // a fresh save has no ads.json
  Settings prefs;
  MatchSetup m;
  m.home.clubId = "bra-flamengo";
  m.away.clubId = "bra-palmeiras";
  prepareMatchDefaults(db, m, prefs);
  const Club* h = db.club(m.home.clubId);
  REQUIRE(h != nullptr);
  std::string comp = competitionId(db, m);
  CHECK_EQ(comp, h->leagueId);
  MatchSetup friendly = m;
  friendly.away.clubId = "rsf-nao-existe";
  CHECK_EQ(competitionId(db, friendly), std::string(kFriendlyCompetitionId));

  // before: the built-in list, as the boards always were
  matchday::MatchBundle before = matchday::buildMatch(db, m, prefs, db.paths());
  REQUIRE(static_cast<int>(before.scene.boards.ads.size()) == kAdSlots);
  CHECK_EQ(before.scene.boards.ads[0].text, std::string("FLAMENGO"));

  // a picture in the library folder (a missing file would leave the slot as text only)
  Image logo = GenImageColor(64, 16, RED);
  std::filesystem::create_directories(p.saves / "media" / "ads");
  REQUIRE(ExportImage(logo, pathToUtf8(p.saves / "media" / "ads" / "liga.png").c_str()));
  UnloadImage(logo);
  AdCatalog c;
  AdList league;
  league.scope = AdScope::Competition;
  league.id = comp;
  league.ads = {imageAd("media/ads/liga.png", AdFit::Cover)};
  c.put(league);
  AdList stadium;
  stadium.scope = AdScope::Stadium;
  stadium.id = m.stadiumId;
  stadium.ads = {textAd("BEM-VINDO AO {estadio}")};
  c.put(stadium);
  REQUIRE(db.saveAds(c, &err));
  CHECK(std::filesystem::exists(db.adsFile()));

  matchday::MatchBundle after = matchday::buildMatch(db, m, prefs, db.paths());
  const auto& ads = after.scene.boards.ads;
  REQUIRE(static_cast<int>(ads.size()) == kAdSlots);
  CHECK(ads[0].cover);
  CHECK(pathFromUtf8(ads[0].image) == db.paths().saves / "media" / "ads" / "liga.png");
  const Stadium* st = db.stadium(m.stadiumId);
  if (st) CHECK_EQ(ads[1].text, "BEM-VINDO AO " + utf8::upper(st->name));
  CHECK_EQ(ads[2].text, std::string("FLAMENGO"));  // the default list fills the rest

  // the lists survive a restart (saves/universes/<id>/ads.json)
  Database again;
  REQUIRE(again.loadAll(p, &err));
  REQUIRE(again.ads().find(AdScope::Competition, comp) != nullptr);
  CHECK(again.ads().find(AdScope::Competition, comp)->ads[0].fit == AdFit::Cover);

  // the editors' 3D preview shows the club's league and stadium lists too
  render::SceneSetup prev = matchday::venuePreviewScene(st, *h, false, render::Quality::Low, db.paths(), &again.ads());
  CHECK(prev.boards.ads[0].cover);
}
