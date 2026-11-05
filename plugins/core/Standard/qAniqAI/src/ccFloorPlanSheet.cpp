// Leica Cloud Mapper AI plugin
// A floor plan drawn as a sheet, in ten styles - see ccFloorPlanSheet.h

#include "ccFloorPlanSheet.h"

#include <QDate>
#include <QFont>
#include <QFontMetricsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPolygonF>
#include <QRegularExpression>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <map>
#include <random>

namespace FloorPlanSheet
{
namespace
{
	const double kPi = 3.14159265358979323846;
	// the sheet: A3 landscape, in tenths of a millimetre
	const double kSheetW = 4200.0, kSheetH = 2970.0;

	struct Look
	{
		QColor paper, wall, wallLine, opening, text, faint, furniture, furnitureFill, accent;
		bool   wallsFilled  = true;  //!< solid walls; else each wall two lines (blueprint, CAD)
		bool   roomColours  = false; //!< each room its own soft colour
		bool   floors       = false; //!< wood-coloured floors
		bool   shadow       = false;
		bool   furnitureOn  = true, labels = true, dims = true, allDims = false, sketch = false, outlineOnly = false;
		bool   dashedObject = false;
	};

	Look lookOf( int style )
	{
		Look l;
		l.paper = Qt::white; l.wall = QColor( 20, 20, 20 ); l.wallLine = l.wall; l.opening = QColor( 30, 30, 30 );
		l.text = QColor( 35, 35, 35 ); l.faint = QColor( 130, 130, 130 ); l.furniture = QColor( 70, 70, 70 );
		l.furnitureFill = Qt::white; l.accent = QColor( 200, 16, 46 );
		switch ( style )
		{
			case 1: // blueprint
				l.paper = QColor( 26, 74, 140 ); l.wall = QColor( 52, 104, 176 ); l.wallLine = QColor( 235, 243, 255 );
				l.opening = l.wallLine; l.text = l.wallLine; l.faint = QColor( 160, 192, 232 ); l.furniture = QColor( 205, 222, 245 );
				l.furnitureFill = l.paper; l.accent = l.wallLine; l.wallsFilled = false;
				break;
			case 2: // coloured rooms
				l.roomColours = true;
				break;
			case 3: // Leica dark
				l.paper = QColor( 20, 20, 22 ); l.wall = QColor( 200, 16, 46 ); l.wallLine = l.wall; l.opening = QColor( 235, 235, 235 );
				l.text = QColor( 236, 236, 236 ); l.faint = QColor( 130, 130, 135 ); l.furniture = QColor( 190, 190, 195 );
				l.furnitureFill = QColor( 34, 34, 38 );
				break;
			case 4: // presentation
				l.wall = QColor( 58, 58, 62 ); l.wallLine = l.wall; l.floors = true; l.shadow = true; l.furniture = QColor( 90, 90, 90 );
				break;
			case 5: // CAD lines
				l.wallsFilled = false; l.wall = Qt::white; l.wallLine = Qt::black; l.opening = QColor( 0, 80, 200 );
				l.furniture = QColor( 190, 0, 190 ); l.text = QColor( 170, 0, 0 ); l.dashedObject = false;
				break;
			case 6: // hand sketch
				l.paper = QColor( 247, 241, 225 ); l.wall = QColor( 60, 60, 60 ); l.wallLine = QColor( 45, 45, 45 ); l.sketch = true;
				l.furnitureFill = l.paper; l.text = QColor( 50, 50, 50 );
				break;
			case 7: // measured survey
				l.allDims = true;
				break;
			case 8: // minimal
				l.furnitureOn = false; l.labels = false; l.dims = false;
				break;
			case 9: // outline only
				l.outlineOnly = true; l.furnitureOn = false; l.labels = false;
				break;
			default:
				break;
		}
		return l;
	}

	QFont fontOf( double size, bool bold = false )
	{
		QFont f( "Segoe UI" );
		f.setPixelSize( std::max( 1, static_cast<int>( std::lround( size ) ) ) );
		f.setBold( bold );
		return f;
	}

	//! the plan in metres, turned square to the sheet, and where it goes on the sheet
	struct Frame
	{
		double ca = 1.0, sa = 0.0, unit = 1.0;
		double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0; //!< metres, turned
		double k = 100.0;                                       //!< sheet units (0.1 mm) a metre
		double ox = 0.0, oy = 0.0;                              //!< where minX, maxY go
		QPointF metres( double x, double y ) const { return QPointF( ( x * ca + y * sa ) / unit, ( -x * sa + y * ca ) / unit ); }
		QPointF sheet( const QPointF& m ) const { return QPointF( ox + ( m.x() - minX ) * k, oy + ( maxY - m.y() ) * k ); }
		QPointF at( double x, double y ) const { return sheet( metres( x, y ) ); }
	};

	//! a rectangle along a line (metres, turned), 'half' either side, its ends 'extend' further
	QPolygonF band( const Frame& f, const QPointF& a, const QPointF& b, double half, double extend )
	{
		const QPointF d = b - a;
		const double  len = std::hypot( d.x(), d.y() );
		if ( len < 1e-9 ) return QPolygonF();
		const QPointF u = d / len, n( -u.y(), u.x() );
		const QPointF a2 = a - u * extend, b2 = b + u * extend;
		return QPolygonF( { f.sheet( a2 + n * half ), f.sheet( b2 + n * half ), f.sheet( b2 - n * half ), f.sheet( a2 - n * half ) } );
	}

	double polygonArea( const QPolygonF& p )
	{
		double a = 0.0;
		for ( int i = 0; i < p.size(); ++i ) a += p[i].x() * p[( i + 1 ) % p.size()].y() - p[( i + 1 ) % p.size()].x() * p[i].y();
		return std::fabs( a ) / 2.0;
	}

	//! a line drawn by hand: two strokes, each a little off
	void sketchLine( QPainter& p, const QPointF& a, const QPointF& b, std::mt19937& rng, double wobble )
	{
		std::uniform_real_distribution<double> r( -wobble, wobble );
		for ( int k = 0; k < 2; ++k )
		{
			QPainterPath path( a + QPointF( r( rng ), r( rng ) ) );
			const QPointF mid = ( a + b ) / 2 + QPointF( r( rng ), r( rng ) );
			path.quadTo( mid, b + QPointF( r( rng ), r( rng ) ) );
			p.drawPath( path );
		}
	}

	//! How wide a dimension's text is (sheet units)
	double dimensionTextWidth( const QString& label, double textSize ) { return QFontMetricsF( fontOf( textSize ) ).horizontalAdvance( label ); }

	//! a dimension line from a to b (sheet), its text 'label', the line 'off' away on the side of 'n' (unit, sheet); its text
	//! on the outer side of the line, 'row' rows further out (a piece too short for its text - a wall's thickness - has it a
	//! row out, so that it neither runs over the ticks nor into its neighbours' texts)
	void dimension( QPainter& p, const Look& l, QPointF a, QPointF b, const QPointF& n, double off, const QString& label, double textSize, int row = 0 )
	{
		const QPointF a2 = a + n * off, b2 = b + n * off;
		p.setPen( QPen( l.faint, 2.0 ) );
		p.drawLine( a + n * 15, a2 + n * 15 );
		p.drawLine( b + n * 15, b2 + n * 15 );
		p.setPen( QPen( l.text, 2.5 ) );
		p.drawLine( a2, b2 );
		const QPointF u = ( b2 - a2 ) / std::max( 1e-9, std::hypot( b2.x() - a2.x(), b2.y() - a2.y() ) );
		const QPointF tick = ( u + n ) * 18.0;
		p.drawLine( a2 - tick, a2 + tick );
		p.drawLine( b2 - tick, b2 + tick );
		p.save();
		const QPointF mid = ( a2 + b2 ) / 2;
		p.translate( mid );
		double deg = std::atan2( u.y(), u.x() ) * 180.0 / kPi;
		if ( deg > 90.0 || deg < -90.0 ) deg += 180.0;
		p.rotate( deg );
		p.setFont( fontOf( textSize ) );
		const QFontMetricsF fm( p.font() );
		// (the text's own "down", on the sheet, after the turn: the outer side is that way or the other)
		const double rad = deg * kPi / 180.0;
		const bool   outIsDown = ( n.x() * -std::sin( rad ) + n.y() * std::cos( rad ) ) > 0.0;
		const double h = fm.height(), y = outIsDown ? 6.0 + row * ( h + 2.0 ) : -h - 6.0 - row * ( h + 2.0 );
		p.drawText( QRectF( -fm.horizontalAdvance( label ) / 2 - 10, y, fm.horizontalAdvance( label ) + 20, h ), Qt::AlignCenter, label );
		p.restore();
	}

	//! a length as the plan writes it: to the centimetre ("25.43 m" - "25.4 m" was 3 cm off what the scan measured)
	QString metresText( double m ) { return QStringLiteral( "%1 m" ).arg( m, 0, 'f', 2 ); }

	//! The extent of the plan's walls, doors and windows (metres, turned) - a measured wall's line is its middle: to its outer
	//! face, half its thickness further - with the 0.3 m margin the sheet leaves round them
	bool extentOf( const Plan& plan, const Frame& f, double& minX, double& minY, double& maxX, double& maxY )
	{
		bool any = false;
		minX = minY = 1e30;
		maxX = maxY = -1e30;
		for ( const SurveyTools::PlanLine& line : plan.lines )
			for ( const QPointF& m : { f.metres( line.x0, line.y0 ), f.metres( line.x1, line.y1 ) } )
			{
				const double h = line.kind == 0 && line.thick > 0.0 ? 0.5 * std::min( 1.0, line.thick ) : 0.0;
				minX = std::min( minX, m.x() - h ); maxX = std::max( maxX, m.x() + h );
				minY = std::min( minY, m.y() - h ); maxY = std::max( maxY, m.y() + h );
				any  = true;
			}
		minX -= 0.3; minY -= 0.3; maxX += 0.3; maxY += 0.3;
		return any;
	}

	//! A wall's thickness (m): as measured on the scan (SurveyTools::PlanBuilder::measure), else 25 cm along the outside (within
	//! a metre of the plan's edge, 'min/max' with the margin), 15 cm inside
	double wallThickness( const Frame& f, const SurveyTools::PlanLine& line, double minX, double minY, double maxX, double maxY )
	{
		if ( line.thick > 0.0 ) return std::max( 0.03, std::min( 1.0, line.thick ) );
		const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 ), m = ( a + b ) / 2;
		const double edge = std::min( { m.x() - minX, maxX - m.x(), m.y() - minY, maxY - m.y() } );
		return edge < 1.3 ? 0.25 : 0.15;
	}

	//! A wall's shape (metres, turned): a band its thickness wide along its line. A measured wall (its line its middle) goes on
	//! past an end that meets a wall across it to that wall's far face - half its thickness: a corner square, nothing standing
	//! out past it - and stops at a free end where the scan's wall stops (a door's jamb); a wall not measured (its line a face)
	//! half its own thickness past both ends, as before
	QPolygonF wallShape( const Plan& plan, const Frame& f, size_t i, double minX, double minY, double maxX, double maxY )
	{
		const SurveyTools::PlanLine& line = plan.lines[i];
		const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
		const double  len = std::hypot( b.x() - a.x(), b.y() - a.y() );
		if ( len < 1e-9 ) return QPolygonF();
		const double  t = wallThickness( f, line, minX, minY, maxX, maxY );
		const QPointF u = ( b - a ) / len, n( -u.y(), u.x() );
		double extA = t / 2, extB = t / 2;
		if ( line.thick > 0.0 )
		{
			extA = extB = 0.0;
			for ( size_t j = 0; j < plan.lines.size(); ++j )
			{
				const SurveyTools::PlanLine& other = plan.lines[j];
				if ( j == i || other.kind != 0 ) continue;
				const QPointF p = f.metres( other.x0, other.y0 ), q = f.metres( other.x1, other.y1 );
				const double  lo = std::hypot( q.x() - p.x(), q.y() - p.y() );
				if ( lo < 1e-9 ) continue;
				const QPointF uo = ( q - p ) / lo;
				if ( std::fabs( uo.x() * u.x() + uo.y() * u.y() ) > 0.3 ) continue; // (not across it)
				const double to = wallThickness( f, other, minX, minY, maxX, maxY );
				for ( int end = 0; end < 2; ++end )
				{
					const QPointF d = ( end == 0 ? a : b ) - p;
					const double  along = d.x() * uo.x() + d.y() * uo.y(), off = std::fabs( -d.x() * uo.y() + d.y() * uo.x() );
					if ( off > 0.06 || along < -to / 2 - 0.06 || along > lo + to / 2 + 0.06 ) continue;
					double& ext = end == 0 ? extA : extB;
					ext = std::max( ext, to / 2 );
				}
			}
		}
		const QPointF a2 = a - u * extA, b2 = b + u * extB;
		return QPolygonF( { a2 + n * ( t / 2 ), b2 + n * ( t / 2 ), b2 - n * ( t / 2 ), a2 - n * ( t / 2 ) } );
	}

