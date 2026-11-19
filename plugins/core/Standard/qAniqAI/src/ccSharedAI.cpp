//##########################################################################
//#  Leica Cloud Mapper AI - the shared AI folder (see ccSharedAI.h)        #
//##########################################################################

#include "ccSharedAI.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>

namespace SharedAI
{

// ---------------------------------------------------------------------------
// Leica's operations and the keys each reads (data/leica_jobs.tsv, made by docs/dev/tests/make_leica_jobs.py)
// ---------------------------------------------------------------------------
namespace
{
	struct LeicaOp
	{
		QString                     name;
		QHash<QString, QString>     keys;  // key -> bool, number, text, list, any
		QHash<QString, QStringList> items; // a list of objects: the keys of its items (build's parts: type, size, pos...)
	};

	const QHash<QString, LeicaOp>& leicaOps()
	{
		static const QHash<QString, LeicaOp> ops = []()
		{
			QHash<QString, LeicaOp> out;
			QFile file( QStringLiteral( ":/lcm_ai/leica_jobs.tsv" ) );
			if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) ) return out;
			for ( const QByteArray& raw : file.readAll().split( '\n' ) )
			{
				const QString line = QString::fromUtf8( raw );
				if ( line.trimmed().isEmpty() || line.startsWith( '#' ) ) continue;
				const QStringList c = line.split( '\t' );
				if ( c.size() < 3 ) continue;
#if !LCM_WITH_TRIPO
				if ( c[2].trimmed() == QLatin1String( "developer" ) ) continue; // (the user edition has no Tripo, no credits)
#endif
				LeicaOp op;
				op.name = c[0].trimmed();
				if ( c.size() > 3 )
					for ( const QString& kv : c[3].trimmed().split( ',', Qt::SkipEmptyParts ) )
					{
						const int at = kv.indexOf( ':' );
						QString type = at >= 0 ? kv.mid( at + 1 ) : QStringLiteral( "any" );
						const int open = type.indexOf( '[' );
						if ( open > 0 && type.endsWith( ']' ) )
						{
							op.items.insert( kv.left( at ), type.mid( open + 1, type.size() - open - 2 ).split( '|', Qt::SkipEmptyParts ) );
							type = type.left( open );
						}
						op.keys.insert( kv.left( at ), type );
					}
				out.insert( op.name, op );
				for ( const QString& a : c[1].split( ',', Qt::SkipEmptyParts ) ) out.insert( a.trimmed(), op );
			}
			return out;
		}();
		return ops;
	}

	//! "" when Leica's operation 'op' reads no key 'key', else its type
	QString leicaKeyType( const QString& op, const QString& key )
	{
		const auto it = leicaOps().find( op );
		return it == leicaOps().end() ? QString() : it->keys.value( key );
	}

	//! A list of objects Leica reads: the keys of its items (empty when not known)
	QStringList leicaItemKeys( const QString& op, const QString& key )
	{
		const auto it = leicaOps().find( op );
		return it == leicaOps().end() ? QStringList() : it->items.value( key );
	}

	// ---- RFC 4180 CSV (quotes, "" in quotes, commas and line breaks inside quotes; CRLF or LF) ----
	QList<QStringList> parseCsv( const QString& text )
	{
		QList<QStringList> rows;
		QStringList        row;
		QString            field;
		bool               quoted = false, any = false;
		for ( int i = 0; i < text.size(); ++i )
		{
			const QChar c = text[i];
			if ( quoted )
			{
				if ( c == '"' )
				{
					if ( i + 1 < text.size() && text[i + 1] == '"' ) { field += '"'; ++i; }
					else quoted = false;
				}
				else field += c;
				continue;
			}
			if ( c == '"' ) { quoted = true; any = true; }
			else if ( c == ',' ) { row << field; field.clear(); any = true; }
			else if ( c == '\r' ) continue;
			else if ( c == '\n' )
			{
				row << field;
				if ( any || !field.isEmpty() || row.size() > 1 ) rows << row;
				row.clear();
				field.clear();
				any = false;
			}
			else { field += c; any = true; }
		}
		if ( any || !field.isEmpty() || !row.isEmpty() )
		{
			row << field;
			rows << row;
		}
		return rows;
	}

	QString readText( const QString& dir, const QString& name, bool* ok )
	{
		QFile file( dir + QLatin1Char( '/' ) + name );
		*ok = file.open( QIODevice::ReadOnly );
		if ( !*ok ) return QString();
		QString text = QString::fromUtf8( file.readAll() );
		if ( text.startsWith( QChar( 0xFEFF ) ) ) text.remove( 0, 1 );
		return text;
	}

	QString jsonText( const QJsonValue& v )
	{
		if ( v.isBool() ) return v.toBool() ? QStringLiteral( "true" ) : QStringLiteral( "false" );
		if ( v.isDouble() ) return QString::number( v.toDouble(), 'g', 15 );
		if ( v.isString() ) return v.toString();
		if ( v.isArray() ) return QString::fromUtf8( QJsonDocument( v.toArray() ).toJson( QJsonDocument::Compact ) );
		if ( v.isObject() ) return QString::fromUtf8( QJsonDocument( v.toObject() ).toJson( QJsonDocument::Compact ) );
		return QString();
	}

	QString compact( const QJsonObject& o ) { return QString::fromUtf8( QJsonDocument( o ).toJson( QJsonDocument::Compact ) ); }
	QString compact( const QJsonArray& a ) { return QString::fromUtf8( QJsonDocument( a ).toJson( QJsonDocument::Compact ) ); }

	//! Two json values the same: numbers by value, text without case, lists item by item
	bool same( const QJsonValue& a, const QJsonValue& b )
	{
		if ( a.isDouble() && b.isDouble() ) return std::abs( a.toDouble() - b.toDouble() ) <= 1e-9 * std::max( 1.0, std::abs( a.toDouble() ) );
		if ( a.isString() && b.isString() ) return a.toString().compare( b.toString(), Qt::CaseInsensitive ) == 0;
		if ( a.isArray() && b.isArray() )
		{
			const QJsonArray x = a.toArray(), y = b.toArray();
			if ( x.size() != y.size() ) return false;
			for ( int i = 0; i < x.size(); ++i ) if ( !same( x[i], y[i] ) ) return false;
			return true;
		}
		if ( a.isObject() && b.isObject() )
		{
			const QJsonObject x = a.toObject(), y = b.toObject();
			if ( x.keys() != y.keys() ) return false;
			for ( const QString& k : x.keys() ) if ( !same( x[k], y[k] ) ) return false;
			return true;
		}
		// ("true" for true, "2" for 2: a cell's text against a json value)
		return jsonText( a ).compare( jsonText( b ), Qt::CaseInsensitive ) == 0 && !jsonText( a ).isEmpty();
	}

	//! A Leica cell: "name", "name{a:b,...}", "name (= note)" or both; or "-{a:-,...}" (VERSION 5): no Leica setting - the
	//! values in the map are what Leica does anyway (nothing is sent), any other value Leica can't
	struct Cell
	{
		bool                           ok = false;
		QString                        name, note;
		bool                           hasMap = false;
		QList<QPair<QString, QString>> map;
		bool                           none() const { return name == QLatin1String( "-" ); }
	};
	Cell parseCell( const QString& text )
	{
		static const QRegularExpression rx( QStringLiteral( "^([A-Za-z0-9_]+|-)(\\{([^{}]*)\\})?( \\(= (.*)\\))?$" ) );
		Cell c;
		const QRegularExpressionMatch m = rx.match( text.trimmed() );
		if ( !m.hasMatch() ) return c;
		c.ok   = true;
		c.name = m.captured( 1 );
		c.note = m.captured( 5 ).trimmed();
		if ( m.capturedStart( 2 ) >= 0 )
		{
			c.hasMap = true;
			for ( const QString& pair : m.captured( 3 ).split( ',' ) )
			{
				const int at = pair.indexOf( ':' );
				if ( at > 0 ) c.map << qMakePair( pair.left( at ).trimmed(), pair.mid( at + 1 ).trimmed() );
			}
		}
		return c;
	}

	//! A cell's text as the json value Leica reads (its key's type when known)
	QJsonValue leicaValue( const QString& text, const QString& type )
	{
		if ( text == QLatin1String( "true" ) ) return true;
		if ( text == QLatin1String( "false" ) ) return false;
		bool number = false;
		const double v = text.toDouble( &number );
		if ( number && type != QLatin1String( "text" ) ) return v;
		return text;
	}

	// The conversions a "name (= note)" cell may describe that this translator knows (the others: the setting is left out and
	// listed). Each: how the note starts, and what is done with the shared value
	enum class Conversion { Unknown, AlwaysTrue, OneOfList, AsList, TwoClouds, AsIs, Zoom, SliceLow, SliceHigh, Part, Command, CommandRadius, Reference };
	Conversion conversionOf( const QString& note )
	{
		static const QList<QPair<QString, Conversion>> known = {
			{ QStringLiteral( "true:" ), Conversion::AlwaysTrue },                            // floors (= true: Leica finds how many storeys itself)
			{ QStringLiteral( "one floor's real-world height" ), Conversion::OneOfList },     // floor_z (= ... Leica takes one number, not a list)
			{ QStringLiteral( "a list: [" ), Conversion::AsList },                            // values (= a list: [class])
			{ QStringLiteral( "with mode two_clouds" ), Conversion::TwoClouds },             // reference (= with mode two_clouds: ...)
			{ QStringLiteral( "a file name as the user said it" ), Conversion::AsIs },       // name (= a file name as the user said it ...)
			{ QStringLiteral( "fit for everything, selection for the selection" ), Conversion::Zoom }, // zoom (= fit ..., selection ...)
			// slice's min_z_m (= alone: mode remove_below; with max_z_m: mode keep_slice, height the middle, thickness max - min)
			// and max_z_m (= alone: mode remove_above): the two heights are one slice
			{ QStringLiteral( "alone: mode remove_below" ), Conversion::SliceLow },
			{ QStringLiteral( "alone: mode remove_above" ), Conversion::SliceHigh },
			// add_shape: each setting one key of build's one part (= the one part's type, the part's size [x, y, z]: x, ...)
			{ QStringLiteral( "the one part's " ), Conversion::Part },
			{ QStringLiteral( "the part's " ), Conversion::Part },
			// cloud_attribute: what (= the command) and radius_m (= the radius after the command) make one command line
			// ("-ROUGH 0.5"); its reference (= -C2C_DIST compares the first selected cloud with the second: select the reference
			// second) is command_line's "reference": taken second, a model measured with -C2M_DIST (19 Nov 2026)
			{ QStringLiteral( "the radius after the command" ), Conversion::CommandRadius },
			{ QStringLiteral( "the command" ), Conversion::Command },
			{ QStringLiteral( "-C2C_DIST compares the first selected cloud with the second" ), Conversion::Reference }
		};
		for ( const auto& k : known )
			if ( note.startsWith( k.first, Qt::CaseInsensitive ) ) return k.second;
		return Conversion::Unknown;
	}

	//! A Part cell's note ("the one part's type", "the part's size [x, y, z]: y", "the part's height (cylinder)"): the key of
	//! the part and the place in its [x, y, z] (-1: a single value)
	bool partTarget( const QString& note, QString& key, int& index )
	{
		static const QRegularExpression rx( QStringLiteral( "^the (?:one )?part's ([a-z_]+)(?: \\[x, y, z\\]: ([xyz]))?" ), QRegularExpression::CaseInsensitiveOption );
		const QRegularExpressionMatch m = rx.match( note );
		if ( !m.hasMatch() ) return false;
		key   = m.captured( 1 ).toLower();
		index = m.capturedStart( 2 ) >= 0 ? static_cast<int>( QStringLiteral( "xyz" ).indexOf( m.captured( 2 ).toLower() ) ) : -1;
		return true;
	}

	//! A key of a Leica call that is what the operation does when the key is left out (its default in the dialog's code), for the
	//! fixed keys of a job's leica_steps cell: a call without them is still that job
	bool leicaDoesAnyway( const QString& op, const QString& key, const QJsonValue& value )
	{
		static const QList<std::pair<std::pair<QString, QString>, QJsonValue>> defaults = {
			{ { QStringLiteral( "compare" ), QStringLiteral( "align" ) }, QJsonValue( true ) }, // (opCompare: align unless false)
			// (Aniq's yes of 18 Nov 2026, as the shared steps: the smallest building 15 m2, a DTM without its surface unless asked,
			// a building from fewer than four photos built at once with Leica's own engine - Tripo only when switched on with its key)
			{ { QStringLiteral( "building_outlines" ), QStringLiteral( "min_area" ) }, QJsonValue( 15 ) },
			{ { QStringLiteral( "dsm_to_dtm" ), QStringLiteral( "surface" ) }, QJsonValue( false ) },
			{ { QStringLiteral( "building_from_photo" ), QStringLiteral( "anyway" ) }, QJsonValue( true ) },
			{ { QStringLiteral( "building_from_photo" ), QStringLiteral( "engine" ) }, QJsonValue( QStringLiteral( "leica" ) ) },
		};
		for ( const auto& d : defaults )
			if ( d.first.first == op && d.first.second == key ) return jsonText( d.second ).compare( jsonText( value ), Qt::CaseInsensitive ) == 0;
		return false;
	}

	//! The shared parts' item keys (add_shapes: shape, size_m, radius_m, height_m, centre_m) as Leica's build reads them (type,
	//! size, radius, height, pos - the keys add_shape's cells name). A box's, sphere's and cylinder's pos is its centre, as the
	//! shared centre_m
	const QList<QPair<QString, QString>>& sharedPartKeys()
	{
		static const QList<QPair<QString, QString>> keys = { { QStringLiteral( "shape" ), QStringLiteral( "type" ) },
		                                                     { QStringLiteral( "size_m" ), QStringLiteral( "size" ) },
		                                                     { QStringLiteral( "radius_m" ), QStringLiteral( "radius" ) },
		                                                     { QStringLiteral( "height_m" ), QStringLiteral( "height" ) },
		                                                     { QStringLiteral( "centre_m" ), QStringLiteral( "pos" ) } };
		return keys;
	}

	//! Leica's operations that make the DTM they draw on themselves: terrain (the hillshade, slope and elevation maps -
	//! opTerrain grids the ground from the file's class, by the cloth, or takes the selected cloud when it is a DTM). The shared
	//! answer's "dtm, then hillshade of it" is one such call
	bool makesItsOwnDtm( const QString& leicaOp ) { return leicaOp == QLatin1String( "terrain" ); }

	QString settingLabel( const Job& j, const Setting& s ) { return j.name + QLatin1Char( '.' ) + s.name; }
}

