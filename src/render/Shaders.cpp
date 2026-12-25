#include "render/Shaders.hpp"

#include "core/Log.hpp"
#include "render/Gfx.hpp"
#include "rlgl.h"

namespace rsf::render {

namespace {

// ---------------------------------------------------------------------------
// Shared fragment code: hemisphere ambient + key light, Blinn specular, fog.
// ---------------------------------------------------------------------------
const char* kLightFns = R"(
uniform vec3 uSunDir;
uniform vec3 uSunColor;
uniform vec3 uSkyAmb;
uniform vec3 uGroundAmb;
uniform vec3 uViewPos;
uniform vec3 uFogColor;
uniform float uFogDensity;
vec3 lightDiffuse(vec3 base, vec3 n) {
  float ndl = max(dot(n, -uSunDir), 0.0);
  vec3 amb = mix(uGroundAmb, uSkyAmb, n.y * 0.5 + 0.5);
  return base * (amb + uSunColor * ndl);
}
float specTerm(vec3 n, vec3 pos, float power) {
  vec3 v = normalize(uViewPos - pos);
  vec3 h = normalize(v - uSunDir);
  return pow(max(dot(n, h), 0.0), power);
}
vec3 applyFog(vec3 c, vec3 pos) {
  float d = length(uViewPos - pos);
  float f = 1.0 - exp(-uFogDensity * d);
  return mix(c, uFogColor, clamp(f, 0.0, 1.0));
}
)";

// ---------------------------------------------------------------------------
// Lit: static scenery (stadium, goal frames, boards, props, nets, flags).
// uv2.x = emissive amount (LED boards, lamps, lit windows).
// ---------------------------------------------------------------------------
const char* kLitVs = R"(
ATTR vec3 vertexPosition;
ATTR vec2 vertexTexCoord;
ATTR vec2 vertexTexCoord2;
ATTR vec3 vertexNormal;
ATTR vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec2 vUv;
VARY vec4 vCol;
VARY float vEmit;
void main() {
  vec4 wp = matModel * vec4(vertexPosition, 1.0);
  vPos = wp.xyz;
  vNrm = normalize((matNormal * vec4(vertexNormal, 0.0)).xyz);
  vUv = vertexTexCoord;
  vCol = vertexColor;
  vEmit = vertexTexCoord2.x;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

const char* kLitFs = R"(
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec2 vUv;
VARY vec4 vCol;
VARY float vEmit;
uniform sampler2D texture0;
uniform vec4 colDiffuse;
uniform float uAlphaCut;
uniform float uSpec;
uniform vec2 uUvOffset;
uniform float uTwoSided;
uniform float uEmitBoost;
uniform float uCords;
LIGHT_FNS
void main() {
  vec4 t = TEX(texture0, vUv + uUvOffset);
  vec4 base = t * colDiffuse * vCol;
  if (base.a < uAlphaCut) discard;
  vec3 n = normalize(vNrm);
  if (uTwoSided > 0.5 && dot(n, uViewPos - vPos) < 0.0) n = -n;
  vec3 c;
  if (uCords > 0.5) {
    // goal nets: thin round cords lying in the surface are lit from any side
    // (a cord never stands in the shade of its own panel); a little less
    // when the light runs along the panel, and darker near the grass
    float nl = dot(n, -uSunDir);
    float fibre = 1.0 - 0.36 * (1.0 - nl * nl);
    vec3 amb = mix(uGroundAmb, uSkyAmb, 0.62);
    float low = mix(0.84, 1.0, clamp(vPos.y / 1.6, 0.0, 1.0));
    c = base.rgb * (amb + uSunColor * fibre * 0.8) * low;
  } else {
    c = lightDiffuse(base.rgb, n);
    if (uSpec > 0.0) c += uSunColor * uSpec * specTerm(n, vPos, 40.0);
  }
  c = mix(c, base.rgb * uEmitBoost, clamp(vEmit, 0.0, 1.0));
  FRAG = vec4(applyFog(c, vPos), base.a);
}
)";

// ---------------------------------------------------------------------------
// Pitch: mowing patterns with soft edges, turf detail from a CC0 photo texture
// (texture2), analytic markings (always sharp), wear, wetness and the ground
// shadow texture (one floodlight per channel).
// ---------------------------------------------------------------------------
const char* kPitchVs = R"(
ATTR vec3 vertexPosition;
uniform mat4 mvp;
uniform mat4 matModel;
VARY vec3 vPos;
void main() {
  vPos = (matModel * vec4(vertexPosition, 1.0)).xyz;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

const char* kPitchFs = R"(
VARY vec3 vPos;
uniform sampler2D texture0;
uniform sampler2D texture1;
uniform sampler2D texture2;
uniform vec3 uGrassA;
uniform vec3 uGrassB;
uniform float uPattern;
uniform mat4 uShadowVP;
uniform vec4 uShadowWeights;
uniform float uShadowOn;
uniform float uWet;
uniform vec3 uLineColor;
uniform float uWear;
uniform float uDetailOn;
uniform float uMacroOn;
uniform float uTechArea;
LIGHT_FNS
float segX(vec2 p, float x0, float x1, float z) { return length(vec2(max(max(x0 - p.x, p.x - x1), 0.0), p.y - z)); }
float segZ(vec2 p, float z0, float z1, float x) { return length(vec2(p.x - x, max(max(z0 - p.y, p.y - z1), 0.0))); }
float markings(vec2 p) {
  vec2 q = abs(p);
  float d = segX(q, 0.0, 52.5, 34.0);
  d = min(d, segZ(q, 0.0, 34.0, 52.5));
  d = min(d, segZ(q, 0.0, 34.0, 0.0));
  d = min(d, abs(length(p) - 9.15));
  d = min(d, max(length(p) - 0.05, 0.0));
  d = min(d, segZ(q, 0.0, 20.16, 36.0));
  d = min(d, segX(q, 36.0, 52.5, 20.16));
  d = min(d, segZ(q, 0.0, 9.16, 47.0));
  d = min(d, segX(q, 47.0, 52.5, 9.16));
  d = min(d, max(length(q - vec2(41.5, 0.0)) - 0.05, 0.0));
  if (q.x < 36.0) d = min(d, abs(length(q - vec2(41.5, 0.0)) - 9.15));
  if (q.x <= 52.5 && q.y <= 34.0) d = min(d, abs(length(q - vec2(52.5, 34.0)) - 1.0));
  return d;
}
float techArea(vec2 p) {
  if (p.y > -34.7 || p.y < -38.3) return 10.0;
  vec2 q = vec2(abs(p.x), p.y);
  float d = segX(q, 5.0, 17.0, -35.0);
  d = min(d, segZ(q, -38.3, -35.0, 5.0));
  d = min(d, segZ(q, -38.3, -35.0, 17.0));
  float dash = step(0.5, fract((q.x - q.y) * 1.4));
  return mix(10.0, d, dash);
}
// Mowing pattern: x counts stripes (an edge at every integer; the odd ones are
// mown the other way). 0..1 with a soft edge (the blades of both stripes lean
// across it) instead of a step, never sharper than a pixel so that the far
// stripes do not shimmer.
float mow(float x) {
  float w = max(0.085, fwidth(x) * 2.6);
  return smoothstep(-w, w, -sin(x * 3.14159265));
}
void main() {
  vec2 p = vPos.xz;
  float n1 = TEX(texture0, p * 0.29).r;
  float n2 = TEX(texture0, p * 0.041 + vec2(0.37, 0.11)).r;
  float n3 = TEX(texture0, p * 0.11 + vec2(0.61, 0.29)).r;
  float fp = length(fwidth(p));  // metres covered by this pixel
  // Turf detail (CC0 photo, high-passed; 0.5 = no change): the blades at their
  // real size in a 1.4 m tile and, for the far camera, the same texture larger
  // and turned, so the grain stays visible without a repeating grid.
  vec3 det = vec3(0.5);
  if (uDetailOn > 0.5) {
    det = TEX(texture2, p * 0.714).rgb;
    if (uMacroOn > 0.5) {
      vec2 q = vec2(0.8 * p.x - 0.6 * p.y, 0.6 * p.x + 0.8 * p.y) * 0.16 + vec2(0.37, 0.71);
      det = mix(det, TEX(texture2, q).rgb, smoothstep(0.006, 0.03, fp));
    }
  }
  float bright = (det.r - 0.5) * 0.8;  // blade brightness / local mean - 1
  float tint = (det.g - 0.5) * 0.667;  // blade red/green ratio / local mean - 1
  float hgt = (det.b - 0.5) * 0.526;   // blade height - local mean
  // Stripes with a slightly irregular edge (the mower's line wanders a few
  // centimetres; up close single blades cross it).
  float jit = (n1 - 0.5) * 0.24 + hgt * 0.25;
  float par = 0.0;
  if (uPattern < 0.5) par = mow((p.x + 52.5 + jit) / 5.25);
  else if (uPattern < 1.5) {
    float a = mow((p.x + 52.5 + jit) / 5.25);
    float b = mow((p.y + 34.0 + jit) / 5.6667);
    par = a + b - 2.0 * a * b;
  } else if (uPattern < 2.5) par = mow((length(p) + jit) / 4.6);
  else if (uPattern < 3.5) par = mow((p.x + p.y + jit) / 6.2);
  // The stripes come from the blades leaning one way or the other: stronger
  // seen low across the pitch than from above, and not equal everywhere.
  vec3 view = normalize(uViewPos - vPos);
  float graze = clamp(1.0 - view.y, 0.0, 1.0);
  float gain = (0.72 + 0.56 * graze) * (0.85 + 0.3 * n2);
  vec3 grass = uPattern > 3.5 ? uGrassA : 0.5 * (uGrassA + uGrassB) + 0.5 * (uGrassA - uGrassB) * (1.0 - 2.0 * par) * gain;
  // Patches of slightly different tone (a few metres and tens of metres).
  grass *= (0.955 + 0.09 * n1) * (0.95 + 0.1 * n2);
  grass.r *= 0.965 + 0.07 * n3 + tint;
  grass *= 1.0 + bright;
  float gm = exp(-((abs(p.x) - 49.5) * (abs(p.x) - 49.5) / 16.0 + p.y * p.y / 26.0));
  float cc = exp(-dot(p, p) / 14.0) * 0.45;
  float wear = clamp((gm + cc) * uWear * (0.55 + 0.9 * n2), 0.0, 1.0);
  grass = mix(grass, vec3(0.43, 0.40, 0.27) * (0.8 + 0.3 * n1) * (1.0 + bright), wear * 0.5);
  // Markings: analytic, so always sharp; up close the paint edge follows the blades.
  // The edge is smoothed over the pixel's footprint across the line (the
  // gradient of the distance), not along it: seen low over the pitch a line
  // keeps its width and brightness instead of being blurred by the
  // foreshortening.
  float d = markings(p);
  float fw = length(vec2(dFdx(d), dFdy(d))) * 0.85 + 0.002;
  float hw = 0.06 + hgt * 0.03 * (1.0 - smoothstep(0.003, 0.012, fp));
  float lm = 1.0 - smoothstep(hw - fw, hw + fw, d);
  float ta = techArea(p);
  float fwa = max(fwidth(p.x), fwidth(p.y)) * 0.75 + 0.002;  // dashed: no gradient across the gaps
  lm = max(lm, (1.0 - smoothstep(0.05 - fwa, 0.05 + fwa, ta)) * uTechArea);
  // the paint reflects far more light than the turf (exposure is set for the grass)
  vec3 base = mix(grass, uLineColor * 1.08 * (0.97 + 0.03 * n1) * (1.0 + bright * 0.25), lm * 0.97);
  base *= mix(1.0, 0.8, uWet);
  vec3 n = vec3(0.0, 1.0, 0.0);
  vec3 c = lightDiffuse(base, n);
  c += uSunColor * (0.05 + 0.3 * uWet) * specTerm(n, vPos, 70.0 - 30.0 * uWet);
  // low across the pitch the blades reflect a little of the sky
  c += uSkyAmb * (0.1 * (1.0 - lm)) * pow(graze, 5.0);
  if (uShadowOn > 0.5) {
    vec4 sc = uShadowVP * vec4(vPos, 1.0);
    vec2 suv = sc.xy / sc.w * 0.5 + 0.5;
    if (suv.x > 0.0 && suv.x < 1.0 && suv.y > 0.0 && suv.y < 1.0) {
      vec4 s = TEX(texture1, suv);
      c *= 1.0 - clamp(dot(s, uShadowWeights), 0.0, 0.8);
    }
  }
  FRAG = vec4(applyFog(c, vPos), 1.0);
}
)";

// ---------------------------------------------------------------------------
// Player: a person's own mesh (figure::Geometry) held by up to four bones a
// vertex (vertexTangent: bone + weight; uv2: a distance in metres and the
// material slot), procedural kit patterns, the number on the back from a digit
// atlas and the picture of the head. vertexColor: r how open to the light a
// place is; g, b, a by the piece (see figure::Asset and tools/figure): the
// edges of the clothes, the armhole of the shirt or the palm of a hand, the
// collar or the ears. vertexFoldA, B: how the hold of its bones changes along
// the surface (figure::Geometry::fold; a mesh without them: not at all).
// ---------------------------------------------------------------------------
const char* kPlayerVs = R"(
ATTR vec3 vertexPosition;
ATTR vec2 vertexTexCoord;
ATTR vec2 vertexTexCoord2;
ATTR vec3 vertexNormal;
ATTR vec4 vertexColor;
ATTR vec4 vertexTangent;
ATTR vec4 vertexFoldA;
ATTR vec4 vertexFoldB;
uniform mat4 mvp;
uniform mat4 matModel;
uniform vec4 uBones[111];
uniform vec4 uSlotColors[16];
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec2 vUv;
VARY vec3 vColor;
VARY vec2 vAux;
VARY vec4 vMark;
VARY float vEdge;
void main() {
  vec4 bone = floor(vertexTangent);
  vec4 hold = (vertexTangent - bone) / 0.998;
  hold /= max(hold.x + hold.y + hold.z + hold.w, 0.001);
  int a = int(bone.x + 0.5) * 3;
  int b = int(bone.y + 0.5) * 3;
  int c = int(bone.z + 0.5) * 3;
  int d = int(bone.w + 0.5) * 3;
  vec4 r0 = uBones[a] * hold.x + uBones[b] * hold.y + uBones[c] * hold.z + uBones[d] * hold.w;
  vec4 r1 = uBones[a + 1] * hold.x + uBones[b + 1] * hold.y + uBones[c + 1] * hold.z + uBones[d + 1] * hold.w;
  vec4 r2 = uBones[a + 2] * hold.x + uBones[b + 2] * hold.y + uBones[c + 2] * hold.z + uBones[d + 2] * hold.w;
  // where each of its bones would have it, from where the first has it
  vec4 p = vec4(vertexPosition, 1.0);
  vec3 at = vec3(dot(uBones[a], p), dot(uBones[a + 1], p), dot(uBones[a + 2], p));
  vec3 toB = vec3(dot(uBones[b], p), dot(uBones[b + 1], p), dot(uBones[b + 2], p)) - at;
  vec3 toC = vec3(dot(uBones[c], p), dot(uBones[c + 1], p), dot(uBones[c + 2], p)) - at;
  vec3 toD = vec3(dot(uBones[d], p), dot(uBones[d + 1], p), dot(uBones[d + 2], p)) - at;
  vec3 lp = at + toB * hold.y + toC * hold.z + toD * hold.w;
  // The normal of the surface as it is bent: two directions along it
  // (figure::along) go with the bones, and lean where one bone's hold gives
  // way to another's.
  vec3 n = vertexNormal;
  float way = vertexFoldA.w < 0.0 ? -1.0 : 1.0;
  if (way * n.z < -0.5) way = -way;
  float k = -1.0 / (way + n.z);
  float m = n.x * n.y * k;
  vec3 u = vec3(1.0 + way * n.x * n.x * k, way * m, -way * n.x);
  vec3 v = vec3(m, way + n.y * n.y * k, -n.y);
  u = vec3(dot(r0.xyz, u), dot(r1.xyz, u), dot(r2.xyz, u)) + (toB * vertexFoldA.x + toC * vertexFoldA.y + toD * vertexFoldA.z) / 256.0;
  v = vec3(dot(r0.xyz, v), dot(r1.xyz, v), dot(r2.xyz, v)) + (toB * vertexFoldB.x + toC * vertexFoldB.y + toD * vertexFoldB.z) / 256.0;
  vec3 ln = cross(u, v);
  if (dot(ln, ln) < 0.0001) ln = vec3(dot(r0.xyz, n), dot(r1.xyz, n), dot(r2.xyz, n));
  int s = int(vertexTexCoord2.y + 0.5);
  if (s == 0 && vertexPosition.y < 0.98) lp.y = max(lp.y, 0.002);  // the loose edge of the shirt lies on the grass (figure::givesWay)
  if (s == 7 && uSlotColors[7].a < 0.5) lp = vec3(0.0, -60.0, 0.0);  // imported boots replace the built-in ones
  vPos = (matModel * vec4(lp, 1.0)).xyz;
  vNrm = normalize((matModel * vec4(ln, 0.0)).xyz);
  vUv = vertexTexCoord;
  vColor = uSlotColors[s].rgb;
  vAux = vertexTexCoord2;
  vMark = vertexColor;
  // how open to the light: never quite dark; and under an arm it was worked
  // out with the arms hanging, so it opens as the arm goes up
  int arm = vertexPosition.x > 0.0 ? 9 : 15;
  vec3 hangs = vec3(uBones[arm].y, uBones[arm + 1].y, uBones[arm + 2].y);
  vec3 stands = vec3(uBones[3].y, uBones[4].y, uBones[5].y);
  float up = 0.5 - 0.5 * dot(normalize(hangs), normalize(stands));
  float by = smoothstep(0.09, 0.15, abs(vertexPosition.x)) * smoothstep(0.80, 1.0, vertexPosition.y);
  // (the light along an edge does not follow: there it runs along the creases)
  vEdge = vMark.r * vMark.r;
  vMark.r = 0.15 + 0.85 * mix(vMark.r, 1.0, 0.8 * by * smoothstep(0.03, 0.40, up));
  gl_Position = mvp * vec4(lp, 1.0);
}
)";

