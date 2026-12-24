// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Use the same decoded bitmaps and renderer as the placement tests.
#define main placement_checks
#include "bitmap_test.cpp"
#undef main

namespace
{
namespace Bars = SUBTITLES::BARS;
using Rule = Bars::BitmapRule;

void Options(Picture& p, int when, bool enabled = true)
{
  p.m_bitmapPosition = enabled;
  p.m_bitmapWhen = when;
  p.m_subtitlePosition = 850;
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_MEASURED}, false, false,
                    {1080, 138, Bars::HOW_L5});
}

void Conditions()
{
  Check(Bars::BitmapRuleOf(false, 0) == Rule::NEVER &&
            Bars::BitmapRuleOf(false, 1) == Rule::NEVER && Bars::BitmapRuleOf(false, 2) == Rule::NEVER,
        "the off switch wins over any saved condition");
  Check(Bars::BitmapRuleOf(true, 0) == Rule::ALWAYS, "old enabled profiles apply the ordinary position");
  Check(Bars::BitmapRuleOf(true, 1) == Rule::INSIDE && Bars::BitmapRuleOf(true, 2) == Rule::OUTSIDE,
        "the two conditions have distinct settings");
  Check(Bars::BitmapRuleOf(true, -1) == Rule::NEVER && Bars::BitmapRuleOf(true, 3) == Rule::NEVER,
        "unknown conditions cannot authorize a move");
  Picture p;
  Check(!p.m_bitmapPosition && p.m_bitmapWhen == 0,
        "defaults keep the authored position and have no condition");
  Options(p, 2, false);
  Check(Near(p.One(966).y1, 966) && Near(p.One(778).y1, 778),
        "disabled positioning keeps both original lines");
  p.m_bitmapPosition = true;
  Check(Near(p.One(966).y2, 850) && Near(p.One(778).y1, 778),
        "re-enabling restores the saved condition");
  p.m_bitmapWhen = 0;
  Check(Near(p.One(966).y2, 850) && Near(p.One(778).y2, 850),
        "unconditional positioning applies to both lines");
  p.m_bitmapWhen = 1;
  Check(Near(p.One(966).y1, 966) && Near(p.One(778).y2, 850),
        "inside keeps the line in the bar where the disc put it");
  p.m_bitmapWhen = 17;
  Check(Near(p.One(966).y1, 966) && Near(p.One(778).y1, 778),
        "an unavailable condition leaves both original lines");
}

void Edges()
{
  Picture p;
  Options(p, 1);
  Check(Near(p.One(894).y2, 850) && Near(p.One(138).y1, 53),
        "touching either edge from inside counts as inside");
  Check(Near(p.One(895).y1, 895) && Near(p.One(137).y1, 137),
        "one row outside stops the inside condition");
  Check(Near(p.One(894, 48, 92).y2, 850) && Near(p.One(138, 48, 92).y1, 53),
        "transparent margins do not cross the boundary");
  p.m_bitmapWhen = 2;
  Check(Near(p.One(894).y2, 942) && Near(p.One(138).y1, 138),
        "outside skips an exact fit at both edges");
  Check(Near(p.One(895).y2, 850) && Near(p.One(137).y1, 53),
        "one row outside selects the whole line");
  Check(Near(p.One(941).y2, 850) && Near(p.One(91).y1, 53),
        "one row inside does not hide a crossing");
  Check(Near(p.One(942).y2, 850) && Near(p.One(90).y1, 53),
        "touching from the bar counts as outside");
  p.m_buffers[0].clear();
  p.Line(895, 48, 5);
  Check(Near(p.Draw().at(0).y2, 850) && Near(p.Draw().at(0).y2, 850),
        "a moved subtitle is classified from its original position on every draw");
  p.m_bitmapWhen = 1;
  Check(Near(p.Draw().at(0).y1, 895), "a changed choice does not keep the previous shift");
  p.SetSubtitleBars(false, {1080, 116, Bars::HOW_L5}, false, false, {1080, 160, Bars::HOW_MEASURED});
  Check(Near(p.One(145).y1, 145) && Near(p.One(901).y2, 850),
        "independent edges locate an asymmetric picture");
  p.m_rv = p.m_rd = CRect(0, 14, 1280, 734);
  p.m_subtitlePosition = 560;
  display.resolution.Overscan.top = 11;
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, false, false, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(894).y2, 563) && Near(p.One(895).y2, 14 + 943 * 2.0f / 3),
        "a shifted and scaled view keeps the edge and removes overscan once");
}

