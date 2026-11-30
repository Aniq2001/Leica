// MeshIO Copyright (c) 2019 Andy Maloney <asmaloney@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "ThreeDS.h"

ThreeDSFilter::ThreeDSFilter() :
   // clang-format off
   mioAbstractLoader( {
      "MeshIO 3DS Filter",
      FileIOFilter::DEFAULT_PRIORITY,
      QStringList{ "3ds" },
      "3ds",
      QStringList{ "MeshIO - 3D Studio file (*.3ds)" },
      QStringList(),
      Import
   } )
{
}
