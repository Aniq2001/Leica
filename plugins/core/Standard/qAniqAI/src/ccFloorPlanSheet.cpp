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

	//! a dimension line from a to b (sheet), its text 'label', the line 'off' away on the side of 'n' (unit, sheet)
	void dimension( QPainter& p, const Look& l, QPointF a, QPointF b, const QPointF& n, double off, const QString& label, double textSize )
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
		const double side = ( n.x() * -u.y() + n.y() * u.x() ) >= 0 ? 1.0 : -1.0; // (the text on the line's outer side)
		(void)side;
		p.drawText( QRectF( -fm.horizontalAdvance( label ) / 2 - 10, -fm.height() - 8, fm.horizontalAdvance( label ) + 20, fm.height() ), Qt::AlignCenter, label );
		p.restore();
	}

	QString metresText( double m ) { return QStringLiteral( "%1 m" ).arg( m, 0, 'f', m < 10.0 ? 2 : 1 ); }

	//! the sheet itself, on a painter whose window is the A3 sheet in tenths of a millimetre
	bool paint( QPainter& p, const Plan& plan, int style, QString& scaleNote )
	{
		const Look l = lookOf( style );
		Frame f;
		f.ca = std::cos( plan.angle );
		f.sa = std::sin( plan.angle );
		f.unit = plan.unit > 0.0 ? plan.unit : 1.0;
		// the extent: the walls, doors and windows
		bool any = false;
		double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
		for ( const SurveyTools::PlanLine& line : plan.lines )
			for ( const QPointF& m : { f.metres( line.x0, line.y0 ), f.metres( line.x1, line.y1 ) } )
			{
				minX = std::min( minX, m.x() ); maxX = std::max( maxX, m.x() );
				minY = std::min( minY, m.y() ); maxY = std::max( maxY, m.y() );
				any  = true;
			}
		if ( !any ) return false;
		minX -= 0.3; minY -= 0.3; maxX += 0.3; maxY += 0.3;
		f.minX = minX; f.minY = minY; f.maxX = maxX; f.maxY = maxY;
		const double W = maxX - minX, D = maxY - minY;

		// the plan's room on the sheet (the title block under it, the dimensions round it) and its scale: the largest of the
		// usual scales it fits at
		const double margin = 100.0, titleH = 250.0, dimRoom = l.dims ? 170.0 : 40.0;
		const QRectF area( margin + dimRoom, margin + 60.0, kSheetW - 2 * margin - dimRoom - 60.0, kSheetH - 2 * margin - titleH - dimRoom - 80.0 );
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

		// the walls' thickness: 25 cm along the outside (within a metre of the plan's edge), 15 cm inside
		auto thickness = [&]( const SurveyTools::PlanLine& line )
		{
			const QPointF a = f.metres( line.x0, line.y0 ), b = f.metres( line.x1, line.y1 ), m = ( a + b ) / 2;
			const double edge = std::min( { m.x() - minX, maxX - m.x(), m.y() - minY, maxY - m.y() } );
			return edge < 1.3 ? 0.25 : 0.15;
		};

		// the rooms (metres, turned), the largest first
		struct Room { QPolygonF m, s; double area; QPointF label; };
		std::vector<Room> rooms;
		for ( const SurveyTools::PlanRoom& r : plan.rooms )
		{
			Room room;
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
		for ( const SurveyTools::PlanLine& line : plan.lines )
			if ( line.kind == 0 ) walls.addPolygon( band( f, f.metres( line.x0, line.y0 ), f.metres( line.x1, line.y1 ), thickness( line ) / 2, thickness( line ) / 2 ) );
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
				p.drawPolygon( band( f, a, b, t / 2 + 0.02, 0.0 ) );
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
					p.setPen( QPen( l.opening, 1.8, Qt::DashLine ) );
					p.drawPolyline( arc );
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
			if ( l.furnitureOn )
			{
				for ( const SurveyTools::PlanObject& o : plan.objects )
				{
					QPolygonF s;
					for ( size_t j = 0; j + 1 < o.outline.size(); j += 2 ) s << f.at( o.outline[j], o.outline[j + 1] );
					if ( s.size() < 4 ) continue;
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
						default:
							p.setPen( QPen( l.furniture, 2.0, Qt::DashLine ) );
							p.drawPolygon( s );
							break;
					}
				}
			}

			// ---- the rooms' names and areas ----
			if ( l.labels )
			{
				int numbered = 0;
				for ( const Room& r : rooms )
				{
					const QRectF bb = r.m.boundingRect();
					const double longSide = std::max( bb.width(), bb.height() ), shortSide = std::min( bb.width(), bb.height() );
					QString name = r.area < 3.0 ? QStringLiteral( "Store" )
					             : ( longSide / std::max( 0.1, shortSide ) > 3.0 && shortSide < 2.6 ) ? QStringLiteral( "Corridor" )
					             : r.area > 100.0 ? QStringLiteral( "Hall" )
					                              : QStringLiteral( "Room %1" ).arg( ++numbered );
					QStringList text{ name, QStringLiteral( "%1 m%2" ).arg( r.area, 0, 'f', 1 ).arg( QChar( 0x00B2 ) ) };
					if ( l.allDims ) text << QStringLiteral( "%1 x %2 m" ).arg( bb.width(), 0, 'f', 2 ).arg( bb.height(), 0, 'f', 2 );
					// (sized to the room: smaller in a small one)
					const double roomW = std::min( bb.width(), bb.height() ) * f.k;
					const double size  = std::max( 16.0, std::min( 34.0, roomW / 5.0 ) );
					p.setPen( l.text );
					const QFontMetricsF fm( fontOf( size, true ) );
					double y = r.label.y() - text.size() * fm.height() / 2;
					for ( int i = 0; i < text.size(); ++i )
					{
						p.setFont( fontOf( i == 0 ? size : size * 0.8, i == 0 ) );
						const QFontMetricsF m( p.font() );
						p.drawText( QRectF( r.label.x() - 600, y, 1200, m.height() ), Qt::AlignCenter, text[i] );
						y += m.height();
					}
				}
			}
		}

		// ---- the dimensions: the whole building along the bottom and the left, each wall too for a survey ----
		if ( l.dims )
		{
			// (the building's own extent, without the margin)
			const QPointF bl = f.sheet( QPointF( minX + 0.3, minY + 0.3 ) ), br = f.sheet( QPointF( maxX - 0.3, minY + 0.3 ) ),
			              tl = f.sheet( QPointF( minX + 0.3, maxY - 0.3 ) );
			dimension( p, l, bl, br, QPointF( 0, 1 ), 110.0, metresText( W - 0.6 ), 30.0 );
			dimension( p, l, bl, tl, QPointF( -1, 0 ), 110.0, metresText( D - 0.6 ), 30.0 );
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

QString StyleName( int style )
{
	static const char* names[] = { "Architect", "Blueprint", "Coloured rooms", "Leica dark", "Presentation",
	                               "CAD lines", "Hand sketch", "Measured survey", "Minimal", "Outline only" };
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
		"black walls, door swings, windows, rooms named with their area, furniture, dimensions - on white",
		"white lines on blue paper",
		"each room a soft colour, its name and area",
		"Leica red walls on black",
		"wood floors, grey walls with a shadow, furniture",
		"thin lines only, like the DXF for AutoCAD",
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
		"\\b(cad|autocad|line drawing|lines only|thin lines)\\b",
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
}
