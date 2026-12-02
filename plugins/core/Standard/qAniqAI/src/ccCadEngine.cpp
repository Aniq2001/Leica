#include "ccCadEngine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Cad
{
	namespace
	{
		const double kEps = 1e-9;

		double dist2d( const P3& a, const P3& b ) { return std::hypot( a.x - b.x, a.y - b.y ); }

		// the segments of an entity as index pairs (the closing one too when closed)
		size_t segmentCount( const Entity& e )
		{
			if ( e.pts.size() < 2 ) return 0;
			return e.closed && e.pts.size() > 2 ? e.pts.size() : e.pts.size() - 1;
		}
		void segmentEnds( const Entity& e, size_t s, P3& a, P3& b )
		{
			a = e.pts[s];
			b = e.pts[( s + 1 ) % e.pts.size()];
		}

		// the nearest segment of the entity to p: its index, the nearest point on it and how far along (0-1)
		bool nearestSegment( const Entity& e, const P3& p, size_t& index, P3& q, double& t )
		{
			double best = std::numeric_limits<double>::max();
			for ( size_t s = 0; s < segmentCount( e ); ++s )
			{
				P3 a, b;
				segmentEnds( e, s, a, b );
				double along = 0.0;
				const P3 c = closestOnSegment( a, b, p, &along );
				const double d = dist2d( c, p );
				if ( d < best ) { best = d; index = s; q = c; t = along; }
			}
			return best < std::numeric_limits<double>::max();
		}

		void dedupe( std::vector<P3>& pts )
		{
			std::vector<P3> out;
			for ( const P3& p : pts )
				if ( out.empty() || dist2d( out.back(), p ) > kEps ) out.push_back( p );
			pts = std::move( out );
		}

		// an entity's corners changed: the marks of which pieces the scan shows no longer fit
		void geometryChanged( Entity& e ) { e.seen.clear(); }
	}

	P3 closestOnSegment( const P3& a, const P3& b, const P3& p, double* along )
	{
		const double dx = b.x - a.x, dy = b.y - a.y, l2 = dx * dx + dy * dy;
		double t = l2 < kEps ? 0.0 : ( ( p.x - a.x ) * dx + ( p.y - a.y ) * dy ) / l2;
		t = std::max( 0.0, std::min( 1.0, t ) );
		if ( along ) *along = t;
		return P3( a.x + dx * t, a.y + dy * t, a.z + ( b.z - a.z ) * t );
	}

	bool intersectLines( const P3& a, const P3& b, const P3& c, const P3& d, P3& out, double* ta, double* tb )
	{
		const double rx = b.x - a.x, ry = b.y - a.y, sx = d.x - c.x, sy = d.y - c.y;
		const double den = rx * sy - ry * sx;
		if ( std::fabs( den ) < 1e-12 ) return false;
		const double qx = c.x - a.x, qy = c.y - a.y;
		const double t = ( qx * sy - qy * sx ) / den, u = ( qx * ry - qy * rx ) / den;
		out = P3( a.x + rx * t, a.y + ry * t, a.z + ( b.z - a.z ) * t );
		if ( ta ) *ta = t;
		if ( tb ) *tb = u;
		return true;
	}

	double planLength( const std::vector<P3>& pts, bool closed )
	{
		double l = 0.0;
		for ( size_t i = 0; i + 1 < pts.size(); ++i ) l += dist2d( pts[i], pts[i + 1] );
		if ( closed && pts.size() > 2 ) l += dist2d( pts.back(), pts.front() );
		return l;
	}

	P3 orthoPoint( const P3& from, const P3& cursor )
	{
		const double dx = cursor.x - from.x, dy = cursor.y - from.y;
		return std::fabs( dx ) >= std::fabs( dy ) ? P3( cursor.x, from.y, cursor.z ) : P3( from.x, cursor.y, cursor.z );
	}

	P3 parallelPoint( const P3& from, const P3& cursor, const P3& dir )
	{
		const double l = std::hypot( dir.x, dir.y );
		if ( l < kEps ) return cursor;
		const double ux = dir.x / l, uy = dir.y / l, t = ( cursor.x - from.x ) * ux + ( cursor.y - from.y ) * uy;
		return P3( from.x + ux * t, from.y + uy * t, cursor.z );
	}

	// ---------------------------------------------------------------------------------------------------------------------
	// the drawing
	// ---------------------------------------------------------------------------------------------------------------------
	const Entity* Drawing::find( unsigned id ) const
	{
		for ( const Entity& e : m_entities )
			if ( e.id == id ) return &e;
		return nullptr;
	}

	Entity* Drawing::findMutable( unsigned id )
	{
		for ( Entity& e : m_entities )
			if ( e.id == id ) return &e;
		return nullptr;
	}

	unsigned Drawing::load( Entity e )
	{
		e.id = m_next++;
		m_entities.push_back( std::move( e ) );
		return m_entities.back().id;
	}

	void Drawing::apply( std::vector<Entity>& all, const Transaction& t, bool forward )
	{
		std::vector<const Change*> inserts;
		for ( const Change& c : t )
		{
			const std::optional<Entity>& state = forward ? c.after : c.before;
			auto it = std::find_if( all.begin(), all.end(), [&]( const Entity& e ) { return e.id == c.id; } );
			if ( state )
			{
				if ( it != all.end() ) *it = *state;
				else inserts.push_back( &c );
			}
			else if ( it != all.end() )
				all.erase( it );
		}
		// (entities coming back go to the place they stood, lowest place first)
		std::sort( inserts.begin(), inserts.end(), []( const Change* a, const Change* b ) { return a->pos < b->pos; } );
		for ( const Change* c : inserts )
		{
			const Entity& e = *( forward ? c->after : c->before );
			all.insert( all.begin() + static_cast<long>( std::min( c->pos, all.size() ) ), e );
		}
	}

	bool Drawing::commit( Transaction t )
	{
		if ( t.empty() ) return false;
		apply( m_entities, t, true );
		m_undo.push_back( std::move( t ) );
		m_redo.clear();
		return true;
	}

	bool Drawing::undo()
	{
		if ( m_undo.empty() ) return false;
		apply( m_entities, m_undo.back(), false );
		m_redo.push_back( std::move( m_undo.back() ) );
		m_undo.pop_back();
		return true;
	}

	bool Drawing::redo()
	{
		if ( m_redo.empty() ) return false;
		apply( m_entities, m_redo.back(), true );
		m_undo.push_back( std::move( m_redo.back() ) );
		m_redo.pop_back();
		return true;
	}

	namespace
	{
		size_t positionOf( const std::vector<Entity>& all, unsigned id )
		{
			for ( size_t i = 0; i < all.size(); ++i )
				if ( all[i].id == id ) return i;
			return all.size();
		}
	}

	unsigned Drawing::add( const QString& layer, int group, std::vector<P3> pts, bool closed )
	{
		dedupe( pts );
		if ( pts.size() < 2 ) return 0;
		Entity e;
		e.id       = m_next++;
		e.layer    = layer;
		e.group    = group;
		e.pts      = std::move( pts );
		e.closed   = closed && e.pts.size() > 2;
		e.userMade = true;
		Change c;
		c.id    = e.id;
		c.pos   = m_entities.size();
		c.after = e;
		const unsigned id = e.id;
		commit( { c } );
		return id;
	}

	bool Drawing::erase( const std::vector<unsigned>& ids )
	{
		Transaction t;
		for ( unsigned id : ids )
			if ( const Entity* e = find( id ) )
			{
				Change c;
				c.id     = id;
				c.pos    = positionOf( m_entities, id );
				c.before = *e;
				t.push_back( std::move( c ) );
			}
		return commit( std::move( t ) );
	}

	namespace
	{
		template <typename F> bool editEntities( Drawing& d, const std::vector<Entity>& all, const std::vector<unsigned>& ids, F&& f, Transaction& t )
		{
			for ( unsigned id : ids )
			{
				auto it = std::find_if( all.begin(), all.end(), [&]( const Entity& e ) { return e.id == id; } );
				if ( it == all.end() ) continue;
				Entity after = *it;
				if ( !f( after ) ) continue;
				Change c;
				c.id     = id;
				c.pos    = static_cast<size_t>( it - all.begin() );
				c.before = *it;
				c.after  = std::move( after );
				t.push_back( std::move( c ) );
			}
			return !t.empty();
		}
	}

	bool Drawing::move( const std::vector<unsigned>& ids, const P3& delta )
	{
		Transaction t;
		editEntities( *this, m_entities, ids, [&]( Entity& e ) { for ( P3& p : e.pts ) p += delta; geometryChanged( e ); return true; }, t );
		return commit( std::move( t ) );
	}

	bool Drawing::rotate( const std::vector<unsigned>& ids, const P3& centre, double radians )
	{
		const double c = std::cos( radians ), s = std::sin( radians );
		Transaction t;
		editEntities( *this, m_entities, ids, [&]( Entity& e )
		{
			for ( P3& p : e.pts )
			{
				const double x = p.x - centre.x, y = p.y - centre.y;
				p.x = centre.x + x * c - y * s;
				p.y = centre.y + x * s + y * c;
			}
			geometryChanged( e );
			return true;
		}, t );
		return commit( std::move( t ) );
	}

	bool Drawing::moveVertex( unsigned id, size_t index, const P3& to )
	{
		Transaction t;
		editEntities( *this, m_entities, { id }, [&]( Entity& e )
		{
			if ( index >= e.pts.size() || ( e.pts[index] - to ).norm() < kEps ) return false;
			e.pts[index] = to;
			geometryChanged( e );
			return true;
		}, t );
		return commit( std::move( t ) );
	}

	bool Drawing::insertVertex( unsigned id, const P3& at )
	{
		Transaction t;
		editEntities( *this, m_entities, { id }, [&]( Entity& e )
		{
			size_t s = 0;
			P3     q;
			double along = 0.0;
			if ( !nearestSegment( e, at, s, q, along ) ) return false;
			P3 a, b;
			segmentEnds( e, s, a, b );
			if ( dist2d( q, a ) < kEps || dist2d( q, b ) < kEps ) return false; // (already a corner)
			e.pts.insert( e.pts.begin() + static_cast<long>( s + 1 ), q );
			geometryChanged( e );
			return true;
		}, t );
		return commit( std::move( t ) );
	}

	bool Drawing::deleteVertex( unsigned id, size_t index )
	{
		Transaction t;
		editEntities( *this, m_entities, { id }, [&]( Entity& e )
		{
			if ( index >= e.pts.size() || e.pts.size() <= ( e.closed ? 3u : 2u ) ) return false;
			e.pts.erase( e.pts.begin() + static_cast<long>( index ) );
			geometryChanged( e );
			return true;
		}, t );
		return commit( std::move( t ) );
	}

	unsigned Drawing::split( unsigned id, const P3& at )
	{
		const Entity* e = find( id );
		if ( !e || e->closed ) return 0;
		size_t s = 0;
		P3     q;
		double along = 0.0;
		if ( !nearestSegment( *e, at, s, q, along ) ) return 0;
		Entity first = *e, second = *e;
		first.pts.assign( e->pts.begin(), e->pts.begin() + static_cast<long>( s + 1 ) );
		first.pts.push_back( q );
		second.pts.assign( 1, q );
		second.pts.insert( second.pts.end(), e->pts.begin() + static_cast<long>( s + 1 ), e->pts.end() );
		dedupe( first.pts );
		dedupe( second.pts );
		if ( first.pts.size() < 2 || second.pts.size() < 2 ) return 0; // (at an end: nothing to split)
		geometryChanged( first );
		geometryChanged( second );
		second.id = m_next++;
		Transaction t;
		Change c1;
		c1.id = id; c1.pos = positionOf( m_entities, id ); c1.before = *e; c1.after = first;
		Change c2;
		c2.id = second.id; c2.pos = c1.pos + 1; c2.after = second;
		t.push_back( c1 );
		t.push_back( c2 );
		commit( std::move( t ) );
		return second.id;
	}

	bool Drawing::join( unsigned a, unsigned b, double tol )
	{
		const Entity* ea = find( a );
		const Entity* eb = find( b );
		if ( !ea || !eb || a == b || ea->closed || eb->closed ) return false;
		double best = std::numeric_limits<double>::max();
		bool   flipA = false, flipB = false;
		for ( int i = 0; i < 4; ++i )
		{
			const P3& pa = ( i & 1 ) ? ea->pts.front() : ea->pts.back();  // (the end of A that is joined)
			const P3& pb = ( i & 2 ) ? eb->pts.back() : eb->pts.front();  // (the end of B that is joined)
			const double d = dist2d( pa, pb );
			if ( d < best ) { best = d; flipA = ( i & 1 ) != 0; flipB = ( i & 2 ) != 0; }
		}
		if ( best > tol ) return false;
		Entity joined = *ea;
		std::vector<P3> pa = ea->pts, pb = eb->pts;
		if ( flipA ) std::reverse( pa.begin(), pa.end() );
		if ( flipB ) std::reverse( pb.begin(), pb.end() );
		joined.pts = pa;
		joined.pts.insert( joined.pts.end(), pb.begin(), pb.end() );
		dedupe( joined.pts );
		joined.review = ea->review || eb->review;
		geometryChanged( joined );
		Transaction t;
		Change c1;
		c1.id = a; c1.pos = positionOf( m_entities, a ); c1.before = *ea; c1.after = joined;
		Change c2;
		c2.id = b; c2.pos = positionOf( m_entities, b ); c2.before = *eb;
		t.push_back( c1 );
		t.push_back( c2 );
		return commit( std::move( t ) );
	}

	unsigned Drawing::offset( unsigned id, double distance )
	{
		const Entity* e = find( id );
		if ( !e || e->pts.size() < 2 || std::fabs( distance ) < kEps ) return 0;
		const size_t n = e->pts.size();
		const bool   closed = e->closed && n > 2;
		// the left normal of each segment
		std::vector<P3> normal;
		for ( size_t s = 0; s < segmentCount( *e ); ++s )
		{
			P3 a, b;
			segmentEnds( *e, s, a, b );
			const double l = dist2d( a, b );
			normal.push_back( l < kEps ? P3( 0, 0, 0 ) : P3( -( b.y - a.y ) / l, ( b.x - a.x ) / l, 0 ) );
		}
		std::vector<P3> out( n );
		for ( size_t i = 0; i < n; ++i )
		{
			const bool hasPrev = closed || i > 0, hasNext = closed || i + 1 < n;
			const size_t sp = closed ? ( i + n - 1 ) % n : ( i > 0 ? i - 1 : 0 ), sn = closed ? i : ( i + 1 < n ? i : n - 2 );
			const P3 &np = normal[sp], &nn = normal[sn];
			P3 p = e->pts[i];
			if ( hasPrev && hasNext )
			{
				// (the corner of the two parallels: where the offset segments cross; a straight run: just beside)
				P3 a1 = e->pts[closed ? ( i + n - 1 ) % n : i - 1] + np * distance, b1 = e->pts[i] + np * distance;
				P3 a2 = e->pts[i] + nn * distance, b2 = e->pts[( i + 1 ) % n] + nn * distance;
				P3 x;
				if ( intersectLines( a1, b1, a2, b2, x ) && dist2d( x, p ) <= 4.0 * std::fabs( distance ) ) { x.z = p.z; out[i] = x; continue; }
				out[i] = p + ( np + nn ) * ( 0.5 * distance );
				out[i].z = p.z;
				continue;
			}
			out[i] = p + ( hasNext ? nn : np ) * distance;
			out[i].z = p.z;
		}
		Entity copy = *e;
		copy.id       = m_next++;
		copy.pts      = out;
		copy.userMade = true;
		copy.review   = false;
		geometryChanged( copy );
		Change c;
		c.id    = copy.id;
		c.pos   = m_entities.size();
		c.after = copy;
		commit( { c } );
		return copy.id;
	}

	bool Drawing::trimExtend( unsigned id, int end, unsigned boundary )
	{
		const Entity* e = find( id );
		const Entity* bd = find( boundary );
		if ( !e || !bd || id == boundary || e->pts.size() < 2 || e->closed ) return false;
		const size_t endIndex = end == 0 ? 0 : e->pts.size() - 1, nextIndex = end == 0 ? 1 : e->pts.size() - 2;
		const P3 &pe = e->pts[endIndex], &pn = e->pts[nextIndex];
		// the end segment run on both ways, crossing each segment of the boundary: the crossing nearest the end
		double best = std::numeric_limits<double>::max();
		P3     hit;
		for ( size_t s = 0; s < segmentCount( *bd ); ++s )
		{
			P3 c, d, x;
			segmentEnds( *bd, s, c, d );
			double ta = 0.0, tb = 0.0;
			if ( !intersectLines( pn, pe, c, d, x, &ta, &tb ) || tb < -1e-9 || tb > 1.0 + 1e-9 ) continue;
			const double dd = dist2d( x, pe );
			if ( dd < best ) { best = dd; hit = x; }
		}
		if ( best == std::numeric_limits<double>::max() ) return false;
		return moveVertex( id, endIndex, hit );
	}

	bool Drawing::setHeight( const std::vector<unsigned>& ids, double z )
	{
		Transaction t;
		editEntities( *this, m_entities, ids, [&]( Entity& e ) { for ( P3& p : e.pts ) p.z = z; geometryChanged( e ); return true; }, t );
		return commit( std::move( t ) );
	}

	// ---------------------------------------------------------------------------------------------------------------------
	// snapping
	// ---------------------------------------------------------------------------------------------------------------------
	Snap snapAt( const Drawing& d, const P3& cursor, double tolerance, int modes, const P3* from, const ScanProbe& scan, unsigned skip )
	{
		Snap best;
		double bestDist = std::numeric_limits<double>::max();
		int    bestRank = 99;
		auto offer = [&]( int kind, int rank, const P3& p, unsigned entity, size_t index )
		{
			const double dd = dist2d( p, cursor );
			if ( dd > tolerance ) return;
			if ( rank < bestRank || ( rank == bestRank && dd < bestDist ) )
			{
				best = Snap{ true, p, kind, entity, index };
				bestDist = dd;
				bestRank = rank;
			}
		};
		// the segments near the cursor (for crossings): kept as pieces
		struct Piece { P3 a, b; unsigned id; size_t s; };
		std::vector<Piece> near;
		for ( const Entity& e : d.entities() )
		{
			if ( e.id == skip ) continue;
			for ( size_t s = 0; s < segmentCount( e ); ++s )
			{
				P3 a, b;
				segmentEnds( e, s, a, b );
				const P3 c = closestOnSegment( a, b, cursor, nullptr );
				if ( dist2d( c, cursor ) > 3.0 * tolerance ) continue;
				near.push_back( { a, b, e.id, s } );
				if ( modes & SnapEnd )
				{
					offer( SnapEnd, 0, a, e.id, s );
					if ( !e.closed && s + 1 == e.pts.size() - 1 ) offer( SnapEnd, 0, b, e.id, s + 1 );
				}
				if ( modes & SnapMiddle ) offer( SnapMiddle, 1, P3( ( a.x + b.x ) / 2, ( a.y + b.y ) / 2, ( a.z + b.z ) / 2 ), e.id, s );
				if ( ( modes & SnapPerpendicular ) && from )
				{
					double along = 0.0;
					const P3 foot = closestOnSegment( a, b, *from, &along );
					if ( along > 0.0 && along < 1.0 ) offer( SnapPerpendicular, 3, foot, e.id, s );
				}
				if ( modes & SnapNearest ) offer( SnapNearest, 4, c, e.id, s );
			}
		}
		if ( modes & SnapIntersection )
			for ( size_t i = 0; i < near.size(); ++i )
				for ( size_t j = i + 1; j < near.size(); ++j )
				{
					if ( near[i].id == near[j].id ) continue;
					P3 x;
					double ta = 0.0, tb = 0.0;
					if ( intersectLines( near[i].a, near[i].b, near[j].a, near[j].b, x, &ta, &tb ) && ta >= -1e-9 && ta <= 1.0 + 1e-9 && tb >= -1e-9 && tb <= 1.0 + 1e-9 )
						offer( SnapIntersection, 2, x, near[i].id, near[i].s );
				}
		if ( ( modes & SnapScan ) && scan )
		{
			P3 p;
			if ( scan( cursor, tolerance, p ) ) offer( SnapScan, 5, p, 0, 0 );
		}
		return best;
	}

	// ---------------------------------------------------------------------------------------------------------------------
	// the engine's own check
	// ---------------------------------------------------------------------------------------------------------------------
	namespace
	{
		bool same( const std::vector<Entity>& a, const std::vector<Entity>& b )
		{
			if ( a.size() != b.size() ) return false;
			for ( size_t i = 0; i < a.size(); ++i )
			{
				if ( a[i].id != b[i].id || a[i].layer != b[i].layer || a[i].pts.size() != b[i].pts.size() || a[i].review != b[i].review || a[i].seen != b[i].seen ) return false;
				for ( size_t k = 0; k < a[i].pts.size(); ++k )
					if ( ( a[i].pts[k] - b[i].pts[k] ).norm() > 1e-12 ) return false;
			}
			return true;
		}
	}

	std::vector<QString> selfTest()
	{
		std::vector<QString> out;
		auto check = [&]( const char* what, bool ok, const QString& detail = QString() )
		{
			out.push_back( QStringLiteral( "%1 %2%3" ).arg( ok ? "ok    " : "FAILED", QLatin1String( what ), detail.isEmpty() ? QString() : QStringLiteral( " (%1)" ).arg( detail ) ) );
		};
		Drawing d;
		Entity l1;
		l1.layer = "ROOF_LINES"; l1.pts = { P3( 0, 0, 0 ), P3( 10, 0, 0 ) }; l1.seen = { 1, 1, 0, 1 }; l1.review = true;
		Entity l2;
		l2.layer = "ROOF_LINES"; l2.pts = { P3( 6, -5, 0 ), P3( 6, 7, 2 ) };
		const unsigned a = d.load( l1 ), b = d.load( l2 );
		const std::vector<Entity> start = d.entities();

		const unsigned n = d.add( "USER", 1, { P3( 0, 0, 0 ), P3( 0, 4, 0 ), P3( 3, 4, 0 ) } );
		check( "add a line", n != 0 && d.size() == 3 && d.find( n ) && d.find( n )->userMade );
		check( "undo the add", d.undo() && d.size() == 2 && same( d.entities(), start ) );
		check( "redo the add", d.redo() && d.size() == 3 );
		d.undo();

		check( "move", d.move( { a }, P3( 1, 2, 3 ) ) && std::fabs( d.find( a )->pts[1].x - 11.0 ) < 1e-12 && d.find( a )->seen.empty() );
		check( "undo the move: the marks are back", d.undo() && same( d.entities(), start ) );

		check( "rotate 90 degrees about the origin", d.rotate( { a }, P3( 0, 0, 0 ), 1.5707963267948966 ) && std::fabs( d.find( a )->pts[1].x ) < 1e-9 && std::fabs( d.find( a )->pts[1].y - 10.0 ) < 1e-9 );
		d.undo();

		check( "move a corner", d.moveVertex( a, 1, P3( 12, 1, 0 ) ) && std::fabs( d.find( a )->pts[1].x - 12.0 ) < 1e-12 );
		d.undo();

		check( "insert a corner on the line", d.insertVertex( a, P3( 4, 0.3, 0 ) ) && d.find( a )->pts.size() == 3 && std::fabs( d.find( a )->pts[1].x - 4.0 ) < 1e-9 && std::fabs( d.find( a )->pts[1].y ) < 1e-9 );
		check( "delete that corner", d.deleteVertex( a, 1 ) && d.find( a )->pts.size() == 2 );
		check( "the last corners of a line cannot go", !d.deleteVertex( a, 0 ) );
		d.undo(); d.undo();
		check( "both undone", same( d.entities(), start ) );

		const unsigned second = d.split( a, P3( 4, 0.2, 0 ) );
		check( "split at 4 m", second != 0 && d.size() == 3 && std::fabs( planLength( d.find( a )->pts, false ) - 4.0 ) < 1e-9 && std::fabs( planLength( d.find( second )->pts, false ) - 6.0 ) < 1e-9 );
		check( "no split at an end", d.split( second, P3( 10, 0, 0 ) ) == 0 );
		check( "join them again", d.join( a, second, 0.01 ) && d.size() == 2 && std::fabs( planLength( d.find( a )->pts, false ) - 10.0 ) < 1e-9 && !d.find( second ) );
		check( "no join of lines far apart", !d.join( a, b, 0.5 ) );
		d.undo(); d.undo();
		check( "split and join undone", same( d.entities(), start ) );

		const unsigned o = d.offset( a, 2.0 );
		check( "offset 2 m to the left", o != 0 && std::fabs( d.find( o )->pts[0].y - 2.0 ) < 1e-9 && std::fabs( planLength( d.find( o )->pts, false ) - 10.0 ) < 1e-9 && !d.find( o )->review );
		const unsigned oR = d.offset( a, -2.0 );
		check( "offset 2 m to the right", oR != 0 && std::fabs( d.find( oR )->pts[0].y + 2.0 ) < 1e-9 );
		d.undo(); d.undo();

		d.moveVertex( a, 1, P3( 3, 0, 0 ) );
		check( "extend an end to another line", d.trimExtend( a, 1, b ) && std::fabs( d.find( a )->pts[1].x - 6.0 ) < 1e-9 && std::fabs( d.find( a )->pts[1].y ) < 1e-9 );
		d.moveVertex( a, 1, P3( 9, 0, 0 ) );
		check( "trim an end back to another line", d.trimExtend( a, 1, b ) && std::fabs( d.find( a )->pts[1].x - 6.0 ) < 1e-9 );
		check( "no trim to a line it never meets", !d.trimExtend( a, 1, d.add( "USER", 1, { P3( 0, 5, 0 ), P3( 10, 5, 0 ) } ) ) );
		while ( d.canUndo() ) d.undo();
		check( "everything undone", same( d.entities(), start ) );

		check( "set the height", d.setHeight( { b }, 7.0 ) && std::fabs( d.find( b )->pts[0].z - 7.0 ) < 1e-12 && std::fabs( d.find( b )->pts[1].z - 7.0 ) < 1e-12 );
		d.undo();

		check( "erase two", d.erase( { a, b } ) && d.size() == 0 );
		check( "undo the erase: the same places", d.undo() && same( d.entities(), start ) );
		d.redo();
		d.undo();

		// a long run of commands, all undone and all redone
		d.move( { a }, P3( 1, 1, 0 ) );
		d.split( b, P3( 5, 0, 1 ) );
		d.offset( a, 1.5 );
		d.rotate( { b }, P3( 0, 0, 0 ), 0.3 );
		d.erase( { a } );
		const std::vector<Entity> end = d.entities();
		const size_t steps = d.undoSteps();
		while ( d.canUndo() ) d.undo();
		check( "a run of commands undone to the start", same( d.entities(), start ) );
		while ( d.canRedo() ) d.redo();
		check( "and redone to the end", same( d.entities(), end ) && d.undoSteps() == steps );
		while ( d.canUndo() ) d.undo();

		// snapping
		const P3 cursorX( 6.1, 0.1, 0 );
		Snap s = snapAt( d, cursorX, 0.3, SnapAll );
		check( "snap to a crossing", s.hit && s.kind == SnapIntersection && std::fabs( s.point.x - 6.0 ) < 1e-9 && std::fabs( s.point.y ) < 1e-9 );
		s = snapAt( d, P3( 9.9, 0.1, 0 ), 0.3, SnapAll );
		check( "snap to an end", s.hit && s.kind == SnapEnd && std::fabs( s.point.x - 10.0 ) < 1e-9 );
		s = snapAt( d, P3( 5.0, 0.1, 0 ), 0.3, SnapMiddle );
		check( "snap to a middle", s.hit && s.kind == SnapMiddle && std::fabs( s.point.x - 5.0 ) < 1e-9 );
		const P3 from( 2, 5, 0 );
		s = snapAt( d, P3( 2.0, 0.1, 0 ), 0.3, SnapPerpendicular | SnapNearest, &from );
		check( "snap perpendicular to a line from a point", s.hit && s.kind == SnapPerpendicular && std::fabs( s.point.x - 2.0 ) < 1e-9 && std::fabs( s.point.y ) < 1e-9 );
		s = snapAt( d, P3( 7.0, 3.0, 0 ), 0.3, SnapAll, nullptr, []( const P3& near, double, P3& found ) { found = P3( near.x + 0.1, near.y - 0.1, 4.0 ); return true; } );
		check( "snap to the scan's point when nothing else is near", s.hit && s.kind == SnapScan && std::fabs( s.point.z - 4.0 ) < 1e-12 );
		s = snapAt( d, P3( 7.0, 3.0, 0 ), 0.3, SnapAll );
		check( "no snap far from everything", !s.hit );
		const P3 ortho = orthoPoint( P3( 0, 0, 0 ), P3( 10, 1, 0 ) );
		check( "ortho lock", std::fabs( ortho.x - 10.0 ) < 1e-12 && std::fabs( ortho.y ) < 1e-12 );
		const P3 par = parallelPoint( P3( 0, 0, 0 ), P3( 10, 4, 0 ), P3( 1, 1, 0 ) );
		check( "parallel lock", std::fabs( par.x - 7.0 ) < 1e-9 && std::fabs( par.y - 7.0 ) < 1e-9 );
		return out;
	}
}
