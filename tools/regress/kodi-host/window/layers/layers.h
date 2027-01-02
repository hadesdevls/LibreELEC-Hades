// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
int main()
{
  int ok = 0, errors = 0;
  auto expect = [&](const std::string& name, const std::string& actual, const std::string& wanted)
  {
    const bool matches = actual == wanted;
    if (matches)
      ++ok;
    else
      ++errors;
    std::cout << (matches ? "ok: " : "FAIL: ") << name << '\n';
    if (!matches)
      std::cerr << "  got " << actual << ", wanted " << wanted << '\n';
  };
  const std::string clear = "//P7";
  {
    Screen w;
    w.NewVideo();
    expect("initial", w.Publish(), clear);
    w.m_dvConvertBridge = nullptr;
    expect("no-bridge", w.Publish(), clear);
    w.Output(true, false, false, true, false);
    expect("native-fel", w.Publish(), "native/FEL/FEL");
    w.Output(false, false, false, false, true);
    expect("native-without-residual", w.Publish(), "native/FELGAP/FEL");
    w.Output(false, true, false, false, false);
    expect("native-decoded-mel", w.Publish(), "native/MEL/MEL");
    w.Output(false, true, true, false, false);
    expect("native-skipped-mel", w.Publish(), "native/MELSKIP/MEL");
    w.Output(false, false, false, false, false);
    expect("native-bl", w.Publish(), "native/BL/P7");
  }
  using Path = CDVBridgeGLES::ConversionPath;
  for (bool sdr : {false, true})
  {
    const std::string mode = sdr ? "sdr" : "hdr10";
    auto key = [&](const std::string& what) { return mode + "-" + what; };
    Screen w;
    w.NewVideo();
    w.Rebuild(true, false, false, true, false, sdr);
    expect(key("fel"), w.Publish(), mode + "/FEL/FEL");
    expect(key("expire"), w.Publish(1000ms), clear);
    w.Rebuild(false, false, false, false, true, sdr);
    expect(key("gap"), w.Publish(), mode + "/FELGAP/FEL");
    w.Rebuild(true, true, false, false, false, sdr);
    expect(key("decoded-mel"), w.Publish(), mode + "/MEL/MEL");
    w.Rebuild(false, false, true, false, false, sdr);
    expect(key("skipped-mel"), w.Publish(), mode + "/MELSKIP/MEL");
    w.Rebuild(false, false, false, false, false, sdr);
    expect(key("base"), w.Publish(), mode + "/BL/P7");
    w.Rebuild(true, false, false, true, false, sdr);
    w.layer.m_convertDrawn = false;
    if (!w.layer.Copy(true))
      return 2;
    expect(key("repeat-before-seek"), w.Publish(999ms), mode + "/FEL/FEL");
    if (w.layer.Copy(false))
      return 2;
    w.CopyFailed();
    expect(key("failed-repeat"), w.Publish(), clear);
    if (!w.layer.Copy(true))
      return 2;
    w.m_dvConvertShown = w.stamp;
    w.m_conversionCopied = true;
    expect(key("recovered-repeat"), w.Publish(), mode + "/FEL/FEL");
    w.DiscardConvertedPicture();
    expect(key("after-seek"), w.Publish(), clear);
    if (w.layer.Copy(true))
      return 2;
    w.Rebuild(false, false, true, false, false, sdr);
    expect(key("rebuilt-after-seek"), w.Publish(), mode + "/MELSKIP/MEL");
    // (3.0) A picture that was drawn into the window itself is said as one that was copied, but nothing of it is left:
    // not for the next one when that one is not made, nor for another window or another place.
    w.Rebuild(true, false, false, true, false, sdr);
    w.layer.m_convertAtOnce = true;
    for (const auto& [name, framebuffer, shift] :
         {std::tuple{"at-once-other-window", 7u, 0}, std::tuple{"at-once-moved", 0u, 960}})
    {
      if (w.layer.Copy(true, framebuffer, shift))
        w.m_dvConvertShown = w.stamp;
      else
        w.CopyFailed();
      expect(key(name), w.Publish(), clear);
    }
    w.Rebuild(true, false, false, true, false, sdr);
    expect(key("at-once"), w.Publish(), mode + "/FEL/FEL");
    w.layer.m_convertDrawn = false;
    if (w.layer.Copy(true))
      w.m_dvConvertShown = w.stamp;
    else
      w.CopyFailed();
    expect(key("at-once-next-not-made"), w.Publish(), clear);
    w.layer.m_convertAtOnce = false;
    w.Rebuild(false, false, true, false, false, sdr);
    w.ClearConversionInfo();
    expect(key("kodi-base"), w.Publish(), clear);
    w.stamp = Clock::time_point{100ms};
    w.Rebuild(true, false, false, true, false, sdr);
    w.ClearConversionInfo();
    expect(key("fallback-before-one-second"), w.Publish(), clear);
    w.stamp = Clock::time_point{100s};
    w.Rebuild(true, false, false, true, false, sdr);
    w.layer.Rebuild(g_cm40Video.load(), false, false, true, false, false, sdr);
    expect(key("prepared-before-copy"), w.Publish(), clear);
    w.Rebuild(false, false, true, false, false, sdr, false);
    expect(key("copy-failure"), w.Publish(), clear);
    w.Rebuild(true, false, false, true, false, sdr);
    w.layer.RequestConversion(g_cm40Video.load(), Path::MAPPED);
    expect(key("new-path-before-copy"), w.Publish(), clear);
    for (Path p : {Path::MAPPED, Path::UPSCALED_PQ, Path::UPSCALED_HLG,
                   Path::UPSCALED_SDR_709, Path::UPSCALED_SDR_2020})
    {
      w.Rebuild(true, false, false, true, false, sdr);
      w.layer.Map(g_cm40Video.load(), p);
      if (!w.layer.Copy(true))
        return 2;
      expect(key("plain-path-") + std::to_string(static_cast<int>(p)), w.Publish(), clear);
    }
    w.Rebuild(false, false, true, false, false, sdr);
    const auto old = g_cm40Video.load();
    w.NewVideo();
    expect(key("another-movie"), w.Publish(), clear);
    w.Rebuild(true, false, false, true, false, sdr, true, old);
    expect(key("late-copy"), w.Publish(), clear);
    w.Rebuild(false, false, false, false, true, sdr);
    expect(key("new-movie"), w.Publish(), mode + "/FELGAP/FEL");
    w.m_dvSignalling = true;
    w.m_outputHandover.tunnel = true;
    expect(key("tunnel"), w.Publish(), clear);
    // (3.1.1) drawn into the window over the tunnel: converted, as into the window of the ordinary output
    w.m_tunnelWindow = true;
    expect(key("tunnel-window"), w.Publish(), mode + "/FELGAP/FEL");
    w.m_tunnelWindow = false;
    w.m_outputHandover.tunnel = false;
    w.Output(false, true, true, false, false);
    expect(key("native-wins"), w.Publish(), "native/MELSKIP/MEL");
  }
  if (ok + errors != 69)
    return 2;
  std::cout << "PICTURE LAYERS " << (errors ? "FAILED" : "PASSED")
            << " (" << errors << " failed)\n";
  return errors ? 1 : 0;
}