const Setting* Job::setting( const QString& n ) const
{
	for ( const Setting& s : settings ) if ( s.name == n ) return &s;
	return nullptr;
}

const Job* Folder::job( const QString& n ) const
{
	for ( const Job& j : jobs ) if ( j.name == n ) return &j;
	return nullptr;
}

QString LeicaOperation( const QString& name )
{
	const auto it = leicaOps().find( name.trimmed() );
	return it == leicaOps().end() ? QString() : it->name;
}

QString DefaultDir()
{
	return QStandardPaths::writableLocation( QStandardPaths::DocumentsLocation ) + QStringLiteral( "/Leica Cloud Mapper/Shared AI" );
}

QString StripCodeRefs( const QString& note, bool* stripped )
{
	static const QList<QRegularExpression> refs = {
		QRegularExpression( QStringLiteral( "\\(?\\b(?:read )?(?:at|in)?\\s*[\\w./\\\\-]+\\.(?:cpp|h|hpp|py|cmake|txt):\\d+(?:\\s*-\\s*\\d+)?(?:\\s*(?:,|/|and)\\s*\\d+(?:\\s*-\\s*\\d+)?)*\\)?" ),
		                    QRegularExpression::CaseInsensitiveOption ),
		QRegularExpression( QStringLiteral( "\\b[\\w./\\\\-]+\\.(?:cpp|h|hpp|py):?\\b" ), QRegularExpression::CaseInsensitiveOption ),
		QRegularExpression( QStringLiteral( "\\bcommits?\\b(?:\\s+[0-9a-f]{7,40}\\b)?" ), QRegularExpression::CaseInsensitiveOption ),
		QRegularExpression( QStringLiteral( "\\b(?=[0-9a-f]*[a-f])(?=[0-9a-f]*[0-9])[0-9a-f]{7,40}\\b" ), QRegularExpression::CaseInsensitiveOption ),
	};
	QString out = note;
	for ( const QRegularExpression& rx : refs ) out.remove( rx );
	const bool changed = out != note;
	if ( changed )
	{
		out.replace( QRegularExpression( QStringLiteral( "\\(\\s*[,;:]?\\s*\\)" ) ), QString() );
		out.replace( QRegularExpression( QStringLiteral( "\\s+([,.;:)])" ) ), QStringLiteral( "\\1" ) );
		out = out.simplified();
	}
	if ( stripped ) *stripped = changed;
	return out;
}

// ---------------------------------------------------------------------------
// Reading and checking the folder
// ---------------------------------------------------------------------------
static void checkAnswer( const Folder& f, const QString& answer, QStringList& problems )
{
	const QString text = answer.trimmed();
	if ( text.startsWith( QLatin1String( "ASK:" ) ) || text.startsWith( QLatin1String( "WORDS:" ) ) )
	{
		if ( text.section( ':', 1 ).trimmed().size() < 3 ) problems << QStringLiteral( "an empty ASK / WORDS" );
		return;
	}
	QJsonParseError error;
	const QJsonDocument doc = QJsonDocument::fromJson( text.toUtf8(), &error );
	if ( error.error != QJsonParseError::NoError || ( !doc.isObject() && !doc.isArray() ) )
	{
		problems << QStringLiteral( "not json, ASK: or WORDS:" );
		return;
	}
	const QJsonArray steps = doc.isArray() ? doc.array() : QJsonArray{ doc.object() };
	for ( int n = 0; n < steps.size(); ++n )
	{
		const QJsonObject s = steps[n].toObject();
		const Job* j = f.job( s.value( "job" ).toString() );
		if ( !j ) { problems << QStringLiteral( "step %1: no shared job '%2'" ).arg( n + 1 ).arg( s.value( "job" ).toString() ); continue; }
		for ( auto it = s.begin(); it != s.end(); ++it )
		{
			const QString k = it.key();
			if ( k == QLatin1String( "job" ) || k == QLatin1String( "target" ) ) continue;
			if ( k == QLatin1String( "input" ) )
			{
				if ( !it.value().isString() ) problems << QStringLiteral( "input must be 'previous', 'newest' or a name" );
				else if ( it.value().toString() == QLatin1String( "previous" ) && n == 0 ) problems << QStringLiteral( "the first step can't take input 'previous'" );
				continue;
			}
			const Setting* st = j->setting( k );
			if ( !st ) { problems << QStringLiteral( "job '%1' has no setting '%2'" ).arg( j->name, k ); continue; }
			if ( st->type == QLatin1String( "number" ) && !it.value().isDouble() ) problems << QStringLiteral( "%1.%2 must be a number" ).arg( j->name, k );
			if ( st->type == QLatin1String( "boolean" ) && !it.value().isBool() ) problems << QStringLiteral( "%1.%2 must be true or false" ).arg( j->name, k );
			if ( st->type == QLatin1String( "text" ) && !st->allowed.isEmpty() && !st->allowed.contains( jsonText( it.value() ) ) )
				problems << QStringLiteral( "%1.%2=%3 is not one of %4" ).arg( j->name, k, jsonText( it.value() ), st->allowed.join( '|' ) );
			if ( st->type == QLatin1String( "result" ) ) problems << QStringLiteral( "%1 is a result, not a setting" ).arg( k );
		}
	}
}

