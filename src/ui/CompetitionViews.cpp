#include "ui/CompetitionViews.hpp"

#include <algorithm>

#include "core/Strings.hpp"
#include "core/Utf8.hpp"
#include "graphics/Draw.hpp"
#include "graphics/Renderers.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"
#include "leagues/Database.hpp"

namespace rsf::compview {

namespace {
bool isMine(const std::vector<std::string>& mine, const std::string& club) {
  return !club.empty() && std::find(mine.begin(), mine.end(), club) != mine.end();
}
}  // namespace

std::vector<comp::Row> shownTable(const Database& db, const comp::Competition& k, int stage, int group) {
  std::vector<comp::Row> rows = comp::standings(k, stage, group);
  bool any = false;
  for (const comp::Row& r : rows) any = any || r.played > 0;
  if (!any) {
    // nobody has played yet: the clubs in alphabetical order (no draw of lots)
    auto name = [&](const std::string& id) {
      const Club* c = db.club(id);
      return c ? c->name : id;
    };
    std::sort(rows.begin(), rows.end(), [&](const comp::Row& a, const comp::Row& b) { return name(a.club) < name(b.club); });
  }
  return rows;
}

void table(const Database& db, const std::vector<std::string>& mineClubs, Rectangle r, const std::vector<comp::Row>& rows, int up, int down,
           widgets::ListState* st, WidgetId id, float maxRow) {
  struct Col {
    const char* label;
    float w;
  };
  const bool wide = r.width > 700;
  const Col all[] = {{"J", 46}, {"V", 46}, {"E", 46}, {"D", 46}, {"GP", 50}, {"GC", 50}, {"SG", 56}, {"PTS", 64}};
  const Col slim[] = {{"J", 40}, {"SG", 50}, {"PTS", 56}};
  const Col* cols = wide ? all : slim;
  const size_t ncols = wide ? std::size(all) : std::size(slim);
  float colsW = 0;
  for (size_t k = 0; k < ncols; ++k) colsW += cols[k].w;
  Rectangle head{r.x, r.y, r.width, 32};
  draw::rect(head, Color{12, 16, 30, 220});
  auto value = [&](const comp::Row& sr, const char* label) -> std::string {
    const std::string l = label;
    if (l == "J") return std::to_string(sr.played);
    if (l == "V") return std::to_string(sr.won);
    if (l == "E") return std::to_string(sr.drawn);
    if (l == "D") return std::to_string(sr.lost);
    if (l == "GP") return std::to_string(sr.goalsFor);
    if (l == "GC") return std::to_string(sr.goalsAgainst);
    if (l == "SG") return sr.goalDifference() == 0 ? std::string("0") : str::fmt("%+d", sr.goalDifference());
    return std::to_string(sr.points);
  };
  auto drawCols = [&](Rectangle row, const comp::Row* sr, Color color, bool header) {
    float x = row.x + row.width - colsW - 10;
    for (size_t k = 0; k < ncols; ++k) {
      const bool pts = k + 1 == ncols;
      drawTextBox(header ? std::string(cols[k].label) : value(*sr, cols[k].label), {x, row.y, cols[k].w, row.height},
                  ts(header || pts ? Face::Heading : Face::BodySemi, header ? 18 : 20, color), HAlign::Center);
      x += cols[k].w;
    }
  };
  drawTextBox("#", {head.x + 4, head.y, 36, head.height}, ts(Face::Heading, 18, theme::textMuted), HAlign::Center);
  drawTextBox("CLUBE", {head.x + 50, head.y, 300, head.height}, ts(Face::Heading, 18, theme::textMuted), HAlign::Left);
  drawCols(head, nullptr, theme::textMuted, true);
  Rectangle listR{r.x, head.y + head.height + 3, r.width, r.y + r.height - head.y - head.height - 3};
  const float rowH = std::max(26.0f, std::min(maxRow, listR.height / std::max<size_t>(1, rows.size())));
  auto drawRow = [&](int i, Rectangle row, bool selected, bool focused) {
    const comp::Row& sr = rows[static_cast<size_t>(i)];
    const bool mine = isMine(mineClubs, sr.club);
    const bool hot = selected && focused;
    Color fill = hot ? theme::lime : (mine ? Color{225, 242, 92, 34} : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y, row.width, row.height - 1}, fill);
    const int n = static_cast<int>(rows.size());
    if (i < up) draw::rect({row.x, row.y, 4, row.height - 1}, kZoneUp);
    else if (down > 0 && i >= n - down) draw::rect({row.x, row.y, 4, row.height - 1}, kZoneDown);
    else if (mine && !hot) draw::rect({row.x, row.y, 4, row.height - 1}, theme::lime);
    Color text = hot ? theme::textOnLime : (mine ? theme::lime : theme::text);
    drawTextBox(std::to_string(i + 1), {row.x + 4, row.y, 36, row.height}, ts(Face::Heading, 20, text), HAlign::Center);
    const Club* club = db.club(sr.club);
    float cs = row.height - 8;
    if (club) drawClubCrest(*club, {row.x + 48, row.y + 4, cs, cs});
    drawTextBox(club ? club->name : sr.club, {row.x + 56 + cs, row.y, row.width - colsW - 76 - cs, row.height},
                ts(mine ? Face::BodyBold : Face::BodySemi, 20, text), HAlign::Left, VAlign::Middle, 13);
    drawCols(row, &sr, text, false);
  };
  if (st) {
    widgets::list(id, listR, static_cast<int>(rows.size()), rowH, *st, drawRow);
  } else {
    for (size_t i = 0; i < rows.size(); ++i) drawRow(static_cast<int>(i), {listR.x, listR.y + i * rowH, listR.width, rowH}, false, false);
  }
}

