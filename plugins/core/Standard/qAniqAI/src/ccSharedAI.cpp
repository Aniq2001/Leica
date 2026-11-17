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

	//! A Leica cell: "name", "name{a:b,...}", "name (= note)" or both
	struct Cell
	{
		bool                           ok = false;
		QString                        name, note;
		bool                           hasMap = false;
		QList<QPair<QString, QString>> map;
	};
	Cell parseCell( const QString& text )
	{
		static const QRegularExpression rx( QStringLiteral( "^([A-Za-z0-9_]+)(\\{([^{}]*)\\})?( \\(= (.*)\\))?$" ) );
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
	enum class Conversion { Unknown, AlwaysTrue, OneOfList, AsList, TwoClouds, AsIs, Zoom };
	Conversion conversionOf( const QString& note )
	{
		static const QList<QPair<QString, Conversion>> known = {
			{ QStringLiteral( "true:" ), Conversion::AlwaysTrue },                            // floors (= true: Leica finds how many storeys itself)
			{ QStringLiteral( "one floor's real-world height" ), Conversion::OneOfList },     // floor_z (= ... Leica takes one number, not a list)
			{ QStringLiteral( "a list: [" ), Conversion::AsList },                            // values (= a list: [class])
			{ QStringLiteral( "with mode two_clouds" ), Conversion::TwoClouds },             // reference (= with mode two_clouds: ...)
			{ QStringLiteral( "a file name as the user said it" ), Conversion::AsIs },       // name (= a file name as the user said it ...)
			{ QStringLiteral( "fit for everything, selection for the selection" ), Conversion::Zoom } // zoom (= fit ..., selection ...)
		};
		for ( const auto& k : known )
			if ( note.startsWith( k.first, Qt::CaseInsensitive ) ) return k.second;
		return Conversion::Unknown;
	}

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
					if ( type != QLatin1String( "job" ) ) f.errors << QStringLiteral( "%1: a job row's type must be 'job'" ).arg( where );
					Job j;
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
						if ( error.error != QJsonParseError::NoError || !doc.isArray() ) j.problem = QStringLiteral( "its leica_steps are not a json list" );
						else j.leicaSteps = doc.array();
					}
					jobAt.insert( job, static_cast<int>( f.jobs.size() ) );
					f.jobs << j;
				}
				else
				{
					if ( !jobAt.contains( job ) ) { f.errors << QStringLiteral( "%1: a setting before its job row (%2)" ).arg( where, job ); continue; }
					static const QStringList types = { "number", "text", "boolean", "list", "list of 2 numbers", "result" };
					if ( !types.contains( type ) ) f.errors << QStringLiteral( "%1: unknown type '%2'" ).arg( where, type );
					Setting s;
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
					if ( s.leicaCell.isEmpty() || s.type == QLatin1String( "result" ) ) continue;
					const Cell c = parseCell( s.leicaCell );
					if ( !c.ok ) s.problem = QStringLiteral( "the cell '%1' is not one setting" ).arg( s.leicaCell );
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
	static Folder  live, builtIn, none;
	static QString liveStamp;
	static bool    builtInRead = false;
	const QString dir = liveDir.isEmpty() ? DefaultDir() : liveDir;
	QString why;
	if ( enabled && QFileInfo( dir ).isDir() )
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
	else why = enabled ? QStringLiteral( "no shared folder at %1" ).arg( QDir::toNativeSeparators( dir ) ) : QStringLiteral( "the shared folder is switched off" );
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

QString Status( const Folder& f, const QString& reason )
{
	if ( !f.ok ) return QStringLiteral( "AI script: Leica's own (%1)" ).arg( reason.isEmpty() ? f.errors.value( 0 ) : reason );
	return QStringLiteral( "AI script v%1 (%2)" ).arg( f.version ).arg( f.source );
}

// ---------------------------------------------------------------------------
// Shared json -> Leica json
// ---------------------------------------------------------------------------
Leica ToLeica( const Folder& f, const QJsonValue& shared )
{
	Leica out;
	const QJsonArray steps = shared.isArray() ? shared.toArray() : QJsonArray{ shared };
	for ( const QJsonValue& v : steps )
	{
		const QJsonObject step = v.toObject();
		const Job* j = f.job( step.value( "job" ).toString() );
		if ( !j ) { out.cant = QStringLiteral( "no shared job '%1'" ).arg( step.value( "job" ).toString() ); return out; }
		if ( !j->problem.isEmpty() ) { out.cant = QStringLiteral( "Jobs.csv: %1 (%2)" ).arg( j->problem, j->name ); return out; }
		if ( j->leicaCant() ) { out.cant = QStringLiteral( "Leica can't do %1" ).arg( j->name ); return out; }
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
		else
		{
			for ( int s = 0; s < std::max<int>( 1, static_cast<int>( j->leicaSteps.size() ) ); ++s )
				out.actions << ( j->leicaSteps.isEmpty() ? first : j->leicaSteps[s].toObject() );
			action = &out.actions[out.actions.size() - std::max<int>( 1, static_cast<int>( j->leicaSteps.size() ) )];
			target = LeicaOperation( action->value( "operation" ).toString() );
		}
		// its settings, cell by cell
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
				// (Leica can't take it: no harm when it asks for the shared default)
				if ( !s->defaultValue.isEmpty() && same( it.value(), QJsonValue( s->defaultValue ) ) ) continue;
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
				case Conversion::AsIs:
				case Conversion::Unknown: break; // (an unknown one has its setting marked at load: not here)
			}
			// a list of objects (build's parts): each item only with keys Leica reads - the shared parts' "shape", "size_m",
			// "centre_m" are not build's "type", "size", "pos" (passed as they are, Leica would build the wrong thing)
			const QStringList itemKeys = leicaItemKeys( target, c.name );
			if ( !itemKeys.isEmpty() && value.isArray() )
			{
				QStringList foreign;
				for ( const QJsonValue& item : value.toArray() )
					for ( const QString& ik : item.toObject().keys() )
						if ( !itemKeys.contains( ik ) && !foreign.contains( ik ) ) foreign << ik;
				if ( !foreign.isEmpty() )
				{
					out.dropped << label.left( 60 ) + QStringLiteral( " (its items' keys %1 are not Leica's %2: the cell needs a conversion)" ).arg( foreign.join( ", " ), itemKeys.join( ", " ) );
					continue;
				}
			}
			( *action )[c.name] = value;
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
		if ( !best )
		{
			if ( notes ) *notes << QStringLiteral( "no shared job for Leica's %1" ).arg( a.value( "operation" ).toString() );
			out.append( QJsonObject{ { "job", QString( QStringLiteral( "?" ) + a.value( "operation" ).toString() ) } } );
			continue;
		}
		QJsonObject shared{ { "job", best->name } };
		QSet<QString> used{ QStringLiteral( "operation" ) };
		{
			const QJsonObject first = best->leicaSteps.isEmpty() ? QJsonObject{ { "operation", best->leicaName } } : best->leicaSteps[0].toObject();
			for ( auto it = first.begin(); it != first.end(); ++it ) used.insert( it.key() );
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
					for ( const auto& pair : c.map ) if ( same( v, leicaValue( pair.second, leicaKeyType( op, c.name ) ) ) ) { v = leicaValue( pair.first, s.type == QLatin1String( "number" ) ? "number" : "text" ); found = true; break; }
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
			const Setting* match = nullptr;
			Cell           cell;
			for ( const Setting& s : best->settings )
			{
				const Cell c = parseCell( s.leicaCell );
				if ( s.problem.isEmpty() && c.ok && c.name == it.key() ) { match = &s; cell = c; break; }
			}
			if ( !match )
			{
				if ( notes ) *notes << QStringLiteral( "Leica's %1 (%2) has no shared setting" ).arg( it.key(), jsonText( it.value() ) );
				continue;
			}
			QJsonValue v = it.value();
			if ( cell.hasMap )
			{
				bool found = false;
				for ( const auto& pair : cell.map )
				{
					if ( pair.second == QLatin1String( "-" ) || !same( v, leicaValue( pair.second, leicaKeyType( op, cell.name ) ) ) ) continue;
					v     = match->type == QLatin1String( "boolean" ) ? leicaValue( pair.first, "bool" ) : leicaValue( pair.first, match->type == QLatin1String( "number" ) ? "number" : "text" );
					found = true;
					break;
				}
				if ( !found ) { if ( notes ) *notes << QStringLiteral( "Leica's %1=%2: no shared value" ).arg( it.key(), jsonText( it.value() ) ); continue; }
			}
			switch ( conversionOf( cell.note ) )
			{
				case Conversion::AlwaysTrue: if ( notes ) *notes << QStringLiteral( "Leica's %1: not turned back (%2)" ).arg( it.key(), cell.note.left( 40 ) ); continue;
				case Conversion::OneOfList: v = QJsonArray{ v }; break;
				case Conversion::AsList: if ( v.isArray() && v.toArray().size() == 1 ) v = v.toArray().at( 0 ); break;
				case Conversion::TwoClouds: used.insert( QStringLiteral( "mode" ) ); break;
				case Conversion::Zoom: continue; // (a view's zoom: no shared value to turn back)
				default: break;
			}
			if ( match->type == QLatin1String( "boolean" ) && !v.isBool() ) v = leicaValue( jsonText( v ), "bool" );
			shared[match->name] = v;
		}
		if ( !out.isEmpty() ) shared["input"] = QStringLiteral( "previous" );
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
				// (a setting asked for at its default value: the same)
				const Setting* s = j ? j->setting( it.key() ) : nullptr;
				if ( s && !s->defaultValue.isEmpty() && same( it.value(), QJsonValue( s->defaultValue ) ) ) continue;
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
QString RunTests( const Folder& f, const QString& testsPath, const std::function<QString( const QString& )>& route,
                  const std::function<QString( const QString&, const QString& )>& routeWithFolder )
{
	QStringList out;
	int pass = 0, fail = 0, ai = 0;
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
			if ( leica.isEmpty() ) { ++pass; row( QStringLiteral( "PASS" ), QStringLiteral( "no job here: the AI answers (%1)" ).arg( expected.section( ':', 0, 0 ) ) ); }
			else { ++fail; row( QStringLiteral( "FAIL" ), QStringLiteral( "a Leica routing gap: runs %1 here, should %2" ).arg( leica, expected.startsWith( QLatin1String( "ASK:" ) ) ? "ask" : "answer in words" ) ); }
			continue;
		}
		const QJsonDocument want = QJsonDocument::fromJson( expected.toUtf8() );
		const QJsonValue wanted = want.isArray() ? QJsonValue( want.array() ) : QJsonValue( want.object() );
		const Leica asLeica = ToLeica( f, wanted );
		if ( leica.isEmpty() )
		{
			// only the cloud AI answers it here: with the mock AI, its expected answer as Leica would run it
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
		const QJsonArray back = FromLeica( f, { action }, &notes );
		const QString diff = Compare( f, wanted, back );
		if ( diff.isEmpty() ) { ++pass; row( QStringLiteral( "PASS" ), QStringLiteral( "%1%2" ).arg( compact( action ), from.isEmpty() ? QString() : QStringLiteral( " (%1)" ).arg( from ) ) ); continue; }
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
	out << QStringLiteral( "tests: %1 pass, %2 fail, %3 for the AI only" ).arg( pass ).arg( fail ).arg( ai );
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
	out << ( fail ? QStringLiteral( "FAILED %1" ).arg( fail ) : QStringLiteral( "PASSED" ) );
	return out.join( '\n' );
}

}