Folder Load( const QString& dir )
{
	Folder f;
	f.dir    = dir;
	f.source = dir.startsWith( ':' ) ? QStringLiteral( "built in" ) : QStringLiteral( "shared" );
	if ( !dir.startsWith( ':' ) && !QFileInfo( dir ).isDir() )
	{
		f.errors << QStringLiteral( "no folder %1" ).arg( QDir::toNativeSeparators( dir ) );
		return f;
	}
	bool read = false;
	// ---- AI script.txt: "VERSION n, yyyy-mm-dd, who" first ----
	const QString script = readText( dir, QStringLiteral( "AI script.txt" ), &read );
	if ( !read ) f.errors << QStringLiteral( "AI script.txt cannot be read" );
	else
	{
		const QString first = script.section( '\n', 0, 0 ).trimmed();
		const QRegularExpressionMatch m = QRegularExpression( QStringLiteral( "^VERSION (\\d+), \\d{4}-\\d{2}-\\d{2}, \\S" ) ).match( first );
		if ( !m.hasMatch() ) f.errors << QStringLiteral( "AI script.txt: the first line is not \"VERSION n, yyyy-mm-dd, who\"" );
		else
		{
			f.version     = m.captured( 1 ).toInt();
			f.versionLine = first;
			f.rules       = script.section( '\n', 1 ).trimmed();
			f.rules.remove( '\r' );
		}
	}
	// ---- Jobs.csv: by its columns' names (others - postterra_*, sources... - are not read) ----
	const QString csv = readText( dir, QStringLiteral( "Jobs.csv" ), &read );
	if ( !read ) f.errors << QStringLiteral( "Jobs.csv cannot be read" );
	else
	{
		const QList<QStringList> rows = parseCsv( csv );
		QHash<QString, int> col;
		if ( !rows.isEmpty() )
			for ( int i = 0; i < rows[0].size(); ++i ) col.insert( rows[0][i].trimmed(), i );
		const QStringList need = { "shared_job", "shared_setting", "type", "meaning", "leica_name", "leica_setting", "leica_steps", "notes" };
		QStringList missing;
		for ( const QString& c : need ) if ( !col.contains( c ) ) missing << c;
		if ( !missing.isEmpty() ) f.errors << QStringLiteral( "Jobs.csv has no column %1" ).arg( missing.join( ", " ) );
		else
		{
			QSet<QString> seen;
			QHash<QString, int> jobAt;
			for ( int r = 1; r < rows.size(); ++r )
			{
				const QStringList& row = rows[r];
				auto get = [&]( const char* name ) { const int i = col.value( QString::fromLatin1( name ), -1 ); return i >= 0 && i < row.size() ? row[i].trimmed() : QString(); };
				const QString job = get( "shared_job" ), setting = get( "shared_setting" ), type = get( "type" );
				if ( job.isEmpty() && setting.isEmpty() && get( "meaning" ).isEmpty() ) continue;
				const QString where = QStringLiteral( "Jobs.csv row %1" ).arg( r + 1 );
				const QString key = job + QLatin1Char( '/' ) + setting;
				if ( seen.contains( key ) ) f.errors << QStringLiteral( "%1: %2 twice" ).arg( where, key );
				seen.insert( key );
				if ( get( "meaning" ).isEmpty() ) f.errors << QStringLiteral( "%1: %2 has no meaning" ).arg( where, key );
				if ( setting.isEmpty() )
				{
					Job j;
					// (a type this Leica does not know - a newer shared folder: that job and its settings are left out and listed,
					// the rest of the folder is used)
					if ( type != QLatin1String( "job" ) ) j.problem = QStringLiteral( "its type '%1' is not one this Leica knows" ).arg( type );
					j.name      = job;
					j.meaning   = get( "meaning" );
					j.leicaName = get( "leica_name" );
					j.notes     = get( "notes" );
					j.line      = r + 1;
					const QString steps = get( "leica_steps" );
					if ( !steps.isEmpty() )
					{
						QJsonParseError error;
						const QJsonDocument doc = QJsonDocument::fromJson( steps.toUtf8(), &error );
						if ( error.error != QJsonParseError::NoError || !doc.isArray() ) { if ( j.problem.isEmpty() ) j.problem = QStringLiteral( "its leica_steps are not a json list" ); }
						else j.leicaSteps = doc.array();
					}
					jobAt.insert( job, static_cast<int>( f.jobs.size() ) );
					f.jobs << j;
				}
				else
				{
					if ( !jobAt.contains( job ) ) { f.errors << QStringLiteral( "%1: a setting before its job row (%2)" ).arg( where, job ); continue; }
					static const QStringList types = { "number", "text", "boolean", "list", "list of 2 numbers", "result" };
					Setting s;
					// (a type this Leica does not know - a newer shared folder: that setting is left out and listed)
					if ( !types.contains( type ) ) s.problem = QStringLiteral( "its type '%1' is not one this Leica knows" ).arg( type );
					s.name         = setting;
					s.type         = type;
					s.unit         = get( "unit" );
					s.defaultValue = get( "default" );
					s.meaning      = get( "meaning" );
					s.allowed      = get( "allowed values" ).split( '|', Qt::SkipEmptyParts );
					s.leicaCell    = get( "leica_setting" );
					s.line         = r + 1;
					f.jobs[jobAt.value( job )].settings << s;
				}
			}
			// ---- the Leica columns against Leica's operations and their keys: a cell Leica cannot use is left out and listed ----
			for ( Job& j : f.jobs )
			{
				if ( !j.problem.isEmpty() )
				{
					// (a row this Leica cannot read - its type: the job and its settings left out, said once)
					f.warnings << QStringLiteral( "Jobs.csv row %1 (%2): %3 - the job and its settings are left out" ).arg( j.line ).arg( j.name, j.problem );
					continue;
				}
				QString target;
				if ( !j.leicaName.isEmpty() )
				{
					target = LeicaOperation( j.leicaName );
					if ( target.isEmpty() && j.problem.isEmpty() ) j.problem = QStringLiteral( "Leica has no job '%1'" ).arg( j.leicaName );
				}
				for ( const QJsonValue& v : j.leicaSteps )
				{
					const QJsonObject step = v.toObject();
					if ( step.contains( "merge_into_previous" ) )
					{
						const QString into = LeicaOperation( step.value( "merge_into_previous" ).toString() );
						if ( into.isEmpty() ) { j.problem = QStringLiteral( "Leica has no job '%1'" ).arg( step.value( "merge_into_previous" ).toString() ); break; }
						if ( leicaKeyType( into, step.value( "setting" ).toString() ).isEmpty() )
							j.problem = QStringLiteral( "Leica's '%1' has no setting '%2'" ).arg( into, step.value( "setting" ).toString() );
						if ( target.isEmpty() ) target = into;
						continue;
					}
					const QString op = LeicaOperation( step.value( "operation" ).toString() );
					if ( op.isEmpty() ) { j.problem = QStringLiteral( "Leica has no job '%1'" ).arg( step.value( "operation" ).toString() ); break; }
					if ( target.isEmpty() ) target = op;
					for ( auto it = step.begin(); it != step.end(); ++it )
					{
						if ( it.key() == QLatin1String( "operation" ) ) continue;
						const QString kt = leicaKeyType( op, it.key() );
						if ( kt.isEmpty() ) j.problem = QStringLiteral( "Leica's '%1' has no setting '%2'" ).arg( op, it.key() );
						else if ( kt == QLatin1String( "bool" ) && !it.value().isBool() ) j.problem = QStringLiteral( "Leica's %1.%2 must be true or false" ).arg( op, it.key() );
					}
				}
				if ( !j.problem.isEmpty() ) f.warnings << QStringLiteral( "Jobs.csv row %1 (%2): %3 - the job is left out" ).arg( j.line ).arg( j.name, j.problem );
				if ( j.leicaCant() && j.notes.isEmpty() ) f.warnings << QStringLiteral( "Jobs.csv row %1 (%2): Leica can't do it, and the notes don't say so" ).arg( j.line ).arg( j.name );
				for ( Setting& s : j.settings )
				{
					if ( !s.problem.isEmpty() )
					{
						f.warnings << QStringLiteral( "Jobs.csv row %1 (%2): %3 - the setting is left out" ).arg( s.line ).arg( settingLabel( j, s ), s.problem );
						continue;
					}
					if ( s.leicaCell.isEmpty() || s.type == QLatin1String( "result" ) ) continue;
					const Cell c = parseCell( s.leicaCell );
					if ( !c.ok ) s.problem = QStringLiteral( "the cell '%1' is not one setting" ).arg( s.leicaCell );
					else if ( c.none() )
					{
						// "-{a:-}": no Leica setting; every value of its map must be "-" (what Leica does anyway: nothing to send)
						bool allDash = c.hasMap && !c.map.isEmpty() && c.note.isEmpty();
						for ( const auto& pair : c.map ) allDash = allDash && pair.second == QLatin1String( "-" );
						if ( !allDash ) s.problem = QStringLiteral( "the cell '%1': a '-' cell maps its values to '-' only" ).arg( s.leicaCell );
						else
							for ( const auto& pair : c.map )
								if ( !s.allowed.isEmpty() && !s.allowed.contains( pair.first ) ) s.problem = QStringLiteral( "its map uses '%1', not an allowed value" ).arg( pair.first );
					}
					else if ( !target.isEmpty() && leicaKeyType( target, c.name ).isEmpty() ) s.problem = QStringLiteral( "Leica's '%1' has no setting '%2'" ).arg( target, c.name );
					else if ( c.hasMap )
					{
						const QString kt = target.isEmpty() ? QString() : leicaKeyType( target, c.name );
						for ( const auto& pair : c.map )
						{
							if ( !s.allowed.isEmpty() && !s.allowed.contains( pair.first ) ) s.problem = QStringLiteral( "its map uses '%1', not an allowed value" ).arg( pair.first );
							else if ( kt == QLatin1String( "bool" ) && pair.second != QLatin1String( "true" ) && pair.second != QLatin1String( "false" ) && pair.second != QLatin1String( "-" ) )
								s.problem = QStringLiteral( "Leica's %1 is on / off: '%2' must map to true or false" ).arg( c.name, pair.first );
						}
					}
					if ( s.problem.isEmpty() && !c.note.isEmpty() && conversionOf( c.note ) == Conversion::Unknown )
						s.problem = QStringLiteral( "a conversion this translator does not know (= %1)" ).arg( c.note.left( 60 ) );
					// (a part's key must be one of the keys Leica's list items have: build's parts' type, size, pos...)
					if ( s.problem.isEmpty() && conversionOf( c.note ) == Conversion::Part )
					{
						QString key;
						int     index = -1;
						if ( !partTarget( c.note, key, index ) || !leicaItemKeys( target, c.name ).contains( key ) )
							s.problem = QStringLiteral( "the part's '%1' is not a key of Leica's %2" ).arg( key, c.name );
					}
					if ( s.problem.isEmpty() && ( conversionOf( c.note ) == Conversion::SliceLow || conversionOf( c.note ) == Conversion::SliceHigh )
					     && ( leicaKeyType( target, QStringLiteral( "mode" ) ).isEmpty() || leicaKeyType( target, QStringLiteral( "thickness" ) ).isEmpty() ) )
						s.problem = QStringLiteral( "Leica's '%1' takes no mode and thickness" ).arg( target );
					if ( !s.problem.isEmpty() ) f.warnings << QStringLiteral( "Jobs.csv row %1 (%2): %3 - the setting is left out" ).arg( s.line ).arg( settingLabel( j, s ), s.problem );
				}
			}
		}
	}
	// ---- Examples.txt: a bad line is skipped and counted ----
	const QString examples = readText( dir, QStringLiteral( "Examples.txt" ), &read );
	if ( !read ) f.errors << QStringLiteral( "Examples.txt cannot be read" );
	else if ( f.errors.isEmpty() )
	{
		const QStringList lines = QString( examples ).remove( '\r' ).split( '\n' );
		for ( int i = 0; i < lines.size(); ++i )
		{
			const QString line = lines[i].trimmed();
			if ( line.isEmpty() || line.startsWith( '#' ) ) continue;
			const int arrow = line.indexOf( QLatin1String( " => " ) );
			QStringList problems;
			if ( arrow <= 0 ) problems << QStringLiteral( "no ' => '" );
			else checkAnswer( f, line.mid( arrow + 4 ), problems );
			if ( !problems.isEmpty() )
			{
				++f.badExamples;
				f.warnings << QStringLiteral( "Examples.txt line %1 skipped: %2" ).arg( i + 1 ).arg( problems.join( "; " ) );
				continue;
			}
			f.examples << Example{ line.left( arrow ).trimmed(), line.mid( arrow + 4 ).trimmed(), i + 1 };
		}
	}
	f.ok = f.errors.isEmpty();
	return f;
}

const Folder& Current( const QString& liveDir, bool enabled, QString* reason )
{
	static Folder  live, builtIn, none, off;
	static QString liveStamp;
	static bool    builtInRead = false;
	const QString dir = liveDir.isEmpty() ? DefaultDir() : liveDir;
	QString why;
	if ( !enabled )
	{
		// switched off in Settings ("Use the shared AI script" unticked): Leica's own script only. The copy built in is for a PC
		// with no good live folder, not for this (before, unticking it gave the copy built in)
		off.errors = QStringList{ QStringLiteral( "switched off in Settings" ) };
		if ( reason ) *reason = off.errors.value( 0 );
		return off;
	}
	if ( QFileInfo( dir ).isDir() )
	{
		// (read again when one of its files changes: its time and its size)
		QString stamp = dir;
		for ( const char* name : { "AI script.txt", "Jobs.csv", "Examples.txt" } )
		{
			const QFileInfo fi( QDir( dir ).filePath( QString::fromLatin1( name ) ) );
			stamp += QStringLiteral( "|%1:%2:%3" ).arg( QString::fromLatin1( name ) ).arg( fi.size() ).arg( fi.lastModified().toMSecsSinceEpoch() );
		}
		if ( stamp != liveStamp )
		{
			live      = Load( dir );
			liveStamp = stamp;
		}
		if ( live.ok )
		{
			if ( reason ) reason->clear();
			return live;
		}
		why = live.errors.value( 0 );
	}
	else why = QStringLiteral( "no shared folder at %1" ).arg( QDir::toNativeSeparators( dir ) );
	if ( !builtInRead )
	{
		builtInRead = true;
		if ( QFile::exists( QStringLiteral( ":/lcm_shared_ai/AI script.txt" ) ) ) builtIn = Load( QStringLiteral( ":/lcm_shared_ai" ) );
		else builtIn.errors << QStringLiteral( "none built in" );
	}
	if ( reason ) *reason = why;
	if ( builtIn.ok ) return builtIn;
	none.errors = QStringList{ why, builtIn.errors.value( 0 ) };
	return none;
}

QString LeftOut( const Folder& f, QStringList* items )
{
	int jobs = 0, settings = 0;
	for ( const Job& j : f.jobs )
	{
		if ( !j.problem.isEmpty() )
		{
			++jobs;
			if ( items ) *items << QStringLiteral( "the job %1" ).arg( j.name );
			continue;
		}
		for ( const Setting& s : j.settings )
			if ( !s.problem.isEmpty() )
			{
				++settings;
				if ( items ) *items << QStringLiteral( "%1's %2" ).arg( j.name, s.name );
			}
	}
	QStringList parts;
	if ( jobs ) parts << QStringLiteral( "%1 job%2" ).arg( jobs ).arg( jobs == 1 ? "" : "s" );
	if ( settings ) parts << QStringLiteral( "%1 setting%2" ).arg( settings ).arg( settings == 1 ? "" : "s" );
	if ( f.badExamples ) parts << QStringLiteral( "%1 example%2" ).arg( f.badExamples ).arg( f.badExamples == 1 ? "" : "s" );
	return parts.join( QStringLiteral( ", " ) );
}

QString Status( const Folder& f, const QString& reason )
{
	if ( !f.ok ) return QStringLiteral( "AI script: Leica's own (%1)" ).arg( reason.isEmpty() ? f.errors.value( 0 ) : reason );
	// (what this Leica leaves out of the folder, counted: "AI script v5 (shared; 2 jobs, 1 setting not in this build)", as
	// PostTerra CloudMapper says it)
	const QString left = LeftOut( f );
	return left.isEmpty() ? QStringLiteral( "AI script v%1 (%2)" ).arg( f.version ).arg( f.source )
	                      : QStringLiteral( "AI script v%1 (%2; %3 not in this build)" ).arg( f.version ).arg( f.source, left );
}