	QPolygonF onSheet( const Frame& f, const QPolygonF& m )
	{
		QPolygonF s;
		for ( const QPointF& q : m ) s << f.sheet( q );
		return s;
	}

	//! What a room probably is (its outline 'm' in metres turned, its area m2, the furniture standing in it by kind - see
	//! SurveyTools::PlanObjectName), not numbered yet
	QString roomKind( const QPolygonF& m, double area, const int kinds[6] )
	{
		const QRectF bb = m.boundingRect();
		const double longSide = std::max( bb.width(), bb.height() ), shortSide = std::min( bb.width(), bb.height() );
		const int    chairs = kinds[1] + kinds[5], tables = kinds[2], cabinets = kinds[3], sofas = kinds[4];
		if ( area < 3.0 ) return QStringLiteral( "Store" );
		if ( longSide / std::max( 0.1, shortSide ) > 3.0 && shortSide < 2.6 ) return QStringLiteral( "Corridor" );
		// (a very big space is not guessed at - "Hall" was wrong for TSS's big open space, the user 5 Nov 2026: "Open area")
		if ( area > 100.0 ) return QStringLiteral( "Open area" );
		if ( tables >= 1 && chairs >= 4 ) return QStringLiteral( "Meeting room" );
		if ( sofas >= 1 && chairs <= 2 ) return QStringLiteral( "Lounge" );
		if ( tables >= 1 || chairs >= 1 ) return QStringLiteral( "Office" );
		if ( cabinets >= 2 ) return QStringLiteral( "Store room" );
		return QStringLiteral( "Room" );
	}

	//! The sides of the building, for its dimension chains
	enum Side { Top = 0, Bottom, Left, Right };

	//! A dimension chain along one side of the building (metres, turned; 'minX'... its own extent, no margin), as the
	//! architect's plan has one along each side (the user's example, 5 Nov 2026): the stops where the walls square to the
	//! side (a metre long or more) come up to it, and the side's two ends; stops less than 0.5 m apart taken as one. With no
	//! wall coming up to it, the side's whole length
	std::vector<double> chainStops( const Plan& plan, const Frame& f, Side side, double minX, double minY, double maxX, double maxY )
	{
		const bool   alongX = side == Top || side == Bottom; // (the chain runs along X; its stops are x)
		const double lo = alongX ? minX : minY, hi = alongX ? maxX : maxY;
		std::vector<double> inner;
		for ( const SurveyTools::PlanLine& line : plan.lines )
		{
			if ( line.kind != 0 ) continue;
			const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
			const double along  = alongX ? std::fabs( b.y() - a.y() ) : std::fabs( b.x() - a.x() );
			const double across = alongX ? std::fabs( b.x() - a.x() ) : std::fabs( b.y() - a.y() );
			if ( along < 1.0 || across > 0.3 * along ) continue;
			const bool reaches = side == Top    ? std::max( a.y(), b.y() ) >= maxY - 0.6
			                   : side == Bottom ? std::min( a.y(), b.y() ) <= minY + 0.6
			                   : side == Left   ? std::min( a.x(), b.x() ) <= minX + 0.6
			                                    : std::max( a.x(), b.x() ) >= maxX - 0.6;
			if ( !reaches ) continue;
			const double at = alongX ? ( a.x() + b.x() ) / 2 : ( a.y() + b.y() ) / 2;
			if ( line.thick > 0.0 )
			{
				// a measured wall: both its faces, as an architect dimensions a plan (the rooms' sizes between the walls' faces,
				// the walls' thickness between: the user's video, 5 Nov 2026)
				for ( double s : { at - 0.5 * line.thick, at + 0.5 * line.thick } )
					if ( s > lo + 0.02 && s < hi - 0.02 ) inner.push_back( s );
			}
			else if ( at > lo + 0.5 && at < hi - 0.5 ) inner.push_back( at );
		}
		std::sort( inner.begin(), inner.end() );
		const bool measured = std::any_of( plan.lines.begin(), plan.lines.end(), []( const SurveyTools::PlanLine& l ) { return l.kind == 0 && l.thick > 0.0; } );
		std::vector<double> stops{ lo };
		for ( double s : inner )
			if ( s - stops.back() >= ( measured ? 0.04 : 0.5 ) ) stops.push_back( s );
		if ( stops.size() > 1 && hi - stops.back() < ( measured ? 0.02 : 0.0 ) ) stops.back() = hi; else stops.push_back( hi );
		return stops;
	}

