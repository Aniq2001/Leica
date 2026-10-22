//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER PLUGIN: qAniqAI                     #
//#                                                                        #
//##########################################################################

#include "ccRasterIO.h"

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

namespace
{
	const float kNaN = std::numeric_limits<float>::quiet_NaN();

	//! a TIFF / BigTIFF file in memory (mapped), read in its byte order
	struct Tiff
	{
		const uchar* data = nullptr;
		qint64       size = 0;
		bool         big  = false; //!< big-endian ("MM")
		bool         bigTiff = false;

		bool ok( quint64 at, quint64 n ) const { return at <= static_cast<quint64>( size ) && n <= static_cast<quint64>( size ) - at; }
		quint16 u16( quint64 at ) const { return big ? qFromBigEndian<quint16>( data + at ) : qFromLittleEndian<quint16>( data + at ); }
		quint32 u32( quint64 at ) const { return big ? qFromBigEndian<quint32>( data + at ) : qFromLittleEndian<quint32>( data + at ); }
		quint64 u64( quint64 at ) const { return big ? qFromBigEndian<quint64>( data + at ) : qFromLittleEndian<quint64>( data + at ); }
		double  f64( quint64 at ) const { const quint64 b = u64( at ); double d; std::memcpy( &d, &b, 8 ); return d; }
		float   f32( quint64 at ) const { const quint32 b = u32( at ); float f; std::memcpy( &f, &b, 4 ); return f; }
	};

	struct Entry
	{
		quint16 tag = 0, type = 0;
		quint64 count = 0;
		quint64 at = 0; //!< where the values are (inline or not)
	};

	int typeSize( quint16 type )
	{
		switch ( type )
		{
			case 1: case 2: case 6: case 7: return 1;
			case 3: case 8: return 2;
			case 4: case 9: case 11: return 4;
			case 5: case 10: case 12: case 16: case 17: case 18: return 8;
			default: return 0;
		}
	}

	//! the numbers of an entry (integers or reals), as doubles
	std::vector<double> numbers( const Tiff& t, const Entry& e, size_t maxCount = 100000000 )
	{
		std::vector<double> v;
		const int ts = typeSize( e.type );
		if ( !ts || !t.ok( e.at, e.count * ts ) ) return v;
		const size_t n = static_cast<size_t>( std::min<quint64>( e.count, maxCount ) );
		v.reserve( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const quint64 a = e.at + i * ts;
			switch ( e.type )
			{
				case 1: case 7: v.push_back( t.data[a] ); break;
				case 6: v.push_back( static_cast<qint8>( t.data[a] ) ); break;
				case 3: v.push_back( t.u16( a ) ); break;
				case 8: v.push_back( static_cast<qint16>( t.u16( a ) ) ); break;
				case 4: v.push_back( t.u32( a ) ); break;
				case 9: v.push_back( static_cast<qint32>( t.u32( a ) ) ); break;
				case 11: v.push_back( t.f32( a ) ); break;
				case 12: v.push_back( t.f64( a ) ); break;
				case 16: case 18: v.push_back( static_cast<double>( t.u64( a ) ) ); break;
				case 17: v.push_back( static_cast<double>( static_cast<qint64>( t.u64( a ) ) ) ); break;
				case 5: { const double d = t.u32( a + 4 ); v.push_back( d ? t.u32( a ) / d : 0.0 ); break; }
				case 10: { const double d = static_cast<qint32>( t.u32( a + 4 ) ); v.push_back( d ? static_cast<qint32>( t.u32( a ) ) / d : 0.0 ); break; }
				default: break;
			}
		}
		return v;
	}
	//! the offsets / byte counts (exact 64-bit integers)
	std::vector<quint64> integers( const Tiff& t, const Entry& e )
	{
		std::vector<quint64> v;
		const int ts = typeSize( e.type );
		if ( !ts || !t.ok( e.at, e.count * ts ) ) return v;
		v.reserve( static_cast<size_t>( e.count ) );
		for ( quint64 i = 0; i < e.count; ++i )
		{
			const quint64 a = e.at + i * ts;
			switch ( e.type )
			{
				case 3: v.push_back( t.u16( a ) ); break;
				case 4: v.push_back( t.u32( a ) ); break;
				case 16: case 18: v.push_back( t.u64( a ) ); break;
				default: v.push_back( 0 ); break;
			}
		}
		return v;
	}