// ---------------------------------------------------------------------------
// Shared json -> Leica json
// ---------------------------------------------------------------------------
Leica ToLeica( const Folder& f, const QJsonValue& shared )
{
	Leica out;
	const QJsonArray steps = shared.isArray() ? shared.toArray() : QJsonArray{ shared };
	const Job* previous = nullptr; // the job of the step before
	for ( const QJsonValue& v : steps )
	{
		const QJsonObject step = v.toObject();
		const Job* j = f.job( step.value( "job" ).toString() );
		if ( !j ) { out.cant = QStringLiteral( "no shared job '%1'" ).arg( step.value( "job" ).toString() ); return out; }
		if ( !j->problem.isEmpty() ) { out.cant = QStringLiteral( "Jobs.csv: %1 (%2)" ).arg( j->problem, j->name ); return out; }
		if ( j->leicaCant() ) { out.cant = QStringLiteral( "Leica can't do %1" ).arg( j->name ); return out; }
		const Job* before = previous;
		previous          = j;
		// a save of what the job before made, when that job saves by itself ("save_as"): one Leica call ("remove the trees, then
		// save as laz" is filter_trees with save_as laz)
		if ( LeicaOperation( j->leicaName ) == QLatin1String( "save" ) && step.value( "input" ).toString() == QLatin1String( "previous" ) && !out.actions.isEmpty() )
		{
			QJsonObject&  prev = out.actions.last();
			const QString pop  = LeicaOperation( prev.value( "operation" ).toString() );
			bool          only = true;
			for ( auto it = step.begin(); it != step.end(); ++it )
				only = only && ( it.key() == QLatin1String( "job" ) || it.key() == QLatin1String( "input" ) || it.key() == QLatin1String( "format" ) || it.key() == QLatin1String( "epsg" ) );
			if ( only && step.contains( "format" ) && !leicaKeyType( pop, QStringLiteral( "save_as" ) ).isEmpty()
			     && ( !step.contains( "epsg" ) || !leicaKeyType( pop, QStringLiteral( "epsg" ) ).isEmpty() ) )
			{
				const QJsonValue had = prev.value( "save_as" );
				if ( had.isUndefined() ) prev["save_as"] = step.value( "format" );
				else
				{
					QJsonArray all = had.isArray() ? had.toArray() : QJsonArray{ had };
					all.append( step.value( "format" ) );
					prev["save_as"] = all;
				}
				if ( step.contains( "epsg" ) ) prev["epsg"] = step.value( "epsg" );
				continue;
			}
		}
		// the Leica call(s) of the job: its steps, or its name alone; a job merged into the call before it ("contours" into
		// the DTM before them: its interval is the DTM's contour_interval)
		QJsonObject* action = nullptr;
		QString      target;
		const QJsonObject first = j->leicaSteps.isEmpty() ? QJsonObject{ { "operation", j->leicaName } } : j->leicaSteps[0].toObject();
		if ( first.contains( "merge_into_previous" ) )
		{
			target = LeicaOperation( first.value( "merge_into_previous" ).toString() );
			if ( !out.actions.isEmpty() && LeicaOperation( out.actions.last().value( "operation" ).toString() ) == target ) action = &out.actions.last();
			else
			{
				out.actions << QJsonObject{ { "operation", target } };
				action = &out.actions.last();
			}
		}
		else if ( makesItsOwnDtm( LeicaOperation( first.value( "operation" ).toString() ) ) && step.value( "input" ).toString() == QLatin1String( "previous" )
		          && before && before->leicaSteps.isEmpty() && LeicaOperation( before->leicaName ) == QLatin1String( "dsm_to_dtm" ) && !out.actions.isEmpty()
		          && LeicaOperation( out.actions.last().value( "operation" ).toString() ) == QLatin1String( "dsm_to_dtm" ) )
		{
			// a map of the DTM the step before makes ("dtm, then a hillshade of it"): ONE Leica call - terrain makes that DTM itself.
			// The DTM's settings it reads go with it (the cloth, the stiffness, the file's classes, the grid when the map gives
			// none); the others are left out and listed
			target = LeicaOperation( first.value( "operation" ).toString() );
			const QJsonObject dtm = out.actions.takeLast();
			QSet<QString>     own; // the Leica keys this step's own settings give
			for ( auto it = step.begin(); it != step.end(); ++it )
			{
				const Setting* s = j->setting( it.key() );
				if ( s && s->problem.isEmpty() && parseCell( s->leicaCell ).ok ) own.insert( parseCell( s->leicaCell ).name );
			}
			QJsonObject call = first;
			for ( auto it = dtm.begin(); it != dtm.end(); ++it )
			{
				if ( it.key() == QLatin1String( "operation" ) ) continue;
				if ( own.contains( it.key() ) )
					out.dropped << QStringLiteral( "%1's %2=%3 (the %4's own %2 is used)" ).arg( before->name, it.key(), jsonText( it.value() ), j->name );
				else if ( leicaKeyType( target, it.key() ).isEmpty() )
					out.dropped << QStringLiteral( "%1's %2=%3 (Leica's %4 makes the DTM itself and takes no %2)" ).arg( before->name, it.key(), jsonText( it.value() ), target );
				else call[it.key()] = it.value();
			}
			out.actions << call;
			action = &out.actions.last();
		}
		else
		{
			for ( int s = 0; s < std::max<int>( 1, static_cast<int>( j->leicaSteps.size() ) ); ++s )
				out.actions << ( j->leicaSteps.isEmpty() ? first : j->leicaSteps[s].toObject() );
			action = &out.actions[out.actions.size() - std::max<int>( 1, static_cast<int>( j->leicaSteps.size() ) )];
			target = LeicaOperation( action->value( "operation" ).toString() );
		}
		// its settings, cell by cell (slice's two heights and add_shape's part keys are put together after them)
		double                               sliceLow = std::nan( "" ), sliceHigh = std::nan( "" );
		QString                              sliceCell, sliceLabels, partCell;
		QJsonObject                          part;    // add_shape: build's one part
		QMap<QString, QMap<int, QJsonValue>> partXyz; // its [x, y, z] keys as given (size, pos)
		QString                              command, commandCell, commandLabel, radiusLabel; // cloud_attribute: the command line
		QJsonValue                           commandRadius;
		for ( auto it = step.begin(); it != step.end(); ++it )
		{
			const QString k = it.key();
			if ( k == QLatin1String( "job" ) || k == QLatin1String( "input" ) || k == QLatin1String( "target" ) ) continue;
			const Setting* s = j->setting( k );
			const QString label = QStringLiteral( "%1.%2=%3" ).arg( j->name, k, jsonText( it.value() ) );
			if ( !s ) { out.dropped << label + QStringLiteral( " (no such shared setting)" ); continue; }
			if ( !s->problem.isEmpty() ) { out.dropped << label + QStringLiteral( " (Jobs.csv: %1)" ).arg( s->problem ); continue; }
			if ( s->leicaCell.isEmpty() )
			{
				// (listed at the shared default too: building_outline_3d's which "one" - Leica outlines every building - and
				// buildings_3d's roof "scan" - Leica makes flat blocks - are real differences)
				out.dropped << label + QStringLiteral( " (Leica can't: no Leica cell)" );
				continue;
			}
			const Cell c = parseCell( s->leicaCell );
			const QString type = leicaKeyType( target, c.name );
			QJsonValue value = it.value();
			if ( c.hasMap )
			{
				bool found = false;
				for ( const auto& pair : c.map )
				{
					if ( pair.first.compare( jsonText( value ), Qt::CaseInsensitive ) != 0 ) continue;
					found = true;
					value = pair.second == QLatin1String( "-" ) ? QJsonValue( QJsonValue::Undefined ) : leicaValue( pair.second, type );
					break;
				}
				if ( !found ) { out.dropped << label + QStringLiteral( " (Leica can't take that value)" ); continue; }
				if ( value.isUndefined() ) continue;
			}
			switch ( conversionOf( c.note ) )
			{
				case Conversion::AlwaysTrue: value = true; break;
				case Conversion::OneOfList:
					if ( value.isArray() )
					{
						if ( value.toArray().size() != 1 ) { out.dropped << label + QStringLiteral( " (Leica takes one number, not a list)" ); continue; }
						value = value.toArray().at( 0 );
					}
					break;
				case Conversion::AsList: value = QJsonArray{ value }; break;
				case Conversion::TwoClouds: ( *action )["mode"] = QStringLiteral( "two_clouds" ); break;
				case Conversion::Zoom:
				{
					const QString z = jsonText( value ).toLower();
					if ( z == QLatin1String( "everything" ) || z == QLatin1String( "all" ) || z == QLatin1String( "fit" ) ) value = QStringLiteral( "fit" );
					else if ( z == QLatin1String( "selection" ) ) value = QStringLiteral( "selection" );
					else { out.dropped << label + QStringLiteral( " (Leica can't zoom to a named entity)" ); continue; }
					break;
				}
				case Conversion::SliceLow:
				case Conversion::SliceHigh:
					( conversionOf( c.note ) == Conversion::SliceLow ? sliceLow : sliceHigh ) = value.toDouble();
					sliceCell = c.name;
					sliceLabels += ( sliceLabels.isEmpty() ? QString() : QStringLiteral( ", " ) ) + label;
					continue;
				case Conversion::Part:
				{
					QString key;
					int     index = -1;
					partTarget( c.note, key, index );
					partCell = c.name;
					if ( index < 0 ) part[key] = value;
					else partXyz[key][index] = value;
					continue;
				}
				case Conversion::Command:
					command      = jsonText( value );
					commandCell  = c.name;
					commandLabel = label;
					continue;
				case Conversion::CommandRadius:
					commandRadius = value;
					commandCell   = c.name;
					radiusLabel   = label;
					continue;
				case Conversion::Reference:
					// (the entity the selected one is compared with: command_line takes it second)
					if ( leicaKeyType( target, QStringLiteral( "reference" ) ).isEmpty() ) { out.dropped << label + QStringLiteral( " (Leica's %1 takes no reference)" ).arg( target ); continue; }
					( *action )["reference"] = value;
					continue;
				case Conversion::AsIs:
				case Conversion::Unknown: break; // (an unknown one has its setting marked at load: not here)
			}
			// a list of objects (build's parts): the shared parts' keys as Leica's (shape -> type, size_m -> size, radius_m ->
			// radius, height_m -> height, centre_m -> pos), then each item only with keys Leica reads (passed as they are, Leica
			// would build the wrong thing) and of a type Leica's build makes (add_shape's shape map: box, sphere, cylinder)
			const QStringList itemKeys = leicaItemKeys( target, c.name );
			if ( !itemKeys.isEmpty() && value.isArray() )
			{
				QList<QPair<QString, QString>> types; // shared shape -> Leica's part type
				for ( const Job& other : f.jobs )
					for ( const Setting& os : other.settings )
					{
						const Cell oc = parseCell( os.leicaCell );
						QString    ok;
						int        oi = -1;
						if ( types.isEmpty() && os.problem.isEmpty() && oc.ok && oc.hasMap && conversionOf( oc.note ) == Conversion::Part && partTarget( oc.note, ok, oi )
						     && ok == QLatin1String( "type" ) )
							types = oc.map;
					}
				QStringList foreign, unbuilt;
				QJsonArray  items;
				for ( const QJsonValue& item : value.toArray() )
				{
					const QJsonObject o = item.toObject();
					QJsonObject       renamed;
					for ( auto ik = o.begin(); ik != o.end(); ++ik )
					{
						QString name = ik.key();
						for ( const auto& pair : sharedPartKeys() )
							if ( pair.first == name && itemKeys.contains( pair.second ) ) name = pair.second;
						if ( !itemKeys.contains( name ) ) { if ( !foreign.contains( ik.key() ) ) foreign << ik.key(); continue; }
						renamed[name] = ik.value();
					}
					if ( !types.isEmpty() && renamed.contains( "type" ) )
					{
						QString leicaType;
						for ( const auto& pair : types )
							if ( pair.first.compare( jsonText( renamed.value( "type" ) ), Qt::CaseInsensitive ) == 0 ) leicaType = pair.second;
						if ( leicaType.isEmpty() ) { unbuilt << jsonText( renamed.value( "type" ) ); continue; }
						renamed["type"] = leicaType;
					}
					items.append( renamed );
				}
				if ( !foreign.isEmpty() )
				{
					out.dropped << label.left( 60 ) + QStringLiteral( " (its items' keys %1 are not Leica's %2: the cell needs a conversion)" ).arg( foreign.join( ", " ), itemKeys.join( ", " ) );
					continue;
				}
				if ( !unbuilt.isEmpty() ) out.dropped << QStringLiteral( "%1.%2: the %3 (Leica's %4 makes no such part)" ).arg( j->name, k, unbuilt.join( ", " ), target );
				if ( items.isEmpty() ) continue;
				value = items;
			}
			( *action )[c.name] = value;
		}
		// a save of the newest result ("now save it as las"): what the last job made, not the selection (opSave's target "newest")
		if ( target == QLatin1String( "save" ) && step.value( "input" ).toString() == QLatin1String( "newest" ) ) ( *action )["target"] = QStringLiteral( "newest" );
		// slice's heights: the bottom alone removes what is below it, the top alone what is above it, both keep the slice between
		// them (Leica's height its middle, its thickness top - bottom)
		if ( !sliceCell.isEmpty() )
		{
			if ( !std::isnan( sliceLow ) && !std::isnan( sliceHigh ) )
			{
				if ( sliceHigh <= sliceLow ) out.dropped << sliceLabels + QStringLiteral( " (the top must be above the bottom)" );
				else
				{
					( *action )["mode"]      = QStringLiteral( "keep_slice" );
					( *action )[sliceCell]   = ( sliceLow + sliceHigh ) / 2.0;
					( *action )["thickness"] = sliceHigh - sliceLow;
				}
			}
			else
			{
				( *action )["mode"]    = std::isnan( sliceHigh ) ? QStringLiteral( "remove_below" ) : QStringLiteral( "remove_above" );
				( *action )[sliceCell] = std::isnan( sliceHigh ) ? sliceLow : sliceHigh;
			}
		}
		// add_shape: build's one part. A size or a position needs its three numbers: one not given is its setting's shared
		// default (the centre's 0), else that key is left out and listed; a part with no type Leica builds is no Leica answer
		if ( !partCell.isEmpty() )
		{
			const Setting* typeSetting = nullptr;
			for ( const Setting& s : j->settings )
			{
				const Cell sc = parseCell( s.leicaCell );
				QString    key;
				int        index = -1;
				if ( s.problem.isEmpty() && sc.ok && conversionOf( sc.note ) == Conversion::Part && partTarget( sc.note, key, index ) && key == QLatin1String( "type" ) )
					typeSetting = &s;
			}
			for ( auto it = partXyz.begin(); it != partXyz.end(); ++it )
			{
				QJsonArray xyz;
				for ( int i = 0; i < 3; ++i )
				{
					if ( it.value().contains( i ) ) { xyz.append( it.value().value( i ) ); continue; }
					for ( const Setting& s : j->settings )
					{
						const Cell sc = parseCell( s.leicaCell );
						QString    key;
						int        index = -1;
						if ( xyz.size() == i && s.problem.isEmpty() && sc.ok && conversionOf( sc.note ) == Conversion::Part && partTarget( sc.note, key, index )
						     && key == it.key() && index == i && !s.defaultValue.isEmpty() )
							xyz.append( leicaValue( s.defaultValue, QStringLiteral( "number" ) ) );
					}
					if ( xyz.size() != i + 1 ) break;
				}
				if ( xyz.size() == 3 ) part[it.key()] = xyz;
				else out.dropped << QStringLiteral( "%1's part %2 (Leica's part takes all three of x, y and z)" ).arg( j->name, it.key() );
			}
			// the type not given: its setting's shared default (a box), through its map
			if ( !part.contains( "type" ) && typeSetting && !step.contains( typeSetting->name ) && !typeSetting->defaultValue.isEmpty() )
				for ( const auto& pair : parseCell( typeSetting->leicaCell ).map )
					if ( pair.first.compare( typeSetting->defaultValue, Qt::CaseInsensitive ) == 0 ) part["type"] = pair.second;
			if ( !part.contains( "type" ) )
			{
				out.cant = QStringLiteral( "Leica can't build that part (%1: no part type Leica makes)" ).arg( j->name );
				return out;
			}
			( *action )[partCell] = QJsonArray{ part };
		}
		// cloud_attribute: the command, then the radius after it ("-ROUGH 0.5"). Every command but the distances (-C2C_DIST)
		// needs its radius (CloudCompare's -OCTREE_NORMALS, -DENSITY, -ROUGH and -CURV take it): without one it is left out
		if ( !commandCell.isEmpty() )
		{
			if ( command.isEmpty() ) out.dropped << radiusLabel + QStringLiteral( " (a radius with no command)" );
			else if ( !commandRadius.isUndefined() && !commandRadius.isNull() )
				( *action )[commandCell] = QStringLiteral( "%1 %2" ).arg( command, jsonText( commandRadius ) );
			else if ( command.compare( QLatin1String( "-C2C_DIST" ), Qt::CaseInsensitive ) == 0 ) ( *action )[commandCell] = command;
			else out.dropped << commandLabel + QStringLiteral( " (Leica's %1 needs the radius after it: radius_m)" ).arg( command );
		}
	}
	return out;
}