	//! the sheet itself, on a painter whose window is the A3 sheet in tenths of a millimetre
	bool paint( QPainter& p, const Plan& plan, int style, QString& scaleNote )
	{
		const Look l = lookOf( style );
		Frame f;
		f.ca = std::cos( plan.angle );
		f.sa = std::sin( plan.angle );
		f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
		// the extent: the walls, doors and windows
		double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
		if ( !extentOf( plan, f, minX, minY, maxX, maxY ) ) return false;
		f.minX = minX; f.minY = minY; f.maxX = maxX; f.maxY = maxY;
		const double W = maxX - minX, D = maxY - minY;

		// the plan's room on the sheet (the title block under it, a dimension chain along each side - as the architect's plan
		// the user showed, 5 Nov 2026 - and the north arrow clear of the top one) and its scale: the largest of the usual
		// scales it fits at
		const double margin = 100.0, titleH = 250.0, dimRoom = l.dims ? 290.0 : 40.0, farSide = l.dims ? 235.0 : 0.0;
		const QRectF area( margin + dimRoom, margin + 60.0 + farSide, kSheetW - 2 * margin - dimRoom - 60.0 - farSide,
		                   kSheetH - 2 * margin - titleH - dimRoom - 80.0 - farSide );
		static const double scales[] = { 20, 25, 50, 75, 100, 125, 150, 200, 250, 300, 400, 500, 750, 1000, 1250, 1500, 2000, 2500, 5000, 10000 };
		double den = scales[std::size( scales ) - 1];
		for ( double s : scales )
			if ( W * 10000.0 / s <= area.width() && D * 10000.0 / s <= area.height() )
			{
				den = s;
				break;
			}
		f.k  = 10000.0 / den;
		f.ox = area.left() + ( area.width() - W * f.k ) / 2;
		f.oy = area.top() + ( area.height() - D * f.k ) / 2;
		scaleNote = QStringLiteral( "1:%1 on A3" ).arg( den, 0, 'f', 0 );

		p.fillRect( QRectF( 0, 0, kSheetW, kSheetH ), l.paper );
		p.setRenderHint( QPainter::Antialiasing, true );
		p.setRenderHint( QPainter::TextAntialiasing, true );
		std::mt19937 rng( 7 );

		// the walls' thickness: 25 cm along the outside, 15 cm inside
		auto thickness = [&]( const SurveyTools::PlanLine& line ) { return wallThickness( f, line, minX, minY, maxX, maxY ); };

		// the rooms (metres, turned), the largest first, each named by what it probably is
		struct Room { QPolygonF m, s; double area; QPointF label; QString name; };
		std::vector<Room> rooms;
		const std::vector<QString> names = RoomNames( plan );
		for ( size_t i = 0; i < plan.rooms.size(); ++i )
		{
			const SurveyTools::PlanRoom& r = plan.rooms[i];
			Room room;
			room.name = names[i];
			for ( size_t j = 0; j + 1 < r.outline.size(); j += 2 )
			{
				room.m << f.metres( r.outline[j], r.outline[j + 1] );
				room.s << f.sheet( room.m.back() );
			}
			if ( room.m.size() < 3 ) continue;
			room.area  = r.area / ( f.unit * f.unit );
			room.label = f.at( r.cx, r.cy );
			rooms.push_back( room );
		}
		std::sort( rooms.begin(), rooms.end(), []( const Room& a, const Room& b ) { return a.area > b.area; } );

		// the walls as one shape, and the openings
		QPainterPath walls;
		walls.setFillRule( Qt::WindingFill );
		// (on the sheet, for the rooms' labels to keep clear of and their tapes to measure to: the walls' shapes, the doors' and
		// windows' openings, the doors' swings, the furniture drawn, the doors' and windows' widths written)
		std::vector<QPolygonF> wallPolys, openPolys, swings, furniturePolys;
		struct Tag { QPointF at; double angle; QString text; };
		std::vector<Tag> tags;
		for ( size_t i = 0; i < plan.lines.size(); ++i )
			if ( plan.lines[i].kind == 0 )
			{
				wallPolys.push_back( onSheet( f, wallShape( plan, f, i, minX, minY, maxX, maxY ) ) );
				walls.addPolygon( wallPolys.back() );
			}
		walls = walls.simplified();

		// ---- outline only: the building's footprint, filled ----
		if ( l.outlineOnly )
		{
			QPainterPath all = walls;
			for ( const Room& r : rooms ) all.addPolygon( r.s );
			for ( const SurveyTools::PlanLine& line : plan.lines )
				if ( line.kind != 0 ) all.addPolygon( band( f, f.metres( line.x0, line.y0 ), f.metres( line.x1, line.y1 ), thickness( line ) / 2, 0.0 ) );
			all = all.simplified();
			// (each outer ring filled whole: the courtyards and halls the rooms do not close are no holes in a footprint)
			const QList<QPolygonF> rings = all.toSubpathPolygons();
			QPainterPath foot;
			for ( int i = 0; i < rings.size(); ++i )
			{
				bool inner = false;
				for ( int j = 0; j < rings.size() && !inner; ++j )
					if ( j != i && polygonArea( rings[j] ) > polygonArea( rings[i] ) && rings[j].containsPoint( rings[i].first(), Qt::OddEvenFill ) ) inner = true;
				if ( !inner ) foot.addPolygon( rings[i] );
			}
			p.setBrush( QColor( 232, 232, 232 ) );
			p.setPen( QPen( QColor( 20, 20, 20 ), 10.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin ) );
			p.drawPath( foot.simplified() );
		}
		else
		{
			// ---- the floors ----
			static const QColor soft[] = { QColor( 255, 236, 204 ), QColor( 214, 236, 255 ), QColor( 222, 245, 218 ), QColor( 248, 222, 236 ),
			                               QColor( 236, 228, 255 ), QColor( 255, 248, 204 ), QColor( 214, 245, 240 ), QColor( 245, 226, 214 ) };
			for ( size_t i = 0; i < rooms.size(); ++i )
			{
				if ( l.roomColours )
				{
					p.setPen( Qt::NoPen );
					p.setBrush( soft[i % std::size( soft )] );
					p.drawPolygon( rooms[i].s );
				}
				else if ( l.floors )
				{
					p.setPen( Qt::NoPen );
					p.setBrush( QColor( 234, 214, 180 ) );
					p.drawPolygon( rooms[i].s );
					// (boards: a line every 15 cm across the room's long way)
					p.save();
					QPainterPath clip;
					clip.addPolygon( rooms[i].s );
					p.setClipPath( clip );
					p.setPen( QPen( QColor( 214, 190, 150 ), 1.5 ) );
					const QRectF bb = rooms[i].s.boundingRect();
					const double step = 0.15 * f.k;
					if ( bb.width() >= bb.height() )
						for ( double y = bb.top(); y < bb.bottom(); y += step ) p.drawLine( QPointF( bb.left(), y ), QPointF( bb.right(), y ) );
					else
						for ( double x = bb.left(); x < bb.right(); x += step ) p.drawLine( QPointF( x, bb.top() ), QPointF( x, bb.bottom() ) );
					p.restore();
				}
			}

			// ---- the walls ----
			if ( l.shadow )
			{
				p.setPen( Qt::NoPen );
				p.setBrush( QColor( 0, 0, 0, 55 ) );
				p.drawPath( walls.translated( 14, 14 ) );
			}
			if ( l.wallsFilled )
			{
				p.setPen( Qt::NoPen );
				p.setBrush( l.wall );
				p.drawPath( walls );
				if ( l.sketch )
				{
					p.setBrush( Qt::NoBrush );
					p.setPen( QPen( l.wallLine, 2.5, Qt::SolidLine, Qt::RoundCap ) );
					for ( const QPolygonF& ring : walls.toSubpathPolygons() )
						for ( int i = 0; i + 1 < ring.size(); ++i ) sketchLine( p, ring[i], ring[i + 1], rng, 6.0 );
				}
			}
			else
			{
				p.setBrush( l.wall );
				p.setPen( QPen( l.wallLine, style == 5 ? 2.5 : 4.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin ) );
				p.drawPath( walls );
			}

			// ---- the doors and windows: the wall opened, then their sign ----
			for ( const SurveyTools::PlanLine& line : plan.lines )
			{
				if ( line.kind == 0 ) continue;
				const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
				const double  t = thickness( line ), len = std::hypot( b.x() - a.x(), b.y() - a.y() );
				if ( len < 0.2 ) continue;
				const QPointF u = ( b - a ) / len, n( -u.y(), u.x() );
				// the gap: the floor's colour where the floors are coloured, else the paper
				p.setPen( Qt::NoPen );
				p.setBrush( l.floors ? QColor( 234, 214, 180 ) : l.paper );
				openPolys.push_back( band( f, a, b, t / 2 + 0.02, 0.0 ) );
				p.drawPolygon( openPolys.back() );
				// its width, as measured between its jambs, written beside it on the room's side ("D 0.83", "W 1.20" - as the
				// user's friend's plan, 5 Nov 2026)
				{
					const QPointF mid = ( a + b ) / 2;
					auto inRoom = [&]( const QPointF& m ) { for ( const Room& r : rooms ) if ( r.m.containsPoint( m, Qt::OddEvenFill ) ) return true; return false; };
					const double  side = inRoom( mid - n * 0.6 ) && !inRoom( mid + n * 0.6 ) ? -1.0 : 1.0;
					double deg = -std::atan2( u.y(), u.x() ) * 180.0 / kPi; // (on the sheet, y down)
					if ( deg > 90.0 ) deg -= 180.0;
					if ( deg <= -90.0 ) deg += 180.0;
					tags.push_back( { f.sheet( mid + n * ( side * ( t / 2 + ( line.kind == 1 ? 0.22 : 0.16 ) ) ) ), deg,
					                  QStringLiteral( "%1 %2" ).arg( line.kind == 1 ? "D" : "W" ).arg( len, 0, 'f', 2 ) } );
				}
				if ( line.kind == 2 )
				{
					// a window: the wall's two faces and the glass between them, the jambs across
					p.setPen( QPen( l.opening, 2.5 ) );
					for ( double off : { -t / 2, 0.0, t / 2 } ) p.drawLine( f.sheet( a + n * off ), f.sheet( b + n * off ) );
					p.drawLine( f.sheet( a - n * ( t / 2 ) ), f.sheet( a + n * ( t / 2 ) ) );
					p.drawLine( f.sheet( b - n * ( t / 2 ) ), f.sheet( b + n * ( t / 2 ) ) );
					continue;
				}
				// a door: its leaf open square to the wall, its swing an arc to the other jamb - into a room where one side is a room
				int side = 1;
				{
					const QPointF mid = ( a + b ) / 2;
					auto inRoom = [&]( const QPointF& m ) { for ( const Room& r : rooms ) if ( r.m.containsPoint( m, Qt::OddEvenFill ) ) return true; return false; };
					const bool plus = inRoom( mid + n * 0.6 ), minus = inRoom( mid - n * 0.6 );
					if ( minus && !plus ) side = -1;
				}
				const QPointF nn = n * side;
				p.setBrush( Qt::NoBrush );
				auto leaf = [&]( const QPointF& hinge, const QPointF& toward, double w )
				{
					p.setPen( QPen( l.opening, 3.0 ) );
					p.drawLine( f.sheet( hinge ), f.sheet( hinge + nn * w ) );
					QPolygonF arc;
					for ( int s = 0; s <= 24; ++s )
					{
						const double th = s * ( kPi / 2 ) / 24.0;
						arc << f.sheet( hinge + ( nn * std::cos( th ) + toward * std::sin( th ) ) * w );
					}
					p.setPen( QPen( l.opening, 1.6 ) ); // (solid and thin, as the architect's plan draws a swing)
					p.drawPolyline( arc );
					QPolygonF swing( arc );
					swing.prepend( f.sheet( hinge ) );
					swings.push_back( swing );
				};
				if ( len > 1.4 && len <= 2.6 ) // (a double door)
				{
					leaf( a, u, len / 2 );
					leaf( b, -u, len / 2 );
				}
				else if ( len <= 1.4 )
					leaf( a, u, len );
				else // (a wide opening - a shop front, a garage: its jambs only)
				{
					p.setPen( QPen( l.opening, 3.0 ) );
					p.drawLine( f.sheet( a - n * ( t / 2 ) ), f.sheet( a + n * ( t / 2 ) ) );
					p.drawLine( f.sheet( b - n * ( t / 2 ) ), f.sheet( b + n * ( t / 2 ) ) );
					p.setPen( QPen( l.opening, 1.8, Qt::DashLine ) );
					p.drawLine( f.sheet( a ), f.sheet( b ) );
				}
			}

			// ---- the furniture ----
			if ( l.furnitureOn && plan.furniture )
			{
				for ( const SurveyTools::PlanObject& o : plan.objects )
				{
					QPolygonF s;
					for ( size_t j = 0; j + 1 < o.outline.size(); j += 2 ) s << f.at( o.outline[j], o.outline[j + 1] );
					if ( s.size() < 4 ) continue;
					furniturePolys.push_back( s );
					// its own axes: along its longer side (u) and across (v)
					const QPointF e0 = s[1] - s[0], e1 = s[2] - s[1];
					const bool    firstLong = std::hypot( e0.x(), e0.y() ) >= std::hypot( e1.x(), e1.y() );
					const QPointF c = ( s[0] + s[1] + s[2] + s[3] ) / 4;
					const QPointF U = firstLong ? e0 : e1, V = firstLong ? e1 : e0; // (full lengths)
					auto pt = [&]( double a, double b ) { return c + U * a + V * b; }; // (a, b from -0.5 to 0.5)
					p.setPen( QPen( l.furniture, 2.2, l.dashedObject && o.kind == 0 ? Qt::DashLine : Qt::SolidLine ) );
					p.setBrush( l.furnitureFill );
					switch ( o.kind )
					{
						case 1: // a chair: its seat and its back
							p.drawPolygon( s );
							p.drawLine( pt( -0.5, 0.3 ), pt( 0.5, 0.3 ) );
							break;
						case 2: // a table: its top, a rim inside
							p.drawPolygon( s );
							p.drawPolygon( QPolygonF( { pt( -0.42, -0.38 ), pt( 0.42, -0.38 ), pt( 0.42, 0.38 ), pt( -0.42, 0.38 ) } ) );
							break;
						case 3: // a cabinet or shelf: crossed
							p.drawPolygon( s );
							p.drawLine( s[0], s[2] );
							p.drawLine( s[1], s[3] );
							break;
						case 4: // a sofa: the seat, its back and its arms
							p.drawPolygon( s );
							p.drawLine( pt( -0.5, 0.25 ), pt( 0.5, 0.25 ) );
							p.drawLine( pt( -0.38, 0.25 ), pt( -0.38, -0.5 ) );
							p.drawLine( pt( 0.38, 0.25 ), pt( 0.38, -0.5 ) );
							break;
						case 5: // a stool
						{
							const double r = std::min( std::hypot( U.x(), U.y() ), std::hypot( V.x(), V.y() ) ) / 2;
							p.drawEllipse( c, r, r );
							break;
						}
						default: // (something not known for what it is: faint, so it does not crowd the plan)
							p.setPen( QPen( l.faint, 1.4, Qt::DashLine ) );
							p.drawPolygon( s );
							break;
					}
				}
			}

			// ---- the rooms' names and areas, clear of the walls, and each room's size measured wall to wall (the user, 5 Nov
			// 2026: "make a label for a room", with a friend's plan where each room has its name, its area and red tapes across it
			// from wall face to wall face with their lengths) ----
			if ( l.labels )
			{
				// what a label keeps clear of, on a raster of 4 sheet units (0.4 mm): the walls, the openings and the doors'
				// swings, the furniture drawn, the doors' and windows' widths
				const double q  = 4.0;
				const int    mw = static_cast<int>( kSheetW / q ) + 1, mh = static_cast<int>( kSheetH / q ) + 1;
				auto tagFont = [&]() { return fontOf( 17.0 ); };
				auto tagRect = [&]( const Tag& t )
				{
					const QFontMetricsF fm( tagFont() );
					const double w = fm.horizontalAdvance( t.text ) + 6, h = fm.height();
					const double c = std::fabs( std::cos( t.angle * kPi / 180.0 ) ), sn = std::fabs( std::sin( t.angle * kPi / 180.0 ) );
					const double bw = w * c + h * sn, bh = w * sn + h * c;
					return QRectF( t.at.x() - bw / 2, t.at.y() - bh / 2, bw, bh );
				};
				std::vector<int> sum( static_cast<size_t>( mw + 1 ) * ( mh + 1 ), 0 );
				{
					QImage mask( mw, mh, QImage::Format_Grayscale8 );
					mask.fill( 0 );
					{
						QPainter mp( &mask );
						mp.scale( 1.0 / q, 1.0 / q );
						mp.setPen( QPen( Qt::white, 6.0 ) );
						mp.setBrush( Qt::white );
						mp.drawPath( walls );
						for ( const QPolygonF& o : openPolys ) mp.drawPolygon( o );
						for ( const QPolygonF& s : swings ) mp.drawPolygon( s );
						for ( const QPolygonF& s : furniturePolys ) mp.drawPolygon( s );
						for ( const Tag& t : tags ) mp.drawRect( tagRect( t ) );
					}
					for ( int y = 0; y < mh; ++y )
					{
						const uchar* row = mask.constScanLine( y );
						for ( int x = 0; x < mw; ++x )
							sum[static_cast<size_t>( y + 1 ) * ( mw + 1 ) + x + 1] = ( row[x] > 0 ? 1 : 0 ) + sum[static_cast<size_t>( y ) * ( mw + 1 ) + x + 1]
							                                                         + sum[static_cast<size_t>( y + 1 ) * ( mw + 1 ) + x] - sum[static_cast<size_t>( y ) * ( mw + 1 ) + x];
					}
				}
				auto blocked = [&]( const QRectF& r )
				{
					const int x0 = static_cast<int>( std::floor( r.left() / q ) ), y0 = static_cast<int>( std::floor( r.top() / q ) );
					const int x1 = static_cast<int>( std::ceil( r.right() / q ) ), y1 = static_cast<int>( std::ceil( r.bottom() / q ) );
					if ( x0 < 0 || y0 < 0 || x1 > mw || y1 > mh ) return true;
					return sum[static_cast<size_t>( y1 ) * ( mw + 1 ) + x1] - sum[static_cast<size_t>( y0 ) * ( mw + 1 ) + x1]
					     - sum[static_cast<size_t>( y1 ) * ( mw + 1 ) + x0] + sum[static_cast<size_t>( y0 ) * ( mw + 1 ) + x0] > 0;
				};
				std::vector<QRectF> placed; // (the labels already put down)

				// a label: its name over its area, or the two side by side (a long narrow room), at a size (the name's)
				auto boxOf = [&]( const QStringList& text, double size, bool oneLine )
				{
					double w = 0.0, h = 0.0;
					for ( int i = 0; i < text.size(); ++i )
					{
						const QFontMetricsF m( fontOf( i == 0 ? size : size * 0.8, i == 0 ) );
						if ( oneLine ) { w += m.horizontalAdvance( text[i] ) + ( i ? 0.4 * size : 0.0 ); h = std::max( h, m.height() ); }
						else { w = std::max( w, m.horizontalAdvance( text[i] ) ); h += m.height(); }
					}
					return QSizeF( w, h );
				};
				auto drawLabel = [&]( const QStringList& text, double size, bool oneLine, const QPointF& c )
				{
					p.setPen( l.text );
					const QSizeF b = boxOf( text, size, oneLine );
					double x = c.x() - b.width() / 2, y = c.y() - b.height() / 2;
					for ( int i = 0; i < text.size(); ++i )
					{
						p.setFont( fontOf( i == 0 ? size : size * 0.8, i == 0 ) );
						const QFontMetricsF m( p.font() );
						if ( oneLine )
						{
							if ( i ) x += 0.4 * size;
							p.drawText( QRectF( x, c.y() - b.height() / 2, m.horizontalAdvance( text[i] ) + 2, b.height() ), Qt::AlignLeft | Qt::AlignVCenter, text[i] );
							x += m.horizontalAdvance( text[i] );
						}
						else
						{
							p.drawText( QRectF( c.x() - 600, y, 1200, m.height() ), Qt::AlignCenter, text[i] );
							y += m.height();
						}
					}
				};
				// where it goes: as large as it fits (from 'big' down to 'small'), the nearest place to 'pole' it fits, clear of
				// the walls, the doors, the furniture and the other labels and in its room ('inside')
				auto place = [&]( const QStringList& text, const QPointF& pole, double big, double small, const QRectF& area,
				                  const std::function<bool( const QRectF& )>& inside, QRectF& box, double& size, bool& oneLine )
				{
					std::vector<QPointF> spots;
					const double step = std::max( 5.0, 0.08 * f.k );
					for ( double y = area.top(); y <= area.bottom(); y += step )
						for ( double x = area.left(); x <= area.right(); x += step ) spots.emplace_back( x, y );
					std::sort( spots.begin(), spots.end(), [&]( const QPointF& a, const QPointF& b )
					           { return std::hypot( a.x() - pole.x(), a.y() - pole.y() ) < std::hypot( b.x() - pole.x(), b.y() - pole.y() ); } );
					for ( double s = big;; s *= 0.9 )
					{
						if ( s < small ) s = small;
						for ( bool one : { false, true } )
						{
							const QSizeF b   = boxOf( text, s, one );
							const double pad = 0.25 * s;
							for ( const QPointF& c : spots )
							{
								const QRectF r( c.x() - b.width() / 2, c.y() - b.height() / 2, b.width(), b.height() );
								const QRectF padded = r.adjusted( -pad, -pad, pad, pad );
								if ( !inside( r ) || blocked( padded ) ) continue;
								if ( std::any_of( placed.begin(), placed.end(), [&]( const QRectF& o ) { return o.intersects( padded ); } ) ) continue;
								box = r; size = s; oneLine = one;
								return true;
							}
						}
						if ( s <= small ) return false;
					}
				};
				// a tape across the room from 'from', both ways along 'dir' to the walls' faces (or a door's, a window's): the
				// room's size there, as measured on the scan - false when it meets no wall within 30 m either way
				auto tape = [&]( const QPointF& from, const QPointF& dir, QPointF& a, QPointF& b )
				{
					auto reach = [&]( const QPointF& d )
					{
						double best = 3000.0 * f.k / 100.0;
						for ( const std::vector<QPolygonF>* set : { &wallPolys, &openPolys } )
							for ( const QPolygonF& sh : *set )
							{
								if ( sh.containsPoint( from, Qt::OddEvenFill ) ) return 0.0;
								for ( int i = 0; i < sh.size(); ++i )
								{
									const QPointF e = sh[( i + 1 ) % sh.size()] - sh[i], w = sh[i] - from;
									const double  den = d.x() * e.y() - d.y() * e.x();
									if ( std::fabs( den ) < 1e-12 ) continue;
									const double t = ( w.x() * e.y() - w.y() * e.x() ) / den, s = ( w.x() * d.y() - w.y() * d.x() ) / den;
									if ( t > 0.0 && s >= 0.0 && s <= 1.0 && t < best ) best = t;
								}
							}
						return best;
					};
					const double limit = 3000.0 * f.k / 100.0;
					const double ta = reach( -dir ), tb = reach( dir );
					if ( ta <= 0.0 || tb <= 0.0 || ta >= limit || tb >= limit ) return false;
					a = from - dir * ta;
					b = from + dir * tb;
					return true;
				};
				// the tapes beside a label: one across the room under it (or over it), one up the room beside it, each its length
				// written along it - the size a tape measure gives between the walls' faces
				auto tapes = [&]( const QRectF& box, double size, const std::function<bool( const QPointF& )>& inRoom )
				{
					const double gap = 0.18 * f.k, textSize = std::max( 15.0, 0.75 * size );
					p.setFont( fontOf( textSize ) );
					const QFontMetricsF fm( p.font() );
					for ( int across = 0; across < 2; ++across )
					{
						const QPointF dir = across == 0 ? QPointF( 1, 0 ) : QPointF( 0, 1 );
						for ( double side : { 1.0, -1.0 } )
						{
							const QPointF from = across == 0 ? QPointF( box.center().x(), side > 0 ? box.bottom() + gap : box.top() - gap )
							                                 : QPointF( side > 0 ? box.right() + gap : box.left() - gap, box.center().y() );
							QPointF a, b;
							if ( !inRoom( from ) || !tape( from, dir, a, b ) ) continue;
							const double len = std::hypot( b.x() - a.x(), b.y() - a.y() ) / f.k;
							if ( len < 0.4 ) continue;
							p.setPen( QPen( l.accent, 1.8 ) );
							p.drawLine( a, b );
							const QPointF n( -dir.y(), dir.x() );
							for ( const QPointF& e : { a, b } ) p.drawLine( e - ( dir + n ) * 9.0, e + ( dir + n ) * 9.0 ); // (its ends ticked)
							const QString text = metresText( len );
							p.save();
							p.translate( ( a + b ) / 2 );
							if ( across ) p.rotate( -90.0 );
							// (its length on the side away from the label)
							const double y = side > 0 ? 4.0 : -fm.height() - 4.0; // (turned for the one up the room: its "down" to the right)
							p.setPen( l.accent );
							p.drawText( QRectF( -fm.horizontalAdvance( text ) / 2 - 4, y, fm.horizontalAdvance( text ) + 8, fm.height() ), Qt::AlignCenter, text );
							p.restore();
							break;
						}
					}
				};
				auto areaText = []( double m2, bool about ) { return QStringLiteral( "%1%2 m%3" ).arg( about ? "about " : "" ).arg( m2, 0, 'f', about ? 0 : 1 ).arg( QChar( 0x00B2 ) ); };

				// the rooms, the smallest first (the least room to put a label in)
				std::vector<size_t> order( rooms.size() );
				for ( size_t i = 0; i < order.size(); ++i ) order[i] = i;
				std::sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return rooms[a].area < rooms[b].area; } );
				for ( size_t i : order )
				{
					const Room&  r  = rooms[i];
					const QRectF bb = r.m.boundingRect();
					const QStringList text{ r.name, areaText( r.area, false ) };
					auto inside = [&]( const QRectF& box )
					{
						for ( const QPointF& c : { box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight(), box.center() } )
							if ( !r.s.containsPoint( c, Qt::OddEvenFill ) ) return false;
						return true;
					};
					const double big = std::max( 18.0, std::min( 34.0, std::min( bb.width(), bb.height() ) * f.k / 5.0 ) );
					QRectF box;
					double size = 13.0;
					bool   one  = false;
					if ( !place( text, r.label, big, 13.0, r.s.boundingRect(), inside, box, size, one ) )
					{
						const QSizeF b = boxOf( text, 13.0, false ); // (no room clear anywhere: in its middle, small)
						box = QRectF( r.label.x() - b.width() / 2, r.label.y() - b.height() / 2, b.width(), b.height() );
					}
					placed.push_back( box.adjusted( -0.25 * size, -0.25 * size, 0.25 * size, 0.25 * size ) );
					drawLabel( text, size, one, box.center() );
					tapes( box, size, [&]( const QPointF& c ) { return r.s.containsPoint( c, Qt::OddEvenFill ); } );
				}
				// the spaces the rooms leave out (an open hall), each named too, as on the architect's plan every space is
				for ( const Space& s : OpenSpaces( plan ) )
				{
					const QPointF pole = f.at( s.at.x(), s.at.y() );
					const QStringList text{ s.name, areaText( s.area, true ) };
					auto outOfRooms = [&]( const QPointF& c ) { for ( const Room& r : rooms ) if ( r.s.containsPoint( c, Qt::OddEvenFill ) ) return false; return true; };
					auto inside = [&]( const QRectF& box )
					{
						for ( const QPointF& c : { box.topLeft(), box.topRight(), box.bottomLeft(), box.bottomRight(), box.center() } )
							if ( !outOfRooms( c ) ) return false;
						return true;
					};
					const double reachOut = 0.5 * std::max( s.width, s.depth ) * f.k;
					const QRectF around( pole.x() - reachOut, pole.y() - reachOut, 2 * reachOut, 2 * reachOut );
					const double big = std::max( 18.0, std::min( s.area > 100.0 ? 40.0 : 34.0, std::min( s.width, s.depth ) * f.k / 5.0 ) );
					QRectF box;
					double size = 13.0;
					bool   one  = false;
					if ( !place( text, pole, big, 13.0, around, inside, box, size, one ) )
					{
						const QSizeF b = boxOf( text, 13.0, false );
						box = QRectF( pole.x() - b.width() / 2, pole.y() - b.height() / 2, b.width(), b.height() );
					}
					placed.push_back( box.adjusted( -0.25 * size, -0.25 * size, 0.25 * size, 0.25 * size ) );
					drawLabel( text, size, one, box.center() );
					tapes( box, size, outOfRooms );
				}
				// the doors' and windows' widths
				p.setFont( tagFont() );
				p.setPen( l.accent );
				for ( const Tag& t : tags )
				{
					p.save();
					p.translate( t.at );
					p.rotate( t.angle );
					const QFontMetricsF fm( p.font() );
					p.drawText( QRectF( -fm.horizontalAdvance( t.text ) / 2 - 3, -fm.height() / 2, fm.horizontalAdvance( t.text ) + 6, fm.height() ), Qt::AlignCenter, t.text );
					p.restore();
				}
			}
		}

		// ---- the dimensions: a chain along each side - each piece between two walls that meet it - each wall too for a survey ----
		if ( l.dims )
		{
			// (the building's own extent, without the margin)
			const double bx0 = minX + 0.3, by0 = minY + 0.3, bx1 = maxX - 0.3, by1 = maxY - 0.3;
			for ( Side side : { Top, Bottom, Left, Right } )
			{
				const std::vector<double> stops = chainStops( plan, f, side, bx0, by0, bx1, by1 );
				const bool    alongX = side == Top || side == Bottom;
				const double  at     = side == Top ? by1 : side == Bottom ? by0 : side == Left ? bx0 : bx1;
				const QPointF out    = side == Top ? QPointF( 0, -1 ) : side == Bottom ? QPointF( 0, 1 ) : side == Left ? QPointF( -1, 0 ) : QPointF( 1, 0 ); // (on the sheet, y down)
				const double textSize = stops.size() > 2 ? 26.0 : 30.0;
				int lastRow = 0;
				for ( size_t i = 0; i + 1 < stops.size(); ++i )
				{
					const QPointF a = alongX ? QPointF( stops[i], at ) : QPointF( at, stops[i] ), b = alongX ? QPointF( stops[i + 1], at ) : QPointF( at, stops[i + 1] );
					const QString text = metresText( stops[i + 1] - stops[i] );
					// (a piece too short for its text - a wall's thickness - has it a row out, the next short one two)
					int row = 0;
					if ( dimensionTextWidth( text, textSize ) + 24.0 > ( stops[i + 1] - stops[i] ) * f.k ) row = lastRow == 1 ? 2 : 1;
					lastRow = row;
					dimension( p, l, f.sheet( a ), f.sheet( b ), out, 100.0, text, textSize, row );
				}
				// the whole side further out, as the friend's plan the user showed has it ("6.32 m total width")
				if ( stops.size() > 2 )
				{
					const QPointF a = alongX ? QPointF( stops.front(), at ) : QPointF( at, stops.front() ), b = alongX ? QPointF( stops.back(), at ) : QPointF( at, stops.back() );
					dimension( p, l, f.sheet( a ), f.sheet( b ), out, 225.0,
					           QStringLiteral( "%1 total %2" ).arg( metresText( stops.back() - stops.front() ), alongX ? "width" : "length" ), 30.0 );
				}
			}
			if ( l.allDims )
				for ( const SurveyTools::PlanLine& line : plan.lines )
				{
					if ( line.kind != 0 ) continue;
					const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
					const double  len = std::hypot( b.x() - a.x(), b.y() - a.y() );
					if ( len < 1.0 ) continue;
					const QPointF u = ( b - a ) / len;
					const QPointF ns( u.y(), u.x() ); // (on the sheet, y down: the normal one way)
					p.save();
					const QPointF mid = f.sheet( ( a + b ) / 2 );
					p.translate( mid );
					double deg = -std::atan2( u.y(), u.x() ) * 180.0 / kPi;
					if ( deg > 90.0 || deg < -90.0 ) deg += 180.0;
					p.rotate( deg );
					p.setFont( fontOf( 17 ) );
					p.setPen( l.accent );
					p.drawText( QRectF( -300, -( thickness( line ) * f.k / 2 ) - 26, 600, 24 ), Qt::AlignCenter, metresText( len ) );
					p.restore();
					(void)ns;
				}
		}

		// ---- the north arrow ----
		{
			const QPointF north = f.sheet( f.metres( 0, 0 ) + QPointF( std::sin( plan.angle ), std::cos( plan.angle ) ) ) - f.sheet( f.metres( 0, 0 ) );
			const double  len = std::hypot( north.x(), north.y() );
			const QPointF u = len > 0 ? north / len : QPointF( 0, -1 ), n( -u.y(), u.x() );
			const QPointF c( kSheetW - margin - 110, margin + 140 );
			p.setPen( QPen( l.text, 3 ) );
			p.setBrush( Qt::NoBrush );
			p.drawEllipse( c, 70, 70 );
			p.setBrush( l.text );
			p.drawPolygon( QPolygonF( { c + u * 62, c - u * 40 + n * 24, c - u * 20, c - u * 40 - n * 24 } ) );
			p.setFont( fontOf( 30, true ) );
			p.drawText( QRectF( c.x() + u.x() * 105 - 40, c.y() + u.y() * 105 - 22, 80, 44 ), Qt::AlignCenter, "N" );
		}

		// ---- the title block ----
		{
			const QRectF tb( margin, kSheetH - margin - titleH, kSheetW - 2 * margin, titleH );
			p.setPen( QPen( l.text, 4 ) );
			p.setBrush( Qt::NoBrush );
			p.drawRect( tb );
			p.setBrush( l.accent );
			p.setPen( Qt::NoPen );
			p.drawRect( QRectF( tb.left(), tb.top(), 18, tb.height() ) );
			p.setPen( l.text );
			p.setFont( fontOf( 58, true ) );
			p.drawText( QRectF( tb.left() + 60, tb.top() + 20, 1700, 80 ), Qt::AlignLeft | Qt::AlignVCenter,
			            l.outlineOnly ? QStringLiteral( "FOOTPRINT" ) : QStringLiteral( "FLOOR PLAN" ) );
			p.setFont( fontOf( 34 ) );
			p.drawText( QRectF( tb.left() + 60, tb.top() + 110, 1700, 50 ), Qt::AlignLeft | Qt::AlignVCenter, plan.level );
			p.drawText( QRectF( tb.left() + 60, tb.top() + 165, 1700, 50 ), Qt::AlignLeft | Qt::AlignVCenter, plan.title );
			p.setFont( fontOf( 30 ) );
			const double rx = tb.right() - 1350;
			p.drawText( QRectF( rx, tb.top() + 25, 1300, 45 ), Qt::AlignRight | Qt::AlignVCenter,
			            QStringLiteral( "Scale %1   |   %2 m wide x %3 m deep" ).arg( scaleNote ).arg( W - 0.6, 0, 'f', 2 ).arg( D - 0.6, 0, 'f', 2 ) );
			p.drawText( QRectF( rx, tb.top() + 75, 1300, 45 ), Qt::AlignRight | Qt::AlignVCenter,
			            QStringLiteral( "Style: %1   |   %2" ).arg( StyleName( style ), QDate::currentDate().toString( "d MMM yyyy" ) ) );
			p.drawText( QRectF( rx, tb.top() + 125, 1300, 45 ), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral( "Leica Cloud Mapper - drawn from the scan" ) );
			// the scale bar: 5 or 10 m in metre blocks
			const double barM = ( W > 40.0 ? 20.0 : W > 15.0 ? 10.0 : 5.0 ), step = barM / 5.0;
			const double bx = tb.center().x() - barM * f.k / 2 + 100, by = tb.top() + 150;
			for ( int i = 0; i < 5; ++i )
			{
				p.setPen( QPen( l.text, 2 ) );
				p.setBrush( i % 2 ? l.paper : l.text );
				p.drawRect( QRectF( bx + i * step * f.k, by, step * f.k, 22 ) );
			}
			p.setFont( fontOf( 24 ) );
			p.setPen( l.text );
			for ( int i = 0; i <= 5; i += 5 )
				p.drawText( QRectF( bx + i * step * f.k - 100, by - 40, 200, 34 ), Qt::AlignCenter, QStringLiteral( "%1 m" ).arg( i * step, 0, 'f', 0 ) );
		}
		return true;
	}
}

