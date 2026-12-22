#include "matchday/MatchOutcome.hpp"

#include <algorithm>

namespace rsf {

MatchOutcome outcomeOf(const match::Match& m, bool abandoned) {
  MatchOutcome o;
  o.homeGoals = m.teams[0].score;
  o.awayGoals = m.teams[1].score;
  for (const match::GoalRecord& g : m.stats.goals) {
    MatchOutcome::Goal og;
    // the minute as the scoreboard shows it ("45+2" counts as 45, "90+3" as 90)
    og.minute = std::clamp(g.minute + (g.added > 0 ? 0 : 1), 1, 90);
    og.home = g.team == 0;
    og.playerId = g.scorerId;
    og.ownGoal = g.ownGoal;
    og.penalty = g.penalty;
    o.goals.push_back(og);
  }
  for (const match::CardRecord& c : m.stats.cards) o.cards.push_back({c.team == 0, c.playerId, c.kind});
  // who played: the starters and the substitutes who came on
  for (int t = 0; t < 2; ++t) {
    auto& list = o.played[static_cast<size_t>(t)];
    for (const Player& p : m.config().teams[static_cast<size_t>(t)].starters) list.push_back(p.id);
    for (const match::SubRecord& sr : m.stats.subs)
      if (sr.team == t && !sr.inId.empty() && std::find(list.begin(), list.end(), sr.inId) == list.end()) list.push_back(sr.inId);
  }
  o.abandoned = abandoned && m.phase() != match::Phase::FullTime;
  o.minute = o.abandoned ? std::clamp(m.displayMinute(), 0, 90) : 90;
  return o;
}

}  // namespace rsf
