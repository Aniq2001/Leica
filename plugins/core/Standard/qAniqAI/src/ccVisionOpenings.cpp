//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

// The vision openings TRIAL (developer edition only): see ccVisionOpenings.h

#include "ccVisionOpenings.h"

#include <ccPointCloud.h>

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace VisionOpenings
{
	namespace
	{
		QString envOr( const char* name, const QString& fallback )
		{
			const QString v = qEnvironmentVariable( name ).trimmed();
			return v.isEmpty() ? fallback : v;
		}

		//! the cloud as a LAS 1.2 file, point format 2 (real coordinates, its colours), every n-th point
		bool writeLas( const ccPointCloud* cloud, const QString& path, size_t maxPoints )
		{
			const unsigned n = cloud->size();
			if ( n == 0 ) return false;
			const size_t step = std::max<size_t>( 1, ( n + maxPoints - 1 ) / std::max<size_t>( 1, maxPoints ) );
			const size_t m = ( n + step - 1 ) / step;
			double mn[3] = { std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max() };
			double mx[3] = { -mn[0], -mn[1], -mn[2] };
			for ( unsigned i = 0; i < n; i += static_cast<unsigned>( step ) )
			{
				const CCVector3d G = cloud->toGlobal3d( *cloud->getPoint( i ) );
				for ( int k = 0; k < 3; ++k ) { mn[k] = std::min( mn[k], G.u[k] ); mx[k] = std::max( mx[k], G.u[k] ); }
			}
			QFile f( path );
			if ( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) ) return false;
			unsigned char h[227];
			std::memset( h, 0, sizeof( h ) );
			std::memcpy( h, "LASF", 4 );
			h[24] = 1; h[25] = 2;
			std::memcpy( h + 26, "Leica Cloud Mapper", 18 );
			std::memcpy( h + 58, "Leica Cloud Mapper vision trial", 31 );
			auto put16 = [&]( int at, unsigned v ) { h[at] = static_cast<unsigned char>( v & 0xFF ); h[at + 1] = static_cast<unsigned char>( ( v >> 8 ) & 0xFF ); };
			auto put32 = [&]( int at, unsigned v ) { for ( int k = 0; k < 4; ++k ) h[at + k] = static_cast<unsigned char>( ( v >> ( 8 * k ) ) & 0xFF ); };
			auto putD = [&]( int at, double v ) { std::memcpy( h + at, &v, 8 ); };
			put16( 94, 227 );            // header size
			put32( 96, 227 );            // offset to the points
			put32( 100, 0 );             // no VLRs
			h[104] = 2;                  // point format 2
			put16( 105, 26 );
			put32( 107, static_cast<unsigned>( m ) );
			put32( 111, static_cast<unsigned>( m ) );
			const double scale = 0.001;
			for ( int k = 0; k < 3; ++k ) putD( 131 + 8 * k, scale );
			for ( int k = 0; k < 3; ++k ) putD( 155 + 8 * k, mn[k] );
			putD( 179, mx[0] ); putD( 187, mn[0] ); putD( 195, mx[1] ); putD( 203, mn[1] ); putD( 211, mx[2] ); putD( 219, mn[2] );
			f.write( reinterpret_cast<const char*>( h ), sizeof( h ) );
			const bool rgb = cloud->hasColors();
			std::vector<unsigned char> buf;
			buf.reserve( 26 * 65536 );
			for ( unsigned i = 0; i < n; i += static_cast<unsigned>( step ) )
			{
				const CCVector3d G = cloud->toGlobal3d( *cloud->getPoint( i ) );
				unsigned char r[26];
				std::memset( r, 0, sizeof( r ) );
				for ( int k = 0; k < 3; ++k )
				{
					const int v = static_cast<int>( std::llround( ( G.u[k] - mn[k] ) / scale ) );
					std::memcpy( r + 4 * k, &v, 4 );
				}
				r[14] = 0x09; // (one return of one)
				if ( rgb )
				{
					const ccColor::Rgba& c = cloud->getPointColor( i );
					const unsigned short cr = static_cast<unsigned short>( c.r * 256 ), cg = static_cast<unsigned short>( c.g * 256 ), cb = static_cast<unsigned short>( c.b * 256 );
					std::memcpy( r + 20, &cr, 2 ); std::memcpy( r + 22, &cg, 2 ); std::memcpy( r + 24, &cb, 2 );
				}
				buf.insert( buf.end(), r, r + 26 );
				if ( buf.size() >= 26 * 65536 ) { f.write( reinterpret_cast<const char*>( buf.data() ), static_cast<qint64>( buf.size() ) ); buf.clear(); }
			}
			if ( !buf.empty() ) f.write( reinterpret_cast<const char*>( buf.data() ), static_cast<qint64>( buf.size() ) );
			return f.error() == QFile::NoError;
		}

		//! the closed POLYLINEs of an ASCII DXF on the finder's layers
		void readDxf( const QString& path, std::vector<Box>& boxes )
		{
			QFile f( path );
			if ( !f.open( QIODevice::ReadOnly | QIODevice::Text ) ) return;
			QTextStream in( &f );
			QStringList lines;
			while ( !in.atEnd() ) lines << in.readLine().trimmed();
			Box cur;
			bool inPoly = false, inVertex = false, keep = false;
			CCVector3d v( 0, 0, 0 );
			for ( int i = 0; i + 1 < lines.size(); i += 2 )
			{
				const QString code = lines[i], value = lines[i + 1];
				if ( code == "0" )
				{
					if ( inVertex ) { cur.corners.push_back( v ); inVertex = false; }
					if ( value == "POLYLINE" ) { inPoly = true; keep = false; cur = Box(); }
					else if ( value == "VERTEX" && inPoly ) { inVertex = true; v = CCVector3d( 0, 0, 0 ); }
					else if ( value == "SEQEND" && inPoly )
					{
						if ( keep && cur.corners.size() >= 3 ) boxes.push_back( cur );
						inPoly = false;
					}
					continue;
				}
				if ( code == "8" && inPoly && !inVertex )
				{
					keep = value.startsWith( "CV_" );
					cur.kind = value == "CV_DOORS" ? 1 : value == "CV_ARCHES" ? 2 : 0;
				}
				if ( inVertex )
				{
					if ( code == "10" ) v.x = value.toDouble();
					else if ( code == "20" ) v.y = value.toDouble();
					else if ( code == "30" ) v.z = value.toDouble();
				}
			}
		}
	}

	Settings Defaults()
	{
		Settings s;
		s.python  = envOr( "LCM_VISION_PYTHON", QStringLiteral( "C:/cc-git/deps/cmvision-env/Scripts/python.exe" ) );
		s.script  = envOr( "LCM_VISION_SCRIPT", QStringLiteral( "C:/cc-git/deps/cmvision-code/cm_openings.py" ) );
		s.weights = envOr( "LCM_VISION_WEIGHTS", QStringLiteral( "C:/cc-git/deps/cmvision-weights/sam2.1_hiera_small.pt" ) );
		s.gpuLock = envOr( "LCM_GPU_LOCK", QStringLiteral( "C:/cc-git/deps/cmvision-gpu.lock" ) );
		s.px      = envOr( "LCM_VISION_PX", QStringLiteral( "0" ) ).toDouble();
		return s;
	}

	bool Run( const ccPointCloud* cloud, const Settings& s, std::vector<Box>& boxes, QString& note )
	{
		boxes.clear();
		if ( !cloud || cloud->size() < 1000 ) { note = QStringLiteral( "no scan" ); return false; }
		for ( const QString& file : { s.python, s.script, s.weights } )
			if ( !QFileInfo::exists( file ) ) { note = QStringLiteral( "%1 is not on this PC" ).arg( QFileInfo( file ).fileName() ); return false; }
		if ( !cloud->hasColors() ) { note = QStringLiteral( "the scan has no colours (the vision finder needs them)" ); return false; }
		QTemporaryDir dir;
		if ( !dir.isValid() ) { note = QStringLiteral( "no temporary folder" ); return false; }
		const QString las = dir.filePath( "scan.las" ), out = dir.filePath( "out" );
		if ( !writeLas( cloud, las, s.maxPoints ) ) { note = QStringLiteral( "the scan could not be written for the finder" ); return false; }
		// the shared GPU lock: created for the run only (it must not exist), waited for while another job holds it
		QFile lock( s.gpuLock );
		QElapsedTimer waited;
		waited.start();
		while ( !lock.open( QIODevice::WriteOnly | QIODevice::NewOnly ) )
		{
			if ( waited.elapsed() > 20LL * 60 * 1000 ) { note = QStringLiteral( "the GPU stayed busy (%1) for 20 minutes" ).arg( s.gpuLock ); return false; }
			QThread::msleep( 2000 );
		}
		lock.write( "Leica Cloud Mapper vision openings trial\n" );
		lock.close();
		QProcess p;
		p.setWorkingDirectory( dir.path() );
		p.setProcessChannelMode( QProcess::MergedChannels );
		// the wall pictures' pixel: 5 cm on a dense scan, coarser on a sparse one (1.25 / the square root of the points a square metre of
		// its plan, 5 to 15 cm) - St Peter's drone scan, 170 points a m2: 8 boxes at 5 cm, 87 at 10 cm
		double px = s.px;
		if ( px <= 0.0 )
		{
			const ccBBox box = const_cast<ccPointCloud*>( cloud )->getOwnBB();
			const CCVector3 d = box.maxCorner() - box.minCorner();
			const double area = std::max( 1.0, static_cast<double>( d.x ) * d.y );
			px = std::max( 0.05, std::min( 0.15, 1.25 / std::sqrt( std::max( 1.0, cloud->size() / area ) ) ) );
			px = std::round( px * 100.0 ) / 100.0;
		}
		p.start( s.python, { s.script, las, out, "--sam", s.weights, "--px", QString::number( px, 'f', 2 ) } );
		const bool started = p.waitForStarted( 60000 );
		const bool finished = started && p.waitForFinished( s.timeoutMinutes * 60 * 1000 );
		if ( !finished ) p.kill();
		QFile::remove( s.gpuLock );
		if ( !finished || p.exitCode() != 0 )
		{
			note = QStringLiteral( "the finder did not finish (%1)" ).arg( QString::fromLocal8Bit( p.readAll() ).right( 300 ).simplified() );
			return false;
		}
		readDxf( QDir( out ).filePath( "openings.dxf" ), boxes );
		note = QStringLiteral( "%1 boxes from %2 (pictures at %3 cm)" ).arg( boxes.size() ).arg( QFileInfo( s.script ).fileName() ).arg( std::lround( px * 100.0 ) );
		return true;
	}
}