int StyleCount()
{
	return 10;
}

std::vector<QString> RoomNames( const Plan& plan )
{
	Frame f;
	f.ca   = std::cos( plan.angle );
	f.sa   = std::sin( plan.angle );
	f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
	const size_t n = plan.rooms.size();
	std::vector<QString> kind( n );
	std::vector<double>  area( n, 0.0 );
	for ( size_t r = 0; r < n; ++r )
	{
		const SurveyTools::PlanRoom& room = plan.rooms[r];
		QPolygonF m, g;
		for ( size_t j = 0; j + 1 < room.outline.size(); j += 2 )
		{
			m << f.metres( room.outline[j], room.outline[j + 1] );
			g << QPointF( room.outline[j], room.outline[j + 1] );
		}
		area[r] = room.area / ( f.unit * f.unit );
		int kinds[6] = { 0, 0, 0, 0, 0, 0 };
		for ( const SurveyTools::PlanObject& o : plan.objects )
			if ( g.size() >= 3 && g.containsPoint( QPointF( o.cx, o.cy ), Qt::OddEvenFill ) ) ++kinds[std::max( 0, std::min( 5, o.kind ) )];
		kind[r] = m.size() >= 3 ? roomKind( m, area[r], kinds ) : QStringLiteral( "Room" );
	}
	// numbered, the largest first, when there are several of a kind ("Room" always)
	std::vector<size_t> order( n );
	for ( size_t i = 0; i < n; ++i ) order[i] = i;
	std::stable_sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return area[a] > area[b]; } );
	std::map<QString, int> total, counted;
	for ( const QString& k : kind ) ++total[k];
	std::vector<QString> names( n );
	for ( size_t i : order )
		names[i] = ( total[kind[i]] > 1 || kind[i] == QLatin1String( "Room" ) ) ? QStringLiteral( "%1 %2" ).arg( kind[i] ).arg( ++counted[kind[i]] ) : kind[i];
	return names;
}