const char* kPlayerFs = R"(
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec2 vUv;
VARY vec3 vColor;
VARY vec2 vAux;
VARY vec4 vMark;
VARY float vEdge;
uniform sampler2D texture0;
uniform sampler2D texture1;
uniform sampler2D texture2;
uniform float uPattern;
uniform vec3 uShirt2;
uniform vec3 uShirt3;
uniform vec3 uSleeve;
uniform vec4 uNumber;
uniform vec3 uNumberColor;
uniform float uKitTex;
uniform float uHeadTex;
uniform float uShadowPass;
uniform float uRim;
uniform vec4 uTint;
LIGHT_FNS
float kitMask(vec2 uv) {
  float u = uv.x;
  float v = uv.y;
  float fu = u > 0.5 ? u - 1.0 : u;
  if (uPattern < 0.5) return 0.0;
  // (a stripe down the middle: the same on both sides, and the front and the
  // back meet on the shoulders)
  if (uPattern < 1.5) return step(0.5, fract(u * 10.0 + 0.25));
  if (uPattern < 2.5) return step(abs(fract(u * 26.0 + 0.5) - 0.5), 0.07);
  if (uPattern < 3.5) return step(0.5, fract(v * 4.5 + 0.25));
  if (uPattern < 4.5) { float s = fu * 2.2 + v * 0.9; return (abs(fu) < 0.26 && abs(s - 0.45) < 0.15) ? 1.0 : 0.0; }
  if (uPattern < 5.5) return step(0.5, u);
  if (uPattern < 6.5) return 0.0;
  if (uPattern < 7.5) return abs(v - 0.62) < 0.09 ? 1.0 : 0.0;
  if (uPattern < 8.5) return (abs(fu) < 0.1 && fract(fu * 15.0 + 0.5) < 0.5) ? 1.0 : 0.0;
  return abs(step(0.5, u) - step(0.5, v));
}
// The picture of the head at a place of it: the whole head, and over it the
// window of the face (finer), one going over into the other. a: 1 skin .. 0 hair.
vec4 headAt(vec2 uv) {
  // (at the crown, where the map runs round in a point, and behind the head,
  // where it ends, the smaller versions of the picture would bring in the
  // skin of the face)
  float full = -8.0 * smoothstep(0.80, 0.90, uv.y) - 4.0 * smoothstep(0.08, 0.02, min(uv.x, 1.0 - uv.x));
  vec4 whole = TEX(texture2, vec2(0.5 + clamp(uv.x, 0.004, 0.996) * 0.5, clamp(1.0 - uv.y, 0.01, 0.99)), full);
  vec2 w = vec2((uv.x - 0.5) / 0.36 + 0.5, 1.0 - (uv.y - 0.12) / 0.66);
  vec4 face = TEX(texture2, vec2(clamp(w.x, 0.006, 0.994) * 0.5, w.y));
  return mix(whole, face, smoothstep(0.0, 0.06, min(min(w.x, 1.0 - w.x), min(w.y, 1.0 - w.y))));
}
float hash21(vec2 p) { return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }
float patchy(vec2 p) {
  vec2 i = floor(p);
  vec2 f = fract(p);
  f = f * f * (3.0 - 2.0 * f);
  return mix(mix(hash21(i), hash21(i + vec2(1.0, 0.0)), f.x), mix(hash21(i + vec2(0.0, 1.0)), hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}
void main() {
  if (uShadowPass > 0.5) { FRAG = vec4(1.0); return; }
  vec3 base = vColor;
  float slot = floor(vAux.y + 0.5);
  float open = vMark.r;
  float hem = (1.0 - vMark.g) * 0.30;  // (clothes: metres from the nearest hem)
  float skin = 0.0;   // how much of it is skin
  float hair = 0.0;
  float strand = 0.5;
  float near = smoothstep(9.0, 3.0, distance(uViewPos, vPos));  // (what is too fine to show from afar)
  if (slot < 0.5) {
    // the shirt: u round it from the middle of the chest to his left (0.5 the
    // middle of the back), v from the hem to the collar
    float u = vAux.x > 0.0 ? vUv.x : 0.5 - vUv.x;
    vec2 uv = vec2(fract(u), vUv.y);
    float fu = uv.x > 0.5 ? uv.x - 1.0 : uv.x;
    float sleeve = smoothstep(0.495, 0.508, vMark.b);
    if (uPattern > 9.5) {
      // a suit (10): the white shirt in a V between the lapels and the tie
      // down it; a training top (11): a zip down the front. No number.
      if (uPattern < 10.5) {
        float v = (uv.y - 0.52) / 0.48;
        float side = abs(fu) - 0.075 * v;
        if (v > 0.0 && side < 0.0) base = abs(fu) < 0.010 + 0.010 * (1.0 - v) ? uShirt2 : uShirt3;
        else if (v > 0.0 && side < 0.036 * smoothstep(0.0, 0.25, v)) base *= side < 0.0025 || side > 0.0325 ? 0.62 : 0.86;
        else if (v <= 0.0 && abs(fu) < 0.0022) base *= 0.55;
        else if (abs(fu - 0.010) < 0.0045 && (abs(uv.y - 0.46) < 0.007 || abs(uv.y - 0.34) < 0.007)) base *= 0.45;
      } else if (abs(fu) < 0.005) {
        base = uShirt3;
      }
      base = mix(base, uSleeve, sleeve);
    } else {
      base = mix(base, uShirt2, kitMask(uv));
      // kit texture: the image centre is the chest, its top row the collar
      // (u + 0.5 with a repeating texture keeps the back seam continuous)
      if (uKitTex > 0.5) { vec4 t = TEX(texture0, vec2(u + 0.5, 1.0 - uv.y)); base = mix(base, t.rgb, t.a); }
      if (uNumber.z > 0.5 && uv.y > 0.36 && uv.y < 0.80) {
        // (each digit looked up over the whole back: jumping from one to the
        // next in a single look-up shows as a line between them)
        float two = step(0.0, uNumber.x);
        float at = (uv.x - 0.5) / 0.137;
        float row = 1.0 - (uv.y - 0.36) / 0.44;
        float tens = TEX(texture1, vec2((uNumber.x + clamp(at + 1.0, 0.0, 1.0)) * 0.1, row)).a;
        float ones = TEX(texture1, vec2((uNumber.y + clamp(at + 0.5 - 0.5 * two, 0.0, 1.0)) * 0.1, row)).a;
        if (abs(at) < 0.5 + 0.5 * two) base = mix(base, uNumberColor, two > 0.5 && at < 0.0 ? tens : ones);
      }
      base = mix(base, uPattern > 5.5 && uPattern < 6.5 ? uShirt2 : uSleeve, sleeve);
      if (vMark.b > 0.55 && hem < 0.017) base = uShirt3;  // the cuffs
    }
    if (vMark.a > 0.5) base = uShirt3;  // the collar
    base *= 1.0 - 0.16 * smoothstep(0.012, 0.0, abs(vMark.b - 0.5));               // the seam of the sleeve
    base *= 1.0 - 0.12 * smoothstep(0.003, 0.0, abs(hem - 0.018)) * step(vMark.a, 0.5);  // the stitches of the hems
  } else if (slot < 3.5) {
    base *= 1.0 - 0.14 * smoothstep(0.003, 0.0, abs(hem - 0.018));
  } else if (slot < 4.5 || (slot > 9.5 && slot < 10.5) || (slot > 13.5 && slot < 14.5)) {
    // hands, arms, legs; the palms are lighter
    skin = 1.0;
    if (slot < 4.5) base = mix(base, base * vec3(1.10, 1.02, 0.98) + vec3(0.07, 0.035, 0.03), vMark.b * 0.55);
  } else if (slot < 5.5) {
    if (vUv.x > 1.5) {
      // inside the mouth, the teeth: behind the lips, in their shade
      base = vUv.y > 0.5 ? vec3(0.70, 0.65, 0.56) : vec3(0.30, 0.09, 0.08);
      open *= 0.6;
    } else {
      skin = 1.0;
      if (uHeadTex > 0.5) { vec4 t = headAt(vUv); base = t.rgb; skin = t.a; hair = 1.0 - t.a; }
      // the ears stand out of the map: they have no hair, and more blood
      float ear = smoothstep(0.25, 0.55, vMark.a);
      base = mix(base, vColor * vec3(1.02, 0.95, 0.935), ear), skin = mix(skin, 1.0, ear), hair *= 1.0 - ear;
    }
  } else if (slot < 6.5 || (slot > 8.5 && slot < 9.5)) {
    // hair and beard: the colour the head has there (of the hair itself where
    // skin shows between it), in locks and strands; at their ends the
    // strands stop one by one
    if (uHeadTex > 0.5) { vec4 t = headAt(vUv); base = mix(t.rgb, vColor, t.a); }
    hair = 1.0;
    float fray = hash21(floor(vUv * vec2(1600.0, 1100.0)));
    if (vMark.a > 0.25 && slot < 6.5) {
      // curls: ridges winding over the head, dark between them (the place on
      // it: how far from the whorl, which way)
      float way = vAux.x * 0.1428;
      vec2 q = (1.0 - vMark.g) * (vMark.a > 0.75 ? 44.0 : 27.0) * vec2(cos(way), sin(way));
      float a = 1.0 - abs(2.0 * patchy(q) - 1.0);
      float b = 1.0 - abs(2.0 * patchy(q * 1.7 + 19.0) - 1.0);
      strand = mix(0.62, max(a, 0.85 * b), near);
      if (vMark.b > 1.0 - near * fray || dot(normalize(vNrm), normalize(uViewPos - vPos)) < near * 0.42 * (1.0 - strand)) discard;
      base *= 0.42 + 0.80 * smoothstep(0.15, 1.0, strand);
      hair = 0.6;
    } else {
      float at = vAux.x * 9.0;
      float side = abs(fract(at) * 2.0 - 1.0);  // (0 in the middle of a strand)
      float lock = patchy(vec2(vAux.x * 1.7, 0.5));
      strand = hash21(vec2(floor(at), 3.0));
      if (vMark.b > 1.0 - near * (slot < 6.5 ? (0.20 + 0.50 * strand) * side + 0.28 * hash21(vec2(floor(at), 7.0)) : fray)) discard;
      base *= (0.90 + 0.18 * lock) * (1.0 + near * (0.20 * strand - 0.10) * (1.0 - 0.6 * side));
    }
  } else if (slot < 7.5) {
    if (vMark.g > 0.5) base = mix(base, vec3(0.55), 0.35);     // the studs
    else if (abs(vUv.x - 0.5) < 0.17) base *= 0.42;             // the sole
    else if (abs(vUv.x - 0.5) < 0.215) base = mix(base, vec3(0.92), 0.55);  // its edge
    else {
      // the laces on the instep
      float x = vUv.x > 0.5 ? vUv.x - 1.0 : vUv.x;
      if (abs(x) < 0.075 && vUv.y > 0.36 && vUv.y < 0.66 && fract(vUv.y * 21.0) < 0.5) base = mix(base, vec3(0.92), 0.6);
    }
  } else if (slot > 14.5) {
    // the eye: from the middle of the pupil, in radii of the eyeball
    float r = length(vUv);
    vec3 white = mix(vec3(0.74, 0.71, 0.68), vec3(0.62, 0.42, 0.38), smoothstep(0.62, 1.25, abs(vUv.x)));
    vec3 iris = mix(vec3(dot(vColor, vec3(0.33))), vColor, 0.72) * (0.42 + 0.52 * smoothstep(0.17, 0.40, r)) * (0.90 + 0.10 * sin(atan(vUv.y, vUv.x + 0.0001) * 26.0));
    iris *= 1.0 - 0.60 * smoothstep(0.33, 0.42, r);
    base = mix(iris, white, smoothstep(0.405, 0.45, r));
    base = mix(vec3(0.012), base, smoothstep(0.165, 0.195, r));
    base *= 1.0 - 0.62 * smoothstep(-0.05, 0.50, vUv.y);  // (the shade of the upper lid and its lashes)
  }
  vec3 n = normalize(vNrm);
  if (!gl_FrontFacing) {
    // the inside: of the shirt under its lower edge, of a sleeve, of the hair
    n = -n;
    base = (slot < 0.5 ? vColor : base) * 0.55;
    open = 0.10 + 0.40 * open;
  }
  vec3 v = normalize(uViewPos - vPos);
  // (what is seen faces the one who sees it: deep in a fold of the cloth the
  // normals between two corners can point away)
  float facing = dot(n, v);
  if (facing < 0.0) n -= 2.0 * facing * v;
  float ndl = dot(n, -uSunDir);
  float lam = max(ndl, 0.0);
  vec3 amb = mix(uGroundAmb, uSkyAmb, n.y * 0.5 + 0.5) * open;
  float sun = mix(1.0, open, 0.5);
  vec3 c;
  if (skin > 0.0 || hair > 0.0) {
    // skin: the sun reaches a little past the terminator, reddened there by
    // the skin it goes through; a soft sheen. Hair: a broad highlight of its
    // own colour
    float wrap = clamp((ndl + 0.3) / 1.3, 0.0, 1.0);
    vec3 lit = vec3(lam) + (wrap - lam) * vec3(1.0, 0.5, 0.35) * skin;
    c = base * (amb + uSunColor * lit * sun);
    c += uSunColor * specTerm(n, vPos, 18.0) * 0.07 * lam * open * skin;
    if (hair > 0.0) {
      // the shine of hair runs across the strands, which hang down the head
      // (and from the crown every way: none there)
      vec3 along = vec3(0.0, -1.0, 0.0) + n * (n.y + 0.02);
      float hang = length(along);
      float th = dot(along / max(hang, 0.001), normalize(v - uSunDir)) + (strand - 0.5) * 0.22 * near;
      c += uSunColor * mix(base, vec3(1.0), 0.22) * pow(max(1.0 - th * th, 0.0), 26.0) * 0.30 * smoothstep(0.10, 0.55, hang) * smoothstep(-0.1, 0.5, ndl) * open * hair;
    }
  } else {
    c = base * (amb + uSunColor * lam * sun);
    if (slot > 11.5 && slot < 12.5 && vMark.g > 0.5) {
      // the referee's card: a bright thin plastic, as clear on the side away
      // from the light, which comes through it
      c = base * (uSkyAmb + uSunColor * max(lam, 0.45 + 0.45 * abs(ndl)));
    } else if (slot > 14.5) {
      c += uSunColor * specTerm(n, vPos, 90.0) * 0.9 + (uSkyAmb + uSunColor * 0.3) * pow(max(dot(reflect(-v, n), normalize(vec3(0.25, 0.9, 0.2))), 0.0), 40.0) * 0.55;
    } else if (slot > 6.5 && slot < 7.5) {
      c += uSunColor * 0.32 * specTerm(n, vPos, 30.0);
    } else if (slot < 3.5 || (slot > 7.5 && slot < 8.5) || (slot > 11.5 && slot < 12.5)) {
      // cloth (kit, a keeper's gloves, the flag): a sheen where it turns
      // away in the sun, a weak broad highlight of the synthetic fibres
      float sheen = pow(1.0 - max(dot(n, v), 0.0), 3.0) * lam * vEdge;
      c += uSunColor * (mix(base, vec3(1.0), 0.4) * sheen * 0.3 + vec3(specTerm(n, vPos, 10.0) * 0.04 * lam)) * sun;
    }
  }
  float rim = pow(1.0 - max(dot(n, v), 0.0), 3.0) * uRim;
  c += uSunColor * rim * 0.30 * open * vEdge;
  // (what is brighter than the picture can show keeps its colour, and goes up
  // to white slowly)
  float most = max(c.r, max(c.g, c.b));
  if (most > 0.75) c = mix(c * ((0.75 + 0.25 * (1.0 - exp(-4.0 * (most - 0.75)))) / most), vec3(1.0), 0.6 * smoothstep(1.4, 3.0, most));
  c = mix(c, uTint.rgb, uTint.a);
  FRAG = vec4(applyFog(c, vPos), 1.0);
}
)";

// ---------------------------------------------------------------------------
// Crowd: spectator meshes (three levels of detail) drawn with instancing.
// Per instance:
//   instA = position.xyz + yaw, instB = shirt rgb + phase,
//   instC = skin, side (0 home, 1 away, 2 neutral), scale, standing,
//   instD = build (width), hair style (0 short, 1 medium, 2 long, 3 shaved,
//           4 cap), hair tone, clothes (+1 long sleeves, +2 scarf,
//           +4 jacket, +8 claps rather than pumps the fists).
// Vertex: uv.x = part (0 hips, 1 torso and neck, 2 head, 3/4 upper arm
// left/right, 5/6 forearm and hand, 7/8 thigh, 9/10 shin and foot, 11 hair,
// 12 scarf), uv.y = hair style of a hair piece (9: any but shaved),
// color.r = material (0 shirt or jacket, 1 skin, 2 trousers, 3 shoes,
// 4 hair, 5/10 scarf colours, 6 eyes, 7 cap, 8 sleeve or skin, 9 lips,
// 11 brows, 12 the shirt under an open jacket, and the collar).
// Bind pose: standing, feet at y = 0, facing +Z. Seated, the hips go down
// and back onto the seat (y 0.52), the thighs swing forward to horizontal
// and the shins hang from the knees.
// ---------------------------------------------------------------------------
const char* kCrowdVs = R"(
ATTR vec3 vertexPosition;
ATTR vec2 vertexTexCoord;
ATTR vec3 vertexNormal;
ATTR vec4 vertexColor;
ATTR vec4 instA;
ATTR vec4 instB;
ATTR vec4 instC;
ATTR vec4 instD;
uniform mat4 uVP;
uniform float uTime;
uniform vec3 uExcite;
uniform vec3 uCheer;
uniform vec3 uDejected;
uniform vec3 uBall;
uniform vec3 uColA[3];
uniform vec3 uColB[3];
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec3 vCol;
float pickSide(vec3 v, float side) { return side < 0.5 ? v.x : (side < 1.5 ? v.y : v.z); }
vec3 sideColor(vec3 c0, vec3 c1, vec3 c2, float side) { return side < 0.5 ? c0 : (side < 1.5 ? c1 : c2); }
// what hangs below a pivot swings forward (+z) by a
vec3 swingFwd(vec3 d, float a) {
  float c = cos(a);
  float s = sin(a);
  return vec3(d.x, d.y * c + d.z * s, -d.y * s + d.z * c);
}
// in the xy plane (an arm raised sideways)
vec3 swingSide(vec3 d, float a) {
  float c = cos(a);
  float s = sin(a);
  return vec3(d.x * c - d.y * s, d.x * s + d.y * c, d.z);
}
// about the vertical (+z turns towards +x)
vec3 turnY(vec3 d, float a) {
  float c = cos(a);
  float s = sin(a);
  return vec3(d.x * c + d.z * s, d.y, -d.x * s + d.z * c);
}
void main() {
  float part = floor(vertexTexCoord.x + 0.5);
  float style = floor(vertexTexCoord.y + 0.5);
  float mat = floor(vertexColor.r * 255.0 + 0.5);
  float side = instC.y;
  float ex = pickSide(uExcite, side);
  float ch = pickSide(uCheer, side);
  float dj = pickSide(uDejected, side);
  float ph = instB.w * 6.2831;
  float rate = 0.8 + fract(instB.w * 7.31) * 0.6;
  float hair = instD.y;
  float bits = instD.w;
  float sleeves = mod(bits, 2.0);
  float scarf = mod(floor(bits / 2.0), 2.0);
  float jacket = mod(floor(bits / 4.0), 2.0);
  float clapper = mod(floor(bits / 8.0), 2.0);
  // pieces this spectator has not got (other hair styles, no scarf) go out of sight
  bool hide = (part > 10.5 && part < 11.5 && (style > 8.5 ? (hair > 2.5 && hair < 3.5) : abs(style - hair) > 0.5)) ||
              (part > 11.5 && scarf < 0.5);
  // excitement gets each fan to their feet at a moment of their own
  float rise = 0.25 + 0.55 * fract(instB.w * 2.71);
  float stand = clamp(max(instC.w, max(ch * 1.2, smoothstep(rise, rise + 0.2, ex))), 0.0, 1.0);
  float seat = 1.0 - stand;
  vec3 p = vertexPosition;
  vec3 n = vertexNormal;
  float build = (part > 1.5 && part < 2.5) || (part > 10.5 && part < 11.5) ? 1.0 : instD.x;
  p.x *= build;
  // the body above the hips sits down on the seat
  vec3 hip = vec3(0.0, 0.88, 0.0);
  vec3 lift = vec3(0.0, -0.36 * seat, -0.07 * seat);
  float thigh = 1.5 * seat;
  if (part > 6.5 && part < 8.5) {
    p = hip + lift + swingFwd(p - hip, thigh);
    n = swingFwd(n, thigh);
  } else if (part > 8.5 && part < 10.5) {
    vec3 knee = vec3(p.x, 0.48, 0.02);
    p = hip + lift + swingFwd(knee - hip, thigh) + (p - knee);
  } else {
    // arms: both up in a goal celebration; when excited, clapping in front
    // of the chest or pumping the fists; dejected, some hold their heads;
    // seated, the forearms rest on the thighs
    if (part > 2.5 && part < 6.5) {
      float sgn = (part < 3.5 || (part > 4.5 && part < 5.5)) ? -1.0 : 1.0;
      vec3 sh = vec3(0.2 * sgn * build, 1.385, 0.0);
      vec3 el = vec3(0.215 * sgn * build, 1.09, 0.0);
      float pumpT = 0.5 + 0.5 * sin(uTime * 6.0 * rate + ph + sgn * 1.3);
      float up = clamp(ch * 1.25, 0.0, 1.0);
      float act = clamp(ex * 1.6 - ch * 2.0, 0.0, 1.0) * (1.0 - up);
      float clap = act * clapper;
      float pump = act * (1.0 - clapper);
      float head = clamp(dj * 1.5, 0.0, 1.0) * step(0.55, fract(instB.w * 4.7)) * (1.0 - up);
      float beat = 0.5 + 0.5 * sin(uTime * 15.0 * rate + ph);
      float raise = mix(mix(0.07 + 0.2 * pump, 0.75, head), 2.75, up);
      float fwd = mix(mix(mix(0.28 * seat + 0.2 * dj, 0.62, clap), 1.35 + 0.75 * pumpT, pump), 1.2, head);
      float bend = mix(mix(mix(mix(0.15, 1.05, seat), 1.35, clap), 1.1 + 0.6 * (1.0 - pumpT), pump), 2.5, head);
      bend = mix(bend, 0.35, up);
      float inward = clap * (0.34 + 0.16 * beat) + head * 0.25;
      vec3 d = p - sh;
      vec3 dn = n;
      if (part > 4.5) {
        d = (el - sh) + swingFwd(p - el, bend);
        dn = swingFwd(n, bend);
      }
      d = turnY(swingSide(swingFwd(d, fwd), raise * sgn), -inward * sgn);
      dn = turnY(swingSide(swingFwd(dn, fwd), raise * sgn), -inward * sgn);
      p = sh + d;
      n = dn;
    }
    // the head (hair, face) turns to the ball and looks down at it; dejected, it drops
    if ((part > 1.5 && part < 2.5) || (part > 10.5 && part < 11.5)) {
      vec3 neck = vec3(0.0, 1.47, 0.0);
      float cy = cos(instA.w);
      float sy = sin(instA.w);
      vec2 toBall = uBall.xz - instA.xz;
      float bx = toBall.x * cy - toBall.y * sy;
      float bz = toBall.x * sy + toBall.y * cy;
      float look = atan(bx, max(bz, 0.5)) * (0.7 + 0.3 * fract(instB.w * 5.3)) + (fract(instB.w * 11.7) - 0.5) * 0.35;
      look = clamp(look, -1.1, 1.1);
      float down = clamp(atan(instA.y + 1.5 - uBall.y, max(length(toBall), 1.0)) * 0.55, 0.0, 0.45) + dj * 0.4;
      p = neck + turnY(swingFwd(p - neck, -down), look);
      n = turnY(swingFwd(n, -down), look);
    }
    // leaning forward when dejected
    float lean = dj * 0.3 + seat * 0.04;
    p = hip + lift + swingFwd(p - hip, -lean);
    n = swingFwd(n, -lean);
  }
  float hop = max(0.0, sin(uTime * (5.0 + 2.5 * rate) + ph));
  p.y += (0.015 + 0.08 * ex + 0.24 * ch) * hop * stand;
  p *= instC.z;
  float cy = cos(instA.w);
  float sy = sin(instA.w);
  vec3 wp = vec3(p.x * cy + p.z * sy, p.y, -p.x * sy + p.z * cy) + instA.xyz;
  vNrm = vec3(n.x * cy + n.z * sy, n.y, -n.x * sy + n.z * cy);
  // colours
  vec3 skin = mix(vec3(0.95, 0.78, 0.64), vec3(0.32, 0.2, 0.13), instC.x);
  float t1 = fract(instB.w * 13.37);
  vec3 trousers = t1 < 0.4 ? vec3(0.16, 0.21, 0.34) : (t1 < 0.64 ? vec3(0.09, 0.09, 0.1) : (t1 < 0.8 ? vec3(0.27, 0.28, 0.3) :
                  (t1 < 0.92 ? vec3(0.42, 0.37, 0.27) : vec3(0.3, 0.38, 0.52))));
  float t2 = instD.z;
  vec3 hairC = t2 < 0.35 ? vec3(0.05, 0.04, 0.035) : (t2 < 0.6 ? vec3(0.15, 0.09, 0.05) : (t2 < 0.75 ? vec3(0.3, 0.19, 0.1) :
               (t2 < 0.87 ? vec3(0.62, 0.5, 0.3) : (t2 < 0.9 ? vec3(0.45, 0.17, 0.07) : vec3(0.56, 0.55, 0.53)))));
  float t3 = fract(instB.w * 3.1);
  vec3 jacketC = t3 < 0.3 ? vec3(0.08, 0.1, 0.18) : (t3 < 0.55 ? vec3(0.07, 0.07, 0.08) : (t3 < 0.75 ? vec3(0.3, 0.31, 0.33) :
                 (t3 < 0.88 ? vec3(0.22, 0.25, 0.16) : sideColor(uColA[0], uColA[1], uColA[2], side))));
  vec3 shirt = instB.rgb;
  // an open jacket shows the shirt down the front (material 12)
  vec3 top = jacket > 0.5 ? jacketC : shirt;
  vec3 col = top;
  if (mat > 0.5 && mat < 1.5) col = skin;
  else if (mat > 1.5 && mat < 2.5) col = trousers;
  else if (mat > 2.5 && mat < 3.5) col = fract(instB.w * 17.3) < 0.7 ? vec3(0.09, 0.09, 0.1) : vec3(0.82, 0.82, 0.8);
  else if (mat > 3.5 && mat < 4.5) col = hair > 3.5 && style > 8.5 ? mix(sideColor(uColA[0], uColA[1], uColA[2], side), vec3(0.1), step(0.6, fract(instB.w * 9.1))) : hairC;
  else if (mat > 4.5 && mat < 5.5) col = sideColor(uColA[0], uColA[1], uColA[2], side);
  else if (mat > 5.5 && mat < 6.5) col = mix(vec3(0.06, 0.045, 0.04), skin, 0.15);
  else if (mat > 6.5 && mat < 7.5) col = mix(sideColor(uColA[0], uColA[1], uColA[2], side), vec3(0.1), step(0.6, fract(instB.w * 9.1)));
  else if (mat > 7.5 && mat < 8.5) col = sleeves > 0.5 || jacket > 0.5 ? top : skin;
  else if (mat > 8.5 && mat < 9.5) col = skin * vec3(0.78, 0.58, 0.55);
  else if (mat > 9.5 && mat < 10.5) col = sideColor(uColB[0], uColB[1], uColB[2], side);
  else if (mat > 10.5 && mat < 11.5) col = mix(hairC, skin, 0.3) * 0.85;
  else if (mat > 11.5) col = shirt;
  vCol = col;
  vPos = wp;
  gl_Position = hide ? vec4(2.0, 2.0, 2.0, 1.0) : uVP * vec4(wp, 1.0);
}
)";