void Evidence()
{
  Picture p;
  Options(p, 1);
  Bars::CBarsHysteresis top, bottom;
  const auto refresh = [&] { p.SetSubtitleBars(false, bottom.Now(), false, false, top.Now()); };
  refresh();
  Check(Near(p.One(780).y1, 780), "no observation does not mean a full picture");
  top.L5(1080, 0);
  bottom.L5(1080, 0);
  refresh();
  Check(Near(p.One(780).y1, 780), "a level 5 block of zeros gives no edge");
  const auto invalid = Bars::Analyse(nullptr, 1080, 1, 1080, 0);
  top.Measured(invalid, 0);
  bottom.Measured(invalid, 0);
  refresh();
  Check(!invalid.fillsEdge && Near(p.One(780).y1, 780), "a missing readback supplies no evidence");

  std::vector<uint8_t> samples(1080 * Bars::BANDS * 4, 0);
  const auto measure = [&](double t)
  {
    bottom.Measured(Bars::Analyse(samples.data(), 1080, 1, 1080, 0), t);
    top.Measured(Bars::Analyse(samples.data(), 1080, 1, 1080, 0, true), t);
    refresh();
  };
  measure(1);
  Check(Near(p.One(780).y1, 780), "a dark first frame does not establish the picture");
  for (size_t n = 0; n < samples.size(); n += 4)
    samples[n] = 220;
  measure(2);
  Check(top.Now().fillsEdge && bottom.Now().fillsEdge && Near(p.One(780).y2, 850),
        "a bright picture reaches both edges without changing the bar size");
  Check(top.Now().rows == 0 && !top.Now().how && bottom.Now().rows == 0 && !bottom.Now().how,
        "full height evidence leaves existing bar reporting alone");
  std::fill(samples.begin(), samples.begin() + 4 * Bars::BANDS * 4, 0);
  std::fill(samples.end() - 4 * Bars::BANDS * 4, samples.end(), 0);
  measure(2.5);
  Check(Near(p.One(780).y2, 850), "four dark rows at an edge are too few to be a bar");
  std::fill(samples.begin(), samples.end(), 0);
  measure(3);
  Check(Near(p.One(780).y2, 850), "a fade keeps an established picture");
  std::fill(samples.begin() + 138 * Bars::BANDS * 4, samples.end() - 138 * Bars::BANDS * 4, 200);
  measure(4);
  Check(!top.Now().fillsEdge && !bottom.Now().fillsEdge && Near(p.One(780).y1, 780),
        "a possible new bar invalidates a full edge while it is being confirmed");
  measure(5);
  Check(Near(p.One(780).y1, 780), "two observations cannot confirm new bars");
  measure(6);
  Check(top.Now().rows == 138 && bottom.Now().rows == 138 &&
            Near(p.One(780).y2, 850) && Near(p.One(970).y1, 970),
        "the confirmed area separates picture and bars");
  std::fill(samples.begin(), samples.end(), 200);
  measure(7);
  Check(top.Now().fillsEdge && bottom.Now().fillsEdge && Near(p.One(970).y2, 850),
        "a bright expansion to full height reaches the selector immediately");
  top.Reset();
  bottom.Reset();
  refresh();
  Check(Near(p.One(780).y1, 780), "a new stream inherits no confirmed area");
  bottom.L5(1080, 138);
  refresh();
  Check(Near(p.One(780).y1, 780), "one edge cannot prove full containment");
  p.m_bitmapWhen = 2;
  Check(Near(p.One(970).y2, 850) && Near(p.One(30).y1, 30),
        "one known edge proves a crossing on that side alone");
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, false, false, {720, 92, Bars::HOW_L5});
  Check(Near(p.One(970).y1, 970), "inconsistent source dimensions do not authorize a move");
  p.SetSubtitleBars(false, {1080, 570, Bars::HOW_L5}, false, false, {1080, 560, Bars::HOW_L5});
  Check(Near(p.One(970).y1, 970), "crossed picture boundaries do not authorize a move");
  p.SetSubtitleBars(false, {}, false, false, {});
  p.m_rs = CRect(0, 0, 1920, 804);
  p.m_rd = CRect(0, 138, 1920, 942);
  Check(Near(p.One(970).y2, 850) && Near(p.One(30).y1, 53),
        "outside the drawn video is known even before measuring its content");
  p.m_bitmapWhen = 1;
  Check(Near(p.One(780).y1, 780), "letterboxing alone cannot rule out bars in the video");
}