	//! TIFF's LZW (MSB first, codes of 9 to 12 bits, "early change")
	bool lzwDecode( const uchar* in, size_t inSize, QByteArray& out, size_t expected )
	{
		out.clear();
		out.reserve( static_cast<int>( expected ) );
		std::vector<std::pair<int, uchar>> table( 4096 ); // (prefix code, last byte)
		std::vector<int> lengths( 4096, 0 );
		for ( int i = 0; i < 256; ++i ) { table[i] = { -1, static_cast<uchar>( i ) }; lengths[i] = 1; }
		int next = 258, bits = 9, prev = -1;
		quint64 bitPos = 0;
		const quint64 totalBits = static_cast<quint64>( inSize ) * 8;
		std::vector<uchar> stringBuf( 4096 );
		auto emitCode = [&]( int code ) -> uchar
		{
			const int len = lengths[code];
			int c = code;
			for ( int k = len - 1; k >= 0; --k ) { stringBuf[k] = table[c].second; c = table[c].first; }
			out.append( reinterpret_cast<const char*>( stringBuf.data() ), len );
			return stringBuf[0];
		};
		while ( bitPos + bits <= totalBits && static_cast<size_t>( out.size() ) < expected )
		{
			int code = 0;
			for ( int b = 0; b < bits; ++b, ++bitPos ) code = ( code << 1 ) | ( ( in[bitPos >> 3] >> ( 7 - ( bitPos & 7 ) ) ) & 1 );
			if ( code == 257 ) break; // end of information
			if ( code == 256 ) { next = 258; bits = 9; prev = -1; continue; }
			if ( prev < 0 )
			{
				if ( code > 255 ) return false;
				emitCode( code );
				prev = code;
				continue;
			}
			uchar first;
			if ( code < next )
			{
				first = emitCode( code );
			}
			else if ( code == next )
			{
				// the code being defined: prev's string + its first byte
				int c = prev;
				uchar f = 0;
				while ( c >= 0 ) { f = table[c].second; c = table[c].first; }
				emitCode( prev );
				out.append( static_cast<char>( f ) );
				first = f;
			}
			else
				return false;
			if ( next < 4096 )
			{
				table[next]   = { prev, first };
				lengths[next] = lengths[prev] + 1;
				++next;
			}
			prev = code;
			if ( next + 1 >= ( 1 << bits ) && bits < 12 ) ++bits; // early change
		}
		return true;
	}

	bool packBitsDecode( const uchar* in, size_t inSize, QByteArray& out, size_t expected )
	{
		out.clear();
		size_t i = 0;
		while ( i < inSize && static_cast<size_t>( out.size() ) < expected )
		{
			const int n = static_cast<qint8>( in[i++] );
			if ( n >= 0 )
			{
				if ( i + n + 1 > inSize ) return false;
				out.append( reinterpret_cast<const char*>( in + i ), n + 1 );
				i += n + 1;
			}
			else if ( n != -128 )
			{
				if ( i >= inSize ) return false;
				out.append( QByteArray( 1 - n, static_cast<char>( in[i++] ) ) );
			}
		}
		return true;
	}

