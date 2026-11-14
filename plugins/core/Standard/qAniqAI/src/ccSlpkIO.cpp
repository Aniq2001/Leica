// Esri Scene Layer Packages (.slpk) of point clouds - see ccSlpkIO.h.
//
// What is written follows the I3S 2.0 Point Cloud Scene Layer specification (github.com/Esri/i3s-spec, docs/2.0 and
// 2.1: layer.pcsl, store.pcsl, nodePageDefinition.pcsl, node.pcsl, obb.cmn, attributeInfo.pcsl, statistics.pcsl,
// slpk_hashtable) and the package Esri's LEPCC repository ships as its test (testData/SMALL_AUTZEN_LAS_All.slpk, made by
// ArcGIS): the same file names (3dSceneLayer.json.gz, nodepages/N.json.gz, nodes/N/geometries/0.bin.pccxyz,
// nodes/N/attributes/K.bin.pccrgb | .bin.pccint | .bin.gz, statistics/K.json.gz, metadata.json, the hash table last),
// stored without compression in a ZIP64 archive whose central directory gives every offset in a ZIP64 extra field, as
// Esri's does. Checked against that package (9 Nov 2026):
//  - the OBB quaternion (x, y, z, w) turns the box's axes into ECEF - its columns are east, north and up there;
//  - the hash table's MD5 is of each name as it is written ("3dSceneLayer.json.gz" with its capitals), sorted as two
//    little-endian 64-bit numbers, 24 bytes an entry (the MD5, then the local header's offset);
//  - LEPCC's error: Esri uses 1 cm (8.98e-8 degree in longitude / latitude, 0.01 m in height).
// Node switching (the I3S level-of-detail model): a node's children replace it, so the leaves hold every point once and
// each inner node a thinned copy of what is under it (one point per 1/64 of its size).

#include "ccSlpkIO.h"

#include "include/lepcc_c_api.h" // (extern/lepcc: Esri's LEPCC, Apache 2.0)

#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QImage>
#include <QUuid>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <thread>
#include <unordered_map>

namespace
{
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
	uint32_t get16( const char* p ) { return static_cast<uint8_t>( p[0] ) | ( static_cast<uint32_t>( static_cast<uint8_t>( p[1] ) ) << 8 ); }
	uint32_t get32( const char* p ) { return get16( p ) | ( get16( p + 2 ) << 16 ); }
	uint64_t get64( const char* p ) { return get32( p ) | ( static_cast<uint64_t>( get32( p + 4 ) ) << 32 ); }

	//! 'data' gzipped (RFC 1952): Qt's zlib stream without its 2-byte header and Adler-32, in a gzip wrapper
	QByteArray gzip( const QByteArray& data )
	{
		const QByteArray z = qCompress( data, 6 ); // (4 bytes of size, the zlib stream)
		QByteArray out;
		out.reserve( z.size() + 18 );
		out.append( "\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\x0b", 10 ); // (deflate, no name, no time, NTFS - as Esri's)
		if ( z.size() > 10 ) out.append( z.constData() + 6, z.size() - 10 );
		else out.append( "\x03\x00", 2 ); // (an empty deflate block)
		put32( out, crc32Of( data.constData(), static_cast<size_t>( data.size() ) ) );
		put32( out, static_cast<uint32_t>( data.size() ) );
		return out;
	}

	//! A raw deflate stream (RFC 1951) inflated: the reader's (gzipped JSON and attributes; zlib is not in this build)
	class Inflater
	{
	public:
		Inflater( const uint8_t* in, size_t size, QByteArray& out ) : m_in( in ), m_size( size ), m_out( out ) {}

		bool run()
		{
			int last = 0;
			do
			{
				last = bits( 1 );
				const int type = bits( 2 );
				if ( m_error ) return false;
				bool ok = false;
				if ( type == 0 ) ok = stored();
				else if ( type == 1 ) ok = fixed();
				else if ( type == 2 ) ok = dynamic();
				if ( !ok || m_error ) return false;
			} while ( !last );
			return true;
		}
		size_t used() const { return m_pos; }

	private:
		static constexpr int kMaxBits = 15;
		struct Huffman
		{
			short count[kMaxBits + 1];
			short symbol[320];
		};

		int bits( int need )
		{
			uint64_t value = m_bitBuf;
			while ( m_bitCount < need )
			{
				if ( m_pos >= m_size )
				{
					m_error = true;
					return 0;
				}
				value |= static_cast<uint64_t>( m_in[m_pos++] ) << m_bitCount;
				m_bitCount += 8;
			}
			m_bitBuf = value >> need;
			m_bitCount -= need;
			return static_cast<int>( value & ( ( 1ull << need ) - 1 ) );
		}

		bool stored()
		{
			m_bitBuf   = 0;
			m_bitCount = 0;
			if ( m_pos + 4 > m_size ) return false;
			const unsigned len  = m_in[m_pos] | ( m_in[m_pos + 1] << 8 );
			const unsigned nlen = m_in[m_pos + 2] | ( m_in[m_pos + 3] << 8 );
			m_pos += 4;
			if ( len != ( ~nlen & 0xFFFF ) || m_pos + len > m_size ) return false;
			m_out.append( reinterpret_cast<const char*>( m_in + m_pos ), static_cast<int>( len ) );
			m_pos += len;
			return true;
		}

		int decode( const Huffman& h )
		{
			int code = 0, first = 0, index = 0;
			for ( int len = 1; len <= kMaxBits; ++len )
			{
				code |= bits( 1 );
				if ( m_error ) return -1;
				const int count = h.count[len];
				if ( code - count < first ) return h.symbol[index + ( code - first )];
				index += count;
				first += count;
				first <<= 1;
				code <<= 1;
			}
			return -1;
		}

		static int construct( Huffman& h, const short* length, int n )
		{
			for ( int len = 0; len <= kMaxBits; ++len ) h.count[len] = 0;
			for ( int s = 0; s < n; ++s ) h.count[length[s]]++;
			if ( h.count[0] == n ) return 0;
			int left = 1;
			for ( int len = 1; len <= kMaxBits; ++len )
			{
				left <<= 1;
				left -= h.count[len];
				if ( left < 0 ) return left;
			}
			short offs[kMaxBits + 1];
			offs[1] = 0;
			for ( int len = 1; len < kMaxBits; ++len ) offs[len + 1] = static_cast<short>( offs[len] + h.count[len] );
			for ( int s = 0; s < n; ++s )
				if ( length[s] != 0 ) h.symbol[offs[length[s]]++] = static_cast<short>( s );
			return left;
		}

		bool codes( const Huffman& lencode, const Huffman& distcode )
		{
			static const short lens[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
			static const short lext[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
			static const short dists[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097,
			                                 6145, 8193, 12289, 16385, 24577 };
			static const short dext[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };
			for ( ;; )
			{
				int symbol = decode( lencode );
				if ( symbol < 0 ) return false;
				if ( symbol < 256 ) m_out.append( static_cast<char>( symbol ) );
				else if ( symbol == 256 ) return true;
				else
				{
					symbol -= 257;
					if ( symbol >= 29 ) return false;
					const int len = lens[symbol] + bits( lext[symbol] );
					symbol = decode( distcode );
					if ( symbol < 0 || symbol >= 30 ) return false;
					const int dist = dists[symbol] + bits( dext[symbol] );
					if ( m_error || dist > m_out.size() ) return false;
					const int from = m_out.size() - dist;
					for ( int k = 0; k < len; ++k ) m_out.append( m_out.at( from + k ) );
				}
			}
		}

		bool fixed()
		{
			static Huffman lencode, distcode;
			static const bool made = []
			{
				short lengths[320];
				int s = 0;
				for ( ; s < 144; ++s ) lengths[s] = 8;
				for ( ; s < 256; ++s ) lengths[s] = 9;
				for ( ; s < 280; ++s ) lengths[s] = 7;
				for ( ; s < 288; ++s ) lengths[s] = 8;
				construct( lencode, lengths, 288 );
				for ( s = 0; s < 30; ++s ) lengths[s] = 5;
				construct( distcode, lengths, 30 );
				return true;
			}();
			( void )made;
			return codes( lencode, distcode );
		}

		bool dynamic()
		{
			static const short order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			const int nlen  = bits( 5 ) + 257;
			const int ndist = bits( 5 ) + 1;
			const int ncode = bits( 4 ) + 4;
			if ( m_error || nlen > 286 || ndist > 30 ) return false;
			short lengths[320] = {};
			int index = 0;
			for ( ; index < ncode; ++index ) lengths[order[index]] = static_cast<short>( bits( 3 ) );
			for ( ; index < 19; ++index ) lengths[order[index]] = 0;
			Huffman lencode, distcode;
			if ( construct( lencode, lengths, 19 ) != 0 ) return false;
			index = 0;
			while ( index < nlen + ndist )
			{
				int symbol = decode( lencode );
				if ( symbol < 0 ) return false;
				if ( symbol < 16 ) lengths[index++] = static_cast<short>( symbol );
				else
				{
					short len = 0;
					if ( symbol == 16 )
					{
						if ( index == 0 ) return false;
						len    = lengths[index - 1];
						symbol = 3 + bits( 2 );
					}
					else if ( symbol == 17 ) symbol = 3 + bits( 3 );
					else symbol = 11 + bits( 7 );
					if ( m_error || index + symbol > nlen + ndist ) return false;
					while ( symbol-- ) lengths[index++] = len;
				}
			}
			if ( lengths[256] == 0 ) return false;
			int err = construct( lencode, lengths, nlen );
			if ( err && ( err < 0 || nlen != lencode.count[0] + lencode.count[1] ) ) return false;
			err = construct( distcode, lengths + nlen, ndist );
			if ( err && ( err < 0 || ndist != distcode.count[0] + distcode.count[1] ) ) return false;
			return codes( lencode, distcode );
		}

		const uint8_t* m_in;
		size_t         m_size;
		size_t         m_pos      = 0;
		uint64_t       m_bitBuf   = 0;
		int            m_bitCount = 0;
		bool           m_error    = false;
		QByteArray&    m_out;
	};

	//! A gzip member (RFC 1952) unzipped; false when 'data' is not one
	bool gunzip( const QByteArray& data, QByteArray& out )
	{
		out.clear();
		const char* p = data.constData();
		const size_t n = static_cast<size_t>( data.size() );
		if ( n < 18 || static_cast<uint8_t>( p[0] ) != 0x1f || static_cast<uint8_t>( p[1] ) != 0x8b || p[2] != 8 ) return false;
		const int flags = static_cast<uint8_t>( p[3] );
		size_t pos = 10;
		if ( flags & 4 )
		{
			if ( pos + 2 > n ) return false;
			pos += 2 + get16( p + pos );
		}
		for ( int bit : { 8, 16 } )
			if ( flags & bit )
			{
				while ( pos < n && p[pos] != 0 ) ++pos;
				++pos;
			}
		if ( flags & 2 ) pos += 2;
		if ( pos >= n ) return false;
		const uint32_t size = get32( p + n - 4 );
		if ( size < ( 1u << 30 ) ) out.reserve( static_cast<int>( size ) );
		Inflater inflater( reinterpret_cast<const uint8_t*>( p + pos ), n - pos, out );
		if ( !inflater.run() ) return false;
		return crc32Of( out.constData(), static_cast<size_t>( out.size() ) ) == get32( p + n - 8 );
	}

	// ------------------------------------------------------------------------------------------------------------
	// The package: a ZIP64 archive, stored (no compression), its hash table last (as Esri's)
	// ------------------------------------------------------------------------------------------------------------

	class ZipStore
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

		bool add( const QString& name, const QByteArray& data )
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
			put16( header, 45 ); // (version 4.5: ZIP64)
			put16( header, 0 );  // flags
			put16( header, 0 );  // stored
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
			return true;
		}

