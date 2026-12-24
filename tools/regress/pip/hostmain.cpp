/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

/* Kodi, whole, with a window and a sound card made of memory, to measure what it shows and plays. It is
 * xbmc/platform/posix/main.cpp with two things more: a window system named "host" (a 1280x720 surface of
 * EGL that no one sees, drawn by the software renderer of the host) and an audio sink named "BENCH". Nothing
 * of the player is replaced.
 *
 * HADES_BENCH    folder for what is written:
 *   frames.txt   a line for each picture presented: time (ns), a hash of the picture, and for each probe the
 *                16 values of its squares
 *   audio.f32    what the sink was given, interleaved; audio.txt: its format and the time of each piece
 *   NAME.ppm     the screen, each time the file NAME.want is there
 * HADES_PROBES   "x,y,size x,y,size ...": rows of 16 squares whose middles are read of each picture
 * HADES_FPS      the refresh rate of the window (24000/1001 by default)
 * HADES_RAW      1: the sink takes AC-3 and E-AC-3 as they are */

#include "ServiceBroker.h"
#include "application/AppEnvironment.h"
#include "application/AppParamParser.h"
#include "application/AppParams.h"
#include "cores/AudioEngine/AESinkFactory.h"
#include "cores/AudioEngine/Interfaces/AESink.h"
#include "cores/AudioEngine/Utils/AEDeviceInfo.h"
#include "cores/AudioEngine/Utils/AEUtil.h"
#include "cores/RetroPlayer/process/gbm/RPProcessInfoGbm.h"
#include "cores/VideoPlayer/DVDCodecs/DVDFactoryCodec.h"
#include "cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.h"
#include "cores/VideoPlayer/VideoRenderers/RenderFactory.h"
#include "guilib/DispResource.h"
#include "platform/linux/AppParamParserLinux.h"
#include "platform/posix/PlatformPosix.h"
#include "platform/xbmc.h"
#include "rendering/gles/RenderSystemGLES.h"
#include "rendering/gles/ScreenshotSurfaceGLES.h"
#include "settings/DisplaySettings.h"
#include "utils/log.h"
#include "windowing/GraphicContext.h"
#include "windowing/WinSystem.h"
#include "windowing/WindowSystemFactory.h"

#include <algorithm>
#include <chrono>
#include <clocale>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <unistd.h>

