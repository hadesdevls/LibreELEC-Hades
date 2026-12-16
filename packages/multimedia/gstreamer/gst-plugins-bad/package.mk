# SPDX-License-Identifier: GPL-2.0-only
# Copyright (C) 2022-present Team LibreELEC (https://libreelec.tv)

PKG_NAME="gst-plugins-bad"
PKG_VERSION="1.28.10"
PKG_SHA256="d1f977b31a955f2e4056bf76e4140aedb6514dd4ac6cf827677053b6778b37ae"
PKG_LICENSE="LGPL-2.1-or-later"
PKG_SITE="https://gstreamer.freedesktop.org/modules/gst-plugins-bad.html"
PKG_URL="https://gstreamer.freedesktop.org/src/gst-plugins-bad/${PKG_NAME}-${PKG_VERSION}.tar.xz"
PKG_DEPENDS_TARGET="toolchain gst-plugins-base"
PKG_LONGDESC="GStreamer Bad Plug-ins is a set of plug-ins that aren't up to par compared to the rest."

if [ "${BLUETOOTH_SUPPORT}" = "yes" ]; then
  # Hades: the aptX (and aptX HD) and LDAC codecs that PulseAudio's codecs of Bluetooth use
  PKG_DEPENDS_TARGET+=" ldacBT libfreeaptx"
  PKG_GST_PLUGINS_BAD_BT_CODECS="-Dldac=enabled -Dopenaptx=enabled"
else
  PKG_GST_PLUGINS_BAD_BT_CODECS="-Dldac=disabled -Dopenaptx=disabled"
fi

# Hades: only what the image uses. That is libgstcodecparsers, which nvidia-vaapi-driver links
# against, and, with Bluetooth, the ldac and openaptx plugins, which PulseAudio loads by their
# path (GStreamer is built without a registry here, so no plugin is found any other way). The
# plugins that the list below did not name were built all the same (meson features default to
# auto), and nothing used them. codecalpha and videoparsersbad ask for libgstpbutils and
# insertbin for libgstinsertbin (removed below), which the image does not have, so they could
# not even load; mse (with its library, which asks for libgstapp, there only with Bluetooth),
# codectimestamper, hip, qsv (with the libgstva it builds), tensordecoders and unixfd loaded
# and had no user. libgstplay asks for libgstpbutils too, and libgstanalytics and libgstcuda
# have no user; the three are built whatever the options, so they go with the libraries
# removed after the install.
PKG_GST_PLUGINS_BAD_UNUSED="-Dcodecalpha=disabled \
                            -Dcodectimestamper=disabled \
                            -Dhip=disabled \
                            -Dinsertbin=disabled \
                            -Dmse=disabled \
                            -Dqsv=disabled \
                            -Dtensordecoders=disabled \
                            -Dunixfd=disabled"