// ---------------------------------------------------------------------------
// Leica json -> shared json
// ---------------------------------------------------------------------------
QJsonArray FromLeica( const Folder& f, const QList<QJsonObject>& actions, QStringList* notes )
{
	QJsonArray out;
	// the shared DTM job (its Leica call dsm_to_dtm with no fixed keys): the step before a map whose Leica call makes the DTM
	// itself (terrain)
	const Job* dtmJob = nullptr;
	for ( const Job& j : f.jobs )
		if ( !dtmJob && j.problem.isEmpty() && j.leicaSteps.isEmpty() && LeicaOperation( j.leicaName ) == QLatin1String( "dsm_to_dtm" ) ) dtmJob = &j;
	// (a list of one value: that value - "save_as": ["tif"] is the GeoTIFF)
	auto single = []( const QJsonValue& v ) { return v.isArray() && v.toArray().size() == 1 ? v.toArray().at( 0 ) : v; };
	for ( const QJsonObject& raw : actions )
	{
		QJsonObject a = raw;
		a.remove( "_from" );
		const QString op = LeicaOperation( a.value( "operation" ).toString() );
		// the shared job whose Leica call this is: the one whose fixed keys match the most, then the one whose settings take the
		// most of the call's other keys ("display" is both the view and the background: {"background": "black"} is the latter)
		const Job* best      = nullptr;
		int        bestFixed = -1, bestTaken = -1;
		for ( const Job& j : f.jobs )
		{
			if ( !j.problem.isEmpty() || j.leicaCant() ) continue;
			const QJsonObject first = j.leicaSteps.isEmpty() ? QJsonObject{ { "operation", j.leicaName } } : j.leicaSteps[0].toObject();
			if ( first.contains( "merge_into_previous" ) ) continue;
			if ( LeicaOperation( first.value( "operation" ).toString() ) != op ) continue;
			int  fixed = 0;
			bool fits  = true;
			for ( auto it = first.begin(); it != first.end(); ++it )
			{
				if ( it.key() == QLatin1String( "operation" ) ) continue;
				// (a fixed key the call leaves out fits when it is what Leica does anyway: compare's "align": true - its own
				// "change detection" lines the scans up first unless told not to)
				if ( !a.contains( it.key() ) && leicaDoesAnyway( op, it.key(), it.value() ) ) continue;
				if ( !a.contains( it.key() ) || !same( a.value( it.key() ), it.value() ) ) { fits = false; break; }
				++fixed;
			}
			if ( !fits ) continue;
			int taken = 0;
			for ( auto it = a.begin(); it != a.end(); ++it )
			{
				if ( first.contains( it.key() ) ) continue;
				for ( const Setting& s : j.settings )
					if ( s.problem.isEmpty() && parseCell( s.leicaCell ).ok && parseCell( s.leicaCell ).name == it.key() ) { ++taken; break; }
			}
			if ( fixed > bestFixed || ( fixed == bestFixed && taken > bestTaken ) ) { best = &j; bestFixed = fixed; bestTaken = taken; }
		}
		// a build of one part is the shared add_shape (its settings the part's: "(= the one part's type)", "(= the part's size
		// [x, y, z]: x)"...), not add_shapes - "add a 2 m cube on the ground at 10,5" came back as add_shapes
		const Job* onePart = nullptr;
		QString    partKey;
		for ( auto it = a.begin(); it != a.end() && best; ++it )
		{
			if ( !it.value().isArray() || it.value().toArray().size() != 1 || leicaItemKeys( op, it.key() ).isEmpty() ) continue;
			for ( const Job& j : f.jobs )
			{
				if ( !j.problem.isEmpty() || j.leicaCant() || LeicaOperation( j.leicaName ) != op ) continue;
				for ( const Setting& s : j.settings )
				{
					const Cell c = parseCell( s.leicaCell );
					QString    key;
					int        index = -1;
					if ( !onePart && s.problem.isEmpty() && c.ok && c.name == it.key() && conversionOf( c.note ) == Conversion::Part && partTarget( c.note, key, index ) )
					{
						onePart = &j;
						partKey = it.key();
					}
				}
			}
		}
		if ( onePart ) best = onePart;
		if ( !best )
		{
			if ( notes ) *notes << QStringLiteral( "no shared job for Leica's %1" ).arg( a.value( "operation" ).toString() );
			out.append( QJsonObject{ { "job", QString( QStringLiteral( "?" ) + a.value( "operation" ).toString() ) } } );
			continue;
		}
		QJsonObject shared{ { "job", best->name } };
		QSet<QString> used{ QStringLiteral( "operation" ) };
		if ( onePart )
		{
			// the part's keys back into the job's settings (its type through the shape map, a size or a position by its x, y, z)
			const QJsonObject part = a.value( partKey ).toArray().at( 0 ).toObject();
			for ( const Setting& s : best->settings )
			{
				const Cell c = parseCell( s.leicaCell );
				QString    key;
				int        index = -1;
				if ( !s.problem.isEmpty() || !c.ok || c.name != partKey || conversionOf( c.note ) != Conversion::Part || !partTarget( c.note, key, index ) ) continue;
				if ( !part.contains( key ) ) continue;
				QJsonValue v = part.value( key );
				if ( index >= 0 )
				{
					if ( !v.isArray() || v.toArray().size() <= index ) continue;
					v = v.toArray().at( index );
				}
				if ( c.hasMap )
				{
					bool found = false;
					for ( const auto& pair : c.map )
						if ( pair.second.compare( jsonText( v ), Qt::CaseInsensitive ) == 0 ) { v = pair.first; found = true; break; }
					if ( !found ) { if ( notes ) *notes << QStringLiteral( "Leica's part %1=%2: no shared value" ).arg( key, jsonText( v ) ); continue; }
				}
				shared[s.name] = v;
			}
			for ( auto ik = part.begin(); ik != part.end(); ++ik )
			{
				bool taken = false;
				for ( const Setting& s : best->settings )
				{
					const Cell c = parseCell( s.leicaCell );
					QString    key;
					int        index = -1;
					taken = taken || ( s.problem.isEmpty() && c.ok && c.name == partKey && conversionOf( c.note ) == Conversion::Part && partTarget( c.note, key, index ) && key == ik.key() );
				}
				if ( !taken && notes ) *notes << QStringLiteral( "Leica's part %1 (%2) has no shared setting" ).arg( ik.key(), jsonText( ik.value() ) );
			}
			used.insert( partKey );
		}
		{
			const QJsonObject first = best->leicaSteps.isEmpty() ? QJsonObject{ { "operation", best->leicaName } } : best->leicaSteps[0].toObject();
			for ( auto it = first.begin(); it != first.end(); ++it ) used.insert( it.key() );
		}
		// a save of what the last job made (opSave's target "newest") is the shared save of the newest result
		const bool newestSave = op == QLatin1String( "save" ) && a.value( "target" ).toString() == QLatin1String( "newest" );
		if ( newestSave ) used.insert( QStringLiteral( "target" ) );
		// one Leica key through a job's cells into that job's shared setting; false when none of its settings takes the key (a
		// value with no shared one, or one that is not turned back, is noted and counts as taken)
		auto takeKey = [&]( const Job& job, const QString& key, const QJsonValue& value, QJsonObject& into ) -> bool
		{
			const Setting* match = nullptr;
			Cell           cell;
			for ( const Setting& s : job.settings )
			{
				const Cell c = parseCell( s.leicaCell );
				if ( s.problem.isEmpty() && c.ok && c.name == key ) { match = &s; cell = c; break; }
			}
			if ( !match ) return false;
			QJsonValue v = value;
			if ( cell.hasMap )
			{
				bool found = false;
				for ( const auto& pair : cell.map )
				{
					if ( pair.second == QLatin1String( "-" ) || !same( single( v ), leicaValue( pair.second, leicaKeyType( op, cell.name ) ) ) ) continue;
					v     = match->type == QLatin1String( "boolean" ) ? leicaValue( pair.first, "bool" ) : leicaValue( pair.first, match->type == QLatin1String( "number" ) ? "number" : "text" );
					found = true;
					break;
				}
				if ( !found ) { if ( notes ) *notes << QStringLiteral( "Leica's %1=%2: no shared value" ).arg( key, jsonText( value ) ); return true; }
			}
			switch ( conversionOf( cell.note ) )
			{
				case Conversion::AlwaysTrue: if ( notes ) *notes << QStringLiteral( "Leica's %1: not turned back (%2)" ).arg( key, cell.note.left( 40 ) ); return true;
				case Conversion::OneOfList: v = QJsonArray{ v }; break;
				case Conversion::AsList: if ( v.isArray() && v.toArray().size() == 1 ) v = v.toArray().at( 0 ); break;
				case Conversion::Zoom: return true; // (a view's zoom: no shared value to turn back)
				default: break;
			}
			// build's parts: each item's keys as the shared parts' (type -> shape, size -> size_m, radius -> radius_m, height ->
			// height_m, pos -> centre_m)
			if ( v.isArray() && !leicaItemKeys( op, key ).isEmpty() )
			{
				QJsonArray items;
				for ( const QJsonValue& item : v.toArray() )
				{
					const QJsonObject o = item.toObject();
					QJsonObject       renamed;
					for ( auto ik = o.begin(); ik != o.end(); ++ik )
					{
						QString name = ik.key();
						for ( const auto& pair : sharedPartKeys() )
							if ( pair.second == name ) name = pair.first;
						renamed[name] = ik.value();
					}
					items.append( renamed );
				}
				v = items;
			}
			if ( match->type == QLatin1String( "boolean" ) && !v.isBool() ) v = leicaValue( jsonText( v ), "bool" );
			into[match->name] = v;
			return true;
		};
		// (with mode two_clouds: the call's mode is said by the reference)
		for ( const Setting& s : best->settings )
			if ( s.problem.isEmpty() && conversionOf( parseCell( s.leicaCell ).note ) == Conversion::TwoClouds && a.contains( parseCell( s.leicaCell ).name ) )
				used.insert( QStringLiteral( "mode" ) );
		// a call that makes its DTM itself (terrain: the hillshade, slope and elevation maps): the shared DTM step before the map,
		// with the DTM's settings the call has that the map's job does not take (the cloth, the stiffness, the file's classes) -
		// not when the selected cloud is the DTM already (source cloud / dtm)
		QJsonObject dtmStep;
		if ( makesItsOwnDtm( op ) && dtmJob && best != dtmJob && a.value( "source" ).toString().toLower() != QLatin1String( "cloud" )
		     && a.value( "source" ).toString().toLower() != QLatin1String( "dtm" ) )
		{
			dtmStep = QJsonObject{ { "job", dtmJob->name } };
			for ( auto it = a.begin(); it != a.end(); ++it )
			{
				if ( used.contains( it.key() ) ) continue;
				bool mapTakes = false;
				for ( const Setting& s : best->settings ) mapTakes = mapTakes || ( s.problem.isEmpty() && parseCell( s.leicaCell ).ok && parseCell( s.leicaCell ).name == it.key() );
				if ( !mapTakes && takeKey( *dtmJob, it.key(), it.value(), dtmStep ) ) used.insert( it.key() );
			}
		}
		// slice: Leica's mode, height and thickness are the shared bottom and top (min_z_m, max_z_m; opSlice's defaults: keep_slice,
		// 0.1 m thick)
		{
			const Setting* low  = nullptr;
			const Setting* high = nullptr;
			QString        heightKey;
			for ( const Setting& s : best->settings )
			{
				const Cell c = parseCell( s.leicaCell );
				if ( !s.problem.isEmpty() || !c.ok ) continue;
				if ( conversionOf( c.note ) == Conversion::SliceLow ) { low = &s; heightKey = c.name; }
				if ( conversionOf( c.note ) == Conversion::SliceHigh ) { high = &s; heightKey = c.name; }
			}
			if ( low && high && a.contains( heightKey ) )
			{
				const QString mode = a.value( "mode" ).toString( QStringLiteral( "keep_slice" ) ).toLower();
				const double  h = a.value( heightKey ).toDouble(), t = a.value( "thickness" ).toDouble( 0.1 );
				if ( mode == QLatin1String( "remove_below" ) ) shared[low->name] = h;
				else if ( mode == QLatin1String( "remove_above" ) ) shared[high->name] = h;
				else if ( mode == QLatin1String( "keep_slice" ) ) { shared[low->name] = h - t / 2.0; shared[high->name] = h + t / 2.0; }
				else if ( notes ) *notes << QStringLiteral( "Leica's slice mode %1: no shared value" ).arg( mode );
				used << QStringLiteral( "mode" ) << heightKey << QStringLiteral( "thickness" );
			}
		}
		// cloud_attribute: the command line back into the command (its map's longest command the line starts with) and the
		// radius after it
		{
			const Setting* what   = nullptr;
			const Setting* radius = nullptr;
			const Setting* reference = nullptr;
			Cell           whatCell;
			for ( const Setting& s : best->settings )
			{
				const Cell c = parseCell( s.leicaCell );
				if ( !s.problem.isEmpty() || !c.ok ) continue;
				if ( conversionOf( c.note ) == Conversion::Command ) { what = &s; whatCell = c; }
				if ( conversionOf( c.note ) == Conversion::CommandRadius ) radius = &s;
				if ( conversionOf( c.note ) == Conversion::Reference ) reference = &s;
			}
			if ( reference && a.contains( "reference" ) )
			{
				shared[reference->name] = a.value( "reference" );
				used.insert( QStringLiteral( "reference" ) );
			}
			if ( what && a.contains( whatCell.name ) )
			{
				QString line = jsonText( a.value( whatCell.name ) ).trimmed();
				// (the distances to a model: "-C2M_DIST", when the cell says so - "distances to a mesh: -C2M_DIST")
				if ( whatCell.note.contains( QLatin1String( "-C2M_DIST" ), Qt::CaseInsensitive ) && line.startsWith( QLatin1String( "-C2M_DIST" ), Qt::CaseInsensitive ) )
					line = QStringLiteral( "-C2C_DIST" ) + line.mid( 9 );
				QString       shared1, rest;
				int           longest = 0;
				for ( const auto& pair : whatCell.map )
					if ( pair.second.size() > longest && line.startsWith( pair.second, Qt::CaseInsensitive )
					     && ( line.size() == pair.second.size() || line.at( pair.second.size() ).isSpace() ) )
					{
						shared1 = pair.first;
						rest    = line.mid( pair.second.size() ).trimmed();
						longest = static_cast<int>( pair.second.size() );
					}
				if ( shared1.isEmpty() ) { if ( notes ) *notes << QStringLiteral( "Leica's %1 \"%2\": no shared command" ).arg( whatCell.name, line ); }
				else
				{
					shared[what->name] = shared1;
					bool number = false;
					const double r = rest.toDouble( &number );
					if ( number && radius ) shared[radius->name] = r;
					else if ( !rest.isEmpty() && notes ) *notes << QStringLiteral( "Leica's %1: \"%2\" after the command has no shared setting" ).arg( whatCell.name, rest );
				}
				used.insert( whatCell.name );
			}
		}
		// a job merged into this call (the contours in a DTM: its contour_interval): a step of its own after it
		QJsonArray merged;
		for ( const Job& j : f.jobs )
		{
			if ( !j.problem.isEmpty() || j.leicaSteps.isEmpty() ) continue;
			const QJsonObject first = j.leicaSteps[0].toObject();
			if ( !first.contains( "merge_into_previous" ) || LeicaOperation( first.value( "merge_into_previous" ).toString() ) != op ) continue;
			const QString key = first.value( "setting" ).toString();
			if ( !a.contains( key ) || same( a.value( key ), QJsonValue( 0 ) ) ) continue;
			QJsonObject step{ { "job", j.name }, { "input", "previous" } };
			for ( const Setting& s : j.settings )
			{
				const Cell c = parseCell( s.leicaCell );
				if ( !s.problem.isEmpty() || !c.ok || !a.contains( c.name ) ) continue;
				QJsonValue v = a.value( c.name );
				if ( c.hasMap )
				{
					bool found = false;
					for ( const auto& pair : c.map ) if ( same( single( v ), leicaValue( pair.second, leicaKeyType( op, c.name ) ) ) ) { v = leicaValue( pair.first, s.type == QLatin1String( "number" ) ? "number" : "text" ); found = true; break; }
					if ( !found ) continue;
				}
				step[s.name] = v;
				used.insert( c.name );
			}
			merged.append( step );
		}
		// a job's own "save_as" that its shared job has no setting for: the shared files' "save" step after it ("remove the trees,
		// then save it as laz" is one Leica call: filter_trees with save_as)
		QJsonArray saves;
		{
			bool mapped = false;
			for ( const Setting& s : best->settings ) mapped = mapped || ( s.problem.isEmpty() && parseCell( s.leicaCell ).ok && parseCell( s.leicaCell ).name == QLatin1String( "save_as" ) );
			if ( !mapped && !used.contains( QStringLiteral( "save_as" ) ) && a.contains( "save_as" ) && f.job( QStringLiteral( "save" ) ) )
			{
				const QJsonValue formats = a.value( "save_as" );
				for ( const QJsonValue& v : formats.isArray() ? formats.toArray() : QJsonArray{ formats } )
				{
					QJsonObject save{ { "job", "save" }, { "input", "previous" }, { "format", v.toString() } };
					if ( a.contains( "epsg" ) && !best->setting( QStringLiteral( "epsg" ) ) ) save["epsg"] = a.value( "epsg" );
					saves.append( save );
				}
				used.insert( QStringLiteral( "save_as" ) );
				if ( !saves.isEmpty() && saves[0].toObject().contains( "epsg" ) ) used.insert( QStringLiteral( "epsg" ) );
			}
		}
		// the other keys, through the job's cells
		for ( auto it = a.begin(); it != a.end(); ++it )
		{
			if ( used.contains( it.key() ) ) continue;
			if ( !takeKey( *best, it.key(), it.value(), shared ) && notes )
				*notes << QStringLiteral( "Leica's %1 (%2) has no shared setting" ).arg( it.key(), jsonText( it.value() ) );
		}
		if ( !dtmStep.isEmpty() )
		{
			if ( !out.isEmpty() ) dtmStep["input"] = QStringLiteral( "previous" );
			out.append( dtmStep );
		}
		if ( !out.isEmpty() ) shared["input"] = QStringLiteral( "previous" );
		if ( newestSave ) shared["input"] = QStringLiteral( "newest" );
		out.append( shared );
		for ( const QJsonValue& m : merged ) out.append( m );
		for ( const QJsonValue& s : saves ) out.append( s );
	}
	return out;
}

