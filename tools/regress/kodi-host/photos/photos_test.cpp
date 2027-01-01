// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// photos_test.cpp: the moving photos of a phone as Hades plays them: a Live Photo asked once, a picture of the internet
// left alone, the clips off, nothing of a clip or of the still of an HDR photo in the library, and the clip in SDR.
#include "world.h"

#include "MotionPhoto.h"
#include "cores/VideoPlayer/DVDCodecs/Video/DVPlaybackPolicy.h"

#include <atomic>

using namespace KODI;
using XFILE::CFile;

// ---- around the functions taken from the sources
constexpr int64_t HDR_PICTURE_BROWSING_MS = 3600000;
namespace KODI::PICTURES::HDRPICTURE
{
static std::string MakeStillFile(const std::string&, int64_t) { return "special://temp/hadesstill.mkv"; }
static void MarkFailed(const std::string&) {}
} // namespace KODI::PICTURES::HDRPICTURE
namespace KODI::VIDEO
{
static bool IsVideo(const CFileItem& i) { return URIUtils::HasExtension(i.GetPath(), ".mov|.mp4|.mkv"); }
} // namespace KODI::VIDEO
namespace KODI::VIDEO::UTILS
{
static bool GetNextPartFromBookmark(const CBookmark&) { return false; }
} // namespace KODI::VIDEO::UTILS
namespace KODI::MUSIC
{
static bool IsAudio(const CFileItem&) { return false; }
} // namespace KODI::MUSIC
using namespace KODI::VIDEO;
static bool IsDiscStub(const CFileItem& i) { return URIUtils::HasExtension(i.GetPath(), ".disc"); }
static bool IsVideoSlide(const CFileItem& i) { return IsVideo(i) || i.GetPath().find("hdr") != std::string::npos; }
static bool IsPartlyTimedDiscStack(const CFileItem&, const std::shared_ptr<CApplicationStackHelper>&) { return false; }
static void UpdateStackAndItem(const CFileItem&, CFileItem&, CBookmark&, const std::shared_ptr<CApplicationStackHelper>&) {}
static bool WithinPercentOfEnd(const CBookmark& b, float p)
{
  return b.timeInSeconds > b.totalTimeInSeconds * (1 - p / 100);
}
static bool IsFinished(double t, double total) { return total > 0 && total - t <= 1; }
static bool UpdatePlayCount(const CFileItem&, const CBookmark& b, bool) { return b.timeInSeconds < 0; }
struct CApplicationPlayerCallback
{
  void OnPlayerCloseFile(const CFileItem& file, const CBookmark& bookmarkParam);
};
struct CGUIWindowSlideShow
{
  bool PlayVideo();
  bool PlayMotion();
  void VideoStopped();
  int redraws{0};
  void MarkDirtyRegion() { ++redraws; }
  CFileItemPtr GetCurrentSlide() const { return m_slides.at(m_iCurrentSlide); }
  bool m_openingVideo{false};
  std::string m_videoPath;
  void EndMotion() { m_bPlayingMotion = m_bPlayingVideo = false; }
  std::string GetMotionClip(const CFileItem& i) const { return i.GetProperty("motionclip").asString(); }
  std::vector<CFileItemPtr> m_slides;
  int m_iCurrentSlide{0}, m_iVideoSlide{-1};
  bool m_bPlayingVideo{false}, m_bPlayingMotion{false}, m_bSlideShow{false}, m_bPause{false};
  std::string m_motionClip;
};
static std::atomic<int> g_dvOutputChoice{0};
static std::atomic<bool> g_dvChoiceKept{false};
#include "taken.inc"

namespace
{
const std::string FOLDER = "special://temp/phone/";
// Apple's maker note, with the content identifier that a Live Photo has (Kodi's test has the same)
const std::string LIVE = "\xFF\xD8" + std::string("Apple iOS\0\0\x01MM\0\x01", 16) +
                         std::string("\0\x11\0\x02\0\0\0\x25\0\0\0\x20", 12);
void Write(const std::string& path, const std::string& bytes)
{
  CFile f;
  ASSERT_TRUE(f.OpenForWrite(path, true));
  f.Write(bytes.data(), bytes.size());
}
class Photos : public ::testing::Test
{
protected:
  void SetUp() override
  {
    XFILE::CDirectory::RemoveRecursive(FOLDER);
    XFILE::CDirectory::Create(FOLDER);
    CFile::opened.clear();
    CFile::broken.clear();
    CSettings::motion = true;
    CGUIDialogBusy::cancelAfter = -1;
    CSaveFileState::kept.clear();
    KODI::HOME::g_leftOff.clear();
    g_application = {};
    g_dvOutputChoice = 0;
    g_dvChoiceKept = false;
  }
  // a folder with the photo and the video of a name, as it is listed
  CFileItemList Folder(const std::string& name, int64_t size = 1000, const std::string& date = "2026-12-01 10:00:00")
  {
    CFileItemList items;
    items.Add(std::make_shared<CFileItem>(FOLDER + name + ".jpg", false));
    items[0]->size = size;
    items[0]->date.date = date;
    items.Add(std::make_shared<CFileItem>(FOLDER + name + ".mov", false));
    return items;
  }
};
int Grouped(CFileItemList items)
{
  PICTURE::GroupLivePhotos(items);
  return 2 - items.Size();
}
} // namespace

