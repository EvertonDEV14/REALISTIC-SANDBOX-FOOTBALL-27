#include "career/Press.hpp"

#include <algorithm>
#include <map>

#include "career/News.hpp"
#include "career/World.hpp"
#include "core/Random.hpp"
#include "core/Strings.hpp"
#include "leagues/Database.hpp"
#include "teams/Stadium.hpp"

namespace rsf::career {

namespace {

// the reporters and their outlets: fictional
const char* kReporters[] = {"Ana Ribeiro, Rádio Grande Área",       "Carlos Menezes, Jornal Arquibancada",
                            "Fernanda Lopes, Portal Meio-Campo",     "Rafael Tavares, TV Bola Rolando",
                            "Juliana Prado, Revista Escanteio",      "Marcos Vieira, Canal Pé na Bola",
                            "Beatriz Costa, Rádio Apito Final",      "Diego Santana, Folha da Torcida"};

using Vars = std::map<std::string, std::string>;

std::string fill(std::string t, const Vars& v) {
  for (const auto& [k, val] : v) {
    const std::string key = "{" + k + "}";
    for (size_t at = t.find(key); at != std::string::npos; at = t.find(key, at + val.size())) t.replace(at, key.size(), val);
  }
  return t;
}

PressAnswer A(const char* tone, const char* text, int team, int player, int board, int fans, bool promise = false,
              const char* headline = "") {
  PressAnswer a;
  a.tone = tone;
  a.text = text;
  a.team = team;
  a.player = player;
  a.board = board;
  a.fans = fans;
  a.promise = promise;
  a.headline = headline;
  return a;
}

struct Cand {
  int prio = 0;
  PressQuestion q;
};

void add(std::vector<Cand>& out, int prio, const char* id, const std::string& text, std::vector<PressAnswer> answers, const Vars& v,
         const std::string& playerId = "") {
  Cand c;
  c.prio = prio;
  c.q.id = id;
  c.q.text = fill(text, v);
  c.q.playerId = playerId;
  for (PressAnswer& a : answers) {
    a.text = fill(a.text, v);
    a.headline = fill(a.headline, v);
  }
  c.q.answers = std::move(answers);
  out.push_back(std::move(c));
}

// the questions to ask: the most pressing first, the ones asked lately last
std::vector<PressQuestion> choose(const CareerSave& c, std::vector<Cand> cands, size_t count, Rng& rng) {
  auto recent = [&](const std::string& id) {
    const auto& r = c.press.recent;
    const size_t from = r.size() > 9 ? r.size() - 9 : 0;
    return std::find(r.begin() + static_cast<std::ptrdiff_t>(from), r.end(), id) != r.end();
  };
  for (Cand& k : cands) {
    if (recent(k.q.id)) k.prio -= k.prio >= 80 ? 20 : 60;
    k.prio = k.prio * 10 + rng.range(0, 9);  // the same priority: a different order each time
  }
  std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.prio > b.prio; });
  std::vector<PressQuestion> out;
  for (Cand& k : cands) {
    if (out.size() >= count) break;
    if (std::any_of(out.begin(), out.end(), [&](const PressQuestion& q) { return q.id == k.q.id; })) continue;
    k.q.reporter = kReporters[static_cast<size_t>(rng.range(0, static_cast<int>(std::size(kReporters)) - 1))];
    out.push_back(std::move(k.q));
  }
  return out;
}

std::string lowerFirst(std::string s) {
  if (!s.empty() && s[0] >= 'A' && s[0] <= 'Z') s[0] = static_cast<char>(s[0] - 'A' + 'a');
  return s;
}

const Player* squadPlayer(const CareerSave& c, const std::string& id) {
  for (const Player& p : c.squad)
    if (p.id == id) return &p;
  return nullptr;
}

bool derby(const Database& db, const std::string& a, const std::string& b) {
  const Club* x = db.club(a);
  const Club* y = db.club(b);
  return x && y && !x->city.empty() && x->city == y->city && x->country == y->country;
}

// the run of results of the club, newest first
struct Form {
  int lossesIn5 = 0, winsRow = 0, lossesRow = 0, winless = 0, played = 0;
};
Form formOf(const CareerSave& c) {
  Form f;
  const std::string s = recentForm(c, c.clubId, 8, false);
  f.played = static_cast<int>(s.size());
  for (size_t i = 0; i < s.size() && i < 5; ++i) f.lossesIn5 += s[i] == 'L';
  for (char ch : s) {
    if (ch != 'W') break;
    ++f.winsRow;
  }
  for (char ch : s) {
    if (ch != 'L') break;
    ++f.lossesRow;
  }
  for (char ch : s) {
    if (ch == 'W') break;
    ++f.winless;
  }
  return f;
}

int leaguePosition(const CareerSave& c, const std::string& club) {
  const comp::Competition* lg = c.league();
  if (!lg) return 0;
  const auto t = comp::standings(*lg, 0, 0);
  for (size_t i = 0; i < t.size(); ++i)
    if (t[i].club == club) return static_cast<int>(i) + 1;
  return 0;
}

int leagueRoundsPlayed(const CareerSave& c) {
  const comp::Competition* lg = c.league();
  if (!lg) return 0;
  int n = 0;
  for (const comp::Fixture& f : lg->fixtures)
    if (f.played && f.involves(c.clubId)) ++n;
  return n;
}

std::string conferenceWhen(const PressConference& pc) {
  if (pc.kind == "pre") return "antes do jogo";
  if (pc.kind == "post") return "depois do jogo";
  return "";
}

}  // namespace

bool conferenceHeld(const CareerSave& c, const std::string& key) {
  return std::find(c.press.held.begin(), c.press.held.end(), key) != c.press.held.end();
}

const char* fanMoodLabel(int s) {
  if (s >= 80) return "Eufórica";
  if (s >= 62) return "Confiante";
  if (s >= 42) return "Dividida";
  if (s >= 25) return "Impaciente";
  return "Revoltada";
}