const char* kCrowdFs = R"(
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec3 vCol;
LIGHT_FNS
void main() {
  vec3 n = normalize(vNrm);
  vec3 c = lightDiffuse(vCol, n);
  FRAG = vec4(applyFog(c, vPos), 1.0);
}
)";

// ---------------------------------------------------------------------------
// Sky dome (drawn around the camera without depth writes).
// ---------------------------------------------------------------------------
const char* kSkyVs = R"(
ATTR vec3 vertexPosition;
uniform mat4 mvp;
VARY vec3 vDir;
void main() {
  vDir = vertexPosition;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

const char* kSkyFs = R"(
VARY vec3 vDir;
uniform sampler2D texture0;
uniform vec3 uZenith;
uniform vec3 uHorizon;
uniform vec3 uGround;
uniform vec3 uSkySunDir;
uniform vec3 uSkySunColor;
uniform float uStars;
uniform float uClouds;
uniform float uTime;
uniform vec3 uCloudColor;
uniform float uSunSize;
void main() {
  vec3 d = normalize(vDir);
  float h = d.y;
  vec3 col = h > 0.0 ? mix(uHorizon, uZenith, pow(clamp(h, 0.0, 1.0), 0.5)) : mix(uHorizon, uGround, clamp(-h * 5.0, 0.0, 1.0));
  float sd = max(dot(d, -uSkySunDir), 0.0);
  col += uSkySunColor * (smoothstep(1.0 - 0.0006 * uSunSize, 1.0, sd) * 2.0 + pow(sd, 10.0) * 0.22);
  if (uClouds > 0.0 && h > 0.0) {
    vec2 cuv = d.xz / (h + 0.12) * 0.16 + vec2(uTime * 0.004, uTime * 0.0013);
    float n = TEX(texture0, cuv).r * 0.62 + TEX(texture0, cuv * 2.9).r * 0.38;
    float c = smoothstep(0.42, 0.78, n) * uClouds * smoothstep(0.0, 0.18, h);
    col = mix(col, uCloudColor, c);
  }
  if (uStars > 0.0 && h > 0.04) {
    vec3 g = floor(d * 380.0);
    float r = fract(sin(dot(g, vec3(12.9898, 78.233, 37.719))) * 43758.5453);
    col += vec3(step(0.9968, r) * uStars * smoothstep(0.04, 0.3, h) * (0.6 + 0.4 * sin(uTime * 2.0 + r * 50.0)));
  }
  FRAG = vec4(col, 1.0);
}
)";

