# For skins

LibreELEC Hades publishes what a video is, what goes out to the display and the receiver, and what the display declares, as properties of the Home window, so that any skin or add-on can show them: `$INFO[Window(Home).Property(hades.sum.vbadge)]` in a skin, or `xbmc.getInfoLabel('Window(Home).Property(hades.sum.vbadge)')` in an add-on. They are the values of the player information, worked out by the same code, and are read from what LibreELEC Hades already holds: reading them asks nothing of the graphics card or the kernel.

## The playback summary

Since 2.0 these are published with the player information closed too: once the playback has settled (1.5 seconds after what they say last changed, or 8 seconds after the video began or changed, whichever comes first) and again after each change, never at every frame. With no video, they are all empty.

| Property | What it holds |
| --- | --- |
| `hades.play.state` | Whose the values are: `ready` (the summary of this video, settled), `starting` (a video began, and the values are empty until its summary is published), `changing` (what the summary says changed, and the values still say it until it settles again), or empty with no video |
| `hades.play.id` | A number that changes with each video, the next one of a playlist too |
| `hades.sum.vbadge` | The badge of the picture: `Dolby Vision, FEL`, `Dolby Vision, MEL`, `Dolby Vision, P7`, `Dolby Vision, P5`, `Dolby Vision, P8.1` and the other profiles so, `Dolby Vision`, `HDR10+`, `HDR10`, `HLG` or `SDR` |
| `hades.video.size` | The size of the video, such as `3840x2160` |
| `hades.video.hdr10plus` | `yes` where its frames carry HDR10+ metadata |
| `hades.out.mode` | The mode of the output, such as `3840x2160 @ 23.976 Hz`; with VRR following a video at its own rate, the rate of its flips as measured; in frame packing, the raster that the display gets |
| `hades.out.signal` | What the display is told of the picture: `dv` (native Dolby Vision), `pq`, `hlg`, `hdrgamma` or `sdr` |
| `hades.out.depth` and `hades.out.depthkind` | The bit depth of the output, and how it is known: `reported` by the driver, `fixed` at 8, `upto` a limit, or left to the `driver` |
| `hades.out.linkformat` | The format on the link: `RGB`, `YCbCr 4:4:4`, `YCbCr 4:2:2` or `YCbCr 4:2:0` |
| `hades.out.vrr` | VRR: `follows` (a video at its own rate), `repeats` (each picture shown more than once, below the display's VRR minimum), `dv` (native Dolby Vision, which changes the mode), `on`, `nomode`, `setting`, `held`, `offered`, `none` or `unknown` |
| `hades.out.stereo` and `hades.out.stereo3d` | How a 3D output goes: `fp` (frame packing), `tab`, `sbs` or `other`, empty for 2D; and what a 3D video goes out as there |
| `hades.out.adapt` and `hades.out.adaptpeaks` | HDR10 and HDR10+ adapted to the display: `always`, `brighter`, `notbrighter` or `no`, empty where nothing is to be said; and the peaks, such as `4000 > 800` |
| `hades.sum.abadge` | The badge of the sound, such as `TrueHD Atmos 7.1.2`, `DTS-HD MA 5.1` or `DD+ 5.1, no Atmos` (Atmos decoded here, without its objects) |
| `hades.audio.path` | `bitstream` (passed through), `pcm` (decoded) or `none` |
| `hades.audio.format` | The format passed through |
| `hades.audio.channels`, `hades.audio.rate` and `hades.audio.bits` | What goes out: the channels, the sample rate, and the bits of PCM (`float` for floating point) |
| `hades.audio.why` | Why the sound is decoded: `syncdisplay` (Kodi's *Sync playback to display* keeps it from passing through), `passthroughoff` (passthrough is off) or `codecoff` (passthrough is off for this format) |
| `hades.audio.objects`, `hades.audio.spk` and `hades.audio.spkobj` | The plan of the speakers of the player information: what it says of the objects of the sound, and the speakers that it marks |

`hades.src.*`, `hades.dv.*`, `hades.out.hdrtype` (`dolbyvision`, `hdr10plus`, `hdr10`, `hlg` or `sdr`, from what the driver holds) and `hades.out.eotf` are published as before 2.0.

## What the display declares

Published when Kodi starts, after each hot-plug event and each new output, and when the display is another one; every key is set, empty where it does not apply, and all are empty where no EDID could be read.

| Property | What it holds |
| --- | --- |
| `hades.tv.hdr` | The HDR formats that it declares, such as `HDR10, HLG, HDR10+`, or `none` |
| `hades.tv.dv` and `hades.tv.dvversion` | Its Dolby Vision: `stdll` (Standard and Low-Latency), `std`, `ll`, `old` (only the HDMI 1.4b signaling), `unread` (a block that is not taken) or `none`; and the version of its block |
| `hades.tv.vrrmin` and `hades.tv.vrrmax` | Its VRR range in Hz, or `none` |
| `hades.tv.frl`, `hades.tv.frllanes`, `hades.tv.frlgbps` and `hades.tv.tmdsmhz` | Its fastest link: `frl` with its lanes and Gbps, `tmds` with its MHz, or `none` |
| `hades.tv.features` | `ALLM`, `QMS` and `FreeSync` where it declares them, or `none` |
| `hades.tv.path` and `hades.tv.address` | `direct`, or `through` a sound bar, an AV receiver or a switch, by its HDMI address |
| `hades.tv.audio` | The sound formats that it declares, or `none` |
| `hades.tv.converter` and `hades.tv.converterdv` | The DisplayPort to HDMI converter behind the output, and what *Automatic* does with it for Dolby Vision; empty without a converter |

The player information of LibreELEC Hades for other skins is made from these (`system/hades/`); its files show how a skin can draw them.
