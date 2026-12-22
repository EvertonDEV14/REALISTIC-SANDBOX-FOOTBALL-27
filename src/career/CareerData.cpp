#include "career/CareerData.hpp"

#include <algorithm>

namespace rsf {

namespace {

Date dateOf(const Json& j, const char* key) { return Date::parse(jstr(j, key)).value_or(Date{}); }

std::vector<std::string> strings(const Json& j, const char* key) {
  std::vector<std::string> out;
  if (const Json* a = jarr(j, key))
    for (const auto& v : *a)
      if (v.is_string()) out.push_back(v.get<std::string>());
  return out;
}

bool valid(const Date& d) { return d.year > 0; }

}  // namespace

Json contractToJson(const Contract& k) {
  Json j{{"wage", k.wageWeekly}, {"until", k.until.iso()}};
  if (!k.loanFrom.empty()) {
    j["loanFrom"] = k.loanFrom;
    j["loanUntil"] = k.loanUntil.iso();
    j["loanWageShare"] = k.loanWageShare;
  }
  return j;
}

Contract contractFromJson(const Json& j) {
  Contract k;
  k.wageWeekly = std::max(0.0, jnum(j, "wage"));
  k.until = dateOf(j, "until");
  k.loanFrom = jstr(j, "loanFrom");
  k.loanUntil = dateOf(j, "loanUntil");
  k.loanWageShare = std::clamp(jnum(j, "loanWageShare", 1.0), 0.0, 1.0);
  return k;
}

Json worldToJson(const CareerWorld& w) {
  Json j = Json::object();
  j["clubOf"] = w.clubOf;
  Json players = Json::object();
  for (const auto& [id, p] : w.players) players[id] = playerToJson(p);
  j["players"] = players;
  Json contracts = Json::object();
  for (const auto& [id, k] : w.contracts) contracts[id] = contractToJson(k);
  j["contracts"] = contracts;
  Json moves = Json::array();
  for (const PlayerMove& m : w.moves)
    moves.push_back(Json{{"player", m.playerId}, {"from", m.from}, {"to", m.to}, {"date", m.date.iso()}, {"fee", m.fee},
                         {"kind", m.kind}});
  j["moves"] = moves;
  Json pending = Json::array();
  for (const PendingDeal& d : w.pending)
    pending.push_back(Json{{"player", d.playerId}, {"from", d.from}, {"to", d.to}, {"fee", d.fee}, {"loan", d.loan},
                           {"announced", d.announced.iso()}, {"completes", d.completes.iso()}, {"fallsThrough", d.fallsThrough}});
  j["pending"] = pending;
  j["budgets"] = w.budgets;
  Json offers = Json::array();
  for (const TransferOffer& o : w.offers)
    offers.push_back(Json{{"id", o.id}, {"player", o.playerId}, {"seller", o.seller}, {"buyer", o.buyer}, {"loan", o.loan},
                          {"fee", o.fee}, {"wageShare", o.wageShare}, {"made", o.made.iso()}, {"expires", o.expires.iso()},
                          {"state", o.state}, {"counter", o.counter}, {"rounds", o.rounds}, {"note", o.note}});
  j["offers"] = offers;
  j["shortlist"] = w.shortlist;
  j["forSale"] = w.forSale;
  j["forLoan"] = w.forLoan;
  Json closed = Json::object();
  for (const auto& [id, d] : w.talksClosed) closed[id] = d.iso();
  j["talksClosed"] = closed;
  j["evolution"] = w.evolution;
  return j;
}

void worldFromJson(const Json& j, CareerWorld& w) {
  w = CareerWorld{};
  if (const Json* m = jobj(j, "clubOf"))
    for (auto it = m->begin(); it != m->end(); ++it)
      if (it.value().is_string()) w.clubOf[it.key()] = it.value().get<std::string>();
  if (const Json* m = jobj(j, "players"))
    for (auto it = m->begin(); it != m->end(); ++it) {
      Player p;
      if (playerFromJson(it.value(), p, nullptr)) w.players[it.key()] = std::move(p);
    }
  if (const Json* m = jobj(j, "contracts"))
    for (auto it = m->begin(); it != m->end(); ++it)
      if (it.value().is_object()) w.contracts[it.key()] = contractFromJson(it.value());
  if (const Json* a = jarr(j, "moves"))
    for (const auto& m : *a) {
      PlayerMove mv;
      mv.playerId = jstr(m, "player");
      mv.from = jstr(m, "from");
      mv.to = jstr(m, "to");
      mv.date = dateOf(m, "date");
      mv.fee = jnum(m, "fee");
      mv.kind = jstr(m, "kind", "transfer");
      if (!mv.playerId.empty()) w.moves.push_back(std::move(mv));
    }
  if (const Json* a = jarr(j, "pending"))
    for (const auto& m : *a) {
      PendingDeal d;
      d.playerId = jstr(m, "player");
      d.from = jstr(m, "from");
      d.to = jstr(m, "to");
      d.fee = jnum(m, "fee");
      d.loan = jbool(m, "loan");
      d.announced = dateOf(m, "announced");
      d.completes = dateOf(m, "completes");
      d.fallsThrough = jbool(m, "fallsThrough");
      if (!d.playerId.empty() && valid(d.completes)) w.pending.push_back(std::move(d));
    }
  if (const Json* m = jobj(j, "budgets"))
    for (auto it = m->begin(); it != m->end(); ++it)
      if (it.value().is_number()) w.budgets[it.key()] = it.value().get<double>();
  if (const Json* a = jarr(j, "offers"))
    for (const auto& m : *a) {
      TransferOffer o;
      o.id = jstr(m, "id");
      o.playerId = jstr(m, "player");
      o.seller = jstr(m, "seller");
      o.buyer = jstr(m, "buyer");
      o.loan = jbool(m, "loan");
      o.fee = jnum(m, "fee");
      o.wageShare = std::clamp(jnum(m, "wageShare", 1.0), 0.0, 1.0);
      o.made = dateOf(m, "made");
      o.expires = dateOf(m, "expires");
      o.state = jstr(m, "state", "pending");
      o.counter = jnum(m, "counter");
      o.rounds = jint(m, "rounds");
      o.note = jstr(m, "note");
      if (!o.id.empty() && !o.playerId.empty()) w.offers.push_back(std::move(o));
    }
  w.shortlist = strings(j, "shortlist");
  w.forSale = strings(j, "forSale");
  w.forLoan = strings(j, "forLoan");
  if (const Json* m = jobj(j, "evolution"))
    for (auto it = m->begin(); it != m->end(); ++it)
      if (it.value().is_number_integer()) w.evolution[it.key()] = std::clamp(it.value().get<int>(), -60, 60);
  if (const Json* m = jobj(j, "talksClosed"))
    for (auto it = m->begin(); it != m->end(); ++it)
      if (it.value().is_string())
        if (auto d = Date::parse(it.value().get<std::string>())) w.talksClosed[it.key()] = *d;
}

Json trainingToJson(const TrainingPlan& t) {
  return Json{{"focus", static_cast<int>(t.focus)}, {"load", static_cast<int>(t.load)}, {"autoAdjust", t.autoAdjust},
              {"cohesion", t.cohesion}, {"prepared", t.prepared}, {"preparedFor", t.preparedFor}, {"lastDays", t.lastDays}};
}

TrainingPlan trainingFromJson(const Json& j) {
  TrainingPlan t;
  t.focus = static_cast<TrainingFocus>(std::clamp(jint(j, "focus", static_cast<int>(t.focus)), 0, kTrainingFocusCount - 1));
  t.load = static_cast<TrainingLoad>(std::clamp(jint(j, "load", static_cast<int>(t.load)), 0, kTrainingLoadCount - 1));
  t.autoAdjust = jbool(j, "autoAdjust", true);
  t.cohesion = std::clamp(jint(j, "cohesion", t.cohesion), 0, 100);
  t.prepared = std::clamp(jint(j, "prepared", 0), 0, 3);
  t.preparedFor = jstr(j, "preparedFor");
  if (const Json* a = jarr(j, "lastDays"))
    for (const auto& v : *a)
      if (v.is_number_integer()) t.lastDays.push_back(std::clamp(v.get<int>(), 0, kTrainingFocusCount - 1));
  while (t.lastDays.size() > 7) t.lastDays.erase(t.lastDays.begin());
  return t;
}

Json sponsorToJson(const SponsorDeal& s) {
  return Json{{"id", s.id}, {"slot", s.slot}, {"brand", s.brand}, {"sector", s.sector}, {"perSeason", s.perSeason},
              {"seasons", s.seasons}, {"fromSeason", s.fromSeason}, {"goalKind", s.goalKind}, {"goalValue", s.goalValue},
              {"goalComp", s.goalComp}, {"bonus", s.bonus}, {"cutIfMissed", s.cutIfMissed}, {"signed", s.signedDeal},
              {"offerExpires", s.offerExpires.iso()}, {"metSeason", s.metSeason}, {"missedSeason", s.missedSeason},
              {"paidThisSeason", s.paidThisSeason}, {"dueThisSeason", s.dueThisSeason}, {"lastPaidMonth", s.lastPaidMonth}};
}

SponsorDeal sponsorFromJson(const Json& j) {
  SponsorDeal s;
  s.id = jstr(j, "id");
  s.slot = jstr(j, "slot");
  s.brand = jstr(j, "brand");
  s.sector = jstr(j, "sector");
  s.perSeason = std::max(0.0, jnum(j, "perSeason"));
  s.seasons = std::max(1, jint(j, "seasons", 1));
  s.fromSeason = std::max(1, jint(j, "fromSeason", 1));
  s.goalKind = jstr(j, "goalKind");
  s.goalValue = jint(j, "goalValue");
  s.goalComp = jstr(j, "goalComp");
  s.bonus = std::max(0.0, jnum(j, "bonus"));
  s.cutIfMissed = std::clamp(jnum(j, "cutIfMissed"), 0.0, 0.5);
  s.signedDeal = jbool(j, "signed");
  s.offerExpires = dateOf(j, "offerExpires");
  s.metSeason = jint(j, "metSeason");
  s.missedSeason = jint(j, "missedSeason");
  s.paidThisSeason = jnum(j, "paidThisSeason");
  s.dueThisSeason = jnum(j, "dueThisSeason");
  s.lastPaidMonth = jint(j, "lastPaidMonth");
  return s;
}

Json newsToJson(const NewsItem& n) {
  Json j{{"id", n.id},           {"date", n.date.iso()},         {"category", n.category}, {"headline", n.headline},
         {"body", n.body},       {"importance", n.importance},   {"aboutClub", n.aboutClub}, {"read", n.read}};
  if (!n.clubs.empty()) j["clubs"] = n.clubs;
  if (!n.playerId.empty()) j["player"] = n.playerId;
  return j;
}

NewsItem newsFromJson(const Json& j) {
  NewsItem n;
  n.id = jstr(j, "id");
  n.date = dateOf(j, "date");
  n.category = jstr(j, "category");
  n.headline = jstr(j, "headline");
  n.body = jstr(j, "body");
  n.clubs = strings(j, "clubs");
  n.playerId = jstr(j, "player");
  n.importance = std::clamp(jint(j, "importance", 1), 1, 3);
  n.aboutClub = jbool(j, "aboutClub");
  n.read = jbool(j, "read");
  return n;
}

Json pressToJson(const PressState& p) {
  Json j{{"fanSupport", p.fanSupport}, {"recent", p.recent}, {"held", p.held}, {"special", p.special}};
  if (!p.promise.empty()) j["promise"] = p.promise;
  return j;
}

PressState pressFromJson(const Json& j) {
  PressState p;
  p.fanSupport = std::clamp(jint(j, "fanSupport", 60), 0, 100);
  p.recent = strings(j, "recent");
  p.held = strings(j, "held");
  p.special = strings(j, "special");
  p.promise = jstr(j, "promise");
  return p;
}

Json playerTrainingToJson(const PlayerTraining& t) {
  Json j{{"xp", t.xp}, {"ovrAtSeasonStart", t.ovrAtSeasonStart}, {"growth", t.growth}};
  if (!t.focus.empty()) j["focus"] = t.focus;
  return j;
}

PlayerTraining playerTrainingFromJson(const Json& j) {
  PlayerTraining t;
  t.focus = jstr(j, "focus");
  if (const Json* a = jarr(j, "xp"))
    for (size_t i = 0; i < a->size() && i < t.xp.size(); ++i)
      if ((*a)[i].is_number()) t.xp[i] = std::clamp((*a)[i].get<float>(), 0.0f, 1000.0f);
  t.ovrAtSeasonStart = jint(j, "ovrAtSeasonStart");
  t.growth = jint(j, "growth");
  return t;
}

}  // namespace rsf