	bool readAsc( const QString& path, RasterIO::Raster& r, QString& error, size_t maxCells )
	{
		QFile file( path );
		if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) ) { error = QStringLiteral( "Cannot open %1" ).arg( path ); return false; }
		QTextStream in( &file );
		std::map<QString, double> head;
		QString word;
		bool centreX = false, centreY = false;
		while ( !in.atEnd() )
		{
			const qint64 pos = in.pos();
			in >> word;
			bool isNumber = false;
			word.toDouble( &isNumber );
			if ( isNumber || word.isEmpty() ) { in.seek( pos ); break; }
			double v = 0.0;
			in >> v;
			const QString key = word.toLower();
			if ( key == "xllcenter" ) centreX = true;
			if ( key == "yllcenter" ) centreY = true;
			head[key] = v;
		}
		auto get = [&]( std::initializer_list<const char*> keys, double fallback ) { for ( const char* k : keys ) if ( head.count( k ) ) return head[k]; return fallback; };
		r.cols = static_cast<int>( get( { "ncols" }, 0 ) );
		r.rows = static_cast<int>( get( { "nrows" }, 0 ) );
		if ( r.cols <= 0 || r.rows <= 0 ) { error = "Not an Arc ASCII grid (no ncols / nrows)."; return false; }
		if ( static_cast<size_t>( r.cols ) * r.rows > maxCells ) { error = QStringLiteral( "The grid has %1 x %2 cells - too many." ).arg( r.cols ).arg( r.rows ); return false; }
		r.dx = get( { "cellsize", "dx" }, 1.0 );
		r.dy = get( { "cellsize", "dy" }, r.dx );
		const double xll = get( { "xllcorner", "xllcenter" }, 0.0 ), yll = get( { "yllcorner", "yllcenter" }, 0.0 );
		r.left = centreX ? xll - 0.5 * r.dx : xll;
		const double bottom = centreY ? yll - 0.5 * r.dy : yll;
		r.top = bottom + r.rows * r.dy;
		r.georeferenced = true;
		r.hasNoData = head.count( "nodata_value" ) > 0;
		r.noData = get( { "nodata_value" }, -9999.0 );
		r.values.assign( static_cast<size_t>( r.cols ) * r.rows, kNaN );
		for ( size_t k = 0; k < r.values.size() && !in.atEnd(); ++k )
		{
			double v = 0.0;
			in >> v;
			if ( in.status() != QTextStream::Ok ) break;
			if ( !( r.hasNoData && v == r.noData ) ) r.values[k] = static_cast<float>( v );
		}
		r.kind = QStringLiteral( "Arc ASCII grid" );
		r.compression = QStringLiteral( "text" );
		return true;
	}
}

