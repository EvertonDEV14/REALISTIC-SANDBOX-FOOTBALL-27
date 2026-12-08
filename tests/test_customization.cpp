#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>

#include "TestFramework.hpp"
#include "core/Json.hpp"
#include "core/Paths.hpp"
#include "core/Version.hpp"
#include "equipment/Equipment.hpp"
#include "imports/MediaLibrary.hpp"
#include "imports/MediaValidator.hpp"
#include "imports/ModelValidator.hpp"
#include "imports/SampleFiles.hpp"
#include "matchday/MatchBuilder.hpp"
#include "raymath.h"
#include "render/ObjLoader.hpp"

using namespace rsf;
namespace fs = std::filesystem;

namespace {

void writeText(const fs::path& p, const std::string& s) { REQUIRE(writeFileBytes(p, s.data(), s.size())); }

AppPaths tempPaths(const char* name) {
  AppPaths p;
  p.root = rsftest::root();
  p.saves = rsftest::tempDir(name);
  return p;
}

}  // namespace

TEST_CASE("modelos 3D: OBJ lido pelo carregador do jogo (índices, normais, materiais)") {
  auto dir = rsftest::tempDir("obj-parse");
  // quad with relative indices, no normals and no texture coordinates
  writeText(dir / "quad.obj",
            "# comentário\nv 0 0 0\nv 1 0 0\nv 1 0 1\nv 0 0 1\nf -4 -1 -2 -3\n");
  render::ObjGeometry g;
  std::string err;
  REQUIRE(render::parseObj(dir / "quad.obj", g, &err));
  CHECK_EQ(g.triangles, static_cast<size_t>(2));
  REQUIRE(g.parts.size() == 1);
  CHECK_EQ(g.parts[0].indices.size(), static_cast<size_t>(6));
  for (const auto& v : g.parts[0].vertices) {
    CHECK(std::fabs(Vector3Length(v.nrm) - 1.0f) < 1e-4f);  // flat normal computed
    CHECK(std::fabs(v.nrm.y) > 0.99f);
    CHECK(v.uv.x == 0.0f);
  }
  // invalid references are refused with the line number, never read out of bounds
  writeText(dir / "ruim.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 4\n");
  CHECK(!render::parseObj(dir / "ruim.obj", g, &err));
  CHECK(err.find("linha 4") != std::string::npos);
  writeText(dir / "ruim2.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//2 3//1\n");
  CHECK(!render::parseObj(dir / "ruim2.obj", g, &err));
  writeText(dir / "ruim3.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 x\n");
  CHECK(!render::parseObj(dir / "ruim3.obj", g, &err));
  writeText(dir / "vazio.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nl 1 2\n");
  CHECK(!render::parseObj(dir / "vazio.obj", g, &err));
  // numbers are read the same way whatever the system locale ("1.5", "2e-1")
  writeText(dir / "num.obj", "v 1.5 2e-1 -3\nv 0 0 0\nv 0 1 0\nvt 0.25 0.75\nf 1/1 2/1 3/1\n");
  REQUIRE(render::parseObj(dir / "num.obj", g, &err));
  CHECK(std::fabs(g.parts[0].vertices[0].pos.x - 1.5f) < 1e-6f);
  CHECK(std::fabs(g.parts[0].vertices[0].pos.y - 0.2f) < 1e-6f);
  CHECK(std::fabs(g.parts[0].vertices[0].uv.y - 0.25f) < 1e-6f);  // v flipped for raylib textures

  // sample ball: 320 faces in two materials read from the MTL
  REQUIRE(samples::writeBallObj(dir, "bola", &err));
  REQUIRE(render::parseObj(dir / "bola.obj", g, &err));
  CHECK_EQ(g.triangles, static_cast<size_t>(320));
  REQUIRE(g.materials.size() == 2);
  CHECK_EQ(g.materials[0].name, std::string("couro"));
  CHECK(g.materials[0].color.r > 230);
  CHECK(g.materials[1].color.r < 40);
  // sample boot: Y up, toe towards +Z, about 28 cm long
  REQUIRE(samples::writeBootObj(dir, "chuteira", &err));
  REQUIRE(render::parseObj(dir / "chuteira.obj", g, &err));
  float minZ = 1e9f, maxZ = -1e9f, minY = 1e9f;
  for (const auto& p : g.parts)
    for (const auto& v : p.vertices) {
      minZ = std::min(minZ, v.pos.z);
      maxZ = std::max(maxZ, v.pos.z);
      minY = std::min(minY, v.pos.y);
    }
  CHECK(std::fabs((maxZ - minZ) - 0.28f) < 0.01f);
  CHECK(minY < 0.0f);  // studs below the sole
  fs::remove_all(dir);
}