// ---------------------------------------------------------------------------
// Metal: the trophies (official Etapa 3, items 3.2 and 5.2). Polished and
// satin metal reflecting a procedural photo studio (a bright sky gradient,
// softboxes and strip lights, a dark floor), Schlick's Fresnel and the key
// light's highlight; painted parts (the ribbons, the bands, the stone of
// the base) are dielectric. uv2.x = metalness (0..1), uv2.y = roughness.
// uEnvTint tints the studio (the stadium's light at night, warmer by day).
// ---------------------------------------------------------------------------
const char* kMetalVs = R"(
ATTR vec3 vertexPosition;
ATTR vec2 vertexTexCoord2;
ATTR vec3 vertexNormal;
ATTR vec4 vertexColor;
uniform mat4 mvp;
uniform mat4 matModel;
uniform mat4 matNormal;
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec4 vCol;
VARY vec2 vMat;
void main() {
  vec4 wp = matModel * vec4(vertexPosition, 1.0);
  vPos = wp.xyz;
  vNrm = normalize((matNormal * vec4(vertexNormal, 0.0)).xyz);
  vCol = vertexColor;
  vMat = vertexTexCoord2;
  gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";

const char* kMetalFs = R"(
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec4 vCol;
VARY vec2 vMat;
uniform vec4 colDiffuse;
uniform vec3 uEnvTint;
uniform float uEnvSpin;
LIGHT_FNS
float softbox(vec3 d, vec3 at, float size, float rough) {
  float w = size + rough * 0.45;
  return smoothstep(1.0 - w, 1.0 - w * 0.35, dot(d, normalize(at)));
}
vec3 studio(vec3 d, float rough) {
  float y = d.y;
  float a = atan(d.x, d.z) + uEnvSpin;
  // a white sweep: a bright sky gradient and a grey floor
  vec3 sky = mix(vec3(0.52, 0.55, 0.60), vec3(1.0, 1.0, 1.02), smoothstep(-0.05, 0.85, y));
  vec3 grd = mix(vec3(0.15, 0.15, 0.16), vec3(0.42, 0.42, 0.44), smoothstep(-0.9, -0.02, y));
  vec3 c = mix(grd, sky, smoothstep(-0.03 - rough * 0.2, 0.03 + rough * 0.2, y));
  // black flags beside the set: the dark bands that draw the shape
  float flags = pow(0.5 + 0.5 * cos(a * 2.0 + 1.2), mix(10.0, 3.0, rough));
  c *= 1.0 - 0.86 * flags * smoothstep(-0.4, 0.1, y);
  // the horizon's bright line
  c += vec3(0.30, 0.29, 0.27) * exp(-abs(y) * mix(36.0, 5.0, rough));
  // the key softbox (front left, high), the fill (right) and the rim (back)
  c += vec3(2.4, 2.3, 2.1) * softbox(d, vec3(-0.65, 0.55, 0.55), 0.035, rough);
  c += vec3(1.0, 1.05, 1.15) * softbox(d, vec3(0.85, 0.2, 0.4), 0.05, rough);
  c += vec3(1.5, 1.5, 1.5) * softbox(d, vec3(0.1, 0.35, -1.0), 0.04, rough);
  // vertical strip lights around: the stripes that make polished metal read as metal
  float strips = pow(0.5 + 0.5 * cos(a * 3.0), mix(70.0, 5.0, rough));
  c += vec3(0.85) * strips * smoothstep(-0.15, 0.25, y) * (1.0 - smoothstep(0.75, 0.98, y));
  return c * uEnvTint;
}
void main() {
  vec3 n = normalize(vNrm);
  vec3 v = normalize(uViewPos - vPos);
  if (dot(n, v) < 0.0) n = -n;
  vec3 base = (vCol * colDiffuse).rgb;
  float metal = clamp(vMat.x, 0.0, 1.0);
  float rough = clamp(vMat.y, 0.02, 1.0);
  vec3 r = reflect(-v, n);
  float nv = max(dot(n, v), 0.0);
  vec3 f0 = mix(vec3(0.04), base, metal);
  vec3 fres = f0 + (vec3(1.0) - f0) * pow(1.0 - nv, 5.0) * (1.0 - rough * 0.75);
  vec3 env = studio(r, rough);
  // a dielectric's reflection is dimmer where it is rough
  vec3 spec = env * fres * mix(1.0, 0.35, (1.0 - metal) * rough);
  vec3 h = normalize(v - uSunDir);
  spec += uSunColor * pow(max(dot(n, h), 0.0), mix(500.0, 24.0, rough)) * fres * 2.2;
  vec3 diffuse = lightDiffuse(base, n) * (1.0 - metal) * (1.0 - fres * 0.5);
  vec3 c = diffuse + spec;
  // a soft shoulder: the highlights bloom to white without clipping the colour
  c = vec3(1.0) - exp(-c * 1.6);
  FRAG = vec4(applyFog(c, vPos), colDiffuse.a * vCol.a);
}
)";

