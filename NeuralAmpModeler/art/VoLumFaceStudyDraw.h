#pragma once

#include "VoLumFaceStudy.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace volumart::study
{
// Standalone audition only. No preset, factory index or custom art ID belongs
// to a print. A missing/invalid file leaves the normal PLAY path in charge.
class Preview
{
public:
  const char* Draw(IGraphics& g, const IRECT& r, const ArtMotion& motion)
  {
#if defined(APP_API) && defined(IGRAPHICS_NANOVG)
    if (!mPrint)
      return nullptr;
    auto* vg = static_cast<NVGcontext*>(g.GetDrawContext());
    if (!vg)
      return nullptr;
    if (!mImage)
    {
      // One texture per standalone window, owned and freed by its NanoVG
      // context. Mipmaps keep the original 3x line work legible at 1x.
      mImage = nvgCreateImage(vg, mPath.c_str(), NVG_IMAGE_GENERATE_MIPMAPS);
      int w = 0, h = 0;
      if (mImage)
        nvgImageSize(vg, mImage, &w, &h);
      if (w != 2094 || h != 1218)
      {
        if (mImage)
          nvgDeleteImage(vg, mImage);
        mImage = 0;
        mPrint = nullptr;
        return nullptr;
      }
    }

    nvgSave(vg);
    nvgTranslate(vg, r.L, r.T);
    nvgScale(vg, r.W() / 698.f, r.H() / 348.f);
    // Only the illustration. PLAY typesets the name in its own banner.
    const float gain = 1.f + 0.30f * motion.energy + 0.24f * motion.pick;
    auto ink = nvgImagePattern(vg, 0, 0, 698, 406, 0.f, mImage, 1.f);
    ink.innerColor = ink.outerColor = nvgRGBAf(gain, gain, gain, 1.f);
    const Face face = mPrint->face;
    if (gain > 1.f && face != Face::Rose && face != Face::Moon)
      DrawWave(vg, ink, face, motion);
    else
    {
      nvgBeginPath(vg);
      nvgRect(vg, 0, 0, 698, 348);
      nvgFillPaint(vg, ink);
      nvgFill(vg);
      if (gain > 1.f)
      {
        // The satellites stay put; only the central dial turns.
        nvgTranslate(vg, 349, 174);
        nvgRotate(vg, Offset(face, 0.f, motion));
        nvgTranslate(vg, -349, -174);
        nvgBeginPath(vg);
        nvgCircle(vg, 349, 174, DialRadius(face));
        nvgFillPaint(vg, ink);
        nvgFill(vg);
      }
    }
    nvgBeginPath(vg);
    nvgRestore(vg);
    return mPrint->title;
#else
    return nullptr;
#endif
  }

private:
#if defined(APP_API) && defined(IGRAPHICS_NANOVG)
  // One flat textured batch, using the same NanoVG backend call as the glyph
  // atlas. Adjacent spans share their endpoints, even at fractional UI scales.
  void DrawWave(NVGcontext* vg, NVGpaint ink, Face face, const ArtMotion& motion)
  {
    constexpr int spans = 128;
    // Subdivide across the wave too: a single long diagonal per half would
    // leave visible kinks in the fine parallel lines of Silk Strings.
    constexpr int rows = 16;
    mVertices.resize(spans * rows * 6);
    float transform[6];
    nvgCurrentTransform(vg, transform);
    const bool sway = face == Face::Bough;
    auto section = [&](float u) {
      const float shift = 348.f * Offset(face, u, motion);
      std::array<NVGvertex, rows + 1> row;
      for (int i = 0; i <= rows; ++i)
      {
        const float t = static_cast<float>(i) / rows;
        const float x = 698.f * (sway ? t : u);
        const float y = 348.f * (sway ? u : t);
        auto& v = row[i];
        v.u = x / 698.f;
        v.v = y / 406.f;
        const float delta = shift * 4.f * t * (1.f - t); // pin both outside edges
        nvgTransformPoint(&v.x, &v.y, transform, x + (sway ? delta : 0.f), y + (sway ? 0.f : delta));
      }
      return row;
    };
    auto prev = section(0.f);
    auto dst = mVertices.begin();
    for (int i = 1; i <= spans; ++i)
    {
      const auto next = section(static_cast<float>(i) / spans);
      for (int j = 0; j < rows; ++j)
      {
        const auto& right = sway ? prev[j + 1] : next[j];
        const auto& below = sway ? next[j] : prev[j + 1];
        *dst++ = prev[j];
        *dst++ = next[j + 1];
        *dst++ = right;
        *dst++ = prev[j];
        *dst++ = below;
        *dst++ = next[j + 1];
      }
      prev = next;
    }
    // The mesh itself is bounded by the stage; no extra scissor required.
    NVGscissor clip{};
    clip.extent[0] = clip.extent[1] = -1.f;
    const NVGcompositeOperationState over{NVG_ONE, NVG_ONE_MINUS_SRC_ALPHA, NVG_ONE, NVG_ONE_MINUS_SRC_ALPHA};
    auto* backend = nvgInternalParams(vg);
    backend->renderTriangles(
      backend->userPtr, &ink, over, &clip, mVertices.data(), static_cast<int>(mVertices.size()), 1.f);
  }

  static std::string Path()
  {
    const char* path = std::getenv("VOLUM_PLAY_FACE");
    return path ? path : "";
  }
  const std::string mPath = Path();
  std::vector<NVGvertex> mVertices;
  const Print* mPrint = Select(mPath);
  int mImage = 0;
#endif
};
} // namespace volumart::study