namespace
{
	//! The plan on a raster (metres, turned), for what its walls close in: the walls, doors and windows drawn as wide as their
	//! thickness plus 'reach' either side - which closes gaps up to twice that - and what the outside reaches flooded
	struct Closure
	{
		double x0 = 0.0, y1 = 0.0, cell = 0.0; //!< the raster's left and top (metres, turned) and its cell (m)
		int    nx = 0, ny = 0;
		std::vector<int> label;                //!< -1 wall, -2 outside, 0 closed in
		QPointF px( const QPointF& m ) const { return QPointF( ( m.x() - x0 ) / cell, ( y1 - m.y() ) / cell ); }
		QPointF metres( int i ) const { return QPointF( x0 + ( i % nx + 0.5 ) * cell, y1 - ( i / nx + 0.5 ) * cell ); }
		int at( const QPointF& m ) const
		{
			const QPointF q = px( m );
			const int x = static_cast<int>( q.x() ), y = static_cast<int>( q.y() );
			return x >= 0 && y >= 0 && x < nx && y < ny ? y * nx + x : -1;
		}
	};

	bool closureOf( const Plan& plan, const Frame& f, double minX, double minY, double maxX, double maxY, double reach, Closure& c )
	{
		const double pad = reach + 0.5;
		const double W = maxX - minX + 2 * pad, D = maxY - minY + 2 * pad;
		c.cell = std::max( 0.08, std::sqrt( W * D / 3.0e6 ) );
		c.nx   = static_cast<int>( std::ceil( W / c.cell ) );
		c.ny   = static_cast<int>( std::ceil( D / c.cell ) );
		c.x0   = minX - pad;
		c.y1   = maxY + pad;
		if ( c.nx < 8 || c.ny < 8 ) return false;
		QImage mask( c.nx, c.ny, QImage::Format_Grayscale8 );
		mask.fill( 0 );
		{
			QPainter p( &mask );
			for ( const SurveyTools::PlanLine& line : plan.lines )
			{
				const double t = wallThickness( f, line, minX, minY, maxX, maxY );
				p.setPen( QPen( QColor( 255, 255, 255 ), ( t + 2 * reach ) / c.cell, Qt::SolidLine, Qt::RoundCap ) );
				p.drawLine( c.px( f.metres( line.x0, line.y0 ) ), c.px( f.metres( line.x1, line.y1 ) ) );
			}
		}
		const int nx = c.nx, ny = c.ny;
		c.label.assign( static_cast<size_t>( nx ) * ny, 0 );
		for ( int y = 0; y < ny; ++y )
		{
			const uchar* row = mask.constScanLine( y );
			for ( int x = 0; x < nx; ++x )
				if ( row[x] > 127 ) c.label[static_cast<size_t>( y ) * nx + x] = -1;
		}
		// the outside: from the raster's edge
		std::vector<int> queue;
		for ( int y = 0; y < ny; ++y )
			for ( int x = 0; x < nx; ++x )
				if ( ( x == 0 || y == 0 || x + 1 == nx || y + 1 == ny ) && c.label[static_cast<size_t>( y ) * nx + x] == 0 )
				{
					c.label[static_cast<size_t>( y ) * nx + x] = -2;
					queue.push_back( y * nx + x );
				}
		for ( size_t q = 0; q < queue.size(); ++q )
		{
			const int i = queue[q], x = i % nx, y = i / nx;
			const int next[4] = { x > 0 ? i - 1 : -1, x + 1 < nx ? i + 1 : -1, y > 0 ? i - nx : -1, y + 1 < ny ? i + nx : -1 };
			for ( int j : next )
				if ( j >= 0 && c.label[j] == 0 )
				{
					c.label[j] = -2;
					queue.push_back( j );
				}
		}
		return true;
	}
}

void Inside( const Plan& plan, std::vector<bool>& lines, std::vector<bool>& objects )
{
	lines.assign( plan.lines.size(), true );
	objects.assign( plan.objects.size(), true );
	Frame f;
	f.ca   = std::cos( plan.angle );
	f.sa   = std::sin( plan.angle );
	f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
	double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
	const double reach = 1.0;
	Closure c;
	if ( !extentOf( plan, f, minX, minY, maxX, maxY ) || !closureOf( plan, f, minX, minY, maxX, maxY, reach, c ) ) return;
	// the building: each piece of the raster the outside does not reach (its walls, as wide as drawn, and what they close in),
	// kept when it closes in a space of 8 m2 or more - a wall standing on its own outside (a porch, a fence, a shed's) is a
	// piece of its own with nothing closed in. (Testing the lines against the closed-in cells alone lost the small offices
	// of TSS: their walls drawn 1 m wider fill them)
	const size_t N = c.label.size();
	std::vector<int> piece( N, -1 );
	std::vector<char> keepPiece;
	std::vector<int> queue;
	for ( size_t s = 0; s < N; ++s )
	{
		if ( c.label[s] == -2 || piece[s] >= 0 ) continue;
		const int id = static_cast<int>( keepPiece.size() );
		size_t closedIn = 0;
		piece[s] = id;
		queue.assign( 1, static_cast<int>( s ) );
		for ( size_t q = 0; q < queue.size(); ++q )
		{
			const int i = queue[q], x = i % c.nx, y = i / c.nx;
			closedIn += c.label[i] == 0 ? 1 : 0;
			const int next[4] = { x > 0 ? i - 1 : -1, x + 1 < c.nx ? i + 1 : -1, y > 0 ? i - c.nx : -1, y + 1 < c.ny ? i + c.nx : -1 };
			for ( int j : next )
				if ( j >= 0 && c.label[j] != -2 && piece[j] < 0 )
				{
					piece[j] = id;
					queue.push_back( j );
				}
		}
		keepPiece.push_back( closedIn * c.cell * c.cell >= 8.0 ? 1 : 0 );
	}
	if ( std::none_of( keepPiece.begin(), keepPiece.end(), []( char k ) { return k != 0; } ) ) return; // (nothing closed in: all of it kept)
	auto inBuilding = [&]( const QPointF& m ) { const int i = c.at( m ); return i >= 0 && piece[i] >= 0 && keepPiece[piece[i]]; };
	for ( size_t k = 0; k < plan.lines.size(); ++k )
	{
		const SurveyTools::PlanLine& line = plan.lines[k];
		const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
		const int steps = std::max( 1, static_cast<int>( std::hypot( b.x() - a.x(), b.y() - a.y() ) / c.cell ) );
		bool in = false;
		for ( int s = 0; s <= steps && !in; ++s ) in = inBuilding( a + ( b - a ) * ( static_cast<double>( s ) / steps ) );
		lines[k] = in;
	}
	for ( size_t k = 0; k < plan.objects.size(); ++k ) objects[k] = inBuilding( f.metres( plan.objects[k].cx, plan.objects[k].cy ) );
}