// ---------------------------------------------------------------------------
// Before the match
// ---------------------------------------------------------------------------
std::optional<PressConference> preMatchConference(const Database& db, const CareerSave& c) {
  auto ref = matchToday(c);
  if (!ref) return std::nullopt;
  const comp::Competition* k = competitionOf(c, *ref);
  const comp::Fixture* f = fixtureOf(c, *ref);
  if (!k || !f || f->played) return std::nullopt;
  PressConference pc;
  pc.kind = "pre";
  pc.key = "pre:" + k->id + ":" + std::to_string(f->id);
  if (conferenceHeld(c, pc.key)) return std::nullopt;
  const bool home = f->home == c.clubId;
  const std::string oppId = home ? f->away : f->home;
  const std::string club = clubLabel(db, c.clubId), opp = clubLabel(db, oppId);
  pc.title = "Coletiva antes de " + clubLabel(db, f->home) + " x " + clubLabel(db, f->away);
  pc.subtitle = k->name + " — " + matchLabel(*k, *f);
  Vars v = {{"club", club}, {"opp", opp}, {"comp", k->name}, {"formation", c.formationId}};
  if (const comp::Competition* lg = c.league()) v["league"] = lg->name;
  else v["league"] = "liga";
  const Club* home_ = db.club(f->home);
  const Stadium* st = home_ ? db.stadium(home_->stadiumId) : nullptr;
  v["stadium"] = st ? st->name : "estádio";
  std::vector<Cand> q;
  SquadCache squads(db, c);
  const int gap = squads.overall(c.clubId) - squads.overall(oppId);
  const Form form = formOf(c);
  const comp::Stage* stage = f->stage < static_cast<int>(k->stages.size()) ? &k->stages[static_cast<size_t>(f->stage)] : nullptr;
  const bool knockout = stage && stage->kind == comp::StageKind::Knockout;
  const bool isFinal = knockout && stage->name == "Final";
  // a derby
  if (derby(db, c.clubId, oppId))
    add(q, 90, "pre-classico", "É clássico contra o {opp}. O que esse jogo representa para o {club}?",
        {A("Confiante", "Clássico é diferente. Vamos para cima e o torcedor pode esperar a vitória.", 2, 0, 0, 3, true,
           "Técnico do {club} promete vitória no clássico contra o {opp}"),
         A("Equilibrada", "Vale três pontos como qualquer jogo, mas sabemos o peso que ele tem para a torcida. Respeito total ao rival.", 1, 0, 1, 1),
         A("Cautelosa", "Não vou alimentar rivalidade. Quem tem que falar é o time, dentro de campo.", 1, 0, 1, -1)},
        v);
  // a final
  if (isFinal)
    add(q, 100, "pre-final", "Final da {comp}. Como o elenco chega para essa decisão?",
        {A("Confiante", "Chegamos prontos. Viemos para levantar essa taça.", 3, 0, 0, 3, true, "Técnico do {club} promete o título da {comp}"),
         A("Equilibrada", "Com muita vontade e com os pés no chão. Final se ganha com a cabeça.", 2, 0, 1, 0),
         A("Cautelosa", "O favoritismo é do {opp}, mas final é final: tudo pode acontecer.", -1, 0, 0, -2,
           false, "Técnico do {club} aponta o {opp} como favorito na final")},
        v);
  // the second leg of a tie
  const comp::Decider d = comp::decider(*k, *f);
  if (d.secondLeg) {
    const int mine = home ? d.firstHome : d.firstAway, theirs = home ? d.firstAway : d.firstHome;
    v["agg"] = str::fmt("%d x %d", mine, theirs);
    if (mine > theirs)
      add(q, 85, "pre-volta-vantagem", "Depois do {agg} no jogo de ida, o {club} vai administrar a vantagem?",
          {A("Ofensiva", "Não sabemos jogar para trás. Vamos buscar o gol desde o início.", 2, 0, 0, 2),
           A("Equilibrada", "A vantagem é pequena demais para relaxar. Vamos jogar com inteligência.", 1, 0, 1, 0),
           A("Cautelosa", "Vamos defender bem e aproveitar os espaços. O resultado da ida nos permite isso.", 0, 0, 1, -1)},
          v);
    else if (mine < theirs)
      add(q, 85, "pre-volta-desvantagem", "Depois do {agg} no jogo de ida, dá para reverter contra o {opp}?",
          {A("Confiante", "Dá, e vamos reverter. A torcida vai empurrar o time.", 3, 0, 0, 3, true, "Técnico do {club} garante: \"vamos reverter\""),
           A("Equilibrada", "É difícil, mas o futebol permite. Precisamos de paciência e de um gol cedo.", 1, 0, 1, 0),
           A("Cautelosa", "Vamos tentar, mas sabemos que a vantagem é do {opp}.", -2, 0, 0, -2)},
          v);
    else
      add(q, 80, "pre-volta-empate", "O jogo de ida terminou {agg}. Quem leva vantagem para a volta?",
          {A("Confiante", "Nós. Temos mais time e vamos mostrar isso.", 2, 0, 0, 2, true),
           A("Equilibrada", "Ninguém. É um jogo de 90 minutos para decidir tudo.", 1, 0, 1, 0),
           A("Cautelosa", "O detalhe vai decidir. Não podemos errar.", 0, 0, 1, 0)},
          v);
  }
  // the coach's job
  if (c.boardConfidence < 40)
    add(q, c.boardConfidence < 30 ? 95 : 70, "pre-cargo", "A diretoria ainda confia no seu trabalho? O seu cargo está ameaçado?",
        {A("Firme", "Tenho a confiança da diretoria e estou focado no próximo jogo.", 1, 0, 0, 1),
         A("Diplomática", "Quem decide é a diretoria. Eu sigo trabalhando como sempre.", 0, 0, 2, 0),
         A("Franca", "Se os resultados não vierem, serei o primeiro a assumir.", 2, 0, -1, 2, false,
           "Técnico do {club} admite pressão: \"serei o primeiro a assumir\"")},
        v);
  // the run of results
  if (form.lossesRow >= 2 || form.lossesIn5 >= 3) {
    v["n"] = std::to_string(form.lossesRow >= 2 ? form.lossesRow : form.lossesIn5);
    v["m"] = std::to_string(form.lossesRow >= 2 ? form.lossesRow : std::min(5, form.played));
    add(q, 80, "pre-ma-fase",
        form.lossesRow >= 2 ? "São {n} derrotas seguidas. O que está acontecendo com o {club}?"
                            : "São {n} derrotas nos últimos {m} jogos. O que está acontecendo com o {club}?",
        {A("Responsável", "A responsabilidade é minha. Vamos corrigir no trabalho, não no discurso.", 2, 0, 1, 1, false,
           "Técnico do {club} assume a responsabilidade pela má fase"),
         A("Cobrança", "Os jogadores precisam render mais. Já cobrei o grupo.", -3, 0, 0, 2, false, "Técnico do {club} cobra o elenco publicamente"),
         A("Defensiva", "Fase ruim acontece com qualquer time. Não vou mudar tudo por causa de resultados.", 1, 0, -1, -2)},
        v);
  }
  if (form.winsRow >= 3) {
    v["n"] = std::to_string(form.winsRow);
    add(q, 55, "pre-boa-fase", "São {n} vitórias seguidas. Até onde esse time pode chegar?",
        {A("Ambiciosa", "Esse grupo pode sonhar alto. Vamos atrás de títulos.", 2, 0, 0, 3, false, "Técnico do {club} diz que o time pode sonhar com títulos"),
         A("Equilibrada", "A sequência é boa, mas o mérito é do trabalho diário. Vamos manter a humildade.", 1, 0, 1, 0),
         A("Cautelosa", "Não penso em sequência. O próximo jogo é sempre o mais difícil.", 0, 0, 0, 0)},
        v);
  }
  // the table
  const int myPos = leaguePosition(c, c.clubId), oppPos = leaguePosition(c, oppId);
  const comp::Competition* lg = c.league();
  const int clubs = lg ? static_cast<int>(lg->clubs.size()) : 0;
  const int rounds = leagueRoundsPlayed(c);
  if (k->kind == "league" && rounds >= 3) {
    v["oppPos"] = std::to_string(oppPos);
    if (myPos == 1)
      add(q, 60, "pre-lider", "O {club} é o líder da {league}. O peso da liderança atrapalha?",
          {A("Confiante", "Ser líder é consequência do trabalho. Queremos terminar onde estamos.", 2, 0, 0, 2, false,
             "Técnico do {club} quer terminar a {league} na liderança"),
           A("Equilibrada", "Ainda falta muito. A liderança agora não ganha título.", 1, 0, 1, 0),
           A("Evasiva", "Não olho a tabela. Olho o próximo jogo.", 0, 0, 0, 0)},
          v);
    if (myPos > 0 && myPos <= 4 && oppPos > 0 && oppPos <= 4)
      add(q, 65, "pre-confronto-direto", "Confronto direto contra o {opp}, {oppPos}º colocado. É um jogo de seis pontos?",
          {A("Confiante", "É. Uma vitória aqui pode mudar a nossa temporada.", 2, 0, 0, 2),
           A("Equilibrada", "É importante, mas ainda há muitas rodadas pela frente.", 1, 0, 1, 0),
           A("Evasiva", "Todos os jogos valem a mesma coisa para nós.", 0, 0, 0, -1)},
          v);
    if (clubs >= 8 && myPos > clubs - std::max(2, clubs / 5))
      add(q, 70, "pre-zona", "O {club} está na parte de baixo da tabela. A situação preocupa?",
          {A("Responsável", "Preocupa, e o grupo sabe disso. Vamos sair dessa situação juntos.", 1, 0, 1, 1),
           A("Calma", "Ainda há muito campeonato pela frente. Não é hora de desespero.", 1, 0, 0, 0),
           A("Exigente", "A tabela é o reflexo do nosso desempenho. Todos precisam melhorar, eu também.", -1, 0, 1, 1)},
          v);
  }
  // the first match of the season
  if (rounds == 0 && k->kind == "league") {
    v["objective"] = lowerFirst(c.objective);
    add(q, 75, "pre-estreia", "Primeiro jogo da temporada. O que o torcedor pode esperar do {club}?",
        {A("Alinhada", "O objetivo é {objective}. É o que a diretoria pediu e é o que vamos buscar.", 1, 0, 2, 0),
         A("Ambiciosa", "Queremos mais do que a diretoria pediu. Este grupo pode brigar por títulos.", 1, 0, -1, 3, false,
           "Técnico do {club} eleva a expectativa para a temporada"),
         A("Cautelosa", "Um jogo de cada vez. Não gosto de fazer previsões.", 0, 0, 0, 0)},
        v);
  }
  // the squad
  int injured = 0;
  for (const SquadStatus& s : c.status) injured += s.injuryDays > 0;
  if (injured >= 3) {
    v["n"] = std::to_string(injured);
    add(q, 50, "pre-lesoes", "O departamento médico tem {n} jogadores. As lesões preocupam?",
        {A("Responsável", "Preocupam, e vamos rever a carga dos treinos.", 1, 0, 1, 0),
         A("Confiante", "Quem entrar vai dar conta. Confio em todo o elenco.", 2, 0, 0, 0),
         A("Firme", "Faz parte do futebol. Não vou usar isso como desculpa.", 0, 0, 0, 1)},
        v);
  }
  for (const SquadStatus& s : c.status) {
    auto it = s.bans.find(k->id);
    const Player* p = squadPlayer(c, s.playerId);
    if (it == s.bans.end() || it->second <= 0 || !p) continue;
    v["player"] = p->name;
    add(q, 40, "pre-suspenso", "{player} está suspenso. Quem entra no lugar dele?",
        {A("Confiante", "Temos opções no elenco e todas me dão confiança.", 2, 0, 0, 0),
         A("Equilibrada", "É uma baixa importante. Vamos ajustar o time.", 1, 1, 0, 0),
         A("Exigente", "Ele sabe que errou e já conversamos sobre isso.", 0, -3, 1, 0)},
        v, p->id);
    break;
  }
  {
    const SquadStatus* top = nullptr;
    for (const SquadStatus& s : c.status)
      if (s.goals >= 5 && (!top || s.goals > top->goals) && squadPlayer(c, s.playerId)) top = &s;
    if (top) {
      v["player"] = squadPlayer(c, top->playerId)->name;
      v["n"] = std::to_string(top->goals);
      add(q, 45, "pre-artilheiro", "{player} já tem {n} gols na temporada. Ele é o grande nome do {club}?",
          {A("Equilibrada", "Está numa grande fase e merece. Mas o mérito também é do coletivo.", 1, 3, 0, 0),
           A("Elogiosa", "É o nosso artilheiro e vai brigar pela artilharia.", -1, 6, 0, 1, false, "Técnico do {club} rasga elogios a {player}"),
           A("Coletiva", "Ninguém é maior do que o grupo.", 2, -3, 0, 0)},
          v, top->playerId);
    }
  }
  for (auto it = c.world.moves.rbegin(); it != c.world.moves.rend(); ++it) {
    if (c.currentDate.toDays() - it->date.toDays() > 45) break;
    if (it->to != c.clubId || (it->kind != "transfer" && it->kind != "loan" && it->kind != "free")) continue;
    const Player* p = squadPlayer(c, it->playerId);
    if (!p) continue;
    v["player"] = p->name;
    add(q, 50, "pre-reforco", "{player} chegou há pouco. Ele já está pronto para ser titular?",
        {A("Confiante", "Está pronto e vai jogar. Foi para isso que o contratamos.", -1, 6, 0, 1),
         A("Equilibrada", "Está se adaptando bem. Vai ganhar espaço naturalmente.", 1, 2, 0, 0),
         A("Exigente", "Ainda precisa de tempo. Ninguém tem lugar garantido.", 1, -4, 1, 0)},
        v, p->id);
    break;
  }
  // the opponent
  {
    const std::vector<Player>& their = squads.get(oppId);
    const Player* star = nullptr;
    for (const Player& p : their)
      if (!star || p.overall() > star->overall()) star = &p;
    if (star && star->overall() >= 78) {
      v["star"] = star->name;
      add(q, 40, "pre-craque-rival", "Como parar {star}, o principal jogador do {opp}?",
          {A("Equilibrada", "Ele terá uma atenção especial, mas não mudo o time por causa de um jogador.", 1, 0, 0, 0),
           A("Confiante", "É um grande jogador, mas a nossa defesa está preparada.", 2, 0, 0, 1),
           A("Evasiva", "Não vou falar de jogador adversário.", 0, 0, 0, 0)},
          v);
    }
  }
  if (gap >= 5)
    add(q, 35, "pre-favorito", "O {club} é favorito contra o {opp}?",
        {A("Confiante", "Somos favoritos e vamos confirmar em campo.", 1, 0, 0, 2, true, "Técnico do {club} assume o favoritismo contra o {opp}"),
         A("Equilibrada", "Favoritismo não ganha jogo. Vamos respeitar o adversário.", 1, 0, 1, 0),
         A("Cautelosa", "Não existe jogo fácil nesta competição.", 0, 0, 0, 0)},
        v);
  if (gap <= -5)
    add(q, 35, "pre-azarao", "O {opp} é mais forte no papel. Dá para surpreender?",
        {A("Confiante", "Papel não entra em campo. Vamos jogar para vencer.", 2, 0, 0, 2, true),
         A("Equilibrada", "Sabemos da qualidade deles. Precisamos de um jogo perfeito.", 1, 0, 1, 0),
         A("Cautelosa", "Um empate seria um bom resultado.", -2, 0, 1, -2, false, "Técnico do {club} diz que um empate contra o {opp} seria bom")},
        v);
  if (k->kind != "league" && !isFinal)
    add(q, 45, "pre-copa-poupar", "Você vai poupar titulares na {comp}?",
        {A("Ambiciosa", "Não. Vamos com força máxima: a {comp} é um objetivo.", 0, 0, 1, 2),
         A("Cautelosa", "Alguns jogadores vão descansar. O calendário exige cuidado.", 1, 0, 0, -1),
         A("Evasiva", "Vou decidir depois do último treino.", 0, 0, 0, 0)},
        v);
  if (home)
    add(q, 25, "pre-casa", "O que você pede ao torcedor para o jogo no {stadium}?",
        {A("Calorosa", "Que lote o estádio e empurre o time do primeiro ao último minuto.", 0, 0, 0, 3),
         A("Equilibrada", "Apoio, principalmente nos momentos difíceis do jogo.", 1, 0, 0, 2),
         A("Firme", "O torcedor faz a parte dele. Nós temos que fazer a nossa.", 1, 0, 0, 0)},
        v);
  else
    add(q, 25, "pre-fora", "O {opp} joga em casa, com a torcida a favor. A pressão do estádio pesa?",
        {A("Confiante", "Gostamos de jogar com estádio cheio, mesmo fora de casa.", 2, 0, 0, 0),
         A("Equilibrada", "Pesa, mas o grupo tem experiência para lidar com isso.", 1, 0, 1, 0),
         A("Estratégica", "Vamos fechar os espaços e sair no contra-ataque.", 0, 0, 0, 0)},
        v);
  // always available
  add(q, 10, "pre-preparacao", "Como foi a preparação para enfrentar o {opp}?",
      {A("Confiante", "Treinamos muito bem. O grupo está confiante.", 2, 0, 0, 0),
       A("Analítica", "Estudamos o adversário e sabemos onde podemos machucá-lo.", 1, 0, 1, 0),
       A("Neutra", "Normal. Foi uma semana de trabalho como as outras.", 0, 0, 0, 0)},
      v);
  add(q, 9, "pre-tatica", "O {club} vai manter o {formation} ou haverá mudança tática?",
      {A("Firme", "O sistema está funcionando e vamos mantê-lo.", 1, 0, 0, 0),
       A("Flexível", "Pode haver ajustes, dependendo do que o jogo pedir.", 1, 0, 1, 0),
       A("Evasiva", "Não vou entregar a escalação para o adversário.", 0, 0, 0, 0)},
      v);
  add(q, 8, "pre-momento", "Como você avalia o momento do {club} antes deste jogo?",
      {A("Otimista", "O time evolui a cada jogo e está no caminho certo.", 1, 0, 0, 1),
       A("Equilibrada", "Há coisas a melhorar, mas o grupo está comprometido.", 1, 0, 1, 0),
       A("Objetiva", "O momento se mede com resultados. Vamos buscá-los.", 0, 0, 0, 0)},
      v);
  Rng rng(hashString(c.id + "|" + pc.key));
  pc.questions = choose(c, std::move(q), 3, rng);
  return pc;
}

