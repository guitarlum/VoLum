#pragma once

// Night Atlas: the sky of the user's own amps. Amps whose names begin alike ("Mesa Clean",
// "Mesa Lead") form a constellation that carries that name; the others share unnamed ones.
// The shapes are real asterisms, one for each number of stars.
//
// Everything follows from the names and their order in the library, so the same library
// always shows the same sky and nothing about it has to be saved. The sky is wider than
// the map and pans sideways. Pure geometry, pinned by test_volum_atlas_custom.cpp.

#include "VoLumAtlasLayout.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace volum::atlas
{

// --- Which amps belong together ---------------------------------------------------------

struct Constellation
{
  std::string label; // empty for amps that only share the sky
  std::vector<int> members; // library indices, left to right
};

inline constexpr int kMostStars = 7; // of one constellation; the Big Dipper

namespace detail
{
inline std::string Lower(std::string s)
{
  for (char& c : s)
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

inline std::vector<std::string> Words(const std::string& name)
{
  std::vector<std::string> words;
  std::string word;
  for (const char c : name + " ")
    if (c != ' ')
      word += c;
    else if (!word.empty())
      words.push_back(std::exchange(word, {}));
  return words;
}

// The first word, when it says anything about the amp.
inline std::string KinKey(const std::string& name)
{
  const auto words = Words(name);
  const std::string key = words.empty() ? std::string() : Lower(words.front());
  return key.size() < 3 || key == "the" ? std::string() : key;
}

inline std::string CommonWords(const std::vector<std::string>& names, const std::vector<int>& members)
{
  std::vector<std::string> common = Words(names[static_cast<std::size_t>(members.front())]);
  for (const int m : members)
  {
    const auto words = Words(names[static_cast<std::size_t>(m)]);
    std::size_t same = 0;
    while (same < common.size() && same < words.size() && Lower(common[same]) == Lower(words[same]))
      ++same;
    common.resize(same);
  }
  std::string label;
  for (const auto& word : common)
    label += (label.empty() ? "" : " ") + word;
  return label;
}

inline std::string Roman(int n)
{
  static constexpr std::pair<int, const char*> kDigits[] = {{10, "X"}, {9, "IX"}, {5, "V"}, {4, "IV"}, {1, "I"}};
  std::string out;
  for (const auto& [value, digits] : kDigits)
    for (; n >= value; n -= value)
      out += digits;
  return out;
}

// More stars than a shape holds become several, about equally large.
inline void Split(const std::string& label, const std::vector<int>& members, std::vector<Constellation>& out)
{
  const int count = static_cast<int>(members.size());
  const int parts = (count + kMostStars - 1) / kMostStars;
  int from = 0;
  for (int part = 0; part < parts; ++part)
  {
    const int to = count * (part + 1) / parts;
    const std::string name = label.empty() || parts == 1 ? label : label + " " + Roman(part + 1);
    out.push_back({name, {members.begin() + from, members.begin() + to}});
    from = to;
  }
}
} // namespace detail

inline std::vector<Constellation> GroupAmps(const std::vector<std::string>& names)
{
  using namespace detail;
  std::vector<std::pair<std::string, std::vector<int>>> kin; // in order of appearance
  std::vector<int> alone;
  for (int i = 0; i < static_cast<int>(names.size()); ++i)
  {
    const std::string key = KinKey(names[static_cast<std::size_t>(i)]);
    const auto at = std::find_if(kin.begin(), kin.end(), [&](const auto& k) { return k.first == key; });
    if (key.empty() || at == kin.end())
      kin.push_back({key, {i}});
    else
      at->second.push_back(i);
  }
  std::vector<Constellation> out;
  for (const auto& [key, members] : kin)
    if (members.size() > 1)
      Split(CommonWords(names, members), members, out);
    else
      alone.push_back(members.front());
  if (!alone.empty())
    Split({}, alone, out);
  return out;
}

// --- Where their stars lie ----------------------------------------------------------------

struct Shape
{
  std::vector<Pt> stars; // left to right; y is where it lies on the map
  std::vector<std::pair<int, int>> lines;
};

// Two stars of a shape are kNameStep apart sideways or kRowStep in height, so each has room
// for its name.
inline constexpr float kNameStep = 98.f;
inline constexpr float kRowStep = 66.f;

inline const Shape& ShapeFor(int count)
{
  static const std::array<Shape, kMostStars> kShapes = {{
    {{{0.f, 178.f}}, {}},
    {{{0.f, 208.f}, {98.f, 150.f}}, {{0, 1}}},
    // Summer Triangle
    {{{0.f, 214.f}, {62.f, 124.f}, {124.f, 204.f}}, {{0, 1}, {1, 2}, {2, 0}}},
    // Southern Cross
    {{{0.f, 178.f}, {54.f, 110.f}, {68.f, 248.f}, {112.f, 182.f}}, {{0, 3}, {1, 2}}},
    // Cassiopeia
    {{{0.f, 130.f}, {58.f, 214.f}, {112.f, 138.f}, {168.f, 222.f}, {222.f, 126.f}}, {{0, 1}, {1, 2}, {2, 3}, {3, 4}}},
    // Auriga
    {{{0.f, 178.f}, {52.f, 110.f}, {66.f, 246.f}, {162.f, 112.f}, {176.f, 244.f}, {228.f, 178.f}},
     {{0, 1}, {1, 3}, {3, 5}, {5, 4}, {4, 2}, {2, 0}}},
    // Big Dipper
    {{{0.f, 198.f}, {56.f, 130.f}, {154.f, 114.f}, {208.f, 180.f}, {222.f, 248.f}, {312.f, 172.f}, {322.f, 246.f}},
     {{0, 1}, {1, 2}, {2, 3}, {3, 4}, {4, 6}, {6, 5}, {5, 3}}},
  }};
  return kShapes[static_cast<std::size_t>(std::clamp(count, 1, kMostStars) - 1)];
}

struct CustomSky
{
  std::vector<Constellation> groups;
  std::vector<Pt> base; // by library index, before any amp is chosen
  std::vector<int> order; // library indices from left to right
  std::vector<int> groupOf; // by library index
  std::vector<std::pair<int, int>> lines; // library indices
};

inline constexpr float kGroupGap = 78.f; // at least, between two constellations

inline CustomSky MakeCustomSky(const std::vector<std::string>& names)
{
  CustomSky sky;
  sky.groups = GroupAmps(names);
  sky.base.resize(names.size());
  sky.groupOf.resize(names.size());
  for (int g = 0; g < static_cast<int>(sky.groups.size()); ++g)
  {
    const auto& members = sky.groups[static_cast<std::size_t>(g)].members;
    const Shape& shape = ShapeFor(static_cast<int>(members.size()));
    float left = 0.f;
    for (const int before : sky.order)
      for (const Pt& p : shape.stars)
      {
        const Pt& b = sky.base[static_cast<std::size_t>(before)];
        const bool sameRow = std::fabs(p.y - b.y) < kRowStep;
        left = std::max(left, b.x + std::max(kGroupGap, (sameRow ? kNameStep : 0.f) - p.x));
      }
    for (std::size_t i = 0; i < members.size(); ++i)
    {
      sky.base[static_cast<std::size_t>(members[i])] = {left + shape.stars[i].x, shape.stars[i].y};
      sky.groupOf[static_cast<std::size_t>(members[i])] = g;
      sky.order.push_back(members[i]);
    }
    for (const auto& [a, b] : shape.lines)
      sky.lines.push_back({members[static_cast<std::size_t>(a)], members[static_cast<std::size_t>(b)]});
  }
  return sky;
}

// --- Making room for the amps in use --------------------------------------------------------

inline constexpr float kCustomPlateHalf = 86.f; // widest name plate of a chosen custom amp
inline constexpr float kCustomPartnerHalf = 62.f;
inline constexpr float kNameHalf = 47.f; // of a small star, as wide as kNameStep allows

// The sky opens around an amp in use: what is left of it moves left, what is right moves
// right, nobody passes anybody, and the chosen amp itself stays where it was found.
inline std::vector<Pt> LayoutCustom(const CustomSky& sky, int chosen, int partner)
{
  std::vector<Pt> p = sky.base;
  const int count = static_cast<int>(p.size());
  if (chosen >= count)
    chosen = -1;
  if (partner >= count || partner == chosen)
    partner = -1;
  const int pin = chosen >= 0 ? chosen : partner;
  if (pin < 0)
    return p;

  const auto half = [&](int i) {
    return i == chosen ? kCustomPlateHalf : (i == partner ? kCustomPartnerHalf : kNameHalf);
  };
  const auto big = [&](int i) { return i == chosen || i == partner; };
  const auto at = [&](int i) -> Pt& { return p[static_cast<std::size_t>(i)]; };
  const auto from = std::find(sky.order.begin(), sky.order.end(), pin) - sky.order.begin();
  for (const int side : {-1, 1})
  {
    float moved = 0.f;
    for (auto k = from + side; k >= 0 && k < count; k += side)
    {
      const int i = sky.order[static_cast<std::size_t>(k)];
      Pt& q = at(i);
      q.x += moved;
      // An amp in use needs room towards everybody passed so far, a small star only towards
      // the amps in use.
      for (auto j = from; j != k; j += side)
      {
        const int other = sky.order[static_cast<std::size_t>(j)];
        if (!big(i) && !big(other))
          continue;
        const float need = half(i) + half(other) + 3.f - static_cast<float>(side) * (q.x - at(other).x);
        if (need > 0.f)
        {
          q.x += static_cast<float>(side) * need;
          moved += static_cast<float>(side) * need;
        }
      }
    }
  }
  // Rings and plates stay between the buttons and the scrollbar.
  if (chosen >= 0)
    at(chosen).y = std::clamp(at(chosen).y, kCustomClipT + kRingRadius + 4.f, 310.f - kCustomPlateB);
  if (partner >= 0)
    at(partner).y = std::clamp(at(partner).y, kCustomClipT + kPartnerRing + 6.f, 310.f - 74.f);
  return p;
}

// Widest name that reaches neither the next name in its row nor an amp in use.
inline float CustomLabelWidth(const std::vector<Pt>& stars, int index, int chosen, int partner = kNoStar)
{
  float width = 138.f;
  const Pt& p = stars[static_cast<std::size_t>(index)];
  for (int i = 0; i < static_cast<int>(stars.size()); ++i)
  {
    if (i == index)
      continue;
    const float dx = std::fabs(stars[static_cast<std::size_t>(i)].x - p.x);
    const float dy = std::fabs(stars[static_cast<std::size_t>(i)].y - p.y);
    if (i == chosen)
      width = std::min(width, (dx - kCustomPlateHalf - 2.f) * 2.f);
    else if (i == partner)
      width = std::min(width, (dx - kCustomPartnerHalf - 2.f) * 2.f);
    else if (dy < kRowStep)
      width = std::min(width, dx - 5.f);
  }
  return std::max(24.f, width);
}

// Whether a name in two lines, each `half` to either side, stays clear of the stars below.
inline bool SecondLineFree(const std::vector<Pt>& stars, int index, float half)
{
  const Pt& p = stars[static_cast<std::size_t>(index)];
  return std::none_of(stars.begin(), stars.end(), [&](const Pt& q) {
    const float dy = q.y - p.y;
    return dy > 20.f && dy < 80.f && std::fabs(q.x - p.x) < half + kCustomStarArt * 0.5f;
  });
}

// --- Panning --------------------------------------------------------------------------------

// Left of this is the place of the Add amp ring; it never scrolls away.
inline constexpr float kSkyL = 108.f;
inline constexpr float kSkyR = kMapR - 6.f;
inline constexpr Pt kAddAmp = {54.f, 178.f};
inline Box AddAmpBox()
{
  return {kAddAmp.x - 36.f, kAddAmp.y - 30.f, kAddAmp.x + 36.f, kAddAmp.y + 44.f};
}

struct PanRange
{
  float lo = 0.f;
  float hi = 0.f;
  bool scrolls = false; // more stars than fit
};

// A star at x stands at x - pan on the screen. While everything fits, the range is what
// keeps it all in view.
inline PanRange CustomPan(const std::vector<Pt>& stars, int chosen, int partner = kNoStar)
{
  if (stars.empty())
    return {};
  float l = 1.0e9f;
  float r = -1.0e9f;
  for (int i = 0; i < static_cast<int>(stars.size()); ++i)
  {
    const float half =
      i == chosen ? kCustomPlateHalf + 4.f : (i == partner ? kCustomPartnerHalf + 4.f : kNameHalf + 4.f);
    l = std::min(l, stars[static_cast<std::size_t>(i)].x - half);
    r = std::max(r, stars[static_cast<std::size_t>(i)].x + half);
  }
  const float a = l - kSkyL;
  const float b = r - kSkyR;
  return {std::min(a, b), std::max(a, b), b > a};
}

// The nearest pan that shows a star with its ring and plate.
inline float PanToShow(float starX, float pan, const PanRange& range)
{
  pan = std::clamp(pan, starX - (kSkyR - kCustomPlateHalf - 6.f), starX - (kSkyL + kCustomPlateHalf + 6.f));
  return std::clamp(pan, range.lo, range.hi);
}

inline constexpr float kConstellationNameT = 291.f;

// In capitals, unless the name has letters this cannot raise.
inline std::string Capitals(std::string s)
{
  if (std::any_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) > 127; }))
    return s;
  for (char& c : s)
    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