std::vector<Space> OpenSpaces( const Plan& plan )
{
	Frame f;
	f.ca   = std::cos( plan.angle );
	f.sa   = std::sin( plan.angle );
	f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
	double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
	if ( !extentOf( plan, f, minX, minY, maxX, maxY ) ) return {};
	// what the walls close in once their gaps up to 2 m are closed (walls drawn 1 m wider either side)
	const double reach = 1.0;
	Closure closure;
	if ( !closureOf( plan, f, minX, minY, maxX, maxY, reach, closure ) ) return {};
	const int    nx = closure.nx, ny = closure.ny;
	const double cell = closure.cell;
	auto px = [&]( const QPointF& m ) { return closure.px( m ); };
	QImage rooms( nx, ny, QImage::Format_Grayscale8 );
	rooms.fill( 0 );
	{
		QPainter p( &rooms );
		p.setPen( Qt::NoPen );
		p.setBrush( QColor( 255, 255, 255 ) );
		for ( const SurveyTools::PlanRoom& r : plan.rooms )
		{
			QPolygonF poly;
			for ( size_t j = 0; j + 1 < r.outline.size(); j += 2 ) poly << px( f.metres( r.outline[j], r.outline[j + 1] ) );
			if ( poly.size() >= 3 ) p.drawPolygon( poly );
		}
	}
	// 0 closed in, -1 wall or outside, else the space's number
	std::vector<int>& label = closure.label;
	for ( int& v : label )
		if ( v == -2 ) v = -1;
	std::vector<int> queue;
	auto flood = [&]( int start, int value, std::vector<int>* cells )
	{
		queue.assign( 1, start );
		label[start] = value;
		for ( size_t q = 0; q < queue.size(); ++q )
		{
			const int i = queue[q], x = i % nx, y = i / nx;
			if ( cells ) cells->push_back( i );
			const int next[4] = { x > 0 ? i - 1 : -1, x + 1 < nx ? i + 1 : -1, y > 0 ? i - nx : -1, y + 1 < ny ? i + nx : -1 };
			for ( int j : next )
				if ( j >= 0 && label[j] == 0 )
				{
					label[j] = value;
					queue.push_back( j );
				}
		}
	};
	const double sq = cell * cell;
	std::vector<int> slot( label.size(), -1 ); // (a cell's place in the space's list, while one is looked at)
	std::vector<Space> spaces;
	std::vector<QString> kinds;
	int next = 0;
	for ( int start = 0; start < nx * ny; ++start )
	{
		if ( label[start] != 0 ) continue;
		std::vector<int> cells;
		flood( start, ++next, &cells );
		// its area with the 1 m taken off along its edge put back; a room already found is not counted again
		size_t inRoom = 0, edge = 0;
		int    x0 = nx, y0 = ny, x1 = 0, y1 = 0;
		for ( int i : cells )
		{
			const int x = i % nx, y = i / nx;
			if ( rooms.constScanLine( y )[x] > 127 ) ++inRoom;
			if ( x == 0 || y == 0 || x + 1 == nx || y + 1 == ny || label[i - 1] != next || label[i + 1] != next || label[i - nx] != next || label[i + nx] != next ) ++edge;
			x0 = std::min( x0, x ); x1 = std::max( x1, x ); y0 = std::min( y0, y ); y1 = std::max( y1, y );
		}
		const double area = cells.size() * sq + edge * cell * reach + 4 * reach * reach;
		if ( area < 8.0 || inRoom > 0.3 * cells.size() ) continue;
		// its name's place: furthest in from its edge (8 neighbours, in cells)
		std::vector<int> dist( cells.size(), -1 );
		for ( size_t c = 0; c < cells.size(); ++c ) slot[cells[c]] = static_cast<int>( c );
		std::vector<size_t> wave;
		for ( size_t c = 0; c < cells.size(); ++c )
		{
			const int i = cells[c], x = i % nx, y = i / nx;
			bool border = false;
			for ( int dy = -1; dy <= 1 && !border; ++dy )
				for ( int dx = -1; dx <= 1 && !border; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					border = xx < 0 || yy < 0 || xx >= nx || yy >= ny || label[static_cast<size_t>( yy ) * nx + xx] != next;
				}
			if ( border )
			{
				dist[c] = 0;
				wave.push_back( c );
			}
		}
		for ( size_t w = 0; w < wave.size(); ++w )
		{
			const int i = cells[wave[w]], x = i % nx, y = i / nx;
			for ( int dy = -1; dy <= 1; ++dy )
				for ( int dx = -1; dx <= 1; ++dx )
				{
					const int xx = x + dx, yy = y + dy;
					if ( xx < 0 || yy < 0 || xx >= nx || yy >= ny ) continue;
					const int c = slot[static_cast<size_t>( yy ) * nx + xx];
					if ( c < 0 || dist[c] >= 0 ) continue;
					dist[c] = dist[wave[w]] + 1;
					wave.push_back( static_cast<size_t>( c ) );
				}
		}
		for ( int i : cells ) slot[i] = -1;
		size_t best = 0;
		for ( size_t c = 1; c < cells.size(); ++c )
			if ( dist[c] > dist[best] ) best = c;
		const QPointF m = closure.metres( cells[best] );
		// what it probably is, from its size, its shape and the furniture in it
		int furniture[6] = { 0, 0, 0, 0, 0, 0 };
		for ( const SurveyTools::PlanObject& o : plan.objects )
		{
			const QPointF q = px( f.metres( o.cx, o.cy ) );
			const int     x = static_cast<int>( q.x() ), y = static_cast<int>( q.y() );
			if ( x >= 0 && y >= 0 && x < nx && y < ny && label[static_cast<size_t>( y ) * nx + x] == next ) ++furniture[std::max( 0, std::min( 5, o.kind ) )];
		}
		Space s;
		s.width = ( x1 - x0 + 1 ) * cell + 2 * reach;
		s.depth = ( y1 - y0 + 1 ) * cell + 2 * reach;
		const QPolygonF box( QRectF( 0, 0, s.width, s.depth ) );
		// (not a room closed all round: what it is is not guessed - "Open area", a corridor when long and narrow)
		QString kind = roomKind( box, area, furniture );
		if ( kind != QLatin1String( "Corridor" ) ) kind = QStringLiteral( "Open area" );
		s.at   = QPointF( ( m.x() * f.ca - m.y() * f.sa ) * f.unit, ( m.x() * f.sa + m.y() * f.ca ) * f.unit );
		s.area = area;
		spaces.push_back( s );
		kinds.push_back( kind );
	}
	// numbered when there are several of a kind, the largest first
	std::vector<size_t> order( spaces.size() );
	for ( size_t i = 0; i < order.size(); ++i ) order[i] = i;
	std::stable_sort( order.begin(), order.end(), [&]( size_t a, size_t b ) { return spaces[a].area > spaces[b].area; } );
	std::map<QString, int> total, counted;
	for ( const QString& k : kinds ) ++total[k];
	for ( size_t i : order ) spaces[i].name = total[kinds[i]] > 1 ? QStringLiteral( "%1 %2" ).arg( kinds[i] ).arg( ++counted[kinds[i]] ) : kinds[i];
	return spaces;
}

QString StyleName( int style )
{
	// (customers' words, 5 Nov 2026: the floor plan's button offers the "Outline plan" and the "Architect plan"; the filled
	// footprint, "Outline only" before, is the "Footprint only" so that the two are not taken for each other)
	static const char* names[] = { "Architect plan", "Blueprint", "Coloured rooms", "Leica dark", "Presentation",
	                               "Outline plan", "Hand sketch", "Measured survey", "Minimal", "Footprint only" };
	return QString::fromLatin1( names[std::max( 0, std::min( 9, style ) )] );
}

QString StyleKey( int style )
{
	static const char* keys[] = { "architect", "blueprint", "coloured", "leica", "presentation", "cad", "sketch", "survey", "minimal", "outline" };
	return QString::fromLatin1( keys[std::max( 0, std::min( 9, style ) )] );
}

QString StyleNote( int style )
{
	static const char* notes[] = {
		"thick black walls, doors with their swing, windows, each room named with its size, furniture, measurements along every side",
		"white lines on blue paper",
		"each room a soft colour, its name and area",
		"Leica red walls on black",
		"wood floors, grey walls with a shadow, furniture",
		"thin lines of the walls, doors and windows, each room named - to trace over in AutoCAD",
		"pencil lines on cream paper",
		"every wall and room measured",
		"walls, doors and windows only",
		"the building's footprint, filled" };
	return QString::fromLatin1( notes[std::max( 0, std::min( 9, style ) )] );
}

int StyleFromWords( const QString& text )
{
	static const std::array<const char*, 10> words = {
		"\\b(architect|architectural|like (?:this|the example|an? (?:architect|estate agent)))\\b",
		"\\b(blue ?print|blue paper)\\b",
		"\\b(colou?r(?:ed|ful)? rooms?|rooms? colou?red|colou?r (?:the|each) rooms?|estate agent|real estate|pastel)\\b",
		"\\b(leica (?:dark|red|style)|dark (?:style|mode|theme)|black background|on black)\\b",
		"\\b(presentation|wood(?:en)? floors?|render(?:ed)? plan|with shadows?)\\b",
		"\\b(cad|autocad|line drawing|lines only|thin lines|outline (?:floor ?)?plan|plan outline|thin outline)\\b",
		"\\b(sketch|hand ?drawn|pencil|by hand)\\b",
		"\\b(measured|survey(?:or)? style|all dimensions|every dimension|dimensioned)\\b",
		"\\b(minimal|simple|clean|walls,? doors and windows only)\\b",
		"\\b(outline only|footprint|outline style)\\b" };
	for ( int s = 0; s < static_cast<int>( words.size() ); ++s )
		if ( QRegularExpression( words[s], QRegularExpression::CaseInsensitiveOption ).match( text ).hasMatch() ) return s;
	static const QRegularExpression number( "\\bstyle\\s*(\\d{1,2})\\b|\\b(\\d{1,2})(?:st|nd|rd|th)?\\s+style\\b", QRegularExpression::CaseInsensitiveOption );
	const QRegularExpressionMatch m = number.match( text );
	if ( m.hasMatch() )
	{
		const int k = ( m.captured( 1 ).isEmpty() ? m.captured( 2 ) : m.captured( 1 ) ).toInt();
		if ( k >= 1 && k <= 10 ) return k - 1;
	}
	return -1;
}

bool Draw( const Plan& plan, int style, int dpi, QImage& image, const QString& pdfPath, QString& scaleNote )
{
	style = std::max( 0, std::min( StyleCount() - 1, style ) );
	const int w = static_cast<int>( std::lround( 420.0 / 25.4 * dpi ) ), h = static_cast<int>( std::lround( 297.0 / 25.4 * dpi ) );
	image = QImage( w, h, QImage::Format_RGB32 );
	image.fill( Qt::white );
	{
		QPainter p( &image );
		p.setWindow( 0, 0, static_cast<int>( kSheetW ), static_cast<int>( kSheetH ) );
		p.setViewport( 0, 0, w, h );
		if ( !paint( p, plan, style, scaleNote ) ) return false;
	}
	if ( !pdfPath.isEmpty() )
	{
		QPdfWriter pdf( pdfPath );
		pdf.setPageSize( QPageSize( QPageSize::A3 ) );
		pdf.setPageOrientation( QPageLayout::Landscape );
		pdf.setPageMargins( QMarginsF( 0, 0, 0, 0 ) );
		pdf.setResolution( 300 );
		pdf.setTitle( QStringLiteral( "Floor plan - %1" ).arg( plan.level ) );
		pdf.setCreator( QStringLiteral( "Leica Cloud Mapper" ) );
		QPainter p( &pdf );
		const QRect page = p.viewport();
		p.setWindow( 0, 0, static_cast<int>( kSheetW ), static_cast<int>( kSheetH ) );
		p.setViewport( page );
		QString note;
		paint( p, plan, style, note );
	}
	return true;
}

QImage Preview( const Plan& plan, int width )
{
	const int cols = 5, rows = 2, gap = 16, label = 44;
	const int cw = ( width - ( cols + 1 ) * gap ) / cols, ch = static_cast<int>( cw * 297.0 / 420.0 );
	QImage out( width, rows * ( ch + label + gap ) + gap, QImage::Format_RGB32 );
	out.fill( QColor( 236, 236, 236 ) );
	QPainter p( &out );
	p.setRenderHint( QPainter::SmoothPixmapTransform, true );
	for ( int s = 0; s < StyleCount(); ++s )
	{
		QImage one;
		QString note;
		if ( !Draw( plan, s, 110, one, QString(), note ) ) continue;
		const int x = gap + ( s % cols ) * ( cw + gap ), y = gap + ( s / cols ) * ( ch + label + gap );
		QFont f( "Segoe UI" );
		f.setPixelSize( 26 );
		f.setBold( true );
		p.setFont( f );
		p.setPen( QColor( 30, 30, 30 ) );
		p.drawText( QRect( x, y, cw, label ), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral( "%1  %2" ).arg( s + 1 ).arg( StyleName( s ) ) );
		p.drawImage( QRect( x, y + label, cw, ch ), one );
	}
	return out;
}