// ---------------------------------------------------------------------------
// Stage: the floors of the stage of a title ceremony, over the grass. Their
// picture's alpha is the light that reaches them (0.5 = the open air's; less
// in the corners, more under the stage's own lamps). The shadows come from
// the ground shadow texture: what stands between a light and a point of the
// floor has its shadow where the ray through that point meets the grass.
// ---------------------------------------------------------------------------
const char* kStageFs = R"(
VARY vec3 vPos;
VARY vec3 vNrm;
VARY vec2 vUv;
VARY vec4 vCol;
VARY float vEmit;
uniform sampler2D texture0;
uniform sampler2D texture1;
uniform vec4 colDiffuse;
uniform mat4 uShadowVP;
uniform vec4 uShadowWeights;
uniform float uShadowOn;
uniform float uLamps;
uniform vec4 uLight0;
uniform vec4 uLight1;
uniform vec4 uLight2;
uniform vec4 uLight3;
LIGHT_FNS
float shadeOf(vec4 light, vec4 channel) {
  vec3 d = vPos * light.w - light.xyz;  // the way the light comes here
  vec3 g = vPos + d * (vPos.y / max(-d.y, 0.0001));
  vec4 sc = uShadowVP * vec4(g, 1.0);
  vec2 uv = sc.xy / sc.w * 0.5 + 0.5;
  if (uv.x <= 0.0 || uv.x >= 1.0 || uv.y <= 0.0 || uv.y >= 1.0) return 0.0;
  return dot(TEX(texture1, uv), channel);
}
void main() {
  vec4 t = TEX(texture0, vUv);
  vec3 base = t.rgb * colDiffuse.rgb * vCol.rgb;
  float got = t.a * 2.0;
  vec3 n = normalize(vNrm);
  vec3 c = lightDiffuse(base, n) * min(got, 1.0);
  // polished: the lights in it, and the sky seen low across it
  c += uSunColor * 0.16 * specTerm(n, vPos, 60.0);
  float nv = clamp(dot(n, normalize(uViewPos - vPos)), 0.0, 1.0);
  c += uSkyAmb * 0.22 * pow(1.0 - nv, 4.0);
  if (uShadowOn > 0.5) {
    float s = uShadowWeights.x * shadeOf(uLight0, vec4(1.0, 0.0, 0.0, 0.0));
    if (uShadowWeights.y > 0.0) s += uShadowWeights.y * shadeOf(uLight1, vec4(0.0, 1.0, 0.0, 0.0));
    if (uShadowWeights.z > 0.0) s += uShadowWeights.z * shadeOf(uLight2, vec4(0.0, 0.0, 1.0, 0.0));
    if (uShadowWeights.w > 0.0) s += uShadowWeights.w * shadeOf(uLight3, vec4(0.0, 0.0, 0.0, 1.0));
    c *= 1.0 - clamp(s, 0.0, 0.8);
  }
  c += base * max(got - 1.0, 0.0) * uLamps * vec3(1.0, 0.97, 0.92);
  // a pale floor under strong lights keeps its joints, its lines and the
  // colours of the paper on it: the brightest parts come close to white
  // without ever reaching it
  float m = max(c.r, max(c.g, c.b));
  if (m > 0.66) c *= (0.66 + 0.27 * (1.0 - exp((0.66 - m) / 0.34))) / m;
  FRAG = vec4(applyFog(c, vPos), 1.0);
}
)";