void Groups()
{
  Picture p;
  Options(p, 2);
  p.Line(908);
  p.Line(740);
  const auto crossed = p.Draw();
  Check(crossed.size() == 2 && Near(crossed[0].y2, 850) && Near(crossed[1].y1, 634),
        "a partial crossing moves all objects in a block in their original order");
  p.m_bitmapWhen = 1;
  const auto left = p.Draw();
  Check(left.size() == 2 && Near(left[0].y1, 908) && Near(left[1].y1, 740),
        "no part of a crossing block moves under the inside condition");
  p.m_buffers[0].clear();
  p.Line(40);
  p.Line(516);
  p.Line(750);
  p.Line(974);
  p.m_subtitlePosition = 1027;
  const auto inside = p.Draw();
  Check(inside.size() == 4 && Near(inside[0].y1, 40) && Near(inside[1].y1, 516) &&
            inside[2].y1 >= inside[1].y2 && inside[2].y2 <= inside[3].y1 &&
            !Near(inside[2].y1, 750) && Near(inside[3].y1, 974),
        "inside dialogue cannot cross a fixed title or the lower line in the bar");
  p.m_bitmapWhen = 2;
  p.m_subtitlePosition = 711;
  const auto outside = p.Draw();
  Check(outside.size() == 4 && Near(outside[0].y1, 53) && Near(outside[1].y1, 516) &&
            Near(outside[2].y1, 750) && outside[3].y1 >= outside[2].y2 &&
            !Near(outside[3].y1, 974),
        "outside moves the sign and lower line around two different obstacles");
  p.m_buffers[0].clear();
  p.m_bitmapWhen = 1;
  p.m_subtitlePosition = 420;
  p.Line(398);
  p.Line(558);
  p.Line(788);
  const auto fixed = p.Draw();
  Check(fixed.size() == 3 && Near(fixed[0].y1, 398) && Near(fixed[1].y1, 558) &&
            fixed[2].y1 >= fixed[1].y2 && !Near(fixed[2].y1, 788),
        "a multi-object title across the center is stationary and protects its full height");
  p.m_buffers[0].clear();
  p.m_subtitlePosition = 970;
  p.Line(562);
  p.Line(824);
  p.m_bitmapZoomPerc = 150;
  const auto zoom = p.Draw();
  Check(zoom.size() == 2 && Near(zoom[0].y1, 538) && Near(zoom[0].y2, 610) &&
            Near(zoom[1].y2, 970),
        "a title crossing the center only after zoom becomes fixed");
  p.m_bitmapZoomPerc = 100;
  const auto restored = p.Draw();
  Check(restored.size() == 2 && Near(restored[0].y2, 900.4f) && Near(restored[1].y2, 970),
        "changing zoom restores two separately stacked lines");
  p.m_buffers[0].clear();
  for (int y : {10, 204, 398, 592, 786, 980})
    p.Line(y, 12);
  const auto many = p.Draw();
  bool ordered = many.size() == 6;
  for (size_t n = 1; n < many.size(); ++n)
    ordered &= many[n - 1].y2 <= many[n].y1;
  Check(ordered && Near(many[0].y1, 10) && Near(many[5].y1, 980) && Near(many[1].y1, 53) &&
            !Near(many[4].y1, 786),
        "six groups retain the unselected ends and the indices of every object");
}