namespace RasterIO
{
	static bool readOwn( const QString& path, Raster& r, QString& error, size_t maxCells )
	{
		r = Raster();
		const QString suffix = QFileInfo( path ).suffix().toLower();
		bool ok = false;
		if ( suffix == "asc" ) ok = readAsc( path, r, error, maxCells );
		else
		{
			QFile file( path );
			if ( !file.open( QIODevice::ReadOnly ) ) { error = QStringLiteral( "Cannot open %1" ).arg( path ); return false; }
			Tiff t;
			t.size = file.size();
			t.data = file.map( 0, t.size );
			QByteArray whole;
			if ( !t.data )
			{
				whole = file.readAll(); // could not map: read it
				t.data = reinterpret_cast<const uchar*>( whole.constData() );
				t.size = whole.size();
			}
			if ( t.size < 16 || !( ( t.data[0] == 'I' && t.data[1] == 'I' ) || ( t.data[0] == 'M' && t.data[1] == 'M' ) ) )
			{
				error = "Not a TIFF file.";
				return false;
			}
			t.big = t.data[0] == 'M';
			const quint16 version = t.u16( 2 );
			quint64 ifd = 0;
			if ( version == 42 ) ifd = t.u32( 4 );
			else if ( version == 43 ) { t.bigTiff = true; ifd = t.u64( 8 ); }
			else { error = "Not a TIFF file (unknown version)."; return false; }

			// ---- the first directory (the full-size image; the next ones are overviews) ----
			std::map<quint16, Entry> tags;
			{
				const quint64 countSize = t.bigTiff ? 8 : 2, entrySize = t.bigTiff ? 20 : 12, inlineSize = t.bigTiff ? 8 : 4;
				if ( !t.ok( ifd, countSize ) ) { error = "The TIFF is damaged (no directory)."; return false; }
				const quint64 count = t.bigTiff ? t.u64( ifd ) : t.u16( ifd );
				if ( !t.ok( ifd + countSize, count * entrySize ) ) { error = "The TIFF is damaged (directory)."; return false; }
				for ( quint64 i = 0; i < count; ++i )
				{
					const quint64 a = ifd + countSize + i * entrySize;
					Entry e;
					e.tag   = t.u16( a );
					e.type  = t.u16( a + 2 );
					e.count = t.bigTiff ? t.u64( a + 4 ) : t.u32( a + 4 );
					const quint64 valueAt = a + ( t.bigTiff ? 12 : 8 );
					const quint64 bytes = e.count * static_cast<quint64>( std::max( 1, typeSize( e.type ) ) );
					e.at = bytes <= inlineSize ? valueAt : ( t.bigTiff ? t.u64( valueAt ) : t.u32( valueAt ) );
					tags[e.tag] = e;
				}
			}
			auto num = [&]( quint16 tag, double fallback ) { auto it = tags.find( tag ); if ( it == tags.end() ) return fallback; const auto v = numbers( t, it->second, 1 ); return v.empty() ? fallback : v[0]; };
			r.cols = static_cast<int>( num( 256, 0 ) );
			r.rows = static_cast<int>( num( 257, 0 ) );
			if ( r.cols <= 0 || r.rows <= 0 ) { error = "The TIFF has no image size."; return false; }
			if ( static_cast<size_t>( r.cols ) * r.rows > maxCells )
			{
				error = QStringLiteral( "The raster has %1 x %2 cells (%3 million) - too many to load. Export it at a coarser cell size." )
				            .arg( r.cols ).arg( r.rows ).arg( static_cast<double>( r.cols ) * r.rows / 1e6, 0, 'f', 0 );
				return false;
			}
			const int bits = static_cast<int>( num( 258, 1 ) ), comp = static_cast<int>( num( 259, 1 ) ), spp = static_cast<int>( num( 277, 1 ) );
			const int planar = static_cast<int>( num( 284, 1 ) ), predictor = static_cast<int>( num( 317, 1 ) ), format = static_cast<int>( num( 339, 1 ) );
			r.bandsInFile = spp;
			if ( bits != 8 && bits != 16 && bits != 32 && bits != 64 ) { error = QStringLiteral( "%1-bit samples are not supported (8, 16, 32 or 64)." ).arg( bits ); return false; }
			const std::map<int, QString> comps = { { 1, "none" }, { 5, "LZW" }, { 8, "Deflate" }, { 32946, "Deflate" }, { 32773, "PackBits" } };
			if ( !comps.count( comp ) )
			{
				const std::map<int, QString> known = { { 7, "JPEG" }, { 34887, "LERC" }, { 50000, "ZSTD" }, { 34925, "LZMA" }, { 50001, "WebP" }, { 6, "old JPEG" } };
				error = QStringLiteral( "This GeoTIFF is compressed with %1, which cannot be read here. Export it again with LZW or Deflate compression (or none)." )
				            .arg( known.count( comp ) ? known.at( comp ) : QStringLiteral( "method %1" ).arg( comp ) );
				return false;
			}
			r.compression = comps.at( comp ) + ( predictor == 2 ? QStringLiteral( ", predictor" ) : predictor == 3 ? QStringLiteral( ", floating point predictor" ) : QString() );
			const int bytesPer = bits / 8;
			const int pixelSamples = planar == 2 ? 1 : spp; // separate planes: the first plane's blocks are band 1
			const bool tiled = tags.count( 322 ) && tags.count( 324 );
			const int blockW = tiled ? static_cast<int>( num( 322, r.cols ) ) : r.cols;
			const int blockH = tiled ? static_cast<int>( num( 323, r.rows ) ) : std::max( 1, std::min( r.rows, static_cast<int>( num( 278, r.rows ) ) ) );
			const std::vector<quint64> offsets = integers( t, tags[tiled ? 324 : 273] );
			const std::vector<quint64> counts  = integers( t, tags[tiled ? 325 : 279] );
			const int across = ( r.cols + blockW - 1 ) / blockW, down = ( r.rows + blockH - 1 ) / blockH;
			if ( offsets.size() < static_cast<size_t>( across ) * down || counts.size() < offsets.size() ) { error = "The TIFF is damaged (strip or tile table)."; return false; }

			// ---- every block: decompress, undo the predictor, place its samples (band 1) ----
			r.values.assign( static_cast<size_t>( r.cols ) * r.rows, kNaN );
			const size_t rowBytes = static_cast<size_t>( blockW ) * pixelSamples * bytesPer;
			QByteArray raw, prefixed;
			std::vector<uchar> tmp;
			for ( int by = 0; by < down; ++by )
				for ( int bx = 0; bx < across; ++bx )
				{
					const size_t b = static_cast<size_t>( by ) * across + bx;
					const int hHere = tiled ? blockH : std::min( blockH, r.rows - by * blockH );
					const size_t expected = rowBytes * hHere;
					if ( !t.ok( offsets[b], counts[b] ) ) { error = "The TIFF is damaged (a block lies outside the file)."; return false; }
					const uchar* src = t.data + offsets[b];
					const size_t srcSize = static_cast<size_t>( counts[b] );
					bool decoded = true;
					if ( comp == 1 ) raw = QByteArray::fromRawData( reinterpret_cast<const char*>( src ), static_cast<int>( std::min( srcSize, expected ) ) );
					else if ( comp == 5 ) decoded = lzwDecode( src, srcSize, raw, expected );
					else if ( comp == 32773 ) decoded = packBitsDecode( src, srcSize, raw, expected );
					else
					{
						// a zlib stream: qUncompress wants the size first (big-endian)
						prefixed.resize( static_cast<int>( srcSize + 4 ) );
						qToBigEndian<quint32>( static_cast<quint32>( expected ), reinterpret_cast<uchar*>( prefixed.data() ) );
						std::memcpy( prefixed.data() + 4, src, srcSize );
						raw = qUncompress( prefixed );
						decoded = !raw.isEmpty();
					}
					if ( !decoded || static_cast<size_t>( raw.size() ) < expected )
					{
						if ( !decoded ) { error = QStringLiteral( "A %1 block of the TIFF could not be decompressed." ).arg( comps.at( comp ) ); return false; }
						raw.append( QByteArray( static_cast<int>( expected - raw.size() ), '\0' ) ); // short block: zeros
					}
					uchar* d = reinterpret_cast<uchar*>( raw.data() );
					bool native = false; // the floating point predictor gives the host's byte order
					for ( int row = 0; row < hHere; ++row )
					{
						uchar* line = d + static_cast<size_t>( row ) * rowBytes;
						if ( predictor == 3 )
						{
							// bytes differenced along the row, then de-interleaved: most significant bytes first
							for ( size_t k = pixelSamples; k < rowBytes; ++k ) line[k] = static_cast<uchar>( line[k] + line[k - pixelSamples] );
							tmp.assign( line, line + rowBytes );
							const size_t values = rowBytes / bytesPer;
							for ( size_t v = 0; v < values; ++v )
								for ( int byte = 0; byte < bytesPer; ++byte )
								{
#if Q_BYTE_ORDER == Q_BIG_ENDIAN
									line[v * bytesPer + byte] = tmp[byte * values + v];
#else
									line[v * bytesPer + byte] = tmp[( bytesPer - byte - 1 ) * values + v];
#endif
								}
							native = true;
						}
					}
					auto sample = [&]( const uchar* p ) -> double
					{
						if ( native )
						{
							if ( bytesPer == 4 ) { float f; std::memcpy( &f, p, 4 ); return f; }
							double v; std::memcpy( &v, p, 8 ); return v;
						}
						switch ( bytesPer )
						{
							case 1: return format == 2 ? static_cast<double>( static_cast<qint8>( *p ) ) : static_cast<double>( *p );
							case 2: { const quint16 u = t.big ? qFromBigEndian<quint16>( p ) : qFromLittleEndian<quint16>( p ); return format == 2 ? static_cast<double>( static_cast<qint16>( u ) ) : static_cast<double>( u ); }
							case 4: { const quint32 u = t.big ? qFromBigEndian<quint32>( p ) : qFromLittleEndian<quint32>( p ); if ( format == 3 ) { float f; std::memcpy( &f, &u, 4 ); return f; } return format == 2 ? static_cast<double>( static_cast<qint32>( u ) ) : static_cast<double>( u ); }
							default: { const quint64 u = t.big ? qFromBigEndian<quint64>( p ) : qFromLittleEndian<quint64>( p ); if ( format == 3 ) { double f; std::memcpy( &f, &u, 8 ); return f; } return format == 2 ? static_cast<double>( static_cast<qint64>( u ) ) : static_cast<double>( u ); }
						}
					};
					for ( int row = 0; row < hHere; ++row )
					{
						const int y = by * blockH + row;
						if ( y >= r.rows ) break;
						const uchar* line = d + static_cast<size_t>( row ) * rowBytes;
						double acc = 0.0; // horizontal differencing (integers): running sum per sample
						for ( int col = 0; col < blockW; ++col )
						{
							const int x = bx * blockW + col;
							double v = sample( line + static_cast<size_t>( col ) * pixelSamples * bytesPer );
							if ( predictor == 2 )
							{
								acc = col == 0 ? v : acc + v;
								// wrap like the integer type does
								const double span = std::ldexp( 1.0, bits );
								if ( format == 2 ) { const double half = span / 2; while ( acc >= half ) acc -= span; while ( acc < -half ) acc += span; }
								else { while ( acc >= span ) acc -= span; while ( acc < 0 ) acc += span; }
								v = acc;
							}
							if ( x < r.cols ) r.values[static_cast<size_t>( y ) * r.cols + x] = static_cast<float>( v );
						}
					}
				}

			// ---- no data ----
			if ( tags.count( 42113 ) )
			{
				const Entry& e = tags[42113];
				if ( t.ok( e.at, e.count ) )
				{
					const QString s = QString::fromLatin1( reinterpret_cast<const char*>( t.data + e.at ), static_cast<int>( e.count ) ).trimmed().remove( QChar( '\0' ) );
					bool isNumber = false;
					const double v = s.toDouble( &isNumber );
					if ( isNumber ) { r.hasNoData = true; r.noData = v; }
					else if ( s.compare( "nan", Qt::CaseInsensitive ) == 0 ) { r.hasNoData = true; r.noData = std::numeric_limits<double>::quiet_NaN(); }
				}
			}
			for ( float& v : r.values )
			{
				if ( r.hasNoData && ( v == static_cast<float>( r.noData ) || ( std::isnan( r.noData ) && std::isnan( v ) ) ) ) v = kNaN;
				else if ( !std::isfinite( v ) || v <= -1.0e30f || v >= 1.0e30f ) v = kNaN; // float min / max: no data in most writers
			}

			// ---- where it is: tie point + pixel scale, or the transformation matrix; the EPSG code ----
			bool pixelIsPoint = false;
			if ( tags.count( 34735 ) )
			{
				const std::vector<double> keys = numbers( t, tags[34735] );
				for ( size_t k = 4; k + 3 < keys.size(); k += 4 )
				{
					const int id = static_cast<int>( keys[k] ), location = static_cast<int>( keys[k + 1] ), value = static_cast<int>( keys[k + 3] );
					if ( location != 0 ) continue;
					if ( id == 1025 ) pixelIsPoint = value == 2;
					if ( ( id == 3072 || id == 2048 ) && value > 0 && value < 32767 && ( r.epsg == 0 || id == 3072 ) ) r.epsg = value;
				}
			}
			if ( tags.count( 33922 ) && tags.count( 33550 ) )
			{
				const std::vector<double> tie = numbers( t, tags[33922] ), scale = numbers( t, tags[33550] );
				if ( tie.size() >= 6 && scale.size() >= 2 && scale[0] > 0 )
				{
					r.dx   = scale[0];
					r.dy   = std::fabs( scale[1] ) > 0 ? std::fabs( scale[1] ) : scale[0];
					r.left = tie[3] - tie[0] * r.dx;
					r.top  = tie[4] + tie[1] * r.dy;
					r.georeferenced = true;
				}
			}
			else if ( tags.count( 34264 ) )
			{
				const std::vector<double> m = numbers( t, tags[34264] );
				if ( m.size() >= 16 && m[0] > 0 && std::fabs( m[1] ) < 1e-9 && std::fabs( m[4] ) < 1e-9 )
				{
					r.dx = m[0];
					r.dy = std::fabs( m[5] );
					r.left = m[3];
					r.top  = m[7];
					r.georeferenced = true;
				}
			}
			if ( r.georeferenced && pixelIsPoint ) { r.left -= 0.5 * r.dx; r.top += 0.5 * r.dy; }
			r.kind = t.bigTiff ? QStringLiteral( "BigTIFF" ) : QStringLiteral( "GeoTIFF" );
			ok = true;
		}
		if ( !ok ) return false;
		r.valid = 0;
		r.minZ = std::numeric_limits<float>::max();
		r.maxZ = -std::numeric_limits<float>::max();
		for ( float v : r.values )
		{
			if ( std::isnan( v ) ) continue;
			++r.valid;
			r.minZ = std::min( r.minZ, v );
			r.maxZ = std::max( r.maxZ, v );
		}
		if ( r.valid == 0 ) { error = "The raster has no values (every cell is no-data)."; return false; }
		return true;
	}
}

