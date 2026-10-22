//##########################################################################
//#                                                                        #
//#                 LEICA CLOUD MAPPER - qAniqAI plugin                    #
//#                                                                        #
//#  Opening glTF 2.0 files (.gltf, binary .glb) in Leica.                 #
//#                                                                        #
//##########################################################################

#include "ccGltfIO.h"

#include <ccHObject.h>
#include <ccLog.h>
#include <ccMaterial.h>
#include <ccMaterialSet.h>
#include <ccMesh.h>
#include <ccPointCloud.h>
#include <ccPolyline.h>

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>

#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>

namespace
{
	using Mat4 = std::array<double, 16>; // column major, as glTF writes it

	Mat4 identity()
	{
		Mat4 m{};
		m[0] = m[5] = m[10] = m[15] = 1.0;
		return m;
	}

	Mat4 multiply( const Mat4& a, const Mat4& b )
	{
		Mat4 r{};
		for ( int col = 0; col < 4; ++col )
			for ( int row = 0; row < 4; ++row )
			{
				double s = 0.0;
				for ( int k = 0; k < 4; ++k ) s += a[k * 4 + row] * b[col * 4 + k];
				r[col * 4 + row] = s;
			}
		return r;
	}

	//! A node's own transform: its matrix, or its translation, rotation (quaternion x y z w) and scale
	Mat4 nodeMatrix( const QJsonObject& node )
	{
		if ( node.contains( "matrix" ) )
		{
			const QJsonArray a = node.value( "matrix" ).toArray();
			if ( a.size() == 16 )
			{
				Mat4 m{};
				for ( int i = 0; i < 16; ++i ) m[i] = a.at( i ).toDouble();
				return m;
			}
		}
		double t[3] = { 0, 0, 0 }, q[4] = { 0, 0, 0, 1 }, s[3] = { 1, 1, 1 };
		const QJsonArray ta = node.value( "translation" ).toArray(), qa = node.value( "rotation" ).toArray(), sa = node.value( "scale" ).toArray();
		if ( ta.size() == 3 ) for ( int i = 0; i < 3; ++i ) t[i] = ta.at( i ).toDouble();
		if ( qa.size() == 4 ) for ( int i = 0; i < 4; ++i ) q[i] = qa.at( i ).toDouble();
		if ( sa.size() == 3 ) for ( int i = 0; i < 3; ++i ) s[i] = sa.at( i ).toDouble();
		const double x = q[0], y = q[1], z = q[2], w = q[3];
		const double r[9] = { 1 - 2 * ( y * y + z * z ), 2 * ( x * y + z * w ), 2 * ( x * z - y * w ),   // first column
		                      2 * ( x * y - z * w ), 1 - 2 * ( x * x + z * z ), 2 * ( y * z + x * w ),   // second
		                      2 * ( x * z + y * w ), 2 * ( y * z - x * w ), 1 - 2 * ( x * x + y * y ) }; // third
		Mat4 m{};
		for ( int col = 0; col < 3; ++col )
			for ( int row = 0; row < 3; ++row ) m[col * 4 + row] = r[col * 3 + row] * s[col];
		m[12] = t[0];
		m[13] = t[1];
		m[14] = t[2];
		m[15] = 1.0;
		return m;
	}

	struct Gltf
	{
		QJsonObject             root;
		std::vector<QByteArray> buffers;
		QDir                    dir;
		QString                 error;

		QJsonObject at( const char* list, int i ) const { return root.value( list ).toArray().at( i ).toObject(); }

		//! A buffer's bytes: the GLB's own chunk, a data: URI or a file next to the .gltf
		bool loadBuffers( const QByteArray& glbChunk )
		{
			const QJsonArray list = root.value( "buffers" ).toArray();
			for ( int i = 0; i < list.size(); ++i )
			{
				const QJsonObject b = list.at( i ).toObject();
				QByteArray bytes;
				if ( !b.contains( "uri" ) ) bytes = glbChunk;
				else if ( !uriBytes( b.value( "uri" ).toString(), bytes ) ) return false;
				buffers.push_back( bytes );
			}
			return true;
		}