void MixedObjects()
{
  Picture p;
  Options(p, 2);
  p.Line(962);
  p.Line(43);
  const auto reversed = p.Draw();
  Check(reversed.size() == 2 && Near(reversed[0].y2, 850) && Near(reversed[1].y1, 53),
        "two objects in reverse order keep their original indices");
  p.m_buffers[0].clear();
  for (int y : {980, 10, 398, 204, 592, 786})
  {
    p.Line(410)->m_isBitmapSubtitle = false;
    p.Line(y, 12);
  }
  const auto mixed = p.Draw();
  bool intact = mixed.size() == 12;
  for (size_t i = 0; i < mixed.size(); i += 2)
    intact &= Near(mixed[i].y1, 410);
  Check(intact && Near(mixed[1].y2, 850) && Near(mixed[3].y1, 53) && Near(mixed[5].y1, 398) &&
            Near(mixed[7].y1, 204) && Near(mixed[9].y1, 592) && Near(mixed[11].y1, 786),
        "other overlays between six bitmaps retain their own positions");
  p.m_buffers[0].clear();
  p.SetSubtitleBars(false, {}, false, false, {});
  p.m_rd = CRect(0, -180, 1920, 1260);
  const auto zoomed = p.One(30);
  Check(zoomed.y1 < 0, "the edge of a zoomed view is not evidence of a bar");
  p.m_rd = p.m_rv;
  p.SetSubtitleBars(false, {1080, 138, nullptr}, false, false, {1080, 138, nullptr});
  Check(Near(p.One(970).y1, 970), "row counts without an identified source stay unconfirmed");
  p.m_bitmapWhen = 1;
  p.SetSubtitleBars(false, {1080, 0, nullptr, true}, false, false, {1080, 0, nullptr, true});
  Check(Near(p.One(46).y1, 53) && Near(p.One(969).y2, 850),
        "a confirmed full picture includes both outer rows");
}

void OtherModes()
{
  Picture p;
  Options(p, 1);
  p.m_subtitleAlign = Align::MANUAL;
  p.m_subtitlePosition = 812;
  Check(Near(p.One(780).y2, 812) && Near(p.One(970).y1, 970),
        "the manual baseline applies only to matching lines");
  p.m_subtitleAlign = Align::TOP_INSIDE;
  Check(Near(p.One(780).y1, 53) && Near(p.One(970).y1, 970),
        "the selected top position stays independent of bar anchoring");
  p.m_subtitleAlign = Align::BOTTOM_OUTSIDE;
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, true, false, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(780).y1, 780), "a disc menu suppresses conditional placement");
  Options(p, 1);
  p.m_stereomode = "left_right";
  Check(Near(p.One(780).y1, 780), "no 2D area is imposed on a stereoscopic pair");
  p.m_stereomode = "mono";
  Check(Near(p.One(780).y2, 850), "a normal mono picture allows a confirmed area");
  p.m_stereomode.clear();
  p.SetSubtitleBars(true, {1080, 138, Bars::HOW_L5}, false, true, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(970).y2, 921), "the explicit bar request keeps priority on excluded dialogue");
  p.m_subtitlePosition = 1027;
  Check(Near(p.One(780).y2, 921), "inside placement keeps selected dialogue clear of the bar");
  p.SetSubtitleBars(true, {1080, 138, Bars::HOW_L5}, false, false, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(780).y2, 1035), "a line in the lower bar cannot be moved a second time");
  p.SetSubtitleBars(false, {}, false, false, {});
  p.m_bitmapsInView = true;
  p.m_rv = CRect(0, 140, 1920, 940);
  Check(Near(p.One(970).y2, 940), "a projector can still keep excluded dialogue in view");
  Picture g;
  Options(g, 1);
  const auto graphic = g.One(250, 468);
  Check(Near(graphic.y1, 250) && Near(g.One(780).y1, 780),
        "the conditional feature never reclassifies a graphic stream");
  g.m_buffers[0].clear();
  g.Line(780)->m_subtitleStream = 2;
  Check(Near(g.Draw().at(0).y2, 850), "the next subtitle stream is classified on its own");
  display.hdr = true;
  Check(Near(g.One(780, 48, 20).y2, 850),
        "the HDR pass uses the same visible content bounds");
}


