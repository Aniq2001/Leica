//##########################################################################
//#  Leica Cloud Mapper AI - how the panel reads the words of a request     #
//#  without the AI (see ccUnderstand.h)                                    #
//##########################################################################

#include "ccUnderstand.h"

#include <QRegularExpression>

#include <vector>

namespace Understand
{

// Every word list the recognisers share, one row each: name, words (a case-insensitive regular expression), what for.
// (16 Nov 2026, AI plan step 2: the misreads measured on the 718 realistic requests of the eval set; each row says which)
static const WordList kWords[] = {
	// building outlines against the colour-index footprint (localFootprintPolygonsAction gives way to the outlines)
	{ "outline_words", R"rx(\b(?:outlines?|outlining|outlin|outlins|outine|otline)\b)rx",
	  "outlines named (\"expor the outlines to shapfile\": a save of the outlines made, not a new colour-index footprint)" },
	{ "outline_job", R"rx(\b(?:buildings?|bangunan|houses?|rumah|roofs?)\b.{0,40}\b(?:outlines?|outlining|footprints?)\b|\b(?:outlines?|outlining|footprints?)\b.{0,40}\b(?:buildings?|bangunan|houses?|rumah|roofs?)\b)rx",
	  "the building outline job (\"outline the buildings, save dxf and shp\", \"outline the bangunan and simpan shp\")" },
	{ "outline_shorthand", R"rx(^\s*(?:the\s+)?outlines?\s*\+)rx",
	  "the owner's shorthand \"outline + dxf + shp + kmz + gdb\": the building outlines with those files" },
	{ "footprint_named", R"rx(\b(?:foot\s*prints?|tapak|pol[iy]gon(?:s|es)?|units?|shop\s*houses?|rumah\s+kedai)\b)rx",
	  "the footprint or its polygons named (then a shapefile request stays the footprint's polygons)" },
	{ "colour_index", R"rx(\bcolou?r[\s_-]*index\b|\bindex\s+(?:of\s+)?colou?rs?\b|\bindeks\s+warna\b)rx",
	  "the colour-index footprint named" },
	// looking at a result, not making it again
	{ "check_words", R"rx(\b(?:check|chweck|chek|cek|semak|tengok|review|inspect|verify|look\s+(?:at|over)|lihat)\b)rx",
	  "asked to look at a result (\"check the classification\": the classes shown, never a new classification)" },
	// pictures of the scan, not pictures to paint
	{ "picture_from_above", R"rx(\b(?:gambar|pictures?|images?|photos?|foto|imej|pics?)\s+(?:dari\s+)?atas\b|\bdari\s+atas\b|\bfrom\s+(?:the\s+)?(?:top|above)\b|\bof\s+the\s+top\b|\btop[- ]?view\b|\bpandangan\s+atas\b|\bbird'?s[- ]eye\b|\bplan\s+view\b)rx",
	  "a picture of the scan from above (\"buat gambar dari atas\": a picture of the view from the top)" },
	{ "ortho_words", R"rx(\b(?:ortho|orthos|ortho\s*(?:photo|image|mosaic)s?|orthophotos?|orthomosaics?|ortofoto|true\s+ortho)\b)rx",
	  "the orthophoto of the scan (\"buat gambar atas ortho\": rasterize to PNG, not a painted picture)" },
	// a model's surface sampled into points
	{ "mesh_to_points", R"rx(\b(?:mesh(?:es)?|3d\s+models?|models?|surfaces?)\b[^.]{0,30}?\b(?:into|to|as)\s+(?:an?\s+)?(?:point\s*clouds?|points|cloud)\b|\bsample\s+(?:points\s+(?:on|from)\s+)?(?:the\s+)?(?:mesh|model|surface)\b|\bpoints?\s+(?:on|from)\s+(?:the\s+)?(?:mesh|model|surface)\b|\bmesh\s+to\s+points?\b)rx",
	  "points sampled on a 3D model (\"turn the mesh into points\": not a model made from points)" },
	// a fly-around video, unless it is the screen or a tutorial
	{ "screen_recording", R"rx(\bscreen\s*-?\s*record\w*|\brecord\w*\b.{0,40}\bscreen\b|\bscreen\b.{0,40}\brecord\w*|\b(?:tutorial|youtube)\b)rx",
	  "recording the screen or a tutorial (\"record a video of the scan going round\" is the fly-around)" },
	// details of a job
	{ "print_sheet", R"rx(\b(?:print|prints|printed|printing|printout|cetak)\b|\b(?:on|in|as)\s+(?:an?\s+)?a[0-4]\b|\ba[0-4]\s+(?:paper|sheet|size)\b)rx",
	  "printed on a sheet (\"print the floor plan on a3\": the floor plan's PDF)" },
	{ "landscape_shape", R"rx(,\s*landscape\s*[.!]*$|\blandscape\s+(?:format|orientation|mode|shape)\b|\b(?:posters?|banners?|flyers?|brochures?|covers?|slides?|wallpapers?|cards?)\b.*\blandscape\b|\blandscape\b.*\b(?:posters?|banners?|flyers?)\b)rx",
	  "a picture's shape: landscape, 16:9 (\"design a poster ..., landscape\")" },
	{ "with_furniture", R"rx(\b(?:with|including|include|and|plus|dengan|termasuk|beserta)\s+(?:the\s+|all\s+the\s+|semua\s+)?(?:furniture|chairs?|tables?|desks?|perabot|kerusi|meja)\b)rx",
	  "the floor plan with its furniture (\"pelan lantai dengan perabot\")" },
	{ "bigger_lines", R"rx(\b(?:bigger|larger)\s+(?:lines?|outlines?)\b|\b(?:lines?|outlines?)\s+(?:bigger|larger)\b)rx",
	  "thicker lines (\"bigger\" alone is not the lines: \"outline the bigger buildings\")" },
	// a view and a point size named with a background colour ("top view with white background and bigger points")
	{ "view_top", R"rx(\btop[- ]?view\b|\bplan\s+view\b|\bview\s+from\s+(?:the\s+)?(?:top|above)\b|\bfrom\s+above\b|\bbird'?s[- ]eye(?:\s+view)?\b|\bpandangan\s+atas\b)rx",
	  "the view from the top" },
	{ "view_front", R"rx(\bfront[- ]?view\b|\bview\s+from\s+(?:the\s+)?front\b|\bfront\s+elevation\b)rx", "the view from the front" },
	{ "view_back", R"rx(\b(?:back|rear)[- ]?view\b|\bview\s+from\s+(?:the\s+)?(?:back|rear)\b)rx", "the view from the back" },
	{ "view_side", R"rx(\b(?:left|side)(?:\s+side)?[- ]?view\b|\bview\s+from\s+(?:the\s+)?(?:left|side)\b|\bside\s+elevation\b)rx", "the view from the left" },
	{ "view_right", R"rx(\bright(?:\s+side)?[- ]?view\b|\bview\s+from\s+(?:the\s+)?right\b)rx", "the view from the right" },
	{ "view_iso", R"rx(\b(?:3d|3-d|iso(?:metric)?|perspective)[- ]?view\b)rx", "the 3D view" },
	{ "points_bigger", R"rx(\b(?:bigger|larger|thicker)\s+points?\b|\bpoints?\s+(?:bigger|larger|thicker)\b)rx", "bigger points (size 3)" },
	{ "points_smaller", R"rx(\b(?:smaller|thinner)\s+points?\b|\bpoints?\s+(?:smaller|thinner)\b)rx", "smaller points (size 1)" },
	// a 3D outline draws the doors and windows unless they are left out (the owner, 17 Nov 2026: "keep outline 3D include doors
	// and window fix it for both")
	{ "no_openings", R"rx(\b(?:no|without|leave\s+out|skip|minus|tanpa|tak\s+(?:payah|perlu|nak))\s+(?:the\s+|any\s+|all\s+the\s+)?(?:windows?|doors?|openings?|tingkap|pintu)\b|\b(?:windows?|doors?|openings?)\s+off\b|\bplain\b)rx",
	  "the doors and windows left out of a 3D outline (\"no windows\", \"without doors\", \"tanpa tingkap\", \"plain\")" },
	// the pillars left out of the 2D drawings' elevations (and of their 3D outline): "no pillars", "without the columns", "tanpa
	// tiang", "plain" (21 Nov 2026, the shared job building_2d_drawings)
	{ "no_pillars", R"rx(\b(?:no|without|leave\s+out|skip|minus|tanpa|tak\s+(?:payah|perlu|nak))\s+(?:the\s+|any\s+|all\s+the\s+)?(?:pillars?|columns?|posts?|poles?|piers?|tiang)\b|\b(?:pillars?|columns?)\s+off\b|\bplain\b|(?:\x{4e0d}\x{8981}|\x{6ca1}\x{6709}|\x{65e0})\x{67f1})rx",
	  "the pillars left out of the 2D drawings (\"no pillars\", \"without the columns\", \"tanpa tiang\", \"plain\")" },
	// the ground or road surface kept clean - the ground filter with a fine cloth (the owner, 17 Nov 2026, fix list item 15;
	// the shared AI script's clean_surface). Not "the ground points" / "the ground class" (class 2 kept as it is)
	{ "clean_surface", R"rx(\bclean(?:ing)?\s+(?:up\s+)?(?:the\s+)?noise\s+(?:for|of|on|from)\s+(?:the\s+)?(?:road\s+)?(?:surface|road|ground)\b|\bclean(?:ing)?\s+(?:up\s+)?(?:the\s+)?(?:road(?:\s+surface)?|surface)\b|\b(?:keep|leave)\s+(?:only\s+)?(?:the\s+)?(?:road\s+)?(?:surface|ground)(?:\s+only)?\b(?!\s+(?:class|classes|points?|level|floor|grid))|\bonly\s+the\s+(?:road\s+)?(?:surface|ground)\b(?!\s+(?:class|classes|points?|level|floor|grid)))rx",
	  "the ground or road surface kept clean (\"clean the noise for the surface\", \"clean the road\", \"keep only the ground\")" },
};

const WordList* WordLists( int* count )
{
	if ( count ) *count = static_cast<int>( sizeof( kWords ) / sizeof( kWords[0] ) );
	return kWords;
}

const QRegularExpression& Words( const char* name )
{
	// (all compiled once, in the table's order, and never changed after: the references handed out stay valid)
	static const std::vector<QRegularExpression> compiled = []()
	{
		std::vector<QRegularExpression> lists;
		for ( const WordList& w : kWords ) lists.emplace_back( QString::fromUtf8( w.pattern ), QRegularExpression::CaseInsensitiveOption );
		return lists;
	}();
	static const QRegularExpression nothing( QStringLiteral( "(?!)" ) );
	for ( size_t i = 0; i < compiled.size(); ++i )
		if ( qstrcmp( kWords[i].name, name ) == 0 ) return compiled[i];
	return nothing;
}

bool Has( const QString& text, const char* name )
{
	return Words( name ).match( text ).hasMatch();
}

QJsonValue LevelFromWords( const QString& text )
{
	static const QString ordinals = QStringLiteral( "1st|2nd|3rd|[4-9]th|first|second|third|fourth|fifth|sixth|seventh|eighth|ninth|tenth" );
	static const QRegularExpression numbered( R"rx(\b(?:level|floor|storey|story|tingkat|aras|lantai)\s*(?:no\.?\s*|number\s*)?(\d{1,3})\b(?!\s*(?:\.\d|m\b|metres?\b|meters?\b|cm\b)))rx",
	                                          QRegularExpression::CaseInsensitiveOption );
	static const QRegularExpression ordinalLevel( QStringLiteral( "\\b(%1)\\s+level\\b" ).arg( ordinals ), QRegularExpression::CaseInsensitiveOption );
	static const QRegularExpression ordinalFloor( QStringLiteral( "\\b(%1)\\s+(?:floor|storey|story)\\b" ).arg( ordinals ), QRegularExpression::CaseInsensitiveOption );
	static const QRegularExpression ground( R"rx(\b(?:ground|bottom|lowest)\s+(?:floor|level|storey)\b|\b(?:tingkat|aras|lantai)\s+bawah\b)rx", QRegularExpression::CaseInsensitiveOption );
	static const QRegularExpression top( R"rx(\b(?:top|highest|uppermost|last)\s+(?:floor|level|storey)\b|\b(?:tingkat|aras|lantai)\s+(?:paling\s+)?atas\b)rx",
	                                     QRegularExpression::CaseInsensitiveOption );
	auto ordinal = []( const QString& word )
	{
		static const QStringList words{ "first", "second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth", "tenth" };
		return word.at( 0 ).isDigit() ? word.left( 1 ).toInt() : static_cast<int>( words.indexOf( word.toLower() ) ) + 1;
	};
	QRegularExpressionMatch m = numbered.match( text );
	if ( m.hasMatch() && m.captured( 1 ).toInt() >= 1 ) return m.captured( 1 ).toInt();
	if ( ( m = ordinalLevel.match( text ) ).hasMatch() ) return ordinal( m.captured( 1 ) );
	if ( ( m = ordinalFloor.match( text ) ).hasMatch() ) return ordinal( m.captured( 1 ) ) + 1; // (the first floor is above the ground floor)
	if ( ground.match( text ).hasMatch() ) return 1;
	if ( top.match( text ).hasMatch() ) return QStringLiteral( "top" );
	return QJsonValue( QJsonValue::Undefined );
}

double CountFromWords( const QString& text, const QString& things )
{
	const QString pattern = things.isEmpty()
	                            ? QStringLiteral( "\\b(\\d+(?:\\.\\d+)?)\\s*(k|thousand|ribu|million|juta)\\b" )
	                            : QStringLiteral( "\\b(\\d[\\d,]*(?:\\.\\d+)?)\\s*(k|thousand|ribu|million|juta|mil|m)?\\s*(?:%1)\\b" ).arg( things );
	const QRegularExpressionMatch m = QRegularExpression( pattern, QRegularExpression::CaseInsensitiveOption ).match( text );
	if ( !m.hasMatch() ) return 0.0;
	double n = QString( m.captured( 1 ) ).remove( ',' ).toDouble();
	const QString unit = m.captured( 2 ).toLower();
	if ( unit == "k" || unit == "thousand" || unit == "ribu" ) n *= 1000.0;
	else if ( !unit.isEmpty() ) n *= 1.0e6;
	return n;
}

}