#ifdef LCM_WITH_GDAL
#include "ccGdbWriter.h"

#include <cpl_error.h>
#include <gdal.h>
#include <ogr_srs_api.h>

namespace
{
	//! Any raster GDAL reads (Erdas IMG, VRT, SRTM HGT, USGS DEM, BIL / FLT, SAGA, Surfer GRD, netCDF, a GeoTIFF
	//! the reader above cannot decompress...): its first band, scale and offset applied, north up
	bool readGdal( const QString& path, RasterIO::Raster& r, QString& error, size_t maxCells )
	{
		r = RasterIO::Raster();
		QString why;
		if ( !GdbWriter::Available( why ) )
		{
			error = QStringLiteral( "This kind of raster needs the GDAL files in the \"gdal\" folder beside Leica Cloud Mapper, and they are not there." );
			return false;
		}
		CPLErrorReset();
		GDALDatasetH ds = GDALOpen( path.toUtf8().constData(), GA_ReadOnly );
		if ( !ds )
		{
			const QString message = QString::fromUtf8( CPLGetLastErrorMsg() ).trimmed();
			error = message.isEmpty() ? QStringLiteral( "Not a raster file Leica can read." ) : QStringLiteral( "Not a raster Leica can read: %1" ).arg( message );
			return false;
		}
		r.cols = GDALGetRasterXSize( ds );
		r.rows = GDALGetRasterYSize( ds );
		r.bandsInFile = GDALGetRasterCount( ds );
		if ( r.bandsInFile < 1 || r.cols <= 0 || r.rows <= 0 )
		{
			GDALClose( ds );
			error = QStringLiteral( "The file has no raster band (a vector file? open it as a file: \"open <path>\")." );
			return false;
		}
		if ( static_cast<size_t>( r.cols ) * static_cast<size_t>( r.rows ) > maxCells )
		{
			GDALClose( ds );
			error = QStringLiteral( "The raster is too large to open whole (%1 x %2 cells)." ).arg( r.cols ).arg( r.rows );
			return false;
		}
		double gt[6] = { 0, 1, 0, 0, 0, 1 };
		bool flip = false;
		if ( GDALGetGeoTransform( ds, gt ) == CE_None && !( gt[0] == 0.0 && gt[1] == 1.0 && gt[3] == 0.0 && std::fabs( gt[5] ) == 1.0 ) && gt[1] > 0.0 )
		{
			r.dx   = gt[1];
			r.dy   = std::fabs( gt[5] );
			r.left = gt[0];
			flip   = gt[5] > 0.0; // (rows going north: turned over)
			r.top  = flip ? gt[3] + r.rows * gt[5] : gt[3];
			r.georeferenced = true;
		}
		GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
		int hasNoData = 0;
		const double noData = GDALGetRasterNoDataValue( band, &hasNoData );
		r.hasNoData = hasNoData != 0;
		r.noData    = noData;
		int hasScale = 0, hasOffset = 0;
		const double scale = GDALGetRasterScale( band, &hasScale ), offset = GDALGetRasterOffset( band, &hasOffset );
		try
		{
			r.values.resize( static_cast<size_t>( r.cols ) * r.rows );
		}
		catch ( const std::bad_alloc& )
		{
			GDALClose( ds );
			error = QStringLiteral( "Not enough memory for the raster (%1 x %2 cells)." ).arg( r.cols ).arg( r.rows );
			return false;
		}
		for ( int y0 = 0; y0 < r.rows; y0 += 256 )
		{
			const int n = std::min( 256, r.rows - y0 );
			if ( GDALRasterIO( band, GF_Read, 0, y0, r.cols, n, &r.values[static_cast<size_t>( y0 ) * r.cols], r.cols, n, GDT_Float32, 0, 0 ) != CE_None )
			{
				const QString message = QString::fromUtf8( CPLGetLastErrorMsg() ).trimmed();
				GDALClose( ds );
				error = QStringLiteral( "The raster could not be read%1." ).arg( message.isEmpty() ? QString() : QStringLiteral( ": " ) + message );
				return false;
			}
		}
		const float kNaN = std::numeric_limits<float>::quiet_NaN();
		const float nd   = static_cast<float>( noData );
		for ( float& v : r.values )
		{
			if ( r.hasNoData && ( v == nd || ( std::isnan( noData ) && std::isnan( v ) ) ) ) { v = kNaN; continue; }
			if ( hasScale && scale != 0.0 && scale != 1.0 ) v = static_cast<float>( v * scale );
			if ( hasOffset && offset != 0.0 ) v = static_cast<float>( v + offset );
		}
		if ( flip )
			for ( int y = 0; y < r.rows / 2; ++y )
				std::swap_ranges( r.values.begin() + static_cast<std::ptrdiff_t>( y ) * r.cols, r.values.begin() + static_cast<std::ptrdiff_t>( y + 1 ) * r.cols,
				                  r.values.begin() + static_cast<std::ptrdiff_t>( r.rows - 1 - y ) * r.cols );
		// the coordinate system's EPSG code, when it has one
		const char* wkt = GDALGetProjectionRef( ds );
		if ( wkt && *wkt )
		{
			OGRSpatialReferenceH srs = OSRNewSpatialReference( wkt );
			if ( srs )
			{
				OSRAutoIdentifyEPSG( srs );
				const char* code = OSRGetAuthorityCode( srs, nullptr );
				if ( code ) r.epsg = QString::fromLatin1( code ).toInt();
				OSRDestroySpatialReference( srs );
			}
		}
		r.kind = QString::fromUtf8( GDALGetDriverLongName( GDALGetDatasetDriver( ds ) ) );
		const char* compression = GDALGetMetadataItem( ds, "COMPRESSION", "IMAGE_STRUCTURE" );
		r.compression = compression ? QString::fromUtf8( compression ).toLower() : QStringLiteral( "read by GDAL" );
		GDALClose( ds );
		return true;
	}
}
#endif