TEST_CASE("modelos 3D: validação recusa caminhos inseguros e arquivos inválidos") {
  auto dir = rsftest::tempDir("model-validate");
  std::string err;
  REQUIRE(samples::writeBallObj(dir, "bola", &err));
  auto ok = validateMediaFile(dir / "bola.obj", MediaKind::BallModel);
  CHECK(ok.ok);
  REQUIRE(ok.probe.extraFiles.size() == 1);
  CHECK_EQ(ok.probe.extraFiles[0], std::string("bola.mtl"));
  // a ball model is not a stadium model's kind of limit, but it is still a valid model
  CHECK(validateMediaFile(dir / "bola.obj", MediaKind::StadiumModel).ok);
  CHECK(!validateMediaFile(dir / "bola.obj", MediaKind::Crest).ok);  // images are validated as images

  const std::string tri = "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
  writeText(dir / "fora.obj", "mtllib ../fora.mtl\n" + tri);
  auto r = validateMediaFile(dir / "fora.obj", MediaKind::BootModel);
  CHECK(!r.ok);
  CHECK(r.error.find("fora da pasta") != std::string::npos);
  writeText(dir / "absoluto.obj", "mtllib C:/Users/alguem/material.mtl\n" + tri);
  CHECK(!validateMediaFile(dir / "absoluto.obj", MediaKind::BootModel).ok);
  writeText(dir / "semfaces.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\n");
  CHECK(!validateMediaFile(dir / "semfaces.obj", MediaKind::BootModel).ok);
  writeText(dir / "indice.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 9\n");
  r = validateMediaFile(dir / "indice.obj", MediaKind::BootModel);
  CHECK(!r.ok);
  CHECK(r.error.find("OBJ inválido") != std::string::npos);
  writeText(dir / "modelo.fbx", tri);
  CHECK(!validateMediaFile(dir / "modelo.fbx", MediaKind::BootModel).ok);
  // too detailed for a boot (drawn 44 times per frame)
  std::string big;
  for (int i = 0; i < 15000; ++i) big += "v 0 0 " + std::to_string(i) + "\nv 1 0 " + std::to_string(i) + "\nv 0 1 " + std::to_string(i) + "\n";
  for (int i = 0; i < 15000; ++i) big += "f " + std::to_string(3 * i + 1) + " " + std::to_string(3 * i + 2) + " " + std::to_string(3 * i + 3) + "\n";
  writeText(dir / "pesado.obj", big);
  r = validateMediaFile(dir / "pesado.obj", MediaKind::BootModel);
  CHECK(!r.ok);
  CHECK(r.error.find("muito detalhado") != std::string::npos);
  CHECK(validateMediaFile(dir / "pesado.obj", MediaKind::StadiumModel).ok);

  // glTF: version, embedded data, local, missing and remote buffers
  const std::string mesh = R"("meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}])";
  writeText(dir / "embutido.gltf", R"({"asset":{"version":"2.0"},)" + mesh +
                                       R"(,"buffers":[{"byteLength":4,"uri":"data:application/octet-stream;base64,AAAAAA=="}]})");
  CHECK(validateMediaFile(dir / "embutido.gltf", MediaKind::BallModel).ok);
  writeText(dir / "dados com espaço.bin", "1234");
  writeText(dir / "local.gltf", R"({"asset":{"version":"2.0"},)" + mesh + R"(,"buffers":[{"byteLength":4,"uri":"dados%20com%20espa%C3%A7o.bin"}]})");
  auto lr = validateMediaFile(dir / "local.gltf", MediaKind::BallModel);
  CHECK(lr.ok);
  REQUIRE(lr.probe.extraFiles.size() == 1);
  CHECK_EQ(lr.probe.extraFiles[0], std::string("dados com espaço.bin"));
  writeText(dir / "falta.gltf", R"({"asset":{"version":"2.0"},)" + mesh + R"(,"buffers":[{"byteLength":4,"uri":"nao-existe.bin"}]})");
  CHECK(!validateMediaFile(dir / "falta.gltf", MediaKind::BallModel).ok);
  writeText(dir / "sobe.gltf", R"({"asset":{"version":"2.0"},)" + mesh + R"(,"buffers":[{"byteLength":4,"uri":"../dados.bin"}]})");
  CHECK(!validateMediaFile(dir / "sobe.gltf", MediaKind::BallModel).ok);
  writeText(dir / "internet.gltf", R"({"asset":{"version":"2.0"},)" + mesh + R"(,"buffers":[{"byteLength":4,"uri":"https://example.com/a.bin"}]})");
  CHECK(!validateMediaFile(dir / "internet.gltf", MediaKind::BallModel).ok);
  writeText(dir / "antigo.gltf", R"({"asset":{"version":"1.0"},)" + mesh + "}");
  CHECK(!validateMediaFile(dir / "antigo.gltf", MediaKind::BallModel).ok);
  writeText(dir / "falso.glb", "isto não é um GLB, apenas texto comum");
  CHECK(!validateMediaFile(dir / "falso.glb", MediaKind::BallModel).ok);
  CHECK_EQ(percentDecode("a%20b%2Fc.bin"), std::string("a b/c.bin"));
  fs::remove_all(dir);
}

