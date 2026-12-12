#pragma once

#include "VoLumFaceStudy.h"

#include <cstdlib>
#include <string>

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
        mPrint = nullptr;
        return nullptr;
      }
    }

    nvgSave(vg);
    nvgTranslate(vg, r.L, r.T);
    nvgScale(vg, r.W() / 698.f, r.H() / 348.f);
    // Only the illustration. PLAY typesets the name in its own banner.
    nvgShapeAntiAlias(vg, 0);
    const float lift = 0.30f * motion.energy + 0.24f * motion.pick;
    auto paint = [&](float dx, float dy, float height = 406.f) {
      const auto ink = nvgImagePattern(vg, dx, dy, 698.f, height, 0.f, mImage, 1.f);
      nvgFillPaint(vg, ink);
      nvgFill(vg);
      if (lift > 0.f)
      {
        nvgGlobalCompositeOperation(vg, NVG_LIGHTER);
        nvgGlobalAlpha(vg, lift);
        nvgFill(vg);
        nvgGlobalAlpha(vg, 1.f);
        nvgGlobalCompositeOperation(vg, NVG_SOURCE_OVER);
      }
    };
    nvgBeginPath(vg);
    nvgRect(vg, 0, 0, 698, 348);
    paint(0, 0);
    if (lift > 0.f)
    {
      const Face face = mPrint->face;
      if (face == Face::Rose || face == Face::Moon)
      {
        // The satellites stay put; only the central dial turns.
        nvgTranslate(vg, 349, 174);
        nvgRotate(vg, Offset(face, 0.f, motion));
        nvgTranslate(vg, -349, -174);
        nvgBeginPath(vg);
        nvgCircle(vg, 349, 174, face == Face::Rose ? 159.f : 99.f);
        paint(0, 0);
      }
      else
      {
        // Move narrow bands of the actual ink, leaving the frame fixed.
        const bool sway = face == Face::Bough;
        const int extent = sway ? 348 : 698;
        for (int i = 2; i < extent - 2; ++i)
        {
          const float u = (i + 0.5f) / extent;
          const float shift = 348.f * Offset(face, u, motion);
          nvgBeginPath(vg);
          if (sway)
          {
            nvgRect(vg, 55, static_cast<float>(i), 588, 1);
            paint(shift, 0);
          }
          else
          {
            // Pin both edges so the source caption can never slide into the art.
            nvgRect(vg, static_cast<float>(i), 0, 1, 174.f + shift);
            paint(0, 0, 406.f * (1.f + shift / 174.f));
            nvgBeginPath(vg);
            nvgRect(vg, static_cast<float>(i), 174.f + shift, 1, 174.f - shift);
            paint(0, 2.f * shift, 406.f * (1.f - shift / 174.f));
          }
        }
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
  static std::string Path()
  {
    const char* path = std::getenv("VOLUM_PLAY_FACE");
    return path ? path : "";
  }
  const std::string mPath = Path();
  const Print* mPrint = Select(mPath);
  int mImage = 0;
#endif
};
} // namespace volumart::study
