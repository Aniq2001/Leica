// MeshIO Copyright (c) 2019 Andy Maloney <asmaloney@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "FBX.h"

FBXFilter::FBXFilter() :
   // clang-format off
   mioAbstractLoader( {
      "MeshIO FBX Filter",
      FileIOFilter::DEFAULT_PRIORITY,
      QStringList{ "fbx" },
      "fbx",
      QStringList{ "MeshIO - Autodesk FBX file (*.fbx)" },
      QStringList(),
      Import
   } )
{
}
