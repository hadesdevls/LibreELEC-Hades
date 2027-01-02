#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-kodi-host.sh: the host tests of Kodi's headers and logic that Hades changed, each against the Kodi tree of
# REGRESS_KODI_REF (lib/regress.sh: rg_kodi), built with g++ and AddressSanitizer/UndefinedBehaviorSanitizer (and
# ThreadSanitizer where threads take part), and each in both directions: it passes on the tree, and every mutant of
# mutants.py that names it (a copy of the tree with one rule of the code changed, made by mutate.py) makes it fail
# with the number of failed checks written there. A few tests carry a model of the rule before inside themselves
# (-DOLD_RULE and the like): those runs must fail too.
#   existing  settings_resize_test.cpp and vrr_test.cpp (the settings window when the mode changes; HDMI VRR left
#             off with native Dolby Vision), vrr_gui_test.cpp (the setting "HDMI variable refresh rate (VRR)":
#             HdmiVrrOff.h), vrr_video_test.cpp ("Match VRR to the video frame rate": VrrVideo.h, with the rule of 1.1
#             for which flips are paced, which must fail, and its mutants) and
#             display_modes_test.cpp (the mode of the menus of each display: DisplayModeMemory.h),
#             display_lut_test.cpp (the 3D LUT of each display: which outputs take one, a LUT made for another kind
#             of picture refused, one display's LUT never another's: DisplayLut.h), display_lut_loader_test.cpp (its
#             files read off the render thread, one at a time, the table of before let go first, a read no longer
#             asked for never given: DisplayLutLoader.h, with address and undefined, and with thread sanitizers), and
#             in the source what no host test runs (lut_src_check.py: no file read on the render thread, the bridges
#             let go first, Kodi's renderer putting the table on the GPU a part a frame with no copy, "loading"),
#             mmr_table_choice_test.cpp (where the composer of native Dolby Vision maps the chroma by MMR with a
#             table: as advancedsettings.xml says, else where the GPU's compiler makes that program the lighter one,
#             DVMmrTableChoice.h, and in the source),
#             exact_rate_test.cpp (a mode at the video's rate at another size of the display, without a whitelist
#             of the user: ExactRateElsewhere.h), video_size_test.cpp ("Adjust display resolution": the mode of the
#             video's size at the refresh rate Kodi chose, VideoSizeMode.h), content_type_test.cpp (the content
#             type of the AVI InfoFrame and the Filmmaker Mode it brings: ContentType.h, and its place in the transport
#             of native Dolby Vision, TransportSpecs.h; with the rule before, Kodi never setting it, which must fail),
#             boot_option_test.cpp (the settings of the kernel options of the boot menus, BootOption.h: what a person chose,
#             and where nobody did, what the kernel says that the card does by itself),
#             picture_timing_test.cpp (HEVC with frame_field_info_present_flag
#             progressive by the picture timing of its first access units: ProgressiveVideo.cpp, with the FFmpeg
#             headers of the build folder),
#             hdr_type_test.cpp (a PQ or HLG video whose container or manifest says nothing of HDR has the type of its
#             pictures, and from an add-on that of its HEVC parameter sets before it opens: HdrColour.h; hdr_type_src.py:
#             where the decoders and the demuxer of the add-ons take it),
#             vrr_pacer_bench.cpp (how exact Kodi's own timing of flips is on this host: a measure, its numbers
#             in the item; the item says only that it built and ran, the numbers are no verdict)
#   policy    the choice of output of a Dolby Vision video (DVPlaybackPolicy.h), what a Dolby Vision video with
#             HDR10+ of its own is sent with (dualhdr_test.cpp), the passes of the interface loop (VideoPasses.h),
#             and the strings of the projector settings in Estuary; "Play HDR10+ videos as Dolby Vision", its three
#             values and the boolean of earlier builds taken over (policy_test.cpp), and in the source the setting,
#             its take-over and its readers, and (2.0) a frame whose metadata cannot be queued taking away those of
#             the frame before (hdr10plus_src.py); (2.0) HDR over the tunnel in every mode
#             (hdr10tunnel_test.cpp: HDR10Tunnel.h off as before and on against the rule written the other way
#             round, in every combination, and in the source the setting, what the window feeds the rule with, the
#             reset list and the strings)
#   window    appearance previews and delayed settings in two profiles (skin_choice_test.cpp),
#             folder selections after edits, playback and a change of profile (window/selection),
#             Dolby Vision layers after copies, seeks and output changes (window/layers),
#             saved Dolby Vision format order across sessions (window/step_order_test.cpp),
#             the windows loaded ahead (WindowPreload.h), the frame that ends the Dolby Vision signal
#             (DVEndOfStream.h; dvbridge_eos.h on the software GPU)
#   modes     the modes of the display read again (ModeListRefresh.h), the resolutions replaced
#             (ResolutionListReplace.h), and in the source the other outputs of the device probed after a
#             hot-plug event, the sound decided again and the outputs looked at again (hotplug_src.py, issue #43)
#   output    the output of native Dolby Vision: frames ahead (DVAhead.h, with the 10 s windows of real logs, an
#             input), dual-mode connectors, the frame tests, the wake, the pictures kept, the lag, the
#             presentation fixes of 1.0 RC3, the link set up again after a hot-plug (HotplugRelink.h; relink_src.py:
#             native Dolby Vision left and entered again for it), the limited range that Kodi makes itself, in the
#             codes of the depth of the output (utils/LimitedRange.h; limited_range_test.cpp: the shaders of the
#             video, of the 3D LUT and of the GUI and the copy of the bridge on Mesa's software GL ES 3;
#             limited_range_src.py: that all that makes one takes them), and the
#             change of mode from TMDS to HDMI FRL with the way back from its hang (FrlModeChange.h), and a link that
#             the kernel marks Bad set up again by a commit of link-status Good alone, the output as it is
#             (linkbad_test.cpp: drm/LinkStatus.h against a model of the kernel's atomic commit; linkbad_src.py: its
#             callers, CDRMAtomic::DrmAtomicCommit() and CWinSystemGbm::LookAtLinkStatus()), and native output that
#             the driver no longer takes on such a link ended at once for the ordinary output (linkend_test.cpp, 2.0)
#             HDR light levels and the dynamic packet of the picture actually drawn (output/hdr_frame.py)
#             and the HDR tunnel on a retry or a repeated picture (output/hdr_tunnel.py); what the ordinary output sends
#             of HDR10 in the mode of a video that opens, asked before that mode is there: one change of mode
#             (output/tunnel_link.py, 3.1.1, issue 98); and the window of 16 bits that carries what Kodi converts to
#             HDR10 over it: what arrives at the display, beside the ordinary output (output/tunnel_window_test.cpp),
#             and when it is taken and given up (output/tunnel_window.py)
#             Dolby Vision start and end frames and their diagnostics (output/dv_signal.py)
#             First visible picture, retries and texture reuse on the three paths (output/first_draw.py)
#   linkdepth the depth of the link (LinkDepth.h) and what in the sources writes "max bpc" (src_check.py); what the
#             output sends as its driver says it, for the player information and the log (outputsaid_test.cpp:
#             OutputSaid.h on a debugfs made for it; its callers in src_check.py), and its bits alone where an older
#             kernel says no more (linkbpc_test.cpp: LinkBpc.h)
#   fix       a render that libplacebo failed (dvbridge_render.c on the software GPU, a real profile 7 stream as
#             input), the reads of the connector (DRMConnector.cpp), what a replacement retires (RetiredKept.h),
#             the callers of both, the list of the audio outputs (ActiveAESink.cpp), and in the source what kodi.log
#             says of a power action and of where it came from (power_src_check.py: a Standby of CEC with its setting,
#             the builtins, JSON-RPC, the idle timer, the shutdown function, the action carried out or refused by PVR;
#             and at a wake, the screen saver and a display turned off by Kodi taken off, its timer started again),
#             the immutable properties of a DRM object, told by their flag (drmimmutable_test.cpp: DRMObject.cpp over
#             a libdrm made there, and the plane moved under an immutable one only where it went down), the VA-API
#             decoder kept for a new sequence only where it decodes to the same depth and chroma (vaapireuse_test.cpp:
#             VAAPIStreamFormat.h with libavutil, Reuse() and Open(), the layout and return of VA surfaces), the dialogue
#             normalisation of passed-through DTS at 0 dB, from VERNUM 6 and 7 alike (dialnorm_test.cpp:
#             DialnormOverride.h on core frames made there, read again by AudioPresentation.h),
#             what Kodi tells FFmpeg of the streams of a Blu-ray clip before its analysis, the plane of the PG streams
#             and a video rate its header declares too (bluray_analysis_test.cpp: BlurayAnalysis.h over clips of
#             bluray_analysis_gen.py, with an FFmpeg of the LibreELEC tree; bluray_analysis_src_check.py: where Kodi
#             calls it, and the reads of the disc),
#             and a drain of the video decoder that keeps the picture the renderer had no room for
#             (decoderdrain_test.cpp: DecoderDrain.h, and in the source that VideoPlayerVideo drains only through it),
#             and why an HLG video stays HLG where HLG as Dolby Vision cannot take it (hlgreason_test.cpp:
#             HlgDolbyVisionIneligibility() against HlgDolbyVisionEligible(), DVPlaybackPolicy.h)
#   own       the trace of a seek (SeekTrace.h, SeekPending.h, ModeChangeTime.h), a slow source while the player
#             buffers (SourceRate.h), the plan of the speakers (SpeakerPlan.h, on real and made EDIDs), the module xbmcaddon through the
#             build's swig, pwr() of hades-diag's watch-dv.sh with the image's busybox, and the plane of the speakers
#             of the player information through Kodi's data cache and the audio engine's clear of it (speakers_test.cpp:
#             HadesPlayerInfo.h with DataCacheCore.cpp and AEChannelInfo.cpp), and the use of an amdgpu GPU from the
#             time of its graphics engine in the fdinfo of Kodi's DRM files (gpusensors_test.cpp: GPUSensors.h), and
#             (3.0) restarting once into another system of the PC (othersystem_test.py: HadesFirmwareBoot.cpp with the
#             real hades-bootnext, and the tests of HadesBootState.cpp; 3.0: when Kodi asks which system at its start)
#   ux        the depth of a scrolling label, Kodi's TestActiveAEFollowDisplay with googletest (with the rule of issue
#             #24: what the user chose wins while its device is there) and TestActiveAEKeptOutputs (the outputs kept
#             lit for a sound: hades-keep-outputs, and the device of an output that the user chose), the Bluetooth logic
#             of the LibreELEC settings add-on, its A/B comparison of native Dolby Vision and its frame packing card
#             (LibreELEC-settings-9073, 9074, with stand-ins for Kodi; 1.3: its test pictures held for a projector,
#             check_hold_test.py, 9115; a result or a report without a USB drive, check_nousb_test.py, 9116), how often the player information is processed
#             (PlayerInfoRefresh.h; and in the source, info_refresh_src.py: every frame while a control of it animates,
#             in both dialogs), navigation on the second press and temperature labels in the prepared skin
#             (panel_test.cpp with TinyXML), the keys that open it while a video plays (keymap_check.py: a long press of Menu, and
#             the short press of each key as before, in Kodi's default keymaps), the sentence of its overview and the
#             frames that Kodi loses (verdict_test.cpp: CLostFrames of HadesPlayerInfo.h, only sustained loss in
#             steady playback is said, with its cause; lost_frames_src.py: what the window system samples and when it
#             starts again; 3.0: sound_changes_test.cpp, which settings of the user change the sound,
#             light_seen_test.cpp, the light of a film as it plays, and panel_facts_src.py, what the window system tells
#             both; check_verdict_test.py: the sentence as Check picture and sound says it, LibreELEC-settings-9087,
#             and the same with 9087 reversed, which must fail; 2.0: every sentence of HadesSumSubVar, also those chosen
#             by the argument of their code, 9440, and the same with it reversed; 3.0: an HDR10+ video that goes out
#             as HDR10, why and what would carry the data of its scenes, 9942; what does not keep up with a 3D video, 9943, and the same with each reversed), the settings that change the picture
#             from the film (PictureDefaults.h), and (1.2.3) the pictures left out before the first one of a video or
#             of its stream set up again and each choice that skips pictures, told (start_skips_test.cpp: StartSkips.h),
#             the clock started in step with the refreshes of the output (3.0.1, clock_align_test.cpp: ClockAlign.h),
#             a picture chosen by its refresh and not by when in it that is asked (3.1, choice_time_test.cpp: ChoiceTime.h),
#             where a correction of the sync of passthrough sound lands (sync_landing_test.cpp: ActiveAESyncLanding.h,
#             within a millisecond either way) and the display latency measured elsewhere, taken until a mode is
#             measured, and taken at a seek (measured_latency_test.cpp: MeasuredLatency.h),
#             subtitles in the black bars (SubtitleBars.h; its measurement, SubtitleBarsGLES.cpp, on the host's Mesa
#             llvmpipe through EGL surfaceless, with the GLES headers of the build folder; 1.3.2: the bar above the
#             picture too, and the groups that a disc puts at the top under it), and (1.3.2, issue #37) the line of
#             kodi.log when the black adjustment of Dolby Vision most likely cannot act on a video, the help of the
#             setting and its test patterns (dv_black_hold_test.cpp: DVBlackStep.h, and in the source), and (2.0, issue
#             #49) a repeat of a held key that clicks only when it changed what one sees (held_sound_test.cpp:
#             HeldActionSound.h; held_sound_src.py: where CInputManager takes it; (3.0.1) held_scroller_test.cpp: heard
#             as the row crosses, behind what the audio engine has queued); (2.0, #55) a connector without
#             HDR property tells the display SDR, and what to do names the Intel setting that gives it one
#             (verdict_test.cpp; signal_src.py: where the player information says it); (2.0, #14) the drivers
#             that do not start, of the LibreELEC settings add-on (drivers_settings_test.py, LibreELEC-settings-9251,
#             with stand-ins for Kodi and a made-up computer; and the same with 9251 reversed, which must fail);
#             (2.0) an SDR video in the gamut that "SDR videos: output gamut" asks for (sdr_gamut_test.cpp:
#             SdrWide.h with Kodi's ConversionMatrix.cpp, the video converted as the GUI over it; sdr_gamut_src.py: the
#             setting, the window system, the renderer, the shaders and the Signal row); (2.0, #40) subtitles in
#             films with black bars, one setting for the two of 1.3.2, and its margin from the bars
#             (subtitle_bars_mode_test.cpp: SubtitleBars.h and the take-over of the two booleans;
#             subtitle_bars_src.py: the settings, the take-overs, the renderers, the reset and the strings); (3.1) the
#             shape of the film without its black bars, from its metadata or measured (film_shape_test.cpp: FilmShape.h;
#             film_shape_src.py: measured only while somebody looks, what the pages say, the list of the last film); (2.0)
#             passthrough proposed from what the receiver or TV declares (passthrough_proposal_test.py,
#             LibreELEC-settings-9252, with stand-ins for Kodi and a made-up /proc/asound; and the same with 9252
#             reversed, which must fail); (2.0) the help of a setting of Hades that is not at its default says its
#             default (settings_default_src.py: GUIDialogSettingsBase.cpp, and the strings)
#   overlay   the GL matrix stacks: no function of Kodi pops a level that it did not push (overlay/matrix_balance.py);
#             (2.0) a batch of the GUI's text drawn by the OpenGL ES font renderer with its own shader, texture and
#             blending, also for a font that has not cached a glyph and after other draws, and no OpenGL error left
#             (overlay/fontbatch_gl_test.cpp: its LastEnd() on the software GPU, with its mutants)
#   chroma    the chroma of the 4:2:0 pictures that Kodi's GLES renderer draws itself: the siting and the
#             step-down of its filter (chroma_step_test.cpp: ChromaStepDown.h), and Kodi's YUV shaders of the tree
#             on the software GPU against a model of each way of taking the chroma, in the four layouts of the
#             renderer, with the basic and the filter shader (chroma_shader_test.c); and the dither of the bridge's
#             copy into an 8-bit window (copy_dither_test.c: tools/dvbridge/dvbridge_gl_pack.c on the software GPU);
#             the bridge's copy moved to the other eye of a window split between the eyes, for a 2D video in Kodi's
#             GUI side by side or top and bottom (copy_moved_test.c: dvbridge_gl_copy_moved() on the software GPU);
#             the step-down by missed refreshes where the GPU has no usable timer, the flips of the commits that tell
#             them (chroma_step_test.cpp: CFlipChain), and in the source the bits of the GPU's timestamps, the choice
#             of the measure, the pictures told and what kodi.log says (chroma_src_check.py); and GL_GPU_DISJOINT_EXT
#             read once a frame and told to every reader of GPU times (gpu_disjoint_test.cpp: GpuDisjoint.h), read in
#             one place of the source with a reader of its own for each (disjoint_src_check.py); and in the
#             source the precision of the fragment shaders that draw video, highp wherever the GPU has it, and
#             no highp where it has none in the shaders that build there (precision_src_check.py)
#   stereo    Blu-ray 3D: the plane offsets (Kodi's TestBlurayOffsetMetadata with googletest; on the access units
#             of a real MVC stream, an input) and the depth of a subtitle; the depth measured from a 3D
#             video's two pictures (StereoDepth.cpp: pictures of known depth, the planner, five seconds of a film
#             through SubtitleDepth(), and the rule before, which must fail), and the same through the graphics
#             (StereoDepthCapture.cpp and StereoDepthMeter.cpp on Mesa's software OpenGL ES 3, EGL without a window:
#             the host's libEGL.so.1 and libGLESv2.so.2, the build folder's GLES and EGL headers); an HDR video in a
#             3D output through the graphics (hdr3d_gl_test.cpp: StereoViews.h, WholeBuffer.h and StereoGap.h on the
#             same OpenGL ES 3, frames of Kodi in frame packing, side by side, top and bottom, 2D of a 3D video and
#             anaglyph: each eye its own half of the picture under the GUI composited over the whole frame; the rule
#             before, which must fail; an SDR video in 3D and an HDR video in 2D the same bytes as before; the callers);
#             and the depth measured from a 3D video in HDR10 and HLG (hdrdepth_gl_test.cpp: the pictures of known depth
#             in PQ and HLG, at full light and a quarter of it, in a framebuffer of 10 bits, against their SDR copies;
#             the caller in RenderManager.cpp); a 3D video and the Dolby Vision bridge (stereo3d_test.cpp: Stereo3DVideo.h,
#             how a 3D video goes out, which 3D pictures the bridge draws and that the default draws none it did not
#             before, the views cut at the seam and placed in the eye, their timing, SDR in a wide gamut in 3D,
#             profile 20 in 3D, and the callers; the rules before, which must fail); the frame of HDMI 3D frame
#             packing on nvidia-drm in buffers that Kodi allocates itself where the driver refuses the window's
#             (issue #33; fpown_gl_test.cpp: FramePackedOwn.h, OwnScanout.cpp and StereoGap.h on the same OpenGL ES
#             3, with the build folder's gbm.h and drm_fourcc.h: when they are made, which buffers go out, the lines
#             of 1080p and 720p frame packing, the checks of 8 bits and of 10 as before, and a frame of Kodi flipped
#             by the GPU into the buffer that goes to the screen: the left eye, 45 black lines, the right eye; and
#             fpown_src.py: in the source, where they are made, asked, kept and taken away, and that the driver is
#             only asked in a test commit); the GUI's FBO of the HDR composite in a 3D output over several frames
#             (issue #34; guifbo_gl_test.cpp: WholeBuffer.h's ClearWhole(), StereoViews.h and StereoGap.h on the same
#             OpenGL ES 3: the menus of before a video and the subtitles before never left in the right eye, its GUI
#             the left eye's at the other eye's depth, also for an FBO made in a frame whose GUI pass is left out; the
#             rule before, which must fail; 2D the same bytes; the caller) and a 3D video gone back to 2D and the
#             bridge (issue #34; fallback2d_test.cpp: Stereo3DVideo.h's IsStereo() with Kodi's RenderFlags.cpp: the base
#             view alone decided as the picture in 2D from the start, every reader of a picture's stereo mode on its
#             way to the bridge; the rule before, which must fail); what an add-on draws while the GUI is drawn into
#             the FBO of the composite (HDR, the menus in Dolby Vision), where projectM and screensaver.shadertoy draw
#             into the window's framebuffer (2.0, issue #53; addondraw_gl_test.cpp: AddonDraw.h on the software GPU,
#             and its callers in the tree; the rule before, which must fail); the driver's dumb buffers of a frame-packed
#             mode of nvidia-drm after GBM's, and the copy of the processor into them (fpown_gl_test.cpp, fpown_src.py);
#             1.2.3 (issue #33, Khazar321's RTX 5090): the driver's dumb buffers without GBM (fpdumb_gl_test.cpp, with
#             stand-ins of the DRM device and of NVIDIA's GBM: a framebuffer of each dumb buffer, DRM_FORMAT_MOD_LINEAR
#             said, a small buffer of GBM that holds it, the copy of the processor checked and byte for byte, nothing
#             left where a step fails), the request before a refused one that cannot show the frame and the card
#             "3D: frame packing" (fpcommit_test.cpp: FallbackFrame.h against the kernel's own check, and
#             FramePackingCheck.h), and in the source where they are used (fpown_src.py); the dirty regions of the
#             GUI aged once a frame in a 3D output (dirtyeyes_test.cpp: DirtyRegionAging.h, a model of Render() and
#             of the window's buffers, both eyes the same GUI on the screen for buffers of age 1 to 5; the rule
#             before, a right eye of an older frame left on the screen, must fail; the caller); the frame-packed
#             frame drawn by the GPU into block-linear buffers of NVIDIA, each eye on a block row of its own, and the
#             copy of the processor in streaming stores (fpeyes_gl_test.cpp: DRMStereo.h's BlockLinearRightEyeRow()
#             against a count and against the kernel's nv_drm_frame_packed_block_linear_row() taken from the patch of
#             nvidia-open-kernel-modules at REGRESS_LE_REF, which must fail with its alignment changed; EyesBlit() and
#             EyesProbe() every pixel of both eyes; CopyRowsFlipped() byte for byte against the copy before);
#             1.2.2 (pc3d_test.cpp: the pixel ratio that libass is given in a 3D output, the glyphs of their shape
#             side by side and top and bottom, the rule before failing; the Atmos badge; holding Start on a game
#             controller; a 3D Dolby Vision video in the player information); 2.0, issue #50 (osdgui_gl_test.cpp:
#             VideoInGuiPass.h, StereoViews.h, WholeBuffer.h and the bridge's copy, dvbridge_gl_copy_moved(), on the
#             software GPU): the OSD over a 2D video at 1920x1200 and 1920x1080, in SDR, SDR in a wide container, HDR
#             mapped to SDR, HDR passed through and upscaled, and with the composite of the GUI failing (no FBO, the
#             composite off), every pixel of the last frame; the rule before, the video over the OSD, must fail; the
#             callers)
#   capture   the SDR copy of an HDR screenshot and the peak it is mapped from (Kodi's TestCaptureConvert with
#             googletest: CaptureConvert.cpp with libswscale and libavutil of the FFmpeg of the recipe, built for the
#             host as the bridge's is, rg_ff_bridge), and when the keys of the TV's remote and the commands of the TV
#             are taken (TestPeripheralCecKeys and TestPeripheralCecPicture: PeripheralCecKeys.h with the libcec
#             headers of the build folder's sysroot); the frame of the video at its own size (issue #30): where it
#             comes from (Kodi's TestVideoFrameCapture with googletest: VideoFrameCapture.h), the picture drawn again
#             at its own size and the one before Kodi's scaler read value for value on Mesa's OpenGL ES 3, at 8 and 10
#             bits and in half floats, the state of GL put back, the SDR copy of 1.2 made from a 10-bit PQ frame
#             (videoframe_gl_test.cpp: CaptureOwnSize.cpp, CaptureReadback.cpp and CaptureConvert.cpp), and in the
#             source which picture the renderer gives, where it is served, how it is asked for and its strings
#             (videoframe_src.py)
#             Keep the number of a deleted screenshot while any copy remains (screenshot_numbers_test.cpp).
#             Match the Dolby Vision tags to the composited picture before presentation (dv_capture.py).
#             (2.0) the PNG of an HDR screenshot: a PQ capture with its mastering display and content light
#             level (guilib/ImageHdrMetadata.h) through FFmpeg's PNG encoder with the patches of the image,
#             cICP, mDCV and cLLI byte by byte (pngmeta_test.cpp), and without ffmpeg-9340, which must fail
#   setup     the display and its connection: whether an EDID comes through a sound bar or AV receiver, and its sound
#             (edidpath_test.cpp: EdidHdmiPath.h, on an LG C5 read both ways, AV receivers and TVs; edid_path_diag_test.sh:
#             hades-diag's edid-path.awk with the image's busybox); the defaults of the file cache from the RAM and from
#             the <cache> of advancedsettings.xml (cachedefaults_test.cpp: FileCacheDefaults.h, and the rule of 1.1, which
#             must fail); after an update, Dolby Vision starting from what the last build found with the same GPU
#             (dvpathprior_test.cpp: DVPathChoice.h, and the rule of 1.1, which must fail); "Your display" and "Share my
#             results" of the LibreELEC settings add-on (check_display_test.py, LibreELEC-settings-9085 with stand-ins for
#             Kodi, and the same with 9085 reversed, which must fail); and LibreELEC-settings-9086 (a setting that the
#             A/B comparison or the frame packing card could not put back, the second journal of "Your display"): the
#             tests of 9085, 9073 and 9074 with 9086 reversed, each of which must fail
#   projector the network control of a home-cinema projector (xbmc/network): what it asks of the projector, the
#             shape of a picture and the addresses of a home network (projector_policy_test.cpp: ProjectorPolicy.h,
#             ProjectorFeed.cpp, ProjectorLink.cpp), and the protocols of JVC D-ILA, Sony ADCP and SDCP and Epson
#             ESC/VP.net against a simulator of each on 127.0.0.1 (projector_link_test.py driving projector_cli.cpp
#             built with ProjectorLink.cpp), and in its source that its notices are made of translated strings
#             (projector_src_check.py: ProjectorControl.cpp); 1.2.3: the anamorphic mode of a JVC (INVS) with the lens
#             memory, the picture modes of the menus and of SDR in BT.2020 and DCI-P3 (KindOf()), and the player
#             controls and subtitles inside a scope picture (SafeBand(), the slides of Estuary, CRenderManager);
#             1.3 (list point 58, a JVC that did not answer now and then): nothing sent until the output has lasted
#             3 s, its mode too, and a projector that locks onto a new signal asked again quietly
#             (projector_settle_test.cpp: ProjectorPolicy.h; settle_src_check.py: ProjectorControl.cpp and the window
#             system); 3.0: what else a projector has and what goes with each kind of film, with the power and the hours
#             of its light (projector_commands_test.cpp: ProjectorCommands.h, ProjectorPanel.cpp), and the same against
#             projectors made from the documents of JVC and Epson, that answer late, half, something else or nothing
#             (projector_panel_test.py driving projector_panel_cli.cpp); and the control itself, with the PC that goes off
#             and comes back, a film, somebody who looks and the hours (projector_control_test.py driving
#             projector_control_cli.cpp: ProjectorControl.cpp as it is, over projector_control_stub.py), once more under
#             ThreadSanitizer
#   byhand    3.0: the picture by hand: what the settings say of a display kept for each one (byhand/display_values_test.cpp:
#             DisplayValues.h), and in the source (byhand/by_hand_src.py) every setting of the film an integer that starts at 0,
#             in the profiles, in the window of the player and in what the player information says was changed; a slider for
#             each value of the display; a change that reaches the picture of now; every word in the strings of four languages;
#             the shape of the user's screen, with native Dolby Vision in it where nothing of it is lost
#             (byhand/screen_shape_test.cpp: ScreenShape.h, ActiveAreaZoom.h), or made smaller while the GPU keeps up
#             (byhand/native_fit_test.cpp: NativeFit.h with DVStepDown.h)
#   surface   1.3 (list point 89): the window's surface made again while Kodi runs (gbm_surface_test.cpp, with
#             GBMUtils.cpp, DRMFramebuffer.h and the destroy callback of DRMUtils.cpp, against a GBM and a libdrm of
#             the test that destroy every buffer with the EGL surface as Mesa and NVIDIA's egl-gbm do): the old
#             surface freed, nothing given back to a buffer that is gone, and the framebuffer on the screen closed,
#             not removed, so that the plane keeps it (surface_src.py: CreateOutputSurface() marks it first)
#   steps     (3.1.1) what is measured of a picture that the GPU has little room for: when its fidelity goes back up, over
#             the loads of two hours of film (window/step_loads_test.cpp: DVStepDown.h, DVConvertStep.h), and how one shown
#             at half its size is halved (window/halving_choice_test.cpp: DVHalvingChoice.h)
#   sceneahead 2.0: HDR10 mapped by its own scene, measured further ahead (SceneAhead.h; video/scene_ahead_test.cpp):
#             the render queue as before wherever the setting is off or the video is not mapped by its scene, 2
#             pictures more with VA-API where it is, never above the renderer's buffers; 2 more surfaces of a VA-API
#             decoder only for a PQ stream with the setting on, none for dual-layer Dolby Vision, never above 32; and
#             in the source, the render manager, the player, the decoder and the renderer taking it as written
#             3.1: HDR10 to SDR without a static peak (video/untagged_test.cpp). Reuse on redraw,
#             late samples, cuts, seeks and the reporting windows, with a simulated source of samples.
#   cefix     the fixes taken from CoreELEC's forks (CREDITS.md names them): Kodi's TestAEPackIEC61937,
#             TestAEStreamParser and TestAEChannelLayout with googletest, built as a release build is (NDEBUG) with
#             the sanitizers (the IEC 61937 packers, a DTS header without a channel arrangement, the top-back channels
#             of a decoded layout; 2.0: an E-AC-3 frame with all its dependent frames), TestEAC3Burst (2.0: E-AC-3 of
#             1, 2 or 3 blocks in bursts of six, the first one a set, no frame lost while it is sought, against a model
#             of each rule before), TestStereoEyeSize (one eye of a full frame of 3D), the 3D patterns of file names
#             (cefix/stereo_names.py), what the engine counts of a passthrough packet against its IEC 61937 burst on
#             the wire for every type and a pause (cefix/delay_accounting_test.cpp, with Kodi's packers), the family
#             names of font collections with a face that does not load or has no
#             name, with FreeType (cefix/font_gen.py, font_test.cpp), the weight that a skin asks a variable font for
#             (cefix/weight_gen.py, weight_test.cpp), and in the source what no host test can run
#             (cefix/src_check.py: curl, the player's thread, SMB while the system sleeps, a thread's end)
#   permemory the settings of films and episodes from add-ons kept by their ids, not by their links (FilmMemory.h): Kodi's
#             TestFilmMemory with googletest and the sanitizers (identities that never mix two films, tracks found by
#             what they are and never by their number, what each release takes: the delays only from the same release,
#             the zoom from a picture of the same shape, the picture settings from a video of the same format, a text of
#             another version), and in the source what no host test runs (permemory/src_check.py: where the player takes
#             the settings and keeps them, which items keep them by their ids, the table of the video database, the
#             setting and its strings)
#   devchange the messages of the audio engine and its device change events: Kodi's TestActorProtocol with googletest
#             (the messages that a purge takes out of a queue are given back, counted and shown to the caller: Kodi
#             pull request 29331), TestActiveAEDeviceChange (whether a change of the devices reopens the output),
#             TestActiveAEDeviceChangePace (the bound of a second of the listings, the events kept while the engine
#             reconfigures) and TestActiveAESuspendedChanges (the outputs not listed again when the display is back where only
#             ELDs changed and are back as they were listed), and in the source the change of the devices of a driver or
#             of the default device that takes the events of both kinds queued behind it and lists the outputs once for
#             them, and the ELD events of ALSA and the engine's reset of the display (devchange/src_check.py)
#   audio     the audio engine of the tree (CActiveAE, its sink, streams, buffers and threads) on a simulated device
#             (audio/engine.h): the tests of the audio fronts of 1.3 and Kodi's own tests of the engine that no other
#             stage runs, with address and undefined, and with thread sanitizers (audio/engine_build.sh, with FFmpeg of
#             the recipe built for the host with each). The sink tests drive the real state machine through
#             successful, short and failed writes, a paused stream and a closed device. Also covered here are
#             the player's side (AudioSinkAE.cpp, DVDClock.cpp), the music
#             player of the tree on that engine (PAPlayer.cpp: its pause, audio/engine_paplayer.cpp), and the
#             mutants of the engine's fixes (mutants.py), each caught by its file of tests; and in the source, the
#             audio thread of the video player while its stream is paused for the speed, and the player that closes
#             its audio for another stream (audio/vpaudio_src_check.py). DTS transport, timing and track ends
#             use generated cores and extensions, plus a sample comparison with decoded tones (audio/dts).
#             TrueHD checks MAT bursts and decoded tones at six rates (audio/mat).
#             Music checks passthrough bursts, retries, seeks and the final read (audio/music).
#             FLAC seeks are checked against PCM before compression, including partial reads.
#             ALSA checks partial writes and recovery with a simulated device (audio/alsa).
#   libcec    the logical address of libCEC on a kernel CEC adapter (issue #24): libCEC of the recipe (its archive
#             and its patches, with --fuzz=0) built for the host with the toolchain's CMake, with every patch and
#             again without libcec-9017, and a client set up as Kodi's (libcec/libcec_claim_test.cpp) on a simulated
#             kernel adapter (libcec/fakecec.c, LD_PRELOAD: the claims, refusals and state changes of Linux 7.4) in
#             four buses (libcec/libcec_claim_check.py): nothing else on it, address 1 held by another device, the
#             polls of address 1 timing out, and a hot plug after which another device holds it. With every patch
#             each one must end with libCEC on the kernel's address, every key of the TV given to the client and no
#             message refused; without libcec-9017 the last two must fail and the first two pass
#   upscalers (2.0) ArtCNN C4F16, the upscaler for animation made from the compute passes that ArtCNN publishes, in
#             the source (upscalers/artcnn_src.py: the original of v1.6.2, the shader that the tool of
#             tools/dvbridge/artcnn makes again from it byte for byte, the tool that stops on a line it does not
#             know, and the condition, value and file of ArtCNN alike in the settings, UpscalerChoice.h and the
#             bridge); (2.0) the rules of the upscalers, a setting for videos above 30 frames per second and a
#             folder of animation: the choice run (upscalers/upscaler_choice_test.cpp) and its readers in the
#             source (upscalers/upscaler_src.py), with their mutants, and in both ACNet f8b8 (2.0) for animation;
#             (2.0) the upscalers with Dolby Vision rebuilt as
#             HDR10 or SDR, asked of the bridge only with the composer of CCM 001 and the upscalers it takes for
#             Dolby Vision, and turned off where a picture was not so composed (upscalers/upscaledv_src.py), with
#             its mutants
#   gainmap   (2.0) a JPEG photo with a gain map shown in HDR (Ultra HDR, ISO 21496-1): HdrGainMap.cpp with the
#             libultrahdr of its recipe, built for the host as the image has it and with its XMP written too
#             (uhdr_host), and the FFmpeg of the bridge (gainmap/gainmap_test.cpp: photos made by libultrahdr's
#             encoder from a picture of known light, their codes against a reference computed apart, to 1 code; white
#             at 203 and 1000 cd/m2, the light levels and the still; the segments before the first scan, every head
#             of a file and spoilt files under the address sanitizer; the rule; the files refused), the photo made
#             for displays of three peaks against libultrahdr's own decode for them, with the weight of ISO 21496-1
#             (gainmaphr: gainmap_test.cpp headroom), HdrPicture.cpp and the build in the source
#             (gainmap/gainmap_src.py), the recipe of Kodi that brings libultrahdr and requires it, and their mutants
#   gainmapheif (2.0) an AVIF or a HEIF photo with a gain map of ISO 21496-1: HdrGainMapHeif.cpp and GainMapMath.h
#             with the FFmpeg of the tree for them (ff_heif: the dav1d of its recipe, HEVC, the HEIF demuxer) and
#             libultrahdr's arithmetic (gainmapheif/gainmapheif_test.cpp: the formula against libultrahdr's, its
#             weight against libultrahdr's decoder, the renditions of libavif's test photos against its references
#             with the PSNR its tests require, the primaries the map is applied in, HLG, FFmpeg's HEIF sample, the
#             tables, every head of a file and spoilt files under the sanitizers, the rule; the photos of
#             gainmapheif/inputs-gainmapheif.tsv), HdrPicture.cpp, CFFmpegImage and the build in the source
#             (gainmapheif/gainmapheif_src.py), and their mutants
#   deeprgb   (2.0) HDR as RGB at 12 bits from Kodi's own buffers of 16-bit components on amdgpu (the expert
#             setting videoscreen.hadeshdrrgb12, off): the rule of DeepRgb.h in every combination of its facts
#             against the rule written the other way round, each of its reasons, the 12-bit codes of the probe and
#             the callers in the source (deeprgb/deeprgb_test.cpp); OwnScanout.cpp of the tree on llvmpipe: XB48
#             and AB48 apart from the half floats, buffers of 16-bit components that give the 12-bit codes back,
#             written, read and flipped, buffers of 10 and of 8 bits refused, with the reason, and one of red
#             alone refused by the comparison of the codes (deeprgb/deeprgb_gl_test.cpp); and their mutants
#   profiles  (2.0) the picture profiles: their text read and written, the profile of a video and what it sets
#             (profiles/profiles_test.cpp: HadesProfiles.h), and in the source what no host test runs
#             (profiles/profiles_src.py: the settings, the decision of each video with its first picture, every
#             reader of the settings that a profile sets, the player information, kodi.log, the text refused, the
#             reset of Hades, the question of the button, the strings), with their mutants; and the profile chosen
#             by first-picture conditions (profiles/video_test.cpp), failed imports (profiles/undo_test.cpp)
#             and the profile chosen by hand for a film (profiles/chosen_test.cpp: kept by its name, "none",
#             the memory of the films) and
#             in the source (profiles/chosen_src.py: the entry in the video settings of the player, the film kept
#             by the key of its output, the video decided again, what native output read of it read again)
#   scopes    (2.0) the video analyser: its arithmetic with pictures made here (scopes/scopes_test.cpp:
#             HadesScopes.h: the curves, the histogram, the waveform, the CIE chart, the clip marks, the cadence;
#             HadesScopesDraw.h: the shape of the light, where each brightness goes and what is said of it, the
#             scale, what is lost at a limit, the light of the whole film),
#             its engine run on llvmpipe (scopes/scopes_gl_test.cpp: HadesScopesGL.cpp: the output and the input
#             measured as the arithmetic says, a picture drawn aside and its comparison, Kodi's own 8-bit planes,
#             nothing made while closed, Kodi's GL state put back), and in the
#             source what no host test runs (scopes/scopes_src.py: the expert setting off by default, closed one
#             load of an atomic, the engine that never writes into the video, the dialog, its key and button, the
#             strings); the picture profiles in a file (scopes/profilesio_test.cpp: HadesProfilesFile.h: export,
#             import with its question and its copy, undo, and the files refused), with their mutants
#   summary   (2.0) the playback summary for skins: when it is published and emptied, and its keys
#             (summary/summary_test.cpp: PlaybackSummary.h, with what one look costs), and in the source where it
#             is looked at (twice a second at most, from memory) and how it is published (the values before their
#             state, the keys kept when the page closes, the source said only while a video plays)
#             (summary/summary_src.py), with their mutants
#   playpage  (3.0) the playback page of the player information, for Estuary, the Hades skin and every other: what
#             arrives from the source against what the video takes, what happened since it began, the setting that
#             can be changed about it, where it is read from, the line that stays over the video, the report of the
#             playback without a name, a place or a person, and its QR code, read back by a reader of its own from
#             the tables of ISO/IEC 18004 (playpage/playpage_test.cpp: ConnectionMeter.h, PlaybackLedger.h,
#             PlaybackRemedy.h, SourceOrigin.h, MiniInfo.h, PlaybackReport.h, QrCode.h); and in the source where the
#             player counts, when it is looked at, the lock and the level of the settings, the two settings off by
#             default and the words in every language (playpage/playpage_src.py), with their mutants
#   enginenow (3.1) what the picture engine says that it does with a video, and why (hades.now.*): every way that a
#             picture goes out, a fidelity that was lowered, and since when (enginenow/enginenow_test.cpp:
#             EngineNow.h); and in the source that every code has its words, the same as the page of the player
#             information where it has them, and that it is told once with what was published
#             (enginenow/enginenow_src.py), with their mutants
#   cache     (2.0) the cache of a video read over the network in several places (issue #51): in three places or
#             more, its memory shared among four zones where two drop at each jump what is asked next
#             (filecache_test.cpp: CacheStrategy.cpp and CircularCache.cpp driven as CFileCache drives them;
#             filecache_src_check.py: CFileCache following the room ahead of the zone in use, and waiting just past
#             the data of a zone for a place read by turns); the zones filled by turns, one at a time in long runs,
#             while the reader goes from zone to zone by itself (cacheturns_test.cpp: the choice of the zone to fill,
#             CDoubleCache::PlanTurns(), the hold of CCircularCache, and CDoubleCache driven as CFileCache drives it:
#             when the turns begin and end, where the reader goes, the runs of zones and what each keeps, what is
#             measured); and the whole of it in real time (netcache_test.cpp: FileCache.cpp, CacheStrategy.cpp and
#             CircularCache.cpp with their threads, a source with the latency of HTTP or SMB, a player that reads as
#             FFmpeg's MP4 demuxer does; one reader reads and seeks the source as Kodi's double cache did, several
#             places read by turns play in time, and a user who jumps about in a film over SMB waits little, with the
#             rule by which VideoPlayer goes on (SourceRate.h) and the reads that grow (ReadSize.h); netcache_check.py
#             runs and judges the scenarios, alone: it is timed);
#             and a file whose opening failed opened again (fileopen_test.cpp: File.cpp with FileCache.cpp and
#             UDFBlockInput.cpp: the implementation of an Open() that failed released, the same CFile opened again
#             after a failure of each kind, and a disc image read again after its server failed once); and the
#             credentials of an address sent to its own server only (credentials_test.cpp: CredentialOrigin.h with
#             HttpSourceMemory.cpp: the server of an address, the options that carry credentials, what the address
#             a redirect led to gets of the first one and what is kept for the first address, as CCurlFile asks for
#             it, and for no other address of its server;
#             credentials_src_check.py: CCurlFile, the stream factory and the probe of a disc image use them); and an
#             address of HTTP as libcurl takes it (httpaddress_test.cpp: HttpAddress.h with HttpSourceMemory.cpp: its
#             spaces and the letters of its path encoded, nothing else, and the memory of the addresses that finds it
#             either way), a server that refused a second connection read over one after a redirect too, and no scan
#             of the timeline on a connection of its own there (onecon_src_check.py); and a disc image read for
#             30 s where its address redirected to, without asking the address again, and the address asked
#             where that fails (knownredirect_test.cpp: FindRecentRedirect() of HttpSourceMemory.cpp;
#             knownredirect_src_check.py: CCurlFile); what the memory of the addresses learns of an address taken
#             again by a request with the same credentials only, by their fingerprint (knownredirect_test.cpp,
#             credentials_test.cpp, credentials_src_check.py)
#   discimage (2.0) a disc image that an address of the internet led to, opened by the stream factory as one on a
#             disk: the factory once more with where the address leads, whose own branch of a disc image takes it
#             (fix/discimage_src_check.py), UDF inputs closed on shutdown (fix/udf_lifetime_test.cpp),
#             and returning to a video folder after a failure to reach its SMB server
#             (fix/gen_video_share.py and fix/video_share_test.cpp), with their mutants
#   converter (2.0) Dolby Vision through a DisplayPort to HDMI converter or a passive dual-mode adaptor (issue #57):
#             what Automatic, On and Off offer for each verdict of the kernel and each result of the user's test, what
#             the log and the skins are told, who the converter is (DVBRIDGE_DV_CONVERTER_ID of linux-9830), the tests
#             that are kept and their file, when the test starts and what counts as a Yes (DVConverter.h), and a
#             DisplayPort connector of amdgpu offered through either way in, or told why not (DVDualMode.h):
#             output/dvconverter_test.cpp; and in the source (output/declares_src.py), what the display declares
#             for every skin (hades.tv.*, from Kodi's start and again after each hot-plug event) and the test's
#             setting, action, question and strings; with their mutants
#   dv1080    (3.0) native Dolby Vision at 1920x1080 (videoscreen.hadesdv1080): the sizes that it may go out in, the mode
#             that a video gets of random lists of modes (Resolution.cpp), where its picture goes, and the file of the
#             answers (output/dvraster_test.cpp: DVPlaybackPolicy.h, DVViewGeometry.h, DVTrial.h); its setting, and
#             the size of what is drawn over it, in the source (output/dv1080_src.py); with their mutants. Its trial
#             is in the stage "converter" (output/converter_flow_test.cpp)
#   hdr10plusdp (3.0) HDR10+ over DisplayPort on Intel graphics (videoscreen.hadeshdr10plusdp): its setting, that
#             nothing sends or tells of HDR10+ there while it is off, and its texts, in the source
#             (output/hdr10plusdp_src.py), with its mutants. Its trial, and which connectors ask, are in the stage
#             "converter" (output/converter_flow_test.cpp); the driver, in the stage dphdr10plus of linux/run-linux.sh
#   dvprofile20 (3.0) native Dolby Vision of the 3D films that play in 2D (videoscreen.hadesdvprofile20): its setting,
#             where its answer is asked and its texts, in the source (output/dvprofile20_src.py), with its mutants. Which
#             streams it is of is in policy/dvconvert_test.cpp; its trial, in the stage "converter"
#             (output/converter_flow_test.cpp)
#   dvtrydisplay (3.0) Dolby Vision tried on a display whose Dolby Vision block is of an unknown version
#             (videoscreen.hadesdvtrydisplay): its setting, how the kernel is told, that every other display is read as
#             it is, the report and its texts, in the source (output/dvtrydisplay_src.py), with its mutants. (3.1) Also in
#             Low-Latency: what may be set of it by hand, and who tells the kernel. Its trial
#             is in the stage "converter" (output/converter_flow_test.cpp, display_dolby_test.cpp and
#             converter_paths_test.cpp); the kernel, in the stage dvunread of linux/run-linux.sh
#   underscan (2.0) "Ask the TV to show the whole picture" on NVIDIA (videoscreen.hadesaviunderscan): the text of
#             nvidia-modeset.hades_avi_underscan and what is done with the setting, the output turned off and on only
#             where it is on, drives HDMI and no Dolby Vision goes out (output/aviunderscan_test.cpp: AviUnderscan.h);
#             and in the source (output/aviunderscan_src.py) the setting, where it is shown, its reset, its look from
#             PresentRender() and its strings; with their mutants
#   shorterlines (3.1) "Fix a scrambled picture at 24, 25 and 50 Hz" (videoscreen.hadesshorterlines): the modes of those
#             rates with the line of 30 and 60 Hz, and which have one (output/shorterlines_test.cpp: ShorterLines.h);
#             and in the source (output/shorterlines_src.py) the setting, the commit that carries them and goes back
#             from them, and its texts; with their mutants
#   hdrslot   (3.1) "Stop HDR from coming and going with sound (Intel)" (videoscreen.hadeshdrslot): the parameter
#             hdmi_hdr_slot of i915 and xe, where the choice is shown and what is done with it, the output turned off
#             and on only while HDR goes out over HDMI (output/hdrslot_test.cpp: HdrSlot.h); and in the source
#             (output/hdrslot_src.py) the setting, kept for each display, its look from PresentRender(), the one
#             function that turns the output off and on, its texts, and that its values are those of the driver
#             (linux-9907; the driver itself, in the stage hdmihdrslot of linux/run-linux.sh); with their mutants
#   hdr10menus (2.0) "HDR10 for the menus" (videoscreen.hadeshdr10menus): when they start, what ends them, which
#             video takes the output from them and when it gives it back, how Dolby Vision for the menus gives way to
#             them, their static metadata and the wait after a failure (output/hdr10menus_test.cpp: Hdr10Menus.h);
#             and in the source (output/hdr10menus_src.py) the setting, its reset, their order after Dolby Vision for
#             the menus, the hooks of a video's output, their end, the question to keep them and their strings;
#             with their mutants
#   sdrashdr10 (3.0) an SDR video sent in HDR10 (videoscreen.hadessdrashdr10): when it may be, the peak its curve goes
#             towards and the metadata of its picture (output/sdrashdr10_test.cpp: SdrAsHdr10.h); the functions of the
#             window system of the tree that decide it once a video, draw it into a framebuffer of its own and convert it
#             into the window, on llvmpipe with the shaders of the tree (output/sdrashdr10_gl.py: every colour in its
#             place against BT.1886, BT.2087, ST 2084 and the curve in doubles, in full and limited range; the brightest
#             level told is the one drawn; what fails goes out in SDR; off, nothing is asked); and in the source
#             (output/sdrashdr10_src.py) the setting, the renderer, the player information and the strings; with their
#             mutants
#   edidreturn (2.0) a display with Dolby Vision whose EDID is away for a moment as a video starts: which video
#             waits for it, what each look at the kernel's EDID gives, and sequences of looks (a receiver back after a
#             second, a TV that stays off, another TV) (output/edidreturn_test.cpp: EdidReturn.h); and in the
#             source (output/edidreturn_src.py) the wait in DVNewVideo(), without a probe, once per absence, and the
#             look at what came back; the EDID known read under the lock of the looks, which a move to another output
#             takes too; every EDID read letting the next absence be waited for; and a look that reads nothing of
#             the output blocking native output as an EDID not read; with their mutants
#   dp420     (2.0) HDR in YCbCr where RGB would be 8 bits, also through a DisplayPort to HDMI converter
#             (videoscreen.hadeshdr420 2, DVBRIDGE_HDR_YCBCR420 "converter"): the value that Kodi sets for each value
#             of the setting and a chosen colour format, with a driver that offers "converter" and one that does not
#             (output/dp420_test.cpp: drm/DVBridgeLink.h); and in the source (output/dp420_src.py) both places that
#             set it, the "deep" of the HDR10 tunnel on HDMI only, the value in the settings, its strings and what the
#             player information says of it; with their mutants
#   linkdither (2.0) HDR that leaves an Intel pipe as RGB at 8 bits, dithered by Kodi into those 8 bits in the scale
#             of the pipe (output/linkdither_test.cpp: LinkDither.h, every combination of its facts, the renderer's
#             part, and the quantiser run as the shader runs it: 4c in the window for every code c, sent as c by a pipe
#             that truncates and by one that rounds); and in the source (output/linkdither_src.py) where the window
#             system decides it, from which facts, where the renderer takes it, which pass dithers, the quantiser in
#             every dither of the renderer and in both shaders; with their mutants
#   guiinfo   dialog cancellation, overlapping requests and the selection returned to each caller
#             (guiinfo/dialog_requests_test.py), control lifetimes, list notifications, mode confirmation,
#             the frame clock and waking the input and PVR workers
#             (2.0) the infos read on other threads (an add-on, JSON-RPC, a job) with the frame move guard held
#             where they read the windows, the controls, the focused item or the display, in the source
#             (guiinfo/guiinfo_src.py: every info of the controls provider in IsWindowsInfo() and its three
#             functions held from their start; every read of the interface in the other providers and in
#             CGUIInfoManager after the guard; the interpreter lock of a Python thread let go while it waits for the
#             guard; the main thread letting others in while it waits for a script or for the writer of a
#             setting), with its mutants; tools/regress/conc/guiinfo.sh runs the reads with ThreadSanitizer
#   jobs      (2.0) the images of the GUI that are not cached, fetched by jobs of their own: Kodi's own
#             TestJobManager.cpp with its tests of PRIORITY_FETCH (an allowance of its own, as many at once as
#             PRIORITY_NORMAL, never paused, neither taking from the other levels nor taken from), and
#             jobs/largetexture_test.cpp (GUILargeTextureManager.cpp over the job manager, with a texture cache of
#             the test whose fetches wait as on a slow server: the cached images shown while the fetches wait, no
#             more fetches at once than before, each image fetched once, a release cancelling its fetch, a cached
#             copy that does not load fetched as before), each with address and undefined and with thread
#             sanitizers (jobs/jobs_build.sh), with their mutants. The shutdown reporter runs on a test clock
#             with the same two sanitizers (jobs/stop_steps_test.cpp). What the window of the videos does with the
#             changes that arrive while a thumbnail loads (jobs/video_updates_test.cpp, with the code that
#             jobs/video_updates_gen.py takes from the tree): no item in use is read, each change once and in order.
#             (3.1.1) The cleaning of the images that nothing uses (jobs/cleaner_test.cpp) as another profile is loaded
#             or Kodi ends: it ends there, clears nothing of the other one and is not waited for
#   kept      (2.0) in the source, what an update took away and Hades keeps (fix/kept_src.py): with the
#             protocol option verifypeer=false, curl's host name check off together with the peer check, and
#             only then (curl 8.24.0 no longer takes the name from the common name of a certificate); on x86, the
#             DRM PRIME settings kept in the settings, at the expert level while the decoder is off (Kodi
#             214b6bd hid them), with their mutants
#   activearea (2.0) the zoom to the active area of a Dolby Vision video (issue #63): Kodi's own
#             TestActiveAreaZoom.cpp (ActiveAreaZoom.cpp: the area zoomed to picture by picture, a cut the RPU marks
#             taken with its picture and marks on every picture taken as none, more of the picture taken at its second
#             picture of four, less of it after a second, the place of the whole picture, the subtitles kept in view,
#             the player information; with the bridge's reading of the level 5 block, dvbridge_l5area.c and
#             dvbridge_l5check.h, and the FFmpeg of the bridge) and video/activearea3d_test.cpp (no zoom on a picture of
#             two views: a frame of MVC or MV-HEVC packed side by side has stereo flags, its base view alone in 2D has
#             none, and any stereo flag keeps Kodi's own place, in the source), with their mutants
#   viewing   (3.0) what a person sees around a video and of the PC: the fans and temperatures of System information
#             (viewing/hwmon_test.cpp, with the hwmon devices of a desktop PC in a folder), the wait for a slow display
#             (viewing/display_wait_test.cpp) and the badges of a video that starts (viewing/start_badges_test.cpp),
#             how each one is wired in the source, with their mutants
#   upnp      (3.0) Kodi's player on a UPnP renderer (upnp/renderer_test.cpp) with its Neptune and Platinum, against a
#             renderer made here: replies that are late or never come, one stop, the deadline, the next song queued; and
#             the playlists folder that its server and the remote access look for. (3.1) The subscriptions of Platinum's
#             control point to the events of a device that leaves the network (upnp/subscription_test.cpp)
#   announcers (3.1) those who are announced to, as they leave, with Kodi's own announcements, threads and jobs: the CEC
#             adapter with a libCEC made here (announcers/cec_threads_test.cpp), its connection reopened or the adapter
#             taken away while an announcement is handled, while it opens and while it is reopened already; and the
#             AirPlay server (announcers/airplay_threads_test.cpp) stopped as it starts and while it handles an
#             announcement or a request
#   vaapisteps (3.1) the thread that prepares VAAPI's pictures and the decoder that waits for them, with a driver made
#             here (fix/vaapi_steps_test.cpp): no sleep between the steps of a picture, no picture that is ready waited
#             for, nothing after an error; and Kodi's tests of its events (TestEvent.cpp), one asked without a wait
#             among them
#   squarepixels (3.1) films whose file says a rounded shape, pixel for pixel (video/square_pixels_test.cpp)
#   lightbar (3.1) the light on the front of a Steam Machine (lightbar/light_bar_test.cpp)
#   savedfiles (3.1.1) the files of the settings, stopped at any step of a save and with any of them failing, on a disk with
#             no room too (settings/safefile_test.cpp); and what Kodi does with one that is damaged
#             (settings/kept_test.cpp): its copy, or the parts that are whole, for the settings, the sources, the
#             passwords and the list of profiles, which is saved once
#   databases (3.1.1) the library and the other databases after the power went, or the disk was full, while Kodi created
#             them or brought them up to date, stopped before each change that SQLite makes to the disk
#             (databases/databases_test.cpp): the start always ends, with the library that there was
#   fromoutside (3.1.1) the settings, the skin and the profiles as JSON-RPC changes and reads them while the interface is
#             drawn (outside/outside_test.cpp), with the messenger and the threads of Kodi: in the thread of the
#             interface, with nobody left waiting; the profile that was asked for, and not its place in the list
#   adaptcolour (3.1) a stream that goes from HDR10 to HLG or SDR and back (output/adaptcolour_test.cpp): only its HDR10
#             is adapted to the display, and Dolby Vision is made only of pictures of the transfer it was opened with
#   smbservers (3.0) the servers that smb:// lists (Kodi's TestSMBWSDiscoveryUtils and TestSMBZeroconfServers): the ones
#             that answer WS-Discovery without the printers, and the ones that mDNS announces, each once; and the
#             connections of a server (Kodi's TestSMBContextPool): how many, whose, and when a call would wait
#   photos    (3.0) the moving photos of a phone (Live Photo, Motion Photo): Kodi's MotionPhoto.cpp with its own tests, and
#             what Hades adds (photos/photos_test.cpp): asked once, the clips off, nothing in the library, the clip in SDR
#   discextras (3.0) the extras of a Blu-ray: what its titles play (MovieObject.bdmv), the names of its project, and an
#             image read once and without holding up its menu, with Kodi's own tests of each (disc/extras_build.sh)
#   nfs       (3.0) Kodi's NFS client with the libnfs of the image, over an NFSv3 server made here (nfs/nfs_test.cpp): its
#             reads ahead, its connections, a server that takes one, one that falls silent or is gone (what waits for it,
#             what gives up, what Stop ends), and the links of a folder in the libraries
#   pictureextras (3.0) what a picture is given besides being drawn as it is: the rules (extras/extras_test.cpp: when the
#             bands of 8-bit SDR are smoothed, which sharpness counts, the places of the non-linear stretch, what a GPU
#             that does not keep up loses first), the passes on the software OpenGL ES (extras/extras_gl_test.cpp: never
#             more than half a code from the video, grain, texture and edges as they are, no halo), and in the source
#             where they are used (extras/extras_src.py: never in native Dolby Vision, nothing where they are off)
#   binaural  (3.1) the surround of headphones (binaural/binaural_test.cpp): the bass of each speaker as loud as the rest,
#             the two ears as they were measured, the LFE at its level, blocks of any size, a seek, the end, full scale
#             between the samples too, the speakers overhead where they are, another head while it plays,
#             and (otheroutput) which change of the output of the settings turns the headphones off
#   ears      (3.1) the head that a person brings for the headphones (ears/ears_test.cpp): the format of its file as three
#             programs write it and with thousands of bytes changed, the time and the level of each ear beside a head that
#             is known by its formula, why a file is of no use, what is kept in the profile, the sound to try it, and the heads
#             of real people that Hades has; the questions that find the one of somebody, as a phone asks for them and as they
#             are heard (ears/ask_test.cpp); and that the heads are what audio/heads_bank.py makes of the measurements
#   measure   (3.1) the room measured with a microphone: in rooms that are made up, with echoes, noise, other clocks and bad
#             microphones (measure/measure_test.cpp); the microphones that ALSA has, with cards that are made up
#             (measure/microphone_test.cpp); what a phone asks for (measure/web_test.cpp); and with the whole engine, that
#             nobody else sounds and nothing is in the way, from end to end (audio/engine_measure.cpp)
#   compare   (3.0) two picture profiles compared over a video: its rules (compare/compare_test.cpp), its window with
#             stand-ins for Kodi's (compare/compare_dialog_test.cpp), the mapping made again when the profile of the
#             video changes (compare/reread_test.cpp), and where the source starts and ends it, with their mutants
#   skins     (3.0) what a skin may ask for: the view that each content opens with, the first real item of a folder,
#             System information in two columns, the letters of the windows of Hades; the mosaic of a folder of photos;
#             the dialog of a script that a new skin has deleted (skins/), with their mutants
#   cuedocument (3.0) Kodi's TestCueDocument with its real items, tags and archives (audio/music/document_build.py): the
#             songs of a cue sheet inside a file or beside it, and what an item that is copied or replaced keeps of it; and the
#             ReplayGain that CAudioDecoder gives each song (audio/music/song_gain.cpp)
#   opusgain  (3.0) the level of Opus files with ReplayGain (audio/music/opus_gain.cpp): the tags of RFC 7845 read by
#             Kodi with its TagLib, and the gain of the header, which FFmpeg applies, counted once
#   log       (3.0) the thread that writes the log, so that a slow disk does not stop the sound (issue #75): Kodi's
#             TestLogQueue (LogQueue.h, QueuedLogSink.h) with address and with thread sanitizers, Kodi's own log with it
#             (log/log_kodi.cpp: utils/log.cpp on a disk that is slow or stops), and the end of the log of a Kodi that
#             crashed or was killed, also in the crash report (log/log_end_test.sh: kodi.sh, kodi.service and
#             kodi-log-finish; the same without the last must fail its 8 checks)
#   threads   (3.1) the threads of a decoder that no card helps (threads/threads_test.cpp): which decoders those are in
#             the FFmpeg of the recipe, how many and of which kind, and ProRes, DNxHD and FFV1 decoded with them, the same
#             pictures as with one and without a delay
#   filmversions (3.1) a film listed as the folder of its versions (library/filmversions_test.cpp): what selecting it does
#             in the library, on Home and in the favourites, for each action, and that it is queued once
#   assets    (3.1.1) the versions and the extras of a movie that is not in the library (library/assets_test.cpp): they
#             are not asked for, and it is said; the window of the versions always has an item selected; and Estuary and
#             the skin of Hades offer them only of a movie of the library
#   forcedonly (3.1) what shows with the subtitles set to "Forced only" (video/forcedonly_test.cpp), with the predicates of
#             the player: the films of xbmc/xbmc#28117, more tracks, files beside the film, the audio changed; and the number
#             of a disc's track chosen while the disc waited in its menu
#   resethades (3.1) the reset of the settings of Hades (ux/resethades_test.cpp), with its own code and lists over settings of
#           the test: what each answer puts back (what is known of the display, the projector and the phones only when it is
#           asked for), the options of the start last and after a save, nothing while something plays, and a file that cannot
#           be written is said. And the notices where there is no output or upscaler to choose. Its mutants must fail it.
#   discstreams (3.1) the audio and the subtitle of a Blu-ray (video/discstreams_test.cpp), with the code of the player over
#             a disc of the test: through its menus, those of its program from the first playlist on; one title opened
#             directly, those of the preferences; and a subtitle file beside the film, of pictures or of text, over each next stream
#   playback  (3.1) the player's own seeks, which never take the place of one that was asked for (video/ownseek_test.cpp);
#             the start of its clock after a jump with the sound set later or sooner (video/sounddelay_test.cpp);
#             two pictures of a joined disc that share a time (video/sharedtime_test.cpp); a picture
#             subtitle side by side on a display set to 3D by hand (video/stereopair_test.cpp); a pause of the
#             program of a Blu-ray and those of the viewer, each told to the other (video/discpause_test.cpp);
#             what the user is told of DTS to a display that does not declare it (video/dtsnotice_test.cpp);
#             the line of the log with all that decides how a sound track goes out (video/trackline_test.cpp);
#             the light and the colours of picture subtitles in SDR and in HDR videos, and the pixels of those that are
#             drawn into PQ (video/bitmapcolour_test.cpp); when the pages of a Blu-ray menu are on screen, with a player
#             that reads seconds ahead (video/discmenu_test.cpp; what the disc does: ../bdj, menutiming); the keys of
#             the main menu of a disc and of its pop-up menu (video/disckeys_test.cpp); the read of a disc whose program
#             takes its time to go on, and what is asked for meanwhile (video/discread_test.cpp); the layout, the codec and the information that Kodi says
#             of a stream and of an episode, and the remote back before the video after a sleep (video/streamsaid_test.cpp)
# usage: run-kodi-host.sh all | verdict [<log>] | <stage>...      (settings: lib/regress.sh)
# Needs REGRESS_KODI_GIT, REGRESS_LE_BUILD (googletest, swig, TinyXML, libdrm and GLES headers, busybox, CMake and Ninja),
# REGRESS_SOURCES (libplacebo, FFmpeg, LibreELEC-settings, libcec, libultrahdr) and REGRESS_INPUTS (inputs-kodi-host.tsv).
# The windows of output/dvahead_test.cpp: one row per "last 10 s" line of DVBridge in a kodi.log: the set of logs,
# the log, GL_RENDERER, the native output it is in, the time, "last", frames shown, kept, not shown, with GUI
# elements, prepare avg/max, present avg/max, the longest gap, presentations over 1.5 refresh periods, frames ahead,
# flips known, longest flip gap, flips late, GPU avg/max, frames timed, frames standing still (tab separated). The
# runner gives the set as the first 12 hexadecimal digits of the SHA256 of its name.
set -uo pipefail
. "$(dirname "$0")/../lib/regress.sh"
rg_init kodi-host
H=$RG_REGRESS/kodi-host
MUT="$RG_PY $H/mutate.py"
CXX="g++ -std=c++20 -O1 -g -Wall -Wextra"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=undefined"
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0} UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1}
STAGES="existing policy window modes output linkdepth fix own ux overlay stereo capture chroma cefix setup projector permemory devchange video"
SWIG_HADES_LINES=66 # the lines of the generated xbmcaddon module with the text of Hades' typemap
IN=$RG_W/in
VP=xbmc/cores/VideoPlayer/DVDCodecs/Video
GB=xbmc/windowing/gbm
STAGES="$STAGES audio" # (1.3: the audio engine, stage_audio below)

kodi() { rg_kodi || rg_fail "no Kodi tree of $REGRESS_KODI_REF"; }
inputs() { rg_inputs "$H/inputs-kodi-host.tsv" "$IN" > "$RG_W/logs/inputs.log" 2>&1; local e=$?; cat "$RG_W/logs/inputs.log"; return $e; }
# the libdrm headers of the build folder's sysroot, in a folder of their own
drminc() {
  local s=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include d=$RG_SHARED/drminc
  [ -f "$s/xf86drmMode.h" ] && [ -d "$s/libdrm" ] || { echo "no libdrm headers in $s" >&2; return 1; }
  # (made whole under another name, once: a link made again is away for a moment, and the tests build side by side)
  if [ ! -d "$d" ]; then
    local n; n=$(mktemp -d "$d.XXXXXX") && ln -s "$s/xf86drm.h" "$s/xf86drmMode.h" "$s/libdrm" "$n/" || return 1
    mv -T "$n" "$d" 2>/dev/null || rm -r "$n"
  fi
  echo "$d"
}
# the GLES 3 and EGL headers of the build folder's sysroot, in a folder of their own (made once)
glesinc() {
  local s=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include d=$RG_SHARED/glesinc x
  [ -f "$s/GLES3/gl3.h" ] && [ -f "$s/EGL/egl.h" ] && [ -d "$s/KHR" ] || { echo "no GLES 3 or EGL headers in $s" >&2; return 1; }
  mkdir -p "$d" && for x in GLES2 GLES3 EGL KHR; do
    [ "$(readlink "$d/$x")" = "$s/$x" ] || ln -sfn "$s/$x" "$d/$x" || return 1
  done
  echo "$d"
}
# knlinc [mutant]: knl.h, nv_drm_modifier_is_plain_block_linear() and nv_drm_frame_packed_block_linear_row() as the
# patch of the recipe of nvidia-open-kernel-modules at REGRESS_LE_REF adds them (found by its content), in a folder of
# its own; with "mutant", the alignment of the right eye's offset changed from 1024 to 512 bytes (fpeyes_gl must fail)
knlinc() {
  local d=$RG_W/knl${1:+-$1} p=packages/graphics/nvidia-open-kernel-modules/patches f found=
  mkdir -p "$d" || return 1
  for f in $(git -C "$REGRESS_LE_GIT" ls-tree --name-only "$REGRESS_LE_REF" $p/); do
    git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:$f" | grep -q '^+static uint32_t nv_drm_frame_packed_block_linear_row(' ||
      continue
    found=$f
    { printf '#include <stdbool.h>\n#include <stdint.h>\n#define DRM_FORMAT_MOD_VENDOR_NVIDIA 0x03\n'
      git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:$f" |
        awk '/^\+static bool nv_drm_modifier_is_plain_block_linear\(/ { on = 1 }
             on { sub(/^\+/, ""); print } on && /^}$/ { n++ } n == 2 { exit }'
    } > "$d/knl.h" || return 1
  done
  [ -n "$found" ] && grep -q 'nv_drm_frame_packed_block_linear_row' "$d/knl.h" ||
    { echo "no patch of $p adds nv_drm_frame_packed_block_linear_row()" >&2; return 1; }
  if [ "${1:-}" = mutant ]; then
    grep -q '& 1023) == 0' "$d/knl.h" && sed -i 's/& 1023) == 0/\& 511) == 0/' "$d/knl.h" ||
      { echo "the kernel's alignment is not in knl.h" >&2; return 1; }
  fi
  echo "$d"
}
# gbm.h and libdrm's drm_fourcc.h of the build folder's sysroot, in a folder of their own (made once; issue #33)
fpinc() {
  local s=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include d=$RG_SHARED/fpinc
  [ -f "$s/gbm.h" ] && [ -f "$s/libdrm/drm_fourcc.h" ] || { echo "no gbm.h or drm_fourcc.h in $s" >&2; return 1; }
  mkdir -p "$d" || return 1
  [ "$(readlink "$d/gbm.h")" = "$s/gbm.h" ] || ln -sfn "$s/gbm.h" "$d/gbm.h" || return 1
  [ "$(readlink "$d/libdrm")" = "$s/libdrm" ] || ln -sfn "$s/libdrm" "$d/libdrm" || return 1
  # (xf86drm.h: OwnScanout.cpp makes the driver's dumb buffers)
  [ -f "$s/xf86drm.h" ] || { echo "no xf86drm.h in $s" >&2; return 1; }
  [ "$(readlink "$d/xf86drm.h")" = "$s/xf86drm.h" ] || ln -sfn "$s/xf86drm.h" "$d/xf86drm.h" || return 1
  # (and xf86drmMode.h: 1.2.3, the framebuffers of the dumb buffers)
  [ -f "$s/xf86drmMode.h" ] || { echo "no xf86drmMode.h in $s" >&2; return 1; }
  [ "$(readlink "$d/xf86drmMode.h")" = "$s/xf86drmMode.h" ] || ln -sfn "$s/xf86drmMode.h" "$d/xf86drmMode.h" || return 1
  echo "$d"
}
# the headers of FFmpeg of the build folder's sysroot (libavcodec, libavutil), in a folder of their own
ffinc() {
  local s=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include d=$RG_SHARED/ffinc
  [ -f "$s/libavcodec/codec_id.h" ] && [ -f "$s/libavutil/pixdesc.h" ] || { echo "no FFmpeg headers in $s" >&2; return 1; }
  # (made once: the mutants build at once, and a link made again is missing for a moment)
  local x
  mkdir -p "$d" && for x in libavcodec libavutil; do
    [ "$(readlink "$d/$x")" = "$s/$x" ] || ln -sfn "$s/$x" "$d/$x" || return 1
  done
  echo "$d"
}
# the libcec headers of the build folder's sysroot, in a folder of their own
cecinc() {
  local s=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include d=$RG_SHARED/cecinc
  [ -f "$s/libcec/cectypes.h" ] || { echo "no libcec headers in $s" >&2; return 1; }
  mkdir -p "$d" && { [ "$(readlink "$d/libcec")" = "$s/libcec" ] || ln -sfn "$s/libcec" "$d/libcec"; } && echo "$d"
}
# lang/tags_test.cpp with Kodi's own language tags, its registry of subtags and its strings on the stubs of lang/tagstubs
# (Kodi's files built without -Werror: their warnings are Kodi's own). RegExp.cpp and StringUtils.cpp are built from a copy,
# so that the headers beside them are those of the stubs; of the files that are not all about this only what is used is
# linked, which the sanitizers would not let: they are built without them
lang_tags_build() { # <Kodi tree> <folder> <lang>
  local X=$1/xbmc D=$2 s=$3 f only
  local t=$REGRESS_LE_BUILD/toolchain
  local I="-I $s/tagstubs -I $X -I $X/platform/linux -I $X/platform/posix -isystem $t/include
    -idirafter $t/x86_64-libreelec-linux-gnu/sysroot/usr/include"
  local O="-DTARGET_POSIX -DTARGET_LINUX -DHAVE_NEW_CROSSGUID -DFMT_HEADER_ONLY"
  [ -f "$t/lib/libpcre2-8.a" ] || { echo "no PCRE2 in $t"; return 1; }
  $RG_PY "$s/tags_gen.py" "$1" "$D" || return 1
  only="-ffunction-sections -fdata-sections"
  # shellcheck disable=SC2086
  for f in "$X"/utils/{LanguageTag,LanguageVariety,Utf8Utils}.cpp "$X"/platform/posix/threads/RecursiveMutex.cpp \
           "$X"/utils/i18n/{Bcp47,Bcp47Formatter,Bcp47Parser,Iso3166_1,Iso639,Iso639_1,Iso639_2}.cpp "$X"/utils/i18n/Bcp47Registry/*.cpp; do
    $CXX $SAN $O $I -c "$f" -o "$D/$(basename "$f" .cpp).o" || return 1
  done
  cp "$X/utils/RegExp.cpp" "$X/utils/StringUtils.cpp" "$D/" || return 1
  # shellcheck disable=SC2086
  for f in RegExp StringUtils; do
    $CXX $only $O -I "$s/tagstubs/utils" -I "$X/utils" $I -c "$D/$f.cpp" -o "$D/$f.o" || return 1
  done
  # shellcheck disable=SC2086
  $CXX $only $O $I -c "$X/utils/LangCodeExpander.cpp" -o "$D/LangCodeExpander.o" &&
    $CXX ${WERR:-} $SAN $O $I -I "$D" -c "$s/tags_test.cpp" -o "$D/test.o" &&
    $CXX $SAN -Wl,--gc-sections "$D"/*.o "$t/lib/libpcre2-8.a" -o "$D/t"
}
# googletest of the build folder (libfmt's copy), built once
gtest() {
  local gt d=$RG_SHARED/gtest
  gt=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/test/gtest 2> /dev/null | sort | tail -n 1)
  [ -f "$gt/gmock-gtest-all.cc" ] || { echo "no googletest in $REGRESS_LE_BUILD" >&2; return 1; }
  if [ ! -f "$d/gtest-all.o" ] || [ "$(cat "$d/from" 2> /dev/null)" != "$gt" ]; then
    rg_fresh "$d"
    printf '#include <gtest/gtest.h>\nint main(int argc, char** argv)\n{\n  testing::InitGoogleTest(&argc, argv);\n  return RUN_ALL_TESTS();\n}\n' > "$d/main.cpp"
    g++ -std=c++20 -O1 -pthread -w -I"$gt" -c "$gt/gmock-gtest-all.cc" -o "$d/gtest-all.o" > "$d/build.log" 2>&1 &&
      g++ -std=c++20 -O1 -pthread -I"$gt" -c "$d/main.cpp" -o "$d/main.o" >> "$d/build.log" 2>&1 || { cat "$d/build.log" >&2; return 1; }
    echo "$gt" > "$d/from"
  fi
  echo "$gt"
}

# ------------------------------------------------------------------------------------------------- the tests
# Work from one immutable tree per run. A mutant may change a source, a header
# or an include path. Compare preprocessor output, with line markers, before
# using any object from the fresh reference. Link and run every test again.
cefix_ae_build() (
  local dir=$1 tree=$2 ref=$RG_W/t/cefix-ae src pid failed=0 slots=1
  local -a objects=() cc sources jobs=()
  local FF=$FF GT=$GT RG_SHARED=$RG_SHARED
  local a=xbmc/cores/AudioEngine/Utils
  sources=("$a"/test/TestAE{PackIEC61937,StreamParser,ChannelLayout,SoftClamp,PeqText,PeqDesign,PeqImport,PeqProcessor,PeqControl,PeqStore}.cpp
           "$a"/test/TestAE{PcmStore,PcmChain,RoomFile,RoomDesign,RoomProcessor,Speakers,SpeakerTest}.cpp
           "$a"/AE{PeqDesign,PeqImport,PeqProcessor,PeqControl,PeqStore,PackIEC61937,StreamInfo,Util,ChannelInfo}.cpp
           "$a"/AE{PcmFile,PcmChain,Limiter,RoomFile,RoomDesign,RoomConvolver,RoomProcessor,Speakers,SpeakerTest}.cpp
           "$H/cefix/ae_clock.cpp")
  [[ $tree = /* ]] || tree=$PWD/$tree
  [[ $ref = /* ]] || ref=$PWD/$ref
  [[ $dir = /* ]] || dir=$PWD/$dir
  [[ $FF = /* ]] || FF=$PWD/$FF
  [[ $GT = /* ]] || GT=$PWD/$GT
  [[ $RG_SHARED = /* ]] || RG_SHARED=$PWD/$RG_SHARED
  cd "$dir" && ln -sT "$tree" xbmc || return 1
  # shellcheck disable=SC2206
  # (cefix/stubs: the settings that the limiter reads, with Kodi's own values)
  cc=($CXX -DNDEBUG -DHAVE_SSE=1 $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX
      -I "$H/cefix/stubs" -I "$H/fix/stubs" -I xbmc -I xbmc/platform/posix -isystem "$FF/include" -I "$GT")
  compile_source() {
    local src=$1 id=${1##*/} key
    local object=$id.o
    key=$( { printf '%s\0' "${cc[@]}" "$src" && "${cc[@]}" -E -fno-working-directory "$src"; } |
           sha256sum) || return 1
    if [[ $dir != "$ref" && -f $ref/$id.key && $key = "$(<"$ref/$id.key")" ]]; then
      ( cd "$ref" && sha256sum --check --status "$id.sha256" ) || return 1
      ln -sT "$ref/$object" "$object" || return 1
      echo "reuse $src"
    else
      "${cc[@]}" -c "$src" -o "$object" || return 1
      if [[ $dir = "$ref" ]]; then
        sha256sum "$object" > "$id.sha256" && printf '%s\n' "$key" > "$id.key" || return 1
      fi
      echo "built $src"
    fi
  }
  # The reference runs alone. Mutants already run in parallel outside this function.
  if [[ $dir = "$ref" ]]; then
    slots=$RG_JOBS
    (( slots <= 4 )) || slots=4
  fi
  for src in "${sources[@]}"; do
    objects+=("${src##*/}.o")
    if (( slots <= 1 )); then
      compile_source "$src" || return 1
    else
      compile_source "$src" &
      jobs+=("$!")
      if (( ${#jobs[@]} == slots )); then
        wait "${jobs[0]}" || failed=1
        jobs=("${jobs[@]:1}")
      fi
    fi
  done
  for pid in "${jobs[@]}"; do wait "$pid" || failed=1; done
  (( failed == 0 )) || return 1
  "${cc[@]}" "${objects[@]}" "$RG_SHARED/gtest/main.o" "$RG_SHARED/gtest/gtest-all.o" \
    "$FF/lib/libswresample.a" "$FF/lib/libavutil.a" -lm -o t
)

# A filtered or duplicated run must not pass as the whole audio suite.
cefix_ae_cases() {
  local a=$KT/xbmc/cores/AudioEngine/Utils/test
  awk '
    FILENAME != report {
      if ($0 ~ /^TEST(_F)?\([A-Za-z0-9_]+, [A-Za-z0-9_]+\)$/) {
        sub(/^TEST(_F)?\(/,""); sub(/, /,"."); sub(/\)$/,"")
        if (++expected[$0] != 1) bad=1
        total++
      }
      # (the room correction and the speakers: each of these runs with both)
      else if ($0 ~ /^TYPED_TEST\([A-Za-z0-9_]+, [A-Za-z0-9_]+\)$/) {
        sub(/^TYPED_TEST\(/,""); sub(/\)$/,""); split($0, typed, ", ")
        for (kind=0; kind<2; ++kind) {
          if (++expected[typed[1] "/" kind "." typed[2]] != 1) bad=1
          total++
        }
      }
      next
    }
    /^\[ RUN      \] / { if (!expected[$4] || ++started[$4] != 1) bad=1 }
    /^\[       OK \] / { if (!started[$4] || ++passed[$4] != 1) bad=1 }
    /^\[  PASSED  \] / { if ($4 != total || ++summaries != 1) bad=1 }
    END {
      for (test in expected) if (passed[test] != 1) bad=1
      exit (bad || total < 150 || summaries != 1)
    }
  ' report="$1" "$a"/TestAE{PackIEC61937,StreamParser,ChannelLayout,SoftClamp,PeqText,PeqDesign,PeqImport,PeqProcessor,PeqControl,PeqStore}.cpp \
    "$a"/TestAE{PcmStore,PcmChain,RoomFile,RoomDesign,RoomProcessor,Speakers,SpeakerTest}.cpp "$1"
}

# build <test> <tree> <dir>: the test against a tree into <dir> (<dir>/t and <dir>/build.log); WERR=-Werror for the
# tree as it is (a mutant may leave a parameter unused)
build() {
  local t=$1 K=$2 D=$3 X=$2/xbmc S=$H
  mkdir -p "$D"
  {
    case $t in
      p5always) $CXX $SAN -I $K/$VP -I $X $S/policy/p5always_test.cpp -o $D/t ;;
      policy) $CXX ${WERR:-} -I $K/$VP -I $X $S/policy/policy_test.cpp -o $D/t ;;
      # (Hades 1.2.3: "Play HDR10+ videos as Dolby Vision" in the source: the setting, its take-over and its readers)
      hdr10plus_src) cp $S/policy/hdr10plus_src.py $D/t ;;
      hdr10plus_scene) $RG_PY "$S/policy/hdr10plus_scene.py" "$K" > "$D/source.cpp" &&
                         $CXX ${WERR:-} $SAN -fno-sanitize-recover=all -I "$X" "$D/source.cpp" -o "$D/t" ;;
      gap_src) cp $S/policy/gap_src.py $D/t ;;
      videopasses_missed|videopasses) $CXX ${WERR:-} $SAN -I $X/application $S/policy/${t}_test.cpp -o $D/t ;;
      dvconvert|gap_policy|dualhdr) $CXX ${WERR:-} $SAN -I $K/$VP $S/policy/${t}_test.cpp -o $D/t ;;
      reachable) $CXX ${WERR:-} $SAN -I $K/$VP $S/policy/reachable_test.cpp -o $D/t ;;
      reachable-old-rule) $CXX $SAN -DOLD_RULE -I $K/$VP $S/policy/reachable_test.cpp -o $D/t ;;
      reachable-eager) $CXX $SAN -DEAGER_MODES -I $K/$VP $S/policy/reachable_test.cpp -o $D/t ;;
      anyhz) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/policy/anyhz_test.cpp -o $D/t ;;
      hdr10tunnel) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/policy/hdr10tunnel_test.cpp -o $D/t ;;
      strings) cp $S/policy/projector_strings.py $D/t ;;
      widths) cp $S/policy/measure_es.py $D/t ;;
      libraryselection)
        $RG_PY "$S/window/selection/gen_library_selection.py" "$X" "$D" > "$D/selection.cpp" &&
          $CXX ${WERR:-} -O0 -g0 -pedantic -Wshadow $SAN -fno-omit-frame-pointer \
            -I"$X/filesystem" -I"$D" -I"$S/window/selection" "$D/selection.cpp" -o "$D/t" ;;
      picturelayers)
        $RG_PY "$S/window/layers/gen_layers.py" "$X" > "$D/layers.cpp" &&
          $CXX ${WERR:-} -O0 -g0 -pedantic -Wshadow $SAN -fno-omit-frame-pointer -no-pie \
            -I"$X" -I"$S/window/layers" "$D/layers.cpp" -o "$D/t" ;;
      steploads) $CXX ${WERR:-} -pedantic -Wshadow $SAN -I $K/$GB $S/window/step_loads_test.cpp -o $D/t ;;
      halvingchoice)
        $CXX ${WERR:-} -pedantic -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $K/$GB $S/window/halving_choice_test.cpp -o $D/t ;;
      steporder)
        $CXX ${WERR:-} -g0 -pedantic -Wshadow $SAN -fno-omit-frame-pointer -no-pie \
          -I"$X" "$S/window/step_order_test.cpp" -o "$D/t" ;;
      skinchoice)
        $RG_PY "$S/window/skin_choice_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -O0 -g0 -pedantic $SAN -fno-sanitize-recover=all -fno-omit-frame-pointer \
            -pthread -DTARGET_POSIX -I "$X" -c "$X/platform/posix/threads/RecursiveMutex.cpp" -o "$D/recursive.o" &&
          $CXX ${WERR:-} -O0 -g0 -Wshadow -pedantic $SAN -fno-sanitize-recover=all -no-pie -fno-omit-frame-pointer \
            -pthread -DTARGET_POSIX -I "$X" -I "$D" "$S/window/skin_choice_test.cpp" "$D/recursive.o" -o "$D/t" ;;
      windowpreload) $CXX ${WERR:-} $SAN -I $X/guilib $S/window/windowpreload_test.cpp -o $D/t ;;
      dveos) $CXX ${WERR:-} $SAN -I $K/$GB $S/window/dveos_test.cpp -o $D/t ;;
      eos) RG_BRIDGE_SKIP="dvbridge_fel dvbridge_dmabuf" EXTRA_CF="$SAN" LDEXTRA="$SAN" \
             rg_bridge "$K" "$LP" "$FF" $S/window/eos_test.c $D/t || { cat $D/t.build.log; false; } ;;
      modelist) $CXX ${WERR:-} -Wshadow $SAN -I $X -I $K/$GB $S/modes/modelist_test.cpp -o $D/t ;;
      reslist-address|reslist-thread) $CXX ${WERR:-} -Wshadow -pthread -fsanitize=${t#reslist-} -I $X $S/modes/reslist_test.cpp -o $D/t ;;
      # (a change to another resolution of the mode on the screen keeps the output: RESOLUTION_IN_PLACE, with the
      # source of the tree; -DOLD_RULE, every change sets the mode again, must fail)
      resinplace|resinplace-old-rule) $CXX $([ $t = resinplace ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow \
                  $SAN -DKODI_TREE="\"$K\"" -I $X $S/modes/resinplace_test.cpp -o $D/t ;;
      measurement_queue)
        $RG_PY "$S/output/measurement_queue_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -fno-omit-frame-pointer -no-pie \
            -I "$D" -I "$K/$GB" "$S/output/measurement_queue_test.cpp" -o "$D/t" ;;
      filmarea) # (the active area of a film that has none, as measured: Kodi's functions, with a bridge of the test)
        $RG_PY "$S/output/filmarea_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$K/tools/dvbridge" -I "$X" -I "$K/$GB" \
            "$S/output/filmarea_test.cpp" -o "$D/t" ;;
      delivery)
        $RG_PY "$S/output/delivery_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} $SAN -fno-sanitize-recover=all -I "$D" "$S/output/delivery_test.cpp" -o "$D/t" ;;
      opaquegui) # (the interface alone without its alpha: FlipPage() as the tree has it, with a simulated driver)
        $RG_PY "$S/output/opaquegui_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$X" -isystem "$(drminc)/libdrm" \
            "$S/output/opaquegui_test.cpp" -o "$D/t" ;;
      dvahead|dvrepeatkeep|presentlag) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/${t}_test.cpp -o $D/t ;;
      dualmode|dualmode-table) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB -I $K/$GB/drm $S/output/dualmode_test.cpp -o $D/t ;;
      dvraster) $RG_PY $S/output/dvraster_gen.py $K $D &&
                $CXX ${WERR:-} -Wshadow $SAN -I $D -I $K/$GB/drm -I $X/cores/VideoPlayer/VideoRenderers/HwDecRender \
                  -I $K/tools/dvbridge -I $X $S/output/dvraster_test.cpp -o $D/t ;;
      dvrpu) $RG_PY $S/output/dvrpu_gen.py $K $D &&
             $CXX ${WERR:-} -Wshadow $SAN -I $D -I $K/$VP -I $X $S/output/dvrpu_test.cpp -o $D/t ;;
      dv1080_src) cp $S/output/dv1080_src.py $D/t ;;
      hdr10plusdp_src) cp $S/output/hdr10plusdp_src.py $D/t ;;
      dvtrydisplay_src) cp $S/output/dvtrydisplay_src.py $D/t ;;
      dvprofile20_src) cp $S/output/dvprofile20_src.py $D/t ;;
      dvconverter) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB/drm $S/output/dvconverter_test.cpp -o $D/t ;;
      display) ff=$(ffinc) && printf "%s\n" "$ff" > "$D/ffmpeg" ;;
      converter_precision)
        gles=$(glesinc) && $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -isystem "$gles" \
          "$S/output/converter_precision_test.cpp" /usr/lib/x86_64-linux-gnu/libEGL.so.1 \
          /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o "$D/t" ;;
      converter_paths)
        $RG_PY "$S/output/converter_paths.py" "$K/$GB/drm" > "$D/converter_paths.inc" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$X" -I "$K/$GB/drm" \
            "$S/output/converter_paths_test.cpp" -o "$D/t" ;;
      declares_src) cp $S/output/declares_src.py $D/t ;;
      aviunderscan_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/aviunderscan_test.cpp -o $D/t ;;
      aviunderscan_src) cp $S/output/aviunderscan_src.py $D/t ;;
      shorterlines_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/shorterlines_test.cpp -o $D/t ;;
      shorterlines_src) cp $S/output/shorterlines_src.py $D/t ;;
      hdrslot_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/hdrslot_test.cpp -o $D/t ;;
      hdrslot_src) cp $S/output/hdrslot_src.py $D/t ;;
      hdr_frame|hdr_tunnel|dv_signal|first_draw|tunnel_window)
        $RG_PY "$S/output/$t.py" "$K" > "$D/source.cpp" &&
          $CXX ${WERR:-} -Wno-unused-parameter $SAN -fno-sanitize-recover=all -pthread -I "$X" \
            "$D/source.cpp" -o "$D/t" ;;
      tunnel_window_test)
        gles=$(glesinc) && gcc -std=gnu11 -O2 -g -Wall -Wextra ${WERR:-} -isystem "$gles" -I "$K/tools/dvbridge" \
          -c "$K/tools/dvbridge/dvbridge_gl_pack.c" -o "$D/pack.o" &&
          $CXX ${WERR:-} -Wshadow -O2 $SAN -DKODI_TREE="\"$K\"" -I "$X" -I "$K/tools/dvbridge" -isystem "$gles" \
            "$S/output/tunnel_window_test.cpp" "$D/pack.o" /usr/lib/x86_64-linux-gnu/libEGL.so.1 \
            /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o "$D/t" ;;
      playback_controls|sdr_panel|sdr_window|scaling_time|video_clocks|tunnel_link)
        $RG_PY "$S/output/$t.py" "$K" > "$D/source.cpp" &&
          $CXX ${WERR:-} $SAN -pthread -I "$K" -I "$X" "$D/source.cpp" -o "$D/t" ;;
      hdr10menus_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/hdr10menus_test.cpp -o $D/t ;;
      hdr10menus_src) cp $S/output/hdr10menus_src.py $D/t ;;
      # (3.0: an SDR video sent in HDR10; the functions of the window system that draw it, on llvmpipe, with the curve of
      # tools/dvbridge, of which only what the test asks is linked)
      sdrashdr10_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/sdrashdr10_test.cpp -o $D/t ;;
      sdrashdr10_gl) gles=$(glesinc) && ff=$(ffinc) && $RG_PY $S/output/sdrashdr10_gl.py $K > $D/source.cpp &&
                       gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -ffunction-sections -isystem $ff \
                         -I $K/tools/dvbridge -c $K/tools/dvbridge/dvbridge_graphics.c -o $D/graphics.o &&
                       $CXX ${WERR:-} $SAN -DHAS_GLES=3 -DKODI_TREE="\"$K\"" -I $S/stereo/glstub -I $K/$GB -I $X \
                         -I $K/tools/dvbridge -isystem $gles -isystem $ff $D/source.cpp $D/graphics.o -Wl,--gc-sections \
                         /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm -o $D/t ;;
      sdrashdr10_src) cp $S/output/sdrashdr10_src.py $D/t ;;
      edidreturn_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/edidreturn_test.cpp -o $D/t ;;
      edidreturn_src) cp $S/output/edidreturn_src.py $D/t ;;
      dp420_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/dp420_test.cpp -o $D/t ;;
      dp420_src) cp $S/output/dp420_src.py $D/t ;;
      linkdither_test) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/output/linkdither_test.cpp -o $D/t ;;
      linkdither_src) cp $S/output/linkdither_src.py $D/t ;;
      dvframetest|drmwake) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB/drm $S/output/${t}_test.cpp -o $D/t ;;
      dvframetest-old-rule|presentlag-old-rule) $CXX $SAN -DOLD_RULE $S/output/${t%-old-rule}_test.cpp -o $D/t ;;
      # (Hades: a 3D video and the bridge, Stereo3DVideo.h; -DOLD_RULE the rules before, which must fail)
      stereo3d|stereo3d-old-rule) ff=$(ffinc) && $CXX $([ $t = stereo3d ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow \
                         $SAN -DKODI_TREE="\"$K\"" -I $X -isystem $ff $S/stereo/stereo3d_test.cpp -o $D/t ;;
      sdrcontainer_gl) gles=$(glesinc) && ff=$(ffinc) && $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X \
                         -isystem $gles -isystem $ff $S/output/sdrcontainer_gl_test.cpp \
                         /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (the limited range at the depth of the output; the rule before, the codes of 10 bits for the video and of 8 for
      # the GUI at every depth, must fail)
      limited_range|limited_range-old-rule)
                   gles=$(glesinc) && ff=$(ffinc) &&
                   sed -n '/^  \/\/ black..white of the limited range/,/^  }$/p' $X/rendering/capture/CaptureConvert.cpp \
                     >"$D/expand_range.inc" && [ -s "$D/expand_range.inc" ] &&
                   gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -isystem $gles -I $K/tools/dvbridge \
                     -c $K/tools/dvbridge/dvbridge_gl_pack.c -o $D/pack.o &&
                   $CXX $SAN -isystem $ff -I $X -c $X/cores/VideoPlayer/VideoRenderers/VideoShaders/ConversionMatrix.cpp \
                     -o $D/cm.o &&
                   $CXX $([ $t = limited_range ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -DKODI_TREE="\"$K\"" -I $D \
                     -I $X -I $K/tools/dvbridge -isystem $gles -isystem $ff $S/output/limited_range_test.cpp $D/cm.o \
                     $D/pack.o /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm -o $D/t ;;
      limited_range_src) cp $S/output/limited_range_src.py $D/t ;;
      linkbad_src) cp $S/output/presfix/linkbad_src.py $D/t ;;
      relink_src) cp $S/output/presfix/relink_src.py $D/t ;;
      othersoff_src) cp $S/output/presfix/othersoff_src.py $D/t ;;
      hotplug_src) cp $S/modes/hotplug_src.py $D/t ;;
      artcnn_src) cp $S/upscalers/artcnn_src.py $D/t ;;
      upscaler_src) cp $S/upscalers/upscaler_src.py $D/t ;;
      upscaledv_src) cp $S/upscalers/upscaledv_src.py $D/t ;;
      guiinfo_src) cp $S/guiinfo/guiinfo_src.py $D/t ;;
      upscaler_choice) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/upscalers/upscaler_choice_test.cpp -o $D/t ;;
      # (2.0) a JPEG photo with a gain map: HdrGainMap.cpp with the libultrahdr of its recipe (uhdr_host), the FFmpeg
      # of the bridge and the libjpeg-turbo of the build folder's toolchain
      gainmap|gainmaphr) $CXX ${WERR:-} $SAN -DHAVE_LIBULTRAHDR -I $X -isystem $FFB/include -isystem $UHDR/include \
                 -isystem $REGRESS_LE_BUILD/toolchain/include $S/gainmap/gainmap_test.cpp $X/pictures/HdrGainMap.cpp \
                 $X/pictures/HdrStill.cpp $UHDR/lib/libuhdr.a $REGRESS_LE_BUILD/toolchain/lib/libjpeg.a \
                 $FFB/lib/libswscale.a $FFB/lib/libavutil.a -lm -pthread -o $D/t ;;
      gainmap_src) cp $S/gainmap/gainmap_src.py $D/t ;;
      # (2.0) an AVIF or a HEIF photo with a gain map of ISO 21496-1: HdrGainMapHeif.cpp with the FFmpeg of the tree for
      # them (ff_heif, dav1d_host), libultrahdr of its recipe (uhdr_host) and its internal headers (uhdr_inc), with
      # the warnings Kodi's build makes errors of
      gainmapheif) $CXX ${WERR:-} -Wshadow -Wno-unused-parameter -Wdouble-promotion -Wmissing-field-initializers \
                     -Wsign-compare -Werror=double-promotion -Werror=missing-field-initializers -Werror=sign-compare \
                     $SAN -I $X -isystem $FFH/include -isystem $UHDR/include -isystem $UHDRINC \
                     -isystem $UHDRINC/lib/include -isystem $REGRESS_LE_BUILD/toolchain/include \
                     $S/gainmapheif/gainmapheif_test.cpp $X/pictures/HdrGainMapHeif.cpp $UHDR/lib/libuhdr.a \
                     $REGRESS_LE_BUILD/toolchain/lib/libjpeg.a $FFH/lib/libavformat.a $FFH/lib/libavcodec.a \
                     $FFH/lib/libavutil.a $DAV1D/lib/libdav1d.a -lm -pthread -ldl -o $D/t ;;
      gainmapheif_src) cp $S/gainmapheif/gainmapheif_src.py $D/t ;;
      # (2.0) HDR as RGB at 12 bits on amdgpu: DeepRgb.h and its callers in the tree; OwnScanout.cpp as fpown_gl
      # builds it
      deeprgb) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/deeprgb/deeprgb_test.cpp -o $D/t ;;
      deeprgb_gl) gles=$(glesinc) && fp=$(fpinc) && $CXX $SAN -pthread -DHAS_GLES=3 -DHAS_GBM_MODIFIERS \
                  -I $S/stereo/fpstub -I $S/stereo/glstub -I $X -isystem $gles -isystem $fp -isystem $fp/libdrm \
                  $S/deeprgb/deeprgb_gl_test.cpp $X/windowing/gbm/OwnScanout.cpp /usr/lib/x86_64-linux-gnu/libgbm.so.1 \
                  /usr/lib/x86_64-linux-gnu/libdrm.so.2 \
                  /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      profiles) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/profiles/profiles_test.cpp -o $D/t ;;
      profilevideo) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/profiles/video_test.cpp -o $D/t ;;
      profileeditor)
        $RG_PY "$S/profiles/editor_gen.py" "$K" "$D/editor.cpp" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-omit-frame-pointer -no-pie -I"$X" "$D/editor.cpp" -o "$D/t" ;;
      profileundo) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/profiles/undo_test.cpp -o $D/t ;;
      profiles_src) cp $S/profiles/profiles_src.py $D/t ;;
      # (2.0) the video analyser: its arithmetic, its engine (Kodi's file with the GLES headers of the build folder,
      # on llvmpipe), its source; the picture profiles in a file
      scopes) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/scopes/scopes_test.cpp -o $D/t ;;
      scopes_gl) $CXX ${WERR:-} -Wshadow $SAN -I "$GLINC" -I $X $X/cores/VideoPlayer/VideoRenderers/HadesScopesGL.cpp \
                   $S/scopes/scopes_gl_test.cpp -o $D/t \
                   /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 ;;
      scopes_src) cp $S/scopes/scopes_src.py $D/t ;;
      scopeactions|scopepercentiles|scopedrawer|scopesdr)
        $RG_PY "$S/scopes/${t}_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -pthread -I "$D" \
            -I "$X/cores/VideoPlayer/VideoRenderers" -I "$X" "$S/scopes/${t}_test.cpp" -o "$D/t" ;;
      profilesio) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/scopes/profilesio_test.cpp -o $D/t ;;
      chosen) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/profiles/chosen_test.cpp -o $D/t ;;
      filmfiles)
        $RG_PY "$S/profiles/filmfiles_gen.py" "$K" "$D/filmfiles.cpp" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-omit-frame-pointer -no-pie -I"$X" "$D/filmfiles.cpp" -o "$D/t" ;;
      chosen_src) cp $S/profiles/chosen_src.py $D/t ;;
      summary) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/summary/summary_test.cpp -o $D/t ;;
      summary_src) cp $S/summary/summary_src.py $D/t ;;
      playpage) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/playpage/playpage_test.cpp -o $D/t ;;
      enginenow) sed -n '/^constexpr std::pair<std::string_view, std::wstring_view> ENDS/,/^};/p; /^std::string Sentence(/,/^}/p; /^std::string Together(/,/^}/p' \
                   $X/utils/EngineNowText.cpp > $D/sentence.inc && [ -s $D/sentence.inc ] &&
                   $CXX ${WERR:-} -Wshadow $SAN -I $D -I $X $S/enginenow/enginenow_test.cpp -o $D/t ;;
      enginenow_src) cp $S/enginenow/enginenow_src.py $D/t ;;
      playpage_src) cp $S/playpage/playpage_src.py $D/t ;;
      *_test) $CXX ${WERR:-} -Wshadow $SAN -I $X -I $K/$GB -I $S/output/presfix $S/output/presfix/$t.cpp -o $D/t ;;
      deep_read)
        $RG_PY "$S/linkdepth/deep_read.py" "$K" > "$D/deep.cpp" &&
          $CXX ${WERR:-} $SAN -isystem "$S/stereo/glstub" -idirafter "$X" -pthread "$D/deep.cpp" -o "$D/t" ;;
      linkdepth) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/linkdepth/linkdepth_test.cpp -o $D/t ;;
      linkbpc|outputsaid) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/linkdepth/${t}_test.cpp -o $D/t ;;
      src_check) cp $S/linkdepth/src_check.py $D/t ;;
      # (3.0.1: the colour range, and that of HDR: Kodi's own TestRgbRange.cpp)
      rgbrange) GT=$(gtest) && $CXX ${WERR:-} $SAN -pthread -I $X -isystem $GT $X/windowing/test/TestRgbRange.cpp \
                  $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      render_refused) RG_BRIDGE_SKIP="dvbridge_fel dvbridge_dmabuf" EXTRA_CF="$SAN" \
                        LDEXTRA="$SAN -Wl,--wrap=pl_renderer_get_errors" \
                        rg_bridge "$K" "$LP" "$FF" $S/fix/render_refused_test.c $D/t || { cat $D/t.build.log; false; } ;;
      drmconnector-*) [ -x $D/conn ] || $CXX $SAN -fno-sanitize-recover=all -DHAVE_FORGET -I $S/fix/stubs -I $K/$GB/drm -I $X \
                        -isystem $DRM -isystem $DRM/libdrm $K/$GB/drm/DRMConnector.cpp $K/$GB/drm/DRMObject.cpp \
                        $S/fix/drmconnector_test.cpp -o $D/conn ;;
      retiredkept) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I $X $S/fix/retiredkept_test.cpp -o $D/t ;;
      eofpresentation) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I $X -I $X/cores/VideoPlayer $S/fix/eofpresentation_test.cpp -o $D/t ;;
      hlgreason) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I $X $S/fix/hlgreason_test.cpp -o $D/t ;;
      decoderdrain) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer \
                      $S/fix/decoderdrain_test.cpp -o $D/t ;;
      cecline) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I $X/peripherals/devices $S/fix/cecline_test.cpp -o $D/t ;;
      power_src) cp $S/fix/power_src_check.py $D/t ;;
      drmimmutable) $CXX $SAN -fno-sanitize-recover=all -DKODI_TREE="\"$K\"" -I $S/fix/stubs -I $K/$GB/drm -I $X \
                      -isystem $DRM -isystem $DRM/libdrm $K/$GB/drm/DRMObject.cpp $S/fix/drmimmutable_test.cpp -o $D/t ;;
      vaapi_pool) $RG_PY "$S/fix/vaapi_pool_gen.py" "$K" "$D" &&
                    $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$X" \
                    "$S/fix/vaapi_pool_test.cpp" -o "$D/t" ;;
      vaapi_sync) $RG_PY "$S/fix/vaapi_sync_gen.py" "$K" "$D" &&
                    gcc -std=c11 -O1 -g -Wall -Wextra ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all \
                    -I "$D" -I "$S/../lib/stub" -c "$S/fix/vaapi_sync_fel_test.c" -o "$D/fel.o" &&
                    $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$S/../lib/stub" \
                    "$S/fix/vaapi_sync_test.cpp" "$D/fel.o" -o "$D/t" ;;
      vaapireuse) $RG_PY "$S/fix/vaapi_output_gen.py" "$K" "$D" &&
                    $CXX ${WERR:-} -I "$D" -Wshadow $SAN -fno-sanitize-recover=all -DKODI_TREE="\"$K\"" -I $X -isystem $FF/include \
                    $S/fix/vaapireuse_test.cpp $FF/lib/libavutil.a -lm -o $D/t ;;
      dialnorm) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I $X $S/fix/dialnorm_test.cpp -o $D/t ;;
      video-share)
        $RG_PY "$S/fix/gen_video_share.py" "$K" > "$D/share.cpp" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$X" "$D/share.cpp" -o "$D/t" ;;
      # (no -Werror: Kodi's headers of the file system have parameters that they do not use)
      filecache|cacheturns) file_test "$t" "$X" "$D" ;;
      # (2.0) the translations that the build brings over Kodi's language add-ons and the strings of Hades read
      # from Estuary in every skin: Kodi's own LocalizeStrings.cpp, POUtils.cpp and GUIUtils.cpp on the stubs of
      # lang/stubs (Kodi's files built without -Werror: their warnings are Kodi's own)
      lang-overlay) $CXX $SAN -I $S/lang/stubs -I $X -c $X/resources/LocalizeStrings.cpp -o $D/ls.o &&
                    $CXX $SAN -I $S/lang/stubs -I $X -c $X/utils/POUtils.cpp -o $D/po.o &&
                    $CXX $SAN -I $S/lang/stubs -I $X -c $X/guilib/GUIUtils.cpp -o $D/gu.o &&
                    $CXX ${WERR:-} -Wshadow $SAN -I $S/lang/stubs -I $X $S/lang/overlay_test.cpp $D/ls.o $D/po.o \
                      $D/gu.o -o $D/t ;;
      # (3.0) what the interface calls the language of a film's sound and subtitles, on the names of the tree
      lang-names) $RG_PY $S/lang/names_list.py $K > $D/names_list.inc &&
                  $CXX $SAN -I $S/lang/stubs -I $X -c $X/resources/LocalizeStrings.cpp -o $D/ls.o &&
                  $CXX $SAN -I $S/lang/stubs -I $X -c $X/utils/POUtils.cpp -o $D/po.o &&
                  $CXX $SAN -I $S/lang/stubs -I $X -c $X/guilib/guiinfo/GUIInfoUtils.cpp -o $D/iu.o &&
                  $CXX ${WERR:-} -Wshadow $SAN -I $D -I $S/lang/stubs -I $X $S/lang/names_test.cpp $D/ls.o $D/po.o \
                    $D/iu.o -o $D/t ;;
      # (3.1) the language of a track with its region or its script, from what FFmpeg says of it to who looks for it
      lang-tags) lang_tags_build "$K" "$D" "$S/lang" ;;
      lang-src) cp $S/lang/lang_src_check.py $D/t ;;
      filecache_src) cp $S/fix/filecache_src_check.py $D/t ;;
      # (the real FileCache.cpp with its thread: CThread, the settings and the log of fix/netstubs)
      netcache) $RG_PY "$S/fix/netcache_check.py" --probe "$X/filesystem/FileCache.cpp" "$D/FileCache.cpp" &&
                $CXX $SAN -fno-sanitize-recover=all -DTARGET_POSIX -DTARGET_LINUX -I $S/fix/netstubs \
                  -I $S/fix/cachestubs -I $X -I $X/platform/posix "$D/FileCache.cpp" \
                  $X/filesystem/CacheStrategy.cpp $X/filesystem/CircularCache.cpp $X/filesystem/IFile.cpp \
                  $X/threads/Event.cpp $X/platform/posix/threads/RecursiveMutex.cpp $X/platform/linux/MemUtils.cpp \
                  $S/fix/netcache_test.cpp \
                  -pthread -o $D/t && cp $S/fix/netcache_check.py $D/check.py ;;
      # (the real File.cpp, FileCache.cpp and UDFBlockInput.cpp; the headers of libudfread of the build folder in a
      # folder of their own, not its whole sysroot)
      fileopen) mkdir -p $D/inc/udfread &&
                cp "$REGRESS_LE_BUILD"/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/udfread/*.h \
                  $D/inc/udfread/ &&
                $CXX $SAN -fno-sanitize-recover=all -DTARGET_POSIX -DTARGET_LINUX -I $S/fix/filestubs \
                  -I $S/fix/netstubs -I $S/fix/cachestubs -I $D/inc -I $X -I $X/platform/posix \
                  $X/filesystem/File.cpp $X/filesystem/FileCache.cpp $X/filesystem/CacheStrategy.cpp \
                  $X/filesystem/CircularCache.cpp $X/filesystem/IFile.cpp $X/filesystem/UDFBlockInput.cpp \
                  $X/filesystem/HttpSourceMemory.cpp $X/commons/Exception.cpp $X/threads/Event.cpp \
                  $X/platform/posix/threads/RecursiveMutex.cpp $X/platform/linux/MemUtils.cpp \
                  $S/fix/fileopen_test.cpp -pthread -o $D/t ;;
      credentials) $CXX ${WERR:-} -Wall -Wextra -Wshadow $SAN -fno-sanitize-recover=all -I $S/fix/credstubs \
                     -I $S/fix/netstubs -I $X $X/filesystem/HttpSourceMemory.cpp $S/fix/credentials_test.cpp \
                     -o $D/t ;;
      credentials_src) cp $S/fix/credentials_src_check.py $D/t ;;
      udf-lifetime|udf-lifetime-tsan)
        local sdk="$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr" inc="$D/inc"
        local flags="$SAN" stub
        if [ "$t" = udf-lifetime-tsan ]; then flags=-fsanitize=thread; fi
        mkdir -p "$inc"/{application,filesystem,threads,resources,settings,utils,udfread} &&
          cp "$sdk"/include/udfread/*.h "$inc/udfread/" &&
          cp "$X"/application/AppEnvironment.{cpp,h} "$inc/application/" &&
          cp "$X"/filesystem/{UDFBlockInput,UDFContext}.{cpp,h} "$inc/filesystem/" &&
          for stub in ServiceBroker resources/ResourcesComponent settings/SettingsComponent utils/log \
                      utils/URIUtils URL threads/CriticalSection filesystem/File filesystem/HttpSourceMemory; do
            : >"$inc/$stub.h" || return 1
          done &&
          $CXX ${WERR:-} -Wno-unused-parameter $flags -fno-sanitize-recover=all -DHAS_UDFREAD -I "$inc" \
            -Wl,--wrap=udfread_open_input -pthread "$S/fix/udf_lifetime_test.cpp" "$sdk/lib/libudfread.a" -o "$D/t" ;;
      discimage_src) cp $S/fix/discimage_src_check.py $D/t ;;
      httpaddress) $CXX ${WERR:-} -Wall -Wextra -Wshadow $SAN -fno-sanitize-recover=all -I $S/fix/credstubs \
                     -I $S/fix/netstubs -I $X $X/filesystem/HttpSourceMemory.cpp $S/fix/httpaddress_test.cpp \
                     -o $D/t ;;
      onecon_src) cp $S/fix/onecon_src_check.py $D/t ;;
      knownredirect) $CXX ${WERR:-} -Wall -Wextra -Wshadow $SAN -fno-sanitize-recover=all -I $S/fix/credstubs \
                       -I $S/fix/netstubs -I $X $X/filesystem/HttpSourceMemory.cpp $S/fix/knownredirect_test.cpp \
                       -o $D/t ;;
      knownredirect_src) cp $S/fix/knownredirect_src_check.py $D/t ;;
      bluray_analysis) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I $X -isystem $FFB/include \
                         $S/fix/bluray_analysis_test.cpp $FFB/lib/libavformat.a $FFB/lib/libavcodec.a \
                         $FFB/lib/libavutil.a -lm -pthread -o $D/t ;;
      bluray_analysis_src) cp $S/fix/bluray_analysis_src_check.py $D/t ;;
      kept_src) cp $S/fix/kept_src.py $D/t ;;
      pieces) $RG_PY $S/fix/pieces_gen.py $K $D/gen && $CXX $SAN -fno-sanitize-recover=all -I $D/gen -I $S/fix/stubs \
                -I $K/$GB/drm -I $X -isystem $DRM -isystem $DRM/libdrm $K/$GB/drm/DRMConnector.cpp $K/$GB/drm/DRMObject.cpp \
                $S/fix/pieces_test.cpp -o $D/t ;;
      aesink-*) [ -x $D/aesink-address ] || {
                  $RG_PY $S/fix/aesink_gen.py $K $D/gen &&
                  for san in address thread; do
                    f="-fsanitize=$san"; [ $san = address ] && f=$SAN
                    $CXX -pthread $f -I $D/gen -I $X -I $X/platform/posix -isystem $FF/include $S/fix/aesink_test.cpp \
                      $X/cores/AudioEngine/Utils/AEDeviceInfo.cpp $X/cores/AudioEngine/Utils/AEChannelInfo.cpp -o $D/aesink-$san || return 1
                  done; } ;;
      seek) $CXX ${WERR:-} $SAN -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer -I $X/utils $S/own/seek_test.cpp \
              -o $D/t -lpthread ;;
      # (Kodi's own files built as they are: not with -Werror, which their warnings would stop)
      playerchanges) $RG_PY $S/own/player_changes_gen.py "$K" "$D/callbacks.inc" &&
                       $CXX ${WERR:-} $SAN -I "$D" "$S/own/player_changes_test.cpp" -o "$D/t" ;;
      timelinelists) $CXX $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -I $S/own/speakers_stub -I $X \
                       $X/cores/DataCacheCore.cpp $X/platform/posix/threads/RecursiveMutex.cpp \
                       $S/own/timeline_lists_test.cpp -o $D/t ;;
      speakers) $CXX $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -I $S/own/speakers_stub -I $X $X/cores/DataCacheCore.cpp \
                  $X/platform/posix/threads/RecursiveMutex.cpp $X/cores/AudioEngine/Utils/AEChannelInfo.cpp \
                  $S/own/speakers_test.cpp -o $D/t ;;
      # (Hades: the plan of the speakers, with the host's libswresample of the build folder)
      speakerplan) f=$(ls -d $REGRESS_LE_BUILD/build/ffmpeg-[0-9]*/.x86_64-linux-gnu | head -n 1) &&
                     $CXX ${WERR:-} $SAN -I $X -I $f -I $f/.. $S/own/speaker_plan_test.cpp \
                       $f/libswresample/libswresample.a $f/libavutil/libavutil.a -lm -lpthread -o $D/t ;;
      swig) cp $S/own/swig_check.py $D/t ;;
      gpusensors) $CXX ${WERR:-} -Wshadow $SAN -pthread -I $X/windowing/gbm $S/own/gpusensors_test.cpp -o $D/t ;;
      fadelabel) mkdir -p $D/src $D/stub/guilib/guiinfo $D/stub/utils $D/stub/windowing &&
                   cp $X/guilib/GUIFadeLabelControl.cpp $X/guilib/GUIFadeLabelControl.h $S/ux/fadelabel_depth_test.cpp $D/src/ &&
                   cp $S/ux/fadelabel_stubs.h $D/stub/stubs.h &&
                   for h in GUIControl.h GUILabel.h GUIMessage.h ServiceBroker.h guilib/guiinfo/GUIInfoLabel.h utils/Random.h \
                            windowing/WinSystem.h; do printf '#pragma once\n#include "stubs.h"\n' > $D/stub/$h; done &&
                   g++ -std=c++20 -Wall -O1 $SAN -I $D/stub -I $X $D/src/GUIFadeLabelControl.cpp $D/src/fadelabel_depth_test.cpp -o $D/t ;;
      textbox) mkdir -p $D/src $D/stub/guilib/guiinfo $D/stub/windowing &&
                 cp $X/guilib/GUITextBox.cpp $X/guilib/GUITextBox.h $S/ux/textbox_test.cpp $D/src/ &&
                 cp $S/ux/textbox_stubs.h $D/stub/stubs.h &&
                 sed -n -e '/^void CAnimation::Animate(/,/^}$/p' -e '/^void CAnimation::ResetAnimation(/,/^}$/p' \
                        -e '/^void CAnimation::QueueAnimation(/,/^}$/p' \
                        -e '/^std::pair<unsigned int, unsigned int> CAnimation::Times(/,/^}$/p' "$X/guilib/VisibleEffect.cpp" > "$D/src/textbox_animation.inc" &&
                 for h in GUIControl.h GUILabel.h GUITextLayout.h GUIMessage.h GUIInfoManager.h ServiceBroker.h tinyxml.h \
                          guilib/GUIComponent.h guilib/HadesLook.h guilib/guiinfo/GUIInfoLabel.h guilib/guiinfo/GUIInfoLabels.h \
                          windowing/WinSystem.h; do printf '#pragma once\n#include "stubs.h"\n' > $D/stub/$h; done &&
                 g++ -std=c++20 -Wall -O1 $SAN -I $D/stub -I $X $D/src/GUITextBox.cpp $D/src/textbox_test.cpp -o $D/t ;;
      audio-follow) $CXX -pthread -I $GT -I $X -c $X/cores/AudioEngine/Sinks/test/TestActiveAEFollowDisplay.cpp -o $D/t.o &&
                      g++ -pthread -o $D/t $D/t.o $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o ;;
      # (Hades, issue #24: the outputs that the windowing system keeps lit for a sound, hades-keep-outputs and the
      # device of an output that the user chose: DRMSoundOutputs.h, ActiveAEKeptOutputs.h)
      audio-kept) $CXX -pthread -I $GT -I $X -c $X/cores/AudioEngine/Sinks/test/TestActiveAEKeptOutputs.cpp -o $D/t.o &&
                    g++ -pthread -o $D/t $D/t.o $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o ;;
      offsets) $CXX $SAN -pthread -I $S/stereo/stub -I $X -I $X/cores/VideoPlayer/DVDDemuxers -I $GT \
                 $X/cores/VideoPlayer/DVDDemuxers/test/TestBlurayOffsetMetadata.cpp $X/cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.cpp \
                 $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      # (Kodi's own files and tests as they are: not with -Werror)
      capture-convert) $CXX $SAN -pthread -I $S/capture/stub -I $X -isystem $FFB/include -I $GT \
                         $X/rendering/capture/test/TestCaptureConvert.cpp $X/rendering/capture/CaptureConvert.cpp \
                         $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o $FFB/lib/libswscale.a $FFB/lib/libavutil.a \
                         -lm -o $D/t ;;
      # (Hades: the frame of the video at its own size; Kodi's own capture files as they are: not with -Werror)
      video-frame) $CXX $SAN -pthread -I $X -I $GT $X/rendering/capture/test/TestVideoFrameCapture.cpp \
                     $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      # (2.0, issue #63: the zoom to the active area, Kodi's TestActiveAreaZoom.cpp with the bridge's reading of the
      # level 5 block, and no zoom on a picture of two views)
      activearea) gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} $SAN -I $K/tools/dvbridge -isystem $FFB/include \
                    -c $K/tools/dvbridge/dvbridge_l5area.c -o $D/l5area.o &&
                  $CXX ${WERR:-} $SAN -pthread -DHAVE_DVBRIDGE -DKODI_TREE="\"$K\"" -I $X -I $K/tools/dvbridge \
                    -isystem $GT -isystem $FFB/include $X/cores/VideoPlayer/test/TestActiveAreaZoom.cpp \
                    $S/video/activearea3d_test.cpp $X/cores/VideoPlayer/VideoRenderers/ActiveAreaZoom.cpp \
                    $X/cores/VideoPlayer/VideoRenderers/RenderFlags.cpp $D/l5area.o \
                    $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      videoframe_gl) gles=$(glesinc) && $CXX $SAN -pthread -DHAS_GLES=3 -I $S/capture/stub -I $S/stereo/glstub -I $X \
                       -isystem $gles -isystem $FFB/include $S/capture/videoframe_gl_test.cpp \
                       $X/rendering/capture/CaptureOwnSize.cpp $X/rendering/capture/CaptureReadback.cpp \
                       $X/rendering/capture/CaptureConvert.cpp $FFB/lib/libswscale.a $FFB/lib/libavutil.a \
                       /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm -o $D/t ;;
      videoframe_src) cp $S/capture/videoframe_src.py $D/t ;;
      screenshot_numbers) $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$X" \
                             "$S/capture/screenshot_numbers_test.cpp" -o "$D/t" ;;
      dv_capture) $RG_PY "$S/capture/dv_capture.py" "$K" > "$D/source.cpp" &&
                    $CXX ${WERR:-} $SAN -fno-sanitize-recover=all "$D/source.cpp" -o "$D/t" ;;
      # (2.0) the PNG of an HDR screenshot with FFmpeg's encoder, with every patch and without ffmpeg-9340
      pngmeta|pngmeta-without-9340)
        p=$([ $t = pngmeta ] && echo "$FFPNG" || echo "$FFPNG0")
        $CXX ${WERR:-} $SAN -I $X -isystem $p/include $S/capture/pngmeta_test.cpp \
          $p/lib/libavcodec.a $p/lib/libavutil.a -L$REGRESS_LE_BUILD/toolchain/lib \
          -Wl,-rpath,$REGRESS_LE_BUILD/toolchain/lib -lz -lm -pthread -o $D/t ;;
      cec-keys) $CXX $SAN -pthread -I $X -isystem $CEC -I $GT $X/peripherals/test/TestPeripheralCecKeys.cpp \
                  $X/peripherals/test/TestPeripheralCecPicture.cpp $X/peripherals/test/TestPeripheralCecState.cpp \
                  $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      aus) $CXX $SAN -I $S/stereo/stub -I $X/cores/VideoPlayer/DVDDemuxers $S/stereo/aus_test.cpp \
             $X/cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.cpp -o $D/t ;;
      depth) $RG_PY $S/stereo/depth_gen.py $K $D/gen && $CXX $SAN -I $S/stereo/stub -I $X/cores/VideoPlayer/DVDDemuxers \
               $D/gen/depth_test.cpp $X/cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.cpp -o $D/t ;;
      autodepth|autodepth-old-rule)
        $RG_PY $S/stereo/depth_gen.py $K $D/gen && $CXX $([ $t = autodepth ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
          -I $D/gen -I $X/cores/VideoPlayer/VideoRenderers $S/stereo/autodepth_test.cpp \
          $X/cores/VideoPlayer/VideoRenderers/StereoDepth.cpp -o $D/t ;;
      autodepth_gl) gles=$(glesinc) && $CXX ${WERR:-} $SAN -pthread -DHAS_GLES=3 -I $S/stereo/glstub -I $X \
                      -I $X/cores/VideoPlayer/VideoRenderers -isystem $gles $S/stereo/autodepth_gl_test.cpp \
                      $X/cores/VideoPlayer/VideoRenderers/StereoDepth.cpp $X/cores/VideoPlayer/VideoRenderers/StereoDepthCapture.cpp \
                      $X/cores/VideoPlayer/VideoRenderers/StereoDepthMeter.cpp /usr/lib/x86_64-linux-gnu/libEGL.so.1 \
                      /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      hdrdepth_gl) gles=$(glesinc) && $CXX ${WERR:-} $SAN -pthread -DHAS_GLES=3 -DKODI_TREE="\"$K\"" \
                     -I $S/stereo/glstub -I $X -I $X/cores/VideoPlayer/VideoRenderers -isystem $gles \
                     $S/stereo/hdrdepth_gl_test.cpp $X/cores/VideoPlayer/VideoRenderers/StereoDepth.cpp \
                     $X/cores/VideoPlayer/VideoRenderers/StereoDepthCapture.cpp \
                     $X/cores/VideoPlayer/VideoRenderers/StereoDepthMeter.cpp /usr/lib/x86_64-linux-gnu/libEGL.so.1 \
                     /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (issue #34: the GUI's FBO of the HDR composite over frames; -DOLD_RULE the clear before, which must fail)
      # (2.0, issue #53: an add-on that draws into the window's framebuffer while the GUI goes into the FBO;
      # -DOLD_RULE nothing done, as before, which must fail)
      addondraw_gl|addondraw_gl-old-rule)
        gles=$(glesinc) && $CXX $([ $t = addondraw_gl ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -DHAS_GLES=3 \
          -DKODI_TREE="\"$K\"" -I $S/stereo/glstub -I $X -isystem $gles $S/stereo/addondraw_gl_test.cpp \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (2.0: a batch of the GUI's text drawn with the attribute locations of another shader, GL_INVALID_VALUE that
      # libplacebo took for its own error; -DOLD_RULE LastEnd() as it was, which must fail)
      fontbatch_gl|fontbatch_gl-old-rule)
        gles=$(glesinc) && $RG_PY -c "import sys; s = open(sys.argv[1], encoding='utf-8').read(); a = s.index('void CGUIFontTTFGLES::LastEnd()\n{'); open(sys.argv[2], 'w', encoding='utf-8').write(s[a:s.index('\n}\n', a) + 3])" \
          $X/guilib/GUIFontTTFGLES.cpp $D/lastend.inc && \
          $CXX $([ $t = fontbatch_gl ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -DKODI_TREE="\"$K\"" -I $D -isystem $gles \
          $S/overlay/fontbatch_gl_test.cpp /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 \
          -o $D/t ;;
      # (2.0, issue #50: the OSD over a 2D video, also in a frame whose GUI is not composited; -DOLD_RULE the video drawn
      # in the GUI pass by a GUI layer only, as before, which must fail)
      osdgui_gl|osdgui_gl-old-rule)
        gles=$(glesinc) && gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -c -I "$gles" -I $K/tools/dvbridge \
          $K/tools/dvbridge/dvbridge_gl_pack.c -o $D/pack.o && \
          $CXX $([ $t = osdgui_gl ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -DHAS_GLES=3 -DKODI_TREE="\"$K\"" \
          -I $S/stereo/glstub -I $X -I $K/tools/dvbridge -isystem $gles $S/stereo/osdgui_gl_test.cpp $D/pack.o \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm -o $D/t ;;
      guifbo_gl|guifbo_gl-old-rule)
        gles=$(glesinc) && $CXX $([ $t = guifbo_gl ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -pthread -DHAS_GLES=3 \
          -DKODI_TREE="\"$K\"" -I $S/stereo/glstub -I $X -isystem $gles $S/stereo/guifbo_gl_test.cpp \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (issue #34: a 3D video gone back to 2D and the bridge, with Kodi's RenderFlags.cpp; -DOLD_RULE the rule before)
      # (1.2.2: the subtitles of a 3D output, the Atmos badge, holding Start, a 3D Dolby Vision video in the player
      # information; -DOLD_RULE the pixel ratio of libass as before)
      pc3d|pc3d-old-rule) $CXX $([ $t = pc3d ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -DKODI_TREE="\"$K\"" \
                         -I $S/stereo/glstub -I $X \
                         $S/stereo/pc3d_test.cpp -o $D/t ;;
      # (1.2.3: 3D subtitles and bitmaps of their shape, the stop of 3D, fewer lines told, the waits of a source)
      # (3.0: the eyes of a 3D output swapped, and those of a film inverted)
      ui3d_src) cp $S/stereo/ui3d_src.py $D/t ;;
      swapeyes) $RG_PY $S/stereo/swapeyes_gen.py $K $D/gen && $CXX ${WERR:-} $SAN -DKODI_TREE="\"$K\"" \
                  -I $D/gen -I $X $S/stereo/swapeyes_test.cpp -o $D/t ;;
      # (3.0: the depth of the whole 3D picture)
      picturedepth) $RG_PY $S/stereo/picturedepth_gen.py $K $D/gen && $CXX ${WERR:-} $SAN -DKODI_TREE="\"$K\"" \
                      -I $D/gen -I $X $S/stereo/picturedepth_test.cpp $X/cores/VideoPlayer/VideoRenderers/RenderFlags.cpp \
                      $X/cores/VideoPlayer/VideoRenderers/ActiveAreaZoom.cpp -o $D/t ;;
      # (3.0: a 4K 3D film on a display that takes 3D only up to 1080p: the question)
      stereolines) mkdir -p $D/gen && $RG_PY $S/stereo/stereolines_gen.py $K $D/gen && $CXX ${WERR:-} -Wshadow $SAN \
                     -I $D/gen -I $X $S/stereo/stereolines_test.cpp $X/windowing/gbm/StereoLines.cpp -o $D/t ;;
      r3d) $CXX ${WERR:-} $SAN -DKODI_TREE="\"$K\"" -I $X $S/stereo/r3d_test.cpp -o $D/t ;;
      # (1.2.3: the subtitles of each eye rendered by the libass of the build, with its toolchain and sysroot:
      # run-libass.sh builds and runs it)
      libasspar) cp $S/stereo/libass_par_test.cpp $S/stereo/run-libass.sh $D/ ;;
      fallback2d|fallback2d-old-rule) ff=$(ffinc) && $CXX $([ $t = fallback2d ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                         -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X -isystem $ff $S/stereo/fallback2d_test.cpp \
                         $X/cores/VideoPlayer/VideoRenderers/RenderFlags.cpp -o $D/t ;;
      hdr3d_gl|hdr3d_gl-old-rule)
        gles=$(glesinc) && $CXX $([ $t = hdr3d_gl ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -pthread -DHAS_GLES=3 \
          -DKODI_TREE="\"$K\"" -I $S/stereo/glstub -I $X -isystem $gles $S/stereo/hdr3d_gl_test.cpp \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (Kodi's OwnScanout.cpp as it is, with the defines of the image's build of it: not with -Werror, which its
      # warnings would stop; the build folder's gbm.h, drm_fourcc.h and xf86drm.h, the host's libgbm and libdrm only to
      # link)
      fpown_gl) gles=$(glesinc) && fp=$(fpinc) && $CXX $SAN -pthread -DHAS_GLES=3 -DHAS_GBM_MODIFIERS \
                  -I $S/stereo/fpstub -I $S/stereo/glstub -I $X -isystem $gles -isystem $fp -isystem $fp/libdrm \
                  $S/stereo/fpown_gl_test.cpp $X/windowing/gbm/OwnScanout.cpp /usr/lib/x86_64-linux-gnu/libgbm.so.1 \
                  /usr/lib/x86_64-linux-gnu/libdrm.so.2 \
                  /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      fpown_src) cp $S/stereo/fpown_src.py $D/t ;;
      # (1.2.3, issue #33: the dumb buffers without GBM, with this file's stand-ins of the DRM device and of NVIDIA's GBM
      # before the host's libgbm and libdrm, which only link what is not stood in for)
      fpdumb_gl) gles=$(glesinc) && fp=$(fpinc) && $CXX $SAN -pthread -DHAS_GLES=3 -DHAS_GBM_MODIFIERS \
                  -I $S/stereo/fpstub -I $S/stereo/glstub -I $X -isystem $gles -isystem $fp -isystem $fp/libdrm \
                  $S/stereo/fpdumb_gl_test.cpp $X/windowing/gbm/OwnScanout.cpp /usr/lib/x86_64-linux-gnu/libgbm.so.1 \
                  /usr/lib/x86_64-linux-gnu/libdrm.so.2 \
                  /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      fpcommit) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/stereo/fpcommit_test.cpp -o $D/t ;;
      # (1.3: a drain of the decoder counts as data until its last picture is out, DrainProgress.h;
      # -DOLD_RULE, CloseStream() and HasData() before, must fail)
      drainprogress|drainprogress-old-rule) $CXX $([ $t = drainprogress ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer $S/video/drainprogress_test.cpp -o $D/t ;;
      # (3.0: a picture kept for the renderer goes out before another packet, PendingPicture.h; -DOLD_RULE,
      # priority messages only for the message after the refusal, must fail)
      pendingpicture|pendingpicture-old-rule) $CXX $([ $t = pendingpicture ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer $S/video/pendingpicture_test.cpp -o $D/t ;;
      # (3.1: an accurate seek begins with the picture at its target, SeekDrop.h; -DOLD_RULE, from the time of the
      # first packet kept, and -DOLD_WITH_PACKETS, all that comes out while packets are dropped, must fail)
      seekdrop|seekdrop-old-rule|seekdrop-with-packets) $CXX \
                  $(case $t in seekdrop) echo "${WERR:-}" ;; *-old-rule) echo -DOLD_RULE ;; *) echo -DOLD_WITH_PACKETS ;; esac) \
                  -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X -I $X/cores/VideoPlayer $S/video/seekdrop_test.cpp -o $D/t ;;
      # (3.1: which pictures before that target are left undecoded, SparePicture.h; -DOLD_RULE, by the type alone as
      # FFmpeg takes them, must fail)
      sparepicture|sparepicture-old-rule) $CXX $([ $t = sparepicture ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer/DVDCodecs/Video $S/video/sparepicture_test.cpp -o $D/t ;;
      # (3.1.1: one packet with a wrong time does not put the times of the other pictures in doubt, PictureTimes.h;
      # -DOLD_RULE, the guess of FFmpeg for every picture, must fail)
      picturetimes|picturetimes-old-rule) ff=$(ffinc) && $CXX $([ $t = picturetimes ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -D__STDC_CONSTANT_MACROS -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer/DVDCodecs/Video -I $ff \
                  $S/video/picturetimes_test.cpp -o $D/t ;;
      # (1.3: the map of the parts of a file with jumps in its times, TimelineMap.h, and the source of the
      # seek; the seeks in real files with FFmpeg run with the files of the front, timeline_test <dir>)
      timeline) $CXX ${WERR:-} $SAN -DKODI_TREE="\"$K\"" -I $X/cores/VideoPlayer -DTIMELINE_NO_FFMPEG \
                  $S/video/timeline_test.cpp -o $D/t ;;
      # (1.3: Blu-ray graphics, 3D output, discs, playback; video/. The rule
      # before each one carries, -DOLD_RULE, must fail)
      stereo_caption)
        $CXX ${WERR:-} -Wshadow $SAN -I "$X/cores/VideoPlayer/DVDCodecs/Overlay" \
          "$X/cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayCodecFFmpegUtils.cpp" \
          "$S/video/stereo_caption_test.cpp" -o "$D/t" ;;
      bdimage|bdimage-old-rule) $CXX $([ $t = bdimage ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
                  -I $X/cores/VideoPlayer/DVDInputStreams $S/video/bdimage_test.cpp -o $D/t ;;
      # (bdpalette: not with -Werror, Kodi's DVDOverlay.h as it is)
      bdpalette|bdpalette-old-rule) $CXX $([ $t = bdpalette ] || echo -DOLD_RULE) $SAN -DTARGET_POSIX -DTARGET_LINUX -I $X -I $X/platform/posix \
                  $S/video/bdpalette_test.cpp -o $D/t ;;
      # (1.3, point 104: the 3D mode in use named as it goes out, stereolabel)
      stereoout|stereoout-old-rule|choice3d|choice3d-old-rule|hdr10refused|hdr10refused-old-rule|videohole|\
videohole-old-rule|fpexit|fpexit-old-rule|queuelevel|queuelevel-old-rule|shiftkept|shiftkept-old-rule|stereolabel|\
stereolabel-old-rule|fpprobe|fpprobe-old-rule)
        $CXX $(case $t in *-old-rule) echo -DOLD_RULE ;; *) echo "${WERR:-}" ;; esac) $SAN -DKODI_TREE="\"$K\"" -I $X \
          $S/video/${t%-old-rule}_test.cpp -o $D/t ;;
      chapter|chapter-old-rule) $CXX $([ $t = chapter ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -pthread \
                  -DKODI_TREE="\"$K\"" -I $X $S/video/chapter_test.cpp -o $D/t ;;
      chapter-tsan) $CXX ${WERR:-} -fsanitize=thread -pthread -DKODI_TREE="\"$K\"" -I $X $S/video/chapter_test.cpp \
                  -o $D/t ;;
      # (1.3, point 64: the 3D outputs as one choice; the rules of StereoOutputChoice.h and DRMStereo.h,
      # the order of the lines of interlaced and the source; -DOLD_RULE, the rules of 1.2.3, must fail)
      stereo64|stereo64-old-rule) $CXX $([ $t = stereo64 ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
                  -DKODI_TREE="\"$K\"" -I $X $S/video/stereo64_test.cpp -o $D/t ;;
      # (1.3: a change of the 3D drawing that leaves the output as it is goes in place, STEREO::InPlace();
      # the average bitrate of the file, FileBitRate(); the log of the decoder of both views, SayWork(). -DOLD_RULE, the
      # rules before, must fail)
      # (1.3.1: AR glasses in 3D, a display that shows two pictures; interlaced and the Dolby Vision bridge into
      # Kodi's own buffers, twopictures)
      stereoinplace|stereoinplace-old-rule|filebitrate|filebitrate-old-rule|mvwork|mvwork-old-rule|twopictures|twopictures-old-rule)
        $CXX $(case $t in *-old-rule) echo -DOLD_RULE ;; *) echo "${WERR:-}" ;; esac) $SAN -DKODI_TREE="\"$K\"" -I $X \
          $S/video/${t%-old-rule}_test.cpp -o $D/t ;;
      # (... interlaced: the lines interleaved by CStereoRowInterleave on Mesa, byte for byte; -DOLD_RULE, the frame
      # sent as drawn, must fail)
      interleave_gl|interleave_gl-old-rule) gles=$(glesinc) &&
        $CXX $([ $t = interleave_gl ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -DHAS_GLES=3 -I $X -isystem $gles \
          $S/video/interleave_gl_test.cpp $X/windowing/gbm/StereoRowInterleave.cpp \
          /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (1.3, point 65: the plane offsets of a 3D Blu-ray asked with the offset each picture was read with,
      # PtsOffsetHistory.h with the real offset store; the interface over a 3D video by the strength of its 3D
      # effect; -DOLD_RULE, as before, must fail)
      ptsoffset|ptsoffset-old-rule) $CXX $([ $t = ptsoffset ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
                  -DTARGET_POSIX -DTARGET_LINUX -DKODI_TREE="\"$K\"" -I $X -I $X/platform/posix \
                  $S/video/ptsoffset_test.cpp $X/cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.cpp \
                  $X/platform/posix/threads/RecursiveMutex.cpp -o $D/t ;;
      # (2.0: 3D Blu-ray subtitles that go 2D: the offset sequence that each play item of a playlist names, followed
      # into the pictures of that play item, CSequenceHistory of PtsOffsetHistory.h with the real offset store;
      # -DOLD_RULE, the sequence of the play item the stream was opened in, as before, and -DNOW_RULE, the one of the
      # play item read for every picture, must fail)
      pgsequence|pgsequence-old-rule|pgsequence-now-rule)
                  $CXX $([ $t = pgsequence ] && echo "${WERR:-}"; [ $t = pgsequence-old-rule ] && echo -DOLD_RULE
                         [ $t = pgsequence-now-rule ] && echo -DNOW_RULE) $SAN \
                  -DTARGET_POSIX -DTARGET_LINUX -DKODI_TREE="\"$K\"" -I $X -I $X/platform/posix \
                  $S/video/pgsequence_test.cpp $X/cores/VideoPlayer/DVDDemuxers/BlurayOffsetMetadata.cpp \
                  $X/platform/posix/threads/RecursiveMutex.cpp -o $D/t ;;
      # (2.0, issue #52: the lines of a subtitle file at the time of the title, on a Blu-ray played from its menus:
      # BlurayTitleTime.h and PtsOffsetHistory.h of the tree with a model of the player; -DOLD_RULE, the lines at the
      # player's time as before, must fail)
      titleshift|titleshift-old-rule) $CXX $([ $t = titleshift ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
                  -DKODI_TREE="\"$K\"" -I $X $S/video/titleshift_test.cpp -o $D/t ;;
      # (2.0: the part of the picture that a file says is shown, ContainerCrop.h; -DOLD_RULE none read, as before)
      crop|crop-old-rule) $CXX $([ $t = crop ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow $SAN \
                  -DKODI_TREE="\"$K\"" -I $X $S/video/crop_test.cpp -o $D/t ;;
      # (2.0: 48 and 48/1.001 fps among the common rates: NormalizeFrameduration(), the PTS tracker (PTSTracker.cpp as
      # it is) and the snap of Matroska rates of whole milliseconds, as framerate_gen.py takes them)
      framerate48) $RG_PY $S/video/framerate_gen.py $K $D/gen > /dev/null && \
                   $CXX ${WERR:-} $SAN -I $S/video/fr48stubs -I $D/gen -I $X $X/cores/VideoPlayer/PTSTracker.cpp \
                   $S/video/framerate48_test.cpp -o $D/t ;;
      # (2.0: a line of the GUI in Chinese or Japanese wraps between its letters, TextLineBreak.h; WrapText() of
      # GUITextLayout.cpp as it is, linebreak_gen.py; the table against the Unicode database of Perl, ref.txt)
      linebreak) $RG_PY $S/video/linebreak_gen.py $K $D/gen > /dev/null && \
                 perl $S/video/linebreak_table.pl ref > $D/ref.txt && \
                 $CXX ${WERR:-} -Wshadow $SAN -I $D/gen -I $S/video -I $X $S/video/linebreak_test.cpp -o $D/t ;;
      # (2.0: subtitles turned off or on, moved in time or another track chosen in a pause, shown in the pause:
      # OverlaySelection.h with Kodi's DVDOverlayContainer.cpp, pausesubs_gen.py; -DOLD_RULE no picture picking again
      # in a pause, as before, must fail)
      pausesubs|pausesubs-old-rule) $RG_PY $S/video/pausesubs_gen.py $K $D/gen > /dev/null && \
        $CXX $([ $t = pausesubs ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -pthread -DTARGET_POSIX \
          -DTARGET_LINUX -DKODI_TREE="\"$K\"" -I $X -I $X/cores/VideoPlayer $S/video/pausesubs_test.cpp \
          $D/gen/DVDOverlayContainer.cpp $X/platform/posix/threads/RecursiveMutex.cpp -o $D/t ;;
      # (3.1: a jump with the sound set later than the picture, SoundDelay.h and the code of CVideoPlayer that starts the
      # clock after it, sounddelay_gen.py: no picture is left out)
      sounddelay) $RG_PY $S/video/sounddelay_gen.py $K $D && $CXX ${WERR:-} -Wshadow $SAN -I $D -I $X -I $X/cores/VideoPlayer \
                    $S/video/sounddelay_test.cpp -o $D/t ;;
      # (2.0: "Keep subtitles where you move them", SubtitleKeptPosition.h on a model of the renderer of subtitles;
      # -DOLD_RULE keeps nothing, as Kodi, and must fail; keptposition_src.py: the renderer, the settings, the strings)
      keptposition|keptposition-old-rule) $CXX $([ $t = keptposition ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow \
        $SAN -I $X $S/video/keptposition_test.cpp -o $D/t ;;
      keptposition-src) cp $S/video/keptposition_src.py $D/t ;;
      # (3.0) subtitles above the controls of the player (SubtitleLift.h; -DOLD_RULE moves nothing, as Kodi)
      subtitlelift|subtitlelift-old-rule) $CXX $([ $t = subtitlelift ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow \
        $SAN -I $X $S/video/subtitlelift_test.cpp -o $D/t ;;
      subtitlelift-src) cp $S/video/subtitlelift_src.py $D/t ;;
      # (2.0: with the subtitles hidden, the forced objects of the picture stream in the language of the audio,
      # ForcedSubtitleStandIn.h; -DOLD_RULE, Kodi's rule alone, must fail; forcedstandin_src.py: where CVideoPlayer
      # reads it. "None" on a Blu-ray: the language of the audio libbluray will play as its subtitle language,
      # BlurayPgLanguage.h with libbluray's headers of the sysroot; -DOLD_RULE, the language given before, must
      # fail; bdpglang_src.py: where CDVDInputStreamBluray gives it)
      pgsobjects|streamindex)
        $RG_PY "$S/video/${t}_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -I "$D" "$S/video/${t}_test.cpp" -o "$D/t" ;;
      forcedstandin|forcedstandin-old-rule) $CXX $([ $t = forcedstandin ] && echo "${WERR:-}" || echo -DOLD_RULE) \
        -Wshadow $SAN -I $X $S/video/forcedstandin_test.cpp -o $D/t ;;
      bdpglang|bdpglang-old-rule)
        bd=$D/bdinc && mkdir -p "$bd" &&
          ln -s "$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/libbluray" "$bd/libbluray" &&
          $CXX $([ $t = bdpglang ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow $SAN -DHAVE_LIBBLURAY -I $X \
            -isystem $bd $S/video/bdpglang_test.cpp -o $D/t ;;
      forcedstandin-src|bdpglang-src) cp $S/video/${t/-src/_src}.py $D/t ;;
      # (2.0: the order in which the demuxers of a video and of the audio files beside it are read, DemuxReadOrder.h;
      # -DOLD_RULE, Kodi's priority queue before, must fail; demuxorder_src.py: CDemuxMultiSource reads only through it)
      demuxorder|demuxorder-old-rule) $CXX $([ $t = demuxorder ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow \
                  $SAN -I $X $S/video/demuxorder_test.cpp -o $D/t ;;
      guidepth|guidepth-old-rule) $CXX $([ $t = guidepth ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
                  -DKODI_TREE="\"$K\"" -I $X $S/video/guidepth_test.cpp -o $D/t ;;
      fpdeep|fpdeep-old-rule) fp=$(fpinc) && $CXX $([ $t = fpdeep ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN \
                  -I $X -isystem $fp/libdrm $S/video/fpdeep_test.cpp -o $D/t ;;
      fpdeep_gl|fpdeep_gl-old-rule)
        gles=$(glesinc) && fp=$(fpinc) &&
          $CXX $SAN $([ $t = fpdeep_gl ] || echo -DOLD_RULE) -pthread -DHAS_GLES=3 -DHAS_GBM_MODIFIERS \
            -I $S/stereo/fpstub -I $S/stereo/glstub -I $X -isystem $gles -isystem $fp -isystem $fp/libdrm \
            $S/video/fpdeep_gl_test.cpp $X/windowing/gbm/OwnScanout.cpp /usr/lib/x86_64-linux-gnu/libgbm.so.1 \
            /usr/lib/x86_64-linux-gnu/libdrm.so.2 \
            /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      fpdeep_src|modechoice_src|demuxorder_src) cp $S/video/$t.py $D/t ;;
      refclock) mkdir -p $D/inc && for h in ServiceBroker.h settings/Settings.h settings/SettingsComponent.h \
                    utils/MathUtils.h utils/TimeUtils.h utils/log.h windowing/GraphicContext.h windowing/VideoSync.h \
                    windowing/WinSystem.h threads/CriticalSection.h threads/Event.h threads/Thread.h; do
                  mkdir -p $D/inc/$(dirname $h) && printf '#pragma once\n#include "%s"\n' "$S/video/refclock_stub/stubs.h" \
                    > $D/inc/$h; done &&
                $CXX $SAN -pthread -I $D/inc -I $X $S/video/refclock_test.cpp $X/cores/VideoPlayer/VideoReferenceClock.cpp \
                  -o $D/t ;;
      # (libbluray's headers of the sysroot alone, in a folder of their own; not with -Werror: Kodi's DVDInputStream.h as it is)
      bdjstill|bdjstill-old-rule|bdjstill-no-rule2)
        bd=$D/bdinc && mkdir -p "$bd" &&
          ln -s "$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/libbluray" "$bd/libbluray" &&
          $CXX $(case $t in bdjstill) echo "" ;; *-old-rule) echo -DOLD_RULE ;; *) echo -DNO_RULE2 ;; esac) $SAN \
            -DHAVE_LIBBLURAY -DTARGET_POSIX -DTARGET_LINUX -DKODI_TREE="\"$K\"" -I $X -I $X/platform/posix -isystem $bd \
            $S/video/bdjstill_test.cpp -o $D/t ;;
      bdjump)
        bd=$D/bdinc && mkdir -p "$bd" &&
          ln -s "$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/libbluray" "$bd/libbluray" &&
          $CXX ${WERR:-} $SAN -DKODI_TREE="\"$K\"" -I $X -isystem $bd $S/video/bdjump_test.cpp -o $D/t ;;
      # (1.2.3, the owner's RTX 4080 SUPER: the block-linear buffers that the GPU draws a frame-packed frame into, and
      # the copy of the processor in streaming stores; the kernel's rule from the patch, knlinc; not with -Werror, as
      # fpdumb_gl: OwnScanout.cpp as it is)
      fpeyes_gl|fpeyes_gl-kernel-mutant)
        gles=$(glesinc) && fp=$(fpinc) && kn=$(knlinc $([ $t = fpeyes_gl ] || echo mutant)) &&
          $CXX $SAN -pthread -DHAS_GLES=3 -DHAS_GBM_MODIFIERS -I $kn \
            -I $S/stereo/fpstub -I $S/stereo/glstub -I $X -isystem $gles -isystem $fp -isystem $fp/libdrm \
            $S/stereo/fpeyes_gl_test.cpp $X/windowing/gbm/OwnScanout.cpp /usr/lib/x86_64-linux-gnu/libgbm.so.1 \
            /usr/lib/x86_64-linux-gnu/libdrm.so.2 \
            /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o $D/t ;;
      # (1.2.3, Ryudoadema: the dirty regions of the GUI aged once a frame in a 3D output; the rule before must fail)
      dirtyeyes|dirtyeyes-old-rule) sed -n '/^int CEGLContextUtils::GetBufferAge()$/,/^}$/p' "$X/utils/EGLUtils.cpp" > "$D/egl_age.inc" &&
                  $CXX $([ $t = dirtyeyes ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow $SAN \
                  -DKODI_TREE="\"$K\"" -I $D -I $X $S/stereo/dirtyeyes_test.cpp -o $D/t ;;
      settings_resize) $CXX -pthread $SAN -I $X $H/settings_resize_test.cpp -o $D/t ;;
      settings_resize-D*) $CXX -pthread $SAN -D${t#settings_resize-D} -I $X $H/settings_resize_test.cpp -o $D/t ;;
      settings_resize-tsan) $CXX -pthread -fsanitize=thread -I $X $H/settings_resize_test.cpp -o $D/t ;;
      vrr) $CXX -Wno-mismatched-new-delete $SAN -pthread -I $X $H/vrr_test.cpp -o $D/t ;;
      vrr_gui|vrr_video|display_modes|display_lut|exact_rate|video_size|content_type|boot_option) $CXX ${WERR:-} -Wshadow $SAN -I $X $H/${t}_test.cpp -o $D/t ;;
      display_lut_loader) $CXX ${WERR:-} -Wshadow $SAN -pthread -I $X $H/display_lut_loader_test.cpp -o $D/t ;;
      display_lut_loader-tsan) $CXX ${WERR:-} -Wshadow -fsanitize=thread -pthread -I $X $H/display_lut_loader_test.cpp -o $D/t ;;
      # (2.0: the MMR table of the composer where the GPU's compiler makes its program the lighter one; with the source)
      mmr_table_choice) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $H/mmr_table_choice_test.cpp -o $D/t ;;
      # (3.0: when a picture that the bridge makes for the window is drawn at once into it)
      conversion_way) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $H/conversion_way_test.cpp -o $D/t ;;
      lut_src) cp $H/lut_src_check.py $D/t ;;
      # (3.0: the picture by hand: what is kept of each display, and in the source its settings, words and hooks)
      display_values) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/byhand/display_values_test.cpp -o $D/t ;;
      by_hand_src) cp $S/byhand/by_hand_src.py $D/t ;;
      # (3.0: the shape of the user's screen, and the film whole in it)
      screen_shape) $CXX ${WERR:-} $SAN -I $X $S/byhand/screen_shape_test.cpp \
                      $X/cores/VideoPlayer/VideoRenderers/ActiveAreaZoom.cpp -o $D/t ;;
      # (3.0: the film of native Dolby Vision made smaller for that shape, while the GPU keeps up)
      native_fit) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/byhand/native_fit_test.cpp -o $D/t ;;
      content_type-old-rule) $CXX $SAN -DOLD_RULE -I $X $H/content_type_test.cpp -o $D/t ;;
      # (1.3: the primaries and the matrix of PQ or HLG that does not say them, utils/HdrColour.h; the rule before must
      # fail)
      hdr_colour|hdr_colour-old-rule) ff=$(ffinc) && $CXX $([ $t = hdr_colour ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -I $X -isystem $ff $H/hdr_colour_test.cpp -o $D/t ;;
      # (the HDR type of a video that says none, from its pictures or its parameter sets: utils/HdrColour.h and
      # TakeHdrOfParameterSets() of DVDDemuxClient.cpp, as it is in the source; the rule before must fail)
      hdr_type|hdr_type-old-rule) ff=$(ffinc) &&
                  sed -n '/^void TakeHdrOfParameterSets/,/^}/p' $X/cores/VideoPlayer/DVDDemuxers/DVDDemuxClient.cpp \
                    > $D/take_hdr.inc && $CXX $([ $t = hdr_type ] && echo "${WERR:-}" || echo -DOLD_RULE) $SAN -I $D \
                    -I $X -isystem $ff $H/hdr_type_test.cpp $X/utils/ProgressiveVideo.cpp -o $D/t ;;
      hdr_type_src) cp $H/hdr_type_src.py $D/t ;;
      # (1.3: what is said of a wait in vain for a buffer of the renderer, cores/VideoPlayer/BufferWait.h; the rule before,
      # every one a warning, must fail)
      buffer_wait|buffer_wait-old-rule) $CXX $([ $t = buffer_wait ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -I $X $H/buffer_wait_test.cpp -o $D/t ;;
      # (1.3, point 98: the bitrate "now" after a pause or a seek, cores/VideoPlayer/LiveBitrateGap.h with Kodi's own
      # BitstreamStats.cpp; the rule before, the window never started again, must fail)
      live_bitrate|live_bitrate-old-rule) $CXX $([ $t = live_bitrate ] && echo "${WERR:-}" || echo -DOLD_RULE) \
                  -Wshadow $SAN -I $X $H/live_bitrate_test.cpp $X/utils/BitstreamStats.cpp -o $D/t ;;
      # (1.3, issue #33: the order in which the resources of the display are told of a loss and of its end,
      # windowing/gbm/DispResourceList.h, with Kodi's CCriticalSection; with the header before, three checks of the
      # order fail; not with -Werror: guilib/DispResource.h as it is)
      disp_loss_order) $CXX -Wshadow $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -I $X $H/disp_loss_order_test.cpp \
                  $X/platform/posix/threads/RecursiveMutex.cpp -o $D/t ;;
      info_refresh) sed -n '/^bool CGUIControlGroup::IsAnimating(/,/^}$/p' "$X/guilib/GUIControlGroup.cpp" > "$D/info_group.inc" &&
                 $CXX ${WERR:-} -Wshadow $SAN -I $D -I $X $S/ux/info_refresh_test.cpp -o $D/t ;;
      picture_defaults|picture_output|sound_changes|subtitle_bars|subtitle_bars_mode|film_shape|verdict) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/ux/${t}_test.cpp -o $D/t ;;
      # (3.0: the light of a film as it plays, DoviL1Seen.h, and the graph that DoviL1GraphDraw.cpp makes of it)
      light_seen) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/ux/light_seen_test.cpp \
                  $X/cores/VideoPlayer/DVDDemuxers/DoviL1GraphDraw.cpp -o $D/t ;;
      # (1.3.2, issue #37: the black adjustment that most likely cannot act, in kodi.log; with the source of the tree)
      dv_black_hold) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/ux/dv_black_hold_test.cpp -o $D/t ;;
      # (Hades 1.2.3: the pictures left out before the first one of a video is shown, StartSkips.h; with the source of
      # RenderManager.cpp read where it takes it)
      start_skips)
        sed -n -e '/^void CRenderManager::ShowVideo(bool enable)$/,/^}$/p' \
          -e '/^void CRenderManager::PrepareNextRender()$/,/^}$/p' \
          -e '/^void CRenderManager::DiscardBuffer()$/,/^}$/p' \
          -e '/^bool CRenderManager::GetStats(/,/^}$/p' \
          "$X/cores/VideoPlayer/VideoRenderers/RenderManager.cpp" >"$D/late_history.inc" &&
        sed -n '/^      if (!m_pRenderer->Flush(saveBuffers))$/,/^      }$/p' \
          "$X/cores/VideoPlayer/VideoRenderers/RenderManager.cpp" >"$D/late_flush.inc" &&
        sed -n '/^    auto iter = m_queued.begin();$/,/^    const int lateframes =/{ /^    const int lateframes =/!p; }' \
          "$X/cores/VideoPlayer/VideoRenderers/RenderManager.cpp" >"$D/late_selection.inc" &&
        $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I "$D" -I $X $S/ux/start_skips_test.cpp -o $D/t ;;
      # (2.0, issue #49: a repeat of a held key clicks only when it changed what one sees, input/HeldActionSound.h;
      # and in the source, where CInputManager takes it)
      held_sound) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/ux/held_sound_test.cpp -o $D/t ;;
      # (3.0.1) ... and asked for as much before its row as the audio engine takes to play it, with the CScroller of Kodi
      held_scroller) $RG_PY $S/ux/held_scroller_gen.py $K $D/held_scroller.h &&
        $CXX ${WERR:-} -Wshadow $SAN -I $D -I $X $S/ux/held_scroller_test.cpp -o $D/t ;;
      # (Kodi's ConversionMatrix.cpp as it is, without -Wshadow: three of its locals shadow one, upstream)
      sdr_gamut) ff=$(ffinc) &&
                   sed -n '/^enum EShaderFormat$/,/^};/p' "$X/cores/VideoPlayer/VideoRenderers/VideoShaders/ShaderFormats.h" >"$D/shader_format.h" &&
                   sed -n '/^void BaseYUV2RGBGLSLShader::SetColParams(/,/^}/p' "$X/cores/VideoPlayer/VideoRenderers/VideoShaders/YUV2RGBShaderGLES.cpp" >"$D/set_col_params.h" &&
                   $CXX $SAN -isystem $ff -I $X -c $X/cores/VideoPlayer/VideoRenderers/VideoShaders/ConversionMatrix.cpp \
                   -o $D/cm.o && $CXX ${WERR:-} -Wshadow $SAN -I $D -I $X -isystem $ff $S/ux/sdr_gamut_test.cpp $D/cm.o -o $D/t ;;
      sdr_gamut_src) cp $S/ux/sdr_gamut_src.py $D/t ;;
      subtitle_bars_src) cp $S/ux/subtitle_bars_src.py $D/t ;;
      film_shape_src) cp $S/ux/film_shape_src.py $D/t ;;
      # (2.0) the help of a setting of Hades that is not at its default says its default (GUIDialogSettingsBase.cpp)
      settings_default_src) cp $S/ux/settings_default_src.py $D/t ;;
      held_sound_src) cp $S/ux/held_sound_src.py $D/t ;;
      signal_src) cp $S/ux/signal_src.py $D/t ;;
      # (Hades 2.0: HDR10 mapped by its own scene, measured further ahead, SceneAhead.h; with the source of the render
      # manager, the player, VA-API and the renderer read where they take it)
      untagged)
        $RG_PY "$S/video/untagged_gen.py" "$K" "$D" &&
          gcc -std=c11 -O1 -g -Wall -Wextra -Wshadow ${WERR:-} $SAN -I "$K/tools/dvbridge" \
            -c "$D/peak_queue.c" -o "$D/queue.o" &&
          gcc -std=c11 -O1 -g -Wall -Wextra -Wshadow ${WERR:-} $SAN -I "$K/tools/dvbridge" \
            -c "$K/tools/dvbridge/dvbridge_scene_map.c" -o "$D/scene.o" &&
          $CXX ${WERR:-} -Wshadow $SAN -I "$D" -I "$K/tools/dvbridge" \
            "$S/video/untagged_test.cpp" "$D/queue.o" "$D/scene.o" -lm -o "$D/t" ;;
      scene_ahead) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/video/scene_ahead_test.cpp -o $D/t ;;
      # (Hades 1.2.3: where a correction of the sync of a passthrough stream lands, ActiveAESyncLanding.h)
      # (3.0.1: the clock of the player started in step with the refreshes of the output, ClockAlign.h, RefreshGrid.h)
      # (3.0.1) the memory clock of an NVIDIA card held for the sound and for a video at once; the program is its NVML
      gpu_clock_two) $CXX ${WERR:-} -Wshadow $SAN -rdynamic -I $X $S/ux/gpu_clock_two_test.cpp -ldl -o $D/t ;;
      clock_align) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/ux/clock_align_test.cpp -o $D/t ;;
      choice_time) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/ux/choice_time_test.cpp -o $D/t ;;
      sync_landing) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/ux/sync_landing_test.cpp -o $D/t ;;
      # (Hades 1.2.3, av3: the display latency measured elsewhere, taken until a mode is measured, and taken at a seek,
      # MeasuredLatency.h; with the source of WinSystemGbmGLESContext.cpp and RenderManager.cpp)
      measured_latency) $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $X $S/ux/measured_latency_test.cpp -o $D/t ;;
      lost_frames_src) cp $S/ux/lost_frames_src.py $D/t ;;
      panel_facts_src) cp $S/ux/panel_facts_src.py $D/t ;;
      # (1.3: SDR in a wide container, DCI-P3 as well as BT.2020: the composite's flag)
      sdrwide_src) cp $S/ux/sdrwide_src.py $D/t ;;
      # (1.3: the key that opens the player information on its Dolby Vision page)
      dvpage_src) cp $S/ux/dvpage_src.py $D/t ;;
      bitmapwhen)
        $RG_PY "$S/ux/bitmap_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$X" \
            "$S/ux/bitmapwhen_test.cpp" -o "$D/t" ;;
      readers|bitmap|bitmaplive)
        $RG_PY "$S/ux/${t}_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$D" -I "$X" \
            "$S/ux/${t}_test.cpp" -o "$D/t" ;;
      panel)
        local xml="$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr"
        mkdir "$D/inc" && ln -s "$xml/include/tinyxml.h" "$D/inc/tinyxml.h" &&
          $RG_PY "$S/ux/panel_gen.py" "$K" "$D" &&
          $CXX ${WERR:-} -Wshadow $SAN -isystem "$D/inc" -I "$D" "$S/ux/panel_test.cpp" \
            "$xml/lib/libtinyxml.a" -o "$D/t" ;;
      info_refresh_src) cp $S/ux/info_refresh_src.py $D/t ;;
      keymap_check) cp $S/ux/keymap_check.py $D/t ;;
      # (Kodi's file with stubs of its system_gl.h and utils/log.h, and the GLES headers of the build folder)
      subtitle_bars_gl) $CXX ${WERR:-} -Wshadow $SAN -I $S/ux/stub -I "$GLINC" -I $X \
                          $X/cores/VideoPlayer/VideoRenderers/SubtitleBarsGLES.cpp $S/ux/subtitle_bars_gl_test.cpp -o $D/t \
                          /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 ;;
      # (Kodi's own file as it is: not with -Werror)
      picture_timing) $CXX $SAN -I $X -isystem "$(ffinc)" $H/picture_timing_test.cpp $X/utils/ProgressiveVideo.cpp -o $D/t ;;
      vrr_video-old-rule) $CXX $SAN -DOLD_RULE -I $X $H/vrr_video_test.cpp -o $D/t ;;
      # (Kodi's own files and tests as they are, as a release build compiles them: NDEBUG)
      cefix-ae) cefix_ae_build "$D" "$X" ;;
      # (Hades 1.2.3, av3: what the engine counts of a passthrough packet against its IEC 61937 burst on the wire, with
      # Kodi's own packers as a release build compiles them: not with -Werror)
      delay_accounting) A=$X/cores/AudioEngine/Utils
                $CXX -DNDEBUG $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -DKODI_TREE="\"$K\"" -I $S/fix/stubs -I $X \
                  -I $X/platform/posix -isystem $FF/include $S/cefix/delay_accounting_test.cpp $A/AEBitstreamPacker.cpp \
                  $A/AEPackIEC61937.cpp $A/AEStreamInfo.cpp $A/AEUtil.cpp $A/AEChannelInfo.cpp $S/cefix/ae_clock.cpp \
                  $FF/lib/libavutil.a -lm -o $D/t ;;
      # (Kodi's own VideoSettings.cpp as it is: not with -Werror; fmt's headers of the build folder, header only)
      permemory) $CXX $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -DFMT_HEADER_ONLY -isystem $FMT -I $X -I $X/platform/posix                    -I $GT $X/cores/VideoPlayer/test/TestFilmMemory.cpp $X/cores/VideoPlayer/FilmMemory.cpp                    $X/cores/VideoSettings.cpp $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      permemory-src) cp $S/permemory/src_check.py $D/t ;;
      stereo-eye) $CXX $SAN -pthread -I $X -I $GT $X/cores/VideoPlayer/test/TestStereoEyeSize.cpp \
                    $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      stereo-names) cp $S/cefix/stereo_names.py $D/t ;;
      font) $RG_PY $S/cefix/font_gen.py $K $D/gen && $CXX $SAN -I $S/cefix -isystem $FTINC $D/gen/font_pieces.cpp \
              $S/cefix/font_test.cpp "$FTLIB" -Wl,-rpath,"${FTLIB%/*}" -o $D/t ;;
      fontweight) $RG_PY $S/cefix/weight_gen.py $K $D/gen && $CXX $SAN -I $D/gen -isystem $FTINC -isystem $HBINC \
                    $S/cefix/weight_test.cpp "$FTLIB" "$HBLIB" -Wl,-rpath,"${FTLIB%/*}" -o $D/t ;;
      cefix-src) cp $S/cefix/src_check.py $D/t ;;
      ae_link) cp $S/cefix/ae_link.py $D/t ;;
      # (2.0: Kodi's test of the E-AC-3 bursts as it is, as a release build compiles it: NDEBUG; and the codec that
      # asks the frame whether it begins a set of six blocks)
      eac3burst) $CXX -DNDEBUG $SAN -pthread -I $X -I $GT $X/cores/AudioEngine/Utils/test/TestEAC3Burst.cpp \
                   $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      alsawrites) bash "$S/audio/alsa/build.sh" "$X" "$D" "$REGRESS_LE_BUILD" ;;
      flacseek)
        local codec="$X/cores/paplayer" ff="$RG_SHARED/ff-audio-asan/prefix"
        grep -Fxq '  m_seekCodec = stream->codec;' "$codec/VideoPlayerCodec.cpp" &&
          grep -Fxq '  AVCodecID m_seekCodec{AV_CODEC_ID_NONE};' "$codec/VideoPlayerCodec.h" &&
          sed -n '/^#define READ_/p' "$codec/ICodec.h" > "$D/status.inc" &&
          sed -n '/^  m_bCanSeek = false;$/,/^  m_strFileName = file.GetDynPath();$/ {
                    /m_strFileName = /d
                    p
                  }' "$codec/VideoPlayerCodec.cpp" > "$D/probe.inc" &&
          sed -n '/^  if (seekOffset || streamIndex > 0)$/,+1p' "$codec/AudioDecoder.cpp" > "$D/initial.inc" &&
          grep -Fxq '    m_codec->Seek(seekOffset);' "$D/initial.inc" &&
          grep -Fxq '    if (Seek(1))' "$D/probe.inc" &&
          sed -n '/^static bool IsWavPackPCM(/,/^}$/p
                  /^static size_t LosslessSeekPrefix(/,/^}$/p
                  /^bool VideoPlayerCodec::Seek(/,/^}$/p
                  /^void VideoPlayerCodec::PrepareCue(/,/^}$/p
                  /^bool VideoPlayerCodec::PacketIsBeforeSeek(/,/^}$/p
                  /^int VideoPlayerCodec::ReadPCM(/,/^}$/p' "$codec/VideoPlayerCodec.cpp" > "$D/seek.inc" &&
          $CXX ${WERR:-} -pedantic -Wshadow -g0 $SAN -fno-omit-frame-pointer -no-pie \
            -I"$D" -I"$X" -isystem "$ff/include" "$S/audio/music/flac_seek_test.cpp" \
            "$ff/lib/libavformat.a" "$ff/lib/libavcodec.a" "$ff/lib/libswresample.a" \
            "$ff/lib/libavutil.a" -pthread -lm -o "$D/t" ;;
      musicpackets) bash "$S/audio/dts/build.sh" "$X" "$D" "$RG_W/t/musicpackets" \
                         "$RG_SHARED/ff-audio-asan/prefix" "$FMT" "$RG_W/t/dtspackets" music ;;
      matpackets) bash "$S/audio/dts/build.sh" "$X" "$D" "$RG_W/t/matpackets" \
                       "$RG_SHARED/ff-audio-asan/prefix" "$FMT" "$RG_W/t/dtspackets" ;;
      dtspackets) bash "$S/audio/dts/build.sh" "$X" "$D" "$RG_W/t/dtspackets" \
                       "$RG_SHARED/ff-audio-asan/prefix" "$FMT" ;;
      eac3packets) bash "$S/cefix/packets/build.sh" "$X" "$D" "$RG_W/t/eac3packets" "$FF" "$GT" "$RG_SHARED/gtest" ;;
      eac3set_src) cp $S/cefix/eac3set_src.py $D/t ;;
      # (Kodi's own files and tests as they are, as a release build compiles them: NDEBUG; Kodi pull request 29331)
      ae-actor) $CXX -DNDEBUG $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -I $X -I $X/platform/posix -I $GT \
                  $X/utils/test/TestActorProtocol.cpp $X/utils/ActorProtocol.cpp $X/threads/Event.cpp \
                  $X/platform/posix/threads/RecursiveMutex.cpp $RG_SHARED/gtest/main.o $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      ae-devchange) $CXX -DNDEBUG $SAN -pthread -I $X -I $GT $X/cores/AudioEngine/Sinks/test/TestActiveAEDeviceChange.cpp \
                      $X/cores/AudioEngine/Sinks/test/TestActiveAEDeviceChangePace.cpp \
                      $X/cores/AudioEngine/Sinks/test/TestActiveAESuspendedChanges.cpp $RG_SHARED/gtest/main.o \
                      $RG_SHARED/gtest/gtest-all.o -o $D/t ;;
      devchange-src) cp $S/devchange/src_check.py $D/t ;;
      vpaudio-src) cp $S/audio/vpaudio_src_check.py $D/t ;;
      # (2.0: a pause keeps the output open, what engine_pause_long.cpp cannot reach: the sink's own handling of a new
      # time of "Keep audio device alive" set in a pause)
      keepalive-src) cp $S/audio/keepalive_src_check.py $D/t ;;
      # (3.0: the sounds of the buttons of a Blu-ray menu, from the disc to the engine)
      discsounds-src) cp $S/audio/discsounds_src_check.py $D/t ;;
      # (1.3: the audio engine of the tree, CActiveAE with its sink, streams, buffers and threads, on the
      # simulated device of audio/engine.h, with the tests of the audio fronts and Kodi's own of the engine, built by
      # audio/engine_build.sh with FFmpeg of the recipe built for the host with the same sanitizer. audio-sinkae: the
      # player's side, AudioSinkAE.cpp and DVDClock.cpp. audio-sync, -races, -remap, -sink, -seek_raw and -pause_pcm:
      # one file of them, what the mutants of the engine run)
      audio-asan|audio-tsan) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" ${t#audio-} \
                    "$(ff_audio ${t#audio-})" "$GT" $AUDIO_TESTS $AUDIO_KODI ;;
      audio-sinkae-asan|audio-sinkae-tsan)
          # Keep the independent engine mutations limited to their own tests.
          local -a resync=()
          if [[ $K = "$KT" ]]; then
            resync=(engine_resync.cpp)
          fi
          GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" ${t#audio-sinkae-} \
                    "$(ff_audio ${t#audio-sinkae-})" "$GT" -DHADES_ABORT_FOR_CLOSE engine_sinkae.cpp \
                    cores/VideoPlayer/AudioSinkAE.cpp cores/VideoPlayer/DVDClock.cpp "${resync[@]}" ;;
      audio-sync|audio-remap|audio-sink|audio-mix|audio-recovery|audio-seek_raw|audio-pause_pcm|audio-again|audio-headphones|audio-sync_raw|audio-pause_long|audio-close|audio-equalizer|audio-room|audio-disc) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan \
                    "$(ff_audio asan)" "$GT" $([ $t = audio-sync ] && echo engine_rate_sync.cpp || echo engine_${t#audio-}.cpp) ;;
      # (3.1: a receiver whose graphics output is off, chosen for the sound: its tests in engine_follow.cpp)
      audio-lit) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan "$(ff_audio asan)" "$GT" engine_follow.cpp ;;
      # (3.0: the same tests of the pauses, the starts and the sounds of the interface, now with a room correction
      # that needs to know what comes 170 ms later: a start, a pause or a seek takes no longer and loses nothing)
      audio-delayed) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan "$(ff_audio asan)" "$GT" \
                    engine_rate_sync.cpp engine_pause_pcm.cpp engine_sounds.cpp ;;
      audio-races) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" tsan "$(ff_audio tsan)" "$GT" \
                    engine_races.cpp ;;
      # (3.0: sound at another speed than 1, with Kodi's own tests of it, and of the sink with no output)
      audio-speed) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan "$(ff_audio asan)" "$GT" \
                    $AUDIO_SPEED ;;
      # (and with FFmpeg without ffmpeg-9962: its atempo forgets where it was each time that its tempo changes)
      audio-speed-without-9962) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan \
                    "$(ff_audio asan ^ffmpeg-9962-)" "$GT" engine_speed.cpp ;;
      # (1.3.1: Kodi unit tests that a mutant needs alone: the time of the buffers through atempo, the packer, and
      # since 3.0 what a display takes of PCM)
      audio-units) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan "$(ff_audio asan)" "$GT" \
                    cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEBufferTimes.cpp \
                    cores/AudioEngine/Utils/test/TestAEBitstreamPacker.cpp \
                    cores/AudioEngine/Utils/test/TestAEPcmChannels.cpp ;;
      # (3.1: DTS to a display that does not declare it)
      audio-dts) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan "$(ff_audio asan)" "$GT" engine_dts.cpp \
                    cores/AudioEngine/Utils/test/TestAEPcmChannels.cpp cores/VideoPlayer/test/TestDtsNotice.cpp ;;
      # (2.0: the music player of the tree, PAPlayer.cpp, on that engine; its decoder is the test's, and the services
      # that it asks for and that are not under test are in audio/pstubs)
      audio-paplayer) GTO=$RG_SHARED/gtest bash $S/audio/engine_build.sh "$K" "$D" asan "$(ff_audio asan)" "$GT" \
                    -I$S/audio/pstubs engine_paplayer.cpp cores/paplayer/PAPlayer.cpp cores/VideoSettings.cpp \
                    utils/RingBuffer.cpp ;;
      edidpath) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/setup/edidpath_test.cpp -o $D/t ;;
      cachedefaults|cachedefaults-old-rule)
        $CXX $([ $t = cachedefaults ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow $SAN -I $X \
          $S/setup/cachedefaults_test.cpp -o $D/t ;;
      dvpathprior|dvpathprior-old-rule)
        $CXX $([ $t = dvpathprior ] && echo "${WERR:-}" || echo -DOLD_RULE) -Wshadow $SAN -DKODI_TREE="\"$K\"" -I $K/$GB \
          $S/setup/dvpathprior_test.cpp -o $D/t ;;
      # (a measure of time: no sanitizer, optimised as the image is)
      vrr_pacer) $CXX ${WERR:-} -O2 -I $X $H/vrr_pacer_bench.cpp -o $D/t ;;
      chroma_step|chroma_start) $CXX ${WERR:-} -Wshadow $SAN -I $X/cores/VideoPlayer/VideoRenderers $S/chroma/${t}_test.cpp -o $D/t ;;
      chroma_src) cp $S/chroma/chroma_src_check.py $D/t ;;
      gpu_disjoint) $CXX ${WERR:-} -Wshadow $SAN -I $K/$GB $S/chroma/gpu_disjoint_test.cpp -o $D/t ;;
      disjoint_src) cp $S/chroma/disjoint_src_check.py $D/t ;;
      precision_src) cp $S/chroma/precision_src_check.py $D/t ;;
      chroma_shader|chroma_edges) gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -I "$GLINC" $S/chroma/${t}_test.c -o $D/t                        /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm ;;
      copy_dither) gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -I "$GLINC" -I $K/tools/dvbridge $S/chroma/copy_dither_test.c                      $K/tools/dvbridge/dvbridge_gl_pack.c -o $D/t                      /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm ;;
      copy_moved) gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -I "$GLINC" -I $K/tools/dvbridge $S/chroma/copy_moved_test.c                      $K/tools/dvbridge/dvbridge_gl_pack.c -o $D/t                      /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -lm ;;
      projector_policy) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/projector/projector_policy_test.cpp \
                          $X/network/ProjectorFeed.cpp $X/network/ProjectorLink.cpp -o $D/t ;;
      projector_link) $CXX ${WERR:-} -Wshadow $SAN -I $X/network $S/projector/projector_cli.cpp \
                        $X/network/ProjectorLink.cpp -o $D/cli && cp $S/projector/projector_sims.py $D/ &&
                        cp $S/projector/projector_link_test.py $D/t ;;
      projector_commands) $CXX ${WERR:-} -Wshadow $SAN -I $X/network $S/projector/projector_commands_test.cpp \
                            $X/network/ProjectorPanel.cpp $X/network/ProjectorLink.cpp -o $D/t ;;
      projector_panel) $CXX ${WERR:-} -Wshadow $SAN -I $X/network $S/projector/projector_panel_cli.cpp \
                         $X/network/ProjectorPanel.cpp $X/network/ProjectorLink.cpp -o $D/cli &&
                         cp $S/projector/projector_sims.py $D/ && cp $S/projector/projector_panel_test.py $D/t ;;
      projector_control|projector_control-tsan)
        $RG_PY $S/projector/projector_control_stub.py $K $D/stub &&
        $CXX ${WERR:-} -Wshadow -Wno-unused-parameter \
          $(case $t in *-tsan) echo -fsanitize=thread -g -O1 ;; *) echo "$SAN" ;; esac) -I $D/stub -I $X/network -I $X \
          $S/projector/projector_control_cli.cpp $X/network/ProjectorControl.cpp $X/network/ProjectorFeed.cpp \
          $X/network/ProjectorPanel.cpp $X/network/ProjectorLink.cpp -o $D/cli &&
          cp $S/projector/projector_sims.py $D/ && cp $S/projector/projector_control_test.py $D/t ;;
      projector_src) cp $S/projector/projector_src_check.py $D/t ;;
      projector_settle) $CXX ${WERR:-} -Wshadow $SAN -I $X $S/projector/projector_settle_test.cpp \
                          $X/network/ProjectorLink.cpp -o $D/t ;;
      settle_src) cp $S/projector/settle_src_check.py $D/t ;;
      item_publication|item_publication-tsan)
        local flags=$SAN
        if [ "$t" = item_publication-tsan ]; then flags=-fsanitize=thread; fi
        $RG_PY "$S/guiinfo/item_publication.py" "$X" "$D" &&
          $CXX ${WERR:-} -Wshadow $flags -pthread -I "$D" -I "$X" "$S/guiinfo/item_publication_test.cpp" -o "$D/t" ;;
      prime_handoff) $RG_PY $S/surface/prime_handoff.py $X $D &&
                     $CXX ${WERR:-} -Wshadow $SAN -I $D -I $X $S/surface/prime_handoff_test.cpp -o $D/t ;;
      gbm_surface) dr=$(drminc) && fp=$(fpinc) && flag=$($RG_PY $S/surface/surface_src.py $K $D) &&
                   $CXX ${WERR:-} -Wshadow $SAN -DHAS_GBM_MODIFIERS $flag -I $S/surface/stub -I $D -I $X -I $fp \
                     -I $dr -I $dr/libdrm $S/surface/gbm_surface_test.cpp $X/windowing/gbm/GBMUtils.cpp -o $D/t ;;
      # (2.0: the job manager of the tree and the loader of the GUI's large images, jobs/jobs_build.sh)
      stopsteps|stopsteps-tsan)
        local flags=$SAN
        if [ "$t" = stopsteps-tsan ]; then flags=-fsanitize=thread; fi
        sed -n '/^class CStopSteps$/,/^};$/p' "$X/application/Application.cpp" |
          sed -e 's/std::chrono::steady_clock/TestClock/g' -e 's/std::mutex/StepMutex/g' \
              -e 's/std::condition_variable/Alarm/g' -e 's/^        LogThreads();$/        CLog::Snapshot();/' \
          > "$D/stop_steps.h" &&
          $CXX ${WERR:-} $flags -pthread -I "$D" "$S/jobs/stop_steps_test.cpp" -o "$D/t" ;;
      videoupdates) $RG_PY "$S/jobs/video_updates_gen.py" "$K" "$D" &&
        $CXX ${WERR:-} $SAN -I "$D" "$S/jobs/video_updates_test.cpp" -o "$D/t" ;;
      jobmanager|jobmanager-tsan|largetexture|largetexture-tsan|cleaner|cleaner-tsan)
        GTO=$RG_SHARED/gtest bash $S/jobs/jobs_build.sh "$K" $t "$D" ;;
      *) echo "no test $t"; false ;;
    esac
  } > "$D/build.log" 2>&1 < /dev/null
}
# run <test> <tree> <dir>: the test's run, its whole output on stdout
# the tests of the audio engine run in real time: on the processors of REGRESS_AUDIO_CPUS, where it names some
on_audio_cpus() {
  if [ -n "${REGRESS_AUDIO_CPUS:-}" ]; then taskset -c "$REGRESS_AUDIO_CPUS" "$@"; else "$@"; fi
}
run() {
  local t=$1 K=$2 D=$3 e
  case $t in
    skinchoice|libraryselection|picturelayers|steporder|filmfiles) timeout 12 "$D/t" ;;
    alsawrites) ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=1:quarantine_size_mb=24" timeout 60 "$D/t" ;;
    eac3packets|dtspackets|matpackets|musicpackets|flacseek) ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=1" timeout 35 "$D/t" ;;
    display) $RG_PY "$H/output/display_test.py" "$K" "$(cat "$D/ffmpeg")" "$D" ;;
    modelist) if [ "$K" = "$KT" ]; then $D/t 20000; else $D/t 4000; fi ;;
    reslist-address|reslist-thread) e=0
      [ $t = reslist-address ] && { $D/t same || e=1; }
      $D/t race new 20000 || e=1
      # (the way before, which the test carries: it must be shown wrong)
      $D/t race old 20000 > $D/old.log 2>&1; echo "the way before: exit $?; $(grep -c 'ERROR: \|WARNING: ThreadSanitizer' $D/old.log) sanitizer reports"
      return $e ;;
    dvahead) $D/t $IN/windows-hashed.tsv $IN/windows-new-hashed.tsv ;;
    gainmapheif) $D/t $GMH_IN ;;
    gainmaphr) $D/t headroom ;;
    dualmode-table) $D/t > $D/out.log 2>&1; grep -a '^table:' $D/out.log > $D/table.txt
      diff $H/ref/dualmode-table.txt $D/table.txt | grep '^[<>]' | sed 's/^/FAIL: table line differs: /' | head -n 2000
      echo "table: $(wc -l < $D/table.txt) lines, ref/dualmode-table.txt $(wc -l < $H/ref/dualmode-table.txt)"
      cmp -s $H/ref/dualmode-table.txt $D/table.txt ;;
    strings) $RG_PY $D/t $K ;;
    src_check) $RG_PY $D/t $K ;;
    fpdeep_src|modechoice_src|demuxorder_src) $RG_PY $D/t $K ;;
    eos) env $RG_GPU_ENV LP_NUM_THREADS=${LP_NUM_THREADS:-4} timeout 900 $D/t ;;
    render_refused) env $RG_GPU_ENV LP_NUM_THREADS=${LP_NUM_THREADS:-4} timeout 1200 $D/t $IN/BL_EL.mkv ;;
    drmconnector-*) ( cd $D && ./conn ${t#drmconnector-} ) ;;
    pieces) ( cd $D && ./t ) ;;
    aesink-same) $D/aesink-address same > $D/same.txt; e=$?; cat $D/same.txt
      diff $H/ref/aesink-same.txt $D/same.txt | grep '^[<>]' | sed 's/^/FAIL: differs from ref\/aesink-same.txt: /'
      [ $e = 0 ] && cmp -s $H/ref/aesink-same.txt $D/same.txt ;;
    aesink-race) e=0
      for san in thread address; do
        TSAN_OPTIONS="halt_on_error=0 report_signal_unsafe=0" timeout 1200 $D/aesink-$san race 300 > $D/race-$san.log 2>&1 || e=1
        echo "race ($san): $(grep -c 'WARNING: ThreadSanitizer' $D/race-$san.log) ThreadSanitizer reports, $(grep -c 'ERROR: AddressSanitizer' $D/race-$san.log) AddressSanitizer errors; $(grep '^race:' $D/race-$san.log)"
        grep -q 'WARNING: ThreadSanitizer\|ERROR: AddressSanitizer' $D/race-$san.log && e=1
      done
      return $e ;;
    # The engine can drop queued releases at shutdown or lose messages as
    # streams drain. Check their lifetimes in a fresh process and run every
    # other address-sanitized case in the same binary exactly once.
    audio-asan)
      local lifetime=Orders.DrainQueuedBuffers:Sounds_.ReleasesOnShutdown
      ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=1" \
        timeout 60 "$D/t" --gtest_color=no --gtest_filter="$lifetime" > "$D/lifetime.log" 2>&1
      e=$?
      sed 's/^/audio lifetime: /' "$D/lifetime.log" || return 1
      [ "$e" = 0 ] && grep -Fxq '[  PASSED  ] 2 tests.' "$D/lifetime.log" || return 1
      on_audio_cpus timeout 3600 "$D/t" --gtest_filter="-$lifetime" ;;
    # (a mutant of the speed is caught by the first test that fails)
    audio-speed) on_audio_cpus timeout 3600 $D/t --gtest_fail_fast ;;
    audio-delayed) PP_TOLD=1 HADES_ROOM_MS=170 on_audio_cpus timeout 3600 $D/t --gtest_filter="$AUDIO_DELAYED" ;;
    # (1.3: the audio engine runs in real time; a report of ThreadSanitizer stops it)
    audio-*) TSAN_OPTIONS="halt_on_error=1 report_signal_unsafe=0" on_audio_cpus timeout 3600 $D/t ;;
    swig) $RG_PY $D/t $K "$REGRESS_LE_BUILD" $D/out > $D/out.txt 2>&1; e=$?; cat $D/out.txt
      local n; n=$(sed -n 's/^lines with Hades text: //p' $D/out.txt)
      [ "$n" = "$SWIG_HADES_LINES" ] || echo "FAIL: lines with Hades text ${n:-none}, $SWIG_HADES_LINES expected"
      return $e ;;
    widths) $RG_PY $D/t $K ;;
    aus) $RG_PY $H/stereo/mkaus.py $IN/bd1080.264 $D/aus && $D/t $D/aus ;;
    settings_resize-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 180 $D/t ;;
    settings_resize*) timeout 120 $D/t ;;
    vrr_pacer) timeout 60 $D/t 10 ;;
    chroma_shader|chroma_edges) env $RG_GPU_ENV timeout 600 $D/t $K ;;
    copy_dither) env $RG_GPU_ENV timeout 600 $D/t ;;
    copy_moved) env $RG_GPU_ENV timeout 600 $D/t ;;
    stereo-names|cefix-src|permemory-src|devchange-src|vpaudio-src|keepalive-src|discsounds-src|keptposition-src|forcedstandin-src|\
    bdpglang-src) $RG_PY $D/t $K ;;
    ae_link) $RG_PY $D/t $K "$REGRESS_LE_BUILD" $H/fix/stubs ;;
    edidpath) $D/t $IN/edid/lg-c5-direct.bin $IN/edid/lg-c5-sound-bar.bin $IN/edid/receiver-denon.bin \
                $IN/edid/receiver-onkyo.bin $IN/edid/receiver-pioneer.bin -- $IN/edid/tv-lg-1.bin $IN/edid/tv-lg-2.bin \
                $IN/edid/tv-lg-3.bin ;;
    cachedefaults*) $D/t $K ;;
    speakerplan) $D/t $K $IN/edid/lg-c5-direct.bin $IN/edid/lg-c5-sound-bar.bin $IN/edid/receiver-denon.bin \
                   $IN/edid/receiver-onkyo.bin $IN/edid/tv-lg-1.bin $IN/edid/lg-c5-tv-speakers.bin ;;
    item_publication|item_publication-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 35 "$D/t" ;;
    prime_handoff) timeout 35 "$D/t" ;;
    # (the CGBMDevice of the test is never freed, as Kodi's lives until the end: the deleter of the device)
    gbm_surface) printf 'leak:CGBMUtils::CreateDevice\n' > $D/lsan.supp &&
                 LSAN_OPTIONS=suppressions=$D/lsan.supp timeout 60 $D/t ;;
    hdr_frame|hdr_tunnel|dv_signal|first_draw) timeout 35 "$D/t" ;;
    limited_range|limited_range-old-rule) env $RG_GPU_ENV timeout 300 $D/t ;;
    settle_src) $RG_PY $D/t $K ;;
    projector_link|projector_panel|projector_control) timeout 600 $RG_PY $D/t $D/cli ;;
    projector_control-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 600 $RG_PY $D/t $D/cli ;;
    subtitlelift-src) $RG_PY $D/t $K $H/../../../packages/mediacenter/kodi-theme-Hades/overlay/xml ;;
    projector_src) $RG_PY $D/t $K $H/../../../packages/mediacenter/kodi-theme-Hades/overlay/xml ;;
    by_hand_src) $RG_PY $D/t $K $H/../../../packages/mediacenter/kodi-theme-Hades/overlay/xml ;;
    ui3d_src) $RG_PY $D/t $K $H/../../../packages/mediacenter ;;
    lut_src|info_refresh_src|keymap_check|lost_frames_src|panel_facts_src|videoframe_src|hdr10plus_src|sdrwide_src|dvpage_src|gap_src|held_sound_src|signal_src|sdr_gamut_src|subtitle_bars_src|film_shape_src|settings_default_src) $RG_PY $D/t $K ;;
    display_lut_loader-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 120 $D/t ;;
    chroma_src|disjoint_src|precision_src|power_src|fpown_src|linkbad_src|relink_src|othersoff_src|limited_range_src|hdr_type_src|hotplug_src|artcnn_src|upscaler_src|upscaledv_src|gainmap_src|gainmapheif_src|profiles_src|summary_src|playpage_src|enginenow_src|declares_src|dv1080_src|hdr10plusdp_src|dvtrydisplay_src|dvprofile20_src|scopes_src|chosen_src|filecache_src|bluray_analysis_src|kept_src|credentials_src|discimage_src|eac3set_src|onecon_src|knownredirect_src) $RG_PY $D/t $K ;;
    udf-lifetime|udf-lifetime-tsan)
      TSAN_OPTIONS=halt_on_error=1 timeout 60 "$D/t" \
        "$K/xbmc/video/test/testdata/moviestack_blurayiso/Movie_(2001)/Movie_(2001)_part1.iso" ;;
    bluray_analysis) timeout 300 $D/t $RG_W/bdclips ;;
    readers|bitmap|bitmapwhen|bitmaplive|video-share) timeout 35 "$D/t" ;;
    panel) "$D/t" "$K" ;;
    guiinfo_src) $RG_PY $D/t $K ;;
    aviunderscan_src) $RG_PY $D/t $K ;;
    hdrslot_test) $D/t $D ;;
    shorterlines_src) $RG_PY $D/t $K ;;
    hdrslot_src) $RG_PY $D/t $K $H/../../.. ;;
    hdr10menus_src) $RG_PY $D/t $K ;;
    sdrashdr10_src) $RG_PY $D/t $K ;;
    sdrashdr10_gl) env $RG_GPU_ENV timeout 300 $D/t ;;
    tunnel_window_test) env $RG_GPU_ENV timeout 120 $D/t ;;
    edidreturn_src) $RG_PY $D/t $K ;;
    dp420_src) $RG_PY $D/t $K ;;
    linkdither_src) $RG_PY $D/t $K ;;
    # One 2 GiB cache and two 1 GiB caches leave 2 GiB for the rest of this group.
    netcache) ASAN_OPTIONS=detect_leaks=0:quarantine_size_mb=16 timeout 1500 \
                $RG_PY $D/check.py $D/t --jobs 3 --out $D/out ;;
    font) $D/t $K/addons/skin.estuary/fonts/NotoSans-Regular.ttf $K/addons/skin.estuary/fonts/NotoMono-Regular.ttf ;;
    fontweight) $D/t $H/../../../packages/mediacenter/kodi/brand/src/Jost-VariableFont_wght.ttf \
                  $K/addons/skin.estuary/fonts/NotoSans-Regular.ttf ;;
    libasspar) bash $D/run-libass.sh $K $D/out ;;
    scopes) timeout 300 "$D/t" ;;
    scopes_gl) timeout 900 $D/t ;;
    untagged) timeout 35 "$D/t" ;;
    scopeactions|scopepercentiles|scopedrawer|scopesdr) timeout 35 "$D/t" ;;
    stopsteps|stopsteps-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 30 "$D/t" ;;
    jobmanager-tsan|largetexture-tsan|cleaner-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 600 $D/t ;;
    jobmanager|largetexture|cleaner) timeout 600 $D/t ;;
    # (its files in a folder of its own under the test's)
    profilesio|profilevideo|profileundo|profileeditor) TMPDIR=$D timeout 120 $D/t ;;
    linebreak) $D/t $D/ref.txt ;;
    # (its files in a folder of its own under the test's)
    lang-overlay) timeout 120 $D/t $D/work ;;
    lang-names) timeout 120 $D/t $D/work $K/system/language-names ;;
    lang-tags) timeout 120 $D/t $K/system/language-subtag-registry.txt ;;
    linkbpc|outputsaid) timeout 60 $D/t $D/work ;;
    lang-src) $RG_PY $D/t $K ;;
    *) $D/t ;;
  esac
}
# the line that says a test passed, and the line of a failed check
pass_re() {
  case $1 in
    p5always) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    policy) echo '^policy: [1-9][0-9]* checks, 0 failed' ;;
    measurement_queue) echo '^MEASUREMENT-QUEUE PASSED [(]26 checks, 0 failures[)]$' ;;
    filmarea) echo '^FILMAREA PASSED [(]19 checks, 0 failures[)]$' ;;
    opaquegui) echo '^OPAQUEGUI PASSED [(]29 checks, 0 failures[)]$' ;;
    delivery) echo '^DELIVERY PASSED [(]96 checks, 0 failures[)]$' ;;
    hdr10plus_scene) echo '^HDR10[+] scene: 24 checks, 0 failed$' ;;
    hdr10plus_src) echo '^HDR10PLUS-SRC PASSED$' ;;
    gap_src) echo '^GAP-SRC PASSED$' ;;
    reachable) echo '^REACHABLE-TEST: [1-9][0-9]* cases .*, 0 wrong' ;;
    anyhz) echo '^ANYHZ-TEST PASSED' ;;
    hdr10tunnel) echo '^HDR10TUNNEL-TEST PASSED$' ;;
    strings) echo '^PROJECTOR-STRINGS PASSED' ;;
    widths) echo 'rows over their space: 0' ;;
    dveos) echo '^X1 16 cases, 0 failed' ;;
    eos) echo '^eos: [1-9][0-9]* checks, 0 failed' ;;
    modelist) echo '^PASSED: 0 of [1-9][0-9]* checks failed' ;;
    reslist-*) echo '^race new: [1-9][0-9]* lists made again, [1-9][0-9]* reads, 0 entries read half made$' ;;
    dualmode-table) echo '^table: [1-9][0-9]* lines' ;;
    *_test) echo '(-TEST PASSED|^HDRSETTLE-TEST: [1-9][0-9]* checks, 0 failed)' ;;
    deep_read) echo '^DEEP-READ 79 checks 0 failures$' ;;
    linkdepth) echo 'LINKDEPTH-TEST PASSED' ;;
    linkbpc) echo 'LINKBPC-TEST PASSED' ;;
    outputsaid) echo 'OUTPUTSAID-TEST PASSED' ;;
    src_check) echo '^SRC-CHECK PASSED' ;;
    render_refused) echo '^RENDER-REFUSED PASSED' ;;
    drmconnector-*) echo ' PASSED \(0 failed\)$' ;;
    retiredkept) echo '^RETIRED-KEPT PASSED' ;;
    pieces) echo '^PIECES PASSED' ;;
    aesink-same) echo 'SAME DONE' ;;
    aesink-race) echo '^race \(address\): 0 ThreadSanitizer reports, 0 AddressSanitizer errors' ;;
    # (googletest says "1 test." for one)
    audio-*) echo '^\[  PASSED  \] [1-9][0-9]* tests?\.' ;;
    seek) echo '^PASSED: [1-9][0-9]* passed, 0 failed' ;;
    playerchanges) echo '^PLAYER CHANGES PASSED$' ;;
    timelinelists) echo '^TIMELINE-LISTS PASSED$' ;;
    speakers) echo '^SPEAKERS-TEST PASSED$' ;;
    speakerplan) echo '^SPEAKER-PLAN PASSED$' ;;
    edidpath) echo '^EDIDPATH-TEST PASSED$' ;;
    cachedefaults*) echo '^CACHEDEFAULTS-TEST PASSED$' ;;
    dvpathprior*) echo '^DVPATHPRIOR-TEST PASSED$' ;;
    steploads) echo '^STEP-LOADS PASSED: [1-9][0-9]* checks$' ;;
    halvingchoice) echo '^HALVING-CHOICE PASSED: [1-9][0-9]* checks$' ;;
    swig) echo "^lines with Hades text: $SWIG_HADES_LINES\$" ;;
    fadelabel) echo '^PASSED: 0 of [1-9][0-9]* passes' ;;
    textbox) echo '^TEXTBOX-TEST PASSED: 0 of [1-9][0-9]* checks failed$' ;;
    audio-follow|audio-kept|offsets|capture-convert|cec-keys|cefix-ae|stereo-eye|permemory|video-frame|ae-actor|ae-devchange|activearea|eac3burst|rgbrange) echo '^\[  PASSED  \] [1-9][0-9]* tests?\.' ;;
    videoframe_gl) echo '^PASSED$' ;;
    screenshot_numbers) echo '^Screenshot numbers: 24 checks, 0 failed$' ;;
    dv_capture) echo '^DV capture: 14 checks, 0 failed$' ;;
    videoframe_src) echo '^VIDEOFRAME-SRC PASSED$' ;;
    pngmeta*) echo '^PNGMETA-TEST ALL PASSED$' ;;
    stereo-names) echo '^STEREO-NAMES PASSED$' ;;
    font) echo '^FONT-TEST PASSED$' ;;
    fontweight) echo '^WEIGHT-TEST PASSED: 0 of [1-9][0-9]* checks failed$' ;;
    linebreak) echo '^LINEBREAK PASSED$' ;;
    framerate48) echo '^FRAMERATE48 PASSED$' ;;
    pausesubs*) echo '^PAUSESUBS PASSED$' ;;
    sounddelay) echo '^ALL PASSED \(0 failures\)$' ;;
    keptposition|keptposition-old-rule) echo '^KEPTPOSITION PASSED$' ;;
    keptposition-src) echo '^KEPTPOSITION-SRC PASSED$' ;;
    subtitlelift|subtitlelift-old-rule) echo '^SUBTITLELIFT PASSED$' ;;
    subtitlelift-src) echo '^SUBTITLELIFT-SRC PASSED$' ;;
    forcedstandin|forcedstandin-old-rule) echo '^FORCEDSTANDIN PASSED \(0 failed\)$' ;;
    forcedstandin-src) echo '^FORCEDSTANDIN-SRC PASSED$' ;;
    bdpglang|bdpglang-old-rule) echo '^BDPGLANG PASSED \(0 failed\)$' ;;
    bdpglang-src) echo '^BDPGLANG-SRC PASSED$' ;;
    cefix-src) echo '^CEFIX-SRC PASSED$' ;;
    ae_link) echo '^AE-LINK PASSED$' ;;
    eac3set_src) echo '^EAC3-SET-SRC PASSED$' ;;
    permemory-src) echo '^PERMEMORY-SRC PASSED$' ;;
    devchange-src) echo '^DEVCHANGE-SRC PASSED$' ;;
    vpaudio-src) echo '^VPAUDIO-SRC PASSED$' ;;
    keepalive-src) echo '^KEEPALIVE-SRC PASSED$' ;;
    discsounds-src) echo '^DISCSOUNDS-SRC PASSED$' ;;
    aus|depth|autodepth*|hdr3d_gl*|hdrdepth_gl|sdrcontainer_gl|limited_range|stereo3d*|fpown_gl|fpdumb_gl|fpeyes_gl*|fpcommit|dirtyeyes*|guifbo_gl*|addondraw_gl*|fontbatch_gl*|osdgui_gl*|fallback2d*|pc3d*|r3d|swapeyes|picturedepth|stereolines|libasspar) echo '^0 failed$' ;;
    fpown_src) echo '^FPOWN-SRC PASSED$' ;;
    bdimage*) echo '^BD-IMAGE PASSED' ;;
    bdpalette*) echo '^BD-PALETTE PASSED' ;;
    stereo_caption) echo '^Stereo captions: 1016 pairs, 52 controls, 0 errors$' ;;
    stereoout*) echo '^STEREO-OUT PASSED' ;;
    stereolabel*) echo '^STEREO-LABEL PASSED' ;;
    fpprobe*) echo '^FP-PROBE PASSED' ;;
    choice3d*) echo '^CHOICE-3D PASSED' ;;
    hdr10refused*) echo '^HDR10-REFUSED PASSED' ;;
    videohole*) echo '^VIDEO-HOLE PASSED' ;;
    fpexit*) echo '^FP-EXIT PASSED' ;;
    chapter*) echo '^CHAPTER PASSED' ;;
    queuelevel*) echo '^QUEUE-LEVEL PASSED' ;;
    fpdeep_gl*) echo '^0 failed$' ;;
    stereo64*) echo '^STEREO-64 PASSED' ;;
    stereoinplace*) echo '^STEREO-IN-PLACE PASSED' ;;
    twopictures*) echo '^TWO-PICTURES PASSED' ;;
    filebitrate*) echo '^FILE-BITRATE PASSED' ;;
    mvwork*) echo '^MV-WORK PASSED' ;;
    ptsoffset*) echo '^PTS-OFFSET PASSED' ;;
    pgsequence*) echo '^PG-SEQUENCE PASSED' ;;
    titleshift*) echo '^TITLE-SHIFT PASSED' ;;
    crop*) echo '^CROP PASSED' ;;
    demuxorder_src) echo '^DEMUXORDER-SRC PASSED$' ;;
    demuxorder*) echo '^DEMUX-ORDER PASSED' ;;
    guidepth*) echo '^GUI-DEPTH PASSED' ;;
    interleave_gl*) echo '^0 failed$' ;;
    fpdeep_src) echo '^FPDEEP-SRC PASSED$' ;;
    fpdeep*) echo '^FPDEEP-TEST PASSED' ;;
    shiftkept*) echo '^SHIFT-KEPT PASSED' ;;
    modechoice_src) echo '^MODECHOICE-SRC PASSED$' ;;
    refclock) echo '^REFCLOCK-TEST PASSED' ;;
    bdjstill*) echo '^BDJ-STILL PASSED' ;;
    bdjump) echo '^BD-JUMP PASSED' ;;
    drainprogress*) echo '^DRAIN-PROGRESS PASSED' ;;
    pendingpicture*) echo '^PENDING-PICTURE PASSED' ;;
    seekdrop*) echo '^SEEK-DROP PASSED: 592 checks, 0 failed$' ;;
    sparepicture*) echo '^SPARE-PICTURE PASSED: 67 checks, 0 failed$' ;;
    picturetimes*) echo '^PICTURE-TIMES PASSED: 1058 checks, 0 failed$' ;;
    timeline) echo '^TIMELINE PASSED' ;;
    linkbad_src) echo '^LINKBAD-SRC PASSED$' ;;
    relink_src) echo '^RELINK-SRC PASSED$' ;;
    othersoff_src) echo '^OTHERSOFF-SRC PASSED$' ;;
    limited_range_src) echo '^LIMITED-RANGE-SRC PASSED$' ;;
    hdr_type_src) echo '^HDR-TYPE-SRC PASSED$' ;;
    hotplug_src) echo '^HOTPLUG-SRC PASSED$' ;;
    settings_resize*) echo '^[1-9][0-9]* checks, 0 failed' ;;
    resinplace) echo '^RES-IN-PLACE PASSED$' ;;
    vrr|vrr_gui|vrr_video|display_modes|display_lut|exact_rate|video_size|picture_timing|content_type|boot_option|hdr_colour|hdr_type|buffer_wait|live_bitrate|disp_loss_order) echo '^PASSED$' ;;
    display_lut_loader|display_lut_loader-tsan|mmr_table_choice|conversion_way) echo '^PASSED$' ;;
    lut_src) echo '^LUT-SRC PASSED$' ;;
    display_values|screen_shape|native_fit) echo '^PASSED: 0 failed of ' ;;
    by_hand_src) echo '^BY-HAND-SRC PASSED$' ;;
    info_refresh_src) echo '^INFO-REFRESH-SRC PASSED$' ;;
    keymap_check) echo '^KEYMAP-CHECK PASSED$' ;;
    lost_frames_src) echo '^LOST-FRAMES-SRC PASSED$' ;;
    panel_facts_src) echo '^PANEL-FACTS-SRC PASSED$' ;;
    sdrwide_src) echo '^SDRWIDE-SRC PASSED$' ;;
    dvpage_src) echo '^DVPAGE-SRC PASSED$' ;;
    held_sound_src) echo '^HELD-SOUND-SRC PASSED$' ;;
    signal_src) echo '^SIGNAL-SRC PASSED$' ;;
    sdr_gamut_src) echo '^SDR-GAMUT-SRC PASSED$' ;;
    subtitle_bars_src) echo '^SUBTITLE-BARS-SRC PASSED$' ;;
    film_shape_src) echo '^FILM-SHAPE-SRC PASSED$' ;;
    film_shape) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    ui3d_src) echo '^UI3D-SRC PASSED$' ;;
    settings_default_src) echo '^SETTINGS-DEFAULT-SRC PASSED$' ;;
    power_src) echo '^POWER-SRC PASSED$' ;;
    filecache_src) echo '^FILECACHE-SRC PASSED$' ;;
    credentials_src) echo '^CREDENTIALS-SRC PASSED$' ;;
    udf-lifetime|udf-lifetime-tsan) echo '^UDF LIFETIME PASSED$' ;;
    discimage_src) echo '^DISCIMAGE-SRC PASSED$' ;;
    onecon_src) echo '^ONECON-SRC PASSED$' ;;
    knownredirect_src) echo '^KNOWNREDIRECT-SRC PASSED$' ;;
    bluray_analysis_src) echo '^BLURAY-ANALYSIS-SRC PASSED$' ;;
    kept_src) echo '^KEPT-SRC PASSED$' ;;
    bluray_analysis) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    filecache) echo '^ALL PASSED: [0-9]+ of [0-9]+$' ;;
    picture_output) echo '^DV output settings: 20 checks, 0 failed$' ;;
    picture_defaults|sound_changes|light_seen|subtitle_bars|subtitle_bars_gl|info_refresh|verdict|start_skips|clock_align|choice_time|gpu_clock_two|sync_landing|measured_latency|dv_black_hold|held_sound|held_scroller|sdr_gamut|subtitle_bars_mode|scene_ahead) echo '^PASSED$' ;;
    delay_accounting) echo '^DELAY-ACCOUNTING PASSED$' ;;
    vrr_pacer) echo '^interval against the one asked for: ' ;;
    chroma_start) echo '^CHROMA-START PASSED$' ;;
    chroma_step) echo '^CHROMA-STEP PASSED$' ;;
    chroma_src) echo '^CHROMA-SRC PASSED$' ;;
    gpu_disjoint) echo '^GPU-DISJOINT PASSED$' ;;
    disjoint_src) echo '^DISJOINT-SRC PASSED$' ;;
    precision_src) echo '^PRECISION-SRC PASSED$' ;;
    chroma_shader) echo '^CHROMA-SHADER PASSED$' ;;
    chroma_edges) echo '^CHROMA-EDGES PASSED$' ;;
    copy_dither) echo '^COPY-DITHER PASSED$' ;;
    copy_moved) echo '^COPY-MOVED PASSED$' ;;
    projector_policy) echo '^PROJECTOR-POLICY PASSED$' ;;
    projector_link) echo '^PROJECTOR-LINK PASSED$' ;;
    projector_commands) echo '^PROJECTOR-COMMANDS PASSED$' ;;
    projector_panel) echo '^PROJECTOR-PANEL PASSED$' ;;
    projector_control|projector_control-tsan) echo '^PROJECTOR-CONTROL PASSED$' ;;
    projector_src) echo '^PROJECTOR-SRC PASSED$' ;;
    projector_settle) echo '^PROJECTOR-SETTLE PASSED$' ;;
    settle_src) echo '^SETTLE-SRC PASSED$' ;;
    item_publication|item_publication-tsan) echo '^ITEM PUBLICATION PASSED$' ;;
    prime_handoff) echo '^PRIME-HANDOFF PASSED$' ;;
    gbm_surface) echo '^GBM-SURFACE PASSED$' ;;
    artcnn_src) echo '^ARTCNN-SRC PASSED$' ;;
    upscaler_src) echo '^UPSCALER-SRC PASSED$' ;;
    upscaledv_src) echo '^UPSCALEDV-SRC PASSED$' ;;
    display) echo '^DISPLAY PASSED$' ;;
    converter_precision) echo '^CONVERTER-PRECISION PASSED$' ;;
    converter_paths) echo '^CONVERTER-PATHS PASSED$' ;;
    declares_src) echo '^DECLARES-SRC PASSED$' ;;
    dvraster) echo '^DVRASTER-TEST PASSED ' ;;
    dvrpu) echo '^DVRPU-TEST PASSED$' ;;
    dv1080_src) echo '^DV1080-SRC PASSED$' ;;
    hdr10plusdp_src) echo '^HDR10PLUSDP-SRC PASSED$' ;;
    dvtrydisplay_src) echo '^DVTRYDISPLAY-SRC PASSED$' ;;
    dvprofile20_src) echo '^DVPROFILE20-SRC PASSED$' ;;
    aviunderscan_src) echo '^AVIUNDERSCAN-SRC PASSED$' ;;
    hdrslot_test) echo '^HDRSLOT-TEST PASSED$' ;;
    shorterlines_test) echo '^SHORTERLINES-TEST PASSED ' ;;
    shorterlines_src) echo '^SHORTERLINES-SRC PASSED$' ;;
    hdrslot_src) echo '^HDRSLOT-SRC PASSED$' ;;
    playback_controls) echo '^PLAYBACK CONTROLS PASSED$' ;;
    tunnel_link) echo '^HDR TUNNEL LINK PASSED \(.* checks, 0 failed\)$' ;;
    tunnel_window) echo '^TUNNEL WINDOW PASSED \(.* checks, 0 failed\)$' ;;
    sdr_window) echo '^SDR window checks=46 failures=0$' ;;
    sdr_panel) echo '^SDR selection: three signals, 29 exclusions, three failed starts, next video, hotplug and double press passed$' ;;
    scaling_time) echo '^checks=88 failures=0$' ;;
    video_clocks) echo '^VIDEO CLOCKS PASSED$' ;;
    hdr10menus_src) echo '^HDR10MENUS-SRC PASSED$' ;;
    sdrashdr10_src) echo '^SDRASHDR10-SRC PASSED$' ;;
    sdrashdr10_test) echo '^SDRASHDR10-TEST PASSED$' ;;
    sdrashdr10_gl) echo '^0 failed$' ;;
    edidreturn_src) echo '^EDIDRETURN-SRC PASSED$' ;;
    dp420_src) echo '^DP420-SRC PASSED$' ;;
    linkdither_src) echo '^LINKDITHER-SRC PASSED$' ;;
    guiinfo_src) echo '^GUIINFO-SRC PASSED$' ;;
    upscaler_choice) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    gainmap) echo '^GAINMAP-TEST ALL PASSED$' ;;
    gainmaphr) echo '^GAINMAP-HEADROOM ALL PASSED$' ;;
    gainmap_src) echo '^GAINMAP-SRC PASSED$' ;;
    gainmapheif) echo '^GAINMAPHEIF-TEST ALL PASSED$' ;;
    gainmapheif_src) echo '^GAINMAPHEIF-SRC PASSED$' ;;
    deeprgb) echo '^DEEPRGB-TEST PASSED$' ;;
    deeprgb_gl) echo '^0 failed$' ;;
    profilevideo) echo '^ALL PASSED: 131 of 131$' ;;
    profileundo) echo '^ALL PASSED: 22 of 22$' ;;
    profiles) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    profiles_src) echo '^PROFILES-SRC PASSED$' ;;
    scopes|scopes_gl) echo '^PASSED$' ;;
    scopes_src) echo '^SCOPES-SRC PASSED$' ;;
    profilesio) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    chosen) echo '^ALL PASSED: 48 of 48$' ;;
    chosen_src) echo '^CHOSEN-SRC PASSED$' ;;
    summary) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    summary_src) echo '^SUMMARY-SRC PASSED$' ;;
    playpage) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    playpage_src) echo '^PLAYPAGE-SRC PASSED$' ;;
    enginenow) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    enginenow_src) echo '^ENGINENOW-SRC PASSED$' ;;
    jobmanager|jobmanager-tsan) echo '^\[  PASSED  \] [1-9][0-9]* tests?\.' ;;
    cleaner|cleaner-tsan) echo '^IMAGE CLEANER PASSED: 10 checks, 0 failed$' ;;
    stopsteps|stopsteps-tsan) echo '^SHUTDOWN REPORT PASSED$' ;;
    videoupdates) echo '^VIDEO UPDATES PASSED$' ;;
    largetexture|largetexture-tsan) echo '^PASSED$' ;;
    *) echo '^ALL PASSED' ;;
  esac
}
fail_re() {
  case $1 in
    converter_precision|converter_paths) echo '^FAIL: ' ;;
    audio-follow|audio-kept|offsets|capture-convert|cec-keys|cefix-ae|stereo-eye|permemory|video-frame|ae-actor|ae-devchange|activearea|eac3burst|rgbrange) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;;
    audio-speed*|audio-remap) echo '^\[  FAILED  \] [A-Za-z0-9_/]+\.[A-Za-z0-9_]+' ;;
    audio-*) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;;
    jobmanager|jobmanager-tsan) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;;
    largetexture|largetexture-tsan) echo '^FAIL: ' ;;
    widths) echo 'OVER' ;;
    reachable-eager) echo '^MODE-LAZY WRONG:' ;;
    reachable*) echo '^WRONG' ;;
    *) echo '^FAIL' ;;
  esac
}
# the tests that run with the GPU or a minute's wait, one at a time
heavy() { case $1 in eos|render_refused|scopes_gl|chroma_shader|chroma_edges|drmconnector-bounded|pieces|aesink-race|reslist-*|netcache) return 0 ;; *) return 1 ;; esac; }

# check <test>...: each test against the tree as it is: built (WERR=-Werror where its flags take it), run, judged
check() {
  local t D L v
  for t in "$@"; do
    D=$RG_W/t/$t L=$RG_W/logs/$t.log
    rg_fresh "$D"
    if ! WERR=-Werror build $t "$KT" "$D"; then
      rg_item "$t" FAILED "not built: $(grep -a -m1 -E 'error|FAIL' $D/build.log | cut -c1-180)"; continue
    fi
    check_built "$t" "$D" "$L"
  done
}
# Compare the complete packet suite, including each failure, with this tree's expected cases.
packet_result() {
  local log=$1 name=$2 count=$3 result
  if [ "$(rg_san "$log")" = 0 ] &&
     result=$($RG_PY "$H/cefix/packets/check.py" "$log" "$name" "$count") &&
     [ "$result" = "PASSED 21 packet tests, $count expected failures" ]; then
    echo "$result"
  else
    echo "FAILED packet tests $name, see the log"
  fi
}
dts_result() {
  local log=$1 name=$2 count=$3 result
  if [ "$(rg_san "$log")" = 0 ] &&
     result=$($RG_PY "$H/audio/dts/check.py" "$log" "$name" "$count") &&
     [ "$result" = "PASSED 73 DTS groups, $count expected failures" ]; then
    echo "$result"
  else
    echo "FAILED DTS packet tests $name, see the log"
  fi
}
flac_result() {
  local log=$1 name=$2 want=$3 summary result file=$H/audio/music/flac_seek_expected.tsv
  if [ "$want" = 0 ]; then summary="LOSSLESS SEEK PASSED (0 failed)"
  else summary="LOSSLESS SEEK FAILED ($want failed)"; fi
  result=$(rg_exact_checks "$log" 72 "$want" "$summary" "$file" "$name")
  if [[ $result != PASSED* ]]; then
    echo "$result"
    return
  fi
  # A repeated rate or channel layout must not stand in for a missing one.
  if LC_ALL=C awk '
    FILENAME == ARGV[1] {
      if (sub(/^#case\t/, "")) {
        if (!length || used[$0]++) bad = 1
        labels[++n] = $0
      }
      next
    }
    /^(ok|FAIL): / {
      sub(/^(ok|FAIL): /, "")
      if ($0 != labels[++seen]) bad = 1
    }
    END { exit (bad || n != 72 || seen != n) }
  ' "$file" "$log"; then
    echo "$result"
  else
    echo "FAILED $name: wrong lossless case list or order"
  fi
}
music_result() {
  local log=$1 name=$2 count=$3 result
  if [ "$(rg_san "$log")" = 0 ] &&
     result=$($RG_PY "$H/audio/music/check.py" "$log" "$name" "$count") &&
     [ "$result" = "PASSED 40 music packet groups, $count expected failures" ]; then
    echo "$result"
  else
    echo "FAILED music packet tests $name, see the log"
  fi
}
mat_result() {
  local log=$1 name=$2 count=$3 result
  if [ "$(rg_san "$log")" = 0 ] &&
     result=$($RG_PY "$H/audio/mat/check.py" "$log" "$name" "$count") &&
     [ "$result" = "PASSED 87 MAT groups, $count expected failures" ]; then
    echo "$result"
  else
    echo "FAILED MAT packet tests $name, see the log"
  fi
}
alsa_result() {
  local log=$1 name=$2 count=$3 result
  if [ "$(rg_san "$log")" = 0 ] &&
     result=$($RG_PY "$H/audio/alsa/check.py" "$log" "$name" "$count") &&
     [ "$result" = "PASSED 45 ALSA groups, $count expected failures" ]; then
    echo "$result"
  else
    echo "FAILED ALSA write tests $name, see the log"
  fi
}
# GoogleTest prints a failure once per case and once in the summary. Check all case names,
# including the passing controls, before counting those lines. The two identical sets of
# failures for a missing debit and an unbounded retry must have different causes.
recovery_cases() {
  local bad='' loop=0
  case "$2" in
    positive) ;;
    audio-recovery-gap) bad='PcmGap BurstGap MidGap SecondGapFailed Stopped' ;;
    audio-recovery-prime)
      bad='Idle Reopened NeverStarted ReopenFailed ChangedFormat SyncDrop CountPauseButNotSyncDrop PauseWhilePriming' ;;
    audio-recovery-counter|audio-recovery-unbounded)
      bad='NeverStarted Stopped SecondGapFailed ReopenFailed ChangedFormat CountPauseButNotSyncDrop'
      if [ "$2" = audio-recovery-unbounded ]; then loop=1; fi ;;
    audio-recovery-clock) bad='PcmGap BurstGap' ;;
    audio-recovery-compensation) bad='CompensationPause' ;;
    audio-recovery-replay) bad='NoReplayAfterShortWrite NoReplayOfShortBurst' ;;
    audio-recovery-format) bad='ChangedFormat' ;;
    audio-recovery-memory) bad='CountsStartAtZero' ;;
    audio-recovery-time) bad='PcmGap BurstGap MidGap SecondGapFailed' ;;
    audio-recovery-start) bad='NeverStarted Stopped ReopenFailed ChangedFormat' ;;
    *) return 1 ;;
  esac
  awk -v bad="$bad" -v loop="$loop" -v want="$3" '
    BEGIN {n=split(bad,a); for(i=1;i<=n;i++) reject[a[i]]=1}
    NR==FNR {
      if ($1=="TEST_F(BeforeSample,") {sub(/\)$/, "", $2); tests[$2]++; count++}
      next
    }
    /^unbounded self-trigger$/ {limited=1}
    $1=="[" && $3=="]" && $4~/^BeforeSample\./ {
      sub(/^BeforeSample\./, "", $4)
      if (!($4 in tests)) exit 1
      if ($2=="RUN") run[$4]++
      else if ($2=="OK") ok[$4]++
      else if ($2=="FAILED") failed[$4]++
      else exit 1
    }
    END {
      if (count!=19 || n*2!=want || limited+0!=loop) exit 1
      for (t in reject) if (!(t in tests)) exit 1
      for (t in tests)
        if (tests[t]!=1 || run[t]!=1 || failed[t]+0!=2*reject[t] || ok[t]+0!=1-reject[t]) exit 1
    }
  ' "$H/audio/engine_recovery.cpp" "$1"
}
# A timeout or a failure in another room test must not pass for the level
# left by a peak. Each missing reset halves both channels at the first frame.
room_cases() {
  awk -v peak="$2" '
    BEGIN {seek="ASeekForgetsThePreviousPeak"}
    NR==FNR {
      if ($1=="TEST_F(Room,") {sub(/\)$/, "", $2); tests[$2]++; count++}
      next
    }
    /^Post-seek frame / {
      if (state[seek]!=1 || NF!=7 || $3!="0" || $4!="got" || $6!="and" ||
          $5 !~ /^-0\.[0-9]+$/ || $7 !~ /^-0\.[0-9]+$/ ||
          $5+0 < -0.126 || $5+0 > -0.124 || $7+0 < -0.126 || $7+0 > -0.124) exit 1
      levels++
    }
    /^\[  FAILED  \] 1 test, listed below:$/ {summary++; next}
    $1=="[" && $3=="]" && $4~/^Room\./ {
      sub(/^Room\./, "", $4)
      if (!($4 in tests)) exit 1
      if ($2=="RUN" && !state[$4]) state[$4]=1
      else if ($2=="OK" && state[$4]==1 && !(peak && $4==seek)) state[$4]=2
      else if ($2=="FAILED" && peak && $4==seek && levels==1 &&
               ((state[seek]==1 && NF>4 && !summary) ||
                (state[seek]==2 && NF==4 && summary==1))) state[seek]++
      else exit 1
    }
    END {
      if (count!=6 || !(seek in tests) || levels+0!=peak) exit 1
      for (t in tests)
        if (tests[t]!=1 || state[t]!=2+(peak && t==seek)) exit 1
    }
  ' "$H/audio/engine_room.cpp" "$1"
}
# The mixer tests run twice with the engine. A negative run must fail only
# the intended case, once in the test log and once in its summary.
mix_cases() {
  local failed=''
  case "$2" in
    positive) ;;
    audio-mix-mute-ahead) failed=SyncMuteStopsAtTheEndOfThisMix ;;
    audio-mix-mute-only-secondary)
      failed='SyncMuteLeavesTheFramesKeptForResume ProgramEndsBeforeSyncPadding' ;;
    audio-mix-short-lead) failed=ShortLeadStillUsesItsLimiter ;;
    audio-mix-length-before) failed=ShorterAfterSync ;;
    audio-mix-reserve-before) failed=DelayBehindAnotherStream ;;
    audio-mix-fill-tail) failed=LongerSecondInputKeepsItsTimeAndSamples ;;
    audio-mix-early-time) failed=SyncAndMixAdvanceTheSameSourceClock ;;
    audio-mix-join-gap) failed=ADiscontinuityStaysSeparateFromAFadingTail ;;
    *)
      failed=$(awk -F '\t' -v k="$2" '$1 == k {print $2}' "$H/audio/engine_mix.tsv")
      [ -n "$failed" ] || return 1 ;;
  esac
  awk -v bad="$failed" '
    NR==FNR {
      if ($1=="TEST(AudioMix,") {sub(/\)$/, "", $2); tests[$2]++; count++}
      next
    }
    $1=="[" && $3=="]" && $4~/^AudioMix\./ {
      sub(/^AudioMix\./, "", $4)
      if (!($4 in tests)) exit 1
      if ($2=="RUN") run[$4]++
      else if ($2=="OK") ok[$4]++
      else if ($2=="FAILED") failed[$4]++
      else exit 1
    }
    END {
      if (count!=26) exit 1
      n=split(bad, names, " ")
      for (i=1; i<=n; ++i) {
        if (!(names[i] in tests) || expected[names[i]]++) exit 1
      }
      for (t in tests)
        if (tests[t]!=1 || run[t]!=1 || failed[t]+0!=2*expected[t] || ok[t]+0!=1-expected[t])
          exit 1
    }
  ' "$H/audio/engine_mix.cpp" "$1"
}
cache_result() {
  local test=$1 log=$2 dir=$3 name=$4 want=$5 detail
  if [ "$test" = cacheturns ]; then
    detail=$($RG_PY "$H/fix/cacheturns_check.py" "$log" "$name" "$want" 2>&1) ||
      { echo "FAILED ${detail:0:200}"; return; }
  else
    detail=$($RG_PY "$H/fix/netcache_check.py" --verify "$log" "$name" "$want" "$dir/out" 2>&1) ||
      { echo "FAILED ${detail:0:200}"; return; }
  fi
  if [ -z "$detail" ] || [[ $detail = *$'\n'* ]]; then echo 'FAILED invalid cache verdict'
  elif [ "$name" = reference ]; then echo "PASSED $detail"
  else echo "PASSED expected rejection ($detail)"; fi
}
check_built() {
  local t=$1 D=$2 L=$3 v
  rg_log "$L" run "$t" "$KT" "$D"
  if [[ $t = cacheturns || $t = netcache ]]; then
    v=$(cache_result "$t" "$L" "$D" reference 0)
  elif [ "$t" = cefix-ae ]; then
    v=$(rg_pass "$L" "$(pass_re "$t")" "$(fail_re "$t")")
    cefix_ae_cases "$L" || v="FAILED incomplete audio utility suite"
  elif [ "$t" = eac3packets ]; then
    v=$(packet_result "$L" positive 0)
  elif [ "$t" = dtspackets ]; then
    v=$(dts_result "$L" positive 0)
  elif [ "$t" = matpackets ]; then
    v=$(mat_result "$L" positive 0)
  elif [ "$t" = flacseek ]; then
    v=$(flac_result "$L" reference 0)
  elif [ "$t" = musicpackets ]; then
    v=$(music_result "$L" positive 0)
  elif [ "$t" = alsawrites ]; then
    v=$(alsa_result "$L" positive 0)
  elif [[ $t = audio-sinkae-asan || $t = audio-sinkae-tsan ]]; then
    v=$(rg_pass "$L" "$(pass_re "$t")" "$(fail_re "$t")")
    local test
    for test in AudioResync.PackedAndPlanar AudioResync.ClockAndBoundaries; do
      awk -v name="$test" '
        $1=="[" && $3=="]" && $4==name {
          if ($2=="RUN" && !state) state=1
          else if ($2=="OK" && state==1) state=2
          else state=3
        }
        END {exit !(state==2)}
      ' "$L" || v="FAILED incomplete $test"
    done
  elif [[ $t = audio-asan || $t = audio-tsan ]]; then
    v=$(rg_pass "$L" "$(pass_re "$t")" "$(fail_re "$t")")
    mix_cases "$L" positive || v="FAILED incomplete mixer suite"
    recovery_cases "$L" positive 0 || v="FAILED incomplete output recovery suite"
    room_cases "$L" 0 || v="FAILED incomplete room suite"
  elif [[ $t = vaapi_pool || $t = vaapi_sync ]]; then
    v=$(vaapi_result "$L" 0 reference "$t")
  elif [ "$t" = converter_precision ]; then
    v=$(rg_pass "$L" '^CONVERTER-PRECISION PASSED$' '^FAIL')
    [ "$(grep -ac '^28 checks, 0 failed$' "$L")" = 1 ] || v="FAILED precision coverage"
  elif [ "$t" = converter_paths ]; then
    v=$(rg_pass "$L" '^CONVERTER-PATHS PASSED$' '^FAIL')
    [ "$(grep -ac '^11302 checks, 0 failed$' "$L")" = 1 ] || v="FAILED converter coverage"
  elif [[ $t = hdr_frame || $t = hdr_tunnel || $t = dv_signal || $t = first_draw ]]; then
    v=$(hdr_frame_result "$L" 0 reference "$t")
  elif [ "$t" = scopeactions ]; then
    v=$(rg_exact_checks "$L" 222 0 "SCOPEACTIONS PASSED (0 failed)")
  elif [ "$t" = scopepercentiles ]; then
    v=$(rg_exact_checks "$L" 47 0 "SCOPEPERCENTILES PASSED (0 failed)")
  elif [ "$t" = untagged ]; then
    v=$(rg_exact_checks "$L" 101 0 "UNTAGGED: 101 checks, 0 failed")
  elif [ "$t" = scopedrawer ]; then
    v=$(rg_exact_checks "$L" 118 0 "SCOPEDRAWER PASSED (0 failed)")
  elif [ "$t" = scopesdr ]; then
    v=$(rg_exact_checks "$L" 41 0 "SCOPESDR PASSED (0 failed)")
  elif [ "$t" = chosen ]; then
    v=$(rg_exact_checks "$L" 48 0 "ALL PASSED: 48 of 48")
  elif [ "$t" = chosen_src ]; then
    v=$(rg_exact_checks "$L" 20 0 "CHOSEN-SRC PASSED")
  elif [ "$t" = profileeditor ]; then
    v=$(rg_exact_checks "$L" 141 0 "ALL PASSED: 141 of 141")
  elif [ "$t" = filmfiles ]; then
    v=$(rg_exact_checks "$L" 158 0 "FILM CHOICES PASSED (0 failed)")
  elif [ "$t" = libraryselection ]; then
    v=$(rg_exact_checks "$L" 55 0 "LIBRARY SELECTION PASSED (0 failed)")
  elif [ "$t" = picturelayers ]; then
    v=$(rg_exact_checks "$L" 69 0 "PICTURE LAYERS PASSED (0 failed)")
  elif [ "$t" = steporder ]; then
    v=$(rg_exact_checks "$L" 15 0 "STEP ORDER PASSED (46495 records, 0 failed)")
  elif [ "$t" = skinchoice ]; then
    v=$(rg_exact_checks "$L" 221 0 "SKIN CHOICE PASSED (0 failed)")
  elif [ "$t" = replacement ]; then
    v=$(rg_exact_checks "$L" 65 0 "REPLACEMENT PASSED (0 failed)")
  elif [ "$t" = install ]; then
    v=$(rg_exact_checks "$L" 65 0 "INSTALL PASSED (0 failed)")
  elif [[ $t = bitmap || $t = bitmapwhen || $t = bitmaplive ]]; then
    v=$(bitmap_result "$L" 0 reference "$t")
  elif [[ $t = crop_src || $t = crop_gl ]]; then
    v=$(crop_result "$L" "$t" 0 reference)
  elif [ "$t" = video-share ]; then
    v=$(rg_exact_checks "$L" 160 0 "ALL PASSED: 160 of 160")
  elif [ "$t" = readers ]; then
    v=$(rg_exact_checks "$L" 95 0 "READERS PASSED (0 failed)")
  elif [ "$t" = panel ]; then
    v=$(rg_exact_checks "$L" 47 0 "PANEL PASSED (0 failed)")
  elif [ "$t" = streamindex ]; then
    v=$(rg_exact_checks "$L" 27 0 "STREAMINDEX PASSED (0 failed)")
  elif [ "$t" = pgsobjects ]; then
    v=$(rg_exact_checks "$L" 11 0 "PGSOBJECTS PASSED (0 failed)")
  else
    v=$(rg_pass "$L" "$(pass_re "$t")" "$(fail_re "$t")")
  fi
  rg_item "$t" "$(rg_say "$v")" "$(rg_rest "$v")"
}
# must_fail <test> <expected>: a test built with the rule before it carries (-DOLD_RULE and the like) must fail
must_fail() {
  local t=$1 want=$2 D=$RG_W/t/$1 L=$RG_W/logs/$1.log v
  rg_fresh "$D"
  build $t "$KT" "$D" || { rg_item "$t" FAILED "not built: $(grep -a -m1 error $D/build.log | cut -c1-180)"; return; }
  rg_log "$L" run $t "$KT" "$D"
  if [ "$want" = exit ]; then
    [ "$(rg_exit $L)" != 0 ] && [ -n "$(rg_exit $L)" ] && v="PASSED it fails as it must: exit $(rg_exit $L)" || v="FAILED it passes: exit $(rg_exit $L)"
  else v=$(rg_fails "$L" "$want" "$(fail_re $t)"); fi
  rg_item "$t" "$(rg_say "$v")" "$(rg_rest "$v")"
}
# mutants <test>...: every mutant of mutants.py that names one of these tests, in parallel (the heavy ones one at a
# time): the tree copied with the mutant's edit, the test built against it and run; it must fail as written there
# Start the longest display sweeps first, and leave the quick checks for
# workers that finish early. Always grade in the original inventory order.
mode48_order() {
  awk '
    NF != 3 || seen[$1, $2]++ {exit 1}
    {
      slot = 5
      if ($2 == "mode48_choice") {
        split($3, choice, "/")
        slot = (choice[1] == "on-none" ? 1 : choice[1] == "off-made" ? 2 : choice[1] == "off" ? 3 : 4)
      }
      row[slot, ++n[slot]] = $0
    }
    END {
      if (!NR) exit 1
      for (i = 1; i <= 5; ++i)
        for (j = 1; j <= n[i]; ++j) print row[i,j]
    }
  ' "$1" > "$2" && [ "$(wc -l < "$1")" = "$(wc -l < "$2")" ]
}
mutants() {
  local list=$RG_W/mutants-$1.txt name t want n=0 order
  # REGRESS_REFERENCES=1: a first look at a tree that changed in many places, without the deliberate errors
  # (never a pass of the bench: its verdict misses their items)
  [ "${REGRESS_REFERENCES:-}" != 1 ] || { echo "the deliberate errors of $* are not run (REGRESS_REFERENCES)"; return 0; }
  $MUT list "$@" > "$list" || { rg_item "mutants-$1" FAILED "mutate.py list failed"; return; }
  order=$list
  if [ "$1" = mode48 ] && [ -n "${mode48_cache:-}" ] && [ "$RG_JOBS" -gt 1 ]; then
    order=$list.order
    mode48_order "$list" "$order" || rg_fail "display test order"
  fi
  while read -r name t want; do
    n=$((n + 1))
    while [ "$(jobs -r | wc -l)" -ge "$RG_JOBS" ]; do wait -n; done
    # Each network mutant already runs several large caches. Run it alone.
    if [ "$t" = netcache ]; then continue; fi
    if heavy $t; then mutant_one "$name" "$t" "$want"; else mutant_one "$name" "$t" "$want" & fi
  done < "$order"
  wait
  while read -r name t want; do
    [ "$t" = netcache ] || continue
    mutant_one "$name" "$t" "$want"
  done < "$order"
  while read -r name t want; do mutant_item "$name" "$t" "$want"; done < "$list"
  [ $n -gt 0 ] || rg_item "mutants-$1" FAILED "no mutant names $*"
}
mutant_one() { # <mutant> <test> <expected>: into $RG_W/m/<mutant>/<test>
  local name=$1 t=$2 M=$RG_W/m/$1 D
  D=$M/run-$t
  rg_fresh "$D"
  ( flock 9
    [ -d "$M/tree" ] || $MUT make "$name" "$KT" "$M/tree" > "$M/make.log" 2>&1 ) 9> "$M.lock"
  [ -d "$M/tree" ] && grep -q '^mutant ' "$M/make.log" || { echo "no tree" > "$D/state"; return; }
  build $t "$M/tree" "$D" || { echo "not built" > "$D/state"; return; }
  if [ "${4:-}" = prepare ]; then echo built > "$D/state"; return; fi
  local first_choice=
  if [ "$t" = mode48_choice ]; then first_choice=${3%/*}; fi
  rg_log "$D/run.log" run $t "$M/tree" "$D"
  echo ran > "$D/state"
}
audio_race() {
  local log=$1 first second
  case $2 in
    audio-space-unlocked) first=CActiveAE::Configure; second=CActiveAEStream::GetSpace ;;
    audio-counted-buffer-unlocked) first=CEngineStats::UpdateStream; second=CActiveAEStream::AddData ;;
    audio-latency-unlocked) first=CEngineStats::SetSinkLatency; second=CEngineStats::GetSyncInfo ;;
    audio-cache-total-unlocked) first=CEngineStats::SetSinkCacheTotal; second=CEngineStats::GetMaxDelay ;;
    *) return 1 ;;
  esac
  [ "$(rg_san "$log")" = 2 ] &&
    grep -q '^WARNING: ThreadSanitizer: data race' "$log" &&
    grep -q '^SUMMARY: ThreadSanitizer: data race' "$log" &&
    grep -qF "ActiveAE::$first(" "$log" && grep -qF "ActiveAE::$second(" "$log"
}
# Changing the transfer of the reference image must also break both
# comparisons with the separately converted image for sharing. GoogleTest
# prints each failure once with its duration and once in the summary.
capture_copy_cases() {
  local L=$1 test
  [ "$(rg_exit "$L")" = 1 ] && [ "$(rg_san "$L")" = 0 ] &&
    [ "$(grep -ac '^== exit ' "$L")" = 1 ] &&
    [ "$(grep -ac '^\[  FAILED  \]' "$L")" = 7 ] &&
    grep -aFxq '[  FAILED  ] 3 tests, listed below:' "$L" &&
    grep -aFxq ' 3 FAILED TESTS' "$L" || return 1
  for test in SdrCopyIsSrgbNotBT709 ShareMatchesTheFullSizeSdrCopy ShareReadsBottomUpTenBitPQ; do
    [ "$(grep -acFx "[ RUN      ] TestCaptureConvert.$test" "$L")" = 1 ] &&
      [ "$(grep -acF "[  FAILED  ] TestCaptureConvert.$test (" "$L")" = 1 ] &&
      [ "$(grep -acFx "[  FAILED  ] TestCaptureConvert.$test" "$L")" = 1 ] || return 1
  done
}
# Count failed assertions separately from FAILED. Require the totals, the
# suite verdict and the expected exit as well as the individual failures.
display_mutant() {
  local L=$1 test=$2 name=$3 want=$4 total footer checks own='' extra=0
  case $test in
    boot_option) total=48; footer=FAILED; extra=1 ;;
    hdr10tunnel) total=64; footer='HDR10TUNNEL-TEST FAILED' ;;
    *) echo 'FAILED unknown display test'; return ;;
  esac
  if [ "$(rg_exit "$L")" != 1 ] || [ "$(rg_san "$L")" != 0 ] ||
     [ "$(grep -ac '^== exit ' "$L")" != 1 ] ||
     [ "$(grep -acE '^[0-9]+ checks, [0-9]+ failed$' "$L")" != 1 ] ||
     [ "$(grep -ac '^FAIL' "$L")" != "$((want + extra))" ] ||
     [ "$(grep -ac 'FAILED$' "$L")" != 1 ] ||
     [ "$(tail -n 3 "$L" | head -n 2)" != "$(printf '%s checks, %s failed\n%s' "$total" "$want" "$footer")" ]; then
    echo "FAILED incomplete or unexpected result of $test"
    return
  fi
  checks=$(grep -a '^FAIL: ' "$L")
  case $name in
    hdrpacket-no-display-hdr) own='a display without HDR' ;;
    hdrpacket-any-sdr) own='in SDR for another reason' ;;
    hdrpacket-offered-again) own='turned off because it looked pale: not offered again' ;;
    hdrpacket-before-the-restart) own='a change that waits for the next start' ;;
    hdrpacket-check-not-sent) own='on, and the video did not go in HDR' ;;
    hdrpacket-a-moment) own='a video looked into for a moment' ;;
    hdrpacket-part-of-a-word) own='a word that only looks like the answer' ;;
    tunnel-all-rgb-deep-without-setting)
      if ! grep -Fq 'FAIL: off: the rule before and what it left out, in every combination (104 of 8028160 differ;' "$L" ||
         ! grep -Fxq 'FAIL: off: 2160p23.976 with RGB at 10 bits goes out as before (ordinary)' "$L" ||
         ! grep -Fxq 'FAIL: off: 2160p60 with RGB at 10 bits is not replaced (ordinary)' "$L"; then
        echo 'FAILED missing a deep RGB case'
        return
      fi ;;
  esac
  if [ -n "$own" ] && [ "$checks" != "FAIL: $own" ]; then
    echo 'FAILED unexpected HDR prompt check'
    return
  fi
  rg_fails "$L" "$want" '^FAIL: ' '^FAIL: .+'
}
# Two controls of the NFS reads also upset checks that wait for a server that comes and goes. Whether those fail turns on
# when the server is back, so each control names what it must fail (nfs/mutants.tsv: must) and what may fail with it (may);
# anything else, or a check of its own that passes, is a failure.
nfs_result() { # <log> <mutant>
  local L=$1 name=$2 n
  n=$(grep -ac '^FAIL: ' "$L")
  if [ "$(rg_exit "$L")" = 1 ] && [ "$(rg_san "$L")" = 0 ] && grep -aFxq "FAILED: $n of 112" "$L" &&
     grep -a '^FAIL: ' "$L" | sed -E 's/ \([0-9.]+( ms)?\)$//; s/^FAIL: //' |
       awk -F '\t' -v k="$name" 'NR == FNR { if ($1 == k) { if ($2 == "must") must[$3]; else may[$3] } next }
         $0 in must { delete must[$0]; next } !($0 in may) { bad = 1 } END { for (m in must) bad = 1; exit bad }' \
         "$H/nfs/mutants.tsv" -; then
    echo "PASSED it fails as it must: its own checks, $n failed in all, exit 1"
  else echo "FAILED other checks fail than the ones of this control: $n failed, exit $(rg_exit "$L")"; fi
}
mutant_item() { # <mutant> <test> <expected>
  local name=$1 t=$2 want=$3 M=$RG_W/m/$1 D v e own
  D=$M/run-$t
  case "$(cat $D/state 2> /dev/null)" in
    "no tree") v="FAILED the mutant no longer applies: $(grep -a -m1 -E 'NOT APPLIED|no mutant|exists' $M/make.log | cut -c1-200)" ;;
    "not built")
      if [ "$want" = static ] && grep -a -q 'error: static assertion failed' $D/build.log; then
        v="PASSED it fails as it must: a static assertion of the test fails ($(grep -a -m1 'static assertion failed' $D/build.log | sed 's/.*error: //' | cut -c1-100))"
      else v="FAILED the test does not build against the mutant: $(grep -a -m1 -E 'error|FAIL' $D/build.log | cut -c1-160)"; fi ;;
    ran) e=$(rg_exit $D/run.log)
      if [[ $t = cacheturns || $t = netcache ]]; then
        v=$(cache_result "$t" "$D/run.log" "$D" "$name" "$want")
      elif [ "$want" = exit ] && [[ $t = audio-* ]]; then
        if [ "$e" = 66 ] && audio_race "$D/run.log" "$name"; then
          v="PASSED ThreadSanitizer reports a data race, exit $e"
        elif [ "$t" = audio-close ] && [ "$e" = 1 ] &&
             grep -a -q '^SUMMARY: AddressSanitizer: heap-use-after-free .* in ActiveAE::' "$D/run.log"; then
          v="PASSED AddressSanitizer reports a use of freed memory, exit $e"
        else v="FAILED expected a ThreadSanitizer data race, exit $e"; fi
      elif [ "$want" = exit ]; then
        if [ -n "$e" ] && [ "$e" != 0 ]; then v="PASSED it fails as it must: exit $e; $(grep -a -m1 -E 'ERROR: [A-Za-z]+Sanitizer|WARNING: ThreadSanitizer|^FAIL' $D/run.log | cut -c1-120)"
        else v="FAILED nothing fails on the mutant: exit $e"; fi
      elif [ "$t" = start_skips ]; then
        # A failing run ends with FAILED (n). Check it separately from the n assertions.
        own='^FAIL: .+'
        case $name in
          skipstold-at-limit) own='^FAIL: no summary when each choice has its own line$' ;;
          skipstold-twice) own='^FAIL: uninit is idempotent$' ;;
          skipstold-per-choice) own='^FAIL: count pictures, exclude other timestamp discards and ignore ordinary choices$' ;;
        esac
        if [ "$e" = 1 ] && [ "$(grep -ac '^FAIL' "$D/run.log")" = "$((want + 1))" ] &&
           [ "$(tail -n 2 "$D/run.log" | head -n 1)" = "FAILED ($want)" ] &&
           [ "$(grep -ac '^== exit ' "$D/run.log")" = 1 ]; then
          v=$(rg_fails "$D/run.log" "$want" '^FAIL: ' "$own")
        else v="FAILED missing or incorrect late picture verdict"; fi
      elif [ "$name" = capture-copy-bt709 ] && [ "$t" = capture-convert ]; then
        if capture_copy_cases "$D/run.log"; then
          v=$(rg_fails "$D/run.log" "$want" "$(fail_re "$t")")
        else v="FAILED unexpected SDR copy or sharing result, exit $e"; fi
      elif [ "$name" = relink-src-under-the-transport ] && [ "$t" = relink_src ]; then
        if [ "$e" = 1 ] && grep -Fxq 'FAIL: an OFF request is counted before the driver confirms it' "$D/run.log" &&
           grep -Fxq 'FAIL: native output is not left as at the end of a video for the display' "$D/run.log"; then
          v=$(rg_fails "$D/run.log" "$want" '^FAIL' '^FAIL: .+')
        else v="FAILED expected both output checks"; fi
      elif [ "$t" = boot_option ] || [ "$t" = hdr10tunnel ]; then
        v=$(display_mutant "$D/run.log" "$t" "$name" "$want")
      elif [ "$t" = eac3packets ]; then
        v=$(packet_result "$D/run.log" "$name" "$want")
      elif [ "$t" = dtspackets ]; then
        v=$(dts_result "$D/run.log" "$name" "$want")
      elif [ "$t" = matpackets ]; then
        v=$(mat_result "$D/run.log" "$name" "$want")
      elif [ "$t" = flacseek ]; then
        v=$(flac_result "$D/run.log" "$name" "$want")
      elif [ "$t" = musicpackets ]; then
        v=$(music_result "$D/run.log" "$name" "$want")
      elif [ "$t" = alsawrites ]; then
        v=$(alsa_result "$D/run.log" "$name" "$want")
      elif [ "$t" = audio-mix ]; then
        if [ "$e" = 1 ] && [ "$(rg_san "$D/run.log")" = 0 ] &&
           mix_cases "$D/run.log" "$name"; then
          v=$(rg_fails "$D/run.log" "$want" "$(fail_re "$t")")
        else v="FAILED unexpected mixer result for $name, exit $e"; fi
      elif [[ $t = audio-room && $name = audio-room-*-peak-before-seek ]]; then
        if [ "$e" = 1 ] && [ "$(rg_san "$D/run.log")" = 0 ] &&
           room_cases "$D/run.log" 1; then
          v=$(rg_fails "$D/run.log" "$want" "$(fail_re "$t")")
        else v="FAILED unexpected post-seek level result for $name, exit $e"; fi
      elif [ "$t" = audio-recovery ]; then
        if [ "$e" = 1 ] && [ "$(rg_san "$D/run.log")" = 0 ] &&
           recovery_cases "$D/run.log" "$name" "$want"; then
          v=$(rg_fails "$D/run.log" "$want" "$(fail_re "$t")")
        else v="FAILED unexpected recovery result for $name, exit $e"; fi
      elif [[ $t = vaapi_pool || $t = vaapi_sync ]]; then
        v=$(vaapi_result "$D/run.log" "$want" "$name" "$t")
      elif [ "$t" = pgsobjects ]; then
        v=$(rg_exact_checks "$D/run.log" 11 "$want" "PGSOBJECTS FAILED ($want failed)" \
              "$H/video/pgsobjects.tsv" "$name")
      elif [ "$t" = dvform_test ] && [ "$name" = form-level-order-on ]; then
        if [ "$want" = 2 ] && [ "$(grep -ac '^FAIL: the defaults, ' "$D/run.log")" = 1 ] &&
           [ "$(grep -acx 'FAIL: zero offsets keep the block and leave the other choices alone' "$D/run.log")" = 1 ]; then
          v=$(rg_fails "$D/run.log" "$want" '^FAIL: ')
        else
          v="FAILED the default and zero-margin choices must both preserve level order"
        fi
      elif [[ $t = hdr_frame || $t = hdr_tunnel || $t = dv_signal || $t = first_draw ]]; then
        v=$(hdr_frame_result "$D/run.log" "$want" "$name" "$t")
      elif [ "$t" = scopes_src ]; then
        case "$name" in
          scopes-missing-status|scopes-extra-word|scopes-close-stale|scopes-late-plane|scopes-lost-context|scopes-lost-stop|scopes-src-word-not-shown)
            local expected
            expected=$(awk -F '\t' -v k="$name" '$1 == k {print $2}' "$H/scopes/scopes_src.tsv")
            if [ "$want" = 1 ] && [ "$e" = 1 ] && [ "$(rg_san "$D/run.log")" = 0 ] &&
               [[ "$expected" == "FAIL: "* ]] && [[ "$expected" != *$'\n'* ]] &&
               [ "$(grep -a '^FAIL' "$D/run.log")" = "$expected" ] &&
               [ "$(rg_last "$D/run.log")" = "SCOPES-SRC FAILED (1)" ]; then
              v="PASSED rejected the intended change: $expected"
            else v="FAILED unexpected result for $name, exit $e"; fi ;;
          *) v=$(rg_fails "$D/run.log" "$want" "$(fail_re "$t")") ;;
        esac
      elif [ "$t" = scopeactions ]; then
        v=$(rg_exact_checks "$D/run.log" 222 "$want" "SCOPEACTIONS FAILED ($want failed)" \
              "$H/scopes/scopeactions.tsv" "$name")
      elif [ "$t" = scopepercentiles ]; then
        v=$(rg_exact_checks "$D/run.log" 47 "$want" "SCOPEPERCENTILES FAILED ($want failed)" \
              "$H/scopes/scopepercentiles.tsv" "$name")
      elif [ "$t" = untagged ]; then
        v=$(rg_exact_checks "$D/run.log" 101 "$want" "UNTAGGED: 101 checks, $want failed" \
              "$H/video/untagged.tsv" "$name")
      elif [ "$t" = scopedrawer ]; then
        v=$(rg_exact_checks "$D/run.log" 118 "$want" "SCOPEDRAWER FAILED ($want failed)" \
              "$H/scopes/scopedrawer.tsv" "$name")
      elif [ "$t" = scopesdr ]; then
        v=$(rg_exact_checks "$D/run.log" 41 "$want" "SCOPESDR FAILED ($want failed)" \
              "$H/scopes/scopesdr.tsv" "$name")
      elif [ "$t" = chosen ]; then
        v=$(rg_exact_checks "$D/run.log" 48 "$want" "NOT ALL PASSED: $want of 48 failed" \
              "$H/profiles/chosen.tsv" "$name")
      elif [ "$t" = chosen_src ]; then
        v=$(rg_exact_checks "$D/run.log" 20 "$want" "CHOSEN-SRC FAILED ($want)" \
              "$H/profiles/chosen.tsv" "$name")
      elif [ "$t" = profileeditor ]; then
        v=$(rg_exact_checks "$D/run.log" 141 "$want" "NOT ALL PASSED: $want of 141 failed" \
              "$H/profiles/editor.tsv" "$name")
      elif [ "$t" = filmfiles ]; then
        v=$(rg_exact_checks "$D/run.log" 158 "$want" "FILM CHOICES FAILED ($want failed)" \
              "$H/profiles/filmfiles.tsv" "$name")
      elif [ "$t" = libraryselection ]; then
        v=$(rg_exact_checks "$D/run.log" 55 "$want" "LIBRARY SELECTION FAILED ($want failed)" \
              "$H/window/selection/expected.tsv" "$name")
      elif [ "$t" = picturelayers ]; then
        v=$(rg_exact_checks "$D/run.log" 69 "$want" "PICTURE LAYERS FAILED ($want failed)" \
              "$H/window/layers/expected.tsv" "$name")
      elif [ "$t" = steporder ]; then
        v=$(rg_exact_checks "$D/run.log" 15 "$want" "STEP ORDER FAILED (46495 records, $want failed)" \
              "$H/window/step_order_expected.tsv" "$name")
      elif [ "$t" = skinchoice ]; then
        v=$(rg_exact_checks "$D/run.log" 221 "$want" "SKIN CHOICE FAILED ($want failed)" \
              "$H/window/skin_choice.tsv" "$name")
      elif [[ $name = nfs-ahead-at-once || $name = nfs-one-connection-before ]]; then
        v=$(nfs_result "$D/run.log" "$name")
      elif [ "$t" = replacement ]; then
        v=$(rg_exact_checks "$D/run.log" 65 "$want" "REPLACEMENT FAILED ($want failed)" \
              "$H/addoncache/replacement.tsv" "$name")
      elif [ "$t" = install ]; then
        v=$(rg_exact_checks "$D/run.log" 65 "$want" "INSTALL FAILED ($want failed)" \
              "$H/addoncache/install.tsv" "$name")
      elif [[ $t = bitmap || $t = bitmapwhen || $t = bitmaplive ]]; then
        v=$(bitmap_result "$D/run.log" "$want" "$name" "$t")
      elif [ "$t" = readers ]; then
        v=$(rg_exact_checks "$D/run.log" 95 "$want" "READERS FAILED ($want failed)" \
              "$H/ux/readers.tsv" "$name")
      elif [ "$t" = panel ]; then
        v=$(rg_exact_checks "$D/run.log" 47 "$want" "PANEL FAILED ($want failed)" \
              "$H/ux/panel.tsv" "$name")
      elif [ "$t" = streamindex ]; then
        v=$(rg_exact_checks "$D/run.log" 27 "$want" "STREAMINDEX FAILED ($want failed)" \
              "$H/video/streamindex.tsv" "$name")
      elif [ "$t" = stopsteps ]; then
        case "$name" in
          stopsteps-no-wake) own='missing wake' ;;
          stopsteps-held) own='report held the step lock' ;;
          stopsteps-extra-snapshot) own='not one thread snapshot per slow step' ;;
          *) own='' ;;
        esac
        if [ "$e" = 1 ] && [ "$want" = 1 ] && [ -n "$own" ] &&
           [ "$(wc -l < "$D/run.log")" = 2 ] &&
           tail -n 1 "$D/run.log" | grep -Eq '^== exit 1 after [0-9]+ s$'; then
          v=$(rg_fails "$D/run.log" "$want" '^FAIL' "^FAIL: $own$")
        else v="FAILED expected exactly one shutdown rejection, exit $e"; fi
      elif [[ $t = crop_src || $t = crop_gl ]]; then
        v=$(crop_result "$D/run.log" "$t" "$want" "$name")
      elif [ "$t" = video-share ]; then
        v=$(rg_exact_checks "$D/run.log" 160 "$want" "CHECKS FAILED: $((160 - want)) of 160" \
              "$H/fix/video_share.tsv" "$name")
      elif [ "$t" = udf-lifetime ]; then
        case "$name" in
          udf-shutdown-before) own='idle volume was not closed with the application' ;;
          udf-live-input) own='live input not retired' ;;
          udf-stale-cache) own='expired volume reused' ;;
          *) own='unknown UDF mutation' ;;
        esac
        if [ "$e" = 1 ]; then
          v=$(rg_fails "$D/run.log" "$want" '^FAIL' "^FAIL: $own$")
        else v="FAILED expected UDF rejection, exit $e"; fi
      elif [ "$t" = mode48_choice ]; then
        if [ "$e" = 1 ] && [ "$(rg_san "$D/run.log")" = 0 ] &&
           [ "$(grep -c '^MODE48-REJECT ' "$D/run.log")" = 1 ] &&
           grep -Fxq "MODE48-REJECT ${want%/*}" "$D/run.log" && ! grep -q '^ERROR:' "$D/run.log"; then
          v=$(rg_fails "$D/run.log" "${want#*/}" "$(fail_re "$t")")
        else v="FAILED expected a clean rejection in ${want%/*}, exit $e"; fi
      elif [[ ( $t = audio-* && $t != audio-follow && $t != audio-kept ) || $t = vpaudio-src ||
              $t = keepalive-src || $t = discsounds-src || $t = jobmanager || $t = largetexture || $t = filecache ||
              $t = mode48 || $t = mode48_src ]]; then
        if [ "$e" = 1 ] && [ "$(rg_san "$D/run.log")" = 0 ]; then
          v=$(rg_fails "$D/run.log" "$want" "$(fail_re "$t")")
        else v="FAILED expected a failed $t check, exit $e"; fi
      else v=$(rg_fails "$D/run.log" "$want" "$(fail_re $t)"); fi ;;
    *) v="FAILED it did not run" ;;
  esac
  rg_item "$t.mut.$name" "$(rg_say "$v")" "$(rg_rest "$v")"
}
# done with the mutated trees of these mutants (their logs stay)
mutants_clean() { local m; for m in "$RG_W"/m/*/tree; do [ -d "$m" ] && rg_rm "$m"; done; return 0; }

# ------------------------------------------------------------------------------------------------- the stages
KT=$(kodi) || exit 1
echo "Kodi tree: $KT ($(rg_kodi_commit 2> /dev/null | cut -c1-12))"

stage_existing() {
  check settings_resize vrr settings_resize-tsan vrr_gui vrr_video vrr_pacer display_modes display_lut exact_rate video_size     picture_timing \
    content_type boot_option display_lut_loader display_lut_loader-tsan mmr_table_choice conversion_way lut_src hdr_colour hdr_type hdr_type_src buffer_wait live_bitrate \
    disp_loss_order
  must_fail settings_resize-DOLD_RULE 11
  must_fail settings_resize-DIS_PLAYING_RULE 3
  must_fail settings_resize-DNO_SIGNAL 11
  must_fail settings_resize-DNO_VIDEO_PLAYS 1
  must_fail vrr_video-old-rule 4
  # (the rule before: Kodi never set the content type; 9 checks and the verdict line)
  must_fail content_type-old-rule 10
  # (the rule before: nothing taken for PQ or HLG without primaries or a matrix; 4 of its 10 checks and the verdict line)
  must_fail hdr_colour-old-rule 5
  # (the rule before: the type that the stream says and nothing more; 5 of its 21 checks and the verdict line)
  must_fail hdr_type-old-rule 6
  # (the rule before: every wait in vain a warning; 10 of its 14 cause checks and the verdict line)
  must_fail buffer_wait-old-rule 11
  # (the rule before: the window never started again; 3 of its 7 checks and the verdict line)
  must_fail live_bitrate-old-rule 4
  mutants settings_resize vrr vrr_gui vrr_video display_modes display_lut exact_rate video_size picture_timing content_type \
    boot_option display_lut_loader mmr_table_choice conversion_way lut_src
  mutants_clean
}
stage_policy() {
  # (widths: those strings where Estuary shows them, measured with its fonts by Pillow)
  check p5always policy hdr10plus_src hdr10plus_scene videopasses_missed videopasses dvconvert reachable gap_policy gap_src dualhdr anyhz strings \
    widths hdr10tunnel
  must_fail reachable-old-rule 6
  must_fail reachable-eager 1
  mutants p5always policy hdr10plus_src hdr10plus_scene videopasses_missed videopasses dvconvert reachable gap_policy gap_src dualhdr anyhz \
    strings widths hdr10tunnel
  mutants_clean
}
stage_window() {
  LP=$(rg_lp_shared) && FF=$(rg_ff_bridge) || rg_fail "libplacebo or FFmpeg not built"
  check windowpreload dveos eos skinchoice libraryselection picturelayers steporder
  mutants windowpreload dveos eos skinchoice libraryselection picturelayers steporder
  mutants_clean
}
stage_modes() {
  check modelist reslist-address reslist-thread resinplace hotplug_src
  must_fail resinplace-old-rule 8
  local t
  for t in reslist-address reslist-thread; do
    grep -q 'the way before: exit [1-9][0-9]*; [1-9][0-9]* sanitizer reports' $RG_W/logs/$t.log &&
      rg_item $t.old "PASSED" "the way before is shown wrong: $(grep -m1 'the way before' $RG_W/logs/$t.log)" ||
      rg_item $t.old "FAILED" "the way before is not shown wrong: $(grep -m1 'the way before' $RG_W/logs/$t.log)"
  done
  mutants modelist reslist-address reslist-thread hotplug_src
  mutants_clean
}
# Some checks exercise the same condition on both the GUI and video passes.
# Their numbers distinguish those decisions even when they share a description.
hdr_frame_result() {
  local log=$1 want=$2 name=$3 task=$4 n label
  case $task in
    hdr_frame) n=184; label="HDR frame" ;;
    hdr_tunnel) n=75; label="HDR tunnel" ;;
    dv_signal) n=14; label="DV signal" ;;
    first_draw) n=183; label="First draw" ;;
    *) echo "FAILED unknown output test $task"; return ;;
  esac
  if [[ ( $name = reference && $want != 0 ) || ( $name != reference && ! $want =~ ^[1-9][0-9]*$ ) ]] ||
     ! LC_ALL=C awk -v n="$n" 'NR <= n && ($0 !~ /^(ok|FAIL): [1-9][0-9]* .+/ || $2 != NR) {exit 1}
                    END {if (NR != n + 2) exit 1}' "$log"; then
    echo "FAILED incomplete $label results for $name"
    return
  fi
  rg_exact_checks "$log" "$n" "$want" "$label: $n checks, $want failed" "$H/output/$task.tsv" "$name"
}

# Each position has its own descriptive label. An extra copy of one check
# must not stand in for a missing placement, even in an all-green log.
bitmap_result() {
  local log=$1 want=$2 name=$3 task=$4 verdict=FAILED n label
  case $task in
    bitmap) n=93 label=BITMAP ;;
    bitmapwhen) n=108 label=CONDITION ;;
    bitmaplive) n=26 label=BITMAPLIVE ;;
    *) echo "FAILED unknown bitmap test $task"; return ;;
  esac
  if [[ $name = reference && $want = 0 ]]; then
    verdict=PASSED
  elif [[ $name = reference || ! $want =~ ^[1-9][0-9]*$ ]]; then
    echo "FAILED invalid bitmap expectation"
    return
  fi
  if ! LC_ALL=C awk -v n="$n" 'NR <= n {
      if (!sub(/^(ok|FAIL): /, "") || !length || seen[$0]++) exit 1
    }
    END {if (NR != n + 2) exit 1}' "$log"; then
    echo "FAILED incomplete bitmap checks"
    return
  fi
  rg_exact_checks "$log" "$n" "$want" "$label $verdict ($want failed)" "$H/ux/$task.tsv" "$name"
}
# No silently dropped negative test, even if its expectations were also dropped.
hdr_frame_inventory() {
  [ "${REGRESS_REFERENCES:-}" != 1 ] || return 0 # (the list is of the deliberate errors)
  local task=$2 total
  case $task in
    hdr_frame) total=34 ;;
    hdr_tunnel) total=32 ;;
    dv_signal) total=5 ;;
    first_draw) total=36 ;;
    *) return 1 ;;
  esac
  LC_ALL=C awk -v task="$task" -v total="$total" '
    FILENAME == ARGV[1] { ++failures[$1]; next }
    $2 == task {
      if (NF != 3 || $3 !~ /^[1-9][0-9]*$/ || $3 != failures[$1]) exit 1
      delete failures[$1]
      ++n
    }
    END {if (n != total || length(failures)) exit 1}
  ' "$H/output/$task.tsv" "$1"
}
stage_output() {
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  check playback_controls sdr_panel sdr_window scaling_time video_clocks hdr_frame hdr_tunnel tunnel_link dv_signal first_draw \
    tunnel_window tunnel_window_test
  # (the sets of logs by the SHA256 of their names: see the head of this file)
  local f
  for f in windows windows-new; do
    $RG_PY -c 'import hashlib, sys
for line in open(sys.argv[1], encoding="utf-8"):
    f = line.rstrip("\n").split("\t")
    f[0] = hashlib.sha256(f[0].encode()).hexdigest()[:12]
    sys.stdout.write("\t".join(f) + "\n")' "$IN/$f.tsv" > "$IN/$f-hashed.tsv" || rg_fail "the windows $f"
  done
  check delivery opaquegui measurement_queue filmarea dvahead dualmode dualmode-table dvframetest drmwake dvrepeatkeep presentlag \
    finishrequest_test stall_ahead_test keep_pacing_test flip_recovery_test held_mode_test float_blame_test \
    dv_announce_test gui_hold_test dv_move_test hdrsettle_test relink_test relink_src othersoff_src outputcheck_notice_test offframe_test frl_mode_change_test frl_keep_test sdrsignal_test dvform_test handback_hdr_test hdrend_carry_test \
    linkbad_test linkend_test linkbad_src \
    sdrcontainer_gl limited_range limited_range_src convstep_test
  must_fail dvframetest-old-rule 4
  must_fail presentlag-old-rule 5
  # (the rule before: 13 of its 33 checks)
  must_fail limited_range-old-rule 13
  mutants delivery opaquegui measurement_queue filmarea dvahead dualmode dualmode-table dvframetest drmwake dvrepeatkeep presentlag \
    finishrequest_test stall_ahead_test keep_pacing_test flip_recovery_test held_mode_test float_blame_test \
    dv_announce_test gui_hold_test dv_move_test hdrsettle_test relink_test relink_src othersoff_src outputcheck_notice_test offframe_test frl_mode_change_test frl_keep_test sdrsignal_test dvform_test handback_hdr_test hdrend_carry_test \
    linkbad_test linkend_test linkbad_src \
    sdrcontainer_gl limited_range limited_range_src convstep_test sdr_window hdr_frame hdr_tunnel tunnel_link dv_signal first_draw \
    tunnel_window tunnel_window_test playback_controls sdr_panel
  hdr_frame_inventory "$RG_W/mutants-delivery.txt" hdr_frame || rg_fail "HDR frame test list"
  hdr_frame_inventory "$RG_W/mutants-delivery.txt" hdr_tunnel || rg_fail "HDR tunnel test list"
  hdr_frame_inventory "$RG_W/mutants-delivery.txt" dv_signal || rg_fail "DV signal test list"
  hdr_frame_inventory "$RG_W/mutants-delivery.txt" first_draw || rg_fail "First draw test list"
  mutants_clean
}
stage_linkdepth() {
  check linkdepth linkbpc outputsaid src_check rgbrange deep_read
  mutants linkdepth linkbpc outputsaid src_check rgbrange deep_read
  mutants_clean
}
# the FFmpeg of bluray_analysis_test.cpp: the MPEG-TS demuxer and the decoders and parsers of the streams of its clips
RG_FF_BLURAY="--disable-everything --enable-decoder=h264,hevc,pgssub,pcm_bluray --enable-parser=h264,hevc
  --enable-demuxer=mpegts --enable-protocol=file"
ff_bluray() { # echoes the prefix
  # shellcheck disable=SC2086
  rg_locked ff-bluray rg_ffmpeg "$RG_SHARED/ff-bluray" $RG_FF_BLURAY > "$RG_SHARED/ff-bluray.log" 2>&1 \
    || { cat "$RG_SHARED/ff-bluray.log" >&2; return 1; }
  echo "$RG_SHARED/ff-bluray/prefix"
}
# Both surface checks print one distinct line per observation, followed by the summary and exit.
vaapi_result() {
  local log=$1 want=$2 name=$3 task=$4 label total
  case $task in
    vaapi_pool) label="VA pool" total=38 ;;
    vaapi_sync) label="VA sync" total=46 ;;
    *) echo "FAILED unknown surface test $task"; return ;;
  esac
  if [[ ( $name = reference && $want != 0 ) || ( $name != reference && ! $want =~ ^[1-9][0-9]*$ ) ]] ||
     ! LC_ALL=C awk -v total="$total" 'NR <= total && ($0 !~ /^(ok|FAIL): [1-9][0-9]* .+/ || $2 != NR) {exit 1}
                     END {if (NR != total + 2) exit 1}' "$log"; then
    echo "FAILED incomplete $label results for $name"
    return
  fi
  rg_exact_checks "$log" "$total" "$want" "$label: $total checks, $want failed" "$H/fix/$task.tsv" "$name"
}

vaapi_inventory() {
  local list=$1 task=$2 total=$3
  LC_ALL=C awk -v task="$task" -v total="$total" '
    FILENAME == ARGV[1] { ++failures[$1]; next }
    $2 == task {
      if (NF != 3 || $3 !~ /^[1-9][0-9]*$/ || $3 != failures[$1]) exit 1
      delete failures[$1]
      ++n
    }
    END {if (n != total || length(failures)) exit 1}
  ' "$H/fix/$task.tsv" "$list"
}

stage_fix() {
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  LP=$(rg_lp_shared) && FF=$(rg_ff_bridge) || rg_fail "libplacebo or FFmpeg not built"
  FFB=$(ff_bluray) || rg_fail "the FFmpeg of bluray_analysis not built"
  DRM=$(drminc) || rg_fail "no libdrm headers"
  rg_fresh $RG_W/bdclips
  $RG_PY $H/fix/bluray_analysis_gen.py $RG_W/bdclips > $RG_W/logs/bdclips.log 2>&1 || rg_fail "the clips of bluray_analysis"
  # ("bounded" waits a minute: it runs beside the others)
  check drmconnector-bounded &
  check render_refused drmconnector-connected drmconnector-never drmconnector-kept drmconnector-failed retiredkept \
    pieces aesink-same aesink-race eofpresentation decoderdrain hlgreason cecline power_src drmimmutable vaapireuse vaapi_pool vaapi_sync \
    dialnorm bluray_analysis bluray_analysis_src
  wait
  mutants render_refused drmconnector-never drmconnector-kept drmconnector-failed drmconnector-bounded retiredkept \
    pieces aesink-same aesink-race eofpresentation decoderdrain hlgreason cecline power_src drmimmutable vaapireuse vaapi_pool vaapi_sync \
    dialnorm bluray_analysis bluray_analysis_src
  vaapi_inventory "$RG_W/mutants-render_refused.txt" vaapi_pool 10 || rg_fail "VA pool test list"
  vaapi_inventory "$RG_W/mutants-render_refused.txt" vaapi_sync 20 || rg_fail "VA sync test list"
  mutants_clean
}
stage_own() {
  local bb L
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  check seek swig speakers timelinelists playerchanges speakerplan gpusensors
  mutants seek swig speakers timelinelists playerchanges speakerplan gpusensors
  mutants_clean
  # pwr() of watch-dv.sh (hades-diag, the LibreELEC tree of REGRESS_LE_REF) with the image's busybox; its six
  # mutations are made by the test itself, on the function it takes out of the script
  bb=$(ls "$REGRESS_LE_BUILD"/install_pkg/busybox-*/usr/bin/busybox 2> /dev/null | head -n 1)
  rg_le_tree $RG_W/le packages/sysutils/hades-diag/scripts/watch-dv.sh
  L=$RG_W/logs/pwr.log
  if [ -z "$bb" ]; then rg_item pwr FAILED "no busybox in $REGRESS_LE_BUILD/install_pkg"
  else
    rg_log "$L" bash $H/own/pwr_test.sh "$bb" $RG_W/le/packages/sysutils/hades-diag/scripts/watch-dv.sh
    rg_item pwr "$(rg_say "$(rg_pass "$L" '^PWR TEST PASSED$' '^FAIL|^PWR TEST FAILED')")" "$(rg_rest "$(rg_pass "$L" '^PWR TEST PASSED$' '^FAIL|^PWR TEST FAILED')")"
    local p
    for p in P1 P2 P3 P4 P5 P6; do
      grep -a -q "^mutation $p caught$" $L && rg_item pwr.mut.$p PASSED "caught" ||
        rg_item pwr.mut.$p FAILED "$(grep -a -m1 "MUTATION $p" $L || echo 'no line of it')"
    done
  fi
  # (3.0) restarting once into another system: Kodi's side of it with the real hades-bootnext and the busybox of the
  # image, on a firmware made in a folder, and (3.0) when Kodi asks which system to use at its start; its 27 mutations
  # are made by the test itself
  local S=projects/Generic/filesystem/usr/lib/libreelec/hades-bootnext v
  gtest > /dev/null || rg_fail "googletest of the build folder"
  rg_le_tree $RG_W/le $S
  L=$RG_W/logs/othersystem.log
  if [ -z "$bb" ] || [ ! -f "$RG_W/le/$S" ]; then
    rg_item othersystem FAILED "no busybox of the image, or no hades-bootnext at $REGRESS_LE_REF"
  else
    rg_log "$L" $RG_PY $H/own/othersystem_test.py "$KT" "$RG_W/le/$S" "$H/../boot/bootnext_test.py" "$bb" "$RG_SHARED/gtest" "$RG_W/othersystem"
    v=$(rg_pass "$L" '^ALL PASSED$' '^FAIL')
    rg_item othersystem "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
    for p in $(seq 1 27); do
      grep -a -q "^ok: mutation K$p caught$" $L && rg_item othersystem.mut.K$p PASSED "caught" ||
        rg_item othersystem.mut.K$p FAILED "$(grep -a -m1 "FAIL: mutation K$p " $L || echo 'no line of it')"
    done
  fi
}
# Each of these programs writes one exact summary. Require it and the exit record,
# including their final newlines. A truncated run or extra diagnostics cannot pass.
check_summary() {
  local name=$1 script=$2 summary=$3 expected=$4 footer
  local log=$RG_W/logs/$name.log
  if rg_log "$log" $RG_PY "$H/$script.py" "$KT" &&
    footer=$(tail -n 1 "$log" | LC_ALL=C grep -aEx '== exit 0 after [0-9]+ s') &&
    printf '%s\n%s\n' "$expected" "$footer" | cmp -s - "$log"; then
    rg_item "$name" PASSED "$summary"
  else
    rg_item "$name" FAILED "see $log"
    return 1
  fi
}

stage_ux() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  check fadelabel textbox audio-follow audio-kept picture_defaults picture_output sound_changes light_seen panel_facts_src start_skips clock_align choice_time gpu_clock_two sync_landing measured_latency subtitle_bars subtitle_bars_gl panel readers bitmap bitmapwhen bitmaplive info_refresh info_refresh_src keymap_check \
    verdict lost_frames_src sdrwide_src dvpage_src dv_black_hold held_sound held_scroller held_sound_src signal_src sdr_gamut sdr_gamut_src \
    subtitle_bars_mode subtitle_bars_src film_shape film_shape_src settings_default_src
  mutants fadelabel textbox audio-follow audio-kept picture_defaults picture_output sound_changes light_seen panel_facts_src start_skips clock_align choice_time gpu_clock_two sync_landing measured_latency subtitle_bars subtitle_bars_gl panel readers bitmap bitmapwhen bitmaplive info_refresh info_refresh_src keymap_check \
    verdict lost_frames_src dv_black_hold held_sound held_scroller held_sound_src signal_src sdr_gamut sdr_gamut_src \
    subtitle_bars_mode subtitle_bars_src film_shape film_shape_src settings_default_src
  mutants_clean
  check_summary home-pins ux/home_pins '85707 profile and category order checks' \
    'Home pin failures: 0/85707' || return 1
  check_summary home-sources ux/home_sources '594 folder, profile, search, page, menu, category order, resize, focus and return checks' \
    'Home source failures: editor 0/16 profiles 0/19 availability 0/23 search 0/39 focus 0/37 return 0/53 notes 0/41 words 0/40 folders 0/19 rows 0/27 page 0/113 recent 0/33 menu 0/34 own 0/59 order 0/41' || return 1
  check_summary window-shape ux/window_shape 'a window that is open when the screen gets another shape: opened again in it, at the same place' \
    'Window shape: right, 8 changes caught' || return 1
  check_summary home-rows ux/home_rows '385 checks of the rows of add-ons, of folders and of the library in the sections of Home, and of the page where they are chosen' \
    'Home row failures: kinds 0/24 copies 0/21 asking 0/20 answers 0/28 away 0/24 focus 0/16 chooser 0/51 places 0/20 first 0/61 chosen 0/22 shape 0/18 own 0/17 sections 0/63' || return 1
  check_summary home-order ux/home_order 'the rows of Movies, TV Shows and Videos in the order of the user, with the Home.xml of the skin' \
    $'Marks of the skin that are wrong: 0\nMistakes in the skin seen: 6/6\nHome order failures: 0/167\nChanges caught: 8/8' || return 1
  check_summary home-folder ux/home_folder 'a folder of a disk or of the library as a row: what it lists, and what each entry is' \
    $'Folder of Home failures: 0/15\nChanges caught: 17/17' || return 1
  check_summary home-first ux/home_first 'what goes on, which goes first and what comes after an episode' \
    'Home first page failures: next 0/51 rows 0/73 names 0/14 matches 0/10 pictures 0/17' || return 1
  check_summary home-continue ux/home_continue 'what goes on in the add-ons: kept, found again and forgotten' \
    $'Continue watching failures: 0/76\nChanges caught: 40/40' || return 1
  check_summary episode-ending ux/episode_ending 'the end of an episode: where the credits are, and when the next one is offered' \
    $'Episode ending failures: 0/149\nChanges caught: 41/41' || return 1
  check_summary chapter-name video/chapter_name 'what a chapter is called on the TV and on a phone: a name, and not its number or its time' \
    $'Chapter name failures: 0/134\nChanges caught: 31/31' || return 1
  check_summary sleep-timer ux/sleep_timer 'the PC turns off by itself: when, after which warning, and nothing opens after the last one' \
    $'Sleep timer failures: 0/79\nChanges caught: 35/35' || return 1
  check_summary skin-pages ux/skin_pages 'back to how it comes, in each page of the settings of the skin: what is named and what goes' \
    $'Pages of the skin failures: 0/112\nOptions in the pages: 85\nChanges caught: 12/12' || return 1
  check_summary back-stops ux/back_stops 'Back over a video: what closes first, and when the video goes on, waits or stops' \
    $'Back stops failures: 0/1931\nChanges caught: 22/22' || return 1
  check_summary screen-off ux/screen_off 'the screen turned off with the sound on: what lights it, what does not, and all of it black' \
    $'Screen off failures: 0/123\nScreen off failures: 0/17 (its window)\nChanges caught: 35/35' || return 1
  check_summary home-find ux/home_find 'the search in the library: what is found, in which order and without waiting' \
    $'Search failures: 0/47\nChanges caught: 30/30' || return 1
  check_summary find-tv ux/find_tv 'the channels in the search: by their name, their number and what is on, and none that is locked by its programme' \
    $'Channels in the search failures: 0/40\nChanges caught: 17/17' || return 1
  check_summary find-sql ux/find_sql 'what the search asks the databases for: what is on in 2,000 channels at once, and the genres; and the date of what is begun' \
    $'Questions to the databases failures: 0/13\nChanges caught: 14/14' || return 1
  check_summary unwatched ux/unwatched 'what a phone is told and shown of a video that nobody has watched, as the TV' \
    $'Unwatched failures: 0/770\nChanges caught: 20/20' || return 1
  check_summary home-more ux/home_more 'what the page of a title leads to: its collection, its people and others alike' \
    $'Page of a title failures: 0/42\nChanges caught: 33/33' || return 1
  check_summary home-title ux/home_title 'the title that a menu is of, whatever it is' \
    $'Title of a menu failures: 0/19\nChanges caught: 19/19' || return 1
  check_summary skin-reads ux/skin_reads 'an add-on that asks for a variable of the skin while the skin is loaded again' \
    $'Reads of the skin while it is loaded: 0; wrong labels: 0; a label that waits: 0; asked for all the time\nChanges caught: 3/3' || return 1
  check_summary player-says ux/player_says 'the logotype of what plays and of a channel, which can be seen on what is dark, and its list, which is not one from before' \
    $'Player says failures: 0/89\nChanges caught: 27/27' || return 1
  check_summary other-settings ux/other_settings 'the settings of the skin and of LibreELEC in the search' \
    $'Settings in the search failures: 0/18\nChanges caught: 21/21' || return 1
  check_summary lyrics ux/lyrics 'the lyrics that a song carries: read, in time and in lines of the screen' \
    $'Lyrics failures: 0/40\nChanges caught: 39/39' || return 1
  check_summary music-ground ux/music_ground 'the pictures of the artist behind the music: which there are, and when each is seen' \
    $'Pictures of the music failures: 0/26\nChanges caught: 26/26' || return 1
  check_summary music-queue ux/music_queue 'the queue of the music beside its cover: its parts, what is left and what can be done' \
    $'Queue of the music failures: 0/32\nChanges caught: 33/33' || return 1
  check_summary queue-menus ux/queue_menus 'the menus of that queue: each thing that they say does what it says' \
    $'Menus of the queue failures: 0/33\nChanges caught: 24/24' || return 1
  check_summary letters ux/letters 'the letters that a list has, in ten alphabets, to go through them with its bar' \
    $'Letters of the lists failures: 0/42\nChanges caught: 39/39' || return 1
  check_summary eclipse ux/eclipse 'the screensaver of Hades: almost no light, and no point of the screen that stays lit' \
    $'Eclipse failures: 0/26\nChanges caught: 18/18' || return 1
  check_summary home-page ux/home_page 'the page of a series, of a person and of a collection' \
    $'Page failures: 0/123\nChanges caught: 75/75' || return 1
  check_summary film-page ux/film_page 'what the film that plays can go out as, and why not as something else' \
    $'Film page failures: 0/23\nChanges caught: 17/17' || return 1
  check_summary title-logo ux/title_logo 'the logotype of a title: its edges, and a dark one made readable' \
    $'Title logotype failures: 0/32\nChanges caught: 23/23' || return 1
  check_summary label-fit ux/label_fit 'a label that does not fit: smaller, then in two lines, and only then moving' \
    $'Label failures: 0/111\nChanges caught: 83/83' || return 1
  check_summary text-again ux/text_again 'a text is laid out again once its letters are others, and never for nothing' \
    $'Text again failures: 0/14\nChanges caught: 9/9' || return 1
  check_summary gui-rest ux/gui_rest 'what does not change is not drawn, and what does is drawn once with nothing missing in any buffer' \
    $'Rest failures: 0/39382\nChanges caught: 33/33' || return 1
  check_summary wide-window ux/wide_window 'the windows of the skin in the shape of a 2.35:1 or 2.40:1 screen' \
    $'Wide failures: 0/67\nChanges caught: 63/63' || return 1
  check_summary text-lengths ux/text_lengths 'the texts of the skin in every language of the build, in the place of each one' \
    'Texts that do not fit: 0' || return 1
  check_summary home-video-row ux/home_video_row '140 selection, navigation, library, lifetime, answer and cancellation checks' \
    'Video row failures: sources 0/8, rows 0/15, answers 0/29, cancellation 0/8, regular 0/10, library 0/27, clicks 0/18, first 0/21, own 0/4' || return 1
  check_summary folder-filter ux/folder_filter '171 plug-in URL, filter, search and return checks' \
    'Checks 171, failures 0' || return 1
  check_summary game-ports ux/game_ports 'the ports window with a game, without one, and as it stopped' \
    'Port window failures: 0/6' || return 1
  check_summary playback-bar ux/bar_stays 'the playback bar opened with the mouse, alone and under every kind of dialog' \
    'Playback bar failures: 0/27' || return 1
  check_summary bar-place ux/bar_place 'the bar of the player pixel by pixel, and its slider where a seek will go' \
    $'Bar place failures: 0/27\nChanges caught: 6/6' || return 1
  check_summary partial-row ux/partial_row 'a row of which only a part fits in a list of settings' \
    $'Partial row failures: 0/28\nChanges caught: 10/10' || return 1
  check_summary plain-zero ux/plain_zero 'the value beside a slider: no sign where it is nothing' \
    $'Values with the wrong sign: 0/11\nChanges caught: 4/4' || return 1
  check_summary pointer-focus ux/pointer_focus 'the arrows of a remote after its pointer went over a button that they cannot reach' \
    $'Pointer focus failures: 0/20\nChanges caught: 7/7' || return 1
  check_summary skin-lists ux/skin_lists 'no list of buttons whose first one goes up to the last' \
    'Lists inside a list of the same way: 0' || return 1
  check_summary info-names ux/info_names 'every info that the skins ask for is one that Kodi has a name for' \
    $'Infos that Kodi does not know: 0\nChanges noticed: 12/12' || return 1
  check_summary codec-names ux/codec_names 'every codec that Kodi can have, with one name in every place of the screen' \
    $'Codecs called in another way: 0\nChanges caught: 17/17' || return 1
  check_summary content-rating ux/content_rating 'the age rating of a film without "Rated" nor the country' \
    $'Ratings said wrong: 0, asked as it is\nChanges caught: 8/8' || return 1
  check_summary version-facts ux/version_facts 'what tells the versions of a film apart in their list' \
    $'Facts of a version said wrong: 0\nChanges caught: 10/10' || return 1
  check_summary file-origin ux/file_origin 'where a file comes from: the structure of a disc, then the technical part of its name' \
    $'Origins said wrong: 0/79\nChanges caught: 20/20' || return 1
  check_summary played-hdr ux/played_hdr 'the HDR that is shown of what plays is what its pictures say' \
    $'Wrong: 0\nChanges caught: 6/6' || return 1
  check_summary menu-reach ux/menu_reach 'the arrows of a remote, walked through every window of the skin' \
    $'Buttons that the arrows do not reach or leave: 0\nChanges noticed: 8/8' || return 1
  check_summary list-keys ux/list_keys 'the volume and a screenshot over a list of the windows of Hades and the power menu' \
    $'Keys of a list failures: 0/36\nChanges caught: 7/7' || return 1
  check_summary home-sources-mutants ux/home_sources_mutants '390 changes of the code that those checks must catch' \
    'Home source mutants caught: 390/390' || return 1
  # the Bluetooth logic of the LibreELEC settings add-on: bluetooth.py of its recipe (archive checked against
  # PKG_SHA256, every patch with -F0), and the same with the part of LibreELEC-settings-9019 that changes it reversed
  local P=packages/mediacenter/LibreELEC-settings ver sha tb S=$RG_W/settings L p
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz")
  rg_fresh $S/src $S/before
  rg_le_tree $S/le $P/patches
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$sha" ]; then
    rg_item bt-addon FAILED "no LibreELEC-settings-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"
    rg_item bt-addon.without-9019 FAILED "no LibreELEC-settings source"; return 0
  fi
  tar -xzf "$tb" --strip-components=1 -C $S/src
  for p in $(ls $S/le/$P/patches/*.patch | sort); do
    patch -d $S/src -p1 -F0 -s --no-backup-if-mismatch < "$p" || { rg_item bt-addon FAILED "patch $(basename $p) does not apply"; return 0; }
  done
  L=$RG_W/logs/bt-addon.log
  rg_log "$L" $RG_PY $H/ux/addon_logic_test.py $S/src/resources/lib/modules/bluetooth.py
  rg_item bt-addon "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  mkdir -p $S/before/resources/lib/modules && cp $S/src/resources/lib/modules/bluetooth.py $S/before/resources/lib/modules/
  # the patches of the add-on numbered after $1, the last first
  settings_after() {
    local p n
    for p in $(ls $S/le/$P/patches/LibreELEC-settings-[0-9]*-*.patch | sort -r); do
      n=$(basename "$p" | sed -E 's/^LibreELEC-settings-([0-9]+)-.*/\1/')
      [ "$n" -gt "$1" ] && echo "$p"
    done
  }
  # (what the later ones change in it goes first: 9999-20 says the title of that warning in the language of the interface)
  $RG_PY - $S/before/9019-bluetooth.patch $(settings_after 9019) $S/le/$P/patches/LibreELEC-settings-9019-*.patch <<'PY'
import sys
parts = []
for name in sys.argv[2:]:
    text = open(name, encoding='utf-8').read()
    at = text.find('diff --git a/resources/lib/modules/bluetooth.py b/resources/lib/modules/bluetooth.py')
    if at >= 0:
        end = text.find('\ndiff --git ', at + 1)
        parts.append(text[at:] if end < 0 else text[at:end + 1])
open(sys.argv[1], 'w', encoding='utf-8').write(''.join(parts))
PY
  L=$RG_W/logs/bt-addon.without-9019.log
  if patch -R -p1 -F0 -s -d $S/before < $S/before/9019-bluetooth.patch; then
    rg_log "$L" $RG_PY $H/ux/addon_logic_test.py $S/before/resources/lib/modules/bluetooth.py
    [ "$(rg_exit $L)" != 0 ] && rg_item bt-addon.without-9019 PASSED "it fails without 9019: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item bt-addon.without-9019 FAILED "it passes without 9019"
  else rg_item bt-addon.without-9019 FAILED "the part of 9019 that changes bluetooth.py does not reverse"; fi
  # Check picture and sound may share the detail publisher with a dialog or a periodic reader.
  local reader_cases="$RG_W/reader-cases" reader_case reader_lib reader_result reader_want
  if rg_fresh "$reader_cases" &&
     $RG_PY "$H/ux/check_readers_variants.py" "$S/src/resources/lib" "$reader_cases"; then
    for reader_case in reference echo stale shared mixed empty stop; do
      case "$reader_case" in
        reference) reader_want=0 ;;
        echo) reader_want=4 ;;
        stale) reader_want=6 ;;
        shared) reader_want=2 ;;
        mixed) reader_want=7 ;;
        empty) reader_want=5 ;;
        stop) reader_want=1 ;;
      esac
      reader_lib="$reader_cases/$reader_case"
      [ "$reader_case" != reference ] || reader_lib="$S/src/resources/lib"
      L="$RG_W/logs/check-readers.$reader_case.log"
      rg_log "$L" $RG_PY "$H/ux/check_readers_test.py" "$reader_lib"
      if [ "$reader_want" = 0 ]; then
        reader_result=$(rg_exact_checks "$L" 29 0 "CHECK-READERS PASSED (0 failed)")
      else
        reader_result=$(rg_exact_checks "$L" 29 "$reader_want" "CHECK-READERS FAILED ($reader_want failed)" \
                        "$H/ux/check_readers.tsv" "$reader_case")
      fi
      rg_item "check-readers.$reader_case" "$(rg_say "$reader_result")" "$(rg_rest "$reader_result")"
    done
  else
    rg_item check-readers FAILED "cannot prepare the settings client variants"
  fi
  rg_rm "$reader_cases"
  # Hades: the A/B comparison of native Dolby Vision of Check picture and sound (hades_check.py and hades_check_ui.py of
  # LibreELEC-settings-9073, with stand-ins for Kodi), and the same with 9073 reversed, which must fail
  L=$RG_W/logs/check-ab.log
  rg_log "$L" $RG_PY $H/ux/check_ab_test.py $S/src/resources/lib
  rg_item check-ab "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9073 && cp -a $S/src/. $S/without-9073/
  L=$RG_W/logs/check-ab.without-9073.log
  # (every patch of the add-on numbered after 9073 reversed first, the last first: they change the same files)
  local later
  for later in $(settings_after 9073); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9073 < "$later" || rg_item check-ab.without-9073 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9073 < "$(ls $S/le/$P/patches/LibreELEC-settings-9073-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_ab_test.py $S/without-9073/resources/lib
    [ "$(rg_exit $L)" != 0 ] && rg_item check-ab.without-9073 PASSED "it fails without 9073: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-ab.without-9073 FAILED "it passes without 9073"
  else rg_item check-ab.without-9073 FAILED "9073 does not reverse"; fi
  rg_rm $S/without-9073
  # Hades: the frame packing card of Check picture and sound (hades_check.py and hades_check_ui.py of
  # LibreELEC-settings-9074, with stand-ins for Kodi), and the same with 9074 reversed, which must fail
  L=$RG_W/logs/check-fp.log
  rg_log "$L" $RG_PY $H/ux/check_fp_test.py $S/src/resources/lib
  rg_item check-fp "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9074 && cp -a $S/src/. $S/without-9074/
  L=$RG_W/logs/check-fp.without-9074.log
  # (every patch of the add-on numbered after 9074 reversed first, the last first: they change the same files)
  for later in $(settings_after 9074); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9074 < "$later" || rg_item check-fp.without-9074 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9074 < "$(ls $S/le/$P/patches/LibreELEC-settings-9074-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_fp_test.py $S/without-9074/resources/lib
    [ "$(rg_exit $L)" != 0 ] && rg_item check-fp.without-9074 PASSED "it fails without 9074: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-fp.without-9074 FAILED "it passes without 9074"
  else rg_item check-fp.without-9074 FAILED "9074 does not reverse"; fi
  rg_rm $S/without-9074
  # Hades: (1.2.3) the driver asked first without a picture, by the card "3D: frame packing" (LibreELEC-settings-9098),
  # and the same with 9098 reversed, which must fail
  rg_fresh $S/without-9098 && cp -a $S/src/. $S/without-9098/
  L=$RG_W/logs/check-fp.without-9098.log
  for later in $(settings_after 9098); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9098 < "$later" || rg_item check-fp.without-9098 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9098 < "$(ls $S/le/$P/patches/LibreELEC-settings-9098-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_fp_test.py $S/without-9098/resources/lib
    [ "$(rg_exit $L)" != 0 ] && rg_item check-fp.without-9098 PASSED "it fails without 9098: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-fp.without-9098 FAILED "it passes without 9098"
  else rg_item check-fp.without-9098 FAILED "9098 does not reverse"; fi
  rg_rm $S/without-9098
  # Hades: (1.2.3) the card says what a copied picture costs (LibreELEC-settings-9113), and the same with 9113
  # reversed, which must fail
  rg_fresh $S/without-9113 && cp -a $S/src/. $S/without-9113/
  L=$RG_W/logs/check-fp.without-9113.log
  for later in $(settings_after 9113); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9113 < "$later" || rg_item check-fp.without-9113 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9113 < "$(ls $S/le/$P/patches/LibreELEC-settings-9113-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_fp_test.py $S/without-9113/resources/lib
    [ "$(rg_exit $L)" != 0 ] && rg_item check-fp.without-9113 PASSED "it fails without 9113: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-fp.without-9113 FAILED "it passes without 9113"
  else rg_item check-fp.without-9113 FAILED "9113 does not reverse"; fi
  rg_rm $S/without-9113
  # Hades: (1.3) test pictures held 45 seconds for a projector or a video processor (LibreELEC-settings-9115: hades_check.py
  # and hades_check_ui.py with stand-ins for Kodi on a clock of their own), and the same with 9115 reversed, which must fail
  L=$RG_W/logs/check-hold.log
  rg_log "$L" $RG_PY $H/ux/check_hold_test.py $S/src/resources/lib
  rg_item check-hold "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9115 && cp -a $S/src/. $S/without-9115/
  L=$RG_W/logs/check-hold.without-9115.log
  for later in $(settings_after 9115); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9115 < "$later" || rg_item check-hold.without-9115 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9115 < "$(ls $S/le/$P/patches/LibreELEC-settings-9115-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_hold_test.py $S/without-9115/resources/lib
    [ "$(rg_exit $L)" != 0 ] && rg_item check-hold.without-9115 PASSED "it fails without 9115: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-hold.without-9115 FAILED "it passes without 9115"
  else rg_item check-hold.without-9115 FAILED "9115 does not reverse"; fi
  rg_rm $S/without-9115
  # Hades: (1.3) a result or a report without a USB drive: where it is kept and how to take it over the network
  # (LibreELEC-settings-9116, with stand-ins for Kodi), and the same with 9116 reversed, which must fail
  L=$RG_W/logs/check-nousb.log
  rg_log "$L" $RG_PY $H/ux/check_nousb_test.py $S/src/resources/lib
  rg_item check-nousb "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9116 && cp -a $S/src/. $S/without-9116/
  L=$RG_W/logs/check-nousb.without-9116.log
  for later in $(settings_after 9116); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9116 < "$later" || rg_item check-nousb.without-9116 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9116 < "$(ls $S/le/$P/patches/LibreELEC-settings-9116-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_nousb_test.py $S/without-9116/resources/lib
    [ "$(rg_exit $L)" != 0 ] && rg_item check-nousb.without-9116 PASSED "it fails without 9116: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-nousb.without-9116 FAILED "it passes without 9116"
  else rg_item check-nousb.without-9116 FAILED "9116 does not reverse"; fi
  rg_rm $S/without-9116
  # Hades: the cards of a picture, of the speakers and of passthrough of Check picture and sound (hades_check_ui.py,
  # with stand-ins for Kodi), and mutations of it, each of which must fail a check
  local m prog
  L=$RG_W/logs/check-cards.log
  rg_log "$L" $RG_PY $H/ux/check_cards_test.py $S/src/resources/lib
  rg_item check-cards "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  while IFS='|' read -r m prog; do
    rg_fresh $S/cards-mut && cp -a $S/src/. $S/cards-mut/
    sed -i -e "$prog" $S/cards-mut/resources/lib/hades_check_ui.py
    if cmp -s $S/cards-mut/resources/lib/hades_check_ui.py $S/src/resources/lib/hades_check_ui.py; then
      rg_item check-cards.$m FAILED "its text is no longer there"; continue
    fi
    L=$RG_W/logs/check-cards.$m.log
    rg_log "$L" $RG_PY $H/ux/check_cards_test.py $S/cards-mut/resources/lib
    rg_item check-cards.$m "$(rg_say "$(rg_fails "$L" -)")" "$(rg_rest "$(rg_fails "$L" -)")"
  done <<'MUT'
journal|s/^        hc.write_journal(self.journal, before)$/        pass/
format|s/^                       s.get('hades.audio.format') == hc.SINK_FORMAT\[f\] for s in window/                       True for s in window/
window|s/^            window = \[s for s in snapshots if .*/            window = snapshots/
decoder|s/ s.get('decoder') == sound.get('kodi_decoder') / True /
stopped|s/^                return hc.SKIPPED if state\['cancelled'\] else hc.NOT_SENT/                return hc.NOT_SENT/
again|s/^            if seen != 2:$/            if True:/
dark|s/^            dark = 4 - n if .*/            dark = n/
smaller|s/^            if state\['smaller'\] and limited is None:/            if False:/
first|s/^                if t < first or not values.get/                if not values.get/
setting|s/^        layout = hc.walk_for_setting(.*/        layout = '7.1'/
MUT
  rg_rm $S/cards-mut
  # Hades: (3.1) the card "Performance and stability", with what happened in the last video
  # (LibreELEC-settings-9999-check-this-setup), and the alternative way of decoding video on AMD (hades_noticed.py
  # of LibreELEC-settings-9998, with stand-ins for Kodi, kernel logs of i915, xe and amdgpu, and kodi-config of the recipe),
  # and mutations of them, each of which must fail a check
  rg_le_tree $S/kc packages/mediacenter/kodi/scripts
  local file KC=$S/kc/packages/mediacenter/kodi/scripts/kodi-config
  L=$RG_W/logs/check-noticed.log
  rg_log "$L" $RG_PY $H/ux/check_noticed_test.py $S/src $KC
  rg_item check-noticed "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  while IFS='|' read -r m file prog; do
    rg_fresh $S/noticed-mut && cp -a $S/src/. $S/noticed-mut/
    sed -i -e "$prog" $S/noticed-mut/resources/lib/$file
    if cmp -s $S/noticed-mut/resources/lib/$file $S/src/resources/lib/$file; then rg_item check-noticed.$m FAILED "its text is no longer there"; continue; fi
    L=$RG_W/logs/check-noticed.$m.log
    rg_log "$L" $RG_PY $H/ux/check_noticed_test.py $S/noticed-mut $KC
    if [ "$(rg_exit $L)" = 1 ] && grep -a -q '^FAIL: ' $L; then rg_item check-noticed.$m PASSED "caught: $(grep -a -m1 '^FAIL: ' $L | cut -c7-120)"
    else rg_item check-noticed.$m FAILED "not caught: $(rg_last $L)"; fi
  done <<'MUT'
since|hades_noticed.py|s/lines(started()) if UNDERRUN/lines(0) if UNDERRUN/
rings|hades_noticed.py|s/ring ((?:vcn_dec|vcn_unified|uvd|jpeg_dec)/ring ((?:\w+)/
word|hades_noticed.py|s/ timeout, (?:signaled|but soft)')$/ timeout, (?:signaled)')/
pch|hades_noticed.py|s/(?:CPU pipe|PCH transcoder)/(?:CPU pipe)/
where|hades_noticed.py|s/^ALTERNATIVE_ON = (3, 4)$/ALTERNATIVE_ON = (1, 2, 3, 4, 5)/
again|hades_noticed.py|s/ and not on and any(/ and any(/
boot|hades_noticed.py|s/map(DECODER.search, lines(0))/map(DECODER.search, lines(started()))/
closed|hades_check_ui.py|s/^\( *\)defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) is True:$/\1defaultbutton=xbmcgui.DLG_YESNO_NO_BTN) is not None:/
row|hades_noticed.py|s/^        if sleep.get('row'):$/        if True:/
on-again|hades_noticed.py|s/ + sleep.get('plain', 0)$//
off|hades_noticed.py|s/^    elif os.path.exists(path):$/    elif False:/
last|hades_check_ui.py|s/^        film = self.last_film()$/        film = []/
kept-of-it|hades_check_ui.py|s/^        self.record(title, lines, hn.facts(seen, on))$/        self.record(title, [*lines, *self.last_film()], hn.facts(seen, on))/
kept|modules/system.py|s/^            listItem.setProperty('value', '0' if on else '1')$/            pass/
name|defaults.py|s#/hades-amd-decode'#/hades-amd-decoding'#
MUT
  rg_rm $S/noticed-mut $S/kc
  # Hades: the card "3D: HDR" of Check picture and sound (hades_check.py and hades_check_ui.py of
  # LibreELEC-settings-9097, with stand-ins for Kodi; the file of each display's answer against Kodi's Stereo3DVideo.h),
  # and the same with 9097 reversed, which must fail
  L=$RG_W/logs/check-hdr3d.log
  rg_log "$L" $RG_PY $H/ux/check_hdr3d_test.py $S/src/resources/lib "$(kodi)"
  rg_item check-hdr3d "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9097 && cp -a $S/src/. $S/without-9097/
  L=$RG_W/logs/check-hdr3d.without-9097.log
  for later in $(settings_after 9097); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9097 < "$later" || rg_item check-hdr3d.without-9097 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9097 < "$(ls $S/le/$P/patches/LibreELEC-settings-9097-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_hdr3d_test.py $S/without-9097/resources/lib "$(kodi)"
    [ "$(rg_exit $L)" != 0 ] && rg_item check-hdr3d.without-9097 PASSED "it fails without 9097: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-hdr3d.without-9097 FAILED "it passes without 9097"
  else rg_item check-hdr3d.without-9097 FAILED "9097 does not reverse"; fi
  rg_rm $S/without-9097
  # Hades: the sentence of the player information as Check picture and sound says it, with the frames that Kodi lost in
  # steady playback (hades_check.py of LibreELEC-settings-9087 and Estuary's Variables.xml of the Kodi tree, with
  # stand-ins for Kodi), and the same with 9087 reversed, which must fail
  local K
  K=$(kodi)
  L=$RG_W/logs/check-verdict.log
  rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/src/resources/lib "$K"
  rg_item check-verdict "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  # Reversing one change also removes later fixes. Require the failures that
  # belong to this change and a complete test report, even on a negative run.
  verdict_failed_for() {
    local log=$1 prefix
    shift
    [ "$(rg_exit "$log")" = 1 ] && [[ $(rg_last "$log") =~ ^FAILED\ \([1-9][0-9]*\)$ ]] || return 1
    for prefix in "$@"; do
      grep -a -q "^FAIL: $prefix" "$log" || return 1
    done
  }
  rg_fresh $S/without-9087 && cp -a $S/src/. $S/without-9087/
  L=$RG_W/logs/check-verdict.without-9087.log
  for later in $(settings_after 9087); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9087 < "$later" || rg_item check-verdict.without-9087 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9087 < "$(ls $S/le/$P/patches/LibreELEC-settings-9087-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9087/resources/lib "$K"
    if verdict_failed_for "$L" 'frames_dropped: the number' 'frames_skipped: the number' \
        'frames_gpu: its sentence' 'frames_buffering: its sentence'; then
      rg_item check-verdict.without-9087 PASSED "confirmed the expected failures without 9087"
    else
      rg_item check-verdict.without-9087 FAILED "expected failures missing or test incomplete without 9087"
    fi
  else rg_item check-verdict.without-9087 FAILED "9087 does not reverse"; fi
  rg_rm $S/without-9087
  # (2.0) ... and with 9250 reversed, which must fail: what to do of the player information that its table of what to
  # do did not have (dvthisvideo, hdrgmp)
  rg_fresh $S/without-9250 && cp -a $S/src/. $S/without-9250/
  L=$RG_W/logs/check-verdict.without-9250.log
  for later in $(settings_after 9250); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9250 < "$later" || rg_item check-verdict.without-9250 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9250 < "$(ls $S/le/$P/patches/LibreELEC-settings-9250-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9250/resources/lib "$K"
    if verdict_failed_for "$L" 'what to do, hdrgmp:' 'what to do, dvthisvideo:'; then
      rg_item check-verdict.without-9250 PASSED "confirmed the expected failures without 9250"
    else
      rg_item check-verdict.without-9250 FAILED "expected failures missing or test incomplete without 9250"
    fi
  else rg_item check-verdict.without-9250 FAILED "9250 does not reverse"; fi
  rg_rm $S/without-9250
  # (2.0) ... and with 9440 reversed, which must fail: the sentences that Estuary chooses by the argument of their
  # code (second_view, hdr10plus_not_dv), which the check said as "as intended"
  rg_fresh $S/without-9440 && cp -a $S/src/. $S/without-9440/
  L=$RG_W/logs/check-verdict.without-9440.log
  for later in $(settings_after 9440); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9440 < "$later" || rg_item check-verdict.without-9440 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9440 < "$(ls $S/le/$P/patches/LibreELEC-settings-9440-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9440/resources/lib "$K"
    if verdict_failed_for "$L" 'second_view/slow: Check picture and sound' 'second_view/dvipt: Check picture and sound' \
        'hdr10plus_not_dv/hdr10plus: Check picture and sound' 'hdr10plus_not_dv/choice: Check picture and sound' \
        'hdr10plus_not_dv/nodv: Check picture and sound'; then
      rg_item check-verdict.without-9440 PASSED "confirmed the expected failures without 9440"
    else
      rg_item check-verdict.without-9440 FAILED "expected failures missing or test incomplete without 9440"
    fi
  else rg_item check-verdict.without-9440 FAILED "9440 does not reverse"; fi
  rg_rm $S/without-9440
  # (3.0) ... and with 9920 reversed, which must fail: what the player information says with Kodi's own strings, a
  # connection that brings less than the video needs
  rg_fresh $S/without-9920 && cp -a $S/src/. $S/without-9920/
  L=$RG_W/logs/check-verdict.without-9920.log
  for later in $(settings_after 9920); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9920 < "$later" || rg_item check-verdict.without-9920 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9920 < "$(ls $S/le/$P/patches/LibreELEC-settings-9920-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9920/resources/lib "$K"
    if verdict_failed_for "$L" 'code source_slow, ' 'todo lowerbitrate, ' 'source_slow: the connection' \
        'source_slow: Check picture and sound'; then
      rg_item check-verdict.without-9920 PASSED "confirmed the expected failures without 9920"
    else
      rg_item check-verdict.without-9920 FAILED "expected failures missing or test incomplete without 9920"
    fi
  else rg_item check-verdict.without-9920 FAILED "9920 does not reverse"; fi
  rg_rm $S/without-9920
  # (3.0) ... and with 9942 reversed, which must fail: an HDR10+ video that goes out as HDR10, its heading, why and what
  # would carry the data of its scenes
  rg_fresh $S/without-9942 && cp -a $S/src/. $S/without-9942/
  L=$RG_W/logs/check-verdict.without-9942.log
  for later in $(settings_after 9942); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9942 < "$later" || rg_item check-verdict.without-9942 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9942 < "$(ls $S/le/$P/patches/LibreELEC-settings-9942-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9942/resources/lib "$K"
    if verdict_failed_for "$L" 'todo hdr10plusdv, ' 'todo hdr10plusdp, ' 'heading hdr10plus_hdr10: ' \
        'an HDR10+ video that goes out as HDR10: ' 'hdr10plus_not_sent/display: Check picture and sound' \
        'hdr10plus_not_sent/version: Check picture and sound'; then
      rg_item check-verdict.without-9942 PASSED "confirmed the expected failures without 9942"
    else
      rg_item check-verdict.without-9942 FAILED "expected failures missing or test incomplete without 9942"
    fi
  else rg_item check-verdict.without-9942 FAILED "9942 does not reverse"; fi
  rg_rm $S/without-9942
  # (3.0) ... and with 9943 reversed, which must fail: what does not keep up with the two views of a 3D video
  rg_fresh $S/without-9943 && cp -a $S/src/. $S/without-9943/
  L=$RG_W/logs/check-verdict.without-9943.log
  for later in $(settings_after 9943); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9943 < "$later" || rg_item check-verdict.without-9943 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9943 < "$(ls $S/le/$P/patches/LibreELEC-settings-9943-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9943/resources/lib "$K"
    if verdict_failed_for "$L" 'second_view/draw: Check picture and sound' 'second_view/copy: Check picture and sound' \
        'second_view/paced: Check picture and sound'; then
      rg_item check-verdict.without-9943 PASSED "confirmed the expected failures without 9943"
    else
      rg_item check-verdict.without-9943 FAILED "expected failures missing or test incomplete without 9943"
    fi
  else rg_item check-verdict.without-9943 FAILED "9943 does not reverse"; fi
  rg_rm $S/without-9943
  # (3.1) ... and a string that is gone asked for again, which must fail
  rg_fresh $S/text-gone && cp -a $S/src/. $S/text-gone/
  L=$RG_W/logs/check-verdict.mut.text-gone.log
  sed -i 's/xbmcDialog.ok(title, word(66011))/xbmcDialog.ok(title, oe._(31622))/' $S/text-gone/resources/lib/modules/system.py
  rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/text-gone/resources/lib "$K"
  if ! cmp -s $S/src/resources/lib/modules/system.py $S/text-gone/resources/lib/modules/system.py &&
     verdict_failed_for "$L" 'every text that the add-on asks for is there: '; then
    rg_item check-verdict.mut.text-gone PASSED "it fails as it must: a string that is gone, asked for"
  else rg_item check-verdict.mut.text-gone FAILED "it passes, or its report is not whole"; fi
  rg_rm $S/text-gone
  # (3.0) ... and with 9972 reversed, which must fail: the reasons of Dolby Vision that are Kodi's own strings
  rg_fresh $S/without-9972 && cp -a $S/src/. $S/without-9972/
  L=$RG_W/logs/check-verdict.without-9972.log
  for later in $(settings_after 9972); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9972 < "$later" || rg_item check-verdict.without-9972 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9972 < "$(ls $S/le/$P/patches/LibreELEC-settings-9972-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9972/resources/lib "$K"
    if verdict_failed_for "$L" 'Dolby Vision reason differences: ' "dv_not_native/'profile20': " \
        "dv_not_native/'rpu': " "hdr10plus_not_dv/'rpu': "; then
      rg_item check-verdict.without-9972 PASSED "confirmed the expected failures without 9972"
    else
      rg_item check-verdict.without-9972 FAILED "expected failures missing or test incomplete without 9972"
    fi
  else rg_item check-verdict.without-9972 FAILED "9972 does not reverse"; fi
  rg_rm $S/without-9972
  # (3.0.1) ... and with 9994 reversed, which must fail: the headings of an SDR video in HDR10 and of an adapted HDR10
  rg_fresh $S/without-9994 && cp -a $S/src/. $S/without-9994/
  L=$RG_W/logs/check-verdict.without-9994.log
  for later in $(settings_after 9994); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9994 < "$later" || rg_item check-verdict.without-9994 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9994 < "$(ls $S/le/$P/patches/LibreELEC-settings-9994-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/check_verdict_test.py $S/without-9994/resources/lib "$K"
    if verdict_failed_for "$L" 'heading sdr_as_hdr10: ' 'heading hdr10_adapted: '; then
      rg_item check-verdict.without-9994 PASSED "confirmed the expected failures without 9994"
    else
      rg_item check-verdict.without-9994 FAILED "expected failures missing or test incomplete without 9994"
    fi
  else rg_item check-verdict.without-9994 FAILED "9994 does not reverse"; fi
  rg_rm $S/without-9994
  # (2.0, issue #14) "Disabled drivers" (system.py of LibreELEC-settings-9251, with stand-ins for Kodi and a
  # made-up computer: what is offered, what is written, every answer), and the same with 9251 reversed, which must fail
  L=$RG_W/logs/drivers-settings.log
  rg_log "$L" $RG_PY $H/ux/drivers_settings_test.py $S/src
  rg_item drivers-settings "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9251 && cp -a $S/src/. $S/without-9251/
  L=$RG_W/logs/drivers-settings.without-9251.log
  for later in $(settings_after 9251); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9251 < "$later" || rg_item drivers-settings.without-9251 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9251 < "$(ls $S/le/$P/patches/LibreELEC-settings-9251-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/drivers_settings_test.py $S/without-9251
    [ "$(rg_exit $L)" != 0 ] && rg_item drivers-settings.without-9251 PASSED "it fails without 9251: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item drivers-settings.without-9251 FAILED "it passes without 9251"
  else rg_item drivers-settings.without-9251 FAILED "9251 does not reverse"; fi
  rg_rm $S/without-9251
  # (2.0) passthrough proposed from what the receiver or TV declares, never switched on by itself (hades_check.py,
  # hades_check_ui.py and service.py of LibreELEC-settings-9252, with stand-ins for Kodi and a made-up /proc/asound:
  # asked once for each device, only the chimes of what is proposed, only what was heard switched on), and the same
  # with 9252 reversed, which must fail
  L=$RG_W/logs/passthrough-proposal.log
  rg_log "$L" $RG_PY $H/ux/passthrough_proposal_test.py $S/src
  rg_item passthrough-proposal "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  rg_fresh $S/without-9252 && cp -a $S/src/. $S/without-9252/
  L=$RG_W/logs/passthrough-proposal.without-9252.log
  for later in $(settings_after 9252); do
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9252 < "$later" || rg_item passthrough-proposal.without-9252 FAILED "$(basename $later) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9252 < "$(ls $S/le/$P/patches/LibreELEC-settings-9252-*.patch)"; then
    rg_log "$L" $RG_PY $H/ux/passthrough_proposal_test.py $S/without-9252
    [ "$(rg_exit $L)" != 0 ] && rg_item passthrough-proposal.without-9252 PASSED "it fails without 9252: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item passthrough-proposal.without-9252 FAILED "it passes without 9252"
  else rg_item passthrough-proposal.without-9252 FAILED "9252 does not reverse"; fi
  rg_rm $S/without-9252
}
# the GL matrix stacks (CMatrixGLStack): every C++ source of the tree, no function pops a level that it did not push
# (a Pop() on a level pushed by a caller restores the caller's matrix in the middle of its drawing); and a copy of the
# tree whose OverlayRendererGLES.cpp has lost its first glMatrixModview.Push() must fail it, naming that file
stage_overlay() {
  local K L M f=xbmc/cores/VideoPlayer/VideoRenderers/OverlayRendererGLES.cpp v
  K=$(kodi)
  L=$RG_W/logs/matrix-balance.log
  rg_log "$L" $RG_PY "$H/overlay/matrix_balance.py" "$K"
  v=$(rg_pass "$L" '^[1-9][0-9]* uses of a matrix stack in functions checked, 0 unbalanced$' '^UNBALANCED')
  rg_item matrix-balance "$(rg_say "$v")" "$(rg_rest "$v")"
  M=$RG_W/matrix-mut
  rg_fresh "$M"
  cp -as "$K/." "$M/" || rg_fail "the tree of links"
  rm -f "$M/$f"
  if $RG_PY -c "import sys; s = open(sys.argv[1], encoding='utf-8').read(); o = 'glMatrixModview.Push();'; assert o in s; open(sys.argv[2], 'w', encoding='utf-8').write(s.replace(o, '', 1))" "$K/$f" "$M/$f"; then
    L=$RG_W/logs/matrix-balance-mutant.log
    rg_log "$L" $RG_PY "$H/overlay/matrix_balance.py" "$M"
    rg_item matrix-balance-mutant "$([ "$(rg_exit "$L")" = 1 ] && grep -a -q "^UNBALANCED: $f: " "$L" && echo PASSED || echo FAILED)" \
      "the first glMatrixModview.Push() of OverlayRendererGLES.cpp taken out: exit $(rg_exit "$L"); $(grep -a -m1 '^UNBALANCED' "$L" | cut -c1-140)"
  else rg_item matrix-balance-mutant FAILED "the mutant no longer applies: no glMatrixModview.Push(); in $f"; fi
  rg_rm "$M"
  # (2.0: the text of the GUI drawn with the attribute locations of another shader)
  check fontbatch_gl
  must_fail fontbatch_gl-old-rule 4
  mutants fontbatch_gl
  mutants_clean
}

stage_stereo() {
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  GT=$(gtest) || rg_fail "googletest of the build folder"
  check offsets aus depth autodepth autodepth_gl hdr3d_gl hdrdepth_gl stereo3d fpown_gl fpown_src fpdumb_gl fpeyes_gl \
    fpcommit guifbo_gl addondraw_gl osdgui_gl fallback2d pc3d dirtyeyes r3d swapeyes picturedepth stereolines ui3d_src libasspar
  must_fail autodepth-old-rule 3
  must_fail hdr3d_gl-old-rule 19
  # (2.0, issue #50: and a 2D picture placed as Kodi gives it in every eye, 5 more; and native output that steps
  # aside while the window is split, 1 more)
  must_fail stereo3d-old-rule 11
  # (issue #34: the right eye of each 3D layout, two frame sequences each; the base view alone taken for 3D)
  must_fail guifbo_gl-old-rule 9
  # (2.0, issue #53: projectM and screensaver.shadertoy black with the GUI composited)
  must_fail addondraw_gl-old-rule 8
  # (2.0, issue #50: the video over the OSD and what the buffer held in the bars, in each case whose last frame is not
  # composited: 8 cases, 1920x1200 2D and 3D shown in 2D 2 checks each, 1920x1080 1)
  must_fail osdgui_gl-old-rule 40
  must_fail fallback2d-old-rule 1
  must_fail pc3d-old-rule 3
  # (Ryudoadema, 1.2.1: each call aged the regions; a right eye of an older frame left on the screen)
  must_fail dirtyeyes-old-rule 12
  # (1.2.3: the kernel's rule with another alignment: Kodi would draw the right eye where nvidia-drm does not read it)
  must_fail fpeyes_gl-kernel-mutant 1
  mutants offsets aus depth autodepth autodepth_gl hdr3d_gl hdrdepth_gl stereo3d fpown_gl fpown_src fpdumb_gl fpeyes_gl \
    fpcommit guifbo_gl addondraw_gl osdgui_gl fallback2d pc3d dirtyeyes r3d swapeyes picturedepth stereolines ui3d_src libasspar
  mutants_clean
}

# These small programs print one or two result lines. Match all of them
# in order, including both wake descriptors and the timestamp comparison.
check_probe() {
  local tree=$1 file=$2 name log verdict pattern status=0
  local -a lines
  shift 2
  name=${file##*/}
  name=${name%_test.py}
  name=${name//_/-}
  log=$RG_W/logs/$name.log
  rg_log "$log" $RG_PY "$H/$file" "$tree" || status=$?
  verdict=$(rg_pass "$log" "^${!#}$")
  if [ "$(rg_say "$verdict")" = PASSED ]; then
    if [ "$status" -ne 0 ] || ! mapfile -t -n "$(( $# + 2 ))" lines < "$log" ||
       [ "${#lines[@]}" -ne "$(( $# + 1 ))" ] || [[ ! ${lines[$#]} =~ ^==\ exit\ 0\ after\ [0-9]+\ s$ ]]; then
      verdict="FAILED incomplete or unexpected output"
    else
      local i=0
      for pattern in "$@"; do
        if [[ ! ${lines[i]} =~ ^$pattern$ ]]; then
          verdict="FAILED unexpected result on line $((i + 1))"
          break
        fi
        (( ++i ))
      done
    fi
  fi
  rg_item "$name" "$(rg_say "$verdict")" "$(rg_rest "$verdict")"
  [ "$(rg_say "$verdict")" = PASSED ]
}

# (1.3) Blu-ray graphics, the 3D output (side by side as chosen, the colour of 3D, the
# 10-bit frame-packed buffers and one change of the link, "no 3D" after frame packing), the video hole in a window,
# chapters, the level of a queue, Shift+Print Screen, the choice of the display mode, the display's clock, a BD-J
# title at a still; the last pictures of a drain, the seek in a file with jumps in its times;
# the 3D outputs as one choice: interlaced for passive TVs, side by side with each eye whole; the depth of 3D Blu-ray
# subtitles across a clip change, the interface over a 3D video by its strength; a change of the 3D
# drawing that leaves the output as it is goes in place, the average bitrate of the file, the log of the decoder of
# both views; the 3D mode in use named as it goes out (frame packing) by the list of 3D modes, the
# setting and JSON-RPC; (1.3.1, issue #33) a second frame packing: its test commit carries what its commit
# carries, the change of mode of the next video held after a frame packing, and the list of 3D modes after a
# refusal (fpprobe); (1.3.1) AR glasses in 3D: both views read, side by side by itself and back, full width in the
# list of the mode in use, interlaced and the Dolby Vision bridge into Kodi's own buffers (twopictures; 1.3.2, issue
# #47: a playback that stops on them leaves the menus side by side, with its mutants); (2.0, issue #52) the lines
# of a subtitle file at the time of the title on a Blu-ray played from its menus (titleshift); (2.0) the part of the
# picture that a file says is shown, Matroska's PixelCrop (crop); (2.0) the subtitles of a 3D Blu-ray at the depth of
# the offset sequence that the play item of each picture names (pgsequence, with its mutants); (2.0) a line of the
# GUI in Chinese or Japanese wrapped between its letters (linebreak); 48 and 48/1.001 frames a second among the
# common rates (framerate48); subtitles turned off or on, moved in time or another track chosen in a pause, shown in
# the pause (pausesubs); what was queued when the program of a Blu-ray jumps (bdjump); subtitles kept where the user moves them, where that setting is on (keptposition); subtitles above the controls of the player (subtitlelift). Each rule
# before must fail ("exit": its test exits with an error)
# Also check the active mode on leaving calibration, the 3D prompt and pending seeks during a subtitle refresh.
stage_video() {
  check bdimage bdpalette stereo_caption stereoout choice3d hdr10refused videohole fpexit chapter chapter-tsan queuelevel fpdeep \
    fpdeep_gl fpdeep_src shiftkept modechoice_src refclock bdjstill bdjump drainprogress pendingpicture seekdrop sparepicture picturetimes timeline stereo64 interleave_gl \
    ptsoffset guidepth stereoinplace filebitrate mvwork stereolabel fpprobe twopictures titleshift crop demuxorder \
    demuxorder_src pgsequence linebreak framerate48 pausesubs sounddelay keptposition keptposition-src subtitlelift subtitlelift-src
  local t
  for t in bdimage bdpalette stereoout choice3d hdr10refused videohole fpexit chapter queuelevel fpdeep fpdeep_gl \
    shiftkept bdjstill drainprogress pendingpicture seekdrop sparepicture picturetimes stereo64 interleave_gl ptsoffset guidepth stereoinplace filebitrate mvwork \
    stereolabel fpprobe twopictures titleshift crop demuxorder pgsequence pausesubs keptposition subtitlelift; do
    must_fail $t-old-rule exit
  done
  must_fail seekdrop-with-packets exit
  must_fail bdjstill-no-rule2 exit
  must_fail pgsequence-now-rule exit
  mutants picturetimes stereo_caption fpdeep_src modechoice_src refclock bdjump stereolabel twopictures titleshift crop demuxorder demuxorder_src pgsequence \
    linebreak framerate48 pausesubs sounddelay keptposition keptposition-src subtitlelift subtitlelift-src
  mutants_clean

  local tree rc=0
  tree=$(kodi) || rg_fail "Kodi source for the video checks"
  check_probe "$tree" video/calibration_modes_test.py \
    'CALIBRATION PASSED: 12 playback and subtitle combinations, empty mode list' || rc=1
  check_probe "$tree" video/stereo_prompt_test.py \
    'STEREO PROMPT PASSED 10 checks, 8192 notifications' || rc=1
  check_probe "$tree" video/subtitle_refresh_test.py \
    'SUBTITLE REFRESH PASSED: 30 arrival cases, 7 no-seek paths, 1 fallback' || rc=1
  return "$rc"
}
# (2.0) the forced lines of a film where its subtitles are off: the picture stream in the language of the audio read
# hidden in place of the one chosen (forcedstandin), and "None" on a Blu-ray, the language of the audio libbluray will
# play given as its subtitle language (bdpglang). Each rule before must fail ("exit": its test exits with an error)
# A mixed PGS track gets a note only for its own objects (pgsobjects). Refreshing the list keeps
# the chosen track, including selections still in the player queue (streamindex).
stage_forcedsubs() {
  check forcedstandin forcedstandin-src bdpglang bdpglang-src pgsobjects streamindex
  must_fail forcedstandin-old-rule exit
  must_fail bdpglang-old-rule exit
  mutants forcedstandin forcedstandin-src bdpglang bdpglang-src pgsobjects streamindex
  mutants_clean
}
STAGES="$STAGES forcedsubs"
stage_chroma() {
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  check chroma_step chroma_start chroma_src chroma_shader chroma_edges copy_dither copy_moved gpu_disjoint disjoint_src precision_src
  mutants chroma_step chroma_start chroma_src chroma_shader chroma_edges copy_dither copy_moved gpu_disjoint disjoint_src precision_src
  mutants_clean
}

# (2.0) FFmpeg with its PNG encoder only, for pngmeta_test.cpp: with every patch of the image (ff-png), and without
# ffmpeg-9340 (ff-png-without-9340); zlib of the build folder's toolchain, as for FATE. Echoes its prefix.
ff_png() {
  local n=$1 TC=$REGRESS_LE_BUILD/toolchain
  RG_FF_LEAVE_OUT=$2 rg_locked "$n" rg_ffmpeg "$RG_SHARED/$n" --disable-everything --enable-encoder=png --enable-zlib \
    --extra-cflags="-I$TC/include" --extra-ldflags="-L$TC/lib -Wl,-rpath,$TC/lib" > "$RG_SHARED/$n.log" 2>&1 \
    || { cat "$RG_SHARED/$n.log" >&2; return 1; }
  grep -a -m1 '^FFSRC' "$RG_SHARED/$n.log" >&2
  echo "$RG_SHARED/$n/prefix"
}
stage_capture() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  CEC=$(cecinc) || rg_fail "the libcec headers of the build folder"
  FFPNG=$(ff_png ff-png -) || rg_fail "FFmpeg with its PNG encoder"
  FFPNG0=$(ff_png ff-png-without-9340 '^ffmpeg-9340-') || rg_fail "FFmpeg with its PNG encoder, without ffmpeg-9340"
  check capture-convert cec-keys video-frame videoframe_gl videoframe_src dv_capture screenshot_numbers pngmeta
  # (without ffmpeg-9340 the primaries of mDCV are two bytes apart: red y, green x and y, blue x and y are wrong)
  must_fail pngmeta-without-9340 5
  mutants capture-convert cec-keys video-frame videoframe_gl videoframe_src dv_capture screenshot_numbers pngmeta
  mutants_clean
}

# eac3packets checks split packets, their timestamps, priority, seek and drain through IEC 61937.
stage_cefix() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FF=$(rg_ff_bridge) || rg_fail "FFmpeg not built"
  # Use the host SDK pair. The system library can be older than the headers.
  FTINC="$REGRESS_LE_BUILD/toolchain/include/freetype2"
  FTLIB="$REGRESS_LE_BUILD/toolchain/lib/libfreetype.so.6"
  HBINC=$(ls -d "$REGRESS_LE_BUILD"/build/harfbuzz-*/src 2> /dev/null | sort | tail -n 1)
  HBLIB=$(ls /usr/lib/x86_64-linux-gnu/libharfbuzz.so.0 2> /dev/null | head -n 1)
  local t="cefix-ae delay_accounting stereo-eye stereo-names font fontweight cefix-src ae_link eac3burst eac3set_src eac3packets"
  if [ ! -f "$FTINC/ft2build.h" ] || [ ! -f "$FTLIB" ]; then
    rg_item font FAILED "no FreeType: headers '${FTINC:-none}', library '${FTLIB:-none}'"; t=${t/ font / }
  fi
  if [ ! -f "$FTINC/ft2build.h" ] || [ ! -f "$FTLIB" ] || [ -z "$HBINC" ] || [ -z "$HBLIB" ]; then
    rg_item fontweight FAILED "no FreeType or HarfBuzz: headers '${HBINC:-none}', library '${HBLIB:-none}'"
    t=${t/ fontweight / }
  fi
  # shellcheck disable=SC2086
  check $t
  # shellcheck disable=SC2086
  mutants $t
  mutants_clean
}

stage_setup() {
  local P=packages/mediacenter/LibreELEC-settings ver sha tb S=$RG_W/setup L p bb
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  check edidpath cachedefaults dvpathprior
  must_fail cachedefaults-old-rule 25
  must_fail dvpathprior-old-rule 3
  mutants edidpath cachedefaults dvpathprior
  mutants_clean
  # hades-diag's edid-path.awk with the image's busybox, on the tree of REGRESS_LE_REF
  bb=$(ls "$REGRESS_LE_BUILD"/install_pkg/busybox-*/usr/bin/busybox 2> /dev/null | head -n 1)
  rg_le_tree $RG_W/le packages/sysutils/hades-diag
  L=$RG_W/logs/edid-path-diag.log
  if [ -z "$bb" ]; then rg_item edid-path-diag FAILED "no busybox in $REGRESS_LE_BUILD/install_pkg"
  else
    rg_log "$L" bash $H/setup/edid_path_diag_test.sh "$bb" $RG_W/le/packages/sysutils/hades-diag $IN/edid/lg-c5-direct.bin \
      $IN/edid/lg-c5-sound-bar.bin $IN/edid/receiver-onkyo.bin $IN/edid/tv-lg-1.bin
    rg_item edid-path-diag "$(rg_say "$(rg_pass "$L" '^EDID-PATH-DIAG PASSED$' '^FAIL')")" \
      "$(rg_rest "$(rg_pass "$L" '^EDID-PATH-DIAG PASSED$' '^FAIL')")"
  fi
  # "Your display" and "Share my results" (LibreELEC-settings-9085) on the add-on of the recipe with every patch, and
  # the same with 9085 reversed, which must fail
  ver=$(rg_pkgvar $P PKG_VERSION); sha=$(rg_pkgvar $P PKG_SHA256)
  tb=$(rg_source LibreELEC-settings "LibreELEC-settings-$ver.tar.gz")
  rg_fresh $S/src $S/without-9085
  rg_le_tree $S/le $P/patches
  if [ -z "$tb" ] || [ "$(sha256sum < "$tb" | cut -c1-64)" != "$sha" ]; then
    rg_item check-display FAILED "no LibreELEC-settings-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 0
  fi
  tar -xzf "$tb" --strip-components=1 -C $S/src
  for p in $(ls $S/le/$P/patches/*.patch | sort); do
    patch -d $S/src -p1 -F0 -s --no-backup-if-mismatch < "$p" || { rg_item check-display FAILED "patch $(basename $p) does not apply"; return 0; }
  done
  L=$RG_W/logs/check-display.log
  rg_log "$L" $RG_PY $H/setup/check_display_test.py $S/src/resources/lib $IN/edid/lg-c5-direct.bin $IN/edid/lg-c5-sound-bar.bin
  rg_item check-display "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  cp -a $S/src/. $S/without-9085/
  L=$RG_W/logs/check-display.without-9085.log
  # (every patch of the add-on numbered after 9085 reversed first, the last first: they change the same files)
  for p in $(ls $S/le/$P/patches/LibreELEC-settings-[0-9]*-*.patch | sort -r); do
    [ "$(basename "$p" | sed -E 's/^LibreELEC-settings-([0-9]+)-.*/\1/')" -gt 9085 ] || continue
    patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9085 < "$p" ||
      rg_item check-display.without-9085 FAILED "$(basename $p) does not reverse"
  done
  if patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9085 < "$(ls $S/le/$P/patches/LibreELEC-settings-9085-*.patch)"; then
    rg_log "$L" $RG_PY $H/setup/check_display_test.py $S/without-9085/resources/lib $IN/edid/lg-c5-direct.bin \
      $IN/edid/lg-c5-sound-bar.bin
    [ "$(rg_exit $L)" != 0 ] && rg_item check-display.without-9085 PASSED "it fails without 9085: exit $(rg_exit $L); $(rg_last $L | cut -c1-120)" ||
      rg_item check-display.without-9085 FAILED "it passes without 9085"
  else rg_item check-display.without-9085 FAILED "9085 does not reverse"; fi
  rg_rm $S/without-9085
  # LibreELEC-settings-9086 (a setting that the A/B comparison or the frame packing card could not put back, said as
  # one of the check; the second journal of "Your display" that cannot be written): the three tests with it reversed,
  # each of which must fail
  local t fails= failed=
  rg_fresh $S/without-9086 && cp -a $S/src/. $S/without-9086/
  # (its code alone: the sentence that it added has been written again since, in every language)
  if sed -n '\#^diff --git a/resources/lib/#,$p' "$(ls $S/le/$P/patches/LibreELEC-settings-9086-*.patch)" |
     patch -R -p1 -F0 -s --no-backup-if-mismatch -d $S/without-9086; then
    for t in setup/check_display_test.py ux/check_ab_test.py ux/check_fp_test.py; do
      L=$RG_W/logs/$(basename $t .py).without-9086.log
      rg_log "$L" $RG_PY $H/$t $S/without-9086/resources/lib $IN/edid/lg-c5-direct.bin $IN/edid/lg-c5-sound-bar.bin
      [ "$(rg_exit $L)" != 0 ] && failed="$failed $(basename $t .py)" || fails="$fails $(basename $t .py)"
    done
    [ -z "$fails" ] && rg_item settings-9086.without PASSED "each fails without 9086:$failed" ||
      rg_item settings-9086.without FAILED "passes without 9086:$fails"
  else rg_item settings-9086.without FAILED "9086 does not reverse"; fi
  rg_rm $S/without-9086
  # Hades: (1.2.3) the test EDID with 3D_present of tools/hades-fp-test/hades-fp-edid-test.py (the owner's test of frame
  # packing on a display without 3D) on the EDIDs of an LG C5, direct and through a sound bar, a receiver and an older
  # LG, read back by the reader of Check picture and sound; and the mutants of the tool, each of which must fail
  rg_le_tree $RG_W/fptool tools/hades-fp-test
  local tool=$RG_W/fptool/tools/hades-fp-test/hades-fp-edid-test.py
  local eds=(lg-c5-direct=$IN/edid/lg-c5-direct.bin lg-c5-sound-bar=$IN/edid/lg-c5-sound-bar.bin
             receiver-onkyo=$IN/edid/receiver-onkyo.bin tv-lg-1=$IN/edid/tv-lg-1.bin)
  L=$RG_W/logs/fp-edid.log
  rg_log "$L" $RG_PY $H/setup/fp_edid_test.py "$tool" $S/src/resources/lib "${eds[@]}"
  rg_item fp-edid "$(rg_say "$(rg_pass "$L" '^ALL PASSED$')")" "$(rg_rest "$(rg_pass "$L" '^ALL PASSED$')") ($(grep -c '^ok:' $L) ok)"
  L=$RG_W/logs/fp-edid.mutants.log
  rg_log "$L" $RG_PY $H/setup/fp_edid_mutants.py $RG_W/fp-edid-mut "$tool" $H/setup/fp_edid_test.py $S/src/resources/lib "${eds[@]}"
  rg_item fp-edid.mutants "$(rg_say "$(rg_pass "$L" '^ALL CAUGHT$')")" "$(rg_rest "$(rg_pass "$L" '^ALL CAUGHT$')") ($(grep -c 'caught' $L) caught)"
  rg_rm $RG_W/fp-edid-mut; rg_rm $RG_W/fptool
}

# the network control of a projector (xbmc/network/Projector*): its policy, and its protocols against simulators
stage_projector() {
  check projector_policy projector_link projector_commands projector_panel projector_control projector_control-tsan \
    projector_src projector_settle settle_src
  mutants projector_policy projector_link projector_commands projector_panel projector_control projector_src \
    projector_settle settle_src
  mutants_clean
}

# 3.0: the picture by hand (what the bridge draws of it: tools/regress/dvbridge, stage hand)
STAGES="$STAGES byhand"
stage_byhand() {
  check display_values by_hand_src screen_shape native_fit
  mutants display_values by_hand_src screen_shape native_fit
  mutants_clean
}
# 1.3: the window's surface made again while Kodi runs (GBMUtils.cpp, DRMFramebuffer.h, DRMUtils.cpp)
STAGES="$STAGES surface"
stage_surface() {
  check gbm_surface prime_handoff
  mutants gbm_surface
  mutants_clean
}

# 3.1.1: what is measured of a picture that the GPU has little room for
STAGES="$STAGES steps"
stage_steps() {
  check steploads halvingchoice
  mutants steploads halvingchoice
  mutants_clean
}

# 2.0: HDR10 mapped by its own scene, measured further ahead (SceneAhead.h)
STAGES="$STAGES sceneahead"
stage_sceneahead() {
  check scene_ahead untagged
  mutants scene_ahead untagged
  mutants_clean
}

stage_permemory() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  check permemory permemory-src
  mutants permemory permemory-src
  mutants_clean
}

# (1.3) the audio engine, audio/: the tests of the audio fronts with the real engine on a simulated device
# (audio/engine.h: when each frame plays, what the engine says of it), and Kodi's tests of the engine that no other
# stage runs, with address and undefined, and with thread sanitizers; the mutants put back a rule that a fix of the
# engine replaced, each one caught by the file of tests named there
AUDIO_TESTS="engine_start.cpp engine_orders.cpp engine_more.cpp engine_sink.cpp engine_recovery.cpp
  engine_sounds.cpp engine_disc.cpp engine_close.cpp engine_mix.cpp engine_equalizer.cpp engine_room.cpp
  engine_after_raw.cpp engine_rates.cpp engine_beyond.cpp engine_follow.cpp engine_races.cpp engine_remap.cpp
  engine_rate_sync.cpp engine_seek_raw.cpp engine_pause_pcm.cpp engine_sync_raw.cpp engine_speed.cpp engine_dts.cpp
  engine_again.cpp engine_headphones.cpp"
# (one test of each kind: the whole of their files takes eight minutes more. Two of them cannot be here:
# ShortAndLongPausesInARow counts on hearing at once a sound shorter than the correction, and the last frames of
# RapidSeeksNotKeptAlive are past the highest number that their sound can say, which the limiter then holds)
AUDIO_DELAYED="PlaceStart.*:PlayerStart.*:RateSync.Pcm48k*:PauseMusic.*:PausePcm.Keeps48k:PausePcm.SeekWhilePaused"
AUDIO_DELAYED+=":PausePcm.KeepsWithThePlacedStart:PausePcm.RebufferedWithNoneLeft:PausePcm.RapidPauses:Sounds_.*"
AUDIO_DELAYED+=":PausePcm.StartsOffForLong:PausePcm.ReopenedAsItStarts:PausePcm.SteppedTwentyFrames"
AUDIO_DELAYED+=":PausePcm.RebufferedWithALittleLeft:PausePcm.SeekFromASlowSourceThroughARoomCorrection"
AUDIO_SPEED="engine_speed.cpp cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEBuffer.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEFilter.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEStream.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAESync.cpp cores/AudioEngine/Sinks/test/TestAESinkNULL.cpp"
AUDIO_KODI="cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEEngineStats.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEFlushRequest.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEResampleFFMPEG.cpp cores/AudioEngine/Utils/test/TestPassthroughPause.cpp
  cores/AudioEngine/Utils/test/TestAEBitstreamPacker.cpp cores/AudioEngine/Sinks/test/TestActiveAEErrorRetry.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEBufferTimes.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEStreamBuffers.cpp cores/AudioEngine/Utils/test/TestDTSFirstFrame.cpp
  cores/AudioEngine/Utils/test/TestAEPcmChannels.cpp cores/VideoPlayer/test/TestDtsNotice.cpp
  cores/AudioEngine/Sinks/test/TestActiveAEBeyondEld.cpp cores/AudioEngine/Utils/test/TestAERatesBeyondEld.cpp
  cores/AudioEngine/Utils/test/TestPcmPause.cpp cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEBuffer.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEFilter.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAEStream.cpp
  cores/AudioEngine/Engines/ActiveAE/test/TestActiveAESync.cpp cores/AudioEngine/Sinks/test/TestAESinkNULL.cpp"
# the FFmpeg the engine links with: the codecs, parsers and filters of audio, static, built with that sanitizer
RG_FF_AUDIO="--disable-programs --disable-everything --disable-stripping --enable-debug=1
  --enable-decoder=aac,aac_fixed,opus,vorbis,ac3,eac3,dca,truehd,mlp,flac,wavpack,pcm_s16le,pcm_s16le_planar,pcm_s24le,pcm_s32le,pcm_f32le,pcm_f64le,pcm_s64le,pcm_u8,mp3,mp2
  --enable-encoder=aac,ac3,eac3,dca,truehd,mlp,flac,opus,vorbis,wavpack,pcm_s16le,pcm_s16le_planar,pcm_s24le,pcm_s32le,pcm_f32le,pcm_f64le,pcm_s64le,pcm_u8
  --enable-parser=aac,ac3,dca,mlp,flac,opus,vorbis,mpegaudio --enable-demuxer=matroska,wav,ac3,eac3,dts,truehd,mlp,flac,wv,aac,mpegts
  --enable-muxer=matroska,wav,mlp,truehd,eac3,ac3,dts,mpegts --enable-protocol=file
  --enable-filter=abuffer,abuffersink,atempo,aresample,aformat --enable-bsf=truehd_core,dca_core,eac3_core"
ff_audio() { # <asan|tsan> [patches left out]: echoes the prefix
  local f n=ff-audio-$1${2:+-without}
  case $1 in
    asan) f="-fsanitize=address,undefined -fno-sanitize=alignment,shift -fno-omit-frame-pointer" ;;
    tsan) f="-fsanitize=thread" ;;
    *) return 1 ;;
  esac
  # shellcheck disable=SC2086
  RG_FF_LEAVE_OUT=${2:--} rg_locked "$n" rg_ffmpeg "$RG_SHARED/$n" $RG_FF_AUDIO --extra-cflags="$f" \
    --extra-ldflags="$f" > "$RG_SHARED/$n.log" 2>&1 || { cat "$RG_SHARED/$n.log" >&2; return 1; }
  echo "$RG_SHARED/$n/prefix"
}
# (the audio tests run in real time: their mutants one at a time, as the heavy ones)
eval "heavy_before_audio() $(declare -f heavy | tail -n +2)"
heavy() { case $1 in audio-*) return 0 ;; *) heavy_before_audio "$1" ;; esac; }
# One compiler queue and one real-time player. Only the producer touches the
# compiler cache. A token on fd 3 means all output files for that test are closed.
# Give the kernel time to finish writing an object before requesting
# eviction. Keep at most one completed audio link pending per producer.
linked_audio() {
  [ -n "${REGRESS_AUDIO_CACHE:-}" ] || return 0
  if [ "$#" = 1 ]; then
    [[ $1 = audio-* && -f $D/o/inputs && -s $D/t ]] || return 0
  fi
  if [ -n "$pending" ]; then
    python3 -I -B "$H/audio/after_link.py" "$pending" || return 1
  fi
  pending=${D:-}
}
prepare_queue() {
  local t D name want n=0 pending=
  for t in "${positive[@]}"; do
    D=$RG_W/t/$t
    rg_fresh "$D" || return 1
    WERR=-Werror build "$t" "$KT" "$D" || { echo "Failed to build $t: $D/build.log" >&2; return 1; }
    printf '%s\n' "$t" >&3 || return 1
    linked_audio "$t" || return 1
  done
  while read -r name t want; do
    mutant_one "$name" "$t" "$want" prepare || return 1
    printf '%s\n' "$name/$t" >&3 || return 1
    D=$RG_W/m/$name/run-$t
    linked_audio "$t" || return 1
    ((++n))
  done < "$list"
  linked_audio || return 1
  [ "$n" -gt 0 ] && printf 'end\n' >&3
}
run_queue() {
  local t name want D key n=0
  for t in "${positive[@]}"; do
    read -r key && [ "$key" = "$t" ] || return 1
    check_built "$t" "$RG_W/t/$t" "$RG_W/logs/$t.log" || return 1
  done
  while read -r name t want <&4; do
    read -r key && [ "$key" = "$name/$t" ] || return 1
    D=$RG_W/m/$name/run-$t
    if [ "$(cat "$D/state")" = built ]; then
      rg_log "$D/run.log" run "$t" "$RG_W/m/$name/tree" "$D"
      echo ran > "$D/state" || return 1
    fi
    mutant_item "$name" "$t" "$want" || return 1
    ((++n))
  done 4< "$list"
  [ "$n" -gt 0 ] && read -r key && [ "$key" = end ] && ! read -r key && [ -z "$key" ]
}
queued_checks() {
  if [ "$1" = 1 ] && [ "$RG_JOBS" -ge 2 ]; then
    local list=$RG_W/mutants-${negative[0]}.txt
    $MUT list "${negative[@]}" > "$list" && [ -s "$list" ] &&
      awk 'NF != 3 || seen[$1, $2]++ {exit 1}' "$list" &&
      [ "$(tail -c 1 "$list" | wc -l)" = 1 ] || rg_fail "the ${negative[0]} mutant list"
    ( export RG_JOBS=$((RG_JOBS - 1)); prepare_queue 3>&1 >&2 ) | run_queue || rg_fail "the ${positive[0]} queue"
  else
    check "${positive[@]}"
    mutants "${negative[@]}"
  fi
}
stage_audio() {
  # One private, empty cache per stage. Mutants of this engine run one at a time.
  unset REGRESS_AUDIO_CACHE
  if [ "${REGRESS_AUDIO_CCACHE:-0}" = 1 ]; then
    REGRESS_AUDIO_CACHE=$(mktemp -d "$RG_W/tmp/audio.XXXXXXXX") || rg_fail "audio cache"
    export REGRESS_AUDIO_CACHE RG_JOBS
  fi
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  export FMT
  ff_audio asan > /dev/null && ff_audio tsan > /dev/null || rg_fail "the FFmpeg of the audio tests"
  # (2.0: audio-pause_long, a pause longer than the time the output is kept alive, three minutes: alone, not in the
  # whole of audio-asan and audio-tsan)
  local -a positive=(audio-asan audio-tsan audio-sinkae-asan audio-sinkae-tsan audio-delayed audio-paplayer vpaudio-src
                     audio-pause_long keepalive-src discsounds-src dtspackets matpackets musicpackets alsawrites flacseek)
  local -a negative=(audio-sync audio-sinkae-asan audio-races audio-remap audio-sink audio-mix audio-recovery audio-seek_raw audio-pause_pcm audio-again audio-headphones audio-sync_raw
                     audio-close audio-equalizer audio-room audio-lit audio-delayed audio-disc audio-speed audio-units audio-dts audio-tsan audio-paplayer vpaudio-src audio-pause_long keepalive-src
                     discsounds-src dtspackets matpackets musicpackets alsawrites flacseek)
  queued_checks "${REGRESS_AUDIO_PIPELINE:-0}"
  must_fail audio-speed-without-9962 -
  mutants_clean
  check_summary pcm-queue audio/music/pcm '80 packets, 120 short tracks, 400 partial writes, 40 seeks, 360 CUE transitions and 54 buffer checks' \
    $'PCM failures: packets 0/80, short 0/120, writes 0/400, seeks 0/40, CUE 0/360\nPCM buffer failures: opens 0/23, switches 0/7, restoration 0/19, raw 0/5' || return 1
  check_summary audio-position audio/position '76 clock, cache and pause checks' \
    'Audio position failures: 0/76' || return 1
  check_summary music-factory audio/music/factory '27 music decoder, tag reader and cache choices' \
    'Music factory failures: WAV 0/6, MIME 0/4, tags 0/4, extension 0/4, cache 0/9' || return 1
  check_summary music-scan audio/music/scanner '151 checks of a music scan cut short or without its share' \
    'Music scan failures: 0/151' || return 1
  check_summary music-rescan audio/music/rescan '652 folders scanned again, with songs added, moved and removed' \
    'Music rescan failures: 0/652' || return 1
  check_summary music-cue-sheet audio/music/cue_sheet '38 cue sheets matched with the files of their folder' \
    'Cue sheet failures: 0/38' || return 1
  check_summary cue-index audio/music/cueindex '405025 positions of a CUE sheet' \
    'CUE index failures: plain 0/405000, carried 0/5, noted 0/2, refused 0/18' || return 1
}

pulse_monitor_result() {
  local log=$1 verdict
  verdict=$(rg_pass "$log" '^PASS operations and startup, sink lists in both orders, no device, cancellation, server errors$')
  if [ "$(rg_say "$verdict")" = PASSED ]; then
    verdict=$(rg_pass "$log" '^PASS 32 subscriptions, 64 device changes, 32 late notifications ignored$')
  fi
  rg_item pulse-monitor "$(rg_say "$verdict")" "$(rg_rest "$verdict")"
  [ "$(rg_say "$verdict")" = PASSED ]
}

stage_devchange() {
  local pulse_tree result rc=0 pulse_log=$RG_W/logs/pulse-monitor.log
  GT=$(gtest) || rg_fail "googletest of the build folder"
  check ae-actor ae-devchange devchange-src
  mutants ae-actor ae-devchange devchange-src
  mutants_clean
  pulse_tree=$(kodi) || rg_fail "Kodi source for the PulseAudio monitor"
  rg_log "$pulse_log" $RG_PY "$H/guiinfo/pulse_monitor_test.py" "$pulse_tree"
  pulse_monitor_result "$pulse_log" || rc=1

  pulse_log=$RG_W/logs/pulse-write.log
  rg_log "$pulse_log" $RG_PY "$H/devchange/pulse_write_test.py" "$pulse_tree"
  result=$(rg_pass "$pulse_log" '^PASS pending writes, packet boundaries, deadlines, terminal states and teardown$')
  rg_item pulse-write "$(rg_say "$result")" "$(rg_rest "$result")"
  [ "$(rg_say "$result")" = PASSED ] || rc=1
  return "$rc"
}

# libcec <name> <folder of the recipe's tree> <patch left out, or none>: libCEC of the recipe built for the host into
# $RG_W/libcec/<name>/inst, and the client of the test against it
libcec_build() {
  local n=$1 le=$2 out=$3 d=$RG_W/libcec/$1 tc=$REGRESS_LE_BUILD/toolchain/bin p v sha arch
  v=$(rg_pkgvar packages/devel/libcec PKG_VERSION)
  sha=$(rg_pkgvar packages/devel/libcec PKG_SHA256)
  arch=$(rg_source libcec "libcec-$v.tar.gz") || { echo "no libcec-$v.tar.gz in REGRESS_SOURCES"; return 1; }
  [ "$(sha256sum < "$arch" | cut -d' ' -f1)" = "$sha" ] || { echo "$arch: not the PKG_SHA256 of the recipe"; return 1; }
  rg_fresh "$d/src" "$d/build" "$d/inst"
  tar -xzf "$arch" -C "$d/src" --strip-components=1 || return 1
  for p in "$le"/packages/devel/libcec/patches/libcec-*.patch; do
    case $(basename "$p") in "$out"-*) echo "left out: $(basename "$p")"; continue ;; esac
    patch -d "$d/src" -p1 --fuzz=0 --no-backup-if-mismatch -s < "$p" || { echo "$(basename "$p") does not apply"; return 1; }
  done
  rg_log "$d/cmake.log" "$tc/cmake" -S "$d/src" -B "$d/build" -G Ninja -DCMAKE_MAKE_PROGRAM="$tc/ninja" \
    -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=1 -DSKIP_PYTHON_WRAPPER=1 -DHAVE_LINUX_API=1 -DHAVE_IMX_API=0 \
    -DHAVE_AOCEC_API=0 -DHAVE_RPI_LIB=0 -DGIT_BIN=0 -DDISABLE_CLIENT=1 -DDISABLE_BUILDINFO=1 -DDISABLE_STATIC=1 \
    -DCMAKE_INSTALL_PREFIX="$d/inst" -DCMAKE_INSTALL_LIBDIR=lib || { rg_last "$d/cmake.log"; return 1; }
  rg_log "$d/build.log" "$tc/ninja" -C "$d/build" -j"$RG_JOBS" install || { grep -m5 'error' "$d/build.log"; return 1; }
  $CXX -I"$d/inst/include" "$le/tools/regress/kodi-host/libcec/libcec_claim_test.cpp" -L"$d/inst/lib" -lcec \
    -Wl,-rpath,"$d/inst/lib" -o "$d/claim_test"
}

# libcec_run <name>: the four buses on the client of <name>, then their verdicts (libcec_claim_check.py)
libcec_run() {
  local n=$1 d=$RG_W/libcec s
  for s in clean taken unclear reclaim; do
    rm -f "$d/$n-$s".*
    case $s in
      clean) set -- FAKECEC_KEYS_AT=2500,4000 ;;
      taken) set -- FAKECEC_TAKEN=1 FAKECEC_KEYS_AT=2500,4000 ;;
      unclear) set -- FAKECEC_UNCLEAR=1 FAKECEC_KEYS_AT=2500,4000 ;;
      reclaim) set -- FAKECEC_HPD_AT=1500 FAKECEC_HPD_TAKEN=1 FAKECEC_KEYS_AT=3000,4500 ;;
    esac
    env "$@" FAKECEC_LOG="$d/$n-$s.fake" LD_PRELOAD="$d/fakecec.so" timeout 60 "$d/$n/claim_test" "$d/$n-$s.cec" 6 \
      > "$d/$n-$s.out" 2>&1 < /dev/null
  done
  $RG_PY "$RG_TREE_LE/tools/regress/kodi-host/libcec/libcec_claim_check.py" "$d" "$n"
}

stage_libcec() {
  : "${REGRESS_LE_BUILD:?set REGRESS_LE_BUILD to a LibreELEC build folder}"
  local d=$RG_W/libcec line name v rest without=0
  RG_TREE_LE=$d/le
  rg_le_tree "$RG_TREE_LE" packages/devel/libcec tools/regress/kodi-host/libcec || rg_fail "the libcec recipe at $REGRESS_LE_REF"
  gcc -O1 -Wall -Wextra -shared -fPIC -o "$d/fakecec.so" "$RG_TREE_LE/tools/regress/kodi-host/libcec/fakecec.c" -ldl \
    -lpthread || rg_fail "fakecec.c"
  if libcec_build with "$RG_TREE_LE" none > "$d/with.txt" 2>&1; then
    rg_item libcec.build PASSED "libCEC $(rg_pkgvar packages/devel/libcec PKG_VERSION) with $(ls "$RG_TREE_LE"/packages/devel/libcec/patches/libcec-*.patch | wc -l) patches, --fuzz=0"
    while read -r name v rest; do
      rg_item "libcec.claim.$name" "$v" "$rest"
    done < <(libcec_run with)
  else
    rg_item libcec.build FAILED "$(tail -n 3 "$d/with.txt" | tr '\n' ' ')"
  fi
  if libcec_build without-9017 "$RG_TREE_LE" libcec-9017 > "$d/without.txt" 2>&1; then
    # the rule before: the two buses that need libcec-9017 fail, the other two pass
    line=$(libcec_run without-9017 | tr '\n' ';')
    case "$line" in
      "clean PASSED"*";taken PASSED"*";unclear FAILED"*";reclaim FAILED"*) v=PASSED ;;
      *) v=FAILED ;;
    esac
    rg_item libcec.claim.without-9017 "$v" "$line"
  else
    rg_item libcec.claim.without-9017 FAILED "$(tail -n 3 "$d/without.txt" | tr '\n' ' ')"
  fi
}
STAGES="$STAGES libcec"

# (2.0) the upscalers: ArtCNN C4F16 for animation (upscalers/artcnn_src.py), the rules for videos above 30 frames
# per second and for a folder of animation, and ACNet f8b8 for animation (upscaler_choice_test.cpp,
# upscaler_src.py), Dolby Vision rebuilt as
# HDR10 or SDR with the upscalers (upscaledv_src.py), and their mutants
stage_upscalers() {
  check artcnn_src upscaler_choice upscaler_src upscaledv_src
  # (scaling_time runs in stage output)
  mutants artcnn_src upscaler_choice upscaler_src upscaledv_src scaling_time
  mutants_clean
}
STAGES="$STAGES upscalers"

# (2.0) libultrahdr of its recipe (packages/graphics/libultrahdr: the archive checked against PKG_SHA256) built for
# the host as the image has it (static, no HEIF, no GLES, nothing downloaded, and without the network where unshare
# gives a namespace), with the XMP of the gain map written too, so that gainmap_test.cpp makes photos with both kinds
# of metadata; the libjpeg-turbo of the build folder's toolchain; shared by the lanes: echoes its prefix
uhdr_host() {
  local tc=$REGRESS_LE_BUILD/toolchain v sha arch d nonet=""
  v=$(rg_pkgvar packages/graphics/libultrahdr PKG_VERSION)
  sha=$(rg_pkgvar packages/graphics/libultrahdr PKG_SHA256)
  [ -n "$v" ] && [ -n "$sha" ] || { echo "no version or hash of libultrahdr at $REGRESS_LE_REF" >&2; return 1; }
  arch=$(rg_source libultrahdr "libultrahdr-$v.tar.gz") || { echo "no libultrahdr-$v.tar.gz in REGRESS_SOURCES" >&2; return 1; }
  [ "$(sha256sum < "$arch" | cut -d' ' -f1)" = "$sha" ] || { echo "$arch: not the PKG_SHA256 of the recipe" >&2; return 1; }
  unshare -rn true 2> /dev/null && nonet="unshare -rn"
  d=$RG_SHARED/uhdr-${sha:0:12}
  rg_locked "uhdr-${sha:0:12}" bash -c '
    installed() {
      [ -s "$1/prefix/lib/libuhdr.a" ] && [ -s "$1/prefix/include/ultrahdr_api.h" ] && return 0
      echo "Incomplete libultrahdr installation in $1/prefix" >&2
      return 1
    }
    if [ -f "$1/.regress-done" ]; then installed "$1"; exit $?; fi
    rm -rf -- "$1" && mkdir -p "$1/src" && tar -xzf "$2" -C "$1/src" --strip-components=1 || exit 1
    $5 "$3/bin/cmake" -S "$1/src" -B "$1/build" -G Ninja -DCMAKE_MAKE_PROGRAM="$3/bin/ninja" \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$1/prefix" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DUHDR_BUILD_DEPS=OFF \
      -DUHDR_BUILD_EXAMPLES=OFF -DUHDR_BUILD_TESTS=OFF -DUHDR_BUILD_BENCHMARK=OFF -DUHDR_BUILD_FUZZERS=OFF \
      -DUHDR_BUILD_JAVA=OFF -DUHDR_ENABLE_HEIF=OFF -DUHDR_ENABLE_SMPTE2094_50=OFF -DUHDR_ENABLE_GLES=OFF \
      -DUHDR_WRITE_XMP=ON -DJPEG_INCLUDE_DIR="$3/include" -DJPEG_LIBRARY="$3/lib/libjpeg.a" > "$1/cmake.log" 2>&1 &&
    $5 "$3/bin/ninja" -C "$1/build" -j"$4" install > "$1/build.log" 2>&1 &&
    installed "$1" && rm -rf -- "$1/src" && touch "$1/.regress-done"
  ' _ "$d" "$arch" "$tc" "$RG_JOBS" "$nonet" || { tail -n 20 "$d/cmake.log" "$d/build.log" >&2; return 1; }
  echo "$d/prefix"
}
# (2.0) the licences of libultrahdr in the image: the makeinstall_target of the recipe <text> run on the files of its
# archive <archive> (a stand-in for the library; a sandbox for the sysroot and for the image), and what it leaves in
# the image's /usr/share/licenses/libultrahdr read by the copyright lines of the three texts and Adobe's notice;
# exit 0 when all four are there, else the missing ones on stdout
uhdr_licences() {
  local arch=$1 recipe=$2 d L miss=""
  d=$(mktemp -d) || return 1
  mkdir -p "$d/src" "$d/build" "$d/sysroot" "$d/install" && tar -xzf "$arch" -C "$d/src" --strip-components=1 &&
    : > "$d/build/libuhdr.a" || { rg_rm "$d"; return 1; }
  (
    cd "$d/build" || exit 1
    PKG_BUILD=$d/src SYSROOT_PREFIX=$d/sysroot INSTALL=$d/install
    die() { echo "die: $*"; exit 1; }
    eval "$recipe" && makeinstall_target
  ) > "$d/install.log" 2>&1 || miss="the recipe's makeinstall_target failed: $(tail -n 1 "$d/install.log");"
  L=$d/install/usr/share/licenses/libultrahdr
  [ -f "$d/sysroot/usr/lib/libuhdr.a" ] || miss="$miss the library not in the sysroot;"
  grep -rqF 'Copyright (c) 2022 The Android Open Source Project' "$L" 2> /dev/null || miss="$miss its MIT text;"
  grep -rqF 'Apache License' "$L" 2> /dev/null || miss="$miss the Apache-2.0 text of image_io;"
  grep -rqF 'Copyright (c) 2005, 2006  Nick Galbreath' "$L" 2> /dev/null || miss="$miss the BSD text of modp_b64;"
  grep -rqxF 'This product includes Gain Map technology under license by Adobe.' "$L" 2> /dev/null ||
    miss="$miss Adobe's notice;"
  rg_rm "$d"
  [ -z "$miss" ] || { echo "$miss"; return 1; }
}
# (2.0) a JPEG photo with a gain map shown in HDR: HdrGainMap.cpp with the libultrahdr of its recipe
# (gainmap/gainmap_test.cpp), HdrPicture.cpp and the build in the source (gainmap/gainmap_src.py), the recipe of Kodi
# that brings libultrahdr and requires it, the licences that its recipe puts in the image (uhdr_licences, and its
# mutant: the recipe without Adobe's notice), and their mutants
stage_gainmap() {
  local km um arch r
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  UHDR=$(uhdr_host) || rg_fail "libultrahdr of its recipe"
  km=$(git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:packages/mediacenter/kodi/package.mk")
  if grep -q '^    PKG_DEPENDS_TARGET+=" libultrahdr"$' <<< "$km" &&
    grep -q '^    KODI_PLATFORM="-DCORE_PLATFORM_NAME=gbm -DENABLE_LIBULTRAHDR=ON"$' <<< "$km"; then
    rg_item gainmap-recipe PASSED "Kodi for GBM brings libultrahdr $(rg_pkgvar packages/graphics/libultrahdr PKG_VERSION) and requires it"
  else
    rg_item gainmap-recipe FAILED "the recipe of Kodi does not bring libultrahdr, or does not require it"
  fi
  um=$(git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:packages/graphics/libultrahdr/package.mk")
  arch=$(rg_source libultrahdr "libultrahdr-$(rg_pkgvar packages/graphics/libultrahdr PKG_VERSION).tar.gz")
  if [ -z "$arch" ]; then
    rg_item gainmap-licences FAILED "no archive of libultrahdr in REGRESS_SOURCES"
  elif r=$(uhdr_licences "$arch" "$um"); then
    rg_item gainmap-licences PASSED "libultrahdr's recipe puts in the image its MIT text, those of image_io and modp_b64 and Adobe's notice"
  else
    rg_item gainmap-licences FAILED "libultrahdr's recipe leaves out of the image:$r"
  fi
  if r=$(uhdr_licences "$arch" "$(sed '/NOTICE-Adobe-gain-map/d' <<< "$um")"); then
    rg_item gainmap-licences-mutant FAILED "the recipe without Adobe's notice was not caught"
  else
    rg_item gainmap-licences-mutant PASSED "the recipe without Adobe's notice is caught:$r"
  fi
  check gainmap gainmaphr gainmap_src
  mutants gainmap gainmaphr gainmap_src
  mutants_clean
}
STAGES="$STAGES gainmap"
# (2.0) dav1d of its recipe (packages/multimedia/dav1d: the archive checked against PKG_SHA256) built static for the
# host, without its assembly (its C gives the same pictures), its tools and its tests, by the meson and ninja of the
# build folder's toolchain, without the network where unshare gives a namespace; shared by the lanes: echoes its prefix
dav1d_host() {
  local tc=$REGRESS_LE_BUILD/toolchain v sha arch d nonet=""
  v=$(rg_pkgvar packages/multimedia/dav1d PKG_VERSION)
  sha=$(rg_pkgvar packages/multimedia/dav1d PKG_SHA256)
  [ -n "$v" ] && [ -n "$sha" ] || { echo "no version or hash of dav1d at $REGRESS_LE_REF" >&2; return 1; }
  arch=$(rg_source dav1d "dav1d-$v.tar.xz") || { echo "no dav1d-$v.tar.xz in REGRESS_SOURCES" >&2; return 1; }
  [ "$(sha256sum < "$arch" | cut -d' ' -f1)" = "$sha" ] || { echo "$arch: not the PKG_SHA256 of the recipe" >&2; return 1; }
  unshare -rn true 2> /dev/null && nonet="unshare -rn"
  d=$RG_SHARED/dav1d-${sha:0:12}
  rg_locked "dav1d-${sha:0:12}" bash -c '
    [ -f "$1/.regress-done" ] && exit 0
    rm -rf -- "$1" && mkdir -p "$1/src" && tar --no-same-owner -xJf "$2" -C "$1/src" --strip-components=1 || exit 1
    $5 "$3/bin/meson" setup "$1/build" "$1/src" --prefix="$1/prefix" --libdir=lib --buildtype=release \
      -Ddefault_library=static -Denable_asm=false -Denable_tools=false -Denable_tests=false -Denable_examples=false \
      -Denable_docs=false > "$1/setup.log" 2>&1 &&
    $5 "$3/bin/ninja" -C "$1/build" -j"$4" install > "$1/build.log" 2>&1 && rm -rf -- "$1/src" "$1/build" &&
    touch "$1/.regress-done"
  ' _ "$d" "$arch" "$tc" "$RG_JOBS" "$nonet" || { tail -n 20 "$d/setup.log" "$d/build.log" >&2; return 1; }
  echo "$d/prefix"
}
# (2.0) the FFmpeg of the tree (rg_ffmpeg: its recipe's archive and patches) that reads HEIF and AVIF and decodes
# their pictures: the HEIF demuxer, HEVC, AV1 by dav1d (dav1d_host, its prefix <prefix>); shared by the lanes: echoes
# its prefix
ff_heif() {
  # shellcheck disable=SC2086
  ( export PKG_CONFIG_PATH=$1/lib/pkgconfig
    rg_locked ff-heif rg_ffmpeg "$RG_SHARED/ff-heif" --disable-everything --enable-libdav1d \
      --enable-decoder=libdav1d,hevc --enable-parser=av1,hevc --enable-demuxer=mov --enable-protocol=file,pipe \
      --pkg-config-flags=--static --extra-ldflags=-L$1/lib ) > "$RG_SHARED/ff-heif.log" 2>&1 ||
    { cat "$RG_SHARED/ff-heif.log" >&2; return 1; }
  echo "$RG_SHARED/ff-heif/prefix"
}
# (2.0) the headers of libultrahdr's archive (its API and its internal ones: ultrahdr/gainmapmath.h has its arithmetic,
# which gainmapheif_test.cpp compares with), from the archive of its recipe; shared by the lanes: echoes the folder
uhdr_inc() {
  local v sha arch d
  v=$(rg_pkgvar packages/graphics/libultrahdr PKG_VERSION)
  sha=$(rg_pkgvar packages/graphics/libultrahdr PKG_SHA256)
  arch=$(rg_source libultrahdr "libultrahdr-$v.tar.gz") || { echo "no libultrahdr-$v.tar.gz in REGRESS_SOURCES" >&2; return 1; }
  [ "$(sha256sum < "$arch" | cut -d' ' -f1)" = "$sha" ] || { echo "$arch: not the PKG_SHA256 of the recipe" >&2; return 1; }
  d=$RG_SHARED/uhdr-inc-${sha:0:12}
  rg_locked "uhdr-inc-${sha:0:12}" bash -c '
    [ -f "$1/.regress-done" ] && exit 0
    rm -rf -- "$1" && mkdir -p "$1" &&
    tar --no-same-owner -xzf "$2" -C "$1" --strip-components=1 --wildcards "*/ultrahdr_api.h" "*/lib/include/*" &&
    touch "$1/.regress-done"' _ "$d" "$arch" || return 1
  echo "$d"
}
# (2.0) an AVIF or a HEIF photo with a gain map of ISO 21496-1: HdrGainMapHeif.cpp and GainMapMath.h with the photos
# of gainmapheif/inputs-gainmapheif.tsv (gainmapheif/gainmapheif_test.cpp), HdrPicture.cpp, CFFmpegImage and the
# build in the source (gainmapheif/gainmapheif_src.py), and their mutants
stage_gainmapheif() {
  DAV1D=$(dav1d_host) || rg_fail "dav1d of its recipe"
  FFH=$(ff_heif "$DAV1D") || rg_fail "the FFmpeg of the tree for HEIF and AVIF"
  UHDR=$(uhdr_host) || rg_fail "libultrahdr of its recipe"
  UHDRINC=$(uhdr_inc) || rg_fail "the headers of libultrahdr's archive"
  GMH_IN=$RG_W/in-gainmapheif
  rg_inputs "$H/gainmapheif/inputs-gainmapheif.tsv" "$GMH_IN" || rg_fail "the photos of gainmapheif/inputs-gainmapheif.tsv"
  check gainmapheif gainmapheif_src
  mutants gainmapheif gainmapheif_src
  mutants_clean
}
STAGES="$STAGES gainmapheif"
# (2.0) HDR as RGB at 12 bits from Kodi's own buffers of 16-bit components on amdgpu: the rule of DeepRgb.h, the
# 12-bit codes and the callers in the source (deeprgb/deeprgb_test.cpp), the probes of OwnScanout.cpp on llvmpipe
# (deeprgb/deeprgb_gl_test.cpp), and their mutants
stage_deeprgb() {
  check deeprgb deeprgb_gl
  mutants deeprgb deeprgb_gl
  mutants_clean
}
STAGES="$STAGES deeprgb"

# (2.0) the picture profiles: their rules (profiles/profiles_test.cpp), the source (profiles/profiles_src.py), the
# handling namesakes in manual selection (profiles/chosen_test.cpp, profiles/chosen_src.py, profiles/chosen.tsv),
# both lists across account switches
# (profiles/filmfiles_test.cpp), editor ownership across dialogs and imports (profiles/editor_test.cpp),
# and their mutants
stage_profiles() {
  check profiles profiles_src chosen chosen_src filmfiles profilevideo profileundo profileeditor
  mutants profiles profiles_src chosen chosen_src filmfiles profilevideo profileundo profileeditor
  mutants_clean
}
STAGES="$STAGES profiles"

# (2.0) the video analyser: its arithmetic (scopes/scopes_test.cpp), its engine on llvmpipe (scopes/scopes_gl_test.cpp),
# the source (scopes/scopes_src.py); the picture profiles in a file (scopes/profilesio_test.cpp); and their mutants
stage_scopes() {
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  # Exercise the controls and the plotting thread without starting Kodi or using a display.
  check scopes scopes_gl scopes_src profilesio scopeactions scopepercentiles scopedrawer scopesdr
  mutants scopes scopes_gl scopes_src profilesio scopeactions scopepercentiles scopedrawer scopesdr
  mutants_clean
}
STAGES="$STAGES scopes"

# (2.0) the playback summary for skins: when it is published and emptied (summary/summary_test.cpp), the source
# (summary/summary_src.py), and their mutants
stage_summary() {
  check summary summary_src
  mutants summary summary_src
  mutants_clean
}
STAGES="$STAGES summary"

# (3.0) the playback page of the player information (playpage/playpage_test.cpp), the source
# (playpage/playpage_src.py), and their mutants
stage_playpage() {
  check playpage playpage_src
  mutants playpage playpage_src
  mutants_clean
}
STAGES="$STAGES playpage"

# (3.1) what the picture engine says that it does with a video, and why (enginenow/enginenow_test.cpp), the source
# (enginenow/enginenow_src.py), and their mutants
stage_enginenow() {
  check enginenow enginenow_src
  mutants enginenow enginenow_src
}
STAGES="$STAGES enginenow"

# (2.0) Dolby Vision through a DisplayPort to HDMI converter or a passive dual-mode adaptor (issue #57):
# DVConverter.h and DVDualMode.h (output/dvconverter_test.cpp); what the display declares for skins and the test of
# a converter, in the source (output/declares_src.py); and their mutants
stage_converter() {
  # Test the converter dialog, SDR menus and per-picture processing with their negative controls.
  check dvconverter converter_paths converter_precision declares_src display
  mutants dvconverter converter_paths converter_precision declares_src
  mutants_clean
}
STAGES="$STAGES converter"

# (3.0) native Dolby Vision at 1920x1080 (videoscreen.hadesdv1080): output/dvraster_test.cpp and output/dv1080_src.py,
# and their mutants (its trial: output/converter_flow_test.cpp, in the stage before)
stage_dv1080() {
  check dvraster dv1080_src
  mutants dvraster dv1080_src
  mutants_clean
}
STAGES="$STAGES dv1080"

# (3.0) HDR10+ over DisplayPort on Intel graphics (videoscreen.hadeshdr10plusdp), in the source
# (output/hdr10plusdp_src.py), and its mutants
stage_hdr10plusdp() {
  check hdr10plusdp_src
  mutants hdr10plusdp_src
  mutants_clean
}
STAGES="$STAGES hdr10plusdp"

# (3.0) Dolby Vision tried on a display of an unknown block (videoscreen.hadesdvtrydisplay), in the source
# (output/dvtrydisplay_src.py), and its mutants
stage_dvtrydisplay() {
  check dvtrydisplay_src
  mutants dvtrydisplay_src
  mutants_clean
}
STAGES="$STAGES dvtrydisplay"

# (3.0) native Dolby Vision of the 3D films that play in 2D (videoscreen.hadesdvprofile20), in the source
# (output/dvprofile20_src.py), and what the decoder makes of a stream whose RPUs are missing, whose base layer may be no
# picture by itself (output/dvrpu_test.cpp), and their mutants
stage_dvprofile20() {
  check dvprofile20_src dvrpu
  mutants dvprofile20_src dvrpu
  mutants_clean
}
STAGES="$STAGES dvprofile20"

# (2.0) "Ask the TV to show the whole picture" on NVIDIA: AviUnderscan.h (output/aviunderscan_test.cpp); the setting
# and its look from PresentRender() in the source (output/aviunderscan_src.py); and their mutants
stage_underscan() {
  check aviunderscan_test aviunderscan_src
  mutants aviunderscan_test aviunderscan_src
  mutants_clean
}
STAGES="$STAGES underscan"

# (3.1) modes with shorter lines, for an adapter from DisplayPort to HDMI that scrambles 24, 25 and 50 Hz: ShorterLines.h
# (output/shorterlines_test.cpp); the setting and the commit that carries them in the source (output/shorterlines_src.py);
# and their mutants
stage_shorterlines() {
  check shorterlines_test shorterlines_src
  mutants shorterlines_test shorterlines_src
  mutants_clean
}
STAGES="$STAGES shorterlines"

# (3.1) the slot of the HDR metadata over HDMI on Intel: HdrSlot.h (output/hdrslot_test.cpp); the setting, its look from
# PresentRender() and the parameter of the driver in the source (output/hdrslot_src.py); and their mutants
stage_hdrslot() {
  check hdrslot_test hdrslot_src
  mutants hdrslot_test hdrslot_src
  mutants_clean
}
STAGES="$STAGES hdrslot"

# (2.0) "HDR10 for the menus": Hdr10Menus.h (output/hdr10menus_test.cpp); the setting and its hooks in the window
# system in the source (output/hdr10menus_src.py); and their mutants
stage_hdr10menus() {
  check hdr10menus_test hdr10menus_src
  mutants hdr10menus_test hdr10menus_src
  mutants_clean
}
STAGES="$STAGES hdr10menus"

# (3.0) an SDR video sent in HDR10: SdrAsHdr10.h (output/sdrashdr10_test.cpp); what the window system decides and draws
# (output/sdrashdr10_gl.py); the setting, the renderer and the strings in the source (output/sdrashdr10_src.py); and
# their mutants
stage_sdrashdr10() {
  check sdrashdr10_test sdrashdr10_gl sdrashdr10_src
  mutants sdrashdr10_test sdrashdr10_gl sdrashdr10_src
  mutants_clean
}
STAGES="$STAGES sdrashdr10"

# (2.0) the EDID of a display with Dolby Vision, away for a moment as a video starts: EdidReturn.h
# (output/edidreturn_test.cpp); the wait in DVNewVideo() in the source (output/edidreturn_src.py); and their mutants
stage_edidreturn() {
  check edidreturn_test edidreturn_src
  mutants edidreturn_test edidreturn_src
  mutants_clean
}
STAGES="$STAGES edidreturn"

# (2.0) HDR in YCbCr also through a DisplayPort to HDMI converter: DVBRIDGE::LINK::Hdr420Value()
# (output/dp420_test.cpp); where Kodi sets it, the setting and its strings in the source (output/dp420_src.py); and
# their mutants
stage_dp420() {
  check dp420_test dp420_src
  mutants dp420_test dp420_src
  mutants_clean
}
STAGES="$STAGES dp420"

# (2.0) HDR at 8 bits on an Intel link, dithered by Kodi: LinkDither.h (output/linkdither_test.cpp); where the window
# system decides it and the renderer follows it, in the source (output/linkdither_src.py); and their mutants
stage_linkdither() {
  check linkdither_test linkdither_src
  mutants linkdither_test linkdither_src
  mutants_clean
}
STAGES="$STAGES linkdither"

# (2.0) the infos read on other threads with the frame move guard held, in the source (guiinfo/guiinfo_src.py)
stage_guiinfo() {
  local tree result rc=0 log=$RG_W/logs/dialog-requests.log
  check guiinfo_src item_publication item_publication-tsan
  mutants guiinfo_src
  mutants_clean

  tree=$(kodi) || rg_fail "Kodi source for the GUI checks"
  rg_log "$log" $RG_PY "$H/guiinfo/dialog_requests_test.py" "$tree"
  result=$(rg_pass "$log" '^PASS 35 dialog checks including overlapping selections$' '^FAIL( |URES [1-9])')
  rg_item dialog-requests "$(rg_say "$result")" "$(rg_rest "$result")"
  [ "$(rg_say "$result")" = PASSED ] || rc=1
  check_probe "$tree" guiinfo/window_controls_test.py \
    'Window controls: 2 delivery modes, 6 lifetimes, 2 reloads' \
    'Window guests: a skin loaded again, an add-on that ends and a window that goes' || rc=1
  check_probe "$tree" guiinfo/control_guards_test.py \
    'Control accesses outside the GUI guard: 0 of 20000' || rc=1
  check_probe "$tree" guiinfo/directory_announcer_test.py \
    'Directory subscribers: 4 removed, 20 announcements, 0 type changes' || rc=1
  check_probe "$tree" guiinfo/display_confirmation_test.py \
    'PASS nested, independent thread, 16 monitor, 12 mode, reverts' || rc=1
  check_probe "$tree" guiinfo/frame_snapshot_test.py \
    'samples [0-9a-f]{64} code bytes [1-9][0-9]*' \
    'PASS 524288 timestamps including wraparound and skipped refreshes' || rc=1
  check_probe "$tree" guiinfo/libinput_wake_test.py \
    'PASS wake fd 1, 64 ordered transitions, 4097 events, no power locks on input' \
    'PASS wake fd 0, 64 ordered transitions, 4097 events, no power locks on input' || rc=1
  check_probe "$tree" guiinfo/keyboard_layout_test.py \
    'PASS keyboard layout, 3 XKB failures, veto, held key, 4096 changes' || rc=1
  # (3.1.1) the power button that a laptop has beside other keys is left to logind
  check_probe "$tree" guiinfo/power_button_test.py \
    'PASS power button of a laptop: 3 kinds of device, 5 keys, 7 errors noticed' || rc=1
  check_probe "$tree" guiinfo/key_stroke_test.py \
    'PASS key release, repeats, remapping, hold, suspend and two devices' || rc=1
  check_probe "$tree" guiinfo/pvr_wake_test.py \
    'PASS no client, active client, power transitions, concurrent stop and wake' || rc=1
  # (3.0) the art and the streams of a video that plays, looked for away from the application's thread
  check_probe "$tree" guiinfo/video_look_test.py \
    'PASS 26 checks of the look for what a video lacks' 'PASS 13 of 13 broken copies fail' || rc=1
  return "$rc"
}
STAGES="$STAGES guiinfo"

# (2.0) the cache of a video read over the network in several places (issue #51): its memory shared among four zones
# (filecache, filecache_src), its zones filled by turns (cacheturns), and the whole of it in real time against a
# source with latency (netcache, alone: it is timed), with their mutants
# Mutants run concurrently in separate directories. Each process compiles at
# most one unit at a time. Keep the order and the options of the original link.
file_test() (
  local name=$1 x=$2 out=$3 src var
  local -a cc=() opts=() files objs=()
  if [ -n "${REGRESS_FILE_CACHE:-}" ]; then
    cc=("${REGRESS_LE_BUILD:?}/toolchain/bin/ccache")
    [ -x "${cc[0]}" ] && cd "$out" && ln -sT "$x" xbmc || return 1
    echo "$x" > inputs || return 1
    x=xbmc
    for var in "${!CCACHE_@}"; do unset "$var" || return 1; done
    export CCACHE_BASEDIR=$PWD CCACHE_DIR=$REGRESS_FILE_CACHE/objects CCACHE_CONFIGPATH=/dev/null
    export CCACHE_NODIRECT=1 CCACHE_COMPILERCHECK=content CCACHE_MAXSIZE=1G
  fi
  opts=(-fno-sanitize-recover=all -DTARGET_POSIX -DTARGET_LINUX -I "$H/fix/cachestubs" -I "$x" -I "$x/platform/posix")
  files=("$x/filesystem/CacheStrategy.cpp" "$x/filesystem/CircularCache.cpp" "$x/filesystem/IFile.cpp"
         "$x/threads/Event.cpp" "$x/platform/posix/threads/RecursiveMutex.cpp" "$H/fix/${name}_test.cpp")
  if [ ${#cc[@]} = 0 ]; then
    $CXX $SAN "${opts[@]}" "${files[@]}" -pthread -o "$out/t"
    return
  fi
  for src in "${files[@]}"; do
    "${cc[@]}" $CXX $SAN "${opts[@]}" -pthread "-fdebug-prefix-map=$PWD=." -c "$src" -o "${src##*/}.o" || return 1
    objs+=("${src##*/}.o")
  done
  $CXX $SAN -pthread "${objs[@]}" -o t
)
file_cache_init() {
  unset REGRESS_FILE_CACHE
  if [ "${REGRESS_FILE_CCACHE:-0}" = 1 ]; then
    REGRESS_FILE_CACHE=$(mktemp -d "$RG_W/tmp/files.XXXXXXXX") || rg_fail "file cache tests"
  fi
}
stage_cache() {
  file_cache_init
  check filecache filecache_src cacheturns fileopen credentials credentials_src httpaddress onecon_src \
    knownredirect knownredirect_src
  check netcache
  mutants filecache filecache_src cacheturns netcache fileopen credentials credentials_src httpaddress onecon_src \
    knownredirect knownredirect_src
  mutants_clean
}
STAGES="$STAGES cache"

# (2.0) a disc image that an address of the internet led to, opened by the stream factory as one on a disk
# (fix/discimage_src_check.py), and UDF volumes retired before the application log closes
# (fix/udf_lifetime_test.cpp), and a return to an SMB video folder (fix/video_share_test.cpp)
stage_discimage() {
  check discimage_src udf-lifetime udf-lifetime-tsan video-share
  mutants discimage_src udf-lifetime video-share
  mutants_clean
}
STAGES="$STAGES discimage"

# (2.0) the images of the GUI that are not cached, fetched by jobs of their own: Kodi's own TestJobManager.cpp and
# jobs/largetexture_test.cpp, each with address and undefined and with thread sanitizers, and their mutants (their
# threads wait for each other: one at a time, as the heavy ones)
eval "heavy_before_jobs() $(declare -f heavy | tail -n +2)"
heavy() { case $1 in jobmanager*|largetexture*|cleaner*) return 0 ;; *) heavy_before_jobs "$1" ;; esac; }
stage_jobs() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  export GT FMT
  unset REGRESS_JOBS_CACHE
  if [ "${REGRESS_JOBS_CCACHE:-0}" = 1 ]; then
    REGRESS_JOBS_CACHE=$(mktemp -d "$RG_W/tmp/jobs.XXXXXXXX") || rg_fail "job manager cache"
    export REGRESS_JOBS_CACHE RG_JOBS
  fi
  local -a positive=(jobmanager jobmanager-tsan largetexture largetexture-tsan cleaner cleaner-tsan stopsteps stopsteps-tsan videoupdates)
  local -a negative=(jobmanager largetexture cleaner stopsteps videoupdates)
  queued_checks "${REGRESS_JOBS_CCACHE:-0}"
  mutants_clean
}
STAGES="$STAGES jobs"

# (2.0) what an update took away and Hades keeps, in the source (fix/kept_src.py), with its mutants
stage_kept() {
  check kept_src
  mutants kept_src
  mutants_clean
}
STAGES="$STAGES kept"

# (2.0, issue #63) the zoom to the active area of a Dolby Vision video: Kodi's TestActiveAreaZoom.cpp with the bridge's
# reading of the level 5 block, and video/activearea3d_test.cpp, and their mutants
stage_activearea() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  export GT FFB
  check activearea
  mutants activearea
  mutants_clean
}
STAGES="$STAGES activearea"

# (2.0) the languages: the translations that the build brings over Kodi's language add-ons, which fill what an
# add-on leaves untranslated and only with a translation made from the English of the build (system/language-overlay,
# LocalizeStrings.cpp), and the strings of Hades read from Estuary whatever the skin (GUIUtils.cpp), with Kodi's own
# files (lang/overlay_test.cpp); and in the source the folder installed and read, and every file of it against the
# English of the tree (lang/lang_src_check.py, which first shows each fault found on entries made up for it). (3.0)
# And what the interface calls the language of a film's sound and subtitles (system/language-names), in what plays, in
# the lists and in the settings (lang/names_test.cpp)
stage_lang() {
  check lang-overlay lang-names lang-tags lang-src
  mutants lang-overlay lang-names lang-tags lang-src
  mutants_clean
}
STAGES="$STAGES lang"

# (2.0) Kodi's logind client when logind stops and starts again (LogindUPowerSyscall.cpp): logind/logind_test.cpp
# with the client of the tree on a bus of its own (logind/run-logind.sh: a dbus-daemon, and logind/fake_logind.py, a
# logind and a systemd of test, which the test stops and starts), and its mutants
logind_build() { # <tree> <dir>
  local X=$1/xbmc D=$2 S=$H/logind s=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr f u
  [ -f "$s/include/dbus-1.0/dbus/dbus.h" ] || { echo "no D-Bus headers in $s"; return 1; }
  f="-I $S/stub -I $X -I $X/platform/linux -isystem $s/include/dbus-1.0 -isystem $s/lib/dbus-1.0/include"
  # shellcheck disable=SC2086
  $CXX ${WERR:-} $SAN $f -c $S/logind_test.cpp -o $D/test.o &&
    $CXX ${WERR:-} $SAN $f -c $X/platform/linux/powermanagement/LogindUPowerSyscall.cpp -o $D/logind.o || return 1
  # (Kodi's D-Bus helpers and CVariant as they are: their unused parameters are Kodi's own)
  for u in platform/linux/DBusMessage platform/linux/DBusUtil utils/Variant; do
    # shellcheck disable=SC2086
    $CXX -Wno-unused-parameter $SAN $f -c $X/$u.cpp -o $D/${u##*/}.o || return 1
  done
  $CXX $SAN $D/test.o $D/logind.o $D/DBusMessage.o $D/DBusUtil.o $D/Variant.o -l:libdbus-1.so.3 -o $D/t
}
eval "build_before_logind() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    logind) mkdir -p "$3" && logind_build "$2" "$3" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_logind "$@" ;;
  esac
}
eval "run_before_logind() $(declare -f run | tail -n +2)"
run() { case $1 in logind) bash $H/logind/run-logind.sh "$3" ;; *) run_before_logind "$@" ;; esac; }
stage_logind() {
  check logind
  mutants logind
  mutants_clean
}
STAGES="$STAGES logind"

# (2.0) "Lip sync when sound uses another output" (utils/LipSync.h): the latencies that a display declares in its
# EDID, read from EDIDs written byte by byte and from seven real ones (four that declare them, three that do not), and
# the choice for each kind of output (lipsync/lipsync_test.cpp); where Kodi takes it, in the source
# (lipsync/lipsync_src.py); and their mutants
eval "build_before_lipsync() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    lipsync) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" $H/lipsync/lipsync_test.cpp -o "$3/t" \
               > "$3/build.log" 2>&1 < /dev/null ;;
    lipsync-src) mkdir -p "$3" && cp $H/lipsync/lipsync_src.py "$3/t" ;;
    *) build_before_lipsync "$@" ;;
  esac
}
eval "run_before_lipsync() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    lipsync) "$3/t" $IN/edid/latency-denon-don0047.bin=180 $IN/edid/latency-philips-phl01ea.bin=80 \
               $IN/edid/latency-vizio-viz1033.bin=0 $IN/edid/latency-vizio-viz1040.bin=180 \
               $IN/edid/lg-c5-direct.bin=-1 $IN/edid/receiver-denon.bin=-1 $IN/edid/receiver-pioneer.bin=-1 ;;
    lipsync-src) $RG_PY "$3/t" "$2" ;;
    *) run_before_lipsync "$@" ;;
  esac
}
stage_lipsync() {
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  check lipsync lipsync-src
  mutants lipsync lipsync-src
  mutants_clean
}
STAGES="$STAGES lipsync"

# For each crop check all eight paths. Retaining a wrong sampling step and
# leaving the last sample unwritten break the same three pictures for different reasons.
crop_result() {
  local log=$1 test=$2 want=$3 name=$4 count final
  case "$test" in
    crop_src) count=8; final="CROP-SRC 8 cases, $want failed" ;;
    crop_gl) count=17; final="CROP-GL 17 cases, 8 paths each, $want failed" ;;
    *) echo "FAILED unknown crop test"; return ;;
  esac
  if ! LC_ALL=C awk -v name="$name" -v count="$count" '
    /^detail / {
      if (NF!=13 || count!=17 || $3!~/^(4|6)$/ || $4!~/^(8|10)$/ || $5!~/^[01]$/ ||
          seen[$3,$4,$5,$6]++ || $7!~/^drawn=[1-9][0-9]*x[1-9][0-9]*$/ ||
          $8!~/^guard=[0-9]+\/[0-9]+$/ || $9!~/^border=[0-9]+\/[0-9]+$/ ||
          $11!~/^missing=[0-9]+$/ || $12!~/^phase=[0-9]+$/ || $10!="interior=0" || $13!="reuse=1") bad=1
      ++rows[$6]
      ++details
      guard=($8!="guard=0/0"); border=($9!="border=0/0")
      missing=($11!="missing=0"); phase=($12!="phase=0")
      if ($2=="ok") {
        if (guard || border || missing || phase) bad=1
      } else if ($2=="FAIL") {
        ++rejected[$6]
        if (name=="bounds-four" || name=="bounds-six") {
          if ($3!=(name=="bounds-four" ? 4 : 6) || !guard || !border || missing || phase) bad=1
        } else if (name=="bounds-round") {
          if (!missing || !guard || border) bad=1
        } else if (name=="bounds-phase") {
          if (!phase || missing || guard || border) bad=1
        } else if (name=="bounds-narrow") {
          if (!border || guard || missing || phase) bad=1
        } else bad=1
      } else bad=1
    }
    /^(ok|FAIL): / {
      label=$0; sub(/^[^ ]+ [^ ]+ /, "", label)
      ++n
      if ($2!=n || labels[label]++) bad=1
      loss=(name=="bounds-four" || name=="bounds-six" ? 4 : 8)
      if (count==17 && (rows[label]!=8 || rejected[label]+0!=($1=="ok:" ? 0 : loss))) bad=1
    }
    END {exit (bad || n!=count || details+0!=(count==17 ? 136 : 0))}
  ' "$log"; then
    echo "FAILED crop coverage or rejection cause for $name"
    return
  fi
  rg_exact_checks "$log" "$count" "$want" "$final" "$H/repeat/crop.tsv" "$name"
}

# (3.0) Check the last row and column of the part of the picture drawn by the first pass.
# (2.0) A picture of the two passes of Kodi's GLES renderer shown again with nothing changed, copied from its last
# showing (RepeatedPictureGLES.h): each presentation against the same one drawn again, byte for byte, with Kodi's
# scaler of the tree (Lanczos3, its kernel and its dither) on the software GPU, in each cadence and after each change,
# and what is copied and kept (repeat/repeat_gl_test.cpp); the time of each, 1920x1080 into 3840x2160, drawn again and
# copied (the same test, "bench"); where CLinuxRendererGLES takes it, in the source (repeat/repeat_src.py); and their
# mutants (the test of the GPU one at a time)
eval "build_before_repeat() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    repeat_gl|repeat_bench|crop_gl)
      local sample=repeat_gl
      if [ "$1" = crop_gl ]; then sample=crop_gl; fi
      mkdir -p "$3" && gles=$(glesinc) && $CXX ${WERR:-} -Wshadow $SAN -DHAS_GLES=3 -DFMT_HEADER_ONLY -isystem "$FMT" \
        -I $H/stereo/glstub -I "$2/xbmc" -I "$2/xbmc/cores/VideoPlayer/VideoRenderers" -isystem "$gles" \
        $H/repeat/${sample}_test.cpp "$2/xbmc/cores/VideoPlayer/VideoRenderers/VideoShaders/ConvolutionKernels.cpp" \
        /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 -o "$3/t" \
        > "$3/build.log" 2>&1 < /dev/null ;;
    repeat_src|crop_src) mkdir -p "$3" && cp "$H/repeat/$1.py" "$3/t" ;;
    *) build_before_repeat "$@" ;;
  esac
}
eval "run_before_repeat() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    repeat_gl) env $RG_GPU_ENV timeout 600 "$3/t" "$2" ;;
    repeat_bench) env $RG_GPU_ENV timeout 900 "$3/t" "$2" bench ;;
    repeat_src|crop_src) $RG_PY "$3/t" "$2" ;;
    crop_gl) env $RG_GPU_ENV timeout 90 "$3/t" "$2" ;;
    *) run_before_repeat "$@" ;;
  esac
}
eval "heavy_before_repeat() $(declare -f heavy | tail -n +2)"
heavy() { case $1 in repeat_gl|repeat_bench|crop_gl) return 0 ;; *) heavy_before_repeat "$1" ;; esac; }
stage_repeat() {
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  check repeat_gl repeat_src repeat_bench crop_src crop_gl
  grep -a '^BENCH ' $RG_W/logs/repeat_bench.log || true
  mutants repeat_gl repeat_src crop_src crop_gl
  mutants_clean
}
STAGES="$STAGES repeat"

# (2.0) The frame rate that Kodi takes for interlaced video, and the refresh rate it then asks for, from real files
# read as CDVDDemuxFFmpeg reads them, with an FFmpeg of the LibreELEC tree that has every decoder, demuxer, parser and
# filter of bitstreams, as the image's: each file played with the rule of the rate before interlaced H.264 and MPEG-2
# of a transport stream were looked at and with the tree's, and the rules of BlurayVc1Rate.h for each codec, container
# and field order (m9/m9rate_test.cpp: the rates it must give in m9/m9_expect.h); its inputs, kept apart, in
# inputs-m9.tsv; the steps of the tree that the test follows, in the source (m9/m9_src.py); and their mutants
RG_FF_M9="--disable-programs --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample
  --disable-encoders --disable-muxers --enable-muxer=matroska,mpegts --disable-hwaccels --disable-devices --disable-protocols
  --enable-protocol=file --enable-gpl --enable-version3"
ff_m9() { # echoes the prefix
  # shellcheck disable=SC2086
  rg_locked ff-m9 rg_ffmpeg "$RG_SHARED/ff-m9" $RG_FF_M9 > "$RG_SHARED/ff-m9.log" 2>&1 \
    || { cat "$RG_SHARED/ff-m9.log" >&2; return 1; }
  echo "$RG_SHARED/ff-m9/prefix"
}
inputs_m9() {
  rg_inputs "$H/inputs-m9.tsv" "$IN/m9" > "$RG_W/logs/inputs-m9.log" 2>&1
  local e=$?
  cat "$RG_W/logs/inputs-m9.log"
  return $e
}
eval "build_before_m9() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    m9rate) mkdir -p "$3" && { $RG_PY $H/m9/m9_kodi.py "$2" "$3/m9_kodi.h" &&
              $CXX ${WERR:-} -Wshadow $SAN -I "$3" -I $H/m9 -I "$2/xbmc" -isystem "$FFM9/include" $H/m9/m9rate_test.cpp \
                "$FFM9/lib/libavformat.a" "$FFM9/lib/libavcodec.a" "$FFM9/lib/libavutil.a" -lm -pthread -o "$3/t"; } \
              > "$3/build.log" 2>&1 < /dev/null ;;
    m9_src) mkdir -p "$3" && cp $H/m9/m9_src.py "$3/t" ;;
    *) build_before_m9 "$@" ;;
  esac
}
eval "run_before_m9() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    m9rate) rg_fresh "$3/made" && timeout 900 "$3/t" "$IN/m9" "$3/made" $(awk -F'\t' '$1 !~ /^#/ && NF >= 3 {print $3}' $H/inputs-m9.tsv) ;;
    m9_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_m9 "$@" ;;
  esac
}
stage_m9() {
  inputs_m9 || rg_fail "an input of inputs-m9.tsv is missing"
  FFM9=$(ff_m9) || rg_fail "the FFmpeg of m9rate_test not built"
  check m9rate m9_src
  grep -a -e '^FILE ' -e '^  before: ' -e '^  now: ' $RG_W/logs/m9rate.log || true
  mutants m9rate m9_src
  mutants_clean
}
STAGES="$STAGES m9"

# (2.0) "Try 48 Hz on this display" (expert, off): windowing/Mode48.h against the 48 Hz timings of the tables of CTA-861
# of Linux (mode48/mode48_test.cpp); Kodi's choice of the tree for each display of inputs-kodi-host.tsv and for the
# synthetic ones that mode48/kernel_modes.py writes, with the modes that Linux gives Kodi of each EDID: with the setting
# off, from the start and after every mode that it makes was made, each choice and its log as those of the code before
# the setting (mode48/prep.py takes it out of the tree, built once for the stage), and on, as its rules give, with the
# question (mode48/mode48_choice.cpp, mode48/choice.sh); where Kodi takes it, in the source (mode48/mode48_src.py); and
# their mutants (among them, one for each other place that walks the modes)
mode48_kernel() { # the tables of Linux and the modes of each EDID, into $RG_W/mode48-k
  local lx args
  lx=$(ls -d "$REGRESS_LE_BUILD"/build/linux-[0-9]* 2> /dev/null | sort | tail -n 1)
  [ -f "$lx/drivers/gpu/drm/drm_edid.c" ] || { echo "no Linux source in $REGRESS_LE_BUILD"; return 1; }
  args=$(awk -F'\t' -v d="$IN" '$1 !~ /^#/ && $3 ~ /^edid\// {n = $3; sub(/^edid\//, "", n); sub(/\.bin$/, "", n)
    printf "%s=%s/%s ", n, d, $3}' $H/inputs-kodi-host.tsv)
  rg_fresh "$RG_W/mode48-k"
  # shellcheck disable=SC2086
  $RG_PY $H/mode48/kernel_modes.py "$lx" "$RG_W/mode48-k" $args
}
# Compile the actual preprocessed sources in each test directory. Only compiler
# output for identical inputs is reused. Never share a test executable or a verdict.
mode48_objects() (
  local cc=$REGRESS_LE_BUILD/toolchain/bin/ccache slot var src
  local -a sources=("$H/mode48/mode48_choice.cpp" Resolution.cpp extracted.cpp) objects=()
  [ "$1" != now ] || sources+=(Mode48Trial.cpp)
  [ -x "$cc" ] && cd "$3/$1" && ln -sT "$2/xbmc" xbmc || exit 1
  # Three slots for the larger translation units. A sleeping runner takes none.
  while :; do
    for slot in 1 2 3; do
      exec 8>"$mode48_cache/slot.$slot" || exit 1
      flock -n -E 75 8 && break 2
      [ "$?" = 75 ] || exit 1
    done
    sleep 0.2 || exit 1
  done
  for var in "${!CCACHE_@}"; do unset "$var" || exit 1; done
  export CCACHE_BASEDIR=$PWD CCACHE_DIR=$mode48_cache/objects CCACHE_CONFIGPATH=/dev/null CCACHE_MAXSIZE=1G
  export CCACHE_NODIRECT=1 CCACHE_COMPILERCHECK=content
  printf '%s\n' "$2" "$PWD" > inputs || exit 1
  for src in "${sources[@]}"; do
    "$cc" $CXX $san $def -DHAVE_DVBRIDGE -DFMT_HEADER_ONLY -isystem "$FMT" -I inc -I . -I "$H/mode48" \
      -I "$RG_W/mode48-k" -I xbmc "-fdebug-prefix-map=$PWD=." -c "$src" -o "${src##*/}.o" || exit 1
    objects+=("${src##*/}.o")
  done
  $CXX $san "${objects[@]}" -o t
)
mode48_build() { # <before|now> <tree> <dir>: Kodi's choice, of the code before the setting or of the tree
  local def="" extra="" san=$SAN
  [ "$1" = now ] && { def=-DMODE48_NOW; extra=$3/now/Mode48Trial.cpp; }
  # (3.0: a broken copy only has to fail, which it does twelve times sooner without the sanitizers)
  [ "$2" = "$KT" ] || san=-O2
  # (the code of the tree is built as Kodi's is, without -Werror; the test's own files have no warning)
  $RG_PY "$H/mode48/prep.py" "$2" "$3/$1" "$1" || return 1
  if [ -n "$mode48_cache" ]; then mode48_objects "$@"; return; fi
  $CXX $san $def -DHAVE_DVBRIDGE -DFMT_HEADER_ONLY -isystem "$FMT" -I "$3/$1/inc" -I "$3/$1" -I $H/mode48 \
      -I "$RG_W/mode48-k" -I "$2/xbmc" $H/mode48/mode48_choice.cpp "$3/$1/Resolution.cpp" "$3/$1/extracted.cpp" \
      $extra -o "$3/$1/t"
}
eval "build_before_mode48() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    mode48) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" -I "$RG_W/mode48-k" $H/mode48/mode48_test.cpp \
              -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    mode48_choice) mkdir -p "$3" && mode48_build now "$2" "$3" > "$3/build.log" 2>&1 < /dev/null ;;
    mode48_src) mkdir -p "$3" && cp $H/mode48/mode48_src.py "$3/t" ;;
    *) build_before_mode48 "$@" ;;
  esac
}
eval "run_before_mode48() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    mode48) "$3/t" ;;
    mode48_choice)
      local workers=1 first=
      if [ "$2" = "$KT" ]; then workers=$RG_JOBS; else first=${first_choice:?}; fi
      timeout 3600 bash "$H/mode48/choice.sh" "$RG_W/mode48-before/before.txt" "$3/now" "$2" "$workers" "$first" ;;
    mode48_src) $RG_PY "$3/t" "$2" $H/mode48/mode48_choice.cpp ;;
    *) run_before_mode48 "$@" ;;
  esac
}
mode48_reference() {
  { mode48_build before "$KT" "$RG_W/mode48-before" &&
    "$RG_W/mode48-before/before/t" "$KT" off "$RG_W/mode48-before/before.txt"; } > "$RG_W/logs/mode48-before.log" 2>&1
}
stage_mode48() {
  inputs || rg_fail "an input of inputs-kodi-host.tsv is missing"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  mode48_kernel > "$RG_W/logs/mode48-kernel.log" 2>&1 ||
    rg_fail "the modes of Linux: $(tail -n 1 "$RG_W/logs/mode48-kernel.log" | cut -c1-160)"
  local mode48_cache=
  if [ "${REGRESS_MODE48_CCACHE:-0}" = 1 ]; then
    mode48_cache=$(mktemp -d "$RG_W/tmp/mode48.XXXXXXXX") || rg_fail "mode cache"
  fi
  rg_fresh "$RG_W/mode48-before"
  if [ -n "$mode48_cache" ] && [ "$RG_JOBS" -ge 2 ]; then
    # The two compilations are independent. Wait for the reference before
    # starting any comparisons, even when the new build finished first.
    local pid bad=0 d=$RG_W/t/mode48_choice
    mode48_reference &
    pid=$!
    check mode48 mode48_src
    rg_fresh "$d" && WERR=-Werror build mode48_choice "$KT" "$d" || bad=1
    wait "$pid" || rg_fail "the choices of the code before the setting"
    [ "$bad" = 0 ] || rg_fail "the choice test did not build"
    check_built mode48_choice "$d" "$RG_W/logs/mode48_choice.log"
  else
    mode48_reference ||
      rg_fail "the choices of the code before the setting: $(grep -a -m1 -E 'error|FAIL' "$RG_W/logs/mode48-before.log" | cut -c1-160)"
    check mode48 mode48_src mode48_choice
  fi
  grep -a -e '^off' -e '^on-' -e '^flow' -e '^PASSED' $RG_W/logs/mode48_choice.log || true
  mutants mode48 mode48_src mode48_choice
  mutants_clean
}
STAGES="$STAGES mode48"

# (2.0) what the debug log writes of a request, and the options of an address kept for that address: utils/LogPrivacy.h
# and filesystem/OptionHeaders.h (netprivacy/netprivacy_test.cpp); where CCurlFile, CDVDDemuxFFmpeg and CWebServer take
# them, in the source (netprivacy/netprivacy_src.py); Kodi's user agent, in full or minimal as the user chose it
# (utils/UserAgent.h in netprivacy_test.cpp, its readers and its setting in netprivacy_src.py); (3.0) the addresses in
# any line of the log, without their keys (utils/LogAddress.h and CHttpSourceMemory::ShortForLog() in
# netprivacy/logaddress_test.cpp); and their mutants
eval "build_before_netprivacy() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    netprivacy) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$2/xbmc" \
                  $H/netprivacy/netprivacy_test.cpp -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    logaddress) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$H/fix/credstubs" \
                  -I "$H/fix/netstubs" -I "$2/xbmc" "$2/xbmc/filesystem/HttpSourceMemory.cpp" \
                  "$H/netprivacy/logaddress_test.cpp" -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    netprivacy_src) mkdir -p "$3" && cp $H/netprivacy/netprivacy_src.py "$3/t" ;;
    ptroom_src) mkdir -p "$3" && cp $H/audio/ptroom_src_check.py "$3/t" ;;
    *) build_before_netprivacy "$@" ;;
  esac
}
eval "run_before_netprivacy() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    netprivacy) "$3/t" ;;
    logaddress) "$3/t" "$2" "$H/../../../packages" ;;
    netprivacy_src|ptroom_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_netprivacy "$@" ;;
  esac
}
eval "pass_re_before_netprivacy() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    netprivacy|logaddress) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    netprivacy_src) echo '^NETPRIVACY-SRC PASSED$' ;;
    ptroom_src) echo '^PTROOM-SRC PASSED$' ;;
    *) pass_re_before_netprivacy "$@" ;;
  esac
}
eval "fail_re_before_netprivacy() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in netprivacy|logaddress) echo '^FAIL: ' ;; *) fail_re_before_netprivacy "$@" ;; esac; }
stage_netprivacy() {
  check netprivacy netprivacy_src logaddress
  mutants netprivacy netprivacy_src logaddress
  mutants_clean
}
STAGES="$STAGES netprivacy"

# (2.0) the passthrough audio codec copies only where its buffer has room, in the source (audio/ptroom_src_check.py),
# with its mutants
stage_ptroom() {
  check ptroom_src
  mutants ptroom_src
  mutants_clean
}
STAGES="$STAGES ptroom"

# (2.0) the ELD parser of the audio engine reads nothing past the ELD's length: cores/AudioEngine/Utils/AEELDParser.cpp
# of the tree with AddressSanitizer and UndefinedBehaviorSanitizer, on ELDs cut at every length, and well-formed ones
# giving what the parser before gave (eld/eld_parser_test.cpp, eld/eld_parser_want.inc); and its mutants
eval "build_before_eldparse() $(declare -f build | tail -n +2)"
build() {
  local ff
  case $1 in
    eldparse) mkdir -p "$3" && ff=$(ffinc) &&
                $CXX $SAN -fno-sanitize-recover=all -I $H/eld -I "$2/xbmc" -isystem "$ff" $H/eld/eld_parser_test.cpp \
                  "$2/xbmc/cores/AudioEngine/Utils/AEELDParser.cpp" "$2/xbmc/cores/AudioEngine/Utils/AEChannelInfo.cpp" \
                  -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_eldparse "$@" ;;
  esac
}
eval "run_before_eldparse() $(declare -f run | tail -n +2)"
run() { case $1 in eldparse) "$3/t" ;; *) run_before_eldparse "$@" ;; esac; }
eval "pass_re_before_eldparse() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in eldparse) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;; *) pass_re_before_eldparse "$@" ;; esac; }
eval "fail_re_before_eldparse() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in eldparse) echo '^FAIL: ' ;; *) fail_re_before_eldparse "$@" ;; esac; }
stage_eldparse() {
  check eldparse
  mutants eldparse
  mutants_clean
}
STAGES="$STAGES eldparse"

# (2.0) a package of the add-on cache that its repository gave no digest for, installed as it is only for the add-on,
# version, repository and address it was fetched for and while it is the same file: addons/PackageCacheMark.h
# (addoncache/package_cache_test.cpp); where CAddonInstallJob asks it, fetches again, refuses a package of another add-on
# or version before it touches the one installed, and keeps the mark, in the source (addoncache/package_cache_src.py);
# and their mutants
# Also exercise directory rescans overlapping a file replacement or removal,
# including interrupted updates and add-ons whose library is in use, and the
# game clients kept while one is updated (gameclients). The fixtures use no
# real packages.
# (3.0) An add-on is installed with all that it needs, or nothing changes, whatever fails and wherever it ends (install);
# and those that need each other, asked for at once (installring)
eval "build_before_addoncache() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    addoncache) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$2/xbmc" \
                  $H/addoncache/package_cache_test.cpp -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    addoncache_src) mkdir -p "$3" && cp $H/addoncache/package_cache_src.py "$3/t" ;;
    replacement)
      mkdir -p "$3" && {
        $RG_PY "$H/addoncache/replacement_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -pthread -I "$3" -I "$2/xbmc/addons" \
            "$H/addoncache/replacement_test.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    install|installring)
      mkdir -p "$3" && {
        $RG_PY "$H/addoncache/replacement_gen.py" "$2" "$3" install &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -pthread -DTARGET_LINUX -I "$3" -I "$3/stubs" \
            -I "$H/addoncache" -I "$2/xbmc/addons" "$H/addoncache/install_test.cpp" \
            "$2"/xbmc/addons/{AddonDependencies,AddonInstallTransaction,AddonInstallJournal,FilesystemInstaller}.cpp \
            -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    gameclients)
      mkdir -p "$3" && {
        $RG_PY "$H/addoncache/replacement_gen.py" "$2" "$3" clients &&
          $CXX ${WERR:-} -Wshadow $SAN -fno-sanitize-recover=all -I "$3" \
            "$H/addoncache/game_clients_test.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_addoncache "$@" ;;
  esac
}
eval "run_before_addoncache() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    addoncache) "$3/t" ;;
    addoncache_src) $RG_PY "$3/t" "$2" ;;
    replacement|gameclients) timeout 30 "$3/t" ;;
    install) timeout 180 "$3/t" ;;
    installring) timeout 60 "$3/t" rings ;;
    *) run_before_addoncache "$@" ;;
  esac
}
eval "pass_re_before_addoncache() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    addoncache) echo '^ALL PASSED: [1-9][0-9]* of [1-9][0-9]*$' ;;
    addoncache_src) echo '^ADDONCACHE-SRC PASSED$' ;;
    gameclients) echo '^GAMECLIENTS PASSED \(0 failed\)$' ;;
    install|installring) echo '^INSTALL PASSED \(0 failed\)$' ;;
    *) pass_re_before_addoncache "$@" ;;
  esac
}
eval "fail_re_before_addoncache() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in addoncache|addoncache_src|gameclients|install|installring) echo '^FAIL: ' ;; *) fail_re_before_addoncache "$@" ;; esac; }
stage_addoncache() {
  check addoncache addoncache_src replacement gameclients install installring
  mutants addoncache addoncache_src replacement gameclients install installring
  mutants_clean
}
STAGES="$STAGES addoncache"

# (3.1.1) the languages of Kodi that the build brings: BuildLanguages.h as it is and what uses it in CAddonMgr,
# CAddonInstaller and CLangInfo, over real folders (buildlang/buildlang_test.cpp), and their mutants
eval "build_before_buildlang() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    buildlang)
      mkdir -p "$3" && {
        $RG_PY "$H/buildlang/buildlang_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} $SAN -fno-sanitize-recover=all -I "$3" -I "$3/stubs" -I "$H/buildlang" -I "$2/xbmc" \
            "$H/buildlang/buildlang_test.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_buildlang "$@" ;;
  esac
}
eval "run_before_buildlang() $(declare -f run | tail -n +2)"
run() { case $1 in buildlang) timeout 60 "$3/t" "$3" ;; *) run_before_buildlang "$@" ;; esac; }
eval "pass_re_before_buildlang() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in buildlang) echo '^BUILDLANG PASSED$' ;; *) pass_re_before_buildlang "$@" ;; esac; }
eval "fail_re_before_buildlang() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in buildlang) echo '^FAIL: ' ;; *) fail_re_before_buildlang "$@" ;; esac; }
stage_buildlang() {
  check buildlang
  mutants buildlang
  mutants_clean
  # the recipe that puts them there, and the script that takes them to a newer commit (packages/mediacenter/hades-languages)
  local L m file prog v P=packages/mediacenter/hades-languages S=$RG_W/buildlang-recipe
  rg_le_tree $S/src $P || { rg_item languages-recipe FAILED "no $P at $REGRESS_LE_REF"; return 1; }
  L=$RG_W/logs/languages-recipe.log
  rg_log "$L" $RG_PY $H/buildlang/recipe_test.py $S/src/$P
  v=$(rg_pass "$L" '^ALL PASSED$'); rg_item languages-recipe "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok:' $L) ok)"
  while IFS='|' read -r m file prog; do
    rg_fresh $S/mut && cp $S/src/$P/*.py $S/mut/
    sed -i -e "$prog" $S/mut/$file
    if cmp -s $S/mut/$file $S/src/$P/$file; then rg_item languages-recipe.$m FAILED "its text is no longer there"; continue; fi
    L=$RG_W/logs/languages-recipe.$m.log
    rg_log "$L" $RG_PY $H/buildlang/recipe_test.py $S/mut
    if [ "$(rg_exit $L)" = 1 ] && grep -a -q '^FAIL: ' $L; then rg_item languages-recipe.$m PASSED "caught: $(grep -a -m1 '^FAIL: ' $L | cut -c7-120)"
    else rg_item languages-recipe.$m FAILED "not caught: $(rg_last $L)"; fi
  done << 'MUT'
any-file|languages.py|s/^            if not MUST <= set(files) or .*$/            if not MUST <= set(files):/
links|languages.py|s/^            if os.path.islink(path) or .*$/            if False:/
how-many|languages.py|s/^    if len(names) != expected:$/    if False:/
points|languages.py|s/^    if sorted(points) != sorted(POINTS) or /    if /
needs|languages.py|s/ or needs != \['kodi.resource'\]//
library|languages.py|s/ or any(e.get('library') for e in tree.iter())//
name|languages.py|s/^    if tree.get('id') != name or /    if /
locale|languages.py|s/^    if locale.lower() != .*$/    if False:/
doctype|languages.py|s/^    if '<!DOCTYPE' in text or .*$/    if False:/
icon|languages.py|s/^            if not files\['icon.png'\].*$/            if False:/
twice|languages.py|s/^        if number in seen:$/        if False:/
skipped|languages.py|s/^            raise Wrong(f'strings.po has an entry that cannot.*$/            continue/
english|languages.py|s/^        if re.sub(r'.*$/        if True:/
comments|languages.py|s/^            kept.append(entry\[1\])$/            kept.append(block)/
windows|languages.py|s/^    text = data.decode('utf-8-sig').replace(.*$/    text = data.decode('utf-8-sig')/
charset|languages.py|s/^    if not head or .*$/    if not head:/
changes-it-anyway|update.py|s/^    if write:$/    if True:/
another-english|update.py|s/ and n in english and english\[n\]\[0\] == e}$/ and n in english}/
ours-too|update.py|s/ - now - ours)}$/ - now)}/
at-the-end|update.py|s/ and int(m\[1\]) > number), len(blocks))$/ and False), len(blocks))/
any-path|update.py|s/ or '..' in parts or member.name.startswith('\/')//
any-member|update.py|s/ or not (member.isdir() or member.isfile()):$/:/
no-langinfo|update.py|s/^        if f'{name}\/resources\/langinfo.xml' not in new and .*$/        if False:/
all-is-well|update.py|s/^            wrong += not write$/            pass/
MUT
  rg_rm $S
}
STAGES="$STAGES buildlang"

# (3.0) the optical disc and its tray off the threads that draw the menus and run the application, on Linux: the
# sources listed while a job reads the disc, one read for all who ask, the playlist chosen before found where the disc
# is mounted, a disc read as soon as it is mounted and not after it left nor as Kodi closes, the tray after a read of
# ours, the application not waiting for an unmount, and a drive that does not answer asked without the lock of the
# menus: the code of CMediaManager and CDetectDVDMedia over a drive made here (disc/disc_reads_test.cpp); and its
# mutants
eval "build_before_disc() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    discreads)
      mkdir -p "$3" && {
        $RG_PY "$H/disc/disc_reads_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} $SAN -fno-sanitize-recover=all -pthread -I "$3" "$H/disc/disc_reads_test.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_disc "$@" ;;
  esac
}
eval "run_before_disc() $(declare -f run | tail -n +2)"
run() { case $1 in discreads) timeout 60 "$3/t" ;; *) run_before_disc "$@" ;; esac; }
eval "pass_re_before_disc() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in discreads) echo '^ALL PASSED: 52 of 52$' ;; *) pass_re_before_disc "$@" ;; esac; }
eval "fail_re_before_disc() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in discreads) echo '^FAIL: ' ;; *) fail_re_before_disc "$@" ;; esac; }
stage_disc() {
  check discreads
  mutants discreads
  mutants_clean
}
STAGES="$STAGES disc"

# (3.0) the key and the entry of the power menu that put the picture on the next display, with the film that plays:
# WinSystemGbmDisplaySwitch.cpp, DisplaySwitch.h and the functions of VideoPlayer.cpp on a simulated PC with a TV, a
# projector and a headset (displayswitch/display_switch_test.cpp), also with ThreadSanitizer: the player has its own
# thread; what is around them in the sources, and the entry of the two skins (displayswitch/display_switch_src.py); and
# their mutants
eval "build_before_displayswitch() $(declare -f build | tail -n +2)"
build() {
  local san=$SAN
  case $1 in
    displayswitch|displayswitch-tsan)
      [ $1 = displayswitch ] || san=-fsanitize=thread
      mkdir -p "$3" && {
        $RG_PY "$H/displayswitch/display_switch_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} $san -fno-sanitize-recover=all -pthread -DSYS="\"$3/sys/\"" -I "$3" -I "$2/xbmc" \
            "$H/displayswitch/display_switch_test.cpp" -o "$3/t" &&
          cp "$2/addons/resource.language.en_gb/resources/strings.po" "$3/strings.po"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    displayswitch_src) mkdir -p "$3" && cp "$H/displayswitch/display_switch_src.py" "$3/t" ;;
    *) build_before_displayswitch "$@" ;;
  esac
}
eval "run_before_displayswitch() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    displayswitch) timeout 120 "$3/t" "$3/strings.po" ;;
    displayswitch-tsan) TSAN_OPTIONS=halt_on_error=1 timeout 180 "$3/t" "$3/strings.po" ;;
    displayswitch_src) $RG_PY "$3/t" "$2" "$H/../../../packages/mediacenter/kodi-theme-Hades/overlay" ;;
    *) run_before_displayswitch "$@" ;;
  esac
}
eval "pass_re_before_displayswitch() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    displayswitch|displayswitch-tsan) echo '^PASSED$' ;;
    displayswitch_src) echo '^DISPLAY-SWITCH-SRC PASSED$' ;;
    *) pass_re_before_displayswitch "$@" ;;
  esac
}
eval "fail_re_before_displayswitch() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in displayswitch*) echo '^FAIL: ' ;; *) fail_re_before_displayswitch "$@" ;; esac; }
stage_displayswitch() {
  check displayswitch displayswitch-tsan displayswitch_src
  mutants displayswitch displayswitch_src
  mutants_clean
}
STAGES="$STAGES displayswitch"

# (3.0) a photo with the ICC profile of a wider gamut (Display P3 of telephones) converted to sRGB: the code of
# CFFmpegImage with lcms2 and FFmpeg's frames against the arithmetic of the two colour spaces
# (photoicc/photoicc_test.cpp), what building Kodi with lcms2 reaches, which is no video of this renderer
# (photoicc/photoicc_src.py), the recipes, and their mutants
# lcms2 for the host: of its recipe where its archive is in REGRESS_SOURCES, else the copy inside the OpenJDK of the
# build folder; shared by the lanes: echoes its folder (lcms2.h, liblcms2.a, from)
lcms_host() {
  local v sha arch src from d
  v=$(rg_pkgvar packages/graphics/lcms2 PKG_VERSION)
  sha=$(rg_pkgvar packages/graphics/lcms2 PKG_SHA256)
  if arch=$(rg_source lcms2 "lcms2-$v.tar.gz" 2> /dev/null) && [ -n "$arch" ]; then
    [ "$(sha256sum < "$arch" | cut -d' ' -f1)" = "$sha" ] || { echo "$arch: not the PKG_SHA256 of the recipe" >&2; return 1; }
    from="lcms2 $v of its recipe"
  else
    src=$(ls -d "$REGRESS_LE_BUILD"/build/openjdk-*/src/java.desktop/share/native/liblcms 2> /dev/null | tail -n 1)
    [ -f "$src/lcms2.h" ] || { echo "no archive of lcms2 $v and no OpenJDK in $REGRESS_LE_BUILD" >&2; return 1; }
    from="lcms2 $(sed -n 's/^#define LCMS_VERSION *\([0-9]*\).*/\1/p' "$src/lcms2.h") inside OpenJDK"
  fi
  d=$RG_SHARED/lcms-$(printf '%s' "$from" | sha256sum | cut -c1-12)
  rg_locked "$(basename "$d")" bash -c '
    [ -f "$1/.regress-done" ] && exit 0
    rm -rf -- "$1" && mkdir -p "$1/src" "$1/o" || exit 1
    if [ -n "$2" ]; then
      tar --no-same-owner -xzf "$2" -C "$1/src" --strip-components=1 && mv "$1/src/src"/*.[ch] "$1/src/include"/*.h "$1/src/"
    else
      cp "$3"/cms*.c "$3"/*.h "$1/src/"
    fi || exit 1
    cd "$1/src" && ls cms*.c | xargs -P "$4" -I{} gcc -O2 -w -I. -c {} -o ../o/{}.o &&
      ar rcs ../liblcms2.a ../o/*.o && mv lcms2.h .. && cd .. && rm -rf -- src o && echo "$5" > from && touch .regress-done
  ' _ "$d" "$arch" "${src:-}" "$RG_JOBS" "$from" > "$RG_SHARED/lcms.log" 2>&1 || { cat "$RG_SHARED/lcms.log" >&2; return 1; }
  echo "$d"
}
eval "build_before_photoicc() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    photoicc)
      mkdir -p "$3" && {
        $RG_PY "$H/photoicc/photoicc_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} $SAN -fno-sanitize-recover=all -pthread -DHAVE_LCMS2 -DCMS_NO_REGISTER_KEYWORD -I "$3" \
            -isystem "$LCMS" -isystem "$FFB/include" "$H/photoicc/photoicc_test.cpp" "$LCMS/liblcms2.a" \
            "$FFB/lib/libavutil.a" -lm -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    photoicc_src) mkdir -p "$3" && cp "$H/photoicc/photoicc_src.py" "$3/t" ;;
    *) build_before_photoicc "$@" ;;
  esac
}
eval "run_before_photoicc() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    photoicc) timeout 60 "$3/t" ;;
    photoicc_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_photoicc "$@" ;;
  esac
}
eval "pass_re_before_photoicc() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    photoicc) echo '^ALL PASSED: 15 of 15$' ;;
    photoicc_src) echo '^PHOTOICC-SRC PASSED$' ;;
    *) pass_re_before_photoicc "$@" ;;
  esac
}
eval "fail_re_before_photoicc() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in photoicc|photoicc_src) echo '^FAIL: ' ;; *) fail_re_before_photoicc "$@" ;; esac; }
stage_photoicc() {
  local km
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  LCMS=$(lcms_host) || rg_fail "lcms2 for the host"
  km=$(git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:packages/mediacenter/kodi/package.mk")
  if grep -q '^PKG_DEPENDS_TARGET+=" lcms2"$' <<< "$km" && grep -q -- '-DENABLE_LCMS2=ON ' <<< "$km" &&
    git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:packages/python/graphics/Pillow/package.mk" | grep -q -- '--disable-lcms'; then
    rg_item photoicc-recipe PASSED "Kodi brings lcms2 $(rg_pkgvar packages/graphics/lcms2 PKG_VERSION) and Pillow does not look for it (tested with $(cat "$LCMS/from"))"
  else
    rg_item photoicc-recipe FAILED "the recipes do not bring lcms2 to Kodi, or let Pillow find it or not"
  fi
  check photoicc photoicc_src
  mutants photoicc photoicc_src
  mutants_clean
}
STAGES="$STAGES photoicc"

# (3.0) emoji and symbols in the texts of the GUI: the real GUIFontTTF.cpp and GUIFontCache.cpp with FreeType, HarfBuzz and
# the font files of the tree, with them and without the files of the emoji and of the symbols, and their mutants
# (emojifont/emojifont_test.cpp; its dump and cost modes compare what two trees draw and what a list costs)
eval "build_before_emojifont() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    emojifont)
      mkdir -p "$3" && FTINC=$FTINC FTLIB=$FTLIB HBINC=$HBINC HBLIB=$HBLIB \
        bash "$H/emojifont/emojifont_build.sh" "$2" "$3" $CXX $SAN > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_emojifont "$@" ;;
  esac
}
eval "run_before_emojifont() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    emojifont)
      # (the font files of the tree under test: that of a mutant has the sources alone)
      local font=$KT/addons/skin.estuary/fonts/NotoSans-Regular.ttf
      timeout 120 "$3/t" "$KT" "$font" && timeout 120 "$3/t" "$KT" "$font" no-emoji ;;
    *) run_before_emojifont "$@" ;;
  esac
}
eval "pass_re_before_emojifont() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in emojifont) echo '^EMOJIFONT no-emoji PASSED$' ;; *) pass_re_before_emojifont "$@" ;; esac; }
eval "fail_re_before_emojifont() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in emojifont) echo '^FAIL: ' ;; *) fail_re_before_emojifont "$@" ;; esac; }
stage_emojifont() {
  FTINC="$REGRESS_LE_BUILD/toolchain/include/freetype2"
  FTLIB="$REGRESS_LE_BUILD/toolchain/lib/libfreetype.so.6"
  HBINC=$(ls -d "$REGRESS_LE_BUILD"/build/harfbuzz-*/src 2> /dev/null | sort | tail -n 1)
  HBLIB=/usr/lib/x86_64-linux-gnu/libharfbuzz.so.0
  if [ ! -f "$FTINC/ft2build.h" ] || [ ! -d "$HBINC" ] || [ ! -f "$FTLIB" ] || [ ! -f "$HBLIB" ]; then
    rg_item emojifont FAILED "no FreeType or HarfBuzz: headers '${FTINC:-none}' '${HBINC:-none}'"
    return
  fi
  check emojifont
  mutants emojifont
  mutants_clean
}
STAGES="$STAGES emojifont"

# (3.0) fast forward and rewind from a pause: the actions of CApplication, the built-in function and the change of speed of
# CVideoPlayer on a modeled file (own/pausedseek.py), the buttons of both skins (own/pausedseek_skin.py), and their mutants;
# (3.0) and play after fast forward, from the picture on screen where the wait for it is short (own/pausedseek.py too), with
# the key frames that CDVDDemuxFFmpeg::KeyFramesAround() finds in the index of Matroska and MP4 files that the test makes,
# against where av_seek_frame() goes in each (own/playkeys.py)
eval "build_before_pausedseek() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    pausedseek)
      mkdir -p "$3" && {
        $RG_PY "$H/own/pausedseek.py" "$2" > "$3/t.cpp" && $CXX ${WERR:-} $SAN -I "$2/xbmc" "$3/t.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    playkeys)
      mkdir -p "$3" && {
        FFB=${FFB:-$(rg_ff_bridge)} && $RG_PY "$H/own/playkeys.py" "$2" > "$3/t.cpp" &&
          $CXX ${WERR:-} $SAN -I "$2/xbmc" -isystem "$FFB/include" "$3/t.cpp" "$FFB/lib/libavformat.a" \
            "$FFB/lib/libavcodec.a" "$FFB/lib/libavutil.a" -lm -pthread -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    pausedseek_skin)
      local f
      mkdir -p "$3" && cp "$H/own/pausedseek_skin.py" "$3/t" &&
        for f in VideoOSD Includes_HadesPlayback; do
          git -C "$REGRESS_LE_GIT" show "$REGRESS_LE_REF:packages/mediacenter/kodi-theme-Hades/overlay/xml/$f.xml" \
            > "$3/$f.xml" || return 1
        done ;;
    *) build_before_pausedseek "$@" ;;
  esac
}
eval "run_before_pausedseek() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    pausedseek) timeout 60 "$3/t" ;;
    playkeys) timeout 120 "$3/t" "$3" ;;
    pausedseek_skin) $RG_PY "$3/t" "$2" "$3" ;;
    *) run_before_pausedseek "$@" ;;
  esac
}
eval "pass_re_before_pausedseek() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    pausedseek) echo '^PAUSEDSEEK: 62 checks, 0 failed$' ;;
    playkeys) echo '^PLAYKEYS: [0-9]+ checks, 0 failed$' ;;
    pausedseek_skin) echo '^PAUSEDSEEK-SKIN PASSED$' ;;
    *) pass_re_before_pausedseek "$@" ;;
  esac
}
eval "fail_re_before_pausedseek() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in pausedseek|pausedseek_skin|playkeys) echo '^FAIL: ' ;; *) fail_re_before_pausedseek "$@" ;; esac; }
stage_pausedseek() {
  check pausedseek pausedseek_skin playkeys
  mutants pausedseek pausedseek_skin playkeys
  mutants_clean
}
STAGES="$STAGES pausedseek"

# (3.1.1, #51) the tracks that nobody plays: which are let go, over FFmpeg's own index, what the memory of the subtitles
# says of them, a video with its sound in other files, and what the player asks (tracks/unused_tracks_test.cpp, with the
# code of CDemuxMultiSource and CVideoPlayer as tracks/unused_tracks_gen.py cuts it; where it is asked, in the source:
# tracks/unused_tracks_src.py); films of many tracks played over the cache and a network in real time, by FFmpeg's own
# demuxer (tracks/tracks_cache_test.cpp on fix/netcache_test.cpp, judged by tracks/tracks_cache_check.py); and their mutants
eval "build_before_unusedtracks() $(declare -f build | tail -n +2)"
build() {
  local X=$2/xbmc D=$3 av
  case $1 in
    unusedtracks)
      mkdir -p "$D" && {
        FFB=${FFB:-$(rg_ff_bridge)} && $RG_PY "$H/tracks/unused_tracks_gen.py" "$2" "$D" &&
          $CXX ${WERR:-} $SAN -Wno-missing-field-initializers -I "$D" -I "$X" -isystem "$FFB/include" \
            "$H/tracks/unused_tracks_test.cpp" "$FFB/lib/libavformat.a" "$FFB/lib/libavcodec.a" "$FFB/lib/libavutil.a" \
            -lm -pthread -o "$D/t"
      } > "$D/build.log" 2>&1 < /dev/null ;;
    unusedtracks_src) mkdir -p "$D" && cp "$H/tracks/unused_tracks_src.py" "$D/t" ;;
    trackscache)
      mkdir -p "$D" && {
        FFB=${FFB:-$(rg_ff_bridge)} && av="$FFB/lib/libavformat.a $FFB/lib/libavcodec.a $FFB/lib/libavutil.a" &&
          $RG_PY "$H/fix/netcache_check.py" --probe "$X/filesystem/FileCache.cpp" "$D/FileCache.cpp" &&
          $CXX $SAN -fno-sanitize-recover=all -DTARGET_POSIX -DTARGET_LINUX -I "$H/fix/netstubs" -I "$H/fix/cachestubs" \
            -I "$X" -I "$X/platform/posix" -isystem "$FFB/include" "$D/FileCache.cpp" "$X/filesystem/CacheStrategy.cpp" \
            "$X/filesystem/CircularCache.cpp" "$X/filesystem/IFile.cpp" "$X/threads/Event.cpp" \
            "$X/platform/posix/threads/RecursiveMutex.cpp" "$X/platform/linux/MemUtils.cpp" \
            "$H/tracks/tracks_cache_test.cpp" $av -lm -pthread -o "$D/t"
      } > "$D/build.log" 2>&1 < /dev/null ;;
    *) build_before_unusedtracks "$@" ;;
  esac
}
eval "run_before_unusedtracks() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    unusedtracks) timeout 60 "$3/t" ;;
    unusedtracks_src) $RG_PY "$3/t" "$2" ;;
    trackscache) ASAN_OPTIONS=detect_leaks=0:quarantine_size_mb=16 timeout 400 \
                   $RG_PY "$H/tracks/tracks_cache_check.py" "$3/t" "$3/out" ;;
    *) run_before_unusedtracks "$@" ;;
  esac
}
eval "pass_re_before_unusedtracks() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    unusedtracks) echo '^UNUSED-TRACKS PASSED: 156 checks, 0 failed$' ;;
    unusedtracks_src) echo '^UNUSEDTRACKS-SRC PASSED$' ;;
    trackscache) echo '^TRACKS-CACHE PASSED: 33 checks, 0 failed$' ;;
    *) pass_re_before_unusedtracks "$@" ;;
  esac
}
eval "fail_re_before_unusedtracks() $(declare -f fail_re | tail -n +2)"
fail_re() {
  case $1 in
    unusedtracks|unusedtracks_src|trackscache) echo '^FAIL: ' ;;
    *) fail_re_before_unusedtracks "$@" ;;
  esac
}
stage_unusedtracks() {
  FFB=$(rg_ff_bridge) || rg_fail "FFmpeg not built"
  check unusedtracks unusedtracks_src
  mutants unusedtracks unusedtracks_src
  # (timed: nothing else beside it)
  check trackscache
  mutants trackscache
  mutants_clean
}
STAGES="$STAGES unusedtracks"

# (3.0) what a scan of the video library does with a search that fails (it goes on without asking, does not take it for
# a video that is not there, and says so once at the end) and with the subtitles beside a video, a Blu-ray copy
# included: the code of CVideoInfoScanner, CVideoInfoDownloader and CScraper over a scraper and files made here
# (scan/scan_results_test.cpp); its texts in every language (scan/scan_texts.py); how the scrapers of TMDb that come with
# Kodi end a search (scan/scrapers_test.py); and their mutants
eval "build_before_scanend() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    scanresults)
      mkdir -p "$3" && {
        $RG_PY "$H/scan/scan_results_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} $SAN -I "$3" "$H/scan/scan_results_test.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    scantexts) mkdir -p "$3" && cp "$H/scan/scan_texts.py" "$3/t" ;;
    scanscrapers) mkdir -p "$3" && cp "$H/scan/scrapers_test.py" "$3/t" ;;
    *) build_before_scanend "$@" ;;
  esac
}
eval "run_before_scanend() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    scanresults) timeout 60 "$3/t" ;;
    scantexts) $RG_PY "$3/t" "$2" ;;
    scanscrapers) timeout 300 $RG_PY "$3/t" "$2" ;;
    *) run_before_scanend "$@" ;;
  esac
}
eval "pass_re_before_scanend() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    scanresults) echo '^ALL PASSED: 36 of 36$' ;;
    scantexts) echo '^SCANTEXTS PASSED$' ;;
    scanscrapers) echo '^SCRAPERS PASSED$' ;;
    *) pass_re_before_scanend "$@" ;;
  esac
}
eval "fail_re_before_scanend() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in scanresults|scantexts|scanscrapers) echo '^FAIL: ' ;; *) fail_re_before_scanend "$@" ;; esac; }
stage_scanend() {
  check scanresults scantexts scanscrapers
  mutants scanresults scantexts scanscrapers
  mutants_clean
}
STAGES="$STAGES scanend"
# (3.0) what the person sees around a video and in System information (viewing/): the fans and temperatures that the
# kernel gives, on a /sys of files (hwmon_test.cpp: HwmonSensors.h), read away from the thread that draws and without
# writing anything, in the source (hwmon_src.py); the wait for a slow display after a change of mode
# (display_wait_test.cpp: DisplayWait.h; how it is wired, display_wait_src.py; when only the kind of signal changes, in
# the code of CWinSystemGbm, display_signal.py); the player waking on reset (display_resume.py);
# list selections that open another window (media_select.py); the badges of a video that starts
# (start_badges_test.cpp: StartBadges.h; how they are wired, start_badges_src.py); and their mutants
eval "build_before_viewing() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    hwmon|display_wait|start_badges) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" $H/viewing/$1_test.cpp \
                          -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    display_resume) mkdir -p "$3" && { $RG_PY "$H/viewing/display_resume.py" "$2" > "$3/t.cpp" &&
                      $CXX ${WERR:-} $SAN -pthread -DTARGET_POSIX -I "$2/xbmc" "$3/t.cpp" \
                        "$2/xbmc/threads/Event.cpp" "$2/xbmc/platform/posix/threads/RecursiveMutex.cpp" \
                        -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    display_signal|media_select) mkdir -p "$3" && { $RG_PY "$H/viewing/$1.py" "$2" > "$3/t.cpp" &&
                      $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" "$3/t.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    hwmon_src|display_wait_src|start_badges_src) mkdir -p "$3" && cp $H/viewing/$1.py "$3/t" ;;
    *) build_before_viewing "$@" ;;
  esac
}
eval "run_before_viewing() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    hwmon|display_wait|display_signal|media_select|display_resume|start_badges) "$3/t" ;;
    hwmon_src|display_wait_src|start_badges_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_viewing "$@" ;;
  esac
}
eval "pass_re_before_viewing() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    hwmon|display_wait|display_signal|media_select|display_resume|start_badges) echo '^ALL PASSED$' ;;
    hwmon_src|display_wait_src|start_badges_src) echo '-SRC PASSED$' ;;
    *) pass_re_before_viewing "$@" ;;
  esac
}
eval "fail_re_before_viewing() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in hwmon|hwmon_src|display_wait|display_wait_src|display_signal|media_select|display_resume|start_badges|start_badges_src) echo '^FAIL ' ;; *) fail_re_before_viewing "$@" ;; esac; }
stage_viewing() {
  check hwmon hwmon_src display_wait display_wait_src display_signal media_select display_resume start_badges start_badges_src
  mutants hwmon hwmon_src display_wait display_wait_src display_signal media_select display_resume start_badges start_badges_src
  mutants_clean
}
STAGES="$STAGES viewing"

# (3.0) two picture profiles compared while a video plays, and a profile chosen meanwhile followed in every output
# (compare/): the rules of the comparison (compare_test.cpp: HadesProfileCompare.h), its dialog run whole with Kodi's
# windows and player made in the test (compare_dialog_test.cpp: GUIDialogHadesCompare.cpp), the mappings of the window
# system read again and how the picture goes out (reread_test.cpp: the functions of WinSystemGbmGLESContext.cpp and
# ProfileMapping.h), how all of it is wired (compare_src.py); and their mutants. The place of the video's own decision
# is run with the choices of a film (profiles/filmfiles_test.cpp)
eval "build_before_compare() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    compare) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" $H/compare/compare_test.cpp \
               -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    compare_dialog) mkdir -p "$3" && { $RG_PY $H/compare/compare_dialog_gen.py "$2" "$3/compare_dialog.inc" &&
               $CXX ${WERR:-} -Wshadow $SAN -I "$3" -I "$2/xbmc" $H/compare/compare_dialog_test.cpp \
               -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    reread) mkdir -p "$3" && { $RG_PY $H/compare/reread_gen.py "$2" "$3" &&
               $CXX ${WERR:-} -Wshadow $SAN -I "$3" -I "$2/xbmc" $H/compare/reread_test.cpp \
               -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    compare_src) mkdir -p "$3" && cp $H/compare/compare_src.py "$3/t" ;;
    *) build_before_compare "$@" ;;
  esac
}
eval "run_before_compare() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    compare|compare_dialog|reread) "$3/t" ;;
    compare_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_compare "$@" ;;
  esac
}
eval "pass_re_before_compare() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    compare|compare_dialog|reread) echo '^ALL PASSED$' ;;
    compare_src) echo '-SRC PASSED$' ;;
    *) pass_re_before_compare "$@" ;;
  esac
}
eval "fail_re_before_compare() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in compare|compare_dialog|reread|compare_src) echo '^FAIL ' ;; *) fail_re_before_compare "$@" ;; esac; }
stage_compare() {
  check compare compare_dialog reread compare_src
  mutants compare compare_dialog reread compare_src
  mutants_clean
}
STAGES="$STAGES compare"

# (3.0) Kodi's NFS client with the libnfs of the image, over an NFSv3 server of this host in a network of its own
# (nfs/nfs_test.cpp, nfs/nfsd3.py): the reads ahead of a film, also of one read in several places; a folder listed while
# a film waits for the server; a server that takes one connection, whichever way it turns the others down, one that falls
# silent, and one that is gone and comes back; the files written over; the links of a folder, listed where the libraries
# know them; and its mutants
nfs_host() {
  local v sha arch d r e=0
  v=$(rg_pkgvar packages/network/libnfs PKG_VERSION) sha=$(rg_pkgvar packages/network/libnfs PKG_SHA256)
  [ -n "$v" ] && [ -n "$sha" ] || { echo "no version or hash of libnfs at $REGRESS_LE_REF" >&2; return 1; }
  arch=$(rg_source libnfs "libnfs-$v.tar.gz") || { echo "no libnfs-$v.tar.gz in REGRESS_SOURCES" >&2; return 1; }
  [ "$(sha256sum < "$arch" | cut -d' ' -f1)" = "$sha" ] || { echo "$arch: not the PKG_SHA256 of the recipe" >&2; return 1; }
  r=$(mktemp -d "$RG_W/tmp/libnfs-recipe.XXXXXX") && rg_le_tree "$r" packages/network/libnfs || return 1
  d=$RG_SHARED/libnfs-${sha:0:12}-$(rg_treesum "$r" | cut -c1-12)
  rg_locked "libnfs-${sha:0:12}" bash -c '
    [ ! -f "$1/.regress-done" ] || exit 0
    rm -rf -- "$1" && mkdir -p "$1/src" && tar -xzf "$2" -C "$1/src" --strip-components=1 || exit 1
    for p in "$3"/packages/network/libnfs/patches/*.patch; do patch -d "$1/src" -p1 -F0 -s < "$p" || exit 1; done
    "$4/bin/cmake" -S "$1/src" -B "$1/build" -G Ninja -DCMAKE_MAKE_PROGRAM="$4/bin/ninja" -DBUILD_SHARED_LIBS=OFF \
      -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX="$1/prefix" -DCMAKE_INSTALL_LIBDIR=lib \
      -DCMAKE_C_FLAGS="-D_FILE_OFFSET_BITS=64 -fsanitize=address,undefined" > "$1/cmake.log" 2>&1 &&
    "$4/bin/ninja" -C "$1/build" -j"$5" install > "$1/build.log" 2>&1 && touch "$1/.regress-done"
  ' _ "$d" "$arch" "$r" "$REGRESS_LE_BUILD/toolchain" "$RG_JOBS" || e=1
  rg_rm "$r"
  [ $e = 0 ] || { tail -n 20 "$d/cmake.log" "$d/build.log" >&2; return 1; }
  echo "$d/prefix"
}
eval "build_before_nfs() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    nfs) mkdir -p "$3" && { P=$(nfs_host) && "$H/nfs/nfs_build.sh" "$2" "$3" "$P" $CXX ${WERR:-} $SAN; } \
           > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_nfs "$@" ;;
  esac
}
eval "run_before_nfs() $(declare -f run | tail -n +2)"
run() { case $1 in nfs) "$H/nfs/nfs_run.sh" "$3" $RG_PY ;; *) run_before_nfs "$@" ;; esac; }
eval "pass_re_before_nfs() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in nfs) echo '^ALL PASSED: 112 of 112$' ;; *) pass_re_before_nfs "$@" ;; esac; }
eval "fail_re_before_nfs() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in nfs) echo '^FAIL: ' ;; *) fail_re_before_nfs "$@" ;; esac; }
stage_nfs() {
  check nfs
  mutants nfs
  mutants_clean
}
STAGES="$STAGES nfs"

# (3.0) Kodi's player on a UPnP renderer (UPnPPlayer.cpp, UPnPPlayerController.h) and the waits of the busy dialog
# (GUIDialogBusy.cpp), with the Neptune and Platinum of the tree but its controller, which is a renderer in
# upnp/renderer_test.cpp: an action that is answered late or never, one stop, its deadline, and the next song queued,
# followed, refused or not sent. And the playlists folder (Util.cpp) where the user moved it. The mutants: one action for
# all, a stop from each way out, no deadline without a dialog, nothing queued, a song lost with the renderer that refuses
# it, and the folder looked for where it is by default, or with none set
upnp_host() { # (no mutant changes it)
  local a
  a=$RG_SHARED/upnp-$(rg_treesum "$KT/lib/libUPnP" | cut -c1-12).a
  rg_locked "$(basename "$a")" bash -c '[ -f "$3" ] || "$1/upnp/renderer_build.sh" lib "$2" "$3" "$4"' _ "$H" "$KT" "$a" "$RG_JOBS" >&2 &&
    echo "$a"
}
eval "build_before_upnp() $(declare -f build | tail -n +2)"
build() {
  local what=test
  case $1 in
    upnp|upnpsub) [ "$1" = upnp ] || what=subscription
      mkdir -p "$3" && { P=$(upnp_host) && UPNP=$KT/lib/libUPnP "$H/upnp/renderer_build.sh" $what "$2" "$3" "$P" $CXX ${WERR:-} $SAN; } \
        > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_upnp "$@" ;;
  esac
}
eval "run_before_upnp() $(declare -f run | tail -n +2)"
run() { # (Neptune frees its strings as another size: its own way since ever)
  case $1 in
    upnp|upnpsub) ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}new_delete_type_mismatch=0" timeout 120 "$3/t" ;;
    *) run_before_upnp "$@" ;;
  esac
}
eval "pass_re_before_upnp() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in upnp) echo '^ALL PASSED: 33 of 33$' ;; upnpsub) echo '^SUBSCRIPTIONS PASSED: 19 checks, 0 failed$' ;; *) pass_re_before_upnp "$@" ;; esac; }
eval "fail_re_before_upnp() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in upnp|upnpsub) echo '^FAIL: ' ;; *) fail_re_before_upnp "$@" ;; esac; }
stage_upnp() {
  check upnp upnpsub
  mutants upnp upnpsub
  mutants_clean
}
STAGES="$STAGES upnp"

# (3.0) the servers that smb:// lists: SMBWSDiscoveryUtils.cpp and SMBZeroconfServers.cpp with the tests of Kodi. The
# mutants: every address of a device taken for one, every device listed, a server listed by both ways, an address that
# is only of a link, and a pass that is lost when a server comes while another one is resolved
eval "build_before_smbservers() $(declare -f build | tail -n +2)"
build() {
  local F=$2/xbmc/platform/posix/filesystem GT=${GT:-} # (the one of the stage goes on to the builds before)
  case $1 in
    smbservers) mkdir -p "$3" && { GT=$(gtest) && $CXX ${WERR:-} $SAN -pthread -I "$GT" -I "$2/xbmc" "$F/SMBWSDiscoveryUtils.cpp" \
                    "$F/SMBZeroconfServers.cpp" "$F/test/TestSMBWSDiscoveryUtils.cpp" "$F/test/TestSMBZeroconfServers.cpp" \
                    "$RG_SHARED/gtest/main.o" "$RG_SHARED/gtest/gtest-all.o" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    smbpool) mkdir -p "$3" && { GT=$(gtest) && $CXX ${WERR:-} $SAN -pthread -DTARGET_POSIX -DTARGET_LINUX -I "$2/xbmc" \
                 -I "$2/xbmc/platform/posix" -isystem "$GT" "$F/SMBContextPool.cpp" "$F/test/TestSMBContextPool.cpp" \
                 "$2/xbmc/platform/posix/threads/RecursiveMutex.cpp" "$RG_SHARED/gtest/main.o" "$RG_SHARED/gtest/gtest-all.o" \
                 -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_smbservers "$@" ;;
  esac
}
eval "run_before_smbservers() $(declare -f run | tail -n +2)"
run() { case $1 in smbservers|smbpool) timeout 60 "$3/t" ;; *) run_before_smbservers "$@" ;; esac; }
eval "pass_re_before_smbservers() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in smbservers) echo '^\[  PASSED  \] 39 tests\.$' ;; smbpool) echo '^\[  PASSED  \] 36 tests\.$' ;; *) pass_re_before_smbservers "$@" ;; esac; }
eval "fail_re_before_smbservers() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in smbservers|smbpool) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;; *) fail_re_before_smbservers "$@" ;; esac; }
stage_smbservers() {
  local tree
  check smbservers
  check smbpool
  mutants smbservers smbpool
  mutants_clean
  # (3.0) the names that waited in vain for the name server
  tree=$(kodi) || rg_fail "Kodi source for the names of the servers"
  check_probe "$tree" smb/unanswered_names_test.py \
    'PASS 10 checks of the names without an answer' 'PASS 7 of 7 broken copies fail'
}
STAGES="$STAGES smbservers"

# ---- (3.0) the moving photos of a phone
eval "build_before_photos() $(declare -f build | tail -n +2)"
build() {
  local GT=${GT:-} # (the one of the stage goes on to the builds before)
  case $1 in
    photos) mkdir -p "$3" && { GT=$(gtest) && bash "$H/photos/photos_build.sh" "$2" "$3" "$GT" "$RG_SHARED/gtest" $CXX ${WERR:-} $SAN; } \
                > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_photos "$@" ;;
  esac
}
eval "run_before_photos() $(declare -f run | tail -n +2)"
run() { case $1 in photos) TMPDIR="$RG_W/tmp" timeout 60 "$3/t" ;; *) run_before_photos "$@" ;; esac; }
eval "pass_re_before_photos() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in photos) echo '^\[  PASSED  \] 17 tests\.$' ;; *) pass_re_before_photos "$@" ;; esac; }
eval "fail_re_before_photos() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in photos) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;; *) fail_re_before_photos "$@" ;; esac; }
stage_photos() {
  check photos
  mutants photos
  mutants_clean
}
STAGES="$STAGES photos"

# ---- (3.0) the extras of a Blu-ray
eval "build_before_discextras() $(declare -f build | tail -n +2)"
build() {
  local GT=${GT:-} # (the one of the stage goes on to the builds before)
  case $1 in
    discextras) mkdir -p "$3" && { GT=$(gtest) && bash "$H/disc/extras_build.sh" "$2" "$3" "$GT" "$RG_SHARED/gtest" $CXX ${WERR:-} $SAN; } \
                    > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_discextras "$@" ;;
  esac
}
eval "run_before_discextras() $(declare -f run | tail -n +2)"
run() { case $1 in discextras) mkdir -p "$3/tmp" && TMPDIR="$3/tmp" timeout 60 "$3/t" ;; *) run_before_discextras "$@" ;; esac; }
eval "pass_re_before_discextras() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in discextras) echo '^\[  PASSED  \] 26 tests\.$' ;; *) pass_re_before_discextras "$@" ;; esac; }
eval "fail_re_before_discextras() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in discextras) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;; *) fail_re_before_discextras "$@" ;; esac; }
stage_discextras() {
  check discextras
  mutants discextras
  mutants_clean
}
STAGES="$STAGES discextras"

# (3.0) what a skin may ask Kodi for (skins/): the view that each content opens with and the first real item of a
# folder (views_test.cpp: the functions of GUIViewControl.cpp, GUIMediaWindow.cpp and GUIWindowVideoNav.cpp), System
# information as names and values (sysinfo_test.cpp: SystemInfoLine.h), the letters of the windows of Hades
# (hadesfont_test.cpp: the functions of GUIFontManager.cpp), the mosaic of a folder of photos (mosaic_test.cpp:
# PictureMosaic.h), the dialog of a script that a new skin has deleted (scriptdialog_test.cpp: the functions of
# GUIWindowManager.cpp and WindowDialogMixin.cpp), how they are wired and that Estuary asks for none of it
# (skins_src.py); and their mutants
eval "build_before_skins() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    skinmosaic|skinsysinfo)
      mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" "$H/skins/${1#skin}_test.cpp" \
        -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    skinviews|skinhadesfont|skinscriptdialog)
      mkdir -p "$3" && { $RG_PY "$H/skins/${1#skin}_gen.py" "$2" "$3" &&
        $CXX ${WERR:-} -Wshadow $SAN -I "$3" "$H/skins/${1#skin}_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    skins_src) mkdir -p "$3" && cp $H/skins/skins_src.py "$3/t" ;;
    *) build_before_skins "$@" ;;
  esac
}
eval "run_before_skins() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    skinmosaic|skinsysinfo|skinviews|skinhadesfont|skinscriptdialog) "$3/t" ;;
    skins_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_skins "$@" ;;
  esac
}
eval "pass_re_before_skins() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    skinmosaic) echo '^ALL PASSED: 13 of 13$' ;;
    skinsysinfo) echo '^ALL PASSED: 17 of 17$' ;;
    skinviews) echo '^ALL PASSED: 36 of 36$' ;;
    skinhadesfont) echo '^ALL PASSED: 15 of 15$' ;;
    skinscriptdialog) echo '^ALL PASSED: 5 of 5$' ;;
    skins_src) echo '^SKINS-SRC PASSED$' ;;
    *) pass_re_before_skins "$@" ;;
  esac
}
eval "fail_re_before_skins() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in skinmosaic|skinsysinfo|skinviews|skinhadesfont|skinscriptdialog|skins_src) echo '^FAIL: ' ;; *) fail_re_before_skins "$@" ;; esac; }
stage_skins() {
  check skinmosaic skinsysinfo skinviews skinhadesfont skinscriptdialog skins_src
  mutants skinmosaic skinsysinfo skinviews skinhadesfont skinscriptdialog skins_src
  mutants_clean
}
STAGES="$STAGES skins"

# ---- (3.0) Kodi's own test of its cue sheets, with its real items and tags
eval "build_before_cuedocument() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    cuedocument|opusgain|logkodi) mkdir -p "$3" && $RG_PY "$H/audio/music/document_build.py" "$2" "$3" "$KT" "$RG_W/$1" \
                              "$RG_JOBS" "$1" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_cuedocument "$@" ;;
  esac
}
eval "run_before_cuedocument() $(declare -f run | tail -n +2)"
run() { case $1 in cuedocument|opusgain) TMPDIR="$RG_W/tmp" timeout 60 "$3/t" ;; *) run_before_cuedocument "$@" ;; esac; }
eval "pass_re_before_cuedocument() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in cuedocument) echo '^\[  PASSED  \] 16 tests\.$' ;; opusgain) echo '^\[  PASSED  \] 6 tests\.$' ;; logkodi) echo '^\[  PASSED  \] 4 tests\.$' ;; *) pass_re_before_cuedocument "$@" ;; esac; }
eval "fail_re_before_cuedocument() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in cuedocument|opusgain|logkodi) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+ \(' ;; *) fail_re_before_cuedocument "$@" ;; esac; }
stage_cuedocument() {
  rm -rf "$RG_W/cuedocument" # (the objects that its mutants share)
  check cuedocument
  mutants cuedocument
  mutants_clean
}
STAGES="$STAGES cuedocument"
stage_opusgain() {
  rm -rf "$RG_W/opusgain" # (the objects that its mutants share)
  check opusgain
  mutants opusgain
  mutants_clean
}
STAGES="$STAGES opusgain"
eval "build_before_log() $(declare -f build | tail -n +2)"
build() {
  local X=$2/xbmc S=$REGRESS_LE_BUILD/build san
  case $1 in
    logqueue) san="-fsanitize=address,undefined -fno-sanitize-recover=undefined" ;;
    logqueue-tsan) san=-fsanitize=thread ;;
    *) build_before_log "$@"; return ;;
  esac
  mkdir -p "$3" && g++ -std=c++20 -O1 -g -Wall -Wextra ${WERR:-} $san -pthread -DTARGET_POSIX -DTARGET_LINUX \
    -DSPDLOG_FMT_EXTERNAL -DFMT_HEADER_ONLY -isystem "$(echo "$S"/spdlog-*/include)" -isystem "$(echo "$S"/libfmt-*/include)" \
    -isystem "$(echo "$S"/libfmt-*/test/gtest)" -I "$X" "$X/platform/linux/test/TestLogQueue.cpp" "$X/platform/linux/LogQueue.cpp" \
    "$RG_SHARED/gtest/main.o" "$RG_SHARED/gtest/gtest-all.o" -o "$3/t" > "$3/build.log" 2>&1
}
eval "run_before_log() $(declare -f run | tail -n +2)"
# <seconds> <program>...: with a /dev/shm of its own, where a mutant that crashes or hangs leaves its memory
log_run() {
  local s=$1; shift
  if unshare -rm true 2> /dev/null; then
    set -- unshare -rm sh -c 'mount -t tmpfs none /dev/shm && exec "$@"' sh "$@"
  fi
  TMPDIR="$RG_W/tmp" timeout "$s" "$@"
}
run() {
  case $1 in
    logqueue) log_run 300 "$3/t" --gtest_color=no ;;
    # (ThreadSanitizer does not follow a process that forks)
    logqueue-tsan) log_run 300 "$3/t" --gtest_color=no \
      --gtest_filter=-*OutlivesKodi:*DoesNotKeepKodi:*KodiIsGone:*OfItsParent ;;
    logkodi) log_run 60 "$3/t" ;;
    *) run_before_log "$@" ;;
  esac
}
eval "pass_re_before_log() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in logqueue) echo '^\[  PASSED  \] 13 tests\.$' ;; logqueue-tsan) echo '^\[  PASSED  \] 9 tests\.$' ;; *) pass_re_before_log "$@" ;; esac; }
eval "fail_re_before_log() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in logqueue|logqueue-tsan) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+ \(' ;; *) fail_re_before_log "$@" ;; esac; }
stage_log() {
  local bb P=packages/mediacenter/kodi L=$RG_W/logs/log-end.log v
  gtest > /dev/null || rg_fail "googletest of the build folder"
  rm -rf "$RG_W/logkodi" # (the objects that its mutants share)
  check logqueue logqueue-tsan logkodi
  mutants logqueue logqueue-tsan logkodi
  mutants_clean
  bb=$(ls "$REGRESS_LE_BUILD"/install_pkg/busybox-*/usr/bin/busybox 2> /dev/null | head -n 1)
  rg_le_tree $RG_W/le $P/scripts/kodi.sh $P/system.d/kodi.service $P/hades/kodi-log-finish.cpp
  rg_log "$L" bash "$H/log/log_end_test.sh" "$bb" "$RG_W/le/$P" "$KT"
  v=$(rg_pass "$L" '^LOG END PASSED$' '^FAIL'); rg_item log-end "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/stack-collection.log
  rg_log "$L" $RG_PY "$H/log/stack_collection_test.py" "$RG_W/le/$P/scripts/kodi.sh" "$bb" sh
  v=$(rg_pass "$L" '^PASS stack collection, isolated device list, timing and reporting$' '^Traceback|^AssertionError|^ValueError')
  rg_item stack-collection "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/log-end-before.log
  rg_log "$L" bash "$H/log/log_end_test.sh" "$bb" "$RG_W/le/$P" "$KT" before
  v=$(grep -c '^FAIL' "$L")
  if [ "$v" = 8 ]; then rg_item log-end-before PASSED "it fails as it must: 8 checks"
  else rg_item log-end-before FAILED "$v checks fail, not 8"; fi
}
STAGES="$STAGES log"

# ---- (3.0) what a picture is given besides being drawn as it is (PictureExtras.h)
eval "build_before_pictureextras() $(declare -f build | tail -n +2)"
build() {
  local K=$2 D=$3 R=$2/xbmc/cores/VideoPlayer/VideoRenderers f
  case $1 in
    pic_extras) mkdir -p "$D" && $CXX ${WERR:-} -Wshadow $SAN -I "$K/xbmc" -I "$R" "$H/extras/extras_test.cpp" -o "$D/t" \
                  > "$D/build.log" 2>&1 < /dev/null ;;
    pic_extras_gl)
      mkdir -p "$D" && {
        for f in pack deband; do
          gcc -std=gnu11 -O1 -g -Wall -Wextra ${WERR:-} -I "$GLINC" -isystem "$FFB/include" -isystem "$LPB/include" \
            -I "$K/tools/dvbridge" -c "$K/tools/dvbridge/dvbridge_gl_$f.c" -o "$D/$f.o" || break
        done
        [ -f "$D/pack.o" ] && [ -f "$D/deband.o" ] &&
          $CXX ${WERR:-} -Wshadow $SAN -DHAS_GLES=3 -I "$H/stereo/glstub" -I "$K/xbmc" -I "$R" -I "$K/tools/dvbridge" \
            -isystem "$GLINC" -isystem "$FFB/include" -isystem "$LPB/include" "$H/extras/extras_gl_test.cpp" \
            "$R/PictureExtrasGLES.cpp" "$D/pack.o" "$D/deband.o" -o "$D/t" \
            /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2
      } > "$D/build.log" 2>&1 < /dev/null ;;
    pic_extras_src) mkdir -p "$D" && cp "$H/extras/extras_src.py" "$D/t" ;;
    *) build_before_pictureextras "$@" ;;
  esac
}
eval "run_before_pictureextras() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    pic_extras) timeout 60 "$3/t" "$2" ;;
    pic_extras_gl) env $RG_GPU_ENV ASAN_OPTIONS=detect_leaks=0 timeout 600 "$3/t" ;;
    pic_extras_src) $RG_PY "$3/t" "$2" ;;
    *) run_before_pictureextras "$@" ;;
  esac
}
eval "pass_re_before_pictureextras() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    pic_extras) echo '^PICTURE-EXTRAS PASSED$' ;;
    pic_extras_gl) echo '^EXTRAS-GL PASSED$' ;;
    pic_extras_src) echo '^EXTRAS-SRC PASSED$' ;;
    *) pass_re_before_pictureextras "$@" ;;
  esac
}
eval "heavy_before_pictureextras() $(declare -f heavy | tail -n +2)"
heavy() { case $1 in pic_extras_gl) return 0 ;; *) heavy_before_pictureextras "$1" ;; esac; }
stage_pictureextras() {
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  LPB=$(rg_lp_shared) || rg_fail "libplacebo not built"
  FFB=$(rg_ff_bridge) || rg_fail "FFmpeg not built"
  check pic_extras pic_extras_gl pic_extras_src
  mutants pic_extras pic_extras_gl pic_extras_src
  mutants_clean
}
STAGES="$STAGES pictureextras"

# (3.0) The clock of an AMD GPU raised for a video that does not keep up (videoplayer.hadesgpuclock): when, what is kept
# and what is undone (GPUClockRaise.h), the fidelity of Dolby Vision that waits for it (DVStepDown.h), and the thread
# that writes and undoes it, in real time, on a GPU made of the files of amdgpu (GPUPowerProfile.h):
# gpuclock/gpuclock_test.cpp, with address and undefined, and with thread sanitizers; and their mutants
eval "build_before_gpuclock() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    gpuclock) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" $H/gpuclock/gpuclock_test.cpp -o "$3/t" -lpthread \
                > "$3/build.log" 2>&1 < /dev/null ;;
    gpuclock-tsan) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow -fsanitize=thread -I "$2/xbmc" $H/gpuclock/gpuclock_test.cpp \
                     -o "$3/t" -lpthread > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_gpuclock "$@" ;;
  esac
}
eval "run_before_gpuclock() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    gpuclock|gpuclock-tsan) timeout 120 "$3/t" ;;
    *) run_before_gpuclock "$@" ;;
  esac
}
stage_gpuclock() {
  check gpuclock gpuclock-tsan
  mutants gpuclock
  mutants_clean
}
STAGES="$STAGES gpuclock"

# (3.0) The display that the notice of a start with several displays names (kodi-which-display of the recipe of Kodi):
# always the one that Kodi's own rule takes, whatever is found out later, or none (output/whichdisplay_test.cpp); and the
# same without each of the four things that keep it from an answer that it cannot be sure of
stage_whichdisplay() {
  local P=packages/mediacenter/kodi/hades/which-display.h D=$RG_W/whichdisplay m n what old new L v
  rg_fresh "$D"
  rg_le_tree "$D/le" $P
  mkdir -p "$D/tree" && cp "$D/le/$P" "$D/tree/" || { rg_item which-display FAILED "no which-display.h at $REGRESS_LE_REF"; return 1; }
  while IFS='~' read -r m n what old new; do
    mkdir -p "$D/$m"
    if [ "$m" != tree ]; then
      python3 -I - "$D/le/$P" "$D/$m/which-display.h" "$old" "$new" << 'PY' || { rg_item which-display.mut.$m FAILED "the mutation does not apply"; continue; }
import sys
t = open(sys.argv[1], encoding='utf-8').read()
sys.exit(1) if t.count(sys.argv[3]) != 1 else open(sys.argv[2], 'w', encoding='utf-8').write(t.replace(sys.argv[3], sys.argv[4]))
PY
    fi
    L=$RG_W/logs/which-display-$m.log
    $CXX ${WERR:-} -O1 -I "$D/$m" -I "$KT/xbmc" "$H/output/whichdisplay_test.cpp" -o "$D/$m/t" > "$L" 2>&1 < /dev/null ||
      { rg_item which-display.$m FAILED "it did not compile: $(rg_last "$L")"; continue; }
    rg_log "$L" timeout 60 "$D/$m/t"
    if [ "$m" = tree ]; then
      v=$(rg_pass "$L" '^WHICH-DISPLAY: [1-9][0-9]* checks passed, 0 failed$' '^FAIL ')
      rg_item which-display "$(rg_say "$v")" "$(rg_rest "$v"); $(grep ' answers on ' "$L")"
    else
      v=$(rg_fails "$L" "$n" '^FAIL ')
      rg_item which-display.mut.$m "$(rg_say "$v")" "$what: $(rg_rest "$v")"
    fi
  done << 'EOF'
tree~0~~~
dolby~2~a display that takes Dolby Vision is not thought of~        hdmi.emplace_back(~        (void)std::make_pair(
off~2~an output that is off is taken to stay off~{false, true}~{false}
unfit~1~a card that Kodi may not be able to use is not told apart~connected && !card.fit~connected && false
first~3~the first answer is taken without the others~*answer != best~false
EOF
}
STAGES="$STAGES whichdisplay"

# (3.0.1) the signal sent to the display again because somebody asks for it (issue #78): LinkAgain.h, the functions of the
# window system that do it and the parts of FlipDVBridgePage() that turn the output off and on, on an output that
# remembers when it was off (linkagain/link_again_test.cpp); the action, its keys, its button and its texts in the sources
# (linkagain/link_again_src.py); and their mutants. And the ways to ask for the sound alone (3.1, issue #75:
# linkagain/sound_again_src.py)
eval "build_before_linkagain() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    linkagain)
      mkdir -p "$3" && {
        $RG_PY "$H/linkagain/link_again_gen.py" "$2" "$3" &&
          $CXX ${WERR:-} $SAN -fno-sanitize-recover=all -I "$3" -I "$2/xbmc" "$H/linkagain/link_again_test.cpp" -o "$3/t"
      } > "$3/build.log" 2>&1 < /dev/null ;;
    linkagain_src) mkdir -p "$3" && cp "$H/linkagain/link_again_src.py" "$3/t" ;;
    linkagain_sound) mkdir -p "$3" && cp "$H/linkagain/sound_again_src.py" "$3/t" ;;
    *) build_before_linkagain "$@" ;;
  esac
}
eval "run_before_linkagain() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    linkagain) timeout 60 "$3/t" ;;
    linkagain_src|linkagain_sound) $RG_PY "$3/t" "$2" ;;
    *) run_before_linkagain "$@" ;;
  esac
}
eval "pass_re_before_linkagain() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    linkagain) echo '^PASSED$' ;;
    linkagain_src) echo '^LINK-AGAIN-SRC PASSED$' ;;
    linkagain_sound) echo '^SOUND-AGAIN-SRC PASSED$' ;;
    *) pass_re_before_linkagain "$@" ;;
  esac
}
eval "fail_re_before_linkagain() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in linkagain*) echo '^FAIL: ' ;; *) fail_re_before_linkagain "$@" ;; esac; }
stage_linkagain() {
  check linkagain linkagain_src linkagain_sound
  mutants linkagain linkagain_src linkagain_sound
  mutants_clean
}
STAGES="$STAGES linkagain"

# ---- (3.1) the surround of headphones (AEBinaural.h): the bass of each speaker, the two ears, the LFE, a seek, the end
eval "build_before_binaural() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    binaural) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$2\"" -I "$2/xbmc" -isystem "$FFB/include" "$H/binaural/binaural_test.cpp" \
                "$2/xbmc/cores/AudioEngine/Utils/AEHead.cpp" "$2/xbmc/cores/AudioEngine/Utils/AEListeningRoom.cpp" \
                "$FFB/lib/libavutil.a" -lpthread -o "$3/t" \
                > "$3/build.log" 2>&1 < /dev/null ;;
    otheroutput) mkdir -p "$3" && { $RG_PY "$H/binaural/otheroutput_gen.py" "$2" "$3/otheroutput.inc" &&
                   $CXX ${WERR:-} -Wshadow $SAN -I "$3" "$H/binaural/otheroutput_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_binaural "$@" ;;
  esac
}
eval "run_before_binaural() $(declare -f run | tail -n +2)"
run() { case $1 in binaural|otheroutput) timeout 60 "$3/t" ;; *) run_before_binaural "$@" ;; esac; }
eval "pass_re_before_binaural() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    binaural) echo '^BINAURAL PASSED: 353 checks, 0 failed$' ;;
    otheroutput) echo '^OTHER OUTPUT PASSED: 11 checks, 0 failed$' ;;
    *) pass_re_before_binaural "$@" ;;
  esac
}
stage_binaural() {
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  check binaural otheroutput
  if $RG_PY "$H/audio/kemar_bank.py" --again "$KT/xbmc/cores/AudioEngine/Utils/HadesHrir.h" > "$RG_W/logs/kemar-bank.log" 2>&1; then
    rg_item kemar-bank PASSED "the built-in head is as audio/kemar_bank.py writes it"
  else
    rg_item kemar-bank FAILED "see $RG_W/logs/kemar-bank.log"
  fi
  mutants binaural otheroutput
  mutants_clean
}
STAGES="$STAGES binaural"

# ---- (3.1.1) the room around the speakers of the headphones (AEListeningRoom.cpp): the tone and the level of each speaker,
# how clear the dialog stays, the first reflections, what comes after, what plays against what was worked out, and who makes it.
# Without the sanitizers, as it measures a lot; listeningroom-asan is a part of it with them
eval "build_before_listeningroom() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    listeningroom|listeningroom-asan)
      local u=$2/xbmc/cores/AudioEngine/Utils san=-O2
      [ "$1" = listeningroom ] || san=$SAN
      mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $san -I "$2/xbmc" -isystem "$FFB/include" "$H/listeningroom/listeningroom_test.cpp" \
        "$u/AEListeningRoom.cpp" "$u/AEHead.cpp" "$u/AEHeadGuide.cpp" "$FFB/lib/libavutil.a" -lpthread -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_listeningroom "$@" ;;
  esac
}
eval "run_before_listeningroom() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    listeningroom) timeout 120 "$3/t" ;;
    listeningroom-asan) timeout 300 "$3/t" short ;;
    *) run_before_listeningroom "$@" ;;
  esac
}
eval "pass_re_before_listeningroom() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    listeningroom) echo '^LISTENINGROOM PASSED: 1066 checks, 0 failed$' ;;
    listeningroom-asan) echo '^LISTENINGROOM PASSED: 134 checks, 0 failed$' ;;
    *) pass_re_before_listeningroom "$@" ;;
  esac
}
stage_listeningroom() {
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  check listeningroom listeningroom-asan
  mutants listeningroom
  mutants_clean
}
STAGES="$STAGES listeningroom"

# what CDVDAudioCodecFFmpeg plays the objects of a track with
AUDIO_OBJECTS="cores/VideoPlayer/DVDCodecs/Audio/AudioObjects.cpp cores/AudioEngine/Utils/AEObjectAudio.cpp
  cores/AudioEngine/Utils/AEObjectEars.cpp"
# ---- (3.1.1) DTS:X: its heights apart for the headphones, and for speakers the 7.1 of the disc to the bit: Kodi's decoder
# (CDVDAudioCodecFFmpeg) and the engine with FFmpeg of the recipe, on streams that ../ffmpeg/tools/dtsx_make.py writes
eval "build_before_dtsx() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    audio-dtsx)
      local k
      mkdir -p "$3" && for k in x plain imax; do
        $RG_PY "$H/../ffmpeg/tools/dtsx_make.py" "$3/${k}24.dts" "$3/${k}24.bed" "$3/${k}24.twelve" 1 "$k" 24 || return 1
      done
      GTO=$RG_SHARED/gtest bash "$H/audio/engine_build.sh" "$2" "$3" asan "$(ff_audio asan)" "$GT" "-I$H/audio/pstubs" \
        engine_dtsx.cpp cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecFFmpeg.cpp \
        cores/VideoPlayer/DVDCodecs/Audio/AudioFrameChannels.cpp $AUDIO_OBJECTS cores/VideoPlayer/DVDStreamInfo.cpp \
        utils/ProgressiveVideo.cpp \
        > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_dtsx "$@" ;;
  esac
}
stage_dtsx() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  export FMT
  ff_audio asan > /dev/null || rg_fail "the FFmpeg of the audio tests"
  check audio-dtsx
  mutants audio-dtsx
  mutants_clean
}
STAGES="$STAGES dtsx"

# ---- (3.1.1) The objects of Dolby Atmos in the headphones:
#   objects        those of E-AC-3 (AEObjectAudio.cpp): each step against the formulas of ETSI TS 103 420 written again in
#                  the plainest way, metadata in every form that the standard has, and the only stream with objects of FATE
#                  (5 s, 7.1), whose objects have to rebuild its own mix
#   objectears     where each one is heard from (AEObjectEars.cpp), beside the speakers of AEBinaural.h
#   audio-objects  the decoder of Kodi (CDVDAudioCodecFFmpeg with AudioObjects.cpp) and the engine, with tracks that
#                  audio/object_scene.py writes and the two of FATE: seeks, damage, and the same bytes for everybody else
eval "build_before_objects() $(declare -f build | tail -n +2)"
build() {
  local A
  case $1 in
    objects)
      A=$(ff_audio asan) && mkdir -p "$3" &&
        $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" -I "$2/xbmc/cores/AudioEngine/Utils" -I "$A/include" "$H/audio/objects_test.cpp" \
          -o "$3/t" -L "$A/lib" -lavformat -lavcodec -lswresample -lavutil -lm -lpthread > "$3/build.log" 2>&1 < /dev/null ;;
    objectears)
      A=$(ff_audio asan) && mkdir -p "$3" &&
        $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" -isystem "$A/include" "$H/audio/object_ears_test.cpp" \
          "$2/xbmc/cores/AudioEngine/Utils/AEObjectEars.cpp" "$2/xbmc/cores/AudioEngine/Utils/AEHead.cpp" \
          "$2/xbmc/cores/AudioEngine/Utils/AEListeningRoom.cpp" -o "$3/t" -L "$A/lib" -lavutil -lm -lpthread > "$3/build.log" 2>&1 < /dev/null ;;
    audio-objects)
      mkdir -p "$3" && ln -s "$RG_SHARED"/object-scene/* "$3/" &&
        GTO=$RG_SHARED/gtest bash "$H/audio/engine_build.sh" "$2" "$3" asan "$(ff_audio asan)" "$GT" "-I$H/audio/pstubs" \
          engine_objects.cpp cores/VideoPlayer/DVDCodecs/Audio/DVDAudioCodecFFmpeg.cpp \
          cores/VideoPlayer/DVDCodecs/Audio/AudioFrameChannels.cpp $AUDIO_OBJECTS cores/VideoPlayer/DVDStreamInfo.cpp \
          utils/ProgressiveVideo.cpp \
          > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_objects "$@" ;;
  esac
}
eval "run_before_objects() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    objects) timeout 300 "$3/t" "$(rg_input "$OBJECTS_STREAM")" ;;
    objectears) timeout 120 "$3/t" ;;
    audio-objects) HADES_EAC3=$(rg_input "$OBJECTS_STREAM") HADES_THD=$(rg_input "$OBJECTS_TRUEHD") timeout 300 "$3/t" ;;
    *) run_before_objects "$@" ;;
  esac
}
eval "pass_re_before_objects() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in objectears) echo '^OBJECT-EARS PASSED: 83 checks, 0 failed$' ;; *) pass_re_before_objects "$@" ;; esac; }
OBJECTS_STREAM=d698981ddc1c10e65d234dd6a02ff2b0f4c88787595c9d3e5adf7f097f2c9e50
OBJECTS_TRUEHD=020c9b9e67f80de105663af191740f8b60f550107c9f765b632f4cd5efb1c6ab
stage_objects() {
  rg_input "$OBJECTS_STREAM" > /dev/null || rg_fail "the stream of FATE with objects (the_great_wall_7.1.eac3)"
  rg_input "$OBJECTS_TRUEHD" > /dev/null || rg_fail "the stream of FATE with objects in TrueHD (truehd/atmos.thd)"
  ff_audio asan > /dev/null || rg_fail "the FFmpeg of the audio tests"
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  export FMT
  rg_fresh "$RG_SHARED/object-scene" &&
    $RG_PY "$H/audio/object_scene.py" "$H/../ffmpeg/tools/truehd_objects.py" "$RG_SHARED/object-scene" ||
    rg_fail "the tracks with objects (audio/object_scene.py)"
  check objects objectears audio-objects
  mutants objects objectears audio-objects
  mutants_clean
}
STAGES="$STAGES objects"

# ---- (3.1) the head that a person brings for the headphones (AEHdf.cpp, AESofa.cpp, AEHead.cpp, AEHeadStore.cpp), those
# of real people that Hades has and the questions that find the one of somebody (AEHeadGuide.cpp, HadesHeads.h), with the
# zlib of the build folder's toolchain. And that HadesHeads.h is what audio/heads_bank.py makes of the measurements
ASK="ServiceBroker.h HadesPcmMenu.h application/ApplicationComponents.h application/ApplicationPlayer.h cores/AudioEngine/Interfaces/AE.h
     cores/AudioEngine/Interfaces/AEStream.h cores/AudioEngine/Utils/AEAudioFormat.h dialogs/GUIDialogHadesEars.h filesystem/File.h
     filesystem/SpecialProtocol.h jobs/JobManager.h settings/Settings.h settings/SettingsComponent.h settings/lib/Setting.h
     threads/Thread.h utils/StringUtils.h utils/URIUtils.h utils/log.h"
eval "build_before_ears() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    heads) mkdir -p "$3" && CXX=${CXX%% *} ZLIB=$REGRESS_LE_BUILD/toolchain FFMPEG=$FFB python3 -B "$H/audio/heads_bank.py" --kodi "$2" "$IN/heads" \
             > "$3/HadesHeads.h" 2> "$3/build.log" < /dev/null && cp "$2/xbmc/cores/AudioEngine/Utils/HadesHeads.h" "$3/has.h" ;;
    ears) local u=$2/xbmc/cores/AudioEngine/Utils z=$REGRESS_LE_BUILD/toolchain
          mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -DTARGET_LINUX -DTARGET_POSIX -I "$2/xbmc" -isystem "$z/include" "$H/ears/ears_test.cpp" \
            "$u/AEHdf.cpp" "$u/AESofa.cpp" "$u/AEHead.cpp" "$u/AEHeadGuide.cpp" "$u/AEHeadStore.cpp" \
            "$u/AEListeningRoom.cpp" -isystem "$FFB/include" "$FFB/lib/libavutil.a" -lpthread "$u/AEPcmFile.cpp" -o "$3/t" "$z/lib/libz.a" \
            > "$3/build.log" 2>&1 < /dev/null ;;
    # (a copy of HadesEars.cpp: what it includes from its own folder would be found before what stands in for it)
    ask) local u=$2/xbmc/cores/AudioEngine/Utils z=$REGRESS_LE_BUILD/toolchain f
         for f in $ASK; do mkdir -p "$3/h/$(dirname "$f")" && printf '#include "ask_stand_ins.h"\n' > "$3/h/$f"; done
         cp "$2/xbmc/settings/HadesEars.cpp" "$3/" &&
         $CXX ${WERR:-} -Wshadow -Wno-unused-parameter $SAN -DTARGET_LINUX -DTARGET_POSIX -I "$3/h" -I "$H/ears" -I "$2/xbmc/network/hadesweb" \
           -I "$2/xbmc/settings" -I "$2/xbmc" -isystem "$z/include" "$H/ears/ask_test.cpp" "$3/HadesEars.cpp" "$2/xbmc/network/hadesweb/WebEars.cpp" \
           "$2/xbmc/utils/Variant.cpp" "$u/AEHdf.cpp" "$u/AESofa.cpp" "$u/AEHead.cpp" "$u/AEHeadGuide.cpp" "$u/AEHeadStore.cpp" \
           "$u/AEListeningRoom.cpp" -isystem "$FFB/include" "$FFB/lib/libavutil.a" -lpthread "$u/AEPcmFile.cpp" -o "$3/t" "$z/lib/libz.a" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_ears "$@" ;;
  esac
}
eval "run_before_ears() $(declare -f run | tail -n +2)"
# (what a mutant makes it ask for ends that test, and not the whole stage)
run() {
  case $1 in
    ears) ASAN_OPTIONS=max_allocation_size_mb=700:hard_rss_limit_mb=1200 timeout 300 "$3/t" ;;
    ask) timeout 120 "$3/t" ;;
    heads) cmp "$3/HadesHeads.h" "$3/has.h" && echo 'HEADS PASSED: the tool writes the same' ;;
    *) run_before_ears "$@" ;;
  esac
}
eval "pass_re_before_ears() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    ears) echo '^EARS PASSED: 948 checks, 0 failed$' ;;
    ask) echo '^ASK PASSED: 153 checks, 0 failed$' ;;
    heads) echo '^HEADS PASSED: the tool writes the same$' ;;
    *) pass_re_before_ears "$@" ;;
  esac
}
stage_ears() {
  FFB=$(rg_ff_bridge) || rg_fail "the FFmpeg of the bridge"
  # (what is missing says so in the log of the test that needs it)
  rg_inputs "$H/inputs-heads.tsv" "$IN/heads" || true
  check ears ask heads
  mutants ears ears ask heads
  mutants_clean
}
STAGES="$STAGES ears"

# ---- (3.1) the room measured with a microphone (AERoomSweep.cpp, AERoomStudy.cpp, AERoomSession.cpp), in rooms that are
# made up (measure/room_sim.h): measure, all of it with the sanitizers, several parts at once; measure_<part>, that part
# without them, for a mutant (each object is kept by what the compiler reads, so only what the mutant changes is compiled
# again). measure-mic: the microphones, with cards that are made up. measure-web: what a phone asks for (WebMeasure.cpp).
# measure-windows: the labels of the windows. audio-measure: with the engine, on its device
MEASURE_PARTS="clocks distances levels correction hole places seat small meeting troubles microphone aims polarity session program gaps usable stops"
measure_build() { # <kodi tree> <folder> [sanitizers]
  local u=$1/xbmc/cores/AudioEngine/Utils ff o=$RG_W/measure-objects
  ff=$(ff_audio asan) || return 1
  mkdir -p "$2" "$o" || return 1
  # shellcheck disable=SC2016
  printf '%s\n' "$u"/AERoom{Session,Sweep,Study,Design,Processor,Convolver,File}.cpp "$u"/AESpeaker{Test,s}.cpp \
    "$u"/AEPeq{Processor,Design,Import}.cpp "$u/AEPcmFile.cpp" "$H/measure/measure_test.cpp" |
    CC="g++ -std=c++20 -g1 -O2 ${3:-} -Wall -Wextra -Wshadow -Wno-missing-field-initializers -Wno-dangling-reference ${WERR:-}" \
      FLAGS="-DTARGET_LINUX -DTARGET_POSIX -I$u -I$1/xbmc -isystem $ff/include" xargs -P "$RG_JOBS" -I{} bash -c '
        set -o pipefail
        n=$(printf "%s\n" "$CC" | cat - <($CC $FLAGS -E -P "$1") | sha256sum | cut -d" " -f1) || exit 255
        [ -s "$2/$n.o" ] || { $CC $FLAGS -c "$1" -o "$2/$n.$$" && mv "$2/$n.$$" "$2/$n.o"; } || exit 255
        ln -sfn "$2/$n.o" "$3/$(basename "$1").o"' - {} "$o" "$2" &&
    g++ -fsanitize=address,undefined "$2"/*.cpp.o -L"$ff/lib" -lswresample -lavutil -lm -o "$2/t"
}
eval "build_before_measure() $(declare -f build | tail -n +2)"
build() {
  local u=cores/AudioEngine/Utils
  case $1 in
    measure) measure_build "$2" "$3" "$SAN" > "$3.log" 2>&1 < /dev/null; local e=$?; mv "$3.log" "$3/build.log"; return $e ;;
    measure_*) measure_build "$2" "$3" > "$3.log" 2>&1 < /dev/null; local e=$?; mv "$3.log" "$3/build.log"; return $e ;;
    measure-mic) mkdir -p "$3/h" && ln -sfn "$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include/alsa" "$3/h/alsa" &&
                 $CXX ${WERR:-} -Wshadow -Wno-missing-field-initializers $SAN -I "$2/xbmc" -isystem "$3/h" "$H/measure/microphone_test.cpp" \
                   "$2/xbmc/cores/AudioEngine/Sinks/alsa/ALSAMicrophone.cpp" -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    measure-web) local h=$2/xbmc/network/hadesweb x="-I$H/measure/web_stubs -I$2/xbmc/$u -I$2/xbmc/network/hadesweb -I$2/xbmc"
                 local ff; ff=$(ff_audio asan) && mkdir -p "$3" &&
                 $CXX ${WERR:-} -Wshadow -Wno-missing-field-initializers -Wno-unused-parameter $SAN -DTARGET_LINUX -DTARGET_POSIX -DHAVE_SSE=1 \
                   $x -isystem "$ff/include" "$H/measure/web_test.cpp" "$h/WebMeasure.cpp" "$2/xbmc/utils/Variant.cpp" \
                   "$2/xbmc/$u"/AE{ChannelInfo,RoomStudy,RoomSweep,RoomDesign,RoomProcessor,RoomConvolver,RoomFile,Speakers,PcmFile}.cpp \
                   "$2/xbmc/$u"/AEPeq{Processor,Design,Import}.cpp -L"$ff/lib" -lswresample -lavutil -lm -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    measure-windows) mkdir -p "$3" && : > "$3/build.log" && printf 'exec python3 -B %q %q\n' "$H/measure/window_check.py" "$2" > "$3/t" ;;
    audio-measure) GTO=$RG_SHARED/gtest bash $H/audio/engine_build.sh "$2" "$3" asan "$(ff_audio asan)" "$GT" engine_measure.cpp \
                     "-I$H/audio/measure_stubs" $u/AERoomSession.cpp $u/AERoomSweep.cpp $u/AERoomStudy.cpp $u/AESpeakerTest.cpp \
                     > "$3.log" 2>&1 < /dev/null; local e=$?; mv "$3.log" "$3/build.log"; return $e ;;
    *) build_before_measure "$@" ;;
  esac
}
eval "run_before_measure() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    # (each part says how many checks there were, and the last line is of all of them)
    measure) printf '%s\n' $MEASURE_PARTS | xargs -P "$RG_JOBS" -I{} bash -c 'timeout 1800 "$1/t" "$2" > "$1/$2.log" 2>&1; echo "exit $?" >> "$1/$2.log"' - "$3" {}
             ( cd "$3" && for part in $MEASURE_PARTS; do cat "$part.log"; done )
             ( cd "$3" && for part in $MEASURE_PARTS; do cat "$part.log"; done ) | awk '/^MEASURE PASSED: [1-9][0-9]* checks, 0 failed$/ {parts++; checks += $3}
               /^exit 0$/ {ends++} END {print "PARTS PASSED: " parts + 0 ", " checks + 0 " checks"; exit !(parts && parts == ends)}' ;;
    measure_*) timeout 900 "$3/t" "${1#measure_}" ;;
    measure-mic|measure-web) timeout 60 "$3/t" ;;
    measure-windows) timeout 60 bash "$3/t" ;;
    *) run_before_measure "$@" ;;
  esac
}
eval "pass_re_before_measure() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    measure) echo '^PARTS PASSED: 18, 396 checks$' ;;
    measure_*) echo '^MEASURE PASSED: [1-9][0-9]* checks, 0 failed$' ;;
    measure-web) echo '^WEB PASSED: 70 checks, 0 failed$' ;;
    measure-mic) echo '^MICROPHONE PASSED: 65 checks, 0 failed$' ;;
    measure-windows) echo '^WINDOWS PASSED: [1-9][0-9]* checks, 0 failed$' ;;
    audio-measure) echo '^\[  PASSED  \] 10 tests\.' ;;
    *) pass_re_before_measure "$@" ;;
  esac
}
stage_measure() {
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  export FMT
  check measure measure-mic measure-web measure-windows audio-measure
  # (each part of the measurement, MEASURE_PARTS, by its name: census.py reads them here)
  mutants measure measure_clocks measure_distances measure_levels measure_correction measure_hole \
    measure_places measure_seat measure_small measure_meeting measure_troubles measure_microphone measure_aims \
    measure_polarity measure_session measure_program measure_gaps measure_usable measure_stops measure-mic \
    measure-web measure-windows audio-measure
  mutants_clean
  rg_rm "$RG_W/measure-objects"
}
STAGES="$STAGES measure"

# ---- (3.1) the threads of a video that only the processor decodes, on films of ProRes, DNxHD and FFV1 made here
RG_FF_THREADS="--disable-everything --disable-programs --disable-avdevice --disable-avfilter --disable-avformat
  --disable-swscale --disable-swresample --enable-decoder=prores,dnxhd,ffv1 --enable-encoder=prores_ks,dnxhd,ffv1"
ff_threads() { # echoes the prefix
  # shellcheck disable=SC2086
  rg_locked ff-threads rg_ffmpeg "$RG_SHARED/ff-threads" $RG_FF_THREADS > "$RG_SHARED/ff-threads.log" 2>&1 \
    || { cat "$RG_SHARED/ff-threads.log" >&2; return 1; }
  echo "$RG_SHARED/ff-threads/prefix"
}
eval "build_before_threads() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    threads) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -DKODI_TREE="\"$2\"" -I "$2/xbmc" -isystem "$FFTH/include" "$H/threads/threads_test.cpp" \
               "$FFTH/lib/libavcodec.a" "$FFTH/lib/libavutil.a" -lm -pthread -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_threads "$@" ;;
  esac
}
eval "run_before_threads() $(declare -f run | tail -n +2)"
run() { case $1 in threads) timeout 120 "$3/t" ;; *) run_before_threads "$@" ;; esac; }
eval "pass_re_before_threads() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in threads) echo '^THREADS PASSED: 51 checks, 0 failed$' ;; *) pass_re_before_threads "$@" ;; esac; }
stage_threads() {
  FFTH=$(ff_threads) || rg_fail "the FFmpeg of threads_test not built"
  check threads
  mutants threads
  mutants_clean
}
STAGES="$STAGES threads"

# ---- (3.1) a film listed as the folder of its versions: selected and queued as the one film that it is
eval "build_before_filmversions() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    filmversions) mkdir -p "$3" && { $RG_PY "$H/library/filmversions_gen.py" "$2" "$3" &&
                    $CXX ${WERR:-} $SAN -I "$3" "$H/library/filmversions_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_filmversions "$@" ;;
  esac
}
eval "run_before_filmversions() $(declare -f run | tail -n +2)"
run() { case $1 in filmversions) timeout 60 "$3/t" ;; *) run_before_filmversions "$@" ;; esac; }
eval "pass_re_before_filmversions() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in filmversions) echo '^FILM VERSIONS PASSED: 71 checks, 0 failed$' ;; *) pass_re_before_filmversions "$@" ;; esac; }
stage_filmversions() {
  check filmversions
  mutants filmversions
  mutants_clean
}
STAGES="$STAGES filmversions"

# ---- (3.1.1) the versions and the extras of a movie that is not in the library
eval "build_before_assets() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    assets) mkdir -p "$3" && { $RG_PY "$H/library/assets_gen.py" "$2" "$3" &&
              $CXX ${WERR:-} $SAN -I "$3" "$H/library/assets_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_assets "$@" ;;
  esac
}
eval "run_before_assets() $(declare -f run | tail -n +2)"
run() { case $1 in assets) timeout 60 "$3/t" ;; *) run_before_assets "$@" ;; esac; }
eval "pass_re_before_assets() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in assets) echo '^ASSETS PASSED: 25 checks, 0 failed$' ;; *) pass_re_before_assets "$@" ;; esac; }
stage_assets() {
  local K X=packages/mediacenter/kodi-theme-Hades/overlay/xml/DialogVideoInfo.xml E=addons/skin.estuary/xml/DialogVideoInfo.xml T=$RG_W/assets-skins
  check assets
  mutants assets
  mutants_clean
  K=$(rg_kodi) || rg_fail "Kodi tree"
  rg_le_tree "$T" $X
  if $RG_PY "$H/library/assets_gen.py" --skin "$K/$E" "$T/$X" > "$T/log" 2>&1; then
    rg_item assets.skins PASSED "the two skins offer them only of a movie of the library"
  else rg_item assets.skins FAILED "$(grep -m1 '^FAIL' "$T/log" | cut -c1-200)"; fi
  sed 's/ + !String.IsEmpty(ListItem.DBID)//' "$T/$X" > "$T/without.xml"
  if $RG_PY "$H/library/assets_gen.py" --skin "$K/$E" "$T/without.xml" > "$T/log" 2>&1; then
    rg_item assets.skins-of-any-movie FAILED "nothing fails"
  else rg_item assets.skins-of-any-movie PASSED "it fails as it must"; fi
  rg_rm "$T"
}
STAGES="$STAGES assets"

# ---- (3.1) the subtitles that "Forced only" shows, and a disc's track chosen while the disc waited
eval "build_before_forcedonly() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    forcedonly) mkdir -p "$3" && { $RG_PY "$H/video/forcedonly_gen.py" "$2" "$3" &&
                  $CXX ${WERR:-} -Wshadow $SAN -I "$3" -I "$2/xbmc/cores/VideoPlayer" "$H/video/forcedonly_test.cpp" -o "$3/t"; } \
                  > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_forcedonly "$@" ;;
  esac
}
eval "run_before_forcedonly() $(declare -f run | tail -n +2)"
run() { case $1 in forcedonly) timeout 60 "$3/t" ;; *) run_before_forcedonly "$@" ;; esac; }
eval "pass_re_before_forcedonly() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in forcedonly) echo '^FORCED ONLY PASSED: 104 checks, 0 failed$' ;; *) pass_re_before_forcedonly "$@" ;; esac; }
stage_forcedonly() {
  check forcedonly
  mutants forcedonly
  mutants_clean
}
STAGES="$STAGES forcedonly"

# ---- (3.1) the audio and the subtitle of a Blu-ray, and a subtitle file over it
eval "build_before_discstreams() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    discstreams) mkdir -p "$3" && { $RG_PY "$H/video/discstreams_gen.py" "$2" "$3" &&
                  $CXX ${WERR:-} -Wshadow $SAN -I "$3" "$H/video/discstreams_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_discstreams "$@" ;;
  esac
}
eval "run_before_discstreams() $(declare -f run | tail -n +2)"
run() { case $1 in discstreams) timeout 60 "$3/t" ;; *) run_before_discstreams "$@" ;; esac; }
eval "pass_re_before_discstreams() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in discstreams) echo '^DISC STREAMS PASSED: 53 checks, 0 failed$' ;; *) pass_re_before_discstreams "$@" ;; esac; }
stage_discstreams() {
  check discstreams
  mutants discstreams
  mutants_clean
}
STAGES="$STAGES discstreams"

# ---- (3.1) the reset of the settings of Hades, and the notices where there is nothing to choose
eval "build_before_resethades() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    resethades) mkdir -p "$3" && { $RG_PY "$H/ux/resethades_gen.py" "$2" "$3" &&
                  $CXX ${WERR:-} -Wshadow $SAN -I "$3" "$H/ux/resethades_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_resethades "$@" ;;
  esac
}
eval "run_before_resethades() $(declare -f run | tail -n +2)"
run() { case $1 in resethades) timeout 60 "$3/t" ;; *) run_before_resethades "$@" ;; esac; }
eval "pass_re_before_resethades() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in resethades) echo '^RESET HADES PASSED: 253 checks, 0 failed$' ;; *) pass_re_before_resethades "$@" ;; esac; }
stage_resethades() {
  check resethades
  mutants resethades
  mutants_clean
}
STAGES="$STAGES resethades"

# ---- (3.1) the sound in the analyser: its meter against EBU Tech 3341 and 3342 (AESoundMeter.cpp), what it says and draws
# (HadesSoundPlan.h), the copy of a track that is passed through, in real time (HadesSound.cpp), and the room of the
# speakers, drawn on llvmpipe (HadesSoundRoom.h, HadesSoundRoomGL.cpp and room.glsl, that the page has too) and alone in
# the GUI over the video (CGUIWindowManager::OnlyThisPart())
eval "build_before_sound() $(declare -f build | tail -n +2)"
build() {
  local X=$2/xbmc A=$H/audio
  case $1 in
    soundmeter|soundplan|soundcopy|soundroom|roompart) mkdir -p "$3" ;;&
    soundmeter) $CXX ${WERR:-} $SAN -I "$X" -isystem "$FFS/include" "$A/sound_meter.cpp" "$X/cores/AudioEngine/Utils/AESoundMeter.cpp" \
                  "$X/cores/AudioEngine/Utils/AEPeqDesign.cpp" "$FFS/lib/libavutil.a" -lm -lpthread -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    soundplan) $CXX ${WERR:-} $SAN -I "$X" -isystem "$FFS/include" "$A/sound_plan.cpp" -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    soundcopy) $CXX ${WERR:-} $SAN -I "$A/sound_stubs" -I "$X" -isystem "$FFS/include" "$A/sound_copy.cpp" \
                 "$X/cores/AudioEngine/Utils/AESoundMeter.cpp" "$X/cores/AudioEngine/Utils/AEPeqDesign.cpp" "$FFS/lib/libavcodec.a" \
                 "$FFS/lib/libswresample.a" "$FFS/lib/libavutil.a" -lm -lpthread -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    soundroom) $CXX ${WERR:-} $SAN -I "$X" -isystem "$GLINC" -isystem "$FFS/include" "$A/sound_room.cpp" \
                 "$X/cores/VideoPlayer/HadesSoundRoomGL.cpp" -o "$3/t" /usr/lib/x86_64-linux-gnu/libEGL.so.1 \
                 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 > "$3/build.log" 2>&1 < /dev/null ;;
    roompart) $RG_PY "$A/room_part_gen.py" "$2" "$3" > "$3/build.log" 2>&1 &&
                $CXX ${WERR:-} $SAN -Wno-unused-function -I "$3" -I "$X" "$A/room_part.cpp" -o "$3/t" >> "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_sound "$@" ;;
  esac
}
eval "run_before_sound() $(declare -f run | tail -n +2)"
run() {
  local page=$H/../../../packages/mediacenter/hades-web/page/room.glsl
  case $1 in
    soundmeter) timeout 300 "$3/t" ;;
    soundplan|soundcopy|roompart) timeout 60 "$3/t" ;;
    soundroom) ASAN_OPTIONS=detect_leaks=0 LIBGL_ALWAYS_SOFTWARE=1 timeout 300 "$3/t" "$H/../hades-web/tests/page/room.txt" \
                 "$2/system/hades/room.glsl" "$H/audio/sound_room.ppm" || return
               cmp "$2/system/hades/room.glsl" "$page" || { echo "FAIL: the TV and the page draw the same room"; return 1; } ;;
    *) run_before_sound "$@" ;;
  esac
}
eval "pass_re_before_sound() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    soundmeter) echo '^SOUND METER PASSED: 143 checks, 0 failed$' ;;
    soundplan) echo '^SOUND PLAN PASSED: 553 checks, 0 failed$' ;;
    soundcopy) echo '^SOUND COPY PASSED: 66 checks, 0 failed$' ;;
    soundroom) echo '^SOUND ROOM PASSED: 651 checks, 0 failed$' ;;
    roompart) echo '^GUI OVER THE VIDEO PASSED: 251 checks, 0 failed$' ;;
    *) pass_re_before_sound "$@" ;;
  esac
}
# (in real time: one at a time)
eval "heavy_before_sound() $(declare -f heavy | tail -n +2)"
heavy() { case $1 in soundcopy) return 0 ;; *) heavy_before_sound "$1" ;; esac; }
stage_sound() {
  FFS=$(ff_audio asan) || rg_fail "the FFmpeg of the audio tests"
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  check soundmeter soundplan soundcopy soundroom roompart
  mutants soundmeter soundplan soundcopy soundroom roompart
  mutants_clean
}
STAGES="$STAGES sound"

# (3.1) the second display that shows the picture of the first one: what it decides (SecondScreenPlan.h), what it draws
# (SecondScreenGL.cpp, with what it reads of HadesScopesGL.cpp, on llvmpipe), what it asks the graphics card
# (SecondOutput.cpp, against a card that the test plays), which renderer a video gets with it, and what is around it
eval "build_before_secondscreen() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    secondplan) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" "$H/secondscreen/second_plan_test.cpp" -o "$3/t" \
                  > "$3/build.log" 2>&1 < /dev/null ;;
    secondgl) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$GLINC" -I "$2/xbmc" "$2/xbmc/windowing/gbm/SecondScreenGL.cpp" \
                "$2/xbmc/cores/VideoPlayer/VideoRenderers/HadesScopesGL.cpp" "$H/secondscreen/second_gl_test.cpp" -o "$3/t" \
                /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2 > "$3/build.log" 2>&1 < /dev/null ;;
    secondprime) mkdir -p "$3" && $RG_PY "$H/secondscreen/second_prime_gen.py" "$2" "$3" > "$3/build.log" 2>&1 < /dev/null &&
                   $CXX ${WERR:-} -Wshadow $SAN -I "$3" "$H/secondscreen/second_prime_test.cpp" -o "$3/t" >> "$3/build.log" 2>&1 < /dev/null ;;
    secondsrc) mkdir -p "$3" && [ -d "$2/xbmc" ] ;;
    secondoutput) mkdir -p "$3" && $CXX ${WERR:-} $SAN -isystem "$DRM/libdrm" -isystem "$DRM" -I "$2/xbmc" -I "$2/xbmc/windowing/gbm" \
                    "$2/xbmc/windowing/gbm/SecondOutput.cpp" "$H/secondscreen/second_output_test.cpp" -pthread -o "$3/t" \
                    > "$3/build.log" 2>&1 < /dev/null ;;
    soundlight) mkdir -p "$3" && $CXX ${WERR:-} $SAN -isystem "$DRM/libdrm" -isystem "$DRM" -I "$H/ux/stub" -I "$2/xbmc" \
                    -I "$2/xbmc/windowing/gbm" "$2/xbmc/windowing/gbm/SoundLight.cpp" "$H/secondscreen/sound_light_test.cpp" \
                    -pthread -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    soundlightsrc) mkdir -p "$3" && printf '#!/bin/sh\nexec python3 -I %q %q\n' "$H/secondscreen/sound_light_src.py" "$2" > "$3/t" && chmod +x "$3/t" ;;
    *) build_before_secondscreen "$@" ;;
  esac
}
eval "run_before_secondscreen() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    secondplan|secondprime|soundlight|soundlightsrc) timeout 60 "$3/t" ;;
    secondsrc) timeout 60 $RG_PY "$H/secondscreen/second_screen_src.py" "$2" "$H/../../../packages/mediacenter/kodi-theme-Hades/overlay" ;;
    secondoutput) timeout 120 "$3/t" ;;
    secondgl) ASAN_OPTIONS=detect_leaks=0 LIBGL_ALWAYS_SOFTWARE=1 timeout 120 "$3/t" ;;
    *) run_before_secondscreen "$@" ;;
  esac
}
eval "pass_re_before_secondscreen() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in secondplan|secondgl|secondoutput|secondprime|secondsrc|soundlight|soundlightsrc) echo '^PASSED$' ;; *) pass_re_before_secondscreen "$@" ;; esac; }
eval "fail_re_before_secondscreen() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in secondplan|secondgl|secondoutput|secondprime|secondsrc|soundlight|soundlightsrc) echo '^FAIL: ' ;; *) fail_re_before_secondscreen "$@" ;; esac; }
stage_secondscreen() {
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  DRM=$(drminc) || rg_fail "no libdrm headers in the build folder"
  check secondplan secondgl secondoutput secondprime secondsrc soundlight soundlightsrc
  mutants secondplan secondgl secondoutput secondprime secondsrc soundlight soundlightsrc
  mutants_clean
}
STAGES="$STAGES secondscreen"

# ---- (3.1) what the player does with its own seeks and its clock, each with the code of the tree (video/<test>_gen.py)
# <test>:<its headers in the tree>:<what it must say>
PLAYBACK_TESTS=("ownseek::OWN SEEK PASSED: 214 checks" "sounddelay:xbmc:SOUND DELAY PASSED: 123 checks"
  "soundsteps:xbmc:SOUND STEPS PASSED: 48 checks" "sharedtime:xbmc:SHARED TIME PASSED: 83 checks"
  "stereopair:xbmc:STEREO PAIR PASSED: 305 checks"
  "discpause:xbmc:DISC PAUSE PASSED: 42 checks" "dtsnotice:xbmc:DTS NOTICE PASSED: 77 checks"
  "trackline:xbmc:TRACK LINE PASSED: 18 checks"
  "discmenu:xbmc:DISC MENU PASSED: 69 checks" "disckeys:xbmc:DISC KEYS PASSED: 20 checks"
  "bitmapcolour:xbmc:BITMAP COLOUR PASSED: 55 checks"
  "discread::DISC READ PASSED: 34 checks" "streamsaid::STREAM SAID PASSED: 33 checks"
  "joinstart:xbmc:JOIN START PASSED: 18 checks")
playback_test() { # <test>: headers and verdict, in TREE_INC and SAYS
  local row
  for row in "${PLAYBACK_TESTS[@]}"; do
    [ "${row%%:*}" = "$1" ] || continue
    row=${row#*:}
    TREE_INC=${row%%:*} SAYS=${row#*:}
    return 0
  done
  return 1
}
eval "build_before_playback() $(declare -f build | tail -n +2)"
build() {
  local TREE_INC SAYS
  playback_test "$1" || { build_before_playback "$@"; return; }
  local -a more=()
  local o=$2/xbmc/cores/VideoPlayer/DVDCodecs/Overlay
  case $1 in
    # (not with -Werror: Kodi's DVDOverlay.h as it is)
    stereopair) more=(-Wno-error -DTARGET_POSIX -DTARGET_LINUX -I "$2/xbmc/platform/posix" "$o/DVDOverlayCodecFFmpegUtils.cpp"
                      "$o/DVDOverlayStereoUtils.cpp") ;;
    bitmapcolour) more=(-Wno-error -DTARGET_POSIX -DTARGET_LINUX -I "$2/xbmc/platform/posix" -I "$GLINC"
                        /usr/lib/x86_64-linux-gnu/libEGL.so.1 /usr/lib/x86_64-linux-gnu/libGLESv2.so.2) ;;
    streamsaid) more=(-I "$(ffinc)") ;;
  esac
  mkdir -p "$3" && { $RG_PY "$H/video/$1_gen.py" "$2" "$3" &&
    $CXX ${WERR:-} -Wshadow $SAN -I "$3" ${TREE_INC:+-I "$2/$TREE_INC"} "${more[@]}" "$H/video/$1_test.cpp" -o "$3/t"; } \
    > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_playback() $(declare -f run | tail -n +2)"
run() { local TREE_INC SAYS; if playback_test "$1"; then timeout 60 "$3/t"; else run_before_playback "$@"; fi; }
eval "pass_re_before_playback() $(declare -f pass_re | tail -n +2)"
pass_re() { local TREE_INC SAYS; if playback_test "$1"; then echo "^$SAYS, 0 failed\$"; else pass_re_before_playback "$@"; fi; }
stage_playback() {
  GLINC=$(rg_glinc) || rg_fail "no GLES headers in the build folder"
  check ownseek sounddelay soundsteps sharedtime stereopair discpause dtsnotice trackline discmenu disckeys bitmapcolour \
    discread streamsaid joinstart
  mutants ownseek sounddelay soundsteps sharedtime stereopair discpause dtsnotice trackline discmenu disckeys bitmapcolour \
    discread streamsaid joinstart
  mutants_clean
  check_summary song-or-game ux/song_or_game '19 files that are songs or games, 4 changes seen' \
    'songs and games: 19 checks, 0 failed; 4 changes seen'
  check_summary field-times video/field_times '10 streams whose frames are two pictures, 5 changes seen' \
    'the two pictures of a frame: 10 checks, 0 failed; 5 changes seen'
}
STAGES="$STAGES playback"

# (3.1) the look that the user chooses for the skin: its colours in OKLCH, always readable, its codes and its shapes
# (guilib/HadesPalette.h and HadesStyle.h, look/look_test.cpp), and the same tones where they are written again: in the
# skin and in the page of the phone (look/tones_check.py); and every picture asks once which one it is (look/first_look.py)
eval "build_before_look() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    look) mkdir -p "$3" && $CXX ${WERR:-} -Wshadow $SAN -I "$2/xbmc" "$H/look/look_test.cpp" -o "$3/t" > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_look "$@" ;;
  esac
}
eval "run_before_look() $(declare -f run | tail -n +2)"
run() {
  local P=$H/../../../packages/mediacenter
  case $1 in
    look) timeout 100 "$3/t" "$H/look/cases.tsv" "$P/kodi-theme-Hades/overlay/colors" &&
            timeout 30 $RG_PY "$H/look/tones_check.py" "$3/t" "$P/kodi-theme-Hades/overlay/xml" "$P/hades-web/page/palette.js" &&
            timeout 30 $RG_PY "$H/look/first_look.py" "$2" &&
            timeout 100 $RG_PY "$H/look/ground_gl.py" "$2/system/shaders/GLES/2.0/gles_hades_ground.frag" ;;
    *) run_before_look "$@" ;;
  esac
}
eval "pass_re_before_look() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in look) echo '^the backgrounds: [0-9]* checks, 0 failed' ;; *) pass_re_before_look "$@" ;; esac; }
eval "fail_re_before_look() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in look) echo '^FAIL: ' ;; *) fail_re_before_look "$@" ;; esac; }
stage_look() {
  check look
  mutants look
  mutants_clean
}
STAGES="$STAGES look"

# ---- (3.1) those who are announced to, as they leave: the CEC adapter and the AirPlay server with Kodi's own threads
eval "build_before_announcers() $(declare -f build | tail -n +2)"
build() {
  case $1 in
    cecthreads|airplaythreads)
      mkdir -p "$3" && CEC=$CEC FMT=$FMT "$H/announcers/build.sh" "${1%threads}" "$2" "$3" $CXX ${WERR:-} $SAN \
        > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_announcers "$@" ;;
  esac
}
eval "run_before_announcers() $(declare -f run | tail -n +2)"
run() { case $1 in cecthreads|airplaythreads) timeout 240 "$3/t" ;; *) run_before_announcers "$@" ;; esac; }
eval "pass_re_before_announcers() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    cecthreads) echo '^CEC THREADS PASSED: 19 cases, 0 failed$' ;;
    airplaythreads) echo '^AIRPLAY THREADS PASSED: 4 cases, 0 failed$' ;;
    *) pass_re_before_announcers "$@" ;;
  esac
}
eval "fail_re_before_announcers() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in cecthreads|airplaythreads) echo '^FAIL: ' ;; *) fail_re_before_announcers "$@" ;; esac; }
stage_announcers() {
  CEC=$(cecinc) || rg_fail "the libcec headers of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -n "$FMT" ] || rg_fail "the fmt headers of the build folder"
  check cecthreads airplaythreads
  mutants cecthreads airplaythreads
  mutants_clean
}
STAGES="$STAGES announcers"

# ---- (3.1) the steps of the thread that prepares VAAPI's pictures, and an event that is asked without waiting
eval "build_before_vaapisteps() $(declare -f build | tail -n +2)"
build() {
  local X=$2/xbmc GT=${GT:-}
  local kodi="-w -pthread -DTARGET_POSIX -DTARGET_LINUX -DFMT_HEADER_ONLY -I $H/announcers/stub -I $H/jobs/stubs/commons \
    -I $H/audio/stubs -I $X -I $X/platform/linux -I $X/platform/posix -isystem ${FMT:-}"
  local threads="$X/threads/Event.cpp $X/threads/Thread.cpp $X/platform/linux/threads/ThreadImplLinux.cpp \
    $X/platform/posix/threads/RecursiveMutex.cpp $X/commons/Exception.cpp -ldl"
  case $1 in
    vaapisteps) mkdir -p "$3" && { $RG_PY "$H/fix/vaapi_steps_gen.py" "$2" "$3" &&
        $CXX $SAN -fno-access-control -I "$3" $kodi "$H/fix/vaapi_steps_test.cpp" "$X/utils/ActorProtocol.cpp" $threads \
          -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    events) mkdir -p "$3" && { GT=$(gtest) && $CXX $SAN $kodi -isystem "$GT" "$X/threads/test/TestEvent.cpp" $threads \
        "$RG_SHARED/gtest/main.o" "$RG_SHARED/gtest/gtest-all.o" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null ;;
    *) build_before_vaapisteps "$@" ;;
  esac
}
eval "run_before_vaapisteps() $(declare -f run | tail -n +2)"
run() { case $1 in vaapisteps|events) timeout 120 "$3/t" ;; *) run_before_vaapisteps "$@" ;; esac; }
eval "pass_re_before_vaapisteps() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    vaapisteps) echo '^VAAPI STEPS PASSED: 11 checks, 0 failed$' ;;
    events) echo '^\[  PASSED  \] 17 tests\.$' ;;
    *) pass_re_before_vaapisteps "$@" ;;
  esac
}
eval "fail_re_before_vaapisteps() $(declare -f fail_re | tail -n +2)"
fail_re() {
  case $1 in
    vaapisteps) echo '^FAIL: ' ;;
    events) echo '^\[  FAILED  \] .+ \([0-9]+ ms\)$' ;;
    *) fail_re_before_vaapisteps "$@" ;;
  esac
}
stage_vaapisteps() {
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -n "$FMT" ] || rg_fail "the fmt headers of the build folder"
  check vaapisteps events
  mutants vaapisteps events
  mutants_clean
}
STAGES="$STAGES vaapisteps"

# ---- (3.1) a stream that goes from HDR10 to HLG or SDR and back: what is adapted to the display, and what goes out as
# Dolby Vision made here
eval "build_before_adaptcolour() $(declare -f build | tail -n +2)"
build() {
  [ "$1" = adaptcolour ] || { build_before_adaptcolour "$@"; return; }
  local ff
  mkdir -p "$3" && { ff=$(ffinc) && $RG_PY "$H/output/adaptcolour_gen.py" "$2" "$3" &&
    $CXX -Wno-unused-parameter ${WERR:-} $SAN -I "$3" -I "$2/xbmc" -isystem "$ff" "$H/output/adaptcolour_test.cpp" \
      -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_adaptcolour() $(declare -f run | tail -n +2)"
run() { case $1 in adaptcolour) timeout 60 "$3/t" ;; *) run_before_adaptcolour "$@" ;; esac; }
eval "pass_re_before_adaptcolour() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in adaptcolour) echo '^ADAPT COLOUR PASSED: 22 checks, 0 failed$' ;; *) pass_re_before_adaptcolour "$@" ;; esac; }
eval "fail_re_before_adaptcolour() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in adaptcolour) echo '^FAIL: ' ;; *) fail_re_before_adaptcolour "$@" ;; esac; }
stage_adaptcolour() {
  check adaptcolour
  mutants adaptcolour
  mutants_clean
}
STAGES="$STAGES adaptcolour"

# ---- (3.1) a film whose file says a rounded shape ("1.85" for 3840x2080) drawn pixel for pixel: SquarePixels.h of the tree,
# with the sums that place a picture on the screen; with the shape as the file says it, as before, it must fail
eval "build_before_squarepixels() $(declare -f build | tail -n +2)"
build() {
  case $1 in squarepixels*) ;; *) build_before_squarepixels "$@"; return ;; esac
  mkdir -p "$3" && { $CXX ${WERR:-} $([ $1 = squarepixels ] || echo -DOLD_RULE) $SAN -DKODI_TREE="\"$2\"" -I "$2/xbmc" \
      "$H/video/square_pixels_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_squarepixels() $(declare -f run | tail -n +2)"
run() { case $1 in squarepixels*) timeout 60 "$3/t" ;; *) run_before_squarepixels "$@" ;; esac; }
eval "pass_re_before_squarepixels() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in squarepixels*) echo '^SQUARE-PIXELS PASSED' ;; *) pass_re_before_squarepixels "$@" ;; esac; }
eval "fail_re_before_squarepixels() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in squarepixels*) echo '^FAIL: ' ;; *) fail_re_before_squarepixels "$@" ;; esac; }
stage_squarepixels() {
  check squarepixels
  must_fail squarepixels-old-rule exit
  mutants squarepixels
  mutants_clean
}
STAGES="$STAGES squarepixels"

# ---- (3.1) the light on the front of a Steam Machine: LightBar.cpp of the tree without its includes of Kodi, on a folder that
# stands for the LED of the kernel (lightbar/light_bar_test.cpp)
eval "build_before_lightbar() $(declare -f build | tail -n +2)"
build() {
  case $1 in lightbar*) ;; *) build_before_lightbar "$@"; return ;; esac
  mkdir -p "$3" && { sed '/^#include "\(ServiceBroker\|settings\|threads\|utils\)/d' "$2/xbmc/platform/linux/LightBar.h" > "$3/LightBar.h" &&
    sed '/^#include "/d' "$2/xbmc/platform/linux/LightBar.cpp" > "$3/LightBar.cpp" &&
    $CXX ${WERR:-} $SAN -I "$3" "$H/lightbar/light_bar_test.cpp" -o "$3/t"; } > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_lightbar() $(declare -f run | tail -n +2)"
run() { case $1 in lightbar*) timeout 60 "$3/t" "$2" "$3" ;; *) run_before_lightbar "$@" ;; esac; }
eval "pass_re_before_lightbar() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in lightbar*) echo '^LIGHT-BAR PASSED' ;; *) pass_re_before_lightbar "$@" ;; esac; }
eval "fail_re_before_lightbar() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in lightbar*) echo '^FAIL: ' ;; *) fail_re_before_lightbar "$@" ;; esac; }
stage_lightbar() {
  check lightbar
  mutants lightbar
  mutants_clean
}
STAGES="$STAGES lightbar"

# ---- (3.1.1, issue #84) PCM at the rates that the user heard on an output and its display does not list: what is kept and
# asked (ratesunit, Kodi's tests), how the ALSA sink opens it on a card that stands for the HDA HDMI codec (ratessink), and
# the engine and the test of the menu on the simulated device (ratesengine)
eval "build_before_ratesbeyond() $(declare -f build | tail -n +2)"
build() {
  case $1 in ratesunit|ratessink|ratesengine) ;; *) build_before_ratesbeyond "$@"; return ;; esac
  local K=$2 D=$3 X=$2/xbmc
  mkdir -p "$D" && case $1 in
    ratesunit) $CXX ${WERR:-} $SAN -pthread -I "$X" -I "$GT" "$X/cores/AudioEngine/Utils/test/TestAERatesBeyondEld.cpp" \
                 "$X/cores/AudioEngine/Sinks/test/TestActiveAEBeyondEld.cpp" "$RG_SHARED/gtest/main.o" \
                 "$RG_SHARED/gtest/gtest-all.o" -o "$D/t" ;;
    ratessink) bash "$H/audio/rates/sink_build.sh" "$X" "$D" "$REGRESS_LE_BUILD" ;;
    ratesengine)
      mkdir -p "$D/menu" && cp "$X/settings/HadesRates.cpp" "$X/settings/HadesRates.h" "$D/menu/" &&
        GTO=$RG_SHARED/gtest bash "$H/audio/engine_build.sh" "$K" "$D" asan "$(ff_audio asan)" "$GT" "-I$D/menu" \
          "-I$H/audio/rates/stubs" cores/AudioEngine/Utils/AESpeakerTest.cpp engine_beyond.cpp engine_rates_menu.cpp ;;
  esac > "$D/build.log" 2>&1 < /dev/null
}
eval "run_before_ratesbeyond() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    ratesunit|ratessink) timeout 60 "$3/t" ;;
    # (a mutant is caught by the first test that fails)
    ratesengine) if [ "$2" = "$KT" ]; then timeout 300 "$3/t"; else timeout 300 "$3/t" --gtest_fail_fast; fi ;;
    *) run_before_ratesbeyond "$@" ;;
  esac
}
eval "pass_re_before_ratesbeyond() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    ratesunit) echo '^\[  PASSED  \] 13 tests\.' ;;
    ratessink) echo '^RATES-SINK PASSED [1-9][0-9]* checks' ;;
    ratesengine) echo '^\[  PASSED  \] 25 tests\.' ;;
    *) pass_re_before_ratesbeyond "$@" ;;
  esac
}
eval "fail_re_before_ratesbeyond() $(declare -f fail_re | tail -n +2)"
fail_re() {
  case $1 in
    ratessink) echo '^FAIL: ' ;;
    ratesunit|ratesengine) echo '^\[  FAILED  \] [A-Za-z0-9_]+\.[A-Za-z0-9_]+' ;;
    *) fail_re_before_ratesbeyond "$@" ;;
  esac
}
eval "heavy_before_ratesbeyond() $(declare -f heavy | tail -n +2)"
heavy() { case $1 in ratesengine) return 0 ;; *) heavy_before_ratesbeyond "$1" ;; esac; }
stage_ratesbeyond() {
  # (whole engines: one at a time, and what a mutant does not change is taken from the one before)
  local REGRESS_AUDIO_CACHE
  REGRESS_AUDIO_CACHE=$(mktemp -d "$RG_W/tmp/rates.XXXXXXXX") || rg_fail "audio cache"
  export REGRESS_AUDIO_CACHE RG_JOBS
  GT=$(gtest) || rg_fail "googletest of the build folder"
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -f "$FMT/fmt/format.h" ] || rg_fail "no fmt headers in $REGRESS_LE_BUILD"
  export FMT
  ff_audio asan > /dev/null || rg_fail "the FFmpeg of the audio tests"
  check ratesunit ratessink ratesengine
  mutants ratesunit ratessink ratesengine
  mutants_clean
}
STAGES="$STAGES ratesbeyond"

# ---- (3.1.1) the files of the settings: a save stopped or failing at any of its steps, on a disk with no room too (one of
# its own, where unshare gives a namespace), and what there is in use after one is damaged
eval "build_before_savedfiles() $(declare -f build | tail -n +2)"
build() {
  local t
  case $1 in
    savedfiles|savedfiles-full) t=files ;;
    savedsettings) t=settings ;;
    *) build_before_savedfiles "$@"; return ;;
  esac
  mkdir -p "$3" && XML=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr \
    "$H/settings/build.sh" $t "$2" "$3" $CXX ${WERR:-} $SAN > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_savedfiles() $(declare -f run | tail -n +2)"
run() {
  case $1 in
    savedfiles|savedsettings) timeout 300 "$3/t" "$3/files" ;;
    savedfiles-full) timeout 300 unshare --user --map-root-user --mount "$3/t" "$3/files" full ;;
    *) run_before_savedfiles "$@" ;;
  esac
}
eval "pass_re_before_savedfiles() $(declare -f pass_re | tail -n +2)"
pass_re() {
  case $1 in
    savedfiles) echo '^SAFE FILE PASSED: 98 checks, 0 failed$' ;;
    savedfiles-full) echo '^SAFE FILE FULL PASSED: 8 checks, 0 failed$' ;;
    savedsettings) echo '^KEPT SETTINGS PASSED: 48 checks, 0 failed$' ;;
    *) pass_re_before_savedfiles "$@" ;;
  esac
}
eval "fail_re_before_savedfiles() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in savedfiles*|savedsettings) echo '^FAIL: ' ;; *) fail_re_before_savedfiles "$@" ;; esac; }
stage_savedfiles() {
  check savedfiles savedfiles-full savedsettings
  mutants savedfiles savedfiles-full savedsettings
  mutants_clean
}
STAGES="$STAGES savedfiles"

# ---- (3.1.1) a database that the power going, or a full disk, left with nothing in it: with the SQLite of this machine
eval "build_before_databases() $(declare -f build | tail -n +2)"
build() {
  [ $1 = databases ] || { build_before_databases "$@"; return; }
  mkdir -p "$3" && SQLITE=$REGRESS_LE_BUILD/toolchain/x86_64-libreelec-linux-gnu/sysroot/usr/include \
    "$H/databases/build.sh" "$2" "$3" $CXX ${WERR:-} $SAN > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_databases() $(declare -f run | tail -n +2)"
run() { case $1 in databases) ASAN_OPTIONS="${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=1" timeout 300 "$3/t" "$3/files" ;; *) run_before_databases "$@" ;; esac; }
eval "pass_re_before_databases() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in databases) echo '^DATABASES PASSED: 35 checks, 0 failed$' ;; *) pass_re_before_databases "$@" ;; esac; }
eval "fail_re_before_databases() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in databases) echo '^FAIL: ' ;; *) fail_re_before_databases "$@" ;; esac; }
stage_databases() {
  check databases
  mutants databases
  mutants_clean
}
STAGES="$STAGES databases"

# ---- (3.1.1) the settings, the skin and the profiles, from JSON-RPC while the interface is drawn
eval "build_before_fromoutside() $(declare -f build | tail -n +2)"
build() {
  local san=$SAN
  case $1 in fromoutside) ;; fromoutside-tsan) san=-fsanitize=thread ;; *) build_before_fromoutside "$@"; return ;; esac
  mkdir -p "$3" && FMT=$FMT "$H/outside/build.sh" "$2" "$3" $CXX ${WERR:-} $san > "$3/build.log" 2>&1 < /dev/null
}
eval "run_before_fromoutside() $(declare -f run | tail -n +2)"
run() { case $1 in fromoutside*) timeout 240 "$3/t" ;; *) run_before_fromoutside "$@" ;; esac; }
eval "pass_re_before_fromoutside() $(declare -f pass_re | tail -n +2)"
pass_re() { case $1 in fromoutside*) echo '^FROM OUTSIDE PASSED: 42 checks, 0 failed$' ;; *) pass_re_before_fromoutside "$@" ;; esac; }
eval "fail_re_before_fromoutside() $(declare -f fail_re | tail -n +2)"
fail_re() { case $1 in fromoutside*) echo '^FAIL: ' ;; *) fail_re_before_fromoutside "$@" ;; esac; }
stage_fromoutside() {
  FMT=$(ls -d "$REGRESS_LE_BUILD"/build/libfmt-*/include 2> /dev/null | sort | tail -n 1)
  [ -n "$FMT" ] || rg_fail "the fmt headers of the build folder"
  check fromoutside fromoutside-tsan
  mutants fromoutside fromoutside-tsan
  mutants_clean
}
STAGES="$STAGES fromoutside"

. "$RG_LIB/run_parts.sh"
rg_parts_main audio mode48 "$STAGES" "$@"