std::string tieScore(const comp::Competition& k, int stage, int tie, const comp::Tie& t) {
  std::vector<const comp::Fixture*> legs;
  for (const comp::Fixture& f : k.fixtures)
    if (f.stage == stage && f.tie == tie) legs.push_back(&f);
  std::sort(legs.begin(), legs.end(), [](const comp::Fixture* a, const comp::Fixture* b) { return a->leg < b->leg; });
  if (legs.empty()) return t.bye() ? "folga" : "";
  std::string out;
  int aggA = 0, aggB = 0;
  bool allPlayed = true;
  for (const comp::Fixture* f : legs) {
    if (!out.empty()) out += "  ";
    if (!f->played) {
      out += f->date.br().substr(0, 5);
      allPlayed = false;
      continue;
    }
    // from the point of view of a (the first club shown)
    const int ga = f->home == t.a ? f->hg : f->ag, gb = f->home == t.a ? f->ag : f->hg;
    aggA += ga;
    aggB += gb;
    out += str::fmt("%d-%d", ga, gb);
    if (f->penalties) out += str::fmt(" (p %d-%d)", f->home == t.a ? f->hp : f->ap, f->home == t.a ? f->ap : f->hp);
  }
  if (legs.size() > 1 && allPlayed) out += str::fmt("  [%d-%d]", aggA, aggB);
  return out;
}