// Flat color (ground shadow pass, blob shadows, helpers).
const char* kFlatVs = R"(
ATTR vec3 vertexPosition;
uniform mat4 mvp;
void main() { gl_Position = mvp * vec4(vertexPosition, 1.0); }
)";
const char* kFlatFs = R"(
uniform vec4 colDiffuse;
void main() { FRAG = colDiffuse; }
)";

std::string withLight(const char* src) {
  std::string s = src;
  auto at = s.find("LIGHT_FNS");
  if (at != std::string::npos) s.replace(at, 9, kLightFns);
  return s;
}

void lightLocs(const Shader& s, LightLocs& l) {
  l.sunDir = gfx::uniform(s, "uSunDir");
  l.sunColor = gfx::uniform(s, "uSunColor");
  l.skyAmb = gfx::uniform(s, "uSkyAmb");
  l.groundAmb = gfx::uniform(s, "uGroundAmb");
  l.viewPos = gfx::uniform(s, "uViewPos");
  l.fogColor = gfx::uniform(s, "uFogColor");
  l.fogDensity = gfx::uniform(s, "uFogDensity");
}

void applyLight(const Shader& s, const LightLocs& l, const Environment& e) {
  if (s.id == 0) return;
  gfx::setVec3(s, l.sunDir, e.sunDir);
  gfx::setVec3(s, l.sunColor, e.sunColor);
  gfx::setVec3(s, l.skyAmb, e.skyAmbient);
  gfx::setVec3(s, l.groundAmb, e.groundAmbient);
  gfx::setVec3(s, l.viewPos, e.viewPos);
  gfx::setVec3(s, l.fogColor, e.fogColor);
  gfx::setFloat(s, l.fogDensity, e.fogDensity);
}

}  // namespace