TEST_CASE("mídia: modelo importado leva os arquivos dependentes para a própria pasta") {
  AppPaths paths = tempPaths("media-models");
  auto src = rsftest::tempDir("media-models-src");
  std::string err, warn;
  REQUIRE(samples::writeBootObj(src, "minha chuteira", &err));
  auto v = validateMediaFile(src / "minha chuteira.obj", MediaKind::BootModel);
  REQUIRE(v.ok);
  MediaLibrary lib;
  REQUIRE(lib.load(paths, &warn));
  auto item = lib.addFile(src / "minha chuteira.obj", MediaKind::BootModel, v.probe, &err);
  REQUIRE(item.has_value());
  CHECK(item->file.find("media/models/boots/") == 0);
  fs::path model = paths.resolveSavesRelative(item->file);
  CHECK(fs::exists(model));
  CHECK(fs::exists(model.parent_path() / pathFromUtf8("minha chuteira.mtl")));
  // the copy is self-contained: the original folder can go away
  fs::remove_all(src);
  render::ObjGeometry g;
  REQUIRE(render::parseObj(model, g, &err));
  CHECK_EQ(g.materials.size(), static_cast<size_t>(3));
  // removing the item removes the whole model folder
  REQUIRE(lib.remove(item->id, &err));
  CHECK(!fs::exists(model.parent_path()));
  fs::remove_all(paths.saves);
}

TEST_CASE("mídia: catálogo da versão 1 é migrado sem perder itens nem atribuições") {
  AppPaths paths = tempPaths("media-migrate");
  fs::create_directories(paths.media() / "crests");
  std::string err, warn;
  // file of version 1 (before 3D models and textures existed)
  writeText(paths.media() / "crests" / "crest-1.png", "png");
  Json v1{{"schemaVersion", 1},
          {"items", Json::array({Json{{"id", "crest-1"},
                                      {"kind", "crest"},
                                      {"file", "media/crests/crest-1.png"},
                                      {"originalName", "escudo.png"},
                                      {"label", "Escudo"},
                                      {"format", "png"},
                                      {"width", 64},
                                      {"height", 64}}})},
          {"slots", Json{{"menu.background", "media/crests/crest-1.png"}}}};
  REQUIRE(saveJsonFile(paths.media() / "library.json", v1, &err));
  MediaLibrary lib;
  REQUIRE(lib.load(paths, &warn));
  CHECK_EQ(lib.size(), static_cast<size_t>(1));
  CHECK_EQ(lib.slot(slots::kMenuBackground), std::string("media/crests/crest-1.png"));
  CHECK(fs::exists(paths.media() / "library.json.v1.bak"));  // the old file is preserved
  Json now;
  REQUIRE(loadJsonFile(paths.media() / "library.json", now, &err));
  CHECK_EQ(jint(now, "schemaVersion", 0), kMediaSchemaVersion);
  // a catalogue from a newer game version is read but never overwritten
  now["schemaVersion"] = kMediaSchemaVersion + 1;
  REQUIRE(saveJsonFile(paths.media() / "library.json", now, &err));
  MediaLibrary newer;
  CHECK(newer.load(paths, &warn));
  CHECK(!warn.empty());
  CHECK(!newer.rename("crest-1", "Outro nome", &err));
  // new kinds keep their keys
  CHECK_EQ(std::string(mediaKindKey(MediaKind::BootModel)), std::string("bootModel"));
  CHECK(mediaKindFromKey("texture") == MediaKind::Texture);
  CHECK(isModelKind(MediaKind::StadiumModel));
  CHECK(!isSupportedExtension(MediaKind::BallModel, ".png"));
  CHECK(isSupportedExtension(MediaKind::BallModel, ".glb"));
  fs::remove_all(paths.saves);
}