void Anchors()
{
  Picture p;
  Check(p.m_bitmapEdge == 0, "a new profile uses the ordinary bitmap position");
  Options(p, 0);
  p.m_subtitlePosition = 1027;
  p.m_bitmapEdge = 1;
  Check(Near(p.One(42).y1, 191) && Near(p.One(840).y2, 889),
        "the inner anchors leave the vertical margin beside both edges");
  p.m_bitmapEdge = 2;
  Check(Near(p.One(42).y2, 85) && Near(p.One(840).y1, 995),
        "the outer anchors start in the room beside both edges");
  Check(Near(p.One(42, 48, 20).y2, 85) && Near(p.One(840, 48, 20).y1, 995),
        "transparent pixels do not consume the margin outside the picture");
  Check(Near(p.One(840, 85).y1, 995) && Near(p.One(840, 86).y2, 1027),
        "one more row than fits under the picture falls back to normal");
  Check(Near(p.One(42, 85).y2, 85) && Near(p.One(42, 86).y1, 53),
        "one more row than fits above the picture falls back to normal");
  p.m_bitmapWhen = 1;
  Check(Near(p.One(894).y1, 995) && Near(p.One(895).y1, 895) && Near(p.One(954).y1, 954),
        "moving only the lines inside leaves crossings and outside lines at their authored rows");
  p.m_bitmapWhen = 2;
  p.m_bitmapEdge = 1;
  Check(Near(p.One(894).y1, 894) && Near(p.One(895).y2, 889) && Near(p.One(954).y2, 889),
        "a partial crossing permits the inside anchor under the outside condition");
  p.m_bitmapWhen = 0;
  p.m_subtitlePosition = 1017;
  Check(Near(p.One(840).y2, 879) && Near(p.One(42).y1, 191),
        "a saved move up changes only the bottom anchor");
  display.resolution.Overscan.top = 12;
  p.m_bitmapEdge = 2;
  p.m_subtitlePosition = 1050;
  Check(Near(p.One(840).y1, 1006), "the outer anchor keeps a move down and removes overscan once");
  p.m_subtitlePosition = 946;
  Check(Near(p.One(840).y2, 934), "a move out of the requested band returns to the ordinary baseline");
  display.resolution.Overscan.top = 0;
  p.m_subtitlePosition = 1027;
  p.m_bitmapZoomPerc = 200;
  Check(Near(p.One(840).y2, 1027), "a doubled subtitle too tall for the bar keeps its normal size");
  p.m_bitmapZoomPerc = 150;
  const auto zoom = p.One(840);
  Check(Near(zoom.y1, 995) && Near(zoom.Height(), 72),
        "a resized subtitle uses the space needed at its visible size");
  p.m_bitmapZoomPerc = 100;
  p.m_subtitleVerticalMargin = 0;
  p.m_subtitlePosition = 1080;
  Check(Near(p.One(42).y2, 135.84f) && Near(p.One(840).y1, 944.16f),
        "zero margin leaves just the safety gap next to the picture");
  p.m_subtitleAlign = Align::TOP_INSIDE;
  Check(Near(p.One(840).y2, 135.84f), "choosing the top can move dialogue above the picture");
}