QString Compare( const Folder& f, const QJsonValue& expected, const QJsonArray& got )
{
	const QJsonArray want = expected.isArray() ? expected.toArray() : QJsonArray{ expected };
	QStringList jobsWanted, jobsGot;
	for ( const QJsonValue& v : want ) jobsWanted << v.toObject().value( "job" ).toString();
	for ( const QJsonValue& v : got ) jobsGot << v.toObject().value( "job" ).toString();
	if ( jobsWanted != jobsGot ) return QStringLiteral( "jobs %1, expected %2" ).arg( jobsGot.join( " + " ), jobsWanted.join( " + " ) );
	QStringList problems;
	for ( int i = 0; i < want.size(); ++i )
	{
		const QJsonObject e = want[i].toObject(), g = got[i].toObject();
		const Job* j = f.job( e.value( "job" ).toString() );
		for ( auto it = e.begin(); it != e.end(); ++it )
		{
			if ( it.key() == QLatin1String( "job" ) || it.key() == QLatin1String( "input" ) || it.key() == QLatin1String( "target" ) ) continue;
			if ( !g.contains( it.key() ) )
			{
				// a setting asked for at its default value: the same, when Leica has a cell for it (with none, Leica can't: listed);
				// a "-{a:-}" cell: the same when the value is one Leica does anyway
				const Setting* s = j ? j->setting( it.key() ) : nullptr;
				const Cell     c = s ? parseCell( s->leicaCell ) : Cell();
				if ( s && s->problem.isEmpty() && c.ok && c.none() )
				{
					bool anyway = false;
					for ( const auto& pair : c.map ) anyway = anyway || pair.first.compare( jsonText( it.value() ), Qt::CaseInsensitive ) == 0;
					if ( anyway ) continue;
				}
				else if ( s && s->problem.isEmpty() && c.ok && !s->defaultValue.isEmpty() && same( it.value(), QJsonValue( s->defaultValue ) ) ) continue;
				problems << QStringLiteral( "%1 missing (expected %2)" ).arg( it.key(), jsonText( it.value() ) );
			}
			else if ( !same( it.value(), g.value( it.key() ) ) )
				problems << QStringLiteral( "%1=%2, expected %3" ).arg( it.key(), jsonText( g.value( it.key() ) ), jsonText( it.value() ) );
		}
		for ( auto it = g.begin(); it != g.end(); ++it )
		{
			if ( it.key() == QLatin1String( "job" ) || it.key() == QLatin1String( "input" ) || e.contains( it.key() ) ) continue;
			const Setting* s = j ? j->setting( it.key() ) : nullptr;
			if ( s && !s->defaultValue.isEmpty() && same( it.value(), QJsonValue( s->defaultValue ) ) ) continue;
			problems << QStringLiteral( "%1=%2 not expected" ).arg( it.key(), jsonText( it.value() ) );
		}
	}
	return problems.join( "; " );
}

// ---------------------------------------------------------------------------
// What Leica runs word for word, and what the AI is told
// ---------------------------------------------------------------------------
QList<LocalExample> LocalExamples( const Folder& f, QStringList* noRun, QStringList* left )
{
	QList<LocalExample> out;
	for ( const Example& e : f.examples )
	{
		if ( e.answer.startsWith( QLatin1String( "ASK:" ) ) || e.answer.startsWith( QLatin1String( "WORDS:" ) ) )
		{
			if ( noRun ) *noRun << e.request; // (for the AI only: never a run here)
			continue;
		}
		const Leica l = ToLeica( f, QJsonDocument::fromJson( e.answer.toUtf8() ).isArray() ? QJsonValue( QJsonDocument::fromJson( e.answer.toUtf8() ).array() )
		                                                                                     : QJsonValue( QJsonDocument::fromJson( e.answer.toUtf8() ).object() ) );
		if ( !l.cant.isEmpty() ) { if ( left ) *left << QStringLiteral( "'%1': %2" ).arg( e.request, l.cant ); continue; }
		if ( !l.dropped.isEmpty() ) { if ( left ) *left << QStringLiteral( "'%1': Leica can't take %2" ).arg( e.request, l.dropped.join( ", " ) ); continue; }
		if ( l.actions.size() != 1 )
		{
			// (until Leica runs several jobs from one answer - the AI plan's step 8 - the AI gets it as a rule)
			if ( left ) *left << QStringLiteral( "'%1': %2 Leica calls, not merged into one" ).arg( e.request ).arg( l.actions.size() );
			continue;
		}
		out << LocalExample{ e.request, l.actions.first() };
	}
	return out;
}

