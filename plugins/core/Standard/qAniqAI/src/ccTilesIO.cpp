// OGC 3D Tiles of point clouds and 3D models - see ccTilesIO.h.
//
// Written from the 3D Tiles specification (github.com/CesiumGS/3d-tiles: specification/README.adoc and TileFormats/
// Batched3DModel, PointCloud, FeatureTable, BatchTable) and the 3D Tiles Archive Format 1.3 (github.com/erikdahlstrom/
// 3tz-specification), read 10 Nov 2026:
//  - a tile's byteLength is a multiple of 8; each JSON header is padded with spaces to end on an 8-byte boundary of the
//    tile, each binary body padded to start and end on one; a binary property starts at a multiple of its component's size;
//  - b3dm: the GLB starts on an 8-byte boundary; BATCH_LENGTH = the number of models, a SCALAR _BATCHID on every vertex;
//  - pnts: POINTS_LENGTH > 0, POSITION float32 x 3, RGB uint8 x 3, RTC_CENTER (positions relative to it); per-point
//    properties (intensity, classes) in the batch table, as many as there are points;
//  - glTF is y up: 3D Tiles turns it z up (x, y, z -> x, -z, y) after the glTF nodes' own transforms, then the tile's;
//  - a tile's transform is column-major, from its metres to its parent's (the root's: to ECEF); a box is its centre and
//    its three half axes; geometric errors in metres; children's content inside their parent's volume;
//  - 3tz: a zip (ISO/IEC 21320-1: stored or deflated) with the sizes and CRC in every local header, tileset.json at its
//    root, the index "@3dtilesIndex1@" stored and last in the central directory, no comment: per file the MD5 of its
//    name and its local header's offset (24 bytes), sorted as two little-endian 64-bit numbers.
// Levels of detail: points - an octree, additive refinement (a tile shows an even sample of what is under it, one point
// per cell of 1/128 of its size, its children the rest: every point once); models - an octree of at most 100,000
// triangles a tile, each inner tile a coarser copy of what is under it (vertices of a grid of 1/128 of its size merged,
// their colours averaged) that its children replace when the camera comes closer.