// ---------------------------------------------------------------------------
// After the match
// ---------------------------------------------------------------------------
std::optional<PressConference> postMatchConference(const Database& db, const CareerSave& c, const MatchReport& rep) {
  const comp::Competition* k = competitionOf(c, rep.ref);
  const comp::Fixture* f = fixtureOf(c, rep.ref);
  if (!k || !f || !f->played) return std::nullopt;
  PressConference pc;
  pc.kind = "post";
  pc.key = "post:" + k->id + ":" + std::to_string(f->id);
  if (conferenceHeld(c, pc.key)) return std::nullopt;
  const bool home = f->home == c.clubId;
  const std::string oppId = home ? f->away : f->home;
  const int mine = home ? f->hg : f->ag, theirs = home ? f->ag : f->hg;
  bool won = mine > theirs, drawn = mine == theirs;
  if (drawn && f->penalties) {
    won = home ? f->hp > f->ap : f->ap > f->hp;
    drawn = false;
  }
  const std::string club = clubLabel(db, c.clubId), opp = clubLabel(db, oppId);
  pc.title = "Coletiva depois de " + clubLabel(db, f->home) + str::fmt(" %d x %d ", f->hg, f->ag) + clubLabel(db, f->away);
  pc.subtitle = k->name + " — " + matchLabel(*k, *f);
  Vars v = {{"club", club}, {"opp", opp}, {"comp", k->name}, {"score", str::fmt("%d x %d", mine, theirs)}};
  std::vector<Cand> q;
  // the title, the tie
  const comp::Stage* stage = f->stage < static_cast<int>(k->stages.size()) ? &k->stages[static_cast<size_t>(f->stage)] : nullptr;
  const comp::Tie* tie = stage && stage->kind == comp::StageKind::Knockout && f->tie >= 0 && f->tie < static_cast<int>(stage->ties.size())
                             ? &stage->ties[static_cast<size_t>(f->tie)]
                             : nullptr;
  if (k->finished && k->champion == c.clubId)
    add(q, 100, "pos-titulo", "O {club} é campeão da {comp}! O que esse título significa?",
        {A("Emocionada", "É o prêmio de um grupo que trabalhou muito. Esse título é da torcida.", 2, 0, 0, 4, false,
           "\"Esse título é da torcida\", diz o técnico do {club}"),
         A("Ambiciosa", "Significa que estamos no caminho certo. E queremos mais.", 3, 0, 2, 2),
         A("Coletiva", "É de cada jogador e de cada funcionário do clube.", 3, 0, 1, 0)},
        v);
  else if (tie && tie->decided() && tie->winner != c.clubId)
    add(q, 90, "pos-eliminado", "O {club} está fora da {comp}. Qual é o sentimento?",
        {A("Responsável", "Frustração. Queríamos ir mais longe e assumo a minha parte.", 1, 0, 1, 1),
         A("Focada", "Agora é pensar nas outras competições. Não há tempo para lamentar.", 1, 0, 1, 0),
         A("Revoltada", "Fomos prejudicados em lances decisivos.", 0, 0, -2, 2, false, "Técnico do {club} reclama da arbitragem após eliminação")},
        v);
  else if (tie && tie->decided() && tie->winner == c.clubId && stage->name != "Final")
    add(q, 70, "pos-classificado", "O {club} avançou na {comp}. Quem vocês querem pegar na próxima fase?",
        {A("Confiante", "Tanto faz. Para ser campeão tem que ganhar de todo mundo.", 2, 0, 0, 2),
         A("Respeitosa", "Vamos respeitar qualquer adversário que vier.", 1, 0, 1, 0),
         A("Leve", "Prefiro não pensar nisso agora. É hora de comemorar.", 1, 0, 0, 1)},
        v);
  // the promise
  const std::string preKey = "pre:" + k->id + ":" + std::to_string(f->id);
  if (c.press.promise == preKey && !won)
    add(q, 95, "pos-promessa", "Você prometeu a vitória antes do jogo. O torcedor cobra. O que tem a dizer?",
        {A("Humilde", "Prometi e não cumpri. Peço desculpas à torcida.", 0, 0, 1, 2),
         A("Firme", "Prometi entrega, e a entrega existiu. O resultado é que não veio.", 1, 0, 0, -1),
         A("Desafiadora", "Não me arrependo. Vou sempre jogar para vencer.", 1, 0, -1, -2)},
        v);
  // a derby
  if (derby(db, c.clubId, oppId) && !drawn) {
    if (won)
      add(q, 85, "pos-classico-vitoria", "Vitória no clássico. O que esse resultado significa?",
          {A("Calorosa", "Significa muito para a torcida. Essa vitória é deles.", 1, 0, 0, 4),
           A("Equilibrada", "São três pontos importantes, nada mais.", 1, 0, 1, 0),
           A("Provocativa", "Mostramos quem é maior dentro de campo.", 2, 0, -1, 3, false, "Técnico do {club} provoca o rival: \"mostramos quem é maior\"")},
          v);
    else
      add(q, 85, "pos-classico-derrota", "Derrota no clássico. Como encarar a torcida agora?",
          {A("Humilde", "Com trabalho. Sei o que um clássico significa e peço desculpas.", 0, 0, 1, 2),
           A("Analítica", "Clássico se decide em detalhes, e hoje eles foram do adversário.", 1, 0, 0, -1),
           A("Exigente", "O time precisa entender o tamanho deste clube.", -2, 0, 1, 2)},
          v);
  }
  // the result
  std::vector<comp::GoalRecord> goals = f->goals;
  std::stable_sort(goals.begin(), goals.end(), [](const comp::GoalRecord& a, const comp::GoalRecord& b) { return a.minute < b.minute; });
  const bool comeback = won && !f->penalties && !goals.empty() && goals.front().home != home;
  const bool late = won && !f->penalties && mine - theirs == 1 && !goals.empty() && goals.back().home == home && goals.back().minute >= 85;
  if (f->penalties) {
    if (won)
      add(q, 70, "pos-penaltis", "A vaga veio nos pênaltis. Vocês treinaram as cobranças?",
          {A("Confiante", "Treinamos muito. Não foi sorte.", 2, 0, 1, 0),
           A("Elogiosa", "Mérito do goleiro e dos batedores, que tiveram personalidade.", 2, 0, 0, 1),
           A("Leve", "Pênalti tem um pouco de sorte, e ela estava do nosso lado hoje.", 1, 0, 0, 0)},
          v);
    else
      add(q, 70, "pos-penaltis", "A decisão foi nos pênaltis e não deu. Loteria ou falta de treino?",
          {A("Calma", "Treinamos, mas na hora a pressão é outra.", 1, 0, 0, 0),
           A("Exigente", "Não é loteria. Temos que treinar mais, e vamos treinar.", 0, 0, 1, 0),
           A("Protetora", "Não vou culpar quem errou. Só bate quem tem coragem.", 2, 0, 0, 1)},
          v);
  } else if (won && mine - theirs >= 3) {
    add(q, 75, "pos-goleada", "Vitória por {score}. Foi a melhor atuação do {club} na temporada?",
        {A("Eufórica", "Foi uma atuação de gala. O time fez tudo o que treinamos.", 3, 0, 0, 2, false,
           "Técnico do {club} exalta atuação de gala na goleada sobre o {opp}"),
         A("Equilibrada", "Fizemos um grande jogo, mas não dá para se iludir com o placar.", 1, 0, 1, 0),
         A("Exigente", "O placar foi bom, mas ainda há muito a corrigir.", -1, 0, 1, 0)},
        v);
  } else if (comeback) {
    add(q, 75, "pos-virada", "Que virada! O que você disse ao time quando estava atrás no placar?",
        {A("Emocionada", "Que acreditassem. O time respondeu com coragem.", 3, 0, 0, 2, false,
           "Técnico do {club} celebra a virada: \"o time respondeu com coragem\""),
         A("Analítica", "Fiz ajustes táticos e os jogadores entenderam rapidamente.", 2, 0, 1, 0),
         A("Exigente", "Que não podemos começar os jogos daquele jeito.", -1, 0, 1, 0)},
        v);
  } else if (late) {
    add(q, 70, "pos-gol-no-fim", "A vitória saiu nos minutos finais. Foi na base da vontade?",
        {A("Emocionada", "Foi na raça. Esse time luta até o último segundo.", 3, 0, 0, 2),
         A("Analítica", "Foi vontade, mas também preparo físico: estávamos inteiros no fim.", 2, 0, 1, 0),
         A("Exigente", "Sofremos mais do que deveríamos. Precisamos matar o jogo antes.", 0, 0, 1, 0)},
        v);
  } else if (won) {
    add(q, 40, "pos-vitoria", "O que decidiu a vitória sobre o {opp}?",
        {A("Calorosa", "A entrega dos jogadores. Esse grupo não desiste nunca.", 2, 0, 0, 1),
         A("Analítica", "A estratégia funcionou. Sabíamos onde atacar o {opp}.", 1, 0, 1, 0),
         A("Objetiva", "Fomos eficientes nos momentos certos.", 1, 0, 0, 0)},
        v);
  } else if (drawn) {
    add(q, 40, "pos-empate", "Empate com o {opp}. Foi um resultado justo?",
        {A("Insatisfeita", "Merecíamos mais. Criamos as melhores chances.", 1, 0, 0, 1),
         A("Equilibrada", "Foi justo. Os dois times tiveram os seus momentos.", 1, 0, 1, 0),
         A("Exigente", "Ficou um gosto amargo. Precisamos de mais eficiência.", -1, 0, 1, 0)},
        v);
  } else if (theirs - mine >= 3) {
    add(q, 85, "pos-goleada-sofrida", "Derrota por {score}. O torcedor protestou na saída. Qual é a sua resposta?",
        {A("Humilde", "O torcedor tem razão. Peço desculpas e assumo a responsabilidade.", 0, 0, 1, 3, false,
           "Técnico do {club} pede desculpas após derrota por {score}"),
         A("Firme", "Um jogo ruim não apaga o trabalho. Vamos reagir.", 2, 0, -1, -1),
         A("Dura", "Vou rever tudo, inclusive quem está jogando.", -3, 0, 1, 1)},
        v);
  } else {
    add(q, 45, "pos-derrota", "O que faltou ao {club} contra o {opp}?",
        {A("Dura", "Faltou tudo. Não vou proteger ninguém hoje.", -3, 0, 0, 2, false, "Técnico do {club} critica a atuação: \"faltou tudo\""),
         A("Analítica", "Faltou eficiência. O desempenho não foi ruim; o resultado, sim.", 1, 0, 0, 0),
         A("Respeitosa", "O {opp} foi melhor e mereceu. Temos que reconhecer.", 1, 0, 1, -1)},
        v);
  }
  // the players
  std::map<std::string, int> scored;
  for (const comp::GoalRecord& g : f->goals)
    if (g.home == home && !g.ownGoal && squadPlayer(c, g.player)) ++scored[g.player];
  std::string best;
  for (const auto& [id, n] : scored)
    if (best.empty() || n > scored[best]) best = id;
  if (!best.empty()) {
    v["player"] = squadPlayer(c, best)->name;
    v["n"] = std::to_string(scored[best]);
    if (scored[best] >= 3)
      add(q, 80, "pos-hat-trick", "{player} marcou {n} gols. Como você avalia a atuação dele?",
          {A("Elogiosa", "Atuação de craque. Ele está num nível muito alto.", 1, 6, 0, 1, false, "Técnico do {club} rasga elogios a {player} após {n} gols"),
           A("Completa", "Fez os gols, mas também ajudou na marcação. Foi completo.", 1, 4, 0, 0),
           A("Coletiva", "Ótimo, mas os gols nasceram do trabalho de todos.", 2, 1, 0, 0)},
          v, best);
    else if (won)
      add(q, 30, "pos-artilheiro-jogo", "{player} marcou e foi decisivo. Ele ganhou a vaga de vez?",
          {A("Elogiosa", "Ganhou. Vem treinando muito bem e mereceu.", -1, 5, 0, 0),
           A("Equilibrada", "Está no caminho certo. A concorrência é saudável.", 1, 2, 0, 0),
           A("Exigente", "Ninguém tem vaga garantida neste elenco.", 1, -2, 1, 0)},
          v, best);
  }
  for (const PlayedMatch::Card& card : rep.cards) {
    if (card.kind < 2) continue;
    const Player* p = squadPlayer(c, card.playerId);
    if (!p) continue;
    v["player"] = p->name;
    add(q, 65, "pos-expulsao", "{player} foi expulso. A expulsão custou caro?",
        {A("Dura", "Ele errou e vai ouvir isso de mim. Não pode acontecer.", 0, -5, 1, 1),
         A("Protetora", "Foi um lance de jogo. Ele está chateado e vamos apoiá-lo.", 1, 3, 0, 0),
         A("Revoltada", "O árbitro foi rigoroso demais.", 0, 2, -2, 1, false, "Técnico do {club} critica a arbitragem pela expulsão de {player}")},
        v, p->id);
    break;
  }
  if (theirs == 0) {
    const Player* gk = nullptr;
    int apps = -1;
    for (const Player& p : c.squad) {
      if (!p.isGoalkeeper()) continue;
      const SquadStatus* s = findStatus(c, p.id);
      const int a = s ? s->apps : 0;
      if (a > apps) {
        apps = a;
        gk = &p;
      }
    }
    if (gk) {
      v["player"] = gk->name;
      add(q, 30, "pos-sem-sofrer-gols", "O {club} não sofreu gols. O sistema defensivo encaixou?",
          {A("Coletiva", "A defesa começa no ataque. Foi um trabalho de todos.", 2, 0, 0, 0),
           A("Elogiosa", "{player} foi seguro e passou confiança para a defesa.", 1, 4, 0, 0),
           A("Exigente", "Encaixou, mas ainda podemos defender melhor.", 0, -1, 1, 0)},
          v, gk->id);
    }
  }
  if (k->kind == "league" && leaguePosition(c, c.clubId) == 1 && leagueRoundsPlayed(c) >= 5 && !k->finished)
    add(q, 60, "pos-lideranca", "O {club} está na liderança. É hora de sonhar com o título?",
        {A("Ambiciosa", "Sonhar não custa. Esse grupo tem tudo para isso.", 2, 0, 0, 3, false, "Técnico do {club} admite sonhar com o título"),
         A("Equilibrada", "Ainda falta muito. A liderança agora vale pouco.", 1, 0, 1, 0),
         A("Evasiva", "Não olho a tabela. Só olho o próximo adversário.", 0, 0, 0, 0)},
        v);
  add(q, 10, "pos-proximo", "O que você tira deste jogo para a sequência da temporada?",
      {A("Otimista", "Que o grupo está unido e comprometido.", 2, 0, 0, 0),
       A("Exigente", "Que temos coisas a corrigir, e vamos corrigir.", 1, 0, 1, 0),
       A("Objetiva", "Que precisamos de regularidade.", 0, 0, 0, 0)},
      v);
  Rng rng(hashString(c.id + "|" + pc.key));
  pc.questions = choose(c, std::move(q), 3, rng);
  return pc;
}