QString TextForAi( const Folder& f, int* stripped )
{
	if ( stripped ) *stripped = 0;
	if ( !f.ok ) return QString();
	QString text = QStringLiteral( "\n\nShared CloudMapper rules (VERSION %1; the same in Leica Cloud Mapper and PostTerra CloudMapper - where they and "
	                               "the instructions above disagree, these rules win):\n%2\n" )
	                   .arg( f.version ).arg( f.rules );
	// each job and setting by what it means, in this application's json
	QString meanings, cant, words, several;
	for ( const Job& j : f.jobs )
	{
		if ( !j.problem.isEmpty() ) continue;
		if ( j.leicaCant() )
		{
			// "Leica can't do <meaning>", and the closest job when the job's notes name one (code references taken out)
			QString closest;
			const QRegularExpressionMatch m = QRegularExpression( QStringLiteral( "[^.;]*\\bclosest\\b[^.;]*" ), QRegularExpression::CaseInsensitiveOption ).match( j.notes );
			if ( m.hasMatch() )
			{
				bool cut = false;
				closest = StripCodeRefs( m.captured( 0 ).trimmed(), &cut );
				if ( cut && stripped ) ++*stripped;
			}
			cant += QStringLiteral( "- Leica can't do %1 (%2)%3\n" ).arg( j.name, j.meaning.trimmed().remove( QRegularExpression( "\\.$" ) ),
			                                                             closest.isEmpty() ? QStringLiteral( "." ) : QStringLiteral( ". %1." ).arg( closest ) );
			continue;
		}
		const Leica l = ToLeica( f, QJsonObject{ { "job", j.name } } );
		if ( !l.cant.isEmpty() || l.actions.isEmpty() ) continue;
		QStringList calls;
		for ( const QJsonObject& a : l.actions ) calls << compact( a );
		meanings += QStringLiteral( "- %1: %2\n" ).arg( calls.join( " then " ), j.meaning );
		for ( const Setting& s : j.settings )
		{
			if ( !s.problem.isEmpty() || s.leicaCell.isEmpty() || s.type == QLatin1String( "result" ) ) continue;
			const Cell c = parseCell( s.leicaCell );
			if ( !c.ok ) continue;
			// (slice's two heights, add_shape's part keys and cloud_attribute's command and radius are one Leica key each -
			// "height", "parts", "commands" - that Leica's own
			// instructions above describe: not listed here, where they would read as several meanings of one key)
			const Conversion how = conversionOf( c.note );
			if ( how == Conversion::SliceLow || how == Conversion::SliceHigh || how == Conversion::Part || how == Conversion::Command
			     || how == Conversion::CommandRadius || c.none() )
				continue;
			meanings += QStringLiteral( "    \"%1\": %2\n" ).arg( c.name, s.meaning );
		}
	}
	for ( const Example& e : f.examples )
	{
		if ( e.answer.startsWith( QLatin1String( "ASK:" ) ) || e.answer.startsWith( QLatin1String( "WORDS:" ) ) )
		{
			words += QStringLiteral( "- for '%1': %2 Run nothing.\n" ).arg( e.request, e.answer );
			continue;
		}
		const QJsonDocument doc = QJsonDocument::fromJson( e.answer.toUtf8() );
		const Leica l = ToLeica( f, doc.isArray() ? QJsonValue( doc.array() ) : QJsonValue( doc.object() ) );
		if ( l.cant.isEmpty() && l.dropped.isEmpty() && l.actions.size() > 1 )
		{
			QStringList calls;
			for ( const QJsonObject& a : l.actions ) calls << compact( a );
			several += QStringLiteral( "- for '%1': these jobs in order: %2\n" ).arg( e.request, calls.join( ", then " ) );
		}
	}
	if ( !meanings.isEmpty() ) text += QStringLiteral( "\nThe shared jobs, in this application's json (the operation and its fixed keys), and what their keys mean:\n" ) + meanings;
	if ( !cant.isEmpty() ) text += QStringLiteral( "\nShared jobs Leica Cloud Mapper can't do (say so in one line and name the closest job):\n" ) + cant;
	if ( !words.isEmpty() ) text += QStringLiteral( "\nAnswer these in words or ask back, as given:\n" ) + words;
	if ( !several.isEmpty() ) text += QStringLiteral( "\nRequests that are several jobs:\n" ) + several;
	return text;
}

// ---------------------------------------------------------------------------
// The shared tests
// ---------------------------------------------------------------------------
// ---- the agreed scoring of the shared tests (both apps' runners, 18 Nov 2026) ----
namespace
{
	//! A setting that only names which entity the job works on (the agreed rule 2: compare's before / after, sections' line
	//! and surface, the names of what to measure, move or organise, cloud_attribute's reference, transform's same_as)
	bool namesEntity( const Job& j, const Setting& s )
	{
		const QString m = s.meaning.trimmed();
		return m.startsWith( QLatin1String( "Name of" ), Qt::CaseInsensitive ) || m.startsWith( QLatin1String( "The entities" ), Qt::CaseInsensitive )
		       || m.contains( QLatin1String( "(left out: the selection)" ), Qt::CaseInsensitive )
		       || ( j.name == QLatin1String( "sections" ) && ( s.name == QLatin1String( "line" ) || s.name == QLatin1String( "surface" ) ) )
		       || ( j.name == QLatin1String( "cloud_attribute" ) && s.name == QLatin1String( "reference" ) )
		       || ( j.name == QLatin1String( "transform" ) && s.name == QLatin1String( "same_as" ) );
	}

	//! building_from_photo's settings read off the picture when the user does not give them (the agreed rule 4: storeys,
	//! sizes, roof, facade)
	bool photoEstimate( const Setting& s )
	{
		static const QStringList names{ "storeys", "width_m", "depth_m", "storey_height_m", "roof", "roof_height_m" };
		return names.contains( s.name ) || s.name.startsWith( QLatin1String( "facade" ) ) || s.name.startsWith( QLatin1String( "roof" ) );
	}

	//! The user gave this value: it is in the request, as a number ("3", "3.0") or as its words ("gable", "hip roof")
	bool givenIn( const QString& request, const QJsonValue& value )
	{
		if ( value.isDouble() )
		{
			const double v = value.toDouble();
			const QRegularExpression number( QStringLiteral( "(?<![\\d.])(\\d+(?:\\.\\d+)?)(?![\\d.])" ) );
			for ( QRegularExpressionMatchIterator it = number.globalMatch( request ); it.hasNext(); )
				if ( std::fabs( it.next().captured( 1 ).toDouble() - v ) < 1e-9 ) return true;
			return false;
		}
		const QString text = jsonText( value ).trimmed();
		if ( text.isEmpty() ) return false;
		return QRegularExpression( QStringLiteral( "\\b%1\\b" ).arg( QRegularExpression::escape( text ).replace( QLatin1Char( '_' ), QStringLiteral( "[ _-]" ) ) ),
		                           QRegularExpression::CaseInsensitiveOption )
		    .match( request )
		    .hasMatch();
	}

	//! The expected answer and Leica's, made comparable by the agreed rules 1, 2 and 4 (3 is the caller's: a job with no Leica
	//! cell). 1: a setting with no Leica cell, or one the loader left out, is taken out of the expected answer. 2: a setting
	//! that only names which entity passes when Leica leaves it out. 4: in building_from_photo a setting the user did not give
	//! (read off the picture) is an estimate and is not compared, either side. 'rules' gets the rules that took something out
	void rescore( const Folder& f, QJsonValue& expected, QJsonArray& got, const QString& request, QSet<int>& rules )
	{
		QJsonArray want = expected.isArray() ? expected.toArray() : QJsonArray{ expected };
		for ( int i = 0; i < want.size(); ++i )
		{
			QJsonObject e = want[i].toObject();
			const Job* j = f.job( e.value( "job" ).toString() );
			if ( !j ) continue;
			const bool sameJob = i < got.size() && got[i].toObject().value( "job" ).toString() == j->name;
			QJsonObject g = sameJob ? got[i].toObject() : QJsonObject();
			const QStringList keys = e.keys();
			for ( const QString& k : keys )
			{
				if ( k == QLatin1String( "job" ) || k == QLatin1String( "input" ) || k == QLatin1String( "target" ) ) continue;
				const Setting* s = j->setting( k );
				if ( !s || !s->problem.isEmpty() || s->leicaCell.isEmpty() ) { e.remove( k ); rules.insert( 1 ); continue; }
				if ( sameJob && !g.contains( k ) && namesEntity( *j, *s ) ) { e.remove( k ); rules.insert( 2 ); continue; }
				if ( j->name == QLatin1String( "building_from_photo" ) && photoEstimate( *s ) && !givenIn( request, e.value( k ) ) ) { e.remove( k ); rules.insert( 4 ); }
			}
			if ( sameJob && j->name == QLatin1String( "building_from_photo" ) )
			{
				const QStringList gotKeys = g.keys();
				for ( const QString& k : gotKeys )
				{
					const Setting* s = j->setting( k );
					if ( s && photoEstimate( *s ) && !e.contains( k ) && !givenIn( request, g.value( k ) ) ) { g.remove( k ); rules.insert( 4 ); }
				}
				got[i] = g;
			}
			want[i] = e;
		}
		expected = expected.isArray() ? QJsonValue( want ) : want.first();
	}

	QString rulesText( const QSet<int>& rules )
	{
		QList<int> r = rules.values();
		std::sort( r.begin(), r.end() );
		QStringList t;
		for ( int n : r ) t << QString::number( n );
		return t.isEmpty() ? QString() : QStringLiteral( "rule%1 %2" ).arg( t.size() > 1 ? "s" : "", t.join( ", " ) );
	}
}