namespace
{
	//! A polygon with no holes in the pieces a DXF SOLID fills: itself when it is convex with three or four corners, else
	//! triangles (ear clipping)
	std::vector<std::vector<QPointF>> solidPieces( QPolygonF poly )
	{
		std::vector<std::vector<QPointF>> out;
		if ( poly.size() > 1 && poly.first() == poly.last() ) poly.removeLast();
		auto cross = []( const QPointF& a, const QPointF& b, const QPointF& c ) { return ( b.x() - a.x() ) * ( c.y() - a.y() ) - ( b.y() - a.y() ) * ( c.x() - a.x() ); };
		std::vector<QPointF> v( poly.begin(), poly.end() );
		// (repeated corners and corners on a straight line dropped)
		for ( bool again = true; again && v.size() > 3; )
		{
			again = false;
			for ( size_t i = 0; i < v.size() && v.size() > 3; ++i )
			{
				const QPointF a = v[( i + v.size() - 1 ) % v.size()], b = v[i], c = v[( i + 1 ) % v.size()];
				const double  ab = QLineF( a, b ).length(), bc = QLineF( b, c ).length();
				if ( ab < 1e-9 || bc < 1e-9 || std::fabs( cross( a, b, c ) ) <= 1e-6 * ab * bc )
				{
					v.erase( v.begin() + static_cast<std::ptrdiff_t>( i ) );
					again = true;
					break;
				}
			}
		}
		if ( v.size() < 3 ) return out;
		double twice = 0.0;
		for ( size_t i = 0; i < v.size(); ++i ) twice += v[i].x() * v[( i + 1 ) % v.size()].y() - v[( i + 1 ) % v.size()].x() * v[i].y();
		if ( twice < 0.0 ) std::reverse( v.begin(), v.end() ); // (anticlockwise)
		auto convexAt = [&]( size_t i ) { return cross( v[( i + v.size() - 1 ) % v.size()], v[i], v[( i + 1 ) % v.size()] ) > 0.0; };
		bool convex = true;
		for ( size_t i = 0; i < v.size() && convex; ++i ) convex = convexAt( i );
		if ( convex && v.size() <= 4 )
		{
			out.push_back( v );
			return out;
		}
		for ( size_t guard = 0; v.size() > 3 && guard < 100000; ++guard )
		{
			bool clipped = false;
			for ( size_t i = 0; i < v.size(); ++i )
			{
				const size_t ia = ( i + v.size() - 1 ) % v.size(), ic = ( i + 1 ) % v.size();
				const QPointF a = v[ia], b = v[i], c = v[ic];
				if ( cross( a, b, c ) <= 0.0 ) continue; // (a corner turned in: no ear)
				bool inside = false;
				for ( size_t j = 0; j < v.size() && !inside; ++j )
				{
					if ( j == ia || j == i || j == ic ) continue;
					const QPointF& q = v[j];
					inside = cross( a, b, q ) >= 0.0 && cross( b, c, q ) >= 0.0 && cross( c, a, q ) >= 0.0;
				}
				if ( inside ) continue;
				out.push_back( { a, b, c } );
				v.erase( v.begin() + static_cast<std::ptrdiff_t>( i ) );
				clipped = true;
				break;
			}
			if ( !clipped ) break; // (a tangle: what is left stays unfilled, its faces are drawn anyway)
		}
		if ( v.size() == 3 && cross( v[0], v[1], v[2] ) > 0.0 ) out.push_back( v );
		return out;
	}

	//! A rectangle along a line (metres, turned), 'half' either side, its ends 'extend' further
	QPolygonF bandMetres( const QPointF& a, const QPointF& b, double half, double extend )
	{
		const QPointF d = b - a;
		const double  len = std::hypot( d.x(), d.y() );
		if ( len < 1e-9 ) return QPolygonF();
		const QPointF u = d / len, n( -u.y(), u.x() );
		const QPointF a2 = a - u * extend, b2 = b + u * extend;
		return QPolygonF( { a2 + n * half, b2 + n * half, b2 - n * half, a2 - n * half } );
	}
}

