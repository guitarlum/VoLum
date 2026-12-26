#pragma once

// How VoLumAtlasMapControl draws: the names once per layout, then sky, paths, stars, the
// chosen amp with its plate, the card of the star under the pointer and the button row.
// What the pointer does and where the stars are is in VoLumAtlasMap.h, which includes this.

#include "VoLumAtlasMap.h"

inline void VoLumAtlasMapControl::Draw(IGraphics& g)
{
  if (mView.covered)
    return;
  const bool custom = mMemory.customPage;
  EnsureLayers(g);
  if (custom)
    mMemory.scroll = std::clamp(mMemory.scroll, 0.f, MaxScroll());

  g.DrawFittedLayer(mArt.Sky(g, this, custom), mRECT, nullptr);
  if (custom)
  {
    const float y = volum::atlas::kCustomClipT;
    g.DrawLine(VoLumColors::CORNER.WithOpacity(0.28f), mRECT.L, y, mRECT.R, y);
    g.PathClipRegion(IRECT(mRECT.L, y, mRECT.R, mRECT.B));
  }
  else
    DrawSideWords(g);

  DrawPaths(g);
  for (const int i : DrawOrder())
    DrawStar(g, i);
  if (custom)
  {
    DrawAddAmp(g);
    g.PathClipRegion();
    if (mCustomNames.empty())
      g.DrawText(VoLumType::Display(22.f, VoLumColors::CREAM), "Your own amps will live here",
                 IRECT(250.f, 164.f, 650.f, 200.f));
  }

  DrawStarCard(g);
  DrawRow(g);
  if (custom && MaxScroll() > 0.f)
  {
    IRECT track, thumb;
    ScrollGeometry(track, thumb);
    DrawVoLumScrollbar(g, track, thumb, mDrag == Drag::Scrollbar);
  }
}

inline void VoLumAtlasMapControl::FitNames(IGraphics& g)
{
  using namespace volum::atlas;
  const std::vector<Pt>& stars = mFlight.Goal();
  const int count = static_cast<int>(stars.size());
  const int chosen = OnPage(mShown);
  const int partner = OnPage(PartnerId());
  const IText text = VoLumType::Label(kNameFont, VoLumColors::CREAM);
  const auto measure = [&](const std::string& s) { return MeasureTextWidth(g, text, s.c_str()); };
  mNames.assign(stars.size(), {});
  std::vector<NameWidth> widths;
  for (int i = 0; i < count; ++i)
  {
    const char* name = NameOf(StarId(i));
    const float width =
      i == partner ? 116.f : (mMemory.customPage ? CustomLabelWidth(stars, i, chosen, partner) : 1000.f);
    const std::string fitted = FitTextToWidth(g, text, name, width);
    NameWidth w{measure(fitted), measure(fitted)};
    if (const std::size_t cut = NameBreak(fitted, measure); cut != std::string::npos)
      w.wrapped = std::max(measure(fitted.substr(0, cut)), measure(fitted.substr(cut + 1)));
    widths.push_back(w);
    mNames[static_cast<std::size_t>(i)].text = fitted;
  }
  const std::vector<NamePlace> placed =
    mMemory.customPage ? std::vector<NamePlace>{} : PlaceNames(stars, widths, chosen, partner, ButtonRow());
  for (int i = 0; i < count; ++i)
  {
    const auto at = static_cast<std::size_t>(i);
    const Pt& p = stars[at];
    const float half = widths[at].line * 0.5f + 4.f;
    if (i == chosen)
      continue;
    if (i == partner)
      mNames[at].box = mMemory.customPage ? PartnerPlate(p, std::max(half, 32.f)) : placed[at].box;
    else if (!mMemory.customPage)
    {
      NameTag& tag = mNames[at];
      tag.box = placed[at].box;
      const std::size_t cut = placed[at].twoLines ? NameBreak(tag.text, measure) : std::string::npos;
      if (cut != std::string::npos)
      {
        tag.second = tag.text.substr(cut + 1);
        tag.text.resize(cut);
      }
    }
    else
    {
      const float cx = std::clamp(p.x, mRECT.L + half, mRECT.R - half - 12.f);
      mNames[at].box = {cx - half, p.y + 27.f, cx + half, p.y + 42.f};
    }
  }

  const bool custom = IsCustomStar(mShown);
  const char* name = NameOf(mShown);
  mTitle = {};
  while (mTitle.font > 15.f && MeasureTextWidth(g, VoLumType::Display(mTitle.font, VoLumColors::CREAM), name) > 190.f)
    mTitle.font -= 1.f;
  const IText title = VoLumType::Display(mTitle.font, VoLumColors::CREAM);
  mTitle.text = FitTextToWidth(g, title, name, 190.f);
  mTitle.half = custom || mShown < 0 ? std::max(38.f, MeasureTextWidth(g, title, mTitle.text.c_str()) * 0.5f + 8.f)
                                     : kHomes[mShown].plate;
}