void AnchorEvidence()
{
  Picture p;
  Options(p, 0);
  p.m_subtitlePosition = 1027;
  p.m_bitmapEdge = 2;
  p.SetSubtitleBars(false, {}, false, false, {});
  Check(Near(p.One(42).y1, 53) && Near(p.One(840).y2, 1027),
        "unknown edges keep both ordinary anchors");
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, false, false, {});
  Check(Near(p.One(42).y1, 53) && Near(p.One(840).y1, 995),
        "a known lower bar suffices only for the lower exterior");
  p.m_bitmapEdge = 1;
  Check(Near(p.One(42).y1, 53) && Near(p.One(840).y2, 1027),
        "one edge cannot bound the interior");
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, false, false,
                    {1080, 179, Bars::HOW_MEASURED});
  Check(Near(p.One(42).y1, 232) && Near(p.One(840).y2, 889),
        "asymmetric edges give independent inner anchors");
  p.m_bitmapEdge = 2;
  p.SetSubtitleBars(false, {1080, 540, Bars::HOW_L5}, false, false,
                    {1080, 541, Bars::HOW_MEASURED});
  Check(Near(p.One(42).y1, 53) && Near(p.One(840).y2, 1027),
        "inverted edges cannot grant space outside");
  p.SetSubtitleBars(false, {}, false, false, {});
  p.m_rs = CRect(0, 0, 1920, 804);
  p.m_rd = CRect(0, 138, 1920, 942);
  Check(Near(p.One(42).y2, 85) && Near(p.One(780).y1, 995),
        "both spaces outside the video are available before measuring its content");
  p.m_rd = CRect(0, -138, 1920, 1218);
  Check(Near(p.One(42).y1, 53) && Near(p.One(780).y2, 1027),
        "a video larger than the screen grants no outer space");
  p.m_rs = p.m_rd = p.m_rv;
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, true, false, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(840).y2, 1027), "the special anchor stops while a disc menu is open");
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, false, false, {1080, 138, Bars::HOW_L5});
  p.m_stereomode = "top_bottom";
  Check(Near(p.One(840).y2, 1027), "a stereoscopic pair keeps ordinary placement");
  p.m_stereomode = "mono";
  p.m_subtitleAlign = Align::MANUAL;
  Check(Near(p.One(840).y2, 1027), "a manual baseline takes precedence over the special anchor");
  p.m_subtitleAlign = Align::BOTTOM_OUTSIDE;
  p.SetSubtitleBars(true, {1080, 138, Bars::HOW_L5}, false, true, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(840).y2, 921), "an explicit inside bar instruction takes precedence");
  p.SetSubtitleBars(true, {1080, 138, Bars::HOW_L5}, false, false, {1080, 138, Bars::HOW_L5});
  Check(Near(p.One(840).y2, 1035), "an explicit lower bar instruction takes precedence");
  p.SetSubtitleBars(false, {1080, 138, Bars::HOW_L5}, false, false, {1080, 138, Bars::HOW_L5});
  p.m_bitmapEdge = 7;
  Check(Near(p.One(840).y2, 1027), "unknown edge values leave normal placement intact");
  p.m_bitmapEdge = 2;
  p.m_bitmapPosition = false;
  Check(Near(p.One(840).y1, 840), "the main switch disables both special anchors");
  p.m_bitmapPosition = true;
  p.m_bitmapsInView = true;
  p.m_rv = CRect(0, 140, 1920, 940);
  p.m_subtitlePosition = 747;
  Check(Near(p.One(840).y2, 887), "a projector band with no space keeps the ordinary baseline");
}