		bool close( QString& error )
		{
			// ---- the hash table (slpk_hashtable): the MD5 of each name and its local header's offset, sorted ----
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
			QByteArray table;
			table.reserve( static_cast<int>( keys.size() * 24 ) );
			for ( const Key& k : keys )
			{
				put64( table, k.a );
				put64( table, k.b );
				put64( table, k.offset );
			}
			add( QStringLiteral( "@specialIndexFileHASH128@" ), table );

			// ---- the central directory: every offset in a ZIP64 extra field ----
			const uint64_t cdStart = static_cast<uint64_t>( m_file.pos() );
			QByteArray cd;
			for ( const Entry& e : m_entries )
			{
				put32( cd, 0x02014b50 );
				put16( cd, 45 );
				put16( cd, 45 );
				put16( cd, 0 );
				put16( cd, 0 );
				put16( cd, m_time );
				put16( cd, m_date );
				put32( cd, e.crc );
				put32( cd, e.size );
				put32( cd, e.size );
				put16( cd, static_cast<uint32_t>( e.name.size() ) );
				put16( cd, 12 ); // (the ZIP64 extra field)
				put16( cd, 0 );
				put16( cd, 0 );
				put16( cd, 0 );
				put32( cd, 0 );
				put32( cd, 0xFFFFFFFFu );
				cd.append( e.name );
				put16( cd, 0x0001 );
				put16( cd, 8 );
				put64( cd, e.offset );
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
			// ZIP64 end of central directory record, its locator, then the classic record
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

		void abort()
		{
			m_file.close();
			m_file.remove();
		}

		bool failed() const { return m_failed; }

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
		uint16_t           m_time   = 0, m_date = 0;
		bool               m_failed = false;
	};

	//! A zip archive's files (stored or deflated; ZIP64 too), read one at a time
	class ZipReader
	{
	public:
		bool open( const QString& path, QString& error )
		{
			m_file.setFileName( path );
			if ( !m_file.open( QIODevice::ReadOnly ) )
			{
				error = QStringLiteral( "Could not open %1: %2" ).arg( QDir::toNativeSeparators( path ), m_file.errorString() );
				return false;
			}
			const qint64 size = m_file.size();
			const qint64 tail = std::min<qint64>( size, 65535 + 22 + 20 );
			m_file.seek( size - tail );
			const QByteArray end = m_file.read( tail );
			int eocd = -1;
			for ( int i = end.size() - 22; i >= 0; --i )
				if ( get32( end.constData() + i ) == 0x06054b50 )
				{
					eocd = i;
					break;
				}
			if ( eocd < 0 )
			{
				error = QStringLiteral( "%1 is not a scene layer package (SLPK): it is not a zip archive." ).arg( QFileInfo( path ).fileName() );
				return false;
			}
			uint64_t count   = get16( end.constData() + eocd + 10 );
			uint64_t cdSize  = get32( end.constData() + eocd + 12 );
			uint64_t cdStart = get32( end.constData() + eocd + 16 );
			if ( eocd >= 20 && get32( end.constData() + eocd - 20 ) == 0x07064b50 )
			{
				const uint64_t at = get64( end.constData() + eocd - 20 + 8 );
				m_file.seek( static_cast<qint64>( at ) );
				const QByteArray z64 = m_file.read( 56 );
				if ( z64.size() == 56 && get32( z64.constData() ) == 0x06064b50 )
				{
					count   = get64( z64.constData() + 32 );
					cdSize  = get64( z64.constData() + 40 );
					cdStart = get64( z64.constData() + 48 );
				}
			}
			if ( cdStart + cdSize > static_cast<uint64_t>( size ) || cdSize > ( 1ull << 31 ) )
			{
				error = QStringLiteral( "%1 is damaged (its list of files is cut off)." ).arg( QFileInfo( path ).fileName() );
				return false;
			}
			m_file.seek( static_cast<qint64>( cdStart ) );
			const QByteArray cd = m_file.read( static_cast<qint64>( cdSize ) );
			const char* p = cd.constData();
			size_t pos = 0;
			for ( uint64_t k = 0; k < count && pos + 46 <= static_cast<size_t>( cd.size() ); ++k )
			{
				if ( get32( p + pos ) != 0x02014b50 ) break;
				Entry e;
				e.method        = static_cast<uint16_t>( get16( p + pos + 10 ) );
				e.compressed    = get32( p + pos + 20 );
				e.size          = get32( p + pos + 24 );
				const int nameN = static_cast<int>( get16( p + pos + 28 ) );
				const int extra = static_cast<int>( get16( p + pos + 30 ) );
				const int note  = static_cast<int>( get16( p + pos + 32 ) );
				e.offset        = get32( p + pos + 42 );
				if ( pos + 46 + nameN + extra > static_cast<size_t>( cd.size() ) ) break;
				const QString name = QString::fromUtf8( p + pos + 46, nameN );
				// the ZIP64 extra field: the sizes and the offset that did not fit, in that order
				for ( size_t x = pos + 46 + nameN; x + 4 <= pos + 46 + nameN + extra; )
				{
					const uint32_t id = get16( p + x ), len = get16( p + x + 2 );
					if ( id == 0x0001 )
					{
						size_t f = x + 4;
						if ( e.size == 0xFFFFFFFFu && f + 8 <= x + 4 + len ) { e.size = get64( p + f ); f += 8; }
						if ( e.compressed == 0xFFFFFFFFu && f + 8 <= x + 4 + len ) { e.compressed = get64( p + f ); f += 8; }
						if ( e.offset == 0xFFFFFFFFu && f + 8 <= x + 4 + len ) { e.offset = get64( p + f ); f += 8; }
					}
					x += 4 + len;
				}
				m_names.push_back( name );
				m_lower.insert( name.toLower(), name );
				m_entries.insert( name, e );
				pos += 46 + nameN + extra + note;
			}
			if ( m_entries.isEmpty() )
			{
				error = QStringLiteral( "%1 holds no files." ).arg( QFileInfo( path ).fileName() );
				return false;
			}
			return true;
		}

		//! The name as it is in the archive ('name' in any case), or empty
		QString find( const QString& name ) const
		{
			if ( m_entries.contains( name ) ) return name;
			return m_lower.value( name.toLower() );
		}

		//! The first of 'name' + one of 'endings' in the archive, or empty
		QString findAny( const QString& name, const QStringList& endings ) const
		{
			for ( const QString& ending : endings )
			{
				const QString found = find( name + ending );
				if ( !found.isEmpty() ) return found;
			}
			return QString();
		}

		//! The file 'name' as it is stored (a .gz still gzipped)
		bool read( const QString& name, QByteArray& data )
		{
			data.clear();
			const auto it = m_entries.constFind( name );
			if ( it == m_entries.constEnd() ) return false;
			const Entry& e = it.value();
			if ( !m_file.seek( static_cast<qint64>( e.offset ) ) ) return false;
			const QByteArray header = m_file.read( 30 );
			if ( header.size() != 30 || get32( header.constData() ) != 0x04034b50 ) return false;
			const qint64 skip = get16( header.constData() + 26 ) + get16( header.constData() + 28 );
			if ( e.compressed > ( 1ull << 31 ) || !m_file.seek( static_cast<qint64>( e.offset ) + 30 + skip ) ) return false;
			const QByteArray raw = m_file.read( static_cast<qint64>( e.compressed ) );
			if ( raw.size() != static_cast<int>( e.compressed ) ) return false;
			if ( e.method == 0 )
			{
				data = raw;
				return true;
			}
			if ( e.method != 8 ) return false;
			Inflater inflater( reinterpret_cast<const uint8_t*>( raw.constData() ), static_cast<size_t>( raw.size() ), data );
			return inflater.run();
		}

		//! The file 'name', gunzipped when it ends in .gz
		bool readPlain( const QString& name, QByteArray& data )
		{
			QByteArray stored;
			if ( !read( name, stored ) ) return false;
			if ( name.endsWith( QLatin1String( ".gz" ), Qt::CaseInsensitive ) ) return gunzip( stored, data );
			data = stored;
			return true;
		}

		const QStringList& names() const { return m_names; }

	private:
		struct Entry
		{
			uint64_t offset = 0, compressed = 0, size = 0;
			uint16_t method = 0;
		};
		QFile                  m_file;
		QHash<QString, Entry>  m_entries;
		QHash<QString, QString> m_lower;
		QStringList            m_names;
	};

	// ------------------------------------------------------------------------------------------------------------
	// WGS 84
	// ------------------------------------------------------------------------------------------------------------

	constexpr double kA  = 6378137.0;
	constexpr double kF  = 1.0 / 298.257223563;
	constexpr double kE2 = kF * ( 2.0 - kF );
	constexpr double kDeg = 3.14159265358979323846 / 180.0;

	struct Vec3
	{
		double x = 0.0, y = 0.0, z = 0.0;
	};

	Vec3 ecefOf( double lonDeg, double latDeg, double h )
	{
		const double lon = lonDeg * kDeg, lat = latDeg * kDeg;
		const double s = std::sin( lat ), c = std::cos( lat );
		const double n = kA / std::sqrt( 1.0 - kE2 * s * s );
		return { ( n + h ) * c * std::cos( lon ), ( n + h ) * c * std::sin( lon ), ( n * ( 1.0 - kE2 ) + h ) * s };
	}

	void geodeticOf( const Vec3& p, double& lonDeg, double& latDeg, double& h )
	{
		const double r = std::sqrt( p.x * p.x + p.y * p.y );
		const double lon = std::atan2( p.y, p.x );
		double lat = std::atan2( p.z, r * ( 1.0 - kE2 ) );
		double n = kA;
		h = 0.0;
		for ( int k = 0; k < 8; ++k )
		{
			const double s = std::sin( lat );
			n   = kA / std::sqrt( 1.0 - kE2 * s * s );
			h   = std::abs( std::cos( lat ) ) > 1e-9 ? r / std::cos( lat ) - n : std::abs( p.z ) - n * ( 1.0 - kE2 );
			lat = std::atan2( p.z, r * ( 1.0 - kE2 * n / ( n + h ) ) );
		}
		lonDeg = lon / kDeg;
		latDeg = lat / kDeg;
	}

	//! The rotation (x, y, z, w) whose columns are 'e', 'n', 'u' (orthonormal)
	std::array<double, 4> quaternionOf( const Vec3& e, const Vec3& n, const Vec3& u )
	{
		const double m00 = e.x, m01 = n.x, m02 = u.x;
		const double m10 = e.y, m11 = n.y, m12 = u.y;
		const double m20 = e.z, m21 = n.z, m22 = u.z;
		const double trace = m00 + m11 + m22;
		double x, y, z, w;
		if ( trace > 0 )
		{
			const double s = std::sqrt( trace + 1.0 ) * 2;
			w = 0.25 * s;
			x = ( m21 - m12 ) / s;
			y = ( m02 - m20 ) / s;
			z = ( m10 - m01 ) / s;
		}
		else if ( m00 > m11 && m00 > m22 )
		{
			const double s = std::sqrt( 1.0 + m00 - m11 - m22 ) * 2;
			w = ( m21 - m12 ) / s;
			x = 0.25 * s;
			y = ( m01 + m10 ) / s;
			z = ( m02 + m20 ) / s;
		}
		else if ( m11 > m22 )
		{
			const double s = std::sqrt( 1.0 + m11 - m00 - m22 ) * 2;
			w = ( m02 - m20 ) / s;
			x = ( m01 + m10 ) / s;
			y = 0.25 * s;
			z = ( m12 + m21 ) / s;
		}
		else
		{
			const double s = std::sqrt( 1.0 + m22 - m00 - m11 ) * 2;
			w = ( m10 - m01 ) / s;
			x = ( m02 + m20 ) / s;
			y = ( m12 + m21 ) / s;
			z = 0.25 * s;
		}
		if ( w < 0 ) { x = -x; y = -y; z = -z; w = -w; }
		return { x, y, z, w };
	}

	// ------------------------------------------------------------------------------------------------------------
	// JSON helpers
	// ------------------------------------------------------------------------------------------------------------

	QByteArray jsonOf( const QJsonObject& o ) { return QJsonDocument( o ).toJson( QJsonDocument::Compact ); }

	QJsonArray arrayOf( std::initializer_list<double> values )
	{
		QJsonArray a;
		for ( double v : values ) a.append( v );
		return a;
	}

	//! A value rounded to 'digits' decimals (the JSON stays readable)
	double rounded( double v, int digits )
	{
		const double s = std::pow( 10.0, digits );
		return std::round( v * s ) / s;
	}

	QString lasClassName( int c )
	{
		static const char* const names[] = { "Never classified", "Unassigned", "Ground", "Low vegetation", "Medium vegetation", "High vegetation",
		                                     "Building", "Low point (noise)", "Reserved", "Water", "Rail", "Road surface", "Reserved",
		                                     "Wire - guard (shield)", "Wire - conductor (phase)", "Transmission tower", "Wire-structure connector",
		                                     "Bridge deck", "High noise" };
		if ( c >= 0 && c < static_cast<int>( sizeof( names ) / sizeof( names[0] ) ) ) return QString::fromLatin1( names[c] );
		return QStringLiteral( "Class %1" ).arg( c );
	}

	//! Statistics of one attribute (statistics.pcsl): min, max, mean... and a histogram of 'bins' bins
	struct Stats
	{
		double   min = std::numeric_limits<double>::max(), max = -std::numeric_limits<double>::max();
		double   sum = 0.0, sum2 = 0.0;
		uint64_t count = 0;
		void add( double v )
		{
			min = std::min( min, v );
			max = std::max( max, v );
			sum += v;
			sum2 += v * v;
			++count;
		}
		QJsonObject json( const std::vector<uint64_t>& histogram, double hmin, double hmax ) const
		{
			QJsonObject s;
			const double avg = count ? sum / static_cast<double>( count ) : 0.0;
			const double var = count ? std::max( 0.0, sum2 / static_cast<double>( count ) - avg * avg ) : 0.0;
			s["min"]      = count ? min : 0.0;
			s["max"]      = count ? max : 0.0;
			s["avg"]      = avg;
			s["stddev"]   = std::sqrt( var );
			s["count"]    = static_cast<double>( count );
			s["sum"]      = sum;
			s["variance"] = var;
			QJsonObject h;
			h["minimum"] = hmin;
			h["maximum"] = hmax;
			QJsonArray counts;
			for ( uint64_t c : histogram ) counts.append( static_cast<double>( c ) );
			h["counts"]    = counts;
			s["histogram"] = h;
			return s;
		}
	};

	std::vector<uint64_t> histogramOf( const std::function<double( size_t )>& value, size_t n, double lo, double hi, int bins )
	{
		std::vector<uint64_t> h( static_cast<size_t>( bins ), 0 );
		const double width = ( hi - lo ) / bins;
		for ( size_t i = 0; i < n; ++i )
		{
			int b = width > 0 ? static_cast<int>( ( value( i ) - lo ) / width ) : 0;
			h[static_cast<size_t>( std::clamp( b, 0, bins - 1 ) )]++;
		}
		return h;
	}

	// ------------------------------------------------------------------------------------------------------------
	// The node tree
	// ------------------------------------------------------------------------------------------------------------

	struct Node
	{
		float    lo[3] = { 0, 0, 0 };
		float    side  = 0;
		int      depth = 0;
		uint32_t begin = 0, end = 0;       // its points in 'order' (all of them for a leaf)
		int      firstChild = 0, childCount = 0;
		std::vector<uint32_t> own;          // an inner node's thinned points
		std::vector<uint32_t> candidates;   // what it hands its parent to thin
		float    bmin[3] = { 0, 0, 0 }, bmax[3] = { 0, 0, 0 }; // what is under it, in the frame
		double   area = 0.0;                // its "effective area" (density-threshold), frame units squared
		bool     leaf() const { return childCount == 0; }
	};

	//! One point per cell of a 'cells'^3 grid over the node's cube, from 'from'
	void thin( const Node& node, const std::vector<uint32_t>& from, const float* frame, int cells, std::vector<uint32_t>& out,
	           std::vector<uint8_t>& seen )
	{
		out.clear();
		const size_t total = static_cast<size_t>( cells ) * cells * cells;
		seen.assign( total, 0 );
		const float k = node.side > 0 ? cells / node.side : 0.0f;
		for ( uint32_t i : from )
		{
			const float* p = frame + 3 * static_cast<size_t>( i );
			const int x = std::clamp( static_cast<int>( ( p[0] - node.lo[0] ) * k ), 0, cells - 1 );
			const int y = std::clamp( static_cast<int>( ( p[1] - node.lo[1] ) * k ), 0, cells - 1 );
			const int z = std::clamp( static_cast<int>( ( p[2] - node.lo[2] ) * k ), 0, cells - 1 );
			uint8_t& s = seen[( static_cast<size_t>( z ) * cells + y ) * cells + x];
			if ( !s )
			{
				s = 1;
				out.push_back( i );
			}
		}
	}

	//! LEPCC of 'points' (indexes into the layer's xyz): the blob, and the order LEPCC put the points in
	bool lepccXyz( const std::vector<double>& xyz, const uint32_t* points, size_t n, double errXY, double errZ, QByteArray& blob,
	               std::vector<uint32_t>& order )
	{
		std::vector<double> local( 3 * n );
		for ( size_t k = 0; k < n; ++k ) std::memcpy( &local[3 * k], &xyz[3 * static_cast<size_t>( points[k] )], 3 * sizeof( double ) );
		lepcc_ContextHdl ctx = lepcc_createContext();
		unsigned int bytes = 0;
		order.assign( n, 0 );
		bool ok = lepcc_computeCompressedSizeXYZ( ctx, static_cast<unsigned>( n ), local.data(), errXY, errXY, errZ, &bytes, order.data() ) == 0;
		if ( ok )
		{
			blob.resize( static_cast<int>( bytes ) );
			unsigned char* p = reinterpret_cast<unsigned char*>( blob.data() );
			ok = lepcc_encodeXYZ( ctx, &p, static_cast<int>( bytes ) ) == 0;
		}
		lepcc_deleteContext( &ctx );
		return ok;
	}

	bool lepccRgb( const std::vector<uint8_t>& rgb, QByteArray& blob )
	{
		lepcc_ContextHdl ctx = lepcc_createContext();
		unsigned int bytes = 0;
		bool ok = lepcc_computeCompressedSizeRGB( ctx, static_cast<unsigned>( rgb.size() / 3 ), rgb.data(), &bytes ) == 0;
		if ( ok )
		{
			blob.resize( static_cast<int>( bytes ) );
			unsigned char* p = reinterpret_cast<unsigned char*>( blob.data() );
			ok = lepcc_encodeRGB( ctx, &p, static_cast<int>( bytes ) ) == 0;
		}
		lepcc_deleteContext( &ctx );
		return ok;
	}

	bool lepccIntensity( const std::vector<uint16_t>& values, QByteArray& blob )
	{
		lepcc_ContextHdl ctx = lepcc_createContext();
		unsigned int bytes = 0;
		bool ok = lepcc_computeCompressedSizeIntensity( ctx, static_cast<unsigned>( values.size() ), values.data(), &bytes ) == 0;
		if ( ok )
		{
			blob.resize( static_cast<int>( bytes ) );
			unsigned char* p = reinterpret_cast<unsigned char*>( blob.data() );
			ok = lepcc_encodeIntensity( ctx, &p, static_cast<int>( bytes ), values.data(), static_cast<unsigned>( values.size() ) ) == 0;
		}
		lepcc_deleteContext( &ctx );
		return ok;
	}

	//! The threads a job is shared out to: one a core, at most 16
	unsigned coresToUse()
	{
		return std::max( 1u, std::min( 16u, std::thread::hardware_concurrency() ) );
	}

	//! f( begin, end ) over [0, n) cut into one part a core, each on a thread of its own (the last on this one), and waits
	//! for them all. Each part writes only its own points' results, so they are what one loop gives. An exception in a part
	//! (out of memory) is thrown again here once every part has ended
	template <typename F> void inParts( size_t n, F f )
	{
		const unsigned parts = n < 20000 ? 1u : coresToUse();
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

	//! One tile's files compressed (by a helper thread), waiting to be written in turn
	struct PackedTile
	{
		QByteArray         xyz, intensity, rgb, classes;
		int                failed = 0; // what could not be compressed: 1 the points, 2 their intensity, 3 their colours
		std::exception_ptr thrown;
		bool               ready = false;
	};

	//! The tile of 'points' (indexes into the layer's lists) compressed: the points (LEPCC), then their intensity, colours
	//! and classes in the order LEPCC put the points in. The lists after 'out' are scratch (one set a thread)
	void packTile( const Slpk::PointCloud& cloud, const uint32_t* points, size_t count, double errXY, double errZ, bool hasIntensity, bool hasRgb,
	               bool hasClasses, PackedTile& out, std::vector<uint32_t>& lepccOrder, std::vector<uint16_t>& intensity, std::vector<uint8_t>& rgb )
	{
		if ( !lepccXyz( cloud.xyz, points, count, errXY, errZ, out.xyz, lepccOrder ) )
		{
			out.failed = 1;
			return;
		}
		if ( hasIntensity )
		{
			intensity.resize( count );
			for ( size_t j = 0; j < count; ++j ) intensity[j] = cloud.intensity[points[lepccOrder[j]]];
			if ( !lepccIntensity( intensity, out.intensity ) )
			{
				out.failed = 2;
				return;
			}
		}
		if ( hasRgb )
		{
			rgb.resize( 3 * count );
			for ( size_t j = 0; j < count; ++j ) std::memcpy( &rgb[3 * j], &cloud.rgb[3 * static_cast<size_t>( points[lepccOrder[j]] )], 3 );
			if ( !lepccRgb( rgb, out.rgb ) )
			{
				out.failed = 3;
				return;
			}
		}
		if ( hasClasses )
		{
			QByteArray classes( static_cast<int>( count ), Qt::Uninitialized );
			char*      c = classes.data();
			for ( size_t j = 0; j < count; ++j ) c[j] = static_cast<char>( cloud.classes[points[lepccOrder[j]]] );
			out.classes = gzip( classes );
		}
	}

	const int kNodesPerPage = 64;
	const uint32_t kMaxLeafPoints = 20000; // (Esri's own nodes hold some 5,000-8,000 points)
	const int kThinCells = 64;             // an inner node: one point per 1/64 of its size
	const int kAreaCells = 16;             // its effective area: the cells of 1/16 its size its points are in
	const int kMaxDepth  = 20;
}

// ----------------------------------------------------------------------------------------------------------------
// Writing
// ----------------------------------------------------------------------------------------------------------------

bool Slpk::WritePointCloud( const QString& path, const PointCloud& cloud, double maxErrorMetres, const Progress& progress, QStringList& notes,
                            QString& error )
{
	const size_t n = cloud.xyz.size() / 3;
	if ( n == 0 )
	{
		error = QStringLiteral( "There are no points to save." );
		return false;
	}
	if ( n > 0xFFFFFFF0u )
	{
		error = QStringLiteral( "Too many points for one scene layer package (%1): split the scan first." ).arg( n );
		return false;
	}
	const bool hasRgb       = cloud.rgb.size() == 3 * n;
	const bool hasIntensity = cloud.intensity.size() == n;
	const bool hasClasses   = cloud.classes.size() == n;
	const bool global       = IsGlobal( cloud.wkid );
	if ( maxErrorMetres <= 0 ) maxErrorMetres = 0.01;
	auto say = [&]( int percent, const QString& step ) { return !progress || progress( percent, step ); };

	// ---- the extent, and a frame in metres (global: east, north, up at the middle) or the layer's own units ----
	double lo[3] = { std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max() };
	double hi[3] = { -std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(), -std::numeric_limits<double>::max() };
	for ( size_t i = 0; i < n; ++i )
		for ( int a = 0; a < 3; ++a )
		{
			const double v = cloud.xyz[3 * i + a];
			if ( !std::isfinite( v ) )
			{
				error = QStringLiteral( "Point %1 has no valid position: the scan cannot be saved as a scene layer package." ).arg( i + 1 );
				return false;
			}
			lo[a] = std::min( lo[a], v );
			hi[a] = std::max( hi[a], v );
		}
	if ( global && ( lo[0] < -180.0 || hi[0] > 180.0 || lo[1] < -90.0 || hi[1] > 90.0 ) )
	{
		error = QStringLiteral( "The points are not in longitude / latitude: they could not be placed on the globe." );
		return false;
	}
	const double mid[3] = { 0.5 * ( lo[0] + hi[0] ), 0.5 * ( lo[1] + hi[1] ), 0.5 * ( lo[2] + hi[2] ) };
	Vec3 origin, east, north, up;
	if ( global )
	{
		origin = ecefOf( mid[0], mid[1], mid[2] );
		const double lon = mid[0] * kDeg, lat = mid[1] * kDeg;
		east  = { -std::sin( lon ), std::cos( lon ), 0.0 };
		north = { -std::sin( lat ) * std::cos( lon ), -std::sin( lat ) * std::sin( lon ), std::cos( lat ) };
		up    = { std::cos( lat ) * std::cos( lon ), std::cos( lat ) * std::sin( lon ), std::sin( lat ) };
	}
	std::vector<float> frame( 3 * n );
	// (each point on its own, on every core - 14 Nov 2026, "can you improve performance on leica")
	inParts( n, [&]( size_t begin, size_t end )
	{
		for ( size_t i = begin; i < end; ++i )
		{
			const double* p = &cloud.xyz[3 * i];
			if ( global )
			{
				const Vec3 e = ecefOf( p[0], p[1], p[2] );
				const double d[3] = { e.x - origin.x, e.y - origin.y, e.z - origin.z };
				frame[3 * i]     = static_cast<float>( d[0] * east.x + d[1] * east.y + d[2] * east.z );
				frame[3 * i + 1] = static_cast<float>( d[0] * north.x + d[1] * north.y + d[2] * north.z );
				frame[3 * i + 2] = static_cast<float>( d[0] * up.x + d[1] * up.y + d[2] * up.z );
			}
			else
				for ( int a = 0; a < 3; ++a ) frame[3 * i + a] = static_cast<float>( p[a] - mid[a] );
		}
	} );
	if ( !say( 3, QStringLiteral( "Sorting the points into tiles" ) ) ) { error = QStringLiteral( "Save cancelled." ); return false; }

	// ---- the octree, numbered breadth first (each node's children side by side, as node pages need) ----
	std::vector<uint32_t> order( n );
	std::iota( order.begin(), order.end(), 0u );
	std::vector<Node> nodes;
	{
		Node root;
		float flo[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
		float fhi[3] = { -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max() };
		for ( size_t i = 0; i < n; ++i )
			for ( int a = 0; a < 3; ++a )
			{
				flo[a] = std::min( flo[a], frame[3 * i + a] );
				fhi[a] = std::max( fhi[a], frame[3 * i + a] );
			}
		root.side = std::max( { fhi[0] - flo[0], fhi[1] - flo[1], fhi[2] - flo[2] } ) * 1.0001f + 1e-3f;
		for ( int a = 0; a < 3; ++a ) root.lo[a] = flo[a];
		root.begin = 0;
		root.end   = static_cast<uint32_t>( n );
		nodes.push_back( root );
	}
	std::vector<uint32_t> scratch;
	for ( size_t k = 0; k < nodes.size(); ++k )
	{
		const uint32_t count = nodes[k].end - nodes[k].begin;
		if ( count <= kMaxLeafPoints || nodes[k].depth >= kMaxDepth ) continue;
		const Node parent = nodes[k];
		const float half = parent.side * 0.5f;
		auto octant = [&]( uint32_t i )
		{
			const float* p = &frame[3 * static_cast<size_t>( i )];
			return ( p[0] >= parent.lo[0] + half ? 1 : 0 ) | ( p[1] >= parent.lo[1] + half ? 2 : 0 ) | ( p[2] >= parent.lo[2] + half ? 4 : 0 );
		};
		uint32_t counts[8] = {};
		for ( uint32_t j = parent.begin; j < parent.end; ++j ) counts[octant( order[j] )]++;
		uint32_t starts[8];
		uint32_t at = 0;
		for ( int o = 0; o < 8; ++o ) { starts[o] = at; at += counts[o]; }
		scratch.resize( count );
		uint32_t fill[8];
		std::copy( starts, starts + 8, fill );
		for ( uint32_t j = parent.begin; j < parent.end; ++j ) scratch[fill[octant( order[j] )]++] = order[j];
		std::copy( scratch.begin(), scratch.begin() + count, order.begin() + parent.begin );
		nodes[k].firstChild = static_cast<int>( nodes.size() );
		for ( int o = 0; o < 8; ++o )
		{
			if ( !counts[o] ) continue;
			Node child;
			child.side  = half;
			child.depth = parent.depth + 1;
			child.lo[0] = parent.lo[0] + ( ( o & 1 ) ? half : 0.0f );
			child.lo[1] = parent.lo[1] + ( ( o & 2 ) ? half : 0.0f );
			child.lo[2] = parent.lo[2] + ( ( o & 4 ) ? half : 0.0f );
			child.begin = parent.begin + starts[o];
			child.end   = child.begin + counts[o];
			nodes.push_back( child );
			nodes[k].childCount++;
		}
	}
	std::vector<uint32_t>().swap( scratch );

	// ---- bottom up: what is under each node (its box, its effective area) and the thinned points of the inner ones ----
	std::vector<uint8_t> seen;
	std::vector<uint32_t> gathered;
	for ( size_t k = nodes.size(); k-- > 0; )
	{
		Node& node = nodes[k];
		if ( node.leaf() )
		{
			const std::vector<uint32_t> mine( order.begin() + node.begin, order.begin() + node.end );
			for ( int a = 0; a < 3; ++a ) { node.bmin[a] = std::numeric_limits<float>::max(); node.bmax[a] = -std::numeric_limits<float>::max(); }
			for ( uint32_t i : mine )
				for ( int a = 0; a < 3; ++a )
				{
					node.bmin[a] = std::min( node.bmin[a], frame[3 * static_cast<size_t>( i ) + a] );
					node.bmax[a] = std::max( node.bmax[a], frame[3 * static_cast<size_t>( i ) + a] );
				}
			std::vector<uint32_t> cells;
			thin( node, mine, frame.data(), kAreaCells, cells, seen );
			const double cell = node.side / kAreaCells;
			node.area = std::max( 1.0, static_cast<double>( cells.size() ) ) * cell * cell;
			thin( node, mine, frame.data(), kThinCells, node.candidates, seen );
		}
		else
		{
			gathered.clear();
			node.area = 0.0;
			for ( int a = 0; a < 3; ++a ) { node.bmin[a] = std::numeric_limits<float>::max(); node.bmax[a] = -std::numeric_limits<float>::max(); }
			for ( int c = node.firstChild; c < node.firstChild + node.childCount; ++c )
			{
				Node& child = nodes[static_cast<size_t>( c )];
				gathered.insert( gathered.end(), child.candidates.begin(), child.candidates.end() );
				std::vector<uint32_t>().swap( child.candidates );
				node.area += child.area;
				for ( int a = 0; a < 3; ++a )
				{
					node.bmin[a] = std::min( node.bmin[a], child.bmin[a] );
					node.bmax[a] = std::max( node.bmax[a], child.bmax[a] );
				}
			}
			thin( node, gathered, frame.data(), kThinCells, node.own, seen );
			node.candidates = node.own;
		}
	}
	nodes.front().candidates.clear();
	std::vector<uint8_t>().swap( seen );
	std::vector<uint32_t>().swap( gathered );
	std::vector<float>().swap( frame ); // (the tiles below need only the boxes: 12 bytes a point given back)

	// ---- the package ----
	ZipStore zip;
	if ( !zip.open( path, error ) ) return false;
	auto fail = [&]( const QString& why )
	{
		error = why;
		zip.abort();
		return false;
	};
	const double errXY = global ? maxErrorMetres / 111319.49079327357 : maxErrorMetres * cloud.unitsPerMetre;
	const double errZ  = global ? maxErrorMetres : maxErrorMetres * cloud.unitsPerMetre;
	const float  pad   = static_cast<float>( global ? 0.01 : 0.01 * cloud.unitsPerMetre );
	const std::array<double, 4> rotation = global ? quaternionOf( east, north, up ) : std::array<double, 4>{ 0.0, 0.0, 0.0, 1.0 };
	QJsonArray page;
	int pageNumber = 0;
	size_t written = 0, leaves = 0;

	// The tiles are compressed on every core and written by this thread one after the other, as before: helper threads
	// take the tiles in turn (LEPCC keeps all it works with in its own context, so a tile is the same whichever thread
	// compresses it) up to 'ahead' tiles in front of the one being written, and this thread writes each when its turn
	// comes - the same files in the same order with the same bytes, and only a few dozen tiles held at a time (14 Nov
	// 2026, "can you improve performance on leica": 2,978 tiles of a 14.5 M point scan took 7 s on one core)
	const size_t total = nodes.size();
	auto pointsOf = [&]( size_t k ) { return nodes[k].leaf() ? order.data() + nodes[k].begin : nodes[k].own.data(); };
	auto countOf  = [&]( size_t k ) { return nodes[k].leaf() ? static_cast<size_t>( nodes[k].end - nodes[k].begin ) : nodes[k].own.size(); };
	const size_t            helpers = std::min<size_t>( coresToUse() - 1, total );
	const size_t            ahead   = std::max<size_t>( 1, 4 * helpers );
	std::vector<PackedTile> waiting( ahead ); // (tile k in waiting[k % ahead])
	std::mutex              mutex;
	std::condition_variable tileDone, roomMade;
	size_t                  nextToPack = 0, nextToWrite = 0;
	bool                    stopping = false;
	std::vector<std::thread> pool;
	struct Joiner // (every way out of here: the helpers told to stop, and waited for)
	{
		std::function<void()> run;
		~Joiner() { run(); }
	} joiner{ [&]()
	{
		{
			std::lock_guard<std::mutex> lock( mutex );
			stopping = true;
		}
		roomMade.notify_all();
		for ( std::thread& th : pool )
			if ( th.joinable() ) th.join();
	} };
	for ( size_t t = 0; t < helpers; ++t )
	{
		try
		{
			pool.emplace_back( [&]()
			{
				std::vector<uint32_t> lepccOrder;
				std::vector<uint16_t> intensity;
				std::vector<uint8_t>  rgb;
				for ( ;; )
				{
					size_t k = 0;
					{
						std::unique_lock<std::mutex> lock( mutex );
						roomMade.wait( lock, [&] { return stopping || nextToPack >= total || nextToPack < nextToWrite + ahead; } );
						if ( stopping || nextToPack >= total ) return;
						k = nextToPack++;
					}
					PackedTile tile;
					try
					{
						packTile( cloud, pointsOf( k ), countOf( k ), errXY, errZ, hasIntensity, hasRgb, hasClasses, tile, lepccOrder, intensity, rgb );
					}
					catch ( ... ) // (out of memory: thrown again by the writer, in turn)
					{
						tile.thrown = std::current_exception();
					}
					{
						std::lock_guard<std::mutex> lock( mutex );
						tile.ready         = true;
						waiting[k % ahead] = std::move( tile );
					}
					tileDone.notify_all();
				}
			} );
		}
		catch ( ... ) // (no thread to be had: fewer helpers - none, and this thread compresses each tile itself)
		{
			break;
		}
	}
	std::vector<uint32_t> lepccOrder; // (this thread's, when it has no helpers)
	std::vector<uint16_t> intensity;
	std::vector<uint8_t>  rgb;
	for ( size_t k = 0; k < total; ++k )
	{
		Node& node = nodes[k];
		const size_t count = countOf( k );
		if ( node.leaf() ) ++leaves;
		const QString dir = QStringLiteral( "nodes/%1/" ).arg( k );
		PackedTile tile;
		if ( pool.empty() )
			packTile( cloud, pointsOf( k ), count, errXY, errZ, hasIntensity, hasRgb, hasClasses, tile, lepccOrder, intensity, rgb );
		else
		{
			{
				std::unique_lock<std::mutex> lock( mutex );
				tileDone.wait( lock, [&] { return waiting[k % ahead].ready; } );
				tile               = std::move( waiting[k % ahead] );
				waiting[k % ahead] = PackedTile();
				nextToWrite        = k + 1;
			}
			roomMade.notify_all();
			if ( tile.thrown ) std::rethrow_exception( tile.thrown );
		}
		if ( tile.failed == 1 ) return fail( QStringLiteral( "The points of tile %1 could not be compressed (LEPCC)." ).arg( k ) );
		zip.add( dir + QStringLiteral( "geometries/0.bin.pccxyz" ), tile.xyz );
		// (the attributes in the order LEPCC put the points in)
		if ( hasIntensity )
		{
			if ( tile.failed == 2 ) return fail( QStringLiteral( "The intensity of tile %1 could not be compressed." ).arg( k ) );
			zip.add( dir + QStringLiteral( "attributes/2.bin.pccint" ), tile.intensity );
		}
		if ( hasRgb )
		{
			if ( tile.failed == 3 ) return fail( QStringLiteral( "The colours of tile %1 could not be compressed." ).arg( k ) );
			zip.add( dir + QStringLiteral( "attributes/4.bin.pccrgb" ), tile.rgb );
		}
		if ( hasClasses ) zip.add( dir + QStringLiteral( "attributes/8.bin.gz" ), tile.classes );
		if ( zip.failed() ) return fail( QStringLiteral( "Writing %1 failed (is the disk full?)." ).arg( QDir::toNativeSeparators( path ) ) );
		written += count;

		// its entry in the node page: the box round everything under it
		float c[3], h[3];
		for ( int a = 0; a < 3; ++a )
		{
			c[a] = 0.5f * ( node.bmin[a] + node.bmax[a] );
			h[a] = 0.5f * ( node.bmax[a] - node.bmin[a] ) + pad;
		}
		QJsonArray center;
		if ( global )
		{
			const Vec3 e{ origin.x + east.x * c[0] + north.x * c[1] + up.x * c[2], origin.y + east.y * c[0] + north.y * c[1] + up.y * c[2],
			              origin.z + east.z * c[0] + north.z * c[1] + up.z * c[2] };
			double lon, lat, height;
			geodeticOf( e, lon, lat, height );
			center = arrayOf( { rounded( lon, 9 ), rounded( lat, 9 ), rounded( height, 4 ) } );
		}
		else
			center = arrayOf( { mid[0] + c[0], mid[1] + c[1], mid[2] + c[2] } );
		QJsonObject obb;
		obb["center"]     = center;
		obb["halfSize"]   = arrayOf( { rounded( h[0], 4 ), rounded( h[1], 4 ), rounded( h[2], 4 ) } );
		obb["quaternion"] = arrayOf( { rotation[0], rotation[1], rotation[2], rotation[3] } );
		QJsonObject entry;
		entry["resourceId"]   = static_cast<int>( k );
		entry["obb"]          = obb;
		entry["firstChild"]   = node.leaf() ? 0 : node.firstChild;
		entry["childCount"]   = node.childCount;
		entry["vertexCount"]  = static_cast<double>( count );
		entry["lodThreshold"] = rounded( node.area, 4 );
		page.append( entry );
		if ( page.size() == kNodesPerPage || k + 1 == nodes.size() )
		{
			QJsonObject doc;
			doc["nodes"] = page;
			zip.add( QStringLiteral( "nodepages/%1.json.gz" ).arg( pageNumber++ ), gzip( jsonOf( doc ) ) );
			page = QJsonArray();
		}
		std::vector<uint32_t>().swap( node.own );
		if ( ( k % 16 ) == 0 && !say( 5 + static_cast<int>( 85 * ( k + 1 ) / nodes.size() ), QStringLiteral( "Writing tile %1 of %2" ).arg( k + 1 ).arg( nodes.size() ) ) )
			return fail( QStringLiteral( "Save cancelled." ) );
	}

	// ---- statistics (the whole layer) ----
	say( 92, QStringLiteral( "Writing the statistics" ) );
	{
		Stats z;
		for ( size_t i = 0; i < n; ++i ) z.add( cloud.xyz[3 * i + 2] );
		const auto hist = histogramOf( [&]( size_t i ) { return cloud.xyz[3 * i + 2]; }, n, z.min, z.max, 256 );
		QJsonObject s;
		s["attribute"] = QStringLiteral( "ELEVATION" );
		s["stats"]     = z.json( hist, z.min, z.max );
		zip.add( QStringLiteral( "statistics/1.json.gz" ), gzip( jsonOf( s ) ) );
	}
	if ( hasIntensity )
	{
		Stats v;
		for ( uint16_t x : cloud.intensity ) v.add( x );
		const auto hist = histogramOf( [&]( size_t i ) { return static_cast<double>( cloud.intensity[i] ); }, n, v.min, v.max + 1, 256 );
		QJsonObject s;
		s["attribute"] = QStringLiteral( "INTENSITY" );
		s["stats"]     = v.json( hist, v.min, v.max + 1 );
		zip.add( QStringLiteral( "statistics/2.json.gz" ), gzip( jsonOf( s ) ) );
	}
	if ( hasRgb )
	{
		Stats v;
		for ( uint8_t x : cloud.rgb ) v.add( x );
		QJsonObject s;
		s["attribute"] = QStringLiteral( "RGB" );
		s["stats"]     = v.json( {}, 0.0, 0.0 );
		zip.add( QStringLiteral( "statistics/4.json.gz" ), gzip( jsonOf( s ) ) );
	}
	QStringList classesFound;
	if ( hasClasses )
	{
		Stats v;
		uint64_t perClass[256] = {};
		for ( uint8_t x : cloud.classes ) { v.add( x ); perClass[x]++; }
		const int cmin = static_cast<int>( v.min ), cmax = static_cast<int>( v.max );
		std::vector<uint64_t> hist;
		for ( int c = cmin; c <= cmax; ++c ) hist.push_back( perClass[c] );
		QJsonObject stats = v.json( hist, cmin, cmax );
		std::vector<int> byCount;
		for ( int c = 0; c < 256; ++c )
			if ( perClass[c] ) byCount.push_back( c );
		std::sort( byCount.begin(), byCount.end(), [&]( int a, int b ) { return perClass[a] > perClass[b]; } );
		QJsonArray frequent, labels;
		for ( int c : byCount )
		{
			QJsonObject f;
			f["value"] = static_cast<double>( c );
			f["count"] = static_cast<double>( perClass[c] );
			frequent.append( f );
			QJsonObject l;
			l["value"] = static_cast<double>( c );
			l["label"] = lasClassName( c );
			labels.append( l );
			classesFound << lasClassName( c ).toLower();
		}
		stats["mostFrequentValues"] = frequent;
		QJsonObject s;
		s["attribute"] = QStringLiteral( "CLASS_CODE" );
		s["stats"]     = stats;
		QJsonObject labelList;
		labelList["labels"] = labels;
		s["labels"]         = labelList;
		zip.add( QStringLiteral( "statistics/8.json.gz" ), gzip( jsonOf( s ) ) );
	}

	// ---- the layer ----
	QJsonObject layer;
	layer["id"]            = 0;
	layer["layerType"]     = QStringLiteral( "PointCloud" );
	layer["name"]          = cloud.name;
	layer["alias"]         = cloud.name;
	layer["desc"]          = cloud.description;
	layer["copyrightText"] = QString();
	layer["capabilities"]  = QJsonArray{ QStringLiteral( "View" ) };
	QJsonObject sr;
	if ( cloud.wkid > 0 )
	{
		sr["wkid"]       = cloud.wkid;
		sr["latestWkid"] = cloud.wkid;
	}
	else sr["wkt"] = cloud.wkt;
	if ( cloud.vcsWkid > 0 ) // (the heights' system, as ArcGIS's own packages say it: 5773, EGM96 above sea level)
	{
		sr["vcsWkid"]       = cloud.vcsWkid;
		sr["latestVcsWkid"] = cloud.vcsWkid;
	}
	layer["spatialReference"] = sr;
	QJsonObject heightModel;
	heightModel["heightModel"] = QStringLiteral( "gravity_related_height" );
	if ( !cloud.vertCRS.isEmpty() ) heightModel["vertCRS"] = cloud.vertCRS;
	heightModel["heightUnit"]  = cloud.heightUnit;
	layer["heightModelInfo"]   = heightModel;
	QJsonObject index;
	index["nodeVersion"]            = 1;
	index["boundingVolumeType"]     = QStringLiteral( "obb" );
	index["nodesPerPage"]           = kNodesPerPage;
	index["lodSelectionMetricType"] = QStringLiteral( "density-threshold" );
	QJsonObject position;
	position["valueType"]        = QStringLiteral( "Float64" );
	position["valuesPerElement"] = 3;
	QJsonObject vertexAttributes;
	vertexAttributes["position"] = position;
	QJsonObject geometrySchema;
	geometrySchema["geometryType"]     = QStringLiteral( "points" );
	geometrySchema["header"]           = QJsonArray();
	geometrySchema["topology"]         = QStringLiteral( "PerAttributeArray" );
	geometrySchema["encoding"]         = QStringLiteral( "lepcc-xyz" );
	geometrySchema["vertexAttributes"] = vertexAttributes;
	geometrySchema["ordering"]         = QJsonArray{ QStringLiteral( "position" ) };
	QJsonObject store;
	store["id"]                    = QString();
	store["profile"]               = QStringLiteral( "PointCloud" );
	store["version"]               = QStringLiteral( "2.0" );
	store["extent"]                = arrayOf( { lo[0], lo[1], hi[0], hi[1] } );
	store["index"]                 = index;
	store["defaultGeometrySchema"] = geometrySchema;
	layer["store"]                 = store;
	auto attribute = [&]( const char* key, const char* name, const char* type, int perElement, const char* encoding )
	{
		QJsonObject a;
		a["key"]  = QString::fromLatin1( key );
		a["name"] = QString::fromLatin1( name );
		if ( type )
		{
			a["ordering"] = QJsonArray{ QStringLiteral( "attributeValues" ) };
			QJsonObject values;
			values["valueType"]        = QString::fromLatin1( type );
			values["valuesPerElement"] = perElement;
			a["attributeValues"]       = values;
		}
		if ( encoding ) a["encoding"] = QString::fromLatin1( encoding );
		return a;
	};
	QJsonArray attributes;
	attributes.append( attribute( "1", "ELEVATION", nullptr, 0, "embedded-elevation" ) );
	if ( hasIntensity ) attributes.append( attribute( "2", "INTENSITY", "UInt16", 1, "lepcc-intensity" ) );
	if ( hasRgb ) attributes.append( attribute( "4", "RGB", "UInt8", 3, "lepcc-rgb" ) );
	if ( hasClasses ) attributes.append( attribute( "8", "CLASS_CODE", "UInt8", 1, nullptr ) );
	layer["attributeStorageInfo"] = attributes;
	// drawn in the scan's own colours when it has them, else coloured by height (as ArcGIS does)
	QJsonObject splat;
	splat["type"]        = QStringLiteral( "pointCloudSplatAlgorithm" );
	splat["scaleFactor"] = 1.0;
	QJsonObject renderer;
	renderer["pointSizeAlgorithm"] = splat;
	renderer["pointsPerInch"]      = 25.0;
	if ( hasRgb )
	{
		renderer["type"]  = QStringLiteral( "pointCloudRGBRenderer" );
		renderer["field"] = QStringLiteral( "RGB" );
	}
	else
	{
		renderer["type"]               = QStringLiteral( "pointCloudStretchRenderer" );
		renderer["field"]              = QStringLiteral( "ELEVATION" );
		renderer["fieldTransformType"] = QStringLiteral( "none" );
		const int colours[4][4] = { { 88, 19, 252, 255 }, { 8, 252, 253, 255 }, { 242, 254, 42, 255 }, { 255, 43, 24, 255 } };
		QJsonArray stops;
		for ( int s = 0; s < 4; ++s )
		{
			QJsonObject stop;
			stop["value"] = lo[2] + ( hi[2] - lo[2] ) * s / 3.0;
			stop["color"] = QJsonArray{ colours[s][0], colours[s][1], colours[s][2], colours[s][3] };
			stops.append( stop );
		}
		renderer["stops"] = stops;
	}
	QJsonObject drawing;
	drawing["renderer"]   = renderer;
	layer["drawingInfo"]  = drawing;
	QJsonObject elevation;
	elevation["mode"]     = QStringLiteral( "absoluteHeight" );
	elevation["offset"]   = 0.0;
	layer["elevationInfo"] = elevation;
	zip.add( QStringLiteral( "3dSceneLayer.json.gz" ), gzip( jsonOf( layer ) ) );
	zip.add( QStringLiteral( "metadata.json" ), QStringLiteral( "{\"nodeCount\":%1}\n" ).arg( nodes.size() ).toUtf8() );
	say( 98, QStringLiteral( "Closing the package" ) );
	if ( !zip.close( error ) )
	{
		QFile::remove( path );
		return false;
	}

	// ---- the report ----
	QStringList holds;
	holds << QStringLiteral( "%L1 points" ).arg( n );
	if ( hasRgb ) holds << QStringLiteral( "their colours" );
	if ( hasIntensity ) holds << QStringLiteral( "intensity" );
	if ( hasClasses ) holds << QStringLiteral( "LAS classes (%1)" ).arg( classesFound.join( ", " ) );
	notes << QStringLiteral( "%1 in %L2 tiles (%L3 in the most detailed ones), every point within %4 of where it was" )
	             .arg( holds.join( ", " ) )
	             .arg( nodes.size() )
	             .arg( leaves )
	             .arg( maxErrorMetres < 0.01 ? QStringLiteral( "%1 mm" ).arg( maxErrorMetres * 1000.0, 0, 'f', 0 )
	                                          : QStringLiteral( "%1 cm" ).arg( maxErrorMetres * 100.0, 0, 'f', 0 ) );
	( void )written;
	return true;
}

// ----------------------------------------------------------------------------------------------------------------
// Reading
// ----------------------------------------------------------------------------------------------------------------

bool Slpk::ReadPointCloud( const QString& path, PointCloud& cloud, const Progress& progress, ReadInfo& info, QString& error )
{
	cloud = PointCloud();
	info  = ReadInfo();
	ZipReader zip;
	if ( !zip.open( path, error ) ) return false;
	auto say = [&]( int percent, const QString& step ) { return !progress || progress( percent, step ); };

	// ---- the layer ----
	QString layerName = zip.findAny( QStringLiteral( "3dSceneLayer.json" ), { QStringLiteral( ".gz" ), QString() } );
	QByteArray bytes;
	if ( layerName.isEmpty() || !zip.readPlain( layerName, bytes ) )
	{
		error = QStringLiteral( "%1 is not a scene layer package: it has no 3dSceneLayer.json." ).arg( QFileInfo( path ).fileName() );
		return false;
	}
	const QJsonObject layer = QJsonDocument::fromJson( bytes ).object();
	info.layerType = layer.value( "layerType" ).toString();
	if ( info.layerType.compare( QLatin1String( "PointCloud" ), Qt::CaseInsensitive ) != 0 )
	{
		const QString kind = info.layerType == QLatin1String( "IntegratedMesh" ) ? QStringLiteral( "an integrated mesh (a 3D model)" )
		                     : info.layerType == QLatin1String( "3DObject" )     ? QStringLiteral( "3D objects (buildings, models)" )
		                     : info.layerType == QLatin1String( "Building" )     ? QStringLiteral( "a building (BIM)" )
		                     : info.layerType == QLatin1String( "Point" )        ? QStringLiteral( "point features (symbols)" )
		                                                                        : QStringLiteral( "a %1 layer" ).arg( info.layerType );
		error = QStringLiteral( "%1 holds %2, not a point cloud. Only point cloud packages open here." ).arg( QFileInfo( path ).fileName(), kind );
		return false;
	}
	cloud.name        = layer.value( "name" ).toString();
	cloud.description = layer.value( "desc" ).toString();
	const QJsonObject sr = layer.value( "spatialReference" ).toObject();
	cloud.wkid = sr.value( "latestWkid" ).toInt( sr.value( "wkid" ).toInt( 0 ) );
	if ( cloud.wkid == 4979 ) cloud.wkid = 4326;
	cloud.wkt = sr.value( "wkt" ).toString();
	const QJsonObject store = layer.value( "store" ).toObject();
	info.version = store.value( "version" ).toString();
	const int perPage = std::max( 1, store.value( "index" ).toObject().value( "nodesPerPage" ).toInt( 64 ) );
	( void )perPage;
	QString heightUnit = layer.value( "heightModelInfo" ).toObject().value( "heightUnit" ).toString();
	if ( !heightUnit.isEmpty() ) cloud.heightUnit = heightUnit;

	struct Attribute
	{
		QString key, name, encoding, type;
		int     perElement = 1;
	};
	std::vector<Attribute> attributes;
	for ( const QJsonValue& v : layer.value( "attributeStorageInfo" ).toArray() )
	{
		const QJsonObject a = v.toObject();
		Attribute at;
		at.key        = a.value( "key" ).toString();
		at.name       = a.value( "name" ).toString();
		at.encoding   = a.value( "encoding" ).toString();
		at.type       = a.value( "attributeValues" ).toObject().value( "valueType" ).toString();
		at.perElement = a.value( "attributeValues" ).toObject().value( "valuesPerElement" ).toInt( 1 );
		info.attributes << at.name;
		attributes.push_back( at );
	}
	const Attribute* rgbAttr = nullptr;
	const Attribute* intensityAttr = nullptr;
	const Attribute* classAttr = nullptr;
	for ( const Attribute& a : attributes )
	{
		if ( a.name.compare( QLatin1String( "RGB" ), Qt::CaseInsensitive ) == 0 ) rgbAttr = &a;
		else if ( a.name.compare( QLatin1String( "INTENSITY" ), Qt::CaseInsensitive ) == 0 ) intensityAttr = &a;
		else if ( a.name.compare( QLatin1String( "CLASS_CODE" ), Qt::CaseInsensitive ) == 0 ) classAttr = &a;
	}

	// ---- the node pages: the leaves ----
	std::vector<std::pair<int, uint64_t>> leaves; // resource, points
	for ( int p = 0;; ++p )
	{
		const QString name = zip.findAny( QStringLiteral( "nodepages/%1.json" ).arg( p ), { QStringLiteral( ".gz" ), QString() } );
		if ( name.isEmpty() || !zip.readPlain( name, bytes ) ) break;
		const QJsonArray page = QJsonDocument::fromJson( bytes ).object().value( "nodes" ).toArray();
		for ( const QJsonValue& v : page )
		{
			const QJsonObject node = v.toObject();
			++info.nodes;
			if ( node.value( "childCount" ).toInt( 0 ) == 0 )
				leaves.emplace_back( node.value( "resourceId" ).toInt( -1 ), static_cast<uint64_t>( node.value( "vertexCount" ).toDouble( 0 ) ) );
		}
	}
	if ( info.nodes == 0 )
	{
		error = QStringLiteral( "%1 has no node pages (an I3S version before 2.0?): it cannot be read here." ).arg( QFileInfo( path ).fileName() );
		return false;
	}
	uint64_t expected = 0;
	for ( const auto& l : leaves ) expected += l.second;
	if ( expected > 0 && expected < ( 1ull << 32 ) )
	{
		cloud.xyz.reserve( static_cast<size_t>( 3 * expected ) );
		if ( rgbAttr ) cloud.rgb.reserve( static_cast<size_t>( 3 * expected ) );
		if ( intensityAttr ) cloud.intensity.reserve( static_cast<size_t>( expected ) );
		if ( classAttr ) cloud.classes.reserve( static_cast<size_t>( expected ) );
	}

	// ---- each leaf ----
	lepcc_ContextHdl ctx = lepcc_createContext();
	std::vector<double> xyz;
	std::vector<uint8_t> rgb;
	std::vector<uint16_t> values16;
	QByteArray plain;
	size_t skipped = 0;
	for ( size_t k = 0; k < leaves.size(); ++k )
	{
		const int rid = leaves[k].first;
		if ( rid < 0 ) { ++skipped; continue; }
		const QString base = QStringLiteral( "nodes/%1/" ).arg( rid );
		const QString geometry = zip.findAny( base + QStringLiteral( "geometries/0" ), { QStringLiteral( ".bin.pccxyz" ), QStringLiteral( ".pccxyz" ),
		                                                                                QStringLiteral( ".bin" ), QStringLiteral( ".bin.gz" ) } );
		if ( geometry.isEmpty() || !zip.readPlain( geometry, plain ) ) { ++skipped; continue; }
		unsigned int count = 0;
		if ( lepcc_getPointCount( ctx, reinterpret_cast<const unsigned char*>( plain.constData() ), plain.size(), &count ) != 0 || count == 0 )
		{
			++skipped;
			continue;
		}
		xyz.resize( 3 * static_cast<size_t>( count ) );
		const unsigned char* p = reinterpret_cast<const unsigned char*>( plain.constData() );
		unsigned int got = count;
		if ( lepcc_decodeXYZ( ctx, &p, plain.size(), &got, xyz.data() ) != 0 || got != count )
		{
			++skipped;
			continue;
		}
		cloud.xyz.insert( cloud.xyz.end(), xyz.begin(), xyz.end() );
		++info.leaves;

		// an attribute of this leaf, 'count' values (zeros when it is missing or does not fit)
		auto attributeBytes = [&]( const Attribute& a, QByteArray& out )
		{
			const QString name = zip.findAny( base + QStringLiteral( "attributes/" ) + a.key,
			                                  { QStringLiteral( ".bin.pccrgb" ), QStringLiteral( ".bin.pccint" ), QStringLiteral( ".bin.gz" ), QStringLiteral( ".bin" ),
			                                    QStringLiteral( ".pccrgb" ), QStringLiteral( ".pccint" ) } );
			return !name.isEmpty() && zip.readPlain( name, out );
		};
		if ( rgbAttr )
		{
			rgb.assign( 3 * static_cast<size_t>( count ), 0 );
			if ( attributeBytes( *rgbAttr, plain ) )
			{
				if ( rgbAttr->encoding.compare( QLatin1String( "lepcc-rgb" ), Qt::CaseInsensitive ) == 0 )
				{
					unsigned int n = 0;
					const unsigned char* q = reinterpret_cast<const unsigned char*>( plain.constData() );
					if ( lepcc_getRGBCount( ctx, q, plain.size(), &n ) == 0 && n == count )
						lepcc_decodeRGB( ctx, &q, plain.size(), &n, rgb.data() );
				}
				else if ( plain.size() >= static_cast<int>( 3 * count ) )
					std::memcpy( rgb.data(), plain.constData(), 3 * static_cast<size_t>( count ) );
			}
			cloud.rgb.insert( cloud.rgb.end(), rgb.begin(), rgb.end() );
		}
		if ( intensityAttr )
		{
			values16.assign( count, 0 );
			if ( attributeBytes( *intensityAttr, plain ) )
			{
				if ( intensityAttr->encoding.compare( QLatin1String( "lepcc-intensity" ), Qt::CaseInsensitive ) == 0 )
				{
					unsigned int n = 0;
					const unsigned char* q = reinterpret_cast<const unsigned char*>( plain.constData() );
					if ( lepcc_getIntensityCount( ctx, q, plain.size(), &n ) == 0 && n == count )
						lepcc_decodeIntensity( ctx, &q, plain.size(), &n, values16.data() );
				}
				else if ( plain.size() >= static_cast<int>( 2 * count ) )
					for ( unsigned j = 0; j < count; ++j ) values16[j] = static_cast<uint16_t>( get16( plain.constData() + 2 * j ) );
			}
			cloud.intensity.insert( cloud.intensity.end(), values16.begin(), values16.end() );
		}
		if ( classAttr )
		{
			const size_t at = cloud.classes.size();
			cloud.classes.resize( at + count, 0 );
			if ( attributeBytes( *classAttr, plain ) && plain.size() >= static_cast<int>( count ) )
				std::memcpy( cloud.classes.data() + at, plain.constData(), count );
		}
		if ( ( k % 16 ) == 0 && !say( static_cast<int>( 95 * ( k + 1 ) / leaves.size() ), QStringLiteral( "Reading tile %1 of %2" ).arg( k + 1 ).arg( leaves.size() ) ) )
		{
			lepcc_deleteContext( &ctx );
			error = QStringLiteral( "Opening cancelled." );
			return false;
		}
	}
	lepcc_deleteContext( &ctx );
	if ( cloud.xyz.empty() )
	{
		error = QStringLiteral( "No points could be read from %1 (its tiles are not LEPCC point tiles)." ).arg( QFileInfo( path ).fileName() );
		return false;
	}
	if ( skipped ) info.attributes << QStringLiteral( "(%1 tiles could not be read)" ).arg( skipped );
	return true;
}

// ----------------------------------------------------------------------------------------------------------------
// 3D models: I3S 1.8 3D Object / Integrated Mesh layers, as Esri's packages lay them out (Montreal_Buildings_v18,
// Rancho_Mesh_v18, Buildings_NewYork_v18 on ArcGIS Online, read 10 Nov 2026):
//  - nodepages/N.json.gz: index, parentIndex, lodThreshold (maxScreenThresholdSQ), obb, children, mesh {material
//    {definition, resource, texelCountHint}, geometry {definition, resource, vertexCount, featureCount}, attribute
//    {resource}}; the root has no mesh;
//  - nodes/R/geometries/0.bin.gz: vertexCount, featureCount (UInt32), then position (Float32 x 3: the offset from the
//    node's box centre - degrees, degrees, metres in a global layer), normal (Float32 x 3, Esri writes zeros), uv0
//    (Float32 x 2, v from the picture's top: checked on Rancho's seams), colour (UInt8 x 4), feature ids (UInt64) and
//    face ranges (UInt32 x 2, first and last triangle) - 3 vertices a triangle, no index;
//  - nodes/R/textures/0.jpg; nodes/R/attributes/f_K/0.bin.gz (count, then the values; strings: count, byte total,
//    each one's bytes with its NUL, the UTF-8 strings); statistics/f_K/0.json.gz;
//  - for I3S 1.6 readers: nodes/R/3dNodeIndexDocument.json.gz (nodes/root for the root), shared/sharedResource.json.gz,
//    features/0.json.gz.
// Each node one picture; the models cut into nodes of at most 100,000 triangles under a root without a mesh (no coarser
// copies: every node is a leaf, shown whenever it is in view).
// ----------------------------------------------------------------------------------------------------------------

namespace
{
	const unsigned kMaxNodeTriangles = 100000;
	const double   kLeafThreshold    = 3141592.7; // pi / 4 * 2000^2, Esri's leaves
	const double   kEmptyThreshold   = 1.0;       // a node without a mesh: its children as soon as it covers a pixel

	//! The layer's frame: east, north, up at its middle in metres (global), else its own units round its middle
	struct Frame
	{
		bool   global = false;
		Vec3   origin, east, north, up;
		double mid[3] = { 0, 0, 0 };

		void set( bool g, const double lo[3], const double hi[3] )
		{
			global = g;
			for ( int a = 0; a < 3; ++a ) mid[a] = 0.5 * ( lo[a] + hi[a] );
			if ( !global ) return;
			origin = ecefOf( mid[0], mid[1], mid[2] );
			const double lon = mid[0] * kDeg, lat = mid[1] * kDeg;
			east  = { -std::sin( lon ), std::cos( lon ), 0.0 };
			north = { -std::sin( lat ) * std::cos( lon ), -std::sin( lat ) * std::sin( lon ), std::cos( lat ) };
			up    = { std::cos( lat ) * std::cos( lon ), std::cos( lat ) * std::sin( lon ), std::sin( lat ) };
		}
		Vec3 to( const std::array<double, 3>& p ) const
		{
			if ( !global ) return { p[0] - mid[0], p[1] - mid[1], p[2] - mid[2] };
			const Vec3 e = ecefOf( p[0], p[1], p[2] );
			const double d[3] = { e.x - origin.x, e.y - origin.y, e.z - origin.z };
			return { d[0] * east.x + d[1] * east.y + d[2] * east.z, d[0] * north.x + d[1] * north.y + d[2] * north.z,
			         d[0] * up.x + d[1] * up.y + d[2] * up.z };
		}
		//! A point of the frame in the layer's coordinates
		std::array<double, 3> back( const double c[3] ) const
		{
			if ( !global ) return { mid[0] + c[0], mid[1] + c[1], mid[2] + c[2] };
			const Vec3 e{ origin.x + east.x * c[0] + north.x * c[1] + up.x * c[2], origin.y + east.y * c[0] + north.y * c[1] + up.y * c[2],
			              origin.z + east.z * c[0] + north.z * c[1] + up.z * c[2] };
			double lon, lat, h;
			geodeticOf( e, lon, lat, h );
			return { lon, lat, h };
		}
		std::array<double, 4> rotation() const { return global ? quaternionOf( east, north, up ) : std::array<double, 4>{ 0.0, 0.0, 0.0, 1.0 }; }
	};

	struct Box
	{
		double lo[3] = { std::numeric_limits<double>::max(), std::numeric_limits<double>::max(), std::numeric_limits<double>::max() };
		double hi[3] = { -std::numeric_limits<double>::max(), -std::numeric_limits<double>::max(), -std::numeric_limits<double>::max() };
		void add( const Vec3& p )
		{
			const double v[3] = { p.x, p.y, p.z };
			for ( int a = 0; a < 3; ++a ) { lo[a] = std::min( lo[a], v[a] ); hi[a] = std::max( hi[a], v[a] ); }
		}
		void add( const Box& b )
		{
			for ( int a = 0; a < 3; ++a ) { lo[a] = std::min( lo[a], b.lo[a] ); hi[a] = std::max( hi[a], b.hi[a] ); }
		}
		bool empty() const { return lo[0] > hi[0]; }
	};

	//! A node's box (OBB) in the layer: its centre (layer coordinates), half sizes (frame units), the frame's turn
	QJsonObject obbOf( const Frame& frame, const Box& box, double pad, std::array<double, 3>* centreOut = nullptr )
	{
		double c[3], h[3];
		for ( int a = 0; a < 3; ++a )
		{
			c[a] = box.empty() ? 0.0 : 0.5 * ( box.lo[a] + box.hi[a] );
			h[a] = box.empty() ? pad : 0.5 * ( box.hi[a] - box.lo[a] ) + pad;
		}
		const std::array<double, 3> centre = frame.back( c );
		if ( centreOut ) *centreOut = centre;
		const std::array<double, 4> q = frame.rotation();
		QJsonObject obb;
		obb["center"]     = arrayOf( { centre[0], centre[1], centre[2] } );
		obb["halfSize"]   = arrayOf( { rounded( h[0], 6 ), rounded( h[1], 6 ), rounded( h[2], 6 ) } );
		obb["quaternion"] = arrayOf( { q[0], q[1], q[2], q[3] } );
		return obb;
	}

	//! 21 bits a side of a point's place in 'box', interleaved: points near each other near each other in the order
	uint64_t mortonOf( const Vec3& p, const Box& box )
	{
		auto spread = []( uint64_t v )
		{
			v &= 0x1FFFFF;
			v = ( v | v << 32 ) & 0x1F00000000FFFFull;
			v = ( v | v << 16 ) & 0x1F0000FF0000FFull;
			v = ( v | v << 8 ) & 0x100F00F00F00F00Full;
			v = ( v | v << 4 ) & 0x10C30C30C30C30C3ull;
			v = ( v | v << 2 ) & 0x1249249249249249ull;
			return v;
		};
		const double v[3] = { p.x, p.y, p.z };
		uint64_t k[3];
		for ( int a = 0; a < 3; ++a )
		{
			const double span = box.hi[a] - box.lo[a];
			const double t = span > 0 ? ( v[a] - box.lo[a] ) / span : 0.0;
			k[a] = static_cast<uint64_t>( std::clamp( t, 0.0, 1.0 ) * 2097151.0 );
		}
		return spread( k[0] ) | ( spread( k[1] ) << 1 ) | ( spread( k[2] ) << 2 );
	}

	//! A picture as the JPEG of a node (4096 at most a side); empty when it is not a picture
	QByteArray jpegOf( const QByteArray& encoded, int& width, int& height )
	{
		QImage image;
		if ( !image.loadFromData( encoded ) ) return QByteArray();
		const bool tooBig = image.width() > 4096 || image.height() > 4096;
		if ( tooBig ) image = image.scaled( 4096, 4096, Qt::KeepAspectRatio, Qt::SmoothTransformation );
		width  = image.width();
		height = image.height();
		const bool jpeg = encoded.size() > 2 && static_cast<uint8_t>( encoded[0] ) == 0xFF && static_cast<uint8_t>( encoded[1] ) == 0xD8;
		if ( jpeg && !tooBig ) return encoded; // (a JPEG already: as it is)
		if ( image.hasAlphaChannel() ) image = image.convertToFormat( QImage::Format_RGB888 );
		QByteArray out;
		QBuffer buffer( &out );
		buffer.open( QIODevice::WriteOnly );
		if ( !image.save( &buffer, "JPG", 90 ) ) return QByteArray();
		return out;
	}

	QJsonObject hrefOf( const QString& href )
	{
		QJsonObject o;
		o["href"] = href;
		return o;
	}
}

bool Slpk::WriteMesh( const QString& path, const Mesh& mesh, const Progress& progress, QStringList& notes, QString& error )
{
	auto say = [&]( int percent, const QString& step ) { return !progress || progress( percent, step ); };
	const bool global = IsGlobal( mesh.wkid );
	size_t totalTriangles = 0, totalVertices = 0;
	Box extent; // (layer coordinates)
	for ( const MeshFeature& f : mesh.features )
	{
		totalTriangles += f.triangles.size();
		totalVertices += f.vertices.size();
		for ( const auto& v : f.vertices )
		{
			if ( !std::isfinite( v[0] ) || !std::isfinite( v[1] ) || !std::isfinite( v[2] ) )
			{
				error = QStringLiteral( "\"%1\" has a corner without a valid position: it cannot be saved as a scene layer package." ).arg( f.name );
				return false;
			}
			extent.add( Vec3{ v[0], v[1], v[2] } );
		}
		for ( const auto& t : f.triangles )
			if ( t[0] >= f.vertices.size() || t[1] >= f.vertices.size() || t[2] >= f.vertices.size() )
			{
				error = QStringLiteral( "\"%1\" has a triangle with a corner it does not have." ).arg( f.name );
				return false;
			}
	}
	if ( totalTriangles == 0 )
	{
		error = QStringLiteral( "There are no triangles to save: a scene layer package of 3D models needs a model (a mesh)." );
		return false;
	}
	if ( global && ( extent.lo[0] < -180.0 || extent.hi[0] > 180.0 || extent.lo[1] < -90.0 || extent.hi[1] > 90.0 ) )
	{
		error = QStringLiteral( "The models are not in longitude / latitude: they could not be placed on the globe." );
		return false;
	}
	Frame frame;
	frame.set( global, extent.lo, extent.hi );
	say( 2, QStringLiteral( "Cutting the models into tiles" ) );

	// ---- each model's corners in the frame ----
	std::vector<std::vector<Vec3>> corners( mesh.features.size() );
	Box frameBox;
	for ( size_t f = 0; f < mesh.features.size(); ++f )
	{
		corners[f].reserve( mesh.features[f].vertices.size() );
		for ( const auto& v : mesh.features[f].vertices )
		{
			corners[f].push_back( frame.to( v ) );
			frameBox.add( corners[f].back() );
		}
	}
	auto centroid = [&]( int f, unsigned t )
	{
		const auto& tri = mesh.features[static_cast<size_t>( f )].triangles[t];
		const Vec3& a = corners[static_cast<size_t>( f )][tri[0]];
		const Vec3& b = corners[static_cast<size_t>( f )][tri[1]];
		const Vec3& c = corners[static_cast<size_t>( f )][tri[2]];
		return Vec3{ ( a.x + b.x + c.x ) / 3.0, ( a.y + b.y + c.y ) / 3.0, ( a.z + b.z + c.z ) / 3.0 };
	};
	auto textureOf = [&]( int f, unsigned t )
	{
		const MeshFeature& m = mesh.features[static_cast<size_t>( f )];
		const int k = t < m.texture.size() ? m.texture[t] : -1;
		return ( k >= 0 && static_cast<size_t>( k ) < mesh.images.size() && m.uv.size() == 3 * m.triangles.size() ) ? k : -1;
	};

	// ---- pieces: a model's triangles on one picture, cut in two along their longest side until small enough ----
	struct Piece
	{
		int texture = -1, feature = 0;
		std::vector<unsigned> triangles;
		Vec3 centre;
	};
	std::vector<Piece> pieces;
	for ( size_t f = 0; f < mesh.features.size(); ++f )
	{
		std::map<int, std::vector<unsigned>> byTexture;
		for ( unsigned t = 0; t < mesh.features[f].triangles.size(); ++t ) byTexture[textureOf( static_cast<int>( f ), t )].push_back( t );
		for ( auto& part : byTexture )
		{
			std::vector<std::vector<unsigned>> todo{ std::move( part.second ) };
			while ( !todo.empty() )
			{
				std::vector<unsigned> tris = std::move( todo.back() );
				todo.pop_back();
				Box b;
				for ( unsigned t : tris ) b.add( centroid( static_cast<int>( f ), t ) );
				if ( tris.size() > kMaxNodeTriangles )
				{
					int axis = 0;
					for ( int a = 1; a < 3; ++a )
						if ( b.hi[a] - b.lo[a] > b.hi[axis] - b.lo[axis] ) axis = a;
					const size_t half = tris.size() / 2;
					std::nth_element( tris.begin(), tris.begin() + static_cast<std::ptrdiff_t>( half ), tris.end(), [&]( unsigned p, unsigned q )
					                  {
						                  const Vec3 cp = centroid( static_cast<int>( f ), p ), cq = centroid( static_cast<int>( f ), q );
						                  return ( axis == 0 ? cp.x : axis == 1 ? cp.y : cp.z ) < ( axis == 0 ? cq.x : axis == 1 ? cq.y : cq.z );
					                  } );
					todo.emplace_back( tris.begin(), tris.begin() + static_cast<std::ptrdiff_t>( half ) );
					todo.emplace_back( tris.begin() + static_cast<std::ptrdiff_t>( half ), tris.end() );
					continue;
				}
				Piece p;
				p.texture   = part.first;
				p.feature   = static_cast<int>( f );
				p.triangles = std::move( tris );
				p.centre    = Vec3{ 0.5 * ( b.lo[0] + b.hi[0] ), 0.5 * ( b.lo[1] + b.hi[1] ), 0.5 * ( b.lo[2] + b.hi[2] ) };
				pieces.push_back( std::move( p ) );
			}
		}
	}

	// ---- tiles: pieces on the same picture (or on none) put together, near ones first, 100,000 triangles at most ----
	struct Tile
	{
		int texture = -1;
		std::vector<std::pair<int, std::vector<unsigned>>> parts; // (model, its triangles here), each model once
		size_t triangles = 0;
		Box box;
		uint64_t key = 0;
	};
	std::vector<Tile> tiles;
	{
		std::vector<size_t> order( pieces.size() );
		std::iota( order.begin(), order.end(), size_t( 0 ) );
		std::vector<uint64_t> keys( pieces.size() );
		for ( size_t k = 0; k < pieces.size(); ++k ) keys[k] = mortonOf( pieces[k].centre, frameBox );
		std::stable_sort( order.begin(), order.end(), [&]( size_t a, size_t b )
		                  { return pieces[a].texture != pieces[b].texture ? pieces[a].texture < pieces[b].texture : keys[a] < keys[b]; } );
		for ( size_t k : order )
		{
			Piece& p = pieces[k];
			if ( tiles.empty() || tiles.back().texture != p.texture || tiles.back().triangles + p.triangles.size() > kMaxNodeTriangles )
			{
				tiles.emplace_back();
				tiles.back().texture = p.texture;
				tiles.back().key     = keys[k];
			}
			Tile& tile = tiles.back();
			const size_t count = p.triangles.size();
			auto same = std::find_if( tile.parts.begin(), tile.parts.end(), [&]( const auto& q ) { return q.first == p.feature; } );
			if ( same == tile.parts.end() ) tile.parts.emplace_back( p.feature, std::move( p.triangles ) );
			else same->second.insert( same->second.end(), p.triangles.begin(), p.triangles.end() );
			tile.triangles += count;
		}
		for ( Tile& tile : tiles )
			for ( const auto& q : tile.parts )
				for ( unsigned t : q.second )
					for ( unsigned c : mesh.features[static_cast<size_t>( q.first )].triangles[t] ) tile.box.add( corners[static_cast<size_t>( q.first )][c] );
		std::vector<Piece>().swap( pieces );
	}

	// ---- the tree: the tiles under a root without a mesh (with nodes of 32 between when there are many) ----
	struct TreeNode
	{
		int tile = -1;
		std::vector<int> children;
		Box box;
		uint64_t key = 0;
	};
	std::vector<TreeNode> tree;
	std::vector<int> level;
	{
		std::vector<size_t> byPlace( tiles.size() );
		std::iota( byPlace.begin(), byPlace.end(), size_t( 0 ) );
		for ( Tile& t : tiles )
			t.key = mortonOf( Vec3{ 0.5 * ( t.box.lo[0] + t.box.hi[0] ), 0.5 * ( t.box.lo[1] + t.box.hi[1] ), 0.5 * ( t.box.lo[2] + t.box.hi[2] ) }, frameBox );
		std::stable_sort( byPlace.begin(), byPlace.end(), [&]( size_t a, size_t b ) { return tiles[a].key < tiles[b].key; } );
		for ( size_t k : byPlace )
		{
			TreeNode n;
			n.tile = static_cast<int>( k );
			n.box  = tiles[k].box;
			tree.push_back( n );
			level.push_back( static_cast<int>( tree.size() ) - 1 );
		}
		while ( level.size() > static_cast<size_t>( kNodesPerPage ) )
		{
			std::vector<int> up;
			for ( size_t k = 0; k < level.size(); k += 32 )
			{
				TreeNode n;
				for ( size_t j = k; j < std::min( level.size(), k + 32 ); ++j )
				{
					n.children.push_back( level[j] );
					n.box.add( tree[static_cast<size_t>( level[j] )].box );
				}
				tree.push_back( n );
				up.push_back( static_cast<int>( tree.size() ) - 1 );
			}
			level = up;
		}
		TreeNode root;
		for ( int c : level )
		{
			root.children.push_back( c );
			root.box.add( tree[static_cast<size_t>( c )].box );
		}
		tree.push_back( root );
	}
	// numbered breadth first from the root (index 0)
	std::vector<int> indexOf( tree.size(), -1 ), byIndex, parentOf( tree.size(), -1 ), depthOf( tree.size(), 0 );
	{
		std::vector<int> queue{ static_cast<int>( tree.size() ) - 1 };
		for ( size_t q = 0; q < queue.size(); ++q )
		{
			const int t = queue[q];
			indexOf[static_cast<size_t>( t )] = static_cast<int>( byIndex.size() );
			byIndex.push_back( t );
			for ( int c : tree[static_cast<size_t>( t )].children )
			{
				parentOf[static_cast<size_t>( c )] = t;
				depthOf[static_cast<size_t>( c )]  = depthOf[static_cast<size_t>( t )] + 1;
				queue.push_back( c );
			}
		}
	}
	const size_t nodeCount = byIndex.size();

	// ---- the package ----
	ZipStore zip;
	if ( !zip.open( path, error ) ) return false;
	auto fail = [&]( const QString& why )
	{
		error = why;
		zip.abort();
		return false;
	};
	const double pad = global ? 0.01 : 0.01 * mesh.unitsPerMetre;
	const bool objects = !mesh.integrated;
	std::vector<QJsonObject> obbs( tree.size() );
	std::vector<std::array<double, 3>> centres( tree.size() );
	for ( size_t t = 0; t < tree.size(); ++t ) obbs[t] = obbOf( frame, tree[t].box, pad, &centres[t] );
	auto idOf = [&]( int t ) { return indexOf[static_cast<size_t>( t )] == 0 ? QStringLiteral( "root" ) : QString::number( indexOf[static_cast<size_t>( t )] ); };
	auto mbsOf = [&]( int t )
	{
		const QJsonArray h = obbs[static_cast<size_t>( t )].value( "halfSize" ).toArray();
		const double r = std::sqrt( h[0].toDouble() * h[0].toDouble() + h[1].toDouble() * h[1].toDouble() + h[2].toDouble() * h[2].toDouble() );
		const auto& c = centres[static_cast<size_t>( t )];
		return arrayOf( { c[0], c[1], c[2], rounded( r, 6 ) } );
	};
	auto reference = [&]( int t )
	{
		QJsonObject o;
		o["id"]   = idOf( t );
		o["href"] = QStringLiteral( "../%1" ).arg( idOf( t ) );
		o["mbs"]  = mbsOf( t );
		o["obb"]  = obbs[static_cast<size_t>( t )];
		return o;
	};
	std::map<int, QByteArray> jpegs; // (each picture once as JPEG)
	std::map<int, std::pair<int, int>> jpegSize;
	QImage decoded; // (the picture of the tiles being written: they come picture by picture)
	int decodedIndex = -1;
	QJsonArray page;
	int pageNumber = 0;
	size_t texturedTiles = 0;
	for ( size_t index = 0; index < nodeCount; ++index )
	{
		const int t = byIndex[index];
		const TreeNode& node = tree[static_cast<size_t>( t )];
		const bool hasMesh = node.tile >= 0;
		const double threshold = hasMesh ? kLeafThreshold : kEmptyThreshold;
		const QString dir = QStringLiteral( "nodes/%1/" ).arg( idOf( t ) );
		QJsonObject entry;
		entry["index"] = static_cast<int>( index );
		if ( parentOf[static_cast<size_t>( t )] >= 0 ) entry["parentIndex"] = indexOf[static_cast<size_t>( parentOf[static_cast<size_t>( t )] )];
		entry["lodThreshold"] = threshold;
		entry["obb"]          = obbs[static_cast<size_t>( t )];
		if ( !node.children.empty() )
		{
			QJsonArray children;
			for ( int c : node.children ) children.append( indexOf[static_cast<size_t>( c )] );
			entry["children"] = children;
		}

		// ---- the 1.6 document of the node ----
		QJsonObject doc;
		doc["id"]    = idOf( t );
		doc["level"] = depthOf[static_cast<size_t>( t )];
		doc["mbs"]   = mbsOf( t );
		doc["obb"]   = obbs[static_cast<size_t>( t )];
		QJsonObject sq, linear;
		sq["metricType"]     = QStringLiteral( "maxScreenThresholdSQ" );
		sq["maxError"]       = threshold;
		linear["metricType"] = QStringLiteral( "maxScreenThreshold" );
		linear["maxError"]   = std::sqrt( threshold * 4.0 / 3.14159265358979323846 );
		doc["lodSelection"]  = QJsonArray{ sq, linear };

		if ( hasMesh )
		{
			const Tile& tile = tiles[static_cast<size_t>( node.tile )];
			const std::array<double, 3>& c = centres[static_cast<size_t>( t )];
			// ---- the geometry: 3 vertices a triangle, models one after the other ----
			const uint32_t vc = static_cast<uint32_t>( 3 * tile.triangles );
			const uint32_t fc = objects ? static_cast<uint32_t>( tile.parts.size() ) : 1u;

			// ---- its picture: the part of the model's picture its triangles use (a tile of a big model needs only a
			// piece: the DUN Kuching model's one 4096 picture went whole into 14 tiles, 151 MB), else the whole one ----
			QByteArray picture;
			int w = 0, h = 0;
			bool cropped = false;
			double x0 = 0, y0 = 0, cw = 1, ch = 1, fullW = 1, fullH = 1;
			if ( tile.texture >= 0 )
			{
				if ( decodedIndex != tile.texture )
				{
					decoded = QImage::fromData( mesh.images[static_cast<size_t>( tile.texture )] );
					if ( decoded.width() > 4096 || decoded.height() > 4096 ) decoded = decoded.scaled( 4096, 4096, Qt::KeepAspectRatio, Qt::SmoothTransformation );
					if ( decoded.hasAlphaChannel() ) decoded = decoded.convertToFormat( QImage::Format_RGB888 );
					decodedIndex = tile.texture;
				}
				if ( decoded.isNull() ) return fail( QStringLiteral( "A texture of the model could not be read as a picture." ) );
				fullW = decoded.width();
				fullH = decoded.height();
				double umin = 1e300, umax = -1e300, vmin = 1e300, vmax = -1e300;
				bool inside = true;
				for ( const auto& part : tile.parts )
				{
					const MeshFeature& m = mesh.features[static_cast<size_t>( part.first )];
					for ( unsigned tri : part.second )
						for ( int k = 0; k < 3; ++k )
						{
							const float u = m.uv[3 * tri + k][0], v = m.uv[3 * tri + k][1];
							inside = inside && u >= -1e-6f && u <= 1.000001f && v >= -1e-6f && v <= 1.000001f;
							umin = std::min( umin, static_cast<double>( u ) );
							umax = std::max( umax, static_cast<double>( u ) );
							vmin = std::min( vmin, static_cast<double>( v ) );
							vmax = std::max( vmax, static_cast<double>( v ) );
						}
				}
				if ( inside ) // (a repeating texture, corners beyond 0..1: the whole picture)
				{
					const int ix0 = std::clamp( static_cast<int>( std::floor( umin * fullW ) ) - 2, 0, static_cast<int>( fullW ) );
					const int ix1 = std::clamp( static_cast<int>( std::ceil( umax * fullW ) ) + 2, 0, static_cast<int>( fullW ) );
					const int iy0 = std::clamp( static_cast<int>( std::floor( ( 1.0 - vmax ) * fullH ) ) - 2, 0, static_cast<int>( fullH ) );
					const int iy1 = std::clamp( static_cast<int>( std::ceil( ( 1.0 - vmin ) * fullH ) ) + 2, 0, static_cast<int>( fullH ) );
					if ( ix1 > ix0 && iy1 > iy0 && static_cast<double>( ix1 - ix0 ) * ( iy1 - iy0 ) < 0.7 * fullW * fullH )
					{
						QBuffer buffer( &picture );
						buffer.open( QIODevice::WriteOnly );
						if ( decoded.copy( ix0, iy0, ix1 - ix0, iy1 - iy0 ).save( &buffer, "JPG", 90 ) )
						{
							cropped = true;
							x0 = ix0;
							y0 = iy0;
							cw = w = ix1 - ix0;
							ch = h = iy1 - iy0;
						}
						else picture.clear();
					}
				}
				if ( !cropped )
				{
					auto known = jpegs.find( tile.texture );
					if ( known == jpegs.end() )
					{
						int jw = 0, jh = 0;
						known = jpegs.emplace( tile.texture, jpegOf( mesh.images[static_cast<size_t>( tile.texture )], jw, jh ) ).first;
						jpegSize[tile.texture] = { jw, jh };
					}
					if ( known->second.isEmpty() ) return fail( QStringLiteral( "A texture of the model could not be read as a picture." ) );
					picture = known->second;
					w = jpegSize[tile.texture].first;
					h = jpegSize[tile.texture].second;
				}
			}

			QByteArray g;
			g.reserve( static_cast<int>( 8 + vc * 36 + fc * 16 ) );
			put32( g, vc );
			put32( g, fc );
			QByteArray normals( static_cast<int>( 12 * vc ), '\0' ), uvs, colours( static_cast<int>( 4 * vc ), '\xFF' ), ids, ranges;
			uvs.reserve( static_cast<int>( 8 * vc ) );
			uint32_t first = 0;
			for ( const auto& part : tile.parts )
			{
				const MeshFeature& m = mesh.features[static_cast<size_t>( part.first )];
				const bool textured = tile.texture >= 0;
				for ( unsigned tri : part.second )
					for ( int k = 0; k < 3; ++k )
					{
						const auto& v = m.vertices[m.triangles[tri][k]];
						const float p[3] = { static_cast<float>( v[0] - c[0] ), static_cast<float>( v[1] - c[1] ), static_cast<float>( v[2] - c[2] ) };
						g.append( reinterpret_cast<const char*>( p ), 12 );
						float uv[2] = { 0.0f, 0.0f };
						if ( textured && cropped )
						{
							// (on the piece of the picture: its pixels from the piece's top-left corner)
							uv[0] = static_cast<float>( ( m.uv[3 * tri + k][0] * fullW - x0 ) / cw );
							uv[1] = static_cast<float>( ( ( 1.0 - m.uv[3 * tri + k][1] ) * fullH - y0 ) / ch );
						}
						else if ( textured )
						{
							uv[0] = m.uv[3 * tri + k][0];
							uv[1] = 1.0f - m.uv[3 * tri + k][1]; // (I3S: v from the picture's top)
						}
						uvs.append( reinterpret_cast<const char*>( uv ), 8 );
					}
				const uint32_t last = first + static_cast<uint32_t>( part.second.size() ) - 1;
				if ( objects )
				{
					put64( ids, static_cast<uint64_t>( part.first ) + 1 ); // (the model's OBJECTID)
					put32( ranges, first );
					put32( ranges, last );
				}
				first = last + 1;
			}
			if ( !objects )
			{
				put64( ids, 0 );
				put32( ranges, 0 );
				put32( ranges, first - 1 );
			}
			g.append( normals );
			g.append( uvs );
			g.append( colours );
			g.append( ids );
			g.append( ranges );
			zip.add( dir + QStringLiteral( "geometries/0.bin.gz" ), gzip( g ) );

			// ---- its picture ----
			QJsonObject material;
			if ( tile.texture >= 0 )
			{
				zip.add( dir + QStringLiteral( "textures/0.jpg" ), picture );
				++texturedTiles;
			}
			material["definition"] = tile.texture >= 0 ? 0 : 1;
			material["resource"]   = static_cast<int>( index );
			if ( tile.texture >= 0 ) material["texelCountHint"] = static_cast<double>( w ) * h;
			QJsonObject geometry;
			geometry["definition"]   = 0;
			geometry["resource"]     = static_cast<int>( index );
			geometry["vertexCount"]  = static_cast<double>( vc );
			geometry["featureCount"] = static_cast<double>( fc );
			QJsonObject meshEntry;
			meshEntry["material"] = material;
			meshEntry["geometry"] = geometry;

			// ---- its models' OBJECTID and name ----
			if ( objects )
			{
				QByteArray oid, text, counts, strings;
				put32( oid, fc );
				for ( const auto& part : tile.parts ) put32( oid, static_cast<uint32_t>( part.first ) + 1 );
				for ( const auto& part : tile.parts )
				{
					QByteArray utf8 = mesh.features[static_cast<size_t>( part.first )].name.toUtf8();
					utf8.append( '\0' );
					put32( counts, static_cast<uint32_t>( utf8.size() ) );
					strings.append( utf8 );
				}
				put32( text, fc );
				put32( text, static_cast<uint32_t>( strings.size() ) );
				text.append( counts );
				text.append( strings );
				zip.add( dir + QStringLiteral( "attributes/f_0/0.bin.gz" ), gzip( oid ) );
				zip.add( dir + QStringLiteral( "attributes/f_1/0.bin.gz" ), gzip( text ) );
				QJsonObject attribute;
				attribute["resource"] = static_cast<int>( index );
				meshEntry["attribute"] = attribute;
				doc["attributeData"]   = QJsonArray{ hrefOf( QStringLiteral( "./attributes/f_0/0" ) ), hrefOf( QStringLiteral( "./attributes/f_1/0" ) ) };
			}
			entry["mesh"] = meshEntry;

			// ---- the 1.6 documents ----
			doc["featureData"]  = QJsonArray{ hrefOf( QStringLiteral( "./features/0" ) ) };
			doc["geometryData"] = QJsonArray{ hrefOf( QStringLiteral( "./geometries/0" ) ) };
			if ( tile.texture >= 0 ) doc["textureData"] = QJsonArray{ hrefOf( QStringLiteral( "./textures/0" ) ) };
			doc["sharedResource"] = hrefOf( QStringLiteral( "./shared" ) );
			QJsonObject params;
			params["vertexRegions"]      = false;
			params["vertexColors"]       = tile.texture < 0;
			params["useVertexColorAlpha"] = false;
			params["reflectivity"]       = 0;
			params["shininess"]          = 1;
			params["ambient"]            = QJsonArray{ 0, 0, 0 };
			params["diffuse"]            = QJsonArray{ 1, 1, 1 };
			params["specular"]           = QJsonArray{ 0, 0, 0 };
			params["renderMode"]         = tile.texture >= 0 ? QStringLiteral( "textured" ) : QStringLiteral( "solid" );
			params["castShadows"]        = false;
			params["receiveShadows"]     = false;
			params["cullFace"]           = QStringLiteral( "none" );
			QJsonObject standard;
			standard["type"]   = QStringLiteral( "standard" );
			standard["name"]   = QStringLiteral( "standard" );
			standard["params"] = params;
			QJsonObject materials;
			materials[QStringLiteral( "mat_%1" ).arg( index )] = standard;
			QJsonObject shared;
			shared["materialDefinitions"] = materials;
			if ( tile.texture >= 0 )
			{
				QJsonObject image;
				image["id"]         = QString::number( index );
				image["size"]       = std::max( w, h );
				image["href"]       = QJsonArray{ QStringLiteral( "../textures/0" ) };
				image["byteOffset"] = QJsonArray{ 0 };
				image["length"]     = QJsonArray{ static_cast<double>( picture.size() ) };
				QJsonObject texture;
				texture["encoding"] = QJsonArray{ QStringLiteral( "image/jpeg" ) };
				texture["wrap"]     = QJsonArray{ QStringLiteral( "none" ), QStringLiteral( "none" ) };
				texture["atlas"]    = false;
				texture["uvSet"]    = QStringLiteral( "uv0" );
				texture["channels"] = QStringLiteral( "rgb" );
				texture["images"]   = QJsonArray{ image };
				QJsonObject textures;
				textures[QString::number( index )] = texture;
				shared["textureDefinitions"]       = textures;
			}
			zip.add( dir + QStringLiteral( "shared/sharedResource.json.gz" ), gzip( jsonOf( shared ) ) );
			QJsonObject features;
			features["featureData"]  = QJsonArray();
			features["geometryData"] = QJsonArray();
			zip.add( dir + QStringLiteral( "features/0.json.gz" ), gzip( jsonOf( features ) ) );
		}
		if ( parentOf[static_cast<size_t>( t )] >= 0 ) doc["parentNode"] = reference( parentOf[static_cast<size_t>( t )] );
		if ( !node.children.empty() )
		{
			QJsonArray children;
			for ( int c2 : node.children ) children.append( reference( c2 ) );
			doc["children"] = children;
		}
		zip.add( dir + QStringLiteral( "3dNodeIndexDocument.json.gz" ), gzip( jsonOf( doc ) ) );
		page.append( entry );
		if ( page.size() == kNodesPerPage || index + 1 == nodeCount )
		{
			QJsonObject pageDoc;
			pageDoc["nodes"] = page;
			zip.add( QStringLiteral( "nodepages/%1.json.gz" ).arg( pageNumber++ ), gzip( jsonOf( pageDoc ) ) );
			page = QJsonArray();
		}
		if ( zip.failed() ) return fail( QStringLiteral( "Writing %1 failed (is the disk full?)." ).arg( QDir::toNativeSeparators( path ) ) );
		if ( ( index % 8 ) == 0 && !say( 5 + static_cast<int>( 88 * ( index + 1 ) / nodeCount ), QStringLiteral( "Writing tile %1 of %2" ).arg( index + 1 ).arg( nodeCount ) ) )
			return fail( QStringLiteral( "Save cancelled." ) );
	}

	// ---- the names' statistics ----
	if ( objects )
	{
		std::map<QString, uint64_t> count;
		for ( const MeshFeature& f : mesh.features ) count[f.name]++;
		std::vector<std::pair<QString, uint64_t>> frequent( count.begin(), count.end() );
		std::sort( frequent.begin(), frequent.end(), []( const auto& a, const auto& b ) { return a.second > b.second; } );
		QJsonArray values;
		for ( size_t k = 0; k < frequent.size() && k < 256; ++k )
		{
			QJsonObject v;
			v["value"] = frequent[k].first;
			v["count"] = static_cast<double>( frequent[k].second );
			values.append( v );
		}
		QJsonObject stats;
		stats["totalValuesCount"]   = static_cast<double>( mesh.features.size() );
		stats["mostFrequentValues"] = values;
		QJsonObject s;
		s["stats"] = stats;
		zip.add( QStringLiteral( "statistics/f_1/0.json.gz" ), gzip( jsonOf( s ) ) );
	}

	// ---- the layer ----
	QJsonObject sr;
	if ( mesh.wkid > 0 )
	{
		sr["wkid"]       = mesh.wkid;
		sr["latestWkid"] = mesh.wkid;
	}
	else sr["wkt"] = mesh.wkt;
	if ( mesh.vcsWkid > 0 ) // (as Esri's Montreal and New York packages: 5773, EGM96)
	{
		sr["vcsWkid"]       = mesh.vcsWkid;
		sr["latestVcsWkid"] = mesh.vcsWkid;
	}
	QJsonObject full;
	full["spatialReference"] = sr;
	full["xmin"] = extent.lo[0];
	full["xmax"] = extent.hi[0];
	full["ymin"] = extent.lo[1];
	full["ymax"] = extent.hi[1];
	full["zmin"] = extent.lo[2];
	full["zmax"] = extent.hi[2];
	QJsonObject layer;
	layer["id"]          = 0;
	layer["version"]     = QUuid::createUuid().toString( QUuid::WithoutBraces ).toUpper();
	layer["name"]        = mesh.name;
	layer["layerType"]   = objects ? QStringLiteral( "3DObject" ) : QStringLiteral( "IntegratedMesh" );
	layer["fullExtent"]  = full;
	layer["spatialReference"] = sr;
	layer["alias"]       = mesh.name;
	layer["description"] = mesh.description;
	QJsonObject updated;
	updated["lastUpdate"] = static_cast<double>( QDateTime::currentMSecsSinceEpoch() );
	layer["serviceUpdateTimeStamp"] = updated;
	layer["capabilities"] = QJsonArray{ QStringLiteral( "View" ), QStringLiteral( "Query" ) };
	// the store (with the 1.6 description of the geometry, as Esri's)
	auto attr = []( const char* type, int n )
	{
		QJsonObject a;
		a["valueType"]        = QString::fromLatin1( type );
		a["valuesPerElement"] = n;
		return a;
	};
	QJsonObject headerCount, headerFeatures;
	headerCount["property"]    = QStringLiteral( "vertexCount" );
	headerCount["type"]        = QStringLiteral( "UInt32" );
	headerFeatures["property"] = QStringLiteral( "featureCount" );
	headerFeatures["type"]     = QStringLiteral( "UInt32" );
	QJsonObject vertexAttributes;
	vertexAttributes["position"] = attr( "Float32", 3 );
	vertexAttributes["normal"]   = attr( "Float32", 3 );
	vertexAttributes["uv0"]      = attr( "Float32", 2 );
	vertexAttributes["color"]    = attr( "UInt8", 4 );
	QJsonObject featureAttributes;
	featureAttributes["id"]        = attr( "UInt64", 1 );
	featureAttributes["faceRange"] = attr( "UInt32", 2 );
	QJsonObject schema;
	schema["header"]                = QJsonArray{ headerCount, headerFeatures };
	schema["topology"]              = QStringLiteral( "PerAttributeArray" );
	schema["ordering"]              = QJsonArray{ QStringLiteral( "position" ), QStringLiteral( "normal" ), QStringLiteral( "uv0" ), QStringLiteral( "color" ) };
	schema["vertexAttributes"]      = vertexAttributes;
	schema["featureAttributeOrder"] = QJsonArray{ QStringLiteral( "id" ), QStringLiteral( "faceRange" ) };
	schema["featureAttributes"]     = featureAttributes;
	const QString crsUrl = mesh.wkid > 0 ? QStringLiteral( "http://www.opengis.net/def/crs/EPSG/0/%1" ).arg( mesh.wkid ) : QString();
	QJsonObject store;
	store["id"]              = QStringLiteral( "0" );
	store["profile"]         = QStringLiteral( "meshpyramids" );
	store["version"]         = QStringLiteral( "1.8" );
	store["resourcePattern"] = QJsonArray{ QStringLiteral( "3dNodeIndexDocument" ), QStringLiteral( "SharedResource" ), QStringLiteral( "Geometry" ),
	                                       QStringLiteral( "Attributes" ) };
	store["rootNode"]        = QStringLiteral( "./nodes/root" );
	store["extent"]          = arrayOf( { extent.lo[0], extent.lo[1], extent.hi[0], extent.hi[1] } );
	if ( !crsUrl.isEmpty() )
	{
		store["indexCRS"]  = crsUrl;
		store["vertexCRS"] = crsUrl;
	}
	store["normalReferenceFrame"]  = global ? QStringLiteral( "earth-centered" ) : QStringLiteral( "vertex-reference-frame" );
	store["textureEncoding"]       = QJsonArray{ QStringLiteral( "image/jpeg" ) };
	store["lodType"]               = QStringLiteral( "MeshPyramid" );
	store["lodModel"]              = QStringLiteral( "node-switching" );
	store["defaultGeometrySchema"] = schema;
	layer["store"]                 = store;
	if ( objects )
	{
		QJsonObject oidField, nameField;
		oidField["name"]   = QStringLiteral( "OBJECTID" );
		oidField["type"]   = QStringLiteral( "esriFieldTypeOID" );
		oidField["alias"]  = QStringLiteral( "OBJECTID" );
		nameField["name"]  = QStringLiteral( "NAME" );
		nameField["type"]  = QStringLiteral( "esriFieldTypeString" );
		nameField["alias"] = QStringLiteral( "Name" );
		layer["fields"]    = QJsonArray{ oidField, nameField };
		QJsonObject count;
		count["property"]  = QStringLiteral( "count" );
		count["valueType"] = QStringLiteral( "UInt32" );
		QJsonObject bytes;
		bytes["property"]  = QStringLiteral( "attributeValuesByteCount" );
		bytes["valueType"] = QStringLiteral( "UInt32" );
		QJsonObject oid;
		oid["key"]             = QStringLiteral( "f_0" );
		oid["name"]            = QStringLiteral( "OBJECTID" );
		oid["header"]          = QJsonArray{ count };
		oid["ordering"]        = QJsonArray{ QStringLiteral( "attributeValues" ) };
		oid["attributeValues"] = attr( "Oid32", 1 );
		QJsonObject stringValues = attr( "String", 1 );
		stringValues["encoding"] = QStringLiteral( "UTF-8" );
		QJsonObject name;
		name["key"]                 = QStringLiteral( "f_1" );
		name["name"]                = QStringLiteral( "NAME" );
		name["header"]              = QJsonArray{ count, bytes };
		name["ordering"]            = QJsonArray{ QStringLiteral( "attributeByteCounts" ), QStringLiteral( "attributeValues" ) };
		name["attributeByteCounts"] = attr( "UInt32", 1 );
		name["attributeValues"]     = stringValues;
		layer["attributeStorageInfo"] = QJsonArray{ oid, name };
		QJsonObject statistics;
		statistics["key"]  = QStringLiteral( "f_1" );
		statistics["name"] = QStringLiteral( "NAME" );
		statistics["href"] = QStringLiteral( "./statistics/f_1/0" );
		layer["statisticsInfo"] = QJsonArray{ statistics };
		// (white, multiplied with the textures: each model as it is, as Esri's)
		QJsonObject fillMaterial;
		fillMaterial["color"]        = QJsonArray{ 255, 255, 255 };
		fillMaterial["transparency"] = 0;
		fillMaterial["colorMixMode"] = QStringLiteral( "multiply" );
		QJsonObject fill;
		fill["type"]     = QStringLiteral( "Fill" );
		fill["material"] = fillMaterial;
		QJsonObject symbol;
		symbol["type"]         = QStringLiteral( "MeshSymbol3D" );
		symbol["symbolLayers"] = QJsonArray{ fill };
		QJsonObject renderer;
		renderer["type"]   = QStringLiteral( "simple" );
		renderer["symbol"] = symbol;
		QJsonObject drawing;
		drawing["renderer"]  = renderer;
		layer["drawingInfo"] = drawing;
	}
	QJsonObject heightModel;
	heightModel["heightModel"] = QStringLiteral( "gravity_related_height" );
	if ( !mesh.vertCRS.isEmpty() ) heightModel["vertCRS"] = mesh.vertCRS;
	heightModel["heightUnit"]  = mesh.heightUnit;
	layer["heightModelInfo"]   = heightModel;
	QJsonObject nodePages;
	nodePages["nodesPerPage"]           = kNodesPerPage;
	nodePages["lodSelectionMetricType"] = QStringLiteral( "maxScreenThresholdSQ" );
	layer["nodePages"]                  = nodePages;
	QJsonObject textured, plain;
	{
		QJsonObject base;
		base["textureSetDefinitionId"] = 0;
		QJsonObject pbr;
		pbr["baseColorTexture"] = base;
		pbr["metallicFactor"]   = 0;
		textured["doubleSided"]          = true;
		textured["pbrMetallicRoughness"] = pbr;
		QJsonObject pbrPlain;
		pbrPlain["metallicFactor"]    = 0;
		plain["doubleSided"]          = true;
		plain["pbrMetallicRoughness"] = pbrPlain;
	}
	layer["materialDefinitions"] = QJsonArray{ textured, plain };
	QJsonObject jpg;
	jpg["name"]   = QStringLiteral( "0" );
	jpg["format"] = QStringLiteral( "jpg" );
	QJsonObject textureSet;
	textureSet["formats"]          = QJsonArray{ jpg };
	layer["textureSetDefinitions"] = QJsonArray{ textureSet };
	QJsonObject buffer;
	buffer["offset"] = 8;
	auto component = []( const char* type, int n, bool perFeature )
	{
		QJsonObject a;
		a["type"]      = QString::fromLatin1( type );
		a["component"] = n;
		if ( perFeature ) a["binding"] = QStringLiteral( "per-feature" );
		return a;
	};
	buffer["position"]  = component( "Float32", 3, false );
	buffer["normal"]    = component( "Float32", 3, false );
	buffer["uv0"]       = component( "Float32", 2, false );
	buffer["color"]     = component( "UInt8", 4, false );
	buffer["featureId"] = component( "UInt64", 1, true );
	buffer["faceRange"] = component( "UInt32", 2, true );
	QJsonObject geometryDefinition;
	geometryDefinition["geometryBuffers"] = QJsonArray{ buffer };
	layer["geometryDefinitions"]          = QJsonArray{ geometryDefinition };
	zip.add( QStringLiteral( "3dSceneLayer.json.gz" ), gzip( jsonOf( layer ) ) );
	zip.add( QStringLiteral( "metadata.json" ), QStringLiteral( "{\"I3SVersion\":\"1.8\",\"nodeCount\":%1}\n" ).arg( nodeCount ).toUtf8() );
	say( 98, QStringLiteral( "Closing the package" ) );
	if ( !zip.close( error ) )
	{
		QFile::remove( path );
		return false;
	}
	notes << QStringLiteral( "%1: %L2 triangles%3 in %L4 tiles" )
	             .arg( objects ? QStringLiteral( "%L1 3D model%2 (3D objects: each one clickable, with its name)" ).arg( mesh.features.size() ).arg( mesh.features.size() == 1 ? "" : "s" )
	                           : QStringLiteral( "one integrated mesh (a continuous surface)" ) )
	             .arg( totalTriangles )
	             .arg( texturedTiles ? QStringLiteral( " with their textures" ) : QString() )
	             .arg( tiles.size() );
	( void )totalVertices;
	return true;
}

QString Slpk::LayerTypeOf( const QString& path, QString& error )
{
	ZipReader zip;
	if ( !zip.open( path, error ) ) return QString();
	const QString layerName = zip.findAny( QStringLiteral( "3dSceneLayer.json" ), { QStringLiteral( ".gz" ), QString() } );
	QByteArray bytes;
	if ( layerName.isEmpty() || !zip.readPlain( layerName, bytes ) )
	{
		error = QStringLiteral( "%1 is not a scene layer package: it has no 3dSceneLayer.json." ).arg( QFileInfo( path ).fileName() );
		return QString();
	}
	return QJsonDocument::fromJson( bytes ).object().value( "layerType" ).toString();
}

bool Slpk::ReadMesh( const QString& path, Mesh& mesh, const Progress& progress, ReadInfo& info, QString& error )
{
	mesh = Mesh();
	info = ReadInfo();
	ZipReader zip;
	if ( !zip.open( path, error ) ) return false;
	auto say = [&]( int percent, const QString& step ) { return !progress || progress( percent, step ); };
	QByteArray bytes;
	const QString layerName = zip.findAny( QStringLiteral( "3dSceneLayer.json" ), { QStringLiteral( ".gz" ), QString() } );
	if ( layerName.isEmpty() || !zip.readPlain( layerName, bytes ) )
	{
		error = QStringLiteral( "%1 is not a scene layer package: it has no 3dSceneLayer.json." ).arg( QFileInfo( path ).fileName() );
		return false;
	}
	const QJsonObject layer = QJsonDocument::fromJson( bytes ).object();
	info.layerType = layer.value( "layerType" ).toString();
	const bool objects = info.layerType.compare( QLatin1String( "3DObject" ), Qt::CaseInsensitive ) == 0;
	if ( !objects && info.layerType.compare( QLatin1String( "IntegratedMesh" ), Qt::CaseInsensitive ) != 0 )
	{
		error = QStringLiteral( "%1 holds a %2 layer, not 3D models." ).arg( QFileInfo( path ).fileName(), info.layerType );
		return false;
	}
	mesh.integrated  = !objects;
	mesh.name        = layer.value( "name" ).toString();
	mesh.description = layer.value( "description" ).toString();
	const QJsonObject sr = layer.value( "spatialReference" ).toObject();
	mesh.wkid = sr.value( "latestWkid" ).toInt( sr.value( "wkid" ).toInt( 0 ) );
	if ( mesh.wkid == 4979 ) mesh.wkid = 4326;
	mesh.wkt     = sr.value( "wkt" ).toString();
	info.version = layer.value( "store" ).toObject().value( "version" ).toString();
	const bool global = IsGlobal( mesh.wkid );
	const QJsonArray geometryDefinitions = layer.value( "geometryDefinitions" ).toArray();
	const QJsonArray materialDefinitions = layer.value( "materialDefinitions" ).toArray();
	const QJsonArray textureSets         = layer.value( "textureSetDefinitions" ).toArray();
	if ( geometryDefinitions.isEmpty() )
	{
		error = QStringLiteral( "%1 is an I3S %2 package without node pages (before 1.7): it cannot be read here." ).arg( QFileInfo( path ).fileName(), info.version );
		return false;
	}
	// the models' names: the first string field called name (else none)
	QString nameKey;
	for ( const QJsonValue& v : layer.value( "attributeStorageInfo" ).toArray() )
	{
		const QJsonObject a = v.toObject();
		if ( a.value( "attributeValues" ).toObject().value( "valueType" ).toString() == QLatin1String( "String" ) && a.value( "name" ).toString().contains( QLatin1String( "name" ), Qt::CaseInsensitive ) )
		{
			nameKey = a.value( "key" ).toString();
			break;
		}
	}

	// ---- the node pages: the nodes with a mesh and no children ----
	std::vector<QJsonObject> leaves;
	for ( int p = 0;; ++p )
	{
		const QString name = zip.findAny( QStringLiteral( "nodepages/%1.json" ).arg( p ), { QStringLiteral( ".gz" ), QString() } );
		if ( name.isEmpty() || !zip.readPlain( name, bytes ) ) break;
		for ( const QJsonValue& v : QJsonDocument::fromJson( bytes ).object().value( "nodes" ).toArray() )
		{
			const QJsonObject node = v.toObject();
			++info.nodes;
			if ( node.contains( "mesh" ) && node.value( "children" ).toArray().isEmpty() ) leaves.push_back( node );
		}
	}
	if ( info.nodes == 0 )
	{
		error = QStringLiteral( "%1 has no node pages (an I3S version before 1.7): it cannot be read here." ).arg( QFileInfo( path ).fileName() );
		return false;
	}

	std::map<uint64_t, size_t> featureOf; // (feature id -> model)
	std::map<QByteArray, int> imageOf;    // (a picture's MD5 -> its index)
	size_t skipped = 0;
	// the same corner in several nodes (decoded from different box centres, a few float steps apart): welded within 4
	// float steps of the biggest node's size - 0.1 micrometre in a model a metre wide (a Tripo model has corners a few
	// micrometres apart: a fixed 0.1 mm merged some), 0.02 mm in a city's 100 m tiles - looking in the grid cells round it
	double biggest = 0.0, latitude = 0.0;
	for ( const QJsonObject& node : leaves )
	{
		const QJsonObject obb = node.value( "obb" ).toObject();
		for ( const QJsonValue& h : obb.value( "halfSize" ).toArray() ) biggest = std::max( biggest, h.toDouble() );
		latitude = obb.value( "center" ).toArray().at( 1 ).toDouble();
	}
	const double floatSteps = 4.0 * 1.1920929e-7;
	const double perDegree  = 111319.49079327357 * std::max( 0.01, std::cos( latitude * kDeg ) );
	const double tolXY = std::max( global ? 1e-13 : 1e-9, floatSteps * ( global ? biggest / perDegree : biggest ) );
	const double tolZ  = std::max( 1e-9, floatSteps * biggest );
	std::vector<std::unordered_map<uint64_t, std::vector<unsigned>>> grids;
	std::vector<std::vector<size_t>> nodeOfVertex; // (in a node the same corner is the same bits: welded only with other nodes')
	size_t currentNode = 0;
	auto cellKey = []( int64_t x, int64_t y, int64_t z )
	{
		uint64_t h = static_cast<uint64_t>( x ) * 0x9E3779B97F4A7C15ull;
		h ^= static_cast<uint64_t>( y ) * 0xC2B2AE3D27D4EB4Full + ( h << 6 ) + ( h >> 2 );
		h ^= static_cast<uint64_t>( z ) * 0x165667B19E3779F9ull + ( h << 6 ) + ( h >> 2 );
		return h;
	};
	auto weld = [&]( size_t feature, const std::array<double, 3>& p ) -> unsigned
	{
		MeshFeature& f = mesh.features[feature];
		auto& grid = grids[feature];
		const int64_t cx = static_cast<int64_t>( std::floor( p[0] / tolXY ) ), cy = static_cast<int64_t>( std::floor( p[1] / tolXY ) ),
		              cz = static_cast<int64_t>( std::floor( p[2] / tolZ ) );
		for ( int64_t dx = -1; dx <= 1; ++dx )
			for ( int64_t dy = -1; dy <= 1; ++dy )
				for ( int64_t dz = -1; dz <= 1; ++dz )
				{
					const auto it = grid.find( cellKey( cx + dx, cy + dy, cz + dz ) );
					if ( it == grid.end() ) continue;
					for ( unsigned i : it->second )
					{
						if ( nodeOfVertex[feature][i] == currentNode ) continue;
						const auto& q = f.vertices[i];
						if ( std::abs( q[0] - p[0] ) <= tolXY && std::abs( q[1] - p[1] ) <= tolXY && std::abs( q[2] - p[2] ) <= tolZ ) return i;
					}
				}
		f.vertices.push_back( p );
		nodeOfVertex[feature].push_back( currentNode );
		const unsigned i = static_cast<unsigned>( f.vertices.size() - 1 );
		grid[cellKey( cx, cy, cz )].push_back( i );
		return i;
	};
	for ( size_t k = 0; k < leaves.size(); ++k )
	{
		const QJsonObject& node = leaves[k];
		currentNode = k;
		const QJsonObject m     = node.value( "mesh" ).toObject();
		const QJsonObject geo   = m.value( "geometry" ).toObject();
		const int definition    = geo.value( "definition" ).toInt( 0 );
		const int resource      = geo.value( "resource" ).toInt( node.value( "index" ).toInt() );
		const QJsonObject buffer = geometryDefinitions.at( std::clamp( definition, 0, static_cast<int>( geometryDefinitions.size() ) - 1 ) )
		                               .toObject().value( "geometryBuffers" ).toArray().at( 0 ).toObject();
		const QString file = zip.findAny( QStringLiteral( "nodes/%1/geometries/0" ).arg( resource ), { QStringLiteral( ".bin.gz" ), QStringLiteral( ".bin" ) } );
		if ( file.isEmpty() || !zip.readPlain( file, bytes ) || buffer.contains( "compressedAttributes" ) ) { ++skipped; continue; }
		const int offset = buffer.value( "offset" ).toInt( 0 );
		uint32_t vc = static_cast<uint32_t>( geo.value( "vertexCount" ).toDouble( 0 ) ), fc = static_cast<uint32_t>( geo.value( "featureCount" ).toDouble( 0 ) );
		if ( offset >= 8 && bytes.size() >= 8 )
		{
			vc = get32( bytes.constData() );
			fc = get32( bytes.constData() + 4 );
		}
		// the attributes present, in I3S's fixed order
		size_t at = static_cast<size_t>( offset );
		auto span = [&]( const char* key, size_t bytesEach, size_t count ) -> int64_t
		{
			if ( !buffer.contains( key ) ) return -1;
			const int components = buffer.value( key ).toObject().value( "component" ).toInt( 1 );
			const int64_t start = static_cast<int64_t>( at );
			at += bytesEach * static_cast<size_t>( components ) * count;
			return start;
		};
		const int64_t posAt = span( "position", 4, vc );
		span( "normal", 4, vc );
		const int64_t uvAt = span( "uv0", 4, vc );
		span( "uv1", 4, vc );
		const int colourComponents = buffer.value( "color" ).toObject().value( "component" ).toInt( 4 );
		span( "color", 1, vc );
		span( "uvRegion", 2, vc );
		const int64_t idAt    = span( "featureId", 8, fc );
		const int64_t rangeAt = span( "faceRange", 4, fc );
		( void )colourComponents;
		if ( posAt < 0 || at > static_cast<size_t>( bytes.size() ) || vc % 3 != 0 ) { ++skipped; continue; }
		const QJsonArray centreJson = node.value( "obb" ).toObject().value( "center" ).toArray();
		const double c[3] = { centreJson.at( 0 ).toDouble(), centreJson.at( 1 ).toDouble(), centreJson.at( 2 ).toDouble() };
		const char* data = bytes.constData();
		auto floatAt = [&]( int64_t base, size_t i ) { float f; std::memcpy( &f, data + base + 4 * i, 4 ); return f; };

		// its picture
		int image = -1;
		const QJsonObject material = m.value( "material" ).toObject();
		const QJsonObject md = materialDefinitions.at( material.value( "definition" ).toInt( 0 ) ).toObject();
		const QJsonObject base = md.value( "pbrMetallicRoughness" ).toObject().value( "baseColorTexture" ).toObject();
		if ( uvAt >= 0 && !base.isEmpty() )
		{
			const QJsonArray formats = textureSets.at( base.value( "textureSetDefinitionId" ).toInt( 0 ) ).toObject().value( "formats" ).toArray();
			const int textureResource = material.value( "resource" ).toInt( resource );
			for ( const QJsonValue& fv : formats )
			{
				const QString format = fv.toObject().value( "format" ).toString();
				if ( format != QLatin1String( "jpg" ) && format != QLatin1String( "png" ) ) continue;
				const QString name = zip.findAny( QStringLiteral( "nodes/%1/textures/%2" ).arg( textureResource ).arg( fv.toObject().value( "name" ).toString() ),
				                                  { QStringLiteral( "." ) + format, QStringLiteral( ".jpeg" ), QStringLiteral( ".bin" ), QString() } );
				QByteArray picture;
				if ( name.isEmpty() || !zip.readPlain( name, picture ) || picture.isEmpty() ) continue;
				const QByteArray md5 = QCryptographicHash::hash( picture, QCryptographicHash::Md5 );
				auto known = imageOf.find( md5 );
				if ( known == imageOf.end() )
				{
					mesh.images.push_back( picture );
					known = imageOf.emplace( md5, static_cast<int>( mesh.images.size() ) - 1 ).first;
				}
				image = known->second;
				break;
			}
		}

		// its models' names
		std::vector<QString> names;
		if ( objects && !nameKey.isEmpty() )
		{
			const int attributeResource = m.value( "attribute" ).toObject().value( "resource" ).toInt( resource );
			const QString name = zip.findAny( QStringLiteral( "nodes/%1/attributes/%2/0" ).arg( attributeResource ).arg( nameKey ), { QStringLiteral( ".bin.gz" ), QStringLiteral( ".bin" ) } );
			QByteArray text;
			if ( !name.isEmpty() && zip.readPlain( name, text ) && text.size() >= 8 )
			{
				const uint32_t n = get32( text.constData() );
				size_t p = 8 + 4 * static_cast<size_t>( n );
				for ( uint32_t j = 0; j < n && 8 + 4 * j + 4 <= static_cast<size_t>( text.size() ); ++j )
				{
					const uint32_t len = get32( text.constData() + 8 + 4 * j );
					if ( p + len > static_cast<size_t>( text.size() ) ) break;
					QByteArray s = text.mid( static_cast<int>( p ), static_cast<int>( len ) );
					while ( s.endsWith( '\0' ) ) s.chop( 1 );
					names.push_back( QString::fromUtf8( s ) );
					p += len;
				}
			}
		}

		// the triangles of each of its models (an integrated mesh: one)
		const uint32_t nt = vc / 3;
		std::vector<std::pair<uint64_t, std::pair<uint32_t, uint32_t>>> ranges;
		if ( objects && idAt >= 0 && rangeAt >= 0 && fc > 0 )
			for ( uint32_t j = 0; j < fc; ++j )
				ranges.push_back( { get64( data + idAt + 8 * j ), { get32( data + rangeAt + 8 * j ), get32( data + rangeAt + 8 * j + 4 ) } } );
		if ( ranges.empty() ) ranges.push_back( { 0, { 0, nt - 1 } } );
		for ( size_t r = 0; r < ranges.size(); ++r )
		{
			const uint64_t fid = objects ? ranges[r].first : 0;
			auto known = featureOf.find( fid );
			if ( known == featureOf.end() )
			{
				MeshFeature f;
				f.name = objects ? ( r < names.size() && !names[r].isEmpty() ? names[r] : QStringLiteral( "Feature %1" ).arg( fid ) )
				                 : ( mesh.name.isEmpty() ? QFileInfo( path ).completeBaseName() : mesh.name );
				mesh.features.push_back( std::move( f ) );
				grids.emplace_back();
				nodeOfVertex.emplace_back();
				known = featureOf.emplace( fid, mesh.features.size() - 1 ).first;
			}
			MeshFeature& f = mesh.features[known->second];
			std::map<std::array<uint32_t, 3>, unsigned> vertexOf; // (the same corner in this node: one vertex)
			const uint32_t from = ranges[r].second.first, to = std::min( ranges[r].second.second, nt - 1 );
			for ( uint32_t t = from; t <= to && t < nt; ++t )
			{
				std::array<unsigned, 3> tri{};
				for ( int k2 = 0; k2 < 3; ++k2 )
				{
					const size_t i = 3 * static_cast<size_t>( t ) + k2;
					std::array<uint32_t, 3> bits;
					std::memcpy( bits.data(), data + posAt + 12 * i, 12 );
					auto v = vertexOf.find( bits );
					if ( v == vertexOf.end() )
					{
						const double p[3] = { floatAt( posAt, 3 * i ), floatAt( posAt, 3 * i + 1 ), floatAt( posAt, 3 * i + 2 ) };
						v = vertexOf.emplace( bits, weld( known->second, { c[0] + p[0], c[1] + p[1], c[2] + p[2] } ) ).first;
					}
					tri[k2] = v->second;
					if ( image >= 0 ) f.uv.push_back( { floatAt( uvAt, 2 * i ), 1.0f - floatAt( uvAt, 2 * i + 1 ) } );
					else f.uv.push_back( { 0.0f, 0.0f } );
				}
				f.triangles.push_back( tri );
				f.texture.push_back( image );
			}
		}
		++info.leaves;
		if ( ( k % 8 ) == 0 && !say( static_cast<int>( 95 * ( k + 1 ) / leaves.size() ), QStringLiteral( "Reading tile %1 of %2" ).arg( k + 1 ).arg( leaves.size() ) ) )
		{
			error = QStringLiteral( "Opening cancelled." );
			return false;
		}
	}
	( void )global;
	// (a model without any picture: no corner places)
	for ( MeshFeature& f : mesh.features )
		if ( std::all_of( f.texture.begin(), f.texture.end(), []( int t ) { return t < 0; } ) )
		{
			f.uv.clear();
			f.texture.clear();
		}
	if ( mesh.features.empty() )
	{
		error = QStringLiteral( "No models could be read from %1 (its tiles are Draco-compressed only, or damaged)." ).arg( QFileInfo( path ).fileName() );
		return false;
	}
	if ( skipped ) info.attributes << QStringLiteral( "(%1 tiles could not be read)" ).arg( skipped );
	return true;
}

// ----------------------------------------------------------------------------------------------------------------
// UTM (the reader's fallback without GDAL): Krüger's series, as in the EPSG guidance note 7-2
// ----------------------------------------------------------------------------------------------------------------

void Slpk::LonLatToUtm( std::vector<double>& x, std::vector<double>& y, int zone, bool south )
{
	const double n  = kF / ( 2.0 - kF );
	const double A  = kA / ( 1.0 + n ) * ( 1.0 + n * n / 4.0 + n * n * n * n / 64.0 );
	const double a1 = n / 2.0 - 2.0 * n * n / 3.0 + 5.0 * n * n * n / 16.0 + 41.0 * n * n * n * n / 180.0;
	const double a2 = 13.0 * n * n / 48.0 - 3.0 * n * n * n / 5.0 + 557.0 * n * n * n * n / 1440.0;
	const double a3 = 61.0 * n * n * n / 240.0 - 103.0 * n * n * n * n / 140.0;
	const double a4 = 49561.0 * n * n * n * n / 161280.0;
	const double e  = std::sqrt( kE2 );
	const double k0 = 0.9996;
	const double lon0 = ( zone * 6.0 - 183.0 ) * kDeg;
	for ( size_t i = 0; i < x.size() && i < y.size(); ++i )
	{
		const double phi = y[i] * kDeg, dl = x[i] * kDeg - lon0;
		const double s = std::sin( phi );
		const double t = std::sinh( std::atanh( s ) - e * std::atanh( e * s ) );
		const double xi = std::atan2( t, std::cos( dl ) );
		const double eta = std::atanh( std::sin( dl ) / std::sqrt( 1.0 + t * t ) );
		double E = eta, N = xi;
		const double alpha[4] = { a1, a2, a3, a4 };
		for ( int j = 1; j <= 4; ++j )
		{
			E += alpha[j - 1] * std::cos( 2.0 * j * xi ) * std::sinh( 2.0 * j * eta );
			N += alpha[j - 1] * std::sin( 2.0 * j * xi ) * std::cosh( 2.0 * j * eta );
		}
		x[i] = 500000.0 + k0 * A * E;
		y[i] = ( south ? 10000000.0 : 0.0 ) + k0 * A * N;
	}
}
