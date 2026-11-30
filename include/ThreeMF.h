#pragma once
// MeshIO Copyright (c) 2019 Andy Maloney <asmaloney@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause
// (Leica Cloud Mapper, 30 Nov 2026: 3D Manufacturing Format file read through Assimp, for laying a model over a scan)

#include "mioAbstractLoader.h"

class ThreeMFFilter final : public mioAbstractLoader
{
public:
   ThreeMFFilter();
};