namespace
{
constexpr int W{1280};
constexpr int H{720};

std::string Folder()
{
  const char* f{std::getenv("HADES_BENCH")};
  return f ? f : "/tmp";
}

long long Now()
{
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

double Fps()
{
  const char* f{std::getenv("HADES_FPS")};
  return f ? std::atof(f) : 24000.0 / 1001.0;
}

struct Probe
{
  int x, y, size;
};

class CWinSystemHost : public CWinSystemBase, public CRenderSystemGLES
{
public:
  static std::unique_ptr<CWinSystemBase> Create() { return std::make_unique<CWinSystemHost>(); }
  const std::string GetName() override { return "host"; }
  CRenderSystemBase* GetRenderSystem() override { return this; }

  bool InitWindowSystem() override
  {
    VIDEOPLAYER::CRendererFactory::ClearRenderer();
    CDVDFactoryCodec::ClearHWAccels();
    CLinuxRendererGLES::Register();
    KODI::RETRO::CRPProcessInfoGbm::Register();
    CScreenshotSurfaceGLES::Register();

    if (const char* p{std::getenv("HADES_PROBES")})
    {
      Probe probe;
      int used{0};
      while (std::sscanf(p, " %d,%d,%d%n", &probe.x, &probe.y, &probe.size, &used) == 3)
      {
        m_probes.push_back(probe);
        p += used;
      }
    }
    m_frames = std::fopen((Folder() + "/frames.txt").c_str(), "w");

    const auto getDisplay{reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
        eglGetProcAddress("eglGetPlatformDisplayEXT"))};
    m_display = getDisplay ? getDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr)
                           : EGL_NO_DISPLAY;
    const EGLint config[]{EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
                          EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
                          EGL_DEPTH_SIZE, 16, EGL_STENCIL_SIZE, 8, EGL_NONE};
    const EGLint surface[]{EGL_WIDTH, W, EGL_HEIGHT, H, EGL_NONE};
    const EGLint context[]{EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLint n{0};
    EGLConfig chosen{};
    if (!eglInitialize(m_display, nullptr, nullptr) || !eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglChooseConfig(m_display, config, &chosen, 1, &n) || n < 1)
      return false;
    m_surface = eglCreatePbufferSurface(m_display, chosen, surface);
    m_context = eglCreateContext(m_display, chosen, EGL_NO_CONTEXT, context);
    if (!eglMakeCurrent(m_display, m_surface, m_surface, m_context))
      return false;
    return CWinSystemBase::InitWindowSystem();
  }

  bool DestroyWindowSystem() override
  {
    if (m_frames)
      std::fclose(m_frames);
    m_frames = nullptr;
    eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(m_display, m_context);
    eglDestroySurface(m_display, m_surface);
    eglTerminate(m_display);
    return true;
  }

  void UpdateResolutions() override
  {
    CWinSystemBase::UpdateResolutions();
    UpdateDesktopResolution(CDisplaySettings::GetInstance().GetResolutionInfo(RES_DESKTOP), "host", W, H,
                            static_cast<float>(Fps()), 0);
    CDisplaySettings::GetInstance().ClearCustomResolutions();
  }
  bool CreateNewWindow(const std::string&, bool fullScreen, RESOLUTION_INFO& res) override
  {
    return SetFullScreen(fullScreen, res, false);
  }
  bool ResizeWindow(int, int, int, int) override { return true; }
  bool SetFullScreen(bool, RESOLUTION_INFO&, bool) override
  {
    m_nWidth = W;
    m_nHeight = H;
    m_bWindowCreated = true;
    m_bFullScreen = true;
    m_fRefreshRate = static_cast<float>(Fps());
    CRenderSystemGLES::ResetRenderSystem(W, H);
    return true;
  }
  bool CanDoWindowed() override { return false; }
  bool HasCursor() override { return false; }
  bool UseLimitedColor() override { return false; }
  void Register(IDispResource* resource) override
  {
    std::unique_lock lock(m_lock);
    m_resources.push_back(resource);
  }
  void Unregister(IDispResource* resource) override
  {
    std::unique_lock lock(m_lock);
    std::erase(m_resources, resource);
  }

protected:
  void SetVSyncImpl(bool) override {}

  void PresentRenderImpl(bool rendered) override
  {
    if (rendered)
      Read();
    // the next vertical blank
    const auto period{std::chrono::nanoseconds(static_cast<long long>(1e9 / Fps()))};
    const auto now{std::chrono::steady_clock::now()};
    if (now > m_next + period)
      m_next = now;
    else
      std::this_thread::sleep_until(m_next);
    m_next += period;
  }

private:
  void Read()
  {
    const long long time{Now()};
    m_pixels.resize(static_cast<size_t>(W) * H * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, m_pixels.data());
    if (m_frames)
    {
      uint64_t hash{0xcbf29ce484222325ull};
      const auto* word{reinterpret_cast<const uint64_t*>(m_pixels.data())};
      for (size_t i = 0; i < m_pixels.size() / 8; ++i)
        hash = (hash ^ word[i]) * 0x9E3779B97F4A7C15ull, hash ^= hash >> 29;
      std::fprintf(m_frames, "%lld %016llx", time, static_cast<unsigned long long>(hash));
      for (const Probe& p : m_probes)
      {
        std::fprintf(m_frames, " |");
        for (int i = 0; i < 16; ++i)
        {
          const int x{p.x + p.size * i + p.size / 2};
          const int y{p.y + p.size / 2};
          std::fprintf(m_frames, " %d", m_pixels[(static_cast<size_t>(H - 1 - y) * W + x) * 4 + 1]);
        }
      }
      std::fprintf(m_frames, "\n");
      std::fflush(m_frames);
    }
    const std::string want{Folder() + "/shot.want"};
    if (FILE* f{std::fopen(want.c_str(), "r")})
    {
      char name[64]{};
      const bool read{std::fscanf(f, "%63s", name) == 1};
      std::fclose(f);
      unlink(want.c_str());
      if (FILE* out{read ? std::fopen((Folder() + "/" + name + ".ppm").c_str(), "wb") : nullptr})
      {
        std::fprintf(out, "P6\n%d %d\n255\n", W, H);
        for (int y = H - 1; y >= 0; --y)
          for (int x = 0; x < W; ++x)
            std::fwrite(&m_pixels[(static_cast<size_t>(y) * W + x) * 4], 1, 3, out);
        std::fclose(out);
      }
    }
  }

  EGLDisplay m_display{EGL_NO_DISPLAY};
  EGLSurface m_surface{EGL_NO_SURFACE};
  EGLContext m_context{EGL_NO_CONTEXT};
  std::mutex m_lock;
  std::vector<IDispResource*> m_resources;
  std::vector<Probe> m_probes;
  std::vector<uint8_t> m_pixels;
  FILE* m_frames{nullptr};
  std::chrono::steady_clock::time_point m_next{};
};

//! A sound card that plays in real time into a file
class CSinkBench : public IAESink
{
public:
  static void Enumerate(AEDeviceInfoList& list, bool)
  {
    CAEDeviceInfo info;
    info.m_deviceName = "bench";
    info.m_displayName = "bench";
    info.m_deviceType = std::getenv("HADES_RAW") ? AE_DEVTYPE_HDMI : AE_DEVTYPE_PCM;
    info.m_channels = CAEChannelInfo(AE_CH_LAYOUT_5_1);
    info.m_sampleRates = {48000, 192000};
    info.m_dataFormats = {AE_FMT_FLOAT};
    info.m_wantsIECPassthrough = true;
    if (std::getenv("HADES_RAW"))
    {
      info.m_dataFormats.push_back(AE_FMT_RAW);
      info.m_dataFormats.push_back(AE_FMT_S16NE);
      info.m_streamTypes = {CAEStreamInfo::STREAM_TYPE_AC3, CAEStreamInfo::STREAM_TYPE_EAC3};
    }
    list.push_back(info);
  }
  static std::unique_ptr<IAESink> Make(std::string& device, AEAudioFormat& format)
  {
    auto sink{std::make_unique<CSinkBench>()};
    return sink->Initialize(format, device) ? std::move(sink) : nullptr;
  }
  static void Register()
  {
    AE::AESinkRegEntry entry;
    entry.sinkName = "BENCH";
    entry.createFunc = Make;
    entry.enumerateFunc = Enumerate;
    AE::CAESinkFactory::ClearSinks();
    AE::CAESinkFactory::RegisterSink(entry);
  }