namespace RasterIO
{
	bool Read( const QString& path, Raster& r, QString& error, size_t maxCells )
	{
		const QString suffix = QFileInfo( path ).suffix().toLower();
		const bool own = suffix == "tif" || suffix == "tiff" || suffix == "asc";
		bool ok = own && readOwn( path, r, error, maxCells );
#ifdef LCM_WITH_GDAL
		// anything else, and a TIFF the reader above cannot decompress (JPEG, ZSTD, LERC...): through GDAL
		if ( !ok && suffix != "asc" )
		{
			QString gdalError;
			Raster g;
			if ( readGdal( path, g, gdalError, maxCells ) )
			{
				r  = std::move( g );
				ok = true;
			}
			else if ( !own )
			{
				error = gdalError;
			}
		}
#else
		if ( !own ) error = QStringLiteral( "Only GeoTIFF (.tif) and Arc ASCII grids (.asc) can be opened in this build." );
#endif
		if ( !ok ) return false;
		r.valid = 0;
		r.minZ = std::numeric_limits<float>::max();
		r.maxZ = -std::numeric_limits<float>::max();
		for ( float v : r.values )
		{
			if ( std::isnan( v ) ) continue;
			++r.valid;
			r.minZ = std::min( r.minZ, v );
			r.maxZ = std::max( r.maxZ, v );
		}
		if ( r.valid == 0 ) { error = "The raster has no values (every cell is no-data)."; return false; }
		return true;
	}
}
