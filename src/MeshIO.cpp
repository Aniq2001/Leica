// Copyright © 2019 Andy Maloney <asmaloney@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "MeshIO.h"

#include "COLLADA.h"
#include "IFC.h"
#include "FBX.h"
#include "ThreeDS.h"
#include "ThreeMF.h"

// Must be positioned last, otherwise it conflicts with a Qt header
#include "assimp/version.h"

MeshIO::MeshIO( QObject *parent ) : QObject( parent ), ccIOPluginInterface( ":/asmaloney/MeshIO/info.json" )
{
   const QString cAssimpVer = QStringLiteral( "[MeshIO] Using Assimp %1.%2 (%3-%4)" )
                                 .arg( QString::number( aiGetVersionMajor() ), QString::number( aiGetVersionMinor() ) )
                                 .arg( aiGetVersionRevision(), 0, 16 )
                                 .arg( aiGetBranchName() );

   ccLog::Print( cAssimpVer );
}

void MeshIO::registerCommands( ccCommandLineInterface *inCmdLine )
{
   Q_UNUSED( inCmdLine );
}

ccIOPluginInterface::FilterList MeshIO::getFilters()
{
   // clang-format off
   return {
      // (Leica Cloud Mapper: no glTF here - Leica reads GLB / glTF itself, with the map offset it saves; FBX, 3DS and 3MF added)
      FileIOFilter::Shared( new COLLADAFilter ),
      FileIOFilter::Shared( new IFCFilter ),
      FileIOFilter::Shared( new FBXFilter ),
      FileIOFilter::Shared( new ThreeDSFilter ),
      FileIOFilter::Shared( new ThreeMFFilter ),
   };
}