// What is left of an amp's name after the words its constellation already says: "BE-100" under
// FRIEDMAN. A rest too short to be a name keeps the word before it, "Take 7" instead of "7".
inline std::string RestOfName(const CustomSky& sky, int index, const std::string& name)
{
  const std::string& label = sky.groups[static_cast<std::size_t>(sky.groupOf[static_cast<std::size_t>(index)])].label;
  const auto said = detail::Words(label);
  const auto words = detail::Words(name);
  std::size_t same = 0;
  while (same < said.size() && same < words.size() && detail::Lower(said[same]) == detail::Lower(words[same]))
    ++same;
  std::string rest;
  for (std::size_t i = words.size(); i > 0 && (i > same || rest.size() < 3); --i)
    rest = words[i - 1] + (rest.empty() ? "" : " ") + rest;
  return rest;
}

// The name of a constellation under its stars, beside the plates of amps in use.
inline float ConstellationNameX(float l, float r, float width, const std::vector<Box>& plates, float top)
{
  float x = (l + r) * 0.5f;
  for (const Box& plate : plates)
    if (plate.B > top && x + width * 0.5f > plate.L - 4.f && x - width * 0.5f < plate.R + 4.f)
      x = plate.MW() - l > r - plate.MW() ? plate.L - width * 0.5f - 6.f : plate.R + width * 0.5f + 6.f;
  return x;
}

} // namespace volum::atlas