#include "ccTilesIO.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRect>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace
{
	constexpr double kPi = 3.14159265358979323846;

	//! Points: at most this many in a tile without children; an inner tile's sample at most about kMaxSamplePoints
	constexpr size_t kMaxLeafPoints   = 100000;
	constexpr size_t kMaxSamplePoints = 60000;
	//! Models: at most this many triangles in a tile (its children: the rest)
	constexpr size_t kMaxLeafTriangles = 100000;
	//! A coarse tile's grid: 1/128 of its size
	constexpr int kGrid = 128;
	//! Geometric error of a coarse tile, in grid cells: points 4 (a sample's spacing shows as gaps sooner than a shape's
	//! error), models 2 (their colours are averaged over the cells too)
	constexpr double kPointErrorCells = 4.0, kMeshErrorCells = 2.0;
	constexpr int    kMaxDepth        = 20;
	//! Texels a side for a painted triangle: JPEG's own 8 x 8 blocks, so no colour runs into the next triangle's square
	constexpr int kPaintTexels = 8;
	constexpr int kMaxPicture  = 4096;

	//! f( begin, end ) over [0, n) cut into one part a core (at most 16), each on a thread of its own (the last on this
	//! one), and waits for them all. Each part writes only its own points' results, so they are what one loop gives. An
	//! exception in a part (out of memory) is thrown again here once every part has ended
	template <typename F> void inParts( size_t n, F f )
	{
		const unsigned parts = n < 20000 ? 1u : std::max( 1u, std::min( 16u, std::thread::hardware_concurrency() ) );
		const size_t   chunk = ( n + parts - 1 ) / parts;
		std::vector<std::exception_ptr> failed( parts );
		std::vector<std::thread>        threads;
		for ( unsigned t = 0; t < parts; ++t )
		{
			const size_t a = std::min( n, t * chunk ), b = std::min( n, a + chunk );
			auto run = [&f, &failed, a, b, t]()
			{
				try
				{
					f( a, b );
				}
				catch ( ... )
				{
					failed[t] = std::current_exception();
				}
			};
			if ( t + 1 < parts )
			{
				try
				{
					threads.emplace_back( run );
					continue;
				}
				catch ( ... ) // (no thread to be had: this part here, in turn)
				{
				}
			}
			run();
		}
		for ( std::thread& th : threads ) th.join();
		for ( const std::exception_ptr& e : failed )
			if ( e ) std::rethrow_exception( e );
	}

	// ------------------------------------------------------------------------------------------------------------
	// Bytes
	// ------------------------------------------------------------------------------------------------------------

	const std::array<uint32_t, 256>& crcTable()
	{
		static const std::array<uint32_t, 256> table = []
		{
			std::array<uint32_t, 256> t{};
			for ( uint32_t i = 0; i < 256; ++i )
			{
				uint32_t c = i;
				for ( int k = 0; k < 8; ++k ) c = ( c & 1 ) ? 0xEDB88320u ^ ( c >> 1 ) : ( c >> 1 );
				t[i] = c;
			}
			return t;
		}();
		return table;
	}

	uint32_t crc32Of( const char* data, size_t size )
	{
		const std::array<uint32_t, 256>& table = crcTable();
		uint32_t crc = 0xFFFFFFFFu;
		for ( size_t i = 0; i < size; ++i ) crc = table[( crc ^ static_cast<uint8_t>( data[i] ) ) & 0xFF] ^ ( crc >> 8 );
		return ~crc;
	}

	void put16( QByteArray& b, uint32_t v )
	{
		b.append( static_cast<char>( v & 0xFF ) );
		b.append( static_cast<char>( ( v >> 8 ) & 0xFF ) );
	}
	void put32( QByteArray& b, uint32_t v )
	{
		put16( b, v & 0xFFFF );
		put16( b, v >> 16 );
	}
	void put64( QByteArray& b, uint64_t v )
	{
		put32( b, static_cast<uint32_t>( v & 0xFFFFFFFFu ) );
		put32( b, static_cast<uint32_t>( v >> 32 ) );
	}
	uint64_t get64( const char* p )
	{
		uint64_t v = 0;
		for ( int i = 7; i >= 0; --i ) v = ( v << 8 ) | static_cast<uint8_t>( p[i] );
		return v;
	}
	void set32( QByteArray& b, int at, uint32_t v )
	{
		for ( int i = 0; i < 4; ++i ) b[at + i] = static_cast<char>( ( v >> ( 8 * i ) ) & 0xFF );
	}
	template <typename T> void append( QByteArray& b, const std::vector<T>& v )
	{
		if ( !v.empty() ) b.append( reinterpret_cast<const char*>( v.data() ), static_cast<qsizetype>( v.size() * sizeof( T ) ) );
	}

	// ------------------------------------------------------------------------------------------------------------
	// WGS 84
	// ------------------------------------------------------------------------------------------------------------

	struct Vec3
	{
		double x = 0, y = 0, z = 0;
	};
	double dot( const Vec3& a, const Vec3& b ) { return a.x * b.x + a.y * b.y + a.z * b.z; }

	//! Earth-centred, Earth-fixed (EPSG:4978) of a longitude / latitude (degrees) and a height above the ellipsoid
	Vec3 ecefOf( double lonDeg, double latDeg, double h )
	{
		constexpr double a = 6378137.0, f = 1.0 / 298.257223563, e2 = f * ( 2.0 - f );
		const double lon = lonDeg * kPi / 180.0, lat = latDeg * kPi / 180.0;
		const double s = std::sin( lat ), c = std::cos( lat );
		const double N = a / std::sqrt( 1.0 - e2 * s * s );
		return { ( N + h ) * c * std::cos( lon ), ( N + h ) * c * std::sin( lon ), ( N * ( 1.0 - e2 ) + h ) * s };
	}

	//! The tiles' own metres: east, north and up from a place on the ellipsoid (the middle of the data)
	struct Frame
	{
		Vec3 origin, east, north, up;
		Frame( double lonDeg, double latDeg, double h )
		{
			const double lon = lonDeg * kPi / 180.0, lat = latDeg * kPi / 180.0;
			origin = ecefOf( lonDeg, latDeg, h );
			east   = { -std::sin( lon ), std::cos( lon ), 0.0 };
			north  = { -std::sin( lat ) * std::cos( lon ), -std::sin( lat ) * std::sin( lon ), std::cos( lat ) };
			up     = { std::cos( lat ) * std::cos( lon ), std::cos( lat ) * std::sin( lon ), std::sin( lat ) };
		}
		std::array<double, 3> local( double lonDeg, double latDeg, double h ) const
		{
			const Vec3 p = ecefOf( lonDeg, latDeg, h );
			const Vec3 d{ p.x - origin.x, p.y - origin.y, p.z - origin.z };
			return { dot( d, east ), dot( d, north ), dot( d, up ) };
		}
		//! The root tile's transform: these metres to ECEF, column-major
		QJsonArray transform() const
		{
			return QJsonArray{ east.x, east.y, east.z, 0.0, north.x, north.y, north.z, 0.0, up.x, up.y, up.z, 0.0, origin.x, origin.y, origin.z, 1.0 };
		}
	};

	//! Where to put the frame: the middle of the longitudes / latitudes, at the lowest height
	struct Extent
	{
		double lon[2] = { 1e300, -1e300 }, lat[2] = { 1e300, -1e300 }, h[2] = { 1e300, -1e300 };
		void grow( double x, double y, double z )
		{
			lon[0] = std::min( lon[0], x );
			lon[1] = std::max( lon[1], x );
			lat[0] = std::min( lat[0], y );
			lat[1] = std::max( lat[1], y );
			h[0]   = std::min( h[0], z );
			h[1]   = std::max( h[1], z );
		}
		bool valid() const { return lon[0] <= lon[1] && std::abs( lat[0] ) <= 90.0 && std::abs( lat[1] ) <= 90.0 && lon[0] >= -360.0 && lon[1] <= 360.0; }
	};

	// ------------------------------------------------------------------------------------------------------------
	// The tree of tiles
	// ------------------------------------------------------------------------------------------------------------

	struct Box
	{
		double lo[3] = { 1e300, 1e300, 1e300 }, hi[3] = { -1e300, -1e300, -1e300 };
		void grow( const double* p )
		{
			for ( int a = 0; a < 3; ++a )
			{
				lo[a] = std::min( lo[a], p[a] );
				hi[a] = std::max( hi[a], p[a] );
			}
		}
		void grow( const Box& b )
		{
			if ( !b.valid() ) return;
			grow( b.lo );
			grow( b.hi );
		}
		bool valid() const { return lo[0] <= hi[0]; }
		double size( int a ) const { return hi[a] - lo[a]; }
		double largest() const { return std::max( { size( 0 ), size( 1 ), size( 2 ) } ); }
		double diagonal() const { return std::sqrt( size( 0 ) * size( 0 ) + size( 1 ) * size( 1 ) + size( 2 ) * size( 2 ) ); }
		std::array<double, 3> centre() const { return { 0.5 * ( lo[0] + hi[0] ), 0.5 * ( lo[1] + hi[1] ), 0.5 * ( lo[2] + hi[2] ) }; }
		//! The box: its centre, then its half axes - at least half a centimetre each (a flat floor still has a volume)
		QJsonArray json() const
		{
			const std::array<double, 3> c = centre();
			const double hx = std::max( 0.005, 0.5 * size( 0 ) ), hy = std::max( 0.005, 0.5 * size( 1 ) ), hz = std::max( 0.005, 0.5 * size( 2 ) );
			return QJsonArray{ c[0], c[1], c[2], hx, 0.0, 0.0, 0.0, hy, 0.0, 0.0, 0.0, hz };
		}
	};

	struct TileNode
	{
		Box                   box;
		double                geometricError = 0.0;
		QString               uri; //!< (empty: no content of its own)
		std::vector<TileNode> children;

		QJsonObject json() const
		{
			QJsonObject o;
			o["boundingVolume"] = QJsonObject{ { "box", box.json() } };
			o["geometricError"] = geometricError;
			if ( !uri.isEmpty() ) o["content"] = QJsonObject{ { "uri", uri } };
			if ( !children.empty() )
			{
				QJsonArray c;
				for ( const TileNode& child : children ) c.append( child.json() );
				o["children"] = c;
			}
			return o;
		}
		int levels() const
		{
			int deepest = 0;
			for ( const TileNode& c : children ) deepest = std::max( deepest, c.levels() );
			return deepest + 1;
		}
	};

	// ------------------------------------------------------------------------------------------------------------
	// Where the files go: a folder (the tileset JSON and "tiles" beside it), or one .3tz
	// ------------------------------------------------------------------------------------------------------------

	class Output
	{
	public:
		virtual ~Output() = default;
		//! A file of the tileset by its name inside it ("tileset.json", "tiles/3.b3dm")
		virtual bool add( const QString& name, const QByteArray& data ) = 0;
		virtual bool finish( QString& error ) = 0;
		virtual void abort() = 0;
		quint64 bytes = 0;
		size_t  files = 0;
	};

	class FolderOutput : public Output
	{
	public:
		bool open( const QString& tilesetPath, QString& error )
		{
			const QFileInfo info( tilesetPath );
			m_tileset = info.absoluteFilePath();
			m_dir     = info.absoluteDir();
			if ( !m_dir.mkpath( QStringLiteral( "tiles" ) ) )
			{
				error = QStringLiteral( "Could not make the folder %1." ).arg( QDir::toNativeSeparators( m_dir.filePath( QStringLiteral( "tiles" ) ) ) );
				return false;
			}
			return true;
		}
		bool add( const QString& name, const QByteArray& data ) override
		{
			if ( m_failed ) return false;
			const QString path = name == QLatin1String( "tileset.json" ) ? m_tileset : m_dir.filePath( name );
			QFile f( path );
			if ( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) || f.write( data ) != data.size() )
			{
				m_failed = true;
				m_error  = QStringLiteral( "Could not write %1: %2" ).arg( QDir::toNativeSeparators( path ), f.errorString() );
				return false;
			}
			m_written << path;
			bytes += static_cast<quint64>( data.size() );
			++files;
			return true;
		}
		bool finish( QString& error ) override
		{
			if ( m_failed ) error = m_error;
			return !m_failed;
		}
		void abort() override
		{
			for ( const QString& p : m_written ) QFile::remove( p ); // (only the files written here)
			m_dir.rmdir( QStringLiteral( "tiles" ) );                  // (when it is empty)
		}

	private:
		QString     m_tileset, m_error;
		QDir        m_dir;
		QStringList m_written;
		bool        m_failed = false;
	};

	//! A 3D Tiles archive: a zip, stored; ZIP64 fields only where a size or an offset needs them (a simple 3tz reader
	//! takes the index's place from the central directory as it is)
	class ArchiveOutput : public Output
	{
	public:
		bool open( const QString& path, QString& error )
		{
			m_file.setFileName( path );
			if ( !m_file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
			{
				error = QStringLiteral( "Could not write %1: %2" ).arg( QDir::toNativeSeparators( path ), m_file.errorString() );
				return false;
			}
			const QDateTime now = QDateTime::currentDateTime();
			const QDate     d   = now.date();
			const QTime     t   = now.time();
			m_time = static_cast<uint16_t>( ( t.hour() << 11 ) | ( t.minute() << 5 ) | ( t.second() / 2 ) );
			m_date = static_cast<uint16_t>( ( ( std::max( d.year(), 1980 ) - 1980 ) << 9 ) | ( d.month() << 5 ) | d.day() );
			return true;
		}

		bool add( const QString& name, const QByteArray& data ) override
		{
			if ( m_failed ) return false;
			Entry e;
			e.name   = name.toUtf8();
			e.crc    = crc32Of( data.constData(), static_cast<size_t>( data.size() ) );
			e.size   = static_cast<uint32_t>( data.size() );
			e.offset = static_cast<uint64_t>( m_file.pos() );
			QByteArray header;
			header.reserve( 30 + e.name.size() );
			put32( header, 0x04034b50 );
			put16( header, e.offset >= 0xFFFFFFFFull ? 45 : 20 ); // (version needed: 4.5 where the central directory has ZIP64 for it)
			put16( header, 0x0800 );                              // (names in UTF-8)
			put16( header, 0 );                                   // stored
			put16( header, m_time );
			put16( header, m_date );
			put32( header, e.crc );
			put32( header, e.size );
			put32( header, e.size );
			put16( header, static_cast<uint32_t>( e.name.size() ) );
			put16( header, 0 );
			header.append( e.name );
			if ( m_file.write( header ) != header.size() || m_file.write( data ) != data.size() )
			{
				m_failed = true;
				return false;
			}
			m_entries.push_back( std::move( e ) );
			bytes += static_cast<quint64>( data.size() );
			++files;
			return true;
		}

		bool finish( QString& error ) override
		{
			// ---- the index: the MD5 of each name and its local header's offset, sorted; stored, the last file ----
			struct Key
			{
				uint64_t a, b, offset;
			};
			std::vector<Key> keys;
			keys.reserve( m_entries.size() );
			for ( const Entry& e : m_entries )
			{
				const QByteArray md5 = QCryptographicHash::hash( e.name, QCryptographicHash::Md5 );
				keys.push_back( { get64( md5.constData() ), get64( md5.constData() + 8 ), e.offset } );
			}
			std::sort( keys.begin(), keys.end(), []( const Key& p, const Key& q ) { return p.a == q.a ? p.b < q.b : p.a < q.a; } );
			QByteArray index;
			index.reserve( static_cast<int>( keys.size() * 24 ) );
			for ( const Key& k : keys )
			{
				put64( index, k.a );
				put64( index, k.b );
				put64( index, k.offset );
			}
			const quint64 bytesBefore = bytes;
			const size_t  filesBefore = files;
			add( QStringLiteral( "@3dtilesIndex1@" ), index );
			bytes = bytesBefore; // (the report counts the tileset's own files)
			files = filesBefore;

			// ---- the central directory ----
			const uint64_t cdStart = static_cast<uint64_t>( m_file.pos() );
			QByteArray cd;
			for ( const Entry& e : m_entries )
			{
				const bool z64 = e.offset >= 0xFFFFFFFFull;
				put32( cd, 0x02014b50 );
				put16( cd, z64 ? 45 : 20 ); // made by
				put16( cd, z64 ? 45 : 20 ); // needed
				put16( cd, 0x0800 );
				put16( cd, 0 );
				put16( cd, m_time );
				put16( cd, m_date );
				put32( cd, e.crc );
				put32( cd, e.size );
				put32( cd, e.size );
				put16( cd, static_cast<uint32_t>( e.name.size() ) );
				put16( cd, z64 ? 12 : 0 ); // (the ZIP64 extra field: the offset only)
				put16( cd, 0 );            // (no comment)
				put16( cd, 0 );
				put16( cd, 0 );
				put32( cd, 0 );
				put32( cd, z64 ? 0xFFFFFFFFu : static_cast<uint32_t>( e.offset ) );
				cd.append( e.name );
				if ( z64 )
				{
					put16( cd, 0x0001 );
					put16( cd, 8 );
					put64( cd, e.offset );
				}
				if ( cd.size() > ( 1 << 24 ) )
				{
					if ( m_file.write( cd ) != cd.size() ) m_failed = true;
					cd.clear();
				}
			}
			if ( m_file.write( cd ) != cd.size() ) m_failed = true;
			const uint64_t cdEnd  = static_cast<uint64_t>( m_file.pos() );
			const uint64_t cdSize = cdEnd - cdStart;
			const uint64_t count  = m_entries.size();
			QByteArray end;
			if ( count >= 0xFFFF || cdStart >= 0xFFFFFFFFull || cdSize >= 0xFFFFFFFFull )
			{
				// the ZIP64 end of central directory record and its locator
				put32( end, 0x06064b50 );
				put64( end, 44 );
				put16( end, 45 );
				put16( end, 45 );
				put32( end, 0 );
				put32( end, 0 );
				put64( end, count );
				put64( end, count );
				put64( end, cdSize );
				put64( end, cdStart );
				put32( end, 0x07064b50 );
				put32( end, 0 );
				put64( end, cdEnd );
				put32( end, 1 );
			}
			put32( end, 0x06054b50 );
			put16( end, 0 );
			put16( end, 0 );
			put16( end, static_cast<uint32_t>( std::min<uint64_t>( count, 0xFFFF ) ) );
			put16( end, static_cast<uint32_t>( std::min<uint64_t>( count, 0xFFFF ) ) );
			put32( end, static_cast<uint32_t>( std::min<uint64_t>( cdSize, 0xFFFFFFFFu ) ) );
			put32( end, static_cast<uint32_t>( std::min<uint64_t>( cdStart, 0xFFFFFFFFu ) ) );
			put16( end, 0 );
			if ( m_file.write( end ) != end.size() ) m_failed = true;
			m_file.close();
			if ( m_failed || m_file.error() != QFileDevice::NoError )
			{
				error = QStringLiteral( "Writing %1 failed (is the disk full?)." ).arg( QDir::toNativeSeparators( m_file.fileName() ) );
				return false;
			}
			return true;
		}

		void abort() override
		{
			m_file.close();
			m_file.remove();
		}

	private:
		struct Entry
		{
			QByteArray name;
			uint32_t   crc    = 0;
			uint32_t   size   = 0;
			uint64_t   offset = 0;
		};
		QFile              m_file;
		std::vector<Entry> m_entries;
		uint16_t           m_time = 0, m_date = 0;
		bool               m_failed = false;
	};

	std::unique_ptr<Output> openOutput( const QString& path, QString& error )
	{
		if ( Tiles3D::IsArchive( path ) )
		{
			std::unique_ptr<ArchiveOutput> a( new ArchiveOutput );
			if ( !a->open( path, error ) ) return nullptr;
			return a;
		}
		std::unique_ptr<FolderOutput> f( new FolderOutput );
		if ( !f->open( path, error ) ) return nullptr;
		return f;
	}

	// ------------------------------------------------------------------------------------------------------------
	// Tile files (b3dm, pnts): header, feature table, batch table, (GLB)
	// ------------------------------------------------------------------------------------------------------------

	//! A JSON header padded with spaces so that it ends on an 8-byte boundary, 'start' bytes into the tile
	QByteArray paddedJson( const QJsonObject& o, qsizetype start )
	{
		QByteArray j = QJsonDocument( o ).toJson( QJsonDocument::Compact );
		while ( ( start + j.size() ) % 8 ) j.append( ' ' );
		return j;
	}

	void pad8( QByteArray& b )
	{
		while ( b.size() % 8 ) b.append( '\0' );
	}

	QByteArray tileFile( const char* magic, const QJsonObject& featureTable, QByteArray featureBinary, const QJsonObject& batchTable,
	                     QByteArray batchBinary, const QByteArray& glb )
	{
		const QByteArray ftJson = paddedJson( featureTable, 28 );
		pad8( featureBinary ); // (it starts on a boundary: the JSON before it ends on one)
		QByteArray btJson;
		if ( !batchTable.isEmpty() )
		{
			btJson = paddedJson( batchTable, 28 + ftJson.size() + featureBinary.size() );
			pad8( batchBinary );
		}
		else
			batchBinary.clear();
		QByteArray out;
		out.reserve( 28 + ftJson.size() + featureBinary.size() + btJson.size() + batchBinary.size() + glb.size() + 8 );
		out.append( magic, 4 );
		put32( out, 1 );
		put32( out, 0 ); // (byteLength, below)
		put32( out, static_cast<uint32_t>( ftJson.size() ) );
		put32( out, static_cast<uint32_t>( featureBinary.size() ) );
		put32( out, static_cast<uint32_t>( btJson.size() ) );
		put32( out, static_cast<uint32_t>( batchBinary.size() ) );
		out.append( ftJson );
		out.append( featureBinary );
		out.append( btJson );
		out.append( batchBinary );
		out.append( glb ); // (on an 8-byte boundary: everything before it is a multiple of 8)
		pad8( out );
		set32( out, 8, static_cast<uint32_t>( out.size() ) );
		return out;
	}

	// ------------------------------------------------------------------------------------------------------------
	// GLB (glTF 2.0) of a model tile: textured triangles, a batch id on every corner, y up, centred on the tile
	// ------------------------------------------------------------------------------------------------------------

	struct Primitive
	{
		std::vector<float>    xyz;   //!< glTF's axes (x east, y up, z south), metres from the tile's centre
		std::vector<float>    uv;    //!< glTF's (v down the picture)
		std::vector<float>    batch; //!< the model each corner is part of
		std::vector<float>    normal; //!< (lit ones: each corner its triangle's - CesiumJS draws a model without normals unlit)
		std::vector<uint32_t> indices;
		QByteArray            image;
		QString               mime;
		bool                  repeat = false; //!< the picture repeats (corners outside it), else clamped
		bool                  unlit  = true;  //!< drawn as its colours are (photos, a scan's colours: their light is in them), else lit
	};

	QString mimeOf( const QByteArray& image )
	{
		return image.startsWith( "\x89PNG" ) ? QStringLiteral( "image/png" ) : QStringLiteral( "image/jpeg" );
	}

	QByteArray glbOf( const std::vector<Primitive>& prims, const std::array<double, 3>& centre )
	{
		QByteArray bin;
		QJsonArray views, accessors, images, textures, samplers, materials, primitives;
		int  clampSampler = -1, repeatSampler = -1;
		bool unlitUsed    = false;
		auto view = [&]( const void* data, qsizetype size, int target ) -> int
		{
			while ( bin.size() % 4 ) bin.append( '\0' );
			QJsonObject v{ { "buffer", 0 }, { "byteOffset", static_cast<qint64>( bin.size() ) }, { "byteLength", static_cast<qint64>( size ) } };
			if ( target ) v["target"] = target;
			bin.append( static_cast<const char*>( data ), size );
			views.append( v );
			return static_cast<int>( views.size() - 1 );
		};
		auto accessor = [&]( int bufferView, int componentType, qint64 count, const char* type, const QJsonArray& mn = QJsonArray(), const QJsonArray& mx = QJsonArray() ) -> int
		{
			QJsonObject a{ { "bufferView", bufferView }, { "componentType", componentType }, { "count", count }, { "type", type } };
			if ( !mn.isEmpty() )
			{
				a["min"] = mn;
				a["max"] = mx;
			}
			accessors.append( a );
			return static_cast<int>( accessors.size() - 1 );
		};
		for ( const Primitive& p : prims )
		{
			const qint64 n = static_cast<qint64>( p.xyz.size() / 3 );
			if ( n == 0 || p.indices.empty() ) continue;
			float mn[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
			float mx[3] = { -mn[0], -mn[0], -mn[0] };
			for ( size_t i = 0; i < p.xyz.size(); ++i )
			{
				mn[i % 3] = std::min( mn[i % 3], p.xyz[i] );
				mx[i % 3] = std::max( mx[i % 3], p.xyz[i] );
			}
			float bmin = std::numeric_limits<float>::max(), bmax = -bmin;
			for ( float b : p.batch )
			{
				bmin = std::min( bmin, b );
				bmax = std::max( bmax, b );
			}
			QJsonObject attributes;
			attributes["POSITION"] = accessor( view( p.xyz.data(), static_cast<qsizetype>( p.xyz.size() * sizeof( float ) ), 34962 ), 5126, n, "VEC3",
			                                   QJsonArray{ mn[0], mn[1], mn[2] }, QJsonArray{ mx[0], mx[1], mx[2] } );
			attributes["TEXCOORD_0"] = accessor( view( p.uv.data(), static_cast<qsizetype>( p.uv.size() * sizeof( float ) ), 34962 ), 5126, n, "VEC2" );
			attributes["_BATCHID"]   = accessor( view( p.batch.data(), static_cast<qsizetype>( p.batch.size() * sizeof( float ) ), 34962 ), 5126, n, "SCALAR",
			                                     QJsonArray{ bmin }, QJsonArray{ bmax } );
			if ( p.normal.size() == p.xyz.size() )
				attributes["NORMAL"] = accessor( view( p.normal.data(), static_cast<qsizetype>( p.normal.size() * sizeof( float ) ), 34962 ), 5126, n, "VEC3" );
			int indices = -1;
			if ( n <= 65535 )
			{
				std::vector<uint16_t> small( p.indices.begin(), p.indices.end() );
				indices = accessor( view( small.data(), static_cast<qsizetype>( small.size() * sizeof( uint16_t ) ), 34963 ), 5123,
				                    static_cast<qint64>( small.size() ), "SCALAR" );
			}
			else
				indices = accessor( view( p.indices.data(), static_cast<qsizetype>( p.indices.size() * sizeof( uint32_t ) ), 34963 ), 5125,
				                    static_cast<qint64>( p.indices.size() ), "SCALAR" );
			int& sampler = p.repeat ? repeatSampler : clampSampler;
			if ( sampler < 0 )
			{
				const int wrap = p.repeat ? 10497 : 33071; // REPEAT / CLAMP_TO_EDGE
				samplers.append( QJsonObject{ { "magFilter", 9729 }, { "minFilter", 9987 }, { "wrapS", wrap }, { "wrapT", wrap } } );
				sampler = static_cast<int>( samplers.size() - 1 );
			}
			images.append( QJsonObject{ { "bufferView", view( p.image.constData(), p.image.size(), 0 ) }, { "mimeType", p.mime } } );
			textures.append( QJsonObject{ { "source", static_cast<int>( images.size() - 1 ) }, { "sampler", sampler } } );
			QJsonObject pbr{ { "baseColorTexture", QJsonObject{ { "index", static_cast<int>( textures.size() - 1 ) } } }, { "metallicFactor", 0.0 }, { "roughnessFactor", 1.0 } };
			// unlit: a scan's colours and photos have their light already (a reader without the extension lights it); a
			// model of one colour a model lit (no normals: the reader works them out, flat - glTF 2.0, 3.7.2.1)
			QJsonObject material{ { "pbrMetallicRoughness", pbr }, { "doubleSided", true } };
			if ( p.unlit )
			{
				material["extensions"] = QJsonObject{ { "KHR_materials_unlit", QJsonObject() } };
				unlitUsed              = true;
			}
			materials.append( material );
			primitives.append( QJsonObject{ { "attributes", attributes }, { "indices", indices }, { "material", static_cast<int>( materials.size() - 1 ) }, { "mode", 4 } } );
		}
		while ( bin.size() % 4 ) bin.append( '\0' );
		QJsonObject root;
		root["asset"]  = QJsonObject{ { "version", "2.0" }, { "generator", "Leica Cloud Mapper" } };
		root["scene"]  = 0;
		root["scenes"] = QJsonArray{ QJsonObject{ { "nodes", QJsonArray{ 0 } } } };
		// (the tile's middle as the node's move, in glTF's axes: east, up, south)
		root["nodes"]       = QJsonArray{ QJsonObject{ { "mesh", 0 }, { "translation", QJsonArray{ centre[0], centre[2], -centre[1] } } } };
		root["meshes"]      = QJsonArray{ QJsonObject{ { "primitives", primitives } } };
		root["accessors"]   = accessors;
		root["bufferViews"] = views;
		root["buffers"]     = QJsonArray{ QJsonObject{ { "byteLength", static_cast<qint64>( bin.size() ) } } };
		root["images"]      = images;
		root["textures"]    = textures;
		root["samplers"]    = samplers;
		root["materials"]   = materials;
		if ( unlitUsed ) root["extensionsUsed"] = QJsonArray{ "KHR_materials_unlit" };
		QByteArray json = QJsonDocument( root ).toJson( QJsonDocument::Compact );
		while ( json.size() % 4 ) json.append( ' ' );
		QByteArray glb;
		glb.reserve( 28 + json.size() + bin.size() );
		put32( glb, 0x46546C67u ); // "glTF"
		put32( glb, 2 );
		put32( glb, static_cast<uint32_t>( 12 + 8 + json.size() + 8 + bin.size() ) );
		put32( glb, static_cast<uint32_t>( json.size() ) );
		put32( glb, 0x4E4F534Au ); // JSON
		glb.append( json );
		put32( glb, static_cast<uint32_t>( bin.size() ) );
		put32( glb, 0x004E4942u ); // BIN
		glb.append( bin );
		return glb;
	}

	//! A corner in glTF's axes, from the tile's middle
	void putCorner( std::vector<float>& xyz, const std::array<double, 3>& p, const std::array<double, 3>& c )
	{
		xyz.push_back( static_cast<float>( p[0] - c[0] ) );
		xyz.push_back( static_cast<float>( p[2] - c[2] ) );
		xyz.push_back( static_cast<float>( -( p[1] - c[1] ) ) );
	}

	QByteArray encoded( const QImage& image )
	{
		QByteArray bytes;
		QBuffer    buffer( &bytes );
		buffer.open( QIODevice::WriteOnly );
		const bool alpha = image.hasAlphaChannel();
		if ( !image.save( &buffer, alpha ? "PNG" : "JPG", alpha ? -1 : 90 ) || bytes.isEmpty() )
		{
			// (no JPEG writer - Qt's imageformats plugin missing: PNG, which Qt always has)
			bytes.clear();
			buffer.seek( 0 );
			image.save( &buffer, "PNG" );
		}
		return bytes;
	}

	int powerOfTwo( int n )
	{
		int p = 1;
		while ( p < n ) p *= 2;
		return p;
	}

	//! A triangle painted with its corners' colours: its corners (the tiles' metres), their colours, its model
	struct PaintTri
	{
		std::array<double, 3> p[3];
		uint8_t               rgb[3][3];
		float                 batch = 0.0f;
		bool                  lit   = false; //!< (a model of one colour: lit, so its shape shows)
	};

	//! Triangles with colours as textured primitives: each triangle a square of 8 x 8 texels on a picture of the tile's own
	//! (its corners on the first, the last of the first row and the last of the first column; the colours between them as
	//! a 3D view draws them), JPEG; a power of two each way, 4096 at most, more pictures beyond. 'unlit': drawn as the
	//! colours are
	void paintGroup( const std::vector<PaintTri>& tris, const std::array<double, 3>& centre, std::vector<Primitive>& out, bool unlit )
	{
		const int    s          = kPaintTexels;
		const size_t perPicture = static_cast<size_t>( kMaxPicture / s ) * static_cast<size_t>( kMaxPicture / s );
		for ( size_t first = 0; first < tris.size(); first += perPicture )
		{
			const size_t n    = std::min( perPicture, tris.size() - first );
			const int    W    = std::min( kMaxPicture, powerOfTwo( static_cast<int>( std::ceil( std::sqrt( static_cast<double>( n ) ) ) ) * s ) );
			const size_t cols = static_cast<size_t>( W / s );
			const int    H    = std::min( kMaxPicture, powerOfTwo( static_cast<int>( ( n + cols - 1 ) / cols ) * s ) );
			QImage image( W, H, QImage::Format_RGB888 );
			if ( image.isNull() ) continue;
			image.fill( QColor( 128, 128, 128 ) );
			Primitive prim;
			prim.xyz.reserve( n * 9 );
			prim.uv.reserve( n * 6 );
			prim.batch.reserve( n * 3 );
			prim.indices.reserve( n * 3 );
			for ( size_t k = 0; k < n; ++k )
			{
				const PaintTri& t  = tris[first + k];
				const int       x0 = static_cast<int>( k % cols ) * s, y0 = static_cast<int>( k / cols ) * s;
				for ( int j = 0; j < s; ++j )
				{
					uchar*       row = image.scanLine( y0 + j );
					const double v   = static_cast<double>( j ) / ( s - 1 );
					for ( int i = 0; i < s; ++i )
					{
						const double u  = static_cast<double>( i ) / ( s - 1 );
						uchar*       px = row + 3 * ( x0 + i );
						for ( int c = 0; c < 3; ++c )
							px[c] = static_cast<uchar>( std::clamp( std::round( t.rgb[0][c] + ( t.rgb[1][c] - t.rgb[0][c] ) * u + ( t.rgb[2][c] - t.rgb[0][c] ) * v ), 0.0, 255.0 ) );
					}
				}
				const float ua = static_cast<float>( ( x0 + 0.5 ) / W ), ub = static_cast<float>( ( x0 + s - 0.5 ) / W );
				const float va = static_cast<float>( ( y0 + 0.5 ) / H ), vc = static_cast<float>( ( y0 + s - 0.5 ) / H );
				const float uvs[3][2] = { { ua, va }, { ub, va }, { ua, vc } };
				for ( int c = 0; c < 3; ++c )
				{
					putCorner( prim.xyz, t.p[c], centre );
					prim.uv.push_back( uvs[c][0] );
					prim.uv.push_back( uvs[c][1] );
					prim.batch.push_back( t.batch );
					prim.indices.push_back( static_cast<uint32_t>( 3 * k + c ) );
				}
			}
			prim.image = encoded( image );
			prim.mime  = mimeOf( prim.image );
			prim.unlit = unlit;
			if ( !unlit )
			{
				// each triangle's own normal on its three corners (glTF's axes, as the corners)
				prim.normal.reserve( prim.xyz.size() );
				for ( size_t t = 0; t + 8 < prim.xyz.size(); t += 9 )
				{
					const float* a = &prim.xyz[t];
					const float  e1[3] = { a[3] - a[0], a[4] - a[1], a[5] - a[2] }, e2[3] = { a[6] - a[0], a[7] - a[1], a[8] - a[2] };
					float        nx = e1[1] * e2[2] - e1[2] * e2[1], ny = e1[2] * e2[0] - e1[0] * e2[2], nz = e1[0] * e2[1] - e1[1] * e2[0];
					const float  len = std::sqrt( nx * nx + ny * ny + nz * nz );
					if ( len > 0.0f && std::isfinite( len ) )
					{
						nx /= len;
						ny /= len;
						nz /= len;
					}
					else
					{
						nx = 0.0f; // (a triangle with no area: up)
						ny = 1.0f;
						nz = 0.0f;
					}
					for ( int c = 0; c < 3; ++c )
					{
						prim.normal.push_back( nx );
						prim.normal.push_back( ny );
						prim.normal.push_back( nz );
					}
				}
			}
			out.push_back( std::move( prim ) );
		}
	}

	//! paintGroup for the triangles drawn as their colours are, then for those of one-colour models (lit)
	void paintedPrimitives( const std::vector<PaintTri>& tris, const std::array<double, 3>& centre, std::vector<Primitive>& out )
	{
		std::vector<PaintTri> unlit, lit;
		for ( const PaintTri& t : tris ) ( t.lit ? lit : unlit ).push_back( t );
		paintGroup( unlit, centre, out, true );
		paintGroup( lit, centre, out, false );
	}

	// ------------------------------------------------------------------------------------------------------------
	// Points
	// ------------------------------------------------------------------------------------------------------------

	class PointWriter
	{
	public:
		PointWriter( Tiles3D::PointCloud& pc, Output& out, const Tiles3D::Progress& progress ) : m_pc( pc ), m_out( out ), m_progress( progress )
		{
			m_total = pc.lonLatHeight.size() / 3;
		}

		bool cancelled = false, failed = false;
		size_t tiles = 0;

		//! The tile of 'ids' in the cube 'lo' + 'side', and its children
		TileNode build( std::vector<uint32_t>& ids, const std::array<double, 3>& lo, double side, int depth )
		{
			TileNode node;
			if ( cancelled || failed || ids.empty() ) return node;
			const double* xyz = m_pc.lonLatHeight.data(); // (the tiles' metres by now)
			std::vector<uint32_t> own;
			std::array<std::vector<uint32_t>, 8> part;
			double cell = 0.0;
			if ( ids.size() <= kMaxLeafPoints || depth >= kMaxDepth )
				own.swap( ids );
			else
			{
				// an even sample: the first point in each cell of a grid of 1/128 of the cube (coarser when that is too many)
				for ( int grid = kGrid; grid >= 8; grid /= 2 )
				{
					cell = side / grid;
					std::vector<uint64_t> occupied( ( static_cast<size_t>( grid ) * grid * grid + 63 ) / 64, 0 );
					own.clear();
					for ( uint32_t i : ids )
					{
						size_t key = 0;
						for ( int a = 0; a < 3; ++a )
						{
							const int c = std::clamp( static_cast<int>( ( xyz[3 * static_cast<size_t>( i ) + a] - lo[a] ) / cell ), 0, grid - 1 );
							key = key * static_cast<size_t>( grid ) + static_cast<size_t>( c );
						}
						if ( !( occupied[key >> 6] & ( 1ull << ( key & 63 ) ) ) )
						{
							occupied[key >> 6] |= 1ull << ( key & 63 );
							own.push_back( i );
						}
					}
					if ( own.size() <= kMaxSamplePoints || grid == 8 ) break;
				}
				// the rest to the eight halves of the cube
				const double half = 0.5 * side;
				size_t k = 0;
				for ( uint32_t i : ids )
				{
					if ( k < own.size() && own[k] == i )
					{
						++k;
						continue;
					}
					int octant = 0;
					for ( int a = 0; a < 3; ++a )
						if ( xyz[3 * static_cast<size_t>( i ) + a] >= lo[a] + half ) octant |= 1 << a;
					part[static_cast<size_t>( octant )].push_back( i );
				}
				std::vector<uint32_t>().swap( ids );
			}

			// ---- this tile's points ----
			for ( uint32_t i : own ) node.box.grow( xyz + 3 * static_cast<size_t>( i ) );
			node.uri            = QStringLiteral( "tiles/%1.pnts" ).arg( tiles++ );
			node.geometricError = cell * kPointErrorCells;
			if ( !m_out.add( node.uri, pntsOf( own, node.box.centre() ) ) )
			{
				failed = true;
				return node;
			}
			m_written += own.size();
			std::vector<uint32_t>().swap( own );
			if ( m_progress && !m_progress( static_cast<int>( 2 + 96.0 * m_written / std::max<size_t>( 1, m_total ) ),
			                                QStringLiteral( "Writing tile %1 (%2 of %3 points)" ).arg( tiles ).arg( QLocale( QLocale::English ).toString( static_cast<qulonglong>( m_written ) ),
			                                                                                                         QLocale( QLocale::English ).toString( static_cast<qulonglong>( m_total ) ) ) ) )
			{
				cancelled = true;
				return node;
			}

			// ---- the children ----
			const double half = 0.5 * side;
			for ( int octant = 0; octant < 8; ++octant )
			{
				std::vector<uint32_t>& sub = part[static_cast<size_t>( octant )];
				if ( sub.empty() ) continue;
				const std::array<double, 3> childLo = { lo[0] + ( ( octant & 1 ) ? half : 0.0 ), lo[1] + ( ( octant & 2 ) ? half : 0.0 ), lo[2] + ( ( octant & 4 ) ? half : 0.0 ) };
				TileNode child = build( sub, childLo, half, depth + 1 );
				if ( cancelled || failed ) return node;
				node.box.grow( child.box );
				node.geometricError = std::max( node.geometricError, child.geometricError );
				node.children.push_back( std::move( child ) );
			}
			return node;
		}

		size_t written() const { return m_written; }

	private:
		//! A pnts tile: the positions from the box's middle (RTC_CENTER), colours; intensity and classes in the batch table
		QByteArray pntsOf( const std::vector<uint32_t>& ids, const std::array<double, 3>& centre ) const
		{
			const size_t n   = ids.size();
			const double* xyz = m_pc.lonLatHeight.data();
			std::vector<float> positions;
			positions.reserve( 3 * n );
			for ( uint32_t i : ids )
				for ( int a = 0; a < 3; ++a ) positions.push_back( static_cast<float>( xyz[3 * static_cast<size_t>( i ) + a] - centre[a] ) );
			QByteArray ftBinary;
			append( ftBinary, positions );
			QJsonObject ft{ { "POINTS_LENGTH", static_cast<qint64>( n ) },
			                { "RTC_CENTER", QJsonArray{ centre[0], centre[1], centre[2] } },
			                { "POSITION", QJsonObject{ { "byteOffset", 0 } } } };
			if ( m_pc.rgb.size() == 3 * m_total )
			{
				ft["RGB"] = QJsonObject{ { "byteOffset", static_cast<qint64>( ftBinary.size() ) } };
				std::vector<uint8_t> rgb;
				rgb.reserve( 3 * n );
				for ( uint32_t i : ids )
					for ( int c = 0; c < 3; ++c ) rgb.push_back( m_pc.rgb[3 * static_cast<size_t>( i ) + c] );
				append( ftBinary, rgb );
			}
			QJsonObject bt;
			QByteArray  btBinary;
			if ( m_pc.intensity.size() == m_total )
			{
				std::vector<uint16_t> v;
				v.reserve( n );
				for ( uint32_t i : ids ) v.push_back( m_pc.intensity[i] );
				bt["Intensity"] = QJsonObject{ { "byteOffset", static_cast<qint64>( btBinary.size() ) }, { "componentType", "UNSIGNED_SHORT" }, { "type", "SCALAR" } };
				append( btBinary, v );
			}
			if ( m_pc.classes.size() == m_total )
			{
				std::vector<uint8_t> v;
				v.reserve( n );
				for ( uint32_t i : ids ) v.push_back( m_pc.classes[i] );
				bt["Classification"] = QJsonObject{ { "byteOffset", static_cast<qint64>( btBinary.size() ) }, { "componentType", "UNSIGNED_BYTE" }, { "type", "SCALAR" } };
				append( btBinary, v );
			}
			return tileFile( "pnts", ft, ftBinary, bt, btBinary, QByteArray() );
		}

		Tiles3D::PointCloud&      m_pc;
		Output&                   m_out;
		const Tiles3D::Progress&  m_progress;
		size_t                    m_total   = 0;
		size_t                    m_written = 0;
	};

	// ------------------------------------------------------------------------------------------------------------
	// Models
	// ------------------------------------------------------------------------------------------------------------

	class MeshWriter
	{
	public:
		MeshWriter( Tiles3D::Mesh& mesh, Output& out, const Tiles3D::Progress& progress ) : m_mesh( mesh ), m_out( out ), m_progress( progress ) {}

		bool cancelled = false, failed = false;
		size_t tiles = 0, coarseTiles = 0, picturesCut = 0;

		//! The triangles of every model, in the tiles' metres (the models' vertices turned there already)
		void gather()
		{
			for ( size_t f = 0; f < m_mesh.features.size(); ++f )
			{
				const Tiles3D::MeshFeature& feature = m_mesh.features[f];
				const uint32_t first = static_cast<uint32_t>( m_vertices.size() );
				m_vertices.insert( m_vertices.end(), feature.vertices.begin(), feature.vertices.end() );
				const size_t nv = feature.vertices.size();
				const bool   textured = feature.uv.size() == 3 * feature.triangles.size() && feature.texture.size() == feature.triangles.size();
				const bool   coloured = feature.colours.size() == nv;
				// (a model of one colour - a block of the 3D buildings - is lit, so its walls and roof show apart)
				bool oneColour = !textured || std::all_of( feature.texture.begin(), feature.texture.end(), []( int t ) { return t < 0; } );
				for ( size_t i = 1; oneColour && coloured && i < nv; ++i ) oneColour = feature.colours[i] == feature.colours[0];
				m_lit.push_back( oneColour ? 1 : 0 );
				for ( size_t t = 0; t < feature.triangles.size(); ++t )
				{
					const auto& tri = feature.triangles[t];
					if ( tri[0] >= nv || tri[1] >= nv || tri[2] >= nv ) continue;
					Tri out;
					out.feature = static_cast<uint32_t>( f );
					for ( int k = 0; k < 3; ++k ) out.v[k] = first + tri[k];
					const int image = textured ? feature.texture[t] : -1;
					if ( image >= 0 && static_cast<size_t>( image ) < m_mesh.images.size() )
					{
						out.image = image;
						for ( int k = 0; k < 3; ++k )
						{
							out.uv[k][0] = feature.uv[3 * t + k][0];
							out.uv[k][1] = 1.0f - feature.uv[3 * t + k][1]; // (glTF's v runs down the picture)
						}
					}
					for ( int k = 0; k < 3; ++k )
						for ( int c = 0; c < 3; ++c ) out.rgb[k][c] = coloured ? feature.colours[tri[k]][c] : feature.colour[c];
					m_tris.push_back( out );
				}
			}
		}

		size_t triangles() const { return m_tris.size(); }
		const std::vector<std::array<double, 3>>& vertices() const { return m_vertices; }

		//! The colours of the textured triangles' corners, from their pictures (for the coarse tiles)
		void sampleColours()
		{
			for ( Tri& t : m_tris )
			{
				if ( t.image < 0 ) continue;
				const QImage& img = picture( t.image );
				if ( img.isNull() ) continue;
				const float cu = ( t.uv[0][0] + t.uv[1][0] + t.uv[2][0] ) / 3.0f, cv = ( t.uv[0][1] + t.uv[1][1] + t.uv[2][1] ) / 3.0f;
				const QRgb  middle = texel( img, cu, cv );
				for ( int k = 0; k < 3; ++k )
				{
					// (half its corner, half its middle: less of one texel's noise)
					const QRgb c = texel( img, t.uv[k][0], t.uv[k][1] );
					t.rgb[k][0] = static_cast<uint8_t>( ( qRed( c ) + qRed( middle ) + 1 ) / 2 );
					t.rgb[k][1] = static_cast<uint8_t>( ( qGreen( c ) + qGreen( middle ) + 1 ) / 2 );
					t.rgb[k][2] = static_cast<uint8_t>( ( qBlue( c ) + qBlue( middle ) + 1 ) / 2 );
				}
			}
		}

		void freePictures() { std::vector<QImage>().swap( m_pictures ); }

		TileNode build( std::vector<uint32_t>& ids, const std::array<double, 3>& lo, double side, int depth )
		{
			TileNode node;
			if ( cancelled || failed || ids.empty() ) return node;
			for ( uint32_t t : ids )
				for ( int k = 0; k < 3; ++k ) node.box.grow( m_vertices[m_tris[t].v[k]].data() );

			if ( ids.size() <= kMaxLeafTriangles || depth >= kMaxDepth )
			{
				// ---- a tile without children: every triangle, with its own picture ----
				node.uri = QStringLiteral( "tiles/%1.b3dm" ).arg( tiles++ );
				if ( !m_out.add( node.uri, leafTile( ids, node.box.centre() ) ) ) failed = true;
				m_done += ids.size();
				std::vector<uint32_t>().swap( ids );
				tick();
				return node;
			}

			// ---- the eight halves of the cube, by the triangles' middles ----
			const double half = 0.5 * side;
			std::array<std::vector<uint32_t>, 8> part;
			for ( uint32_t t : ids )
			{
				int octant = 0;
				for ( int a = 0; a < 3; ++a )
				{
					const double m = ( m_vertices[m_tris[t].v[0]][a] + m_vertices[m_tris[t].v[1]][a] + m_vertices[m_tris[t].v[2]][a] ) / 3.0;
					if ( m >= lo[a] + half ) octant |= 1 << a;
				}
				part[static_cast<size_t>( octant )].push_back( t );
			}
			for ( int octant = 0; octant < 8; ++octant )
				if ( part[static_cast<size_t>( octant )].size() == ids.size() )
				{
					// (all in one half: that half instead - no coarse tile that only repeats its one child)
					std::vector<uint32_t>().swap( ids );
					const std::array<double, 3> childLo = { lo[0] + ( ( octant & 1 ) ? half : 0.0 ), lo[1] + ( ( octant & 2 ) ? half : 0.0 ), lo[2] + ( ( octant & 4 ) ? half : 0.0 ) };
					return build( part[static_cast<size_t>( octant )], childLo, half, depth + 1 );
				}

			// ---- this tile: a coarser copy of all of it (none when every triangle is smaller than its grid: no content) ----
			double           cell   = side / kGrid;
			const QByteArray coarse = coarseTile( ids, node.box, cell );
			if ( !coarse.isEmpty() )
			{
				node.uri = QStringLiteral( "tiles/%1.b3dm" ).arg( tiles++ );
				++coarseTiles;
				if ( !m_out.add( node.uri, coarse ) )
				{
					failed = true;
					return node;
				}
			}
			node.geometricError = cell * kMeshErrorCells;
			std::vector<uint32_t>().swap( ids );
			if ( !tick() ) return node;

			for ( int octant = 0; octant < 8; ++octant )
			{
				std::vector<uint32_t>& sub = part[static_cast<size_t>( octant )];
				if ( sub.empty() ) continue;
				const std::array<double, 3> childLo = { lo[0] + ( ( octant & 1 ) ? half : 0.0 ), lo[1] + ( ( octant & 2 ) ? half : 0.0 ), lo[2] + ( ( octant & 4 ) ? half : 0.0 ) };
				TileNode child = build( sub, childLo, half, depth + 1 );
				if ( cancelled || failed ) return node;
				node.geometricError = std::max( node.geometricError, child.geometricError * 1.5 );
				node.children.push_back( std::move( child ) );
			}
			return node;
		}

	private:
		struct Tri
		{
			uint32_t feature = 0;
			uint32_t v[3]    = { 0, 0, 0 };
			int32_t  image   = -1;      //!< (-1: its colours)
			float    uv[3][2] = {};     //!< glTF's (v down)
			uint8_t  rgb[3][3] = {};    //!< its corners' colours
		};

		bool tick()
		{
			if ( m_progress
			     && !m_progress( static_cast<int>( 2 + 96.0 * m_done / std::max<size_t>( 1, m_tris.size() ) ),
			                     QStringLiteral( "Writing tile %1 (%2 of %3 triangles)" ).arg( tiles ).arg( QLocale( QLocale::English ).toString( static_cast<qulonglong>( m_done ) ),
			                                                                                                  QLocale( QLocale::English ).toString( static_cast<qulonglong>( m_tris.size() ) ) ) ) )
				cancelled = true;
			return !cancelled;
		}

		const QImage& picture( int i )
		{
			if ( m_pictures.size() != m_mesh.images.size() ) m_pictures.resize( m_mesh.images.size() );
			QImage& p = m_pictures[static_cast<size_t>( i )];
			if ( p.isNull() && !m_mesh.images[static_cast<size_t>( i )].isEmpty() )
			{
				p = QImage::fromData( m_mesh.images[static_cast<size_t>( i )] );
				if ( p.isNull() ) m_mesh.images[static_cast<size_t>( i )].clear(); // (cannot be read: its triangles grey)
			}
			return p;
		}

		static QRgb texel( const QImage& img, float u, float v )
		{
			const float fu = u - std::floor( u ), fv = v - std::floor( v ); // (a repeating picture)
			const int x = std::clamp( static_cast<int>( fu * img.width() ), 0, img.width() - 1 );
			const int y = std::clamp( static_cast<int>( fv * img.height() ), 0, img.height() - 1 );
			return img.pixel( x, y );
		}

		//! The models in a tile, as their batch ids there (0, 1, ...) and the batch table's names
		struct Batches
		{
			std::unordered_map<uint32_t, float> of;
			QJsonArray                          names;
			float id( uint32_t feature, const Tiles3D::Mesh& mesh )
			{
				auto it = of.find( feature );
				if ( it != of.end() ) return it->second;
				const float b = static_cast<float>( names.size() );
				of.emplace( feature, b );
				names.append( mesh.features[feature].name );
				return b;
			}
		};

		QByteArray b3dmOf( const std::vector<Primitive>& prims, const std::array<double, 3>& centre, const Batches& batches ) const
		{
			const QJsonObject ft{ { "BATCH_LENGTH", static_cast<qint64>( batches.names.size() ) } };
			const QJsonObject bt{ { "name", batches.names } };
			return tileFile( "b3dm", ft, QByteArray(), bt, QByteArray(), glbOf( prims, centre ) );
		}

		//! Every triangle of 'ids': the textured ones on the part of their pictures this tile uses (texturedPrimitives), the
		//! others with their colours painted
		QByteArray leafTile( const std::vector<uint32_t>& ids, const std::array<double, 3>& centre )
		{
			Batches batches;
			std::map<int, std::vector<uint32_t>> byPicture;
			std::vector<PaintTri> painted;
			for ( uint32_t t : ids )
			{
				const Tri& tri = m_tris[t];
				if ( tri.image >= 0 && !picture( tri.image ).isNull() ) // (a picture that cannot be read: the triangle painted)
					byPicture[tri.image].push_back( t );
				else
					painted.push_back( paintTri( tri, batches ) );
			}
			std::vector<Primitive> prims;
			for ( const auto& group : byPicture ) texturedPrimitives( group.first, group.second, centre, batches, prims );
			paintedPrimitives( painted, centre, prims );
			return b3dmOf( prims, centre, batches );
		}

		//! The triangles 'tris' on the picture 'image', with only the part of it they use: one piece cut out (2 texels round
		//! it) when that is much smaller; else their patches - triangles joined at their corners (same place, same spot on
		//! the picture) - each copied (packPatches) onto pictures of this tile's own; else the picture as it is (a tile that uses
		//! most of it, or corners beyond its edges: a repeating picture). A model's picture used by several tiles is then not
		//! written whole into each (the light model of kch_cbd_1, its colours painted on: 36 MB of tiles for a 20 MB GLB)
		void texturedPrimitives( int image, const std::vector<uint32_t>& tris, const std::array<double, 3>& centre, Batches& batches, std::vector<Primitive>& prims )
		{
			const QImage& img = picture( image );
			const int     W = img.width(), H = img.height();
			const size_t  n = tris.size();
			float u0 = 1e30f, v0 = 1e30f, u1 = -1e30f, v1 = -1e30f;
			for ( uint32_t t : tris )
				for ( int k = 0; k < 3; ++k )
				{
					u0 = std::min( u0, m_tris[t].uv[k][0] );
					u1 = std::max( u1, m_tris[t].uv[k][0] );
					v0 = std::min( v0, m_tris[t].uv[k][1] );
					v1 = std::max( v1, m_tris[t].uv[k][1] );
				}
			const bool repeat = u0 < -0.001f || v0 < -0.001f || u1 > 1.001f || v1 > 1.001f;

			// each triangle: the picture it goes on (an index into 'pictures') and the move of its corners there, in texels
			std::vector<QByteArray>            pictures;
			std::vector<QSize>                 sizes;
			std::vector<int>                   pictureOf( n, 0 );
			std::vector<std::array<float, 2>>  shiftOf( n, { { 0.0f, 0.0f } } );
			bool                               own = false; // (pictures of this tile's own)
			if ( !repeat )
			{
				const int x0 = std::max( 0, static_cast<int>( std::floor( u0 * W ) ) - 2 ), x1 = std::min( W, static_cast<int>( std::ceil( u1 * W ) ) + 2 );
				const int y0 = std::max( 0, static_cast<int>( std::floor( v0 * H ) ) - 2 ), y1 = std::min( H, static_cast<int>( std::ceil( v1 * H ) ) + 2 );
				if ( x1 > x0 && y1 > y0 && static_cast<double>( x1 - x0 ) * ( y1 - y0 ) < 0.6 * W * H )
				{
					// ---- one piece ----
					pictures.push_back( encoded( img.copy( QRect( x0, y0, x1 - x0, y1 - y0 ) ) ) );
					sizes.push_back( QSize( x1 - x0, y1 - y0 ) );
					for ( auto& s : shiftOf ) s = { { static_cast<float>( -x0 ), static_cast<float>( -y0 ) } };
					own = true;
					++picturesCut;
				}
				else
					own = packPatches( img, tris, pictures, sizes, pictureOf, shiftOf );
			}
			if ( !own )
			{
				pictures.push_back( m_mesh.images[static_cast<size_t>( image )] );
				sizes.push_back( QSize( W, H ) );
			}

			// ---- a primitive a picture, corners shared where they are the same vertex at the same spot on it ----
			struct Key
			{
				uint32_t v, u, w;
				bool operator==( const Key& o ) const { return v == o.v && u == o.u && w == o.w; }
			};
			struct KeyHash
			{
				size_t operator()( const Key& k ) const
				{
					return static_cast<size_t>( k.v ) * 0x9E3779B97F4A7C15ull ^ static_cast<size_t>( k.u ) * 0xC2B2AE3D27D4EB4Full ^ static_cast<size_t>( k.w ) * 0x165667B19E3779F9ull;
				}
			};
			std::vector<Primitive>                                  made( pictures.size() );
			std::vector<std::unordered_map<Key, uint32_t, KeyHash>> corner( pictures.size() );
			for ( size_t p = 0; p < pictures.size(); ++p )
			{
				made[p].image  = pictures[p];
				made[p].mime   = mimeOf( pictures[p] );
				made[p].repeat = repeat;
			}
			for ( size_t i = 0; i < n; ++i )
			{
				const Tri&  tri   = m_tris[tris[i]];
				const float batch = batches.id( tri.feature, m_mesh );
				const int   p     = pictureOf[i];
				Primitive&  prim  = made[static_cast<size_t>( p )];
				const float pw = static_cast<float>( sizes[static_cast<size_t>( p )].width() ), ph = static_cast<float>( sizes[static_cast<size_t>( p )].height() );
				for ( int k = 0; k < 3; ++k )
				{
					const float u = own ? ( tri.uv[k][0] * W + shiftOf[i][0] ) / pw : tri.uv[k][0];
					const float v = own ? ( tri.uv[k][1] * H + shiftOf[i][1] ) / ph : tri.uv[k][1];
					Key key{ tri.v[k], 0, 0 }; // (a vertex is one model's: the same vertex, the same batch id)
					std::memcpy( &key.u, &u, 4 );
					std::memcpy( &key.w, &v, 4 );
					auto it = corner[static_cast<size_t>( p )].find( key );
					if ( it == corner[static_cast<size_t>( p )].end() )
					{
						it = corner[static_cast<size_t>( p )].emplace( key, static_cast<uint32_t>( prim.xyz.size() / 3 ) ).first;
						putCorner( prim.xyz, m_vertices[tri.v[k]], centre );
						prim.uv.push_back( u );
						prim.uv.push_back( v );
						prim.batch.push_back( batch );
					}
					prim.indices.push_back( it->second );
				}
			}
			for ( Primitive& prim : made )
				if ( !prim.indices.empty() ) prims.push_back( std::move( prim ) );
		}

		//! The patches of 'tris' (triangles joined at a corner: the same place and the same spot on 'img') copied onto
		//! pictures of their own: a patch inside one 8 x 8 block its block, any other its texels with 2 round them, packed in
		//! rows, 4096 x 4096 at most a picture. False (nothing made) when that would not be much smaller than 'img' itself
		bool packPatches( const QImage& img, const std::vector<uint32_t>& tris, std::vector<QByteArray>& pictures, std::vector<QSize>& sizes,
		                  std::vector<int>& pictureOf, std::vector<std::array<float, 2>>& shiftOf )
		{
			const int    W = img.width(), H = img.height();
			const size_t n = tris.size();
			// ---- the patches: triangles joined where a corner is at the same place and the same spot on the picture ----
			std::vector<uint32_t> parent( n );
			for ( size_t i = 0; i < n; ++i ) parent[i] = static_cast<uint32_t>( i );
			auto find = [&]( uint32_t i )
			{
				while ( parent[i] != i ) i = parent[i] = parent[parent[i]];
				return i;
			};
			struct CornerKey
			{
				uint64_t x, y, z;
				uint32_t u, v;
				bool operator==( const CornerKey& o ) const { return x == o.x && y == o.y && z == o.z && u == o.u && v == o.v; }
			};
			struct CornerHash
			{
				size_t operator()( const CornerKey& k ) const
				{
					return static_cast<size_t>( k.x * 0x9E3779B97F4A7C15ull ^ k.y * 0xC2B2AE3D27D4EB4Full ^ k.z * 0x165667B19E3779F9ull ^ ( static_cast<uint64_t>( k.u ) << 32 | k.v ) );
				}
			};
			std::unordered_map<CornerKey, uint32_t, CornerHash> seen;
			seen.reserve( 3 * n );
			for ( size_t i = 0; i < n; ++i )
			{
				const Tri& tri = m_tris[tris[i]];
				for ( int k = 0; k < 3; ++k )
				{
					CornerKey key;
					const std::array<double, 3>& p = m_vertices[tri.v[k]];
					std::memcpy( &key.x, &p[0], 8 );
					std::memcpy( &key.y, &p[1], 8 );
					std::memcpy( &key.z, &p[2], 8 );
					std::memcpy( &key.u, &tri.uv[k][0], 4 );
					std::memcpy( &key.v, &tri.uv[k][1], 4 );
					auto in = seen.emplace( key, static_cast<uint32_t>( i ) );
					if ( !in.second )
					{
						const uint32_t a = find( static_cast<uint32_t>( i ) ), b = find( in.first->second );
						if ( a != b ) parent[a] = b;
					}
				}
			}
			std::unordered_map<CornerKey, uint32_t, CornerHash>().swap( seen );

			// ---- each patch's texels, on whole 8 x 8 blocks ----
			struct Patch
			{
				float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f; // (its corners, in texels)
				int   bx = 0, by = 0, bw = 0, bh = 0;                    // (the blocks copied)
				int   picture = 0, dx = 0, dy = 0;                       // (where they go)
			};
			std::unordered_map<uint32_t, uint32_t> patchOf;
			std::vector<Patch>                     patches;
			std::vector<uint32_t>                  patchOfTri( n );
			for ( size_t i = 0; i < n; ++i )
			{
				const uint32_t root = find( static_cast<uint32_t>( i ) );
				auto it = patchOf.find( root );
				if ( it == patchOf.end() )
				{
					it = patchOf.emplace( root, static_cast<uint32_t>( patches.size() ) ).first;
					patches.emplace_back();
				}
				patchOfTri[i] = it->second;
				Patch&     p   = patches[it->second];
				const Tri& tri = m_tris[tris[i]];
				for ( int k = 0; k < 3; ++k )
				{
					p.x0 = std::min( p.x0, tri.uv[k][0] * W );
					p.x1 = std::max( p.x1, tri.uv[k][0] * W );
					p.y0 = std::min( p.y0, tri.uv[k][1] * H );
					p.y1 = std::max( p.y1, tri.uv[k][1] * H );
				}
			}
			// (a patch inside one 8 x 8 block of the picture - a painted triangle's square - that block, to a block: JPEG
			// keeps it as it was; any other with 2 texels round it, on even texels - the colour's 2 x 2 samples - as a
			// baked atlas's small patches, 5 x 5 texels in the light model, would be ten times bigger on whole blocks)
			std::vector<char> inBlock( patches.size(), 0 );
			double area = 0.0;
			int    widest = 0, tallest = 0;
			for ( size_t k = 0; k < patches.size(); ++k )
			{
				Patch&    p   = patches[k];
				const int px0 = static_cast<int>( std::floor( p.x0 ) ), px1 = std::max( px0 + 1, static_cast<int>( std::ceil( p.x1 ) ) );
				const int py0 = static_cast<int>( std::floor( p.y0 ) ), py1 = std::max( py0 + 1, static_cast<int>( std::ceil( p.y1 ) ) );
				if ( px0 / 8 == ( px1 - 1 ) / 8 && py0 / 8 == ( py1 - 1 ) / 8 && px0 >= 0 && py0 >= 0 && ( px0 / 8 ) * 8 + 8 <= W && ( py0 / 8 ) * 8 + 8 <= H )
				{
					inBlock[k] = 1;
					p.bx = ( px0 / 8 ) * 8;
					p.by = ( py0 / 8 ) * 8;
					p.bw = p.bh = 8;
				}
				else
				{
					p.bx = std::max( 0, ( px0 - 2 ) & ~1 );
					p.by = std::max( 0, ( py0 - 2 ) & ~1 );
					p.bw = ( ( std::min( W, px1 + 2 ) - p.bx + 1 ) & ~1 );
					p.bh = ( ( std::min( H, py1 + 2 ) - p.by + 1 ) & ~1 );
				}
				area += static_cast<double>( p.bw ) * p.bh;
				widest  = std::max( widest, p.bw );
				tallest = std::max( tallest, p.bh );
			}
			if ( area >= 0.75 * W * H || widest > kMaxPicture || tallest > kMaxPicture ) return false; // (not much smaller: the picture as it is)

			// ---- packed in rows: the blocks first (their rows 8 high: still on blocks), then the others, the tallest first ----
			std::vector<uint32_t> order( patches.size() );
			for ( size_t i = 0; i < order.size(); ++i ) order[i] = static_cast<uint32_t>( i );
			std::sort( order.begin(), order.end(), [&]( uint32_t a, uint32_t b )
			           { return inBlock[a] != inBlock[b] ? inBlock[a] > inBlock[b] : patches[a].bh > patches[b].bh; } );
			const int side = std::min( kMaxPicture, std::max( widest, powerOfTwo( static_cast<int>( std::ceil( std::sqrt( area * 1.1 ) ) ) ) ) );
			std::vector<int> used; // (each picture's height used)
			int x = 0, y = 0, row = 0;
			used.push_back( 0 );
			for ( uint32_t k : order )
			{
				Patch& p = patches[k];
				if ( x + p.bw > side )
				{
					x = 0;
					y += row;
					row = 0;
				}
				if ( y + p.bh > kMaxPicture )
				{
					used.push_back( 0 );
					x = y = row = 0;
				}
				p.picture = static_cast<int>( used.size() ) - 1;
				p.dx      = x;
				p.dy      = y;
				x += p.bw;
				row = std::max( row, p.bh );
				used.back() = std::max( used.back(), y + p.bh );
			}
			const bool alpha = img.hasAlphaChannel();
			std::vector<QImage> out( used.size() );
			for ( size_t i = 0; i < used.size(); ++i )
			{
				out[i] = QImage( side, std::min( kMaxPicture, powerOfTwo( used[i] ) ), alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888 );
				if ( out[i].isNull() ) return false; // (no memory: the picture as it is)
				out[i].fill( QColor( 128, 128, 128 ) );
			}
			const QImage source = img.convertToFormat( alpha ? QImage::Format_RGBA8888 : QImage::Format_RGB888 );
			const int    bpp    = alpha ? 4 : 3;
			for ( const Patch& p : patches )
			{
				const int w = std::min( p.bw, W - p.bx ), h = std::min( p.bh, H - p.by );
				for ( int r = 0; r < h; ++r )
					std::memcpy( out[static_cast<size_t>( p.picture )].scanLine( p.dy + r ) + bpp * p.dx, source.constScanLine( p.by + r ) + bpp * p.bx,
					             static_cast<size_t>( bpp ) * w );
			}
			for ( const QImage& o : out )
			{
				pictures.push_back( encoded( o ) );
				sizes.push_back( o.size() );
				++picturesCut;
			}
			for ( size_t i = 0; i < n; ++i )
			{
				const Patch& p = patches[patchOfTri[i]];
				pictureOf[i]   = p.picture;
				shiftOf[i]     = { { static_cast<float>( p.dx - p.bx ), static_cast<float>( p.dy - p.by ) } };
			}
			return true;
		}

		PaintTri paintTri( const Tri& tri, Batches& batches )
		{
			PaintTri p;
			for ( int k = 0; k < 3; ++k )
			{
				p.p[k] = m_vertices[tri.v[k]];
				for ( int c = 0; c < 3; ++c ) p.rgb[k][c] = tri.rgb[k][c];
			}
			p.batch = batches.id( tri.feature, m_mesh );
			p.lit   = m_lit[tri.feature] != 0;
			return p;
		}

		//! A coarse copy of 'ids': the corners of each model merged in cells of 'cell' metres (their place and colour the
		//! average of the corners in it), the triangles that still have three corners kept once; a coarser grid when that
		//! is still too many
		QByteArray coarseTile( const std::vector<uint32_t>& ids, const Box& box, double& cell )
		{
			std::vector<PaintTri> out;
			Batches               batches;
			for ( int attempt = 0; attempt < 8; ++attempt, cell *= 1.5 )
			{
				struct Cluster
				{
					double   p[3]   = { 0, 0, 0 };
					uint32_t rgb[3] = { 0, 0, 0 };
					uint32_t n      = 0;
				};
				std::unordered_map<uint64_t, uint32_t> clusterOf;
				std::vector<Cluster>                   clusters;
				std::vector<std::array<uint32_t, 4>>   kept; // (feature, three clusters)
				struct TripleHash
				{
					size_t operator()( const std::array<uint32_t, 3>& a ) const
					{
						return static_cast<size_t>( a[0] ) * 0x9E3779B97F4A7C15ull ^ static_cast<size_t>( a[1] ) * 0xC2B2AE3D27D4EB4Full ^ static_cast<size_t>( a[2] );
					}
				};
				std::unordered_set<std::array<uint32_t, 3>, TripleHash> seen;
				for ( uint32_t t : ids )
				{
					const Tri& tri = m_tris[t];
					uint32_t   c[3];
					for ( int k = 0; k < 3; ++k )
					{
						const std::array<double, 3>& v = m_vertices[tri.v[k]];
						uint64_t key = tri.feature & 0xFFFFFFF;
						for ( int a = 0; a < 3; ++a ) key = ( key << 12 ) | static_cast<uint64_t>( std::clamp( static_cast<int>( ( v[a] - box.lo[a] ) / cell ), 0, 4095 ) );
						auto it = clusterOf.find( key );
						if ( it == clusterOf.end() )
						{
							it = clusterOf.emplace( key, static_cast<uint32_t>( clusters.size() ) ).first;
							clusters.emplace_back();
						}
						Cluster& cl = clusters[it->second];
						for ( int a = 0; a < 3; ++a )
						{
							cl.p[a] += v[a];
							cl.rgb[a] += tri.rgb[k][a];
						}
						++cl.n;
						c[k] = it->second;
					}
					if ( c[0] == c[1] || c[1] == c[2] || c[0] == c[2] ) continue;
					std::array<uint32_t, 3> sorted = { c[0], c[1], c[2] };
					std::sort( sorted.begin(), sorted.end() );
					if ( !seen.insert( sorted ).second ) continue;
					kept.push_back( { tri.feature, c[0], c[1], c[2] } );
				}
				if ( kept.size() > kMaxLeafTriangles && attempt < 7 ) continue;
				out.reserve( kept.size() );
				for ( const auto& k : kept )
				{
					PaintTri p;
					for ( int j = 0; j < 3; ++j )
					{
						const Cluster& cl = clusters[k[1 + j]];
						for ( int a = 0; a < 3; ++a )
						{
							p.p[j][a]   = cl.p[a] / cl.n;
							p.rgb[j][a] = static_cast<uint8_t>( ( cl.rgb[a] + cl.n / 2 ) / cl.n );
						}
					}
					p.batch = batches.id( k[0], m_mesh );
					p.lit   = m_lit[k[0]] != 0;
					out.push_back( p );
				}
				break;
			}
			if ( out.empty() ) return QByteArray();
			std::vector<Primitive> prims;
			const std::array<double, 3> centre = box.centre();
			paintedPrimitives( out, centre, prims );
			return b3dmOf( prims, centre, batches );
		}

		Tiles3D::Mesh&                      m_mesh;
		Output&                             m_out;
		const Tiles3D::Progress&            m_progress;
		std::vector<std::array<double, 3>>  m_vertices;
		std::vector<Tri>                    m_tris;
		std::vector<char>                   m_lit; //!< per model: one colour (lit)
		std::vector<QImage>                 m_pictures;
		size_t                              m_done = 0;
	};

	//! The tileset JSON and the end of the output
	bool finishTileset( Output& out, TileNode& root, const Frame& frame, const char* refine, const QJsonObject& extras, const QJsonObject& properties, QString& error )
	{
		QJsonObject r = root.json();
		r["transform"] = frame.transform();
		r["refine"]    = refine;
		QJsonObject tileset;
		tileset["asset"] = QJsonObject{ { "version", "1.0" }, { "extras", extras } };
		if ( !properties.isEmpty() ) tileset["properties"] = properties;
		// (shown from as far as the whole of it is worth drawing: its size, and more than the root's own error)
		tileset["geometricError"] = std::max( root.box.diagonal(), 2.0 * root.geometricError );
		tileset["root"]           = r;
		if ( !out.add( QStringLiteral( "tileset.json" ), QJsonDocument( tileset ).toJson( QJsonDocument::Indented ) ) )
		{
			out.finish( error );
			if ( error.isEmpty() ) error = QStringLiteral( "Writing the tileset failed (is the disk full?)." );
			out.abort();
			return false;
		}
		if ( !out.finish( error ) )
		{
			out.abort();
			return false;
		}
		return true;
	}

	QString megabytes( quint64 bytes )
	{
		return bytes >= 10ull * 1024 * 1024 ? QStringLiteral( "%1 MB" ).arg( bytes / ( 1024.0 * 1024.0 ), 0, 'f', 0 )
		                                    : QStringLiteral( "%1 MB" ).arg( bytes / ( 1024.0 * 1024.0 ), 0, 'f', 1 );
	}

	QString placeOf( double lon, double lat )
	{
		return QStringLiteral( "%1 %2, %3 %4" )
		    .arg( std::abs( lon ), 0, 'f', 5 )
		    .arg( lon >= 0 ? QStringLiteral( "E" ) : QStringLiteral( "W" ) )
		    .arg( std::abs( lat ), 0, 'f', 5 )
		    .arg( lat >= 0 ? QStringLiteral( "N" ) : QStringLiteral( "S" ) );
	}

	// ------------------------------------------------------------------------------------------------------------
	// The geoid (data/egm96_15.bin, see data/EGM96_README.txt)
	// ------------------------------------------------------------------------------------------------------------

	struct Geoid
	{
		int                  rows = 0, cols = 0;
		double               lat0 = 90.0, lon0 = -180.0, step = 0.25;
		std::vector<int32_t> cm; //!< centimetres, row by row
	};

	const Geoid& geoid()
	{
		static const Geoid g = []
		{
			Geoid out;
			QFile f( QStringLiteral( ":/LCM/geodata/egm96_15.bin" ) );
			if ( !f.open( QIODevice::ReadOnly ) ) return out;
			const QByteArray all = f.readAll();
			if ( all.size() < 44 || !all.startsWith( "LCMEGM96" ) ) return out;
			int32_t rows = 0, cols = 0;
			double  lat0 = 0, lon0 = 0, step = 0;
			std::memcpy( &rows, all.constData() + 8, 4 );
			std::memcpy( &cols, all.constData() + 12, 4 );
			std::memcpy( &lat0, all.constData() + 16, 8 );
			std::memcpy( &lon0, all.constData() + 24, 8 );
			std::memcpy( &step, all.constData() + 32, 8 );
			const QByteArray raw = qUncompress( all.mid( 40 ) );
			if ( rows < 2 || cols < 2 || step <= 0 || raw.size() != static_cast<qsizetype>( rows ) * cols * 2 ) return out;
			out.rows = rows;
			out.cols = cols;
			out.lat0 = lat0;
			out.lon0 = lon0;
			out.step = step;
			out.cm.resize( static_cast<size_t>( rows ) * cols );
			const uchar* p = reinterpret_cast<const uchar*>( raw.constData() );
			for ( int r = 0; r < rows; ++r )
			{
				int32_t sum = 0;
				for ( int c = 0; c < cols; ++c )
				{
					const size_t i = static_cast<size_t>( r ) * cols + c;
					sum += static_cast<int16_t>( p[2 * i] | ( p[2 * i + 1] << 8 ) );
					out.cm[i] = sum;
				}
			}
			return out;
		}();
		return g;
	}
}

namespace Tiles3D
{
	double GeoidHeight( double latitude, double longitude )
	{
		const Geoid& g = geoid();
		if ( g.cm.empty() || !std::isfinite( latitude ) || !std::isfinite( longitude ) ) return std::numeric_limits<double>::quiet_NaN();
		double x = std::fmod( ( longitude - g.lon0 ) / g.step, static_cast<double>( g.cols ) );
		if ( x < 0 ) x += g.cols;
		const double y  = std::clamp( ( g.lat0 - latitude ) / g.step, 0.0, static_cast<double>( g.rows - 1 ) );
		const int    i0 = std::min( static_cast<int>( x ), g.cols - 1 ), j0 = std::min( static_cast<int>( y ), g.rows - 2 );
		const int    i1 = ( i0 + 1 ) % g.cols;
		const double fx = x - i0, fy = y - j0;
		auto at = [&]( int j, int i ) { return g.cm[static_cast<size_t>( j ) * g.cols + i] / 100.0; };
		return at( j0, i0 ) * ( 1 - fx ) * ( 1 - fy ) + at( j0, i1 ) * fx * ( 1 - fy ) + at( j0 + 1, i0 ) * ( 1 - fx ) * fy + at( j0 + 1, i1 ) * fx * fy;
	}

	bool WritePointCloud( const QString& path, PointCloud& pc, const Progress& progress, QStringList& notes, QString& error )
	{
		const size_t n = pc.lonLatHeight.size() / 3;
		if ( n == 0 )
		{
			error = QStringLiteral( "There are no points to write." );
			return false;
		}
		if ( n >= 0xFFFFFFF0ull )
		{
			error = QStringLiteral( "Over 4 billion points: save a part of the scan, or thin it first." );
			return false;
		}
		if ( progress && !progress( 0, QStringLiteral( "Placing the points on the globe" ) ) )
		{
			error = QStringLiteral( "Save cancelled." );
			return false;
		}

		// ---- the tiles' metres: east, north, up from the middle of the data ----
		Extent extent;
		for ( size_t i = 0; i < n; ++i ) extent.grow( pc.lonLatHeight[3 * i], pc.lonLatHeight[3 * i + 1], pc.lonLatHeight[3 * i + 2] );
		if ( !extent.valid() )
		{
			error = QStringLiteral( "The points are not in longitude / latitude, so they could not be put on the globe." );
			return false;
		}
		const double lonMid = 0.5 * ( extent.lon[0] + extent.lon[1] ), latMid = 0.5 * ( extent.lat[0] + extent.lat[1] );
		const Frame  frame( lonMid, latMid, extent.h[0] );
		Box          all;
		// (each point on its own, on every core; the box round them after, in turn - 14 Nov 2026, "can you improve
		// performance on leica")
		inParts( n, [&]( size_t begin, size_t end )
		{
			for ( size_t i = begin; i < end; ++i )
			{
				const std::array<double, 3> p = frame.local( pc.lonLatHeight[3 * i], pc.lonLatHeight[3 * i + 1], pc.lonLatHeight[3 * i + 2] );
				for ( int a = 0; a < 3; ++a ) pc.lonLatHeight[3 * i + a] = p[a];
			}
		} );
		for ( size_t i = 0; i < n; ++i ) all.grow( &pc.lonLatHeight[3 * i] );

		std::unique_ptr<Output> out = openOutput( path, error );
		if ( !out ) return false;
		PointWriter writer( pc, *out, progress );
		std::vector<uint32_t> ids( n );
		for ( size_t i = 0; i < n; ++i ) ids[i] = static_cast<uint32_t>( i );
		const double side = std::max( all.largest(), 0.01 );
		TileNode root = writer.build( ids, { all.lo[0], all.lo[1], all.lo[2] }, side, 0 );
		if ( writer.cancelled || writer.failed )
		{
			if ( writer.failed ) out->finish( error );
			out->abort();
			if ( writer.cancelled ) error = QStringLiteral( "Save cancelled." );
			else if ( error.isEmpty() ) error = QStringLiteral( "Writing the tiles failed (is the disk full?)." );
			return false;
		}

		QJsonObject properties;
		auto range = [&]( const char* name, double lo, double hi ) { properties[name] = QJsonObject{ { "minimum", lo }, { "maximum", hi } }; };
		QStringList kept;
		if ( pc.rgb.size() == 3 * n ) kept << QStringLiteral( "colours" );
		if ( pc.intensity.size() == n )
		{
			const auto mm = std::minmax_element( pc.intensity.begin(), pc.intensity.end() );
			range( "Intensity", *mm.first, *mm.second );
			kept << QStringLiteral( "intensity" );
		}
		if ( pc.classes.size() == n )
		{
			const auto mm = std::minmax_element( pc.classes.begin(), pc.classes.end() );
			range( "Classification", *mm.first, *mm.second );
			kept << QStringLiteral( "LAS classes" );
		}
		const QJsonObject extras{ { "generator", "Leica Cloud Mapper" }, { "name", pc.name }, { "description", pc.description } };
		if ( progress ) progress( 99, QStringLiteral( "Writing the tileset" ) );
		if ( !finishTileset( *out, root, frame, "ADD", extras, properties, error ) ) return false;

		const QLocale english( QLocale::English );
		notes << QStringLiteral( "3D Tiles 1.0 point cloud: %1 points in %2 tiles (%3 levels of detail%4)" )
		             .arg( english.toString( static_cast<qulonglong>( writer.written() ) ) )
		             .arg( english.toString( static_cast<qulonglong>( writer.tiles ) ) )
		             .arg( root.levels() )
		             .arg( kept.isEmpty() ? QString() : QStringLiteral( "; " ) + kept.join( ", " ) + QStringLiteral( " kept" ) );
		notes << QStringLiteral( "%1, centred at %2, heights %3 to %4 m above the WGS 84 ellipsoid" )
		             .arg( megabytes( out->bytes ), placeOf( lonMid, latMid ) )
		             .arg( extent.h[0], 0, 'f', 1 )
		             .arg( extent.h[1], 0, 'f', 1 );
		return true;
	}

	bool WriteMesh( const QString& path, Mesh& mesh, const Progress& progress, QStringList& notes, QString& error )
	{
		if ( progress && !progress( 0, QStringLiteral( "Placing the models on the globe" ) ) )
		{
			error = QStringLiteral( "Save cancelled." );
			return false;
		}
		Extent extent;
		size_t triangles = 0;
		for ( const MeshFeature& f : mesh.features )
		{
			for ( const auto& v : f.vertices ) extent.grow( v[0], v[1], v[2] );
			triangles += f.triangles.size();
		}
		if ( triangles == 0 || !extent.valid() )
		{
			error = triangles == 0 ? QStringLiteral( "The models have no triangles to write." )
			                       : QStringLiteral( "The models are not in longitude / latitude, so they could not be put on the globe." );
			return false;
		}
		if ( triangles >= 0xFFFFFFF0ull )
		{
			error = QStringLiteral( "Over 4 billion triangles: make the model lighter first." );
			return false;
		}
		const double lonMid = 0.5 * ( extent.lon[0] + extent.lon[1] ), latMid = 0.5 * ( extent.lat[0] + extent.lat[1] );
		const Frame  frame( lonMid, latMid, extent.h[0] );
		for ( MeshFeature& f : mesh.features )
			for ( auto& v : f.vertices ) v = frame.local( v[0], v[1], v[2] );

		std::unique_ptr<Output> out = openOutput( path, error );
		if ( !out ) return false;
		MeshWriter writer( mesh, *out, progress );
		writer.gather();
		for ( MeshFeature& f : mesh.features ) // (the writer has its own copy now)
		{
			std::vector<std::array<double, 3>>().swap( f.vertices );
			std::vector<std::array<unsigned, 3>>().swap( f.triangles );
		}
		if ( writer.triangles() == 0 )
		{
			out->abort();
			error = QStringLiteral( "The models have no triangles to write." );
			return false;
		}
		Box all;
		for ( const auto& v : writer.vertices() ) all.grow( v.data() );
		const bool split = writer.triangles() > kMaxLeafTriangles;
		if ( split )
		{
			if ( progress && !progress( 1, QStringLiteral( "Reading the textures' colours for the distant views" ) ) )
			{
				out->abort();
				error = QStringLiteral( "Save cancelled." );
				return false;
			}
			writer.sampleColours();
		}
		std::vector<uint32_t> ids( writer.triangles() );
		for ( size_t i = 0; i < ids.size(); ++i ) ids[i] = static_cast<uint32_t>( i );
		TileNode root = writer.build( ids, { all.lo[0], all.lo[1], all.lo[2] }, std::max( all.largest(), 0.01 ), 0 );
		writer.freePictures();
		if ( writer.cancelled || writer.failed )
		{
			if ( writer.failed ) out->finish( error );
			out->abort();
			if ( writer.cancelled ) error = QStringLiteral( "Save cancelled." );
			else if ( error.isEmpty() ) error = QStringLiteral( "Writing the tiles failed (is the disk full?)." );
			return false;
		}
		const QJsonObject extras{ { "generator", "Leica Cloud Mapper" }, { "name", mesh.name }, { "description", mesh.description } };
		if ( progress ) progress( 99, QStringLiteral( "Writing the tileset" ) );
		if ( !finishTileset( *out, root, frame, "REPLACE", extras, QJsonObject(), error ) ) return false;

		const QLocale english( QLocale::English );
		notes << QStringLiteral( "3D Tiles 1.0 (b3dm): %1 model%2, %3 triangles in %4 tile%5%6, every tile textured" )
		             .arg( mesh.features.size() )
		             .arg( mesh.features.size() == 1 ? "" : "s" )
		             .arg( english.toString( static_cast<qulonglong>( writer.triangles() ) ) )
		             .arg( writer.tiles )
		             .arg( writer.tiles == 1 ? "" : "s" )
		             .arg( writer.coarseTiles ? QStringLiteral( " (%1 levels of detail: %2 coarser copies for the distant views)" ).arg( root.levels() ).arg( writer.coarseTiles )
		                                      : QString() );
		notes << QStringLiteral( "%1, centred at %2, heights %3 to %4 m above the WGS 84 ellipsoid" )
		             .arg( megabytes( out->bytes ), placeOf( lonMid, latMid ) )
		             .arg( extent.h[0], 0, 'f', 1 )
		             .arg( extent.h[1], 0, 'f', 1 );
		return true;
	}
}