QString RunTests( const Folder& f, const QString& testsPath, const std::function<QString( const QString& )>& route,
                  const std::function<QString( const QString&, const QString& )>& routeWithFolder )
{
	QStringList out;
	int pass = 0, fail = 0, ai = 0;
	int oldPass = 0, oldFail = 0, oldAi = 0; // (the scoring before the agreed rules, for comparison)
	const QString aiText = TextForAi( f );
	out << QStringLiteral( "SHARED AI %1 from %2%3" ).arg( Status( f, QString() ), QDir::toNativeSeparators( f.dir ),
	                                                      f.warnings.isEmpty() ? QString() : QStringLiteral( " (%1 cells or lines left out)" ).arg( f.warnings.size() ) );
	for ( const QString& w : f.warnings ) out << QStringLiteral( "  left out: %1" ).arg( w );
	// ---- the tests ----
	QFile file( testsPath );
	if ( !file.open( QIODevice::ReadOnly ) )
	{
		out << QStringLiteral( "Tests cannot be read: %1" ).arg( testsPath ) << QStringLiteral( "FAILED 1" );
		return out.join( '\n' );
	}
	QStringList lines = QString::fromUtf8( file.readAll() ).remove( '\r' ).split( '\n' );
	if ( !lines.isEmpty() && lines[0].startsWith( QChar( 0xFEFF ) ) ) lines[0].remove( 0, 1 );
	const QStringList head = lines.value( 0 ).split( '\t' );
	const int cId = static_cast<int>( head.indexOf( "id" ) ), cRequest = static_cast<int>( head.indexOf( "request" ) ), cExpected = static_cast<int>( head.indexOf( "expected" ) );
	out << QStringLiteral( "TESTS (id | request | result | why)" );
	for ( int i = 1; i < lines.size(); ++i )
	{
		const QStringList c = lines[i].split( '\t' );
		if ( lines[i].trimmed().isEmpty() || cRequest < 0 || cExpected < 0 || c.size() <= std::max( cRequest, cExpected ) ) continue;
		const QString id = cId >= 0 ? c.value( cId ) : QString::number( i ), request = c[cRequest].trimmed(), expected = c[cExpected].trimmed();
		const QString leica = route( request );
		QJsonObject action = QJsonDocument::fromJson( leica.toUtf8() ).object();
		const QString from = action.value( "_from" ).toString();
		auto row = [&]( const QString& result, const QString& why ) { out << QStringLiteral( "%1 | %2 | %3 | %4" ).arg( id, request, result, why ); };
		if ( expected.startsWith( QLatin1String( "ASK:" ) ) || expected.startsWith( QLatin1String( "WORDS:" ) ) )
		{
			if ( leica.isEmpty() ) { ++pass; ++oldPass; row( QStringLiteral( "PASS" ), QStringLiteral( "no job here: the AI answers (%1)" ).arg( expected.section( ':', 0, 0 ) ) ); }
			else { ++fail; ++oldFail; row( QStringLiteral( "FAIL" ), QStringLiteral( "a Leica routing gap: runs %1 here, should %2" ).arg( leica, expected.startsWith( QLatin1String( "ASK:" ) ) ? "ask" : "answer in words" ) ); }
			continue;
		}
		const QJsonDocument want = QJsonDocument::fromJson( expected.toUtf8() );
		const QJsonValue wanted = want.isArray() ? QJsonValue( want.array() ) : QJsonValue( want.object() );
		const Leica asLeica = ToLeica( f, wanted );
		// the agreed rule 3: a job with no Leica cell expects Leica's "can't" in words, naming its closest job (what the AI is
		// told: "Leica can't do <job> (...). <the closest>.")
		QString cantJob;
		if ( asLeica.cant.startsWith( QLatin1String( "Leica can't do " ) ) ) cantJob = asLeica.cant.mid( 15 ).trimmed();
		QString cantLine;
		if ( !cantJob.isEmpty() )
			for ( const QString& l : aiText.split( '\n' ) )
				if ( l.startsWith( QStringLiteral( "- Leica can't do %1 (" ).arg( cantJob ) ) ) { cantLine = l; break; }
		const bool namesClosest = cantLine.contains( QLatin1String( "closest" ), Qt::CaseInsensitive );
		if ( leica.isEmpty() )
		{
			// only the cloud AI answers it here: with the mock AI, its expected answer as Leica would run it
			++oldAi;
			if ( !cantJob.isEmpty() )
			{
				// (rule 3: no job runs here, and the AI is told to say Leica can't and to name the closest job)
				if ( namesClosest ) { ++pass; row( QStringLiteral( "PASS" ), QStringLiteral( "no job here: the AI says Leica can't do %1 and names the closest (%2) [rule 3; old: AI]" ).arg( cantJob, cantLine.mid( 2 ) ) ); }
				else { ++fail; row( QStringLiteral( "FAIL" ), QStringLiteral( "the AI is told Leica can't do %1 but no closest job: the job's notes name none [rule 3; old: AI]" ).arg( cantJob ) ); }
				continue;
			}
			++ai;
			QStringList calls;
			for ( const QJsonObject& a : asLeica.actions ) calls << compact( a );
			row( QStringLiteral( "AI" ), !asLeica.cant.isEmpty() ? QStringLiteral( "the AI's answer cannot run in Leica: %1" ).arg( asLeica.cant )
			                             : !asLeica.dropped.isEmpty() ? QStringLiteral( "the AI's answer in Leica: %1, without %2" ).arg( calls.join( " then " ), asLeica.dropped.join( ", " ) )
			                                                          : QStringLiteral( "the AI's answer in Leica: %1" ).arg( calls.join( " then " ) ) );
			continue;
		}
		QStringList notes;
		action.remove( "_from" );
		QJsonArray back = FromLeica( f, { action }, &notes );
		const QString oldDiff = Compare( f, wanted, back );
		oldDiff.isEmpty() ? ++oldPass : ++oldFail;
		if ( !cantJob.isEmpty() )
		{
			++fail;
			row( QStringLiteral( "FAIL" ), QStringLiteral( "a Leica routing gap: runs %1 here; Leica can't do %2 and should say so%3 [rule 3]" )
			                                   .arg( compact( action ), cantJob, namesClosest ? QStringLiteral( " (%1)" ).arg( cantLine.mid( 2 ) ) : QString() ) );
			continue;
		}
		// the agreed rules 1, 2 and 4 on both answers
		QJsonValue rescored = wanted;
		QSet<int>  rules;
		rescore( f, rescored, back, request, rules );
		const QString diff = Compare( f, rescored, back );
		const QString ruleNote = rules.isEmpty() || diff.isEmpty() == oldDiff.isEmpty() ? QString()
		                         : QStringLiteral( " [%1; old: %2]" ).arg( rulesText( rules ), oldDiff.isEmpty() ? "PASS" : "FAIL" );
		if ( diff.isEmpty() ) { ++pass; row( QStringLiteral( "PASS" ), QStringLiteral( "%1%2%3" ).arg( compact( action ), from.isEmpty() ? QString() : QStringLiteral( " (%1)" ).arg( from ), ruleNote ) ); continue; }
		++fail;
		QString why;
		QStringList calls;
		for ( const QJsonObject& a : asLeica.actions ) calls << compact( a );
		if ( !asLeica.cant.isEmpty() || !asLeica.dropped.isEmpty() )
			why = QStringLiteral( "a Leica cell in Jobs.csv: %1" ).arg( !asLeica.cant.isEmpty() ? asLeica.cant : asLeica.dropped.join( ", " ) );
		else if ( notes.join( ' ' ).contains( QLatin1String( "no shared job" ) ) || notes.join( ' ' ).contains( QLatin1String( "not turned back" ) ) )
			why = QStringLiteral( "a translator limit: %1" ).arg( notes.join( "; " ) );
		else if ( asLeica.actions.size() > 1 && same( QJsonValue( asLeica.actions.last() ), QJsonValue( action ) ) )
			why = QStringLiteral( "a translator limit: Leica's one call %1 does what the shared answer's %2 jobs do (the jobs before it are inside it)" )
			          .arg( compact( action ) ).arg( asLeica.actions.size() );
		else
			why = QStringLiteral( "a Leica routing gap: %1 here, the shared answer is %2 in Leica" ).arg( compact( action ), calls.join( " then " ) );
		row( QStringLiteral( "FAIL" ), QStringLiteral( "%1 (%2)" ).arg( why, diff ) );
	}
	out << QStringLiteral( "tests: %1 pass, %2 fail, %3 for the AI only (the agreed scoring: rules 1-4)" ).arg( pass ).arg( fail ).arg( ai );
	out << QStringLiteral( "old scoring: %1 pass, %2 fail, %3 for the AI only" ).arg( oldPass ).arg( oldFail ).arg( oldAi );
	// ---- every example: shared -> Leica -> shared ----
	int same = 0, cant = 0, differ = 0;
	out << QStringLiteral( "ROUND TRIP of the examples (shared -> Leica -> shared)" );
	for ( const Example& e : f.examples )
	{
		if ( e.answer.startsWith( QLatin1String( "ASK:" ) ) || e.answer.startsWith( QLatin1String( "WORDS:" ) ) ) continue;
		const QJsonDocument doc = QJsonDocument::fromJson( e.answer.toUtf8() );
		const QJsonValue shared = doc.isArray() ? QJsonValue( doc.array() ) : QJsonValue( doc.object() );
		const Leica l = ToLeica( f, shared );
		if ( !l.cant.isEmpty() || !l.dropped.isEmpty() ) { ++cant; out << QStringLiteral( "  can't in Leica: '%1': %2" ).arg( e.request, !l.cant.isEmpty() ? l.cant : l.dropped.join( ", " ) ); continue; }
		const QString diff = Compare( f, shared, FromLeica( f, l.actions ) );
		if ( diff.isEmpty() ) ++same;
		else { ++differ; out << QStringLiteral( "  differs: '%1': %2" ).arg( e.request, diff ); }
	}
	out << QStringLiteral( "round trip: %1 the same, %2 can't in Leica, %3 differ" ).arg( same ).arg( cant ).arg( differ );
	// ---- a planted ASK example (a test copy of the folder) never runs a job here ----
	{
		QTemporaryDir copy;
		bool planted = copy.isValid();
		const QString plant = QStringLiteral( "flurble the gizmo for me" );
		for ( const char* name : { "AI script.txt", "Jobs.csv", "Examples.txt" } )
			planted = planted && QFile::copy( QDir( f.dir ).filePath( QString::fromLatin1( name ) ), QDir( copy.path() ).filePath( QString::fromLatin1( name ) ) );
		if ( planted )
		{
			QFile ex( QDir( copy.path() ).filePath( QStringLiteral( "Examples.txt" ) ) );
			ex.setPermissions( QFileDevice::ReadOwner | QFileDevice::WriteOwner );
			planted = ex.open( QIODevice::Append ) && ex.write( QStringLiteral( "\n%1 => ASK: Which gizmo?\n" ).arg( plant ).toUtf8() ) > 0;
			ex.close();
		}
		if ( !planted ) { ++fail; out << QStringLiteral( "PLANTED ASK: the test copy could not be made" ); }
		else
		{
			const Folder g = Load( copy.path() );
			QStringList noRun;
			const QList<LocalExample> local = LocalExamples( g, &noRun );
			bool asLocal = false;
			for ( const LocalExample& l : local ) asLocal = asLocal || l.request == plant;
			const QString routed = routeWithFolder( copy.path(), plant );
			const bool told = TextForAi( g ).contains( plant );
			const bool ok = g.ok && !asLocal && noRun.contains( plant ) && routed.isEmpty() && told;
			if ( !ok ) ++fail;
			out << QStringLiteral( "PLANTED ASK '%1': %2 (folder %3, a local example: %4, for the AI only: %5, routed here: %6, in the AI's text: %7)" )
			           .arg( plant, ok ? QStringLiteral( "PASS - runs no job" ) : QStringLiteral( "FAIL" ), g.ok ? "read" : "NOT READ", asLocal ? "YES" : "no",
			                 noRun.contains( plant ) ? "yes" : "NO", routed.isEmpty() ? QStringLiteral( "nothing" ) : routed, told ? "yes" : "NO" );
		}
	}
	// ---- planted rows in a test copy: a job and a setting of types this Leica does not know (a newer shared folder) and a
	// "-{value:-}" cell. The folder is still used; only those two rows are left out (and counted in the status); the "-" cell's
	// value runs with nothing sent and comes back as itself, another value is listed as one Leica can't take ----
	{
		QTemporaryDir copy;
		bool planted = copy.isValid();
		for ( const char* name : { "AI script.txt", "Jobs.csv", "Examples.txt" } )
			planted = planted && QFile::copy( QDir( f.dir ).filePath( QString::fromLatin1( name ) ), QDir( copy.path() ).filePath( QString::fromLatin1( name ) ) );
		if ( planted )
		{
			bool read = false;
			const QString csv = readText( copy.path(), QStringLiteral( "Jobs.csv" ), &read );
			const QList<QStringList> rows = read ? parseCsv( csv ) : QList<QStringList>();
			const QStringList head = rows.value( 0 );
			auto line = [&]( const QHash<QString, QString>& cells )
			{
				QStringList fields;
				for ( const QString& name : head )
				{
					QString v = cells.value( name.trimmed() );
					if ( v.contains( ',' ) || v.contains( '"' ) ) v = QLatin1Char( '"' ) + QString( v ).replace( QStringLiteral( "\"" ), QStringLiteral( "\"\"" ) ) + QLatin1Char( '"' );
					fields << v;
				}
				return fields.join( ',' );
			};
			const QString extra = QStringLiteral( "\n%1\n%2\n%3\n" )
			                          .arg( line( { { "shared_job", "planted_job" }, { "type", "workflow" }, { "meaning", "a planted job of a type this Leica does not know" } } ),
			                                line( { { "shared_job", "building_outline_3d" }, { "shared_setting", "planted_colour" }, { "type", "colour" },
			                                        { "meaning", "a planted setting of a type this Leica does not know" } } ),
			                                line( { { "shared_job", "building_outline_3d" }, { "shared_setting", "planted_which" }, { "type", "text" },
			                                        { "allowed values", "all|one" }, { "meaning", "a planted setting Leica does anyway at all" }, { "leica_setting", "-{all:-}" } } ) );
			QFile jobs( QDir( copy.path() ).filePath( QStringLiteral( "Jobs.csv" ) ) );
			jobs.setPermissions( QFileDevice::ReadOwner | QFileDevice::WriteOwner );
			planted = !head.isEmpty() && jobs.open( QIODevice::Append ) && jobs.write( extra.toUtf8() ) > 0;
			jobs.close();
		}
		if ( !planted ) { ++fail; out << QStringLiteral( "PLANTED ROWS: the test copy could not be made" ); }
		else
		{
			const Folder g = Load( copy.path() );
			QStringList items;
			const QString left = LeftOut( g, &items );
			const bool rowsOut = items.contains( QStringLiteral( "the job planted_job" ) ) && items.contains( QStringLiteral( "building_outline_3d's planted_colour" ) );
			const QJsonObject all{ { "job", "building_outline_3d" }, { "planted_which", "all" } };
			const Leica asAll = ToLeica( g, all ), asOne = ToLeica( g, QJsonObject{ { "job", "building_outline_3d" }, { "planted_which", "one" } } );
			const bool allRuns = asAll.cant.isEmpty() && asAll.dropped.isEmpty() && !asAll.actions.isEmpty() && !asAll.actions.first().contains( "-" )
			                     && Compare( g, all, FromLeica( g, asAll.actions ) ).isEmpty();
			const bool oneListed = !asOne.dropped.isEmpty();
			const bool ok = g.ok && rowsOut && allRuns && oneListed && Status( g, QString() ).contains( QStringLiteral( "not in this build" ) );
			if ( !ok ) ++fail;
			out << QStringLiteral( "PLANTED ROWS (a job and a setting of unknown types, a \"-{all:-}\" cell): %1 (folder %2, left out: %3, status \"%4\", "
			                       "\"all\" runs with nothing sent: %5, \"one\" listed: %6)" )
			           .arg( ok ? QStringLiteral( "PASS" ) : QStringLiteral( "FAIL" ), g.ok ? QStringLiteral( "used" ) : QStringLiteral( "NOT USED - " ) + g.errors.value( 0 ), left,
			                 Status( g, QString() ), allRuns ? QStringLiteral( "yes" ) : QStringLiteral( "NO" ), oneListed ? QStringLiteral( "yes" ) : QStringLiteral( "NO" ) );
		}
	}
	out << ( fail ? QStringLiteral( "FAILED %1" ).arg( fail ) : QStringLiteral( "PASSED" ) );
	return out.join( '\n' );
}

}