TEST_F(Photos, IsAskedOnceWhileItDoesNotChange)
{
  Write(FOLDER + "once.jpg", LIVE);
  EXPECT_EQ(Grouped(Folder("once")), 1);
  EXPECT_EQ(CFile::opened.size(), 1u);
  EXPECT_EQ(Grouped(Folder("once")), 1);
  EXPECT_EQ(CFile::opened.size(), 1u) << "opened again on the way back to its folder";
  // (a plain photo too)
  Write(FOLDER + "plain.jpg", "\xFF\xD8 a photo with a film of the same name");
  EXPECT_EQ(Grouped(Folder("plain")), 0);
  EXPECT_EQ(Grouped(Folder("plain")), 0);
  EXPECT_EQ(CFile::opened.size(), 2u);
}

TEST_F(Photos, IsAskedAgainWhenItChanges)
{
  Write(FOLDER + "change.jpg", "\xFF\xD8 a photo with a film of the same name");
  EXPECT_EQ(Grouped(Folder("change", 1000)), 0);
  Write(FOLDER + "change.jpg", LIVE);
  EXPECT_EQ(Grouped(Folder("change", 2000)), 1);
  EXPECT_EQ(Grouped(Folder("change", 2000, "2026-12-02 10:00:00")), 1);
  EXPECT_EQ(CFile::opened.size(), 3u);
}

TEST_F(Photos, IsAskedAgainWhenTheListingSaysNothingOfIt)
{
  Write(FOLDER + "bare.jpg", "\xFF\xD8 a photo with a film of the same name");
  EXPECT_EQ(Grouped(Folder("bare", 0, "")), 0);
  Write(FOLDER + "bare.jpg", LIVE);
  EXPECT_EQ(Grouped(Folder("bare", 0, "")), 1);
}

TEST_F(Photos, IsAskedAgainWhenItCouldNotBeRead)
{
  Write(FOLDER + "broken.jpg", LIVE);
  CFile::broken.insert(FOLDER + "broken.jpg");
  EXPECT_EQ(Grouped(Folder("broken")), 0);
  CFile::broken.clear();
  EXPECT_EQ(Grouped(Folder("broken")), 1);
}

TEST_F(Photos, IsAskedAgainWhenTheUserCancelled)
{
  Write(FOLDER + "cancelled.jpg", LIVE);
  CGUIDialogBusy::cancelAfter = 0;
  EXPECT_EQ(Grouped(Folder("cancelled")), 0);
  CGUIDialogBusy::cancelAfter = -1;
  EXPECT_EQ(Grouped(Folder("cancelled")), 1);
}

TEST_F(Photos, TheClipsCanBeOff)
{
  Write(FOLDER + "off.jpg", LIVE);
  CSettings::motion = false;
  EXPECT_EQ(Grouped(Folder("off")), 0);
  EXPECT_EQ(PICTURE::ExtractMotionPhotoClip(FOLDER + "off.jpg"), "");
  EXPECT_TRUE(CFile::opened.empty());
}

TEST_F(Photos, APictureOfTheInternetIsNotAskedForTwice)
{
  EXPECT_EQ(PICTURE::ExtractMotionPhotoClip("https://example.org/picture.jpg"), "");
  EXPECT_TRUE(CFile::opened.empty());
}