  ~CSinkBench() override { Deinitialize(); }
  const char* GetName() override { return "BENCH"; }
  bool Initialize(AEAudioFormat& format, std::string&) override
  {
    const bool raw{format.m_dataFormat == AE_FMT_RAW};
    format.m_dataFormat = raw ? AE_FMT_S16NE : AE_FMT_FLOAT;
    if (raw)
      format.m_channelLayout = CAEChannelInfo(AE_CH_LAYOUT_2_0);
    format.m_frames = format.m_sampleRate / 50;
    format.m_frameSize = format.m_channelLayout.Count() * (raw ? 2 : 4);
    m_format = format;
    m_sound = std::fopen((Folder() + "/audio.f32").c_str(), "ab");
    m_text = std::fopen((Folder() + "/audio.txt").c_str(), "a");
    std::fprintf(m_text, "open %lld %u Hz %u channels %s %s\n", Now(), format.m_sampleRate,
                 format.m_channelLayout.Count(), raw ? "raw" : "float",
                 static_cast<std::string>(format.m_channelLayout).c_str());
    m_level = 0;
    m_last = std::chrono::steady_clock::now();
    return true;
  }
  void Deinitialize() override
  {
    if (m_sound)
      std::fclose(m_sound);
    if (m_text)
      std::fclose(m_text);
    m_sound = m_text = nullptr;
  }
  double GetCacheTotal() override { return CACHE; }
  unsigned int AddPackets(uint8_t** data, unsigned int frames, unsigned int offset) override
  {
    Update();
    const double length{static_cast<double>(frames) / m_format.m_sampleRate};
    if (m_level + length > CACHE)
    {
      std::this_thread::sleep_for(std::chrono::duration<double>(m_level + length - CACHE));
      Update();
    }
    std::fprintf(m_text, "%lld %.6f %u\n", Now(), m_level, frames);
    m_level += length;
    std::fwrite(data[0] + static_cast<size_t>(offset) * m_format.m_frameSize, m_format.m_frameSize, frames,
                m_sound);
    return frames;
  }
  void GetDelay(AEDelayStatus& status) override
  {
    Update();
    status.SetDelay(m_level);
  }
  void Drain() override
  {
    Update();
    std::this_thread::sleep_for(std::chrono::duration<double>(m_level));
  }

private:
  static constexpr double CACHE{0.2};
  void Update()
  {
    const auto now{std::chrono::steady_clock::now()};
    m_level = std::max(0.0, m_level - std::chrono::duration<double>(now - m_last).count());
    m_last = now;
  }
  AEAudioFormat m_format{};
  FILE* m_sound{nullptr};
  FILE* m_text{nullptr};
  double m_level{0};
  std::chrono::steady_clock::time_point m_last{};
};

class CWinSystemHostWithSound : public CWinSystemHost
{
public:
  static std::unique_ptr<CWinSystemBase> Create() { return std::make_unique<CWinSystemHostWithSound>(); }
  bool InitWindowSystem() override
  {
    CSinkBench::Register();
    return CWinSystemHost::InitWindowSystem();
  }
};

extern "C" void Quit(int)
{
  CPlatformPosix::RequestQuit();
}
} // namespace

int main(int argc, char* argv[])
{
  struct sigaction handler{};
  handler.sa_handler = &Quit;
  handler.sa_flags = SA_RESTART;
  for (const int s : {SIGINT, SIGHUP, SIGTERM})
    sigaction(s, &handler, nullptr);
  setlocale(LC_NUMERIC, "C");

  KODI::WINDOWING::CWindowSystemFactory::RegisterWindowSystem(CWinSystemHostWithSound::Create, "host");
  CAppParamParserLinux parser;
  parser.Parse(argv, argc);
  parser.GetAppParams()->SetWindowing("host");
  CAppEnvironment::SetUp(parser.GetAppParams());
  const int status{XBMC_Run(true)};
  CAppEnvironment::TearDown();
  return status;
}
