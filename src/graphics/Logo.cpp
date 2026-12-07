#include "graphics/Logo.hpp"

#include "graphics/Draw.hpp"
#include "graphics/Text.hpp"
#include "graphics/Theme.hpp"

namespace rsf {

float drawGameLogo(Vector2 p, float h, float alpha) {
  Color white = theme::withAlpha(theme::text, alpha);
  Color lime = theme::withAlpha(theme::lime, alpha);
  Color blue = theme::withAlpha(theme::lightBlue, alpha);
  float bar = h * 0.09f;
  draw::slanted({p.x, p.y + h * 0.04f, bar, h * 0.92f}, h * 0.08f, lime);
  float x = p.x + bar + h * 0.18f;
  float top = h * 0.24f;
  TextStyle small = ts(Face::Heading, top, blue, top * 0.18f);
  drawText("REALISTIC SANDBOX", {x + h * 0.02f, p.y}, small);
  float big = h * 0.74f;
  TextStyle word = ts(Face::Display, big, white);
  float y = p.y + top * 0.92f;
  drawText("FOOTBALL", {x, y}, word);
  float w = textWidth("FOOTBALL", word);
  float plateX = x + w + h * 0.12f;
  float plateW = textWidth("27", ts(Face::Display, big, white)) + h * 0.36f;
  Rectangle plate{plateX, y + big * 0.08f, plateW, big * 0.9f};
  draw::slanted(plate, h * 0.12f, lime);
  drawTextBox("27", plate, ts(Face::Display, big * 0.92f, theme::withAlpha(theme::textOnLime, alpha)), HAlign::Center, VAlign::Middle);
  return plateX + plateW - p.x;
}

float gameLogoWidth(float h) {
  float bar = h * 0.09f;
  float big = h * 0.74f;
  float w = textWidth("FOOTBALL", ts(Face::Display, big, WHITE));
  float plateW = textWidth("27", ts(Face::Display, big, WHITE)) + h * 0.36f;
  return bar + h * 0.18f + w + h * 0.12f + plateW;
}

}  // namespace rsf