bool ShaderLib::init(std::string* warning) {
  shutdown();
  std::string err;
  bool ok = true;
  auto load = [&](const char* name, const char* vs, const char* fs, Shader& out) {
    if (!gfx::loadShader(name, withLight(vs), withLight(fs), out, &err)) {
      ok = false;
      out = LoadShader(nullptr, nullptr);  // raylib default shader (unlit)
      degraded_ = true;
    }
  };
  load("lit", kLitVs, kLitFs, lit);
  load("pitch", kPitchVs, kPitchFs, pitch);
  load("player", kPlayerVs, kPlayerFs, player);
  load("crowd", kCrowdVs, kCrowdFs, crowd);
  load("sky", kSkyVs, kSkyFs, sky);
  load("flat", kFlatVs, kFlatFs, flat);
  load("metal", kMetalVs, kMetalFs, metal);
  load("stage", kLitVs, kStageFs, stage);

  lightLocs(lit, litU.l);
  litU.alphaCut = gfx::uniform(lit, "uAlphaCut");
  litU.spec = gfx::uniform(lit, "uSpec");
  litU.uvOffset = gfx::uniform(lit, "uUvOffset");
  litU.twoSided = gfx::uniform(lit, "uTwoSided");
  litU.emitBoost = gfx::uniform(lit, "uEmitBoost");
  litU.cords = gfx::uniform(lit, "uCords");

  lightLocs(pitch, pitchU.l);
  pitchU.grassA = gfx::uniform(pitch, "uGrassA");
  pitchU.grassB = gfx::uniform(pitch, "uGrassB");
  pitchU.pattern = gfx::uniform(pitch, "uPattern");
  pitchU.shadowVP = gfx::uniform(pitch, "uShadowVP");
  pitchU.shadowWeights = gfx::uniform(pitch, "uShadowWeights");
  pitchU.shadowOn = gfx::uniform(pitch, "uShadowOn");
  pitchU.wet = gfx::uniform(pitch, "uWet");
  pitchU.lineColor = gfx::uniform(pitch, "uLineColor");
  pitchU.wear = gfx::uniform(pitch, "uWear");
  pitchU.detailOn = gfx::uniform(pitch, "uDetailOn");
  pitchU.macroOn = gfx::uniform(pitch, "uMacroOn");
  pitchU.techArea = gfx::uniform(pitch, "uTechArea");
  // second and third samplers of the pitch (ground shadows, turf detail) are bound through the material maps
  if (pitch.id && pitch.id != rlGetShaderIdDefault() && pitch.locs) {
    pitch.locs[SHADER_LOC_MAP_SPECULAR] = gfx::uniform(pitch, "texture1");
    pitch.locs[SHADER_LOC_MAP_NORMAL] = gfx::uniform(pitch, "texture2");
  }

  lightLocs(player, playerU.l);
  playerU.bones = gfx::uniform(player, "uBones");
  playerU.slotColors = gfx::uniform(player, "uSlotColors");
  playerU.pattern = gfx::uniform(player, "uPattern");
  playerU.shirt2 = gfx::uniform(player, "uShirt2");
  playerU.shirt3 = gfx::uniform(player, "uShirt3");
  playerU.sleeve = gfx::uniform(player, "uSleeve");
  playerU.number = gfx::uniform(player, "uNumber");
  playerU.numberColor = gfx::uniform(player, "uNumberColor");
  playerU.kitTex = gfx::uniform(player, "uKitTex");
  playerU.headTex = gfx::uniform(player, "uHeadTex");
  playerU.shadowPass = gfx::uniform(player, "uShadowPass");
  playerU.rim = gfx::uniform(player, "uRim");
  playerU.tint = gfx::uniform(player, "uTint");
  playerU.foldA = rlGetLocationAttrib(player.id, "vertexFoldA");
  playerU.foldB = rlGetLocationAttrib(player.id, "vertexFoldB");
  if (player.id && player.id != rlGetShaderIdDefault() && player.locs) {
    player.locs[SHADER_LOC_MAP_SPECULAR] = gfx::uniform(player, "texture1");
    player.locs[SHADER_LOC_MAP_NORMAL] = gfx::uniform(player, "texture2");
  }

  lightLocs(crowd, crowdU.l);
  crowdU.mvp = gfx::uniform(crowd, "uVP");
  crowdU.time = gfx::uniform(crowd, "uTime");
  crowdU.excite = gfx::uniform(crowd, "uExcite");
  crowdU.cheer = gfx::uniform(crowd, "uCheer");
  crowdU.dejected = gfx::uniform(crowd, "uDejected");
  crowdU.ball = gfx::uniform(crowd, "uBall");
  crowdU.colA = gfx::uniform(crowd, "uColA");
  crowdU.colB = gfx::uniform(crowd, "uColB");
  if (crowd.id && crowd.id != rlGetShaderIdDefault()) {
    crowdU.instA = rlGetLocationAttrib(crowd.id, "instA");
    crowdU.instB = rlGetLocationAttrib(crowd.id, "instB");
    crowdU.instC = rlGetLocationAttrib(crowd.id, "instC");
    crowdU.instD = rlGetLocationAttrib(crowd.id, "instD");
  }

  lightLocs(metal, metalU.l);
  metalU.envTint = gfx::uniform(metal, "uEnvTint");
  metalU.envSpin = gfx::uniform(metal, "uEnvSpin");

  lightLocs(stage, stageU.l);
  stageU.shadowVP = gfx::uniform(stage, "uShadowVP");
  stageU.shadowWeights = gfx::uniform(stage, "uShadowWeights");
  stageU.shadowOn = gfx::uniform(stage, "uShadowOn");
  stageU.lamps = gfx::uniform(stage, "uLamps");
  static const char* const kLights[4] = {"uLight0", "uLight1", "uLight2", "uLight3"};
  for (int i = 0; i < 4; ++i) stageU.light[i] = gfx::uniform(stage, kLights[i]);
  if (stage.id && stage.id != rlGetShaderIdDefault() && stage.locs) stage.locs[SHADER_LOC_MAP_SPECULAR] = gfx::uniform(stage, "texture1");

  skyU.zenith = gfx::uniform(sky, "uZenith");
  skyU.horizon = gfx::uniform(sky, "uHorizon");
  skyU.ground = gfx::uniform(sky, "uGround");
  skyU.sunDir = gfx::uniform(sky, "uSkySunDir");
  skyU.sunColor = gfx::uniform(sky, "uSkySunColor");
  skyU.stars = gfx::uniform(sky, "uStars");
  skyU.clouds = gfx::uniform(sky, "uClouds");
  skyU.time = gfx::uniform(sky, "uTime");
  skyU.cloudColor = gfx::uniform(sky, "uCloudColor");
  skyU.sunSize = gfx::uniform(sky, "uSunSize");

  // Neutral defaults
  gfx::setFloat(lit, litU.alphaCut, 0.5f);
  gfx::setFloat(lit, litU.emitBoost, 1.0f);
  gfx::setFloat(lit, litU.cords, 0.0f);
  gfx::setFloat(player, playerU.rim, 0.6f);
  gfx::setVec3(metal, metalU.envTint, Vector3{1.0f, 1.0f, 1.0f});
  gfx::setFloat(metal, metalU.envSpin, 0.0f);
  ready_ = true;
  if (!ok && warning) *warning = "Alguns efeitos gráficos não são suportados pelo driver; usando modo de compatibilidade.";
  return ok;
}

void ShaderLib::shutdown() {
  for (Shader* s : {&lit, &pitch, &player, &crowd, &sky, &flat, &metal, &stage}) gfx::unloadShader(*s);
  ready_ = false;
  degraded_ = false;
}

void ShaderLib::applyEnvironment(const Environment& e) {
  applyLight(lit, litU.l, e);
  applyLight(pitch, pitchU.l, e);
  applyLight(player, playerU.l, e);
  applyLight(crowd, crowdU.l, e);
  applyLight(metal, metalU.l, e);
  applyLight(stage, stageU.l, e);
  gfx::setFloat(pitch, pitchU.wet, e.wet);
  gfx::setFloat(crowd, crowdU.time, e.time);
  gfx::setFloat(sky, skyU.time, e.time);
}

}  // namespace rsf::render