inline void VoLumAtlasMapControl::DrawSideWords(IGraphics& g) const
{
  using namespace volum::atlas;
  const std::vector<Box> inUse = BigStars();
  const auto word = [&](const Box& box, const char* text, const IColor& c) {
    if (WordShows(box, inUse))
      g.DrawText(IText(10.f, c, "Josefin-Bold", EAlign::Center, EVAlign::Middle, -90.f), text,
                 IRECT(box.L, box.T - 14.f, box.R, box.B + 14.f));
  };
  word(kModernWord, "MODERN", VoLumColors::TEAL.WithOpacity(0.9f));
  word(kVintageWord, "VINTAGE", VoLumColors::AMBER.WithOpacity(0.85f));
}

inline void VoLumAtlasMapControl::DrawPaths(IGraphics& g) const
{
  using namespace volum::atlas;
  const auto now = [this](int i) {
    const Pt& p = Stars()[static_cast<std::size_t>(i)];
    return Pt{p.x, p.y - Scroll()};
  };
  if (!mMemory.customPage)
    for (const auto& kin : kKin)
      g.DrawLine(IColor(43, 150, 180, 205), now(kin.a).x, now(kin.a).y, now(kin.b).x, now(kin.b).y);
  const int chosen = OnPage(mShown);
  if (chosen < 0)
    return;
  const Pt c = now(chosen);
  if (const int before = OnPage(Previous()); before >= 0 && before != chosen)
  {
    // The way back, without dotting the stars in between.
    const Pt p = now(before);
    const int dots = static_cast<int>(std::hypot(c.x - p.x, c.y - p.y) / 9.f);
    for (int i = 1; i < dots; ++i)
    {
      const float k = static_cast<float>(i) / static_cast<float>(dots);
      const Pt dot{Lerp(p.x, c.x, k), Lerp(p.y, c.y, k)};
      bool free = true;
      for (int j = 0; j < static_cast<int>(Stars().size()) && free; ++j)
      {
        const float clear = j == chosen ? kRingRadius + 5.f : (j == before ? kPreviousRing + 5.f : 24.f);
        free = std::hypot(dot.x - now(j).x, dot.y - now(j).y) > clear;
      }
      if (free)
        g.FillCircle(LaneColor().WithOpacity(0.55f), dot.x, dot.y, 1.2f);
    }
  }
  if (const int partner = OnPage(PartnerId()); partner >= 0)
    g.DrawLine(VoLumColors::TEAL.WithOpacity(0.6f), now(partner).x, now(partner).y, c.x, c.y, nullptr, 1.5f);
}

inline void VoLumAtlasMapControl::DrawStar(IGraphics& g, int i)
{
  using namespace volum::atlas;
  const int id = StarId(i);
  const float x = Stars()[static_cast<std::size_t>(i)].x;
  const float y = Stars()[static_cast<std::size_t>(i)].y - Scroll();
  const float z = Zoom(i);
  const bool hot = mHover.zone == Zone::Star && mHover.index == i;
  const bool partner = id == PartnerId();
  const float size = Lerp(kStarArt, kChosenArt, z);

  if (z > 0.02f)
    DrawSoftGlowCircle(
      g, x, y, size * 0.7f, (mView.supportFocused ? VoLumColors::TEAL : VoLumColors::AMBER).WithOpacity(0.2f * z));
  if (hot && z < 0.5f)
    DrawSoftGlowCircle(g, x, y, partner ? 60.f : 40.f, VoLumColors::GOLD.WithOpacity(0.26f));

  const float shine = std::clamp(0.8f + 0.2f * z + (hot || partner ? 0.2f : 0.f), 0.f, 1.f);
  const IBlend blend(EBlend::SrcOver, shine);
  // The small glyphs sit a little higher: some of them reach down to their name.
  const IRECT art =
    IRECT(x - size * 0.5f, y - size * 0.5f, x + size * 0.5f, y + size * 0.5f).GetVShifted(-2.f - 3.f * (1.f - z));
  g.DrawFittedLayer(ArtLayer(g, id, z > 0.2f), art, &blend);

  if (partner)
    g.DrawCircle(PartnerColor(), x, y - 2.f, kPartnerRing * size / Lerp(kStarArt, kChosenArt, kPartnerZoom), nullptr,
                 hot ? 2.2f : 1.4f);
  if (id == Previous() && z < kBigFrom)
    for (const float from : {52.f, 232.f}) // open where the name may stand
      g.DrawArc(LaneColor().WithOpacity(0.7f), x, y - 2.f, kPreviousRing, from, from + 76.f, nullptr, 1.2f);

  if (z > kNamesFrom)
    DrawChosen(g, id, x, y, z);
  else
    DrawName(g, i, hot, partner);
}

