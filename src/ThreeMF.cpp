// MeshIO Copyright (c) 2019 Andy Maloney <asmaloney@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "ThreeMF.h"

ThreeMFFilter::ThreeMFFilter() :
   // clang-format off
   mioAbstractLoader( {
      "MeshIO 3MF Filter",
      FileIOFilter::DEFAULT_PRIORITY,
      QStringList{ "3mf" },
      "3mf",
      QStringList{ "MeshIO - 3D Manufacturing Format file (*.3mf)" },
      QStringList(),
      Import
   } )
{
}