		bool uriBytes( const QString& uri, QByteArray& out )
		{
			if ( uri.startsWith( "data:" ) )
			{
				const int comma = uri.indexOf( ',' );
				out = QByteArray::fromBase64( uri.mid( comma + 1 ).toLatin1() );
				return comma > 0;
			}
			QFile f( dir.filePath( QUrl::fromPercentEncoding( uri.toUtf8() ) ) );
			if ( !f.open( QIODevice::ReadOnly ) )
			{
				error = QStringLiteral( "The file \"%1\" that the glTF points to is missing (keep it in the same folder as the .gltf)." ).arg( uri );
				return false;
			}
			out = f.readAll();
			return true;
		}

		//! A buffer view's bytes (and its stride, 0 = packed)
		const char* view( int index, qint64& length, int& stride ) const
		{
			const QJsonObject v = at( "bufferViews", index );
			const int b = v.value( "buffer" ).toInt( -1 );
			if ( b < 0 || b >= static_cast<int>( buffers.size() ) ) return nullptr;
			const qint64 offset = static_cast<qint64>( v.value( "byteOffset" ).toDouble( 0 ) );
			length = static_cast<qint64>( v.value( "byteLength" ).toDouble( 0 ) );
			stride = v.value( "byteStride" ).toInt( 0 );
			if ( offset < 0 || offset + length > buffers[b].size() ) return nullptr;
			return buffers[b].constData() + offset;
		}

		//! An accessor's values, 'components' per element (SCALAR 1, VEC2 2...), integers turned to their value (or to
		//! 0..1 / -1..1 when normalized)
		bool accessor( int index, std::vector<double>& out, int& components ) const
		{
			const QJsonObject a = at( "accessors", index );
			const QString type = a.value( "type" ).toString();
			components = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : type == "MAT4" ? 16 : 0;
			const int ct = a.value( "componentType" ).toInt();
			const int size = ( ct == 5120 || ct == 5121 ) ? 1 : ( ct == 5122 || ct == 5123 ) ? 2 : ( ct == 5125 || ct == 5126 ) ? 4 : 0;
			const qint64 count = static_cast<qint64>( a.value( "count" ).toDouble( 0 ) );
			if ( components == 0 || size == 0 || count <= 0 ) return false;
			out.assign( static_cast<size_t>( count ) * components, 0.0 );
			if ( !a.contains( "bufferView" ) ) return true; // (all zeros; sparse values are not read)
			qint64 length = 0;
			int stride = 0;
			const char* data = view( a.value( "bufferView" ).toInt(), length, stride );
			if ( !data ) return false;
			const qint64 offset = static_cast<qint64>( a.value( "byteOffset" ).toDouble( 0 ) );
			const qint64 element = static_cast<qint64>( size ) * components;
			if ( stride <= 0 ) stride = static_cast<int>( element );
			if ( offset + ( count - 1 ) * stride + element > length ) return false;
			const bool normalized = a.value( "normalized" ).toBool( false );
			for ( qint64 i = 0; i < count; ++i )
			{
				const char* p = data + offset + i * stride;
				for ( int c = 0; c < components; ++c, p += size )
				{
					double v = 0.0;
					switch ( ct )
					{
						case 5120: { qint8 x; std::memcpy( &x, p, 1 ); v = normalized ? std::max( x / 127.0, -1.0 ) : x; break; }
						case 5121: { quint8 x; std::memcpy( &x, p, 1 ); v = normalized ? x / 255.0 : x; break; }
						case 5122: { qint16 x; std::memcpy( &x, p, 2 ); v = normalized ? std::max( x / 32767.0, -1.0 ) : x; break; }
						case 5123: { quint16 x; std::memcpy( &x, p, 2 ); v = normalized ? x / 65535.0 : x; break; }
						case 5125: { quint32 x; std::memcpy( &x, p, 4 ); v = x; break; }
						default: { float x; std::memcpy( &x, p, 4 ); v = x; break; }
					}
					out[static_cast<size_t>( i ) * components + c] = v;
				}
			}
			return true;
		}