bool ToCad( const Plan& plan, Cad& cad )
{
	Frame f;
	f.ca   = std::cos( plan.angle );
	f.sa   = std::sin( plan.angle );
	f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
	double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
	if ( !extentOf( plan, f, minX, minY, maxX, maxY ) ) return false;
	const double unit = f.unit;
	// metres turned -> the plan's own coordinates (the inverse of Frame::metres); a direction there is turned by 'turn' degrees
	auto grid = [&]( const QPointF& m ) { return QPointF( ( m.x() * f.ca - m.y() * f.sa ) * unit, ( m.x() * f.sa + m.y() * f.ca ) * unit ); };
	auto gridOf = [&]( const QPolygonF& m )
	{
		std::vector<QPointF> g;
		for ( const QPointF& q : m ) g.push_back( grid( q ) );
		return g;
	};
	const double turn = plan.angle * 180.0 / kPi;
	auto readable = []( double deg )
	{
		while ( deg > 90.0 ) deg -= 180.0;
		while ( deg <= -90.0 ) deg += 180.0;
		return deg;
	};
	double square = turn; // (the building's own axis nearest the drawing's X: the rooms' names run along it)
	while ( square > 45.0 ) square -= 90.0;
	while ( square <= -45.0 ) square += 90.0;
	auto addLine = [&]( const char* layer, std::vector<QPointF> pts, bool closed )
	{
		if ( pts.size() >= 2 ) cad.lines.push_back( { QString::fromLatin1( layer ), std::move( pts ), closed } );
	};
	auto addText = [&]( const char* layer, const QPointF& at, double heightM, double angle, const QString& text )
	{
		cad.texts.push_back( { QString::fromLatin1( layer ), at, heightM * unit, angle, text } );
	};
	auto thickness = [&]( const SurveyTools::PlanLine& line ) { return wallThickness( f, line, minX, minY, maxX, maxY ); };

	// the rooms (metres, turned), for the doors' swing
	std::vector<QPolygonF> roomsM;
	for ( const SurveyTools::PlanRoom& r : plan.rooms )
	{
		QPolygonF m;
		for ( size_t j = 0; j + 1 < r.outline.size(); j += 2 ) m << f.metres( r.outline[j], r.outline[j + 1] );
		roomsM.push_back( m );
	}

	// ---- the walls: their faces, the openings cut out, and filled (each wall's piece, so the fill has no holes) ----
	std::vector<QPolygonF> shapesM; // (the walls and the openings, metres: what the rooms' tapes measure to)
	QPainterPath walls, openings;
	walls.setFillRule( Qt::WindingFill );
	openings.setFillRule( Qt::WindingFill );
	for ( size_t i = 0; i < plan.lines.size(); ++i )
	{
		const SurveyTools::PlanLine& line = plan.lines[i];
		const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
		const double  t = thickness( line );
		if ( line.kind == 0 )
		{
			shapesM.push_back( wallShape( plan, f, i, minX, minY, maxX, maxY ) );
			walls.addPolygon( shapesM.back() );
		}
		else if ( std::hypot( b.x() - a.x(), b.y() - a.y() ) >= 0.2 )
		{
			shapesM.push_back( bandMetres( a, b, t / 2 + 0.02, 0.0 ) );
			openings.addPolygon( shapesM.back() );
		}
	}
	walls    = walls.simplified();
	openings = openings.simplified();
	for ( QPolygonF ring : walls.subtracted( openings ).toSubpathPolygons() )
	{
		if ( ring.size() > 1 && ring.first() == ring.last() ) ring.removeLast();
		if ( ring.size() >= 3 ) addLine( "WALLS", gridOf( ring ), true );
	}
	for ( size_t i = 0; i < plan.lines.size(); ++i )
	{
		if ( plan.lines[i].kind != 0 ) continue;
		QPainterPath one;
		one.addPolygon( wallShape( plan, f, i, minX, minY, maxX, maxY ) );
		for ( const QPolygonF& piece : ( openings.isEmpty() ? one : one.subtracted( openings ) ).toSubpathPolygons() )
			for ( const std::vector<QPointF>& s : solidPieces( piece ) )
			{
				Cad::Solid solid;
				solid.layer = QStringLiteral( "WALLS_FILL" );
				for ( const QPointF& q : s ) solid.pts.push_back( grid( q ) );
				cad.solids.push_back( solid );
			}
	}

	// ---- the doors and windows, as the sheet draws them ----
	for ( const SurveyTools::PlanLine& line : plan.lines )
	{
		if ( line.kind == 0 ) continue;
		const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
		const double  t = thickness( line ), len = std::hypot( b.x() - a.x(), b.y() - a.y() );
		if ( len < 0.2 ) continue;
		const QPointF u = ( b - a ) / len, n( -u.y(), u.x() );
		{
			// its width between its jambs, beside it on the room's side ("D 0.83", "W 1.20")
			const QPointF mid = ( a + b ) / 2;
			auto inRoom = [&]( const QPointF& m ) { for ( const QPolygonF& r : roomsM ) if ( r.size() >= 3 && r.containsPoint( m, Qt::OddEvenFill ) ) return true; return false; };
			const double side = inRoom( mid - n * 0.6 ) && !inRoom( mid + n * 0.6 ) ? -1.0 : 1.0;
			addText( "DOOR_SIZES", grid( mid + n * ( side * ( t / 2 + ( line.kind == 1 ? 0.22 : 0.16 ) ) ) ), 0.11, readable( std::atan2( u.y(), u.x() ) * 180.0 / kPi + turn ),
			         QStringLiteral( "%1 %2" ).arg( line.kind == 1 ? "D" : "W" ).arg( len, 0, 'f', 2 ) );
		}
		if ( line.kind == 2 )
		{
			// a window: the wall's two faces and the glass between them, the jambs across
			for ( double off : { -t / 2, 0.0, t / 2 } ) addLine( "WINDOWS", { grid( a + n * off ), grid( b + n * off ) }, false );
			addLine( "WINDOWS", { grid( a - n * ( t / 2 ) ), grid( a + n * ( t / 2 ) ) }, false );
			addLine( "WINDOWS", { grid( b - n * ( t / 2 ) ), grid( b + n * ( t / 2 ) ) }, false );
			continue;
		}
		// a door: its leaf open square to the wall and its swing to the other jamb, into a room where one side is a room
		int side = 1;
		{
			const QPointF mid = ( a + b ) / 2;
			auto inRoom = [&]( const QPointF& m ) { for ( const QPolygonF& r : roomsM ) if ( r.size() >= 3 && r.containsPoint( m, Qt::OddEvenFill ) ) return true; return false; };
			if ( inRoom( mid - n * 0.6 ) && !inRoom( mid + n * 0.6 ) ) side = -1;
		}
		const QPointF nn = n * static_cast<double>( side );
		auto leaf = [&]( const QPointF& hinge, const QPointF& toward, double w )
		{
			addLine( "DOORS", { grid( hinge ), grid( hinge + nn * w ) }, false );
			double from = std::atan2( nn.y(), nn.x() ) * 180.0 / kPi + turn, to = std::atan2( toward.y(), toward.x() ) * 180.0 / kPi + turn;
			if ( nn.x() * toward.y() - nn.y() * toward.x() < 0.0 ) std::swap( from, to ); // (anticlockwise from the start to the end)
			cad.arcs.push_back( { QStringLiteral( "DOORS" ), grid( hinge ), w * unit, std::fmod( from + 720.0, 360.0 ), std::fmod( to + 720.0, 360.0 ) } );
		};
		if ( len > 1.4 && len <= 2.6 ) // (a double door)
		{
			leaf( a, u, len / 2 );
			leaf( b, -u, len / 2 );
		}
		else if ( len <= 1.4 )
			leaf( a, u, len );
		else // (a wide opening - a shop front, a garage: its jambs and a line across)
		{
			addLine( "DOORS", { grid( a - n * ( t / 2 ) ), grid( a + n * ( t / 2 ) ) }, false );
			addLine( "DOORS", { grid( b - n * ( t / 2 ) ), grid( b + n * ( t / 2 ) ) }, false );
			addLine( "DOORS", { grid( a ), grid( b ) }, false );
		}
	}

	// ---- the furniture, its signs as on the sheet (in the plan's own coordinates already) ----
	for ( const SurveyTools::PlanObject& o : plan.objects )
	{
		if ( !plan.furniture ) break;
		std::vector<QPointF> s;
		for ( size_t j = 0; j + 1 < o.outline.size(); j += 2 ) s.emplace_back( o.outline[j], o.outline[j + 1] );
		if ( s.size() < 4 ) continue;
		const QPointF e0 = s[1] - s[0], e1 = s[2] - s[1];
		const bool    firstLong = std::hypot( e0.x(), e0.y() ) >= std::hypot( e1.x(), e1.y() );
		const QPointF c = ( s[0] + s[1] + s[2] + s[3] ) / 4;
		const QPointF U = firstLong ? e0 : e1, V = firstLong ? e1 : e0;
		auto pt = [&]( double x, double y ) { return c + U * x + V * y; };
		if ( o.kind == 5 ) // a stool
		{
			cad.arcs.push_back( { QStringLiteral( "FURNITURE" ), c, std::min( std::hypot( U.x(), U.y() ), std::hypot( V.x(), V.y() ) ) / 2, 0.0, 360.0 } );
			continue;
		}
		addLine( "FURNITURE", s, true );
		switch ( o.kind )
		{
			case 1: addLine( "FURNITURE", { pt( -0.5, 0.3 ), pt( 0.5, 0.3 ) }, false ); break; // a chair's back
			case 2: addLine( "FURNITURE", { pt( -0.42, -0.38 ), pt( 0.42, -0.38 ), pt( 0.42, 0.38 ), pt( -0.42, 0.38 ) }, true ); break; // a table's rim
			case 3: addLine( "FURNITURE", { s[0], s[2] }, false ); addLine( "FURNITURE", { s[1], s[3] }, false ); break; // a cabinet, crossed
			case 4: // a sofa's back and arms
				addLine( "FURNITURE", { pt( -0.5, 0.25 ), pt( 0.5, 0.25 ) }, false );
				addLine( "FURNITURE", { pt( -0.38, 0.25 ), pt( -0.38, -0.5 ) }, false );
				addLine( "FURNITURE", { pt( 0.38, 0.25 ), pt( 0.38, -0.5 ) }, false );
				break;
			default: break;
		}
	}

	// ---- the rooms' names and areas, on the floor in the middle of each, and the room's size beside them, wall face to wall
	// face as a tape measures it (layer ROOM_SIZES) ----
	const std::vector<QString> names = RoomNames( plan );
	auto reachM = [&]( const QPointF& from, const QPointF& d )
	{
		double best = 30.0;
		for ( const QPolygonF& sh : shapesM )
		{
			if ( sh.containsPoint( from, Qt::OddEvenFill ) ) return 0.0;
			for ( int k = 0; k < sh.size(); ++k )
			{
				const QPointF e = sh[( k + 1 ) % sh.size()] - sh[k], w = sh[k] - from;
				const double  den = d.x() * e.y() - d.y() * e.x();
				if ( std::fabs( den ) < 1e-12 ) continue;
				const double t = ( w.x() * e.y() - w.y() * e.x() ) / den, s = ( w.x() * d.y() - w.y() * d.x() ) / den;
				if ( t > 0.0 && s >= 0.0 && s <= 1.0 && t < best ) best = t;
			}
		}
		return best;
	};
	// (the label at 'c' (metres) 'h' high and 'halfW' half as wide: a tape across under it, one up beside it)
	auto roomTapes = [&]( const QPointF& c, double h, double halfW, const QPolygonF& room )
	{
		for ( int across = 0; across < 2; ++across )
		{
			const QPointF dir = across == 0 ? QPointF( 1, 0 ) : QPointF( 0, 1 );
			for ( double side : { -1.0, 1.0 } )
			{
				const QPointF from = across == 0 ? c + QPointF( 0, side * ( 1.4 * h + 0.18 ) ) : c + QPointF( side * ( halfW + 0.18 ), 0 );
				if ( room.size() >= 3 && !room.containsPoint( from, Qt::OddEvenFill ) ) continue;
				const double ta = reachM( from, -dir ), tb = reachM( from, dir );
				if ( ta <= 0.0 || tb <= 0.0 || ta >= 30.0 || tb >= 30.0 || ta + tb < 0.4 ) continue;
				const QPointF a = from - dir * ta, b = from + dir * tb, n( -dir.y(), dir.x() );
				addLine( "ROOM_SIZES", { grid( a ), grid( b ) }, false );
				for ( const QPointF& e : { a, b } ) addLine( "ROOM_SIZES", { grid( e - ( dir + n ) * 0.06 ), grid( e + ( dir + n ) * 0.06 ) }, false );
				const double th = std::max( 0.1, 0.7 * h );
				addText( "ROOM_SIZES", grid( ( a + b ) / 2 + n * ( side * ( across == 0 ? 1.0 : -1.0 ) * 0.7 * th ) ), th,
				         readable( ( across == 0 ? 0.0 : 90.0 ) + turn ), metresText( ta + tb ) );
				break;
			}
		}
	};
	const double sq = square * kPi / 180.0;
	const QPointF up( -std::sin( sq ), std::cos( sq ) ); // (across the text, in the plan)
	// (a text's height: to the room's size, and its name no wider than the room - about 0.6 of its height a letter)
	auto fitted = [&]( double shortSide, double width, const QString& name )
	{
		const double h = std::max( 0.18, std::min( 0.4, shortSide / 8.0 ) );
		const double wide = 0.6 * h * std::max( 1, static_cast<int>( name.size() ) );
		return wide > 0.9 * width ? std::max( 0.1, h * 0.9 * width / wide ) : h;
	};
	for ( size_t i = 0; i < plan.rooms.size(); ++i )
	{
		if ( roomsM[i].size() < 3 ) continue;
		const QRectF bb = roomsM[i].boundingRect();
		const double h = fitted( std::min( bb.width(), bb.height() ), bb.width(), names[i] );
		const QPointF c( plan.rooms[i].cx, plan.rooms[i].cy );
		const double area = plan.rooms[i].area / ( unit * unit );
		addText( "ROOM_NAMES", c + up * ( 0.6 * h * unit ), h, square, names[i] );
		addText( "ROOM_NAMES", c - up * ( 0.6 * h * unit ), 0.8 * h, square, QStringLiteral( "%1 m%2" ).arg( area, 0, 'f', 1 ).arg( QChar( 0x00B2 ) ) );
		roomTapes( f.metres( c.x(), c.y() ), h, 0.3 * h * std::max( 4, static_cast<int>( names[i].size() ) ), roomsM[i] );
	}
	// the spaces the rooms leave out (an open hall), named too
	for ( const Space& s : OpenSpaces( plan ) )
	{
		const double h = fitted( std::min( s.width, s.depth ), s.width, s.name );
		addText( "ROOM_NAMES", s.at + up * ( 0.6 * h * unit ), h, square, s.name );
		addText( "ROOM_NAMES", s.at - up * ( 0.6 * h * unit ), 0.8 * h, square, QStringLiteral( "about %1 m%2" ).arg( s.area, 0, 'f', 0 ).arg( QChar( 0x00B2 ) ) );
		roomTapes( f.metres( s.at.x(), s.at.y() ), h, 0.3 * h * std::max( 4, static_cast<int>( s.name.size() ) ), QPolygonF() );
	}

	// ---- the dimensions: a chain along each side, each piece between two walls that meet it ----
	const double bx0 = minX + 0.3, by0 = minY + 0.3, bx1 = maxX - 0.3, by1 = maxY - 0.3;
	const double textH = std::max( 0.12, std::min( 0.35, std::max( bx1 - bx0, by1 - by0 ) / 80.0 ) );
	const double off1 = std::max( 0.6, 4.0 * textH );
	auto dimension = [&]( const QPointF& a, const QPointF& b, const QPointF& n, double off, double height, int row = 0, const QString& label = QString() )
	{
		const double len = std::hypot( b.x() - a.x(), b.y() - a.y() );
		if ( len < 0.05 ) return;
		const QPointF u = ( b - a ) / len, a2 = a + n * off, b2 = b + n * off, tick = ( u + n ) * ( 0.6 * height );
		addLine( "DIMENSIONS", { grid( a + n * 0.1 ), grid( a2 + n * 0.15 ) }, false );
		addLine( "DIMENSIONS", { grid( b + n * 0.1 ), grid( b2 + n * 0.15 ) }, false );
		addLine( "DIMENSIONS", { grid( a2 ), grid( b2 ) }, false );
		addLine( "DIMENSIONS", { grid( a2 - tick ), grid( a2 + tick ) }, false );
		addLine( "DIMENSIONS", { grid( b2 - tick ), grid( b2 + tick ) }, false );
		addText( "DIMENSIONS", grid( ( a2 + b2 ) / 2 + n * ( 0.8 * height + row * 1.5 * height ) ), height, readable( std::atan2( u.y(), u.x() ) * 180.0 / kPi + turn ),
		         label.isEmpty() ? metresText( len ) : label );
	};
	const double off2 = off1 + 6.0 * textH; // (the whole side's, further out)
	for ( Side side : { Top, Bottom, Left, Right } )
	{
		const std::vector<double> stops = chainStops( plan, f, side, bx0, by0, bx1, by1 );
		const bool    alongX = side == Top || side == Bottom;
		const double  at     = side == Top ? by1 : side == Bottom ? by0 : side == Left ? bx0 : bx1;
		const QPointF out    = side == Top ? QPointF( 0, 1 ) : side == Bottom ? QPointF( 0, -1 ) : side == Left ? QPointF( -1, 0 ) : QPointF( 1, 0 );
		const double height = stops.size() > 2 ? 0.85 * textH : textH;
		int lastRow = 0;
		for ( size_t i = 0; i + 1 < stops.size(); ++i )
		{
			// (a piece too short for its text - about 0.6 of its height a letter - has it a row out, the next short one two)
			const double len = stops[i + 1] - stops[i];
			int row = 0;
			if ( 0.6 * height * metresText( len ).size() + 0.3 * height > len ) row = lastRow == 1 ? 2 : 1;
			lastRow = row;
			dimension( alongX ? QPointF( stops[i], at ) : QPointF( at, stops[i] ), alongX ? QPointF( stops[i + 1], at ) : QPointF( at, stops[i + 1] ), out, off1, height, row );
		}
		if ( stops.size() > 2 )
			dimension( alongX ? QPointF( stops.front(), at ) : QPointF( at, stops.front() ), alongX ? QPointF( stops.back(), at ) : QPointF( at, stops.back() ), out, off2, textH, 0,
			           QStringLiteral( "%1 total %2" ).arg( metresText( stops.back() - stops.front() ), alongX ? "width" : "length" ) );
	}

	// ---- the title, under the plan (along its bottom, as the dimension there) ----
	const QPointF below( ( bx0 + bx1 ) / 2, by0 - off2 - 4.0 * textH );
	addText( "TITLE", grid( below ), 2.0 * textH, readable( turn ), QStringLiteral( "FLOOR PLAN - %1" ).arg( plan.level ) );
	if ( !plan.title.isEmpty() ) addText( "TITLE", grid( below - QPointF( 0, 3.0 * textH ) ), 1.2 * textH, readable( turn ), plan.title );
	return true;
}

std::vector<std::vector<QPointF>> WallOutlines( const Plan& plan )
{
	std::vector<std::vector<QPointF>> rings;
	Frame f;
	f.ca   = std::cos( plan.angle );
	f.sa   = std::sin( plan.angle );
	f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
	double minX = 0.0, minY = 0.0, maxX = 0.0, maxY = 0.0;
	if ( !extentOf( plan, f, minX, minY, maxX, maxY ) ) return rings;
	QPainterPath walls, openings;
	walls.setFillRule( Qt::WindingFill );
	openings.setFillRule( Qt::WindingFill );
	for ( size_t i = 0; i < plan.lines.size(); ++i )
	{
		const SurveyTools::PlanLine& line = plan.lines[i];
		const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 );
		if ( line.kind == 0 ) walls.addPolygon( wallShape( plan, f, i, minX, minY, maxX, maxY ) );
		else if ( std::hypot( b.x() - a.x(), b.y() - a.y() ) >= 0.2 )
			openings.addPolygon( bandMetres( a, b, wallThickness( f, line, minX, minY, maxX, maxY ) / 2 + 0.02, 0.0 ) );
	}
	walls = walls.simplified();
	if ( !openings.isEmpty() ) walls = walls.subtracted( openings.simplified() );
	for ( QPolygonF ring : walls.toSubpathPolygons() )
	{
		if ( ring.size() > 1 && ring.first() == ring.last() ) ring.removeLast();
		if ( ring.size() < 3 ) continue;
		std::vector<QPointF> g;
		for ( const QPointF& m : ring ) g.emplace_back( ( m.x() * f.ca - m.y() * f.sa ) * f.unit, ( m.x() * f.sa + m.y() * f.ca ) * f.unit );
		rings.push_back( std::move( g ) );
	}
	return rings;
}
}