TEST_F(Photos, NothingOfAPhotoStaysInTheLibrary)
{
  CGUIWindowSlideShow show;
  CApplicationPlayerCallback callback;
  // a moving photo, an HDR photo and a video
  show.m_slides = {std::make_shared<CFileItem>(FOLDER + "photo.jpg", false),
                   std::make_shared<CFileItem>(FOLDER + "hdr.jpg", false),
                   std::make_shared<CFileItem>(FOLDER + "film.mp4", false)};
  show.m_slides[0]->SetProperty("motionclip", std::string("special://temp/motionphotos/00000001-9.mp4"));
  ASSERT_TRUE(show.PlayMotion());
  EXPECT_TRUE(g_application.windowed);
  show.m_iCurrentSlide = 1;
  ASSERT_TRUE(show.PlayVideo());
  show.m_iCurrentSlide = 2;
  ASSERT_TRUE(show.PlayVideo());
  ASSERT_EQ(g_application.played.size(), 3u);
  EXPECT_EQ(g_application.played[1].GetPath(), "special://temp/hadesstill.mkv");
  for (const CFileItem& played : g_application.played)
    callback.OnPlayerCloseFile(played, {3.0, 3.0});
  EXPECT_EQ(CSaveFileState::kept, std::vector<std::string>{FOLDER + "film.mp4"});
}

// A scene that repeats while its picture is set does not move where the film was left
TEST_F(Photos, ASceneLeavesTheFilmWhereItWas)
{
  CApplicationPlayerCallback callback;
  CFileItem film(FOLDER + "film.mp4", false);
  callback.OnPlayerCloseFile(film, {3.0, 3.0});
  ASSERT_EQ(CSaveFileState::kept.size(), 1u);
  EXPECT_EQ(KODI::HOME::g_leftOff.size(), 1u);
  film.SetProperty("test.scene", true);
  callback.OnPlayerCloseFile(film, {3.0, 3.0});
  EXPECT_EQ(CSaveFileState::kept.size(), 1u);
  EXPECT_EQ(KODI::HOME::g_leftOff.size(), 1u);
}

TEST_F(Photos, TheClipGoesOutAsItsPhotoDoes)
{
  CGUIWindowSlideShow show;
  show.m_slides = {std::make_shared<CFileItem>(FOLDER + "photo.jpg", false),
                   std::make_shared<CFileItem>(FOLDER + "hdr.jpg", false)};
  show.m_slides[0]->SetProperty("motionclip", FOLDER + "photo.mov");
  ASSERT_TRUE(show.PlayMotion());
  show.m_iCurrentSlide = 1;
  ASSERT_TRUE(show.PlayVideo());
  EXPECT_TRUE(g_application.played[0].GetProperty(PICTURE::PLAY_AS_SDR).asBoolean());
  EXPECT_FALSE(g_application.played[1].GetProperty(PICTURE::PLAY_AS_SDR).asBoolean()) << "the HDR photo";
  DVBRIDGE::PlayFileAsSdr();
  EXPECT_EQ(g_dvOutputChoice, static_cast<int>(DVBRIDGE::OutputChoice::SDR));
  EXPECT_TRUE(g_dvChoiceKept) << "not looked at when the video stream opens";
  for (const auto source : {DVBRIDGE::ChoiceSource::HDR10, DVBRIDGE::ChoiceSource::HDR10PLUS, DVBRIDGE::ChoiceSource::HLG,
                            DVBRIDGE::ChoiceSource::DOLBY_VISION})
    EXPECT_TRUE(DVBRIDGE::KeptChoiceHolds(DVBRIDGE::OutputChoice::SDR, source, 8, 4)) << static_cast<int>(source);
  EXPECT_FALSE(DVBRIDGE::KeptChoiceHolds(DVBRIDGE::OutputChoice::SDR, DVBRIDGE::ChoiceSource::NONE, 0, 0));
}

TEST_F(Photos, ReturningFromVideoRequestsAnotherFrame)
{
  for (int path = 0; path < 3; ++path)
  {
    SCOPED_TRACE(path);
    CGUIWindowSlideShow show;
    show.m_slides.push_back(std::make_shared<CFileItem>(FOLDER + "short.mp4", false));
    g_application.opens = path != 0;
    g_application.cancelled = path == 1;
    EXPECT_EQ(path != 0, show.PlayVideo());
    if (path == 2)
    {
      ASSERT_TRUE(show.m_bPlayingVideo);
      show.redraws = 0;
      show.VideoStopped();
    }
    EXPECT_FALSE(show.m_bPlayingVideo);
    EXPECT_EQ(0, show.m_iVideoSlide);
    EXPECT_EQ(1, show.redraws);
  }
}

int main(int argc, char** argv)
{
  const char* tmp = getenv("TMPDIR");
  std::string folder = std::string(tmp ? tmp : "/tmp") + "/hades-photos-XXXXXX";
  if (!mkdtemp(folder.data()))
    return 1;
  CSpecialProtocol::root = folder;
  ::testing::InitGoogleTest(&argc, argv);
  const int result = RUN_ALL_TESTS();
  fs::remove_all(folder);
  return result;
}