// ---------------------------------------------------------------------------
// The special conferences
// ---------------------------------------------------------------------------
std::optional<PressConference> specialConference(const Database& db, const CareerSave& c) {
  for (const std::string& what : c.press.special) {
    PressConference pc;
    pc.kind = "special";
    pc.key = "special:" + what;
    if (conferenceHeld(c, pc.key)) continue;
    const std::string club = clubLabel(db, c.clubId);
    Vars v = {{"club", club}};
    std::vector<Cand> q;
    if (what.rfind("signing:", 0) == 0) {
      const Player* p = squadPlayer(c, what.substr(8));
      if (!p) continue;
      v["player"] = p->name;
      pc.title = "Apresentação de " + p->name;
      pc.subtitle = "Entrevista coletiva no centro de treinamento do " + club;
      add(q, 90, "esp-reforco-motivo", "Por que o {club} foi atrás de {player}?",
          {A("Entusiasmada", "É um jogador que eu queria há muito tempo e que vai nos dar outro nível.", 0, 5, 0, 3, false,
             "{club} apresenta {player}: \"vai nos dar outro nível\""),
           A("Técnica", "Preenche uma necessidade do elenco. Vai somar.", 1, 2, 1, 0),
           A("Contida", "Foi uma oportunidade de mercado que a diretoria soube aproveitar.", 0, -1, 2, 0)},
          v, p->id);
      add(q, 80, "esp-reforco-titular", "{player} chega para ser titular?",
          {A("Direta", "Chega para ser titular, sim.", -2, 5, 0, 1),
           A("Equilibrada", "Chega para brigar por posição, como todos.", 2, 1, 0, 0),
           A("Cautelosa", "Vai precisar de um tempo de adaptação.", 1, -3, 0, 0)},
          v, p->id);
      add(q, 70, "esp-reforco-torcida", "O que o torcedor pode esperar de {player}?",
          {A("Entusiasmada", "Gols, assistências e muita entrega.", 0, 2, 0, 3),
           A("Séria", "Profissionalismo. É um jogador muito sério.", 0, 1, 1, 0),
           A("Cautelosa", "Paciência. Todo jogador precisa de tempo num clube novo.", 0, 1, 0, -1)},
          v, p->id);
    } else if (what.rfind("title:", 0) == 0) {
      const comp::Competition* k = c.competition(what.substr(6));
      if (!k || k->champion != c.clubId) continue;
      v["comp"] = k->name;
      pc.title = "Coletiva do título: " + k->name;
      pc.subtitle = "O " + club + " é campeão";
      add(q, 90, "esp-titulo-mercado", "Campeão da {comp}. O {club} vai ao mercado para manter o nível?",
          {A("Ambiciosa", "Vamos reforçar o elenco. Queremos ganhar mais.", 0, 0, -1, 3),
           A("Equilibrada", "A base está montada. Faremos ajustes pontuais.", 1, 0, 2, 0),
           A("Festiva", "Isso é assunto para depois. Hoje é dia de comemorar.", 1, 0, 0, 1)},
          v);
      add(q, 80, "esp-titulo-momento", "Qual foi o momento decisivo da campanha?",
          {A("Emocionada", "A reação depois das derrotas. O grupo nunca se entregou.", 2, 0, 0, 1),
           A("Analítica", "O trabalho da pré-temporada. Ali começou o título.", 1, 0, 1, 0),
           A("Coletiva", "Cada jogo foi decisivo. Não dá para escolher um só.", 1, 0, 0, 0)},
          v);
      add(q, 70, "esp-titulo-torcida", "O que você diz ao torcedor?",
          {A("Calorosa", "Obrigado. Esse título é de vocês.", 0, 0, 0, 4),
           A("Ambiciosa", "Que o ano que vem será ainda melhor.", 1, 0, -1, 3),
           A("Coletiva", "Que o mérito é dos jogadores.", 3, 0, 0, 1)},
          v);
    } else if (what.rfind("crisis:", 0) == 0) {
      const Form form = formOf(c);
      v["n"] = std::to_string(std::max(form.winless, 3));
      pc.title = "Coletiva: o momento do " + club;
      pc.subtitle = "A sequência sem vitórias aumenta a pressão";
      add(q, 90, "esp-crise-cargo", "São {n} jogos sem vencer. Você pensa em deixar o cargo?",
          {A("Firme", "Não. Fui contratado para resolver e vou resolver.", 1, 0, 1, 1),
           A("Diplomática", "Estou à disposição da diretoria. O clube está acima de mim.", -1, 0, 2, 1),
           A("Dura", "Se eu sair, o problema continua. O elenco precisa reagir.", -3, 0, -1, 1, false,
             "Técnico do {club} transfere a responsabilidade ao elenco")},
          v);
      add(q, 80, "esp-crise-elenco", "O elenco ainda está com você?",
          {A("Confiante", "Está. Vejo empenho todos os dias nos treinos.", 3, 0, 0, 0),
           A("Franca", "Teremos conversas duras nesta semana.", -1, 0, 1, 1),
           A("Dura", "Quem não estiver comprometido não vai jogar.", -2, 0, 1, 2)},
          v);
      add(q, 70, "esp-crise-torcida", "Que mensagem você deixa para o torcedor?",
          {A("Confiante", "Que confie. A virada começa no próximo jogo.", 1, 0, 0, 2),
           A("Equilibrada", "Que cobre, porque é direito dele, mas que apoie no estádio.", 1, 0, 0, 2),
           A("Humilde", "Que entendo a revolta e que o grupo vai dar a resposta.", 1, 0, 0, 1)},
          v);
    } else {
      continue;
    }
    Rng rng(hashString(c.id + "|" + pc.key));
    pc.questions = choose(c, std::move(q), 3, rng);
    return pc;
  }
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// The answers
// ---------------------------------------------------------------------------
namespace {

void markHeld(CareerSave& c, const PressConference& pc) {
  c.press.held.push_back(pc.key);
  if (c.press.held.size() > 300) c.press.held.erase(c.press.held.begin(), c.press.held.begin() + 100);
  if (pc.kind == "special") {
    const std::string what = pc.key.substr(8);
    c.press.special.erase(std::remove(c.press.special.begin(), c.press.special.end(), what), c.press.special.end());
  }
}

std::string signed_(int v) { return v > 0 ? "+" + std::to_string(v) : std::to_string(v); }

}  // namespace

PressOutcome holdConference(const Database& db, CareerSave& c, const PressConference& pc, const std::vector<int>& answers) {
  PressOutcome out;
  if (conferenceHeld(c, pc.key)) return out;
  int team = 0, board = 0, fans = 0;
  bool promise = false;
  std::map<std::string, int> players;
  std::string headline, quote;
  for (size_t i = 0; i < pc.questions.size(); ++i) {
    const PressQuestion& q = pc.questions[i];
    if (q.answers.empty()) continue;
    const int pickIdx = i < answers.size() ? std::clamp(answers[i], 0, static_cast<int>(q.answers.size()) - 1) : 1;
    const PressAnswer& a = q.answers[static_cast<size_t>(pickIdx)];
    team += a.team;
    board += a.board;
    fans += a.fans;
    promise = promise || a.promise;
    if (!q.playerId.empty() && a.player != 0) players[q.playerId] += a.player;
    if (headline.empty() && !a.headline.empty()) {
      headline = a.headline;
      quote = a.text;
    }
    if (quote.empty()) quote = a.text;
    c.press.recent.push_back(q.id);
  }
  if (c.press.recent.size() > 40) c.press.recent.erase(c.press.recent.begin(), c.press.recent.begin() + 10);
  for (SquadStatus& s : c.status) s.morale = std::clamp(s.morale + team, 5, 100);
  for (const auto& [id, d] : players) {
    if (!squadPlayer(c, id)) continue;
    SquadStatus& s = statusOf(c, id);
    s.morale = std::clamp(s.morale + d, 5, 100);
  }
  c.boardConfidence = std::clamp(c.boardConfidence + board, 0, 100);
  c.press.fanSupport = std::clamp(c.press.fanSupport + fans, 0, 100);
  if (promise && pc.kind == "pre") c.press.promise = pc.key;
  if (team) out.lines.push_back("Moral do elenco: " + signed_(team));
  for (const auto& [id, d] : players)
    if (const Player* p = squadPlayer(c, id)) out.lines.push_back("Moral de " + p->name + ": " + signed_(d));
  if (board) out.lines.push_back("Confiança da diretoria: " + signed_(board));
  if (fans) out.lines.push_back("Humor da torcida: " + signed_(fans));
  if (promise && pc.kind == "pre") out.lines.push_back("Você prometeu a vitória: a torcida vai cobrar o resultado.");
  if (out.lines.empty()) out.lines.push_back("A coletiva não mudou o ambiente do clube.");
  const std::string club = clubLabel(db, c.clubId);
  const std::string when = conferenceWhen(pc);
  if (!headline.empty()) {
    addNews(c, "coletiva", headline,
            "Na entrevista coletiva" + (when.empty() ? std::string() : " " + when) + " (" + pc.subtitle + "), o técnico do " + club +
                " disse: \"" + quote + "\"",
            {c.clubId}, 2);
    out.headline = headline;
  } else if (pc.kind != "post") {
    addNews(c, "coletiva", pc.title, "O técnico do " + club + " falou com a imprensa: \"" + quote + "\"", {c.clubId}, 1);
  }
  markHeld(c, pc);
  return out;
}

void skipConference(const Database& db, CareerSave& c, const PressConference& pc) {
  if (conferenceHeld(c, pc.key)) return;
  c.press.fanSupport = std::clamp(c.press.fanSupport - 2, 0, 100);
  c.boardConfidence = std::clamp(c.boardConfidence - 1, 0, 100);
  const std::string club = clubLabel(db, c.clubId);
  addNews(c, "coletiva", "Técnico do " + club + " não comparece à entrevista coletiva",
          "O técnico do " + club + " não falou com a imprensa (" + pc.subtitle + "). A ausência foi criticada por torcedores.", {c.clubId}, 1);
  markHeld(c, pc);
}

void pressAfterMatch(const Database& db, CareerSave& c, const MatchRef& ref) {
  const comp::Competition* k = competitionOf(c, ref);
  const comp::Fixture* f = fixtureOf(c, ref);
  if (!k || !f || !f->played) return;
  const std::string club = clubLabel(db, c.clubId);
  const bool home = f->home == c.clubId;
  bool won = (home ? f->hg : f->ag) > (home ? f->ag : f->hg);
  if (f->penalties && f->hg == f->ag) won = home ? f->hp > f->ap : f->ap > f->hp;
  // the promise
  const std::string preKey = "pre:" + k->id + ":" + std::to_string(f->id);
  if (c.press.promise == preKey) {
    c.press.promise.clear();
    if (won) {
      c.press.fanSupport = std::clamp(c.press.fanSupport + 3, 0, 100);
      c.boardConfidence = std::clamp(c.boardConfidence + 1, 0, 100);
      addNews(c, "coletiva", "Técnico do " + club + " cumpre a promessa", "O técnico havia prometido a vitória antes do jogo, e o time cumpriu.",
              {c.clubId}, 1);
    } else {
      c.press.fanSupport = std::clamp(c.press.fanSupport - 5, 0, 100);
      c.boardConfidence = std::clamp(c.boardConfidence - 2, 0, 100);
      addNews(c, "crise", "Promessa não cumprida: torcida do " + club + " cobra o técnico",
              "O técnico havia prometido a vitória antes do jogo, mas o time não venceu. A cobrança aumentou.", {c.clubId}, 2);
    }
  } else if (!c.press.promise.empty() && c.press.promise.rfind("pre:", 0) == 0) {
    c.press.promise.clear();  // a promise for a match that is gone
  }
  // the fans after the result
  c.press.fanSupport = std::clamp(c.press.fanSupport + (won ? 1 : 0) - (!won && f->hg != f->ag ? 1 : 0), 0, 100);
  // a run of bad results: a crisis conference
  const Form form = formOf(c);
  if (form.winless >= 4 || form.lossesRow >= 3) {
    bool pending = false;
    for (const std::string& s : c.press.special) pending = pending || s.rfind("crisis:", 0) == 0;
    int lastCrisis = -1000;
    for (const std::string& h : c.press.held)
      if (h.rfind("special:crisis:", 0) == 0)
        if (auto d = Date::parse(h.substr(15))) lastCrisis = std::max(lastCrisis, d->toDays());
    if (!pending && c.currentDate.toDays() - lastCrisis > 30) c.press.special.push_back("crisis:" + c.currentDate.iso());
  }
  while (c.press.special.size() > 3) c.press.special.erase(c.press.special.begin());
}

}  // namespace rsf::career