pre_configure_target() {
  PKG_MESON_OPTS_TARGET="-Dgst_play_tests=false \
                         -Daccurip=disabled \
                         -Dadpcmdec=disabled \
                         -Dadpcmenc=disabled \
                         -Daiff=disabled \
                         -Dasfmux=disabled \
                         -Daudiobuffersplit=disabled \
                         -Daudiofxbad=disabled \
                         -Daudiolatency=disabled \
                         -Daudiomixmatrix=disabled \
                         -Daudiovisualizers=disabled \
                         -Dautoconvert=disabled \
                         -Dbayer=disabled \
                         -Dcamerabin2=disabled \
                         -Dcoloreffects=disabled \
                         -Ddebugutils=disabled \
                         -Ddvbsubenc=disabled \
                         -Ddvbsuboverlay=disabled \
                         -Ddvdspu=disabled \
                         -Dfaceoverlay=disabled \
                         -Dfestival=disabled \
                         -Dfieldanalysis=disabled \
                         -Dfreeverb=disabled \
                         -Dfrei0r=disabled \
                         -Dgaudieffects=disabled \
                         -Dgdp=disabled \
                         -Dgeometrictransform=disabled \
                         -Did3tag=disabled \
                         -Dinter=disabled \
                         -Dinterlace=disabled \
                         -Divfparse=disabled \
                         -Divtc=disabled \
                         -Djp2kdecimator=disabled \
                         -Djpegformat=disabled \
                         -Dlibrfb=disabled \
                         -Dmidi=disabled \
                         -Dmpegdemux=disabled \
                         -Dmpegpsmux=disabled \
                         -Dmpegtsdemux=disabled \
                         -Dmpegtsmux=disabled \
                         -Dmxf=disabled \
                         -Dnetsim=disabled \
                         -Donvif=disabled \
                         -Dpcapparse=disabled \
                         -Dpnm=disabled \
                         -Dproxy=disabled \
                         -Drawparse=disabled \
                         -Dremovesilence=disabled \
                         -Drist=disabled \
                         -Drtmp2=disabled \
                         -Drtp=disabled \
                         -Dsdp=disabled \
                         -Dsegmentclip=disabled \
                         -Dsiren=disabled \
                         -Dsmooth=disabled \
                         -Dspeed=disabled \
                         -Dsubenc=disabled \
                         -Dswitchbin=disabled \
                         -Dtimecode=disabled \
                         -Dvideofilters=disabled \
                         -Dvideoframe_audiolevel=disabled \
                         -Dvideoparsers=disabled \
                         -Dvideosignal=disabled \
                         -Dvmnc=disabled \
                         -Dopencv=disabled \
                         -Dwayland=disabled \
                         -Dx11=disabled \
                         -Daes=disabled \
                         -Daom=disabled \
                         -Davtp=disabled \
                         -Dandroidmedia=disabled \
                         -Dapplemedia=disabled \
                         -Dassrender=disabled \
                         -Dbluez=disabled \
                         ${PKG_GST_PLUGINS_BAD_BT_CODECS} \
                         ${PKG_GST_PLUGINS_BAD_UNUSED} \
                         -Dbs2b=disabled \
                         -Dbz2=disabled \
                         -Dchromaprint=disabled \
                         -Dclosedcaption=disabled \
                         -Dcolormanagement=disabled \
                         -Dcurl=disabled \
                         -Dcurl-ssh2=disabled \
                         -Dd3dvideosink=disabled \
                         -Dd3d11=disabled \
                         -Ddash=disabled \
                         -Ddc1394=disabled \
                         -Ddecklink=disabled \
                         -Ddirectfb=disabled \
                         -Ddirectsound=disabled \
                         -Ddtls=disabled \
                         -Ddts=disabled \
                         -Ddvb=disabled \
                         -Dfaac=disabled \
                         -Dfaad=disabled \
                         -Dfbdev=disabled \
                         -Dfdkaac=disabled \
                         -Dflite=disabled \
                         -Dfluidsynth=disabled \
                         -Dgl=disabled \
                         -Dgme=disabled \
                         -Dgsm=disabled \
                         -Dipcpipeline=disabled \
                         -Diqa=disabled \
                         -Dkms=disabled \
                         -Dladspa=disabled \
                         -Dlibde265=disabled \
                         -Dlv2=disabled \
                         -Dmediafoundation=disabled \
                         -Dmicrodns=disabled \
                         -Dmodplug=disabled \
                         -Dmpeg2enc=disabled \
                         -Dmplex=disabled \
                         -Dmsdk=disabled \
                         -Dmusepack=disabled \
                         -Dneon=disabled \
                         -Dnvcodec=disabled \
                         -Dopenal=disabled \
                         -Dopenexr=disabled \
                         -Dopenh264=disabled \
                         -Dopenjpeg=disabled \
                         -Dopenmpt=disabled \
                         -Dopenni2=disabled \
                         -Dopensles=disabled \
                         -Dopus=disabled \
                         -Dresindvd=disabled \
                         -Drsvg=disabled \
                         -Drtmp=disabled \
                         -Dsbc=disabled \
                         -Dsctp=disabled \
                         -Dshm=disabled \
                         -Dsmoothstreaming=disabled \
                         -Dsndfile=disabled \
                         -Dsoundtouch=disabled \
                         -Dspandsp=disabled \
                         -Dsrt=disabled \
                         -Dsrtp=disabled \
                         -Dsvthevcenc=disabled \
                         -Dteletext=disabled \
                         -Dtinyalsa=disabled \
                         -Dtranscode=disabled \
                         -Dttml=disabled \
                         -Duvch264=disabled \
                         -Dva=disabled \
                         -Dvoaacenc=disabled \
                         -Dvoamrwbenc=disabled \
                         -Dvulkan=disabled \
                         -Dwasapi=disabled \
                         -Dwasapi2=disabled \
                         -Dwebp=disabled \
                         -Dwebrtc=disabled \
                         -Dwebrtcdsp=disabled \
                         -Dwildmidi=disabled \
                         -Dwinks=disabled \
                         -Dwinscreencap=disabled \
                         -Dx265=disabled \
                         -Dzbar=disabled \
                         -Dzxing=disabled \
                         -Dwpe=disabled \
                         -Dmagicleap=disabled \
                         -Dv4l2codecs=disabled \
                         -Dhls=disabled \
                         -Dsctp-internal-usrsctp=disabled \
                         -Dexamples=disabled \
                         -Dtests=disabled \
                         -Dintrospection=disabled \
                         -Dnls=disabled \
                         -Dorc=disabled \
                         -Dglib_debug=disabled \
                         -Dglib_assert=false \
                         -Dglib_checks=false \
                         -Dpackage-name=gst-plugins-bad \
                         -Dpackage-origin=LibreELEC.tv \
                         -Ddoc=disabled"
}

post_makeinstall_target() {
  # clean up
  safe_remove ${INSTALL}/usr/bin
  PKG_GST_PLUGINS_BAD_LIST="libgstadaptivedemux libgstbadaudio libgstbasecamerabinsrc libgstcodecs \
                            libgstinsertbin libgstisoff libgstmpegts libgstphotography libgstplayer \
                            libgstsctp libgsttranscoder libgsturidownloader libgstwebrtc"
  # Hades: and three that nothing in the image uses (see PKG_GST_PLUGINS_BAD_UNUSED)
  PKG_GST_PLUGINS_BAD_LIST+=" libgstanalytics libgstcuda libgstplay"
  for PKG_GST_PLUGINS_BAD in ${PKG_GST_PLUGINS_BAD_LIST}; do
    safe_remove ${INSTALL}/usr/lib/${PKG_GST_PLUGINS_BAD}-1.0*
  done
  safe_remove ${INSTALL}/usr/share
}