void knockout(const Database& db, const std::vector<std::string>& mineClubs, const comp::Competition& k, Rectangle r, widgets::ListState& st,
              WidgetId id) {
  struct Item {
    int stage = -1, tie = -1;  // tie -1: the stage's header; -2: the byes' caption; -3: a row of byes
    std::vector<std::string> byes;
  };
  std::vector<Item> items;
  for (size_t s = 0; s < k.stages.size(); ++s) {
    const comp::Stage& stage = k.stages[s];
    if (stage.kind != comp::StageKind::Knockout) continue;
    items.push_back({static_cast<int>(s), -1, {}});
    if (!stage.drawn) continue;
    std::vector<std::string> byes;
    for (size_t t = 0; t < stage.ties.size(); ++t) {
      if (stage.ties[t].bye()) byes.push_back(stage.ties[t].a);
      else items.push_back({static_cast<int>(s), static_cast<int>(t), {}});
    }
    if (byes.empty()) continue;
    items.push_back({static_cast<int>(s), -2, {}});
    for (size_t b = 0; b < byes.size(); b += 3)
      items.push_back({static_cast<int>(s), -3, std::vector<std::string>(byes.begin() + static_cast<std::ptrdiff_t>(b),
                                                                         byes.begin() + static_cast<std::ptrdiff_t>(std::min(byes.size(), b + 3)))});
  }
  widgets::list(id, r, static_cast<int>(items.size()), 44, st, [&](int i, Rectangle row, bool selected, bool focused) {
    const Item& it = items[static_cast<size_t>(i)];
    const comp::Stage& stage = k.stages[static_cast<size_t>(it.stage)];
    const bool hot = selected && focused;
    if (it.tie == -2) {
      int n = 0;
      for (const comp::Tie& t : stage.ties) n += t.bye() ? 1 : 0;
      drawTextBox(str::fmt("COM FOLGA NESTA FASE (%d): ENTRAM NA SEGUINTE", n), {row.x + 14, row.y, row.width - 28, row.height},
                  ts(Face::Heading, 18, hot ? theme::lime : theme::textMuted), HAlign::Left);
      return;
    }
    if (it.tie == -3) {
      draw::rect({row.x, row.y, row.width, row.height - 1}, hot ? theme::lime : Color{22, 28, 44, 200});
      const float cw = row.width / 3.0f, cs = row.height - 14;
      for (size_t b = 0; b < it.byes.size(); ++b) {
        const std::string& club = it.byes[b];
        const Club* cl = db.club(club);
        const bool mine = isMine(mineClubs, club);
        const float x = row.x + 10 + static_cast<float>(b) * cw;
        if (cl) drawClubCrest(*cl, {x, row.y + 7, cs, cs});
        drawTextBox(cl ? cl->name : club, {x + cs + 8, row.y, cw - cs - 22, row.height},
                    ts(mine ? Face::BodyBold : Face::BodySemi, 18, hot ? theme::textOnLime : (mine ? theme::lime : theme::textSoft)),
                    HAlign::Left, VAlign::Middle, 12);
      }
      return;
    }
    if (it.tie < 0) {
      draw::rect({row.x, row.y + 2, row.width, row.height - 4}, hot ? theme::lime : Color{12, 16, 30, 230});
      std::string right = stage.drawn ? (stage.legs >= 2 ? std::string("ida e volta") : std::string("jogo único")) : std::string("a sortear");
      if (!stage.dates.empty()) right += "  •  " + stage.dates.front().br();
      drawTextBox(utf8::upper(stage.name), {row.x + 14, row.y, row.width * 0.6f, row.height},
                  ts(Face::Heading, 22, hot ? theme::textOnLime : theme::cyan), HAlign::Left);
      drawTextBox(right, {row.x + row.width * 0.5f, row.y, row.width * 0.5f - 14, row.height},
                  ts(Face::BodySemi, 18, hot ? theme::textOnLime : theme::textSoft), HAlign::Right);
      return;
    }
    const comp::Tie& t = stage.ties[static_cast<size_t>(it.tie)];
    const bool mine = isMine(mineClubs, t.a) || isMine(mineClubs, t.b);
    Color fill = hot ? theme::lime : (mine ? Color{225, 242, 92, 34} : (i % 2 ? theme::rowAlt : Color{22, 28, 44, 200}));
    draw::rect({row.x, row.y, row.width, row.height - 1}, fill);
    const float cs = row.height - 12, mid = row.x + row.width / 2;
    // names: the left one up to the middle, the right one from the middle
    {
      const Club* ca = db.club(t.a);
      const bool wa = t.winner == t.a;
      Color ta = hot ? theme::textOnLime : (wa ? theme::lime : (t.decided() ? theme::textMuted : theme::text));
      if (ca) drawClubCrest(*ca, {row.x + 10, row.y + 6, cs, cs});
      drawTextBox(ca ? ca->name : t.a, {row.x + 18 + cs, row.y, mid - 120 - row.x - 18 - cs, row.height},
                  ts(wa ? Face::BodyBold : Face::BodySemi, 19, ta), HAlign::Left, VAlign::Middle, 12);
    }
    if (!t.bye()) {
      const Club* cb = db.club(t.b);
      const bool wb = t.winner == t.b;
      Color tb = hot ? theme::textOnLime : (wb ? theme::lime : (t.decided() ? theme::textMuted : theme::text));
      if (cb) drawClubCrest(*cb, {row.x + row.width - 10 - cs, row.y + 6, cs, cs});
      drawTextBox(cb ? cb->name : t.b, {mid + 120, row.y, row.x + row.width - 18 - cs - mid - 120, row.height},
                  ts(wb ? Face::BodyBold : Face::BodySemi, 19, tb), HAlign::Right, VAlign::Middle, 12);
    }
    drawTextBox(tieScore(k, it.stage, it.tie, t), {mid - 115, row.y, 230, row.height},
                ts(Face::Heading, 18, hot ? theme::textOnLime : theme::text), HAlign::Center, VAlign::Middle, 12);
  });
}

void groups(const Database& db, const std::vector<std::string>& mine, const comp::Competition& k, Rectangle r) {
  if (k.stages.empty()) return;
  const comp::Stage& g = k.stages.front();
  const int n = static_cast<int>(g.groups.size());
  if (n <= 0) return;
  const int cols = 2, rows = (n + 1) / 2;
  const float gap = 12, w = (r.width - gap) / cols, h = (r.height - gap * (rows - 1)) / rows;
  for (int i = 0; i < n; ++i) {
    Rectangle cell{r.x + (i % cols) * (w + gap), r.y + (i / cols) * (h + gap), w, h};
    drawTextBox(str::fmt("GRUPO %c", 'A' + i), {cell.x + 6, cell.y, cell.width, 28}, ts(Face::Heading, 20, theme::cyan), HAlign::Left);
    table(db, mine, {cell.x, cell.y + 30, cell.width, cell.height - 30}, shownTable(db, k, 0, i), k.rules.qualifiers, 0, nullptr, WidgetId{},
          34);
  }
}

}  // namespace rsf::compview