		//! A texture's picture (embedded or a file)
		QImage texture( int index )
		{
			const QJsonObject t = at( "textures", index );
			const int source = t.value( "source" ).toInt( -1 );
			if ( source < 0 ) return QImage();
			const QJsonObject img = at( "images", source );
			QByteArray bytes;
			if ( img.contains( "bufferView" ) )
			{
				qint64 length = 0;
				int stride = 0;
				const char* data = view( img.value( "bufferView" ).toInt(), length, stride );
				if ( data ) bytes = QByteArray( data, static_cast<int>( length ) );
			}
			else if ( img.contains( "uri" ) )
			{
				QString keep = error;
				if ( !uriBytes( img.value( "uri" ).toString(), bytes ) ) error = keep; // (a missing picture: the model without it)
			}
			return bytes.isEmpty() ? QImage() : QImage::fromData( bytes );
		}
	};
}

GltfFilter::GltfFilter()
	: FileIOFilter( { "_glTF Filter",
	                  DEFAULT_PRIORITY,
	                  QStringList{ "glb", "gltf" },
	                  "glb",
	                  QStringList{ "glTF 2.0 (*.glb *.gltf)" },
	                  QStringList(),
	                  Import } )
{
}

CC_FILE_ERROR GltfFilter::loadFile( const QString& filename, ccHObject& container, LoadParameters& parameters )
{
	QFile file( filename );
	if ( !file.open( QIODevice::ReadOnly ) ) return CC_FERR_READING;
	const QByteArray all = file.readAll();
	file.close();

	Gltf g;
	g.dir = QFileInfo( filename ).absoluteDir();
	QByteArray json, glbChunk;
	if ( all.size() >= 12 && all.startsWith( "glTF" ) )
	{
		// binary: a 12 byte header, then chunks (JSON first, then the binary buffer)
		qint64 pos = 12;
		while ( pos + 8 <= all.size() )
		{
			quint32 length = 0, type = 0;
			std::memcpy( &length, all.constData() + pos, 4 );
			std::memcpy( &type, all.constData() + pos + 4, 4 );
			if ( pos + 8 + length > static_cast<quint64>( all.size() ) ) break;
			if ( type == 0x4E4F534Au ) json = all.mid( pos + 8, length );           // "JSON"
			else if ( type == 0x004E4942u ) glbChunk = all.mid( pos + 8, length );  // "BIN\0"
			pos += 8 + length;
		}
	}
	else
	{
		json = all;
	}
	QJsonParseError parseError;
	const QJsonDocument doc = QJsonDocument::fromJson( json, &parseError );
	if ( !doc.isObject() )
	{
		ccLog::Error( QStringLiteral( "[glTF] %1 is not a glTF 2.0 file (%2)." ).arg( QFileInfo( filename ).fileName(), parseError.errorString() ) );
		return CC_FERR_MALFORMED_FILE;
	}
	g.root = doc.object();
	if ( !g.root.value( "asset" ).toObject().value( "version" ).toString().startsWith( "2" ) )
	{
		ccLog::Error( "[glTF] Only glTF 2.0 files can be opened (this one is an older version)." );
		return CC_FERR_WRONG_FILE_TYPE;
	}
	for ( const QJsonValue& v : g.root.value( "extensionsRequired" ).toArray() )
	{
		const QString ext = v.toString();
		if ( ext == "KHR_draco_mesh_compression" || ext.contains( "meshopt" ) || ext == "KHR_texture_basisu" )
		{
			ccLog::Error( QStringLiteral( "[glTF] %1 is compressed (%2), which Leica cannot read yet: export it again without compression "
			                              "(in Blender: untick Compression; in other programs: no Draco / meshopt)." )
			                  .arg( QFileInfo( filename ).fileName(), ext ) );
			return CC_FERR_NOT_IMPLEMENTED;
		}
	}
	if ( !g.loadBuffers( glbChunk ) )
	{
		ccLog::Error( QStringLiteral( "[glTF] %1" ).arg( g.error ) );
		return CC_FERR_READING;
	}

	// a GLB of Leica Cloud Mapper: its real coordinates (east, north, height) are the offset plus each point
	CCVector3d offset( 0, 0, 0 );
	{
		const QJsonArray o = g.root.value( "asset" ).toObject().value( "extras" ).toObject().value( "offset_xyz" ).toArray();
		if ( o.size() == 3 ) offset = CCVector3d( o.at( 0 ).toDouble(), o.at( 1 ).toDouble(), o.at( 2 ).toDouble() );
	}
	// glTF is Y up: x east, y up, z south -> x east, y north, z up
	auto toLeica = [&]( double x, double y, double z ) { return CCVector3d( x + offset.x, -z + offset.y, y + offset.z ); };

	ccHObject* group = new ccHObject( QFileInfo( filename ).completeBaseName() );
	CCVector3d shift( 0, 0, 0 );
	bool shiftChecked = false, keepShift = false;
	size_t meshes = 0, triangles = 0, points = 0, lines = 0;
	static int s_texture = 0;

	// ---- one primitive (a part of a mesh with one material) ----
	auto primitive = [&]( const QJsonObject& prim, const Mat4& m, const QString& name, ccHObject* parent ) -> bool
	{
		const QJsonObject attributes = prim.value( "attributes" ).toObject();
		if ( !attributes.contains( "POSITION" ) ) return true;
		std::vector<double> pos;
		int pc = 0;
		if ( !g.accessor( attributes.value( "POSITION" ).toInt(), pos, pc ) || pc != 3 ) return false;
		const size_t nv = pos.size() / 3;
		// the points where they belong: the node's transform, then Z up and the real coordinates
		std::vector<CCVector3d> world( nv );
		for ( size_t i = 0; i < nv; ++i )
		{
			const double x = pos[3 * i], y = pos[3 * i + 1], z = pos[3 * i + 2];
			const double wx = m[0] * x + m[4] * y + m[8] * z + m[12];
			const double wy = m[1] * x + m[5] * y + m[9] * z + m[13];
			const double wz = m[2] * x + m[6] * y + m[10] * z + m[14];
			world[i] = toLeica( wx, wy, wz );
		}
		if ( !shiftChecked && nv > 0 )
		{
			shiftChecked = true;
			if ( FileIOFilter::HandleGlobalShift( world[0], shift, keepShift, parameters ) )
				ccLog::Warning( QStringLiteral( "[glTF] Large coordinates: shifted by (%1; %2; %3)" ).arg( shift.x, 0, 'f', 2 ).arg( shift.y, 0, 'f', 2 ).arg( shift.z, 0, 'f', 2 ) );
		}
		ccPointCloud* vertices = new ccPointCloud( "vertices" );
		if ( !vertices->reserve( static_cast<unsigned>( nv ) ) )
		{
			delete vertices;
			return false;
		}
		for ( const CCVector3d& p : world ) vertices->addPoint( ( p + shift ).toPC() );
		if ( keepShift ) vertices->setGlobalShift( shift );

		// colours: the vertices' own, else the material's base colour
		const QJsonObject material = prim.contains( "material" ) ? g.at( "materials", prim.value( "material" ).toInt() ) : QJsonObject();
		const QJsonObject pbr = material.value( "pbrMetallicRoughness" ).toObject();
		std::vector<double> col;
		int cc = 0;
		if ( attributes.contains( "COLOR_0" ) && g.accessor( attributes.value( "COLOR_0" ).toInt(), col, cc ) && ( cc == 3 || cc == 4 ) && col.size() / cc == nv )
		{
			const bool floats = g.at( "accessors", attributes.value( "COLOR_0" ).toInt() ).value( "componentType" ).toInt() == 5126
			                    || g.at( "accessors", attributes.value( "COLOR_0" ).toInt() ).value( "normalized" ).toBool( false );
			if ( vertices->reserveTheRGBTable() )
			{
				for ( size_t i = 0; i < nv; ++i )
				{
					auto c8 = [&]( double v ) { return static_cast<ColorCompType>( std::max( 0.0, std::min( 255.0, floats ? v * 255.0 + 0.5 : v ) ) ); };
					vertices->addColor( ccColor::Rgb( c8( col[cc * i] ), c8( col[cc * i + 1] ), c8( col[cc * i + 2] ) ) );
				}
				vertices->showColors( true );
			}
		}
		else if ( pbr.contains( "baseColorFactor" ) && !pbr.contains( "baseColorTexture" ) )
		{
			const QJsonArray f = pbr.value( "baseColorFactor" ).toArray();
			if ( f.size() >= 3 && vertices->reserveTheRGBTable() )
			{
				// (glTF colours are linear: back to the screen's colours)
				auto c8 = [&]( int k ) { return static_cast<ColorCompType>( std::max( 0.0, std::min( 255.0, std::pow( f.at( k ).toDouble(), 1.0 / 2.2 ) * 255.0 + 0.5 ) ) ); };
				vertices->setColor( ccColor::Rgba( c8( 0 ), c8( 1 ), c8( 2 ), 255 ) );
				vertices->showColors( true );
			}
		}

		const int mode = prim.value( "mode" ).toInt( 4 );
		std::vector<double> idx;
		int ic = 0;
		std::vector<unsigned> order;
		if ( prim.contains( "indices" ) )
		{
			if ( !g.accessor( prim.value( "indices" ).toInt(), idx, ic ) || ic != 1 ) { delete vertices; return false; }
			order.reserve( idx.size() );
			for ( double v : idx ) order.push_back( static_cast<unsigned>( v ) );
		}
		else
		{
			order.resize( nv );
			for ( size_t i = 0; i < nv; ++i ) order[i] = static_cast<unsigned>( i );
		}
		for ( unsigned v : order )
		{
			if ( v >= nv ) { delete vertices; g.error = "an index past the last point"; return false; }
		}

		if ( mode == 0 )
		{
			// points: the cloud itself
			vertices->setName( name );
			parent->addChild( vertices );
			points += nv;
			return true;
		}
		if ( mode == 1 || mode == 2 || mode == 3 )
		{
			// lines: a strip or a loop as one polyline; separate segments each their own (a few thousand at most)
			std::vector<std::vector<unsigned>> runs;
			if ( mode == 1 )
			{
				for ( size_t i = 0; i + 1 < order.size() && runs.size() < 5000; i += 2 ) runs.push_back( { order[i], order[i + 1] } );
			}
			else
			{
				runs.push_back( order );
			}
			vertices->setEnabled( false );
			parent->addChild( vertices );
			for ( const std::vector<unsigned>& run : runs )
			{
				ccPolyline* line = new ccPolyline( vertices );
				if ( !line->reserve( static_cast<unsigned>( run.size() ) ) ) { delete line; continue; }
				for ( unsigned v : run ) line->addPointIndex( v );
				line->setClosed( mode == 2 );
				line->setName( name );
				if ( keepShift ) line->setGlobalShift( shift );
				vertices->addChild( line );
				++lines;
			}
			return true;
		}

		// triangles (a strip or a fan turned into triangles)
		std::vector<unsigned> tri;
		if ( mode == 4 ) tri = order;
		else if ( mode == 5 )
			for ( size_t i = 0; i + 2 < order.size(); ++i )
			{
				if ( i % 2 == 0 ) tri.insert( tri.end(), { order[i], order[i + 1], order[i + 2] } );
				else tri.insert( tri.end(), { order[i + 1], order[i], order[i + 2] } );
			}
		else if ( mode == 6 )
			for ( size_t i = 1; i + 1 < order.size(); ++i ) tri.insert( tri.end(), { order[0], order[i], order[i + 1] } );
		const size_t nt = tri.size() / 3;
		if ( nt == 0 ) { delete vertices; return true; }

		ccMesh* mesh = new ccMesh( vertices );
		mesh->addChild( vertices );
		vertices->setEnabled( false );
		if ( !mesh->reserve( static_cast<unsigned>( nt ) ) ) { delete mesh; return false; }
		for ( size_t t = 0; t < nt; ++t ) mesh->addTriangle( tri[3 * t], tri[3 * t + 1], tri[3 * t + 2] );
		mesh->setName( name );

		// normals: the file's (turned with the node and to Z up), else worked out
		std::vector<double> nrm;
		int nc = 0;
		if ( attributes.contains( "NORMAL" ) && g.accessor( attributes.value( "NORMAL" ).toInt(), nrm, nc ) && nc == 3 && nrm.size() / 3 == nv
		     && vertices->reserveTheNormsTable() )
		{
			for ( size_t i = 0; i < nv; ++i )
			{
				const double x = nrm[3 * i], y = nrm[3 * i + 1], z = nrm[3 * i + 2];
				double wx = m[0] * x + m[4] * y + m[8] * z, wy = m[1] * x + m[5] * y + m[9] * z, wz = m[2] * x + m[6] * y + m[10] * z;
				const double len = std::sqrt( wx * wx + wy * wy + wz * wz );
				if ( len > 0.0 ) { wx /= len; wy /= len; wz /= len; }
				vertices->addNorm( CCVector3( static_cast<PointCoordinateType>( wx ), static_cast<PointCoordinateType>( -wz ), static_cast<PointCoordinateType>( wy ) ) );
			}
			vertices->showNormals( true );
			mesh->showNormals( true );
		}
		else
		{
			mesh->computeNormals( true );
			mesh->showNormals( true );
		}
		mesh->showColors( vertices->hasColors() );

		// the texture: the material's base colour picture, its corners from TEXCOORD_n (glTF counts v down from the top)
		if ( pbr.contains( "baseColorTexture" ) )
		{
			const QJsonObject bt = pbr.value( "baseColorTexture" ).toObject();
			const QImage image = g.texture( bt.value( "index" ).toInt( -1 ) );
			const QString uvName = QStringLiteral( "TEXCOORD_%1" ).arg( bt.value( "texCoord" ).toInt( 0 ) );
			std::vector<double> uv;
			int uc = 0;
			if ( !image.isNull() && attributes.contains( uvName ) && g.accessor( attributes.value( uvName ).toInt(), uv, uc ) && uc == 2 && uv.size() / 2 == nv )
			{
				ccMaterial::Shared mat( new ccMaterial( material.value( "name" ).toString( QStringLiteral( "texture" ) ) ) );
				mat->setDiffuse( ccColor::Rgbaf( 1.0f, 1.0f, 1.0f, 1.0f ) );
				mat->setAmbient( ccColor::Rgbaf( 0.6f, 0.6f, 0.6f, 1.0f ) );
				// (a name of its own: CloudCompare keeps textures by name)
				mat->setTexture( image, QStringLiteral( "gltf_%1_%2_%3" ).arg( QFileInfo( filename ).completeBaseName() ).arg( QDateTime::currentMSecsSinceEpoch() ).arg( ++s_texture ), true );
				ccMaterialSet* set = new ccMaterialSet( QStringLiteral( "materials" ) );
				set->addMaterial( mat );
				TextureCoordsContainer* corners = new TextureCoordsContainer();
				if ( corners->reserveSafe( static_cast<unsigned>( nv ) ) && mesh->reservePerTriangleTexCoordIndexes() && mesh->reservePerTriangleMtlIndexes() )
				{
					for ( size_t i = 0; i < nv; ++i )
					{
						corners->addElement( TexCoords2D( static_cast<float>( uv[2 * i] ), static_cast<float>( 1.0 - uv[2 * i + 1] ) ) );
					}
					for ( size_t t = 0; t < nt; ++t )
					{
						mesh->addTriangleTexCoordIndexes( static_cast<int>( tri[3 * t] ), static_cast<int>( tri[3 * t + 1] ), static_cast<int>( tri[3 * t + 2] ) );
						mesh->addTriangleMtlIndex( 0 );
					}
					mesh->setMaterialSet( set );
					mesh->setTexCoordinatesTable( corners );
					mesh->showMaterials( true );
					mesh->showColors( false );
				}
				else
				{
					corners->release();
					set->release();
				}
			}
		}
		parent->addChild( mesh );
		++meshes;
		triangles += nt;
		return true;
	};

	// ---- the scene's nodes, each with its parents' transforms ----
	const QJsonArray scenes = g.root.value( "scenes" ).toArray();
	QJsonArray roots;
	if ( !scenes.isEmpty() )
	{
		roots = scenes.at( g.root.value( "scene" ).toInt( 0 ) ).toObject().value( "nodes" ).toArray();
	}
	else
	{
		// (no scene: every node no other node holds)
		const QJsonArray nodes = g.root.value( "nodes" ).toArray();
		std::vector<bool> child( static_cast<size_t>( nodes.size() ), false );
		for ( const QJsonValue& n : nodes )
			for ( const QJsonValue& c : n.toObject().value( "children" ).toArray() )
				if ( c.toInt() >= 0 && c.toInt() < nodes.size() ) child[static_cast<size_t>( c.toInt() )] = true;
		for ( int i = 0; i < nodes.size(); ++i ) if ( !child[static_cast<size_t>( i )] ) roots.append( i );
	}
	bool ok = true;
	int depthGuard = 0;
	std::function<void( int, const Mat4&, ccHObject* )> walk = [&]( int index, const Mat4& parentMatrix, ccHObject* parent )
	{
		if ( ++depthGuard > 100000 ) return;
		const QJsonObject node = g.at( "nodes", index );
		const Mat4 m = multiply( parentMatrix, nodeMatrix( node ) );
		ccHObject* here = parent;
		if ( node.contains( "mesh" ) )
		{
			const QJsonObject mesh = g.at( "meshes", node.value( "mesh" ).toInt() );
			const QString name = node.value( "name" ).toString( mesh.value( "name" ).toString( QStringLiteral( "mesh %1" ).arg( node.value( "mesh" ).toInt() ) ) );
			const QJsonArray prims = mesh.value( "primitives" ).toArray();
			ccHObject* holder = parent;
			if ( prims.size() > 1 )
			{
				holder = new ccHObject( name );
				parent->addChild( holder );
			}
			for ( int p = 0; p < prims.size(); ++p )
				if ( !primitive( prims.at( p ).toObject(), m, prims.size() > 1 ? QStringLiteral( "%1 - part %2" ).arg( name ).arg( p + 1 ) : name, holder ) ) ok = false;
		}
		for ( const QJsonValue& c : node.value( "children" ).toArray() ) walk( c.toInt(), m, here );
	};
	for ( const QJsonValue& r : roots ) walk( r.toInt(), identity(), group );

	if ( group->getChildrenNumber() == 0 )
	{
		delete group;
		ccLog::Error( QStringLiteral( "[glTF] %1 has no mesh, points or lines Leica can show%2." ).arg( QFileInfo( filename ).fileName(),
		                                                                                               g.error.isEmpty() ? QString() : QStringLiteral( " (%1)" ).arg( g.error ) ) );
		return CC_FERR_NO_LOAD;
	}
	if ( !ok ) ccLog::Warning( QStringLiteral( "[glTF] Some parts of %1 could not be read and were left out." ).arg( QFileInfo( filename ).fileName() ) );
	ccLog::Print( QStringLiteral( "[glTF] %1: %2 mesh part(s), %3 triangles%4%5" )
	                  .arg( QFileInfo( filename ).fileName() ).arg( meshes ).arg( triangles )
	                  .arg( points ? QStringLiteral( ", %1 points" ).arg( points ) : QString() )
	                  .arg( lines ? QStringLiteral( ", %1 lines" ).arg( lines ) : QString() ) );
	container.addChild( group );
	return CC_FERR_NO_ERROR;
}