void AnchorGroups()
{
  Picture p;
  Options(p, 0);
  p.m_subtitlePosition = 1027;
  p.m_bitmapEdge = 2;
  p.Line(648, 12);
  p.Line(874, 12);
  const auto two = p.Draw();
  Check(two.size() == 2 && Near(two[0].y1, 995) && Near(two[1].y1, 1028.6f),
        "two groups with room keep their order and spacing below the picture");
  p.m_buffers[0].clear();
  p.Line(42, 12);
  p.Line(300, 12);
  const auto above = p.Draw();
  Check(above.size() == 2 && Near(above[0].y1, 39.4f) && Near(above[1].y2, 85),
        "two groups above the picture leave the same margin as one");
  p.m_buffers[0].clear();
  p.Line(874);
  p.Line(648);
  const auto large = p.Draw();
  Check(large.size() == 2 && Near(large[0].y2, 1027) && Near(large[1].y2, 957.4f),
        "a stack too tall for the lower bar falls back as a whole in original order");
  p.m_buffers[0].clear();
  p.Line(42);
  p.Line(516);
  p.Line(750);
  p.Line(974);
  p.m_bitmapWhen = 1;
  const auto normal = p.Draw();
  Check(normal.size() == 4 && Near(normal[0].y1, 42) && Near(normal[1].y1, 516) &&
            normal[2].y1 >= normal[1].y2 && normal[2].y2 <= normal[3].y1 &&
            Near(normal[3].y1, 974),
        "a fixed bottom line blocks the outer anchor without moving a sign or the center title");
  p.m_bitmapWhen = 2;
  p.m_bitmapEdge = 1;
  const auto fixed = p.Draw();
  Check(fixed.size() == 4 && Near(fixed[0].y1, 191) && Near(fixed[1].y1, 516) &&
            Near(fixed[2].y1, 750) && Near(fixed[3].y2, 889),
        "both outer lines can move inside around a fixed middle title and one unselected line");
  p.m_buffers[0].clear();
  p.Line(462);
  p.Line(552);
  p.Line(890);
  p.m_bitmapWhen = 1;
  p.m_bitmapEdge = 2;
  const auto center = p.Draw();
  Check(center.size() == 3 && Near(center[0].y1, 462) && Near(center[1].y1, 552) &&
            Near(center[2].y1, 995),
        "a multi-object title crossing the center stays put when another line moves outside");
}


void BoundsAndStreams()
{
  Picture p;
  p.Wide(Mode::POSITION);
  p.Line(200)->m_width = 0;
  p.Draw();
  Check(!p.m_subtitleArea, "an empty overlay alone does not set the area for depth measurement");
  p.Line(780);
  const auto sign = p.Line(54);
  const auto menu = p.Line(864);
  menu->m_isDiscMenu = true;
  menu->m_isBitmapSubtitle = false;
  p.Draw();
  Check(p.m_subtitleArea && Near(p.m_subtitleArea->y1, 54) && Near(p.m_subtitleArea->y2, 828),
        "depth uses the union of visible subtitles without empty overlays or menu buttons");
  sign->m_height = 0;
  p.Draw();
  Check(p.m_subtitleArea && Near(p.m_subtitleArea->y1, 780) && Near(p.m_subtitleArea->y2, 828),
        "a trailing empty overlay cannot expand a nonempty subtitle area");
  display.eye = RenderStereoView::RIGHT;
  p.One(50);
  Check(p.m_subtitleArea && Near(p.m_subtitleArea->y1, 780) && Near(p.m_subtitleArea->y2, 828),
        "the right eye does not replace the depth area of the left eye");
  display.eye = RenderStereoView::OFF;
  p.m_bitmapPosition = true;
  p.m_subtitlePosition = 1010;
  Check(Near(p.One(600, 360).y2, 1010) && Near(p.One(782).y2, 1010),
        "a bitmap exactly one third of the video remains eligible as text");
  Check(Near(p.One(600, 361).y1, 600) && Near(p.One(782).y1, 782),
        "a graphic stream cannot revert to movable text on a shorter frame");
  p.m_buffers[0].clear();
  p.Line(782)->m_subtitleStream = 2;
  Check(Near(p.Draw().at(0).y2, 1010), "a new stream starts fresh after an oversized graphic");
}
} // unnamed namespace

int main()
{
  Conditions();
  Edges();
  Evidence();
  Groups();
  MixedObjects();
  OtherModes();
  BoundsAndStreams();
  Anchors();
  AnchorEvidence();
  AnchorGroups();
  std::printf("CONDITION %s (%d failed)\n", failed ? "FAILED" : "PASSED", failed);
  return failed ? 1 : 0;
}
