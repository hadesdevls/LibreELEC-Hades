// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// TEST ONLY: the matrix that Kodi's YUV shader of GLES takes (m_yuvmat) for a software picture of 4:2:0, made by Kodi's
// own CConvertMatrix (xbmc/cores/VideoPlayer/VideoRenderers/VideoShaders/ConversionMatrix.cpp) with the calls of
// BaseYUV2RGBGLSLShader::SetColParams() and OnEnabled() (YUV2RGBShaderGLES.cpp) for a video that is shown as it is
// (no tone mapping, the same primaries in and out), contrast and black at Kodi's defaults: printed as 16 floats.
// usage: kodi_yuvmat <bt709|bt2020> <bits> <texture bits> <full|limited output>
#include "ConversionMatrix.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

int main(int argc, char** argv)
{
  if (argc < 5)
    return 2;
  const bool b2020 = !strcmp(argv[1], "bt2020");
  CConvertMatrix m;
  m.SetSourceColorPrimaries(b2020 ? AVCOL_PRI_BT2020 : AVCOL_PRI_BT709)
      .SetDestinationColorPrimaries(b2020 ? AVCOL_PRI_BT2020 : AVCOL_PRI_BT709);
  m.SetSourceColorSpace(b2020 ? AVCOL_SPC_BT2020_NCL : AVCOL_SPC_BT709)
      .SetSourceBitDepth(atoi(argv[2]))
      .SetSourceLimitedRange(true)
      .SetSourceTextureBitDepth(atoi(argv[3]));
  m.SetDestinationContrast(1.0f).SetDestinationBlack(0.0f).SetDestinationLimitedRange(!strcmp(argv[4], "limited"));
  Matrix4 y = m.GetYuvMat();
  const float* r = y.ToRaw();
  for (int i = 0; i < 16; ++i)
    printf("%.9g%c", r[i], i == 15 ? '\n' : ' ');
  return 0;
}