inline void VoLumAtlasMapControl::DrawChosen(IGraphics& g, int id, float x, float y, float z)
{
  const IColor lane = LaneColor();
  for (int i = 0; i < mView.channelCount; ++i)
  {
    const auto arc = volum::atlas::ChannelArc(i, mView.channelCount);
    const bool lit = i == mView.channel;
    const bool hot = mHover.zone == Zone::Channel && mHover.index == i;
    g.DrawArc(lane.WithOpacity((lit ? 1.f : (hot ? 0.9f : 0.38f)) * z), x, y - 2.f, volum::atlas::kRingRadius, arc.from,
              arc.to, nullptr, lit ? 3.4f : (hot ? 2.4f : 1.5f));
  }

  if (mView.dual)
  {
    // Inside the ring, where it covers no other star.
    const bool both = mView.support == mView.main && mView.support != volum::atlas::kNoStar;
    const char* tag = both ? "MAIN + SUPPORT" : LaneName(mView.supportFocused);
    const IText text = VoLumType::Label(both ? 9.f : 10.f, lane.WithOpacity(z));
    const float half = MeasureTextWidth(g, text, tag) * 0.5f + (both ? 5.f : 8.f);
    const IRECT pill(x - half, y - 58.f, x + half, y - 44.f);
    g.FillRoundRect(IColor(210, 10, 11, 18).WithOpacity(0.82f * z), pill, 3.f);
    g.DrawText(text, tag, pill);
  }

  const bool custom = volum::atlas::IsCustomStar(id);
  // Kept on screen: a chosen amp at the edge shifts its plate inward, not its star.
  const IRECT plate = volum::atlas::ChosenPlate({x, y}, mTitle.half, custom).As<IRECT>();
  g.FillRoundRect(IColor(210, 10, 11, 18).WithOpacity(0.84f * z), plate, 4.f);
  const IText title = VoLumType::Display(mTitle.font, VoLumColors::TEXT_BRIGHT.WithOpacity(z));
  g.DrawText(title, mTitle.text.c_str(), IRECT(plate.L, plate.T, plate.R, plate.T + 22.f));
  if (!custom)
  {
    g.DrawText(VoLumType::Label(11.f, VoLumColors::TEAL.WithOpacity(z)), volum::atlas::kCharacters[id].tagline,
               IRECT(plate.L, plate.T + 21.f, plate.R, plate.T + 37.f));
    return;
  }
  if (z < 0.9f)
    return;
  const Pt at{x, y};
  const auto button = [&](const Box& box, Zone zone, bool pen) {
    const IRECT r = box.As<IRECT>();
    const bool hot = mHover.zone == zone;
    DrawVoLumSelection(g, r, false, hot, VoLumSelectionStyle::Brass, 3.f, 0.f);
    const IColor c = hot ? (pen ? VoLumColors::TEXT_BRIGHT : VoLumColors::DANGER) : VoLumColors::CREAM;
    if (pen)
      volum::glyph::DrawPen(g, r, c);
    else
      volum::glyph::DrawBin(g, r, c);
  };
  button(volum::atlas::EditButton(at, 0.f), Zone::Edit, true);
  button(volum::atlas::DeleteButton(at, 0.f), Zone::Delete, false);
}

inline void VoLumAtlasMapControl::DrawName(IGraphics& g, int i, bool hot, bool partner) const
{
  const Box now = NameNow(i);
  if (now.W() <= 0.f)
    return;
  const IRECT box = now.As<IRECT>().GetVShifted(-Scroll());
  const NameTag& tag = mNames[static_cast<std::size_t>(i)];
  const char* name = tag.text.c_str();
  if (!partner)
  {
    if (hot) // its card says it
      return;
    const IText text = VoLumType::Label(kNameFont, VoLumColors::CREAM.WithOpacity(0.9f));
    if (tag.second.empty())
      g.DrawText(text, name, box);
    else
    {
      g.DrawText(text, name, IRECT(box.L, box.T, box.R, box.MH() + 0.5f));
      g.DrawText(text, tag.second.c_str(), IRECT(box.L, box.MH() - 0.5f, box.R, box.B));
    }
    return;
  }
  // Low on the page these two lines reach the clean-to-high-gain bar.
  g.FillRoundRect(IColor(210, 10, 11, 18).WithOpacity(0.84f), box, 3.f);
  g.DrawText(VoLumType::Label(kNameFont, hot ? VoLumColors::TEXT_BRIGHT : VoLumColors::GOLD), name,
             IRECT(box.L, box.T, box.R, box.T + 15.f));
  g.DrawText(VoLumType::Label(10.f, PartnerColor()), LaneName(!mView.supportFocused),
             IRECT(box.L, box.T + 13.f, box.R, box.T + 26.f));
}