TEST_CASE("equipamentos: bolas e chuteiras salvas, recarregadas e escolhidas para as partidas") {
  AppPaths paths = tempPaths("equipment");
  std::string err, warn;
  EquipmentLibrary eq;
  REQUIRE(eq.load(paths, &warn));
  CHECK(eq.balls().empty());
  BallDesign b;
  b.name = "Bola de teste";
  b.pattern = BallPattern::Stripes;
  b.primary = Rgb{10, 20, 30};
  b.texture = "media/textures/t.png";
  std::string ballId = eq.putBall(b, &err);
  REQUIRE(!ballId.empty());
  BootDesign boots;
  boots.name = "Chuteira de teste";
  boots.model = "media/models/boots/x/model.obj";
  boots.scale = 3.0f;  // out of range: kept within 0.7 .. 1.3
  boots.yaw = 90;
  std::string bootsId = eq.putBoots(boots, &err);
  REQUIRE(!bootsId.empty());
  REQUIRE(eq.setMatchBall(ballId, &err));
  REQUIRE(eq.setDefaultBoots(bootsId, &err));
  CHECK(!eq.setMatchBall("nao-existe", &err));
  CHECK(eq.uses("media/textures/t.png"));
  CHECK(eq.uses("media/models/boots/x/model.obj"));
  CHECK(!eq.uses("media/textures/outra.png"));

  EquipmentLibrary again;
  REQUIRE(again.load(paths, &warn));
  REQUIRE(again.ball(ballId) != nullptr);
  CHECK(again.ball(ballId)->pattern == BallPattern::Stripes);
  CHECK(again.ball(ballId)->primary == (Rgb{10, 20, 30}));
  REQUIRE(again.boot(bootsId) != nullptr);
  CHECK(again.boot(bootsId)->scale <= 1.3f);
  CHECK_EQ(again.boot(bootsId)->yaw, 90);
  CHECK_EQ(again.matchBall(), ballId);
  CHECK_EQ(again.defaultBoots(), bootsId);
  // deleting the match ball goes back to the game's ball
  REQUIRE(again.removeBall(ballId, &err));
  CHECK(again.matchBall().empty());
  REQUIRE(again.removeBoots(bootsId, &err));
  CHECK(again.defaultBoots().empty());

  // unknown values in the file fall back to safe defaults
  BallDesign parsed;
  CHECK(ballFromJson(Json{{"id", "ball-x"}, {"name", "X"}, {"pattern", "desconhecido"}, {"primary", "verde"}}, parsed));
  CHECK(parsed.pattern == BallDesign{}.pattern);
  CHECK(parsed.primary == BallDesign{}.primary);
  fs::remove_all(paths.saves);
}

TEST_CASE("equipamentos: a partida usa a bola escolhida e as chuteiras de cada jogador") {
  AppPaths paths = tempPaths("equipment-match");
  std::string err, warn;
  fs::create_directories(paths.saves / "media" / "models" / "boots" / "b1");
  writeText(paths.saves / "media" / "models" / "boots" / "b1" / "model.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");
  EquipmentLibrary eq;
  REQUIRE(eq.load(paths, &warn));
  BallDesign ball;
  ball.name = "Clássica";
  ball.pattern = BallPattern::Classic;
  ball.secondary = Rgb{1, 2, 3};
  ball.model = "media/models/balls/sumiu/model.obj";  // file missing: the design falls back to the pattern
  std::string ballId = eq.putBall(ball, &err);
  REQUIRE(eq.setMatchBall(ballId, &err));
  BootDesign red;
  red.name = "Vermelha";
  red.color = Rgb{200, 0, 0};
  std::string redId = eq.putBoots(red, &err);
  BootDesign model;
  model.name = "Com modelo";
  model.color = Rgb{0, 0, 200};
  model.model = "media/models/boots/b1/model.obj";
  model.leftFoot = true;
  std::string modelId = eq.putBoots(model, &err);
  REQUIRE(eq.setDefaultBoots(modelId, &err));

  matchday::MatchBundle b;
  b.scene.players[0].look.bootModel = redId;      // chosen in the player editor
  b.scene.players[1].look.bootModel = "apagada";  // deleted design: default boots
  auto notes = matchday::applyEquipment(b, eq, paths);
  CHECK(b.scene.ball.pattern == BallPattern::Classic);
  CHECK(b.scene.ball.secondary == (Rgb{1, 2, 3}));
  CHECK(b.scene.ball.model.empty());
  REQUIRE(notes.size() == 1);
  CHECK(notes[0].find("Clássica") != std::string::npos);
  CHECK(b.scene.players[0].look.bootColor == (Rgb{200, 0, 0}));
  CHECK(b.scene.players[0].boots.model.empty());
  CHECK(b.scene.players[1].look.bootColor == (Rgb{0, 0, 200}));
  CHECK(!b.scene.players[1].boots.model.empty());
  CHECK(b.scene.players[1].boots.leftFoot);
  CHECK(!b.scene.players[5].boots.model.empty());
  fs::remove_all(paths.saves);
}
