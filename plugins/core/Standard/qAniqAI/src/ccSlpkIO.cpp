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

#include <QCryptographicHash>
#include <QDateTime>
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
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <numeric>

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
	for ( size_t i = 0; i < n; ++i )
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
	std::vector<uint32_t> lepccOrder;
	std::vector<uint8_t>  rgb;
	std::vector<uint16_t> intensity;
	std::vector<uint8_t>  classes;
	for ( size_t k = 0; k < nodes.size(); ++k )
	{
		Node& node = nodes[k];
		const uint32_t* points = node.leaf() ? order.data() + node.begin : node.own.data();
		const size_t    count  = node.leaf() ? node.end - node.begin : node.own.size();
		if ( node.leaf() ) ++leaves;
		const QString dir = QStringLiteral( "nodes/%1/" ).arg( k );
		QByteArray blob;
		if ( !lepccXyz( cloud.xyz, points, count, errXY, errZ, blob, lepccOrder ) )
			return fail( QStringLiteral( "The points of tile %1 could not be compressed (LEPCC)." ).arg( k ) );
		zip.add( dir + QStringLiteral( "geometries/0.bin.pccxyz" ), blob );
		// (the attributes in the order LEPCC put the points in)
		if ( hasIntensity )
		{
			intensity.resize( count );
			for ( size_t j = 0; j < count; ++j ) intensity[j] = cloud.intensity[points[lepccOrder[j]]];
			if ( !lepccIntensity( intensity, blob ) ) return fail( QStringLiteral( "The intensity of tile %1 could not be compressed." ).arg( k ) );
			zip.add( dir + QStringLiteral( "attributes/2.bin.pccint" ), blob );
		}
		if ( hasRgb )
		{
			rgb.resize( 3 * count );
			for ( size_t j = 0; j < count; ++j ) std::memcpy( &rgb[3 * j], &cloud.rgb[3 * static_cast<size_t>( points[lepccOrder[j]] )], 3 );
			if ( !lepccRgb( rgb, blob ) ) return fail( QStringLiteral( "The colours of tile %1 could not be compressed." ).arg( k ) );
			zip.add( dir + QStringLiteral( "attributes/4.bin.pccrgb" ), blob );
		}
		if ( hasClasses )
		{
			classes.resize( count );
			for ( size_t j = 0; j < count; ++j ) classes[j] = cloud.classes[points[lepccOrder[j]]];
			zip.add( dir + QStringLiteral( "attributes/8.bin.gz" ), gzip( QByteArray( reinterpret_cast<const char*>( classes.data() ), static_cast<int>( count ) ) ) );
		}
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
	layer["spatialReference"] = sr;
	QJsonObject heightModel;
	heightModel["heightModel"] = QStringLiteral( "gravity_related_height" );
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