inline void VoLumAtlasMapControl::DrawStarCard(IGraphics& g) const
{
  using namespace volum::atlas;
  if (mHover.zone != Zone::Star || Zoom(mHover.index) >= kBigFrom)
    return;
  const int id = StarId(mHover.index);
  const Pt& star = Stars()[static_cast<std::size_t>(mHover.index)];
  const Pt at{star.x, star.y - Scroll()};
  const bool custom = IsCustomStar(id);
  const IText title = VoLumType::Label(12.f, VoLumColors::GOLD);
  const IText line = VoLumType::Body(11.5f, VoLumColors::TEAL);
  const std::string name = FitTextToWidth(g, title, NameOf(id), 260.f);
  const char* tagline = custom ? "" : kCharacters[id].tagline;
  const float width =
    std::max(MeasureTextWidth(g, title, name.c_str()), custom ? 0.f : MeasureTextWidth(g, line, tagline)) + 16.f;

  std::vector<Box> keep;
  for (const int used : {mShown, PartnerId()})
    if (const int i = OnPage(used); i >= 0)
    {
      const Pt& p = Stars()[static_cast<std::size_t>(i)];
      keep.push_back(PlateOf(used, {p.x, p.y - Scroll()}));
    }
  const IRECT box = PlaceStarCard(at, width, custom ? 18.f : 32.f, keep).As<IRECT>();
  g.FillRoundRect(IColor(242, 12, 12, 18), box, 3.f);
  g.DrawText(title, name.c_str(), IRECT(box.L, box.T + 1.f, box.R, box.T + 17.f));
  if (!custom)
    g.DrawText(line, tagline, IRECT(box.L, box.T + 16.f, box.R, box.B - 1.f));
}

inline void VoLumAtlasMapControl::DrawAddAmp(IGraphics& g) const
{
  const Pt p = volum::atlas::CustomCell(0);
  const float y = p.y - Scroll();
  if (y < mRECT.T - 60.f)
    return;
  const IColor c = mHover.zone == Zone::Add ? VoLumColors::TEXT_BRIGHT : VoLumColors::TEAL;
  for (int i = 0; i < 12; ++i)
    g.DrawArc(c, p.x, y, 21.f, static_cast<float>(i) * 30.f, static_cast<float>(i) * 30.f + 18.f, nullptr, 1.4f);
  g.DrawLine(c, p.x - 6.f, y, p.x + 6.f, y, nullptr, 1.6f);
  g.DrawLine(c, p.x, y - 6.f, p.x, y + 6.f, nullptr, 1.6f);
  g.DrawText(VoLumType::Label(11.5f, c), "Add amp", IRECT(p.x - 40.f, y + 26.f, p.x + 40.f, y + 42.f));
}

inline void VoLumAtlasMapControl::DrawRow(IGraphics& g)
{
  using namespace volum::atlas;
  DrawMapButton(g, kFactoryTab, "FACTORY", !mMemory.customPage, mHover.zone == Zone::FactoryTab);
  DrawMapButton(g, kCustomTab, "CUSTOM", mMemory.customPage, mHover.zone == Zone::CustomTab);
  DrawMapButton(g, kKeepPedals, mView.keepPedals ? "PEDALS KEPT" : "KEEP PEDALS", mView.keepPedals,
                mHover.zone == Zone::KeepPedals, true);
  DrawCompareButton(g, NameOf(Previous()), LaneColor(), mHover.zone == Zone::Compare);
  if (ShowsLaneHint())
    DrawLaneHint(g, mView.pickingSupport);
  const auto chips = Chips();
  for (std::size_t i = 0; i < chips.size(); ++i)
    DrawChip(g, ChipBox(i, chips.size()), ArtLayer(g, chips[i].id, false), chips[i], NameOf(chips[i].id), mView.dual,
             mHover.zone == Zone::Chip && mHover.index == static_cast<int>(i));
}
